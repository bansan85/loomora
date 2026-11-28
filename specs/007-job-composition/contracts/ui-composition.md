# Contract: Composition tab (WinUI 3)

Follows the spec's "Interface direction" (colour tokens, type scale, wide and narrow layouts, copy). This file fixes what the code must expose: sections, states, automation ids and keyboard. Names follow the existing automation ids (`compute.support-combo`, and so on).

## Sections (rail, in order; numbered, FR-039)

| # | Section | Control | Automation id | Enabled when |
|---|---|---|---|---|
| 1 | Support | ComboBox of supports | `composition.support-combo` | always |
| 2 | Nail layout | ComboBox, layouts of the chosen support | `composition.layout-combo` | a support is chosen |
| 3 | Position | NumberBox x (mm), NumberBox y (mm), step 0.1 | `composition.x-box`, `composition.y-box` | a layout is chosen |
| 4 | Image | ComboBox of images | `composition.image-combo` | a layout is chosen |
| 4 | Image (geometry) | picture x and y (mm), rotation slider and buttons, mirror, zoom slider 5 to 200, fit, centring | `composition.rotation-slider`, `composition.zoom-slider`, `composition.fit-combo`, `composition.centring-combo` | an image is chosen |
| 5 | Adjustments | brightness, contrast, gamma, blur, threshold, grayscale, invert | `composition.adjust-*` | an image is chosen |
| 6 | Save | name box, Save button | `composition.name-box`, `composition.save-button` | complete (FR-018) |

Step 4 covers image choice, geometry and adjustments; the numbering follows the spec: support, layout, position, image, adjustments, save.

## Stage (large preview)

- Automation id `composition.stage`. Focusable (Tab order follows the rail, FR-038).
- Draws, in this order: board (support colour or the neutral default), rulers in mm, support outline, nails (pins), layout outline (dashed), picture under the crop frame, dim outside the crop.
- Pointer: drag the layout (drag starts only on a nail or on the layout outline); drag the picture inside the crop; drag the crop edges and corners; wheel zooms (additive).
- Keyboard: arrows move the focused element by 0.1 mm (layout) or 1 px of the picture; Shift + arrow by 1 mm or 10 px. `+` and `-` zoom. Escape cancels a drag in progress.
- Hover shows the nail number and the position of the pointer in mm.

## States and copy (FR-042)

| State | Text |
|---|---|
| No support | "Choose a support to start." |
| Support chosen, no layout | "Choose a nail layout for this support." |
| No image in the project | "Import an image on the Images page first." |
| Move refused | "Move refused. Nail 14 would leave the support. The layout stays at x 12.0 mm, y −4.5 mm." |
| Typed value not a number | "x must be a number in millimetres. The value stays at 12.0." |
| Name taken | "A composition named "Test" already exists. Choose another name." |
| Saved | "Composition saved" |
| Incomplete (on reopen) | "This composition is missing its image. Choose an image to use it." |
| Edit or delete with results | "Deleting this composition deletes 2 results computed from it. Delete them?" with the buttons "Delete results" and "Cancel" |

Buttons name the action (no "Submit", no "OK" for a deletion).

## Compute nails and Compute path

- The preview of Compute nails is the composition as the Composition tab shows it, on a read-only stage (`nails.preview`): the picture as edited, the support outline and the nails at the offset.
- One selector `composition-selector` (Compute nails: `computenails.composition-combo`; Compute path: `compute.composition-combo`), with a one-line summary in the wording of the edit summary: "Test: Circle 200 mm, layout Ring 200, rotated 90°, crop 200 × 120 px."
- Compute path: the Edit image for this job button (`compute.edit-image-for-this-job-button`) is removed, and the image, support and layout selectors of the job are removed (FR-027).
- Compute nails: the image, support and layout selectors are removed; "Generate nails" is enabled by the backend check of the run (`loomora_placement_validate`), as today.

## Support page (FR-001)

- The default shape of a new support is Rectangle, 200 mm × 200 mm. Zones keep their default circle (FR-002).

## Additional automation ids (validated 2026-11-27)

- Rail, step 4 (geometry): `composition.rotate-left-button`, `composition.rotate-right-button` (quarter turns), `composition.mirror-check`.
- Step 5 (adjustments): `composition.adjust-brightness-slider`, `composition.adjust-contrast-slider`, `composition.adjust-gamma-slider`, `composition.adjust-blur-slider`, `composition.adjust-threshold-slider`, `composition.adjust-grayscale-check`, `composition.adjust-invert-check`.
- Step 4 (picture position): `composition.image-x-box`, `composition.image-y-box`, in mm from the centre of the crop frame.
- Stage empty state text: `composition.empty-text`.
- Tab order: the rail comes first (steps 1 to 6 in order), then the stage (validated 2026-11-27).
- Composition list and actions: `composition.list`, `composition.status-text`, `composition.rename-button`, `composition.delete-button`; geometry: `composition.mirror-vertical-check`.
- Y axis (decided 2026-11-27): the offset keeps the sign of the nails stored in the project file, as the layout editor and the stage draw them (Y down), so no conversion is made. The wording "Y up" of data-model.md and requirements §9.1 is to be corrected when the spec is closed.

## Accessibility floor

- Text contrast of at least 4.5:1 in both themes; focus ring on the stage and every control; each nail announced as "Nail <id>, x <value> mm, y <value> mm"; reduced motion respected (FR-041): the move to the centre is skipped when Windows animation effects are off.
