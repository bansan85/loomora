// Workshop backend (spec 004, T068): the step descriptions of the three winding conventions against the expected
// lines of tools/gen_workshop_vectors.py (workshop_vectors.json, WORKSHOP_VECTORS_DIR), the unweaving search on
// known positions and on impossible input, and the progress store (core/src/workshop, T072). Public C API only;
// the vectors are read with RapidJSON. The expected values are the ones the generator documents, not the code's.
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <cstdint>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../basic_project.hpp"
#include "../format/fs_test_util.hpp"
#include "../multi_project.hpp"

#ifndef WORKSHOP_VECTORS_DIR
#error "WORKSHOP_VECTORS_DIR must name core/tests/workshop (core/tests/CMakeLists.txt)"
#endif

namespace {

typedef std::vector<std::uint8_t> Bytes;

// Project identifiers as the progress store names them (UUID version 4 text).
const char kProjectA[] = "5b3c2e1a-0d4f-4a7b-9c8d-1e2f3a4b5c6d";
const char kProjectB[] = "9f8e7d6c-5b4a-4321-8fed-cba987654321";
const char kUpdatedAt1[] = "2026-11-23T08:00:00Z";
const char kUpdatedAt2[] = "2026-11-23T08:30:00Z";

int32_t collect_bytes(void *user, const std::uint8_t *data, std::size_t len) {
    Bytes *b = static_cast<Bytes *>(user);
    b->insert(b->end(), data, data + len);
    return 0;
}

// Closes an editor when it goes out of scope.
struct EditorGuard {
    loomora_editor *e;
    explicit EditorGuard(loomora_editor *editor) : e(editor) {}
    ~EditorGuard() { loomora_editor_close(e); }
    EditorGuard(const EditorGuard &);
    EditorGuard &operator=(const EditorGuard &);
};

// A reader on an archive; the memory variant keeps the buffer, which is a member here.
struct Opened {
    Bytes bytes;
    loomora_project *p;
    explicit Opened(const Bytes &b) : bytes(b), p(nullptr) {
        REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), nullptr, nullptr, &p, nullptr) == 0);
    }
    ~Opened() { loomora_project_close(p); }
    Opened(const Opened &);
    Opened &operator=(const Opened &);
};

// A workshop reader, closed when it goes out of scope.
struct Reader {
    loomora_workshop *ws;
    Reader(const Opened &project, uint32_t result) : ws(nullptr) {
        REQUIRE(loomora_workshop_open(project.p, result, &ws) == 0);
    }
    ~Reader() { loomora_workshop_close(ws); }
    Reader(const Reader &);
    Reader &operator=(const Reader &);
};

void load_vectors(rapidjson::Document &doc) {
    const std::string path = std::string(WORKSHOP_VECTORS_DIR) + "/workshop_vectors.json";
    std::ifstream file(path.c_str(), std::ios::binary);
    REQUIRE(file.good());
    std::stringstream text;
    text << file.rdbuf();
    doc.Parse(text.str().c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.HasMember("version"));
    REQUIRE(doc["version"].GetInt() == 1);
}

// The nails of the layout: [id, x, y] in millimetres.
std::vector<loomora_nail> nails_of(const rapidjson::Value &layout) {
    const rapidjson::Value &list = layout["nails"];
    std::vector<loomora_nail> nails;
    for (rapidjson::SizeType i = 0; i < list.Size(); ++i) {
        const rapidjson::Value &row = list[i];
        loomora_nail n = loomora_nail();
        n.id = row[static_cast<rapidjson::SizeType>(0)].GetUint();
        n.kind = 1;
        n.x = row[static_cast<rapidjson::SizeType>(1)].GetDouble();
        n.y = row[static_cast<rapidjson::SizeType>(2)].GetDouble();
        n.diameter = 2;
        nails.push_back(n);
    }
    return nails;
}

// The type of step i from its spool: the first step on a spool is its start, the last one on it is its end (a spool
// used once is only started). The editor refuses a segment on a spool that has no start yet (seq.order), so the
// sequences of the cases get these types; the JSON type of the vectors is not used by the editor or the workshop.
std::uint8_t spool_step_type(const rapidjson::Value &steps, rapidjson::SizeType i) {
    const rapidjson::SizeType spool = steps[i]["spool"].GetUint();
    bool first = true;
    bool last = true;
    for (rapidjson::SizeType j = 0; j < steps.Size(); ++j) {
        if (j == i || steps[j]["spool"].GetUint() != spool)
            continue;
        if (j < i)
            first = false;
        else
            last = false;
    }
    return static_cast<std::uint8_t>(first ? 1 : (last ? 2 : 0));
}

// The stored steps of a case: nail, spool, rotation (0 CW, 1 CCW) and type (0 segment, 1 start, 2 end).
std::vector<loomora_step> steps_of(const rapidjson::Value &steps) {
    std::vector<loomora_step> out;
    for (rapidjson::SizeType i = 0; i < steps.Size(); ++i) {
        const rapidjson::Value &s = steps[i];
        loomora_step st = loomora_step();
        st.nail = s["nail"].GetUint();
        st.spool_index = s["spool"].GetUint();
        st.rotation = static_cast<std::uint8_t>(s["rotation"].GetUint());
        st.type = spool_step_type(steps, i);
        out.push_back(st);
    }
    return out;
}

int32_t add_spools(loomora_editor *e, uint32_t out[3]) {
    const char *colours[3] = {"#000000", "#ff0000", "#0000ff"};
    for (int i = 0; i < 3; ++i) {
        const std::string json = "{\"name\":\"Spool " + basic_project::num(static_cast<unsigned long>(i + 1)) +
                                 "\",\"color\":\"" + colours[i] +
                                 "\",\"opacity\":1,\"diameter_mm\":0.3,\"available_length_mm\":200000," +
                                 "\"material\":\"cotton\",\"domain\":\"exterior\"}";
        const int32_t rc = loomora_editor_add_spool(e, json.c_str(), &out[i]);
        if (rc != 0)
            return rc;
    }
    return 0;
}

// A result over the given frame and layout, with three spools and one image, and the stored steps.
int32_t add_workshop_result(loomora_editor *e, const char *name, uint32_t frame, uint32_t layout, uint32_t image,
                            const uint32_t spools[3], const std::vector<loomora_step> &steps, uint32_t *id) {
    std::string selection;
    for (int i = 0; i < 3; ++i)
        selection += std::string(i ? "," : "") + "{\"spool\":" + basic_project::num(spools[i]) +
                     ",\"length_mm\":100000}";
    const std::string json = std::string("{\"name\":\"") + name + "\",\"created_at\":\"" +
                             basic_project::kResultCreatedAt + "\",\"frame\":" + basic_project::num(frame) +
                             ",\"layout\":" + basic_project::num(layout) +
                             ",\"images\":[" + multi_project::one_image(image) + "],\"spools\":[" + selection + "]}";
    const Bytes thumb = basic_project::make_png(4, 4, 200);
    return loomora_editor_add_result(e, json.c_str(), &steps[0], steps.size(), &thumb[0], thumb.size(), nullptr, id);
}

// Every describe case as a result, then the unweaving sequence as a result; returns the archive.
Bytes build_archive(const rapidjson::Document &doc, std::vector<uint32_t> &describe_results,
                    uint32_t &unweave_result) {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e, "Workshop") == 0);
    EditorGuard guard(e);
    uint32_t spools[3] = {0, 0, 0};
    REQUIRE(add_spools(e, spools) == 0);
    uint32_t frame = 0, layout = 0, image = 0;
    REQUIRE(multi_project::add_frame_json(e, multi_project::rect_json("Square 500", 500, 500), &frame) == 0);
    REQUIRE(multi_project::add_layout(e, frame, "Workshop ring", nails_of(doc["layout"]), &layout) == 0);
    REQUIRE(multi_project::add_image_mode(e, "Portrait", "bw", "circle", 40, &image) == 0);
    const rapidjson::Value &cases = doc["describe"];
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        uint32_t id = 0;
        REQUIRE(add_workshop_result(e, cases[c]["name"].GetString(), frame, layout, image, spools,
                                    steps_of(cases[c]["steps"]), &id) == 0);
        describe_results.push_back(id);
    }
    REQUIRE(add_workshop_result(e, "Unweave", frame, layout, image, spools, steps_of(doc["unweave"]["steps"]),
                                &unweave_result) == 0);
    Bytes out;
    REQUIRE(loomora_editor_save_stream(e, basic_project::kModifiedAt, 0, collect_bytes, &out, nullptr) == 0);
    return out;
}

// Checks every step of every describe case against the line of the convention (`key` in the vectors).
void check_describe(int32_t convention, const char *key) {
    rapidjson::Document doc;
    load_vectors(doc);
    std::vector<uint32_t> results;
    uint32_t unweave = 0;
    const Opened project(build_archive(doc, results, unweave));
    const rapidjson::Value &cases = doc["describe"];
    REQUIRE(cases.Size() == results.size());
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        const rapidjson::Value &steps = cases[c]["steps"];
        const rapidjson::Value &lines = cases[c]["lines"][key];
        INFO("case " << cases[c]["name"].GetString() << ", convention " << key);
        REQUIRE(lines.Size() == steps.Size());
        const Reader reader(project, results[c]);
        for (rapidjson::SizeType k = 0; k < steps.Size(); ++k) {
            INFO("step " << (k + 1));
            char line[64];
            loomora_workshop_step out = loomora_workshop_step();
            REQUIRE(loomora_workshop_describe(reader.ws, k + 1, convention, &out, line, sizeof line) == 0);
            CHECK(out.step == k + 1);
            CHECK(out.steps == steps.Size());
            CHECK(out.nail == steps[k]["nail"].GetUint());
            CHECK(out.spool_index == steps[k]["spool"].GetUint());
            CHECK(out.rotation == steps[k]["rotation"].GetUint());
            const uint32_t next = k + 1 < steps.Size() ? steps[k + 1]["nail"].GetUint() : 0;
            CHECK(out.next_nail == next);
            REQUIRE(out.line_len < sizeof line);
            CHECK(std::string(line, out.line_len) == lines[k].GetString());
        }
    }
}

loomora_progress make_state(uint64_t step) {
    loomora_progress state = loomora_progress();
    state.step = step;
    return state;
}

Bytes read_all(const std::string &path) {
    Bytes bytes;
    REQUIRE(fstest::read_file(path, bytes));
    return bytes;
}

std::string as_text(const Bytes &bytes) { return std::string(bytes.begin(), bytes.end()); }

// The one file of the directory whose content contains `needle` (the store's file names are its own business).
std::string file_holding(const fstest::ScratchDir &dir, const std::string &needle) {
    std::string found;
    int hits = 0;
    const std::vector<std::string> names = dir.names();
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (as_text(read_all(dir.file(names[i]))).find(needle) != std::string::npos) {
            found = dir.file(names[i]);
            ++hits;
        }
    }
    REQUIRE(hits == 1);
    return found;
}

} // namespace

TEST_CASE("workshop.describe: relative to travel, every step of every case", "[workshop]") {
    check_describe(LOOMORA_WINDING_RELATIVE, "relative");
}

TEST_CASE("workshop.describe: dial, every step of every case", "[workshop]") {
    check_describe(LOOMORA_WINDING_DIAL, "dial");
}

TEST_CASE("workshop.describe: technical CW, every step of every case", "[workshop]") {
    check_describe(LOOMORA_WINDING_TECHNICAL_CW, "technical-cw");
}

TEST_CASE("workshop.describe: technical CCW, every step of every case", "[workshop]") {
    check_describe(LOOMORA_WINDING_TECHNICAL_CCW, "technical-ccw");
}

TEST_CASE("workshop.describe: a line buffer too small is refused", "[workshop]") {
    rapidjson::Document doc;
    load_vectors(doc);
    std::vector<uint32_t> results;
    uint32_t unweave = 0;
    const Opened project(build_archive(doc, results, unweave));
    const Reader reader(project, results[0]);
    char line[1];
    loomora_workshop_step out = loomora_workshop_step();
    CHECK(loomora_workshop_describe(reader.ws, 1, LOOMORA_WINDING_DIAL, &out, line, sizeof line) ==
          LOOMORA_ERR_CAPACITY);
}

TEST_CASE("workshop.unweave: known positions are found", "[workshop]") {
    rapidjson::Document doc;
    load_vectors(doc);
    std::vector<uint32_t> results;
    uint32_t unweave = 0;
    const Opened project(build_archive(doc, results, unweave));
    const Reader reader(project, unweave);
    const rapidjson::Value &cases = doc["unweave"]["cases"];
    int known = 0;
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        if (cases[c]["found"].IsNull())
            continue;
        ++known;
        INFO("case " << cases[c]["name"].GetString());
        std::vector<uint32_t> nails;
        for (rapidjson::SizeType i = 0; i < cases[c]["nails"].Size(); ++i)
            nails.push_back(cases[c]["nails"][i].GetUint());
        uint64_t found = 0;
        REQUIRE(loomora_workshop_unweave(reader.ws, cases[c]["current_step"].GetUint64(), nails.data(), nails.size(),
                                         &found) == 0);
        CHECK(found == cases[c]["found"].GetUint64());
    }
    CHECK(known == 2);
}

TEST_CASE("workshop.unweave: impossible input is not found and changes nothing", "[workshop]") {
    rapidjson::Document doc;
    load_vectors(doc);
    std::vector<uint32_t> results;
    uint32_t unweave = 0;
    const Opened project(build_archive(doc, results, unweave));
    const Reader reader(project, unweave);
    const rapidjson::Value &cases = doc["unweave"]["cases"];
    const rapidjson::Value *known = nullptr;
    for (rapidjson::SizeType c = 0; c < cases.Size(); ++c) {
        std::vector<uint32_t> nails;
        for (rapidjson::SizeType i = 0; i < cases[c]["nails"].Size(); ++i)
            nails.push_back(cases[c]["nails"][i].GetUint());
        const uint64_t current = cases[c]["current_step"].GetUint64();
        if (!cases[c]["found"].IsNull()) {
            if (known == nullptr)
                known = &cases[c];
            continue;
        }
        INFO("case " << cases[c]["name"].GetString());
        uint64_t found = 4242;
        CHECK(loomora_workshop_unweave(reader.ws, current, nails.data(), nails.size(), &found) ==
              LOOMORA_ERR_NOT_FOUND);
        CHECK(found == 4242);
    }
    // The handle is unchanged by the refused call: a known position is still found on it.
    REQUIRE(known != nullptr);
    std::vector<uint32_t> nails;
    for (rapidjson::SizeType i = 0; i < (*known)["nails"].Size(); ++i)
        nails.push_back((*known)["nails"][i].GetUint());
    uint64_t found = 0;
    REQUIRE(loomora_workshop_unweave(reader.ws, (*known)["current_step"].GetUint64(), nails.data(), nails.size(),
                                     &found) == 0);
    CHECK(found == (*known)["found"].GetUint64());
}

TEST_CASE("workshop.progress: save then load keeps the step and writes no bookmarks",
          "[workshop]") {
    fstest::ScratchDir dir("workshop");
    const loomora_progress saved = make_state(1200);
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &saved, kUpdatedAt1) == 0);
    REQUIRE(dir.names().size() == 1);
    const std::string text = as_text(read_all(dir.file(dir.names()[0])));
    CHECK(text.find("bookmarks") == std::string::npos);
    loomora_progress loaded = loomora_progress();
    REQUIRE(loomora_progress_load(dir.path().c_str(), kProjectA, 1, &loaded) == 0);
    CHECK(loaded.step == 1200);
    CHECK(loaded.bookmark_count == 0);
}

TEST_CASE("workshop.progress: a save with bookmarks is refused and writes nothing", "[workshop]") {
    fstest::ScratchDir dir("workshop");
    loomora_progress state = make_state(9);
    state.bookmark_count = 1;
    state.bookmarks[0] = 3;
    CHECK(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &state, kUpdatedAt1) ==
          LOOMORA_ERR_INVALID);
    CHECK(dir.names().empty());
}

TEST_CASE("workshop.progress: a record with a bookmarks member is refused as corrupt",
          "[workshop]") {
    fstest::ScratchDir dir("workshop");
    const loomora_progress state = make_state(5);
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &state, kUpdatedAt1) == 0);
    REQUIRE(dir.names().size() == 1);
    const std::string old_record =
        std::string("{\"version\":1,\"project_id\":\"") + kProjectA +
        "\",\"result_id\":1,\"step\":5,\"bookmarks\":[3],\"updated_at\":\"" + kUpdatedAt1 + "\"}\n";
    REQUIRE(
        fstest::write_file(dir.file(dir.names()[0]), Bytes(old_record.begin(), old_record.end())));
    loomora_progress loaded = loomora_progress();
    CHECK(loomora_progress_load(dir.path().c_str(), kProjectA, 1, &loaded) == LOOMORA_ERR_CORRUPT);
}

TEST_CASE("workshop.progress: a second save replaces the first atomically", "[workshop]") {
    fstest::ScratchDir dir("workshop");
    const loomora_progress first = make_state(10);
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &first, kUpdatedAt1) == 0);
    const loomora_progress second = make_state(1200);
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &second, kUpdatedAt2) == 0);
    // One file only: the temporary file of the replace is gone.
    REQUIRE(dir.names().size() == 1);
    const std::string text = as_text(read_all(dir.file(dir.names()[0])));
    CHECK(text.find(kUpdatedAt2) != std::string::npos);
    CHECK(text.find(kUpdatedAt1) == std::string::npos);
    loomora_progress loaded = loomora_progress();
    REQUIRE(loomora_progress_load(dir.path().c_str(), kProjectA, 1, &loaded) == 0);
    CHECK(loaded.step == 1200);
    CHECK(loaded.bookmark_count == 0);
}

TEST_CASE("workshop.progress: a corrupt file is refused and the next save repairs it", "[workshop]") {
    fstest::ScratchDir dir("workshop");
    const loomora_progress good = make_state(77);
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &good, kUpdatedAt1) == 0);
    REQUIRE(dir.names().size() == 1);
    const std::string path = dir.file(dir.names()[0]);
    const char *const damaged[] = {"not a progress file at all", "{\"version\":1,\"project_id\":"};
    for (std::size_t i = 0; i < sizeof damaged / sizeof damaged[0]; ++i) {
        INFO("damage " << i);
        const std::string junk(damaged[i]);
        REQUIRE(fstest::write_file(path, Bytes(junk.begin(), junk.end())));
        loomora_progress loaded = loomora_progress();
        CHECK(loomora_progress_load(dir.path().c_str(), kProjectA, 1, &loaded) == LOOMORA_ERR_CORRUPT);
    }
    const loomora_progress repaired = make_state(78);
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &repaired, kUpdatedAt2) == 0);
    loomora_progress loaded = loomora_progress();
    REQUIRE(loomora_progress_load(dir.path().c_str(), kProjectA, 1, &loaded) == 0);
    CHECK(loaded.step == 78);
}

TEST_CASE("workshop.progress: another project's or result's file is never used", "[workshop]") {
    fstest::ScratchDir dir("workshop");
    const loomora_progress state = make_state(40);
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &state, kUpdatedAt1) == 0);
    loomora_progress loaded = loomora_progress();
    // Another result of the same project, and another project: no file under those identifiers.
    CHECK(loomora_progress_load(dir.path().c_str(), kProjectA, 2, &loaded) == LOOMORA_ERR_NOT_FOUND);
    CHECK(loomora_progress_load(dir.path().c_str(), kProjectB, 1, &loaded) == LOOMORA_ERR_NOT_FOUND);
    // A file of project A copied to the place of project B (same result): its content names project A, so it is refused.
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectB, 1, &state, kUpdatedAt1) == 0);
    const std::string a_file = file_holding(dir, kProjectA);
    const std::string b_file = file_holding(dir, kProjectB);
    REQUIRE(fstest::write_file(b_file, read_all(a_file)));
    CHECK(loomora_progress_load(dir.path().c_str(), kProjectB, 1, &loaded) == LOOMORA_ERR_CORRUPT);
    // The file of project A itself is still fine.
    CHECK(loomora_progress_load(dir.path().c_str(), kProjectA, 1, &loaded) == 0);
    CHECK(loaded.step == 40);
}

TEST_CASE("workshop.progress: the stored updated_at is the one the caller passed", "[workshop]") {
    fstest::ScratchDir dir("workshop");
    const loomora_progress state = make_state(5);
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &state, kUpdatedAt1) == 0);
    CHECK(file_holding(dir, kUpdatedAt1).size() > 0);
    loomora_progress loaded = loomora_progress();
    REQUIRE(loomora_progress_load(dir.path().c_str(), kProjectA, 1, &loaded) == 0);
    CHECK(std::string(loaded.updated_at) == kUpdatedAt1);
    REQUIRE(loomora_progress_save(dir.path().c_str(), kProjectA, 1, &state, kUpdatedAt2) == 0);
    REQUIRE(loomora_progress_load(dir.path().c_str(), kProjectA, 1, &loaded) == 0);
    CHECK(std::string(loaded.updated_at) == kUpdatedAt2);
}

TEST_CASE("workshop.progress: a missing file is not found and nothing is written", "[workshop]") {
    fstest::ScratchDir dir("workshop");
    loomora_progress loaded = loomora_progress();
    CHECK(loomora_progress_load(dir.path().c_str(), kProjectA, 1, &loaded) == LOOMORA_ERR_NOT_FOUND);
    CHECK(dir.names().empty());
}
