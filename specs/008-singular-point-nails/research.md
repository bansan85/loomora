# Research: Nails at the singular points of the picture

## R1 - Which picture type drives the detection

- **Decision**: the type the application already detects (`solid_shapes` or `photograph`, `loomora_image_detect`). Nothing new is asked of the person.
- **Rationale**: the type is already stored and validated; spec Assumptions.
- **Alternatives**: a user choice of the mode (rejected: the spec says the person chooses nothing new).

## R2 - Solid shapes: corners and curvature extrema of the outlines

- **Decision**: the ink mask is a threshold at the Otsu value of the 8-bit luminance histogram (integer histogram). Sharp corners: turn above 30 degrees over arms of 4 pixels, `a = p[i] - p[i-k]`, `b = p[i+k] - p[i]`; the turn is at most 30 degrees when `dot >= 0 and 4*dot^2 >= 3*|a|^2*|b|^2`, and a corner is the negation. Curvature extrema: trace the outer and inner outlines of the ink mask, resample them at a fixed arc step, compute an integer turning measure at each sample over arms of m samples, and keep local maxima above a named floor (in singular.hpp).
- **Rationale**: a cloud has no sharp corner; extrema give its bumps; rounded tips are extrema, so the earlier known limit disappears. The test uses only integers, so the output is the same on every platform.
- **Alternatives**: sharp corners only (rejected: fails the cloud); float curvature (rejected: determinism).
- **Smoothing scale and floor**: defaults, checked on the cloud and cat fixtures.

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

- **Decision**: sort the candidates by strength, largest first, ties by position (y, then x). Walk the list and keep a candidate when its squared distance to every kept nail is at least the square of the layout minimum distance (integer micrometres). Stop at the requested count. The selection runs first on the singular points; the outline fill (R9) runs after it, on the remaining count.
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

## R9 - Outline fill of the remaining nails

- **Decision**: the remaining nails (requested count minus the singular-point nails) are distributed over the outline between the chosen singular points, by equal arc length, with `allocate_by_length` and `place_on_contour` (outline.hpp). The minimum distance applies; the report counts the fill nails apart (FR-007a).
- **Rationale**: the owner's answer A (2026-11-28): the string must draw the whole outline, including a cloud with no sharp corner. The two helpers already implement the outline placement rule of spec 005.
- **Alternatives**: stop at the singular points (rejected by owner answer A); density weighted fill (rejected: needs a new method).
