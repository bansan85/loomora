// Adaptive grid of the mesh placement (spec 005, T058 part and T060; research R8): a flat image gives
// the requested spacing within 10 % (SC-008), the nodes are the cell corners, a cell whose mean edge
// strength is above 16 is refined once (four cells of half the spacing), the support and the exclusion
// zones are respected, every nail is of kind interior, the nodes come in row-major order, and an attempt
// that asks to stop ends the grid. The count cap and the minimum distance are tested with the wiring (T064).
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/mesh.hpp"
#include "placement/outline.hpp"
#include "placement/params.hpp"
#include "placement/placement.hpp"
#include "placement/singular.hpp"
#include "placement/sizing.hpp"

using loomora::placement::EdgeStrength;
using loomora::placement::Geometry;
using loomora::placement::MeshHooks;
using loomora::placement::MeshRun;
using loomora::placement::PlacedNail;
using loomora::placement::Point;
using loomora::placement::PointUm;
using loomora::placement::ShapeLoop;
using loomora::placement::adaptive_grid;
using loomora::placement::kKindInterior;
using loomora::placement::loop_samples;
using loomora::placement::point_in_polygon;
using loomora::placement::target_size_um;

namespace {

// Spacing of 10 mm and minimum distance of 1 mm, in micrometres.
constexpr std::int64_t kSpacing = 10000;
constexpr std::int64_t kDMin = 1000;

// A frame of width_mm by height_mm centred on the origin. Its outline is the rectangle inset by inset_mm, so
// the lattice nodes on the edges of the box lie outside the support, where a polygon has no defined boundary.
Geometry frame(double width_mm, double height_mm, double inset_mm) {
    Geometry g;
    g.width_mm = width_mm;
    g.height_mm = height_mm;
    const double x0 = -width_mm / 2.0 + inset_mm;
    const double x1 = width_mm / 2.0 - inset_mm;
    const double y0 = -height_mm / 2.0 + inset_mm;
    const double y1 = height_mm / 2.0 - inset_mm;
    const Point corners[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    g.outline.assign(corners, corners + 4);
    g.raster.width = 0;
    g.raster.height = 0;
    return g;
}

// A closed square polygon of corners (x0, y0) and (x1, y1), in millimetres.
std::vector<Point> square(double x0, double y0, double x1, double y1) {
    const Point corners[4] = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    return std::vector<Point>(corners, corners + 4);
}

// An image of width by height pixels whose edge strengths all have the same value.
EdgeStrength image(std::uint32_t width, std::uint32_t height, std::uint8_t value) {
    EdgeStrength edges;
    edges.width = width;
    edges.height = height;
    edges.values.assign(static_cast<std::size_t>(width) * height, value);
    return edges;
}

// The pixel (column, row) of a 100 by 100 image of 1 mm pixels, row 0 at the top: its index.
std::size_t pixel(std::uint32_t column, std::uint32_t row) {
    return static_cast<std::size_t>(row) * 100u + column;
}

struct Outcome {
    MeshRun run;
    std::vector<PlacedNail> nails;
};

// Runs the adaptive grid with every candidate accepted and every attempt allowed.
Outcome run_grid(const Geometry &geometry, const EdgeStrength &edges, std::int64_t spacing_um) {
    Outcome out;
    MeshHooks hooks;
    hooks.accepts = [](const PointUm &) -> bool { return true; };
    hooks.add = [&out](const PlacedNail &nail) { out.nails.push_back(nail); };
    hooks.attempt = []() -> bool { return true; };
    out.run = adaptive_grid(geometry, edges, spacing_um, kDMin, hooks);
    return out;
}

bool has_node(const std::vector<PlacedNail> &nails, std::int64_t x_um, std::int64_t y_um) {
    for (const PlacedNail &nail : nails) {
        if (nail.x_um == x_um && nail.y_um == y_um)
            return true;
    }
    return false;
}

// The kind of the nail at (x_um, y_um), or 0 when the run placed no nail there.
std::uint32_t kind_at(const std::vector<PlacedNail> &nails, std::int64_t x_um, std::int64_t y_um) {
    for (const PlacedNail &nail : nails) {
        if (nail.x_um == x_um && nail.y_um == y_um)
            return nail.kind;
    }
    return 0;
}

} // namespace

TEST_CASE("a flat image gives the requested spacing within 10 percent", "[placement][mesh]") {
    const Geometry geometry = frame(100.0, 100.0, 0.3);
    const Outcome out = run_grid(geometry, image(100, 100, 0), kSpacing);

    REQUIRE_FALSE(out.run.cancelled);
    // The lattice nodes inside the support: -40 mm to 40 mm in each direction, 9 by 9.
    REQUIRE(out.nails.size() == 81u);
    // The nearest neighbour of each node is at the spacing: within 10 % (SC-008), and exactly on the lattice.
    for (std::size_t i = 0; i < out.nails.size(); ++i) {
        std::int64_t best = -1;
        for (std::size_t j = 0; j < out.nails.size(); ++j) {
            if (i == j)
                continue;
            const std::int64_t dx = out.nails[i].x_um - out.nails[j].x_um;
            const std::int64_t dy = out.nails[i].y_um - out.nails[j].y_um;
            const std::int64_t d2 = dx * dx + dy * dy;
            if (best < 0 || d2 < best)
                best = d2;
        }
        REQUIRE(best >= 9000 * 9000);
        REQUIRE(best <= 11000 * 11000);
        REQUIRE(best == kSpacing * kSpacing);
    }
}

TEST_CASE("the exclusion zones and the support are respected", "[placement][mesh]") {
    Geometry geometry = frame(100.0, 100.0, 0.3);
    geometry.exclusions.push_back(square(-25.0, -25.0, 25.0, 25.0));
    const Outcome out = run_grid(geometry, image(100, 100, 0), kSpacing);

    // The 81 nodes of the support less the 25 inside the zone (|x| and |y| at most 20 mm).
    REQUIRE(out.nails.size() == 56u);
    for (const PlacedNail &nail : out.nails) {
        const double x = static_cast<double>(nail.x_um) / 1000.0;
        const double y = static_cast<double>(nail.y_um) / 1000.0;
        REQUIRE(point_in_polygon(x, y, geometry.outline));
        REQUIRE_FALSE(point_in_polygon(x, y, geometry.exclusions[0]));
    }
}

TEST_CASE("the nails are interior, unique and in row-major order", "[placement][mesh]") {
    // The cell in column 5 and row 5 (x from 0 to 10 mm, y from -10 to 0 mm) is refined, so the nodes of
    // the two levels are mixed: the order must hold across both.
    Geometry geometry = frame(100.0, 100.0, 0.3);
    EdgeStrength edges = image(100, 100, 0);
    for (std::uint32_t row = 50; row < 60; ++row) {
        for (std::uint32_t column = 50; column < 60; ++column)
            edges.values[pixel(column, row)] = 17;
    }
    const Outcome out = run_grid(geometry, edges, kSpacing);

    REQUIRE(out.nails.size() == 86u);
    std::set<std::pair<std::int64_t, std::int64_t> > positions;
    for (std::size_t k = 0; k < out.nails.size(); ++k) {
        REQUIRE(out.nails[k].kind == kKindInterior);
        positions.insert(std::make_pair(out.nails[k].x_um, out.nails[k].y_um));
        if (k > 0) {
            const PlacedNail &prev = out.nails[k - 1];
            const PlacedNail &cur = out.nails[k];
            // Row 0 at the top: the rows go down, and each row goes from left to right.
            REQUIRE((prev.y_um > cur.y_um || (prev.y_um == cur.y_um && prev.x_um < cur.x_um)));
        }
    }
    REQUIRE(positions.size() == out.nails.size());
}

TEST_CASE("a cell whose mean edge strength is above 16 is refined once", "[placement][mesh]") {
    const Geometry geometry = frame(100.0, 100.0, 0.3);

    // A mean of 16 is not above 16: the plain lattice of 81 nodes.
    REQUIRE(run_grid(geometry, image(100, 100, 16), kSpacing).nails.size() == 81u);
    // A mean of 17 refines every cell: the lattice of 5 mm, 19 by 19 nodes inside the support.
    REQUIRE(run_grid(geometry, image(100, 100, 17), kSpacing).nails.size() == 361u);

    // Only the cell of column 5 and row 5 is refined: its five new nodes are added to the 81 of the lattice.
    EdgeStrength one_cell = image(100, 100, 0);
    for (std::uint32_t row = 50; row < 60; ++row) {
        for (std::uint32_t column = 50; column < 60; ++column)
            one_cell.values[pixel(column, row)] = 17;
    }
    const Outcome refined = run_grid(geometry, one_cell, kSpacing);
    REQUIRE(refined.nails.size() == 86u);
    REQUIRE(has_node(refined.nails, 5000, -10000));
    REQUIRE(has_node(refined.nails, 0, -5000));
    REQUIRE(has_node(refined.nails, 5000, -5000));
    REQUIRE(has_node(refined.nails, 10000, -5000));
    REQUIRE(has_node(refined.nails, 5000, 0));
}

TEST_CASE("the refinement uses the mean of the cell, not its maximum", "[placement][mesh]") {
    const Geometry geometry = frame(100.0, 100.0, 0.3);

    // Half the pixels of the cell (column 5, row 5) have the value v, the others 0: the mean is v / 2.
    // v = 32 gives a mean of 16 (not refined), v = 34 a mean of 17 (refined).
    EdgeStrength half = image(100, 100, 0);
    for (std::uint32_t row = 50; row < 60; ++row) {
        for (std::uint32_t column = 50; column < 60; column += 2)
            half.values[pixel(column, row)] = 32;
    }
    REQUIRE(run_grid(geometry, half, kSpacing).nails.size() == 81u);

    for (std::uint32_t row = 50; row < 60; ++row) {
        for (std::uint32_t column = 50; column < 60; column += 2)
            half.values[pixel(column, row)] = 34;
    }
    REQUIRE(run_grid(geometry, half, kSpacing).nails.size() == 86u);
}

TEST_CASE("an attempt that asks to stop ends the grid", "[placement][mesh]") {
    const Geometry geometry = frame(100.0, 100.0, 0.3);
    const EdgeStrength edges = image(100, 100, 0);

    int calls = 0;
    std::vector<PlacedNail> nails;
    MeshHooks hooks;
    hooks.accepts = [](const PointUm &) -> bool { return true; };
    hooks.add = [&nails](const PlacedNail &nail) { nails.push_back(nail); };
    hooks.attempt = [&calls]() -> bool { return ++calls < 5; };
    const MeshRun run = adaptive_grid(geometry, edges, kSpacing, kDMin, hooks);

    REQUIRE(run.cancelled);
    REQUIRE(calls == 5); // no call after the one that asked to stop
    REQUIRE(nails.size() <= 4u);
}

TEST_CASE("a node refused by accepts is not added", "[placement][mesh]") {
    const Geometry geometry = frame(100.0, 100.0, 0.3);
    const EdgeStrength edges = image(100, 100, 0);

    std::size_t added = 0;
    MeshHooks hooks;
    hooks.accepts = [](const PointUm &) -> bool { return false; };
    hooks.add = [&added](const PlacedNail &) { ++added; };
    hooks.attempt = []() -> bool { return true; };
    const MeshRun run = adaptive_grid(geometry, edges, kSpacing, kDMin, hooks);

    REQUIRE_FALSE(run.cancelled);
    REQUIRE(added == 0u);
}

TEST_CASE("an edge map that does not match the image is refused", "[placement][mesh]") {
    const Geometry geometry = frame(100.0, 100.0, 0.3);
    EdgeStrength edges = image(100, 100, 0);
    edges.values.pop_back();

    MeshHooks hooks;
    hooks.accepts = [](const PointUm &) -> bool { return true; };
    hooks.add = [](const PlacedNail &) {};
    hooks.attempt = []() -> bool { return true; };
    REQUIRE_THROWS_AS(adaptive_grid(geometry, edges, kSpacing, kDMin, hooks), std::invalid_argument);
}

TEST_CASE("a grid of more than 4096 cells on a side is refused before it is walked", "[placement][mesh]") {
    // 1000 mm at 0.1 mm is 10000 coarse cells on the width: refused, with the field of the message.
    const Geometry geometry = frame(1000.0, 100.0, 0.3);
    const EdgeStrength edges = image(100, 100, 0);
    MeshHooks hooks;
    hooks.accepts = [](const PointUm &) -> bool { return true; };
    hooks.add = [](const PlacedNail &) {};
    hooks.attempt = []() -> bool { return true; };
    try {
        adaptive_grid(geometry, edges, 100, kDMin, hooks);
        FAIL("the grid was not refused");
    } catch (const std::invalid_argument &error) {
        REQUIRE(std::string(error.what()).find("grid_spacing_mm") == 0);
    }
}

TEST_CASE("the target size is s over the root of rho, capped at 4 s and floored at 0.02", "[placement][mesh]") {
    const std::int64_t s = kSpacing; // 10 mm
    REQUIRE(target_size_um(1.0, s) == 10000.0);
    REQUIRE(target_size_um(0.25, s) == 20000.0);
    REQUIRE(target_size_um(0.5, s) == Approx(14142.1356).epsilon(1e-6));
    // The cap is reached at rho = 1/16 and below: s / sqrt(1/16) = 4 s.
    REQUIRE(target_size_um(0.0625, s) == 40000.0);
    REQUIRE(target_size_um(0.02, s) == 40000.0); // 7.07 s, capped at 4 s
    REQUIRE(target_size_um(0.0, s) == 40000.0);  // floored: no division by zero
    REQUIRE(target_size_um(-0.5, s) == 40000.0); // floored
}

TEST_CASE(
    "a mesh inside a nailing area keeps to the nailing area and grows its spacing to fit the count",
    "[placement][mesh]") {
    // A flat white image over a 500 mm square support; the layout's nailing area is a circle of
    // 100 mm radius.
    Geometry g = frame(500.0, 500.0, 0.0);
    g.raster.width = 8;
    g.raster.height = 8;
    g.raster.luma.assign(64, 255);
    loomora::placement::Params p = loomora::placement::Params();
    p.placement = loomora::placement::kMesh;
    p.mesh_method = loomora::placement::kAdaptiveGrid;
    p.grid_spacing_mm = 2.0;
    p.min_distance_mm = 2.0;
    p.count = 50;
    const std::size_t sides = 64;
    for (std::size_t i = 0; i < sides; ++i) {
        const double angle = 2.0 * 3.14159265358979323846 * static_cast<double>(i) / static_cast<double>(sides);
        p.nailing_area.push_back(std::make_pair(100.0 * std::cos(angle), 100.0 * std::sin(angle)));
    }
    const loomora::placement::Result result = loomora::placement::place(p, g, nullptr, nullptr);
    REQUIRE_FALSE(result.cancelled);
    // The count is the cap: the nails are those of the nailing area, about the requested number,
    // and the spacing grew.
    CHECK(result.nails.size() >= 30);
    CHECK(result.nails.size() <= 50);
    CHECK(result.report.spacing_um > 2000);
    CHECK(result.report.reason == loomora::placement::kNone);
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const double x = static_cast<double>(result.nails[i].x_um) / 1000.0;
        const double y = static_cast<double>(result.nails[i].y_um) / 1000.0;
        CHECK(x * x + y * y <= 100.0 * 100.0 + 1e-3);
    }
}

TEST_CASE("the mesh keeps the nodes on the outer and the exclusion contours, with their kinds (FR-012)",
          "[placement][mesh]") {
    // The support is a 100 mm square (outline at +-50 mm) and the exclusion a 60 mm square (+-30 mm). With a 10 mm
    // lattice from the frame corner, nodes lie on both contours: they are kept, as boundary and exclusion_boundary
    // nails. Nodes strictly inside the exclusion are dropped, the others are interior.
    Geometry geometry = frame(100.0, 100.0, 0.0);
    geometry.exclusions.push_back(square(-30.0, -30.0, 30.0, 30.0));
    const Outcome out = run_grid(geometry, image(100, 100, 0), kSpacing);
    std::size_t on_outer = 0;
    std::size_t on_exclusion = 0;
    for (std::size_t i = 0; i < out.nails.size(); ++i) {
        const PlacedNail &nail = out.nails[i];
        const double x = static_cast<double>(nail.x_um) / 1000.0;
        const double y = static_cast<double>(nail.y_um) / 1000.0;
        INFO("nail " << i << " at " << x << ", " << y);
        const bool outer = std::fabs(std::fabs(x) - 50.0) < 1e-3 || std::fabs(std::fabs(y) - 50.0) < 1e-3;
        const bool excl = !outer && std::fabs(std::max(std::fabs(x), std::fabs(y)) - 30.0) < 1e-3;
        if (outer) {
            REQUIRE(nail.kind == loomora::placement::kKindBoundary);
            ++on_outer;
        } else if (excl) {
            REQUIRE(nail.kind == loomora::placement::kKindExclusionBoundary);
            ++on_exclusion;
        } else {
            REQUIRE(nail.kind == loomora::placement::kKindInterior);
            REQUIRE_FALSE((std::fabs(x) < 30.0 && std::fabs(y) < 30.0));
        }
    }
    CHECK(on_outer > 0u);
    CHECK(on_exclusion > 0u);
}

// Contours of the mesh (ADR 0036): a solid shape, dark, of 40 mm (+-20 mm) on a light 100 mm image of 100 by 100
// pixels (1 mm pixels), the layout being the 100 mm square of frame(). The shape's outline lies on pixel corners, so it
// is exactly at +-20 mm.
Geometry solid_square() {
    Geometry g = frame(100.0, 100.0, 0.0);
    g.raster.width = 100;
    g.raster.height = 100;
    g.raster.luma.assign(10000, 255);
    for (std::uint32_t r = 30; r < 70; ++r)
        for (std::uint32_t c = 30; c < 70; ++c)
            g.raster.luma[static_cast<std::size_t>(r) * 100u + c] = 0;
    return g;
}

// Parameters of a mesh of a solid shape image, with the mesh.contours flag given.
loomora::placement::Params solid_mesh_params(loomora::placement::MeshMethod method, bool contours) {
    loomora::placement::Params p = loomora::placement::Params();
    p.placement = loomora::placement::kMesh;
    p.mesh_method = method;
    p.has_image_type = true;
    p.image_type = loomora::placement::kSolidShapes;
    p.has_contours = true;
    p.contours = contours;
    p.count = 100000;
    p.seed = 1;
    p.min_distance_mm = 1.0;
    p.grid_spacing_mm = 10.0;
    return p;
}

// The largest of |x| and |y| of a nail, in micrometres.
std::int64_t reach_um(const PlacedNail &nail) {
    const std::int64_t ax = nail.x_um < 0 ? -nail.x_um : nail.x_um;
    const std::int64_t ay = nail.y_um < 0 ? -nail.y_um : nail.y_um;
    return ax > ay ? ax : ay;
}

TEST_CASE("the mesh of a solid shape takes its contours: nails in the shape, on its outline (adaptive grid)",
          "[placement][mesh][contours]") {
    const loomora::placement::MeshPlacement mesh = loomora::placement::mesh_placement(
        solid_mesh_params(loomora::placement::kAdaptiveGrid, true), solid_square(), 10000, 1000, []() { return true; });
    REQUIRE_FALSE(mesh.cancelled);
    CHECK(!mesh.nails.empty());
    std::size_t on_contour = 0;
    for (std::size_t i = 0; i < mesh.nails.size(); ++i) {
        INFO("nail " << i << " at " << mesh.nails[i].x_um << ", " << mesh.nails[i].y_um);
        // In the shape: inside the outline of +-20 mm, at the rounding of one micrometre on it.
        CHECK(reach_um(mesh.nails[i]) <= 20001);
        if (reach_um(mesh.nails[i]) >= 19999)
            ++on_contour;
    }
    // The outline of 160 mm is sampled every 10 mm: the contour nodes are there.
    CHECK(on_contour >= 4u);
}

TEST_CASE("the mesh of a solid shape takes its contours: nails in the shape, on its outline (Delaunay)",
          "[placement][mesh][contours]") {
    const loomora::placement::MeshPlacement mesh = loomora::placement::mesh_placement(
        solid_mesh_params(loomora::placement::kDelaunayTriangulation, true), solid_square(), 10000, 1000,
        []() { return true; });
    REQUIRE_FALSE(mesh.cancelled);
    CHECK(!mesh.nails.empty());
    std::size_t on_contour = 0;
    for (std::size_t i = 0; i < mesh.nails.size(); ++i) {
        INFO("nail " << i << " at " << mesh.nails[i].x_um << ", " << mesh.nails[i].y_um);
        CHECK(reach_um(mesh.nails[i]) <= 20001);
        if (reach_um(mesh.nails[i]) >= 19999)
            ++on_contour;
    }
    CHECK(on_contour >= 4u);
}

TEST_CASE("without the contours the mesh covers the layout, the shape or not (adaptive grid)",
          "[placement][mesh][contours]") {
    const loomora::placement::MeshPlacement mesh = loomora::placement::mesh_placement(
        solid_mesh_params(loomora::placement::kAdaptiveGrid, false), solid_square(), 10000, 1000, []() { return true; });
    std::size_t outside_shape = 0;
    for (std::size_t i = 0; i < mesh.nails.size(); ++i)
        if (reach_um(mesh.nails[i]) > 25000)
            ++outside_shape;
    CHECK(outside_shape > 0u);
}

// Refusals and counts of the contour mode (ADR 0036, owner decisions): an image with no solid shape in the layout is refused
// by the check and by the run alike, and the sides of the shape that Delaunay cannot keep as constraints are counted in the
// report, the count being written only for a mesh with contours.
namespace {

// An image of 100 by 100 pixels (1 mm pixels) with no shape: every pixel is light.
Geometry uniform_image() {
    Geometry g = frame(100.0, 100.0, 0.0);
    g.raster.width = 100;
    g.raster.height = 100;
    g.raster.luma.assign(10000, 255);
    return g;
}

// An image of 100 by 100 pixels with two dark squares of 10 mm that touch at one corner, the pixel corner (30, 30), at
// x = -20 mm and y = +20 mm: their outlines touch there, so Delaunay cannot keep both sides at the corner as constraints.
Geometry two_touching_squares() {
    Geometry g = uniform_image();
    for (std::uint32_t r = 20; r < 40; ++r)
        for (std::uint32_t c = 20; c < 40; ++c)
            if ((r < 30 && c < 30) || (r >= 30 && c >= 30))
                g.raster.luma[static_cast<std::size_t>(r) * 100u + c] = 0;
    return g;
}

// The number that follows key in a JSON text, or -1 when the key is absent.
long long number_after(const std::string &json, const std::string &key) {
    const std::size_t at = json.find(key);
    if (at == std::string::npos)
        return -1;
    return std::atoll(json.c_str() + at + key.size());
}

// The message of the std::invalid_argument that fn throws, or an empty text when it throws none.
template <typename Fn>
std::string refusal_of(Fn fn) {
    try {
        fn();
    } catch (const std::invalid_argument &e) {
        return e.what();
    }
    return std::string();
}

} // namespace

TEST_CASE("contour mode refuses an image with no solid shape in the layout, in the check and in the run",
          "[placement][mesh][contours]") {
    const std::string expected = "mesh.contours: no solid shape of the image lies in the layout";
    const loomora::placement::MeshMethod methods[2] = {loomora::placement::kAdaptiveGrid,
                                                       loomora::placement::kDelaunayTriangulation};
    for (int m = 0; m < 2; ++m) {
        INFO("method " << m);
        const loomora::placement::MeshMethod method = methods[m];
        // A uniform image has no shape: the run and the check refuse it with the same message.
        CHECK(refusal_of([&]() {
                  loomora::placement::mesh_placement(solid_mesh_params(method, true), uniform_image(), 10000, 1000, []() { return true; });
              }) == expected);
        CHECK(refusal_of([&]() { loomora::placement::check_mesh_input(solid_mesh_params(method, true), uniform_image(), 10000); }) ==
              expected);
        // A nailing area that holds no part of the shape is refused as well.
        loomora::placement::Params far = solid_mesh_params(method, true);
        far.nailing_area.push_back(std::make_pair(30.0, 30.0));
        far.nailing_area.push_back(std::make_pair(40.0, 30.0));
        far.nailing_area.push_back(std::make_pair(40.0, 40.0));
        far.nailing_area.push_back(std::make_pair(30.0, 40.0));
        CHECK(refusal_of([&]() { loomora::placement::mesh_placement(far, solid_square(), 10000, 1000, []() { return true; }); }) == expected);
        CHECK(refusal_of([&]() { loomora::placement::check_mesh_input(far, solid_square(), 10000); }) == expected);
        // Without the contours the same image is not refused: the mesh covers the layout, as before.
        CHECK(refusal_of([&]() { loomora::placement::check_mesh_input(solid_mesh_params(method, false), uniform_image(), 10000); }).empty());
        // A shape in the layout is not refused.
        CHECK(refusal_of([&]() { loomora::placement::check_mesh_input(solid_mesh_params(method, true), solid_square(), 10000); }).empty());
    }
}

TEST_CASE("Delaunay counts the shape sides it cannot keep, and the report gives the count (ADR 0036)",
          "[placement][mesh][contours]") {
    const std::string key = "\"dropped_constraint_sides\":";
    // Two squares touching at one corner: the sides at the corner cannot both be constraints.
    const loomora::placement::MeshPlacement touching = loomora::placement::mesh_placement(
        solid_mesh_params(loomora::placement::kDelaunayTriangulation, true), two_touching_squares(), 10000, 1000,
        []() { return true; });
    CHECK(touching.dropped_constraint_sides >= 1u);
    // One square: no side touches another, none is counted.
    const loomora::placement::MeshPlacement one = loomora::placement::mesh_placement(
        solid_mesh_params(loomora::placement::kDelaunayTriangulation, true), solid_square(), 10000, 1000,
        []() { return true; });
    CHECK(one.dropped_constraint_sides == 0u);
    // The report gives the count for a mesh with contours, of either method, and no count without contours.
    const loomora::placement::Result touching_run = loomora::placement::place(
        solid_mesh_params(loomora::placement::kDelaunayTriangulation, true), two_touching_squares(), nullptr, nullptr);
    CHECK(number_after(loomora::placement::report_json(touching_run.report), key) >= 1);
    const loomora::placement::Result adaptive_run = loomora::placement::place(
        solid_mesh_params(loomora::placement::kAdaptiveGrid, true), solid_square(), nullptr, nullptr);
    CHECK(number_after(loomora::placement::report_json(adaptive_run.report), key) == 0);
    const loomora::placement::Result layout_run = loomora::placement::place(
        solid_mesh_params(loomora::placement::kDelaunayTriangulation, false), solid_square(), nullptr, nullptr);
    CHECK(number_after(loomora::placement::report_json(layout_run.report), key) == -1);
}

TEST_CASE("a mesh node 0.3 spacing inside a slanted outline side is on the outline (adaptive grid)",
          "[placement][mesh]") {
    // A triangle (-40, -40), (20, 40), (-40, 40) mm with no raster, in a 100 mm box centred on the
    // origin. The nodes lie every 5 mm from the corner (-50, 50) mm, so the node (-25, -15) mm lies
    // 3 mm inside the slanted side from (-40, -40) to (20, 40) mm, which is 0.3 of the 10 mm
    // spacing, and 15 mm from the two other sides. The node (-30, 0) mm lies 10 mm from every side.
    Geometry geometry = Geometry();
    geometry.width_mm = 100.0;
    geometry.height_mm = 100.0;
    geometry.centre_x_mm = 0.0;
    geometry.centre_y_mm = 0.0;
    geometry.raster.width = 0;
    geometry.raster.height = 0;
    const Point corners[3] = {{-40.0, -40.0}, {20.0, 40.0}, {-40.0, 40.0}};
    geometry.outline.assign(corners, corners + 3);
    const Outcome out = run_grid(geometry, image(100, 100, 255), kSpacing);
    REQUIRE_FALSE(out.run.cancelled);
    // The tolerance of the mesh is half the spacing (5 mm): the first node lies on the outline, the
    // second one is interior.
    CHECK(kind_at(out.nails, -25000, -15000) == loomora::placement::kKindBoundary);
    CHECK(kind_at(out.nails, -30000, 0) == loomora::placement::kKindInterior);
    // A zero tolerance, as a support without a raster had before, leaves the first node interior.
    CHECK(loomora::placement::layout_kind(geometry, 0.0, -25000, -15000) ==
          loomora::placement::kKindInterior);
}

namespace {

// The pi of the tests, as the other placement tests write it.
const double kPi = 3.14159265358979323846;

// The vertices of a half circle of radius_um micrometres centred on the origin, from (radius, 0)
// through the upper half plane to (-radius, 0), one vertex every degree. As an open chain it has
// no side from its last vertex to its first one.
ShapeLoop half_circle_chain(double radius_um) {
    std::vector<PointUm> points;
    for (int degree = 0; degree <= 180; ++degree) {
        const double angle = kPi * static_cast<double>(degree) / 180.0;
        const std::int64_t x = static_cast<std::int64_t>(std::lround(radius_um * std::cos(angle)));
        const std::int64_t y = static_cast<std::int64_t>(std::lround(radius_um * std::sin(angle)));
        points.push_back(PointUm{x, y});
    }
    return ShapeLoop{points, false};
}

// The distance in micrometres between two positions.
double distance_um(const PointUm &a, const PointUm &b) {
    const double dx = static_cast<double>(b.x - a.x);
    const double dy = static_cast<double>(b.y - a.y);
    return std::sqrt(dx * dx + dy * dy);
}

} // namespace

TEST_CASE("loop_samples: an open half circle gets round(L / spacing) nodes, none on the chord",
          "[placement][mesh][contours]") {
    // The length of the half circle is pi R, about 62832 um: 12.57 spacings of 5000 um, so 13
    // nodes.
    const std::vector<PointUm> nodes = loop_samples(half_circle_chain(20000.0), 5000);
    REQUIRE(nodes.size() == 13u);
    for (std::size_t k = 0; k < nodes.size(); ++k) {
        INFO("node " << k << " at " << nodes[k].x << ", " << nodes[k].y);
        const double x = static_cast<double>(nodes[k].x);
        const double y = static_cast<double>(nodes[k].y);
        // Node k sits at arc length (k + 0.5) L / n, the angle (k + 0.5) pi / n on the circle.
        CHECK(y > 0.0);
        CHECK(std::sqrt(x * x + y * y) == Approx(20000.0).margin(2.0));
        CHECK(std::atan2(y, x) == Approx((static_cast<double>(k) + 0.5) * kPi / 13.0).margin(1e-3));
    }
    // The nodes are equally spaced along the arc, so their chords are equal.
    const double first_chord = distance_um(nodes[0], nodes[1]);
    for (std::size_t k = 1; k + 1 < nodes.size(); ++k)
        CHECK(distance_um(nodes[k], nodes[k + 1]) == Approx(first_chord).epsilon(0.001));
}

TEST_CASE("loop_samples: a closed square gets its nodes every spacing from its first vertex",
          "[placement][mesh][contours]") {
    // A square of 4 mm sides, walked from its first vertex (0, 0) mm, with a node every mm.
    std::vector<PointUm> corners;
    corners.push_back(PointUm{0, 0});
    corners.push_back(PointUm{4000, 0});
    corners.push_back(PointUm{4000, 4000});
    corners.push_back(PointUm{0, 4000});
    const std::vector<PointUm> nodes = loop_samples(ShapeLoop{corners, true}, 1000);
    const PointUm expected[16] = {{0, 0},       {1000, 0},    {2000, 0},    {3000, 0},
                                  {4000, 0},    {4000, 1000}, {4000, 2000}, {4000, 3000},
                                  {4000, 4000}, {3000, 4000}, {2000, 4000}, {1000, 4000},
                                  {0, 4000},    {0, 3000},    {0, 2000},    {0, 1000}};
    REQUIRE(nodes.size() == 16u);
    for (std::size_t k = 0; k < nodes.size(); ++k) {
        INFO("node " << k << " at " << nodes[k].x << ", " << nodes[k].y);
        CHECK(nodes[k].x == expected[k].x);
        CHECK(nodes[k].y == expected[k].y);
    }
}

TEST_CASE("loop_samples: an open chain shorter than a spacing gets one node at its middle",
          "[placement][mesh][contours]") {
    // A chain of 1 mm: round(1 / 5) is 0, so the count is raised to 1, and its node sits at half
    // the length.
    std::vector<PointUm> chain;
    chain.push_back(PointUm{0, 0});
    chain.push_back(PointUm{1000, 0});
    const std::vector<PointUm> nodes = loop_samples(ShapeLoop{chain, false}, 5000);
    REQUIRE(nodes.size() == 1u);
    CHECK(nodes[0].x == 500);
    CHECK(nodes[0].y == 0);
    // A chain with one vertex has no length, so it gets no node.
    const std::vector<PointUm> single(1, PointUm{0, 0});
    CHECK(loop_samples(ShapeLoop{single, false}, 5000).empty());
}

namespace {

// A circle of radius_mm millimetres centred on the origin: a polygon of 128 vertices,
// counter-clockwise from (radius, 0). A support without an image.
Geometry round_support(double radius_mm) {
    Geometry g;
    g.width_mm = 2.0 * radius_mm;
    g.height_mm = 2.0 * radius_mm;
    g.centre_x_mm = 0.0;
    g.centre_y_mm = 0.0;
    g.raster.width = 0;
    g.raster.height = 0;
    for (int k = 0; k < 128; ++k) {
        const double angle = 2.0 * kPi * static_cast<double>(k) / 128.0;
        g.outline.push_back(Point{radius_mm * std::cos(angle), radius_mm * std::sin(angle)});
    }
    return g;
}

// The distance in micrometres from p to the outline of a polygon in millimetres: the least
// distance to a side.
double distance_to_outline_um(const PointUm &p, const std::vector<Point> &polygon) {
    double best = 1.0e30;
    for (std::size_t i = 0; i < polygon.size(); ++i) {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % polygon.size()];
        const double ax = 1000.0 * a.x;
        const double ay = 1000.0 * a.y;
        const double dx = 1000.0 * b.x - ax;
        const double dy = 1000.0 * b.y - ay;
        const double px = static_cast<double>(p.x) - ax;
        const double py = static_cast<double>(p.y) - ay;
        const double t = std::max(0.0, std::min(1.0, (px * dx + py * dy) / (dx * dx + dy * dy)));
        const double ex = px - t * dx;
        const double ey = py - t * dy;
        best = std::min(best, std::sqrt(ex * ex + ey * ey));
    }
    return best;
}

// The vertices of a polygon as integer micrometres, as the mesh walks its outer contour.
std::vector<PointUm> outline_um(const std::vector<Point> &polygon) {
    std::vector<PointUm> loop;
    for (std::size_t i = 0; i < polygon.size(); ++i)
        loop.push_back(PointUm{static_cast<std::int64_t>(std::lround(1000.0 * polygon[i].x)),
                               static_cast<std::int64_t>(std::lround(1000.0 * polygon[i].y))});
    return loop;
}

const auto kAlways = []() { return true; };

} // namespace

TEST_CASE("the adaptive grid keeps no nail closer than the minimum distance to the outer contour",
          "[placement][mesh]") {
    const Geometry geometry = round_support(50.0);
    const loomora::placement::Params params =
        solid_mesh_params(loomora::placement::kAdaptiveGrid, false);
    const loomora::placement::MeshPlacement far =
        loomora::placement::mesh_placement(params, geometry, 10000, 3000, kAlways);
    // A minimum distance of 1 micrometre refuses only the nodes on the outline: the reference run
    // visits the same nodes.
    const loomora::placement::MeshPlacement reference =
        loomora::placement::mesh_placement(params, geometry, 10000, 1, kAlways);
    REQUIRE_FALSE(far.cancelled);
    REQUIRE(far.dropped_min_distance > 0u);
    for (std::size_t i = 0; i < far.nails.size(); ++i) {
        INFO("nail " << i << " at " << far.nails[i].x_um << ", " << far.nails[i].y_um);
        const PointUm at{far.nails[i].x_um, far.nails[i].y_um};
        CHECK(distance_to_outline_um(at, geometry.outline) >= 3000.0);
    }
    // The nails kept are the reference nails that are 3 mm from the outline, in the same order.
    std::vector<PlacedNail> expected;
    for (std::size_t i = 0; i < reference.nails.size(); ++i)
        if (distance_to_outline_um(PointUm{reference.nails[i].x_um, reference.nails[i].y_um},
                                   geometry.outline) >= 3000.0)
            expected.push_back(reference.nails[i]);
    REQUIRE(far.nails.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CHECK(far.nails[i].x_um == expected[i].x_um);
        CHECK(far.nails[i].y_um == expected[i].y_um);
    }
    // Each visited node is a nail or a refusal, so both runs count the same nodes.
    CHECK(far.nails.size() + far.dropped_min_distance ==
          reference.nails.size() + reference.dropped_min_distance);
}

TEST_CASE("the outline nodes lie on the support edge, so they are dropped too",
          "[placement][mesh]") {
    const Geometry geometry = round_support(50.0);
    loomora::placement::Params params = solid_mesh_params(loomora::placement::kAdaptiveGrid, false);
    params.outline = true;
    const loomora::placement::MeshPlacement mesh =
        loomora::placement::mesh_placement(params, geometry, 10000, 3000, kAlways);
    REQUIRE_FALSE(mesh.cancelled);
    for (std::size_t i = 0; i < mesh.nails.size(); ++i) {
        INFO("nail " << i << " at " << mesh.nails[i].x_um << ", " << mesh.nails[i].y_um);
        const PointUm at{mesh.nails[i].x_um, mesh.nails[i].y_um};
        CHECK(distance_to_outline_um(at, geometry.outline) >= 3000.0);
    }
    // Every outline node of the spacing is refused, and counted with the distance refusals.
    const std::size_t samples =
        loop_samples(ShapeLoop{outline_um(geometry.outline), true}, 10000).size();
    REQUIRE(samples > 0u);
    CHECK(mesh.dropped_min_distance >= samples);
}

TEST_CASE("a solid shape far from the outer contour keeps its contour nails at 3 mm",
          "[placement][mesh][contours]") {
    const loomora::placement::MeshMethod methods[2] = {loomora::placement::kAdaptiveGrid,
                                                       loomora::placement::kDelaunayTriangulation};
    for (int m = 0; m < 2; ++m) {
        INFO("method " << m);
        // The shape lies 30 mm inside the outer contour: no contour node of the shape is refused.
        const loomora::placement::MeshPlacement mesh = loomora::placement::mesh_placement(
            solid_mesh_params(methods[m], true), solid_square(), 10000, 3000, kAlways);
        REQUIRE_FALSE(mesh.cancelled);
        CHECK(!mesh.nails.empty());
        std::size_t on_contour = 0;
        for (std::size_t i = 0; i < mesh.nails.size(); ++i) {
            INFO("nail " << i << " at " << mesh.nails[i].x_um << ", " << mesh.nails[i].y_um);
            CHECK(reach_um(mesh.nails[i]) <= 20001);
            if (reach_um(mesh.nails[i]) >= 19999)
                ++on_contour;
        }
        CHECK(on_contour >= 4u);
    }
}
