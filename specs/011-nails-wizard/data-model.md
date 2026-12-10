# Data Model: Nails wizard (zones, compositions and fills)

**Date**: 2026-12-10 | **Spec**: [spec.md](spec.md) | **Rules**: [ADR 0044](../../docs/implementation/adr/0044-nail-sets-zone-and-composition.md)

The model reuses the entries of the `.loomora` format (spec 002). Only the rules change. No entry is added.

## Zone (entry of `layouts`)

Meaning: a shape on one support, the place of its nails, and its nails when the fill reads only the zone.

| Field | Type | Rule |
|---|---|---|
| `id`, `name`, `frame` | as today | `name` unique among the zones of the same support (existing rule). |
| `shape` | object (rectangle, circle, or file shape) | Existing shape members. |
| `offset_mm` | `[x, y]` | Existing offset (ADR 0038). Applied to every composition that uses the zone. |
| `min_distance_mm` | number | Greater than 0 and at most 1000 (ADR 0033 point 5). |
| `max_nails` | integer 1 to 100000, optional | Existing member (count). |
| `nails` | list in `nails.json` | **Zone-only nails only** (ADR 0044). Written when a zone-only fill is generated, or imported from a file. Empty for a zone that has no zone-only fill. |
| `nail_count` | integer | Equals the number of nails in `nails.json` (existing rule). |

**Validation**: a zone used by at least one composition cannot be deleted (FR-016). The refusal names the compositions.

## Composition (entry of `compositions` in `compute.json`)

Meaning: a zone, at most one picture with its adjustments, an offset and the settings of one fill.

| Field | Type | Rule |
|---|---|---|
| `id` | integer | Existing. |
| `layout` | id of a zone | Required. Must be a zone of the same frame (FR-015). |
| `image` | id of a picture, optional | Required when the fill reads the picture (FR-007). Absent for no picture. |
| `adjustments` | object | Existing picture adjustments (brightness, contrast, and others of spec 007). |
| `offset_mm` | `[x, y]` | Existing composition offset. |

**Validation**: a composition whose picture type does not allow its fill is refused (table in `contracts/nails-format.md`). A composition whose zone or picture is missing is kept and reported as incomplete (ADR 0035 point 3, unchanged).

## Fill settings (object `compute_nails` in `compute.json`)

Meaning: the fill of one composition and its parameters. Stored with the composition.

| Field | Type | Rule |
|---|---|---|
| `composition` | id | Required for a picture-dependent fill (ADR 0044). Optional for a zone-only fill, which uses the zone nails. |
| `placement` | token | One of `outline`, `motif`, `edge`, `density`, `mesh`. The grid fill is `mesh` with `contours` false (zone only), and `mesh` with `contours` true is the grid following the contours (ADR 0033 point 6). |
| `count` | integer 5 to 100000 | Requested number of nails (ADR 0033 point 1). |
| `seed` | 16 hexadecimal digits | Set once, not shown (FR-012, ADR 0033 point 2). |
| `min_distance_mm`, `diameter_mm` | numbers | As today. |
| parameter objects (`edge`, `density`, `mesh`, `motif`) | as today | Only the object of the chosen placement (ADR 0025 point 6). |
| `nails` | **not allowed** for a picture-dependent placement | The nails are computed when needed (ADR 0044). |

**Validation**: a picture-dependent placement without `composition` is refused (`jobs.cpp`). A `nails` member on a picture-dependent placement is refused, so a file cannot hold nails that are not reproducible.

## Picture (entry of `images`, existing)

Meaning: the picture of the Images page, with its type (`photograph` or `solid_shapes`, ADR 0025 `adjustments.type`).

Not changed by this spec. Its type limits the fills (table in `contracts/nails-format.md`).

## State transitions

None stored. The page holds the step of the wizard and the draft values until Save. Save writes the zone when it is new or changed, the composition and the fill settings. Generate computes the nails and reports them. Only a zone-only fill writes nails (to its zone).
