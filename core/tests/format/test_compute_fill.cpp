// The anchored rules of an image in compute.json (spec 014, ADR 0044, section H), through the
// PUBLIC C API only (loomora.h). The rules sit in the top-level anchored.<set> object, which names
// its image (ADR 0048): the placement, max_nails, the seed and the object of the placement. They
// never name the members that a String holds (frame, layout, strings, computed_name). A top-level
// compute_nails member is no longer a known member: it is kept as an unknown member, neither
// refused nor pruned. loomora_jobs_validate gives
// the normalized text, and a save with a reopen keeps it. The expectations are literals written
// here.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>

#include <rapidjson/document.h>

#include "../../include/loomora.h"
#include "../basic_project.hpp"
#include "../multi_project.hpp"

using basic_project::Bytes;

namespace {

// The placement and the compute of the String: the values of the valid String of test_jobs.cpp.
const char kPlacement[] = "\"placement\":{\"zoom\":120,\"pan\":{\"x\":0.05,\"y\":-0.02},"
                          "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0.8,\"height\":0.8}}";
const char kCompute[] =
    "\"compute\":{\"mode\":\"photo\",\"algorithm\":\"greedy\",\"fill_pattern\":\"none\","
    "\"max_length_m\":500,\"error_threshold_pct\":5,\"start_nail\":null,\"line_count\":3000,"
    "\"resolution\":\"standard\",\"engine\":\"auto\",\"strategy\":\"sequential\","
    "\"result_name\":\"Run 1\",\"seed\":42,\"compare_strategies\":false}";
const char kGeometry[] =
    "\"geometry\":{\"rotation\":90,\"flip_horizontal\":false,\"flip_vertical\":false}";
const char kAdjustments[] =
    "\"adjustments\":{\"brightness\":10,\"contrast\":0,\"gamma\":1,\"blur\":0,"
    "\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\"}";

// An edge fill and a motif fill. Both read the image, so both have their seed (ADR 0044).
// The rules also hold the spacing and the diameter of the nails (data-model.md, Anchored rules:
// required).
const char kEdgeFill[] =
    "{\"placement\":\"edge\",\"max_nails\":200,\"seed\":\"0123456789abcdef\",\"min_distance_mm\":5,"
    "\"nail_diameter_mm\":2,"
    "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}}";
const char kMotifFill[] =
    "{\"placement\":\"motif\",\"max_nails\":200,\"seed\":\"fedcba9876543210\",\"min_distance_mm\":"
    "5,"
    "\"nail_diameter_mm\":2,"
    "\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5}}}";

// The members of the String and of the layout that a fill must not hold (section H).
const char *const kForbiddenInFill[] = {"frame", "layout", "String", "computed_name", nullptr};

// The anchored set of compute.json for the rules `rules` (an object, as kEdgeFill) of `image`: the
// member image first, then the rules (ADR 0048 point 3).
std::string set_of(const std::string &rules, uint32_t image) {
    return "{\"image\":" + std::to_string(image) + "," + rules.substr(1);
}

int32_t collect(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *out = static_cast<Bytes *>(user);
    out->insert(out->end(), data, data + len);
    return 0;
}

// A project with one 2D frame that has no layout, one spool, one image of 64 x 64 px (the image of
// the String) and its anchored set 1 (ADR 0048 point 1).
struct Project {
    loomora_editor *e;
    uint32_t frame;
    uint32_t image;
    Project() : e(nullptr), frame(0), image(0) {
        REQUIRE(basic_project::create(&e) == 0);
        const std::string json = multi_project::rect_json("Bare", 500, 500);
        REQUIRE(loomora_editor_add_frame(e, json.c_str(), &frame) == 0);
        REQUIRE(basic_project::add_spools(e, 1) == 0);
        REQUIRE(basic_project::add_image(e, &image, 64) == 0);
        uint32_t set = 0;
        REQUIRE(loomora_editor_add_anchored(e, image, "{\"name\":\"Edge\"}", &set) == 0);
        REQUIRE(set == 1);
    }
    ~Project() { loomora_editor_close(e); }
    Project(const Project &) = delete;
    Project &operator=(const Project &) = delete;

    // compute.json with String 1 over the image of this project, on the frame with no layout, which
    // takes anchored set 1 of that image. `kind` is the image type ("photograph" or
    // "solid_shapes"), `anchored` the rules of set 1 (an object, see set_of) and `top` a text of
    // top-level members, each one ending with a comma, or empty.
    std::string compute(const char *kind, const std::string &anchored,
                        const std::string &top = std::string()) const {
        const std::string id = std::to_string(image);
        const std::string adjustments =
            "\"adjustments\":{\"brightness\":10,\"contrast\":-5,\"gamma\":1.5,\"blur\":2,"
            "\"threshold\":128,\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\","
            "\"type\":\"" +
            std::string(kind) + "\",\"mode\":\"gray\"}";
        const std::string string_text =
            "{\"name\":\"Portrait\",\"frame\":" + std::to_string(frame) + ",\"image\":" + id +
            ",\"anchored\":1," + kPlacement + ",\"spools\":[1]," + kCompute + "}";
        return "{\"version\":1," + top + "\"images\":{\"" + id + "\":{" + adjustments + "," +
               kGeometry + "}},\"anchored\":{\"1\":" + set_of(anchored, image) +
               "},\"next_anchored_id\":2,\"next_string_id\":2,\"strings\":{\"1\":" + string_text +
               "}}";
    }
};

// Validates `text` against the items of `p` and returns the normalized text. The call gives no
// error and no warning.
std::string validate(const Project &p, const std::string &text) {
    loomora_report *report = nullptr;
    const int64_t size = loomora_jobs_validate(text.c_str(), p.e, nullptr, 0, &report);
    REQUIRE(size >= 0);
    if (report != nullptr) {
        CHECK(loomora_report_error_count(report) == 0);
        CHECK(loomora_report_count(report) == 0);
        loomora_report_free(report);
    }
    std::string out(static_cast<std::size_t>(size), '\0');
    REQUIRE(loomora_jobs_validate(text.c_str(), p.e, reinterpret_cast<std::uint8_t *>(&out[0]),
                                  out.size(), nullptr) == size);
    return out;
}

void parse_into(const std::string &text, rapidjson::Document &d) {
    d.Parse(text.c_str());
    REQUIRE_FALSE(d.HasParseError());
}

// The rules of anchored set 1 of the parsed compute.json `d`.
const rapidjson::Value &fill_of(const rapidjson::Document &d) {
    REQUIRE(d.HasMember("anchored"));
    REQUIRE(d["anchored"].HasMember("1"));
    return d["anchored"]["1"];
}

std::set<std::string> member_names(const rapidjson::Value &object) {
    std::set<std::string> names;
    for (rapidjson::Value::ConstMemberIterator m = object.MemberBegin(); m != object.MemberEnd();
         ++m)
        names.insert(std::string(m->name.GetString(), m->name.GetStringLength()));
    return names;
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

TEST_CASE("compute.json: a String fill keeps its members", "[format][fill]") {
    Project p;
    const std::string normalized = validate(p, p.compute("photograph", kEdgeFill));
    rapidjson::Document d;
    parse_into(normalized, d);

    const rapidjson::Value &fill = fill_of(d);
    REQUIRE(fill.IsObject());
    REQUIRE(fill.HasMember("placement"));
    CHECK(std::string(fill["placement"].GetString()) == "edge");
    REQUIRE(fill.HasMember("max_nails"));
    CHECK(fill["max_nails"].GetInt() == 200);
    REQUIRE(fill.HasMember("seed"));
    CHECK(std::string(fill["seed"].GetString()) == "0123456789abcdef");
    REQUIRE(fill.HasMember("edge"));
    CHECK(std::string(fill["edge"]["detector"].GetString()) == "canny");
    CHECK(fill["edge"]["low_threshold"].GetInt() == 50);
    CHECK(fill["edge"]["high_threshold"].GetInt() == 150);

    // The fill names no member of the String or of the layout: those stay beside it.
    const std::set<std::string> names = member_names(fill);
    for (std::size_t i = 0; kForbiddenInFill[i] != nullptr; ++i) {
        INFO("member " << kForbiddenInFill[i]);
        CHECK(names.count(kForbiddenInFill[i]) == 0);
    }
}

TEST_CASE("compute.json: a motif fill keeps its motif object", "[format][fill]") {
    Project p;
    const std::string normalized = validate(p, p.compute("solid_shapes", kMotifFill));
    rapidjson::Document d;
    parse_into(normalized, d);

    const rapidjson::Value &fill = fill_of(d);
    REQUIRE(fill.HasMember("placement"));
    CHECK(std::string(fill["placement"].GetString()) == "motif");
    REQUIRE(fill.HasMember("motif"));
    REQUIRE(fill["motif"].IsObject());
    CHECK(std::string(fill["motif"]["pattern"].GetString()) == "hatching");
    CHECK(fill["motif"]["hatching"]["angle_deg"].GetInt() == 45);
    CHECK(fill["motif"]["hatching"]["step_mm"].GetInt() == 5);
}

TEST_CASE("compute.json: a String fill is stored and read back unchanged", "[format][fill]") {
    Project p;
    const std::string normalized = validate(p, p.compute("photograph", kEdgeFill));
    REQUIRE(loomora_editor_set_compute(p.e,
                                       reinterpret_cast<const std::uint8_t *>(normalized.data()),
                                       normalized.size()) == 0);
    const Bytes stored = read_compute(save_bytes(p.e));
    const std::string text(stored.begin(), stored.end());
    CHECK(text == normalized);

    // The stored text validates again to the same normalized text: the fill survives a second pass.
    CHECK(validate(p, text) == normalized);
}

TEST_CASE("compute.json: a top-level compute_nails member is kept as an unknown member",
          "[format][fill]") {
    Project p;
    const std::string top =
        "\"compute_nails\":{\"frame\":" + std::to_string(p.frame) +
        ",\"placement\":\"outline\",\"computed_name\":\"Nails\",\"max_nails\":200,"
        "\"seed\":\"0123456789abcdef\"},";
    const std::string normalized = validate(p, p.compute("photograph", kEdgeFill, top));
    rapidjson::Document d;
    parse_into(normalized, d);

    REQUIRE(d.HasMember("compute_nails"));
    REQUIRE(d["compute_nails"].HasMember("placement"));
    CHECK(std::string(d["compute_nails"]["placement"].GetString()) == "outline");
    CHECK(d["compute_nails"]["max_nails"].GetInt() == 200);
    // The fill of the String is kept beside the unknown member.
    CHECK(std::string(fill_of(d)["placement"].GetString()) == "edge");
}
