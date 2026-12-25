#!/usr/bin/env python3
"""同梱の定跡学習コース（data/courses）に、手順前後の正解を足す。

コースの手順のうち、自分の手の順番を入れ替えても同じ形に着く指し方を探し、USI エンジンで確かめてから
course.json に書く。前に足した手順前後は消して作り直すので、手順を変えたら何度でも実行してよい。

使い方:
  python3 scripts/joseki_transpositions.py                     # 全コース（内蔵の Shidare）
  python3 scripts/joseki_transpositions.py castle_mino --dry-run
  python3 scripts/joseki_transpositions.py --engine /path/to/YaneuraOu --option BookFile=no_book \\
      --option Threads=8 --nodes 1000000

正解にする条件（docs/dev/joseki-study.md 3.5節）:
  - 相手がコースと同じ順に応じて、残りの手を指せばコースの手順に戻る（先に指せるのは2手先の自分の手まで）
  - どの手も、動かす駒と取る駒がコースと同じ。取る手・取られる手の前後は入れ替えない
  - 先に指す手が、コースの手より --loss（既定 80）を超えて悪くない
  - 戻るまでの局面で、残りの手のどれかが最善手より --pending-loss（既定 200）を超えて悪くない
  - よくある悪手（commonMistakes）に挙げた手ではない
"""
from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from check_joseki_courses import REPO, Engine, EngineError

WINDOW = 2  # 先に指せるのは、まだ指していない最初の手から何手先の自分の手までか
HAND_ORDER = "RBGSNLPrbgsnlp"
GOLD = [(-1, -1), (0, -1), (1, -1), (-1, 0), (1, 0), (0, 1)]
KING = GOLD + [(-1, 1), (1, 1)]
DIAGONAL = [(-1, -1), (1, -1), (-1, 1), (1, 1)]
STRAIGHT = [(0, -1), (0, 1), (-1, 0), (1, 0)]
STEPS = {"P": [(0, -1)], "N": [(-1, -2), (1, -2)], "S": DIAGONAL + [(0, -1)], "G": GOLD, "K": KING,
         "+P": GOLD, "+L": GOLD, "+N": GOLD, "+S": GOLD, "+B": STRAIGHT, "+R": DIAGONAL}
SLIDES = {"L": [(0, -1)], "B": DIAGONAL, "R": STRAIGHT, "+B": DIAGONAL, "+R": STRAIGHT}


class Board:
    """手数を除いた SFEN（局面キー）から作る局面。決まった手を指せるかだけを調べる。"""

    def __init__(self, key: str):
        board, self.side, hands = key.split()[:3]
        self.squares: dict[tuple[int, int], str] = {}
        for rank, row in enumerate(board.split("/"), 1):
            file, promoted = 9, ""
            for c in row:
                if c == "+":
                    promoted = "+"
                elif c.isdigit():
                    file -= int(c)
                else:
                    self.squares[(file, rank)] = promoted + c
                    promoted = ""
                    file -= 1
        self.hands: dict[str, int] = {}
        count = ""
        for c in "" if hands == "-" else hands:
            if c.isdigit():
                count += c
            else:
                self.hands[c] = int(count or 1)
                count = ""

    def key(self) -> str:
        rows = []
        for rank in range(1, 10):
            row, empty = "", 0
            for file in range(9, 0, -1):
                piece = self.squares.get((file, rank))
                if piece is None:
                    empty += 1
                    continue
                row += (str(empty) if empty else "") + piece
                empty = 0
            rows.append(row + (str(empty) if empty else ""))
        hands = "".join((str(self.hands[c]) if self.hands[c] > 1 else "") + c for c in HAND_ORDER if self.hands.get(c))
        return f"{'/'.join(rows)} {self.side} {hands or '-'}"

    @staticmethod
    def is_black(piece: str) -> bool:
        return piece[-1].isupper()

    def reaches(self, origin: tuple[int, int], target: tuple[int, int]) -> bool:
        piece = self.squares[origin]
        sign = 1 if self.is_black(piece) else -1
        kind = piece.upper()
        for dx, dy in STEPS.get(kind, []):
            if (origin[0] + dx, origin[1] + dy * sign) == target:
                return True
        for dx, dy in SLIDES.get(kind, []):
            x, y = origin[0] + dx, origin[1] + dy * sign
            while 1 <= x <= 9 and 1 <= y <= 9:
                if (x, y) == target:
                    return True
                if (x, y) in self.squares:
                    break
                x, y = x + dx, y + dy * sign
        return False

    def in_check(self, black: bool) -> bool:
        king = "K" if black else "k"
        square = next((s for s, p in self.squares.items() if p == king), None)
        return square is not None and any(
            self.is_black(p) != black and self.reaches(s, square) for s, p in self.squares.items())

    def play(self, usi: str) -> tuple[Board, str, str] | None:
        """指した後の局面・動かした駒・取った駒。指せなければ None（コースにある手だけを調べるので打ち歩詰めは見ない）。"""
        black = self.side == "b"
        target = (int(usi[2]), ord(usi[3]) - 96)
        captured = self.squares.get(target, "")
        after = Board(self.key())
        if usi[1] == "*":
            piece = usi[0] if black else usi[0].lower()
            if captured or not self.hands.get(piece):
                return None
            if piece in "Pp" and any(self.squares.get((target[0], r)) == piece for r in range(1, 10)):
                return None
            after.hands[piece] -= 1
            after.squares[target] = piece
        else:
            origin = (int(usi[0]), ord(usi[1]) - 96)
            piece = self.squares.get(origin, "")
            if not piece or self.is_black(piece) != black or (captured and self.is_black(captured) == black):
                return None
            if not self.reaches(origin, target):
                return None
            if captured:
                hand = captured[-1].swapcase()
                after.hands[hand] = after.hands.get(hand, 0) + 1
            del after.squares[origin]
            after.squares[target] = ("+" if usi.endswith("+") else "") + piece
        if after.in_check(black):
            return None
        after.side = "w" if black else "b"
        return after, piece, captured


def remove_generated(course: dict) -> None:
    positions = course["positions"]
    for key in [key for key, node in positions.items() if node.get("transposed")]:
        del positions[key]
    for node in positions.values():
        if "acceptedMoves" in node:
            node["acceptedMoves"] = [m for m in node["acceptedMoves"] if not m.get("transposition")]


def lines_of(course: dict, lesson: dict) -> list[list[str]]:
    """開始局面からゴールまでの、教材にあるすべての手順（別解と相手の別の応手を含む）。"""
    lines: list[list[str]] = []

    def follow(board: Board, moves: list[str], seen: set[str]) -> None:
        key = board.key()
        if key in lesson["goalPositionKeys"]:
            lines.append(moves)
            return
        node = course["positions"][key]
        for entry in node.get("acceptedMoves", []) + node.get("opponentReplies", []):
            after = board.play(entry["move"])
            assert after, (key, entry["move"])
            if after[0].key() not in seen:
                follow(after[0], [*moves, entry["move"]], seen | {after[0].key()})

    start = " ".join(lesson["startSfen"].split()[:3])
    follow(Board(start), [], {start})
    return lines


class Generator:
    def __init__(self, course: dict, engine: Engine, args: argparse.Namespace):
        self.course = course
        self.engine = engine
        self.args = args
        self.base = dict(course["positions"])
        self.goals = {g for lesson in course["lessons"] for g in lesson["goalPositionKeys"]}
        self.nodes: dict[str, dict[str, dict]] = {}      # 足す局面 → 手 → 登録する内容
        self.early: dict[str, dict[str, dict]] = {}      # コースの局面 → 先に指せる手 → 登録する内容
        self.rejected: list[str] = []

    def value(self, key: str, move: str) -> int:
        """手番側から見た、move を指した後の評価値。"""
        best, best_move = self.engine.evaluate(key)
        return best if move == best_move else -self.engine.evaluate(key, move)[0]

    def entry_of(self, key: str, move: str) -> dict:
        node = self.base[key]
        return next(e for e in node.get("acceptedMoves", []) + node.get("opponentReplies", []) if e["move"] == move)

    def add_line(self, lesson: dict, moves: list[str]) -> None:
        learner = "b" if lesson["learnerSide"] == "black" else "w"
        boards, effects = [Board(" ".join(lesson["startSfen"].split()[:3]))], []
        for move in moves:
            board, piece, captured = boards[-1].play(move)
            boards.append(board)
            effects.append((piece, captured))
        turns = [i for i in range(len(moves)) if boards[i].side == learner]
        failed: set[tuple[int, frozenset[int]]] = set()

        def settle(ply: int, played: frozenset[int], board: Board) -> bool:
            """ply 手目までの局面 board（自分の手は played を指した）から、残りの手でコースに戻れるなら局面を登録する。"""
            key = board.key()
            if key in self.base or key in self.goals:
                return True
            if ply >= len(moves) or (ply, played) in failed:
                return False
            if board.side != learner:
                after = board.play(moves[ply])
                if after and after[1:] == effects[ply] and not after[2] and settle(ply + 1, played, after[0]):
                    source = self.entry_of(boards[ply].key(), moves[ply])
                    self.nodes.setdefault(key, {}).setdefault(moves[ply], {**source})
                    return True
                failed.add((ply, played))
                return False

            pending = [t for t in turns if t not in played]
            choices = []
            for turn in [t for t in pending if t in turns[: turns.index(pending[0]) + WINDOW + 1]]:
                after = board.play(moves[turn])
                if after and after[1:] == effects[turn] and not after[2]:
                    choices.append((turn, after[0]))
            if not choices:
                failed.add((ply, played))
                return False
            best = self.engine.evaluate(key)[0]
            values = {turn: self.value(key, moves[turn]) for turn, _ in choices}
            top = max(values.values())
            settled = False
            if best - top <= self.args.pending_loss:
                for turn, after in choices:
                    if top - values[turn] > self.args.loss or not settle(ply + 1, played | {turn}, after):
                        continue
                    source = self.entry_of(boards[turn].key(), moves[turn])
                    entry = {**source, "primary": not settled}
                    if turn != pending[0]:
                        entry = {"move": moves[turn], "primary": not settled, "transposition": True}
                    self.nodes.setdefault(key, {}).setdefault(moves[turn], entry)
                    settled = True
            if not settled:
                failed.add((ply, played))
            return settled

        for number, ply in enumerate(turns):
            key = boards[ply].key()
            node = self.base[key]
            known = {m["move"] for m in node["acceptedMoves"]} | {m["move"] for m in node.get("commonMistakes", [])}
            if effects[ply][1]:
                continue
            for turn in turns[number + 1: number + 1 + WINDOW]:
                move = moves[turn]
                if move in known or move in self.early.get(key, {}):
                    continue
                after = boards[ply].play(move)
                if not after or after[1:] != effects[turn] or after[2]:
                    continue
                loss = self.value(key, moves[ply]) - self.value(key, move)
                if loss > self.args.loss:
                    self.rejected.append(f"{lesson['id']} {moves[ply]} の前の {move}: 損 {loss}")
                    continue
                if settle(ply + 1, frozenset([*turns[:number], turn]), after[0]):
                    self.early.setdefault(key, {})[move] = {"move": move, "primary": False, "transposition": True}
                else:
                    self.rejected.append(f"{lesson['id']} {moves[ply]} の前の {move}: コースに戻れない")

    def apply(self) -> None:
        for key, moves in self.early.items():
            self.base[key]["acceptedMoves"].extend(moves.values())
        reachable = self.reachable()
        for key, moves in self.nodes.items():
            if key not in reachable:
                continue
            entries = list(moves.values())
            if any("weight" in e for e in entries):
                self.course["positions"][key] = {"transposed": True, "opponentReplies": entries}
                continue
            # 正解の筆頭（ヒントで示す手）は1つ
            first = next((e for e in entries if e.get("primary")), entries[0])
            for entry in entries:
                entry["primary"] = entry is first
            self.course["positions"][key] = {"transposed": True, "acceptedMoves": entries}

    def reachable(self) -> set[str]:
        queue = [Board(key).play(move)[0] for key, moves in self.early.items() for move in moves]
        seen: set[str] = set()
        while queue:
            board = queue.pop()
            key = board.key()
            if key in seen or key not in self.nodes:
                continue
            seen.add(key)
            queue += [board.play(move)[0] for move in self.nodes[key]]
        return seen


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("courses", nargs="*", help="コースのフォルダ名（省略すると全部）")
    parser.add_argument("--directory", type=Path, default=REPO / "data" / "courses")
    parser.add_argument("--engine", type=Path, default=REPO / "build" / "Shidare" / "shidare")
    parser.add_argument("--option", action="append", default=[], metavar="NAME=VALUE", help="USI オプション（何度でも）")
    parser.add_argument("--nodes", type=int, default=500_000)
    parser.add_argument("--loss", type=int, default=80)
    parser.add_argument("--pending-loss", type=int, default=200)
    parser.add_argument("--dry-run", action="store_true", help="course.json に書かない")
    parser.add_argument("--verbose", action="store_true", help="正解にしなかった手も出す")
    args = parser.parse_args()

    folders = [args.directory / name for name in args.courses] or sorted(
        path.parent for path in args.directory.glob("*/course.json"))
    try:
        engine = Engine(args.engine.resolve(), args.option, args.nodes)
        try:
            for folder in folders:
                path = folder / "course.json"
                course = json.loads(path.read_text(encoding="utf-8"))
                remove_generated(course)
                generator = Generator(course, engine, args)
                for lesson in course["lessons"]:
                    for line in lines_of(course, lesson):
                        generator.add_line(lesson, line)
                generator.apply()
                early = sum(len(moves) for moves in generator.early.values())
                added = sum(1 for node in course["positions"].values() if node.get("transposed"))
                print(f"{folder.name}: 手順前後の正解 {early} 手、足した局面 {added}", flush=True)
                if args.verbose:
                    print("".join(f"  × {line}\n" for line in dict.fromkeys(generator.rejected)), end="", flush=True)
                if not args.dry_run:
                    path.write_text(json.dumps(course, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        finally:
            engine.close()
    except (OSError, EngineError) as error:
        print(error, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
