# Quickstart: GPU Path Computation (spec 009)

Validation guide. Tests are written first and are run only when the owner asks (project TDD rule). Commands below are what the owner runs, then. Paths are relative to the worktree `../loomora-gpu-compute`.

## Prerequisites

- Worktree with the docs submodule: `git -c protocol.file.allow=always submodule update --init docs/implementation`.
- Windows 11 x64 with Visual Studio 2026 and the Windows SDK (the `host-msvc` preset).
- A hardware GPU with a Direct3D 12 driver for the hardware checks (the Direct3D 11 checks use the same GPU). The WARP checks need nothing.
- A build directory per worktree (the default of `tools/verify.py`).

## 1. Build

```text
cmake --preset host-msvc
cmake --build --preset host-msvc
```

Expected: no warning. The option `LOOMORA_GPU_ENGINE` is ON in this preset. The same sources must still build with it OFF (any other preset, for example the Linux host build in WSL under `~/loomora-build/<target>`).

## 2. Arithmetic, geometry and gains on WARP (any machine)

```text
python tools/verify.py --changed
```

Expected: the `core/tests/path/gpu/` tests pass:
- the 64-bit helpers and the coverage test match their references bit for bit,
- the GPU gain of a candidate equals the CPU `gain_of` for the same points,
- the GPU leave and arrive points and step lengths are within 1 micrometre of the CPU ones (the count of exact matches is printed).

## 3. Full runs on WARP (any machine)

Tags `[gpu-valid]`, `[gpu-stop]`, `[gpu-batch]`, `[gpu-determinism]`, each run once with Direct3D 12 and once with Direct3D 11 (`gpu_api` forced):
- every step of every GPU run is admissible, the string stays within the budget, the residual error decreases with each line,
- each stop condition ends the run with its reason,
- `run(n)` then `run(m)` equals `run(m)`, and batch size 1 equals batch size 256,
- two runs give the same sequence,
- the Direct3D 12 and Direct3D 11 runs of the same project give the same sequence (`[gpu-api-equal]`), a difference is reported.

## 4. Comparison report (any machine)

Tag `[gpu-compare]` runs every vector of `core/tests/vectors-006.json` and the random small instances on both engines and prints the report of User Story 4:

```text
project  nails  canvas  cpu: lines length error ms  gpu: lines length error ms  result
v-012    12     64x64   cpu: 41 ...                gpu: 41 ...                identical
v-031    24     96x96   cpu: 87 ...                gpu: 87 ...                differs at step 53 (cpu 7 cw, gpu 7 ccw), error +0.12
```

Expected: the report is complete. A difference is not a failure. The owner reads it and decides on a tolerance.

## 5. Hardware: speed and CPU waits (needs a GPU)

Tag `[gpu-hardware]` runs the reference project (circular frame, 250 nails, standard resolution, up to 3,000 lines) on the CPU and on the hardware adapter, once per Direct3D API.

Expected: both stop for the same reason, the GPU is at least 5 times faster on each API (SC-001, first target), and the exchange counter `batches` is at most one tenth of the lines (SC-007). The run prints one line per engine: time, lines, final error. With no hardware adapter the tag reports "not run: no hardware adapter", never a pass (FR-015).

## 6. Fallbacks

Tag `[gpu-fallback]` uses a fake loader and a fake clock. Expected rows:

| Fake loader | Auto | Forced GPU |
|---|---|---|
| No `d3d12.dll` | GPU on Direct3D 11 | GPU on Direct3D 11 |
| No `d3d12.dll` and no `d3d11.dll` | CPU, reason "No graphics driver found." | refused, same reason |
| Direct3D 12 device creation fails at feature level 11_0 | GPU on Direct3D 11 | GPU on Direct3D 11 |
| Device at feature level 10 | CPU | refused |
| Shader compile error | CPU | refused |
| Budget below the estimate | CPU | refused (`LOOMORA_ERR_NO_MEMORY`) |
| Canvas above 33.5 million pixels, or more than 16,000 nails | CPU | refused |

Also: a build without `LOOMORA_HAS_GPU_ENGINE` reports `usable: false`, "This build has no GPU engine.".

## 7. Stop and release

Tag `[gpu-release]`:
- Stop after about 500 lines ends within one second, and the saved result holds the lines shown.
- After each test, no GPU object is alive (a counter in the test device wrapper is zero), including after a job freed while running.

## 8. Windows Modern UI, by hand

1. Open the reference project, go to Compute path.
2. With a GPU: `GPU` is enabled. Select it, press Start. The page shows lines, length and error, updated in steps. After the end it says `Engine: GPU (<adapter>), <time>.`
3. Save the computation, open the workshop: the steps are in the computed order.
4. Without a GPU (or with the test build that reports none): `GPU` is disabled with the reason, `Auto` computes on the CPU and says so.

## 9. Records

One measurement record for the speed-up and the comparison report of the reference project (CPU time, GPU time, adapter, canvas, nails, lines, final errors) goes to `docs/implementation/validation/results/009-gpu-path-computation/` on a docs branch. No screenshot unless the owner approves (constitution V). `fallbacks.json` gets the `gpu-engine` entry.

## Not verified by this guide

Windows ARM64 runs (the platform is built, never run), other UIs, and any GPU other than the one on the dev machine. The report names them.
