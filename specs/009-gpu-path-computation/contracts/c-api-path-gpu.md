# Contract: path computation C API, GPU additions (`loomora_path.h`)

Additive to `docs/implementation/specs/006-path-computation/contracts/c-api-path.md`. Same conventions: valid as C89 and C++98, `extern "C"`, `LOOMORA_API`, no C++ type or exception across the boundary, UTF-8, caller-supplied buffers, negative error codes. `LOOMORA_ABI_VERSION` stays 1. A caller checks `loomora_path_api_version()` before using the new functions.

## Version

```c
uint32_t loomora_path_api_version(void);   /* 2 (was 1) */
```

## GPU capability

```c
/* Writes the capability report (data-model.md) as a JSON object into buf (cap bytes, NUL-terminated) and
   returns the byte length without the NUL, or LOOMORA_ERR_CAPACITY with the size needed (buf NULL gives the
   size). Never fails otherwise: an unusable GPU is a normal answer ("usable": false, with "reason").
   The first call may take up to one second (device creation, shader compile): call it from a worker thread.
   Later calls return the cached report. refresh non-zero discards the cache first. */
int64_t loomora_path_gpu_info(int32_t refresh, char *buf, size_t cap);
```

Example answer:

```json
{"usable":true,"adapter":"NVIDIA GeForce RTX 4070","software":false,"api":"d3d12","feature_level":"11_1",
 "dedicated_mb":12026,"budget_mb":9800,"max_buffer_mb":128,"reason":""}
```

```json
{"usable":false,"adapter":"","software":false,"api":"","feature_level":"","dedicated_mb":0,"budget_mb":0,
 "max_buffer_mb":0,"reason":"This build has no GPU engine."}
```

## Engine of a job

```c
/* Writes {"requested":"auto|cpu|gpu","used":"cpu|gpu","adapter":"...","api":"d3d12|d3d11|","reason":"...","elapsed_ms":N,"batches":N} for the
   job into buf, same size rules as loomora_path_gpu_info. Valid from creation. elapsed_ms grows with each
   advance call. */
int64_t loomora_path_job_engine(const loomora_path_job *job, char *buf, size_t cap);
```

## Request

Three members of the request JSON change (`request.cpp`, spec 006 contract section "Request"):

| Member | Before | Now |
|---|---|---|
| `engine` | `auto` or `cpu`. `gpu` refused. | `auto`, `cpu` or `gpu`. |
| `gpu_adapter` | absent | Optional: `hardware` (default) or `software` (WARP, for tests). |
| `gpu_api` | absent | Optional: `auto` (default, Direct3D 12 then Direct3D 11), `d3d12` or `d3d11` (for tests). |

Refusals, by `loomora_path_validate` and `loomora_path_job_create`:

| Case | Code | Message start |
|---|---|---|
| `engine: gpu` and the capability report is unusable | `LOOMORA_ERR_INVALID_ITEM` | `engine: ` then the reason. |
| `engine: gpu` and the GPU memory estimate does not fit, or a buffer is above the limit | `LOOMORA_ERR_NO_MEMORY` | `engine: ` then the reason. |
| `engine` with another value | `LOOMORA_ERR_INVALID_ITEM` | `engine: must be auto, cpu or gpu`. |
| `gpu_adapter` or `gpu_api` with another value | `LOOMORA_ERR_INVALID_ITEM` | `gpu_adapter: must be hardware or software` or `gpu_api: must be auto, d3d12 or d3d11`. |

`auto` never refuses because of the GPU: it falls back to the CPU and `loomora_path_job_engine` gives the reason.

`loomora_path_validate` uses the cached capability report. It never creates a device (it must stay cheap on every page change), so on a first call before any `gpu_info` it treats the GPU as "not checked yet" and accepts `gpu`. `loomora_path_job_create` is where a forced GPU is finally accepted or refused.

## Progress and results

- `loomora_path_progress`: unchanged (48 bytes, `reserved` stays 0).
- `loomora_progress_fn` in `advance`: the CPU engine calls it after each line, as in spec 006. The GPU engine calls it after each batch of lines with the lines done so far (`done` jumps by the batch size). A non-zero return stops the run after the current batch, so Stop takes effect within one second (spec FR-006). The batch is sized by the backend, not by the caller.
- `loomora_path_job_settings`: the new members of data-model.md ("Result settings"), including `gpu_api`.
- `loomora_path_job_preview`, `loomora_path_job_thumbnail_png`, `loomora_path_job_canvas_png`: same signatures. The picture is drawn on the CPU from the recorded steps with both engines (research D2), so two identical sequences give identical bytes.

## Threading

One thread at a time per job, as in spec 006. `loomora_path_gpu_info` may be called from any thread. It is internally serialised, and a job creation that finds the cache empty waits for it. The backend starts no thread (spec 006 D8).

## Errors that stay as they are

`LOOMORA_ERR_CANCELLED` (callback cancelled), `LOOMORA_ERR_NO_MEMORY` (host memory), `LOOMORA_ERR_INTERNAL` (any exception, including a COM failure that was not mapped to a documented reason: the message carries the `HRESULT` in hexadecimal).
