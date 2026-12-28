/* Loomora backend: public C API, path computation (spec 006).
   Included at the end of loomora.h, after loomora_project.h; do not include it first (it relies on
   LOOMORA_API and uint32_t defined there). Valid as C89 and C++98. LOOMORA_ABI_VERSION is unchanged:
   the functions are additive, and a caller checks loomora_path_api_version() before using them.
   Contract: docs/implementation/specs/006-path-computation/contracts/c-api-path.md. The GPU functions
   (spec 009) are documented at their declarations, at the end of this file. */
#ifndef LOOMORA_PATH_H
#define LOOMORA_PATH_H

#ifdef __cplusplus
extern "C" {
#endif

/* Version of the path computation API: 2. Never fails. */
LOOMORA_API uint32_t loomora_path_api_version(void);

/* Opaque handle of one computation (a job), freed with loomora_path_job_free. */
typedef struct loomora_path_job loomora_path_job;

/* Progress of a job: fixed layout, 48 bytes. */
typedef struct {
    uint32_t phase;        /* 0 prepare, 1 run, 2 finished, 3 stopped */
    uint32_t stop_reason;  /* 0 none, 1 line_limit, 2 length_limit, 3 error_threshold,
                              4 no_improvement, 5 user, 6 pattern_complete (a vector run only:
                              no pattern string and no joining string is left, 4 is never returned) */
    uint64_t lines;        /* segment records added */
    double   length_mm;    /* string used: tangents plus arcs */
    double   error_percent;/* 100 * sqrt(E / E0) */
    uint32_t level;        /* resolution level used: 0 standard, 1 high_quality, 2 low_memory */
    uint32_t canvas_w, canvas_h;
    uint32_t reserved;
} loomora_path_progress;

/* Refusal of a vector request (spec 010, "mode":"vector"). loomora_path_validate refuses it with
   LOOMORA_ERR_INVALID_ITEM and writes to msg the text
   {"status":"refused","code":"<token>","reason":"<text>"}, the shape of the Compute nails refusal. The
   code is one of the closed list: gpu_engine, not_solid_shapes, no_solid_shape, no_nail_in_shape,
   pattern_not_vector, parameter_out_of_range, too_many_decimals, foreign_member, unknown_token,
   step_below_string_diameter, nail_cap_exceeded, no_string_fits, parameter_mismatch,
   motif_of_other_pattern and start_nail_missing. The reason is the English text with its values
   filled in. A request that gives mode "vector" and is refused by a rule that no code covers (a
   missing item, for example) keeps the text "<field>: <reason>" of the photographic mode.
   loomora_path_job_create returns the same return code and has no message buffer. */

/* Estimate and validation (contracts/c-api-path.md). A request that names a String by "string"
   (spec 014, contracts/c-api.md section 1) takes its frame, layout, image, spools and compute
   parameters from the String: a member the request also gives must equal the String's, else the
   refusal names the member. */
LOOMORA_API int64_t loomora_path_canvas_bytes(const loomora_project *p, const char *request_json, int32_t level);
LOOMORA_API int32_t loomora_path_validate(const loomora_project *p, const char *request_json,
                                          uint64_t available_bytes, char *msg, size_t cap);

/* Job lifecycle (contracts/c-api-path.md). A creation with engine "gpu" caches the capability
   report of its adapter, so that loomora_path_validate then gives the reason of an engine refusal.
 */
LOOMORA_API int32_t loomora_path_job_create(const loomora_project *p, const char *request_json,
                                            const uint8_t *target_rgba, uint32_t target_w,
                                            uint32_t target_h, uint64_t available_bytes,
                                            loomora_path_job **job);
LOOMORA_API void loomora_path_job_free(loomora_path_job *job);
LOOMORA_API int32_t loomora_path_job_advance(loomora_path_job *job, uint32_t max_lines,
                                             loomora_progress_fn cb, void *user);

/* Progress, steps, preview, thumbnail, settings and result object (contracts/c-api-path.md).
   loomora_path_job_read_steps sets the reserved byte of each loomora_step to the kind of the step: 0 pattern,
   1 duplicated, 2 joining. It is 0 for every step of a photographic run. */
LOOMORA_API int32_t loomora_path_job_progress(const loomora_path_job *job, loomora_path_progress *out);
/* The number of nails of the job (spec 014, FR-025): the nails of the layout for fixed nails, the
   anchored nails placed for anchored nails once the placement step has ended, 0 before.
   LOOMORA_ERR_INVALID when job is NULL. Thread-safety: as loomora_path_job_progress. */
LOOMORA_API int64_t loomora_path_job_nail_count(const loomora_path_job *job);
LOOMORA_API int64_t loomora_path_job_step_count(const loomora_path_job *job);
LOOMORA_API int64_t loomora_path_job_read_steps(const loomora_path_job *job, uint64_t first,
                                                size_t count, loomora_step *out);
/* One piece of the string, in millimetres, in the frame of the support (the centre is the origin, X to the right, Y up):
   (ax, ay) is where the string leaves the effective circle of the first nail, (bx, by) where it reaches the second. */
typedef struct loomora_path_segment {
    double ax;
    double ay;
    double bx;
    double by;
} loomora_path_segment;
/* The string between each pair of consecutive steps, in step order. Returns the count: the steps less one, or 0 with fewer
   than two steps. out NULL gives the count only. LOOMORA_ERR_CAPACITY when cap is below the count. */
LOOMORA_API int64_t loomora_path_job_segments(const loomora_path_job *job, loomora_path_segment *out, size_t cap);
LOOMORA_API int64_t loomora_path_job_preview(const loomora_path_job *job, uint32_t max_side,
                                             uint8_t *rgba, size_t cap, uint32_t *w, uint32_t *h);
LOOMORA_API int64_t loomora_path_job_thumbnail_png(const loomora_path_job *job, uint8_t *buf,
                                                   size_t cap);
/* The drawing at the computation size: the canvas of the job at its resolution level (canvas_w by canvas_h pixels,
   1, 2 or 0.5 px per string), as a PNG. Size query with buf NULL, as loomora_path_job_thumbnail_png. */
LOOMORA_API int64_t loomora_path_job_canvas_png(const loomora_path_job *job, uint8_t *buf, size_t cap);
LOOMORA_API int64_t loomora_path_job_settings(const loomora_path_job *job, char *buf, size_t cap);
/* The result object. A request that names a String adds the member "string" (its snapshot). An
   anchored run adds the member "nails" (the placed nails, in the form of nails.json) and has no
   "layout" (contracts/c-api.md section 2). A job whose placement step placed fewer than 2 nails
   has no result: the refusal is written to msg, "string: image <name>: <n> anchored nails placed,
   at least 2 are needed". */
LOOMORA_API int64_t loomora_path_job_result_json(const loomora_path_job *job, const char *name,
                                                 const char *created_at, char *buf, size_t cap,
                                                 char *msg, size_t msg_cap);

/* GPU capability report (spec 009): a JSON object with the members usable, adapter, software, feature_level,
   dedicated_mb, budget_mb, max_buffer_mb and reason. Writes it into buf (cap bytes, NUL-terminated) and returns
   the byte length without the NUL, or LOOMORA_ERR_CAPACITY with the size needed (buf NULL gives the size). Never
   fails otherwise: an unusable GPU is a normal answer ("usable": false, with "reason"). The first call may take
   up to one second (device creation, shader compile): call it from a worker thread. Later calls return the cached
   report. refresh non-zero discards the cache first. May be called from any thread. */
LOOMORA_API int64_t loomora_path_gpu_info(int32_t refresh, char *buf, size_t cap);

/* Engine information of a job (spec 009): a JSON object with the members requested ("auto", "cpu" or "gpu"),
   used ("cpu" or "gpu"), adapter, reason, elapsed_ms and batches. Writes it into buf with the size rules of
   loomora_path_gpu_info. Returns LOOMORA_ERR_INVALID for a NULL job. Valid from creation. elapsed_ms grows with
   each advance call. */
LOOMORA_API int64_t loomora_path_job_engine(const loomora_path_job *job, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
