/* Loomora backend: public C API, image operation functions of the functional UI (spec 004).
   Included at the end of loomora.h; do not include it first (it relies on LOOMORA_API and the
   LOOMORA_ERR_* codes defined there). Valid as C89 and C++98.

   The pixel operations of the image pages. The UI decodes and encodes the picture (PNG, JPEG, WebP,
   EXIF orientation applied) with its own imaging service and hands the backend raw RGBA8 buffers:
   4 bytes per pixel in the order red, green, blue, alpha (straight, not premultiplied), row by row,
   top to bottom, no padding. The functions are deterministic (the same input always gives the same
   bytes on a given platform), allocate nothing and write only into the caller's buffers, which must
   not overlap the input. No exception ever crosses them.

   Buffer convention (the one of the other functions of this API): the return value is the number of
   bytes of the result. When `out` is NULL with cap 0, or when cap is smaller than that number,
   nothing is written and the number is returned (a length query; for the functions that give the
   dimensions of the result, these are written too). A negative return is a LOOMORA_ERR_* code:
   LOOMORA_ERR_INVALID for a NULL pointer, a dimension below 1 or above 32768, a picture of more
   than 268,435,456 pixels, a parameter out of its range or not finite, an unknown flag, or a NULL
   `out` with a cap large enough for the result; LOOMORA_ERR_CAPACITY for a scratch buffer that is
   too small (checked only when the result is written). */
#ifndef LOOMORA_IMAGE_H
#define LOOMORA_IMAGE_H

#ifdef __cplusplus
extern "C" {
#endif

/* Flags of loomora_image_adjust. */
#define LOOMORA_IMAGE_ADJ_GRAYSCALE 1 /* convert to gray */
#define LOOMORA_IMAGE_ADJ_THRESHOLD 2 /* black and white at `threshold` */
#define LOOMORA_IMAGE_ADJ_INVERT 4    /* invert the colours */

/* Adjusts the colours of a picture: width * height pixels at `rgba`, result into `out` (the same
   size: width * height * 4 bytes, which is the return value). The steps run in this order, each on
   the result of the previous one; a neutral value skips its step; alpha is never changed.
     1. blur, 0 to 100 (below 0.01 = off): three passes, each a horizontal then a vertical box blur of the
        red, green and blue channels, approximating a Gaussian of sigma = blur pixels. Each mean is rounded
        half up, edge pixels repeated. Needs `scratch`:
        width * height * 4 bytes (otherwise LOOMORA_ERR_CAPACITY when the result is written; unused,
        and may be NULL with scratch_cap 0, when blur is off and in a length query).
     2. LOOMORA_IMAGE_ADJ_GRAYSCALE: red = green = blue = (2126 r + 7152 g + 722 b + 5000) / 10000
        (integer division, the Rec. 709 luma).
     3. brightness, -100 to 100 (0 = off), contrast, -100 to 100 (0 = off), gamma, 0.1 to 3 (1 = off),
        applied as one table of 256 levels per channel, v in 0..255: v = v + brightness * 2.55;
        clamp; v = f * (v - 128) + 128 with c = contrast * 2.55 and f = 259 (c + 255) / (255 (259 - c));
        clamp; v = 255 * (v / 255) ^ (1 / gamma); rounded to nearest, clamped. A gamma above 1 lightens
        the dark tones.
     4. LOOMORA_IMAGE_ADJ_THRESHOLD, threshold 0 to 255: red = green = blue = 255 when the luma of the
        pixel (as in step 2) is at least `threshold`, else 0.
     5. LOOMORA_IMAGE_ADJ_INVERT: each of red, green, blue becomes 255 minus its value.
   The blur is exact integer arithmetic once its radii are known; the floating-point steps (the radii of the
   blur, brightness, contrast, gamma) agree between platforms to one level of a channel. */
LOOMORA_API int64_t loomora_image_adjust(const uint8_t *rgba, int32_t width, int32_t height,
                                         double brightness, double contrast, double gamma,
                                         double blur, int32_t threshold, uint32_t flags,
                                         uint8_t *out, size_t cap, uint8_t *scratch,
                                         size_t scratch_cap);

/* Flags of loomora_image_crop_rotate. */
#define LOOMORA_IMAGE_FLIP_H 1      /* mirror left to right */
#define LOOMORA_IMAGE_FLIP_V 2      /* mirror top to bottom */
#define LOOMORA_IMAGE_MASK_CIRCLE 4 /* keep the ellipse inscribed in the crop, the rest transparent */

/* Flips, rotates, crops and masks a picture, in this order. The picture is first mirrored (flags),
   then rotated by `rotation` degrees clockwise about its centre, on the smallest canvas that holds
   the rotated picture: width x height for 0 and 180 degrees, height x width for 90 and 270, and
   ceil(width |cos| + height |sin|) x ceil(width |sin| + height |cos|) otherwise; any finite angle is
   accepted (reduced to 0 up to, not including, 360), and the corners the picture does not cover are transparent
   (0, 0, 0, 0). The crop rectangle (crop_x, crop_y, crop_width, crop_height), in pixels of that
   canvas from its top-left corner, is then cut out; it may reach beyond the canvas (transparent
   there). crop_width = crop_height = 0 selects the whole canvas (crop_x and crop_y are ignored); one
   of them 0 or a negative one is LOOMORA_ERR_INVALID. With LOOMORA_IMAGE_MASK_CIRCLE the pixels whose
   centre is outside the ellipse inscribed in the crop rectangle become (0, 0, 0, 0). The sampling is
   nearest-neighbour at pixel centres, so the quarter turns and the flips copy pixels exactly; the
   picture is never rescaled. The size of the result is written to *out_width and *out_height (each
   may be NULL) on success and on a length query; the return value is out_width * out_height * 4. */
LOOMORA_API int64_t loomora_image_crop_rotate(const uint8_t *rgba, int32_t width, int32_t height,
                                              uint32_t flags, double rotation, int32_t crop_x,
                                              int32_t crop_y, int32_t crop_width,
                                              int32_t crop_height, int32_t *out_width,
                                              int32_t *out_height, uint8_t *out, size_t cap);

/* Scales a picture down to fit in max_side x max_side pixels (max_side 1 to 4096), keeping the aspect
   ratio: when the longest side is above max_side it becomes max_side and the other one
   (side * max_side + longest / 2) / longest, at least 1 (integer division); a picture that already
   fits is copied unchanged (never enlarged). Each pixel of the result is the average of the source
   pixels its area covers (the source columns x * width / out_width up to ceil((x + 1) * width /
   out_width), the same for rows), weighted by alpha for the colour channels, so a transparent
   pixel does not darken its neighbours; integer arithmetic only. The size of the result is written
   as for loomora_image_crop_rotate. The thumbnail of a picture is loomora_image_thumbnail(..., 256). */
LOOMORA_API int64_t loomora_image_thumbnail(const uint8_t *rgba, int32_t width, int32_t height,
                                            int32_t max_side, int32_t *out_width,
                                            int32_t *out_height, uint8_t *out, size_t cap);

/* Types and modes reported by loomora_image_detect; they are the "solid_shapes" / "photograph" types
   and the "gray" / "color" modes of compute.json. */
#define LOOMORA_IMAGE_TYPE_SOLID_SHAPES 1 /* flat black and white areas */
#define LOOMORA_IMAGE_TYPE_PHOTOGRAPH 2   /* shades */
#define LOOMORA_IMAGE_MODE_GRAY 1
#define LOOMORA_IMAGE_MODE_COLOR 2

/* Detects the type of a picture and the computation mode to suggest, writing them to *type and *mode
   (each may be NULL). Only the pixels with an alpha of at least 128 count (the others are background);
   a picture with none is solid shapes in gray. A pixel's colour is its 24-bit RGB value. The type is
   solid shapes when the 8 most frequent colours cover at least 95 % of the counted pixels (a solid shape
   uses few colours, a photograph many), photograph otherwise. The mode is color when more than 5 % of the
   counted pixels have a spread (largest minus smallest channel) above 32, gray otherwise. Returns 0,
   LOOMORA_ERR_INVALID (NULL rgba, a dimension out of range) or LOOMORA_ERR_NO_MEMORY (the 64 MiB colour
   table cannot be allocated; *type and *mode are then left unchanged). */
LOOMORA_API int32_t loomora_image_detect(const uint8_t *rgba, int32_t width, int32_t height,
                                         int32_t *type, int32_t *mode);

#ifdef __cplusplus
}
#endif

#endif
