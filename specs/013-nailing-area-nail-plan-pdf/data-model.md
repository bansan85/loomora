# Data Model: Nailing area nail plan as PDF

The plan is an output, not a stored entity (spec 013, Key Entities). This document lists the values that the export receives and the rules that turn them into sheets. The C declarations are in [contracts/nail-template-api.md](contracts/nail-template-api.md).

## 1. Inputs

| Value | Type | Source | Rule |
|-------|------|--------|------|
| Nails | `loomora_nail` array | placement output (`loomora_placement_read`) or a stored layout (`loomora_layout_read_nails`) | Positions and diameters in mm, placement frame, y up. `id` is unique within the array. |
| Labels | one entry per nail, `NULL` when the nail has none | `loomora_layout_nail_label`, or `NULL` for placement output | UTF-8, at most 64 bytes (format rule). |
| Shape | JSON text, the nailing area parameters | the nailing area on the Nails page | Resolved by `loomora_shape_resolve`. `NULL` for the Positioning template. |
| Frame box | `width_mm`, `height_mm` | the frame of the Positioning template | Used only when the shape is `NULL`. The origin is the centre of the box. |
| Nailing area name | UTF-8 text, or `NULL` | the nailing area | Printed in the caption of each sheet. |
| Paper | `A4` or `A3` | the person | Default A4. |
| Margin | 0 to 50 mm | the page | Default 5 mm. |
| Overlap | at least 0, below the printable size | the page | Default 10 mm. |
| Scale | 100 % for the nail plan | the page | The nail plan is always at actual size. |

## 2. Frame and box

1. When the shape is given, the core resolves the outline, converts it to the placement frame, and takes its bounding box. The origin of the sheets is the centre of that box.
2. When the shape is `NULL`, the box is `width_mm` by `height_mm`, centred on the origin (the frame centre, as today).
3. Every nail and every outline point is moved by the same offset, so the outline and the nails stay in one frame.

## 3. Numbers

| Case | Number shown |
|------|--------------|
| The nail has a label | the label, as typed |
| No label | the identifier, in decimal |

Numbers are unique per array only when the labels are unique. The format does not require unique labels, so two nails can show the same number (spec 013, edge case). The export draws both.

## 4. Sheets

- The sheets follow the existing tiling: the printable area is the page less the margin, and neighbouring tiles overlap by the overlap value.
- Each sheet has the outline (nail plan only), the nails that fall in its area (a nail in an overlap band is drawn on both sheets with the same number), the crosshair when its centre lies on the sheet, the registration marks at the corners of the printable area, and a caption.
- The caption has the nailing area name (nail plan only), the scale, the overlap, the tile number, the column and the row.

## 5. Refusals

| Condition | Code |
|-----------|------|
| NULL options, input or sink, or `nail_count` above 0 with NULL nails | `LOOMORA_ERR_INVALID` |
| Unknown page, margin outside 0 to 50, overlap not valid for the box | `LOOMORA_ERR_INVALID` |
| More than 10,000 sheets | `LOOMORA_ERR_INVALID` |
| A nail with a non-finite value or a negative diameter | `LOOMORA_ERR_INVALID_ITEM` |
| A label longer than 64 bytes, or not UTF-8 | `LOOMORA_ERR_INVALID_ITEM` |
| A shape refused by `loomora_shape_resolve` | the code of the resolver |
| The sink or the progress callback stops the export | `LOOMORA_ERR_CANCELLED` |
