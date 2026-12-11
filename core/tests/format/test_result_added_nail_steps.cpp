// A vector run on a contour layout adds nails, and its steps name them by index (an added nail has no
// identifier, spec 010 data-model E-8). loomora_editor_add_result accepts a step that names a nail of the
// layout or an added nail of the same result, and refuses any other nail. Public C API only. Regression test
// for the refusal "step 0 uses nail 20, which is not in the layout" found by the compute-path-vector UI scenario
// (spec 011 T028).
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../basic_project.hpp"

using basic_project::Bytes;

namespace {

const char kFrameJson[] =
    "{\"name\":\"Square 50\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":500,\"height_mm\":500},"
    "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_mm\":500,"
    "\"height_mm\":500},\"polyline\":[[-250,-250],[250,-250],[250,250],[-250,250]]},\"exclusions\":[],"
    "\"surface\":\"plane\"}";

// The layout nails have the identifiers 0 to 3, so the first added nail has the index 4.
const char kAddedNailsOne[] = "\"added_nails\":[{\"index\":4,\"x_um\":12000,\"y_um\":4000}]";
const char kAddedNailsTwo[] = "\"added_nails\":[{\"index\":4,\"x_um\":12000,\"y_um\":4000},"
                              "{\"index\":5,\"x_um\":14000,\"y_um\":6000}]";
const char kNoAddedNails[] = "\"added_nails\":[]";

struct Editor {
    loomora_editor *e;
    uint32_t frame;
    uint32_t layout;
    Editor() : e(nullptr), frame(0), layout(0) {
        REQUIRE(basic_project::create(&e, "Added nails") == 0);
        REQUIRE(loomora_editor_add_frame(e, kFrameJson, &frame) == 0);
        std::vector<loomora_nail> nails(4);
        for (std::uint32_t i = 0; i < 4; ++i) {
            loomora_nail n = loomora_nail();
            n.id = i;
            n.kind = 1;
            n.x = (i == 0 || i == 3) ? -100 : 100;
            n.y = (i < 2) ? -100 : 100;
            n.diameter = 2;
            nails[i] = n;
        }
        REQUIRE(loomora_editor_add_layout(e, frame, "{\"name\":\"Contour\"}", &nails[0], nails.size(),
                                          &layout) == 0);
        uint32_t image = 0;
        REQUIRE(basic_project::add_image(e, &image) == 0);
        REQUIRE(basic_project::add_spools(e, 1) == 0);
    }
    ~Editor() { loomora_editor_close(e); }

  private:
    Editor(const Editor &);
    Editor &operator=(const Editor &);
};

// A contour vector result with the members `added`, and one segment step per entry of `nails`.
int32_t add_result_with_steps(Editor &ed, const char *added, const std::vector<std::uint32_t> &nails,
                              uint32_t *id) {
    const std::string json =
        "{\"name\":\"Contour run\",\"created_at\":\"2026-11-17T09:30:00Z\",\"frame\":" +
        basic_project::num(ed.frame) + ",\"layout\":" + basic_project::num(ed.layout) +
        ",\"images\":[{\"image\":1}],\"spools\":[{\"spool\":1,\"length_mm\":1000}]," + added +
        ",\"added_strings\":1,\"duplicated_strings\":0,\"left_out_strings\":0}";
    std::vector<loomora_step> steps(nails.size());
    for (std::size_t i = 0; i < nails.size(); ++i) {
        std::memset(&steps[i], 0, sizeof(loomora_step));
        steps[i].nail = nails[i];
    }
    const Bytes thumb = basic_project::make_png(4, 4, 200);
    return loomora_editor_add_result(ed.e, json.c_str(), &steps[0], steps.size(), &thumb[0], thumb.size(),
                                     "{\"mode\":\"vector\"}", id);
}

std::vector<std::uint32_t> nails_of(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    std::vector<std::uint32_t> v;
    v.push_back(a);
    v.push_back(b);
    v.push_back(c);
    return v;
}

} // namespace

TEST_CASE("test_add_result_accepts_steps_on_added_nails", "[format][motif]") {
    Editor ed;
    uint32_t id = 0;
    CHECK(add_result_with_steps(ed, kAddedNailsOne, nails_of(0, 4, 2), &id) == 0);
    CHECK(id == 1);
}

TEST_CASE("test_add_result_accepts_steps_on_every_added_nail", "[format][motif]") {
    Editor ed;
    uint32_t id = 0;
    REQUIRE(add_result_with_steps(ed, kAddedNailsTwo, nails_of(5, 4, 3), &id) == 0);
    CHECK(id == 1);
}

TEST_CASE("test_add_result_refuses_a_nail_that_is_not_added", "[format][motif]") {
    Editor ed;
    uint32_t id = 0;
    SECTION("an index past the added nails") {
        CHECK(add_result_with_steps(ed, kAddedNailsOne, nails_of(0, 5, 2), &id) == LOOMORA_ERR_INVALID_ITEM);
    }
    SECTION("an index far from every nail") {
        CHECK(add_result_with_steps(ed, kAddedNailsTwo, nails_of(20, 4, 2), &id) == LOOMORA_ERR_INVALID_ITEM);
    }
    SECTION("an added index when the run added no nail") {
        CHECK(add_result_with_steps(ed, kNoAddedNails, nails_of(0, 4, 2), &id) == LOOMORA_ERR_INVALID_ITEM);
    }
    // A refused item changes nothing: the next result takes identifier 1.
    REQUIRE(add_result_with_steps(ed, kAddedNailsOne, nails_of(0, 4, 2), &id) == 0);
    CHECK(id == 1);
}

namespace {

int32_t collect_bytes(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *out = static_cast<Bytes *>(user);
    out->insert(out->end(), data, data + len);
    return 0;
}

} // namespace

TEST_CASE("test_open_accepts_steps_on_added_nails", "[format][motif]") {
    Editor ed;
    uint32_t id = 0;
    REQUIRE(add_result_with_steps(ed, kAddedNailsTwo, nails_of(0, 4, 5), &id) == 0);
    Bytes bytes;
    REQUIRE(loomora_editor_save_stream(ed.e, basic_project::kModifiedAt, 0, collect_bytes, &bytes, nullptr) == 0);

    loomora_project *p = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_memory(bytes.data(), bytes.size(), nullptr, nullptr, &p, &report) == 0);
    if (report != nullptr) {
        CHECK(loomora_report_error_count(report) == 0);
        loomora_report_free(report);
    }
    CHECK(loomora_result_step_count(p, 1) == 3);
    loomora_project_close(p);
}
