// The grid_spacing_mm member of a layout entry of compute.json (spec 011, data-model.md, nailing
// area table): an optional number, greater than 0 and at most 100 (mm), absent meaning that no grid
// spacing is stored. It keeps the grid spacing of the nailing area set, so a reopened set keeps it.
// Tested through the public C API only: loomora_jobs_validate gives the normalised text, and a save
// with a reopen keeps the member. The expectations are literals written here.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "../../include/loomora.h"
#include "../basic_project.hpp"

using basic_project::Bytes;

namespace {

// A project with one 2D frame and its layout (the nailing area), built through the public API.
struct Project {
    loomora_editor *e;
    uint32_t frame;
    uint32_t layout;
    Project() : e(nullptr), frame(0), layout(0) {
        REQUIRE(basic_project::create(&e) == 0);
        REQUIRE(basic_project::add_frame_and_layout(e, &frame, &layout) == 0);
    }
    ~Project() { loomora_editor_close(e); }
    Project(const Project &) = delete;
    Project &operator=(const Project &) = delete;

    // compute.json holding the layout entry `entry` (a JSON object text) under the layout of this
    // project.
    std::string compute(const std::string &entry) const {
        return "{\"version\":1,\"layouts\":{\"" + std::to_string(layout) + "\":" + entry + "}}";
    }
};

// The required members of a layout entry.
const char kLayout[] = "\"min_distance_mm\":2,\"nail_diameter_mm\":2";

// One error of the report: its code (text field 1) and its message (text field 3), which starts
// with the path of the member refused.
struct Refusal {
    std::string code;
    std::string message;
};

// What loomora_jobs_validate gave back: the status (the length of the normalised text, or a
// negative code), the normalised text, and each error of the report.
struct Validation {
    int64_t status;
    std::string normalised;
    std::vector<Refusal> refusals;
};

std::string report_text(const loomora_report *r, std::size_t i, int32_t field) {
    const int64_t n = loomora_report_text(r, i, field, nullptr, 0);
    REQUIRE(n >= 0);
    std::string s(static_cast<std::size_t>(n), '\0');
    if (n > 0)
        REQUIRE(loomora_report_text(r, i, field, reinterpret_cast<std::uint8_t *>(&s[0]),
                                    s.size()) == n);
    return s;
}

Validation validate(const Project &p, const std::string &text) {
    Validation v;
    loomora_report *report = nullptr;
    v.status = loomora_jobs_validate(text.c_str(), p.e, nullptr, 0, &report);
    if (v.status >= 0) {
        std::string out(static_cast<std::size_t>(v.status), '\0');
        REQUIRE(loomora_jobs_validate(text.c_str(), p.e, reinterpret_cast<std::uint8_t *>(&out[0]),
                                      out.size(), nullptr) == v.status);
        v.normalised = out;
    }
    REQUIRE(report != nullptr);
    const int64_t count = loomora_report_count(report);
    for (int64_t i = 0; i < count; ++i) {
        int32_t severity = 0;
        int32_t kind = 0;
        uint32_t id = 0;
        REQUIRE(loomora_report_issue(report, static_cast<std::size_t>(i), &severity, &kind, &id) ==
                0);
        if (severity == 2) {
            Refusal r;
            r.code = report_text(report, static_cast<std::size_t>(i), 1);
            r.message = report_text(report, static_cast<std::size_t>(i), 3);
            v.refusals.push_back(r);
        }
    }
    loomora_report_free(report);
    return v;
}

// The refused member `path` of `v`: one error, with the code `code`, and a message that starts with
// the path of the member.
void check_refused(const Validation &v, const std::string &path, const std::string &code) {
    CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.refusals.size() == 1);
    CHECK(v.refusals[0].code == code);
    CHECK(v.refusals[0].message.rfind(path + ": ", 0) == 0);
}

// The layout entry of the layout `id` of the parsed compute.json `d`.
const rapidjson::Value &entry_of(const rapidjson::Document &d, uint32_t id) {
    const std::string key = std::to_string(id);
    REQUIRE(d.HasMember("layouts"));
    REQUIRE(d["layouts"].HasMember(key.c_str()));
    return d["layouts"][key.c_str()];
}

rapidjson::Document parse(const std::string &text) {
    rapidjson::Document d;
    d.Parse(text.c_str());
    REQUIRE_FALSE(d.HasParseError());
    return d;
}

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
    if (report != nullptr)
        loomora_report_free(report);
    return out;
}

// The compute.json entry of the saved file `file`.
Bytes read_compute(const Bytes &file) {
    loomora_project *p = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_memory(file.data(), file.size(), nullptr, nullptr, &p, &report) ==
            0);
    REQUIRE(p != nullptr);
    if (report != nullptr)
        loomora_report_free(report);
    const int64_t size = loomora_project_entry_size(p, "compute.json");
    REQUIRE(size >= 0);
    Bytes out(static_cast<std::size_t>(size));
    if (size > 0)
        REQUIRE(loomora_project_read_entry(p, "compute.json", 0, &out[0], out.size()) == size);
    loomora_project_close(p);
    return out;
}

} // namespace

TEST_CASE("layout grid spacing: 10, 2.5 and 100 are kept by validate", "[jobs][layout]") {
    Project p;
    const std::string values[] = {"10", "2.5", "100"};
    const double expected[] = {10.0, 2.5, 100.0};
    for (std::size_t i = 0; i < 3; ++i) {
        INFO("grid_spacing_mm " << values[i]);
        const Validation v = validate(
            p, p.compute(std::string("{") + kLayout + ",\"grid_spacing_mm\":" + values[i] + "}"));
        REQUIRE(v.status >= 0);
        CHECK(v.refusals.empty());
        const rapidjson::Document d = parse(v.normalised);
        const rapidjson::Value &entry = entry_of(d, p.layout);
        REQUIRE(entry.HasMember("grid_spacing_mm"));
        REQUIRE(entry["grid_spacing_mm"].IsNumber());
        CHECK(entry["grid_spacing_mm"].GetDouble() == expected[i]);
        // The normalised text validates to itself.
        CHECK(validate(p, v.normalised).normalised == v.normalised);
    }
}

TEST_CASE("layout grid spacing: absent adds no member", "[jobs][layout]") {
    Project p;
    const Validation v = validate(p, p.compute(std::string("{") + kLayout + "}"));
    REQUIRE(v.status >= 0);
    const rapidjson::Document d = parse(v.normalised);
    CHECK_FALSE(entry_of(d, p.layout).HasMember("grid_spacing_mm"));
}

TEST_CASE("layout grid spacing: 0, -1 and 101 are refused with the path of the member",
          "[jobs][layout]") {
    Project p;
    const std::string path = "layouts." + std::to_string(p.layout) + ".grid_spacing_mm";
    const std::string values[] = {"0", "-1", "101"};
    for (std::size_t i = 0; i < 3; ++i) {
        INFO("grid_spacing_mm " << values[i]);
        const Validation v = validate(
            p, p.compute(std::string("{") + kLayout + ",\"grid_spacing_mm\":" + values[i] + "}"));
        check_refused(v, path, "jobs.value");
        if (v.refusals.size() == 1)
            CHECK(v.refusals[0].message == path + ": must be greater than 0 and at most 100");
    }
}

TEST_CASE("layout grid spacing: NaN is refused by the JSON reader", "[jobs][layout]") {
    Project p;
    // The JSON reader refuses NaN before the member check runs, so its message names no member.
    const Validation v =
        validate(p, p.compute(std::string("{") + kLayout + ",\"grid_spacing_mm\":NaN}"));
    CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.refusals.size() == 1);
    CHECK(v.refusals[0].code == "num.not_finite");
    CHECK(v.refusals[0].message.rfind("NaN and Infinity are not allowed", 0) == 0);
}

TEST_CASE("layout grid spacing: a non-number is refused with the path of the member",
          "[jobs][layout]") {
    Project p;
    const std::string path = "layouts." + std::to_string(p.layout) + ".grid_spacing_mm";
    const std::string values[] = {"\"10\"", "true", "null", "[10]"};
    for (std::size_t i = 0; i < 4; ++i) {
        INFO("grid_spacing_mm " << values[i]);
        const Validation v = validate(
            p, p.compute(std::string("{") + kLayout + ",\"grid_spacing_mm\":" + values[i] + "}"));
        check_refused(v, path, "jobs.type");
    }
}

TEST_CASE("layout grid spacing: 10 and 2.5 survive a save and a reopen", "[jobs][layout]") {
    Project p;
    const std::string values[] = {"10", "2.5"};
    for (std::size_t i = 0; i < 2; ++i) {
        INFO("grid_spacing_mm " << values[i]);
        const Validation v = validate(
            p, p.compute(std::string("{") + kLayout + ",\"grid_spacing_mm\":" + values[i] + "}"));
        REQUIRE(v.status >= 0);
        REQUIRE(loomora_editor_set_compute(
                    p.e, reinterpret_cast<const std::uint8_t *>(v.normalised.data()),
                    v.normalised.size()) == 0);
        const Bytes stored = read_compute(save_bytes(p.e));
        const std::string text(stored.begin(), stored.end());
        CHECK(text == v.normalised);
    }
}
