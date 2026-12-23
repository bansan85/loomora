// Path computation, admissibility (spec 006): the nail pairs and rotations that a string may join, with the nail
// neighbour query and the widened tangent tested against the region (FR-002, FR-022).
#ifndef LOOMORA_PATH_ADMISSIBILITY_HPP
#define LOOMORA_PATH_ADMISSIBILITY_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "path/geometry.hpp"

namespace loomora {
namespace path {

// Nail in micrometres: centre, radius (half the diameter) and the corner flag of the layout nail. A corner nail takes
// no hatching part, but it stays an obstacle of the admissibility and a node of the outline. Point and Rotation come
// from geometry.hpp. Every writer sets `corner`: the struct has no default member initializer (C++11 aggregate).
struct NailGeometry {
    Point centre;
    std::int64_t radius;
    bool corner;
};

// Frame in micrometres: the outline and the exclusions (inner contours). Each polygon is closed and its last
// point is not repeated.
struct RegionGeometry {
    std::vector<Point> outline;
    std::vector<std::vector<Point> > exclusions;
};

// Input of the admissibility table, in micrometres (research D6).
struct AdmissibilityInput {
    RegionGeometry region;
    std::vector<NailGeometry> nails;
    std::int64_t string_diameter;  // e
    std::int64_t min_step;         // minimum distance of two nail centres
};

// Admissibility of the segment from nail i to nail j (FR-002, research D6). The segment is admissible when the centres
// are at least min_step apart, the tangent exists, the tangent widened by e/2 + 1 um lies inside the outline and
// crosses no exclusion, and no other nail lies within its radius plus e/2 + 1 um of the tangent. Each query is
// computed when it is asked, from the nails and the region, with no table of bits. The nails are loaded into a
// spatial grid by build_step, in chunks. A query before the grid is complete tests every nail, with the same result.
class AdmissibilityTable {
public:
    explicit AdmissibilityTable(const AdmissibilityInput &input);
    ~AdmissibilityTable();
    AdmissibilityTable(const AdmissibilityTable &) = delete;
    AdmissibilityTable &operator=(const AdmissibilityTable &) = delete;

    // Loads at most max_nails nails into the grid. Returns true when every nail is loaded. A table with no nails
    // returns true at once. Not safe to call while another thread queries the table.
    bool build_step(std::size_t max_nails);
    bool complete() const;

    // Both nails i and j must be below the number of nails. A segment from a nail to itself is never admissible.
    // Read-only: the query changes no state, and it gives the same answer before, between and after the build steps.
    bool admissible(std::size_t i, Rotation ri, std::size_t j, Rotation rj) const;

    // The bits in the layout of the GPU buffer "admissible" (data-model.md): bit ((i * 2 + ri) * N + j) * 2 + rj
    // is set when admissible(i, ri, j, rj), least significant bit first in each 32-bit word. The result holds
    // ceil(4 N^2 / 32) words, and the bits past 4 N^2 are clear. Read-only: the table and the build state do not
    // change. Not safe to call while build_step runs on another thread. Throws std::bad_alloc when the words
    // cannot be allocated.
    std::vector<std::uint32_t> export_bits() const;

private:
    struct Impl;  // the nails, the allowed region and the spatial grid (defined in admissibility.cpp)
    std::unique_ptr<Impl> impl_;
};

// The tangent widened by offset on both sides with butt ends: the Clipper2 offset (delta = offset) of the
// open path a-b (research D6). The vertices are whole micrometres.
std::vector<Point> widened_tangent(const Point &a, const Point &b, double offset);

} // namespace path
} // namespace loomora

#endif
