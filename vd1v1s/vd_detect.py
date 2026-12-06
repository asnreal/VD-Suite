import os
import sys
from dataclasses import dataclass

import cv2
import numpy as np

ASSETS = os.path.join(getattr(sys, "_MEIPASS", os.path.dirname(os.path.abspath(__file__))), "assets")

CLAW_TEMPLATES = {
    "claw_slash.png": "slash",
    "claw_mask.png": "red",
    "claw_mask_video.png": "red",
}


@dataclass
class Reading:
    portrait_found: bool
    downed: bool
    chase: bool
    injured: bool
    glow: float
    glow_needed: float
    background: float
    red: float
    yellow_bar: float
    claw: float

    @property
    def label(self):
        if self.downed:
            return "DOWNED"
        if self.chase and self.injured:
            return "IN CHASE (injured)"
        if self.chase:
            return "IN CHASE"
        if self.injured:
            return "INJURED"
        return "IDLE" if self.portrait_found else "NO PORTRAIT"


def red_mask(h, s, v):
    return ((h <= 10) | (h >= 170)) & (s >= 120) & (v >= 60)


def slash_mask(h, s, v):
    loose_red = (((h <= 10) | (h >= 170)) & (s >= 100) & (v >= 45)).astype(np.uint8)
    near_red = cv2.dilate(loose_red, np.ones((5, 5), np.uint8)) > 0
    bright = (v >= 150) & (((h <= 12) | (h >= 165)) | (s < 90))
    return bright & near_red


def split_hsv(bgr):
    hsv = cv2.cvtColor(bgr, cv2.COLOR_BGR2HSV)
    return hsv[..., 0], hsv[..., 1], hsv[..., 2]


def _find_bar(mask, min_frac):
    if mask.shape[0] < 3:
        return None
    rows = mask.mean(axis=1)
    pair = np.minimum(rows[:-1], rows[1:])
    hits = np.nonzero(pair >= min_frac)[0]
    if hits.size == 0:
        return None
    end = int(hits[-1])
    r = end
    while r - 1 >= 0 and pair[r - 1] >= min_frac:
        r -= 1
    cols = np.nonzero(mask[r:end + 2].any(axis=0))[0]
    return r, int(cols.min()), int(cols.max()), float(pair[r:end + 1].max())


def _blur(m):
    return cv2.GaussianBlur(m.astype(np.uint8) * 255 if m.dtype == bool else m, (5, 5), 0).astype(np.float32)


class Detector:
    GLOW_MIN = 0.09
    GLOW_DELTA = 0.06
    GLOW_MARGIN = 30
    ZONE_BG_PCT = 60
    CLAW_MIN = 0.75

    def __init__(self, sensitivity=1.0):
        self._claws = []
        for name, kind in CLAW_TEMPLATES.items():
            t = cv2.imread(os.path.join(ASSETS, name), cv2.IMREAD_GRAYSCALE)
            if t is None:
                raise FileNotFoundError(f"assets/{name} is missing (run make_templates.py)")
            t = _blur(t)
            base = 46.0 / max(t.shape[1], 1)
            scaled = [cv2.resize(t, None, fx=base * s, fy=base * s) for s in np.linspace(0.5, 2.3, 19)]
            self._claws.append((kind, scaled))
        self.set_sensitivity(sensitivity)
        self.reset_baseline()

    def set_sensitivity(self, sensitivity):
        k = 1.0 / max(0.3, min(3.0, float(sensitivity)))
        self.glow_min = self.GLOW_MIN * k
        self.glow_delta = self.GLOW_DELTA * k

    def reset_baseline(self):
        self.baseline = None
        self._bucket = []
        self._bucket_t0 = None
        self._claw_cache = None

    def _learn(self, glow, t):
        if self._bucket_t0 is None:
            self._bucket_t0 = t
        self._bucket.append(glow)
        if t - self._bucket_t0 >= 1.0:
            avg = float(np.mean(self._bucket))
            self.baseline = avg if self.baseline is None else min(self.baseline, avg)
            self._bucket, self._bucket_t0 = [], None

    def claw_score(self, h, s, v):
        masks = {"red": _blur(red_mask(h, s, v)), "slash": _blur(slash_mask(h, s, v))}
        best = 0.0
        for kind, scaled in self._claws:
            m = masks[kind]
            for t in scaled:
                if t.shape[0] > m.shape[0] or t.shape[1] > m.shape[1] or t.shape[0] < 8:
                    continue
                r = cv2.matchTemplate(m, t, cv2.TM_CCOEFF_NORMED)
                best = max(best, float(np.nan_to_num(r).max()))
        return best

    def read(self, bgr, t=None):
        h, s, v = split_hsv(bgr)
        H, W = v.shape
        red = red_mask(h, s, v)
        yellow = (h >= 18) & (h <= 38) & (s >= 90) & (v >= 150)
        white = (s <= 45) & (v >= 190)
        red_frac = float(red.mean())

        ybar = _find_bar(yellow, 0.10)
        wbar = _find_bar(white, 0.22)
        bars = [b for b in (wbar, ybar) if b is not None]
        bar = max(bars, key=lambda b: b[0]) if bars else None
        portrait_found = bar is not None

        if bar is not None:
            row, x0, x1, _ = bar
            L = max(10, x1 - x0 + 1)
            top = max(0, int(row - 1.55 * L))
            bottom = max(top + 4, int(row - 0.33 * L))
            pad = int(0.15 * L)
            px0, px1 = max(0, x0 - pad), min(W, x1 + 1 + pad)
        else:
            top, bottom, x0, x1 = 0, max(4, int(H * 0.7)), 0, W - 1
            px0, px1 = 0, W

        downed = ybar is not None and red_frac >= 0.015 and (wbar is None or ybar[0] >= wbar[0])

        claw = 0.0
        if not downed and red_frac >= 0.02:
            if t is not None and self._claw_cache and t - self._claw_cache[0] < 0.1:
                claw = self._claw_cache[1]
            else:
                claw = self.claw_score(h, s, v)
                if t is not None:
                    self._claw_cache = (t, claw)
        injured = (not downed) and claw >= self.CLAW_MIN

        zv = v[top:bottom, px0:px1].astype(np.int16)
        iv = v[top:bottom, x0:x1 + 1].astype(np.int16)
        is_ = s[top:bottom, x0:x1 + 1]
        zh, zw = zv.shape
        if zh and zw:
            e, et = max(2, zw // 8), max(2, zh // 8)
            edge_bg = float(np.median(np.concatenate([zv[:et].ravel(), zv[:, :e].ravel(), zv[:, -e:].ravel()])))
            background = max(edge_bg, float(np.percentile(iv, self.ZONE_BG_PCT)) if iv.size else 0.0)
        else:
            background = 0.0
        thr = max(70.0, background + self.GLOW_MARGIN)
        glow_px = (is_ <= 60) & (iv >= thr) & (iv < 235)
        glow_frac = float(glow_px.mean()) if glow_px.size else 0.0

        if injured:
            needed = self.glow_min
        else:
            base = self.baseline if self.baseline is not None else 0.0
            needed = max(self.glow_min, base + self.glow_delta)

        chase = portrait_found and not downed and glow_frac >= needed

        if t is not None and portrait_found and not downed and not injured:
            self._learn(glow_frac, t)

        return Reading(
            portrait_found=portrait_found, downed=downed, chase=chase, injured=injured,
            glow=glow_frac, glow_needed=needed, background=background, red=red_frac,
            yellow_bar=ybar[3] if ybar else 0.0, claw=claw,
        )
