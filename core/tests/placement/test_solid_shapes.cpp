// The solid shapes of a gray raster through the public C API: loomora_placement_solid_shapes. The
// expected rings come from the pixels of each raster (a pixel below 128 is solid, row 0 at the top,
// the frame centered on the box), not from the tracer.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"

namespace {

// A point in micrometers, so that the rings compare without rounding noise.
typedef std::pair<long long, long long> MicroPoint;

// The answer of one call: the code, the counts it wrote and the buffers it was given.
struct Answer {
    int32_t code;
    size_t point_count;
    size_t ring_count;
    std::vector<loomora_point> points;
    std::vector<loomora_solid_ring> rings;
};

// Calls loomora_placement_solid_shapes with buffers of cap_points points and cap_rings rings (NULL
// when the capacity is 0). The buffers start zeroed, so a call that writes nothing leaves them
// zeroed.
Answer call_with_capacity(const std::vector<uint8_t> &gray, uint32_t width, uint32_t height,
                          double width_mm, double height_mm, size_t cap_points, size_t cap_rings) {
    Answer answer;
    answer.points.resize(cap_points);
    answer.rings.resize(cap_rings);
    answer.point_count = 0;
    answer.ring_count = 0;
    answer.code =
        loomora_placement_solid_shapes(gray.data(), width, height, gray.size(), width_mm, height_mm,
                                       cap_points == 0 ? NULL : answer.points.data(), cap_points,
                                       cap_rings == 0 ? NULL : answer.rings.data(), cap_rings,
                                       &answer.point_count, &answer.ring_count);
    return answer;
}

// Measures the rings with a call that has no buffer, then fills buffers of the measured sizes.
Answer solid_shapes(const std::vector<uint8_t> &gray, uint32_t width, uint32_t height,
                    double width_mm, double height_mm) {
    const Answer measured = call_with_capacity(gray, width, height, width_mm, height_mm, 0, 0);
    return call_with_capacity(gray, width, height, width_mm, height_mm, measured.point_count,
                              measured.ring_count);
}

// The points of a ring in micrometers, sorted, so that a ring compares without its first point.
std::vector<MicroPoint> sorted_micro_points(const Answer &answer, const loomora_solid_ring &ring) {
    std::vector<MicroPoint> out;
    for (size_t k = 0; k < ring.count; ++k) {
        const loomora_point &p = answer.points[ring.first + k];
        out.push_back(MicroPoint(std::llround(p.x * 1000.0), std::llround(p.y * 1000.0)));
    }
    std::sort(out.begin(), out.end());
    return out;
}

// Twice the signed area of a ring in square millimeters: positive when the ring is
// counter-clockwise.
double twice_area(const Answer &answer, const loomora_solid_ring &ring) {
    double sum = 0.0;
    for (size_t k = 0; k < ring.count; ++k) {
        const loomora_point &a = answer.points[ring.first + k];
        const loomora_point &b = answer.points[ring.first + (k + 1) % ring.count];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum;
}

// A 6 by 6 raster: a square of dark pixels, 4 by 4, with a light hole of 2 by 2 in its middle.
std::vector<uint8_t> square_with_hole() {
    std::vector<uint8_t> gray(36, 255);
    for (size_t row = 1; row <= 4; ++row)
        for (size_t col = 1; col <= 4; ++col)
            gray[row * 6 + col] = 0;
    for (size_t row = 2; row <= 3; ++row)
        for (size_t col = 2; col <= 3; ++col)
            gray[row * 6 + col] = 255;
    return gray;
}

} // namespace

TEST_CASE("test_solid_shapes_rejects_null_raster", "[placement][solid_shapes]") {
    loomora_point point;
    loomora_solid_ring ring;
    size_t points = 0;
    size_t rings = 0;
    CHECK(loomora_placement_solid_shapes(NULL, 6, 6, 36, 6.0, 6.0, &point, 1, &ring, 1, &points,
                                         &rings) == LOOMORA_ERR_INVALID);
}

TEST_CASE("test_solid_shapes_rejects_null_buffer_with_a_capacity", "[placement][solid_shapes]") {
    const std::vector<uint8_t> gray = square_with_hole();
    loomora_point point;
    loomora_solid_ring ring;
    size_t points = 0;
    size_t rings = 0;
    CHECK(loomora_placement_solid_shapes(gray.data(), 6, 6, 36, 6.0, 6.0, NULL, 1, &ring, 2,
                                         &points, &rings) == LOOMORA_ERR_INVALID);
    CHECK(loomora_placement_solid_shapes(gray.data(), 6, 6, 36, 6.0, 6.0, &point, 8, NULL, 1,
                                         &points, &rings) == LOOMORA_ERR_INVALID);
}

TEST_CASE("test_solid_shapes_rejects_a_raster_side_out_of_range", "[placement][solid_shapes]") {
    const std::vector<uint8_t> gray(4097, 255);
    CHECK(call_with_capacity(gray, 0, 1, 1.0, 1.0, 0, 0).code == LOOMORA_ERR_INVALID);
    CHECK(call_with_capacity(gray, 1, 0, 1.0, 1.0, 0, 0).code == LOOMORA_ERR_INVALID);
    CHECK(call_with_capacity(gray, 4097, 1, 1.0, 1.0, 0, 0).code == LOOMORA_ERR_INVALID);
    CHECK(call_with_capacity(gray, 1, 4097, 1.0, 1.0, 0, 0).code == LOOMORA_ERR_INVALID);
}

TEST_CASE("test_solid_shapes_rejects_a_gray_length_that_is_not_width_times_height",
          "[placement][solid_shapes]") {
    const std::vector<uint8_t> gray = square_with_hole();
    loomora_point point;
    loomora_solid_ring ring;
    size_t points = 0;
    size_t rings = 0;
    CHECK(loomora_placement_solid_shapes(gray.data(), 6, 6, 35, 6.0, 6.0, &point, 8, &ring, 2,
                                         &points, &rings) == LOOMORA_ERR_INVALID);
    CHECK(loomora_placement_solid_shapes(gray.data(), 6, 6, 37, 6.0, 6.0, &point, 8, &ring, 2,
                                         &points, &rings) == LOOMORA_ERR_INVALID);
}

TEST_CASE("test_solid_shapes_rejects_a_frame_size_not_finite_or_not_positive",
          "[placement][solid_shapes]") {
    const std::vector<uint8_t> gray = square_with_hole();
    const double bad[] = {0.0, -6.0, std::numeric_limits<double>::quiet_NaN(),
                          std::numeric_limits<double>::infinity(), 1000000.5};
    for (size_t k = 0; k < sizeof bad / sizeof bad[0]; ++k) {
        INFO("size " << bad[k]);
        CHECK(call_with_capacity(gray, 6, 6, bad[k], 6.0, 0, 0).code == LOOMORA_ERR_INVALID);
        CHECK(call_with_capacity(gray, 6, 6, 6.0, bad[k], 0, 0).code == LOOMORA_ERR_INVALID);
    }
}

TEST_CASE("test_solid_shapes_accepts_a_frame_size_at_the_limit", "[placement][solid_shapes]") {
    const Answer answer = solid_shapes(square_with_hole(), 6, 6, 1000000.0, 1000000.0);
    CHECK(answer.code == 0);
}

TEST_CASE("test_solid_shapes_reports_the_counts_when_the_buffers_are_too_small",
          "[placement][solid_shapes]") {
    const std::vector<uint8_t> gray = square_with_hole();
    const Answer measured = call_with_capacity(gray, 6, 6, 6.0, 6.0, 0, 0);
    CHECK(measured.code == LOOMORA_ERR_CAPACITY);
    CHECK(measured.point_count == 8);
    CHECK(measured.ring_count == 2);

    const Answer few_points = call_with_capacity(gray, 6, 6, 6.0, 6.0, 7, 2);
    CHECK(few_points.code == LOOMORA_ERR_CAPACITY);
    CHECK(few_points.point_count == 8);
    CHECK(few_points.ring_count == 2);
    CHECK(few_points.points[0].x == 0.0);
    CHECK(few_points.rings[0].count == 0);

    const Answer few_rings = call_with_capacity(gray, 6, 6, 6.0, 6.0, 8, 1);
    CHECK(few_rings.code == LOOMORA_ERR_CAPACITY);
    CHECK(few_rings.point_count == 8);
    CHECK(few_rings.ring_count == 2);
    CHECK(few_rings.rings[0].count == 0);

    CHECK(call_with_capacity(gray, 6, 6, 6.0, 6.0, 8, 2).code == 0);
}

TEST_CASE("test_solid_shapes_returns_the_square_with_its_hole", "[placement][solid_shapes]") {
    const Answer answer = solid_shapes(square_with_hole(), 6, 6, 6.0, 6.0);
    REQUIRE(answer.code == 0);
    REQUIRE(answer.ring_count == 2);
    REQUIRE(answer.point_count == 8);

    CHECK(answer.rings[0].kind == LOOMORA_RING_OUTER);
    CHECK(answer.rings[0].first == 0);
    CHECK(answer.rings[0].count == 4);
    CHECK(answer.rings[1].kind == LOOMORA_RING_HOLE);
    CHECK(answer.rings[1].first == 4);
    CHECK(answer.rings[1].count == 4);

    // The frame is centered on the 6 by 6 mm box: the outer square is 4 mm wide, the hole 2 mm.
    const std::vector<MicroPoint> outer = {MicroPoint(-2000, -2000), MicroPoint(-2000, 2000),
                                           MicroPoint(2000, -2000), MicroPoint(2000, 2000)};
    const std::vector<MicroPoint> hole = {MicroPoint(-1000, -1000), MicroPoint(-1000, 1000),
                                          MicroPoint(1000, -1000), MicroPoint(1000, 1000)};
    CHECK(sorted_micro_points(answer, answer.rings[0]) == outer);
    CHECK(sorted_micro_points(answer, answer.rings[1]) == hole);

    // The outer ring is counter-clockwise (16 square millimeters) and the hole clockwise (4).
    CHECK(twice_area(answer, answer.rings[0]) == Approx(32.0));
    CHECK(twice_area(answer, answer.rings[1]) == Approx(-8.0));
}

TEST_CASE("test_solid_shapes_places_the_top_row_at_the_top_of_the_frame",
          "[placement][solid_shapes]") {
    // A 6 by 4 raster, 6 by 4 mm: two rows of two dark pixels at the top left corner.
    std::vector<uint8_t> gray(24, 255);
    for (size_t row = 0; row < 2; ++row)
        for (size_t col = 0; col < 2; ++col)
            gray[row * 6 + col] = 0;
    const Answer answer = solid_shapes(gray, 6, 4, 6.0, 4.0);
    REQUIRE(answer.code == 0);
    REQUIRE(answer.ring_count == 1);
    CHECK(answer.rings[0].kind == LOOMORA_RING_OUTER);

    // x from -3 to -1 mm, y from 0 to 2 mm: the top row lies at the top of the frame.
    const std::vector<MicroPoint> expected = {MicroPoint(-3000, 0), MicroPoint(-3000, 2000),
                                              MicroPoint(-1000, 0), MicroPoint(-1000, 2000)};
    CHECK(sorted_micro_points(answer, answer.rings[0]) == expected);
    CHECK(twice_area(answer, answer.rings[0]) == Approx(8.0));
}

TEST_CASE("test_solid_shapes_returns_a_single_pixel_as_a_square", "[placement][solid_shapes]") {
    const std::vector<uint8_t> gray(1, 0);
    const Answer answer = solid_shapes(gray, 1, 1, 1.0, 1.0);
    REQUIRE(answer.code == 0);
    REQUIRE(answer.ring_count == 1);
    const std::vector<MicroPoint> expected = {MicroPoint(-500, -500), MicroPoint(-500, 500),
                                              MicroPoint(500, -500), MicroPoint(500, 500)};
    CHECK(sorted_micro_points(answer, answer.rings[0]) == expected);
    CHECK(twice_area(answer, answer.rings[0]) == Approx(2.0));
}

TEST_CASE("test_solid_shapes_of_a_light_raster_has_no_ring", "[placement][solid_shapes]") {
    const std::vector<uint8_t> gray(16, 255);
    const Answer answer = call_with_capacity(gray, 4, 4, 4.0, 4.0, 0, 0);
    CHECK(answer.code == 0);
    CHECK(answer.point_count == 0);
    CHECK(answer.ring_count == 0);
}

TEST_CASE("test_solid_shapes_refuses_more_vertices_than_the_cap", "[placement][solid_shapes]") {
    // A checkerboard of 800 by 800 pixels: 320,000 isolated dark pixels, 4 vertices each, over the
    // cap of 1,000,000 vertices.
    const size_t side = 800;
    std::vector<uint8_t> gray(side * side, 255);
    for (size_t row = 0; row < side; ++row)
        for (size_t col = 0; col < side; ++col)
            if ((row + col) % 2 == 0)
                gray[row * side + col] = 0;
    const Answer answer = call_with_capacity(gray, 800, 800, 800.0, 800.0, 0, 0);
    CHECK(answer.code == LOOMORA_ERR_INVALID);
    CHECK(answer.point_count == 0);
}
