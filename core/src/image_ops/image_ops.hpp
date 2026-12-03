// The pixel operations of the image pages (spec 004, T055): adjustments, flip / rotate / crop / mask,
// thumbnail scaling and type detection, on caller-owned RGBA8 buffers (straight alpha, row by row, top to
// bottom). The definitions are those of core/include/loomora_image.h, which the C API (c_api_image.cpp)
// forwards to. Only detect allocates (its colour table, see there); nothing throws.
#ifndef LOOMORA_IMAGE_OPS_IMAGE_OPS_HPP
#define LOOMORA_IMAGE_OPS_IMAGE_OPS_HPP

#include <cstddef>
#include <cstdint>

namespace loomora {
namespace image_ops {

// Each function returns the byte length of its result or a LOOMORA_ERR_* code (negative), with the buffer
// convention of loomora_image.h: nothing is written when `out` is null or `cap` is smaller than the result.
std::int64_t adjust(const std::uint8_t *rgba, std::int32_t width, std::int32_t height, double brightness,
                    double contrast, double gamma, double blur, std::int32_t threshold, std::uint32_t flags,
                    std::uint8_t *out, std::size_t cap, std::uint8_t *scratch, std::size_t scratch_cap);

std::int64_t crop_rotate(const std::uint8_t *rgba, std::int32_t width, std::int32_t height, std::uint32_t flags,
                         double rotation, std::int32_t crop_x, std::int32_t crop_y, std::int32_t crop_width,
                         std::int32_t crop_height, std::int32_t *out_width, std::int32_t *out_height,
                         std::uint8_t *out, std::size_t cap);

std::int64_t thumbnail(const std::uint8_t *rgba, std::int32_t width, std::int32_t height, std::int32_t max_side,
                       std::int32_t *out_width, std::int32_t *out_height, std::uint8_t *out, std::size_t cap);

// 0 or a LOOMORA_ERR_* code; *type and *mode (each may be null) are LOOMORA_IMAGE_TYPE_* / _MODE_*. Allocates
// a 64 MiB colour table (LOOMORA_ERR_NO_MEMORY when it cannot be allocated); the outputs are then untouched.
std::int32_t detect(const std::uint8_t *rgba, std::int32_t width, std::int32_t height, std::int32_t *type,
                    std::int32_t *mode);

} // namespace image_ops
} // namespace loomora

#endif
