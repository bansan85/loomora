// The export settings of the project (manifest.json "export"): every member is written by the
// editor, read back by the reader with the same values, refused when out of range or unknown, and a
// removed result leaves transfer.checked. The archive is saved to memory and opened with the
// reader, through the public C API (loomora_editor_set_export, loomora_editor_export_json,
// loomora_project_manifest).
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

// The manifest of the archive `e` saves, as the reader gives it back.
void reopened_manifest(loomora_editor *e, json::Document &doc) {
    const Bytes bytes = save_memory(e);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), nullptr, nullptr, &project,
                                        &report) == 0);
    if (report != nullptr)
        loomora_report_free(report);
    std::vector<char> text(1 << 20);
    const int64_t n =
        loomora_project_manifest(project, reinterpret_cast<std::uint8_t *>(&text[0]), text.size());
    loomora_project_close(project);
    REQUIRE(n > 0);
    json::parse_document(&text[0], static_cast<std::size_t>(n), doc, "manifest.json");
}

// The `export` object of a manifest; the caller checks it is present.
json::Fields export_of(const json::Document &manifest) {
    return json::Fields(manifest, "manifest.json", "").object("export");
}

void set_export(loomora_editor *e, const std::string &json) {
    REQUIRE(loomora_editor_set_export(e, json.c_str()) == 0);
}

// A project with two results (their identifiers in `first` and `second`).
int32_t project_with_results(loomora_editor *e, uint32_t *first, uint32_t *second) {
    uint32_t frame = 0, layout = 0, image = 0;
    int32_t rc = basic_project::add_spools(e, 3);
    if (rc == 0)
        rc = basic_project::add_frame_and_layout(e, &frame, &layout);
    if (rc == 0)
        rc = basic_project::add_image(e, &image);
    if (rc == 0)
        rc = basic_project::add_result(e, frame, layout, image, 3, 1, 30, first);
    if (rc == 0)
        rc = basic_project::add_result(e, frame, layout, image, 3, 1, 30, second);
    return rc;
}

// What parse_export_settings_json refuses in `text`: the message of the refusal, "" when it is
// accepted.
std::string parse_refusal(const std::string &text) {
    model::ExportSettings settings;
    try {
        parse_export_settings_json(text, settings);
    } catch (const FormatError &err) {
        return err.what();
    }
    return std::string();
}

} // namespace

TEST_CASE("the export member is absent until a setting is saved", "[format][editor][export]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    CHECK(loomora_editor_export_json(e, nullptr, 0) == 2);
    json::Document doc;
    reopened_manifest(e, doc);
    loomora_editor_close(e);
    CHECK_FALSE(doc.HasMember("export"));
}

TEST_CASE("export safety margin and feed rate are saved and read back",
          "[format][editor][export]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    set_export(e, "{\"safety_margin_percent\":12.5,\"feed_rate\":1500}");
    json::Document doc;
    reopened_manifest(e, doc);
    loomora_editor_close(e);
    REQUIRE(doc.HasMember("export"));
    const json::Fields x = export_of(doc);
    CHECK(x.number("safety_margin_percent") == 12.5);
    CHECK(x.number("feed_rate") == 1500);
    CHECK_FALSE(x.has("transfer"));
}

TEST_CASE("export transfer is saved and read back", "[format][editor][export]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t first = 0, second = 0;
    REQUIRE(project_with_results(e, &first, &second) == 0);
    set_export(e, "{\"transfer\":{\"profile\":\"light\",\"results\":\"selected\",\"checked\":[" +
                      std::to_string(second) + "]}}");
    json::Document doc;
    reopened_manifest(e, doc);
    loomora_editor_close(e);
    const json::Fields t = export_of(doc).object("transfer");
    CHECK(t.string("profile", 64) == "light");
    CHECK(t.string("results", 64) == "selected");
    const json::Value &checked = t.array("checked");
    REQUIRE(checked.Size() == 1);
    CHECK(checked[0].GetUint() == second);
}

TEST_CASE("export template is saved and read back", "[format][editor][export]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    set_export(
        e, "{\"template\":{\"paper\":\"A3\",\"output\":\"printer\",\"printer\":\"Office laser\","
           "\"margin_mm\":12.5,\"overlap_mm\":7}}");
    json::Document doc;
    reopened_manifest(e, doc);
    loomora_editor_close(e);
    const json::Fields t = export_of(doc).object("template");
    CHECK(t.string("paper", 8) == "A3");
    CHECK(t.string("output", 16) == "printer");
    CHECK(t.string("printer", 1024) == "Office laser");
    CHECK(t.number("margin_mm") == 12.5);
    CHECK(t.number("overlap_mm") == 7);
}

TEST_CASE("export nail file and nail plan are saved and read back", "[format][editor][export]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    set_export(e, "{\"nail_file\":{\"format\":\"gcode\",\"feed_rate\":1500},\"nail_plan\":{"
                  "\"paper\":\"A3\"}}");
    json::Document doc;
    reopened_manifest(e, doc);
    loomora_editor_close(e);
    const json::Fields f = export_of(doc);
    const json::Fields n = f.object("nail_file");
    CHECK(n.string("format", 16) == "gcode");
    CHECK(n.number("feed_rate") == 1500);
    CHECK(f.object("nail_plan").string("paper", 8) == "A3");
}

TEST_CASE("a member left out of a later setting is removed", "[format][editor][export]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    set_export(e, "{\"feed_rate\":10,\"nail_plan\":{\"paper\":\"A3\"}}");
    set_export(e, "{\"safety_margin_percent\":5}");
    json::Document doc;
    reopened_manifest(e, doc);
    loomora_editor_close(e);
    const json::Fields x = export_of(doc);
    CHECK(x.number("safety_margin_percent") == 5);
    CHECK_FALSE(x.has("feed_rate"));
    CHECK_FALSE(x.has("nail_plan"));
}

TEST_CASE("an export number out of range is refused and changes nothing",
          "[format][editor][export]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    CHECK(loomora_editor_set_export(e, "{\"safety_margin_percent\":101}") ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_set_export(e, "{\"feed_rate\":0}") == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_set_export(
              e, "{\"nail_file\":{\"format\":\"gcode\",\"feed_rate\":100001}}") ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_set_export(
              e, "{\"template\":{\"paper\":\"A4\",\"output\":\"pdf\",\"printer\":\"\","
                 "\"margin_mm\":51,\"overlap_mm\":5}}") == LOOMORA_ERR_INVALID_ITEM);
    // The core names the member in the message.
    model::ExportSettings settings;
    parse_export_settings_json(
        "{\"template\":{\"paper\":\"A4\",\"output\":\"pdf\",\"printer\":\"\","
        "\"margin_mm\":51,\"overlap_mm\":5}}",
        settings);
    try {
        e->editor.set_export(settings);
        FAIL("a margin above 50 mm must be refused");
    } catch (const FormatError &err) {
        CHECK(std::string(err.what()).find("export.template.margin_mm") != std::string::npos);
    }
    json::Document doc;
    reopened_manifest(e, doc);
    loomora_editor_close(e);
    CHECK_FALSE(doc.HasMember("export"));
}

TEST_CASE("an unknown enum token is refused and the message names the member",
          "[format][editor][export]") {
    CHECK(parse_refusal(
              "{\"template\":{\"paper\":\"A5\",\"output\":\"pdf\",\"printer\":\"\",\"margin_mm\":5,"
              "\"overlap_mm\":5}}")
              .find("export.template.paper") != std::string::npos);
    CHECK(parse_refusal("{\"nail_file\":{\"format\":\"stl\",\"feed_rate\":1000}}")
              .find("export.nail_file.format") != std::string::npos);
    CHECK(parse_refusal("{\"transfer\":{\"profile\":\"half\",\"results\":\"all\",\"checked\":[]}}")
              .find("export.transfer.profile") != std::string::npos);
    CHECK(parse_refusal("{\"transfer\":{\"profile\":\"full\",\"results\":\"some\",\"checked\":[]}}")
              .find("export.transfer.results") != std::string::npos);
    CHECK(parse_refusal("{\"nail_plan\":{\"paper\":\"Letter\"}}").find("export.nail_plan.paper") !=
          std::string::npos);
    CHECK(loomora_editor_set_export(nullptr, "{}") == LOOMORA_ERR_INVALID);
}

TEST_CASE("a checked list that is not an array is refused and names the member",
          "[format][editor][export]") {
    const std::string refusal = parse_refusal(
        "{\"transfer\":{\"profile\":\"full\",\"results\":\"all\",\"checked\":\"1\"}}");
    CHECK(refusal.find("export.transfer.checked") != std::string::npos);
    CHECK(parse_refusal("[]") != std::string());
}

TEST_CASE("checked results must be results of the project, each once", "[format][editor][export]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t first = 0, second = 0;
    REQUIRE(project_with_results(e, &first, &second) == 0);
    CHECK(loomora_editor_set_export(
              e, ("{\"transfer\":{\"profile\":\"full\",\"results\":\"selected\",\"checked\":[" +
                  std::to_string(first) + "," + std::to_string(first) + "]}}")
                     .c_str()) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_set_export(
              e, ("{\"transfer\":{\"profile\":\"full\",\"results\":\"selected\",\"checked\":[" +
                  std::to_string(second + 100) + "]}}")
                     .c_str()) == LOOMORA_ERR_INVALID_ITEM);
    loomora_editor_close(e);
}

TEST_CASE("removing a result removes its identifier from the checked results",
          "[format][editor][export]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t first = 0, second = 0;
    REQUIRE(project_with_results(e, &first, &second) == 0);
    set_export(e, "{\"transfer\":{\"profile\":\"full\",\"results\":\"selected\",\"checked\":[" +
                      std::to_string(first) + "," + std::to_string(second) + "]}}");
    REQUIRE(loomora_editor_remove_item(e, LOOMORA_KIND_RESULT, first, 0) == 0);
    json::Document doc;
    reopened_manifest(e, doc);
    loomora_editor_close(e);
    const json::Value &checked = export_of(doc).object("transfer").array("checked");
    REQUIRE(checked.Size() == 1);
    CHECK(checked[0].GetUint() == second);
}
