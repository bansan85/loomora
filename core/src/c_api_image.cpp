// C binding of the image operations (loomora_image.h): a thin forwarding layer over image_ops/image_ops.hpp.
// A try / catch (...) wraps each call, so no exception ever crosses a function declared here; no C++ type
// appears in a signature.
#include "../include/loomora.h"

#include "image_ops/image_ops.hpp"

extern "C" {

int64_t loomora_image_adjust(const uint8_t *rgba, int32_t width, int32_t height, double brightness,
                             double contrast, double gamma, double blur, int32_t threshold, uint32_t flags,
                             uint8_t *out, size_t cap, uint8_t *scratch, size_t scratch_cap) {
    try {
        return loomora::image_ops::adjust(rgba, width, height, brightness, contrast, gamma, blur, threshold, flags,
                                          out, cap, scratch, scratch_cap);
    } catch (...) {
        return LOOMORA_ERR_INTERNAL;
    }
}

int64_t loomora_image_crop_rotate(const uint8_t *rgba, int32_t width, int32_t height, uint32_t flags,
                                  double rotation, int32_t crop_x, int32_t crop_y, int32_t crop_width,
                                  int32_t crop_height, int32_t *out_width, int32_t *out_height, uint8_t *out,
                                  size_t cap) {
    try {
        return loomora::image_ops::crop_rotate(rgba, width, height, flags, rotation, crop_x, crop_y, crop_width,
                                               crop_height, out_width, out_height, out, cap);
    } catch (...) {
        return LOOMORA_ERR_INTERNAL;
    }
}

int64_t loomora_image_thumbnail(const uint8_t *rgba, int32_t width, int32_t height, int32_t max_side,
                                int32_t *out_width, int32_t *out_height, uint8_t *out, size_t cap) {
    try {
        return loomora::image_ops::thumbnail(rgba, width, height, max_side, out_width, out_height, out, cap);
    } catch (...) {
        return LOOMORA_ERR_INTERNAL;
    }
}

int32_t loomora_image_detect(const uint8_t *rgba, int32_t width, int32_t height, int32_t *type, int32_t *mode) {
    try {
        return loomora::image_ops::detect(rgba, width, height, type, mode);
    } catch (...) {
        return LOOMORA_ERR_INTERNAL;
    }
}

} // extern "C"
