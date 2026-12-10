// The fill of a composition in compute.json (spec 011, ADR 0044, section H of tasks.md), through the
// PUBLIC C API only (loomora.h). A composition keeps its fill in the member `fill`: the placement, the
// count, the seed and the object of the placement. The fill never names the members that the composition
// already holds (frame, layout, image, composition, computed_name). A top-level compute_nails member is no
// longer a known member: it is kept as an unknown member, neither refused nor pruned.
// loomora_jobs_validate gives the normalised text, and a save with a reopen keeps it. The expectations
// are literals written here. Written before the code (test first), not run yet.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>

#include <rapidjson/document.h>

#include "../../include/loomora.h"
#include "../basic_project.hpp"

using basic_project::Bytes;

namespace {

// The geometry and the adjustments of the composition: the values of the valid composition of
// test_jobs.cpp.
const char kGeometry[] =
    "\"geometry\":{\"rotation\":90,\"flip_horizontal\":false,\"flip_vertical\":false,"
    "\"zoom\":120,\"pan\":{\"x\":0.05,\"y\":-0.02},"
    "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":2.5,\"height\":2.5},"
    "\"fit\":\"circular\",\"centring\":\"subject\"}";
const char kAdjustments[] =
    "\"adjustments\":{\"brightness\":10,\"contrast\":0,\"gamma\":1,\"blur\":0,"
    "\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\"}";

// An edge fill and a motif fill. Both read the picture, so both have their seed (ADR 0044).
const char kEdgeFill[] =
    "{\"placement\":\"edge\",\"count\":200,\"seed\":\"0123456789abcdef\","
    "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}}";
const char kMotifFill[] =
    "{\"placement\":\"motif\",\"count\":200,\"seed\":\"fedcba9876543210\","
    "\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5}}}";

// The members of the composition and of the layout that a fill must not hold (section H).
const char *const kForbiddenInFill[] = {"frame", "layout", "image", "composition", "computed_name",
                                        nullptr};

int32_t collect(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *out = static_cast<Bytes *>(user);
    out->insert(out->end(), data, data + len);
    return 0;
}

// A project with one 2D frame, its layout and one picture of 8 x 8 px (the picture of the composition).
struct Project {
    loomora_editor *e;
    uint32_t frame;
    uint32_t layout;
    uint32_t image;
    Project() : e(nullptr), frame(0), layout(0), image(0) {
        REQUIRE(basic_project::create(&e) == 0);
        REQUIRE(basic_project::add_frame_and_layout(e, &frame, &layout) == 0);
        REQUIRE(basic_project::add_image(e, &image) == 0);
    }
    ~Project() { loomora_editor_close(e); }
    Project(const Project &) = delete;
    Project &operator=(const Project &) = delete;

    // compute.json with composition 1 over the picture of this project. `kind` is the picture kind
    // ("photograph" or "solid_shapes"), `fill` the fill of the composition and `top` a text of
    // top-level members, each one ending with a comma, or empty.
    std::string compute(const char *kind, const std::string &fill,
                        const std::string &top = std::string()) const {
        const std::string id = std::to_string(image);
        const std::string adjustments =
            "\"adjustments\":{\"brightness\":10,\"contrast\":-5,\"gamma\":1.5,\"blur\":2,"
            "\"threshold\":128,\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\","
            "\"type\":\"" +
            std::string(kind) + "\",\"mode\":\"gray\"}";
        const std::string composition =
            "{\"name\":\"Portrait\",\"frame\":" + std::to_string(frame) +
            ",\"layout\":" + std::to_string(layout) + ",\"image\":" + id + "," + kGeometry + "," +
            kAdjustments + ",\"fill\":" + fill + "}";
        return "{\"version\":1," + top + "\"images\":{\"" + id + "\":{" + adjustments +
               "}},\"next_composition_id\":2,\"compositions\":{\"1\":" + composition + "}}";
    }
};

// Validates `text` against the items of `p` and returns the normalised text. The call gives no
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

// The fill of composition 1 of the parsed compute.json `d`.
const rapidjson::Value &fill_of(const rapidjson::Document &d) {
    REQUIRE(d.HasMember("compositions"));
    REQUIRE(d["compositions"].HasMember("1"));
    REQUIRE(d["compositions"]["1"].HasMember("fill"));
    return d["compositions"]["1"]["fill"];
}

std::set<std::string> member_names(const rapidjson::Value &object) {
    std::set<std::string> names;
    for (rapidjson::Value::ConstMemberIterator m = object.MemberBegin();
         m != object.MemberEnd(); ++m)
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

TEST_CASE("compute.json: a composition fill keeps its members", "[format][fill]") {
    Project p;
    const std::string normalised = validate(p, p.compute("photograph", kEdgeFill));
    rapidjson::Document d;
    parse_into(normalised, d);

    const rapidjson::Value &fill = fill_of(d);
    REQUIRE(fill.IsObject());
    REQUIRE(fill.HasMember("placement"));
    CHECK(std::string(fill["placement"].GetString()) == "edge");
    REQUIRE(fill.HasMember("count"));
    CHECK(fill["count"].GetInt() == 200);
    REQUIRE(fill.HasMember("seed"));
    CHECK(std::string(fill["seed"].GetString()) == "0123456789abcdef");
    REQUIRE(fill.HasMember("edge"));
    CHECK(std::string(fill["edge"]["detector"].GetString()) == "canny");
    CHECK(fill["edge"]["low_threshold"].GetInt() == 50);
    CHECK(fill["edge"]["high_threshold"].GetInt() == 150);

    // The fill names no member of the composition or of the layout: those stay beside it.
    const std::set<std::string> names = member_names(fill);
    for (std::size_t i = 0; kForbiddenInFill[i] != nullptr; ++i) {
        INFO("member " << kForbiddenInFill[i]);
        CHECK(names.count(kForbiddenInFill[i]) == 0);
    }
}

TEST_CASE("compute.json: a motif fill keeps its motif object", "[format][fill]") {
    Project p;
    const std::string normalised = validate(p, p.compute("solid_shapes", kMotifFill));
    rapidjson::Document d;
    parse_into(normalised, d);

    const rapidjson::Value &fill = fill_of(d);
    REQUIRE(fill.HasMember("placement"));
    CHECK(std::string(fill["placement"].GetString()) == "motif");
    REQUIRE(fill.HasMember("motif"));
    REQUIRE(fill["motif"].IsObject());
    CHECK(std::string(fill["motif"]["pattern"].GetString()) == "hatching");
    CHECK(fill["motif"]["hatching"]["angle_deg"].GetInt() == 45);
    CHECK(fill["motif"]["hatching"]["step_mm"].GetInt() == 5);
}

TEST_CASE("compute.json: a composition fill is stored and read back unchanged", "[format][fill]") {
    Project p;
    const std::string normalised = validate(p, p.compute("photograph", kEdgeFill));
    REQUIRE(loomora_editor_set_compute(p.e,
                                       reinterpret_cast<const std::uint8_t *>(normalised.data()),
                                       normalised.size()) == 0);
    const Bytes stored = read_compute(save_bytes(p.e));
    const std::string text(stored.begin(), stored.end());
    CHECK(text == normalised);

    // The stored text validates again to the same normalised text: the fill survives a second pass.
    CHECK(validate(p, text) == normalised);
}

TEST_CASE("compute.json: a top-level compute_nails member is kept as an unknown member",
          "[format][fill]") {
    Project p;
    const std::string top =
        "\"compute_nails\":{\"frame\":" + std::to_string(p.frame) +
        ",\"layout\":" + std::to_string(p.layout) +
        ",\"placement\":\"outline\",\"computed_name\":\"Nails\",\"count\":200,"
        "\"seed\":\"0123456789abcdef\"},";
    const std::string normalised = validate(p, p.compute("photograph", kEdgeFill, top));
    rapidjson::Document d;
    parse_into(normalised, d);

    REQUIRE(d.HasMember("compute_nails"));
    REQUIRE(d["compute_nails"].HasMember("placement"));
    CHECK(std::string(d["compute_nails"]["placement"].GetString()) == "outline");
    CHECK(d["compute_nails"]["count"].GetInt() == 200);
    // The fill of the composition is kept beside the unknown member.
    CHECK(std::string(fill_of(d)["placement"].GetString()) == "edge");
}
