# Contract: C API additions (spec 007)

**Scope**: additive. `LOOMORA_ABI_VERSION` stays 1 (ADR 0023). No change to an existing struct or function signature. Every new function follows the conventions of `core/include/loomora.h`: `LOOMORA_API`, error codes as in the other headers, UTF-8 JSON, caller-supplied buffers, no exception across the boundary (constitution II).

## 1. New function: containment of a layout on its support

Header: `core/include/loomora_composition.h` (new), included at the end of `loomora.h` like `loomora_path.h`.

```c
LOOMORA_API int32_t loomora_composition_fit_check(
    const loomora_editor *e,
    uint32_t frame,            /* the support */
    uint32_t layout,           /* a layout of that frame */
    double offset_x_mm,        /* the composition offset, mm, finite */
    double offset_y_mm,
    char *field, size_t field_cap,
    char *message, size_t message_cap);
```

- Returns `0` when every nail of the layout, shifted by the offset, lies inside the support outline (centre and radius; the tolerance of the format's nails-within-frame rule).
- Returns `LOOMORA_ERR_INVALID_ITEM` when a nail would leave the support. `field` is `offset`; `message` is `"offset: nail <id> would leave the support"`, NUL-terminated and truncated to the cap.
- `LOOMORA_ERR_INVALID_ITEM` as well when `frame` or `layout` does not exist or does not belong to each other, with field `layout` or `frame`.
- `LOOMORA_ERR_INVALID` for a NULL `e`, or non-finite offsets.
- Does not change `e`. Callable on the UI thread for at most 2,000 nails (D6).

## 2. Changed parameters (JSON, no struct change)

### Placement: `params_json` of `loomora_placement_check`, `loomora_placement_validate`, `loomora_placement_run`

- New optional key `composition_offset_mm`: `[x, y]`, finite, default `[0, 0]`.
- The backend shifts the outline, the exclusions and the raster mapping by minus the offset (D7). Nails generated are stored relative to the support centre (D1).
- A non-array or a length other than 2: refused, field `composition_offset_mm`. A non-finite value (a JSON number out of range) is refused with field `params_json`, because the JSON reader refuses the document.

### Path: `request_json` of `loomora_path_validate` and `loomora_path_job_create`

- New optional key `composition`: a composition id.
- When present, the backend reads frame, layout, image, offset and adjustments from `compositions.<id>` (D8).
- When present together with `frame`, `layout` or `image`, and they disagree: refused, field `composition`.
- A request without `composition` keeps the current behaviour.

### Jobs: `loomora_jobs_validate` and `loomora_editor_set_compute`

- The members of `compute-json.md` are validated; the rules are those of `core/src/jobs/jobs.cpp` extended (data-model.md, validation rules).
- The composition that points to a missing item is kept, with a warning `jobs.composition_incomplete` (D4). This differs from the pruning of the other members (ADR 0035).

## 3. Not changed

- `loomora_placement_input` (struct), `loomora_nail`, `loomora_project` handles, the image functions (`loomora_image_crop_rotate`, `loomora_image_adjust`) are used as they are.

## 4. Tests that prove the contract

- `core/tests/composition/test_c_api_composition.cpp` (new): inside, one nail out, the nail on the border, offset NaN, unknown layout, layout of another frame, NULL editor, the field and message content, the buffers truncated.
- `core/tests/placement/`: the offset shifts the outline and the raster mapping; the same parameters without the offset give the same nails as before (regression).
- `core/tests/path/test_c_api_path.cpp`: composition request; disagreeing ids refused; the adjustments of the composition are the ones applied.
- `core/tests/jobs/test_jobs.cpp`: validation of every member and rule in data-model.md.
