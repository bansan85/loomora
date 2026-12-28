#include "placement/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "placement/delaunay_refine.hpp"
#include "placement/density.hpp"
#include "placement/edges.hpp"
#include "placement/geometry.hpp"
#include "placement/grid.hpp"
#include "placement/outline.hpp"
#include "placement/prng.hpp"
#include "placement/singular.hpp"
#include "placement/sizing.hpp"

namespace loomora {
namespace placement {

namespace {

// Rounds a position given in half micrometres (twice its value in micrometres) to the nearest micrometre,
// ties away from zero, as round_to_um does. Integer arithmetic, so a tie is decided exactly.
std::int64_t round_half_um(std::int64_t twice_um) {
    return twice_um >= 0 ? (twice_um + 1) / 2 : -((-twice_um + 1) / 2);
}

// The distance, in millimetres, under which a node of the mesh lies on a contour (layout_kind,
// research R5). A support has no raster, so its reference pixel is half the grid spacing of the
// mesh. Never less than kOnContourMm.
double mesh_band_mm(std::int64_t spacing_um) {
    return std::max(0.5 * static_cast<double>(spacing_um) / 1000.0, kOnContourMm);
}

// The raster, or a single white pixel when the geometry has no image: a white pixel has no edge and no darkness.
Raster blank_if_empty(const Raster &raster) {
    if (raster.width != 0 && raster.height != 0)
        return raster;
    Raster blank;
    blank.width = 1;
    blank.height = 1;
    blank.luma.assign(1, 255);
    return blank;
}

// The solid shape of the contour mode (ADR 0036), at the frame of the support: the loops of the
// shape in micrometres (the fill outlines of the image, each one closed or an open chain) and the
// shape mask of the image (1 for a pixel of the shape), with its columns and rows. Empty when the
// image is not valid.
struct ShapeDomain {
    std::vector<ShapeLoop> loops;
    std::vector<std::uint8_t> mask;
    std::uint32_t columns;
    std::uint32_t rows;
};

// The solid shape of the image at the frame of the support (the geometry of the nailing area).
ShapeDomain solid_shape(const Geometry &geometry, const Geometry &support) {
    ShapeDomain shape;
    shape.columns = 0;
    shape.rows = 0;
    shape.mask = solid_shape_mask(geometry.raster);
    if (shape.mask.empty())
        return shape;
    shape.columns = geometry.raster.width;
    shape.rows = geometry.raster.height;
    RasterFrame frame = RasterFrame();
    frame.columns = geometry.raster.width;
    frame.rows = geometry.raster.height;
    frame.centre_x_mm = support.centre_x_mm;
    frame.centre_y_mm = support.centre_y_mm;
    frame.width_mm = support.width_mm;
    frame.height_mm = support.height_mm;
    const std::vector<Outline> outlines = trace_solid_outlines(geometry.raster);
    const std::vector<Outline> fills =
        closed_fill_outlines(outlines, geometry.raster.width, geometry.raster.height);
    for (std::size_t i = 0; i < fills.size(); ++i) {
        const std::vector<Point> polygon = outline_polygon(fills[i], frame);
        std::vector<PointUm> points;
        for (std::size_t k = 0; k < polygon.size(); ++k) {
            const PointUm q = PointUm{round_to_um(polygon[k].x), round_to_um(polygon[k].y)};
            if (points.empty() || points.back().x != q.x || points.back().y != q.y)
                points.push_back(q);
        }
        // A closed loop may repeat its first vertex at its end: that copy is dropped. An open chain
        // keeps both ends.
        while (fills[i].closed && points.size() > 1 && points.front().x == points.back().x &&
               points.front().y == points.back().y)
            points.pop_back();
        if (points.size() >= 2)
            shape.loops.push_back(ShapeLoop{points, fills[i].closed});
    }
    return shape;
}

// True when the point lies in the shape (ADR 0036): its pixel at the frame of the support is a shape pixel. The outline of
// the shape lies on the pixel corners, so a point off the outline has the membership of its pixel.
bool in_shape(const ShapeDomain &shape, const Geometry &support, const PointUm &p) {
    if (shape.columns == 0 || shape.rows == 0 || !(support.width_mm > 0.0) || !(support.height_mm > 0.0))
        return false;
    const double left = support.centre_x_mm - support.width_mm / 2.0;
    const double top = support.centre_y_mm + support.height_mm / 2.0;
    const double column = (static_cast<double>(p.x) / 1000.0 - left) * static_cast<double>(shape.columns) / support.width_mm;
    const double row = (top - static_cast<double>(p.y) / 1000.0) * static_cast<double>(shape.rows) / support.height_mm;
    if (!(column >= 0.0 && row >= 0.0 && column < static_cast<double>(shape.columns) &&
          row < static_cast<double>(shape.rows)))
        return false;
    return shape.mask[static_cast<std::size_t>(row) * shape.columns + static_cast<std::size_t>(column)] != 0;
}

// True when a pixel of the shape has its centre in the layout (layout_kind, at the frame of the support): the contour mode
// needs a shape in the layout (ADR 0036). Pixel centres decide, so a shape thinner than a pixel is not seen.
bool shape_in_layout(const ShapeDomain &shape, const Geometry &support) {
    if (shape.columns == 0 || shape.rows == 0 || !(support.width_mm > 0.0) || !(support.height_mm > 0.0))
        return false;
    const double left = support.centre_x_mm - support.width_mm / 2.0;
    const double top = support.centre_y_mm + support.height_mm / 2.0;
    const double pixel_width = support.width_mm / static_cast<double>(shape.columns);
    const double pixel_height = support.height_mm / static_cast<double>(shape.rows);
    for (std::uint32_t r = 0; r < shape.rows; ++r) {
        for (std::uint32_t c = 0; c < shape.columns; ++c) {
            if (shape.mask[static_cast<std::size_t>(r) * shape.columns + c] == 0)
                continue;
            PointUm p;
            p.x = round_to_um(left + (static_cast<double>(c) + 0.5) * pixel_width);
            p.y = round_to_um(top - (static_cast<double>(r) + 0.5) * pixel_height);
            if (layout_kind(support, 0.0, p.x, p.y) != 0)
                return true;
        }
    }
    return false;
}

// The refusal of the contour mode without a shape in the layout (ADR 0036, owner decision). The check and the run both call
// it, so they refuse the same images. Throws std::invalid_argument, "mesh.contours: ...".
void check_shape_in_layout(const ShapeDomain &shape, const Geometry &support) {
    if (!shape_in_layout(shape, support))
        throw std::invalid_argument("mesh.contours: no solid shape of the image lies in the layout");
}

// The nearest micrometre of a position given in micrometres, ties away from zero.
std::int64_t round_um_of(double um) {
    return um < 0.0 ? -static_cast<std::int64_t>(-um + 0.5) : static_cast<std::int64_t>(um + 0.5);
}

// The nodes of a closed loop of the shape for the adaptive grid (ADR 0036): the loop is walked
// from its first vertex, and a node is placed every spacing_um of its length, so the nodes lie on
// the outline of the shape. Positions in micrometres.
std::vector<PointUm> closed_loop_samples(const std::vector<PointUm> &loop,
                                         std::int64_t spacing_um) {
    std::vector<PointUm> samples;
    const std::size_t n = loop.size();
    if (n < 2 || spacing_um < 1)
        return samples;
    const double step = static_cast<double>(spacing_um);
    double next = 0.0;   // arc length of the next node
    double walked = 0.0; // arc length at the start of the current side
    for (std::size_t i = 0; i < n; ++i) {
        const PointUm &a = loop[i];
        const PointUm &b = loop[(i + 1) % n];
        const double dx = static_cast<double>(b.x - a.x);
        const double dy = static_cast<double>(b.y - a.y);
        const double length = std::sqrt(dx * dx + dy * dy);
        if (length <= 0.0)
            continue;
        while (next < walked + length) {
            const double f = (next - walked) / length;
            PointUm p;
            p.x = round_um_of(static_cast<double>(a.x) + f * dx);
            p.y = round_um_of(static_cast<double>(a.y) + f * dy);
            samples.push_back(p);
            next += step;
        }
        walked += length;
    }
    return samples;
}

// The nodes of an open chain of the shape for the adaptive grid (ADR 0036): n = max(1, round(L /
// spacing_um)) nodes, where L is the length of the chain, placed as place_on_open_arc places them.
// Positions in micrometres.
std::vector<PointUm> open_chain_samples(const std::vector<PointUm> &chain,
                                        std::int64_t spacing_um) {
    if (chain.size() < 2 || spacing_um < 1)
        return std::vector<PointUm>();
    std::vector<Point> millimetres(chain.size());
    for (std::size_t i = 0; i < chain.size(); ++i) {
        millimetres[i].x = static_cast<double>(chain[i].x) / 1000.0;
        millimetres[i].y = static_cast<double>(chain[i].y) / 1000.0;
    }
    const double length_um = open_arc_length(millimetres) * 1000.0;
    // The count is rounded half up, then kept between 1 and the largest 32-bit value, so the cast
    // is defined.
    const double rounded = std::floor(length_um / static_cast<double>(spacing_um) + 0.5);
    const double largest = static_cast<double>(std::numeric_limits<std::uint32_t>::max());
    const double count = std::min(std::max(1.0, rounded), largest);
    return place_on_open_arc(millimetres, static_cast<std::uint32_t>(count));
}

// The outer contour of the support in integer micrometres: the loop that loop_samples walks for the
// outline member.
std::vector<PointUm> outer_contour_um(const Geometry &support) {
    std::vector<PointUm> loop;
    loop.reserve(support.outline.size());
    for (std::size_t i = 0; i < support.outline.size(); ++i)
        loop.push_back(
            PointUm{round_to_um(support.outline[i].x), round_to_um(support.outline[i].y)});
    return loop;
}

// The rules of the outline nodes of a mesh: their spacing, the kind of a sample (0 for a sample
// outside the layout), the distance to the support edge and the cancel request.
struct LoopRules {
    std::int64_t spacing_um;
    std::function<std::uint32_t(const PointUm &)> kind_of;
    std::function<bool(const PointUm &)> clear;
    std::function<bool()> attempt;
};

// Appends to `nails` the samples of `loops` (loop_samples) that lie in the layout, clear the
// support edge and keep the minimum distance of `kept`, which takes them. The other samples of the
// layout are counted in `refused`. Returns false when the run is cancelled.
bool add_loop_nails(const std::vector<ShapeLoop> &loops, const LoopRules &rules, DistanceGrid &kept,
                    std::vector<PlacedNail> &nails, std::uint64_t &refused) {
    for (std::size_t k = 0; k < loops.size(); ++k) {
        const std::vector<PointUm> samples = loop_samples(loops[k], rules.spacing_um);
        for (std::size_t i = 0; i < samples.size(); ++i) {
            if (!rules.attempt())
                return false;
            const std::uint32_t kind = rules.kind_of(samples[i]);
            if (kind == 0)
                continue;
            if (!rules.clear(samples[i]) || !kept.accepts(samples[i].x, samples[i].y)) {
                ++refused;
                continue;
            }
            kept.insert(samples[i].x, samples[i].y, static_cast<std::uint32_t>(nails.size()));
            PlacedNail nail;
            nail.kind = kind;
            nail.x_um = samples[i].x;
            nail.y_um = samples[i].y;
            nails.push_back(nail);
        }
    }
    return true;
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
    double band_mm;    // the contour tolerance of the kind of a node (mesh_band_mm)
    DistanceGrid grid; // the minimum distance among the nodes kept by this run
    MeshRun run;

    // The left and top edges of the box, which its centre sets.
    Walk(const Geometry &g, const MeshHooks &h, std::int64_t s, std::int64_t d_min_um)
        : geometry(g), hooks(h), spacing_um(s),
          left_um(round_to_um(g.centre_x_mm - g.width_mm / 2.0)),
          top_um(round_to_um(g.centre_y_mm + g.height_mm / 2.0)), band_mm(mesh_band_mm(s)),
          grid(d_min_um), run() {}

    // Visits the node (p, q). Returns false when the run must stop.
    bool visit(std::int64_t p, std::int64_t q) {
        if (!hooks.attempt()) {
            run.cancelled = true;
            return false;
        }
        const std::int64_t x = round_half_um(2 * left_um + p * spacing_um);
        const std::int64_t y = round_half_um(2 * top_um - q * spacing_um);
        // The support and its contours (spec 008, FR-012): a node outside the outline, or strictly inside an exclusion
        // zone, is not kept; a node on the outer or an exclusion contour keeps the kind of that contour.
        const std::uint32_t kind = layout_kind(geometry, band_mm, x, y);
        if (kind == 0)
            return true;
        if (!grid.accepts(x, y)) {
            ++run.dropped_min_distance;
            return true;
        }
        if (!hooks.accepts(PointUm{x, y}))
            return true;
        grid.insert(x, y, static_cast<std::uint32_t>(run.placed));
        PlacedNail nail;
        nail.kind = kind;
        nail.x_um = x;
        nail.y_um = y;
        hooks.add(nail);
        ++run.placed;
        return true;
    }
};

} // namespace

std::vector<PointUm> loop_samples(const ShapeLoop &shape_loop, std::int64_t spacing_um) {
    if (!shape_loop.closed)
        return open_chain_samples(shape_loop.points, spacing_um);
    return closed_loop_samples(shape_loop.points, spacing_um);
}

void check_grid_cap(const Geometry &geometry, std::int64_t spacing_um) {
    const std::int64_t width_um = round_to_um(geometry.width_mm);
    const std::int64_t height_um = round_to_um(geometry.height_mm);
    if (width_um <= 0 || height_um <= 0)
        return;
    const std::int64_t nx = (width_um + spacing_um - 1) / spacing_um;
    const std::int64_t ny = (height_um + spacing_um - 1) / spacing_um;
    if (nx > kMeshMaxCellsSide || ny > kMeshMaxCellsSide)
        throw std::invalid_argument(
            "grid_spacing_mm: the grid would have more than 4096 x 4096 cells");
}

MeshRun adaptive_grid(const Geometry &geometry, const EdgeStrength &edges, std::int64_t spacing_um,
                      std::int64_t min_distance_um, const MeshHooks &hooks) {
    if (spacing_um < 2)
        throw std::invalid_argument("adaptive_grid: the spacing must be at least 2 micrometres");
    if (edges.width == 0 || edges.height == 0 ||
        edges.values.size() != static_cast<std::size_t>(edges.width) * edges.height)
        throw std::invalid_argument("adaptive_grid: the edge map does not match the image");
    // The cap is checked before any cell is visited (decision D4 of tasks.md).
    check_grid_cap(geometry, spacing_um);

    Walk walk(geometry, hooks, spacing_um, min_distance_um);
    const std::int64_t width_um = round_to_um(geometry.width_mm);
    const std::int64_t height_um = round_to_um(geometry.height_mm);
    if (width_um <= 0 || height_um <= 0)
        return walk.run;

    // The coarse cells cover the box: nx columns and ny rows of side spacing_um (the last ones may stick out).
    const std::int64_t nx = (width_um + spacing_um - 1) / spacing_um;
    const std::int64_t ny = (height_um + spacing_um - 1) / spacing_um;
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

std::int64_t grown_spacing_um(std::int64_t spacing_um) {
    // 2 % of the spacing rounded up: ceil(2 s / 100) = (2 s + 99) / 100 for s >= 1, so the spacing always grows.
    return spacing_um + (2 * spacing_um + 99) / 100;
}

namespace {

// The input of the Delaunay refinement for the geometry at spacing_um: the frame, the outline and the
// exclusion zones. The size criterion is set by the caller (the checks do not need it).
DelaunayInput delaunay_input_of(const Geometry &geometry, std::int64_t spacing_um) {
    DelaunayInput input;
    input.frame = FrameBox{geometry.width_mm, geometry.height_mm, geometry.centre_x_mm, geometry.centre_y_mm};
    input.outline = geometry.outline;
    input.exclusions = geometry.exclusions;
    input.spacing_um = spacing_um;
    return input;
}

// The Delaunay nodes of one spacing (research R8): the refinement of the initial Poisson points,
// whose radii follow the density field (rule R7), sized by the field through target_size_um. The
// refinement refuses the nodes that clear rejects. Then the nodes closer than the minimum distance
// to a node kept before are dropped, in generation order.
std::vector<PlacedNail> delaunay_nodes(const Geometry &geometry, const DensityField &field,
                                       const FrameBox &frame, std::int64_t spacing_um,
                                       std::int64_t min_distance_um, std::uint64_t seed,
                                       std::uint64_t &dropped, const ShapeDomain *shape,
                                       std::uint64_t &constraint_dropped,
                                       const std::function<bool(const PointUm &)> &clear) {
    DelaunayInput input = delaunay_input_of(geometry, spacing_um);
    input.density = &field;
    input.outline_nails = false; // mesh_placement samples the outline itself
    input.node_accepts = clear;
    // The contour mode (ADR 0036): the nails lie in the solid shape, and its outline is a constraint of the triangulation.
    if (shape != NULL) {
        input.contour_domain = true;
        input.shape_loops = shape->loops;
        input.shape_inside = [shape, &geometry](const PointUm &p) { return in_shape(*shape, geometry, p); };
    }
    // The argument is a position in micrometres (a double, from the triangle centroid); the field is read at the
    // micrometre that holds it.
    input.target_squared_um2 = [&field, &frame, spacing_um](double x_um, double y_um) -> double {
        const PointUm p = PointUm{round_to_um(x_um / 1000.0), round_to_um(y_um / 1000.0)};
        const double h = target_size_um(density_at(field, frame, p), spacing_um);
        return h * h;
    };
    Prng prng(seed);
    const DelaunayResult refined = delaunay_refine(input, prng);

    dropped = refined.dropped_min_distance;
    constraint_dropped = refined.dropped_constraint_sides;
    const double band_mm = mesh_band_mm(spacing_um);
    DistanceGrid grid(min_distance_um);
    std::vector<PlacedNail> nails;
    for (std::size_t i = 0; i < refined.nails.size(); ++i) {
        const PointUm &q = refined.nails[i];
        // The kind of the node: on the outer or an exclusion contour, or interior (layout_kind).
        const std::uint32_t kind = layout_kind(geometry, band_mm, q.x, q.y);
        if (kind == 0)
            continue; // not in the layout: the refinement keeps the nodes of the layout only
        if (!grid.accepts(q.x, q.y)) {
            ++dropped;
            continue;
        }
        grid.insert(q.x, q.y, static_cast<std::uint32_t>(nails.size()));
        PlacedNail nail;
        nail.kind = kind;
        nail.x_um = q.x;
        nail.y_um = q.y;
        nails.push_back(nail);
    }
    return nails;
}

} // namespace

void check_mesh_input(const Params &params, const Geometry &geometry, std::int64_t spacing_um) {
    if (contours_on(params)) {
        const Geometry support = geometry_in_nailing_area(geometry, params);
        check_shape_in_layout(solid_shape(geometry, support), support);
    }
    if (params.mesh_method == kAdaptiveGrid) {
        check_grid_cap(geometry, spacing_um);
        return;
    }
    std::string field;
    std::string reason;
    if (!delaunay_validate(delaunay_input_of(geometry, spacing_um), &field, &reason))
        throw std::invalid_argument(field + ": " + reason);
}

MeshPlacement mesh_placement(const Params &params, const Geometry &geometry, std::int64_t spacing_um,
                             std::int64_t min_distance_um, const std::function<bool()> &attempt) {
    MeshPlacement out;
    out.cancelled = false;
    out.spacing_um = spacing_um;
    out.dropped_min_distance = 0;
    out.dropped_constraint_sides = 0;

    // The outline, the exclusions and the frame of the grid in the nailing area; the image is the
    // one of the geometry given.
    const Geometry support = geometry_in_nailing_area(geometry, params);
    // The floored Sobel strength of the image is the edge strength of the adaptive grid (decision D3). The
    // density field at 100 % is the darkness of the image (research R8), for the sizes of the Delaunay mode.
    const bool adaptive = params.mesh_method == kAdaptiveGrid;
    // Without an image (the nailing-area-only grid) the image is one white pixel: no edge and a
    // uniform field.
    const Raster image = blank_if_empty(geometry.raster);
    EdgeStrength edges;
    edges.width = image.width;
    edges.height = image.height;
    if (adaptive)
        edges.values = edge_map(image, kSobel, 0, 0);
    const FrameBox frame = {support.width_mm, support.height_mm, support.centre_x_mm, support.centre_y_mm};
    const DensityField field = adaptive ? DensityField() : density_field(image, 100.0);
    // The contour mode (ADR 0036): the solid shape at the frame of the support; without it the mesh takes the layout only.
    const bool contours = contours_on(params);
    const ShapeDomain shape = contours ? solid_shape(geometry, support) : ShapeDomain();
    if (contours)
        check_shape_in_layout(shape, support);
    // Every node of the mesh keeps the minimum distance from the outer contour of the support,
    // unless params.support_edge_rule is false: the distance rule of the nodes
    // (clear_of_outer_contour, geometry.hpp).
    const auto clear = [&geometry, &params, min_distance_um](const PointUm &p) {
        return !params.support_edge_rule ||
               clear_of_outer_contour(geometry.outline, min_distance_um, p);
    };

    for (;;) {
        out.nails.clear();
        if (adaptive) {
            MeshHooks hooks;
            hooks.attempt = attempt;
            // The outline nodes come first, at the spacing (loop_samples; the layout and the
            // minimum distance decide): the loops of the shape in the contour mode, the outer
            // contour with the outline member. Then the grid nodes, on the same minimum distance.
            // Without either, the grid alone.
            DistanceGrid kept(min_distance_um);
            std::uint64_t refused =
                0; // nodes closer than the minimum distance to a node kept before (outline nodes)
            if (contours || params.outline) {
                const ShapeLoop outer{outer_contour_um(support), true};
                const std::vector<ShapeLoop> outline_loops(1, outer);
                const std::vector<ShapeLoop> &loops = contours ? shape.loops : outline_loops;
                const double band_mm = mesh_band_mm(out.spacing_um);
                // The samples of the outer contour lie on it by construction: their kind is the
                // boundary.
                const LoopRules rules = {
                    out.spacing_um,
                    [contours, &support, band_mm](const PointUm &p) -> std::uint32_t {
                        return contours ? layout_kind(support, band_mm, p.x, p.y)
                                        : static_cast<std::uint32_t>(kKindBoundary);
                    },
                    clear, attempt};
                if (!add_loop_nails(loops, rules, kept, out.nails, refused)) {
                    out.cancelled = true;
                    return out;
                }
                if (contours) {
                    hooks.accepts = [&shape, &support, &clear, &kept,
                                     &refused](const PointUm &p) -> bool {
                        if (!in_shape(shape, support, p))
                            return false;
                        if (!clear(p)) {
                            ++refused;
                            return false;
                        }
                        if (!kept.accepts(p.x, p.y)) {
                            ++refused;
                            return false;
                        }
                        return true;
                    };
                } else {
                    // The grid leaves the outline to the samples above, so a node on it takes no
                    // nail here.
                    hooks.accepts = [&support, &band_mm, &clear, &kept,
                                     &refused](const PointUm &p) -> bool {
                        if (layout_kind(support, band_mm, p.x, p.y) == kKindBoundary)
                            return false;
                        if (!clear(p)) {
                            ++refused;
                            return false;
                        }
                        if (!kept.accepts(p.x, p.y)) {
                            ++refused;
                            return false;
                        }
                        return true;
                    };
                }
                hooks.add = [&out, &kept](const PlacedNail &nail) {
                    kept.insert(nail.x_um, nail.y_um, static_cast<std::uint32_t>(out.nails.size()));
                    out.nails.push_back(nail);
                };
            } else {
                hooks.accepts = [&clear, &refused](const PointUm &p) -> bool {
                    if (!clear(p)) {
                        ++refused;
                        return false;
                    }
                    return true;
                };
                hooks.add = [&out](const PlacedNail &nail) { out.nails.push_back(nail); };
            }
            const MeshRun run = adaptive_grid(support, edges, out.spacing_um, min_distance_um, hooks);
            if (run.cancelled) {
                out.cancelled = true;
                return out;
            }
            out.dropped_min_distance = run.dropped_min_distance + refused;
        } else {
            if (!attempt()) {
                out.cancelled = true;
                return out;
            }
            out.dropped_min_distance = 0;
            // With the outline member, one nail every spacing along the outline comes first, as in
            // the adaptive grid, and no vertex lies closer than the spacing to one of them. The
            // contour mode takes the vertices of its contours.
            std::uint64_t refused = 0;
            DistanceGrid kept(min_distance_um);
            DistanceGrid near_outline(std::max(out.spacing_um, min_distance_um));
            if (params.outline && !contours) {
                const std::vector<ShapeLoop> loops(1, ShapeLoop{outer_contour_um(support), true});
                const LoopRules rules = {out.spacing_um,
                                         [](const PointUm &) -> std::uint32_t {
                                             return static_cast<std::uint32_t>(kKindBoundary);
                                         },
                                         clear, attempt};
                if (!add_loop_nails(loops, rules, kept, out.nails, refused)) {
                    out.cancelled = true;
                    return out;
                }
                for (std::size_t i = 0; i < out.nails.size(); ++i)
                    near_outline.insert(out.nails[i].x_um, out.nails[i].y_um,
                                        static_cast<std::uint32_t>(i));
            }
            const auto gives_way = [&clear, &near_outline](const PointUm &p) {
                return clear(p) && near_outline.accepts(p.x, p.y);
            };
            const std::vector<PlacedNail> vertices =
                delaunay_nodes(support, field, frame, out.spacing_um, min_distance_um, params.seed,
                               out.dropped_min_distance, contours ? &shape : NULL,
                               out.dropped_constraint_sides, gives_way);
            out.nails.insert(out.nails.end(), vertices.begin(), vertices.end());
            out.dropped_min_distance += refused;
        }
        // The count cap: the spacing grows in 2 % steps until the nodes fit the requested count (Q5).
        if (out.nails.size() <= static_cast<std::size_t>(params.count))
            return out;
        out.spacing_um = grown_spacing_um(out.spacing_um);
    }
}

} // namespace placement
} // namespace loomora
