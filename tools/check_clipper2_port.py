#!/usr/bin/env python
"""Acceptance of the Clipper2 C++11 port: compares the port dumps with the reference dumps.

Usage:
  python tools/check_clipper2_port.py --reference DIR --port DIR

Each directory holds one dump per case (every regular file of the directory is read), in the
text format of docs/implementation/specs/006-path-computation/contracts/clipper2-port-acceptance.md. The reference
dumps come from the official C++17 build, the port dumps from the port build. The four rules of
the contract are applied to each case, in this order, and the first rule broken is reported:

  1. same case names (a case in one directory only, or twice in one directory) and same operation
     (the whole text after `op`);
  2. same number of paths, and for each path the same number of vertices and the same closed flag
     (exact; every path is checked before any coordinate);
  3. for each vertex, in the same order, |x_port - x_ref| <= 1 and |y_port - y_ref| <= 1 (um);
  4. any other difference, here a dump that does not follow the format (malformed or truncated).

Output: one line per case, sorted by case name: `PASS <case>` or
`FAIL <case> <rule number> <detail>`. Exit status 0 when every case passes, 1 otherwise (also
when the directories hold no case). Usage errors exit with status 2 (argparse).

Standard library only (Python 3.8+). It does not run Clipper2.
"""
import argparse
import re
import sys
from pathlib import Path

TOLERANCE_UM = 1
COUNT_RE = re.compile(r"[0-9]+$")
COORDINATE_RE = re.compile(r"-?[0-9]+$")


class DumpError(ValueError):
    """A dump that does not follow the format of the contract."""


def parse_dump(text, source):
    """Parses the text of one dump. Returns (case name, operation, paths).

    paths is a list of (closed flag, [(x, y), ...]) in the order of the file. Blank lines are
    ignored. Raises DumpError with the source and the line number on any deviation.
    """
    rows = [(number, line.strip()) for number, line in enumerate(text.splitlines(), 1)
            if line.strip()]
    position = [0]

    def take(what):
        if position[0] >= len(rows):
            raise DumpError("%s: the file ends before %s" % (source, what))
        position[0] += 1
        return rows[position[0] - 1]

    def keyword_line(what, word):
        number, line = take(what)
        head, _, rest = line.partition(" ")
        if head != word or not rest.strip():
            raise DumpError("%s:%d: expected '%s <value>' (%s), found '%s'"
                            % (source, number, word, what, line))
        return number, rest.strip()

    _, case = keyword_line("the case line", "case")
    _, operation = keyword_line("the op line", "op")
    number, out_text = keyword_line("the out line", "out")
    if not COUNT_RE.match(out_text):
        raise DumpError("%s:%d: 'out' takes a count, found '%s'" % (source, number, out_text))
    path_count = int(out_text)

    paths = []
    for _ in range(path_count):
        number, header = take("a path line")
        fields = header.split()
        if (len(fields) != 3 or fields[0] != "path" or not COUNT_RE.match(fields[1])
                or fields[2] not in ("0", "1")):
            raise DumpError("%s:%d: expected 'path <vertices> <closed 0|1>', found '%s'"
                            % (source, number, header))
        vertex_count = int(fields[1])
        closed = fields[2] == "1"
        points = []
        for _ in range(vertex_count):
            number, row = take("a vertex line")
            fields = row.split()
            if len(fields) != 2 or not all(COORDINATE_RE.match(field) for field in fields):
                raise DumpError("%s:%d: expected '<x> <y>' in micrometres, found '%s'"
                                % (source, number, row))
            points.append((int(fields[0]), int(fields[1])))
        paths.append((closed, points))

    if position[0] != len(rows):
        number, line = rows[position[0]]
        raise DumpError("%s:%d: unexpected line after the last path: '%s'"
                        % (source, number, line))
    return case, operation, paths


def read_side(directory, side):
    """Parses every dump file of a directory.

    Returns (cases, problems): cases maps a case name to the list of its parsed dumps, each as
    (file name, operation, paths); problems maps a case name to (rule, detail) for each file
    that cannot be parsed (rule 4; the file name stands for the case name).
    """
    cases = {}
    problems = {}
    for path in sorted(directory.iterdir()):
        if not path.is_file():
            continue
        try:
            text = path.read_text(encoding="utf-8")
            case, operation, paths = parse_dump(text, path.name)
        except (DumpError, UnicodeDecodeError) as error:
            problems.setdefault(path.stem, (4, "malformed %s dump: %s" % (side, error)))
            continue
        cases.setdefault(case, []).append((path.name, operation, paths))
    return cases, problems


def compare_case(reference, port):
    """Applies rules 1 to 3 to one case. Returns None when the case passes, else (rule, detail)."""
    _, ref_operation, ref_paths = reference
    _, port_operation, port_paths = port

    if ref_operation != port_operation:
        return 1, "operation: reference '%s', port '%s'" % (ref_operation, port_operation)

    if len(ref_paths) != len(port_paths):
        return 2, "paths: reference %d, port %d" % (len(ref_paths), len(port_paths))
    for index, (ref_path, port_path) in enumerate(zip(ref_paths, port_paths), 1):
        ref_closed, ref_points = ref_path
        port_closed, port_points = port_path
        if len(ref_points) != len(port_points):
            return 2, "path %d: vertices reference %d, port %d" % (
                index, len(ref_points), len(port_points))
        if ref_closed != port_closed:
            return 2, "path %d: closed flag reference %d, port %d" % (
                index, int(ref_closed), int(port_closed))

    for index, (ref_path, port_path) in enumerate(zip(ref_paths, port_paths), 1):
        for vertex, ((ref_x, ref_y), (port_x, port_y)) in enumerate(
                zip(ref_path[1], port_path[1]), 1):
            dx = port_x - ref_x
            dy = port_y - ref_y
            if abs(dx) > TOLERANCE_UM or abs(dy) > TOLERANCE_UM:
                return 3, ("path %d vertex %d: port (%d, %d), reference (%d, %d), "
                           "difference (%d, %d) um, tolerance %d um"
                           % (index, vertex, port_x, port_y, ref_x, ref_y, dx, dy,
                              TOLERANCE_UM))
    return None


def check(reference_dir, port_dir):
    """Returns the outcome of every case: name -> None (pass) or (rule, detail)."""
    reference_cases, reference_problems = read_side(reference_dir, "reference")
    port_cases, port_problems = read_side(port_dir, "port")

    outcomes = {}
    for name, problem in list(reference_problems.items()) + list(port_problems.items()):
        outcomes.setdefault(name, problem)

    for name in sorted(set(reference_cases) | set(port_cases)):
        if name in outcomes:
            continue
        ref_dumps = reference_cases.get(name, [])
        port_dumps = port_cases.get(name, [])
        if not ref_dumps:
            outcomes[name] = (1, "case not in the reference")
        elif not port_dumps:
            outcomes[name] = (1, "case not in the port")
        elif len(ref_dumps) > 1 or len(port_dumps) > 1:
            outcomes[name] = (1, "case name used by %d reference and %d port dumps"
                              % (len(ref_dumps), len(port_dumps)))
        else:
            outcomes[name] = compare_case(ref_dumps[0], port_dumps[0])
    return outcomes


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Compare the port dumps of the Clipper2 C++11 port with the reference dumps "
                    "(contracts/clipper2-port-acceptance.md).")
    parser.add_argument("--reference", required=True, type=Path,
                        help="directory of the reference dumps (official C++17 build)")
    parser.add_argument("--port", required=True, type=Path,
                        help="directory of the port dumps (C++11 port build)")
    args = parser.parse_args(argv)
    for label, directory in (("--reference", args.reference), ("--port", args.port)):
        if not directory.is_dir():
            parser.error("%s: not a directory: %s" % (label, directory))

    outcomes = check(args.reference, args.port)
    if not outcomes:
        print("no case in %s or %s" % (args.reference, args.port), file=sys.stderr)
        return 1

    failed = False
    for name in sorted(outcomes):
        outcome = outcomes[name]
        if outcome is None:
            print("PASS " + name)
        else:
            rule, detail = outcome
            print("FAIL %s %d %s" % (name, rule, detail))
            failed = True
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
