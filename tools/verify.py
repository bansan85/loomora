#!/usr/bin/env python
"""Cheap, standard verification of a Loomora branch: named checks, one line each, logs on disk.

Usage:
  python tools/verify.py [quick|all|full|ui-full]      run a mode (default: quick)
  python tools/verify.py CHECK                         run one check alone (names: --list)
  python tools/verify.py --changed [--base REF]        run the checks that cover the changed paths (with --list: only
                                                       print the mapping)
  python tools/verify.py --list                        print every check and where it runs, run nothing
                         [--only NAME[,NAME]] [--variants] [--build-dir DIR] [--jobs N] [--wsl-distro NAME]

Every check has a name (`--list`), prints ONE line (PASS, FAIL or SKIP, with its time; a SKIP gives its reason, is
never counted as a pass and says what to do), and can be run alone: `python tools/verify.py ui-logic`. Every run ends
with `<mode>: N passed, N failed[, N skipped] in T s`.

quick (default)  a smoke set, a few seconds to about one minute, a global sanity check and not an exhaustive test:
                 build (core and the UI of the host, incremental), format-files, run-vectors-legacy (the Win32 UI on
                 Windows, the Xlib UI on Linux), ui-project (the project modes of the UIs built here), ui-logic and
                 field-matrix (tools/gen_field_matrix.py --check-values and --check-schemas). Nothing that drives the
                 desktop and nothing that runs a long Catch2 or vector suite is in quick.
all              quick plus the other checks: ctest (the whole backend), readonly, run-vectors-modern (the WinUI 3
                 published folder on Windows, gtkmm on Linux), cli-validate, corpus-validator, field-matrix-tests (the
                 Catch2 tests of the quickstart regex of spec 004), std, records, diff-verdicts, run-vectors-selftest,
                 ui-double, tools-tests (every tools/test_*.py, the test of the exploded view and every script
                 `--selftest` / `--self-test`), ui-selftest (the self-tests of the WinUI 3 UI, run by
                 `Loomora.WinUI.exe --self-test`), and the UI scenarios ui-test-usual-project-timing,
                 ui-test-a11y-names and ui-test-roundtrip-matrix (they need an interactive Windows desktop and the
                 build of `python tools/build.py windows modern`, which the mode makes once, first, when the
                 executable is missing).
full             all plus the graphical checks (Linux, under a private Xvfb display that is
                 never WSLg's :0): each UI shows a mixed Unicode text and a 1,000-character text,
                 ONE screenshot per UI and scenario, and the Xlib harness under ASan and UBSan.
                 On a Windows host it also relays `full` to WSL. Missing Xvfb: prints the apt line
                 and exits 2.
ui-full          ONLY the long UI scenarios of spec 004, on a Windows host with an interactive desktop (over an
                 hour): ui-test-large-project (--timeout 1800) and ui-test-lossy-double, which first builds the
                 test-double build (python tools/build.py windows modern --ui-test-double) and runs the scenario with
                 --double-exe build/windows-modern-testdouble/net10-x64/Loomora.WinUI.exe. When a UI step needs the
                 regular executable build/windows-modern/net10-x64/Loomora.WinUI.exe and it does not exist, the mode
                 first runs `python tools/build.py windows modern` (ONE build for all such steps, its own line
                 `build windows modern` with its time and exit code); if that build fails, each of those UI steps
                 prints FAIL with the build error, never SKIP. It builds and runs nothing else. Headless host: SKIP lines.

`all`, `full` and `ui-full` are run only when the owner asks for them; quick is the only default.

CHECK            one check by its name, whatever its mode: also the checks that no mode runs, namely
                 build-windows-modern (python tools/build.py windows modern, minutes; a mode puts it first when a UI
                 step needs the executable and it is missing) and ui-test-<scenario> for every
                 scenario of tests/ui/scenarios/ that no mode runs. Linux / WSL: the build is core + the Linux UIs the
                 top-level CMake offers, default variant only. Windows host: the clang + Ninja build of core and the
                 Win32 UI (as CMakePresets.json host-clang), or the MSVC build with --windows-compiler msvc.

--only NAME,...  limit the checks of the mode; a NAME is a check name, a kind (build, ctest, vectors, std,
                 ui-logic, records, diff, screenshots, sanitizer, variants, wsl, corpus, validator, format,
                 format-files, readonly, cli, ui-project, field-matrix, ui-double, ui-test), a UI (legacy, modern)
                 or a variant id (gtk-floor, gtk4, i686, xlib-corefont); the checks matching any NAME run. In quick,
                 --only also reaches the checks of `all` (`quick --only ctest` runs ctest).

--changed        reads `git diff --name-only` (committed and tracked changes, staged ones included, not untracked files)
                 of the working tree against the base, maps each path to the checks that cover it with the table
                 CHANGE_MAP of this file (plus the XAML pages of the WinUI 3 UI: the scenario that uses the most
                 control ids of the page, see page_scenario), prints which paths it mapped and to which checks and which
                 paths it did not map, then runs only those checks. A path with no check runs nothing and says so: it is
                 never a pass. Exit status 3 when no check ran because nothing is mapped.
--base REF       the base of --changed (default: the local branch the checked-out branch was cut from, master included,
                 or HEAD when there is none: see base_branch).
--variants       also build / run the non-default variants (Linux: GTK 3.10 floor, GTK 4, i686
                 Xlib, Xlib core-font run), in any mode. Only on request or when the files
                 of that variant change.
--build-dir DIR  default $HOME/loomora-build/verify-<hash of the repository path>: one per
                 worktree, reused between runs (incremental). Logs are in DIR/logs.
--jobs N         parallelism of the build and of the vectors (default: CPU count).

WHEN TO USE full: ONLY when a change touches the graphics: a new graphical component, a new
graphics platform or toolkit, new font / Unicode / emoji / non-ASCII rendering support, or a
change of how text is drawn. Never to "check that it still works": that is quick (the probe
line and the vectors are the functional proof), or `--changed`.

Screenshots are written under the build directory and are CANDIDATES, not committed: never copy
them into the repository; asking the owner first is required before any image goes into
docs/implementation (see CLAUDE.md).

UI runs are one at a time: never start a UI check while another UI run or verify.py is active on the machine.

Exit status: 0 all checks passed (skipped ones do not count), 1 a check failed, 2 a tool that
full needs is missing or a usage error, 3 --changed ran nothing. Python 3.8+, standard library only. Docker, the
VirtualBox VM and Windows runs through it are separate explicit commands, never started here.
"""
import argparse
import atexit
import collections
import ctypes
import ctypes.util
import fnmatch
import hashlib
import json
import os
import platform
import re
import select
import shutil
import signal
import struct
import subprocess
import sys
import threading
import time
import traceback
import zlib
from pathlib import Path

import build as build_tool
import common

ROOT = common.ROOT
IS_WINDOWS = sys.platform == "win32"
# Windows host build: clang with Ninja (the default, as the host-clang preset of CMakePresets.json) or MSVC
# through the Visual Studio generator (--windows-compiler msvc: the host-msvc preset, the Windows CI host job).
WINDOWS_COMPILERS = ("clang", "msvc")
MSVC_GENERATOR = "Visual Studio 18 2026"
UIS = ("legacy", "modern")
KINDS = ("build", "ctest", "vectors", "std", "ui-logic", "records", "diff", "screenshots", "sanitizer", "variants", "wsl", "cli", "corpus", "validator", "ui-project",
         "format", "format-files", "readonly", "field-matrix", "ui-double", "ui-test", "tools-tests", "ui-selftest")
UI_EXE = {"legacy": "loomora-xlib", "modern": "loomora-gtk3"}  # product names of the Linux UIs
# Texts of the graphical scenarios: mixed Unicode, and a long text that is cut at 1,000 characters.
SCENARIOS = (
    ("unicode", u"Hélène Ça 日本語 مرحبا "
                u"שלום \U0001F600 \U0001F468‍\U0001F469‍\U0001F467"),
    ("long", (u"Zoé 日本語 " * 143)[:1000]),
)
TAIL_LINES = 15
MODES = ("quick", "all", "full", "ui-full")
# The tiers of the checks (what runs where): the tiers each mode runs.
MODE_TIERS = {"quick": ("quick",), "all": ("quick", "all"), "full": ("quick", "all", "full"), "ui-full": ("long",)}
TIER_WHERE = {"quick": "quick, all, full", "all": "all, full", "full": "full", "long": "ui-full",
              "variant": "--variants", "manual": "by name or --changed"}
# Check(id, label, tier, names, desc, fn, uses_build): the id is the name of `verify.py <id>`, the label starts the line
# the check prints, `names` are the names --only accepts (the id included), `uses_build` tells that the check runs a
# binary of the default build.
Check = collections.namedtuple("Check", "id label tier names desc fn uses_build")


# ---- state and reporting -----------------------------------------------------------------------

class Ctx(object):
    def __init__(self, args):
        self.mode = args.target if args.target in MODES else "all"
        self.label = "changed" if args.changed else args.target
        self.ids = None       # a check name (verify.py CHECK) or the checks of --changed: the ids to run, in any mode
        self.only = set(args.only.split(",")) if args.only else None
        self.variants = args.variants
        self.windows_compiler = args.windows_compiler
        self.jobs = args.jobs
        self.distro = args.wsl_distro or os.environ.get("LOOMORA_WSL_DISTRO") or "Ubuntu-24.04"
        self.build_dir = Path(args.build_dir) if args.build_dir else (
            Path.home() / "loomora-build" / ("verify-" + hashlib.sha1(str(ROOT).encode("utf-8")).hexdigest()[:8]))
        self.passed = self.failed = self.skipped = 0
        self.build_ok = None  # None: not built in this run
        self.winui_build = None  # None: tools/build.py windows modern not run in this run, else (exit code, log)
        self.exes = {}        # ui -> executable of the default build
        self.shots = []       # screenshot candidates
        self.step_start = 0.0
        self.started = time.time()

    def log(self, name):
        path = self.build_dir / "logs" / (re.sub(r"[^A-Za-z0-9_.-]+", "-", name) + ".log")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(u"", encoding="utf-8")
        return path

    def ok(self, name, detail=""):
        self.passed += 1
        print("PASS %s%s (%.1fs)" % (name, " " + detail if detail else "", time.time() - self.step_start))

    def fail(self, name, detail, log=None):
        self.failed += 1
        print("FAIL %s: %s%s (%.1fs)" % (name, detail, " (log: %s)" % log if log else "", time.time() - self.step_start))
        if log and Path(log).is_file():
            lines = Path(log).read_text(encoding="utf-8", errors="replace").splitlines()
            for line in lines[-TAIL_LINES:]:
                print("    " + line)

    def skip(self, name, why):
        self.skipped += 1
        print("SKIP %s: %s (%.1fs)" % (name, why, time.time() - self.step_start))


def run_logged_echo(f, cmd, cwd, env, timeout, echo):
    """The output of `cmd` goes to `f` line by line, and the lines that start with one of the `echo` prefixes are
    also printed at once (indented), so that a long run is not silent. Returns the status; 124 on a timeout, which
    ends the whole process tree."""
    proc = subprocess.Popen([str(c) for c in cmd], cwd=str(cwd) if cwd else None, env=env,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)

    def pump():
        for raw in iter(proc.stdout.readline, b""):
            f.write(raw)
            f.flush()
            text = raw.decode("utf-8", errors="replace").rstrip("\r\n")
            if text.startswith(echo):
                print("    " + text, flush=True)

    reader = threading.Thread(target=pump)
    reader.daemon = True
    reader.start()
    try:
        rc = proc.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        if os.name == "nt":
            subprocess.call(["taskkill", "/F", "/T", "/PID", str(proc.pid)],
                            stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            proc.kill()
        proc.wait()
        rc = 124
    reader.join(30)
    if rc == 124:
        f.write(b"\ntimeout\n")
    return rc


def run_logged(log, cmd, cwd=None, env=None, timeout=1800, echo=None):
    """Run a command with its whole output appended to `log`; returns (status, seconds). `echo`, a tuple of line
    prefixes, makes the matching lines of the output appear on the screen while the command runs."""
    start = time.time()
    with open(str(log), "ab") as f:
        f.write(("$ %s\n" % " ".join(str(c) for c in cmd)).encode("utf-8"))
        f.flush()
        if echo:
            return run_logged_echo(f, cmd, cwd, env, timeout, tuple(echo)), time.time() - start
        try:
            rc = subprocess.call([str(c) for c in cmd], cwd=str(cwd) if cwd else None, env=env,
                                 stdout=f, stderr=subprocess.STDOUT, timeout=timeout)
        except subprocess.TimeoutExpired:
            f.write(b"\ntimeout\n")
            rc = 124
        except OSError as e:
            f.write(("\ncannot start: %s\n" % e).encode("utf-8"))
            rc = 127
    return rc, time.time() - start


def log_text(log):
    return Path(log).read_text(encoding="utf-8", errors="replace")


# ---- private X display -------------------------------------------------------------------------

# Seconds Xvfb may take to report its display number. xkbcomp compiles the keymap first: seconds on a
# fast host, but on a ubuntu-24.04-arm runner it can take longer than 20 s. A shorter limit makes the parent give up,
# close the pipe, and Xvfb die with "Cannot write display number to fd". A server that dies
# reports an end of file at once, so a long limit costs nothing when Xvfb fails.
XVFB_START_TIMEOUT = 180


class Xvfb(object):
    """A private Xvfb on a free display number (-displayfd): never WSLg's :0."""

    def __init__(self):
        self.proc = None

    def start(self, log):
        r, w = os.pipe()
        logf = open(str(log), "wb")
        self.proc = subprocess.Popen(
            ["Xvfb", "-displayfd", str(w), "-screen", "0", "1024x768x24", "-nolisten", "tcp", "-noreset"],
            pass_fds=(w,), stdout=logf, stderr=logf)
        os.close(w)
        atexit.register(self.stop)
        ready = select.select([r], [], [], XVFB_START_TIMEOUT)[0]
        number = os.read(r, 32).strip() if ready else b""
        os.close(r)
        if not number.isdigit():
            self.stop()
            raise RuntimeError("Xvfb did not report a display number (log: %s)" % log)
        os.environ["DISPLAY"] = ":" + number.decode("ascii")
        os.environ.pop("WAYLAND_DISPLAY", None)
        os.environ["GDK_BACKEND"] = "x11"
        os.environ["NO_AT_BRIDGE"] = "1"

    def stop(self):
        proc, self.proc = self.proc, None
        if proc is not None and proc.poll() is None:
            proc.terminate()
            try:
                proc.wait(5)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()


def grab_screen(path):
    """Screenshot of the whole X display, cropped to what is not black, as PNG (libX11 through
    ctypes, no extra package). Returns False while the screen is still blank."""
    x11 = ctypes.CDLL(ctypes.util.find_library("X11"))

    class XImage(ctypes.Structure):
        _fields_ = [("width", ctypes.c_int), ("height", ctypes.c_int), ("xoffset", ctypes.c_int),
                    ("format", ctypes.c_int), ("data", ctypes.c_void_p), ("byte_order", ctypes.c_int),
                    ("bitmap_unit", ctypes.c_int), ("bitmap_bit_order", ctypes.c_int),
                    ("bitmap_pad", ctypes.c_int), ("depth", ctypes.c_int),
                    ("bytes_per_line", ctypes.c_int), ("bits_per_pixel", ctypes.c_int)]

    x11.XOpenDisplay.restype = ctypes.c_void_p
    x11.XOpenDisplay.argtypes = [ctypes.c_char_p]
    x11.XDefaultRootWindow.restype = ctypes.c_ulong
    x11.XDefaultRootWindow.argtypes = [ctypes.c_void_p]
    x11.XDisplayWidth.argtypes = x11.XDisplayHeight.argtypes = [ctypes.c_void_p, ctypes.c_int]
    x11.XGetImage.restype = ctypes.POINTER(XImage)
    x11.XGetImage.argtypes = [ctypes.c_void_p, ctypes.c_ulong, ctypes.c_int, ctypes.c_int,
                              ctypes.c_uint, ctypes.c_uint, ctypes.c_ulong, ctypes.c_int]
    x11.XFree.argtypes = [ctypes.c_void_p]
    dpy = x11.XOpenDisplay(None)
    if not dpy:
        return False
    try:
        w, h = x11.XDisplayWidth(dpy, 0), x11.XDisplayHeight(dpy, 0)
        img = x11.XGetImage(dpy, x11.XDefaultRootWindow(dpy), 0, 0, w, h, 0xFFFFFFFF, 2)  # ZPixmap
        if not img or img.contents.bits_per_pixel != 32:
            return False
        bpl = img.contents.bytes_per_line
        raw = ctypes.string_at(img.contents.data, bpl * h)
        x11.XFree(img.contents.data)  # what XDestroyImage does, which is a macro
        x11.XFree(ctypes.cast(img, ctypes.c_void_p))
    finally:
        x11.XCloseDisplay.argtypes = [ctypes.c_void_p]
        x11.XCloseDisplay(dpy)
    rows = [raw[y * bpl:y * bpl + w * 4] for y in range(h)]
    used = [y for y, r in enumerate(rows) if r.strip(b"\0")]
    if not used:
        return False
    y0, y1 = used[0], used[-1] + 1
    x0 = min((len(r) - len(r.lstrip(b"\0"))) // 4 for r in rows[y0:y1] if r.strip(b"\0"))
    x1 = max((len(r.rstrip(b"\0")) + 3) // 4 for r in rows[y0:y1])
    pixels = bytearray()
    for r in rows[y0:y1]:
        b = r[x0 * 4:x1 * 4]
        row = bytearray(len(b) // 4 * 3)  # BGRX -> RGB
        row[0::3], row[1::3], row[2::3] = b[2::4], b[1::4], b[0::4]
        pixels += b"\0" + row
    write_png(path, x1 - x0, y1 - y0, bytes(pixels))
    return True


def write_png(path, w, h, filtered_rows):
    def chunk(tag, data):
        body = tag + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)
    with open(str(path), "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
                + chunk(b"IDAT", zlib.compress(filtered_rows, 6)) + chunk(b"IEND", b""))


# ---- steps -------------------------------------------------------------------------------------

def ui_options():
    """The LOOMORA_BUILD_<UI> options of the top-level CMakeLists.txt (found, not hard-coded):
    [(name, ui)]. Tests and the shared library are not UIs."""
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    names = re.findall(r"^\s*option\(\s*(LOOMORA_BUILD_[A-Z0-9_]+)", text, re.M | re.I)
    return [(n, "modern" if "MODERN" in n else "legacy") for n in names
            if not n.endswith(("_TESTS", "_SHARED"))]


def msvc_host(ctx):
    """True on a Windows host built with MSVC (--windows-compiler msvc)."""
    return IS_WINDOWS and ctx.windows_compiler == "msvc"


def configure_and_build(ctx, name, bdir, uis, extra=()):
    """cmake configure + build into bdir; returns (ok, log). A UI option that cannot be
    configured (development files missing) fails the check, naming the option."""
    log = ctx.log("build-" + name)
    if msvc_host(ctx):  # MSVC, x64 (the host-msvc preset of CMakePresets.json)
        base = ["cmake", "-S", ROOT, "-B", bdir, "-G", MSVC_GENERATOR, "-A", "x64"]
    else:
        base = ["cmake", "-S", ROOT, "-B", bdir, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release"]
        if IS_WINDOWS:  # the host-clang preset of CMakePresets.json
            base += ["-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++"]
    opts = [] if IS_WINDOWS else ui_options()  # the Win32 UI needs no option; Linux ones are off on Windows

    def flags(on):
        return ["-D%s=%s" % (n, "ON" if (u in on) else "OFF") for n, u in opts]

    rc, _ = run_logged(log, base + flags(uis) + list(extra))
    if rc != 0 and opts:  # a UI the host cannot build: say which, still check the rest
        rc2, _ = run_logged(log, base + flags(()) + list(extra))
        if rc2 == 0:
            ctx.fail("build " + name, "configure fails with %s" % ", ".join(n for n, u in opts if u in uis), log)
            rc = 0
    if rc != 0:
        ctx.fail("build " + name, "configure failed", log)
        return False, log
    config = ["--config", "Release"] if msvc_host(ctx) else []  # the multi-config generator of MSVC
    rc, _ = run_logged(log, ["cmake", "--build", bdir] + config + ["-j", ctx.jobs])
    if rc != 0:
        ctx.fail("build " + name, "build failed", log)
        return False, log
    return True, log


def find_exe(bdir, name):
    for path in [Path(bdir) / name] + sorted(Path(bdir).rglob(name)):
        if path.is_file() and "CMakeFiles" not in path.parts:
            return path
    return None


def wanted_uis(ctx):
    chosen = set(UIS) & (ctx.only or set())
    return chosen or set(UIS)


def step_build(ctx):
    needed = ["cmake"] if msvc_host(ctx) else ["cmake", "ninja"]
    if any(shutil.which(tool) is None for tool in needed):
        return ctx.fail("build", "cmake and ninja are needed (Debian/Ubuntu: sudo apt install cmake ninja-build)")
    bdir = ctx.build_dir / "default"
    good, log = configure_and_build(ctx, "default", bdir, wanted_uis(ctx))
    ctx.build_ok = good
    if not good:
        return
    if IS_WINDOWS:
        exe = find_exe(bdir, "loomora.exe")
        if exe:
            ctx.exes["legacy"] = exe
    else:
        for ui, name in UI_EXE.items():
            exe = find_exe(bdir, name)
            if exe:
                ctx.exes[ui] = exe
    ctx.ok("build", "core + " + (", ".join(sorted(p.name for p in ctx.exes.values())) or "no UI"))


def step_ctest(ctx):
    log = ctx.log("ctest")
    config = ["-C", "Release"] if msvc_host(ctx) else []
    rc, _ = run_logged(log, ["ctest", "--output-on-failure", "-j", ctx.jobs] + config, cwd=ctx.build_dir / "default")
    text = log_text(log)
    total = re.search(r"tests passed.*? out of (\d+)", text)
    failed = re.search(r"(\d+) tests failed", text)
    if rc != 0 or not total:
        ctx.fail("ctest", "%s of %s failed" % (failed.group(1), total.group(1)) if total and failed else "no result", log)
    else:
        ctx.ok("ctest", "%d/%s" % (int(total.group(1)) - int(failed.group(1) if failed else 0), total.group(1)))


# --- corpus+validator (spec 002, T075) ---------------------------------------------------------
def step_corpus_validator(ctx):
    """The invalid corpus of tools/gen_invalid_corpus.py, truncations included, written into the build
    directory, then the validator rows of loomora_tests (every file gives its code, severity, entry and
    item; every truncate-* is rejected; the large-* files warn when the limits are lowered)."""
    bdir = ctx.build_dir / "default"
    exe = find_exe(bdir, "loomora_tests.exe" if IS_WINDOWS else "loomora_tests")
    if exe is None:
        return ctx.skip("corpus+validator", "loomora_tests is not built on this host (Catch2 submodule missing?)")
    corpus = exe.parent / "corpus"  # the directory compiled into loomora_tests as FMT_CORPUS_DIR
    log = ctx.log("corpus+validator")
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "gen_invalid_corpus.py", corpus])
    if rc != 0:
        return ctx.fail("corpus+validator", "gen_invalid_corpus status %d" % rc, log)
    rc, _ = run_logged(log, [exe, "[validator]"], cwd=exe.parent)
    m = re.search(r"All tests passed \((\d+) assertions? in (\d+) test cases?\)", log_text(log))
    if rc != 0 or not m:
        return ctx.fail("corpus+validator", "loomora_tests [validator] status %d" % rc, log)
    n = len(list(corpus.glob("*.loomora")))
    ctx.ok("corpus+validator", "%d files, %s assertions" % (n, m.group(1)))
# --- end of corpus+validator ----------------------------------------------------------------------


def step_std(ctx):
    if IS_WINDOWS and shutil.which("g++") is None:
        return ctx.skip("std", "no g++ on this host (clang with the MSVC STL cannot do strict C++11); run quick in WSL")
    log = ctx.log("std")
    # gcc only: the CI runs this check on Linux, where clang is not built (tools/check_std.py run by hand also
    # checks clang)
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "check_std.py", "--build-dir", ctx.build_dir / "check_std",
                             "--jobs", str(ctx.jobs), "--compilers", "gcc"])
    what = "check_std"
    if rc == 0:
        # the guard of the parallel compiles: a sequential check_std would still pass check_std itself
        what = "test_check_std"
        rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "test_check_std.py"])
    ctx.ok("std") if rc == 0 else ctx.fail("std", "%s status %d" % (what, rc), log)


def step_ui_logic(ctx):
    """T108: the greeting prefix is never in a UI (FR-010, FR-029): self-test of the checker, then the check."""
    log = ctx.log("ui-logic")
    for args in (["--selftest"], []):
        rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "check_ui_logic.py"] + args)
        if rc != 0:
            return ctx.fail("ui-logic", "check_ui_logic %s status %d" % (args[0] if args else "check", rc), log)
    m = re.findall(r"^OK   ((?:legacy|modern)/\S+)", log_text(log), re.M)
    ctx.ok("ui-logic", "%d UI(s), no greeting built in a UI" % len(m))


def step_records(ctx):
    log = ctx.log("records")
    if not common.docs_present():  # the docs submodule is local data: fetch it, the product never needs it
        run_logged(log, ["git", "-c", "protocol.file.allow=always", "submodule", "update", "--init", "docs/implementation"], cwd=ROOT)
    if not common.docs_present():
        return ctx.skip("records", common.docs_missing_message("nothing validated"))
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "validate_records.py"])
    ctx.ok("records") if rc == 0 else ctx.fail("records", "validate_records status %d" % rc, log)


def step_diff(ctx):
    log = ctx.log("diff_verdicts")
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "diff_verdicts.py", "--self-test"])
    ctx.ok("diff_verdicts") if rc == 0 else ctx.fail("diff_verdicts", "self-test status %d" % rc, log)


def step_vectors_selftest(ctx):
    log = ctx.log("run_vectors_selftest")
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "run_vectors.py", "--self-test"])
    if rc == 0:  # the iOS launcher's reports (tools/test_run_vectors_ios.py)
        rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "test_run_vectors_ios.py"])
    ctx.ok("run_vectors_selftest") if rc == 0 else ctx.fail("run_vectors_selftest", "status %d" % rc, log)


def host_platform_id():
    if IS_WINDOWS:
        rel = "11" if sys.getwindowsversion().build >= 22000 else platform.release()
        arch = {"AMD64": "x64", "x86": "x86", "ARM64": "arm64"}.get(platform.machine(), platform.machine().lower())
        return "windows-%s-%s" % (rel, arch)
    return build_tool.linux_platform_id()


def run_vectors(ctx, ui, exe, label, env=None):
    name = "run_vectors %s %s" % ("windows" if IS_WINDOWS else "linux", ui) + (" " + label if label else "")
    if exe is None:
        return ctx.skip(name, "not built on this host (missing development files? see the build log)")
    log = ctx.log(name)
    environ = dict(os.environ, **(env or {}))
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "run_vectors.py", host_platform_id(), ui,
                             "--exe", exe, "--jobs", ctx.jobs], env=environ)
    m = re.search(r"summary: (\d+) vector\(s\) run, (\d+) passed, (\d+) failed", log_text(log))
    if rc == 0 and m:
        ctx.ok(name, "%s/%s" % (m.group(2), m.group(1)))
    elif m:
        ctx.fail(name, "%s of %s" % (m.group(3), m.group(1)), log)
    else:
        ctx.fail(name, "did not run", log)


def step_vectors(ctx, ui):
    run_vectors(ctx, ui, ctx.exes.get(ui), "")


def step_vectors_winui(ctx):
    """Windows Modern UI (WinUI 3): runs the published folder that `python tools/build.py windows
    modern` left (verify.py builds it first when it is missing, see needs_winui)."""
    exe = ROOT / "build" / "windows-modern" / "net10-x64" / "Loomora.WinUI.exe"
    if not exe.is_file():
        return ctx.skip("run_vectors windows modern", "%s does not exist (%s)" % (exe, WINUI_HINT))
    run_vectors(ctx, "modern", exe, "")


def step_screenshots(ctx, ui):
    exe = ctx.exes.get(ui)
    for scenario, text in SCENARIOS:
        ctx.step_start = time.time()
        name = "screenshot %s %s" % (ui, scenario)
        if exe is None:
            ctx.skip(name, "UI not built on this host")
            continue
        png = ctx.build_dir / "shots" / ("%s-%s.png" % (ui, scenario))
        png.parent.mkdir(parents=True, exist_ok=True)
        if png.exists():
            png.unlink()
        proc = subprocess.Popen([str(exe), "--probe", "--probe-input", text],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        shot, last = False, time.time() + 1.6  # the probe run exits by itself after 2 s
        try:
            previous = None
            while time.time() < last and not shot:
                time.sleep(0.25)
                if grab_screen(png):  # drawn: take it once the image has settled (two equal grabs)
                    data = png.read_bytes()
                    shot, previous = (previous == data), data
        finally:
            proc.wait()
        if shot:
            ctx.shots.append(png)
            ctx.ok(name, str(png))
        else:
            ctx.fail(name, "no stable window image within the 2 s life of the UI")


def step_sanitizer(ctx):
    harness = ROOT / "tools" / "trials" / "linux-ubuntu-24.04-x86_64" / "xlib-ui-harness-cpp.cpp"
    d = ctx.build_dir / "sanitizer"
    d.mkdir(parents=True, exist_ok=True)
    log = ctx.log("sanitizer")
    copy = d / "xlib-ui-harness-san.cpp"  # a copy: the stored harness is never edited
    copy.write_text(re.sub(r'#include "(\.\./)+ui/legacy/linux-xlib/main\.cpp"',
                           '#include "%s"' % (ROOT / "ui" / "legacy" / "linux-xlib" / "main.cpp").as_posix(),
                           harness.read_text(encoding="utf-8")), encoding="utf-8")
    ui_dir = ROOT / "ui" / "legacy" / "linux-xlib"
    sources = [p for p in sorted(ui_dir.glob("*.cpp")) if p.name != "main.cpp"]
    # The backend is the static library of CMake built with the address sanitizer (LOOMORA_SANITIZE, the flags of
    # core/CMakeLists.txt), with its vendored libraries (zlib, Triangle, Clipper2): the include paths, defines and
    # sources are those of the product, not a copy of them here.
    bdir = d / "backend"
    rc, _ = run_logged(log, ["cmake", "-S", ROOT, "-B", bdir, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
                             "-DLOOMORA_SANITIZE=address", "-DLOOMORA_BUILD_TESTS=OFF", "-DLOOMORA_BUILD_CLI=OFF"])
    if rc == 0:
        rc, _ = run_logged(log, ["cmake", "--build", bdir, "--target", "loomora", "-j", ctx.jobs])
    if rc != 0:
        return ctx.fail("sanitizer xlib harness", "backend build failed", log)
    libs = sorted(str(p) for p in bdir.rglob("*.a"))
    # Xft and fontconfig with the defines of the Xft UI of CMake (ui/legacy/linux-xlib/CMakeLists.txt)
    try:
        pc = subprocess.run(["pkg-config", "--cflags", "--libs", "xft", "fontconfig"], stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, universal_newlines=True)
    except OSError:
        pc = None
    if pc is None or pc.returncode != 0:
        return ctx.fail("sanitizer xlib harness", "pkg-config finds no xft and fontconfig (libxft-dev libfontconfig-dev)", log)
    defines = ["-DLOOMORA_XLIB_HAVE_XFT=1"]
    if (ROOT / "core" / "src" / "c_api_project_export.cpp").is_file():
        defines.append("-DLOOMORA_HAVE_PROJECT_EXPORT")
    exe = d / "harness"
    inputs = [copy] + sources + sorted(ui_dir.glob("*.hpp")) + [ui_dir / "main.cpp"] + [Path(p) for p in libs]
    if not exe.exists() or exe.stat().st_mtime < max(p.stat().st_mtime for p in inputs):
        rc, _ = run_logged(log, ["g++", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                                 "-fno-omit-frame-pointer", "-std=c++11", "-Dmain=loomora_ui_main"] + defines +
                            ["-I", ROOT / "core" / "include", "-I", ui_dir, copy] + sources + pc.stdout.split() +
                            ["-Wl,--start-group"] + libs + ["-Wl,--end-group", "-o", exe, "-lX11", "-ldl"])
        if rc != 0:
            return ctx.fail("sanitizer xlib harness", "compile failed", log)
    supp = d / "lsan.supp"  # fontconfig keeps a few allocations for the life of the process
    supp.write_text(u"leak:libfontconfig\nleak:libfreetype\n", encoding="utf-8")
    env = dict(os.environ, LSAN_OPTIONS="suppressions=%s" % supp)
    for label, extra in (("xft", {}), ("core-font", {"LOOMORA_XLIB_NO_XFT": "1"})):
        rc, _ = run_logged(log, [exe], env=dict(env, **extra), timeout=300)
        if rc != 0:
            return ctx.fail("sanitizer xlib harness", "%s path: status %d" % (label, rc), log)
    ctx.ok("sanitizer xlib harness", "ASan + UBSan, Xft and core-font paths")


def step_wsl(ctx):
    """Windows host: the Linux graphical checks run in WSL (this same script, `full`)."""
    cmd = ["wsl", "-d", ctx.distro, "--cd", str(ROOT), "--", "python3", "tools/verify.py", "full", "--jobs", str(ctx.jobs)]
    if ctx.variants:
        cmd.append("--variants")
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, universal_newlines=True,
                         encoding="utf-8", errors="replace")
    for line in res.stdout.splitlines():
        m = re.match(r"full: (\d+) passed, (\d+) failed(?:, (\d+) skipped)?", line)
        if m:
            ctx.passed += int(m.group(1))
            ctx.failed += int(m.group(2))
            ctx.skipped += int(m.group(3) or 0)
        else:
            print(line)
    if res.returncode == 2:  # a tool of the WSL side is missing: its message is printed above
        sys.exit(2)


# Variants (Linux, --variants): [(id, ui, cmake arguments, hint when the UI cannot be built)]
VARIANTS = (
    ("gtk-floor", "modern", ["-DLOOMORA_GTK_FLOOR=ON"], ""),
    ("gtk4", "modern", ["-DLOOMORA_GTK_API=4"], "libgtkmm-4.0-dev"),
    ("i686", "legacy", ["-DCMAKE_TOOLCHAIN_FILE=%s" % (ROOT / "cmake" / "toolchains" / "linux-gcc-i686.cmake")],
     "sudo dpkg --add-architecture i386 && sudo apt update && sudo apt install gcc-multilib g++-multilib libx11-dev:i386"),
)


def step_variant(ctx, vid, ui, extra, hint):
    name = "build " + vid
    bdir = ctx.build_dir / vid
    good, _ = configure_and_build(ctx, vid, bdir, {ui}, extra)
    if not good:
        return
    exe = find_exe(bdir, UI_EXE[ui])
    if exe is None:
        return ctx.skip(name, "the UI was not built here" + (" (%s)" % hint if hint else ""))
    ctx.ok(name)
    ctx.step_start = time.time()
    run_vectors(ctx, ui, exe, vid)


def step_corefont(ctx):
    run_vectors(ctx, "legacy", ctx.exes.get("legacy"), "xlib-corefont", {"LOOMORA_XLIB_NO_XFT": "1"})


# ---- BEGIN cli-validate (T079: `loomora validate` on the references and the corpus) ---------------
def step_cli_validate(ctx):
    """tools/check_cli_validate.py on the host command the default build made (loomora-cli.exe on
    Windows, where loomora.exe is the Win32 UI; loomora elsewhere); it generates the corpus itself."""
    name = "cli validate"
    exe = find_exe(ctx.build_dir / "default", "loomora-cli.exe" if IS_WINDOWS else "loomora")
    if exe is None:
        return ctx.skip(name, "the host command `loomora validate` was not built here")
    log = ctx.log(name)
    corpus = ctx.build_dir / "corpus"  # under the build directory (never /tmp), regenerated each run
    shutil.rmtree(str(corpus), ignore_errors=True)
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "check_cli_validate.py", "--loomora", exe,
                             "--corpus", corpus, "--jobs", ctx.jobs])
    m = re.search(r"check_cli_validate: (\d+) corpus file\(s\).*?, (\d+) failed; (\d+) option row\(s\), (\d+) failed",
                  log_text(log))
    if rc == 0 and m:
        ctx.ok(name, "%s corpus files, %s option rows" % (m.group(1), m.group(3)))
    else:
        ctx.fail(name, ("%d corpus file(s) and %d option row(s) failed" % (int(m.group(2)), int(m.group(4)))) if m
                 else "check_cli_validate status %d" % rc, log)
# ---- END cli-validate ----------------------------------------------------------------------------

# ---- BEGIN ui-project (T098: the project modes of the UIs against `loomora validate`) -------------------
def step_ui_project(ctx):
    """tools/run_vectors.py --validate-project / --roundtrip-project on every UI the default build made
    (contracts/ui-validate-project.md). The files: the loomora_refgen references and the valid-* files of
    the corpus (validate and round trip), one invalid file (the FAIL line, status 1), a missing path
    (status 2); the usage rows of run_vectors come with each run. The round trip needs the export of the
    backend: without core/src/c_api_project_export.cpp the UIs are built without it and only the validate
    mode is run (said in the detail line). One log per UI under the build directory. No display is used."""
    bdir = ctx.build_dir / "default"
    refgen = find_exe(bdir, "loomora_refgen.exe" if IS_WINDOWS else "loomora_refgen")
    cli = find_exe(bdir, "loomora-cli.exe" if IS_WINDOWS else "loomora")
    if refgen is None or cli is None:
        return ctx.skip("ui project", "loomora_refgen or the host command `loomora validate` is not built here")
    work = ctx.build_dir / "ui-project"
    shutil.rmtree(str(work), ignore_errors=True)
    refs, corpus = work / "refs", work / "corpus"
    refs.mkdir(parents=True)
    log = ctx.log("ui-project-files")
    rc, _ = run_logged(log, [refgen, refs])
    if rc == 0:
        rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "gen_invalid_corpus.py", corpus, "--skip-truncate"])
    if rc != 0:
        return ctx.fail("ui project", "cannot make the reference files (status %d)" % rc, log)
    valid = sorted(refs.glob("*.loomora")) + sorted(corpus.glob("valid-*.loomora"))
    invalid = corpus / "invalid-entry.sha256.loomora"
    missing = work / "missing.loomora"
    have_export = (ROOT / "core" / "src" / "c_api_project_export.cpp").is_file()
    for ui in sorted(ctx.exes):
        ctx.step_start = time.time()
        name = "ui project %s %s" % ("windows" if IS_WINDOWS else "linux", ui)
        cmd = [sys.executable, ROOT / "tools" / "run_vectors.py", host_platform_id(), ui, "--exe", ctx.exes[ui],
               "--cli", cli, "--jobs", ctx.jobs]
        for f in valid + [invalid, missing]:
            cmd += ["--validate-project", f]
        if have_export:
            for f in valid + [invalid, missing]:
                cmd += ["--roundtrip-project", f]
        plog = ctx.log(name)
        rc, _ = run_logged(plog, cmd)
        m = re.search(r"summary: (\d+) project run\(s\), (\d+) passed, (\d+) failed", log_text(plog))
        if rc == 0 and m:
            ctx.ok(name, "%s/%s; validate on %d valid + 1 invalid + 1 missing file%s" % (
                m.group(2), m.group(1), len(valid),
                ", round trip too" if have_export else "; round trip skipped: the backend has no export yet"))
        elif m:
            ctx.fail(name, "%s of %s" % (m.group(3), m.group(1)), plog)
        else:
            ctx.fail(name, "did not run (status %d)" % rc, plog)
# ---- END ui-project ------------------------------------------------------------------------------------

# ---- format checks (spec 002): reference files and read-only use mode -----------------------------
def step_format_files(ctx):
    """T039/T054/T084: loomora_refgen writes basic, empty, escape40, multi, multi-light and one; the independent
    Python reader accepts them (light rules included), the light files match their expected content and their
    meshes keep the geometry of multi (--compare-mesh)."""
    bdir = ctx.build_dir / "default"
    refgen = find_exe(bdir, "loomora_refgen.exe" if IS_WINDOWS else "loomora_refgen")
    if refgen is None:
        return ctx.fail("format-files", "loomora_refgen is not built")
    out = ctx.build_dir / "format-files"
    shutil.rmtree(str(out), ignore_errors=True)
    out.mkdir(parents=True)
    log = ctx.log("format-files")
    rc, _ = run_logged(log, [refgen, out])
    if rc != 0:
        return ctx.fail("format-files", "loomora_refgen status %d" % rc, log)
    expected = ROOT / "core" / "tests" / "format" / "multi.expected.json"
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "gen_reference.py", "--check"])
    if rc != 0:
        return ctx.fail("format-files", "multi.expected.json is not what tools/gen_reference.py writes", log)
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "check_loomora.py", "--canonical", "--expect", expected, out])
    if rc != 0:
        return ctx.fail("format-files", "check_loomora status %d" % rc, log)
    for light in ("multi-light", "one"):
        rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "check_loomora.py", "--compare-mesh",
                                 out / "multi.loomora", out / (light + ".loomora")])
        if rc != 0:
            return ctx.fail("format-files", "check_loomora --compare-mesh multi %s status %d" % (light, rc), log)
    ctx.ok("format-files", "basic, empty, escape40, multi, multi-light, one pass check_loomora --canonical, "
           "multi and the light files match their expected JSON, light meshes keep the geometry of multi")


def step_readonly(ctx):
    """T042: use mode is read-only (SC-012) and a replace under a reader keeps old and new apart."""
    log = ctx.log("readonly")
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "check_readonly.py", "--build-dir", ctx.build_dir / "default"])
    ctx.ok("readonly") if rc == 0 else ctx.fail("readonly", "check_readonly status %d" % rc, log)
# ---- end of format checks ---------------------------------------------------------------------------


# ---- BEGIN spec 004 battery (T102) ---------------------------------------------------------------------------
# The ctest regex of docs/implementation/specs/004-winui3-functional-ui/quickstart.md. The backend tests are one ctest test
# (`loomora_tests`, Catch2), so the regex cannot select them by ctest name: each alternative is a Catch2 tag of the
# test program, which runs the tests carrying any of them.
FIELD_MATRIX_REGEX = "field_matrix|jobs|shape|image_ops|nails_io|exports|workshop|header|capi"
SCENARIOS_DIR = ROOT / "tests" / "ui" / "scenarios"
SCENARIO_TIMEOUT = {"a11y-names": 600, "usual-project-timing": 600, "roundtrip-matrix": 1500, "large-project": 1800}
DEFAULT_SCENARIO_TIMEOUT = 600  # seconds allowed to one run of the program, for the scenarios not named above
LONG_SCENARIOS = ("large-project", "lossy-double")  # ui-full
ALL_SCENARIOS = ("usual-project-timing", "a11y-names", "roundtrip-matrix")  # all
WINUI_EXE = ROOT / "build" / "windows-modern" / "net10-x64" / "Loomora.WinUI.exe"
WINUI_HINT = "python tools/build.py windows modern builds it; verify.py builds it first when a UI step needs it"
DOUBLE_EXE = ROOT / "build" / "windows-modern-testdouble" / "net10-x64" / "Loomora.WinUI.exe"
UI_LABEL = "ui test windows modern"
MAX_NAMED = 8  # items named in a failing line; the rest is counted


def short(text, limit=240):
    text = " ".join(text.split())
    return text if len(text) <= limit else text[:limit - 3] + "..."


def catch_failures(text):
    """[(test case, what failed)] of the console report of Catch2: the name of each test case that has a FAILED
    block and the lines that follow it (the expression or the message, which name the item kind and the field)."""
    lines = text.splitlines()
    dashes = re.compile(r"^-{30,}$")
    found, name = [], ""
    for i, line in enumerate(lines):
        if dashes.match(line) and i + 1 < len(lines) and not dashes.match(lines[i + 1]):
            j = i + 1
            while j < len(lines) and not dashes.match(lines[j]):
                j += 1
            if j < len(lines):
                name = " / ".join(x.strip() for x in lines[i + 1:j] if x.strip())
        elif line.rstrip().endswith("FAILED:"):
            detail = [x.strip() for x in lines[i + 1:i + 6] if x.strip() and not x.strip().startswith("with expansion")]
            found.append((name, " ".join(detail)))
    seen, unique = set(), []
    for test, detail in found:
        if test not in seen:
            seen.add(test)
            unique.append((test, detail))
    return unique


def step_field_matrix(ctx):
    """T102, fast part (quick): tools/gen_field_matrix.py --check-values (tests/ui/matrix-values.json is current) and
    --check-schemas (every schema field has a matrix value). One line; a failing line names the field."""
    name = "field matrix"
    log = ctx.log("field-matrix")
    if not common.docs_present():  # the schemas of the archived spec 002 live in the docs submodule
        run_logged(log, ["git", "-c", "protocol.file.allow=always", "submodule", "update", "--init", "docs/implementation"], cwd=ROOT)
    if not common.docs_present():
        return ctx.skip(name, common.docs_missing_message("the schemas of the matrix are missing"))
    for flag in ("--check-values", "--check-schemas"):
        out = ctx.log("field-matrix" + flag)
        rc2, _ = run_logged(out, [sys.executable, ROOT / "tools" / "gen_field_matrix.py", flag])
        if rc2 != 0:
            body = [x for x in log_text(out).splitlines() if x.strip() and not x.startswith("$ ")]
            return ctx.fail(name, "gen_field_matrix.py %s status %d: %s" % (flag, rc2, short(" | ".join(body[:MAX_NAMED]), 600)), out)
    ctx.ok(name, "gen_field_matrix --check-values and --check-schemas")


def step_field_matrix_tests(ctx):
    """T102, slow part (all): the field matrix of the backend, the Catch2 tests of the quickstart regex run from the
    default build. One line; a failing line names the test case."""
    name = "field matrix tests"
    log = ctx.log("field-matrix-tests")
    exe = find_exe(ctx.build_dir / "default", "loomora_tests.exe" if IS_WINDOWS else "loomora_tests")
    if exe is None:
        return ctx.skip(name, "loomora_tests is not built on this host (Catch2 submodule missing?)")
    tags = ",".join("[%s]" % t for t in FIELD_MATRIX_REGEX.split("|"))
    rc, _ = run_logged(log, [exe, tags], cwd=exe.parent)
    text = log_text(log)
    # Catch2 v2 ends with `All tests passed (N assertions in M test cases)`, or, when tests tagged [!shouldfail] fail
    # as they should, with `test cases: M | P passed | K failed as expected` (status 0 in both cases).
    m = re.search(r"All tests passed \((\d+) assertions? in (\d+) test cases?\)", text)
    expected = re.search(r"test cases:\s+(\d+) \|\s+(\d+) passed \|\s+(\d+) failed as expected\s+assertions:\s+(\d+)", text)
    if rc != 0 or not (m or expected):
        # a [!shouldfail] test that fails as it should is not a failure: leave those test cases out
        run_logged(ctx.log("field-matrix-shouldfail"), [exe, "[!shouldfail]", "--list-test-names-only"], cwd=exe.parent)
        known = set(x.strip() for x in log_text(ctx.log("field-matrix-shouldfail")).splitlines())
        failures = [f for f in catch_failures(text) if f[0] not in known]
        who = "; ".join("%s: %s" % (t, short(d, 160)) for t, d in failures[:MAX_NAMED])
        return ctx.fail(name, "%d test case(s) of the tags %s failed: %s" % (
            len(failures), FIELD_MATRIX_REGEX, who or "none named, status %d" % rc), log)
    cases, assertions = (m.group(2), m.group(1)) if m else (expected.group(1), expected.group(4))
    cases += " test cases" + ("" if m else ", %s failed as expected" % expected.group(3))
    ctx.ok(name, "%s (%s assertions) of the tags %s" % (cases, assertions, FIELD_MATRIX_REGEX))


def step_ui_double(ctx):
    """T101/T102: the default build holds no test double (tools/check_ui_double.py on the published folders)."""
    name = "ui double"
    log = ctx.log("ui-double")
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "check_ui_double.py"])
    body = [x for x in log_text(log).splitlines() if x.strip() and not x.startswith("$ ")]
    if rc == 0:
        return ctx.ok(name, short(body[-1], 160) if body else "no test double in the default build")
    if rc == 2:  # no published folder, or a folder with no assembly: nothing was checked, never a pass
        return ctx.skip(name, short(body[-1], 240) if body else "no build to check (python tools/build.py windows modern)")
    ctx.fail(name, short(" | ".join(body[:MAX_NAMED]), 600), log)


# ---- the Python tests and the self-tests of the scripts --------------------------------------------------------------
TOOLS_DIR = ROOT / "tools"
EXPLODED_VIEW_DIR = ROOT / "ui" / "assets" / "exploded-view"
# A script that declares a self-test flag is run by `tools-tests`, except these. SELFTEST_EXEMPT: tools for a local Mac
# virtual machine, with no place in a build check. SELFTEST_ELSEWHERE: the script already has a check of its own.
SELFTEST_EXEMPT = {"macvm.py": "drives a local Mac virtual machine", "macvmw.py": "drives a local Mac virtual machine"}
SELFTEST_ELSEWHERE = {"check_ui_logic.py": "ui-logic", "diff_verdicts.py": "diff-verdicts", "run_vectors.py": "run-vectors-selftest"}
# The test files that a check of their own already runs (step_std, step_vectors_selftest).
TEST_ELSEWHERE = {"test_check_std": "std", "test_run_vectors_ios": "run-vectors-selftest"}
SELFTEST_DECLARATION = re.compile(r'add_argument\("(--self-?test)"|"(--self-?test)" in argv')
TOOL_TEST_TIMEOUT = 900  # seconds allowed to one test file or one self-test
ToolTest = collections.namedtuple("ToolTest", "label args cwd")  # label of the line, arguments of python, working folder


def selftest_flag(path):
    """The self-test flag (`--selftest` or `--self-test`) that the script declares, None when it declares none."""
    match = SELFTEST_DECLARATION.search(Path(path).read_text(encoding="utf-8"))
    return (match.group(1) or match.group(2)) if match else None


def tools_tests():
    """[ToolTest]: every tools/test_*.py, the test of the exploded view, and the self-test of every script of tools/
    that declares one (but those of TEST_ELSEWHERE, SELFTEST_EXEMPT and SELFTEST_ELSEWHERE). The files are found, never listed: a
    new test is run without an edit here."""
    found = [ToolTest(p.stem, (str(p),), TOOLS_DIR) for p in sorted(TOOLS_DIR.glob("test_*.py")) if p.stem not in TEST_ELSEWHERE]
    found.append(ToolTest("test_gen_overview", ("-m", "unittest", "test_gen_overview"), EXPLODED_VIEW_DIR))
    for path in sorted(TOOLS_DIR.glob("*.py")):
        flag = selftest_flag(path)
        if flag and path.name not in SELFTEST_EXEMPT and path.name not in SELFTEST_ELSEWHERE and not path.name.startswith("test_"):
            found.append(ToolTest(path.stem + " " + flag, (str(path), flag), TOOLS_DIR))
    return found


def composition_dll(ctx):
    """The loomora.dll that tools/test_composition_placements.py loads (the host build of the core as a DLL), None when
    there is none: LOOMORA_DLL, else the DLL of the default build, else the one of the host-msvc preset."""
    if not IS_WINDOWS:
        return None
    candidates = [os.environ.get("LOOMORA_DLL"), find_exe(ctx.build_dir / "default", "loomora.dll"),
                  ROOT / "build" / "host-msvc" / "core" / "Release" / "loomora.dll"]
    return next((Path(c) for c in candidates if c and Path(c).is_file()), None)


def step_tools_tests(ctx):
    """tools-tests (all): each Python test of the repository and each script self-test, one process each, one line.
    A test that cannot run on this host (test_composition_placements needs loomora.dll) is counted and named in the
    line, never silently left out; a failing line names the failing tests."""
    name = "tools tests"
    log = ctx.log("tools-tests")
    dll = composition_dll(ctx)
    ran, failed, not_run = [], [], []
    for test in tools_tests():
        env = dict(os.environ, PYTHONUNBUFFERED="1")
        if test.label == "test_composition_placements":
            if dll is None:
                not_run.append("%s (needs loomora.dll of a Windows host build)" % test.label)
                continue
            env["LOOMORA_DLL"] = str(dll)
        rc, _ = run_logged(log, [sys.executable] + list(test.args), cwd=test.cwd, env=env, timeout=TOOL_TEST_TIMEOUT)
        (ran if rc == 0 else failed).append(test.label if rc == 0 else "%s (status %d)" % (test.label, rc))
    skipped = "; not run: " + ", ".join(not_run) if not_run else ""
    if failed:
        return ctx.fail(name, "%d of %d failed: %s%s" % (len(failed), len(failed) + len(ran), ", ".join(failed[:MAX_NAMED]), skipped), log)
    ctx.ok(name, "%d test files and self-tests%s" % (len(ran), skipped))


def step_ui_selftest(ctx):
    """ui-selftest (all): the self-tests of the WinUI 3 UI (Settings.SelfTest), run by `Loomora.WinUI.exe --self-test`
    from the published folder of tools/build.py windows modern. The program prints one line per failing check and
    ends with status 0 (all passed) or 1."""
    ctx.step_start = time.time()
    name = "%s self-test" % UI_LABEL
    if not IS_WINDOWS:
        return ctx.skip(name, "the WinUI 3 UI runs on a Windows host only")
    if not WINUI_EXE.is_file():  # main() builds it first: reaching here is a SKIP, never a pass
        return ctx.skip(name, "%s does not exist (%s)" % (WINUI_EXE, WINUI_HINT))
    log = ctx.log("ui-selftest")
    rc, _ = run_logged(log, [WINUI_EXE, "--self-test"], cwd=WINUI_EXE.parent, timeout=TOOL_TEST_TIMEOUT)
    body = [x for x in log_text(log).splitlines() if x.strip() and not x.startswith("$ ")]
    if rc == 0:
        return ctx.ok(name, short(body[-1], 160) if body else "all the checks passed")
    ctx.fail(name, "status %d: %s" % (rc, short(" | ".join(body[:MAX_NAMED]), 600)), log)


def field_names(rest):
    """(item kind, kind.field names) read in the rest of a FAIL line of the UI runner: a line of
    gen_field_matrix.py --check (`<entry>: <kind.field>: ...`, `(variant v, kind frames)`), a check of a
    control (`<kind.field>: expected x, read y`) or of the images (images/<n>/source.jpg: image.source)."""
    fields = re.findall(r"(?:^|\| )[^\s|:]+: ([A-Za-z_]\w*(?:\.[\w\[\]*<>-]+|\[\d+\])+): ", rest)
    first = re.match(r"([A-Za-z_]\w*(?:\.[\w\[\]*<>-]+)+):", rest)
    if first and not first.group(1).endswith(".loomora"):
        fields.append(first.group(1))
    fields += ["image." + f for f in re.findall(r"images/\d+/(\w+)\.\w+ is ", rest)]
    seen = []
    for f in fields:
        if f not in seen:
            seen.append(f)
    kind = re.search(r"kind (\w+)\)", rest)
    return (kind.group(1) if kind else (seen[0].split(".")[0] if seen else "")), seen


def ui_failure_detail(lines):
    """One text for the FAIL lines of a UI run: step, item kind and fields named in each line."""
    items = []
    for line in lines:
        m = re.match(r"FAIL \S+?/(\S+?):?(?: (.*))?$", line)
        step, rest = (m.group(1), m.group(2) or "") if m else (line, "")
        kind, fields = field_names(rest)
        if "." in step and not step[:1].isdigit():  # lossy-double/<kind.field>: the field is the step
            kind, fields = step.split(".")[0], [step] + [f for f in fields if f != step]
        named = "kind %s, field %s" % (kind, ", ".join(fields[:MAX_NAMED])) if fields else "no field named"
        items.append("step %s (%s)" % (step, named))
    more = " and %d more" % (len(items) - MAX_NAMED) if len(items) > MAX_NAMED else ""
    return "%d failed: %s%s" % (len(items), "; ".join(items[:MAX_NAMED]), more)


def run_ui_scenario(ctx, scenario, timeout, extra=()):
    """One scenario through tools/run_ui_tests.py (the runner of the reports, no trailing dot): one line. A host
    with no interactive desktop, or a build that does not exist, gives a SKIP line with the reason."""
    ctx.step_start = time.time()
    name = "%s %s" % (UI_LABEL, scenario)
    if not IS_WINDOWS:
        return ctx.skip(name, "the WinUI 3 UI runs on a Windows host only")
    if scenario != "lossy-double" and not WINUI_EXE.is_file():  # main() builds it first: reaching here is a SKIP, never a pass
        return ctx.skip(name, "%s does not exist (%s)" % (WINUI_EXE, WINUI_HINT))
    log = ctx.log(name)
    outer = timeout * 40 + 900 if scenario == "lossy-double" else timeout + 900  # the runner ends its own runs
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "run_ui_tests.py", scenario, "--timeout", timeout] + list(extra),
                       env=dict(os.environ, PYTHONUNBUFFERED="1"), timeout=outer,
                       echo=("PASS ", "FAIL ", "SKIP ", "progress: ") if scenario == "lossy-double" else None)
    result = [x for x in log_text(log).splitlines() if x.startswith(("PASS ", "FAIL ", "SKIP "))]
    fails = [x for x in result if x.startswith("FAIL ")]
    skips = [x for x in result if x.startswith("SKIP ")]
    summary = re.search(r"summary: (\d+) checks, (\d+) passed, (\d+) failed, (\d+) skipped", log_text(log))
    if fails:
        # the FAIL lines are in the detail: the tail of the log would only show the last PASS lines
        return ctx.fail(name, "%s (log: %s)" % (ui_failure_detail(fails), log))
    if rc == 124:
        return ctx.fail(name, "the runner did not end", log)
    if rc == 2 and skips:  # no desktop, or the executable does not exist: nothing ran, never a pass
        return ctx.skip(name, short(re.sub(r"^SKIP ", "", skips[0]), 300))
    if rc != 0:
        return ctx.fail(name, "run_ui_tests status %d" % rc, log)
    if summary:
        return ctx.ok(name, "%s checks, %s passed, %s skipped" % (summary.group(1), summary.group(2), summary.group(4)))
    ctx.ok(name, "%d check line(s) passed" % len([x for x in result if x.startswith("PASS ")]))


def step_ui_scenario(ctx, scenario):
    run_ui_scenario(ctx, scenario, SCENARIO_TIMEOUT.get(scenario, DEFAULT_SCENARIO_TIMEOUT))


def step_ui_lossy_double(ctx):
    """ui-test-lossy-double: on the test-double build, which is built first."""
    ctx.step_start = time.time()
    name = "%s lossy-double" % UI_LABEL
    if not IS_WINDOWS:
        return ctx.skip(name, "the WinUI 3 UI runs on a Windows host only")
    log = ctx.log("ui-test-double-build")
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "build.py", "windows", "modern", "--ui-test-double"], timeout=3600)
    if rc != 0:
        return ctx.fail(name, "python tools/build.py windows modern --ui-test-double failed (status %d)" % rc, log)
    run_ui_scenario(ctx, "lossy-double", 1500, ["--double-exe", DOUBLE_EXE])


def step_build_windows_modern(ctx):
    """build-windows-modern: python tools/build.py windows modern (needs the .NET SDK, NuGet and Visual Studio; minutes).
    It is named, or mapped by --changed, or put before the UI steps by main() when the executable is missing."""
    name = "build windows modern"
    if not IS_WINDOWS:
        return ctx.skip(name, "the WinUI 3 UI is built on a Windows host only")
    log = ctx.log("build-windows-modern")
    rc, _ = run_logged(log, [sys.executable, ROOT / "tools" / "build.py", "windows", "modern"], timeout=3600)
    if rc == 0 and not WINUI_EXE.is_file():
        rc = 1  # the build said nothing wrong but left no executable
    ctx.winui_build = (rc, log)
    if rc == 0:
        return ctx.ok(name, "%s (exit 0)" % WINUI_EXE)
    ctx.fail(name, "python tools/build.py windows modern failed (exit %d)" % rc, log)


def needs_winui(c):
    """The checks that run the regular executable of tools/build.py windows modern (not the test-double build)."""
    return c.id in ("run-vectors-modern", "ui-selftest") or (c.id.startswith("ui-test-") and c.id != "ui-test-lossy-double")


def winui_build_error(log):
    """The lines of the build log that name the error (else its last lines), on one line."""
    lines = [x.strip() for x in log_text(log).splitlines() if x.strip() and not x.startswith("$ ")]
    errors = [x for x in lines if re.search(r"error|Traceback|failed", x, re.I)]
    return short(" | ".join((errors or lines)[-3:]) or "no output", 400)


def plan_winui_build(plan, catalog):
    """Puts ONE build of the regular executable before the first check that needs it, when the executable is missing
    (or the build check was asked for: it then runs, before them)."""
    build = [c for c in catalog if c.id == "build-windows-modern"][0]
    asked = any(c.id == build.id for c in plan)
    plan = [c for c in plan if c.id != build.id]
    needing = [i for i, c in enumerate(plan) if needs_winui(c)]
    if (needing and not WINUI_EXE.is_file()) or asked:
        plan.insert(needing[0] if needing else len(plan), build)
    return plan


def scenario_names():
    return sorted(p.stem for p in SCENARIOS_DIR.glob("*.json"))
# ---- END spec 004 battery -------------------------------------------------------------------------------------


# ---- plan and main -----------------------------------------------------------------------------

def make_plan(ctx):
    """The catalog of the checks of this host: [Check], in the order they run. Which ones a mode or `--changed` picks is
    `select_checks`."""
    C = []

    def add(cid, label, tier, names, desc, fn, uses_build):
        C.append(Check(cid, label, tier, frozenset(names) | {cid}, desc, fn, uses_build))

    add("build", "build", "quick", {"legacy", "modern"}, "configure and build core + the UIs of this host (default variant)", step_build, True)
    add("ctest", "ctest", "all", (), "ctest of the default build (the whole backend, Catch2 included)", step_ctest, True)
    add("format-files", "format-files", "quick", {"format"}, "loomora_refgen output checked by tools/check_loomora.py --canonical", step_format_files, True)
    add("readonly", "readonly", "all", {"format"}, "tools/check_readonly.py (use mode writes nothing; replace under a reader)", step_readonly, True)
    if IS_WINDOWS:
        add("run-vectors-legacy", "run_vectors windows legacy", "quick", {"vectors", "legacy"}, "tools/run_vectors.py on the Win32 executable", lambda c: step_vectors(c, "legacy"), True)
        add("run-vectors-modern", "run_vectors windows modern", "all", {"vectors", "modern"}, "tools/run_vectors.py on the WinUI 3 build of tools/build.py windows modern (skipped when not built)", step_vectors_winui, True)
    else:
        for ui, tier in (("legacy", "quick"), ("modern", "all")):
            add("run-vectors-" + ui, "run_vectors linux " + ui, tier, {"vectors", ui}, "tools/run_vectors.py on the Linux %s UI" % ui, (lambda u: lambda c: step_vectors(c, u))(ui), True)
    add("cli-validate", "cli validate", "all", {"cli"}, "tools/check_cli_validate.py on the host command (valid references, corpus, options)", step_cli_validate, True)
    add("ui-project", "ui project", "quick", {"legacy", "modern"}, "tools/run_vectors.py --validate-project / --roundtrip-project on the UIs of this host (references, valid corpus files, one invalid, one missing)", step_ui_project, True)
    add("corpus-validator", "corpus+validator", "all", {"corpus", "validator"}, "corpus with truncations into the build dir, then the validator rows of loomora_tests", step_corpus_validator, True)
    add("field-matrix", "field matrix", "quick", {"field-matrix", "modern"}, "gen_field_matrix.py --check-values and --check-schemas", step_field_matrix, False)
    add("field-matrix-tests", "field matrix tests", "all", {"field-matrix", "modern"}, "Catch2 tests of the quickstart regex (the field matrix of the backend)", step_field_matrix_tests, True)
    add("std", "std", "all", (), "tools/check_std.py (strict C++11 backend, clean C API)", step_std, False)
    add("ui-logic", "ui-logic", "quick", (), "tools/check_ui_logic.py (no UI builds the greeting; self-test first)", step_ui_logic, False)
    add("records", "records", "all", (), "tools/validate_records.py (fetches the docs submodule when missing)", step_records, False)
    add("diff-verdicts", "diff_verdicts", "all", {"diff"}, "tools/diff_verdicts.py --self-test", step_diff, False)
    add("run-vectors-selftest", "run_vectors_selftest", "all", {"vectors-selftest"}, "tools/run_vectors.py --self-test (platform id rules)", step_vectors_selftest, False)
    add("ui-double", "ui double", "all", {"modern"}, "tools/check_ui_double.py (the default build holds no test double)", step_ui_double, False)
    add("tools-tests", "tools tests", "all", (), "every tools/test_*.py, the exploded view test and every script --selftest / --self-test (found by file)", step_tools_tests, False)
    add("ui-selftest", UI_LABEL + " self-test", "all", {"modern"}, "Loomora.WinUI.exe --self-test: the self-tests of the WinUI 3 UI (SKIP without Windows or the build)", step_ui_selftest, False)
    add("build-windows-modern", "build windows modern", "manual", {"modern"}, "python tools/build.py windows modern (minutes; a mode that needs the executable runs it first when it is missing)", step_build_windows_modern, False)
    known = set(ALL_SCENARIOS) | set(LONG_SCENARIOS)
    for sc in ALL_SCENARIOS:
        add("ui-test-" + sc, "ui test windows modern " + sc, "all", {"ui-test", "modern"}, "tools/run_ui_tests.py %s (Windows desktop and the build of tools/build.py windows modern; SKIP with its reason otherwise)" % sc, (lambda n: lambda c: step_ui_scenario(c, n))(sc), False)
    add("ui-test-large-project", "ui test windows modern large-project", "long", {"ui-test", "modern"}, "tools/run_ui_tests.py large-project (--timeout 1800)", lambda c: step_ui_scenario(c, "large-project"), False)
    add("ui-test-lossy-double", "ui test windows modern lossy-double", "long", {"ui-test", "modern"}, "tools/run_ui_tests.py lossy-double on the test-double build (built first)", step_ui_lossy_double, False)
    for sc in scenario_names():
        if sc not in known:  # the other scenarios of tests/ui/scenarios/: no mode runs them, a change of one does
            add("ui-test-" + sc, "ui test windows modern " + sc, "manual", {"ui-test", "modern"}, "tools/run_ui_tests.py %s" % sc, (lambda n: lambda c: step_ui_scenario(c, n))(sc), False)
    if not IS_WINDOWS:
        for vid, ui, extra, hint in VARIANTS:
            add("build-" + vid, "build " + vid, "variant", {"variants", vid, ui}, "variant build + vectors: " + vid,
                (lambda a: lambda c: step_variant(c, *a))((vid, ui, extra, hint)), False)
        add("run-vectors-xlib-corefont", "run_vectors xlib-corefont", "variant", {"variants", "xlib-corefont", "legacy"}, "Xlib UI with LOOMORA_XLIB_NO_XFT=1", step_corefont, True)
    if IS_WINDOWS:
        add("wsl-full", "wsl full", "full", {"wsl", "screenshots", "sanitizer"}, "relays `full` (screenshots, sanitizer) to WSL", step_wsl, False)
    else:
        for ui in UIS:
            add("screenshot-" + ui, "screenshot " + ui, "full", {"screenshots", ui}, "one screenshot per scenario (unicode, long) of the %s UI" % ui, (lambda u: lambda c: step_screenshots(c, u))(ui), True)
        add("sanitizer", "sanitizer", "full", {"legacy"}, "Xlib harness under ASan + UBSan (copy under the build dir)", step_sanitizer, False)
    return C


VARIANT_NAMES = frozenset(("variants", "xlib-corefont") + tuple(v[0] for v in VARIANTS))


def select_checks(ctx, catalog):
    """The checks to run: the ids of `verify.py CHECK` / --changed, else the tiers of the mode, limited by --only."""
    if ctx.ids is not None:
        return [c for c in catalog if c.id in ctx.ids]
    tiers = set(MODE_TIERS[ctx.mode])
    if ctx.mode == "quick" and ctx.only is not None:
        tiers.add("all")  # --only names the checks wanted
    if ctx.mode != "ui-full" and (ctx.variants or (ctx.only and ctx.only & VARIANT_NAMES)):
        tiers.add("variant")
    return [c for c in catalog if c.tier in tiers and (ctx.only is None or ctx.only & c.names)]


# ---- --changed: the paths of a diff and the checks that cover them ---------------------------------------------------
CORE_CHECKS = ("build", "ctest", "format-files", "readonly", "run-vectors-legacy", "ui-project")
# (fnmatch pattern of the path, the checks that cover it); every matching row counts, `*` also matches `/`.
CHANGE_MAP = (
    ("core/*", CORE_CHECKS),
    ("CMakeLists.txt", CORE_CHECKS),
    ("cmake/*", CORE_CHECKS),
    ("core/tests/format/*", ("corpus-validator", "cli-validate")),
    ("tools/build.py", ("build",)),
    ("tools/common.py", ("build", "records")),
    ("tools/gen_field_matrix.py", ("field-matrix",)),
    ("tests/ui/matrix-values.json", ("field-matrix", "field-matrix-tests")),
    ("tools/gen_invalid_corpus.py", ("corpus-validator", "cli-validate", "ui-project")),
    ("tools/check_cli_validate.py", ("cli-validate",)),
    ("tools/check_loomora.py", ("format-files",)),
    ("tools/gen_reference.py", ("format-files",)),
    ("tools/loomora_pyfmt.py", ("format-files",)),
    ("tools/check_readonly.py", ("readonly",)),
    ("tools/check_std.py", ("std",)),
    ("tools/test_check_std.py", ("std",)),
    ("tools/test_*.py", ("tools-tests",)),
    ("ui/assets/exploded-view/*", ("tools-tests",)),
    ("tools/check_ui_logic.py", ("ui-logic",)),
    ("tools/check_ui_double.py", ("ui-double",)),
    ("tools/validate_records.py", ("records",)),
    ("tools/diff_verdicts.py", ("diff-verdicts",)),
    ("tools/run_vectors.py", ("run-vectors-selftest", "run-vectors-legacy", "ui-project")),
    ("tools/test_run_vectors_ios.py", ("run-vectors-selftest",)),
    ("tools/run_ui_tests.py", ("ui-test-usual-project-timing",)),
    ("tools/gen_roundtrip_scenario.py", ("ui-test-roundtrip-matrix",)),
    ("docs/implementation*", ("records", "diff-verdicts")),  # the submodule pointer and its files
    ("ui/*", ("ui-logic",)),
    ("ui/legacy/windows-win32/*", ("build", "run-vectors-legacy", "ui-project")),
    ("ui/modern/windows-winui3/*", ("build-windows-modern", "ui-selftest", "ui-test-usual-project-timing")),
)
PAGE_PREFIX = {"ShapeConfigPanel": "shape", "NailsPage": "nails"}  # other pages: the lower-case name without Page


def page_scenario(page):
    """The scenario that uses the most control ids of a page of the WinUI 3 UI (an id of the page starts with its prefix
    and a dot in the scenario files), the long scenarios aside; None when no scenario uses one."""
    prefix = PAGE_PREFIX.get(page) or re.sub(r"Page$", "", page).lower()
    best, count = None, 0
    for sc in scenario_names():
        if sc in LONG_SCENARIOS:
            continue
        n = (SCENARIOS_DIR / (sc + ".json")).read_text(encoding="utf-8", errors="replace").count('"%s.' % prefix)
        if n > count:
            best, count = sc, n
    return best


def map_path(path):
    """([check ids], note) of one changed path."""
    ids, note = [], ""
    for pattern, checks in CHANGE_MAP:
        if fnmatch.fnmatchcase(path, pattern):
            ids += [c for c in checks if c not in ids]
    m = re.match(r"ui/modern/windows-winui3/.*?(\w+(?:Page|Panel))\.xaml(?:\.cs)?$", path)
    if m:
        sc = page_scenario(m.group(1))
        if sc:
            ids.append("ui-test-" + sc)
            note = "the page %s: scenario %s" % (m.group(1), sc)
        else:
            note = "no scenario uses the controls of %s" % m.group(1)
    m = re.match(r"tests/ui/scenarios/([^/]+)\.json$", path)
    if m:
        if (SCENARIOS_DIR / (m.group(1) + ".json")).is_file():
            ids.append("ui-test-" + m.group(1))
        else:
            note = "the scenario %s no longer exists" % m.group(1)
    return ids, note


def git(*a):
    """(exit status, stdout, stderr) of git run in the repository of this script."""
    r = subprocess.run(["git", "-c", "core.quotepath=off"] + list(a), cwd=str(ROOT), stdout=subprocess.PIPE,
                       stderr=subprocess.PIPE, universal_newlines=True, encoding="utf-8", errors="replace")
    return r.returncode, r.stdout.strip(), r.stderr.strip()


def base_branch():
    """The local branch the checked-out branch was cut from: the other local branch (master included) with the fewest
    commits of HEAD outside their merge base; a tie goes to master. A branch that contains HEAD, HEAD's own branch
    included, is not a base. "HEAD" when there is none (master, or a fresh branch): --changed then compares the working
    tree with HEAD. The branches are shared by all the worktrees, so this works in a linked worktree too."""
    rc, head, _ = git("rev-parse", "HEAD")
    rc, names, _ = git("for-each-ref", "--format=%(refname:short)", "refs/heads/")
    best = None
    for name in names.splitlines():
        rc, mb, _ = git("merge-base", "HEAD", name)
        if rc != 0 or mb == head:
            continue
        rc, count, _ = git("rev-list", "--count", mb + "..HEAD")
        if rc != 0:
            continue
        key = (int(count), name != "master", name)
        if best is None or key < best[0]:
            best = (key, name)
    return best[1] if best else "HEAD"


def changed_paths(base):
    """(merge base, [paths]) of `git diff --name-only` of the working tree against the merge base of HEAD and `base`;
    None, message when git cannot tell."""
    rc, mb, err = git("merge-base", "HEAD", base)
    if rc != 0:
        return None, "cannot find the merge base of HEAD and %s: %s" % (base, err or "unknown ref")
    rc, out, err = git("diff", "--name-only", "--no-renames", mb)
    if rc != 0:
        return None, "git diff failed: %s" % err
    return mb, [x for x in out.splitlines() if x]


def plan_changed(ctx, catalog, base):
    """Print the mapping of the changed paths; sets ctx.ids. Returns an exit status, or None to go on."""
    base = base or base_branch()
    mb, paths = changed_paths(base)
    if mb is None:
        print("verify --changed: " + paths, file=sys.stderr)
        return 2
    print("changed: %d path(s) against %s (merge base of HEAD and %s)" % (len(paths), mb[:10], base))
    available = set(c.id for c in catalog)
    ids, unmapped = [], []
    for path in paths:
        got, note = map_path(path)
        got = [g for g in got if g in available]
        if got:
            print("  %s -> %s%s" % (path, ", ".join(got), " (%s)" % note if note else ""))
            ids += [g for g in got if g not in ids]
        else:
            print("  %s -> no check%s" % (path, " (%s)" % note if note else ""))
            unmapped.append(path)
    if unmapped:
        print("changed: %d path(s) not mapped to any check, they ran nothing and are not a pass" % len(unmapped))
    if not ids:
        print("changed: no check covers these paths, nothing ran")
        return 3
    ctx.ids = set(ids)
    print("changed: running %s" % ", ".join(c.id for c in catalog if c.id in ctx.ids))
    return None


def preflight_full():
    """Tools that the graphical checks need; exit status 2 with the exact install line."""
    missing = []
    if shutil.which("Xvfb") is None:
        missing.append("xvfb")
    if not ctypes.util.find_library("X11"):
        missing.append("libx11-6")
    if shutil.which("g++") is None:
        missing.append("g++")
    if missing:
        print("verify full: missing %s. Install with: sudo apt install %s" % (", ".join(missing), " ".join(missing)))
        sys.exit(2)


def reexec_with_private_x11_dir(argv):
    """Under WSLg /tmp/.X11-unix is a read-only mount, so Xvfb cannot create its socket there.
    Re-run this script in a private mount namespace (unshare -rm) with a writable tmpfs on that
    directory: the real WSLg sockets are not touched and the children of this run see the private one.
    If the namespace cannot be created, carry on: Xvfb then fails and the inherited display is used."""
    sockdir = "/tmp/.X11-unix"
    if (IS_WINDOWS or os.environ.get("LOOMORA_VERIFY_NS") or not shutil.which("Xvfb") or not shutil.which("unshare")
            or not os.path.isdir(sockdir) or os.access(sockdir, os.W_OK)):
        return
    mount = "mount -t tmpfs -o mode=1777 tmpfs " + sockdir
    if subprocess.call(["unshare", "-rm", "sh", "-c", mount], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL) != 0:
        return
    os.environ["LOOMORA_VERIFY_NS"] = "1"
    args = list(sys.argv[1:] if argv is None else argv)
    os.execvp("unshare", ["unshare", "-rm", "sh", "-c", mount + ' && exec "$0" "$@"', sys.executable,
                          os.path.abspath(sys.argv[0])] + args)


def main(argv=None):
    common.setup_utf8_output()
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter,
                                 usage=argparse.SUPPRESS)
    ap.add_argument("target", nargs="?", default="quick", metavar="MODE|CHECK",
                    help="quick (default), all, full, ui-full, or the name of one check (see --list)")
    ap.add_argument("--only", help="comma-separated checks, kinds, UIs or variants to limit to")
    ap.add_argument("--changed", action="store_true", help="run the checks that cover the paths changed against the base")
    ap.add_argument("--base", help="the base of --changed (default: the branch the checked-out branch was cut from, see base_branch)")
    ap.add_argument("--variants", action="store_true", help="also build the non-default variants")
    ap.add_argument("--list", action="store_true", help="list the checks and exit")
    ap.add_argument("--build-dir", help="default $HOME/loomora-build/verify-<hash of the repository path>")
    ap.add_argument("--jobs", type=int, default=os.cpu_count() or 2, help="build and vectors parallelism")
    ap.add_argument("--wsl-distro", help="Windows host: the WSL distribution of full (default Ubuntu-24.04)")
    ap.add_argument("--windows-compiler", choices=WINDOWS_COMPILERS, default="clang",
                    help="Windows host build: clang with Ninja (default) or msvc (Visual Studio 2026, x64; the CI host job)")
    args = ap.parse_args(argv)
    if args.windows_compiler == "msvc" and not IS_WINDOWS:
        print("verify: --windows-compiler msvc is a Windows host option", file=sys.stderr)
        return 2

    ctx = Ctx(args)
    catalog = make_plan(ctx)
    if args.base and not args.changed:
        print("verify: --base needs --changed", file=sys.stderr)
        return 2
    if args.target not in MODES and not args.changed:
        if args.target not in set(c.id for c in catalog):
            print("verify: %r is not a mode (%s) nor a check of this host; see --list" % (args.target, ", ".join(MODES)), file=sys.stderr)
            return 2
        ctx.ids = {args.target}
    elif args.changed and args.target != "quick":
        print("verify: --changed takes no mode or check name", file=sys.stderr)
        return 2
    known = set(KINDS) | set(UIS) | VARIANT_NAMES | set(c.id for c in catalog)
    if ctx.only and not ctx.only <= known:
        print("verify: unknown name(s) %s; known: %s" % (", ".join(sorted(ctx.only - known)), ", ".join(sorted(known))), file=sys.stderr)
        return 2
    if args.list and args.changed:  # the mapping only, nothing runs
        return plan_changed(ctx, catalog, args.base) or 0
    if args.list:
        print("checks on this host (%s), build dir %s" % ("Windows" if IS_WINDOWS else "Linux", ctx.build_dir))
        print("  %-30s %-22s %s" % ("name", "runs in", "what"))
        for c in catalog:
            if ctx.only is None or ctx.only & c.names:
                print("  %-30s %-22s %s" % (c.id, TIER_WHERE[c.tier], c.desc))
        return 0
    if args.changed:
        status = plan_changed(ctx, catalog, args.base)
        if status is not None:
            return status
    plan = select_checks(ctx, catalog)
    if not plan:
        print("verify: --only selects no check of the %s mode on this host (see --list)" % ctx.label, file=sys.stderr)
        return 2
    has_full = any(c.tier == "full" for c in plan)
    if has_full and not IS_WINDOWS:
        preflight_full()
    reexec_with_private_x11_dir(argv)
    if any(c.uses_build for c in plan) and not any(c.id == "build" for c in plan):
        plan.insert(0, catalog[0])  # the checks that run a binary need the build
    if IS_WINDOWS:
        plan = plan_winui_build(plan, catalog)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143)) if hasattr(signal, "SIGTERM") else None

    ctx.build_dir.mkdir(parents=True, exist_ok=True)
    xvfb = Xvfb()
    if not IS_WINDOWS and shutil.which("Xvfb"):
        try:
            xvfb.start(ctx.log("xvfb"))
        except (RuntimeError, OSError) as e:
            if has_full:
                print("verify full: %s" % e)
                return 2
            # not silent: the checks that open a window then fail with "cannot open the display"
            print("verify: no private X display: %s" % e, file=sys.stderr)
    ctx.started = time.time()
    try:
        for c in plan:
            ctx.step_start = time.time()
            if c.uses_build and ctx.build_ok is False:
                ctx.skip(c.label, "the build failed")
                continue
            if needs_winui(c) and ctx.winui_build is not None and ctx.winui_build[0] != 0:
                # a missing executable after a failed build is a failure with the build error, never a SKIP
                ctx.fail(c.label, "the build of %s failed (exit %d): %s (log: %s)" % (
                    WINUI_EXE.name, ctx.winui_build[0], winui_build_error(ctx.winui_build[1]), ctx.winui_build[1]))
                continue
            try:
                c.fn(ctx)
            except Exception:  # one broken step must not hide the others
                ctx.fail(c.label, "internal error: " + traceback.format_exc().strip().splitlines()[-1])
    finally:
        xvfb.stop()
    if ctx.shots:
        print("screenshots (candidates, not committed; do not copy them into the repository):")
        for p in ctx.shots:
            print("  " + str(p))
    print("%s: %d passed, %d failed%s in %.1f s" % (ctx.label, ctx.passed, ctx.failed,
                                                  ", %d skipped" % ctx.skipped if ctx.skipped else "", time.time() - ctx.started))
    return 1 if ctx.failed else 0


if __name__ == "__main__":
    sys.exit(main())
