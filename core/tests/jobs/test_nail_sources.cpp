// The nail sources of the project (spec 014, contracts/c-api.md section 3):
// loomora_jobs_nail_sources, through the public C API. A frame is fixed when it has a layout. An
// image is anchored when it has an anchored set (ADR 0048), and each set lists the Strings that use
// it. A String that uses an anchored set blocks its frame and that set. The last test calls
// jobs::anchored_rules_of_string directly, as no C function reads it yet. Tagged [string].
#include <catch2/catch.hpp>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../src/jobs/jobs.hpp"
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

// The anchored set `set` of the image `image` as its entry of the object anchored: an Edge set
// with its image, as the valid document of the jobs cases.
std::string anchored_set(const std::string &set, const std::string &image) {
    return "\"" + set + "\":{\"image\":" + image +
           ",\"placement\":\"edge\",\"max_nails\":200,\"seed\":\"0123456789abcdef\","
           "\"min_distance_mm\":5,\"nail_diameter_mm\":2,"
           "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}}";
}

// The compute.json text of a photograph `image`, with the members `sets` of the object anchored and
// the members `strings` of the object strings.
std::string compute_text(const std::string &image, const std::string &sets,
                         const std::string &strings) {
    return "{\"version\":1,\"images\":{\"" + image +
           "\":{\"adjustments\":{\"type\":\"photograph\"}}},\"anchored\":{" + sets +
           "},\"next_anchored_id\":10,\"next_string_id\":10,\"strings\":{" + strings + "}}";
}

// A String of compute.json keyed by the id `id`, on the frame `frame` and the image `image`, with
// the member `source` ("layout":<id> or "anchored":<set>). The nail sources read the references
// only: the String has no placement or compute.
std::string string_text(const std::string &id, const std::string &name, const std::string &frame,
                        const std::string &source, const std::string &image) {
    return "\"" + id + "\":{\"name\":\"" + name + "\",\"frame\":" + frame + "," + source +
           ",\"image\":" + image + "}";
}

// The entry of a String that the nail sources list in blocked_by.
std::string who(const std::string &id, const std::string &name) {
    return "{\"string\":" + id + ",\"name\":\"" + name + "\"}";
}

// Adds the anchored set items 1 .. count of the image `image` (ADR 0048 point 1), the sets that
// compute_text names. Set ids are allocated in order, so set k is the k-th item.
void add_sets(loomora_editor *e, std::uint32_t image, unsigned count) {
    for (unsigned i = 1; i <= count; ++i) {
        const std::string json = "{\"name\":\"Set " + std::to_string(i) + "\"}";
        std::uint32_t set = 0;
        REQUIRE(loomora_editor_add_anchored(e, image, json.c_str(), &set) == 0);
        REQUIRE(set == i);
    }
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
    CHECK(out.find("\"1\":{\"anchored\":false,\"blocked_by\":[],\"sets\":[]}") !=
          std::string::npos);
    CHECK(out.find("\"4\":{\"anchored\":false,\"blocked_by\":[],\"sets\":[]}") !=
          std::string::npos);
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

TEST_CASE("nail sources: a String with a layout on a fixed frame blocks nothing", "[string]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    add_sets(e, ids.image[0], 1);
    const std::string image = std::to_string(ids.image[0]);
    const std::string compute =
        compute_text(image, anchored_set("1", image),
                     string_text("1", "Portrait", std::to_string(ids.frame_a),
                                 "\"layout\":" + std::to_string(ids.layout_a1), image));
    const std::string out = sources_of(e, compute);
    CHECK(out.find("\"" + std::to_string(ids.frame_a) + "\":{\"fixed\":true,\"blocked_by\":[]}") !=
          std::string::npos);
    CHECK(out.find(
              "\"" + image +
              "\":{\"anchored\":true,\"blocked_by\":[],\"sets\":[{\"id\":1,\"blocked_by\":[]}]}") !=
          std::string::npos);
    loomora_editor_close(e);
}

TEST_CASE("nail sources: a String that uses an anchored set blocks its frame and that set",
          "[string]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    uint32_t bare = 0;
    const std::string frame = multi_project::rect_json("Bare", 500, 500);
    REQUIRE(loomora_editor_add_frame(e, frame.c_str(), &bare) == 0);
    add_sets(e, ids.image[0], 1);
    const std::string image = std::to_string(ids.image[0]);
    const std::string compute =
        compute_text(image, anchored_set("1", image),
                     string_text("1", "Bird", std::to_string(bare), "\"anchored\":1", image));
    const std::string out = sources_of(e, compute);
    // The frame has no layout, so the String blocks a new layout on it, and the set lists the
    // String.
    CHECK(out.find("\"" + std::to_string(bare) + "\":{\"fixed\":false,\"blocked_by\":[" +
                   who("1", "Bird") + "]}") != std::string::npos);
    CHECK(out.find("\"" + image + "\":{\"anchored\":true,\"blocked_by\":[" + who("1", "Bird") +
                   "],\"sets\":[{\"id\":1,\"blocked_by\":[" + who("1", "Bird") + "]}]}") !=
          std::string::npos);
    loomora_editor_close(e);
}

TEST_CASE("nail sources: an image with two sets lists both sets, each with its Strings",
          "[string]") {
    loomora_editor *e = nullptr;
    multi_project::Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    uint32_t bare = 0;
    const std::string frame = multi_project::rect_json("Bare", 500, 500);
    REQUIRE(loomora_editor_add_frame(e, frame.c_str(), &bare) == 0);
    add_sets(e, ids.image[0], 2);
    const std::string image = std::to_string(ids.image[0]);
    const std::string on_bare = std::to_string(bare);
    // Strings 1 and 3 use set 1, String 2 uses set 2.
    const std::string compute =
        compute_text(image, anchored_set("1", image) + "," + anchored_set("2", image),
                     string_text("1", "Portrait", on_bare, "\"anchored\":1", image) + "," +
                         string_text("2", "Bird", on_bare, "\"anchored\":2", image) + "," +
                         string_text("3", "Crop", on_bare, "\"anchored\":1", image));
    const std::string out = sources_of(e, compute);
    CHECK(out.find("\"" + on_bare + "\":{\"fixed\":false,\"blocked_by\":[" + who("1", "Portrait") +
                   "," + who("2", "Bird") + "," + who("3", "Crop") + "]}") != std::string::npos);
    CHECK(out.find("\"" + image + "\":{\"anchored\":true,\"blocked_by\":[" + who("1", "Portrait") +
                   "," + who("2", "Bird") + "," + who("3", "Crop") +
                   "],\"sets\":[{\"id\":1,\"blocked_by\":[" + who("1", "Portrait") + "," +
                   who("3", "Crop") + "]},{\"id\":2,\"blocked_by\":[" + who("2", "Bird") +
                   "]}]}") != std::string::npos);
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

TEST_CASE("anchored rules of a String: the rules of its chosen set, without the image",
          "[string]") {
    // String 5 chooses set 2. Set 1 is not returned, and the member image is left out.
    const std::string compute =
        "{\"version\":1,\"anchored\":{"
        "\"1\":{\"image\":1,\"placement\":\"edge\",\"max_nails\":200,\"seed\":\"0123456789abcdef\","
        "\"min_distance_mm\":5,\"nail_diameter_mm\":2,"
        "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}},"
        "\"2\":{\"image\":1,\"placement\":\"density\",\"max_nails\":300,\"seed\":"
        "\"fedcba9876543210\","
        "\"min_distance_mm\":4,\"nail_diameter_mm\":1,"
        "\"density\":{\"method\":\"blue_noise\",\"percent\":40}}},"
        "\"strings\":{\"5\":{\"name\":\"Portrait\",\"anchored\":2},"
        "\"6\":{\"name\":\"Bird\",\"layout\":3}}}";
    const std::string rules =
        loomora::jobs::anchored_rules_of_string(compute.data(), compute.size(), 5);
    CHECK(rules == "{\"placement\":\"density\",\"max_nails\":300,\"seed\":\"fedcba9876543210\","
                   "\"min_distance_mm\":4,\"nail_diameter_mm\":1,"
                   "\"density\":{\"method\":\"blue_noise\",\"percent\":40}}");
    // String 6 has a layout and no anchored set: no rules.
    CHECK(loomora::jobs::anchored_rules_of_string(compute.data(), compute.size(), 6).empty());
}
