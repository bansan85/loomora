# Contract: compute.json and result.json for Strings (spec 014)

**Scope**: the members this feature adds, moves or removes in the `.loomora` entries `compute.json` and `result.json`. The members not named here keep the rules of ADR 0025, 0026, 0028 and 0029 and of spec 002. This contract becomes `project-format.md` §4.5 and §4.7 and the two schemas in the docs submodule (research R13).

## 1. compute.json

```json
{ "version": 1,
  "layouts": { "3": { "min_distance_mm": 2, "nail_diameter_mm": 1.5, "shape": { "shape": "circle", "width_mm": 150, "height_mm": 150 } } },
  "images": {
    "1": { "adjustments": { "type": "photograph", "mode": "gray", "brightness": 0, "contrast": 0, "gamma": 1 },
           "geometry": { "rotation": 0, "flip_horizontal": false, "flip_vertical": false } },
    "2": { "adjustments": { "type": "solid_shapes" },
           "geometry": { "rotation": 90, "flip_horizontal": true, "flip_vertical": false },
           "anchored": { "placement": "edge", "max_nails": 300, "seed": "0123456789abcdef",
                         "min_distance_mm": 2, "nail_diameter_mm": 1,
                         "edge": { "detector": "canny", "low_threshold": 50, "high_threshold": 150 } } } },
  "next_string_id": 3,
  "strings": {
    "1": { "name": "Portrait on ring", "frame": 1, "layout": 3, "image": 1,
           "placement": { "zoom": 100, "pan": { "x": 0, "y": 0 }, "crop": { "left": 0, "top": 0, "width": 1, "height": 1 } },
           "spools": [ 1 ],
           "compute": { "mode": "photo", "algorithm": "greedy", "line_count": 3000, "max_length_m": 300,
                        "result_name": "Portrait" } },
    "2": { "name": "Bird outline", "frame": 2, "image": 2,
           "placement": { "zoom": 80, "pan": { "x": 0.1, "y": 0 }, "crop": { "left": 0, "top": 0, "width": 1, "height": 1 } },
           "spools": [ 1 ],
           "compute": { "mode": "vector", "algorithm": "greedy", "start_nail": null } } } }
```

The `compute` objects above are shortened. They hold every member that `compute_path` requires today (`check_compute_path`, `core/src/jobs/jobs.cpp:358-406`), and the defaults are added as today (`complete_compute_path`, `jobs.cpp:858-891`).

### 1.1 Members

| Member | Status | Rule |
|---|---|---|
| `strings` | new, replaces `compositions` | Object keyed by canonical decimal id. Present only with `next_string_id` |
| `next_string_id` | new, replaces `next_composition_id` | 1 to 2^32, greater than every String id, never lowered on save (`c_api_jobs.cpp:122-127` today) |
| `strings.<id>.name` | moved | 1 to 256 code points, unique in the project |
| `strings.<id>.frame`, `.image` | moved | Required ids |
| `strings.<id>.layout` | moved, now optional | Present only when the frame has layouts. A layout of that frame (data-model.md, Nail source) |
| `strings.<id>.placement` | new, replaces `geometry` | Closed. `zoom` 5 to 2000, `pan` `{x, y}` finite, `crop` as today (`jobs.cpp:448-481`) |
| `strings.<id>.spools` | moved from `compute_path.spools` | Array of spool ids, at least one |
| `strings.<id>.compute` | moved from `compute_path` | Today's members without `frame`, `layout`, `image`, `composition`, `spools`. `start_nail` is null with anchored nails |
| `images.<id>.geometry` | new | Closed. `rotation` finite, normalised to [0, 360). `flip_horizontal`, `flip_vertical` boolean. Defaults 0, false, false |
| `images.<id>.anchored` | new, optional | Closed. See data-model.md, Anchored rules |
| `compositions`, `next_composition_id`, `compute_path` | removed | Not read. No compatibility code (research R5) |
| `compositions.<id>.adjustments` | removed | The image adjustments `images.<id>.adjustments` are the only ones used |

### 1.2 Refusals and warnings of `loomora_jobs_validate`

Refusals keep the form of today (`FormatError(LOOMORA_ERR_INVALID_ITEM)`, entry `compute.json`, message `<field>: <why>`, `jobs.cpp:31-38`).

| Code | Severity | When | Message names |
|---|---|---|---|
| `string.nail_source_conflict` | refusal | The String's frame has a layout and its image has `anchored` | the String, the support, the image |
| `string.duplicate_name` | refusal | Two Strings share a name (replaces `composition.duplicate_name`) | the name |
| `jobs.fill_not_allowed` | refusal | `anchored.placement` not allowed by the image type | the image, the placement |
| `jobs.missing`, `jobs.value` | refusal | `max_nails` missing or out of range, `start_nail` not null with anchored nails, a value out of range, a `layout` of another frame | the field (and, for a layout, the layout and the frame) |
| `jobs.string_incomplete` | warning | Missing frame, layout or image, or no nail source (data-model.md) | the String and the reason |
| `jobs.pruned` | warning | As today, for `layouts` and `images` keys that name no item | the key |

The warning `jobs.fill_reset` is not a `loomora_jobs_validate` code: `loomora_jobs_set_image_type` writes it ([c-api.md](c-api.md) section 7.2).

## 2. result.json

```json
{ "id": 4, "name": "Bird outline", "created_at": "2026-12-22T10:00:00Z",
  "frame": 2, "nails": { "entry": "results/4/nails.json" },
  "images": [ { "image": 2 } ], "spools": [ { "spool": 1, "length_mm": 52000 } ],
  "steps": 900, "levels": false,
  "string": { "id": 2, "name": "Bird outline",
              "placement": { "zoom": 80, "pan": { "x": 0.1, "y": 0 }, "crop": { "left": 0, "top": 0, "width": 1, "height": 1 } },
              "geometry": { "rotation": 90, "flip_horizontal": true, "flip_vertical": false },
              "adjustments": { "brightness": 0, "contrast": 0, "gamma": 1 },
              "anchored": { "placement": "edge", "max_nails": 300, "seed": "0123456789abcdef",
                            "min_distance_mm": 2, "nail_diameter_mm": 1,
                            "edge": { "detector": "canny", "low_threshold": 50, "high_threshold": 150 } } },
  "thumbnail": { "entry": "results/4/thumb.png" }, "settings": { "entry": "results/4/settings.json" } }
```

| Member | Rule |
|---|---|
| `string` | Present when the run named a String. Never edited after the save |
| `nails` | Present only for an anchored run. The entry has the form of a layout `nails.json` (spec 002 §4.3) and is written in the `full` and `light` profiles |
| `layout` | Optional. Exactly one of `layout` and `nails` is present |

The reader refuses a result with both or neither of `layout` and `nails`, and a step whose nail id is not in the nails it reads (`project_editor.cpp:470-493`).
