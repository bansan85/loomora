# Contract: Vector Run (Path Request, Result, Refusals)

**Status**: Proposed. Parameters and ranges are in data-model.md section 2. Refusal texts and codes are in data-model.md section 3. This contract links to them and does not repeat them. Field names of the photographic request that the notes do not give are marked "proposed", and the page values keep their photographic names.

## 1. Path Request, Mode `vector`

Example with a polygonal motif. The values are examples.

```json
{
  "mode": "vector",
  "engine": "cpu",
  "fill_pattern": "polygonal_patterns",
  "polygonal_patterns": { "shape": "squares", "cell_size_mm": 10 },
  "pairing": "greedy_local",
  "line_count": 2000,
  "max_length_m": 500,
  "error_threshold_pct": 1,
  "transparency": 50,
  "resolution": "<resolution token as the page stores it>",
  "start_nail": 0,
  "spool": "<spool as the page stores it>"
}
```

Rules:

- `mode` `vector` selects this contract. The photographic mode keeps its own token.
- `engine` is `auto`, `cpu` or `gpu`. These tokens are proposed. The spec gives the choices only.
  - `auto` and `cpu` run on the CPU.
  - `gpu` is refused with code `gpu_engine`, text "vector runs on the CPU only" (FR-014).
- `fill_pattern` is one of the four vector patterns (data-model.md E-1). Its object holds only its own members (section 2 of data-model.md).
- `pairing` applies to triangulation and polygonal patterns only. The other patterns refuse it with `foreign_member`. Its values are `greedy_local` (default) and `exact`. `exact` uses LEMON (O-7).
- The page values are the photographic ones (spec 006 FR-004): `line_count`, `max_length_m`, `error_threshold_pct`, `transparency`, `resolution`, the start nail, the spool.

## 2. Matching the Layout (FR-019)

| Layout | Request | Result |
|---|---|---|
| Motif of pattern P, with parameters Q | Pattern P, parameters equal to Q | Run. Nails are the layout's. |
| Motif of pattern P, with parameters Q | Another pattern, or other parameters | Refused: `motif_of_other_pattern` (other pattern) or `parameter_mismatch` (other parameter, naming it). |
| Contour layout (no motif) | Any vector pattern | Run. The run adds the nails its pattern needs, for every pattern except the Eulerian path, and keeps the layout's nails (O-5, option A). Added nails stored in the result. |
| Contour layout | Start nail not in the layout | Refused: `start_nail_missing`. |

A motif layout accepts only its own pattern and parameters, as the owner decided on 2026-12-06.

## 3. Result Members

These members are added to the vector result of the format. The version stays 1.0 (owner decision).

```json
"result": {
  "mode": "vector",
  "stop_reason": 6,
  "line_count": 412,
  "string_length_m": 123.4,
  "residual_error_pct": 0.8,
  "duplicated_strings": 0,
  "added_strings": 3,
  "left_out_strings": 0,
  "added_nails": [ { "index": 250, "x_um": 12000, "y_um": 4000 } ],
  "steps": [
    { "index": 0, "from": 0, "to": 17, "kind": "pattern", "winding": "<winding as spec 006 FR-003 defines it>", "spool": "<spool as the page stores it>" }
  ]
}
```

| Member | Rule |
|---|---|
| `stop_reason` | Integer from the enumeration of data-model.md E-10. |
| `line_count` | Strings drawn, of every kind (R-12, FR-016). |
| `string_length_m` | Total length of the strings drawn (FR-016). |
| `residual_error_pct` | FR-011. |
| `duplicated_strings` | Count of second draws (FR-009), reported for both `pairing` values. `0` when none. |
| `added_strings` | Count of joining strings (O-6). `0` when none. |
| `left_out_strings` | Count of pattern strings left out for a missing end nail (FR-008). `0` when none. |
| `added_nails` | List of E-8 entries. Empty list when the run added nothing. |

The sequence of steps follows the same storage as a photographic result (FR-010, spec 006 FR-008 and FR-009). Each step carries `from`, `to`, `winding`, `spool` and `kind`, as data-model.md E-6 defines.

## 4. Stop Reasons

The enumeration is in data-model.md E-10. A vector run returns 1, 2, 3, 5 or 6. The value 4 `no_improvement` is not returned by a vector run (C-7). After each string, the checks run in this order: user Stop (5), pattern complete (6), error threshold (3), line limit (1), length limit (2).

Stop (code 5) takes effect within one second. It keeps exactly the strings drawn when it took effect (SC-005).

## 5. Refusals

Each refusal is a response with a `status` of `refused`, a `code` and a `reason`, as in contracts/motif-layout.md section 3. The texts are in data-model.md section 3.

| Code | When |
|---|---|
| `gpu_engine` | Engine GPU for a vector request. |
| `not_solid_shapes` | The picture is a photograph. |
| `no_solid_shape` | The layout has no outline inside it. |
| `no_nail_in_shape` | No nail of the layout lies in the shape. |
| `pattern_not_vector` | `fill_pattern` is `none`. |
| `parameter_out_of_range` | A value is outside its range. |
| `too_many_decimals` | A value has more than 3 decimals. |
| `foreign_member` | A member of another pattern, or an unknown member. |
| `unknown_token` | A token is not in its list: `pairing`, `shape`, or a `fill_pattern` outside the five tokens of ADR 0025. Reason: `<member>` value `<value>` is not one of `<list>`. |
| `parameter_mismatch` | V5: a run parameter differs from the motif. The reason names the parameter. |
| `motif_of_other_pattern` | V5b: the layout is the motif of another pattern. |
| `start_nail_missing` | V6: the start nail is not a nail of the layout. |
| `step_below_string_diameter` | V1 at the run. |
| `nail_cap_exceeded` | V3 at the run (layout nails plus added nails). |
| `no_string_fits` | V4, with its detail. |
SC-006 requires every refused vector request to give one of the reasons of FR-013 or FR-014.

## 6. Determinism

- The same project and parameters give the same sequence (FR-015). The test compares the steps, not a rendering.
- A contour layout gives the same added nails each time, so a stored result can be replayed (spec Assumptions).
