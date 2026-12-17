// A spool added without an "opacity" member takes the default opacity 0.1 (spool.hpp, ADR 0040), the value a new spool
// gets on the Spools page. Public C API only: the spool is read back from the saved file with loomora_project_item_json.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

#include "../../include/loomora.h"
#include "../path/fixtures/reference_project.hpp"
#include "fs_test_util.hpp"

namespace {

namespace fx = path_reference;

// The item JSON of the spool `id` in the project that `editor` saves to `path` and that is opened again.
std::string saved_spool_json(loomora_editor *editor, const std::string &path, uint32_t id) {
    REQUIRE(fx::save_project(editor, path.c_str()) == 0);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, &project, &report);
    loomora_report_free(report);
    REQUIRE(rc == 0);
    REQUIRE(project != nullptr);

    const int64_t n = loomora_project_item_json(project, LOOMORA_KIND_SPOOL, id, nullptr, 0);
    REQUIRE(n > 0);
    std::string json(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_project_item_json(project, LOOMORA_KIND_SPOOL, id, reinterpret_cast<std::uint8_t *>(&json[0]),
                                      json.size()) == n);
    loomora_project_close(project);
    return json;
}

} // namespace

TEST_CASE("spool: a spool added without an opacity is saved with opacity 0.1", "[format]") {
    fstest::ScratchDir dir("spool-default-opacity");
    loomora_editor *editor = nullptr;
    REQUIRE(loomora_editor_create(fx::project_random(), "Default opacity", fx::kCreatedAt, &editor) == 0);

    uint32_t id = 0;
    REQUIRE(loomora_editor_add_spool(editor, "{\"name\":\"New spool\",\"color\":\"#000000\",\"diameter_mm\":0.1}",
                                     &id) == 0);
    const std::string json = saved_spool_json(editor, dir.file("default-opacity.loomora"), id);
    loomora_editor_close(editor);

    CHECK(json.find("\"opacity\":0.1") != std::string::npos);
}

TEST_CASE("spool: an explicit opacity is kept, not replaced by the default", "[format]") {
    fstest::ScratchDir dir("spool-explicit-opacity");
    loomora_editor *editor = nullptr;
    REQUIRE(loomora_editor_create(fx::project_random(), "Explicit opacity", fx::kCreatedAt, &editor) == 0);

    uint32_t id = 0;
    REQUIRE(loomora_editor_add_spool(editor,
                                     "{\"name\":\"Opaque\",\"color\":\"#000000\",\"opacity\":1,\"diameter_mm\":0.1}",
                                     &id) == 0);
    const std::string json = saved_spool_json(editor, dir.file("explicit-opacity.loomora"), id);
    loomora_editor_close(editor);

    CHECK(json.find("\"opacity\":1") != std::string::npos);
}
