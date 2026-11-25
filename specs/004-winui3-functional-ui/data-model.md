# Data Model: WinUI 3 Functional Interface

The persistent project data is the model of spec 002 (`docs/implementation/specs/002-loomora-file-format/data-model.md`), unchanged. This file adds what this feature stores beyond it, and the validation rules the pages enforce through the backend.

## Where each piece of data lives

| Data | Lives in | Written by | Notes |
|---|---|---|---|
| Title, frames, layouts, nails, images, spools, results, thumbnails, display order | `.loomora` (spec 002) | editor | unchanged contract |
| Compute parameters, per-image adjustments, layout parameters, network choice | `.loomora`, entry `x-loomora/jobs.json` | `loomora_editor_set_extension` | new, see below; full profile only |
| Unknown `x-` entries | `.loomora` | kept by the editor | FR-009 |
| Workshop progress and bookmarks | progress file in the application data folder | backend progress store | never in `.loomora` (FR-025) |
| Theme, winding convention, accessibility options, recent projects | `settings.json` in the application data folder | UI | presentation preferences |
| Unsaved-changes flag, selected page, open windows | memory | UI | not persisted |

## `x-loomora/jobs.json` (new)

Replaced by the official entry `compute.json` (ADR 0029, 2026-11-25): this section keeps the former name.

UTF-8 JSON object, `"version": 1`. Unknown members are kept. Tiny (a few KB).

```text
{
  "version": 1,
  "network":  { "mode": "local" },                                   // only "local" is selectable
  "layouts":  { "<lid>": { "min_distance_mm": n, "nail_diameter_mm": n } },
  "images":   { "<iid>": { "adjustments": { "brightness": n, "contrast": n, "gamma": n, "blur": n,
                           "threshold": n, "grayscale": bool, "invert": bool, "invert_mode": "auto|manual",
                           "type": "...", "mode": "..." } } },
  "compute_nails": { "frame": id, "layout": id, "image": id, "placement": "...", "edge": {...},
                     "density": {...}, "mesh": {...} },
  "compute_path":  { "mode": "...", "fill_pattern": "...", "nail_count": n, "line_count": n,
                     "transparency": n, "string_diameter_mm": n, "contrast": n,
                     "resolution": "...", "engine": "auto|cpu|gpu", "strategy": "sequential|interleaved" }
}
```

Rules:

- Every id refers to an existing item; the backend prunes dangling ids on save and reports a warning, never an error.
- Numbers are finite and within the ranges of the page; the backend rejects an out-of-range value with `LOOMORA_ERR_INVALID_ITEM` and the field name.
- A change to `jobs.json` never removes a result (it is not an input of a stored result).
- Absent in a project that never edited a Compute page: readers use the defaults.
- Not part of `light` exports.

## Workshop progress file

One small file per (project id, result id), named from both identifiers, in `<appdata>/progress/`. Content: `{ "version": 1, "project_id", "result_id", "step": n, "bookmarks": [n...], "updated_at" }`, where `updated_at` is passed in by the caller (the backend reads no clock). Written atomically (temp file, then replace). A missing or corrupt file means step 0 with a visible notice. Opening a project in use mode never writes next to the project.

## Application settings file

`<appdata>/settings.json`: `theme` (`system|light|dark`), `winding` (`travel|dial|technical`), `pace_beep`, `visual_pulse`, `recent` (array of `{ path, title, opened_at }`, at most 10). Defaults when missing or corrupt. The Voice and Language options are shown disabled and are not stored (always off, English).

## Session (in memory)

- `ProjectSession`: file path (or none), title, project id, read-only flag and its reason, reader handle, editor handle (when editing), dirty flag, item lists (kinds, ids, display order), current selection per page.
- States: `NoProject` → `Open(readOnly | editable)` → `Dirty` → `Saving` → `Open`; `Open | Dirty` → `Closing`. A refused file never leaves `NoProject` or the previous state.
- Transitions are the only places that call `loomora_project_open_path`, `loomora_editor_open_path`, `loomora_editor_save_path`, `loomora_project_export_path`, and every one is cancellable and reports progress.

## Validation rules enforced through the backend (not in the UI)

| Rule | Source | Error shown |
|---|---|---|
| Shape parameters in range; resolved polyline closed and finite | shape module | field and range |
| Nail inside the frame (tolerance), identifier unique in its layout, finite coordinates | nails module and editor | nail id and reason |
| Nail table row valid (columns, numbers, units) | nail import | line number and reason; nothing imported on any error |
| Spool values (opacity 0..1, diameter > 0, colour valid) | editor | field |
| Image bytes readable, thumbnail within 256 px and 64 KiB | editor | message |
| Dependents of a change listed before it is made | `loomora_editor_dependents` | list, then confirmation |
| 3D frame, its layouts and results | editor | kept unchanged; shown read-only "3D, planned" |
| Light project not editable | editor | "This project is a light copy and cannot be edited" |
| Identifiers never reused | editor (`next_id`) | none (invariant) |

## Field matrix (for the tests)

For every kind, each field takes: a typical value, the smallest and largest allowed values, an empty or absent value when optional, and (for text) a non-ASCII value with a combining character, an emoji outside the Basic Multilingual Plane, leading and trailing spaces, and the longest allowed length.

Kinds and fields: project (title, id, created, modified); frame (name, kind, dimensions, background, outline type and parameters, resolved polyline, exclusions, surface, body); layout (name, frame, nail count); nail (id, x, y, diameter, kind, label, and the 3D fields); image (name, colour mode, shape, width, height, source, target, thumbnail); spool (name, colour, opacity, diameter, available length, material, domain); result (name, created, frame, layout, images, spools, steps with every flag combination, levels, thumbnail, settings); jobs (every member above); an unknown `x-` entry.

The list is generated from the schemas, so a new field makes the matrix fail until it is covered.
