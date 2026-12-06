import csv
import ctypes
import datetime as dt
import json
import os
import queue
import sys
import time
import traceback
import tkinter as tk
from tkinter import messagebox

import mss
import numpy as np
from PIL import Image, ImageEnhance, ImageTk

from vd_clock import ENDED, READY, RUNNING, MatchClock
from vd_detect import Detector
from vd_hotkeys import VK_NAME, Hotkeys, pretty

# Packaged inside VD Suite, the settings and results go beside the program.
APP_DIR = os.path.dirname(sys.executable if getattr(sys, "frozen", False) else os.path.abspath(__file__))
CONFIG_PATH = os.path.join(APP_DIR, "config.json")
RESULTS_PATH = os.path.join(APP_DIR, "results.csv")
LOG_PATH = os.path.join(APP_DIR, "vd_timer.log")

DEFAULTS = {
    "mode": "auto",
    "region": None,
    "hotkey_start_stop": "F6",
    "hotkey_reset": "F7",
    "hotkey_chase": "F8",
    "auto_start_on_chase": False,
    "sensitivity": 1.0,
    "show_details": False,
    "beep_on_down": True,
    "overlay_pos": [40, 40],
    "opacity": 0.96,
}
HOTKEY_COMMANDS = {"hotkey_start_stop": "toggle", "hotkey_reset": "reset", "hotkey_chase": "chase"}
HOTKEY_LABELS = {"hotkey_start_stop": "Start / stop / next round", "hotkey_reset": "Reset",
                 "hotkey_chase": "Chase on/off (manual mode)"}
RESULT_FIELDS = ["date", "mode", "total", "in_chase", "off_chase", "chases", "longest_chase",
                 "first_hit_at", "after_hit", "ended_by", "total_seconds"]

BG = "#121418"
PANEL = "#1b1e24"
FG = "#ececec"
MUTED = "#8a8f98"
CHASE = "#ff4d4f"
OFF = "#5aa9ff"
DOWN = "#ffcc00"
INJ = "#ff8c42"
MANUAL = "#b48cff"

FPS = 20
MSS = getattr(mss, "MSS", None) or mss.mss


def log_error(msg):
    try:
        with open(LOG_PATH, "a", encoding="utf-8") as f:
            f.write(f"[{dt.datetime.now():%Y-%m-%d %H:%M:%S}] {msg}\n")
    except OSError:
        pass


def fmt(sec):
    sec = max(0.0, sec)
    tenths = int(sec * 10) % 10
    s = int(sec)
    h, m, s = s // 3600, (s // 60) % 60, s % 60
    return f"{h}:{m:02d}:{s:02d}.{tenths}" if h else f"{m}:{s:02d}.{tenths}"


def set_dpi_aware():
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(2)
    except Exception:
        try:
            ctypes.windll.user32.SetProcessDPIAware()
        except Exception:
            pass


def load_config():
    cfg = dict(DEFAULTS)
    try:
        with open(CONFIG_PATH, encoding="utf-8") as f:
            cfg.update(json.load(f))
    except (OSError, ValueError):
        pass
    return cfg


def save_config(cfg):
    try:
        with open(CONFIG_PATH, "w", encoding="utf-8") as f:
            json.dump(cfg, f, indent=2)
    except OSError as e:
        log_error(f"could not save config: {e}")


def default_region():
    with MSS() as sct:
        mon = sct.monitors[1]
    return {"left": mon["left"] + 10, "top": mon["top"] + mon["height"] - 200, "width": 170, "height": 190}


def append_result(row):
    try:
        if os.path.exists(RESULTS_PATH):
            with open(RESULTS_PATH, newline="", encoding="utf-8") as f:
                header = next(csv.reader(f), [])
            if header != RESULT_FIELDS:
                os.replace(RESULTS_PATH, RESULTS_PATH[:-4] + f"_old_{dt.datetime.now():%Y%m%d_%H%M%S}.csv")
        new = not os.path.exists(RESULTS_PATH)
        with open(RESULTS_PATH, "a", newline="", encoding="utf-8") as f:
            w = csv.DictWriter(f, fieldnames=RESULT_FIELDS)
            if new:
                w.writeheader()
            w.writerow(row)
    except OSError as e:
        log_error(f"could not save results: {e}")


class AreaPicker:
    def __init__(self, root, current, on_done):
        self.on_done = on_done
        with MSS() as sct:
            mon = sct.monitors[0]
            shot = sct.grab(mon)
        self.mon = mon
        img = Image.frombytes("RGB", shot.size, shot.bgra, "raw", "BGRX")
        self.photo = ImageTk.PhotoImage(ImageEnhance.Brightness(img).enhance(0.45))
        self.bright = img

        self.top = tk.Toplevel(root)
        self.top.overrideredirect(True)
        self.top.attributes("-topmost", True)
        self.top.geometry(f"{mon['width']}x{mon['height']}{mon['left']:+d}{mon['top']:+d}")
        c = self.canvas = tk.Canvas(self.top, width=mon["width"], height=mon["height"],
                                    highlightthickness=0, cursor="crosshair", bg="black")
        c.pack()
        c.create_image(0, 0, anchor="nw", image=self.photo)
        cx = mon["width"] // 2
        c.create_rectangle(cx - 330, 20, cx + 330, 92, fill="#000000", outline="#444")
        c.create_text(cx, 44, fill="white", font=("Segoe UI", 14, "bold"),
                      text="Drag a box around the SURVIVOR PORTRAIT")
        c.create_text(cx, 72, fill="#cfcfcf", font=("Segoe UI", 10),
                      text="Include the avatar, the name and the bar under it.   Esc = cancel")
        if current:
            x, y = current["left"] - mon["left"], current["top"] - mon["top"]
            c.create_rectangle(x, y, x + current["width"], y + current["height"],
                               outline="#888", dash=(4, 4))
        self.rect = None
        self.crop_item = None
        self.start = None
        c.bind("<ButtonPress-1>", self._press)
        c.bind("<B1-Motion>", self._drag)
        c.bind("<ButtonRelease-1>", self._release)
        self.top.bind("<Escape>", lambda e: self._finish(None))
        self.top.focus_force()

    def _press(self, e):
        self.start = (e.x, e.y)

    def _drag(self, e):
        if not self.start:
            return
        x0, y0 = self.start
        l, t, r, b = min(x0, e.x), min(y0, e.y), max(x0, e.x), max(y0, e.y)
        if r - l > 2 and b - t > 2:
            self.crop_photo = ImageTk.PhotoImage(self.bright.crop((l, t, r, b)))
            if self.crop_item is None:
                self.crop_item = self.canvas.create_image(l, t, anchor="nw", image=self.crop_photo)
            else:
                self.canvas.itemconfigure(self.crop_item, image=self.crop_photo)
                self.canvas.coords(self.crop_item, l, t)
        if self.rect is None:
            self.rect = self.canvas.create_rectangle(l, t, r, b, outline=CHASE, width=2)
        else:
            self.canvas.coords(self.rect, l, t, r, b)
            self.canvas.tag_raise(self.rect)

    def _release(self, e):
        if not self.start:
            return
        x0, y0 = self.start
        l, t, r, b = min(x0, e.x), min(y0, e.y), max(x0, e.x), max(y0, e.y)
        if r - l < 15 or b - t < 15:
            self.start = None
            return
        self._finish({"left": self.mon["left"] + l, "top": self.mon["top"] + t,
                      "width": r - l, "height": b - t})

    def _finish(self, region):
        self.top.destroy()
        self.on_done(region)


class HotkeyDialog:
    MODIFIER_VKS = {0x10, 0x11, 0x12, 0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0x5B, 0x5C}

    def __init__(self, app):
        self.app = app
        app.stop_hotkeys()
        top = self.top = tk.Toplevel(app.root)
        top.title("Hotkeys")
        top.configure(bg=BG, padx=14, pady=12)
        top.attributes("-topmost", True)
        top.resizable(False, False)
        top.protocol("WM_DELETE_WINDOW", self.close)
        tk.Label(top, text="Click a key, then press the new key (Esc = cancel).",
                 bg=BG, fg=MUTED, font=("Segoe UI", 9)).grid(row=0, column=0, columnspan=2, sticky="w", pady=(0, 8))
        self.keys = {}
        for i, (name, label) in enumerate(HOTKEY_LABELS.items(), start=1):
            tk.Label(top, text=label, bg=BG, fg=FG, font=("Segoe UI", 10)).grid(row=i, column=0, sticky="w", pady=3)
            k = tk.Label(top, text=pretty(app.cfg[name]), bg=PANEL, fg=FG, font=("Consolas", 11, "bold"),
                         width=14, pady=3, cursor="hand2", relief="flat")
            k.grid(row=i, column=1, padx=(14, 0), pady=3)
            k.bind("<Button-1>", lambda e, n=name: self.listen(n))
            self.keys[name] = k
        self.msg = tk.Label(top, text="", bg=BG, fg=INJ, font=("Segoe UI", 9))
        self.msg.grid(row=9, column=0, columnspan=2, sticky="w", pady=(6, 0))
        done = tk.Label(top, text="Done", bg="#2a2e36", fg=FG, font=("Segoe UI", 10, "bold"),
                        padx=16, pady=4, cursor="hand2")
        done.grid(row=10, column=1, sticky="e", pady=(8, 0))
        done.bind("<Button-1>", lambda e: self.close())
        self.waiting = None
        top.bind("<KeyPress>", self.on_key)
        top.geometry(f"+{app.root.winfo_x()}+{app.root.winfo_y() + app.root.winfo_height() + 8}")
        top.focus_force()

    def listen(self, name):
        self._restore()
        self.waiting = name
        self.keys[name].configure(text="press a key…", fg=DOWN)
        self.msg.configure(text="")
        self.top.focus_force()

    def _restore(self):
        for n, k in self.keys.items():
            k.configure(text=pretty(self.app.cfg[n]), fg=FG)

    def on_key(self, e):
        if not self.waiting:
            return
        if e.keysym == "Escape":
            self.waiting = None
            self._restore()
            return "break"
        if e.keycode in self.MODIFIER_VKS:
            return "break"
        key = VK_NAME.get(e.keycode)
        if key is None:
            self.msg.configure(text=f"That key ({e.keysym}) isn't supported, pick another.")
            return "break"
        mods = [m for m, bit in (("ctrl", 0x4), ("alt", 0x20000), ("shift", 0x1)) if e.state & bit]
        spec = "+".join(mods + [key])
        for other, label in HOTKEY_LABELS.items():
            if other != self.waiting and pretty(self.app.cfg[other]) == pretty(spec):
                self.msg.configure(text=f"{pretty(spec)} is already used for “{label}”.")
                return "break"
        self.app.cfg[self.waiting] = spec
        self.waiting = None
        self._restore()
        save_config(self.app.cfg)
        return "break"

    def close(self):
        self.top.destroy()
        self.app.hotkey_dialog = None
        self.app.start_hotkeys()


class App:
    def __init__(self):
        self.cfg = load_config()
        if not self.cfg.get("region"):
            self.cfg["region"] = default_region()
            self.first_run = True
        else:
            self.first_run = False

        self.detector = Detector(self.cfg["sensitivity"])
        self.clock = MatchClock(auto_start_on_chase=self.cfg["auto_start_on_chase"])
        self.cmds = queue.Queue()
        self.history = []
        self.reading = None
        self.capture_error = None
        self.picking = False
        self.hotkey_dialog = None
        self.hk = None
        self.hotkey_failed = []
        self.hint = None
        self.sct = MSS()

        self.root = tk.Tk()
        self.root.title("VD 1v1 Timer")
        self.root.overrideredirect(True)
        self.root.attributes("-topmost", True)
        self.root.attributes("-alpha", self.cfg["opacity"])
        self.root.configure(bg=BG)
        x, y = self.cfg["overlay_pos"]
        self.root.geometry(f"+{x}+{y}")
        self._build_ui()
        self.start_hotkeys()
        self.root.after(100, self._tick)
        if self.first_run and self.auto:
            self._flash_hint("First time: click Area and box the survivor portrait")

    @property
    def auto(self):
        return self.cfg["mode"] != "manual"

    def key(self, name):
        return pretty(self.cfg[name])

    def _build_ui(self):
        r = self.root
        outer = tk.Frame(r, bg=BG, highlightthickness=1, highlightbackground="#2c3038")
        outer.pack(fill="both", expand=True)

        head = tk.Frame(outer, bg=PANEL)
        head.pack(fill="x")
        title = tk.Label(head, text="VD 1v1 TIMER", bg=PANEL, fg=MUTED, font=("Segoe UI", 8, "bold"), padx=8, pady=4)
        title.pack(side="left")
        for w in (head, title):
            w.bind("<ButtonPress-1>", self._drag_start)
            w.bind("<B1-Motion>", self._drag_move)
            w.bind("<ButtonRelease-1>", self._drag_end)

        def hbtn(text, cmd, fg=MUTED, side="right"):
            b = tk.Label(head, text=text, bg=PANEL, fg=fg, font=("Segoe UI", 9), padx=6, pady=3, cursor="hand2")
            b.pack(side=side)
            b.bind("<Button-1>", lambda e: cmd(e))
            b.bind("<Enter>", lambda e: b.configure(bg="#2a2e36"))
            b.bind("<Leave>", lambda e: b.configure(bg=PANEL))
            return b

        self.mode_btn = hbtn("", lambda e: self.toggle_mode(), side="left")
        self.mode_btn.configure(font=("Segoe UI", 8, "bold"))
        hbtn("✕", lambda e: self.quit())
        hbtn("⚙", self._show_menu)
        self.area_btn = hbtn("Area", lambda e: self.pick_area())
        hbtn("Reset", lambda e: self.cmds.put("reset"))
        self.start_btn = hbtn("Start", lambda e: self.cmds.put("toggle"), fg=FG)

        body = tk.Frame(outer, bg=BG, padx=12, pady=6)
        body.pack(fill="both")

        self.total_lbl = tk.Label(body, text="0:00.0", bg=BG, fg=MUTED, font=("Consolas", 32, "bold"))
        self.total_lbl.grid(row=0, column=0, columnspan=3, sticky="w")

        def row(n, text, color):
            lab = tk.Label(body, text=text, bg=BG, fg=color, font=("Segoe UI", 9, "bold"))
            lab.grid(row=n, column=0, sticky="w")
            val = tk.Label(body, text="0:00.0", bg=BG, fg=FG, font=("Consolas", 15, "bold"))
            val.grid(row=n, column=1, sticky="w", padx=(10, 0))
            aux = tk.Label(body, text="", bg=BG, fg=color, font=("Consolas", 10))
            aux.grid(row=n, column=2, sticky="w", padx=(8, 0))
            return lab, val, aux

        _, self.chase_lbl, self.cur_lbl = row(1, "IN CHASE", CHASE)
        _, self.off_lbl, _ = row(2, "OFF CHASE", OFF)
        self.hit_row = row(3, "AFTER HIT", INJ)

        self.stats_lbl = tk.Label(body, text="", bg=BG, fg=MUTED, font=("Segoe UI", 9))
        self.stats_lbl.grid(row=4, column=0, columnspan=3, sticky="w", pady=(2, 0))
        self.status_lbl = tk.Label(body, text="", bg=BG, fg=MUTED, font=("Segoe UI", 10, "bold"))
        self.status_lbl.grid(row=5, column=0, columnspan=3, sticky="w", pady=(4, 0))
        self.phase_lbl = tk.Label(body, text="", bg=BG, fg=MUTED, font=("Segoe UI", 9), justify="left")
        self.phase_lbl.grid(row=6, column=0, columnspan=3, sticky="w")
        self.hist_lbl = tk.Label(body, text="", bg=BG, fg=MUTED, font=("Consolas", 9), justify="left")
        self.hist_lbl.grid(row=7, column=0, columnspan=3, sticky="w", pady=(4, 0))
        self.detail_lbl = tk.Label(body, text="", bg=BG, fg="#6b717c", font=("Consolas", 8), justify="left")
        self.detail_lbl.grid(row=8, column=0, columnspan=3, sticky="w")
        self._apply_mode_ui()

    def _apply_mode_ui(self):
        self.mode_btn.configure(text="AUTO" if self.auto else "MANUAL", fg=OFF if self.auto else MANUAL)
        for w in self.hit_row:
            if self.auto:
                w.grid()
            else:
                w.grid_remove()

    def toggle_mode(self):
        self.cfg["mode"] = "manual" if self.auto else "auto"
        save_config(self.cfg)
        self.reading = None
        self._apply_mode_ui()

    def _show_menu(self, e):
        m = tk.Menu(self.root, tearoff=0)
        self._vars = {
            "mode": tk.StringVar(value=self.cfg["mode"]),
            "auto_start_on_chase": tk.BooleanVar(value=self.cfg["auto_start_on_chase"]),
            "beep_on_down": tk.BooleanVar(value=self.cfg["beep_on_down"]),
            "show_details": tk.BooleanVar(value=self.cfg["show_details"]),
            "sensitivity": tk.DoubleVar(value=self.cfg["sensitivity"]),
        }
        m.add_radiobutton(label="Auto: detect from the screen", value="auto", variable=self._vars["mode"],
                          command=self._apply_menu)
        m.add_radiobutton(label="Manual: just a stopwatch", value="manual", variable=self._vars["mode"],
                          command=self._apply_menu)
        m.add_separator()
        m.add_checkbutton(label="Auto-start when the first chase begins", variable=self._vars["auto_start_on_chase"],
                          command=self._apply_menu)
        m.add_checkbutton(label="Beep when the survivor is downed", variable=self._vars["beep_on_down"],
                          command=self._apply_menu)
        m.add_checkbutton(label="Show detection details", variable=self._vars["show_details"], command=self._apply_menu)
        sens = tk.Menu(m, tearoff=0)
        for label, val in (("Low", 0.75), ("Normal", 1.0), ("High", 1.3), ("Very high", 1.6)):
            sens.add_radiobutton(label=label, value=val, variable=self._vars["sensitivity"], command=self._apply_menu)
        m.add_cascade(label="Chase sensitivity", menu=sens)
        m.add_separator()
        m.add_command(label="Select portrait area…", command=self.pick_area)
        m.add_command(label=f"Change hotkeys…   ({self.key('hotkey_start_stop')} / {self.key('hotkey_reset')}"
                            f" / {self.key('hotkey_chase')})", command=self.open_hotkeys)
        m.add_command(label="Open results file", command=self._open_results)
        m.add_separator()
        m.add_command(label="Exit", command=self.quit)
        m.tk_popup(e.x_root, e.y_root)

    def _apply_menu(self):
        mode_changed = self._vars["mode"].get() != self.cfg["mode"]
        for k in ("mode", "auto_start_on_chase", "beep_on_down", "show_details", "sensitivity"):
            self.cfg[k] = self._vars[k].get()
        self.clock.auto_start_on_chase = bool(self.cfg["auto_start_on_chase"])
        self.detector.set_sensitivity(self.cfg["sensitivity"])
        save_config(self.cfg)
        if mode_changed:
            self.reading = None
            self._apply_mode_ui()

    def _open_results(self):
        if os.path.exists(RESULTS_PATH):
            os.startfile(RESULTS_PATH)
        else:
            messagebox.showinfo("VD 1v1 Timer", "No results yet. They're saved here after each round.", parent=self.root)

    def _drag_start(self, e):
        self._drag_off = (e.x_root - self.root.winfo_x(), e.y_root - self.root.winfo_y())

    def _drag_move(self, e):
        dx, dy = self._drag_off
        self.root.geometry(f"+{e.x_root - dx}+{e.y_root - dy}")

    def _drag_end(self, e):
        self.cfg["overlay_pos"] = [self.root.winfo_x(), self.root.winfo_y()]
        save_config(self.cfg)

    def _flash_hint(self, text):
        self.hint = (text, time.perf_counter() + 8)

    def start_hotkeys(self):
        self.stop_hotkeys()
        bindings = {cmd: self.cfg[name] for name, cmd in HOTKEY_COMMANDS.items()}
        self.hk = Hotkeys(bindings, self.cmds.put)
        self.hotkey_failed = self.hk.start()
        for cmd, spec, why in self.hotkey_failed:
            log_error(f"hotkey {spec} for {cmd} not available: {why}")

    def stop_hotkeys(self):
        if self.hk:
            self.hk.stop()
            self.hk = None

    def open_hotkeys(self):
        if self.hotkey_dialog is None:
            self.hotkey_dialog = HotkeyDialog(self)

    def toggle(self, now):
        if self.clock.phase == READY:
            self.clock.start(now)
        elif self.clock.phase == RUNNING:
            self.clock.stop(now, "stopped")
            self._record()
        else:
            self.detector.reset_baseline()
            self.clock.start(now)

    def reset(self):
        self.clock.reset()
        self.detector.reset_baseline()

    def pick_area(self):
        if self.picking:
            return
        self.picking = True
        self.root.withdraw()

        def done(region):
            self.picking = False
            if region:
                self.cfg["region"] = region
                save_config(self.cfg)
                self.detector.reset_baseline()
                self.first_run = False
                self.hint = None
            self.root.deiconify()
            self.root.attributes("-topmost", True)

        def open_picker():
            try:
                AreaPicker(self.root, self.cfg.get("region"), done)
            except Exception as e:
                log_error("area picker: " + traceback.format_exc())
                done(None)
                messagebox.showerror("VD 1v1 Timer", f"Couldn't take a screenshot: {e}", parent=self.root)

        self.root.after(150, open_picker)

    def _record(self):
        c = self.clock
        t = c.times(c.end_t)
        row = {
            "date": f"{dt.datetime.now():%Y-%m-%d %H:%M:%S}",
            "mode": self.cfg["mode"],
            "total": fmt(t["total"]), "in_chase": fmt(t["chase"]), "off_chase": fmt(t["off"]),
            "chases": c.chases, "longest_chase": fmt(t["longest"]),
            "first_hit_at": "" if t["hit_at"] is None else fmt(t["hit_at"]),
            "after_hit": "" if t["hit_at"] is None else fmt(t["after_hit"]),
            "ended_by": c.end_reason, "total_seconds": f"{t['total']:.2f}",
        }
        self.history.append(row)
        append_result(row)

    def _capture(self):
        reg = self.cfg["region"]
        shot = self.sct.grab({k: int(reg[k]) for k in ("left", "top", "width", "height")})
        return np.ascontiguousarray(np.asarray(shot)[:, :, :3])

    def _tick(self):
        try:
            now = time.perf_counter()
            while True:
                try:
                    cmd = self.cmds.get_nowait()
                except queue.Empty:
                    break
                if cmd == "toggle":
                    self.toggle(now)
                elif cmd == "reset":
                    self.reset()
                elif cmd == "chase" and not self.auto:
                    self.clock.toggle_chase(now)

            if self.auto and not self.picking:
                try:
                    frame = self._capture()
                    self.capture_error = None
                    self.reading = self.detector.read(frame, now)
                except Exception as e:
                    self.reading = None
                    self.capture_error = str(e)

                rd = self.reading
                if rd is not None and rd.portrait_found:
                    ev = self.clock.feed(now, rd.chase, rd.downed, rd.injured)
                    if ev == "ended":
                        self._record()
                        if self.cfg["beep_on_down"]:
                            try:
                                import winsound
                                winsound.MessageBeep(winsound.MB_ICONASTERISK)
                            except Exception:
                                pass
            self._render(now)
        except Exception:
            log_error(traceback.format_exc())
        finally:
            self.root.after(int(1000 / FPS), self._tick)

    def _render(self, now):
        c, rd = self.clock, self.reading
        t = c.times(now)
        ss, rs, cs = self.key("hotkey_start_stop"), self.key("hotkey_reset"), self.key("hotkey_chase")

        self.total_lbl.configure(text=fmt(t["total"]),
                                 fg={READY: MUTED, RUNNING: FG}.get(c.phase, DOWN if c.end_reason == "downed" else FG))
        self.chase_lbl.configure(text=fmt(t["chase"]))
        self.off_lbl.configure(text=fmt(t["off"]))
        self.cur_lbl.configure(text=f"● now {fmt(t['current'])}" if c.in_chase and c.phase == RUNNING else "")
        _, hit_val, hit_aux = self.hit_row
        if t["hit_at"] is None:
            hit_val.configure(text="—")
            hit_aux.configure(text="no hit yet" if c.phase == RUNNING else "")
        else:
            hit_val.configure(text=fmt(t["after_hit"]))
            hit_aux.configure(text=f"hit at {fmt(t['hit_at'])}")
        self.stats_lbl.configure(text=f"Chases: {c.chases}    Longest: {fmt(t['longest'])}" if c.start_t else "")
        self.start_btn.configure(text={READY: "Start", RUNNING: "Stop"}.get(c.phase, "Next"))

        if not self.auto:
            st, col = f"MANUAL · {cs} = chase on/off", MANUAL
        elif self.capture_error:
            st, col = "Can't read that area. Click Area to pick it again", INJ
        elif rd is None:
            st, col = "…", MUTED
        elif not rd.portrait_found:
            st, col = "No portrait found. Click Area to box it", MUTED
        else:
            col = {"DOWNED": DOWN, "IN CHASE": CHASE, "IN CHASE (injured)": CHASE, "INJURED": INJ}.get(rd.label, MUTED)
            st = f"● {rd.label}"
        self.status_lbl.configure(text=st, fg=col)

        if c.phase == READY:
            ph = f"Ready. {ss} = start"
            if self.auto and c.auto_start_on_chase:
                ph += "  (or starts on first chase)"
        elif c.phase == RUNNING:
            ph = (f"Running. Stops when downed ({ss} = stop, {rs} = reset)" if self.auto
                  else f"Running. {ss} = stop, {cs} = chase, {rs} = reset")
        else:
            how = "DOWNED" if c.end_reason == "downed" else "Stopped"
            ph = f"{how} at {fmt(t['total'])}. {ss} = next round, {rs} = reset"
        if self.hint and now < self.hint[1]:
            ph = self.hint[0]
        for cmd, spec, why in self.hotkey_failed:
            ph += f"\n{pretty(spec)} not working: {why}"
        self.phase_lbl.configure(text=ph)

        if self.history:
            lines = []
            for i, h in list(enumerate(self.history, 1))[-5:]:
                tail = f" hit {h['after_hit']:>6}" if h["after_hit"] else ""
                tag = "" if h["ended_by"] == "downed" else " (stop)"
                lines.append(f"#{i:<2}{h['total']:>7} ch {h['in_chase']:>6} off {h['off_chase']:>6}{tail}{tag}")
            self.hist_lbl.configure(text="\n".join(lines))
        else:
            self.hist_lbl.configure(text="")

        if self.auto and self.cfg["show_details"] and rd is not None:
            base = "-" if self.detector.baseline is None else f"{self.detector.baseline:.2f}"
            self.detail_lbl.configure(text=(
                f"glow {rd.glow:.2f} (chase ≥ {rd.glow_needed:.2f}, idle {base})  bg {rd.background:.0f}\n"
                f"claw {rd.claw:.2f} (injured ≥ {self.detector.CLAW_MIN:.2f})  red {rd.red:.3f}  "
                f"yellow {rd.yellow_bar:.2f}"))
        else:
            self.detail_lbl.configure(text="")

    def quit(self):
        save_config(self.cfg)
        try:
            self.stop_hotkeys()
        except Exception:
            pass
        self.root.destroy()

    def run(self):
        self.root.mainloop()


def main():
    set_dpi_aware()
    try:
        App().run()
    except Exception:
        log_error(traceback.format_exc())
        raise


if __name__ == "__main__":
    main()
