# Research: Vector Path Computation (CPU)

**Feature**: 010, `specs/010-vector-path-cpu/spec.md`. **Date**: 2026-12-06.

Each decision has a Decision, a Rationale and Alternatives. All items were decided on 2026-12-06 and are listed in section 5.

## 1. Sources and Limits

- Read on 2026-12-06: spec.md, plan.md, tasks.md, data-model.md, the constitution, ADRs 0037 and 0039.
- Code facts were checked on 2026-12-06: the named files and functions exist in the worktree (for example `delaunay_nodes` in `core/src/placement/mesh.cpp`, and the stop reason names in `core/src/c_api_path.cpp`). LEMON was checked at commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329.
- Paths of new files are proposed. ADRs 0025, 0028 and 0034 are cited as the spec cites them. Their text was not reread.

## 2. Decisions

### R-01 Patterns in this feature

- **Decision**: Hatching (zigzag route), triangulation, polygonal patterns (squares, diamonds, honeycomb) and the Eulerian path. The candidates of Appendix A are out of scope.
- **Rationale**: FR-001 and requirements §5.1 name these four. Each has a placement and a route that fit the existing stop, result and storage rules. The candidates need a new placement (rings, spiral), a second hatching set (crossed hatching), or doubled layers (spokes).
- **Alternatives**: Add candidates now (rejected: outside the spec, owner approval needed). Hatching only (rejected: FR-001 requires all four, and the spec allows removing a pattern later).

### R-02 Parameters per motif

- **Decision**: The parameter table of data-model.md section 2 is the only copy. Triangulation has `spacing_mm`. Diamonds keep their token. The Eulerian path has no parameter. Hatching has no phase.
- **Rationale**:
  - Triangulation: its triangles are set by the nail spacing, and the Motif placement sets that spacing. The earlier note "triangulation has no parameter" was wrong. spec.md (Fill Pattern Parameters) still says none (C-1).
  - Hatching phase: the lines are centred on the bounding box (R-03). A phase would be a value the owner must choose and a hidden link to the start nail.
  - Lattice phase: the same reason. R-07 centres the lattice.
  - Eulerian path: its nails come from the outline placement, whose count the layout already sets. A parameter would duplicate that count.
  - Diamonds: the format already has the token, so no member is needed. A rotation member is the alternative (O-3).
  - All lengths are entered in mm and converted to integer micrometres (R-13).
- **Alternatives**: No parameter for triangulation (rejected, see above). A phase parameter for hatching and the lattices (rejected for the same reason as the hatching phase).

### R-03 Hatching line set

- **Decision**: The angle θ is measured from the horizontal axis of the layout frame. The line direction is (cos θ, sin θ) and the normal is (−sin θ, cos θ). Project the bounding box of the outer outline on the normal. Let W be the projected width and c its centre. The line count is N = floor(W / step). Line k (k = 0 to N − 1) lies at offset (k − (N − 1) / 2) × step from c. Offsets are computed in floating point. Line ends are rounded to µm (R-13).
- **Rationale**: Consecutive lines are exactly `step` apart (spec US1, scenario 1). The set is symmetric about the bounding box centre, so no start nail or corner decides the phase. Since N × step ≤ W < (N + 1) × step, each outer line lies at least step / 2 inside the box edge, so no line touches the box at a corner.
- **Alternatives**: Start the lines at one edge of the box (asymmetric, and an edge line can touch the shape at a corner). A phase taken from the start nail (a hidden input and a value the owner would choose).

### R-04 Hatching strings are the inside intervals (correction)

- **Decision**: Intersect each line with every outline cycle, the outer outline and each hole. Sort the crossings along the line. Each interval from an entry crossing to the next exit crossing is a candidate string. A crossing at a polygon vertex counts once (half-open rule of an even-odd scanline). An interval shorter than the layout minimum distance is dropped and counted. Each kept interval gives two nails, its ends, in µm.
- **Rationale**: FR-004 and the Holes edge case of spec.md require each part that joins two nails to be drawn, and no string to cross a hole. The owner's notes say the two ends are "the two extreme intersections of the line with the outline". That rule draws one string across each hole, and it leaves the shape on a concave outline. This decision corrects the notes.
- **Alternatives**: Extreme intersections (rejected, see above). Clip the line to the convex hull of the shape (same error, and it draws more).

### R-05 Hatching route (zigzag)

- **Decision**: Visit the parts in line order, then by position along the line. Draw each part from the end nearer to the current nail to its other end. The move from the last end to the entry end of the next part is a joining string (O-6). The first part starts at the start nail. If the start nail is not an end of a part, the first string joins it to the nearest part end, and that string counts in `added_strings` (V6). No part is drawn twice.
- **Rationale**: For a convex shape, the nearest-end rule gives the alternating zigzag of the owner's notes. Joining strings keep the sequence continuous (FR-009) without a second draw. Each hatching part has two nails that no other part uses, so a duplicated string could not reach the next part.
- **Alternatives**: Strict alternation of sides. It equals the nearest-end rule for convex shapes, but with holes it can force long turns across a hole. Chinese postman on the hatching graph (rejected: every part is one edge with no shared nail, so duplicates cannot join parts).

### R-06 Triangulation placement (uniform density variant)

- **Decision**: A new Motif placement, uniform variant (proposed):
  1. Outline nails: place nails at `spacing_mm` along each outline cycle, and add every outline corner as a nail.
  2. Inside nails: Poisson disk points at `spacing_mm`, with a constant density. The picture is not read.
  3. Refinement: the existing Triangle refinement with a minimum angle of 20 degrees, with the outline cycles as constrained segments.
  4. Every vertex of the output is a nail.
  The random generator uses the fixed seed of R-14.
- **Rationale**: The triangles get a size of `spacing_mm` whatever the picture shows, as the owner's notes ask. FR-005 requires each outline side between two nails to be an edge, so the outline must be constrained. Adding every corner keeps an outline chord from crossing a concave corner (K-3).
- **Correction**: The existing Delaunay method does place points. It places Poisson disk initial points and refines them with Triangle. The earlier note that it does not place points is wrong. The motif variant differs only in its density, which is constant here. The existing one reads darkness.
- **Alternatives**: Reuse the existing Delaunay code with a flat density map, which would need no new placement code. `delaunay_nodes` (`core/src/placement/mesh.cpp:344`) takes a density field, so a constant field may give the flat density. Verify at implementation. If it does, the uniform variant is a parameter and not new code.

### R-07 Polygonal lattices (squares, diamonds, honeycomb)

- **Decision**: Pure lattices, not the adaptive grid. The adaptive grid refines where the picture has edges, so it is not a regular lattice (owner's notes). The lattice centre is the centre of the outer outline's bounding box (proposed). For squares and diamonds a node lies at the centre. For honeycomb the centre of a hexagon lies there (proposed).
  - Squares: basis (s, 0) and (0, s), with s = `cell_size_mm`.
  - Diamonds: basis (s / √2, s / √2) and (−s / √2, s / √2), rounded to µm.
  - Honeycomb: hexagons of edge s. Nodes are the hexagon corners.
  An edge is a pattern string when it lies inside the shape or on its outline (K-2). Nails are the ends of the kept edges (proposed: an isolated node is not a nail).
- **Rationale**: This is the lattice FR-006 and the spec table describe. Centring removes a phase parameter (R-02). Keeping only the ends of kept edges means every stored nail is used by a string. The notes say "nodes inside the shape are the nails". This decision narrows that to nodes that end a kept edge (proposed).
- **Alternatives**: The adaptive grid (rejected: not a lattice). Keep isolated nodes as nails (rejected: nails that no string uses count against the cap).

### R-08 Eulerian path placement

- **Decision**: No motif. The nails come from a contour layout, placed by the Outline method or Along the contour of the shape (spec table). The run uses the outline nails of each cycle, the outer outline and each hole. The run adds no nail in the proposed base case (O-5 decided, option A: the contour rule applies).
- **Rationale**: The pattern has no parameter. Its nails are the outline's own nails. A motif would be a second source of the same nails.
- **Alternatives**: A motif with a count parameter (rejected: the outline placement already sets the count).

### R-09 Route for graph patterns (triangulation, polygonal patterns)

- **Decision**: Owner decision: both, selected by compute_path.pairing. greedy_local (default): shortest-path distances from each odd node, greedy pairing by shortest pair, then local exchanges (2-opt on pairs). For two pairs (a, b) and (c, d), test the re-pairings (a, c) with (b, d) and (a, d) with (b, c), and keep the one that lowers the total length, if any. Repeat until no exchange lowers it. Scan the pairs in index order, so the result is deterministic. Then the symmetric difference of the doubled edges, Hierholzer walk, tie-breaks by index. exact: minimum-weight perfect matching by a library, approved by the owner (O-7). D3 (owner decision, 2026-12-06): `pairing` applies to triangulation and polygonal_patterns only. Hatching and the Eulerian path refuse it with `foreign_member`.
- **Rationale**: Every path is made of pattern strings, so each string lies in the shape (FR-003 holds without a new check).
- **Alternatives**: Euclidean pairing with joining strings (rejected: each joining string needs its own containment check).

### Library proposals for exact pairing (LEMON chosen)

Owner decision: LEMON, from its Mercurial revision a278d16bd2d0, converted to Git by the owner (D4, see R-20). The other rows are kept for reference only.

| Library | Licence | Fit | Open points |
|---|---|---|---|
| Boost.Graph `maximum_weighted_matching` | Boost Software License | General graphs, integer weights, O(n^3). Minimum-weight perfect matching by weight C minus cost, C large enough. Boost is a large dependency, the component is header-based | Check the minimum Boost version and the C++ standard it needs (the backend is C++11) |
| LEMON (maximum weighted matching in general graphs) | Boost-style licence per Wikipedia, licence file to read at the pinned commit | Reported as fast in a comparison (JGraphT paper) | Git commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329 of `master` (29 July 2020), the conversion of Mercurial revision a278d16bd2d0 (chosen, D4). Check C++11 support, the generated `config.h` and the minimum-cost-perfect transformation |
| Joris van Rantwijk `maximum-weight-matching` | MIT/Expat, header-only C++ (cpp folder) | The most permissive licence. Maximum weight, not minimum-weight perfect, so the same weight transformation applies | Check maintenance status and the API |
| Google OR-Tools `MinCostPerfectMatching` | Apache 2.0 from memory, to verify | Minimum-cost perfect matching is native | The whole OR-Tools library is a heavy dependency |

Excluded: Blossom V. Its licence is research and evaluation only, and commercial use needs a paid licence from UCL Business. Not verified: Dilson Pereira's Minimum-Cost-Perfect-Matching (licence not read). Fallback without a dependency: write our own blossom algorithm and test it against brute force on small graphs (about 300 lines).

LEMON is chosen (owner, O-7). Before the first build that uses it, its licence file and its C++11 support are checked at the pinned commit.

### R-10 Eulerian path over outline cycles (correction)

- **Decision**: Walk each outline cycle (the outer outline and each hole) once, in order. The start nail is the entry of the first cycle (proposed). Cycles share no nail, so k cycles need k − 1 joining strings. Each joining string is drawn once, and the route does not return. The outline itself has `duplicated_strings` = 0.
- **Rationale**: FR-007 asks for every side once, as far as the outline allows. In a cycle every node has degree 2, so the cycle is its own Euler circuit. Correction: the notes say the joins are duplicated strings. Two cycles with no common nail cannot be joined by drawing an outline side twice, so a join is a new string (O-6).
- **Alternatives**: Count the joins as duplicated strings (the notes' wording, which mixes two meanings: O-6 option C). Refuse shapes with holes for the Eulerian path (smaller scope: O-6 option B).

### R-11 Components of a graph pattern

- **Decision**: Each connected component of G is walked as its own circuit (R-09). Components are joined as in R-10.
- **Rationale**: A triangulation of two separate solid parts, or a lattice cut into pieces by the outline, has no pattern string between its components. A join is needed (O-6).
- **Alternatives**: Refuse runs with more than one component (O-6 option B).

### R-12 Stop order, counts and limits

- **Decision**: After each string, the run checks in this order (proposed):
  1. user stop (5),
  2. pattern complete (6): no pattern string and no joining string remains,
  3. error threshold (3),
  4. line limit (1),
  5. length limit (2).
  `line_count` and the string length count every string drawn, including duplicated and joining strings. The vector run never returns 4 `no_improvement` (C-7, decided 2026-12-06).
- **Rationale**: FR-012 says "the first of these conditions" but gives no tie order. A finished pattern reports its own reason, even when it finishes on the last allowed string. Counting every string bounds the work and the length of a run.
- **Alternatives**: Count only pattern strings (then the line limit does not bound the joins). Check the limits before pattern complete (a run that ends on its last string reports the limit instead).

### R-13 Integer arithmetic and rounding

- **Decision**:
  - Parameters are numbers in mm with at most 3 decimals (proposed). They convert to integer µm.
  - Floating point is used only in placement: angles, lattice coordinates and Poisson points. Each result is rounded to µm once, before any decision.
  - Lengths, distances and every route decision use integer µm.
  - Outline contact has a tolerance of 1 µm: a nail within 1 µm of an outline side counts as on it (proposed, K-2).
  - Nails at equal µm coordinates merge into one nail.
- **Rationale**: ADR 0034 stores nails in integer µm, and the decisions of ADR 0039 (proposed) use integers. The same platform and toolchain give the same result (FR-015).
- **Alternatives**: Exact rational arithmetic (more code, no measured need). Float comparisons with an epsilon (decisions would then depend on the toolchain's floating point).

### R-14 Determinism and seed

- **Decision**: The Poisson disk of R-06 uses a fixed seed constant in the placement code. The existing `delaunay_nodes` call reads `params.seed` (`core/src/placement/mesh.cpp:497`); the motif passes the constant instead. No pattern of this feature reads the project `seed` member, as spec.md Assumptions and Fill Pattern Parameters say. No ordering uses a hash container, a clock or a pointer value. Nails and nodes are ordered by index.
- **Rationale**: FR-015. The nails are stored in the layout, so a run does not place them again. A fixed constant gives the same motif each time.
- **Alternatives**: Read the project seed (the spec says the seed is not read by a pattern of this feature, so the owner must choose this). Dart throwing on a fixed grid order (no seed needed, different look).

### R-15 Motif storage

- **Decision**: The layout keeps its nails in `nails.json` (existing). The layout gets the optional member `motif`, with the pattern and all its parameters written out. The motif holds no coordinates. A run compares the stored parameters with its request (V5).
- **Rationale**: FR-019 a. The owner's rule: Compute path accepts only the motif selected in Compute nails. Explicit parameters avoid a default at run time, so the comparison is exact.
- **Alternatives**: A separate motif file (more files, while the layout owns its nails). Coordinates inside the motif (a copy of `nails.json`).

### R-16 Added nails and layout immutability

- **Decision**: A run on a contour layout returns the nails it adds, in `added_nails`. Their indices continue after the layout's last index. A run never writes the layout.
- **Rationale**: FR-019 b. A contour layout gives the same nails each time, so a stored result can be replayed without recomputing (spec Assumptions).
- **Alternatives**: Write the added nails into the layout (forbidden by FR-019 b).

### R-17 Format version and members

- **Decision**: Additive members only. No version change: the format stays 1.0 (owner decision).
  - Layout: `motif` (optional object).
  - Result: `added_nails`, `added_strings`, `duplicated_strings`, `left_out_strings`.
  - Each recorded step has `kind` (`pattern`, `duplicated` or `joining`), as data-model E-5 and E-6 define (D2).
  - Stop reason 6 `pattern_complete` added to the closed list.
  - Decided: no bump.
  - Joining strings are counted in `added_strings`, and pattern strings drawn again in `duplicated_strings` (O-6, option A).
- **Rationale**: Objects are closed (ADR 0028), so an older build rejects a file that holds the new members. The owner accepts this: the format is still in development and no stored file matters.
- **Alternatives**: A minor bump to 1.1 (rejected by the owner). A major bump (not needed, because the change is additive).

### R-18 Refusal texts and codes

- **Decision**: The spec's reason texts stay exact. A detail is added with its value, for example "hatching.step_mm (0.5 mm) is outside the range 1 to 100 mm". Each refusal has a code token. The codes and texts are in data-model.md section 3.
- **Rationale**: SC-006 requires the reason, and the page shows it. Tests compare codes, so a wording change does not break them.
- **Alternatives**: Text only (tests break on any wording change). Numeric codes (less readable in logs).

### R-19 Validation timing

- **Decision**:
  - At Compute nails: V2, V3, V4, the range checks, and V1 when the spool diameter is given.
  - At the run: V1 (the spool is known there), V5, V6, and every refusal of the run.
  - V2 to V4 are not checked again at the run, because the motif is fixed.
- **Rationale**: A motif is made once. The spool is chosen on the run side, so V1 is final only there.
- **Alternatives**: All checks only at the run (the page shows nothing before the run). All checks only at Compute nails (V1 cannot be final without the spool).

### R-20 No new dependency

- **Decision**: The exact pairing uses LEMON (owner decisions O-7 and D4). The submodule under third_party/lemon is pinned to commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329 of https://github.com/bansan85/lemon.git (`master`, 29 July 2020), the Git conversion of the Mercurial revision a278d16bd2d0. Triangle comes from the existing Delaunay method (notes). In production, the triangulation graph is computed by the Triangle library in third_party/triangle, called as a Delaunay triangulation of the nails without refinement, so no point is added that is not a nail of the layout (FR-002, D5). The outline cycles are constrained segments, so every outline side between two nails is an edge (FR-005). This differs from the refinement of R-06. The brute-force Delaunay in Python of the test tools is used for the reference vectors only. It is not shipped. Catch2 is the test framework.
- **Rationale**: FR-017. The standard library comes first (general rules).
- **Alternatives**: A home-made blossom algorithm, and the other candidates of R-09 (not chosen by the owner).

## 3. Risks to Check Before the Route Is Fixed

Each risk has a check. Each check runs at implementation. None has been run.

- **K-1 Admissibility of short chords** (check first). Zigzag joins between nearby part ends, lattice edges of length `cell_size_mm`, outline chords, and Triangle edges shorter than the minimum distance may all be forbidden. The notes say requirements 3.4 forbids joining two adjacent nails, and spec 006 FR-002 uses the minimum distance. **Check**: done. O-4 is decided: Compute nails refuses the setting and shows the number of refused strings.
- **K-2 Containment after rounding**. Nails are rounded to µm, so a nail on the outline can sit 0.5 µm off the side. **Check**: the containment test uses the 1 µm tolerance of R-13. The independent checker (`tools/check_vector_sequence.py`) uses the same rule.
- **K-3 Chords that leave a concave part**. Outline chords between consecutive nails, zigzag joins and triangulation edges can cross outside a concave part. **Check**: a test on a C-shaped solid. **Mitigation** (proposed): every outline corner is a nail (R-06).
- **K-4 Degenerate crossings**. A line through a polygon vertex, or two line ends that round to one µm coordinate. **Check**: a diagonal through two corners of a square gives one string per interval and no duplicate nail. **Rule**: half-open crossings and merged equal nails (R-04, R-13).
- **K-5 Triangle refinement**. Refinement can add nails closer than `spacing_mm`, which V2 does not cover, and every output vertex adds to the cap count. **Check**: admissibility on every edge of the output, and the cap applied after refinement.
- **K-6 Rounding of diamonds and honeycomb**. Coordinates with √2 or √3 are irrational, so rounding can shift an edge by about 1 µm. **Check**: the minimum distance is tested on the rounded length.
- **K-7 Trees and doubled layers**. A pattern whose graph is a tree (spokes, Appendix A) needs every string drawn twice, so the layers double. Out of scope. Recorded here.
- **K-8 Run time**. SC-004 requires 250 nails within 2 minutes. R-09 runs one Dijkstra per odd node, and Triangle refines once. **Check**: measure on the reference bench. Optimize only a measured bottleneck (project rule for performance). Not measured.

## 4. Conflicts With spec.md and the Owner's Notes

| ID | Source A | Source B | This plan follows | Action |
|---|---|---|---|---|
| C-1 | spec.md, Fill Pattern Parameters: triangulation has no parameter | Owner's notes: triangulation has `spacing_mm` | Notes (R-02) | Resolved in spec.md (2026-12-06) |
| C-2 | spec.md, Nail Placement: triangulation and squares use existing methods. Squares name "Nails on a regular grid". | Notes: both are Motif placements. The adaptive grid is not a lattice. | Notes (R-06, R-07) | Resolved in spec.md (2026-12-06) |
| C-3 | Notes: hatching ends are the two extreme intersections | spec.md, Holes edge case and FR-004 | Spec (R-04) | Notes corrected here |
| C-4 | spec.md Assumptions: no format version change | spec.md Assumptions: the format may change. Notes: minor bump to 1.1. | Owner decision (O-2): stays 1.0 | Resolved: the spec Assumptions are fixed (see spec.md below) |
| C-5 | Earlier note: the existing Delaunay method does not place points | Notes, final correction: it does (Poisson disk, then Triangle) | Corrected (R-06) | None |
| C-6 | Notes: joins between outline cycles are duplicated strings | Two cycles share no nail, so a duplicate cannot join them | Joining string (R-10) | Resolved by O-6, option A (2026-12-06) |
| C-7 | spec.md FR-012 lists four stop conditions | Stop reason list includes 4 `no_improvement` | 4 is not used by vector runs (R-12) | Decided 2026-12-06: not used by vector runs |
| C-8 | spec.md US2 and Edge cases: "no string of the pattern fits the shape" | Notes V4: three detailed reasons | Spec text plus detail (R-18) | None |
| C-9 | spec.md: "a missing required member is refused" | spec.md table: every member has a default | An absent member takes its default. The motif stores every member (data-model section 2) | Decided 2026-12-06: an absent member takes its default |
| C-10 | Layout record members named `x_mm`, `y_mm` | Nails stored in integer µm (ADR 0034) | Not used by this plan | Implementer checks the unit against the schema |
| C-11 | spec.md FR-019 b: a contour layout gets the nails its pattern needs | Notes name added nails only for the Eulerian path | Decided 2026-12-06: O-5, option A | Decided 2026-12-06: O-5, option A |

## 5. Owner Decisions

All items are decided. O-3, O-5 and O-6 were decided on 2026-12-06 with option A, the recommended option. O-1, O-2, O-4 and O-7 were decided before.

**O-1 Nail cap for a motif and a run (V3). Decided by the owner.** The cap is the layout's "Maximum number of nails" field, set on the Nail layouts page (spec 004, FR-020). A motif or a run that gives more nails than that field is refused with the code `nail_cap_exceeded`.

**O-2 Format version for the new members. Decided by the owner: no version bump.** The format stays at version 1.0. The format is still in development and no `.loomora` file is stored or matters, so files written before this change may stop opening.

**O-3 Diamonds.**
- (Decided) A: keep the token `diamonds`. No new member, and the format already has it.
- B: keep the token and add `polygonal_patterns.rotation_deg`, valid for squares only, default 0. One lattice rule underneath, one more member.
- C: replace the token by a rotation of squares. This breaks the five tokens of ADR 0025, so it is not recommended.

**O-4 Admissibility of short chords (K-1).**

Decided by the owner: Compute nails refuses the setting and shows the number of refused strings (FR-020).

- A: the minimum of `cell_size_mm` and `spacing_mm` becomes the shortest chord the admissibility table allows. V2 uses that value. The page refuses early, at Compute nails, and every pattern stays whole.
- B: V2 stays at the layout minimum distance. The run refuses a motif whose chord is forbidden, and the reason names the chord. The refusal comes late.
- C: forbidden strings are dropped and counted in `left_out_strings`. The drawn pattern then differs from the one asked for.

None of the options matches the owner's choice exactly. A refuses early, as the owner chose, and it shows no count. C shows a count, and it drops the strings instead of refusing the setting. The owner's choice refuses the setting at Compute nails and shows the number of refused strings.

**O-5 Contour layouts (C-11).**
- (Decided) A: the run places the pattern's nails with the same generator as the motif, using the project parameters. It keeps the layout's nails and adds the candidate nails that lie at least the minimum distance from every layout nail. The added nails are stored in the result. This matches the owner's sentence, "adds inside the shape the nails the pattern needs". It needs a merge rule.
- B: contour layouts for the Eulerian path only. Other patterns accept motif layouts only. The smallest scope, but it differs from the spec table rows for triangulation and squares.
- C: the run adds no nail. It uses the layout's nails and refuses a layout with too few nails for the pattern (`no_string_fits`). Simple, but it drops the owner's sentence on added nails.

**O-6 Joining strings (R-05, R-10, R-11).**
- (Decided) A: a joining string is a new string, admissible and inside the shape. It is counted in `added_strings`. The owner extends FR-009 to allow it.
- B: only pattern strings, drawn again, as FR-009 is written. Hatching cannot zigzag. Eulerian paths with holes and triangulations with several parts are refused, with a reason.
- C: joining strings are counted in `duplicated_strings`, as the notes word the Eulerian path. The two meanings of "drawn a second time" mix, so the counts cannot be read apart.

**O-7 Library for the exact pairing.** Decided by the owner: LEMON, the `master` commit 38f64dd324c7a6c4d08fca0f75e54700e5e56329 (the Git conversion of Mercurial revision a278d16bd2d0, D4, see R-20).

## 6. Appendix A: Candidate Patterns (Not in Scope, Owner Approval Needed)

Candidates only. They are not in FR-001 and get no code, test or format member in this feature.

| Candidate | Parameters | Route and risk |
|---|---|---|
| Concentric rings | `step_mm`, `inset_mm`, `arc_spacing_mm` (nail spacing along each ring, default `step_mm`) | Needs a new placement on offset contours. Each ring is a loop. Loops are joined by joining strings (O-6). |
| Spiral | `step_mm`, `arc_spacing_mm`, `direction` (`clockwise` or `counter_clockwise`) | Starts at the start nail and is one continuous curve. Needs a new placement. |
| Crossed hatching | `angle_deg`, `second_angle_deg` (default 135, at least 15 degrees from the first), `step_mm` (shared by both sets) | Two hatching sets, each with its own joins. The crossings are not nails, so each string needs its own check. |
| Spokes | `spokes` (integer, 2 up to the outline count), centre nail at the centroid | A tree. Each spoke is walked twice, so the layers double. Warn the owner before use (K-7). |
| Star polygon | `skip` (integer, 2 up to half the outline count, with gcd(skip, outline count) = 1), default the smallest such value at least 2 | One cycle with no duplicate. An outline count with no valid skip makes the pattern refused. |
| Triangular tiling | `cell_size_mm` (edge of an equilateral triangle), lattice centred as R-07 | Same route as the graph patterns (R-09). |
