// Placeholder: the image operations are implemented by the next commit.
#include "../include/loomora.h"

extern "C" {

int64_t loomora_image_adjust(const uint8_t *, int32_t, int32_t, double, double, double, double, int32_t, uint32_t,
                             uint8_t *, size_t, uint8_t *, size_t) {
    return LOOMORA_ERR_INTERNAL;
}

int64_t loomora_image_crop_rotate(const uint8_t *, int32_t, int32_t, uint32_t, double, int32_t, int32_t, int32_t,
                                  int32_t, int32_t *, int32_t *, uint8_t *, size_t) {
    return LOOMORA_ERR_INTERNAL;
}

int64_t loomora_image_thumbnail(const uint8_t *, int32_t, int32_t, int32_t, int32_t *, int32_t *, uint8_t *, size_t) {
    return LOOMORA_ERR_INTERNAL;
}

int32_t loomora_image_detect(const uint8_t *, int32_t, int32_t, int32_t *, int32_t *) { return LOOMORA_ERR_INTERNAL; }

} // extern "C"
