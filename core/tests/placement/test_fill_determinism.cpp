// Determinism of the image-dependent nails (spec 011, ADR 0044 point 3, ADR 0034): a density run
// through loomora_placement_run, the call the Nails page makes for an image-dependent fill. The
// same image, settings and seed give the same nails on two runs. An image whose pixels differ gives
// other nails, and a seed that differs gives other nails too. Tagged [placement][determinism].
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"

namespace {

// A project with one 2D frame and its layout, built through the public API.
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

// Frees a placement handle when it goes out of scope, also when a REQUIRE fails.
struct HandleGuard {
    loomora_placement *handle;

    explicit HandleGuard(loomora_placement *h) : handle(h) {}
    ~HandleGuard() { loomora_placement_free(handle); }

  private:
    HandleGuard(const HandleGuard &);
    HandleGuard &operator=(const HandleGuard &);
};

// The compute_nails block of a density run of the fixture: interior nails only, density 100 %, 100 nails at 2 mm,
// the seed given as its 16 hexadecimal digits.
std::string density_json(const Fixture &f, const std::string &seed) {
    return "{\"frame\":" + basic_project::num(f.frame) + ",\"layout\":" + basic_project::num(f.layout) +
           ",\"image\":7,\"placement\":\"density\","
           "\"targets\":{\"outer\":false,\"exclusions\":false,\"interior\":true},"
           "\"density\":{\"method\":\"blue_noise\",\"percent\":100},\"count\":100,\"seed\":\"" + seed +
           "\",\"computed_name\":\"Density run\",\"min_distance_mm\":2,\"nail_diameter_mm\":2}";
}

// The 200 mm square support of the run, centred on the origin, counter-clockwise.
std::vector<loomora_point> square_outline() {
    const double xs[4] = {-100.0, 100.0, 100.0, -100.0};
    const double ys[4] = {-100.0, -100.0, 100.0, 100.0};
    std::vector<loomora_point> outline;
    for (std::size_t i = 0; i < 4; ++i) {
        loomora_point p = {xs[i], ys[i]};
        outline.push_back(p);
    }
    return outline;
}

// A 64 by 64 image of the support, row 0 at the top. Its left half is black and its right half
// white when `dark_left` is true, and the other way round otherwise.
std::vector<uint8_t> halves(bool dark_left) {
    std::vector<uint8_t> gray(64 * 64);
    for (std::size_t row = 0; row < 64; ++row) {
        for (std::size_t column = 0; column < 64; ++column) {
            const bool left = column < 32;
            gray[row * 64 + column] = (left == dark_left) ? 0 : 255;
        }
    }
    return gray;
}

// The nails of one density run of the fixture on the image `gray` with `seed`: the run, then the
// read of its handle. The run must succeed and place more than 60 nails, so that the checks on the
// nails are not vacuous.
std::vector<loomora_nail> density_nails(const Fixture &f, const std::string &seed, const std::vector<uint8_t> &gray) {
    const std::string json = density_json(f, seed);
    const std::vector<loomora_point> outline = square_outline();
    loomora_placement_input in = loomora_placement_input();
    in.params_json = json.c_str();
    in.width_mm = 200.0;
    in.height_mm = 200.0;
    in.outline = &outline[0];
    in.outline_count = outline.size();
    in.gray = &gray[0];
    in.gray_width = 64;
    in.gray_height = 64;

    char field[128];
    field[0] = '\0';
    loomora_placement *handle = NULL;
    const int32_t rc = loomora_placement_run(f.editor, &in, NULL, NULL, &handle, field, sizeof field);
    REQUIRE(rc == 0);
    REQUIRE(handle != NULL);
    HandleGuard guard(handle);

    const int64_t count = loomora_placement_count(handle);
    REQUIRE(count > 60);
    std::vector<loomora_nail> nails(static_cast<std::size_t>(count));
    REQUIRE(loomora_placement_read(handle, &nails[0], nails.size()) == count);
    return nails;
}

} // namespace

TEST_CASE("a density run with the same image, settings and seed gives the same nails",
          "[placement][determinism]") {
    Fixture f;
    const std::vector<uint8_t> gray = halves(true);
    const std::vector<loomora_nail> first = density_nails(f, "0123456789abcdef", gray);
    const std::vector<loomora_nail> second = density_nails(f, "0123456789abcdef", gray);
    REQUIRE(second.size() == first.size());
    for (std::size_t i = 0; i < first.size(); ++i) {
        INFO("nail " << i);
        CHECK(second[i].id == first[i].id);
        CHECK(second[i].kind == first[i].kind);
        CHECK(second[i].x == first[i].x);
        CHECK(second[i].y == first[i].y);
    }
}

TEST_CASE("a density run gives nails on the dark half of an image whose pixels differ",
          "[placement][determinism]") {
    Fixture f;
    // At density 100 % the nails lie on the dark half only. The dark half is on the left for the
    // first image and on the right for the second, so the same settings give other nails once the
    // pixels differ.
    const std::vector<loomora_nail> left = density_nails(f, "0123456789abcdef", halves(true));
    const std::vector<loomora_nail> right = density_nails(f, "0123456789abcdef", halves(false));
    std::size_t negative_left = 0;
    std::size_t positive_left = 0;
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (left[i].x < 0.0)
            ++negative_left;
        else
            ++positive_left;
    }
    std::size_t negative_right = 0;
    std::size_t positive_right = 0;
    for (std::size_t i = 0; i < right.size(); ++i) {
        if (right[i].x < 0.0)
            ++negative_right;
        else
            ++positive_right;
    }
    CHECK(negative_left == left.size());
    CHECK(positive_left == 0u);
    CHECK(positive_right == right.size());
    CHECK(negative_right == 0u);
}

TEST_CASE("a density run with another seed gives other nails", "[placement][determinism]") {
    Fixture f;
    const std::vector<uint8_t> gray = halves(true);
    const std::vector<loomora_nail> first = density_nails(f, "0123456789abcdef", gray);
    const std::vector<loomora_nail> other = density_nails(f, "fedcba9876543210", gray);
    REQUIRE(other.size() == first.size());
    bool differs = false;
    for (std::size_t i = 0; i < first.size() && !differs; ++i)
        differs = first[i].x != other[i].x || first[i].y != other[i].y;
    CHECK(differs);
}
