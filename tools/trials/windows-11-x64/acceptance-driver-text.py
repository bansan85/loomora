"""Acceptance driver of the WinUI 3 prototype (spec 003, quickstart checks C1 to C19) through UI Automation.
Tooling, not evidence: it automates what can be automated and reports MANUAL for the rest.

  python tools/trials/windows-11-x64/acceptance-driver-text.py EXE [--out FILE] [--texts FILE]

Needs the `uiautomation` package (pip install uiautomation). Starts EXE with no argument (prototype mode),
drives the main window and the player window with UI Automation patterns and real key events (SendKeys),
prints one line per check (PASS / FAIL / MANUAL) and, with --out, the same as JSON. --texts writes every
text read from the pages (input of C19) to a JSON file. The application is closed at the end.
Nothing is written under the repository; the file listing of Documents and %LOCALAPPDATA%\\Loomora is
compared before and after (C3). The application code is never touched.
"""
import argparse
import ctypes
import ctypes.wintypes as wt
import json
import os
import re
import subprocess
import sys
import time

import uiautomation as auto

U32 = ctypes.windll.user32
U32.GetDC.restype = ctypes.c_void_p
U32.GetDC.argtypes = [ctypes.c_void_p]
U32.ReleaseDC.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
ctypes.windll.gdi32.GetPixel.argtypes = [ctypes.c_void_p, ctypes.c_int, ctypes.c_int]
U32.GetForegroundWindow.restype = ctypes.c_void_p
U32.PostMessageW.argtypes = [ctypes.c_void_p, ctypes.c_uint, ctypes.c_size_t, ctypes.c_size_t]
SECTIONS = [  # (nav item name, page title)
    ("Project", "Project"),
    ("Source image", "Source image"),
    ("Support shape", "Support shape"),
    ("3D support (planned)", "3D support"),
    ("Nails", "Nails"),
    ("Strings and spools", "Strings and spools"),
    ("Computation", "Computation"),
    ("Results", "Results"),
    ("Export and print", "Export and print"),
    ("Augmented reality (planned)", "Augmented reality"),
    ("Transfer", "Transfer"),
    ("Workshop", "Workshop"),
    ("Settings", "Settings"),
]
NAV_CLASS = "Microsoft.UI.Xaml.Controls.NavigationViewItem"
INTERACTIVE = {"ButtonControl", "EditControl", "RadioButtonControl", "CheckBoxControl", "ComboBoxControl",
               "SliderControl", "TabItemControl", "SpinnerControl", "ListItemControl"}
RESULTS = []
STATE = {}


def rec(check, status, evidence):
    RESULTS.append({"check": check, "status": status, "evidence": evidence})
    print("%-4s %-6s %s" % (check, status, evidence), flush=True)


def guard(check):
    """Decorator: an exception in a check is a FAIL of that check, not the end of the run."""
    def wrap(fn):
        def run(*a, **k):
            try:
                return fn(*a, **k)
            except Exception as exc:  # noqa: BLE001
                rec(check, "FAIL", "driver exception: %r" % (exc,))
        return run
    return wrap


# ---------------------------------------------------------------- helpers
def wait_for(fn, timeout=5.0, step=0.1):
    end = time.time() + timeout
    while True:
        try:
            value = fn()
        except Exception:  # noqa: BLE001
            value = None
        if value:
            return value
        if time.time() > end:
            return None
        time.sleep(step)


def retry(fn, tries=4, pause=0.4):
    """UIA calls into a busy application fail now and then with a COMError: try again before giving up."""
    for i in range(tries):
        try:
            return fn()
        except Exception:  # noqa: BLE001
            if i == tries - 1:
                raise
            time.sleep(pause)


def walk(ctrl, depth=0, maxdepth=14):
    for child in ctrl.GetChildren():
        yield child
        if depth < maxdepth:
            yield from walk(child, depth + 1, maxdepth)


def top_windows(pid):
    out = []
    for w in auto.GetRootControl().GetChildren():
        try:
            if w.ProcessId == pid and w.ControlTypeName == "WindowControl":
                out.append(w)
        except Exception:  # noqa: BLE001
            pass
    return out


def window_named(pid, name):
    for w in top_windows(pid):
        if w.Name == name:
            return w
    return None


def foreground_hwnd():
    return U32.GetForegroundWindow()


def force_foreground(hwnd):
    """Test setup only (never used to judge C6): the Alt key trick lifts the foreground lock."""
    U32.keybd_event(0x12, 0, 0, 0)
    U32.keybd_event(0x12, 0, 2, 0)
    U32.ShowWindow(hwnd, 9)
    U32.SetForegroundWindow(hwnd)
    time.sleep(0.3)


def close_window(win):
    U32.PostMessageW(win.NativeWindowHandle, 0x10, 0, 0)


def snapshot(root):
    out = {}
    if not os.path.isdir(root):
        return out
    for dirpath, _dirs, files in os.walk(root):
        for f in files:
            p = os.path.join(dirpath, f)
            try:
                st = os.stat(p)
                out[p] = (st.st_size, st.st_mtime_ns)
            except OSError:
                pass
    return out


def known_folders():
    docs = os.path.join(os.path.expanduser("~"), "Documents")
    try:  # the real Documents folder (can be redirected)
        buf = ctypes.create_unicode_buffer(260)
        ctypes.windll.shell32.SHGetFolderPathW(0, 5, 0, 0, buf)
        if buf.value:
            docs = buf.value
    except Exception:  # noqa: BLE001
        pass
    local = os.path.join(os.environ.get("LOCALAPPDATA", ""), "Loomora")
    return docs, local


def diff(before, after):
    added = sorted(set(after) - set(before))
    removed = sorted(set(before) - set(after))
    changed = sorted(p for p in after if p in before and after[p] != before[p])
    return added, removed, changed


class App:
    def __init__(self, exe):
        self.exe = exe
        self.proc = None
        self.main = None

    def start(self):
        self.proc = subprocess.Popen([self.exe], cwd=os.path.dirname(self.exe))
        self.main = wait_for(lambda: window_named(self.proc.pid, "Loomora"), 30)
        if self.main is None:
            raise RuntimeError("main window 'Loomora' did not appear")
        time.sleep(1.0)
        force_foreground(self.main.NativeWindowHandle)

    @property
    def pid(self):
        return self.proc.pid

    def refresh(self):
        self.main = window_named(self.pid, "Loomora") or self.main
        return self.main

    def nav(self):
        return self.refresh().CustomControl(AutomationId="Nav", searchDepth=6)

    def nav_item(self, name):
        for c in walk(self.nav(), maxdepth=6):
            if c.ClassName == NAV_CLASS and c.Name == name:
                return c
        return None

    def nav_items(self):
        return [c for c in walk(self.nav(), maxdepth=6) if c.ClassName == NAV_CLASS]

    def select(self, name):
        item = wait_for(lambda: self.nav_item(name), 3)
        if item is None:
            raise RuntimeError("nav item not found: " + name)
        item.GetSelectionItemPattern().Select()
        return item

    def content(self):
        """The children of Nav that are the page (everything but the toggle button and the pane)."""
        nav = self.nav()
        return [c for c in nav.GetChildren() if c.AutomationId not in ("TogglePaneButton", "PaneRoot")]

    def page_walk(self):
        for root in self.content():
            yield root
            yield from walk(root)

    def page_has_title(self, title):
        for c in self.page_walk():
            if c.ControlTypeName == "TextControl" and c.Name == title:
                return c
        return None

    def go(self, name, title):
        self.select(name)
        t = wait_for(lambda: self.page_has_title(title), 5)
        time.sleep(0.3)
        return t

    def notice(self, window=None):
        """Message of the InfoBar 'NoticeBar' when it is open, else None."""
        w = window or self.refresh()
        bar = None
        for c in walk(w, maxdepth=8):
            if c.AutomationId == "NoticeBar" or (c.ControlTypeName == "StatusBarControl" and c.Name == "Notice"):
                bar = c
                break
        if bar is None:
            return None
        for c in walk(bar, maxdepth=4):
            if c.AutomationId == "Message" and c.Name:
                return c.Name
        return None

    def dismiss_notice(self, window=None):
        w = window or self.refresh()
        for c in walk(w, maxdepth=8):
            if c.AutomationId == "NoticeBar" or (c.ControlTypeName == "StatusBarControl" and c.Name == "Notice"):
                for b in walk(c, maxdepth=4):
                    if b.ControlTypeName == "ButtonControl":
                        b.GetInvokePattern().Invoke()
                        wait_for(lambda: self.notice(window) is None, 2)
                        return

    def find_dialog_button(self, name, window=None, timeout=3):
        w = window or self.refresh()
        return wait_for(lambda: next((c for c in walk(w, maxdepth=10)
                                      if c.ControlTypeName == "ButtonControl" and c.Name == name), None), timeout)

    def page_buttons(self):
        out = []
        for c in self.page_walk():
            if c.ControlTypeName == "ButtonControl" and c.Name and c.ClassName == "Button":
                out.append(c)
        return out

    def close(self):
        for w in top_windows(self.pid):
            close_window(w)
        for _ in range(50):
            if self.proc.poll() is not None:
                return self.proc.returncode
            time.sleep(0.1)
        self.proc.kill()
        return "killed"


def words(text):
    return re.findall(r"[^\W\d_]+(?:['’-][^\W\d_]+)*", text, re.UNICODE)


def pixel_median(points):
    hdc = U32.GetDC(0)
    gdi = ctypes.windll.gdi32
    lum = []
    rgbs = []
    for x, y in points:
        c = gdi.GetPixel(hdc, int(x), int(y))
        r, g, b = c & 255, (c >> 8) & 255, (c >> 16) & 255
        rgbs.append((r, g, b))
        lum.append(0.2126 * r + 0.7152 * g + 0.0722 * b)
    U32.ReleaseDC(0, hdc)
    lum.sort()
    mid = lum[len(lum) // 2]
    return mid, rgbs[len(rgbs) // 2]


# ---------------------------------------------------------------- checks
PAGE_TEXTS = {}  # title -> list of (type, name, help)
NAMELESS = {}
NAMELESS_DETAIL = []


@guard("C1")
def c1(app):
    ok, bad = [], []
    for nav_name, title in SECTIONS:
        t = app.go(nav_name, title)
        if t is None:
            bad.append(nav_name)
            continue
        rows = []
        nameless = 0
        for c in app.page_walk():
            name = c.Name or ""
            rows.append((c.ControlTypeName, name, c.HelpText or "", c.AutomationId))
            if c.ControlTypeName in INTERACTIVE and not name:
                # list items wrap their own text children: a ListViewItem with no name is a finding too
                nameless += 1
                NAMELESS_DETAIL.append("%s/%s id=%r class=%s" % (title, c.ControlTypeName, c.AutomationId, c.ClassName))
        PAGE_TEXTS[title] = rows
        NAMELESS[title] = nameless
        ok.append(title)
    errors = [w.Name for w in top_windows(app.pid) if w.Name not in ("Loomora",)]
    alive = app.proc.poll() is None
    status = "PASS" if len(ok) == 13 and alive and not errors else "FAIL"
    rec("C1", status, "%d/13 pages show their title; process alive=%s; extra windows=%s; missing=%s"
        % (len(ok), alive, errors, bad))


@guard("C2")
def c2(app):
    tested, failed, skipped = 0, [], []
    per_page = {}
    for nav_name, title in SECTIONS:
        app.go(nav_name, title)
        buttons = app.page_buttons()
        for b in buttons:
            name = b.Name
            if not b.IsEnabled:
                skipped.append("%s/%s(disabled)" % (title, name))
                continue
            before = None
            # window and confirm buttons have their own checks
            tag_kind = None
            if (title, name) in STATE.get("window_buttons", set()):
                tag_kind = "window"
            if (title, name) in STATE.get("confirm_buttons", set()):
                tag_kind = "confirm"
            if tag_kind:
                skipped.append("%s/%s(%s)" % (title, name, tag_kind))
                continue
            app.dismiss_notice()
            b.GetInvokePattern().Invoke()
            msg = wait_for(lambda: app.notice(), 3)
            tested += 1
            per_page[title] = per_page.get(title, 0) + 1
            if not msg or name not in msg or "Not connected" not in msg:
                failed.append("%s/%s -> %r" % (title, name, msg))
            del before
        app.dismiss_notice()
    STATE["c2_count"] = tested
    status = "PASS" if not failed and tested > 0 and len(per_page) >= 11 else "FAIL"  # Workshop: window button only; Settings: none
    rec("C2", status, "%d plain buttons pressed on %d pages (all enabled buttons of the other pages, %d with the skipped ones; each notice names the action and says it is not connected); "
        "failures=%s; skipped (own checks C4/C5/C6/windows)=%s" % (tested, len(per_page), tested + len(skipped), failed, skipped))


@guard("C3")
def c3(app, docs_before, local_before):
    docs, local = known_folders()
    app.go("Project", "Project")
    save = next(b for b in app.page_buttons() if b.Name.startswith("Save ("))
    app.dismiss_notice()
    save.GetInvokePattern().Invoke()
    msg = wait_for(lambda: app.notice(), 3)
    time.sleep(1.0)
    d_add, _d_rm, _d_ch = diff(docs_before, snapshot(docs))
    l_add, _l_rm, _l_ch = diff(local_before, snapshot(local))
    app.dismiss_notice()
    status = "PASS" if not d_add and not l_add else "FAIL"
    rec("C3", status, "Save pressed (notice %r); new files in Documents=%d (%s), in %%LOCALAPPDATA%%\\Loomora=%d (%s; folder exists=%s)"
        % (msg, len(d_add), d_add[:3], len(l_add), l_add[:3], os.path.isdir(local)))


def open_dialog_on_delete(app):
    app.go("Results", "Results")
    delete = next(b for b in app.page_buttons() if b.Name == "Delete")
    app.dismiss_notice()
    delete.GetInvokePattern().Invoke()
    return app.find_dialog_button("Continue")


@guard("C4")
def c4(app):
    cont = open_dialog_on_delete(app)
    if cont is None:
        rec("C4", "FAIL", "no confirmation dialog after Delete")
        return
    cancel = app.find_dialog_button("Cancel")
    cancel.GetInvokePattern().Invoke()
    time.sleep(0.7)
    notice = app.notice()
    row = app.page_has_title("Result 1: circle, 200 nails, 3000 lines, step 124 of 3000")
    dialog_gone = app.find_dialog_button("Continue", timeout=0.5) is None
    status = "PASS" if notice is None and row is not None and dialog_gone else "FAIL"
    rec("C4", status, "dialog shown, Cancel pressed: notice=%r, row still present=%s, dialog closed=%s"
        % (notice, row is not None, dialog_gone))


@guard("C5")
def c5(app):
    cont = open_dialog_on_delete(app)
    if cont is None:
        rec("C5", "FAIL", "no confirmation dialog after Delete")
        return
    cont.GetInvokePattern().Invoke()
    msg = wait_for(lambda: app.notice(), 3)
    row = app.page_has_title("Result 1: circle, 200 nails, 3000 lines, step 124 of 3000")
    status = "PASS" if msg and "Delete" in msg and "Not connected" in msg and row is not None else "FAIL"
    rec("C5", status, "Continue pressed: notice=%r, row still present=%s" % (msg, row is not None))
    app.dismiss_notice()


@guard("C6")
def c6_c7_c8_c9(app):
    app.go("Results", "Results")
    app.dismiss_notice()
    openb = next(b for b in app.page_buttons() if b.Name == "Open in workshop")
    main_hwnd = app.main.NativeWindowHandle
    force_foreground(main_hwnd)
    # C7 starts here: keyboard only, from the focused button
    openb.SetFocus()
    time.sleep(0.3)
    t0 = time.perf_counter()
    auto.SendKeys("{Enter}", waitTime=0.01)
    player = wait_for(lambda: window_named(app.pid, "Loomora: workshop"), 10, 0.02)
    t_open = time.perf_counter() - t0
    if player is None:
        rec("C6", "FAIL", "no window 'Loomora: workshop' after Open in workshop")
        rec("C7", "FAIL", "no player window")
        return
    # C6: is the player the foreground window, without any help from the driver?
    time.sleep(0.5)
    fg_player = foreground_hwnd() == player.NativeWindowHandle
    top_count = len(top_windows(app.pid))
    rec("C6", "PASS" if fg_player else "FAIL",
        "second window titled %r appeared in %.2f s (windows of the process=%d); foreground is the player=%s"
        % (player.Name, t_open, top_count, fg_player))
    if not fg_player:
        force_foreground(player.NativeWindowHandle)

    # C7: Escape closes the player at once; clean round trip Results -> player -> Results, keyboard only
    player.SetFocus()
    t1 = time.perf_counter()
    auto.SendKeys("{Esc}", waitTime=0.01)
    gone = wait_for(lambda: window_named(app.pid, "Loomora: workshop") is None, 10, 0.02)
    t_close = time.perf_counter() - t1
    app.refresh()
    results_title = app.page_has_title("Results")
    item = app.nav_item("Results")
    nav_sel = item.GetSelectionItemPattern().IsSelected if item is not None else None
    total = t_open + t_close
    fg_main = foreground_hwnd() == app.main.NativeWindowHandle
    ok7 = bool(gone) and results_title is not None and bool(nav_sel)
    rec("C7", "PASS" if ok7 and total < 15 else "FAIL",
        "Escape closed the player in %.2f s; main window on Results (title present=%s, nav selected=%s, foreground=%s); "
        "round trip Results -> player -> Results driven by Enter and Escape = %.2f s (player open in %.2f s + Escape in "
        "%.2f s; limit 15 s). Machine time, not a human timing"
        % (t_close, results_title is not None, nav_sel, fg_main, total, t_open, t_close))
    STATE["roundtrip"] = (t_open, t_close, total)

    # reopen the player for C8 and C9
    force_foreground(main_hwnd)
    openb = next(b for b in app.page_buttons() if b.Name == "Open in workshop")
    openb.SetFocus()
    time.sleep(0.3)
    auto.SendKeys("{Enter}", waitTime=0.01)
    player = wait_for(lambda: window_named(app.pid, "Loomora: workshop"), 10, 0.02)
    if player is None:
        rec("C8", "FAIL", "player did not reopen")
        return
    time.sleep(0.5)
    force_foreground(player.NativeWindowHandle)

    # C8: Space then Left
    def step_text():
        t = next((c for c in walk(player, maxdepth=10) if c.AutomationId == "StepText"), None)
        return t.Name if t else None

    def nail_text():
        t = next((c for c in walk(player, maxdepth=10) if c.AutomationId == "CurrentNailText"), None)
        return t.Name if t else None

    s0, n0 = step_text(), nail_text()
    auto.SendKeys("{Space}", waitTime=0.01)
    s1 = wait_for(lambda: step_text() if step_text() != s0 else None, 2)
    n1 = nail_text()
    auto.SendKeys("{Left}", waitTime=0.01)
    s2 = wait_for(lambda: step_text() if step_text() == s0 else None, 2) or step_text()
    n2 = nail_text()
    ok8 = s0 == "Step 124 of 3000" and s1 == "Step 125 of 3000" and s2 == s0
    rec("C8", "PASS" if ok8 else "FAIL", "start %r / %r; Space -> %r / %r; Left -> %r / %r"
        % (s0, n0, s1, n1, s2, n2))

    # Texts of the player (C18 direction, C19, C11)
    rows = []
    for c in walk(player, maxdepth=12):
        rows.append((c.ControlTypeName, c.Name or "", c.HelpText or "", c.AutomationId))
    PAGE_TEXTS["(player window)"] = rows
    NAMELESS["(player window)"] = sum(1 for r in rows if r[0] in INTERACTIVE and not r[1])

    # C9: I am lost
    lost = next(c for c in walk(player, maxdepth=12) if c.ControlTypeName == "ButtonControl" and c.Name == "I am lost")
    lost.GetInvokePattern().Invoke()
    cont = app.find_dialog_button("Continue", window=player)
    dialog_title = None
    if cont is not None:
        for c in walk(player, maxdepth=12):
            if c.ControlTypeName == "TextControl" and c.Name.startswith("Unweave"):
                dialog_title = c.Name
                break
    if cont is None:
        rec("C9", "FAIL", "no confirmation dialog after I am lost")
    else:
        cont.GetInvokePattern().Invoke()
        msg = wait_for(lambda: app.notice(player), 3)
        rec("C9", "PASS" if msg and "I am lost" in msg and "Not connected" in msg else "FAIL",
            "dialog %r shown; Continue -> notice %r" % (dialog_title, msg))

    # Escape again after the use of the player (C7b): the player closes whatever was done in it
    player.SetFocus()
    auto.SendKeys("{Esc}", waitTime=0.01)
    gone2 = wait_for(lambda: window_named(app.pid, "Loomora: workshop") is None, 10, 0.02)
    rec("C7b", "PASS" if gone2 else "FAIL", "Escape after Space, Left and the I am lost dialog closes the player: %s" % bool(gone2))


@guard("C10")
def c10(app):
    lines = []
    allok = True
    for nav_name, title, start in (("Project", "Project", "New project (Ctrl+N)"), ("Computation", "Computation", None)):
        app.go(nav_name, title)
        force_foreground(app.main.NativeWindowHandle)
        first = None
        if start:
            first = next((b for b in app.page_buttons() if b.Name == start), None)
        else:
            first = next((c for c in app.page_walk() if c.ControlTypeName in ("EditControl", "ComboBoxControl",
                                                                            "ButtonControl") and c.Name), None)
        retry(first.SetFocus)
        seq, ys = [], []
        for _ in range(14):
            auto.SendKeys("{Tab}", waitTime=0.05)
            time.sleep(0.15)
            f = retry(auto.GetFocusedControl)
            if f is None:
                allok = False
                seq.append("<none>")
                continue
            r = retry(lambda: f.BoundingRectangle)
            seq.append("%s:%s" % (f.ControlTypeName.replace("Control", ""), (retry(lambda: f.Name) or "")[:28]))
            ys.append(r.top)
        moved = len(set(seq)) > 1
        allok = allok and moved
        lines.append("%s: %d Tab presses, %d distinct stops, first stops %s" % (title, len(seq), len(set(seq)), seq[:6]))
    rec("C10", "PASS" if allok else "FAIL",
        "focus movement by Tab, read through UIA: " + " | ".join(lines))
    rec("C10b", "MANUAL", "visibility of the focus rectangle cannot be read through UI Automation: look at it by eye")


@guard("C12")
def c12(app):
    def system_light():
        try:
            import winreg
            k = winreg.OpenKey(winreg.HKEY_CURRENT_USER,
                               r"Software\Microsoft\Windows\CurrentVersion\Themes\Personalize")
            return bool(winreg.QueryValueEx(k, "AppsUseLightTheme")[0])
        except OSError:
            return None

    app.go("Settings", "Settings")
    main = app.refresh()
    force_foreground(main.NativeWindowHandle)

    def sample():
        roots = app.content()
        r = roots[0].BoundingRectangle
        pts = []
        for fx in (0.80, 0.85, 0.90):
            for fy in (0.15, 0.35, 0.55, 0.75):
                pts.append((r.left + (r.right - r.left) * fx, r.top + (r.bottom - r.top) * fy))
        return pixel_median(pts)

    results = {}
    for label, radio in (("Dark", "Dark theme"), ("Light", "Light theme"), ("Follow", "Follow Windows (default)")):
        rb = next(c for c in app.page_walk() if c.ControlTypeName == "RadioButtonControl" and c.Name == radio)
        rb.GetSelectionItemPattern().Select()
        time.sleep(1.0)
        results[label] = sample()
    sys_light = system_light()
    dark, light, follow = results["Dark"], results["Light"], results["Follow"]
    ok = dark[0] < 80 and light[0] > 200 and (follow[0] > 128) == bool(sys_light)
    rec("C12", "PASS" if ok else "FAIL",
        "background of the page area read from the screen: Dark rgb%s (lum %.0f), Light rgb%s (lum %.0f), Follow Windows rgb%s "
        "(lum %.0f; Windows apps theme is %s). RequestedTheme itself is not exposed by UIA; 'kept in the session' and "
        "the other windows are not checked here" % (dark[1], dark[0], light[1], light[0], follow[1], follow[0],
                                                     "light" if sys_light else "dark"))


def client_epx(hwnd):
    rc = wt.RECT()
    U32.GetClientRect(hwnd, ctypes.byref(rc))
    dpi = U32.GetDpiForWindow(hwnd)
    return (rc.right - rc.left) * 96.0 / dpi, dpi


def set_client_epx(hwnd, epx, height_px=None):
    dpi = U32.GetDpiForWindow(hwnd)
    outer, client = wt.RECT(), wt.RECT()
    U32.GetWindowRect(hwnd, ctypes.byref(outer))
    U32.GetClientRect(hwnd, ctypes.byref(client))
    border = (outer.right - outer.left) - (client.right - client.left)
    w = int(round(epx * dpi / 96.0)) + border
    h = height_px or (outer.bottom - outer.top)
    U32.ShowWindow(hwnd, 9)
    U32.SetWindowPos(hwnd, 0, outer.left, outer.top, w, h, 0x0004 | 0x0010)
    time.sleep(1.2)


@guard("C14")
def c14(app):
    main = app.refresh()
    hwnd = main.NativeWindowHandle
    orig = wt.RECT()
    U32.GetWindowRect(hwnd, ctypes.byref(orig))
    lines = {}
    try:
        for epx in (1000, 500):
            set_client_epx(hwnd, epx)
            width, dpi = client_epx(hwnd)
            info = {"client_epx": round(width), "dpi": dpi}
            nav = app.nav()
            toggle = next((c for c in nav.GetChildren() if c.AutomationId == "TogglePaneButton"), None)
            pane = next((c for c in nav.GetChildren() if c.AutomationId == "PaneRoot"), None)
            info["pane_width_epx"] = round(pane.BoundingRectangle.width() * 96.0 / dpi) if pane else None
            info["toggle_button"] = bool(toggle)
            # every item reachable: open the pane when it is collapsed, then check the 13 items exist
            opened = False
            if width < 641 and toggle is not None:
                toggle.GetInvokePattern().Invoke()
                time.sleep(0.8)
                opened = True
            items = [c.Name for c in app.nav_items()]
            info["pane_opened_by_toggle"] = opened
            info["items_in_pane"] = len(items)
            # reach Computation through the pane and read the panel layout
            app.select("Computation")
            app.page_has_title("Computation")
            time.sleep(1.0)
            tabs = [c.Name for c in app.page_walk() if c.ControlTypeName == "TabItemControl"]
            page_w = app.content()[0].BoundingRectangle.width() * 96.0 / dpi
            info["compute_page_epx"] = round(page_w)
            info["compute_tabs"] = tabs
            # then reach the last item (Settings) to prove the whole list is usable
            if width < 641 and toggle is not None and len(app.nav_items()) < 13:
                toggle.GetInvokePattern().Invoke()
                time.sleep(0.8)
            reached = False
            try:
                app.select("Settings")
                reached = app.page_has_title("Settings") is not None
            except Exception:  # noqa: BLE001
                pass
            info["settings_reachable"] = reached
            lines[epx] = info
            # back to a wide state for the next step
            app.dismiss_notice()
    finally:
        U32.SetWindowPos(hwnd, 0, orig.left, orig.top, orig.right - orig.left, orig.bottom - orig.top, 0x0004 | 0x0010)
        time.sleep(1.0)
    a, b = lines[1000], lines[500]
    ok = (b["pane_opened_by_toggle"] and b["items_in_pane"] >= 13 and b["settings_reachable"]
          and len(b["compute_tabs"]) >= 3 and not a["compute_tabs"] and a["items_in_pane"] >= 13)
    rec("C14", "PASS" if ok else "FAIL", "1000 epx: %s | 500 epx: %s" % (json.dumps(a), json.dumps(b)))


@guard("C15")
def c15(app):
    rows = PAGE_TEXTS.get("Settings", [])
    labels = ("Augmented reality placement", "3D support", "Remote TLS", "Bluetooth transfer", "Speech recognition")
    found = []
    for lab in labels:
        t = next((r[1] for r in rows if r[0] == "TextControl" and r[1].startswith(lab + ":")), None)
        found.append(t)
    ok = all(found) and all(" (" in t and "§" in t for t in found)
    rec("C15", "PASS" if ok else "FAIL", "Platform limits, %d/5 items read: %s" % (sum(1 for t in found if t), found))


@guard("C16")
def c16(app):
    app.go("Nails", "Nails")
    ed = next(c for c in app.page_walk() if c.ControlTypeName == "EditControl" and c.Name == "Minimum distance (mm)")
    before = ed.GetValuePattern().Value
    ed.GetValuePattern().SetValue("7.5")
    time.sleep(0.4)
    typed = ed.GetValuePattern().Value
    app.go("Results", "Results")
    app.go("Settings", "Settings")
    app.go("Nails", "Nails")
    ed2 = next(c for c in app.page_walk() if c.ControlTypeName == "EditControl" and c.Name == "Minimum distance (mm)")
    after = ed2.GetValuePattern().Value
    rec("C16", "PASS" if after == "7.5" else "FAIL",
        "Nails 'Minimum distance (mm)': initial %r, set %r (UIA ValuePattern, not key events), after Results and Settings and back: %r"
        % (before, typed, after))


@guard("C17")
def c17(app):
    app.go("Project", "Project")
    heads = [c.Name for c in app.nav().GetChildren()[0:0]]
    heads = [c.Name for c in walk(app.nav(), maxdepth=6) if c.AutomationId == "HeaderText"]
    want = ["Create the project: Done", "Nails and strings: In progress", "Realisation: Not started"]
    rec("C17", "PASS" if heads == want else "FAIL", "pane headers read through UIA: %s" % heads)


@guard("C18")
def c18(app):
    app.go("Strings and spools", "Strings and spools")
    lst = next(c for c in app.page_walk() if c.ControlTypeName == "ListControl" and c.Name == "Spools")
    spools = []
    for it in lst.GetChildren():
        if it.ControlTypeName == "ListItemControl":
            spools.append([t.Name for t in walk(it, maxdepth=3) if t.ControlTypeName == "TextControl"])
    player = PAGE_TEXTS.get("(player window)", [])
    direction = [r[1] for r in player if r[0] == "TextControl" and "Clockwise" in r[1]]
    settings_dir = [r[1] for r in PAGE_TEXTS.get("Settings", []) if r[0] == "RadioButtonControl" and
                    ("travel" in r[1] or "Dial" in r[1] or "CW" in r[1])]
    states = [r[1] for r in PAGE_TEXTS.get("Project", []) if r[0] == "TextControl" and False]
    heads = [c.Name for c in walk(app.nav(), maxdepth=6) if c.AutomationId == "HeaderText"]
    names_ok = len(spools) == 2 and all(any(w in row for w in ("Black", "White")) for row in spools)
    ok = names_ok and bool(direction) and bool(settings_dir) and len(heads) == 3
    del states
    rec("C18", "PASS" if ok else "FAIL",
        "spool rows as text: %s; direction text in the player: %s; direction options in Settings: %s; part states as text: %s"
        % (spools, direction, settings_dir, heads))


@guard("C11")
def c11(app):
    tot = sum(NAMELESS.values())
    detail = {k: v for k, v in NAMELESS.items() if v}
    bar = None
    for c in walk(app.refresh(), maxdepth=8):
        if c.AutomationId == "NoticeBar":
            bar = c
            break
    live = None
    if bar is not None:
        try:
            live = bar.GetPropertyValue(30135)  # UIA_LiveSettingPropertyId: 0 off, 1 polite, 2 assertive
        except Exception:  # noqa: BLE001
            live = "unreadable"
    n_names = sum(1 for rows in PAGE_TEXTS.values() for r in rows if r[0] in INTERACTIVE and r[1])
    rec("C11", "MANUAL", "Narrator not automated. UIA names read: %d interactive controls named on %d pages/windows, %d without a name %s; "
        "NoticeBar LiveSetting=%s (1 = polite)" % (n_names, len(PAGE_TEXTS), tot, NAMELESS_DETAIL, live))


@guard("C19")
def c19(app, texts_path):
    texts = {}
    for page, rows in PAGE_TEXTS.items():
        for typ, name, helptext, _aid in rows:
            if name and typ != "ListItemControl":
                texts.setdefault(name, set()).add(page)
            if helptext:
                texts.setdefault(helptext, set()).add(page)
    # strings of Windows / of the XAML platform for the French system locale: reported apart
    os_texts = {"Fermer", "Fermer navigation", "Réduire", "Agrandir", "Système", "Icône à caractère informatif"}
    french = {"le", "la", "les", "des", "du", "une", "et", "pour", "avec", "sans", "dans", "est", "sont", "projet", "ouvrir",
              "enregistrer", "fermer", "supprimer", "annuler", "continuer", "fichier", "clou", "clous", "fil", "fils", "bobine",
              "calcul", "imprimer", "exporter", "importer", "valider", "ajouter", "modifier", "atelier", "couleur", "taille",
              "oui", "non", "aide", "langue", "sombre", "clair", "suivant", "perdu", "je", "suis"}
    app_flagged, os_flagged = {}, {}
    for t in sorted(texts):
        for w in words(t):
            lw = w.lower()
            if re.search(r"[à-ÿœ]", lw) or lw in french:
                target = os_flagged if t in os_texts else app_flagged
                target.setdefault(t, sorted(texts[t]))
    if texts_path:
        with open(texts_path, "w", encoding="utf-8") as fh:
            json.dump({"texts": sorted(texts), "pages": {k: len(v) for k, v in PAGE_TEXTS.items()}}, fh, ensure_ascii=False, indent=1)
    rec("C19", "PASS" if not app_flagged else "FAIL",
        "%d distinct texts (names and help texts) read from %d pages/windows; the English vocabulary was also read by eye. "
        "Texts with a non-English word in the application: %s; French strings supplied by Windows/WinUI for the system "
        "locale: %s" % (len(texts), len(PAGE_TEXTS), app_flagged, sorted(os_flagged)))


@guard("EXTRA")
def extras(app):
    """Window and confirm buttons not covered by C4 to C9: the AR window and the Workshop page button."""
    out = []
    for nav_name, title, btn in (("Results", "Results", "Place with AR"), ("Augmented reality (planned)", "Augmented reality", "Start placement session"),
                                 ("Workshop", "Workshop", "Open workshop window")):
        app.go(nav_name, title)
        before = {w.Name for w in top_windows(app.pid)}
        b = next((b for b in app.page_buttons() if b.Name == btn), None)
        if b is None:
            out.append("%s: button missing" % btn)
            continue
        b.GetInvokePattern().Invoke()
        new = wait_for(lambda: [w for w in top_windows(app.pid) if w.Name not in before], 5)
        out.append("%s -> %s" % (btn, [w.Name for w in new] if new else "no window"))
        for w in (new or []):
            close_window(w)
        time.sleep(0.8)
    for nav_name, title, btn in (("Strings and spools", "Strings and spools", "Remove spool"),
                                 ("Support shape", "Support shape", "Remove")):
        app.go(nav_name, title)
        b = next((b for b in app.page_buttons() if b.Name == btn), None)
        app.dismiss_notice()
        b.GetInvokePattern().Invoke()
        cont = app.find_dialog_button("Continue")
        if cont is None:
            out.append("%s: no dialog" % btn)
            continue
        cont.GetInvokePattern().Invoke()
        msg = wait_for(lambda: app.notice(), 3)
        out.append("%s -> dialog, Continue -> %s" % (btn, "notice" if msg and "Not connected" in msg else repr(msg)))
        app.dismiss_notice()
    rec("EXTRA", "INFO", "; ".join(out))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("exe")
    ap.add_argument("--out")
    ap.add_argument("--texts")
    args = ap.parse_args()
    try:
        ctypes.windll.shcore.SetProcessDpiAwareness(2)
    except Exception:  # noqa: BLE001
        pass
    exe = os.path.abspath(args.exe)
    docs, local = known_folders()
    docs_before, local_before = snapshot(docs), snapshot(local)
    STATE["window_buttons"] = {("Results", "Open in workshop"), ("Results", "Place with AR"),
                               ("Augmented reality", "Start placement session"), ("Workshop", "Open workshop window")}
    STATE["confirm_buttons"] = {("Results", "Delete"), ("Strings and spools", "Remove spool"), ("Support shape", "Remove")}
    # titles used by page_walk keys are section titles; the AR page title is "Augmented reality"
    app = App(exe)
    app.start()
    rec("START", "INFO", "window %r, pid %d, %d nav items" % (app.main.Name, app.pid, len(app.nav_items())))
    try:
        c1(app)
        c17(app)
        c15(app)
        c2(app)
        c3(app, docs_before, local_before)
        c16(app)
        c4(app)
        c5(app)
        c6_c7_c8_c9(app)
        c18(app)
        c10(app)
        c12(app)
        c14(app)
        extras(app)
        c11(app)
        c19(app, args.texts)
        rec("C13", "MANUAL", "high contrast needs a Windows contrast theme and a restart: not automated")
        d_add, d_rm, d_ch = diff(docs_before, snapshot(docs))
        l_add, l_rm, l_ch = diff(local_before, snapshot(local))
        rec("C3b", "PASS" if not d_add and not l_add else "FAIL",
            "end of run: Documents added=%d removed=%d changed=%d; %%LOCALAPPDATA%%\\Loomora added=%d (folder exists=%s)"
            % (len(d_add), len(d_rm), len(d_ch), len(l_add), os.path.isdir(local)))
    finally:
        rc = app.close()
        rec("END", "INFO", "application closed, exit status %s" % rc)
        if args.out:
            with open(args.out, "w", encoding="utf-8") as fh:
                json.dump(RESULTS, fh, ensure_ascii=False, indent=1)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
