// ADR 0030 (format corrections of spec 004): one test case per correction. The reader cases assemble
// their archive here with the test-side ZIP builder (no code of the writer): a project of spools only,
// whose manifest and spools.json carry the values under test, with the sizes and SHA-256 the reader
// checks. The model cases call the check functions of the model directly.
#include <catch2/catch.hpp>

#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../basic_project.hpp"
#include "format/model/frame.hpp"
#include "format/model/image.hpp"
#include "format/model/project.hpp"
#include "format/report.hpp"
#include "format/sha256.hpp"
#include "zip_builder.hpp"

using basic_project::Bytes;
using namespace loomora::format;
using namespace loomora::format::model;

namespace {

// The text of spools.json with one spool of identifier `id` (JSON text).
std::string spools_text(const std::string &id) {
    return "{\"spools\":[{\"id\":" + id + ",\"name\":\"Black\",\"color\":\"#000000\",\"opacity\":1,"
           "\"diameter_mm\":0.3,\"available_length_mm\":200000,\"material\":\"cotton\",\"domain\":\"exterior\"}]}";
}

// The archive of a project of spools only: `count`, `order` and `next` are the spool counts, identifiers
// and next_id as JSON text (for example "1", "[4294967295]", "4294967296").
Bytes spools_archive(const std::string &spools, const std::string &count, const std::string &order,
                     const std::string &next, const std::string &title = "Living room") {
    const std::string sha = loomora::format::sha256_hex(spools.data(), spools.size());
    const std::string manifest =
        "{\"format\":{\"name\":\"loomora\",\"major\":1,\"minor\":0},\"min_reader\":\"1.0\","
        "\"project_id\":\"9b1deb4d-3b7d-4bad-9bdd-2b0d7b3dcb6d\",\"title\":\"" + title + "\","
        "\"created_at\":\"2026-11-17T09:00:00Z\",\"modified_at\":\"2026-11-17T09:00:00Z\","
        "\"generator\":{\"application\":\"Loomora\",\"version\":\"0.1.0\",\"platform\":\"windows\","
        "\"architecture\":\"x86_64\"},\"profile\":\"full\",\"editable\":true,"
        "\"counts\":{\"frames\":0,\"layouts\":0,\"images\":0,\"spools\":" + count + ",\"results\":0},"
        "\"next_id\":{\"frame\":1,\"layout\":1,\"image\":1,\"spool\":" + next + ",\"result\":1},"
        "\"order\":{\"frames\":[],\"layouts\":[],\"images\":[],\"spools\":" + order + ",\"results\":[]},"
        "\"required_features\":[],\"entries\":{\"spools.json\":{\"size\":" + std::to_string(spools.size()) +
        ",\"sha256\":\"" + sha + "\"}},\"extensions\":{}}";
    std::vector<ziptest::Entry> entries;
    entries.push_back(ziptest::file("manifest.json", manifest, 8));
    entries.push_back(ziptest::file("spools.json", spools, 8));
    return ziptest::build(ziptest::with_mimetype(entries)).bytes;
}

std::string report_text(const loomora_report *r, std::size_t index, int32_t field) {
    const std::int64_t n = loomora_report_text(r, index, field, nullptr, 0);
    REQUIRE(n >= 0);
    std::string s(static_cast<std::size_t>(n), '\0');
    if (n > 0)
        REQUIRE(loomora_report_text(r, index, field, reinterpret_cast<std::uint8_t *>(&s[0]), s.size()) == n);
    return s;
}

// Opens `archive` through the C API: returns the return code, `project` receives the handle (null when
// refused) and `code` the code of the first issue of the report ("" when the report is empty).
int32_t open_archive(const Bytes &archive, loomora_project **project, std::string &code) {
    loomora_report *report = nullptr;
    *project = nullptr;
    const int32_t rc = loomora_project_open_memory(archive.data(), archive.size(), nullptr, nullptr, project, &report);
    code.clear();
    if (report != nullptr) {
        if (loomora_report_count(report) > 0)
            code = report_text(report, 0, 1);
        loomora_report_free(report);
    }
    return rc;
}

} // namespace

TEST_CASE("format fixes: item ids 4294967295 and 0 are valid", "[format]") {
    loomora_project *p = nullptr;
    std::string code;
    // The largest identifier: next_id is one past it, 4294967296.
    const Bytes top = spools_archive(spools_text("4294967295"), "1", "[4294967295]", "4294967296");
    REQUIRE(open_archive(top, &p, code) == 0);
    CHECK(code.empty());
    REQUIRE(p != nullptr);
    uint32_t ids[1] = {0};
    CHECK(loomora_project_ids(p, LOOMORA_KIND_SPOOL, ids, 1) == 1);
    CHECK(ids[0] == 4294967295u);
    loomora_project_close(p);

    // The identifier 0 with next_id 1 (the minimum).
    const Bytes zero = spools_archive(spools_text("0"), "1", "[0]", "1");
    REQUIRE(open_archive(zero, &p, code) == 0);
    CHECK(code.empty());
    REQUIRE(p != nullptr);
    CHECK(loomora_project_ids(p, LOOMORA_KIND_SPOOL, ids, 1) == 1);
    CHECK(ids[0] == 0u);
    loomora_project_close(p);
}

TEST_CASE("format fixes: next_id is from 1 to 4294967296", "[format]") {
    // A project without spools: the counter of the spools alone changes. 0 is refused, 1 is the minimum,
    // 4294967296 (one past the largest identifier) is the maximum, and 4294967297 is refused.
    const std::string none = "{\"spools\":[]}";
    loomora_project *p = nullptr;
    std::string code;
    const Bytes zero = spools_archive(none, "0", "[]", "0");
    CHECK(open_archive(zero, &p, code) != 0);
    CHECK(code == "manifest.next_id");
    CHECK(p == nullptr);

    const Bytes one = spools_archive(none, "0", "[]", "1");
    REQUIRE(open_archive(one, &p, code) == 0);
    CHECK(code.empty());
    loomora_project_close(p);

    const Bytes max = spools_archive(none, "0", "[]", "4294967296");
    REQUIRE(open_archive(max, &p, code) == 0);
    CHECK(code.empty());
    loomora_project_close(p);

    const Bytes above = spools_archive(none, "0", "[]", "4294967297");
    CHECK(open_archive(above, &p, code) != 0);
    CHECK(p == nullptr);
}

namespace {

// The code of the first error of check_frame for `f` ("" when the frame is valid).
std::string frame_check(const Frame &f) {
    Report r;
    check_frame(f, "frames/12/frame.json", r);
    return r.count() == 0 ? std::string() : r.at(0).code;
}

// A valid 3D frame with a mesh of 8 vertices and 12 triangles (the model rules only).
Frame mesh_frame() {
    Frame f;
    f.id = 12;
    f.name = "Cube";
    f.kind = kFrame3D;
    f.width_mm = 100;
    f.height_mm = 100;
    f.depth_mm = 100;
    f.background = "#ffffff";
    f.outline.type = "rectangle";
    f.outline.params_json = "{\"width_mm\":100,\"height_mm\":100}";
    const Point pts[] = {{-50, -50}, {50, -50}, {50, 50}, {-50, 50}};
    f.outline.polyline.assign(pts, pts + 4);
    f.surface = kSurfaceMesh;
    f.body = kBodyShell;
    f.has_mesh = true;
    f.mesh.vertices = 8;
    f.mesh.triangles = 12;
    f.mesh.watertight = true;
    f.mesh.manifold = true;
    f.mesh.has_normals = true;
    return f;
}

} // namespace

TEST_CASE("format fixes: a mesh has at least 3 vertices and 1 triangle", "[format]") {
    Frame f = mesh_frame();
    CHECK(frame_check(f).empty());
    f.mesh.vertices = 2;
    CHECK(frame_check(f) == "schema.value");
    f.mesh.vertices = 3;
    f.mesh.triangles = 0;
    CHECK(frame_check(f) == "schema.value");
    f.mesh.triangles = 1;
    CHECK(frame_check(f).empty());
}

TEST_CASE("format fixes: a mesh source name is at most 256 bytes", "[format]") {
    Frame f = mesh_frame();
    f.mesh.has_source = true;
    f.mesh.source_name = std::string(256, 'm');
    CHECK(frame_check(f).empty());
    f.mesh.source_name = std::string(257, 'm');
    CHECK(frame_check(f) == "schema.value");
}

namespace {

// The code of the first error of check_image for `i` in the profile `p` ("" when the image is valid).
std::string image_check(const Image &i, Profile p) {
    Report r;
    check_image(i, p, "images/1/image.json", r);
    return r.count() == 0 ? std::string() : r.at(0).code;
}

// A valid image of a full project: a 1200 x 1200 px round portrait with its source picture.
Image picture() {
    Image i;
    i.id = 1;
    i.name = "Portrait";
    i.color_mode = kColorBw;
    i.shape = kShapeCircle;
    i.width_px = 1200;
    i.height_px = 1200;
    i.has_source = true;
    i.source.entry = "images/1/source.jpg";
    i.source.format = "jpeg";
    i.source.size = 345678;
    i.thumbnail.entry = "images/1/thumb.png";
    return i;
}

} // namespace

TEST_CASE("format fixes: a full project keeps the image source", "[format]") {
    Image i = picture();
    CHECK(image_check(i, kProfileFull).empty());
    i.has_source = false;
    CHECK(image_check(i, kProfileFull) == "schema.value");
    // A light project keeps no source: without one it is valid.
    CHECK(image_check(i, kProfileLight).empty());
}

namespace {

// `s` repeated `n` times.
std::string repeat(const std::string &s, std::size_t n) {
    std::string r;
    for (std::size_t i = 0; i < n; ++i)
        r += s;
    return r;
}

} // namespace

TEST_CASE("format fixes: name limits count UTF-8 bytes", "[format]") {
    // U+00E9 is 2 bytes in UTF-8: 128 of them are 256 bytes (the limit of a name), 129 of them are 258 bytes
    // although they are only 129 characters, and 512 of them are the longest title (1024 bytes).
    const std::string e = "\xC3\xA9";
    Frame f = mesh_frame();
    f.mesh.has_source = false;
    f.name = repeat(e, 128);
    CHECK(frame_check(f).empty());
    f.name = repeat(e, 129);
    CHECK(frame_check(f) == "schema.value");

    Image i = picture();
    i.name = repeat(e, 128);
    CHECK(image_check(i, kProfileFull).empty());
    i.name = repeat(e, 129);
    CHECK(image_check(i, kProfileFull) == "schema.value");

    loomora_project *p = nullptr;
    std::string code;
    const std::string spools = "{\"spools\":[]}";
    const Bytes longest = spools_archive(spools, "0", "[]", "1", repeat(e, 512));
    REQUIRE(open_archive(longest, &p, code) == 0);
    CHECK(code.empty());
    loomora_project_close(p);
    const Bytes too_long = spools_archive(spools, "0", "[]", "1", repeat(e, 513));
    CHECK(open_archive(too_long, &p, code) != 0);
    CHECK(p == nullptr);
}

TEST_CASE("format fixes: a mesh given for a frame without one is refused", "[format]") {
    loomora_editor *e = nullptr;
    REQUIRE(basic_project::create(&e) == 0);
    const std::string frame =
        "{\"name\":\"Square 50\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":500,\"height_mm\":500},"
        "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_mm\":500,\"height_mm\":500},"
        "\"polyline\":[[-250,-250],[250,-250],[250,250],[-250,250]]},\"exclusions\":[],\"surface\":\"plane\"}";
    uint32_t id = 0;
    REQUIRE(loomora_editor_add_frame(e, frame.c_str(), &id) == 0);

    // The same frame with a mesh description: the frame has no mesh, so the description is refused (it used to be
    // dropped without a word).
    const std::string with_mesh = frame.substr(0, frame.size() - 1) +
        ",\"mesh\":{\"vertices\":4,\"triangles\":4,\"watertight\":true,\"manifold\":true,\"has_normals\":false}}";
    CHECK(loomora_editor_replace_item(e, LOOMORA_KIND_FRAME, id, with_mesh.c_str(), 0) == LOOMORA_ERR_INVALID_ITEM);
    // The frame without it is replaced by itself: nothing to refuse.
    CHECK(loomora_editor_replace_item(e, LOOMORA_KIND_FRAME, id, frame.c_str(), 0) == 0);
    loomora_editor_close(e);
}
