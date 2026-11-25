// Path computation, thumbnail PNG (spec 006, FR-008, research D10, ADR 0022): the PNG of a drawing, encoded by the
// backend with zlib. The output is deterministic: IHDR, one IDAT and IEND, no timestamp and no ancillary chunk.
#ifndef LOOMORA_PATH_PNG_HPP
#define LOOMORA_PATH_PNG_HPP

#include <cstdint>
#include <vector>

#include "path/preview.hpp"

namespace loomora {
namespace path {

// The PNG of an opaque RGBA8 image (8 bits per channel, colour type 6), its scanlines filtered with filter 0 and
// deflated with zlib.
std::vector<std::uint8_t> encode_png_rgba(const PreviewImage &image);

// The thumbnail of a drawing: drawn at 256 px, then 128 px, then 64 px, while the PNG is larger than 64 KiB.
// Throws format::FormatError with LOOMORA_ERR_INVALID_ITEM when even the 64 px PNG is larger than 64 KiB.
std::vector<std::uint8_t> thumbnail_png(const PreviewInput &input);

} // namespace path
} // namespace loomora

#endif
