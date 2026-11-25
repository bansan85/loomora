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

## D7 - Selection: exact lazy greedy

- **Decision**: each state keeps a max-heap of its admissible candidates keyed by an upper bound of `ΔE`. Popping the top, re-evaluating it on the current residual, and accepting it only when it still beats the next key gives the exact full-scan argmax. Ties: larger `ΔE`, then the smaller nail index in layout order, then CW before CCW.
- **Why it is exact**: `ΔE = Σ m (2 c r − c²)` has derivative `2c ≥ 0` in `r`, and every update subtracts a non-negative `c`, so a candidate's `ΔE` never grows.
- **Test**: lazy and full scan give identical sequences on every vector and on random small instances.
- **Performance target**: 3,000 lines over 250 nails within 10 s on the reference bench (SC-001, requirements §5.3). Not yet measured: spike S-P1 measures it (plan step 8). If it fails, next steps are a tighter inner loop on the coverage test, then fewer candidates per state. No threads in the backend (D8).

## D8 - Job API: pull-based, bounded advance

- **Decision**: a job is created from a request, then advanced by the caller. `loomora_path_job_advance(job, max_lines, cb, user)` runs at most `max_lines` lines (admissibility is also built in bounded chunks), calls `cb(done, total)` after each line, and stops with `LOOMORA_ERR_CANCELLED` when `cb` returns non-zero; the lines drawn stay. The UI calls it from a worker thread in a loop.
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
