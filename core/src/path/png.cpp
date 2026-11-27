// Path computation, thumbnail PNG (spec 006): see png.hpp.
#include "path/png.hpp"

#include <cstddef>
#include <cstring>

#include "../../include/loomora.h"
#include "format/report.hpp"
#include "zlib.h"

namespace loomora {
namespace path {

namespace {

const std::size_t kMaxThumbnailBytes = 64u * 1024u;

void put_be32(std::vector<std::uint8_t> &out, std::uint32_t v) {
    out.push_back(static_cast<std::uint8_t>(v >> 24));
    out.push_back(static_cast<std::uint8_t>(v >> 16));
    out.push_back(static_cast<std::uint8_t>(v >> 8));
    out.push_back(static_cast<std::uint8_t>(v));
}

// One chunk: length, type, data, and the CRC-32 of the type and the data (PNG, section 5.3).
void put_chunk(std::vector<std::uint8_t> &out, const char type[4], const std::vector<std::uint8_t> &data) {
    put_be32(out, static_cast<std::uint32_t>(data.size()));
    const std::size_t start = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    const uLong crc = crc32(0L, &out[start], static_cast<uInt>(out.size() - start));
    put_be32(out, static_cast<std::uint32_t>(crc));
}

} // namespace

std::vector<std::uint8_t> encode_png_rgba(const PreviewImage &image) {
    const std::size_t stride = static_cast<std::size_t>(image.width) * 4u;
    const std::size_t rows = image.height;
    if (image.rgba.size() != stride * rows)
        throw format::FormatError(LOOMORA_ERR_INTERNAL, "the drawing does not match its size");

    // Scanlines: a filter byte (0, none) before each row of pixels.
    std::vector<std::uint8_t> raw;
    raw.reserve((stride + 1) * rows);
    for (std::size_t y = 0; y < rows; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), image.rgba.begin() + static_cast<std::ptrdiff_t>(y * stride),
                   image.rgba.begin() + static_cast<std::ptrdiff_t>((y + 1) * stride));
    }

    uLongf packed_len = compressBound(static_cast<uLong>(raw.size()));
    std::vector<std::uint8_t> packed(packed_len);
    if (compress2(&packed[0], &packed_len, raw.empty() ? nullptr : &raw[0], static_cast<uLong>(raw.size()),
                  Z_DEFAULT_COMPRESSION) != Z_OK)
        throw format::FormatError(LOOMORA_ERR_INTERNAL, "zlib failed to deflate the thumbnail");
    packed.resize(packed_len);

    std::vector<std::uint8_t> out;
    static const std::uint8_t signature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    out.insert(out.end(), signature, signature + 8);

    std::vector<std::uint8_t> header;
    put_be32(header, image.width);
    put_be32(header, image.height);
    header.push_back(8);  // bit depth
    header.push_back(6);  // colour type: RGBA
    header.push_back(0);  // compression: deflate
    header.push_back(0);  // filter method: adaptive
    header.push_back(0);  // interlace: none
    put_chunk(out, "IHDR", header);
    put_chunk(out, "IDAT", packed);
    put_chunk(out, "IEND", std::vector<std::uint8_t>());
    return out;
}

std::vector<std::uint8_t> thumbnail_png(const PreviewInput &input) {
    const std::uint32_t sides[3] = {256, 128, 64};
    std::vector<std::uint8_t> png;
    for (int i = 0; i < 3; ++i) {
        png = encode_png_rgba(make_preview(input, sides[i]));
        if (png.size() <= kMaxThumbnailBytes)
            return png;
    }
    throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "the thumbnail is larger than 64 KiB even at 64 px");
}

} // namespace path
} // namespace loomora
