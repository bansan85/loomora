# Research: Nails at the singular points of the picture

## R1 - Which picture type drives the detection

- **Decision**: the type the application already detects (`solid_shapes` or `photograph`, `loomora_image_detect`). Nothing new is asked of the person.
- **Rationale**: the type is already stored and validated; spec Assumptions.
- **Alternatives**: a user choice of the mode (rejected: the spec says the person chooses nothing new).

## R2 - Solid shapes: corners of the outlines

- **Decision**:
  1. Build the ink mask by a threshold at the Otsu value of the 8-bit luminance histogram (integer histogram, deterministic).
  2. Trace the outer and inner boundaries of the mask.
  3. For each boundary point *i*, take the arms `a = p[i] - p[i-k]` and `b = p[i+k] - p[i]` with k = 4 pixels (raster resolution). The point is a corner when the turn angle between a and b is more than 30 degrees. Integer test: the turn is at most 30 degrees when `dot >= 0 and 4*dot^2 >= 3*|a|^2*|b|^2`; a corner is the negation.
  4. Strength = `|cross(a, b)|` (integer). Corners are local maxima of the strength over a window of k pixels.
  5. A corner is a concave corner (junction, or inner corner of a T) or a convex corner (free end, tip, corner of a square). Both are kept.
- **Rationale**: a filled square has one corner per vertex; a star has one corner per tip; a T has its junction as two concave corners and its ends as convex corners. The test uses only integers, so the output is the same on every platform.
- **Alternatives**:
  - Skeleton endpoints and junctions: rejected. The medial axis of a filled square has a junction at its centre, which would put an interior nail and break User Story 1.
  - Curvature with floating point: rejected. Breaks the determinism rule (fp_mode).
- **Known limit**: round-ended stroke tips have no sharp corner and are not detected. Spec FR-002 names "free ends of thin strokes"; this plan realises them as outline corners. To confirm with the owner.

## R3 - Photograph: corners of the edge map

- **Decision**:
  1. Edge map of the chosen detector (Canny with its thresholds, or Sobel), from `edges.hpp` (`edge_map`). Candidates are the pixels where the edge map is set.
  2. Gradients of the blurred picture (`gaussian_blur`, `sobel_gradients`, the existing integer pipeline).
  3. Structure tensor summed over a 5x5 window: `Sxx`, `Syy`, `Sxy` (integers, 64-bit).
  4. Response `R = 25*det - trace^2` with `det = Sxx*Syy - Sxy^2`, `trace = Sxx + Syy`. This is Harris with k = 1/25, in integers.
  5. Non-maximum suppression over a 5x5 window; keep candidates with R above a floor (its value is fixed by the reference pictures in the tests).
  6. Strength = R.
- **Rationale**: corners and crossings of edges are exactly the points where the structure tensor has two strong directions. Restricting them to the edge map keeps the detector choice meaningful (spec FR-002, FR-011).
- **Alternatives**: float Harris (rejected: determinism); corners of the raw picture without the edge map (rejected: the detector setting would not apply).

## R4 - Selection and minimum distance

- **Decision**: sort the candidates by strength, largest first, ties by position (y, then x). Walk the list and keep a candidate when its squared distance to every kept nail is at least the square of the layout minimum distance (integer micrometres). Stop at the requested count.
- **Rationale**: greedy strongest-first gives FR-006 and FR-007 directly; the result depends only on the picture, the layout and the count (FR-008).
- **Alternatives**: random sampling of candidates (rejected: needs the seed).

## R5 - Zones and kinds of the nails

- **Decision**: a candidate is kept when it lies inside the outer polygon or on it, and not inside an exclusion polygon (on its contour is allowed). The kind is `boundary` when it lies within half a raster pixel of the outer contour, `exclusion_boundary` when within that of an exclusion contour, `interior` otherwise. The position is not moved.
- **Rationale**: spec FR-004, FR-005 and Assumptions ("never moved onto the outline").
- **Alternatives**: snapping to the nearest contour (rejected by the spec).

## R6 - Zones of each placement, the targets member

- **Decision**: one function gives the zones of a placement (table in spec FR-012): outline = outer and exclusions; edge, density, mesh = outer, exclusions and interior. `Params.targets` is filled from that function. The stored `targets` member is no longer read nor written. `complete_compute_nails` writes no targets.
- **Rationale**: "what is stored is what is used" (ADR 0028) still holds, because nothing is stored any more. The UI cannot choose a zone any more.
- **Alternatives**: keep the stored member and ignore it (rejected: a dead field in the format).

## R7 - Mesh and contours

- **Decision**: the mesh structure keeps the candidate nodes on the outer and exclusion contours, under the same spacing rule as the interior nodes. The nodes are kept when they are inside the support or on its contours, and outside the exclusion interiors.
- **Rationale**: spec FR-012, owner's clarification 2026-11-28.
- **Alternatives**: none; the mesh code already tests the zone per node.

## R8 - Report reason for no candidate

- **Decision**: a new reason `no_singular` ("no singular point found") in the report (`placement.cpp`, next to `no_edge`). The enum value is appended at the end.
- **Rationale**: the existing `no_edge` names the old method. The report is text, so the addition does not change the ABI.
- **Alternatives**: reuse `no_edge` with a new text (rejected: confusing across versions).
