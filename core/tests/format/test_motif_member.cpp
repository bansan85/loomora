// T008, spec 010 (vector mode): the members that the vector mode adds to the .loomora format,
// written and read back through the PUBLIC C API only (loomora.h), modelled on
// core/tests/format/test_roundtrip.cpp. The members are the optional layout member `motif`
// (contracts/motif-layout.md section 1), the result members `added_nails`, `added_strings`,
// `duplicated_strings` and `left_out_strings` (data-model.md E-8 and E-9), stop reason 6
// `pattern_complete` (data-model.md E-10, stored in the settings of the result as the path job
// writes them) and the format version, which stays 1.0 (research R-17). The expectations are
// literals written here, not the writer's output. The refusal code `foreign_member` belongs to the
// motif parser (core/tests/placement/test_motif.cpp). The editor add call returns only
// LOOMORA_ERR_INVALID_ITEM, so this file checks that the refusal changes nothing. Written before
// the code (test first), not run yet.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "../../include/loomora.h"
#include "../basic_project.hpp"

using basic_project::Bytes;

namespace {

const char kFrameJson[] =
    "{\"name\":\"Square 50\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":500,\"height_mm\":500},"
    "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_mm\":500,"
    "\"height_mm\":500},\"polyline\":[[-250,-250],[250,-250],[250,250],[-250,250]]},\"exclusions\":"
    "[],"
    "\"surface\":\"plane\"}";

const char kHatchingMotif[] =
    "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":2.5}}";
const char kTriangulationMotif[] =
    "{\"pattern\":\"triangulation\",\"triangulation\":{\"spacing_mm\":10}}";
const char kHoneycombMotif[] = "{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{"
                               "\"shape\":\"honeycomb\",\"cell_size_mm\":10}}";

const char kNoAddedMembers[] =
    "\"added_nails\":[],\"added_strings\":0,\"duplicated_strings\":0,\"left_out_strings\":0";
const char kSettingsStop6[] =
    "{\"mode\":\"vector\",\"stop_reason\":\"pattern_complete\",\"line_count\":2}";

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

// Opens `bytes` and requires an empty report: the reader finds nothing to say about what the writer
// wrote.
struct Opened {
    loomora_project *p;
    explicit Opened(const Bytes &bytes) : p(nullptr) {
        loomora_report *report = nullptr;
        const int32_t rc =
            loomora_project_open_memory(bytes.data(), bytes.size(), nullptr, nullptr, &p, &report);
        REQUIRE(rc == 0);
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

Bytes read_all(const loomora_project *p, const char *entry) {
    const std::int64_t size = loomora_project_entry_size(p, entry);
    REQUIRE(size >= 0);
    Bytes out(static_cast<std::size_t>(size));
    if (size > 0)
        REQUIRE(loomora_project_read_entry(p, entry, 0, &out[0], out.size()) == size);
    return out;
}

void parse(const Bytes &b, rapidjson::Document &d) {
    d.Parse(reinterpret_cast<const char *>(b.data()), b.size());
    REQUIRE_FALSE(d.HasParseError());
}

void parse_text(const char *s, rapidjson::Document &d) {
    d.Parse(s);
    REQUIRE_FALSE(d.HasParseError());
}

Bytes item_json(const loomora_project *p, int32_t kind, std::uint32_t id) {
    const std::int64_t n = loomora_project_item_json(p, kind, id, nullptr, 0);
    REQUIRE(n > 0);
    Bytes out(static_cast<std::size_t>(n));
    REQUIRE(loomora_project_item_json(p, kind, id, &out[0], out.size()) == n);
    return out;
}

// Compares the item JSON read back with the expected literal (member by member, order ignored).
void check_item(const loomora_project *p, int32_t kind, std::uint32_t id, const char *expected) {
    rapidjson::Document got, want;
    parse(item_json(p, kind, id), got);
    parse_text(expected, want);
    INFO("kind " << kind << " id " << id << ": " << expected);
    CHECK(got == want);
}

void manifest_of(const loomora_project *p, rapidjson::Document &m) {
    const std::int64_t n = loomora_project_manifest(p, nullptr, 0);
    REQUIRE(n > 0);
    Bytes mb(static_cast<std::size_t>(n));
    REQUIRE(loomora_project_manifest(p, &mb[0], mb.size()) == n);
    parse(mb, m);
}

loomora_editor *new_editor() {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e, "Vector") == 0);
    return e;
}

uint32_t add_frame(loomora_editor *e) {
    uint32_t id = 0;
    REQUIRE(loomora_editor_add_frame(e, kFrameJson, &id) == 0);
    return id;
}

// Four nails, the same for every layout of this file: the format does not check where a motif puts
// them.
std::vector<loomora_nail> four_nails() {
    const double xs[4] = {-100, 100, 100, -100};
    const double ys[4] = {-100, -100, 100, 100};
    std::vector<loomora_nail> nails(4);
    for (std::uint32_t i = 0; i < 4; ++i) {
        loomora_nail n = loomora_nail();
        n.id = i;
        n.kind = 1;
        n.x = xs[i];
        n.y = ys[i];
        n.diameter = 2;
        nails[i] = n;
    }
    return nails;
}

// The JSON of a layout: its name, and its motif object when `motif` is not empty.
std::string layout_json(const std::string &name, const std::string &motif = std::string()) {
    std::string json = "{\"name\":\"" + name + "\"";
    if (!motif.empty())
        json += ",\"motif\":" + motif;
    return json + "}";
}

int32_t add_layout(loomora_editor *e, uint32_t frame, const std::string &json, uint32_t *id) {
    const std::vector<loomora_nail> nails = four_nails();
    return loomora_editor_add_layout(e, frame, json.c_str(), &nails[0], nails.size(), id);
}

// A vector result on `layout`, with the image 1, the spool 1 and two steps. `members` holds the
// JSON members of the result that the vector mode adds (may be empty), `settings` the settings
// object of the job (may be NULL).
int32_t add_vector_result(loomora_editor *e, uint32_t layout, const std::string &members,
                          const char *settings, uint32_t *id) {
    std::string json =
        "{\"name\":\"Vector run\",\"created_at\":\"2026-11-17T09:30:00Z\",\"frame\":1,\"layout\":" +
        basic_project::num(layout) +
        ",\"images\":[{\"image\":1}],\"spools\":[{\"spool\":1,\"length_mm\":1000}]";
    if (!members.empty())
        json += "," + members;
    json += "}";
    loomora_step steps[2];
    std::memset(steps, 0, sizeof steps);
    steps[0].nail = 0;
    steps[0].spool_index = 0;
    steps[0].rotation = 0;
    steps[0].type = 1;
    steps[1].nail = 1;
    steps[1].spool_index = 0;
    steps[1].rotation = 1;
    steps[1].type = 2;
    const Bytes thumb = basic_project::make_png(4, 4, 200);
    return loomora_editor_add_result(e, json.c_str(), steps, 2, &thumb[0], thumb.size(), settings,
                                     id);
}

} // namespace

TEST_CASE("test_layout_motif_round_trips", "[format][motif]") {
    loomora_editor *e = new_editor();
    const uint32_t frame = add_frame(e);
    uint32_t contour = 0, hatching = 0, triangulation = 0, honeycomb = 0;
    REQUIRE(add_layout(e, frame, layout_json("Contour"), &contour) == 0);
    REQUIRE(add_layout(e, frame, layout_json("Hatching 2.5", kHatchingMotif), &hatching) == 0);
    REQUIRE(add_layout(e, frame, layout_json("Triangulation", kTriangulationMotif),
                       &triangulation) == 0);
    REQUIRE(add_layout(e, frame, layout_json("Honeycomb", kHoneycombMotif), &honeycomb) == 0);
    const Bytes bytes = save_bytes(e);
    loomora_editor_close(e);
    Opened o(bytes);

    // A contour layout has no motif member: its absence means a contour layout.
    check_item(
        o.p, LOOMORA_KIND_LAYOUT, 1,
        "{\"id\":1,\"name\":\"Contour\",\"frame\":1,\"nail_count\":4,\"x_mm\":0,\"y_mm\":0}");
    check_item(
        o.p, LOOMORA_KIND_LAYOUT, 2,
        "{\"id\":2,\"name\":\"Hatching 2.5\",\"frame\":1,\"nail_count\":4,\"x_mm\":0,\"y_mm\":0,"
        "\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":2.5}}}");
    check_item(
        o.p, LOOMORA_KIND_LAYOUT, 3,
        "{\"id\":3,\"name\":\"Triangulation\",\"frame\":1,\"nail_count\":4,\"x_mm\":0,\"y_mm\":0,"
        "\"motif\":{\"pattern\":\"triangulation\",\"triangulation\":{\"spacing_mm\":10}}}");
    check_item(
        o.p, LOOMORA_KIND_LAYOUT, 4,
        "{\"id\":4,\"name\":\"Honeycomb\",\"frame\":1,\"nail_count\":4,\"x_mm\":0,\"y_mm\":0,"
        "\"motif\":{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{\"shape\":"
        "\"honeycomb\","
        "\"cell_size_mm\":10}}}");

    // The motif holds no coordinate: the nails stay the layout's own nails.
    CHECK(loomora_layout_nail_count(o.p, 2) == 4);
    CHECK(loomora_layout_nail_count(o.p, 4) == 4);
}

TEST_CASE("test_motif_rejects_unknown_member", "[format][motif]") {
    std::string refused;
    SECTION("a member of the motif object") {
        refused = "{\"pattern\":\"hatching\",\"colour\":\"red\","
                  "\"hatching\":{\"angle_deg\":45,\"step_mm\":2.5}}";
    }
    SECTION("a member of the parameter object") {
        refused = "{\"pattern\":\"hatching\","
                  "\"hatching\":{\"angle_deg\":45,\"step_mm\":2.5,\"phase_mm\":1}}";
    }
    SECTION("the parameter object of another pattern") {
        refused = "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":2.5},"
                  "\"triangulation\":{\"spacing_mm\":10}}";
    }

    loomora_editor *e = new_editor();
    const uint32_t frame = add_frame(e);
    uint32_t id = 0;
    CHECK(add_layout(e, frame, layout_json("Refused", refused), &id) == LOOMORA_ERR_INVALID_ITEM);
    // A refused item changes nothing: the next layout takes identifier 1.
    REQUIRE(add_layout(e, frame, layout_json("Accepted", kHatchingMotif), &id) == 0);
    CHECK(id == 1);
    const Bytes bytes = save_bytes(e);
    loomora_editor_close(e);
    Opened o(bytes);
    CHECK(loomora_project_count(o.p, LOOMORA_KIND_LAYOUT) == 1);
    check_item(
        o.p, LOOMORA_KIND_LAYOUT, 1,
        "{\"id\":1,\"name\":\"Accepted\",\"frame\":1,\"nail_count\":4,\"x_mm\":0,\"y_mm\":0,"
        "\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":2.5}}}");
}

TEST_CASE("test_result_added_nails_round_trip", "[format][motif]") {
    loomora_editor *e = new_editor();
    const uint32_t frame = add_frame(e);
    uint32_t contour = 0, hatching = 0, image = 0;
    REQUIRE(add_layout(e, frame, layout_json("Contour"), &contour) == 0);
    REQUIRE(add_layout(e, frame, layout_json("Hatching 2.5", kHatchingMotif), &hatching) == 0);
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(basic_project::add_spools(e, 1) == 0);

    // A run on a contour layout adds one nail, after the last index of the layout, and counts its
    // strings.
    uint32_t first = 0;
    REQUIRE(add_vector_result(
                e, contour,
                "\"added_nails\":[{\"index\":4,\"x_um\":12000,\"y_um\":4000}],\"added_strings\":3,"
                "\"duplicated_strings\":1,\"left_out_strings\":2",
                "{\"mode\":\"vector\"}", &first) == 0);
    // A run on a motif layout adds no nail: the list is empty and every count is 0.
    uint32_t second = 0;
    REQUIRE(add_vector_result(e, hatching, kNoAddedMembers, "{\"mode\":\"vector\"}", &second) == 0);

    const Bytes bytes = save_bytes(e);
    loomora_editor_close(e);
    Opened o(bytes);
    check_item(
        o.p, LOOMORA_KIND_RESULT, 1,
        "{\"id\":1,\"name\":\"Vector "
        "run\",\"created_at\":\"2026-11-17T09:30:00Z\",\"frame\":1,\"layout\":1,"
        "\"images\":[{\"image\":1}],\"spools\":[{\"spool\":1,\"length_mm\":1000}],\"steps\":2,"
        "\"levels\":false,\"thumbnail\":{\"entry\":\"results/1/thumb.png\"},"
        "\"settings\":{\"entry\":\"results/1/settings.json\"},"
        "\"added_nails\":[{\"index\":4,\"x_um\":12000,\"y_um\":4000}],\"added_strings\":3,"
        "\"duplicated_strings\":1,\"left_out_strings\":2}");
    check_item(
        o.p, LOOMORA_KIND_RESULT, 2,
        "{\"id\":2,\"name\":\"Vector "
        "run\",\"created_at\":\"2026-11-17T09:30:00Z\",\"frame\":1,\"layout\":2,"
        "\"images\":[{\"image\":1}],\"spools\":[{\"spool\":1,\"length_mm\":1000}],\"steps\":2,"
        "\"levels\":false,\"thumbnail\":{\"entry\":\"results/2/thumb.png\"},"
        "\"settings\":{\"entry\":\"results/2/"
        "settings.json\"},\"added_nails\":[],\"added_strings\":0,"
        "\"duplicated_strings\":0,\"left_out_strings\":0}");
    // The run never writes the layout: the contour keeps its four nails.
    CHECK(loomora_layout_nail_count(o.p, 1) == 4);
    CHECK(loomora_result_step_count(o.p, 1) == 2);
}

TEST_CASE("test_stop_reason_6_round_trips", "[format][motif]") {
    loomora_editor *e = new_editor();
    const uint32_t frame = add_frame(e);
    uint32_t hatching = 0, image = 0, result = 0;
    REQUIRE(add_layout(e, frame, layout_json("Hatching 2.5", kHatchingMotif), &hatching) == 0);
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(basic_project::add_spools(e, 1) == 0);
    REQUIRE(add_vector_result(e, hatching, kNoAddedMembers, kSettingsStop6, &result) == 0);

    const Bytes bytes = save_bytes(e);
    loomora_editor_close(e);
    Opened o(bytes);
    rapidjson::Document got, want;
    parse(read_all(o.p, "results/1/settings.json"), got);
    parse_text(kSettingsStop6, want);
    CHECK(got == want);
    REQUIRE(got.HasMember("stop_reason"));
    CHECK(std::string(got["stop_reason"].GetString()) == "pattern_complete");
}

TEST_CASE("test_format_stays_1_0", "[format][motif]") {
    int32_t major = -1;
    int32_t minor = -1;
    REQUIRE(loomora_format_version(&major, &minor) == 1u);
    CHECK(major == 1);
    CHECK(minor == 0);

    // A project that holds every new member is still written as format 1.0, with no required
    // feature.
    loomora_editor *e = new_editor();
    const uint32_t frame = add_frame(e);
    uint32_t contour = 0, hatching = 0, image = 0, result = 0;
    REQUIRE(add_layout(e, frame, layout_json("Contour"), &contour) == 0);
    REQUIRE(add_layout(e, frame, layout_json("Hatching 2.5", kHatchingMotif), &hatching) == 0);
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(basic_project::add_spools(e, 1) == 0);
    REQUIRE(add_vector_result(
                e, contour,
                "\"added_nails\":[{\"index\":4,\"x_um\":12000,\"y_um\":4000}],\"added_strings\":1,"
                "\"duplicated_strings\":0,\"left_out_strings\":0",
                "{\"mode\":\"vector\"}", &result) == 0);

    const Bytes bytes = save_bytes(e);
    loomora_editor_close(e);
    Opened o(bytes);
    rapidjson::Document m;
    manifest_of(o.p, m);
    CHECK(m["format"]["major"].GetInt() == 1);
    CHECK(m["format"]["minor"].GetInt() == 0);
    CHECK(m["required_features"].Size() == 0);
}
