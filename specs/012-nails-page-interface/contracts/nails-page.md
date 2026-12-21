# Contract: Nails page interface (WinUI 3)

**Scope**: what the Nails page shows, the automation id of each control, and the core call behind it. The page holds no rule of placement, storage or refusal (constitution II). The rules come from the core and from spec 011 (contract `nails-format.md`).

**Replaces**: spec 011 contract `nails-page.md`, sections 2, 3 and 6, and the automation ids of the five-step wizard. The archived file stays as history.

## 1. Tabs

`SelectorBar` with three `SelectorBarItem`, in this order. The id prefix is `nails.`.

| Tab | Automation id | Enabled when |
|---|---|---|
| Source | `nails.tab-source` | Always |
| Image | `nails.tab-image` | Source reached |
| Nailing area | `nails.tab-nailing-area` | Image reached |

A saved composition opens on Source, with every tab enabled (spec FR-001, clarification 3). When the first spool of the project is validated, the page opens on its list of compositions and nailing areas, with no composition started (spec FR-001).

**Stage.** On every tab the stage shows the support and the image as edited, and the nailing area outline. The nails are drawn on the tabs after Source. Every drawing of a support uses the one global outline of requirements §12.1: a solid line, 2 px wide, in the accent blue of the theme where that blue reads on the support colour, otherwise black or white. The Supports list, the Supports editor, the stage, the thumbnails and Compute path use it, so the drawings cannot diverge.

## 2. Controls per tab

| Tab | Control | Automation id | Core call |
|---|---|---|---|
| Source | Support ComboBox | `nails.support-combo` | Supports of the project, each with its thumbnail and its name. With exactly one support, a new composition selects it |
| Source | Image ComboBox (No image first) | `nails.image-combo` | Images of the project. Thumbnail by `loomora_image_thumbnail`, 64 px. With exactly one image, a new composition selects it. |
| Source | Name | `nails.name-box` | name rule of section 3 |
| Image | Groups Position and size, Orientation, Tone and Filters (Expanders, collapsed by default; opening one closes the others). Reset all edits sits outside the groups | `nails.image-position-section`, `nails.image-orientation-section`, `nails.image-tone-section`, `nails.image-filters-section` | none |
| Image, Position and size | Image x, Image y | `nails.image-x-number`, `nails.image-y-number` | none until Generate |
| Image, Position and size | Size slider | `nails.size-slider` | preview by `loomora_image_crop_rotate` on the 512 px copy (§3.3) |
| Image, Orientation | Rotate left, Rotate right | `nails.rotate-left-button`, `nails.rotate-right-button` | none (preview only) |
| Image, Orientation | Mirror horizontal, Mirror vertical | `nails.mirror-horizontal-toggle`, `nails.mirror-vertical-toggle` | none (preview only) |
| Image, Orientation | Rotation slider | `nails.rotation-slider` | preview by `loomora_image_crop_rotate` on the 512 px copy (§3.3) |
| Image, Tone | Brightness, Contrast and Gamma sliders | `nails.brightness-slider`, `nails.contrast-slider`, `nails.gamma-slider` | preview by `loomora_image_adjust`, redrawn during the drag (research R5) |
| Image, Filters | Blur slider, Threshold check and slider | `nails.blur-slider`, `nails.threshold-check`, `nails.threshold-slider` | preview by `loomora_image_adjust`, redrawn during the drag (research R5) |
| Image, Filters | Grayscale, Invert checkboxes | `nails.grayscale-check`, `nails.invert-check` | preview by `loomora_image_adjust` |
| Image, outside the groups | Reset all edits | `nails.reset-edits-button` | none |
| Nailing area | Nailing area ComboBox: New nailing area first, then the stored nailing areas of the support, a separator (disabled, not a choice), then the eleven shapes as thumbnails. Choosing a shape while a stored nailing area is shown starts a new nailing area. Above the note | `nails.nailing-area-combo` | Layouts (nailing areas) of the project. Shapes by `loomora_shape_resolve`. |
| Nailing area | Stored nailing area note (none for a new nailing area). A stored nailing area hides the offset boxes and shows its shape panel disabled | `nails.nailing-area-note-text`, `nails.nailing-area-shape-panel` | none (read only) |
| Nailing area | Shape panel (the shape fields of the Supports page: Diameter, Side, Width, Height, and the details of the shape), Nailing area x, Nailing area y | `nails.nailing-area-shape-panel` (its fields keep the `shape.` ids: `shape.diameter-number`, `shape.side-number`, `shape.width-number`, `shape.height-number`, `shape.sides-number`, `shape.points-number`, `shape.inner-number`, `shape.petals-number`, `shape.petal-width-number`, `shape.crescent-number`, `shape.offset-number`, `shape.corner-number`, `shape.exponent-number`), `nails.nailing-area-offset-x-number`, `nails.nailing-area-offset-y-number` | the ranges of the shape panel (`ShapeFieldRules`) |
| Nailing area | Fill ComboBox, six fills, each with its icon | `nails.fill-combo` | availability and reasons by `loomora_placement_check` |
| Nailing area | Density method, motif pattern, motif step, grid spacing | `nails.density-radio`, `nails.density-blue-noise-radio`, `nails.density-voronoi-radio`, `nails.density-poisson-radio`, `nails.motif-radio`, `nails.motif-hatching-radio`, `nails.motif-triangulation-radio`, `nails.motif-step-number`, `nails.grid-spacing-number` | parameters of the placement |
| Nailing area | Number of nails, nail diameter, minimum distance (Options section) | `nails.count-number`, `nails.diameter-number`, `nails.min-distance-number` | ranges by `loomora_placement_check` |
| Nailing area | Storage note | `nails.storage-text` | none |
| Nailing area | Generate | `nails.generate-button` | Saves a new nailing area, then the composition (`loomora_jobs_validate`, then `loomora_editor_set_compute`). Then `loomora_placement_run` at full size. A refused save stops the run. A successful run that creates the first composition of the project opens the Compute path tab (FirstRunFlow). |
| Nailing area | Report | `nails.report-text` | the run report |
| Nailing area | Rename, Delete (saved composition) | `nails.rename-button`, `nails.delete-button` | `loomora_jobs_validate` on the changed compute.json, then `loomora_editor_set_compute` |

Ids used by the tests that the table above does not list:

- `nails.add-button`: adds a composition (opens the editor on a new one). `nails.composition-list`: the compositions of the list. A `set` on it opens the chosen composition on Source.
- `nails.nailing-area-list`: the nailing areas of the list. `nails.nailing-area-delete-button`: deletes the chosen nailing area, refused while a composition uses it.
- `nails.shape-<name>`: the shape entries of the Nailing area dropdown (CSV coordinates is disabled). They are listed in `tests/ui/automation-ids.md`.
- `nails.back-button` and `nails.next-button`: the tab before and the tab after, on the right of the tab row. Back is off on Source, and Next is off on Nailing area. `nails.back-to-the-nails-button`, an arrow at the top of the editor, above the description line and the tabs, returns to the list from any tab.
- `nails.refusal-text` (live region, assertive): the reason of a refused value or of a refused Generate (missing name, refused save), beside the control that caused it. It also shows the notice of a fill set to Outline and the outcome of a save.
- `nails.zoom-in-button`, `nails.zoom-out-button` and `nails.reset-view-button`: the view tools of the stage. Zoom in and out multiply or divide the zoom by 1.25 around the middle of the stage, and reset gives 100 %. The zoom text is not shown.

## 3. Additions to the core (additive, C API version unchanged)

1. **Composition name rule**: `loomora_jobs_validate` refuses a name that another composition of the project already uses. The refusal is `composition.duplicate_name`, with the field `name` and the reason "a composition of the project already has this name" (research R6). The name is counted in Unicode characters, as `maxLength` in `compute.schema.json`, not in bytes. The UI calls it before `loomora_editor_set_compute`, which stores the result.

2. **Nailing area name rule** (aligned on section 2, research R6): the computed name of a new nailing area must be unique in the project. The check in `c_api_placement.cpp` (line 176) drops its per-frame condition. The refusal keeps the code `computed_name`. The rule is stricter: a name used on another support is refused.
3. **Preview copy** (research R5): `loomora_image_thumbnail` with a max side of 512 makes the copy that the adjustments and the crop-rotate run on during a drag. The full-size image is used by Generate, which saves the composition first.

The UI shows the reason of every refusal beside the control that caused it (spec 011, FR-019).

## 4. Accessibility

- Each ComboBox and each thumbnail item has an accessible name (for example "Circle", "Dunes, Photograph").
- A disabled fill or image control has its reason as help text (SC-004).
- The tab bar is reachable with the keyboard in the order of the tabs.
