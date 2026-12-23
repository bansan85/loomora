# Contract: C API changes (spec 014)

**Scope**: the changes of the core boundary for this feature. Every change is additive at the ABI level, and `LOOMORA_ABI_VERSION` stays 1 (research R12). The JSON contracts that break are listed in section 6. The UI calls only these functions, and holds no rule of placement, exclusivity, deletion, default lines and length, or fill reset (constitution II, spec FR-031).

## 1. Path request and job (`core/include/loomora_path.h`)

**Request member `string`** replaces `composition` (research R4).

```json
{ "string": 2, "line_count": 900, "max_length_m": 60, "mode": "vector", "spools": [1], "start_nail": null }
```

- The frame, the layout, the image, the spools and every member of `strings.<id>.compute` come from the String. A member also given in the request must agree, else the refusal names the field (as `resolve_string` does, `core/src/path/check.cpp`).
- Fixed nails: the job uses the layout nails shifted by the layout offset, as today.
- Anchored nails: the job places them (section 2). `start_nail` must be null.
- `nails` (explicit list) stays for a request without `string`.

**`loomora_path_validate`** checks the String, its source and the anchored rules. It cannot know the anchored nail count, so it does not check it.

## 2. Anchored placement inside the job

`loomora_path_job_create` with an anchored String, then `loomora_path_job_advance`:

1. Phase 0 (prepare), placement step. The job turns its target into the placement raster: the image adjustments, the frame window, luma with row 0 at the top, at most 4096 pixels on the longer side (research R1). It runs the placement with:
   - the fill, its options and `seed` of `images.<id>.anchored`,
   - `count` = `max_nails` (research R2),
   - `min_distance_mm` and `nail_diameter_mm` of the rules,
   - the frame outline as the outline, with the exclusion polygons of the frame (`exclusions` of `frame.json`), and no nailing area. No nail lies in an exclusion zone.
   The progress callback receives (placed nails, `max_nails`). A non-zero return stops the job (phase 3) with no nail.
   The motif fills do not call the placement: their nails come from the motif run, which reports progress once, after all its nails are placed.
2. Fewer than 2 nails placed: the job fails with `LOOMORA_ERR_INVALID_ITEM`, field `string`, message `image <name>: <n> anchored nails placed, at least 2 are needed` (research R3).
3. Phase 0 continues with the admissibility table, then phase 1 (run), as today.

The preview, the steps, the segments and the result read the placed nails (`checked.nails`, `core/src/c_api_path.cpp`).

**Nail count of a job** (`core/include/loomora_path.h`, new):

```c
/* The number of nails of the job (spec 014, FR-025): the nails of the layout for fixed nails, the anchored nails
   placed for anchored nails once the placement step has ended, 0 before. LOOMORA_ERR_INVALID when job is NULL.
   Thread-safety: as loomora_path_job_progress. */
LOOMORA_API int64_t loomora_path_job_nail_count(const loomora_path_job *job);
```

The Run sub-tab shows the count placed over `max_nails` from it (contracts/ui.md section 4).

**`loomora_path_job_result_json`** adds `string` (the snapshot) and, for an anchored run, the full nail list in the member `nails` as an array in the form of `nails.json`. `loomora_editor_add_result` stores that list in the entry `results/<id>/nails.json` and writes `"nails": { "entry": ... }` in `result.json` (contracts/compute-json.md §2).

## 3. Exclusive rule query (`core/include/loomora_project.h`, new)

```c
/* The nail sources of the project for the dropdowns and the edits of the UI (spec 014, FR-007, FR-014a, FR-020).
   compute_json: the compute.json text the UI holds (NUL-terminated). e: the editor (frames, layouts, images).
   Writes a compact UTF-8 JSON object to buf when cap is large enough, and returns its length in bytes, or a
   negative LOOMORA_ERR_* (LOOMORA_ERR_INVALID_ITEM when compute_json is not a JSON object). Pure: changes nothing.
   Thread-safety: as loomora_jobs_validate. */
LOOMORA_API int64_t loomora_jobs_nail_sources(const char *compute_json, const loomora_editor *e,
                                              uint8_t *buf, size_t cap);
```

Output:

```json
{ "frames": { "1": { "fixed": true,  "blocked_by": [] },
              "2": { "fixed": false, "blocked_by": [ { "string": 2, "name": "Bird outline" } ] } },
  "images": { "1": { "anchored": false, "blocked_by": [ { "string": 1, "name": "Portrait on ring" } ] },
              "2": { "anchored": true,  "blocked_by": [] } } }
```

- `frames.<id>.fixed`: the frame has at least one layout.
- `frames.<id>.blocked_by`: the Strings that use the frame with an image that has anchored rules. A new layout on that frame is refused (section 4).
- `images.<id>.anchored`: the image has `anchored` rules.
- `images.<id>.blocked_by`: the Strings that use the image on a frame with fixed nails. Anchored rules on that image are refused by `loomora_jobs_validate`.
- The UI disables, in the String Data dropdowns, an image with `anchored` while the chosen frame is `fixed`, and a frame that is `fixed` while the chosen image is `anchored`. The reason text says which side has which nails (contracts/ui.md).

## 4. Editor changes (`core/include/loomora_project.h`)

| Function | Change |
|---|---|
| `loomora_editor_add_layout` | Refuses a layout on a frame whose `blocked_by` list is not empty: `LOOMORA_ERR_INVALID_ITEM`, report code `jobs.fixed_nails_blocked`, message naming the Strings (research R7) |
| `loomora_editor_dependents` | Lists the results of an item for both operations. For a removal it also lists the layouts of a frame and the Strings that use a frame, layout or image, with the new kind `LOOMORA_KIND_STRING` (6) |
| `loomora_editor_remove_item`, `loomora_editor_remove_item_report` | With `confirm_dependents`, also remove the listed Strings from compute.json. The refusal `jobs.nailing_area_in_use` is deleted (research R9) |
| `loomora_editor_add_result` | Accepts `nails` (the inline list of section 2) and `string`. Refuses a result with both or neither of `layout` and `nails` |

```c
#define LOOMORA_KIND_STRING 6 /* a String of compute.json (spec 014), only in dependents and reports */
```

## 5. Readers of a result's nails

| Reader | Change |
|---|---|
| `loomora_workshop_open` (`core/src/c_api_workshop.cpp:32-80`) | Reads `results/<id>/nails.json` when the result has `nails`, else the layout nails and the added nails as today |
| Machine export and instructions (`core/src/exports/machine.cpp:37-42`, `instructions.cpp:156`, `:333-334`) | Same rule |
| `loomora_layout_read_nails` | Unchanged. New `loomora_result_nail_count(p, result)` and `loomora_result_read_nails(p, result, first, count, out)`, with the signatures and output of `loomora_layout_nail_count` and `loomora_layout_read_nails` (`core/include/loomora_project.h:151-153`), return the nails of a result: its stored nails, or its layout nails. The Nail positioning page uses them |

## 6. Breaking JSON contracts

1. compute.json: `compositions`, `next_composition_id` and `compute_path` are removed (contracts/compute-json.md §1.1).
2. Path request: `composition` is no longer read. A request without `string` that names only it is refused for its missing `frame`.
3. Report code `jobs.nailing_area_in_use` disappears. `composition.duplicate_name` becomes `string.duplicate_name`, and `jobs.composition_incomplete` becomes `jobs.string_incomplete`.

## 7. Rules moved from the UI (`core/include/loomora_project.h`, new)

Both functions are additive (research R17, R18). They are pure: they change nothing in the editor.

### 7.1 Default lines and length of a String

```c
/* The maximum string length and the number of lines that a String takes when it holds none of them (ADR 0028
   point 4, spec 014 FR-024). string_json: the String object of compute.json (members frame, layout, spools),
   NUL-terminated, saved or not. e: the editor (frames, layouts and their nails, spools). Writes the compact UTF-8
   JSON {"max_length_m": <number or null>, "line_count": <integer or null>} to buf when cap is large enough, and
   returns its length in bytes, or a negative LOOMORA_ERR_* (LOOMORA_ERR_INVALID_ITEM when string_json is not a
   JSON object). Thread-safety: as loomora_jobs_validate. */
LOOMORA_API int64_t loomora_jobs_string_defaults(const char *string_json, const loomora_editor *e,
                                                 uint8_t *buf, size_t cap);
```

- `max_length_m`: the available length of the first spool of the String, in metres. Null when the String has no spool or the spool has no length.
- `line_count`: the spool length over a side, rounded half away from zero, at least 1 and at most the line maximum of the compute parameters. The side is the smaller side of the extent of the layout nails when the String names a layout, else the smaller side of the bounding box of the support outline (anchored nails). Null when the length is null, the support or layout is missing, or the side is 0.

### 7.2 Image type change

```c
/* Sets images.<image>.adjustments.type of the compute.json text to `type` (spec 014 FR-016), creating the image
   record when absent. When images.<image>.anchored.placement is not allowed for `type` (loomora_fill_check), sets
   it to "edge" with the Edge defaults of the core, the object {"detector": "canny", "low_threshold": 50,
   "high_threshold": 150}, removes the object of the previous placement and keeps max_nails, seed,
   min_distance_mm and nail_diameter_mm. *report (if not NULL) then holds the warning "jobs.fill_reset", message
   "images.<id>.anchored.placement: <previous> is not allowed for <type>: <reason>". Writes the new compact text to
   buf when cap is large enough, and returns its length, or a negative LOOMORA_ERR_* (LOOMORA_ERR_INVALID_ITEM when
   compute_json is not a JSON object or `type` is not an image type). The caller validates the text with
   loomora_jobs_validate before storing it. Free *report with loomora_report_free. */
LOOMORA_API int64_t loomora_jobs_set_image_type(const char *compute_json, uint32_t image, const char *type,
                                                uint8_t *buf, size_t cap, loomora_report **report);
```

The Edge defaults of the core are the values the WinUI UI fills in when a person picks Edge (spec FR-015, `ComputeNailsParams.Default`, `ui/modern/windows-winui3/Session/JobsEntry.cs:97`). A UI self-test checks that both agree (research R18).
