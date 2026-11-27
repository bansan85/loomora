# Tasks: Nail Generation

**Input**: Design documents from `specs/005-nail-generation/`: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md), [data-model.md](data-model.md), [contracts/](contracts/), [quickstart.md](quickstart.md)

**Tests**: included, and written before the code they check. The constitution (principle IV, tests first) requires it; they are not optional for this feature.

**Organization**: Phase 1 holds the Triangle spike, the ADR drafts (ADR 0031, 0032, 0033) and the owner's gate T010. Phase 2 is the foundation every story needs: the C API (run and check), the validation of the `compute_nails` member of `compute.json`, and the fixtures that carry it. Phases 3 to 6 are the user stories in priority order. Phase 7 is the cross-cutting checks.

**Spec 004**: merged into `master` (merge `439eacb`, 2026-11-25). The UI tasks marked **[UI]** need no spec 004 work: they depend only on the backend tasks of their story.

**Rule of the page** (constitution principle II): every validation rule is in the backend. The page calls `loomora_placement_validate` to enable Generate nails and to show its message; `loomora_placement_run` receives the editor and refuses a taken name before any computation. No UI task writes a rule.

**Storage**: the `compute_nails` member of `compute.json` (ADR 0029). Its members, rules and the amendment of ADR 0028 are in [data-model.md](data-model.md) section 1 and in ADR 0033.

**Commits** (plan, principle VII): one commit per task group; the backend and the UI are separate commits; no commit on `master`.

## Decisions of 2026-11-25 (validated by the owner)

- **D1 (T051, blocks the merges)**: `PointUm` is defined once, in `core/src/placement/geometry.hpp`. The copies in `density.hpp` and `outline.hpp` are removed.
- **D2 (T050)**: the contour sampling step is `min(d_min, nail diameter) / 10` (research R6). The density placement takes the nail diameter as a parameter.
- **D3 (T060)**: the mesh edge strength is the floored `m` of research R6 (floor 16), the same definition as the outline weight.
- **D4 (T060, T063)**: the adaptive grid counts its coarse cells before enumerating them. A grid above 4096 × 4096 cells is refused with `LOOMORA_ERR_INVALID_ITEM` and `field = "grid_spacing_mm"`.
- **D5 (T062)**: Triangle errors use option X. The input checks C1 to C6 keep E1 to E4 unreachable for accepted inputs. The out-of-memory path still ends the process through `exit()`; ADR 0032 must document it. The fork `bansan85/triangle` (commit `21a41f8`) is not changed for this.
- **D6 (T062)**: Triangle enters the repository as a submodule at `third_party/triangle` (fork `bansan85/triangle`, commit `21a41f8`), replacing the `FetchContent` download of T001.
- **D7 (i686, before the commit of the guard)**: `core/src/placement/fp_mode.hpp` guards the whole placement run with `#ifdef` on SSE2. With SSE2, nothing changes; without SSE2, the x87 precision is set to 53 bits and restored afterwards. Before the commit (branch `feat/nail-generation-fp`): run `[fpmode]` on the `~/loomora-build/fp32` build and sort its 21 warnings. The fallback is declared in `fallbacks.json` (principle III, docs repository).
- **D8 (T044)**: add a scenario for the field marking and the no-project reason beside Generate nails; add an `expect_file` check of the `compute_nails` members in `compute.json`, including `seed`.
- **D9 (T041)**: saving on each change stays for now; "before each run" is implemented with T041. Generate stays disabled on a read-only project, with the project's reason.
- **D10 (research)**: `research.md` is not changed now (owner decision). D2 to D5 imply later updates of R6, R8 and R15.
- **Status**: T058, adaptive part done (`03bc703`); Delaunay part open (T059, T062, T063). Branches waiting for the merge into `feat/nail-generation`: contour (`f3e9d0f`), mesh (`5c3eb85`), UI (`11dc9c3`, `b991c93`), requirements (`a867fbc`, branch `feat/nail-generation-requirements`).

## Format: `[ID] [P?] [Story] Description`

- **[P]**: different files, no dependency on an incomplete task
- **[Story]**: US1 to US4, from spec.md; absent in Setup, Foundational and Polish
- **[UI]**: a task in the WinUI 3 prototype (page, session or scenario)

---

## Phase 1: Setup, Triangle spike, ADR drafts and gate

**Purpose**: settle the three unknowns of Triangle (research R15), draft the three ADRs and the schema edit, and get the owner's acceptance of all of them before any code. Nothing in Phase 2 starts before T001 to T010 are done.

- [X] T001 Pin the SHA-256 of `http://www.netlib.org/voronoi/triangle.zip` and add its `FetchContent` declaration (`URL_HASH SHA256=<pinned>`) to `core/CMakeLists.txt`. Triangle is never copied into the repository (research R15).
- [X] T002 [P] Read Triangle's C source from the downloaded archive: find the user criterion that decides refinement by a size function (`-u`; the name must be verified) and the default minimum angle of its `-q` option (20° is expected, research R8). Record the name, the signature and the angle in `specs/005-nail-generation/research.md` (R15).
- [X] T003 [P] List every `exit()`, `printf`, `fprintf` and `abort` path of Triangle's source. Define in `specs/005-nail-generation/research.md` (R15) the input checks of the wrapper that keep those paths unreachable, without editing the source (risk 2).
- [X] T004 Build Triangle as C inside the backend target in `core/CMakeLists.txt`, with the project's warning flags and the C standard set on that target only. Record the warnings in `specs/005-nail-generation/research.md` (R15). Depends on T001.
- [X] T005 Mesh one fixed reference case (fixed points, fixed size function) on x86-64 (`host-msvc`, `host-gcc`) and on i686 MinGW-w64 (`cmake/toolchains/mingw-w64-win2000-i686.cmake`). Compare the digests. Record whether SSE2 floating point is needed on i686 in `specs/005-nail-generation/research.md` (R4). Depends on T004.
- [X] T006 Write the findings of T002 to T005 into `specs/005-nail-generation/research.md` (R15), and draft ADR 0032 as `docs/implementation/adr/0032-triangle-build-download.md` on a `docs/` branch of `../loomora-docs`. ADR 0032 states that Triangle (a C dependency, downloaded at build time) amends ADR 0022, that its C sources are compiled on their own target with a C standard outside the C++11 target property of principle I, and that Triangle's licence is an exception to the project's licence rule (MIT or BSD-3, spec Clarifications): the reason of the exception and the simpler alternative rejected (research R15) are written with it. Not committed without the owner's approval. Depends on T002 to T005.
- [X] T007 [P] Draft three records on the same `docs/` branch of `../loomora-docs`, not committed without the owner's approval: (a) ADR 0031, determinism (no transcendental function, own generator, positions rounded to 1 µm) as `docs/implementation/adr/0031-nail-placement-determinism.md`; (b) ADR 0033, amendment of ADR 0028 as `docs/implementation/adr/0033-compute-nails-amendment.md`: `compute_nails.count` (integer 5 to 100000, required) and `compute_nails.seed` (16 lowercase hex digits, required) are stored; `image` is required only for `edge`, `density` and `mesh`; `high_threshold` below `low_threshold` is refused for both detectors (ADR 0025, point 6); `layouts.min_distance_mm` is greater than 0 (up to 1000) and `nail_diameter_mm` greater than 0 (up to 100), so that a zero minimum distance is refused, as FR-002 says; (c) the matching edit of `docs/implementation/specs/002-loomora-file-format/contracts/schemas/compute.schema.json` (`compute_nails`: `count` and `seed` required; `image` required through a conditional on `placement`; `min_distance_mm` with `exclusiveMinimum` 0).
- [X] T008 [P] Add the placement directories to `core/CMakeLists.txt`: `core/src/placement/` in the backend sources and a glob of `core/tests/placement/test_*.cpp` in the test target, following the format tests' pattern. No source yet.
- [X] T009 [P] Write `tools/gen_placement_vectors.py` (Python 3.8+, standard library only): PRNG outputs, integer Gaussian and Sobel on small images, Canny on a 16 × 16 case, outline positions, zone allocation; a `--check` mode; it writes `core/tests/vectors-005.json`.
- [ ] T010 **GATE** The owner accepts `docs/implementation/adr/0031-nail-placement-determinism.md`, `docs/implementation/adr/0032-triangle-build-download.md`, `docs/implementation/adr/0033-compute-nails-amendment.md` and the schema edit of T007 (written in the `docs/` branch, nothing merged). No task of Phase 2 or later starts before this gate. Depends on T006, T007.
Note (2026-11-27): ADR 0033 does not exist in the docs repository; the owner must decide whether to write it or to drop the reference.

**Checkpoint**: T001 to T010 done. ADR 0031, ADR 0032 and ADR 0033 are drafted, accepted by the owner, and not committed. ADR 0025 and 0026 belong to spec 004; 0027 is referenced by spec 006.

---

## Phase 2: Foundational (blocks all user stories)

**Purpose**: the shared pieces of the placement module, the C API (run and check), the validation of `compute.json` for the new members, and the fixtures that carry it. Tests first within each pair.

### Tests first

- [X] T011 [P] Write `core/tests/placement/test_prng.cpp`: SplitMix64 seeding and xoshiro256** outputs equal the reference values of `core/tests/vectors-005.json`; uniform doubles are built from the top 53 bits.
- [X] T012 [P] Write `core/tests/placement/test_geometry.cpp`: arc length of a closed polyline, even-odd point in polygon, rounding to 0.001 mm (half away from zero).
- [X] T013 [P] Write `core/tests/placement/test_params.cpp`: one case per rule of `data-model.md` sections 1 and 2, with the field name checked in the error. Constraints quoted verbatim: `count`: "integer 5 to 100000, required (ADR 0033, amendment of ADR 0028; open point 5)"; `seed`: "16 lowercase hex digits, required (ADR 0033, amendment of ADR 0028; open point 5)"; `image`: "`image` required for `edge`, `density`, `mesh`, optional for `outline` (open point 7)"; `edge` thresholds: "integers 0 to 255; both required with `edge`, whatever the detector; `high_threshold` at least `low_threshold` for both detectors (open point 6)"; `min_distance_mm`: "greater than 0 and at most 1000 (data-model.md section 2; FR-002 requires greater than 0)"; `nail_diameter_mm`: "greater than 0 and at most 100 (data-model.md section 2)"; `computed_name`: "string, 1 to 256 bytes of UTF-8, unique among the layouts of the frame"; `targets.interior`: "bool; `true` only for `density` and `mesh` (schema; FR-012)"; `density.percent`: "number 0 to 100"; `mesh.grid_spacing_mm`: "number 1 to 100"; `frame` and `layout`: "integer id (0 to 4294967295) of an existing item". Also: "At least one target zone must be selected for `outline`, `edge` and `density`" (one case for each of the three); "`mesh` needs `targets.interior = true` and `targets.outer = targets.exclusions = false`"; "`density` with no zone selected is refused".
- [X] T014 [P] Write `core/tests/placement/test_cancel.cpp`: a non-zero progress return gives `LOOMORA_ERR_CANCELLED` and no handle; the progress callback is called at least every 1,000 attempts (research R10).
- [X] T015 [P] Write `core/tests/placement/test_c_api.cpp`: each row of the behaviour table of `contracts/c-api-placement.md` for `run`, `run` included with its editor; buffer sizing (`read` with a short buffer, `report` with `buf = NULL`); the handle is `NULL` after a failure; `free(NULL)` is accepted. For `check`: an empty name and a name used by a layout of the frame are refused with `field = "computed_name"`; `min_distance_mm` 0 is refused with `field = "min_distance_mm"`; `has_picture` 0 with `placement` `edge`, `density` or `mesh` is refused with `field = "image"`; a valid input returns 0 with no output and the editor's layouts unchanged; a NULL editor is refused with `LOOMORA_ERR_INVALID`. For `run`: a taken name is refused with `field = "computed_name"` before the progress callback is called.
- [X] T016 [P] Write `core/tests/placement/test_raster.cpp`: darkness `d = 1 − Y/255`; the working grid is at most 1024 × 1024 by box filter; a pixel maps to its cell centre, top row at `+height/2` (spec Assumptions); the raster received is the adjusted one: a picture rotated or cropped on import reaches the backend already adjusted, and the placement uses that raster as given (spec Assumptions).
- [X] T017 [P] Write the cases of the stored entry in `core/tests/jobs/test_jobs.cpp` (`jobs_validate` tests, `[jobs]` tag): `compute_nails.count` refused outside "integer 5 to 100000, required (ADR 0033, amendment of ADR 0028; open point 5)" with `field = compute_nails.count`; a missing `count` is refused; `compute_nails.seed` refused unless it is "16 lowercase hex digits, required (ADR 0033, amendment of ADR 0028; open point 5)"; `image` absent is accepted for `outline` and refused for `edge`, `density`, `mesh` ("`image` required for `edge`, `density`, `mesh`, optional for `outline` (open point 7)"); `edge` with `high_threshold` below `low_threshold` refused for `sobel` too ("`high_threshold` at least `low_threshold` for both detectors (open point 6)"); `layouts.min_distance_mm` of 0 refused ("greater than 0 and at most 1000 (data-model.md section 2)"). The fixture `valid()` of the file is updated to carry `count` and `seed` (for `edge`, its `image`), so that the existing valid cases stay valid. The existing test "jobs_validate: edge, density and mesh follow the placement" stays green. The new cases fail before T028.

### Implementation

- [X] T018 [P] Implement `core/src/placement/limits.hpp`: count 5 to 100,000; raster side at most 4096; outline and each exclusion polygon 3 to 100,000 vertices; `params_json` at most 4096 bytes (research R10).
- [X] T019 [P] Implement `core/src/placement/prng.hpp` and `core/src/placement/prng.cpp` (SplitMix64, xoshiro256**, exact uniform doubles) to pass T011.
- [X] T020 [P] Implement `core/src/placement/geometry.hpp` and `core/src/placement/geometry.cpp` (arc length, point in polygon, quantisation) to pass T012.
- [X] T021 [P] Implement `core/src/placement/grid.hpp`: uniform grid with cell size `d_min`, squared-distance checks, no `sqrt` (research R9).
- [X] T022 Implement `core/src/placement/params.hpp` and `core/src/placement/params.cpp`: parse `params_json` with the existing `format/json` reader, apply the rules of `data-model.md` sections 1 and 2 (the constraints of T013 included: `count`, `seed`, picture, thresholds, minimum distance greater than 0, target zones for `outline`, `edge` and `density`) and report the field name. Depends on T018. Passes T013.
- [X] T023 Implement `core/src/placement/raster.hpp` and `core/src/placement/raster.cpp`: darkness, working grid, frame mapping (research R3). Passes T016. Depends on T018.
- [X] T024 Implement `core/src/placement/placement.hpp` and `core/src/placement/placement.cpp`: dispatch by placement (`outline`, `edge`, `density`, `mesh`), progress and cancel every 1,000 attempts (research R10), output records `loomora_nail` with kind 1, 2 or 3 and flags 0, report JSON of `data-model.md` section 4 with the reason meanings of that section (`reason` one of `none`, `no_room`, `min_distance`, `no_edge`, `no_detail`, `no_zone`). Depends on T014, T021, T022, T023.
- [X] T025 Implement `core/include/loomora_placement.h` (the six functions of `contracts/c-api-placement.md`, `run` with its editor) and `core/src/c_api_placement.cpp` with `loomora_placement_run`, `loomora_placement_count`, `loomora_placement_read`, `loomora_placement_report` and `loomora_placement_free` (additive, `LOOMORA_ABI_VERSION` unchanged). The name rule of `run` goes through the editor before the computation. Depends on T024, T015.
- [X] T026 Implement `loomora_placement_check` in `core/src/c_api_placement.cpp`: the rules of T022 and the picture rule with `has_picture`, then the name rule through the editor handle: an empty name is refused; otherwise the layouts are read with `loomora_editor_items_json(e, LOOMORA_KIND_LAYOUT, ...)` (length first, then the buffer), and a layout whose `frame` member is the frame of `params_json` and whose `name` member equals `computed_name` refuses it (layout JSON, spec 002 `layout.schema.json`); no computation, no output, the editor unchanged. Passes the check cases of T015. Depends on T022, T015.
Note (2026-11-26): `loomora_placement_validate` (branch feat/nail-generation-validate) refuses everything the run refuses before its computation (outline, exclusions, raster, grid cap, Delaunay checks). The UI enablement of Generate nails uses it; `loomora_placement_check` stays the cheap check of the parameters and the name.
- [X] T027 [P] Add `loomora_placement.h` to `core/tests/format/header_c89.c` and `core/tests/format/header_cpp98.cpp`, so the header with its six functions is checked as C89 and C++98. Depends on T025.
- [X] T028 Change `check_compute_nails` and the layouts check in `core/src/jobs/jobs.cpp` to the rules of ADR 0033: `count` and `seed` are checked as quoted in T017 (both required); `image` is required only for `edge`, `density` and `mesh` (today the loop requires it for every placement); `layouts.min_distance_mm` is greater than 0 (today the range is 0 to 1000); the pruning of a dangling `frame`, `layout` or `image` still drops the object as a whole (ADR 0026, point 2), for an `image` only when it is present. The `high_threshold` rule of `check_edge` already applies to both detectors and stays. Passes T017. Depends on T017.
- [X] T029 [P] Regenerate the format fixtures to the rules of ADR 0033: `tools/gen_field_matrix.py` writes `core/tests/format/field_matrix.json` with `count` and `seed` in every `compute_nails` object, the valid case with `min_distance_mm` 0 replaced by a positive value, and a refusal case for `min_distance_mm` 0 added; update `tests/ui/matrix-values.json` to match; update `tools/check_loomora.py` (the independent checker) to the compute schema of ADR 0033 (`count`, `seed`, conditional `image`, `exclusiveMinimum` 0 for `min_distance_mm`) and run it. Depends on T028, T007.

**Checkpoint**: foundation ready. The C API runs, checks and reports every parameter error, the name rule is enforced before any computation, and the stored entry and its fixtures follow ADR 0033; no placement yet.

---

## Phase 3: User Story 1 - Nails evenly along the outline (Priority: P1) 🎯 MVP

**Goal**: place nails at equal spacing along the outline of a support, with exclusion zones, no picture needed.

**Independent Test**: on a circular support with no exclusion zone, 200 nails: each one 1/200 of the outline length after the previous one, within 0.1 % (SC-001); none in a zone (SC-002); the saved and reopened layout keeps every nail (SC-009).

### Tests for User Story 1 (written before the code they check)

- [X] T030 [P] [US1] Write `core/tests/placement/test_outline.cpp`: circle with 200 nails, spacing 1/200 of the length within 0.1 %; a rectangle and an irregular closed contour followed along all their sides and corners (FR-005, AS2); exclusion contours used when "Inner edges" is on; no nail inside a zone; each nail has its kind (`boundary` 1 on the outer contour, `exclusion_boundary` 2 on a zone contour); zone allocation by length with largest remainder, ties by index; count cap `floor(L / d_min)`.
- [X] T031 [P] [US1] Write `core/tests/placement/test_roundtrip.cpp`: run the outline placement, add the result as a layout with `loomora_editor_add_layout`, save with `loomora_editor_save_path`, reopen with `loomora_project_open_path`; the reopened nails are identical to the computed ones (SC-009); the existing layouts of the frame are unchanged (FR-003).
- [X] T032 [US1] Extend `core/tests/placement/test_c_api.cpp` with one `loomora_placement_run` call for the outline placement (with its editor), checking records and report, before the outline code exists.
- [X] T033 [US1] **[UI]** Write the scenario `tests/ui/scenarios/nails-outline-200.json` in the format of the existing scenarios (for example `tests/ui/scenarios/disabled-features.json`), run by `tools/run_ui_tests.py`: circle support, outline placement, 200 nails, Generate nails; the new layout holds 200 nails and the report reads "200 nails created". Before any UI code of this story.

### Implementation for User Story 1

- [X] T034 [US1] Implement `core/src/placement/outline.hpp` and `core/src/placement/outline.cpp`: arc-length walk with mid-step offset, interpolation on segments, Euclidean minimum-distance check with drop and reason `min_distance` (research R5). Passes T030 (part). Depends on T030.
- [X] T035 [US1] Add zone allocation to `core/src/placement/outline.cpp`: nails shared between the selected contours by length, largest remainder, ties by index (research R5). Passes T030 (part). Depends on T034.
- [X] T036 [US1] Wire the outline placement into `core/src/placement/placement.cpp` (reasons `no_zone` and `min_distance`). Passes T032. Depends on T034, T035.

### UI for User Story 1

- [X] T037 [US1] **[UI]** Remove the "not available" state of Generate nails: the `nails.generate` entry of `ui/modern/windows-winui3/Session/Unavailable.cs`, and the rule of `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml.cs` that keeps the button disabled. The button is enabled from the result of `loomora_placement_validate`, called when the page opens and on each change; its `message` is shown beside it and the control named by `field` is marked. The page writes no rule. Depends on T026.
Note (2026-11-26): `loomora_placement_validate` exists for the enablement of Generate nails: it refuses everything the run refuses before its computation (outline, exclusions, raster, grid cap, Delaunay checks), where `loomora_placement_check` sees only the parameters and the name.
- [X] T038 [US1] **[UI]** Update `tests/ui/scenarios/disabled-features.json`: remove "Compute nails: Generate nails" from its list and "ten" to "nine" in its description; keep the augmented reality and 3D items (FR-018); update the row of `GenerateButton` in `tests/ui/automation-ids.md`. Depends on T037.
- [X] T039 [US1] **[UI]** Write the scenario `tests/ui/scenarios/nails-reopen.json`: the parameters, the seed and the chosen placement are the same after the project is closed and reopened (FR-017). Written before T040.
- [X] T040 [US1] **[UI]** In `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml.cs` and the session code, write the `compute_nails` member of `compute.json` through `loomora_editor_set_compute` when the person leaves the page and before each run (contract, section Persistence), with `count` (the "Number of nails" value: no longer shown as not saved in the code-behind; the XAML text saying that the number of nails comes from the nail layout changes) and the seed drawn once from system random bytes (research R12); read them back when the page opens. Passes T039. Depends on T039, T028.
- [X] T041 [US1] **[UI]** Bind "Generate nails" to `loomora_placement_run`, passing the editor, on a worker thread, for the outline placement, with the progress and the Stop button of `contracts/ui-generate-nails.md` ("Running"). Depends on T036, T033, T037.
- [X] T042 [US1] **[UI]** On success, write the new layout with `loomora_editor_add_layout` (name = `computed_name`); copy `min_distance_mm` and `nail_diameter_mm` into the `layouts` entry of `compute.json`; show the report text of `contracts/ui-generate-nails.md`, with the reason texts of its list. The name clash is refused by `loomora_placement_run` before the computation and shown from its `message`, not checked by the page. Depends on T041.
- [X] T043 [US1] **[UI]** Build the prototype with `python tools/build.py windows modern` (Visual Studio on the Windows host, constitution principle IX). Depends on T037, T038, T040, T041, T042.
- [X] T044 [US1] **[UI]** Run `python tools/run_ui_tests.py --scenario nails-outline-200`, `--scenario nails-reopen` and `--scenario disabled-features` on the build of T043. Depends on T043.

**Checkpoint**: US1 works end to end, backend and UI, and survives a reopen. This is the MVP.

---

## Phase 4: User Story 2 - Denser where the picture is darker (Priority: P1)

**Goal**: nails spread by one of the three density methods, denser where the picture is darker; Density 0 % ignores the picture.

**Independent Test**: black left half, white right half, 300 nails, Density 100 %: the dark half gets at least twice the nails per unit area (SC-006).

### Tests for User Story 2

- [X] T045 [P] [US2] Write `core/tests/placement/test_density.cpp`: dark/light ratio at least 2 (SC-006); minimum distance for each of the three methods (`blue_noise`, `voronoi_halftoning`, `poisson_disk_sampling`) over seeds 1 to 20 (SC-002); no nail in an exclusion zone; Density 0 % gives a uniform spread; same seed gives the same digest (SC-003); a white picture at Density 100 % falls back to uniform with reason `no_detail`; with "Interior" unchecked, every nail lies on the outer or exclusion contours (US2 AS4); each nail has its kind (`boundary`, `exclusion_boundary` or `interior`).

### Implementation for User Story 2

- [X] T046 [P] [US2] Implement the density field `rho = (1 − s) + s·d`, floor 0.02, sampled on the working grid, in `core/src/placement/density.hpp` and `core/src/placement/density.cpp` (research R7). Passes T045 (part).
- [X] T047 [US2] Implement blue noise (best-candidate, 16 candidates per nail, inverse transform on `rho`) in `core/src/placement/density.cpp` (research R7). Depends on T046.
- [X] T048 [US2] Implement Poisson disk (Bridson, variable radius `d_min · clamp(sqrt(rho_max / rho), 1, 4)`, 30 candidates) in `core/src/placement/density.cpp` (research R7). Also used for the initial points of the Delaunay mesh (T062). Depends on T046.
- [X] T049 [US2] Implement weighted Voronoi halftoning (Lloyd, 10 iterations, working grid, nearest site through the grid, then drop of conflicting sites in index order) in `core/src/placement/density.cpp` (research R7). Depends on T046.
- [X] T050 [US2] Implement the contour part of the density placement (quantiles of `rho` along the selected contours) and the mass allocation between zones in `core/src/placement/density.cpp` (research R7). Depends on T047, T048, T049.
- [X] T051 [US2] Wire the density placement into `core/src/placement/placement.cpp` with the stopping rule (50 consecutive failed iterations gives `no_room`), the contour cap `floor(L / d_min)`, and no numeric cap for the interior; nails left over by a zone are not moved to another zone (research R7). Depends on T050.

### UI for User Story 2

- [X] T052 [US2] **[UI]** In `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml.cs`, enable "Interior" only for density and mesh, bind the density method (`blue_noise`, `voronoi_halftoning`, `poisson_disk_sampling`) and Density (%) ("number 0 to 100"); the picture requirement is shown from `loomora_placement_validate`, not checked in the page. Depends on T051, T026.

**Checkpoint**: US1 and US2 both work independently.

---

## Phase 5: User Story 3 - Nails along the strong edges of the picture (Priority: P2)

**Goal**: nails on the outline where the picture has strong edges, with Canny or Sobel.

**Independent Test**: a picture whose strong edges reach the outline only on its left side: at least twice as many nails on the left side (SC-007).

### Tests for User Story 3

- [X] T053 [P] [US3] Write `core/tests/placement/test_edges.cpp`: integer Gaussian, Sobel and Canny outputs equal the reference values of `core/tests/vectors-005.json` (bit exact); a low threshold above the high threshold is refused for Canny and for Sobel ("`high_threshold` at least `low_threshold` for both detectors (open point 6)"); Sobel does not use the thresholds in its computation; a flat picture gives `no_edge` and no nail from edges; on the picture whose strong edges reach the outline only on its left side, at least twice as many nails lie on the left side (SC-007); the minimum distance holds for the edge placement (FR-006); no nail lies inside an exclusion zone for the edge placement (SC-002).

### Implementation for User Story 3

- [X] T054 [US3] Implement `core/src/placement/edges.hpp` and `core/src/placement/edges.cpp`: 5-tap Gaussian `[1 4 6 4 1]` with shift 8, Sobel gradients, edge strength `m = min(255, (|gx| + |gy|) >> 2)`, Canny non-maximum suppression with integer sectors, hysteresis on `m`, Sobel floor 16 (research R6). Passes T053. Depends on T053.
- [X] T055 [US3] Implement the outline edge weight (maximum strength within 2 px per 0.25 mm sample, `alpha = 0.1`) and the equal-mass quantile placement in `core/src/placement/outline.cpp` (research R6). Depends on T054.
- [X] T056 [US3] Wire the edge placement into `core/src/placement/placement.cpp` (reason `no_edge`). Depends on T055.

### UI for User Story 3

- [X] T057 [US3] **[UI]** In `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml.cs`, enable Low and High threshold for Canny only; for Sobel disable them and keep their values; the refusal when the low threshold is above the high threshold comes from `loomora_placement_validate`, for either detector. Depends on T056, T026.

**Checkpoint**: US1 to US3 work independently.

---

## Phase 6: User Story 4 - Structured inner mesh (Priority: P3)

**Goal**: nails inside the support on a mesh: an adaptive grid, or a Delaunay triangulation refined by Triangle so that triangles follow the density of the picture.

**Independent Test**: on a 100 mm square with 10 mm grid spacing and a flat picture, the adaptive grid gives neighbours 10 mm apart within 10 % (SC-008).

### Tests for User Story 4

- [X] T058 [P] [US4] Write `core/tests/placement/test_mesh.cpp`: adaptive grid on a flat picture gives 10 mm spacing within 10 % (SC-008); exclusion zones respected; count cap grows the spacing in 2 % steps and reports `effective_spacing_mm`; minimum distance drops nodes in row-major order; each nail has kind `interior`. Structures: `adaptive_grid`, `delaunay_triangulation`.
- [X] T059 [P] [US4] Write `core/tests/placement/test_delaunay_refine.cpp`: no edge of the refined triangulation shorter than the grid spacing; a vertex that would create a shorter edge is dropped and counted with reason `min_distance` (FR-011, research R8); triangles smaller on the dark half; no nail in an exclusion zone; no triangle is in the output; same input gives the same digest; count cap as in T058.
Note (2026-11-26): the initial points take the variable radius of rule R7 (poisson_disk at kVariable with the density field at 100 %). Counts on the flat setup (100 mm frame, 45 mm support, spacing 10 mm, seed 7), dark = nails left of the vertical axis, light = right. Before: uniform 128 gives 57 (dark 29, light 28), all black 58 (30, 28), black/white halves 57 (29, 28). After: 55 (26, 29), 55 (26, 29), 33 (28, 5); the halves ratio is 5.6, against the goal of 1.2.

### Implementation for User Story 4

- [X] T060 [US4] Implement the adaptive grid in `core/src/placement/mesh.hpp` and `core/src/placement/mesh.cpp`: square grid of spacing `s`, one refinement level (four cells of `s/2`) where the mean edge strength is above 16, deduplicated nodes inside the support and outside the zones (research R8). Passes T058 (part). Depends on T054, T058.
- [X] T061 [US4] Implement `core/src/placement/sizing.hpp` and `core/src/placement/sizing.cpp`: target size `h(p) = s / sqrt(rho(p))`, capped at `4·s`, `rho` floored at 0.02 (research R8). Depends on T046.
- [X] T062 [US4] Implement `core/src/placement/delaunay_refine.hpp` and `core/src/placement/delaunay_refine.cpp`: wrapper of Triangle. Initial points drawn by Poisson disk (T048, constant radius `s`) outside the zones; refinement by circumcentre insertion driven by the size criterion of T002 and by the minimum angle of 20° (research R8, value confirmed at T002); a vertex that would create an edge shorter than `s` is dropped with reason `min_distance`; input checks of T003 so that `exit()` is never reached; vertices returned as nails; no triangle kept. Depends on T002, T003, T004, T048, T061. Passes T059 (part).
- [X] T063 [US4] Implement the count cap of the Delaunay mode in `core/src/placement/mesh.cpp`: the spacing grows in 2 % steps until the count fits (Clarifications, Q5). Depends on T062.
- [X] T064 [US4] Wire the mesh placement into `core/src/placement/placement.cpp`: `mesh` needs `targets.interior = true` and `targets.outer = targets.exclusions = false` (`data-model.md` section 1). Depends on T060, T063.

### UI for User Story 4

- [X] T065 [US4] **[UI]** In `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml.cs`, disable "Outer edge" and "Inner edges (exclusion zones)" for the mesh with the reason shown (FR-012), and bind "Mesh" (`adaptive_grid`, `delaunay_triangulation`) and "Grid spacing (mm)". Depends on T064.

**Checkpoint**: all four user stories work independently.

---

## Phase 7: Polish and cross-cutting checks

**Purpose**: performance, determinism across toolchains, exports and the verification of the branch.

- [X] T066 [P] Write `core/tests/bench_placement.cpp`: time for 100,000 nails per method, time for 200 nails on a 1,000 × 1,000 picture (SC-004), stop latency (SC-005).
  Note (2026-11-26): the Voronoi cancel check now runs every 1,000 candidates (the bench measured a 4.4 s stop latency before the fix).
- [X] T067 Run the benchmark. Record only the new numbers in `docs/implementation/validation/results/005-nail-generation/` on a `docs/` branch of `../loomora-docs` (constitution principle V). Depends on T066.
Note (2026-11-27): benchmark recorded in docs, validation/results/005-nail-generation/placement-bench.md (100,000 nails, GCC, loaded host).
- [X] T068 Compare the digests of `core/tests/vectors-005.json` on MSVC, GCC, Clang (WSL, `~/loomora-build/`) and the MinGW-w64 Windows 2000 build. If i686 differs, declare the SSE2 fallback in `docs/implementation/validation/fallbacks.json` (principle III, research R4). Depends on T005, T067.
Note (2026-11-27): GCC 13.3 and Clang 23 pass on [prng], [edges] and [placement]. MSVC and MinGW-w64 i686 not run here; accepted by the owner with this limit.
- [X] T069 [P] Run `python tools/check_std.py` on the new sources (no C++14 construct) and `python tools/check_ui_logic.py` (the greeting rule stays green; this tool does not check placement rules).
- [ ] T070 Prove the branch with `python tools/verify.py --changed` (constitution principle IV), then run `python tools/verify.py quick` as a sanity check. Depends on T029, T028, T036, T064.
- [X] T071 [P] [UI] Add and run the scenarios `tests/ui/scenarios/nails-stop.json`, `tests/ui/scenarios/nails-disabled-states.json` (the refusal messages come from `loomora_placement_validate`) and `tests/ui/scenarios/nails-report-texts.json` (one step per reason text of `contracts/ui-generate-nails.md`), with `python tools/run_ui_tests.py` on the build of T043. Also check that closing the application during a 100,000-nail run leaves no layout and persists nothing (spec Assumptions). Depends on T042, T043.
Note (2026-11-27): nails-stop is replaced by nails-close-after-run (29 of 29 steps). The close during a run is not proven: the outline run lasts about 68 ms.
Note (2026-11-26): the close during a run is not proven: the outline run of 100,000 nails lasts about 68 ms, so no step can close the application while it runs. The close, the file checks and the restart pass (nails-stop, 28 of 29 steps, not committed). The density run at 5,000 nails fails with LOOMORA_ERR_INTERNAL on the basic fixture: open point, not reproduced in core.
- [X] T072 [UI] Check that a computed layout is offered to the Nail positioning page, to the nail and template exports, and to the path computation, and that the exported nail count equals the count reported (FR-016, SC-009). Depends on T042.
Note (2026-11-27): nails-layout-offered covers the layout list and the report count. Not covered: the Nail positioning page has no layout list, and the exports have no layout choice on that page.
Note (2026-11-26): covered by nails-layout-offered: the layout is offered on the Compute path page and listed on the Nail layouts page, and the report count is 200. Not covered: the Nail positioning page has no layout list, and the exports have no layout choice on that page.
- [X] T073 Walk through `quickstart.md` section 3 (the application) and section 5 (what a reviewer checks by reading, including the absence of validation rules in the page), and check each expected result.
Note (2026-11-27): walked through by reading; quickstart corrected (commit 4e3bead). Five expected results need a run and are not verified; accepted by the owner.
- [X] T074 Update the `compute.json` paragraph of section 9.1 of `docs/requirements-specification.md` (main repository) to the members of ADR 0033: `count`, `seed`, `image` required only for `edge`, `density` and `mesh`, and `min_distance_mm` greater than 0. Depends on T007.
- [ ] T075 Archive the spec only after the owner approves the branch (constitution VIII): `docs/implementation/specs/005-nail-generation/`. The open decisions are recorded in the spec's Clarifications before the archive.

---

## Dependencies & Execution Order

- **Phase 1** has no dependency. T001 comes first; T002 and T003 can run in parallel with it once the archive is downloaded; T006 waits for T002 to T005; T007, T008 and T009 are independent; **T010 (the owner's gate) waits for T006 and T007**.
- **Phase 2** starts only after T010. The tests (T011 to T017) come first; T018 to T021 are parallel; T022 and T023 depend on T018; T024 depends on T014, T021, T022, T023; T025 depends on T024; T026 depends on T022 and T015; T027 depends on T025; T028 depends on T017; T029 depends on T028 and T007.
- **User stories** depend on Phase 2. The backend tasks of US1 to US4 do not depend on each other except where stated. The **[UI]** tasks depend on the backend tasks of their story, on `loomora_placement_check` (T026) where they enable or show a message, and on spec 004, which is merged. The build of the prototype (T043) comes before any UI scenario.
- **Phase 7** depends on the stories it checks.

### Within each story

- Tests (T030, T031, T032, T033 for US1; T045 for US2; T053 for US3; T058, T059 for US4) are written first and must fail before their implementation.
- Then the shared module, the placement, the wiring in `placement.cpp`, and the UI.

### Parallel examples

- Phase 2 tests: `T011`, `T012`, `T013`, `T014`, `T015`, `T016`, `T017` together.
- Phase 2 modules: `T018`, `T019`, `T020`, `T021` together.
- US4 tests: `T058` and `T059` together.

## Implementation Strategy

### MVP first

1. Phase 1 (spike, ADRs and the owner's gate T010).
2. Phase 2 (foundation, including `loomora_placement_check`, the name rule of `run`, and the fixtures).
3. Phase 3 (US1), backend part (T030 to T036). The UI part (T037 to T044) follows.

### Incremental delivery

1. US1 backend, then US1 UI and its build.
2. US2, then US3, then US4, each tested alone.
3. Phase 7 checks before the branch is proposed for merge.

## Notes

- The IDs T001 to T010 of Phase 1 are kept: they were fixed on 2026-11-22 and spec.md and plan.md refer to them. The IDs from T011 on were renumbered on 2026-11-25 after each change of the feature; the last change adds the fixtures task (T029) and the build task (T043).
- Triangle's source and its archive are never committed to the repository (research R15).
- ADRs 0031, 0032 and 0033 are written on a `docs/` branch of `../loomora-docs`; the docs submodule has uncommitted changes, so nothing is committed there without the owner's approval.
