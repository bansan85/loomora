// loomora_editor_set_compute (ADR 0029): the official entry compute.json that stores the compute parameters. Set,
// replace and remove; text that is not well-formed JSON is refused with LOOMORA_ERR_INVALID; the entry survives a save,
// a reopen for edit and a save again; kept by a light export and by a full one; setting it removes no result. Names
// that are not x-<namespace>/<path> are refused by loomora_editor_set_extension. Everything goes through the public C API.
// The loomora_jobs_validate cases (T016: the frozen schema of ADR 0025, ranges, closed token lists, edge /
// density / mesh rules, pruned ids, unknown members kept) follow, on the same public C API, then the cases of
// ADR 0028 (targets, the pattern and algorithm objects, seed, compare_strategies, the item ids, spools and
// result_name of the compute of a String, and the defaults for the members a file lacks), then the cases of ADR
// 0033 (the anchored rules of an image, the threshold rule for both detectors, the minimum distance). Then the
// cases of spec 014 (Strings in compute.json, image geometry, the anchored rules and the nail sources), then the
// cases of spec 010 (the pairing member of the compute, and a layout motif seen by a vector request, T009).
// Then the cases of ADR 0048 (the anchored sets of an image, and the set a String names), and the
// anchored set that each solid shape image needs.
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
    // The anchored sets, as the JSON array of loomora_project_anchored_json.
    std::string anchored_sets() const {
        const int64_t n = loomora_project_anchored_json(p, nullptr, 0);
        REQUIRE(n >= 2);
        std::string s(static_cast<std::size_t>(n), '\0');
        REQUIRE(loomora_project_anchored_json(p, reinterpret_cast<std::uint8_t *>(&s[0]),
                                              s.size()) == n);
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

// What loomora_jobs_validate gave back: the status (length of the normalized JSON or a negative code), the
// normalized text and the issues of the report as "severity|code|kind|id|message" lines.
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

// `text` with the first occurrence of `from` after the compute object replaced by `to`.
std::string in_path(const std::string &text, const std::string &from, const std::string &to) {
    const std::size_t start = text.find("\"compute\":{");
    REQUIRE(start != std::string::npos);
    const std::size_t at = text.find(from, start);
    REQUIRE(at != std::string::npos);
    return text.substr(0, at) + to + text.substr(at + from.size());
}

// `text` with the member `object` (`"name":{...}`) added at the end of compute.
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
// A targets member is dropped when read and never written.
const char kTargets[] = ",\"targets\":{\"outer\":true,\"exclusions\":false,\"interior\":false}";
const char kSeedCompare[] = ",\"seed\":42,\"compare_strategies\":false";
// The count and seed of a fill (ADR 0033, point 1; spec 011, section H): both required.
const char kCountSeed[] = ",\"max_nails\":200,\"seed\":\"0123456789abcdef\"";
// The motif object of a motif fill (spec 011, data-model.md): a member of its own, beside edge.
const char kMotifObject[] = ",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5}}";

// The valid document: an anchored String over the bare frame (no layout) and the image 1 (a
// photograph), which names the Edge set 1 of the image (ADR 0048, point 6). Its compute holds the
// members of a String's compute (contracts/compute-json.md section 1.1).
struct Doc {
    multi_project::Ids ids;
    loomora_editor *e;
    std::uint32_t bare;
    Doc() : e(nullptr), bare(0) {
        REQUIRE(multi_project::build_small(&e, &ids) == 0);
        const std::string frame = multi_project::rect_json("Bare", 500, 500);
        REQUIRE(loomora_editor_add_frame(e, frame.c_str(), &bare) == 0);
        // The anchored set 1 of the image, which the valid document names (ADR 0048, point 1).
        std::uint32_t set = 0;
        REQUIRE(loomora_editor_add_anchored(e, ids.image[0], "{\"name\":\"Edge\"}", &set) == 0);
        REQUIRE(set == 1);
    }
    ~Doc() { loomora_editor_close(e); }
    std::string frame() const { return std::to_string(bare); }
    std::string layout() const { return std::to_string(ids.layout_a1); }
    std::string image() const { return std::to_string(ids.image[0]); }
    std::string spool(int i) const { return std::to_string(ids.spool[i]); }
    // The anchored set 1 of the image: the last member of compute.json (ADR 0048, point 3), with
    // its member image first.
    std::string anchored_member() const {
        return ",\"anchored\":{\"1\":{\"image\":" + image() +
               ",\"placement\":\"edge\",\"max_nails\":200,\"seed\":\"0123456789abcdef\","
               "\"min_distance_mm\":5,\"nail_diameter_mm\":2" +
               std::string(kEdge) + "}},\"next_anchored_id\":2";
    }
    std::string valid() const {
        return "{\"version\":1,\"network\":{\"mode\":\"local\"},\"layouts\":{\"" + layout() +
               "\":{\"min_distance_mm\":5,\"nail_diameter_mm\":2}},\"images\":{\"" + image() +
               "\":{\"adjustments\":{\"brightness\":10,\"contrast\":-5,\"gamma\":1.5,\"blur\":2,"
               "\"threshold\":128,\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\","
               "\"type\":\"photograph\",\"mode\":\"gray\"},"
               "\"geometry\":{\"rotation\":90,\"flip_horizontal\":false,\"flip_vertical\":false}}},"
               "\"next_string_id\":2,\"strings\":{\"1\":{\"name\":\"Portrait\","
               "\"frame\":" +
               frame() + ",\"anchored\":1,\"image\":" + image() +
               ",\"placement\":{\"zoom\":120,\"pan\":{\"x\":0.05,\"y\":-0.02},"
               "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":2.5,\"height\":2.5}},"
               "\"spools\":[" +
               spool(0) + "," + spool(1) +
               "],\"compute\":{"
               "\"mode\":\"photo\",\"algorithm\":\"greedy\",\"fill_pattern\":\"none\","
               "\"max_length_m\":500,\"error_threshold_pct\":5,\"start_nail\":null,"
               "\"line_count\":3000,\"string_diameter_mm\":0.5,\"contrast\":0,"
               "\"resolution\":\"standard\",\"engine\":\"auto\",\"strategy\":\"sequential\","
               "\"result_name\":\"Run 1\"" +
               std::string(kSeedCompare) + "}}}" + anchored_member() + "}";
    }
    // `placed` on a solid shape: the grid and the motif need one (ADR 0044).
    std::string solid_placed(const char *placement, const std::string &objects) const {
        const std::string solid = replaced(valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
        return replaced(replaced(solid, "\"placement\":\"edge\"", std::string("\"placement\":\"") + placement + "\""),
                        kEdge, objects);
    }
    // `valid()` with the first occurrence of `from` replaced by `to`.
    std::string with(const std::string &from, const std::string &to) const { return replaced(valid(), from, to); }
    // `valid()` with the placement and the edge object replaced.
    std::string placed(const char *placement, const std::string &objects) const {
        return replaced(with("\"placement\":\"edge\"", std::string("\"placement\":\"") + placement + "\""), kEdge,
                        objects);
    }
    // valid() as a String on the fixed nail set of frame_a. It names no anchored set and the image
    // keeps none: a String has one nail source (contracts/compute-json.md section 1.2). The set 1
    // still exists, so next_anchored_id stays (ADR 0048, point 4).
    std::string fixed() const {
        const std::string unanchored =
            replaced(replaced(valid(), anchored_member(), ",\"next_anchored_id\":2"), "\"anchored\":1,", "");
        return replaced(unanchored, "\"frame\":" + frame() + ",\"image\":",
                        "\"frame\":" + std::to_string(ids.frame_a) + ",\"layout\":" + layout() + ",\"image\":");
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

// `base` (a document of d.valid()) with the placement of its fill set to `placement` and its edge object replaced by
// `object` (a member text with its leading comma, or empty).
std::string placed_on(const std::string &base, const char *placement, const std::string &object) {
    return replaced(replaced(base, "\"placement\":\"edge\"", std::string("\"placement\":\"") + placement + "\""), kEdge,
                    object);
}

} // namespace

TEST_CASE("jobs_validate: a valid document is accepted and normalized without change", "[jobs]") {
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
    // The fixture's anchored set already gives the project a compute.json (next_anchored_id).
    const std::string compute = Opened(save_memory(d.e)).text(kCompute);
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
    CHECK(Opened(save_memory(d.e)).text(kCompute) == compute);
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
    // The frame and the image of the String are required.
    d.refuse(replaced(d.valid(), "\"frame\":" + d.frame() + ",", ""), "strings.1.frame");
    d.refuse(replaced(d.valid(), "\"image\":" + d.image() + ",\"placement\"", "\"placement\""), "strings.1.image");
    d.refuse(d.with("\"placement\":\"edge\"", "\"x\":1"), "anchored.1.placement");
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
        d.refuse(d.with(members[i], ""), std::string("strings.1.compute.") + names[i]);
    d.refuse(d.with(",\"strategy\":\"sequential\"", ""), "strings.1.compute.strategy");
}

TEST_CASE("jobs_validate: String compute string_diameter_mm is optional, and checked when present", "[jobs]") {
    // The string is the diameter of the spool of the job (research D15): a file without the member is accepted, and a
    // file that still holds it keeps the range of more than 0 up to 100 mm.
    Doc d;
    d.accept(d.with("\"string_diameter_mm\":0.5,", ""));
    d.refuse(d.with("\"string_diameter_mm\":0.5", "\"string_diameter_mm\":0"), "strings.1.compute.string_diameter_mm");
    d.refuse(d.with("\"string_diameter_mm\":0.5", "\"string_diameter_mm\":100.5"), "strings.1.compute.string_diameter_mm");
}

TEST_CASE("jobs_validate: String compute contrast is optional, and checked when present", "[jobs]") {
    // The Compute path page does not write the contrast, and the computation does not use it (ADR 0039): a file
    // without the member is accepted, and a file that holds it is checked against the range from -100 to 100.
    Doc d;
    d.accept(d.with("\"contrast\":0,", ""));
    d.accept(d.with("\"contrast\":0", "\"contrast\":-100"));
    d.accept(d.with("\"contrast\":0", "\"contrast\":100"));
    d.refuse(d.with("\"contrast\":0", "\"contrast\":-100.5"), "strings.1.compute.contrast");
    d.refuse(d.with("\"contrast\":0", "\"contrast\":100.5"), "strings.1.compute.contrast");
}

TEST_CASE("jobs_validate: a String compute without transparency is accepted", "[jobs]") {
    // The opacity of a job is the spool's: String compute has no transparency member.
    Doc d;
    CHECK(d.valid().find("\"transparency\"") == std::string::npos);
    const Validated v = validate(d.e, d.valid());
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 0);
    CHECK(v.json == d.valid());
}

TEST_CASE("jobs_validate: a String compute transparency is kept as an unknown member, never read", "[jobs]") {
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
        d.refuse(d.with("\"engine\":\"auto\"", std::string("\"engine\":") + bad_engines[i]), "strings.1.compute.engine");
    d.accept(d.with("\"sequential\"", "\"interleaved\""));
    const char *const bad_strategies[] = {"\"parallel\"", "\"Sequential\"", "\"\"", "0", "null"};
    for (int i = 0; i < 5; ++i)
        d.refuse(d.with("\"strategy\":\"sequential\"", std::string("\"strategy\":") + bad_strategies[i]),
                 "strings.1.compute.strategy");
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
        {"\"mode\":", "\"photo\"", "strings.1.compute.mode", {"photo", "vector", nullptr, nullptr, nullptr},
         {"greedy", "Photo", "a"}},
        {"\"algorithm\":", "\"greedy\"", "strings.1.compute.algorithm",
         {"greedy", "least_squares", "metaheuristic", nullptr, nullptr}, {"genetic", "Greedy", "photo"}},
        {"\"fill_pattern\":", "\"none\"", "strings.1.compute.fill_pattern",
         {"none", "hatching", "triangulation", "polygonal_patterns", "eulerian_path"}, {"dots", "polygonal patterns", "a"}},
        {"\"resolution\":", "\"standard\"", "strings.1.compute.resolution",
         {"standard", "high_quality", "low_memory", nullptr, nullptr}, {"ultra", "High_Quality", "1px"}},
    };
    for (std::size_t r = 0; r < sizeof rows / sizeof rows[0]; ++r) {
        const std::string from = std::string(rows[r].key) + rows[r].current;
        // "mode" is two fields: the second row of it is the one of String compute, found after the first.
        const bool path_mode = std::string(rows[r].field) == "strings.1.compute.mode";
        auto swap = [&](const std::string &value) {
            const std::string text = d.valid();
            const std::size_t at = text.find(from, path_mode ? text.find("\"compute\":{") : 0);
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
    // placement: the closed list of anchored placements; outline is a fixed nail fill and is refused.
    d.refuse(d.placed("outline", ""), "anchored.1.placement");
    d.refuse(d.with("\"placement\":\"edge\"", "\"placement\":\"random\""), "anchored.1.placement");
    d.refuse(d.with("\"placement\":\"edge\"", "\"placement\":\"Edge\""), "anchored.1.placement");
    d.refuse(d.with("\"placement\":\"edge\"", "\"placement\":3"), "anchored.1.placement");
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
        {"\"blur\":", "2", "adjustments.blur", {"0", "100", "0.5"}, {"-0.1", "100.5", "101", "1000"}},
        {"\"threshold\":", "128", "adjustments.threshold", {"0", "255", "1"}, {"-1", "256", "12.5", "300"}},
        {"\"string_diameter_mm\":", "0.5", "strings.1.compute.string_diameter_mm", {"0.01", "100", "1"},
         {"0", "-1", "100.1", "500"}},
        {"\"contrast\":", "0", "strings.1.compute.contrast", {"-100", "100", "30.5"}, {"-101", "100.1", "1000", "-100.1"}},
        {"\"max_length_m\":", "500", "strings.1.compute.max_length_m", {"0.001", "100000", "12.5"},
         {"0", "-1", "100000.5", "1000000"}},
        {"\"error_threshold_pct\":", "5", "strings.1.compute.error_threshold_pct", {"0", "100", "0.5"},
         {"-0.1", "100.1", "-1", "1000"}},
        {"\"line_count\":", "3000", "strings.1.compute.line_count", {"1", "100000", "3000"},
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
    const char *const id_members[] = {"frame", "image"};
    for (int m = 0; m < 2; ++m)
        for (int i = 0; i < 6; ++i) {
            const std::string text = d.valid();
            const std::string key = std::string("\"") + id_members[m] + "\":";
            const std::size_t at = text.find(key, text.find("\"strings\"")) + key.size();
            const std::size_t end = text.find_first_of(",}", at);
            d.refuse(text.substr(0, at) + bad_ids[i] + text.substr(end), std::string("strings.1.") + id_members[m]);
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
    d.refuse(d.placed("outline", ""), "anchored.1.placement");
    d.accept(d.placed("edge", edge));
    d.accept(d.placed("density", density));
    d.accept(d.solid_placed("mesh", mesh));
    // A missing object, or an object for another placement, is refused.
    d.refuse(d.placed("edge", ""), "anchored.1.edge");
    d.refuse(d.placed("density", ""), "anchored.1.density");
    d.refuse(d.solid_placed("mesh", ""), "anchored.1.mesh");
    // outline is not an anchored placement, so the placement is refused before the objects.
    d.refuse(d.placed("outline", edge), "anchored.1.placement");
    d.refuse(d.placed("outline", density), "anchored.1.placement");
    d.refuse(d.placed("outline", mesh), "anchored.1.placement");
    // The object of another placement is kept and checked (ADR 0049, point 5).
    const std::string others[] = {d.placed("edge", edge + density),
                                  d.placed("density", density + mesh),
                                  d.solid_placed("mesh", edge + mesh)};
    for (int i = 0; i < 3; ++i) {
        d.accept(others[i]);
        CHECK(validate(d.e, others[i]).json == others[i]);
    }
    d.refuse(d.placed("edge", edge + replaced(density, "40", "101")), "anchored.1.density.percent");
    d.refuse(d.placed("density", density + replaced(mesh, "10", "0")),
             "anchored.1.mesh.grid_spacing_mm");
    d.refuse(d.solid_placed("mesh", replaced(edge, "150", "256") + mesh),
             "anchored.1.edge.high_threshold");
    d.refuse(d.with(edge, ",\"edge\":5"), "anchored.1.edge");
    // edge members.
    d.refuse(d.with("\"detector\":\"canny\"", "\"detector\":\"laplace\""),
             "anchored.1.edge.detector");
    d.accept(d.with("\"detector\":\"canny\"", "\"detector\":\"sobel\""));
    d.refuse(d.with("\"low_threshold\":50", "\"low_threshold\":-1"),
             "anchored.1.edge.low_threshold");
    d.refuse(d.with("\"low_threshold\":50", "\"low_threshold\":256"),
             "anchored.1.edge.low_threshold");
    d.refuse(d.with("\"low_threshold\":50", "\"low_threshold\":50.5"),
             "anchored.1.edge.low_threshold");
    d.refuse(d.with("\"high_threshold\":150", "\"high_threshold\":256"),
             "anchored.1.edge.high_threshold");
    d.refuse(d.with("\"high_threshold\":150", "\"high_threshold\":49"),
             "anchored.1.edge.high_threshold");
    d.accept(d.with("\"high_threshold\":150", "\"high_threshold\":50")); // equal is allowed
    d.accept(d.with("\"low_threshold\":50", "\"low_threshold\":0"));
    d.refuse(d.with("\"low_threshold\":50,", ""), "anchored.1.edge.low_threshold");
    d.refuse(d.with("\"detector\":\"canny\",", ""), "anchored.1.edge.detector");
    d.refuse(d.with("\"high_threshold\":150}", "\"high_threshold\":150,\"extra\":1}"),
             "anchored.1.edge.extra");
    // density members.
    const char *const methods[] = {"blue_noise", "voronoi_halftoning", "poisson_disk_sampling"};
    for (int i = 0; i < 3; ++i)
        d.accept(d.placed("density", replaced(density, "blue_noise", methods[i])));
    d.refuse(d.placed("density", replaced(density, "blue_noise", "white_noise")),
             "anchored.1.density.method");
    d.accept(d.placed("density", replaced(density, "40", "0")));
    d.accept(d.placed("density", replaced(density, "40", "100")));
    d.refuse(d.placed("density", replaced(density, "40", "100.5")), "anchored.1.density.percent");
    d.refuse(d.placed("density", replaced(density, "40", "-1")), "anchored.1.density.percent");
    d.refuse(d.placed("density", replaced(density, ",\"percent\":40", "")),
             "anchored.1.density.percent");
    d.refuse(d.placed("density", replaced(density, "}", ",\"levels\":3}")),
             "anchored.1.density.levels");
    // mesh members.
    d.accept(d.solid_placed("mesh", replaced(mesh, "adaptive_grid", "delaunay_triangulation")));
    d.refuse(d.solid_placed("mesh", replaced(mesh, "adaptive_grid", "quad")),
             "anchored.1.mesh.method");
    d.accept(d.solid_placed("mesh", replaced(mesh, "10", "1")));
    d.accept(d.solid_placed("mesh", replaced(mesh, "10", "100")));
    d.refuse(d.solid_placed("mesh", replaced(mesh, "10", "0.99")),
             "anchored.1.mesh.grid_spacing_mm");
    d.refuse(d.solid_placed("mesh", replaced(mesh, "10", "100.1")),
             "anchored.1.mesh.grid_spacing_mm");
    d.refuse(d.solid_placed("mesh", replaced(mesh, ",\"grid_spacing_mm\":10", "")),
             "anchored.1.mesh.grid_spacing_mm");
    d.refuse(d.solid_placed("mesh", replaced(mesh, "}", ",\"subdivisions\":2}")),
             "anchored.1.mesh.subdivisions");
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
    // A String with a dangling frame or image is kept incomplete (ADR 0035): its members stay, and the one warning
    // names the missing item.
    const char *const members[] = {"frame", "image"};
    for (int i = 0; i < 2; ++i) {
        std::string text = d.valid();
        const std::string key = std::string("\"") + members[i] + "\":";
        const std::size_t at = text.find(key, text.find("\"strings\"")) + key.size();
        const std::size_t end = text.find_first_of(",}", at);
        text = text.substr(0, at) + gone + text.substr(end);
        const Validated v = validate(d.e, text);
        INFO(members[i]);
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(v.warnings == 1);
        CHECK(v.mentions("jobs.string_incomplete"));
        const std::string what = i == 0 ? "frame " : "image ";
        CHECK(v.mentions(std::string("strings.1.") + members[i] + ": no " + what + gone));
        CHECK(v.json.find("\"compute\"") != std::string::npos);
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
    // The images entry of the image and the rules of its anchored set are pruned, and the String
    // that names the image is kept incomplete: three warnings (ADR 0048, point 9).
    CHECK(v.warnings == 3);
    CHECK(v.mentions("images." + d.image()));
    CHECK(v.mentions("anchored.1: no anchored set 1, pruned"));
    CHECK(v.mentions("strings.1.image: no image " + d.image()));
    CHECK(v.json.find("\"strings\"") != std::string::npos);
    CHECK(v.json.find("\"compute\"") != std::string::npos);
}

TEST_CASE("jobs_validate: String compute start_nail, and a nail_count member", "[jobs]") {
    Doc d;
    // On a fixed String, start_nail: null and an integer from 0 to 4294967295 are accepted and never pruned, even when no nail
    // or layout of the project has that id (it is checked when a computation starts, not here).
    const char *const good[] = {"null", "0", "1", "7", "4294967295"};
    for (std::size_t i = 0; i < sizeof good / sizeof good[0]; ++i) {
        const std::string text = replaced(d.fixed(), "\"start_nail\":null", std::string("\"start_nail\":") + good[i]);
        const Validated v = validate(d.e, text);
        INFO("start_nail " << good[i]);
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(v.warnings == 0);
        CHECK(v.json == text);
    }
    // On an anchored String start_nail is null (contracts/compute-json.md section 1.2): an integer is refused.
    d.refuse(d.with("\"start_nail\":null", "\"start_nail\":0"), "strings.1.compute.start_nail");
    const char *const bad[] = {"-1", "4294967296", "1.5", "\"3\"", "true", "[1]", "1e2"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i)
        d.refuse(d.with("\"start_nail\":null", std::string("\"start_nail\":") + bad[i]), "strings.1.compute.start_nail");
    // A file that holds nail_count: it is read and ignored (kept as an unknown member, never checked), and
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
    const std::string text = replaced(d.fixed(), "\"start_nail\":null", "\"start_nail\":12");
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
    // The anchored object is closed: an unknown member is refused.
    d.refuse(d.with("\"placement\":\"edge\"", "\"placement\":\"edge\",\"hint\":false"),
             "anchored.1.hint");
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
const char kLeastSquares[] = "\"least_squares\":{\"regularization_lambda\":0.1,\"non_negative\":false}";
const char kMetaheuristic[] = "\"metaheuristic\":{\"variant\":\"genetic_algorithm\",\"iterations\":10000}";

} // namespace

TEST_CASE("jobs_validate: a targets member opens, is ignored and is not written back (FR-013)", "[jobs]") {
    Doc d;
    // A file that holds targets opens whatever the value, and the member is dropped.
    const Validated v = validate(d.e, d.with(kSeedCompare, std::string(kSeedCompare) + kTargets));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json.find("\"targets\"") == std::string::npos);
    CHECK(v.json == d.valid());
    d.accept(d.with(kSeedCompare, std::string(kSeedCompare) + ",\"targets\":[1]"));
    d.accept(d.with(kSeedCompare, std::string(kSeedCompare) + ",\"targets\":{\"outer\":1}"));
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
    d.refuse(
        d.placed("edge",
                 ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150,"
                 "\"black_white_threshold\":256}"),
        "anchored.1.edge.black_white_threshold");
    d.refuse(
        d.placed("edge",
                 ",\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150,"
                 "\"black_white_threshold\":-1}"),
        "anchored.1.edge.black_white_threshold");
    // An absent member is not added: the placement then uses the automatic threshold of the image.
    const Validated absent = validate(d.e, d.valid());
    REQUIRE(absent.status >= 0);
    CHECK(absent.json.find("black_white_threshold") == std::string::npos);
}

TEST_CASE("jobs_validate: hatching is checked when present, whichever fill_pattern", "[jobs]") {
    Doc d;
    const std::string hatch_base = replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"hatching\"");
    // The object of a pattern that is not chosen is kept: it is accepted when valid.
    d.accept(add_to_path(d.valid(), kHatching)); // fill_pattern none
    d.accept(add_to_path(
        replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"polygonal_patterns\""),
        kHatching));
    d.accept(add_to_path(
        replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"triangulation\""),
        kHatching));
    d.accept(add_to_path(hatch_base, kHatching));
    // A value out of range is refused with its member named, whichever pattern is chosen.
    d.refuse(add_to_path(replaced(d.valid(), "\"fill_pattern\":\"none\"",
                                  "\"fill_pattern\":\"polygonal_patterns\""),
                         "\"hatching\":{\"angle_deg\":45,\"step_mm\":0}"),
             "strings.1.compute.hatching.step_mm");
    d.refuse(add_to_path(replaced(d.valid(), "\"fill_pattern\":\"none\"",
                                  "\"fill_pattern\":\"triangulation\""),
                         "\"hatching\":{\"angle_deg\":181,\"step_mm\":5}"),
             "strings.1.compute.hatching.angle_deg");
    d.refuse(add_to_path(hatch_base, "\"hatching\":{\"angle_deg\":45,\"step_mm\":0}"),
             "strings.1.compute.hatching.step_mm");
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
    d.refuse(add_to_path(base, Hatch::make("-0.1", "5")), "strings.1.compute.hatching.angle_deg");
    d.refuse(add_to_path(base, Hatch::make("180.1", "5")), "strings.1.compute.hatching.angle_deg");
    d.refuse(add_to_path(base, Hatch::make("\"45\"", "5")), "strings.1.compute.hatching.angle_deg");
    d.refuse(add_to_path(base, Hatch::make("45", "0.99")), "strings.1.compute.hatching.step_mm");
    d.refuse(add_to_path(base, Hatch::make("45", "100.1")), "strings.1.compute.hatching.step_mm");
    d.refuse(add_to_path(base, Hatch::make("45", "null")), "strings.1.compute.hatching.step_mm");
    d.refuse(add_to_path(base, "\"hatching\":{\"angle_deg\":45}"), "strings.1.compute.hatching.step_mm");
    d.refuse(add_to_path(base, "\"hatching\":{\"step_mm\":5}"), "strings.1.compute.hatching.angle_deg");
    d.refuse(add_to_path(base, "\"hatching\":{\"angle_deg\":45,\"step_mm\":5,\"offset\":1}"),
             "strings.1.compute.hatching.offset");
    d.refuse(add_to_path(base, "\"hatching\":5"), "strings.1.compute.hatching");
    d.refuse(add_to_path(base, "\"hatching\":[45,5]"), "strings.1.compute.hatching");
}

TEST_CASE("jobs_validate: polygonal_patterns is checked when present, whichever fill_pattern",
          "[jobs]") {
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
    d.refuse(add_to_path(base, Poly::make("\"hexagons\"", "10")), "strings.1.compute.polygonal_patterns.shape");
    d.refuse(add_to_path(base, Poly::make("\"Squares\"", "10")), "strings.1.compute.polygonal_patterns.shape");
    d.refuse(add_to_path(base, Poly::make("1", "10")), "strings.1.compute.polygonal_patterns.shape");
    d.refuse(add_to_path(base, Poly::make("\"squares\"", "0.5")), "strings.1.compute.polygonal_patterns.cell_size_mm");
    d.refuse(add_to_path(base, Poly::make("\"squares\"", "100.5")), "strings.1.compute.polygonal_patterns.cell_size_mm");
    d.refuse(add_to_path(base, "\"polygonal_patterns\":{\"shape\":\"squares\"}"),
             "strings.1.compute.polygonal_patterns.cell_size_mm");
    d.refuse(add_to_path(base, "\"polygonal_patterns\":{\"cell_size_mm\":10}"),
             "strings.1.compute.polygonal_patterns.shape");
    d.refuse(add_to_path(base, "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":10,\"angle\":1}"),
             "strings.1.compute.polygonal_patterns.angle");
    // The object of a pattern that is not chosen is kept: it is accepted when valid and checked
    // when present.
    d.accept(add_to_path(d.valid(), kPolygonal)); // fill_pattern none
    d.accept(add_to_path(
        replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"hatching\""),
        kPolygonal));
    d.refuse(add_to_path(
                 replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"hatching\""),
                 "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":0}"),
             "strings.1.compute.polygonal_patterns.cell_size_mm");
}

TEST_CASE("jobs_validate: triangulation is checked when present, whichever fill_pattern",
          "[jobs]") {
    Doc d;
    d.accept(add_to_path(d.valid(), "\"triangulation\":{\"spacing_mm\":10}")); // fill_pattern none
    d.accept(add_to_path(d.valid(), "\"triangulation\":{}")); // spacing_mm is optional
    d.accept(add_to_path(d.valid(), "\"triangulation\":{\"spacing_mm\":1}"));
    d.accept(add_to_path(d.valid(), "\"triangulation\":{\"spacing_mm\":100}"));
    d.refuse(add_to_path(d.valid(), "\"triangulation\":{\"spacing_mm\":0.99}"),
             "strings.1.compute.triangulation.spacing_mm");
    d.refuse(add_to_path(d.valid(), "\"triangulation\":{\"spacing_mm\":100.1}"),
             "strings.1.compute.triangulation.spacing_mm");
    d.refuse(add_to_path(d.valid(), "\"triangulation\":{\"spacing_mm\":10,\"offset\":1}"),
             "strings.1.compute.triangulation.offset");
    d.refuse(add_to_path(d.valid(), "\"triangulation\":5"), "strings.1.compute.triangulation");
}

TEST_CASE("jobs_validate: an object of another pattern is kept and read back", "[jobs]") {
    Doc d;
    const std::string tri =
        replaced(d.valid(), "\"fill_pattern\":\"none\"", "\"fill_pattern\":\"triangulation\"");
    const Validated v = validate(d.e, add_to_path(tri, kHatching));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json.find("\"fill_pattern\":\"triangulation\"") != std::string::npos);
    CHECK(v.json.find(kHatching) != std::string::npos);
    CHECK(validate(d.e, v.json).json == v.json); // written once, the text is accepted and unchanged
    const Validated poly = validate(d.e, add_to_path(tri, kPolygonal));
    REQUIRE(poly.status >= 0);
    CHECK(poly.json.find(kPolygonal) != std::string::npos);
}

TEST_CASE("jobs_validate: least_squares is checked when present, whichever algorithm", "[jobs]") {
    Doc d;
    const std::string base = replaced(d.valid(), "\"algorithm\":\"greedy\"", "\"algorithm\":\"least_squares\"");
    struct Ls {
        static std::string make(const std::string &lambda, const std::string &non_negative) {
            return "\"least_squares\":{\"regularization_lambda\":" + lambda + ",\"non_negative\":" + non_negative + "}";
        }
    };
    d.accept(add_to_path(base, Ls::make("0", "true")));
    d.accept(add_to_path(base, Ls::make("1000", "false")));
    d.accept(add_to_path(base, Ls::make("0.1", "false")));
    d.refuse(add_to_path(base, Ls::make("-0.1", "false")), "strings.1.compute.least_squares.regularization_lambda");
    d.refuse(add_to_path(base, Ls::make("1000.1", "false")), "strings.1.compute.least_squares.regularization_lambda");
    d.refuse(add_to_path(base, Ls::make("1", "\"yes\"")), "strings.1.compute.least_squares.non_negative");
    d.refuse(add_to_path(base, "\"least_squares\":{\"regularization_lambda\":1}"),
             "strings.1.compute.least_squares.non_negative");
    d.refuse(add_to_path(base, "\"least_squares\":{\"non_negative\":true}"),
             "strings.1.compute.least_squares.regularization_lambda");
    // Greedy takes none, and the object is kept when present: it is checked the same way.
    d.accept(add_to_path(d.valid(), Ls::make("1", "true")));
    d.refuse(add_to_path(d.valid(), Ls::make("-1", "true")),
             "strings.1.compute.least_squares.regularization_lambda");
}

TEST_CASE("jobs_validate: metaheuristic is checked when present, whichever algorithm", "[jobs]") {
    Doc d;
    const std::string base = replaced(d.valid(), "\"algorithm\":\"greedy\"", "\"algorithm\":\"metaheuristic\"");
    struct Mh {
        static std::string make(const std::string &variant, const std::string &iterations) {
            return "\"metaheuristic\":{\"variant\":" + variant + ",\"iterations\":" + iterations + "}";
        }
    };
    d.accept(add_to_path(base, Mh::make("\"genetic_algorithm\"", "1")));
    d.accept(add_to_path(base, Mh::make("\"simulated_annealing\"", "1000000")));
    d.refuse(add_to_path(base, Mh::make("\"tabu\"", "10")), "strings.1.compute.metaheuristic.variant");
    d.refuse(add_to_path(base, Mh::make("\"Genetic_algorithm\"", "10")), "strings.1.compute.metaheuristic.variant");
    d.refuse(add_to_path(base, Mh::make("\"genetic_algorithm\"", "0")), "strings.1.compute.metaheuristic.iterations");
    d.refuse(add_to_path(base, Mh::make("\"genetic_algorithm\"", "1000001")), "strings.1.compute.metaheuristic.iterations");
    d.refuse(add_to_path(base, Mh::make("\"genetic_algorithm\"", "1.5")), "strings.1.compute.metaheuristic.iterations");
    d.refuse(add_to_path(base, Mh::make("\"genetic_algorithm\"", "\"10\"")), "strings.1.compute.metaheuristic.iterations");
    // Greedy takes none, and the object is kept when present: it is checked the same way.
    d.accept(add_to_path(d.valid(), Mh::make("\"genetic_algorithm\"", "10")));
    d.refuse(add_to_path(d.valid(), Mh::make("\"tabu\"", "10")),
             "strings.1.compute.metaheuristic.variant");
}

TEST_CASE("jobs_validate: both algorithm objects are kept when one algorithm is chosen", "[jobs]") {
    Doc d;
    const std::string base =
        replaced(d.valid(), "\"algorithm\":\"greedy\"", "\"algorithm\":\"least_squares\"");
    const std::string both = add_to_path(add_to_path(base, kLeastSquares), kMetaheuristic);
    const Validated v = validate(d.e, both);
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json.find(kLeastSquares) != std::string::npos);
    CHECK(v.json.find(kMetaheuristic) != std::string::npos);
    // The object that is not chosen is checked too: an iteration count of 0 is refused.
    d.refuse(
        add_to_path(base, "\"metaheuristic\":{\"variant\":\"genetic_algorithm\",\"iterations\":0}"),
        "strings.1.compute.metaheuristic.iterations");
}

TEST_CASE("jobs_validate: seed and compare_strategies", "[jobs]") {
    Doc d;
    d.accept(d.with("\"seed\":42", "\"seed\":0"));
    d.accept(d.with("\"seed\":42", "\"seed\":2147483647"));
    d.refuse(d.with("\"seed\":42", "\"seed\":-1"), "strings.1.compute.seed");
    d.refuse(d.with("\"seed\":42", "\"seed\":2147483648"), "strings.1.compute.seed");
    d.refuse(d.with("\"seed\":42", "\"seed\":1.5"), "strings.1.compute.seed");
    d.refuse(d.with("\"seed\":42", "\"seed\":\"42\""), "strings.1.compute.seed");
    d.refuse(d.with("\"seed\":42", "\"seed\":null"), "strings.1.compute.seed");
    d.accept(d.with("\"compare_strategies\":false", "\"compare_strategies\":true"));
    d.refuse(d.with("\"compare_strategies\":false", "\"compare_strategies\":\"true\""),
             "strings.1.compute.compare_strategies");
    d.refuse(d.with("\"compare_strategies\":false", "\"compare_strategies\":1"), "strings.1.compute.compare_strategies");
}

TEST_CASE("jobs_validate: the frame and the image of a String are ids, refused when they are not", "[jobs]") {
    Doc d;
    d.refuse(d.with("\"frame\":" + d.frame(), "\"frame\":null"), "strings.1.frame");
    d.refuse(d.with("\"image\":" + d.image(), "\"image\":4294967296"), "strings.1.image");
    d.refuse(d.with("\"image\":" + d.image(), "\"image\":-1"), "strings.1.image");
}

TEST_CASE("jobs_validate: String compute spools is an array of distinct ids, kept in order", "[jobs]") {
    Doc d;
    const std::string s0 = d.spool(0), s1 = d.spool(1);
    const std::string from = "\"spools\":[" + s0 + "," + s1 + "]";
    // Present and empty: refused, at least one spool is required (contracts/compute-json.md).
    const std::string empty = replaced(d.valid(), from, "\"spools\":[]");
    d.refuse(empty, "strings.1.spools");
    refuse_code(d, empty, "jobs.value");
    d.accept(replaced(d.valid(), from, "\"spools\":[0,4294967295]"));
    const std::string reversed = replaced(d.valid(), from, "\"spools\":[" + s1 + "," + s0 + "]");
    CHECK(validate(d.e, reversed).json == reversed);
    d.refuse(replaced(d.valid(), from, "\"spools\":[" + s0 + "," + s0 + "]"), "strings.1.spools");
    d.refuse(replaced(d.valid(), from, "\"spools\":[-1]"), "strings.1.spools[0]");
    d.refuse(replaced(d.valid(), from, "\"spools\":[4294967296]"), "strings.1.spools[0]");
    d.refuse(replaced(d.valid(), from, "\"spools\":[1.5]"), "strings.1.spools[0]");
    d.refuse(replaced(d.valid(), from, "\"spools\":[\"1\"]"), "strings.1.spools[0]");
    d.refuse(replaced(d.valid(), from, "\"spools\":[" + s0 + ",null]"), "strings.1.spools[1]");
    d.refuse(replaced(d.valid(), from, "\"spools\":5"), "strings.1.spools");
    d.refuse(replaced(d.valid(), from, "\"spools\":{}"), "strings.1.spools");
    // Absent: the page chooses every spool, so nothing is written.
    const Validated v = validate(d.e, replaced(d.valid(), from + ",", ""));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json.find("spools") == std::string::npos);
}

TEST_CASE("jobs_validate: String compute spools names no spool is pruned, the others keep their order", "[jobs]") {
    Doc d;
    const std::string s0 = d.spool(0), s1 = d.spool(1);
    const std::string from = "\"spools\":[" + s0 + "," + s1 + "]";
    // A dangling entry is removed from the array, with one warning of kind spool and its id (ADR 0028, point 3).
    const Validated v = validate(d.e, replaced(d.valid(), from, "\"spools\":[" + s0 + ",4000," + s1 + "]"));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 1);
    REQUIRE(v.issues.size() == 1);
    CHECK(v.issues[0].find("1|jobs.pruned|4|4000|") == 0);
    CHECK(v.mentions("strings.1.spools[1]"));
    // The two others are spools of the project: they are kept, in their order.
    CHECK(v.json == d.valid());
    // Several dangling entries, first, between and last: one warning each, the others keep their order.
    const Validated w = validate(d.e, replaced(d.valid(), from, "\"spools\":[4000," + s1 + ",4001," + s0 + ",4002]"));
    REQUIRE(w.status >= 0);
    CHECK(w.errors == 0);
    CHECK(w.warnings == 3);
    CHECK(w.json == replaced(d.valid(), from, "\"spools\":[" + s1 + "," + s0 + "]"));
    // Every entry dangling: the array is kept, and empty (present and empty: none).
    const Validated x = validate(d.e, replaced(d.valid(), from, "\"spools\":[4000]"));
    REQUIRE(x.status >= 0);
    CHECK(x.warnings == 1);
    CHECK(x.json == replaced(d.valid(), from, "\"spools\":[]"));
    // An explicit empty array is refused before any pruning: at least one spool is required.
    const std::string empty = replaced(d.valid(), from, "\"spools\":[]");
    d.refuse(empty, "strings.1.spools");
    refuse_code(d, empty, "jobs.value");
    // A repeat is refused before anything is pruned, the dangling ids included.
    const Validated z = validate(d.e, replaced(d.valid(), from, "\"spools\":[" + s0 + ",4000," + s0 + "]"));
    CHECK(z.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(z.warnings == 0);
    CHECK(z.mentions("strings.1.spools"));
}

TEST_CASE("jobs_validate: String compute result_name is 1 to 256 bytes of UTF-8", "[jobs]") {
    Doc d;
    const std::string from = "\"result_name\":\"Run 1\"";
    d.accept(d.with(from, "\"result_name\":" + quoted(ascii(256))));
    d.refuse(d.with(from, "\"result_name\":" + quoted(ascii(257))), "strings.1.compute.result_name");
    d.accept(d.with(from, "\"result_name\":" + quoted(utf8_e(128)))); // 256 bytes
    d.refuse(d.with(from, "\"result_name\":" + quoted(utf8_e(129))), "strings.1.compute.result_name"); // 258 bytes
    d.refuse(d.with(from, "\"result_name\":\"\""), "strings.1.compute.result_name");
    d.refuse(d.with(from, "\"result_name\":3"), "strings.1.compute.result_name");
    d.refuse(d.with(from, "\"result_name\":null"), "strings.1.compute.result_name");
    // Absent: an empty name, which is not stored.
    const std::string text = d.with(",\"result_name\":\"Run 1\"", "");
    const Validated v = validate(d.e, text);
    REQUIRE(v.status >= 0);
    CHECK(v.json == text);
}

TEST_CASE("jobs_validate: an entry saved before ADR 0028 is read with the defaults of the page", "[jobs]") {
    Doc d;
    // String compute without seed and compare_strategies: the defaults are written at the end of each object, in this
    // order, so the normalized text is the complete one.
    const Validated v = validate(d.e, replaced(d.valid(), kSeedCompare, ""));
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
             "strings.1.compute.hatching.step_mm");
}

// ---- loomora_jobs_validate, ADR 0033 ---------------------------------------------------------------------------

TEST_CASE("jobs_validate: fill count is an integer from 5 to 100000, required", "[jobs]") {
    Doc d;
    d.accept(d.with("\"max_nails\":200", "\"max_nails\":5"));
    d.accept(d.with("\"max_nails\":200", "\"max_nails\":100000"));
    d.accept(d.with("\"max_nails\":200", "\"max_nails\":200"));
    const char *const bad[] = {"4", "0", "-1", "100001", "200.5", "1e2", "\"200\"", "null", "true"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("count " << bad[i]);
        d.refuse(d.with("\"max_nails\":200", std::string("\"max_nails\":") + bad[i]),
                 "anchored.1.max_nails");
    }
    d.refuse(d.with("\"max_nails\":200,", ""), "anchored.1.max_nails");
}

TEST_CASE("jobs_validate: fill seed is a string of 16 lowercase hex digits, required", "[jobs]") {
    Doc d;
    const std::string from = "\"seed\":\"0123456789abcdef\"";
    d.accept(d.with(from, "\"seed\":\"ffffffffffffffff\""));
    d.accept(d.with(from, "\"seed\":\"0000000000000000\""));
    const char *const bad[] = {"0123456789ABCDEF", "0123456789abcde", "0123456789abcdef0", "0123456789abcdeg",
                               "",                 " 0123456789abcde", "0x123456789abcdef"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("seed " << bad[i]);
        d.refuse(d.with(from, std::string("\"seed\":\"") + bad[i] + "\""), "anchored.1.seed");
    }
    d.refuse(d.with(from, "\"seed\":1234567890123456"),
             "anchored.1.seed"); // a number, not a string
    d.refuse(d.with(from, "\"seed\":null"), "anchored.1.seed");
    d.refuse(d.with(",\"seed\":\"0123456789abcdef\"", ""), "anchored.1.seed");
}

TEST_CASE("jobs_validate: the image of a String is required, whatever its nail source", "[jobs]") {
    Doc d;
    const std::string no_image = "\"image\":" + d.image() + ",\"placement\"";
    d.refuse(replaced(d.valid(), no_image, "\"placement\""), "strings.1.image");
    d.refuse(replaced(d.placed("density", kDensity), no_image, "\"placement\""), "strings.1.image");
}

TEST_CASE("jobs_validate: high_threshold below low_threshold is refused for sobel too", "[jobs]") {
    Doc d;
    const std::string sobel = d.with("\"detector\":\"canny\"", "\"detector\":\"sobel\"");
    d.accept(sobel);
    d.refuse(replaced(sobel, "\"high_threshold\":150", "\"high_threshold\":49"),
             "anchored.1.edge.high_threshold");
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

TEST_CASE("jobs_validate: a layouts entry without min_distance_mm names its field", "[jobs]") {
    Doc d;
    d.refuse(d.with("\"min_distance_mm\":5,", ""), "layouts." + d.layout() + ".min_distance_mm");
}

TEST_CASE("compute.json: a layouts entry without min_distance_mm is refused at save", "[jobs]") {
    Doc d;
    const std::string valid = d.valid();
    REQUIRE(set_compute(d.e, valid.c_str()) == 0);
    CHECK(set_compute(d.e, d.with("\"min_distance_mm\":5,", "").c_str()) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(set_compute(d.e, d.with("\"min_distance_mm\":5", "\"min_distance_mm\":0").c_str()) ==
          LOOMORA_ERR_INVALID_ITEM);
    const Opened s(save_memory(d.e));
    CHECK(s.text(kCompute) == valid); // the refused texts staged nothing: the earlier entry is still there
}

TEST_CASE("jobs_validate: a layout keeps an optional nailing area and number of nails", "[jobs]") {
    Doc d;
    const std::string head = "{\"version\":1,\"layouts\":{\"" + d.layout() + "\":{\"min_distance_mm\":5,\"nail_diameter_mm\":2";
    d.accept(head + "}}}");
    d.accept(head + ",\"max_nails\":5}}}");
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

TEST_CASE("jobs_validate: a layout max_nails is an integer from 5 to 100000", "[jobs]") {
    Doc d;
    const std::string head = "{\"version\":1,\"layouts\":{\"" + d.layout() +
                             "\":{\"min_distance_mm\":5,\"nail_diameter_mm\":2";
    const std::string field = "layouts." + d.layout() + ".max_nails";
    d.accept(head + ",\"max_nails\":5}}}");
    d.accept(head + ",\"max_nails\":100000}}}");
    d.refuse(head + ",\"max_nails\":4}}}", field);
    d.refuse(head + ",\"max_nails\":100001}}}", field);
    const Validated v = validate(d.e, head + ",\"max_nails\":4}}}");
    CHECK(v.mentions(field + ": must be an integer from 5 to 100000"));
}

// ---- Strings (spec 014; data-model.md String, Image, Anchored rules; contracts/compute-json.md
// section 1) ------- A String is an object of compute.json keyed by its decimal id, next_string_id
// beside them. The image of the Strings is 64 x 64 px (`big`): the 16 px minimum of a crop is
// checked against the source image. A fixed String names the layout of its frame; an anchored
// String names the bare frame (no layout) and one anchored set of its image (ADR 0048,
// data-model.md, Nail source).

namespace {

// The message of an issue line "severity|code|kind|id|message".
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

// True when an error (severity 2) of `v` has a message that begins with `field`.
bool error_starts_with(const Validated &v, const std::string &field) {
    for (std::size_t i = 0; i < v.issues.size(); ++i)
        if (v.issues[i].compare(0, 2, "2|") == 0 &&
            message_of(v.issues[i]).compare(0, field.size(), field) == 0)
            return true;
    return false;
}

// The number that follows the first occurrence of `key` in `json`.
double number_after(const std::string &json, const std::string &key) {
    const std::size_t at = json.find(key);
    REQUIRE(at != std::string::npos);
    return std::strtod(json.c_str() + at + key.size(), nullptr);
}

} // namespace

namespace {

const char kPlacement[] = "\"placement\":{\"zoom\":120,\"pan\":{\"x\":0.05,\"y\":-0.02},"
                          "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0.8,\"height\":0.8}}";
const char kStringCompute[] = "\"compute\":{\"mode\":\"photo\",\"algorithm\":\"greedy\",\"fill_pattern\":\"none\","
                              "\"max_length_m\":500,\"error_threshold_pct\":5,\"start_nail\":null,\"line_count\":3000,"
                              "\"resolution\":\"standard\",\"engine\":\"auto\",\"strategy\":\"sequential\","
                              "\"result_name\":\"Run 1\",\"seed\":42,\"compare_strategies\":false}";
const char kImageAdjustments[] = "\"adjustments\":{\"brightness\":10,\"contrast\":0,\"gamma\":1,\"blur\":0,"
                                 "\"grayscale\":true,\"invert\":false,\"invert_mode\":\"auto\","
                                 "\"type\":\"photograph\",\"mode\":\"gray\"}";
const char kImageGeometry[] = "\"geometry\":{\"rotation\":90,\"flip_horizontal\":false,\"flip_vertical\":false}";
const char kAnchored[] = "\"anchored\":{\"placement\":\"edge\",\"max_nails\":200,\"seed\":\"0123456789abcdef\","
                         "\"min_distance_mm\":5,\"nail_diameter_mm\":2,"
                         "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}}";

// build_small plus one image of 64 x 64 px (`big`) and a 2D frame with no layout (`bare`).
struct StrDoc {
    multi_project::Ids ids;
    loomora_editor *e;
    std::uint32_t big;
    std::uint32_t bare;
    StrDoc() : e(nullptr), big(0), bare(0) {
        REQUIRE(multi_project::build_small(&e, &ids) == 0);
        const Bytes source = basic_project::make_png(64, 64, 30);
        const Bytes target = basic_project::make_png(64, 64, 80);
        const Bytes thumb = basic_project::make_png(8, 8, 10);
        const std::string json = "{\"name\":\"Large\",\"color_mode\":\"gray\",\"shape\":\"square\",\"width_px\":64,"
                                 "\"height_px\":64}";
        REQUIRE(loomora_editor_add_image(e, json.c_str(), &source[0], source.size(), &target[0], target.size(),
                                         &thumb[0], thumb.size(), &big) == 0);
        const std::string frame = multi_project::rect_json("Bare", 500, 500);
        REQUIRE(loomora_editor_add_frame(e, frame.c_str(), &bare) == 0);
        // The anchored set 1 of the image `big`, which the Strings and the rules name (ADR 0048, point 1).
        std::uint32_t set = 0;
        REQUIRE(loomora_editor_add_anchored(e, big, "{\"name\":\"Edge\"}", &set) == 0);
        REQUIRE(set == 1);
    }
    ~StrDoc() { loomora_editor_close(e); }
    std::string frame() const { return std::to_string(ids.frame_a); }
    std::string bare_frame() const { return std::to_string(bare); }
    std::string layout() const { return std::to_string(ids.layout_a1); }
    std::string image() const { return std::to_string(big); }
    std::string spool(int i) const { return std::to_string(ids.spool[i]); }
    // A String named by `name_json`, over the references given as text (`layout_ref` empty: no layout), with the
    // placement and the compute of the valid String.
    std::string make(const std::string &name_json, const std::string &frame_ref, const std::string &layout_ref,
                     const std::string &image_ref) const {
        return "{\"name\":" + name_json + ",\"frame\":" + frame_ref +
               (layout_ref.empty() ? std::string() : ",\"layout\":" + layout_ref) + ",\"image\":" + image_ref + "," +
               kPlacement + ",\"spools\":[" + spool(0) + "]," + kStringCompute + "}";
    }
    // The fixed String: the layout of frame_a, over the image `big` (no anchored rules).
    std::string fixed() const { return make("\"Portrait\"", frame(), layout(), image()); }
    // The String over the bare frame and the image `big`, naming no nail source: a test adds the
    // member anchored.
    std::string anchored() const { return make("\"Portrait\"", bare_frame(), std::string(), image()); }
    // anchored() naming the set `set` of the image (ADR 0048, point 6).
    std::string anchored_on(const std::string &set) const {
        return replaced(anchored(), "\"image\":", "\"anchored\":" + set + ",\"image\":");
    }
    // The image record of `big` without anchored rules (ADR 0048, point 5).
    std::string plain_images() const { return "\"" + image() + "\":{" + kImageAdjustments + "," + kImageGeometry + "}"; }
    // The image record of `big` with the old anchored member: the validator refuses it.
    std::string anchored_images() const {
        return "\"" + image() + "\":{" + kImageAdjustments + "," + kImageGeometry + "," + kAnchored + "}";
    }
    // compute.json with the Strings `members` (the text between the braces of "strings"), next_string_id `next`, and
    // the image records `images` (the text between the braces of "images", empty: none).
    static std::string doc(const std::string &members, const std::string &next,
                           const std::string &images = std::string()) {
        // The fixture holds the anchored set 1, so compute.json keeps next_anchored_id 2 (ADR 0048, point 4).
        return "{\"version\":1,\"next_string_id\":" + next + ",\"next_anchored_id\":2,\"strings\":{" + members + "}" +
               (images.empty() ? std::string() : ",\"images\":{" + images + "}") + "}";
    }
    // Refused with LOOMORA_ERR_INVALID_ITEM, and an error whose message begins with `field`.
    void refuse_at(const std::string &text, const std::string &field) const {
        INFO("expected a refusal beginning with '" << field << "' for " << text);
        const Validated v = validate(e, text);
        CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
        CHECK(error_starts_with(v, field));
    }
    // Refused with LOOMORA_ERR_INVALID_ITEM, and a report that carries the code `code`.
    void refuse_with_code(const std::string &text, const char *code) const {
        INFO("expected a refusal with code " << code << " for " << text);
        const Validated v = validate(e, text);
        CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
        CHECK(v.mentions(code));
    }
    // Accepted without error.
    void accept(const std::string &text) const {
        INFO("expected acceptance of " << text);
        const Validated v = validate(e, text);
        CHECK(v.status >= 0);
        CHECK(v.errors == 0);
    }
};

// One anchored set of the image `image` (ADR 0048, point 3): the Edge rules, with the member image
// first.
std::string set_text(const std::string &image) {
    return "{\"image\":" + image +
           ",\"placement\":\"edge\",\"max_nails\":200,\"seed\":\"0123456789abcdef\","
           "\"min_distance_mm\":5,\"nail_diameter_mm\":2" +
           std::string(kEdge) + "}";
}

// compute.json with the image record of `d` (a photograph), the anchored sets `sets` (the members
// between the braces, empty: none), next_anchored_id `next` (empty: none) and the Strings `strings`
// (the members between the braces, empty: none). next_string_id is 2 then.
std::string sets_doc(const StrDoc &d, const std::string &sets, const std::string &next,
                     const std::string &strings) {
    std::string out = "{\"version\":1,\"images\":{" + d.plain_images() + "}";
    if (!sets.empty())
        out += ",\"anchored\":{" + sets + "}";
    if (!next.empty())
        out += ",\"next_anchored_id\":" + next;
    if (!strings.empty())
        out += ",\"next_string_id\":2,\"strings\":{" + strings + "}";
    return out + "}";
}

} // namespace

TEST_CASE("strings: keys are decimal ids without leading zero, at most 10 digits", "[string]") {
    StrDoc d;
    const std::string s = d.fixed();
    d.accept(StrDoc::doc("\"1\":" + s, "2"));
    d.accept(StrDoc::doc("\"9\":" + s, "10"));
    d.accept(StrDoc::doc("\"1234567890\":" + s, "1234567891"));
    d.accept(StrDoc::doc("\"4294967295\":" + s, "4294967296"));
    const char *const bad[] = {"007", "01", "00", "+7", "-1", "7 ", " 7", "7a", "", "12345678901", "4294967296"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("key " << bad[i]);
        d.refuse_at(StrDoc::doc("\"" + std::string(bad[i]) + "\":" + s, "1"), std::string("strings.") + bad[i]);
    }
}

TEST_CASE("strings: next_string_id is greater than every id and never decreases", "[string]") {
    StrDoc d;
    const std::string s = d.fixed();
    const std::string second = d.make("\"Landscape\"", d.frame(), d.layout(), d.image());
    d.accept(StrDoc::doc("\"1\":" + s, "2"));
    d.accept(StrDoc::doc("\"1\":" + s, "100"));
    d.accept(StrDoc::doc("\"1\":" + s + ",\"5\":" + second, "6"));
    d.refuse_at(StrDoc::doc("\"1\":" + s, "1"), "next_string_id");
    d.refuse_at(StrDoc::doc("\"1\":" + s + ",\"5\":" + second, "5"), "next_string_id");
    const char *const bad[] = {"0", "-1", "1.5", "\"2\"", "null", "18446744073709551616"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("next_string_id " << bad[i]);
        d.refuse_at(StrDoc::doc("\"1\":" + s, bad[i]), "next_string_id");
    }
    // The member is required when strings is present (contracts/compute-json.md).
    d.refuse_at("{\"version\":1,\"strings\":{\"1\":" + s + "}}", "next_string_id");
    // A value once saved is never lowered (data-model.md, rule 2): the saved value stays 7.
    const Validated high = validate(d.e, StrDoc::doc("\"1\":" + s, "7"));
    REQUIRE(high.status >= 0);
    CHECK(high.json.find("\"next_string_id\":7") != std::string::npos);
    REQUIRE(set_compute(d.e, high.json.c_str()) == 0);
    (void)set_compute(d.e, StrDoc::doc("\"1\":" + s, "2").c_str()); // refused, or stored and never saved lower
    const Opened saved(save_memory(d.e));
    CHECK(saved.text(kCompute).find("\"next_string_id\":7") != std::string::npos);
    CHECK(saved.text(kCompute).find("\"next_string_id\":2") == std::string::npos);
}

TEST_CASE("strings: next_string_id is at most 2^32", "[string]") {
    // 4294967296 (2^32) is accepted, the highest value usable on 32-bit platforms (research.md D2, as ADR 0030).
    StrDoc d;
    const std::string s = d.fixed();
    d.accept(StrDoc::doc("\"1\":" + s, "4294967296"));
    d.accept(StrDoc::doc("\"4294967295\":" + s, "4294967296"));
    d.refuse_at(StrDoc::doc("\"1\":" + s, "4294967297"), "next_string_id");
    d.refuse_at(StrDoc::doc("\"1\":" + s, "18446744073709551615"), "next_string_id");
}

TEST_CASE("strings: a name is 1 to 256 code points and unique in the project", "[string]") {
    StrDoc d;
    const std::string s = d.fixed();
    const std::string name = "\"name\":\"Portrait\"";
    d.accept(StrDoc::doc("\"1\":" + replaced(s, name, "\"name\":\"a\""), "2"));
    d.accept(StrDoc::doc("\"1\":" + replaced(s, name, "\"name\":" + quoted(ascii(256))), "2"));
    d.accept(StrDoc::doc("\"1\":" + replaced(s, name, "\"name\":" + quoted(utf8_e(256))), "2")); // 256 code points
    const std::string bad[] = {quoted(""), quoted(ascii(257)), quoted(utf8_e(257)), "1", "null", "[\"Portrait\"]"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("name " << bad[i]);
        d.refuse_at(StrDoc::doc("\"1\":" + replaced(s, name, "\"name\":" + bad[i]), "2"), "strings.1.name");
    }
    // Two Strings of one name: refused with the code string.duplicate_name, at a name of strings.
    const Validated dup = validate(d.e, StrDoc::doc("\"1\":" + s + ",\"2\":" + s, "3"));
    CHECK(dup.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(error_starts_with(dup, "strings."));
    CHECK(dup.mentions("2|string.duplicate_name|"));
    d.accept(StrDoc::doc("\"1\":" + s + ",\"2\":" + replaced(s, name, "\"name\":\"Landscape\""), "3"));
}

TEST_CASE("strings: a missing reference keeps the String with a warning", "[string]") {
    StrDoc d;
    const std::string gone = "4000"; // no item of the project has this id
    const std::string texts[] = {
        StrDoc::doc("\"1\":" + d.make("\"Portrait\"", gone, d.layout(), d.image()), "2"),
        StrDoc::doc("\"1\":" + d.make("\"Portrait\"", d.frame(), gone, d.image()), "2"),
        StrDoc::doc("\"1\":" + d.make("\"Portrait\"", d.frame(), d.layout(), gone), "2"),
    };
    const char *const fields[] = {"strings.1.frame", "strings.1.layout", "strings.1.image"};
    for (std::size_t i = 0; i < sizeof texts / sizeof texts[0]; ++i) {
        INFO("missing reference " << i);
        const Validated v = validate(d.e, texts[i]);
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(v.warnings == 1);
        CHECK(v.mentions("jobs.string_incomplete"));
        CHECK(v.mentions(std::string(fields[i]) + ": no "));
        CHECK(v.json == texts[i]); // kept as it is: nothing is pruned (research D4)
    }
    // A number that names an item of another kind is no refusal: the image 5 as the support names no frame.
    REQUIRE(d.big != d.ids.frame_a);
    const Validated missing_frame = validate(d.e, StrDoc::doc("\"1\":" + d.make("\"Portrait\"", d.image(), d.layout(), d.image()), "2"));
    REQUIRE(missing_frame.status >= 0);
    CHECK(missing_frame.errors == 0);
    CHECK(missing_frame.warnings == 1);
    CHECK(missing_frame.mentions("strings.1.frame: no frame " + d.image()));
}

TEST_CASE("strings: a layout must belong to the frame of the String", "[string]") {
    StrDoc d;
    d.refuse_at(StrDoc::doc("\"1\":" + d.make("\"Portrait\"", d.frame(), std::to_string(d.ids.layout_b), d.image()), "2"),
                "strings.1.layout");
    d.accept(StrDoc::doc("\"1\":" + d.fixed(), "2"));
}

TEST_CASE("strings: closed objects refuse unknown members, a String keeps its own", "[string]") {
    StrDoc d;
    const std::string base = StrDoc::doc("\"1\":" + d.fixed(), "2", d.plain_images());
    // An unknown member of the String itself is kept on rewrite (data-model.md, rule 3).
    const std::string kept = replaced(base, "\"name\":\"Portrait\",", "\"name\":\"Portrait\",\"label\":\"a\",");
    const Validated v = validate(d.e, kept);
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 0);
    CHECK(v.json == kept);
    // The closed objects refuse them: the placement, the image geometry and the anchored rules.
    d.refuse_at(replaced(base, "\"placement\":{", "\"placement\":{\"sharpen\":1,"), "strings.1.placement.sharpen");
    d.refuse_at(replaced(base, "\"geometry\":{", "\"geometry\":{\"sharpen\":1,"), "images." + d.image() + ".geometry.sharpen");
    // The image adjustments stay open (ADR 0025), so the closed anchored rules are checked instead.
    const std::string sets =
        sets_doc(d, "\"1\":" + set_text(d.image()), "2", "\"1\":" + d.anchored_on("1"));
    d.refuse_at(replaced(sets, "\"1\":{\"image\":", "\"1\":{\"sharpen\":1,\"image\":"),
                "anchored.1.sharpen");
    // The name is required.
    d.refuse_at(replaced(base, "\"name\":\"Portrait\",", ""), "strings.1.name");
}

TEST_CASE("strings: zoom is from 5 to 2000 percent", "[string]") {
    StrDoc d;
    const std::string base = StrDoc::doc("\"1\":" + d.fixed(), "2");
    const char *const good[] = {"5", "2000", "120.5", "1000"};
    const char *const bad[] = {"4.9", "2000.1", "0", "-10", "5000"};
    for (std::size_t i = 0; i < sizeof good / sizeof good[0]; ++i) {
        INFO("zoom " << good[i]);
        d.accept(replaced(base, "\"zoom\":120", std::string("\"zoom\":") + good[i]));
    }
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("zoom " << bad[i]);
        d.refuse_at(replaced(base, "\"zoom\":120", std::string("\"zoom\":") + bad[i]), "strings.1.placement.zoom");
    }
}

TEST_CASE("strings: crop width and height are at least 16 px; the crop may lie outside the image", "[string]") {
    StrDoc d; // the image is 64 x 64 px: 16 px is a quarter of it
    const std::string base = StrDoc::doc("\"1\":" + d.fixed(), "2");
    const std::string crop = "\"crop\":{\"left\":0.1,\"top\":0.1,\"width\":0.8,\"height\":0.8}";
    const std::string field = "strings.1.placement.crop";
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
    // Outside the image: the right, the bottom, the left and the top edges. The frame is accepted.
    d.accept(replaced(base, crop, "\"crop\":{\"left\":0.5,\"top\":0,\"width\":0.6,\"height\":0.5}"));
    d.accept(replaced(base, crop, "\"crop\":{\"left\":0.5,\"top\":0.8,\"width\":0.25,\"height\":0.25}"));
    d.accept(replaced(base, crop, "\"crop\":{\"left\":-0.1,\"top\":0.1,\"width\":0.8,\"height\":0.8}"));
    d.accept(replaced(base, crop, "\"crop\":{\"left\":0.1,\"top\":-0.1,\"width\":0.8,\"height\":0.8}"));
    // Far outside its range (a fraction of the image from -10 to 10): refused.
    d.refuse_at(replaced(base, crop, "\"crop\":{\"left\":-11,\"top\":0.1,\"width\":0.8,\"height\":0.8}"), field + ".left");
}

TEST_CASE("images: rotation is kept as typed in [-180, 180]", "[string]") {
    StrDoc d;
    const std::string base = StrDoc::doc("\"1\":" + d.fixed(), "2", d.plain_images());
    struct Row {
        const char *in;
        double out;
    };
    // Both ends are accepted, and a value is stored as given (-90 is not read as 270).
    const Row rows[] = {{"0", 0.0},     {"90", 90.0},   {"-90", -90.0},  {"-180", -180.0},
                        {"180", 180.0}, {"-0.5", -0.5}, {"179.5", 179.5}};
    for (std::size_t i = 0; i < sizeof rows / sizeof rows[0]; ++i) {
        INFO("rotation " << rows[i].in);
        const Validated v = validate(d.e, replaced(base, "\"rotation\":90", std::string("\"rotation\":") + rows[i].in));
        REQUIRE(v.status >= 0);
        CHECK(v.errors == 0);
        CHECK(std::fabs(number_after(v.json, "\"rotation\":") - rows[i].out) < 1e-9);
    }
    // Outside [-180, 180] the rotation is refused, the edges included in the range.
    const std::string field = "images." + d.image() + ".geometry.rotation";
    d.refuse_at(replaced(base, "\"rotation\":90", "\"rotation\":181"), field);
    d.refuse_at(replaced(base, "\"rotation\":90", "\"rotation\":-180.5"), field);
    d.refuse_at(replaced(base, "\"rotation\":90", "\"rotation\":360"), field);
}

TEST_CASE("images: flips are booleans, and absent geometry members take their defaults", "[string]") {
    StrDoc d;
    const std::string strings = "\"1\":" + d.fixed();
    d.refuse_at(StrDoc::doc(strings, "2", replaced(d.plain_images(), "\"flip_horizontal\":false", "\"flip_horizontal\":1")),
                "images." + d.image() + ".geometry.flip_horizontal");
    const std::string absent = "\"" + d.image() + "\":{" + kImageAdjustments + ",\"geometry\":{}}";
    const Validated v = validate(d.e, StrDoc::doc(strings, "2", absent));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json.find("\"rotation\":0") != std::string::npos);
    CHECK(v.json.find("\"flip_vertical\":false") != std::string::npos);
}

TEST_CASE("images: adjustments keep the ranges of ADR 0025", "[string]") {
    StrDoc d;
    const std::string base = StrDoc::doc("\"1\":" + d.fixed(), "2", d.plain_images());
    // A number of the adjustments: its member, the value it has in the image, the values accepted and refused.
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
        {"\"blur\":", "0", "adjustments.blur", {"0", "100", "0.5"}, {"-0.1", "100.5", "101", "1000"}},
    };
    for (std::size_t r = 0; r < sizeof rows / sizeof rows[0]; ++r) {
        const std::string from = std::string(rows[r].key) + rows[r].current;
        const std::string field = "images." + d.image() + "." + rows[r].field;
        for (int g = 0; g < 3; ++g)
            d.accept(replaced(base, from, rows[r].key + std::string(rows[r].good[g])));
        for (int b = 0; b < 4; ++b)
            d.refuse_at(replaced(base, from, rows[r].key + std::string(rows[r].bad[b])), field);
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
                    "images." + d.image() + ".adjustments.threshold");
    }
    // Booleans and the closed list of invert_mode.
    d.refuse_at(replaced(base, "\"grayscale\":true", "\"grayscale\":1"), "images." + d.image() + ".adjustments.grayscale");
    d.refuse_at(replaced(base, "\"invert\":false", "\"invert\":\"false\""), "images." + d.image() + ".adjustments.invert");
    d.accept(replaced(base, "\"invert_mode\":\"auto\"", "\"invert_mode\":\"manual\""));
    d.refuse_at(replaced(base, "\"invert_mode\":\"auto\"", "\"invert_mode\":\"none\""),
                "images." + d.image() + ".adjustments.invert_mode");
}

TEST_CASE("strings: a number that is not finite refuses the whole document", "[string]") {
    StrDoc d;
    const std::string base = StrDoc::doc("\"1\":" + d.fixed(), "2", d.plain_images());
    // The JSON reader refuses the document before any field is read: INVALID_ITEM with a message.
    const std::string texts[] = {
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

TEST_CASE("strings: spools is an array of spool ids with at least one id", "[string]") {
    StrDoc d;
    const std::string base = StrDoc::doc("\"1\":" + d.fixed(), "2");
    const std::string spools = "\"spools\":[" + d.spool(0) + "]";
    d.refuse_at(replaced(base, spools, "\"spools\":[]"), "strings.1.spools");
    d.refuse_at(replaced(base, spools, "\"spools\":[-1]"), "strings.1.spools[0]");
    d.refuse_at(replaced(base, spools, "\"spools\":5"), "strings.1.spools");
}

TEST_CASE("strings: a String that names a layout and an anchored set is refused", "[string]") {
    StrDoc d;
    const std::string set = "\"1\":" + set_text(d.image());
    // The String on frame_a (layout_a1) that names set 1 of its image: string.nail_source_conflict.
    const std::string fixed_on_set = replaced(d.fixed(), "\"image\":", "\"anchored\":1,\"image\":");
    d.refuse_with_code(sets_doc(d, set, "2", "\"1\":" + fixed_on_set),
                       "string.nail_source_conflict");
    // The same image on the bare frame names the set: accepted.
    d.accept(sets_doc(d, set, "2", "\"1\":" + d.anchored_on("1")));
}

TEST_CASE("strings: an anchored String takes no start nail", "[string]") {
    StrDoc d;
    const std::string text =
        sets_doc(d, "\"1\":" + set_text(d.image()), "2", "\"1\":" + d.anchored_on("1"));
    d.accept(text);
    d.refuse_at(replaced(text, "\"start_nail\":null", "\"start_nail\":3"), "strings.1.compute.start_nail");
}

TEST_CASE("strings: removing a layout that a String names needs the confirmation", "[string]") {
    StrDoc d;
    REQUIRE(set_compute(d.e, StrDoc::doc("\"1\":" + d.fixed(), "2").c_str()) == 0);
    // Without the confirmation nothing changes: the layout and the String stay.
    CHECK(loomora_editor_remove_item(d.e, LOOMORA_KIND_LAYOUT, d.ids.layout_a1, 0) == LOOMORA_ERR_HAS_DEPENDENTS);
    {
        const Opened s(save_memory(d.e));
        const std::vector<std::uint32_t> layouts = s.ids(LOOMORA_KIND_LAYOUT);
        CHECK(std::find(layouts.begin(), layouts.end(), d.ids.layout_a1) != layouts.end());
        CHECK(s.text(kCompute).find("\"Portrait\"") != std::string::npos);
    }
    // With it, the layout and the String it names are removed.
    CHECK(loomora_editor_remove_item(d.e, LOOMORA_KIND_LAYOUT, d.ids.layout_a1, 1) == 0);
    const Opened s(save_memory(d.e));
    CHECK((!s.has(kCompute) || s.text(kCompute).find("\"Portrait\"") == std::string::npos));
}

TEST_CASE("strings: a layout can be added to a frame that an anchored String uses", "[string]") {
    StrDoc d;
    const std::string text =
        sets_doc(d, "\"1\":" + set_text(d.image()), "2", "\"1\":" + d.anchored_on("1"));
    REQUIRE(set_compute(d.e, text.c_str()) == 0);
    const std::size_t before = Opened(save_memory(d.e)).ids(LOOMORA_KIND_LAYOUT).size();
    const std::vector<loomora_nail> nails = multi_project::ring_2d(24, 100.0);
    std::uint32_t layout = 0;
    // The anchored set of the String does not block the fixed nails of the frame.
    CHECK(loomora_editor_add_layout(d.e, d.bare, "{\"name\":\"Ring\"}", &nails[0], nails.size(),
                                    &layout) == 0);
    const Opened s(save_memory(d.e));
    CHECK(s.ids(LOOMORA_KIND_LAYOUT).size() == before + 1);
    // The String, which names no layout, is still accepted on the frame that now has one.
    d.accept(text);
}

TEST_CASE("jobs_validate: an anchored mesh has no contours member (ADR 0044)", "[anchored]") {
    Doc d;
    // The mesh always follows the contours: the object holds no contours member, whatever its value.
    d.refuse(d.solid_placed("mesh", replaced(kMesh, "}", ",\"contours\":false}")),
             "anchored.1.mesh.contours");
    d.refuse(d.solid_placed("mesh", replaced(kMesh, "}", ",\"contours\":true}")),
             "anchored.1.mesh.contours");
    // A grid is a fill of solid shapes only: refused on the photograph of the valid document.
    refuse_code(d, d.placed("mesh", kMesh), "jobs.fill_not_allowed");
    d.accept(d.solid_placed("mesh", kMesh));
}

// ---- spec 010, vector path mode (T009, data-model.md sections 2 and 3, contracts/vector-run.md, motif-layout.md) ----

namespace {

// The valid document with its fill_pattern set to `fill`. The object of the pattern is added by the caller.
std::string with_fill(const Doc &d, const char *fill) {
    return replaced(d.valid(), "\"fill_pattern\":\"none\"", std::string("\"fill_pattern\":\"") + fill + "\"");
}

// A vector request on `layout`, with the frame and the image of `ids`. `fill` is the pattern token
// and `object` the object of that pattern. The page values are those of contracts/vector-run.md,
// section 1.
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
                 "strings.1.compute.pairing");
    const std::string poly = add_to_path(add_to_path(with_fill(d, "polygonal_patterns"), kPolygonal),
                                         "\"pairing\":\"exact_pairing\"");
    d.refuse(poly, "strings.1.compute.pairing");
}

TEST_CASE("test_pairing_on_hatching_refused_foreign_member", "[jobs][vector]") {
    Doc d;
    // Hatching reads no pairing: a pairing in its request is a member of another pattern (D3, ADR 0028).
    const std::string hatch = add_to_path(with_fill(d, "hatching"), kHatching);
    d.accept(hatch);
    d.refuse(add_to_path(hatch, "\"pairing\":\"greedy_local\""), "strings.1.compute.pairing");
    d.refuse(add_to_path(hatch, "\"pairing\":\"exact\""), "strings.1.compute.pairing");
}

TEST_CASE("test_pairing_on_eulerian_path_refused_foreign_member", "[jobs][vector]") {
    Doc d;
    // The Eulerian path and the absence of a pattern read no pairing either (D3).
    const std::string euler = with_fill(d, "eulerian_path");
    d.accept(euler);
    d.refuse(add_to_path(euler, "\"pairing\":\"greedy_local\""), "strings.1.compute.pairing");
    d.refuse(add_to_path(euler, "\"pairing\":\"exact\""), "strings.1.compute.pairing");
    d.refuse(add_to_path(d.valid(), "\"pairing\":\"exact\""), "strings.1.compute.pairing");
}

TEST_CASE("test_job_carries_motif_member", "[jobs][vector]") {
    Doc d;
    // The image of the request is a solid-shape image: its type is set in compute.json (images,
    // adjustments).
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
    const std::string reason =
        "fill_pattern: the request fills with triangulation, but the layout " +
        std::to_string(layout) + " has the motif hatching";
    CHECK(std::strstr(msg, reason.c_str()) != nullptr);
    // Another parameter is refused, and the reason names it (V5).
    const std::string angle =
        vector_request(d.ids, layout, "hatching", "\"hatching\":{\"angle_deg\":30,\"step_mm\":5}");
    msg[0] = '\0';
    CHECK(loomora_path_validate(saved.p, angle.c_str(), kVectorAvailableBytes, msg, sizeof msg) != 0);
    CHECK(std::strstr(msg, "angle_deg") != nullptr);
}

// ---- spec 011, the nails wizard: the fill of each String (ADR 0044, section H) -----------------------------------

TEST_CASE("fill: every placement the image type allows is accepted in its image", "[anchored]") {
    Doc d;
    // A photograph allows the edge and the density placements (spec 014, data-model.md, ADR 0044 point 4).
    d.accept(d.valid());
    d.accept(d.placed("density", kDensity));
    // A solid shape allows the edge, mesh and motif placements, not density.
    d.accept(d.solid_placed("edge", kEdge));
    d.accept(d.solid_placed("mesh", kMesh));
    d.accept(d.solid_placed("motif", kMotifObject));
    // The outline is a fixed nail fill, not an anchored placement: refused on both.
    d.refuse(d.placed("outline", ""), "anchored.1.placement");
}

TEST_CASE("fill: a nails member is refused on every fill (jobs.nails_not_allowed)", "[anchored]") {
    Doc d;
    const std::string nails = "\"nails\":[],\"max_nails\":200";
    refuse_code(d, replaced(d.valid(), "\"max_nails\":200", nails), "jobs.nails_not_allowed");
    refuse_code(d, replaced(d.placed("density", kDensity), "\"max_nails\":200", nails), "jobs.nails_not_allowed");
    const std::string solid = replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    refuse_code(d, replaced(placed_on(solid, "motif", kMotifObject), "\"max_nails\":200", nails), "jobs.nails_not_allowed");
}

TEST_CASE("fill: a placement the image type does not allow is refused (jobs.fill_not_allowed)", "[anchored]") {
    Doc d;
    // The motif and the grid are the fills of solid shapes: on the photograph they are refused.
    refuse_code(d, placed_on(d.valid(), "motif", kMotifObject), "jobs.fill_not_allowed");
    refuse_code(d, d.placed("mesh", kMesh), "jobs.fill_not_allowed");
    // The same fills on a solid shape are accepted, and so is every placement of the photograph that it allows.
    const std::string solid = replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    d.accept(placed_on(solid, "motif", kMotifObject));
    d.accept(placed_on(solid, "edge", kEdge));
    d.accept(placed_on(solid, "mesh", kMesh));
    d.accept(d.placed("density", kDensity));
    // Density is a fill of the photograph only: refused on a solid shape (spec 011, ADR 0044 point
    // 4).
    refuse_code(d, d.solid_placed("density", kDensity), "jobs.fill_not_allowed");
}

TEST_CASE("fill: the motif placement needs its motif object (spec 011, data-model.md)", "[anchored]") {
    Doc d;
    const std::string solid = replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    // The motif object is required by the motif placement. On another placement it is kept when
    // valid.
    d.accept(placed_on(solid, "motif", kMotifObject));
    d.refuse(placed_on(solid, "motif", ""), "anchored.1.motif");
    d.refuse(placed_on(solid, "motif", ",\"motif\":5"), "anchored.1.motif");
    d.refuse(placed_on(solid, "outline", kMotifObject), "anchored.1.placement");
    d.accept(placed_on(solid, "edge", kMotifObject + std::string(kEdge)));
    // A value out of range in the motif object is refused on any placement, and the reason names
    // it.
    d.refuse(
        placed_on(solid, "edge",
                  std::string(kEdge) + replaced(kMotifObject, "\"step_mm\":5", "\"step_mm\":101")),
        "anchored.1.motif");
}

TEST_CASE("fill: every object of an anchored fill is kept whichever placement is chosen",
          "[anchored]") {
    Doc d;
    const std::string solid =
        replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    // The motif placement is chosen with the triangulation pattern. The other pattern objects and
    // the other placement objects are present too: each is checked and kept.
    const std::string motif =
        ",\"motif\":{\"pattern\":\"triangulation\",\"hatching\":{\"angle_deg\":30,\"step_mm\":4},"
        "\"triangulation\":{\"spacing_mm\":6},\"polygonal_patterns\":{\"shape\":\"diamonds\","
        "\"cell_size_mm\":8},"
        "\"eulerian_path\":{\"spacing_mm\":7}}";
    const std::string all = std::string(kEdge) + kDensity + kMesh + motif;
    const std::string text = placed_on(solid, "motif", all);
    const Validated v = validate(d.e, text);
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.json == text);
    // A value out of range in each object that is not chosen is refused, and the reason names the
    // member.
    d.refuse(placed_on(solid, "motif", replaced(all, "\"step_mm\":4", "\"step_mm\":0")),
             "hatching.step_mm");
    d.refuse(placed_on(solid, "motif", replaced(all, "\"cell_size_mm\":8", "\"cell_size_mm\":0")),
             "polygonal_patterns.cell_size_mm");
    d.refuse(placed_on(solid, "motif", replaced(all, "\"spacing_mm\":7", "\"spacing_mm\":1000")),
             "eulerian_path.spacing_mm");
    d.refuse(placed_on(solid, "motif",
                       replaced(all, "\"high_threshold\":150", "\"high_threshold\":300")),
             "anchored.1.edge.high_threshold");
    d.refuse(placed_on(solid, "motif", replaced(all, "\"percent\":40", "\"percent\":150")),
             "anchored.1.density.percent");
    d.refuse(
        placed_on(solid, "motif", replaced(all, "\"grid_spacing_mm\":10", "\"grid_spacing_mm\":0")),
        "anchored.1.mesh.grid_spacing_mm");
}

TEST_CASE("fill: a motif object is checked by the spec 010 parser (jobs.value)", "[anchored]") {
    Doc d;
    const std::string solid = replaced(d.valid(), "\"type\":\"photograph\"", "\"type\":\"solid_shapes\"");
    // A hatching step is from 1 to 100 mm (spec 010, placement::parse_motif): the bounds are accepted, the others not.
    const std::string step_0 = ",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":0}}";
    const std::string step_101 = ",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":101}}";
    const std::string step_100 = ",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":100}}";
    const std::string step_1 = ",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":1}}";
    refuse_code(d, placed_on(solid, "motif", step_0), "jobs.value");
    refuse_code(d, placed_on(solid, "motif", step_101), "jobs.value");
    d.refuse(placed_on(solid, "motif", step_101), "anchored.1.motif");
    d.accept(placed_on(solid, "motif", step_1));
    d.accept(placed_on(solid, "motif", step_100));
}

TEST_CASE("fill: a String whose named set is removed is kept incomplete (ADR 0035, ADR 0048)",
          "[anchored]") {
    Doc d;
    // The set that the String names is removed: the String has no nail source, and is kept with one
    // warning.
    REQUIRE(loomora_editor_remove_item(d.e, LOOMORA_KIND_ANCHORED, 1, 1) == 0);
    const Validated v = validate(d.e, replaced(d.valid(), d.anchored_member(), ""));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 1);
    CHECK(v.mentions("jobs.string_incomplete"));
}

TEST_CASE("fill: a String on a missing image is kept incomplete and its rules are not checked", "[anchored]") {
    Doc d;
    // The image of the String is missing: the anchored rules of the image that is left are not checked against it.
    const std::string gone = "4000";
    const std::string text =
        replaced(d.valid(), "\"image\":" + d.image() + ",\"placement\"", "\"image\":" + gone + ",\"placement\"");
    const Validated v = validate(d.e, text);
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 1);
    CHECK(v.mentions("jobs.string_incomplete"));
}

// ---- ADR 0048: the anchored sets, their image and the set a String names -----------------

TEST_CASE("anchored sets: a set with a known image is accepted and kept as written", "[anchored]") {
    StrDoc d;
    const std::string rules = set_text(d.image());
    const Validated v = validate(d.e, sets_doc(d, "\"1\":" + rules, "2", ""));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 0);
    CHECK(v.json.find("\"anchored\":{\"1\":" + rules + "}") != std::string::npos);
}

TEST_CASE("anchored sets: the image of a set is an image of the project", "[anchored]") {
    StrDoc d;
    const std::string rules = set_text(d.image());
    d.refuse_at(
        sets_doc(d, "\"1\":" + replaced(rules, "\"image\":" + d.image(), "\"image\":4000"), "2", ""),
        "anchored.1.image");
    d.refuse_at(sets_doc(d, "\"1\":" + replaced(rules, "\"image\":" + d.image() + ",", ""), "2", ""),
                "anchored.1.image");
    d.refuse_at(
        sets_doc(d, "\"1\":" + replaced(rules, "\"image\":" + d.image(), "\"image\":0"), "2", ""),
        "anchored.1.image");
    d.refuse_at(
        sets_doc(d, "\"1\":" + replaced(rules, "\"image\":" + d.image(), "\"image\":\"1\""), "2", ""),
        "anchored.1.image");
}

TEST_CASE("anchored sets: an id key is a canonical decimal id", "[anchored]") {
    StrDoc d;
    const std::string rules = set_text(d.image());
    d.accept(sets_doc(d, "\"4294967295\":" + rules, "4294967296", ""));
    const char *const bad[] = {"007", "01", "-1",          "+7",        "7a",
                               " 7",  "",   "12345678901", "4294967296"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("key " << bad[i]);
        d.refuse_at(sets_doc(d, "\"" + std::string(bad[i]) + "\":" + rules, "2", ""),
                    std::string("anchored.") + bad[i]);
    }
}

TEST_CASE("anchored sets: next_anchored_id is required and greater than every set id",
          "[anchored]") {
    StrDoc d;
    const std::string one = "\"1\":" + set_text(d.image());
    const std::string two = one + ",\"2\":" + set_text(d.image());
    d.accept(sets_doc(d, one, "2", ""));
    d.refuse_at(sets_doc(d, one, "1", ""), "next_anchored_id");
    d.refuse_at(sets_doc(d, one, "", ""), "next_anchored_id");
    std::uint32_t second = 0;
    REQUIRE(loomora_editor_add_anchored(d.e, d.big, "{\"name\":\"Second\"}", &second) == 0);
    REQUIRE(second == 2);
    d.accept(sets_doc(d, two, "3", ""));
    d.accept(sets_doc(d, two, "6", ""));
    d.refuse_at(sets_doc(d, two, "2", ""), "next_anchored_id");
    const char *const bad[] = {"0", "-1", "1.5", "\"2\"", "null", "18446744073709551616"};
    for (std::size_t i = 0; i < sizeof bad / sizeof bad[0]; ++i) {
        INFO("next_anchored_id " << bad[i]);
        d.refuse_at(sets_doc(d, one, bad[i], ""), "next_anchored_id");
    }
}

TEST_CASE("anchored sets: a set keeps the rules of an image, checked as before", "[anchored]") {
    StrDoc d;
    const std::string edge = set_text(d.image());
    const std::string mesh =
        replaced(replaced(edge, "\"placement\":\"edge\"", "\"placement\":\"mesh\""), kEdge, kMesh);
    d.refuse_at(sets_doc(d, "\"1\":" + replaced(edge, "\"min_distance_mm\":5,", ""), "2", ""),
                "anchored.1.min_distance_mm");
    d.refuse_at(
        sets_doc(d,
                 "\"1\":" + replaced(edge, "\"max_nails\":200,", "\"max_nails\":200,\"nails\":[],"),
                 "2", ""),
        "anchored.1.nails");
    d.refuse_at(sets_doc(d,
                         "\"1\":" + replaced(edge, "\"max_nails\":200,",
                                             "\"max_nails\":200,\"hint\":false,"),
                         "2", ""),
                "anchored.1.hint");
    // A mesh is not an anchored fill of a photograph (ADR 0044).
    d.refuse_with_code(sets_doc(d, "\"1\":" + mesh, "2", ""), "jobs.fill_not_allowed");
}

TEST_CASE("anchored sets: an image record holds no anchored rules", "[anchored]") {
    StrDoc d;
    d.refuse_at("{\"version\":1,\"images\":{" + d.anchored_images() + "}}",
                "images." + d.image() + ".anchored");
    d.accept("{\"version\":1,\"images\":{" + d.plain_images() + "}}");
}

TEST_CASE("anchored sets: a String names an anchored set of its own image", "[anchored]") {
    StrDoc d;
    const std::string rules = "\"1\":" + set_text(d.image());
    const std::string str = replaced(d.anchored(), "\"image\":", "\"anchored\":1,\"image\":");
    const Validated v = validate(d.e, sets_doc(d, rules, "2", "\"1\":" + str));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 0);
    // An anchored String takes no start nail, as before.
    d.refuse_at(
        sets_doc(d, rules, "2", "\"1\":" + replaced(str, "\"start_nail\":null", "\"start_nail\":3")),
        "strings.1.compute.start_nail");
}

TEST_CASE("anchored sets: a String names a set of another image and is refused", "[anchored]") {
    StrDoc d;
    // The set belongs to another image of the project, not to the image of the String.
    std::uint32_t other = 0;
    REQUIRE(loomora_editor_add_anchored(d.e, d.ids.image[0], "{\"name\":\"Other\"}", &other) == 0);
    REQUIRE(other == 2);
    const std::string rules = "\"2\":" + set_text(std::to_string(d.ids.image[0]));
    d.refuse_at(sets_doc(d, rules, "3", "\"1\":" + d.anchored_on("2")), "strings.1.anchored");
}

TEST_CASE("anchored sets: a String naming an unknown set is kept with a warning", "[anchored]") {
    StrDoc d;
    const std::string str = replaced(d.anchored(), "\"image\":", "\"anchored\":4000,\"image\":");
    const Validated v = validate(d.e, sets_doc(d, "", "", "\"1\":" + str));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 1);
    CHECK(v.mentions("jobs.string_incomplete"));
    CHECK(v.mentions("strings.1.anchored: no anchored set 4000"));
}

TEST_CASE("anchored sets: a String that names no set is kept with a warning", "[anchored]") {
    StrDoc d;
    // The image has a set, but the String names none: it has no nail source.
    const Validated v =
        validate(d.e, sets_doc(d, "\"1\":" + set_text(d.image()), "2", "\"1\":" + d.anchored()));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 1);
    CHECK(v.mentions("jobs.string_incomplete"));
    CHECK(v.mentions("strings.1.anchored: no nail source"));
}

TEST_CASE("anchored sets: a String has one nail source, a layout or an anchored set",
          "[anchored]") {
    StrDoc d;
    const std::string rules = "\"1\":" + set_text(d.image());
    const std::string ref = "\"anchored\":1,\"image\":";
    // A String that names a layout and an anchored set.
    d.refuse_with_code(sets_doc(d, rules, "2", "\"1\":" + replaced(d.fixed(), "\"image\":", ref)),
                       "string.nail_source_conflict");
    // A fixed support takes an anchored set too: the String names no layout, and its start nail is
    // null.
    const std::string bare_fixed = d.make("\"Portrait\"", d.frame(), std::string(), d.image());
    const std::string on_fixed =
        sets_doc(d, rules, "2", "\"1\":" + replaced(bare_fixed, "\"image\":", ref));
    d.accept(on_fixed);
    d.refuse_at(replaced(on_fixed, "\"start_nail\":null", "\"start_nail\":3"),
                "strings.1.compute.start_nail");
}

namespace {

// sets_doc() with the image of `d` as a solid shape (adjustments.type "solid_shapes").
std::string solid_sets_doc(const StrDoc &d, const std::string &sets, const std::string &next,
                           const std::string &strings) {
    return replaced(sets_doc(d, sets, next, strings), "\"type\":\"photograph\"",
                    "\"type\":\"solid_shapes\"");
}

} // namespace

TEST_CASE("test_check_string_refuses_solid_image_without_anchored_set", "[anchored][string]") {
    StrDoc d;
    // The String is on the fixed nails of frame_a: a layout and no anchored set, on a solid image.
    const Validated v =
        validate(d.e, solid_sets_doc(d, "\"1\":" + set_text(d.image()), "2", "\"1\":" + d.fixed()));
    CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(v.mentions("string.solid_needs_anchored"));
    CHECK(v.mentions("String Portrait: image " + d.image() +
                     " is a solid shape image, which needs an anchored nail set"));
}

TEST_CASE("test_check_string_refuses_solid_image_with_no_nail_source", "[anchored][string]") {
    StrDoc d;
    // The String names neither a layout nor an anchored set. A photograph is kept with a warning, a
    // solid shape is refused.
    const Validated v = validate(
        d.e, solid_sets_doc(d, "\"1\":" + set_text(d.image()), "2", "\"1\":" + d.anchored()));
    CHECK(v.status == LOOMORA_ERR_INVALID_ITEM);
    CHECK(v.mentions("string.solid_needs_anchored"));
    CHECK(v.mentions("String Portrait: image " + d.image() + " is a solid shape image"));
}

TEST_CASE("test_check_string_accepts_solid_image_with_anchored_set", "[anchored][string]") {
    StrDoc d;
    const Validated v = validate(
        d.e, solid_sets_doc(d, "\"1\":" + set_text(d.image()), "2", "\"1\":" + d.anchored_on("1")));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 0);
}

TEST_CASE("test_check_string_accepts_photograph_without_anchored_set", "[anchored][string]") {
    StrDoc d;
    // A photograph keeps the rule of the fixed nails: a layout on a fixed frame needs no anchored
    // set.
    d.accept(sets_doc(d, "", "", "\"1\":" + d.fixed()));
}

TEST_CASE("test_check_string_keeps_solid_string_on_missing_image_with_warning",
          "[anchored][string]") {
    StrDoc d;
    // The image of the String is not in the project: the String is kept, the solid rule does not
    // apply.
    const std::string str = replaced(d.fixed(), "\"image\":" + d.image(), "\"image\":4000");
    const Validated v =
        validate(d.e, solid_sets_doc(d, "\"1\":" + set_text(d.image()), "2", "\"1\":" + str));
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.mentions("jobs.string_incomplete"));
}

namespace {

// The nail sources of the compute.json text `text` over the editor `e`, as the C API writes them.
std::string nail_sources_of(const loomora_editor *e, const std::string &text) {
    const int64_t n = loomora_jobs_nail_sources(text.c_str(), e, nullptr, 0);
    REQUIRE(n > 0);
    std::string out(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_jobs_nail_sources(text.c_str(), e, reinterpret_cast<std::uint8_t *>(&out[0]), out.size()) == n);
    return out;
}

} // namespace

TEST_CASE("anchored sets: a set that names no set item is pruned with a warning, and the nail sources do not list it",
          "[anchored]") {
    StrDoc d;
    // Set 1 is an item of the image, set 5 is not: its entry is left by a removal.
    const std::string text =
        sets_doc(d, "\"1\":" + set_text(d.image()) + ",\"5\":" + set_text(d.image()), "6", std::string());
    const Validated v = validate(d.e, text);
    REQUIRE(v.status >= 0);
    CHECK(v.errors == 0);
    CHECK(v.warnings == 1);
    CHECK(v.mentions("jobs.pruned"));
    CHECK(v.mentions("anchored.5: no anchored set 5, pruned"));
    CHECK(v.json.find("\"anchored\":{\"5\":") == std::string::npos);
    CHECK(v.json.find("\"anchored\":{\"1\":{\"image\":") != std::string::npos);
    const std::string sources = nail_sources_of(d.e, text);
    CHECK(sources.find("{\"id\":1,") != std::string::npos);
    CHECK(sources.find("\"id\":5") == std::string::npos);
}

namespace {

// An image of 64 x 64 px added to `e` with no anchored set. Returns its id.
std::uint32_t add_plain_image(loomora_editor *e) {
    const Bytes source = basic_project::make_png(64, 64, 30);
    const Bytes thumb = basic_project::make_png(8, 8, 10);
    const std::string json = "{\"name\":\"Plain\",\"color_mode\":\"gray\",\"shape\":\"square\","
                             "\"width_px\":64,\"height_px\":64}";
    std::uint32_t id = 0;
    REQUIRE(loomora_editor_add_image(e, json.c_str(), &source[0], source.size(), &source[0],
                                     source.size(), &thumb[0], thumb.size(), &id) == 0);
    return id;
}

// compute.json with the image `image` of the type `type` only (the adjustments and the geometry of
// kImageAdjustments, with the type replaced). `members` are more top-level members, each with its
// leading comma.
std::string typed_image_doc(std::uint32_t image, const char *type, const std::string &members = std::string()) {
    const std::string adjustments = replaced(kImageAdjustments, "\"type\":\"photograph\"",
                                             std::string("\"type\":\"") + type + "\"");
    return "{\"version\":1,\"images\":{\"" + std::to_string(image) + "\":{" + adjustments + "," +
           kImageGeometry + "}}" + members + "}";
}

// The text that loomora_jobs_set_image_type gives for the image `image` of `text`, set to `type`.
std::string set_type_text(const std::string &text, std::uint32_t image, const char *type) {
    const int64_t n = loomora_jobs_set_image_type(text.c_str(), image, type, nullptr, 0, nullptr);
    REQUIRE(n > 0);
    std::string out(static_cast<std::size_t>(n), '\0');
    REQUIRE(loomora_jobs_set_image_type(text.c_str(), image, type,
                                        reinterpret_cast<std::uint8_t *>(&out[0]), out.size(),
                                        nullptr) == n);
    return out;
}

} // namespace

TEST_CASE("image: a solid shape image with no anchored set is accepted on validate",
          "[anchored][image]") {
    StrDoc d;
    // The image needs no set of its own: only a String on it does (string.solid_needs_anchored).
    d.accept(typed_image_doc(add_plain_image(d.e), "solid_shapes"));
}

TEST_CASE("image: a solid shape image with an anchored set and a photograph with none are accepted",
          "[anchored][image]") {
    StrDoc d;
    // The image `big` holds set 1 of StrDoc: the set needs no entry of compute.json.
    d.accept(typed_image_doc(d.big, "solid_shapes"));
    d.accept(typed_image_doc(add_plain_image(d.e), "photograph"));
}

TEST_CASE("image: changing an image to solid shapes with no anchored set is accepted on validate",
          "[anchored][image]") {
    StrDoc d;
    const std::uint32_t plain = add_plain_image(d.e);
    const std::string photograph = typed_image_doc(plain, "photograph");
    d.accept(photograph);
    // The caller validates the text of loomora_jobs_set_image_type before it stores it.
    d.accept(set_type_text(photograph, plain, "solid_shapes"));
}

TEST_CASE("anchored: removing the last anchored set of a solid shape image is accepted",
          "[anchored][image]") {
    StrDoc d;
    // The editor holds next_anchored_id 2 after StrDoc adds set 1, and set_compute never lowers it.
    REQUIRE(set_compute(d.e, typed_image_doc(d.big, "solid_shapes", ",\"next_anchored_id\":2").c_str()) == 0);
    REQUIRE(loomora_editor_remove_item(d.e, LOOMORA_KIND_ANCHORED, 1, 1) == 0);
    // The set is gone and the image stays a solid shape: a String on it is what needs a set.
    const Opened s(save_memory(d.e));
    CHECK(s.anchored_sets() == "[]");
}

TEST_CASE("anchored: removing one of two anchored sets of a solid shape image is accepted",
          "[anchored][image]") {
    StrDoc d;
    // The identifier of the second set is the next_anchored_id that StrDoc stored: 2.
    std::uint32_t second = 0;
    REQUIRE(loomora_editor_add_anchored(d.e, d.big, "{\"name\":\"Second\"}", &second) == 0);
    REQUIRE(second == 2);
    REQUIRE(set_compute(d.e, typed_image_doc(d.big, "solid_shapes", ",\"next_anchored_id\":3").c_str()) == 0);
    CHECK(loomora_editor_remove_item(d.e, LOOMORA_KIND_ANCHORED, 1, 0) == 0);
    const Opened s(save_memory(d.e));
    const std::string sets = s.anchored_sets();
    CHECK(sets.find("{\"id\":2,\"name\":\"Second\",") != std::string::npos);
    CHECK(sets.find("\"id\":1,") == std::string::npos);
}
