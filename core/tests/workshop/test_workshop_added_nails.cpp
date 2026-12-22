// The workshop reads a result of a vector run on a contour layout: its steps name the nails the run added by
// index (spec 010 data-model E-8), and loomora_workshop_open takes the positions of those nails from the result.
// Public C API only. Regression test for the "a step names a nail that is not in the layout" refusal of the
// workshop on such a result (spec 011 T028).
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../basic_project.hpp"
#include "../multi_project.hpp"

namespace {

typedef std::vector<std::uint8_t> Bytes;

const char kFrameJson[] =
    "{\"name\":\"Square 50\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":500,\"height_mm\":500},"
    "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_mm\":500,"
    "\"height_mm\":500},\"polyline\":[[-250,-250],[250,-250],[250,250],[-250,250]]},\"exclusions\":[],"
    "\"surface\":\"plane\"}";

int32_t collect_bytes(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *b = static_cast<Bytes *>(user);
    b->insert(b->end(), data, data + len);
    return 0;
}

// A saved project: a contour layout of four nails (identifiers 0 to 3) and one vector result with the steps
// 0, 4, 2 where the nail 4 is an added nail at (12, 4) mm.
Bytes project_with_added_nail() {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e, "Added nails") == 0);
    uint32_t frame = 0, layout = 0, image = 0, result = 0;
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
    REQUIRE(loomora_editor_add_layout(e, frame, "{\"name\":\"Contour\"}", &nails[0], nails.size(), &layout) == 0);
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(basic_project::add_spools(e, 1) == 0);

    const std::string json =
        "{\"name\":\"Contour run\",\"created_at\":\"2026-11-17T09:30:00Z\",\"frame\":1,\"layout\":1,"
        "\"images\":[{\"image\":1}],\"spools\":[{\"spool\":1,\"length_mm\":1000}],"
        "\"added_nails\":[{\"index\":4,\"x_um\":12000,\"y_um\":4000}],\"added_strings\":1,"
        "\"duplicated_strings\":0,\"left_out_strings\":0}";
    loomora_step steps[3];
    std::memset(steps, 0, sizeof steps);
    steps[0].nail = 0;
    steps[1].nail = 4;
    steps[2].nail = 2;
    const Bytes thumb = basic_project::make_png(4, 4, 200);
    REQUIRE(loomora_editor_add_result(e, json.c_str(), steps, 3, &thumb[0], thumb.size(), "{\"mode\":\"vector\"}",
                                      &result) == 0);

    Bytes out;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect_bytes, &out, nullptr) == 0);
    loomora_editor_close(e);
    return out;
}

} // namespace

TEST_CASE("workshop.open: a result with added nails is described on every step", "[workshop]") {
    const Bytes bytes = project_with_added_nail();
    loomora_project *p = nullptr;
    REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), nullptr, nullptr, &p, nullptr) == 0);
    loomora_workshop *ws = nullptr;
    REQUIRE(loomora_workshop_open(p, 1, &ws) == 0);

    char line[256];
    for (uint64_t step = 1; step <= 3; ++step) {
        loomora_workshop_step out;
        std::memset(&out, 0, sizeof out);
        INFO("step " << step);
        CHECK(loomora_workshop_describe(ws, step, LOOMORA_WINDING_DIAL, &out, line, sizeof line) == 0);
    }
    loomora_workshop_step second;
    std::memset(&second, 0, sizeof second);
    REQUIRE(loomora_workshop_describe(ws, 2, LOOMORA_WINDING_DIAL, &second, line, sizeof line) == 0);
    CHECK(second.nail == 4);
    CHECK(second.next_nail == 2);

    loomora_workshop_close(ws);
    loomora_project_close(p);
}

TEST_CASE("workshop.open: an anchored result is described with its stored nails, and no layout",
          "[workshop][result-nails]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e, "Anchored") == 0);
    uint32_t frame = 0, image = 0, result = 0;
    REQUIRE(loomora_editor_add_frame(e, kFrameJson, &frame) == 0);
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(basic_project::add_spools(e, 1) == 0);
    // Four nails with the identifiers 40 to 43. The project holds no layout at all.
    REQUIRE(multi_project::add_anchored_result(e, "Anchored", frame, image,
                                               std::vector<std::uint32_t>(1, 1), 4, 40,
                                               &result) == 0);
    Bytes bytes;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect_bytes, &bytes,
                                       nullptr) == 0);
    loomora_editor_close(e);

    loomora_project *p = nullptr;
    REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), nullptr, nullptr, &p, nullptr) ==
            0);
    const int64_t count = loomora_result_step_count(p, result);
    REQUIRE(count == static_cast<int64_t>(multi_project::kSteps));
    std::vector<loomora_step> steps(static_cast<std::size_t>(count));
    REQUIRE(loomora_result_read_steps(p, result, 0, steps.size(), &steps[0]) == count);

    loomora_workshop *ws = nullptr;
    REQUIRE(loomora_workshop_open(p, result, &ws) == 0);
    char line[256];
    for (uint64_t step = 1; step <= steps.size(); ++step) {
        loomora_workshop_step out;
        std::memset(&out, 0, sizeof out);
        INFO("step " << step);
        REQUIRE(loomora_workshop_describe(ws, step, LOOMORA_WINDING_DIAL, &out, line,
                                          sizeof line) == 0);
        CHECK(out.nail == steps[static_cast<std::size_t>(step - 1)].nail);
        CHECK(out.nail >= 40u);
        CHECK(out.nail <= 43u);
    }
    loomora_workshop_close(ws);
    loomora_project_close(p);
}
