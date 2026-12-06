# Feature Specification: Vector Path Computation (CPU)

**Feature Branch**: `feat/vector-path-cpu` (worktree `../loomora-vector-path-cpu`, based on commit `dc15dc2` of `feat/gpu-compute`)

**Created**: 2026-12-06

**Status**: Draft

**Input**: User description: "Implement the vector mode of the path engine, CPU only for now. Base it on the branch feat/gpu-compute."

## Scope

Spec 006 delivered the photographic path computation on the CPU. A solid-shape picture is still computed as a photograph, because the vector mode is not delivered (spec 006, FR-018, and ADR 0037, point 3). This feature delivers the vector mode in the path engine: a solid-shape picture is drawn with one of the fill patterns of requirements §5.1, on the CPU.

The feature covers the engine and its tests, the Motif placements and the Compute nails page. The Compute path page keeps its current behaviour. Its fill pattern section stays hidden until the owner validates the engine and a later change enables it.

**Included**: the four fill patterns (hatching, triangulation, polygonal patterns, Eulerian path), their parameters as the project stores them, one continuous step sequence per run, the stop conditions, the error and the result of a vector run, the refusals with their reasons, the Motif placements of Compute nails with their storage in the layout, and the nails a run adds to a contour layout (FR-019).

**Not included**:

| What | Why |
|---|---|
| Fill pattern section, picture type and `VectorDelivered` on the Compute path page | Enabling the page is a separate change, made after the engine is validated (ADR 0037, point 3). |
| GPU engine for the vector mode | CPU only, as requested for this feature. |
| Least-squares and metaheuristic algorithms | Later features, as in spec 006. |
| Vector mode on developable surfaces (requirements §17) | Later phase. |
| Multi-spool and multi-colour weaving | Later features, as in spec 006. |
| Other UIs (Legacy, Android, web, Linux, Apple, Windows MAUI) | Outside the proof of concept, as in spec 006. |
| Nail positioning (spec 005, spec 008) | The existing methods are unchanged. The new Motif placements of "Nail Placement by Pattern" are the only addition. |

## Clarifications

### Session 2026-12-06

- Q: How does a pattern get its nail placement? → A: Both, combined. In Compute nails, the Motif placement creates the nails of one pattern with its parameters, and Compute path accepts that layout only for that pattern. With Along the contour of the shape, Compute path adds the nails the pattern needs inside the shape. The .loomora format may change for this.
- Q: Which pictures can use a pattern? → A: Solid shapes only.
- Q: What happens when a motif setting breaks the admissibility rule (step, spacing or cell size below the layout minimum distance)? → A: Compute nails refuses the setting and shows the number of strings the engine would refuse.
- Q: How are doubled strings chosen? → A: Two algorithms, selected in the core request until the Compute path page is enabled, then in its algorithm options: greedy with local exchanges (default) and an exact minimum (LEMON, master branch, commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329).
- Q: Which parameters does each pattern take? → A: The parameters of the "Fill Pattern Parameters" table. Triangulation takes spacing_mm, the nail spacing of its motif. Hatching takes the angle and the step. Polygonal patterns take the shape and the cell size.
- Q: Which library does the exact pairing use? → A: LEMON, the master branch at commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329 (29 July 2020). The owner approves it as the one new dependency.
- Q: Which joining rule applies when two parts of a pattern do not connect? → A: A joining string, a new string counted in `added_strings`. A pattern string is drawn a second time only where the pairing requires it (O-6, option A).
- Q: Which nails does a contour layout get for each pattern? → A: The run adds the nails the pattern needs, for every pattern except the Eulerian path (O-5, option A).
- Q: Which token names the diamond cells? → A: The token `diamonds` is kept, with no rotation member (O-3, option A).
- Q: Which commit of feat/gpu-compute does the branch use as its base? → A: Commit dc15dc2, unchanged. The later tip of the branch is not included.

## User Scenarios & Testing *(mandatory)*

### User Story 1 - Draw a solid shape with a fill pattern (Priority: P1)

A person has a solid-shape picture, a nail layout and a spool. The stored fill pattern is hatching, triangulation, polygonal patterns or the Eulerian path. The engine computes that pattern on the shape. The result is a sequence of steps that can be saved like a photographic result.

**Why this priority**: it is the feature. Without it, a solid shape can only be drawn as a photograph.

**Independent Test**: a job with a solid-shape composition and one fill pattern is computed by the engine. The stored sequence passes the independent verification of FR-018.

**Acceptance Scenarios**:

1. **Given** a solid-shape picture of a black square and a layout of 40 nails on its outline (a contour layout), **When** hatching is computed at 45 degrees with a step of 5 mm, **Then** the steps draw parallel lines across the square, each line joins two nails of the layout or of the nails the run adds (FR-019 b), and consecutive lines are 5 mm apart.
2. **Given** the same picture, **When** triangulation is computed, **Then** the steps draw a network of triangles whose corners are nails of the layout, and every side of the outline that joins two nails is one of its edges.
3. **Given** the same picture, **When** polygonal patterns are computed with squares of 10 mm, **Then** the steps draw the edges of those squares that lie inside the shape and join two nails.
4. **Given** the same picture, **When** the Eulerian path is computed, **Then** the steps draw the outline of the square in one continuous route that covers every side at least once, and each side drawn a second time is reported.

### User Story 2 - Refuse a vector request with its reason (Priority: P2)

A person starts a vector computation that cannot run: a wrong engine, a picture that is not a solid shape, an invalid pattern parameter or token, or a layout with no nail inside the shape. The engine refuses it before the run and gives the reason, so that the page can show it.

**Why this priority**: a refusal with a reason is the only feedback the person gets before the page is enabled.

**Acceptance Scenarios**:

1. **Given** a vector request with the engine GPU, **When** the computation is requested, **Then** it is refused with the reason "vector runs on the CPU only". With the engine auto or CPU, it runs on the CPU.
2. **Given** a composition whose picture is a photograph, **When** a vector computation is requested, **Then** it is refused with the reason "the picture is not solid shapes".
3. **Given** a hatching step of 0.5 mm, **When** the computation is requested, **Then** it is refused with a reason that names the step and its range of 1 to 100 mm.
4. **Given** a layout with no nail inside the solid shape, **When** the computation is requested, **Then** it is refused with the reason "no nail of the layout lies in the shape".

### User Story 3 - Same inputs give the same result, and Stop works as before (Priority: P2)

A person runs the same vector computation twice and gets the same sequence. Stop ends a vector run before its next string and keeps the strings drawn so far. A run ends when its pattern is complete, and the result says so.

**Acceptance Scenarios**:

1. **Given** a project and parameters, **When** the vector computation runs twice, **Then** both sequences are identical.
2. **Given** a vector run in progress, **When** Stop is requested, **Then** the run ends before its next string and keeps exactly the strings drawn when Stop took effect.
3. **Given** a pattern that is complete before the line limit is reached, **When** the run ends, **Then** the stop reason is "pattern complete" and the number of strings drawn is recorded.

### Edge Cases

- **Holes**: a hatching line is cut at the outline of a hole. Each part that joins two nails is drawn, and no string crosses the hole.
- **Parameters larger than the shape**: a step or a cell size that fits no string makes the request refused with the reason "no string of the pattern fits the shape".
- **Missing nail at a string end**: the string is left out and the number of strings left out is reported (FR-008).
- **Limit reached early**: when the line limit or the maximum string length is reached before the pattern is complete, the run stops with that reason, as in spec 006 (FR-005).
- **No solid shape in the layout**: a picture with no outline inside the layout is refused with the reason "no solid shape lies in the layout".

## Requirements *(mandatory)*

### Functional Requirements

- **FR-001**: A vector run MUST compute the solid-shape picture of the chosen composition with the fill pattern stored in the project (`compute_path.fill_pattern`) and the parameters that the table of "Fill Pattern Parameters" lists for that pattern, as ADR 0028 stores them.
- **FR-002**: Every string of a vector run MUST join two different nails of the chosen layout, and MUST satisfy the admissibility rules of spec 006, FR-002.
- **FR-003**: Every string of a vector run MUST lie inside the solid shape or on its outline. A string that would leave the shape is not drawn.
- **FR-004**: Hatching MUST draw parallel lines across the whole shape at the stored angle, measured from the horizontal axis of the frame, with consecutive lines the stored step apart. A line cut by a hole is drawn in each part that joins two nails.
- **FR-005**: Triangulation MUST draw the edges of a triangulation whose corners are nails of the layout. Every side of the outline that joins two nails MUST be an edge of the triangulation.
- **FR-006**: Polygonal patterns MUST draw the edges of the chosen cells (squares, diamonds or honeycomb of the stored size) that lie inside the shape.
- **FR-007**: The Eulerian path MUST draw the sides of the shape's outline between nails as one continuous route. The route MUST cover every side at least once, and MUST draw as few sides a second time as the outline allows.
- **FR-008**: A pattern string that needs a nail the layout does not have at one of its ends MUST be left out. The run MUST report how many strings were left out, as `left_out_strings`.
- **FR-009**: The steps of a vector run MUST form one continuous sequence: each step leaves the nail where the previous step reached, without cutting the string. Where two parts of a pattern do not connect directly, the route MUST draw a joining string between them. A joining string is a new string: it joins two different nails, it is admissible under FR-002, and it lies inside the shape or on its outline. The route MAY draw a pattern string a second time where the pairing of FR-021 requires it. The run MUST report how many strings were drawn a second time and how many joining strings were drawn.
- **FR-010**: Each step MUST record the nail it leaves, the nail it reaches, the winding direction and the spool, as spec 006, FR-003 requires. A vector result is stored, saved and exported like a photographic result (spec 006, FR-008 and FR-009).
- **FR-011**: The residual error of a vector run MUST be the transmittance error of ADR 0039, point 4, computed over the pixels of the shape.
- **FR-012**: A vector run MUST stop at the first of these conditions, checked in this order after each string: a Stop requested by the person, the end of its pattern, the error threshold, the line limit, or the maximum string length. The stop reason MUST be recorded in the result, and the end of the pattern has the reason "pattern complete". The stop reason "no_improvement" does not apply to vector runs.
- **FR-013**: A vector request MUST be refused before the run, with the reason, when the picture of its composition is not solid shapes, when its fill pattern is not one of the four, when a parameter is out of range, when the layout has no nail inside the shape, when no string of the pattern fits the shape, or when the layout is the motif of another pattern or of other parameters (FR-019 a), or when a token is not in its list (`unknown_token`).
- **FR-014**: A vector run MUST compute on the CPU only. An engine choice of GPU for a vector request MUST be refused with the reason "vector runs on the CPU only". The engine choices auto and CPU run the vector mode on the CPU.
- **FR-015**: The same project and the same parameters MUST always produce the same sequence on the same platform and toolchain, as spec 006, FR-014 requires.
- **FR-016**: During and after a vector run, the engine MUST report the line count, the string length, the residual error, the stop reason, the counts of FR-008 and FR-009, the count of joining strings of FR-009, with the data the photographic run reports (spec 006, FR-006). The progress reports during the run carry the same counts as the result.
- **FR-017**: The vector mode MUST compile and pass its tests on the backend targets of spec 006, FR-020 and FR-021. A new third-party dependency MUST be listed in the plan and approved by the owner before it is used.
- **FR-018**: Each fill pattern MUST have exact reference vectors. Every stored sequence MUST pass an independent verification of the admissibility of FR-002, the containment of FR-003 and the continuity of FR-009.
- **FR-019**: A pattern run MUST get its nails in one of two ways. (a) A motif layout: the layout was placed in Compute nails with the Motif placement for that pattern and its parameters, and the run uses it only for that pattern and those parameters (FR-013). (b) A contour layout: the layout was placed with Along the contour of the shape, and the run adds the nails that the pattern needs. The run places them with the generator of the pattern's motif and the run parameters, keeps every layout nail, and adds each candidate nail that lies inside the shape or on its outline and at least the layout minimum distance from every layout nail. This rule applies to every pattern except the Eulerian path, which has no motif and adds no nail. A candidate nail that lies closer than the layout minimum distance to a layout nail is not added. A string that needs such a nail at one of its ends is left out and counted in `left_out_strings` (FR-008). Nails added by a run MUST be stored with its result, and the layout MUST NOT change.
- **FR-020**: Compute nails MUST refuse a motif whose hatching step, triangulation spacing or polygon cell size is below the minimum distance of the layout, and MUST show before the run the number of strings the engine would refuse under the admissibility rules of spec 006, FR-002. A hatching step below the spool string diameter is refused when the spool diameter is known: at Compute nails if it is given there, and at the run (FR-013).
- **FR-021**: For the triangulation and polygonal patterns, the path computation MUST let the person choose how doubled strings are paired, with the member "pairing" of compute_path: "greedy_local" (default) or "exact". Both report the number of doubled strings. The exact choice uses LEMON, as the Clarifications record. Until the Compute path page is enabled, the choice is made in the core request. A pairing given for hatching or the Eulerian path is refused with the code "foreign_member".

### Fill Pattern Parameters

Each pattern reads only its own members (ADR 0028). A member of another pattern, or an unknown member, is refused with the code "foreign_member". A value outside the token list of its member is refused with the code "unknown_token". An absent member takes its default.

| Pattern (`fill_pattern`) | Member | Type and range | Default | Meaning |
|---|---|---|---|---|
| `hatching` | `hatching.angle_deg` | number, 0 to 180 | 45 | Angle of the lines, in degrees, measured from the horizontal axis of the frame. |
| `hatching` | `hatching.step_mm` | number, 1 to 100, at least the spool string diameter and the layout minimum distance (FR-020) | 5 | Distance between two consecutive lines, measured across them, in mm. |
| `triangulation` | `triangulation.spacing_mm` | number, 1 to 100, at least the layout minimum distance (FR-020) | 10 | Nail spacing of the Delaunay placement. It sets the size of the triangles. |
| `polygonal_patterns` | `polygonal_patterns.shape` | token: `squares`, `diamonds`, `honeycomb` | `squares` | Shape of the cells. |
| `polygonal_patterns` | `polygonal_patterns.cell_size_mm` | number, 1 to 100, at least the layout minimum distance (FR-020) | 10 | Edge length of one cell, in mm (the side of a square or a diamond, the edge of a honeycomb hexagon). |
| `eulerian_path` | none | none | none | The pattern has no parameter of its own. |

The four patterns also use the page values of a photographic run: `line_count`, `max_length_m`, `error_threshold_pct`, `transparency`, `resolution`, the start nail (spec 006, FR-004), the spool and the engine (CPU only, FR-014). The member `seed` is stored but no pattern of this feature reads it.

### Nail Placement by Pattern

Each row names the points where the nails must lie for the pattern to be drawn exactly. The method column names the Compute nails method (spec 005) that places them, as the page shows it.

| Pattern | Nails must lie at | Compute nails method | Status |
|---|---|---|---|
| Hatching | both ends of each line, on the outline, at the stored angle and step | Motif placement "Hatching ends" | new |
| Triangulation | nails at the spacing of the stored triangulation.spacing_mm, inside the shape and on its outline | Motif placement, uniform Delaunay placement | new |
| Polygonal patterns, squares | corners of a square grid, with the grid spacing equal to the cell size | Motif placement, square lattice | new |
| Polygonal patterns, diamonds | corners of a square grid turned by 45 degrees | Motif placement, rotated lattice | new |
| Polygonal patterns, honeycomb | corners of a hexagonal lattice, with the edge equal to the cell size | Motif placement, hexagonal lattice | new |
| Eulerian path | nails on the outline sides | Nails evenly spaced around the outline, or Along the contour of the shape | existing |

The Motif placements marked new do not exist in spec 005 yet. Each one is chosen in Compute nails with the pattern and its parameters, and it is stored in the layout. Compute path accepts a motif layout only for that pattern and those parameters, and refuses any other run with the reason. The Eulerian path uses an existing contour layout. Its nails come from the outline placement (FR-019 b). Every pattern except the Eulerian path also accepts a contour layout, in which the run adds the nails it needs (FR-019 b).

### Key Entities *(include if feature involves data)*

- **Fill pattern**: one of hatching, triangulation, polygonal patterns or the Eulerian path, with the parameters of FR-001.
- **Pattern string**: a string of a pattern that joins two nails of the layout. It is drawn once, or a second time where FR-009 allows.
- **Vector run**: a computation run as spec 006 defines it, with its counts of strings left out, strings drawn a second time and joining strings.
- **Motif layout**: a nail layout placed in Compute nails for one pattern and its parameters. The layout records the pattern, so a run can check it (FR-019 a).
- **Added nails**: the nails a run places inside the shape or on its outline for a contour layout. They are stored with the result (FR-019 b).

## Success Criteria *(mandatory)*

### Measurable Outcomes

- **SC-001**: In 100 % of the vector reference cases (each pattern on each reference picture), every step is admissible and every string lies inside the shape or on its outline, as the independent verification of FR-018 confirms.
- **SC-002**: In 100 % of the vector results, each step leaves the nail where the previous step reached.
- **SC-003**: Two vector runs with the same project and parameters give identical sequences in 100 % of the repeated runs, on each platform and toolchain.
- **SC-004**: On the reference bench of spec 006 (SC-001: a layout of 250 nails at the standard resolution), a vector run finishes within 2 minutes.
- **SC-005**: In 100 % of the tests, Stop takes effect before the next string, and the strings kept are exactly those drawn when Stop took effect. The one-second bound is measured on the reference bench.
- **SC-006**: In 100 % of the refused vector requests and motif placements, the refusal gives the reason of FR-013, FR-014 or FR-020.
- **SC-007**: In 100 % of the vector results where strings were left out or drawn a second time, the counts are stored with the result.

## Assumptions

- All four fill patterns of requirements §5.1 are in this feature. A pattern the owner wants later can be removed from FR-001 and the plan without changing the others.
- The branch is based on commit `dc15dc2` of `feat/gpu-compute`, which is not merged into `master`. The tip of `feat/gpu-compute` is 48 commits further, and this feature does not move the base. This branch does not change the commits of spec 009. The GPU engine is not used by this feature.
- The vector error and the layer model come from ADR 0039, which is still "proposed" until the owner validates it. If ADR 0039 changes, FR-011 follows the change.
- The members of `compute_path` (`fill_pattern` and its parameters) are read as ADR 0025 and ADR 0028 define them. The new members of this feature are additive (see the format assumption below), with no format version change.
- A vector run uses the page values of a photographic run: the spool, the transparency, the line limit, the maximum string length, the error threshold and the resolution (spec 006).
- One run computes one fill pattern. Combining several patterns in one run is not part of this feature.
- Requirements §5.1 asks for "a route optimized to draw the edges without cutting the string". It does not say how parts that do not connect are joined. The default is FR-009.
- The Eulerian path uses the sides of the outline between nails as its edges (FR-007).
- The Compute path page, its fill pattern section and the constant `VectorDelivered` stay unchanged in this feature.
- The tests of this feature are written before the code, as the project's development rule requires. They are not run until the owner asks for it.
- Patterns apply to solid shapes only, as ADR 0037 already sets for the vector mode.
- The Motif placement and the Compute nails page are part of this feature. The Compute path page keeps its current behaviour until the vector mode is enabled.
- Changing a pattern parameter (angle, step, cell size) needs a new motif layout. For a motif layout, a run with other parameters is refused, and the reason names the parameter. A contour layout accepts the run parameters. This follows the owner's rule that Compute path accepts only the motif selected in Compute nails.
- A contour layout gives the run the same nails each time, so a stored result can be replayed without recomputing (spec 006, FR-009).
- The format of `.loomora` may change for this feature. The motif of a layout and the added nails of a result are new members, added as an additive change. The plan lists the members, and an ADR and the schema are updated with them. The format version stays 1.0 during development: no version change is made, and files written before this change may stop opening (owner decision, 2026-12-06).
- The exact pairing uses LEMON, the `master` branch of https://github.com/bansan85/lemon.git at commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329 (29 July 2020). It is the Git conversion of the LEMON Mercurial revision a278d16bd2d0. The owner approved it. Its licence file, its C++11 support and its generated `config.h` are checked before the first build that uses it.
- The triangulation graph of a production run is computed by the Triangle library already in the project, without added points, with the outline cycles as constrained segments (FR-005). A brute-force Delaunay in Python serves only as a test reference, and it is not shipped.
