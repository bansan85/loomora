// The geometry of the path computation (spec 006, T033): the millimetre to micrometre conversion, the tangents of
// two effective circles (research D5) and the arc angle around a nail. Every expected value is written by hand.
// The tangent points are integer micrometres, so they are compared exactly. Unit vectors of the tangents are
// chosen with rational coordinates, for example (3/5, 4/5), so that no value is rounded.
//
// Conventions (requirements §6.2 and §6.3): the string leaves the first nail and reaches the second; the
// rotation is read from the nail tip. Equal rotations (CW to CW, CCW to CCW) give the external tangents, different
// rotations give the internal ones. On a circle centred at c, travelling clockwise at point p moves in the
// direction (p.y - c.y, -(p.x - c.x)) / r, counter-clockwise in the opposite direction.
//
// Pair 1, equal radii: centres (0, 0) and (500000, 0), radius 150000 on both.
//   External: the normal is (0, 1), the tangent lines are y = 150000 and y = -150000.
//   Internal: the normal n satisfies n.x = (150000 + 150000) / 500000 = 3/5, so n = (3/5, 4/5) or (3/5, -4/5).
//     The tangent length is sqrt(500000^2 - 300000^2) = 400000.
// Pair 2, unequal radii: centres (0, 0) and (50000, 0), radii 35000 and 5000.
//   External: n.x = (35000 - 5000) / 50000 = 3/5, n = (3/5, 4/5); length sqrt(50000^2 - 30000^2) = 40000.
//   Internal: n.x = (35000 + 5000) / 50000 = 4/5, n = (4/5, 3/5); length sqrt(50000^2 - 40000^2) = 30000.
// Pair 3, too close: centres (0, 0) and (150000, 0), radius 100000 on both. The centre distance 150000 is below the
//   sum of the radii 200000, so there is no internal tangent; the external one has length 150000.
#include <catch2/catch.hpp>

#include <cstdint>

#include "path/geometry.hpp"

namespace lp = loomora::path;

namespace {

const double kPi = 3.14159265358979323846;

lp::Circle circle(std::int64_t x, std::int64_t y, std::int64_t radius) {
    lp::Circle c = {{x, y}, radius};
    return c;
}

// Checks the departure point, the arrival point and the length of the tangent for one rotation pair.
void check_tangent(const lp::Circle &from, lp::Rotation from_rotation, const lp::Circle &to, lp::Rotation to_rotation,
                   std::int64_t leave_x, std::int64_t leave_y, std::int64_t arrive_x, std::int64_t arrive_y,
                   std::int64_t length_um) {
    lp::Tangent t = {{0, 0}, {0, 0}, 0};
    REQUIRE(lp::tangent(from, from_rotation, to, to_rotation, t));
    REQUIRE(t.leave.x == leave_x);
    REQUIRE(t.leave.y == leave_y);
    REQUIRE(t.arrive.x == arrive_x);
    REQUIRE(t.arrive.y == arrive_y);
    REQUIRE(t.length_um == length_um);
}

} // namespace

TEST_CASE("path geometry: millimetres to micrometres, whole values", "[path]") {
    REQUIRE(lp::mm_to_um(1.0) == 1000);
    REQUIRE(lp::mm_to_um(0.25) == 250);
    REQUIRE(lp::mm_to_um(-12.5) == -12500);
    REQUIRE(lp::mm_to_um(300000.0) == 300000000); // 300 m, in micrometres
}

TEST_CASE("path geometry: millimetres to micrometres, below and above half a micrometre", "[path]") {
    // 0.4 um and 0.6 um: rounded down and up, for both signs.
    REQUIRE(lp::mm_to_um(0.0004) == 0);
    REQUIRE(lp::mm_to_um(0.0006) == 1);
    REQUIRE(lp::mm_to_um(-0.0004) == 0);
    REQUIRE(lp::mm_to_um(-0.0006) == -1);
}

TEST_CASE("path geometry: millimetres to micrometres, a tie goes away from zero", "[path]") {
    // 0.5, 1.5 and 2.5 um are exact ties: the rule is round half away from zero, so 1, 2 and 3 micrometres, and
    // the negative ties give -1, -2 and -3. The double nearest to 0.0005 times 1000 is exactly 0.5, so the tie
    // reaches the rounding unchanged.
    REQUIRE(lp::mm_to_um(0.0005) == 1);
    REQUIRE(lp::mm_to_um(0.0015) == 2);
    REQUIRE(lp::mm_to_um(0.0025) == 3);
    REQUIRE(lp::mm_to_um(-0.0005) == -1);
    REQUIRE(lp::mm_to_um(-0.0015) == -2);
    REQUIRE(lp::mm_to_um(-0.0025) == -3);
}

TEST_CASE("path geometry: tangents of two equal circles (pair 1)", "[path]") {
    const lp::Circle a = circle(0, 0, 150000);
    const lp::Circle b = circle(500000, 0, 150000);

    SECTION("external, clockwise to clockwise: the line y = 150000, length 500000") {
        check_tangent(a, lp::kClockwise, b, lp::kClockwise, 0, 150000, 500000, 150000, 500000);
    }
    SECTION("external, counter-clockwise to counter-clockwise: the line y = -150000, length 500000") {
        check_tangent(a, lp::kCounterClockwise, b, lp::kCounterClockwise, 0, -150000, 500000, -150000, 500000);
    }
    SECTION("internal, clockwise to counter-clockwise: leave r(3/5, 4/5), arrive b - r(3/5, 4/5), length 400000") {
        check_tangent(a, lp::kClockwise, b, lp::kCounterClockwise, 90000, 120000, 410000, -120000, 400000);
    }
    SECTION("internal, counter-clockwise to clockwise: the mirror image, length 400000") {
        check_tangent(a, lp::kCounterClockwise, b, lp::kClockwise, 90000, -120000, 410000, 120000, 400000);
    }
}

TEST_CASE("path geometry: tangents of two circles of unequal radii (pair 2)", "[path]") {
    const lp::Circle a = circle(0, 0, 35000);
    const lp::Circle b = circle(50000, 0, 5000);

    SECTION("external, clockwise to clockwise: leave 35000(3/5, 4/5), arrive b + 5000(3/5, 4/5), length 40000") {
        check_tangent(a, lp::kClockwise, b, lp::kClockwise, 21000, 28000, 53000, 4000, 40000);
    }
    SECTION("external, counter-clockwise to counter-clockwise: the mirror image, length 40000") {
        check_tangent(a, lp::kCounterClockwise, b, lp::kCounterClockwise, 21000, -28000, 53000, -4000, 40000);
    }
    SECTION("internal, clockwise to counter-clockwise: leave 35000(4/5, 3/5), arrive b - 5000(4/5, 3/5), length 30000") {
        check_tangent(a, lp::kClockwise, b, lp::kCounterClockwise, 28000, 21000, 46000, -3000, 30000);
    }
    SECTION("internal, counter-clockwise to clockwise: the mirror image, length 30000") {
        check_tangent(a, lp::kCounterClockwise, b, lp::kClockwise, 28000, -21000, 46000, 3000, 30000);
    }
}

TEST_CASE("path geometry: no internal tangent when the centres are too close (pair 3)", "[path]") {
    const lp::Circle a = circle(0, 0, 100000);
    const lp::Circle b = circle(150000, 0, 100000);

    SECTION("internal, clockwise to counter-clockwise: refused") {
        lp::Tangent t = {{0, 0}, {0, 0}, 0};
        REQUIRE_FALSE(lp::tangent(a, lp::kClockwise, b, lp::kCounterClockwise, t));
    }
    SECTION("internal, counter-clockwise to clockwise: refused") {
        lp::Tangent t = {{0, 0}, {0, 0}, 0};
        REQUIRE_FALSE(lp::tangent(a, lp::kCounterClockwise, b, lp::kClockwise, t));
    }
    SECTION("external, clockwise to clockwise: still there, the line y = 100000, length 150000") {
        check_tangent(a, lp::kClockwise, b, lp::kClockwise, 0, 100000, 150000, 100000, 150000);
    }
}

TEST_CASE("path geometry: arc angle from the arrival to the departure, each rotation", "[path]") {
    const lp::Point centre = {0, 0};

    SECTION("arrival at 0 degrees, departure at 90 degrees") {
        // Clockwise from 0 degrees down to 90 degrees is a turn of 270 degrees; counter-clockwise is 90 degrees.
        const lp::Point arrival = {100000, 0};
        const lp::Point departure = {0, 100000};
        REQUIRE(lp::arc_angle(centre, arrival, departure, lp::kClockwise) == Approx(3.0 * kPi / 2.0).margin(1e-9));
        REQUIRE(lp::arc_angle(centre, arrival, departure, lp::kCounterClockwise) == Approx(kPi / 2.0).margin(1e-9));
    }
    SECTION("arrival at 90 degrees, departure at 0 degrees") {
        // Clockwise is 90 degrees; counter-clockwise is 270 degrees.
        const lp::Point arrival = {0, 100000};
        const lp::Point departure = {100000, 0};
        REQUIRE(lp::arc_angle(centre, arrival, departure, lp::kClockwise) == Approx(kPi / 2.0).margin(1e-9));
        REQUIRE(lp::arc_angle(centre, arrival, departure, lp::kCounterClockwise) == Approx(3.0 * kPi / 2.0).margin(1e-9));
    }
    SECTION("arrival at (3/5, 4/5) r, departure at (4/5, -3/5) r, a quarter turn apart") {
        // The departure is the arrival turned by 90 degrees clockwise: clockwise 90 degrees, counter-clockwise 270.
        const lp::Point arrival = {60000, 80000};
        const lp::Point departure = {80000, -60000};
        REQUIRE(lp::arc_angle(centre, arrival, departure, lp::kClockwise) == Approx(kPi / 2.0).margin(1e-9));
        REQUIRE(lp::arc_angle(centre, arrival, departure, lp::kCounterClockwise) == Approx(3.0 * kPi / 2.0).margin(1e-9));
    }
}
