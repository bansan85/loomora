// Anchored nail set items (ADR 0048, format layer): the anchored.json text of a set, its strict
// reader, the entry name of a set, and the cross-item rules of the sets through check_anchored_sets
// (the image of a set exists, its name is unique among the sets of its image). Written before the
// code (test first), not run yet.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>

#include "../../include/loomora.h"
#include "format/item_json.hpp"
#include "format/model/anchored.hpp"
#include "format/project_editor.hpp"
#include "format/report.hpp"
#include "format/validate/validator.hpp"

using namespace loomora::format;
using namespace loomora::format::model;

namespace {

AnchoredSet make_set(std::uint32_t id, const std::string &name, std::uint32_t image) {
    AnchoredSet s;
    s.id = id;
    s.name = name;
    s.image = image;
    return s;
}

// The error that parsing `text` raises, or a FormatError with code 0 when the text is accepted.
FormatError parse_error(const std::string &text) {
    AnchoredSet item;
    try {
        parse_anchored_json(text, item);
    } catch (const FormatError &e) {
        return e;
    }
    return FormatError(0, "accepted");
}

std::string issue_code(const FormatError &e) {
    return e.has_issue() ? e.issue().code : std::string();
}

} // namespace

TEST_CASE("anchored.json keeps the members id, name and image in that order",
          "[format][anchored]") {
    CHECK(anchored_json(make_set(5, "Ring", 3)) == "{\"id\":5,\"name\":\"Ring\",\"image\":3}");
}

TEST_CASE("anchored.json written then read gives the same set", "[format][anchored]") {
    const AnchoredSet written = make_set(7, "Anneau \xc3\xa9t\xc3\xa9 \xe7\x8e\xaf", 4294967295u);
    AnchoredSet read;
    REQUIRE_NOTHROW(parse_anchored_json(anchored_json(written), read));
    CHECK(read.id == written.id);
    CHECK(read.name == written.name);
    CHECK(read.image == written.image);
}

TEST_CASE("anchored.json is read whatever the order of its members", "[format][anchored]") {
    AnchoredSet read;
    REQUIRE_NOTHROW(parse_anchored_json("{ \"image\": 3, \"name\": \"Ring\", \"id\": 5 }", read));
    CHECK(read.id == 5);
    CHECK(read.name == "Ring");
    CHECK(read.image == 3);
}

TEST_CASE("anchored.json refuses an unknown member", "[format][anchored]") {
    const FormatError e =
        parse_error("{\"id\":5,\"name\":\"Ring\",\"image\":3,\"colour\":\"red\"}");
    CHECK(e.code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(issue_code(e) == "foreign_member");
}

TEST_CASE("anchored.json refuses a missing member", "[format][anchored]") {
    CHECK(parse_error("{\"id\":5,\"name\":\"Ring\"}").code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(parse_error("{\"name\":\"Ring\",\"image\":3}").code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(parse_error("{\"id\":5,\"image\":3}").code() == LOOMORA_ERR_INVALID_ITEM);
}

TEST_CASE("anchored.json accepts a name of 256 bytes and refuses 257", "[format][anchored]") {
    AnchoredSet read;
    REQUIRE_NOTHROW(
        parse_anchored_json(anchored_json(make_set(1, std::string(256, 'a'), 1)), read));
    CHECK(read.name.size() == 256);

    const FormatError e = parse_error(anchored_json(make_set(1, std::string(257, 'a'), 1)));
    CHECK(e.code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(issue_code(e) == "schema.value");
}

TEST_CASE("anchored.json refuses a name that is not UTF-8", "[format][anchored]") {
    // A lone 0xFF byte inside the string.
    const FormatError e = parse_error("{\"id\":5,\"name\":\"R\xff\",\"image\":3}");
    CHECK(e.code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(e.has_issue());
}

TEST_CASE("anchored.json refuses an id of 0 and accepts the largest id", "[format][anchored]") {
    const FormatError e = parse_error("{\"id\":0,\"name\":\"Ring\",\"image\":3}");
    CHECK(e.code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(issue_code(e) == "schema.value");

    AnchoredSet read;
    REQUIRE_NOTHROW(parse_anchored_json("{\"id\":4294967295,\"name\":\"Ring\",\"image\":3}", read));
    CHECK(read.id == 4294967295u);
}

TEST_CASE("anchored.json refuses an image of 0", "[format][anchored]") {
    const FormatError e = parse_error("{\"id\":5,\"name\":\"Ring\",\"image\":0}");
    CHECK(e.code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(issue_code(e) == "schema.value");
}

TEST_CASE("the entry of an anchored set names its image and its set", "[format][anchored]") {
    CHECK(anchored_entry(3, 12) == "images/3/anchored/12/anchored.json");
}

TEST_CASE("two sets of one image with the same name are refused", "[format][anchored]") {
    std::map<std::uint32_t, AnchoredSet> sets;
    sets[1] = make_set(1, "Ring", 3);
    sets[2] = make_set(2, "Ring", 3);
    std::set<std::uint32_t> images;
    images.insert(3);

    Report report;
    check_anchored_sets(sets, images, report);
    REQUIRE(report.count() == 1);
    CHECK(report.at(0).severity == kError);
    CHECK(report.at(0).code == "anchored.duplicate_name");
    CHECK(report.at(0).entry == "images/3/anchored/2/anchored.json");
    CHECK(report.at(0).item_kind == kItemAnchored);
    CHECK(report.at(0).item_id == 2);
}

TEST_CASE("the same name in two different images is accepted", "[format][anchored]") {
    std::map<std::uint32_t, AnchoredSet> sets;
    sets[1] = make_set(1, "Ring", 3);
    sets[2] = make_set(2, "Ring", 4);
    std::set<std::uint32_t> images;
    images.insert(3);
    images.insert(4);

    Report report;
    check_anchored_sets(sets, images, report);
    CHECK(report.count() == 0);
}

TEST_CASE("a set whose image does not exist is refused", "[format][anchored]") {
    std::map<std::uint32_t, AnchoredSet> sets;
    sets[1] = make_set(1, "Ring", 3);
    std::set<std::uint32_t> images;
    images.insert(4);

    Report report;
    check_anchored_sets(sets, images, report);
    REQUIRE(report.count() == 1);
    CHECK(report.at(0).severity == kError);
    CHECK(report.at(0).code == "ref.missing");
    CHECK(report.at(0).item_kind == kItemAnchored);
    CHECK(report.at(0).item_id == 1);
}

namespace {

// The error that reading the add JSON `text` raises, or a FormatError with code 0 when it is
// accepted.
FormatError name_error(const std::string &text) {
    try {
        anchored_name_of_json(text);
    } catch (const FormatError &e) {
        return e;
    }
    return FormatError(0, "accepted");
}

} // namespace

TEST_CASE("the add of an anchored set reads its name from {id, name}", "[format][anchored]") {
    CHECK(anchored_name_of_json("{\"name\":\"Ring\"}") == "Ring");
    CHECK(anchored_name_of_json("{\"id\":9,\"name\":\"Ring\"}") == "Ring");
}

TEST_CASE("the add of an anchored set refuses the image member and a missing name",
          "[format][anchored]") {
    const FormatError image = name_error("{\"name\":\"Ring\",\"image\":3}");
    CHECK(image.code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(issue_code(image) == "foreign_member");
    const FormatError missing = name_error("{\"id\":9}");
    CHECK(missing.code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(issue_code(missing) == "schema.missing");
}

TEST_CASE("the add of an anchored set accepts a name of 256 bytes and refuses 257",
          "[format][anchored]") {
    CHECK(anchored_name_of_json("{\"name\":\"" + std::string(256, 'a') + "\"}").size() == 256);
    const FormatError e = name_error("{\"name\":\"" + std::string(257, 'a') + "\"}");
    CHECK(e.code() == LOOMORA_ERR_INVALID_ITEM);
    CHECK(issue_code(e) == "schema.value");
}

TEST_CASE("check_anchored refuses an empty name and a name over 256 bytes", "[format][anchored]") {
    Report empty;
    check_anchored(make_set(1, "", 1), "images/1/anchored/1/anchored.json", empty);
    REQUIRE(empty.count() == 1);
    CHECK(empty.at(0).severity == kError);
    CHECK(empty.at(0).code == "schema.missing");
    CHECK(empty.at(0).item_kind == kItemAnchored);
    CHECK(empty.at(0).item_id == 1);

    Report long_name;
    check_anchored(make_set(2, std::string(257, 'a'), 1), "images/1/anchored/2/anchored.json",
                   long_name);
    REQUIRE(long_name.count() == 1);
    CHECK(long_name.at(0).code == "schema.value");
}

TEST_CASE("check_anchored accepts a name of 256 bytes", "[format][anchored]") {
    Report report;
    check_anchored(make_set(1, std::string(256, 'a'), 1), "images/1/anchored/1/anchored.json",
                   report);
    CHECK(report.count() == 0);
}

TEST_CASE("an anchored entry is classified as the set of its image", "[format][anchored]") {
    const EntryClass c = classify_entry("images/3/anchored/12/anchored.json");
    CHECK(c.role == kRoleAnchoredJson);
    CHECK(c.id == 12);
    CHECK(c.parent == 3);
    CHECK(classify_entry("images/3/anchored/12/other.json").role == kRoleUnknown);
}
