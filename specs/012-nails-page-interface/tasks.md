# Tasks: Nails page interface (three tabs, dropdowns, picture edits)

**Input**: Design documents from `specs/012-nails-page-interface/` (plan.md, spec.md, research.md, data-model.md, contracts/nails-page.md, quickstart.md)

**Prerequisites**: plan.md and spec.md are required. research.md, data-model.md, contracts/ and quickstart.md are used.

**Tests**: included. The project is test-first (constitution IV): iteration 1 writes the tests, and nothing runs them until iteration 3.

**Organization**: the tasks are grouped in **iterations**, not in user story phases, as the owner asked. Iterations run one after the other. The tasks inside one iteration run in parallel: they write different files, and none of them waits for another task of the same iteration. Story labels (`[US1]` to `[US7]`) are kept on the tasks that serve one story, for traceability. A task that serves several stories names them in its description.

**Rules for every task**:
- Do not ask the owner to validate a document. Carry the task to its end and report at the end.
- Do not run a test, a build or `verify.py` in iterations 0, 1 and 2.
- Quote the constraint of a field verbatim when the task implements or tests it (data-model.md).
- Every task runs in the worktree created by T000.

## Format: `[ID] [P?] [Story?] Description`

- **[P]**: can run in parallel with the other tasks of the same iteration.
- **[Story]**: the user story the task serves, when one story is concerned.
- The ID follows the execution order, iteration by iteration.

---

## Iteration 0: Setup (one task)

Depends on: nothing. Writes no file in the repository.

- [x] T000 Create the worktree and clone its submodules. From the main checkout, run `git worktree add ../loomora-nails-page -b feat/nails-page-interface master`. Then, in `../loomora-nails-page`, run `git -c protocol.file.allow=always submodule update --init docs/implementation`. Check that `docs/implementation/specs/011-nails-wizard/` and `docs/implementation/specs/002-loomora-file-format/contracts/schemas/` exist. Report the branch and the worktree path.

---

## Iteration 1: Tests, read-only checks and docs (parallel)

Depends on: T000. No test is run. Each task writes only the files named in it.

- [x] T001 [P] Run the checks of research R9 and R6 and record the answers. Read only: no source file is edited. Write `specs/012-nails-page-interface/research-checks.md` with one entry per check, giving the answer, the file and the line:
  1. Where the fit enters the placement in `core/src/c_api_placement.cpp` (R9.1).
  2. The disabled look of `SelectorBarItem` in the WinUI 2.6.5 generic styles (R9.2).
  3. Whether `geometry.zoom` in `compute.schema.json` is the Size control, in percent (R9.3).
  4. Whether the read path already checks nailing area names, and where (R6).
  5. Where `loomora_jobs_validate` is implemented (`core/src/c_api_jobs.cpp`, `core/src/jobs/jobs.cpp`), and how it reads the name of a composition in compute.json.
  Write scope: `specs/012-nails-page-interface/research-checks.md` only.

- [x] T002 [P] Write the core tests, red at first. Register every new file in `core/tests/CMakeLists.txt`. Cover these cases:
  - [US3] Circular fit, in `core/tests/placement/test_circular_fit.cpp` (new): a picture with fit `circular` has no picture outside the ellipse inscribed in the crop. A fit `rectangular` keeps the picture as it is. An absent fit key means `rectangular`. An unknown fit value is refused with the field `fit`.
  - [US1] Nailing area name rule, in `core/tests/placement/test_nailing_area_name_project.cpp` (new): two nailing areas of two supports of the same project cannot share a computed name. A nailing area name used on another project file is allowed.
  - [US1] Per-frame tests moved to the project scope, in `core/tests/placement/test_c_api.cpp`: the tests named "placement run: a name used by a layout of the frame is refused before the progress callback", "check: an empty name and a name used by a layout are refused with computed_name" and "validate: a name used by a layout is refused as computed_name, editor unchanged" assert the project scope. Add one case: the same name on another frame of the project is refused. Report the change and its reason.
  - [US7] Composition name rule, in `core/tests/format/test_composition_name.cpp` (new), through `loomora_jobs_validate`: an empty name is refused with the field `name`. A name of 256 Unicode characters is accepted, and 257 characters is refused (`maxLength` 256 in `compute.schema.json` counts characters). The test uses multi-byte characters, so that a byte count fails it. A name that another composition of the project uses is refused with the code `composition.duplicate_name`, the field `name` and the reason "a composition of the project already has this name". A name used in another project file is accepted. A rename to a name that another composition uses is refused. After a composition is deleted and compute.json is stored with `loomora_editor_set_compute`, its name is free.
  - [US2] Nailing area shape tokens, in `core/tests/shape/test_nailing_area_shape_tokens.cpp` (new): the eleven tokens `circle`, `ellipse`, `rectangle`, `square`, `regular_polygon`, `heart`, `drop`, `star`, `clover`, `crescent`, `free` survive a write and a read of the shape params, and each one resolves to an outline.
  - [US2, SC-007] Nails inside the outline, in `core/tests/shape/test_nailing_area_nails_inside_outline.cpp` (new): for each of the eleven shapes, every nail of a run lies inside the outline.
  - [SC-007 performance] Benchmark, in `core/tests/bench_nails_preview.cpp` (new), with the target `loomora_bench_nails_preview` in `core/tests/CMakeLists.txt`. Follow the pattern of `loomora_bench_single_run`: `EXCLUDE_FROM_ALL`, C++11, Release only. It times, on a 4096 by 4096 source, `loomora_image_thumbnail` to 512 pixels, then `loomora_image_adjust` and `loomora_image_crop_rotate` on that copy. It reports the median of 20 runs for each step.
  Use descriptive test names (for example `test_circular_fit_masks_outside_ellipse`). Do not run them and do not build the benchmark.
  Write scope: the files above and `core/tests/CMakeLists.txt`.

- [x] T003 [P] Write the UI test artifacts of the Nails page, in `tests/ui/automation-ids.md`, `tools/gen_ui_scenarios.py` and `tests/ui/scenarios/`:
  - Replace the automation ids of the five-step wizard with the ids of `specs/012-nails-page-interface/contracts/nails-page.md`, section 2 (`nails.tab-*`, `nails.support-combo`, `nails.nailing-area-combo`, `nails.shape-combo`, `nails.image-combo`, `nails.image-x-number`, `nails.rotation-slider`, `nails.size-slider`, `nails.crop-radio`, `nails.centring-combo`, the adjustment sliders and checkboxes, `nails.name-box`, `nails.rename-button`, `nails.delete-button`, and the rest of the table).
  - Update `tools/gen_ui_scenarios.py` so that it generates one scenario per user story: `nails-tabs.json` (US5, with FR-001 Back on Source returns to the list, and FR-002 the stage on every tab), `nails-source-dropdowns.json` (US1, with FR-004 the number of compositions per stored nailing area, and FR-005 a support change resets the nailing area), `nails-nailing-area-shapes.json` (US2), `nails-picture-edits.json` (US3, with FR-011 the rotation and size sliders), `nails-fill-dropdown.json` (US4, with FR-020 the sub-options), `nails-stored-nailing-area.json` (US6), `nails-name-rename-delete.json` (US7, with the message of FR-023 and FR-024).
  - Each scenario lists the expected results of the section of `specs/012-nails-page-interface/quickstart.md` for the same story. Quote these ranges in the expected results: rotation "-180 to 180 degrees", size "10 to 300 percent, default 100", brightness "-100 to 100, default 0", contrast "-100 to 100, default 0", gamma "0.1 to 3, default 1", blur "0 to 100, default 0", threshold "0 to 255, off until its check is on", number of nails "5 to 100,000, default 500".
  - Remove the scenarios of the wizard: `nails-wizard-steps.json`, `nails-nailing-area-geometry.json`, `nails-nailing-area-shared.json`, `nails-fill-availability.json`, `nails-edit-saved.json`, `nails-refusals.json`, `nails-report-missing.json`, `nails-fill-run.json`, `nails-density-recomputed.json`, `nails-compute-path-source.json`, `nails-restart-compute.json`, `nails-no-fill.json`.
  - Update the `nails.*` references in `tests/ui/scenarios/a11y-names.json`, `tests/ui/scenarios/dependents.json`, `tests/ui/scenarios/disabled-features.json` and `tests/ui/matrix-values.json`.
  - Generate the files with the updated generator. Do not run the scenarios.

- [x] T004 [P] Update the docs, in three places:
  - `docs/implementation/specs/011-nails-wizard/contracts/nails-page.md` (docs submodule): add a notice at the top that sections 2, 3 and 6 are superseded by `specs/012-nails-page-interface/contracts/nails-page.md`. Keep the rest as history.
  - `docs/requirements-specification.md` (main repository), section 2.2: replace the wording of the nail screens with the three tabs (Source, Picture, Nailing area), and the dropdowns of the Source and Nailing area tabs. Keep the functional parity rule of section 2.2.1.
  - `docs/requirements-specification.md`, section 2.3: list the other UIs (Legacy, Android, web, Linux, Apple and the other MAUI UIs) as postponed for the Nails page, with the phase set by their own spec, or "not yet planned" when no spec exists.
  Commit the submodule change on a docs branch, then merge that branch and move the submodule pointer, as constitution VI 1.1.0 allows. The main repository change is committed on `feat/nails-page-interface`, and it waits for the owner's validation before any merge.
  Write scope: the two files above, and the docs branch of the submodule.

---

## Iteration 2: Implementation (parallel, disjoint files)

Depends on: iteration 1 (the tests exist, and T001 has recorded the answers). The contract (`contracts/nails-page.md`, sections 2 and 3) is frozen at the end of iteration 1. The tasks of this iteration write source files only. No build and no test run.

- [x] T005 [P] [US3] Implement the circular fit and the nailing area name rule (serves US1 too) in the core, in `core/src/c_api_placement.cpp`, `core/src/placement/raster.hpp`, `core/src/placement/raster.cpp` and `core/include/loomora_placement.h`. Use the entry point that `research-checks.md` (T001, check 1) names:
  - The placement input accepts the optional key `fit` with the values `circular` or `rectangular`. An absent key means `rectangular`. Any other value is refused with the field `fit`.
  - With `circular`, the pixels outside the ellipse inscribed in the crop count as no picture. Set them to no picture before the density, edge and contour computations read the raster.
  - At the duplicate-name check of `c_api_placement.cpp` (line 176 today), drop the frame condition, so that the computed name is unique in the project (FR-028). Keep the refusal code `computed_name`.
  - Document the new key in `core/include/loomora_placement.h`. The change is additive: the C API version stays the same. C++11 only.
  - Make the tests of T002 for these cases pass when they are run.

- [x] T006 [P] [US7] Implement the composition name rule in the check of `loomora_jobs_validate`, in `core/src/jobs/jobs.cpp` and `core/src/c_api_jobs.cpp` (the location that `research-checks.md`, T001 check 5, names). Document the refusal in `core/include/loomora_project.h`, next to the declaration of `loomora_jobs_validate`:
  - An empty name is refused with the field `name`. The name is "required before Generate" and has "at most 256 characters" (data-model.md, quoted verbatim). The length counts Unicode characters (code points), as `maxLength` in `compute.schema.json`, not bytes.
  - A name that another composition of the project already uses is refused with the code `composition.duplicate_name`, the field `name`, and the reason "a composition of the project already has this name". The refusal follows the other refusals of `loomora_jobs_validate`: LOOMORA_ERR_INVALID_ITEM, with the issue in the report.
  - The check reads only the compute.json of the editor it is given. A name in another project file is accepted.
  - No new C function is added. The refusal code is additive. C++11 only.
  - Make the tests of T002 for this rule pass when they are run.

- [x] T007 [P] Implement the Nails page of the WinUI 3 UI (User Stories 1 to 7), with its session, in these files: `ui/modern/windows-winui3/Session/NailsSession.cs`, `ui/modern/windows-winui3/Session/PlacementRun.cs`, `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml`, `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml.cs`, `ui/modern/windows-winui3/Prototype/Pages/NailsPage.Fills.cs` (existing, reused), `ui/modern/windows-winui3/Prototype/Pages/NailsPage.Stage.cs` (existing), and the new `ui/modern/windows-winui3/Prototype/Pages/NailsPage.Source.cs`, `ui/modern/windows-winui3/Prototype/Pages/NailsPage.NailingArea.cs` and `ui/modern/windows-winui3/Prototype/Pages/NailsPage.Picture.cs`. Requirements of this task:
  - The three tabs are a `SelectorBar` with three `SelectorBarItem`. A tab is disabled until it is reached (FR-001). A saved composition opens on Source with every tab enabled. When the first spool of the project is validated, the page opens on its list of compositions and nailing areas, with no composition started. Back on Source returns to the list. The stage is visible on every tab, with the support, the nailing area outline on every tab, the nails from the Picture tab on, and the picture as edited (FR-002). The support outline follows the one global definition of requirements §12.1.
  - Source: the Support `ComboBox` lists the supports of the project, with the number of stored nailing areas as sub line. The Image `ComboBox` lists No picture first, then the imported pictures with thumbnail, name and type (FR-003, FR-006). The Name box (`nails.name-box`) holds the composition name (FR-022). Choosing a support sets the nailing area to New nailing area (FR-005).
  - Nailing area tab: the nailing area `ComboBox` lists New nailing area first, then the stored nailing areas of the chosen support, with a shape thumbnail and the number of compositions that use each nailing area (FR-004). The tab reads, from the top: the nailing area `ComboBox` with its note, the sizes and the offset, the Fill `ComboBox` with its sub-options, the Options section, the storage note, the Generate button, the report and, for a saved composition, Rename and Delete.
  - Nailing area: the Shape `ComboBox` shows the eleven shapes in the order `Circle, Ellipse, Rectangle, Square, Regular polygon, Heart, Drop, Star, Clover, Crescent moon, CSV coordinates`, as thumbnails only, each with an accessible name. CSV coordinates is disabled, with the reason "reading a CSV file is not available in this version". The size fields follow the shape: Circle takes a diameter, Square a side, the other shapes a width and a height, and CSV coordinates no size field (FR-007, FR-008).
  - A stored nailing area is read only on the Nailing area tab, with the note that names the nailing area and the compositions that use it (FR-010).
  - Picture: two `Expander` groups, collapsed by default (FR-011). Position and size (`nails.picture-position-section`) holds Image x and Image y in millimetres from the centre of the crop frame, and the Size slider from 10 to 300 percent, default 100 (`nails.size-slider`). Orientation and adjustments (`nails.picture-adjustments-section`) holds Rotate left and rotate right, which turn by 90 degrees, the mirror horizontal and mirror vertical toggles (FR-012), the Rotation slider from -180 to 180 degrees (`nails.rotation-slider`), the Adjustments and Reset all edits. The picture controls are disabled while No picture is chosen, and each shows its reason as help text: "No picture is chosen." (FR-017, SC-004).
  - Adjustments: brightness "-100 to 100, default 0", contrast "-100 to 100, default 0", gamma "0.1 to 3, default 1", blur "0 to 100, default 0", threshold "0 to 255, off until its check is on", grayscale and invert checkboxes (FR-015). Each slider redraws the stage while it is dragged (clarification 4). The preview copy is made by `loomora_image_thumbnail` with a max side of 512, and the adjustments and the crop-rotate run on that copy (contract §3.4). The full-size picture is used by Generate.
  - Reset all edits restores Image x, Image y, orientation, rotation, size and the adjustments (FR-016).
  - Fill: on the Nailing area tab, below the nailing area, a `ComboBox` with the six fills and their thumbnails. A fill the picture does not allow is disabled with its reason "Needs solid shapes" or "Needs a picture". When the picture change makes the chosen fill unavailable, the fill becomes Outline and the notice reads "Fill set to Outline. [fill name] [reason]." (FR-018, FR-019). The sub-options of the chosen fill appear under the Fill `ComboBox` (FR-020): the density method (`nails.density-radio`: blue noise, Voronoi halftoning, Poisson disk sampling), the motif pattern (`nails.motif-radio`: hatching, triangulation) and its step (`nails.motif-step-number`), and the grid spacing (`nails.grid-spacing-number`) for Grid and Grid following the contours.
  - Options section of the Nailing area tab: number of nails "5 to 100,000, default 500", nail diameter, minimum distance (FR-021). The ranges come from the core check.
  - Generate: the Name box is "required before Generate. At most 256 characters. Unique in the project." (FR-022). The storage note, the Generate button (`nails.generate-button`, label Generate) and the report sit on the Nailing area tab. Generate first saves the composition with `loomora_jobs_validate` and then `loomora_editor_set_compute`, then runs the fill (FR-023). There is no Save button. When the core returns `composition.duplicate_name`, the page shows "The name is already used in the project." When the name is empty, Generate stops and the page shows "The name is missing." Any change after Generate clears the report.
  - Nailing area tab, for a saved composition: Rename and Delete buttons (FR-024). Rename calls `loomora_jobs_validate` on the changed compute.json, then `loomora_editor_set_compute`, and changes the name in the list. Delete removes the composition from compute.json, stores it with `loomora_editor_set_compute`, and removes it from the list.
  - Long names of supports, nailing areas and pictures are shortened on screen, and the full name stays in the accessible name. Below 960 px wide, the stage and the panel stack.
  - Thumbnails: a shape thumbnail is a `Path` built from the polyline of `loomora_shape_resolve`. A picture thumbnail is `loomora_image_thumbnail` with a maximum side of 64 pixels, cached per image. The New nailing area thumbnail is a dashed frame with a plus sign.
  - Every control has the automation id of `specs/012-nails-page-interface/contracts/nails-page.md`, section 2, and an accessible name (FR-026).
  - Check `ui/modern/windows-winui3/Prototype/Navigation.cs` and `ui/modern/windows-winui3/Prototype/ShellWindow.xaml`. The Nails entry exists already. Change them only if the entry is missing.
  - Do not build or run the UI in this iteration.

---

## Iteration 3: Validation (parallel)

Depends on: iteration 2 (the implementation exists). The three tasks write disjoint files, and none waits for another. Running the tests and the benchmark is ordered by the owner in this iteration.

- [x] T008 [P] [US3] Run the preview benchmark and record the result. Build `loomora_bench_nails_preview` in Release, in its own build directory, separate from the one that T009 uses. Run it. Compare the median of each step with the goal of 100 ms per slider step on a 512 pixel preview (research R5). Write `specs/012-nails-page-interface/benchmark-results.md` with the numbers, the machine and the build type. If the goal is missed, report it. Do not change the goal and do not optimise in this task.
  Write scope: `specs/012-nails-page-interface/benchmark-results.md` and the benchmark build directory.

- [x] T009 Prove that every feature is tested, close the gaps, then run the whole application test suite exhaustively and fix the failures until it is green. It is one task on purpose: the gap tests must be in the suite that the final run covers, so the steps run in sequence inside the task. Steps:
  1. Coverage: write `specs/012-nails-page-interface/test-coverage.md` with one row per FR-001 to FR-028, each acceptance scenario of User Stories 1 to 7, and SC-001 to SC-008. Each row names the test that proves it (a core test file, a UI scenario, or a matrix line).
  2. Gaps: for each row without a test, add the missing test. Core tests go in `core/tests/`, registered in `core/tests/CMakeLists.txt`. UI scenarios go in `tests/ui/scenarios/`. Do not edit a production source file in this step.
  3. Run: `python tools/verify.py --help` lists the check names, then `python tools/verify.py all` runs the complete battery. It covers the core suite (ctest, Catch2), the Python tests of `tools/` (`tools/test_*.py`), `run_vectors.py`, the selftests, the field matrix and the UI scenarios. The tests of T002, T003 and step 2 are part of it.
  4. Fix: for each failure, find the cause and fix it in the feature code: `core/src/c_api_placement.cpp`, `core/src/placement/`, `core/src/jobs/`, `core/src/c_api_jobs.cpp`, `ui/modern/windows-winui3/Session/`, `ui/modern/windows-winui3/Prototype/Pages/NailsPage*`, `tools/gen_ui_scenarios.py`. A field matrix line that no longer matches the rules of T005 and T006 is fixed by regenerating `core/tests/format/field_matrix.json` with `tools/gen_field_matrix.py`. Never weaken, skip or delete a test to make it pass. A test that must change is reported with its reason.
  5. Repeat step 3 after the last fix, until the complete battery is green. Report the outcome of each check, and any failure that remains.
  Added after iteration 2 (decided in `question.md`, Q5, Q6, Q7, Q10, Q11, Q13, Q14, Q15 and the T007 notes). Each item is a fix of step 4, reported with its reason:
  (a) a no-picture plane in `Raster`, read by the density, edge and singular code, so that the circular fit masks the nails outside the ellipse (Q10, `test_circular_fit_masks_outside_ellipse`);
  (b) the motif path reads the `fit` key through the same parser (Q11);
  (c) `test_composition_name_is_free_after_delete_is_stored` and the header of its file follow the candidate-only rule (Q13);
  (d) the four scenarios of Q7 use the ids of the contract;
  (e) `tools/gen_field_matrix.py` declares the composition name in characters, then `field_matrix.json` is regenerated (Q5);
  (f) `tests/ui/automation-ids.md` lists the ids that T007 wrote, and drops the removed wizard ids; this file is in the scope of this step;
  (g) the core reads the `shape` member of the placement parameters for a nailing area; if it does not, `core/src/placement/params.cpp` is fixed;
  (h) the notice "Fill set to Outline" uses the native fill-check reason, which reads "needs solid shapes";
  (i) the stage shows the disc for the circular fit, through `JobStage.xaml.cs` (Q14), and the Nails page uses a 512 px preview copy (Q15).
  Write scope: `specs/012-nails-page-interface/test-coverage.md`, `core/tests/` (new files and `core/tests/CMakeLists.txt`), `tests/ui/scenarios/` (new files), `core/tests/format/field_matrix.json`, and the feature files of step 4. Do not add an image to the repository.

- [x] T010 [P] Check the `.loomora` format rules of the feature (User Stories 2 and 7), read-only. Steps:
  1. Validate `tests/ui/fixtures/composition/heart.loomora` and `tests/placement/composition/heart.loomora` with `tools/check_loomora.py`, against the schemas as they are. Report each rule that fails.
  2. Confirm that no schema file changed. Confirm that the nailing area shape token in the params is one of the eleven tokens of data-model.md, and that `tools/check_loomora.py` accepts it.
  3. Compare the expected lines of `core/tests/format/field_matrix.json` (for example `jobs.compute_nails.computed_name`) with the nailing area name rule of T005 and the composition name rule of T006. Report any mismatch. Do not edit the file: T009 owns it.
  Write scope: none. Report the findings in the final report. T010 may read `field_matrix.json` while T009 changes it, so its report states the state of the file at the time of the read.

- [x] T011 [P] Update the placement contract of spec 005 in the docs submodule (`docs/implementation`, constitution VIII). Find the file with a glob under `docs/implementation/specs/005-*/contracts/`. In its Check and Run name rules, state the project scope of a computed name (FR-028, a computed name is unique in the project). Add the optional `fit` key of the parameters JSON (`circular` or `rectangular`, absent means `rectangular`, any other value refused with the field `fit`). Commit on the docs branch `docs/spec-012-placement-contract` of the worktree's docs clone, with the title `docs: update placement contract for spec 012`. Write scope: the docs submodule only. The orchestrator merges the docs branch and moves the pointer, as constitution VI and CLAUDE.md allow (see question.md, Q12).

---

## Dependencies & Execution Order

- **Iteration 0** (T000): no dependency. It creates the worktree that every later task uses.
- **Iteration 1** (T001, T002, T003, T004): depends on iteration 0. The four tasks write disjoint files.
- **Iteration 2** (T005, T006, T007): depends on iteration 1, because the tests exist and T001 has recorded the answers. The three tasks write disjoint files, so they run in parallel.
- **Iteration 3** (T008, T009, T010): depends on iteration 2. T008 writes its own result file and uses its own build directory. T009 owns the suite and the test registration. T010 writes nothing. No write set overlaps.
- No task waits for a test run to finish, and no run is a gate for an implementation task.

## Parallel examples

```text
Iteration 0:
  T000 worktree and submodules

Iteration 1 (in parallel):
  T001 research checks (research-checks.md)
  T002 core tests and core/tests/CMakeLists.txt
  T003 UI scenarios, automation ids, tools/gen_ui_scenarios.py
  T004 docs superseded notice, requirements §2.2 and §2.3

Iteration 2 (in parallel):
  T005 core placement: fit key and nailing area name rule
  T006 core jobs: composition name rule
  T007 WinUI Nails page and session

Iteration 3 (in parallel):
  T008 preview benchmark run
  T009 coverage, gap tests, whole suite, fix until green
  T010 .loomora format and field matrix checks (read-only)
```

## Implementation Strategy

- **Iteration 0** creates the worktree.
- **Iteration 1** writes every test before any code (constitution IV).
- **Iteration 2** writes the code that the tests describe.
- **Iteration 3** runs everything. T009 must end green.
- The MVP is the end of iteration 2 with the Source, Picture and Nailing area tabs, but the delivery gate is the end of iteration 3.

## Notes

- Each user story has an independent test in `spec.md` and in `quickstart.md`. T009 maps each acceptance scenario to a test in `test-coverage.md`.
- The composition name rule lives in the check of `loomora_jobs_validate`, which the UI calls before it stores compute.json. Rename and Delete use the same pair of calls, so no new C function is added.
- The per-frame nailing area name tests are changed in T002, in the same iteration as the other tests (constitution IV), and the change is reported.
- Owner decisions carried into the tasks: circular fit accepted with nails on the disc edge (research R4), nailing area and composition names unique in the project (research R6, FR-028), CSV coordinates disabled in this version (clarification 2), constitution VI 1.1.0 (docs merge under the CLAUDE.md agreement), preview benchmark run in iteration 3 (T008).

---

## Completion summary

- Total tasks: 11 (T000 to T010), in 4 iterations: iteration 0 has 1 task, iteration 1 has 4 tasks, iteration 2 has 3 tasks, iteration 3 has 3 tasks.
- Story coverage:
  - US1 in T001, T002, T003, T005, T007, T009.
  - US2 in T002, T003, T007, T009, T010.
  - US3 in T002, T003, T005, T007, T008, T009.
  - US4 in T003, T007, T009.
  - US5 in T003, T007, T009.
  - US6 in T003, T007, T009.
  - US7 in T002, T003, T006, T007, T009, T010.
- MVP scope: the Source, Picture and Nailing area tabs at the end of iteration 2. The delivery gate is the end of iteration 3.
