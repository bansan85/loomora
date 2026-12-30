// Limits of the placement (spec 005, research R10; data-model.md sections 1 and 3): the number of
// nails, the side of the luminance raster, the vertex count of a polygon and the size of the
// parameters text. Constants only: the checks that use them are in params.cpp, c_api_placement.cpp
// and the jobs module. Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_LIMITS_HPP
#define LOOMORA_PLACEMENT_LIMITS_HPP

#include <cstddef>
#include <cstdint>

namespace loomora {
namespace placement {

// Number of nails requested (compute_nails.count, ADR 0033).
constexpr std::uint32_t kMinCount = 5;
constexpr std::uint32_t kMaxCount = 100000;

// Side of the luminance raster, in pixels (research R3); the UI downsamples a larger image.
constexpr std::uint32_t kMaxRasterSide = 4096;

// Vertices of the outline and of each exclusion polygon (data-model.md section 3).
constexpr std::uint32_t kMinPolygonVertices = 3;
constexpr std::uint32_t kMaxPolygonVertices = 100000;

// Largest absolute value of a coordinate of an outline or exclusion vertex, in millimeters (research R5,
// 2026-11-25): a vertex beyond it is refused, the limit itself is accepted.
constexpr double kMaxFrameCoordinateMm = 1000000.0;

// Size of the parameters JSON text, in bytes (research R10).
constexpr std::size_t kMaxParamsBytes = 4096;

// Vertices of the solid shapes of a raster over all their rings (loomora_placement_solid_shapes): a
// raster that traces to more is refused.
constexpr std::size_t kMaxSolidVertices = 1000000;

} // namespace placement
} // namespace loomora

#endif
