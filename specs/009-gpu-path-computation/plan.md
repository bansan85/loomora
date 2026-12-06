# Implementation Plan: GPU Path Computation

**Branch**: `feat/gpu-compute` (worktree `../loomora-gpu-compute`) | **Date**: 2026-12-06 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/009-gpu-path-computation/spec.md`

## Summary

The "GPU" choice of the Compute path page works end to end. A second engine, `GpuSearch`, implements the same resumable search interface as the CPU `GreedySearch` of spec 006. The whole iterative loop runs on the graphics processor through Direct3D 12 and Direct3D 11 compute shaders, both loaded at run time (Direct3D 12 first, Direct3D 11 when it is not available): the candidate geometry, the string budget, the gain of every candidate, the selection, the residual update, the error and the stop conditions. The CPU prepares everything before the first line (admissibility, target, mask, tables), uploads it once, and then only submits batches of lines and reads the progress once per batch, so there is no GPU round trip per line. Results may differ from the CPU engine (owner decision). A comparison battery measures the differences for the owner to review. The CPU engine is untouched and remains the fallback. "Auto" takes the GPU when the capability report says it is usable and the job fits.

## Technical Context

**Language/Version**: C++11 for the backend (`CXX_STANDARD 11` as a target property). Compute kernels in HLSL shader model 5.0, embedded as text and compiled at run time. The Compute path page is XAML and C# in the WinUI 3 UI.

**Primary Dependencies**: no third-party library added. System DLLs loaded at run time: `d3d12.dll`, `d3d11.dll`, `dxgi.dll`, `d3dcompiler_47.dll` (Windows 10 and 11, x64 and ARM64). Windows SDK headers at build time (`d3d12.h`, `d3d11.h`, `dxgi1_6.h`, `d3dcompiler.h`).

**Storage**: the `.loomora` project is unchanged. Two new free-form members in the `settings.json` of a result (data-model.md).

**Testing**: Catch2 in `core/tests/path/gpu/`, tagged `[path]` and `[gpu-*]`. References: the CPU engine internals and `core/tests/vectors-006.json`. The WARP software device runs the tests on any host. Hardware tests need a GPU and report "not run" without one. UI cases through `tools/gen_ui_scenarios.py` and `tools/check_ui_logic.py`. Tests are written first and run only when the owner asks.

**Target Platform**: Windows Modern UI (WinUI 3) on x64 and ARM64, through `loomora.dll` built by MSVC (`host-msvc`, `host-msvc-arm64`). Every other target builds without the engine.

**Project Type**: library (core) with one new module, plus one page of one UI.

**Performance Goals**: SC-001, 5 times faster than the CPU on the reference computation (first target, confirmed by spike S-G1 and by the final measurement). SC-007, at most one CPU wait per 10 lines.

**Constraints**: picture arithmetic in exact integers, tangent geometry in float, no `double` in shaders (research D3). No CPU wait inside the line loop (research D6). Dispatches bounded (research D7). One GPU buffer at most 128 MB (research D10). Backend stays strict C++11 on every target.

**Scale/Scope**: nails from 2 to about 16,000 and canvas up to 33.5 million pixels on the GPU. Above that, or when the CPU is faster, the CPU engine (spec 006 allows up to 100,000 nails).

## Constitution Check

*GATE: passed before Phase 0, re-checked after Phase 1 design.*

| Principle | Check | Result |
|---|---|---|
| I. Single backend in C++11 | The engine is C++11 code. The kernels are HLSL, a shader language mandated by requirements 2.4 ("compute shaders"), not a second backend implementation: the CPU code stays the reference and the oracle of the tests. | Pass, noted in Complexity Tracking. |
| II. One boundary: the C API | Additive functions only, no C++ type or exception in the header, `LOOMORA_ABI_VERSION` unchanged. The UI only asks the backend and shows its answer (contracts/). The batch size is chosen by the backend. | Pass. |
| III. Fallbacks per case | Run-time check for one binary on all Windows 10 and 11 systems. Compile switch `LOOMORA_HAS_GPU_ENGINE` for the targets that cannot have it. Declared in `fallbacks.json` (research D13). The CPU engine is used only where the GPU is unusable. | Pass. |
| IV. Tests first | Every milestone starts with its tests (research D12). They are not run until the owner orders it. | Pass. |
| V. Sober evidence | One measurement record. Equivalence runs are not stored again. No screenshot. | Pass. |
| VI. Git flow | Dedicated worktree and branch. No merge and no docs pointer move without the owner. | Pass. |
| VII. Commits | English, Conventional Commits, title of at most 50 characters. | Pass. |
| VIII. Implementation documentation | The decision to use Direct3D 12 and 11 needs an ADR (0041) in the docs submodule, on a docs branch, with the fallback entry and the measurement record. | Pending, tasks T-doc. |
| IX. Builds | Windows Modern is built with Visual Studio, which is where the engine builds. The cross builds are checked with the engine off. | Pass. |
| X. Host tools | No new host tool. Python 3.8+ stays the only one. | Pass. |

Post-design re-check: no new violation.

## Project Structure

### Documentation (this feature)

```text
specs/009-gpu-path-computation/
├── plan.md
├── research.md
├── data-model.md
├── quickstart.md
├── contracts/
│   ├── c-api-path-gpu.md
│   └── ui-compute-path-engine.md
├── checklists/requirements.md
└── tasks.md              # /speckit-tasks, not created here
```

### Source code

```text
core/
├── include/loomora_path.h                 # gpu_info, job_engine, api version 2
├── src/
│   ├── internal/config.hpp                # LOOMORA_HAS_GPU_ENGINE
│   ├── c_api_path.cpp                     # new entry points, settings members
│   └── path/
│       ├── line_search.hpp               # abstract LineSearch (research D4)
│       ├── greedy.hpp / greedy.cpp       # GreedySearch implements LineSearch, algorithm unchanged
│       ├── admissibility.hpp / .cpp      # read-only export of the bits (research D15)
│       ├── request.hpp / request.cpp     # engine gpu, gpu_adapter, gpu_api
│       ├── job.cpp                       # engine resolution, factory
│       └── gpu/
│           ├── gpu_runtime.hpp / .cpp    # DLL loading, adapter, API choice, capability report, loader and clock seams
│           ├── gpu_device.hpp            # abstract GpuDevice: buffers, upload, batch of dispatches, readback, release
│           ├── gpu_device_d3d11.cpp      # GpuDevice on Direct3D 11
│           ├── gpu_device_d3d12.cpp      # GpuDevice on Direct3D 12
│           ├── gpu_search.hpp / .cpp     # GpuSearch on GpuDevice: upload, batches, readback, release
│           └── shaders/
│               ├── int64.hlsli           # u64 and i64 on uint2, 128-bit product, 64 by 32 division
│               ├── covers.hlsli          # the coverage test and the band
│               ├── begin.hlsl  geometry.hlsl  gains.hlsl  select.hlsl  apply.hlsl
│               └── selftest.hlsl         # tests only
└── tests/path/gpu/
    ├── test_gpu_device.cpp               # GpuDevice contract on both APIs
    ├── test_gpu_arithmetic.cpp           # 64-bit helpers, coverage test, gains, geometry
    ├── test_gpu_runs.cpp                 # validity, stops, batch invariance, determinism, release
    ├── test_gpu_compare.cpp              # comparison report on both engines
    ├── test_gpu_fallback.cpp             # fake loader and clock cases
    ├── test_gpu_c_api.cpp                # gpu_info, engine, settings
    └── test_gpu_hardware.cpp             # hardware adapter, speed, CPU waits, "not run" without one

cmake/                                     # shader embedding (text to a generated .cpp in the build tree)
ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml(.cs)   # engine control, texts
tools/gen_ui_scenarios.py                  # four engine cases
```

**Structure Decision**: the engine lives in a `gpu/` subfolder of `core/src/path/`, next to the code it twins. The existing globs of `core/CMakeLists.txt` pick up `src/path/` at any depth, and the engine files compile to nothing without `LOOMORA_HAS_GPU_ENGINE`. The test list of `core/tests/CMakeLists.txt` is explicit (one line per Catch2 file), so each new test file is added there. Shaders are `.hlsl` files in the tree and are embedded at build time by a CMake script into a generated source in the build directory (nothing generated is committed).

## Order of work

Each step starts with its tests.

1. **S-G1 spike** (gate): a minimal harness on the dev GPU, once with Direct3D 12 and once with Direct3D 11, with the batch scheme of research D6 on synthetic data. Measures: time per line (five dispatches) at 50, 250, 1,000 and 4,000 nails on a 5,000 by 5,000 canvas, with and without the float pre-filter, and the overhead of a batch submission and readback, for each API. Gives the first estimate of SC-001 and SC-007, the order of preference of the two APIs (research D1) and the Auto threshold question (research D8). The result is added to research.md. If the projected speed-up is under 5 times, the remedies of research D17 come before M1.
2. **M1, the engine behind the C API** (testable without the UI):
   1. ADR 0041 and the `fallbacks.json` entry, on a docs branch.
   2. `LineSearch` interface, `GreedySearch` implements it. The existing path tests must still pass unchanged.
   3. `gpu_runtime`: DLL loading, adapter, API choice, capability report, fake loader and clock. Fallback tests first. Then `GpuDevice` with its Direct3D 11 and Direct3D 12 implementations, tested on both.
   4. `int64.hlsli`, `covers.hlsli`, selftest kernel, arithmetic tests.
   5. `gains` kernel against the CPU `gain_of`. `geometry` kernel against `make_candidate` and `step_length`.
   6. `begin`, `select`, `apply` kernels, `GpuSearch` with batches on `GpuDevice`. Validity, stop, batch invariance, determinism and release tests, once per API, and the cross-API sequence test.
   7. Admissibility bit export. Request, job factory, C API additions, settings members. C API tests.
   8. Comparison battery on the vectors and random instances. First report to the owner.
3. **M2, UI and records**: engine control and texts on the Compute path page, UI scenarios, hardware tests, the measurement record for SC-001 and SC-007.
4. **Closure**: the cross builds with the engine off (MinGW, Linux, Android, WebAssembly), `verify.py --changed`, report. Merge only after the owner validates.

## Complexity Tracking

| Item | Why needed | Simpler alternative rejected because |
|---|---|---|
| HLSL kernels next to the C++11 backend (principle I) | Requirements 2.4 demands GPU compute shaders. | A CPU-only speed-up (threads, SIMD) does not use the GPU, which the owner asked for. |
| `GpuDevice` interface with a Direct3D 11 and a Direct3D 12 implementation | Owner decision: both APIs, chosen at run time. `GpuSearch` and the shaders are then written once. | Two copies of `GpuSearch` would duplicate the batch, state and stop logic. |
| `LineSearch` interface with two implementations | Two engines behind one interface (requirements 2.4) and one `Job`. | A flag inside `GreedySearch` mixes two algorithms in one class and breaks the CPU code that spec 006 froze. |
| 64-bit emulation in HLSL | Shader model 5.0 has no 64-bit integers, and the gain sums exceed 32 bits. | Shader model 6 int64 is optional hardware and needs another compiler (research D5). |
| Float geometry on the GPU, results may differ from the CPU | Owner decision: full GPU loop, differences reviewed afterwards. | Sending the geometry from the CPU each line is the round trip the owner refused. |
| Full scan per line on the GPU, no lazy bounds | Simpler, and parallel work hides the cost at the nail counts of the reference project. | A bound cache costs `N^2` memory and is only needed if S-G1 shows large nail counts matter. |
