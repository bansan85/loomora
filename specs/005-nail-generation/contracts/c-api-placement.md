# Contract: C API of the nail placement

**Header**: `core/include/loomora_placement.h`, included after `loomora.h` and `loomora_project.h` (it uses `loomora_progress_fn`, `loomora_nail`, `loomora_editor` and the `LOOMORA_ERR_*` codes). Implemented in `core/src/c_api_placement.cpp`, over `core/src/placement/`.

**Terms**: as in data-model.md (Terms): `count` is the number of nails requested, `placed` the number in the output.

**ABI**: additive (ADR 0023). `LOOMORA_ABI_VERSION` stays 1. No C++ type or exception in the header; the header must compile as C89 and as C++98, like the other headers (`core/tests/format/header_c89.c`, `header_cpp98.cpp`).

**Ownership** (ADR 0001 rule 3): the caller owns every input array and every output buffer. The only object the library returns is the opaque `loomora_placement` handle, freed by `loomora_placement_free`.

**Rule of the page** (principle II): every validation rule lives here. The page calls `loomora_placement_validate` to enable Generate nails and to show the refusal; it writes no rule of its own (contracts/ui-generate-nails.md).

## Types

```c
typedef struct loomora_placement loomora_placement;   /* opaque */

typedef struct {                  /* 16 bytes */
    double x;                     /* millimetres, frame convention (origin at the centre of the bounding box, X right, Y up) */
    double y;
} loomora_point;

typedef struct {
    const char *params_json;      /* UTF-8 JSON: the compute_nails block of data-model.md section 1, plus
                                     "min_distance_mm" and "nail_diameter_mm" of the chosen layout (section 2).
                                     NUL-terminated, at most 4096 bytes. */
    double width_mm;              /* frame bounding box, finite, > 0 */
    double height_mm;
    const loomora_point *outline; /* closed polygon: at least 3 points, the last one is not repeated */
    size_t outline_count;
    const loomora_point *exclusions;  /* all exclusion polygons, one after the other */
    const size_t *exclusion_counts;   /* vertex count of each exclusion polygon */
    size_t exclusion_total;           /* number of exclusion polygons (may be 0) */
    const uint8_t *gray;          /* adjusted picture, 8-bit luminance, row 0 at the top; NULL when the
                                     placement uses no picture (outline) */
    uint32_t gray_width;          /* at most 4096; 0 when gray is NULL */
    uint32_t gray_height;
} loomora_placement_input;
```

## Functions

### Check

```c
LOOMORA_API int32_t loomora_placement_check(const loomora_editor *e, const char *params_json,
                                            int32_t has_picture,
                                            char *field, size_t field_cap,
                                            char *message, size_t message_cap);
```

- Applies, without any computation, the rules of data-model.md sections 1 and 2 to `params_json` (`min_distance_mm` and `nail_diameter_mm` included), the picture rule with `has_picture` (1 when a picture is selected, 0 otherwise), and the name rule of FR-002 through the editor `e`: `computed_name` is not empty and no layout of the frame named by `frame` has that name. The layouts are read with `loomora_editor_items_json(e, LOOMORA_KIND_LAYOUT, …)`, which returns the JSON of every layout, with its `name` and `frame` members (spec 002, `layout.schema.json`); the first call gives the length. An empty name is refused without that read.
- `e` must not be NULL (`LOOMORA_ERR_INVALID`).
- Returns 0 when every rule passes. Otherwise returns `LOOMORA_ERR_INVALID_ITEM`, writes the JSON name of the first refused member into `field` (`"computed_name"`, `"image"`, `"min_distance_mm"`, or the name of the member that fails) and an English message into `message`. Both are NUL-terminated and truncated to their cap; either may be `NULL` when its cap is 0.
- The page calls it when the page opens and on each change of a control. It shows `message` beside the button on a refusal. It writes nothing to the project.
- `loomora_placement_check` stays a cheap check of the parameters and the name: it reads no geometry, so it does not see the outline, the exclusions, the raster or the mesh refusals. Those are checked by `loomora_placement_validate`, which enables Generate nails.

### Validate

```c
LOOMORA_API int32_t loomora_placement_validate(const loomora_editor *e, const loomora_placement_input *in,
                                               char *field, size_t field_cap,
                                               char *message, size_t message_cap);
```

- Checks the whole input of `loomora_placement_run` before its computation, and changes neither `e` nor `in`: the rules of Check (the parameters, the picture rule with the picture of `in`, the name rule through `e`), then the outline, exclusion and raster rules of Run, then for a mesh placement the cap of the adaptive grid on the requested spacing or, in the Delaunay mode, the checks of the refinement on the input the run builds. No placement runs and Triangle is not called.
- Returns 0 when every rule passes, and then writes nothing to `field` or `message`. Otherwise returns `LOOMORA_ERR_INVALID_ITEM` with the JSON name of the first refused member in `field` and `"<field>: <why>"` in `message`, both NUL-terminated and truncated to their cap (either may be `NULL` when its cap is 0).
- It refuses if and only if `loomora_placement_run` refuses before its computation, with the same field and message.
- `e`, `in`, `in->params_json` or `in->outline` `NULL`, or the NULL exclusion arrays that Run refuses the same way: `LOOMORA_ERR_INVALID`.

### Run

```c
LOOMORA_API int32_t loomora_placement_run(const loomora_editor *e,
                                          const loomora_placement_input *in,
                                          loomora_progress_fn progress, void *user,
                                          loomora_placement **out,
                                          char *field, size_t field_cap);
```

- Before any computation, validates `in`, `params_json` and the name through `e`, with the same rules as Check, plus the outline and the raster rules. `e` must not be NULL. Then computes the nails. Blocking; the UI calls it off its UI thread.
- Returns 0 and a handle in `*out`. On failure `*out` is `NULL`.
- Invalid parameters: returns `LOOMORA_ERR_INVALID_ITEM` and writes the JSON name of the first invalid member into `field` (for example `"density.percent"`, or `"computed_name"` for a name refused by the editor), NUL-terminated, truncated to `field_cap - 1`. `field` may be `NULL` when `field_cap` is 0.
- Missing picture for an image-based placement: `LOOMORA_ERR_INVALID_ITEM` with `field = "image"`.
- `progress` is called as described in research R10 (`done` = nails accepted, `total` = requested count). A non-zero return stops the run with `LOOMORA_ERR_CANCELLED`; no handle is returned.
- Out of memory: `LOOMORA_ERR_INTERNAL`.
- Not in the header: any clock, any random source. The seed comes from `params_json`.

### Read the result

```c
LOOMORA_API int64_t loomora_placement_count(const loomora_placement *p);
LOOMORA_API int64_t loomora_placement_read(const loomora_placement *p, loomora_nail *buf, size_t cap);
LOOMORA_API int64_t loomora_placement_report(const loomora_placement *p, char *buf, size_t cap);
LOOMORA_API void loomora_placement_free(loomora_placement *p);
```

- `count` returns the number of placed nails (0 or more); `read` writes up to `cap` records and returns the number written, or `LOOMORA_ERR_CAPACITY` (a negative code) when `cap` is smaller than the count.
- `report` writes the JSON report of data-model.md section 4 and returns its length, or `LOOMORA_ERR_CAPACITY` when it does not fit (the caller retries with the returned required size; the function returns the required length when `buf` is `NULL`).
- `free` accepts `NULL`.
- Records returned by `read`: `id` 1..N, `kind` 1, 2 or 3, `flags` 0, 2D fields zero, `axis` included (the reader's default for a 2D nail: (0, 0, 0)), positions quantised to 0.001 mm.

## Behaviour contract

| Case | Result |
|---|---|
| Same `params_json`, same geometry, same gray raster | identical records and report on every platform (research R4) |
| `low > high`, either detector | `LOOMORA_ERR_INVALID_ITEM`, `field = "edge.high_threshold"` |
| `count` 5 to 100000 | accepted; outside: `LOOMORA_ERR_INVALID_ITEM`, `field = "count"` |
| `min_distance_mm` 0 or below | `LOOMORA_ERR_INVALID_ITEM`, `field = "min_distance_mm"` (check and run) |
| `gray` NULL with `placement` edge, density or mesh | `LOOMORA_ERR_INVALID_ITEM`, `field = "image"` |
| `computed_name` empty, or used by a layout of the frame (check and run) | `LOOMORA_ERR_INVALID_ITEM`, `field = "computed_name"`; run computes nothing |
| `check`: `has_picture` 0 with `placement` edge, density or mesh | `LOOMORA_ERR_INVALID_ITEM`, `field = "image"` |
| `check`: every rule passes | 0; no output, no computation, the editor unchanged |
| `validate`: a refusal that `run` gives before its computation (outline, exclusions, raster, the grid cap, the Delaunay checks) | `LOOMORA_ERR_INVALID_ITEM` with the field and message of the run; 0 with no output when every rule passes |
| Cancel at any point | `LOOMORA_ERR_CANCELLED`, no handle, no partial output |
| `placed < requested` | success; `report.reason` says why (data-model.md section 4) |

## Errors used

| Code | Meaning here |
|---|---|
| 0 | success |
| `LOOMORA_ERR_INVALID` (-3) | null pointer where a buffer or the editor is required, or a non-UTF-8 `params_json` |
| `LOOMORA_ERR_INTERNAL` (-4) | out of memory |
| `LOOMORA_ERR_CAPACITY` (-2) | output buffer too small |
| `LOOMORA_ERR_INVALID_ITEM` (-21) | a parameter, polygon, raster or name is not valid; `field` names it |
| `LOOMORA_ERR_CANCELLED` (-19) | the progress callback asked to stop |

## Tests that pin this contract

- `core/tests/format/header_c89.c` and `header_cpp98.cpp` include the new header, with its seven functions.
- `core/tests/placement/test_c_api.cpp`: each row of the behaviour table; the `validate` rows (tag `[validate]`): a valid input gives 0 with no output, the outline, the 4096-cell grid cap on the requested spacing, the bow-tie in each mode, the NULL pointers, and the agreement with `run` on each refusal; buffer sizing (`read` with a short buffer, `report` with `buf = NULL`); the handle is `NULL` after a failure; `free(NULL)`; `check` on an editor with a layout named "Taken" refuses the name "Taken" and accepts a new name, with the editor's layouts unchanged; `check` with a NULL editor is refused; `run` with the name "Taken" is refused before any progress callback is called.
- `tools/check_std.py` stays green (no C++14 construct in the new sources).
