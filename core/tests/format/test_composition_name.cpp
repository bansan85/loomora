// The name of a composition in compute.json (spec 012, FR-023 and FR-024, research R6, data-model.md, section
// Composition): through loomora_jobs_validate, the name is required (not empty), it has at most 256 characters
// counted in Unicode code points (not in bytes, as maxLength of compute.schema.json), and it is unique in the
// project. The check reads the candidate only, the whole compute.json that the UI sends. A name that another
// composition of the candidate uses is refused with the code composition.duplicate_name, the field
// compositions.<id>.name, and the reason "a composition of the project already has this name". A composition is
// compared with the others, not with itself, so a rename to its own name is accepted. A name used only in another
// project file, or only by a stored composition that the candidate does not hold, is accepted. Through the public
// C API only.
// Tagged [jobs][composition_name].
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../basic_project.hpp"

namespace {

// The geometry and the adjustments of a complete composition, as the valid composition of test_jobs.cpp, and a fill
// of the outline (a complete composition holds its fill, spec 011, section H). The picture is 64 x 64 px.
const char kGeometry[] =
    "\"geometry\":{\"rotation\":90,\"flip_horizontal\":false,\"flip_vertical\":false,"
    "\"zoom\":120,\"pan\":{\"x\":0.05,\"y\":-0.02},"
    "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0.8,\"height\":0.8},"
    "\"fit\":\"circular\",\"centring\":\"subject\"}";
const char kAdjustments[] =
    "\"adjustments\":{\"brightness\":10,\"contrast\":0,\"gamma\":1,\"blur\":0,"
    "\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\"}";
const char kFill[] = "\"fill\":{\"placement\":\"outline\",\"count\":200,\"seed\":\"0123456789abcdef\"}";

// A project of basic_project: one 500 mm support with its layout "Circle 200", and a 64 x 64 px picture.
struct Project {
    loomora_editor *editor;
    uint32_t frame;
    uint32_t layout;
    uint32_t image;

    Project() : editor(NULL), frame(0), layout(0), image(0) {
        REQUIRE(basic_project::create(&editor) == 0);
        REQUIRE(basic_project::add_frame_and_layout(editor, &frame, &layout) == 0);
        REQUIRE(basic_project::add_image(editor, &image, 64) == 0);
    }
    ~Project() { loomora_editor_close(editor); }

    // A complete composition named by the JSON string `name_json`, over the support, the layout and the picture.
    std::string composition(const std::string &name_json) const {
        return "{\"name\":" + name_json + ",\"frame\":" + basic_project::num(frame) +
               ",\"layout\":" + basic_project::num(layout) + ",\"image\":" + basic_project::num(image) + "," +
               kGeometry + "," + kAdjustments + "," + kFill + "}";
    }

  private:
    Project(const Project &);
    Project &operator=(const Project &);
};

// compute.json with the compositions `members` (the text between their braces) and next_composition_id `next`.
std::string document(const std::string &members, uint32_t next) {
    return "{\"version\":1,\"next_composition_id\":" + basic_project::num(next) + ",\"compositions\":{" + members +
           "}}";
}

std::string quoted(const std::string &s) { return "\"" + s + "\""; }
std::string ascii(std::size_t n) { return std::string(n, 'a'); }
// `n` copies of `unit`, a UTF-8 character.
std::string repeat(const std::string &unit, std::size_t n) {
    std::string s;
    for (std::size_t i = 0; i < n; ++i)
        s += unit;
    return s;
}
const char kAcute[] = "\xc3\xa9";                 // U+00E9, two bytes
const char kEmoji[] = "\xf0\x9f\x98\x80";         // U+1F600, four bytes

// What loomora_jobs_validate gave back: the status (the length of the normalised JSON, or a negative code), the
// normalised text, and the issues of the report as "severity|code|kind|id|message" lines.
struct Validated {
    int64_t status;
    std::string json;
    std::vector<std::string> issues;
    Validated() : status(0) {}
};

std::string report_text(const loomora_report *r, std::size_t i, int32_t field) {
    const int64_t n = loomora_report_text(r, i, field, NULL, 0);
    REQUIRE(n >= 0);
    std::string s(static_cast<std::size_t>(n), '\0');
    if (n > 0)
        REQUIRE(loomora_report_text(r, i, field, reinterpret_cast<uint8_t *>(&s[0]), s.size()) == n);
    return s;
}

Validated validate(const loomora_editor *e, const std::string &text) {
    Validated v;
    loomora_report *r = NULL;
    v.status = loomora_jobs_validate(text.c_str(), e, NULL, 0, &r);
    if (v.status >= 0) {
        std::string out(static_cast<std::size_t>(v.status), '\0');
        loomora_report *again = NULL;
        REQUIRE(loomora_jobs_validate(text.c_str(), e, reinterpret_cast<uint8_t *>(&out[0]), out.size(), &again) ==
                v.status);
        v.json = out;
        loomora_report_free(again);
    }
    REQUIRE(r != NULL);
    const int64_t n = loomora_report_count(r);
    for (int64_t i = 0; i < n; ++i) {
        int32_t severity = 0;
        int32_t kind = 0;
        uint32_t id = 0;
        REQUIRE(loomora_report_issue(r, static_cast<std::size_t>(i), &severity, &kind, &id) == 0);
        v.issues.push_back(std::to_string(severity) + "|" + report_text(r, static_cast<std::size_t>(i), 1) + "|" +
                           std::to_string(kind) + "|" + std::to_string(id) + "|" +
                           report_text(r, static_cast<std::size_t>(i), 3));
    }
    loomora_report_free(r);
    return v;
}

// The fields of an issue line: the code, and the message after the four separators.
std::string code_of(const std::string &issue) {
    const std::size_t first = issue.find('|');
    const std::size_t second = issue.find('|', first + 1);
    return issue.substr(first + 1, second - first - 1);
}

std::string message_of(const std::string &issue) {
    std::size_t at = 0;
    for (int i = 0; i < 4; ++i) {
        at = issue.find('|', at);
        if (at == std::string::npos)
            return std::string();
        ++at;
    }
    return issue.substr(at);
}

bool is_error(const std::string &issue) { return issue.compare(0, 2, "2|") == 0; }

std::size_t error_count(const Validated &v) {
    std::size_t n = 0;
    for (std::size_t i = 0; i < v.issues.size(); ++i)
        n += is_error(v.issues[i]) ? 1 : 0;
    return n;
}

// True when an error of `v` has the code `code` and a message that begins with `field`.
bool refused_with(const Validated &v, const std::string &code, const std::string &field) {
    for (std::size_t i = 0; i < v.issues.size(); ++i) {
        const std::string &issue = v.issues[i];
        if (is_error(issue) && code_of(issue) == code && message_of(issue).compare(0, field.size(), field) == 0)
            return true;
    }
    return false;
}

// True when an error of `v` has a message that begins with `field`.
bool refused_at(const Validated &v, const std::string &field) {
    for (std::size_t i = 0; i < v.issues.size(); ++i)
        if (is_error(v.issues[i]) && message_of(v.issues[i]).compare(0, field.size(), field) == 0)
            return true;
    return false;
}

// Refused with LOOMORA_ERR_INVALID_ITEM, and an error whose message begins with `field`.
void refuse_at(const loomora_editor *e, const std::string &text, const std::string &field) {
    INFO("expected a refusal beginning with '" << field << "' for " << text);
    const Validated v = validate(e, text);
    CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(refused_at(v, field));
}

// Refused with LOOMORA_ERR_INVALID_ITEM and the code composition.duplicate_name, at `field`, with the reason.
void refuse_duplicate(const loomora_editor *e, const std::string &text, const std::string &field) {
    INFO("expected a duplicate-name refusal at '" << field << "' for " << text);
    const Validated v = validate(e, text);
    CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(refused_with(v, "composition.duplicate_name", field));
    bool reason = false;
    for (std::size_t i = 0; i < v.issues.size(); ++i)
        reason = reason || (is_error(v.issues[i]) &&
                            message_of(v.issues[i]).find("a composition of the project already has this name") !=
                                std::string::npos);
    CHECK(reason);
}

void accept(const loomora_editor *e, const std::string &text) {
    INFO("expected acceptance of " << text);
    const Validated v = validate(e, text);
    CHECK(v.status >= 0);
    CHECK(error_count(v) == 0);
}

// Validates `text` and stores its normalised text as the compute.json of `e`: the order of the page (validate, then
// store). The text must be accepted.
void store(loomora_editor *e, const std::string &text) {
    const Validated v = validate(e, text);
    REQUIRE(v.status >= 0);
    REQUIRE(error_count(v) == 0);
    REQUIRE(loomora_editor_set_compute(e, reinterpret_cast<const uint8_t *>(v.json.data()), v.json.size()) == 0);
}

} // namespace

TEST_CASE("test_composition_name_empty_is_refused", "[jobs][composition_name]") {
    Project p;
    refuse_at(p.editor, document("\"1\":" + p.composition("\"\""), 2), "compositions.1.name");
    refuse_at(p.editor, document("\"1\":" + p.composition("1"), 2), "compositions.1.name");
    refuse_at(p.editor, document("\"1\":" + p.composition("null"), 2), "compositions.1.name");
}

TEST_CASE("test_composition_name_counts_unicode_characters", "[jobs][composition_name]") {
    Project p;
    // 256 characters are accepted whatever their size in bytes: 256 ASCII, 256 two-byte, 256 four-byte characters.
    accept(p.editor, document("\"1\":" + p.composition(quoted(ascii(256))), 2));
    accept(p.editor, document("\"1\":" + p.composition(quoted(repeat(kAcute, 256))), 2)); // 512 bytes
    accept(p.editor, document("\"1\":" + p.composition(quoted(repeat(kEmoji, 256))), 2)); // 1024 bytes
    // 257 characters are refused, whatever their size in bytes.
    refuse_at(p.editor, document("\"1\":" + p.composition(quoted(ascii(257))), 2), "compositions.1.name");
    refuse_at(p.editor, document("\"1\":" + p.composition(quoted(repeat(kAcute, 257))), 2), "compositions.1.name");
    refuse_at(p.editor, document("\"1\":" + p.composition(quoted(repeat(kEmoji, 257))), 2), "compositions.1.name");
}

TEST_CASE("test_composition_name_used_by_stored_composition_is_refused", "[jobs][composition_name]") {
    Project p;
    store(p.editor, document("\"1\":" + p.composition("\"Portrait\""), 2));
    // A new composition that takes the name of the stored one.
    refuse_duplicate(p.editor,
                     document("\"1\":" + p.composition("\"Portrait\"") + ",\"2\":" + p.composition("\"Portrait\""), 3),
                     "compositions.2.name");
    // Another name is accepted, and the stored composition keeps its own name.
    accept(p.editor, document("\"1\":" + p.composition("\"Portrait\"") + ",\"2\":" + p.composition("\"Landscape\""), 3));
}

TEST_CASE("test_composition_rename_to_stored_name_is_refused", "[jobs][composition_name]") {
    Project p;
    store(p.editor, document("\"1\":" + p.composition("\"Portrait\"") + ",\"2\":" + p.composition("\"Landscape\""), 3));
    // The composition 2 takes the name of the composition 1.
    refuse_duplicate(p.editor,
                     document("\"1\":" + p.composition("\"Portrait\"") + ",\"2\":" + p.composition("\"Portrait\""), 3),
                     "compositions.2.name");
    // A composition keeps its own name, unchanged or renamed to the same text.
    accept(p.editor, document("\"1\":" + p.composition("\"Portrait\"") + ",\"2\":" + p.composition("\"Landscape\""), 3));
    accept(p.editor, document("\"1\":" + p.composition("\"Portrait\""), 3));
}

TEST_CASE("test_composition_name_is_free_after_delete_is_stored", "[jobs][composition_name]") {
    Project p;
    store(p.editor, document("\"1\":" + p.composition("\"Portrait\"") + ",\"2\":" + p.composition("\"Landscape\""), 3));
    const std::string recreated =
        document("\"2\":" + p.composition("\"Landscape\"") + ",\"3\":" + p.composition("\"Portrait\""), 4);
    // The composition 1 is still stored, but the candidate does not hold it: the name is free.
    accept(p.editor, recreated);
    // Deleting the composition 1 and storing the compute.json keeps the name free.
    store(p.editor, document("\"2\":" + p.composition("\"Landscape\""), 3));
    accept(p.editor, recreated);
}

TEST_CASE("test_composition_name_used_in_another_project_file_is_accepted", "[jobs][composition_name]") {
    Project first;
    store(first.editor, document("\"1\":" + first.composition("\"Portrait\""), 2));
    // The second project file holds no composition of that name, so the name is free there.
    Project second;
    accept(second.editor, document("\"1\":" + second.composition("\"Portrait\""), 2));
}
