// What a saved String result keeps in the .loomora file: its steps and the spool order of its
// selection (a multi-spool sequence), the nails of an anchored run, the layout of a fixed run, and
// the spool order of a String in compute.json. Each test saves the editor, reopens the bytes and
// reads the members back through the C API.

#include <catch2/catch.hpp>

#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "../../include/loomora.h"
#include "../basic_project.hpp"
#include "../multi_project.hpp"

using basic_project::Bytes;

namespace {

int32_t collect(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *out = static_cast<Bytes *>(user);
    out->insert(out->end(), data, data + len);
    return 0;
}

Bytes save_bytes(loomora_editor *e) {
    Bytes out;
    loomora_report *report = nullptr;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &out, &report) ==
            0);
    if (report != nullptr) {
        CHECK(loomora_report_count(report) == 0);
        loomora_report_free(report);
    }
    return out;
}

// Opens `bytes` with an empty report: the reader has nothing to say about what the writer wrote.
struct Opened {
    loomora_project *p;
    explicit Opened(const Bytes &bytes) : p(nullptr) {
        loomora_report *report = nullptr;
        REQUIRE(loomora_project_open_memory(bytes.data(), bytes.size(), nullptr, nullptr, &p,
                                            &report) == 0);
        REQUIRE(p != nullptr);
        if (report != nullptr) {
            CHECK(loomora_report_count(report) == 0);
            CHECK(loomora_report_error_count(report) == 0);
            loomora_report_free(report);
        }
    }
    ~Opened() { loomora_project_close(p); }

  private:
    Opened(const Opened &);
    Opened &operator=(const Opened &);
};

Bytes item_json(const loomora_project *p, int32_t kind, std::uint32_t id) {
    const std::int64_t n = loomora_project_item_json(p, kind, id, nullptr, 0);
    REQUIRE(n > 0);
    Bytes out(static_cast<std::size_t>(n));
    REQUIRE(loomora_project_item_json(p, kind, id, &out[0], out.size()) == n);
    return out;
}

void parse(const Bytes &b, rapidjson::Document &d) {
    d.Parse(reinterpret_cast<const char *>(b.data()), b.size());
    REQUIRE_FALSE(d.HasParseError());
}

// One step as the test expects it: the nail, the spool index, the rotation and the type (0 segment,
// 1 start, 2 end).
struct Expected {
    std::uint32_t nail;
    std::uint32_t spool_index;
    std::uint8_t rotation;
    std::uint8_t type;
};

// Nine steps over three spools: each spool starts once, ends once, and has one segment in between.
// The spool indexes are the positions of the spools in the result's selection.
const Expected kExpected[] = {
    {10, 0, 0, 1}, {20, 1, 1, 1}, {30, 2, 0, 1}, {40, 1, 1, 0}, {50, 0, 0, 0},
    {60, 2, 1, 0}, {70, 0, 0, 2}, {80, 1, 1, 2}, {90, 2, 0, 2},
};
const std::size_t kExpectedCount = sizeof(kExpected) / sizeof(kExpected[0]);

std::vector<loomora_step> steps_of(const Expected *list, std::size_t count) {
    std::vector<loomora_step> out(count);
    for (std::size_t i = 0; i < count; ++i) {
        out[i] = loomora_step();
        out[i].nail = list[i].nail;
        out[i].spool_index = list[i].spool_index;
        out[i].rotation = list[i].rotation;
        out[i].type = list[i].type;
    }
    return out;
}

// Checks that the result of `p` reads back the `count` steps of `list`, in order.
void check_steps_read_back(const loomora_project *p, std::uint32_t result, const Expected *list,
                           std::size_t count) {
    REQUIRE(loomora_result_step_count(p, result) == static_cast<int64_t>(count));
    std::vector<loomora_step> read(count);
    REQUIRE(loomora_result_read_steps(p, result, 0, read.size(), &read[0]) ==
            static_cast<int64_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        INFO("step " << i);
        CHECK(read[i].nail == list[i].nail);
        CHECK(read[i].spool_index == list[i].spool_index);
        CHECK(read[i].rotation == list[i].rotation);
        CHECK(read[i].type == list[i].type);
    }
}

// The spools member of a result.json: each spool with its length, in the order given.
std::string spools_member(const std::vector<std::uint32_t> &spools) {
    std::string out;
    for (std::size_t i = 0; i < spools.size(); ++i)
        out += std::string(i ? "," : "") + "{\"spool\":" + basic_project::num(spools[i]) +
               ",\"length_mm\":1000}";
    return out;
}

// A project with three spools (ids 1 to 3), a 2D frame with a layout of 200 nails and an image.
int32_t build_project(loomora_editor **out, uint32_t *frame, uint32_t *layout, uint32_t *image) {
    loomora_editor *e = nullptr;
    int32_t rc = basic_project::create(&e, "Result persist");
    if (rc == 0)
        rc = basic_project::add_spools(e, 3);
    if (rc == 0)
        rc = basic_project::add_frame_and_layout(e, frame, layout);
    if (rc == 0)
        rc = basic_project::add_image(e, image);
    if (rc != 0) {
        loomora_editor_close(e);
        e = nullptr;
    }
    *out = e;
    return rc;
}

} // namespace

TEST_CASE(
    "a multi-spool result keeps its steps and the order of its spools after a save and a reload",
    "[format][result-persist]") {
    loomora_editor *e = nullptr;
    uint32_t frame = 0, layout = 0, image = 0;
    REQUIRE(build_project(&e, &frame, &layout, &image) == 0);
    // The selection is 3, 1, 2: the spool indexes of the steps follow this order, not the spool
    // ids.
    const std::vector<std::uint32_t> selection = {3, 1, 2};
    const std::string json =
        "{\"name\":\"Three spools\",\"created_at\":\"" +
        std::string(basic_project::kResultCreatedAt) + "\",\"frame\":" + basic_project::num(frame) +
        ",\"layout\":" + basic_project::num(layout) + ",\"images\":[" +
        multi_project::one_image(image) + "],\"spools\":[" + spools_member(selection) + "]}";
    const std::vector<loomora_step> steps = steps_of(kExpected, kExpectedCount);
    const Bytes thumb = basic_project::make_png(4, 4, 200);
    uint32_t result = 0;
    REQUIRE(loomora_editor_add_result(e, json.c_str(), &steps[0], steps.size(), &thumb[0],
                                      thumb.size(), "{\"algorithm\":\"greedy\",\"seed\":1}",
                                      &result) == 0);
    const Bytes saved = save_bytes(e);
    loomora_editor_close(e);

    Opened o(saved);
    rapidjson::Document item;
    parse(item_json(o.p, LOOMORA_KIND_RESULT, result), item);
    REQUIRE(item["spools"].IsArray());
    REQUIRE(item["spools"].Size() == selection.size());
    for (rapidjson::SizeType i = 0; i < item["spools"].Size(); ++i) {
        INFO("spool " << i);
        CHECK(item["spools"][i]["spool"].GetUint() == selection[i]);
        CHECK(item["spools"][i]["length_mm"].GetDouble() == 1000.0);
    }
    CHECK(item["steps"].GetUint64() == kExpectedCount);
    check_steps_read_back(o.p, result, kExpected, kExpectedCount);
}

TEST_CASE("a result of a fixed nail set keeps its layout id after a save and a reload",
          "[format][result-persist]") {
    loomora_editor *e = nullptr;
    uint32_t frame = 0, layout = 0, image = 0;
    REQUIRE(build_project(&e, &frame, &layout, &image) == 0);
    const std::vector<std::uint32_t> selection = {1, 2, 3};
    const std::string json =
        "{\"name\":\"Fixed\",\"created_at\":\"" + std::string(basic_project::kResultCreatedAt) +
        "\",\"frame\":" + basic_project::num(frame) + ",\"layout\":" + basic_project::num(layout) +
        ",\"images\":[" + multi_project::one_image(image) + "],\"spools\":[" +
        spools_member(selection) + "]}";
    const std::vector<loomora_step> steps = steps_of(kExpected, kExpectedCount);
    const Bytes thumb = basic_project::make_png(4, 4, 200);
    uint32_t result = 0;
    REQUIRE(loomora_editor_add_result(e, json.c_str(), &steps[0], steps.size(), &thumb[0],
                                      thumb.size(), "{\"algorithm\":\"greedy\",\"seed\":1}",
                                      &result) == 0);
    const Bytes saved = save_bytes(e);
    loomora_editor_close(e);

    Opened o(saved);
    rapidjson::Document item;
    parse(item_json(o.p, LOOMORA_KIND_RESULT, result), item);
    REQUIRE(item.HasMember("layout"));
    CHECK(item["layout"].GetUint() == layout);
    CHECK_FALSE(item.HasMember("nails"));
    check_steps_read_back(o.p, result, kExpected, kExpectedCount);
    CHECK(loomora_result_nail_count(o.p, result) == 200);
}

TEST_CASE(
    "the nails of an anchored result keep their place, diameter and kind after a save and a reload",
    "[format][result-persist]") {
    loomora_editor *e = nullptr;
    uint32_t frame = 0, layout = 0, image = 0;
    REQUIRE(build_project(&e, &frame, &layout, &image) == 0);
    const std::vector<std::uint32_t> selection = {1, 2, 3};
    uint32_t result = 0;
    REQUIRE(multi_project::add_anchored_result(e, "Anchored", frame, image, selection, 12, 500,
                                               &result) == 0);
    const Bytes saved = save_bytes(e);
    loomora_editor_close(e);

    Opened o(saved);
    REQUIRE(loomora_result_nail_count(o.p, result) == 12);
    std::vector<loomora_nail> nails(12);
    REQUIRE(loomora_result_read_nails(o.p, result, 0, nails.size(), &nails[0]) == 12);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        // anchored_result_json places the nails on a circle of radius 60 mm, rounded to 1 mm.
        const double a = 6.283185307179586 * static_cast<double>(i) / 12.0;
        INFO("nail " << i);
        CHECK(nails[i].id == 500u + static_cast<uint32_t>(i));
        CHECK(nails[i].x == std::floor(60.0 * std::cos(a) + 0.5));
        CHECK(nails[i].y == std::floor(60.0 * std::sin(a) + 0.5));
        CHECK(nails[i].diameter == 2.0);
        CHECK(nails[i].kind == 1u); // boundary
    }
    rapidjson::Document item;
    parse(item_json(o.p, LOOMORA_KIND_RESULT, result), item);
    CHECK_FALSE(item.HasMember("layout"));
    REQUIRE(item["nails"].IsObject());
}

TEST_CASE("compute.json keeps the spool order of a String after a save and a reload",
          "[format][result-persist]") {
    loomora_editor *e = nullptr;
    uint32_t frame = 0, layout = 0, image = 0;
    REQUIRE(build_project(&e, &frame, &layout, &image) == 0);
    // The spools of the String in the order the owner chose: 3, 1, 2.
    std::string string_text = multi_project::string_member(1, "Portrait", frame, layout, image, 3);
    const std::string single = "\"spools\":[3]";
    const std::size_t at = string_text.find(single);
    REQUIRE(at != std::string::npos);
    string_text.replace(at, single.size(), "\"spools\":[3,1,2]");
    const std::string text =
        multi_project::compute_text(string_text, 2, multi_project::photo_image_member(image));
    REQUIRE(loomora_editor_set_compute(e, reinterpret_cast<const uint8_t *>(text.data()),
                                       text.size()) == 0);
    const Bytes saved = save_bytes(e);
    loomora_editor_close(e);

    Opened o(saved);
    const int64_t size = loomora_project_entry_size(o.p, "compute.json");
    REQUIRE(size > 0);
    Bytes compute(static_cast<std::size_t>(size));
    REQUIRE(loomora_project_read_entry(o.p, "compute.json", 0, &compute[0], compute.size()) ==
            size);
    rapidjson::Document d;
    parse(compute, d);
    REQUIRE(d["strings"]["1"]["spools"].IsArray());
    const rapidjson::Value &spools = d["strings"]["1"]["spools"];
    REQUIRE(spools.Size() == 3);
    CHECK(spools[0].GetUint() == 3u);
    CHECK(spools[1].GetUint() == 1u);
    CHECK(spools[2].GetUint() == 2u);
}

TEST_CASE("a result listing a spool with length 0 keeps the spool order after a save and a reload",
          "[format][result-persist]") {
    loomora_editor *e = nullptr;
    uint32_t frame = 0, layout = 0, image = 0;
    REQUIRE(build_project(&e, &frame, &layout, &image) == 0);
    // Spool 1 draws nothing: it is listed with length 0, between the two spools that draw.
    const Expected only_two[] = {
        {10, 0, 0, 1}, {30, 2, 0, 1}, {50, 0, 1, 0}, {60, 2, 0, 0}, {70, 0, 0, 2}, {90, 2, 1, 2},
    };
    const std::size_t only_two_count = sizeof(only_two) / sizeof(only_two[0]);
    const std::string json =
        "{\"name\":\"Silent spool\",\"created_at\":\"" +
        std::string(basic_project::kResultCreatedAt) + "\",\"frame\":" + basic_project::num(frame) +
        ",\"layout\":" + basic_project::num(layout) + ",\"images\":[" +
        multi_project::one_image(image) +
        "],\"spools\":[{\"spool\":3,\"length_mm\":1000},{\"spool\":1,\"length_mm\":0},"
        "{\"spool\":2,\"length_mm\":1000}]}";
    const std::vector<loomora_step> steps = steps_of(only_two, only_two_count);
    const Bytes thumb = basic_project::make_png(4, 4, 200);
    uint32_t result = 0;
    REQUIRE(loomora_editor_add_result(e, json.c_str(), &steps[0], steps.size(), &thumb[0],
                                      thumb.size(), "{\"algorithm\":\"greedy\",\"seed\":1}",
                                      &result) == 0);
    const Bytes saved = save_bytes(e);
    loomora_editor_close(e);

    Opened o(saved);
    rapidjson::Document item;
    parse(item_json(o.p, LOOMORA_KIND_RESULT, result), item);
    REQUIRE(item["spools"].IsArray());
    REQUIRE(item["spools"].Size() == 3);
    CHECK(item["spools"][0]["spool"].GetUint() == 3u);
    CHECK(item["spools"][0]["length_mm"].GetDouble() == 1000.0);
    CHECK(item["spools"][1]["spool"].GetUint() == 1u);
    CHECK(item["spools"][1]["length_mm"].GetDouble() == 0.0);
    CHECK(item["spools"][2]["spool"].GetUint() == 2u);
    CHECK(item["spools"][2]["length_mm"].GetDouble() == 1000.0);
    check_steps_read_back(o.p, result, only_two, only_two_count);
}

TEST_CASE("a result spool with a negative or a non-numeric length is refused",
          "[format][result-persist]") {
    loomora_editor *e = nullptr;
    uint32_t frame = 0, layout = 0, image = 0;
    REQUIRE(build_project(&e, &frame, &layout, &image) == 0);
    const Expected one_spool[] = {{10, 0, 0, 1}, {20, 0, 0, 2}};
    const std::vector<loomora_step> steps = steps_of(one_spool, 2);
    const Bytes thumb = basic_project::make_png(4, 4, 200);
    const std::string head = "{\"name\":\"Bad length\",\"created_at\":\"" +
                             std::string(basic_project::kResultCreatedAt) +
                             "\",\"frame\":" + basic_project::num(frame) +
                             ",\"layout\":" + basic_project::num(layout) + ",\"images\":[" +
                             multi_project::one_image(image) + "],\"spools\":[";
    const char *const spools[] = {
        "{\"spool\":1,\"length_mm\":-1}",
        "{\"spool\":1,\"length_mm\":\"1000\"}",
    };
    for (std::size_t i = 0; i < sizeof(spools) / sizeof(spools[0]); ++i) {
        INFO("spools " << spools[i]);
        uint32_t result = 0;
        CHECK(loomora_editor_add_result(e, (head + spools[i] + "]}").c_str(), &steps[0],
                                        steps.size(), &thumb[0], thumb.size(), nullptr,
                                        &result) != 0);
    }
    const Bytes saved = save_bytes(e);
    loomora_editor_close(e);

    Opened o(saved);
    CHECK(loomora_project_count(o.p, LOOMORA_KIND_RESULT) == 0);
}
