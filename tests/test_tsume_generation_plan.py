"""長手数の問題集の段階生成の計画（系統の上限・次の段を始める条件・行き止まりでの種の切り替え）の確認。"""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import random
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))
from generate_long_tsume_collections import audited_cut, parse_args, plan_options
from tsume_diversity import Problem, select, spread
from tsume_generation_plan import (DIRECT_SECONDS_PER_PLY, GenerationPlan, PlanOptions, attack_piece_count,
                                   balanced_order, efficiency_metrics, lineage_key, lineage_metrics, piece_efficiency,
                                   real_option_score, spread_long)
from test_tsume_diversity import LINE_722, LINE_723, transform
from tsume_surplus import remaining_hand

# variant ごとに、手前の飛車が往復する段の組（開始局面も変わる）
HEAD_RANKS = ("gf", "ed", "cb")


def make_problem(plies, family, variant):
    """系統（family）と系統の中の別作（variant）を指定して作る、玉と飛車2枚が往復するだけの手順。

    詰将棋としては成り立たないが、手順の再生（駒の持ち主）と、類似作・系統の鍵を確かめるには足りる。
    末尾（最後の攻方5手）は family の筋の飛車が動き、それより前は variant の筋の飛車が動く。
    手順は後ろから決めるので、同じ family・variant の長い手順は、短い手順の手前に手を足したものになる。
    """
    attacker_moves = (plies + 1) // 2
    defender_moves = plies // 2
    head_file = variant % 9 + 1
    near, far = HEAD_RANKS[variant // 9]

    def attacker(back):  # back: 最終手から数えた攻方の手の番号
        if back < 5:
            return f"{family}i{family}h" if back % 2 == 0 else f"{family}h{family}i"
        return f"{head_file}{near}{head_file}{far}" if back % 2 == 1 else f"{head_file}{far}{head_file}{near}"

    def defender(back):
        return "4a5a" if back % 2 == 0 else "5a4a"

    pv = []
    for index in range(plies):
        if index % 2 == 0:
            pv.append(attacker(attacker_moves - 1 - index // 2))
        else:
            pv.append(defender(defender_moves - 1 - index // 2))
    board = {(int(pv[1][0]), 0): "k", (family, 8): "R"}
    if attacker_moves > 5:
        first_head = attacker(attacker_moves - 1)
        board[(int(first_head[0]), ord(first_head[1]) - ord("a"))] = "R"
    rows = []
    for rank in range(9):
        row, blanks = "", 0
        for file in range(9, 0, -1):
            if (file, rank) not in board:
                blanks += 1
                continue
            row += (str(blanks) if blanks else "") + board[(file, rank)]
            blanks = 0
        rows.append(row + (str(blanks) if blanks else ""))
    return Problem.parse("/".join(rows) + " b - 1 moves " + " ".join(pv))


class FakeClock:
    def __init__(self):
        self.now = 1000.0

    def __call__(self):
        return self.now


def make_plan(plies, clock=None, **overrides):
    values = dict(plies=tuple(plies), count=10, workers=4, min_count=10)
    values.update(overrides)
    return GenerationPlan(PlanOptions(**values), random.Random(1), clock or FakeClock())


class LongTierTest(unittest.TestCase):
    def test_long_publication_order_is_unchanged(self):
        problems = [make_problem(71, family, i) for family in (1, 2, 3) for i in range(12)]
        for window in (1, 3, 10):
            self.assertEqual(spread_long(problems, window), spread(problems, window))
        self.assertEqual(spread_long([]), [])

    def plan(self, **kwargs):
        plan = make_plan([71], workers=8, splice_workers=2, **kwargs)
        for i in range(8):
            for n in (67, 69):
                plan.add_seed(make_problem(n, 2, i))
            plan.register(71, make_problem(71, 3, i))
        return plan

    def roles(self, plan, workers):
        active = [(69, "mutate")] * (8 - workers)
        for worker in range(8 - workers, 8):
            assignment = plan.assignment(71, worker, 120, active)
            self.assertTrue(assignment.seeds)
            active.append((71, assignment.role))
        return Counter(role for n, role in active if n == 71)

    def test_role_distribution_is_local_to_each_tier(self):
        self.assertEqual(self.roles(self.plan(), 8), {"grand": 3, "mutate": 2, "splice": 2, "retro_parent": 1})
        self.assertEqual(self.roles(self.plan(), 4), {"grand": 2, "mutate": 1, "splice": 1})
        plan = self.plan()
        roles = {plan.assignment(71, 7, 5).role for _ in range(30)}
        self.assertEqual(roles, {"grand", "mutate", "splice", "retro_parent"})
        self.assertIsNone(make_plan([71]).assignment(71, 7, 10))

    def test_adapt_to_worker_seconds_and_restore(self):
        plan = self.plan()
        for role in ("grand", "mutate", "splice", "retro_parent"):
            plan.note_round(71, 10 if role == "mutate" else 0, role, 900)
        state = json.loads(json.dumps(plan.schedule_state()))
        resumed = self.plan()
        resumed.restore_schedule(state)
        self.assertEqual(resumed.tier_status(71)["roles"]["mutate"]["accepted_per_hour"], 40)
        roles = self.roles(resumed, 8)
        self.assertGreater(roles["mutate"], 2)
        self.assertGreaterEqual(roles["grand"], 1)
        fixed = self.plan(adaptive_roles=False)
        fixed.restore_schedule(state)
        self.assertEqual(self.roles(fixed, 8)["mutate"], 2)

    def test_restart_uses_new_seeds_and_does_not_reset_history(self):
        plan = self.plan()
        first = plan.assignment(71, 6, 3)
        self.assertEqual(first.role, "grand")
        resumed = self.plan()
        resumed.restore_schedule(json.loads(json.dumps(plan.schedule_state())))
        next_seeds = resumed.assignment(71, 6, 3).seeds
        self.assertTrue(set(first.seeds).isdisjoint(next_seeds))
        resumed.restore_schedule({"71": {"usage": 123, "schedule": {"seconds": {"grand": -1}}}})
        self.assertEqual(resumed.tier_status(71)["roles"], {})

    def test_splice_mixes_near_and_far_and_demotes_used_parent(self):
        plan = make_plan([71])
        for offset, n in enumerate(range(69, 50, -2)):
            for i in range(8):
                plan.add_seed(make_problem(n, offset % 9 + 1, i + (offset // 9) * 9))
        plan.register(71, make_problem(71, 1, 0))
        mixed = plan.splice_seeds(71, 30)
        counts = Counter(len(q.pv) for q in mixed)
        self.assertEqual([counts[n] for n in range(63, 71, 2)], [6] * 4)
        self.assertEqual([counts[n] for n in range(51, 63, 2)], [1] * 6)
        self.assertNotIn(make_problem(69, 1, 0), mixed)
        self.assertEqual(len(set(mixed)), 30)

    def test_cut_requires_matching_source_and_complete_audit(self):
        plan = make_plan([69, 71])
        parent, child = make_problem(69, 1, 1), make_problem(71, 1, 1)
        plan.register(71, child)
        row = dict(plies=69, sfen=parent.sfen, pv=list(parent.pv), cut=2, source_sfen=child.sfen, source_plies=71)
        row["audit"] = dict(row, verdict="unique", root_length=69, stored_pv_on_longest_line=True,
                            removal_unresolved=[], removal_checks=2, removal_counts={"nomate": 2})
        self.assertEqual(audited_cut(row, plan), parent)
        for change in (dict(sfen="other"), dict(verdict="multiple"), dict(removal_unresolved=["unknown"]),
                       dict(removal_counts={"removable": 2}), dict(root_length=67),
                       dict(removal_counts={"error": 2}), dict(removal_checks=1, removal_counts={"nomate": 1})):
            self.assertIsNone(audited_cut(dict(row, audit=dict(row["audit"], **change)), plan))


class FixtureTest(unittest.TestCase):
    def test_generated_lines_replay_and_extend_at_the_front(self):
        parent, child = make_problem(41, 3, 5), make_problem(43, 3, 5)
        self.assertEqual(remaining_hand(parent), {})
        self.assertEqual(child.pv[2:], parent.pv)
        self.assertEqual(len(select([make_problem(41, 3, v) for v in range(20)]).problems), 20)


class LineageTest(unittest.TestCase):
    def test_lineage_is_kept_when_moves_are_added_at_the_front(self):
        self.assertEqual(lineage_key(make_problem(41, 3, 5)), lineage_key(make_problem(43, 3, 5)))
        self.assertEqual(lineage_key(make_problem(41, 3, 5)), lineage_key(make_problem(61, 3, 14)))
        self.assertEqual(len({lineage_key(make_problem(41, family, 0)) for family in range(1, 10)}), 9)
        self.assertEqual(lineage_metrics([make_problem(41, 3, 0), make_problem(41, 3, 1), make_problem(41, 4, 0)]),
                         {"lineages": 2, "largest_lineage": 2, "hhi": 0.5556})
        self.assertEqual(lineage_metrics([]), {"lineages": 0, "largest_lineage": 0, "hhi": 0.0})
        self.assertEqual(lineage_metrics([make_problem(41, 1, 0), make_problem(41, 2, 0)])["hhi"], 0.5)
        self.assertEqual(lineage_metrics([make_problem(41, 1, 0), make_problem(41, 1, 1)])["hhi"], 1.0)

    def test_lineage_follows_the_ending_not_the_opening(self):
        p = Problem.parse(LINE_722)
        # 左右反転・平行移動・開始局面の違いは同じ系統
        self.assertEqual(lineage_key(p), lineage_key(transform(p, lambda x: 10 - x)))
        self.assertEqual(lineage_key(p), lineage_key(transform(p, lambda x: x - 4)))
        self.assertEqual(lineage_key(p), lineage_key(Problem.parse(LINE_723)))
        # 手前に手を足しても、手前の手を変えても同じ系統（最終手を除く末尾8手で決まる）
        self.assertEqual(lineage_key(p), lineage_key(Problem(p.sfen, ("G*5i", "P*5h") + p.pv)))
        self.assertEqual(lineage_key(p), lineage_key(Problem(p.sfen, ("G*7d",) + p.pv[1:])))
        self.assertEqual(lineage_key(p), lineage_key(Problem(p.sfen, p.pv[:-1] + ("7b8b",))))
        self.assertNotEqual(lineage_key(p), lineage_key(Problem(p.sfen, p.pv[:4] + ("G*5e",) + p.pv[5:])))
        self.assertNotEqual(lineage_key(p), lineage_key(Problem(p.sfen, p.pv[:-2] + ("G*5e",) + p.pv[-1:])))

    def test_one_lineage_cannot_exceed_its_share_of_a_tier(self):
        plan = make_plan([43], max_lineage_share=0.2)
        self.assertEqual(plan.options.lineage_limit, 2)
        self.assertEqual(plan.register(43, make_problem(43, 1, 0)), "accepted")
        self.assertEqual(plan.register(43, make_problem(43, 1, 1)), "accepted")
        self.assertEqual(plan.register(43, make_problem(43, 1, 2)), "lineage")
        self.assertEqual(plan.register(43, make_problem(43, 2, 0)), "accepted")
        self.assertEqual(plan.register(43, make_problem(43, 2, 0)), "duplicate")
        # 再開で読み込む採択済みの問題は、上限を狭めた後でも残す
        self.assertEqual(plan.register(43, make_problem(43, 1, 2), enforce_cap=False), "accepted")
        self.assertEqual(plan.tier_status(43)["largest_lineage"], 3)

    def test_problem_of_a_capped_lineage_is_not_handed_out_as_a_seed(self):
        plan = make_plan([43], max_lineage_share=0.2)
        first, second = make_problem(43, 1, 0), make_problem(43, 1, 1)
        self.assertEqual(plan.register(43, first), "accepted")
        self.assertTrue(plan.can_seed(43, first))
        self.assertEqual(plan.register(43, second), "accepted")
        # 2題で上限。その系統の問題は、採択済みでも親でも種にしない
        self.assertFalse(plan.can_seed(43, second))
        self.assertFalse(plan.can_seed(43, make_problem(41, 1, 5)))
        self.assertTrue(plan.can_seed(43, make_problem(41, 2, 0)))

    def test_share_of_one_means_no_cap(self):
        plan = make_plan([43], max_lineage_share=1.0)
        self.assertIsNone(plan.options.lineage_limit)
        for variant in range(10):
            self.assertEqual(plan.register(43, make_problem(43, 1, variant)), "accepted")

    def test_parents_of_a_capped_lineage_are_not_used_as_seeds(self):
        plan = make_plan([43], max_lineage_share=0.2)
        for family in (1, 2):
            for variant in range(5):
                plan.add_seed(make_problem(41, family, variant))
        plan.register(43, make_problem(43, 1, 7))
        plan.register(43, make_problem(43, 1, 8))
        assignment = plan.assignment(43, 0, 120)
        self.assertEqual(assignment.role, "retro_parent")
        self.assertEqual({p.pv[-1][0] for p in assignment.seeds}, {"2"})
        self.assertEqual(len(assignment.seeds), 5)

    def test_lineages_are_dealt_to_the_workers_in_turn(self):
        plan = make_plan([43], workers=4)
        for family in (1, 2, 3):
            for variant in range(6):
                plan.add_seed(make_problem(41, family, variant))
        # 3つの系統を4台で分けるので、1ラウンドに1つの系統。どの系統にも順番が回る
        rounds = [{p.pv[-1][0] for p in plan.assignment(43, 0, 6).seeds} for _ in range(6)]
        self.assertTrue(all(len(families) == 1 for families in rounds))
        self.assertEqual(Counter(next(iter(families)) for families in rounds), {"1": 2, "2": 2, "3": 2})
        self.assertEqual(set().union(*rounds[:3]), {"1", "2", "3"})

    def test_small_lineages_are_bundled_until_there_are_enough_seeds(self):
        plan = make_plan([43], workers=4)
        for family in range(1, 7):
            for variant in range(2):
                plan.add_seed(make_problem(41, family, variant))
        # 6つの系統を4台で分けると1ラウンドに2つだが、種が8つになるまで束ねる（2題ずつなので4つ）
        rounds = [Counter(p.pv[-1][0] for p in plan.assignment(43, 0, 120).seeds) for _ in range(3)]
        self.assertTrue(all(sorted(families.values()) == [2, 2, 2, 2] for families in rounds))
        self.assertEqual(sum(rounds, Counter()), {str(family): 4 for family in range(1, 7)})

    def test_seeds_are_chosen_evenly_across_lineages(self):
        plan = make_plan([43], workers=1)
        for variant in range(20):
            plan.add_seed(make_problem(41, 1, variant))
        for family in (2, 3):
            for variant in range(2):
                plan.add_seed(make_problem(41, family, variant))
        assignment = plan.assignment(43, 0, 6)
        self.assertEqual(Counter(p.pv[-1][0] for p in assignment.seeds), {"1": 2, "2": 2, "3": 2})
        # 次の組は、まだ使っていない種から選ぶ（少ない系統の種は繰り返し使う）
        again = plan.assignment(43, 0, 6)
        self.assertEqual(Counter(p.pv[-1][0] for p in again.seeds), {"1": 2, "2": 2, "3": 2})
        self.assertFalse({p for p in assignment.seeds if p.pv[-1][0] == "1"}
                         & {p for p in again.seeds if p.pv[-1][0] == "1"})

    def test_balanced_order_takes_one_from_each_group_in_turn(self):
        items = ["a1", "a2", "a3", "a4", "b1", "c1", "c2"]
        ordered = balanced_order(items, (lambda item: item[0],), random.Random(3))
        self.assertCountEqual(ordered, items)
        self.assertEqual({item[0] for item in ordered[:3]}, {"a", "b", "c"})
        self.assertEqual([item for item in ordered if item[0] == "a"], ["a1", "a2", "a3", "a4"])


class TierTest(unittest.TestCase):
    def fill(self, plan, plies, count, start=0):
        """系統の違う問題から順に count 題を採択する（start: 何題目から）。"""
        for index in range(start, start + count):
            self.assertEqual(plan.register(plies, make_problem(plies, index % 9 + 1, index // 9)), "accepted")

    def test_next_tier_opens_when_the_minimum_count_is_reached(self):
        plan = make_plan([43, 45], min_count=2, refill_workers=1)
        for family in range(1, 10):
            plan.add_seed(make_problem(41, family, 0))
        self.assertEqual(plan.tier_for_worker(), 43)
        self.fill(plan, 43, 1)
        self.assertEqual(plan.open_tiers(), [43])
        self.fill(plan, 43, 1, start=1)
        self.assertEqual(plan.open_tiers(), [43, 45])
        # 補充に回すのは1台まで。残りは先頭の段
        self.assertEqual(plan.tier_for_worker([]), 43)
        self.assertEqual(plan.tier_for_worker([(43, "retro_parent")]), 45)
        self.assertEqual(plan.tier_for_worker([(45, "retro_parent"), (45, "mutate")]), 43)

    def test_without_refill_workers_everyone_works_on_the_front_tier(self):
        plan = make_plan([43, 45], min_count=1)
        plan.add_seed(make_problem(41, 1, 0))
        self.fill(plan, 43, 1)
        self.assertEqual(plan.tier_for_worker([]), 45)
        # 先頭の段がそろったら、そろっていない下の段に戻る
        self.fill(plan, 45, 10)
        self.assertEqual(plan.tier_for_worker([]), 43)
        self.fill(plan, 43, 9, start=1)
        self.assertIsNone(plan.tier_for_worker([]))

    def test_minimum_equal_to_count_waits_until_the_tier_is_full(self):
        plan = make_plan([43, 45], min_count=10)
        self.fill(plan, 43, 9)
        self.assertEqual(plan.open_tiers(), [43])
        self.fill(plan, 43, 1, start=9)
        self.assertEqual(plan.open_tiers(), [43, 45])

    def test_next_tier_opens_when_the_time_budget_is_spent(self):
        clock = FakeClock()
        plan = make_plan([43, 45, 47], clock, tier_seconds=100)
        self.assertEqual(plan.tier_for_worker(), 43)
        clock.now += 99
        self.assertEqual(plan.open_tiers(), [43])
        clock.now += 2
        self.assertEqual(plan.open_tiers(), [43, 45])
        self.assertEqual(plan.tier_for_worker(), 45)
        self.assertTrue(plan.tier_status(43)["passed"])
        self.assertFalse(plan.tier_status(45)["passed"])
        self.assertFalse(plan.tier_status(47)["open"])
        # 次の段の時間は、その段を始めたときから数える
        clock.now += 99
        self.assertEqual(plan.open_tiers(), [43, 45])
        clock.now += 2
        self.assertEqual(plan.open_tiers(), [43, 45, 47])

    def test_time_budget_of_zero_waits(self):
        clock = FakeClock()
        plan = make_plan([43, 45], clock, tier_seconds=0)
        plan.open_tiers()
        clock.now += 10 ** 6
        self.assertEqual(plan.open_tiers(), [43])

    def test_time_spent_before_a_restart_is_carried_over(self):
        clock = FakeClock()
        plan = make_plan([43, 45], clock, tier_seconds=100)
        plan.restore(43, open_seconds=95.0, empty_rounds=7)
        self.assertEqual(plan.open_tiers(), [43])
        self.assertEqual(plan.empty_rounds[43], 7)
        clock.now += 6
        self.assertEqual(plan.open_tiers(), [43, 45])

    def test_lower_tier_with_no_usable_seed_is_not_refilled(self):
        plan = make_plan([43, 45], min_count=2, refill_workers=1, max_lineage_share=0.2)
        for variant in range(4):
            plan.add_seed(make_problem(41, 1, variant))
        plan.register(43, make_problem(43, 1, 10))
        plan.register(43, make_problem(43, 1, 11))
        # 43手の段は系統1が上限（2題）で、ほかの系統の種がない
        self.assertEqual(plan.tier_for_worker([]), 45)
        plan.add_seed(make_problem(41, 2, 0))
        self.assertEqual(plan.tier_for_worker([]), 43)

    def test_refill_prefers_idle_then_productive_tiers(self):
        plan = make_plan([43, 45, 47], min_count=1, refill_workers=2)
        for family in range(1, 10):
            plan.add_seed(make_problem(41, family, 0))
        self.fill(plan, 43, 1)
        self.fill(plan, 45, 1)
        plan.note_round(45, 0)
        # 採択の続いている段を先に、同じなら長い段を先に補充する
        self.assertEqual(plan.tier_for_worker([]), 43)
        self.assertEqual(plan.tier_for_worker([(43, "mutate")]), 45)
        self.assertEqual(plan.tier_for_worker([(43, "mutate"), (45, "mutate")]), 47)


class StallTest(unittest.TestCase):
    def stalled_plan(self, **overrides):
        values = dict(stall_rounds=2, workers=4)
        values.update(overrides)
        plan = make_plan([61], **values)
        for family in (1, 2, 3):
            plan.add_seed(make_problem(41, family, 0))
        for family in (1, 2):
            plan.add_seed(make_problem(51, family, 0))
        plan.add_seed(make_problem(59, 1, 0))
        return plan

    def test_rounds_without_adoption_switch_to_direct_growth(self):
        plan = self.stalled_plan()
        first = plan.assignment(61, 0, 120)
        self.assertEqual((first.role, [len(p.pv) for p in first.seeds]), ("retro_parent", [59]))
        plan.note_round(61, 0)
        self.assertEqual(plan.stall_level(61), 0)
        self.assertEqual(plan.assignment(61, 0, 120).role, "retro_parent")
        plan.note_round(61, 0)
        self.assertEqual(plan.stall_level(61), 1)
        direct = plan.assignment(61, 0, 120)
        self.assertEqual(direct.role, "direct")
        # 系統の多い段（41手）を先に使い、ラウンドは伸ばす手数に応じて長くする
        self.assertEqual(direct.source_plies, 41)
        self.assertEqual({len(p.pv) for p in direct.seeds}, {41})
        self.assertEqual(direct.round_seconds, 20 * DIRECT_SECONDS_PER_PLY)
        second = plan.assignment(61, 1, 120, [(61, "direct"), (61, "mutate"), (61, "mutate")])
        self.assertEqual((second.role, second.source_plies), ("direct", 51))
        self.assertEqual(second.round_seconds, 10 * DIRECT_SECONDS_PER_PLY)

    def test_direct_workers_grow_with_the_stall(self):
        plan = self.stalled_plan()
        plan.assignment(61, 0, 120)
        others = [(61, "direct"), (61, "retro_parent"), (61, "retro_parent")]
        plan.empty_rounds[61] = 2  # 4台のうち2台まで（3分の1を切り上げ）
        self.assertEqual(plan.assignment(61, 0, 120, others).role, "direct")
        self.assertNotEqual(plan.assignment(61, 0, 120, [(61, "direct"), (61, "direct"), (61, "mutate")]).role, "direct")
        plan.empty_rounds[61] = 4  # 3分の2
        self.assertEqual(plan.assignment(61, 0, 120, [(61, "direct"), (61, "direct"), (61, "mutate")]).role, "direct")
        plan.empty_rounds[61] = 6  # 全部
        self.assertEqual(plan.assignment(61, 0, 120, [(61, "direct")] * 3).role, "direct")

    def test_adoption_ends_the_stall(self):
        plan = self.stalled_plan()
        plan.assignment(61, 0, 120)
        plan.empty_rounds[61] = 6
        self.assertEqual(plan.register(61, make_problem(61, 4, 0)), "accepted")
        self.assertEqual(plan.stall_level(61), 0)
        self.assertNotEqual(plan.assignment(61, 0, 120).role, "direct")

    def test_untried_parents_are_tried_before_direct_growth(self):
        plan = make_plan([59, 61], stall_rounds=2, min_count=1)
        plan.add_seed(make_problem(41, 1, 0))
        plan.add_seed(make_problem(57, 1, 0))
        plan.register(59, make_problem(59, 1, 0))
        plan.assignment(61, 0, 120)
        plan.empty_rounds[61] = 6
        self.assertEqual(plan.assignment(61, 0, 120).role, "direct")
        # 下の段の補充で増えた親は、直接伸ばす前に試す
        added = make_problem(59, 2, 0)
        plan.register(59, added)
        assignment = plan.assignment(61, 0, 120)
        self.assertEqual(assignment.role, "retro_parent")
        self.assertIn(added, assignment.seeds)
        self.assertEqual(plan.assignment(61, 0, 120).role, "direct")

    def test_stall_rounds_of_zero_never_switches(self):
        plan = self.stalled_plan(stall_rounds=0)
        plan.assignment(61, 0, 120)
        plan.empty_rounds[61] = 100
        self.assertEqual(plan.stall_level(61), 0)
        self.assertEqual(plan.assignment(61, 0, 120).role, "retro_parent")

    def test_tier_without_parents_mixes_direct_growth_from_the_start(self):
        clock = FakeClock()
        plan = make_plan([61, 63], clock, tier_seconds=100, stall_rounds=4)
        for family in (1, 2):
            plan.add_seed(make_problem(43, family, 0))
            plan.add_seed(make_problem(59, family, 0))
        plan.open_tiers()
        clock.now += 101
        self.assertEqual(plan.tier_for_worker(), 63)
        roles = Counter()
        active = []
        for worker in range(3):
            assignment = plan.assignment(63, worker, 120, active)
            roles[assignment.role] += 1
            active.append((63, assignment.role))
        # 61手の段が0題のまま63手の段に進んだとき: 3台のうち2台が43手から直接、残りが59手から4手伸ばす
        self.assertEqual(roles, {"direct": 2, "grand": 1})

    def test_direct_growth_uses_the_nearest_shorter_tier_when_none_is_in_range(self):
        plan = make_plan([43], stall_rounds=1)
        plan.add_seed(make_problem(41, 1, 0))
        plan.add_seed(make_problem(35, 1, 0))
        plan.add_seed(make_problem(37, 2, 0))
        plan.assignment(43, 0, 120)
        plan.note_round(43, 0)
        direct = plan.assignment(43, 0, 120)
        self.assertEqual((direct.role, direct.source_plies), ("direct", 37))


class OptionsTest(unittest.TestCase):
    def options(self, *extra):
        argv = sys.argv
        sys.argv = ["generate", "--engine", "engine", "--work-dir", "work", *extra]
        try:
            return plan_options(parse_args())
        finally:
            sys.argv = argv

    def test_defaults_follow_the_count_and_the_workers(self):
        options = self.options("--count", "50", "--workers", "14", "--plies", "45", "43")
        self.assertEqual(options.plies, (43, 45))
        self.assertEqual((options.min_count, options.lineage_limit), (10, 10))
        self.assertEqual((options.refill_workers, options.stall_rounds, options.tier_seconds), (3, 14, 3600))
        large = self.options("--count", "1000", "--workers", "2")
        self.assertEqual((large.min_count, large.lineage_limit, large.refill_workers), (200, 200, 0))
        self.assertEqual(self.options("--count", "3", "--workers", "1").min_count, 1)

    def test_earlier_behaviour_can_be_selected(self):
        options = self.options("--count", "1000", "--workers", "14", "--max-lineage-share", "1",
                               "--min-count", "1000", "--tier-seconds", "0", "--stall-rounds", "0")
        self.assertIsNone(options.lineage_limit)
        self.assertEqual((options.min_count, options.tier_seconds, options.stall_rounds), (1000, 0, 0))

    def test_values_are_kept_in_range(self):
        options = self.options("--count", "10", "--workers", "4", "--min-count", "99", "--refill-workers", "9")
        self.assertEqual((options.min_count, options.refill_workers), (10, 3))
        self.assertTrue(options.portfolio_economics)
        self.assertFalse(self.options("--no-portfolio-economics").portfolio_economics)


FAKE_CLI = r'''#!/usr/bin/env python3
"""grow-tsume / splice-tsume の代わり。筋書きの問題を position イベントで出して終わる。"""
import json, os, sys
args = sys.argv[1:]
subcmd = args[0] if args else ""
scenario = json.load(open(os.environ["FAKE_GROW_SCENARIO"], encoding="utf-8"))
def value(flag):
    return args[args.index(flag) + 1] if flag in args else None
def lines_of(path):
    return [l.strip() for l in open(path, encoding="utf-8") if " moves " in l] if path else []
target = value("--target-moves")
seeds = lines_of(value("--seed-file") or value("--suffix-file"))
seed_plies = sorted({len(l.split(" moves ")[1].split()) for l in seeds})
excluded = {l.split(" moves ")[0] for l in lines_of(value("--exclude-file"))}
with open(scenario["log"], "a", encoding="utf-8") as log:
    log.write(json.dumps({"subcmd": subcmd, "target": int(target), "seed_plies": seed_plies,
                          "prefer_zero_loss": "--prefer-zero-loss" in args,
                          "no_portfolio_economics": "--no-portfolio-economics" in args,
                          "no_immune_filter": "--no-immune-filter" in args,
                          "no_infix": "--no-infix" in args,
                          "no_fba_multihop": "--no-fba-multihop" in args,
                          "seed_families": sorted({l.split()[-1][0] for l in seeds})}) + "\n")
rule = scenario["tiers"].get(target, {})
lines = rule.get("lines", [])
if "needs_seed_plies" in rule and not set(rule["needs_seed_plies"]) & set(seed_plies):
    lines = []
for tok in rule.get("emit_epitopes", []):
    print(json.dumps({"event": "epitope", "token": tok}), flush=True)
emitted = 0
for line in lines:
    sfen, pv = line.split(" moves ")
    if sfen in excluded or emitted >= rule.get("per_round", 1000):
        continue
    print(json.dumps({"event": "position", "sfen": sfen, "pv": pv.split(), "plies": int(target)}), flush=True)
    emitted += 1
if rule.get("wait_for_stop") or rule.get("read_epitopes"):
    received = []
    for line in sys.stdin:
        text = line.strip()
        if text.startswith("epitope "):
            received.append(text[8:].strip())
            if rule.get("read_epitopes") and len(received) >= int(rule["read_epitopes"]):
                break
        elif text == "stop":
            break
    if received:
        with open(scenario["log"] + ".epitopes", "a", encoding="utf-8") as elog:
            for tok in received:
                elog.write(tok + "\n")
print(json.dumps({"event": "finished"}), flush=True)
'''


# 偽の grow-tsume を shebang 付きスクリプトとして直接起動するため POSIX 専用
@unittest.skipIf(sys.platform == "win32", "shebang スクリプトを実行ファイルとして起動できない")
class PipelineTest(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.root = Path(self.directory.name)
        self.cli = self.root / "fake-cli"
        self.cli.write_text(FAKE_CLI, encoding="utf-8")
        self.cli.chmod(0o755)
        self.work = self.root / "work"
        self.publish = self.root / "publish"
        self.log = self.root / "rounds.jsonl"

    def run_pipeline(self, tiers, seeds, *extra):
        scenario = self.root / "scenario.json"
        scenario.write_text(json.dumps({"log": str(self.log), "tiers": {
            str(plies): {**rule, "lines": [p.line for p in rule["lines"]]} for plies, rule in tiers.items()}}),
            encoding="utf-8")
        seed_file = self.root / "seeds.txt"
        seed_file.write_text("".join(p.line + "\n" for p in seeds), encoding="utf-8")
        if "--max-seconds" not in extra:
            # 終わらなくなる不具合があっても、テストの後にプロセスを残さない
            extra += ("--max-seconds", "20")
        result = subprocess.run(
            [sys.executable, str(ROOT / "scripts/generate_long_tsume_collections.py"),
             "--cli", str(self.cli), "--engine", str(self.cli), "--work-dir", str(self.work),
             "--publish-dir", str(self.publish), "--initial-seeds", str(seed_file), "--date", "20261204", *extra],
            capture_output=True, text=True, timeout=60,
            env={**os.environ, "FAKE_GROW_SCENARIO": str(scenario), "PYTHONDONTWRITEBYTECODE": "1"})
        self.assertEqual(result.returncode, 0, result.stderr)
        return json.loads(result.stdout.strip().splitlines()[-1])

    def rounds(self, *fields):
        fields = fields or ("target", "seed_plies")
        return [{field: json.loads(line)[field] for field in fields}
                for line in self.log.read_text(encoding="utf-8").splitlines()]

    def published(self, plies, count):
        path = self.publish / f"tsume_{plies}ply_{count}_20261204.txt"
        return [Problem.parse(line) for line in path.read_text(encoding="utf-8").splitlines() if not line.startswith("#")]

    def test_idle_long_worker_rotates_and_resume_retains_usage(self):
        seeds = [make_problem(67, 1, i) for i in range(4)]
        options = ("--plies", "71", "--workers", "1", "--count", "1", "--splice-workers", "0")
        first = self.run_pipeline({71: {"lines": [], "wait_for_stop": True}}, seeds, *options,
                                  "--max-seconds", "4", "--idle-seconds", "1")
        self.assertGreaterEqual(first["stats"]["idle_rotations"], 1)
        rounds = [json.loads(line) for line in (self.work / "rounds.jsonl").read_text().splitlines()]
        self.assertEqual(rounds[0]["reason"], "idle")
        self.assertGreaterEqual(len(rounds), 2)
        history = self.work / "schedule.json"
        used = json.loads(history.read_text())["71"]["usage"]
        self.assertTrue(used)
        second = self.run_pipeline({71: {"lines": [make_problem(71, 2, 0)]}}, seeds, *options)
        role = second["tiers"]["71"]["roles"]["grand"]
        self.assertEqual(role["rounds"], len(rounds) + 1)
        self.assertEqual(role["accepted"], 1)
        self.assertGreater(sum(json.loads(history.read_text())["71"]["usage"].values()), sum(used.values()))

    def test_audited_cut_imported_once_and_incomplete_line_ignored(self):
        parent, child = make_problem(69, 1, 1), make_problem(71, 1, 1)
        row = dict(plies=69, sfen=parent.sfen, pv=list(parent.pv), cut=2, source_sfen=child.sfen, source_plies=71)
        row["audit"] = dict(row, verdict="unique", root_length=69, stored_pv_on_longest_line=True,
                            removal_unresolved=[], removal_checks=2, removal_counts={"nomate": 2})
        cuts = self.root / "cuts.jsonl"
        cuts.write_text(json.dumps(row) + "\n" + '{"sfen":', encoding="utf-8")
        options = ("--plies", "69", "--workers", "1", "--count", "1", "--audited-cuts", str(cuts))
        first = self.run_pipeline({}, [child], *options)
        self.assertEqual(first["stats"], {"accepted_from_longer": 1, "accepted_total": 1})
        self.assertEqual(self.published(69, 1), [parent])
        self.run_pipeline({}, [child], *options)
        self.assertEqual(len((self.work / "collected_69ply.jsonl").read_text().splitlines()), 1)
        self.assertFalse(self.log.exists())

    def test_lineage_cap_keeps_the_dropped_problem_out_of_the_collection(self):
        tiers = {
            43: {"lines": [make_problem(43, 1, 0), make_problem(43, 1, 1), make_problem(43, 1, 2),
                           make_problem(43, 2, 0), make_problem(43, 2, 1)]},
        }
        seeds = [make_problem(41, family, variant) for family in (1, 2) for variant in range(3)]
        finished = self.run_pipeline(tiers, seeds, "--plies", "43", "--count", "4", "--workers", "2",
                                     "--max-lineage-share", "0.5")
        self.assertEqual(finished["lineage_limit"], 2)
        self.assertGreaterEqual(finished["stats"]["dropped_lineage"], 1)
        self.assertEqual(finished["tiers"]["43"]["largest_lineage"], 2)
        problems = self.published(43, 4)
        self.assertEqual(Counter(p.pv[-1][0] for p in problems), {"1": 2, "2": 2})
        capped = (self.work / "capped_43ply.jsonl").read_text(encoding="utf-8").splitlines()
        self.assertEqual([json.loads(line)["sfen"] for line in capped], [make_problem(43, 1, 2).sfen])
        header = (self.publish / "tsume_43ply_4_20261204.txt").read_text(encoding="utf-8")
        self.assertIn("# Lineages (same 8 moves before the final move): 2; the largest has 2 problems "
                      "(cap when adopting: 2).", header)

    def test_round_filled_with_a_capped_lineage_is_cut_short(self):
        tiers = {43: {"lines": [make_problem(43, 1, variant) for variant in range(6)] + [make_problem(43, 2, 0)],
                      "per_round": 5, "wait_for_stop": True}}
        seeds = [make_problem(41, family, variant) for family in (1, 2) for variant in range(3)]
        finished = self.run_pipeline(tiers, seeds, "--plies", "43", "--count", "3", "--workers", "1",
                                     "--max-lineage-share", "0.34")
        self.assertEqual(finished["lineage_limit"], 2)
        # 系統1が上限に達した後も同じ系統が3題続いたのでラウンドを切り上げ、次のラウンドは系統2の種だけで始める
        self.assertEqual(finished["stats"]["rounds_cut_capped"], 1)
        self.assertEqual(self.rounds("seed_families"), [{"seed_families": ["1", "2"]}, {"seed_families": ["2"]}])
        self.assertEqual(Counter(p.pv[-1][0] for p in self.published(43, 3)), {"1": 2, "2": 1})

    def test_capped_problem_is_adopted_after_the_cap_is_raised(self):
        tiers = {43: {"lines": [make_problem(43, 1, variant) for variant in range(3)]}}
        seeds = [make_problem(41, 1, 0)]
        first = self.run_pipeline(tiers, seeds, "--plies", "43", "--count", "3", "--workers", "1",
                                  "--max-lineage-share", "0.5", "--max-seconds", "1")
        self.assertEqual(first["tiers"]["43"]["accepted"], 2)
        self.assertEqual(Path(first["partial_files"]["43"]).name, "partial_43ply.txt")
        partial = (self.work / "partial_43ply.txt").read_text(encoding="utf-8")
        self.assertIn("# Partial result: the target of this length was 3 problems.", partial)
        self.assertEqual(sum(not line.startswith("#") for line in partial.splitlines()), 2)
        second = self.run_pipeline({43: {"lines": []}}, seeds, "--plies", "43", "--count", "3", "--workers", "1",
                                   "--max-lineage-share", "1")
        self.assertEqual(second["tiers"]["43"]["accepted"], 3)
        self.assertEqual(len(self.published(43, 3)), 3)
        # 上限なしでは、公開するファイルの見出しは変更の前と同じ（系統の行を書かない）
        self.assertNotIn("Lineages", (self.publish / "tsume_43ply_3_20261204.txt").read_text(encoding="utf-8"))
        self.assertFalse((self.work / "partial_43ply.txt").exists())

    def test_next_tier_starts_before_the_lower_tier_is_full(self):
        tiers = {
            43: {"lines": [make_problem(43, family, 0) for family in (1, 2, 3, 4)], "per_round": 1},
            45: {"lines": [make_problem(45, family, 0) for family in (1, 2, 3, 4)]},
        }
        seeds = [make_problem(41, family, 0) for family in (1, 2, 3, 4)]
        finished = self.run_pipeline(tiers, seeds, "--plies", "43", "45", "--count", "4", "--workers", "1",
                                     "--min-count", "1", "--max-lineage-share", "1")
        # 43手が1題できたら45手を始め、45手がそろってから43手の残りを補充する
        self.assertEqual([r["target"] for r in self.rounds()], [43, 45, 43, 43, 43])
        self.assertEqual(len(self.published(43, 4)), 4)
        self.assertEqual(len(self.published(45, 4)), 4)
        self.assertEqual(finished["partial_files"], {})

    def test_next_tier_starts_after_the_time_budget(self):
        tiers = {
            43: {"lines": []},
            45: {"lines": [make_problem(45, 1, 0), make_problem(45, 2, 0)]},
        }
        seeds = [make_problem(41, family, 0) for family in (1, 2)]
        finished = self.run_pipeline(tiers, seeds, "--plies", "43", "45", "--count", "2", "--workers", "1",
                                     "--min-count", "2", "--tier-seconds", "0.5", "--max-seconds", "2",
                                     "--max-lineage-share", "1")
        self.assertEqual(finished["tiers"]["43"]["accepted"], 0)
        self.assertTrue(finished["tiers"]["43"]["passed"])
        self.assertEqual(len(self.published(45, 2)), 2)
        rounds = self.rounds()
        self.assertEqual(rounds[0]["target"], 43)
        # 43手の段が0題なので、45手は4手短い41手の種から伸ばす
        self.assertIn({"target": 45, "seed_plies": [41]}, rounds)

    def test_stalled_tier_is_grown_directly_from_a_shorter_tier(self):
        tiers = {61: {"lines": [make_problem(61, 1, 0), make_problem(61, 2, 0)], "needs_seed_plies": [41]}}
        seeds = [make_problem(59, 1, 0), make_problem(59, 2, 0)] + [make_problem(41, family, 0) for family in (1, 2, 3)]
        finished = self.run_pipeline(tiers, seeds, "--plies", "61", "--count", "2", "--workers", "1",
                                     "--stall-rounds", "2", "--max-lineage-share", "1")
        self.assertEqual(self.rounds(), [{"target": 61, "seed_plies": [59]}, {"target": 61, "seed_plies": [59]},
                                         {"target": 61, "seed_plies": [41]}])
        self.assertEqual((finished["stats"]["role_direct"], finished["stats"]["accepted_direct"]), (1, 2))
        self.assertEqual(len(self.published(61, 2)), 2)

    def test_donor_sample_and_exon_splice_flag(self):
        plan = make_plan([43], max_lineage_share=0.2)
        for family in (1, 2, 3):
            for variant in range(4):
                plan.add_seed(make_problem(41, family, variant))
        donors = plan.donor_sample(43, limit=6)
        self.assertEqual(len(donors), 6)
        # 3系統から均等に2題ずつ選ばれること
        self.assertEqual(len({lineage_key(p) for p in donors}), 3)

        # 既定では worker_0_donors.txt が書き出され、--no-exon-splice では書き出されない
        tiers = {43: {"lines": [make_problem(43, 1, 0)]}}
        seeds = [make_problem(41, 1, 0), make_problem(41, 2, 0)]
        self.run_pipeline(tiers, seeds, "--plies", "43", "--count", "1", "--workers", "1", "--max-lineage-share", "1")
        self.assertTrue((self.work / "worker_0_donors.txt").exists())

        (self.work / "worker_0_donors.txt").unlink()
        (self.work / "collected_43ply.jsonl").unlink(missing_ok=True)
        (self.publish / "tsume_43ply_1_20261204.txt").unlink(missing_ok=True)
        self.run_pipeline(tiers, seeds, "--plies", "43", "--count", "1", "--workers", "1",
                          "--max-lineage-share", "1", "--no-exon-splice")
        self.assertFalse((self.work / "worker_0_donors.txt").exists())

    def test_sparse_nursery_and_splice_worker_plan(self):
        sparse_prob = make_problem(41, 1, 0)
        self.assertEqual(attack_piece_count(sparse_prob), 2)
        self.assertAlmostEqual(piece_efficiency(sparse_prob), 20.5)
        eff_stat = efficiency_metrics([sparse_prob])
        self.assertEqual(eff_stat["mean_attack_pieces"], 2.0)
        self.assertEqual(eff_stat["sparse_count"], 1)

        plan = make_plan([43], workers=2, prefer_sparse=True, splice_workers=1)
        for family in (1, 2):
            plan.add_seed(make_problem(41, family, 0))
        first = plan.assignment(43, 0, 10, [])
        self.assertEqual(first.role, "splice")
        self.assertEqual(len(first.seeds), 2)
        # すでに splice ワーカーが 1 台動いていれば 2 台目は通常ロールになる
        second = plan.assignment(43, 1, 10, [(43, "splice")])
        self.assertEqual(second.role, "retro_parent")

        # エンドツーエンド：--sparse-nursery --splice-workers 1 で splice-tsume と --prefer-zero-loss が渡されること
        tiers = {43: {"lines": [make_problem(43, 1, 0)]}}
        seeds = [make_problem(41, 1, 0), make_problem(41, 2, 0)]
        finished = self.run_pipeline(tiers, seeds, "--plies", "43", "--count", "1", "--workers", "1",
                                     "--max-lineage-share", "1", "--sparse-nursery", "--splice-workers", "1")
        self.assertTrue(finished["sparse_nursery"])
        self.assertEqual(finished["splice_workers"], 1)
        self.assertEqual(finished["stats"]["role_splice"], 1)
        self.assertEqual(self.rounds("subcmd", "prefer_zero_loss"),
                         [{"subcmd": "splice-tsume", "prefer_zero_loss": True}])

    def test_portfolio_economics_real_option_and_herd_immunity_broadcast(self):
        # 1. 非盤端玉の計数・リアルオプション価値（疎・中央玉を過密・1筋玉より優先）
        center_sparse = make_problem(41, 1, 0)  # 玉は4/5筋・攻方2枚
        edge_dense = Problem.parse("8k/9/9/9/9/9/9/9/RRRRRRRRR b 2g4s4n4l18p 1 moves " + " ".join(center_sparse.pv))
        eff = efficiency_metrics([center_sparse, edge_dense])
        self.assertEqual(eff["non_edge_king_count"], 1)
        self.assertGreater(real_option_score(center_sparse, 51), real_option_score(edge_dense, 51))

        # 2. 獲得免疫（epitope）のワーカー間リアルタイム共有と次ラウンド自動注入
        token = "7nk/6G1g/8L/8P/9/9/9/9/9|01000000000000|1c1b|1c1b+"
        tiers = {
            43: {"lines": [make_problem(43, 1, 0), make_problem(43, 2, 0)],
                 "per_round": 1, "emit_epitopes": [token]},
            45: {"lines": [make_problem(45, 1, 0), make_problem(45, 2, 0)], "read_epitopes": 1},
        }
        seeds = [make_problem(41, 1, 0), make_problem(41, 2, 0)]
        finished = self.run_pipeline(tiers, seeds, "--plies", "43", "45", "--count", "2", "--workers", "1",
                                     "--min-count", "1", "--max-lineage-share", "1")
        self.assertEqual(finished["stats"]["immune_epitopes_shared"], 1)
        received_log = Path(str(self.log) + ".epitopes")
        self.assertTrue(received_log.exists())
        self.assertIn(token, received_log.read_text(encoding="utf-8").splitlines())

        # 4. Gen-2 無効化フラグの CLI 引数伝播（grow-tsume / splice-tsume）
        (self.work / "collected_43ply.jsonl").unlink(missing_ok=True)
        (self.publish / "tsume_43ply_1_20261204.txt").unlink(missing_ok=True)
        self.log.unlink(missing_ok=True)
        self.run_pipeline({43: {"lines": [make_problem(43, 1, 0)]}}, seeds,
                          "--plies", "43", "--count", "1", "--workers", "1", "--max-lineage-share", "1",
                          "--no-portfolio-economics", "--no-immune-filter")
        self.assertEqual(self.rounds("subcmd", "no_portfolio_economics", "no_immune_filter"),
                         [{"subcmd": "grow-tsume", "no_portfolio_economics": True, "no_immune_filter": True}])

        (self.work / "collected_43ply.jsonl").unlink(missing_ok=True)
        (self.publish / "tsume_43ply_1_20261204.txt").unlink(missing_ok=True)
        self.log.unlink(missing_ok=True)
        self.run_pipeline({43: {"lines": [make_problem(43, 1, 0)]}}, seeds,
                          "--plies", "43", "--count", "1", "--workers", "1", "--max-lineage-share", "1",
                          "--splice-workers", "1", "--no-infix", "--no-fba-multihop", "--no-immune-filter")
        self.assertEqual(self.rounds("subcmd", "no_infix", "no_fba_multihop", "no_immune_filter"),
                         [{"subcmd": "splice-tsume", "no_infix": True, "no_fba_multihop": True,
                           "no_immune_filter": True}])


if __name__ == "__main__":
    unittest.main()
