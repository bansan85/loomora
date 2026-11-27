# Research: Path Computation (spec 006)

Phase 0 output. Each decision names the requirement it answers and the alternative that was rejected. Items marked **OWNER** are defaults chosen here: the owner may change them before tasks are written; the tests follow the decision recorded here.

## D1 - Algorithm and criterion

- **Decision**: iterative greedy line search (requirements §5.2, item 1). The error is the squared residual `E = Σ m_p r_p²` over the mask `m` (D2). A candidate segment with coverage `c_p` has gain `ΔE = Σ m_p (2 c_p r_p − c_p²)`; the best candidate is applied when `ΔE > 0`, then `r_p ← r_p − c_p` and `E ← E − ΔE` exactly.
- **Rationale**: every accepted line lowers the error, so SC-005 holds by construction; the arithmetic is exact in integers (D3); it is the "error reduction" of §5.2 step 3 made precise.
- **Alternative rejected**: the plain sum of covered darkness of §5.2 step 3. It favours long segments and does not guarantee that the picture improves.
- **OWNER**: the error threshold is reported as `100 × sqrt(E / E0)` (relative RMS error), so that the page's "Error threshold (%)" reads as a percentage of the initial error.

## D2 - Canvas, target and darkness

- **Decision**: the canvas pixel size is `e / k`, where `e` is the string diameter and `k` the pixels per string diameter of the resolution level (`k = 1` standard, `2` high_quality, `0.5` low_memory; requirements §6.1). The canvas covers the bounding box of the frame, centred on the frame origin (spec 002, FR-015). The target is given as RGBA8 (D11). The backend applies the image's adjustments from `compute.json` to it at job creation, with `core/src/image_ops`, as the editor applies them (decided 2026-11-25). It is then converted to luma, resampled to the canvas by box filter, and converted to darkness (the automatic inversion for a dark support is applied once, here): `d = 1 − L` on a light support, inverted on a dark support (requirements §4, automatic inversion). The contrast page value `p` (ADR 0025: -100 to 100, default 0) gives the multiplier `c = 1 + p / 100` (0 to 2, neutral at 0; decided 2026-11-25), and `d' = clamp(0.5 + c (d − 0.5), 0, 1)`. The mask `m_p` is 1 when the pixel centre lies inside the outline and outside every exclusion (scanline fill over the region polygons computed by the Clipper2 port, D17).
- **Fixed point**: residuals and coverage are Q16 integers (1.0 = 65536).
- **Decided 2026-11-25**: the light/dark support rule follows requirements §4.2 as written: on a light support darkness is 1 minus the luminance; on a dark support the target is inverted, once. Vectors are frozen with one case per support colour.

## D3 - Integer geometry, determinism

- **Decision**: positions are converted once to integer micrometres (rounded half away from zero). Admissibility, coverage, ordering and the mask use int64 micrometre arithmetic. Tangent points and tangent lengths are computed in double only for the string budget; they are compared after rounding to micrometres.
- **Rationale**: the same request gives the same sequence on the same platform and toolchain (FR-014, SC-004); the independent Python generator (D13) can reproduce it exactly.
- **Alternative rejected**: floating-point scoring. It makes ties and near-ties depend on compiler and CPU, so the vectors cannot be exact.
- **Predicates in double**: the nanoflann distances and the Clipper2 results keep a 1 µm safety margin, so that a rounding difference cannot change a decision (D6). The Clipper2 offset may use floating point internally (to verify in spike S-CL1); the offset is therefore enlarged by 1 µm (D6).
- **Scope of the claim (Clarifications, 2026-11-22)**: determinism holds on each platform and toolchain. Differences between targets are reported to the owner (D19).

## D4 - Coverage of a segment

- **Decision**: the segment is the tangent segment between the two effective circles (radius `R_nail + e/2`, requirements §6.2), not the chord. A pixel is covered when its centre lies within `e/2` of the segment (integer squared-distance test over the segment's bounding band); its coverage is the page transparency `α` in Q16.
- **Rationale**: the drawn string follows the physical string, and the same tangent geometry gives the length used for the budget.
- **Alternative rejected**: centre-to-centre chords. They ignore the winding around the nails and give wrong lengths.

## D5 - Winding state, tangents and length

- **Decision**: the greedy state is `(nail, rotation)`, rotation CW or CCW (requirements §6.3). For a pair of nails and a pair of rotations there is one tangent (same rotation: external, different: internal; §6.2). From state `(i, r_i)` the candidates are `(j, r_j)`: two per other nail. Each sequence record is one nail visit with its rotation (spec 002, `sequence.bin`). The string used by a candidate is the tangent length plus the arc around the current nail, from the arrival point to the departure point in the current rotation.
- **Start**: the first nail of the layout (or the nail named in the request), rotation CW **(OWNER)**.
- **Internal tangents** exist only when the centres are farther apart than the sum of the effective radii; a pair without an internal tangent gives no internal candidate.

## D6 - Admissibility (static, precomputed)

- **Decision**: a candidate `(i, r_i, j, r_j)` is admissible when all of these hold: the centre distance of `i` and `j` is at least the minimum step (D12, spec 006 Assumptions); the tangent exists; the tangent segment widened by `e/2` lies inside the outline and crosses no exclusion boundary; no other nail (any kind) lies within its widening (distance from the nail centre to the segment less than the nail radius plus `e/2`). The result is a bitset of `N² × 4` bits.
- **Implementation**: nails are prefiltered with a nanoflann radius query around the segment midpoint (conservative radius); the exact test uses the 1 µm margin of D3. The widened tangent is a rectangle built by the Clipper2 offset (open path, butt ends, offset `e/2 + 1 µm`) and tested against the allowed region (Clipper2 difference, empty means inside). The relation is symmetric, so each unordered pair is computed once for its four rotation pairs.
- **Rationale**: admissibility does not change while the computation runs, so it is done once (FR-002). Size: 1,000 nails need 0.5 MB.
- **Dynamic part**: the string budget (D5) only, checked when a candidate is selected.

### Spike S-P1 result

Status: measured by T041, 2026-11-25, in WSL (`~/loomora-build/t041/`), spike `core/tests/path/spike_admissibility.cpp` (not registered with ctest). Nothing else changed.

- **Setup**: outline a 360-gon of radius 500 mm; two rectangular exclusions inside the nail circle (x from -150 to -110 mm and from 110 to 150 mm, y from -20 to 20 mm); nails evenly on a circle of radius 240 mm, nail radius 1 mm; string diameter 0.2 mm; minimum step 2 mm (a spike value: the layout's `min_distance_mm` has no value in the requirements). Time is the constructor plus `build_step` until complete, one process per size.
- **Compiler and flags**: g++ 13.3.0 (Ubuntu 13.3.0-6ubuntu2~24.04.1), `g++ -std=c++11 -O2 -DNDEBUG`. Sources: `core/src/path/admissibility.cpp`, `geometry.cpp`, Clipper2 fork `clipper.engine.cpp`, `clipper.offset.cpp`, `clipper.rectclip.cpp`; nanoflann as a system include.
- **Machine**: WSL2 (kernel 6.18, x86_64), `nproc` = 8. The build is single-threaded (user time equals wall time).
- **Results**:

| nails | pairs | build time | VmHWM after build | table (bits) | admissible entries |
|---|---|---|---|---|---|
| 250 | 31,125 | 1.31 s | 4.0 MB (3.8 MB before) | 250,000 (31 KB) | 170,220 |
| 1,000 | 499,500 | 9.23 s | 4.6 MB (3.8 MB before) | 4,000,000 (0.5 MB) | 475,184 |
| 10,000 | 49,995,000 | not completed: 240 s budget reached at 1,846,272 pairs (3.7 %) | 54.0 MB (4.1 MB before) | 400,000,000 (50 MB) | not counted |

- **10,000 nails**: one run, stopped by the 240 s budget (more than 60 s, so not run to completion). The first 3.7 % of the pairs took 0.130 s per 1,000 pairs. Extrapolated linearly, the full build would take about 1.8 h (about 6,500 s). This is a rough figure: the first pairs are those of the first nails, and the chord mix is not uniform.
- **Memory**: VmHWM from `/proc/self/status` (peak resident set size of the process). The admissibility builder does not build the candidate heaps (D7 builds them in the greedy). Their upper bound is the admissible entry count times 80 bytes (size of a candidate entry, field for field with `greedy.cpp` `Candidate`): 13.6 MB for 250 nails and 38.0 MB for 1,000 nails. Not measured for 10,000 nails.
- **Scaling**: 250 to 1,000 nails multiplies the build time by 7.0 (pairs by 16). The build is superlinear in the nail count: each radius query returns a number of nails that grows with N.
- **Density**: nails 1 mm in radius on a 240 mm circle are spaced about 6.0 mm (250), 1.5 mm (1,000) and 0.15 mm (10,000) apart, so the nails overlap from 1,000 nails on. The 1,000 and 10,000 figures measure the cost of the builder, not a realistic layout.
- **4 s rule**: the 250-nail build takes 1.31 s, below 4 s. The rule is met and Clipper2 is kept.

## D7 - Selection: exact lazy greedy

- **Decision**: each state keeps a max-heap of its admissible candidates keyed by an upper bound of `ΔE`. Popping the top, re-evaluating it on the current residual, and accepting it only when it still beats the next key gives the exact full-scan argmax. Ties: larger `ΔE`, then the smaller nail index in layout order, then CW before CCW.
- **Why it is exact**: `ΔE = Σ m (2 c r − c²)` has derivative `2c ≥ 0` in `r`, and every update subtracts a non-negative `c`, so a candidate's `ΔE` never grows.
- **Test**: lazy and full scan give identical sequences on every vector and on random small instances.
- **Performance target**: 3,000 lines over 250 nails within 10 s on the reference bench (SC-001, requirements §5.3). Not yet measured: spike S-P1 measures it (plan step 8). If it fails, next steps are a tighter inner loop on the coverage test, then fewer candidates per state. No threads in the backend (D8).

## D8 - Job API: pull-based, bounded advance

- **Decision**: a job is created from a request, then advanced by the caller. `loomora_path_job_advance(job, max_lines, cb, user)` runs at most `max_lines` lines (admissibility is also built in bounded chunks), calls `cb(done, total)` after each preparation block (with 0 lines) and after each line, and stops with `LOOMORA_ERR_CANCELLED` when `cb` returns non-zero; the lines drawn stay. The UI calls it from a worker thread in a loop.
- **Why**: each line costs milliseconds, so Stop takes effect within one second (SC-006); the backend starts no thread; advancing `1` then `1` then ... gives the same result as advancing `N` (tested).
- **Deviation check**: the spec 004 convention (every long call has progress and cancel callbacks) holds, because the callback is on `advance`.

## D9 - Resolution level and memory

- **Decision**: the request names a level. The job uses the highest level not above the requested one whose canvas fits `available_bytes`, which the UI reads from the system (requirements §6.1, FR-013). The level used is in the progress and in the result settings. Canvas bytes: `N_x × N_y × 4` (residual) plus `N_x × N_y / 8` (mask) plus one row of coverage scratch, plus the admissibility bitset and the candidate heaps (upper bound, D6 and D7). The memory check refuses a computation whose estimate does not fit `available_bytes`.
- **Not a fallback** in the constitution's sense (principle III): it depends on memory, not on a platform, compiler or version, so it is not declared in `fallbacks.json`.

## D10 - Result creation

- **Decision**: `loomora_editor_add_result` (spec 002, exists) stores the result. Steps: one `start` record, then one `segment` record per nail visit, rotation in `ccw`, `spool_index` 0, `level` 0, `levels` false; the sequence is left open at the last nail (spec 002 allows an open spool). Spool selection: `[{spool, length_mm}]` with `length_mm` the length used, rounded up to the millimetre by the backend, in `loomora_path_job_result_json` (constitution II: the UI does not round or build the result object). Images: `[{image}]`. Settings: the JSON object of D14 (full profile only; the writer drops it on light export). Thumbnail: a PNG encoded by the backend from its own drawing (`loomora_path_job_thumbnail_png`), with zlib (ADR 0022): 256 px, then 128 px, then 64 px while the PNG is larger than 64 KiB. The UI stores the bytes and holds no size rule (constitution II; analysis CONST-2). The encoding is deterministic: the same job gives the same bytes.
- **Name**: the page's Name field, checked by the backend (non-empty, at most 256 bytes). **created_at**: the UI clock (the backend reads no clock).

## D11 - Target input

- **Decision**: the backend does not decode PNG; it encodes the thumbnail itself with zlib (D10). No third-party code beyond zlib, RapidJSON, Clipper2 and nanoflann (ADR 0022 and ADR 0031); spec 004 keeps decoding in system services. The UI decodes the image's target entry (spec 002, `target`) and passes RGBA8 pixels with their size. The backend checks that the raster aspect ratio matches the frame bounding box within 1 %; otherwise `LOOMORA_ERR_INVALID_ITEM` names `target`.

## D12 - Limits and open rules

- **Nails**: no fixed limit (owner decision, 2026-11-25). The path is quadratic in nails (spec 005 can create up to 100,000): a computation whose canvas and admissibility do not fit in `available_bytes` is refused with `LOOMORA_ERR_NO_MEMORY` (D9).
- **Lines**: 1 to 100,000 (the page's range).
- **Minimum step**: the layout's `min_distance_mm`, stored in `compute.json` (ADR 0029; single home; spec 005's claim that it is a spec 002 field is to be corrected, task T013). Requirements §3.4 names the rule without a value. **OWNER**.
- **Sharp angles**: no deflection limit at a nail in this version (requirements §6.2 mentions slipping at sharp angles but gives no value). **OWNER**.
- **Repeats**: the same chord may be woven again; the physical string allows it. **OWNER**.
- **Score**: `ΔE` is not divided by the length. **OWNER**: an alternative is the gain per millimetre of string, which favours efficient lines.

## D13 - Reference vectors and checkers

- **Decision**: `tools/gen_path_vectors.py` (Python 3.8+, standard library) implements the same integer rules independently and writes `core/tests/vectors-006.json`: small layouts (6 to 24 nails), canvases of 32 to 128 pixels, with the expected steps, the stop reason and the final error. Catch2 tests compare the backend's output to these vectors exactly.
- **Second checker (SC-002)**: `tools/check_path_sequence.py` (standard library) is a second, independent implementation of the admissibility rules of D6. It reads a saved `.loomora` file (the `sequence.bin` record layout of spec 002, `contracts/project-format.md` §5.1, in the archived spec under `docs/implementation/`, which needs the docs submodule), rebuilds the geometry from the frame, layout and spool, and reports any step that breaks FR-002.

## D14 - Settings of a result (full profile)

- **Decision**: a JSON object: `algorithm` "greedy-line-search", `algorithm_version` 1, `mode` "photo", `engine` "cpu", `resolution` (`standard`, `high_quality`, `low_memory`), `resolution_used`, `pixels_per_string`, `transparency`, `contrast`, `string_diameter_mm`, `line_limit`, `max_length_m`, `error_threshold_pct`, `min_step_mm`, `start_nail`, `start_rotation`, `seed` null, `stop_reason`, `lines`, `length_mm`, `initial_error`, `final_error`, `clipper2_commit` (the pinned commit of the port), `backend_version`.
- **Rationale**: spec 002 leaves `settings.json` free; this makes a result explainable and reproducible (User Story 4).

## D15 - Spool and engine mapping

- **Decision**: one spool per computation (Start is disabled with the reason when the page selection is not exactly one; the list is multi-select on the prototype). Its colour becomes the result's colour; its `diameter_mm` and `opacity` are the defaults of the page's string diameter and transparency (the page values are used by the computation). Engine `auto` and `cpu` run on the CPU; `gpu` is refused by the backend (`LOOMORA_ERR_INVALID_ITEM`, field `engine`) and disabled on the page.
- **Open point (OWNER)**: keeping the page's string diameter separate from the spool's `diameter_mm` gives two sources of truth. If the owner prefers one, the page field goes read-only and shows the spool value.

## D16 - External libraries (superseded in part by D17)

- **Decision**: two third-party libraries, pinned as git submodules in the pattern of ADR 0022, listed by ADR 0031:
  - **Clipper2, the owner's fork `bansan85/Clipper2`**, with a C++11 port of the whole library (D17). Integer polygon operations on `int64` coordinates, which are the micrometres of D3. Used for: the allowed region (outline minus exclusions, difference); the widened tangent segment (open path, butt ends, offset `e/2 + 1 µm`); the containment test of that rectangle in the region (difference empty).
  - **nanoflann** (BSD 2-Clause, header-only, C++03 compatible). A k-d tree over nail centres for radius queries; it prefilters the nail-blocking test (D6).
- **Replaced**: Clipper 6.4.2 (C++98, obsolete according to its author; no C++11 port needed, but no further updates).
- **Pinned**: `third_party/clipper2` and `third_party/nanoflann`, at a commit verified at pin time (licence file and the C++11 port checked in the tree, not assumed). The Clipper2 port builds as a separate static C++11 target `loomora_clipper2` (`cmake/loomora_clipper2.cmake`), like `loomora_zlib`; nanoflann is a SYSTEM include of `loomora`.
- **Considered and not chosen**: Clipper 6.4.2 (C++98, no further updates); Boost.Geometry (large to vendor; its Windows 2000 MinGW build is an unknown risk); CGAL (C++14 or later, GMP); GEOS (LGPL, large C API, more than needed); Clipper2 upstream as is (C++17, not compatible with the C++11 rule of the backend).
- **Reused from the repository, not re-implemented**: the RapidJSON wrapper `core/src/format/json/json_in.hpp` and `json_out.hpp` for requests and settings; the model `frame`, `layout`, `spool`, `result`; `ProjectEditor::add_result` and `encode_sequence` (sequence codec) to store the result; `loomora_progress_fn` and the `LOOMORA_ERR_*` codes; Catch2 (`third_party/catch2`) for the tests; `std::priority_queue` for the lazy selection; `std::vector<bool>` for the admissibility bitset.
- **Kept as our code** (no library fits): the tangents and winding arcs (D5), the coverage band of a segment on the canvas (D4), the scanline fill of the mask (D2), the box resampling of the target, the darkness and contrast, the preview drawing, the greedy selection (D7), the job state machine.
- **Build scope**: the backend is shared by every bridge and CLI (`bridge/jni`, `bridge/wasm`, `cli/loomora`), so the libraries must compile on every target of FR-020 (tasks T026 to T032 and T082).

## D17 - C++11 port of Clipper2 (FR-022, FR-023, Clarifications 2026-11-22)

- **Decision**: the whole Clipper2 library is ported to C++11 on a branch of the owner's fork, with the fewest possible changes to the upstream sources. Each change keeps the algorithm, the `int64` coordinate type and the public interface used by the path computation; each change is a commit of the fork with its reason.
- **Acceptance** (FR-022, `contracts/clipper2-port-acceptance.md`): on the test corpus (the official Clipper2 test suite plus the reference cases of the path computation), the port gives the same polygons and the same vertex order as the official C++17 Clipper2 at the same upstream commit; each coordinate may differ by at most 1 µm. The reference outputs come from the official C++17 build on the host; the harness written before the port (plan step 1) fails until the port exists.
- **Spike S-CL1 (to do before the port)**: inventory of the C++14/17 constructs of the fork (language and library); list of the Clipper2 calls used by the path computation and their exact names in the fork (the names are not assumed here); size of the change; licence check. The result is added to this decision and shown to the owner before the port starts.
- **Rationale**: the owner's instruction (the C++11 port of Clipper2 is part of the spec); a port of the whole library is easier to justify and to test than a partial one (Clarifications).
- **Alternatives rejected**: a partial port of the used functions only (rejected by the owner, FR-023); Clipper 6.4.2 (no C++11 work, but obsolete); a rewrite of the operations by hand (more code to prove, no reference to compare with).

### Spike S-CL1 result

Status: done (T021), read-only, 2026-11-25. Base: fork branch `cpp11` = `origin/main` = `884ba82` (upstream commit of 2026-06-26), working tree clean. Nothing was committed, written or checked out in the fork. Checks: grep over the 11 library files, and `g++` 13.3 (WSL Ubuntu 24.04) with `-fsyntax-only` (no output file) in four configurations (default, `CLIPPER2_HI_PRECISION`, `USINGZ`, both). The host clang 23 cannot run the C++11 check: its MSVC standard library refuses C++11 mode.

**1. Scope (FR-023 "whole library")**

- `CPP/Clipper2Lib/`: 8 headers (4,098 lines) and 3 sources (5,591 lines), 11 files, 9,689 lines. Headers: `clipper.core.h` 1,362, `clipper.export.h` 833, `clipper.engine.h` 767, `clipper.h` 794, `clipper.offset.h` 138, `clipper.minkowski.h` 118, `clipper.rectclip.h` 80, `clipper.version.h` 6. Sources: `clipper.engine.cpp` 3,436, `clipper.offset.cpp` 1,126, `clipper.rectclip.cpp` 1,029.
- Outside the library: `CPP/Tests/` (18 files, 3,319 lines), `CPP/Utils/`, `CPP/Examples/`, `CPP/BenchMark/` (3,845 lines together), `DLL/` (Windows wrapper). Proposal: the port covers `Clipper2Lib/` only; the tests and tools stay on C++17. To confirm with the owner.
- `CPP/CMakeLists.txt` forces `CMAKE_CXX_STANDARD 17` (lines 5-8); the loomora target sets 11 itself (T024).
- `CLIPPER2_USINGZ` defaults to ON, so the same sources also build `Clipper2Z` (`USINGZ` branches). `CLIPPER2_HI_PRECISION` defaults to OFF. Both are in the matrix below.

**2. C++14/17 constructs in `Clipper2Lib`**

Compiler result: C++17, default configuration: 0 errors, 0 warnings with `-Wall -Wextra`, and 0 errors with `-pedantic-errors`. C++11, default configuration: 74 error lines (57 for C++14). Over the four configurations: 128 distinct error lines in the library files. Several errors are cascades (one missing include and one C++17 `if constexpr` produce dozens of messages), so the error count overstates the work.

Language features (grep, then compiler):

| Construct | Standard | Lines | Where (file: line) |
|---|---|---|---|
| `if constexpr` | C++17 | 11 | core.h 148, 202, 432, 585, 1061, 1078, 1120, 1145, 1159, 1264; clipper.h 504 |
| `std::is_integral_v`, `std::is_floating_point_v` | C++17 | 16 | core.h 148-149, 202-203, 432-433, 585, 945, 1049, 1051, 1061, 1078, 1120, 1145, 1159, 1264 |
| `static_assert` without message | C++17 | 1 | core.h 945 |
| `[[maybe_unused]]` | C++17 | 1 | core.h 95 |
| structured binding `const auto [a, b]` | C++17 | 1 | offset.cpp 251 |
| generic lambda `(const auto&)` | C++14 | 9 | core.h 562, 566, 601; engine.h 504, 579; clipper.h 165, 185, 787; engine.cpp 767 |
| lambdas `wide` and `mid` returning int64 or double under `if constexpr` (deduced return) | C++14/17 | 2 | core.h 1059-1063, 1118-1122 |
| `constexpr void` | C++14 | 1 | clipper.h 340 (`MakePathGeneric`, not instantiated by the default build) |
| struct with default member initialisers, built with `return {...}` | C++14 | 1 | core.h 741-742 (`UInt128Struct`), return at core.h 761 |

Library names:

| Name | Standard | Lines | Where (file: line) |
|---|---|---|---|
| `std::make_unique` | C++14 | 9 | engine.h 485, 555, 560; engine.cpp 718, 759, 876, 1034, 1105; offset.cpp 369 |
| `std::common_type_t`, `std::remove_const_t` | C++14 | 2 | core.h 947, 1143 |
| `std::void_t` | C++17 | 1 | core.h 124 |
| `std::clamp` | C++17 | 7 | core.h 1138, 1140, 1147, 1148, 1152, 1153 (HI_PRECISION only); engine.cpp 2635 (default build) |
| `std::optional`, `#include <optional>` | C++17 | 2 (+4 uses) | clipper.offset.h 15; offset.cpp 926-936 |
| `emplace_back` return value used as a pointer (C++17 for `vector` and `deque`) | C++17 | 5 | engine.h 485, 555, 560; rectclip.cpp 328, 339 (`std::deque`, rectclip.h 47) |
| `std::numeric_limits` with no library header including `<limits>` | C++11 fix | 1 include | core.h, engine.h 662, engine.cpp 116-145, 2370 (builds in C++17 only through transitive includes) |

Checked and absent (grep and compiler): auto return type deduction of functions, init-capture lambdas, `[*this]`, `decltype(auto)`, fold expressions, inline variables, `template<auto>`, nested namespace definitions, binary literals, digit separators, `[[nodiscard]]`, `std::string_view`, `std::variant`, `std::any`, `std::byte`, `std::filesystem`, `std::size`/`data`/`empty`, `std::enable_if_t`, `std::exchange`, `std::integer_sequence`, `std::shared_mutex`. Valid in C++11 and used: `noexcept`, `override`, `alignof`, variadic templates, `= default`, `nullptr`, `enum class`, `static_assert` with message (engine.h 260, 267), `std::max_align_t` (engine.h 260, 267; engine.cpp 911), single-return `constexpr` operators (engine.h 41, 46).

Toolchain-specific, not C++14/17: `_Pragma("clang fp contract(off)")` (core.h 28-32, used by 15 `CLIPPER2_NO_FP_CONTRACT` sites; GCC has no equivalent and needs `-ffp-contract=off`); `__int128_t` under `__SIZEOF_INT128__` (core.h 773, 800; no pedantic error with g++); intrinsics `emmintrin.h` on x86_64 (core.h 34-36) and `intrin.h`, `arm64_neon.h` on MSVC (core.h 40-44).

**3. Clipper2 calls used by the path computation** (all in `namespace Clipper2Lib`; `#include "clipper2/clipper.h"` brings the rest)

| Need (D16) | Name in the fork | Location and signature |
|---|---|---|
| Integer points and paths | `Point64` (= `Point<int64_t>`), `Path64`, `Paths64`, `Rect64` | core.h 265, 287, 289, 313; `Point(const T2 x_, const T2 y_)` core.h 218 |
| Region = outline minus exclusions | `Difference(const Paths64&, const Paths64&, FillRule)` | clipper.h 112 (via `BooleanOp`, clipper.h 22) |
| same, engine level | `class Clipper64`: `AddSubject(const Paths64&)`, `AddClip(const Paths64&)`, `bool Execute(ClipType, FillRule, Paths64& closed_paths)` | engine.h 583; 593, 601; 606 (open-path overload 613) |
| enums | `ClipType::Difference`; `FillRule::EvenOdd, NonZero, Positive, Negative` | engine.h 32; core.h 130 |
| Containment of the widened rectangle (difference empty) | no dedicated function: `Difference(rect, region, fill).empty()` | not suitable: `PointInPolygon(const Point<T>&, const Path<T>&)` (core.h 1277, one point, enum at 1274); `Path2ContainsPath1` (clipper.h 716, one path in one path) |
| Open-path offset with butt ends (tangent segment, delta `e/2 + 1 um`) | `class ClipperOffset`: `explicit ClipperOffset(double miter_limit = 2.0, double arc_tolerance = 0.0, bool preserve_collinear = false, bool reverse_solution = false)`, `void AddPath(const Path64&, JoinType, EndType)`, `void Execute(double delta, Paths64& sols_64)` | offset.h 32; 98; 109; 113 |
| enums | `EndType::Butt` (`enum class EndType {Polygon, Joined, Butt, Square, Round}`); `JoinType` | offset.h 23, 19 |
| one-call form | `InflatePaths(const Paths64&, double delta, JoinType, EndType, double miter_limit = 2.0, double arc_tolerance = 0.0)` | clipper.h 132 |
| errors | `ClipperBase::ErrorCode()`; `ClipperOffset::ErrorCode()`; `Execute` returns `bool` | engine.h 399; offset.h |
| output settings (change vertex order if touched) | `PreserveCollinear`, `ReverseSolution` | engine.h 400-402; offset.h constructor |
| scanline or fill helper | none exported. The sweep is private to `ClipperBase` (engine.h 290 onward); `StripeIndex::PointInPolygon` (engine.h 76) is an internal accelerator | the mask fill (D2) stays our code and reads the `Paths64` result |
| area, orientation (if needed) | `Area(const Path<T>&)`, `IsPositive` | core.h 892, 925 |

**4. Size of the change (estimate, not a diff)**

- About 65 lines changed and 15 added, in 7 of the 11 files (`clipper.core.h`, `clipper.engine.h`, `clipper.h`, `clipper.offset.h`, `clipper.engine.cpp`, `clipper.offset.cpp`, `clipper.rectclip.cpp`), about 1% of the 9,689 lines.
- By category: includes 2 (add `<limits>`, remove `<optional>`); `std::is_*_v` 16 lines, 11 of them `if constexpr` (one-line change: `if constexpr (X)` becomes `if (X)`, valid when both branches compile for every `T`, to confirm in the four configurations); `void_t` 1 line + 4 for a `voider` helper; generic lambdas 9 (give the parameter type, e.g. `Point<T2>`, `Path<T>`, `std::unique_ptr<PolyPath64>`); `make_unique` 9 (`std::unique_ptr<T>(new T(...))`); `clamp` 7 (+5 for a `Clamp` helper); `optional` about 5 (`std::unique_ptr`); `emplace_back` 5 sites (two statements each, +5); structured binding 1 (+1); `common_type_t`/`remove_const_t` 2; `static_assert` message 1; `[[maybe_unused]]` 1; `UInt128Struct` 2; `constexpr void` 1; `wide` and `mid` 2 (one trailing return type each with `std::conditional`).
- No-reindent rules: keep each `if constexpr` on its line (no tag-dispatch overloads, which move bodies); `#if CLIPPER2_HI_PRECISION` and `#ifdef USINGZ` blocks keep their content and indentation; helpers go above the function they serve; `emplace_back` becomes two statements at the same indent; generic lambdas keep their bodies.

**5. Licence (ADR 0031)**

- `LICENSE` at the fork root, first line: "Boost Software License - Version 1.0 - August 17th, 2003". The README badge says Boost_1.0; the headers give `https://www.boost.org/LICENSE_1_0.txt` and "Angus Johnson 2010-2025".
- Allows use, reproduction, modification, distribution and sublicensing, commercial use included. The C++11 port is a derivative work, and linking it into the product (static target `loomora_clipper2`) is allowed. Object-code distribution needs no notice.
- Conditions: the copyright notices and the licence text stay in every copy of the source, the port included (the file headers and the root `LICENSE` are kept). ADR 0031 can record "Boost Software License 1.0" instead of "expected".
- The fork history holds upstream commits by other authors under the same licence; no extra notice is needed beyond the file headers.

**6. Three main risks of the C++11 port**

1. Exact floating-point code. The exact sign predicate (`CrossProductSignExact`, core.h 941 onward, with `std::fma`, `std::ldexp`, `std::ilogb`) and the rounding (`RoundToInt64`) assume no FMA contraction and IEEE doubles. `_Pragma("clang fp contract(off)")` is clang-only and its support in clang 3.4 is unverified; GCC needs `-ffp-contract=off` on `loomora_clipper2` (T024). The fork has no x87 handling, so the i686 targets (T026, T027) can differ silently from the C++17 reference (FR-022, D19).
2. Restructured `if constexpr` and lambdas (about 25 lines). The change is line-local, but the discarded branches become compiled for every type, so each branch must be valid for all instantiations. The path computation uses only `Paths64` in the default build; the double path (`PathsD`, `ClipperD`, `InflatePaths` on `PathsD`), `USINGZ` and `HI_PRECISION` are not exercised by loomora's tests, so the acceptance corpus (T016) must cover them.
3. Verification gap and the Mavericks floor. The C++11 compile cannot run on this host (the MSVC standard library rejects C++11), and g++ errors cascade (74 lines in the default build). The owner's `clang++ -std=c++11 -pedantic-errors` needs an installed libc++ or libstdc++, and is not done here. On the D18 floor (clang 3.4 with Xcode 5.1 libc++), `<optional>`, `std::max_align_t` and the clang pragma are unverified. `<optional>` is included by `clipper.offset.h`, which every consumer includes, so it must be removed in the port itself, not only for Mavericks.

**Open items for the owner**

- Confirm the scope: `Clipper2Lib/` (11 files) is "the whole library", and the tests and tools stay on C++17.
- Confirm that the `USINGZ` variant (same sources, built by default upstream) is part of the port.
- T022 starts from `cpp11` at `884ba82`, which is upstream `main`, not a port commit yet.

- **Port base** (validated by the owner, 2026-11-25): commit 884ba82, the head of the fork's `main`. The fork has no commit of its own; the port starts from it on the local branch `cpp11`.

## D18 - macOS Mavericks floor (FR-020, FR-021)

- **Decision**: the floor is clang 3.4 of Xcode 5.1 with libc++, the toolchain shipped with Mavericks. The Mavericks build and the Mavericks unit tests run natively in a Mavericks virtual machine (ADR 0019), not through osxcross. Recorded in ADR 0027 (gate G5).
- **Rationale**: ADR 0020 records that the osxcross 10.6 route was never verified (no SDK, no osxcross on the host); a cross build with a newer clang would not prove the floor, which is about the compiler the target ships.
- **Consequence**: the Mavericks VM needs an explicit owner order to download its image (ADR 0019, gate G3). The unit tests run in the VM with the reference vectors of FR-014; no performance measurement there (FR-021, Clarifications).
- **Alternative rejected**: osxcross with a 10.9 deployment target (uses a newer clang; does not prove the floor).

## D19 - Determinism per target (FR-014, SC-004, Clarifications 2026-11-22)

- **Decision**: the same request gives the same steps on the same platform and toolchain. The same steps are compared across the targets of FR-020; a difference is reported to the owner, it does not fail the feature by itself.
- **Rationale**: the Clipper2 offset may use floating point (D3); a per-target claim is what the code can guarantee without rewriting the library.

## D20 - Performance per target (SC-001, Clarifications 2026-11-22)

- **Decision**: the 10-second threshold applies only to the reference bench (requirements §15.1.2). The other targets (Mavericks, Windows 2000, Android, web, iOS) are measured with `bench_path` and their numbers reported, without a threshold.
- **Rationale**: a threshold on old or unmanaged hardware would fail for reasons unrelated to the design.

## D21 - Upstream updates (Clarifications 2026-11-22)

- **Decision**: taking over a later Clipper2 version is a separate specification that reuses the same acceptance corpus (FR-022). The pinned commit is the reference of this specification.
- **Rationale**: keeps this specification stable; each update reopens the acceptance on its own.

## Decisions taken from the prototype page

- The page has an "Error threshold (%)" stop (default 1), a "Maximum string length (m)" (default 300) and a "Number of lines" (default 3,000): all three are computation parameters (FR-005). The page's "Algorithm" choice maps to FR-018.
- The page's "Compare sequential and interleaved" option is multi-spool and stays disabled (spec 006, Scope).

## Owner answers (T001, gate G1, 2026-11-25)

- Decision 1 (minimum step): default confirmed, `min_distance_mm` of the layout.
- Decision 3 (start rotation): default confirmed, CW; the sequence is left open at the last nail.
- Decision 4 (error threshold): default confirmed, reported as `100 × sqrt(E / E0)`.
- Decision 5 (score): default confirmed, `ΔE` not divided by length.
- Decision 7 (string diameter and transparency): default confirmed, page values used, starting from the spool.
- Decision 9 (Clipper2 fork): confirmed, `bansan85/Clipper2`, C++11 port of the whole library, pinned.
- Decision 10 (Mavericks floor): default confirmed, built natively in a Mavericks VM with Xcode 5.1 (gate G5 still to be confirmed by the owner before T031).
- Decision 11 (upstream updates): default confirmed, separate specification.
- Decision 12 (publication of the port): the port branch `cpp11` is published on `bansan85/Clipper2` and the owner pushes it (gate G4). The agent does not push.
- Research items marked OWNER with no other answer (sharp angles: no deflection limit; repeats: allowed; score as stated above) keep their written defaults.
- Decisions 2, 6, 8, 13 and 14 were already decided (2026-11-25) and are unchanged.

## Owner answers 2 (gate of the Clipper2 port and of the test vectors, 2026-11-25)

- **Clipper2 scope** (spike S-CL1): the whole Clipper2Lib is ported, USINGZ included (FR-023). Tests and tools stay C++17.
- **Operation grammar** (corpus and dumper): the grammar of the corpus generator (`op Clip ... subjects= open= reverse= preserve= tree=`, key=value arguments for Inflate, RectClip, SimplifyPath, TrimCollinear) is the contract grammar. The dumper follows it; BooleanOp and InflatePaths of T019 are replaced.
- **Luma rule**: the editor grayscale weights of `image_ops` (2126, 7152, 722 over 10000, rounded), used by `canvas.cpp`, the test canvas and the reference vectors. The vector generator switches to them and the vectors are regenerated.
- **Admissibility symmetry** (T039): `admissible(i, r_i, j, r_j) == admissible(j, !r_j, i, !r_i)` (the reversed segment has both windings reversed). The literal form of the task text is not geometric and is not used.

## Owner answers 3 (2026-11-25)

- **nanoflann**: pinned at v1.9.0 (C++11), not v1.2.3. The plan's "C++03 compatible" rule is amended: the backend is C++11 by constitution, and the tag compiles with -std=c++11 -pedantic-errors. The pin is commit d0717a6.
- **ADR 0031 and ADR 0027**: accepted by the owner (gate G2); the docs branches carry the accepted status.
- **Corpus**: frozen as generated (see the contract, section "Corpus status").

## Owner answers 4 (2026-11-25)

- **Mavericks virtual machine**: not now (gate G3 stays open). The Mavericks, latest macOS and iOS records stay not_tested with their reason.
- **Fixtures** `tests/ui/fixtures/path-reference*.loomora`: git-ignored; the tests regenerate them with the fixture executable.
- **Implementation choices confirmed**: (a) clockwise is a decreasing angle with Y up; (b) a support is dark when its luma is below 128; (c) the high-quality canvas pixel is e/2 rounded half up; (d) the stop order is error threshold before length limit (data-model.md amended).
- **Windows 2000 floor**: the project shim ui/legacy/windows-win32/getthreadid_shim.cpp (ADR 0002) is accepted as the mechanism for the dumper and the target. The record stays import-level until a run on Windows 2000.

## Owner answers

Answers of record to the fourteen decisions of `plan.md`, section "Owner decisions needed" (task T001). The section "Owner answers (T001, gate G1, 2026-11-25)" above already lists decisions 1, 3, 4, 5, 7, 9, 10, 11 and 12 as default confirmed, while tasks.md listed them as still open; this list is the answer of record.

- **1 (minimum step)**: the layout's `min_distance_mm`, stored in `compute.json` (research D12). Decided on 2026-11-27 (applied by recommendation, validated by the owner on 2026-11-27 ("I validate everything")). Source: research D12, plan.md decision 1.
- **2 (nail limit)**: no fixed limit; the memory check refuses a computation that does not fit (research D12). Decided on 2026-11-25. Source: spec.md, Clarifications, Session 2026-11-25; plan.md decision 2.
- **3 (start rotation)**: clockwise; the sequence is left open at the last nail (research D5, D10). Decided on 2026-11-27 (applied by recommendation, validated by the owner on 2026-11-27 ("I validate everything")). Source: research D5, D10; implementation choice (a) of the 2026-11-25 answers.
- **4 (error threshold)**: reported as `100 × sqrt(E / E0)`, a relative RMS error (research D1). Decided on 2026-11-27 (applied by recommendation, validated by the owner on 2026-11-27 ("I validate everything")). Source: research D1.
- **5 (score)**: `ΔE` is not divided by the length (research D12). Decided on 2026-11-27 (applied by recommendation, validated by the owner on 2026-11-27 ("I validate everything")). Source: research D12.
- **6 (light and dark support)**: requirements §4.2 as written: on a light support darkness is 1 minus the luminance; on a dark support (luma below 128) the target is inverted once. Decided on 2026-11-25. Source: plan.md decision 6; spec.md, Clarifications, Session 2026-11-25.
- **7 (string diameter and transparency)**: the page values are used, starting from the spool's values (research D15). Decided on 2026-11-27 (applied by recommendation, validated by the owner on 2026-11-27 ("I validate everything")). Source: research D15.
- **8 (contrast)**: stored range -100 to 100, default 0; multiplier `c = 1 + p / 100` (research D2). Decided on 2026-11-25. Source: plan.md decision 8; tasks.md, T001 and the owner validations of 2026-11-25.
- **9 (Clipper2 fork)**: `bansan85/Clipper2`, C++11 port of the whole library with minimal changes, pinned at `3adb5de` (research D17). Decided on 2026-11-27 (applied by recommendation, validated by the owner on 2026-11-27 ("I validate everything")). Source: tasks.md, T023 (done 2026-11-26).
- **10 (Mavericks floor, native build in a Mavericks VM)**: refused on 2026-11-27 with the Mavericks scope (spec.md FR-020 and FR-021; tasks.md T003, T004, T031, T088; plan.md gates G3 and G5). The native build is not applied.
- **11 (upstream updates)**: separate specifications that reuse the port corpus (research D21). Decided on 2026-11-27 (applied by recommendation, validated by the owner on 2026-11-27 ("I validate everything")). Source: research D21.
- **12 (publication of the port)**: the port is published on `bansan85/Clipper2` (branch `main` at `3adb5de`) and pinned as the submodule `third_party/clipper2`, not vendored as a subtree (ADR 0031). Decided on 2026-11-27 (applied by recommendation, validated by the owner on 2026-11-27 ("I validate everything")). Source: tasks.md, owner action A-FORK done on 2026-11-26 (status of 2026-11-26).
- **13 (one spool)**: one spool per computation; Start is disabled with the reason "Select one spool" otherwise; the page keeps its multi-select list. Decided on 2026-11-25. Source: spec.md, Clarifications, Session 2026-11-25; plan.md decision 13.
- **14 (image adjustments)**: the backend applies the adjustments stored in `compute.json` to the target when the job is created, before the darkness rule (`core/src/image_ops`). Decided on 2026-11-25. Source: spec.md, Clarifications, Session 2026-11-25; plan.md decision 14.

## Speed spike result (2026-11-26)

Status: measured on the Windows host (clang++, Release, Ninja), bench `core/tests/path/bench_path.cpp` (250 nails, 512 x 512 target, standard resolution, error threshold 0), branch `feat/spec-006-backend-p5`. The temporary counters and the bench change were reverted before this commit; nothing else changed. Other hosts (including the owner's reference bench, requirements §15.1.2) are not measured.

- **Per-line time**: 45.8 s for 747 lines, 0.061 s per line (bench as written, max length 300 m, stopped by the length limit). A second run with counters took 37.5 s, 0.050 s per line: run-to-run variance is about 20 %.
- **Fixture limit**: with max length 2000 m (temporary bench change), the run stopped at 1,435 lines by `no_improvement` (no candidate with a positive gain), 60.1 s, 0.042 s per line. The reference fixture never reaches 3,000 lines.
- **Average evaluations** (1,435-line run, per line): 138 gain evaluations, of which 57 are the candidate builds of new states (266 builds, about 310 candidates each) and 81 are re-evaluations of popped candidates. Builds are 41 % of all gain evaluations.
- **Row evaluations** (per gain): 1,008 rows, 7,655 column tests (all in the outline, so `covers` is called each time), 1,625 covered pixels. Per row: 7.6 column tests and 1.6 covered pixels. The 747-line run gives 1,054 rows and 7,989 column tests per gain: the same order.
- **Cost per row**: 300 ns (60.1 s over 200 M rows). A micro-benchmark gives about 8 ns per `covers` call (random inputs, C++14 build of the same expression), so the 7.6 tests take about 60 to 75 ns per row, and the row set-up about 15 ns.
- **Speed-up estimate (per-row intervals with prefix sums)**: an exact integer interval per row and two prefix lookups cost about 30 ns of arithmetic per row, a compute-only speed-up of 2.5 to 3. The rest of the 300 ns per row is not arithmetic: most likely memory access (the residual is a 2500 x 2500 array of int64, 50 MB, and each row is another cache line). This is an assumption, not measured. The prefix version still reads about two entries per row in the same array, so the memory part does not shrink. Estimated overall speed-up: 1.2 to 2.5, about 1.5 for the central case. A Fenwick tree per row would make the queries slower than the scan it replaces.
- **Target**: SC-001 needs 3.3 ms per line (3,000 lines in 10 s), about 13 times faster than 42 ms. Two minutes need 40 ms per line for 3,000 lines: today's 42 ms gives about 126 s, and 61 ms gives about 183 s, if the per-line time stays constant beyond 1,435 lines (not measured).
- **Recommendation**: do not implement the prefix sums alone: the estimate is 1.2 to 2.5, far from the 13 needed for 10 s. Relax SC-001 to 2 minutes on the reference bench, and correct its definition: on this fixture the run ends before 3,000 lines, so "3,000 lines" cannot be measured as written. If the owner keeps 2 minutes, the next lever is the candidate builds (41 % of the evaluations, could be made lazy with a cheap upper bound), combined with the per-row intervals. Both are to be measured on the reference machine before any implementation.
