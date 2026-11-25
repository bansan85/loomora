# Research: Nail Generation

**Feature**: [spec.md](spec.md) | **Plan**: [plan.md](plan.md)

Each decision below answers one question the spec leaves open or the constitution constrains. Options that were rejected are listed with the reason.

## R1 - Where the algorithm lives

- **Decision**: a new backend module `core/src/placement/` (C++11, `CXX_STANDARD 11` target property), exposed through one additive C header `core/include/loomora_placement.h` (ADR 0023: opaque handle, caller buffers, `LOOMORA_ABI_VERSION` stays 1). The UI calls it, shows progress, and writes the result through the existing editor calls.
- **Rationale**: principle II (no logic in a UI); the other UIs reach functional parity with the same code (spec 004 plan); a pure function is testable without a window.
- **Alternatives**: C# in the WinUI prototype (rejected: principle II, and a second implementation later); the backend reading the frame from the editor handle (rejected: the editor holds unsaved edits in its own state, and the placement would couple to the editor's data layout; the UI passes the geometry instead).

## R2 - Geometry input

- **Decision**: the UI passes the frame's outline and its exclusion zones as resolved closed polygons (`loomora_point` arrays, millimetres, frame convention of spec 002 FR-015: origin at the centre of the bounding box, X right, Y up). The resolution of shapes to polygons is spec 004's `shape` module (`loomora_shape.h`); the saved frame already stores the same `polyline` (spec 002), so both paths give the same input.
- **Rationale**: the placement is a pure function of its arguments; the same call works for an unsaved edit and for a reopened project.
- **Alternative**: pass the project handle and a frame id (rejected: the reader handle is stale after an unsaved edit).

## R3 - Picture input and mapping

- **Decision**: the picture is the adjusted picture of spec 004 (crop, rotation, adjustments), converted by the 004 image module to an 8-bit luminance raster, row 0 at the top. The raster covers the frame's bounding box: pixel `(i, j)` maps to the centre of its cell in the box, the top row at `+height/2`. Maximum 4096 × 4096 pixels; the UI downsamples beyond that. Darkness `d = 1 - Y/255`.
- **Rationale**: the placement must use the picture as the person adjusted it (spec 005 FR-009); the prototype already draws the picture over the bounding box (`ShapeOutline.FitBox`, `NailPicture.Render`).
- **Alternative**: a free placement of the picture with its own offset (not in the spec; a later option).

## R4 - Determinism across platforms and compilers

- **Decision**:
  1. No transcendental function (`sin`, `cos`, `atan2`, `exp`, `log`) anywhere in the placement. Only `+ - * /` and `sqrt`, which IEEE 754 requires to be correctly rounded.
  2. The placement sources are compiled with floating-point contraction off (`-ffp-contract=off` where the toolchain has it; `/fp:precise` on MSVC is the default). No `-ffast-math`.
  3. Random numbers come from our own generator: SplitMix64 turns the 64-bit seed into the state of xoshiro256**; uniform doubles are built from the top 53 bits (`(x >> 11) * 2^-53`). No `<random>` distributions, which are implementation-defined.
  4. Every accepted position is rounded to 0.001 mm (round half away from zero) before any distance check, so checks run on the stored values.
  5. No threads inside the backend; iteration orders are fixed (index order, row-major).
- **Rationale**: FR-013 asks for the same nails from the same seed; a trig function or a distribution would change the nails between MSVC, GCC, Clang and MinGW. Rounding to 1 µm hides the last-bit differences that remain.
- **Alternative**: a per-platform golden file (rejected: it hides the difference instead of removing it).
- **Verification**: the golden digests in `vectors-005.json` are checked on each toolchain of the build matrix (MSVC, MinGW-w64, GCC, Clang on WSL).
- **Risk with Triangle (R15)**: its circumcentres are ordinary floating-point operations. On the i686 Windows 2000 build, a default x87 FPU can give results that differ from x86-64 (SSE2). Mitigation: compile the i686 build with SSE2 floating point (`-mfpmath=sse -msse2`), and declare that switch as a per-case fallback in `fallbacks.json` (principle III). To be confirmed by the digest comparison of step 5 of the delivery order.

## R5 - Outline placement ("Evenly along the outline")

- **Decision**: walk the closed polygon by arc length; nail `k` sits at arc length `(k + 0.5) L / n` from the first vertex (mid-step offset, so no nail sits on the seam). Positions are linear interpolations on the segment. On a circle polygon this gives equal angular spacing.
- **Allocation between zones**: nails are shared between the selected contours (outer, each exclusion zone) in proportion to their length, with largest-remainder rounding, ties by contour index.
- **Minimum distance**: `n_z` is first capped at `floor(L_z / d_min)`. After placement, the check uses the Euclidean distance (chords at corners are shorter than the arc), and a nail that breaks it is dropped with reason `min_distance`.
- **Rationale**: equal arc length is the definition of "evenly along the outline" in the spec (FR-005).

## R6 - Edge placement (Canny and Sobel) and the edge weighting

- **Decision**: integer pipeline on the 8-bit raster, no floating point:
  - Gaussian: separable 5-tap `[1 4 6 4 1]`, sum 16 per axis, shift 8 after both passes.
  - Sobel gradients `gx`, `gy` on the blurred image; edge strength `m = min(255, (|gx| + |gy|) >> 2)` (a step from 0 to 255 gives 255).
  - Canny: non-maximum suppression with four sectors decided by integer comparisons (`2|gy| < |gx|` horizontal, `2|gx| < |gy|` vertical, else diagonal by the sign of `gx * gy`); hysteresis on `m` with the low and high thresholds (0-255), 8-connected, breadth-first from the strong pixels.
  - Sobel: no threshold; the edge strength `m` is used directly, with a fixed floor of 16 to drop noise (documented constant).
- **Outline weight**: for each outline sample (every 0.25 mm of arc length), `w = max edge strength within 2 px`; the placement mass is `ρ_e = α + w/255` with `α = 0.1`. Nails sit at the equal-mass quantiles of `ρ_e` along the outline (`F(s_k) = (k + 0.5)/n`). No randomness, so the seed is not used.
- **Rationale**: no library (ADR 0022 limits the backend dependencies to zlib and RapidJSON); integer arithmetic is bit-exact on every compiler; the quantile placement gives the "more nails where the edges reach the outline" behaviour of FR-009 without a random draw. `α = 0.1` keeps the rest of the outline covered (SC-007 needs at least a 2:1 ratio).
- **Alternative**: a floating-point Canny with `atan2` (rejected by R4).

## R7 - Density placement (the three methods)

- **Decision**: the density field is `ρ(p) = (1 - s) + s·d(p)` with `s = density / 100`, sampled on a working grid of at most 1024 × 1024 cells (box filter of the picture). `ρ` is floored at `0.02` for radii. If `ρ` is zero everywhere (white picture at 100 %), `ρ` becomes 1 and the report says `no_detail`.
  - **Blue noise**: best-candidate. Each new nail draws `K = 16` candidates from the cumulative distribution of `ρ` (inverse transform, one PRNG draw per candidate for the position inside the cell). Candidates closer than `d_min` to an accepted nail are discarded; the survivor farthest from its nearest accepted nail wins.
  - **Poisson disk**: Bridson's dart-throwing algorithm with a variable radius `r(p) = d_min · clamp(sqrt(ρ_max / ρ(p)), 1, 4)`, 30 candidates per active nail, active list processed in order.
  - **Voronoi halftoning**: weighted centroidal Voronoi (Lloyd) on the working grid: `N` sites initialised from the cumulative distribution of `ρ`, 10 Lloyd iterations, weights `ρ`, nearest-site search with the spatial grid. Then the sites are checked in index order against `d_min`; a conflicting site is dropped (reason `min_distance`).
- **Stopping**: the rejection methods stop after 50 consecutive iterations without an accepted nail; the report says `no_room` when fewer than requested are placed.
- **Target zones for density**: contours selected by the target checkboxes are placed with the same quantile method as edges, with mass `ρ` along the contour; the interior is placed by the method above on the pixels inside the support and outside the exclusion zones. The count is shared between the zones in proportion to their total mass (`∫ρ` along a contour, `Σρ·pixel area` inside), with the largest-remainder rule of R5.
- **Caps in the density placement** (decided 2026-11-22): a contour zone is capped at `floor(L / d_min)`, as in R5. The interior zone has no separate numeric cap: its share is placed by the method, and when the zone cannot take more nails the stop rule (50 consecutive failures) gives reason `no_room`. Nails left over by a zone are not moved to another zone; the report gives the placed count per zone.
- **Density 0 %**: `ρ = 1` everywhere; the three methods then only differ in their spacing pattern. The uniform requirement of US2 AS3 is met by the uniform field.
- **Rationale**: the three methods share one field and one rejection grid (the spatial grid of R9). Each is the textbook algorithm for its name; the spec only fixes their visible result.

## R8 - Mesh placement

- **Decision**:
  - **Adaptive grid**: a square lattice of spacing `s` on the frame's bounding box. A cell is refined once (into four cells of spacing `s/2`) when the mean edge strength `m` of its pixels is above 16. The nodes are the cell corners, deduplicated, kept when inside the support and outside the exclusion zones. A flat picture gives the plain lattice, so SC-008 holds.
  - **Delaunay triangulation** (option A, owner decision of 2026-11-22): the initial points are drawn by **Poisson-disk sampling** (Bridson, constant radius `s`, the same code as the density placement of R7) over the support minus the exclusion zones, with the seed of FR-013. Their Delaunay triangulation is refined by circumcentre insertion (Ruppert, Shewchuk 2002) until each triangle's edge length follows the target size `h(p) = s / sqrt(ρ(p))`, capped at `4·s`, where `ρ` is the density field of R7 floored at 0.02, and until each triangle's minimum angle is at least **20°** (the usual quality value of Triangle's `-q` option, to confirm at spike T002). A vertex that would create an edge shorter than `s` is dropped and counted with reason `min_distance`; refinement then continues (FR-011; decision of 2026-11-22, analysis H1). The nails are the vertices of the final triangulation. The triangulation is an intermediate: it is never stored or exported. The library is Triangle (R15).
  - **Count**: when the grid holds more nodes than requested, the spacing is increased by 2 % steps until the node count is at most the count (the minimum spacing is the requested `s`); the report gives the effective spacing. Nodes closer than `d_min` (spacing below the minimum distance) are dropped in row-major order (reason `min_distance`).
  - **Targets**: the mesh is an inner structure. Outer edge and Inner edges are disabled for it (data-model §1); Interior is required.
- **Rationale**: the count is a cap (FR-008) and the structure must stay whole; enlarging the spacing keeps the mesh regular, where taking the first N nodes would cut it in half. The spec says "the grid spacing" is the requested value, which holds whenever the count allows it.
- **Settled (2026-11-22)**: option A above. The earlier reading of the Delaunay mesh as an equilateral lattice is dropped. The adaptive grid stays a square grid.

## R9 - Distance queries and the spatial grid

- **Decision**: a uniform grid with cell size `d_min`, storing the indices of the accepted nails. A candidate is checked against the 3×3 cells around it (squared distances, `d² >= d_min²`, no `sqrt`). The grid is shared by all methods and by the final global check.
- **Rationale**: keeps 100,000 nails within the time budget of SC-005; rejection cost stays O(1) per candidate for the spacings used.

## R10 - Cancellation, progress, limits

- **Decision**: the existing progress callback type (`loomora_progress_fn`, `loomora_project.h`) is called every 1,000 candidate attempts or every 1,000 accepted nails, with `done` = accepted nails and `total` = requested count. A non-zero return stops with `LOOMORA_ERR_CANCELLED` and no output. The inner loops never run more than 1,000 attempts without a check, so a stop is answered within the 1 s of SC-005.
- **Limits** (`placement/limits.hpp`): count 5 to 100,000; raster side at most 4096; outline and each exclusion polygon at least 3 and at most 100,000 vertices; `params_json` at most 4096 bytes.

## R11 - Output and report

- **Decision**: the output is an array of `loomora_nail` records (the existing 88-byte C record, `kind` 1 boundary, 2 exclusion_boundary, 3 interior, `flags` 0), ids `1..N` in generation order. The report is a compact JSON object: `requested`, `placed`, `reason` (`none`, `no_room`, `min_distance`, `no_edge`, `no_detail`, `no_zone`), `effective_spacing_mm` (mesh only), and `placed_per_zone`.
- **Rationale**: `loomora_editor_add_layout` takes the same record, so the UI passes the array unchanged.

## R12 - Seed

- **Decision**: `seed` is a 64-bit value written in `compute.json` (`compute_nails.seed`, plan open point 5) as 16 lowercase hex digits (a string, so that no JSON reader rounds it). The UI draws the seed once, from system random bytes, when the Compute nails page first saves a value; the backend reads no random source. The same settings and seed reproduce the same nails (FR-013).
- **Rationale**: the backend stays free of clocks and random sources (spec 004 D5); the seed is a parameter like any other.

## R13 - Tests and tools

- **Decision**: Catch2 tests in `core/tests/placement/` (picked up by a glob, as the format tests are); reference values in `core/tests/vectors-005.json`, generated by `tools/gen_placement_vectors.py` (Python 3.8+, standard library) for the parts that have an independent formula (PRNG outputs, integer Gaussian and Sobel on small images, Canny on a 16 × 16 case, outline positions, zone allocation); property tests for the rest (minimum distance, exclusion zones, count cap, determinism over seeds 1 to 20); a 100,000-nail benchmark (`core/tests/bench_placement.cpp`) that records the time and the stop latency.
- **Why not golden images**: no screenshot is needed (principle V); the nails are the evidence, and their checks are numeric.

## R14 - Dependencies

- **Decision**: one dependency, Triangle (R15), in C, downloaded by the build (not stored in the repository). Nothing else is added. The C++11 standard library, the existing JSON reader (`format/json`) and the report type (`format/report.hpp`) are reused. ADR 0022 is amended by ADR 0032 (to write).
- **Rule applied**: a library is used when the need is not minor (research R6 to R9 keep Canny, the samplers, the lattices and the RNG as own code, with the reasons below).
- **Rationale**: ADR 0022 (zlib and RapidJSON only).

## R15 - Triangle for the Delaunay refinement

- **Decision** (owner, 2026-11-22): Triangle, by Jonathan Richard Shewchuk, is **downloaded at build time** from `http://www.netlib.org/voronoi/triangle.zip` into the build directory, and its C source and header are compiled **unmodified** as C in the backend library. Its source is never copied into the repository. The download uses CMake `FetchContent` with the SHA-256 of the archive pinned in the build, because the URL is plain HTTP: the checksum, not the transport, guarantees the content. The backend wrapper (`placement/delaunay_refine.cpp`) is ours.
- **Dimension**: Triangle is two-dimensional only. It cannot mesh a 3D support. 3D is outside spec 005 (requirements §3.6, disabled by spec 004). A 3D tetrahedral mesher would be a separate library and a separate decision, to verify then (TetGen, Shewchuk's 3D tool, has a separate licence that must be checked).
- **Why**: it is the reference implementation of the refinement of Ruppert and Shewchuk (2002), with exact geometric predicates (robust on degenerate inputs, such as aligned or cocircular points). Its refinement can be driven by a per-triangle criterion, which gives the sizing field of Q2 (to verify in the spike below).
- **Licence**: Triangle is copyrighted and not public domain. Its page says it "may not be sold or included in commercial products without a license". The owner has decided that the software is free and not used commercially (2026-11-22). That decision is the basis of the exception to the licence rule in the spec.
- **Risk 1, redistribution**: removed by the owner's choice. The project does not copy Triangle's source anywhere: the build downloads it from the author's site. The remaining risks are availability (the build needs the network, or a cached archive) and integrity (the pinned SHA-256 detects any change of the archive; a mismatch stops the build).
- **Risk 2, exit and output**: Triangle calls `exit()` and writes messages on errors. The wrapper must avoid those paths (for example by checking inputs first), without editing the downloaded source: an edited copy would be a derived work.
- **Risk 3, determinism**: see R4 (i686 floating point).
- **Alternatives rejected**:
  - umeshu (MIT, same algorithm): archived since 2017, depends on Boost, no sizing field.
  - geogram (BSD-3): requires C++17, which the backend (C++11, principle I) cannot use; no refinement found.
  - TriMe++ (BSD-3): uses OpenMP threads, and its method moves points instead of inserting circumcentres; the Voro++ it bundles has a licence with extra clauses.
  - CGAL: GPL or commercial licence.
  - delaunator-cpp: unmaintained for about eight years, no refinement (owner's rejection).
  - Qhull: licence classed as limited copyleft, no refinement.
- **Spike before ADR 0032**: (1) check in the Triangle source the hook that decides whether a triangle is refined by a size function (the `-u` user criterion; name to verify); (2) check how to avoid `exit()`; (3) digests of a reference mesh on x86-64 and i686.

## Open points for the owner

1. **Base branch**: answered 2026-11-22. Branch from `master`; `feat/winui3-functional-ui` is merged into `master` when the implementation starts.
2. **Triangle download** (R15): settled 2026-11-22 (build-time download from netlib, SHA-256 pinned). Nothing open.
3. **ADRs, to write on a `docs/` branch of `../loomora-docs` before the code**: ADR 0031 (determinism: no trigonometry, own generator, positions rounded to 1 µm) — answered yes; ADR 0032 (Triangle downloaded at build time; amends ADR 0022). The docs submodule has uncommitted changes, so no file is written there yet.
4. **Count rule** (R8): confirmed 2026-11-22 (spec Clarifications, Q5).
5. **Spike** (R15) before ADR 0032: tasks T001 to T006 of `tasks.md`. Settled on 2026-11-22 (the five open points of `graph.md`, recommended values applied): initial points by Poisson disk (R8); minimum angle 20° (R8, confirmed at T002); no edge shorter than `s` (FR-011); caps per zone in the density placement (R7). Still open until the spike: the exact name of Triangle's size callback and its error path (T002, T003).
