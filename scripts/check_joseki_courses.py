#!/usr/bin/env python3
"""同梱の定跡学習コース（data/courses）の指し手を USI エンジンで評価し、教材の将棋としての誤りを探す。

使い方:
  python3 scripts/check_joseki_courses.py                      # 全コースを内蔵の Shidare で調べる
  python3 scripts/check_joseki_courses.py castle_mino          # コースを指定する
  python3 scripts/check_joseki_courses.py --engine /path/to/YaneuraOu --option BookFile=no_book \\
      --option Threads=8 --nodes 3000000

調べること（docs/dev/joseki-study.md 9.2節）:
  正解   acceptedMoves が、最善手より --accepted-loss（既定 300）を超えて悪くないか
  悪手   commonMistakes が、最善手より --mistake-loss（既定 70）以上悪いか
  完成形 レッスンの完成形（goalPositionKeys）で、学習者の側が --goal-loss（既定 350）を超えて悪くないか

合法性・到達できるか・翻訳の欠けは shogiboardq-cli validate-courses と tst_joseki_courses が調べる。
評価値はエンジンと探索量で変わるので ctest には入れない。教材を足す・直すときに実行し、境目の手は強いエンジンで確かめる。

終了コード: 0 = 問題なし、1 = 基準に合わない手がある、2 = 実行できなかった
"""
from __future__ import annotations

import argparse
import json
import subprocess
import sys
from pathlib import Path

REPO = Path(__file__).resolve().parent.parent
MATE_SCORE = 30000


class EngineError(RuntimeError):
    pass


def parse_score(line: str) -> int | None:
    """info 行の評価値（手番側から見た値）。読み筋の1番目だけを使う。"""
    tokens = line.split()
    if "score" not in tokens:
        return None
    if "multipv" in tokens and tokens[tokens.index("multipv") + 1] != "1":
        return None
    index = tokens.index("score")
    kind, value = tokens[index + 1], tokens[index + 2]
    if kind == "cp":
        return int(value)
    return -MATE_SCORE if value.startswith("-") else MATE_SCORE


class Engine:
    def __init__(self, path: Path, options: list[str], nodes: int):
        self.nodes = nodes
        self.cache: dict[tuple[str, str], tuple[int, str]] = {}
        self.process = subprocess.Popen([str(path)], cwd=path.parent, stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, bufsize=1)
        self.send("usi")
        self.read_until("usiok")
        for option in ["USI_OwnBook=false", *options]:
            name, _, value = option.partition("=")
            self.send(f"setoption name {name} value {value}")
        self.send("isready")
        self.read_until("readyok")

    def send(self, command: str) -> None:
        self.process.stdin.write(command + "\n")

    def read_until(self, prefix: str) -> list[str]:
        lines = []
        for line in self.process.stdout:
            lines.append(line.strip())
            if line.startswith(prefix):
                return lines
        raise EngineError(f"エンジンが {prefix} を返さずに終了しました: {lines[-3:]}")

    def evaluate(self, key: str, move: str = "") -> tuple[int, str]:
        """局面 key（move があれば指した後）の、手番側から見た評価値と最善手。"""
        if (key, move) in self.cache:
            return self.cache[(key, move)]
        # 前の局面のハッシュが残ると、読み筋も評価値も出さずに bestmove だけを返すことがある
        self.send("usinewgame")
        self.send("isready")
        self.read_until("readyok")
        self.send(f"position sfen {key} 1" + (f" moves {move}" if move else ""))
        self.send(f"go nodes {self.nodes}")
        lines = self.read_until("bestmove")
        exact = bound = None
        for line in lines:
            if not line.startswith("info "):
                continue
            score = parse_score(line)
            if score is None:
                continue
            if "lowerbound" in line or "upperbound" in line:
                bound = score
            else:
                exact = score
        score = exact if exact is not None else bound
        if score is None:
            raise EngineError(f"評価値が返りませんでした: {key} {move}")
        self.cache[(key, move)] = (score, lines[-1].split()[1])
        return self.cache[(key, move)]

    def close(self) -> None:
        self.send("quit")
        try:
            self.process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.process.kill()


def check_course(folder: Path, engine: Engine, args: argparse.Namespace) -> int:
    course = json.loads((folder / "course.json").read_text(encoding="utf-8"))
    texts = json.loads((folder / "i18n" / "ja.json").read_text(encoding="utf-8"))
    problems = 0

    def report(is_problem: bool, label: str, move: str, detail: str, key: str, text_key: str) -> None:
        nonlocal problems
        problems += is_problem
        if is_problem or args.verbose:
            print(f"{'NG' if is_problem else 'ok'} {folder.name} {label} {move} {detail}\n"
                  f"     {texts.get(text_key, '')}\n     sfen {key} 1", flush=True)

    for key, node in course["positions"].items():
        moves = [("正解", m, m.get("noteKey", "")) for m in node.get("acceptedMoves", [])]
        moves += [("悪手", m, m.get("reasonKey", "")) for m in node.get("commonMistakes", [])]
        if not moves:
            continue
        best_score, best_move = engine.evaluate(key)
        for label, entry, text_key in moves:
            move = entry["move"]
            loss = 0 if move == best_move else best_score + engine.evaluate(key, move)[0]
            bad = loss > args.accepted_loss if label == "正解" else loss < args.mistake_loss
            report(bad, label, move, f"損 {loss}（最善 {best_move} {best_score:+d}）", key, text_key)

    for lesson in course["lessons"]:
        learner = "b" if lesson["learnerSide"] == "black" else "w"
        for key in lesson["goalPositionKeys"]:
            score, _ = engine.evaluate(key)
            if key.split()[1] != learner:
                score = -score
            report(score < -args.goal_loss, "完成形", lesson["id"], f"学習者から見て {score:+d}", key, lesson["goalKey"])
    return problems


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("courses", nargs="*", help="コースのフォルダ名（省略すると全部）")
    parser.add_argument("--directory", type=Path, default=REPO / "data" / "courses")
    parser.add_argument("--engine", type=Path, default=REPO / "build" / "Shidare" / "shidare")
    parser.add_argument("--option", action="append", default=[], metavar="NAME=VALUE", help="USI オプション（何度でも）")
    parser.add_argument("--nodes", type=int, default=500_000)
    parser.add_argument("--accepted-loss", type=int, default=300)
    parser.add_argument("--mistake-loss", type=int, default=70)
    parser.add_argument("--goal-loss", type=int, default=350)
    parser.add_argument("--verbose", action="store_true", help="基準に合う手も出す")
    args = parser.parse_args()

    folders = [args.directory / name for name in args.courses] or sorted(
        path.parent for path in args.directory.glob("*/course.json"))
    if not folders:
        print(f"コースがありません: {args.directory}", file=sys.stderr)
        return 2
    try:
        engine = Engine(args.engine.resolve(), args.option, args.nodes)
        try:
            problems = sum(check_course(folder, engine, args) for folder in folders)
        finally:
            engine.close()
    except (OSError, EngineError) as error:
        print(error, file=sys.stderr)
        return 2
    print(f"{len(folders)} コース: 基準に合わない手 {problems} 件")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
