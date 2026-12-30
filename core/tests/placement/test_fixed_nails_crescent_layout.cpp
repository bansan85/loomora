// Fixed nails of a circle on a crescent support (spec 014): the nailing area of a fixed nail set is
// its shape, placed at the offset of the set on the support. A 70 mm circle at the offset (-55, 0)
// of the default 200 mm crescent moon: the outline placement puts every nail on that circle and
// inside the support. The nails are stored relative to the center of the layout, so the circle is
// centered on the origin of the nail frame and the support is shifted by minus the offset. The set
// is not stored yet (layout 0), so the run takes its offset from the parameters. Through
// loomora_placement_run and the public C API only. Tagged [placement][nailing-area][layout].
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../../include/loomora_project.h"
#include "../../include/loomora_shape.h"
#include "../basic_project.hpp"

namespace {

// The shape members of the crescent of the UI's default support (200 mm, 80 % and 50 %).
const char *const kMoonShape = "\"shape\":\"crescent\",\"width_mm\":200,\"height_mm\":200,"
                               "\"crescent_percent\":80,\"offset_percent\":50";
// The fixed nail set of the case: a circle of 70 mm at the layout offset (-55, 0) mm on the
// support.
const double kOffsetXmm = -55.0;
const double kCircleRadiusMm = 35.0;
const double kToleranceMm = 0.05;

struct Pt {
    double x;
    double y;
};

// The outline of the shape of `params` (loomora_shape_resolve, y up, centered on the bounding box).
std::vector<Pt> outline_of(const std::string &params) {
    size_t count = 0;
    REQUIRE(loomora_shape_resolve(params.c_str(), NULL, 0, &count) == LOOMORA_ERR_CAPACITY);
    std::vector<double> xy(2 * count, 0.0);
    REQUIRE(loomora_shape_resolve(params.c_str(), &xy[0], count, &count) == 0);
    std::vector<Pt> outline(count);
    for (std::size_t i = 0; i < count; ++i) {
        outline[i].x = xy[2 * i];
        outline[i].y = xy[2 * i + 1];
    }
    return outline;
}

// Whether (px, py) lies inside the polygon (even-odd rule).
bool inside_polygon(const std::vector<Pt> &poly, double px, double py) {
    bool inside = false;
    const std::size_t n = poly.size();
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const Pt &a = poly[i];
        const Pt &b = poly[j];
        if ((a.y > py) != (b.y > py) && px < (b.x - a.x) * (py - a.y) / (b.y - a.y) + a.x)
            inside = !inside;
    }
    return inside;
}

// The distance from (px, py) to the segment from a to b.
double distance_to_segment(const Pt &a, const Pt &b, double px, double py) {
    const double dx = b.x - a.x;
    const double dy = b.y - a.y;
    const double length2 = dx * dx + dy * dy;
    double t = length2 > 0.0 ? ((px - a.x) * dx + (py - a.y) * dy) / length2 : 0.0;
    if (t < 0.0)
        t = 0.0;
    if (t > 1.0)
        t = 1.0;
    const double cx = a.x + t * dx - px;
    const double cy = a.y + t * dy - py;
    return std::sqrt(cx * cx + cy * cy);
}

// Whether (px, py) lies inside the polygon or within the tolerance of its boundary.
bool inside_or_on_outline(const std::vector<Pt> &poly, double px, double py) {
    if (inside_polygon(poly, px, py))
        return true;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if (distance_to_segment(poly[j], poly[i], px, py) <= kToleranceMm)
            return true;
    return false;
}

// The JSON of the crescent frame, as the UI creates it (loomora_shape_frame_json).
std::string frame_json() {
    const std::string params = std::string("{\"name\":\"Moon\",") + kMoonShape + "}";
    const int64_t needed = loomora_shape_frame_json(params.c_str(), NULL, 0);
    REQUIRE(needed > 0);
    std::vector<uint8_t> buf(static_cast<std::size_t>(needed));
    REQUIRE(loomora_shape_frame_json(params.c_str(), &buf[0], buf.size()) == needed);
    return std::string(buf.begin(), buf.end());
}

// The parameters of an outline placement of 500 nails on `frame`, for a fixed nail set that is not
// stored yet (layout 0), with the 70 mm circle as the nailing area and the offset of the set on the
// support.
std::string placement_params(uint32_t frame) {
    return "{\"frame\":" + basic_project::num(frame) +
           ",\"layout\":0"
           ",\"placement\":\"outline\",\"targets\":{\"outer\":true,\"exclusions\":false,"
           "\"interior\":false},"
           "\"count\":500,\"seed\":\"0123456789abcdef\",\"computed_name\":\"Fixed nail set 2\","
           "\"min_distance_mm\":1,\"nail_diameter_mm\":1,"
           "\"layout_offset\":{\"x_mm\":-55,\"y_mm\":0},"
           "\"shape\":{\"shape\":\"circle\",\"width_mm\":70,\"height_mm\":70}}";
}

// Frees the handle of a run when the scope ends, also when a REQUIRE fails.
class HandleGuard {
  public:
    explicit HandleGuard(loomora_placement *h) : h_(h) {}
    ~HandleGuard() { loomora_placement_free(h_); }

  private:
    HandleGuard(const HandleGuard &);
    HandleGuard &operator=(const HandleGuard &);
    loomora_placement *h_;
};

} // namespace

TEST_CASE("test_fixed_circle_nails_on_crescent_layout_stay_on_the_circle",
          "[placement][nailing-area][layout]") {
    loomora_editor *editor = NULL;
    REQUIRE(basic_project::create(&editor) == 0);
    uint32_t frame = 0;
    REQUIRE(loomora_editor_add_frame(editor, frame_json().c_str(), &frame) == 0);

    // The support in its own frame, and its box: the extents of the outline.
    const std::vector<Pt> support = outline_of(std::string("{") + kMoonShape + "}");
    REQUIRE(support.size() >= 3);
    double min_x = support[0].x;
    double max_x = support[0].x;
    double min_y = support[0].y;
    double max_y = support[0].y;
    for (std::size_t i = 0; i < support.size(); ++i) {
        min_x = std::min(min_x, support[i].x);
        max_x = std::max(max_x, support[i].x);
        min_y = std::min(min_y, support[i].y);
        max_y = std::max(max_y, support[i].y);
    }
    // The support in the frame of the nails: the outline shifted by minus the offset of the layout.
    std::vector<Pt> support_in_layout = support;
    for (std::size_t i = 0; i < support_in_layout.size(); ++i)
        support_in_layout[i].x -= kOffsetXmm;

    std::vector<loomora_point> outline_points(support.size());
    for (std::size_t i = 0; i < support.size(); ++i) {
        outline_points[i].x = support[i].x;
        outline_points[i].y = support[i].y;
    }
    const std::string json = placement_params(frame);
    loomora_placement_input in = loomora_placement_input();
    in.params_json = json.c_str();
    in.width_mm = max_x - min_x;
    in.height_mm = max_y - min_y;
    in.outline = &outline_points[0];
    in.outline_count = outline_points.size();

    loomora_placement *handle = NULL;
    char field[64];
    field[0] = '\0';
    const int32_t rc = loomora_placement_run(editor, &in, NULL, NULL, &handle, field, sizeof field);
    INFO("refused field " << field);
    REQUIRE(rc == 0);
    HandleGuard guard(handle);

    const int64_t n = loomora_placement_count(handle);
    INFO("nails placed " << n);
    REQUIRE(n > 100);
    std::vector<loomora_nail> nails(static_cast<std::size_t>(n));
    REQUIRE(loomora_placement_read(handle, &nails[0], nails.size()) == n);

    std::size_t off_circle = 0;
    std::size_t outside_support = 0;
    double worst_radial_error = 0.0;
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const double radius = std::sqrt(nails[i].x * nails[i].x + nails[i].y * nails[i].y);
        const double error = std::fabs(radius - kCircleRadiusMm);
        if (error > worst_radial_error)
            worst_radial_error = error;
        if (error > kToleranceMm)
            ++off_circle;
        if (!inside_or_on_outline(support_in_layout, nails[i].x, nails[i].y))
            ++outside_support;
    }
    INFO("worst radial error " << worst_radial_error << " mm over " << nails.size() << " nails");
    CHECK(off_circle == 0);
    CHECK(outside_support == 0);

    loomora_editor_close(editor);
}
