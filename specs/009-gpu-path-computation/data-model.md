# Data Model: GPU Path Computation (spec 009)

Entities of the spec, with the fields, the rules and the states. Nothing here changes the `.loomora` format (FR-012): the project gets two extra members in the free-form `settings.json` of a result.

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
| `feature_level` | text | `"11_0"`, `"11_1"`, ... or empty. |
| `dedicated_mb` | integer | Dedicated video memory of the adapter. |
| `budget_mb` | integer | Memory the engine may use now (research D10). |
| `max_buffer_mb` | integer | Largest single buffer, 128 at the lowest guaranteed limit. |
| `reason` | text | Empty when usable, else one line of research D8. |

Steps, in order, each with its own reason on failure: build has the engine, `d3d11.dll` and `dxgi.dll` load, a hardware adapter exists, a device at feature level 11_0 or above is created, `d3dcompiler_47.dll` loads, every kernel compiles, the memory budget is read.

## GPU job state

State machine of one GPU computation. The names match the job phases of spec 006 (`prepare`, `run`, `finished`, `stopped`).

```mermaid
stateDiagram-v2
    [*] --> prepare: job created
    prepare --> run: buffers uploaded, table built, error initialised
    run --> run: one line
    run --> finished: line limit, length limit, error threshold, no improvement
    run --> stopped: Stop
    finished --> [*]: resources released
    stopped --> [*]: resources released
```

Every exit, including a job freed while running and a creation that throws, releases the GPU resources (FR-017). Resources are owned by one object (`GpuSearch`), so the release is its destructor.

## GPU buffers (one computation)

`N = nx * ny` pixels of the canvas, `P` nails, `K = max_layers_q8(transparency) + 1` (at most 1,418,000).

| Buffer | Element | Count | Written by | Read by | Notes |
|---|---|---|---|---|---|
| `residual` | int32 | N | prepare (or upload), `apply` | `gains`, `apply` | Range [-25,600,000, 1,418,000], so int32 is exact. At most 100,000 lines take 256 units each. |
| `target_mask` | uint32 | N | prepare (or upload) | `gains` (mask), `apply`, `init_error` | Bit 31 is the mask, bits 0 to 23 the target layers (at most 1,418,000 < 2^24). |
| `transmit` | uint2 (u64) | K | `build_table` | `apply`, `init_error` | `T[k] = exp_neg_q32((c * k + 128) / 256)`, the CPU `transmittance`. |
| `error_sum` | uint2 (u64) | 1 | `init_error`, `apply` | readback | Wraps modulo 2^64 exactly like the CPU `diff_sum_`. |
| `candidates` | uint4 | 2P | CPU, each line | `gains`, `argmax` | x = leave.x, y = leave.y (int32 micrometres), z = arrive.x, w = arrive.y. |
| `cand_info` | uint2 | 2P | CPU, each line | `gains`, `argmax` | x = nail index, y = bit 0 rotation, bit 1 `fits` flag. |
| `gains_out` | uint4 | 2P | `gains` | `argmax` | Sum (u64, two words), count and one padding word per candidate. `argmax` computes the gain `kLayer * (2 sum - count kLayer)`. |
| `result` | uint (8) | 1 | `argmax`, `apply` | readback (staging) | best index, best gain (2 words), any_positive, error_sum (2 words), padding. 32 bytes. |
| `args` | constant buffer | 1 | CPU, each line | all | Canvas size, pixel size, origin, e, kLayer, number of candidates, index of the candidate to apply. |

Coordinates fit in int32: the frame is at most 2 m, so micrometre coordinates are within +-1,000,000, and the doubled values used in `covers` are within +-2,000,000 and +-4 million in the cross product terms, handled by the 64-bit helpers (research D5).

### Memory estimate

`gpu_bytes = 8 N + 8 K + 2P (16 + 8 + 16) + 1 MiB`, which is `8 N + 8 K + 80 P + 1 MiB`. Example: a 5,000 by 5,000 canvas, 250 nails, transparency 0.001: 200 MB + 11.3 MB + 20 KB + 1 MiB, about 213 MB. The CPU engine needs about 425 MB for the same canvas (17 bytes per pixel) before the admissibility and heaps.

## Computation run (spec 006) - added members

| Field | Type | Rule |
|---|---|---|
| `engine_requested` | enum | From the request. |
| `engine_used` | enum | Resolved at job creation, never changes during the job. |
| `adapter` | text | Adapter name when `engine_used` is `gpu`, else empty. |
| `elapsed_ms` | integer | Wall time of the preparation and the run, summed over the `advance` calls, excluding the time the caller spends between calls. |
| `engine_reason` | text | Why this engine was used, one line (for "Auto": the capability reason when it chose the CPU, or "GPU usable" when it chose the GPU). |

## Result settings - added members (full profile only)

| Member | Value |
|---|---|
| `engine` | Engine used: `"cpu"` or `"gpu"` (was always `"cpu"`). |
| `engine_requested` | `"auto"`, `"cpu"` or `"gpu"`. |
| `gpu_adapter` | Adapter name. Present only when the GPU ran. |

A light copy keeps its current content (the writer drops `settings.json` there, spec 004).

## Engine comparison report (test battery)

One line per project and engine, written by the equivalence test driver: project name, engine, canvas size, nails, lines, time in ms, `identical` or the index of the first differing step with both nail and rotation. It is a test output, not stored in the project and not stored as evidence except the one measurement record of the final plan step (constitution V).

## Validation rules

- The engine requested is one of `auto`, `cpu`, `gpu`. Anything else is refused with `engine: must be auto, cpu or gpu`.
- `gpu_adapter` is `hardware` or `software`. Anything else is refused. `software` selects WARP and is for the tests.
- A job's resolution level is chosen by the host memory rule of spec 006, whatever the engine (research D10).
- The 32-bit and 64-bit bounds above are asserted in the tests next to the CPU bounds of `test_greedy_layers.cpp`.
