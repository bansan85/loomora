# Data model: Nails page interface (spec 012)

Phase 1 output. The entities come from spec.md (Key Entities). The file members come from spec 002 (`compute.schema.json`, `frame.schema.json`) and from ADR 0044. This feature adds no stored member, except the composition name rule of R6 (research.md).

## Nailing area

A nailing area is the area that receives the nails of a fill. It belongs to one support. Its outline comes from the shape module.

| Field | Source in the file | UI control | Rule |
|---|---|---|---|
| shape | `shape` token in the shape params (research R1) | Nailing area dropdown (Nailing area tab), eleven thumbnails | One of: circle, ellipse, rectangle, square, regular_polygon, heart, drop, star, clover, crescent, free |
| size | the shape params (`width_mm`, `height_mm`, or the diameter or side of the square and the circle) | Diameter, Side, Width and Height, or one Diameter for the shapes that take the shorter side, by shape (FR-008) | Core ranges (`kMinSizeMm` to `kMaxSizeMm` in `core/src/shape/shape.hpp`) |
| details | the shape params of the shape (`sides`, `points`, `inner_percent`, `petals`, `petal_width_percent`, `crescent_percent`, `offset_percent`, `corner_percent`, `exponent`) | The fields of the Supports page for the chosen shape (FR-008a) | `ShapeFieldRules` (the ranges of the shape panel) |
| offset x, y | nailing area offset (spec 011, ADR 0038) | Nailing area x (mm), Nailing area y (mm) | Core range (`kMaxOffsetMm`) |
| minimum distance | fill settings (spec 011, FR-012) | Options section of the Nailing area tab | Core range of the placement |
| name | the computed name of the nailing area (`computed_name`) | not shown | Unique in the project (research R6) |
| nails | the nailing area, for a nailing-area-only fill (outline, grid) | not shown | Stored only for nailing-area-only fills (spec 011, FR-008) |

**Stored nailing area**: a nailing area already saved on the support. The Nailing area tab reads it and does not edit it (spec FR-010). The shared count is computed from the compositions that refer to the nailing area, and it is not stored.

**New nailing area**: the nailing area drawn by the current composition. It is saved with the composition when the composition is saved.

## Composition

A composition is one nail set: a name, a nailing area, at most one image with its edits, and the settings of one fill.

| Field | Source in the file (`compute.schema.json`, `compositions`) | UI control | Rule |
|---|---|---|---|
| name | `name` | Name field on Source (spec FR-022) | Required before Generate (FR-023). At most 256 characters. Unique in the project (R6). |
| frame | `frame` | Support dropdown | The support of the project |
| layout | `layout` | Nailing area dropdown | The new nailing area, or a stored nailing area of the support |
| image | `image` | Image dropdown | None (no member), or an imported image |
| rotation | `geometry.rotation` | Rotation slider | -180 to 180 degrees (FR-011) |
| flip horizontal, vertical | `geometry.flip_horizontal`, `geometry.flip_vertical` | Mirror toggles | Boolean |
| size | `geometry.zoom` (to confirm, research R9) | Size slider | 10 to 300 percent, default 100 |
| image x, y | `geometry.pan` | Image x (mm), Image y (mm) | Millimetres from the centre of the crop frame |
| brightness | `adjustments.brightness` | Brightness slider | -100 to 100, default 0 |
| contrast | `adjustments.contrast` | Contrast slider | -100 to 100, default 0 |
| gamma | `adjustments.gamma` | Gamma slider | 0.1 to 3, default 1 |
| blur | `adjustments.blur` | Blur slider | 0 to 100, default 0 |
| threshold | `adjustments.threshold` | Threshold slider | 0 to 255, off until the slider is moved |
| grayscale, invert | `adjustments.grayscale`, `adjustments.invert` | Checkboxes | Boolean |
| invert mode | `adjustments.invert_mode` | none | Keeps the default (R7) |
| fill | `fill` (`placement`, `count`, `seed`, and the parameters of the placement) | Fill dropdown and its sub-options | The rule of spec 011, FR-006 to FR-012 |

**State transitions** of a composition in the editor:

- **New**: opened from the + button. The name is pre-filled with a name that no other composition uses.
- **Edited**: any value changed. The report of the last Generate is cleared, and the stage stops showing its nails (FR-023).
- **Generated**: Generate succeeded. Its run saved the composition first, which needs a name that is not empty and unique (FR-023).
- **Saved**: the composition is in the project. Rename and Delete are available on the Nailing area tab (FR-024).
- **Deleted**: removed from the list. The nailing area is kept (spec 011, FR-016 covers the nailing area rule).

## Image

An imported image. The UI reads its name and its type from the Images page. The Nails page does not edit it (spec FR-006).

| Field | Use on this page |
|---|---|
| name | Image dropdown label |
| type (`photograph` or `solid_shapes`) | Sub line of the dropdown, and the fills that the image allows (spec 011, FR-007) |
| thumbnail | Dropdown thumbnail (research R3) |

## Fill settings

The fill settings are part of the composition. They are shown per fill (FR-020):

- density method: blue noise, Voronoi halftoning, Poisson disk sampling.
- motif pattern and motif step.
- grid spacing, for the grid and the mesh with contours.

Each fill adds only its own parameters. Other parameters keep their stored value.

## Validation summary

- A composition is saved only when its name is not empty and not used by another composition of the project (FR-023, R6).
- A fill that the image does not allow is refused by the core with `jobs.fill_not_allowed` (spec 011, contract `nails-format.md`, section 2). The UI disables that fill before the core is asked.
- Each numeric control shows the range that the core gives. The UI does not hold its own range rule except for the slider ranges of the design.
