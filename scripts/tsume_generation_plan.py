"""長手数の問題集の段階生成で、どの段をどの種で進めるかを決める。

プロセスの起動もファイルの読み書きもしない（generate_long_tsume_collections.py が使う）。

- 系統: 1つの系統（lineage_key）が段に占める題数に上限を置き、種は系統ごとに均等に選ぶ。
  系統の鍵は tsume_diversity.py に置かない（そのファイルのハッシュを、3〜13手詰の問題集の検証記録が
  diversity_filter_sha256 として持っているので、内容を変えない）。
- 段: 題数が目標に届かなくても、最低題数か時間の予算で次の段を始める。下の段の補充は少数のワーカーで続ける。
- 行き止まり: 採択のないラウンドが続いた段では、10〜20手短い段の問題から直接伸ばす役割を増やす。
"""
from __future__ import annotations

from collections import Counter, deque
from dataclasses import dataclass
import math
import operator
import time

from tsume_diversity import DiversityIndex, board_from_sfen, canonical, square
from tsume_role_schedule import LONG_PLIES, RoleSchedule
from tsume_surplus import remaining_hand

# 直接伸ばす役割の種にする段（目標より何手短いか）と、1手あたりのラウンドの長さ。
# 41手詰から61手詰を直接狙った計測では、最初の採択まで18分かかった（docs/dev/reports/tsume-generation-limit-2026-12-04.md）。
DIRECT_MIN_GAP = 10
DIRECT_MAX_GAP = 20
DIRECT_NEAREST_GAP = 6
DIRECT_SECONDS_PER_PLY = 120
# 1ラウンドに渡す種の数の下限（系統を分けて配るとき、種の少ない系統はこの数になるまで束ねる）
FOCUS_MIN_SEEDS = 8
# 系統の鍵に使う手数（最終手を除く末尾の手）。同梱と extra の問題集で数えて決めた:
# 末尾20手では59手詰の50題（末尾10手は全部同じ）が4つに分かれ、末尾8手なら1つにまとまる。
LINEAGE_TAIL = 8


def spread_long(problems, window=10):
    """tsume_diversity.spread と同じ出題順。直近の各題との距離を1度だけ計算する。"""
    remaining = [(p, p.geometry, deque(maxlen=window)) for p in sorted(problems, key=lambda p: p.line)]
    result = []
    best = 0
    while remaining:
        chosen, recent, _ = remaining.pop(best)
        result.append(chosen)
        farthest = -1
        for i, (_, geometry, distances) in enumerate(remaining):
            distances.append(sum(map(operator.ne, geometry, recent)))
            distance = min(distances)
            # 同点では元の行の辞書順を維持する。
            if distance > farthest:
                best, farthest = i, distance
    return result


def king_squares(problem):
    """開始局面の玉の位置と、手順を指し終えたときの玉の位置。"""
    board = board_from_sfen(problem.sfen)
    start = king = next(sq for sq, piece in board.items() if piece == "k")
    for move in problem.pv:
        if move[1] != "*" and square(move[:2]) == king:
            king = square(move[2:4])
    return start, king


def lineage_key(problem, tail=LINEAGE_TAIL):
    """系統の鍵。最終手を除いた末尾 tail 手を、詰め上がりの玉を原点にして左右反転を同一視したもの。

    類似作の鍵（tsume_diversity.Problem.keys）は手順の全体を見るので、詰め上がりが同じでも途中が違えば別の作品になる。
    系統は詰め上がりの形で束ねる。手順の手前に手を足しても変わらないので、伸ばした問題は親と同じ系統になる。
    """
    return canonical(problem.pv[-(tail + 1):-1], king_squares(problem)[1])


def lineage_metrics(problems):
    counts = Counter(lineage_key(p) for p in problems)
    total = len(problems)
    hhi = sum((c / total) ** 2 for c in counts.values()) if total > 0 else 0.0
    return {
        "lineages": len(counts),
        "largest_lineage": max(counts.values(), default=0),
        "hhi": round(hhi, 4),
    }


def attack_piece_count(problem):
    """開始局面の攻方駒総数（盤上＋持駒、玉を除く）。"""
    parts = problem.sfen.split()
    board_part = parts[0] if parts else ""
    hand_part = parts[2] if len(parts) > 2 else "-"
    board_atk = sum(1 for ch in board_part if ch in "PLNSGBR")
    hand_atk = 0
    if hand_part != "-":
        num = 0
        for ch in hand_part:
            if ch.isdigit():
                num = num * 10 + int(ch)
            else:
                if ch in "PLNSGBR":
                    hand_atk += num if num > 0 else 1
                num = 0
    return board_atk + hand_atk


def piece_efficiency(problem):
    """攻方駒1枚あたりの手数（高いほど疎・高効率な構造）。"""
    atk = attack_piece_count(problem)
    return len(problem.pv) / atk if atk > 0 else 0.0


def real_option_score(problem, target_plies, max_attack=20):
    """金融工学・空間経済学に基づく種の伸びしろ（リアルオプション価値＋非1筋空間補助）。"""
    atk = attack_piece_count(problem)
    eff = piece_efficiency(problem)
    atk_slack = max(0, max_attack - atk) / max(1, max_attack)
    file_, _ = king_squares(problem)[0]
    norm_file = min(file_, 10 - file_)
    spatial_bonus = 0.35 if norm_file >= 4 else (0.15 if norm_file == 3 else 0.0)
    remain_factor = math.sqrt(max(1, target_plies - len(problem.pv)) / max(2, target_plies))
    return atk_slack * min(5.0, eff) * remain_factor + spatial_bonus


def efficiency_metrics(problems):
    """集合の攻方駒数・駒効率（手数/攻方駒）・疎問題数（>=4.0手/枚）・非盤端玉数を返す。"""
    if not problems:
        return {"mean_attack_pieces": 0.0, "mean_efficiency": 0.0, "sparse_count": 0, "non_edge_king_count": 0}
    atks = [attack_piece_count(p) for p in problems]
    effs = [len(p.pv) / a if a > 0 else 0.0 for p, a in zip(problems, atks)]
    non_edge = sum(1 for p in problems if min(king_squares(p)[0][0], 10 - king_squares(p)[0][0]) >= 3)
    return {
        "mean_attack_pieces": round(sum(atks) / len(atks), 2),
        "mean_efficiency": round(sum(effs) / len(effs), 2),
        "sparse_count": sum(1 for e in effs if e >= 4.0),
        "non_edge_king_count": non_edge,
    }


def self_core_key(problem):
    """この問題自身が2手逆算された際に、子問題の core (pv[2:-1]) になる正規化キー。"""
    board = board_from_sfen(problem.sfen)
    king = next(sq for sq, piece in board.items() if piece == "k")
    return canonical(problem.pv[:-1], king)


def parent_core_key(problem):
    """長さ9以上の問題について、初手2手を進めた後の core (pv[2:-1]) 正規化キー。"""
    if len(problem.pv) < 9:
        return None
    board = board_from_sfen(problem.sfen)
    king = next(sq for sq, piece in board.items() if piece == "k")
    for move in problem.pv[:2]:
        dest = square(move[2:4])
        if move[1] == "*":
            piece = move[0]
        else:
            piece = board.pop(square(move[:2]))
            if piece == "k":
                king = dest
            if move.endswith("+"):
                piece = "+" + piece
        board[dest] = piece
    return canonical(problem.pv[2:-1], king)


def balanced_order(items, group_keys, rng):
    """items（優先順）を group_keys の順に入れ子で束ね、束から1つずつ順に取った並び。束の順は無作為。"""
    if not group_keys:
        return list(items)
    groups = {}
    for item in items:
        groups.setdefault(group_keys[0](item), []).append(item)
    queues = [deque(balanced_order(group, group_keys[1:], rng)) for group in groups.values()]
    rng.shuffle(queues)
    ordered = []
    while queues:
        for queue in queues:
            ordered.append(queue.popleft())
        queues = [queue for queue in queues if queue]
    return ordered


@dataclass(frozen=True)
class PlanOptions:
    plies: tuple            # 作る手数（昇順）
    count: int              # 段の目標題数
    workers: int
    min_count: int          # 次の段を始める題数
    tier_seconds: float = 0.0       # 段を始めてからこの時間がたてば、最低題数に届かなくても次の段を始める（0: 待つ）
    refill_workers: int = 0         # 先頭でない段の補充に回すワーカーの数
    max_lineage_share: float = 1.0  # 1つの系統が段の目標題数に占めてよい割合（1以上: 上限なし）
    stall_rounds: int = 0           # 採択のないラウンドがこの数だけ続くごとに、直接伸ばす役割を増やす（0: 増やさない）
    diversity: bool = True
    prefer_sparse: bool = False     # 疎・高効率育成モード（高駒効率の種・ドナーを優先する）
    splice_workers: int = 0         # 内蔵 df-pn による splice-tsume 専用ワーカー枠数（0: 無効）
    portfolio_economics: bool = True  # リアルオプション価値・空間分散による親種優先配分
    long_splice_workers: int | None = None
    adaptive_roles: bool = True

    @property
    def lineage_limit(self):
        """1つの系統が段に持てる題数。上限なしは None。"""
        if not 0 < self.max_lineage_share < 1:
            return None
        return max(1, math.ceil(self.count * self.max_lineage_share - 1e-9))


@dataclass(frozen=True)
class Assignment:
    role: str                 # retro_parent・mutate・grand・fresh・direct
    seeds: tuple = ()
    round_seconds: float = 0  # 0: 段の既定の長さ
    source_plies: int = 0     # direct の種にした段


class GenerationPlan:
    def __init__(self, options, rng, clock=time.monotonic):
        self.options = options
        self.rng = rng
        self.clock = clock
        self.accepted = {n: [] for n in options.plies}
        self.accepted_sfens = {n: set() for n in options.plies}
        self.lineage_counts = {n: Counter() for n in options.plies}
        self.empty_rounds = Counter()
        self._seeds = {}
        self._diversity = {n: DiversityIndex() for n in options.plies}
        self._used_parent_cores = {n: set() for n in options.plies}
        self._seed_usage = {n: Counter() for n in options.plies}
        self._splice_usage = {n: Counter() for n in options.plies}
        self._schedules = {n: RoleSchedule() for n in options.plies if n >= LONG_PLIES}
        self._direct_usage = {n: Counter() for n in options.plies}
        self._lineage_turns = {n: Counter() for n in options.plies}
        self._round_counter = Counter()
        self._opened_at = {}
        self._restored_seconds = {}
        self._lineages = {}
        self._kings = {}
        self._self_cores = {}
        self._efficiencies = {}

    # ---- 種と採択 ----

    def add_seed(self, problem):
        """作る段より短い手数の、はじめから渡す種。"""
        self._seeds.setdefault(len(problem.pv), []).append(problem)

    def pool(self, plies):
        """その手数の種にできる問題。作る段は採択した問題、それ以外ははじめに渡された種。"""
        return self.accepted.get(plies) or self._seeds.get(plies, [])

    def lineage(self, problem):
        key = self._lineages.get(problem)
        if key is None:
            key = self._lineages[problem] = lineage_key(problem)
        return key

    def register(self, plies, problem, enforce_cap=True):
        """採択できれば "accepted"。できなければ理由（"invalid"・"duplicate"・"lineage"・"similar"）。"""
        if len(problem.pv) != plies or remaining_hand(problem):
            return "invalid"
        if problem.sfen in self.accepted_sfens[plies]:
            return "duplicate"
        key = self.lineage(problem)
        limit = self.options.lineage_limit
        if enforce_cap and limit is not None and self.lineage_counts[plies][key] >= limit:
            return "lineage"
        if self.options.diversity and not self._diversity[plies].add(problem):
            return "similar"
        self.accepted_sfens[plies].add(problem.sfen)
        self.accepted[plies].append(problem)
        self.lineage_counts[plies][key] += 1
        core = parent_core_key(problem)
        if core is not None:
            self._used_parent_cores[plies].add(core)
        self.empty_rounds[plies] = 0
        return "accepted"

    def can_seed(self, plies, problem):
        """problem を plies の段の種にしてよいか（その系統が、段で上限に達していないか）。"""
        return not self._capped(plies, problem)

    def donor_sample(self, target_plies, limit=600, prefer_sparse=None):
        """De Bruijn エクソン辞書に渡すドナー問題の一覧（系統ごとに均等に最大 limit 題）。

        後半エクソン（種）より異系統の前半手順を豊富に供給できるよう、手元の全段（5手以上）の
        採択済み問題と初期種から、目標手数に近い段を優先しつつ系統均等に選ぶ。
        prefer_sparse が真なら高駒効率（疎）なドナーを優先する。
        """
        if limit <= 0:
            return ()
        sparse = self.options.prefer_sparse if prefer_sparse is None else bool(prefer_sparse)
        tiers = sorted(
            (n for n in set(self._seeds) | set(self.accepted) if n >= 5 and self.pool(n)),
            key=lambda n: (abs(n - target_plies), -n),
        )
        seen_sfens = set()
        candidates = []
        for n in tiers:
            for prob in self.pool(n):
                if prob.sfen not in seen_sfens:
                    seen_sfens.add(prob.sfen)
                    candidates.append(prob)
        if not candidates:
            return ()
        if sparse:
            candidates.sort(key=lambda p: (-round(self._efficiency(p), 2), self.rng.random()))
        return tuple(balanced_order(candidates, (self.lineage, self._start_king), self.rng)[:limit])

    def splice_seeds(self, target_plies, limit=250):
        """splice-tsume ワーカー用の後半エクソン群（目標より 2〜20 手短い段から系統均等・高効率優先）。"""
        if limit <= 0:
            return ()
        shorter = sorted(
            (n for n in set(self._seeds) | set(self.accepted)
             if max(5, target_plies - 20) <= n <= target_plies - 2 and self.pool(n)),
            reverse=True,
        )
        if target_plies >= LONG_PLIES:
            return self._mixed_suffixes(target_plies, shorter, limit)
        seen_sfens = set()
        candidates = []
        for n in shorter:
            for prob in self.pool(n):
                if not self._capped(target_plies, prob) and prob.sfen not in seen_sfens:
                    seen_sfens.add(prob.sfen)
                    candidates.append(prob)
        if not candidates:
            return ()
        if self.options.prefer_sparse:
            candidates.sort(key=lambda p: (-round(self._efficiency(p), 2), -len(p.pv), self.rng.random()))
        elif self.options.portfolio_economics:
            candidates.sort(
                key=lambda p: (
                    -len(p.pv),
                    -round(real_option_score(p, target_plies), 3),
                    self.rng.random(),
                )
            )
        else:
            candidates.sort(key=lambda p: (-len(p.pv), -round(self._efficiency(p), 2), self.rng.random()))
        return tuple(balanced_order(candidates, (self.lineage, self._start_king), self.rng)[:limit])

    def _mixed_suffixes(self, target, tiers, limit):
        """4〜8手の前置きを優先。長い4段に8割、残りに2割を回し、不足分は融通する。"""
        usage = self._splice_usage[target]
        used = self._used_parent_cores[target]
        groups = {True: [], False: []}
        for tier in tiers:
            pool = [p for p in self.pool(tier) if not self._capped(target, p)]
            if not pool:
                continue
            self.rng.shuffle(pool)
            # 2手追加で既出になる親も、中割りには使えるので末尾へ回す。
            pool.sort(key=lambda p: (tier == target - 2 and self.options.diversity and self._self_core(p) in used,
                                     usage[p.sfen]))
            groups[tier >= target - 8].append(deque(pool))
        near = groups[True]
        if near and len(near[0][0].pv) == target - 2:
            near.append(near.pop(0))
        result, seen = [], set()
        while len(result) < limit and any(groups.values()):
            prefer_near = len(result) % 5 != 4
            queues = groups[prefer_near] or groups[not prefer_near]
            queue = queues.pop(0)
            p = queue.popleft()
            if queue:
                queues.append(queue)
            if p.sfen not in seen:
                result.append(p)
                seen.add(p.sfen)
                usage[p.sfen] += 1
        return tuple(result)

    # ---- 段 ----

    def is_complete(self, plies):
        return len(self.accepted[plies]) >= self.options.count

    def open_seconds(self, plies):
        opened = self._opened_at.get(plies)
        return 0.0 if opened is None else self.clock() - opened

    def is_passed(self, plies):
        """次の段を始めてよいか（最低題数に届いたか、時間の予算を使い切った）。"""
        if len(self.accepted[plies]) >= self.options.min_count:
            return True
        budget = self.options.tier_seconds
        return budget > 0 and plies in self._opened_at and self.open_seconds(plies) >= budget

    def open_tiers(self):
        """始めてよい段。最初の段と、手前の段がすべて is_passed の段。"""
        tiers = []
        for plies in self.options.plies:
            self._opened_at.setdefault(plies, self.clock() - self._restored_seconds.get(plies, 0.0))
            tiers.append(plies)
            if not self.is_passed(plies):
                break
        return tiers

    def tier_for_worker(self, active=()):
        """ラウンドを始めるワーカーの段。active は動いているほかのワーカーの (段, 役割)。全部の段がそろっていれば None。

        題数のそろっていない段のうち、いちばん長い段（先頭）に大半のワーカーを回し、
        それより短い段の補充には refill_workers 台までを回す。
        """
        pending = [plies for plies in self.open_tiers() if not self.is_complete(plies)]
        if not pending:
            return None
        # 種のない段（すべての系統が上限に達した段など）は補充しない
        frontier, lower = pending[-1], [tier for tier in pending[:-1] if self._workable(tier)]
        if lower:
            if frontier >= LONG_PLIES and not self._workable(frontier) and not self._direct_sources(frontier):
                return lower[-1]
            busy = Counter(tier for tier, _ in active)
            if sum(busy[tier] for tier in lower) < self.options.refill_workers:
                # 手の空いている段、採択の続いている段、長い段の順
                return min(lower, key=lambda tier: (busy[tier], self.empty_rounds[tier], -tier))
        return frontier

    def note_round(self, plies, accepted_in_round, role=None, seconds=0, completed=True):
        """中断した枠も採択効率には算入する。行き止まり判定には完走した枠だけを使う。"""
        if completed and accepted_in_round == 0:
            self.empty_rounds[plies] += 1
        if plies in self._schedules and role:
            self._schedules[plies].finish(role, accepted_in_round, seconds)

    def schedule_state(self):
        """採択済み集合は従来どおり collected から復元。配った種と成績だけを別に保存する。"""
        return {str(n): {"usage": dict(self._seed_usage[n]), "splice_usage": dict(self._splice_usage[n]),
                         "direct_usage": dict(self._direct_usage[n]), "schedule": schedule.state()}
                for n, schedule in self._schedules.items()}

    def restore_schedule(self, data):
        if not isinstance(data, dict):
            return
        for n, schedule in self._schedules.items():
            saved = data.get(str(n))
            if not isinstance(saved, dict):
                continue
            schedule.restore(saved.get("schedule"))
            for key, table in (("usage", self._seed_usage), ("splice_usage", self._splice_usage),
                               ("direct_usage", self._direct_usage)):
                entries = saved.get(key)
                if not isinstance(entries, dict):
                    continue
                for sfen, count in entries.items():
                    if not isinstance(count, int) or count < 0:
                        continue
                    if key == "direct_usage":
                        if str(sfen).isdigit() and len(str(sfen)) <= 3:
                            table[n][int(sfen)] = count
                    elif isinstance(sfen, str):
                        table[n][sfen] = count

    def stall_level(self, plies):
        rounds = self.options.stall_rounds
        return self.empty_rounds[plies] // rounds if rounds > 0 else 0

    def restore(self, plies, open_seconds, empty_rounds):
        """再開するとき、前回までに段にかけた時間と、採択のないラウンドの数を引き継ぐ。"""
        self._restored_seconds[plies] = max(0.0, open_seconds)
        self.empty_rounds[plies] = max(0, empty_rounds)

    def tier_status(self, plies):
        counts = self.lineage_counts[plies]
        accepted = len(self.accepted[plies])
        return {
            "accepted": accepted,
            "remaining": max(0, self.options.count - accepted),
            "open": plies in self._opened_at,
            "passed": self.is_passed(plies),
            "lineages": len(counts),
            "largest_lineage": max(counts.values(), default=0),
            "empty_rounds": self.empty_rounds[plies],
            "open_seconds": round(self.open_seconds(plies), 1),
            **({"roles": self._schedules[plies].summary()} if plies in self._schedules else {}),
        }

    # ---- 役割と種 ----

    def assignment(self, plies, worker_id, batch_size, active=()):
        """ラウンドの役割と種。active は動いているほかのワーカーの (段, 役割)。"""
        workers = max(1, self.options.workers)
        if plies >= LONG_PLIES:
            return self._long_assignment(plies, batch_size, active)
        if self.options.splice_workers > 0 and plies >= 15:
            running_splice = sum(1 for tier, role in active if tier == plies and role == "splice")
            if running_splice < self.options.splice_workers:
                splice_pool = self.splice_seeds(plies, batch_size)
                if splice_pool and self.donor_sample(plies, 1):
                    return Assignment("splice", splice_pool)
        parents, same, grand = self._candidates(plies)

        level = self.stall_level(plies)
        starved = not parents and not same
        if level > 0 or starved:
            usage = self._seed_usage[plies]
            if any(usage[p.sfen] == 0 for p in parents):
                # 補充で増えた、まだ試していない親を先に試す
                return Assignment("retro_parent", self._pick(plies, parents, batch_size, count_usage=True))
            # 親も同じ手数の問題もない段は、はじめから直接伸ばす役割を混ぜる
            share = min(max(level, 2 if starved else 0), 3) / 3
            tier_workers = 1 + sum(1 for tier, _ in active if tier == plies)
            running = sum(1 for tier, role in active if tier == plies and role == "direct")
            if running < math.ceil(tier_workers * share - 1e-9):
                direct = self._direct(plies, batch_size)
                if direct is not None:
                    return direct

        # ワーカーごとに戦略を役割分担する（同手数複合変異・未消化親種逆算・2段逆算・0手新規構築）
        slot = (worker_id + (self._round_counter[plies] // workers)) % workers
        self._round_counter[plies] += 1

        if slot == workers - 1 and workers >= 8:
            return Assignment("fresh")
        if grand and slot == workers - 2 and workers >= 6:
            return Assignment("grand", self._pick(plies, grand, batch_size))

        # 残りのスロットを mutate と retro_parent に配分する。採択済み同手数が貯まるにつれ、
        # 同手数からのステッピングストーン変異ワーカーの割合を自動拡大する
        usable = max(1, workers - (2 if workers >= 8 else (1 if workers >= 6 else 0)))
        if len(same) >= 250:
            # 15手詰の親種枯渇後や終盤は mutate に最大集中（retro_parent は1〜2台残す）
            retro_keep = 1 if (plies == 15 or len(parents) < 300) else 2
            mutate_quota = max(1, usable - retro_keep) if parents else usable
        elif len(same) >= 100:
            mutate_quota = max(1, (usable * 2) // 3)
        elif len(same) >= 24:
            mutate_quota = max(1, usable // 3)
        else:
            mutate_quota = 0
        if not parents and same:
            mutate_quota = usable

        if len(same) >= 16 and slot < mutate_quota:
            return Assignment("mutate", self._pick(plies, same, batch_size))
        if parents:
            return Assignment("retro_parent", self._pick(plies, parents, batch_size, count_usage=True))
        if same:
            return Assignment("mutate", self._pick(plies, same, batch_size))
        if grand:
            return Assignment("grand", self._pick(plies, grand, batch_size))
        return self._direct(plies, batch_size) or Assignment("fresh")

    def _long_assignment(self, plies, batch_size, active):
        running = Counter(role for n, role in active if n == plies)
        parents, same, grand = self._candidates(plies)
        sources = {"grand": grand, "mutate": same, "retro_parent": parents}
        available = {role for role, pool in sources.items() if pool}
        limit = self.options.long_splice_workers
        if limit is None:
            limit = self.options.splice_workers
        if limit > 0 and any(self.pool(n) for n in range(plies - 2, plies - 21, -2)):
            available.add("splice")
        if (not parents and not same) or self.stall_level(plies):
            if self._direct_sources(plies):
                available.add("direct")
                if not parents and not same and running["direct"] < math.ceil((sum(running.values()) + 1) * 2 / 3):
                    return self._direct(plies, batch_size)
        schedule = self._schedules[plies]
        while available:
            role = schedule.choose(available, running, limit, self.options.adaptive_roles)
            if role == "splice":
                seeds = self.splice_seeds(plies, max(300, batch_size))
                if seeds:
                    return Assignment(role, seeds)
                available.remove(role)
            elif role in sources:
                return Assignment(role, self._pick(plies, sources[role], batch_size, count_usage=True))
            else:
                break
        return self._direct(plies, batch_size)

    def _candidates(self, plies):
        """2手短い段の親（まだ子を生んでいないもの）・同じ手数の採択済み・4手短い段の問題。

        系統が上限に達した問題は種にしない（伸ばした問題は同じ系統になり、採択されない）。
        """
        used_cores = self._used_parent_cores[plies]
        parents = [p for p in self.pool(plies - 2)
                   if not self._capped(plies, p) and (not self.options.diversity or self._self_core(p) not in used_cores)]
        same = [p for p in self.accepted[plies] if not self._capped(plies, p)]
        grand = [p for p in self.pool(plies - 4) if not self._capped(plies, p)]
        return parents, same, grand

    def _workable(self, plies):
        """上限に達していない系統の種が残っているか。"""
        if any(self._candidates(plies)):
            return True
        return any(not self._capped(plies, p) for source in self._direct_sources(plies) for p in self.pool(source))

    def _capped(self, plies, problem):
        """problem を伸ばした問題の系統が、plies の段で上限に達しているか。"""
        limit = self.options.lineage_limit
        if limit is None or len(problem.pv) <= LINEAGE_TAIL:
            return False
        return self.lineage_counts[plies][self.lineage(problem)] >= limit

    def _self_core(self, problem):
        key = self._self_cores.get(problem)
        if key is None:
            key = self._self_cores[problem] = self_core_key(problem)
        return key

    def _efficiency(self, problem):
        eff = self._efficiencies.get(problem)
        if eff is None:
            eff = self._efficiencies[problem] = piece_efficiency(problem)
        return eff

    def _start_king(self, problem):
        """開始局面の玉の位置（左右反転は同じ扱い）。"""
        key = self._kings.get(problem)
        if key is None:
            file, rank = king_squares(problem)[0]
            key = self._kings[problem] = (min(file, 10 - file), rank)
        return key

    def _pick(self, plies, candidates, batch_size, count_usage=False, focus=True):
        """系統ごとに均等に、系統の中では玉の初期位置ごとに均等に選ぶ。count_usage なら使った回数の少ない種から。

        focus なら、系統をワーカーの数で分けて、順番の回ってきた系統の種だけを渡す。どのワーカーにも全部の系統を
        混ぜて渡すと、どのワーカーのビームも伸ばしやすい系統で埋まり、その系統が上限に達した後の証明が無駄になる。
        """
        usage = self._seed_usage[plies]
        if focus:
            by_lineage = {}
            for problem in candidates:
                by_lineage.setdefault(self.lineage(problem), []).append(problem)
            turns = self._lineage_turns[plies]
            per_round = math.ceil(len(by_lineage) / max(1, self.options.workers))
            candidates, taken = [], 0

            def priority(key):
                if plies >= LONG_PLIES:
                    # 再開直後も未試行の種を含む系統を優先する。
                    return min(usage[p.sfen] for p in by_lineage[key]), turns[key], self.rng.random()
                return turns[key], self.rng.random()

            for key in sorted(by_lineage, key=priority):
                if taken >= per_round and len(candidates) >= min(FOCUS_MIN_SEEDS, batch_size):
                    break
                turns[key] += 1
                taken += 1
                candidates += by_lineage[key]
        if self.options.prefer_sparse:
            ordered = sorted(
                candidates,
                key=lambda p: (usage[p.sfen] if count_usage else 0, -round(self._efficiency(p), 2), self.rng.random()),
            )
        elif self.options.portfolio_economics:
            ordered = sorted(
                candidates,
                key=lambda p: (
                    usage[p.sfen] if count_usage else 0,
                    -round(real_option_score(p, plies), 3),
                    self.rng.random(),
                ),
            )
        else:
            ordered = sorted(candidates, key=lambda p: (usage[p.sfen] if count_usage else 0, self.rng.random()))
        chosen = balanced_order(ordered, (self.lineage, self._start_king), self.rng)[:batch_size]
        if count_usage:
            for problem in chosen:
                usage[problem.sfen] += 1
        return tuple(chosen)

    def _direct_sources(self, plies):
        """直接伸ばす種にできる段。10〜20手短い段がなければ、6手以上短い段のうちいちばん近い段。"""
        shorter = sorted(m for m in set(self._seeds) | set(self.accepted)
                         if m <= plies - DIRECT_NEAREST_GAP and self.pool(m))
        return [m for m in shorter if plies - DIRECT_MAX_GAP <= m <= plies - DIRECT_MIN_GAP] or shorter[-1:]

    def _direct(self, plies, batch_size):
        """10〜20手短い段の問題を種に、目標の手数まで直接伸ばす。種にできる段がなければ None。"""
        sources = self._direct_sources(plies)
        if not sources:
            return None
        # まだ使っていない段、系統の多い段の順に回す
        used = self._direct_usage[plies]
        source = min(sources, key=lambda m: (used[m], -len({self.lineage(p) for p in self.pool(m)}), m))
        used[source] += 1
        pool = self.pool(source)
        seeds = [p for p in pool if not self._capped(plies, p)] or pool
        # 長く伸ばす間に詰め上がりの形も変わるので、系統は分けずに混ぜて渡す
        return Assignment("direct", self._pick(plies, seeds, batch_size, count_usage=True, focus=False),
                          round_seconds=(plies - source) * DIRECT_SECONDS_PER_PLY, source_plies=source)
