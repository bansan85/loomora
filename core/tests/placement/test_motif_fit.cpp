// Circular fit on the motif method (spec 012, FR-013, Q11): the motif request reads the key "fit" through the same
// parser as the other placements. With "circular", the pixels outside the ellipse inscribed in the picture are no
// picture, so the motif places no nail outside it. Absent means rectangular, and any other value is refused with the
// field "fit". Through loomora_placement_run on the public C API only. Tagged [placement][fit].
#include <catch2/catch.hpp>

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

// The frame is a square of 100 mm, so the ellipse inscribed in it is the circle of radius 50 mm.
const double kHalfSideMm = 50.0;
// The picture has one pixel per millimetre. Slack of the circle test, in mm: about two pixels of the boundary.
const std::size_t kSide = 100;
const double kSlackMm = 3.0;

// Owns an editor for loomora_placement_run. The run writes nothing to it.
struct Editor {
    loomora_editor *e;
    Editor() : e(NULL) { REQUIRE(basic_project::create(&e) == 0); }
    ~Editor() { loomora_editor_close(e); }

  private:
    Editor(const Editor &);
    Editor &operator=(const Editor &);
};

// The outline of the run: the square of the frame, so the picture decides where the motif may go.
struct Outline {
    std::vector<loomora_point> points;
    Outline() {
        const loomora_point corners[4] = {{-kHalfSideMm, -kHalfSideMm}, {kHalfSideMm, -kHalfSideMm},
                                          {kHalfSideMm, kHalfSideMm}, {-kHalfSideMm, kHalfSideMm}};
        points.assign(corners, corners + 4);
    }
};

// A request of the method motif: hatching at 0 degrees every 5 mm, with the required distances and `extra` members.
std::string request(const std::string &extra) {
    return "{\"method\":\"motif\",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":0,\"step_mm\":5}},"
           "\"min_distance_mm\":2,\"nail_diameter_mm\":2" + extra + "}";
}

// The picture of solid shapes that fills the frame: every pixel is dark, so the shape is the whole picture.
std::vector<uint8_t> solid_picture() { return std::vector<uint8_t>(kSide * kSide, 0); }

// Runs the request on the picture and returns the nails. The run must be accepted.
std::vector<loomora_nail> accepted_nails(const loomora_editor *e, const std::string &params) {
    const Outline outline;
    const std::vector<uint8_t> gray = solid_picture();
    loomora_placement_input in = loomora_placement_input();
    in.params_json = params.c_str();
    in.width_mm = 2.0 * kHalfSideMm;
    in.height_mm = 2.0 * kHalfSideMm;
    in.outline = &outline.points[0];
    in.outline_count = outline.points.size();
    in.gray = &gray[0];
    in.gray_width = static_cast<uint32_t>(kSide);
    in.gray_height = static_cast<uint32_t>(kSide);
    char field[128];
    std::memset(field, 0, sizeof field);
    loomora_placement *handle = NULL;
    REQUIRE(loomora_placement_run(e, &in, NULL, NULL, &handle, field, sizeof field) == 0);
    REQUIRE(handle != NULL);
    const int64_t n = loomora_placement_count(handle);
    REQUIRE(n >= 0);
    std::vector<loomora_nail> nails(static_cast<size_t>(n));
    if (n > 0)
        REQUIRE(loomora_placement_read(handle, &nails[0], nails.size()) == n);
    loomora_placement_free(handle);
    return nails;
}

// The request is refused with LOOMORA_ERR_INVALID_ITEM and the field "fit" in the message of the refusal.
void refused_on_fit(const loomora_editor *e, const std::string &params) {
    INFO(params);
    const Outline outline;
    const std::vector<uint8_t> gray = solid_picture();
    loomora_placement_input in = loomora_placement_input();
    in.params_json = params.c_str();
    in.width_mm = 2.0 * kHalfSideMm;
    in.height_mm = 2.0 * kHalfSideMm;
    in.outline = &outline.points[0];
    in.outline_count = outline.points.size();
    in.gray = &gray[0];
    in.gray_width = static_cast<uint32_t>(kSide);
    in.gray_height = static_cast<uint32_t>(kSide);
    char field[128];
    std::memset(field, 0, sizeof field);
    loomora_placement *handle = NULL;
    CHECK(loomora_placement_run(e, &in, NULL, NULL, &handle, field, sizeof field) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(std::strstr(field, "fit") != NULL);
    CHECK(handle == NULL);
}

} // namespace

TEST_CASE("test_motif_circular_fit_keeps_nails_inside_the_circle", "[placement][fit]") {
    Editor editor;
    const std::vector<loomora_nail> nails = accepted_nails(editor.e, request(",\"fit\":\"circular\""));
    REQUIRE(nails.size() > 0);
    for (size_t k = 0; k < nails.size(); ++k) {
        INFO("nail " << k << " at " << nails[k].x << ", " << nails[k].y);
        const double limit = kHalfSideMm + kSlackMm;
        CHECK(std::sqrt(nails[k].x * nails[k].x + nails[k].y * nails[k].y) <= limit);
    }
}

TEST_CASE("test_motif_without_fit_key_places_nails_in_the_corners", "[placement][fit]") {
    // Absent means rectangular: the hatching runs into the corners of the square, outside the circle.
    Editor editor;
    const std::vector<loomora_nail> nails = accepted_nails(editor.e, request(""));
    REQUIRE(nails.size() > 0);
    bool outside = false;
    for (size_t k = 0; k < nails.size(); ++k)
        outside = outside || std::sqrt(nails[k].x * nails[k].x + nails[k].y * nails[k].y) > kHalfSideMm + kSlackMm;
    CHECK(outside);
}

TEST_CASE("test_motif_unknown_fit_value_is_refused_with_field_fit", "[placement][fit]") {
    Editor editor;
    refused_on_fit(editor.e, request(",\"fit\":\"square\""));
    refused_on_fit(editor.e, request(",\"fit\":\"Circular\""));
    refused_on_fit(editor.e, request(",\"fit\":1"));
}
