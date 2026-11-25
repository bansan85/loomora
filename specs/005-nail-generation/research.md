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
- **Minimum distance**: `n_z` is first capped at `floor(L_z / d_min)`; the count above the cap is dropped, not redistributed (decided 2026-11-25), and the report gives the placed count. After placement, the check uses the Euclidean distance (chords at corners are shorter than the arc), and a nail that breaks it is dropped with reason `min_distance`.
- **Frame limit** (decided 2026-11-25): each coordinate, in millimetres, of an outline or exclusion vertex must be at most 1,000,000 in absolute value; a vertex beyond it is refused with `LOOMORA_ERR_INVALID_ITEM` and the field name (`outline` or `exclusions`), and the limit itself is accepted.
- **Rationale**: equal arc length is the definition of "evenly along the outline" in the spec (FR-005).

## R6 - Edge placement (Canny and Sobel) and the edge weighting

- **Decision**: integer pipeline on the 8-bit raster, no floating point:
  - Gaussian: separable 5-tap `[1 4 6 4 1]`, sum 16 per axis. The two passes are unshifted (2D sum 256) and rounded once: `(S + 128) >> 8` (round half up). Borders: clamp to edge.
  - Sobel gradients `gx`, `gy` on the blurred image; edge strength `m = min(255, (|gx| + |gy|) >> 2)` (a step from 0 to 255 gives 255).
  - Canny: non-maximum suppression with four sectors decided by integer comparisons (`2|gy| < |gx|` horizontal, `2|gx| < |gy|` vertical, else diagonal by the sign of `gx * gy`); hysteresis on `m` with the low and high thresholds (0-255), 8-connected, breadth-first from the strong pixels. Ties and borders: a pixel is a maximum when `m >= ` the neighbour on the minus side, `m > ` the neighbour on the plus side and `m > 0`; a neighbour outside the image counts as 0. Hysteresis: weak when `m >= low`, strong when `m >= high`.
  - Sobel: no threshold; the edge strength `m` is used directly, with a fixed floor of 16 to drop noise (documented constant); the same floored value is used for the outline weight.
- **Outline weight**: the outline is sampled with a step `Δ = min(min_distance_mm, nail_diameter_mm) / 10` of the chosen layout, in integer micrometres. The number of samples is bounded: if `L / Δ` exceeds `MAX_SAMPLES = 1,000,000`, `Δ` is raised to `ceil(L / MAX_SAMPLES)` µm. For each sample, `w` is the largest floored edge strength `m` within a Euclidean distance of 2 px of the sample's pixel (the pixel mapping of R3). The placement mass is `ρ_e = (51 + 2w) / 510`, the integer form of `α + w/255` with `α = 0.1`, piecewise constant on `[jΔ, (j+1)Δ)`. Nails sit at the equal-mass quantiles, `F(s_k) = (2k + 1) / (2n)`, in integers. No randomness, so the seed is not used. Decided 2026-11-25: for the Canny detector, `w` is the largest hysteresis output (0 or 255) within that distance, not the magnitude `m`; for the Sobel detector, `w` is the largest floored `m`, as above.
- **Rationale**: no library (ADR 0022 limits the backend dependencies to zlib and RapidJSON); integer arithmetic is bit-exact on every compiler (only Triangle, R15, and the exact conversion of PRNG outputs use floating point); the quantile placement gives the "more nails where the edges reach the outline" behaviour of FR-009 without a random draw. `α = 0.1` keeps the rest of the outline covered (SC-007 needs at least a 2:1 ratio).
- **Alternative**: a floating-point Canny with `atan2` (rejected by R4).

## R7 - Density placement (the three methods)

- **Decision**: the density field is `ρ(p) = (1 - s) + s·d(p)` with `s = density / 100`, sampled on a working grid of square cells, at most 1024 × 1024 (box filter of the picture): the box side is `ceil(max(w, h) / 1024)` pixels, the grid is `ceil(w / box) × ceil(h / box)`, and a partial last row or column keeps its own pixels (decided 2026-11-25, with the raster tests of T016). `ρ` is floored at `0.02` for radii. If `ρ` is zero everywhere (white picture at 100 %), `ρ` becomes 1 and the report says `no_detail`.
  - **Blue noise**: best-candidate. Each new nail draws `K = 16` candidates from the cumulative distribution of `ρ` (inverse transform, one PRNG draw per candidate for the position inside the cell). Candidates closer than `d_min` to an accepted nail are discarded; the survivor farthest from its nearest accepted nail wins.
  - **Poisson disk**: Bridson's dart-throwing algorithm with a variable radius `r(p) = d_min · clamp(sqrt(ρ_max / ρ(p)), 1, 4)`, 30 candidates per active nail, active list processed in order.
  - **Voronoi halftoning**: weighted centroidal Voronoi (Lloyd) on the working grid: `N` sites initialised from the cumulative distribution of `ρ`, 10 Lloyd iterations, weights `ρ`, nearest-site search with the spatial grid. Then the sites are checked in index order against `d_min`; a conflicting site is dropped (reason `min_distance`).
- **Stopping**: the rejection methods stop after 50 consecutive iterations without an accepted nail; the report says `no_room` when fewer than requested are placed.
- **Target zones for density**: contours selected by the target checkboxes are placed with the same quantile method as edges, with mass `ρ` along the contour; the interior is placed by the method above on the pixels inside the support and outside the exclusion zones. The count is shared between the zones in proportion to their expected counts, decided 2026-11-25: `E_z = mean_ρ_z · M_z / d_min` for a contour zone (`M_z` its length in mm), and `E_z = mean_ρ_z · A_z / d_min²` for the interior (`A_z` its area in mm²). Both are dimensionless (a number of minimum-distance spacings or cells), so the zones are compared in one unit; the shares then follow the largest-remainder rule of R5.
- **Caps in the density placement** (decided 2026-11-22): a contour zone is capped at `floor(L / d_min)`, as in R5. The interior zone has no separate numeric cap: its share is placed by the method, and when the zone cannot take more nails the stop rule (50 consecutive failures) gives reason `no_room`. Nails left over by a zone are not moved to another zone, and the count above a contour cap is dropped (R5); the report gives the placed count per zone, and the placed total may be lower than requested.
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

- **Decision**: the existing progress callback type (`loomora_progress_fn`, `loomora_project.h`) is called every 1,000 candidate attempts or every 1,000 accepted nails since its last call, and once more at the end of the run unless nothing changed since its last call (so a run that reaches neither count is still reported once), with `done` = accepted nails and `total` = requested count. A non-zero return stops with `LOOMORA_ERR_CANCELLED` and no output. The inner loops never run more than 1,000 attempts without a check, so a stop is answered within the 1 s of SC-005.
- **Limits** (`placement/limits.hpp`): count 5 to 100,000; raster side at most 4096; outline and each exclusion polygon at least 3 and at most 100,000 vertices; `params_json` at most 4096 bytes.

## R11 - Output and report

- **Decision**: the output is an array of `loomora_nail` records (the existing 88-byte C record, `kind` 1 boundary, 2 exclusion_boundary, 3 interior, `flags` 0), ids `1..N` in generation order. The report is a compact JSON object (without any space character; the example of data-model.md section 4 has spaces for reading): `requested`, `placed`, `reason` (`none`, `no_room`, `min_distance`, `no_edge`, `no_detail`, `no_zone`; `none` means every requested nail was placed, otherwise the first cause met), `effective_spacing_mm` (mesh only), and `placed_per_zone` (only the zones selected for the run; an unselected zone is absent).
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
- **Licence**: Triangle is copyrighted and not public domain. The header of its source (archive triangle.zip, ADR 0032, Licence) says the program "may be freely redistributed under the condition that the copyright notices ... are not removed, and no compensation is received"; the sentence "may not be sold or included in commercial products without a license" is not in the archive. The owner has decided that the software is free and not used commercially (2026-11-22). That decision is the basis of the exception to the licence rule in the spec.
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
- **Spike findings (2026-11-25, tasks T001 to T004; Triangle 1.6; archive of 158,528 bytes, SHA-256 `1766327add038495fa3499e9b7cc642179229750f7201b94f8e1b7bee76f8480`, pinned in `core/CMakeLists.txt`)**:
  - **Archive and build (T001, T004)**: the archive holds `triangle.c` (16,006 lines), `triangle.h`, `showme.c`, `tricall.c`, `makefile`, `README` and `A.poly`; only `triangle.c` and `triangle.h` are compiled. The download is `FetchContent_MakeAvailable` (the archive has no `CMakeLists.txt`). That command needs CMake 3.14 or later, above the `cmake_minimum_required(VERSION 3.13)` of the root, which is not raised here. `triangle.c` is compiled in the static library `loomora_triangle`: C90 (`C_STANDARD 90` on that target only), with `TRILIBRARY`, `ANSI_DECLARATORS` and `NO_TIMER` defined, `SINGLE` undefined (REAL is `double`, R4), and `-Wall -Wextra -pedantic -ffp-contract=off` on GCC and Clang. `loomora_triangle` is linked privately into `loomora` and `loomora_shared`. Built with GCC 13.3.0 in WSL (`/home/legar/loomora-build/host-gcc-nail`, Release): `loomora`, `loomora_shared` and `loomora_tests` build, and `loomora_tests` passes (514 test cases, 3,150,062 assertions). Not built yet: MSVC, Clang, MinGW, i686.
  - **Warnings of `triangle.c` (T004)**: 13 warnings with the unmodified source (no `-Werror`):
    - `-Wunused-parameter`: `area` (l.1364, the default `triunsuitable`, excluded when `EXTERNAL_TEST` is defined) and `b` (l.3759).
    - `-Wsign-compare`: l.3949 and l.4349.
    - `-Wpedantic`, function pointer converted to an object pointer: l.8419 and l.9106.
    - `-Wunused-but-set-variable`: `collinear` (l.11707), `dummy` (l.13184 and l.13257).
    - `-Wmaybe-uninitialized` (at `-O3` only): `axtbclen` (l.5618), `aytbclen` (l.5660), `bxtcalen` (l.5715), `bytcalen` (l.5757).
    - Log: `/home/legar/loomora-build/host-gcc-nail.triangle.build.log`.
  - **Size criterion (T002)**: the user criterion is `triunsuitable`, `int triunsuitable(vertex triorg, vertex tridest, vertex triapex, REAL area)` (l.1364; the `EXTERNAL_TEST` prototype is at l.1359). It returns 1 when the triangle is too large and must be refined, 0 otherwise. It is called from `testtriangle()` (l.7304) only when `-u` is given (the switch sets `usertest` and `quality`), with `area = 0.5 * (dxod * dyda - dyod * dxda)` computed just before. `vertex` is a pointer to `REAL`, the coordinates first. The default body (l.1376 to 1395) is a demonstration test on the longest edge and is not used: the wrapper defines `EXTERNAL_TEST` for the compile of `triangle.c`, and provides `triunsuitable` itself with this signature and C linkage (`extern "C"`). The T004 build keeps the default body, so it has no external symbol.
  - **Minimum angle (T002)**: `-q` without a number sets `minangle` to 20.0 (l.3351); `-qN` sets N (l.3349). `goodangle` is `cos(minangle * PI / 180)` squared (l.3522 to 3528). This confirms the 20 degrees of R8.
  - **Switches of the wrapper (T003)**: the wrapper passes a constant string, never user text: `pq20uQ` (`p`: the PSLG of the support and its exclusion zones; `q20`: the minimum angle; `u`: the size criterion; `Q`: no terminal output). The other letters are outside the design: `a` (exit l.3370), `r` and `I` (exit l.3532, `reconstruct`), `F` and `i` (sweepline and incremental), `C` (checks), `D` and `L` (conforming Delaunay), `V` and `S` (statistics), `w` and `W` (weights).
  - **Exit paths (T003)**: `exit()` is called once, in `triexit()` (l.1418). `triexit()` has 42 call sites and `internalerror()` 11 (it prints a request for a bug report, then calls `triexit(1)`). There is no `abort()`, `assert()` or `stderr` use. The 38 `fprintf` lines are file output and are compiled out of the `TRILIBRARY` build, like `main()` (l.15682), the readers, the writers and `info()`/`syntax()`: the library writes its result into the `triangulateio` structure only.
  - **Exit paths reached with the switches above** (line numbers of the calls):
    - E1, `transfernodes()` (l.14113): fewer than 3 input vertices. Check C1.
    - E2, `trimalloc()` (l.1434): `malloc()` returns NULL. Not an input property; residual, see C5.
    - E3, `internalerror()` (l.11731, 11752, 11785 in `segmentintersection()`; l.12291, 12324 in `insertsegment()`, message "Unable to locate PSLG vertex"; l.11958 in `conformingedge()`; l.13420 in `splitencsegs()`, "Failure to split a segment"). Checks C2 and C3.
    - E4, `splitencsegs()` (l.13411 to 13412): "Ran out of precision", then `precisionerror()` (messages only) and `triexit(1)`. Checks C3 and C4.
    - Not reached with the fixed switches: `parsecommandline()` (l.3370 and 3532); `reconstruct()` (`-r`, l.11175 to 11654); `sweeplinedelaunay()` (`-F`, l.10846); `deletevertex()` (`SELF_CHECK`, not defined, l.8987 and 8998); `checkmesh()` and `checkdelaunay()` (`-C`); `formskeleton()` file branch (l.12500 and 12508).
  - **Messages in library mode**: the messages before E1 to E4 are printed on stdout without a test, then the process exits. With `Q` the other messages are silenced (the duplicate vertex warning of `divconqdelaunay()`, the "falls on existing vertex" warning of the refinement, the weight and PSLG warnings of `parsecommandline()`); the verbose output needs `-V`.
  - **Input checks of the wrapper (proposed for T062; each keeps a listed path unreachable or bounded)**:
    - C1 (E1): at least three distinct vertices, all coordinates finite; vertices closer than 1 µm are merged before the call (R4, rule 4).
    - C2 (E3): a valid PSLG: each segment at least 1 µm long; two segments meet only at a shared endpoint; no vertex lies on the interior of a segment; no segment is repeated; each contour is closed, simple and has at least three vertices; each exclusion zone lies strictly inside the support. One hole point per zone, strictly inside it and outside the others.
    - C3 (E3, E4): precision: `|x|` and `|y|` at most 10,000 mm, and every separation between vertices, or from a vertex to a segment, at least 0.001 mm. The ratio, about 10^7, leaves a wide margin in `double`. The real frame limit is to be checked against `data-model.md`.
    - C4 (E4): every corner of the PSLG has an interior angle of at least 60 degrees; a sharper corner is refused with a message. Triangle's own help text (`-h`, "Domains with Small Angles", l.2870) says that a small input angle can force triangles below the requested bound, which `-q` cannot remove. The 60 degrees is the usual sufficient condition for Ruppert-type refinement; to confirm in Shewchuk (2002) before the owner decides. Owner decision: a rule that refuses such an outline, or the residual risk of E4.
    - C5 (E2): the size function is finite and positive, and at least the spacing `s` on the support; the estimated triangle count (about area / s^2) stays under a fixed cap tied to the count limit (R10), so memory stays bounded.
    - C6 (all): the switch string is the constant above; the input has no point attributes, no regions and no triangulation to refine.
  - **Residual risk**: E2, and E4 when C4 is not applied, end the process: `triexit()` calls `exit()`, which the wrapper cannot intercept in the unmodified source. Options, none chosen: (A) the checks above only (the choice of risk 2); (B) compile `triangle.c` with `-Dexit=loomora_triangle_exit`, which renames the call in `triexit()` and the `exit` declaration of `<stdlib.h>` together, and define `loomora_triangle_exit()` in the wrapper to `longjmp()` back to a `setjmp()` around `triangulate()`, which then returns an error. The source stays untouched; the memory of the abandoned run must be freed or leaked, and the rename must be tested on every toolchain.
  - **Determinism (R4 check)**: Triangle calls `cos()` once per run, in `parsecommandline()` (l.3522), to set `goodangle` from the constant minimum angle. It is the only transcendental call on the refinement path; `cos` (l.15379) and `acos` (l.15497 to 15505) are in the verbose statistics. R4 rule 1 forbids transcendental functions in the placement. This call takes a constant input, so a libm difference is at most one ULP of `goodangle`, which can change a test only for a triangle whose angle lies on the bound. Owner decision: accept it, with the digest comparisons of T005 and T068 as evidence, or amend ADR 0031. `sqrt` (l.3526) is allowed by R4.
  - **Not verified**: the exit paths by running them (the list comes from reading the source, with the preprocessor conditions traced); the warnings and the digests on MSVC, Clang, MinGW and i686 (T005).

## Open points for the owner

1. **Base branch**: answered 2026-11-22. Branch from `master`; `feat/winui3-functional-ui` is merged into `master` when the implementation starts.
2. **Triangle download** (R15): settled 2026-11-22 (build-time download from netlib, SHA-256 pinned). Nothing open.
3. **ADRs, to write on a `docs/` branch of `../loomora-docs` before the code**: ADR 0031 (determinism: no trigonometry, own generator, positions rounded to 1 µm) — answered yes; ADR 0032 (Triangle downloaded at build time; amends ADR 0022). The docs submodule has uncommitted changes, so no file is written there yet.
4. **Count rule** (R8): confirmed 2026-11-22 (spec Clarifications, Q5).
5. **Spike** (R15) before ADR 0032: tasks T001 to T006 of `tasks.md`. Settled on 2026-11-22 (the five open points of `graph.md`, recommended values applied): initial points by Poisson disk (R8); minimum angle 20° (R8, confirmed at T002); no edge shorter than `s` (FR-011); caps per zone in the density placement (R7). Settled by the spike (2026-11-25, R15): the size callback is `triunsuitable`; its error path is `exit()` reached through `triexit()` (E1 to E4). The input checks C1 to C6 are proposed; the residual risk and the choice of option A or B are for the owner.
