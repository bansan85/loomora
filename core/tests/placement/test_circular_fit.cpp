// Circular fit of the picture in the placement input (spec 012, FR-013, research R4): the optional key "fit" of
// params_json takes "circular" or "rectangular", and an absent key means "rectangular". With "circular", the pixels
// outside the ellipse inscribed in the raster count as no picture, so a density run places no nail outside that
// ellipse (a slack of two cells is allowed for the boundary cells). Any other value is refused with the field "fit".
// Through loomora_placement_run, loomora_placement_check and loomora_placement_validate, on the public C API only.
// Tagged [placement][fit].
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"

namespace {

// The support is a 200 by 120 mm rectangle, so the ellipse inscribed in it has the semi-axes 100 and 60 mm.
const double kHalfWidthMm = 100.0;
const double kHalfHeightMm = 60.0;
// Slack of the ellipse test, in mm: about two cells of the 64 by 40 pixel raster (3.1 mm by 3.0 mm).
const double kSlackMm = 8.0;
const uint32_t kRasterWidth = 64;
const uint32_t kRasterHeight = 40;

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

// One density run: the params text, the outline and the picture, owned here because the input points into them.
struct Input {
    std::string json;
    std::vector<loomora_point> outline;
    std::vector<uint8_t> gray;

    loomora_placement_input input() const {
        loomora_placement_input in = loomora_placement_input();
        in.params_json = json.c_str();
        in.width_mm = 2.0 * kHalfWidthMm;
        in.height_mm = 2.0 * kHalfHeightMm;
        in.outline = &outline[0];
        in.outline_count = outline.size();
        in.gray = &gray[0];
        in.gray_width = kRasterWidth;
        in.gray_height = kRasterHeight;
        return in;
    }
};

// A density run on the support of the fixture: a black picture of the raster, so that the density is the same
// everywhere in the support, and the rectangle of the support as the outline. `fit_member` is the member text of
// the key "fit" ("" for an absent key).
Input density_input(const Fixture &f, const std::string &fit_member) {
    Input in;
    in.json = "{\"frame\":" + basic_project::num(f.frame) + ",\"layout\":" + basic_project::num(f.layout) +
              ",\"image\":7,\"placement\":\"density\",\"density\":{\"method\":\"blue_noise\",\"percent\":50},"
              "\"count\":100,\"seed\":\"0123456789abcdef\",\"computed_name\":\"Fresh name\","
              "\"min_distance_mm\":2,\"nail_diameter_mm\":2";
    if (!fit_member.empty())
        in.json += "," + fit_member;
    in.json += "}";
    loomora_point corner = loomora_point();
    corner.x = -kHalfWidthMm;
    corner.y = -kHalfHeightMm;
    in.outline.push_back(corner);
    corner.x = kHalfWidthMm;
    in.outline.push_back(corner);
    corner.y = kHalfHeightMm;
    in.outline.push_back(corner);
    corner.x = -kHalfWidthMm;
    in.outline.push_back(corner);
    in.gray.assign(static_cast<size_t>(kRasterWidth) * kRasterHeight, 0);
    return in;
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

struct Outcome {
    int32_t rc;
    std::string field;
    loomora_placement *handle;
};

Outcome run(const loomora_editor *e, const Input &in) {
    char field[64];
    field[0] = '\0';
    loomora_placement *handle = NULL;
    const loomora_placement_input pin = in.input();
    Outcome o;
    o.rc = loomora_placement_run(e, &pin, NULL, NULL, &handle, field, sizeof field);
    o.field = field;
    o.handle = handle;
    return o;
}

// The nails of a handle, in generation order.
std::vector<loomora_nail> nails_of(const loomora_placement *h) {
    const int64_t n = loomora_placement_count(h);
    REQUIRE(n >= 0);
    std::vector<loomora_nail> nails(static_cast<size_t>(n));
    if (n > 0)
        REQUIRE(loomora_placement_read(h, &nails[0], nails.size()) == n);
    return nails;
}

// Whether (x, y) lies inside the ellipse inscribed in the support, grown by the slack.
bool inside_slackened_ellipse(double x, double y) {
    const double a = kHalfWidthMm + kSlackMm;
    const double b = kHalfHeightMm + kSlackMm;
    return (x * x) / (a * a) + (y * y) / (b * b) <= 1.0;
}

// Whether (x, y) lies outside the ellipse inscribed in the support.
bool outside_ellipse(double x, double y) {
    return (x * x) / (kHalfWidthMm * kHalfWidthMm) + (y * y) / (kHalfHeightMm * kHalfHeightMm) > 1.0;
}

} // namespace

TEST_CASE("test_circular_fit_masks_outside_ellipse", "[placement][fit]") {
    Fixture f;
    const Outcome o = run(f.editor, density_input(f, "\"fit\":\"circular\""));
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);
    HandleGuard guard(o.handle);
    const std::vector<loomora_nail> nails = nails_of(o.handle);
    REQUIRE(nails.size() > 0);
    for (size_t k = 0; k < nails.size(); ++k) {
        INFO("nail " << k << " at " << nails[k].x << ", " << nails[k].y);
        CHECK(inside_slackened_ellipse(nails[k].x, nails[k].y));
    }
}

TEST_CASE("test_rectangular_fit_keeps_nails_outside_the_ellipse", "[placement][fit]") {
    Fixture f;
    const Outcome o = run(f.editor, density_input(f, "\"fit\":\"rectangular\""));
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);
    HandleGuard guard(o.handle);
    const std::vector<loomora_nail> nails = nails_of(o.handle);
    bool any_outside = false;
    for (size_t k = 0; k < nails.size(); ++k)
        any_outside = any_outside || outside_ellipse(nails[k].x, nails[k].y);
    // The corners of the rectangle hold about a fifth of its area: a run of 100 nails puts some of them there.
    CHECK(any_outside);
}

TEST_CASE("test_absent_fit_key_means_rectangular", "[placement][fit]") {
    Fixture f;
    const Outcome absent = run(f.editor, density_input(f, ""));
    const Outcome rectangular = run(f.editor, density_input(f, "\"fit\":\"rectangular\""));
    REQUIRE(absent.rc == 0);
    REQUIRE(rectangular.rc == 0);
    HandleGuard absent_guard(absent.handle);
    HandleGuard rectangular_guard(rectangular.handle);
    const std::vector<loomora_nail> a = nails_of(absent.handle);
    const std::vector<loomora_nail> r = nails_of(rectangular.handle);
    REQUIRE(a.size() == r.size());
    for (size_t k = 0; k < a.size(); ++k) {
        INFO("nail " << k);
        CHECK(a[k].x == r[k].x);
        CHECK(a[k].y == r[k].y);
    }
}

TEST_CASE("test_unknown_fit_value_is_refused_with_field_fit", "[placement][fit]") {
    Fixture f;
    const std::string bad[] = {"\"fit\":\"square\"", "\"fit\":\"Circular\"", "\"fit\":\"\"", "\"fit\":1",
                               "\"fit\":null"};
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("member " << bad[i]);
        const Input in = density_input(f, bad[i]);

        const Outcome o = run(f.editor, in);
        CHECK(o.rc == LOOMORA_ERR_INVALID_ITEM);
        CHECK(o.field == "fit");
        CHECK(o.handle == NULL);

        char field[64];
        char message[256];
        field[0] = '\0';
        message[0] = '\0';
        CHECK(loomora_placement_check(f.editor, in.json.c_str(), 1, field, sizeof field, message, sizeof message) ==
              LOOMORA_ERR_INVALID_ITEM);
        CHECK(std::string(field) == "fit");

        field[0] = '\0';
        message[0] = '\0';
        const loomora_placement_input pin = in.input();
        CHECK(loomora_placement_validate(f.editor, &pin, field, sizeof field, message, sizeof message) ==
              LOOMORA_ERR_INVALID_ITEM);
        CHECK(std::string(field) == "fit");
    }
}

TEST_CASE("test_circular_fit_is_accepted_by_check", "[placement][fit]") {
    Fixture f;
    const Input in = density_input(f, "\"fit\":\"circular\"");
    char field[64];
    char message[256];
    field[0] = '\0';
    message[0] = '\0';
    CHECK(loomora_placement_check(f.editor, in.json.c_str(), 1, field, sizeof field, message, sizeof message) == 0);
    CHECK(message[0] == '\0');
}
