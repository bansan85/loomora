# Contract: acceptance of the Clipper2 C++11 port (FR-022, FR-023)

The port is accepted when the C++11 build of the owner's fork gives, on the test corpus, the same results as the official C++17 Clipper2 at the same upstream commit. This file fixes what is compared and how. Decisions: research D17. Gates: plan, "Gates before any code".

## Corpus

- **Official suite**: the test cases of the official Clipper2 test suite at the pinned upstream commit, for the operations the path computation uses and the ones of the whole library (FR-023 covers the whole library).
- **Reference cases**: the cases of the path computation that feed Clipper2: the outline minus exclusions of the reference project of T045 and of the vectors of `core/tests/vectors-006.json` (region and widened tangent rectangles), plus the boundary cases listed below.
- **Boundary cases**: an empty input; a single point; a path with repeated vertices; a path touching another at one vertex; coordinates at the limits of `int64` used by the backend (a frame of 1,000 m expressed in micrometres); an open path with butt ends of length zero.
- The corpus is stored in `core/tests/clipper2-corpus/`, one file per case, as plain text (formats below: the input block of a case file, then the dump format). The corpus is generated once from the official sources, then frozen; a change of the corpus is a change of this contract.

## Dump format

One case per file. Each polygon or path is one block:

```text
case <name>
op <operation name as in the case>
out <number of paths>
path <number of vertices> <closed 0|1>
<x> <y>
<x> <y>
...
```

- Coordinates are integers in micrometres, as the `int64` values of the library.
- Paths are written in the order the library returns them; vertices in the order the library returns them. Nothing is sorted.
- Reference dumps are produced on the host by the official C++17 build, at the pinned upstream commit. They are not committed as evidence; they are regenerated from the corpus.

## Corpus case file

A corpus case file has the case name, the input paths and the operation. Its input block is placed after the `case` line and before the `op` line, and uses the text format of the dumps (same `path` blocks, same vertex lines, same integers in micrometres):

```text
case <name>
in <number of paths>
path <number of vertices> <closed 0|1>
<x> <y>
...
op <operation name as in the case>
```

- `case <name>`: the case name; the name is the rest of the line. The dump of the case has the same name.
- `in <number of paths>`: the input paths, in the order given; `in 0` for a case without input path. The input block has no `out` line.
- `op <operation name as in the case>`: the operation, followed by the arguments the operation takes on the same line, if any (fill rule, offset delta, join and end types). The whole text after `op` is the operation: the dump copies it, and rule 1 compares it as text.

The dumper (`tools/clipper2_dump/dump.cpp`) reads the case file and writes the dump: the `case` and `op` lines are copied, then the `out` line and the output paths follow, in the dump format above. The dump has no input block.

## Comparison rules

For each case, the port's dump is compared with the reference dump:

1. The same number of cases, the same case names, the same operation.
2. The same number of paths, and for each path the same number of vertices and the same closed flag. **Exact**.
3. For each vertex, in the same order (the same starting vertex): `|x_port − x_ref| ≤ 1` and `|y_port − y_ref| ≤ 1`, in micrometres. **Tolerance of 1 µm on coordinates only** (FR-022).
4. Any other difference fails the case. In particular a different vertex order fails, even if the points are the same.

A case passes when every rule holds. The result is one line per case: `PASS <case>` or `FAIL <case> <rule number> <detail>`. The exit status is 0 when every case passes and 1 otherwise.

## Tool

`tools/check_clipper2_port.py` (Python 3.8+, standard library):

```text
python tools/check_clipper2_port.py --reference <dir of reference dumps> --port <dir of port dumps>
```

- It reads the dumps and applies the rules above. It does not run Clipper2; the dumps are produced by the two builds (host for the reference, each target for the port).
- On a target that cannot run Python (the Mavericks VM, if its Python is too old), the VM only produces the dumps; the comparison runs on the host with the copied dumps. The record of the target names the commit and the toolchain that built the dumps.

## Records

- One record per floor target (plan step 4): the toolchain, the commit of the fork, the number of cases, the number of passes, and the failures with their rule number. Stored once under `docs/implementation/validation/results/006-path-computation/clipper2-<target>.md`; re-runs are a line in the verdict notes (constitution, principle V).
- The reference dumps and the port dumps are not stored.

## Scope of the acceptance

- It accepts the port at one upstream commit. Taking over a later upstream commit is a separate specification that reuses this corpus (research D21).
- It does not measure speed; speed is measured by `bench_path` on the reference bench (SC-001, research D20).
- It does not replace the path tests (`core/tests/path/`), which test the computation on top of the port.

## Corpus status

- Frozen on 2026-11-25 (owner answer): the 100 case files of `core/tests/clipper2-corpus/`, generated from the port base 884ba82 by `tools/gen_clipper2_corpus.py` (75 official, 13 boundary, 12 reference cases).
- Dump rule (owner answer): closed paths are printed first, then open paths, in library order; `out` counts all of them.
- Reference outlines of the reference project and the widened tangent rectangles are added later as new case files; the frozen files are not changed.
