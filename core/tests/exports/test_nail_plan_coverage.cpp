// Nail plan coverage (spec 013, T011 step 1): the nails that loomora_placement_run places in a zone lie inside the
// outline that loomora_export_nail_template writes for the same zone. The plan writes the zone in the frame of the
// nails: the polyline of loomora_shape_resolve with y negated, as the core resolves it for both calls. A nail on the
// contour counts as inside when it lies within kBoundaryToleranceMm of the boundary, the rule of
// test_zone_nails_inside_outline.cpp. Public C API only. Tagged [exports].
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

const double kBoundaryToleranceMm = 0.05;
// The frame of basic_project: a 500 mm square centred on the origin. It is the outline of the placement, and each
// zone of the tests lies inside it.
const double kFrameMm = 500.0;

struct Pt {
    double x;
    double y;
};

// A regular shape: a regular pentagon of 200 mm.
std::string regular_zone() {
    return "{\"shape\":\"regular_polygon\",\"sides\":5,\"width_mm\":200,\"height_mm\":200}";
}

// A free shape: an L of 60 by 80 mm, drawn at its own size (no width_mm and no height_mm).
std::string free_zone() {
    return "{\"shape\":\"free\",\"polyline\":[[0,0],[60,0],[60,20],[20,20],[20,80],[0,80]]}";
}

// The outline of the zone in the frame of the nails: the polyline of loomora_shape_resolve with y negated, because
// the placement frame has y up. The last point is not repeated.
std::vector<Pt> plan_outline(const std::string &zone) {
    size_t count = 0;
    REQUIRE(loomora_shape_resolve(zone.c_str(), NULL, 0, &count) == LOOMORA_ERR_CAPACITY);
    std::vector<double> xy(2 * count, 0.0);
    REQUIRE(loomora_shape_resolve(zone.c_str(), &xy[0], count, &count) == 0);
    std::vector<Pt> outline(count);
    for (std::size_t i = 0; i < count; ++i) {
        outline[i].x = xy[2 * i];
        outline[i].y = -xy[2 * i + 1];
    }
    return outline;
}

// Whether (px, py) lies inside the polygon, by the even-odd rule. The polygon has at least one edge.
bool inside_polygon(const std::vector<Pt> &poly, double px, double py) {
    bool inside = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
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

// Whether (px, py) lies inside the polygon or within kBoundaryToleranceMm of its boundary.
bool inside_or_on_outline(const std::vector<Pt> &poly, double px, double py) {
    if (inside_polygon(poly, px, py))
        return true;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++)
        if (distance_to_segment(poly[j], poly[i], px, py) <= kBoundaryToleranceMm)
            return true;
    return false;
}

// The parameters of an outline placement of 100 nails on the frame and the layout, with the zone as the "shape"
// member: the placement resolves it as the zone of the layout.
std::string placement_json(uint32_t frame, uint32_t layout, const std::string &zone) {
    return "{\"frame\":" + basic_project::num(frame) + ",\"layout\":" + basic_project::num(layout) +
           ",\"placement\":\"outline\",\"targets\":{\"outer\":true,\"exclusions\":false,\"interior\":false},"
           "\"count\":100,\"seed\":\"0123456789abcdef\",\"computed_name\":\"Zone\",\"min_distance_mm\":2,"
           "\"nail_diameter_mm\":2,\"shape\":" +
           zone + "}";
}

// Closes the editor when the scope ends, also when a REQUIRE fails.
class EditorGuard {
  public:
    explicit EditorGuard(loomora_editor *e) : e_(e) {}
    ~EditorGuard() { loomora_editor_close(e_); }

  private:
    EditorGuard(const EditorGuard &);
    EditorGuard &operator=(const EditorGuard &);
    loomora_editor *e_;
};

// Frees the handle of a placement run when the scope ends, also when a REQUIRE fails.
class PlacementGuard {
  public:
    explicit PlacementGuard(loomora_placement *h) : h_(h) {}
    ~PlacementGuard() { loomora_placement_free(h_); }

  private:
    PlacementGuard(const PlacementGuard &);
    PlacementGuard &operator=(const PlacementGuard &);
    loomora_placement *h_;
};

// The bytes that the plan sink receives, in order.
struct Sheets {
    std::string bytes;
};

int32_t collect_sheets(void *user, const uint8_t *data, size_t len) {
    static_cast<Sheets *>(user)->bytes.append(reinterpret_cast<const char *>(data), len);
    return 0;
}

// Places the nails of `zone` on the frame, writes their plan with the same zone, and checks each placed nail
// against the outline of the zone.
void check_plan_nails_inside(const std::string &zone) {
    loomora_editor *editor = NULL;
    REQUIRE(basic_project::create(&editor) == 0);
    EditorGuard editor_guard(editor);
    uint32_t frame = 0;
    uint32_t layout = 0;
    REQUIRE(basic_project::add_frame_and_layout(editor, &frame, &layout) == 0);

    const double half = kFrameMm / 2.0;
    const loomora_point support[4] = {{-half, -half}, {half, -half}, {half, half}, {-half, half}};
    const std::string json = placement_json(frame, layout, zone);
    loomora_placement_input in = loomora_placement_input(); // zeroed first
    in.params_json = json.c_str();
    in.width_mm = kFrameMm;
    in.height_mm = kFrameMm;
    in.outline = support;
    in.outline_count = 4;

    loomora_placement *handle = NULL;
    char field[128];
    field[0] = '\0';
    const int32_t rc = loomora_placement_run(editor, &in, NULL, NULL, &handle, field, sizeof field);
    INFO("refused field " << field);
    REQUIRE(rc == 0);
    PlacementGuard placement_guard(handle);

    const int64_t count = loomora_placement_count(handle);
    REQUIRE(count > 0);
    std::vector<loomora_nail> nails(static_cast<std::size_t>(count));
    REQUIRE(loomora_placement_read(handle, &nails[0], nails.size()) == count);

    // The plan of the same nails in the same zone. The options are those the Nails page passes (A4, margin 5 mm,
    // overlap 10 mm, scale 100). With a shape the box size is not read.
    loomora_pdf_template_options options = loomora_pdf_template_options(); // zeroed first
    options.width_mm = kFrameMm;
    options.height_mm = kFrameMm;
    options.scale_percent = 100.0;
    options.page = LOOMORA_PAGE_A4;
    options.overlap_mm = 10.0;
    options.margin_mm = 5.0;
    loomora_nail_template_input plan = loomora_nail_template_input(); // zeroed first
    plan.nails = &nails[0];
    plan.nail_count = nails.size();
    plan.shape_json = zone.c_str();
    Sheets sheets;
    REQUIRE(loomora_export_nail_template(&options, &plan, collect_sheets, &sheets, NULL) == 0);
    REQUIRE(sheets.bytes.compare(0, 8, "%PDF-1.4") == 0);

    const std::vector<Pt> outline = plan_outline(zone);
    REQUIRE(outline.size() >= 3);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        INFO("nail " << nails[i].id << " at " << nails[i].x << ", " << nails[i].y);
        CHECK(inside_or_on_outline(outline, nails[i].x, nails[i].y));
    }
}

} // namespace

TEST_CASE("exports.nail_plan_nails_inside_outline.regular_shape", "[exports]") {
    check_plan_nails_inside(regular_zone());
}

TEST_CASE("exports.nail_plan_nails_inside_outline.free_shape", "[exports]") {
    check_plan_nails_inside(free_zone());
}
