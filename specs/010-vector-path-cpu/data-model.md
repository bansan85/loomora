# Data Model: Vector Path Computation (CPU)

**Status**: Proposed. Lengths are entered in mm in the project and computed in integer µm (ADR 0034). Decisions are cited as R-nn (research.md) and open items as O-n.

## 1. Entities

### E-1 Fill pattern

- Token of `compute_path.fill_pattern`: `none`, `hatching`, `triangulation`, `polygonal_patterns`, `eulerian_path`. The set is closed (ADR 0025).
- A vector run accepts the four patterns. `none` is refused with code `pattern_not_vector`.

### E-2 Pattern parameters

- Section 2 is the only copy of the table.
- Each pattern reads only its own object (ADR 0028). A member of another pattern is refused with code `foreign_member`.

### E-3 Motif (layout member `motif`)

| Field | Type | Rule |
|---|---|---|
| `pattern` | token | One of `hatching`, `triangulation`, `polygonal_patterns`. `eulerian_path` has no motif. |
| parameters object | object named after the pattern | Holds every parameter of the pattern, written out. No default is stored. |

- At most one motif per layout (proposed).
- The motif holds no coordinates. The nails are in `nails.json` (E-4).
- Made in Compute nails. Changing a parameter needs a new motif (spec Assumptions).

### E-4 Placed nail

| Field | Type | Rule |
|---|---|---|
| `index` | integer, from 0 | Position in the layout's nail list. Stable for a layout. |
| `x_um`, `y_um` | integer | Position in µm in the layout frame. |

- Origin: the motif placement (E-3), or the layout for a contour layout. Nails added by a run are E-8.
- Nails at equal coordinates merge (R-13).

### E-5 Pattern string

| Field | Type | Rule |
|---|---|---|
| `from`, `to` | nail indices | Two different nails (FR-002). |
| `kind` | `pattern`, `duplicated`, `joining` | `pattern`: a string of the pattern. `duplicated`: a second draw of a pattern string (FR-009). `joining`: a new string that joins two parts or components (O-6, option A). It is admissible, inside the shape, and counted in `added_strings`. |
| `length_um` | integer | Length in µm. |

### E-6 Step

One step per string draw. The steps form one sequence (FR-009, SC-002).

| Field | Rule |
|---|---|
| `index` | Position in the sequence. |
| `from`, `to` | Nail left and nail reached. `from` equals the previous `to` (FR-009). |
| `kind` | As E-5. |
| `winding` | Winding direction, as spec 006 FR-003 defines it. |
| `spool` | The spool of the run (FR-010). |

### E-7 Vector run input

| Field | Source |
|---|---|
| `pattern`, parameters | Project `compute_path.fill_pattern` and its object (section 2). |
| layout | A motif layout (E-3) or a contour layout. |
| start nail | Must be a nail of the layout (V6). |
| `spool` | Page value (spec 006 FR-004). |
| `transparency`, `resolution` | Page values (spec 006 FR-004). |
| `line_count`, `max_length_m`, `error_threshold_pct` | Page limits. Counted as in R-12. |
| `engine` | `cpu` after the engine rule (contract vector-run.md section 1). |

### E-8 Added nail

| Field | Rule |
|---|---|
| `index` | Continues after the layout's last index. |
| `x_um`, `y_um` | Integer µm. |

Stored with the result only (FR-019 b, R-16). Written by a contour layout run only. A candidate nail that lies closer than the layout minimum distance to a layout nail is not added, and a string that needs it is left out and counted in `left_out_strings` (FR-008).

### E-9 Vector run result

| Field | Rule |
|---|---|
| `line_count` | Strings drawn, of every kind (R-12). |
| `string_length_m` | Total length of the strings drawn, of every kind. |
| `residual_error_pct` | Transmittance error over the pixels of the shape (FR-011, ADR 0039 point 4). |
| `stop_reason` | E-10. |
| `duplicated_strings` | Count of `duplicated` steps (FR-009). |
| `added_strings` | Count of `joining` steps (O-6). |
| `left_out_strings` | Count of pattern strings left out for a missing end nail (FR-008). |
| `added_nails` | E-8 list. Empty for a motif layout. |

### E-10 Stop reason (closed enumeration)

| Value | Name | Used by a vector run | Rule |
|---|---|---|---|
| 1 | `line_limit` | Yes | `line_count` reached. |
| 2 | `length_limit` | Yes | `max_length_m` reached. |
| 3 | `error_threshold` | Yes | `error_threshold_pct` reached. |
| 4 | `no_improvement` | No (C-7, R-12) | Not returned by a vector run. |
| 5 | `user` | Yes | Stop requested. |
| 6 | `pattern_complete` | Yes, a new value, format 1.0 (no version change) | No pattern string and no joining string is left. |

The check order after each string is set in R-12.

## 2. Parameter Table (Single Source)

| Pattern | Member | Type and range | Default | Unit | Role |
|---|---|---|---|---|---|
| `hatching` | `angle_deg` | number, 0 to 180 | 45 | degree | Direction of the lines, from the horizontal axis of the frame. |
| `hatching` | `step_mm` | number, 1 to 100, and at least the spool string diameter (V1) and the layout minimum distance (V2, FR-020) | 5 | mm | Distance between consecutive lines. |
| `triangulation` | `spacing_mm` | number, 1 to 100, and at least the layout minimum distance (V2) | 10 | mm | Nail spacing on the outline and inside. It sets the triangle size. Spec table says none (C-1). |
| `polygonal_patterns` | `shape` | token: `squares`, `diamonds`, `honeycomb` | `squares` | none | Shape of the cells. |
| `polygonal_patterns` | `cell_size_mm` | number, 1 to 100, and at least the layout minimum distance (V2) | 10 | mm | Edge length of a cell, and spacing of the lattice nails. |
| `eulerian_path` | none | none | none | none | No parameter. The nails come from the outline (R-08). |
| `compute_path` (graph patterns) | `pairing` | token: `greedy_local`, `exact` | `greedy_local` | none | Pairing of doubled strings (R-09). `exact` uses LEMON (O-7). Triangulation and polygonal_patterns only. Other patterns refuse it with `foreign_member` (D3). |

Rules that apply to every member:

- Absent member: the default applies (C-9). A motif always stores every member.
- Number format (proposed): mm with at most 3 decimals, which is 1 µm. Refused with code `too_many_decimals`.
- Member not in the table, or a member of another pattern: refused with code `foreign_member`.
- A token outside its list (`pairing`, `shape`, or a `fill_pattern` outside the five tokens of ADR 0025): refused with code `unknown_token`.
- `seed` is stored and not read by any pattern of this feature (spec).

## 3. Validation Rules and Refusal Codes

Rules V1 to V6 come from the owner's notes. Texts with `<...>` are filled in at run time. The codes are stable tokens for tests and the UI (R-18).

| Code | Rule | Checked at | Reason text |
|---|---|---|---|
| `gpu_engine` | Engine GPU is refused for a vector request (FR-014). | Run | vector runs on the CPU only |
| `not_solid_shapes` | The picture is a photograph (FR-013, ADR 0037). | Compute nails, run | the picture is not solid shapes |
| `no_solid_shape` | The layout has no outline inside it. | Run | no solid shape lies in the layout |
| `no_nail_in_shape` | No nail of the layout lies in the shape (contour layout). | Run | no nail of the layout lies in the shape |
| `pattern_not_vector` | `fill_pattern` is `none`. | Run | fill_pattern `<token>` is not a vector pattern: choose hatching, triangulation, polygonal_patterns or eulerian_path |
| `parameter_out_of_range` | A value is outside its range in section 2 (FR-013). | Compute nails, run | `<member>` (`<value>` `<unit>`) is outside the range `<min>` to `<max>` `<unit>` |
| `too_many_decimals` | A value has more than 3 decimals. | Compute nails, run | `<member>` has more than 3 decimals |
| `foreign_member` | A member of another pattern, or an unknown member (ADR 0028). | Compute nails, run | `<member>` is not a member of `<pattern>` |
| `unknown_token` | A token is not in its list: `pairing`, `shape`, or a `fill_pattern` outside the five tokens of ADR 0025. | Compute nails, run | `<member>` value `<value>` is not one of `<list>` |
| V1 `step_below_string_diameter` | `hatching.step_mm` is below the spool string diameter, so strings would overlap. | Compute nails when the diameter is given, run | `hatching.step_mm` (`<step>` mm) is below the spool string diameter (`<d>` mm) |
| V2 `cell_below_min_distance` | `step_mm`, `cell_size_mm` or `spacing_mm` is below the layout minimum distance (`min_distance_mm`). It is refused at Compute nails, with the number of strings refused (FR-020). | Compute nails | `<member>` (`<value>` mm) is below the layout minimum distance (`<d>` mm) |
| V3 `nail_cap_exceeded` | The motif, or the layout plus the added nails, has more nails than the cap. The cap is the layout's Maximum number of nails (spec 004, FR-020). The format warning at 100000 nails is not a cap. | Compute nails (motif), run | the motif needs `<n>` nails, above the limit of `<cap>` (run: the run needs `<n>` nails) |
| V4 `no_string_fits` | No string of the pattern fits the shape. Details: a hatching step with no line, a lattice with no edge inside, triangulation with fewer than 3 nails, an outline cycle with fewer than 2 nails. | Compute nails (motif), run (contour) | no string of the pattern fits the shape: `<detail>` |
| V5 `parameter_mismatch` | A run parameter differs from the stored motif. | Run | the motif was made with `<member>` = `<motif value>`, the run asks for `<run value>`: make a new motif in Compute nails |
| V5b `motif_of_other_pattern` | The layout is the motif of another pattern (FR-019 a). | Run | the layout is the motif of `<p>`, not of `<q>` |
| V6 `start_nail_missing` | The start nail is not a nail of the layout. | Run | start nail `<i>` is not a nail of the layout |
Detail texts for V4:

- `no line of hatching crosses the shape at this step`
- `no lattice edge lies inside the shape`
- `triangulation needs at least 3 nails, found <n>`
- `an outline has fewer than 2 nails`

Order of checks: the parameter checks (range, decimals, foreign member, unknown token) run first. Then V1 to V4 at Compute nails. Then at the run: the engine (`gpu_engine`), the picture, the pattern token, V5, V5b, V6, and V4 for contour layouts.

## 4. Invariants

- Every string joins two different nails of the layout or of the added nails (FR-002).
- Every string lies inside the shape or on its outline (FR-003).
- `from` of step n+1 equals `to` of step n (FR-009, SC-002).
- A `duplicated` step repeats an earlier `pattern` string, and no other step repeats it (R-09).
- The layout file is unchanged by a run (FR-019 b).
- Equal inputs give equal sequences (FR-015).
