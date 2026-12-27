// The default lines and length of a String (spec 014, contracts/c-api.md section 7.1):
// loomora_jobs_string_defaults, through the public C API only. The maximum length is the length of
// the first spool, the lines are the spool length over the smaller side of the nail extent (fixed
// nails) or of the support outline (anchored nails). Tagged [string].
#include <catch2/catch.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../multi_project.hpp"

namespace {

// The defaults of the String object `string_json` over the editor `e`, as the core writes them.
std::string defaults_of(const loomora_editor *e, const std::string &string_json) {
    const int64_t n = loomora_jobs_string_defaults(string_json.c_str(), e, nullptr, 0);
    REQUIRE(n > 0);
    std::string out(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_jobs_string_defaults(string_json.c_str(), e,
                                         reinterpret_cast<std::uint8_t *>(&out[0]),
                                         out.size()) == n);
    return out;
}

} // namespace

TEST_CASE("string defaults: a String with no spool has no length and no line count", "[string]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    const std::string text = "{\"name\":\"A\",\"frame\":" + std::to_string(ids.frame_a) +
                             ",\"layout\":" + std::to_string(ids.layout_a1) +
                             ",\"image\":" + std::to_string(ids.image[0]) + "}";
    CHECK(defaults_of(e, text) == "{\"max_length_m\":null,\"line_count\":null}");
    loomora_editor_close(e);
}

TEST_CASE(
    "string defaults: the first spool gives the maximum length and a line count of at least 1",
    "[string]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    const std::string text = "{\"name\":\"A\",\"frame\":" + std::to_string(ids.frame_a) +
                             ",\"layout\":" + std::to_string(ids.layout_a1) +
                             ",\"image\":" + std::to_string(ids.image[0]) + ",\"spools\":[" +
                             std::to_string(ids.spool[0]) + "]}";
    const std::string out = defaults_of(e, text);
    CHECK(out.find("\"max_length_m\":null") == std::string::npos);
    CHECK(out.find("\"line_count\":null") == std::string::npos);
    CHECK(out.find("\"line_count\":0") == std::string::npos); // at least 1
    loomora_editor_close(e);
}

TEST_CASE("string defaults: an anchored String takes the support outline, which has no layout",
          "[string]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    uint32_t bare = 0;
    const std::string frame = multi_project::rect_json("Bare", 500, 500);
    REQUIRE(loomora_editor_add_frame(e, frame.c_str(), &bare) == 0);
    const std::string text = "{\"name\":\"B\",\"frame\":" + std::to_string(bare) +
                             ",\"anchored\":1,\"image\":" + std::to_string(ids.image[0]) +
                             ",\"spools\":[" + std::to_string(ids.spool[0]) + "]}";
    const std::string out = defaults_of(e, text);
    CHECK(out.find("\"max_length_m\":null") == std::string::npos);
    CHECK(out.find("\"line_count\":null") == std::string::npos);
    loomora_editor_close(e);
}

TEST_CASE("string defaults: a missing support or layout gives no line count", "[string]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    const std::string text =
        "{\"name\":\"C\",\"frame\":4000,\"image\":" + std::to_string(ids.image[0]) +
        ",\"spools\":[" + std::to_string(ids.spool[0]) + "]}";
    const std::string out = defaults_of(e, text);
    CHECK(out.find("\"line_count\":null") != std::string::npos);
    loomora_editor_close(e);
}

TEST_CASE("string defaults: text that is not a JSON object is refused", "[string]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const std::string bad[] = {"[]", "1", "not json"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("text " << bad[i]);
        CHECK(loomora_jobs_string_defaults(bad[i].c_str(), e, nullptr, 0) ==
              LOOMORA_ERR_INVALID_ITEM);
    }
    loomora_editor_close(e);
}

TEST_CASE("string defaults: a buffer that is too small gets the length and nothing is written",
          "[string]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const std::string text = "{\"name\":\"A\"}";
    const int64_t n = loomora_jobs_string_defaults(text.c_str(), e, nullptr, 0);
    REQUIRE(n > 1);
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(n), 0xAA);
    CHECK(loomora_jobs_string_defaults(text.c_str(), e, buf.data(),
                                       static_cast<std::size_t>(n) - 1) == n);
    CHECK(buf[0] == 0xAA);
    loomora_editor_close(e);
}
