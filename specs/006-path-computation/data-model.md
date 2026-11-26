# Data model: Path Computation (spec 006)

Phase 1 output. Units: millimetres in the project, micrometres inside the computation (research D3). Byte-level formats are in the existing contracts (spec 002: `sequence.bin`, `settings.json`, the result item); this file adds only what this feature reads or writes.

## Glossary

Terms used in the spec, the contracts and the tasks, with one meaning each:

- **Computation**: the whole user action, from "Start computation" to "Save computation" or its discard.
- **Job**: the backend object of one computation (`loomora_path_job`).
- **Run**: the phase in which the job draws lines (`phase = run`).
- **Result**: a saved computation, stored in the project (spec 002, result item).
- **Line**: one segment record of the sequence; lines = steps − 1.
- **String length**: the length used, in millimetres (`length_mm` in progress and in the result). The page parameter "Maximum string length (m)" is in metres.
- **Error percent**: `100 × sqrt(E / E0)`, the residual error relative to the error before the first line.

- **Frame**: the support of the Compute page (the page calls it "Support").
- **Photographic computation**: the mode `photo`, the only mode of this feature (the spec says "photographic").
- **Residual error**: the squared difference between the target and the drawn picture over the mask (`E`); the page shows its percent form, the error percent defined above.

## Read from the project (no change to the format)

| Source | Used for | Rule checked here |
|---|---|---|
| Frame (`frame.json`): `dimensions`, `background`, `outline.polyline`, `exclusions` | canvas, mask, admissibility, support colour | 2D only (a 3D frame is refused on the field `frame` with "3D, planned"); outline has at least 3 points |
| Layout (`nails.json`): `id`, `x`, `y`, `diameter`, `kind` | nodes of the graph; the nail count shown on the page | at least 2 nails; no fixed maximum (D12) |
| Image target entry (PNG, full profile) | target raster (decoded by the UI, D11) | present; aspect ratio within 1 % of the frame box |
| `compute.json`: `images.<id>.adjustments` (brightness, contrast, gamma, blur, threshold, grayscale, invert) | applied to the target at job creation, before the darkness rule (D2, `image_ops`) | ranges of ADR 0025; `invert_mode` is kept as stored and not read by this feature; its meaning is a deferred decision |
| Spool (`spools.json`): `id`, `color`, `opacity`, `diameter_mm`, `available_length_mm?` | colour, default diameter and opacity, length cap | `diameter_mm > 0` |
| `compute.json` (ADR 0029): `layouts.<lid>.min_distance_mm` | minimum step (the single home of this value) | 0 to 1,000 mm (`compute.schema.json`) |
| `compute.json` (ADR 0029): `compute_path` | page parameters | names and rules of the request table below |

## Request (input of `loomora_path_job_create`, JSON object)

The names are those of `compute.json` `compute_path` (contract `project-format.md` §4.7, schema `compute.schema.json`; members decided by ADR 0026 and ADR 0028). The page stores every member of the schema. This feature reads the members of the table below and no others: `fill_pattern`, `seed`, `compare_strategies`, `hatching`, `polygonal_patterns`, `least_squares` and `metaheuristic` are stored as the page sets them and not read here. The members `frame`, `layout`, `image`, `spools` and `result_name` are the page selections (ADR 0028). `nail_count` is not stored: the nail count is the layout's (ADR 0026).

| Field | Type | Default | Rule (refusal names the field) |
|---|---|---|---|
| `frame` | id | required | exists, 2D |
| `layout` | id | required | exists, belongs to `frame`, at least 2 nails; no fixed maximum (the memory check refuses what does not fit, D9) |
| `image` | id | required | exists, has a target |
| `spools` | array of one id | required | exactly one id, and it exists (the page's list is multi-select; none or several is refused with the field `spools`, research D15) |
| `start_nail` | nail id or `null` | `null` = first nail of the layout | stored as a number in `compute.json`; checked against the chosen layout when a computation starts (field `start_nail`), never pruned on save |
| `mode` | `photo` | `photo` | `vector` refused: field `mode` |
| `algorithm` | `greedy` | `greedy` | `least_squares`, `metaheuristic` refused: field `algorithm` |
| `line_count` | integer | 3000 | 1 to 100,000 |
| `max_length_m` | number | 300 | greater than 0 and at most 100,000; the length cap of the run is `min(max_length_m × 1000, available_length_mm of the spool)` mm when the spool has `available_length_mm`; reaching the cap stops the run with `length_limit` (spec, Assumptions) |
| `error_threshold_pct` | number | 1 | 0 to 100 |
| `transparency` | number | spool opacity | greater than 0 and at most 1 |
| `string_diameter_mm` | number | spool `diameter_mm` | greater than 0 and at most 100 (`compute.schema.json`) |
| `contrast` | number | 0 | -100 to 100 (ADR 0025); the multiplier is `1 + value / 100` (research D2, decided 2026-11-25) |
| `resolution` | `standard`, `high_quality`, `low_memory` | `standard` | 1, 2 and 0.5 pixels per string; the level used can be lower (D9) |
| `engine` | `auto`, `cpu`, `gpu` | `auto` | `gpu` refused: field `engine` |
| `strategy` | `sequential` | `sequential` | `interleaved` refused: field `strategy` |

The darkness rule of a dark or light support is derived from `frame.background` (research D2); it is not a request member.

## Job (runtime, backend memory only)

| Member | Meaning |
|---|---|
| `phase` | `prepare` (admissibility being built), `run`, `finished`, `stopped` |
| `stop_reason` | `none`, `line_limit`, `length_limit`, `error_threshold`, `no_improvement`, `user` |
| `lines` | number of segment records added |
| `length_mm` | string used: tangents plus arcs |
| `error_percent` | `100 × sqrt(E / E0)` |
| `level` | resolution level actually used |
| `canvas` | `Nx`, `Ny`, pixel size in micrometres |
| `steps` | the sequence, `loomora_step` records (first `start`, then `segment`) |
| `residual` | Q16 per pixel, lives only in the job |
| `candidates` | per state `(nail, rotation)`, a max-heap of `(upper bound ΔE, j, r_j)` |

A job copies everything it reads from the project at creation: closing the project handle does not affect it. A job is used by one thread at a time.

### State machine

```text
           create (validation ok)
              │
              ▼
          [prepare] ── advance ──► [run] ── advance: a stop condition ──► [finished(reason)]
              │                      │
              │ cancel               │ cancel (callback returns non-zero)
              ▼                      ▼
          [stopped(user)] ◄──────────┘
```

- `finished` and `stopped` are terminal for the job: a stopped computation is not resumed (requirements §10, no saving of the computation state). The UI may save its steps (save) or drop them (a new computation).
- A job with zero lines can be `finished` or `stopped`; it cannot be saved (FR-017).

## Stop conditions (single source of the stop order)

Checked in this order after each accepted line. Spec FR-005 lists the same conditions; this section is the reference for their order.

1. `lines ≥ line_count` → `line_limit`
2. `error_percent < error_threshold_pct` → `error_threshold` (owner decision 2026-11-25: checked before the length limit)
3. `length_mm ≥` the length cap of the request (see `max_length_m`) or no admissible candidate fits the remaining budget while one has `ΔE > 0` → `length_limit`
4. no candidate with `ΔE > 0` → `no_improvement`
5. the callback returned non-zero → `user` (cancelled)

Before the first line, the job checks that at least one admissible candidate with `ΔE > 0` exists; if not, it finishes at once with `no_improvement` and zero lines.

## Progress (output of `loomora_path_job_progress`)

Fields of the progress struct (see `contracts/c-api-path.md`): phase, stop reason, lines, length in millimetres, error percent, level, and the canvas size. Progress never goes backwards: each value is monotone in a job.

## Result object (output of `loomora_path_job_result_json`)

Built by the backend, not by the UI (constitution II).

- `{ "name", "created_at", "frame", "layout", "images": [{"image": id}], "spools": [{"spool": id, "length_mm": n}], "levels": false }`.
- `name` (the page's Name field) is checked by the backend: non-empty and at most 256 bytes (spec 002 name rule); otherwise `LOOMORA_ERR_INVALID_ITEM` with the field `name`. The name is not a member of the request.
- `created_at` is supplied by the caller (the UI clock, ISO 8601 UTC).
- `length_mm` is the length used, rounded up to the millimetre by the backend (research D10).

## Result storage (input of `loomora_editor_add_result`)

- `json`: the result object above.
- `steps`: `loomora_step` array (from `loomora_path_job_read_steps`), `count = lines + 1`.
- `thumb_png`: PNG encoded by the backend (`loomora_path_job_thumbnail_png`, zlib, research D10): drawn at 256 px, then 128 px, then 64 px while the PNG is larger than 64 KiB (spec 002 rule); the call fails if even the 64 px drawing is larger. The UI only stores the bytes.
- `settings_json`: the object of research D14.

## Settings object (`settings.json`, full profile only)

Fields as in research D14. `seed` is `null`: the greedy algorithm is deterministic. `stop_reason` uses the names of the stop conditions above.

## Memory estimate (`loomora_path_canvas_bytes`)

For a level with `k` pixels per string diameter: `Nx = ceil(W / (e/k))`, `Ny = ceil(H / (e/k))`. Bytes: `Nx × Ny × 8` (residual, one int64 per pixel) `+ Nx × Ny` (mask, 1 byte per pixel) `+ Nx × 4` (coverage scratch) `+` admissibility `72 × N` (on demand, no table: the doubled nails, the centre cloud and the nanoflann index, measured at 67 bytes per nail) `+` candidate heaps, upper bound `4 × N² × 80` bytes (one 80-byte entry per admissible `(state, candidate)` pair, every pair taken as admissible; built per visited state, so the actual use is lower; research D6). At 500 mm and 0.2 mm (standard): 2,500 × 2,500 pixels, about 56 MB for the residual (50 MB) and the mask (6 MB), before the admissibility and the heaps.

## Validation rules (in the backend, before any work)

- All numbers finite; integers where the table says integer.
- A refusal returns `LOOMORA_ERR_INVALID_ITEM` and the field name in the message buffer (`contracts/c-api-path.md`).
- No check reads the clock or a random source.
