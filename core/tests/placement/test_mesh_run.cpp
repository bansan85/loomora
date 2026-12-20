// The mesh placement through place() (spec 005, T063 and T064; research R8; Clarifications Q5): the count cap that
// grows the spacing in 2 % steps, the Delaunay mode (spacing, sizes, determinism), the zero-node reason and the
// refusals of the grid and of the refinement. Tagged [mesh-run].
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "placement/mesh.hpp"
#include "placement/placement.hpp"
#include "placement/params.hpp"

namespace placement = loomora::placement;
using placement::Geometry;
using placement::Params;
using placement::PlacedNail;
using placement::Point;

namespace {

// A square of side 2h millimetres, centred on the origin, counter-clockwise.
std::vector<Point> square(double h) {
    std::vector<Point> p;
    p.push_back(Point{-h, -h});
    p.push_back(Point{h, -h});
    p.push_back(Point{h, h});
    p.push_back(Point{-h, h});
    return p;
}

// A square frame of side size_mm with a 64 by 64 image of one grey level, and the support inside
// it.
Geometry flat_geometry(double size_mm, double support_half_mm, std::uint8_t luma) {
    Geometry g = Geometry();
    g.width_mm = size_mm;
    g.height_mm = size_mm;
    g.outline = square(support_half_mm);
    g.raster.width = 64;
    g.raster.height = 64;
    g.raster.luma.assign(64 * 64, luma);
    return g;
}

Params mesh_params(placement::MeshMethod method) {
    Params p = Params();
    p.frame = 1;
    p.layout = 1;
    p.has_image = true;
    p.image = 1;
    p.placement = placement::kMesh;
    p.targets.outer = false;
    p.targets.exclusions = false;
    p.targets.interior = true;
    p.computed_name = "mesh";
    p.mesh_method = method;
    p.grid_spacing_mm = 10.0;
    p.count = 1000;
    p.seed = 7u;
    p.min_distance_mm = 1.0;
    p.nail_diameter_mm = 1.0;
    return p;
}

// True when every pair of nails is at least d_um apart.
bool min_distance_holds(const std::vector<PlacedNail> &nails, std::int64_t d_um) {
    for (std::size_t i = 0; i < nails.size(); ++i) {
        for (std::size_t j = i + 1; j < nails.size(); ++j) {
            const std::int64_t dx = nails[i].x_um - nails[j].x_um;
            const std::int64_t dy = nails[i].y_um - nails[j].y_um;
            if (dx * dx + dy * dy < d_um * d_um)
                return false;
        }
    }
    return true;
}

} // namespace

TEST_CASE("the spacing grows by 2 percent rounded up, at least 1 micrometre", "[mesh-run][placement]") {
    REQUIRE(placement::grown_spacing_um(1000) == 1020);
    REQUIRE(placement::grown_spacing_um(50) == 51);
    REQUIRE(placement::grown_spacing_um(100) == 102);
    REQUIRE(placement::grown_spacing_um(100000) == 102000);
    REQUIRE(placement::grown_spacing_um(1) == 2);
    for (std::int64_t s = 1; s < 5000; ++s)
        REQUIRE(placement::grown_spacing_um(s) > s);
}

TEST_CASE("the adaptive grid keeps the requested spacing when the nodes fit the count", "[mesh-run][placement]") {
    // Support of 90 mm inside a 100 mm frame: the nodes at 10 mm are 9 by 9 inside the support.
    const Geometry g = flat_geometry(100.0, 45.0, 128);
    const placement::Result r =
        placement::place(mesh_params(placement::kAdaptiveGrid), g, NULL, NULL);
    REQUIRE(r.report.has_spacing);
    REQUIRE(r.report.spacing_um == 10000);
    REQUIRE(r.nails.size() == 81u);
    REQUIRE(min_distance_holds(r.nails, 10000));
    // Every node of the grid is kept and the grid has no further node: no_room (no node was lost to the distance).
    REQUIRE(r.report.reason == placement::kNoRoom);
}

TEST_CASE("the count cap grows the spacing until the nodes fit the requested count", "[mesh-run][placement]") {
    const Geometry g = flat_geometry(100.0, 45.0, 128);
    Params p = mesh_params(placement::kAdaptiveGrid);
    p.count = 20;
    const placement::Result r = placement::place(p, g, NULL, NULL);
    REQUIRE(r.nails.size() <= 20u);
    REQUIRE(r.report.has_spacing);
    REQUIRE(r.report.spacing_um > 10000);
    REQUIRE(r.report.spacing_um >= 10200);
    for (std::size_t i = 0; i < r.nails.size(); ++i)
        REQUIRE(r.nails[i].kind == static_cast<std::uint32_t>(placement::kKindInterior));
}

TEST_CASE("the Delaunay mode keeps every edge at least the spacing", "[mesh-run][placement]") {
    const Geometry g = flat_geometry(100.0, 45.0, 128);
    const placement::Result r =
        placement::place(mesh_params(placement::kDelaunayTriangulation), g, NULL, NULL);
    REQUIRE(r.nails.size() > 20u);
    REQUIRE(r.report.spacing_um == 10000);
    REQUIRE(min_distance_holds(r.nails, 10000));
    for (std::size_t i = 0; i < r.nails.size(); ++i) {
        REQUIRE(r.nails[i].x_um > -45000 - 1);
        REQUIRE(r.nails[i].x_um < 45000 + 1);
    }
}

TEST_CASE("the Delaunay mode puts more nails on the dark half", "[mesh-run][placement]") {
    // The left half of the image is black and the right half white (64 by 64 pixels). The initial
    // points follow the density field (rule R7): the dark half gets the denser points, and the
    // refinement adds smaller triangles there.
    Geometry g = flat_geometry(100.0, 45.0, 0);
    for (std::size_t y = 0; y < 64; ++y)
        for (std::size_t x = 0; x < 64; ++x)
            g.raster.luma[y * 64 + x] = x < 32 ? 0 : 255;
    const placement::Result r =
        placement::place(mesh_params(placement::kDelaunayTriangulation), g, NULL, NULL);
    std::size_t dark = 0;
    std::size_t light = 0;
    for (std::size_t i = 0; i < r.nails.size(); ++i) {
        if (r.nails[i].x_um < 0)
            ++dark;
        else if (r.nails[i].x_um > 0)
            ++light;
    }
    REQUIRE(dark > light);
}

TEST_CASE("the Delaunay mode with the same seed gives the same nails", "[mesh-run][placement]") {
    const Geometry g = flat_geometry(100.0, 45.0, 100);
    const Params p = mesh_params(placement::kDelaunayTriangulation);
    const placement::Result a = placement::place(p, g, NULL, NULL);
    const placement::Result b = placement::place(p, g, NULL, NULL);
    REQUIRE(a.nails.size() == b.nails.size());
    for (std::size_t i = 0; i < a.nails.size(); ++i) {
        REQUIRE(a.nails[i].x_um == b.nails[i].x_um);
        REQUIRE(a.nails[i].y_um == b.nails[i].y_um);
    }
}

TEST_CASE("a mesh with no node inside the support gives reason no_room", "[mesh-run][placement]") {
    Geometry g = flat_geometry(100.0, 45.0, 128);
    g.exclusions.push_back(square(45.0));
    const placement::Result r =
        placement::place(mesh_params(placement::kAdaptiveGrid), g, NULL, NULL);
    REQUIRE(r.nails.empty());
    REQUIRE(r.report.reason == placement::kNoRoom);
}

TEST_CASE("a grid of more than 4096 cells on a side is refused as grid_spacing_mm", "[mesh-run][placement]") {
    // A 5000 mm frame at 1 mm spacing has 5000 coarse cells on a side.
    const Geometry g = flat_geometry(5000.0, 2000.0, 128);
    Params p = mesh_params(placement::kAdaptiveGrid);
    p.grid_spacing_mm = 1.0;
    try {
        placement::place(p, g, NULL, NULL);
        FAIL("the grid was not refused");
    } catch (const std::invalid_argument &err) {
        REQUIRE(std::string(err.what()).find("grid_spacing_mm: ") == 0);
    }
}

TEST_CASE("a Delaunay outline that crosses itself is refused as outline", "[mesh-run][placement]") {
    Geometry g = flat_geometry(100.0, 45.0, 128);
    g.outline.clear();
    g.outline.push_back(Point{-45.0, -45.0});
    g.outline.push_back(Point{45.0, 45.0});
    g.outline.push_back(Point{45.0, -45.0});
    g.outline.push_back(Point{-45.0, 45.0});
    try {
        placement::place(mesh_params(placement::kDelaunayTriangulation), g, NULL, NULL);
        FAIL("the outline was not refused");
    } catch (const std::invalid_argument &err) {
        REQUIRE(std::string(err.what()).find("outline: ") == 0);
    }
}

TEST_CASE("the composition offset shifts the mesh nails by minus the offset", "[mesh-run][placement][composition]") {
    // An image dark on its left half and white on its right half: the grid is refined along the
    // edge in the middle. The offset (10, -5) mm moves the outline, the exclusions and the box of
    // the grid by (-10, 5) mm, so every nail of the run with the offset is the nail of the run
    // without it, shifted by (-10, 5) mm.
    Geometry g = flat_geometry(100.0, 45.0, 0);
    for (std::uint32_t row = 0; row < 64; ++row)
        for (std::uint32_t column = 32; column < 64; ++column)
            g.raster.luma[row * 64 + column] = 255;
    const placement::MeshMethod methods[] = {placement::kAdaptiveGrid, placement::kDelaunayTriangulation};
    for (std::size_t m = 0; m < sizeof(methods) / sizeof(methods[0]); ++m) {
        INFO("mesh method " << m);
        Params p = mesh_params(methods[m]);
        const placement::Result zero = placement::place(p, g, NULL, NULL);
        p.offset_x_mm = 10.0;
        p.offset_y_mm = -5.0;
        const placement::Result moved = placement::place(p, g, NULL, NULL);
        REQUIRE(zero.nails.size() > 20u);
        REQUIRE(moved.nails.size() == zero.nails.size());
        for (std::size_t i = 0; i < zero.nails.size(); ++i) {
            INFO("nail " << i);
            CHECK(moved.nails[i].kind == zero.nails[i].kind);
            CHECK(moved.nails[i].x_um == zero.nails[i].x_um - 10000);
            CHECK(moved.nails[i].y_um == zero.nails[i].y_um + 5000);
        }
    }
}

TEST_CASE("the mesh placement on a layout keeps the contour nodes and the spacing rule", "[mesh-run][placement]") {
    // A 100 mm frame, the support a 100 mm square (outline at +-50 mm), a 10 mm grid and no exclusion: the lattice has
    // nodes on the outer contour, which are kept as boundary nails, and no two nails are closer than the grid.
    Geometry geometry = flat_geometry(100.0, 50.0, 128);
    Params p = mesh_params(placement::kAdaptiveGrid);
    p.targets.outer = true;
    p.targets.exclusions = true;
    p.targets.interior = true;
    const placement::Result result = placement::place(p, geometry, NULL, NULL);
    REQUIRE_FALSE(result.cancelled);
    REQUIRE_FALSE(result.nails.empty());
    std::size_t on_contour = 0;
    for (std::size_t i = 0; i < result.nails.size(); ++i) {
        const double x = static_cast<double>(result.nails[i].x_um) / 1000.0;
        const double y = static_cast<double>(result.nails[i].y_um) / 1000.0;
        INFO("nail " << i << " at " << x << ", " << y);
        if (std::fabs(std::fabs(x) - 50.0) < 1e-3 || std::fabs(std::fabs(y) - 50.0) < 1e-3) {
            REQUIRE(result.nails[i].kind == loomora::placement::kKindBoundary);
            ++on_contour;
        } else {
            REQUIRE(result.nails[i].kind == loomora::placement::kKindInterior);
        }
    }
    CHECK(on_contour > 0u);
    // Lattice neighbours are 10 mm apart; the rounding of the micrometres is allowed for.
    CHECK(min_distance_holds(result.nails, 9990));
}
