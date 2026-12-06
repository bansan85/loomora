# Implementation Plan: GPU Path Computation

**Branch**: `feat/gpu-compute` (worktree `../loomora-gpu-compute`) | **Date**: 2026-12-06 | **Spec**: [spec.md](spec.md)

**Input**: Feature specification from `specs/009-gpu-path-computation/spec.md`

## Summary

The "GPU" choice of the Compute path page works end to end. A second engine, `GpuSearch`, implements the same resumable search interface as the CPU `GreedySearch` of spec 006. It runs on Direct3D 11 compute shaders loaded at run time, with the integer rules of the CPU code, so that a GPU run gives the same sequence of steps as a CPU run. The CPU geometry (tangent points, string budget) stays on the CPU and feeds the GPU, and the GPU evaluates every candidate of the current state in parallel, picks the best, updates the residual and the error sum. The CPU engine is untouched and remains the fallback. "Auto" takes the GPU when the capability report says it is usable and the canvas fits.

Delivery is in three milestones, each testable and mergeable alone: M1 search, residual update and error on the GPU (the cost center), M2 target preparation on the GPU, M3 preview and thumbnail from the GPU layers. Research D2 records three deviations from the spec text (the admissibility table, the image adjustments and the preview bytes), which need the owner's answer before tasks are written.

## Technical Context

**Language/Version**: C++11 for the backend (`CXX_STANDARD 11` as a target property). Compute kernels in HLSL shader model 5.0, embedded as text and compiled at run time. The Compute path page is XAML and C# in the WinUI 3 UI.

**Primary Dependencies**: no third-party library added. System DLLs loaded at run time: `d3d11.dll`, `dxgi.dll`, `d3dcompiler_47.dll` (Windows 10 and 11, x64 and ARM64). Windows SDK headers at build time (`d3d11.h`, `dxgi1_6.h`, `d3dcompiler.h`).

**Storage**: the `.loomora` project is unchanged. Two new free-form members in the `settings.json` of a result (data-model.md).

**Testing**: Catch2 in `core/tests/path/gpu/`, tagged `[path]` and `[gpu-*]`. Oracle: the CPU engine and `core/tests/vectors-006.json`. The WARP software device runs the tests on any host. Hardware tests need a GPU and report "not run" without one. UI cases through `tools/gen_ui_scenarios.py` and `tools/check_ui_logic.py`. Tests are written first and run only when the owner asks.

**Target Platform**: Windows Modern UI (WinUI 3) on x64 and ARM64, through `loomora.dll` built by MSVC (`host-msvc`, `host-msvc-arm64`). Every other target builds without the engine.

**Project Type**: library (core) with one new module, plus one page of one UI.

**Performance Goals**: SC-001, 5 times faster than the CPU on the reference computation (first target, confirmed by spike S-G1 and by the final measurement).

**Constraints**: same sequence as the CPU (FR-005), so integer arithmetic only in decisions (research D3). No `double` in shaders. Dispatches bounded (research D7). One GPU buffer at most 128 MB (research D10). Backend stays strict C++11 on every target.

**Scale/Scope**: nails from 2 to 100,000 as in spec 006. Canvas up to 33.5 million pixels on the GPU, above that the CPU engine.

## Constitution Check

*GATE: passed before Phase 0, re-checked after Phase 1 design.*

| Principle | Check | Result |
|---|---|---|
| I. Single backend in C++11 | The engine is C++11 code. The kernels are HLSL, a shader language mandated by requirements 2.4 ("compute shaders"), not a second backend implementation: the CPU code stays the reference and the oracle of the tests. | Pass, noted in Complexity Tracking. |
| II. One boundary: the C API | Additive functions only, no C++ type or exception in the header, `LOOMORA_ABI_VERSION` unchanged. The UI only asks the backend and shows its answer (contracts/). | Pass. |
| III. Fallbacks per case | Run-time check for one binary on all Windows 10 and 11 systems. Compile switch `LOOMORA_HAS_GPU_ENGINE` for the targets that cannot have it. Declared in `fallbacks.json` (research D13). The CPU engine is used only where the GPU is unusable. | Pass. |
| IV. Tests first | Every milestone starts with its tests (research D12). They are not run until the owner orders it. | Pass. |
| V. Sober evidence | One measurement record. Equivalence runs are not stored again. No screenshot. | Pass. |
| VI. Git flow | Dedicated worktree and branch. No merge and no docs pointer move without the owner. | Pass. |
| VII. Commits | English, Conventional Commits, title of at most 50 characters. | Pass. |
| VIII. Implementation documentation | The decision to use Direct3D 11 needs an ADR (0041) in the docs submodule, on a docs branch, with the fallback entry and the measurement record. | Pending, tasks T-doc. |
| IX. Builds | Windows Modern is built with Visual Studio, which is where the engine builds. The cross builds are checked with the engine off. | Pass. |
| X. Host tools | No new host tool. Python 3.8+ stays the only one. | Pass. |

Post-design re-check: no new violation. The three spec deviations (research D2) are a spec question, not a constitution one.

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
│       ├── greedy.hpp / greedy.cpp       # GreedySearch implements LineSearch, nothing else changes
│       ├── request.hpp / request.cpp     # engine gpu, gpu_adapter
│       ├── job.cpp                       # engine resolution, factory, M2 branch
│       └── gpu/
│           ├── gpu_runtime.hpp / .cpp    # DLL loading, adapter, device, capability report, loader seam
│           ├── gpu_search.hpp / .cpp     # GpuSearch: buffers, per-line submission, readback
│           ├── gpu_prepare.hpp / .cpp    # M2 target preparation and mask raster
│           ├── gpu_preview.hpp / .cpp    # M3 preview from the GPU layers
│           └── shaders/
│               ├── int64.hlsli           # u64 and i64 on uint2, 128-bit product
│               ├── fixed_math.hlsli      # mul_q32, ln_q32, exp_neg_q32 ported
│               ├── covers.hlsli          # the coverage test
│               ├── gains.hlsl  argmax.hlsl  apply.hlsl  build_table.hlsl  init_error.hlsl
│               ├── prepare_target.hlsl  raster_mask.hlsl  preview.hlsl      # M2, M3
│               └── selftest.hlsl         # tests only
└── tests/path/gpu/
    ├── test_gpu_arithmetic.cpp           # 64-bit helpers, fixed math, covers, band superset
    ├── test_gpu_equivalence.cpp          # vectors and random instances, both engines on WARP
    ├── test_gpu_stops.cpp                # stop reasons, user stop, resume, release
    ├── test_gpu_fallback.cpp             # fake loader cases
    ├── test_gpu_c_api.cpp                # gpu_info, engine, settings
    └── test_gpu_hardware.cpp             # hardware adapter, reports "not run" without one

cmake/                                     # shader embedding (text to a generated .cpp in the build tree)
ui/modern/windows-winui3/Prototype/Pages/ComputePage.xaml(.cs)   # engine control, texts
tools/gen_ui_scenarios.py                  # four engine cases
```

**Structure Decision**: the engine lives in a `gpu/` subfolder of `core/src/path/`, next to the code it twins. The existing globs of `core/CMakeLists.txt` pick up `src/path/` at any depth, and the engine files compile to nothing without `LOOMORA_HAS_GPU_ENGINE`. The test list of `core/tests/CMakeLists.txt` is explicit (one line per Catch2 file), so each new test file is added there. Shaders are `.hlsl` files in the tree and are embedded at build time by a CMake script into a generated source in the build directory (nothing generated is committed).

## Order of work

Each step starts with its tests. Steps 1 to 3 are spikes and gates, then the milestones.

1. **Spec question** (owner): amend FR-002 and the Scope table for the three deviations of research D2, or request another approach. Tasks are not written before the answer.
2. **S-G1 spike**: a minimal D3D11 harness on the dev GPU. Measures: round trip of one line (submit, read back 32 bytes), `gains` time for 500 candidates on a 5,000 by 5,000 canvas, and an Auto threshold question (research D8). Result added to research.md. Gate: if the projected speed-up is under 5 times, apply the mitigations of research D16 before M1.
3. **S-G2 spike**: CPU time of the preparation (adjust, luma, resample, mask) at 1, 5 and 25 megapixels. Decides whether M2 is worth its cost, which is the owner's call (the spec says all heavy stages move).
4. **M1**: ADR 0041 and `fallbacks.json` entry on a docs branch. `LineSearch` interface. GPU runtime and capability report. 64-bit and fixed-math HLSL with their tests. Kernels `build_table`, `init_error`, `gains`, `argmax`, `apply`. `GpuSearch`. Request, job factory, C API, settings. UI engine control. Equivalence, stop, fallback tests.
5. **M2**: `prepare_target` and `raster_mask`, `Job::create` branch that skips the host canvas for the GPU engine. Tests against `layers_of_target` and `region_mask` outputs on the same inputs, bit for bit.
6. **M3**: `preview` kernel, preview and thumbnail from the GPU. Test: the preview shows the same layers (per-pixel layer counts equal to the CPU canvas after the same steps), bytes may differ from `make_preview`.
7. **Closure**: the cross builds with the engine off (MinGW, Linux, Android, WebAssembly), `verify.py --changed`, the final measurement record, report. Merge only after the owner validates.

## Complexity Tracking

| Item | Why needed | Simpler alternative rejected because |
|---|---|---|
| HLSL kernels next to the C++11 backend (principle I) | Requirements 2.4 demands GPU compute shaders. | A CPU-only speed-up (threads, SIMD) does not use the GPU, which the owner asked for. |
| `LineSearch` interface with two implementations | Two engines behind one interface (requirements 2.4) and one `Job`. | A flag inside `GreedySearch` mixes two algorithms in one class and breaks the CPU code that spec 006 froze. |
| 64-bit emulation in HLSL | Shader model 5.0 has no 64-bit integers, and the gain sums exceed 32 bits. | Shader model 6 int64 is optional hardware and needs another compiler (research D5). |
| CPU keeps geometry and budget | `double` trigonometry cannot be made bit-identical on the GPU. | Re-deriving the geometry in integers changes the CPU result too (spec 006 D3 froze it). |
