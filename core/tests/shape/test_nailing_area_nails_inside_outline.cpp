// Nails inside the nailing area (spec 012, SC-007, research R1): for each of the eleven nailing
// area shapes, a run of the outline placement with the nailing area as the "shape" member of
// params_json places every nail inside the outline of the nailing area. The nailing area outline is
// the one of loomora_shape_resolve with y negated, because the placement frame has y up (the core
// does the same in resolve_nailing_area_frame). The placement puts its nails on the contour, so a
// nail counts as inside when it lies in the outline or within 0.05 mm of its boundary. Through
// loomora_placement_run and the public C API only. Tagged [shape][nailing-area][nails].
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"

namespace {

const char *const kTokens[11] = {"circle",   "ellipse",    "rectangle", "square", "regular_polygon", "heart",
                                 "drop",     "star",       "clover",    "crescent", "free"};
const double kBoundaryToleranceMm = 0.05;

struct Pt {
    double x;
    double y;
};

// The parameters of a nailing area shape of the default 200 mm size. A free silhouette takes its
// own polyline.
std::string shape_params(const std::string &token) {
    if (token == "free")
        return "{\"shape\":\"free\",\"polyline\":[[0,0],[60,0],[60,20],[20,20],[20,80],[0,80]]}";
    return "{\"shape\":\"" + token + "\",\"width_mm\":200,\"height_mm\":200}";
}

// The outline of the nailing area in the placement frame: the resolved polyline with y negated.
std::vector<Pt> nailing_area_outline(const std::string &params) {
    size_t count = 0;
    REQUIRE(loomora_shape_resolve(params.c_str(), NULL, 0, &count) == LOOMORA_ERR_CAPACITY);
    std::vector<double> xy(2 * count, 0.0);
    REQUIRE(loomora_shape_resolve(params.c_str(), &xy[0], count, &count) == 0);
    std::vector<Pt> outline(count);
    for (std::size_t i = 0; i < count; ++i) {
        outline[i].x = xy[2 * i];
        outline[i].y = -xy[2 * i + 1];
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
        if (distance_to_segment(poly[j], poly[i], px, py) <= kBoundaryToleranceMm)
            return true;
    return false;
}

// Parameters of an outline placement of 100 nails on `frame` and `layout`, with the nailing area
// `nailing_area` given as shape object.
std::string placement_params(uint32_t frame, uint32_t layout, const std::string &nailing_area) {
    return "{\"frame\":" + basic_project::num(frame) + ",\"layout\":" + basic_project::num(layout) +
           ",\"placement\":\"outline\",\"targets\":{\"outer\":true,\"exclusions\":false,"
           "\"interior\":false},"
           "\"count\":100,\"seed\":\"0123456789abcdef\",\"computed_name\":\"Nailing "
           "area\",\"min_distance_mm\":2,"
           "\"nail_diameter_mm\":2,\"shape\":" +
           nailing_area + "}";
}

struct Fixture {
    loomora_editor *editor;
    uint32_t frame;
    uint32_t layout;

    Fixture() : editor(NULL), frame(0), layout(0) {
        REQUIRE(basic_project::create(&editor) == 0);
        REQUIRE(basic_project::add_frame_and_layout(editor, &frame, &layout) == 0);
    }
    ~Fixture() { loomora_editor_close(editor); }

  private:
    Fixture(const Fixture &);
    Fixture &operator=(const Fixture &);
};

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

TEST_CASE("test_nailing_area_nails_stay_inside_each_of_the_eleven_shapes",
          "[shape][nailing-area][nails]") {
    Fixture f;
    // The support of basic_project is a 500 mm square, centred on the origin, larger than every
    // nailing area.
    const loomora_point support[4] = {{-250.0, -250.0}, {250.0, -250.0}, {250.0, 250.0}, {-250.0, 250.0}};
    for (std::size_t k = 0; k < 11; ++k) {
        INFO("nailing area " << kTokens[k]);
        const std::string nailing_area = shape_params(kTokens[k]);
        const std::string json = placement_params(f.frame, f.layout, nailing_area);
        loomora_placement_input in = loomora_placement_input();
        in.params_json = json.c_str();
        in.width_mm = 500.0;
        in.height_mm = 500.0;
        in.outline = support;
        in.outline_count = 4;

        loomora_placement *handle = NULL;
        char field[64];
        field[0] = '\0';
        const int32_t rc = loomora_placement_run(f.editor, &in, NULL, NULL, &handle, field, sizeof field);
        INFO("refused field " << field);
        REQUIRE(rc == 0);
        HandleGuard guard(handle);

        const std::vector<Pt> outline = nailing_area_outline(nailing_area);
        const int64_t n = loomora_placement_count(handle);
        REQUIRE(n > 0);
        std::vector<loomora_nail> nails(static_cast<std::size_t>(n));
        REQUIRE(loomora_placement_read(handle, &nails[0], nails.size()) == n);
        for (std::size_t i = 0; i < nails.size(); ++i) {
            INFO("nail " << i << " at " << nails[i].x << ", " << nails[i].y);
            CHECK(inside_or_on_outline(outline, nails[i].x, nails[i].y));
        }
    }
}
