// Outline placement round trip (spec 005, T031; SC-009, FR-003; contracts/c-api-placement.md; data-model.md
// sections 1, 2 and 5). The nails of loomora_placement_run become a new layout through the editor, the
// compute_nails block and the layout parameters are stored in compute.json, and the project is saved and
// reopened. What reads back is identical to what was computed: the layout, its nails and the parameters
// (count, seed, min_distance_mm, nail_diameter_mm). The stored compute_nails still passes
// loomora_jobs_validate, and the layout that was there before is unchanged. Only the public C API is used.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"
#include "../format/fs_test_util.hpp"

namespace {

const uint32_t kCount = 100;
const char kLayoutName[] = "Outline 100";
const char kSeed[] = "0123456789abcdef";
const char kMinDistance[] = "3.5"; // text, so that the same value is written in every JSON below
const char kNailDiameter[] = "2.5";

// A layout as read back from a file: its identifier, its item JSON and its nails.
struct Stored {
    uint32_t id;
    std::string json;
    std::vector<loomora_nail> nails;
};

std::string item_text(const loomora_project *p, int32_t kind, uint32_t id) {
    const int64_t n = loomora_project_item_json(p, kind, id, NULL, 0);
    REQUIRE(n > 0);
    std::string s(static_cast<size_t>(n), '\0');
    REQUIRE(loomora_project_item_json(p, kind, id, reinterpret_cast<uint8_t *>(&s[0]), s.size()) == n);
    return s;
}

// The text of one entry of a file (compute.json, for example).
std::string file_entry(const std::string &path, const char *entry) {
    loomora_project *p = NULL;
    REQUIRE(loomora_project_open_path(path.c_str(), NULL, NULL, &p, NULL) == 0);
    const int64_t n = loomora_project_entry_size(p, entry);
    REQUIRE(n >= 0);
    std::string s(static_cast<size_t>(n), '\0');
    if (n > 0)
        REQUIRE(loomora_project_read_entry(p, entry, 0, reinterpret_cast<uint8_t *>(&s[0]), s.size()) == n);
    loomora_project_close(p);
    return s;
}

// Every layout of a file, with its item JSON and its nails.
std::vector<Stored> read_layouts(const std::string &path) {
    loomora_project *p = NULL;
    REQUIRE(loomora_project_open_path(path.c_str(), NULL, NULL, &p, NULL) == 0);
    const int64_t count = loomora_project_count(p, LOOMORA_KIND_LAYOUT);
    REQUIRE(count >= 0);
    std::vector<uint32_t> ids(static_cast<size_t>(count));
    if (count > 0)
        REQUIRE(loomora_project_ids(p, LOOMORA_KIND_LAYOUT, &ids[0], ids.size()) == count);
    std::vector<Stored> layouts;
    for (size_t i = 0; i < ids.size(); ++i) {
        Stored s;
        s.id = ids[i];
        s.json = item_text(p, LOOMORA_KIND_LAYOUT, ids[i]);
        const int64_t n = loomora_layout_nail_count(p, ids[i]);
        REQUIRE(n >= 0);
        s.nails.resize(static_cast<size_t>(n));
        if (n > 0)
            REQUIRE(loomora_layout_read_nails(p, ids[i], 0, s.nails.size(), &s.nails[0]) == n);
        layouts.push_back(s);
    }
    loomora_project_close(p);
    return layouts;
}

const Stored *find(const std::vector<Stored> &layouts, uint32_t id) {
    for (size_t i = 0; i < layouts.size(); ++i)
        if (layouts[i].id == id)
            return &layouts[i];
    return NULL;
}

// True when two nails carry the same values, field by field.
bool same_nail(const loomora_nail &a, const loomora_nail &b) {
    return a.id == b.id && a.kind == b.kind && a.flags == b.flags && a.side == b.side && a.x == b.x && a.y == b.y &&
           a.z == b.z && a.diameter == b.diameter && a.length == b.length && a.axis[0] == b.axis[0] &&
           a.axis[1] == b.axis[1] && a.axis[2] == b.axis[2] && a.face_u == b.face_u && a.face_v == b.face_v &&
           a.face_triangle == b.face_triangle;
}

// True when a computed 2D nail reads back as stored. A 2D nail keeps id, kind, position, diameter and label
// (spec 002, data-model: 2D nail); the 3D fields are not stored, so the read gives their defaults: zero for z,
// length, side, the face and the axis (the model defaults of format/model/layout.hpp, all zero in a 2D table).
// The placement output gives zero for every 3D field too (contracts/c-api-placement.md), so a computed 2D nail
// reads back as it is written.
bool same_2d_nail(const loomora_nail &stored, const loomora_nail &computed) {
    return stored.id == computed.id && stored.kind == computed.kind && stored.flags == computed.flags &&
           stored.x == computed.x && stored.y == computed.y && stored.diameter == computed.diameter &&
           stored.z == 0.0 && stored.length == 0.0 && stored.side == 0u && stored.face_u == 0.0f &&
           stored.face_v == 0.0f && stored.face_triangle == 0u && stored.axis[0] == 0.0f &&
           stored.axis[1] == 0.0f && stored.axis[2] == 0.0f;
}

// The compute_nails block of the run (data-model.md section 3): the outline placement of the frame, with the
// minimum distance and the nail diameter of the chosen layout. The nailing area is a 300 mm circle
// inside the
// 500 mm support, so its outline keeps clear of the support edge, where no nail can lie.
std::string params_json(uint32_t frame, uint32_t layout) {
    return "{\"frame\":" + basic_project::num(frame) + ",\"layout\":" + basic_project::num(layout) +
           ",\"placement\":\"outline\"" +
           ",\"shape\":{\"shape\":\"circle\",\"width_mm\":300,\"height_mm\":300}" +
           ",\"count\":" + basic_project::num(kCount) + ",\"seed\":\"" + kSeed + "\",\"computed_name\":\"" +
           kLayoutName + "\",\"min_distance_mm\":" + kMinDistance + ",\"nail_diameter_mm\":" + kNailDiameter + "}";
}

// The compute.json the page stores after the run (data-model.md sections 1 and 2): the compute_nails block, and
// the layouts entry of the chosen layout and of the new one, both with the values in use.
std::string compute_json(uint32_t frame, uint32_t layout, uint32_t new_layout) {
    const std::string values = std::string("{\"min_distance_mm\":") + kMinDistance + ",\"nail_diameter_mm\":" +
                               kNailDiameter + "}";
    return "{\"version\":1,\"layouts\":{\"" + basic_project::num(layout) + "\":" + values + ",\"" +
           basic_project::num(new_layout) + "\":" + values + "}," +
           "\"compute_nails\":{\"frame\":" + basic_project::num(frame) + ",\"layout\":" + basic_project::num(layout) +
           ",\"placement\":\"outline\"" +
           ",\"computed_name\":\"" + kLayoutName + "\",\"count\":" + basic_project::num(kCount) + ",\"seed\":\"" +
           kSeed + "\"}}";
}

// loomora_jobs_validate of `text` against `e`: the normalised text, with no error and no warning.
std::string validated(const loomora_editor *e, const std::string &text) {
    loomora_report *report = NULL;
    const int64_t size = loomora_jobs_validate(text.c_str(), e, NULL, 0, &report);
    REQUIRE(size > 0);
    REQUIRE(report != NULL);
    REQUIRE(loomora_report_error_count(report) == 0);
    REQUIRE(loomora_report_count(report) == 0);
    loomora_report_free(report);
    std::string out(static_cast<size_t>(size), '\0');
    report = NULL;
    REQUIRE(loomora_jobs_validate(text.c_str(), e, reinterpret_cast<uint8_t *>(&out[0]), out.size(), &report) ==
            size);
    loomora_report_free(report);
    return out;
}

} // namespace

TEST_CASE("outline placement: the layout, its nails and the parameters survive a save and a reopen",
          "[placement][roundtrip]") {
    fstest::ScratchDir dir("placement-roundtrip");
    const std::string before_path = dir.file("before.loomora");
    const std::string after_path = dir.file("after.loomora");

    loomora_editor *e = NULL;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t frame = 0;
    uint32_t layout = 0;
    REQUIRE(basic_project::add_frame_and_layout(e, &frame, &layout) == 0);

    // The project before the computation: the reference of the layouts that must stay unchanged.
    REQUIRE(loomora_editor_save_path(e, before_path.c_str(), basic_project::kModifiedAt, 0, NULL, NULL, NULL) == 0);
    const std::vector<Stored> before = read_layouts(before_path);
    REQUIRE(before.size() == 1u);

    // The run: the outline of the 500 mm square frame, 100 nails at 3.5 mm, 2.5 mm nails.
    const double half = 250.0;
    const loomora_point outline[4] = {{-half, -half}, {half, -half}, {half, half}, {-half, half}};
    const std::string params = params_json(frame, layout);
    loomora_placement_input in = loomora_placement_input();
    in.params_json = params.c_str();
    in.width_mm = 2.0 * half;
    in.height_mm = 2.0 * half;
    in.outline = outline;
    in.outline_count = 4;
    loomora_placement *h = NULL;
    char field[64] = {0};
    REQUIRE(loomora_placement_run(e, &in, NULL, NULL, &h, field, sizeof field) == 0);
    REQUIRE(h != NULL);
    REQUIRE(loomora_placement_count(h) == static_cast<int64_t>(kCount));
    std::vector<loomora_nail> computed(kCount);
    REQUIRE(loomora_placement_read(h, &computed[0], computed.size()) == static_cast<int64_t>(kCount));
    loomora_placement_free(h);

    // The new layout, through the editor (the write the page does after the run, data-model.md section 5).
    uint32_t new_layout = 0;
    REQUIRE(loomora_editor_add_layout(e, frame, "{\"name\":\"Outline 100\"}", &computed[0], computed.size(),
                                      &new_layout) == 0);
    REQUIRE(new_layout != layout);

    // compute.json: validated, then stored.
    const std::string stored_compute = validated(e, compute_json(frame, layout, new_layout));
    REQUIRE(loomora_editor_set_compute(e, reinterpret_cast<const uint8_t *>(stored_compute.data()),
                                       stored_compute.size()) == 0);
    REQUIRE(loomora_editor_save_path(e, after_path.c_str(), basic_project::kModifiedAt, 0, NULL, NULL, NULL) == 0);
    loomora_editor_close(e);

    // Reopened: the layout that was there is unchanged (FR-003), its nails included.
    const std::vector<Stored> after = read_layouts(after_path);
    REQUIRE(after.size() == 2u);
    const Stored *kept = find(after, layout);
    REQUIRE(kept != NULL);
    CHECK(kept->json == before[0].json);
    REQUIRE(kept->nails.size() == before[0].nails.size());
    for (size_t i = 0; i < kept->nails.size(); ++i) {
        INFO("nail " << i);
        REQUIRE(same_nail(kept->nails[i], before[0].nails[i]));
    }

    // Reopened: the new layout has the name, the frame and the nail count of the run, and its nails are the
    // computed ones, field by field (SC-009).
    const Stored *added = find(after, new_layout);
    REQUIRE(added != NULL);
    rapidjson::Document doc;
    doc.Parse(added->json.c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(std::string(doc["name"].GetString()) == kLayoutName);
    REQUIRE(doc["frame"].GetUint() == frame);
    REQUIRE(doc["nail_count"].GetUint() == kCount);
    REQUIRE(added->nails.size() == computed.size());
    for (size_t i = 0; i < computed.size(); ++i) {
        INFO("nail " << i);
        REQUIRE(same_2d_nail(added->nails[i], computed[i]));
    }

    // Reopened: compute.json is the validated text, and its parameters read back as they were stored.
    const std::string compute = file_entry(after_path, "compute.json");
    REQUIRE(compute == stored_compute);
    rapidjson::Document cd;
    cd.Parse(compute.c_str());
    REQUIRE_FALSE(cd.HasParseError());
    REQUIRE(cd.HasMember("compute_nails"));
    const rapidjson::Value &nails = cd["compute_nails"];
    REQUIRE(nails["frame"].GetUint() == frame);
    REQUIRE(nails["layout"].GetUint() == layout);
    REQUIRE(std::string(nails["placement"].GetString()) == "outline");
    // No target nailing areas are stored (ADR 0036, FR-013): the page writes no targets member.
    REQUIRE_FALSE(nails.HasMember("targets"));
    REQUIRE(nails["count"].GetUint() == kCount);
    REQUIRE(std::string(nails["seed"].GetString()) == kSeed);
    REQUIRE(std::string(nails["computed_name"].GetString()) == kLayoutName);
    const std::string key = basic_project::num(new_layout);
    REQUIRE(cd.HasMember("layouts"));
    REQUIRE(cd["layouts"].HasMember(key.c_str()));
    const rapidjson::Value &values = cd["layouts"][key.c_str()];
    REQUIRE(values["min_distance_mm"].GetDouble() == 3.5);
    REQUIRE(values["nail_diameter_mm"].GetDouble() == 2.5);

    // Reopened for edit: the stored compute_nails still passes loomora_jobs_validate, unchanged.
    loomora_editor *reopened = NULL;
    REQUIRE(loomora_editor_open_path(after_path.c_str(), NULL, NULL, &reopened, NULL) == 0);
    CHECK(validated(reopened, compute) == compute);
    loomora_editor_close(reopened);
}
