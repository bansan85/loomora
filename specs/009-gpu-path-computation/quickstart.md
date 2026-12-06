# Quickstart: GPU Path Computation (spec 009)

Validation guide. Tests are written first and are run only when the owner asks (project TDD rule). Commands below are what the owner runs, then. Paths are relative to the worktree `../loomora-gpu-compute`.

## Prerequisites

- Worktree with the docs submodule: `git -c protocol.file.allow=always submodule update --init docs/implementation`.
- Windows 11 x64 with Visual Studio 2026 and the Windows SDK (the `host-msvc` preset).
- A hardware GPU with a Direct3D 11 driver for the hardware checks. The WARP checks need nothing.
- A build directory per worktree (the default of `tools/verify.py`).

## 1. Build

```text
cmake --preset host-msvc
cmake --build --preset host-msvc
```

Expected: no warning. The option `LOOMORA_GPU_ENGINE` is ON in this preset. The same sources must still build with it OFF (any other preset, for example the Linux host build in WSL under `~/loomora-build/<target>`).

## 2. Arithmetic and kernels on WARP (any machine)

```text
python tools/verify.py --changed
```

Expected: the `core/tests/path/gpu/` tests pass: 64-bit helpers, `covers`, fixed-point functions and the band superset match the CPU bit for bit.

## 3. Equivalence on WARP (any machine)

The Catch2 tag `[gpu-equivalence]` runs every vector of `core/tests/vectors-006.json` and the random small instances on both engines.

Expected: every case prints `identical`. A difference prints the first differing step (nail and rotation of both engines) and fails.

## 4. Equivalence and speed on hardware (needs a GPU)

The Catch2 tag `[gpu-hardware]` runs the reference project (circular frame, 250 nails, standard resolution, up to 3,000 lines) on the CPU and on the hardware adapter.

Expected: identical sequences, the same stop reason (1,435 lines), and a time ratio of at least 5 (SC-001, first target). The run prints one line per engine: time, lines, engine. When no hardware adapter exists the tag reports "not run: no hardware adapter", never a pass (FR-015).

## 5. Fallbacks

The tag `[gpu-fallback]` uses a fake loader. Expected rows:

| Fake loader | Auto | Forced GPU |
|---|---|---|
| No `d3d11.dll` | CPU, reason "No graphics driver found." | refused, same reason |
| Device at feature level 10 | CPU | refused |
| Shader compile error | CPU | refused |
| Budget below the estimate | CPU | refused (`LOOMORA_ERR_NO_MEMORY`) |
| Canvas above 33.5 million pixels | CPU | refused |

Also: a build without `LOOMORA_HAS_GPU_ENGINE` reports `usable: false`, "This build has no GPU engine.".

## 6. Stop, resume, release

Tags `[gpu-stop]` and `[gpu-resume]`:
- Stop after about 500 lines ends within one second, and the saved result holds the lines shown.
- `advance(1)` repeated N times equals `advance(N)`.
- After each test, no GPU object is alive (a counter in the test device wrapper is zero), including after a job freed while running.

## 7. Windows Modern UI, by hand

1. Open the reference project, go to Compute path.
2. With a GPU: `GPU` is enabled. Select it, press Start. The page shows lines, length and error as on the CPU. After the end it says `Engine: GPU (<adapter>), <time>.`
3. Save the computation, open the workshop: the steps are in the computed order.
4. Without a GPU (or with the test build that reports none): `GPU` is disabled with the reason, `Auto` computes on the CPU and says so.

## 8. Records

One measurement record for the speed-up (CPU time, GPU time, adapter, canvas, nails, lines) goes to `docs/implementation/validation/results/009-gpu-path-computation/` on a docs branch. No screenshot unless the owner approves (constitution V). `fallbacks.json` gets the `gpu-engine` entry.

## Not verified by this guide

Windows ARM64 runs (the platform is built, never run), other UIs, and any GPU other than the one on the dev machine. The report names them.
