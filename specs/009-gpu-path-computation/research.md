# Research: GPU Path Computation (spec 009)

Phase 0 output. Each decision names the requirement it answers and the alternative rejected. Items marked **OWNER** are defaults chosen here. The owner may change them before tasks are written. Spike S-G1 is measured before the work that depends on it starts.

Owner decisions of 2026-12-06 that shape this document: both Direct3D 12 and Direct3D 11 are supported and the right one is chosen at run time, the whole iterative loop runs on the GPU (geometry and string budget included), results may differ from the CPU and are reviewed afterwards, the CPU never waits for the GPU line by line, and the preparation stays on the CPU.

## D1 - GPU API: Direct3D 12 and Direct3D 11 compute, chosen at run time

- **Decision** (owner, 2026-12-06): the GPU engine supports both Direct3D 12 and Direct3D 11 (feature level 11_0 or above, HLSL compute shaders). `d3d12.dll`, `d3d11.dll`, `dxgi.dll` and `d3dcompiler_47.dll` are loaded with `LoadLibrary` and `GetProcAddress`. The library has no link-time dependency on them. The HLSL sources are embedded in the library as text and compiled at the first use of the engine with `D3DCompile` (flag `D3DCOMPILE_IEEE_STRICTNESS`): target `cs_5_0` for Direct3D 11 and `cs_5_1` for Direct3D 12. The shader text is written once and is valid for both targets (explicit registers, no register spaces).
- **Choice at run time**: the capability report tries Direct3D 12 first, then Direct3D 11, then reports "unusable" (CPU). A Direct3D 12 device that cannot be created at feature level 11_0, or whose pipeline creation fails, falls back to Direct3D 11. The order is a default: spike S-G1 measures both APIs, and if Direct3D 11 is faster on the reference computation the order is reversed (**OWNER**, decided after S-G1). The request member `gpu_api` (`auto` by default, `d3d12`, `d3d11`) forces one API for the tests, and is never offered by a UI.
- **What is shared and what is not**:
  - Shared: every HLSL kernel and include, the capability logic, the memory rules, `GpuSearch` (the batches, the state, the stop reasons), the whole job and C API.
  - Per API (`GpuDevice`, D4): creation of buffers, upload, the recording of a batch of dispatches with the barriers between them, the readback, the release.
- **Rationale**:
  - The work is a few buffers and a handful of small kernels. Direct3D 11 needs no explicit synchronization and covers every GPU that has any Direct3D driver. Direct3D 12 has a lower submission cost per dispatch (a batch is 5 dispatches per line) and is the current API on Windows 10 and 11, ARM64 included.
  - Both have a software device, WARP, so every test runs on any host and on hosted CI runners (FR-015).
  - Loading at run time makes "no usable GPU" and "no Direct3D 12" normal run-time answers. It is the run-time check that the project rule "Fallbacks" prescribes for one binary that serves many systems. The Windows 2000 build is unaffected.
  - No build-time shader compiler is needed (no `fxc.exe` or `dxc.exe`), so no generated binary is committed or required on the build host.
- **Cost of supporting both** (estimate, not measured): about 50 % more host code in the engine than Direct3D 11 alone, and a test matrix that runs once per API. The shaders are not duplicated.
- **Shader model 6**: not used. `int64` and wave operations are optional hardware and need the DXC compiler, so they would add run-time fallbacks. They stay a later optimisation.
- **Alternatives rejected**: Vulkan compute (needs a loader and a driver that are not guaranteed on Windows ARM64), OpenCL (not installed by default on Windows), wgpu and Dawn (wgpu is a Rust crate, the requirements name is historic, Dawn is C++17 and very large), CUDA (one vendor).
- **Later platforms**: Metal, Vulkan and WebGPU are separate features. The seam for them is `GpuDevice` and `LineSearch` (D4).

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
- **Two device back ends**: `GpuDevice` (abstract, `core/src/path/gpu/gpu_device.hpp`) has two implementations, `GpuDeviceD3D11` and `GpuDeviceD3D12`. Two real implementations justify the interface. `GpuSearch` talks only to `GpuDevice`, so it is written once. The interface is small: create a buffer of a given size and kind, upload, download, record a batch (a list of dispatches with a UAV barrier after each one that a later one reads), submit and wait, release.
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
  - The Direct3D API is not part of the engine choice: the capability report holds the API that will be used (D1).
- **Capability report**: computed once per process, on the first call to `loomora_path_gpu_info` or the first job that asks for GPU or Auto. Steps: load the DLLs, pick the adapter (D9), create a Direct3D 12 device at feature level 11_0, and when that fails a Direct3D 11 device, compile the kernels for that API, read the memory budget. Each failing step gives a short reason. The report is cached, with a refresh on request.
- **"Worth using" for Auto**: starts at "always GPU when usable". Spike S-G1 records the CPU and GPU times for 50, 250 and 1,000 nails on a small and a large canvas. A threshold is added only if the GPU is slower than the CPU somewhere that matters.
- **Reasons shown to the person** (one line each): "No graphics driver found.", "The graphics card does not support Direct3D 12 or 11 compute (feature level 11_0 needed).", "The shader compiler is missing.", "Not enough video memory: needs N MB, N MB free.", "This computation is larger than the GPU engine can handle."

## D9 - Adapter choice and WARP

- **Decision**: DXGI enumerates adapters. The engine uses the first hardware adapter ordered by `DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE` (factory 6) or by dedicated memory when factory 6 is absent. The same adapter is used for both APIs. The Microsoft Basic Render Driver (WARP) is never chosen by Auto or by "GPU".
- **Test hooks**: the request members `gpu_adapter` (`"hardware"` default, or `"software"` for WARP) and `gpu_api` (`"auto"` default, `"d3d12"`, `"d3d11"`) exist for the tests and are never offered by a UI. They are request parameters, not environment variables (no hidden input). WARP exists for both APIs on Windows 10 and 11.
- **Not in this feature**: letting the person pick an adapter (spec Edge Cases).

## D10 - Memory and limits

- **Decision**: GPU bytes = `8 x nx x ny` (residual and target_mask) + `8 x K` (transmittance table, `K = max_layers + 1`) + `N^2 / 2` (admissibility bits) + `112 x N` (nail records and per-candidate buffers) + `4 x (lines + 1)` (steps) + about 1 MB. The budget is `IDXGIAdapter3::QueryVideoMemoryInfo` (Budget) when available, else 50 % of the dedicated memory.
- **Single buffer limit**: a Direct3D 11 resource is guaranteed to hold 128 MB. The same limit applies to both APIs, so that the choice of API never changes which computations are accepted. Each canvas buffer holds 4 bytes per pixel, so a canvas of more than 33.5 million pixels, or more than about 16,000 nails (admissibility bits, 4 N^2 bits), is refused for the GPU with the reason of D8, and "Auto" uses the CPU.
- **FR-009**: no lower resolution level is chosen because of GPU memory. The level is chosen by the host memory rule of spec 006 D9, whatever the engine.
- **Residual range**: residual is in [-25,600,000, 1,418,000] (at most 100,000 lines take 256 units each, spec 006 bounds), so int32 is exact. The target layers fit in 24 bits (at most 1,418,000).

## D11 - Kernel inventory

| Kernel | Group | Role |
|---|---|---|
| `selftest` | 64 | Compares the 64-bit helpers and the coverage test with CPU references (tests only). |
| `begin`, `geometry`, `gains`, `select`, `apply` | see D6 | The iteration. The CPU uploads the initial state, the tables and the initial error, so there is no init kernel. |

The coverage test uses a float pre-filter (a pixel clearly inside or outside the band by a margin is decided in float) and the exact 128-bit integer test only for the ambiguous pixels. This is an optimisation of the same exact predicate, kept only if S-G1 shows it helps.

## D12 - Tests, written first, not run until the owner orders it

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
  9. Fallbacks with a fake loader (an injectable table of the entry points: `LoadLibrary`, `D3D12CreateDevice`, `D3D11CreateDevice`, `CreateDXGIFactory`, `D3DCompile`, memory query) and a fake clock: no DLL, no Direct3D 12 (falls back to Direct3D 11), no device at all, feature level 10, compile error, memory too small, job too large.
  10. C API: `gpu_info`, engine refusal and acceptance, `job_engine`, settings fields.
  11. Hardware (tagged): the reference computation on the hardware adapter: speed ratio (SC-001), number of CPU waits (SC-007), report. "Not run, no hardware adapter" is reported as such, never as a pass.
- **Per API**: layers 1 to 7 and 11 run once for each API (Direct3D 12 and Direct3D 11). A twelfth layer checks that the two APIs give the same sequence on the same adapter: they run the same shaders, so equality is the expectation, and a difference is a defect reported to the owner.
- **Host-independent**: layers 1 to 10 run on WARP, so they run on hosted runners.

## D13 - Fallback declaration and compile switch

- **Decision**:
  - Compile switch `LOOMORA_HAS_GPU_ENGINE` (`core/src/internal/config.hpp`), set by CMake option `LOOMORA_GPU_ENGINE`. Default ON for MSVC on Windows x64 and ARM64 (the `host-msvc` and `host-msvc-arm64` presets), OFF for every other toolchain. Without it the engine files compile to nothing, `gpu_info` reports "usable": false with the reason "This build has no GPU engine.", and the request `engine: gpu` is refused.
  - Two entries in `docs/implementation/validation/fallbacks.json`:
    - `gpu-engine`: the CPU engine, compile-time on every platform except `windows-11-x64` and `windows-arm64`, run-time on those two when the report says unusable (conditions of D8).
    - `gpu-d3d11-api`: the Direct3D 11 back end, run-time on `windows-11-x64` and `windows-arm64` when no Direct3D 12 device is created at feature level 11_0.

## D14 - Result settings and API additions

- **Decision** (details in `contracts/`):
  - The settings object (spec 006 D14) keeps `engine` and now holds the engine used (`"cpu"` or `"gpu"`). It gains `engine_requested`, `gpu_adapter` and `gpu_api` (`"d3d12"` or `"d3d11"`, the last two only when the GPU ran).
  - `loomora_path_api_version()` becomes 2. New functions: `loomora_path_gpu_info`, `loomora_path_job_engine`. The request accepts `engine: "gpu"` and the optional `gpu_adapter` and `gpu_api`. The progress struct is unchanged.
  - A project saved after a GPU run opens in an application without GPU support: `settings.json` is free-form (spec 002) and unknown members are ignored (FR-012).
- **OWNER**: keeping `engine` as "the engine used" changes the meaning for readers that took it as "requested". No reader depends on it today (the writer always wrote `cpu`).

## D15 - Admissibility upload

- **Decision**: `AdmissibilityTable` gains a read-only export of its bits in the layout of data-model.md (state `(i, ri)`, then `j`, then `rj`). The CPU engine does not use it. The table class otherwise does not change. The bit order of the existing implementation is read when the task is written, and the export converts only if it differs.

## D16 - Build, CI and cross-target checks

- **Decision**: the engine, with both back ends, builds in the `host-msvc` and `host-msvc-arm64` presets only. `python tools/verify.py --changed` picks up the new tests once each file is added to the explicit list of `core/tests/CMakeLists.txt`. The cross builds (MinGW Windows 2000, Linux, Android, WebAssembly, Apple) must still configure and compile with the engine off. This is checked in the last step of the plan and reported.
- **ARM64**: `windows-arm64` is built and never run (platform record, verdict not tested). The GPU engine on ARM64 is built, and its tests are not run unless the owner gives a run target. This is reported as not verified.

## D17 - Risks

| Risk | Handling |
|---|---|
| The speed-up stays below 5 times (dispatch overhead at small nail counts, full scan at large ones). | Spike S-G1 first. Remedies: fewer dispatches (merge `begin` into `select`, merge `geometry` into `gains`), skip the gain of candidates that do not fit unless none fits, the float pre-filter, the upper-bound cache. |
| Float geometry gives results that differ visibly from the CPU. | The comparison battery measures it from the first kernel on. The owner decides the tolerance afterwards (Clarifications). The geometry is kept as exact as D3 allows. |
| A driver compiles the 128-bit emulation or the float code differently from WARP. | Arithmetic and geometry tests also run on the hardware adapter (D12 layer 11). |
| `d3dcompiler_47.dll` absent on a minimal system. | Capability report says unusable, CPU is used. |
| The two back ends behave differently (barriers, resource states, driver paths). | The same shaders and tests run on both. The cross-API sequence test (D12) and the per-API hardware tests catch a divergence. |
| Shader compile time at first use (about 0.1 to 1 s). | Done once per process, in the capability report, off the UI thread, shown as "Checking the graphics card...". |
| Per-line work grows with the nail count. | D6 "Scale". Auto threshold from S-G1 if needed. |
