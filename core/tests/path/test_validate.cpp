// Validation of a path computation request against the project (spec 006, T060, FR-010): loomora_path_validate
// refuses each case of the Rule column of the request table of data-model.md with LOOMORA_ERR_INVALID_ITEM and
// "<field>: <message>" in the message buffer, and returns 0 for a valid request. After the project checks, the memory
// refusal (LOOMORA_ERR_NO_MEMORY) compares the estimate of the lowest level with the available_bytes argument
// (contracts/c-api-path.md, Estimate and validation). The estimate is loomora_path_canvas_bytes.
//
// The expected values are those of data-model.md and contracts/c-api-path.md, not of an implementation.
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../export_project.hpp"
#include "../format/fs_test_util.hpp"
#include "fixtures/reference_project.hpp"

namespace {

// What one project of a case holds: the reference items (fixture), with the changes of the case.
struct Variant {
    std::uint32_t nails;       // nails of the layout (the fixture places them on a circle of 240 mm)
    std::uint32_t image_w;     // image size in pixels; the frame box is 500 mm x 500 mm
    std::uint32_t image_h;
    bool target;               // the image has a target raster (NULL target otherwise: no processed image)
    unsigned spools;           // spools added: 0, 1 or 2
    std::string spool_json;    // the json of every spool added
    bool frame_3d;             // a 3D frame is added next to the 2D frame of the layout
    Variant()
        : nails(path_reference::kSmallNailCount), image_w(512), image_h(512), target(true), spools(1),
          spool_json(path_reference::spool_json()), frame_3d(false) {}
};

// The identifiers of a built project (the editor allocates them).
struct Built {
    path_reference::Ids ids;          // frame (2D), layout, image, spool (the first one)
    std::uint32_t frame_3d;           // the 3D frame, when the variant adds one
    std::vector<std::uint32_t> spools;
    Built() : frame_3d(0) {
        ids.frame = 0;
        ids.layout = 0;
        ids.image = 0;
        ids.spool = 0;
        ids.nails = 0;
    }
};

std::string uint_text(std::uint32_t v) { return path_reference::uint_text(v); }

// The request of the request table (data-model.md) with the page defaults; the ids, the spool list (JSON array) and
// the start nail (JSON value) are given.
std::string request_text(std::uint32_t frame, std::uint32_t layout, std::uint32_t image, const std::string &spools,
                         const std::string &start_nail) {
    return "{\"frame\":" + uint_text(frame) + ",\"layout\":" + uint_text(layout) + ",\"image\":" + uint_text(image) +
           ",\"spools\":" + spools +
           ",\"mode\":\"photo\",\"algorithm\":\"greedy\",\"line_count\":3000,\"max_length_m\":300,"
           "\"error_threshold_pct\":1,\"string_diameter_mm\":0.2,\"contrast\":0,"
           "\"resolution\":\"standard\",\"engine\":\"auto\",\"strategy\":\"sequential\",\"start_nail\":" +
           start_nail + "}";
}

std::string spools_text(const std::vector<std::uint32_t> &ids) {
    std::string s = "[";
    for (std::size_t i = 0; i < ids.size(); ++i)
        s += std::string(i ? "," : "") + uint_text(ids[i]);
    return s + "]";
}

// The request that the reference project of the variant satisfies: the 2D frame, the layout, the image, the one
// spool, start nail null.
std::string valid_request(const Built &b) {
    return request_text(b.ids.frame, b.ids.layout, b.ids.image, spools_text(b.spools), "null");
}

std::string image_json(const Variant &v) {
    const std::string shape = v.image_w == v.image_h ? "square" : "landscape";
    return "{\"name\":\"Gradient\",\"color_mode\":\"color\",\"shape\":\"" + shape +
           "\",\"width_px\":" + uint_text(v.image_w) + ",\"height_px\":" + uint_text(v.image_h) + "}";
}

// The gradient of the reference target as RGBA8, top row first (fixture, make_gradient_png).
std::vector<std::uint8_t> gradient_rgba(std::uint32_t w, std::uint32_t h) {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(w) * h * 4u);
    for (std::uint32_t y = 0; y < h; ++y)
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * w + x) * 4u;
            px[i] = static_cast<std::uint8_t>(x * 255u / (w - 1));
            px[i + 1] = static_cast<std::uint8_t>(y * 255u / (h - 1));
            px[i + 2] = 128;
            px[i + 3] = 255;
        }
    return px;
}

// The layout of `count` nails on the circle of the reference frame (fixture, add_items).
int32_t add_nails(loomora_editor *e, std::uint32_t frame, std::uint32_t count, std::uint32_t *id) {
    std::vector<loomora_nail> nails(count);
    for (std::uint32_t i = 0; i < count; ++i) {
        const double a = 2.0 * path_reference::kPi * i / count;
        loomora_nail n = loomora_nail();
        n.id = i;
        n.kind = 1; // boundary
        n.x = path_reference::round3(path_reference::kNailRadiusMm * std::cos(a));
        n.y = path_reference::round3(path_reference::kNailRadiusMm * std::sin(a));
        n.diameter = 2.0;
        nails[i] = n;
    }
    return loomora_editor_add_layout(e, frame, path_reference::layout_json(count).c_str(), &nails[0], nails.size(), id);
}

// Adds the items of the variant to a new editor (fixture items, changed as the variant says).
int32_t build_editor(const Variant &v, loomora_editor **out, Built *b) {
    *out = nullptr;
    loomora_editor *e = nullptr;
    int32_t rc = loomora_editor_create(path_reference::project_random(), "Path validate", path_reference::kCreatedAt, &e);
    if (rc != 0)
        return rc;
    rc = loomora_editor_add_frame(e, path_reference::frame_json().c_str(), &b->ids.frame);
    if (rc == 0 && v.frame_3d)
        rc = export_project::add_frame_3d_full(e, &b->frame_3d);
    if (rc == 0)
        rc = add_nails(e, b->ids.frame, v.nails, &b->ids.layout);
    if (rc == 0) {
        const path_reference::Bytes image = path_reference::make_gradient_png(v.image_w, v.image_h);
        const path_reference::Bytes thumb =
            path_reference::make_gradient_png(path_reference::kThumbSide, path_reference::kThumbSide);
        rc = loomora_editor_add_image(e, image_json(v).c_str(), &image[0], image.size(),
                                      v.target ? &image[0] : nullptr, v.target ? image.size() : 0, &thumb[0],
                                      thumb.size(), &b->ids.image);
    }
    for (unsigned i = 0; rc == 0 && i < v.spools; ++i) {
        std::uint32_t id = 0;
        rc = loomora_editor_add_spool(e, v.spool_json.c_str(), &id);
        b->spools.push_back(id);
    }
    if (rc != 0) {
        loomora_editor_close(e);
        return rc;
    }
    if (!b->spools.empty())
        b->ids.spool = b->spools[0];
    b->ids.nails = v.nails;
    // The compute.json of the reference project (fixture set_compute, ADR 0029): the minimum step of the layout is read
    // from it by every check of the request.
    rc = path_reference::set_compute(e, b->ids);
    if (rc != 0) {
        loomora_editor_close(e);
        return rc;
    }
    *out = e;
    return 0;
}

// Builds the variant, saves it to `path` and opens it: the project handle that the validation takes.
int32_t open_project(const Variant &v, const std::string &path, Built *b, loomora_project **project) {
    *project = nullptr;
    loomora_editor *e = nullptr;
    int32_t rc = build_editor(v, &e, b);
    if (rc != 0)
        return rc;
    rc = path_reference::save_project(e, path.c_str());
    loomora_editor_close(e);
    if (rc != 0)
        return rc;
    loomora_report *report = nullptr;
    rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, project, &report);
    loomora_report_free(report);
    return rc;
}

// The memory the helper gives: 1 TiB, so the memory refusal never hides the project refusals checked here.
const std::uint64_t kAvailableBytes = static_cast<std::uint64_t>(1) << 40;

// Runs loomora_path_validate; the message buffer is NUL-terminated (cap 256).
std::string validate(const loomora_project *p, const std::string &request, int32_t *rc) {
    char msg[256];
    std::memset(msg, 0, sizeof msg);
    *rc = loomora_path_validate(p, request.c_str(), kAvailableBytes, msg, sizeof msg);
    return std::string(msg);
}

// True when the message starts with "<field>: " (the refusal names the field).
bool names_field(const std::string &msg, const char *field) {
    const std::string prefix = std::string(field) + ": ";
    return msg.compare(0, prefix.size(), prefix) == 0;
}

// The request is refused with LOOMORA_ERR_INVALID_ITEM, the field named in the message, and, when given, the reason.
void check_refused(const loomora_project *p, const std::string &request, const char *field,
                   const char *reason = nullptr) {
    int32_t rc = 0;
    const std::string msg = validate(p, request, &rc);
    CAPTURE(msg);
    CHECK(rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(names_field(msg, field));
    if (reason != nullptr)
        CHECK(msg.find(reason) != std::string::npos);
}

} // namespace

TEST_CASE("a 3D frame is refused with the field frame", "[path]") {
    fstest::ScratchDir dir("path-validate-3d");
    Variant v;
    v.frame_3d = true;
    Built b;
    loomora_project *p = nullptr;
    REQUIRE(open_project(v, dir.file("3d.loomora"), &b, &p) == 0);
    REQUIRE(p != nullptr);
    REQUIRE(b.frame_3d != 0);
    // The 3D frame with the 2D layout: the frame is the first rule checked (data-model.md, request table).
    check_refused(p, request_text(b.frame_3d, b.ids.layout, b.ids.image, spools_text(b.spools), "null"), "frame",
                  "3D, planned");
    loomora_project_close(p);
}

TEST_CASE("a layout of one nail is refused with the field layout", "[path]") {
    fstest::ScratchDir dir("path-validate-one-nail");
    Variant v;
    v.nails = 1;
    Built b;
    loomora_project *p = nullptr;
    REQUIRE(open_project(v, dir.file("one-nail.loomora"), &b, &p) == 0);
    REQUIRE(p != nullptr);
    check_refused(p, valid_request(b), "layout");
    loomora_project_close(p);
}

TEST_CASE("a layout whose estimate does not fit the memory gives LOOMORA_ERR_NO_MEMORY", "[path]") {
    fstest::ScratchDir dir("path-validate-memory");
    Variant v;
    Built b;
    loomora_project *p = nullptr;
    REQUIRE(open_project(v, dir.file("memory.loomora"), &b, &p) == 0);
    REQUIRE(p != nullptr);
    const std::string request = valid_request(b);
    // The estimate at the lowest level (2, low_memory) is larger than the one byte the caller gives to the canvas.
    REQUIRE(loomora_path_canvas_bytes(p, request.c_str(), 2) > 1);
    const std::vector<std::uint8_t> target = gradient_rgba(path_reference::kImageSide, path_reference::kImageSide);
    loomora_path_job *job = nullptr;
    CHECK(loomora_path_job_create(p, request.c_str(), &target[0], path_reference::kImageSide,
                                  path_reference::kImageSide, 1, &job) == LOOMORA_ERR_NO_MEMORY);
    CHECK(job == nullptr);
    loomora_project_close(p);
}

TEST_CASE("validate: the lowest-level estimate that does not fit gives LOOMORA_ERR_NO_MEMORY", "[path]") {
    fstest::ScratchDir dir("path-validate-memory-check");
    Variant v;
    Built b;
    loomora_project *p = nullptr;
    REQUIRE(open_project(v, dir.file("memory-check.loomora"), &b, &p) == 0);
    REQUIRE(p != nullptr);
    const std::string request = valid_request(b);
    char msg[256];
    std::memset(msg, 0, sizeof msg);
    // A valid request (the project checks pass) whose lowest-level estimate is larger than one byte.
    CHECK(loomora_path_validate(p, request.c_str(), 1, msg, sizeof msg) == LOOMORA_ERR_NO_MEMORY);
    // The same request with 1 TiB available is valid.
    CHECK(loomora_path_validate(p, request.c_str(), kAvailableBytes, msg, sizeof msg) == 0);
    loomora_project_close(p);
}

TEST_CASE("an image without target is refused with the field image", "[path]") {
    fstest::ScratchDir dir("path-validate-no-target");
    Variant v;
    v.target = false;
    Built b;
    loomora_project *p = nullptr;
    REQUIRE(open_project(v, dir.file("no-target.loomora"), &b, &p) == 0);
    REQUIRE(p != nullptr);
    check_refused(p, valid_request(b), "image");
    loomora_project_close(p);
}

TEST_CASE("an image whose aspect differs from the frame box is accepted: the job takes the part of the frame's "
          "proportions",
          "[path]") {
    fstest::ScratchDir dir("path-validate-aspect");
    Variant v;
    v.image_w = 512;
    v.image_h = 400; // 1.28 against the square frame box
    Built b;
    loomora_project *p = nullptr;
    REQUIRE(open_project(v, dir.file("aspect.loomora"), &b, &p) == 0);
    REQUIRE(p != nullptr);
    int32_t rc = -1;
    validate(p, valid_request(b), &rc);
    CHECK(rc == 0);
    loomora_project_close(p);

    // A portrait image (0.5 against the square frame box) is accepted too.
    Variant portrait;
    portrait.image_w = 200;
    portrait.image_h = 400;
    Built bp;
    loomora_project *q = nullptr;
    REQUIRE(open_project(portrait, dir.file("aspect-portrait.loomora"), &bp, &q) == 0);
    REQUIRE(q != nullptr);
    validate(q, valid_request(bp), &rc);
    CHECK(rc == 0);
    loomora_project_close(q);
}

TEST_CASE("a start nail that is not in the layout is refused with the field start_nail", "[path]") {
    fstest::ScratchDir dir("path-validate-start-nail");
    Variant v;
    Built b;
    loomora_project *p = nullptr;
    REQUIRE(open_project(v, dir.file("start-nail.loomora"), &b, &p) == 0);
    REQUIRE(p != nullptr);
    // The nails of the layout have the identifiers 0 to nails - 1 (fixture); 999 is not one of them.
    check_refused(p, request_text(b.ids.frame, b.ids.layout, b.ids.image, spools_text(b.spools), "999"),
                  "start_nail");
    loomora_project_close(p);
}

TEST_CASE("a light copy is refused with the field image, which has no target", "[path]") {
    fstest::ScratchDir dir("path-validate-light");
    Variant v;
    Built b;
    loomora_project *full = nullptr;
    REQUIRE(open_project(v, dir.file("full.loomora"), &b, &full) == 0);
    REQUIRE(full != nullptr);
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_export_path(full, dir.file("light.loomora").c_str(), LOOMORA_PROFILE_LIGHT, nullptr, 0,
                                        path_reference::kModifiedAt, 0, nullptr, nullptr, &report) == 0);
    loomora_report_free(report);
    loomora_project_close(full);

    loomora_project *light = nullptr;
    REQUIRE(loomora_project_open_path(dir.file("light.loomora").c_str(), nullptr, nullptr, &light, &report) == 0);
    loomora_report_free(report);
    REQUIRE(light != nullptr);
    REQUIRE(loomora_project_is_light(light) == 1);
    check_refused(light, valid_request(b), "image");
    loomora_project_close(light);
}

TEST_CASE("no spool is refused with the reason Select at least one spool", "[path][spools]") {
    fstest::ScratchDir dir("path-validate-spools");

    Variant none;
    none.spools = 0;
    Built b0;
    loomora_project *p0 = nullptr;
    REQUIRE(open_project(none, dir.file("no-spool.loomora"), &b0, &p0) == 0);
    REQUIRE(p0 != nullptr);
    check_refused(p0, request_text(b0.ids.frame, b0.ids.layout, b0.ids.image, "[]", "null"), "spools",
                  "Select at least one spool.");
    loomora_project_close(p0);
}

TEST_CASE("two spools of the project are accepted, a spool that the project lacks is refused", "[path][spools]") {
    fstest::ScratchDir dir("path-validate-two-spools");

    Variant two;
    two.spools = 2;
    Built b2;
    loomora_project *p2 = nullptr;
    REQUIRE(open_project(two, dir.file("two-spools.loomora"), &b2, &p2) == 0);
    REQUIRE(p2 != nullptr);
    REQUIRE(b2.spools.size() == 2u);

    int32_t rc = -1;
    validate(p2, valid_request(b2), &rc);
    CHECK(rc == 0);

    check_refused(p2,
                  request_text(b2.ids.frame, b2.ids.layout, b2.ids.image,
                               spools_text({b2.spools[0], 999u}), "null"),
                  "spools", "no such spool in the project");
    loomora_project_close(p2);
}

TEST_CASE("a valid request returns 0, a spool shorter than max_length_m is accepted, the project is unchanged",
          "[path]") {
    fstest::ScratchDir dir("path-validate-valid");

    // The reference project: a valid request returns 0.
    Variant v;
    Built b;
    loomora_project *p = nullptr;
    REQUIRE(open_project(v, dir.file("valid.loomora"), &b, &p) == 0);
    REQUIRE(p != nullptr);
    int32_t rc = -1;
    validate(p, valid_request(b), &rc);
    CHECK(rc == 0);
    loomora_project_close(p);

    // A spool of 1000 mm (1 m) with max_length_m 300: accepted, the run caps at the spool's length.
    Variant shortspool;
    shortspool.spool_json = "{\"name\":\"Short 0.2 mm\",\"color\":\"#101010\",\"opacity\":0.6,\"diameter_mm\":0.2,"
                            "\"available_length_mm\":1000}";
    Built bs;
    loomora_project *q = nullptr;
    REQUIRE(open_project(shortspool, dir.file("short-spool.loomora"), &bs, &q) == 0);
    REQUIRE(q != nullptr);
    const std::string request = valid_request(bs);
    const int64_t kinds_before[4] = {loomora_project_count(q, LOOMORA_KIND_FRAME),
                                     loomora_project_count(q, LOOMORA_KIND_LAYOUT),
                                     loomora_project_count(q, LOOMORA_KIND_IMAGE),
                                     loomora_project_count(q, LOOMORA_KIND_SPOOL)};
    const int32_t light_before = loomora_project_is_light(q);

    int32_t first = -1;
    validate(q, request, &first);
    CHECK(first == 0);

    // A refusal and a second valid call on the same handle: the handle keeps its items and its answers.
    check_refused(q, request_text(bs.ids.frame, bs.ids.layout, bs.ids.image, spools_text(bs.spools), "999"),
                  "start_nail");
    int32_t second = -1;
    validate(q, request, &second);
    CHECK(second == 0);

    const int64_t kinds_after[4] = {loomora_project_count(q, LOOMORA_KIND_FRAME),
                                    loomora_project_count(q, LOOMORA_KIND_LAYOUT),
                                    loomora_project_count(q, LOOMORA_KIND_IMAGE),
                                    loomora_project_count(q, LOOMORA_KIND_SPOOL)};
    for (int i = 0; i < 4; ++i)
        CHECK(kinds_after[i] == kinds_before[i]);
    CHECK(loomora_project_is_light(q) == light_before);
    loomora_project_close(q);
}
