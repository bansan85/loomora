/* Loomora backend: public C API, nail list functions of the functional UI (spec 004): import,
   validation and export.
   Included at the end of loomora.h; do not include it first (it relies on LOOMORA_API, the
   LOOMORA_ERR_* codes and the loomora_nail and loomora_report types defined there). Valid as C89
   and C++98.

   The import reads a caller buffer (the UI reads the file; the library never opens a path), so a
   100,000-row table is parsed without a copy into managed memory: the result is an opaque list the
   caller reads back in blocks, as it reads the nails of a layout. Coordinates and diameters are in
   millimeters, the origin is the center of the frame (as in nails.json). */
#ifndef LOOMORA_NAILS_H
#define LOOMORA_NAILS_H

#ifdef __cplusplus
extern "C" {
#endif

/* Formats of loomora_nails_import.
   CSV (comma) and TSV (tab): a header line, then one nail per line. Header columns (case
   insensitive, any order): x (or x_mm) and y (or y_mm) are required; id, label, diameter (or
   diameter_mm) and kind are optional; other columns are ignored. CSV fields may be quoted ("" is a
   quote). A missing id column numbers the nails 0, 1, 2 in file order.
   JSON: an array of objects, or an object with a "nails" array (the nails.json shape), members x, y
   (required), id, label, diameter, kind. SVG: one nail per <circle> (cx, cy, optional r = half the
   diameter, optional id "nail-<n>", data-label, data-kind); user units are millimeters, a transform
   is refused. DXF (ASCII): one nail per POINT or CIRCLE of the ENTITIES section (group codes 10, 20,
   and 40 = radius); the layer names boundary, exclusion_boundary and interior set the kind; the
   application data "LOOMORA" (1001) with an integer (1071) and a string (1000) carry the id and
   the label; $INSUNITS other than unitless or millimeters is refused. */
#define LOOMORA_NAILS_CSV 1
#define LOOMORA_NAILS_TSV 2
#define LOOMORA_NAILS_JSON 3
#define LOOMORA_NAILS_SVG 4
#define LOOMORA_NAILS_DXF 5

/* Opaque list of imported nails, freed with loomora_nail_list_free. */
typedef struct loomora_nail_list loomora_nail_list;

/* Imports `len` bytes at `data` (UTF-8, a leading byte order mark is skipped) as `format`.
   `frame_json` (may be NULL: no frame check) is the text of a frame.json; the nails must lie inside
   its outline polyline (or inside its width_mm x height_mm rectangle centered on the origin when
   there is no polyline); a point within 0.01 mm of the outline counts as inside. A nail without a
   diameter gets 2 mm, without a kind "boundary" (loomora_nail.kind 1; "exclusion_boundary" is 2 and
   "interior" is 3). A label is at most 64 bytes of UTF-8, kept byte for byte.
   All or nothing: on success returns 0, *nails_out is the list (at least one nail) and *report (if
   not NULL) holds the warnings; when any issue is an error returns LOOMORA_ERR_INVALID_ITEM,
   *nails_out is NULL and *report lists the errors (at most 100, then the import stops). Free the
   report with loomora_report_free. Returns LOOMORA_ERR_INVALID for a NULL nails_out, an unknown
   format, a NULL data with len > 0 or a frame_json that is not a frame, LOOMORA_ERR_NO_MEMORY when
   memory runs out.
   Issues: severity 2 = error; text field 1 is the code, 2 the entry (empty), 3 the message, which
   starts with "line <n>: "; item_id is the 1-based line number n (DXF: the line of the value the
   error is about, or of the group code 0 of the entity when the entity as a whole is at fault). Codes: nails.empty (no nail), nails.syntax, nails.column (missing column or value,
   wrong number of fields), nails.number (not a number), nails.not_finite (NaN, infinity or out of
   range), nails.value (diameter, kind or label not allowed), nails.unit (a unit other than mm),
   nails.encoding (not UTF-8), nails.duplicate_id, nails.outside_frame, nails.svg_transform,
   nails.too_many_errors. */
LOOMORA_API int32_t loomora_nails_import(int32_t format, const uint8_t *data, size_t len,
                                         const char *frame_json, loomora_nail_list **nails_out,
                                         loomora_report **report);

/* Checks `count` nails. Errors: a coordinate or diameter that is not finite, a diameter not greater
   than 0, a kind outside 1 to 3, a duplicate identifier, a nail outside the frame (`frame_json` as
   above, may be NULL). Warning: two nails closer than `min_distance` mm (0 or less: not checked).
   Returns 0 when there is no error (*report, if not NULL, holds the warnings) or
   LOOMORA_ERR_INVALID_ITEM (*report lists the errors then the warnings); LOOMORA_ERR_INVALID for a
   NULL nails with count > 0 or a frame_json that is not a frame. At most 100 issues of each
   severity are listed. Issues: item_id is the identifier of the nail; codes nails.not_finite,
   nails.value, nails.duplicate_id, nails.outside_frame, nails.min_distance. */
LOOMORA_API int32_t loomora_nails_validate(const loomora_nail *nails, size_t count,
                                           const char *frame_json, double min_distance,
                                           loomora_report **report);

/* Checks a list of nails against the limits a layout keeps in compute.json ("layouts.<id>.shape"
   and "layouts.<id>.max_nails"). nailing_area_json is the shape object of the layout (the
   parameters of loomora_shape.h, without "exclusions"), NULL or "" for no nailing area; max_nails
   is the number of nails allowed, 0 for no maximum. The nailing area is resolved to its outline: a
   nail that is inside it, or within 0.01 mm of it, is allowed. Returns 0, LOOMORA_ERR_INVALID_ITEM
   when a nail is outside the nailing area or the list is longer than max_nails (or when
   nailing_area_json is not a valid shape), LOOMORA_ERR_INVALID for NULL nails with count > 0.
   *report (if not NULL) is set on success and on a refusal; free it with loomora_report_free. At
   most 100 issues of the nailing area are listed. Issues: item_id is the identifier of the nail;
   codes nails.outside_nailing_area, nails.too_many (item_id 0), nails.nailing_area
   (nailing_area_json refused; the message starts with the field name). */
LOOMORA_API int32_t loomora_nails_check_limits(const loomora_nail *nails, size_t count,
                                               const char *nailing_area_json, uint32_t max_nails,
                                               loomora_report **report);

/* Reading an imported list. */
LOOMORA_API int64_t loomora_nail_list_count(const loomora_nail_list *list);
/* Copies `count` nails from `first` into out (fewer at the end) and returns the number written, or
   a negative error. Bit 1 of flags is set when the nail has a label. */
LOOMORA_API int64_t loomora_nail_list_read(const loomora_nail_list *list, uint64_t first,
                                           size_t count, loomora_nail *out);
/* The label of the nail at `index` (UTF-8, no NUL): the length needed, 0 when it has none; bytes are
   written only when cap is at least that length. */
LOOMORA_API int64_t loomora_nail_list_label(const loomora_nail_list *list, uint64_t index,
                                            uint8_t *buf, size_t cap);
LOOMORA_API void loomora_nail_list_free(loomora_nail_list *list);

/* Formats of loomora_nails_export. Each output has one nail per line (G-code: no header line) and
   re-imports with loomora_nails_import to the same ids, labels and coordinates, except as stated.
   CSV and TSV: a header line "id,label,x_mm,y_mm" (tab separated for TSV), CRLF line ends; CSV quotes
   a label that holds a comma, a quote or a line break. JSON: an array of objects {"id", "label", "x",
   "y"} (the keys the import reads). SVG: one circle per nail (id "nail-<id>", r = half the diameter,
   data-label when there is a label, data-kind), user units in millimeters, viewBox around the circles;
   the only format that keeps the diameter and the kind. DXF: one POINT per nail on layer NAILS, with
   the application data LOOMORA (id, label), CRLF line ends; the kind is not kept (the import reads
   the layer name). G-code: one line per nail, "G1 X<x> Y<y> F<feed> ; nail <id>", coordinates and feed
   in millimeters with 3 decimals, the feed in millimeters per minute; no label (no importer reads
   it, each line carries its id). */
#define LOOMORA_NAILS_EXPORT_CSV 1
#define LOOMORA_NAILS_EXPORT_TSV 2
#define LOOMORA_NAILS_EXPORT_JSON 3
#define LOOMORA_NAILS_EXPORT_SVG 4
#define LOOMORA_NAILS_EXPORT_DXF 5
#define LOOMORA_NAILS_EXPORT_GCODE 6

/* Writes `count` nails in `format`. `labels` is NULL (no label) or one NUL-terminated UTF-8 label per
   nail (NULL or "" for none). Only id, kind, x, y and diameter of loomora_nail are read (flags is
   ignored). feed_mm_min is the G-code feed rate in millimeters per minute (finite, at least 0.001);
   the other formats ignore it.
   Variable-size result: returns the length of the text and writes it to buf only when cap is at least
   that length (no NUL is written), or returns a negative LOOMORA_ERR_*. A NULL buf is allowed when cap is
   below the length; a NULL buf with a cap that holds the text is LOOMORA_ERR_INVALID.
   Errors: LOOMORA_ERR_INVALID for an unknown format or NULL nails with count > 0; LOOMORA_ERR_INVALID_ITEM
   for count 0, a nail that breaks the rules of loomora_nails_validate (finite coordinates, a diameter
   above 0, a kind 1 to 3, distinct ids), a label longer than 64 bytes or not UTF-8, a label the format
   cannot hold (TSV: a tab or a line break; DXF: a line break; SVG: a control character other than tab
   and line breaks), or a G-code feed rate that is not finite or is below 0.001; LOOMORA_ERR_NO_MEMORY
   when memory runs out. */
LOOMORA_API int64_t loomora_nails_export(int32_t format, const loomora_nail *nails, const char *const *labels,
                                         size_t count, double feed_mm_min, uint8_t *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
