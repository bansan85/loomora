# Tasks: Vector Path Computation (CPU)

**Input**: Design documents from `specs/010-vector-path-cpu/` (spec.md, plan.md, research.md, data-model.md, contracts/, quickstart.md)

**Prerequisites**: plan.md (required), spec.md (required for user stories). The owner decisions of research section 5 are recorded (2026-12-06, option A each).

**Tests**: Mandatory. The project develops test-first: each phase writes its tests before its code (project CLAUDE.md, TDD rule). No task in this list runs a test, a build or a verification command. The owner asks for those runs.

**Organization**: Tasks are grouped by user story, after the setup and the foundation.

Paths are relative to the worktree root `C:/r/loomora-vector-path-cpu/`. A test name marked "(proposed)" is not in plan.md.

## Format: `[ID] [P?] [Story] Description`

- **[P]**: touches a different file from the other tasks of its phase, and depends on no unfinished task
- **[Story]**: US1, US2 or US3, used only in the user story phases
- Each description names the exact file path and the action: Create, Edit, Write (tests) or Check (read only)

## Path Conventions

- Backend: `core/src/` (library `libloomora`, C++11), tests in `core/tests/`, C API headers in `core/include/`
- Host tools: `tools/` (Python 3.8 or later, standard library only)
- Windows UI: `ui/modern/windows-winui3/Prototype/Pages/`
- Scenarios: `tests/ui/scenarios/`
- Docs submodule: `docs/implementation/` (separate repository)

---

## Phase 1: Setup (Shared Infrastructure)

**Purpose**: pin the one new dependency (LEMON), keep the C++11 rule on the backend targets, create the module files that plan.md names.

- [ ] T001 Check the submodules of the worktree. The build reads `docs/implementation`, `third_party/triangle`, `third_party/catch2`, `third_party/clipper2`, `third_party/nanoflann`, `third_party/rapidjson` and `third_party/zlib`. For each one that is empty, run `git -c protocol.file.allow=always submodule update --init <path>` from the worktree. Add `-c submodule.<name>.url=<main-checkout>/<path>` when the submodule is cloned from the main checkout (global rule 12).
- [ ] T002 Pin LEMON as the submodule `third_party/lemon` (D4). Repository: https://github.com/bansan85/lemon.git, branch `master`, commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329 (Git conversion of the Mercurial revision a278d16bd2d0, 29 July 2020). The submodule is staged in the worktree index and pinned to that commit, not committed. Its commit waits for the owner's approval. Record the commit hash in the commit message.
- [ ] T003 Read the licence file at the pinned commit of `third_party/lemon` (`LICENSE`, expected to be the Boost Software License 1.0; confirm the name and the terms at that commit). Check that its terms are compatible with the project (global rule 12). Record the licence name and the commit hash in the commit message of T002 and in the ADR draft of T062. Stop and ask the owner if the terms are not compatible.
- [ ] T004 Check that the LEMON sources needed by the exact pairing compile as C++11. Read the weighted perfect matching class of LEMON at the pinned commit (its header, for example `lemon/matching.h`, confirm the name) and the headers it includes. Look for C++14 or later constructs. Do not build. If a later standard is needed, stop: the owner then chooses another library (spec 010 assumptions). Also check which LEMON `.cc` files the matching code needs (for example `lemon/base.cc`), and that `lemon/core.h` finds `<lemon/config.h>` once that file is generated (see T005).
- [ ] T005 Edit `core/CMakeLists.txt` to add the target `loomora_lemon`. It is a STATIC library with the `.cc` files chosen in T004, or an INTERFACE target if there are none. Its include directories are `third_party/lemon` and the build directory that holds the generated `lemon/config.h`. That file is produced by `configure_file` from `third_party/lemon/lemon/config.h.in`, with the checks of LEMON's own `lemon/CMakeLists.txt`, so the configure step runs for every backend target. Set `CXX_STANDARD 11`, `CXX_STANDARD_REQUIRED ON` and `CXX_EXTENSIONS OFF` on the target, as `loomora` has them. Link it to the backend with `target_link_libraries(loomora PRIVATE loomora_lemon)`. Do not set `CMAKE_CXX_STANDARD` globally.
- [ ] T005a Prepare the per-target check of LEMON: the configure step of T005 and the C++11 build of `loomora_lemon` on each target of spec 006 FR-020 (Windows 2000 with MinGW-w64, Linux, Android NDK, WebAssembly with Emscripten, iOS, macOS). Write the list of targets and the result in the final report. The build runs only when the owner asks (project CLAUDE.md, verification rule).
- [ ] T006 Check that `loomora`, `loomora_shared` (`core/CMakeLists.txt`), `loomora_selftest`, `loomora_format_selftest` and `loomora_tests` (`core/tests/CMakeLists.txt`) keep the three target properties `CXX_STANDARD 11`, `CXX_STANDARD_REQUIRED ON` and `CXX_EXTENSIONS OFF`. These rules already exist, so this task adds nothing to them. Check that no CMake file of this feature sets the standard globally.
- [ ] T007 Read the global `architecture.md` (section 1) before the first new file. Create the empty module files that plan.md names, in folders that already exist: `core/src/placement/motif.hpp`, `core/src/placement/motif.cpp`, `core/src/path/vector_pattern.hpp`, `core/src/path/vector_pattern.cpp`, `core/src/path/vector_route.hpp`, `core/src/path/vector_route.cpp`, `tools/gen_vector_vectors.py` and `tools/check_vector_sequence.py`. Each file gets its content in the task that names it. The CMake globs of `core/CMakeLists.txt` pick up the new `.cpp` files without an edit.

---

## Phase 2: Foundational (Blocking Prerequisites)

**Purpose**: the motif types, the parameter rules, the refusal codes, the shared rule checks V1 to V6, the format members and the job fields. Every user story uses them. The constraints quoted below come from data-model.md, and the cell texts are verbatim.

**CRITICAL**: No user story work can begin until this phase is complete.

### Tests for Phase 2 (written first, not run)

- [ ] T008 [P] Write `core/tests/format/test_motif_member.cpp` with `test_layout_motif_round_trips` (a layout with a hatching motif is written and read back equal), `test_motif_rejects_unknown_member` (a motif object with an unknown member is refused with code `foreign_member`), `test_result_added_nails_round_trip` (`added_nails`, `added_strings`, `duplicated_strings` and `left_out_strings` are written and read back), `test_stop_reason_6_round_trips` (stop reason 6 reads back as `pattern_complete`) and `test_format_stays_1_0` (the written format version is 1.0). Model the file on `core/tests/format/test_roundtrip.cpp`. No CMake edit is needed, because `format/test_*.cpp` is globbed.
- [ ] T009 [P] Edit `core/tests/jobs/test_jobs.cpp` and add `test_job_carries_motif_member` (the motif of the layout reaches the job), `test_pairing_defaults_to_greedy_local` (proposed: an absent `pairing` gives `greedy_local`) and `test_pairing_rejects_unknown_token` (proposed: a `pairing` value other than `greedy_local` or `exact` is refused).
- [ ] T010 [P] Write `core/tests/placement/test_motif.cpp` (new file, globbed by CMake) with the rule tests of this phase: `test_motif_refuses_value_out_of_range` (proposed), `test_motif_refuses_more_than_three_decimals` (proposed), `test_motif_refuses_foreign_member` (proposed), `test_motif_absent_member_takes_default` (proposed), `test_motif_refuses_step_below_string_diameter` (V1, proposed), `test_motif_refuses_cell_below_min_distance` (V2, proposed), `test_motif_refuses_above_cap` (V3), `test_motif_refuses_empty_result` (V4), `test_motif_mismatch_names_parameter` (V5, proposed) and `test_motif_mismatch_names_pattern` (V5b, proposed).

### Implementation for Phase 2

- [ ] T011 Edit `core/src/placement/motif.hpp` and define the motif types. An `enum class` for the pattern (`hatching`, `triangulation`, `polygonal_patterns`), an `enum class` for the polygon shape (`squares`, `diamonds`, `honeycomb`), one parameter struct per pattern with its lengths in integer micrometres (ADR 0034), and one value type `Motif` that holds one pattern and all its parameters. The motif holds no coordinate (data-model.md E-3). Document each type and its contract (project rule: public API documented).
- [ ] T012 Edit `core/src/placement/motif.cpp` and add the parsing and checking of the motif members, as a pure function without I/O. The rows below are data-model.md section 2, cells verbatim (Member, Type and range, Default, Unit, Role):
  - `hatching`, `angle_deg`: "number, 0 to 180", default 45, "degree", "Direction of the lines, from the horizontal axis of the frame."
  - `hatching`, `step_mm`: "number, 1 to 100, and at least the spool string diameter (V1) and the layout minimum distance (V2, FR-020)", default 5, "mm", "Distance between consecutive lines."
  - `triangulation`, `spacing_mm`: "number, 1 to 100, and at least the layout minimum distance (V2)", default 10, "mm", "Nail spacing on the outline and inside. It sets the triangle size. Spec table says none (C-1)."
  - `polygonal_patterns`, `shape`: "token: `squares`, `diamonds`, `honeycomb`", default `squares`, "none", "Shape of the cells."
  - `polygonal_patterns`, `cell_size_mm`: "number, 1 to 100, and at least the layout minimum distance (V2)", default 10, "mm", "Edge length of a cell, and spacing of the lattice nails."
  - `eulerian_path`, no member: "none", default "none", "none", "No parameter. The nails come from the outline (R-08)."

  Rules that apply to every member, verbatim: "Absent member: the default applies (C-9). A motif always stores every member." "Number format (proposed): mm with at most 3 decimals, which is 1 µm. Refused with code `too_many_decimals`." "Member not in the table, or a member of another pattern: refused with code `foreign_member`." "`seed` is stored and not read by any pattern of this feature (spec)."

  Convert mm to integer µm with the rounding of research R-13. The V1 and V2 lower bounds are checked in T014, not here.
- [ ] T013 Edit `core/src/placement/motif.hpp` and `core/src/placement/motif.cpp` and add one closed `enum class` of refusal codes, with its reason texts (data-model.md section 3). The closed list is `gpu_engine`, `not_solid_shapes`, `no_solid_shape`, `no_nail_in_shape`, `pattern_not_vector`, `parameter_out_of_range`, `too_many_decimals`, `foreign_member`, `step_below_string_diameter`, `cell_below_min_distance`, `nail_cap_exceeded`, `no_string_fits`, `parameter_mismatch`, `motif_of_other_pattern`, `start_nail_missing` and `unknown_token`. The enum sits in `motif.hpp`, so that the path module can use it too. The reason texts are filled in by the checks of T014 and T051 to T054. The texts for the codes outside V1 to V6, verbatim, are listed here. `gpu_engine`: "vector runs on the CPU only." `not_solid_shapes`: "the picture is not solid shapes." `no_solid_shape`: "no solid shape lies in the layout." `no_nail_in_shape`: "no nail of the layout lies in the shape." `pattern_not_vector`: "fill_pattern `<token>` is not a vector pattern: choose hatching, triangulation, polygonal_patterns or eulerian_path." `parameter_out_of_range`: "`<member>` (`<value>` `<unit>`) is outside the range `<min>` to `<max>` `<unit>`." `too_many_decimals`: "`<member>` has more than 3 decimals." `foreign_member`: "`<member>` is not a member of `<pattern>`." `unknown_token`: "`<member>` value `<value>` is not one of `<list>`."
- [ ] T014 Edit `core/src/placement/motif.cpp` and add the shared rule checks V1 to V6 as pure functions. Each returns the code and the detail, or success. They take values or counts, never a file. The rule column of data-model.md section 3, verbatim: V1 `step_below_string_diameter`: "`hatching.step_mm` is below the spool string diameter, so strings would overlap." Reason: "`hatching.step_mm` (`<step>` mm) is below the spool string diameter (`<d>` mm)". V2 `cell_below_min_distance`: "`step_mm`, `cell_size_mm` or `spacing_mm` is below the layout minimum distance (`min_distance_mm`). It is refused at Compute nails, with the number of strings refused (FR-020)." Reason: "`<member>` (`<value>` mm) is below the layout minimum distance (`<d>` mm)". V3 `nail_cap_exceeded`: "The motif, or the layout plus the added nails, has more nails than the cap. The cap is the layout's Maximum number of nails (spec 004, FR-020). The format warning at 100000 nails is not a cap." Reason: "the motif needs `<n>` nails, above the limit of `<cap>` (run: the run needs `<n>` nails)". V4 `no_string_fits`: "No string of the pattern fits the shape. Details: a hatching step with no line, a lattice with no edge inside, triangulation with fewer than 3 nails, an outline cycle with fewer than 2 nails." Detail texts, verbatim: "no line of hatching crosses the shape at this step", "no lattice edge lies inside the shape", "triangulation needs at least 3 nails, found `<n>`", "an outline has fewer than 2 nails". Reason: "no string of the pattern fits the shape: `<detail>`". V5 `parameter_mismatch`: "A run parameter differs from the stored motif." Reason: "the motif was made with `<member>` = `<motif value>`, the run asks for `<run value>`: make a new motif in Compute nails". V5b `motif_of_other_pattern`: "The layout is the motif of another pattern (FR-019 a)." Reason: "the layout is the motif of `<p>`, not of `<q>`". V6 `start_nail_missing`: "The start nail is not a nail of the layout." Reason: "start nail `<i>` is not a nail of the layout".
- [ ] T015 Edit `core/src/format/model/layout.hpp` and `core/src/format/model/layout.cpp` and add the optional member `motif` to the layout record, holding the value type of T011. Contract, verbatim (contracts/motif-layout.md section 1): "An optional object in the layout record. An absent `motif` means a contour layout or a layout placed by an existing method." and "The object is closed. Any other member is refused with code `foreign_member` (ADR 0028)." At most one motif per layout. No default is written to the file.
- [ ] T016 [P] Edit `core/src/format/model/result.hpp` and `core/src/format/model/result.cpp` and add the result members of research R-17 and contracts/vector-run.md section 3: `added_nails` (a list of nails with `index`, `x_um`, `y_um`, where the index continues after the layout's last index), and the integer counts `added_strings`, `duplicated_strings` and `left_out_strings`, each 0 when none. Contract, verbatim: "`added_nails` | List of E-8 entries. Empty list when the run added nothing."
- [ ] T017 Edit `core/src/format/model/model_json.cpp` and `core/src/format/model/model_json.hpp` and read and write the `motif` object of T015 and the result members of T016. Values read from a file are untrusted input (global rule 9): read them through the parser of T012. Keep the format version constant unchanged: find it under `core/src/format/` and do not change its value.
- [ ] T018 Edit `core/src/path/job.hpp` (the stop reason enumeration and its comment, which lists 1 to 5) and `core/src/c_api_path.cpp` (the `names` array of stop reasons, which ends at `"user"`, index 5). Append `pattern_complete` as value 6. Document the token in `core/include/loomora_path.h`. A vector run never returns 4 `no_improvement` (research R-12, C-7 decided).
- [ ] T019 Edit `core/src/jobs/jobs.cpp` and accept `compute_path.pairing`. Row of data-model.md section 2, verbatim: "`compute_path` (graph patterns) | `pairing` | token: `greedy_local`, `exact` | `greedy_local` | none | Pairing of doubled strings (R-09). `exact` uses LEMON (O-7). Triangulation and polygonal_patterns only. Other patterns refuse it with `foreign_member` (D3)." The closed list is `greedy_local` and `exact`, and the default `greedy_local` applies when the member is absent. Only triangulation and polygonal_patterns read it. A request that gives `pairing` for hatching or eulerian_path is refused with `foreign_member`, as for a member of another pattern (D3). Its test, written first in `core/tests/jobs/test_jobs.cpp`: `test_pairing_on_hatching_refused_foreign_member` and `test_pairing_on_eulerian_path_refused_foreign_member` (proposed). The exact algorithm is in T059.
- [ ] T020 Edit `core/src/path/job.hpp` and `core/src/path/job.cpp` (after T018), and `core/src/jobs/jobs.cpp` (after T019), so that the layout motif and the `pairing` value travel from the request to the job. No run logic yet.

**Checkpoint**: The foundation is ready. The motif types, the parameter rules, the refusal codes, the rule checks V1 to V6, the format members and the job fields exist. Their tests are written and not run.

---

## Phase 3: User Story 1 - Draw a solid shape with a fill pattern (Priority: P1) MVP

**Goal**: a solid-shape picture is computed with one fill pattern (hatching, triangulation, polygonal patterns or the Eulerian path). The result is a sequence of steps that can be saved like a photographic result.

**Independent Test**: a job with a solid-shape composition and one fill pattern is computed by the engine. The stored sequence passes the independent verification of FR-018 (`tools/check_vector_sequence.py`).

### Tests for User Story 1 (written first, not run)

- [ ] T021 [P] [US1] Edit `core/tests/placement/test_motif.cpp` and add the placement tests `test_hatching_lines_are_centred_and_step_apart`, `test_hatching_parts_stop_at_holes`, `test_hatching_drops_short_parts`, `test_triangulation_ignores_picture_density`, `test_triangulation_outline_sides_are_edges`, `test_squares_spacing_equals_cell_size`, `test_diamonds_edge_within_one_micrometre`, `test_honeycomb_edge_equals_cell_size` and `test_motif_is_deterministic`. The hatching case is the 50 mm solid square with 40 nails on its outline (spec US1, scenario 1, and quickstart section 1).
- [ ] T022 [P] [US1] Write `core/tests/path/test_vector_pattern.cpp` with `test_hatching_strings_join_two_nails`, `test_lattice_edges_inside_shape_only`, `test_missing_end_nail_leaves_string_out` and `test_outline_sides_join_consecutive_nails`. Tag each TEST_CASE `[path]`, because `core/tests/CMakeLists.txt` runs the `[path]` tag as `loomora_path`.
- [ ] T023 [P] [US1] Write `core/tests/path/test_vector_route.cpp` with `test_zigzag_visits_each_part_once`, `test_pairing_is_deterministic`, `test_shared_duplicate_edge_counted_once`, `test_euler_walk_draws_every_string` and `test_joining_strings_counted_as_added`. Tag each TEST_CASE `[path]`. Also write the expected pairing of the 2-opt local exchanges of T038 here (D1): for two pairs (a, b) and (c, d), the re-pairings (a, c) with (b, d) and (a, d) with (b, c) are tested, the one that lowers the total length is kept, if any, and the exchanges repeat until none lowers it. The pairs are scanned in index order. Add the test `test_two_opt_exchange_on_pairs` (proposed). The test uses four odd nodes A, B, C and D at 0, 1000, 1100 and 2100 µm on one line. Greedy pairing gives B-C (100 µm) and A-D (2100 µm), 2200 µm in total. The exchange gives A-B and C-D, 2000 µm in total, and the test expects that pairing.
- [ ] T024 [P] [US1] Write `core/tests/path/test_vector_run.cpp` with `test_vector_matches_reference_vectors` (the pattern strings of each pattern on each reference picture equal the set of T044, and the sequence passes the invariants of T043: the 50 mm square, the square with one hole and two separate squares, of quickstart Q-10 and Q-14), `test_contour_run_leaves_layout_unchanged` (proposed) and `test_contour_run_returns_added_nails` (proposed, for FR-019 b, O-5 is decided: option A, see T046). Tag each TEST_CASE `[path]`.
- [ ] T024a [US1] Edit `core/tests/path/test_vector_run.cpp` and add `test_residual_error_is_transmittance_error` (proposed): the residual error of a vector run is the transmittance error of ADR 0039 point 4 over the pixels of the shape (FR-011), on a reference picture with a known layer count. Tag the TEST_CASE `[path]`.
- [ ] T024b [US1] Edit `core/tests/path/test_vector_run.cpp` and add `test_step_records_winding_and_spool` (proposed): each step holds its winding direction and its spool (FR-010), and a stored result reads back the same values. Tag the TEST_CASE `[path]`.
- [ ] T024c [US1] Edit `core/tests/path/test_vector_run.cpp` and add `test_progress_carries_result_counts` (proposed): each progress report during a run carries the same counts as the final result (FR-016). Tag the TEST_CASE `[path]`.
- [ ] T024d [US1] Edit `core/tests/path/test_vector_run.cpp` and add `test_close_generated_nail_string_left_out` (proposed): a candidate nail closer than the layout minimum distance to a layout nail is not added, and the string that needs it is left out and counted in `left_out_strings` (FR-019 b, FR-008). Tag the TEST_CASE `[path]`.
- [ ] T025 [P] [US1] Edit `tools/check_vector_sequence.py` and write the cases of its `--selftest` first: one sequence whose string crosses the outline (must be rejected), one sequence with a broken continuity (a step whose `from` is not the previous `to`), and one sequence with a string that breaks the admissibility rule of spec 006 FR-002. The checker takes its rules from the spec text, not from the core code, so it stays independent. Standard library only.
- [ ] T026 [P] [US1] Write `tests/ui/scenarios/compute-nails-motif.json` with the hatching motif at 45 degrees and step 5 mm of quickstart Q-1. Written, not run. First check whether `tools/gen_ui_scenarios.py` produces the scenario files. If it does, add the scenario to the generator and do not write the JSON by hand.
- [ ] T027 [US1] Edit `core/tests/CMakeLists.txt` and add `path/test_vector_pattern.cpp`, `path/test_vector_route.cpp` and `path/test_vector_run.cpp` to the explicit list of path tests in `target_sources(loomora_tests ...)` (lines 148 to 166). The path tests are not globbed.

### Implementation for User Story 1

- [ ] T028 [US1] Edit `core/src/placement/motif.cpp` and add the hatching line set (research R-03). The angle is measured from the horizontal axis of the frame: the line direction is (cos θ, sin θ) and the normal is (-sin θ, cos θ). Project the bounding box of the outer outline on the normal, with projected width W and centre c. Set N = floor(W / step). Line k (k from 0 to N - 1) lies at offset (k - (N - 1) / 2) × step from c. Round each line end to µm once (R-13).
- [ ] T029 [US1] Edit `core/src/placement/motif.cpp` and add the hatching ends (research R-04). Intersect each line with every outline cycle: the outer outline and each hole. Sort the crossings along the line. A crossing at a polygon vertex counts once (half-open rule). Each interval from an entry crossing to the next exit crossing gives its two ends as nails in µm. An interval shorter than the layout minimum distance is dropped and counted in `dropped_lines`. Nails at equal µm coordinates merge into one nail (R-13).
- [ ] T030 [US1] Edit `core/src/placement/motif.cpp` and add the placement entry of the motif: a function that takes the outline, the motif and the layout minimum distance, and returns the nails and `dropped_lines`. It dispatches to T028 and T029 for hatching and to T031 and T032 for the other patterns. Edit `core/src/c_api_placement.cpp` to add the method token `motif` to the Compute nails C API, and document it in `core/include/loomora_placement.h`. No new C function (constitution II).
- [ ] T031 [US1] Edit `core/src/placement/motif.cpp` and add the uniform triangulation placement (research R-06). Place outline nails at `spacing_mm` along each outline cycle, and add every outline corner as a nail. Place interior Poisson-disk points at `spacing_mm` with a constant density, without reading the picture. Refine with the existing Triangle refinement (minimum angle 20 degrees, outline cycles as constrained segments) and the fixed seed constant of R-14. Pass that constant to `delaunay_nodes` (`core/src/placement/mesh.cpp:344`), not `params.seed`, which the existing call reads at mesh.cpp:497. Every vertex of the output is a nail. First check whether `delaunay_nodes` in `core/src/placement/mesh.cpp` or the refinement in `core/src/placement/delaunay_refine.cpp` accepts a flat density. Reuse it if it does, otherwise add the flat variant here.
- [ ] T031a [US1] Edit `core/src/path/vector_pattern.cpp` and call the Triangle library from `third_party/triangle` to compute the Delaunay triangulation of the nails, without refinement and without added points (D5, FR-002). Pass each outline cycle, the outer outline and each hole, as constrained segments between its consecutive nails, so that every outline side between two nails is an edge (FR-005, K-3). Write its tests first in `core/tests/path/test_vector_pattern.cpp`: `test_triangulation_adds_no_point` (proposed) and `test_triangulation_outline_sides_on_c_shape` (proposed). The second test uses a C-shaped solid, where an unconstrained Delaunay can omit an outline side.
- [ ] T032 [US1] Edit `core/src/placement/motif.cpp` and add the three lattices (research R-07), centred on the centre of the bounding box of the outer outline. Squares: basis (s, 0) and (0, s), with s = `cell_size_mm`. Diamonds: basis (s / √2, s / √2) and (-s / √2, s / √2), rounded to µm. Honeycomb: hexagons of edge s, with nodes at the hexagon corners. Round each node to µm once. Return the nodes and the edges. T034 keeps the edges inside the shape and the nails that end a kept edge.
- [ ] T033 [US1] Create the content of `core/src/path/vector_pattern.hpp` and `core/src/path/vector_pattern.cpp`: the hatching strings. Each hatching part is one string joining its two nails. Keep the string only if the admissibility rule of spec 006 FR-002 in `core/src/path/admissibility.hpp` accepts it, and its length is at least the layout minimum distance (V2).
- [ ] T034 [US1] Edit `core/src/path/vector_pattern.cpp` and add the strings of triangulation and of the lattices. Each triangulation edge of T031a is a candidate string. Each lattice edge of T032 is kept when it lies inside the shape or on its outline, with the 1 µm tolerance (K-2). Each candidate passes the check of T033. A string whose end nail is missing from the layout is left out and counted in `left_out_strings` (FR-008).
- [ ] T035 [US1] Edit `core/src/path/vector_pattern.cpp` and add the Eulerian outline strings (research R-08, R-10). Each side of an outline cycle between two consecutive nails of the layout is a string. The outer outline and each hole are separate cycles. The nails come from the layout, because the Eulerian path has no motif.
- [ ] T036 [US1] Edit `core/src/path/request.cpp` and `core/src/c_api_path.cpp` and accept `mode` `vector` in the path request (contracts/vector-run.md section 1): the `fill_pattern` token and its object, `pairing`, and the page values (line limit, length limit, error threshold, transparency, resolution, start nail, spool, engine). A vector result is written with its own mode token. The photographic token `photo` (`c_api_path.cpp` line 75) stays for photographic results.
- [ ] T037 [US1] Edit `core/src/path/vector_route.cpp` and add the zigzag route of hatching (research R-05). Visit the parts in line order, then by position along the line. Draw each part from its end nearer to the current nail to its other end. The move from the last end to the entry end of the next part is a joining string (O-6). The first part starts at the start nail. If the start nail is not an end of a part, the first string joins it to the nearest part end and counts in `added_strings`. No part is drawn twice. O-6 is decided: joining strings are new strings.
- [ ] T038 [US1] Edit `core/src/path/vector_route.cpp` and add the route of the graph patterns with `pairing` `greedy_local` (research R-09, R-11). Each connected component is walked as its own circuit. For each odd node, compute the shortest-path distances in integer µm, with ties broken by index. Pair the odd nodes greedily by shortest pair, then improve the pairs by local exchanges. The exchange rule is 2-opt on pairs (research R-09, decision D1): use the expected pairing written in T023 as the test. Draw the symmetric difference of the doubled edges, then walk it with Hierholzer. Components are joined by joining strings (O-6). O-6 is decided: the joins are joining strings.
- [ ] T039 [US1] Edit `core/src/path/vector_route.cpp` and add the Eulerian outline route (research R-10). Walk each outline cycle, the outer outline and each hole, once and in order. The start nail is the entry of the first cycle. Cycles share no nail, so k cycles need k - 1 joining strings (O-6). The outline itself has `duplicated_strings` 0. O-6 is decided: the joins are joining strings.
- [ ] T040 [US1] Edit `core/src/path/job.cpp` and add the run loop of a vector request. One step per string, with `from`, `to`, `winding`, `spool` and `kind` (data-model.md E-6). The route is the one that the fill pattern selects (T037 to T039). After each string, the stop checks run in this order: user Stop (5), pattern complete (6, when no pattern string and no joining string remains), error threshold (3), line limit (1), length limit (2). The progress reports during the run carry the same counts as the result (FR-016). `line_count` and the string length count every kind of string (R-12).
- [ ] T041 [US1] Edit `core/src/path/job.cpp` and `core/src/format/codec/sequence_codec.cpp` and store the vector result (data-model.md E-9): `line_count`, `string_length_m`, `residual_error_pct`, `stop_reason`, `duplicated_strings`, `added_strings`, `left_out_strings` and `added_nails` (empty for a motif layout). Save and export it like a photographic result (spec 006 FR-008 and FR-009). Each recorded step is stored with its `kind` (`pattern`, `duplicated` or `joining`, D2, research R-17).
- [ ] T042 [US1] Edit `core/src/path/canvas.cpp` and add the residual error of a vector run (FR-011): the transmittance error of ADR 0039 point 4, computed over the pixels of the shape. Reuse the error code of the photographic run in this file, and add no second error formula.
- [ ] T043 [P] [US1] Edit `tools/check_vector_sequence.py` and implement the independent checker (FR-018). It reads one stored sequence file and checks FR-002 (admissibility of spec 006), FR-003 (containment, with the 1 µm tolerance of R-13) and FR-009 (continuity). The `--selftest` cases of T025 are its acceptance tests. Standard library only.
- [ ] T044 [US1] Edit `tools/gen_vector_vectors.py` and write `core/tests/vectors-010.json` (proposed name, not in plan.md) with the reference vectors of FR-018 for the reference pictures of T024: the 50 mm square, the square with one hole, and two separate squares (quickstart Q-10 and Q-14). For each pattern and picture, the vectors hold the placed nails and the unordered set of pattern strings, as pairs of nail indices. They do not hold the step order or the counts: T043 checks those by invariants. Compute the vectors with Python and the standard library only, independently of the C++ code. The triangulation vectors come from a brute-force Delaunay triangulation written in Python in `tools/gen_vector_vectors.py` (D5). That Python code is test-only and is not shipped. Then edit `core/tests/CMakeLists.txt` and add the compile definition `VECTORS_010_JSON` for `loomora_tests`, in the same form as `VECTORS_005_JSON` (line 218).
- [ ] T045 [P] [US1] Edit `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml` and `ComputeNailsPage.xaml.cs` and add the Motif placement choice: a pattern selector (hatching, triangulation, polygonal patterns), the parameter fields of data-model.md section 2 with their units and ranges, the call with the method `motif`, and the result shown (nail count and `dropped_lines`). The page stores the motif in the layout. Do not change `ComputePage.xaml` or `ComputePage.xaml.cs`.
- [ ] T046 [US1] Edit `core/src/path/job.cpp` and `core/src/path/vector_pattern.cpp` and add the contour layout run (FR-019 b, O-5 recommended option A). The run places the pattern's nails with the generator of T030 and the parameters of the run. It keeps the layout's nails and adds the candidate nails that lie at least the minimum distance from every layout nail. The added nails go to `added_nails` (T041). The layout is never written. O-5 is decided: the contour rule of FR-019 b applies. A candidate nail closer than the layout minimum distance to a layout nail is not added. A string that needs it is left out and counted in `left_out_strings` (FR-008).

**Checkpoint**: User Story 1 works on its own, with the hatching pattern first. A solid square with a hatching motif is computed, and its sequence can be checked with `tools/check_vector_sequence.py` when the owner asks.

---

## Phase 4: User Story 2 - Refuse a vector request with its reason (Priority: P2)

**Goal**: a vector request that cannot run is refused before the run, with the reason of data-model.md section 3, so that the page can show it.

**Independent Test**: each refusal of FR-013 and FR-014 returns its code and its reason. The Compute nails page shows the reason and the number of refused strings for an inadmissible motif.

### Tests for User Story 2 (written first, not run)

- [ ] T047 [P] [US2] Edit `core/tests/path/test_vector_run.cpp` and add `test_gpu_engine_refused` (code `gpu_engine`, reason "vector runs on the CPU only", and `auto` and `cpu` run on the CPU), `test_photograph_refused` (`not_solid_shapes`), `test_parameter_mismatch_names_parameter` (`parameter_mismatch`, the reason names `angle_deg`), `test_motif_of_other_pattern_refused` (`motif_of_other_pattern`, "the layout is the motif of hatching, not of triangulation"), and the proposed tests `test_pattern_not_vector_refused` (fill_pattern `none`), `test_no_solid_shape_refused`, `test_no_nail_in_shape_refused`, `test_start_nail_missing_refused`, `test_no_string_fits_refused` (with its detail text), `test_run_step_below_diameter_refused`, `test_run_nail_cap_exceeded_refused` and `test_run_foreign_member_refused`.
- [ ] T048 [P] [US2] Edit `core/tests/path/test_vector_pattern.cpp` and add `test_refused_string_count_matches_admissibility` (proposed): the number of strings refused under FR-002 equals the number that the route would refuse (FR-020).
- [ ] T049 [P] [US2] Edit `core/fuzz/fuzz_path_request.cpp` (not in plan.md) and add the vector mode, the `fill_pattern` objects and the motif member to the fuzz input, so that the parser of untrusted request and file values is fuzzed (global rule 9).
- [ ] T050 [P] [US2] Edit `tests/ui/scenarios/compute-nails-motif.json` (written in T026) and add the refusal cases: a step of 0.5 mm (`parameter_out_of_range`), a step of 100 mm (`no_string_fits`), a cell size below the minimum distance (`cell_below_min_distance` with the refused count) and a value with four decimals (`too_many_decimals`). Written, not run. If T026 used the generator, add the cases there.

### Implementation for User Story 2

- [ ] T051 [US2] Edit `core/src/c_api_placement.cpp` and make the Compute nails method `motif` return status `ok` (with `nail_count`, `dropped_lines`, `refused_strings` and the motif) or status `refused` (with `code` and `reason`), as contracts/motif-layout.md section 3 shows. Run the checks in this order: the parameter checks of T012, V1 when the spool string diameter is given, V2, V4 with its detail, then V3, where the cap is the layout's `max_nails` read in `core/src/jobs/jobs.cpp`. A refused motif is not stored.
- [ ] T052 [US2] Edit `core/src/path/vector_pattern.cpp` and add the count `refused_strings` of FR-020: the number of strings of the pattern that the admissibility rule of spec 006 FR-002 refuses for the nails of the motif. T051 returns the count before the run.
- [ ] T053 [US2] Edit `core/src/path/request.cpp` and add the refusals at the run. Use the order of data-model.md section 3, verbatim: "Order of checks: the parameter checks (range, decimals, foreign member, unknown token) run first. Then V1 to V4 at Compute nails. Then at the run: the engine (`gpu_engine`), the picture, the pattern token, V5, V5b, V6, and V4 for contour layouts." Add `no_solid_shape`, `no_nail_in_shape` and `nail_cap_exceeded` (layout nails plus added nails) at the run, and V1 at the run, because the spool is known only there. The GPU check runs before the existing GPU choice of `core/src/c_api_path.cpp` (line 457), so a vector request with engine `gpu` never reaches that choice.
- [ ] T054 [US2] Edit `core/src/c_api_path.cpp` and `core/include/loomora_path.h` so that a refused vector request returns its code token and its reason text of data-model.md section 3 with the values filled in, in the same shape as T051. Only the codes of the closed list of T013 are returned.
- [ ] T055 [US2] Edit `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml` and `ComputeNailsPage.xaml.cs` and show the refusal reason of T051 under the Motif controls, with the number `refused_strings`, before any run (FR-020). A refused motif is not added to the layout. The texts are in English.

**Checkpoint**: Each refusal of FR-013 and FR-014 returns its code and reason. Compute nails shows the reason and the count for an inadmissible motif.

---

## Phase 5: User Story 3 - Same inputs give the same result, and Stop works (Priority: P2)

**Goal**: the same project and parameters give the same sequence. Stop ends a vector run and keeps the strings drawn so far. A run ends when its pattern is complete, and the result says so. The exact pairing uses LEMON.

**Independent Test**: two runs with the same inputs give identical sequences. A user Stop keeps exactly the steps drawn before it. A complete pattern gives stop reason 6.

### Tests for User Story 3 (written first, not run)

- [ ] T056 [P] [US3] Edit `core/tests/path/test_vector_run.cpp` and add `test_pattern_complete_reports_6`, `test_stop_keeps_strings_drawn` (Stop is requested from a callback after step k, so the test uses no wall clock: the run ends after step k and keeps exactly steps 1 to k), `test_same_input_same_sequence` (two runs give identical steps), and the proposed tests `test_line_limit_stops_with_reason_1` and `test_length_limit_stops_with_reason_2` (edge case "Limit reached early"). The one-second bound of SC-005 is checked on the bench (T096).
- [ ] T057 [P] [US3] Edit `core/tests/path/test_vector_route.cpp` and add the proposed tests `test_exact_pairing_matches_brute_force` (on small graphs, the total weight equals the minimum found by enumeration) and `test_exact_and_greedy_both_report_doubled_strings` (FR-021).

### Implementation for User Story 3

- [ ] T058 [US3] Edit `core/src/path/job.cpp` and make the user Stop (5) the first check after each string (research R-12, order 1). Stop takes effect before the next string, and the result keeps the strings drawn so far. Reuse the stop mechanism of the photographic job in this file (its test is `core/tests/path/test_job_stop.cpp`).
- [ ] T059 [US3] Edit `core/src/path/vector_route.cpp` and add the exact pairing for `pairing` = `exact` (FR-021). Compute the minimum-weight perfect matching of the odd nodes with LEMON (the target of T005), with the weight transform of research R-09 (C minus cost, integer weights). Keep LEMON types out of `core/src/path/vector_route.hpp`.
- [ ] T060 [US3] Edit `core/src/placement/motif.cpp`, `core/src/path/vector_route.cpp` and `core/src/path/vector_pattern.cpp` and make the results deterministic (FR-015, research R-14). Nails and nodes are ordered by index. No hash container, no clock and no pointer value takes part in an ordering. The Poisson seed of T031 is a fixed constant, and the project `seed` member is not read.
- [ ] T061 [US3] Edit `core/src/path/job.cpp` and report `duplicated_strings` for both `pairing` values (FR-021). When the pattern ends, write stop reason 6 `pattern_complete` into the result (T018).

**Checkpoint**: The same inputs give the same sequence. Stop keeps exactly the steps drawn. A complete pattern gives stop reason 6. Both pairings run.

---

## Separate Task Group: Docs Submodule (needs the owner's approval before it starts)

Not a main phase. Each task goes to the docs submodule `docs/implementation/`, on its own docs branch. The owner approves the work before the first commit there. The move of the docs pointer on master is a separate owner approval (project CLAUDE.md).

- [ ] T062 Create `docs/implementation/adr/0042-vector-mode-motif-and-format.md` (status Proposed, and the next free number is checked at that time). Follow the outline of plan.md ("ADR 0042 Outline"): context of spec 010, the six decisions, the consequences (files written before this change may stop opening, owner decision of 2026-12-06), the alternatives of O-5 and O-6, and the LEMON licence and commit of T002 and T003. The record states that it amends ADR 0037 point 3 and spec 006 FR-018, which say that the vector mode is refused or not delivered.
- [ ] T063 Edit `docs/implementation/specs/002-loomora-file-format/contracts/schemas/layout.schema.json` and add the optional closed object `motif` (the pattern and the parameter objects of data-model.md section 2). The format version stays 1.0.
- [ ] T064 Edit `docs/implementation/specs/002-loomora-file-format/contracts/schemas/result.schema.json` and add `added_nails`, `added_strings`, `duplicated_strings` and `left_out_strings`, and the stop reason value 6 `pattern_complete`.
- [ ] T065 Edit `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json` and add `compute_path.pairing` (`greedy_local`, the default, and `exact`) and the members of the vector request of contracts/vector-run.md section 1.

---

## Phase 6: Polish & Cross-Cutting Concerns

**Purpose**: the remaining checklist items, the owner decisions, the manual validation scenarios, the constitution checks and the hand-off. Nothing in this phase is run now.

### Spec and decisions

- [ ] T066 Re-check the iteration 3 note of `specs/010-vector-path-cpu/checklists/requirements.md` against spec.md: the Motif choice and the Compute nails page are in scope, a parameter change needs a new motif layout, and added nails are stored with the result. All other checklist items are already checked.
- [ ] T067 Check that spec.md, plan.md and research.md state the decisions of research section 5 (O-3 A, O-5 A and O-6 A) and the owner decisions of spec.md Clarifications, session 2026-12-06. Check that no `[NEEDS CLARIFICATION]` marker remains in the spec folder.
- [x] T068 Record the owner's answers to O-5 and O-6 in research.md section 5 and in spec.md. Done on 2026-12-06: O-3 A, O-5 A and O-6 A are recorded. T037 to T039 and T046 no longer wait.

### Manual validation (write the checklist, do not run now: the owner runs it when asked)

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

- [ ] T083 Constitution I (single backend in C++11): all placement and route logic is in `core/`, and the UI only sends requests and shows refusal reasons. The LEMON C++11 check is T004 and T005a.
- [ ] T084 Constitution II (one boundary: the C API): no new C function, only JSON tokens (method `motif`, mode `vector`, stop reason 6), and `LOOMORA_ABI_VERSION` stays 1 in `core/include/loomora.h`.
- [ ] T085 Constitution III (fallbacks per case): `docs/implementation/validation/fallbacks.json` is unchanged, because no fallback is needed.
- [ ] T086 Constitution IV (tests first): every test of Phases 2 to 5 is written before its code, as the commit order of the branch shows.
- [ ] T087 Constitution V (sober evidence): no image is added to `docs/implementation/` without the owner's authorisation, and the illustrations in `specs/010-vector-path-cpu/patterns/` stay in the spec folder.
- [ ] T088 Constitution VI (git flow): the work stays on `feat/vector-path-cpu` in this worktree, with no merge and no docs pointer move before the owner approves.
- [ ] T089 Constitution VII (commits): commit messages are in English, use Conventional Commits, have a title of at most 50 characters and use the imperative mood (project CLAUDE.md).
- [ ] T090 Constitution VIII (implementation documentation): the spec stays in `specs/010-vector-path-cpu/`, and ADR 0042 is in the docs submodule (T062).
- [ ] T091 Constitution IX (builds): Linux core builds go in `~/loomora-build/<target>`, Windows core binaries are cross-compiled with MinGW-w64 from WSL, and the WinUI 3 UI builds in Visual Studio.
- [ ] T092 Constitution X (host tools): `tools/gen_vector_vectors.py` and `tools/check_vector_sequence.py` use Python 3.8 or later and the standard library only.

### Project rule and definition of done

- [ ] T093 Owner action, not an agent task (project rule, plan.md "Constitution Check"): list the Motif choice for the other UIs as postponed in requirements §2.3. Check that the entry exists once the owner has made it.
- [ ] T094 Check the English text and the code of the change: no em dash and no semicolon in the new comments, docs and commit messages (global rule 7). Search the new and changed files for `TODO`, placeholders, debug output and commented-out code.
- [ ] T095 Check that `ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml` and `ComputePage.xaml.cs` are unchanged, and that `VectorDelivered` stays false. Check that no existing test was weakened, skipped or deleted (global rule 8), and that each public API of `core/include/loomora_path.h` and `core/include/loomora_placement.h` has its contract documented.

### Verification (run only when the owner asks)

- [ ] T096 Commands for the owner to run when asked: `python tools/verify.py --changed` (the checks of the changed files) or `python tools/verify.py <check>`. Also `python tools/check_vector_sequence.py --selftest`. In `~/loomora-build/<target>`, run the Catch2 tests `loomora_tests "[path]"` and `ctest -R loomora_path`. The names in quickstart.md (`test_motif`, `test_vector_run`, and so on) are not CMake targets: those tests are compiled into `loomora_tests`. The SC-004 check (250 nails in under 2 minutes) and the one-second Stop check (SC-005) use a bench of `core/tests/CMakeLists.txt`: `loomora_bench_path`, to confirm that it covers the reference bench of spec 006.
- [ ] T097 Write the final report (global section 16): the tests written and not run, the tests changed or deleted and why, the deviations, the owner decisions recorded on 2026-12-06 (O-3, O-5, O-6), any item still open, the breaking change (older builds refuse files with the new members, accepted by the owner), and the items for `architecture.md` section 8 with the ADR path. Report the branch, its commits, and what was verified and what was not. Then wait for the owner's explicit approval before any merge with `git merge --no-ff`, any move of the docs pointer, or the removal of the worktree (its submodules are removed first, as project CLAUDE.md requires). A sub-agent's report is not an approval.

---

## Dependencies & Execution Order

### Phase Dependencies

- **Setup (Phase 1)**: no dependencies.
- **Foundational (Phase 2)**: depends on Setup. Blocks every user story.
- **User Story 1 (Phase 3, P1, MVP)**: depends on Foundational.
- **User Story 2 (Phase 4, P2)**: depends on Foundational. Its run-side tasks (T053, T054) also wait for the run loop T040 of User Story 1.
- **User Story 3 (Phase 5, P2)**: depends on Foundational and on the run loop T040. Its exact pairing (T059) also needs the LEMON target of T005.
- **Docs submodule group**: needs the owner's approval. Its names come from Phase 2 (layout member, result members, stop reason 6, pairing), so it can start once the Phase 2 checkpoint is reached.
- **Polish (Phase 6)**: after the user stories in scope.

### User Story Completion Order

- **US1 first**: it is the MVP and needs nothing beyond Foundational.
- **US2 and US3** start after Foundational. Their Compute nails and format work does not need US1. Their run-side tasks wait for T040, the only US1 task that they need.

### Owner decisions (recorded 2026-12-06)

- **O-3, O-5, O-6**: decided, option A each (research section 5). No task waits for them.

### Within Each User Story

Tests (written, not run), then implementation, then the checkpoint.

### Parallel Opportunities

- Phase 2: T008, T009 and T010 run in parallel. T016 and T019 run in parallel with T011 to T015.
- US1 tests: T021 to T026 run in parallel. T027 follows T022 to T024.
- US1 implementation: the checker (T043, Python) and the WinUI page (T045) run in parallel with the C++ tasks. T028 to T032 and T034 share `motif.cpp` or `vector_pattern.cpp`, so they run in sequence.
- US2 tests: T047, T048, T049 and T050 run in parallel.
- US3 tests: T056 and T057 run in parallel.

### Implementation Strategy

**MVP first (User Story 1, hatching pattern)**:
1. Complete Phase 1: Setup.
2. Complete Phase 2: Foundational (blocks all stories).
3. Complete the hatching part of Phase 3: T028, T029, T030, T033, T037, T040, T041, T042, T043, T044 (hatching vectors) and T045.
4. Stop at the US1 checkpoint. The owner decides when a test runs.
5. Then add the other patterns: T031, T032, T034, T035, T038 and T039, and T046 (O-5 is decided).

**Incremental delivery**: Setup and Foundational, then US1 (MVP), then US2, then US3, then the docs group after the owner's approval, then Polish.

## Notes

- No task in this list runs a test, a build or a verification command. The owner asks for each run (project CLAUDE.md, TDD rule).
- Commits: English, Conventional Commits, title of at most 50 characters (project rule). One logical change per commit. The work stays on `feat/vector-path-cpu`.
- Edits are delegated to Haiku sub-agents only for tasks that touch different files (global rule 1.9). Each sub-agent prompt states the language, the commit format, the worktree, that no test runs, and what not to touch.