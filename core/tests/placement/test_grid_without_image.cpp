// The nailing-area-only grid (spec 011, contracts/nails-format.md section 2; ADR 0033, point 6): a
// mesh without contours needs no image and places its nails on the grid of the nailing area. A
// mesh with contours, edge and density still need the image. Tests through the C API of the
// placement.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"

namespace {

// A project with one 2D frame and its layout, built through the public API.
struct Project {
    loomora_editor *editor;
    uint32_t frame;
    uint32_t layout;

    Project() : editor(NULL), frame(0), layout(0) {
        REQUIRE(basic_project::create(&editor) == 0);
        REQUIRE(basic_project::add_frame_and_layout(editor, &frame, &layout) == 0);
    }
    ~Project() { loomora_editor_close(editor); }

  private:
    Project(const Project &);
    Project &operator=(const Project &);
};

// The member of the mesh object of an adaptive grid, and the same with contours false.
const char kGridMethod[] = "\"mesh\":{\"method\":\"adaptive_grid\",\"grid_spacing_mm\":20}";
const char kGridContoursOff[] = "\"mesh\":{\"method\":\"adaptive_grid\",\"grid_spacing_mm\":20,\"contours\":false}";
const char kDelaunayMethod[] = "\"mesh\":{\"method\":\"delaunay_triangulation\",\"grid_spacing_mm\":20}";
const char kGridContoursOn[] = "\"mesh\":{\"method\":\"adaptive_grid\",\"grid_spacing_mm\":20,\"contours\":true}";
const char kEdgeMethod[] = "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}";
const char kDensityMethod[] = "\"density\":{\"method\":\"blue_noise\",\"percent\":50}";

// The members that close every params object: 100 nails and a nailing area of 200 by 100 mm around
// the center of the frame.
const char kCommonMembers[] = ",\"count\":100,\"seed\":\"0123456789abcdef\",\"computed_name\":\"Grid\","
                              "\"min_distance_mm\":2,\"nail_diameter_mm\":2,"
                              "\"shape\":{\"shape\":\"rectangle\",\"width_mm\":200,\"height_mm\":100}}";

// The params of `placement` on the layout of `p`. `top` holds the members of the params object, each one starting with
// a comma, and `method` the member of the placement object.
std::string params_of(const Project &p, const std::string &placement, const std::string &top,
                      const std::string &method) {
    return "{\"frame\":" + basic_project::num(p.frame) + ",\"layout\":" + basic_project::num(p.layout) +
           ",\"placement\":\"" + placement + "\"" + top + "," + method + kCommonMembers;
}

// The outcome of loomora_placement_run on a 400 mm square support, with no image (gray NULL). The
// support is 100 mm wider than the nailing area on every side, so the outline nails of the nailing
// area are clear of the support edge (spec 008, FR-004).
struct Outcome {
    int32_t rc;
    std::string field;
    loomora_placement *handle;
};

Outcome run_no_image(loomora_editor *e, const std::string &params) {
    const loomora_point square[4] = {
        {-200.0, -200.0}, {200.0, -200.0}, {200.0, 200.0}, {-200.0, 200.0}};
    loomora_placement_input in = loomora_placement_input();
    in.params_json = params.c_str();
    in.width_mm = 400.0;
    in.height_mm = 400.0;
    in.outline = square;
    in.outline_count = 4;
    Outcome o;
    o.handle = NULL;
    char field[64] = {0};
    o.rc = loomora_placement_run(e, &in, NULL, NULL, &o.handle, field, sizeof field);
    o.field = field;
    return o;
}

// The code of loomora_placement_check for `params` with no image. Its refusal message goes to `message`.
int32_t check_no_image(loomora_editor *e, const std::string &params, std::string &message) {
    char field[64] = {0};
    char text[256] = {0};
    const int32_t rc = loomora_placement_check(e, params.c_str(), 0, field, sizeof field, text, sizeof text);
    message = text;
    return rc;
}

std::vector<loomora_nail> nails_of(const loomora_placement *h) {
    const int64_t n = loomora_placement_count(h);
    std::vector<loomora_nail> nails(static_cast<size_t>(n));
    if (n > 0)
        REQUIRE(loomora_placement_read(h, &nails[0], nails.size()) == n);
    return nails;
}

// Every pair of nails keeps the minimum distance min_mm, up to the micrometer of the output.
void check_min_distance(const std::vector<loomora_nail> &nails, double min_mm) {
    for (size_t a = 0; a < nails.size(); ++a) {
        for (size_t b = a + 1; b < nails.size(); ++b) {
            const double dx = nails[a].x - nails[b].x;
            const double dy = nails[a].y - nails[b].y;
            CHECK(std::sqrt(dx * dx + dy * dy) >= min_mm - 0.001);
        }
    }
}

} // namespace

TEST_CASE("nailing-area-only grid: a mesh without contours runs without an image and stays in the "
          "nailing area",
          "[placement][c_api][grid]") {
    Project p;
    // No contours member, contours false, and a photograph (a photograph never takes the contours).
    const std::string plain = params_of(p, "mesh", "", kGridMethod);
    const std::string contours_off = params_of(p, "mesh", "", kGridContoursOff);
    const std::string photograph = params_of(p, "mesh", ",\"image_type\":\"photograph\"", kGridMethod);
    const std::string *const cases[] = {&plain, &contours_off, &photograph};
    for (size_t i = 0; i < 3; ++i) {
        INFO("case " << i);
        std::string message;
        CHECK(check_no_image(p.editor, *cases[i], message) == 0);

        const Outcome o = run_no_image(p.editor, *cases[i]);
        REQUIRE(o.rc == 0);
        REQUIRE(o.handle != NULL);
        const std::vector<loomora_nail> nails = nails_of(o.handle);
        CHECK(nails.size() > 0u);
        for (size_t k = 0; k < nails.size(); ++k) {
            CHECK(std::fabs(nails[k].x) <= 100.011);
            CHECK(std::fabs(nails[k].y) <= 50.011);
        }
        loomora_placement_free(o.handle);
    }
}

TEST_CASE("nailing-area-only grid: a Delaunay mesh without contours runs without an image",
          "[placement][c_api][grid]") {
    Project p;
    const std::string params = params_of(p, "mesh", "", kDelaunayMethod);
    std::string message;
    CHECK(check_no_image(p.editor, params, message) == 0);
    const Outcome o = run_no_image(p.editor, params);
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);
    const std::vector<loomora_nail> nails = nails_of(o.handle);
    CHECK(nails.size() > 0u);
    for (size_t k = 0; k < nails.size(); ++k) {
        CHECK(std::fabs(nails[k].x) <= 100.011);
        CHECK(std::fabs(nails[k].y) <= 50.011);
    }
    loomora_placement_free(o.handle);
}

TEST_CASE("nailing-area-only grid: a mesh with contours is refused without an image, with the "
          "image message",
          "[placement][c_api][grid]") {
    Project p;
    const std::string solid = ",\"image_type\":\"solid_shapes\"";
    // Contours by default on a solid shape, and mesh.contours true. The first one names the image, but without data.
    const std::string named = params_of(p, "mesh", solid + ",\"image\":3", kGridMethod);
    const std::string absent = params_of(p, "mesh", solid, kGridMethod);
    const std::string on = params_of(p, "mesh", solid, kGridContoursOn);
    const std::string *const cases[] = {&named, &absent, &on};
    for (size_t i = 0; i < 3; ++i) {
        INFO("case " << i);
        const Outcome o = run_no_image(p.editor, *cases[i]);
        CHECK(o.rc == LOOMORA_ERR_INVALID_ITEM);
        CHECK(o.field == "image");
        CHECK(o.handle == NULL);

        std::string message;
        CHECK(check_no_image(p.editor, *cases[i], message) == LOOMORA_ERR_INVALID_ITEM);
        CHECK(message == "image: is required for edge, density and mesh");
    }
}

TEST_CASE("nailing-area-only grid: edge and density without an image are refused as before",
          "[placement][c_api][grid]") {
    Project p;
    const std::string edge = params_of(p, "edge", ",\"image_type\":\"solid_shapes\"", kEdgeMethod);
    const std::string density = params_of(p, "density", "", kDensityMethod);
    const std::string *const cases[] = {&edge, &density};
    for (size_t i = 0; i < 2; ++i) {
        INFO("case " << i);
        const Outcome o = run_no_image(p.editor, *cases[i]);
        CHECK(o.rc == LOOMORA_ERR_INVALID_ITEM);
        CHECK(o.field == "image");
        CHECK(o.handle == NULL);

        std::string message;
        CHECK(check_no_image(p.editor, *cases[i], message) == LOOMORA_ERR_INVALID_ITEM);
        CHECK(message == "image: is required for edge, density and mesh");
    }
}

TEST_CASE("nailing-area-only grid: outline false gives the nails of a request without the member",
          "[placement][c_api][grid]") {
    Project p;
    const Outcome absent = run_no_image(p.editor, params_of(p, "mesh", "", kGridMethod));
    const Outcome off =
        run_no_image(p.editor, params_of(p, "mesh", ",\"outline\":false", kGridMethod));
    REQUIRE(absent.rc == 0);
    REQUIRE(off.rc == 0);
    const std::vector<loomora_nail> expected = nails_of(absent.handle);
    const std::vector<loomora_nail> actual = nails_of(off.handle);
    REQUIRE(expected.size() > 0u);
    REQUIRE(actual.size() == expected.size());
    for (size_t k = 0; k < expected.size(); ++k) {
        CHECK(actual[k].x == expected[k].x);
        CHECK(actual[k].y == expected[k].y);
    }
    loomora_placement_free(absent.handle);
    loomora_placement_free(off.handle);
}

TEST_CASE("nailing-area-only grid: outline true places the grid by Delaunay and keeps its outline",
          "[placement][c_api][grid]") {
    Project p;
    const std::string params = params_of(p, "mesh", ",\"outline\":true", kDelaunayMethod);
    std::string message;
    CHECK(check_no_image(p.editor, params, message) == 0);
    const Outcome o = run_no_image(p.editor, params);
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);
    const std::vector<loomora_nail> nails = nails_of(o.handle);
    CHECK(nails.size() > 0u);
    // The nailing area is 200 by 100 mm: its outline is the rectangle |x| = 100 or |y| = 50, 600 mm
    // long, so one nail every 20 mm (the grid spacing) gives 30 nails on it. The other nails give
    // way to them: no two nails are closer than the grid spacing (spec 005, FR-011).
    size_t on_outline = 0;
    for (size_t k = 0; k < nails.size(); ++k) {
        CHECK(std::fabs(nails[k].x) <= 100.011);
        CHECK(std::fabs(nails[k].y) <= 50.011);
        if (std::fabs(std::fabs(nails[k].x) - 100.0) <= 0.011 ||
            std::fabs(std::fabs(nails[k].y) - 50.0) <= 0.011)
            ++on_outline;
    }
    CHECK(on_outline == 30u);
    CHECK(nails.size() > on_outline);
    check_min_distance(nails, 20.0);
    loomora_placement_free(o.handle);
}

TEST_CASE("nailing-area-only grid: outline is a boolean, accepted by both methods of the interior fill",
          "[placement][c_api][grid]") {
    Project p;
    const std::string not_booleans[] = {",\"outline\":1", ",\"outline\":\"true\"",
                                        ",\"outline\":null"};
    for (size_t i = 0; i < 3; ++i) {
        INFO("case " << i);
        std::string message;
        const std::string params = params_of(p, "mesh", not_booleans[i], kDelaunayMethod);
        CHECK(check_no_image(p.editor, params, message) == LOOMORA_ERR_INVALID_ITEM);
        CHECK(message.compare(0, 9, "outline: ") == 0);
    }
    // outline true takes the adaptive grid and the Delaunay method alike.
    const std::string adaptive = params_of(p, "mesh", ",\"outline\":true", kGridMethod);
    const std::string delaunay = params_of(p, "mesh", ",\"outline\":true", kDelaunayMethod);
    std::string message;
    CHECK(check_no_image(p.editor, adaptive, message) == 0);
    CHECK(check_no_image(p.editor, delaunay, message) == 0);
    // The outline of another fill is refused by the name of the interior fill.
    const std::string outline_fill = params_of(p, "outline", ",\"outline\":true", kGridMethod);
    CHECK(check_no_image(p.editor, outline_fill, message) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(message == "outline: is only for the interior fill (mesh without contours)");
}

TEST_CASE("nailing-area-only grid: outline true with the adaptive grid puts nails on the outline at "
          "the grid spacing, and keeps the interior",
          "[placement][c_api][grid]") {
    Project p;
    const Outcome o = run_no_image(p.editor, params_of(p, "mesh", ",\"outline\":true", kGridMethod));
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);
    const std::vector<loomora_nail> nails = nails_of(o.handle);
    // The nailing area is 200 by 100 mm, so its outline is 600 mm long: one nail every 20 mm (the
    // grid spacing) gives 30 nails on the outline.
    size_t on_outline = 0;
    size_t interior = 0;
    for (size_t k = 0; k < nails.size(); ++k) {
        const double ax = std::fabs(nails[k].x);
        const double ay = std::fabs(nails[k].y);
        CHECK(ax <= 100.011);
        CHECK(ay <= 50.011);
        if (std::fabs(ax - 100.0) <= 0.011 || std::fabs(ay - 50.0) <= 0.011)
            ++on_outline;
        else
            ++interior;
    }
    CHECK(on_outline == 30u);
    CHECK(interior > 0u);
    check_min_distance(nails, 2.0);
    loomora_placement_free(o.handle);
}

TEST_CASE("nailing-area-only grid: Delaunay with outline false keeps no nail on the outline",
          "[placement][c_api][grid]") {
    Project p;
    const Outcome o = run_no_image(p.editor, params_of(p, "mesh", ",\"outline\":false", kDelaunayMethod));
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);
    const std::vector<loomora_nail> nails = nails_of(o.handle);
    size_t interior = 0;
    for (size_t k = 0; k < nails.size(); ++k) {
        CHECK(std::fabs(nails[k].x) <= 100.011);
        CHECK(std::fabs(nails[k].y) <= 50.011);
        // The distance to the nearest side of the nailing area, in millimeters. A nail on the outline
        // is within a micrometer of it, and the nails kept lie more than 1.5 micrometers away.
        const double to_outline = std::min(100.0 - std::fabs(nails[k].x), 50.0 - std::fabs(nails[k].y));
        CHECK(to_outline > 0.0015);
        ++interior;
    }
    CHECK(interior > 0u);
    check_min_distance(nails, 2.0);
    loomora_placement_free(o.handle);
}
