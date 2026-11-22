/* Loomora backend: public C API, export functions of the functional UI (spec 004): the PDF template for now;
   the instructions and the machine files are added by their own tasks.
   Included at the end of loomora.h; do not include it first (it relies on LOOMORA_API, the LOOMORA_ERR_*
   codes, loomora_nail, loomora_sink_fn and loomora_progress_fn defined there). Valid as C89 and C++98.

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
    double overlap_mm;    /* on the paper, shared by two neighbouring tiles: 0 up to the printable size */
} loomora_pdf_template_options;

/* Writes a PDF 1.4 document of the tiled template: the bounding box of the frame and the `count` nails
   (x, y, diameter in mm at 100 %, origin at the centre of the frame, y upwards) at the scale, one page per
   tile. The tiles are the printable area of the page (10 mm margins) advanced by the window less the overlap;
   each page is clipped to its window, carries the registration marks at the four corners of the window and
   a caption (scale, overlap, tile number, column and row). The document has one Helvetica font and
   Flate-compressed content streams.
   `progress` (may be NULL) is called after each page with done = pages written and total = pages in all.
   Returns 0; LOOMORA_ERR_INVALID for a NULL options or sink, a NULL nails with count > 0, an option out of
   range (a size not above 0 or not finite, a scale outside 0 to 1000, an unknown page, an overlap that is
   negative or not below the printable size) or a template of more than 10,000 pages;
   LOOMORA_ERR_INVALID_ITEM for a nail whose x, y or diameter is not finite or whose diameter is negative;
   LOOMORA_ERR_CANCELLED when the sink or the progress callback returns non-zero; LOOMORA_ERR_NO_MEMORY;
   LOOMORA_ERR_INTERNAL otherwise. */
LOOMORA_API int32_t loomora_export_pdf_template(const loomora_pdf_template_options *options,
                                                const loomora_nail *nails, size_t count,
                                                loomora_sink_fn sink, void *user,
                                                loomora_progress_fn cb);

#ifdef __cplusplus
}
#endif

#endif
