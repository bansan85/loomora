# Tasks: Nailing area nail plan as PDF

**Input**: [plan.md](plan.md), [spec.md](spec.md), [research.md](research.md), [data-model.md](data-model.md), [contracts/nail-template-api.md](contracts/nail-template-api.md), [quickstart.md](quickstart.md)

**Branch**: `feat/zone-nail-plan-pdf`, created from `master` in the current worktree (T001)

**Execution**: the current agent runs every task, in the current worktree. No sub-agent.

## Rules of this file

- The groups run one after the other. The tasks inside a group run in parallel: they write different files, and no task of a group needs the result of another task of the same group.
- Group 1 and group 2 do not build and do not run any test. Constitution IV requires the tests to be written first. Group 3 is the only group that builds and runs tests, and it fixes what fails.
- No task asks the user to validate a document, and no checkpoint blocks another task.
- The owner ordered the full battery, the long Windows UI tier and the cross builds in this file. That order is the reason group 3 runs them.
- The `.loomora` format does not change in this feature. Nail labels already exist in the format (requirements §9, `nails.json`).
- Format: `- [ ] ID [P] [Story] Description`. `[P]` marks a task of a group with other tasks. `[Story]` names the user stories the task serves.

## User stories (from spec.md)

- **US1** (P1): a person exports the nail plan of a nailing area as a PDF at actual size, with numbers, outline, crosshair and tiling. Independent test: generate the nails of a nailing area, export, print at 100 % and measure a known distance (within 0.5 mm).
- **US2** (P2): the export command says why it is disabled (no nails, nails out of date). Independent test: look at the command on a new composition, generate, change a value.
- **US3** (P3): a failed or cancelled export leaves no partial file and changes nothing. Independent test: cancel the save dialog, then save to a read-only folder.
- **US4** (P2): the Positioning template shows the same numbers and crosshair. Independent test: export the template of a result whose nails have labels and nails without labels.

---

## Group 1: Setup and test writing

Writes only. No build, no test run.

- [X] T001 [P] Create the branch `feat/zone-nail-plan-pdf` from `master` with `git switch -c feat/zone-nail-plan-pdf master` in the current worktree. Then run `git -c protocol.file.allow=always submodule update --init docs/implementation`. Do not commit. Then write the shared test helper `core/tests/exports/nail_plan_read.hpp` (new, used by T002, T003, T004 and T011). It declares, in namespace `nail_plan_read`, `std::vector<std::string> sheets(const std::string &pdf_bytes);`, inline in the header. The function inflates the page content streams with the zlib that `loomora_tests` links (`loomora_zlib`) and returns, for each sheet in page order, its content as text, so that the tests read operators, numbers and colours. It throws `std::runtime_error` on a malformed PDF. The header contains no test.

- [X] T002 [P] [US1] [US3] Write the new Catch2 file `core/tests/exports/test_nail_template.cpp`, with the tag `[exports]` and test names `exports.nail_template_*`. The tests call `loomora_export_nail_template` through the C API of `core/include/loomora_export.h`, and read the sheets with `nail_plan_read::sheets` (declared by T001). Cases:
  (a) a label is printed instead of the identifier, and the identifier is printed when the label entry is NULL.
  (b) a label of 64 bytes is accepted, a label of 65 bytes gives `LOOMORA_ERR_INVALID_ITEM`, and a label that is not UTF-8 gives `LOOMORA_ERR_INVALID_ITEM` (rule of the data model: "UTF-8, at most 64 bytes (format rule)").
  (c) with `shape_json` set, the sheets follow the outline box, centred on the bounding box of the outline, and `width_mm` and `height_mm` are not read.
  (d) with `shape_json` set and `scale_percent` other than 100, the call gives `LOOMORA_ERR_INVALID`.
  (e) the outline is drawn as one closed path.
  (f) the crosshair is drawn on each sheet whose printable area contains the origin. The same check for `loomora_export_pdf_template` is in T003 (a).
  (g) a non-NULL `nailing_area_name` is the first caption line, and a character outside printable ASCII prints as "?".
  (h) refusals: NULL options, input or sink, `nail_count` above 0 with NULL `nails`, and more than 10,000 sheets give `LOOMORA_ERR_INVALID`. A non-finite position or a negative diameter gives `LOOMORA_ERR_INVALID_ITEM`. A shape refused by `loomora_shape_resolve` keeps the resolver code. An option out of range (unknown page, margin above 50 mm, negative overlap) gives `LOOMORA_ERR_INVALID`.
  (i) cancellation by the sink and by the progress callback gives `LOOMORA_ERR_CANCELLED`.
  (j) a nail in an overlap band is drawn on both sheets with the same number.
  (k) two runs with the same input give identical bytes.
  (l) 100,000 nails are written without error.
  (m) scale: the outline of a 200 mm by 150 mm nailing area, drawn at 100 %, spans 200 mm by 150 mm on the sheet, within 0.01 mm (1 point = 25.4 / 72 mm). Covers FR-005 and SC-002.
  (n) the eleven shapes (`circle`, `ellipse`, `rectangle`, `square`, `regular_polygon`, `heart`, `drop`, `star`, `clover`, `crescent`, `free`): for each shape with its `width_mm` and `height_mm`, the outline box is centred on its bounding box, and the extent of the outline equals the given size within 0.5 mm. For `free`, the outline is the `polyline` member (at least 3 points, in mm), and its extent equals the extent of its points within 0.5 mm. Every nail placed inside the outline lies inside it (point in polygon). Covers SC-002 and the nail check of plan.md, risk 4.
  (o) zero nails with a shape: the outline and the crosshair are drawn, and no number is written.
  (p) two nails with the same number: both are drawn with that number, and the call does not refuse the plan.
  (q) upright numbers (FR-008): the text operators of a number carry no rotation, on a portrait sheet.
  (r) margin and overlap (FR-010): with a 5 mm margin and a 10 mm overlap, the printable width is the page width less 10 mm, and the next tile starts at the printable width less 10 mm.
  (s) black on white (FR-014): the content stream sets no colour other than black (`0 g` or `0 G`).
  (t) each nail is one circle path (four curve operators) at its position and diameter (FR-006), and each sheet has four registration marks at the corners of its printable area (FR-011).
  Do not add a CMake entry: `core/tests/CMakeLists.txt` picks up `exports/test_*.cpp` by glob. Do not run the tests.

- [X] T003 [P] [US1] [US4] Update `core/tests/exports/test_pdf_writer.cpp`, reading the sheets with `nail_plan_read::sheets` (T001):
  (a) the output of `loomora_export_pdf_template` now has one number per nail (its identifier) and the crosshair at the origin on the sheets that hold it.
  (b) a new test checks that `Content::polygon` writes one closed path with the `m`, `l`, `h` and `S` operators.
  (c) each existing byte expectation that the new drawing changes is updated, and the task report lists each one. Do not run the tests.

- [X] T004 [P] [US1] [US4] Update `core/tests/exports/test_exports.cpp`:
  (a) the PDF check of the test case `exports.pdf_template_passes_pdf_check` (line 560, which runs `tools/pdf_check.py`) must pass on the output of `loomora_export_pdf_template`.
  (b) the same PDF check must pass on the output of `loomora_export_nail_template` for a nailing area outline with 500 nails, labels on half of them and a nailing area name.
  (c) for a stored layout with labelled nails, the number printed for each nail equals the `label` column of the CSV list of `loomora_export_instructions` for the same nail (SC-003). The number comes from `loomora_export_nail_template`, called with the labels read by `loomora_layout_nail_label` for the same layout. It does not come from `loomora_export_pdf_template`, which takes no labels. The test creates the stored layout and sets its labels with `loomora_editor_layout_set_label` before the export. The helper `stored_label` of this file reads the label, and `nail_plan_read::sheets` reads the sheet.
  Do not run the tests.

- [X] T005 [P] [US1] [US2] [US3] In `tools/gen_ui_scenarios.py`, add the scenario `nails-nailing-area-plan-pdf` to `NAILS_SCENARIOS`. Copy the structure of the `nails-*` entries (same fixture `nails/nails-project.loomora`) and the file-save step of `tests/ui/scenarios/exports-content.json`. Steps, with the ids of T006:
  (a) a new composition with no name typed: `nails.export-plan-button` is disabled, and `nails.export-plan-reason-text` reads "Generate the nails first.".
  (b) after Generate nails, the name box still empty: `nails.export-plan-button` is enabled (US2, acceptance 3).
  (c) without touching `nails.plan-paper-combo`, it reads A4 (FR-004 default). Export and save to the path of the scenario: the file exists and is a PDF.
  (d) change a value: `nails.export-plan-button` is disabled, and `nails.export-plan-reason-text` reads "The nails are out of date. Generate them again.".
  (e) cancel the save dialog: no file is written, and the project keeps its bytes.
  (f) save to the read-only folder that the fixtures of the generator create (a new folder under `errors/`, added to `--fixtures`): the export fails, `nails.export-plan-status-text` gives the reason, the statement that nothing changed and the next step, and the project keeps its bytes (FR-018, US3).
  (g) the chosen path is the locked copy of `errors/` (a file the export cannot replace), so the export fails, and that file keeps its bytes (FR-017).
  (h) after a successful export, the project keeps its bytes (FR-016).
  (i) `nails.export-plan-status-text` is a live region, Polite for progress and success and Assertive for a refusal or a failure (FR-018). The check reads the accessible live setting. If the runner cannot read it, (i) is marked as not automated in T011.
  Then run `python tools/gen_ui_scenarios.py` to write `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`. Keep in the diff only the generator change and the new scenario file, and revert any other generated file that the command rewrote without a change. Do not run the scenario.

- [X] T006 [P] [US2] Define four automation ids in the Nails section of `tests/ui/automation-ids.md`, in the table format of that file, and in section 2 of `specs/013-nailing-area-nail-plan-pdf/contracts/nail-template-api.md`:
  `nails.export-plan-button` (Button, text "Export nail plan (PDF)", enabled when the nails of the current values are generated).
  `nails.export-plan-reason-text` (TextBlock, empty when the command is enabled, else one of the two reason texts of FR-003).
  `nails.plan-paper-combo` (ComboBox, items "A4" and "A3", A4 selected).
  `nails.export-plan-status-text` (TextBlock, live region, the outcome of the last export: progress, success, refusal or failure with its reason, what stayed unchanged and the next step).
  Do not run anything.

---

## Group 2: Implementation and documentation

Each task writes its own files. No build, no test run. The signatures are fixed by the contract and by the texts below, so the tasks do not wait for each other.

- [X] T007 [P] [US1] [US2] [US3] [US4] Implement the nail template and the nail plan in the core. Files: `core/include/loomora_export.h`, `core/src/exports/pdf_writer.hpp`, `core/src/exports/pdf_writer.cpp`, `core/src/exports/pdf_template.hpp`, `core/src/exports/pdf_template.cpp`, `core/src/c_api_export.cpp`.
  Contract, section 1 of `contracts/nail-template-api.md`: struct `loomora_nail_template_input` with the fields, in this order, `const loomora_nail *nails`, `const char *const *labels`, `size_t nail_count`, `const char *shape_json`, `const char *nailing_area_name`. Function `loomora_export_nail_template(const loomora_pdf_template_options *options, const loomora_nail_template_input *input, loomora_sink_fn sink, void *user, loomora_progress_fn cb)`.
  Behaviour: each nail is a circle of its diameter at its position. Its number is its label when the label entry is not NULL, else its identifier in decimal. The number is Helvetica 6 pt, starts 0.5 mm to the right of the circle, and is vertically centred on it. The crosshair is drawn at the origin of the box on every sheet that holds it.
  With `shape_json`: resolve the outline with `loomora_shape_resolve`, convert it to the placement frame with the same conversion as `core/src/placement/params.cpp`, take the bounding box of the outline, put the origin at its centre, and draw the outline as one closed path (`Content::polygon`, new in `pdf_writer`). The nailing area name, when set, is the first caption line.
  Without `shape_json`: the box is `width_mm` by `height_mm`, centred on the origin.
  Errors: the table of section 1 of the contract. `loomora_export_pdf_template` keeps its signature and calls the new code with no labels and no shape.
  Constraints: C++11 (constitution I), no C++ type and no exception in the header (constitution II), no new dependency, and the exception handling of `c_api_export.cpp` as it is today. Do not compile and do not run tests.

- [X] T008 [P] [US1] [US2] [US3] [US4] Bind and call the nail template from WinUI 3. Files: `ui/modern/windows-winui3/Native.cs`, `ui/modern/windows-winui3/Session/PrintExport.cs` and `ui/modern/windows-winui3/Session/BlockSource.cs`.
  In `Native.cs`: mirror `loomora_nail_template_input` and add the `LibraryImport` of `loomora_export_nail_template`, next to the binding of `loomora_export_pdf_template`.
  In `Session/BlockSource.cs`: make the private helper `ReadLabel` internal, unchanged otherwise. In `PrintExport.cs`, add the `ProjectSession` member `IReadOnlyList<string?> StoredNailLabels(uint layout, IReadOnlyList<uint> nailIds)`. It reads each label through `ReadLabel` under the reader lock, as the other reads of the session do, and returns null for a nail without a label. T009 calls it.
  In `PrintExport.cs`: add `ProjectSession.ExportNailingAreaPlanAsync(string path, IReadOnlyList<LayoutNailMm> nails, IReadOnlyList<string?> labels, NailingAreaDraft nailingArea, TemplateSettings settings, CancellationToken token)`, returning `SessionResult`. It builds the shape JSON from `nailingArea` with `Prototype.SupportStore.ShapeJson(spec, null)`, where `spec = ShapeOf(nailingArea)`, as the placement request does (`Session/NailsSession.cs`, lines 212 to 228). If `ShapeOf` returns null, it returns a refusal with the message "This nailing area shape is not available in this version.", as Save does (`NailsSession.cs`, line 214). The nailing area name is `nailingArea.Name`. `labels` has one entry per nail, in the same order, and a null entry for a nail with no label. The method calls a new `NailBackend.WriteNailingAreaPlan`, which builds the nail array from `nails` (`LayoutNailMm` of `Prototype/LayoutShapes.cs`) and an array of label pointers from `labels` (UTF-8, freed as `FreeLabels` frees them), passes the shape JSON and the nailing area name, and uses scale 100 and the margin and overlap of `settings`. It writes to a partial file and publishes it only on success, reusing `PartialPath`, `Publish` and the cancel handling of `ExportTemplateAsync`.
  Also switch `NailBackend.WriteTemplate` (Positioning template) to `loomora_export_nail_template`, with the labels that `ReadLabels` already reads and `shape_json` NULL.
  Do not build.

- [X] T009 [P] [US1] [US2] [US3] Add the export command to the Nails page. Files: `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml`, `ui/modern/windows-winui3/Prototype/Pages/NailsPage.xaml.cs`, and the new `ui/modern/windows-winui3/Prototype/Pages/NailsPage.Plan.cs` (partial class `NailsPage`, same style as `NailsPage.Fills.cs`).
  Controls, with the ids of T006: the button `nails.export-plan-button` ("Export nail plan (PDF)"), the TextBlock `nails.export-plan-reason-text`, the ComboBox `nails.plan-paper-combo` (A4 by default, A3), and the live TextBlock `nails.export-plan-status-text`.
  Enable rule (FR-002): enabled when `_generated` is true and `_runNails` is not null. No composition name and no save are needed. This rule mirrors the Save button of the same page, which uses the same `_generated` state (`NailsPage.Fills.cs`). The page holds UI state only, no domain rule (constitution II).
  Reasons (FR-003): when `_runNails` is null, "Generate the nails first.". When `_runNails` is not null and `_generated` is false, "The nails are out of date. Generate them again.".
  Nailing area: the page builds the `NailingAreaDraft` as Save does, and passes it to `ExportNailingAreaPlanAsync` (T008). The page builds no shape: the session does, and it refuses a null shape.
  Labels: a nail of a stored nailing area (nailing-area-only fill) takes its label from the stored nailing area layout `_nailingAreaId` (set at `NailsPage.Fills.cs`, line 459). Read them with `Session.StoredNailLabels((uint)_nailingAreaId, ids)` (T008), where `ids` are the identifiers of `_runNails` as `uint`, only when `_nailingAreaId` is not null. Otherwise the labels are null. A nail of a picture-dependent fill is not stored, so its label entry is null.
  Click: pick the file with `Pickers.PickSaveFileAsync(Handle(), suggestedName, "PDF document", ".pdf")`, as `PositioningPage.ExportTemplateAsync` does. Then call `Session.ExportNailingAreaPlanAsync(path, _runNails, labels, nailingArea, settings, token)`, where `nailingArea` is the `NailingAreaDraft` and `settings` has the chosen paper, margin 5 mm and overlap 10 mm.
  Show the outcome in `nails.export-plan-status-text`: success, or cancelled ("no file is written, the project is unchanged"), or failure with its reason, what stayed unchanged and the next step (spec 004, FR-037). Refusals and failures are Assertive, progress and success are Polite.
  Do not build.

- [X] T010 [P] [US1] [US4] Update `docs/requirements-specification.md`: section 8.1 (the nail plan: actual size, numbers, outline, crosshair, tiling. The Positioning template gets the same numbers and crosshair. A number is the label of the nail when it has one, else its identifier) and section 12 (the export command of the Nails page, its two reasons and its status text). Change only these sections. Do not build.

---

## Group 3: Validation (last group)

One task, because its steps write the same files: the coverage report, the documents and the fixes. The steps run in the order written.

- [ ] T011 [US1] [US2] [US3] [US4] Validation, coverage and documents. Steps:
  1. Traceability. Write `specs/013-nailing-area-nail-plan-pdf/test-coverage.md` with one row for each of FR-001 to FR-020, SC-001 to SC-008 and US1 to US4. Each row names the test case or the scenario step that proves it (file and name). Mark as "not automated" what needs a person or an external tool: FR-013 and SC-004 (PDF readers on three operating systems), SC-001 (three actions), FR-015 (the save dialog opens before any file is written, checked by code review), the existing-file prompt of the save dialog (edge case), US4 acceptance 3 (no option to turn the marks off, checked by code review), and `LOOMORA_ERR_NO_MEMORY` (memory is not exhausted in a test). If a requirement still has no test, add the missing test in a new file only (`core/tests/exports/test_nail_plan_coverage.cpp`, or a new scenario under `tests/ui/scenarios/`). In that file, add a test that runs `loomora_placement_run` with the shape of a nailing area, and asserts that every placed nail lies inside the outline that the plan writes (plan.md, risk 4). For US4, acceptance 1 on the Positioning page: if `tests/ui/scenarios/export-profiles.json` or `exports-content.json` drives the Positioning template, add the label check there. Otherwise mark it as not automated. Check whether the Legacy UIs call `loomora_export_pdf_template` (search their sources). If they do, add their tests of that export to step 2. Do not edit files written by group 2 or by T002 to T005 here, except to fix a failure in step 2.
  2. Full run. Run in this order: `python tools/verify.py all` (the complete battery: build, ctest, vectors, format, format-files, field-matrix, ui-logic and the other checks of the battery). Then `python tools/gen_ui_scenarios.py --check`. Then `python tools/verify.py ui-test` (the Windows UI scenarios, including `ui-test-nails-nailing-area-plan-pdf` and the other `nails-*` scenarios). `python tools/verify.py ui-full` (the long Windows UI scenarios, ordered by the owner). For each failure: read the output, fix the cause in the code, or in the test when the test encodes a wrong behaviour, and rerun the failed check. Never weaken, skip or delete a test to make it pass. Repeat until every check passes, and fix the build warnings of the new code. A failure that already exists on `master` is fixed too, and listed apart in the report.
  3. Cross builds. Build the Legacy Windows target (MinGW-w64) and the Linux Legacy and Modern targets from WSL, in a folder under `$HOME` (for example `~/loomora-build/<target>`), as constitution IX and CLAUDE.md require. Fix the errors and warnings they show, then rerun the checks that the fix touches. If WSL is not available, report it with the reason, without blocking the other steps.
  4. Timing (SC-005). Measure once, outside the test suite, the time of a 500-nail plan on the Windows test machine, and write the result in `test-coverage.md`. The suite has no timing assertion, because a wall-clock test is not deterministic.
  5. Documents. Compare `contracts/nail-template-api.md`, `quickstart.md`, `tests/ui/automation-ids.md` and `docs/requirements-specification.md` (sections 8.1 and 12) with the final code: names of the functions, struct and fields, error codes, automation ids, reason texts, paper, margin and overlap defaults. Fix the documents where they disagree with the code. Do not edit code in this step: list each code mismatch in the report.
  6. Finalise `test-coverage.md` with the final test names, and write the report: what passed, what was fixed and where, what could not run on this machine and why, and the list of the failures already present on `master`.

---

## Dependencies and execution order

| Group | Tasks | Runs | Depends on |
|-------|-------|------|------------|
| 1 | T001 to T006 | write tests, ids, scenario generator | nothing |
| 2 | T007 to T010 | implement core, UI, docs | group 1 (tests exist first) |
| 3 | T011 | coverage, full run and fixes, cross builds, documents | group 2 |

## Parallel examples

- Group 1: T002 writes `test_nail_template.cpp`, T003 writes `test_pdf_writer.cpp`, T004 writes `test_exports.cpp`, T005 writes the generator and the scenario, T006 writes the ids. No shared file.
- Group 2: T007 writes the core, T008 writes the binding and the service, T009 writes the page, T010 writes the requirements. No shared file. T008 and T009 share the signature of `ExportNailingAreaPlanAsync`, fixed in their texts.
- Group 3: one task, T011. Its steps are sequential by design, so no two tasks write the same file.

## Implementation strategy

- The order is fixed by constitution IV (tests first) and by the group rule: three groups.
- MVP: US1 is the first increment. Groups 1 to 3 still run in full, because the groups are the unit of execution.
- No commit is a task. The commit is an owner step after group 3, on the branch `feat/zone-nail-plan-pdf`. Acknowledged, no fourth group.

## Notes

- Constitution IV: tests run only in group 3.
- Every requirement of spec 013 has at least one task, and T011 step 1 checks the tests that prove it.
- The C API stays additive: `LOOMORA_ABI_VERSION` stays 1.

## Phase 1: Convergence

- [X] T012 Fix the app crash (COMException 0x80004005 in FrameworkElement.MeasureOverride) so that usual-project-timing, a11y-names, roundtrip-matrix and images-edit pass. It predates spec 013 and reproduces at 1d8cd155. Bisect the Images page and the shell by element, per question Q12 of question.md, per T011 step 2 (partial)
- [X] T013 Keep the Windows Legacy MinGW x86 import check passing: record the 15 imports of kernel32 and msvcrt in tools/win2000_imports.json with their reason, or remove the calls, then rebuild Windows Legacy and the x64 record, per T011 step 3 and constitution IX (missing)
- [X] T014 Run python tools/verify.py ui-full and record the results of ui-test-large-project and ui-test-lossy-double in test-coverage.md, per T011 step 2 (missing)
- [X] T015 Add a UI check that the Positioning template prints the labels of the instructions, so that SC-008 is proved by a scenario and not only by core tests, per US4 acceptance 1 and SC-008 (partial)
- [X] T016 Draw the registration marks at the four corners of the printable area for margins from 0 to 3 mm (mark_inset in core/src/exports/pdf_template.cpp), with a test in core/tests/exports/test_nail_template.cpp, per FR-011 (partial)
- [X] T017 Prove FR-015 with an automated check that no file is written before the save dialog returns a location, or record it as an owner check in test-coverage.md, per FR-015 (partial)
- [X] T018 Add the spec 013 entry to Annex B (revision history) of docs/requirements-specification.md, per the documentation rule of CLAUDE.md (partial)
- [X] T019 Justify, in the code or the docs, the two changes made outside spec 013 (the deny_write_folders field of the UI runner in UiTestFiles.cs, and the clover sampling in core/src/shape/shape.cpp), or remove them, per the scope of spec 013 (unrequested)
- [X] T020 Correct the FR-001 note of nails-tabs in tools/gen_ui_scenarios.py, which still says Back on Source returns to the list, to name the arrow nails.back-to-the-nails-button, then regenerate, per FR-001 (partial)
