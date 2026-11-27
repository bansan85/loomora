// Uniform grid of accepted nails (spec 005, T021; research R9): a candidate closer than the minimum
// distance to an accepted point is refused, a candidate exactly at the minimum distance is accepted,
// and the 3x3 cells around the candidate are checked (squared distances, no sqrt). Coordinates and
// distances are integer micrometres.
#include <catch2/catch.hpp>

#include <cstdint>

#include "placement/grid.hpp"

using loomora::placement::DistanceGrid;

TEST_CASE("a point closer than the minimum distance is refused", "[placement][grid]") {
    DistanceGrid grid(10); // d_min = 10 um
    REQUIRE(grid.accepts(0, 0));
    grid.insert(0, 0, 0);
    REQUIRE(grid.size() == 1u);

    REQUIRE_FALSE(grid.accepts(9, 0));   // 9 um away
    REQUIRE_FALSE(grid.accepts(7, 7));   // 98 < 100 (squared)
    REQUIRE_FALSE(grid.accepts(-9, 0));  // across the origin
    REQUIRE_FALSE(grid.accepts(0, 0));   // the same point
}

TEST_CASE("a point exactly at the minimum distance is accepted", "[placement][grid]") {
    DistanceGrid grid(10);
    grid.insert(0, 0, 0);

    REQUIRE(grid.accepts(10, 0));   // exactly 10 um
    REQUIRE(grid.accepts(-10, 0));
    REQUIRE(grid.accepts(6, 8));    // 36 + 64 = 100, exactly 10 um on the diagonal
    REQUIRE(grid.accepts(0, -10));
}

TEST_CASE("the 3x3 cells around a candidate are checked", "[placement][grid]") {
    DistanceGrid grid(10);
    grid.insert(19, 5, 7); // cell (1, 0)

    REQUIRE_FALSE(grid.accepts(20, 5));  // cell (2, 0), 1 um away
    REQUIRE_FALSE(grid.accepts(10, 5));  // cell (1, 0), 9 um away
    REQUIRE(grid.accepts(9, 5));         // cell (0, 0), exactly 10 um away
    REQUIRE_FALSE(grid.accepts(12, 12)); // cell (1, 1), diagonal neighbour: 98 < 100
    REQUIRE(grid.accepts(9, 14));        // cell (0, 1), dx 10 and dy 9: 181 >= 100
}

TEST_CASE("the cells across the origin are neighbours", "[placement][grid]") {
    DistanceGrid grid(10);
    grid.insert(-1, -1, 3); // cell (-1, -1)

    REQUIRE_FALSE(grid.accepts(4, 4)); // cell (0, 0): 5 um away on each axis, 50 < 100
    REQUIRE(grid.accepts(9, 9));       // cell (0, 0): 10 um away on each axis, 200 >= 100
    REQUIRE_FALSE(grid.accepts(-10, -2)); // cell (-1, -1): 9 um away
}

TEST_CASE("a line of points at the minimum distance is accepted point by point", "[placement][grid]") {
    DistanceGrid grid(10);
    for (std::uint32_t i = 0; i < 100u; ++i) {
        const std::int64_t x = 10 * static_cast<std::int64_t>(i);
        REQUIRE(grid.accepts(x, 0));
        grid.insert(x, 0, i);
    }
    REQUIRE(grid.size() == 100u);
    REQUIRE_FALSE(grid.accepts(55, 0)); // between two accepted points
    REQUIRE(grid.accepts(1000, 0));     // just past the last one, 10 um away
}
