# Data Model: Nails at the singular points of the picture

## Singular point (transient, not stored)

- `x_um`, `y_um`: integer micrometres in the frame convention (as `PlacedNail`).
- `strength`: integer, larger is stronger (R2 `-dot` sharpness, or R3 response).
- `source`: `outline_corner` or `outline_extremum` (Solid shapes), `edge_corner` (Photograph).
- Produced per run, ranked, and dropped after selection (R4). Not in the project file.

## Outline fill nails (transient, not stored)

- Solid shapes and Photographs (FR-007a, R9): the nails added along the outline of the shape, on the part inside the layout, when singular points are fewer than the requested count. For a Photograph the outline comes from the black-and-white threshold (R10).
- `source`: `outline_fill`. Kind as their zone (R5). Not in the project file.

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
- Added inside `edge`: `black_white_threshold` (integer 0 to 255). Required when written: the singular-point placement always writes it; when absent (older file), the Otsu default of the picture is used. Used only for Photographs, ignored for Solid shapes. Default: the Otsu value computed by the core (R10); editable in the UI.
- Unchanged: `placement`, `picture` (id), the other members of `edge`, `density`, `mesh`, `count`, `seed`, `computed_name`, `composition`.
- See [contracts/compute-json.md](contracts/compute-json.md).

## Report reasons (changed)

Added: `no_singular`. Existing: `no_room`, `min_distance`, `no_edge`, `no_detail`, `no_zone`, `outside_zone`. The report gives the two counts of FR-009: nails on singular points and nails on the outline (FR-007a).
