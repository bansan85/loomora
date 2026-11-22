#!/usr/bin/env python
"""Generator of the open scenarios of tests/ui/scenarios/ and of the fixtures they open (spec 004, T035).

Usage:
  python tools/gen_ui_scenarios.py                       write open-valid.json and open-invalid.json
  python tools/gen_ui_scenarios.py --check               fail when a committed scenario differs from the
                                                         generated one, or when a scenario names a fixture
                                                         that the corpus or refgen no longer produces
  python tools/gen_ui_scenarios.py --fixtures [DIR] [--refgen EXE]
                                                         write the fixtures into DIR (default
                                                         tests/ui/fixtures; git ignores them): corpus/ (the
                                                         files of tools/gen_invalid_corpus.py that a scenario
                                                         opens), errors/ (a locked and a read-only copy of
                                                         the basic reference), matrix/ (the field matrix
                                                         project and its variants, written by
                                                         tools/gen_field_matrix.py --build: the source of
                                                         export-profiles) and, with --refgen, refgen/
                                                         (the outputs of the host program loomora_refgen)
  python tools/gen_ui_scenarios.py --refgen-dir DIR      check the expected content built into this tool
                                                         against the real outputs of loomora_refgen in DIR

The scenario list follows the corpus: every `valid-*` and `warning-*` file of tools/gen_invalid_corpus.py
is opened by open-valid, every `invalid-*` and `hostile-*` file is refused by open-invalid with the code
the corpus index expects (`code`), and the reference projects are the ones named in the header comment of
core/tests/refgen.cpp. A corpus file of a kind this tool does not know, or an invalid file without an
expected code, makes the tool fail instead of being skipped silently. The `large-*` and `truncate-*` files
are not opened by the UI scenarios (thresholds and cut files belong to the core tests).

The expected content of a corpus file is read back from the file itself with the standard library
(manifest, JSON entries), independently of the backend; the one of a refgen reference is the table
REFGEN below, which `--refgen-dir` checks against the real files.

Standard library only. Nothing generated is committed except the two scenario files.
Exit status: 0 on success, 1 on a failed check, 2 on a usage error.
"""
import argparse
import io
import json
import os
import re
import stat
import subprocess
import sys
import zipfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SCENARIOS = os.path.join(ROOT, "tests", "ui", "scenarios")
FIXTURES = os.path.join(ROOT, "tests", "ui", "fixtures")
REFGEN_CPP = os.path.join(ROOT, "core", "tests", "refgen.cpp")
if HERE not in sys.path:
    sys.path.insert(0, HERE)

OPEN_MS = 10000
CURRENT = "corpus/valid-basic.loomora"  # the project that is open while a bad file is refused
CURRENT_TITLE = "Reference"

# The fixtures of errors/ (open-errors.json, validate-file.json): both are the basic reference; the
# first is locked by the scenario, the second gets the read-only attribute at generation time.
ERROR_FIXTURES = ("errors/locked.loomora", "errors/readonly.loomora")

# The fixtures of matrix/ (export-profiles.json): the files of tools/gen_field_matrix.py --build.
MATRIX_FIXTURES = ("matrix/matrix.loomora", "matrix/light.loomora")

CORPUS_KINDS = ("valid", "warning", "invalid", "hostile", "large", "truncate")

# Expected content of the references of core/tests/refgen.cpp (read from basic_project.hpp and
# multi_project.hpp, and checked by --refgen-dir). A frame is (name, is_3d); a result is
# (name, its_frame_is_3d). "editable" is false for a light project.
_SPOOLS6 = ["Spool %d" % i for i in range(1, 7)]
_MULTI_FRAMES = [("Square 50", False), ("Wide 60", False), ("Cube 100", True)]
_MULTI_LAYOUTS = ["Circle 200", "Heart 190", "Ring 100", "Ring 50", "Top ring"]
_MULTI_IMAGES = ["Portrait", "Landscape", "Color", "Square"]
_MULTI_RESULTS = [("Heart", False), ("Circle", False), ("Ring", False), ("Cube", True), ("Circle again", False)]
REFGEN = {
    "basic": dict(title="Living room", editable=True, frames=[("Square 50", False)], layouts=["Circle 200"],
                  images=["Portrait"], spools=["Spool 1", "Spool 2", "Spool 3"],
                  results=[("Portrait on circle", False)]),
    "empty": dict(title="", editable=True, frames=[], layouts=[], images=[], spools=[], results=[]),
    "escape40": dict(title="Forty spools", editable=True, frames=[("Square 50", False)], layouts=["Circle 200"],
                     images=["Portrait"], spools=["Spool %d" % i for i in range(1, 41)],
                     results=[("Portrait on circle", False)]),
    "multi": dict(title="Several items", editable=True, frames=_MULTI_FRAMES, layouts=_MULTI_LAYOUTS,
                  images=_MULTI_IMAGES, spools=_SPOOLS6, results=_MULTI_RESULTS),
    "multi-light": dict(title="Several items", editable=False, frames=_MULTI_FRAMES, layouts=_MULTI_LAYOUTS,
                        images=_MULTI_IMAGES, spools=_SPOOLS6, results=_MULTI_RESULTS),
    "one": dict(title="Several items", editable=False, frames=[("Cube 100", True)], layouts=["Top ring"],
                images=["Color", "Square"], spools=["Spool 5", "Spool 6"], results=[("Cube", True)]),
}


class Fail(Exception):
    pass


# ---- the sources: corpus and refgen --------------------------------------------------------------
def corpus_cases():
    import gen_invalid_corpus as gic
    cases = []
    for c in gic.CASES:
        if c.kind not in CORPUS_KINDS:
            raise Fail("corpus file %s has the kind %r that gen_ui_scenarios.py does not know" % (c.filename, c.kind))
        cases.append(c)
    return cases


def refgen_names():
    """The `DIR/<name>.loomora` files named in the header comment of refgen.cpp (not the `-xN` scaled one)."""
    names = []
    with open(REFGEN_CPP, encoding="utf-8") as f:
        for line in f:
            if not line.startswith("//"):
                break
            for name in re.findall(r"DIR/([a-z0-9][a-z0-9-]*)\.loomora", line):
                if name not in names:
                    names.append(name)
    if not names:
        raise Fail("no reference file named in the header comment of %s" % REFGEN_CPP)
    return names


def describe(data):
    """The content of a .loomora file as the pages list it, read with zipfile and json only."""
    z = zipfile.ZipFile(io.BytesIO(data))

    def j(name):
        return json.loads(z.read(name).decode("utf-8"))

    man = j("manifest.json")
    order = man.get("order", {})
    names = z.namelist()

    def find(pattern, ident):
        rx = re.compile(pattern % ident)
        hits = [n for n in names if rx.fullmatch(n)]
        if len(hits) != 1:
            raise Fail("entry for id %s (%s): %d candidates" % (ident, pattern, len(hits)))
        return hits[0]

    frames = []
    frame_3d = {}
    for i in order.get("frames", []):
        f = j(find(r"frames/%d/frame\.json", i))
        frames.append((f["name"], f["kind"] == "3d"))
        frame_3d[i] = f["kind"] == "3d"
    layouts = [j(find(r"frames/\d+/layouts/%d/layout\.json", i))["name"] for i in order.get("layouts", [])]
    images = [j(find(r"images/%d/image\.json", i))["name"] for i in order.get("images", [])]
    spool_names = dict((s["id"], s["name"]) for s in j("spools.json")["spools"]) if "spools.json" in names else {}
    spools = [spool_names[i] for i in order.get("spools", [])]
    results = []
    for i in order.get("results", []):
        r = j(find(r"results/%d/result\.json", i))
        results.append((r["name"], frame_3d.get(r["frame"], False)))
    return dict(title=man["title"], editable=bool(man.get("editable", True)), frames=frames, layouts=layouts,
                images=images, spools=spools, results=results)


def check_refgen_dir(path):
    for name in refgen_names():
        file = os.path.join(path, name + ".loomora")
        with open(file, "rb") as f:
            got = describe(f.read())
        want = REFGEN[name]
        for key in sorted(want):
            if got[key] != want[key]:
                raise Fail("%s: %s is %r, the table of this tool says %r" % (file, key, got[key], want[key]))
    return len(refgen_names())


# ---- scenario text -------------------------------------------------------------------------------
def dumps_scenario(name, description, assumptions, files, steps):
    lines = ["{", '  "name": %s,' % json.dumps(name), '  "description": %s,' % json.dumps(description)]
    lines.append('  "assumptions": [')
    lines.append(",\n".join("    " + json.dumps(a) for a in assumptions))
    lines.append("  ],")
    lines.append('  "files": [')
    lines.append(",\n".join("    " + json.dumps(f) for f in files))
    lines.append("  ],")
    lines.append('  "steps": [')
    lines.append(",\n".join("    " + json.dumps(s, ensure_ascii=False) for s in steps))
    lines.append("  ]")
    lines.append("}")
    return "\n".join(lines) + "\n"


def open_steps(path):
    return [{"go": "shell.nav-project"},
            {"pick": path},
            {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS}]


def rows(items):
    return [[x] for x in items]


def expected_pages(path, exp):
    steps = open_steps(path)
    steps.append({"expect": "project.title-box", "value": exp["title"], "timeout_ms": OPEN_MS})
    steps.append({"expect": "project.errors-none-text", "value": "None"})
    steps += [{"go": "shell.nav-images"}, {"expect_list": "images.image-list", "rows": rows(exp["images"])},
              {"go": "shell.nav-supports"},
              {"expect_list": "supports.support-list", "rows": rows([f[0] for f in exp["frames"]])},
              {"go": "shell.nav-layouts"}, {"expect_list": "layouts.layout-list", "rows": rows(exp["layouts"])},
              {"go": "shell.nav-spools"}, {"expect_list": "spools.spool-list", "rows": rows(exp["spools"])},
              {"go": "shell.nav-workshop"},
              {"expect_list": "workshop.available-list", "rows": rows([r[0] for r in exp["results"] if not r[1]])},
              {"expect_file": path, "check": "same-bytes"}]
    return steps


def gen_open_valid(cases):
    names = refgen_names()
    missing = [n for n in names if n not in REFGEN]
    extra = [n for n in REFGEN if n not in names]
    if missing or extra:
        raise Fail("refgen.cpp names %s but the table REFGEN has %s (missing %s, unknown %s)"
                   % (names, sorted(REFGEN), missing, extra))
    files, steps, count = [], [], 0
    for name in names:
        path = "refgen/%s.loomora" % name
        files.append(path)
        steps += expected_pages(path, REFGEN[name])
        count += 1
    for c in cases:
        if c.kind not in ("valid", "warning"):
            continue
        meta = c.meta()
        if c.kind == "warning" and (not meta["code"] or meta["severity"] != "warning"):
            raise Fail("corpus file %s is a warning file without a warning code" % c.filename)
        path = "corpus/" + c.filename
        files.append(path)
        steps += expected_pages(path, describe(c.build()))
        if c.kind == "warning":
            steps.append({"expect": "project.warnings-list", "contains": meta["code"]})
            steps.append({"invoke": "project.close-report-button"})
        count += 1
    assumptions = [
        "the files are fixtures: python tools/gen_ui_scenarios.py --fixtures [--refgen <loomora_refgen>] writes them into tests/ui/fixtures/ (refgen/ for the outputs of loomora_refgen, corpus/ for tools/gen_invalid_corpus.py); they are not committed",
        "every file is opened with Open on the Project page; a file that was not edited is not unsaved, so no prompt appears between two files",
        "the report area of the Project page is shown after every open, with None under a heading that has no issue; a warning-only file lists its code in project.warnings-list and project.errors-none-text stays None",
        "a row of expect_list is the list of the cells the page shows for one item; the first cell is the name, and a scenario gives only the cells the data model fixes (the others belong to the tasks that bind the page: T067)",
        "the Supports and Nail layouts lists show every item, a 3D one read-only; the Workshop available list shows only the results of 2D frames (a result of a 3D frame is not offered to the workshop, FR-013)",
        "same-bytes: opening a file leaves its bytes and modification time unchanged (FR-004)",
        "expected content of a corpus file is read from the file itself by tools/gen_ui_scenarios.py; the one of a refgen reference is its REFGEN table, checked against the real outputs by --refgen-dir",
    ]
    desc = ("Every loomora_refgen reference (%s), every valid-* and every warning-* file of the corpus opens and each page lists the "
            "expected items. %d files." % (", ".join(names), count))
    return count, dumps_scenario("open-valid", desc, assumptions, files, steps)


def gen_open_invalid(cases):
    files = [CURRENT]
    steps = open_steps(CURRENT)
    steps.append({"expect": "project.title-box", "value": CURRENT_TITLE, "timeout_ms": OPEN_MS})
    count = 0
    for c in cases:
        if c.kind not in ("invalid", "hostile"):
            continue
        meta = c.meta()
        if not meta["code"] or meta["severity"] != "error":
            raise Fail("corpus file %s has no expected issue code (code %r, severity %r)"
                       % (c.filename, meta["code"], meta["severity"]))
        path = "corpus/" + c.filename
        files.append(path)
        steps += [{"go": "shell.nav-project"},
                  {"pick": path},
                  {"invoke": "project.open-project-button", "timeout_ms": OPEN_MS},
                  {"expect": "project.errors-list", "contains": meta["code"], "timeout_ms": OPEN_MS},
                  {"expect": "project.title-box", "value": CURRENT_TITLE},
                  {"expect_file": path, "check": "same-bytes"},
                  {"invoke": "project.close-report-button"}]
        count += 1
    steps.append({"expect_no_file": "*.tmp-*"})
    assumptions = [
        "the files are fixtures written by python tools/gen_ui_scenarios.py --fixtures into tests/ui/fixtures/corpus/ (not committed)",
        "the current project is " + CURRENT + " (title " + CURRENT_TITLE + ", not edited, so no unsaved-changes prompt); after each refused file the title is read back unchanged",
        "the code expected for a file is the code of the corpus index (tools/gen_invalid_corpus.py); the sub-codes of the zip, manifest, schema, seq and mesh families are written in the report as the backend names them",
        "contains on a list id compares a part of the rows' texts joined by line breaks (the contract states it for an InfoBar message: the same step is read on the report lists, whose rows are texts that carry the issue code)",
        "close-report clears the report so that a code left by the previous file cannot satisfy the next check",
        "same-bytes: a refused file is left as it was (bytes and modification time)",
        "no temporary file is left in the work directory by a refusal",
    ]
    desc = ("Every invalid-* and hostile-* file of the corpus is refused with the expected issue code in the report; the open project "
            "stays the same. %d files." % count)
    return count, dumps_scenario("open-invalid", desc, assumptions, files, steps)


def generate():
    cases = corpus_cases()
    return {"open-valid.json": gen_open_valid(cases), "open-invalid.json": gen_open_invalid(cases)}


# ---- commands --------------------------------------------------------------------------------------
def check_fixture_names(cases):
    """Every fixture that a committed scenario lists must still be produced."""
    corpus = set("corpus/" + c.filename for c in cases)
    refgen = set("refgen/%s.loomora" % n for n in refgen_names())
    known = corpus | refgen | set(ERROR_FIXTURES) | set(MATRIX_FIXTURES)
    checked = 0
    for fname in sorted(os.listdir(SCENARIOS)):
        if not fname.endswith(".json"):
            continue
        with open(os.path.join(SCENARIOS, fname), encoding="utf-8") as f:
            doc = json.load(f)
        for path in doc.get("files", []):
            checked += 1
            if path not in known:
                raise Fail("%s lists the fixture %s that the corpus, refgen.cpp, ERROR_FIXTURES and MATRIX_FIXTURES do not produce"
                           % (fname, path))
    return checked


def do_check():
    for fname, (count, text) in sorted(generate().items()):
        path = os.path.join(SCENARIOS, fname)
        try:
            with open(path, encoding="utf-8") as f:
                have = f.read()
        except OSError:
            raise Fail("%s is missing: run python tools/gen_ui_scenarios.py" % path)
        if have != text:
            raise Fail("%s differs from the generated scenario: run python tools/gen_ui_scenarios.py" % path)
        print("ok %s: %d files, identical to the generated scenario" % (fname, count))
    print("ok %d fixture names listed by the committed scenarios exist" % check_fixture_names(corpus_cases()))


def do_write():
    for fname, (count, text) in sorted(generate().items()):
        with open(os.path.join(SCENARIOS, fname), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print("wrote %s (%d files)" % (fname, count))


def do_fixtures(outdir, refgen_exe):
    cases = corpus_cases()
    os.makedirs(os.path.join(outdir, "corpus"), exist_ok=True)
    os.makedirs(os.path.join(outdir, "errors"), exist_ok=True)
    wanted = [c for c in cases if c.kind in ("valid", "warning", "invalid", "hostile")]
    for c in wanted:
        with open(os.path.join(outdir, "corpus", c.filename), "wb") as f:
            f.write(c.build())
    basic = next(c for c in cases if "corpus/" + c.filename == CURRENT).build()
    for rel in ERROR_FIXTURES:
        path = os.path.join(outdir, rel)
        if os.path.exists(path):
            os.chmod(path, stat.S_IREAD | stat.S_IWRITE)
        with open(path, "wb") as f:
            f.write(basic)
    os.chmod(os.path.join(outdir, "errors", "readonly.loomora"), stat.S_IREAD)
    import gen_field_matrix as gfm
    written = [os.path.relpath(p, outdir).replace(os.sep, "/") for p in gfm.build_files(os.path.join(outdir, "matrix"))]
    for rel in MATRIX_FIXTURES:
        if rel not in written:
            raise Fail("gen_field_matrix.py --build does not write %s" % rel)
    print("wrote %d field matrix projects into %s" % (len(written), os.path.join(outdir, "matrix")))
    print("wrote %d corpus files and %d error fixtures into %s" % (len(wanted), len(ERROR_FIXTURES), outdir))
    if refgen_exe:
        refdir = os.path.join(outdir, "refgen")
        os.makedirs(refdir, exist_ok=True)
        rc = subprocess.call([refgen_exe, refdir], stdout=subprocess.DEVNULL)
        if rc != 0:
            raise Fail("%s exited with status %d" % (refgen_exe, rc))
        print("wrote %d refgen references into %s" % (check_refgen_dir(refdir), refdir))
    else:
        print("no --refgen: the refgen/ fixtures of open-valid are not written")


def main(argv=None):
    parser = argparse.ArgumentParser(
        prog="gen_ui_scenarios.py",
        description="Generator of the open scenarios (open-valid.json, open-invalid.json) of tests/ui/scenarios/ and of the fixtures "
                    "they open, from tools/gen_invalid_corpus.py and core/tests/refgen.cpp. See the module docstring.")
    parser.add_argument("--check", action="store_true", help="fail when a committed scenario differs from the generated one")
    parser.add_argument("--fixtures", nargs="?", const=FIXTURES, metavar="DIR",
                        help="write the fixtures into DIR (default tests/ui/fixtures)")
    parser.add_argument("--refgen", metavar="EXE", help="with --fixtures: the host program loomora_refgen, run to write refgen/")
    parser.add_argument("--refgen-dir", metavar="DIR", help="check the expected content of the references against the outputs in DIR")
    args = parser.parse_args(argv)
    if args.refgen and args.fixtures is None:
        parser.error("--refgen goes with --fixtures")
    try:
        if args.refgen_dir:
            print("ok %d refgen references match the table of this tool" % check_refgen_dir(args.refgen_dir))
        elif args.fixtures is not None:
            do_fixtures(args.fixtures, args.refgen)
        elif args.check:
            do_check()
        else:
            do_write()
    except Fail as e:
        print("gen_ui_scenarios.py: FAIL: %s" % e, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
