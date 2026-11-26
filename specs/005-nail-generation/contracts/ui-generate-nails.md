# Contract: Compute nails page, Generate nails

**Scope**: the WinUI 3 prototype page `ui/modern/windows-winui3/Prototype/Pages/ComputeNailsPage.xaml` and its code-behind, as bound by spec 004 (`ProjectSession`). The UI holds no rule (principle II): it reads the controls, calls the backend (`contracts/c-api-placement.md`), shows the messages and the result, and writes the parameters and the layout through the editor.

## Controls and their rules

| Control (automation name) | Enabled when | On change |
|---|---|---|
| Support | always | the layout list is filtered to the frame |
| Nail layout | always | the min distance and the diameter shown are the layout's |
| Placement (4 radio buttons) | always | shows the panel of the placement; enables Image for edge, density, mesh |
| Image | edge, density, mesh | the picture used; disabled text "Pick a picture" when none; not required for outline |
| Edge detector, Low threshold, High threshold | edge | Canny: both thresholds enabled; Sobel: thresholds disabled, with the reason, their values kept and valid (high not below low, either detector) |
| Density method, Density (%) | density | |
| Mesh, Grid spacing (mm) | mesh | |
| Outer edge | outline, edge, density | disabled for mesh, with the reason |
| Inner edges (exclusion zones) | outline, edge, density | disabled for mesh, with the reason; enabled only when the support has an exclusion zone |
| Interior | density, mesh | checked and enabled for mesh (required); off for the others |
| Number of nails (slider and value) | always | 5 to 100000, logarithmic slider |
| Computed nails | always | the new layout's name |
| Generate nails | `loomora_placement_validate` returns 0 | starts the computation |

## Checks: all in the backend

The page holds no rule. `loomora_placement_check` (contracts/c-api-placement.md, section Check) covers the count, the thresholds, the density, the spacing, the minimum distance, the target zones, the picture of image-based placements and the name (empty or used in the frame). `loomora_placement_run` repeats them before computing.

The page only:

- calls `loomora_placement_validate` when the page opens and on each change of a control;
- enables Generate nails on 0, and otherwise shows the `message` of the backend beside the button, with the reason, and marks the control named by `field`;
- keeps the NumberBox limits as display aids (they keep typed values in the displayed range); the backend decides.

A refusal shows the message and changes nothing.

## Running

1. The page builds `loomora_placement_input` from the controls, the resolved outline and exclusions (spec 004 shape module), and the adjusted picture as luminance (spec 004 image module). It writes the seed into `compute.json` once (R12; plan open point 5).
2. The call (`loomora_placement_run`, with the editor for the name rule) runs on a worker thread. The window stays responsive (FR-014, SC-005).
3. While running: a progress bar with "done of requested", the button becomes "Stop". Stop sets a flag read by the progress callback (non-zero return).
4. On `LOOMORA_ERR_CANCELLED`: no layout is written; the page says "Stopped. No nails were created."
5. On success: the nails are read with `loomora_placement_read`, the report with `loomora_placement_report`, and the layout is created with the editor (`loomora_editor_add_layout`, name = `computed_name`, nails = the array, `layouts` entry of `compute.json` copied from the chosen layout). The page then shows the report text (FR-015):

| Report | Text |
|---|---|
| `placed == requested`, `none` | "N nails created in "name"." |
| `placed < requested` | "M of N nails created: <reason text>." |

Reason texts: `no_room` "there is no room left at the minimum distance"; `min_distance` "some nails would have been closer than the minimum distance"; `no_edge` "the picture has no edge in the chosen zones"; `no_detail` "the picture has no detail, the nails are spread evenly"; `no_zone` "the chosen zones are empty".

6. The project becomes dirty; the usual save writes it (spec 002 atomic save).

## Persistence of the parameters

Every change of a control is written to the compute block when the person leaves the page or runs the computation (spec 004 FR-022, FR-034). Reopening the page shows the saved values. The seed never changes after its first write.

## Tests

- `tests/ui/` scenario `nails-outline-200`: select the circle support and a layout, set 200 nails, Generate nails; the new layout appears with 200 nails and the report line "200 nails created". Result line per check, as in spec 004 (`tools/run_ui_tests.py`).
- `tests/ui/` scenario `nails-stop`: start a 100,000-nail run, press Stop; no layout is added, the page shows the stop text.
- `tests/ui/` scenario `nails-disabled-states`: Sobel disables the thresholds; mesh disables Outer and Inner edges; a placement with no picture disables Generate nails, and the reason shown is the message of `loomora_placement_validate`.
- `tests/ui/` scenario `nails-reopen`: the parameters, the seed and the placement are the same after the project is closed and reopened (FR-017).
- `tests/ui/` scenario `nails-report-texts`: one step per reason of the list above, checking the text shown for it.
- `tools/check_ui_logic.py` (spec 004) stays green. It checks the greeting rule only; the absence of rules in the page is checked by reading (quickstart.md, section 5).
