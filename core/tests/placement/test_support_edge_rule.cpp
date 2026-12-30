// The support edge rule of a placement request: the member support_edge_rule of params_json, and of
// the motif request. False takes the outline of the support out of the minimum distance rule: the
// minimum distance then applies between nails only, and the nails still lie inside the outline. The
// preview of the anchored nails of an image has no support and sends false. Absent or true keeps
// the rule of the support. Tests through the C API of the placement, tagged [support_edge_rule].
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"

namespace {

// The frame of every run, in millimeters, and the side of its gray raster in pixels (one pixel per
// millimeter).
const double kFrameMm = 100.0;
const uint32_t kSide = 100;

// A project with one frame and its layout, built through the public API. The runs write nothing to
// it.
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

// The handle of a run, freed when it goes out of scope.
struct Handle {
    loomora_placement *handle;
    Handle() : handle(NULL) {}
    ~Handle() { loomora_placement_free(handle); }

  private:
    Handle(const Handle &);
    Handle &operator=(const Handle &);
};

// The gray raster of the frame: black (0) where the center of a pixel lies in the box [x0, x1] by
// [y0, y1] in millimeters (y up), white (255) elsewhere. Row 0 is the top of the frame.
std::vector<uint8_t> box_image(double x0, double x1, double y0, double y1) {
    std::vector<uint8_t> gray(static_cast<std::size_t>(kSide) * kSide, 255);
    const double pixel = kFrameMm / kSide;
    for (uint32_t row = 0; row < kSide; ++row) {
        for (uint32_t col = 0; col < kSide; ++col) {
            const double x = -kFrameMm / 2.0 + (col + 0.5) * pixel;
            const double y = kFrameMm / 2.0 - (row + 0.5) * pixel;
            if (x >= x0 && x <= x1 && y >= y0 && y <= y1)
                gray[static_cast<std::size_t>(row) * kSide + col] = 0;
        }
    }
    return gray;
}

// Runs loomora_placement_run on the square support of half side half_mm, centered on the frame. gray
// is the raster of the image, or NULL. The handle of the answer goes to out, and the field of a
// refusal to field. Returns the code.
int32_t run_on(loomora_editor *e, const std::string &params, double half_mm,
               const std::vector<uint8_t> *gray, Handle &out, std::string &field) {
    const loomora_point corners[4] = {
        {-half_mm, -half_mm}, {half_mm, -half_mm}, {half_mm, half_mm}, {-half_mm, half_mm}};
    loomora_placement_input in = loomora_placement_input();
    in.params_json = params.c_str();
    in.width_mm = kFrameMm;
    in.height_mm = kFrameMm;
    in.outline = corners;
    in.outline_count = 4;
    if (gray != NULL) {
        in.gray = &(*gray)[0];
        in.gray_width = kSide;
        in.gray_height = kSide;
    }
    char text[128];
    std::memset(text, 0, sizeof text);
    const int32_t rc = loomora_placement_run(e, &in, NULL, NULL, &out.handle, text, sizeof text);
    field = text;
    return rc;
}

// The nails of a handle, in the order of the run.
std::vector<loomora_nail> nails_of(const loomora_placement *h) {
    const int64_t n = loomora_placement_count(h);
    std::vector<loomora_nail> nails(static_cast<std::size_t>(n));
    if (n > 0)
        REQUIRE(loomora_placement_read(h, &nails[0], nails.size()) == n);
    return nails;
}

// Runs a placement that must succeed, and returns its nails.
std::vector<loomora_nail> nails_run(loomora_editor *e, const std::string &params, double half_mm,
                                    const std::vector<uint8_t> *gray) {
    Handle h;
    std::string field;
    REQUIRE(run_on(e, params, half_mm, gray, h, field) == 0);
    REQUIRE(h.handle != NULL);
    return nails_of(h.handle);
}

// Runs a motif request that must succeed. The answer is parsed into doc, and the nails into nails.
void motif_run(loomora_editor *e, const std::string &params, double half_mm,
               const std::vector<uint8_t> &gray, rapidjson::Document &doc,
               std::vector<loomora_nail> &nails) {
    Handle h;
    std::string field;
    REQUIRE(run_on(e, params, half_mm, &gray, h, field) == 0);
    REQUIRE(h.handle != NULL);
    const int64_t size = loomora_placement_report(h.handle, NULL, 0);
    REQUIRE(size > 0);
    std::string text(static_cast<std::size_t>(size), '\0');
    REQUIRE(loomora_placement_report(h.handle, &text[0], text.size()) == size);
    doc.Parse(text.c_str(), text.size());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.IsObject());
    nails = nails_of(h.handle);
}

// The status of a motif answer, and the count of nails dropped for the minimum distance to the
// support edge.
std::string status_of(rapidjson::Document &doc) {
    REQUIRE(doc["status"].IsString());
    return doc["status"].GetString();
}

std::size_t dropped_of(rapidjson::Document &doc) {
    REQUIRE(doc["dropped_min_distance"].IsUint64());
    return static_cast<std::size_t>(doc["dropped_min_distance"].GetUint64());
}

// The distance in millimeters from a nail to the outline of the square support of half side
// half_mm. The nail lies inside the support.
double frame_distance(const loomora_nail &nail, double half_mm) {
    return std::min(half_mm - std::fabs(nail.x), half_mm - std::fabs(nail.y));
}

// The count of nails nearer than min_mm to the outline of the square support of half side half_mm.
std::size_t near_frame_count(const std::vector<loomora_nail> &nails, double half_mm,
                             double min_mm) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < nails.size(); ++i) {
        if (frame_distance(nails[i], half_mm) < min_mm - 0.001)
            ++count;
    }
    return count;
}

// Every nail lies in the square support of half side half_mm, its outline included.
void check_inside(const std::vector<loomora_nail> &nails, double half_mm) {
    for (std::size_t i = 0; i < nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(std::fabs(nails[i].x) <= half_mm + 0.001);
        CHECK(std::fabs(nails[i].y) <= half_mm + 0.001);
    }
}

// Every pair of nails is at least min_mm apart, up to the micrometer of the output.
void check_min_distance(const std::vector<loomora_nail> &nails, double min_mm) {
    for (std::size_t a = 0; a < nails.size(); ++a) {
        for (std::size_t b = a + 1; b < nails.size(); ++b) {
            INFO("nails " << a << " and " << b);
            const double dx = nails[a].x - nails[b].x;
            const double dy = nails[a].y - nails[b].y;
            CHECK(std::sqrt(dx * dx + dy * dy) >= min_mm - 0.001);
        }
    }
}

// The two runs give the same nails, record by record.
void check_same_nails(const std::vector<loomora_nail> &a, const std::vector<loomora_nail> &b) {
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("nail " << i);
        CHECK(a[i].x == b[i].x);
        CHECK(a[i].y == b[i].y);
        CHECK(a[i].kind == b[i].kind);
        CHECK(a[i].flags == b[i].flags);
    }
}

// The members of a placement request after frame and layout: the count, the placement members and
// the member support_edge_rule (empty when absent, else a comma and the member).
std::string request_of(const Project &p, const char *count, const std::string &members,
                       const std::string &rule) {
    return "{\"frame\":" + basic_project::num(p.frame) +
           ",\"layout\":" + basic_project::num(p.layout) + "," + members + ",\"count\":" + count +
           ",\"seed\":\"0123456789abcdef\",\"computed_name\":\"Support edge rule\"" + rule + "}";
}

// The request of an adaptive grid without contours, with no image, at a grid spacing and a minimum
// distance in mm.
std::string mesh_request(const Project &p, const char *spacing_mm, const char *min_mm,
                         const std::string &rule) {
    return request_of(
        p, "1000",
        "\"placement\":\"mesh\",\"mesh\":{\"method\":\"adaptive_grid\",\"grid_spacing_mm\":" +
            std::string(spacing_mm) + ",\"contours\":false},\"min_distance_mm\":" + min_mm +
            ",\"nail_diameter_mm\":1",
        rule);
}

// The request of the edge placement of a solid shape image, with a 2 mm minimum distance and 6
// nails.
std::string edge_request(const Project &p, const std::string &rule) {
    return request_of(
        p, "6",
        "\"placement\":\"edge\",\"image\":1,\"image_type\":\"solid_shapes\","
        "\"edge\":{\"detector\":\"sobel\",\"low_threshold\":0,\"high_threshold\":255},"
        "\"min_distance_mm\":2,\"nail_diameter_mm\":1",
        rule);
}

// The request of the method motif: a hatching of 0 degrees at 5 mm, a 2 mm minimum distance and a 2
// mm nail.
std::string motif_request(const std::string &rule) {
    return "{\"method\":\"motif\",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":"
           "0,\"step_mm\":5}},"
           "\"min_distance_mm\":2,\"nail_diameter_mm\":2" +
           rule + "}";
}

} // namespace

TEST_CASE("test_support_edge_rule_off_keeps_motif_nails_near_the_frame",
          "[placement][support_edge_rule]") {
    // The 50 mm solid square of the image lies in a 52 mm support, 1 mm from its edge. The hatching
    // ends on that edge are under the 2 mm minimum distance. With the rule off they are kept, none
    // is counted as dropped, and every nail stays in the support.
    Project p;
    const std::vector<uint8_t> gray = box_image(-25.0, 25.0, -25.0, 25.0);
    rapidjson::Document doc;
    std::vector<loomora_nail> nails;
    motif_run(p.editor, motif_request(",\"support_edge_rule\":false"), 26.0, gray, doc, nails);
    CHECK(status_of(doc) == "ok");
    CHECK(dropped_of(doc) == 0u);
    CHECK(near_frame_count(nails, 26.0, 2.0) > 0u);
    check_inside(nails, 26.0);
}

TEST_CASE("test_support_edge_rule_off_keeps_the_minimum_distance_between_motif_nails",
          "[placement][support_edge_rule]") {
    // The same motif with the rule off: the nails kept near the edge are still 2 mm apart from each
    // other.
    Project p;
    const std::vector<uint8_t> gray = box_image(-25.0, 25.0, -25.0, 25.0);
    rapidjson::Document doc;
    std::vector<loomora_nail> nails;
    motif_run(p.editor, motif_request(",\"support_edge_rule\":false"), 26.0, gray, doc, nails);
    REQUIRE(nails.size() > 0u);
    check_min_distance(nails, 2.0);
}

TEST_CASE("test_support_edge_rule_off_keeps_mesh_nodes_near_the_frame",
          "[placement][support_edge_rule]") {
    // The nodes of a 10 mm grid at 40 mm from the center of a 90 mm support lie 5 mm from its edge,
    // under the 6 mm minimum distance. The rule off keeps them. Absent, the rule drops them and
    // keeps fewer nails.
    Project p;
    const std::vector<loomora_nail> kept =
        nails_run(p.editor, mesh_request(p, "10", "6", ",\"support_edge_rule\":false"), 45.0, NULL);
    const std::vector<loomora_nail> dropped =
        nails_run(p.editor, mesh_request(p, "10", "6", ""), 45.0, NULL);
    CHECK(near_frame_count(kept, 45.0, 6.0) > 0u);
    CHECK(near_frame_count(dropped, 45.0, 6.0) == 0u);
    CHECK(dropped.size() < kept.size());
    check_inside(kept, 45.0);
}

TEST_CASE("test_support_edge_rule_off_keeps_the_minimum_distance_between_mesh_nodes",
          "[placement][support_edge_rule]") {
    // A 4 mm grid under a 6 mm minimum distance: the nodes that lie too close to a kept node are
    // dropped, with the rule off too. The kept nodes are 6 mm apart and inside the support.
    Project p;
    const std::vector<loomora_nail> kept =
        nails_run(p.editor, mesh_request(p, "4", "6", ",\"support_edge_rule\":false"), 45.0, NULL);
    REQUIRE(kept.size() > 0u);
    check_min_distance(kept, 6.0);
    check_inside(kept, 45.0);
}

TEST_CASE("test_support_edge_rule_off_keeps_edge_nails_near_the_frame",
          "[placement][support_edge_rule]") {
    // The solid square of the image spans x from -49 to 0 and y from 0 to 49 mm, so its left and
    // top corners lie 1 mm from the frame edge of a 100 mm support, under the 2 mm minimum
    // distance. With the rule off these corners are placed. With the rule absent they are dropped,
    // and the nails stay in the support.
    Project p;
    const std::vector<uint8_t> gray = box_image(-49.0, 0.0, 0.0, 49.0);
    const std::vector<loomora_nail> off =
        nails_run(p.editor, edge_request(p, ",\"support_edge_rule\":false"), 50.0, &gray);
    const std::vector<loomora_nail> on = nails_run(p.editor, edge_request(p, ""), 50.0, &gray);
    CHECK(near_frame_count(off, 50.0, 2.0) > 0u);
    CHECK(near_frame_count(on, 50.0, 2.0) == 0u);
    check_inside(off, 50.0);
    check_inside(on, 50.0);
}

TEST_CASE("test_support_edge_rule_off_keeps_the_minimum_distance_between_edge_nails",
          "[placement][support_edge_rule]") {
    // The same placement with the rule off: the nails are 2 mm apart from each other.
    Project p;
    const std::vector<uint8_t> gray = box_image(-49.0, 0.0, 0.0, 49.0);
    const std::vector<loomora_nail> off =
        nails_run(p.editor, edge_request(p, ",\"support_edge_rule\":false"), 50.0, &gray);
    REQUIRE(off.size() > 0u);
    check_min_distance(off, 2.0);
}

TEST_CASE("test_support_edge_rule_absent_or_true_keeps_the_rule_of_the_support",
          "[placement][support_edge_rule]") {
    // Without the member, or with true, each request gives the nails of the rule of the support, as
    // before the member existed.
    Project p;
    const std::vector<uint8_t> gray = box_image(-25.0, 25.0, -25.0, 25.0);
    rapidjson::Document absent_doc;
    rapidjson::Document true_doc;
    std::vector<loomora_nail> absent_motif;
    std::vector<loomora_nail> true_motif;
    motif_run(p.editor, motif_request(""), 26.0, gray, absent_doc, absent_motif);
    motif_run(p.editor, motif_request(",\"support_edge_rule\":true"), 26.0, gray, true_doc,
              true_motif);
    CHECK(dropped_of(absent_doc) > 0u);
    CHECK(dropped_of(true_doc) == dropped_of(absent_doc));
    check_same_nails(absent_motif, true_motif);

    const std::vector<loomora_nail> absent_mesh =
        nails_run(p.editor, mesh_request(p, "10", "6", ""), 45.0, NULL);
    const std::vector<loomora_nail> true_mesh =
        nails_run(p.editor, mesh_request(p, "10", "6", ",\"support_edge_rule\":true"), 45.0, NULL);
    check_same_nails(absent_mesh, true_mesh);

    const std::vector<uint8_t> edge_gray = box_image(-49.0, 0.0, 0.0, 49.0);
    const std::vector<loomora_nail> absent_edge =
        nails_run(p.editor, edge_request(p, ""), 50.0, &edge_gray);
    const std::vector<loomora_nail> true_edge =
        nails_run(p.editor, edge_request(p, ",\"support_edge_rule\":true"), 50.0, &edge_gray);
    check_same_nails(absent_edge, true_edge);
}

TEST_CASE("test_support_edge_rule_must_be_true_or_false", "[placement][support_edge_rule]") {
    // A value that is not a boolean is refused with LOOMORA_ERR_INVALID_ITEM, and the field names
    // the member, in the placement check and in the motif run.
    Project p;
    char field[64] = {0};
    char message[256] = {0};
    const std::string params = mesh_request(p, "10", "6", ",\"support_edge_rule\":1");
    const int32_t check_rc = loomora_placement_check(p.editor, params.c_str(), 0, field,
                                                     sizeof field, message, sizeof message);
    CHECK(check_rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(std::string(field) == "support_edge_rule");

    Handle h;
    std::string motif_field;
    const int32_t run_rc = run_on(p.editor, motif_request(",\"support_edge_rule\":\"no\""), 26.0,
                                  NULL, h, motif_field);
    CHECK(run_rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(motif_field == "support_edge_rule");
    CHECK(h.handle == NULL);
}
