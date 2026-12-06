# Implementation Plan: Vector Path Computation (CPU)

**Branch**: `feat/vector-path-cpu` (worktree `../loomora-vector-path-cpu`, based on master commit `202b8a1`, which contains `feat/gpu-compute`) | **Date**: 2026-12-06 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `/specs/010-vector-path-cpu/spec.md`

**Status**: Draft. Planning only. No code, build, test run or commit exists for this feature.

## Summary

The vector mode draws a solid-shape picture as one continuous sequence of steps with one fill pattern: hatching, triangulation, polygonal patterns (squares, diamonds, honeycomb) or the Eulerian path. The CPU engine computes the sequence and reuses the photographic run for its stop conditions, result, storage and export (spec 006).

Nails come from a Motif placement in Compute nails. The motif stores the pattern and its parameters in the layout. Compute path accepts that layout only for that pattern and those parameters (owner's answer of 2026-12-06). A contour layout gets the nails its pattern needs added by the run (FR-019 b). The format changes additively: an optional layout member `motif`, optional result members for added nails and counts, and stop reason 6 `pattern_complete`.

Approach: pattern strings come from the placed nails. Hatching uses a zigzag route with joining strings. Graph patterns (triangulation, polygonal patterns) get duplicated strings that make every node even, then one Euler walk. All route decisions use integer micrometres (ADR 0034).

Several points differ from spec.md or from the owner's notes. They are listed in research.md (section 4, Conflicts) and under Spec Changes and Open Items below. The code facts in this plan were checked on 2026-12-06: the named files and functions exist in the worktree. Line numbers are approximate.

## Technical Context

**Language/Version**: C++11 backend core (`CXX_STANDARD 11`, `CXX_STANDARD_REQUIRED ON`, `CXX_EXTENSIONS OFF`, set as a target property). Python 3.8 or later for host tools, standard library only. C# with XAML for the WinUI 3 page.

**Primary Dependencies**: Triangle refinement is already used by the existing Delaunay method (checked in `core/src/placement/delaunay_refine.cpp`). Triangle is also used in production for the triangulation graph, without refinement (D5). Catch2 for the tests. Spec FR-017 requires owner approval for any new third-party dependency. New dependency: LEMON, the `master` branch of https://github.com/bansan85/lemon.git at commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329 (29 July 2020). It is the Git conversion of the Mercurial revision a278d16bd2d0. It is pinned as a submodule under third_party/lemon (owner decision, O-7). Its licence file, its C++11 support and its generated `config.h` are checked before the first build that uses it.

**Storage**: `.loomora` project files. The layout keeps its nails in `nails.json` (integer micrometres, ADR 0034). The new optional layout member `motif` and the new optional result members are added. The JSON schema lives in the docs submodule (project CLAUDE.md).

**Testing**: Catch2 targets and Python checkers (proposed names in quickstart.md). Tests are written before the code. They are not run until the owner asks.

**Target Platform**: Backend targets of spec 006 FR-020 and FR-021 (floor values not restated here). Windows Modern UI on WinUI 3, with the floor of spec 006 FR-020.

**Project Type**: Library (`libloomora`) plus UI.

**Performance Goals**: The reference bench of spec 006 SC-001 (250 nails at the standard resolution) finishes a vector run within 2 minutes (SC-004). Stop takes effect within 1 second (SC-005).

**Constraints**: CPU only (FR-014). Same project and parameters give the same sequence on the same platform and toolchain (FR-015). Routing decisions in integer micrometres. Solid shapes only (ADR 0037). Pattern parameters are explicit in the motif (data-model.md section 2).

**Scale/Scope**: One spool and one fill pattern per run. Nail cap for a motif and a run: the layout's "Maximum number of nails" field (spec 004, FR-020), decided by the owner (O-1).

## Constitution Check

*GATE: Must pass before Phase 0 research. Re-check after Phase 1 design.*

Result: **pass with the conditions marked PENDING or OPEN**. The principle titles below are those of `.specify/memory/constitution.md`, checked on 2026-12-06.

| Principle | Result | Justification |
|---|---|---|
| I (single backend in C++11) | PENDING | `core/` is C++11 as a target property, and all placement and route logic is in core. LEMON's C++11 support is not checked yet (T004). The result becomes PASS when T004 passes. |
| II (one boundary: the C API) | PASS | No new C function. Additive JSON tokens: placement method `motif`, path mode `vector`, stop reason 6. `LOOMORA_ABI_VERSION` stays 1. |
| III (fallbacks per case) | PASS | No fallback is needed, so `fallbacks.json` is not changed. |
| IV (tests first) | PASS | Tests are listed per slice below and written before the code. Not run, as the owner's rule requires. |
| V (sober evidence) | PASS | No image is created or committed. The schematics in `patterns/` are illustrations, not evidence, and are not moved to `docs/implementation`. |
| VI (git flow) | PASS | Work stays on `feat/vector-path-cpu`. No merge and no docs pointer move before owner approval. |
| VII (commits) | PENDING | Commits in English, Conventional Commits. None is made by this planning step. |
| VIII (implementation documentation) | PASS | Spec in `specs/010-vector-path-cpu/`. ADR 0042 (proposed) goes to the docs submodule, not to this folder. |
| IX (builds) | PASS | Linux core builds from WSL under `$HOME` (`~/loomora-build/<target>`). Windows core binaries are cross-compiled with MinGW-w64 from WSL. The WinUI 3 UI builds in Visual Studio. |
| X (host tools) | PASS | Python tools use the standard library only, Python 3.8 or later. |

**Project rule outside the constitution (project CLAUDE.md, User interfaces)**: OPEN. The Motif choice exists only in the WinUI 3 UI. Every UI must show the same functions, or list the missing one in requirements §2.3 as postponed. Action (task T093): list the Motif choice for the other UIs in requirements §2.3 as postponed.

## Project Structure

### Documentation (this feature)

```text
specs/010-vector-path-cpu/
├── spec.md                  # Requirements (not edited by this plan)
├── plan.md                  # This file
├── research.md              # Phase 0: decisions, risks, conflicts, open items, candidates
├── data-model.md            # Phase 1: entities, parameter table, rules and refusal codes
├── quickstart.md            # Phase 1: manual scenarios, commands to run on request
├── contracts/
│   ├── motif-layout.md      # Layout member and Compute nails motif placement
│   └── vector-run.md        # Path request, result members, stop reasons
└── tasks.md                 # Phase 2, created by /speckit-tasks
```

### Source Code (proposed, to verify at implementation)

```text
core/
├── src/
│   ├── placement/
│   │   ├── motif.hpp          # proposed: four Motif placements (research R-03 to R-07)
│   │   └── motif.cpp
│   ├── path/
│   │   ├── vector_pattern.hpp # proposed: pattern strings from the nails
│   │   ├── vector_pattern.cpp
│   │   ├── vector_route.hpp   # proposed: zigzag, pairing, Euler walk, joining strings
│   │   ├── vector_route.cpp
│   │   ├── request.cpp        # proposed: accept mode vector, refuse engine GPU
│   │   └── job.cpp            # proposed
│   └── format/                # proposed: layout member motif, result members
└── tests/
    ├── placement/test_motif.cpp
    ├── path/test_vector_pattern.cpp
    ├── path/test_vector_route.cpp
    ├── path/test_vector_run.cpp
    ├── jobs/test_jobs.cpp            # motif member
    └── format/test_motif_member.cpp  # added by this plan: format members need tests

tools/
├── gen_vector_vectors.py      # proposed: reference vectors, standard library only
└── check_vector_sequence.py   # proposed: independent checker of FR-002, FR-003, FR-009

ui/modern/windows-winui3/Prototype/Pages/
├── ComputeNailsPage.xaml      # proposed: Motif choice, pattern, parameters
└── ComputeNailsPage.xaml.cs

tests/ui/scenarios/compute-nails-motif.json   # written, not run

docs submodule (docs/implementation), separate docs branch:
  adr/0042-*.md                # ADR 0042 (proposed)
  .loomora schema              # layout member motif, result members, stop reason 6
  compute.json and its schema  # format change, decided on 2026-12-06
```

ComputePage stays unchanged, with `VectorDelivered` false.

**Structure Decision**: Library plus UI, inside the existing layout. The engine (placement, pattern strings, route) lives in `core/` (library `libloomora`). The motif choice lives in the WinUI 3 Compute nails page. No new project and no new module boundary beyond the files listed. The paths of new files are proposed. The named existing files were checked on 2026-12-06.

## Phases and Tests

| Phase | Output | Status |
|---|---|---|
| 0 Research | research.md | Written. O-3, O-5 and O-6 decided on 2026-12-06 (option A). |
| 1 Design | data-model.md, contracts/, quickstart.md | Written and updated for the decisions of 2026-12-06. |
| 2 Tasks | tasks.md | Created: 104 tasks in six sequential iterations (merged tasks keep their IDs), updated for the decisions of 2026-12-06. |
| Implementation | Slices A to I below | Not started. Tests written first, not run. |

Slices are the input of Phase 2. Each slice writes its tests first, then its code. Test names are proposed. The test lists below are the main tests of each slice. tasks.md is the complete list, and it adds the tests of the rule checks, the pairing and the refusals.

| Slice | Tests written first (not run) | Code (proposed) |
|---|---|---|
| A. Format | `core/tests/format/test_motif_member.cpp`: `test_layout_motif_round_trips`, `test_motif_rejects_unknown_member`, `test_result_added_nails_round_trip`, `test_stop_reason_6_round_trips`, `test_format_stays_1_0` | `core/src/format` |
| B. Motif placement | `core/tests/placement/test_motif.cpp`: `test_hatching_lines_are_centred_and_step_apart`, `test_hatching_parts_stop_at_holes`, `test_hatching_drops_short_parts`, `test_triangulation_ignores_picture_density`, `test_triangulation_outline_sides_are_edges`, `test_squares_spacing_equals_cell_size`, `test_diamonds_edge_within_one_micrometre`, `test_honeycomb_edge_equals_cell_size`, `test_motif_refuses_empty_result`, `test_motif_refuses_above_cap`, `test_motif_is_deterministic` | `core/src/placement/motif.*` |
| C. Pattern strings | `core/tests/path/test_vector_pattern.cpp`: `test_hatching_strings_join_two_nails`, `test_lattice_edges_inside_shape_only`, `test_missing_end_nail_leaves_string_out`, `test_outline_sides_join_consecutive_nails` | `core/src/path/vector_pattern.*` |
| D. Route | `core/tests/path/test_vector_route.cpp`: `test_zigzag_visits_each_part_once`, `test_pairing_is_deterministic`, `test_shared_duplicate_edge_counted_once`, `test_euler_walk_draws_every_string`, `test_joining_strings_counted_as_added` | `core/src/path/vector_route.*` |
| E. Run | `core/tests/path/test_vector_run.cpp`: `test_gpu_engine_refused`, `test_photograph_refused`, `test_parameter_mismatch_names_parameter`, `test_motif_of_other_pattern_refused`, `test_pattern_complete_reports_6`, `test_stop_keeps_strings_drawn`, `test_same_input_same_sequence` | `core/src/path/request.cpp`, `job.cpp` |
| F. Jobs | `core/tests/jobs/test_jobs.cpp`: `test_job_carries_motif_member` | `core/src/path` (job wiring) |
| G. Checkers | Self-test of `tools/check_vector_sequence.py`: rejects a string that crosses the outline, a broken continuity, a forbidden chord | `tools/gen_vector_vectors.py`, `tools/check_vector_sequence.py` |
| H. UI | `tests/ui/scenarios/compute-nails-motif.json` (written, not run) | `ComputeNailsPage.xaml`, `.xaml.cs` |
| I. Docs (docs submodule) | None | ADR 0042, `.loomora` schema, compute.json schema, on a docs branch |

Order: A, B, C, D, E, F, G, H, I. Slice G gives the independent check of spec FR-018. Its admissibility rules come from the spec 006 FR-002 text, not from the core code, so the check stays independent.

## Complexity Tracking

> Filled because the Constitution Check and the format rules require justification.

| Violation | Why Needed | Simpler Alternative Rejected Because |
|-----------|------------|-------------------------------------|
| No version change: the format stays 1.0 while in development (owner decision). New optional members are added without a bump. | FR-019 a needs the motif stored in the layout. FR-019 b needs added nails stored with the result. | Keep the format unchanged and store the motif in a sidecar file: the layout owns its nails and its pattern, so a second file splits one fact in two. |
| Joining strings, a new string kind, allowed by FR-009 as updated | Hatching turns and joins between outline cycles or components have no shared nail, so a duplicate cannot reach them. | Duplicates only (FR-009 literal): hatching cannot zigzag, and holes or several parts are refused. Decided by O-6 (option A). |
| Two pairing algorithms, selected by compute_path.pairing (owner decision). Exact uses LEMON (O-7). | The owner chose both algorithms (spec 010, FR-021). | Greedy only does not give the minimum for the outline with holes or for dense networks, so the owner asked for the exact choice too. |
| ADR 0042 (new record in the docs submodule) | The format change and the placement rule are decisions that the project records (constitution VIII). | No record: breaks the rule that a format change has an ADR. |

## Owner Decisions

All items are decided. The decisions, their options and their dates are in research.md, section 5. The list below is a summary.

The gap items of the task review are decided: D1 to D5 (owner decisions of 2026-12-06, recorded in research.md R-09, R-17 and R-20).

- **O-1** Nail cap for a motif and a run (V3). Decided by the owner: the layout's "Maximum number of nails" field (spec 004, FR-020).
- **O-2** Format version for the new members. Decided by the owner: no version change, the format stays 1.0.
- **O-3** Diamonds: keep the token, or add a rotation member. Decided: keep the token.
- **O-4** Admissibility of short chords (K-1). Decided by the owner: Compute nails refuses the setting and shows the number of strings refused (spec 010, FR-020).
- **O-5** Contour layouts: which nails a run adds for each pattern (C-11). Decided (option A): every pattern except the Eulerian path adds the nails it needs, and keeps the layout's nails.
- **O-6** Joining strings (R-05, R-10, R-11). Decided (option A): joining strings are new strings, counted in `added_strings`.
- **O-7** Library for the exact pairing. Decided by the owner: LEMON, master branch at commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329 (29 July 2020).

## Spec Changes and Open Items

Applied to spec.md on 2026-12-06: the scope sentence, the triangulation `spacing_mm` row, the Motif rows, the format assumption, FR-009, FR-012, FR-016, FR-019 b, FR-021, SC-005 and the LEMON assumption. The matching research items are resolved (C-1, C-2, C-4, C-7, C-9, C-11).

Open items:

- Requirements §2.3: list the Motif choice for the other UIs as postponed (T093).
- Docs submodule: one docs branch for ADR 0042 and the schema changes (T062 to T065). The docs pointer is not moved before the owner's merge decision (project CLAUDE.md).

## ADR 0042 Outline (Proposed, in docs/implementation/adr/)

- **Title**: Vector mode: Motif placement, stop reason 6 and format 1.0.
- **Status**: Proposed. Next free number is 0042.
- **Context**: spec 010, the owner's answer of 2026-12-06, ADR 0028 (closed objects), ADR 0034 (integer micrometres), ADR 0037 (vector mode on solid shapes), ADR 0039 (vector error, proposed), spec 006 FR-018.
- **Decision**:
  1. Placement method `motif` with four Motif placements (research R-03 to R-07).
  2. Optional layout member `motif`, holding the pattern and all its parameters (data-model section 2).
  3. Optional result members: `added_nails`, `added_strings`, `duplicated_strings`, `left_out_strings`.
  4. Stop reason 6 `pattern_complete`.
  5. Format version: stays 1.0, no bump (owner decision).
  6. Joining strings are new strings, counted in `added_strings` (O-6, option A). Every pattern except the Eulerian path adds the nails it needs on a contour layout, and keeps the layout's nails (O-5, option A).
  7. Amendment: ADR 0037 point 3 (the engine accepts vector runs on the CPU, and the Compute path page keeps `VectorDelivered` false) and spec 006 FR-018 (the vector picture type is delivered by spec 010).
- **Consequences**: Files written before this change may stop opening. This is accepted during development (owner decision). compute.json and the `.loomora` schema change in the docs submodule.
- **Alternatives**: The options of O-5 and O-6, not chosen.

## Verification Status

Nothing in this plan is built, run or committed. The plan and its tests are not verified by execution. The commands in quickstart.md run only when the owner asks.
