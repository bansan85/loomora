#!/usr/bin/env python
"""Run the UI test scenarios of tests/ui/scenarios/ against a built Loomora UI (spec 004).

Usage:
  python tools/run_ui_tests.py [--scenarios-dir DIR] [--exe PATH] [--timeout S] [--log-dir DIR]
                               [SCENARIO ...]

  SCENARIO   name of a scenario file (without its extension) of the scenarios folder; with none
             given, every *.json scenario of the folder is run, in name order
  --scenarios-dir DIR  the scenarios folder (default: tests/ui/scenarios of the repository)
  --exe PATH        the UI executable that runs the scenarios in test mode
                    (default: build/windows-modern/net10-x64/Loomora.WinUI.exe)
  --timeout S       seconds allowed to one scenario (default 60)
  --fixtures DIR    the folder of the fixtures the scenarios list in "files" (default: tests/ui/fixtures)
  --log-dir DIR     where the logs go (default: build/windows-modern/ui-tests): per scenario
                    <name>.log (standard output and standard error of the run), <name>.report.txt
                    (the report file written by the executable) and <name>/work (its work directory)

For each scenario the executable is started as
  Loomora.WinUI.exe --ui-test <scenario.json> --workdir <log-dir>/<name>/work --report <log-dir>/<name>.report.txt
                    --repo <repository> --fixtures <fixtures>
and its result lines are printed as they are (contracts/ui-test-mode.md):
  PASS <scenario>/<step> <what was checked>
  FAIL <scenario>/<step> <kind>.<field>: expected <x>, read <y>
  SKIP <scenario>/<step> <reason>
  summary: <n> checks, <p> passed, <f> failed, <s> skipped
When a scenario lists a fixture (`files`) that the fixtures folder lacks, python tools/gen_ui_scenarios.py
--fixtures <folder> --refgen <loomora_refgen of the build> writes them first (not committed).
The work directory is emptied first (each run starts from nothing), and so is the private
application data folder the program keeps next to it (<log-dir>/<name>/work-appdata).
A scenario that could not be run properly adds a line of its own: a FAIL line when the program
timed out, crashed or contradicted itself, a SKIP line when it reported no desktop.

Exit status (the worst of the scenarios, a failure being worse than a skip): 0 when every scenario
passed (skips inside a scenario are allowed and counted by the executable), 1 on any failed check,
timeout or crash, 2 on a usage error, when the executable is missing, when there is no scenario to
run, or when a scenario reported a skip or an error (no interactive desktop, unreadable scenario).
"""
import argparse
import glob
import json
import os
import shutil
import stat
import subprocess
import sys

REPOSITORY = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_SCENARIOS = os.path.join(REPOSITORY, "tests", "ui", "scenarios")
DEFAULT_FIXTURES = os.path.join(REPOSITORY, "tests", "ui", "fixtures")
DEFAULT_EXE = os.path.join(REPOSITORY, "build", "windows-modern", "net10-x64", "Loomora.WinUI.exe")
DEFAULT_LOG_DIR = os.path.join(REPOSITORY, "build", "windows-modern", "ui-tests")
FIXTURE_GENERATOR = os.path.join(REPOSITORY, "tools", "gen_ui_scenarios.py")

PASS, FAIL, SKIP = 0, 1, 2


def parse_args(argv=None):
    parser = argparse.ArgumentParser(
        prog="run_ui_tests.py",
        description="Run the UI test scenarios against a built Loomora UI.",
        epilog="Exit status: 0 all passed, 1 a check failed, 2 usage error, nothing to run or skipped.")
    parser.add_argument("scenarios", nargs="*", metavar="SCENARIO",
                        help="scenario name(s); default: every scenario of the folder")
    parser.add_argument("--scenarios-dir", dest="scenarios_dir", default=DEFAULT_SCENARIOS,
                        help="the scenarios folder (default: tests/ui/scenarios)")
    parser.add_argument("--exe", default=DEFAULT_EXE,
                        help="the UI executable that runs the scenarios in test mode")
    parser.add_argument("--timeout", type=int, default=60, help="seconds allowed to one scenario")
    parser.add_argument("--fixtures", default=DEFAULT_FIXTURES,
                        help="the fixtures folder of the scenarios' files (default: tests/ui/fixtures)")
    parser.add_argument("--log-dir", dest="log_dir", default=DEFAULT_LOG_DIR,
                        help="where the logs go (default: build/windows-modern/ui-tests)")
    return parser.parse_args(argv)


def find_scenarios(folder, names):
    """The (name, path) pairs to run, or an error text."""
    if not os.path.isdir(folder):
        return None, "the scenarios folder %s does not exist" % folder
    if names:
        found = []
        for name in names:
            path = os.path.join(folder, name + ".json")
            if not os.path.isfile(path):
                return None, "no scenario %s in %s" % (name, folder)
            found.append((name, path))
        return found, None
    found = [(os.path.splitext(f)[0], os.path.join(folder, f))
             for f in sorted(os.listdir(folder)) if f.endswith(".json")]
    return found, None


def fixtures_of(path):
    """The fixture paths (relative to the fixtures folder) the scenario lists in `files`."""
    try:
        with open(path, encoding="utf-8") as f:
            files = json.load(f).get("files", [])
    except (OSError, ValueError, AttributeError):
        return []  # an unreadable scenario is reported by the program itself
    return [item if isinstance(item, str) else item.get("from", "") for item in files
            if isinstance(item, (str, dict))]


def find_refgen():
    """The host program loomora_refgen of a build of this repository, or None."""
    found = glob.glob(os.path.join(REPOSITORY, "build", "**", "loomora_refgen.exe"), recursive=True)
    return sorted(found, key=os.path.getmtime)[-1] if found else None


def ensure_fixtures(scenarios, fixtures):
    """Writes the fixtures the scenarios need when any is missing (not committed, see
    tools/gen_ui_scenarios.py). Returns a warning text when they could not be written, else None."""
    missing = sorted({name for _, path in scenarios for name in fixtures_of(path)
                      if name and not os.path.isfile(os.path.join(fixtures, name))})
    if not missing:
        return None
    if not os.path.isfile(FIXTURE_GENERATOR):
        return "fixtures missing (%s) and %s does not exist" % (", ".join(missing[:3]), FIXTURE_GENERATOR)
    command = [sys.executable, FIXTURE_GENERATOR, "--fixtures", fixtures]
    refgen = find_refgen()
    if refgen:
        command += ["--refgen", refgen]
    done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if done.returncode != 0:
        return "gen_ui_scenarios.py --fixtures failed (status %d): %s" % (
            done.returncode, " / ".join(decode(done.stdout).strip().splitlines()[-1:]))
    return None


def remove_tree(folder):
    """rmtree that also removes read-only files (a fixture such as errors/readonly.loomora)."""
    def clear(function, path, _):
        try:
            os.chmod(path, stat.S_IWRITE)
            function(path)
        except OSError:
            pass
    if sys.version_info >= (3, 12):
        shutil.rmtree(folder, onexc=clear)
    else:
        shutil.rmtree(folder, onerror=clear)


def decode(data):
    return data.decode("utf-8", errors="replace").replace("\r\n", "\n")


def result_lines(text):
    return [line for line in text.split("\n")
            if line.startswith(("PASS ", "FAIL ", "SKIP ", "summary: "))]


def run_scenario(exe, name, path, log_dir, timeout, fixtures=DEFAULT_FIXTURES):
    """Runs one scenario; returns (status, lines to print). The status is PASS, FAIL or SKIP."""
    work = os.path.join(log_dir, name, "work")
    report = os.path.join(log_dir, name + ".report.txt")
    log = os.path.join(log_dir, name + ".log")
    for folder in (work, work + "-appdata"):
        remove_tree(folder)  # a run starts from an empty work directory
    os.makedirs(work, exist_ok=True)
    if os.path.exists(report):
        os.remove(report)  # a stale report must not pass for this run
    command = [exe, "--ui-test", path, "--workdir", work, "--report", report,
               "--repo", REPOSITORY, "--fixtures", fixtures]
    extra = []
    try:
        done = subprocess.run(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=timeout)
        code, out, err = done.returncode, decode(done.stdout), decode(done.stderr)
    except subprocess.TimeoutExpired as e:
        code, out, err = None, decode(e.stdout or b""), decode(e.stderr or b"")
        extra.append("FAIL %s/timeout the scenario did not end within %d s" % (name, timeout))
    except OSError as e:
        code, out, err = None, "", str(e)
        extra.append("SKIP %s/launch cannot start %s: %s" % (name, exe, e))
    with open(log, "w", encoding="utf-8", newline="\n") as f:
        f.write("command: %s\nexit status: %s\n--- stdout ---\n%s--- stderr ---\n%s"
                % (" ".join(command), code, out, err))

    lines = result_lines(out)
    failed = any(line.startswith("FAIL ") for line in lines)
    skipped_run = any(line.startswith("SKIP ") and "/desktop " in line for line in lines)
    summary = any(line.startswith("summary: ") for line in lines)
    status = PASS
    if code is None:
        status = FAIL if extra and extra[0].startswith("FAIL ") else SKIP
    elif code == 0:
        if failed:
            extra.append("FAIL %s/exit the program exited 0 but printed a FAIL line" % name)
            status = FAIL
        elif not summary:
            extra.append("FAIL %s/exit the program exited 0 without a summary line" % name)
            status = FAIL
    elif code == 1:
        status = FAIL
        if not failed:
            extra.append("FAIL %s/exit the program exited 1 without a FAIL line (see %s)" % (name, log))
    elif code == 2:
        status = SKIP
        if not skipped_run:
            first = err.strip().split("\n")[0] if err.strip() else "no message"
            extra.append("SKIP %s/exit the program exited 2 (usage or error): %s" % (name, first))
    else:
        status = FAIL
        first = err.strip().split("\n")[0] if err.strip() else "no message"
        extra.append("FAIL %s/exit the program exited with status %d: %s" % (name, code, first))
    return status, lines + extra


def worst(statuses):
    """A failure is worse than a skip, a skip is worse than a pass."""
    if FAIL in statuses:
        return FAIL
    if SKIP in statuses:
        return SKIP
    return PASS


def main(argv=None):
    if hasattr(sys.stdout, "reconfigure"):  # result lines carry non-ASCII text (the matrix text cases)
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    args = parse_args(argv)
    if args.timeout <= 0:
        print("run_ui_tests: --timeout must be positive", file=sys.stderr)
        return 2
    scenarios, error = find_scenarios(args.scenarios_dir, args.scenarios)
    if error:
        print("run_ui_tests: " + error, file=sys.stderr)
        return 2
    if not scenarios:
        print("SKIP run_ui_tests: no scenario to run in %s" % args.scenarios_dir)
        return 2
    if not os.path.isfile(args.exe):
        print("SKIP run_ui_tests: the UI executable %s does not exist "
              "(python tools/build.py windows modern builds it)" % args.exe)
        return 2

    warning = ensure_fixtures(scenarios, args.fixtures)
    if warning:
        print("run_ui_tests: warning: " + warning, file=sys.stderr)
    statuses = []
    for name, path in scenarios:
        status, lines = run_scenario(args.exe, name, path, args.log_dir, args.timeout, args.fixtures)
        for line in lines:
            print(line)
        statuses.append(status)
    print("run_ui_tests: %d scenarios, %d passed, %d failed, %d skipped (logs in %s)"
          % (len(statuses), statuses.count(PASS), statuses.count(FAIL), statuses.count(SKIP),
             args.log_dir))
    return worst(statuses)


if __name__ == "__main__":
    sys.exit(main())
