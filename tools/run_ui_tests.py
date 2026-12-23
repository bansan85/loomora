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
  --timeout S       seconds allowed to one scenario (default 120); a scenario file with the key "timeout_s"
                    (seconds) runs with its own value instead (tests/ui/scenarios/open-valid.json)
  --fixtures DIR    the folder of the fixtures the scenarios list in "files" (default: tests/ui/fixtures)
  --double-exe PATH the executable of the test-double build (python tools/build.py windows modern --ui-test-double),
                    which runs the scenarios that need the double: the lossy-double scenario and the scenarios with
                    a "double_env" key (default: build/windows-modern-testdouble/net11-x64/Loomora.WinUI.exe)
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
A scenario file with the key "lossy_double" ({"scenario": <name>, "fields": [<kind.field>, ...]}, tests/ui/scenarios/
lossy-double.json, FR-043) is not run as it is: the named scenario is run once per field on the test-double
build with `--lossy <field>` (the double drops that field on every save), after one run of it as it is (the
baseline), and the line
  PASS lossy-double/<field> roundtrip-matrix failed and named the field
is printed when that run has a FAIL line, new compared with the baseline, that names the field, FAIL
lossy-double/<field> when it added no FAIL line, never named the field, or when the double could not drop the
field (a FAIL line with LOSSY-DOUBLE-ERROR). Without the
test-double executable the scenario is a SKIP line with the reason, never a pass. The list of fields is the one
place to extend when a field is added to the matrix scenarios.
A scenario file with the key "double_env" (an object of environment variables, tests/ui/scenarios/fallbacks.json) is
run on the test-double build with those variables set, because it needs a switch that only the double holds
(Services/Images.cs, Services/Printing.cs). Without the test-double executable it is a SKIP line with the reason.
A scenario file with the key "requires" ("gpu-engine", tests/ui/scenarios/string-engine-gpu-usable.json, spec 014 Q32)
runs only on a build that has the requirement: the loomora.dll next to --exe reports through loomora_path_gpu_info
whether it compiles the GPU engine. On a build without it the scenario is a SKIP line with the reason and is not
started. Another value is a FAIL line. The key is checked against --exe, as the scenario runs there.
When a scenario lists a fixture (`files`) that the fixtures folder lacks, python tools/gen_ui_scenarios.py
--fixtures <folder> --refgen <loomora_refgen of the build> --path-fixture <loomora_path_fixture of the build> writes
them first (not committed).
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
import ctypes
import glob
import json
import os
import re
import shutil
import stat
import subprocess
import sys

REPOSITORY = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_SCENARIOS = os.path.join(REPOSITORY, "tests", "ui", "scenarios")
DEFAULT_FIXTURES = os.path.join(REPOSITORY, "tests", "ui", "fixtures")
DEFAULT_EXE = os.path.join(REPOSITORY, "build", "windows-modern", "net10-x64", "Loomora.WinUI.exe")
DEFAULT_LOG_DIR = os.path.join(REPOSITORY, "build", "windows-modern", "ui-tests")
DEFAULT_DOUBLE_EXE = os.path.join(REPOSITORY, "build", "windows-modern-testdouble", "net11-x64", "Loomora.WinUI.exe")
LOSSY_ERROR_MARKER = "LOSSY-DOUBLE-ERROR"  # UiTest/LossyDouble.cs
FIXTURE_GENERATOR = os.path.join(REPOSITORY, "tools", "gen_ui_scenarios.py")
# The reason of the capability report of a build without the GPU engine (contracts/c-api-path-gpu.md, spec 009).
NO_GPU_ENGINE_REASON = "This build has no GPU engine."
GPU_ENGINE_REQUIREMENT = "gpu-engine"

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
    parser.add_argument("--double-exe", dest="double_exe", default=DEFAULT_DOUBLE_EXE,
                        help="the executable of the test-double build, for the lossy-double scenario")
    parser.add_argument("--timeout", type=int, default=120, help="seconds allowed to one scenario")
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


def find_host_program(name):
    """The host program `name` (loomora_refgen, loomora_path_fixture) of a build of this repository, or None."""
    found = glob.glob(os.path.join(REPOSITORY, "build", "**", name + ".exe"), recursive=True)
    return sorted(found, key=os.path.getmtime)[-1] if found else None


def find_refgen():
    """The host program loomora_refgen of a build of this repository, or None."""
    return find_host_program("loomora_refgen")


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
    path_fixture = find_host_program("loomora_path_fixture")
    if path_fixture:
        command += ["--path-fixture", path_fixture]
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


def run_with_timeout(command, timeout, env=None):
    """subprocess.run with a timeout that ends the whole process tree: the executable starts the application as a
    child that holds the output pipes, so killing the executable alone would leave this call waiting for it."""
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
    try:
        out, err = process.communicate(timeout=timeout)
    except subprocess.TimeoutExpired:
        if os.name == "nt":
            subprocess.run(["taskkill", "/F", "/T", "/PID", str(process.pid)],
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        else:
            process.kill()
        out, err = process.communicate()
        raise subprocess.TimeoutExpired(command, timeout, output=out, stderr=err)
    return subprocess.CompletedProcess(command, process.returncode, out, err)


def scenario_timeout(path, default):
    """Seconds allowed to the scenario at path: its "timeout_s" key when it has one, else default."""
    with open(path, encoding="utf-8") as handle:
        seconds = json.load(handle).get("timeout_s", default)
    if isinstance(seconds, bool) or not isinstance(seconds, int) or seconds <= 0:
        raise ValueError("%s: timeout_s must be a positive whole number of seconds" % path)
    return seconds


def run_scenario(exe, name, path, log_dir, timeout, fixtures=DEFAULT_FIXTURES, extra_args=(), extra_env=None):
    """Runs one scenario; returns (status, lines to print). The status is PASS, FAIL or SKIP. `name` names the
    log files and the work directory; `extra_args` are added to the command line (--lossy <field>) and `extra_env`
    (a dict) is added to the environment of the run."""
    work = os.path.join(log_dir, name, "work")
    report = os.path.join(log_dir, name + ".report.txt")
    log = os.path.join(log_dir, name + ".log")
    for folder in (work, work + "-appdata"):
        remove_tree(folder)  # a run starts from an empty work directory
    os.makedirs(work, exist_ok=True)
    if os.path.exists(report):
        os.remove(report)  # a stale report must not pass for this run
    command = [exe, "--ui-test", path, "--workdir", work, "--report", report,
               "--repo", REPOSITORY, "--fixtures", fixtures] + list(extra_args)
    extra = []
    try:
        done = run_with_timeout(command, timeout, dict(os.environ, **extra_env) if extra_env else None)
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


def double_env_of(path):
    """The environment variables (a dict) that a scenario file wants on the test-double build, None when it has none
    (it runs on the regular build)."""
    try:
        with open(path, encoding="utf-8") as f:
            env = json.load(f).get("double_env")
    except (OSError, ValueError):
        return None
    return env if isinstance(env, dict) and env else None


def requires_of(path):
    """The value of the "requires" key of a scenario file, None when it has none or the file is unreadable (the
    program reports an unreadable scenario itself)."""
    try:
        with open(path, encoding="utf-8") as f:
            return json.load(f).get("requires")
    except (OSError, ValueError, AttributeError):
        return None


def gpu_report_has_engine(report_text):
    """True when a GPU capability report (JSON text) comes from a build that compiles the GPU engine."""
    return json.loads(report_text).get("reason") != NO_GPU_ENGINE_REASON


def has_gpu_engine(exe):
    """True when the loomora.dll next to exe compiles the GPU engine, read through loomora_path_gpu_info. Raises
    OSError when the library cannot be loaded or reports an error, and AttributeError when it lacks the function."""
    library = ctypes.CDLL(os.path.join(os.path.dirname(exe), "loomora.dll"))
    gpu_info = library.loomora_path_gpu_info
    gpu_info.restype = ctypes.c_int64
    gpu_info.argtypes = [ctypes.c_int32, ctypes.c_char_p, ctypes.c_size_t]
    buf = ctypes.create_string_buffer(64 * 1024)
    size = gpu_info(0, buf, len(buf))
    if size < 0:
        raise OSError("loomora_path_gpu_info returned %d" % size)
    return gpu_report_has_engine(buf.value.decode("utf-8"))


def requirement_result(name, path, exe, probe=has_gpu_engine):
    """(status, lines) of a scenario whose "requires" key the build of exe does not meet or that names an unknown
    requirement; None when the scenario can run. probe(exe) tells whether the build has the GPU engine."""
    requires = requires_of(path)
    if requires is None:
        return None
    if requires != GPU_ENGINE_REQUIREMENT:
        return FAIL, ["FAIL %s/spec requires names an unknown requirement %s" % (name, json.dumps(requires))]
    try:
        has_engine = probe(exe)
    except (OSError, AttributeError) as e:
        return SKIP, ["SKIP %s/requires cannot read the GPU report of %s: %s" % (name, exe, e)]
    if has_engine:
        return None
    return SKIP, ["SKIP %s/requires needs a build with the GPU engine" % name]


def lossy_double_spec(path):
    """(scenario name, [fields]) of a lossy-double scenario file, None when the file is another scenario, or
    an error text as the third item."""
    try:
        with open(path, encoding="utf-8") as f:
            spec = json.load(f).get("lossy_double")
    except (OSError, ValueError, AttributeError):
        return None, None, None
    if spec is None:
        return None, None, None
    if not isinstance(spec, dict):
        return None, None, "lossy_double needs a scenario name and a list of kind.field names"
    scenario, fields = spec.get("scenario"), spec.get("fields")
    if (not isinstance(scenario, str) or not isinstance(fields, list) or not fields
            or not all(isinstance(x, str) and "." in x for x in fields)):
        return None, None, "lossy_double needs a scenario name and a list of kind.field names"
    return scenario, fields, None


def names_field(line, field):
    """True when the result line names the field; a `*` of the field (every member of an object) stands for any
    member name in the line (jobs.layouts.*.min_distance_mm reads jobs.layouts.<id>.min_distance_mm). The checker
    names a spool field after the entry that holds all the spools: spool.name is read as spools.spools[].name or
    spools.spools[<index>].name (an empty `[]` stands for any position)."""
    spellings = [field]
    if field.startswith("spool."):
        spellings.append("spools.spools[]." + field[len("spool."):])
    for spelling in spellings:
        pattern = r"[^\s.|]+".join(re.escape(part) for part in spelling.split("*"))
        pattern = pattern.replace(re.escape("[]"), r"\[\d*\]")
        if re.search(pattern, line):
            return True
    return False


def run_lossy_double(name, path, args, scenarios_dir, emit=None):
    """The lossy-double scenario: the named scenario runs on the test-double build once as it is (the baseline) and
    once per field with the double dropping that field. Each field must make it fail more than the baseline does,
    with a new FAIL line that names the field (a baseline that is red for other reasons proves nothing about a
    field it already names). Returns (status, lines). `emit`, when given, is called with each result line as soon
    as it is known (a field takes minutes), and with "progress:" detail lines that are not part of the result."""
    scenario, fields, error = lossy_double_spec(path)
    if error:
        return FAIL, ["FAIL %s/spec %s" % (name, error)]
    target = os.path.join(scenarios_dir, scenario + ".json")
    if not os.path.isfile(target):
        return FAIL, ["FAIL %s/spec the scenario %s does not exist" % (name, scenario)]
    if not os.path.isfile(args.double_exe):
        return SKIP, ["SKIP %s/launch the test-double build %s does not exist "
                      "(python tools/build.py windows modern --ui-test-double builds it)" % (name, args.double_exe)]

    def failures_of(out):
        # the work folder of a run carries its name: the same failure of two runs is the same line
        folder = re.compile(re.escape(args.log_dir) + r"[\\/]" + re.escape(name) + r"-[^\\/]+")
        return [folder.sub("<run>", line) for line in out if line.startswith("FAIL ")]

    base_status, base_out = run_scenario(args.double_exe, name + "-baseline", target, args.log_dir, scenario_timeout(target, args.timeout),
                                         args.fixtures)
    if base_status == SKIP:
        return SKIP, [line for line in base_out if line.startswith("SKIP ")] + [
            "SKIP %s/baseline %s did not run on the test-double build" % (name, scenario)]
    baseline = failures_of(base_out)
    lines = []

    def add(line):
        lines.append(line)
        if emit:
            emit(line)

    add("PASS %s/baseline %s ran on the test-double build without the loss (%d FAIL line(s) of its own)"
        % (name, scenario, len(baseline)))
    statuses = [PASS]
    for field in fields:
        safe = "".join(c if c.isalnum() or c in "._-" else "_" for c in field)
        status, out = run_scenario(args.double_exe, "%s-%s" % (name, safe), target, args.log_dir, scenario_timeout(target, args.timeout),
                                   args.fixtures, ["--lossy", field])
        failures = failures_of(out)
        new = [line for line in failures if line not in baseline]
        label = "%s/%s" % (name, field)
        if status == SKIP:
            statuses.append(SKIP)
            for line in out:
                if line.startswith("SKIP "):
                    add(line)
            add("SKIP %s %s did not run on the test-double build" % (label, scenario))
        elif any(LOSSY_ERROR_MARKER in line for line in failures):
            statuses.append(FAIL)
            add("FAIL %s the double could not drop the field: %s" % (
                label, next(line for line in failures if LOSSY_ERROR_MARKER in line)))
        elif not new:
            statuses.append(FAIL)
            add("FAIL %s: expected %s to fail with a new FAIL line, read %d FAIL line(s), all of the baseline"
                % (label, scenario, len(failures)))
        elif not any(names_field(line, field) for line in new):
            statuses.append(FAIL)
            add("FAIL %s: expected a new FAIL line of %s naming the field, read %d new FAIL line(s) that do "
                "not" % (label, scenario, len(new)))
        else:
            statuses.append(PASS)
            add("PASS %s %s failed and named the field (%d new FAIL line(s))" % (label, scenario, len(new)))
            if emit:
                named = next(line for line in new if names_field(line, field))
                emit("progress: %s new FAIL line: %s" % (label, named))
    return worst(statuses), lines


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
    for name in ("exe", "double_exe", "log_dir", "fixtures", "scenarios_dir"):
        setattr(args, name, os.path.abspath(getattr(args, name)))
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
    plain = [name for name, path in scenarios
             if lossy_double_spec(path) == (None, None, None) and double_env_of(path) is None]
    if plain and not os.path.isfile(args.exe):  # the lossy-double scenario runs on the test-double build
        print("SKIP run_ui_tests: the UI executable %s does not exist "
              "(python tools/build.py windows modern builds it)" % args.exe)
        return 2

    needed = list(scenarios)  # the lossy-double scenario runs another scenario, which needs its fixtures
    for _name, path in scenarios:
        target = lossy_double_spec(path)[0]
        if target:
            needed.append((target, os.path.join(args.scenarios_dir, target + ".json")))
    warning = ensure_fixtures(needed, args.fixtures)
    if warning:
        print("run_ui_tests: warning: " + warning, file=sys.stderr)
    statuses = []

    shown = []

    def live(line):  # printed at once: the lossy-double scenario runs for an hour
        print(line, flush=True)
        if not line.startswith("progress: "):  # a progress line is not a result line
            shown.append(line)

    for name, path in scenarios:
        blocked = requirement_result(name, path, args.exe)
        if blocked:
            status, lines = blocked
        elif lossy_double_spec(path) != (None, None, None):
            del shown[:]
            status, lines = run_lossy_double(name, path, args, args.scenarios_dir, live)
            lines = lines[len(shown):]  # the result lines not printed live yet
        elif double_env_of(path) is not None:
            if os.path.isfile(args.double_exe):
                status, lines = run_scenario(args.double_exe, name, path, args.log_dir,
                                             scenario_timeout(path, args.timeout), args.fixtures,
                                             extra_env=double_env_of(path))
            else:
                status, lines = SKIP, ["SKIP %s/double the test-double executable %s does not exist "
                                       "(python tools/build.py windows modern --ui-test-double builds it)"
                                       % (name, args.double_exe)]
        else:
            status, lines = run_scenario(args.exe, name, path, args.log_dir, scenario_timeout(path, args.timeout),
                                         args.fixtures)
        for line in lines:
            print(line)
        statuses.append(status)
    print("run_ui_tests: %d scenarios, %d passed, %d failed, %d skipped (logs in %s)"
          % (len(statuses), statuses.count(PASS), statuses.count(FAIL), statuses.count(SKIP),
             args.log_dir))
    return worst(statuses)


if __name__ == "__main__":
    sys.exit(main())
