"""Accessibility checks of the WinUI 3 prototype (spec 003, quickstart C10, C11, C13).
Tooling, not evidence. Reuses the helpers of acceptance-driver-text.py.

  python tools/trials/windows-11-x64/a11y-driver-text.py EXE {c10|c11|c13} [--tmp DIR]

c10: Tab through the Project page, grab the screen around each focused control and look for the focus ring.
c11: start Narrator, check it runs with the app focused, read the UIA names, stop Narrator.
c13: save the high contrast setting to DIR, turn high contrast on, restart the app, measure colours and
     contrast ratios, restore the setting in a finally block and verify it.
Screenshots stay in DIR (default %TEMP%), never in the repository.
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import importlib.util
import json
import os
import subprocess
import sys
import tempfile
import time

import uiautomation as auto
from PIL import ImageGrab

HERE = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location("acc", os.path.join(HERE, "acceptance-driver-text.py"))
acc = importlib.util.module_from_spec(spec)
spec.loader.exec_module(acc)

ctypes.windll.user32.SetProcessDPIAware()
U32 = ctypes.windll.user32


# ---------------------------------------------------------------- colour helpers
def lin(c):
    c = c / 255.0
    return c / 12.92 if c <= 0.03928 else ((c + 0.055) / 1.055) ** 2.4


def lum(rgb):
    r, g, b = rgb[:3]
    return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b)


def ratio(a, b):
    la, lb = lum(a), lum(b)
    if la < lb:
        la, lb = lb, la
    return (la + 0.05) / (lb + 0.05)


def hexc(rgb):
    return "#%02X%02X%02X" % tuple(rgb[:3])


def grab(rect):
    return ImageGrab.grab(bbox=rect, all_screens=True).convert("RGB")


def dist(a, b):
    return max(abs(a[i] - b[i]) for i in range(3))


# ---------------------------------------------------------------- high contrast API
class HIGHCONTRAST(ctypes.Structure):
    _fields_ = [("cbSize", wt.UINT), ("dwFlags", wt.DWORD), ("lpszDefaultScheme", wt.LPWSTR)]


SPI_GETHIGHCONTRAST, SPI_SETHIGHCONTRAST = 0x42, 0x43
HCF_HIGHCONTRASTON = 1
SPIF_UPDATEINIFILE, SPIF_SENDCHANGE = 1, 2


def get_hc():
    hc = HIGHCONTRAST()
    hc.cbSize = ctypes.sizeof(HIGHCONTRAST)
    buf = ctypes.create_unicode_buffer(512)  # the scheme name buffer must be allocated by the caller
    hc.lpszDefaultScheme = ctypes.cast(buf, wt.LPWSTR)
    if not U32.SystemParametersInfoW(SPI_GETHIGHCONTRAST, hc.cbSize, ctypes.byref(hc), 0):
        raise OSError("SPI_GETHIGHCONTRAST failed")
    return {"cbSize": hc.cbSize, "dwFlags": hc.dwFlags, "scheme": buf.value}


def set_hc(flags, scheme):
    hc = HIGHCONTRAST()
    hc.cbSize = ctypes.sizeof(HIGHCONTRAST)
    hc.dwFlags = flags
    buf = ctypes.create_unicode_buffer(scheme) if scheme else None
    hc.lpszDefaultScheme = ctypes.cast(buf, wt.LPWSTR) if buf else None
    if not U32.SystemParametersInfoW(SPI_SETHIGHCONTRAST, hc.cbSize, ctypes.byref(hc),
                                     SPIF_UPDATEINIFILE | SPIF_SENDCHANGE):
        raise OSError("SPI_SETHIGHCONTRAST failed")


# ---------------------------------------------------------------- C10
def set_app_theme(app, which):
    """Settings > theme through UI Automation: which is 'Dark theme', 'Light theme' or 'Follow Windows (default)'."""
    app.go("Settings", "Settings")
    acc.force_foreground(app.main.NativeWindowHandle)
    rb = next(c for c in app.page_walk() if c.ControlTypeName == "RadioButtonControl" and c.Name == which)
    rb.GetSelectionItemPattern().Select()
    time.sleep(1.0)


def c10(app, tmp, theme=None):
    if theme:
        set_app_theme(app, {"dark": "Dark theme", "light": "Light theme"}[theme])
    try:
        return c10_run(app, tmp, theme)
    finally:
        if theme:
            set_app_theme(app, "Follow Windows (default)")
            print("app theme restored to Follow Windows")


def c10_run(app, tmp, theme=None):
    light = True
    try:
        import winreg
        k = winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize")
        light = winreg.QueryValueEx(k, "AppsUseLightTheme")[0] == 1
    except OSError:
        pass
    if theme:
        light = theme == "light"
    ring = (0x1A, 0x1A, 0x1A) if light else (0xFF, 0xFF, 0xFF)  # E4000000 over F3F3F3 ~ 1A1A1A; FFFFFF on 202020
    bg = (0xF3, 0xF3, 0xF3) if light else (0x20, 0x20, 0x20)
    print("theme: %s, expected ring %s on %s" % ("light" if light else "dark", hexc(ring), hexc(bg)))
    app.go("Project", "Project")
    acc.force_foreground(app.main.NativeWindowHandle)
    first = next(b for b in app.page_buttons() if b.Name.startswith("New project"))
    acc.retry(first.SetFocus)
    def band_count(im, w, h):
        """Straight ring lines: rows and columns holding a run of ring-coloured pixels of at least 60 % of the
        control width or height, inside the box (control + 8 px). Returns (rows, cols, dominant colour)."""
        W, H = im.size
        m = [[dist(im.getpixel((x, y)), ring) <= 24 for x in range(W)] for y in range(H)]
        def longest(line):
            best = cur = 0
            for v in line:
                cur = cur + 1 if v else 0
                best = max(best, cur)
            return best
        rows = [y for y in range(H) if longest(m[y]) >= 0.6 * w]
        cols = [x for x in range(W) if longest([m[y][x] for y in range(H)]) >= 0.6 * h]
        cnt = {}
        for y in rows:
            for x in range(W):
                if m[y][x]:
                    p = im.getpixel((x, y))
                    cnt[p] = cnt.get(p, 0) + 1
        dom = max(cnt, key=cnt.get) if cnt else None
        return (len(rows), len(cols), dom)

    results, prev = [], None
    for i in range(24):
        auto.SendKeys("{Tab}", waitTime=0.05)
        time.sleep(0.35)
        if prev is not None:  # the previous control has lost the focus: its band is the unfocused reference
            kind, name, r, box, n_f = prev
            n_u = band_count(grab(box), r.width(), r.height())
            results.append({"kind": kind, "name": name[:30], "ring_lines_focused(rows,cols)": n_f[:2],
                            "ring_lines_unfocused": n_u[:2], "colour": hexc(n_f[2]) if n_f[2] else None})
            prev = None
        f = acc.retry(auto.GetFocusedControl)
        if f is None:
            continue
        r = acc.retry(lambda: f.BoundingRectangle)
        if r.width() < 4 or r.height() < 4:
            continue
        kind = f.ControlTypeName.replace("Control", "")
        name = acc.retry(lambda: f.Name) or ""
        pad = 8
        box = (r.left - pad, r.top - pad, r.right + pad, r.bottom + pad)
        img = grab(box)
        if len(results) < 4:
            img.resize((img.size[0] * 4, img.size[1] * 4)).save(os.path.join(tmp, "c10%s-%02d-%s.png" % ("-" + theme if theme else "", len(results), kind)))
        n_f = band_count(img, r.width(), r.height())
        prev = (kind, name, r, box, n_f)
    for x in results:
        print(json.dumps(x))
    return results


# ---------------------------------------------------------------- C11
def c11(app, tmp):
    out = {}
    narr = lambda: "narrator.exe" in subprocess.run(["tasklist", "/FI", "IMAGENAME eq narrator.exe", "/NH"],
                                                      capture_output=True, text=True).stdout.lower()
    out["narrator_before"] = narr()
    # PowerShell hotkey is unreliable: use the Win+Ctrl+Enter key events, fall back to narrator.exe
    VK_LWIN, VK_CTRL, VK_RET = 0x5B, 0x11, 0x0D
    def chord():
        for vk in (VK_LWIN, VK_CTRL, VK_RET):
            U32.keybd_event(vk, 0, 0, 0)
        time.sleep(0.1)
        for vk in (VK_RET, VK_CTRL, VK_LWIN):
            U32.keybd_event(vk, 0, 2, 0)
    try:
        acc.force_foreground(app.main.NativeWindowHandle)
        chord()
        time.sleep(5)
        started = narr()
        method = "Win+Ctrl+Enter"
        if not started:
            subprocess.Popen([os.path.join(os.environ["SystemRoot"], "System32", "narrator.exe")])
            time.sleep(5)
            started = narr()
            method = "narrator.exe"
        out["narrator_running"] = started
        out["start_method"] = method
        acc.force_foreground(app.main.NativeWindowHandle)
        time.sleep(1)
        fg = U32.GetForegroundWindow()
        out["app_foreground_with_narrator"] = fg == app.main.NativeWindowHandle
        app.go("Project", "Project")
        rows = []
        for c in app.page_walk():
            rows.append((c.ControlTypeName, c.Name or "", c.AutomationId))
        inter = [r for r in rows if r[0] in acc.INTERACTIVE]
        out["project_interactive"] = len(inter)
        out["project_unnamed_interactive"] = [r for r in inter if not r[1]]
        out["project_named_sample"] = [("%s:%s" % (r[0].replace("Control", ""), r[1])) for r in inter if r[1]][:12]
        # nav items too
        navs = app.nav_items()
        out["nav_items"] = len(navs)
        out["nav_unnamed"] = sum(1 for n in navs if not n.Name)
        # player window
        app.go("Workshop", "Workshop")
        btn = next(b for b in app.page_buttons() if b.Name == "Open workshop window")
        btn.GetInvokePattern().Invoke()
        player = acc.wait_for(lambda: acc.window_named(app.pid, "Loomora: workshop"), 10)
        if player is None:
            out["player"] = "window not found"
        else:
            prow = [(c.ControlTypeName, c.Name or "", c.AutomationId) for c in acc.walk(player, maxdepth=12)]
            pint = [r for r in prow if r[0] in acc.INTERACTIVE]
            out["player_interactive"] = len(pint)
            out["player_unnamed_interactive"] = [r for r in pint if not r[1]]
            out["player_named"] = [("%s:%s" % (r[0].replace("Control", ""), r[1])) for r in pint if r[1]]
            auto.SendKeys("{Esc}", waitTime=0.1)
            time.sleep(1)
    finally:
        # stop Narrator with the same chord (taskkill is refused: Narrator runs with UIAccess), up to 3 tries
        out["stop_attempts"] = 0
        while narr() and out["stop_attempts"] < 3:
            out["stop_attempts"] += 1
            acc.force_foreground(app.main.NativeWindowHandle)
            chord()
            time.sleep(3)
        out["stopped_by"] = "chord"
        out["narrator_after"] = narr()
    print(json.dumps(out, indent=1, ensure_ascii=False))
    return out


# ---------------------------------------------------------------- C13
def reg_hc():
    import winreg
    k = winreg.OpenKey(winreg.HKEY_CURRENT_USER, r"Control Panel\Accessibility\HighContrast")
    return {n: winreg.QueryValueEx(k, n)[0] for n in ("Flags", "High Contrast Scheme")}


def scheme_names():
    """Localised names of the built-in high contrast schemes (themeui.dll string ids 850-856)."""
    k32 = ctypes.windll.kernel32
    k32.LoadLibraryExW.restype = ctypes.c_void_p
    h = k32.LoadLibraryExW("themeui.dll", None, 0x20)  # LOAD_LIBRARY_AS_DATAFILE
    names = {}
    buf = ctypes.create_unicode_buffer(256)
    for i in range(845, 860):
        if U32.LoadStringW(ctypes.c_void_p(h), i, buf, 256):
            names[i] = buf.value
    return names


def c13(exe, tmp, contains="", marker="hc-before.json"):
    saved = get_hc()
    saved["registry"] = reg_hc()
    saved_scheme = saved["scheme"] or saved["registry"]["High Contrast Scheme"]
    path = os.path.join(tmp, marker)
    with open(path, "w") as fh:
        json.dump(saved, fh)
    print("saved before:", saved, "->", path)
    app = None
    out = {"before": saved}
    try:
        if saved["dwFlags"] & HCF_HIGHCONTRASTON:
            raise SystemExit("high contrast already on: not changing it")
        scheme = saved_scheme or "High Contrast Black"
        if contains:
            names = scheme_names()
            out["schemes"] = names
            alts = [contains.lower()] + (["blanc"] if contains.lower() == "white" else [])
            scheme = next((n for n in names.values() if any(a in n.lower() for a in alts)), None)
            if scheme is None:
                raise SystemExit("no scheme matching %r in %s" % (contains, names))
        out["scheme_used"] = scheme
        set_hc(HCF_HIGHCONTRASTON, scheme)
        time.sleep(2)
        out["during"] = get_hc()
        G = ctypes.windll.user32.GetSysColor
        def sc(i):
            v = G(i)
            return hexc((v & 255, (v >> 8) & 255, (v >> 16) & 255))
        out["syscolors_during"] = {"WINDOW": sc(5), "WINDOWTEXT": sc(8), "BTNFACE": sc(15), "HIGHLIGHT": sc(13),
                                   "GRAYTEXT": sc(17)}
        app = acc.App(exe)
        app.start()
        time.sleep(2)
        acc.force_foreground(app.main.NativeWindowHandle)
        app.go("Project", "Project")
        time.sleep(1)
        win = app.refresh()
        r = win.BoundingRectangle
        shot = grab((r.left, r.top, r.right, r.bottom))
        shot.save(os.path.join(tmp, "c13-main.png"))
        W, H = shot.size
        # find title and body text rectangles through UIA
        texts = [c for c in app.page_walk() if c.ControlTypeName == "TextControl" and c.Name]
        title = next((c for c in texts if c.Name == "Project"), None)
        body = next((c for c in texts if len(c.Name) > 25), None)
        def measure(c):
            br = c.BoundingRectangle
            im = grab((br.left, br.top, br.right, br.bottom))
            px = list(im.get_flattened_data()) if hasattr(im, 'get_flattened_data') else list(im.getdata())
            counts = {}
            for p in px:
                counts[p] = counts.get(p, 0) + 1
            bgc = max(counts, key=counts.get)
            fg = max(counts, key=lambda p: ratio(p, bgc))
            return {"name": c.Name[:40], "bg": hexc(bgc), "fg": hexc(fg), "ratio": round(ratio(fg, bgc), 2)}
        out["title"] = measure(title) if title else None
        out["body"] = measure(body) if body else None
        # page background: a pixel in the page area away from controls (right-bottom corner of the content)
        pts = [(W - 20, H - 20), (W - 60, H // 2), (W // 2 + 200, H - 20)]
        out["page_bg_samples"] = [hexc(shot.getpixel(p)) for p in pts]
        # UIA names
        rows = [(c.ControlTypeName, c.Name or "") for c in app.page_walk()]
        inter = [r for r in rows if r[0] in acc.INTERACTIVE]
        out["interactive"] = len(inter)
        out["unnamed_interactive"] = sum(1 for r in inter if not r[1])
        out["sample_named"] = [r[1] for r in inter if r[1]][:8]
        out["nav_items"] = len(app.nav_items())
    finally:
        try:
            if app is not None:
                app.close()
        finally:
            set_hc(saved["dwFlags"], saved_scheme)
            time.sleep(2)
            out["after"] = get_hc()
            out["after"]["registry"] = reg_hc()
            out["restored"] = (out["after"]["dwFlags"] == saved["dwFlags"]
                               and out["after"]["registry"] == saved["registry"])
            print(json.dumps(out, indent=1, ensure_ascii=False))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe")
    ap.add_argument("check", choices=["c10", "c11", "c13"])
    ap.add_argument("--tmp", default=tempfile.gettempdir())
    ap.add_argument("--theme", choices=["dark", "light"], help="c10: set the app theme first, restore Follow Windows after")
    ap.add_argument("--scheme", default="", help="c13: part of the high contrast scheme name, e.g. White")
    ap.add_argument("--marker", default="hc-before.json", help="c13: file name of the saved HIGHCONTRAST structure")
    args = ap.parse_args()
    if args.check == "c13":
        c13(args.exe, args.tmp, args.scheme, args.marker)
        return
    app = acc.App(args.exe)
    app.start()
    try:
        if args.check == "c10":
            c10(app, args.tmp, args.theme)
        else:
            c11(app, args.tmp)
    finally:
        print("closed:", app.close())


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
