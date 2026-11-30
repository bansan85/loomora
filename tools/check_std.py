#!/usr/bin/env python
"""Check that the Loomora backend is strict C++11 behind a clean C API (spike S6, research R1/R2).

Usage: python tools/check_std.py [--build-dir DIR] [--keep] [-v] [--jobs N]

--jobs N runs the independent compiles of a step (one per source file) N at a time, in a thread
pool; the results are reported in source order. Default: the CPU count. --jobs 1 runs them one by one.
The compilers' temporary files go to a tmp folder of the build directory (TMPDIR), not to /tmp.

For every GCC and Clang found on the host (g++, clang++, clang++-NN; --compilers gcc or clang limits it), it:
  1. compiles every core/src/**/*.cpp (the format code included) and the Clipper2 port with -std=c++11 -pedantic-errors -Wall -Wextra -Werror;
  2. compiles core/include/loomora.h (and loomora_project.h, which it includes) as C89 (-std=c89 -pedantic-errors) and as C++98;
  3. builds a shared library with -fvisibility=hidden plus the export list of core/loomora.map
     (core/loomora.exp on macOS; hidden visibility alone does not hide the std templates) and
     fails if `nm -D --defined-only` shows any exported symbol that is not a loomora_* C function,
     any exported loomora_* function that no header declares with LOOMORA_API, or if one declared
     is missing (the vendored zlib is compiled and linked in, as in the real library) (ELF and Mach-O hosts; also
     checked with the C++ runtime linked statically, as on the platforms where it is needed);
  4. builds and runs core/tests/boundary_check.cpp, which makes every allocation fail in turn
     and checks that no exception escapes any loomora_* function;
  5. once, for no compiler: checks that the sources of every UI under ui/ reach the backend only
     through the public C API (they include loomora.h and no header of core/src), so the backend
     stays C++11 whatever the standard of a UI (C++11 for the Legacy ones, up to C++17 for the
     Modern ones) and no C++ type or exception crosses the boundary.

cli/loomora (the host command `loomora validate`, T077) is not scanned by any step: it is a host
program built with the host's compiler as C++11 by its own CMake target; it uses the public C API
and, for its hidden --set-limit option, core/src/format/limits.hpp through the static library, so
it adds no symbol to the shared library whose exports step 3 lists.

A compiler that is absent is skipped with a message; the tool fails if neither GCC nor Clang
exists, and also if no strict C++11 check could be run at all. A compiler whose standard
library cannot be used with -std=c++11 (clang on Windows uses the MSVC STL, which needs
C++14) is reported as SKIPPED for the C++11 steps: that is a gap, never a pass.

Exit status: 0 when nothing failed and at least one strict C++11 check ran, 1 otherwise.
"""
import argparse
import glob
import os
import re
import shutil
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import common

# The Clipper2 C++11 port (third_party/clipper2, the three library sources of cmake/loomora_clipper2.cmake)
# and nanoflann (headers only) are used by the backend (core/src/path/): they are vendored, so SYSTEM includes.
CLIPPER2_INC = common.ROOT / "third_party" / "clipper2" / "CPP" / "Clipper2Lib" / "include"
CLIPPER2_SRC = common.ROOT / "third_party" / "clipper2" / "CPP" / "Clipper2Lib" / "src"
CLIPPER2_SOURCES = [str(CLIPPER2_SRC / n) for n in ("clipper.engine.cpp", "clipper.offset.cpp", "clipper.rectclip.cpp")]
NANOFLANN_DIR = common.ROOT / "third_party" / "nanoflann" / "include"
# Every backend source, at any depth: src/*.cpp, src/format/**.cpp (the .loomora format), and the Clipper2 port.
SOURCES = sorted(str(p) for p in (common.CORE / "src").rglob("*.cpp")) + CLIPPER2_SOURCES
HEADER = common.CORE / "include" / "loomora.h"
# loomora.h includes the other loomora*.h headers: the public C API is the functions of all of them.
HEADERS = sorted((common.CORE / "include").glob("loomora*.h"))
# Vendored C library of the format (compiled once per compiler, see compile_zlib) and RapidJSON.
ZLIB_DIR = common.ROOT / "third_party" / "zlib"
RAPIDJSON_DIR = common.ROOT / "third_party" / "rapidjson" / "include"
TRIANGLE_DIR = common.ROOT / "third_party" / "triangle"
# The submodule is the whole upstream tree: only the sources built by cmake/loomora_zlib.cmake count.
ZLIB_SOURCES = ("adler32.c", "compress.c", "crc32.c", "deflate.c", "inflate.c", "inffast.c", "inftrees.c", "trees.c", "zutil.c")
# Include paths of the backend sources: "loomora.h", "format/...", "internal/..."; vendored
# directories are SYSTEM so the strict flags never apply to them.
INCLUDES = ["-I" + str(common.CORE / "include"), "-I" + str(common.CORE / "src"),
            "-isystem", str(RAPIDJSON_DIR), "-isystem", str(ZLIB_DIR), "-isystem", str(TRIANGLE_DIR),
            "-isystem", str(CLIPPER2_INC), "-isystem", str(NANOFLANN_DIR)]
BOUNDARY = common.CORE / "tests" / "boundary_check.cpp"
STRICT = ["-std=c++11", "-pedantic-errors", "-Wall", "-Wextra", "-Werror"]
# Compile flags of the shared library's objects (the export list is applied when it is linked).
LIBRARY_FLAGS = ["-fPIC", "-fvisibility=hidden", "-fvisibility-inlines-hidden", "-DLOOMORA_BUILD_SHARED_LIB"]
EXE = ".exe" if os.name == "nt" else ""

# Symbols that some linkers add to a shared object; none of them is C++ or loomora's.
LINKER_SYMBOLS = frozenset(["_init", "_fini", "_edata", "_end", "__bss_start"])


class Result(object):
    """Collects OK / FAIL / SKIP lines per compiler."""

    def __init__(self):
        self.failures = 0
        self.strict_runs = 0
        self.lines = []

    def ok(self, tag, msg):
        self.lines.append(("OK", tag, msg))
        print("  [ ok ] %s" % msg)

    def fail(self, tag, msg, detail=""):
        self.failures += 1
        self.lines.append(("FAIL", tag, msg))
        print("  [FAIL] %s" % msg)
        if detail:
            for line in detail.strip().splitlines()[:25]:
                print("         " + line)

    def skip(self, tag, msg):
        self.lines.append(("SKIP", tag, msg))
        print("  [skip] %s" % msg)


def sh(cmd, cwd=None):
    """Run a command, return (returncode, combined output)."""
    try:
        p = subprocess.run([str(c) for c in cmd], cwd=cwd, stdout=subprocess.PIPE,
                           stderr=subprocess.STDOUT, universal_newlines=True,
                           encoding="utf-8", errors="replace")
    except OSError as e:
        return 127, str(e)
    return p.returncode, p.stdout


def run_commands(cmds, jobs):
    """Yield sh(cmd) for each command, in the order of cmds.

    jobs <= 1: each command runs when its result is asked for, so a caller that stops early runs no
    further command. jobs > 1: the commands run concurrently in a thread pool, and a caller that stops
    early cancels the commands not started yet. The caller only reads the results, on its own thread."""
    if jobs <= 1:
        for cmd in cmds:
            yield sh(cmd)
        return
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        futures = [pool.submit(sh, cmd) for cmd in cmds]
        try:
            for future in futures:
                yield future.result()
        finally:
            for future in futures:
                future.cancel()


def version_of(exe):
    rc, out = sh([exe, "--version"])
    return out.splitlines()[0].strip() if rc == 0 and out else "unknown version"


def find_compilers(families=("gcc", "clang")):
    """Return [(family, cxx, cc)] for the GCC and Clang drivers found on PATH, of the families asked for."""
    found = []
    gxx = shutil.which("g++") if "gcc" in families else None
    if gxx:
        found.append(("gcc", gxx, shutil.which("gcc")))
    if "clang" not in families:
        return found
    # clang++ or the highest clang++-NN (Debian/Ubuntu install only the versioned names).
    clang = shutil.which("clang++")
    cc = shutil.which("clang")
    if not clang:
        best = None
        for d in os.environ.get("PATH", "").split(os.pathsep):
            for p in glob.glob(os.path.join(d, "clang++-[0-9]*")):
                m = re.search(r"clang\+\+-(\d+)$", p)
                if m and (best is None or int(m.group(1)) > best[0]):
                    best = (int(m.group(1)), p)
        if best:
            clang = best[1]
            cc = shutil.which("clang-%d" % best[0]) or shutil.which("clang")
    if clang:
        found.append(("clang", clang, cc))
    return found


UI_DIR = common.ROOT / "ui"
UI_SOURCE_SUFFIXES = (".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx")
INCLUDE_RE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.MULTILINE)


def check_ui_uses_c_api_only(res):
    """Step 5: no source under ui/ includes a backend-internal header (core/src, including its
    internal/ folder): the public header core/include/loomora.h is the only way in."""
    internal = set()
    for folder in (common.CORE / "src", common.CORE / "src" / "internal"):
        if folder.is_dir():
            internal.update(p.name for p in folder.rglob("*") if p.suffix in UI_SOURCE_SUFFIXES)
    checked, bad = [], []
    for path in sorted(UI_DIR.rglob("*")):
        if path.suffix not in UI_SOURCE_SUFFIXES or not path.is_file():
            continue
        checked.append(path)
        text = path.read_text(encoding="utf-8", errors="replace")
        for quote, name in INCLUDE_RE.findall(text):
            norm = name.replace("\\", "/")
            if norm == "loomora.h" or (path.parent / norm).is_file():
                continue  # the public header, or a header of the UI itself
            if "core/src" in norm or "core/internal" in norm or Path(norm).name in internal:
                bad.append("%s includes %s, a backend-internal header"
                           % (path.relative_to(common.ROOT).as_posix(), name))
    if bad:
        res.fail("ui", "UI sources reach into the backend internals", "\n".join(bad))
    else:
        res.ok("ui", "%d UI source files include no backend-internal header (only the C API of "
                     "loomora.h)" % len(checked))


def exported_functions():
    """The loomora_* functions declared with LOOMORA_API in the public headers."""
    names = []
    for header in HEADERS:
        text = header.read_text(encoding="utf-8")
        names += re.findall(r"LOOMORA_API\s+[^;()]*?\b(loomora_[a-z0-9_]+)\s*\(", text)
    if not names:
        sys.exit("check_std: no LOOMORA_API declaration found in loomora.h")
    return sorted(set(names))


def defined_symbols(nm, lib):
    """Names exported by a shared object, or None if the format is not supported."""
    if sys.platform.startswith("darwin"):
        rc, out = sh([nm, "-gU", lib])
        strip = True
    elif os.name == "nt":
        return None
    else:
        rc, out = sh([nm, "-D", "--defined-only", lib])
        strip = False
    if rc != 0:
        return None
    names = []
    for line in out.splitlines():
        parts = line.split()
        if len(parts) >= 2:  # "address type name" (ELF) / "address type name" (Mach-O)
            n = parts[-1]
            names.append(n[1:] if strip and n.startswith("_") else n)
    return names


def check_exports(names, expected):
    """Return a list of problems: unexpected exports, missing functions."""
    problems = []
    for n in names:
        if n in LINKER_SYMBOLS:
            continue
        if n not in expected:
            if n.startswith("loomora_"):
                problems.append("exported loomora_* function that no header declares with "
                                "LOOMORA_API: %s" % n)
            else:
                problems.append("exported but not a loomora_* C function: %s" % n)
    for n in expected:
        if n not in names:
            problems.append("declared in loomora.h / loomora_project.h but not exported: %s" % n)
    return problems


def compile_zlib(family, cxx, cc, work, res, jobs):
    """Compiles the ZLIB_SOURCES of third_party/zlib to position-independent objects; returns their paths, or None
    (and a FAIL) when one does not compile. The files compile up to jobs at a time; the first one that fails in
    source order is the one reported."""
    objs = []
    zdir = work / "zlib"
    zdir.mkdir(parents=True, exist_ok=True)
    driver = [cc] if cc else [cxx, "-x", "c"]
    srcs = [ZLIB_DIR / n for n in ZLIB_SOURCES]
    targets = [zdir / (src.stem + ".o") for src in srcs]
    cmds = [driver + ["-w", "-O1", "-fPIC", "-c", "-I", str(ZLIB_DIR), "-o", obj, src]
            for src, obj in zip(srcs, targets)]
    for src, obj, (rc, out) in zip(srcs, targets, run_commands(cmds, jobs)):
        if rc != 0:
            res.fail(family, "vendored zlib: %s does not compile" % src.name, out)
            return None
        objs.append(str(obj))
    return objs


def compile_triangle(family, cxx, cc, work, res):
    """Compiles third_party/triangle/triangle.c with the defines and the C90 standard of core/CMakeLists.txt;
    returns [its object], or None (and a FAIL) when it does not compile."""
    tdir = work / "triangle"
    tdir.mkdir(parents=True, exist_ok=True)
    obj = tdir / "triangle.o"
    driver = [cc] if cc else [cxx, "-x", "c"]
    rc, out = sh(driver + ["-std=c90", "-pedantic", "-Wall", "-Wextra", "-ffp-contract=off", "-O1", "-fPIC",
                           "-DTRILIBRARY", "-DANSI_DECLARATORS", "-DNO_TIMER", "-DEXTERNAL_TEST",
                           "-c", "-I", str(TRIANGLE_DIR), "-o", obj, TRIANGLE_DIR / "triangle.c"])
    if rc != 0:
        res.fail(family, "vendored Triangle: triangle.c does not compile", out)
        return None
    return [str(obj)]


def compile_objects(cxx, objdir, sources, flags, jobs):
    """Compiles each of sources to its own object in objdir, with flags, up to jobs at a time. Returns
    (objects, None), or (None, (rc, out)) for the first source, in source order, that does not compile: its
    output names the file, as the one-command build did."""
    objdir.mkdir(parents=True, exist_ok=True)
    targets = [objdir / ("%03d_%s.o" % (index, Path(src).stem)) for index, src in enumerate(sources)]
    cmds = [[cxx] + flags + ["-c", "-o", obj, src] for src, obj in zip(sources, targets)]
    objects = []
    for obj, (rc, out) in zip(targets, run_commands(cmds, jobs)):
        if rc != 0:
            return None, (rc, out)
        objects.append(str(obj))
    return objects, None


def compile_library_objects(cxx, objdir, jobs):
    """Step 3: the sources of SOURCES with the flags of the shared library (see compile_objects)."""
    return compile_objects(cxx, objdir, SOURCES, STRICT + LIBRARY_FLAGS + INCLUDES, jobs)


def check_compiler(family, cxx, cc, work, res, verbose, jobs):
    tag = family
    print("\n%s: %s (%s)" % (family, version_of(cxx), cxx))
    work.mkdir(parents=True, exist_ok=True)

    # --- 1. strict C++11 on every source ---------------------------------------------------
    probe = work / "stl_probe.cpp"
    probe.write_text("#include <string>\n#include <new>\n#include <algorithm>\nint main() { return 0; }\n")
    rc, out = sh([cxx, "-std=c++11", "-fsyntax-only", probe])
    strict = rc == 0
    if not strict:
        res.skip(tag, "strict C++11 not available: the standard library of this toolchain does "
                      "not accept -std=c++11 (steps 1, 3 and 4 skipped)")
        first = [l for l in out.splitlines() if "error" in l][:1]
        if verbose and first:
            print("         " + first[0])
    else:
        bad = 0
        cmds = [[cxx] + STRICT + INCLUDES + ["-fsyntax-only", src] for src in SOURCES]
        for src, (rc, out) in zip(SOURCES, run_commands(cmds, jobs)):
            if rc != 0:
                bad += 1
                res.fail(tag, "%s: %s does not compile with %s" % (family, Path(src).name, " ".join(STRICT)), out)
        if not bad:
            res.ok(tag, "%d sources compile with %s" % (len(SOURCES), " ".join(STRICT)))
            res.strict_runs += 1

    # --- 2. the header as C89 and C++98 ----------------------------------------------------
    tu_c = work / "header_c89.c"
    tu_c.write_text('#include "loomora.h"\n'
                    "int main(void) {\n"
                    "  unsigned char b[16];\n"
                    "  return (int)loomora_abi_version() + loomora_greet(\"a\", 1, b, 16) +\n"
                    "         loomora_is_eol(LOOMORA_FAMILY_LINUX, 5, 4) +\n"
                    "         (loomora_eol_warning() == 0) + (loomora_build_compiler() == 0) +\n"
                    "         (int)loomora_probe_record(\"p\", LOOMORA_UI_LEGACY, LOOMORA_CORE_NATIVE,\n"
                    "                                   \"a\", \"b\", 1, 1, -1, 0, \"\", \"t\", b, 16) +\n"
                    "         (int)loomora_format_version(0, 0) +\n"
                    "         (int)loomora_format_limit(LOOMORA_LIMIT_BOMB_RATIO) +\n"
                    "         loomora_uuid4_from_random(b, (char *)b) +\n"
                    "         loomora_project_open_path(0, 0, 0, 0, 0) + (int)loomora_report_count(0) +\n"
                    "         (int)loomora_project_count(0, LOOMORA_KIND_FRAME);\n"
                    "}\n")
    tu_cpp = work / "header_cpp98.cpp"
    tu_cpp.write_text(tu_c.read_text().replace("(void)", "()"))
    inc = "-I" + str(common.CORE / "include")
    if cc:
        flags = ["-std=c89", "-pedantic-errors", "-Wall", "-Wextra", "-Werror", "-fsyntax-only", inc]
        rc, out = sh([cc] + flags + [tu_c])
        if rc == 0:
            res.ok(tag, "loomora.h compiles as C89 (%s)" % Path(cc).name)
        else:
            res.fail(tag, "loomora.h does not compile as C89 with %s" % Path(cc).name, out)
    else:
        res.skip(tag, "no C compiler next to %s: C89 check of loomora.h skipped" % Path(cxx).name)
    rc, out = sh([cxx, "-std=c++98", "-pedantic-errors", "-Wall", "-Wextra", "-Werror",
                  "-fsyntax-only", inc, tu_cpp])
    if rc == 0:
        res.ok(tag, "loomora.h compiles as C++98")
    else:
        res.fail(tag, "loomora.h does not compile as C++98", out)

    if not strict:
        return

    # The vendored zlib (a C library, no warning flags) is compiled once and linked below, as the
    # real library links loomora_zlib.
    zlib_objects = compile_zlib(family, cxx, cc, work, res, jobs)
    if zlib_objects is None:
        return
    # Triangle (the placement's Delaunay refinement) is compiled once and linked into boundary_check.
    triangle_objects = compile_triangle(family, cxx, cc, work, res)
    if triangle_objects is None:
        return

    # --- 3. shared library: only loomora_* exported -----------------------------------------
    nm = shutil.which("nm") or shutil.which("llvm-nm")
    if os.name == "nt" or not nm:
        res.skip(tag, "export check skipped (%s)" % ("Windows DLL exports are not inspected by nm"
                                                    if os.name == "nt" else "nm not found"))
    else:
        expected = exported_functions()
        suffix = ".dylib" if sys.platform.startswith("darwin") else ".so"
        # -fvisibility=hidden alone leaves the std templates exported (libstdc++ marks
        # namespace std as default visibility), so the export list is enforced at link time.
        if sys.platform.startswith("darwin"):
            exports = ["-Wl,-exported_symbols_list," + str(common.CORE / "loomora.exp")]
        else:
            exports = ["-Wl,--version-script=" + str(common.CORE / "loomora.map")]
        variants = [("dynamic C++ runtime", exports, "libloomora" + suffix)]
        if not sys.platform.startswith("darwin"):
            variants.append(("static C++ runtime", exports + ["-static-libstdc++", "-static-libgcc"],
                             "libloomora_static_rt" + suffix))
        # The sources are compiled once, in parallel, and both variants link the same objects: only the
        # link (the export list, the C++ runtime) differs between them.
        lib_objects, compile_failure = compile_library_objects(cxx, work / "library_objects", jobs)
        for label, extra, name in variants:
            lib = work / name
            if compile_failure is not None:
                rc, out = compile_failure
            else:
                rc, out = sh([cxx, "-shared", "-o", lib] + extra + lib_objects + zlib_objects)
            if rc != 0:
                if extra and ("cannot find" in out or "relocation" in out):
                    res.skip(tag, "shared library with %s could not be linked here "
                                  "(static libstdc++ unusable in a shared object)" % label)
                else:
                    res.fail(tag, "shared library (%s) does not build" % label, out)
                continue
            names = defined_symbols(nm, lib)
            if names is None:
                res.skip(tag, "nm could not read %s" % name)
                continue
            problems = check_exports(names, expected)
            shown = sorted(n for n in names if n not in LINKER_SYMBOLS)
            if problems:
                res.fail(tag, "exports of the shared library (%s)" % label, "\n".join(problems))
            else:
                res.ok(tag, "shared library (%s) exports exactly the %d loomora_* functions: %s"
                       % (label, len(shown), ", ".join(shown)))
            if verbose:
                print("         nm: " + " ".join(sorted(names)))

    # --- 4. no exception escapes the C boundary ---------------------------------------------
    exe = work / ("boundary_check" + EXE)
    # The test and the sources are compiled one by one, up to jobs at a time, then linked: one driver call
    # over all of them would compile them one after another.
    objects, failure = compile_objects(cxx, work / "boundary_objects", [str(BOUNDARY)] + SOURCES,
                                       STRICT + INCLUDES, jobs)
    if failure is not None:
        rc, out = failure
    else:
        rc, out = sh([cxx] + STRICT + ["-o", exe] + objects + zlib_objects + triangle_objects)
    if rc != 0:
        res.fail(tag, "boundary_check does not build", out)
    else:
        rc, out = sh([exe])
        if rc == 0:
            last = out.strip().splitlines()[-1] if out.strip() else ""
            res.ok(tag, "no exception escapes the C API under allocation failure (%s)" % last)
            if verbose:
                print(out)
        else:
            res.fail(tag, "an exception escaped the C API, or boundary_check failed", out)


def positive_int(text):
    """argparse type: an integer of at least 1."""
    try:
        value = int(text)
    except ValueError:
        raise argparse.ArgumentTypeError("not an integer: %r" % text)
    if value < 1:
        raise argparse.ArgumentTypeError("must be at least 1: %r" % text)
    return value


def main():
    common.setup_utf8_output()
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--build-dir", help="working directory (default: a temporary one)")
    ap.add_argument("--keep", action="store_true", help="keep the working directory")
    ap.add_argument("-v", "--verbose", action="store_true")
    ap.add_argument("--jobs", type=positive_int, default=os.cpu_count() or 4,
                    help="independent compiles run at a time (default: %(default)s; 1 = sequential)")
    ap.add_argument("--compilers", default="gcc,clang",
                    help="comma-separated families to check: gcc, clang (default: both found on PATH)")
    args = ap.parse_args()
    families = [f.strip() for f in args.compilers.split(",") if f.strip()]
    if not families or any(f not in ("gcc", "clang") for f in families):
        ap.error("--compilers takes gcc and/or clang")

    compilers = find_compilers(families)
    if not compilers:
        print("check_std: no compiler of --compilers (%s) found on PATH: cannot check" % args.compilers,
              file=sys.stderr)
        return 1
    for fam in families:
        if not any(c[0] == fam for c in compilers):
            print("note: %s not found on PATH, skipped" % ("g++" if fam == "gcc" else "clang++"))

    base = Path(args.build_dir) if args.build_dir else Path(tempfile.mkdtemp(prefix="loomora_std_"))
    # gcc and clang write their temporary files (the .s of each compile) to TMPDIR: keep them in the build
    # directory, and set it before any child process starts (they inherit the environment).
    tmp = base / "tmp"
    tmp.mkdir(parents=True, exist_ok=True)
    os.environ["TMPDIR"] = str(tmp.resolve())
    res = Result()
    print("\nui: the C API is the only way into the backend")
    check_ui_uses_c_api_only(res)
    try:
        for family, cxx, cc in compilers:
            check_compiler(family, cxx, cc, base / family, res, args.verbose, args.jobs)
    finally:
        if not args.keep and not args.build_dir:
            shutil.rmtree(str(base), ignore_errors=True)

    print("\nSummary: %d failure(s), %d compiler(s) with a strict C++11 compile check, %d skipped step(s)"
          % (res.failures, res.strict_runs, sum(1 for l in res.lines if l[0] == "SKIP")))
    if res.strict_runs == 0:
        print("check_std: no strict C++11 check could run on this host (see the skipped steps)",
              file=sys.stderr)
        return 1
    return 1 if res.failures else 0


if __name__ == "__main__":
    sys.exit(main())
