/* Loomora backend: public C API, workshop of the functional UI (spec 004, T068 and T072): the description of the
   steps of a stored sequence in four winding conventions, the unweaving search, and the progress store of a result.
   Included at the end of loomora.h, after loomora_project.h (it relies on LOOMORA_API and on the LOOMORA_ERR_* codes
   defined there); do not include it first. Valid as C89 and C++98. */
#ifndef LOOMORA_WORKSHOP_H
#define LOOMORA_WORKSHOP_H

#ifdef __cplusplus
extern "C" {
#endif

/* Winding conventions of loomora_workshop_describe. */
#define LOOMORA_WINDING_RELATIVE 0      /* "relative to travel": go around on the left / right */
#define LOOMORA_WINDING_DIAL 1          /* "dial": the clock position of the pass */
#define LOOMORA_WINDING_TECHNICAL_CW 2  /* "technical": the stored names CW / CCW */
#define LOOMORA_WINDING_TECHNICAL_CCW 3 /* "technical": the same rotation read from the back of the nail */

/* Size of the field loomora_progress.bookmarks, which no progress record uses (ABI only). */
#define LOOMORA_PROGRESS_MAX_BOOKMARKS 256

/* Unweaving: several steps match the nails given; answer another nail or the direction of the move. */
#define LOOMORA_ERR_AMBIGUOUS -23

/* Opaque: an open reader over one stored result. It keeps a copy of the sequence and of the nails of its layout,
   so it does not depend on the project handle after the open. */
typedef struct loomora_workshop loomora_workshop;

/* One step described. next_nail is 0 at the last step; line_len is the byte length of the line of the step. */
typedef struct loomora_workshop_step {
    uint64_t step;      /* 1-based step described */
    uint64_t steps;     /* steps of the result */
    uint32_t nail;      /* nail of the step */
    uint32_t next_nail; /* nail of the next step, 0 at the last step */
    uint32_t spool_index;
    uint8_t rotation;   /* stored rotation: 0 CW, 1 CCW */
    size_t line_len;    /* bytes of the line (no terminator), set on every call that gets past the arguments */
} loomora_workshop_step;

/* One progress record: the step reached and the time it was saved. The bookmark fields are unused:
   a loaded record has them at 0, and a save refuses a bookmark_count other than 0. */
typedef struct loomora_progress {
    uint64_t step;
    uint32_t bookmark_count;
    uint64_t bookmarks[LOOMORA_PROGRESS_MAX_BOOKMARKS];
    char updated_at[40]; /* output of loomora_progress_load: the updated_at the progress was saved with */
} loomora_progress;

/* Opens the result for the workshop (a copy of its steps and of the nails of its layout). Returns 0 and *ws, or
   LOOMORA_ERR_NOT_FOUND (unknown result), LOOMORA_ERR_CORRUPT (the layout of the result is missing), LOOMORA_ERR_INVALID
   (NULL argument) or LOOMORA_ERR_NO_MEMORY. On failure *ws is NULL. Free it with loomora_workshop_close. */
LOOMORA_API int32_t loomora_workshop_open(const loomora_project *p, uint32_t result, loomora_workshop **ws);
/* NULL is accepted. */
LOOMORA_API void loomora_workshop_close(loomora_workshop *ws);

/* Describes step `step` (1-based) of the result in the convention `convention` (LOOMORA_WINDING_*). Fills *out; the
   line of the step is written to line[0..cap) (no NUL) when cap is at least out->line_len. Length query: call with
   line NULL and cap 0, then read out->line_len. Returns 0, LOOMORA_ERR_CAPACITY (out is filled, line is not written),
   LOOMORA_ERR_INVALID (NULL argument, unknown convention, or step outside 1 to steps) or LOOMORA_ERR_CORRUPT (a nail
   of the sequence is not in the layout). */
LOOMORA_API int32_t loomora_workshop_describe(const loomora_workshop *ws, uint64_t step, int32_t convention,
                                              loomora_workshop_step *out, char *line, size_t cap);

/* Unweaving (requirements section 10.3): the nails the user undid, last touched first, are searched in the last 20
   steps up to current_step (1-based): nails[0] is the nail of current_step, nails[j] the nail of the step j steps
   before it. Returns 0 and *found = the step, when exactly one step matches. Returns LOOMORA_ERR_NOT_FOUND when none
   matches and LOOMORA_ERR_AMBIGUOUS when several do; *found is then left unchanged. Returns LOOMORA_ERR_INVALID for a
   NULL argument, count 0 or current_step outside 1 to steps. */
LOOMORA_API int32_t loomora_workshop_unweave(const loomora_workshop *ws, uint64_t current_step, const uint32_t *nails,
                                             size_t count, uint64_t *found);

/* Saves the progress of one result of one project as one file of the folder `dir` (which must
   exist). The file is written to a temporary file that then replaces the previous record: after a
   failure the previous record is intact. project_id is the canonical lowercase UUID of the project;
   updated_at is the caller's time (ISO 8601 UTC, at most 39 bytes, without quote or backslash).
   Returns 0, LOOMORA_ERR_INVALID (NULL argument, bad identifier or time, or a bookmark_count other
   than 0) or LOOMORA_ERR_IO. */
LOOMORA_API int32_t loomora_progress_save(const char *dir, const char *project_id, uint32_t result_id,
                                          const loomora_progress *state, const char *updated_at);
/* Loads the record saved for (project_id, result_id) into *state, and state->updated_at receives the
   time it was saved with. Returns 0, LOOMORA_ERR_NOT_FOUND (no record: nothing is written),
   LOOMORA_ERR_CORRUPT (a damaged file, a file of another project or result, or a file that is not a
   progress record, a record with a bookmarks member included: the next save replaces it),
   LOOMORA_ERR_IO or LOOMORA_ERR_INVALID (NULL argument or bad identifier). *state is left unchanged
   on failure. */
LOOMORA_API int32_t loomora_progress_load(const char *dir, const char *project_id, uint32_t result_id,
                                          loomora_progress *state);

#ifdef __cplusplus
}
#endif

#endif
