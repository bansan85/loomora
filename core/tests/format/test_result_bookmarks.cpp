// The workshop bookmarks of a result (result.json "bookmarks"): saved with the result, read back
// with the same steps, refused when a step is out of range or repeated, at most 256, and kept by a
// rename of the result. The archive is saved to memory and opened with the reader, through the
// public C API.
#include <catch2/catch.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../src/c_api_project_editor_handle.hpp"
#include "../../src/c_api_project_handles.hpp"
#include "../basic_project.hpp"
#include "format/item_json.hpp"
#include "format/json/json_in.hpp"
#include "format/report.hpp"

using namespace loomora::format;
using basic_project::Bytes;

namespace {

// The steps of the result: long enough for 256 bookmarks.
const std::uint32_t kSteps = 300;

int32_t collect(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *b = static_cast<Bytes *>(user);
    b->insert(b->end(), data, data + len);
    return 0;
}

Bytes save_memory(loomora_editor *e) {
    Bytes out;
    loomora_report *report = nullptr;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &out, &report) ==
            0);
    delete report; // allocated with new by the editor; the free function belongs to the reader side
    return out;
}

// The result JSON of `result` in the saved archive, as the reader gives it back.
void reopened_result(loomora_editor *e, uint32_t result, json::Document &doc) {
    const Bytes bytes = save_memory(e);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), nullptr, nullptr, &project,
                                        &report) == 0);
    if (report != nullptr)
        loomora_report_free(report);
    std::vector<char> text(1 << 20);
    const int64_t n =
        loomora_project_item_json(project, LOOMORA_KIND_RESULT, result,
                                  reinterpret_cast<std::uint8_t *>(&text[0]), text.size());
    loomora_project_close(project);
    REQUIRE(n > 0);
    json::parse_document(&text[0], static_cast<std::size_t>(n), doc, "result.json");
}

// A project with one result of kSteps steps. Returns the identifiers of its frame, layout, image
// and result.
void project_with_result(loomora_editor *e, uint32_t *frame, uint32_t *layout, uint32_t *image,
                         uint32_t *result) {
    REQUIRE(basic_project::add_spools(e, 3) == 0);
    REQUIRE(basic_project::add_frame_and_layout(e, frame, layout) == 0);
    REQUIRE(basic_project::add_image(e, image) == 0);
    REQUIRE(basic_project::add_result(e, *frame, *layout, *image, 3, 1, kSteps, result) == 0);
}

// The array text of bookmarks at the steps `steps`.
std::string bookmarks_text(const std::vector<unsigned> &steps) {
    std::string text = "[";
    for (std::size_t i = 0; i < steps.size(); ++i)
        text += (i == 0 ? "" : ",") + std::string("{\"step\":") + std::to_string(steps[i]) + "}";
    return text + "]";
}

// The steps of the `bookmarks` member of a result JSON, in their order.
std::vector<std::uint64_t> steps_of(const json::Document &result) {
    std::vector<std::uint64_t> steps;
    const json::Fields f(result, "result.json", "");
    if (!f.has("bookmarks"))
        return steps;
    const json::Value &list = f.array("bookmarks");
    for (rapidjson::SizeType i = 0; i < list.Size(); ++i)
        steps.push_back(json::Fields(list[i], "result.json", "bookmarks").u64("step"));
    return steps;
}

// What parse_bookmarks_json refuses in `text`: the message of the refusal, "" when it is accepted.
std::string parse_refusal(const std::string &text) {
    std::vector<model::Bookmark> bookmarks;
    try {
        parse_bookmarks_json(text, bookmarks);
    } catch (const FormatError &err) {
        return err.what();
    }
    return std::string();
}

} // namespace

TEST_CASE("result bookmarks are saved with the result and read back",
          "[format][editor][bookmarks]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t frame = 0, layout = 0, image = 0, result = 0;
    project_with_result(e, &frame, &layout, &image, &result);
    REQUIRE(loomora_editor_set_result_bookmarks(e, result,
                                                bookmarks_text({12, 1, kSteps}).c_str()) == 0);
    json::Document doc;
    reopened_result(e, result, doc);
    CHECK(steps_of(doc) == std::vector<std::uint64_t>({12, 1, kSteps}));
    CHECK(json::Fields(doc, "result.json", "").u64("steps") == kSteps);

    // An empty array removes them, and the member is then absent.
    REQUIRE(loomora_editor_set_result_bookmarks(e, result, "[]") == 0);
    reopened_result(e, result, doc);
    loomora_editor_close(e);
    CHECK(steps_of(doc).empty());
    CHECK_FALSE(doc.HasMember("bookmarks"));
}

TEST_CASE("a bookmark outside the steps, repeated, or for an unknown result is refused",
          "[format][editor][bookmarks]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t frame = 0, layout = 0, image = 0, result = 0;
    project_with_result(e, &frame, &layout, &image, &result);
    REQUIRE(loomora_editor_set_result_bookmarks(e, result, bookmarks_text({7}).c_str()) == 0);
    CHECK(loomora_editor_set_result_bookmarks(e, result, bookmarks_text({0}).c_str()) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_set_result_bookmarks(e, result, bookmarks_text({kSteps + 1}).c_str()) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_set_result_bookmarks(e, result, bookmarks_text({5, 5}).c_str()) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_set_result_bookmarks(e, 999, "[]") == LOOMORA_ERR_NOT_FOUND);
    CHECK(loomora_editor_set_result_bookmarks(nullptr, result, "[]") == LOOMORA_ERR_INVALID);
    // The refusal names the step and the result keeps the bookmark it had.
    try {
        e->editor.set_result_bookmarks(result, std::vector<model::Bookmark>(1, model::Bookmark()));
        FAIL("a step of 0 must be refused");
    } catch (const FormatError &err) {
        CHECK(std::string(err.what()).find("bookmarks[].step") != std::string::npos);
    }
    json::Document doc;
    reopened_result(e, result, doc);
    loomora_editor_close(e);
    CHECK(steps_of(doc) == std::vector<std::uint64_t>({7}));
}

TEST_CASE("256 bookmarks are accepted and 257 are refused", "[format][editor][bookmarks]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t frame = 0, layout = 0, image = 0, result = 0;
    project_with_result(e, &frame, &layout, &image, &result);
    std::vector<unsigned> steps;
    for (unsigned s = 1; s <= 256; ++s)
        steps.push_back(s);
    CHECK(loomora_editor_set_result_bookmarks(e, result, bookmarks_text(steps).c_str()) == 0);
    steps.push_back(257);
    CHECK(loomora_editor_set_result_bookmarks(e, result, bookmarks_text(steps).c_str()) ==
          LOOMORA_ERR_INVALID_ITEM);
    try {
        std::vector<model::Bookmark> many(257);
        for (std::size_t i = 0; i < many.size(); ++i)
            many[i].step = i + 1;
        e->editor.set_result_bookmarks(result, many);
        FAIL("257 bookmarks must be refused");
    } catch (const FormatError &err) {
        CHECK(std::string(err.what()).find("257 steps, at most 256") != std::string::npos);
    }
    json::Document doc;
    reopened_result(e, result, doc);
    loomora_editor_close(e);
    CHECK(steps_of(doc).size() == 256);
}

TEST_CASE("bookmarks that are not an array of objects are refused and name the member",
          "[format][editor][bookmarks]") {
    CHECK(parse_refusal("{\"step\":5}").find("bookmarks") != std::string::npos);
    CHECK(parse_refusal("[5]").find("bookmarks[0]") != std::string::npos);
    CHECK(parse_refusal("[{\"step\":\"5\"}]").find("bookmarks[0].step") != std::string::npos);
    CHECK(parse_refusal("[{\"step\":-1}]") != std::string());
    CHECK(parse_refusal("[{\"step\":5}]").empty());
}

TEST_CASE("renaming a result keeps its bookmarks", "[format][editor][bookmarks]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t frame = 0, layout = 0, image = 0, result = 0;
    project_with_result(e, &frame, &layout, &image, &result);
    REQUIRE(loomora_editor_set_result_bookmarks(e, result, bookmarks_text({5, 9}).c_str()) == 0);
    const std::string renamed =
        "{\"name\":\"Renamed\",\"created_at\":\"2026-11-17T09:30:00Z\",\"frame\":" +
        std::to_string(frame) + ",\"layout\":" + std::to_string(layout) +
        ",\"images\":[{\"image\":" + std::to_string(image) +
        "}],\"spools\":[{\"spool\":1,\"length_mm\":1000},{\"spool\":2,\"length_mm\":1010},"
        "{\"spool\":3,\"length_mm\":1020}]}";
    REQUIRE(loomora_editor_replace_item(e, LOOMORA_KIND_RESULT, result, renamed.c_str(), 0) == 0);
    json::Document doc;
    reopened_result(e, result, doc);
    loomora_editor_close(e);
    CHECK(json::Fields(doc, "result.json", "").string("name", 64) == "Renamed");
    CHECK(steps_of(doc) == std::vector<std::uint64_t>({5, 9}));
}
