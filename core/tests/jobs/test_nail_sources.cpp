// The nail sources of the project (spec 014, contracts/c-api.md section 3):
// loomora_jobs_nail_sources, through the public C API only. A frame is fixed when it has a layout;
// an image is anchored when it has anchored rules; a String that uses a fixed frame with an
// anchored image blocks both. Tagged [string].
#include <catch2/catch.hpp>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../multi_project.hpp"

namespace {

// The sources of the compute.json text `compute` over the editor `e`, as the core writes them.
std::string sources_of(const loomora_editor *e, const std::string &compute) {
    const int64_t n = loomora_jobs_nail_sources(compute.c_str(), e, nullptr, 0);
    REQUIRE(n > 0);
    std::string out(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_jobs_nail_sources(compute.c_str(), e, reinterpret_cast<std::uint8_t *>(&out[0]),
                                      out.size()) == n);
    return out;
}

// An anchored rule object of an image (Edge, as the valid document of the jobs cases).
const char kAnchored[] =
    "\"anchored\":{\"placement\":\"edge\",\"max_nails\":200,\"seed\":\"0123456789abcdef\","
    "\"min_distance_mm\":5,\"nail_diameter_mm\":2,"
    "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}}";

// A String of compute.json keyed by the id `id`, with the references given as text, and no placement or compute: the nail
// sources read the references only.
std::string string_text(const std::string &id, const std::string &name, const std::string &frame,
                        const std::string &layout, const std::string &image) {
    return "\"" + id + "\":{\"name\":\"" + name + "\",\"frame\":" + frame +
           (layout.empty() ? std::string() : ",\"layout\":" + layout) + ",\"image\":" + image + "}";
}

} // namespace

TEST_CASE("nail sources: every frame and image of the project is listed", "[string]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const std::string out = sources_of(e, "{\"version\":1}");
    CHECK(out.compare(0, 11, "{\"frames\":{") == 0);
    CHECK(out.find("\"1\":{\"fixed\":true,\"blocked_by\":[]}") != std::string::npos);
    CHECK(out.find("\"2\":{\"fixed\":true,\"blocked_by\":[]}") != std::string::npos);
    CHECK(out.find("\"3\":{\"fixed\":true,\"blocked_by\":[]}") !=
          std::string::npos); // the 3D frame has a layout
    CHECK(out.find(",\"images\":{") != std::string::npos);
    CHECK(out.find("\"1\":{\"anchored\":false,\"blocked_by\":[]}") != std::string::npos);
    CHECK(out.find("\"4\":{\"anchored\":false,\"blocked_by\":[]}") != std::string::npos);
    loomora_editor_close(e);
}

TEST_CASE("nail sources: a frame with no layout is not fixed", "[string]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    uint32_t bare = 0;
    const std::string frame = multi_project::rect_json("Bare", 500, 500);
    REQUIRE(loomora_editor_add_frame(e, frame.c_str(), &bare) == 0);
    const std::string out = sources_of(e, "{\"version\":1}");
    CHECK(out.find("\"" + std::to_string(bare) + "\":{\"fixed\":false,\"blocked_by\":[]}") !=
          std::string::npos);
    loomora_editor_close(e);
}

TEST_CASE("nail sources: a String with fixed nails and anchored rules blocks both", "[string]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    const std::string image = std::to_string(ids.image[0]);
    const std::string compute =
        "{\"version\":1,\"images\":{\"" + image + "\":{\"adjustments\":{\"type\":\"photograph\"}," +
        kAnchored + "}},\"next_string_id\":2,\"strings\":{" +
        string_text("1", "Portrait", std::to_string(ids.frame_a), std::to_string(ids.layout_a1), image) +
        "}}";
    const std::string out = sources_of(e, compute);
    const std::string who = "{\"string\":1,\"name\":\"Portrait\"}";
    CHECK(out.find("\"" + std::to_string(ids.frame_a) + "\":{\"fixed\":true,\"blocked_by\":[" +
                   who + "]}") != std::string::npos);
    CHECK(out.find("\"" + image + "\":{\"anchored\":true,\"blocked_by\":[" + who + "]}") !=
          std::string::npos);
    loomora_editor_close(e);
}

TEST_CASE("nail sources: an anchored String on a frame with no layout blocks that frame",
          "[string]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    uint32_t bare = 0;
    const std::string frame = multi_project::rect_json("Bare", 500, 500);
    REQUIRE(loomora_editor_add_frame(e, frame.c_str(), &bare) == 0);
    const std::string image = std::to_string(ids.image[0]);
    const std::string compute =
        "{\"version\":1,\"images\":{\"" + image + "\":{\"adjustments\":{\"type\":\"photograph\"}," +
        kAnchored + "}},\"next_string_id\":3,\"strings\":{" +
        string_text("1", "Bird", std::to_string(bare), std::string(), image) + "}}";
    const std::string out = sources_of(e, compute);
    // The anchored image is no conflict on a frame without layout: the frame lists the String, and
    // no layout is named.
    CHECK(out.find("\"" + std::to_string(bare) +
                   "\":{\"fixed\":false,\"blocked_by\":[{\"string\":1,\"name\":\"Bird\"}]}") !=
          std::string::npos);
    CHECK(out.find("\"" + image + "\":{\"anchored\":true,\"blocked_by\":[]}") != std::string::npos);
    loomora_editor_close(e);
}

TEST_CASE("nail sources: text that is not a JSON object is refused", "[string]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const std::string bad[] = {"[", "not json", "[1,2]"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("text " << bad[i]);
        CHECK(loomora_jobs_nail_sources(bad[i].c_str(), e, nullptr, 0) == LOOMORA_ERR_INVALID_ITEM);
    }
    loomora_editor_close(e);
}

TEST_CASE("nail sources: a buffer that is too small gets the length and nothing is written",
          "[string]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const std::string compute = "{\"version\":1}";
    const int64_t n = loomora_jobs_nail_sources(compute.c_str(), e, nullptr, 0);
    REQUIRE(n > 1);
    std::vector<std::uint8_t> buf(static_cast<std::size_t>(n), 0xAA);
    CHECK(loomora_jobs_nail_sources(compute.c_str(), e, buf.data(),
                                    static_cast<std::size_t>(n) - 1) == n);
    CHECK(buf[0] == 0xAA);
    loomora_editor_close(e);
}
