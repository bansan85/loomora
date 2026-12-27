// Anchored nail sets through the public C API (ADR 0048): the add, rename and removal of a set, the
// dependents of a set and of an image, next_anchored_id kept in compute.json, the reopen of a
// project with sets, the kinds the editor takes and the export of the sets of the images it keeps.
// The state is observed by saving the editor to memory and reading the saved entries. Written
// before the code (test first), not run yet.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../basic_project.hpp"
#include "../multi_project.hpp"
#include "fs_test_util.hpp"

using basic_project::Bytes;
using multi_project::Ids;

namespace {

int32_t collect(void *user, const uint8_t *data, std::size_t len) {
    Bytes *out = static_cast<Bytes *>(user);
    out->insert(out->end(), data, data + len);
    return 0;
}

// The archive of an editor, saved to memory.
Bytes save_memory(loomora_editor *e) {
    Bytes out;
    loomora_report *report = nullptr;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &out, &report) ==
            0);
    loomora_report_free(report);
    return out;
}

// Opens `bytes` for reading. The caller closes the project and frees the report. `bytes` must
// outlive it.
loomora_project *open_memory(const Bytes &bytes, loomora_report **report) {
    loomora_project *p = nullptr;
    REQUIRE(loomora_project_open_memory(bytes.empty() ? nullptr : &bytes[0], bytes.size(), nullptr,
                                        nullptr, &p, report) == 0);
    return p;
}

// The text of the entry `name` of the archive `bytes`, "" when the archive has no such entry.
std::string entry_of(const Bytes &bytes, const std::string &name) {
    loomora_report *report = nullptr;
    loomora_project *p = open_memory(bytes, &report);
    std::string text;
    const int64_t size = loomora_project_entry_size(p, name.c_str());
    if (size >= 0) {
        Bytes raw(static_cast<std::size_t>(size));
        REQUIRE(loomora_project_read_entry(p, name.c_str(), 0, raw.empty() ? nullptr : &raw[0],
                                           raw.size()) == size);
        text.assign(raw.begin(), raw.end());
    }
    loomora_project_close(p);
    loomora_report_free(report);
    return text;
}

// The text of message `index` of a report (field 3 of loomora_report_text).
std::string message_of(const loomora_report *report, std::size_t index) {
    const int64_t len = loomora_report_text(report, index, 3, nullptr, 0);
    Bytes raw(len > 0 ? static_cast<std::size_t>(len) : 0);
    if (len > 0)
        loomora_report_text(report, index, 3, &raw[0], raw.size());
    return std::string(raw.begin(), raw.end());
}

// True when the report of opening `bytes` has a message that contains `part`.
bool opening_says(const Bytes &bytes, const std::string &part) {
    loomora_report *report = nullptr;
    loomora_project *p = open_memory(bytes, &report);
    bool said = false;
    for (int64_t i = 0; report != nullptr && i < loomora_report_count(report); ++i)
        said =
            said || message_of(report, static_cast<std::size_t>(i)).find(part) != std::string::npos;
    loomora_project_close(p);
    loomora_report_free(report);
    return said;
}

// The dependents of a removal as flat (kind, id) pairs.
std::vector<uint32_t> removal_dependents(const loomora_editor *e, int32_t kind, uint32_t id) {
    const int64_t n = loomora_editor_dependents(e, kind, id, LOOMORA_OP_REMOVE, nullptr, 0);
    REQUIRE(n >= 0);
    std::vector<uint32_t> flat(static_cast<std::size_t>(2 * n) + 2);
    REQUIRE(loomora_editor_dependents(e, kind, id, LOOMORA_OP_REMOVE, &flat[0],
                                      static_cast<std::size_t>(n)) == n);
    flat.resize(static_cast<std::size_t>(2 * n));
    return flat;
}

int32_t add_set(loomora_editor *e, uint32_t image, const std::string &name, uint32_t *set) {
    const std::string json = "{\"name\":\"" + name + "\"}";
    return loomora_editor_add_anchored(e, image, json.c_str(), set);
}

int32_t set_compute_text(loomora_editor *e, const char *text) {
    return loomora_editor_set_compute(e, reinterpret_cast<const uint8_t *>(text),
                                      std::strlen(text));
}

std::string set_entry(uint32_t image, uint32_t set) {
    return "images/" + basic_project::num(image) + "/anchored/" + basic_project::num(set) +
           "/anchored.json";
}

std::string set_json(uint32_t image, uint32_t set, const std::string &name) {
    return "{\"id\":" + basic_project::num(set) + ",\"name\":\"" + name +
           "\",\"image\":" + basic_project::num(image) + "}";
}

// The read API entry of a set. `placement` is the JSON text of its token: null, or a quoted token.
std::string listing_json(uint32_t image, uint32_t set, const std::string &name,
                         const std::string &placement) {
    return "{\"id\":" + basic_project::num(set) + ",\"name\":\"" + name +
           "\",\"image\":" + basic_project::num(image) + ",\"placement\":" + placement + "}";
}

// The text the read API gives for the sets of the archive `archive`.
std::string anchored_listing(const Bytes &archive, loomora_report **report) {
    loomora_project *p = open_memory(archive, report);
    const int64_t size = loomora_project_anchored_json(p, nullptr, 0);
    REQUIRE(size >= 2);
    std::string text(static_cast<std::size_t>(size), '\0');
    REQUIRE(loomora_project_anchored_json(p, reinterpret_cast<uint8_t *>(&text[0]), text.size()) ==
            size);
    loomora_project_close(p);
    return text;
}

} // namespace

TEST_CASE("an anchored set is written as its own entry and the archive opens without a warning",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, set = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(loomora_editor_add_anchored(e, image, "{\"name\":\"Ring\"}", &set) == 0);
    CHECK(set == 1);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, set_entry(image, set)) == "{\"id\":1,\"name\":\"Ring\",\"image\":1}");
    CHECK_FALSE(opening_says(archive, "anchored.json"));
}

TEST_CASE("compute.json keeps next_anchored_id after the last set", "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, first = 0, second = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(add_set(e, image, "Ring", &first) == 0);
    REQUIRE(add_set(e, image, "Band", &second) == 0);
    CHECK(first == 1);
    CHECK(second == 2);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, "compute.json") == "{\"next_anchored_id\":3}");
    CHECK(entry_of(archive, set_entry(image, second)) == set_json(image, second, "Band"));
}

TEST_CASE("rename changes the name of a set; an unknown set is NOT_FOUND",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, set = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(add_set(e, image, "Ring", &set) == 0);
    CHECK(loomora_editor_anchored_rename(e, set, "Band") == 0);
    CHECK(loomora_editor_anchored_rename(e, set, "Band") == 0); // the same name again
    CHECK(loomora_editor_anchored_rename(e, 9, "Wave") == LOOMORA_ERR_NOT_FOUND);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, set_entry(image, set)) == set_json(image, set, "Band"));
}

TEST_CASE("a name used by another set of the same image is refused; the same name in another image "
          "is accepted",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t first_image = 0, second_image = 0, set = 0;
    REQUIRE(basic_project::add_image(e, &first_image) == 0);
    REQUIRE(basic_project::add_image(e, &second_image) == 0);
    REQUIRE(add_set(e, first_image, "Ring", &set) == 0);
    CHECK(set == 1);
    CHECK(add_set(e, first_image, "Ring", &set) == LOOMORA_ERR_INVALID_ITEM);
    // The refused add took no identifier: the next set is 2.
    uint32_t other = 0;
    REQUIRE(add_set(e, second_image, "Ring", &other) == 0);
    CHECK(other == 2);
    uint32_t band = 0;
    REQUIRE(add_set(e, first_image, "Band", &band) == 0);
    CHECK(band == 3);
    CHECK(loomora_editor_anchored_rename(e, band, "Ring") == LOOMORA_ERR_INVALID_ITEM);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, set_entry(first_image, band)) == set_json(first_image, band, "Band"));
    CHECK(entry_of(archive, set_entry(second_image, other)) ==
          set_json(second_image, other, "Ring"));
}

TEST_CASE("an empty name, a name over 256 bytes and a name that is not UTF-8 are refused",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, set = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    CHECK(loomora_editor_add_anchored(e, image, "{\"name\":\"\"}", &set) ==
          LOOMORA_ERR_INVALID_ITEM);
    const std::string too_long(257, 'a');
    CHECK(loomora_editor_add_anchored(e, image, ("{\"name\":\"" + too_long + "\"}").c_str(),
                                      &set) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_add_anchored(e, image, "{\"name\":\"R\xff\"}", &set) ==
          LOOMORA_ERR_INVALID_ITEM);
    // A name of exactly 256 bytes is accepted: it is the first set.
    const std::string longest(256, 'a');
    REQUIRE(loomora_editor_add_anchored(e, image, ("{\"name\":\"" + longest + "\"}").c_str(),
                                        &set) == 0);
    CHECK(set == 1);
    CHECK(loomora_editor_anchored_rename(e, set, "") == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_anchored_rename(e, set, too_long.c_str()) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_anchored_rename(e, set, "R\xff") == LOOMORA_ERR_INVALID);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, set_entry(image, set)) == set_json(image, set, longest));
}

TEST_CASE("an add to a missing image, or with an image member, is refused and changes nothing",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, set = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    CHECK(loomora_editor_add_anchored(e, 99, "{\"name\":\"Ring\"}", &set) == LOOMORA_ERR_NOT_FOUND);
    CHECK(loomora_editor_add_anchored(e, image, "{\"name\":\"Ring\",\"image\":1}", &set) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_add_anchored(e, image, "{\"name\":\"Ring\",\"colour\":\"red\"}", &set) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_add_anchored(e, image, "{\"id\":7}", &set) == LOOMORA_ERR_INVALID_ITEM);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, "compute.json") == "");
    CHECK(entry_of(archive, set_entry(image, 1)) == "");
}

TEST_CASE("a removed set is out of the saved archive; the other sets stay",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, first = 0, second = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(add_set(e, image, "Ring", &first) == 0);
    REQUIRE(add_set(e, image, "Band", &second) == 0);
    REQUIRE(loomora_editor_remove_item(e, LOOMORA_KIND_ANCHORED, first, 0) == 0);
    CHECK(loomora_editor_remove_item(e, LOOMORA_KIND_ANCHORED, 9, 0) == LOOMORA_ERR_NOT_FOUND);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, set_entry(image, first)) == "");
    CHECK(entry_of(archive, set_entry(image, second)) == set_json(image, second, "Band"));
}

TEST_CASE("a set used by a String is a dependent: the removal needs the confirmation and removes "
          "the String",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, set = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(add_set(e, image, "Ring", &set) == 0);
    REQUIRE(set_compute_text(
                e, "{\"next_anchored_id\":2,\"strings\":{\"1\":{\"name\":\"Square\",\"image\":1,"
                   "\"anchored\":1}}}") == 0);
    CHECK(removal_dependents(e, LOOMORA_KIND_ANCHORED, set) ==
          (std::vector<uint32_t>{LOOMORA_KIND_STRING, 1}));

    loomora_report *report = nullptr;
    CHECK(loomora_editor_remove_item_report(e, LOOMORA_KIND_ANCHORED, set, 0, &report) ==
          LOOMORA_ERR_HAS_DEPENDENTS);
    REQUIRE(report != nullptr);
    CHECK(message_of(report, 0).find("anchored set 1 has dependents (1 String(s))") !=
          std::string::npos);
    loomora_report_free(report);
    REQUIRE(loomora_editor_remove_item(e, LOOMORA_KIND_ANCHORED, set, 1) == 0);

    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, set_entry(image, set)) == "");
    const std::string compute = entry_of(archive, "compute.json");
    CHECK(compute.find("\"Square\"") == std::string::npos);
    CHECK(compute.find("\"anchored\"") == std::string::npos);
    CHECK(compute.find("\"next_anchored_id\":2") != std::string::npos);
}

TEST_CASE("removing an image removes its sets and lists the Strings that use them",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t first_image = 0, second_image = 0, first = 0, second = 0;
    REQUIRE(basic_project::add_image(e, &first_image) == 0);
    REQUIRE(basic_project::add_image(e, &second_image) == 0);
    REQUIRE(add_set(e, first_image, "Ring", &first) == 0);
    REQUIRE(add_set(e, second_image, "Band", &second) == 0);
    REQUIRE(set_compute_text(
                e, "{\"next_anchored_id\":3,\"strings\":{\"1\":{\"name\":\"Square\",\"image\":1,"
                   "\"anchored\":1}}}") == 0);
    // The set of the image comes first, then the String (named by the image and by the set, once).
    CHECK(removal_dependents(e, LOOMORA_KIND_IMAGE, first_image) ==
          (std::vector<uint32_t>{LOOMORA_KIND_ANCHORED, first, LOOMORA_KIND_STRING, 1}));
    CHECK(loomora_editor_remove_item(e, LOOMORA_KIND_IMAGE, first_image, 0) ==
          LOOMORA_ERR_HAS_DEPENDENTS);
    REQUIRE(loomora_editor_remove_item(e, LOOMORA_KIND_IMAGE, first_image, 1) == 0);

    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, set_entry(first_image, first)) == "");
    CHECK(entry_of(archive, set_entry(second_image, second)) ==
          set_json(second_image, second, "Band"));
    CHECK(entry_of(archive, "images/" + basic_project::num(first_image) + "/image.json") == "");
    CHECK(entry_of(archive, "compute.json").find("\"Square\"") == std::string::npos);
}

TEST_CASE("the saved sets reopen for edit; an identifier removed is never reused",
          "[format][anchored][c_api]") {
    fstest::ScratchDir dir("anchored_reopen");
    const std::string path = dir.file("sets.loomora");
    {
        loomora_editor *e = nullptr;
        REQUIRE(basic_project::create(&e) == 0);
        uint32_t image = 0, first = 0, second = 0;
        REQUIRE(basic_project::add_image(e, &image) == 0);
        REQUIRE(add_set(e, image, "Ring", &first) == 0);
        REQUIRE(add_set(e, image, "Band", &second) == 0);
        REQUIRE(loomora_editor_save_path(e, path.c_str(), basic_project::kModifiedAt, 0, nullptr,
                                         nullptr, nullptr) == 0);
        loomora_editor_close(e);
    }
    loomora_editor *e = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_editor_open_path(path.c_str(), nullptr, nullptr, &e, &report) == 0);
    loomora_report_free(report);
    REQUIRE(loomora_editor_anchored_rename(e, 2, "Wave") == 0);
    uint32_t third = 0, fourth = 0;
    REQUIRE(add_set(e, 1, "Dot", &third) == 0);
    CHECK(third == 3);
    REQUIRE(loomora_editor_remove_item(e, LOOMORA_KIND_ANCHORED, third, 0) == 0);
    REQUIRE(add_set(e, 1, "Dot2", &fourth) == 0);
    CHECK(fourth == 4);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);

    CHECK(entry_of(archive, set_entry(1, 1)) == set_json(1, 1, "Ring"));
    CHECK(entry_of(archive, set_entry(1, 2)) == set_json(1, 2, "Wave"));
    CHECK(entry_of(archive, set_entry(1, 3)) == "");
    CHECK(entry_of(archive, set_entry(1, 4)) == set_json(1, 4, "Dot2"));
    CHECK(entry_of(archive, "compute.json") == "{\"next_anchored_id\":5}");
    CHECK_FALSE(opening_says(archive, "anchored.json"));
}

TEST_CASE(
    "a saved next_anchored_id is never lowered, and compute.json is not removed while it holds one",
    "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, set = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(add_set(e, image, "Ring", &set) == 0);
    CHECK(set_compute_text(e, "{\"next_anchored_id\":1}") == LOOMORA_ERR_INVALID_ITEM);
    CHECK(set_compute_text(e, "{\"next_anchored_id\":\"7\"}") == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_set_compute(e, nullptr, 0) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(set_compute_text(e, "{\"next_anchored_id\":2}") == 0);
    CHECK(set_compute_text(e, "{\"next_anchored_id\":9}") == 0);
    uint32_t next = 0;
    REQUIRE(add_set(e, image, "Band", &next) == 0);
    CHECK(next == 9);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, "compute.json") == "{\"next_anchored_id\":10}");
}

TEST_CASE("the editor takes a set as a kind of its own: no replace, no order, and a String is not "
          "an item",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, set = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(add_set(e, image, "Ring", &set) == 0);
    CHECK(loomora_editor_replace_item(e, LOOMORA_KIND_ANCHORED, set, "{\"name\":\"Band\"}", 0) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_set_order(e, LOOMORA_KIND_ANCHORED, &set, 1) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_remove_item(e, LOOMORA_KIND_STRING, 1, 0) == LOOMORA_ERR_NOT_FOUND);
    CHECK(loomora_editor_dependents(e, LOOMORA_KIND_STRING, 1, LOOMORA_OP_REMOVE, nullptr, 0) ==
          LOOMORA_ERR_NOT_FOUND);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);
    CHECK(entry_of(archive, set_entry(image, set)) == set_json(image, set, "Ring"));
}

TEST_CASE("an export keeps the sets of the images it keeps and drops the others",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    Ids ids;
    REQUIRE(multi_project::build_small(&e, &ids) == 0);
    uint32_t kept = 0, dropped = 0;
    REQUIRE(add_set(e, ids.image[0], "Ring", &kept) == 0);
    REQUIRE(add_set(e, ids.image[1], "Band", &dropped) == 0);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);

    // result_b uses image 0 only (build_small): the export keeps that image and its set.
    loomora_report *report = nullptr;
    loomora_project *p = open_memory(archive, &report);
    const uint32_t results[1] = {ids.result_b};
    Bytes exported;
    REQUIRE(loomora_project_export_stream(p, LOOMORA_PROFILE_FULL, results, 1,
                                          basic_project::kModifiedAt, 0, collect, &exported,
                                          nullptr) == 0);
    loomora_project_close(p);
    loomora_report_free(report);

    CHECK(entry_of(exported, set_entry(ids.image[0], kept)) ==
          set_json(ids.image[0], kept, "Ring"));
    CHECK(entry_of(exported, set_entry(ids.image[1], dropped)) == "");
}

TEST_CASE("the read API lists the anchored sets of a saved project in identifier order",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t first_image = 0, second_image = 0, first = 0, second = 0;
    REQUIRE(basic_project::add_image(e, &first_image) == 0);
    REQUIRE(basic_project::add_image(e, &second_image) == 0);
    REQUIRE(add_set(e, first_image, "Ring", &first) == 0);
    REQUIRE(add_set(e, second_image, "Band", &second) == 0);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);

    loomora_report *report = nullptr;
    loomora_project *p = open_memory(archive, &report);
    // Neither set has rules in compute.json yet, so each placement is null.
    const std::string expected = "[" + listing_json(first_image, first, "Ring", "null") + "," +
                                 listing_json(second_image, second, "Band", "null") + "]";
    const int64_t size = loomora_project_anchored_json(p, nullptr, 0);
    REQUIRE(size == static_cast<int64_t>(expected.size()));
    std::string text(expected.size(), '\0');
    REQUIRE(loomora_project_anchored_json(p, reinterpret_cast<uint8_t *>(&text[0]), text.size()) ==
            size);
    CHECK(text == expected);
    CHECK(loomora_project_anchored_json(nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    loomora_project_close(p);
    loomora_report_free(report);
}

TEST_CASE("the read API lists a project with no anchored set as []", "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);

    loomora_report *report = nullptr;
    loomora_project *p = open_memory(archive, &report);
    std::string text(2, '\0');
    REQUIRE(loomora_project_anchored_json(p, reinterpret_cast<uint8_t *>(&text[0]), text.size()) ==
            2);
    CHECK(text == "[]");
    loomora_project_close(p);
    loomora_report_free(report);
}

namespace {

// The normalised compute.json text that loomora_jobs_validate gives for `json` over the editor `e`.
// Its report is stored in `report` (to free).
std::string validated_of(const loomora_editor *e, const std::string &json, loomora_report **report) {
    loomora_report *size_report = nullptr;
    const int64_t n = loomora_jobs_validate(json.c_str(), e, nullptr, 0, &size_report);
    loomora_report_free(size_report);
    REQUIRE(n >= 0);
    std::string out(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_jobs_validate(json.c_str(), e, reinterpret_cast<uint8_t *>(&out[0]), out.size(), report) == n);
    return out;
}

// True when one message of `report` contains `part`.
bool reported(const loomora_report *report, const std::string &part) {
    for (int64_t i = 0; i < loomora_report_count(report); ++i)
        if (message_of(report, static_cast<std::size_t>(i)).find(part) != std::string::npos)
            return true;
    return false;
}

// The compute.json text of two photograph images `image` and `other`, with the Edge set `ring` of
// `image` and the Edge set `band` of `other`, and next_anchored_id 3.
std::string sets_compute(uint32_t image, uint32_t other, uint32_t ring, uint32_t band) {
    const std::string photo = "{\"adjustments\":{\"brightness\":0,\"contrast\":0,\"gamma\":1,\"blur\":0,"
                              "\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\","
                              "\"type\":\"photograph\",\"mode\":\"gray\"}}";
    const std::string rules = ",\"placement\":\"edge\",\"max_nails\":200,\"seed\":\"0123456789abcdef\","
                              "\"min_distance_mm\":5,\"nail_diameter_mm\":2,"
                              "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}}";
    const std::string n_image = basic_project::num(image), n_other = basic_project::num(other);
    const std::string n_ring = basic_project::num(ring), n_band = basic_project::num(band);
    return "{\"version\":1,\"images\":{\"" + n_image + "\":" + photo + ",\"" + n_other + "\":" + photo +
           "},\"anchored\":{\"" + n_ring + "\":{\"image\":" + n_image + rules + ",\"" + n_band +
           "\":{\"image\":" + n_other + rules + "},\"next_anchored_id\":3}";
}

} // namespace

TEST_CASE("a removed set or image leaves its compute entries, which the validation prunes with a warning",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, other = 0, ring = 0, band = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(basic_project::add_image(e, &other) == 0);
    REQUIRE(add_set(e, image, "Ring", &ring) == 0);
    REQUIRE(add_set(e, other, "Band", &band) == 0);
    REQUIRE(set_compute_text(e, sets_compute(image, other, ring, band).c_str()) == 0);
    const std::string n_ring = basic_project::num(ring), n_band = basic_project::num(band);

    // A removed set keeps its entry in compute.json: the validation prunes it, with a warning.
    REQUIRE(loomora_editor_remove_item(e, LOOMORA_KIND_ANCHORED, ring, 0) == 0);
    const Bytes first = save_memory(e);
    CHECK(entry_of(first, "compute.json").find("\"anchored\":{\"" + n_ring + "\":{\"image\"") !=
          std::string::npos);
    loomora_report *report = nullptr;
    const std::string checked = validated_of(e, entry_of(first, "compute.json"), &report);
    REQUIRE(report != nullptr);
    CHECK(loomora_report_count(report) == 1);
    CHECK(reported(report, "anchored." + n_ring + ": no anchored set " + n_ring + ", pruned"));
    CHECK(checked.find("\"anchored\":{\"" + n_ring + "\":") == std::string::npos);
    CHECK(checked.find("\"anchored\":{\"" + n_band + "\":{\"image\":") != std::string::npos);
    loomora_report_free(report);

    // Removing an image removes its sets: the set `band` of `other` is pruned with the image record.
    REQUIRE(loomora_editor_remove_item(e, LOOMORA_KIND_IMAGE, other, 1) == 0);
    const Bytes second = save_memory(e);
    report = nullptr;
    const std::string gone = validated_of(e, entry_of(second, "compute.json"), &report);
    REQUIRE(report != nullptr);
    CHECK(reported(report, "anchored." + n_band + ": no anchored set " + n_band + ", pruned"));
    CHECK(reported(report, "images." + basic_project::num(other) + ": no image"));
    CHECK(gone.find("\"anchored\":{\"" + n_band + "\":") == std::string::npos);
    CHECK(gone.find("\"anchored\":{\"") == std::string::npos); // no set is left
    loomora_report_free(report);
    loomora_editor_close(e);
}

TEST_CASE("the read API gives the placement token of each set from its rules in compute.json",
          "[format][anchored][c_api]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    uint32_t image = 0, other = 0, ring = 0, band = 0;
    REQUIRE(basic_project::add_image(e, &image) == 0);
    REQUIRE(basic_project::add_image(e, &other) == 0);
    REQUIRE(add_set(e, image, "Ring", &ring) == 0);
    REQUIRE(add_set(e, other, "Band", &band) == 0);
    REQUIRE(set_compute_text(e, sets_compute(image, other, ring, band).c_str()) == 0);
    const Bytes archive = save_memory(e);
    loomora_editor_close(e);

    loomora_report *report = nullptr;
    const std::string expected = "[" + listing_json(image, ring, "Ring", "\"edge\"") + "," +
                                 listing_json(other, band, "Band", "\"edge\"") + "]";
    CHECK(anchored_listing(archive, &report) == expected);
    loomora_report_free(report);
}
