// Path computation, admissibility (spec 006): the table of admissible nail pairs and rotations, built per
// unordered pair in bounded chunks, with the nail neighbour query and the widened tangent tested against the
// region (FR-002, FR-022). The implementation is added with T040; these declarations are the interface its
// tests (T039) are written against.
#ifndef LOOMORA_PATH_ADMISSIBILITY_HPP
#define LOOMORA_PATH_ADMISSIBILITY_HPP

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include "path/geometry.hpp"

namespace loomora {
namespace path {

// Nail in micrometres: centre and radius (half the diameter). Point and Rotation come from geometry.hpp.
struct NailGeometry {
    Point centre;
    std::int64_t radius;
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

// Table of admissible (i, r_i, j, r_j), built in chunks of unordered nail pairs (FR-002, research D6). The
// segment from nail i to nail j (i != j) is admissible when the centres are at least min_step apart, the
// tangent exists, the tangent widened by e/2 + 1 um lies inside the outline and crosses no exclusion, and no
// other nail lies within its radius plus e/2 + 1 um of the tangent.
class AdmissibilityTable {
public:
    explicit AdmissibilityTable(const AdmissibilityInput &input);
    ~AdmissibilityTable();
    AdmissibilityTable(const AdmissibilityTable &) = delete;
    AdmissibilityTable &operator=(const AdmissibilityTable &) = delete;

    // Computes at most max_pairs unordered nail pairs. Returns true when every pair is done.
    bool build_step(std::size_t max_pairs);
    bool complete() const;

    // Both nails i and j must be below the number of nails. A segment from a nail to itself is never admissible.
    bool admissible(std::size_t i, Rotation ri, std::size_t j, Rotation rj) const;

private:
    struct Impl;  // the nail index, the allowed region and the bitset (defined in admissibility.cpp)
    std::unique_ptr<Impl> impl_;
};

// The tangent widened by offset on both sides with butt ends: the Clipper2 offset (delta = offset) of the
// open path a-b (research D6). The vertices are whole micrometres.
std::vector<Point> widened_tangent(const Point &a, const Point &b, double offset);

} // namespace path
} // namespace loomora

#endif
