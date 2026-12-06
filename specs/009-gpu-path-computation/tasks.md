# Tasks: GPU Path Computation

**Input**: plan.md, spec.md, research.md, data-model.md, contracts/c-api-path-gpu.md, contracts/ui-compute-path-engine.md, quickstart.md

**Prerequisites**: worktree `../loomora-gpu-compute`, branch `feat/gpu-compute`, docs submodule checked out.

**Tests**: included and written first (constitution IV, project TDD rule). **They are not run** until the owner orders it: no `ctest`, no `verify.py`, no spike run on the agents' own initiative. Each report says which tests were written and that they have not been run.

**Stories**: US1 compute on the GPU (P1), US2 always a working computation (P1), US3 Stop, progress, release (P2), US4 engine shown and comparison report (P2).

## Format

`- [ ] T000 [P] [US1] Description with file path`. `[P]`: different files and no dependency on an unfinished task. Paths are relative to the worktree root. `D:` paths are in the docs submodule (`docs/implementation/`), committed on its own branch `feat/gpu-compute`. No pointer move, no merge, no worktree removal without the owner's explicit approval.

## Execution

Sub-agents, each in its own git worktree created outside the repository, with `git -c protocol.file.allow=always submodule update --init docs/implementation` run right after creation. Model: proposed Sonnet for the iterations that write shaders and engine code (coding is the priority), Haiku for documentation and mechanical edits, confirmed at each launch.

| Iteration | Tasks | Agent | Notes |
|---|---|---|---|
| 1 Preparation | T001-T006 | Haiku | CMake switch, shader embedding, ADR, fallback entry, requirements |
| 2 Spike | T007-T008 | Sonnet writes, owner runs | Gate: S-G1 result before iteration 3 |
| 3a Foundation, core | T009-T017 | Sonnet | Refactors, engine choice, runtime, request. Same files in several tasks (`greedy.cpp`, `gpu_runtime.cpp`), so one agent |
| 3b Foundation, device and arithmetic | T018-T024 | Sonnet | `D3D12Device`, 64-bit helpers, disabled branch. Own agent and worktree, started when T015 is merged into the branch. Each iteration stays under the 250k-token limit of one agent |
| 4 US1 engine | T025-T037 | Sonnet | Kernels, `GpuSearch`, job, C API |
| 5 US2 and US3, core | T038, T040, T045-T047, T049, T050 | Sonnet | Fallback paths, batch policy |
| 5 US2 and US3, UI (parallel, own worktree) | T039, T041-T044, T048 | Sonnet | Compute path page, scenarios |
| 6 US4 and closure | T051-T059 (Sonnet), T060-T066 (Haiku, then Claude) | mixed | Report, cross builds, merge only after approval |

### Rules common to every sub-agent prompt (stated inline)

- Every file, comment and commit is in English. Commit titles: Conventional Commits, imperative, at most 50 characters, with the attribution line of the session.
- Work only in your worktree and on your branch. Never commit on master, never merge, never push.
- Build directories under `$HOME` (`~/loomora-build/<target>`) for WSL builds, never in `/tmp`. The Windows builds use the `host-msvc` preset directories of the worktree.
- Tests first, in their own commit (`test:`), then the code. Do not run tests, `verify.py` or the spike.
- Refactoring goes in its own commit, before the behavior change, with the existing tests unchanged.
- No new third-party library. Backend stays strict C++11. No `double` in a shader.
- Writing style of comments and docs: no em dash, no semicolon.
- Touch only the files of the task. Report any other file that seems necessary.
- A task that creates a test file adds its line to core/tests/CMakeLists.txt in the same commit (never a line for a file that does not exist yet).
- Final report of 25 lines at most: branch, commits, files, tests written (not run), what compiles, what is not verified.

---

## Phase 1: Setup (iteration 1)

**Purpose**: the build switch, the shader embedding and the documents that the decision needs.

- [ ] T001 Create the branch `feat/gpu-compute` in the docs submodule clone (`git -C docs/implementation switch -c feat/gpu-compute`) of the worktree `../loomora-gpu-compute`
- [ ] T002 Add the CMake option `LOOMORA_GPU_ENGINE` (default ON when `MSVC` and `WIN32`, OFF otherwise, for x64 and ARM64) in core/CMakeLists.txt, and the macro `LOOMORA_HAS_GPU_ENGINE` (1 or 0) in core/src/internal/config.hpp, so that every file of `core/src/path/gpu/` compiles to nothing without it
- [ ] T003 [P] Write the CMake script cmake/loomora_gpu_shaders.cmake that embeds every `core/src/path/gpu/shaders/*.hlsl` and `*.hlsli` as C string literals in a generated source in the build directory (nothing generated is committed), and call it from core/CMakeLists.txt when `LOOMORA_GPU_ENGINE` is ON
- [ ] T004 [P] Write ADR 0041 "GPU compute engine: Direct3D 12 compute, loaded at run time" in D:adr/0041-gpu-compute-direct3d12.md and add it to D:adr/README.md: decision, the alternatives of research D1, Direct3D 12 only because the application is WinUI 3 (Windows 10 and 11), CPU engine for the other graphics cards, no new dependency (system DLLs only), the HLSL kernels as the shader language mandated by requirements 2.4, recorded as an exception to constitution principle I ("no second implementation"): the principle applies to the backend (C++11), and the HLSL kernels, which implement the greedy algorithm a second time, are the documented exception (owner decision, 2026-12-06), with the simpler alternative rejected (a CPU-only speed-up does not use the GPU)
- [ ] T005 [P] Add the fallback `gpu-engine` to D:validation/fallbacks.json: macro `LOOMORA_HAS_GPU_ENGINE`, compile-time for every platform of validation/platforms/ except `windows-11-x64` and `windows-arm64`, run-time for those two (conditions of research D8), reason and description in the style of the neighbouring entries
- [ ] T006 [P] List the GPU engine as not available for each platform other than the Windows Modern UI, in docs/requirements-specification.md §2.3, and note the owner decisions of 2026-12-06 (whole loop on the GPU, results may differ) in §2.4

**Checkpoint**: the option builds with the engine files empty. ADR and fallback drafted on the docs branch.

---

## Phase 2: Spike and Foundation (iterations 2 and 3)

**Purpose**: prove the speed-up is reachable, then build what every story needs. No user story starts before T024.

### Spike S-G1 (gate)

- [ ] T007 Write the spike core/tests/path/gpu/spike_gpu_loop.cpp (its own `main`, its own Direct3D 12 loading, not registered with ctest, like core/tests/path/spike_admissibility.cpp) that runs the batch scheme of research D6 on synthetic data: 5 dispatches per line, batch of 256 lines, one readback per batch, on a 5,000 by 5,000 canvas at 50, 250, 1,000 and 4,000 nails, with and without the float pre-filter, and prints time per line, time per batch and the readback overhead
- [ ] T008 The owner orders the spike run on the dev GPU. Record the result under "Spike S-G1 result" in specs/009-gpu-path-computation/research.md (machine, adapter, driver, table of times) and state in it whether SC-001 (5 times) and SC-007 (one wait per 10 lines) look reachable. If the table shows the GPU slower than the CPU for small computations, fix the "worth using" threshold of FR-004 from it, record it in research D8 and add it as an input and a test row of T012 and T013 (if the GPU is never slower, record "always GPU when usable"). If SC-001 or SC-007 do not look reachable, apply the remedies of research D17 to the plan before T025

### Refactoring (own commits, behavior unchanged)

- [ ] T009 [P] Write core/tests/path/test_line_search.cpp: a `GreedySearch` used through a `LineSearch` pointer gives the same `steps`, `lines`, `length_um` and `error_percent` as `run_greedy` on the vectors of core/tests/vectors-006.json (tag `[path]`), and add it to the explicit list of core/tests/CMakeLists.txt
- [ ] T010 Create core/src/path/line_search.hpp (abstract `LineSearch`: `run`, `steps`, `lines`, `length_um`, `error_percent`), make `GreedySearch` in core/src/path/greedy.hpp and core/src/path/greedy.cpp implement it with no change to the algorithm, and make `Job` in core/src/path/job.cpp hold a `std::unique_ptr<LineSearch>`
- [ ] T011 Expose the CPU functions the GPU tests compare with, in core/src/path/greedy_internal.hpp and core/src/path/greedy.cpp (declared in namespace `loomora::path::detail`, definitions moved out of the anonymous namespace, bodies unchanged): `covers_pixel`, `candidate_geometry` (the body of `make_candidate`), `step_length_um` (the body of `Search::step_length`), `segment_gain` (the body of `gain_of` over a canvas), `percent_q32`, `build_transmittance_table`, `initial_error_sum`

### Engine choice, runtime and request

- [ ] T012 [P] Write core/tests/path/gpu/test_gpu_engine_choice.cpp (compiled on every target): the resolution table of data-model.md (requested cpu, gpu, auto, against usable or not, fits or not), the refusal reasons of research D8 verbatim, the memory formula `gpu_bytes = 8 W H + 8 K + N^2 / 2 + 112 N + 4 (L + 1) + 1 MiB`, the limits of research D10 refused for the GPU (a canvas of more than `max_buffer_mb / 4` million pixels, more than `sqrt(2 max_buffer_mb)` thousand nails, so 33.5 million pixels and about 16,000 nails at 128 MB), and "Auto never refuses because of the GPU", and the "worth using" threshold if T008 sets one
- [ ] T013 Implement core/src/path/gpu/engine_choice.hpp and core/src/path/gpu/engine_choice.cpp: a pure function from (engine requested, capability report, canvas size, nails, line limit, K) to (engine used, reason, refusal kind), compiled on every target, no I/O, with the "worth using" threshold if T008 sets one
- [ ] T014 [P] Write core/tests/path/gpu/test_gpu_fallback.cpp with a fake loader and a fake clock. The fake loader records the flags of every library load, and a test checks that each of `d3d12.dll`, `dxgi.dll` and `d3dcompiler_47.dll` is loaded with `LOAD_LIBRARY_SEARCH_SYSTEM32` and by bare name only. Cases: no `d3d12.dll`, no hardware adapter, Direct3D 12 device creation failing at feature level 11_0, device at feature level 10, `d3dcompiler_47.dll` missing, a kernel that does not compile, memory budget unreadable, each giving the reason of research D8 and `usable: false`, and the success case giving `usable: true` with the adapter name, `feature_level`, `dedicated_mb`, `budget_mb` and `max_buffer_mb` (128), with the cache and the refresh
- [ ] T015 Implement core/src/path/gpu/gpu_runtime.hpp and core/src/path/gpu/gpu_runtime.cpp: the loader seam (the entry points `LoadLibraryExW` called with `LOAD_LIBRARY_SEARCH_SYSTEM32` for `d3d12.dll`, `dxgi.dll` and `d3dcompiler_47.dll`, never a full path or a search of the executable folder, `D3D12CreateDevice`, `CreateDXGIFactory`, `D3DCompile`, memory query), the clock seam, the capability report with the fields of data-model.md "GPU capability report", adapter choice (hardware by `DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE`, WARP only for `gpu_adapter: "software"`), a Direct3D 12 device at feature level 11_0 or above (else unusable), the kernel compile target `cs_5_1`, creation of the `D3D12Device`, `max_buffer_mb` from the dedicated memory, kernel compile with `D3DCOMPILE_IEEE_STRICTNESS`, cache with refresh, one lock, a counter of live GPU objects for the tests
- [ ] T016 [P] Update core/tests/path/test_request.cpp: the test "path request: engine gpu is refused" (line 219) becomes "engine gpu is accepted" and `engine: "other"` is refused with the message `engine: must be auto, cpu or gpu`. Add `gpu_adapter` tests: absent gives `hardware`, `"hardware"` and `"software"` accepted, anything else refused with field `gpu_adapter`. Report the modified test in the final report
- [ ] T017 Update core/src/path/request.hpp and core/src/path/request.cpp: `Engine { kEngineAuto, kEngineCpu, kEngineGpu }`, the member `gpu_adapter` (`hardware` default, `software`), remove the `gpu` refusal at request.cpp:230, and update the comment of request.hpp:16
- [ ] T018 [P] Write core/tests/path/gpu/test_gpu_device.cpp (tag `[gpu-device]`), on WARP with a small inline kernel compiled through the runtime: create buffers of each kind, upload, a dispatch, a UAV barrier between two dependent dispatches (the second reads what the first wrote), a batch of 1,000 dispatches, readback of a staging copy, and the live-object counter back to zero after release and after a creation that throws
- [ ] T019 Create core/src/path/gpu/d3d12_device.hpp and core/src/path/gpu/d3d12_device.cpp (`D3D12Device`, a concrete class): direct queue and allocator, command list, root signature with one UAV table and one constant buffer, a pipeline state per kernel from the `cs_5_1` bytecode, UAV barriers, upload and readback heaps, a fence for the wait, every object released by the destructor, no exception, every `HRESULT` mapped to a reason of the capability report. The runtime of T015 creates it. Direct3D types stay out of every header other than d3d12_device.hpp

### 64-bit arithmetic on the GPU

- [ ] T020 [P] Write core/tests/path/gpu/test_gpu_arithmetic.cpp, first part: the `selftest` kernel results, run through `D3D12Device`, for every helper of research D5 (add, subtract, negate, compare, shift, 32 by 32 to 64 multiply, 64 by 64 to 128 multiply, 64 by 32 division) and the coverage test against references written with 32-bit limbs on the CPU, on edge values and a fixed pseudo-random set (fixed seed, 100,000 cases), bit for bit
- [ ] T021 Implement core/src/path/gpu/shaders/int64.hlsli, core/src/path/gpu/shaders/covers.hlsli (the exact coverage test of `covers`, with the optional float pre-filter off by default), core/src/path/gpu/shaders/selftest.hlsl, and the test harness core/tests/path/gpu/gpu_test_device.hpp (a `D3D12Device` on WARP through the runtime, buffer helpers, dispatch helper, live-object counter check)
- [ ] T022 Set up the structure of the test list in core/tests/CMakeLists.txt, with the lines of the files that exist at this point only: `test_gpu_engine_choice.cpp` (always built), an empty `if(LOOMORA_GPU_ENGINE)` block for the tests that need Direct3D, and an `if(NOT LOOMORA_GPU_ENGINE)` block for `test_gpu_disabled.cpp`. Every task that creates a test file adds its own line in its own commit, tag `[path]` plus the tags of quickstart.md
- [ ] T023 [P] Write core/tests/path/gpu/test_gpu_disabled.cpp, compiled only when `LOOMORA_HAS_GPU_ENGINE` is 0 (listed in the `if(NOT LOOMORA_GPU_ENGINE)` block of T022): the capability report is `usable: false` with the reason "This build has no GPU engine." and a request with `engine: "gpu"` is refused with field `engine`
- [ ] T024 Implement the disabled branch in core/src/path/gpu/gpu_runtime.cpp (the report and the refusal of T023 when the macro is 0), keeping the file empty of Windows headers in that branch

**Checkpoint**: foundation compiles. Existing path tests are unchanged. Spike result recorded.

---

## Phase 3: User Story 1 - Compute on the GPU and get a good path, faster (Priority: P1) MVP

**Goal**: `engine: "gpu"` computes a valid path on the GPU through the C API, without the CPU in the line loop.

**Independent Test**: tags `[gpu-valid]`, `[gpu-compare]` and `[gpu-hardware]` of quickstart.md sections 2 to 5.

### Tests for User Story 1 (written first, not run)

- [ ] T025 [P] [US1] Write the test of the admissibility export in core/tests/path/test_admissibility.cpp: `export_bits` gives, for every `(i, ri, j, rj)` of a small table, the bit `((i * 2 + ri) * N + j) * 2 + rj` equal to `admissible(i, ri, j, rj)`, with the word count `4 N^2 / 32` rounded up
- [ ] T026 [P] [US1] Append to core/tests/path/gpu/test_gpu_arithmetic.cpp: for random states and candidates, the GPU gain equals `segment_gain` exactly when both use the same leave and arrive points, and the GPU leave and arrive points and step length are within 1 micrometre of `candidate_geometry` and `step_length_um` (the count of exact matches is printed)
- [ ] T027 [P] [US1] Write core/tests/path/gpu/test_gpu_runs.cpp (tags `[gpu-valid]`, `[gpu-stop]`, `[gpu-batch]`, `[gpu-determinism]`): every step of a GPU run is admissible by the table, the string length stays within the budget, the residual error decreases with each line (replayed on the CPU from the steps with `segment_gain`'s update), each stop condition (line limit, length limit, error threshold, no improvement) ends with its reason, `run(n)` then `run(m)` equals `run(m)`, batch size 1 equals batch size 256, two runs give the same sequence
- [ ] T028 [P] [US1] Write core/tests/path/gpu/test_gpu_c_api.cpp: `loomora_path_api_version() == 2`, `loomora_path_gpu_info` (size query with a NULL buffer, `LOOMORA_ERR_CAPACITY` on a short buffer, the JSON members of contracts/c-api-path-gpu.md), the request with `engine: "gpu"` and `gpu_adapter: "software"` creates a job, `loomora_path_job_engine` JSON members `requested`, `used`, `adapter`, `reason`, `elapsed_ms`, `batches`, and the settings members `engine`, `engine_requested`, `gpu_adapter` (present only when the GPU ran)
- [ ] T029 [P] [US1] Write core/tests/path/gpu/test_gpu_result.cpp (tag `[gpu-result]`), after core/tests/path/test_result_workshop_export.cpp and test_result_round_trip.cpp: a result computed on the GPU (WARP) and saved with the editor opens in the workshop and the workshop steps through all its steps, every export of spec 004 succeeds (SC-003), and a project saved after a GPU run is read by the reader without any GPU code with the `settings.json` members `engine`, `engine_requested` and `gpu_adapter` ignored, no error (FR-012)

### Implementation for User Story 1

- [ ] T030 [US1] Add `export_bits` to core/src/path/admissibility.hpp and core/src/path/admissibility.cpp (read-only, in the layout of data-model.md "GPU buffers", `admissible` row), the table otherwise unchanged
- [ ] T031 [US1] Write core/src/path/gpu/shaders/geometry.hlsl: one thread per candidate (`k / 2` nail, `k % 2` rotation), the admissibility bit, the exact squared tangent length in 64-bit integers (doubled units), the unit normal in float, the offset to the tangent point rounded half away from zero then added to the integer centre, the arc with `atan2` and the CPU's sweep rule, the step length rounded to whole micrometres, the flags `valid` and `fits`, as in research D3
- [ ] T032 [US1] Write core/src/path/gpu/shaders/gains.hlsl: one group of 128 threads per candidate, rows of the segment band with an integer-safe superset of the covered columns, the exact `covers` test, group reduction of the sum (u64) and the count, `cand_gain` row, an invalid candidate returns at once
- [ ] T033 [US1] Write core/src/path/gpu/shaders/begin.hlsl, core/src/path/gpu/shaders/select.hlsl and core/src/path/gpu/shaders/apply.hlsl: `begin` pauses at the batch limit, then checks the error threshold with the 64 by 32 division (`100 q + (100 r + c / 2) / c`, rounded as `percent_q32`), then the string length limit, in the order of `Search::run`. `select` reduces `2 sum - 256 count` as a signed 64-bit value with the tie rule (larger gain, then smaller nail index, then clockwise first), appends the step `(nail << 1) | rotation`, advances the state, or sets `done` with `length_limit` (a positive candidate exists but none fits) or `no_improvement`. `apply` subtracts 256 from each covered masked pixel and adds `gap(new) - gap(old)` (signed 64-bit group reduction, `transmit` table lookups with the CPU's clamps) to the error sum
- [ ] T034 [US1] Implement core/src/path/gpu/gpu_search.hpp and core/src/path/gpu/gpu_search.cpp: `GpuSearch : LineSearch`, built on `D3D12Device`, owner of its device and buffers (released by the destructor), the buffers of data-model.md with the `residual` range [-25,600,000, 1,418,000], the upload of the canvas, the `transmit` table (`build_transmittance_table`), the admissibility bits, the nails, the initial error and the start state, `run(max_lines, callback, user)` as batches of 5 dispatches per line with one staging readback per batch (state and the new part of `steps`), the stop reasons of `loomora_path.h`, and the resumable contract of `GreedySearch::run` (a paused search continues). The header gpu_search.hpp includes no Direct3D header: `GpuSearch` holds `D3D12Device` behind a pimpl, and the layout of the state record (data-model.md "State record") and the stop reasons are in core/src/path/gpu/gpu_state.hpp, with no Direct3D dependency, so that a later CUDA engine can reuse them
- [ ] T035 [US1] Integrate in core/src/path/job.cpp and core/src/path/job.hpp: resolve the engine with `engine_choice` at creation, build the same host canvas as today, create `GpuSearch` when the engine used is `gpu` (else `GreedySearch`), measure `elapsed_ms` with the injected clock over the `advance` calls, count `batches`, keep `engine_requested`, `engine_used`, `adapter` and `engine_reason` in `Job::Impl`, and leave the CPU path unchanged
- [ ] T036 [US1] Add to core/include/loomora_path.h and core/src/c_api_path.cpp: `loomora_path_gpu_info`, `loomora_path_job_engine` (signatures and JSON of contracts/c-api-path-gpu.md), `loomora_path_api_version()` returns 2, the progress callback called per batch for the GPU engine, the error mapping (`engine: ` prefix on `LOOMORA_ERR_INVALID_ITEM` and `LOOMORA_ERR_NO_MEMORY`), no change of `LOOMORA_ABI_VERSION`, the new header text valid as C89 and C++98
- [ ] T037 [US1] Write the result settings members in core/src/c_api_path.cpp: `engine` (engine used, `"cpu"` or `"gpu"`), `engine_requested` (`"auto"`, `"cpu"` or `"gpu"`), `gpu_adapter` (only when the GPU ran), full profile only, light copy unchanged

**Checkpoint**: US1 works through the C API on WARP. Comparison and hardware tests ready to run when the owner orders.

---

## Phase 4: User Story 2 - Always have a working computation, with or without a GPU (Priority: P1)

**Goal**: the GPU choice is enabled only when usable, "Auto" falls back by itself, a forced "GPU" is refused with a reason, in the core and on the page.

**Independent Test**: tags `[gpu-fallback]` and the UI scenarios of quickstart.md sections 6 and 8.

### Tests for User Story 2 (written first, not run)

- [ ] T038 [P] [US2] Append to core/tests/path/gpu/test_gpu_fallback.cpp the job-level matrix of quickstart.md section 6 through `Job::create` with the fake loader: Auto gives the CPU with the reason, a forced GPU is refused (`LOOMORA_ERR_INVALID_ITEM`, or `LOOMORA_ERR_NO_MEMORY` for memory and size) with a message starting `engine: `, the resolution level is the same for both engines, `loomora_path_validate` never creates a device and accepts `gpu` before any capability check
- [ ] T039 [P] [US2] Add the four engine cases to tools/gen_ui_scenarios.py and the matching checks to tools/check_ui_logic.py: GPU usable (item enabled, text `Engine: GPU (<adapter>).`), GPU unusable (item disabled, reason as tooltip and text under the control), Auto on the CPU (`Engine: CPU. <reason>`), forced GPU refused (message under the engine control, Start stays enabled when another engine would work). Texts verbatim from contracts/ui-compute-path-engine.md

### Implementation for User Story 2

- [ ] T040 [US2] Finish the fallback paths in core/src/path/job.cpp and core/src/c_api_path.cpp: use the cached capability report only, forced GPU refusals and the Auto fallback with `engine_reason`, memory check against the budget and the single-buffer limits of research D10, `loomora_path_validate` as in contracts/c-api-path-gpu.md "Request"
- [ ] T041 [P] [US2] Add the P/Invoke declarations `PathGpuInfo` and `PathJobEngine` in ui/modern/windows-winui3/Native.cs, and set the `PathApiVersion() != 1` check in ui/modern/windows-winui3/Session/PathComputationSession.cs (line 144) to accept 1 and 2, using the GPU functions only when it is 2
- [ ] T042 [P] [US2] Create ui/modern/windows-winui3/Session/GpuInfo.cs: parse the capability JSON, ask on a worker thread when the page opens, cache the answer, expose `Usable`, `Adapter`, `Reason`
- [ ] T043 [US2] Update ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml.cs: remove `Planned(EngineBox.Items[2] as Control, "GPU: planned")` (line 169) and the `engine GPU` entry of `UndeliveredChoices` (line 1162), enable the `GPU` item from `GpuInfo`, show "Checking the graphics card..." until the answer, put the report's `reason` as tooltip and as text, set `EngineText` before the run as in contracts/ui-compute-path-engine.md, show an `engine: ` refusal under the control
- [ ] T044 [US2] Update the help text of the engine section in ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml (line 397 and the `EngineBox` block near line 459) so that it no longer says the GPU is planned, keeping the AutomationIds `compute.engine-combo` and `compute.engine-text`

**Checkpoint**: with and without a GPU, the page and the core agree.

---

## Phase 5: User Story 3 - Stop, progress and errors behave as on the CPU (Priority: P2)

**Goal**: Stop within one second, progress at least every 250 ms, no CPU wait per line, resources released on every path.

**Independent Test**: tags `[gpu-stop]`, `[gpu-release]`, `[gpu-batch]` and the hardware tag, quickstart.md sections 5 and 7.

### Tests for User Story 3 (written first, not run)

- [ ] T045 [P] [US3] Write two test files with the fake clock. core/tests/path/gpu/test_gpu_batch_policy.cpp, compiled on every target: the batch policy (first batch 16 lines, then scaled from the time of the last batch to take about 100 ms, at most 4,096 lines, at least 1, never above the lines left to the limit). core/tests/path/gpu/test_gpu_batches.cpp, in the `if(LOOMORA_GPU_ENGINE)` block: the callback cancel stops after the current batch, `Stop` leaves exactly the lines read back, `batches` is at most one tenth of the lines on a fast fake clock, a job freed while running and a creation that throws leave the live-object counter at zero

### Implementation for User Story 3

- [ ] T046 [US3] Create core/src/path/gpu/batch_policy.hpp and core/src/path/gpu/batch_policy.cpp (pure, compiled on every target): `next_batch_lines(lines_left, previous_lines, previous_ms)` with the rules of research D6. The file includes no Direct3D header
- [ ] T047 [US3] Wire the batch policy, the injected clock, the callback cancel and the release on every exit path (destructor, exception) into core/src/path/gpu/gpu_search.cpp, and add the optional submission of the next batch before the readback of the previous one only when no stop condition can be pending
- [ ] T048 [US3] Check ui/modern/windows-winui3/Session/PathComputationSession.cs against progress that jumps by a batch: the line counter, the error and the length update from the callback and from `ReadProgress` without assuming one line per call, Stop and the close confirmation unchanged (spec 006 FR-015, FR-016, FR-019)
- [ ] T049 [P] [US3] Write core/tests/path/gpu/test_gpu_hardware.cpp (tag `[gpu-hardware]`): the reference project (250 nails, standard resolution, up to 3,000 lines) on the CPU and on the hardware adapter, both stop reasons printed (a difference is reported, not a failure), the speed ratio (SC-001), the real Stop latency measured with the real clock (Stop after about 500 lines ends within one second, SC-004), `batches` at most one tenth of the lines (SC-007), one line per engine (time, lines, final error), and "not run: no hardware adapter" as a skip with that reason, never a pass
- [ ] T050 [US3] Add the Stop test through the C API in core/tests/path/gpu/test_gpu_c_api.cpp: Stop after about 500 lines ends within one second of the fake clock and the steps read through `loomora_path_job_read_steps` are exactly the lines reported

**Checkpoint**: Stop, progress, release and the wait count meet SC-004 and SC-007 on the tests.

---

## Phase 6: User Story 4 - Know which engine ran and see how the engines differ (Priority: P2)

**Goal**: the page and the result name the engine, and the comparison report exists.

**Independent Test**: tag `[gpu-compare]` and quickstart.md sections 4 and 8.

### Tests for User Story 4 (written first, not run)

- [ ] T051 [P] [US4] Write core/tests/path/gpu/test_gpu_compare.cpp (tag `[gpu-compare]`): both engines on every vector of core/tests/vectors-006.json and on random small instances (6 to 40 nails, canvases 32 to 160 pixels, fixed seed), one report line per project as in data-model.md "Engine comparison report", `identical` or the first differing step with both nails and rotations and the difference of the final errors. The test fails only on an invalid GPU result or a missing line, never on a difference
- [ ] T052 [P] [US4] Add the "after the run" and "saved result" cases to tools/gen_ui_scenarios.py and tools/check_ui_logic.py: `Engine: GPU (<adapter>), <time>.` with the time rule of contracts/ui-compute-path-engine.md (seconds with one decimal below one minute, else minutes and seconds), Auto on the CPU followed by its reason, and the result parameters showing `Engine requested` and `Engine used`

### Implementation for User Story 4

- [ ] T053 [US4] Create core/tests/path/gpu/compare_report.hpp and core/tests/path/gpu/compare_report.cpp: the report line writer and the first-difference finder used by T051
- [ ] T054 [US4] Make `loomora_path_job_engine` return the live `elapsed_ms` and `batches` between `advance` calls in core/src/c_api_path.cpp and core/src/path/job.cpp, and keep `engine_reason` for the three cases of data-model.md "Computation run"
- [ ] T055 [US4] Show the engine used, the adapter name and the time after the run in ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml.cs, reading `PathJobEngine` once the job ends, and show the engine used on the running page
- [ ] T056 [US4] Show `Engine requested` and `Engine used` (with the adapter name for the GPU) in the parameters view of a saved result: locate it with a search for `algorithm_version` and `resolution_used` in ui/modern/windows-winui3/ (Session/ResultItems.cs and the results page), read them from the settings object, ignore unknown members
- [ ] T057 [P] [US4] Add the two UI texts to the user-facing documentation or tips if the page has them (search `Tips.cs` and `ComputePage.xaml` help text), keeping one fact in one place
- [ ] T058 [P] [US4] Write the measurement record template in D:validation/results/009-gpu-path-computation/README.md (columns of quickstart.md section 9), no numbers until the owner orders the run
- [ ] T059 [US4] After the owner orders the runs: write the measurement record and the comparison report of the reference project in D:validation/results/009-gpu-path-computation/ (CPU time, GPU time, adapter, canvas, nails, lines, final errors), no screenshot

**Checkpoint**: all four stories work. The owner reads the first comparison report and decides on a tolerance.

---

## Phase 7: Polish and closure (iteration 6)

- [ ] T060 [P] Check that every other target still configures and compiles with the engine off: the MinGW Windows 2000 build, the Linux builds in WSL under `~/loomora-build/<target>`, the Android and WebAssembly builds, and report which were built (no test run)
- [ ] T061 [P] Update the "Not verified" items: Windows ARM64 built and never run (FR-013: available on x64, compiled on ARM64), other GPUs, other UIs. Record them in the final report and in D:validation/results/009-gpu-path-computation/README.md
- [ ] T062 [P] Update core/README or the module header comments so each of `core/src/path/gpu/` states its role, what it offers and what it hides (general guidelines section 7), and document every public function of core/include/loomora_path.h that this feature added
- [ ] T063 Run formatting on the new and changed C++ files with the project's formatter (`format-files` check of tools/verify.py, run only when the owner orders `python tools/verify.py --changed`)
- [ ] T064 Final report: tasks done, tests written and not run, tests modified (T016, with the reason), deviations from the guidelines, issues found outside the scope, the list of unverified points
- [ ] T065 After the owner has validated the implementation and before the merge, archive the spec as the project rule requires: a commit on the docs branch `feat/gpu-compute` that adds the whole `specs/009-gpu-path-computation/` folder as D:specs/009-gpu-path-computation/, then a commit in the main repository that removes `specs/009-gpu-path-computation/` and fixes every reference to it (tools, README, comments), the same as for specs 001 and 002
- [ ] T066 Wait for the owner's explicit approval, then merge `feat/gpu-compute` into master with `git merge --no-ff`, move the docs submodule pointer, and remove the worktree following the project rule (submodules deinitialised first, no `--force`)

---

## Dependencies and execution order

```mermaid
flowchart LR
    P1[Phase 1 Setup] --> P2[Phase 2 Spike and Foundation]
    P2 --> US1[US1 Compute on the GPU]
    US1 --> US2[US2 Fallbacks and page]
    US1 --> US3[US3 Stop and progress]
    US2 --> US4[US4 Engine shown and report]
    US3 --> US4
    US4 --> P7[Phase 7 Closure]
```

- T008 (spike result, including the "worth using" threshold) comes before T012, T013 and T025 onward. T009, T010, T011, T014, T015, T016 and T017 do not depend on it and may start with the spike.
- T010 and T011 (refactoring commits) come before every task that uses `LineSearch` or `greedy_internal.hpp`: T026, T034, T035.
- T013 before T035 and T040. T015 before T019, T021, T034. T019 (`D3D12Device`) before T021 and T034. T017 before T028, T035. T030 before T034.
- T031, T032, T033 before T034. T034 before T035, T036.
- UI tasks T041 to T044 need T036. T048, T055, T056 need T036 and T054.
- US2 and US3 are independent of each other once US1 is done and can run in parallel.

### Parallel opportunities

- Phase 1: T003, T004, T005, T006 together after T002.
- Phase 2: T009, T012, T014, T016, T020, T023 are test files in different files and run together. The implementation tasks follow their test.
- US1: T025, T026, T027, T028, T029 together. T031, T032, T033 touch different shader files and run together.
- US2: T038 and T039 together, T041 and T042 together.
- The UI tasks (T041-T044, T048, T052, T055-T057) can run in a separate worktree in parallel with the core tasks of the same iteration.

## Implementation strategy

- **MVP**: Phases 1 and 2 plus User Story 1 (T001-T037). A GPU run through the C API on WARP, comparison and hardware tests written, ready for the owner's order. It is not yet visible in the UI, but T041-T044 (US2) put the engine choice on the page and are the shortest path to use it by hand.
- **Increment 2**: US2, so that "Auto" and a forced "GPU" are safe on every machine.
- **Increment 3**: US3 and US4, measurement and records.
- **Gate**: if S-G1 shows less than 5 times, apply research D17 before US1.
- Each story is merged only after the owner's explicit validation.

## Notes

- Test files and the tests they hold are written before the code, in their own commits. None is run until the owner asks.
- The only existing test modified is "path request: engine gpu is refused" (T016), because the behavior it checked is the one this feature changes.
- Format check: every task has a checkbox, an ID, `[P]` where independent, a `[US]` label inside the story phases, and a file path.
