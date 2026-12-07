# Contract: Motif Layout and Compute Nails Motif Placement

**Status**: Proposed. The field names of the owner's notes (D2, D8) are used as written. Other names are marked "proposed". Parameters, ranges and refusal texts are defined once in data-model.md (sections 2 and 3). This contract links to them.

## 1. Layout Member `motif`

An optional object in the layout record. An absent `motif` means a contour layout or a layout placed by an existing method.

Hatching:

```json
"motif": {
  "pattern": "hatching",
  "hatching": { "angle_deg": 45, "step_mm": 5 }
}
```

Triangulation:

```json
"motif": {
  "pattern": "triangulation",
  "triangulation": { "spacing_mm": 10 }
}
```

Polygonal patterns (`shape` is `squares`, `diamonds` or `honeycomb`):

```json
"motif": {
  "pattern": "polygonal_patterns",
  "polygonal_patterns": { "shape": "honeycomb", "cell_size_mm": 10 }
}
```

Rules:

- `pattern` is `hatching`, `triangulation` or `polygonal_patterns`. `eulerian_path` cannot have a motif.
- The object named after the pattern holds every parameter of that pattern, written out (data-model.md E-3, section 2).
- The object is closed. Any other member is refused with code `foreign_member` (ADR 0028).
- The nails are not in the motif. They are in `nails.json`, in integer µm (ADR 0034).

## 2. Compute Nails Request, Method `motif`

Proposed request, placing a hatching motif:

```json
{
  "method": "motif",
  "motif": {
    "pattern": "hatching",
    "hatching": { "angle_deg": 45, "step_mm": 5 }
  },
  "min_distance_mm": 2,
  "nail_diameter_mm": 2
}
```

Fields:

| Field | Required | Rule |
|---|---|---|
| `method` | Yes | Token `motif`. Added to the existing placement methods (C API, constitution II). |
| `motif` | Yes | Pattern and its parameters, as section 1. |
| `min_distance_mm` | Yes (proposed name) | The layout minimum distance, used by V2. The brief names it `min_distance_mm`. Whether the page already passes it was not checked. |
| `nail_diameter_mm` | Yes | The layout nail diameter, from 0 above to 100 mm (the nails of the answer carry it), as the layout parameters of the jobs module require it. |
| the spool string diameter | No | Used by V1 when given. When absent, V1 is checked at the run (R-19). |

These fields are request fields, and they are required in the request. The default rule of spec.md (Fill Pattern Parameters) applies to the members of a pattern only, not to these fields.

The request must come from a solid-shape picture. A photograph is refused with code `not_solid_shapes`.

## 3. Responses

Success:

```json
{
  "status": "ok",
  "nail_count": 120,
  "dropped_lines": 2,
  "refused_strings": 0,
  "motif": { "pattern": "hatching", "hatching": { "angle_deg": 45, "step_mm": 5 } }
}
```

- `nail_count` is the number of nails written to `nails.json`.
- The nails are placed on the picture as a whole, its solid shapes being traced as the vector run traces them. When the request has the picture raster (`loomora_placement_input.gray`, the adjusted luminance, row 0 at the top, laid over the whole frame box), the backend traces the solid shapes from it (a pixel with a luminance below 128 is solid, the same tracer and threshold as the run), places the motif on the picture as a whole (one bounding box over the outer rings of all the shapes, one hatching family or lattice centred on that box, the even-odd rule over all the rings, one triangulation), and writes the nails as one list. `dropped_lines` and `refused_strings` count over the whole picture. A picture with no solid shape is refused with code `no_solid_shape`, and a refusal of the placement is the refusal of the request. When the request has no raster, the motif is placed on the one outline of the input, its exclusions being the holes.
- `dropped_lines` counts the hatching parts shorter than the minimum distance (R-04), over the whole picture. It is shown to the user and not stored (proposed).
- `refused_strings` is an integer that counts the strings the engine would refuse under spec 010 FR-002, shown before the run (FR-020), over the whole picture.

Refusal:

```json
{
  "status": "refused",
  "code": "parameter_out_of_range",
  "reason": "hatching.step_mm (0.5 mm) is outside the range 1 to 100 mm"
}
```

- A refused motif is not stored. The layout keeps its previous nails and its previous `motif` member.
- `reason` is the text of data-model.md section 3 with its values filled in.

## 4. Refusal Codes at Compute Nails

The codes are defined in data-model.md section 3. This contract lists the ones that apply here:

| Code | Trigger |
|---|---|
| `not_solid_shapes` | The picture is a photograph. |
| `parameter_out_of_range` | A value is outside its range. |
| `too_many_decimals` | A value has more than 3 decimals. |
| `foreign_member` | A member of another pattern, or an unknown member. |
| `unknown_token` | A token is not in its list: `pairing`, `shape`, or a `fill_pattern` outside the five tokens of ADR 0025. Reason: `<member>` value `<value>` is not one of `<list>`. |
| `step_below_string_diameter` | V1, when the diameter is given. |
| `cell_below_min_distance` | V2. |
| `nail_cap_exceeded` | V3, with the cap of the layout's Maximum number of nails (spec 004, FR-020). |
| `no_string_fits` | V4, with its detail. |

## 5. Compatibility

- A layout without `motif` is valid as before. An older build rejects a layout with `motif`, because objects are closed (ADR 0028). Accepted during development.
