# Test coverage: spec 012 Nails page interface

Maps each requirement, acceptance scenario and success criterion of `spec.md` to the test that proves it (task T009, step 1).
A row says **owner** when the only proof is an owner check in `quickstart.md`, and **gap** when no automated test proves
the row. The runner column names the scenario file in `tests/ui/scenarios/`. The UI scenarios run on an interactive
Windows desktop, through `python tools/verify.py ui-test-<name>`. The `all` battery runs only three of them
(`ui-test-usual-project-timing`, `ui-test-a11y-names`, `ui-test-roundtrip-matrix`).

## Functional requirements

| Row | Requirement | Proof |
|---|---|---|
| FR-001 | Six tabs in order, Next and Back, saved composition opens on Source | UI: `nails-tabs`, `nails-saved-and-names` (new), `a11y-names` (tab order) |
| FR-002 | Stage visible on every tab | UI: `nails-tabs` (stage zoom text on each tab). The stage content is an **owner** check (quickstart) |
| FR-003 | Support dropdown with the zone count of each support | UI: `nails-source-dropdowns` |
| FR-004 | Zone dropdown on the Zone tab: New zone first, stored zones with shape and use count, separator, shapes | UI: `nails-source-dropdowns`, `nails-stored-zone`. Thumbnail drawing is an **owner** check |
| FR-005 | Support change resets the zone to New zone | UI: `nails-source-dropdowns`, `nails-build-new-zone` (new) |
| FR-006 | Image dropdown: No picture first, name and type | UI: `nails-source-dropdowns` |
| FR-007 | Eleven shapes in the order of the picker, CSV disabled | UI: `nails-zone-shapes`. Core: `core/tests/shape/test_zone_shape_tokens.cpp` |
| FR-008 | Size fields follow the shape | UI: `nails-zone-shapes` |
| FR-009 | Core accepts a zone of each shape, nails inside the outline | Core: `core/tests/shape/test_zone_nails_inside_outline.cpp`, `core/tests/shape/test_zone_shape_tokens.cpp` |
| FR-010 | Stored zone read only, name and use count | UI: `nails-stored-zone` |
| FR-011 | Picture controls in the order given | UI: `nails-picture-edits` (presence). The order is an **owner** check |
| FR-012 | Rotate left and right by 90 degrees, mirror toggles | UI: `nails-picture-edits` |
| FR-013 | Crop Circular or Rectangular, default Rectangular | UI: `nails-picture-edits`. Core: `core/tests/placement/test_circular_fit.cpp` (5 tests), `core/tests/placement/test_circular_fit_methods.cpp` (3 tests), `core/tests/placement/test_motif_fit.cpp` (3 tests), `core/tests/placement/test_raster_mask.cpp` (the mask plane) |
| FR-014 | Centring: three values, default subject | UI: `nails-picture-edits` |
| FR-015 | Adjustments, and each slider redraws the stage while dragged | UI: `nails-picture-edits` (sliders). The continuous redraw is an **owner** check, and its timing is the benchmark of T008 (not run in this task). **gap** for the drag itself |
| FR-016 | Reset all edits keeps crop and centring | UI: `nails-picture-edits` |
| FR-017 | Picture controls disabled while No picture is chosen | UI: `nails-picture-edits` |
| FR-018 | Fill dropdown of six fills, disabled fills show the reason | UI: `nails-fill-dropdown`. Core: `core/tests/placement/test_fill_rules.cpp`, `core/tests/placement/test_c_api_fill.cpp` (reason "needs solid shapes"). Thumbnails are letter tiles (deviation Q16, recorded in the report) |
| FR-019 | Fill falls back to Outline with the notice | UI: `nails-fill-dropdown` (notice "Fill set to Outline. Motif needs solid shapes."). Core: `core/tests/placement/test_fill_rules.cpp` |
| FR-020 | Sub-options of the chosen fill on the Fill tab | UI: `nails-fill-dropdown` |
| FR-021 | Options: count 5 to 100,000 default 500, diameter, minimum distance | UI: `nails-tabs` (default 500). The range is the rule of spec 005 (unchanged), tested by the spec 005 tests of `core/tests/placement/` |
| FR-022 | Generate tab: Name field, storage note, Generate nails, report | UI: `nails-name-rename-delete` (name missing), `nails-build-new-zone` (generate, name). Core: `core/tests/format/test_composition_name.cpp` (empty name). The storage note is an **owner** check |
| FR-023 | No Save button: Generate nails saves first, a missing or duplicate name stops the run, change clears the report | UI: `nails-name-rename-delete`. Core: `core/tests/format/test_composition_name.cpp` (6 tests), `core/tests/jobs/test_jobs.cpp` (code `composition.duplicate_name`) |
| FR-024 | Rename and Delete in the editor | UI: `nails-name-rename-delete`. Core: `test_composition_rename_to_stored_name_is_refused` in `core/tests/format/test_composition_name.cpp` |
| FR-025 | WinUI 3 only, controls match the approved design | **owner** check. The design is outside the repository |
| FR-026 | Automation id and accessible name of each control, listed in `tests/ui/automation-ids.md` | UI: `a11y-names` (part 1 on the tabs it reaches), `nails-saved-and-names` (new, `expect_named` on each tab). The removal of the wizard ids is checked by grep only: **gap** (see gaps) |
| FR-027 | Scenarios cover each tab, each dropdown, name, rename and delete | UI: the nine `nails-*.json` scenarios and the four Q7 scenarios (`compute-path-unsaved`, `large-project`, `support-layouts-workshop-colour`, `workshop-unsaved`) |
| FR-028 | Zone name unique in the project | Core: `core/tests/placement/test_zone_name_project.cpp` (2 tests) |

## Acceptance scenarios

| Row | Scenario | Proof |
|---|---|---|
| US1-1 | Zone dropdown lists New zone, then the stored zones with thumbnail and count | UI: `nails-source-dropdowns` |
| US1-2 | Support B with no stored zone shows New zone and the shapes, no stored zone | UI: `nails-build-new-zone` (new, expects New zone on Circle 200) |
| US1-3 | Image dropdown lists No picture, then the pictures with thumbnail, name and type | UI: `nails-source-dropdowns` |
| US2-1 | Zone dropdown lists the eleven shapes after the separator, in order, with accessible names | UI: `nails-zone-shapes`. Core: `core/tests/shape/test_zone_shape_tokens.cpp` |
| US2-2 | Circle takes only the diameter | UI: `nails-zone-shapes` |
| US2-3 | CSV coordinates shown disabled with its reason | UI: `nails-zone-shapes` (entry present and disabled) |
| US3-1 | No picture disables every picture control | UI: `nails-picture-edits` |
| US3-2 | Rotate left turns the picture 90 degrees and reads -90 | UI: `nails-picture-edits` (value). The turn on the stage is an **owner** check |
| US3-3 | Brightness 50 makes the picture on the stage brighter | UI: `nails-picture-edits` (value). The stage is an **owner** check |
| US3-4 | Reset all edits restores the defaults and keeps crop and centring | UI: `nails-picture-edits` |
| US4-1 | Photograph: Motif and Grid following the contours disabled, reason "Needs solid shapes" | UI: `nails-fill-dropdown`. Core: `core/tests/placement/test_fill_rules.cpp` |
| US4-2 | Motif with solid shapes, then a photograph: fill becomes Outline and the notice reads "Motif needs solid shapes." | UI: `nails-fill-dropdown`. Core: `core/tests/placement/test_fill_rules.cpp` |
| US5-1 | Picture is the next reachable tab, the later tabs are disabled | UI: `nails-tabs` |
| US5-2 | Back on Fill opens Zone | UI: `nails-tabs` |
| US5-3 | A change after Generate nails clears the report | UI: `nails-name-rename-delete` (count change keeps Generate nails enabled) |
| US6-1 | Stored zone read only, note names Zone 1 and its two compositions | UI: `nails-stored-zone` |
| US7-1 | Empty name: Generate nails runs nothing, the page says the name is missing | UI: `nails-name-rename-delete`. Core: `test_composition_name_empty_is_refused` |
| US7-2 | Renamed composition shows its new name in the list | UI: `nails-name-rename-delete` |
| US7-3 | Delete removes the composition from the list | UI: `nails-name-rename-delete` |

## Success criteria

| Row | Criterion | Proof |
|---|---|---|
| SC-001 | A composition with a new zone, picture, fill and generated nails, one tab after the other | UI: `nails-build-new-zone` (new) |
| SC-002 | Zone shape list equals the support picker list | UI: `nails-zone-shapes`. Core: `core/tests/shape/test_zone_shape_tokens.cpp` |
| SC-003 | Each picture control changes the picture on the stage | UI: `nails-picture-edits` (values). The stage is an **owner** check |
| SC-004 | Each disabled fill and picture control shows its reason | UI: `nails-fill-dropdown` (fill reasons). Picture reasons: partial, `nails-picture-edits` |
| SC-005 | Each dropdown entry, radio button and tab has an accessible name | UI: `a11y-names` and `nails-saved-and-names` (the runner checks the controls shown on each tab it reaches). Dropdown entries are checked through the ids of `automation-ids.md` only |
| SC-006 | A change after Generate nails clears the report | UI: `nails-name-rename-delete` |
| SC-007 | Nails of each of the eleven shapes lie inside the outline | Core: `core/tests/shape/test_zone_nails_inside_outline.cpp` |
| SC-008 | Empty or duplicate name refused, renamed name shown | Core: `core/tests/format/test_composition_name.cpp`. UI: `nails-name-rename-delete` |

## Tests of this task

Core tests added in `core/tests/placement/` (registered by glob, no edit of `core/tests/CMakeLists.txt`):
`test_raster_mask.cpp` (10 tests, the no-picture plane of Q10), `test_circular_fit_methods.cpp` (3 tests, density, edge and solid shape points under the circular fit), `test_motif_fit.cpp` (3 tests, the motif request reads `fit`, Q11).

UI scenarios added through `tools/gen_ui_scenarios.py` (`NAILS_SCENARIOS`): `nails-build-new-zone` (SC-001) and `nails-saved-and-names` (FR-001, SC-005).

The four Q7 scenarios were rewritten by hand to the ids of the contract (`contracts/nails-page.md`, section 2). They use the full dropdown texts (zone entries carry the use count, picture entries carry the type).

## Owner checks (quickstart)

Stage content and its redraw during a drag (FR-002, FR-011 order, FR-015, SC-003), the disc of the circular crop on the stage (Q14), the storage note (FR-022), the design (FR-025), the thumbnails of the fill dropdown (Q16, deviation accepted), the long names shortened on screen, and the window narrower than 960 px.

## Gaps

- FR-026: no automated check that the wizard ids are gone from the code, the scenarios and the list. A Python test for it was drafted for `tools/test_nails_ids.py`, but creating that file was refused by the permission check (outside the write scope of this task), so it is not in the change.
- `python tools/verify.py all` does not run the Python tests of `tools/` (`tools/test_*.py`) nor the Nails UI scenarios (only three UI scenarios). They were run by name in this task (see the report).
- The drag redraw of FR-015 is not measured here. The benchmark of T008 covers it.
- Known gap, pre-existing (ordered in the coordinator decision on field matrix step (e)): the `jobs.compute_nails` block of `core/tests/format/field_matrix.json` predates the schema commits of 2026-12-11. The matrix has no `compositions` block, and the block was not rewritten.
- Known gap, not fixed in this spec: `compute.schema.json` and `tools/check_loomora.py` do not constrain `layouts.<id>.shape.shape` to the eleven tokens. The core and the UI enforce them. No schema change in this spec.
- Known gap: the field matrix describes the name limit as characters (Q5), but the description text of the `text-longest` case at `tools/gen_field_matrix.py` line 1627 still says "256 bytes". The matrix values are ASCII, so the generated file is unchanged.
- Known gap: the refusal of a motif request on a photograph still reads "the picture is not solid shapes" (`core/src/c_api_placement.cpp`), because it belongs to the motif run and not to the fill check (Q8, Q14 wording is only for the fill notice).
