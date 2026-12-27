// The library functions of loomora_project.h: loomora_format_version, loomora_format_limit,
// loomora_uuid4_from_random. Then a layout on a frame that a String uses, and the nails of a result
// (spec 014, contracts/c-api.md sections 4 and 5).
#include <catch2/catch.hpp>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../multi_project.hpp"

namespace {

using basic_project::Bytes;

int32_t collect(void *user, const uint8_t *data, size_t len) {
    Bytes *out = static_cast<Bytes *>(user);
    out->insert(out->end(), data, data + len);
    return 0;
}

// The archive the editor saves now.
Bytes save_memory(loomora_editor *e) {
    Bytes out;
    loomora_report *report = nullptr;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &out, &report) ==
            0);
    loomora_report_free(report);
    return out;
}

// A saved archive opened for reading. The bytes are kept with the object.
struct Opened {
    Bytes bytes;
    loomora_project *p;
    explicit Opened(const Bytes &b) : bytes(b), p(nullptr) {
        loomora_report *report = nullptr;
        REQUIRE(loomora_project_open_memory(bytes.data(), bytes.size(), nullptr, nullptr, &p,
                                            &report) == 0);
        loomora_report_free(report);
    }
    ~Opened() { loomora_project_close(p); }
    Opened(const Opened &) = delete;
    Opened &operator=(const Opened &) = delete;
};

int32_t set_compute(loomora_editor *e, const std::string &text) {
    return loomora_editor_set_compute(e, reinterpret_cast<const uint8_t *>(text.data()),
                                      text.size());
}

} // namespace

TEST_CASE("add_layout is allowed on a frame that an anchored String uses, before and after it is "
          "gone",
          "[format][c-api][dependents]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    // A frame with no layout, used by a String that names an anchored set of its image. A layout is
    // accepted on it: a String takes one nail source, and a fixed nail set does not block the frame.
    uint32_t frame = 0;
    REQUIRE(multi_project::add_frame_json(e, multi_project::rect_json("Empty", 300, 300), &frame) ==
            0);
    const std::string blocked = multi_project::compute_text(
        multi_project::string_member(1, "Anchored", frame, 0, ids.image[2], ids.spool[0], 3000, 1,
                                     1),
        2, multi_project::photo_image_member(ids.image[2]),
        multi_project::anchored_set_member(1, ids.image[2]), 2);
    REQUIRE(multi_project::add_anchored_set(e, ids.image[2], 1) == 0);
    REQUIRE(set_compute(e, blocked) == 0);

    const std::vector<loomora_nail> nails = multi_project::ring_2d(8, 40);
    uint32_t layout = 0;
    CHECK(loomora_editor_add_layout(e, frame, "{\"name\":\"Late\"}", &nails[0], nails.size(),
                                    &layout) == 0);
    CHECK(layout != 0);

    // The String is gone. The set stays, so compute.json keeps next_anchored_id (ADR 0048, point 4).
    REQUIRE(set_compute(e, multi_project::compute_text(std::string(), 2,
                                                       multi_project::photo_image_member(ids.image[2]),
                                                       multi_project::anchored_set_member(1, ids.image[2]),
                                                       2)) == 0);
    CHECK(loomora_editor_add_layout(e, frame, "{\"name\":\"Late\"}", &nails[0], nails.size(),
                                    &layout) == 0);
    CHECK(layout != 0);
    loomora_editor_close(e);
}

TEST_CASE("loomora_result_nail_count and loomora_result_read_nails read the stored nails of an "
          "anchored result and the "
          "layout nails of a layout result",
          "[format][c-api][result-nails]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    uint32_t anchored = 0;
    const std::vector<uint32_t> spools(ids.spool, ids.spool + 2);
    REQUIRE(multi_project::add_anchored_result(e, "Anchored", ids.frame_a, ids.image[2], spools, 6,
                                               100, &anchored) == 0);
    const Opened o(save_memory(e));
    loomora_editor_close(e);
    const loomora_project *p = o.p;

    // The layout result reads the nails of its layout.
    const int64_t layout_count = loomora_layout_nail_count(p, ids.layout_a1);
    REQUIRE(layout_count == static_cast<int64_t>(multi_project::kNails2D));
    CHECK(loomora_result_nail_count(p, ids.result_a1) == layout_count);
    std::vector<loomora_nail> layout(static_cast<std::size_t>(layout_count));
    REQUIRE(loomora_layout_read_nails(p, ids.layout_a1, 0, layout.size(), &layout[0]) ==
            layout_count);
    std::vector<loomora_nail> from_result(layout.size());
    REQUIRE(loomora_result_read_nails(p, ids.result_a1, 0, from_result.size(), &from_result[0]) ==
            layout_count);
    for (std::size_t i = 0; i < layout.size(); ++i) {
        INFO("nail " << i);
        CHECK(from_result[i].id == layout[i].id);
        CHECK(from_result[i].x == layout[i].x);
        CHECK(from_result[i].y == layout[i].y);
    }

    // The anchored result reads its own six nails, ids 100 to 105, and not the nails of a layout.
    CHECK(loomora_result_nail_count(p, anchored) == 6);
    std::vector<loomora_nail> stored(6);
    REQUIRE(loomora_result_read_nails(p, anchored, 0, stored.size(), &stored[0]) == 6);
    for (std::uint32_t i = 0; i < 6; ++i)
        CHECK(stored[i].id == 100 + i);
    loomora_nail part[3];
    REQUIRE(loomora_result_read_nails(p, anchored, 2, 3, part) == 3);
    CHECK(part[0].id == 102);
    CHECK(part[2].id == 104);
    CHECK(loomora_result_read_nails(p, anchored, 6, 3, part) == 0); // past the end

    CHECK(loomora_result_nail_count(p, 999) == LOOMORA_ERR_NOT_FOUND);
}

TEST_CASE("loomora_format_version reports 1.0 and returns 1", "[format][c-api]") {
    int32_t major = -1;
    int32_t minor = -1;
    REQUIRE(loomora_format_version(&major, &minor) == 1u);
    REQUIRE(major == 1);
    REQUIRE(minor == 0);
    // Either pointer may be null.
    REQUIRE(loomora_format_version(nullptr, nullptr) == 1u);
    major = -1;
    REQUIRE(loomora_format_version(&major, nullptr) == 1u);
    REQUIRE(major == 1);
}

TEST_CASE("loomora_format_limit gives the thresholds of the data model", "[format][c-api]") {
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_NAILS_PER_LAYOUT) == 100000u);
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_STEPS_PER_RESULT) == 5000000u);
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_TRIANGLES_PER_MESH) == 5000000u);
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_DECOMPRESSED_TOTAL) == 256u * 1024u * 1024u);
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_ITEMS_PER_KIND) == 1000u);
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_BOMB_RATIO) == 250u);
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_THUMB_MAX_SIDE) == 256u);
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_THUMB_MAX_BYTES) == 64u * 1024u);
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_JSON_DEPTH) == 64u);
    REQUIRE(loomora_format_limit(LOOMORA_LIMIT_ENTRY_NAME_LENGTH) == 512u);
}

TEST_CASE("loomora_format_limit gives 0 for an unknown selector", "[format][c-api]") {
    REQUIRE(loomora_format_limit(0) == 0u);
    REQUIRE(loomora_format_limit(-1) == 0u);
    REQUIRE(loomora_format_limit(1000) == 0u);
}

TEST_CASE("loomora_uuid4_from_random builds a lowercase canonical UUID v4", "[format][c-api]") {
    const std::uint8_t zeros[16] = {0};
    char out[37];
    std::memset(out, 'x', sizeof out);
    REQUIRE(loomora_uuid4_from_random(zeros, out) == 0);
    REQUIRE(std::strcmp(out, "00000000-0000-4000-8000-000000000000") == 0);

    const std::uint8_t ones[16] = {0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
                                   0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff};
    REQUIRE(loomora_uuid4_from_random(ones, out) == 0);
    REQUIRE(std::strcmp(out, "ffffffff-ffff-4fff-bfff-ffffffffffff") == 0);

    const std::uint8_t mixed[16] = {0x12, 0x34, 0x56, 0x78, 0x9a, 0xbc, 0xde, 0xf0,
                                    0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88};
    REQUIRE(loomora_uuid4_from_random(mixed, out) == 0);
    REQUIRE(std::strcmp(out, "12345678-9abc-4ef0-9122-334455667788") == 0);
    REQUIRE(std::strlen(out) == 36u);
}

TEST_CASE("loomora_uuid4_from_random rejects a null pointer", "[format][c-api]") {
    char out[37];
    const std::uint8_t zeros[16] = {0};
    REQUIRE(loomora_uuid4_from_random(nullptr, out) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_uuid4_from_random(zeros, nullptr) == LOOMORA_ERR_INVALID);
}
