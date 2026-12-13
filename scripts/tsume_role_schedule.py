"""長手数の段ごとに、実際に稼働している役割と採択効率から次の担当を選ぶ。"""
from collections import Counter
import math

LONG_PLIES = 63
# 8台での初期配分。採択率には慣らし時間を設け、短い接合ラウンドを過大評価しない。
WEIGHTS = {"grand": 3, "mutate": 2, "splice": 2, "retro_parent": 1, "direct": 1}
WARMUP_SECONDS = 600
DECAY_SECONDS = 3600


class RoleSchedule:
    def __init__(self):
        self.seconds = Counter()
        self.accepted = Counter()
        self.rounds = Counter()
        self.recent_seconds = Counter()
        self.recent_accepted = Counter()
        self.waiting = Counter()

    def finish(self, role, accepted, seconds):
        if role not in WEIGHTS or seconds <= 0:
            return
        self.seconds[role] += seconds
        self.accepted[role] += accepted
        self.rounds[role] += 1
        decay = math.exp(-seconds / DECAY_SECONDS)
        self.recent_seconds[role] = self.recent_seconds[role] * decay + seconds
        self.recent_accepted[role] = self.recent_accepted[role] * decay + accepted

    def rate(self, role):
        # 直近のワーカー時間当たり採択数。初期値は1時間に2題相当。
        return (3600 * self.recent_accepted[role] + 1800) / (self.recent_seconds[role] + 900)

    def choose(self, available, running, splice_limit, adaptive):
        """先に逆算と変異を確保。余った枠は直近の成績と稼働数で分ける。"""
        choices = [r for r in WEIGHTS if r in available]
        if not choices:
            return None
        rates = [self.rate(r) for r in choices if self.seconds[r] >= WARMUP_SECONDS]
        mean = sum(rates) / len(rates) if rates else 1

        def priority(role):
            weight = WEIGHTS[role]
            if adaptive and self.seconds[role] >= WARMUP_SECONDS and len(rates) > 1:
                weight *= min(2, max(0.4, self.rate(role) / mean))
            # 1〜2台しかない段でも、担当を交代して各方法を試す。
            overdue = self.waiting[role] if self.waiting[role] >= 8 else 0
            reserve = role in ("grand", "mutate") and not running[role]
            return reserve and sum(running.values()) >= 2, overdue, reserve, weight / (running[role] + 1)

        eligible = [r for r in choices if r != "splice" or running[r] < splice_limit]
        if not eligible:
            return None
        chosen = max(eligible, key=priority)
        for role in choices:
            self.waiting[role] = 0 if running[role] or chosen == role else self.waiting[role] + 1
        return chosen

    def summary(self):
        return {r: {"rounds": self.rounds[r], "worker_seconds": round(t, 2), "accepted": self.accepted[r],
                    "accepted_per_hour": round(3600 * self.accepted[r] / t, 2)}
                for r, t in self.seconds.items() if t > 0}

    def state(self):
        return {key: dict(getattr(self, key)) for key in
                ("seconds", "accepted", "rounds", "recent_seconds", "recent_accepted", "waiting")}

    def restore(self, data):
        if not isinstance(data, dict):
            return
        for key in self.state():
            entries = data.get(key)
            if not isinstance(entries, dict):
                continue
            for role, value in entries.items():
                if role in WEIGHTS and isinstance(value, (int, float)) and 0 <= value < 1e12:
                    getattr(self, key)[role] = value
