/* Loomora backend: public C API, nail placement of spec 005 (valid as C89 and C++98).
   Included after loomora.h and loomora_project.h (it relies on LOOMORA_API, loomora_nail,
   loomora_editor, loomora_progress_fn and the LOOMORA_ERR_* codes defined there); do not include
   it first. LOOMORA_ABI_VERSION stays 1: the functions are additive.
   Contract: docs/implementation/specs/005-nail-generation/contracts/c-api-placement.md.

   The caller owns every input array and every output buffer. The only object the library returns
   is the opaque loomora_placement handle, freed by loomora_placement_free. A function that fails
   returns its LOOMORA_ERR_* code, leaves the output handle NULL and keeps no memory. The text of
   params_json is the compute_nails block of data-model.md section 1, with the min_distance_mm and
   nail_diameter_mm of the chosen layout (section 2). Its optional outline boolean (false when
   absent) is for the interior fill (mesh without contours), with either mesh.method, and is refused
   for any other fill. True adds the nails of the outline of the nailing area, at the grid spacing.
   False, a Delaunay mesh keeps no nail on that outline. Its optional support_edge_rule boolean
   (true when absent) turns off the minimum distance to the outline of the support when false: the
   minimum distance then holds between nails only, and every nail still lies in the outline. Its
   optional layout_offset object (x_mm, y_mm, finite, in mm from the centre of the support, y up)
   gives the offset of the layout for the run: a layout that is not stored yet has none in the
   editor. Without it the stored offset of the layout is used, and no shift when the layout is not
   stored. */
#ifndef LOOMORA_PLACEMENT_H
#define LOOMORA_PLACEMENT_H

#ifdef __cplusplus
extern "C" {
#endif

/* The result of a run: the nails and the JSON report (data-model.md section 4). */
typedef struct loomora_placement loomora_placement;

/* A point of an outline or an exclusion, in millimetres, frame convention: the origin at the centre of
   the bounding box, X to the right, Y up. */
typedef struct {
    double x;
    double y;
} loomora_point;

/* The input of loomora_placement_run. `gray` is the adjusted image as 8-bit luminance, row 0 at the
   top, gray_width * gray_height bytes, each side from 1 to 4096; NULL when the placement uses no image
   (outline). `outline` is a closed polygon of 3 to 100000 finite vertices with an area above 0, the last
   vertex not repeated. `exclusions` holds the exclusion polygons one after the other, `exclusion_counts`
   the vertex count of each (3 to 100000), `exclusion_total` their number (may be 0). */
typedef struct {
    const char *params_json;
    double width_mm;
    double height_mm;
    const loomora_point *outline;
    size_t outline_count;
    const loomora_point *exclusions;
    const size_t *exclusion_counts;
    size_t exclusion_total;
    const uint8_t *gray;
    uint32_t gray_width;
    uint32_t gray_height;
} loomora_placement_input;

/* Checks the parameters of params_json, the image and the name, without any computation and without any
   output: the rules of data-model.md sections 1 and 2; the image rule, with has_image (1 when an image
   is selected, 0 otherwise); the name rule through the editor `e` (computed_name is not empty, and no other
   layout of the project has that name). The editor is left unchanged. Returns 0 when every rule
   passes, and then writes nothing to field or message. Otherwise returns LOOMORA_ERR_INVALID_ITEM, writes the
   JSON name of the first refused member into `field` and the English refusal ("<field>: <why>") into
   `message`, both NUL-terminated and truncated to their cap (either may be NULL when its cap is 0).
   LOOMORA_ERR_INVALID for a NULL editor or params_json, or a params_json that is not UTF-8. */
LOOMORA_API int32_t loomora_placement_check(const loomora_editor *e, const char *params_json, int32_t has_image,
                                            char *field, size_t field_cap, char *message, size_t message_cap);

/* Checks the whole input of loomora_placement_run before its computation, without any computation and
   without any change to `e` or `in`: the rules of loomora_placement_check (the parameters, the image
   rule with the image of `in`, the name rule through `e`), then the outline, the exclusions and the
   raster of `in` (the rules of loomora_placement_run), then for a mesh placement the cap of the adaptive
   grid on the requested spacing or, in the Delaunay mode, the checks of the refinement on the same input
   as the run builds. No placement runs and no Triangle call is made. Returns 0 when every rule passes,
   and then writes nothing to field or message. Otherwise returns the error code of the refusal:
   LOOMORA_ERR_INVALID_ITEM for a rule, with the JSON name of the first refused member in `field` and the
   English refusal ("<field>: <why>") in `message`, both NUL-terminated and truncated to their cap
   (either may be NULL when its cap is 0). It refuses exactly when loomora_placement_run refuses before
   its computation, with the same field and message. LOOMORA_ERR_INVALID for a NULL e, in, params_json
   or outline, for the NULL exclusion arrays that the run refuses the same way, and for a params_json
   that is not UTF-8. It is the check that enables Generate; loomora_placement_check stays the
   cheap check of the parameters and the name. */
LOOMORA_API int32_t loomora_placement_validate(const loomora_editor *e, const loomora_placement_input *in,
                                               char *field, size_t field_cap, char *message,
                                               size_t message_cap);

/* Places the nails of the parameters in the frame of `in`, after the rules of data-model.md sections 1 and
   2, the image rule and the outline and raster rules are applied, and the name rule through the editor
   `e`: computed_name is not empty and no other layout of the project has that name. Nothing is written to
   the project. Blocking: the UI calls it off its UI thread.
   Returns 0 and a handle in *out (free it with loomora_placement_free). On failure *out is NULL and:
   LOOMORA_ERR_INVALID for a NULL editor, input, output, params_json or outline, or a params_json that is
   not UTF-8; LOOMORA_ERR_INVALID_ITEM for a rule refused, with the JSON name of the first refused member in
   `field` (NUL-terminated, truncated to field_cap - 1; for example "density.percent", "computed_name",
   "image", "count"); LOOMORA_ERR_CANCELLED when `progress` returns non-zero (no partial output);
   LOOMORA_ERR_INTERNAL when memory runs out. `field` may be NULL when field_cap is 0. `progress` is
   called as described in research R10: done is the number of nails accepted, total the requested count. */
LOOMORA_API int32_t loomora_placement_run(const loomora_editor *e, const loomora_placement_input *in,
                                          loomora_progress_fn progress, void *user,
                                          loomora_placement **out, char *field, size_t field_cap);

/* Method "motif" of loomora_placement_run: when the params_json holds "method":"motif", the run places the
   nails of a motif (the object "motif" with its pattern and parameters, "min_distance_mm",
   "nail_diameter_mm", and optional "string_diameter_mm", "max_nails", "image_type") on the solid shapes of
   the input, and stores no layout. The answer is the report of the handle:
   {"status":"ok","nail_count",...,"dropped_lines","dropped_min_distance","refused_strings","motif"} when
   the motif is accepted, or {"status":"refused","code","reason"} when it is refused.
   When `gray` is given, the solid shapes are traced from the image raster (a pixel below 128 is solid,
   as the vector run traces them) and the motif is placed on the image as a whole: one bounding box over
   all the shapes, one hatching family or lattice, one triangulation or one Eulerian outline.
   The nails are one list, and dropped_lines, dropped_min_distance and refused_strings count over the
   whole image. An image with no solid shape is refused with "no_solid_shape". When `gray` is
   NULL, the one outline of the input is the shape and its exclusions are the holes.
   The outline of the input is the support edge: a nail closer than min_distance_mm to it is not kept,
   and counts in dropped_min_distance. When the image fills the support, the nails on its outline are
   never kept.
   With "support_edge_rule":false, nothing is dropped for the outline, and those nails are kept.
   The sharp corners of the image's outlines get one nail each: a boundary nail on an outer ring, an
   exclusion_boundary nail on a hole, with the flag LOOMORA_NAIL_FLAG_CORNER. A corner nearer than
   min_distance_mm to a hatching end, to another kept corner or to the outline of the input is dropped.
   The corner nails count in nail_count. With `gray` NULL there is no corner nail.
   A refused motif returns 0 with a handle that holds no nail. Refusal codes are the closed list of
   motif.hpp (contracts/motif-layout.md, section 3). */
/* The number of placed nails (0 or more), or LOOMORA_ERR_INVALID for a NULL handle. */
LOOMORA_API int64_t loomora_placement_count(const loomora_placement *p);

/* Writes up to cap records of the result, in generation order (id 1 to N, kind 1, 2 or 3, flags 0 or
   LOOMORA_NAIL_FLAG_CORNER for a corner nail of the motif method, the 3D fields zero, positions quantised to
   0.001 mm), and returns the number written. Returns
   LOOMORA_ERR_CAPACITY when cap is smaller than the count (nothing is written), LOOMORA_ERR_INVALID for a
   NULL handle, or for a NULL buf when the result has nails and cap holds them. */
LOOMORA_API int64_t loomora_placement_read(const loomora_placement *p, loomora_nail *buf, size_t cap);

/* Writes the JSON report of the result (data-model.md section 4) and returns its length, no NUL written.
   With buf NULL it only returns the length. Returns LOOMORA_ERR_CAPACITY when cap is smaller than the
   length (nothing is written), LOOMORA_ERR_INVALID for a NULL handle. */
LOOMORA_API int64_t loomora_placement_report(const loomora_placement *p, char *buf, size_t cap);

/* Frees a handle of loomora_placement_run. NULL is accepted. */
LOOMORA_API void loomora_placement_free(loomora_placement *p);

/* The default black-and-white threshold of an image, from 0 to 255 (spec 008, FR-010, research R10): the Otsu value
   of its 8-bit luminance histogram. rgba holds width times height pixels of 4 bytes each (red, green, blue, alpha),
   as loomora_image_detect reads them. Returns 0 for a NULL rgba or a size that is not positive. The function is
   additive: LOOMORA_ABI_VERSION stays 1. */
LOOMORA_API uint32_t loomora_placement_default_threshold(const uint8_t *rgba, int32_t width, int32_t height);

/* The fill check of the nails wizard (spec 011, Q10, tasks.md section G): whether the fill `fill`
   is allowed on the image type `image_type`, by the fill table of contracts/nails-format.md
   section 2. The names are case-sensitive. The image types are "photograph", "solid_shapes" and
   "none". The fills are "outline", "interior", "edge", "density", "motif" and "mesh" (the mesh that
   follows the contours). Returns 1 when the fill is allowed. Returns 0 when it is refused: the
   reason, "a fill needs an image" or "the image is not solid shapes", is written to `reason`,
   truncated to reason_size and NUL-terminated. Nothing is written to reason when reason_size is 0.
   Returns -1 for a NULL argument or an unknown name, and writes nothing. The function allocates
   nothing and reads no state. Additive: LOOMORA_ABI_VERSION stays 1. */
LOOMORA_API int loomora_fill_check(const char *image_type, const char *fill, char *reason, size_t reason_size);

/* The kinds of a ring written by loomora_placement_solid_shapes: an outer ring of a shape, or a
   hole of that shape. */
#define LOOMORA_RING_OUTER 1
#define LOOMORA_RING_HOLE 2

/* A ring written by loomora_placement_solid_shapes. Its points are points[first] to points[first +
   count - 1], in order. The ring is closed: the last point joins the first one, and is not
   repeated. */
typedef struct {
    size_t first;
    size_t count;
    int32_t kind;
} loomora_solid_ring;

/* The solid shapes of a gray raster, in the frame of loomora_placement_input: the origin at the
   centre of the width_mm by height_mm box, X to the right, Y up, in millimetres. The raster is
   gray_width by gray_height pixels, row 0 at the top, in gray_len bytes, which must be gray_width *
   gray_height. A pixel below 128 is solid, as the vector run and the motif run trace it, so the
   shapes are the same. The sides are from 1 to 4096 pixels, and the frame sizes are finite, above 0
   and at most 1,000,000 mm.

   Each shape is an outer ring, counter-clockwise, followed by its holes, clockwise. The rings of a
   shape are consecutive, and the shapes come in the order of the lowest, then leftmost, vertex of
   their outer rings. A ring has 3 points or more. Filled with the even-odd rule, the rings give the
   solid area. Each point is a whole number of micrometres, in millimetres. Two consecutive points
   can be equal only when a pixel is under 1 micrometre.

   The points go to `points` (cap_points loomora_point) and the rings to `rings` (cap_rings
   loomora_solid_ring). `point_count` and `ring_count` (each may be NULL) are set on 0 and on
   LOOMORA_ERR_CAPACITY, so a call with NULL buffers and capacities 0 measures the answer. The
   function returns 0 on success. It returns LOOMORA_ERR_CAPACITY when cap_points or cap_rings is
   below its count, and then writes nothing to the buffers. It returns LOOMORA_ERR_INVALID for a
   NULL gray, a NULL buffer with a capacity above 0, a side out of range, a gray_len that is not
   gray_width * gray_height, a frame size that is NaN, infinite, at most 0 or above 1,000,000 mm,
   or a result of more than 1,000,000 vertices in all. LOOMORA_ERR_INTERNAL is returned when memory
   runs out. The buffers belong to the caller. The function keeps no state, so it may run on any
   thread. Each call traces the whole raster, so the UI calls it off its UI thread. Additive:
   LOOMORA_ABI_VERSION stays 1. */
LOOMORA_API int32_t loomora_placement_solid_shapes(const uint8_t *gray, uint32_t gray_width,
                                                   uint32_t gray_height, size_t gray_len,
                                                   double width_mm, double height_mm,
                                                   loomora_point *points, size_t cap_points,
                                                   loomora_solid_ring *rings, size_t cap_rings,
                                                   size_t *point_count, size_t *ring_count);

#ifdef __cplusplus
}
#endif

#endif
