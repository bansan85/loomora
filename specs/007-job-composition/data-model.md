# Data model: Composition (spec 007)

## Entities

### Composition (new, `compute.json` → `compositions.<id>`)

| Field | Type | Rule |
|---|---|---|
| `id` | decimal id (u32) | Taken from `next_composition_id`; stable; never reused in the project (FR-021). |
| `name` | string | Required; 1 to 256 bytes of UTF-8; unique in the project (FR-018). |
| `frame` | id | The support. Must exist and be a 2D frame (3D is out of scope). |
| `layout` | id | The nail layout. Must exist and belong to `frame`. |
| `offset` | `{x, y}` in mm | Finite. Origin at the centre of the support's bounding box, X to the right, Y up (§9.1). Default `{0, 0}`. The layout must fit: refusal otherwise (FR-011). |
| `image` | id | The picture. Must exist. |
| `geometry.rotation` | degrees | Finite; normalised to [0, 360) when saved. |
| `geometry.flip_horizontal`, `geometry.flip_vertical` | bool | Mirror. |
| `geometry.zoom` | percent | 50 to 200 (the range of the editor). |
| `geometry.pan` | `{x, y}` as fractions of the picture | Finite. Independent of the stage size. |
| `geometry.crop` | `{left, top, width, height}` as fractions of the picture after rotation | `width` and `height` at least 16 px of the source picture (FR-013, minimum size); the origin and the frame may lie outside the picture (left and top from -10 to 10, width and height from 0 (excluded) to 10); the uncovered part is transparent in the target and gives no nail. |
| `geometry.fit` | `"rectangular"` or `"circular"` | Closed list (D3). |
| `geometry.centring` | `"subject"`, `"frame"` or `"manual"` | Closed list (D3). |
| `adjustments` | object | Same keys and ranges as `images.<id>.adjustments` (ADR 0025, ranges as amended by ADR 0026): `brightness` −100 to 100, `contrast` −100 to 100, `gamma` 0.1 to 3, `blur` 0 to 10, `threshold` integer 0 to 255 present only while the step is on, `grayscale` bool, `invert` bool, `invert_mode` `auto` or `manual`. |

**Derived state (not stored)**: `complete`, or `incomplete` with one reason: `missing_frame`, `missing_layout`, `missing_image`, `layout_outside` (the layout no longer fits its support, for instance after a support change). An incomplete composition is kept (D4) and cannot be computed.

### Nail layout (existing, `frames/<fid>/layouts/<lid>/nails.json`)

Nails stay relative to the support centre (D1). Nothing changes in the file. The offset of a composition is applied when the nails are used.

### Support, Image (existing)

Unchanged. `images.<id>.adjustments` keeps the picture type (`type`, `mode`) and the adjustments used as starting values of a new composition (spec assumption). Its adjustments are no longer the ones a job uses when the job names a composition.

### Compute nails parameters (existing `compute_nails`, additive member)

- `composition` (id, optional): the composition the run uses.
- `frame`, `layout`, `image`: kept, set from the composition when the composition is chosen, so that the members required by the existing schema stay present.

### Compute path parameters (existing `compute_path`, additive member)

- `composition` (id): the composition of the job. `frame`, `layout`, `image` set from it, as above.

### Result (existing, `results/<rid>/result.json`, additive member)

- `composition`: `{id, offset, geometry, adjustments}`, a snapshot taken when the result is computed (FR-030). Editing the composition later never changes the snapshot; the result is listed for deletion instead (FR-031).

## Relations

- Composition → Frame (support), Layout (belongs to that frame), Image: references, checked by `jobs.cpp` (existence and kind), and by `loomora_composition_fit_check` (containment).
- Compute nails → Composition (1 to 1 per run). Compute path → Composition (1 to 1 per job).
- Result → Composition (snapshot, not a live reference).

## Validation rules (backend)

1. Every id is a decimal string without leading zero, at most 10 digits (same as the other maps).
2. `next_composition_id` is greater than every id in `compositions`; it never decreases on save. It is at most 4294967296 (2^32): 32 and 64-bit compatible, the highest value usable on 32-bit platforms, as ADR 0030 next_id.
3. Unknown members of a composition are kept on rewrite; the closed objects (the geometry, the adjustments, the offset) refuse unknown members, as the other closed objects do.
4. Any number not finite, or out of range, is refused with `LOOMORA_ERR_INVALID_ITEM`, and the message starts with the field name (for example `compositions.3.offset.x`).
5. A reference to a missing item keeps the composition and adds a warning (code `jobs.composition_incomplete`); no pruning (D4).
6. The containment rule is applied when the composition is saved in the tab, when a run is started, and when a path is checked; it is never stored.

## State transitions

```text
(none) --save in Composition tab--> complete
complete --support/layout/image deleted or support changed--> incomplete (derived)
incomplete --person chooses the missing item--> complete
complete --edit or delete while results exist--> confirmation; results deleted only after "yes"
```
