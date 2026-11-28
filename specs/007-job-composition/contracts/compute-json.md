# Contract: compute.json, composition members (spec 007, D2 to D5)

**Scope**: additive members of the official entry `compute.json` (ADR 0029). The format version does not change (`version` stays 1). A reader that does not know these members ignores them and keeps them on rewrite (§9.1, minor rule). The official schema is updated in the `docs/implementation` submodule after the owner's approval of ADR 0035.

## Top-level members (new, all optional)

| Member | Type | Meaning |
|---|---|---|
| `compositions` | object, keys decimal ids | The compositions of the project (data-model.md). |
| `next_composition_id` | integer, 1 to 4294967296 (2^32) | The next identifier; never decreases. 32 and 64-bit compatible, the highest value usable on 32-bit platforms, as ADR 0030 next_id. Required when `compositions` is present. |

## Example (one composition, complete)

```json
{
  "version": 1,
  "next_composition_id": 2,
  "compositions": {
    "1": {
      "name": "Portrait, circle 200",
      "frame": 3,
      "layout": 5,
      "offset": { "x": 0.0, "y": 0.0 },
      "image": 7,
      "geometry": {
        "rotation": 90.0,
        "flip_horizontal": false,
        "flip_vertical": false,
        "zoom": 120.0,
        "pan": { "x": 0.05, "y": -0.02 },
        "crop": { "left": 0.1, "top": 0.1, "width": 0.8, "height": 0.8 },
        "fit": "circular",
        "centring": "subject"
      },
      "adjustments": {
        "brightness": 10, "contrast": 0, "gamma": 1.0, "blur": 0,
        "grayscale": true, "invert": false, "invert_mode": "auto"
      }
    }
  }
}
```

## Members added to existing objects

- `compute_nails.composition` (id, optional); `frame`, `layout`, `image` derived from it.
- `compute_path.composition` (id, optional); `frame`, `layout`, `image` derived from it.
- `result.json` (not `compute.json`): `composition` snapshot, as in data-model.md.

## Warnings and errors

| Code | Level | When |
|---|---|---|
| `jobs.composition_incomplete` | warning | A referenced support, layout or image is missing; the composition is kept. |
| `jobs.*` (existing style) | error, `LOOMORA_ERR_INVALID_ITEM` | A value out of range, a token outside its list, a missing required member, a reference of the wrong kind. The message starts with the field name. |

## Compatibility checks (tests)

- A file written with compositions opens in the reader of the previous build without error, and the compositions are still in the file after a save by that reader (`core/tests/format/test_version_skew.cpp`).
- A file without compositions is byte-identical after a round trip (`run_vectors`).
