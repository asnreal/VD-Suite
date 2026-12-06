import ctypes
import threading
from ctypes import wintypes

user32 = ctypes.WinDLL("user32", use_last_error=True)
kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
user32.RegisterHotKey.argtypes = [wintypes.HWND, ctypes.c_int, wintypes.UINT, wintypes.UINT]
user32.UnregisterHotKey.argtypes = [wintypes.HWND, ctypes.c_int]
user32.GetMessageW.argtypes = [ctypes.POINTER(wintypes.MSG), wintypes.HWND, wintypes.UINT, wintypes.UINT]
user32.PostThreadMessageW.argtypes = [wintypes.DWORD, wintypes.UINT, wintypes.WPARAM, wintypes.LPARAM]

WM_HOTKEY, WM_QUIT = 0x0312, 0x0012
MOD_ALT, MOD_CONTROL, MOD_SHIFT, MOD_NOREPEAT = 0x1, 0x2, 0x4, 0x4000

VK = {f"F{i}": 0x6F + i for i in range(1, 25)}
VK.update({chr(c): c for c in range(ord("0"), ord("9") + 1)})
VK.update({chr(c): c for c in range(ord("A"), ord("Z") + 1)})
VK.update({f"NUM{i}": 0x60 + i for i in range(10)})
VK.update({
    "INSERT": 0x2D, "DELETE": 0x2E, "HOME": 0x24, "END": 0x23, "PAGEUP": 0x21, "PAGEDOWN": 0x22,
    "PAUSE": 0x13, "SCROLLLOCK": 0x91, "SPACE": 0x20, "LEFT": 0x25, "UP": 0x26, "RIGHT": 0x27,
    "DOWN": 0x28, "NUM*": 0x6A, "NUM+": 0x6B, "NUM-": 0x6D, "NUM.": 0x6E, "NUM/": 0x6F,
    "`": 0xC0, "-": 0xBD, "=": 0xBB, "[": 0xDB, "]": 0xDD, ";": 0xBA, "'": 0xDE, ",": 0xBC,
    ".": 0xBE, "/": 0xBF, "\\": 0xDC,
})
VK_NAME = {v: k for k, v in VK.items()}
MODS = {"CTRL": MOD_CONTROL, "CONTROL": MOD_CONTROL, "ALT": MOD_ALT, "SHIFT": MOD_SHIFT}


def parse(spec):
    parts = spec.replace("<", "").replace(">", "").upper().split("+")
    key = parts[-1].strip()
    mods = 0
    for p in parts[:-1]:
        if p.strip() not in MODS:
            raise ValueError(f"unknown modifier {p!r} in {spec!r}")
        mods |= MODS[p.strip()]
    if key not in VK:
        raise ValueError(f"unknown key {key!r}")
    return mods, VK[key]


def pretty(spec):
    try:
        mods, vk = parse(spec)
    except ValueError:
        return spec
    names = [n for n, m in (("Ctrl", MOD_CONTROL), ("Alt", MOD_ALT), ("Shift", MOD_SHIFT)) if mods & m]
    return "+".join(names + [VK_NAME[vk]])


class Hotkeys:
    def __init__(self, bindings, callback):
        self.bindings = dict(bindings)
        self.callback = callback
        self.failed = []
        self._tid = None
        self._ready = threading.Event()
        self._thread = threading.Thread(target=self._run, name="hotkeys", daemon=True)

    def start(self):
        self._thread.start()
        self._ready.wait(2.0)
        return self.failed

    def stop(self):
        if self._tid:
            user32.PostThreadMessageW(self._tid, WM_QUIT, 0, 0)
        self._thread.join(1.0)

    def _run(self):
        self._tid = kernel32.GetCurrentThreadId()
        ids = {}
        for i, (cmd, spec) in enumerate(self.bindings.items(), start=1):
            try:
                mods, vk = parse(spec)
            except ValueError as e:
                self.failed.append((cmd, spec, str(e)))
                continue
            if user32.RegisterHotKey(None, i, mods | MOD_NOREPEAT, vk):
                ids[i] = cmd
            else:
                self.failed.append((cmd, spec, "already used by another app (is the timer open twice?)"))
        self._ready.set()
        msg = wintypes.MSG()
        while user32.GetMessageW(ctypes.byref(msg), None, 0, 0) > 0:
            if msg.message == WM_HOTKEY and msg.wParam in ids:
                try:
                    self.callback(ids[msg.wParam])
                except Exception:
                    pass
        for i in ids:
            user32.UnregisterHotKey(None, i)
