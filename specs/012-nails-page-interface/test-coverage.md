# Test coverage: spec 012 Nails page interface

Maps each requirement, acceptance scenario and success criterion of `spec.md` to the test that proves it (task T009, step 1).
A row says **owner** when the only proof is an owner check in `quickstart.md`, and **gap** when no automated test proves
the row. The runner column names the scenario file in `tests/ui/scenarios/`. The UI scenarios run on an interactive
Windows desktop, through `python tools/verify.py ui-test-<name>`. The `all` battery runs only three of them
(`ui-test-usual-project-timing`, `ui-test-a11y-names`, `ui-test-roundtrip-matrix`).

## Functional requirements

| Row | Requirement | Proof |
|---|---|---|
| FR-001 | Three tabs in order, Next and Back, saved composition opens on Source. First spool validated opens the page on its list, with no composition started | UI: `nails-tabs`, `nails-saved-and-names` (new), `a11y-names` (tab order). The first-spool opening has no scenario: **gap** |
| FR-002 | Stage visible on every tab, nailing area outline on every tab | UI: `nails-tabs` (stage zoom text on each tab). The stage content and the outline are an **owner** check (quickstart) |
| FR-003 | Support dropdown with the thumbnail and the name of each support, no count of nailing areas. A new composition selects the only support or the only image | UI: `nails-source-dropdowns` (no count, two supports and two images: nothing selected), `nails-source-single-choice` (one support and one image selected). The thumbnails are an **owner** check |
| FR-004 | Nailing area dropdown on the Nailing area tab: New nailing area first, stored nailing areas with shape and use count, separator, shapes | UI: `nails-source-dropdowns`, `nails-stored-nailing-area`. Thumbnail drawing is an **owner** check |
| FR-005 | Support change resets the nailing area to New nailing area | UI: `nails-source-dropdowns`, `nails-build-new-nailing-area` (new) |
| FR-006 | Image dropdown: No image first, name and type | UI: `nails-source-dropdowns` |
| FR-007 | Eleven shapes in the order of the picker, CSV disabled | UI: `nails-nailing-area-shapes`. Core: `core/tests/shape/test_nailing_area_shape_tokens.cpp` |
| FR-008 | Size fields follow the shape | UI: `nails-nailing-area-shapes` |
| FR-008a | Details of the shape (petals, exponent, points, crescent, corner), kept for a new nailing area | UI: `nails-nailing-area-parameters`; core: `shape.nailing_area_reads_the_details_of_its_shape` |
| FR-009 | Core accepts a nailing area of each shape, nails inside the outline | Core: `core/tests/shape/test_nailing_area_nails_inside_outline.cpp`, `core/tests/shape/test_nailing_area_shape_tokens.cpp` |
| FR-010 | Stored nailing area read only, name and use count | UI: `nails-stored-nailing-area` |
| FR-011 | Image tab: the groups Position and size, Orientation, Tone and Filters, collapsed by default, with their controls. Reset all edits outside them | UI: `nails-image-edits` (presence). The collapsed state of the groups is an **owner** check |
| FR-012 | Rotate left and right by 90 degrees, mirror toggles | UI: `nails-image-edits` |
| FR-013, FR-014 | Not used: no crop to the support, no centring | none |
| FR-015 | Adjustments, and each slider redraws the stage while dragged | UI: `nails-image-edits` (sliders). The continuous redraw is an **owner** check, and its timing is the benchmark of T008 (not run in this task). **gap** for the drag itself |
| FR-016 | Reset all edits restores the defaults | UI: `nails-image-edits` |
| FR-017 | Image controls disabled while No image is chosen | UI: `nails-image-edits` |
| FR-018 | Fill dropdown of six fills, disabled fills show the reason | UI: `nails-fill-dropdown`. Core: `core/tests/placement/test_fill_rules.cpp`, `core/tests/placement/test_c_api_fill.cpp` (reason "needs solid shapes"). Thumbnails are letter tiles (deviation Q16, recorded in the report) |
| FR-019 | Fill falls back to Outline with the notice | UI: `nails-fill-dropdown` (notice "Fill set to Outline. Motif needs solid shapes."). Core: `core/tests/placement/test_fill_rules.cpp` |
| FR-020 | Sub-options of the chosen fill under the Fill dropdown, on the Nailing area tab | UI: `nails-fill-dropdown` |
| FR-021 | Options section of the Nailing area tab: count 5 to 100,000 default 500, diameter, minimum distance | UI: `nails-tabs` (default 500). The range is the rule of spec 005 (unchanged), tested by the spec 005 tests of `core/tests/placement/` |
| FR-022 | Name field on Source. Nailing area tab: storage note, Generate, report | UI: `nails-name-rename-delete` (name missing), `nails-build-new-nailing-area` (generate, name). Core: `core/tests/format/test_composition_name.cpp` (empty name). The storage note is an **owner** check |
| FR-023 | No Save button: Generate saves first, a missing or duplicate name stops the run, change clears the report | UI: `nails-name-rename-delete`. Core: `core/tests/format/test_composition_name.cpp` (6 tests), `core/tests/jobs/test_jobs.cpp` (code `composition.duplicate_name`) |
| FR-024 | Rename and Delete on the Nailing area tab | UI: `nails-name-rename-delete`. Core: `test_composition_rename_to_stored_name_is_refused` in `core/tests/format/test_composition_name.cpp` |
| FR-025 | WinUI 3 only, controls match the approved design | **owner** check. The design is outside the repository |
| FR-026 | Automation id and accessible name of each control, listed in `tests/ui/automation-ids.md` | UI: `a11y-names` (part 1 on the tabs it reaches), `nails-saved-and-names` (new, `expect_named` on each tab). The removal of the wizard ids is checked by grep only: **gap** (see gaps) |
| FR-027 | Scenarios cover each tab, each dropdown, name, rename and delete | UI: the ten `nails-*.json` scenarios and the four Q7 scenarios (`compute-path-unsaved`, `large-project`, `support-layouts-workshop-colour`, `workshop-unsaved`) |
| FR-028 | Nailing area name unique in the project | Core: `core/tests/placement/test_nailing_area_name_project.cpp` (2 tests) |

## Acceptance scenarios

| Row | Scenario | Proof |
|---|---|---|
| US1-1 | Nailing area dropdown lists New nailing area, then the stored nailing areas with thumbnail and count | UI: `nails-source-dropdowns` |
| US1-2 | Support B with no stored nailing area shows New nailing area and the shapes, no stored nailing area | UI: `nails-build-new-nailing-area` (new, expects New nailing area on Circle 200) |
| US1-3 | Image dropdown lists No image, then the images with thumbnail, name and type | UI: `nails-source-dropdowns` |
| US2-1 | Nailing area dropdown lists the eleven shapes after the separator, in order, with accessible names | UI: `nails-nailing-area-shapes`. Core: `core/tests/shape/test_nailing_area_shape_tokens.cpp` |
| US2-2 | Circle takes only the diameter | UI: `nails-nailing-area-shapes` |
| US2-3 | CSV coordinates shown disabled with its reason | UI: `nails-nailing-area-shapes` (entry present and disabled) |
| US3-1 | No image disables every image control | UI: `nails-image-edits` |
| US3-2 | Rotate left turns the image 90 degrees and reads -90 | UI: `nails-image-edits` (value). The turn on the stage is an **owner** check |
| US3-3 | Brightness 50 makes the image on the stage brighter | UI: `nails-image-edits` (value). The stage is an **owner** check |
| US3-4 | Reset all edits restores the defaults | UI: `nails-image-edits` |
| US4-1 | Photograph: Motif and Grid following the contours disabled, reason "Needs solid shapes" | UI: `nails-fill-dropdown`. Core: `core/tests/placement/test_fill_rules.cpp` |
| US4-2 | Motif with solid shapes, then a photograph: fill becomes Outline and the notice reads "Motif needs solid shapes." | UI: `nails-fill-dropdown`. Core: `core/tests/placement/test_fill_rules.cpp` |
| US5-1 | Image is the next reachable tab, the later tabs are disabled | UI: `nails-tabs` |
| US5-2 | Back on Nailing area opens Image | UI: `nails-tabs` |
| US5-3 | A change after Generate clears the report | UI: `nails-name-rename-delete` (count change keeps Generate enabled) |
| US6-1 | Stored nailing area read only, note names Nailing area 1 and its two compositions | UI: `nails-stored-nailing-area` |
| US7-1 | Empty name: Generate runs nothing, the page says the name is missing | UI: `nails-name-rename-delete`. Core: `test_composition_name_empty_is_refused` |
| US7-2 | Renamed composition shows its new name in the list | UI: `nails-name-rename-delete` |
| US7-3 | Delete removes the composition from the list | UI: `nails-name-rename-delete` |

## Success criteria

| Row | Criterion | Proof |
|---|---|---|
| SC-001 | A composition with a new nailing area, image, fill and generated nails, one tab after the other | UI: `nails-build-new-nailing-area` (new) |
| SC-002 | Nailing area shape list equals the support picker list | UI: `nails-nailing-area-shapes`. Core: `core/tests/shape/test_nailing_area_shape_tokens.cpp` |
| SC-003 | Each image control changes the image on the stage | UI: `nails-image-edits` (values). The stage is an **owner** check |
| SC-004 | Each disabled fill and image control shows its reason | UI: `nails-fill-dropdown` (fill reasons). Image reasons: partial, `nails-image-edits` |
| SC-005 | Each dropdown entry, radio button and tab has an accessible name | UI: `a11y-names` and `nails-saved-and-names` (the runner checks the controls shown on each tab it reaches). Dropdown entries are checked through the ids of `automation-ids.md` only |
| SC-006 | A change after Generate clears the report | UI: `nails-name-rename-delete` |
| SC-007 | Nails of each of the eleven shapes lie inside the outline | Core: `core/tests/shape/test_nailing_area_nails_inside_outline.cpp` |
| SC-008 | Empty or duplicate name refused, renamed name shown | Core: `core/tests/format/test_composition_name.cpp`. UI: `nails-name-rename-delete` |

## Tests of this task

UI scenarios added through `tools/gen_ui_scenarios.py` (`NAILS_SCENARIOS`): `nails-build-new-nailing-area` (SC-001) and `nails-saved-and-names` (FR-001, SC-005).

The four Q7 scenarios were rewritten by hand to the ids of the contract (`contracts/nails-page.md`, section 2). They use the full dropdown texts (nailing area entries carry the use count, image entries carry the type).

## Owner checks (quickstart)

Stage content, the nailing area and support outlines and their redraw during a drag (FR-002, FR-011 groups, FR-015, SC-003), the storage note (FR-022), the design (FR-025), the thumbnails of the fill dropdown (Q16, deviation accepted), the long names shortened on screen, and the window narrower than 960 px.

## Gaps

- FR-026: no automated check that the wizard ids are gone from the code, the scenarios and the list. A Python test for it was drafted for `tools/test_nails_ids.py`, but creating that file was refused by the permission check (outside the write scope of this task), so it is not in the change.
- `python tools/verify.py all` does not run the Python tests of `tools/` (`tools/test_*.py`) nor the Nails UI scenarios (only three UI scenarios). They were run by name in this task (see the report).
- The drag redraw of FR-015 is not measured here. The benchmark of T008 covers it.
- Known gap, pre-existing (ordered in the coordinator decision on field matrix step (e)): the `jobs.compute_nails` block of `core/tests/format/field_matrix.json` predates the schema commits of 2026-12-11. The matrix has no `compositions` block, and the block was not rewritten.
- Known gap, not fixed in this spec: `compute.schema.json` and `tools/check_loomora.py` do not constrain `layouts.<id>.shape.shape` to the eleven tokens. The core and the UI enforce them. No schema change in this spec.
- Known gap: the field matrix describes the name limit as characters (Q5), but the description text of the `text-longest` case at `tools/gen_field_matrix.py` line 1627 still says "256 bytes". The matrix values are ASCII, so the generated file is unchanged.
- Known gap: the refusal of a motif request on a photograph still reads "the image is not solid shapes" (`core/src/c_api_placement.cpp`), because it belongs to the motif run and not to the fill check (Q8, Q14 wording is only for the fill notice).
