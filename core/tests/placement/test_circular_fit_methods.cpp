// Circular fit on each placement that reads the picture (spec 012, FR-013, research R4, Q10): the pixels outside the
// ellipse inscribed in the picture count as no picture, so the density methods, the edge placement and the singular
// points of solid shapes place no nail outside that ellipse. Through loomora_placement_run on the public C API only.
// Tagged [placement][fit].
#include <catch2/catch.hpp>

#include <cstddef>
#include <cmath>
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

// One run: the params text, the outline and the picture, owned here because the input points into them.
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

// The outline of the support as the rectangle of its frame (4 corners).
std::vector<loomora_point> rectangle_outline() {
    std::vector<loomora_point> outline;
    loomora_point corner = loomora_point();
    corner.x = -kHalfWidthMm;
    corner.y = -kHalfHeightMm;
    outline.push_back(corner);
    corner.x = kHalfWidthMm;
    outline.push_back(corner);
    corner.y = kHalfHeightMm;
    outline.push_back(corner);
    corner.x = -kHalfWidthMm;
    outline.push_back(corner);
    return outline;
}

// The outline of the support as the ellipse inscribed in its frame, as 64 points. A placement on the outline then
// stays on the disc, so only the nails of the picture can lie outside it.
std::vector<loomora_point> ellipse_outline() {
    std::vector<loomora_point> outline;
    const double pi = 3.14159265358979323846;
    for (int k = 0; k < 64; ++k) {
        const double t = 2.0 * pi * k / 64.0;
        loomora_point p = loomora_point();
        p.x = kHalfWidthMm * std::cos(t);
        p.y = kHalfHeightMm * std::sin(t);
        outline.push_back(p);
    }
    return outline;
}

// The params of a run on the support of the fixture, with the member `placement_members` (each starting with a comma)
// after the common members, the outline of the support and the picture `gray`.
Input run_input(const Fixture &f, const std::string &placement_members, const std::vector<uint8_t> &gray,
                const std::vector<loomora_point> &outline) {
    Input in;
    in.json = "{\"frame\":" + basic_project::num(f.frame) + ",\"layout\":" + basic_project::num(f.layout) +
              ",\"image\":7,\"count\":100,\"seed\":\"0123456789abcdef\",\"computed_name\":\"Fresh name\","
              "\"min_distance_mm\":2,\"nail_diameter_mm\":2,\"fit\":\"circular\"" + placement_members + "}";
    in.outline = outline;
    in.gray = gray;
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

// Runs the input and returns its nails. The run must be accepted.
std::vector<loomora_nail> nails_of_run(const loomora_editor *e, const Input &in) {
    char field[64];
    field[0] = '\0';
    loomora_placement *handle = NULL;
    const loomora_placement_input pin = in.input();
    REQUIRE(loomora_placement_run(e, &pin, NULL, NULL, &handle, field, sizeof field) == 0);
    REQUIRE(handle != NULL);
    HandleGuard guard(handle);
    const int64_t n = loomora_placement_count(handle);
    REQUIRE(n >= 0);
    std::vector<loomora_nail> nails(static_cast<size_t>(n));
    if (n > 0)
        REQUIRE(loomora_placement_read(handle, &nails[0], nails.size()) == n);
    return nails;
}

// Whether (x, y) lies inside the ellipse inscribed in the support, grown by the slack.
bool inside_slackened_ellipse(double x, double y) {
    const double a = kHalfWidthMm + kSlackMm;
    const double b = kHalfHeightMm + kSlackMm;
    return (x * x) / (a * a) + (y * y) / (b * b) <= 1.0;
}

// The picture of stripes: columns of 4 pixels alternate dark and light, so every stripe border is an edge.
std::vector<uint8_t> stripes() {
    std::vector<uint8_t> gray(static_cast<size_t>(kRasterWidth) * kRasterHeight, 0);
    for (uint32_t y = 0; y < kRasterHeight; ++y)
        for (uint32_t x = 0; x < kRasterWidth; ++x)
            gray[static_cast<size_t>(y) * kRasterWidth + x] = ((x / 4) % 2 == 0) ? 0 : 255;
    return gray;
}

// A dark block over most of the picture on a white ground: its outline is the boundary of the crop.
std::vector<uint8_t> dark_block() {
    std::vector<uint8_t> gray(static_cast<size_t>(kRasterWidth) * kRasterHeight, 255);
    for (uint32_t y = 2; y < kRasterHeight - 2; ++y)
        for (uint32_t x = 2; x < kRasterWidth - 2; ++x)
            gray[static_cast<size_t>(y) * kRasterWidth + x] = 0;
    return gray;
}

} // namespace

TEST_CASE("test_circular_fit_masks_outside_ellipse_for_each_density_method", "[placement][fit]") {
    Fixture f;
    const char *methods[] = {"blue_noise", "voronoi_halftoning", "poisson_disk_sampling"};
    const std::vector<uint8_t> dark(static_cast<size_t>(kRasterWidth) * kRasterHeight, 0);
    for (size_t m = 0; m < sizeof methods / sizeof methods[0]; ++m) {
        INFO("method " << methods[m]);
        const std::string members = std::string(",\"placement\":\"density\",\"density\":{\"method\":\"") + methods[m] +
                                    "\",\"percent\":50}";
        const std::vector<loomora_nail> nails = nails_of_run(f.editor, run_input(f, members, dark, rectangle_outline()));
        REQUIRE(nails.size() > 0);
        for (size_t k = 0; k < nails.size(); ++k) {
            INFO("nail " << k << " at " << nails[k].x << ", " << nails[k].y);
            CHECK(inside_slackened_ellipse(nails[k].x, nails[k].y));
        }
    }
}

TEST_CASE("test_circular_fit_masks_outside_ellipse_for_edge_placement", "[placement][fit]") {
    Fixture f;
    const std::string members = ",\"placement\":\"edge\",\"picture_type\":\"photograph\","
                                "\"edge\":{\"detector\":\"canny\",\"low_threshold\":40,\"high_threshold\":80}";
    const std::vector<loomora_nail> nails = nails_of_run(f.editor, run_input(f, members, stripes(), ellipse_outline()));
    REQUIRE(nails.size() > 0);
    for (size_t k = 0; k < nails.size(); ++k) {
        INFO("nail " << k << " at " << nails[k].x << ", " << nails[k].y);
        CHECK(inside_slackened_ellipse(nails[k].x, nails[k].y));
    }
}

TEST_CASE("test_circular_fit_masks_outside_ellipse_for_solid_shape_points", "[placement][fit]") {
    Fixture f;
    const std::string members = ",\"placement\":\"edge\",\"picture_type\":\"solid_shapes\","
                                "\"edge\":{\"detector\":\"canny\",\"low_threshold\":40,\"high_threshold\":80}";
    const std::vector<loomora_nail> nails = nails_of_run(f.editor, run_input(f, members, dark_block(), ellipse_outline()));
    REQUIRE(nails.size() > 0);
    for (size_t k = 0; k < nails.size(); ++k) {
        INFO("nail " << k << " at " << nails[k].x << ", " << nails[k].y);
        CHECK(inside_slackened_ellipse(nails[k].x, nails[k].y));
    }
}
