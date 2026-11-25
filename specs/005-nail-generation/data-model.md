# Data Model: Nail Generation

**Feature**: [spec.md](spec.md) | **Research**: [research.md](research.md)

The project format changes only in `compute_nails` (amendment ADR 0033 of ADR 0028; the rest of spec 002 is unchanged). This feature fills the `compute_nails` member of the official entry `compute.json` (ADR 0029, spec 004), adds two members to `compute_nails`, `count` and `seed`, through the amendment of ADR 0028 (plan open point 5), two new inputs of the computation, stored in `compute_nails` (both required; `count` is the number requested, and `placed`, the number produced, is not stored), and the output, which is a new nail layout.

Terms: `count` is the number of nails requested; `placed` is the number of nails in the output (`nail_count` of the new layout). "Delaunay triangulation" is the refined triangulation of FR-011, and the name of the option in the interface.

## 1. `compute_nails` in `compute.json`

Member of `compute.json` (`"version": 1`, ADR 0029). Its member rules are those of ADR 0025, 0026 and 0028, with the amendment of plan open points 5 to 7, and of the schema `specs/002-loomora-file-format/contracts/schemas/compute.schema.json` as amended. Written by the editor as a whole block; unknown members are kept. Absent: the page shows its defaults.

```json
"compute_nails": {
  "frame": 1,
  "layout": 2,
  "image": 3,
  "placement": "outline",
  "targets": { "outer": true, "exclusions": false, "interior": false },
  "computed_name": "Computed nails",
  "edge":    { "detector": "canny", "low_threshold": 50, "high_threshold": 150 },
  "density": { "method": "blue_noise", "percent": 50 },
  "mesh":    { "method": "adaptive_grid", "grid_spacing_mm": 10 },
  "count": 200,
  "seed": "0123456789abcdef"
}
```

| Member | Type and range | Page control | Used by |
|---|---|---|---|
| `frame`, `layout`, `image` | integer id (0 to 4294967295) of an existing item; `frame` and `layout` required; `image` required for `edge`, `density`, `mesh`, optional for `outline` (open point 7) | Support, Nail layout, Image | all (`layout` gives the minimum distance and the diameter) |
| `placement` | `outline` \| `edge` \| `density` \| `mesh` | Placement | all |
| `targets.outer` | bool | Outer edge | `outline`, `edge`, `density`; must be `false` for `mesh` |
| `targets.exclusions` | bool | Inner edges (exclusion zones) | `outline`, `edge`, `density`; must be `false` for `mesh` |
| `targets.interior` | bool; `true` only for `density` and `mesh` (schema; FR-012) | Interior | `density`; required (`true`) for `mesh` |
| `computed_name` | string, 1 to 256 bytes of UTF-8, unique among the layouts of the frame | Computed nails | creation |
| `edge.detector` | `canny` \| `sobel` | Edge detector | `edge` |
| `edge.low_threshold`, `edge.high_threshold` | integers 0 to 255; both required with `edge`, whatever the detector; `high_threshold` at least `low_threshold` for both detectors (open point 6) | Low / High threshold | `edge` (the thresholds take effect for `canny` only) |
| `density.method` | `blue_noise` \| `voronoi_halftoning` \| `poisson_disk_sampling` | Density method | `density` |
| `density.percent` | number 0 to 100 | Density (%) | `density` |
| `mesh.method` | `adaptive_grid` \| `delaunay_triangulation` | Mesh | `mesh` |
| `mesh.grid_spacing_mm` | number 1 to 100 | Grid spacing (mm): the node distance of the adaptive grid; for `delaunay_triangulation`, the minimum distance of the initial points and the smallest edge of the refined triangulation (research R8) | `mesh` |
| `count` | integer 5 to 100000, required (ADR 0033, amendment of ADR 0028; open point 5) | Number of nails | all |
| `seed` | 16 lowercase hex digits, required (ADR 0033, amendment of ADR 0028; open point 5) | none (set once, FR-013) | `density`, `mesh` (the others ignore it) |

Rules (checked by the backend before any computation, FR-002; the error names the field):

- A value outside its range or its set is refused with `LOOMORA_ERR_INVALID_ITEM` and the field name.
- `edge.high_threshold` below `edge.low_threshold` is refused for both detectors (ADR 0025, point 6; FR-002, open point 6). The page keeps the pair valid whichever detector is chosen: Sobel disables the two thresholds and keeps their values.
- `targets.interior = true` with `placement` other than `density` or `mesh` is refused (schema).
- `image` is required when `placement` is `edge`, `density` or `mesh`; a missing picture is refused with `LOOMORA_ERR_INVALID_ITEM` and `field = "image"`. For `outline` it is optional; an id given is kept and pruned like the others (open point 7).
- `mesh` needs `targets.interior = true` and `targets.outer = targets.exclusions = false`: the mesh is an inner structure. The page disables the two contour checkboxes for `mesh` and says why.
- At least one target zone must be selected for `outline`, `edge` and `density`.
- Validation prunes, it does not refuse: an id that names no item is pruned with a warning, and a `compute_nails` object whose `frame`, `layout` or `image` is dangling is dropped as a whole, one warning per dangling id (ADR 0026, point 2). This runs when the entry is validated, not on save.

## 2. Layout parameters copied on creation

The chosen layout `layout` has its parameters in the `layouts` member of `compute.json` (ADR 0028): `min_distance_mm`, `nail_diameter_mm`. When a computation creates the new layout, the editor writes the same two values for the new layout id, so the next computation of that layout starts from the values in use.

Rules (checked by `loomora_placement_check` and by the run, never by the page): `min_distance_mm` is greater than 0 and at most 1000; `nail_diameter_mm` is greater than 0 and at most 100 (FR-002). A zero minimum distance is refused with `field = "min_distance_mm"`; the stored `layouts` entry refuses it too (ADR 0033).

## 3. Placement input (call parameters, not stored)

Assembled by the UI from the page and from the spec 004 shape and image modules; passed to the backend (`contracts/c-api-placement.md`). The rules of sections 1 and 2 are checked there, never in the page.

| Field | Source | Rule |
|---|---|---|
| `params` | `compute_nails` above, plus `min_distance_mm` and `nail_diameter_mm` of the chosen layout | JSON text, at most 4096 bytes |
| `width_mm`, `height_mm` | frame dimensions | finite, > 0 |
| `outline` | resolved outline of the frame | closed polygon, 3 to 100000 vertices, finite, non-degenerate (area > 0), each coordinate at most 1,000,000 mm in absolute value (research R5; `LOOMORA_ERR_INVALID_ITEM`, `field = "outline"` beyond) |
| `exclusions` | resolved exclusion polygons | each inside the outline (checked by the frame validator, spec 002), each coordinate at most 1,000,000 mm in absolute value (research R5; `field = "exclusions"` beyond) |
| `gray` | adjusted picture as 8-bit luminance, row 0 at the top | present for `edge`, `density`, `mesh`; side at most 4096; `NULL` for `outline` |

A refusal of `loomora_placement_check` has the message `<field>: <why>`: the JSON name of the first refused member (also written to `field`), then `": "`, then the reason in English, for example `computed_name: a layout of the frame already has this name`.

## 4. Placement output

### Nails

An array of `loomora_nail` (the C record of `loomora_project.h`), one per placed nail:

| Field | Value |
|---|---|
| `id` | `1..N` in generation order (unique within the layout, spec 002) |
| `x`, `y` | millimetres, quantised to 0.001 mm, frame convention |
| `z`, `length`, `face_*`, `side` | 0 (2D) |
| `axis` | (0, 0, 0) (2D), the reader's default for a 2D nail |
| `diameter` | `nail_diameter_mm` of the chosen layout |
| `kind` | 1 `boundary` (outer contour), 2 `exclusion_boundary` (contour of an exclusion zone), 3 `interior` |
| `flags` | 0 (no label; labels are set later with `loomora_editor_layout_set_label`) |

### Report

A JSON object, read by the UI to write the text of FR-015. The backend writes it as compact JSON, without any space character. The example below has spaces, for reading only; it is an example of a mesh run (it has `effective_spacing_mm`):

```json
{ "requested": 200, "placed": 184, "reason": "min_distance",
  "effective_spacing_mm": 10.0,
  "placed_per_zone": { "outer": 150, "exclusions": 34, "interior": 0 } }
```

`reason` is one of `none`, `no_room`, `min_distance`, `no_edge`, `no_detail`, `no_zone`. `none` means every requested nail was placed. When fewer were placed (`placed` < `requested`), `reason` gives the first cause the placement met and is never `none`. Their meaning:

- `no_zone`: the selected target zones have no contour to place nails on (none is selected, or every selected zone is empty).
- `no_room`: the selected zones have length, but no further nail fits at the minimum distance (for example a support covered by its exclusion zones, with the interior target; or the density placement after 50 consecutive failed iterations).
- `min_distance`: some candidate nails were dropped because they would be closer than the minimum distance (outline, edge and mesh).
- `no_edge`: no strong edge is found in the chosen zones (edge placement).
- `no_detail`: the picture has no structure for the density placement; the nails are spread evenly.

`effective_spacing_mm` is present for `mesh` only. `placed_per_zone` lists only the zones that were selected for the run: an unselected zone is absent (not 0), and each listed zone gives the nails placed in it.

## 5. Layout created (editor write)

One call, when the computation has finished and the person has not stopped it (FR-014):

- The frame of the chosen layout (`frame`).
- Name: `computed_name` (refused earlier when it is not unique in the frame).
- Nails: the output array above, with `nail_count` equal to `placed`.
- The `layouts` entry of `compute.json` for the new layout id (section 2).

The existing layouts are not touched. The project is marked dirty and is saved with the usual save (spec 002 atomic save).

## 6. State

No state is kept between computations: the output lives in the backend handle until the UI reads it and frees it, and a stopped or failed computation leaves no output (FR-014).

## Relations

- A **layout** (spec 002) belongs to a frame; the computation creates one layout in the frame of `layout`.
- A **nail** belongs to one layout; `kind` tells whether it sits on a contour or inside the support.
- The **compute block** refers to a frame, a layout and an image by id; the validation prunes the dangling ones (ADR 0026, point 2).
