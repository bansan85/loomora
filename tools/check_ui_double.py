#!/usr/bin/env python
"""Check that a Windows modern build holds, or does not hold, the UI test double (spec 004, T101).

The test double (the lossy double of the UI battery, the fallback switches of Services/) lives under
`#if LOOMORA_UI_TEST_DOUBLE` and is compiled only by `python tools/build.py windows modern --ui-test-double`
(MSBuild property LoomoraUiTestDouble=true). A default or published build must never contain it. This script reads the
managed assembly (and the executable) of a build folder and looks for the names and strings only the double has: the
class `LossyDouble`, the option `--lossy` and the test switches. Strings are looked for in UTF-8 (metadata) and in
UTF-16LE (the user string heap of a .NET assembly).

Usage:
  python tools/check_ui_double.py [FOLDER ...]            the default build: every folder must hold no double
  python tools/check_ui_double.py --expect-double FOLDER  the test-double build: the folder must hold the double
  Without FOLDER: every published folder build/windows-modern/<target>-<arch>/ of the repository (or of
  $LOOMORA_BUILD_DIR), and the same files inside the archives out/windows-modern/*.zip.

Exit status: 0 the expectation holds (no double in the default build, or the double in the double build), 1 it does
not (the lines say which marker was found where, or missing), 2 usage error, nothing to check, or a folder without
Loomora.WinUI.dll (a build that does not exist is never reported as clean).

As a module: `markers_in(data)` returns the markers found in the bytes of a file; `check_folder(folder)` returns
the list of problems of a default build folder (empty when it is clean).
"""
import argparse
import glob
import os
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# What only the test double contains. LossyDouble is the class; --lossy its option; the others are the switches of
# the fallback and engine scenarios (Services/Pictures.cs, Services/Printing.cs, Session/PathComputationSession.cs)
# and the symbol itself.
MARKERS = ("LossyDouble", "--lossy", "LOSSY-DOUBLE-ERROR", "LOOMORA_UI_TEST_DOUBLE",
           "LOOMORA_TEST_NO_WEBP", "LOOMORA_TEST_NO_PDF_HANDLER", "LOOMORA_TEST_GPU_MEMORY_BYTES")

# The files of a published folder that carry the application's own code.
ASSEMBLY = "Loomora.WinUI.dll"
FILES = (ASSEMBLY, "Loomora.WinUI.exe")


def markers_in(data):
    """The markers found in `data` (bytes), as UTF-8 or UTF-16LE text."""
    found = []
    for marker in MARKERS:
        if marker.encode("utf-8") in data or marker.encode("utf-16-le") in data:
            found.append(marker)
    return found


def check_folder(folder):
    """The problems of a default build folder: [] when it holds no double, else one text per finding. A folder
    without the assembly is a problem too (nothing was checked)."""
    problems = []
    assembly = os.path.join(folder, ASSEMBLY)
    if not os.path.isfile(assembly):
        return ["%s: no %s (the build does not exist, nothing was checked)" % (folder, ASSEMBLY)]
    for name in FILES:
        path = os.path.join(folder, name)
        if os.path.isfile(path):
            with open(path, "rb") as f:
                for marker in markers_in(f.read()):
                    problems.append("%s: contains %s" % (path, marker))
    return problems


def check_archive(archive):
    problems = []
    with zipfile.ZipFile(archive) as z:
        names = z.namelist()
        if ASSEMBLY not in names:
            return ["%s: no %s inside" % (archive, ASSEMBLY)]
        for name in FILES:
            if name in names:
                for marker in markers_in(z.read(name)):
                    problems.append("%s!%s: contains %s" % (archive, name, marker))
    return problems


def default_targets():
    build = os.environ.get("LOOMORA_BUILD_DIR") or os.path.join(ROOT, "build")
    folders = sorted(p for p in glob.glob(os.path.join(build, "windows-modern", "*-*"))
                     if os.path.isfile(os.path.join(p, ASSEMBLY)))
    archives = sorted(glob.glob(os.path.join(ROOT, "out", "windows-modern", "*.zip")))
    return folders, archives


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Check that a Windows modern build holds (or not) the UI test double.")
    parser.add_argument("folders", nargs="*", metavar="FOLDER", help="published folder(s) to check")
    parser.add_argument("--expect-double", action="store_true",
                        help="the folder is the test-double build: it must hold the double")
    args = parser.parse_args(argv)

    archives = []
    folders = args.folders
    if not folders:
        if args.expect_double:
            parser.error("--expect-double needs the folder of the test-double build")
        folders, archives = default_targets()
    if not folders and not archives:
        print("check_ui_double: no build folder to check (python tools/build.py windows modern builds it)",
              file=sys.stderr)
        return 2

    status = 0
    for folder in folders:
        if args.expect_double:
            assembly = os.path.join(folder, ASSEMBLY)
            if not os.path.isfile(assembly):
                print("check_ui_double: %s: no %s" % (folder, ASSEMBLY), file=sys.stderr)
                return 2
            with open(assembly, "rb") as f:
                found = markers_in(f.read())
            missing = [m for m in ("LossyDouble", "--lossy") if m not in found]
            if missing:
                print("FAIL %s: the test double is missing (%s not found)" % (folder, ", ".join(missing)))
                status = max(status, 1)
            else:
                print("ok   %s holds the test double (%s)" % (folder, ", ".join(found)))
            continue
        problems = check_folder(folder)
        if problems and not os.path.isfile(os.path.join(folder, ASSEMBLY)):
            print("check_ui_double: " + problems[0], file=sys.stderr)
            return 2
        for line in problems:
            print("FAIL " + line)
        if problems:
            status = max(status, 1)
        else:
            print("ok   %s holds no test double" % folder)
    for archive in archives:
        problems = check_archive(archive)
        for line in problems:
            print("FAIL " + line)
        if problems:
            status = max(status, 1)
        else:
            print("ok   %s holds no test double" % archive)
    return status


if __name__ == "__main__":
    sys.exit(main())
