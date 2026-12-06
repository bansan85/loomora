# Data Model: GPU Path Computation (spec 009)

Entities of the spec, with the fields, the rules and the states. Nothing here changes the `.loomora` format (FR-012): the project gets extra members in the free-form `settings.json` of a result.

## Engine

| Value | Number in the C API | Meaning |
|---|---|---|
| `cpu` | 0 | The CPU engine of spec 006. |
| `gpu` | 1 | The GPU engine. |

A request holds an **engine requested**: `auto`, `cpu` or `gpu`. A job holds an **engine used**: `cpu` or `gpu`. `auto` is never an engine used.

### Resolution of the engine used

```mermaid
flowchart TD
    R[engine requested] -->|cpu| C[CPU]
    R -->|gpu| G1{GPU usable and fits?}
    R -->|auto| G2{GPU usable and fits?}
    G1 -->|yes| G[GPU]
    G1 -->|no| X[request refused with the reason]
    G2 -->|yes| G
    G2 -->|no| C
```

- "Usable": the capability report says so (below).
- "Fits": the GPU memory estimate is within the budget and no buffer is above the single-resource limit (research D10).
- A refused request returns `LOOMORA_ERR_INVALID_ITEM` (field `engine`, reason of research D8) or `LOOMORA_ERR_NO_MEMORY` (memory).

## GPU capability report

Computed once per process, cached, refreshable. Read by the UI through `loomora_path_gpu_info`.

| Field | Type | Rule |
|---|---|---|
| `usable` | bool | True only when every step below succeeded on a hardware adapter. |
| `adapter` | text | Adapter name (UTF-8). Empty when no adapter. |
| `software` | bool | True when the adapter is WARP. Only with `gpu_adapter: "software"`. |
| `api` | text | `"d3d12"`, `"d3d11"` or empty. The Direct3D API the engine will use (research D1). |
| `feature_level` | text | `"11_0"`, `"11_1"`, ... or empty. |
| `dedicated_mb` | integer | Dedicated video memory of the adapter. |
| `budget_mb` | integer | Memory the engine may use now (research D10). |
| `max_buffer_mb` | integer | Largest single buffer, 128 at the lowest guaranteed limit. |
| `reason` | text | Empty when usable, else one line of research D8. |

Steps, in order, each with its own reason on failure: build has the engine, `dxgi.dll` loads and a hardware adapter exists, a Direct3D 12 device at feature level 11_0 or above is created (else a Direct3D 11 device, else the report is unusable), `d3dcompiler_47.dll` loads, every kernel compiles for that API, the memory budget is read.

## GPU job state

State machine of one GPU computation, seen from the CPU. The names match the job phases of spec 006.

```mermaid
stateDiagram-v2
    [*] --> prepare: job created, canvas and tables built on the CPU
    prepare --> run: buffers uploaded
    run --> run: one batch of lines
    run --> finished: line limit, length limit, error threshold, no improvement
    run --> stopped: Stop
    finished --> [*]: resources released
    stopped --> [*]: resources released
```

Every exit, including a job freed while running and a creation that throws, releases the GPU resources (FR-017). One object (`GpuSearch`) owns them, so the release is its destructor.

## Iteration phase (on the GPU)

Kept in the state buffer, read and written only by the kernels. The CPU reads a copy after each batch.

```mermaid
stateDiagram-v2
    [*] --> Run
    Run --> Run: iteration draws a line
    Run --> Paused: batch limit reached
    Paused --> Run: CPU raises the batch limit
    Run --> Done: error threshold, length limit, no candidate fits, no candidate improves
```

`Done` is final and carries the stop reason (numbers of `loomora_path.h`). `Paused` means the line limit of this `run` call was reached and the search can continue (spec 006 `kStopLineLimit`).

## GPU buffers (one computation)

`N` = nails, `W x H` = canvas pixels, `K = max_layers_q8(transparency) + 1` (at most 1,418,001), `L` = line limit (at most 100,000).

| Buffer | Element | Count | Written by | Read by | Notes |
|---|---|---|---|---|---|
| `residual` | int32 | W x H | CPU upload, `apply` | `gains`, `apply` | Range [-25,600,000, 1,418,000]. Exact in int32. |
| `target_mask` | uint32 | W x H | CPU upload | `apply` | Bit 31 is the mask, bits 0 to 23 the target layers. The mask is also read by `gains`. |
| `transmit` | uint2 (u64) | K | CPU upload | `apply` | `T[k] = exp_neg_q32((c k + 128) / 256)`, built by the CPU function `transmittance`. |
| `nails` | int4 | N | CPU upload | `geometry` | centre x, centre y, radius, padding (micrometres). |
| `admissible` | uint32 | 4 N^2 / 32 | CPU upload | `geometry` | Bit `((i * 2 + ri) * N + j) * 2 + rj`. |
| `cand_geo` | int4 | 2 N | `geometry` | `gains`, `select`, `apply` | leave x, leave y, arrive x, arrive y (micrometres). Candidate `k` is nail `k / 2`, rotation `k % 2`. |
| `cand_info` | uint4 | 2 N | `geometry` | `gains`, `select` | step length (micrometres), flags (bit 0 valid, bit 1 fits), arrival angle (float bits), padding. |
| `cand_gain` | uint4 | 2 N | `gains` | `select` | sum (u64, two words), count, padding. |
| `steps` | uint32 | L + 1 | CPU upload (start), `select` | readback | `(nail << 1) \| rotation`. Step 0 is the start. |
| `state` | uint32 [32] | 1 | CPU upload, all kernels | readback | See below. |
| `args` | constant buffer | 1 | CPU, each batch | all | Canvas size, pixel size, origin, string diameter, layer units (256), line limit of the batch, string budget, error threshold, masked pixel count, number of nails. |

### State record

| Word | Content |
|---|---|
| 0 | phase (0 run, 1 paused, 2 done) |
| 1 | stop reason (numbers of `loomora_path.h`) |
| 2 | lines drawn |
| 3 | current nail |
| 4 | current rotation |
| 5 | arrived (0 or 1) |
| 6 | arrival angle (float bits) |
| 7, 8 | string length drawn (u64, micrometres) |
| 9, 10 | error sum (u64, Q32 units of the transmittance error, the CPU `diff_sum_`) |
| 11 | chosen candidate of the current iteration |
| 12 | step length of the chosen candidate (micrometres) |
| 13 to 31 | reserved, zero |

### Memory estimate

`gpu_bytes = 8 W H + 8 K + N^2 / 2 + 112 N + 4 (L + 1) + 1 MiB`, where `112 N` is the nail records (16 N) and the three per-candidate buffers (96 N).

Example: 5,000 by 5,000 canvas, 250 nails, transparency 0.001, 3,000 lines: 200 MB + 11.3 MB + 31 KB + 28 KB + 12 KB + 1 MiB, about 213 MB. The CPU engine needs about 425 MB for the same canvas (17 bytes per pixel) before the admissibility table and heaps. At 16,000 nails the admissibility buffer is 128 MB, the limit of research D10.

## Computation run (spec 006) - added members

| Field | Type | Rule |
|---|---|---|
| `engine_requested` | enum | From the request. |
| `engine_used` | enum | Resolved at job creation, never changes during the job. |
| `adapter` | text | Adapter name when `engine_used` is `gpu`, else empty. |
| `api` | text | `"d3d12"` or `"d3d11"` when `engine_used` is `gpu`, else empty. |
| `elapsed_ms` | integer | Time of the preparation and the run, summed over the `advance` calls. Measured with the injected clock (research D6). |
| `engine_reason` | text | Why this engine was used, one line (for "Auto": the capability reason when it chose the CPU, or "GPU usable" when it chose the GPU). |
| `batches` | integer | Number of CPU and GPU exchanges during the run. Used by the test of SC-007. Not shown to the person, not stored in the project. |

## Result settings - added members (full profile only)

| Member | Value |
|---|---|
| `engine` | Engine used: `"cpu"` or `"gpu"` (was always `"cpu"`). |
| `engine_requested` | `"auto"`, `"cpu"` or `"gpu"`. |
| `gpu_adapter` | Adapter name. Present only when the GPU ran. |
| `gpu_api` | `"d3d12"` or `"d3d11"`. Present only when the GPU ran. |

A light copy keeps its current content (the writer drops `settings.json` there, spec 004).

## Engine comparison report (test battery)

One line per project: project name, canvas size, nails, then for each engine the lines, the length, the final error and the time in ms, then `identical` or the index of the first differing step with the nail and rotation of both engines and the difference of the final errors. A test output, not stored in the project. Only the final measurement record is stored as evidence (constitution V).

## Validation rules

- The engine requested is one of `auto`, `cpu`, `gpu`. Anything else is refused with `engine: must be auto, cpu or gpu`.
- `gpu_adapter` is `hardware` or `software`. Anything else is refused. `software` selects WARP and is for the tests.
- `gpu_api` is `auto`, `d3d12` or `d3d11`. Anything else is refused. A forced API that is not available refuses a forced GPU with the reason of the report. It is for the tests.
- A job's resolution level is chosen by the host memory rule of spec 006, whatever the engine (research D10).
- The 32-bit and 64-bit bounds above are asserted in the tests next to the CPU bounds of `test_greedy_layers.cpp`.
