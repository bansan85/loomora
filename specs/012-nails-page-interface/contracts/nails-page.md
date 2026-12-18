# Contract: Nails page interface (WinUI 3)

**Scope**: what the Nails page shows, the automation id of each control, and the core call behind it. The page holds no rule of placement, storage or refusal (constitution II). The rules come from the core and from spec 011 (contract `nails-format.md`).

**Replaces**: spec 011 contract `nails-page.md`, sections 2, 3 and 6, and the automation ids of the five-step wizard. The archived file stays as history.

## 1. Tabs

`SelectorBar` with six `SelectorBarItem`, in this order. The id prefix is `nails.`.

| Tab | Automation id | Enabled when |
|---|---|---|
| Source | `nails.tab-source` | Always |
| Picture | `nails.tab-picture` | Source reached |
| Zone | `nails.tab-zone` | Picture reached |
| Fill | `nails.tab-fill` | Zone reached |
| Options | `nails.tab-options` | Fill reached |
| Generate | `nails.tab-generate` | Options reached |

A saved composition opens on Source, with every tab enabled (spec FR-001, clarification 3). On Source the stage shows the support and the picture only. The nails are drawn on the tabs after Source, and the zone outline from the Zone tab on (Zone, Fill, Options, Generate).

## 2. Controls per tab

| Tab | Control | Automation id | Core call |
|---|---|---|---|
| Source | Support ComboBox | `nails.support-combo` | Supports of the project |
| Zone | Zone ComboBox: New zone first, then the stored zones of the support, a separator (disabled, not a choice), then the eleven shapes as thumbnails. Choosing a shape while a stored zone is shown starts a new zone. Above the note | `nails.zone-combo` | Layouts (zones) of the project. Shapes by `loomora_shape_resolve`. |
| Source | Image ComboBox (No picture first) | `nails.image-combo` | Images of the project. Thumbnail by `loomora_image_thumbnail`, 64 px. |
| Zone | Diameter, Side, Width, Height, Zone x, Zone y | `nails.zone-diameter-number`, `nails.zone-side-number`, `nails.zone-width-number`, `nails.zone-height-number`, `nails.zone-offset-x-number`, `nails.zone-offset-y-number` | `loomora_placement_check` for the range |
| Zone | Stored-zone note (none for a new zone). A stored zone hides the shape, size and offset boxes | `nails.zone-note-text` | none (read only) |
| Picture | Image x, Image y | `nails.image-x-number`, `nails.image-y-number` | none until Generate |
| Picture | Rotate left, Rotate right | `nails.rotate-left-button`, `nails.rotate-right-button` | none (preview only) |
| Picture | Mirror horizontal, Mirror vertical | `nails.mirror-horizontal-toggle`, `nails.mirror-vertical-toggle` | none (preview only) |
| Picture | Rotation slider | `nails.rotation-slider` | preview by `loomora_image_crop_rotate` on the 512 px copy (§3.4) |
| Picture | Size slider | `nails.size-slider` | preview by `loomora_image_crop_rotate` on the 512 px copy (§3.4) |
| Picture | Crop to the support (Circular, Rectangular) | `nails.crop-radio`, `nails.crop-circular-radio`, `nails.crop-rectangular-radio` | the fit is sent to the placement (research R4) |
| Picture | Centring ComboBox | `nails.centring-combo` | the centring is sent to the placement |
| Picture | Brightness, Contrast, Gamma, Blur sliders, Threshold check and slider | `nails.brightness-slider`, `nails.contrast-slider`, `nails.gamma-slider`, `nails.blur-slider`, `nails.threshold-check`, `nails.threshold-slider` | preview by `loomora_image_adjust`, redrawn during the drag (research R5) |
| Picture | Grayscale, Invert checkboxes | `nails.grayscale-check`, `nails.invert-check` | preview by `loomora_image_adjust` |
| Picture | Reset all edits | `nails.reset-edits-button` | none |
| Fill | Fill ComboBox, six fills, each with its icon | `nails.fill-combo` | availability and reasons by `loomora_placement_check` |
| Fill | Density method, motif pattern, motif step, grid spacing | `nails.density-radio`, `nails.density-blue-noise-radio`, `nails.density-voronoi-radio`, `nails.density-poisson-radio`, `nails.motif-radio`, `nails.motif-hatching-radio`, `nails.motif-triangulation-radio`, `nails.motif-step-number`, `nails.grid-spacing-number` | parameters of the placement |
| Options | Number of nails, nail diameter, minimum distance | `nails.count-number`, `nails.diameter-number`, `nails.min-distance-number` | ranges by `loomora_placement_check` |
| Generate | Name | `nails.name-box` | name rule of section 3 |
| Generate | Storage note | `nails.storage-text` | none |
| Generate | Generate nails | `nails.generate-button` | Saves a new zone, then the composition (`loomora_jobs_validate`, then `loomora_editor_set_compute`). Then `loomora_placement_run` at full size. A refused save stops the run. A successful run that creates the first composition of the project opens the Compute path tab (FirstRunFlow). |
| Generate | Report | `nails.report-text` | the run report |
| Generate | Rename, Delete (editor of a saved composition) | `nails.rename-button`, `nails.delete-button` | `loomora_jobs_validate` on the changed compute.json, then `loomora_editor_set_compute` |

Ids used by the tests that the table above does not list:

- `nails.add-button`: adds a composition (opens the editor on a new one). `nails.composition-list`: the compositions of the list. A `set` on it opens the chosen composition on Source.
- `nails.zone-list`: the zones of the list. `nails.zone-delete-button`: deletes the chosen zone, refused while a composition uses it.
- `nails.shape-<name>`: the shape entries of the Zone dropdown (CSV coordinates is disabled). They are listed in `tests/ui/automation-ids.md`.
- `nails.back-button` and `nails.next-button`: the tab before and the tab after, on the right of the tab row. Back is off on Source. `nails.back-to-the-nails-button`, an arrow at the top of the editor, above the description line and the tabs, returns to the list from any tab.
- `nails.refusal-text` (live region, assertive): the reason of a refused value or of a refused Generate nails (missing name, refused save), beside the control that caused it. It also shows the notice of a fill set to Outline and the outcome of a save.
- `nails.zoom-in-button`, `nails.zoom-out-button` and `nails.reset-view-button`: the view tools of the stage. Zoom in and out multiply or divide the zoom by 1.25 around the middle of the stage, and reset gives 100 %. The zoom text is not shown.

## 3. Additions to the core (additive, C API version unchanged)

1. **Circular fit of the picture**: the placement input accepts the fit (`circular` or `rectangular`). With `circular`, the pixels outside the ellipse inscribed in the crop count as no picture (research R4). The key is optional, and an absent key means `rectangular`.
2. **Composition name rule**: `loomora_jobs_validate` refuses a name that another composition of the project already uses. The refusal is `composition.duplicate_name`, with the field `name` and the reason "a composition of the project already has this name" (research R6). The name is counted in Unicode characters, as `maxLength` in `compute.schema.json`, not in bytes. The UI calls it before `loomora_editor_set_compute`, which stores the result.

3. **Zone name rule** (aligned on section 2, research R6): the computed name of a new zone must be unique in the project. The check in `c_api_placement.cpp` (line 176) drops its per-frame condition. The refusal keeps the code `computed_name`. The rule is stricter: a name used on another support is refused.
4. **Preview copy** (research R5): `loomora_image_thumbnail` with a max side of 512 makes the copy that the adjustments and the crop-rotate run on during a drag. The full-size picture is used by Generate nails, which saves the composition first.

The UI shows the reason of every refusal beside the control that caused it (spec 011, FR-019).

## 4. Accessibility

- Each ComboBox and each thumbnail item has an accessible name (for example "Circle", "Dunes, Photograph").
- A disabled fill or picture control has its reason as help text (SC-004).
- The tab bar is reachable with the keyboard in the order of the tabs.
