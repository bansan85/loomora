# Research: GPU Path Computation (spec 009)

Phase 0 output. Each decision names the requirement it answers and the alternative rejected. Items marked **OWNER** are defaults chosen here. The owner may change them before tasks are written. Spike S-G1 is measured before the work that depends on it starts.

Owner decisions of 2026-12-06 that shape this document: the GPU engine is Direct3D 12 only (the application is WinUI 3, so Windows 10 and 11 only), the whole iterative loop runs on the GPU (geometry and string budget included), results may differ from the CPU and are reviewed afterwards, the CPU never waits for the GPU line by line, and the preparation stays on the CPU.

## D1 - GPU API: Direct3D 12 compute, loaded at run time

- **Decision** (owner, 2026-12-06): the GPU engine uses Direct3D 12 only, with HLSL compute shaders at feature level 11_0 or above. There is no Direct3D 11 back end. `d3d12.dll`, `dxgi.dll` and `d3dcompiler_47.dll` are loaded with `LoadLibraryExW` and the flag `LOAD_LIBRARY_SEARCH_SYSTEM32`, then `GetProcAddress`. Only the system folder is searched, so a file of the same name placed next to the executable or in the current folder is never loaded (security rule of the project guidelines, section 9). The library has no link-time dependency on them. The HLSL sources are embedded in the library as text and compiled at the first use of the engine with `D3DCompile` (target `cs_5_1`, flag `D3DCOMPILE_IEEE_STRICTNESS`).
- **Why Direct3D 12 only**: the application is a WinUI 3 application, which runs only on Windows 10 (version 1809 or later) and Windows 11. Direct3D 12 is part of those systems, on x64 and ARM64. A second API would add about 50 % more host code and a second test matrix for no machine that the application supports. A GPU whose driver has no Direct3D 12 at feature level 11_0 (the oldest Intel, AMD and NVIDIA generations) uses the CPU engine.
- **Rationale**:
  - The work is a few buffers and a handful of small kernels. Direct3D 12 has the lowest submission cost per dispatch, which matters here because a batch is 5 dispatches per line.
  - Direct3D 12 has a software device, WARP, so every test runs on any host and on hosted CI runners (FR-015).
  - Loading at run time makes "no usable GPU" a normal run-time answer (missing DLL, no device, old feature level, compile error). It is the run-time check that the project rule "Fallbacks" prescribes for one binary that serves many systems. The Windows 2000 build is unaffected.
  - No build-time shader compiler is needed (no `fxc.exe` or `dxc.exe`), so no generated binary is committed or required on the build host.
- **Shader model 6**: not used. `int64` and wave operations are optional hardware and need the DXC compiler, so they would add run-time fallbacks. They stay a later optimisation.
- **Alternatives rejected**: Direct3D 11 (owner decision, no machine of the target needs it), Vulkan compute (needs a loader and a driver that are not guaranteed on Windows ARM64), OpenCL (not installed by default on Windows), wgpu and Dawn (wgpu is a Rust crate, the requirements name is historic, Dawn is C++17 and very large), CUDA (one vendor).
- **Later platforms**: Metal, Vulkan, WebGPU and CUDA are separate features. The seam for them is `LineSearch` (D4). A device interface is added when a second back end exists, drawn from what both really need (the Direct3D 12 barriers and descriptors have no equivalent in the others).
- **CUDA, planned after this feature**: it would be a `CudaSearch : LineSearch`, a sibling of `GpuSearch`, with its own host code and its own kernels in CUDA C++ (native 64-bit integers and atomics, so no `int64.hlsli` equivalent). It shares only the pure parts: the batch policy, the layout of the state record, the stop reasons and the CPU preparation. The CUDA driver API is loaded at run time (`nvcuda.dll`) and the kernels are compiled at run time (NVRTC), as for Direct3D 12, so no toolkit is needed on the machine that builds the application. Owner information: CUDA runs on Windows on Arm since CUDA Toolkit 13.4, so a CUDA engine is not limited to x64 (not verified here).
- **What this feature does to stay open to it**: Direct3D types appear only in `.cpp` files (`GpuSearch` hides `D3D12Device` behind a pimpl), and the batch policy, the state record layout and the stop reasons are in files with no Direct3D dependency.

## D2 - What moves to the GPU

- **Decision** (owner, 2026-12-06): the iterative process of spec 006 moves whole: the geometry of the candidates of the current nail, the string budget, the gain of every candidate, the selection, the residual update, the error and the stop conditions. The preparation stays on the CPU: the admissibility table (Clipper2, nanoflann), the image adjustments, the target and mask canvas, the transmittance table and the initial error. The drawing of the preview and thumbnail from the recorded steps stays on the CPU (spec 006 `make_preview`, unchanged).
- **Rationale**: the search is the cost center (about 60 s of the reference computation, against 1.3 s for the admissibility table, spec 006 spike S-P1). The preparation runs once. Moving it adds code and risk for little time. It also removes three problems of the earlier plan: Clipper2 cannot run on the GPU, `image_ops::adjust` uses `double`, `exp` and `pow`, and a GPU preview would not match the CPU bytes.
- **Consequence**: the GPU receives, once, the canvas the CPU already builds (`GreedyCanvas`), the admissibility bits, the nails and the tables of the layer model. The host canvas still exists at start, so the host memory estimate of spec 006 holds.

## D3 - Arithmetic: integers for the picture, floats for the geometry

- **Decision**:
  - **Exact integers** (as the CPU): the coverage test of a pixel, the sum and count over a segment, the gain, the residual, the error sum, the string length, the tie rule. These use 32-bit integers and a 64-bit emulation (D5). They are order independent, so a parallel reduction gives the exact sum.
  - **Floats** (new on the GPU): the tangent geometry. Exactness is kept where cancellation would hurt: the squared tangent length `D2 - S2` (squared distance minus squared radius sum or difference, doubled units) is computed in exact 64-bit integers, then converted. The offset from the nail centre to the tangent point (a few thousand micrometres at most) is computed in float, rounded half away from zero to whole micrometres, then added to the integer centre. Float error is then about 10^-3 micrometre, so a rounding differs from the CPU only when the exact value is within that of a half micrometre.
  - **Angles**: `atan2` of the HLSL intrinsic, in float, for the arc around the current nail. The arc is at most a few millimetres of string, the error is far below a micrometre.
  - **No `double` in shaders**: HLSL `double` support is optional and its rounding is not specified.
- **Rationale**: the owner accepts differences ("we will see"). The integer part is where equality is cheap, and it is the part that decides the picture. The float part can change a rounding by 1 micrometre or flip a near tie, which can change one step and the steps after it. The comparison battery measures that (D12).
- **Not reproducible across GPUs**: float intrinsics are not required to give the same bits on every vendor. FR-007 therefore holds per machine and driver.

## D4 - Software structure: one interface, two engines

- **Decision**: introduce `LineSearch` (abstract) in `core/src/path/line_search.hpp` with the methods of today's `GreedySearch`: `run`, `steps`, `lines`, `length_um`, `error_percent`. `GreedySearch` (CPU) implements it with no change to its algorithm, `GpuSearch` is new. `Job` holds a `std::unique_ptr<LineSearch>` and a small factory chooses the engine (D8).
- **Rationale**: two real implementations justify the interface (general guidelines, section 3). The GPU twin keeps the resumable `run(max_lines, callback)` contract, so Stop, progress and "advance N then N equals advance 2N" hold.
- **Device wrapper**: `D3D12Device` (a concrete class, `core/src/path/gpu/d3d12_device.hpp`) owns the queue, the allocator, the command list, the root signature, one pipeline state per kernel, the buffers and the fence. It offers what `GpuSearch` needs: create a buffer of a given size and kind, upload, download, record a batch (a list of dispatches with a UAV barrier after each one that a later one reads), submit and wait, release. It is not abstract: with one implementation an interface would have no role.
- **Callback**: the CPU engine calls it after each line. The GPU engine calls it after each batch with the lines done, which is what FR-006 allows. A non-zero return stops after the current batch.

## D5 - 64-bit arithmetic on the GPU

- **Decision**: shader model 5.0 has no 64-bit integers. A small HLSL include (`int64.hlsli`) provides `u64` and `i64` as `uint2` pairs: add, subtract, negate, compare, shift, 32x32 to 64 multiply, 64x64 to 128 multiply (for the coverage test), division of a 64-bit value by a 32-bit value (for the error percentage), and the group reduction of a signed 64-bit sum.
- **Not ported**: `mul_q32`, `ln_q32`, `exp_neg_q32`. The CPU builds the transmittance table (up to 1.42 million entries, about 0.15 s) and the initial error with its existing code, and uploads them. This keeps the error identical to the CPU for the same steps and removes the riskiest port.
- **Tests**: a self-test kernel runs every helper on edge values and a fixed pseudo-random set (fixed seed, 100,000 cases) and compares bit for bit with a reference written with 32-bit limbs on the CPU.
- **Alternative rejected**: shader model 6 `int64`. It is optional hardware support and needs the DXC compiler.

## D6 - The loop on the GPU, no CPU in the line loop

Owner requirement: no GPU round trip per line (FR-006).

- **Decision**: a **batch** is a fixed sequence of iterations recorded in one command submission. One iteration is five dispatches whose sizes are constant, so no indirect dispatch is needed. A `done` or `paused` flag in the state buffer makes the dispatches of later iterations return at once.

| Kernel | Threads | Work |
|---|---|---|
| `begin` | 1 group | Reads the state. Pauses when the batch limit is reached. Else checks the error threshold, then the string length limit, in the order of spec 006 `Search::run`. Sets `done` and the stop reason, or `run`. |
| `geometry` | one thread per candidate (2 per nail) | Tests the admissibility bit, builds the tangent, rounds the points, computes the step length, sets `valid` and `fits`. |
| `gains` | one group per candidate | Visits the pixels of the segment: count and sum of residuals. Skips an invalid candidate. |
| `select` | 1 group | Reduces the gains to the best fitting candidate with a positive gain, by the tie rule. Appends the step, advances the state, or sets `done` with `length_limit` (a positive candidate exists but none fits) or `no_improvement`. |
| `apply` | 1 group | Subtracts the layer from the covered pixels and adds the change of the error to the error sum. |

- **CPU side**: the CPU uploads the batch limit (one small constant buffer), submits `batch x 5` dispatches, copies the state and the new part of the steps buffer to a staging buffer, and reads it once. It then reports progress, honours Stop (it simply submits no more batches), and starts the next batch.
- **Batch size**: the first batch has 16 lines. The next ones are scaled from the measured time of the last batch to take about 100 ms, at most 4,096 lines, at least 1. This keeps progress under 250 ms and Stop under 1 s (FR-006), and the number of CPU waits at one per batch, which is far below one per 10 lines on a real GPU (SC-007). The clock is a function passed to the runtime (no hidden input), so tests use a fake clock.
- **Pipelining**: the next batch is submitted before the previous staging buffer is read when no stop condition can be pending. This is an optimisation to measure, not a requirement.
- **Equivalence of the order of checks**: spec 006 checks the line limit, then the error threshold, then the length limit, then selects. `begin` does the same with the batch limit standing for the line limit, so the stop reasons are those of the CPU when the same step is reached.
- **Cost model** (to confirm by S-G1): per line, `2 x nails` candidates, each a few thousand pixel tests. At 250 nails that is about 10^6 tests per line, well under a millisecond. 1,435 lines of five dispatches each is a few seconds at most, against about 60 s on the CPU.
- **Scale**: the GPU does a full scan per line, where the CPU engine prunes with its heaps. At 16,000 nails (the largest the admissibility buffer allows, D10) a line is about 1.6 x 10^8 pixel tests. This is still correct, but speed-up over the CPU falls with the nail count. S-G1 measures 50, 250, 1,000 and 4,000 nails. A GPU-resident upper-bound cache (the lazy bounds of spec 006 D7) is the known remedy and is not planned unless S-G1 shows it is needed.

## D7 - Dispatch size and the driver time limit

- **Decision**: no dispatch handles more than a bounded amount of work. `gains` is one group per candidate (128 threads). `apply` and `select` are single groups over at most a few tens of thousands of elements. The longest segment of a 25 megapixel canvas is about 5,000 pixels. A dispatch is therefore far below the 2 second driver limit, and a batch is many short dispatches rather than one long one.
- **Note**: the owner dropped the "GPU lost during a run" requirement (Clarifications). This rule costs nothing and removes the main cause of such a loss.

## D8 - Engine choice, "Auto" and capability

- **Decision**: the backend owns the choice (constitution II). `Engine` of the request gains `kEngineGpu`.
  - `cpu`: CPU engine.
  - `gpu`: GPU engine or a refusal with the reason (FR-009).
  - `auto`: GPU when the capability report says usable and the job fits, CPU otherwise.
- **Capability report**: computed once per process, on the first call to `loomora_path_gpu_info` or the first job that asks for GPU or Auto. Steps: load the DLLs, pick the adapter (D9), create a Direct3D 12 device at feature level 11_0, compile the kernels, read the memory budget. Each failing step gives a short reason. The report is cached, with a refresh on request.
- **"Worth using" for Auto**: starts at "always GPU when usable". Spike S-G1 records the CPU and GPU times for 50, 250 and 1,000 nails on a small and a large canvas. A threshold is added only if the GPU is slower than the CPU somewhere that matters.
- **Reasons shown to the person** (one line each): "No graphics driver found.", "The graphics card does not support Direct3D 12 (feature level 11_0 needed).", "The shader compiler is missing.", "Not enough video memory: needs N MB, N MB free.", "This computation is larger than the GPU engine can handle."

## D9 - Adapter choice and WARP

- **Decision**: DXGI enumerates adapters. The engine uses the first hardware adapter ordered by `DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE` (factory 6) or by dedicated memory when factory 6 is absent. The Microsoft Basic Render Driver (WARP) is never chosen by Auto or by "GPU".
- **Test hook**: the request member `gpu_adapter` is `"hardware"` (default) or `"software"`. `"software"` selects WARP (Direct3D 12 WARP exists on Windows 10 and 11). It exists for the tests and is never offered by a UI. It is a request parameter, not an environment variable (no hidden input).
- **Not in this feature**: letting the person pick an adapter (spec Edge Cases).

## D10 - Memory and limits

- **Decision**: GPU bytes = `8 x nx x ny` (residual and target_mask) + `8 x K` (transmittance table, `K = max_layers + 1`) + `N^2 / 2` (admissibility bits) + `112 x N` (nail records and per-candidate buffers) + `4 x (lines + 1)` (steps) + about 1 MB. The budget is `IDXGIAdapter3::QueryVideoMemoryInfo` (Budget) when available, else 50 % of the dedicated memory.
- **Single buffer limit**: the largest buffer is `min(max(128 MB, a quarter of the dedicated video memory), 2048 MB)`, the rule of Direct3D 12 resource sizes. The capability report holds it as `max_buffer_mb`. Each canvas buffer holds 4 bytes per pixel, and the admissibility bits take `N^2 / 2` bytes, so a canvas of more than `max_buffer_mb / 4` million pixels or more than `sqrt(2 max_buffer_mb)` thousand nails is refused (33.5 million pixels and about 16,000 nails at 128 MB) for the GPU with the reason of D8, and "Auto" uses the CPU.
- **FR-009**: no lower resolution level is chosen because of GPU memory. The level is chosen by the host memory rule of spec 006 D9, whatever the engine.
- **Residual range**: residual is in [-25,600,000, 1,418,000] (at most 100,000 lines take 256 units each, spec 006 bounds), so int32 is exact. The target layers fit in 24 bits (at most 1,418,000).

## D11 - Kernel inventory

| Kernel | Group | Role |
|---|---|---|
| `selftest` | 64 | Compares the 64-bit helpers and the coverage test with CPU references (tests only). |
| `begin`, `geometry`, `gains`, `select`, `apply` | see D6 | The iteration. The CPU uploads the initial state, the tables and the initial error, so there is no init kernel. |

The coverage test uses a float pre-filter (a pixel clearly inside or outside the band by a margin is decided in float) and the exact 128-bit integer test only for the ambiguous pixels. This is an optimisation of the same exact predicate, kept only if S-G1 shows it helps.

## D12 - Tests, written first, run in the last two iterations

- **References**: the CPU engine, its internals (`covers`, `make_candidate`, `step_length`, `gain_of`, `visit`) and `core/tests/vectors-006.json`.
- **Layers**:
  1. Arithmetic: the 64-bit helpers and the coverage test against 32-bit-limb references.
  2. Gains: for random states and candidates, the GPU gain equals the CPU `gain_of` exactly when both use the same leave and arrive points.
  3. Geometry: for random states, the GPU leave and arrive points differ from `make_candidate` by at most 1 micrometre, and the step length by at most 1 micrometre. The count of exact matches is reported.
  4. Validity of a full run: every step is admissible by the table, the string length is within the budget, the residual error decreases with each line (replayed on the CPU from the steps).
  5. Stops: line limit, length limit, error threshold, no improvement, user stop. The reason is the CPU reason for the same project, or the difference is listed.
  6. Batch invariance: `run(n)` then `run(m)` equals `run(m)`, and a run with batch size 1 equals a run with batch size 256.
  7. Determinism: two GPU runs of the same project give the same sequence.
  8. Comparison report: both engines on every vector and on random small instances. Not an assertion of equality: it writes the report of User Story 4 and fails only on a validity failure or a missing line in the report.
  9. Fallbacks with a fake loader (an injectable table of the entry points: `LoadLibrary`, `D3D12CreateDevice`, `CreateDXGIFactory`, `D3DCompile`, memory query) and a fake clock: no DLL, no device, feature level 10, compile error, memory too small, job too large.
  10. C API: `gpu_info`, engine refusal and acceptance, `job_engine`, settings fields.
  11. Hardware (tagged): the reference computation on the hardware adapter: speed ratio (SC-001), number of CPU waits (SC-007), report. "Not run, no hardware adapter" is reported as such, never as a pass.
- **Host-independent**: layers 1 to 10 run on WARP, so they run on hosted runners.

## D13 - Fallback declaration and compile switch

- **Decision**:
  - Compile switch `LOOMORA_HAS_GPU_ENGINE` (`core/src/internal/config.hpp`), set by CMake option `LOOMORA_GPU_ENGINE`. Default ON for MSVC on Windows x64 and ARM64 (the `host-msvc` and `host-msvc-arm64` presets), OFF for every other toolchain. Without it the files that depend on Direct3D compile to nothing, the pure files (engine choice, batch policy, state layout) stay in every build, `gpu_info` reports "usable": false with the reason "This build has no GPU engine.", and the request `engine: gpu` is refused.
  - One entry in `docs/implementation/validation/fallbacks.json`, id `gpu-engine`: the CPU engine, compile-time on every platform except `windows-11-x64` and `windows-arm64`, run-time on those two when the report says unusable (conditions of D8).

## D14 - Result settings and API additions

- **Decision** (details in `contracts/`):
  - The settings object (spec 006 D14) keeps `engine` and now holds the engine used (`"cpu"` or `"gpu"`). It gains `engine_requested` and `gpu_adapter` (only when the GPU ran).
  - `loomora_path_api_version()` becomes 2. New functions: `loomora_path_gpu_info`, `loomora_path_job_engine`. The request accepts `engine: "gpu"` and the optional `gpu_adapter`. The progress struct is unchanged.
  - A project saved after a GPU run opens in an application without GPU support: `settings.json` is free-form (spec 002) and unknown members are ignored (FR-012).
- **OWNER**: keeping `engine` as "the engine used" changes the meaning for readers that took it as "requested". No reader depends on it today (the writer always wrote `cpu`).

## D15 - Admissibility upload

- **Decision**: `AdmissibilityTable` gains a read-only export of its bits in the layout of data-model.md (state `(i, ri)`, then `j`, then `rj`). The CPU engine does not use it. The table class otherwise does not change. The bit order of the existing implementation is read when the task is written, and the export converts only if it differs.

## D16 - Build, CI and cross-target checks

- **Decision**: the engine builds in the `host-msvc` and `host-msvc-arm64` presets only. `python tools/verify.py --changed` picks up the new tests once each file is added to the explicit list of `core/tests/CMakeLists.txt`. The cross builds (MinGW Windows 2000, Linux, Android, WebAssembly, Apple) must still configure and compile with the engine off. This is checked in the last step of the plan and reported.
- **ARM64**: `windows-arm64` is built and never run (platform record, verdict not tested). The GPU engine on ARM64 is built, and its tests are not run unless the owner gives a run target. This is reported as not verified.

## D17 - Risks

| Risk | Handling |
|---|---|
| The speed-up stays below 5 times (dispatch overhead at small nail counts, full scan at large ones). | Spike S-G1 first. Remedies: fewer dispatches (merge `begin` into `select`, merge `geometry` into `gains`), skip the gain of candidates that do not fit unless none fits, the float pre-filter, the upper-bound cache. |
| Float geometry gives results that differ visibly from the CPU. | The comparison battery measures it from the first kernel on. The owner decides the tolerance afterwards (Clarifications). The geometry is kept as exact as D3 allows. |
| A driver compiles the 128-bit emulation or the float code differently from WARP. | Arithmetic and geometry tests also run on the hardware adapter (D12 layer 11). |
| `d3dcompiler_47.dll` absent on a minimal system. | Capability report says unusable, CPU is used. |
| Direct3D 12 needs explicit resource states and barriers, and a missing barrier gives wrong results only on some drivers. | One UAV barrier after every dispatch that a later one reads, tested on WARP and on the hardware adapter (D12 layer 11). |
| Shader compile time at first use (about 0.1 to 1 s). | Done once per process, in the capability report, off the UI thread, shown as "Checking the graphics card...". |
| Per-line work grows with the nail count. | D6 "Scale". Auto threshold from S-G1 if needed. |

## Spike S-G1 result

Measured by T021 on 2026-12-06: `core/tests/path/gpu/spike_gpu_loop.cpp` for the GPU, `core/tests/path/gpu/spike_cpu_loop.cpp` for the CPU engine (`GreedySearch`), both on the synthetic data described in their headers. The result gates nothing: T024 applies it.

### Machine and build

| Item | Value |
|---|---|
| Machine | VINCENTMSI, Intel Core i5-8300H (4 cores, 8 threads), 23.8 GB RAM, on AC power |
| Windows | Windows 11 Pro, version 10.0.26300 |
| GPU adapter | NVIDIA GeForce GTX 1050 Ti (DXGI high-performance preference), 4007 MB dedicated memory |
| GPU driver | 32.0.15.8266 (DriverVersion of Win32_VideoController) |
| Compiler | cl 19.52 (MSVC 14.52.37025, Visual Studio 2026), Windows SDK 10.0.28000.0 |

Both programs are built by hand into `build/spike/`, with the Release flags of the `loomora` project (`/nologo /O2 /Ob2 /MT /EHsc /GR /W3 /DWIN32 /D_WINDOWS /DNDEBUG /DLOOMORA_HAS_GPU_ENGINE=1`). Neither build gives a warning.

- GPU: `cl <flags> core\tests\path\gpu\spike_gpu_loop.cpp /link d3d12.lib dxgi.lib`.
- CPU: the library comes from `cmake --build build\host-msvc --config Release --target loomora`, then `cl <flags> /I core\src /I core\include core\tests\path\gpu\spike_cpu_loop.cpp /link loomora.lib loomora_clipper2.lib loomora_triangle.lib loomora_zlib.lib`.

Both runs exit with status 0. The GPU spike takes 34 s. `spike_cpu_loop 5000` and `spike_cpu_loop 512` run one after the other.

Each configuration has one warm-up batch of 256 lines, then three measured batches of 256 lines. ms/line is the mean over the 768 measured lines. The GPU batch time includes the recording, the submission, the wait and the readback. The CPU time covers `GreedySearch::run` only, and the table and search construction is listed as setup.

### Times

| Nails | Canvas (px) | CPU ms/line | GPU ms/line | GPU ms/line, pre-filter | CPU / GPU | CPU / GPU, pre-filter |
|---:|---:|---:|---:|---:|---:|---:|
| 50 | 5000 | 8.90 | 2.62 | 2.46 | 3.4 | 3.6 |
| 250 | 5000 | 25.39 | 3.19 | 2.84 | 8.0 | 9.0 |
| 1000 | 5000 | 117.41 | 4.31 | 3.94 | 27.3 | 29.8 |
| 4000 | 5000 | not run | 6.18 | 5.80 | n/a | n/a |
| 50 | 512 | 0.76 | not run | not run | n/a | n/a |
| 250 | 512 | 1.89 | not run | not run | n/a | n/a |
| 1000 | 512 | 0.32 | not run | not run | n/a | n/a |

The CPU has no pre-filter, so the ratios in the "CPU / GPU" column use the GPU row without it.

- GPU batch of 256 lines, without pre-filter: 671 ms (50 nails), 816 ms (250), 1,102 ms (1,000), 1,581 ms (4,000). The readback takes about 0.2 ms per batch, except one pre-filter run at 50 nails (21.7 ms), which was not repeated.
- CPU setup (table and search construction): 6.4 s, 7.0 s and 22.2 s on the 5000 px canvas, 0.09 s, 0.62 s and 7.9 s on the 512 px canvas, for 50, 250 and 1,000 nails.
- Admissible candidates per state, the engine's table: 98, 491 and 1,839 of 98, 498 and 1,998 on the 5000 px canvas. The GPU scan takes all of them. On the 512 px canvas: 97, 401 and 15.5. The 1,000 nail row on 512 px is degenerate: the nails lie about 1.5 px apart and few candidates are admissible, so that row says little about the engine.
- Every row reached the line limit of 1,024 lines, with no stop by error or length.

### SC-001 and SC-007: first estimate

- SC-001 (at least 5 times faster on the reference computation): on the 5000 px canvas at 250 nails, the CPU needs 25.39 ms per line and the GPU 3.19 ms, a factor of 8.0 (9.0 with the pre-filter). The first estimate meets 5. The standard resolution of requirements §6.1 (1 px per string diameter, 2,500 px for a 500 mm support) is not measured.
- SC-007 (one wait per 10 lines): the spike waits once per 256-line batch, which is 0.04 waits per 10 lines. A batch of about 100 ms at 3.2 ms per line (about 30 lines, research D6) gives about 0.3 waits per 10 lines. The first estimate meets 1.

### Threshold "worth using" (FR-004)

- Large canvas (5000 px): the GPU is faster at 50, 250 and 1,000 nails (factor 3.4 to 29.8). Result: always GPU when usable, on this canvas.
- Small canvas (512 px): the GPU is not measured, because `spike_gpu_loop` fixes the canvas at 5000 px. The CPU needs 0.76 ms per line at 50 nails and 1.89 ms at 250 nails on 512 px, which is below the GPU time measured on 5000 px. The GPU may be slower than the CPU on small canvases. No decision on the threshold is possible until the GPU is measured on 512 px.

### Not verified

- The GPU on a small canvas (the spike has a fixed canvas, and T021 does not change the spike code).
- The CPU at 4,000 nails. The first CPU run, with 4,000 nails in its list, was stopped after about 17 minutes of CPU time in a later configuration. Only the table build was in progress then (the memory showed the field alone), which was not instrumented. The list was reduced to 50, 250 and 1,000 nails.
- Repeat runs: each configuration ran once, on one machine. No variance is measured.
- The two programs do not run the same algorithm. The CPU uses the lazy heaps of the engine and its own admissibility table, and the GPU scans every candidate of a line. The GPU time has a floor of about 2.5 ms per line at 50 nails. The likely cause is the `apply` kernel, which walks the segment with one thread, but this is not measured.
- Windows ARM64, other GPUs and other drivers.
