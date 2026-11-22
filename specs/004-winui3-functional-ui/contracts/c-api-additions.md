# Contract: C API additions

Additive functions over the conventions of `loomora.h` and `loomora_project.h`: `int32_t` status (0 or a `LOOMORA_ERR_*`), variable-size results return the length needed and write only when the capacity is enough, text is UTF-8, no C++ type or exception, opaque handles, progress and cancel through `loomora_progress_fn`. `LOOMORA_ABI_VERSION` is not changed (ADR 0023). The names below are the plan's proposal; the final signatures are fixed by the tests that come first.

## Project (`loomora_project.h`)

| Function | Purpose |
|---|---|
| `loomora_editor_set_extension(e, name, data, len)` | add, replace or (NULL data) remove an `x-<namespace>/...` entry; name checked like any entry name; never has dependents |
| `loomora_jobs_validate(json, editor, &report)` | checks ranges and references of `jobs.json`, prunes dangling ids, returns the normalised JSON as a variable-size result |
| `loomora_editor_items_json(e, kind, buf, cap)` | all items of a kind as one JSON array in display order (one call per list instead of one per item; the reader already has `loomora_project_item_json`) |

## Shape (`loomora_shape.h`)

| Function | Purpose |
|---|---|
| `loomora_shape_resolve(json_params, points, cap_points, &count)` | outline type and parameters (circle, ellipse, rectangle, square, regular polygon, heart, drop, star, clover, crescent, free silhouette) to a closed polyline in mm, origin at the centre of the bounding box |
| `loomora_shape_validate(json_params, &report)` | ranges and the reason, by field |
| `loomora_shape_frame_json(json_params, buf, cap)` | the `frame.json` outline and exclusion fields (parameters and resolved polyline), ready for `add_frame` / `replace_item` |

## Picture (`loomora_image.h`)

Work on RGBA8 buffers owned by the caller (research D2).

| Function | Purpose |
|---|---|
| `loomora_image_adjust(rgba, w, h, params, out)` | brightness, contrast, gamma, blur, grayscale, threshold, inversion in one deterministic pass |
| `loomora_image_crop_rotate(rgba, w, h, params, out, &ow, &oh)` | crop (circular or rectangular mask), rotate, flip |
| `loomora_image_thumbnail(rgba, w, h, max_side, out, &ow, &oh)` | downscale for the 256 px thumbnail |
| `loomora_image_detect(rgba, w, h, &type, &suggested_mode, &auto_invert)` | image type, suggested computation mode, automatic inversion |

## Nails (`loomora_nails.h`)

| Function | Purpose |
|---|---|
| `loomora_nails_import(format, data, len, frame_json, &nails_out, &report)` | CSV, TSV, JSON, SVG, DXF to nails; every issue carries a line number; any error means no nail is returned |
| `loomora_nails_export(format, nails, count, labels, frame, options, sink, user)` | CSV, JSON, DXF, SVG, drilling G-code (feed rate) |
| `loomora_nails_validate(nails, count, frame_json, min_distance, &report)` | inside the frame, unique ids, minimum distance (warning) |

## Exports (`loomora_export.h`)

All read a result of an open project through range reads and write to a caller `sink` (streamed), so a 5,000,000-step result is never held in memory.

| Function | Purpose |
|---|---|
| `loomora_export_pdf_template(p, result, options_json, sink, user, cb)` | scale (percent or target size), enlargement, tiling A4 / A3, overlap, registration marks |
| `loomora_export_instructions(p, result, format, options_json, sink, user, cb)` | text and CSV list; illustrated data sheet with the safety margin (PDF) |
| `loomora_export_machine(p, result, format, options_json, sink, user, cb)` | weaving G-code, structured SVG, machine JSON, machine CSV (rebuilt from the stored sequence without loss) |

## Workshop (`loomora_workshop.h`)

| Function | Purpose |
|---|---|
| `loomora_workshop_open(p, result, &ws)` / `loomora_workshop_close` | cursor over a stored result |
| `loomora_workshop_describe(ws, step, convention, &out_struct, label_buf, cap)` | current nail and label, next nail, winding direction in the chosen convention, active spool, progress |
| `loomora_workshop_unweave(ws, nails_remembered, n, &step, &report)` | the position matching the last nails named, or a "cannot find" report |
| `loomora_progress_load(dir, project_id, result_id, &state)` / `loomora_progress_save(dir, project_id, result_id, &state, updated_at)` (the caller supplies `updated_at`, UTC ISO 8601; the backend reads no clock) | the progress and bookmarks store (atomic file), keyed by the two ids |

## Errors

New codes only when an existing one does not fit; each is added at the end of the list and documented in the header. Every failing call leaves its inputs and the handle unchanged.

## Tests of the contract

A C-header test per header (C89 and C++98 compile, as `header_c89.c` does today); a call-by-call test of each function with valid, boundary and invalid input; null-pointer rows; a capacity-too-small row for every variable-size result.
