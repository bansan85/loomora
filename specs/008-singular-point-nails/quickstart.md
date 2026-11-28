# Quickstart: validation of spec 008

Run these when the owner orders the tests. Nothing here is run during planning.

## Prerequisites

- The branch `008-singular-point-nails` checked out in its worktree; `docs/implementation` checked out (ADR and schema).
- Build directory under `$HOME` (WSL) for Linux, as in the project rules.

## 1. Tests written first (constitution IV)

- `core/tests/placement/test_singular.cpp`: fixtures built in code (no image file):
  - Solid shapes, black square: one nail on each of the 4 corners; none on the sides (spec US1.1).
  - Solid shapes, five-point star: one nail on each of the 5 tips (US1.2).
  - Solid shapes, T shape: one nail on each of its 8 outline corners (2 concave, 6 convex) (US1.3, research R2).
  - Solid shapes, black cloud: smooth closed outline made of several bumps, no sharp corner, built in code: nails on the bumps, 40 requested (US1.4).
  - Solid shapes, black cat: silhouette with sharp ear tips and a rounded body, built in code: one nail on each ear tip, the rest on the outline (US1.5).
  - Solid shapes, fill: 40 nails requested on the black cloud: the nails beyond the singular points are spread along the whole outline, equal arc spacing, minimum distance kept (FR-007a, research R9).
  - Photograph, bright rectangle on dark background: nails on its 4 corners, none on the flat background (US2.1).
  - Photograph, disc: no corner, reason `no_singular` (R8).
  - Flat picture: 0 nails, reason `no_singular` (SC-004).
  - Exclusion zone containing singular points: none inside it (US3.1).
  - Singular points outside the layout: not used, not moved, reason `outside_zone` (US3.2).
  - Same inputs twice: identical nails (SC-005).
- `core/tests/placement/test_edges.cpp`: the equal-mass test (SC-007) is replaced by the Photograph tests above.
- `core/tests/placement/test_params.cpp`: `targets` ignored on reading; zones per placement (R6 table).
- `core/tests/placement/test_mesh*.cpp`: nodes on the outer and exclusion contours are kept (R7).
- `core/tests/jobs/test_jobs.cpp`: a file with `targets` opens; the member is not written back.

## 2. Generators and vectors

- Regenerate `core/tests/format/field_matrix.json` with `tools/gen_field_matrix.py`; remove `targets` from `tools/gen_placement_vectors.py`, `tools/gen_ui_scenarios.py`, `tools/check_loomora.py`.

## 3. Global check (when ordered)

```text
python tools/verify.py --changed
```

Expected: build, format, vectors, ui-project, ui-logic and field-matrix pass; the new singular tests pass.

## 4. Measurement (no gate)

Time one Solid shapes run and one Photograph run on a reference picture at the placement's raster size. Record the times in the verdict notes; no evidence file.

## 5. UI

The WinUI 3 Compute nails page has no check box; the label of the mesh reads "In a structured mesh". Checked by hand on the page, with the result written in the verdict notes.
