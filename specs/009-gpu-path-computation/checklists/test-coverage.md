# Test coverage of spec 009 (GPU path computation)

Task T019 of iteration 3, written from the code and the tests of the branch `feat/gpu-compute-t019` (created from
`feat/gpu-compute`, iterations 1 and 2 merged). The map starts from the coverage notes of `tasks.md` and checks each
entry against the code. Nothing here was run: the tests are run by T024. The tests that T019 added are listed in
section 5.

Status values:

- **covered**: a test asserts the behaviour. The names are the test case names.
- **indirect**: no test asserts the item alone, but the tests named exercise it.
- **partial**: part of the behaviour is asserted, the rest is not. The gap is named.
- **none**: no automated test. The reason is given.

Files of the GPU tests: `core/tests/path/gpu/` (run on a Direct3D 12 build), `core/tests/path/gpu_pure/` (every
build), `core/tests/path/gpu_off/` (only a build without the engine, so never on the host MSVC build).

## 1. Functions, classes, kernels, C API, members and UI

### 1.1 Pure modules and runtime

| # | Feature | Tests | Status |
|---|---|---|---|
| F01 | `unusable_reason` (research D8 texts) | "unusable reasons are the texts of research D8" (gpu_pure) | covered |
| F02 | `max_buffer_mb_for` | "max_buffer_mb is min(max(128, dedicated / 4), 2048)" (gpu_pure) | covered |
| F03 | `unusable_report` | "capability JSON of an unusable GPU carries the reason" (gpu_pure) | covered |
| F04 | `capability_report_json` | "capability JSON of a usable GPU has the members of the contract", "capability JSON of the software adapter says software true" (gpu_pure) | covered |
| F05 | `append_json_string` | "capability JSON escapes quotes, backslashes and control bytes", "capability JSON copies UTF-8 bytes unchanged" (gpu_pure, through the report writer) | indirect |
| F06 | `GpuError` thrown and caught | "GPU batch: a creation that throws leaves no live GPU object" (gpu) | covered |
| F07 | `gpu_bytes_of` | "gpu_bytes_of gives the example of data-model.md", "gpu_bytes_of counts every term of the formula", "gpu_bytes_of of an empty job is the fixed megabyte" (gpu_pure) | covered |
| F08 | `choose_engine`, engine cpu | "cpu request uses the CPU when the GPU is usable", "cpu request uses the CPU when the GPU is unusable" (gpu_pure) | covered |
| F09 | `choose_engine`, engine gpu (refusals and use) | "gpu request uses the GPU when usable and the job fits", "gpu request is refused with the driver reason when no driver is found", "gpu request is refused when the build has no GPU engine", "gpu request is refused for memory with the size and the budget", "gpu request is refused when a canvas buffer is above the single-buffer limit", "nail count above the single-buffer limit is refused" (gpu_pure) | covered |
| F10 | `choose_engine`, engine auto (fallback, never refused) | "auto request uses the GPU when usable and the job fits", "auto request uses the CPU with the GPU reason when the GPU is unusable", "auto request uses the CPU with the memory reason when the memory is too small", "auto request uses the CPU when the canvas is above the single-buffer limit", "auto request is never refused because of the GPU" (gpu_pure) | covered |
| F11 | Auto threshold ("worth using") | "auto threshold keeps a job with few nails on the CPU", "auto threshold admits a job at the threshold", "gpu request ignores the auto threshold", "zero auto threshold means always the GPU when usable" (gpu_pure) | covered |
| F12 | Single-buffer limits of research D10 | "memory check accepts a budget of exactly the estimate", "memory check refuses a budget one megabyte below the estimate", "canvas of exactly the single-buffer limit is accepted", "nail count at the single-buffer limit is accepted", "128 MB single-buffer limit allows 33554432 pixels", "128 MB single-buffer limit allows 16384 nails" (gpu_pure) | covered |
| F13 | `next_batch_lines` (batch policy) | the 15 tests of gpu_pure/test_gpu_batch_policy.cpp, from "first batch of a run has 16 lines" to "batch size stays between one line and the cap for every input" | covered |
| F14 | `gpu_state.hpp` layout and stop codes | static asserts, and the stop and state tests of test_gpu_runs.cpp | indirect |
| F15 | `shader_text.hpp` embedded kernel texts | "the check compiles the engine kernels for cs_5_1 with IEEE strictness" (gpu) | indirect |
| F16 | Loader seam, `system_loader_table` (LoadLibraryExW flags, bare names) | "the three libraries load by bare name with the system folder flag", "every library load of a failing check uses the system folder flag" (gpu) | covered |
| F17 | Clock seam, `system_clock`, injected clock | "the runtime reads time through the injected clock" (gpu) | covered |
| F18 | `GpuRuntime::capability`, `refresh_capability` (cache) | "the capability report is cached until a refresh", "the report of each adapter kind is cached on its own", "gpu_info: a second call returns the cached report, and a refresh gives the same usable answer" (gpu) | covered |
| F19 | Adapter choice (hardware first, WARP only on request) | "no hardware adapter gives the driver reason, and WARP is never chosen", "the hardware adapter is chosen before the software adapter", "the software report takes WARP even when a hardware adapter comes first", "the software report is unusable when no WARP adapter exists" (gpu) | covered |
| F20 | Driver checks: d3d12.dll, dxgi.dll, feature level 11_0 and 10, d3dcompiler_47.dll | "no d3d12.dll gives the driver reason and creates no device", "a device that fails at feature level 11_0 gives the Direct3D 12 reason", "a device at feature level 10 gives the Direct3D 12 reason", "a missing d3dcompiler_47.dll gives the shader compiler reason" (gpu) | covered |
| F21 | Kernel compile (cs_5_1, IEEE strictness, messages) | "a kernel that does not compile gives the kernel reason and its messages", "the check compiles the engine kernels for cs_5_1 with IEEE strictness", "the kernels compile without a hardware adapter, for the software engine" (gpu) | covered |
| F22 | Memory budget query and its fallback to half the dedicated memory | "a memory budget that cannot be read takes half of the dedicated memory", "a memory budget that is not offered takes half of the dedicated memory" (gpu) | covered |
| F23 | Missing entry points (DXGI, adapter, device, serializer, compiler, budget) | "a missing entry point fails the step that needs it" with six sections (gpu) | covered |
| F24 | Release of COM objects after a check | "the check releases every COM object except the factory it keeps", "a failed check releases the adapter and the device it created" (gpu) | covered |
| F25 | `GpuRuntime::create_device`, `live_gpu_objects` | "live-object counter counts devices, buffers and kernels", "creation that fails leaves the live-object counter unchanged" (gpu) | covered |
| F26 | `GpuRuntime::kernels`, `compile_kernel`, `compile_error` | the kernel tests of F21, and gpu_test_device.hpp | covered |
| F27 | Software engine (WARP) report | "the software report is usable on WARP without a hardware GPU", "a software device is refused when the kernels did not compile" (gpu) | covered |
| F28 | Disabled build: unusable report, refused request, auto on the CPU | "the capability report of a build without the GPU engine is unusable", "a request for the GPU engine is refused in a build without it", "auto takes the CPU in a build without the GPU engine, with the same reason" (gpu_off) | covered |
| F29 | Other Direct3D failures (HRESULT to reason) | only the feature level, the missing entry points and the missing compiler are tested | partial |

### 1.2 Device (iteration 2, D3D12Device)

| # | Feature | Tests | Status |
|---|---|---|---|
| F30 | `create_buffer` (storage, upload, readback) and `upload` | "upload reaches the readback from a storage and from an upload buffer" (gpu) | covered |
| F31 | `download` | "download reads a storage buffer after its submission" (gpu) | covered |
| F32 | `register_kernel`, `record_batch` (dispatch with constant buffer) | "dispatch adds the constant buffer addend to a storage buffer", "batch of 1,000 dispatches runs every step in order" (gpu) | covered |
| F33 | Shader resource views (8-byte elements), unordered access views (16-byte elements) | "shader resource view reads 8-byte elements of an upload buffer", "unordered access view writes 16-byte elements" (gpu) | covered |
| F34 | UAV barrier between dependent dispatches | "UAV barrier orders a dispatch that reads what the previous one wrote" (gpu) | covered |
| F35 | `record_copy` | "upload reaches the readback from a storage and from an upload buffer" (gpu) | covered |
| F36 | `submit_and_wait` | "second submission reads the writes of the first", "empty submission is valid" (gpu) | covered |
| F37 | `release_buffer` and the destructor (recorded work) | "destroying a device with recorded work releases every object", "live-object counter counts devices, buffers and kernels" (gpu) | covered |

### 1.3 GPU search (iteration 2, GpuSearch)

| # | Feature | Tests | Status |
|---|---|---|---|
| F38 | `GpuSearch` construction, `run`, `steps`, `lines`, `length_um`, `error_percent` | the tests of test_gpu_runs.cpp and test_gpu_batches.cpp, and the comparison battery (test_gpu_compare.cpp) | covered |
| F39 | Stop conditions: line limit, length limit, error threshold, no improvement | "GPU run: the line limit ends the call and the run can go on", "GPU run: the length limit ends the run with its reason", "GPU run: the error threshold ends the run with its reason", "GPU run: no improvement ends the run at the start" (gpu) | covered |
| F40 | Callback cancel (user stop) after the current batch | "GPU batch: the callback cancel stops after the current batch", "GPU batch: Stop leaves exactly the lines read back" (gpu) | covered |
| F41 | `batches()` and the batch count of a fast clock | "GPU batch: batches are at most a tenth of the lines on a fast clock" (gpu) | covered |
| F42 | Batch size from the time of the last batch (FR-006) | "GPU batch: each batch is sized from the time of the batch before" (added by T019), "GPU run: batch size 1 equals large batches" (gpu) | covered |
| F43 | Resumable run: `run(n)` then `run(m)` | "GPU run: run(n) then run(m) equals run(m)" (gpu) | covered |
| F44 | Every step admissible by the table, string within the budget | "GPU run: every step is admissible by the table", "GPU run: the string length stays within the budget" (gpu) | covered |
| F45 | Residual error decreases with each line (CPU replay of the steps) | "GPU run: the residual error decreases with each line (CPU replay)" (gpu) | covered |
| F46 | Determinism of the sequence | "GPU run: two runs give the same sequence" (gpu) | covered |
| F47 | Release on every exit path (search freed while running, creation throws) | "GPU batch: a search freed while running leaves no live GPU object", "GPU batch: a creation that throws leaves no live GPU object" (gpu) | covered |
| F48 | `GpuSearch` copy is deleted | compile-time only, no test | none |

### 1.4 CPU seams (iteration 1)

| # | Feature | Tests | Status |
|---|---|---|---|
| F49 | `LineSearch` interface, `GreedySearch` through it | "line search: GreedySearch through LineSearch matches run_greedy (spec 009, research D4)" (test_line_search.cpp) | covered |
| F50 | `Job` holds the search through `LineSearch` | the job tests of F68 to F74 run both engines | indirect |
| F51 | `covers_pixel`, `candidate_geometry`, `step_length_um`, `segment_gain` (CPU reference) | the arithmetic and geometry tests of test_gpu_arithmetic.cpp, and test_gpu_runs.cpp | covered |
| F52 | `percent_q32`, `gap_q32`, `build_transmittance_table`, `initial_error_sum` | test_line_search.cpp, test_gpu_runs.cpp | covered |
| F53 | `transmittance_q32` | test_lazy_equals_full.cpp (existing, unchanged) | indirect |
| F54 | `AdmissibilityTable::export_bits` | "admissibility export: each bit is admissible at its GPU index", "admissibility export: the word count rounds 4 N^2 bits up", "admissibility export: export leaves the table and its build unchanged" (test_admissibility.cpp) | covered |
| F55 | CPU engine unchanged (FR-003) | "path greedy: the reference vectors, step by step (FR-005, FR-014, SC-005)" (test_greedy_vectors.cpp, existing) | covered |

### 1.5 HLSL kernels and helpers (iteration 1, T006)

| # | Feature | Tests | Status |
|---|---|---|---|
| F56 | `selftest.hlsl` entry points `test_add64`, `test_sub64`, `test_neg64`, `test_lt_u64`, `test_lt_s64`, `test_shl64`, `test_shr64`, `test_mul_u32_u64`, `test_mul_s32_s64`, `test_mul_u64_u128`, `test_div_u64_u32`, `test_covers`, `test_group_sum64` | the nine arithmetic tests of test_gpu_arithmetic.cpp, each entry point in its operation list (add, subtract, negate, compares, shifts, multiplies, division, coverage, group sum) | covered |
| F57 | `int64.hlsli` helpers `le_u64`, `le_s64`, `le_u128`, `is_negative_s64`, `s32_to_s64`, `u64_to_float`, `s64_to_float` | no selftest entry point. Used by the coverage test, the gains, the geometry and the begin kernels | indirect |
| F58 | `covers.hlsli` exact coverage test `covers_test` | "gpu division and coverage test match the limb reference", "gpu arithmetic: 100,000 random cases of every helper" (gpu) | covered |
| F59 | `covers.hlsli` band helpers (`band_of`, `band_span`, `band_cell`, `floor_div`, `doubled_centre`, `squared_norm`, `segment_of`) | "gpu gains equal segment_gain for random canvases and candidates" and the run tests | indirect |
| F60 | `geometry.hlsl` `main`, `round_half_away`, `tangent_between`, `step_length_um` | "gpu geometry agrees with candidate_geometry and step_length_um within 1 micrometre", and the run tests | covered |
| F61 | `gains.hlsl` `main` (gains and group reduction) | "gpu gains equal segment_gain for random canvases and candidates", and the run tests | covered |
| F62 | `begin.hlsl` `main` (batch limit, error threshold, length limit) and `percent_q32` | the stop tests of F39 | covered |
| F63 | `select.hlsl` `main` (step record, state advance, stop reason) | the run tests F44 to F46 | covered |
| F64 | `select.hlsl` `preferred` (tie rule: larger gain, then smaller nail, then clockwise) | none | none |
| F65 | `apply.hlsl` `main` (residual update) | "GPU run: the residual error decreases with each line (CPU replay)" | covered |

Note on F64: the tie rule is not reached by any test. No selftest entry point exposes `preferred`, and the start state
is fixed to clockwise, so a symmetric scene does not give an exact tie that the test could assert. See section 4.

### 1.6 Request, job and settings (iteration 1 and 2)

| # | Feature | Tests | Status |
|---|---|---|---|
| F66 | Request member `engine` (auto, cpu, gpu, other refused) | "path request: engine gpu is accepted", "path request: an engine other than auto, cpu or gpu is refused" (test_request.cpp) | covered |
| F67 | Request member `gpu_adapter` (default hardware, software, other refused) | "path request: gpu_adapter is hardware when absent", "path request: gpu_adapter is hardware or software" (test_request.cpp) | covered |
| F68 | Engine resolution at job creation from the cached report | the 13 tests of test_gpu_job.cpp (fallback, refusal, adapter kind, CPU without runtime) | covered |
| F69 | Refusal messages with the `engine: ` prefix and the error codes | "A forced GPU is refused with NO_MEMORY when the budget is below the estimate", "A forced GPU is refused with NO_MEMORY when the canvas is above the single buffer limit", the driver cases of test_gpu_job.cpp | covered |
| F70 | `Job::engine` (`JobEngine`) at creation and after runs | "The engine information of a CPU job is complete at creation", "job engine: a GPU job names gpu as requested and used, its adapter and reason, and no batch yet" | covered |
| F71 | `elapsed_ms` summed over the advance calls that run | "elapsed_ms sums the clock over the advance calls that run" (test_gpu_job.cpp), "job engine: batches and elapsed_ms do not fall between advance calls, and batches rise" | covered |
| F72 | `Job::estimate_bytes` and the memory check | the memory tests of F12 and test_gpu_job.cpp | covered |
| F73 | `loomora_path_validate` accepts a GPU request and creates no device | "loomora_path_validate accepts a gpu request and creates no device", "validate: engine gpu follows the cached report, accepted when usable and refused with the reason when not" | covered |
| F74 | Both engines use the same resolution level and canvas | "Both engines use the same resolution level and canvas" (test_gpu_job.cpp) | covered |
| F75 | Settings members `engine`, `engine_requested`, `gpu_adapter` (full profile) | "settings: a CPU job records engine cpu, engine_requested cpu and no gpu_adapter", "settings: a GPU job records engine gpu, engine_requested gpu and the adapter it ran on", and the saved result in test_gpu_result.cpp | covered |
| F76 | Light copy keeps its content, no settings object | "a light copy of a GPU result keeps its steps and has no settings object" (added by T019, test_gpu_result.cpp). CPU light copy: test_result_round_trip.cpp (existing) | covered |

### 1.7 C API (iteration 2, T017)

| # | Feature | Tests | Status |
|---|---|---|---|
| F77 | `loomora_path_api_version` returns 2 | "the path API version is 2" (test_c_api_path.cpp), "the GPU API version is 2" (test_gpu_c_api.cpp) | covered |
| F78 | `loomora_path_gpu_info`: size query, capacity error, members, cache, refresh | "gpu_info: a NULL buffer gives the length of the report, which is a NUL-terminated copy", "gpu_info: a buffer one byte short gives LOOMORA_ERR_CAPACITY", "gpu_info: the report has the members of the contract, and a reason only when unusable", "gpu_info: a second call returns the cached report, and a refresh gives the same usable answer" | covered |
| F79 | `loomora_path_job_engine`: members, NULL job | "job engine: a GPU job names gpu as requested and used, its adapter and reason, and no batch yet", "job engine: a CPU job names cpu as requested and used, with no adapter", "job engine: an auto job names the engine it used, and an adapter only when that is the GPU", "job engine: a NULL job gives LOOMORA_ERR_INVALID" | covered |
| F80 | Request through the C API creates a GPU job | "a request with engine gpu and gpu_adapter software creates a job", "a software request creates a job after gpu_info has cached the hardware report", "job create: a hardware GPU request the report refuses gives LOOMORA_ERR_INVALID_ITEM" | covered |
| F81 | Stop through the C API keeps exactly the lines reported | "a GPU job stopped by its callback keeps exactly the lines it reports, and reads them back" (no timing check, see section 4) | covered |
| F82 | Progress callback called once per batch | per-batch calls are asserted at the search level (F40). The C API tests read the progress only | indirect |
| F83 | Validation messages of `engine` and `gpu_adapter` | "validate: an engine other than auto, cpu or gpu is refused with the contract message", "validate: a gpu_adapter other than hardware or software is refused with the contract message", "validate: engine auto is never refused because of the GPU" | covered |
| F84 | ABI version of `loomora.h` unchanged | "loomora.h compiled as C89 works and the ABI version stays 1" (test_c_header.cpp) | covered |
| F85 | `loomora_path.h` valid as C89 and C++98 | header_c89.c and header_cpp98.cpp include it, built by loomora_header_c89 and loomora_header_cpp98 | covered |

### 1.8 Build, docs and fallbacks (iteration 1)

| # | Feature | Tests | Status |
|---|---|---|---|
| F86 | Option `LOOMORA_GPU_ENGINE` and macro `LOOMORA_HAS_GPU_ENGINE`, test selection by CMake | the gpu and gpu_off globs of core/tests/CMakeLists.txt. The engine-on branch is tested by gpu, the engine-off branch by gpu_off | covered |
| F87 | Shader embedding (`cmake/loomora_gpu_shaders.cmake`) | every kernel of F56 to F65 is compiled through it | indirect |
| F88 | Fallback entry `gpu-engine` in `docs/implementation/validation/fallbacks.json` | none. No test reads the platform list | none |
| F89 | Requirements §2.3 (not available) and §2.4 (owner decisions) | none (documentation) | none |
| F90 | Measurement record template in `validation/results/009-gpu-path-computation/` | none (documentation, filled by T024) | none |

### 1.9 UI (iteration 1, T009 to T011)

The UI is C# (WinUI 3). The repository has no C# test project in the test scope. The checks that exist are the
static text check of `tools/check_ui_logic.py` and the scenario generator `tools/gen_ui_scenarios.py`.

| # | Feature | Tests | Status |
|---|---|---|---|
| F91 | `Native.cs` declarations `PathGpuInfo`, `PathJobEngine` | none. Used by the scenarios only when they run | none |
| F92 | `PathComputationSession`: accepts API version 1 and 2, uses the GPU functions only for 2 | none | none |
| F93 | `PathComputationSession`: progress from a callback that jumps by a batch | none | none |
| F94 | `GpuInfo.cs`: parse of the report, worker thread, cache, `Usable`, `Adapter`, `Reason` | none | none |
| F95 | GPU item enabled from the report, "Checking the graphics card..." while it is unknown | `check_ui_logic.py` (ENGINE_TEXTS in the code). Scenario `compute-engine-gpu-usable` (generated, not committed yet) | partial |
| F96 | GPU item disabled with its reason as tooltip and under the control | scenario `compute-engine-gpu-unusable` (generated, not committed yet). The tooltip is not read by any step | partial |
| F97 | Engine text before the run: `Engine: GPU (<adapter>).`, `Engine: CPU. <reason>` | `check_ui_logic.py` texts. Scenarios `compute-engine-gpu-usable` and `compute-engine-auto-cpu` (not committed yet) | partial |
| F98 | Engine text after the run with the time: `Engine: GPU (<adapter>), <time>.`, `Engine: CPU, <time>.` | `check_ui_logic.py` texts. Scenarios as F97 | partial |
| F99 | Time rule (seconds with one decimal below one minute, else minutes and seconds) | `gen_ui_scenarios.py --check` runs `check_engine_time` on the Python reference. The C# `TimeText` is not tested | partial |
| F100 | Refused forced GPU: `engine: ` message under the control, Start stays enabled | scenario `compute-engine-forced-gpu-refused` (not committed). Its fixture `path/path-gpu-refused.loomora` has no writer yet, per the generator | partial |
| F101 | Result parameters show `Engine requested` and `Engine used` (ResultItems.cs) | `check_ui_logic.py` texts only. The parameters view has no automation id, so no scenario reads it | partial |
| F102 | Engine information shown on the running page (engine used on the running page) | `check_ui_logic.py` texts only | partial |

## 2. Functional requirements

| FR | Requirement | Tests | Status |
|---|---|---|---|
| FR-001 | Engine choice offers Auto, CPU and GPU. GPU enabled when usable, disabled with its reason otherwise | F66, F73, F83 (backend). F95, F96 (UI, not committed scenarios) | partial |
| FR-002 | Every stage of the table runs on the GPU, for every line | F56 to F65 (every kernel runs in the run tests F44 to F46) | covered (tie rule, F64, not reached) |
| FR-003 | CPU engine unchanged | F49, F55 (test_line_search.cpp, test_greedy_vectors.cpp) | covered |
| FR-004 | Auto uses the GPU when usable and worth using. The page says which engine and why | F10, F11 (backend choice). F97, F98 (text, scenarios not committed) | partial |
| FR-005 | GPU implements the algorithm and stop conditions, admissible steps, residual decreasing | F39, F44, F45. The comparison battery checks every GPU result (`gpu_problem`, F44 to F46) | covered |
| FR-006 | One exchange per batch, progress at least every 250 ms, Stop within one second | F40, F41, F42, F82. The 250 ms and one-second bounds are not asserted on WARP, see section 4 | partial |
| FR-007 | Two GPU runs with the same inputs give identical sequences | F46 | covered |
| FR-008 | Progress, Stop, read-only parameters, one run at a time, close confirmation, Save as spec 006 | F81 (Stop and progress through the C API), test_gpu_result.cpp (saved result). Read-only parameters, the run rule, the close confirmation and Save are UI behaviour and not tested | partial |
| FR-009 | Fallback with Auto, refusal of a forced GPU with a reason, no half-initialised GPU, memory falls back to the CPU at the same level, result stores the level used | F16 to F24, F27, F68 to F69, F74, F09, F10, F12 | covered |
| FR-010 | Saved result records engine requested and used (with the adapter). Light copy unchanged | F75, F76 (new light copy test) | covered |
| FR-011 | Page shows the engine used, the adapter name and the time after the run | F70, F71 (backend). F98, F101, F102 (UI texts only) | partial |
| FR-012 | No format change for CPU projects. A GPU project stays readable without GPU support | test_gpu_result.cpp "the reader opens a project saved after a GPU run and ignores the engine members" (see section 4 for the name), test_result_round_trip.cpp (CPU, existing), F76 | covered |
| FR-013 | Compiled for the Windows Modern targets (x64, ARM64). Other targets build without the engine | F28, F86 (tests of the disabled build). The cross-target builds are T020, a build check, not a test | partial |
| FR-014 | Every CPU fallback declared in the fallbacks list with its platforms | F88 (none) | none |
| FR-015 | Battery checks every GPU result, compares both engines on a corpus (reference project, light and dark supports, several nail counts, three levels), reports differences, covers stop conditions, Stop and the no-GPU, driver and memory paths, GPU-less machines report not run | Corpus: vectors (light and dark supports, several nail counts), random projects, the three levels (added by T019), the reference project (added by T019). Admissibility check: `gpu_problem`. Stop and stop conditions: F39, F40. No GPU, driver, memory: F21 to F24, F28, F68 to F69. Not run on GPU-less machines: see section 4 | partial |
| FR-016 | C API additive: no ABI version change, no C++ type or exception in the header. The UI holds no computation logic | F77, F84, F85. The absence of computation in the UI is a review item | covered |
| FR-017 | No GPU resource left after the end, stop, failure or application close | F37, F47, F24, F25. Application close is UI behaviour and not tested | partial |

## 3. Success criteria

| SC | Criterion | Tests | Status |
|---|---|---|---|
| SC-001 | Reference computation at least 5 times faster on the GPU, on a hardware GPU | `reference project on the CPU and on the hardware adapter (SC-001, SC-007)` in test_gpu_hardware.cpp. Hidden tag `[.gpu-hardware]`, prints the ratio, asserts nothing. The spike of T021 measures too | partial |
| SC-002 | 100 percent of the comparison corpus gives valid GPU results and a complete report | `engine comparison: every vector of vectors-006.json on both engines (US4)`, `engine comparison: random small instances on both engines (US4, fixed seed)`, `engine comparison: the three resolution levels on both engines (US4, FR-015)`, `engine comparison: the reference project on both engines (US4, FR-015)`. The reference project steps are not checked for admissibility | partial |
| SC-003 | Every GPU result passes the CPU verification: workshop and exports | `a GPU result opens in the workshop and every result export succeeds (SC-003)` | covered |
| SC-004 | Stop within one second in 100 percent of the GPU tests. Saved result holds exactly the lines shown | `GPU batch: Stop leaves exactly the lines read back`, `a GPU job stopped by its callback keeps exactly the lines it reports, and reads them back`. The latency is asserted on hardware only: `Stop on the hardware GPU ends within one second after about 500 lines (SC-004)` (hidden) | partial |
| SC-005 | No usable GPU: Auto runs with no error and shows the engine used | `Auto takes the CPU and a forced GPU is refused when d3d12.dll is missing`, `Auto takes the CPU and a forced GPU is refused when the device is at feature level 10`, `auto takes the CPU in a build without the GPU engine, with the same reason`, `job engine: an auto job names the engine it used, and an adapter only when that is the GPU` | covered |
| SC-006 | Failure tests: no crash, no freeze, a clear reason in every case | test_gpu_fallback.cpp (24 tests), test_gpu_job.cpp refusal tests | covered |
| SC-007 | On a hardware GPU the CPU waits at most once per 10 lines | `GPU batch: batches are at most a tenth of the lines on a fast clock` (fake clock). Hardware: `reference project on the CPU and on the hardware adapter (SC-001, SC-007)` | covered |
| SC-008 | A person sees which engine ran and why, in under 10 seconds | none. Checked by hand, by design (the spec says so) | none |

## 4. Gaps and open points

Features without a test (the rows marked none or partial above) and the reasons:

1. **Tie rule (F64).** `preferred` in `select.hlsl` (larger gain, then smaller nail, then clockwise) has no test.
   Its only entry point would be a selftest kernel. A scene that makes an exact tie was not found by analysis:
   the start state is clockwise, so the reflection symmetry of a symmetric scene does not give equal gains. A test
   now would depend on an unverified tie. Remedy: a selftest entry point `test_preferred` in `selftest.hlsl`, a
   shader change outside the files of T019, or a scene checked in T024.
2. **C# UI code (F91 to F94, F99).** No test reads `Native.cs`, `PathComputationSession.cs`, `GpuInfo.cs` or the C#
   `TimeText`. The time rule is tested only on its Python reference. The check needs a C# test project, outside the
   test scope of this task.
3. **UI scenarios (F95 to F97, F100, F101).** The four `compute-engine-*.json` scenarios are generated by
   `tools/gen_ui_scenarios.py` but not committed in `tests/ui/scenarios/`. T022 runs the generator. Scenario
   `compute-engine-forced-gpu-refused` opens `path/path-gpu-refused.loomora`, which no writer produces yet. The
   parameters view (`Engine requested`, `Engine used`) and the GPU item tooltip have no automation id, so no step
   reads them.
4. **Fallback list (F88, FR-014).** The `gpu-engine` entry of `fallbacks.json` is documentation. No test checks its
   platform list against FR-013. T020 checks the builds, not the list.
5. **Admissibility of the reference project (SC-002, FR-015).** The C API gives no admissibility table, so the
   steps of the reference project on WARP are not checked for admissibility. The random and vector projects are
   checked. The check needs an internal hook or a table export that the owner would have to approve.
6. **Latency (FR-006, SC-004).** The one-second Stop bound and the 250 ms progress bound are asserted on hardware only
   (hidden tag), or through the 100 ms policy target of the pure tests and the batch sizing test of F42. No WARP test
   measures Stop with a real clock.
7. **Speed (SC-001).** Only the hardware test prints the ratio. It asserts nothing by design (the owner sets the
   factor after T021).
8. **Machines without Direct3D 12.** FR-015 asks for "not run" on GPU-less machines. The battery and the WARP tests
   call `REQUIRE` on the runtime, so a machine without `d3d12.dll` fails them. The hardware test reports "not run" as
   required.
9. **Name against assertion.** The test "the reader opens a project saved after a GPU run and ignores the engine
   members" in test_gpu_result.cpp asserts that the engine members are kept and read back unchanged. It does not
   show that a reader without GPU code ignores them, because the test build always contains the GPU code. The name
   describes a claim the test does not check.
10. **Build-only checks.** `gpu_off` tests (F28) run only on a build without `LOOMORA_GPU_ENGINE`. The host MSVC build
    never runs them. T020 builds the other targets, and T024 runs the tests of the host build only.
11. **FR-008 behaviour in the UI.** One computation at a time, read-only parameters, close confirmation and Save
    computation are spec 006 behaviour in the UI. No GPU test covers them.
12. **Spike.** `core/tests/path/gpu/spike_gpu_loop.cpp` is a measurement, not a test. T021 runs it.

Starting map (tasks.md notes) compared with the code:

- All test names used in the starting map exist. FR-013 names T020, a build check, which is not a test.
- FR-012 (T018) names a test that asserts a different thing, see gap 9.
- FR-015 needed the three resolution levels and the reference project in the battery. Both were missing and are added
  in section 5.

## 5. Tests added by T019

Each test is in its own `test:` commit, written and not run.

| Test | File | Covers | Commit |
|---|---|---|---|
| "a light copy of a GPU result keeps its steps and has no settings object" | core/tests/path/gpu/test_gpu_result.cpp | F76, FR-010 | 6e28d5a |
| "engine comparison: the three resolution levels on both engines (US4, FR-015)" | core/tests/path/gpu/test_gpu_compare.cpp (with the level parameter of `random_project`) | FR-015 level corpus, SC-002 | b8d3c9f |
| "engine comparison: the reference project on both engines (US4, FR-015)" | core/tests/path/gpu/test_gpu_compare.cpp | Reference project corpus, FR-015, SC-002 (partial, gap 5) | af9b488 |
| "GPU batch: each batch is sized from the time of the batch before" | core/tests/path/gpu/test_gpu_batches.cpp | F42, FR-006 | 0b37ae8 |

The tie rule test (F64) was not written, see gap 1. The UI tests (F91 to F102) were not written, see gap 2.

## 6. Totals

### 6.1 Features of section 1

Of the 102 features (F01 to F102):

- 84 have a test: 75 covered directly, 9 indirect.
- 9 are partial: a part has a test, the rest has none.
- 9 have no test: F48 (compile-time only), F64 (tie rule), F88 to F90 (documentation), F91 to F94 (C# code).

### 6.2 Requirements and criteria

Of the 17 functional requirements and 8 success criteria:

- Covered: FR-002, FR-003, FR-005, FR-007, FR-009, FR-010, FR-012, FR-016, SC-003, SC-005, SC-006, SC-007.
- Partial: FR-001, FR-004, FR-006, FR-008, FR-011, FR-013, FR-015, FR-017, SC-001, SC-002, SC-004.
- None: FR-014 (fallback list), SC-008 (checked by hand by design).
