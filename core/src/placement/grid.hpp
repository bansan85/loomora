// Uniform grid of the accepted nails for the distance checks (spec 005, research R9). The cells
// have the size d_min, so every accepted point closer than d_min to a candidate lies in one of the
// 3 x 3 cells around the candidate's cell. Coordinates and distances are integer micrometres; the
// distances are compared squared, so there is no sqrt. The coordinates must be within 1e9 um in
// magnitude (the frame limit is 10,000 mm), which keeps the squared distances in 64 bits. Header
// only, internal, never installed.
#ifndef LOOMORA_PLACEMENT_GRID_HPP
#define LOOMORA_PLACEMENT_GRID_HPP

#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>
#include <vector>

namespace loomora {
namespace placement {

class DistanceGrid {
  public:
    // min_distance_um: the minimum distance in micrometres. A value below 1 is raised to 1, so the
    // cell index is always defined; the caller checks that the distance is greater than 0.
    explicit DistanceGrid(std::int64_t min_distance_um)
        : d_(min_distance_um < 1 ? 1 : min_distance_um), d2_(d_ * d_), count_(0) {}

    // True when (x, y) is at least d_min away from every accepted point. Only the 3 x 3 cells
    // around the candidate's cell are read.
    bool accepts(std::int64_t x, std::int64_t y) const {
        const std::int64_t cx = floor_div(x, d_);
        const std::int64_t cy = floor_div(y, d_);
        for (std::int64_t i = cx - 1; i <= cx + 1; ++i) {
            for (std::int64_t j = cy - 1; j <= cy + 1; ++j) {
                const auto found = cells_.find(CellKey{i, j});
                if (found == cells_.end())
                    continue;
                for (const Entry &e : found->second) {
                    const std::int64_t dx = x - e.x;
                    const std::int64_t dy = y - e.y;
                    if (dx * dx + dy * dy < d2_)
                        return false;
                }
            }
        }
        return true;
    }

    // Records an accepted point with its index in the caller's nail array. The caller checks
    // accepts() first; the grid does not refuse a point here.
    void insert(std::int64_t x, std::int64_t y, std::uint32_t index) {
        const CellKey key{floor_div(x, d_), floor_div(y, d_)};
        cells_[key].push_back(Entry{x, y, index});
        ++count_;
    }

    // Number of accepted points recorded by insert().
    std::size_t size() const { return count_; }

  private:
    struct Entry {
        std::int64_t x;
        std::int64_t y;
        std::uint32_t index;
    };

    struct CellKey {
        std::int64_t cx;
        std::int64_t cy;
        bool operator==(const CellKey &other) const { return cx == other.cx && cy == other.cy; }
    };

    struct CellKeyHash {
        std::size_t operator()(const CellKey &key) const {
            const std::size_t hx = std::hash<std::int64_t>()(key.cx);
            const std::size_t hy = std::hash<std::int64_t>()(key.cy);
            return hx * 1000003u ^ hy;
        }
    };

    // Floor division for a positive divisor: -1 / 10 is -1, so negative coordinates fall in the
    // cell below zero.
    static std::int64_t floor_div(std::int64_t a, std::int64_t b) {
        std::int64_t q = a / b;
        if (a % b != 0 && a < 0)
            --q;
        return q;
    }

    std::int64_t d_;
    std::int64_t d2_;
    std::size_t count_;
    std::unordered_map<CellKey, std::vector<Entry>, CellKeyHash> cells_;
};

} // namespace placement
} // namespace loomora

#endif
