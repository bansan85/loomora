// loomora_editor_set_compute (ADR 0029): the official entry compute.json that stores the compute parameters. Set,
// replace and remove; text that is not well-formed JSON is refused with LOOMORA_ERR_INVALID; the entry survives a save,
// a reopen for edit and a save again; kept by a light export and by a full one; setting it removes no result. Names
// that are not x-<namespace>/<path> are refused by loomora_editor_set_extension. Everything goes through the public C API.
// The loomora_jobs_validate cases (T016: the frozen schema of ADR 0025, ranges, closed token lists, edge /
// density / mesh rules, pruned ids, unknown members kept) follow, on the same public C API, then the cases of
// ADR 0028 (targets and computed_name, the pattern and algorithm objects, seed, compare_strategies, the item ids,
// spools and result_name of compute_path, and the defaults an old file is read with), then the cases of ADR 0033
// (count and seed of compute_nails, image by placement, the threshold rule for both detectors, the minimum distance).
// Then the cases of spec 007 (compositions in compute.json, T006 and T035), then the cases of spec 010 (the pairing
// member of compute_path, and a layout motif seen by a vector request, T009), at the end of the file.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../multi_project.hpp"
#include "../format/fs_test_util.hpp"

using basic_project::Bytes;

namespace {

const char kName[] = "x-acme/jobs.json"; // a third-party name for set_extension
const char kCompute[] = "compute.json";
const char kJobs1[] = "{\"version\":1,\"jobs\":[]}";
const char kJobs2[] = "{\"version\":1,\"jobs\":[{\"name\":\"a\"}],\"extra\":true}";

const int32_t kKinds[5] = {LOOMORA_KIND_FRAME, LOOMORA_KIND_LAYOUT, LOOMORA_KIND_IMAGE, LOOMORA_KIND_SPOOL,
                           LOOMORA_KIND_RESULT};

int32_t collect(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *b = static_cast<Bytes *>(user);
    b->insert(b->end(), data, data + len);
    return 0;
}

const std::uint8_t *u8(const char *s) { return reinterpret_cast<const std::uint8_t *>(s); }

int32_t set(loomora_editor *e, const char *name, const char *text) {
    return loomora_editor_set_extension(e, name, text == nullptr ? nullptr : u8(text),
                                        text == nullptr ? 0 : std::strlen(text));
}

// The official entry compute.json (ADR 0029): a null text removes it.
int32_t set_compute(loomora_editor *e, const char *text) {
    return loomora_editor_set_compute(e, text == nullptr ? nullptr : u8(text), text == nullptr ? 0 : std::strlen(text));
}

// An archive opened with the reader.
struct Opened {
    Bytes bytes;
    loomora_project *p;
    explicit Opened(const Bytes &b) : bytes(b), p(nullptr) {
        REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), nullptr, nullptr, &p, nullptr) == 0);
    }
    ~Opened() { loomora_project_close(p); }
    bool has(const char *entry) const { return loomora_project_entry_size(p, entry) >= 0; }
    std::string text(const char *entry) const {
        const int64_t n = loomora_project_entry_size(p, entry);
        REQUIRE(n >= 0);
        std::string s(static_cast<std::size_t>(n), '\0');
        if (n > 0)
            REQUIRE(loomora_project_read_entry(p, entry, 0, reinterpret_cast<std::uint8_t *>(&s[0]), s.size()) == n);
        return s;
    }
    std::vector<std::uint32_t> ids(int32_t kind) const {
        const int64_t n = loomora_project_ids(p, kind, nullptr, 0);
        REQUIRE(n >= 0);
        std::vector<std::uint32_t> v(static_cast<std::size_t>(n) + 1);
        REQUIRE(loomora_project_ids(p, kind, &v[0], static_cast<std::size_t>(n)) == n);
        v.resize(static_cast<std::size_t>(n));
        return v;
    }
};

Bytes save_memory(loomora_editor *e) {
    Bytes out;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect, &out, nullptr) == 0);
    return out;
}

Bytes export_memory(const loomora_project *p, int32_t profile) {
    Bytes out;
    REQUIRE(loomora_project_export_stream(p, profile, nullptr, 0, basic_project::kModifiedAt, 0, collect, &out,
                                          nullptr) == 0);
    return out;
}

// Every (kind, id) of the editor's saved state, then what removing each item would remove.
std::string state_of(loomora_editor *e) {
    const Opened s(save_memory(e));
    std::string out;
    for (int k = 0; k < 5; ++k) {
        const std::vector<std::uint32_t> ids = s.ids(kKinds[k]);
        out += "k" + std::to_string(kKinds[k]) + ":" + std::to_string(ids.size()) + ";";
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const int64_t n = loomora_editor_dependents(e, kKinds[k], ids[i], LOOMORA_OP_REMOVE, nullptr, 0);
            REQUIRE(n >= 0);
            std::vector<std::uint32_t> flat(static_cast<std::size_t>(2 * n) + 2);
            REQUIRE(loomora_editor_dependents(e, kKinds[k], ids[i], LOOMORA_OP_REMOVE, &flat[0],
                                              static_cast<std::size_t>(n)) == n);
            out += std::to_string(ids[i]) + "->";
            for (int64_t j = 0; j < 2 * n; ++j)
                out += std::to_string(flat[static_cast<std::size_t>(j)]) + ",";
            out += ";";
        }
    }
    return out;
}

} // namespace

TEST_CASE("jobs: a name that is not x-<namespace>/<path> is refused", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const char *const bad[] = {"jobs.json",      "loomora/jobs.json",    "y-loomora/jobs.json",  "x-",
                               "x-loomora",      "x-loomora/",           "x-/jobs.json",         "/x-loomora/jobs.json",
                               "x-loomora/../a", "x-loomora\\a.json",    "manifest.json",        "frames/1/frame.json"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("name " << bad[i]);
        CHECK(set(e, bad[i], kJobs1) == LOOMORA_ERR_INVALID);
        CHECK(set(e, bad[i], nullptr) == LOOMORA_ERR_INVALID);
    }
    CHECK(loomora_editor_set_extension(e, nullptr, u8(kJobs1), std::strlen(kJobs1)) == LOOMORA_ERR_INVALID);
    CHECK(loomora_editor_set_extension(nullptr, kName, u8(kJobs1), std::strlen(kJobs1)) == LOOMORA_ERR_INVALID);
    CHECK(loomora_editor_set_extension(e, kName, nullptr, 3) == LOOMORA_ERR_INVALID);
    {
        const Opened s(save_memory(e)); // nothing was staged by the refused calls
        CHECK_FALSE(s.has(kName));
    }
    loomora_editor_close(e);
}

TEST_CASE("compute.json: survives a save, a reopen for edit and a second save", "[jobs]") {
    fstest::ScratchDir dir("jobs");
    const std::string path = dir.file("a.loomora");
    const std::string path2 = dir.file("b.loomora");
    {
        loomora_editor *e = nullptr;
        REQUIRE(multi_project::build_small(&e, nullptr) == 0);
        REQUIRE(set_compute(e, kJobs1) == 0);
        REQUIRE(loomora_editor_save_path(e, path.c_str(), basic_project::kModifiedAt, 0, nullptr, nullptr, nullptr) == 0);
        loomora_editor_close(e);
    }
    {
        loomora_project *p = nullptr;
        REQUIRE(loomora_project_open_path(path.c_str(), nullptr, nullptr, &p, nullptr) == 0);
        const int64_t n = loomora_project_entry_size(p, kCompute);
        REQUIRE(n == static_cast<int64_t>(std::strlen(kJobs1)));
        std::string s(static_cast<std::size_t>(n), '\0');
        REQUIRE(loomora_project_read_entry(p, kCompute, 0, reinterpret_cast<std::uint8_t *>(&s[0]), s.size()) == n);
        CHECK(s == kJobs1);
        loomora_project_close(p);
    }
    loomora_editor *e = nullptr;
    REQUIRE(loomora_editor_open_path(path.c_str(), nullptr, nullptr, &e, nullptr) == 0);
    {
        const Opened s(save_memory(e)); // kept and copied on rewrite
        REQUIRE(s.has(kCompute));
        CHECK(s.text(kCompute) == kJobs1);
    }
    REQUIRE(set_compute(e, kJobs2) == 0); // replaces the entry kept from the opened file
    REQUIRE(loomora_editor_save_path(e, path2.c_str(), basic_project::kModifiedAt, 0, nullptr, nullptr, nullptr) == 0);
    {
        loomora_project *p = nullptr;
        REQUIRE(loomora_project_open_path(path2.c_str(), nullptr, nullptr, &p, nullptr) == 0);
        const int64_t n = loomora_project_entry_size(p, kCompute);
        REQUIRE(n == static_cast<int64_t>(std::strlen(kJobs2)));
        loomora_project_close(p);
    }
    REQUIRE(set_compute(e, nullptr) == 0); // removes the entry kept from the opened file
    {
        const Opened s(save_memory(e));
        CHECK_FALSE(s.has(kCompute));
    }
    loomora_editor_close(e);
}

TEST_CASE("jobs: set_extension refuses the reserved x-loomora/ namespace", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const char *const reserved[] = {"x-loomora/jobs.json", "x-loomora/anything", "x-loomora/a/b.bin"};
    for (std::size_t i = 0; i < sizeof reserved / sizeof reserved[0]; ++i) {
        INFO("name " << reserved[i]);
        CHECK(set(e, reserved[i], kJobs1) == LOOMORA_ERR_INVALID);
        CHECK(set(e, reserved[i], nullptr) == LOOMORA_ERR_INVALID);
    }
    {
        const Opened s(save_memory(e)); // nothing was staged by the refused calls
        CHECK_FALSE(s.has("x-loomora/jobs.json"));
        CHECK_FALSE(s.has("x-loomora/anything"));
        CHECK_FALSE(s.has(kCompute));
    }
    REQUIRE(set(e, kName, kJobs1) == 0); // a third-party namespace stays accepted
    {
        const Opened s(save_memory(e));
        CHECK(s.text(kName) == kJobs1);
    }
    loomora_editor_close(e);
}

TEST_CASE("compute.json: stored, read back, replaced and removed", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    {
        const Opened s(save_memory(e));
        CHECK_FALSE(s.has(kCompute)); // without the entry the project has no compute parameters
    }
    REQUIRE(set_compute(e, kJobs1) == 0);
    {
        const Opened s(save_memory(e));
        REQUIRE(s.has(kCompute));
        CHECK(s.text(kCompute) == kJobs1);
    }
    REQUIRE(set_compute(e, kJobs2) == 0); // replace
    {
        const Opened s(save_memory(e));
        CHECK(s.text(kCompute) == kJobs2);
    }
    REQUIRE(set_compute(e, nullptr) == 0); // an empty data (null, length 0) removes it
    {
        const Opened s(save_memory(e));
        CHECK_FALSE(s.has(kCompute));
    }
    CHECK(set_compute(e, nullptr) == 0); // removing an absent entry is not an error
    loomora_editor_close(e);
}

TEST_CASE("compute.json: a text that is not well-formed JSON is refused", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    REQUIRE(set_compute(e, kJobs1) == 0);
    const char *const bad[] = {"", "{", "{\"version\":1,}", "[1,2", "not json", "{\"version\":1} x"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("text " << bad[i]);
        CHECK(set_compute(e, bad[i]) == LOOMORA_ERR_INVALID);
    }
    CHECK(loomora_editor_set_compute(e, nullptr, 3) == LOOMORA_ERR_INVALID);
    CHECK(loomora_editor_set_compute(nullptr, u8(kJobs1), std::strlen(kJobs1)) == LOOMORA_ERR_INVALID);
    {
        const Opened s(save_memory(e)); // the refused calls staged nothing: the earlier text is still the entry
        CHECK(s.text(kCompute) == kJobs1);
    }
    loomora_editor_close(e);
}

TEST_CASE("compute.json: kept by a light export and by a full one", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    REQUIRE(set_compute(e, kJobs1) == 0);
    const Opened full(save_memory(e));
    loomora_editor_close(e);
    REQUIRE(full.has(kCompute));

    const Opened light(export_memory(full.p, LOOMORA_PROFILE_LIGHT));
    REQUIRE(light.has(kCompute));
    CHECK(light.text(kCompute) == kJobs1);
    const Opened again(export_memory(full.p, LOOMORA_PROFILE_FULL));
    REQUIRE(again.has(kCompute));
    CHECK(again.text(kCompute) == kJobs1);
}

TEST_CASE("compute.json: setting the entry removes no result", "[jobs]") {
    loomora_editor *e = nullptr;
    REQUIRE(multi_project::build_small(&e, nullptr) == 0);
    const std::string before = state_of(e);
    {
        const Opened s(save_memory(e));
        REQUIRE(s.ids(LOOMORA_KIND_RESULT).size() > 0);
    }
    REQUIRE(set_compute(e, kJobs1) == 0);
    CHECK(state_of(e) == before);
    REQUIRE(set_compute(e, kJobs2) == 0);
    CHECK(state_of(e) == before);
    REQUIRE(set_compute(e, nullptr) == 0);
    CHECK(state_of(e) == before);
    loomora_editor_close(e);
}

// ---- loomora_jobs_validate (T016, ADR 0025) -------------------------------------------------------------

namespace {

// What loomora_jobs_validate gave back: the status (length of the normalised JSON or a negative code), the
// normalised text and the issues of the report as "severity|code|kind|id|message" lines.
struct Validated {
    int64_t status;
    std::string json;
    std::vector<std::string> issues;
    std::size_t warnings;
    std::size_t errors;
    Validated() : status(0), warnings(0), errors(0) {}
    bool mentions(const std::string &text) const {
        for (std::size_t i = 0; i < issues.size(); ++i)
            if (issues[i].find(text) != std::string::npos)
                return true;
        return false;
    }
};

std::string report_text(const loomora_report *r, std::size_t i, int32_t field) {
    const int64_t n = loomora_report_text(r, i, field, nullptr, 0);
    REQUIRE(n >= 0);
    std::string s(static_cast<std::size_t>(n), '\0');
    if (n > 0)
        REQUIRE(loomora_report_text(r, i, field, reinterpret_cast<std::uint8_t *>(&s[0]), s.size()) == n);
    return s;
}

Validated validate(const loomora_editor *e, const std::string &text) {
    Validated v;
    loomora_report *r = nullptr;
    v.status = loomora_jobs_validate(text.c_str(), e, nullptr, 0, &r);
    if (v.status >= 0) {
        std::string out(static_cast<std::size_t>(v.status), '\0');
        loomora_report *r2 = nullptr;
        REQUIRE(loomora_jobs_validate(text.c_str(), e, reinterpret_cast<std::uint8_t *>(&out[0]), out.size(), &r2) ==
                v.status);
        v.json = out;
        loomora_report_free(r2);
    }
    REQUIRE(r != nullptr);
    const int64_t n = loomora_report_count(r);
    for (int64_t i = 0; i < n; ++i) {
        int32_t severity = 0, kind = 0;
        std::uint32_t id = 0;
        REQUIRE(loomora_report_issue(r, static_cast<std::size_t>(i), &severity, &kind, &id) == 0);
        (severity == 1 ? v.warnings : v.errors) += 1;
        v.issues.push_back(std::to_string(severity) + "|" + report_text(r, static_cast<std::size_t>(i), 1) + "|" +
                           std::to_string(kind) + "|" + std::to_string(id) + "|" +
                           report_text(r, static_cast<std::size_t>(i), 3));
    }
    loomora_report_free(r);
    return v;
}

std::string replaced(std::string text, const std::string &from, const std::string &to) {
    const std::size_t at = text.find(from);
    REQUIRE(at != std::string::npos);
    text.replace(at, from.size(), to);
    return text;
}

// `text` with the first occurrence of `from` after the compute_path object replaced by `to`.
std::string in_path(const std::string &text, const std::string &from, const std::string &to) {
    const std::size_t start = text.find("\"compute_path\"");
    REQUIRE(start != std::string::npos);
    const std::size_t at = text.find(from, start);
    REQUIRE(at != std::string::npos);
    return text.substr(0, at) + to + text.substr(at + from.size());
}

// `text` with the member `object` (`"name":{...}`) added at the end of compute_path.
std::string add_to_path(const std::string &text, const std::string &object) {
    return in_path(text, "\"strategy\":\"sequential\"", "\"strategy\":\"sequential\"," + object);
}

std::string quoted(const std::string &s) { return "\"" + s + "\""; }
std::string ascii(std::size_t n) { return std::string(n, 'a'); }
// `n` times "é" (two bytes of UTF-8).
std::string utf8_e(std::size_t n) {
    std::string s;
    for (std::size_t i = 0; i < n; ++i)
        s += "\xc3\xa9";
    return s;
}

const char kEdge[] = ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}";
const char kDensity[] = ",\"density\":{\"method\":\"blue_noise\",\"percent\":40}";
const char kMesh[] = ",\"mesh\":{\"method\":\"adaptive_grid\",\"grid_spacing_mm\":10}";
// A targets member of a file written before spec 008: it is no longer written and is ignored when read.
const char kTargets[] = ",\"targets\":{\"outer\":true,\"exclusions\":false,\"interior\":false}";
const char kComputedName[] = ",\"computed_name\":\"Computed nails\"";
const char kSeedCompare[] = ",\"seed\":42,\"compare_strategies\":false";
// The stored count and seed of compute_nails (ADR 0033, point 1): both required.
const char kCountSeed[] = ",\"count\":200,\"seed\":\"0123456789abcdef\"";
// The motif object of a compute_nails motif placement (spec 011, data-model.md): a member of its own, beside edge.
const char kMotifObject[] = ",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5}}";

// The composition of the valid document (spec 007, ADR 0035), over the picture `image` of build_small. A picture of
// build_small is 8 x 8 px and a crop is at least 16 px of it, so the crop is 2.5 times the picture (20 px).
std::string valid_composition(const std::string &frame, const std::string &layout, const std::string &image) {
    return "{\"name\":\"Portrait\",\"frame\":" + frame + ",\"layout\":" + layout + ",\"image\":" + image +
           ",\"geometry\":{\"rotation\":90,\"flip_horizontal\":false,\"flip_vertical\":false,"
           "\"zoom\":120,\"pan\":{\"x\":0.05,\"y\":-0.02},"
           "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":2.5,\"height\":2.5},"
           "\"fit\":\"circular\",\"centring\":\"subject\"},"
           "\"adjustments\":{\"brightness\":10,\"contrast\":0,\"gamma\":1,\"blur\":0,"
           "\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\"}}";
}

// A complete valid document over the items of build_small: every member of the schema, placement "edge". Its
// composition 1 is the picture of the document (ADR 0044: the edge fill reads the picture).
struct Doc {
    multi_project::Ids ids;
    loomora_editor *e;
    Doc() : e(nullptr) { REQUIRE(multi_project::build_small(&e, &ids) == 0); }
    ~Doc() { loomora_editor_close(e); }
    std::string frame() const { return std::to_string(ids.frame_a); }
    std::string layout() const { return std::to_string(ids.layout_a1); }
    std::string image() const { return std::to_string(ids.image[0]); }
    std::string spool(int i) const { return std::to_string(ids.spool[i]); }
    std::string valid() const {
        return "{\"version\":1,\"network\":{\"mode\":\"local\"},\"layouts\":{\"" + layout() +
               "\":{\"min_distance_mm\":5,\"nail_diameter_mm\":2}},\"images\":{\"" + image() +
               "\":{\"adjustments\":{\"brightness\":10,\"contrast\":-5,\"gamma\":1.5,\"blur\":2,\"threshold\":128,"
               "\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\",\"type\":\"photograph\","
               "\"mode\":\"gray\"}}},\"compute_nails\":{\"frame\":" + frame() + ",\"layout\":" + layout() +
               ",\"image\":" + image() + ",\"placement\":\"edge\",\"composition\":1" + kEdge + kCountSeed + kComputedName +
               "},\"compute_path\":{\"mode\":\"photo\","
               "\"algorithm\":\"greedy\",\"fill_pattern\":\"none\",\"max_length_m\":500,"
               "\"error_threshold_pct\":5,\"start_nail\":null,\"line_count\":3000,"
               "\"string_diameter_mm\":0.5,\"contrast\":0,\"resolution\":\"standard\",\"engine\":\"auto\","
               "\"strategy\":\"sequential\",\"frame\":" + frame() + ",\"layout\":" + layout() + ",\"image\":" +
               image() + ",\"spools\":[" + spool(0) + "," + spool(1) + "],\"result_name\":\"Run 1\"" + kSeedCompare +
               "},\"next_composition_id\":2,\"compositions\":{\"1\":" + valid_composition(frame(), layout(), image()) +
               "}}";
    }
    // `valid()` with the first occurrence of `from` replaced by `to`.
    std::string with(const std::string &from, const std::string &to) const { return replaced(valid(), from, to); }
    // `valid()` with the placement and the edge object replaced.
    std::string placed(const char *placement, const std::string &objects) const {
        return replaced(with("\"placement\":\"edge\"", std::string("\"placement\":\"") + placement + "\""), kEdge,
                        objects);
    }
    // Checks that `text` is refused with LOOMORA_ERR_INVALID_ITEM and that the error names `field`.
    void refuse(const std::string &text, const std::string &field) const {
        INFO("expected a refusal naming '" << field << "' for " << text);
        const Validated v = validate(e, text);
        CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
        CHECK(v.errors >= 1);
        CHECK(v.mentions(field));
    }
    void accept(const std::string &text) const {
        INFO("expected acceptance of " << text);
        const Validated v = validate(e, text);
        CHECK(v.status >= 0);
        CHECK(v.errors == 0);
    }
};

// Checks that `text` is refused with LOOMORA_ERR_INVALID_ITEM and that the report carries the code `code`.
void refuse_code(const Doc &d, const std::string &text, const char *code) {
    INFO("expected a refusal with code " << code << " for " << text);
    const Validated v = validate(d.e, text);
    CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(v.mentions(code));
}

// `base` (a document of d.valid()) with its compute_nails placement set to `placement` and its edge object replaced by
// `object` (a member text with its leading comma, or empty).
std::string placed_on(const std::string &base, const char *placement, const std::string &object) {
    return replaced(replaced(base, "\"placement\":\"edge\"", std::string("\"placement\":\"") + placement + "\""), kEdge,
                    object);
}

} // namespace

TEST_CASE("jobs_validate: a valid document is accepted and normalised without change", "[jobs]") {
    Doc d;
    const Validated v = validate(d.e, d.valid());
    REQUIRE(v.status == static_cast<int64_t>(d.valid().size()));
    CHECK(v.json == d.valid());
    CHECK(v.issues.empty());
    d.accept("{\"version\":1}"); // every member except version is optional
    d.accept("{\"version\":1,\"network\":{\"mode\":\"local\"}}");
}

TEST_CASE("jobs_validate: the result is variable-size and the editor is left untouched", "[jobs]") {
    Doc d;
    const std::string text = d.valid();
    const std::string before = state_of(d.e);
    std::vector<std::uint8_t> buf(text.size() + 8, 0xAA);
    // Too small: the length needed is returned and nothing is written.
    CHECK(loomora_jobs_validate(text.c_str(), d.e, &buf[0], text.size() - 1, nullptr) ==
          static_cast<int64_t>(text.size()));
    CHECK(buf[0] == 0xAA);
    // Exactly enough: written, no NUL.
    CHECK(loomora_jobs_validate(text.c_str(), d.e, &buf[0], text.size(), nullptr) == static_cast<int64_t>(text.size()));
    CHECK(std::string(buf.begin(), buf.begin() + static_cast<std::ptrdiff_t>(text.size())) == text);
    CHECK(buf[text.size()] == 0xAA);
    // Arguments.
    CHECK(loomora_jobs_validate(nullptr, d.e, nullptr, 0, nullptr) == LOOMORA_ERR_INVALID);
    CHECK(loomora_jobs_validate(text.c_str(), nullptr, nullptr, 0, nullptr) == LOOMORA_ERR_INVALID);
    CHECK(loomora_jobs_validate(text.c_str(), d.e, nullptr, text.size(), nullptr) == LOOMORA_ERR_INVALID);
    // Validation stores nothing.
    CHECK(state_of(d.e) == before);
    const Opened s(save_memory(d.e));
    CHECK_FALSE(s.has(kCompute));
}

TEST_CASE("jobs_validate: version, structure and required members", "[jobs]") {
    Doc d;
    d.refuse("", "");
    d.refuse("[]", "");
    d.refuse("{}", "version");
    d.refuse("{\"version\":2}", "version");
    d.refuse("{\"version\":\"1\"}", "version");
    d.refuse("{\"version\":1.5}", "version");
    d.refuse("{\"version\":1,\"network\":{}}", "network.mode");
    d.refuse("{\"version\":1,\"network\":[]}", "network");
    d.refuse("{\"version\":1,\"layouts\":{\"" + d.layout() + "\":{\"nail_diameter_mm\":2}}}", "min_distance_mm");
    d.refuse("{\"version\":1,\"layouts\":{\"" + d.layout() + "\":{\"min_distance_mm\":5}}}", "nail_diameter_mm");
    d.refuse("{\"version\":1,\"images\":{\"" + d.image() + "\":{}}}", "adjustments");
    d.refuse(d.with("\"frame\":" + d.frame() + ",", ""), "compute_nails.frame");
    d.refuse(d.with("\"layout\":" + d.layout() + ",\"image\"", "\"image\""), "compute_nails.layout");
    d.refuse(d.with("\"image\":" + d.image() + ",\"placement\"", "\"placement\""), "compute_nails.image");
    d.refuse(d.with("\"placement\":\"edge\"", "\"x\":1"), "compute_nails.placement");
    const char *const members[] = {"\"mode\":\"photo\",",
                                   "\"algorithm\":\"greedy\",",
                                   "\"fill_pattern\":\"none\",",
                                   "\"max_length_m\":500,",
                                   "\"error_threshold_pct\":5,",
                                   "\"start_nail\":null,",
                                   "\"line_count\":3000,",
                                   "\"resolution\":\"standard\",",
                                   "\"engine\":\"auto\","};
    const char *const names[] = {"mode",       "algorithm",          "fill_pattern", "max_length_m",
                                 "error_threshold_pct", "start_nail", "line_count",   "resolution",
                                 "engine"};
    for (std::size_t i = 0; i < sizeof members / sizeof members[0]; ++i)
        d.refuse(d.with(members[i], ""), std::string("compute_path.") + names[i]);
    d.refuse(d.with(",\"strategy\":\"sequential\"", ""), "compute_path.strategy");
}

TEST_CASE("jobs_validate: compute_path string_diameter_mm is optional, and checked when present", "[jobs]") {
    // The string is the diameter of the spool of the job (research D15): a file without the member is accepted, and a
    // file that still holds it keeps the range of more than 0 up to 100 mm.
    Doc d;
    d.accept(d.with("\"string_diameter_mm\":0.5,", ""));
    d.refuse(d.with("\"string_diameter_mm\":0.5", "\"string_diameter_mm\":0"), "compute_path.string_diameter_mm");
    d.refuse(d.with("\"string_diameter_mm\":0.5", "\"string_diameter_mm\":100.5"), "compute_path.string_diameter_mm");
}

TEST_CASE("jobs_validate: compute_path contrast is optional, and checked when present", "[jobs]") {
    // The Compute path page no longer writes the contrast, and the computation does not use it (ADR 0039): a file
    // without the member is accepted, and a file that still holds it keeps the range from -100 to 100.
    Doc d;
    d.accept(d.with("\"contrast\":0,", ""));
    d.accept(d.with("\"contrast\":0", "\"contrast\":-100"));
    d.accept(d.with("\"contrast\":0", "\"contrast\":100"));
    d.refuse(d.with("\"contrast\":0", "\"contrast\":-100.5"), "compute_path.contrast");
    d.refuse(d.with("\"contrast\":0", "\"contrast\":100.5"), "compute_path.contrast");
}

TEST_CASE("jobs_validate: a compute_path without transparency is accepted", "[jobs]") {
    // The opacity of a job is the spool's: compute_path has no transparency member.
    Doc d;
    CHECK(d.valid().find("\"transparency\"") == std::string::npos);
    const Validated v = validate(d.e, d.valid());
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 0);
    CHECK(v.json == d.valid());
}

TEST_CASE("jobs_validate: a compute_path transparency is kept as an unknown member, never read", "[jobs]") {
    // A file written before the rule still holds the member: it is kept as it is, and none of its values is refused.
    Doc d;
    const char *const values[] = {"0.2", "0.0005", "1.5", "\"none\""};
    for (std::size_t i = 0; i < sizeof values / sizeof values[0]; ++i) {
        INFO("transparency " << values[i]);
        const std::string text = d.with("\"line_count\":3000,",
                                        std::string("\"line_count\":3000,\"transparency\":") + values[i] + ",");
        const Validated v = validate(d.e, text);
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(v.warnings == 0);
        CHECK(v.json == text);
    }
    // It survives the whole path: validate, store, save and reopen.
    const std::string text = d.with("\"line_count\":3000,", "\"line_count\":3000,\"transparency\":0.2,");
    REQUIRE(set_compute(d.e, validate(d.e, text).json.c_str()) == 0);
    const Opened s(save_memory(d.e));
    CHECK(s.text(kCompute) == text);
}

TEST_CASE("jobs_validate: network.mode accepts only local", "[jobs]") {
    Doc d;
    d.refuse(d.with("\"local\"", "\"remote\""), "network.mode");
    d.refuse(d.with("\"local\"", "\"Local\""), "network.mode");
    d.refuse(d.with("\"local\"", "\"\""), "network.mode");
    d.refuse(d.with("\"local\"", "1"), "network.mode");
    d.refuse(d.with("\"local\"", "null"), "network.mode");
}

TEST_CASE("jobs_validate: engine and strategy are closed lists", "[jobs]") {
    Doc d;
    const char *const engines[] = {"auto", "cpu", "gpu"};
    for (int i = 0; i < 3; ++i)
        d.accept(d.with("\"engine\":\"auto\"", std::string("\"engine\":\"") + engines[i] + "\""));
    const char *const bad_engines[] = {"\"CPU\"", "\"npu\"", "\"\"", "\"cpu \"", "1", "true", "null"};
    for (int i = 0; i < 7; ++i)
        d.refuse(d.with("\"engine\":\"auto\"", std::string("\"engine\":") + bad_engines[i]), "compute_path.engine");
    d.accept(d.with("\"sequential\"", "\"interleaved\""));
    const char *const bad_strategies[] = {"\"parallel\"", "\"Sequential\"", "\"\"", "0", "null"};
    for (int i = 0; i < 5; ++i)
        d.refuse(d.with("\"strategy\":\"sequential\"", std::string("\"strategy\":") + bad_strategies[i]),
                 "compute_path.strategy");
}

TEST_CASE("jobs_validate: every other token list is closed", "[jobs]") {
    Doc d;
    struct Row {
        const char *key;     // `"name":` as in the valid document
        const char *current; // its value there
        const char *field;   // the field a refusal names
        const char *good[5];
        const char *bad[3];
    };
    const Row rows[] = {
        {"\"type\":", "\"photograph\"", "adjustments.type", {"solid_shapes", "photograph", nullptr, nullptr, nullptr},
         {"photo", "Photograph", "free"}},
        {"\"mode\":", "\"gray\"", "adjustments.mode", {"gray", "color", nullptr, nullptr, nullptr},
         {"grey", "colour", "zzzz"}},
        {"\"invert_mode\":", "\"auto\"", "adjustments.invert_mode", {"auto", "manual", nullptr, nullptr, nullptr},
         {"on", "Auto", ""}},
        {"\"mode\":", "\"photo\"", "compute_path.mode", {"photo", "vector", nullptr, nullptr, nullptr},
         {"greedy", "Photo", "a"}},
        {"\"algorithm\":", "\"greedy\"", "compute_path.algorithm",
         {"greedy", "least_squares", "metaheuristic", nullptr, nullptr}, {"genetic", "Greedy", "photo"}},
        {"\"fill_pattern\":", "\"none\"", "compute_path.fill_pattern",
         {"none", "hatching", "triangulation", "polygonal_patterns", "eulerian_path"}, {"dots", "polygonal patterns", "a"}},
        {"\"resolution\":", "\"standard\"", "compute_path.resolution",
         {"standard", "high_quality", "low_memory", nullptr, nullptr}, {"ultra", "High_Quality", "1px"}},
    };
    for (std::size_t r = 0; r < sizeof rows / sizeof rows[0]; ++r) {
        const std::string from = std::string(rows[r].key) + rows[r].current;
        // "mode" is two fields: the second row of it is the one of compute_path, found after the first.
        const bool path_mode = std::string(rows[r].field) == "compute_path.mode";
        auto swap = [&](const std::string &value) {
            const std::string text = d.valid();
            const std::size_t at = text.find(from, path_mode ? text.find("\"compute_path\"") : 0);
            REQUIRE(at != std::string::npos);
            return text.substr(0, at) + rows[r].key + value + text.substr(at + from.size());
        };
        for (int g = 0; g < 5 && rows[r].good[g] != nullptr; ++g)
            d.accept(swap(std::string("\"") + rows[r].good[g] + "\""));
        for (int b = 0; b < 3; ++b)
            d.refuse(swap(std::string("\"") + rows[r].bad[b] + "\""), rows[r].field);
        d.refuse(swap("5"), rows[r].field);
        d.refuse(swap("null"), rows[r].field);
    }
    // placement: each value of the closed list (the objects it needs are in the placement test), no other.
    d.accept(d.placed("outline", ""));
    d.refuse(d.with("\"placement\":\"edge\"", "\"placement\":\"random\""), "compute_nails.placement");
    d.refuse(d.with("\"placement\":\"edge\"", "\"placement\":\"Edge\""), "compute_nails.placement");
    d.refuse(d.with("\"placement\":\"edge\"", "\"placement\":3"), "compute_nails.placement");
}

TEST_CASE("jobs_validate: a number out of its range is refused and never repaired", "[jobs]") {
    Doc d;
    struct Row {
        const char *key;
        const char *current;
        const char *field;
        const char *good[3];
        const char *bad[4];
    };
    const Row rows[] = {
        {"\"min_distance_mm\":", "5", "min_distance_mm", {"1000", "0.25", "0.001"}, {"0", "-1", "1000.1", "1001"}},
        {"\"nail_diameter_mm\":", "2", "nail_diameter_mm", {"0.001", "100", "2"}, {"0", "-1", "100.1", "101"}},
        {"\"brightness\":", "10", "adjustments.brightness", {"-100", "100", "0"}, {"-100.5", "101", "1000", "-101"}},
        {"\"contrast\":", "-5", "adjustments.contrast", {"-100", "100", "7.5"}, {"-100.01", "100.5", "255", "-200"}},
        {"\"gamma\":", "1.5", "adjustments.gamma", {"0.1", "3", "1"}, {"0.09", "0", "3.01", "10"}},
        {"\"blur\":", "2", "adjustments.blur", {"0", "10", "0.5"}, {"-0.1", "10.5", "11", "100"}},
        {"\"threshold\":", "128", "adjustments.threshold", {"0", "255", "1"}, {"-1", "256", "12.5", "300"}},
        {"\"string_diameter_mm\":", "0.5", "compute_path.string_diameter_mm", {"0.01", "100", "1"},
         {"0", "-1", "100.1", "500"}},
        {"\"contrast\":", "0", "compute_path.contrast", {"-100", "100", "30.5"}, {"-101", "100.1", "1000", "-100.1"}},
        {"\"max_length_m\":", "500", "compute_path.max_length_m", {"0.001", "100000", "12.5"},
         {"0", "-1", "100000.5", "1000000"}},
        {"\"error_threshold_pct\":", "5", "compute_path.error_threshold_pct", {"0", "100", "0.5"},
         {"-0.1", "100.1", "-1", "1000"}},
        {"\"line_count\":", "3000", "compute_path.line_count", {"1", "100000", "3000"},
         {"0", "-1", "100001", "10000000"}},
    };
    for (std::size_t r = 0; r < sizeof rows / sizeof rows[0]; ++r) {
        const std::string from = std::string(rows[r].key) + rows[r].current;
        for (int g = 0; g < 3; ++g)
            d.accept(d.with(from, rows[r].key + std::string(rows[r].good[g])));
        for (int b = 0; b < 4; ++b)
            d.refuse(d.with(from, rows[r].key + std::string(rows[r].bad[b])), rows[r].field);
    }
    // An id is an integer from 0 to 4294967295 (an id that names no item is pruned: see the pruning test).
    const char *const bad_ids[] = {"-1", "4294967296", "1.5", "99999999999", "\"1\"", "null"};
    const char *const id_members[] = {"frame", "layout", "image"};
    for (int m = 0; m < 3; ++m)
        for (int i = 0; i < 6; ++i) {
            const std::string text = d.valid();
            const std::string key = std::string("\"") + id_members[m] + "\":";
            const std::size_t at = text.find(key, text.find("\"compute_nails\"")) + key.size();
            const std::size_t end = text.find_first_of(",}", at);
            d.refuse(text.substr(0, at) + bad_ids[i] + text.substr(end), std::string("compute_nails.") + id_members[m]);
        }
    // A wrong type is refused too.
    d.refuse(d.with("\"gamma\":1.5", "\"gamma\":\"1.5\""), "adjustments.gamma");
    d.refuse(d.with("\"gamma\":1.5", "\"gamma\":null"), "adjustments.gamma");
    d.refuse(d.with("\"grayscale\":true", "\"grayscale\":1"), "adjustments.grayscale");
    d.refuse(d.with("\"invert\":false", "\"invert\":\"false\""), "adjustments.invert");
}

TEST_CASE("jobs_validate: a number that is not finite is refused", "[jobs]") {
    Doc d;
    d.refuse(d.with("\"gamma\":1.5", "\"gamma\":1e999"), "");
    d.refuse(d.with("\"gamma\":1.5", "\"gamma\":-1e999"), "");
    d.refuse(d.with("\"gamma\":1.5", "\"gamma\":NaN"), "");
    d.refuse(d.with("\"gamma\":1.5", "\"gamma\":Infinity"), "");
    d.refuse(d.with("\"min_distance_mm\":5", "\"min_distance_mm\":-Infinity"), "");
    // The reader refuses a number out of range wherever it is, even in a member that is not read.
    d.refuse(d.with("\"line_count\":3000,", "\"line_count\":3000,\"transparency\":1e400,"), "");
}

TEST_CASE("jobs_validate: edge, density and mesh follow the placement", "[jobs]") {
    Doc d;
    const std::string edge = kEdge, density = kDensity, mesh = kMesh;
    // Each placement takes exactly its own object.
    d.accept(d.placed("outline", ""));
    d.accept(d.placed("edge", edge));
    d.accept(d.placed("density", density));
    d.accept(d.placed("mesh", mesh));
    // A missing object, or an object for another placement, is refused.
    d.refuse(d.placed("edge", ""), "compute_nails.edge");
    d.refuse(d.placed("density", ""), "compute_nails.density");
    d.refuse(d.placed("mesh", ""), "compute_nails.mesh");
    d.refuse(d.placed("outline", edge), "compute_nails.edge");
    d.refuse(d.placed("outline", density), "compute_nails.density");
    d.refuse(d.placed("outline", mesh), "compute_nails.mesh");
    d.refuse(d.placed("edge", edge + density), "compute_nails.density");
    d.refuse(d.placed("density", density + mesh), "compute_nails.mesh");
    d.refuse(d.placed("mesh", edge + mesh), "compute_nails.edge");
    d.refuse(d.with(edge, ",\"edge\":5"), "compute_nails.edge");
    // edge members.
    d.refuse(d.with("\"detector\":\"canny\"", "\"detector\":\"laplace\""), "compute_nails.edge.detector");
    d.accept(d.with("\"detector\":\"canny\"", "\"detector\":\"sobel\""));
    d.refuse(d.with("\"low_threshold\":50", "\"low_threshold\":-1"), "compute_nails.edge.low_threshold");
    d.refuse(d.with("\"low_threshold\":50", "\"low_threshold\":256"), "compute_nails.edge.low_threshold");
    d.refuse(d.with("\"low_threshold\":50", "\"low_threshold\":50.5"), "compute_nails.edge.low_threshold");
    d.refuse(d.with("\"high_threshold\":150", "\"high_threshold\":256"), "compute_nails.edge.high_threshold");
    d.refuse(d.with("\"high_threshold\":150", "\"high_threshold\":49"), "compute_nails.edge.high_threshold");
    d.accept(d.with("\"high_threshold\":150", "\"high_threshold\":50")); // equal is allowed
    d.accept(d.with("\"low_threshold\":50", "\"low_threshold\":0"));
    d.refuse(d.with("\"low_threshold\":50,", ""), "compute_nails.edge.low_threshold");
    d.refuse(d.with("\"detector\":\"canny\",", ""), "compute_nails.edge.detector");
    d.refuse(d.with("\"high_threshold\":150}", "\"high_threshold\":150,\"extra\":1}"), "compute_nails.edge.extra");
    // density members.
    const char *const methods[] = {"blue_noise", "voronoi_halftoning", "poisson_disk_sampling"};
    for (int i = 0; i < 3; ++i)
        d.accept(d.placed("density", replaced(density, "blue_noise", methods[i])));
    d.refuse(d.placed("density", replaced(density, "blue_noise", "white_noise")), "compute_nails.density.method");
    d.accept(d.placed("density", replaced(density, "40", "0")));
    d.accept(d.placed("density", replaced(density, "40", "100")));
    d.refuse(d.placed("density", replaced(density, "40", "100.5")), "compute_nails.density.percent");
    d.refuse(d.placed("density", replaced(density, "40", "-1")), "compute_nails.density.percent");
    d.refuse(d.placed("density", replaced(density, ",\"percent\":40", "")), "compute_nails.density.percent");
    d.refuse(d.placed("density", replaced(density, "}", ",\"levels\":3}")), "compute_nails.density.levels");
    // mesh members.
    d.accept(d.placed("mesh", replaced(mesh, "adaptive_grid", "delaunay_triangulation")));
    d.refuse(d.placed("mesh", replaced(mesh, "adaptive_grid", "quad")), "compute_nails.mesh.method");
    d.accept(d.placed("mesh", replaced(mesh, "10", "1")));
    d.accept(d.placed("mesh", replaced(mesh, "10", "100")));
    d.refuse(d.placed("mesh", replaced(mesh, "10", "0.99")), "compute_nails.mesh.grid_spacing_mm");
    d.refuse(d.placed("mesh", replaced(mesh, "10", "100.1")), "compute_nails.mesh.grid_spacing_mm");
    d.refuse(d.placed("mesh", replaced(mesh, ",\"grid_spacing_mm\":10", "")), "compute_nails.mesh.grid_spacing_mm");
    d.refuse(d.placed("mesh", replaced(mesh, "}", ",\"subdivisions\":2}")), "compute_nails.mesh.subdivisions");
}

TEST_CASE("jobs_validate: an id that names no item is pruned with a warning", "[jobs]") {
    Doc d;
    const std::string gone = "4000";
    // A layouts entry.
    {
        const std::string text = d.with("\"layouts\":{\"" + d.layout() + "\":{",
                                        "\"layouts\":{\"" + gone + "\":{\"min_distance_mm\":1,\"nail_diameter_mm\":1},\"" +
                                            d.layout() + "\":{");
        const Validated v = validate(d.e, text);
        REQUIRE(v.status >= 0);
        CHECK(v.json == d.valid()); // the entry is gone, the rest is unchanged
        CHECK(v.errors == 0);
        CHECK(v.warnings == 1);
        CHECK(v.mentions("jobs.pruned"));
        CHECK(v.mentions("layouts." + gone));
    }
    // An images entry.
    {
        const std::string text = d.with("\"images\":{\"" + d.image() + "\":{",
                                        "\"images\":{\"" + gone + "\":{\"adjustments\":{}},\"" + d.image() + "\":{");
        const Validated v = validate(d.e, text);
        REQUIRE(v.status >= 0);
        CHECK(v.json == d.valid());
        CHECK(v.errors == 0);
        CHECK(v.warnings == 1);
        CHECK(v.mentions("images." + gone));
    }
    // compute_nails with a dangling frame, layout or image loses the whole object: its ids are all required,
    // so it cannot be used without one of them.
    const char *const members[] = {"frame", "layout", "image"};
    for (int i = 0; i < 3; ++i) {
        std::string text = d.valid();
        const std::string key = std::string("\"") + members[i] + "\":";
        const std::size_t at = text.find(key, text.find("\"compute_nails\"")) + key.size();
        const std::size_t end = text.find_first_of(",}", at);
        text = text.substr(0, at) + gone + text.substr(end);
        const Validated v = validate(d.e, text);
        INFO(members[i]);
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(v.warnings == 1);
        CHECK(v.mentions(std::string("compute_nails.") + members[i]));
        CHECK(v.json.find("compute_nails") == std::string::npos);
        CHECK(v.json.find("compute_path") != std::string::npos);
    }
    // id 0 never names an item.
    {
        const Validated v = validate(d.e, d.with("\"frame\":" + d.frame(), "\"frame\":0"));
        REQUIRE(v.status >= 0);
        CHECK(v.warnings == 1);
    }
    // A key that is not decimal digits is refused, not pruned.
    d.refuse(d.with("\"layouts\":{\"" + d.layout() + "\"", "\"layouts\":{\"a" + d.layout() + "\""), "layouts.a");
    d.refuse(d.with("\"images\":{\"" + d.image() + "\"", "\"images\":{\"-" + d.image() + "\""), "images.-");
    // Keys that are not canonical decimal integers are refused: sign, leading zero, whitespace.
    const char *const bad_keys[] = {"007", "+7", "-1", "7 ", " 7", "00", "7a", "4294967296", ""};
    for (std::size_t i = 0; i < sizeof bad_keys / sizeof bad_keys[0]; ++i) {
        const std::string k = bad_keys[i];
        d.refuse(d.with("\"layouts\":{\"" + d.layout() + "\"", "\"layouts\":{\"" + k + "\""), "layouts." + k);
        d.refuse(d.with("\"images\":{\"" + d.image() + "\"", "\"images\":{\"" + k + "\""), "images." + k);
    }
    d.accept(d.with("\"layouts\":{\"" + d.layout() + "\"", "\"layouts\":{\"0\"")); // "0" itself is canonical (pruned)
    // A refusal wins over a pruning: the whole document is checked first.
    d.refuse(d.with("\"layouts\":{\"" + d.layout() + "\":{",
                    "\"layouts\":{\"" + gone + "\":{\"min_distance_mm\":-1,\"nail_diameter_mm\":1},\"" + d.layout() +
                        "\":{"),
             "min_distance_mm");
}

TEST_CASE("jobs_validate: an item removed from the editor makes its id dangling", "[jobs]") {
    Doc d;
    REQUIRE(validate(d.e, d.valid()).warnings == 0);
    REQUIRE(loomora_editor_remove_item(d.e, LOOMORA_KIND_IMAGE, d.ids.image[0], 1) == 0);
    const Validated v = validate(d.e, d.valid());
    REQUIRE(v.status >= 0);
    // images.<id> and compute_path.image are pruned. The composition 1 names the removed picture, so it is kept
    // incomplete (one warning), and compute_nails, which names that composition, is kept with its picture.
    CHECK(v.warnings == 3);
    CHECK(v.mentions("images." + d.image()));
    CHECK(v.mentions("compositions.1.image: no picture " + d.image()));
    CHECK(v.mentions("compute_path.image"));
    CHECK(v.json.find("\"images\"") != std::string::npos);
    CHECK(v.json.find("\"placement\":\"edge\"") != std::string::npos);
    CHECK(v.json.find("\"compute_path\"") != std::string::npos);
}

TEST_CASE("jobs_validate: compute_path start_nail, and nail_count of an old file", "[jobs]") {
    Doc d;
    // start_nail: null and an integer from 0 to 4294967295 are accepted and never pruned, even when no nail
    // or layout of the project has that id (it is checked when a computation starts, not here).
    const char *const good[] = {"null", "0", "1", "7", "4294967295"};
    for (std::size_t i = 0; i < sizeof good / sizeof good[0]; ++i) {
        const std::string text = d.with("\"start_nail\":null", std::string("\"start_nail\":") + good[i]);
        const Validated v = validate(d.e, text);
        INFO("start_nail " << good[i]);
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(v.warnings == 0);
        CHECK(v.json == text);
    }
    const char *const bad[] = {"-1", "4294967296", "1.5", "\"3\"", "true", "[1]", "1e2"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i)
        d.refuse(d.with("\"start_nail\":null", std::string("\"start_nail\":") + bad[i]), "compute_path.start_nail");
    // An old file holds nail_count: it is read and ignored (kept as an unknown member, never checked), and
    // it is not required.
    const std::string old = d.with("\"line_count\":3000", "\"nail_count\":200,\"line_count\":3000");
    const Validated v = validate(d.e, old);
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 0);
    CHECK(v.json == old);
    d.accept(d.with("\"line_count\":3000", "\"nail_count\":0,\"line_count\":3000"));
    d.accept(d.with("\"line_count\":3000", "\"nail_count\":\"many\",\"line_count\":3000"));
    // start_nail survives validate, store, save and reopen unchanged.
    const std::string text = d.with("\"start_nail\":null", "\"start_nail\":12");
    REQUIRE(set_compute(d.e, validate(d.e, text).json.c_str()) == 0);
    const Opened s(save_memory(d.e));
    CHECK(s.text(kCompute) == text);
}

TEST_CASE("jobs_validate: unknown members are kept", "[jobs]") {
    Doc d;
    const std::string extra = "{\"a\":[1,2.5,\"x\",null,true],\"b\":{\"c\":1}}";
    const std::string texts[] = {
        d.with("{\"version\":1,", "{\"version\":1,\"x_future\":" + extra + ","),
        d.with("\"mode\":\"local\"", "\"mode\":\"local\",\"later\":1"),
        d.with("\"nail_diameter_mm\":2", "\"nail_diameter_mm\":2,\"note\":\"n\""),
        d.with("\"gamma\":1.5", "\"gamma\":1.5,\"sharpen\":3"),
        d.with("\"engine\":\"auto\"", "\"engine\":\"auto\",\"device\":\"x\""),
        d.with("\"placement\":\"edge\"", "\"placement\":\"edge\",\"hint\":false"),
        d.with("\"" + d.image() + "\":{\"adjustments\"", "\"" + d.image() + "\":{\"label\":\"a\",\"adjustments\""),
    };
    for (std::size_t i = 0; i < sizeof texts / sizeof texts[0]; ++i) {
        INFO("variant " << i);
        const Validated v = validate(d.e, texts[i]);
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(v.warnings == 0);
        CHECK(v.json == texts[i]);
    }
    // They survive the whole path: validate, store, save, reopen.
    const Validated v = validate(d.e, texts[0]);
    REQUIRE(set_compute(d.e, v.json.c_str()) == 0);
    const Opened s(save_memory(d.e));
    CHECK(s.text(kCompute) == texts[0]);
}

// ---- loomora_jobs_validate, ADR 0028 ---------------------------------------------------------------------------

namespace {

// The objects of a pattern and of an algorithm, as the page writes them.
const char kHatching[] = "\"hatching\":{\"angle_deg\":45,\"step_mm\":5}";
const char kPolygonal[] = "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":10}";
const char kLeastSquares[] = "\"least_squares\":{\"regularisation_lambda\":0.1,\"non_negative\":false}";
const char kMetaheuristic[] = "\"metaheuristic\":{\"variant\":\"genetic_algorithm\",\"iterations\":10000}";

} // namespace

TEST_CASE("jobs_validate: a targets member opens, is ignored and is not written back (FR-013)", "[jobs]") {
    Doc d;
    // A file written before spec 008 holds targets: the document opens whatever the value, and the member is dropped.
    const Validated v = validate(d.e, d.with(kCountSeed, std::string(kCountSeed) + kTargets));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json.find("\"targets\"") == std::string::npos);
    CHECK(v.json == d.valid());
    d.accept(d.with(kCountSeed, std::string(kCountSeed) + ",\"targets\":[1]"));
    d.accept(d.with(kCountSeed, std::string(kCountSeed) + ",\"targets\":{\"outer\":1}"));
}

TEST_CASE("jobs_validate: complete_compute_nails adds no targets member (FR-013)", "[jobs]") {
    Doc d;
    // compute_nails without computed_name: the page's default is added, and no targets member with it.
    const Validated v = validate(d.e, d.with(kComputedName, ""));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json.find("\"computed_name\":\"Computed nails\"") != std::string::npos);
    CHECK(v.json.find("\"targets\"") == std::string::npos);
}

TEST_CASE("jobs_validate: edge.black_white_threshold is read and written back, from 0 to 255 (FR-010)", "[jobs]") {
    Doc d;
    const std::string edge_200 =
        ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150,\"black_white_threshold\":200}";
    const Validated v = validate(d.e, d.placed("edge", edge_200));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json.find("\"black_white_threshold\":200") != std::string::npos);
    d.accept(d.placed("edge", ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150,"
                              "\"black_white_threshold\":0}"));
    d.accept(d.placed("edge", ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150,"
                              "\"black_white_threshold\":255}"));
    d.refuse(d.placed("edge", ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150,"
                              "\"black_white_threshold\":256}"),
             "compute_nails.edge.black_white_threshold");
    d.refuse(d.placed("edge", ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150,"
                              "\"black_white_threshold\":-1}"),
             "compute_nails.edge.black_white_threshold");
    // An absent member is not added: the placement then uses the automatic threshold of the picture.
    const Validated absent = validate(d.e, d.valid());
    REQUIRE(absent.status >= 0);
    CHECK(absent.json.find("black_white_threshold") == std::string::npos);
}

TEST_CASE("jobs_validate: computed_name is 1 to 256 bytes of UTF-8", "[jobs]") {
    Doc d;
    const std::string from = "\"computed_name\":\"Computed nails\"";
    d.accept(d.with(from, "\"computed_name\":\"Nails 1\""));
    d.accept(d.with(from, "\"computed_name\":" + quoted(ascii(256))));
    d.refuse(d.with(from, "\"computed_name\":" + quoted(ascii(257))), "compute_nails.computed_name");
    d.accept(d.with(from, "\"computed_name\":" + quoted(utf8_e(128)))); // 256 bytes
    d.refuse(d.with(from, "\"computed_name\":" + quoted(utf8_e(129))), "compute_nails.computed_name"); // 258 bytes
    d.refuse(d.with(from, "\"computed_name\":\"\""), "compute_nails.computed_name");
    d.refuse(d.with(from, "\"computed_name\":1"), "compute_nails.computed_name");
    d.refuse(d.with(from, "\"computed_name\":null"), "compute_nails.computed_name");
    const std::string text = d.with(from, "\"computed_name\":\"Nails 1\"");
    CHECK(validate(d.e, text).json == text);
}

TEST_CASE("jobs_validate: hatching is present exactly when fill_pattern is hatching", "[jobs]") {
    Doc d;
    const std::string hatch_base = replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"hatching\"");
    d.refuse(add_to_path(d.valid(), kHatching), "compute_path.hatching"); // fill_pattern none
    d.refuse(add_to_path(replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"polygonal_patterns\""),
                         kHatching),
             "compute_path.hatching");
    d.refuse(add_to_path(replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"triangulation\""),
                         kHatching),
             "compute_path.hatching");
    d.accept(add_to_path(hatch_base, kHatching));
    d.refuse(add_to_path(hatch_base, kPolygonal), "compute_path.polygonal_patterns");
}

TEST_CASE("jobs_validate: hatching angle_deg from 0 to 180, step_mm from 1 to 100, both required", "[jobs]") {
    Doc d;
    const std::string base = replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"hatching\"");
    struct Hatch {
        static std::string make(const std::string &angle, const std::string &step) {
            return "\"hatching\":{\"angle_deg\":" + angle + ",\"step_mm\":" + step + "}";
        }
    };
    d.accept(add_to_path(base, Hatch::make("0", "1")));
    d.accept(add_to_path(base, Hatch::make("180", "100")));
    d.accept(add_to_path(base, Hatch::make("12.5", "2.5")));
    d.refuse(add_to_path(base, Hatch::make("-0.1", "5")), "compute_path.hatching.angle_deg");
    d.refuse(add_to_path(base, Hatch::make("180.1", "5")), "compute_path.hatching.angle_deg");
    d.refuse(add_to_path(base, Hatch::make("\"45\"", "5")), "compute_path.hatching.angle_deg");
    d.refuse(add_to_path(base, Hatch::make("45", "0.99")), "compute_path.hatching.step_mm");
    d.refuse(add_to_path(base, Hatch::make("45", "100.1")), "compute_path.hatching.step_mm");
    d.refuse(add_to_path(base, Hatch::make("45", "null")), "compute_path.hatching.step_mm");
    d.refuse(add_to_path(base, "\"hatching\":{\"angle_deg\":45}"), "compute_path.hatching.step_mm");
    d.refuse(add_to_path(base, "\"hatching\":{\"step_mm\":5}"), "compute_path.hatching.angle_deg");
    d.refuse(add_to_path(base, "\"hatching\":{\"angle_deg\":45,\"step_mm\":5,\"offset\":1}"),
             "compute_path.hatching.offset");
    d.refuse(add_to_path(base, "\"hatching\":5"), "compute_path.hatching");
    d.refuse(add_to_path(base, "\"hatching\":[45,5]"), "compute_path.hatching");
}

TEST_CASE("jobs_validate: polygonal_patterns is present exactly when fill_pattern is polygonal_patterns", "[jobs]") {
    Doc d;
    const std::string base =
        replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"polygonal_patterns\"");
    struct Poly {
        static std::string make(const std::string &shape, const std::string &cell) {
            return "\"polygonal_patterns\":{\"shape\":" + shape + ",\"cell_size_mm\":" + cell + "}";
        }
    };
    d.accept(add_to_path(base, Poly::make("\"squares\"", "10")));
    d.accept(add_to_path(base, Poly::make("\"diamonds\"", "1")));
    d.accept(add_to_path(base, Poly::make("\"honeycomb\"", "100")));
    d.refuse(add_to_path(base, Poly::make("\"hexagons\"", "10")), "compute_path.polygonal_patterns.shape");
    d.refuse(add_to_path(base, Poly::make("\"Squares\"", "10")), "compute_path.polygonal_patterns.shape");
    d.refuse(add_to_path(base, Poly::make("1", "10")), "compute_path.polygonal_patterns.shape");
    d.refuse(add_to_path(base, Poly::make("\"squares\"", "0.5")), "compute_path.polygonal_patterns.cell_size_mm");
    d.refuse(add_to_path(base, Poly::make("\"squares\"", "100.5")), "compute_path.polygonal_patterns.cell_size_mm");
    d.refuse(add_to_path(base, "\"polygonal_patterns\":{\"shape\":\"squares\"}"),
             "compute_path.polygonal_patterns.cell_size_mm");
    d.refuse(add_to_path(base, "\"polygonal_patterns\":{\"cell_size_mm\":10}"),
             "compute_path.polygonal_patterns.shape");
    d.refuse(add_to_path(base, "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":10,\"angle\":1}"),
             "compute_path.polygonal_patterns.angle");
    d.refuse(add_to_path(d.valid(), kPolygonal), "compute_path.polygonal_patterns"); // fill_pattern none
}

TEST_CASE("jobs_validate: least_squares is present exactly when algorithm is least_squares", "[jobs]") {
    Doc d;
    const std::string base = replaced(d.valid(), "\"algorithm\":\"greedy\"", "\"algorithm\":\"least_squares\"");
    struct Ls {
        static std::string make(const std::string &lambda, const std::string &non_negative) {
            return "\"least_squares\":{\"regularisation_lambda\":" + lambda + ",\"non_negative\":" + non_negative + "}";
        }
    };
    d.accept(add_to_path(base, Ls::make("0", "true")));
    d.accept(add_to_path(base, Ls::make("1000", "false")));
    d.accept(add_to_path(base, Ls::make("0.1", "false")));
    d.refuse(add_to_path(base, Ls::make("-0.1", "false")), "compute_path.least_squares.regularisation_lambda");
    d.refuse(add_to_path(base, Ls::make("1000.1", "false")), "compute_path.least_squares.regularisation_lambda");
    d.refuse(add_to_path(base, Ls::make("1", "\"yes\"")), "compute_path.least_squares.non_negative");
    d.refuse(add_to_path(base, "\"least_squares\":{\"regularisation_lambda\":1}"),
             "compute_path.least_squares.non_negative");
    d.refuse(add_to_path(base, "\"least_squares\":{\"non_negative\":true}"),
             "compute_path.least_squares.regularisation_lambda");
    d.refuse(add_to_path(d.valid(), Ls::make("1", "true")), "compute_path.least_squares"); // greedy takes none
    d.refuse(add_to_path(replaced(d.valid(), "\"algorithm\":\"greedy\"", "\"algorithm\":\"metaheuristic\""),
                         Ls::make("1", "true")),
             "compute_path.least_squares");
}

TEST_CASE("jobs_validate: metaheuristic is present exactly when algorithm is metaheuristic", "[jobs]") {
    Doc d;
    const std::string base = replaced(d.valid(), "\"algorithm\":\"greedy\"", "\"algorithm\":\"metaheuristic\"");
    struct Mh {
        static std::string make(const std::string &variant, const std::string &iterations) {
            return "\"metaheuristic\":{\"variant\":" + variant + ",\"iterations\":" + iterations + "}";
        }
    };
    d.accept(add_to_path(base, Mh::make("\"genetic_algorithm\"", "1")));
    d.accept(add_to_path(base, Mh::make("\"simulated_annealing\"", "1000000")));
    d.refuse(add_to_path(base, Mh::make("\"tabu\"", "10")), "compute_path.metaheuristic.variant");
    d.refuse(add_to_path(base, Mh::make("\"Genetic_algorithm\"", "10")), "compute_path.metaheuristic.variant");
    d.refuse(add_to_path(base, Mh::make("\"genetic_algorithm\"", "0")), "compute_path.metaheuristic.iterations");
    d.refuse(add_to_path(base, Mh::make("\"genetic_algorithm\"", "1000001")), "compute_path.metaheuristic.iterations");
    d.refuse(add_to_path(base, Mh::make("\"genetic_algorithm\"", "1.5")), "compute_path.metaheuristic.iterations");
    d.refuse(add_to_path(base, Mh::make("\"genetic_algorithm\"", "\"10\"")), "compute_path.metaheuristic.iterations");
    d.refuse(add_to_path(d.valid(), Mh::make("\"genetic_algorithm\"", "10")), "compute_path.metaheuristic");
}

TEST_CASE("jobs_validate: seed and compare_strategies", "[jobs]") {
    Doc d;
    d.accept(d.with("\"seed\":42", "\"seed\":0"));
    d.accept(d.with("\"seed\":42", "\"seed\":2147483647"));
    d.refuse(d.with("\"seed\":42", "\"seed\":-1"), "compute_path.seed");
    d.refuse(d.with("\"seed\":42", "\"seed\":2147483648"), "compute_path.seed");
    d.refuse(d.with("\"seed\":42", "\"seed\":1.5"), "compute_path.seed");
    d.refuse(d.with("\"seed\":42", "\"seed\":\"42\""), "compute_path.seed");
    d.refuse(d.with("\"seed\":42", "\"seed\":null"), "compute_path.seed");
    d.accept(d.with("\"compare_strategies\":false", "\"compare_strategies\":true"));
    d.refuse(d.with("\"compare_strategies\":false", "\"compare_strategies\":\"true\""),
             "compute_path.compare_strategies");
    d.refuse(d.with("\"compare_strategies\":false", "\"compare_strategies\":1"), "compute_path.compare_strategies");
}

TEST_CASE("jobs_validate: compute_path frame, layout and image are pruned when they name no item", "[jobs]") {
    Doc d;
    const std::string gone = "4000";
    const char *const members[3] = {"frame", "layout", "image"};
    const std::string kept[3] = {d.frame(), d.layout(), d.image()};
    for (int i = 0; i < 3; ++i) {
        INFO(members[i]);
        const std::string key = std::string("\"") + members[i] + "\":" + kept[i];
        const Validated v = validate(d.e, in_path(d.valid(), key, std::string("\"") + members[i] + "\":" + gone));
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(v.warnings == 1);
        CHECK(v.mentions("jobs.pruned"));
        CHECK(v.mentions(std::string("compute_path.") + members[i]));
        // Only that member goes: the other members of compute_path and compute_nails stay.
        CHECK(v.json == in_path(d.valid(), key + ",", ""));
    }
    // A refusal wins over the pruning: nothing is pruned when another member of compute_path is wrong.
    const Validated w =
        validate(d.e, in_path(in_path(d.valid(), "\"frame\":" + d.frame(), "\"frame\":" + gone), "\"seed\":42",
                              "\"seed\":-1"));
    CHECK(w.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(w.warnings == 0);
    CHECK(w.mentions("compute_path.seed"));
    // An id of the wrong type is refused, not pruned; null is not an id.
    d.refuse(in_path(d.valid(), "\"frame\":" + d.frame(), "\"frame\":null"), "compute_path.frame");
    d.refuse(in_path(d.valid(), "\"layout\":" + d.layout(), "\"layout\":-1"), "compute_path.layout");
    d.refuse(in_path(d.valid(), "\"image\":" + d.image(), "\"image\":4294967296"), "compute_path.image");
    // The three are optional: absent, nothing is chosen and nothing is pruned.
    d.accept(in_path(d.valid(),
                     "\"frame\":" + d.frame() + ",\"layout\":" + d.layout() + ",\"image\":" + d.image() + ",", ""));
}

TEST_CASE("jobs_validate: compute_path spools is an array of distinct ids, kept in order", "[jobs]") {
    Doc d;
    const std::string s0 = d.spool(0), s1 = d.spool(1);
    const std::string from = "\"spools\":[" + s0 + "," + s1 + "]";
    d.accept(in_path(d.valid(), from, "\"spools\":[]")); // present and empty: none
    d.accept(in_path(d.valid(), from, "\"spools\":[0,4294967295]"));
    const std::string reversed = in_path(d.valid(), from, "\"spools\":[" + s1 + "," + s0 + "]");
    CHECK(validate(d.e, reversed).json == reversed);
    d.refuse(in_path(d.valid(), from, "\"spools\":[" + s0 + "," + s0 + "]"), "compute_path.spools");
    d.refuse(in_path(d.valid(), from, "\"spools\":[-1]"), "compute_path.spools[0]");
    d.refuse(in_path(d.valid(), from, "\"spools\":[4294967296]"), "compute_path.spools[0]");
    d.refuse(in_path(d.valid(), from, "\"spools\":[1.5]"), "compute_path.spools[0]");
    d.refuse(in_path(d.valid(), from, "\"spools\":[\"1\"]"), "compute_path.spools[0]");
    d.refuse(in_path(d.valid(), from, "\"spools\":[" + s0 + ",null]"), "compute_path.spools[1]");
    d.refuse(in_path(d.valid(), from, "\"spools\":5"), "compute_path.spools");
    d.refuse(in_path(d.valid(), from, "\"spools\":{}"), "compute_path.spools");
    // Absent: the page chooses every spool, so nothing is written.
    const Validated v = validate(d.e, in_path(d.valid(), from + ",", ""));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json.find("spools") == std::string::npos);
}

TEST_CASE("jobs_validate: compute_path spools names no spool is pruned, the others keep their order", "[jobs]") {
    Doc d;
    const std::string s0 = d.spool(0), s1 = d.spool(1);
    const std::string from = "\"spools\":[" + s0 + "," + s1 + "]";
    // A dangling entry is removed from the array, with one warning of kind spool and its id (ADR 0028, point 3).
    const Validated v = validate(d.e, in_path(d.valid(), from, "\"spools\":[" + s0 + ",4000," + s1 + "]"));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 1);
    REQUIRE(v.issues.size() == 1);
    CHECK(v.issues[0].find("1|jobs.pruned|4|4000|") == 0);
    CHECK(v.mentions("compute_path.spools[1]"));
    // The two others are spools of the project: they are kept, in their order.
    CHECK(v.json == d.valid());
    // Several dangling entries, first, between and last: one warning each, the others keep their order.
    const Validated w = validate(d.e, in_path(d.valid(), from, "\"spools\":[4000," + s1 + ",4001," + s0 + ",4002]"));
    REQUIRE(w.status >= 0);
    CHECK(w.errors == 0);
    CHECK(w.warnings == 3);
    CHECK(w.json == in_path(d.valid(), from, "\"spools\":[" + s1 + "," + s0 + "]"));
    // Every entry dangling: the array is kept, and empty (present and empty: none).
    const Validated x = validate(d.e, in_path(d.valid(), from, "\"spools\":[4000]"));
    REQUIRE(x.status >= 0);
    CHECK(x.warnings == 1);
    CHECK(x.json == in_path(d.valid(), from, "\"spools\":[]"));
    // An empty array has nothing to prune: it is kept, with no warning.
    const Validated y = validate(d.e, in_path(d.valid(), from, "\"spools\":[]"));
    REQUIRE(y.status >= 0);
    CHECK(y.warnings == 0);
    CHECK(y.json == in_path(d.valid(), from, "\"spools\":[]"));
    // A repeat is refused before anything is pruned, the dangling ids included.
    const Validated z = validate(d.e, in_path(d.valid(), from, "\"spools\":[" + s0 + ",4000," + s0 + "]"));
    CHECK(z.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(z.warnings == 0);
    CHECK(z.mentions("compute_path.spools"));
}

TEST_CASE("jobs_validate: compute_path result_name is 1 to 256 bytes of UTF-8", "[jobs]") {
    Doc d;
    const std::string from = "\"result_name\":\"Run 1\"";
    d.accept(d.with(from, "\"result_name\":" + quoted(ascii(256))));
    d.refuse(d.with(from, "\"result_name\":" + quoted(ascii(257))), "compute_path.result_name");
    d.accept(d.with(from, "\"result_name\":" + quoted(utf8_e(128)))); // 256 bytes
    d.refuse(d.with(from, "\"result_name\":" + quoted(utf8_e(129))), "compute_path.result_name"); // 258 bytes
    d.refuse(d.with(from, "\"result_name\":\"\""), "compute_path.result_name");
    d.refuse(d.with(from, "\"result_name\":3"), "compute_path.result_name");
    d.refuse(d.with(from, "\"result_name\":null"), "compute_path.result_name");
    // Absent: an empty name, which is not stored.
    const std::string text = d.with(",\"result_name\":\"Run 1\"", "");
    const Validated v = validate(d.e, text);
    REQUIRE(v.status >= 0);
    CHECK(v.json == text);
}

TEST_CASE("jobs_validate: an entry saved before ADR 0028 is read with the defaults of the page", "[jobs]") {
    Doc d;
    // compute_nails without targets and computed_name, compute_path without seed and compare_strategies: the
    // defaults are written at the end of each object, in this order, so the normalised text is the complete one.
    const std::string old = replaced(d.valid(), kComputedName, "");
    const Validated v = validate(d.e, replaced(old, kSeedCompare, ""));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 0);
    CHECK(v.json == d.valid());
    CHECK(validate(d.e, v.json).json == v.json); // written once, the text is accepted and unchanged

    // The object of the chosen pattern and algorithm is supplied with its defaults, the other objects are not.
    const Validated h =
        validate(d.e, replaced(replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"hatching\""),
                               "\"algorithm\":\"greedy\"", "\"algorithm\":\"least_squares\""));
    REQUIRE(h.status >= 0);
    CHECK(h.errors == 0);
    CHECK(h.json.find(kHatching) != std::string::npos);
    CHECK(h.json.find(kLeastSquares) != std::string::npos);
    CHECK(h.json.find("\"polygonal_patterns\"") == std::string::npos);
    CHECK(h.json.find("\"metaheuristic\"") == std::string::npos);
    CHECK(validate(d.e, h.json).json == h.json);

    const Validated p =
        validate(d.e, replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"polygonal_patterns\""));
    REQUIRE(p.status >= 0);
    CHECK(p.json.find(kPolygonal) != std::string::npos);
    const Validated m =
        validate(d.e, replaced(d.valid(), "\"algorithm\":\"greedy\"", "\"algorithm\":\"metaheuristic\""));
    REQUIRE(m.status >= 0);
    CHECK(m.json.find(kMetaheuristic) != std::string::npos);

    // An object of the old entry that is present is checked as usual: a member missing from it is refused.
    d.refuse(add_to_path(replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"hatching\""),
                         "\"hatching\":{\"angle_deg\":45}"),
             "compute_path.hatching.step_mm");
}

// ---- loomora_jobs_validate, ADR 0033 ---------------------------------------------------------------------------

TEST_CASE("jobs_validate: compute_nails count is an integer from 5 to 100000, required", "[jobs]") {
    Doc d;
    d.accept(d.with("\"count\":200", "\"count\":5"));
    d.accept(d.with("\"count\":200", "\"count\":100000"));
    d.accept(d.with("\"count\":200", "\"count\":200"));
    const char *const bad[] = {"4", "0", "-1", "100001", "200.5", "1e2", "\"200\"", "null", "true"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("count " << bad[i]);
        d.refuse(d.with("\"count\":200", std::string("\"count\":") + bad[i]), "compute_nails.count");
    }
    d.refuse(d.with("\"count\":200,", ""), "compute_nails.count");
}

TEST_CASE("jobs_validate: compute_nails seed is a string of 16 lowercase hex digits, required", "[jobs]") {
    Doc d;
    const std::string from = "\"seed\":\"0123456789abcdef\"";
    d.accept(d.with(from, "\"seed\":\"ffffffffffffffff\""));
    d.accept(d.with(from, "\"seed\":\"0000000000000000\""));
    const char *const bad[] = {"0123456789ABCDEF", "0123456789abcde", "0123456789abcdef0", "0123456789abcdeg",
                               "",                 " 0123456789abcde", "0x123456789abcdef"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("seed " << bad[i]);
        d.refuse(d.with(from, std::string("\"seed\":\"") + bad[i] + "\""), "compute_nails.seed");
    }
    d.refuse(d.with(from, "\"seed\":1234567890123456"), "compute_nails.seed"); // a number, not a string
    d.refuse(d.with(from, "\"seed\":null"), "compute_nails.seed");
    d.refuse(d.with(",\"seed\":\"0123456789abcdef\"", ""), "compute_nails.seed");
}

TEST_CASE("jobs_validate: image is optional for outline, required for edge, density and mesh", "[jobs]") {
    Doc d;
    const std::string no_image = "\"image\":" + d.image() + ",\"placement\":\"edge\"";
    d.accept(replaced(replaced(d.valid(), no_image, "\"placement\":\"outline\""), kEdge, ""));
    d.refuse(replaced(d.valid(), no_image, "\"placement\":\"edge\""), "compute_nails.image");
    d.refuse(replaced(replaced(d.valid(), no_image, "\"placement\":\"density\""), kEdge, kDensity),
             "compute_nails.image");
    d.refuse(replaced(replaced(d.valid(), no_image, "\"placement\":\"mesh\""), kEdge, kMesh), "compute_nails.image");
}

TEST_CASE("jobs_validate: high_threshold below low_threshold is refused for sobel too", "[jobs]") {
    Doc d;
    const std::string sobel = d.with("\"detector\":\"canny\"", "\"detector\":\"sobel\"");
    d.accept(sobel);
    d.refuse(replaced(sobel, "\"high_threshold\":150", "\"high_threshold\":49"), "compute_nails.edge.high_threshold");
    d.accept(replaced(sobel, "\"high_threshold\":150", "\"high_threshold\":50")); // equal is allowed
}

TEST_CASE("jobs_validate: layouts min_distance_mm is greater than 0 and at most 1000", "[jobs]") {
    Doc d;
    const std::string from = "\"min_distance_mm\":5";
    d.accept(d.with(from, "\"min_distance_mm\":0.001"));
    d.accept(d.with(from, "\"min_distance_mm\":1000"));
    d.refuse(d.with(from, "\"min_distance_mm\":0"), "min_distance_mm"); // zero is refused (ADR 0033, point 3)
    d.refuse(d.with(from, "\"min_distance_mm\":0.0"), "min_distance_mm");
    d.refuse(d.with(from, "\"min_distance_mm\":1000.5"), "min_distance_mm");
}

TEST_CASE("jobs_validate: a layout keeps an optional zone and number of nails", "[jobs]") {
    Doc d;
    const std::string head = "{\"version\":1,\"layouts\":{\"" + d.layout() + "\":{\"min_distance_mm\":5,\"nail_diameter_mm\":2";
    d.accept(head + "}}}");
    d.accept(head + ",\"max_nails\":1}}}");
    d.accept(head + ",\"max_nails\":100000}}}");
    d.accept(head + ",\"shape\":{\"shape\":\"circle\",\"width_mm\":200,\"height_mm\":200},\"max_nails\":250}}}");
    d.refuse(head + ",\"max_nails\":0}}}", "layouts." + d.layout() + ".max_nails");
    d.refuse(head + ",\"max_nails\":100001}}}", "layouts." + d.layout() + ".max_nails");
    d.refuse(head + ",\"max_nails\":2.5}}}", "layouts." + d.layout() + ".max_nails");
    d.refuse(head + ",\"max_nails\":\"10\"}}}", "layouts." + d.layout() + ".max_nails");
    d.refuse(head + ",\"shape\":[]}}}", "layouts." + d.layout() + ".shape");
    d.refuse(head + ",\"shape\":{\"width_mm\":200,\"height_mm\":200}}}}", "layouts." + d.layout() + ".shape.shape");
    d.refuse(head + ",\"shape\":{\"shape\":\"circle\",\"width_mm\":5,\"height_mm\":200}}}}",
             "layouts." + d.layout() + ".shape.width_mm");
}

// ---- compositions (spec 007, T006 and T035; data-model.md, research.md D2 to D4) -----------------------------------
//
// A composition is an object of compute.json keyed by its decimal id, next_composition_id beside them. The cases
// below go through loomora_jobs_validate, as the cases above do: a refusal names its field at the start of its
// message (data-model.md, rule 4), and a missing reference is a warning (jobs.composition_incomplete) that keeps the
// composition. The picture of the compositions is 64 x 64 px: the 16 px minimum of a crop is checked against the
// source picture, and the pictures of build_small (8 x 8 px) are too small for any crop.

namespace {

const char kCompGeometry[] = "\"geometry\":{\"rotation\":90,\"flip_horizontal\":false,\"flip_vertical\":false,"
                             "\"zoom\":120,\"pan\":{\"x\":0.05,\"y\":-0.02},"
                             "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0.8,\"height\":0.8},"
                             "\"fit\":\"circular\",\"centring\":\"subject\"}";
const char kCompAdjustments[] = "\"adjustments\":{\"brightness\":10,\"contrast\":0,\"gamma\":1,\"blur\":0,"
                                "\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\"}";

// A complete composition named by the JSON value `name_json`, over the three references given as text.
std::string composition(const std::string &name_json, const std::string &frame, const std::string &layout,
                        const std::string &image) {
    return "{\"name\":" + name_json + ",\"frame\":" + frame + ",\"layout\":" + layout + ",\"image\":" + image + "," +
           kCompGeometry + "," + kCompAdjustments + "}";
}

// The number written after the first occurrence of `key` in `json`; NaN when there is none.
double number_after(const std::string &json, const std::string &key) {
    const std::size_t at = json.find(key);
    if (at == std::string::npos)
        return std::nan("");
    return std::strtod(json.c_str() + at + key.size(), nullptr);
}

// The message of an issue line "severity|code|kind|id|message" (the lines that validate builds).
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

// True when an error (severity 2) of the report has a message that begins with `field` (data-model.md, rule 4).
bool error_starts_with(const Validated &v, const std::string &field) {
    for (std::size_t i = 0; i < v.issues.size(); ++i)
        if (v.issues[i].compare(0, 2, "2|") == 0 && message_of(v.issues[i]).compare(0, field.size(), field) == 0)
            return true;
    return false;
}

// build_small plus one picture of 64 x 64 px (its id is `big`), for the compositions.
struct CompDoc {
    multi_project::Ids ids;
    loomora_editor *e;
    std::uint32_t big;
    CompDoc() : e(nullptr), big(0) {
        REQUIRE(multi_project::build_small(&e, &ids) == 0);
        const Bytes source = basic_project::make_png(64, 64, 30);
        const Bytes target = basic_project::make_png(64, 64, 80);
        const Bytes thumb = basic_project::make_png(8, 8, 10);
        const std::string json = "{\"name\":\"Large\",\"color_mode\":\"gray\",\"shape\":\"square\",\"width_px\":64,"
                                 "\"height_px\":64}";
        REQUIRE(loomora_editor_add_image(e, json.c_str(), &source[0], source.size(), &target[0], target.size(),
                                         &thumb[0], thumb.size(), &big) == 0);
    }
    ~CompDoc() { loomora_editor_close(e); }
    std::string frame() const { return std::to_string(ids.frame_a); }
    std::string layout() const { return std::to_string(ids.layout_a1); }
    std::string picture() const { return std::to_string(big); }
    // The composition "Portrait", complete over the support, the layout and the picture of the fixture.
    std::string one() const { return composition("\"Portrait\"", frame(), layout(), picture()); }
    // compute.json with the compositions `members` (the text between their braces) and next_composition_id `next`.
    static std::string doc(const std::string &members, const std::string &next) {
        return "{\"version\":1,\"next_composition_id\":" + next + ",\"compositions\":{" + members + "}}";
    }
    // Refused with LOOMORA_ERR_INVALID_ITEM, and an error whose message begins with `field`.
    void refuse_at(const std::string &text, const std::string &field) const {
        INFO("expected a refusal beginning with '" << field << "' for " << text);
        const Validated v = validate(e, text);
        CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
        CHECK(error_starts_with(v, field));
    }
    // Accepted without error.
    void accept(const std::string &text) const {
        INFO("expected acceptance of " << text);
        const Validated v = validate(e, text);
        CHECK(v.status >= 0);
        CHECK(v.errors == 0);
    }
};

} // namespace

TEST_CASE("compositions: ids are decimal strings without leading zero, at most 10 digits", "[jobs][composition]") {
    CompDoc d;
    const std::string c = d.one();
    d.accept(CompDoc::doc("\"1\":" + c, "2"));
    d.accept(CompDoc::doc("\"9\":" + c, "10"));
    d.accept(CompDoc::doc("\"1234567890\":" + c, "1234567891"));
    d.accept(CompDoc::doc("\"4294967295\":" + c, "4294967296"));
    const char *const bad[] = {"007", "01", "00", "+7", "-1", "7 ", " 7", "7a", "", "12345678901", "4294967296"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("key " << bad[i]);
        d.refuse_at(CompDoc::doc("\"" + std::string(bad[i]) + "\":" + c, "1"), std::string("compositions.") + bad[i]);
    }
}

TEST_CASE("compositions: next_composition_id is greater than every id and never decreases", "[jobs][composition]") {
    CompDoc d;
    const std::string c = d.one();
    const std::string second = composition("\"Landscape\"", d.frame(), d.layout(), d.picture());
    d.accept(CompDoc::doc("\"1\":" + c, "2"));
    d.accept(CompDoc::doc("\"1\":" + c, "100"));
    d.accept(CompDoc::doc("\"1\":" + c + ",\"5\":" + second, "6"));
    d.refuse_at(CompDoc::doc("\"1\":" + c, "1"), "next_composition_id");
    d.refuse_at(CompDoc::doc("\"1\":" + c + ",\"5\":" + second, "5"), "next_composition_id");
    const char *const bad[] = {"0", "-1", "1.5", "\"2\"", "null", "18446744073709551616"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("next_composition_id " << bad[i]);
        d.refuse_at(CompDoc::doc("\"1\":" + c, bad[i]), "next_composition_id");
    }
    // The member is required when compositions is present (contracts/compute-json.md).
    d.refuse_at("{\"version\":1,\"compositions\":{\"1\":" + c + "}}", "next_composition_id");
    // A value once saved is never lowered (data-model.md, rule 2): the saved value stays 7.
    const Validated high = validate(d.e, CompDoc::doc("\"1\":" + c, "7"));
    REQUIRE(high.status >= 0);
    CHECK(high.json.find("\"next_composition_id\":7") != std::string::npos);
    REQUIRE(set_compute(d.e, high.json.c_str()) == 0);
    (void)set_compute(d.e, CompDoc::doc("\"1\":" + c, "2").c_str()); // refused, or stored and never saved lower
    const Opened s(save_memory(d.e));
    CHECK(s.text(kCompute).find("\"next_composition_id\":7") != std::string::npos);
    CHECK(s.text(kCompute).find("\"next_composition_id\":2") == std::string::npos);
}

TEST_CASE("compositions: next_composition_id is at most 2^32", "[jobs][composition]") {
    // The counter is compatible with 32-bit and 64-bit platforms: 4294967296 (2^32), the highest value usable on
    // 32-bit platforms, is accepted; above it the member is refused (research.md D2, as ADR 0030 next_id).
    CompDoc d;
    const std::string c = d.one();
    d.accept(CompDoc::doc("\"1\":" + c, "4294967296"));
    d.accept(CompDoc::doc("\"4294967295\":" + c, "4294967296"));
    d.refuse_at(CompDoc::doc("\"1\":" + c, "4294967297"), "next_composition_id");
    d.refuse_at(CompDoc::doc("\"1\":" + c, "18446744073709551615"), "next_composition_id");
}

TEST_CASE("compositions: a name is 1 to 256 bytes of UTF-8 and unique in the project", "[jobs][composition]") {
    CompDoc d;
    const std::string c = d.one();
    const std::string name = "\"name\":\"Portrait\"";
    d.accept(CompDoc::doc("\"1\":" + replaced(c, name, "\"name\":\"a\""), "2"));
    d.accept(CompDoc::doc("\"1\":" + replaced(c, name, "\"name\":" + quoted(ascii(256))), "2"));
    d.accept(CompDoc::doc("\"1\":" + replaced(c, name, "\"name\":" + quoted(utf8_e(128))), "2")); // 256 bytes
    const std::string bad[] = {quoted(""), quoted(ascii(257)), quoted(utf8_e(129)), "1", "null", "[\"Portrait\"]"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("name " << bad[i]);
        d.refuse_at(CompDoc::doc("\"1\":" + replaced(c, name, "\"name\":" + bad[i]), "2"), "compositions.1.name");
    }
    // Two compositions of one name: refused, and the message names the name.
    const Validated dup = validate(d.e, CompDoc::doc("\"1\":" + c + ",\"2\":" + c, "3"));
    CHECK(dup.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(error_starts_with(dup, "compositions."));
    CHECK(dup.mentions(".name"));
    d.accept(CompDoc::doc("\"1\":" + c + ",\"2\":" + replaced(c, name, "\"name\":\"Landscape\""), "3"));
}

TEST_CASE("compositions: a missing reference keeps the composition with a warning", "[jobs][composition]") {
    CompDoc d;
    const std::string gone = "4000"; // no item of the project has this id
    const std::string texts[] = {
        CompDoc::doc("\"1\":" + composition("\"Portrait\"", gone, d.layout(), d.picture()), "2"),
        CompDoc::doc("\"1\":" + composition("\"Portrait\"", d.frame(), gone, d.picture()), "2"),
        CompDoc::doc("\"1\":" + composition("\"Portrait\"", d.frame(), d.layout(), gone), "2"),
    };
    for (std::size_t i = 0; i < sizeof texts / sizeof texts[0]; ++i) {
        INFO("missing reference " << i);
        const Validated v = validate(d.e, texts[i]);
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(v.warnings == 1);
        CHECK(v.mentions("jobs.composition_incomplete"));
        CHECK(v.json == texts[i]); // kept as it is: nothing is pruned (research D4)
    }
    // Ids are numbered per kind, so a number that exists as another kind is no refusal (decision A). The picture 5 as
    // the support names no frame (there is no frame 5): kept with the warning. A 3D frame as the support and a layout
    // of another frame stay refused.
    REQUIRE(d.big != d.ids.frame_a);
    REQUIRE(d.big != d.ids.frame_b);
    REQUIRE(d.big != d.ids.frame_3d);
    const std::string picture_as_support =
        CompDoc::doc("\"1\":" + composition("\"Portrait\"", d.picture(), d.layout(), d.picture()), "2");
    const Validated missing_frame = validate(d.e, picture_as_support);
    REQUIRE(missing_frame.status >= 0);
    CHECK(missing_frame.errors == 0);
    CHECK(missing_frame.warnings == 1);
    CHECK(missing_frame.mentions("compositions.1.frame: no frame " + d.picture()));
    CHECK(missing_frame.json == picture_as_support);
    // The frame 1 as the picture names the picture 1, which exists: accepted. The picture 1 of build_small is 8 px, too
    // small for a crop of 16 px (FR-013), so this case is made on a project of its own, with a frame 1 and a picture 1
    // of 64 px.
    loomora_editor *own = nullptr;
    REQUIRE(basic_project::create(&own) == 0);
    std::uint32_t own_frame = 0, own_layout = 0, own_picture = 0;
    REQUIRE(basic_project::add_frame_and_layout(own, &own_frame, &own_layout) == 0);
    REQUIRE(own_frame == 1);
    const Bytes source = basic_project::make_png(64, 64, 30);
    const Bytes target = basic_project::make_png(64, 64, 80);
    const Bytes thumb = basic_project::make_png(8, 8, 10);
    const std::string picture_json = "{\"name\":\"Large\",\"color_mode\":\"gray\",\"shape\":\"square\","
                                     "\"width_px\":64,\"height_px\":64}";
    REQUIRE(loomora_editor_add_image(own, picture_json.c_str(), &source[0], source.size(), &target[0], target.size(),
                                     &thumb[0], thumb.size(), &own_picture) == 0);
    REQUIRE(own_picture == 1);
    const Validated picture_one =
        validate(own, CompDoc::doc("\"1\":" + composition("\"Portrait\"", "1", "1", "1"), "2"));
    loomora_editor_close(own);
    REQUIRE(picture_one.status >= 0);
    CHECK(picture_one.errors == 0);
    CHECK(picture_one.warnings == 0);
    d.refuse_at(CompDoc::doc("\"1\":" + composition("\"Portrait\"", std::to_string(d.ids.frame_3d), d.layout(),
                                                    d.picture()),
                             "2"),
                "compositions.1.frame");
    d.refuse_at(CompDoc::doc("\"1\":" + composition("\"Portrait\"", d.frame(), std::to_string(d.ids.layout_b),
                                                    d.picture()),
                             "2"),
                "compositions.1.layout");
    // A picture removed from the project: the composition that names it is kept, with the warning.
    REQUIRE(loomora_editor_remove_item(d.e, LOOMORA_KIND_IMAGE, d.big, 1) == 0);
    const Validated gone_picture = validate(d.e, CompDoc::doc("\"1\":" + d.one(), "2"));
    REQUIRE(gone_picture.status >= 0);
    CHECK(gone_picture.errors == 0);
    CHECK(gone_picture.warnings == 1);
    CHECK(gone_picture.mentions("jobs.composition_incomplete"));
    CHECK(gone_picture.json.find("\"image\":" + d.picture()) != std::string::npos);
}

TEST_CASE("compositions: closed objects refuse unknown members, a composition keeps them", "[jobs][composition]") {
    CompDoc d;
    const std::string base = CompDoc::doc("\"1\":" + d.one(), "2");
    // An unknown member of the composition itself is kept on rewrite (data-model.md, rule 3).
    const std::string kept = replaced(base, "\"name\":\"Portrait\",", "\"name\":\"Portrait\",\"label\":\"a\",");
    const Validated v = validate(d.e, kept);
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 0);
    CHECK(v.json == kept);
    // The closed objects refuse them: the geometry and the adjustments.
    d.refuse_at(replaced(base, "\"geometry\":{", "\"geometry\":{\"sharpen\":1,"), "compositions.1.geometry.sharpen");
    d.refuse_at(replaced(base, "\"adjustments\":{", "\"adjustments\":{\"sharpen\":3,"),
                "compositions.1.adjustments.sharpen");
    // The name is required.
    d.refuse_at(replaced(base, "\"name\":\"Portrait\",", ""), "compositions.1.name");
}

TEST_CASE("compositions: no offset is written, and an older offset is ignored", "[jobs][composition]") {
    CompDoc d;
    // The position belongs to the layout (x_mm and y_mm of layout.json): a composition stores no offset.
    const std::string base = CompDoc::doc("\"1\":" + d.one(), "2");
    CHECK(validate(d.e, base).json.find("\"offset\"") == std::string::npos);
    // A file saved before that change may still carry one: it is never read, so its value is not checked.
    d.accept(replaced(base, "\"geometry\":{", "\"offset\":{\"x\":0,\"y\":0},\"geometry\":{"));
    d.accept(replaced(base, "\"geometry\":{", "\"offset\":{\"z\":0},\"geometry\":{"));
    d.accept(replaced(base, "\"geometry\":{", "\"offset\":\"not a point\",\"geometry\":{"));
}

TEST_CASE("compositions: a number that is not finite refuses the whole document", "[jobs][composition]") {
    CompDoc d;
    const std::string base = CompDoc::doc("\"1\":" + d.one(), "2");
    // The JSON reader refuses the document before any field is read (decision B): INVALID_ITEM with a message, and no
    // field name in front of it.
    // The offset is the layout's (x_mm and y_mm, format tests): a composition has none to check here.
    const std::string texts[] = {
        replaced(base, "\"x\":0.05", "\"x\":1e400"),
        replaced(base, "\"rotation\":90", "\"rotation\":1e999"),
        replaced(base, "\"zoom\":120", "\"zoom\":-1e999"),
        replaced(base, "\"left\":0.1", "\"left\":1e999"),
        replaced(base, "\"gamma\":1,", "\"gamma\":1e999,"),
    };
    for (std::size_t i = 0; i < sizeof texts / sizeof texts[0]; ++i) {
        INFO("not finite number " << i);
        const Validated v = validate(d.e, texts[i]);
        CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
        CHECK(v.errors >= 1);
        REQUIRE(!v.issues.empty());
        CHECK(!message_of(v.issues[0]).empty());
    }
}

// ---- compositions, geometry and adjustments (spec 007, T035; data-model.md, ADR 0025) --------------------------

TEST_CASE("compositions: zoom is from 5 to 2000 percent", "[jobs][composition]") {
    CompDoc d;
    const std::string base = CompDoc::doc("\"1\":" + d.one(), "2");
    const char *const good[] = {"5", "2000", "120.5", "1000"};
    const char *const bad[] = {"4.9", "2000.1", "0", "-10", "5000"};
    for (std::size_t i = 0; i < sizeof good / sizeof good[0]; ++i) {
        INFO("zoom " << good[i]);
        d.accept(replaced(base, "\"zoom\":120", std::string("\"zoom\":") + good[i]));
    }
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("zoom " << bad[i]);
        d.refuse_at(replaced(base, "\"zoom\":120", std::string("\"zoom\":") + bad[i]), "compositions.1.geometry.zoom");
    }
}

TEST_CASE("compositions: crop width and height are at least 16 px; the crop may lie outside the picture", "[jobs][composition]") {
    CompDoc d; // the picture is 64 x 64 px: 16 px is a quarter of it
    const std::string base = CompDoc::doc("\"1\":" + d.one(), "2");
    const std::string crop = "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0.8,\"height\":0.8}";
    const std::string field = "compositions.1.geometry.crop";
    d.accept(replaced(base, crop, "\"crop\":{\"left\":0,\"top\":0,\"width\":0.25,\"height\":0.25}"));
    d.accept(replaced(base, crop, "\"crop\":{\"left\":0.5,\"top\":0.25,\"width\":0.5,\"height\":0.75}"));
    d.refuse_at(replaced(base, crop, "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0.2,\"height\":0.8}"),
                field + ".width"); // 12.8 px
    d.refuse_at(replaced(base, crop, "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0.8,\"height\":0.2}"),
                field + ".height"); // 12.8 px
    d.refuse_at(replaced(base, crop, "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0,\"height\":0.8}"),
                field + ".width");
    d.refuse_at(replaced(base, crop, "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0.8,\"height\":0.125}"),
                field + ".height"); // 8 px
    // Outside the picture: the right, the bottom, the left and the top edges. The frame is accepted; its uncovered part is transparent.
    d.accept(replaced(base, crop, "\"crop\":{\"left\":0.5,\"top\":0,\"width\":0.6,\"height\":0.5}"));
    d.accept(replaced(base, crop, "\"crop\":{\"left\":0.5,\"top\":0.8,\"width\":0.25,\"height\":0.25}"));
    d.accept(replaced(base, crop, "\"crop\":{\"left\":-0.1,\"top\":0.1,\"width\":0.8,\"height\":0.8}"));
    d.accept(replaced(base, crop, "\"crop\":{\"left\":0.1,\"top\":-0.1,\"width\":0.8,\"height\":0.8}"));
    // Far outside its range (a fraction of the picture from -10 to 10): refused.
    d.refuse_at(replaced(base, crop, "\"crop\":{\"left\":-11,\"top\":0.1,\"width\":0.8,\"height\":0.8}"), field + ".left");
}

TEST_CASE("compositions: rotation is finite and normalised to [0, 360) when saved", "[jobs][composition]") {
    CompDoc d;
    const std::string base = CompDoc::doc("\"1\":" + d.one(), "2");
    struct Row {
        const char *in;
        double out;
    };
    const Row rows[] = {{"0", 0.0},    {"90", 90.0},  {"359.5", 359.5}, {"360", 0.0},
                        {"450", 90.0}, {"720", 0.0},  {"-90", 270.0},   {"-0.5", 359.5}};
    for (std::size_t i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        INFO("rotation " << rows[i].in);
        const Validated v = validate(d.e, replaced(base, "\"rotation\":90", std::string("\"rotation\":") + rows[i].in));
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(std::fabs(number_after(v.json, "\"rotation\":") - rows[i].out) < 1e-9);
    }
}

TEST_CASE("compositions: fit and centring are closed lists", "[jobs][composition]") {
    CompDoc d;
    const std::string base = CompDoc::doc("\"1\":" + d.one(), "2");
    d.accept(replaced(base, "\"fit\":\"circular\"", "\"fit\":\"rectangular\""));
    d.accept(replaced(base, "\"centring\":\"subject\"", "\"centring\":\"frame\""));
    d.accept(replaced(base, "\"centring\":\"subject\"", "\"centring\":\"manual\""));
    const char *const fits[] = {"square", "Circular", "round", ""};
    for (std::size_t i = 0; i < sizeof fits / sizeof fits[0]; ++i) {
        INFO("fit '" << fits[i] << "'");
        d.refuse_at(replaced(base, "\"fit\":\"circular\"", std::string("\"fit\":\"") + fits[i] + "\""),
                    "compositions.1.geometry.fit");
    }
    d.refuse_at(replaced(base, "\"fit\":\"circular\"", "\"fit\":null"), "compositions.1.geometry.fit");
    const char *const centrings[] = {"center", "Subject", "none", ""};
    for (std::size_t i = 0; i < sizeof centrings / sizeof centrings[0]; ++i) {
        INFO("centring '" << centrings[i] << "'");
        d.refuse_at(replaced(base, "\"centring\":\"subject\"", std::string("\"centring\":\"") + centrings[i] + "\""),
                    "compositions.1.geometry.centring");
    }
    d.refuse_at(replaced(base, "\"centring\":\"subject\"", "\"centring\":1"), "compositions.1.geometry.centring");
}

TEST_CASE("compositions: adjustments keep the ranges of ADR 0025", "[jobs][composition]") {
    CompDoc d;
    const std::string base = CompDoc::doc("\"1\":" + d.one(), "2");
    // A number of the adjustments: its member, the value it has in the composition, the values accepted and the
    // values refused (the ranges of the picture adjustments, ADR 0025 with the maxima of ADR 0026).
    struct Row {
        const char *key;
        const char *current;
        const char *field;
        const char *good[3];
        const char *bad[4];
    };
    const Row rows[] = {
        {"\"brightness\":", "10", "adjustments.brightness", {"-100", "100", "0"}, {"-100.5", "101", "1000", "-101"}},
        {"\"contrast\":", "0", "adjustments.contrast", {"-100", "100", "7.5"}, {"-100.01", "100.5", "255", "-200"}},
        {"\"gamma\":", "1", "adjustments.gamma", {"0.1", "3", "1"}, {"0.09", "0", "3.01", "10"}},
        {"\"blur\":", "0", "adjustments.blur", {"0", "10", "0.5"}, {"-0.1", "10.5", "11", "100"}},
    };
    for (std::size_t r = 0; r < sizeof rows / sizeof rows[0]; ++r) {
        const std::string from = std::string(rows[r].key) + rows[r].current;
        for (int g = 0; g < 3; ++g)
            d.accept(replaced(base, from, rows[r].key + std::string(rows[r].good[g])));
        for (int b = 0; b < 4; ++b)
            d.refuse_at(replaced(base, from, rows[r].key + std::string(rows[r].bad[b])),
                        "compositions.1." + std::string(rows[r].field));
    }
    // threshold is present only while its step is on: when it is present, an integer from 0 to 255.
    const std::string thresh = replaced(base, "\"grayscale\":true", "\"threshold\":128,\"grayscale\":true");
    d.accept(thresh);
    d.accept(replaced(thresh, "\"threshold\":128", "\"threshold\":0"));
    d.accept(replaced(thresh, "\"threshold\":128", "\"threshold\":255"));
    const char *const thresholds[] = {"-1", "256", "12.5", "300"};
    for (std::size_t i = 0; i < sizeof thresholds / sizeof thresholds[0]; ++i) {
        INFO("threshold " << thresholds[i]);
        d.refuse_at(replaced(thresh, "\"threshold\":128", std::string("\"threshold\":") + thresholds[i]),
                    "compositions.1.adjustments.threshold");
    }
    // Booleans and the closed list of invert_mode.
    d.refuse_at(replaced(base, "\"grayscale\":true", "\"grayscale\":1"), "compositions.1.adjustments.grayscale");
    d.refuse_at(replaced(base, "\"invert\":false", "\"invert\":\"false\""), "compositions.1.adjustments.invert");
    d.accept(replaced(base, "\"invert_mode\":\"auto\"", "\"invert_mode\":\"manual\""));
    d.refuse_at(replaced(base, "\"invert_mode\":\"auto\"", "\"invert_mode\":\"none\""),
                "compositions.1.adjustments.invert_mode");
}

TEST_CASE("compositions: a job member pointing to a missing composition is pruned with a warning",
          "[jobs][composition]") {
    Doc d;
    // compute_path and compute_nails name the composition 4, which does not exist (decision C): the member is removed
    // with one warning, and the job is kept. The valid document names its composition 1, which is kept.
    const Validated kept = validate(d.e, d.valid());
    REQUIRE(kept.status >= 0);
    CHECK(kept.errors == 0);
    CHECK(kept.warnings == 0);
    // The document without the member of compute_nails, the text the pruned nails object keeps.
    const std::string stripped = replaced(kept.json, ",\"composition\":1", "");
    // compute_path.composition alone: the member is removed, the job stays.
    const Validated path = validate(d.e, add_to_path(d.valid(), "\"composition\":4"));
    REQUIRE(path.status >= 0);
    CHECK(path.errors == 0);
    CHECK(path.warnings == 1);
    CHECK(path.mentions("compute_path.composition: no composition 4, pruned"));
    CHECK(path.json == kept.json);
    // compute_nails.composition alone: the same, the compute_nails object stays.
    const std::string nails_text = replaced(d.valid(), "\"composition\":1", "\"composition\":4");
    const Validated nails = validate(d.e, nails_text);
    REQUIRE(nails.status >= 0);
    CHECK(nails.errors == 0);
    CHECK(nails.warnings == 1);
    CHECK(nails.mentions("compute_nails.composition: no composition 4, pruned"));
    CHECK(nails.json == stripped);
    // Both: two warnings, the same text once pruned.
    const Validated both = validate(d.e, add_to_path(nails_text, "\"composition\":4"));
    REQUIRE(both.status >= 0);
    CHECK(both.errors == 0);
    CHECK(both.warnings == 2);
    CHECK(both.mentions("compute_path.composition: no composition 4, pruned"));
    CHECK(both.mentions("compute_nails.composition: no composition 4, pruned"));
    CHECK(both.json == stripped);
}

TEST_CASE("compositions: a job on an incomplete composition is kept with a warning", "[jobs][composition]") {
    Doc d;
    // Composition 1 names a picture that the project does not have: it is kept and incomplete (D4). A job that names it
    // takes its support, layout and picture (ADR 0035, point 1), so the picture of the job is the missing one too.
    const std::string gone = "4000";
    const std::string base =
        replaced(d.valid(), "\"image\":" + d.image() + ",\"geometry\"", "\"image\":" + gone + ",\"geometry\"");
    // compute_nails names the composition 1 and the missing picture.
    const std::string nails_text =
        replaced(base, "\"image\":" + d.image() + ",\"placement\"", "\"image\":" + gone + ",\"placement\"");
    const Validated nails = validate(d.e, nails_text);
    REQUIRE(nails.status >= 0);
    CHECK(nails.errors == 0);
    CHECK(nails.warnings == 1);
    CHECK(nails.mentions("jobs.composition_incomplete"));
    CHECK(nails.mentions("compositions.1.image: no picture " + gone));
    CHECK(nails.json == nails_text); // the job and the composition are kept as they are
    // compute_path names the composition 1 and the missing picture, and so does compute_nails: both are kept.
    const std::string path_text =
        add_to_path(in_path(base, "\"image\":" + d.image() + ",", "\"image\":" + gone + ","), "\"composition\":1");
    const Validated path = validate(d.e, path_text);
    REQUIRE(path.status >= 0);
    CHECK(path.errors == 0);
    CHECK(path.warnings == 1);
    CHECK(path.mentions("jobs.composition_incomplete"));
    CHECK(path.json == path_text);
}

TEST_CASE("jobs_validate: mesh.contours is an optional boolean of the mesh object (ADR 0036)", "[jobs][contours]") {
    Doc d;
    const std::string mesh = kMesh;
    // Absent is accepted (an older file, read as yes on a solid shape by the placement), and false is accepted on the
    // photograph of the valid document (a grid, zone only).
    d.accept(d.placed("mesh", mesh));
    d.accept(d.placed("mesh", replaced(mesh, "}", ",\"contours\":false}")));
    // true is the grid following the contours, a fill of solid shapes only (ADR 0044): refused on the photograph,
    // accepted on a solid shape, where an absent member means the same fill.
    refuse_code(d, d.placed("mesh", replaced(mesh, "}", ",\"contours\":true}")), "jobs.fill_not_allowed");
    const std::string solid = replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    d.accept(placed_on(solid, "mesh", replaced(mesh, "}", ",\"contours\":true}")));
    d.accept(placed_on(solid, "mesh", mesh));
    // Any other value is refused with its path.
    d.refuse(d.placed("mesh", replaced(mesh, "}", ",\"contours\":1}")), "compute_nails.mesh.contours");
    d.refuse(d.placed("mesh", replaced(mesh, "}", ",\"contours\":\"yes\"}")), "compute_nails.mesh.contours");
    d.refuse(d.placed("mesh", replaced(mesh, "}", ",\"contours\":null}")), "compute_nails.mesh.contours");
    // The member belongs to the mesh object only: a density object with it is an unknown member (ADR 0025).
    d.refuse(d.placed("density", replaced(kDensity, "}", ",\"contours\":true}")), "compute_nails.density.contours");
}

// ---- spec 010, vector path mode (T009, data-model.md sections 2 and 3, contracts/vector-run.md, motif-layout.md) ----

namespace {

// The valid document with its fill_pattern set to `fill`. The object of the pattern is added by the caller.
std::string with_fill(const Doc &d, const char *fill) {
    return replaced(d.valid(), "\"fill_pattern\":\"none\"", std::string("\"fill_pattern\":\"") + fill + "\"");
}

// A vector request on `layout`, with the frame and the picture of `ids`. `fill` is the pattern token and `object`
// the object of that pattern. The page values are those of contracts/vector-run.md, section 1.
std::string vector_request(const multi_project::Ids &ids, std::uint32_t layout, const std::string &fill,
                           const std::string &object) {
    return "{\"mode\":\"vector\",\"engine\":\"cpu\",\"fill_pattern\":\"" + fill + "\"," + object +
           ",\"frame\":" + std::to_string(ids.frame_a) + ",\"layout\":" + std::to_string(layout) +
           ",\"image\":" + std::to_string(ids.image[0]) + ",\"spools\":[" + std::to_string(ids.spool[0]) +
           "],\"line_count\":100,\"max_length_m\":300,\"error_threshold_pct\":1,\"resolution\":\"standard\","
           "\"start_nail\":null}";
}

// The available memory of the vector checks: the standard level fits.
const std::uint64_t kVectorAvailableBytes = 1024ull * 1024ull * 1024ull;

} // namespace

TEST_CASE("test_pairing_defaults_to_greedy_local", "[jobs][vector]") {
    Doc d;
    // An absent pairing is written back as greedy_local for triangulation and for polygonal_patterns (research R-09).
    const Validated tri = validate(d.e, with_fill(d, "triangulation"));
    REQUIRE(tri.status >= 0);
    CHECK(tri.errors == 0);
    CHECK(tri.json.find("\"pairing\":\"greedy_local\"") != std::string::npos);
    CHECK(validate(d.e, tri.json).json == tri.json);
    const Validated poly = validate(d.e, add_to_path(with_fill(d, "polygonal_patterns"), kPolygonal));
    REQUIRE(poly.status >= 0);
    CHECK(poly.errors == 0);
    CHECK(poly.json.find("\"pairing\":\"greedy_local\"") != std::string::npos);
    // A pairing that is given is kept.
    const Validated exact = validate(d.e, add_to_path(with_fill(d, "triangulation"), "\"pairing\":\"exact\""));
    REQUIRE(exact.status >= 0);
    CHECK(exact.errors == 0);
    CHECK(exact.json.find("\"pairing\":\"exact\"") != std::string::npos);
    CHECK(exact.json.find("\"pairing\":\"greedy_local\"") == std::string::npos);
}

TEST_CASE("test_pairing_rejects_unknown_token", "[jobs][vector]") {
    Doc d;
    // The closed list is greedy_local and exact: any other value, and null, is refused with its path.
    const std::string tri = add_to_path(with_fill(d, "triangulation"), "\"pairing\":\"greedy_local\"");
    d.accept(tri);
    const char *const bad[] = {"\"Exact\"", "\"greedy\"", "\"two_opt\"", "\"\"", "1", "null"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i)
        d.refuse(replaced(tri, "\"pairing\":\"greedy_local\"", std::string("\"pairing\":") + bad[i]),
                 "compute_path.pairing");
    const std::string poly = add_to_path(add_to_path(with_fill(d, "polygonal_patterns"), kPolygonal),
                                         "\"pairing\":\"exact_pairing\"");
    d.refuse(poly, "compute_path.pairing");
}

TEST_CASE("test_pairing_on_hatching_refused_foreign_member", "[jobs][vector]") {
    Doc d;
    // Hatching reads no pairing: a pairing in its request is a member of another pattern (D3, ADR 0028).
    const std::string hatch = add_to_path(with_fill(d, "hatching"), kHatching);
    d.accept(hatch);
    d.refuse(add_to_path(hatch, "\"pairing\":\"greedy_local\""), "compute_path.pairing");
    d.refuse(add_to_path(hatch, "\"pairing\":\"exact\""), "compute_path.pairing");
}

TEST_CASE("test_pairing_on_eulerian_path_refused_foreign_member", "[jobs][vector]") {
    Doc d;
    // The Eulerian path and the absence of a pattern read no pairing either (D3).
    const std::string euler = with_fill(d, "eulerian_path");
    d.accept(euler);
    d.refuse(add_to_path(euler, "\"pairing\":\"greedy_local\""), "compute_path.pairing");
    d.refuse(add_to_path(euler, "\"pairing\":\"exact\""), "compute_path.pairing");
    d.refuse(add_to_path(d.valid(), "\"pairing\":\"exact\""), "compute_path.pairing");
}

TEST_CASE("test_job_carries_motif_member", "[jobs][vector]") {
    Doc d;
    // The picture of the request is a solid-shape picture: its type is set in compute.json (images, adjustments).
    const std::string solid = replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    // A layout made with a hatching motif of 45 degrees and 5 mm (contracts/motif-layout.md, section 1).
    const std::string motif =
        "{\"name\":\"Hatched\",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5}}}";
    const std::vector<loomora_nail> nails = multi_project::ring_2d(24, 200.0);
    std::uint32_t layout = 0;
    REQUIRE(loomora_editor_add_layout(d.e, d.ids.frame_a, motif.c_str(), &nails[0], nails.size(), &layout) == 0);
    // compute.json holds the parameters of the layouts (the minimum distance and the nail diameter): the new layout has its own.
    const std::string with_layout =
        replaced(solid, "\"layouts\":{\"" + d.layout() + "\":{",
                 "\"layouts\":{\"" + std::to_string(layout) + "\":{\"min_distance_mm\":5,\"nail_diameter_mm\":2},\"" +
                     d.layout() + "\":{");
    REQUIRE(set_compute(d.e, with_layout.c_str()) == 0);
    const Opened saved(save_memory(d.e));
    char msg[256];
    // The motif reaches the request: a request of its own pattern and parameters is accepted.
    const std::string hatching =
        vector_request(d.ids, layout, "hatching", "\"hatching\":{\"angle_deg\":45,\"step_mm\":5}");
    msg[0] = '\0';
    const int32_t accepted = loomora_path_validate(saved.p, hatching.c_str(), kVectorAvailableBytes, msg, sizeof msg);
    INFO("loomora_path_validate: " << msg);
    CHECK(accepted == 0);
    // Another pattern is refused, and the reason names the pattern of the motif (V5b, FR-019 a).
    const std::string triangulation =
        vector_request(d.ids, layout, "triangulation", "\"triangulation\":{\"spacing_mm\":10}");
    msg[0] = '\0';
    CHECK(loomora_path_validate(saved.p, triangulation.c_str(), kVectorAvailableBytes, msg, sizeof msg) != 0);
    CHECK(std::strstr(msg, "the layout is the motif of hatching, not of triangulation") != nullptr);
    // Another parameter is refused, and the reason names it (V5).
    const std::string angle =
        vector_request(d.ids, layout, "hatching", "\"hatching\":{\"angle_deg\":30,\"step_mm\":5}");
    msg[0] = '\0';
    CHECK(loomora_path_validate(saved.p, angle.c_str(), kVectorAvailableBytes, msg, sizeof msg) != 0);
    CHECK(std::strstr(msg, "angle_deg") != nullptr);
}

// ---- spec 011, the nails wizard: the fills of compute_nails and the layout kept by a composition (ADR 0044) ------------

TEST_CASE("compute_nails: a picture-dependent fill needs a composition (jobs.composition_required)", "[jobs][nails]") {
    Doc d;
    // edge without its composition 1.
    refuse_code(d, replaced(d.valid(), "\"composition\":1,", ""), "jobs.composition_required");
    // density, motif and mesh with contours read the picture too.
    refuse_code(d, replaced(d.placed("density", kDensity), "\"composition\":1,", ""), "jobs.composition_required");
    refuse_code(d, replaced(placed_on(d.valid(), "motif", kMotifObject), "\"composition\":1,", ""),
                "jobs.composition_required");
    refuse_code(d, replaced(d.placed("mesh", replaced(kMesh, "}", ",\"contours\":true}")), "\"composition\":1,", ""),
                "jobs.composition_required");
    // A mesh without contours is the grid, zone only: it needs no composition on the photograph.
    d.accept(replaced(d.placed("mesh", kMesh), "\"composition\":1,", ""));
    // Outline needs none either.
    d.accept(replaced(d.placed("outline", ""), "\"composition\":1,", ""));
}

TEST_CASE("compute_nails: a picture-dependent fill holds no nails member (jobs.nails_not_allowed)", "[jobs][nails]") {
    Doc d;
    refuse_code(d, replaced(d.valid(), "\"count\":200", "\"nails\":[],\"count\":200"), "jobs.nails_not_allowed");
    refuse_code(d, replaced(d.placed("density", kDensity), "\"count\":200", "\"nails\":[],\"count\":200"),
                "jobs.nails_not_allowed");
    const std::string solid = replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    refuse_code(d, replaced(placed_on(solid, "motif", kMotifObject), "\"count\":200", "\"nails\":[],\"count\":200"),
                "jobs.nails_not_allowed");
}

TEST_CASE("compute_nails: a fill the picture type does not allow is refused (jobs.fill_not_allowed)", "[jobs][nails]") {
    Doc d;
    // The motif and the grid following the contours are the fills of solid shapes: on the photograph they are refused.
    refuse_code(d, placed_on(d.valid(), "motif", kMotifObject), "jobs.fill_not_allowed");
    refuse_code(d, d.placed("mesh", replaced(kMesh, "}", ",\"contours\":true}")), "jobs.fill_not_allowed");
    // The same fills on a solid shape are accepted, and so is every other fill of the photograph.
    const std::string solid = replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    d.accept(placed_on(solid, "motif", kMotifObject));
    d.accept(placed_on(solid, "edge", kEdge));
    d.accept(d.placed("density", kDensity));
    d.accept(d.placed("mesh", kMesh));
}

TEST_CASE("compute_nails: the motif placement needs its motif object (spec 011, data-model.md)", "[jobs][nails]") {
    Doc d;
    const std::string solid = replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    // The motif object is required by the placement and refused for any other placement.
    d.accept(placed_on(solid, "motif", kMotifObject));
    d.refuse(placed_on(solid, "motif", ""), "compute_nails.motif");
    d.refuse(placed_on(solid, "motif", ",\"motif\":5"), "compute_nails.motif");
    d.refuse(placed_on(solid, "outline", kMotifObject), "compute_nails.motif");
    d.refuse(placed_on(solid, "edge", kMotifObject + std::string(kEdge)), "compute_nails.motif");
}

TEST_CASE("compute_nails: a job on an incomplete composition is not checked against the picture", "[jobs][nails]") {
    Doc d;
    // An edge fill over a composition that names no picture is not checked against the picture (the composition is
    // incomplete, ADR 0035): the warning reports it, and the fill is not refused.
    const std::string gone = "4000";
    const std::string text =
        replaced(d.valid(), "\"image\":" + d.image() + ",\"geometry\"", "\"image\":" + gone + ",\"geometry\"");
    const Validated v = validate(d.e, text);
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.mentions("jobs.composition_incomplete"));
}

TEST_CASE("compute.json: a layout used by a composition cannot be removed (jobs.zone_in_use)", "[jobs][composition]") {
    Doc d;
    // Composition 1 uses layout_a1 of frame_a: the layout and the frame that holds it are refused, with or without the
    // confirmation of their results.
    const std::string text = "{\"version\":1,\"next_composition_id\":2,\"compositions\":{\"1\":" +
                             valid_composition(d.frame(), d.layout(), d.image()) + "}}";
    REQUIRE(set_compute(d.e, text.c_str()) == 0);
    CHECK(loomora_editor_remove_item(d.e, LOOMORA_KIND_LAYOUT, d.ids.layout_a1, 0) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_remove_item(d.e, LOOMORA_KIND_LAYOUT, d.ids.layout_a1, 1) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_editor_remove_item(d.e, LOOMORA_KIND_FRAME, d.ids.frame_a, 1) == LOOMORA_ERR_INVALID_ITEM);
    {
        const Opened s(save_memory(d.e));
        const std::vector<std::uint32_t> layouts = s.ids(LOOMORA_KIND_LAYOUT);
        CHECK(std::find(layouts.begin(), layouts.end(), d.ids.layout_a1) != layouts.end());
        const std::vector<std::uint32_t> frames = s.ids(LOOMORA_KIND_FRAME);
        CHECK(std::find(frames.begin(), frames.end(), d.ids.frame_a) != frames.end());
    }
    // A layout that no composition uses is removed, with its results when they are confirmed.
    CHECK(loomora_editor_remove_item(d.e, LOOMORA_KIND_LAYOUT, d.ids.layout_a2, 1) == 0);
}
