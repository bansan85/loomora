/* Loomora backend: public C API of the .loomora project format (valid as C89 and C++98).
   Included at the end of loomora.h; do not include it first. LOOMORA_ABI_VERSION stays 1: the
   functions below are additive, and a caller that needs them checks loomora_format_version.
   Contract: docs/implementation/specs/002-loomora-file-format/contracts/c-api-project.md.

   Conventions (as the rest of the C API): UTF-8 strings, caller-supplied buffers, negative
   LOOMORA_ERR_* codes, no C++ type and no exception across the boundary. Handles are opaque and
   expose no memory. */
#ifndef LOOMORA_PROJECT_H
#define LOOMORA_PROJECT_H

#ifdef __cplusplus
extern "C" {
#endif

/* Opaque handles. Created and destroyed by the library; a handle exposes no memory. */
typedef struct loomora_project loomora_project;
typedef struct loomora_editor loomora_editor;
typedef struct loomora_report loomora_report;

/* Item kinds; identifiers are uint32_t, unique within their kind. */
#define LOOMORA_KIND_FRAME 1
#define LOOMORA_KIND_LAYOUT 2
#define LOOMORA_KIND_IMAGE 3
#define LOOMORA_KIND_SPOOL 4
#define LOOMORA_KIND_RESULT 5
#define LOOMORA_KIND_STRING                                                                        \
    6 /* a String of compute.json (spec 014), only in dependents and reports */
#define LOOMORA_KIND_ANCHORED 7 /* an anchored nail set of an image (ADR 0048) */

/* Negative error codes of the project API (the codes -1 to -4 of loomora.h also apply). */
#define LOOMORA_ERR_IO -10                     /* read, write, flush, rename, disk full */
#define LOOMORA_ERR_NOT_A_PROJECT -11          /* not a ZIP archive, or mimetype missing or wrong */
#define LOOMORA_ERR_CORRUPT -12                /* container, checksum, schema or reference error */
#define LOOMORA_ERR_UNSUPPORTED_VERSION -13    /* major version above the library's */
#define LOOMORA_ERR_UNSUPPORTED_FEATURE -14    /* a required feature the library does not handle */
#define LOOMORA_ERR_BOMB -15                   /* decompression ratio above the guard */
#define LOOMORA_ERR_NO_MEMORY -16              /* allocation failed */
#define LOOMORA_ERR_READ_ONLY_PROJECT -17      /* edit of a light project */
#define LOOMORA_ERR_NOT_FOUND -18              /* unknown kind, identifier or entry */
#define LOOMORA_ERR_CANCELLED -19              /* the progress callback asked to stop */
#define LOOMORA_ERR_HAS_DEPENDENTS -20         /* the edit needs confirmation: dependents listed */
#define LOOMORA_ERR_INVALID_ITEM -21           /* the item does not satisfy the data model */
#define LOOMORA_ERR_TOO_LARGE_FOR_PLATFORM -22 /* an offset the platform cannot address */

/* Progress callback: called about every 4 MiB processed with the bytes done and the total
   (0 when unknown). A non-zero return cancels the operation with LOOMORA_ERR_CANCELLED and, for
   a save, leaves the previous file intact. */
typedef int32_t (*loomora_progress_fn)(void *user, uint64_t done, uint64_t total);

/* Output sink of a streaming save: receives the bytes in order. A non-zero return stops the save
   with LOOMORA_ERR_IO. */
typedef int32_t (*loomora_sink_fn)(void *user, const uint8_t *data, size_t len);

/* Selectors of loomora_format_limit (the warning thresholds and guards of the data model). */
#define LOOMORA_LIMIT_NAILS_PER_LAYOUT 1   /* warn above this many nails in a layout */
#define LOOMORA_LIMIT_STEPS_PER_RESULT 2   /* warn above this many steps in a result */
#define LOOMORA_LIMIT_TRIANGLES_PER_MESH 3 /* warn above this many triangles in a mesh */
#define LOOMORA_LIMIT_DECOMPRESSED_TOTAL 4 /* warn above this many decompressed bytes in all */
#define LOOMORA_LIMIT_ITEMS_PER_KIND 5     /* warn above this many items of one kind */
#define LOOMORA_LIMIT_BOMB_RATIO 6         /* rejected above this ratio (n : 1) after 1 MiB */
#define LOOMORA_LIMIT_THUMB_MAX_SIDE 7     /* thumbnail side in pixels */
#define LOOMORA_LIMIT_THUMB_MAX_BYTES 8    /* thumbnail size in bytes */
#define LOOMORA_LIMIT_JSON_DEPTH 9         /* nesting depth of a JSON entry */
#define LOOMORA_LIMIT_ENTRY_NAME_LENGTH 10 /* entry name length in bytes */

/* Format version this library writes and reads: *major = 1, *minor = 0 (either pointer may be
   NULL). Returns 1. Never fails: a caller checks it to learn that the project API exists. */
LOOMORA_API uint32_t loomora_format_version(int32_t *major, int32_t *minor);

/* Current value of the limit `which` (a LOOMORA_LIMIT_* selector), or 0 for an unknown selector. */
LOOMORA_API uint64_t loomora_format_limit(int32_t which);

/* Builds a lowercase canonical UUID version 4 ("xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx", y in
   8, 9, a, b) from 16 random bytes supplied by the caller (the library reads no random source):
   the version and variant bits are set in a copy. Writes 36 characters and a NUL into out[0..37).
   Returns 0, or LOOMORA_ERR_INVALID for a NULL pointer. */
LOOMORA_API int32_t loomora_uuid4_from_random(const uint8_t random16[16], char out[37]);

/* ---- reader: open, read, report, validate ---- */

/* Bulk data layouts: fixed sizes, no hidden padding. */
typedef struct {            /* 88 bytes, 8-byte aligned */
    uint32_t id;
    uint32_t kind;          /* 1 boundary, 2 exclusion_boundary, 3 interior */
    uint32_t flags;         /* bit 0: 3D fields valid, bit 1: has a label, bit 2: corner nail */
    uint32_t side;          /* 3D: 0 exterior, 1 interior */
    double x, y, z;
    double diameter, length;
    float axis[3];
    float face_u;
    float face_v;
    uint32_t face_triangle;
    uint32_t reserved0, reserved1;
} loomora_nail;

/* The corner bit of loomora_nail.flags: the nail sits on a sharp corner of a shape outline. A corner nail takes no
   part in the strings of a hatching motif. The outline keeps it. */
#define LOOMORA_NAIL_FLAG_CORNER 4

typedef struct {            /* 12 bytes */
    uint32_t nail;
    uint32_t spool_index;
    uint8_t rotation;       /* 0 CW, 1 CCW */
    uint8_t type;           /* 0 segment, 1 start, 2 end */
    uint8_t level;
    uint8_t reserved;       /* the kind of the step (name kept for the ABI): for a vector result 0 pattern,
                               1 duplicated, 2 joining. For a photographic result always 0. Read by
                               loomora_editor_add_result (above 2 is refused with LOOMORA_ERR_INVALID_ITEM),
                               set by loomora_result_read_steps */
} loomora_step;

#define LOOMORA_MESH_NORMALS 1 /* flags of loomora_mesh_info */
#define LOOMORA_MESH_UVS 2

typedef struct {            /* 24 bytes */
    uint64_t vertices;
    uint64_t triangles;
    uint32_t flags;
    uint32_t reserved;
} loomora_mesh_info;

/* Opens, validates (streaming) and returns the handle. Never writes, never creates a file. On
   success *report (if not NULL) holds the warnings; on failure *project is NULL and *report holds
   the errors (when the container could be read). The memory variant does not copy: the buffer
   must stay valid until loomora_project_close. The report is freed with loomora_report_free. */
LOOMORA_API int32_t loomora_project_open_path(const char *path, loomora_progress_fn cb, void *user,
                                              loomora_project **project, loomora_report **report);
LOOMORA_API int32_t loomora_project_open_memory(const uint8_t *data, size_t len,
                                                loomora_progress_fn cb, void *user,
                                                loomora_project **project, loomora_report **report);
LOOMORA_API void loomora_project_close(loomora_project *project);

/* Validation only (no handle kept); the same report. Returns 0 or the LOOMORA_ERR_* code. */
LOOMORA_API int32_t loomora_validate_path(const char *path, loomora_progress_fn cb, void *user,
                                          loomora_report **report);
LOOMORA_API int32_t loomora_validate_memory(const uint8_t *data, size_t len, loomora_progress_fn cb,
                                            void *user, loomora_report **report);

/* Variable-size results: the total length needed (>= 0) or a negative error; bytes are written
   only when cap is at least that length. No NUL is written. */
LOOMORA_API int64_t loomora_project_manifest(const loomora_project *p, uint8_t *buf, size_t cap);
LOOMORA_API int32_t loomora_project_is_light(const loomora_project *p); /* 1 light, 0 full */
LOOMORA_API int64_t loomora_project_count(const loomora_project *p, int32_t kind);
LOOMORA_API int64_t loomora_project_ids(const loomora_project *p, int32_t kind, uint32_t *ids,
                                        size_t cap);
LOOMORA_API int64_t loomora_project_item_json(const loomora_project *p, int32_t kind, uint32_t id,
                                              uint8_t *buf, size_t cap);
/* The anchored nail sets of the opened project as one JSON array, in ascending identifier order,
   each as {"id", "name", "image", "placement"} (ADR 0048). "placement" is the token of the set's
   rules in compute.json ("edge", "density", "mesh" or "motif"), or null when the set has no rules
   yet. "[]" when there is none. Variable-size result: the total length needed
   (2 or more), or a negative error: LOOMORA_ERR_INVALID for a NULL project, or for a NULL buf when
   cap holds the text. Bytes are written only when cap is at least that length. No NUL is written.
 */
LOOMORA_API int64_t loomora_project_anchored_json(const loomora_project *p, uint8_t *buf,
                                                  size_t cap);
LOOMORA_API int64_t loomora_project_entry_size(const loomora_project *p, const char *entry);
/* Range of any entry: returns the bytes written (fewer than cap at the end). */
LOOMORA_API int64_t loomora_project_read_entry(const loomora_project *p, const char *entry,
                                               uint64_t offset, uint8_t *buf, size_t cap);

LOOMORA_API int64_t loomora_layout_nail_count(const loomora_project *p, uint32_t layout);
LOOMORA_API int64_t loomora_layout_read_nails(const loomora_project *p, uint32_t layout,
                                              uint64_t first, size_t count, loomora_nail *out);
/* The nails of a result (spec 014, contracts/c-api.md section 5): its stored nails for an anchored
   run, else the nails of its layout. Same signatures and output as loomora_layout_nail_count and
   loomora_layout_read_nails. */
LOOMORA_API int64_t loomora_result_nail_count(const loomora_project *p, uint32_t result);
LOOMORA_API int64_t loomora_result_read_nails(const loomora_project *p, uint32_t result,
                                              uint64_t first, size_t count, loomora_nail *out);
LOOMORA_API int64_t loomora_layout_nail_label(const loomora_project *p, uint32_t layout,
                                              uint32_t nail_id, uint8_t *buf, size_t cap);
LOOMORA_API int64_t loomora_result_step_count(const loomora_project *p, uint32_t result);
LOOMORA_API int64_t loomora_result_read_steps(const loomora_project *p, uint32_t result,
                                              uint64_t first, size_t count, loomora_step *out);
LOOMORA_API int32_t loomora_frame_mesh_info(const loomora_project *p, uint32_t frame,
                                            loomora_mesh_info *info);
LOOMORA_API int64_t loomora_frame_read_vertices(const loomora_project *p, uint32_t frame,
                                                uint64_t first, size_t count, float *xyz);
LOOMORA_API int64_t loomora_frame_read_triangles(const loomora_project *p, uint32_t frame,
                                                 uint64_t first, size_t count, uint32_t *abc);
LOOMORA_API int64_t loomora_frame_read_normals(const loomora_project *p, uint32_t frame,
                                               uint64_t first, size_t count, float *xyz);
LOOMORA_API int64_t loomora_frame_read_uvs(const loomora_project *p, uint32_t frame, uint64_t first,
                                           size_t count, float *uv); /* 0 written when none */

/* Report: severity 1 warning, 2 error; item_kind 0 none/project or LOOMORA_KIND_*; item_id 0 when
   none; text field 1 code, 2 entry path, 3 message (UTF-8, English). */
LOOMORA_API int64_t loomora_report_count(const loomora_report *r);
LOOMORA_API int64_t loomora_report_error_count(const loomora_report *r);
LOOMORA_API int32_t loomora_report_issue(const loomora_report *r, size_t index, int32_t *severity,
                                         int32_t *item_kind, uint32_t *item_id);
LOOMORA_API int64_t loomora_report_text(const loomora_report *r, size_t index, int32_t field,
                                        uint8_t *buf, size_t cap);
LOOMORA_API void loomora_report_free(loomora_report *r);

/* ---- end of reader block ---- */

/* ---- editor: create and save ---- */

/* Save options (bit mask). */
#define LOOMORA_SAVE_STORE_ALL 1 /* store every entry uncompressed */

/* Creates an empty full project. `project_id_random16` are 16 random bytes supplied by the caller
   (turned into a UUID v4 as loomora_uuid4_from_random does); `title` is UTF-8 (up to 1,024 bytes);
   `created_at` is "YYYY-MM-DDTHH:MM:SSZ". The library reads no clock and no random source.
   On success *editor is a handle to free with loomora_editor_close. */
LOOMORA_API int32_t loomora_editor_create(const uint8_t project_id_random16[16], const char *title,
                                          const char *created_at, loomora_editor **editor);
LOOMORA_API void loomora_editor_close(loomora_editor *e);

/* Items are passed as UTF-8 JSON following the schemas; the identifier is allocated by the editor and
   returned in *id (it may be NULL); the "id" field of the JSON, if present, is ignored. A failed call
   changes nothing. Errors: LOOMORA_ERR_INVALID (null pointer), LOOMORA_ERR_INVALID_ITEM (the item does
   not satisfy the data model), LOOMORA_ERR_NOT_FOUND (unknown frame, layout or nail). */
LOOMORA_API int32_t loomora_editor_add_spool(loomora_editor *e, const char *json, uint32_t *id);
/* 2D frames only for now ("kind":"2d"): a 3D frame is refused with LOOMORA_ERR_INVALID_ITEM. */
LOOMORA_API int32_t loomora_editor_add_frame(loomora_editor *e, const char *json, uint32_t *id);
/* `json` holds the "name" and optionally "x_mm" and "y_mm" (the offset of the layout, 0 by
   default); "frame" and "nail_count" come from the arguments. The "label" bit of loomora_nail.flags
   is ignored: labels are set with loomora_editor_layout_set_label. A layout may be added to a frame
   that a String uses with an anchored set: that String keeps its set. */
LOOMORA_API int32_t loomora_editor_add_layout(loomora_editor *e, uint32_t frame, const char *json,
                                              const loomora_nail *nails, size_t count, uint32_t *id);
LOOMORA_API int32_t loomora_editor_layout_set_label(loomora_editor *e, uint32_t layout, uint32_t nail_id,
                                                    const char *label_or_null); /* NULL removes it */
/* The offset of a layout on its support, in mm from the centre of the support: x_mm to the right, y_mm up. The
   nails of the layout are not moved. Both values must be finite; otherwise LOOMORA_ERR_INVALID_ITEM (the offset
   is unchanged). Returns 0, LOOMORA_ERR_NOT_FOUND for an unknown layout, or LOOMORA_ERR_INVALID for a NULL editor.
   A layout is read back with loomora_project_item_json (the members x_mm and y_mm). */
LOOMORA_API int32_t loomora_editor_layout_set_offset(loomora_editor *e, uint32_t layout, double x_mm, double y_mm);
/* The width of an image in centimetres, the width_cm member: the size of the image on the support, used for
   the display of the image and the preview of its nails only (no placement reads it). The value must be
   finite, above 0 and at most 1000; otherwise LOOMORA_ERR_INVALID_ITEM (the width is unchanged). Returns 0,
   LOOMORA_ERR_NOT_FOUND for an unknown image, or LOOMORA_ERR_INVALID for a NULL editor. No result changes.
   replace_item with a JSON that omits width_cm keeps the stored width. Read back with loomora_project_item_json. */
LOOMORA_API int32_t loomora_editor_image_set_width_cm(loomora_editor *e, uint32_t image, double width_cm);
/* `json` holds name, color_mode, shape, width_px, height_px, and optionally width_cm; the images are PNG, JPEG or WebP
   bytes whose metadata is stripped: `source` is required, `target_png` optional (NULL, 0), `thumb_png`
   required (PNG within 256 x 256 px and 64 KiB). */
LOOMORA_API int32_t loomora_editor_add_image(loomora_editor *e, const char *json,
                                             const uint8_t *source, size_t source_len,
                                             const uint8_t *target_png, size_t target_len,
                                             const uint8_t *thumb_png, size_t thumb_len, uint32_t *id);
/* `json` holds name, created_at, frame, images, spools (the selection), exactly one of layout (the
   layout the run used) and nails (an array in the form of a layout nails.json, stored as
   results/<id>/nails.json for an anchored run), and optionally string (the snapshot of the String
   the run named) and levels. A result with both or neither of layout and nails is refused with
   LOOMORA_ERR_INVALID_ITEM. "steps" comes from step_count. `settings_json_or_null` is a JSON object
   or NULL. */
LOOMORA_API int32_t loomora_editor_add_result(loomora_editor *e, const char *json,
                                              const loomora_step *steps, size_t step_count,
                                              const uint8_t *thumb_png, size_t thumb_len,
                                              const char *settings_json_or_null, uint32_t *id);
/* An anchored nail set of an image (ADR 0048). `json` is a JSON object holding "name". An "id"
   member is ignored, and any other member is refused with LOOMORA_ERR_INVALID_ITEM, "image"
   included: the image is the argument. The identifier is returned in *id (it may be NULL). It is
   next_anchored_id of compute.json (1 when there is none), and the editor stores the next one back
   there. The rules of the set are not set by this call: loomora_editor_set_compute holds them.
   Errors: LOOMORA_ERR_INVALID (a NULL pointer), LOOMORA_ERR_NOT_FOUND (unknown image),
   LOOMORA_ERR_INVALID_ITEM (an empty name, a name over 256 bytes, or a name another set of the
   image has). A failed call changes nothing. A set is removed with loomora_editor_remove_item and
   LOOMORA_KIND_ANCHORED. */
LOOMORA_API int32_t loomora_editor_add_anchored(loomora_editor *e, uint32_t image, const char *json,
                                                uint32_t *id);
/* Renames an anchored set. `name` is the new name as NUL-terminated UTF-8 text (not JSON). Returns
   0 on success. LOOMORA_ERR_INVALID for a NULL pointer or a name that is not valid UTF-8,
   LOOMORA_ERR_NOT_FOUND for an unknown set, LOOMORA_ERR_INVALID_ITEM for an empty name, a name over
   256 bytes or a name another set of the image has. A refused call leaves the name unchanged. */
LOOMORA_API int32_t loomora_editor_anchored_rename(loomora_editor *e, uint32_t set,
                                                   const char *name);
LOOMORA_API int32_t loomora_editor_set_title(loomora_editor *e, const char *title);

/* Sets the export settings of the project (manifest.json "export"). `json` is one JSON object
   holding the members the export pages keep, each optional: safety_margin_percent (number, 0 to
   100), feed_rate (number, above 0, at most 100000), transfer {profile "full" or "light", results
   "all" or "selected", checked (array of result identifiers)}, template {paper "A4" or "A3", output
   "pdf" or "printer", printer (string, may be ""), margin_mm (number, 0 to 50), overlap_mm (number,
   0 or more)}, nail_file {format "csv", "json", "dxf", "svg" or "gcode", feed_rate (number, above
   0, at most 100000)}, nail_plan {paper "A4" or "A3"}. The object replaces the whole export
   settings: a member it leaves out is removed from the project, and "{}" removes them all. Returns
   0. LOOMORA_ERR_INVALID for a NULL argument; LOOMORA_ERR_INVALID_ITEM when the text is not a JSON
   object, a member has the wrong type, a token is unknown, a number is out of range, a checked
   identifier repeats or is not a result of the project. A refused call changes nothing. Read back
   with loomora_editor_export_json and, after a save, with loomora_project_manifest. */
LOOMORA_API int32_t loomora_editor_set_export(loomora_editor *e, const char *json);
/* Writes the export settings as one JSON object, in the form loomora_editor_set_export takes ("{}"
   when none). The length of the text is returned (>= 2); the bytes are written only when cap is at
   least that length, so a call with a NULL buf and cap 0 gives the length needed.
   LOOMORA_ERR_INVALID for a NULL editor, or a NULL buf with a sufficient cap. No NUL is written. */
LOOMORA_API int64_t loomora_editor_export_json(const loomora_editor *e, uint8_t *buf, size_t cap);

/* Replaces the workshop bookmarks of result `result` by the steps of `json`, a JSON array with one
   object per bookmark: {"step": n}, n the 1-based step kept (from 1 to the steps of the result), at
   most 256 bookmarks and no step twice. "[]" removes them all. The result, its sequence and its
   nails do not change. Read back with loomora_project_item_json (the member bookmarks of the
   result). Returns 0. LOOMORA_ERR_INVALID for a NULL argument; LOOMORA_ERR_NOT_FOUND for an unknown
   result; LOOMORA_ERR_INVALID_ITEM when the text is not a JSON array of objects with an integer
   step, or a bookmark is out of range, repeated, or there are more than 256. A refused call changes
   nothing. */
LOOMORA_API int32_t loomora_editor_set_result_bookmarks(loomora_editor *e, uint32_t result,
                                                        const char *json);

/* Validates the staged project, writes a new archive and replaces `path` atomically: after any
   failure, including LOOMORA_ERR_CANCELLED from the progress callback, the previous file is intact
   and no temporary file is left. `modified_at` is the caller's time. `options`: LOOMORA_SAVE_*.
   `report` (may be NULL) receives a report to free with loomora_report_free: the warnings after a
   success, the cause after a failure. */
LOOMORA_API int32_t loomora_editor_save_path(loomora_editor *e, const char *path, const char *modified_at,
                                             uint32_t options, loomora_progress_fn cb, void *user,
                                             loomora_report **report);
/* The archive is handed to `sink` in order, once complete (a non-zero return stops with LOOMORA_ERR_IO). */
LOOMORA_API int32_t loomora_editor_save_stream(loomora_editor *e, const char *modified_at, uint32_t options,
                                               loomora_sink_fn sink, void *user, loomora_report **report);

/* ---- end of editor: create and save ---- */

/* ---- editor: 3D, edit, dependents ---- */

/* Operations of loomora_editor_dependents. */
#define LOOMORA_OP_REMOVE 1 /* the removal of the item */
#define LOOMORA_OP_CHANGE 2 /* a change of a field results depend on (data-model.md, "Which changes count") */

/* Opens a project for edit: the file is opened and validated as loomora_project_open_path does (*report
   gets the warnings, or the errors on failure), and stays open: items that are not touched are copied
   into the next save as their compressed bytes, so their SHA-256 does not change. A light project is
   refused with LOOMORA_ERR_READ_ONLY_PROJECT ("This project is a light copy and cannot be edited"). Entries
   this version does not define are kept. The handle is freed with loomora_editor_close. */
LOOMORA_API int32_t loomora_editor_open_path(const char *path, loomora_progress_fn cb, void *user,
                                             loomora_editor **editor, loomora_report **report);

/* 3D frames are added with loomora_editor_add_frame ("kind":"3d", "dimensions" with "depth_mm", a "body" of
   solid, shell or guide, a "surface" of mesh, primitive, extrusion, revolution or csg, optionally a "mesh"
   object with watertight, manifold, source and construction). On a 3D frame the nails of add_layout and
   replace_layout_nails must have bit 0 of loomora_nail.flags set and carry z, axis, length, side and the face.
   The first mesh of a frame that has none: info gives the counts and the flags (LOOMORA_MESH_NORMALS /
   LOOMORA_MESH_UVS), xyz 3 floats per vertex, abc 3 indices per triangle, normals 3 floats per vertex
   (required with the flag), uvs 2 floats per vertex (required with the flag). Afterwards use
   loomora_editor_replace_frame_mesh. A frame whose surface is "mesh" must have its mesh before a save. */
LOOMORA_API int32_t loomora_editor_frame_set_mesh(loomora_editor *e, uint32_t frame, const loomora_mesh_info *info,
                                                  const float *xyz, const uint32_t *abc,
                                                  const float *normals_or_null, const float *uvs_or_null);
/* The copy of the imported mesh file (full only): `name` gives the extension of mesh-source.<ext>; NULL data
   removes it. The frame must have a mesh. Never has dependents. */
LOOMORA_API int32_t loomora_editor_frame_set_attached_source(loomora_editor *e, uint32_t frame, const char *name,
                                                             const uint8_t *data, size_t len);

/* A third-party extension entry of the archive: `name` is "x-<namespace>/<path>" (for example "x-acme/notes.txt"), a
   valid archive entry name; anything else is refused with LOOMORA_ERR_INVALID, and so is the reserved namespace
   "x-loomora/" (ADR 0029: compute.json is set with loomora_editor_set_compute). Sets the entry (replacing one
   of the same name, including one kept from the opened file), or removes it when data is NULL (len must be
   0; removing an absent entry is not an error). The entry is kept and copied by every save and by a full
   export, and dropped from a light export. Never has dependents: no result is removed. */
LOOMORA_API int32_t loomora_editor_set_extension(loomora_editor *e, const char *name, const uint8_t *data,
                                                 size_t len);

/* The compute parameters of the project, the official entry compute.json at the root of the archive
   (ADR 0029; the content and its rules are those of loomora_jobs_validate). `data` is UTF-8 JSON
   text that must be well-formed JSON (an empty text is not): anything else is refused with
   LOOMORA_ERR_INVALID. The caller validates the content with loomora_jobs_validate first. Sets the
   entry (replacing one kept from the opened file), or removes it when data is NULL (len must be 0;
   removing an absent entry is not an error). A project without the entry has no compute parameters
   (the page defaults apply). The entry is kept and copied by every save and by a light or a full
   export. Never has dependents: no result is removed. compute.json holds the rules of the anchored
   sets (the object anchored.<set>, each with its "image") and next_anchored_id (ADR 0048). A saved
   next_anchored_id is never lowered, and the entry is not removed while it holds one (both
   LOOMORA_ERR_INVALID_ITEM). */
LOOMORA_API int32_t loomora_editor_set_compute(loomora_editor *e, const uint8_t *data, size_t len);

/* Validates and normalises the text of compute.json (the compute parameters; ADR 0025, spec 014)
   against the items of `e` (read only: nothing is staged, use loomora_editor_set_compute to store
   the result). `json` is a NUL-terminated UTF-8 JSON object. Variable-size result: returns the
   length of the normalised JSON (compact, members in their input order, unknown members kept, the
   defaults of the page added, the rotation of an image normalised to [0, 360)) and writes it to buf
   only when cap is at least that length (no NUL is written), or returns a negative LOOMORA_ERR_*.
   An id of a layouts or images entry that names no item of `e` is pruned: the entry is removed, and
   a spool of the spools of a String that names no spool is removed from its array (the others keep
   their order). Each pruning is a warning of *report (code "jobs.pruned", with the item kind and
   id), and the pruning is done by this call, not when the entry is stored. A String is never
   pruned: a String that names a missing frame, layout or image, or that has no nail source, is kept
   with the warning "jobs.string_incomplete". Nothing is clamped or repaired: a syntax error, a
   value that is not finite, of the wrong type, out of range or not in a closed list, a missing
   required member, a placement that does not match its object, or a start nail on a String with
   anchored nails is refused with LOOMORA_ERR_INVALID_ITEM, and the message of the error issue of
   *report names the field (for example "strings.1.compute.resolution"). The name of a String (field
   strings.<id>.name) is required, has at most 256 characters, counted in Unicode code points, and
   is valid UTF-8. Two Strings of `json` with the same name are refused with
   LOOMORA_ERR_INVALID_ITEM, the code "string.duplicate_name" and the reason "a String of the
   project already has this name". A String that names both a layout and an anchored set is refused,
   code "string.nail_source_conflict" (ADR 0048 point 6). A String with an anchored set is accepted
   on a frame that has fixed nails. A String on a solid shape image that names no anchored set is
   refused, code "string.solid_needs_anchored". A fill that the image type does not allow is
   refused, code "jobs.fill_not_allowed". Only `json` is compared: the caller passes the whole
   compute.json of the project, and a name used in another project file is accepted. A NULL json
   or e, or a NULL buf with a sufficient cap, is LOOMORA_ERR_INVALID. *report (if not NULL) is set
   on success and on a refusal. Free it with
   loomora_report_free. */
LOOMORA_API int64_t loomora_jobs_validate(const char *json, const loomora_editor *e, uint8_t *buf, size_t cap,
                                          loomora_report **report);
/* The nail sources of the project for the dropdowns and the edits of the UI (spec 014, FR-007,
   FR-014a, FR-020). compute_json: the compute.json text the UI holds (NUL-terminated). e: the
   editor (frames, layouts, images). Writes a compact UTF-8 JSON object to buf when cap is large
   enough, and returns its length in bytes, or a negative LOOMORA_ERR_* (LOOMORA_ERR_INVALID_ITEM
   when compute_json is not a JSON object, LOOMORA_ERR_INVALID for a NULL pointer). Pure: changes
   nothing. The object has "frames", where each frame id maps to "fixed" (whether it has a layout)
   and "blocked_by" (the Strings that use one of the anchored sets of an image on it), and "images",
   where each image id maps to "anchored" (whether it has a set), "blocked_by" (the Strings that use
   one of its sets) and "sets" (its anchored sets in ascending id order, each {"id", "blocked_by"}).
   The sets are read from the anchored.<set> objects of compute.json (ADR 0048 point 3). Each
   "blocked_by" entry is {"string": <id>, "name": <name>}, in ascending id order. Thread-safety: as
   loomora_jobs_validate. */
LOOMORA_API int64_t loomora_jobs_nail_sources(const char *compute_json, const loomora_editor *e,
                                              uint8_t *buf, size_t cap);
/* The default maximum length and line count of a String (spec 014, FR-024). string_json: the String
   object of compute.json (its members frame, layout and spools), NUL-terminated, saved or not. e:
   the editor (frames, layouts and their nails, spools). Writes the compact UTF-8 JSON
   {"max_length_m": <number or null>, "line_count": <integer or null>} to buf when cap is large
   enough, and returns its length in bytes, or a negative LOOMORA_ERR_* (LOOMORA_ERR_INVALID_ITEM
   when string_json is not a JSON object). max_length_m is the available length of the first spool
   of the String, in metres. line_count is that length over the smaller side of the nails of the
   layout that the String names, or else over the smaller side of the outline of its support,
   rounded half away from zero, at least 1 and at most 100000. Each is null when its value cannot be
   computed: no spool length, or a missing support or layout, or a side of 0. Thread-safety: as
   loomora_jobs_validate. */
LOOMORA_API int64_t loomora_jobs_string_defaults(const char *string_json, const loomora_editor *e,
                                                 uint8_t *buf, size_t cap);
/* Sets images.<image>.adjustments.type of the compute.json text to `type` (spec 014 FR-016),
   creating the image record when absent. Each anchored set of `image` (the anchored.<set> objects
   whose "image" is `image`, ADR 0048 point 10) whose placement is not allowed for `type` becomes
   "edge". Its "edge" object is kept, or, when the set has none, the Edge defaults of the core are
   added: the object {"detector": "canny", "low_threshold": 50, "high_threshold": 150}. The other
   fill objects, max_nails, seed, min_distance_mm and nail_diameter_mm are kept. The sets of other
   images are not changed. *report
   (if not NULL) is set on every return. It holds one warning "jobs.fill_reset" per reset set, with
   the message "anchored.<set>.placement: <previous> is not allowed for <type>: <reason>", where
   <set> is the identifier of the set. Writes the new compact text to buf when cap is large enough,
   and returns its length, or a negative LOOMORA_ERR_* (LOOMORA_ERR_INVALID_ITEM when compute_json
   is not a JSON object or `type` is not an image type). The anchored sets are items of the project,
   not of compute_json, so this call does not refuse a String on a solid shape image with no
   anchored set: loomora_jobs_validate does. The caller validates the text with
   loomora_jobs_validate before storing it. Free *report with loomora_report_free. */
LOOMORA_API int64_t loomora_jobs_set_image_type(const char *compute_json, uint32_t image,
                                                const char *type, uint8_t *buf, size_t cap,
                                                loomora_report **report);

/* Replace = same identifier, new content. A change of a field results depend on (the "Which changes count"
   table of the data model) removes the dependent results, in the same call, only when confirm_dependents is
   non-zero; otherwise LOOMORA_ERR_HAS_DEPENDENTS and nothing changes (loomora_editor_dependents lists them).
   A change of any other field removes nothing. replace_item refuses with LOOMORA_ERR_INVALID_ITEM a change of
   the frame of a layout, of the frame, layout, images or spools of a result, or of the kind of a frame
   (issue code "edit.immutable"); the only change of a result is its name. replace_item of an image changes
   its JSON part only. */
LOOMORA_API int32_t loomora_editor_replace_item(loomora_editor *e, int32_t kind, uint32_t id, const char *json,
                                                int32_t confirm_dependents);
/* Keeps the labels of the nails whose identifier remains. */
LOOMORA_API int32_t loomora_editor_replace_layout_nails(loomora_editor *e, uint32_t layout,
                                                        const loomora_nail *nails, size_t count,
                                                        int32_t confirm_dependents);
LOOMORA_API int32_t loomora_editor_replace_frame_mesh(loomora_editor *e, uint32_t frame,
                                                      const loomora_mesh_info *info, const float *xyz,
                                                      const uint32_t *abc, const float *normals_or_null,
                                                      const float *uvs_or_null, int32_t confirm_dependents);
/* `json` as for add_image; an image that is NULL (0 bytes) is kept as it is. */
LOOMORA_API int32_t loomora_editor_replace_image(loomora_editor *e, uint32_t image, const char *json,
                                                 const uint8_t *source, size_t source_len,
                                                 const uint8_t *target_png, size_t target_len,
                                                 const uint8_t *thumb_png, size_t thumb_len,
                                                 int32_t confirm_dependents);
/* The thumbnail of an image or of a result (kind LOOMORA_KIND_IMAGE or LOOMORA_KIND_RESULT): never has dependents. */
LOOMORA_API int32_t loomora_editor_replace_thumbnail(loomora_editor *e, int32_t kind, uint32_t id,
                                                     const uint8_t *png, size_t len);
/* Removes an item and what depends on it, after the confirmation of confirm_dependents (spec 014,
   FR-044). A frame: its layouts, the Strings that use it and the results computed on it. A layout:
   the Strings that name it and the results computed with it. An image: its anchored sets, the
   Strings that use the image or one of its sets, and the results computed with it. An anchored set
   (LOOMORA_KIND_ANCHORED): the Strings that name it. A spool: the results that use it. A result:
   nothing else. The Strings are removed from compute.json in the same call. Without
   confirm_dependents, a removal that has dependents is refused with LOOMORA_ERR_HAS_DEPENDENTS and
   nothing changes (loomora_editor_dependents lists them). An identifier removed is never reused. */
LOOMORA_API int32_t loomora_editor_remove_item(loomora_editor *e, int32_t kind, uint32_t id,
                                               int32_t confirm_dependents);
/* loomora_editor_remove_item with a report of the failure (spec 011, FR-016). The removal, its
   cascade to the Strings and its codes are those of loomora_editor_remove_item. A removal that has
   dependents and no confirm_dependents is refused with LOOMORA_ERR_HAS_DEPENDENTS, and nothing
   changes. Any other failure holds its cause as an error issue with code "edit.remove_failed",
   except an out-of-memory failure, which may leave the report empty. A successful call leaves the
   report empty. A NULL e gives LOOMORA_ERR_INVALID. report may be NULL. Otherwise *report is set on
   every return to a report that loomora_report_free frees, or to NULL when the report cannot be
   allocated (the code is still returned). */
LOOMORA_API int32_t loomora_editor_remove_item_report(loomora_editor *e, int32_t kind, uint32_t id,
                                                      int32_t confirm_dependents, loomora_report **report);
/* What `operation` on an item would remove: pairs (kind, id) of layouts, then Strings
   (LOOMORA_KIND_STRING), then results, written to pairs[0 .. 2n) only when cap_pairs >= n. Returns
   n, or a negative error (LOOMORA_ERR_NOT_FOUND for an unknown item, LOOMORA_ERR_INVALID for an
   unknown operation). */
LOOMORA_API int64_t loomora_editor_dependents(const loomora_editor *e, int32_t kind, uint32_t id,
                                              int32_t operation, uint32_t *pairs, size_t cap_pairs);
/* The display order of a kind: `ids` is a permutation of the identifiers of the kind. */
LOOMORA_API int32_t loomora_editor_set_order(loomora_editor *e, int32_t kind, const uint32_t *ids, size_t n);
/* All the items of a kind as one JSON array. LOOMORA_KIND_FRAME to LOOMORA_KIND_RESULT list their
   items in display order, each as the per-item JSON of loomora_project_item_json (an item kept from
   the opened file keeps its old bytes). LOOMORA_KIND_ANCHORED lists the anchored sets in ascending
   identifier order, each as {"id", "name", "image"} (ADR 0048). The sets have no display order, so
   loomora_editor_set_order refuses them. A String is not an item. Variable-size result: the total
   length needed (>= 2, "[]" when there is no item) or a negative error (LOOMORA_ERR_INVALID for a
   NULL editor or a NULL buf with a sufficient cap, LOOMORA_ERR_NOT_FOUND for an unknown kind or for
   LOOMORA_KIND_STRING); bytes are written only when cap is at least that length. No NUL is written.
 */
LOOMORA_API int64_t loomora_editor_items_json(const loomora_editor *e, int32_t kind, uint8_t *buf,
                                              size_t cap);

/* ---- end of editor: 3D, edit, dependents ---- */

/* ---- export: light and subset ---- */

#define LOOMORA_PROFILE_FULL 1  /* everything, editable */
#define LOOMORA_PROFILE_LIGHT 2 /* no source or processed images, settings, mesh source, construction or UVs; not editable */

/* Writes a copy of an open project with the given profile and, when n_results is not 0, only the results of
   result_ids (the file then holds exactly the frames, layouts, images and spools they use; the project
   identifier is kept; counts, next_id and order describe the file; the display order is that of the
   source, whatever the order of result_ids). n_results == 0 exports every item. modified_at is the caller's
   time (ISO 8601 UTC). options: bit 0 = store every entry uncompressed. Entries that stay unchanged are
   copied as their compressed bytes (their SHA-256 does not change); entries this version does not define are
   kept in a full export only. The path variant replaces the file atomically like a save. A full export from
   a light project returns LOOMORA_ERR_READ_ONLY_PROJECT; an unknown result is LOOMORA_ERR_NOT_FOUND, a
   profile that is neither constant LOOMORA_ERR_INVALID. *report (if not NULL) holds the warnings, or the
   cause of a failure; it is freed with loomora_report_free. */
LOOMORA_API int32_t loomora_project_export_path(const loomora_project *p, const char *path, int32_t profile,
                                                const uint32_t *result_ids, size_t n_results,
                                                const char *modified_at, uint32_t options,
                                                loomora_progress_fn cb, void *user, loomora_report **report);
/* The same into a caller's sink: the archive is built in memory and handed over, in order, once complete. */
LOOMORA_API int32_t loomora_project_export_stream(const loomora_project *p, int32_t profile,
                                                  const uint32_t *result_ids, size_t n_results,
                                                  const char *modified_at, uint32_t options,
                                                  loomora_sink_fn sink, void *user, loomora_report **report);

/* ---- end of export: light and subset ---- */

#ifdef __cplusplus
}
#endif

#endif
