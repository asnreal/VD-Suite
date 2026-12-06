READY, RUNNING, ENDED = "ready", "running", "ended"


class MatchClock:
    def __init__(self, chase_on=0.25, chase_off=0.6, downed_confirm=0.3, hit_confirm=0.6,
                 auto_start_on_chase=False):
        self.chase_on = chase_on
        self.chase_off = chase_off
        self.downed_confirm = downed_confirm
        self.hit_confirm = hit_confirm
        self.auto_start_on_chase = auto_start_on_chase
        self.reset()

    def reset(self):
        self.phase = READY
        self.start_t = None
        self.end_t = None
        self.end_reason = None
        self.chase_accum = 0.0
        self.chase_start = None
        self.chases = 0
        self.longest = 0.0
        self.hit_t = None
        self.seen_up = False
        self.seen_healthy = False
        self._chase_run = None
        self._calm_run = None
        self._down_run = None
        self._hurt_run = None

    def start(self, t):
        self.reset()
        self.phase = RUNNING
        self.start_t = t

    def stop(self, t, reason="stopped"):
        if self.phase != RUNNING:
            return
        if self.chase_start is not None:
            self._end_chase(t)
        self.end_t = t
        self.end_reason = reason
        self.phase = ENDED

    def toggle_chase(self, t):
        if self.phase != RUNNING:
            return
        if self.chase_start is None:
            self._begin_chase(t)
        else:
            self._end_chase(t)

    def feed(self, t, chase, downed, injured=False):
        if chase:
            self._calm_run = None
            if self._chase_run is None:
                self._chase_run = t
        else:
            self._chase_run = None
            if self._calm_run is None:
                self._calm_run = t
        self._down_run = (self._down_run if self._down_run is not None else t) if downed else None
        self._hurt_run = (self._hurt_run if self._hurt_run is not None else t) if injured else None

        if self.phase == READY:
            if self.auto_start_on_chase and self._chase_run is not None and t - self._chase_run >= self.chase_on:
                began = self._chase_run
                self.start(began)
                self._chase_run = began
                self._begin_chase(began)
                self.seen_up = True
                self.seen_healthy = not injured
                return "started"
            return None

        if self.phase != RUNNING:
            return None

        if not downed:
            self.seen_up = True
        if not downed and not injured:
            self.seen_healthy = True

        if self.seen_up and self._down_run is not None and t - self._down_run >= self.downed_confirm:
            down_t = max(self._down_run, self.start_t)
            if self.chase_start is not None:
                calm = self._calm_run if self._calm_run is not None else down_t
                self._end_chase(max(self.chase_start, min(calm, down_t)))
            self.stop(down_t, reason="downed")
            return "ended"

        event = None
        if (self.hit_t is None and self.seen_healthy and self._hurt_run is not None
                and t - self._hurt_run >= self.hit_confirm):
            self.hit_t = max(self._hurt_run, self.start_t)
            event = "hit"

        if self.chase_start is None:
            if self._chase_run is not None and t - self._chase_run >= self.chase_on:
                self._begin_chase(max(self._chase_run, self.start_t))
        else:
            if self._calm_run is not None and t - self._calm_run >= self.chase_off:
                self._end_chase(self._calm_run)
        return event

    def _begin_chase(self, t):
        self.chase_start = t
        self.chases += 1

    def _end_chase(self, t):
        length = max(0.0, t - self.chase_start)
        self.chase_accum += length
        self.longest = max(self.longest, length)
        self.chase_start = None

    @property
    def in_chase(self):
        return self.chase_start is not None

    def times(self, now):
        if self.start_t is None:
            return dict(total=0.0, chase=0.0, off=0.0, current=0.0, longest=0.0, hit_at=None, after_hit=0.0)
        ref = self.end_t if self.phase == ENDED else now
        total = max(0.0, ref - self.start_t)
        current = max(0.0, ref - self.chase_start) if self.chase_start is not None else 0.0
        chase = min(total, self.chase_accum + current)
        hit_at = None if self.hit_t is None else self.hit_t - self.start_t
        after_hit = 0.0 if self.hit_t is None else max(0.0, ref - self.hit_t)
        return dict(total=total, chase=chase, off=total - chase, current=current,
                    longest=max(self.longest, current), hit_at=hit_at, after_hit=after_hit)
