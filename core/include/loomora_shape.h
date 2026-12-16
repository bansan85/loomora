/* Loomora backend: public C API, shape (outline) functions of the functional UI (spec 004).
   Included at the end of loomora.h; do not include it first (it relies on LOOMORA_API, loomora_report
   and the LOOMORA_ERR_* codes defined there). Valid as C89 and C++98. LOOMORA_ABI_VERSION is unchanged:
   the functions are additive.

   The three functions read the same parameters, a NUL-terminated UTF-8 JSON object (strict RFC 8259):

     "shape"            required, one of: "circle" "ellipse" "rectangle" "square" "regular_polygon" "heart"
                        "drop" "star" "clover" "clover_disk" "crescent" "free"
     "width_mm"         10 to 2000 (required, except for "free": a free silhouette is scaled to the size
     "height_mm"        when both are given and keeps its own size when neither is)
     "sides"            regular polygon: integer 3 to 50 (default 5)
     "points"           star: integer 4 to 50 (default 5)
     "inner_percent"    star: inner radius, 1 to 99 % of the outer radius (default 50)
     "petals"           clover, clover_disk: integer 3 to 20, the number of petals (default 3). The petals are circle
                        arcs in both shapes. clover: the outline passes the centre between two petals.
     "petal_width_percent" clover, clover_disk: width of a petal at half its length, 1 to 100 % of the outer radius.
                        Without it the petals keep the former construction (a width of tan(pi / (4 n)) %, for n petals)
     "disc_percent"     clover_disk: radius of the central disc, 1 to 99 % of the outer radius (default 100 / 3, a third).
                        The petals meet that disc
     "crescent_percent" crescent: radius of the cut-out circle, 10 to 100 % of the outer radius (default 80)
     "offset_percent"   crescent: offset of the cut-out circle, 0 to 100 % (default 50); the two circles must
                        cross: crescent_percent + offset_percent must be above 100
     "corner_percent"   rectangle, square: corner radius, 0 to 50 % of the shorter side (default 0)
     "exponent"         drop: the m of x = sin(t) sin^m(t / 2), y = -cos(t), 0.5 to 50 (default 1): the tip is at the
                        top, the round end at the bottom
     "polyline"         free: [[x, y], ...] in mm, at least 3 points (a repeated first point is dropped)
     "name"             loomora_shape_frame_json and loomora_shape_validate only: the name of the frame (optional, at most 256 bytes,
                        default the "shape" token)
     "background"       loomora_shape_frame_json and loomora_shape_validate only: "#rrggbb" (optional, default "#ffffff")
     "exclusions"       loomora_shape_frame_json and loomora_shape_validate only: an array of shapes, each
                        with the members above and "x_mm", "y_mm" (default 0): the centre of the exclusion
                        from the centre of the outline, x to the right and y downwards

   A clover saved with the former "form" member keeps its meaning: "central_disk" reads as clover_disk,
   "through_centre" or no "form" as clover, and any other value is refused.

   A shape reads only its own members: the others are ignored. The outline is drawn in its own units and
   stretched to the bounding box (width_mm x height_mm), a regular shape (circle, square, regular_polygon,
   star, crescent) to a square whose side is the shorter of the two. The result is a closed polyline in mm
   (the last point joins the first and is not repeated, no two consecutive points are equal), x to the
   right, y downwards, the origin at the centre of the bounding box, coordinates rounded to 1e-6 mm. */
#ifndef LOOMORA_SHAPE_H
#define LOOMORA_SHAPE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Resolves the outline of the parameters (the "exclusions" member is not read) to a closed polyline.
   points receives x, y pairs: it must have room for 2 * cap_points doubles. *count (when not NULL) is set
   on success and on LOOMORA_ERR_CAPACITY to the number of points of the outline, so a call with points
   NULL and cap_points 0 measures it. Returns 0; LOOMORA_ERR_CAPACITY when cap_points is below the number
   of points (nothing is written); LOOMORA_ERR_INVALID_ITEM when a parameter is missing, of the wrong type
   or out of range, or when the outline is degenerate (loomora_shape_validate names the field);
   LOOMORA_ERR_INVALID for a NULL json_params, or for NULL points with a cap_points that is not 0. */
LOOMORA_API int32_t loomora_shape_resolve(const char *json_params, double *points, size_t cap_points,
                                          size_t *count);

/* Validates the parameters, the members of "exclusions" and the placement of each exclusion inside the
   outline (every point inside it or within 0.01 mm of it). Returns 0, LOOMORA_ERR_INVALID_ITEM when
   anything is wrong, or LOOMORA_ERR_INVALID for a NULL json_params. *report (if not NULL) is set on
   success (empty) and on a refusal; free it with loomora_report_free. The message of the error issue
   starts with the field name and the reason, for example "sides: must be an integer from 3 to 50" or
   "exclusions[1].x_mm: must be a number". Nothing is clamped or repaired. */
LOOMORA_API int32_t loomora_shape_validate(const char *json_params, loomora_report **report);

/* The JSON of a 2D frame (the text loomora_editor_add_frame takes, without an "id"): name, kind "2d",
   dimensions (the extents of the outline), background, outline {type, params, polyline}, exclusions
   [{type, params, polyline}], surface "plane". The outline type is the closest of the file format's types
   (circle, ellipse, rectangle, heart, star, svg, polygon): a square is a rectangle; a regular polygon, a
   drop, a clover, a clover_disk and a crescent are polygons; a free silhouette is svg. "params" keeps the "shape" token
   and the parameters of the shape, so that the shape can be edited again; the polyline of an exclusion is
   placed at its position and its "params" also hold x_mm and y_mm. Variable-size result: returns the
   length of the JSON and writes it to buf only when cap is at least that length (no NUL is written), or
   returns a negative LOOMORA_ERR_* (the parameters are validated as loomora_shape_validate does). A NULL
   buf is allowed when cap is below the length. */
LOOMORA_API int64_t loomora_shape_frame_json(const char *json_params, uint8_t *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif
