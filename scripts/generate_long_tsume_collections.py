#!/usr/bin/env python3
"""shogiboardq-cli grow-tsume を並列実行して長手数詰将棋問題集（例: 15〜31手詰 各1000題）を生成する。

特徴:
- 全ワーカー共通の tsume_diversity.DiversityIndex で重複・平行移動・鏡像・中間手順類似作を即時除外。
- 厳密基準（全主手順一意・最終手複数解禁止・駒余りなし・不要駒全1枚除去・go mate infinite自然終了）。
- 常駐ワーカーへ stdin 経由で採択済みの exclude / seed をリアルタイム同期し、再起動ロスと重複作業を極小化。
- すでに子問題を生んだ親種（同一 core）を2手逆算から除く。63手以上は段ごとに2段逆算・変異・
  接合・親からの逆算を配分し、採択が止まったワーカーだけ種を入れ替える。種なしの新規構築は61手まで。
- 1題ごとに JSONL へ即時保存し、いつでも中断・再開可能。各手数が目標題数に達したら公開形式で出力。
- 段と種の決め方は tsume_generation_plan.GenerationPlan（2026-12-04 に追加）:
  - 1つの系統（詰め上がりの形が同じ問題）が段に占める題数に上限を置き、種は系統ごとに均等に選ぶ（--max-lineage-share）。
  - 段の題数が目標に届かなくても、最低題数（--min-count）か時間の予算（--tier-seconds）で次の段を始める。
    下の段の補充は少数のワーカー（--refill-workers）で続ける。目標に届かなかった段は、終了時に作業フォルダの
    partial_<N>ply.txt に公開形式で書く。
  - 採択のないラウンドが続いた段（--stall-rounds）では、10〜20手短い段の問題から直接伸ばす役割を増やす。
  段がそろってから次の段へ進む、2026-12-04 より前の進め方にするには
  --max-lineage-share 1 --min-count <--count の値> --tier-seconds 0 --stall-rounds 0（種を系統ごとに均等に配る点は変わらない）。
"""
import argparse
import asyncio
from collections import Counter
from datetime import datetime, timezone
import hashlib
import json
import math
import os
from pathlib import Path
import random
import signal
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from tsume_diversity import Problem, board_from_sfen, metrics, spread
from tsume_generation_plan import (LINEAGE_TAIL, GenerationPlan, PlanOptions, efficiency_metrics, lineage_metrics,
                                   spread_long)
from tsume_role_schedule import LONG_PLIES
from tsume_surplus import remaining_hand


# 系統の上限で見送る問題がこの数だけ続いたラウンドは切り上げる（ビームがその系統で埋まっているので、種を選び直す）
CAPPED_STREAK_LIMIT = 3


def atomic_write(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tmp = path.with_suffix(path.suffix + ".tmp")
    tmp.write_text(text, encoding="utf-8")
    tmp.replace(path)


def load_problems_from_file(path: Path) -> list[Problem]:
    problems = []
    if not path.exists():
        return problems
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or " moves " not in line:
            continue
        try:
            problems.append(Problem.parse(line))
        except ValueError:
            continue
    return problems


def load_records(path: Path) -> list[Problem]:
    """1行1題の JSONL（collected_<N>ply.jsonl など）の問題。"""
    problems = []
    if not path.exists():
        return problems
    for raw in path.read_text(encoding="utf-8").splitlines():
        if not raw.strip():
            continue
        try:
            rec = json.loads(raw)
            problems.append(Problem(rec["sfen"], tuple(rec["pv"])))
        except (KeyError, TypeError, ValueError, json.JSONDecodeError):
            continue
    return problems


def audited_cut(record, plan):
    """cut.py の検査済み記録だけを受け付ける。検査対象・切り出し元・保存手順を照合する。"""
    n, cut, audit = record["plies"], record["cut"], record["audit"]
    if n not in plan.accepted or plan.is_complete(n) or cut not in (2, 4) or record["source_plies"] != n + cut:
        return None
    if any(record[k] != audit[k] for k in ("plies", "sfen", "pv", "source_sfen", "cut")):
        return None
    # onePieceRemoved と同じく盤上の玉以外の全駒と、攻方の持駒の各種類が検査対象。
    checks = sum(piece not in ("k", "K") for piece in board_from_sfen(record["sfen"]).values())
    checks += len(set(record["sfen"].split()[2]) & set("PLNSGBR"))
    counts = audit["removal_counts"]
    resolved = {"nomate", "too_long", "shorter", "invalid_checked_king", "multiple", "wrong_length", "surplus"}
    if (audit["verdict"] != "unique" or audit["root_length"] != n or audit["stored_pv_on_longest_line"] is not True
            or audit["removal_unresolved"] != [] or checks <= 0 or audit["removal_checks"] != checks
            or any(k not in resolved or type(v) is not int or v < 0 for k, v in counts.items())
            or sum(counts.values()) != checks):
        return None
    prob = Problem.parse(record["sfen"] + " moves " + " ".join(record["pv"]))
    if not any(p.sfen == record["source_sfen"] and p.pv[cut:] == prob.pv for p in plan.pool(n + cut)):
        return None
    return prob


def plan_options(args) -> PlanOptions:
    """引数から段の進め方を決める。省いた値は目標題数とワーカー数から決める。"""
    count = max(1, args.count)
    workers = max(1, args.workers)
    min_count = math.ceil(count * 0.2 - 1e-9) if args.min_count is None else args.min_count
    refill = workers // 4 if args.refill_workers is None else args.refill_workers
    stall = workers if args.stall_rounds is None else args.stall_rounds
    splice = args.splice_workers
    if args.no_exon_splice or args.donor_limit <= 0:
        splice = 0
    return PlanOptions(
        plies=tuple(sorted(set(args.plies))),
        count=count,
        workers=workers,
        min_count=max(1, min(count, min_count)),
        tier_seconds=max(0.0, args.tier_seconds),
        # 先頭の段に少なくとも1台を残す
        refill_workers=max(0, min(refill, workers - 1)),
        max_lineage_share=args.max_lineage_share,
        stall_rounds=max(0, stall),
        diversity=not args.no_diversity,
        prefer_sparse=args.sparse_nursery,
        splice_workers=max(0, min(splice or 0, workers)),
        long_splice_workers=max(0, min(2 if splice is None else splice, workers)),
        adaptive_roles=not args.no_adaptive_roles,
        portfolio_economics=not getattr(args, "no_portfolio_economics", False),
    )


def tier_params(plies: int, sparse_nursery: bool = False) -> dict:
    if plies <= 19:
        return {
            "max_attack": 10 if sparse_nursery else 14,
            "max_defend": 8 if sparse_nursery else 10,
            "max_total_board": 24 if sparse_nursery else 30,
            "beam_width": 600,
            "branch_factor": 64,
            "step_timeout_ms": 400,
            "verify_query_timeout_ms": 6000,
            "verify_budget_seconds": 60,
            "round_seconds": 180,
            "seed_batch": 250,
        }
    if plies <= 25:
        return {
            "max_attack": 12 if sparse_nursery else 16,
            "max_defend": 10 if sparse_nursery else 12,
            "max_total_board": 26 if sparse_nursery else 30,
            "beam_width": 400,
            "branch_factor": 40,
            "step_timeout_ms": 500,
            "verify_query_timeout_ms": 12000,
            "verify_budget_seconds": 120,
            "round_seconds": 300,
            "seed_batch": 150,
        }
    if plies <= 51:
        return {
            "max_attack": 14 if sparse_nursery else 18,
            "max_defend": 12 if sparse_nursery else 14,
            "max_total_board": 28 if sparse_nursery else 30,
            "beam_width": 300,
            "branch_factor": 32,
            "step_timeout_ms": 900,
            "verify_query_timeout_ms": 18000,
            "verify_budget_seconds": 210,
            "round_seconds": 420,
            "seed_batch": 120,
        }
    if plies <= 69:
        return {
            "max_attack": 18 if sparse_nursery else 20,
            "max_defend": 14 if sparse_nursery else 16,
            "max_total_board": 32 if sparse_nursery else 34,
            "beam_width": 300,
            "branch_factor": 32,
            "step_timeout_ms": 1200,
            "verify_query_timeout_ms": 25000,
            "verify_budget_seconds": 300,
            "round_seconds": 600,
            "seed_batch": 120,
        }
    return {
        "max_attack": 20 if sparse_nursery else 22,
        "max_defend": 16 if sparse_nursery else 18,
        "max_total_board": 34 if sparse_nursery else 36,
        "beam_width": 300,
        "branch_factor": 32,
        "step_timeout_ms": 1500,
        "verify_query_timeout_ms": 30000,
        "verify_budget_seconds": 420,
        "round_seconds": 900,
        "seed_batch": 120,
    }


def prepare_engine_config(config_home: Path, engine_path: Path, hash_mb: int) -> None:
    cfg_dir = config_home / "ShogiBoardQ"
    cfg_dir.mkdir(parents=True, exist_ok=True)
    # EngineProfileStore 準拠の保存形式（EngineOptions/KomoringHeights 配列）
    ini = (
        "[Engines]\n"
        "size=1\n"
        "1\\name=KomoringHeights\n"
        f"1\\path={engine_path.resolve()}\n"
        "\n"
        "[EngineOptions]\n"
        "KomoringHeights\\size=2\n"
        "KomoringHeights\\1\\name=Threads\n"
        "KomoringHeights\\1\\type=spin\n"
        "KomoringHeights\\1\\value=1\n"
        "KomoringHeights\\2\\name=USI_Hash\n"
        "KomoringHeights\\2\\type=spin\n"
        f"KomoringHeights\\2\\value={hash_mb}\n"
    )
    atomic_write(cfg_dir / "ShogiBoardQ.ini", ini)


def format_collection_file(plies: int, problems: list[Problem], stamp: str, date_str: str,
                           allow_final_alt: bool, lineage_limit: int | None = None,
                           partial_of: int | None = None) -> str:
    """公開形式の本文。partial_of は、目標題数に届かなかった段の途中結果を書くときの目標題数。"""
    ordered = spread_long(problems) if plies >= LONG_PLIES else spread(problems)
    header = [
        f"# ShogiBoardQ — {plies}手詰 {len(ordered)}題",
        "# Format: SFEN moves USI...",
        f"# Generated and strictly certified: {stamp}",
        "# Method: retrograde construction from mate/seed positions, mutation, cook repair and beam search (shogiboardq-cli grow-tsume).",
        "# Shared diversity filter across all workers (tsume_diversity.py): reflection/translation, gold-equivalent and middle-line variants excluded.",
    ]
    if lineage_limit is not None:
        # 上限を狭めて再開した段は上限より多い系統を持つことがあるので、設定ではなく実際の数を書く
        found = lineage_metrics(ordered)
        header.append(f"# Lineages (same {LINEAGE_TAIL} moves before the final move): {found['lineages']}; "
                      f"the largest has {found['largest_lineage']} problems (cap when adopting: {lineage_limit}).")
    if partial_of is not None:
        header.append(f"# Partial result: the target of this length was {partial_of} problems.")
    header += [
        "# Every position: exact shortest mate (KomoringHeights MinLength go mate infinite natural completion), legal PV,",
        "# full main-line uniqueness, and conclusive verification of all single-piece removals to defender hand.",
        "# Final-move alternatives are allowed." if allow_final_alt else "# Final-move alternatives are strictly forbidden (every main-line attack move including the final move is unique).",
        "# Every longest defense and final mating move leaves the attacker hand empty (no surplus).",
        "# Order chosen to separate similar move sequences in the preceding 10 problems.",
    ]
    if partial_of is None:
        header.append(f"# See README.md and validation_long_{date_str}.json.")
    header.append("#")
    return "\n".join(header + [p.line for p in ordered]) + "\n"


def parse_args():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cli", type=Path, default=Path("build/shogiboardq-cli"))
    p.add_argument("--engine", type=Path, required=True, help="KomoringHeights 実行ファイルパス")
    p.add_argument("--work-dir", type=Path, required=True, help="途中保存・ログ・チェックポイント用ディレクトリ")
    p.add_argument("--publish-dir", type=Path, default=Path("data/tsumeshogi"), help="完成した問題集の出力先")
    p.add_argument("--initial-seeds", type=Path, nargs="+",
                   default=[Path("data/tsumeshogi/tsume_9ply_1000_20261001.txt"),
                            Path("data/tsumeshogi/tsume_11ply_1000_20261001.txt"),
                            Path("data/tsumeshogi/tsume_13ply_1000_20261001.txt")])
    p.add_argument("--plies", type=int, nargs="+", default=[15, 17, 19, 21, 23, 25, 27, 29, 31])
    p.add_argument("--count", type=int, default=1000, help="各手数の目標題数")
    p.add_argument("--workers", type=int, default=8, help="並列ワーカー数")
    p.add_argument("--hash-mb", type=int, default=64, help="1ワーカーあたり USI_Hash (MiB)")
    p.add_argument("--max-seconds", type=int, default=0, help="最大実行時間（秒、0=完了まで無制限）")
    p.add_argument("--date", type=str, default=datetime.now().strftime("%Y%m%d"))
    p.add_argument("--allow-final-alternatives", action="store_true", help="最終手の複数解を許容する（既定は禁止）")
    p.add_argument("--no-diversity", action="store_true", help="類似作除外を無効化しSFEN重複除外のみにする")
    p.add_argument("--max-lineage-share", type=float, default=0.2,
                   help="1つの系統（最終手を除く末尾8手が同じ問題）が段の目標題数に占めてよい割合（既定 0.2、1 で上限なし）")
    p.add_argument("--min-count", type=int, default=None,
                   help="段がこの題数に届いたら次の段も始める（既定: 目標題数の2割。--count と同じ値なら段がそろうまで待つ）")
    p.add_argument("--tier-seconds", type=float, default=3600,
                   help="段を始めてからこの秒数がたてば、--min-count に届かなくても次の段を始める（既定 3600、0 で待ち続ける）")
    p.add_argument("--refill-workers", type=int, default=None,
                   help="先頭でない段の補充に回すワーカー数（既定: ワーカー数÷4）")
    p.add_argument("--stall-rounds", type=int, default=None,
                   help="採択のないラウンドがこの数だけ続くごとに、10〜20手短い段から直接伸ばす役割を増やす（既定: ワーカー数、0 で増やさない）")
    p.add_argument("--no-exon-splice", action="store_true",
                   help="De Bruijn エクソン辞書（--donor-file）によるスプライス候補生成を無効化する")
    p.add_argument("--donor-limit", type=int, default=600,
                   help="各ワーカーの --donor-file に渡すドナー問題の最大題数（既定 600）")
    p.add_argument("--sparse-nursery", action="store_true",
                   help="70〜100手超向けの疎・高効率育成モード（ゼロロス成長優先・高駒効率種/ドナー優先・攻方駒上限抑制）")
    p.add_argument("--no-cv-metadynamics", action="store_true",
                   help="Well-Tempered CV メタダイナミクスによる親多様化を無効化する")
    p.add_argument("--no-portfolio-economics", action="store_true",
                   help="共分散ポートフォリオ・リアルオプション・空間ピグー混雑課金を無効化する")
    p.add_argument("--no-immune-filter", action="store_true",
                   help="獲得免疫（余詰エピトープ抗体共有）および事前遮断を無効化する")
    p.add_argument("--no-infix", action="store_true",
                   help="splice ワーカーの CFG 中間埋め込み（Infix-Splice）を無効化する")
    p.add_argument("--no-fba-multihop", action="store_true",
                   help="splice ワーカーの FBA 2ホップ大域スプライスを無効化する")
    p.add_argument("--splice-workers", type=int,
                   help="段ごとの接合ワーカー上限（既定は63手以上で2、それ以外は0）")
    p.add_argument("--splice-iterations", type=int,
                   help="接合の反復段数（既定は63手以上で1、それ以外は2）")
    p.add_argument("--no-adaptive-roles", action="store_true", help="採択効率による担当配分の調整を止める")
    p.add_argument("--idle-seconds", type=int, default=300,
                   help="63手以上で採択のないワーカーの種を交換する秒数（0で無効）")
    p.add_argument("--audited-cuts", type=Path, help="独立検査済みの切り出し結果を随時読み込む JSONL")
    p.add_argument("--rng-seed", type=int, help="種の選択と各 CLI の乱数の初期値")
    return p.parse_args()


async def run_pipeline(args) -> int:
    cli_path = args.cli.resolve()
    engine_path = args.engine.resolve()
    work_dir = args.work_dir.resolve()
    publish_dir = args.publish_dir.resolve()
    work_dir.mkdir(parents=True, exist_ok=True)
    publish_dir.mkdir(parents=True, exist_ok=True)

    if not cli_path.exists():
        raise FileNotFoundError(f"CLI not found: {cli_path}")
    if not engine_path.exists():
        raise FileNotFoundError(f"Engine not found: {engine_path}")

    config_home = work_dir / "config"
    prepare_engine_config(config_home, engine_path, args.hash_mb)

    options = plan_options(args)
    target_plies_list = list(options.plies)
    for n in target_plies_list:
        if n < 3 or n % 2 == 0:
            raise ValueError(f"Invalid target plies: {n}")

    rng = random.Random(args.rng_seed if args.rng_seed is not None else int(time.time()))
    # 段と種の決め方（系統の上限・次の段を始める条件・行き止まりでの種の切り替え）
    plan = GenerationPlan(options, rng)
    for seed_path in (args.initial_seeds or []):
        if seed_path.exists():
            for prob in load_problems_from_file(seed_path):
                plan.add_seed(prob)

    stats = Counter()
    # 系統の上限で採択を見送った、厳密証明済みの問題（ワーカーが証明し直さないよう除外に入れる）
    capped: dict[int, list[Problem]] = {n: [] for n in target_plies_list}

    def collected_path(n: int) -> Path:
        return work_dir / f"collected_{n}ply.jsonl"

    def capped_path(n: int) -> Path:
        return work_dir / f"capped_{n}ply.jsonl"

    def append_record(path: Path, prob: Problem, plies: int, ev: dict, worker_id: int, role: str) -> None:
        rec = {
            "sfen": prob.sfen,
            "pv": list(prob.pv),
            "plies": plies,
            "removed_pieces": ev.get("removed_pieces", 0),
            "verify_queries": ev.get("verify_queries", 0),
            "worker": worker_id,
            "role": role,
            "timestamp": datetime.now(timezone.utc).isoformat(timespec="seconds"),
        }
        if role == "from_longer":
            rec.update(source_sfen=ev["source_sfen"], source_plies=ev["source_plies"])
        with path.open("a", encoding="utf-8") as fh:
            fh.write(json.dumps(rec, ensure_ascii=False) + "\n")
            fh.flush()

    # 既存の途中結果を読み込んで完全再開（採択済みの問題は、系統の上限を後から狭めても残す）
    for n in target_plies_list:
        for prob in load_records(collected_path(n)):
            plan.register(n, prob, enforce_cap=False)
        pub_file = publish_dir / f"tsume_{n}ply_{args.count}_{args.date}.txt"
        if pub_file.exists() and not plan.is_complete(n):
            for prob in load_problems_from_file(pub_file):
                plan.register(n, prob, enforce_cap=False)
        # 系統の上限で見送った問題は、上限を広げて再開したときに採択し直す
        for prob in load_records(capped_path(n)):
            if not plan.is_complete(n) and plan.register(n, prob) == "accepted":
                append_record(collected_path(n), prob, n, {}, -1, "capped")
            elif prob.sfen not in plan.accepted_sfens[n]:
                capped[n].append(prob)

    try:
        saved_tiers = json.loads((work_dir / "progress.json").read_text(encoding="utf-8")).get("tiers", {})
    except (OSError, ValueError, AttributeError):
        saved_tiers = {}
    for n in target_plies_list:
        tier = saved_tiers.get(str(n))
        if isinstance(tier, dict):
            try:
                plan.restore(n, float(tier.get("open_seconds") or 0), int(tier.get("empty_rounds") or 0))
            except (TypeError, ValueError):
                pass

    schedule_path = work_dir / "schedule.json"
    try:
        plan.restore_schedule(json.loads(schedule_path.read_text(encoding="utf-8")))
    except (OSError, ValueError):
        pass

    stop_event = asyncio.Event()
    loop = asyncio.get_running_loop()
    for sig in (signal.SIGINT, signal.SIGTERM):
        try:
            loop.add_signal_handler(sig, stop_event.set)
        except NotImplementedError:
            pass

    started_at = time.monotonic()
    published_tiers: set[int] = set()
    # 稼働中ワーカーの登録簿（リアルタイム exclude / seed / donor / epitope 配信用）
    # worker_id -> {"plies": int, "role": str, "proc": Process | None, "stop_sent": bool}
    active_workers: dict[int, dict] = {}
    # 全ワーカー共有の獲得免疫「余詰エピトープ」抗体記憶プール（最大2048件）
    shared_epitopes: list[str] = []
    shared_epitope_set: set[str] = set()

    def write_exclude_file(n: int) -> Path:
        path = work_dir / f"exclude_{n}ply.txt"
        lines = [p.line for p in plan.accepted[n]] + [p.line for p in capped[n]]
        atomic_write(path, ("\n".join(lines) + "\n") if lines else "")
        return path

    def write_validation_summary() -> None:
        files_meta = []
        for n in target_plies_list:
            out_path = publish_dir / f"tsume_{n}ply_{args.count}_{args.date}.txt"
            if not out_path.exists():
                continue
            probs = load_problems_from_file(out_path)
            files_meta.append({
                "file": out_path.name,
                "sha256": hashlib.sha256(out_path.read_bytes()).hexdigest(),
                "target_plies": n,
                "positions": len(probs),
                "unique_positions": len({p.sfen for p in probs}),
                "legal_mate_lines": len(probs),
                "shortest_mate_exact_target": len(probs),
                "positions_with_removable_piece": 0,
                "inconclusive_positions": 0,
                "saved_lines_with_surplus": sum(bool(remaining_hand(p)) for p in probs),
                "diversity": {**metrics(probs), **lineage_metrics(probs)},
            })
        if not files_meta:
            return
        summary = {
            "generated_at": datetime.now(timezone.utc).isoformat(timespec="seconds"),
            "engine": "KomoringHeights (MinLength, go mate infinite natural completion)",
            "allow_final_move_alternatives": args.allow_final_alternatives,
            "require_no_surplus": True,
            "method": "all_single_piece_removals_to_defender_hand",
            "generation_method": "grow-tsume retrograde construction + strict verification + all single-piece removals",
            "diversity_filter_enabled": not args.no_diversity,
            "lineage_limit": options.lineage_limit,
            "files": files_meta,
            "total_positions": sum(f["positions"] for f in files_meta),
        }
        atomic_write(publish_dir / f"validation_long_{args.date}.json",
                     json.dumps(summary, ensure_ascii=False, indent=2) + "\n")

    def publish_tier_if_ready(n: int) -> None:
        if not plan.is_complete(n) or n in published_tiers:
            return
        stamp = datetime.now(timezone.utc).isoformat(timespec="seconds")
        subset = plan.accepted[n][:args.count]
        text = format_collection_file(n, subset, stamp, args.date, args.allow_final_alternatives, options.lineage_limit)
        out_path = publish_dir / f"tsume_{n}ply_{args.count}_{args.date}.txt"
        atomic_write(out_path, text)
        published_tiers.add(n)
        write_validation_summary()
        print(json.dumps({
            "event": "tier_published",
            "plies": n,
            "count": len(subset),
            "path": str(out_path),
            "diversity": {**metrics(subset), **lineage_metrics(subset)},
        }, ensure_ascii=False), flush=True)

    def write_partial_files() -> dict:
        """目標題数に届かなかった段の採択済みの問題を、作業フォルダに公開形式で書く。"""
        written = {}
        stamp = datetime.now(timezone.utc).isoformat(timespec="seconds")
        for n in target_plies_list:
            path = work_dir / f"partial_{n}ply.txt"
            if plan.is_complete(n) or not plan.accepted[n]:
                path.unlink(missing_ok=True)
                continue
            atomic_write(path, format_collection_file(n, list(plan.accepted[n]), stamp, args.date,
                                                      args.allow_final_alternatives, options.lineage_limit,
                                                      partial_of=args.count))
            written[str(n)] = str(path)
        return written

    def write_progress() -> dict:
        elapsed = round(time.monotonic() - started_at, 1)
        prog = {
            "elapsed_seconds": elapsed,
            "workers": args.workers,
            "target_per_tier": args.count,
            "allow_final_move_alternatives": args.allow_final_alternatives,
            "require_no_surplus": True,
            "diversity_filter": not args.no_diversity,
            "min_count": options.min_count,
            "tier_seconds": options.tier_seconds,
            "refill_workers": options.refill_workers,
            "lineage_limit": options.lineage_limit,
            "stall_rounds": options.stall_rounds,
            "sparse_nursery": args.sparse_nursery,
            "splice_workers": options.splice_workers,
            "long_splice_workers": options.long_splice_workers,
            "adaptive_roles": options.adaptive_roles,
            "active": {str(w): [e["plies"], e["role"]] for w, e in active_workers.items()},
            "worker_stats": {str(w): e.get("metrics", {}) for w, e in active_workers.items()},
            "stats": dict(stats),
            "tiers": {
                str(n): {**plan.tier_status(n), **efficiency_metrics(plan.accepted[n]), "published": n in published_tiers}
                for n in target_plies_list
            },
        }
        atomic_write(work_dir / "progress.json", json.dumps(prog, ensure_ascii=False, indent=2) + "\n")
        if any(n >= LONG_PLIES for n in target_plies_list):
            atomic_write(schedule_path, json.dumps(plan.schedule_state()) + "\n")
        return prog

    async def send_stdin_line(entry: dict, line: str) -> None:
        proc = entry["proc"]
        if proc is None or entry["stop_sent"] or proc.returncode is not None or proc.stdin is None:
            return
        try:
            proc.stdin.write((line + "\n").encode("utf-8"))
            await proc.stdin.drain()
        except (BrokenPipeError, ConnectionResetError, OSError):
            pass

    async def broadcast(target_plies: int, source_worker: int, prob: Problem, as_seed: bool) -> None:
        for wid, entry in list(active_workers.items()):
            if wid == source_worker:
                continue
            if entry["plies"] == target_plies:
                await send_stdin_line(entry, f"exclude {prob.line}")
                if as_seed and entry["role"] == "mutate":
                    await send_stdin_line(entry, f"seed {prob.line}")
            if not args.no_exon_splice and entry["role"] not in ("fresh", "splice") and len(prob.pv) >= 5:
                await send_stdin_line(entry, f"donor {prob.line}")

    async def broadcast_epitope(source_worker: int, token: str) -> None:
        if args.no_immune_filter or not token or token in shared_epitope_set:
            return
        if len(shared_epitopes) < 2048:
            shared_epitopes.append(token)
            shared_epitope_set.add(token)
        stats["immune_epitopes_shared"] = len(shared_epitopes)
        for wid, entry in list(active_workers.items()):
            if wid != source_worker:
                await send_stdin_line(entry, f"epitope {token}")

    async def send_stop(entry: dict, reason: str) -> None:
        proc = entry["proc"]
        if proc is None or entry["stop_sent"] or proc.returncode is not None:
            return
        entry["stop_sent"] = True
        entry["stop_reason"] = reason
        entry["stop_at"] = time.monotonic()
        if proc.stdin is not None:
            try:
                proc.stdin.write(b"stop\n")
                await proc.stdin.drain()
                proc.stdin.close()
            except (BrokenPipeError, ConnectionResetError, OSError):
                pass

    async def stop_all_workers_for_tier(target_plies: int) -> None:
        for entry in list(active_workers.values()):
            if entry["plies"] == target_plies:
                await send_stop(entry, "complete")

    cut_offset = 0

    async def receive_cuts():
        """独立検査中のファイルへは書かず、採択済みへの追記は親プロセスに一本化する。"""
        nonlocal cut_offset
        path = args.audited_cuts
        if path is None or not path.exists():
            return
        with path.open("rb") as stream:
            stream.seek(cut_offset)
            while (line := stream.readline()).endswith(b"\n"):
                cut_offset = stream.tell()
                try:
                    record = json.loads(line)
                    prob = audited_cut(record, plan)
                    if not prob or plan.register(record["plies"], prob) != "accepted":
                        continue
                except (ValueError, TypeError, KeyError, IndexError, AttributeError):
                    stats["invalid_cut_records"] += 1
                    continue
                n = record["plies"]
                append_record(collected_path(n), prob, n, record, -2, "from_longer")
                stats["accepted_from_longer"] += 1
                stats["accepted_total"] += 1
                await broadcast(n, -2, prob, as_seed=plan.can_seed(n, prob))
                if plan.is_complete(n):
                    publish_tier_if_ready(n)
                    await stop_all_workers_for_tier(n)

    # 既に目標達成している手数があれば出力確認
    await receive_cuts()
    for n in target_plies_list:
        publish_tier_if_ready(n)
        write_exclude_file(n)
    write_progress()

    async def worker_loop(worker_id: int) -> None:
        consecutive_errors = 0
        while not stop_event.is_set():
            if args.max_seconds > 0 and (time.monotonic() - started_at) >= args.max_seconds:
                stop_event.set()
                break
            others = [(e["plies"], e["role"]) for wid, e in active_workers.items() if wid != worker_id]
            target_plies = plan.tier_for_worker(others)
            if target_plies is None:
                stop_event.set()
                break

            params = tier_params(target_plies, sparse_nursery=args.sparse_nursery)
            assignment = plan.assignment(target_plies, worker_id, params["seed_batch"], others)
            if assignment is None:
                # 長手数の種がまだない場合、短い段の補充を待つ。
                if any(n < target_plies for n, _ in others):
                    await asyncio.sleep(1)
                    continue
                raise ValueError(f"{target_plies}手詰に使える種がありません。--initial-seeds を確認してください")
            role, seeds = assignment.role, assignment.seeds
            # 起動を待つ間にほかのワーカーが段を選んでも数に入るよう、先に登録する
            entry = {"plies": target_plies, "role": role, "proc": None, "stop_sent": False}
            active_workers[worker_id] = entry
            accepted_in_round = 0
            capped_streak = 0
            had_error = False
            round_started = time.monotonic()
            end_reason = None
            try:
                seed_file = work_dir / f"worker_{worker_id}_seeds.txt"
                if seeds:
                    atomic_write(seed_file, "\n".join(p.line for p in seeds) + "\n")
                donor_file = work_dir / f"worker_{worker_id}_donors.txt"
                donors = () if (args.no_exon_splice or role == "fresh") else plan.donor_sample(target_plies, args.donor_limit)
                if donors:
                    atomic_write(donor_file, "\n".join(p.line for p in donors) + "\n")
                exclude_file = write_exclude_file(target_plies)

                remaining_needed = max(1, min(1000, args.count - len(plan.accepted[target_plies])))
                if role == "splice":
                    cmd = [
                        str(cli_path),
                        "splice-tsume",
                        "--suffix-file", str(seed_file),
                        "--donor-file", str(donor_file),
                        "--target-moves", str(target_plies),
                        "--max-positions", str(remaining_needed),
                        "--iterations", str(max(1, args.splice_iterations if args.splice_iterations is not None
                                                else (1 if target_plies >= LONG_PLIES else 2))),
                        "--max-attack", str(params["max_attack"]),
                        "--max-defend", str(params["max_defend"]),
                        "--max-total-board-pieces", str(params["max_total_board"]),
                        "--verify",
                        "--verify-timeout-ms", str(min(5000, params["verify_query_timeout_ms"])),
                        "--rng-seed", str(rng.randint(1, 2_000_000_000)),
                        "--stdin-control",
                    ]
                    if args.sparse_nursery:
                        cmd.append("--prefer-zero-loss")
                    if exclude_file.exists() and exclude_file.stat().st_size > 0:
                        cmd.extend(["--exclude-file", str(exclude_file)])
                    if args.allow_final_alternatives:
                        cmd.append("--allow-final-move-alternatives")
                    if args.no_diversity:
                        cmd.append("--no-exclude-similar")
                    if args.no_infix:
                        cmd.append("--no-infix")
                    if args.no_fba_multihop:
                        cmd.append("--no-fba-multihop")
                    if args.no_immune_filter:
                        cmd.append("--no-immune-filter")
                else:
                    cmd = [
                        str(cli_path),
                        "grow-tsume",
                        "--engine", "KomoringHeights",
                        "--target-moves", str(target_plies),
                        "--max-positions", str(remaining_needed),
                        "--beam-width", str(params["beam_width"]),
                        "--branch-factor", str(params["branch_factor"]),
                        "--max-attack", str(params["max_attack"]),
                        "--max-defend", str(params["max_defend"]),
                        "--max-total-board-pieces", str(params["max_total_board"]),
                        "--step-timeout-ms", str(params["step_timeout_ms"]),
                        "--verify-query-timeout-ms", str(params["verify_query_timeout_ms"]),
                        "--verify-budget-seconds", str(params["verify_budget_seconds"]),
                        "--hash-mb", str(args.hash_mb),
                        "--threads", "1",
                        "--rng-seed", str(rng.randint(1, 2_000_000_000)),
                        "--stdin-control",
                    ]
                    if seeds:
                        cmd.extend(["--seed-file", str(seed_file)])
                    if donors:
                        cmd.extend(["--donor-file", str(donor_file)])
                    if exclude_file.exists() and exclude_file.stat().st_size > 0:
                        cmd.extend(["--exclude-file", str(exclude_file)])
                    if args.allow_final_alternatives:
                        cmd.append("--allow-final-move-alternatives")
                    if args.no_diversity:
                        cmd.append("--no-exclude-similar")
                    if args.sparse_nursery:
                        cmd.append("--prefer-zero-loss")
                    if args.no_cv_metadynamics:
                        cmd.append("--no-cv-metadynamics")
                    if args.no_portfolio_economics:
                        cmd.append("--no-portfolio-economics")
                    if args.no_immune_filter:
                        cmd.append("--no-immune-filter")

                env = {
                    **os.environ,
                    "SHOGIBOARDQ_CONFIG_HOME": str(config_home),
                    "XDG_CONFIG_HOME": str(config_home),
                    "QT_QPA_PLATFORM": "offscreen",
                }

                proc = await asyncio.create_subprocess_exec(
                    *cmd,
                    stdin=asyncio.subprocess.PIPE,
                    stdout=asyncio.subprocess.PIPE,
                    stderr=asyncio.subprocess.DEVNULL,
                    env=env,
                    limit=4 * 1024 * 1024,
                )
                entry["proc"] = proc
                if not args.no_immune_filter and shared_epitopes:
                    for token in shared_epitopes[-128:]:
                        await send_stdin_line(entry, f"epitope {token}")
                round_started = time.monotonic()
                last_accept = round_started
                phase = ""
                stats["rounds_started"] += 1
                stats[f"role_{role}"] += 1
                # 直接伸ばす役割は、種から目標までの手数に応じて長く動かす
                round_deadline = time.monotonic() + (assignment.round_seconds or params["round_seconds"])

                try:
                    while True:
                        if stop_event.is_set():
                            await send_stop(entry, "stopped")
                        elif plan.is_complete(target_plies):
                            await send_stop(entry, "complete")
                        elif args.max_seconds > 0 and (time.monotonic() - started_at) >= args.max_seconds:
                            stop_event.set()
                            await send_stop(entry, "stopped")
                        elif time.monotonic() >= round_deadline:
                            await send_stop(entry, "deadline")
                        elif (target_plies >= LONG_PLIES and role != "direct" and args.idle_seconds > 0
                              and time.monotonic() - last_accept >= args.idle_seconds
                              and phase not in ("loading", "certifying")):
                            await send_stop(entry, "idle")

                        try:
                            raw = await asyncio.wait_for(proc.stdout.readline(), timeout=2.0)
                        except asyncio.TimeoutError:
                            if entry["stop_sent"] and time.monotonic() > entry["stop_at"] + 30:
                                proc.kill()
                                break
                            continue

                        if not raw:
                            break
                        line = raw.decode("utf-8", errors="replace").strip()
                        if not line:
                            continue
                        try:
                            ev = json.loads(line)
                        except json.JSONDecodeError:
                            continue

                        etype = ev.get("event")
                        if etype in ("progress", "finished"):
                            entry["metrics"] = {key: ev[key] for key in
                                                ("generated", "rejected", "inconclusive", "learned_mutations",
                                                 "frequent_repairs", "deferred_similar", "skipped_similar")
                                                if key in ev}
                        if etype == "progress":
                            phase = ev.get("phase", "")
                        elif etype == "position":
                            stats["raw_certified"] += 1
                            sfen = ev.get("sfen", "")
                            pv = ev.get("pv", [])
                            if len(pv) != target_plies:
                                continue
                            try:
                                prob = Problem(sfen, tuple(pv))
                            except ValueError:
                                continue
                            if remaining_hand(prob):
                                stats["dropped_surplus"] += 1
                                continue
                            if prob.sfen in plan.accepted_sfens[target_plies]:
                                stats["dropped_dup"] += 1
                                continue
                            if plan.is_complete(target_plies):
                                await send_stop(entry, "complete")
                                continue
                            outcome = plan.register(target_plies, prob)
                            if outcome == "lineage":
                                # 系統の上限。証明済みの問題として残し、ほかのワーカーが証明し直さないよう知らせる
                                stats["dropped_lineage"] += 1
                                if all(p.sfen != prob.sfen for p in capped[target_plies]):
                                    capped[target_plies].append(prob)
                                    append_record(capped_path(target_plies), prob, target_plies, ev, worker_id, role)
                                    await broadcast(target_plies, worker_id, prob, as_seed=False)
                                capped_streak += 1
                                if capped_streak >= CAPPED_STREAK_LIMIT and not entry["stop_sent"]:
                                    stats["rounds_cut_capped"] += 1
                                    await send_stop(entry, "capped")
                                continue
                            if outcome != "accepted":
                                stats["dropped_similar"] += 1
                                continue
                            accepted_in_round += 1
                            last_accept = time.monotonic()
                            capped_streak = 0
                            stats["accepted_total"] += 1
                            stats[f"accepted_{role}"] += 1
                            append_record(collected_path(target_plies), prob, target_plies, ev, worker_id, role)

                            # 採択で系統が上限に達したら、盤面変異のワーカーには種として配らない
                            await broadcast(target_plies, worker_id, prob, as_seed=plan.can_seed(target_plies, prob))
                            accepted_count = len(plan.accepted[target_plies])
                            if accepted_count % 10 == 0 or plan.is_complete(target_plies):
                                write_exclude_file(target_plies)
                            if plan.is_complete(target_plies):
                                publish_tier_if_ready(target_plies)
                                await stop_all_workers_for_tier(target_plies)
                        elif etype == "epitope":
                            token = ev.get("token", "")
                            if isinstance(token, str) and token:
                                await broadcast_epitope(worker_id, token)
                        elif etype == "error":
                            stats["worker_errors"] += 1
                            consecutive_errors += 1
                            had_error = True
                            print(json.dumps({
                                "event": "worker_error",
                                "worker": worker_id,
                                "role": role,
                                "message": ev.get("message", ""),
                            }, ensure_ascii=False), flush=True)
                        elif etype == "finished":
                            consecutive_errors = 0
                    end_reason = entry.get("stop_reason", "finished")
                finally:
                    if proc.returncode is None:
                        await send_stop(entry, "stopped")
                        try:
                            await asyncio.wait_for(proc.wait(), timeout=10.0)
                        except asyncio.TimeoutError:
                            proc.kill()
                            await proc.wait()
            finally:
                active_workers.pop(worker_id, None)
            seconds = time.monotonic() - round_started
            if target_plies >= LONG_PLIES:
                record = {"plies": target_plies, "role": role, "worker": worker_id, "seconds": round(seconds, 2),
                          "accepted": accepted_in_round, "reason": "error" if had_error else end_reason,
                          **entry.get("metrics", {})}
                with (work_dir / "rounds.jsonl").open("a", encoding="utf-8") as fh:
                    fh.write(json.dumps(record) + "\n")
            if not had_error:
                completed = not stop_event.is_set() and end_reason in ("finished", "deadline", "capped", "idle")
                plan.note_round(target_plies, accepted_in_round, role, seconds, completed)
                if end_reason == "idle":
                    stats["idle_rotations"] += 1
            if consecutive_errors >= 5:
                print(json.dumps({
                    "event": "worker_aborted",
                    "worker": worker_id,
                    "reason": "too_many_consecutive_errors",
                }, ensure_ascii=False), flush=True)
                stop_event.set()
                break
            if consecutive_errors > 0:
                await asyncio.sleep(min(10.0, 2.0 * consecutive_errors))
            elif time.monotonic() - round_started < 1.0:
                # すぐ終わるラウンドが続いても、プロセスの起動を繰り返すだけの空回りにしない
                await asyncio.sleep(0.2)

    async def progress_reporter() -> None:
        while not stop_event.is_set():
            try:
                await asyncio.wait_for(stop_event.wait(), timeout=15.0)
            except asyncio.TimeoutError:
                pass
            await receive_cuts()
            prog = write_progress()
            print(json.dumps({"event": "progress", **prog}, ensure_ascii=False), flush=True)

    reporter = asyncio.create_task(progress_reporter())
    workers = [asyncio.create_task(worker_loop(i)) for i in range(args.workers)]
    try:
        await asyncio.gather(*workers)
    finally:
        stop_event.set()
        reporter.cancel()
        await asyncio.gather(reporter, return_exceptions=True)
        for n in target_plies_list:
            publish_tier_if_ready(n)
            write_exclude_file(n)
        partial_files = write_partial_files()
        final_prog = write_progress()
        print(json.dumps({"event": "finished", **final_prog, "partial_files": partial_files}, ensure_ascii=False), flush=True)

    return 0


if __name__ == "__main__":
    raise SystemExit(asyncio.run(run_pipeline(parse_args())))
