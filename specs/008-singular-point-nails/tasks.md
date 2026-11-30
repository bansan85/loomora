# Tasks: Nails at the singular points of the picture

**Input**: plan.md, spec.md, research.md, data-model.md, contracts/compute-json.md, quickstart.md

**Execution**: sequential iterations. Every task is run by a sub-agent in its own worktree. Sub-agents of one iteration run in parallel. At the end of each iteration the merges go to master, then the worktrees and branches are removed. No test runs and no `verify.py` run unless the owner orders it.

**Tests**: included, written in the first commit of sub-agent A, before the code (constitution IV).

**Stories**: US1 Solid shapes (P1), US2 Photograph (P2), US3 nails inside the layout (P2), US4 zones follow the placement (P2). They label the tasks; they are no longer the unit of delivery.

## Summary

| Iteration | Sub-agent | Tasks | Model | Branch and worktree |
|---|---|---|---|---|
| 1 Preparation | S1 | T001–T003 | Haiku | `008-singular-point-nails`; `../loomora-008-core`, `../loomora-008-ui`, `../loomora-docs-008` |
| 2 Implementation | A core | T004–T011, T012–T032, T033–T042, T044, T013a, T013b, T017a–T017d, T038b (47) | Sonnet | `008-core`, `../loomora-008-core` |
| 2 Implementation | B UI and tools | T043 (generators), T045–T048, T045a, T045b, T051 (8) | Sonnet | `008-ui`, `../loomora-008-ui` |
| 2 Implementation | C docs submodule | T049, T050 (2) | Haiku | docs branch `008-singular-point-nails`, `../loomora-docs-008` |
| 3 Regeneration and checks | I | merges into master, T043 regeneration | Haiku | `008-singular-point-nails` |
| 4 Open chains along the border | O | T-I4, T-I4a to T-I4c (4) | Haiku | `008-open-chain`, `../loomora-008-open-chain` |
| 5 Final checks (after all iterations) | none (Claude runs them) | T053, T054 | Claude | `c:\r\loomora` |
| End of each iteration | M | T055 | Haiku | `master` |

Claude reports to the owner at the end of each iteration. Model choice: memory rule (Haiku, unless coding is the priority and the context is over 250k tokens, then Sonnet); confirmed at each launch.

## Rules common to every sub-agent prompt

Each prompt states these inline (CLAUDE.md), since the sub-agents do not share this context:

- Every file, comment and commit is in English. Commit titles: Conventional Commits, imperative, at most 50 characters.
- Work only in your worktree and on your branch. Never commit on master, never merge, never push.
- Build directories under `$HOME` (`~/loomora-build/<target>`), never in `/tmp`, never in the Windows tree.
- Compile only. Do not run tests or `tools/verify.py` unless the owner ordered it.
- Touch only the files of your task list; report any other file that seems necessary.
- Read `specs/008-singular-point-nails/spec.md`, `plan.md`, `research.md`, `data-model.md` and `contracts/compute-json.md` first.
- Final report of 25 lines at most: branch, commits, files changed, what compiles, what is not verified.

---

## Iteration 1 - Preparation (sub-agent S1)

**Purpose**: the branch, the spec committed on it, the submodule and the worktrees.

- [X] T001 Create branch `008-singular-point-nails` from master in `c:\r\loomora`; add `specs/008-singular-point-nails/` and `.specify/feature.json` (if tracked); commit `docs: add singular-point nails spec`; no commit on master
- [X] T002 Check out the docs submodule with `git -c protocol.file.allow=always submodule update --init docs/implementation`
- [X] T003 Create the docs branch `008-singular-point-nails` in the docs submodule clone of the iteration 1 worktree (done; removed with that worktree at the end of iteration 1). The worktrees of iteration 2 are created by each sub-agent at its launch.

**Checkpoint**: the three worktrees and the branches exist; the spec is committed on `008-singular-point-nails`.

---

## Iteration 2 - Implementation (three sub-agents in parallel: A, B, C)

### Sub-agent A - core (worktree `../loomora-008-core`, branch `008-core`, Sonnet)

One sub-agent on purpose: its tasks edit the same files (`placement.cpp` in seven tasks, `params.cpp` in three). Splitting them would force merges before the owner's approval.

**Commit 1 - tests first** (`test:` prefix; write the tests, do not run them):

- [X] T004 Write the test of the zones per placement (outline: outer and exclusions; edge, density, mesh: all three) in core/tests/placement/test_params.cpp
- [X] T005 Write the tests of the selection (strongest first, ties by y then x, squared minimum distance, stop at the count) in core/tests/placement/test_singular.cpp
- [X] T006 Write the tests of the layout filter and the nail kinds (boundary within half a pixel of the outer contour, exclusion_boundary, interior; points inside an exclusion dropped) and a shape that crosses the layout contour: only its part inside is used, in core/tests/placement/test_singular.cpp
- [X] T012 [US1] Write the fixture tests for the black square, the five-point star, the T shape, the black cloud, the black cat and a uniform picture (0 nails, reason no_singular), built in code, in core/tests/placement/test_singular.cpp
- [X] T013 [US1] Write the test of the Otsu threshold on a known histogram in core/tests/placement/test_singular.cpp
- [X] T017a [US1] Write the fill test: 40 nails requested on the black cloud, the nails beyond the singular points are spread along the whole outline with equal arc spacing and the minimum distance is kept; and the Photograph fill: a grey picture with a bright cloud, black-and-white threshold 128, the nails beyond the edge corners spread along the shape outline inside the layout, in core/tests/placement/test_singular.cpp
- [X] T020 [US2] Write the tests of the bright rectangle on a dark background, the flat background, the detailed area against the flat area, the disc (its nails are spread along the disc outline, FR-007a), and the Photograph SC-003 check (nails on edge corners within 2% of the larger side), in core/tests/placement/test_singular.cpp
- [X] T021 [US2] Write the test that grey and colour pictures give the same candidates from the adjusted luminance, in core/tests/placement/test_singular.cpp
- [X] T013a [US2] Write the test of the black-and-white conversion at a threshold and of the Otsu default, in core/tests/placement/test_singular.cpp
- [X] T027 [US3] Write the test of a layout with an exclusion zone holding singular points: no nail in the zone, in core/tests/placement/test_singular.cpp
- [X] T028 [US3] Write the test that singular points outside the layout are not moved and give `outside_zone`, in core/tests/placement/test_singular.cpp
- [X] T029 [US3] Write the test that a nail on an exclusion contour is kept with kind `exclusion_boundary`, in core/tests/placement/test_singular.cpp
- [X] T030 [US3] Write the test that two runs with the same inputs give identical nails (SC-005), in core/tests/placement/test_singular.cpp
- [X] T033 [US4] Write the test that a job with a `targets` member opens, the member is ignored and not written back, in core/tests/jobs/test_jobs.cpp
- [X] T034 [US4] Write the test that `complete_compute_nails` adds no `targets` member, in core/tests/jobs/test_jobs.cpp
- [X] T013b [US4] Write the test that `edge.black_white_threshold` is read (0 to 255; absent in an older file means the Otsu default; ignored for Solid shapes) and written back, in core/tests/jobs/test_jobs.cpp and core/tests/placement/test_params.cpp
- [X] T035 [US4] Write the test that the mesh keeps the nodes on the outer and exclusion contours, in core/tests/placement/test_mesh.cpp
- [X] T036 [US4] Write the mesh run test on a layout: contour nodes present, spacing rule kept, in core/tests/placement/test_mesh_run.cpp
- [X] T037 [US4] Replace the SC-007 equal-mass test (near line 356) by a test that the edge method uses no outline mass, in core/tests/placement/test_edges.cpp
- [X] T044 [US4] Update the vectors read by core/tests/placement/test_vectors_005_sections.cpp to the new zones

**Commit 2 - code** (`feat:` prefix):

- [X] T007 Add `kNoSingular` at the end of the `Reason` enum in core/src/placement/placement.hpp and its name `no_singular` in the reason names of core/src/placement/placement.cpp (near line 426)
- [X] T008 Create core/src/placement/singular.hpp: the candidate struct (x_um, y_um, strength, source), the detection declarations for both picture types, the selection declaration; C++11, integer only, header comment as in core/src/placement/edges.hpp
- [X] T009 Implement the selection and the layout filter with the nail kinds in core/src/placement/singular.cpp, so that the singular points are located in the layout as for the other picture-based placements (FR-003)
- [X] T010 Implement the zones per placement in core/src/placement/params.hpp and core/src/placement/params.cpp: one function gives outer, exclusions, interior for a placement; `Params.targets` is filled from it
- [X] T011 Add core/src/placement/singular.cpp to the placement sources and core/tests/placement/test_singular.cpp to the test target in core/CMakeLists.txt
- [X] T014 [US1] Implement the Otsu threshold on the 8-bit luminance histogram (integer) in core/src/placement/singular.cpp
- [X] T015 [US1] Trace the outer and inner boundaries of the ink mask in core/src/placement/singular.cpp; the background is the colour covering the picture border; the shape is the other region (FR-002b), for Solid shapes
- [X] T016 [US1] Implement the sharp corner test (arms of k = 4 pixels, integer 30-degree test, strength `-dot` within each class, larger = sharper turn; corners before extrema) and the curvature extrema (resampled outline, integer turning measure, local maxima above a named floor, an extremum within k pixels of a sharp corner dropped) in core/src/placement/singular.cpp
- [X] T017 [US1] Implement the Solid shapes detection returning sharp corners and curvature extrema as candidates in core/src/placement/singular.cpp
- [X] T018 [US1] Route the edge method to place_singular in core/src/placement/placement.cpp (`method_of`, near line 340)
- [X] T019 [US1] Report `no_singular` when the picture has no shape outline (a uniform picture) in core/src/placement/placement.cpp
- [X] T017b [US1] Implement the outline fill of FR-007a with `place_on_contour` and `allocate_by_length` in core/src/placement/singular.cpp and core/src/placement/placement.cpp, and report the two counts
- [X] T022 [US2] Compute the structure tensor over 5x5 windows of the Sobel gradients of the blurred picture (`gaussian_blur`, `sobel_gradients` of core/src/placement/edges.hpp) in core/src/placement/singular.cpp
- [X] T023 [US2] Compute the response `R = 25*det - trace^2` in 64-bit integers in core/src/placement/singular.cpp
- [X] T024 [US2] Keep only the pixels set in `edge_map()` of the chosen detector (Sobel ignores the thresholds) in core/src/placement/singular.cpp
- [X] T025 [US2] Apply 5x5 non-maximum suppression and the floor on R; the floor is a named constant documented in core/src/placement/singular.hpp; its value is fixed on the reference pictures (the tests assert properties, not an exact value), in core/src/placement/singular.cpp
- [X] T026 [US2] Implement the Photograph detection and dispatch on the picture type in `place_singular` in core/src/placement/placement.cpp
- [X] T017c [US2] Implement the black-and-white conversion at the threshold and the fill outline for Photographs with the border rule, in core/src/placement/singular.cpp
- [X] T017d [US2] Implement the Otsu default and expose it through an additive C API function `loomora_placement_default_threshold` (no LOOMORA_ABI_VERSION change), in core/src/placement/singular.cpp and core/include/loomora_placement.h
- [X] T031 [US3] Apply the layout filter of T009 in `place_singular` in core/src/placement/placement.cpp, counting `outside_zone`
- [X] T032 [US3] Check the tie-break by (y, x) and fix it if the runs differ, in core/src/placement/singular.cpp
- [X] T038 [US4] Remove the reading of `targets` and its refusals (lines 194 to 208) in core/src/placement/params.cpp; the zones come from T010
- [X] T038b [US4] Read and validate `edge.black_white_threshold` (integer 0 to 255; absent means the Otsu default; a value outside 0 to 255 is refused; ignored for Solid shapes), in core/src/placement/params.cpp and core/src/jobs/jobs.cpp
- [X] T039 [US4] Remove `check_targets` (lines 207 to 217) and its call (lines 621 to 622) in core/src/jobs/jobs.cpp
- [X] T040 [US4] Remove the default `targets` in `complete_compute_nails` (lines 733 to 742) in core/src/jobs/jobs.cpp
- [X] T041 [US4] Keep the contour nodes in the mesh accept rule in core/src/placement/mesh.cpp and in `place_mesh` in core/src/placement/placement.cpp (near line 196)
- [X] T042 [US4] Remove `place_edge` (equal mass along the outline) from core/src/placement/outline.cpp and its declaration in core/src/placement/outline.hpp; `place_outline` unchanged

**Checkpoint**: the core compiles (build only, in `~/loomora-build/`); the tests are written and not run.

**Known caveat**: the tests are not seen failing before the code, since they are not run. The order is kept by the two commits.

### Sub-agent B - UI and tools (worktree `../loomora-008-ui`, branch `008-ui`, Sonnet)

- [X] T043 Remove the `targets` member from tools/gen_field_matrix.py, tools/gen_placement_vectors.py, tools/gen_ui_scenarios.py and tools/check_loomora.py, and add `edge.black_white_threshold` (integer 0 to 255) to the compute_nails samples of the singular-point placement in the same four files. Do not regenerate core/tests/format/field_matrix.json here: the regeneration is done in iteration 3, after the merge, if the generator needs the built core
- [X] T045 [US4] Remove the `OuterCheck`, `InnerCheck` and `InteriorCheck` controls and their handlers in ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml and ComputeNailsPage.xaml.cs; the mesh label reads "In a structured mesh"; check that the page text does not state that the placement stays on the outline (FR-005)
- [X] T045a [US4] Add the threshold number box (0 to 255, default from the core function `loomora_placement_default_threshold`, editable), shown for Photograph pictures only, in ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml and ComputeNailsPage.xaml.cs
- [X] T045b [US4] Rename the placement label to "Along the singular points of the image" in the same XAML and in tests/ui/automation-ids.md (the automation id nails.placement-edges-radio does not change)
- [X] T046 [US4] Remove the default `targets` in ui/modern/windows-winui3/Session/JobsEntry.cs
- [X] T047 [US4] Update tests/ui/automation-ids.md: remove the three check box rows and the `MeshTargetsText` row; the `NotSavedText` text and the mesh label change
- [X] T048 [US4] Update tests/ui/scenarios/nails-density-5000.json, nails-outline-200.json, nails-refused-values.json, nails-reopen.json, nails-report-texts.json, disabled-features.json and tests/ui/matrix-values.json: remove the zone check boxes
- [X] T051 Update the edge detection wording of docs/requirements-specification.md §3.4, item 1

### Sub-agent C - docs submodule (worktree `../loomora-docs-008`, docs branch `008-singular-point-nails`, Haiku)

Paths below are relative to the docs repository root.

- [X] T049 Write `adr/0036-singular-point-nails-zones.md` (0036 is the next free number after 0035; check the folder first) superseding ADR 0028, point 1 (the `targets` member), and recording the `edge.black_white_threshold` member
- [X] T050 Remove `targets` from `specs/002-loomora-file-format/contracts/schemas/compute.schema.json` and add `edge.black_white_threshold` (integer 0 to 255) to it

**Checkpoint of iteration 2**: branches `008-core`, `008-ui` and the docs branch are ready.

---

## Iteration 3 - Regeneration and checks (after iteration 2 merged)

- [X] T-I1 Merge the iteration 2 branches into master at the end of the iteration (no gate)
- [X] T-I2 (added in iteration 3) Remove `targets` from the placement run JSON of LayoutsPage.xaml.cs; move the threshold P/Invoke to Native.cs (branch 008-ui-clean, e6d69f8 and f001a9b)
- [X] T-I3 (added in iteration 3) Add the `jobs-edge-no-threshold` matrix variant (edge object without threshold, Otsu default) and regenerate the field matrix (branch 008-regen, c6b8c18 and 768151e)
- [X] T043 (remainder) If `tools/gen_field_matrix.py` needs the built core, build it under `~/loomora-build/` and regenerate core/tests/format/field_matrix.json; otherwise regenerate it with the generator alone
**Checkpoint**: the iteration 3 merges are in master and the field matrix is regenerated.

---

## Iteration 4 - Open chains closed along the picture border (sub-agent O, branch `008-open-chain`)

Owner decision (2026-11-29): a shape cut by the picture border is filled; the picture border continues the shape. Open outline chains are closed along the border before the fill. Fill only: no new singular points.

- [X] T-I4 Close the open outline chains whose two ends lie on the picture border, along the shorter border walk (clockwise on a tie), in core/src/placement/singular.cpp (commit 14eb49c)
- [X] T-I4a Fill the closed chains with the FR-007a fill: `closed_fill_outlines` declared in core/src/placement/singular.hpp and used by `place_singular` in core/src/placement/placement.cpp, which no longer keeps only the closed outlines (commit 473972f)
- [X] T-I4b Write the test of a disc cut by the picture border (40 nails, at least one on the border) in core/tests/placement/test_singular.cpp (commit e6d699e); compiled, not run
- [X] T-I4c Clarify in specs/008-singular-point-nails/spec.md that a shape cut by the picture border is filled (commit 974774e)

**Checkpoint**: `loomora` and `loomora_tests` compile (rc=0). No test run: the owner ordered the checks for the last iteration (iteration 5).

---

## Iteration 5 - Final checks (after all iterations; owner's order, 2026-11-29)

Run once every iteration is finished, as the owner ordered. Nothing here is run before that.

- [X] T053 Run `python tools/verify.py --changed` in `c:\r\loomora` (quickstart.md §3). **Passed** on master `d69a53c` (run 9, 2026-11-30): build core and WinUI OK, ctest 4/4, 18 UI scenarios passed (32 checks, 0 failed), `std` passed in WSL (218.8 s, `tools/verify.py std`). Earlier runs (16e8940, da148e6, 1c18287, 0f46df8, the reruns before d69a53c) are recorded in the iteration 5 and 7 notes.
- [ ] T054 Time one Solid shapes run and one Photograph run on a reference picture and write the results and the UI check in the verdict notes (quickstart.md §4 and §5); no evidence file (verdict note; no requirement). **Timing done** on master `d69a53c`, Release (clang), 1000 by 1000 px, 200 nails, minimum distance 2 mm, edge method (singular points), 5 runs each: Solid shapes median 9.80 ms, Photograph median 31.08 ms (benchmark `core/tests/bench_single_run.cpp`, target `loomora_bench_single_run`). **Open:** the WinUI check (§5) is by hand on the page, by the owner.

**Checkpoint**: T053 passed on master; T054 timing recorded, its WinUI check left to the owner.

---

## Iteration 7 - Fixes and records after the final checks (2026-11-29 and 2026-11-30)

- [X] T-G1 Compile the strict C++11 check in parallel (`tools/check_std.py`, `tools/verify.py` step `std` passes `--jobs`; gcc temporary files under the build directory; guard `tools/test_check_std.py`): 7b61336 (043daba, 030df21). Measured 166 s with up to 8 concurrent `cc1plus`
- [X] T-G2 Drop the unused crop locals `left` and `top` in `core/src/jobs/jobs.cpp` (warnings as errors): 0afdf32 (f73c71c)
- [X] T-G3 Give slow UI steps a wait: compute-path workshop cards (9fb93b1), layouts-add-nail menu item (595992e), spool lists in dependents, large-project and open-valid (d69a53c)
- [X] T-G4 Add a nail inside the zone of the layout (`ui/modern/windows-winui3/Prototype/Pages/LayoutsPage.xaml.cs`, 9283a38) and the `layouts-add-nail` scenario (aeea6fd): fb329a6
- [X] T-G5 Fix the eight UI scenarios that failed in the first full run, including the failures that predate spec 008 (branch `008-fix-ui`: 8a9a5b7, 0c36c28, 89a4374, e9d561f, 0eebc0f, 50b819c, 909b162, f6c890d, ea787d6): fb329a6; the picture type in the basic fixture (d12c4ab) and the open-valid expectation: 1c18287
- [X] T-G6 Fix the two first validation batches (fix-validation: a7f93c4 to 5e87dad, the tie-break restored in c3e4268; fix-validation-2: c6c6bc4 and d12c4ab): da148e6, 1c18287
- [X] T-G7 Add the single-run timing benchmark (3a7890b, 9b4a538): 0f46df8
- [X] T055 (iteration 7) Merge each branch into master with `--no-ff`; remove the worktrees and branches (`008-fix-ui`, `008-timing`, `tools-std-parallel`, `fix-crop-unused`, `fix-workshop-wait`, `fix-layout-menu-wait`, `fix-spool-list-wait`)

- [X] T-G8 Baseline on the commit before spec 008 (`caa076b`, detached worktree, scenarios of the first full run): 7 of 8 fail there too (compute-path, dependents, disabled-features, nails-density-5000, nails-report-texts, open-invalid, roundtrip-matrix); nails-refused-values passes. So these failures predate spec 008. compute-path and disabled-features ran without the untracked fixture `tests/ui/fixtures/path-reference.loomora`, so their baseline failures are not separable from it. Fixed on master anyway (T-G3, T-G5).

**Checkpoint**: master holds every fix; the only validation left is the owner's WinUI check (T054 §5).

---

## Iteration 6 - Fixes after the first final check (sub-agents F and F2: `008-fix-validation`, `008-fix-validation-2`)

- [X] T-F1 Rename the private constant of ImageEditPipeline.cs to `ComputeEntry`: the WinUI build error CS1061 (a7f93c4)
- [X] T-F2 Restore the top-first tie-break (larger `y_um` first, then smaller `x_um`) in core/src/placement/singular.cpp, and the test expectation (c3e4268, 253e2eb)
- [X] T-F3 Spread the outline fill between the nails, in core/src/placement/placement.cpp (c46b8b1); compiled, not run
- [X] T-F4 Update the test expectations to the spec: outline kept in the layout zone (6b6b4bc), contour nodes accepted (b7d2afe), `no_singular` for a uniform picture (64cae5c), interior nails outside an exclusion accepted (4299057), no `targets` member (5e87dad)
- [X] T-F5 Accept the exclusion contour nodes in the refinement test (c6c6bc4)
- [X] T-F6 Add the picture type to the basic fixture of the UI scenarios (d12c4ab, tools/gen_ui_scenarios.py)
- [X] T055 (iteration 6) Merge `008-fix-validation` (da148e6) and `008-fix-validation-2` (1c18287) into master with `--no-ff`; remove their worktrees and branches

**Checkpoint**: the fixes are in master; the failures listed under T053 remain open.

---

## End of each iteration

- [X] T055 (new) Merge `008-singular-point-nails` into master in `c:\r\loomora` with `--no-ff`; merge the docs branch into the docs repository's master with `--no-ff`; sync the submodule pointer on master; remove the worktrees `../loomora-008-core`, `../loomora-008-ui`, `../loomora-docs-008` and the branches `008-core`, `008-ui` and the docs branch (done at each iteration end)

---

## Dependencies & Execution Order

- Iterations run one after another: 1, then 2, then 3, then 4, then 5 (final checks).
- Inside iteration 2, sub-agents A, B and C run in parallel: they touch disjoint files and separate branches.
- A is one sub-agent: its tasks share `placement.cpp` and `params.cpp` (see its header).
- Iteration 3 needs A and B merged (for T043 regeneration) and the docs branch merged.

## Notes

- Lot counts: iteration 1 = 3 tasks; iteration 2 = 47 (A) + 8 (B) + 2 (C) = 57; iteration 3 = T-I1 to T-I3 and the T043 remainder (5); iteration 4 = 4 (T-I4, T-I4a to T-I4c); iteration 5 = T053, T054 (2); end of each iteration = 1 (T055).
- New task IDs since the first version: T013a, T013b, T017a to T017d, T038b, T045a, T045b; T055 is the master merge the constitution requires.
- The tests of A are written first and not run: their failure before the code is not observed.
