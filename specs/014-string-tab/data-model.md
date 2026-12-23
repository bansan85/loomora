# Data model: Fixed nails, anchored nails and the String tab (spec 014)

Phase 1 output. The entities come from spec.md (Key Entities). The file members follow spec 002 (`compute.schema.json`, `result.schema.json`, `project-format.md`) and research R5 to R9. The exact compute.json members and refusals are in [contracts/compute-json.md](contracts/compute-json.md).

## Support

A frame entry (`frame.json`), unchanged. It has fixed nails when at least one layout belongs to it.

## Fixed nail set

A layout entry (`layout.json`, `nails.json`) and its `compute.json` record `layouts.<id>`, both unchanged (spec 002 §4.3, `jobs.cpp:927-946`).

| Field | Where | UI control (Support > Fixed nails) | Rule |
|---|---|---|---|
| name | `layout.json` `name` (the computed name) | Name | Unique in the project (spec 012 FR-028) |
| frame | `layout.json` `frame` | the support being edited | The support of the editor |
| nailing area shape, sizes, details | `layouts.<id>.shape` | Nailing area dropdown and size fields | The eleven shapes, CSV disabled (spec 012 FR-007 to FR-008a) |
| offset | `layout.json` `x_mm`, `y_mm` | Nailing area x, y (mm) | Core range (ADR 0038) |
| fill | the placement that made the nails: outline, or mesh without contours (grid) | Fill dropdown: Outline, Grid | Only the two fills stored in the nailing area |
| number of nails | `layout.json` `nail_count` | Maximum number of nails | 5 to 100,000, default 500 |
| nail diameter, minimum distance | `layouts.<id>.nail_diameter_mm`, `min_distance_mm` | Options | (0, 100] mm and (0, 1000] mm |
| nails | `nails.json` | drawn on the stage | Inside the nailing area and the support outline (`loomora_composition_fit_check`) |

**Lifecycle**: new (editor only) → stored by Generate → read only. Delete removes it with its Strings and results after one confirmation (spec FR-044). Generate is refused while a String uses the support with an image that has anchored rules (research R7, item 2).

## Image

An image entry (`image.json`, its source and thumbnail), unchanged, and its record `images.<id>` in compute.json.

| Field | Where | UI control | Rule |
|---|---|---|---|
| name, file | `image.json` | Source sub-tab: Name, Replace image | As today |
| type, mode | `images.<id>.adjustments.type`, `.mode` | Source sub-tab: Image type | Detected at import (`loomora_image_detect`), as today |
| rotation | `images.<id>.geometry.rotation` | Customisation > Orientation: Rotation, Rotate left and right | -180 to 180 shown, stored normalised to [0, 360) (`jobs.cpp:895-906`) |
| flips | `images.<id>.geometry.flip_horizontal`, `.flip_vertical` | Mirror horizontal, Mirror vertical | Boolean, default false |
| tones | `images.<id>.adjustments.brightness`, `.contrast`, `.gamma` | Customisation > Tone | Spec 012 FR-015 ranges and defaults |
| filters | `images.<id>.adjustments.blur`, `.threshold`, `.grayscale`, `.invert` | Customisation > Filters | Spec 012 FR-015 ranges and defaults |
| anchored rules | `images.<id>.anchored` (absent: no anchored nails) | Anchored nails sub-tab | Optional. See Anchored rules |

**Anchored choice of a new image** (editor state, never stored): `unset` after "+" → `none` ("No anchored nails") or `rules` (a fill). The editor cannot be left while the choice is `unset` (spec FR-010). A stored image is always `none` or `rules`.

## Anchored rules

`images.<id>.anchored`: the settings of `compositions.<id>.fill` today (`jobs.cpp:683-724`), with these changes.

| Member | Rule |
|---|---|
| `placement` | `edge`, `density`, `mesh` (grid following the contours) or `motif`. Allowed by the image type: a photograph allows `edge` and `density`, solid shapes allow all four (ADR 0044 point 4) |
| `max_nails` | Required, 5 to 100,000 (replaces `count`, research R2) |
| `seed` | 16 lowercase hexadecimal characters, as `fill.seed` today (ADR 0034) |
| `min_distance_mm`, `nail_diameter_mm` | Required, the ranges of `layouts.<id>` |
| `edge`, `density`, `mesh`, `motif` | The object of the chosen placement, as today. The `mesh` object has no `contours` member: an anchored mesh always follows the contours |

**State**: absent, or present and valid. A change of the image type that forbids the placement makes the core set it to `edge` with the Edge defaults, keeping `max_nails`, `seed`, `min_distance_mm` and `nail_diameter_mm` (`loomora_jobs_set_image_type`, spec FR-016, research R18). Adding rules is refused while a String uses the image on a support with fixed nails (research R7).

## String

`compute.json` `strings.<id>`, keyed by decimal id, with `next_string_id`.

| Field | Member | UI control (String tab) | Rule |
|---|---|---|---|
| name | `name` | Data: Name | 1 to 256 code points, unique in the project (`composition.duplicate_name` becomes `string.duplicate_name`) |
| support | `frame` | Data: Support dropdown | A 2D frame of the project |
| fixed nail set | `layout` | Data: Fixed nail set dropdown | Present only when the frame has layouts. A layout of that frame |
| image | `image` | Data: Image dropdown | Required |
| position, size, crop | `placement.pan`, `placement.zoom`, `placement.crop` | Data: Image x, Image y, Size, stage handles | Today's `geometry` rules without rotation and flips (research R6) |
| spools | `spools` | Data: Spools | One or more spool ids |
| parameters, result name | `compute` | Parameters sub-tab, Run: Result name | Today's `compute_path` members and rules, without `frame`, `layout`, `image`, `composition` and `spools`. `start_nail` must be null with anchored nails. A String without `line_count` or `max_length_m` shows the values of `loomora_jobs_string_defaults` (research R17) |

**Nail source** (derived at each validation, never stored). The first row that matches applies:

| Frame has layouts | Image has `anchored` | `layout` | Source |
|---|---|---|---|
| any | any | a layout of another frame | refused: `jobs.value`, "layout <id> does not belong to frame <id>" (as today, `jobs.cpp:552-554`) |
| yes | yes | any | refused: `string.nail_source_conflict` |
| any | any | an id that names no layout | none: kept, warning `jobs.string_incomplete` (missing layout) |
| yes | no | a layout of the frame | fixed |
| yes | no | absent | none: kept, warning `jobs.string_incomplete` |
| no | yes | absent | anchored |
| no | no | absent | none: kept, warning `jobs.string_incomplete` |

A String whose frame, layout or image is missing is kept with `jobs.string_incomplete` (ADR 0035 point 3). An incomplete String cannot be computed.

**Lifecycle**: new (editor only) → saved by leaving the editor or by Start → edited, renamed or deleted. Deleting a String keeps its results. Deleting its support, layout or image deletes it after the confirmation (spec FR-043, FR-044).

## Result

`result.json`, with two new members (research R8).

| Member | Rule |
|---|---|
| `string` | Snapshot of the String at compute: `id`, `name`, `placement`, the image `geometry` and `adjustments`, and `anchored` when used. Never changed later |
| `nails` | `{ "entry": "results/<id>/nails.json" }`, present only for an anchored run. The entry has the form of a layout `nails.json` |
| `layout` | Becomes optional. A result has exactly one of `layout` and `nails` |

Step nail ids refer to the result nails when `nails` is present, otherwise to the layout nails and the added nails, as today (`project_editor.cpp:470-493`).

## Dependencies (deletion)

Replaces the rows of spec 002 `data-model.md` (lines 111-133) for these kinds.

| Removed item | Also removed, after one confirmation listing them |
|---|---|
| Frame | Its layouts, the Strings that use it, the results computed on it |
| Layout | The Strings that name it, the results computed with it |
| Image | The Strings that use it, the results computed with it |
| String | Nothing. Its results stay |
