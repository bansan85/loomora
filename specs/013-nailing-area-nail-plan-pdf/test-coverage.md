Traceability of the requirements, success criteria and user stories of spec 013 to the tests and scenario steps that prove them.

| ID | Requirement | Proof (test case or scenario step) | Status | Reason |
|---|---|---|---|---|
| FR-001 | Export command on the Nails page | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`, steps `expect_disabled` and `invoke` on `nails.export-plan-button` | automated | - |
| FR-002 | Enabled after Generate nails, no name needed | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`, step `expect_enabled` on `positioning.export-plan-button` after `invoke positioning.nail-plan-button` with `Layout typical` (a layout with stored nails) | automated | Partial: the scenario does not run Generate nails or set a name. |
| FR-003 | Reason shown when disabled | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`, steps `expect` on `nails.export-plan-reason-text` with "Generate the nails first." and with "The nails are out of date. Generate them again." | automated | - |
| FR-004 | Paper size A4 or A3, A4 by default | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`, step `expect` on `nails.plan-paper-combo` with "A4". A3 sheets: `core/tests/exports/test_nail_plan_coverage.cpp`: `exports.nail_plan_a3_sheet_size` | automated | - |
| FR-005 | Actual size (1:1) | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_outline_is_actual_size`, `exports.nail_template_eleven_shapes_match_outline` | automated | - |
| FR-006 | Nail drawn as a circle at its diameter | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_circles_and_registration_marks`, `exports.nail_template_eleven_shapes_match_outline` | automated | - |
| FR-007 | Number is the label, or the identifier | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_prints_label_or_identifier`, `exports.nail_template_duplicate_numbers_both_drawn`. `core/tests/exports/test_exports.cpp`: `exports.nail_template_numbers_match_csv_labels` | automated | - |
| FR-008 | Upright numbers | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_upright_numbers` | automated | - |
| FR-009 | Nailing area outline and centring crosshair | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_outline_is_one_closed_path`, `exports.nail_template_outline_box_ignores_frame_size`, `exports.nail_template_crosshair_on_sheets_holding_origin`, `exports.nail_template_zero_nails_draws_outline_only`. `core/tests/exports/test_pdf_writer.cpp`: `exports.pdf_polygon_is_one_closed_path`. The nails that `loomora_placement_run` places lie inside the outline of the plan: `core/tests/exports/test_nail_plan_coverage.cpp`: `exports.nail_plan_nails_inside_outline.regular_shape`, `exports.nail_plan_nails_inside_outline.free_shape` | automated | - |
| FR-010 | Tiling with 10 mm overlap and 5 mm margin | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_margin_and_overlap_tiling`. `core/tests/exports/test_pdf_writer.cpp`: `exports.pdf_margin_5mm_page_count_and_marks` | automated | - |
| FR-011 | Registration marks and caption on each sheet | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_circles_and_registration_marks` (marks), `exports.nail_template_marks_at_printable_corners` (mark position), `exports.nail_template_nailing_area_name_is_first_caption_line`, `exports.nail_template_long_nailing_area_name_stays_on_page` (nailing area name). `core/tests/exports/test_pdf_writer.cpp`: `exports.pdf_corner_mark_is_one_cross_line` (each mark is one path), `exports.pdf_caption_clear_of_bands_and_marks` (caption position). Tile, column and row text: `core/tests/exports/test_nail_plan_coverage.cpp`: `exports.nail_plan_caption_names_tile_row_and_column` | automated | - |
| FR-012 | Nail in an overlap band on both sheets, same number | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_overlap_nail_on_both_sheets` | automated | - |
| FR-013 | Opens in PDF readers, prints at 100 % | `core/tests/exports/test_exports.cpp`: `exports.nail_template_passes_pdf_check` (file structure only) | not automated | Needs PDF readers and a print dialog set to 100 %, checked by a person. |
| FR-014 | Black on white | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_black_on_white` | automated | - |
| FR-015 | Save dialog chosen before any write | `ui/modern/windows-winui3/Prototype/Pages/NailsPage.Plan.cs`, line 58: the save dialog (`Pickers.PickSaveFileAsync`) opens before `Session.ExportNailingAreaPlanAsync` (line 70). `ui/modern/windows-winui3/Session/PrintExport.cs`, line 362: the partial file is created by `PartialPath` in `WriteSheets`, after `ExportNailingAreaPlanAsync` (line 234) | not automated | Owner check: the UI runner cannot watch the order of a system dialog. The code locations show the order. The overwrite prompt of the system save dialog (edge case) is not automated either. |
| FR-016 | Export does not change the project | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`, last step `expect_file` on `nails/nails-project.loomora` with `same-bytes` | automated | - |
| FR-017 | No partial file and no replaced file after a failure or a cancel | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`: `expect_no_file` after the cancel (`*.pdf`, `*.tmp-*`) and after the read-only folder, `expect_file` on `errors/locked.loomora` with `same-bytes`. `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_cancel_by_sink_and_progress` | not automated | LOOMORA_ERR_NO_MEMORY: memory is not exhausted in a test. The cancel, read-only and locked cases are automated. |
| FR-018 | Every error shown with reason, unchanged state and next step, and announced | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`: `expect_live` on `nails.export-plan-status-text` (assertive after a failure, polite after a success) and `expect` with "unchanged". `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_refuses_bad_input` (error codes). The wording of the reason and of the next step is an owner check | automated | - |
| FR-019 | Same plan, identical files | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_identical_bytes_on_two_runs` | automated | - |
| FR-020 | Positioning template shows the numbers and the crosshair, no option to turn them off | `core/tests/exports/test_pdf_writer.cpp`: `exports.pdf_template_numbers_and_crosshair`, `exports.pdf_template_crosshair_on_sheets_holding_origin`. `core/tests/exports/test_exports.cpp`: `exports.nail_template_numbers_match_csv_labels` (labels). Page wiring: `tests/ui/scenarios/positioning-template-labels.json`, step `expect_pdf_text` with `N1` (the label on the Positioning page) | automated | - |
| SC-001 | Three actions to export | None | not automated | Needs a person to count the actions on the Nails page. |
| SC-002 | Nailing area size printed at 100 % within 0.5 mm, for the eleven shapes | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_outline_is_actual_size`, `exports.nail_template_eleven_shapes_match_outline` | automated | - |
| SC-003 | Printed number matches the instructions | `core/tests/exports/test_exports.cpp`: `exports.nail_template_numbers_match_csv_labels` | automated | - |
| SC-004 | Opens in three PDF readers on three operating systems | None | not automated | Needs three PDF readers on three operating systems, checked by a person. |
| SC-005 | 500 nails written in under 5 s | None | not automated | The suite has no wall-clock test. The time is measured by hand, outside the suite (see Timing). |
| SC-006 | Cancelled or failed export changes nothing | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`: `expect_no_file` steps after the cancel and the read-only folder, `expect_file` steps with `same-bytes` on the project and the locked copy | automated | - |
| SC-007 | Two exports give identical files | `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_identical_bytes_on_two_runs` | automated | - |
| SC-008 | Positioning template numbers and crosshair | `core/tests/exports/test_pdf_writer.cpp`: `exports.pdf_template_numbers_and_crosshair`, `exports.pdf_template_crosshair_on_sheets_holding_origin`. `core/tests/exports/test_exports.cpp`: `exports.nail_template_numbers_match_csv_labels`. Page wiring: `tests/ui/scenarios/positioning-template-labels.json`, step `expect_pdf_text` with `N1` | automated | - |
| US1 | Export the numbered plan at actual size | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`: `invoke` on `nails.export-plan-button` and `expect_file` on `plan.pdf` (existence only). `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_circles_and_registration_marks`, `exports.nail_template_margin_and_overlap_tiling`, `exports.nail_template_outline_is_actual_size`, `exports.nail_template_identical_bytes_on_two_runs` | automated | - |
| US2 | The command says why a plan cannot be made | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`: steps `expect_disabled` and `expect` on the reason text, `expect_enabled` after Generate nails, and `expect_disabled` after the change of `nails.count-number` | automated | - |
| US3 | A failed or cancelled export changes nothing | `tests/ui/scenarios/nails-nailing-area-plan-pdf.json`: the cancel (`pick` null), the read-only folder and the locked copy steps, as in FR-017 and SC-006 | automated | - |
| US4 | Positioning template shows the same numbers and crosshair | Acceptance 1: `tests/ui/scenarios/positioning-template-labels.json`, step `expect_pdf_text` with `N1` (label of nail 1 on the Positioning page), and `core/tests/exports/test_nail_template.cpp`: `exports.nail_template_prints_label_or_identifier` (identifier when there is no label). Acceptance 2: `core/tests/exports/test_pdf_writer.cpp`, `exports.pdf_template_crosshair_on_sheets_holding_origin` | automated for acceptances 1 and 2 | Acceptance 1 does not check the identifier on the Positioning page (`expect_pdf_text` has no negative form). Acceptance 3 (no option to turn the marks off): not automated, checked by code review. |

## Timing (SC-005)

A 500-nail plan (200 mm by 150 mm, A4, margin 5 mm, overlap 10 mm, no labels, no shape) took a median of 0.0083 s over three calls, against a limit of 5 s. The measurement is a one-off with a Python ctypes script of the host build, not a test. The SC-005 row above stays "not automated".

## Status of the run

- std (strict C++11 backend, in WSL with g++ 13): passed.
- Linux Legacy build (x86_64, Xlib): built, 0 warnings.
- Linux Modern build (gtkmm 3.0): built, 0 warnings.
- Windows modern build: passes.
- Core test run (ctest, 4 of 4): passes.
- Field matrix tests (251 test cases): pass.
- Vectors: Win32 legacy 15 of 15 and WinUI 15 of 15: pass.
- cli validate, corpus validator, format files, readonly, ui double, records and diff verdicts: pass.
- UI scenarios of the nail plan and of the Nails page pass: `nails-nailing-area-plan-pdf` (50 of 50), `nails-tabs` (42 of 42), `nails-saved-and-names` (27 of 27), `nails-build-new-nailing-area`, `nails-fill-dropdown`, `nails-name-rename-delete`, `nails-picture-edits`, `nails-source-dropdowns` and `nails-stored-nailing-area`.
- Open, pre-existing: the scenarios `usual-project-timing`, `a11y-names`, `roundtrip-matrix` and `images-edit` fail on the app crash "unhandled exception: System.Runtime.InteropServices.COMException (0x80004005)". The same crash happens on the UI of the commit before spec 013 (`1d8cd155`). The captured stack has only WinRT and Microsoft.UI.Xaml frames. The cause is not found.
- The UI scenario `ui-full` (large-project, lossy-double) was not run in this session.

## Known deviations

- The Positioning page has no scale control, although requirements section 8.1 lists one.
- The manual instructions print the nail id and the label side by side (`core/src/exports/instructions.cpp`). The plan prints one number per nail, the label or the identifier when the nail has no label (`core/src/c_api_export.cpp`, `template_nails`).
- The FR-001 note of `tests/ui/scenarios/nails-tabs.json` says "Back on Source returns to the list". The behaviour is now the arrow.

## Changes outside the scope of spec 013

These two changes are not requirements of spec 013. Each one was needed by a test.

- Read-only folder in the UI runner. The `deny_write_folders` field (`ui/modern/windows-winui3/UiTest/UiTestFiles.cs`, `ui/modern/windows-winui3/UiTest/ScenarioRunner.cs`, `tools/gen_ui_scenarios.py`) denies file creation in a folder for one scenario. The read-only steps (f and g) of `nails-nailing-area-plan-pdf` need it. Commit `26c42b75` (test: deny writes to a folder in UI scenarios).
- Clover sample count. `kCloverSamplesPerPetal` in `core/src/shape/shape.cpp` changes from 40 to 100. On master, the clover area of the shape tests was 1 percent short, so the sample count was raised. Commit `e64bfe92` (fix(shape): sample clover petals more densely).
