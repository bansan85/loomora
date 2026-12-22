// The cascade of a removal (spec 014, FR-043, FR-044, data-model.md "Dependencies (deletion)"):
// removing a frame, a layout or an image lists the Strings that use it, with the layouts and the
// results it already lists, and removes them after one confirmation. Removing a String keeps its
// results. The refusal jobs.nailing_area_in_use is gone. Everything goes through the public C API.
// The state is read from the saved archive.
#include <catch2/catch.hpp>
#include <rapidjson/document.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "../../include/loomora.h"
#include "../multi_project.hpp"

namespace {

using basic_project::Bytes;
using multi_project::Ids;

typedef std::pair<uint32_t, uint32_t> Pair; // (kind, id)

// A report of the C API, freed at the end of the scope.
struct Report {
    loomora_report *r;
    Report() : r(nullptr) {}
    ~Report() { loomora_report_free(r); }
    Report(const Report &) = delete;
    Report &operator=(const Report &) = delete;
};

// The text of field `field` (1 code, 2 entry, 3 message) of issue `index` of `r`.
std::string text_of(const loomora_report *r, std::size_t index, int32_t field) {
    const int64_t len = loomora_report_text(r, index, field, nullptr, 0);
    REQUIRE(len >= 0);
    std::string text(static_cast<std::size_t>(len), '\0');
    if (len > 0)
        REQUIRE(loomora_report_text(r, index, field, reinterpret_cast<uint8_t *>(&text[0]), text.size()) == len);
    return text;
}

int32_t collect(void *user, const uint8_t *data, size_t len) {
    Bytes *out = static_cast<Bytes *>(user);
    out->insert(out->end(), data, data + len);
    return 0;
}

// The archive the editor saves now.
Bytes save_memory(loomora_editor *e) {
    Bytes out;
    loomora_report *report = nullptr;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &out, &report) ==
            0);
    loomora_report_free(report);
    return out;
}

// A saved archive opened for reading. The bytes are kept with the object.
struct Archive {
    Bytes bytes;
    loomora_project *p;
    explicit Archive(const Bytes &b) : bytes(b), p(nullptr) {
        loomora_report *report = nullptr;
        REQUIRE(loomora_project_open_memory(bytes.data(), bytes.size(), nullptr, nullptr, &p,
                                            &report) == 0);
        loomora_report_free(report);
    }
    ~Archive() { loomora_project_close(p); }
    Archive(const Archive &) = delete;
    Archive &operator=(const Archive &) = delete;
};

// The identifiers of `kind` in the archive, ascending.
std::vector<uint32_t> ids_of(const Archive &a, int32_t kind) {
    const int64_t n = loomora_project_count(a.p, kind);
    REQUIRE(n >= 0);
    std::vector<uint32_t> v(static_cast<std::size_t>(n) + 1);
    REQUIRE(loomora_project_ids(a.p, kind, &v[0], static_cast<std::size_t>(n)) == n);
    v.resize(static_cast<std::size_t>(n));
    std::sort(v.begin(), v.end());
    return v;
}

// The identifiers of the Strings of compute.json in the archive, ascending.
std::vector<uint32_t> strings_of(const Archive &a) {
    const int64_t size = loomora_project_entry_size(a.p, "compute.json");
    REQUIRE(size > 0);
    std::string text(static_cast<std::size_t>(size), '\0');
    REQUIRE(loomora_project_read_entry(a.p, "compute.json", 0,
                                       reinterpret_cast<uint8_t *>(&text[0]), text.size()) == size);
    rapidjson::Document doc;
    doc.Parse(text.c_str());
    REQUIRE_FALSE(doc.HasParseError());
    std::vector<uint32_t> ids;
    if (doc.HasMember("strings")) {
        const rapidjson::Value &strings = doc["strings"];
        for (rapidjson::Value::ConstMemberIterator it = strings.MemberBegin();
             it != strings.MemberEnd(); ++it)
            ids.push_back(static_cast<uint32_t>(std::strtoul(it->name.GetString(), nullptr, 10)));
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

// What `operation` on the item would remove, as the editor lists it.
std::vector<Pair> dependents(const loomora_editor *e, int32_t kind, uint32_t id, int32_t op) {
    const int64_t n = loomora_editor_dependents(e, kind, id, op, nullptr, 0);
    REQUIRE(n >= 0);
    std::vector<uint32_t> flat(static_cast<std::size_t>(2 * n) + 2);
    REQUIRE(loomora_editor_dependents(e, kind, id, op, &flat[0], static_cast<std::size_t>(n)) == n);
    std::vector<Pair> out;
    for (int64_t i = 0; i < n; ++i)
        out.push_back(
            Pair(flat[static_cast<std::size_t>(2 * i)], flat[static_cast<std::size_t>(2 * i + 1)]));
    return out;
}

int32_t set_compute(loomora_editor *e, const std::string &text) {
    return loomora_editor_set_compute(e, reinterpret_cast<const uint8_t *>(text.data()), text.size());
}

// The Strings of Project: 1 "Square" on frame a and layout a1 with image 0, 2 "Wide" on frame b and
// layout b with image 1, 3 "Plain" on frame a with no layout and image 2. Each uses its own spool.
// The next identifier is 4.
std::string three_strings(const Ids &d) {
    return multi_project::string_member(1, "Square", d.frame_a, d.layout_a1, d.image[0],
                                        d.spool[0]) +
           "," +
           multi_project::string_member(2, "Wide", d.frame_b, d.layout_b, d.image[1], d.spool[1]) +
           "," + multi_project::string_member(3, "Plain", d.frame_a, 0, d.image[2], d.spool[2]);
}

// multi_project::build_small with the three Strings of three_strings in compute.json.
struct Project {
    Ids ids;
    loomora_editor *e;
    Project() : e(nullptr) {
        REQUIRE(multi_project::build_small(&e, &ids) == 0);
        REQUIRE(set_compute(e, multi_project::compute_text(three_strings(ids), 4)) == 0);
    }
    ~Project() { loomora_editor_close(e); }
    Project(const Project &) = delete;
    Project &operator=(const Project &) = delete;
};

std::vector<uint32_t> ids_list(std::initializer_list<uint32_t> values) {
    return std::vector<uint32_t>(values);
}

// The removal of the item `kind` `id`: its dependents are `want`, refused without the confirmation
// with nothing changed, and accepted with it. The callers check what the archive holds afterwards.
void check_cascade(Project &p, int32_t kind, uint32_t id, const std::vector<Pair> &want) {
    CHECK(dependents(p.e, kind, id, LOOMORA_OP_REMOVE) == want);
    const Bytes before = save_memory(p.e);
    CHECK(loomora_editor_remove_item(p.e, kind, id, 0) == LOOMORA_ERR_HAS_DEPENDENTS);
    CHECK(save_memory(p.e) == before); // the refusal changes nothing
    REQUIRE(loomora_editor_remove_item(p.e, kind, id, 1) == 0);
}

} // namespace

TEST_CASE("delete cascade: removing a frame lists and removes its layouts, Strings and results",
          "[format][dependents]") {
    Project p;
    const Ids &d = p.ids;
    const std::vector<Pair> want = {Pair(LOOMORA_KIND_LAYOUT, d.layout_a1),
                                    Pair(LOOMORA_KIND_LAYOUT, d.layout_a2),
                                    Pair(LOOMORA_KIND_STRING, 1),
                                    Pair(LOOMORA_KIND_STRING, 3),
                                    Pair(LOOMORA_KIND_RESULT, d.result_a1),
                                    Pair(LOOMORA_KIND_RESULT, d.result_a2),
                                    Pair(LOOMORA_KIND_RESULT, d.result_shared)};
    check_cascade(p, LOOMORA_KIND_FRAME, d.frame_a, want);

    const Archive a(save_memory(p.e));
    CHECK(ids_of(a, LOOMORA_KIND_FRAME) == ids_list({d.frame_b, d.frame_3d}));
    CHECK(ids_of(a, LOOMORA_KIND_LAYOUT) == ids_list({d.layout_b, d.layout_b_unused, d.layout_3d}));
    CHECK(ids_of(a, LOOMORA_KIND_RESULT) == ids_list({d.result_b, d.result_3d}));
    CHECK(strings_of(a) == ids_list({2}));
    CHECK(ids_of(a, LOOMORA_KIND_IMAGE) == std::vector<uint32_t>(d.image, d.image + 4));
    CHECK(ids_of(a, LOOMORA_KIND_SPOOL) == std::vector<uint32_t>(d.spool, d.spool + 6));
}

TEST_CASE("delete cascade: removing a layout lists and removes its Strings and results",
          "[format][dependents]") {
    Project p;
    const Ids &d = p.ids;
    const std::vector<Pair> want = {Pair(LOOMORA_KIND_STRING, 1),
                                    Pair(LOOMORA_KIND_RESULT, d.result_a1),
                                    Pair(LOOMORA_KIND_RESULT, d.result_shared)};
    check_cascade(p, LOOMORA_KIND_LAYOUT, d.layout_a1, want);

    const Archive a(save_memory(p.e));
    CHECK(ids_of(a, LOOMORA_KIND_LAYOUT) ==
          ids_list({d.layout_a2, d.layout_b, d.layout_b_unused, d.layout_3d}));
    CHECK(ids_of(a, LOOMORA_KIND_RESULT) == ids_list({d.result_a2, d.result_b, d.result_3d}));
    CHECK(strings_of(a) == ids_list({2, 3})); // the String without a layout stays
    CHECK(ids_of(a, LOOMORA_KIND_FRAME) == ids_list({d.frame_a, d.frame_b, d.frame_3d}));
}

TEST_CASE("delete cascade: removing an image lists and removes its Strings and results",
          "[format][dependents]") {
    Project p;
    const Ids &d = p.ids;
    const std::vector<Pair> want = {Pair(LOOMORA_KIND_STRING, 1),
                                    Pair(LOOMORA_KIND_RESULT, d.result_a1),
                                    Pair(LOOMORA_KIND_RESULT, d.result_b)};
    check_cascade(p, LOOMORA_KIND_IMAGE, d.image[0], want);

    const Archive a(save_memory(p.e));
    CHECK(ids_of(a, LOOMORA_KIND_IMAGE) == ids_list({d.image[1], d.image[2], d.image[3]}));
    CHECK(ids_of(a, LOOMORA_KIND_RESULT) == ids_list({d.result_a2, d.result_3d, d.result_shared}));
    CHECK(strings_of(a) == ids_list({2, 3}));
}

TEST_CASE("delete cascade: an image used by a result with two views removes that result too",
          "[format][dependents]") {
    Project p;
    const Ids &d = p.ids;
    // Image 2 is used by the String "Plain" and by the 3D result (its first view) and by the shared
    // result.
    const std::vector<Pair> want = {Pair(LOOMORA_KIND_STRING, 3),
                                    Pair(LOOMORA_KIND_RESULT, d.result_3d),
                                    Pair(LOOMORA_KIND_RESULT, d.result_shared)};
    check_cascade(p, LOOMORA_KIND_IMAGE, d.image[2], want);

    const Archive a(save_memory(p.e));
    CHECK(ids_of(a, LOOMORA_KIND_RESULT) == ids_list({d.result_a1, d.result_a2, d.result_b}));
    CHECK(strings_of(a) == ids_list({1, 2}));
}

TEST_CASE("delete cascade: removing a String keeps its results", "[format][dependents]") {
    Project p;
    const Ids &d = p.ids;
    const Bytes before = save_memory(p.e);
    const std::string left =
        multi_project::string_member(2, "Wide", d.frame_b, d.layout_b, d.image[1], d.spool[1]) +
        "," + multi_project::string_member(3, "Plain", d.frame_a, 0, d.image[2], d.spool[2]);
    REQUIRE(set_compute(p.e, multi_project::compute_text(left, 4)) ==
            0); // String 1 removed, nothing else

    const Archive after(save_memory(p.e));
    const Archive old(before);
    CHECK(strings_of(after) == ids_list({2, 3}));
    CHECK(ids_of(after, LOOMORA_KIND_RESULT) == ids_of(old, LOOMORA_KIND_RESULT));
    CHECK(ids_of(after, LOOMORA_KIND_LAYOUT) == ids_of(old, LOOMORA_KIND_LAYOUT));
    CHECK(dependents(p.e, LOOMORA_KIND_LAYOUT, d.layout_a1, LOOMORA_OP_REMOVE) ==
          (std::vector<Pair>{Pair(LOOMORA_KIND_RESULT, d.result_a1),
                             Pair(LOOMORA_KIND_RESULT, d.result_shared)}));
}

TEST_CASE("delete cascade: a refused layout removal reports its cause and no nailing_area_in_use",
          "[format][dependents]") {
    Project p;
    const Ids &d = p.ids;
    Report refused;
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_LAYOUT, d.layout_a1, 0, &refused.r) ==
          LOOMORA_ERR_HAS_DEPENDENTS);
    REQUIRE(refused.r != nullptr);
    REQUIRE(loomora_report_count(refused.r) == 1);
    CHECK(loomora_report_error_count(refused.r) == 1);
    CHECK(text_of(refused.r, 0, 1) == "edit.remove_failed");
    CHECK(text_of(refused.r, 0, 3).find("has dependents") != std::string::npos);
    for (std::size_t i = 0; i < static_cast<std::size_t>(loomora_report_count(refused.r)); ++i)
        CHECK(text_of(refused.r, i, 1) != "jobs.nailing_area_in_use");

    Report done;
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_LAYOUT, d.layout_a1, 1, &done.r) ==
          0);
    REQUIRE(done.r != nullptr);
    CHECK(loomora_report_count(done.r) == 0);
}

TEST_CASE("delete cascade: removal codes and the empty report of an unused layout",
          "[format][dependents]") {
    Project p;
    const Ids &d = p.ids;
    CHECK(loomora_editor_remove_item(p.e, LOOMORA_KIND_LAYOUT, d.layout_a1, 0) ==
          LOOMORA_ERR_HAS_DEPENDENTS);
    CHECK(loomora_editor_remove_item(p.e, LOOMORA_KIND_LAYOUT, d.layout_a1, 1) == 0);
    Report rep;
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_LAYOUT, d.layout_b_unused, 0,
                                            &rep.r) == 0);
    REQUIRE(rep.r != nullptr);
    CHECK(loomora_report_count(rep.r) == 0);
    CHECK(loomora_editor_dependents(p.e, LOOMORA_KIND_LAYOUT, d.layout_b_unused, LOOMORA_OP_REMOVE,
                                    nullptr, 0) == LOOMORA_ERR_NOT_FOUND);
}

TEST_CASE("delete cascade: a NULL editor is refused with no report", "[format][dependents]") {
    Report rep;
    CHECK(loomora_editor_remove_item_report(nullptr, LOOMORA_KIND_LAYOUT, 1, 0, &rep.r) == LOOMORA_ERR_INVALID);
    CHECK(rep.r == nullptr);
}
