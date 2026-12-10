# Contract: Nails in the `.loomora` format

**Scope**: the rules of the file that ADR 0044 changes. The shape of every entry stays as spec 002 defines it, except the members named here.

**Format version**: 1.0, unchanged. Files that break a rule below fail validation. No conversion is provided.

## 1. Where each fill stores its nails

| Fill (`placement`) | Reads the picture | Nails stored in | `compute_nails` member `composition` | `compute_nails` member `nails` |
|---|---|---|---|---|
| `outline` | no | the zone (`layouts`) | optional | not allowed |
| `grid` (mesh without contours) | no | the zone | optional | not allowed |
| file import (CSV, TSV, JSON, SVG, DXF) | no | the zone | not applicable | not applicable |
| `edge` | yes (tones, black and white threshold for a photograph) | not stored | **required** | not allowed |
| `density` | yes (tones) | not stored | **required** | not allowed |
| `mesh` with `contours` true | yes (geometry of solid shapes) | not stored | **required** | not allowed |
| `motif` | yes (geometry of solid shapes) | not stored | **required** | not allowed |

`mesh` with `contours` false is zone only (ADR 0033 point 6 keeps its meaning).

## 2. Picture type against fill

| Picture (`adjustments.type`) | Allowed fills |
|---|---|
| `photograph` | `outline`, `grid`, `edge`, `density` |
| `solid_shapes` | `outline`, `grid`, `edge`, `density`, `mesh` with contours, `motif` |
| no picture | `outline`, `grid` |

A composition that asks for a fill outside its row is refused with the code `jobs.fill_not_allowed` and the reason "the picture is not solid shapes" or "a fill needs a picture", as the case requires. The refusal is produced by the core, read by the page (FR-007, FR-019).

## 3. Members changed

| Schema | Member | Change |
|---|---|---|
| `layout.schema.json` | `nails` (list of nails) | Documented as zone-only nails. Dependent placements never write it. |
| `compute.schema.json`, object `compute_nails` | `composition` | Required when `placement` is one of `edge`, `density`, `motif`, or `mesh` with `contours` true. |
| `compute.schema.json`, object `compute_nails` | `nails` | Not allowed for those placements. |

Both schemas are in `docs/implementation/specs/002-loomora-file-format/contracts/schemas/` (submodule). Their change goes on a docs branch with this contract as the reference (constitution VIII).

## 4. Validation codes

| Code | When |
|---|---|
| `jobs.composition_required` | A picture-dependent placement has no `composition`. |
| `jobs.nails_not_allowed` | A `nails` member is present on a picture-dependent placement. |
| `jobs.fill_not_allowed` | The fill is not allowed for the picture type of its composition (section 2). |
| `jobs.zone_in_use` | A zone is deleted while a composition uses it (FR-016). |

The codes follow the existing `jobs.*` naming of `jobs.composition_incomplete` (ADR 0035 point 3). The codes are reported in the validation report, not in a new error enum.

## 5. What a reader must not assume

- A layout's `nails` for a picture-dependent placement are not the nails of the composition. They can be stale from an old file (ADR 0044, point 6). A reader ignores them for those fills.
- The nails of a picture-dependent composition are the output of the placement run with the composition's picture, the zone offset, settings and seed (ADR 0034).
