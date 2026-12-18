/* Loomora backend: public C API, export functions of the functional UI (spec 004): the PDF template, the
   manual instructions and the machine files.
   Included at the end of loomora.h; do not include it first (it relies on LOOMORA_API, the LOOMORA_ERR_*
   codes, loomora_project, loomora_nail, loomora_sink_fn and loomora_progress_fn defined there). Valid as C89
   and C++98.

   The exports write to a caller's sink: the bytes come in order, in pieces, and their concatenation is the
   whole document. A sink or progress callback that returns non-zero cancels the export with
   LOOMORA_ERR_CANCELLED. The bytes already handed to the sink are not taken back: the caller discards them.
   The same arguments always give the same bytes. */
#ifndef LOOMORA_EXPORT_H
#define LOOMORA_EXPORT_H

#ifdef __cplusplus
extern "C" {
#endif

/* Page sizes of the PDF template (portrait). */
#define LOOMORA_PAGE_A4 1
#define LOOMORA_PAGE_A3 2

/* Options of loomora_export_pdf_template. All lengths are millimetres. */
typedef struct {
    double width_mm;      /* bounding box of the frame at 100 %; its origin is the centre of the box */
    double height_mm;
    double scale_percent; /* above 0 and at most 1000; 100 prints at the actual size */
    int32_t page;         /* LOOMORA_PAGE_A4 or LOOMORA_PAGE_A3 */
    double overlap_mm;    /* on the paper, shared by two neighbouring tiles: 0 up to the printable area,
                             not reached */
    double margin_mm;     /* print margin on each of the four edges of every page: 0 up to 50 (0 keeps the edge);
                             the tiles, the overlap bands and the registration marks lie inside it */
} loomora_pdf_template_options;

/* Writes a PDF 1.4 document of the tiled template: the bounding box of the frame and the `count` nails
   (x, y, diameter in mm at 100 %, origin at the centre of the frame, y upwards) at the scale, one page per
   tile. The printable area of a page is the page less margin_mm on each edge. The tiles are the printable
   areas (no glue margin), advanced by the printable area less the overlap; each page is clipped to its
   printable area, carries the registration marks at the four corners of that area (with a margin, their 3 mm
   arms stay on the page), a dashed overlap band along each edge shared with a neighbouring tile (none when
   the overlap is 0) and a caption (scale, overlap, tile number, column and row). Each nail is numbered with
   its identifier in decimal, 6 pt beside its circle, and the crosshair marks the origin (the centre of the
   frame) on every page whose printable area holds it. The document has one Helvetica font and Flate-compressed
   content streams.
   `progress` (may be NULL) is called after each page with done = pages written and total = pages in all.
   Returns 0; LOOMORA_ERR_INVALID for a NULL options or sink, a NULL nails with count > 0, an option out of
   range (a size not above 0 or not finite, a scale outside 0 to 1000, an unknown page, a margin outside 0 to
   50, an overlap that is negative or not below the width and the height of the printable area) or a template
   of more than 10,000 pages;
   LOOMORA_ERR_INVALID_ITEM for a nail whose x, y or diameter is not finite or whose diameter is negative;
   LOOMORA_ERR_CANCELLED when the sink or the progress callback returns non-zero; LOOMORA_ERR_NO_MEMORY;
   LOOMORA_ERR_INTERNAL otherwise. */
LOOMORA_API int32_t loomora_export_pdf_template(const loomora_pdf_template_options *options,
                                                const loomora_nail *nails, size_t count,
                                                loomora_sink_fn sink, void *user,
                                                loomora_progress_fn cb);

/* The input of loomora_export_nail_template. The caller owns every array and every string. */
typedef struct {
    const loomora_nail *nails;  /* nail_count records: id, x, y, diameter (mm, placement frame) */
    const char *const *labels;  /* NULL, or nail_count entries: a NUL-terminated UTF-8 label, or NULL */
    size_t nail_count;
    const char *shape_json; /* NULL: the box of the options. Else the nailing area parameters of
                               loomora_shape_resolve, and the sheets follow the outline */
    const char
        *nailing_area_name; /* NULL: no name. Else UTF-8, printed as the first caption line */
} loomora_nail_template_input;

/* The nail plan: the tiled template of loomora_export_pdf_template, with the number of each nail
   (its label when the label entry is not NULL, else its identifier in decimal), the outline of the
   nailing area when shape_json is set and the name of the nailing area. Each nail is a circle of
   its diameter at its position. The origin is the centre of the box of the outline, and the
   crosshair marks it on every page whose printable area holds it. With shape_json set, width_mm and
   height_mm are not read and scale_percent must be 100, so the outline keeps its size. The sheets
   are written to the sink in order, as loomora_export_pdf_template. Returns 0. LOOMORA_ERR_INVALID
   for a NULL options, input or sink, a NULL nails with nail_count above 0, an option out of range,
   a scale other than 100 with a shape, or a template of more than 10,000 pages.
   LOOMORA_ERR_INVALID_ITEM for a nail whose x, y or diameter is not finite or whose diameter is
   negative, for a label longer than 64 bytes or not valid UTF-8, and for a shape refused by
   loomora_shape_resolve (its code is kept). LOOMORA_ERR_CANCELLED when the sink or the progress
   callback returns non-zero. LOOMORA_ERR_NO_MEMORY. LOOMORA_ERR_INTERNAL otherwise. The bytes
   already handed to the sink are not taken back. */
LOOMORA_API int32_t loomora_export_nail_template(const loomora_pdf_template_options *options,
                                                 const loomora_nail_template_input *input,
                                                 loomora_sink_fn sink, void *user, loomora_progress_fn cb);

/* Formats of loomora_export_instructions. The text list has one line per step:
   step=1 nail=12 label=L12 spool=2 dir=CW type=start level=0. The CSV list is RFC 4180 (CRLF) with the header
   step,nail,label,spool,dir,type,level and one row per step. The sheet is an illustrated PDF 1.4 document. */
#define LOOMORA_INSTRUCTIONS_TEXT_LIST 1
#define LOOMORA_INSTRUCTIONS_CSV_LIST 2
#define LOOMORA_INSTRUCTIONS_SHEET 3

/* Writes the manual instructions of result `result` of the open project `p`, in the format given: the text list,
   the CSV list or the illustrated data sheet. `options_json` is a JSON object ("{}" gives the defaults; NULL is
   refused). Its member "safety_margin_percent" (a number from 0 to 100, default 10) is the margin added to the
   string length of each spool on the data sheet; other members are ignored. A label is written as stored; in the
   text list "label=-" means that the nail has none. The lists are streamed in blocks of steps: `cb` (may be NULL)
   is called after each block with done = steps written and total = steps in all. The data sheet is built before
   its first byte, and `cb` is called after each page with done = pages written and total = pages in all.
   Returns 0; LOOMORA_ERR_INVALID for a NULL project, options or sink, an unknown format, options that are not a
   JSON object or a margin out of range, or a data sheet of more than 10,000 pages; LOOMORA_ERR_NOT_FOUND for an
   unknown result; LOOMORA_ERR_CORRUPT when the stored sequence refers to a spool or a nail the result does not
   have; LOOMORA_ERR_CANCELLED when the sink or the callback returns non-zero; LOOMORA_ERR_NO_MEMORY;
   LOOMORA_ERR_INTERNAL otherwise. The bytes already handed to the sink are not taken back. */
LOOMORA_API int32_t loomora_export_instructions(const loomora_project *p, uint32_t result, int32_t format,
                                                const char *options_json, loomora_sink_fn sink, void *user,
                                                loomora_progress_fn cb);

/* Formats of loomora_export_machine. The weaving G-code has, for each step, a G1 move to the nail (X and Y in mm,
   the nail's position in the layout, origin at the centre of the frame) and the step fields in a comment of the
   same line: G1 X12.5 Y-3 F1000 ; step=1 nail=12 label=L12 spool=2 dir=CW type=start level=0. The structured SVG
   is an XML document at 1:1 (one unit is one millimetre, X from the smallest nail abscissa, Y downwards): an XML
   comment per step with the step fields, in weaving order, then one group id="layer_spool_<spool>" per spool with
   its path through the nails of that spool. In those comments a label that holds "%" or "--" is written with each
   "%" as %25 and each "-" as %2D. The machine JSON is an array with one object per step, and the machine CSV has
   the same members, one row per step: step, from_nail and from_side (the nail and the side of the previous step of
   the same spool, null for its first step), to_nail and to_side (CW or CCW), spool_id, type (segment, start or
   end), level and label (null when the nail has none). */
#define LOOMORA_MACHINE_GCODE 1
#define LOOMORA_MACHINE_SVG 2
#define LOOMORA_MACHINE_JSON 3
#define LOOMORA_MACHINE_CSV 4

/* Writes the machine file of result `result` of the open project `p` in the format given. The members are rebuilt
   from the stored sequence, step by step, in weaving order. `options_json` is a JSON object ("{}" gives the
   defaults; NULL is refused): its member "feed_rate" (mm per minute, above 0 and at most 100000, default 1000) is
   the F word of the G-code; other members are ignored. The file is streamed in pieces to the sink. `cb` (may be
   NULL) is called after each block of steps with done = steps read and total = steps in all; the structured SVG
   reads the sequence once for its steps and once more for each spool (its layer), so its total is the steps
   times (1 + spools).
   Returns 0; LOOMORA_ERR_INVALID for a NULL project, options or sink, an unknown format, options that are not a
   JSON object or a feed rate out of range; LOOMORA_ERR_NOT_FOUND for an unknown result; LOOMORA_ERR_CORRUPT when the
   stored sequence refers to a spool or a nail the result does not have; LOOMORA_ERR_CANCELLED when the sink or the
   callback returns non-zero; LOOMORA_ERR_NO_MEMORY; LOOMORA_ERR_INTERNAL otherwise. The bytes already handed to
   the sink are not taken back. */
LOOMORA_API int32_t loomora_export_machine(const loomora_project *p, uint32_t result, int32_t format,
                                           const char *options_json, loomora_sink_fn sink, void *user,
                                           loomora_progress_fn cb);

#ifdef __cplusplus
}
#endif

#endif
