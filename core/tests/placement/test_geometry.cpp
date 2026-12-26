// Geometry of the placement (spec 005, T012, research R4 and R5): arc length of a closed polyline and of
// an open one, even-odd point in polygon, and the rounding of a millimetre coordinate to the micrometre,
// half away from zero.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/placement.hpp"

using loomora::placement::Point;
using loomora::placement::closed_arc_length;
using loomora::placement::open_arc_length;
using loomora::placement::point_in_polygon;
using loomora::placement::round_to_um;

TEST_CASE("the outline of the support is clipped to the nailing area of the layout",
          "[placement][geometry]") {
    loomora::placement::Geometry g;
    g.width_mm = 200.0;
    g.height_mm = 200.0;
    g.centre_x_mm = 0.0;
    g.centre_y_mm = 0.0;
    g.outline = {{-100.0, -100.0}, {100.0, -100.0}, {100.0, 100.0}, {-100.0, 100.0}};
    loomora::placement::Params p = loomora::placement::Params();
    p.nailing_area = {{-50.0, -50.0}, {50.0, -50.0}, {50.0, 50.0}, {-50.0, 50.0}};
    const loomora::placement::Geometry clipped = loomora::placement::geometry_in_nailing_area(g, p);
    REQUIRE(clipped.outline.size() == 4);
    for (std::size_t i = 0; i < clipped.outline.size(); ++i) {
        CHECK(std::fabs(clipped.outline[i].x) <= 50.0 + 1e-6);
        CHECK(std::fabs(clipped.outline[i].y) <= 50.0 + 1e-6);
    }
}

TEST_CASE("arc length of a closed polyline includes the closing segment", "[placement][geometry]") {
    // A 2 mm square: the last side goes from the last vertex back to the first one.
    std::vector<Point> square = {{0.0, 0.0}, {2.0, 0.0}, {2.0, 2.0}, {0.0, 2.0}};
    REQUIRE(closed_arc_length(square) == Approx(8.0));
}

TEST_CASE("arc length of an open polyline leaves out the closing segment",
          "[placement][geometry]") {
    // The 2 mm square as an open chain of three sides: the side from the last vertex to the first is not counted.
    std::vector<Point> chain = {{0.0, 0.0}, {2.0, 0.0}, {2.0, 2.0}, {0.0, 2.0}};
    REQUIRE(open_arc_length(chain) == Approx(6.0));
}

TEST_CASE("arc length of an open polyline with fewer than two vertices is 0",
          "[placement][geometry]") {
    REQUIRE(open_arc_length(std::vector<Point>()) == 0.0);
    const std::vector<Point> single = {{1.0, 1.0}};
    REQUIRE(open_arc_length(single) == 0.0);
}

TEST_CASE("arc length of a 3-4-5 triangle is its perimeter", "[placement][geometry]") {
    std::vector<Point> triangle = {{0.0, 0.0}, {3.0, 0.0}, {0.0, 4.0}};
    REQUIRE(closed_arc_length(triangle) == Approx(12.0));
}

TEST_CASE("a vertex on a side adds no length", "[placement][geometry]") {
    std::vector<Point> rectangle = {{0.0, 0.0}, {5.0, 0.0}, {10.0, 0.0}, {10.0, 5.0}, {0.0, 5.0}};
    REQUIRE(closed_arc_length(rectangle) == Approx(30.0));
}

TEST_CASE("arc length does not depend on the orientation", "[placement][geometry]") {
    std::vector<Point> counter = {{0.0, 0.0}, {2.0, 0.0}, {2.0, 2.0}, {0.0, 2.0}};
    std::vector<Point> clockwise = {{0.0, 2.0}, {2.0, 2.0}, {2.0, 0.0}, {0.0, 0.0}};
    REQUIRE(closed_arc_length(clockwise) == Approx(closed_arc_length(counter)));
}

TEST_CASE("even-odd: points inside and outside a square", "[placement][geometry]") {
    std::vector<Point> square = {{0.0, 0.0}, {2.0, 0.0}, {2.0, 2.0}, {0.0, 2.0}};
    REQUIRE(point_in_polygon(1.0, 1.0, square));
    REQUIRE_FALSE(point_in_polygon(3.0, 1.0, square));
    REQUIRE_FALSE(point_in_polygon(-1.0, -1.0, square));
    REQUIRE_FALSE(point_in_polygon(1.0, 3.0, square));
}

TEST_CASE("even-odd does not depend on the orientation", "[placement][geometry]") {
    std::vector<Point> clockwise = {{0.0, 2.0}, {2.0, 2.0}, {2.0, 0.0}, {0.0, 0.0}};
    REQUIRE(point_in_polygon(1.0, 1.0, clockwise));
    REQUIRE_FALSE(point_in_polygon(3.0, 1.0, clockwise));
}

TEST_CASE("even-odd on a concave L shape: the notch is outside", "[placement][geometry]") {
    std::vector<Point> shape = {{0.0, 0.0}, {4.0, 0.0}, {4.0, 1.0},
                                {1.0, 1.0}, {1.0, 4.0}, {0.0, 4.0}};
    REQUIRE(point_in_polygon(0.5, 0.5, shape));
    REQUIRE(point_in_polygon(3.0, 0.5, shape));
    REQUIRE(point_in_polygon(0.5, 3.0, shape));
    REQUIRE_FALSE(point_in_polygon(2.0, 2.0, shape));
    REQUIRE_FALSE(point_in_polygon(-1.0, -1.0, shape));
    REQUIRE_FALSE(point_in_polygon(1.0, 3.0, shape));
}

TEST_CASE("even-odd on a pentagram: the doubly covered centre is outside", "[placement][geometry]") {
    // Regular pentagon of radius 1 with vertex 0 at the top, visited in the order 0, 2, 4, 1, 3.
    // The tips are covered once, the central pentagon twice: the even-odd rule gives outside
    // there, where a non-zero winding rule would give inside.
    std::vector<Point> pentagram = {
        {0.0, 1.0},                                 // vertex 0, 90 degrees
        {-0.5877852522924731, -0.8090169943749475}, // vertex 2, 234 degrees
        {0.9510565162951535, 0.3090169943749474},   // vertex 4, 18 degrees
        {-0.9510565162951535, 0.3090169943749474},  // vertex 1, 162 degrees
        {0.5877852522924731, -0.8090169943749475}   // vertex 3, 306 degrees
    };
    REQUIRE(point_in_polygon(0.0, 0.9, pentagram));   // inside the top tip
    REQUIRE_FALSE(point_in_polygon(0.0, 0.0, pentagram));
    REQUIRE_FALSE(point_in_polygon(0.3, 0.0, pentagram));
}

TEST_CASE("rounding to the micrometre, half away from zero", "[placement][geometry]") {
    REQUIRE(round_to_um(0.0) == 0);
    REQUIRE(round_to_um(0.0004) == 0);  // 0.4 um
    REQUIRE(round_to_um(0.0006) == 1);  // 0.6 um
    REQUIRE(round_to_um(1.0) == 1000);
    REQUIRE(round_to_um(-2.5) == -2500);

    // Exact halves of a micrometre (binary fractions, so the scaled value is exact):
    // 62.5 um goes to 63, not to the even 62.
    REQUIRE(round_to_um(0.0625) == 63);
    REQUIRE(round_to_um(0.1875) == 188);
    REQUIRE(round_to_um(0.3125) == 313);
    REQUIRE(round_to_um(-0.0625) == -63);
    REQUIRE(round_to_um(-0.1875) == -188);
    REQUIRE(round_to_um(-0.3125) == -313);

    // Not halves: the nearest integer.
    REQUIRE(round_to_um(0.03125) == 31);   // 31.25 um
    REQUIRE(round_to_um(0.09375) == 94);   // 93.75 um
    REQUIRE(round_to_um(-0.03125) == -31);
    REQUIRE(round_to_um(-0.09375) == -94);
}

TEST_CASE("rounding returns a 64-bit micrometre value", "[placement][geometry]") {
    // 9,999.999 mm is 9,999,999 um: the frame limit of 10,000 mm, in micrometres.
    const std::int64_t value = round_to_um(9999.999);
    REQUIRE(value == 9999999);
}
