# Tasks: Vector Path Computation (CPU)

**Input**: Design documents from `specs/010-vector-path-cpu/` (spec.md, plan.md, research.md, data-model.md, contracts/, quickstart.md)

**Prerequisites**: plan.md (required), spec.md (required for user stories). The owner decisions of research section 5 are recorded (2026-12-06, option A each).

**Tests**: Mandatory. The project develops test-first (project CLAUDE.md, TDD rule, constitution IV). The tests are written in iteration 1, before the code they test. They are run in iteration 6 only.

**Organization**: Tasks are grouped in six sequential iterations. The tasks of one iteration touch different files and need nothing from each other, so they run in parallel. A task waits only for earlier iterations. Validation and test-run tasks are in iteration 6 and block no other task.

Paths are relative to the worktree root `C:/r/loomora-vector-path-cpu/`. A test name marked "(proposed)" is not in plan.md.

## Status (restart point, 2026-12-07)

Run of the `speckit-implement` command with sub-agents. Decisions and open questions: `C:/r/loomora/question.md` (outside git, items Q1 to Q23). Checkboxes below are ticked only after the work is merged into `feat/vector-path-cpu`.

**Iteration 1: done and merged into `master`.** Nothing was built and no test was run (TDD rule, owner order).

| Tasks | Branch | Commits | Worktree |
|---|---|---|---|
| T001 (done in the feature worktree, no commit), T002 (done before) | feat/vector-path-cpu | c3ab277, 90bae1c, e0c96f7 (before this run) | C:/r/loomora-vector-path-cpu |
| T005 | feat/vp-lemon-target | 0f07e1d | C:/r/loomora-vp-lemon-target |
| T008, T010, T021 | feat/vp-motif-tests | 8715ff6, b1290f4 | C:/r/loomora-vp-motif-tests |
| T009, T027, T049 | feat/vp-jobs-cmake-fuzz | 8fdc3d8, 2e029ad, c709d19 | C:/r/loomora-vp-jobs-cmake-fuzz |
| T022, T048, T031a (2 tests) | feat/vp-pattern-tests | 8986b40 | C:/r/loomora-vp-pattern-tests |
| T023, T057 | feat/vp-route-tests | 0548c61 | C:/r/loomora-vp-route-tests |
| T024, T024a to T024d, T047, T056 | feat/vp-run-tests | b0e294e | C:/r/loomora-vp-run-tests |
| T025 | feat/vp-checker-selftest | b14fb2d | C:/r/loomora-vp-checker-selftest |
| T026, T050 | feat/vp-scenario-json | edc7c0b, 14f9df3 | C:/r/loomora-vp-scenario-json |
| T044 | feat/vp-vector-fixture | d5b3207 | C:/r/loomora-vp-vector-fixture |
| T093 | feat/vp-requirements | 6990779 | C:/r/loomora-vp-requirements |
| T003, T062, T063, T064, T065 | docs repo, branch feat/vector-path-cpu | 0a70dbe, d3d7f01 | C:/r/loomora-docs-vp |

Done: the 11 sub-agent branches are merged into `feat/vector-path-cpu` (`--no-ff`). The feature branch is then rebased onto `master` c0bb1db, which gained the spec 009 GPU work since the branch was cut (`--rebase-merges`). The commits of the feature branch have new SHAs; the table keeps the SHAs of the sub-agent branches.

Iteration 1 complete (second run, 2026-12-07): the Q23 reader fix is merged (branch `feat/vp-it1-reader`, commit 9f22fde1, test only), the iteration 1 tasks are ticked, the docs branch is merged into docs `master` (95599f5), and the feature branch is merged into `master`. The sub-agent branches and worktrees of iteration 1 are deleted. Decisions: `C:/t/question.md` (the earlier `C:/r/loomora/question.md` is no longer present).

Iteration 2 complete: branches feat/vp-it2-motif (6ff6d4f7), feat/vp-it2-result (66aad8bb), feat/vp-it2-canvas (6216c6a2) and feat/vp-it2-checker (f6478f6b) are merged into the feature branch, and the iteration 2 tasks are ticked. Nothing was built or tested. Iteration 3 complete: branches feat/vp-it3-motif (dc9e1a32), feat/vp-it3-layout (d2229e07), feat/vp-it3-jobs (42e58fd6), feat/vp-it3-pattern (bb56a664) and feat/vp-it3-route (fc92d3e1) are merged into the feature branch, and the iteration 3 tasks are ticked. Nothing was built or tested. Iteration 4 complete (merged into master): branches feat/vp-it4-placement (0b16c813), feat/vp-it4-json (d7fc3311), feat/vp-it4-run (c3dd36db), feat/vp-it4-exact (8a244e0a) and feat/vp-it4-request (3f9b9cdd) are merged into the feature branch, and the iteration 4 tasks are ticked. Known gaps carried forward: the contour run (T046) adds no nail yet; the kind of each step is not yet stored in the sequence file (outside the iteration 4 scope); test_pattern_complete_reports_6 is checked in iteration 6. Nothing was built or tested. Iteration 5 complete: branches feat/vp-it5-motif (4a99c3bb), feat/vp-it5-contour (637e23ba), feat/vp-it5-refusal (71f6ef80) and feat/vp-it5-page (78b4a021) are merged, then the fix-ups feat/vp-it5b-shape (dc8f0b88), feat/vp-it5b-kind (4ead99ab) and feat/vp-it5b-motifstore (de843731). The iteration 5 tasks are ticked. Open items carried to iteration 6: the test helper of four picture-shape tests calls loomora_path_validate, which cannot see the picture (question Q19); the method key and nail_diameter_mm (Q17); the Q16 candidate rule on a layout nail; the check and validate entries do not handle motif requests. Nothing was built or tested. Iteration 6 starts from `master`.

Iteration 6 (branch feat/vp-it6-test): the read-only checks are done and ticked where they pass. The test run (T096) ran on WSL Ubuntu-26.04 (g++ 15.2, Release): the full Catch2 suite has 1067 cases, 1066 pass. Still failing, waiting for the owner (questions Q20 and Q21 in C:/t/question.md): the triangulation reference vectors (27 nails against 45: the fixture uses a jittered grid, the product uses Poisson points, R-06), and the two_squares cases (the placement input takes one outline). Not run here: T069 to T082, T005a, T091, the WinUI 3 build. T089 fails on the 51-character subject e27fa052 and on the default merge subjects of the iteration 1 history. Final state of iteration 6 (2026-12-07): Q20 applied (triangulation checked by outline nails, outline sides and properties), Q21 applied as a whole-picture placement (SolidShape holds all outer rings, no ABI change), Q22 accepted. The full loomora_tests suite passes (1071 cases), the [path] tag passes (225), the reference vectors pass for every case. verify.py all was not run again after these fixes, so T096 stays open. T098 stays open for the Compute nails refusal display, which needs the Windows UI. The owner accepted the triangulation check with its retry (ignoring nails the segment cannot see); no measurement was made, and verify.py all is not run for this iteration by the owner's decision.

## Format: [ID] [Story] Description

- **[Story]**: US1, US2 or US3, used only in the user story tasks
- Each description names the exact file path and the action: Create, Edit, Write (tests) or Check (read only)
- The parallel marker is dropped: every task of an iteration can run in parallel. Merged tasks appear as sub-bullets `(merged)` under the lead task, with their original text.

## Path Conventions

- Backend: `core/src/` (library `libloomora`, C++11), tests in `core/tests/`, C API headers in `core/include/`
- Host tools: `tools/` (Python 3.8 or later, standard library only)
- Windows UI: `ui/modern/windows-winui3/Prototype/Pages/`
- Scenarios: `tests/ui/scenarios/`
- Docs submodule: `docs/implementation/` (separate repository)

---

## Iteration 1: Tests, fixtures, setup and docs

**Waits for**: nothing.

**Purpose**: write the tests and fixtures before the code, check the LEMON pin and licence, add the LEMON target, and draft the docs records.

- [x] T002 Pin LEMON as the submodule `third_party/lemon` (D4). Repository: https://github.com/bansan85/lemon.git, branch `master`, commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329 (Git conversion of the Mercurial revision a278d16bd2d0, 29 July 2020). Done in commit c3ab277 (`chore: pin LEMON as third_party/lemon`), submodule at 38f64dd324c7a6c4d08fca0f75e54700e5e56329.
- [x] T001 Check the submodules of the worktree. The build reads `docs/implementation`, `third_party/triangle`, `third_party/catch2`, `third_party/clipper2`, `third_party/nanoflann`, `third_party/rapidjson` and `third_party/zlib`. For each one that is empty, run `git -c protocol.file.allow=always submodule update --init <path>` from the worktree. Add `-c submodule.<name>.url=<main-checkout>/<path>` when the submodule is cloned from the main checkout (global rule 12).
- [x] T005 Edit `core/CMakeLists.txt` to add the target `loomora_lemon`. It is a STATIC library with the `.cc` files chosen from the LEMON matching sources at the pinned commit, or an INTERFACE target if there are none. Its include directories are `third_party/lemon` and the build directory that holds the generated `lemon/config.h`. That file is produced by `configure_file` from `third_party/lemon/lemon/config.h.in`, with the checks of LEMON's own `lemon/CMakeLists.txt`, so the configure step runs for every backend target. Set `CXX_STANDARD 11`, `CXX_STANDARD_REQUIRED ON` and `CXX_EXTENSIONS OFF` on the target, as `loomora` has them. Link it to the backend with `target_link_libraries(loomora PRIVATE loomora_lemon)`. Do not set `CMAKE_CXX_STANDARD` globally.
- [x] T008 Write `core/tests/format/test_motif_member.cpp` with `test_layout_motif_round_trips` (a layout with a hatching motif is written and read back equal), `test_motif_rejects_unknown_member` (a motif object with an unknown member is refused with code `foreign_member`), `test_result_added_nails_round_trip` (`added_nails`, `added_strings`, `duplicated_strings` and `left_out_strings` are written and read back), `test_stop_reason_6_round_trips` (stop reason 6 reads back as `pattern_complete`) and `test_format_stays_1_0` (the written format version is 1.0). Model the file on `core/tests/format/test_roundtrip.cpp`. No CMake edit is needed, because `format/test_*.cpp` is globbed.
- [x] T009 Edit `core/tests/jobs/test_jobs.cpp` and add `test_job_carries_motif_member` (the motif of the layout reaches the job), `test_pairing_defaults_to_greedy_local` (proposed: an absent `pairing` gives `greedy_local`) and `test_pairing_rejects_unknown_token` (proposed: a `pairing` value other than `greedy_local` or `exact` is refused). The tests of T019 are written here too, in the same file: `test_pairing_on_hatching_refused_foreign_member` and `test_pairing_on_eulerian_path_refused_foreign_member` (proposed). T019 holds their implementation.
- [x] T010 Write `core/tests/placement/test_motif.cpp` (new file, globbed by CMake) with the rule tests of the foundation: `test_motif_refuses_value_out_of_range` (proposed), `test_motif_refuses_more_than_three_decimals` (proposed), `test_motif_refuses_foreign_member` (proposed), `test_motif_absent_member_takes_default` (proposed), `test_motif_refuses_step_below_string_diameter` (V1, proposed), `test_motif_refuses_cell_below_min_distance` (V2, proposed), `test_motif_refuses_above_cap` (V3), `test_motif_refuses_empty_result` (V4), `test_motif_mismatch_names_parameter` (V5, proposed) and `test_motif_mismatch_names_pattern` (V5b, proposed).
  - (merged) T021 [US1] Edit `core/tests/placement/test_motif.cpp` and add the placement tests `test_hatching_lines_are_centred_and_step_apart`, `test_hatching_parts_stop_at_holes`, `test_hatching_drops_short_parts`, `test_triangulation_ignores_picture_density`, `test_triangulation_outline_sides_are_edges`, `test_squares_spacing_equals_cell_size`, `test_diamonds_edge_within_one_micrometre`, `test_honeycomb_edge_equals_cell_size` and `test_motif_is_deterministic`. The hatching case is the 50 mm solid square with 40 nails on its outline (spec US1, scenario 1, and quickstart section 1).
- [x] T022 [US1] Write `core/tests/path/test_vector_pattern.cpp` with `test_hatching_strings_join_two_nails`, `test_lattice_edges_inside_shape_only`, `test_missing_end_nail_leaves_string_out` and `test_outline_sides_join_consecutive_nails`. Tag each TEST_CASE `[path]`, because `core/tests/CMakeLists.txt` runs the `[path]` tag as `loomora_path`. Also add `test_triangulation_adds_no_point` and `test_triangulation_outline_sides_on_c_shape` (proposed, the tests of T031a), in the same file. T031a holds their implementation.
  - (merged) T048 [US2] Edit `core/tests/path/test_vector_pattern.cpp` and add `test_refused_string_count_matches_admissibility` (proposed): the number of strings refused under FR-002 equals the number that the route would refuse (FR-020).
- [x] T023 [US1] Write `core/tests/path/test_vector_route.cpp` with `test_zigzag_visits_each_part_once`, `test_pairing_is_deterministic`, `test_shared_duplicate_edge_counted_once`, `test_euler_walk_draws_every_string` and `test_joining_strings_counted_as_added`. Tag each TEST_CASE `[path]`. Also write the expected pairing of the 2-opt local exchanges of T038 here (D1): for two pairs (a, b) and (c, d), the re-pairings (a, c) with (b, d) and (a, d) with (b, c) are tested, the one that lowers the total length is kept, if any, and the exchanges repeat until none lowers it. The pairs are scanned in index order. Add the test `test_two_opt_exchange_on_pairs` (proposed). The test uses four odd nodes A, B, C and D at 0, 1000, 1100 and 2100 µm on one line. Greedy pairing gives B-C (100 µm) and A-D (2100 µm), 2200 µm in total. The exchange gives A-B and C-D, 2000 µm in total, and the test expects that pairing.
  - (merged) T057 [US3] Edit `core/tests/path/test_vector_route.cpp` and add the proposed tests `test_exact_pairing_matches_brute_force` (on small graphs, the total weight equals the minimum found by enumeration) and `test_exact_and_greedy_both_report_doubled_strings` (FR-021).
- [x] T024 [US1] Write `core/tests/path/test_vector_run.cpp` with `test_vector_matches_reference_vectors` (the pattern strings of each pattern on each reference picture equal the set of T044, and the sequence passes the invariants of T043: the 50 mm square, the square with one hole and two separate squares, of quickstart Q-10 and Q-14), `test_contour_run_leaves_layout_unchanged` (proposed) and `test_contour_run_returns_added_nails` (proposed, for FR-019 b, O-5 is decided: option A, see T046). Tag each TEST_CASE `[path]`.
  - (merged) T024a [US1] Edit `core/tests/path/test_vector_run.cpp` and add `test_residual_error_is_transmittance_error` (proposed): the residual error of a vector run is the transmittance error of ADR 0039 point 4 over the pixels of the shape (FR-011), on a reference picture with a known layer count. Tag the TEST_CASE `[path]`.
  - (merged) T024b [US1] Edit `core/tests/path/test_vector_run.cpp` and add `test_step_records_winding_and_spool` (proposed): each step holds its winding direction and its spool (FR-010), and a stored result reads back the same values. Tag the TEST_CASE `[path]`.
  - (merged) T024c [US1] Edit `core/tests/path/test_vector_run.cpp` and add `test_progress_carries_result_counts` (proposed): each progress report during a run carries the same counts as the final result (FR-016). Tag the TEST_CASE `[path]`.
  - (merged) T024d [US1] Edit `core/tests/path/test_vector_run.cpp` and add `test_close_generated_nail_string_left_out` (proposed): a candidate nail closer than the layout minimum distance to a layout nail is not added, and the string that needs it is left out and counted in `left_out_strings` (FR-019 b, FR-008). Tag the TEST_CASE `[path]`.
  - (merged) T047 [US2] Edit `core/tests/path/test_vector_run.cpp` and add `test_gpu_engine_refused` (code `gpu_engine`, reason "vector runs on the CPU only", and `auto` and `cpu` run on the CPU), `test_photograph_refused` (`not_solid_shapes`), `test_parameter_mismatch_names_parameter` (`parameter_mismatch`, the reason names `angle_deg`), `test_motif_of_other_pattern_refused` (`motif_of_other_pattern`, "the layout is the motif of hatching, not of triangulation"), and the proposed tests `test_pattern_not_vector_refused` (fill_pattern `none`), `test_no_solid_shape_refused`, `test_no_nail_in_shape_refused`, `test_start_nail_missing_refused`, `test_no_string_fits_refused` (with its detail text), `test_run_step_below_diameter_refused`, `test_run_nail_cap_exceeded_refused` and `test_run_foreign_member_refused`.
  - (merged) T056 [US3] Edit `core/tests/path/test_vector_run.cpp` and add `test_pattern_complete_reports_6`, `test_stop_keeps_strings_drawn` (Stop is requested from a callback after step k, so the test uses no wall clock: the run ends after step k and keeps exactly steps 1 to k), `test_same_input_same_sequence` (two runs give identical steps), and the proposed tests `test_line_limit_stops_with_reason_1` and `test_length_limit_stops_with_reason_2` (edge case "Limit reached early"). The one-second bound of SC-005 is checked on the bench (T096).
- [x] T025 [US1] Edit `tools/check_vector_sequence.py` and write the cases of its `--selftest` first: one sequence whose string crosses the outline (must be rejected), one sequence with a broken continuity (a step whose `from` is not the previous `to`), and one sequence with a string that breaks the admissibility rule of spec 006 FR-002. The checker takes its rules from the spec text, not from the core code, so it stays independent. Standard library only.
- [x] T026 [US1] Write `tests/ui/scenarios/compute-nails-motif.json` with the hatching motif at 45 degrees and step 5 mm of quickstart Q-1. Written, not run. First check whether `tools/gen_ui_scenarios.py` produces the scenario files. If it does, add the scenario to the generator and do not write the JSON by hand.
  - (merged) T050 [US2] Edit `tests/ui/scenarios/compute-nails-motif.json` (written in T026) and add the refusal cases: a step of 0.5 mm (`parameter_out_of_range`), a step of 100 mm (`no_string_fits`), a cell size below the minimum distance (`cell_below_min_distance` with the refused count) and a value with four decimals (`too_many_decimals`). Written, not run. If T026 used the generator, add the cases there.
- [x] T027 [US1] Edit `core/tests/CMakeLists.txt` and add `path/test_vector_pattern.cpp`, `path/test_vector_route.cpp` and `path/test_vector_run.cpp` to the explicit list of path tests in `target_sources(loomora_tests ...)` (lines 148 to 166). The path tests are not globbed. Also add the compile definition `VECTORS_010_JSON` for `loomora_tests`, in the same form as `VECTORS_005_JSON` (line 218), for the fixture of T044.
- [x] T044 [US1] Edit `tools/gen_vector_vectors.py` and write `core/tests/vectors-010.json` (proposed name, not in plan.md) with the reference vectors of FR-018 for the reference pictures of T024: the 50 mm square, the square with one hole, and two separate squares (quickstart Q-10 and Q-14). For each pattern and picture, the vectors hold the placed nails and the unordered set of pattern strings, as pairs of nail indices. They do not hold the step order or the counts: T043 checks those by invariants. Compute the vectors with Python and the standard library only, independently of the C++ code. The triangulation vectors come from a brute-force Delaunay triangulation written in Python in `tools/gen_vector_vectors.py` (D5). That Python code is test-only and is not shipped. Running the generator writes this fixture. It runs no product test.
- [x] T049 [US2] Edit `core/fuzz/fuzz_path_request.cpp` (not in plan.md) and add the vector mode, the `fill_pattern` objects and the motif member to the fuzz input, so that the parser of untrusted request and file values is fuzzed (global rule 9).
- [x] T062 Create `docs/implementation/adr/0042-vector-mode-motif-and-format.md` (status Proposed, and the next free number is checked at that time). Follow the outline of plan.md ("ADR 0042 Outline"): context of spec 010, the six decisions, the consequences (files written before this change may stop opening, owner decision of 2026-12-06), the alternatives of O-5 and O-6, and the LEMON licence and commit of T002 and T003. The record states that it amends ADR 0037 point 3 and spec 006 FR-018, which say that the vector mode is refused or not delivered.
  - (merged) T003 Read the licence file at the pinned commit of `third_party/lemon` (`LICENSE`, expected to be the Boost Software License 1.0. Confirm the name and the terms at that commit). Check that its terms are compatible with the project (global rule 12). Record the licence name and the commit hash in the commit message of T002 and in the ADR draft of T062. If the terms are not compatible, record the incompatibility in the ADR and in the report (T097). No other task waits for it.
- [x] T063 Edit `docs/implementation/specs/002-loomora-file-format/contracts/schemas/layout.schema.json` and add the optional closed object `motif` (the pattern and the parameter objects of data-model.md section 2). The format version stays 1.0.
- [x] T064 Edit `docs/implementation/specs/002-loomora-file-format/contracts/schemas/result.schema.json` and add `added_nails`, `added_strings`, `duplicated_strings` and `left_out_strings`, and the stop reason value 6 `pattern_complete`.
- [x] T065 Edit `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json` and add `compute_path.pairing` (`greedy_local`, the default, and `exact`) and the members of the vector request of contracts/vector-run.md section 1.
- [x] T093 Edit `docs/requirements-specification.md` in this worktree (main repository). In section 2.3, add the Motif placement choice (Compute nails) as a postponed function for the platforms other than Windows Modern (WinUI 3), following the format of the existing postponed rows of that section. No phase number is written, because the spec gives none. Check that the row exists after the edit.

---

## Iteration 2: Shared value types, format members, stop reason 6, checker and residual error

**Waits for**: iteration 1.

**Purpose**: define the motif value types, the closed refusal codes, the format members and stop reason 6, the independent checker and the residual error.

- [x] T011 Edit `core/src/placement/motif.hpp` and define the motif types. An `enum class` for the pattern (`hatching`, `triangulation`, `polygonal_patterns`), an `enum class` for the polygon shape (`squares`, `diamonds`, `honeycomb`), one parameter struct per pattern with its lengths in integer micrometres (ADR 0034), and one value type `Motif` that holds one pattern and all its parameters. The motif holds no coordinate (data-model.md E-3). Document each type and its contract (project rule: public API documented). Also define the value types shared by the placement and string tasks: a nail (`index`, `x_um`, `y_um`, integer micrometres) and the placement result (nails, edges, `dropped_lines`). Also define the graph type (nodes and edges with integer micrometre lengths), so that the string and route code of iteration 3 takes it as an input value.
  - (merged) T007 Module files of this feature. motif.hpp is created here. motif.cpp is created by T012, vector_pattern.hpp and .cpp by T031a, vector_route.hpp and .cpp by T037. The test tools tools/check_vector_sequence.py (T025) and tools/gen_vector_vectors.py (T044) are created in iteration 1. Read architecture.md section 1 before the first new file. Each file gets its content in the task that names it.
  - (merged) T013 Edit `core/src/placement/motif.hpp` and `core/src/placement/motif.cpp` and add one closed `enum class` of refusal codes, with its reason texts (data-model.md section 3). The closed list is `gpu_engine`, `not_solid_shapes`, `no_solid_shape`, `no_nail_in_shape`, `pattern_not_vector`, `parameter_out_of_range`, `too_many_decimals`, `foreign_member`, `step_below_string_diameter`, `cell_below_min_distance`, `nail_cap_exceeded`, `no_string_fits`, `parameter_mismatch`, `motif_of_other_pattern`, `start_nail_missing` and `unknown_token`. The enum sits in `motif.hpp`, so that the path module can use it too. The reason texts are filled in by the checks of T014 and T051 to T054. The texts for the codes outside V1 to V6, verbatim, are listed here. `gpu_engine`: "vector runs on the CPU only." `not_solid_shapes`: "the picture is not solid shapes." `no_solid_shape`: "no solid shape lies in the layout." `no_nail_in_shape`: "no nail of the layout lies in the shape." `pattern_not_vector`: "fill_pattern `<token>` is not a vector pattern: choose hatching, triangulation, polygonal_patterns or eulerian_path." `parameter_out_of_range`: "`<member>` (`<value>` `<unit>`) is outside the range `<min>` to `<max>` `<unit>`." `too_many_decimals`: "`<member>` has more than 3 decimals." `foreign_member`: "`<member>` is not a member of `<pattern>`." `unknown_token`: "`<member>` value `<value>` is not one of `<list>`."
- [x] T016 Edit `core/src/format/model/result.hpp` and `core/src/format/model/result.cpp` and add the result members of research R-17 and contracts/vector-run.md section 3: `added_nails` (a list of nails with `index`, `x_um`, `y_um`, where the index continues after the layout's last index), and the integer counts `added_strings`, `duplicated_strings` and `left_out_strings`, each 0 when none. Contract, verbatim: "`added_nails` | List of E-8 entries. Empty list when the run added nothing."
- [x] T018 Edit `core/src/path/job.hpp` (the stop reason enumeration and its comment, which lists 1 to 5) and `core/src/c_api_path.cpp` (the `names` array of stop reasons, which ends at `"user"`, index 5). Append `pattern_complete` as value 6. Document the token in `core/include/loomora_path.h`. A vector run never returns 4 `no_improvement` (research R-12, C-7 decided).
- [x] T042 [US1] Edit `core/src/path/canvas.cpp` and add the residual error of a vector run (FR-011): the transmittance error of ADR 0039 point 4, computed over the pixels of the shape. Reuse the error code of the photographic run in this file, and add no second error formula.
- [x] T043 [US1] Edit `tools/check_vector_sequence.py` and implement the independent checker (FR-018). It reads one stored sequence file and checks FR-002 (admissibility of spec 006), FR-003 (containment, with the 1 µm tolerance of R-13) and FR-009 (continuity). The `--selftest` cases of T025 are its acceptance tests. Standard library only.

---

## Iteration 3: Motif rules, layout member, job plumbing, vector strings and vector route

**Waits for**: iteration 2.

**Purpose**: Motif rules, layout member, job plumbing, vector strings and vector route. Each task takes its input as values of the types defined in iteration 2 and calls no function written by another task of this iteration. Integration is checked in iteration 6.

- [x] T012 Edit `core/src/placement/motif.cpp` and add the parsing and checking of the motif members, as a pure function without I/O. The rows below are data-model.md section 2, cells verbatim (Member, Type and range, Default, Unit, Role):
  - `hatching`, `angle_deg`: "number, 0 to 180", default 45, "degree", "Direction of the lines, from the horizontal axis of the frame."
  - `hatching`, `step_mm`: "number, 1 to 100, and at least the spool string diameter (V1) and the layout minimum distance (V2, FR-020)", default 5, "mm", "Distance between consecutive lines."
  - `triangulation`, `spacing_mm`: "number, 1 to 100, and at least the layout minimum distance (V2)", default 10, "mm", "Nail spacing on the outline and inside. It sets the triangle size. Spec table says none (C-1)."
  - `polygonal_patterns`, `shape`: "token: `squares`, `diamonds`, `honeycomb`", default `squares`, "none", "Shape of the cells."
  - `polygonal_patterns`, `cell_size_mm`: "number, 1 to 100, and at least the layout minimum distance (V2)", default 10, "mm", "Edge length of a cell, and spacing of the lattice nails."
  - `eulerian_path`, no member: "none", default "none", "none", "No parameter. The nails come from the outline (R-08)."

  Rules that apply to every member, verbatim: "Absent member: the default applies (C-9). A motif always stores every member." "Number format (proposed): mm with at most 3 decimals, which is 1 µm. Refused with code `too_many_decimals`." "Member not in the table, or a member of another pattern: refused with code `foreign_member`." "`seed` is stored and not read by any pattern of this feature (spec)."

  Convert mm to integer µm with the rounding of research R-13. The V1 and V2 lower bounds are checked by the merged task below, not here.
  - (merged) T014 [US1] Edit `core/src/placement/motif.cpp` and add the shared rule checks V1 to V6 as pure functions. Each returns the code and the detail, or success. They take values or counts, never a file. The rule column of data-model.md section 3, verbatim: V1 `step_below_string_diameter`: "`hatching.step_mm` is below the spool string diameter, so strings would overlap." Reason: "`hatching.step_mm` (`<step>` mm) is below the spool string diameter (`<d>` mm)". V2 `cell_below_min_distance`: "`step_mm`, `cell_size_mm` or `spacing_mm` is below the layout minimum distance (`min_distance_mm`). It is refused at Compute nails, with the number of strings refused (FR-020)." Reason: "`<member>` (`<value>` mm) is below the layout minimum distance (`<d>` mm)". V3 `nail_cap_exceeded`: "The motif, or the layout plus the added nails, has more nails than the cap. The cap is the layout's Maximum number of nails (spec 004, FR-020). The format warning at 100000 nails is not a cap." Reason: "the motif needs `<n>` nails, above the limit of `<cap>` (run: the run needs `<n>` nails)". V4 `no_string_fits`: "No string of the pattern fits the shape. Details: a hatching step with no line, a lattice with no edge inside, triangulation with fewer than 3 nails, an outline cycle with fewer than 2 nails." Detail texts, verbatim: "no line of hatching crosses the shape at this step", "no lattice edge lies inside the shape", "triangulation needs at least 3 nails, found `<n>`", "an outline has fewer than 2 nails". Reason: "no string of the pattern fits the shape: `<detail>`". V5 `parameter_mismatch`: "A run parameter differs from the stored motif." Reason: "the motif was made with `<member>` = `<motif value>`, the run asks for `<run value>`: make a new motif in Compute nails". V5b `motif_of_other_pattern`: "The layout is the motif of another pattern (FR-019 a)." Reason: "the layout is the motif of `<p>`, not of `<q>`". V6 `start_nail_missing`: "The start nail is not a nail of the layout." Reason: "start nail `<i>` is not a nail of the layout".
- [x] T015 Edit `core/src/format/model/layout.hpp` and `core/src/format/model/layout.cpp` and add the optional member `motif` to the layout record, holding the value type of T011. Contract, verbatim (contracts/motif-layout.md section 1): "An optional object in the layout record. An absent `motif` means a contour layout or a layout placed by an existing method." and "The object is closed. Any other member is refused with code `foreign_member` (ADR 0028)." At most one motif per layout. No default is written to the file.
- [x] T019 Edit `core/src/jobs/jobs.cpp` and accept `compute_path.pairing`. Row of data-model.md section 2, verbatim: "`compute_path` (graph patterns) | `pairing` | token: `greedy_local`, `exact` | `greedy_local` | none | Pairing of doubled strings (R-09). `exact` uses LEMON (O-7). Triangulation and polygonal_patterns only. Other patterns refuse it with `foreign_member` (D3)." The closed list is `greedy_local` and `exact`, and the default `greedy_local` applies when the member is absent. Only triangulation and polygonal_patterns read it. A request that gives `pairing` for hatching or eulerian_path is refused with `foreign_member`, as for a member of another pattern (D3). Its tests are written in T009 (iteration 1). The exact algorithm is in T059.
  - (merged) T020 Edit `core/src/path/job.hpp` and `core/src/path/job.cpp` (after T018), and `core/src/jobs/jobs.cpp` (after T019), so that the layout motif and the `pairing` value travel from the request to the job. No run logic yet.
- [x] T031a [US1] Edit `core/src/path/vector_pattern.cpp` and call the Triangle library from `third_party/triangle` to compute the Delaunay triangulation of the nails, without refinement and without added points (D5, FR-002). Pass each outline cycle, the outer outline and each hole, as constrained segments between its consecutive nails, so that every outline side between two nails is an edge (FR-005, K-3). Its tests are written in T022 (iteration 1).
  - (merged) T033 [US1] Create the content of `core/src/path/vector_pattern.hpp` and `core/src/path/vector_pattern.cpp`: the hatching strings. Each hatching part is one string joining its two nails. Keep the string only if the admissibility rule of spec 006 FR-002 in `core/src/path/admissibility.hpp` accepts it, and its length is at least the layout minimum distance (V2).
  - (merged) T034 [US1] Edit `core/src/path/vector_pattern.cpp` and add the strings of triangulation and of the lattices. Each triangulation edge of T031a is a candidate string. Each lattice edge of T032 is kept when it lies inside the shape or on its outline, with the 1 µm tolerance (K-2). Each candidate passes the check of T033. A string whose end nail is missing from the layout is left out and counted in `left_out_strings` (FR-008).
  - (merged) T035 [US1] Edit `core/src/path/vector_pattern.cpp` and add the Eulerian outline strings (research R-08, R-10). Each side of an outline cycle between two consecutive nails of the layout is a string. The outer outline and each hole are separate cycles. The nails come from the layout, because the Eulerian path has no motif.
- [x] T037 [US1] Edit `core/src/path/vector_route.cpp` and add the zigzag route of hatching (research R-05). Visit the parts in line order, then by position along the line. Draw each part from its end nearer to the current nail to its other end. The move from the last end to the entry end of the next part is a joining string (O-6). The first part starts at the start nail. If the start nail is not an end of a part, the first string joins it to the nearest part end and counts in `added_strings`. No part is drawn twice. O-6 is decided: joining strings are new strings.
  - (merged) T038 [US1] Edit `core/src/path/vector_route.cpp` and add the route of the graph patterns with `pairing` `greedy_local` (research R-09, R-11). Each connected component is walked as its own circuit. For each odd node, compute the shortest-path distances in integer µm, with ties broken by index. Pair the odd nodes greedily by shortest pair, then improve the pairs by local exchanges. The exchange rule is 2-opt on pairs (research R-09, decision D1): use the expected pairing written in T023 as the test. Draw the symmetric difference of the doubled edges, then walk it with Hierholzer. Components are joined by joining strings (O-6). O-6 is decided: the joins are joining strings.
  - (merged) T039 [US1] Edit `core/src/path/vector_route.cpp` and add the Eulerian outline route (research R-10). Walk each outline cycle, the outer outline and each hole, once and in order. The start nail is the entry of the first cycle. Cycles share no nail, so k cycles need k - 1 joining strings (O-6). The outline itself has `duplicated_strings` 0. O-6 is decided: the joins are joining strings.
  - (merged) T060 [US3] Edit `core/src/placement/motif.cpp`, `core/src/path/vector_route.cpp` and `core/src/path/vector_pattern.cpp` and make the results deterministic (FR-015, research R-14). Nails and nodes are ordered by index. No hash container, no clock and no pointer value takes part in an ordering. The Poisson seed of T031 is a fixed constant, and the project `seed` member is not read. This rule also applies to the code of T028 and T031a.

---

## Iteration 4: Placement, run loop and storage, format read and write, request, LEMON exact pairing, vector refused count

**Waits for**: iteration 3.

**Purpose**: add the hatching, triangulation and lattice placement, the run loop and storage, the format read and write, the request mode, the exact pairing and the refused count.

- [x] T028 [US1] Edit `core/src/placement/motif.cpp` and add the hatching line set (research R-03). The angle is measured from the horizontal axis of the frame: the line direction is (cos θ, sin θ) and the normal is (-sin θ, cos θ). Project the bounding box of the outer outline on the normal, with projected width W and centre c. Set N = floor(W / step). Line k (k from 0 to N - 1) lies at offset (k - (N - 1) / 2) × step from c. Round each line end to µm once (R-13).
  - (merged) T029 [US1] Edit `core/src/placement/motif.cpp` and add the hatching ends (research R-04). Intersect each line with every outline cycle: the outer outline and each hole. Sort the crossings along the line. A crossing at a polygon vertex counts once (half-open rule). Each interval from an entry crossing to the next exit crossing gives its two ends as nails in µm. An interval shorter than the layout minimum distance is dropped and counted in `dropped_lines`. Nails at equal µm coordinates merge into one nail (R-13).
  - (merged) T030 [US1] Edit `core/src/placement/motif.cpp` and add the placement entry of the motif: a function that takes the outline, the motif and the layout minimum distance, and returns the nails and `dropped_lines`. It dispatches to T028 and T029 for hatching and to T031 and T032 for the other patterns. The C API method token of this task is in T051 (iteration 5).
  - (merged) T031 [US1] Edit `core/src/placement/motif.cpp` and add the uniform triangulation placement (research R-06). Place outline nails at `spacing_mm` along each outline cycle, and add every outline corner as a nail. Place interior Poisson-disk points at `spacing_mm` with a constant density, without reading the picture. Refine with the existing Triangle refinement (minimum angle 20 degrees, outline cycles as constrained segments) and the fixed seed constant of R-14. Pass that constant to `delaunay_nodes` (`core/src/placement/mesh.cpp:344`), not `params.seed`, which the existing call reads at mesh.cpp:497. Every vertex of the output is a nail. First check whether `delaunay_nodes` in `core/src/placement/mesh.cpp` or the refinement in `core/src/placement/delaunay_refine.cpp` accepts a flat density. Reuse it if it does, otherwise add the flat variant here.
  - (merged) T032 [US1] Edit `core/src/placement/motif.cpp` and add the three lattices (research R-07), centred on the centre of the bounding box of the outer outline. Squares: basis (s, 0) and (0, s), with s = `cell_size_mm`. Diamonds: basis (s / √2, s / √2) and (-s / √2, s / √2), rounded to µm. Honeycomb: hexagons of edge s, with nodes at the hexagon corners. Round each node to µm once. Return the nodes and the edges. T034 keeps the edges inside the shape and the nails that end a kept edge.
- [x] T017 Edit `core/src/format/model/model_json.cpp` and `core/src/format/model/model_json.hpp` and read and write the `motif` object of T015 and the result members of T016. Values read from a file are untrusted input (global rule 9): read them through the parser of T012. Keep the format version constant unchanged: find it under `core/src/format/` and do not change its value.
- [x] T040 [US1] Edit `core/src/path/job.cpp` and add the run loop of a vector request. One step per string, with `from`, `to`, `winding`, `spool` and `kind` (data-model.md E-6). The route is the one that the fill pattern selects (T037 to T039). After each string, the stop checks run in this order: user Stop (5), pattern complete (6, when no pattern string and no joining string remains), error threshold (3), line limit (1), length limit (2). The progress reports during the run carry the same counts as the result (FR-016). `line_count` and the string length count every kind of string (R-12).
  - (merged) T041 [US1] Edit `core/src/path/job.cpp` and `core/src/format/codec/sequence_codec.cpp` and store the vector result (data-model.md E-9): `line_count`, `string_length_m`, `residual_error_pct`, `stop_reason`, `duplicated_strings`, `added_strings`, `left_out_strings` and `added_nails` (empty for a motif layout). Save and export it like a photographic result (spec 006 FR-008 and FR-009). Each recorded step is stored with its `kind` (`pattern`, `duplicated` or `joining`, D2, research R-17).
  - (merged) T058 [US3] Edit `core/src/path/job.cpp` and make the user Stop (5) the first check after each string (research R-12, order 1). Stop takes effect before the next string, and the result keeps the strings drawn so far. Reuse the stop mechanism of the photographic job in this file (its test is `core/tests/path/test_job_stop.cpp`).
  - (merged) T061 [US3] Edit `core/src/path/job.cpp` and report `duplicated_strings` for both `pairing` values (FR-021). When the pattern ends, write stop reason 6 `pattern_complete` into the result (T018).
- [x] T059 [US3] Edit `core/src/path/vector_route.cpp` and add the exact pairing for `pairing` = `exact` (FR-021). Compute the minimum-weight perfect matching of the odd nodes with LEMON (the target of T005), with the weight transform of research R-09 (C minus cost, integer weights). Keep LEMON types out of `core/src/path/vector_route.hpp`.
- [x] T036 [US1] Edit `core/src/path/request.cpp` and `core/src/c_api_path.cpp` and accept `mode` `vector` in the path request (contracts/vector-run.md section 1): the `fill_pattern` token and its object, `pairing`, and the page values (line limit, length limit, error threshold, transparency, resolution, start nail, spool, engine). A vector result is written with its own mode token. The photographic token `photo` (`c_api_path.cpp` line 75) stays for photographic results.
- [x] T052 [US2] Edit `core/src/path/vector_pattern.cpp` and add the count `refused_strings` of FR-020: the number of strings of the pattern that the admissibility rule of spec 006 FR-002 refuses for the nails of the motif. T051 returns the count before the run.

---

## Iteration 5: Contour run, C API of Compute nails, run refusals, Compute nails page

**Waits for**: iteration 4.

**Purpose**: add the contour layout run, the Compute nails `motif` method with its refusals, the run refusals and the Compute nails page.

- [x] T051 [US2] Edit `core/src/c_api_placement.cpp` and make the Compute nails method `motif` return status `ok` (with `nail_count`, `dropped_lines`, `refused_strings` and the motif) or status `refused` (with `code` and `reason`), as contracts/motif-layout.md section 3 shows. Run the checks in this order: the parameter checks of T012, V1 when the spool string diameter is given, V2, V4 with its detail, then V3, where the cap is the layout's `max_nails` read in `core/src/jobs/jobs.cpp`. A refused motif is not stored. It includes the method token `motif` of T030. The placement entry is in T028.
- [x] T046 [US1] Edit `core/src/path/job.cpp` and `core/src/path/vector_pattern.cpp` and add the contour layout run (FR-019 b, O-5 recommended option A). The run places the pattern's nails with the generator of T030 and the parameters of the run. It keeps the layout's nails and adds the candidate nails that lie at least the minimum distance from every layout nail. The added nails go to `added_nails` (T041). The layout is never written. O-5 is decided: the contour rule of FR-019 b applies. A candidate nail closer than the layout minimum distance to a layout nail is not added. A string that needs it is left out and counted in `left_out_strings` (FR-008).
- [x] T053 [US2] Edit `core/src/path/request.cpp` and add the refusals at the run. Use the order of data-model.md section 3, verbatim: "Order of checks: the parameter checks (range, decimals, foreign member, unknown token) run first. Then V1 to V4 at Compute nails. Then at the run: the engine (`gpu_engine`), the picture, the pattern token, V5, V5b, V6, and V4 for contour layouts." Add `no_solid_shape`, `no_nail_in_shape` and `nail_cap_exceeded` (layout nails plus added nails) at the run, and V1 at the run, because the spool is known only there. The GPU check runs before the existing GPU choice of `core/src/c_api_path.cpp` (line 457), so a vector request with engine `gpu` never reaches that choice.
- [x] T054 [US2] Edit `core/src/c_api_path.cpp` and `core/include/loomora_path.h` so that a refused vector request returns its code token and its reason text of data-model.md section 3 with the values filled in, in the same shape as T051. Only the codes of the closed list of T013 are returned.
- [x] T045 [US1] Edit `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml` and `ComputeNailsPage.xaml.cs` and add the Motif placement choice: a pattern selector (hatching, triangulation, polygonal patterns), the parameter fields of data-model.md section 2 with their units and ranges, the call with the method `motif`, and the result shown (nail count and `dropped_lines`). The page stores the motif in the layout. Do not change `ComputePage.xaml` or `ComputePage.xaml.cs`. The page is written against the contract in contracts/motif-layout.md section 3, so it runs in parallel with T051.
  - (merged) T055 [US2] Edit `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml` and `ComputeNailsPage.xaml.cs` and show the refusal reason of T051 under the Motif controls, with the number `refused_strings`, before any run (FR-020). A refused motif is not added to the layout. The texts are in English.

---

## Iteration 6: Validation and test run (last iteration)

**Waits for**: iteration 5.

**Purpose**: Test running and validation. Nothing waits for these tasks, except the final task T096, which runs after the other tasks of this iteration because it fixes what they report.

- [x] T004 Check that the LEMON sources needed by the exact pairing compile as C++11. Read the weighted perfect matching class of LEMON at the pinned commit (its header, for example `lemon/matching.h`, confirm the name) and the headers it includes. Look for C++14 or later constructs. Do not build. If a later standard is needed, record it in the report (T097). The exact pairing (T059) then needs another library, and the report says so. Check that `lemon/core.h` finds `<lemon/config.h>` once that file is generated (see T005).
- [x] T006 Check that `loomora`, `loomora_shared` (`core/CMakeLists.txt`), `loomora_selftest`, `loomora_format_selftest` and `loomora_tests` (`core/tests/CMakeLists.txt`) keep the three target properties `CXX_STANDARD 11`, `CXX_STANDARD_REQUIRED ON` and `CXX_EXTENSIONS OFF`. These rules already exist, so this task adds nothing to them. Check that no CMake file of this feature sets the standard globally.

### Spec and decisions

- [x] T066 Re-check the iteration 3 note of `specs/010-vector-path-cpu/checklists/requirements.md` against spec.md: the Motif choice and the Compute nails page are in scope, a parameter change needs a new motif layout, and added nails are stored with the result. All other checklist items are already checked.
- [x] T067 Check that spec.md, plan.md and research.md state the decisions of research section 5 (O-3 A, O-5 A and O-6 A) and the owner decisions of spec.md Clarifications, session 2026-12-06. Check that no `[NEEDS CLARIFICATION]` marker remains in the spec folder.
- [x] T068 Record the owner's answers to O-5 and O-6 in research.md section 5 and in spec.md. Done on 2026-12-06: O-3 A, O-5 A and O-6 A are recorded. T037 to T039 and T046 no longer wait.

### Manual validation (run in this iteration on the Windows build, and record each result as passed, failed or not run in T097)

- [ ] T069 Manual check Q-1 (quickstart.md section 2): Compute nails, Motif, Hatching, angle 45, step 5, min distance 2 mm. Expected: the layout stores the motif object, the nail count and `dropped_lines` 0 are shown, and the lines are about 5 mm apart with their ends on the outline.
- [ ] T070 Manual check Q-2: step 0.5 mm. Expected: refused with "hatching.step_mm (0.5 mm) is outside the range 1 to 100 mm", and the layout is unchanged.
- [ ] T071 Manual check Q-3: step 100 mm. Expected: refused with "no string of the pattern fits the shape: no line of hatching crosses the shape at this step", and the layout is unchanged.
- [ ] T072 Manual check Q-4: the core request of the Q-1 motif with engine `gpu`, then with `auto` and with `cpu`. Expected: `gpu` is refused with "vector runs on the CPU only", and `auto` and `cpu` run on the CPU.
- [ ] T073 Manual check Q-5: the same motif with a photograph of the square. Expected: refused with "the picture is not solid shapes".
- [ ] T074 Manual check Q-6: a run with angle 30 on the Q-1 motif. Expected: refused with `parameter_mismatch`, the reason names `angle_deg`. Then triangulation on the same motif. Expected: refused with `motif_of_other_pattern`.
- [ ] T075 Manual check Q-7: the Q-1 motif with generous page limits. Expected: stop reason 6 "pattern complete", `duplicated_strings` 0, `added_strings` 0, `left_out_strings` 0, `line_count` equal to the number of steps, and each step starts where the previous step ended.
- [ ] T076 Manual check Q-8: run Q-7 twice. Expected: the two step sequences are identical, step by step.
- [ ] T077 Manual check Q-9: a triangulation motif with about 250 nails. Press Stop after a few steps. Expected: the run ends within one second, with stop reason 5, and the kept steps are exactly those drawn before Stop took effect.
- [ ] T078 Manual check Q-10: a solid square with one centred square hole, hatching motif. Expected: no string crosses the hole, and each part on each side of the hole is drawn.
- [ ] T079 Manual check Q-11: a square with a contour layout, Eulerian path. Expected: every side is drawn once, `duplicated_strings` 0, `added_strings` 0, stop reason 6.
- [ ] T080 Manual check Q-12: a square with one hole, contour layout that includes the hole. Expected: each cycle is walked once, the joins are counted in `added_strings`, and `duplicated_strings` is 0.
- [ ] T081 Manual check Q-13: a triangulation motif on the square. Expected: every outline side that joins two nails is a step, and every step joins two different nails.
- [ ] T082 Manual check Q-14: a triangulation motif on two separate solid squares. Expected: one joining string between the two parts, counted in `added_strings`, and every string lies inside one of the squares.

### Constitution checks (one line each).

- [x] T083 Constitution I (single backend in C++11): all placement and route logic is in `core/`, and the UI only sends requests and shows refusal reasons. The LEMON C++11 check is T004 and T005a.
- [x] T084 Constitution II (one boundary: the C API): no new C function, only JSON tokens (method `motif`, mode `vector`, stop reason 6), and `LOOMORA_ABI_VERSION` stays 1 in `core/include/loomora.h`.
- [x] T085 Constitution III (fallbacks per case): `docs/implementation/validation/fallbacks.json` is unchanged, because no fallback is needed.
- [x] T086 Constitution IV (tests first): every test is written in iteration 1, before the code of iterations 2 to 5, as the commit order of the branch shows.
- [x] T087 Constitution V (sober evidence): no image is added to `docs/implementation/` without the owner's authorisation, and the illustrations in `specs/010-vector-path-cpu/patterns/` stay in the spec folder.
- [x] T088 Constitution VI (git flow): the work stays on `feat/vector-path-cpu` in this worktree, with no merge and no docs pointer move before the owner approves.
- [ ] T089 Constitution VII (commits): commit messages are in English, use Conventional Commits, have a title of at most 50 characters and use the imperative mood (project CLAUDE.md).
- [x] T090 Constitution VIII (implementation documentation): the spec stays in `specs/010-vector-path-cpu/`, and ADR 0042 is in the docs submodule (T062).
- [ ] T091 Constitution IX (builds): Linux core builds go in `~/loomora-build/<target>`, Windows core binaries are cross-compiled with MinGW-w64 from WSL, and the WinUI 3 UI builds in Visual Studio.
- [x] T092 Constitution X (host tools): `tools/gen_vector_vectors.py` and `tools/check_vector_sequence.py` use Python 3.8 or later and the standard library only.

### Project rule and definition of done

- [x] T094 Check the English text and the code of the change: no em dash and no semicolon in the new comments, docs and commit messages (global rule 7). Search the new and changed files for `TODO`, placeholders, debug output and commented-out code.
- [x] T095 Check that `ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml` and `ComputePage.xaml.cs` are unchanged, and that `VectorDelivered` stays false. Check that no existing test was weakened, skipped or deleted (global rule 8), and that each public API of `core/include/loomora_path.h` and `core/include/loomora_placement.h` has its contract documented.

### Test run and report

- [ ] T098 Coverage check of the new features. Read the code added in iterations 2 to 5 and list each new feature: the motif members and their rules (V1 to V6), the refusal codes, the placement of each pattern, the strings of each pattern, the zigzag route, the greedy and the exact pairings, the Eulerian route, the joining, duplicated and left-out strings, the added nails, stop reasons 5 and 6, Stop, determinism, the format members, the `pairing` token, the `mode` vector, the `motif` method, the GPU refusal and the refusal display of Compute nails. For each feature, name the test that covers it in `core/tests/`, `tests/ui/scenarios/` or the selftest of `tools/check_vector_sequence.py`. A feature with no test is listed in the report (T097), and T096 writes its test.
- [ ] T096 Final task of this iteration, after the other tasks above. Run the whole test suite of the application exhaustively, and fix every failure iteratively: `python tools/verify.py all` (the complete battery), `python tools/check_vector_sequence.py --selftest`, and in `~/loomora-build/<target>` the full Catch2 run `loomora_tests`, the `[path]` tag, the full `ctest`, and the bench `loomora_bench_path` for SC-004 (250 nails in under 2 minutes) and SC-005 (Stop within one second). `python tools/verify.py full` is not run, because it runs the Linux UIs and this feature changes no Linux UI. For each failure, find its cause, fix it, re-run the failing check, and repeat until it passes. A failure outside this feature is reported with its output and not fixed here. Write the tests that T098 lists as uncovered. The names in quickstart.md (`test_motif`, `test_vector_run`, ...) are not CMake targets: those tests are compiled into `loomora_tests`.
  - (merged) T005a Prepare the per-target check of LEMON: the configure step of T005 and the C++11 build of `loomora_lemon` on each target of spec 006 FR-020 (Windows 2000 with MinGW-w64, Linux, Android NDK, WebAssembly with Emscripten, iOS, macOS). Write the list of targets and the result in the final report. The builds run in this task, each in its own build directory.
- [x] T097 Write the final report (global section 16). It lists the tests written (with their iteration), the tests run (with their result), each manual check as passed, failed or not run, the coverage gaps of T098 and whether T096 closed them, the tests modified, weakened or deleted (and why), the deviations, the owner decisions recorded on 2026-12-06 (O-3, O-5, O-6), the licence and C++11 results (T003, T004), the items still open, the breaking change (older builds refuse files with the new members, accepted by the owner), and the items for `architecture.md` section 8 (with the ADR path). Report the branch, its commits, and what was verified and what was not. Then stop. No merge with `git merge --no-ff`, no move of the docs pointer and no removal of the worktree happens without the owner's explicit instruction (project CLAUDE.md). Removing the worktree removes its submodules first, as project CLAUDE.md requires. A sub-agent's report is not an instruction to merge.

---

## Dependencies & Execution Order

| Iteration | Tasks (lead tasks) | Waits for |
|---|---|---|
| 1 | T002, T001, T005, T008, T009, T010, T022, T023, T024, T025, T026, T027, T044, T049, T062, T063, T064, T065, T093 | nothing |
| 2 | T011, T016, T018, T042, T043 | iteration 1 |
| 3 | T012, T015, T019, T031a, T037 | iteration 2 |
| 4 | T028, T017, T040, T059, T036, T052 | iteration 3 |
| 5 | T051, T046, T053, T054, T045 | iteration 4 |
| 6 | T004, T006, T066, T067, T068, T069 to T082, T083 to T092, T094, T095, T098, T096, T097 | iteration 5 |

Within an iteration no task depends on another. The one exception is T096 in iteration 6, which runs after the other tasks of its iteration.

**Owner decisions (recorded 2026-12-06)**: O-3, O-5 and O-6 decided, option A each. No task waits for them.

**Merged tasks**: each lead task and the tasks merged under it.

- T005a under T096
- T003 under T062
- T007 under T011
- T013 under T011
- T014 under T012
- T020 under T019
- T021 under T010
- T024a, T024b, T024c, T024d, T047 and T056 under T024
- T048 under T022
- T050 under T026
- T055 under T045
- T057 under T023
- T029, T030, T031 and T032 under T028
- T033, T034 and T035 under T031a
- T038, T039 and T060 under T037
- T041, T058 and T061 under T040

---

## Implementation Strategy

Run the iterations in order. Inside an iteration, run the tasks in parallel. Iteration 6 ends with the final task T096, then the report T097.

---

## Notes

- No task runs a test or a build before iteration 6. Iteration 1 runs the fixture generator (T044), which runs no product test.
- Commits: English, Conventional Commits, title of at most 50 characters. The iteration 1 tests are committed before the code of iteration 2, so the commit order shows the test-first rule (T086).
- Edits are delegated to Haiku sub-agents only for tasks that touch different files (global rule 1.9).
