// The nailing area check of the project editor (spec 011, FR-016, code jobs.nailing_area_in_use):
// loomora_editor_remove_item_report refuses a layout that a composition of compute.json uses, names
// the compositions in its report in id order, and keeps the codes of loomora_editor_remove_item.
// Everything goes through the public C API. The compute text is stored as given:
// loomora_editor_set_compute checks its JSON syntax only, so the compositions hold the members the
// nailing area check reads (name, frame, layout, image).
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

#include "../../include/loomora.h"
#include "../multi_project.hpp"

namespace {

// A report of the C API, freed at the end of the scope.
struct Report {
    loomora_report *r;
    Report() : r(nullptr) {}
    ~Report() { loomora_report_free(r); }
    Report(const Report &) = delete;
    Report &operator=(const Report &) = delete;
};

// A small project (multi_project::build_small), closed at the end of the scope.
struct Project {
    multi_project::Ids ids;
    loomora_editor *e;
    Project() : e(nullptr) { REQUIRE(multi_project::build_small(&e, &ids) == 0); }
    ~Project() { loomora_editor_close(e); }
    Project(const Project &) = delete;
    Project &operator=(const Project &) = delete;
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

// The compute.json text whose compositions object holds `members`.
std::string compute_with(const std::string &members) {
    return "{\"version\":1,\"next_composition_id\":8,\"compositions\":{" + members + "}}";
}

// The member of the compositions object with the key `id`.
std::string member(uint32_t id, const std::string &composition) {
    return "\"" + std::to_string(id) + "\":" + composition;
}

// A composition named `name` that uses `layout` of `frame`, with the picture `image`.
std::string composition(const std::string &name, uint32_t frame, uint32_t layout, uint32_t image) {
    return "{\"name\":\"" + name + "\",\"frame\":" + std::to_string(frame) + ",\"layout\":" + std::to_string(layout) +
           ",\"image\":" + std::to_string(image) + "}";
}

int32_t set_compute(loomora_editor *e, const std::string &text) {
    return loomora_editor_set_compute(e, reinterpret_cast<const uint8_t *>(text.data()), text.size());
}

// The refusal of the removal of `layout`, expected in the report of `rep`: one error issue about the layout.
void expect_nailing_area_refusal(const loomora_report *r, uint32_t layout,
                                 const std::string &message) {
    REQUIRE(loomora_report_count(r) == 1);
    CHECK(loomora_report_error_count(r) == 1);
    int32_t severity = 0;
    int32_t item_kind = 0;
    uint32_t item_id = 0;
    REQUIRE(loomora_report_issue(r, 0, &severity, &item_kind, &item_id) == 0);
    CHECK(severity == 2);
    CHECK(item_kind == LOOMORA_KIND_LAYOUT);
    CHECK(item_id == layout);
    CHECK(text_of(r, 0, 1) == "jobs.nailing_area_in_use");
    CHECK(text_of(r, 0, 2) == "compute.json");
    CHECK(text_of(r, 0, 3) == message);
}

} // namespace

TEST_CASE("nailing_area_delete: a nailing area used by two compositions is refused and the report "
          "names both",
          "[format][nailing-area]") {
    Project p;
    const uint32_t a1 = p.ids.layout_a1;
    // The text lists composition 7 before composition 2: the report names them in id order. Composition 5 uses
    // another layout and is not named.
    const std::string text = compute_with(
        member(7, composition("Solid", p.ids.frame_a, a1, p.ids.image[0])) + "," +
        member(2, composition("Test", p.ids.frame_a, a1, p.ids.image[0])) + "," +
        member(5, composition("Other", p.ids.frame_a, p.ids.layout_a2, p.ids.image[0])));
    REQUIRE(set_compute(p.e, text) == 0);
    Report rep;
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_LAYOUT, a1, 0, &rep.r) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(rep.r != nullptr);
    expect_nailing_area_refusal(rep.r, a1,
                                "layout " + std::to_string(a1) +
                                    " is used by compositions \"Test\" (id 2), \"Solid\" (id 7)");
    // The refusal changes nothing: the layout is still there.
    CHECK(loomora_editor_dependents(p.e, LOOMORA_KIND_LAYOUT, a1, LOOMORA_OP_REMOVE, nullptr, 0) >= 0);
}

TEST_CASE("nailing_area_delete: an unused nailing area is removed and its report is empty",
          "[format][nailing-area]") {
    Project p;
    const std::string text =
        compute_with(member(2, composition("Test", p.ids.frame_a, p.ids.layout_a1, p.ids.image[0])));
    REQUIRE(set_compute(p.e, text) == 0);
    Report rep;
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_LAYOUT, p.ids.layout_b_unused, 0, &rep.r) == 0);
    REQUIRE(rep.r != nullptr);
    CHECK(loomora_report_count(rep.r) == 0);
    CHECK(loomora_editor_dependents(p.e, LOOMORA_KIND_LAYOUT, p.ids.layout_b_unused, LOOMORA_OP_REMOVE, nullptr, 0) ==
          LOOMORA_ERR_NOT_FOUND);
}

TEST_CASE("nailing_area_delete: loomora_editor_remove_item keeps its codes",
          "[format][nailing-area]") {
    Project p;
    const uint32_t a1 = p.ids.layout_a1;
    const std::string text = compute_with(member(2, composition("Test", p.ids.frame_a, a1, p.ids.image[0])));
    REQUIRE(set_compute(p.e, text) == 0);
    CHECK(loomora_editor_remove_item(p.e, LOOMORA_KIND_LAYOUT, a1, 0) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_remove_item(p.e, LOOMORA_KIND_LAYOUT, a1, 1) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_remove_item(p.e, LOOMORA_KIND_LAYOUT, p.ids.layout_b_unused, 0) == 0);
    // The report is optional: a refusal without a report still gives its code.
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_LAYOUT, a1, 0, nullptr) == LOOMORA_ERR_INVALID_ITEM);
}

TEST_CASE(
    "nailing_area_delete: a frame holding a used nailing area is refused whatever the confirmation",
    "[format][nailing-area]") {
    Project p;
    const uint32_t a1 = p.ids.layout_a1;
    const std::string text = compute_with(member(2, composition("Test", p.ids.frame_a, a1, p.ids.image[0])));
    REQUIRE(set_compute(p.e, text) == 0);
    const std::string message = "layout " + std::to_string(a1) + " is used by compositions \"Test\" (id 2)";
    Report without;
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_FRAME, p.ids.frame_a, 0, &without.r) ==
          LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(without.r != nullptr);
    expect_nailing_area_refusal(without.r, a1, message);
    Report with;
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_FRAME, p.ids.frame_a, 1, &with.r) ==
          LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(with.r != nullptr);
    expect_nailing_area_refusal(with.r, a1, message);
}

TEST_CASE("nailing_area_delete: a composition without a name is named by an empty string",
          "[format][nailing-area]") {
    Project p;
    const uint32_t a1 = p.ids.layout_a1;
    const std::string bare = "{\"frame\":" + std::to_string(p.ids.frame_a) + ",\"layout\":" + std::to_string(a1) +
                             ",\"image\":" + std::to_string(p.ids.image[0]) + "}";
    REQUIRE(set_compute(p.e, compute_with(member(4, bare))) == 0);
    Report rep;
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_LAYOUT, a1, 0, &rep.r) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(rep.r != nullptr);
    expect_nailing_area_refusal(
        rep.r, a1, "layout " + std::to_string(a1) + " is used by compositions \"\" (id 4)");
}

TEST_CASE("nailing_area_delete: a failure other than the refusal reports its cause",
          "[format][nailing-area]") {
    Project p;
    // Frame b holds layouts and a result, and no composition uses them: the removal needs its confirmation.
    const std::string text =
        compute_with(member(2, composition("Test", p.ids.frame_a, p.ids.layout_a1, p.ids.image[0])));
    REQUIRE(set_compute(p.e, text) == 0);
    Report rep;
    CHECK(loomora_editor_remove_item_report(p.e, LOOMORA_KIND_FRAME, p.ids.frame_b, 0, &rep.r) ==
          LOOMORA_ERR_HAS_DEPENDENTS);
    REQUIRE(rep.r != nullptr);
    REQUIRE(loomora_report_count(rep.r) == 1);
    CHECK(loomora_report_error_count(rep.r) == 1);
    CHECK(text_of(rep.r, 0, 1) == "edit.remove_failed");
    CHECK(text_of(rep.r, 0, 3).find("has dependents") != std::string::npos);
}

TEST_CASE("nailing_area_delete: a NULL editor is refused with no report",
          "[format][nailing-area]") {
    Report rep;
    CHECK(loomora_editor_remove_item_report(nullptr, LOOMORA_KIND_LAYOUT, 1, 0, &rep.r) == LOOMORA_ERR_INVALID);
    CHECK(rep.r == nullptr);
}
