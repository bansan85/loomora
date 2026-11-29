# Feature Specification: Nails at the singular points of the picture

**Feature Branch**: `008-singular-point-nails` (merged into master at 13315aa)

**Created**: 2026-11-28

**Status**: Draft

**Scope**: The placement "Along the singular points of the image" of the Compute nails page, in the core shared by every UI; and the removal of the target zone options of the Compute nails page, for every placement (FR-012). The other placements keep their nail method.

**Input**: User description: "Along the strong edges of the image must not put the nails on the border of the nail layout. It must run an image processing that detects the singular points of the picture and places the nails on them, either on the contour of the nail layout or inside it. The purpose of the nails is to give the string a path to draw the picture. Pictures have two modes: Solid shapes (each shape has one single colour) and Photograph (grey levels or colour)."

## Clarifications

### Session 2026-11-29

- Q: Is a shape cut by the picture border filled? → A: Yes; the picture border is the continuation of the shape, so the outline is closed along the border (owner decision, 2026-11-29).

### Session 2026-11-28

- Q: Should the "Outer edge", "Inner edges (exclusion zones)" and "Interior" options stay on the Compute nails page? → A: No. They are removed. Each placement uses fixed zones, deduced from its type (FR-012).
- Q: Should the structured mesh placement also use the contours? → A: Yes. Its nodes on the outer contour and on the exclusion contours are kept, as well as the interior nodes (FR-012).
- Q: Must Solid shapes cover any 100 % opaque shape, smooth outlines included, and not only sharp corners? → A: Yes. Singular points are sharp corners and curvature extrema of the outline (FR-002).
- Q: When there are fewer singular points than requested nails, what happens? → A: The missing nails are spread along the shape outline between the singular points, by equal arc length, so the string draws the whole outline (FR-007a).
- Q: Which outline does the fill follow? → A: The outline of the shape, inside the layout (FR-007a).
- Q: Which side of the picture is the shape? → A: The colour covering the picture border is the background (FR-002b).
- Q: Does the fill apply to Photographs? → A: Yes, its outline comes from the picture converted to black and white at a threshold set in the UI (FR-007a, FR-002b).
- Q: What does the threshold do? → A: It only gives the fill outline for Photographs; default is the automatic threshold of the picture (computed by the core); stored in edge.black_white_threshold.
- Q: Label of the placement? → A: "Along the singular points of the image".
- Q: How is the sharpness of a corner ranked? → A: By the turn: the larger the turn, the sharper; the five tips of a star rank above its inner corners (FR-007, research R2).
- Q: Is the picture border an outline? → A: No. A uniform picture has no shape outline (Edge Cases).
- Q: Does a Photograph with no singular point still get outline nails? → A: Yes, when the picture has a shape outline (FR-007a); a uniform picture gets none (Edge Cases).

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Nails on the singular points of solid shapes (Priority: P1)

The person has a Solid shapes picture and a nail layout. Solid shapes can be any 100 % opaque shape (rectangle, star, T, black cloud, black cat). With "Along the singular points of the image", the nails go on the singular points of the shapes: the corners, the tips and the junctions where the shape outline turns sharply, and the bumps and rounded tips of its smooth parts. The string must be able to draw a cloud.

**Why this priority**: Solid shapes are the main use of the string drawing, and their singular points are what the string path must reach.

**Independent Test**: With a black square on a white picture inside the layout, generate four nails and check that one nail lies on each corner of the square. With a black cloud and 40 nails requested, check that the nails are spread along the whole shape outline.

**Acceptance Scenarios**:

1. **Given** a Solid shapes picture of a black square inside the nail layout, **When** the person generates 4 nails with "Along the singular points of the image", **Then** one nail lies at each of the four corners and none lies on the flat sides between them.
2. **Given** a Solid shapes picture of a five-point star, **When** the person generates 5 nails with the same placement, **Then** one nail lies on each of the five tips.
3. **Given** a Solid shapes picture of a T shape, **When** the person generates 8 nails with the same placement, **Then** one nail lies on each of its eight outline corners, the two concave corners at the junction included.
4. **Given** a Solid shapes picture of a black cloud (smooth outline, no sharp corner) inside the layout, **When** the person generates 40 nails with the same placement, **Then** the nails lie on its bumps and are spread along the whole shape outline: the spacing measure of SC-001 holds.
5. **Given** a Solid shapes picture of a black cat (sharp ear tips, rounded body) inside the layout, **When** the person generates nails with the same placement, **Then** one nail lies on each ear tip and the rest follow the shape outline.

---

### User Story 2 - Nails on the singular points of a photograph (Priority: P2)

The person has a Photograph (grey levels or colour). The nails go where the strong structure of the picture turns or crosses (corners and crossings of its edges), so detailed areas receive more nails than flat areas.

**Why this priority**: Photographs use the same placement; they come after the Solid shapes case, which is the core use.

**Independent Test**: With a grey photograph of a bright rectangle on a dark background, check that nails lie on the corners of the rectangle and that the flat dark background receives none.

**Acceptance Scenarios**:

1. **Given** a Photograph of a bright rectangle on a dark background inside the layout, **When** the person generates nails with the placement, **Then** nails lie on the corners of the rectangle and no nail lies on the flat background.
2. **Given** a Photograph with one detailed area and one flat area, **When** the person generates nails with the placement, **Then** the detailed area receives more nails than the flat area.
3. **Given** a Photograph with fewer edge corners than requested nails: a bright cloud on a dark background inside the layout, **When** the person generates nails with the placement and the default black-and-white threshold, **Then** the nails missing from the corners are spread by equal arc length along the outline of the cloud inside the layout.

---

### User Story 3 - Nails only inside the nail layout (Priority: P2)

A singular point outside the nail layout, or inside one of its exclusion zones, is never used for a nail. A nail may lie on the contour of the layout or inside it.

**Why this priority**: The nails must stay on the support; a nail outside it cannot be placed.

**Independent Test**: With a layout that has an exclusion zone, and a picture whose singular points fall in the zone and outside the layout, generate nails and check that none lies in the zone or outside the layout.

**Acceptance Scenarios**:

1. **Given** a layout with an exclusion zone and a picture whose singular points lie inside the zone, **When** the person generates nails with the placement, **Then** no nail lies inside the zone.
2. **Given** a picture whose singular points lie outside the layout, **When** the person generates nails with the placement, **Then** those points are not moved onto the contour of the layout, they are not used, and the report gives the reason outside zone.

---

### User Story 4 - Zones follow the placement (Priority: P2)

The person no longer chooses the zones on the Compute nails page: each placement uses the zones of its type (FR-012), and the stored computation holds no target zones (FR-013).

**Why this priority**: a zone chosen by hand could leave a nail outside the support; fixed zones keep every nail on the support.

**Independent Test**: Open the Compute nails page for each placement and check that no zone option is offered; open a project file that holds a `targets` member, save it, and check that the member is not written.

**Acceptance Scenarios**:

1. **Given** the Compute nails page, **When** the person chooses any of the four placements, **Then** no "Outer edge", "Inner edges (exclusion zones)" or "Interior" option is offered, and the zones used are those of the placement table of FR-012.
2. **Given** a project file that holds a `targets` member, **When** the person opens it and saves it, **Then** the file opens, the member is ignored, and it is not written at the save (FR-013).

---

### Edge Cases

- A uniform picture (no shape outline) gives no nail from this placement: the report gives the reason no singular point found, and the application does not fill the gap with random nails. A picture with an outline but no singular point (a Photograph with no corner) gets its nails from the outline fill (FR-007a).
- More singular points than requested nails: the strongest are kept (FR-007).
- Two singular points closer than the minimum distance of the layout: the weaker one is dropped, with the reason min distance (FR-006).
- A shape crossing the contour of the layout: only the part inside the layout is used.
- Fewer singular points than requested nails: the remaining nails are spread along the outline of the shape (FR-007a), for Solid shapes and Photographs. The report gives the number of nails on singular points and the number on the outline.
- The picture border is not an outline: a uniform picture has no shape outline and gives no nail from this placement (reason no singular point found).

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: "Along the singular points of the image" MUST place each nail on a singular point of the picture, except the outline nails of FR-007a. It MUST NOT place nails by edge mass along the contour of the layout.
- **FR-002**: The picture type MUST decide how the singular points are found:
  - **Solid shapes**: any 100 % opaque shape. Its singular points are the corners of its outline (convex and concave) where the shape outline turns by more than the corner angle (default 30 degrees, set by the plan), and the curvature extrema of its smooth parts (bumps, rounded tips). Holes are outlines too.
  - **Photograph**: the corners and crossings of the strong edges, found from the edge detector chosen on the page (Canny with its two thresholds, or Sobel).
- **FR-002b**: The background is the colour that covers the picture border; the shape is the other region. This applies to Solid shapes and to Photograph pictures after thresholding (FR-007a). Every other flat region is a shape; a picture with more than two flat colours is handled the same way.
- **FR-003**: The singular points MUST be found on the picture as adjusted in the project, and located in the nail layout the same way the picture is located there for the other picture-based placements.
- **FR-004**: A nail MUST lie inside the contour of the nail layout or on it. A nail MUST NOT lie inside an exclusion zone. A nail on the contour of an exclusion zone is allowed.
- **FR-005**: The singular points MUST be used wherever they lie in the layout: on its outer contour, on the contour of its exclusion zones, or inside it. The Compute nails page MUST NOT state that this placement stays on the outline.
- **FR-006**: Two kept nails MUST be at least the minimum distance of the layout apart. A candidate closer than that to a kept nail MUST be dropped, with the reason min distance; the stronger candidate is kept.
- **FR-007**: Candidates MUST be ranked by strength: for Solid shapes, sharp corners rank above curvature extrema; within each class, the larger the turn, the sharper (the tips of a star rank above its inner corners); for a Photograph, the strength of the edge. When there are more candidates than requested nails, the strongest are kept. Ties are broken by position.
- **FR-007a**: For Solid shapes and Photographs, when there are fewer singular points than requested nails, including none, the remaining nails MUST be spread along the outline of the shape, on the part inside the layout, between the singular points, by equal arc length, with the minimum distance of the layout (the outline placement rule). The shape outline is the outline of the shape in the picture, not the contour of the nail layout. For a Photograph it comes from the picture converted to black and white at `edge.black_white_threshold` (FR-011). The report counts these outline nails apart from the singular-point nails.
- **FR-008**: The placement MUST give the same nails for the same picture, layout and parameters. It does not use the seed.
- **FR-009**: The report MUST give the number of nails requested and the number placed, the number placed on singular points and the number placed on the shape outline (FR-007a), and, when fewer were placed, the reasons: no singular point found, outside zone, min distance, or no room.
- **FR-010**: The placement MUST keep its name in the saved parameters and its automation id `nails.placement-edges-radio`; its label is "Along the singular points of the image". The saved parameters gain one member, `edge.black_white_threshold` (integer 0 to 255), written for this placement; when absent (older file), the automatic threshold of the picture (computed by the core) is used. It is used only for Photographs (FR-011). No other member changes.
- **FR-011**: For Solid shapes, the edge detector, its thresholds and `edge.black_white_threshold` MUST NOT be used, because the outlines of flat shapes are exact. For a Photograph, the edge detector and its thresholds MUST be used for the singular points, and `edge.black_white_threshold` MUST be used for the fill outline (FR-007a).
- **FR-012**: The Compute nails page MUST NOT offer "Outer edge", "Inner edges (exclusion zones)" or "Interior" for any placement. The zones of each placement are fixed by its type:

| Placement | Outer contour | Exclusion contours | Interior |
|-----------|---------------|--------------------|----------|
| Evenly along the outline | yes | yes | no |
| Along the singular points of the image | yes | yes | yes |
| Denser where the image is darker | yes | yes | yes |
| In a structured mesh | yes | yes | yes |

A nail never lies inside an exclusion zone, whatever the placement.

- **FR-013**: The stored computation MUST NOT store the target zones. A project file that holds them still opens: they are ignored and not written at the next save.

### Key Entities

None new. The placement uses the picture, the nail layout with its contour and exclusion zones, and the parameters stored for the placement, with `edge.black_white_threshold` (FR-010).

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: On Solid shapes pictures of a square and of a five-point star, every corner and tip inside the layout receives a nail when the requested count allows it. On a black cloud with 40 nails requested, no stretch of outline longer than one fifth of its perimeter is left without a nail.
- **SC-002**: 0 nails placed by this placement lie outside the layout or inside an exclusion zone.
- **SC-003**: On a Photograph, every nail placed on a singular point lies within 2% of the larger side of the layout from an edge corner of the picture; outline fill nails (FR-007a) are excluded.
- **SC-004**: A uniform picture gives 0 nails and a report that names the reason, in every run.
- **SC-005**: Generating nails twice with the same inputs gives identical nails.
- **SC-006**: The Compute nails page shows 0 of the options "Outer edge", "Inner edges (exclusion zones)" and "Interior", for every placement.

## Assumptions

- The picture type is the one the application already detects (Solid shapes or Photograph). The person chooses nothing new.
- The numeric values (the 30-degree turn, the strength scales) are defaults. The plan sets them and checks them on reference pictures.
- Curvature extrema are found on the shape outline after smoothing; the smoothing scale and the extrema floor are defaults set by the plan and checked on the cloud and cat fixtures.
- Solid shapes use exact outlines, so the edge detector, its thresholds and the black-and-white threshold do not apply to them (FR-011). For a Photograph they apply, the threshold for the fill outline only.
- A singular point outside the layout is dropped, never moved onto the contour of the layout.
- Nails are added along the outline of the shape to reach the requested count when singular points are fewer, for Solid shapes and Photographs (FR-007a); this replaces the rule of spec 005 that no nail is added.
- The picture is used as placed in the composition of the job (spec 007), as the other picture-based placements do.
- The label was renamed to "Along the singular points of the image" (owner decision 4B). The automation id `nails.placement-edges-radio` does not change.
- The black-and-white threshold control (integer 0 to 255, editable) must exist in every UI, with the same texts and behaviour (parity); only the WinUI 3 page exists today. Its default is the automatic threshold of the picture (computed by the core); the UI does not compute it. Today no other UI has a Compute nails page; the parity rule applies to the threshold control when such a page exists.
- For the singular-point placement, this spec replaces spec 005 User Story 3, FR-009 and SC-007. For all placements, it replaces the zone rules of spec 005 (FR-011 on the mesh being inside the support only, FR-012 on "Interior", FR-017 on saved target zones, the "at least one zone" rule of its Edge Cases) and ADR 0028, point 1. The requirements document, §3.4 item 1, follows the same change when this spec is implemented.
- The zone table of FR-012 is confirmed by the owner (2026-11-28) for the mesh and density rows; the other rows are deduced from the placement types.
- Out of scope: the string path between the nails (spec 006), and the nail method of the outline, density and mesh placements. Only their zones change (FR-012).
