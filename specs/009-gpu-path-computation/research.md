# Research: GPU Path Computation (spec 009)

Phase 0 output. Each decision names the requirement it answers and the alternative rejected. Items marked **OWNER** are defaults chosen here. The owner may change them before tasks are written. Spikes (S-G1, S-G2) are measured before the work that depends on them starts.

## D1 - GPU API: Direct3D 11 compute shaders, loaded at run time

- **Decision**: the GPU engine uses Direct3D 11 compute (feature level 11_0, HLSL shader model 5.0). `d3d11.dll`, `dxgi.dll` and `d3dcompiler_47.dll` are loaded with `LoadLibrary` and `GetProcAddress`. The library has no link-time dependency on them. The HLSL sources are embedded in the library as text and compiled at the first use of the engine (`D3DCompile`), then cached for the life of the process.
- **Rationale**:
  - The work is a few buffers and four to six small kernels. Direct3D 11 needs no explicit synchronization, no descriptor heaps and no command allocators. Direct3D 12 adds about three times the code for no gain here.
  - Every Windows 10 and 11 driver, on x64 and ARM64, offers a D3D11 device. The software device WARP gives a deterministic device on machines without a GPU, so the equivalence tests run on any host and on hosted CI runners (FR-015).
  - Loading at run time makes "no usable GPU" a normal run-time answer (missing DLL, no device, old feature level, compile error). It is the run-time check that the project rule "Fallbacks" prescribes for one binary that serves many systems. The Windows 2000 build is unaffected.
  - No build-time shader compiler is needed (no `fxc.exe` or `dxc.exe`), so no generated binary is committed or required on the build host.
- **Alternatives rejected**:
  - Direct3D 12: more code, no benefit for this workload. Int64 shader support is optional there too.
  - Vulkan compute: needs a loader and a driver that are not guaranteed on Windows ARM64.
  - OpenCL: not installed by default on Windows.
  - wgpu, Dawn: wgpu is a Rust crate (the requirements name is historic, backend is C++11), Dawn is C++17 and very large.
  - CUDA: one vendor.
- **Later platforms**: Metal (Apple), Vulkan (Linux, Android) and WebGPU are separate features. The seam for them is the `LineSearch` interface (D4), not a shader translation layer built now.

## D2 - Stage by stage placement and the three deviations

The spec Scope table lists six stages. After reading the CPU code, three of them cannot move whole without breaking FR-005 (same result) or the single-source rules. **OWNER**: the spec text of FR-002 and of the Scope table is amended to match, or the owner asks for a different plan.

| Stage | Plan | Why |
|---|---|---|
| Admissibility table | **Stays on the CPU** | It is built with the Clipper2 port (offset, difference) and nanoflann. The CPU rule keeps a 1 micrometre margin that depends on Clipper2 internals. A GPU version would be a new rule, so it would change CPU results too. Measured: 1.31 s for 250 nails (spike S-P1 of spec 006), against about 60 s for the search. A GPU admissibility is a separate spec with its own definition. |
| Target preparation | **Split.** The image adjustments (`image_ops::adjust`) stay on the CPU. Window, luma, box resample, layer table lookup and the mask raster move to the GPU (milestone M2). | `adjust` uses `double`, `exp` and `pow`, and it is the code of the editor too. A shader cannot reproduce it bit for bit. The rest is integer. |
| Line search | GPU (M1) | The cost center. |
| Residual update | GPU (M1) | Same buffers as the search. |
| Error | GPU (M1) | Integer sum of table lookups, exact. |
| Preview and thumbnail | GPU (M3), **not byte-identical** to the CPU drawing | The CPU drawing rasterizes tangents in `double`. The GPU drawing is read from the layers already on the GPU. Both show the same string layers, the bytes differ. FR-005 does not cover the thumbnail. **OWNER**. |

## D3 - Equivalence by construction: integers only, CPU geometry

- **Decision**: every value that decides a choice is an integer computed with the same formulas as `greedy.cpp`. The things that use `double` on the CPU stay on the CPU:
  - The candidate geometry of a state (tangent points rounded to micrometres, tangent length, angles) is computed by the existing `make_candidate` on the CPU. Only its rounded integer points go to the GPU.
  - The string budget (`step_length`, with `atan2` and `fmod`) is evaluated on the CPU for the candidates of the current state. The result is a `fits` flag per candidate, sent with the candidates.
- **On the GPU**: the coverage test `covers` (exact, 128-bit products emulated), the sum of residuals and the pixel count of a segment, the gain `kLayer * (2 * sum - count * kLayer)`, the argmax with the tie rule (larger gain, smaller nail, clockwise first), the residual update, the transmittance table and the error sum.
- **Why it gives the same sequence**: the CPU lazy greedy returns the argmax of the full scan (spec 006 D7, proven there, tested there). The GPU does the full scan. Integer sums do not depend on the order of the additions, so a parallel reduction gives the same value. Gains never grow (spec 006 D7), so dropping candidates whose gain is not positive is the same on both engines.
- **No `double` in shaders**: HLSL `double` support is optional and its rounding is not specified. HLSL `float` is not used for any decision.
- **Band superset**: `visit` restricts the columns of each row with a floating-point band, "widened by two pixels, `covers` stays the test". The GPU uses an integer band that is a proven superset of the covered pixels (checked by a property test against `covers` on random segments, D12). The covered set is the same.

## D4 - Software structure: one interface, two engines

- **Decision**: introduce `LineSearch` (abstract) in `core/src/path/line_search.hpp` with the methods of today's `GreedySearch`: `run`, `steps`, `lines`, `length_um`, `error_percent`. `GreedySearch` (CPU, unchanged algorithm) implements it, `GpuSearch` is new. `Job` holds a `std::unique_ptr<LineSearch>` and a small factory chooses the engine (D8).
- **Rationale**: two real implementations justify the interface (general guidelines, section 3). The GPU twin has the same resumable `run(max_lines, callback)` contract, so Stop, progress and "advance N then N equals advance 2N" hold unchanged.
- **Change to `GreedySearch`**: only the base class and `override`. The CPU code path is not modified (FR-003).

## D5 - 64-bit arithmetic on the GPU

- **Decision**: shader model 5.0 has no 64-bit integers. A small HLSL include (`int64.hlsli`) provides `u64` and `i64` as `uint2` pairs: add, subtract, compare, shift, 32x32 to 64 multiply, 64x64 to 128 multiply (for `covers`), and the group reduction of a signed 64-bit sum. `mul_q32`, `ln_q32` and `exp_neg_q32` of `fixed_math.cpp` are ported on top of it, line for line.
- **Tests**: a self-test kernel runs every helper on edge values and a fixed pseudo-random set (LCG, fixed seed, 100,000 cases) and compares with the CPU functions bit for bit (T-tests in the plan).
- **Alternative rejected**: shader model 6 `int64`. It is optional hardware support and needs the DXC compiler, so it would shrink the set of usable GPUs for no benefit.

## D6 - Data on the GPU and the per-line round trip

- **Decision**: resident buffers for the whole run: `residual` (int32 per pixel), `target_mask` (int32 per pixel, the target layers in the low 24 bits and the mask in bit 31), the transmittance table (uint2 per layer count, up to 1.42 million entries at transparency 0.001, 11 MB), and the accumulator of the error sum. Sizes fit: residual is in [-25.6 million, 1.42 million] (at most 100,000 lines, each takes 256 units from a pixel), so int32 is exact (spec 006 bounds, data-model.md of this spec).
- **Per line** (one command submission, one readback):
  1. Apply the previous line (kernel C: subtract the layer from the covered pixels, add the change of the error sum). Skipped for the first line.
  2. Evaluate the gains of the candidates of the current state (kernel A: one thread group per candidate, strided over the band, group reduction of count and sum).
  3. Reduce to the best candidate (kernel B, one group): best index, best gain, "any positive gain", and copy the error sum.
  4. Read back 32 bytes (staging buffer, `Map`).
- **Upload per line**: the candidates of the current state (16 bytes each: two points as int32, nail index, flags) and their `fits` flags. 4 KB at 250 nails, 320 KB at 10,000 nails.
- **Stop checks, selection of the next state, steps and callback stay on the CPU** (as in `Search::run`), in the same order, so the stop reasons are the same.
- **Cost model** (to confirm by spike S-G1): a line is about 500 candidates times a few thousand pixel tests, so it is tens of microseconds of GPU time plus a round trip of about 0.2 to 0.5 ms. 1,435 lines would take about one second, against about 60 s on the CPU. SC-001 asks for 5 times.

## D7 - Dispatch size and the driver time limit

- **Decision**: no dispatch handles more than a bounded amount of work: kernel A is one group per candidate (about 256 threads), kernel C is one group. The longest segment of a 25 megapixel canvas is about 5,000 pixels long, so a dispatch is far below the 2 second driver limit. Whole-canvas kernels (M2 prepare, error initialisation, M3 preview) are cut into tiles of at most 4 million pixels per dispatch.
- **Note**: the owner dropped the "GPU lost during a run" requirement (Clarifications 2026-12-06). The tile rule stays because it costs nothing and removes the main cause of such a loss.

## D8 - Engine choice, "Auto" and capability

- **Decision**: the backend owns the choice (constitution II). `Engine` of the request gains `kEngineGpu`.
  - `cpu`: CPU engine.
  - `gpu`: GPU engine or a refusal with the reason (FR-008).
  - `auto`: GPU when the capability report says usable and the canvas fits (FR-009), CPU otherwise.
- **Capability report**: computed once per process, on the first call to `loomora_path_gpu_info` or the first job that asks for GPU or Auto. Steps: load the DLLs, pick the adapter (D9), create the device at feature level 11_0, compile the kernels, read the memory budget. Each failing step gives a short reason. The report is cached, with a refresh on request.
- **"Worth using" for Auto**: starts at "always GPU when usable". The spec leaves a size threshold to measurement. Spike S-G1 records the CPU and GPU times for 50, 250 and 1,000 nails on a small and a large canvas. A threshold is added only if the GPU is slower than the CPU somewhere that matters.
- **Reasons shown to the person** (one line each): "No graphics driver found.", "The graphics card does not support Direct3D 11 compute (feature level 11_0 needed).", "The shader compiler is missing.", "Not enough video memory: needs N MB, N MB free.", "This frame is larger than the largest buffer the GPU allows."

## D9 - Adapter choice and WARP

- **Decision**: DXGI enumerates adapters. The engine uses the first hardware adapter ordered by `DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE` (factory 6) or by dedicated memory when factory 6 is absent. The Microsoft Basic Render Driver (WARP) is never chosen by Auto or by "GPU".
- **Test hook**: the request member `gpu_adapter` is `"hardware"` (default) or `"software"`. `"software"` selects WARP. It exists for the tests and is never offered by a UI. It is a request parameter, not an environment variable (no hidden input).
- **Not in this feature**: letting the person pick an adapter (spec Edge Cases).

## D10 - Memory

- **Decision**: GPU bytes = `8 x nx x ny` (residual and target_mask) + table (`8 x (max_layers + 1)`) + `80 x nails` (candidate buffers, data-model.md) + about 1 MB of small buffers. The budget is `IDXGIAdapter3::QueryVideoMemoryInfo` (Budget) when available, else 50 % of the dedicated memory. A single D3D11 resource is limited to 128 MB at the lowest guaranteed limit, so `8 x nx x ny` over that is checked per buffer: a canvas of more than 33.5 million pixels is refused for the GPU (reason in D8), and "Auto" uses the CPU.
- **FR-009**: no lower resolution level is chosen because of GPU memory. The level is chosen by the host memory rule of spec 006 D9, whatever the engine.
- **Host memory**: the GPU path does not build the host canvas (17 bytes per pixel on the CPU), so it needs less host memory than the CPU engine once M2 is done. Before M2 it still builds it, and the estimate stays that of spec 006.

## D11 - Kernel inventory

| Kernel | Group | Work | Milestone |
|---|---|---|---|
| `int64_selftest` | 64 | Compares the 64-bit helpers and the fixed-point functions with the CPU values (tests only). | M1 |
| `build_table` | 256 | Fills the transmittance table `T[k] = exp_neg_q32((c k + 128) / 256)`. | M1 |
| `init_error` | 256 | Sum over the mask of `gap(target, target)`, group reduction. | M1 |
| `gains` (A) | 256 | One group per candidate: count and sum over the band. | M1 |
| `argmax` (B) | 256 | Best candidate by (gain, nail, rotation). | M1 |
| `apply` (C) | 256 | Subtract the layer, update the error sum. | M1 |
| `prepare_target` | 64 | Window, luma, box resample, layer table lookup, orientation (rows upside down). | M2 |
| `raster_mask` | 64 | Region fill by the nonzero rule and the nail outline mask. | M2 |
| `preview` | 64 | Box downsample of the placed layers to the preview size, colour from the transmittance. | M3 |

## D12 - Tests, written first, not run until the owner orders it

- **Oracle**: the CPU engine, and `core/tests/vectors-006.json` (generated by the independent `tools/gen_path_vectors.py`). A GPU run must equal both.
- **Layers**:
  1. Arithmetic: the self-test kernel against `fixed_math.cpp` and a 128-bit reference written with 32-bit limbs (D5).
  2. Band superset: a property test that the GPU band contains every pixel `covers` accepts, on random segments and pixel sizes.
  3. Equivalence: every vector, plus random small instances (6 to 40 nails, canvases 32 to 160 pixels), both engines on WARP, compare `GreedyResult` (steps, stop, lines, length, error) and the canvas residual after each run.
  4. Stops: line limit, length limit (including the `fits` flag), error threshold, no improvement, user stop. Same reason and same line as the CPU.
  5. Resume: `run(n)` then `run(m)` equals `run(m)`.
  6. Fallbacks with a fake loader (an injectable table of the five entry points: `LoadLibrary`, `D3D11CreateDevice`, `CreateDXGIFactory`, `D3DCompile`, memory query): no DLL, no device, feature level 10, compile error, memory too small, buffer too large. Each gives the documented reason and the documented Auto and forced results.
  7. C API: `gpu_info`, engine refusal and acceptance, `job_engine`, settings fields.
  8. Real hardware: the same equivalence set on the hardware adapter of the dev machine, marked as hardware tests. They are reported "not run" when no hardware adapter exists, never "passed" (FR-015).
- **Host-independent**: layers 1 to 7 run on WARP, so they run on hosted runners.

## D13 - Fallback declaration and compile switch

- **Decision**:
  - Compile switch `LOOMORA_HAS_GPU_ENGINE` (`core/src/internal/config.hpp`), set by CMake option `LOOMORA_GPU_ENGINE`. Default ON for MSVC on Windows x64 and ARM64 (the `host-msvc` and `host-msvc-arm64` presets), OFF for every other toolchain. Without it the engine files compile to nothing, `gpu_info` reports "usable": false with the reason "This build has no GPU engine.", and the request member `engine: gpu` is refused as before.
  - One entry in `docs/implementation/validation/fallbacks.json`, id `gpu-engine`, listing the platforms that take the CPU engine (all except `windows-11-x64` and `windows-arm64`, which take it only at run time when the capability report says unusable). The record names the run-time conditions of D8.
- **Why a single entry**: the project rule asks for the fallback to apply to the case at fault only. The CPU engine is used there and the GPU engine stays everywhere it works.

## D14 - Result settings and API additions

- **Decision** (details in `contracts/`):
  - The settings object (spec 006 D14) keeps `engine` and now holds the engine used (`"cpu"` or `"gpu"`). It gains `engine_requested` (`"auto"`, `"cpu"`, `"gpu"`) and `gpu_adapter` (the adapter name, only when the GPU ran).
  - `loomora_path_api_version()` becomes 2. New functions: `loomora_path_gpu_info`, `loomora_path_job_engine`. The request accepts `engine: "gpu"` and the optional `gpu_adapter`. The progress struct is unchanged.
  - A project saved after a GPU run opens in an application without GPU support: `settings.json` is free-form (spec 002) and unknown members are ignored (FR-012).
- **OWNER**: keeping `engine` as "the engine used" changes the meaning for readers that took it as "requested". No reader depends on it today (the writer always wrote `cpu`).

## D15 - Build, CI and cross-target checks

- **Decision**: the engine builds in the `host-msvc` and `host-msvc-arm64` presets only. `python tools/verify.py --changed` picks up the new `core/tests/path/gpu/` tests through the existing glob. The cross builds (MinGW Windows 2000, Linux, Android, WebAssembly, Apple) must still configure and compile with the engine off: this is checked in the plan's last step and reported.
- **ARM64**: `windows-arm64` is built and never run (platform record, verdict not tested). The GPU engine on ARM64 is built, and its tests are not run unless the owner gives a run target. This is reported as not verified.

## D16 - Risks

| Risk | Handling |
|---|---|
| A driver compiles the 128-bit emulation differently from WARP. | The arithmetic self-test runs on the hardware adapter too (hardware tests, D12 layer 8). |
| The per-line round trip dominates and the speed-up stays below 5x. | Spike S-G1 measures it first. If it fails, batch several lines per submission when the budget is not binding (the `fits` flags already allow it), or send the top 16 candidates and select on the CPU. |
| `d3dcompiler_47.dll` absent on a minimal system. | Capability report says unusable, CPU is used. |
| Shader compile time at first use (about 0.1 to 1 s). | Done once per process, in the capability report, off the UI thread, and shown as "Checking the graphics card...". |
| Exact equality fails on some corner (ties, overflow). | The tie rule and the 64-bit bounds are in the tests (D12 layers 1 and 3). A mismatch is a bug of the GPU engine, never accepted silently (spec Assumptions). |
