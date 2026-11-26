#include "placement/mesh.hpp"

#include <algorithm>
#include <cstddef>
#include <stdexcept>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/grid.hpp"

namespace loomora {
namespace placement {

namespace {

// Rounds a position given in half micrometres (twice its value in micrometres) to the nearest micrometre,
// ties away from zero, as round_to_um does. Integer arithmetic, so a tie is decided exactly.
std::int64_t round_half_um(std::int64_t twice_um) {
    return twice_um >= 0 ? (twice_um + 1) / 2 : -((-twice_um + 1) / 2);
}

// The candidate nodes of one run. The lattice of the nodes has half the spacing: the fine column p counts the
// half steps from the left edge of the box and the fine row q the half steps down from its top edge, so the
// corners of the cells lie on the even rows and columns. Each node is visited once, in row-major order.
struct Walk {
    const Geometry &geometry;
    const MeshHooks &hooks;
    std::int64_t spacing_um;
    std::int64_t left_um;
    std::int64_t top_um;
    DistanceGrid grid; // the minimum distance among the nodes kept by this run
    MeshRun run;

    Walk(const Geometry &g, const MeshHooks &h, std::int64_t s, std::int64_t d_min_um)
        : geometry(g), hooks(h), spacing_um(s), left_um(round_to_um(-g.width_mm / 2.0)),
          top_um(round_to_um(g.height_mm / 2.0)), grid(d_min_um), run() {}

    // True when the point (in micrometres) is inside the support and outside every exclusion zone.
    bool inside(std::int64_t x_um, std::int64_t y_um) const {
        const double x = static_cast<double>(x_um) / 1000.0;
        const double y = static_cast<double>(y_um) / 1000.0;
        if (!point_in_polygon(x, y, geometry.outline))
            return false;
        for (std::size_t z = 0; z < geometry.exclusions.size(); ++z) {
            if (point_in_polygon(x, y, geometry.exclusions[z]))
                return false;
        }
        return true;
    }

    // Visits the node (p, q). Returns false when the run must stop.
    bool visit(std::int64_t p, std::int64_t q) {
        if (!hooks.attempt()) {
            run.cancelled = true;
            return false;
        }
        const std::int64_t x = round_half_um(2 * left_um + p * spacing_um);
        const std::int64_t y = round_half_um(2 * top_um - q * spacing_um);
        if (!inside(x, y))
            return true;
        if (!grid.accepts(x, y)) {
            ++run.dropped_min_distance;
            return true;
        }
        if (!hooks.accepts(PointUm{x, y}))
            return true;
        grid.insert(x, y, static_cast<std::uint32_t>(run.placed));
        PlacedNail nail;
        nail.kind = kKindInterior;
        nail.x_um = x;
        nail.y_um = y;
        hooks.add(nail);
        ++run.placed;
        return true;
    }
};

} // namespace

MeshRun adaptive_grid(const Geometry &geometry, const EdgeStrength &edges, std::int64_t spacing_um,
                      std::int64_t min_distance_um, const MeshHooks &hooks) {
    if (spacing_um < 2)
        throw std::invalid_argument("adaptive_grid: the spacing must be at least 2 micrometres");
    if (edges.width == 0 || edges.height == 0 ||
        edges.values.size() != static_cast<std::size_t>(edges.width) * edges.height)
        throw std::invalid_argument("adaptive_grid: the edge map does not match the picture");

    Walk walk(geometry, hooks, spacing_um, min_distance_um);
    const std::int64_t width_um = round_to_um(geometry.width_mm);
    const std::int64_t height_um = round_to_um(geometry.height_mm);
    if (width_um <= 0 || height_um <= 0)
        return walk.run;

    // The coarse cells cover the box: nx columns and ny rows of side spacing_um (the last ones may stick out).
    const std::int64_t nx = (width_um + spacing_um - 1) / spacing_um;
    const std::int64_t ny = (height_um + spacing_um - 1) / spacing_um;
    // The cap is counted on the coarse cells, before any of them is visited (decision D4 of tasks.md): a grid
    // of more than 4096 cells on a side is refused, with the field grid_spacing_mm.
    if (nx > kMeshMaxCellsSide || ny > kMeshMaxCellsSide)
        throw std::invalid_argument("grid_spacing_mm: the grid would have more than 4096 x 4096 cells");
    const std::int64_t pw = edges.width;
    const std::int64_t ph = edges.height;

    // The cell of each pixel: its centre lies at (2 c + 1) / (2 pw) of the width (row 0 at the top for the
    // rows), and the cell is the integer part of that position in units of the spacing. The cell index is
    // below nx (ny) because the centre lies inside the box.
    std::vector<std::int64_t> column_of(static_cast<std::size_t>(pw));
    for (std::int64_t c = 0; c < pw; ++c)
        column_of[static_cast<std::size_t>(c)] = (2 * c + 1) * width_um / (2 * pw * spacing_um);
    std::vector<std::int64_t> row_of(static_cast<std::size_t>(ph));
    for (std::int64_t r = 0; r < ph; ++r)
        row_of[static_cast<std::size_t>(r)] = (2 * r + 1) * height_um / (2 * ph * spacing_um);

    // Row by row: the pixels of a coarse row are summed, the refined cells of the row are marked, then the
    // nodes of its two lattice rows are visited. Only two rows of marks are kept.
    const std::size_t columns = static_cast<std::size_t>(nx);
    std::vector<std::uint64_t> sum(columns);
    std::vector<std::uint64_t> count(columns);
    std::vector<std::uint8_t> above(columns, 0); // refined cells of the coarse row above
    std::vector<std::uint8_t> cur(columns, 0);   // refined cells of the coarse row
    std::int64_t next_row = 0;                   // first pixel row not summed yet
    for (std::int64_t j = 0; j <= ny; ++j) {
        std::fill(sum.begin(), sum.end(), 0);
        std::fill(count.begin(), count.end(), 0);
        if (j < ny) {
            for (; next_row < ph && row_of[static_cast<std::size_t>(next_row)] <= j; ++next_row) {
                for (std::int64_t c = 0; c < pw; ++c) {
                    const std::size_t i = static_cast<std::size_t>(column_of[static_cast<std::size_t>(c)]);
                    sum[i] += edges.values[static_cast<std::size_t>(next_row * pw + c)];
                    ++count[i];
                }
            }
            // The mean of the pixels is above kMeshRefineMean: sum > kMeshRefineMean * count, in integers.
            for (std::size_t i = 0; i < columns; ++i) {
                const bool refined = count[i] > 0 && sum[i] > static_cast<std::uint64_t>(kMeshRefineMean) * count[i];
                cur[i] = refined ? 1 : 0;
            }
        } else {
            std::fill(cur.begin(), cur.end(), 0); // below the last row: nothing is refined
        }

        // The lattice row 2 j is the top edge of coarse row j. Its corners are always nodes; an odd column is
        // the middle of a horizontal edge, a node when one of the two cells sharing it is refined.
        for (std::int64_t p = 0; p <= 2 * nx; ++p) {
            bool node = true;
            if (p % 2 == 1) {
                const std::size_t i = static_cast<std::size_t>((p - 1) / 2);
                node = above[i] != 0 || cur[i] != 0;
            }
            if (node && !walk.visit(p, 2 * j))
                return walk.run;
        }
        // The lattice row 2 j + 1 is the middle of coarse row j. An odd column is the centre of a cell, a node
        // when the cell is refined; an even column is the middle of a vertical edge, a node when one of the
        // two cells sharing it is refined.
        if (j < ny) {
            for (std::int64_t p = 0; p <= 2 * nx; ++p) {
                bool node = false;
                if (p % 2 == 1) {
                    node = cur[static_cast<std::size_t>((p - 1) / 2)] != 0;
                } else {
                    const std::int64_t i = p / 2;
                    node = (i >= 1 && cur[static_cast<std::size_t>(i - 1)] != 0) ||
                           (i < nx && cur[static_cast<std::size_t>(i)] != 0);
                }
                if (node && !walk.visit(p, 2 * j + 1))
                    return walk.run;
            }
        }
        above.swap(cur);
    }
    return walk.run;
}

} // namespace placement
} // namespace loomora
