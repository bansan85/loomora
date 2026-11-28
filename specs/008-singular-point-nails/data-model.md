# Data Model: Nails at the singular points of the picture

## Singular point (transient, not stored)

- `x_um`, `y_um`: integer micrometres in the frame convention (as `PlacedNail`).
- `strength`: integer, larger is stronger (R2 turn strength, or R3 response).
- `source`: `outline_corner` (Solid shapes) or `edge_corner` (Photograph).
- Produced per run, ranked, and dropped after selection (R4). Not in the project file.

## Zones per placement (derived, not stored)

| Placement | `outer` | `exclusions` | `interior` |
|-----------|---------|--------------|------------|
| `outline` | yes | yes | no |
| `edge` (singular points) | yes | yes | yes |
| `density` | yes | yes | yes |
| `mesh` | yes | yes | yes |

- Set in `Params` from the placement (R6). No check box, no stored value.
- Rule for all: a nail is never inside an exclusion zone.

## Nail kinds (unchanged)

`boundary` (outer contour), `exclusion_boundary` (contour of an exclusion zone), `interior` (inside the support).

## compute_nails (stored, changed)

- Removed: `targets` (its three required booleans).
- Unchanged: `placement`, `picture` (id), `edge`, `density`, `mesh`, `count`, `seed`, `computed_name`, `composition`.
- See [contracts/compute-json.md](contracts/compute-json.md).

## Report reasons (changed)

Added: `no_singular`. Existing: `no_room`, `min_distance`, `no_edge`, `no_detail`, `no_zone`, `outside_zone`.
