// Anchored String (spec 014, contracts/c-api.md sections 1 and 2, research R1 to R4, R11): the path
// job places the nails of an anchored String in its prepare phase, inside the frame outline and
// outside its exclusion zones, and the result stores them. Written test first, through the public C
// API. The vector run of an anchored String is tested through path::Job, which gives access to its
// vector input and its placed nails. Tagged [anchored].
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../include/loomora.h"
#include "../format/fs_test_util.hpp"
#include "c_api_project_reader_handle.hpp"
#include "fixtures/reference_project.hpp"
#include "path/check.hpp"
#include "path/job.hpp"
#include "placement/motif.hpp"
#include "placement/placement.hpp"

namespace {

const std::uint32_t kTargetSide = 512; // the target of the job, as the UI builds it
const std::uint64_t kAvailableBytes = 1024ull * 1024ull * 1024ull; // the standard level fits
const char kName[] = "Anchored path";                              // the result name
const char kCreated[] = "2026-12-22T10:00:00Z";
const double kOutlineRadiusMm = 250.0; // the circular frame of path_reference::frame_json
// A 2 mm nail (radius 1 mm) and a 0.2 mm string: a segment ends 1.1 mm from the center of its nail.
const double kNailReachMm = 1.1;

struct Nail {
    double x;
    double y;
};

struct Placement {
    std::vector<std::pair<std::uint64_t, std::uint64_t>> calls; // (done, total) of each callback
};

std::vector<std::uint8_t> disk_rgba() {
    return path_reference::disk_rgba(kTargetSide);
}

// A flat gray RGBA8 target: it has no edge, so the Edge placement finds no nail.
std::vector<std::uint8_t> flat_rgba() {
    return std::vector<std::uint8_t>(static_cast<std::size_t>(kTargetSide) * kTargetSide * 4u, 128);
}

// A solid black disk of radius 30 % of the side, centered, on a transparent background: every pixel
// outside the disk is RGBA8 (0, 0, 0, 0), so the border of the image is transparent and its center is
// solid black.
std::vector<std::uint8_t> transparent_border_rgba() {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(kTargetSide) * kTargetSide * 4u, 0);
    const double half = kTargetSide / 2.0;
    const double radius = 0.3 * kTargetSide;
    for (std::uint32_t y = 0; y < kTargetSide; ++y)
        for (std::uint32_t x = 0; x < kTargetSide; ++x) {
            const double dx = x + 0.5 - half;
            const double dy = y + 0.5 - half;
            if (dx * dx + dy * dy < radius * radius)
                px[(static_cast<std::size_t>(y) * kTargetSide + x) * 4u + 3u] = 255;
        }
    return px;
}

// Adds the items of an anchored String: a 500 mm support with no layout (the exclusive rule, spec
// 014 FR-007), the image and the spool.
int32_t add_anchored_items(loomora_editor *e, path_reference::Ids *ids) {
    int32_t rc = loomora_editor_add_frame(e, path_reference::frame_json().c_str(), &ids->frame);
    if (rc != 0)
        return rc;
    path_reference::Bytes image =
        path_reference::make_gradient_png(path_reference::kImageSide, path_reference::kImageSide);
    path_reference::Bytes thumb =
        path_reference::make_gradient_png(path_reference::kThumbSide, path_reference::kThumbSide);
    rc = loomora_editor_add_image(e, path_reference::image_json().c_str(), &image[0], image.size(),
                                  &image[0], image.size(), &thumb[0], thumb.size(), &ids->image);
    if (rc != 0)
        return rc;
    return loomora_editor_add_spool(e, path_reference::spool_json().c_str(), &ids->spool);
}

// Adds a second image of the support size to the editor, its id in *id.
int32_t add_other_image(loomora_editor *e, uint32_t *id) {
    const std::string json =
        "{\"name\":\"Other\",\"color_mode\":\"color\",\"shape\":\"square\","
        "\"width_px\":" +
        path_reference::uint_text(path_reference::kImageSide) +
        ",\"height_px\":" + path_reference::uint_text(path_reference::kImageSide) + "}";
    path_reference::Bytes image =
        path_reference::make_gradient_png(path_reference::kImageSide, path_reference::kImageSide);
    path_reference::Bytes thumb =
        path_reference::make_gradient_png(path_reference::kThumbSide, path_reference::kThumbSide);
    return loomora_editor_add_image(e, json.c_str(), &image[0], image.size(), &image[0],
                                    image.size(), &thumb[0], thumb.size(), id);
}

// Adds the anchored set items 1 .. count of the image `image` (ADR 0048 point 1): the sets that the
// rules of compute.json name. Set ids are allocated in order, so set k is the k-th item.
int32_t add_anchored_sets(loomora_editor *e, uint32_t image, unsigned count) {
    for (unsigned i = 1; i <= count; ++i) {
        const std::string json = "{\"name\":\"Set " + path_reference::uint_text(i) + "\"}";
        uint32_t set = 0;
        const int32_t rc = loomora_editor_add_anchored(e, image, json.c_str(), &set);
        if (rc != 0)
            return rc;
        REQUIRE(set == i);
    }
    return 0;
}

// An anchored set (anchored.<set> of compute.json) of the image `image`: the Edge rules,
// `max_nails` nails and `min_distance_mm` between them.
std::string edge_set_json(uint32_t image, unsigned max_nails, unsigned min_distance_mm) {
    return "{\"image\":" + path_reference::uint_text(image) +
           ",\"placement\":\"edge\",\"max_nails\":" + path_reference::uint_text(max_nails) +
           ",\"seed\":\"0123456789abcdef\",\"min_distance_mm\":" +
           path_reference::uint_text(min_distance_mm) +
           ",\"nail_diameter_mm\":2,\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,"
           "\"high_threshold\":150}}";
}

// compute.json of the anchored project: the String "Anchored" on the support and the image, with no
// fixed nail set and the anchored set `set_id`, the image of type solid shapes, the anchored sets
// `sets` (the members of the object anchored) and next_anchored_id `next_set`.
std::string compute_with_sets(const path_reference::Ids &ids, unsigned set_id,
                              const std::string &sets, unsigned next_set) {
    const std::string image = path_reference::uint_text(ids.image);
    return "{\"version\":1,\"next_string_id\":2,\"next_anchored_id\":" +
           path_reference::uint_text(next_set) +
           ",\"strings\":{\"1\":{\"name\":\"Anchored\","
           "\"frame\":" +
           path_reference::uint_text(ids.frame) + ",\"image\":" + image +
           ",\"placement\":{\"zoom\":100,\"pan\":{\"x\":0,\"y\":0},"
           "\"crop\":{\"left\":0,\"top\":0,\"width\":1,\"height\":1}},"
           "\"spools\":[" +
           path_reference::uint_text(ids.spool) +
           "],\"anchored\":" + path_reference::uint_text(set_id) +
           ",\"compute\":{\"mode\":\"photo\",\"algorithm\":\"greedy\",\"fill_pattern\":\"none\","
           "\"line_count\":10,\"max_"
           "length_m\":300,"
           "\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":"
           "\"standard\","
           "\"engine\":\"auto\",\"strategy\":\"sequential\",\"start_nail\":null,\"result_name\":"
           "\"Anchored path\"}}},"
           "\"anchored\":{" +
           sets +
           "},"
           "\"images\":{\"" +
           image +
           "\":{\"adjustments\":{\"brightness\":0,\"contrast\":0,\"gamma\":1,\"blur\":0,"
           "\"threshold\":128,\"grayscale\":false,\"invert\":false,\"invert_mode\":\"auto\","
           "\"type\":\"solid_shapes\","
           "\"mode\":\"color\"},\"geometry\":{\"rotation\":0,\"flip_horizontal\":false,\"flip_"
           "vertical\":false}}}}";
}

// compute.json of the anchored project with the one anchored set 1: Edge rules, `max_nails` nails
// and `min_distance_mm` between them. The String uses set 1.
std::string anchored_compute(const path_reference::Ids &ids, unsigned max_nails,
                             unsigned min_distance_mm) {
    return compute_with_sets(ids, 1,
                             "\"1\":" + edge_set_json(ids.image, max_nails, min_distance_mm), 2);
}

// compute.json with two anchored sets of the image: set 1 with 200 nails and set 2 with `max_nails`
// nails. The String uses set 2.
std::string two_sets_compute(const path_reference::Ids &ids, unsigned max_nails,
                             unsigned min_distance_mm) {
    const std::string sets = "\"1\":" + edge_set_json(ids.image, 200, min_distance_mm) +
                             ",\"2\":" + edge_set_json(ids.image, max_nails, min_distance_mm);
    return compute_with_sets(ids, 2, sets, 3);
}

// compute.json whose String names the anchored set 7, which the project does not hold (only set 1
// exists).
std::string missing_set_compute(const path_reference::Ids &ids, unsigned max_nails,
                                unsigned min_distance_mm) {
    return compute_with_sets(ids, 7,
                             "\"1\":" + edge_set_json(ids.image, max_nails, min_distance_mm), 2);
}

// Replaces the first `from` of `text` by `to`. The text must hold `from`.
std::string replace_text(std::string text, const std::string &from, const std::string &to) {
    const std::size_t at = text.find(from);
    REQUIRE(at != std::string::npos);
    text.replace(at, from.size(), to);
    return text;
}

// anchored_compute with the motif fill: the Edge object becomes a hatching motif with 5 mm steps.
std::string motif_compute(const path_reference::Ids &ids, unsigned max_nails,
                          unsigned min_distance_mm) {
    const std::string text = anchored_compute(ids, max_nails, min_distance_mm);
    const std::string placed =
        replace_text(text, "\"placement\":\"edge\"", "\"placement\":\"motif\"");
    return replace_text(
        placed, "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}",
        "\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":0,\"step_mm\":5}}");
}

// anchored_compute with the density fill on a photograph (a density fill is refused on solid
// shapes): the Edge object becomes a blue-noise density at 20 %.
std::string density_compute(const path_reference::Ids &ids, unsigned max_nails,
                            unsigned min_distance_mm) {
    const std::string text = anchored_compute(ids, max_nails, min_distance_mm);
    const std::string photograph =
        replace_text(text, "\"type\":\"solid_shapes\"", "\"type\":\"photograph\"");
    const std::string placed =
        replace_text(photograph, "\"placement\":\"edge\"", "\"placement\":\"density\"");
    return replace_text(
        placed, "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}",
        "\"density\":{\"method\":\"blue_noise\",\"percent\":20}");
}

// anchored_compute with the CPU engine, for a test that reads what only the CPU run does: "auto"
// takes the GPU of the machine when it has a usable one.
std::string cpu_compute(const path_reference::Ids &ids, unsigned max_nails,
                        unsigned min_distance_mm) {
    return replace_text(anchored_compute(ids, max_nails, min_distance_mm), "\"engine\":\"auto\"",
                        "\"engine\":\"cpu\"");
}

// The compute text of an anchored project, built from its items (anchored_compute or one of its fills).
using ComputeText = std::string (*)(const path_reference::Ids &, unsigned, unsigned);

// Builds the anchored project with the compute text `compute` and `set_count` anchored set items on
// its image, saves it to `path` and opens it read-only into *project. *ids holds its items.
bool open_anchored_with(const std::string &path, ComputeText compute, unsigned set_count,
                        unsigned max_nails, unsigned min_distance_mm, path_reference::Ids *ids,
                        loomora_project **project) {
    *project = nullptr;
    loomora_editor *editor = nullptr;
    if (loomora_editor_create(path_reference::project_random(), kName, path_reference::kCreatedAt,
                              &editor) != 0)
        return false;
    const bool added = add_anchored_items(editor, ids) == 0 &&
                       add_anchored_sets(editor, ids->image, set_count) == 0;
    const bool built = added && path_reference::set_compute_text(
                                    editor, compute(*ids, max_nails, min_distance_mm)) == 0;
    const bool saved = built && path_reference::save_project(editor, path.c_str()) == 0;
    loomora_editor_close(editor);
    if (!saved)
        return false;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, project, &report);
    loomora_report_free(report);
    return rc == 0 && *project != nullptr;
}

// Builds the anchored project, with the Edge fill or with the motif fill when `motif` is true, saves it to `path`
// and opens it read-only into *project. *ids holds its items.
bool open_anchored(const std::string &path, unsigned max_nails, unsigned min_distance_mm,
                   path_reference::Ids *ids, loomora_project **project, bool motif = false) {
    return open_anchored_with(path, motif ? motif_compute : anchored_compute, 1, max_nails,
                              min_distance_mm, ids, project);
}

// Creates a job of the String 1 on `target`, a square of kTargetSide pixels, with 1 GiB available.
int32_t create_job(const loomora_project *project, const std::vector<std::uint8_t> &target,
                   loomora_path_job **job) {
    const std::string request = "{\"string\":1}";
    return loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide,
                                   kAvailableBytes, job);
}

loomora_path_progress progress_of(const loomora_path_job *job) {
    loomora_path_progress p;
    std::memset(&p, 0, sizeof p);
    REQUIRE(loomora_path_job_progress(job, &p) == 0);
    return p;
}

// Advances the job until it is finished or stopped, with the callback `cb` (NULL: none).
void run_to_end(loomora_path_job *job, loomora_progress_fn cb = nullptr, void *user = nullptr) {
    for (int i = 0; i < 100000 && progress_of(job).phase < 2u; ++i)
        REQUIRE(loomora_path_job_advance(job, 100000, cb, user) == 0);
}

// The result object text, by the two-call size query (NUL-terminated buffer).
std::string result_text(const loomora_path_job *job) {
    const int64_t n = loomora_path_job_result_json(job, kName, kCreated, nullptr, 0, nullptr, 0);
    REQUIRE(n > 0);
    std::vector<char> buf(static_cast<std::size_t>(n) + 1u);
    REQUIRE(loomora_path_job_result_json(job, kName, kCreated, &buf[0], buf.size(), nullptr, 0) ==
            n);
    REQUIRE(buf[static_cast<std::size_t>(n)] == '\0');
    return std::string(&buf[0], static_cast<std::size_t>(n));
}

// The nails of the result: the member nails, in the element form of nails.json.
std::vector<Nail> result_nails(const loomora_path_job *job) {
    rapidjson::Document doc;
    doc.Parse(result_text(job).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.HasMember("nails"));
    REQUIRE(doc["nails"].IsArray());
    std::vector<Nail> nails;
    for (rapidjson::SizeType i = 0; i < doc["nails"].Size(); ++i) {
        const rapidjson::Value &n = doc["nails"][i];
        Nail nail = {n["x"].GetDouble(), n["y"].GetDouble()};
        nails.push_back(nail);
    }
    return nails;
}

// True when the center of `n` lies in one of the two 60 mm exclusion squares of
// path_reference::frame_json.
bool in_exclusion(const Nail &n) {
    const bool first = std::fabs(n.x + 110.0) < 30.0 && std::fabs(n.y - 60.0) < 30.0;
    const bool second = std::fabs(n.x - 110.0) < 30.0 && std::fabs(n.y + 60.0) < 30.0;
    return first || second;
}

// The distance from (x, y) to the nearest nail center.
double nearest_nail_mm(const std::vector<Nail> &nails, double x, double y) {
    double best = 1e300;
    for (std::size_t i = 0; i < nails.size(); ++i)
        best = std::min(best, std::hypot(nails[i].x - x, nails[i].y - y));
    return best;
}

// Records the (done, total) pairs of the placement callback.
int32_t record_placement(void *user, std::uint64_t done, std::uint64_t total) {
    static_cast<Placement *>(user)->calls.push_back(std::make_pair(done, total));
    return 0;
}

// Asks the job to stop at its first callback.
int32_t stop_at_once(void *, std::uint64_t, std::uint64_t) { return 1; }

} // namespace

TEST_CASE("anchored String: the job places at most max_nails nails, inside the frame outline and "
          "outside its exclusions",
          "[anchored]") {
    fstest::ScratchDir dir("anchored-cap");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("cap.loomora"), 120, 2, &ids, &project));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    REQUIRE(progress_of(job).phase == 2u);

    // The disk edge has room for all 120 nails, so the placement stops at the maximum.
    const std::vector<Nail> nails = result_nails(job);
    CHECK(nails.size() == 120u);
    CHECK(loomora_path_job_nail_count(job) == static_cast<int64_t>(nails.size()));
    for (std::size_t i = 0; i < nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(std::hypot(nails[i].x, nails[i].y) <= kOutlineRadiusMm + 1e-6);
        CHECK_FALSE(in_exclusion(nails[i]));
    }

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: the same inputs give the same nails", "[anchored]") {
    fstest::ScratchDir dir("anchored-same");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("same.loomora"), 120, 2, &ids, &project));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *first = nullptr;
    loomora_path_job *second = nullptr;
    REQUIRE(create_job(project, target, &first) == 0);
    REQUIRE(create_job(project, target, &second) == 0);
    run_to_end(first);
    run_to_end(second);

    // ADR 0034: the seed is stored, so two runs of the same inputs place the same nails.
    CHECK(result_text(first) == result_text(second));
    CHECK(loomora_path_job_step_count(first) == loomora_path_job_step_count(second));

    loomora_path_job_free(first);
    loomora_path_job_free(second);
    loomora_project_close(project);
}

TEST_CASE(
    "anchored String: a minimum distance that leaves no room places fewer nails than max_nails",
    "[anchored]") {
    // The disk edge is about 942 mm long: 60 mm between nails leaves room for about 15 of them, far
    // below 300.
    fstest::ScratchDir dir("anchored-room");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("room.loomora"), 300, 60, &ids, &project));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    REQUIRE(progress_of(job).phase == 2u);

    const std::vector<Nail> nails = result_nails(job);
    CHECK(nails.size() >= 2u);
    CHECK(nails.size() < 300u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: a target with no edge places fewer than 2 nails, and the job fails",
          "[anchored]") {
    // Fewer than 2 anchored nails: advance fails with LOOMORA_ERR_INVALID_ITEM during the placement
    // (research R3). The message ("string: image <name>: 0 anchored nails placed, at least 2 are
    // needed") has no accessor in the C API.
    fstest::ScratchDir dir("anchored-flat");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("flat.loomora"), 120, 2, &ids, &project));
    const std::vector<std::uint8_t> target = flat_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    CHECK(loomora_path_job_advance(job, 100000, nullptr, nullptr) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(loomora_path_job_nail_count(job) == 0);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: loomora_path_job_nail_count is 0 before the run, then the nails placed",
          "[anchored]") {
    fstest::ScratchDir dir("anchored-count");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("count.loomora"), 120, 2, &ids, &project));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    CHECK(loomora_path_job_nail_count(job) == 0);

    run_to_end(job);
    const std::vector<Nail> nails = result_nails(job);
    REQUIRE(nails.size() >= 2u);
    CHECK(loomora_path_job_nail_count(job) == static_cast<int64_t>(nails.size()));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: the progress callback reports the nails placed over max_nails",
          "[anchored]") {
    fstest::ScratchDir dir("anchored-progress");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("progress.loomora"), 120, 2, &ids, &project));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    Placement log;
    run_to_end(job, record_placement, &log);

    // The placement reports (placed, max_nails): the calls whose total is max_nails carry the count
    // placed.
    std::vector<std::pair<std::uint64_t, std::uint64_t>> placement;
    for (std::size_t i = 0; i < log.calls.size(); ++i)
        if (log.calls[i].second == 120u)
            placement.push_back(log.calls[i]);
    REQUIRE_FALSE(placement.empty());
    for (std::size_t i = 0; i < placement.size(); ++i) {
        INFO("call " << i);
        CHECK(placement[i].first <= placement[i].second);
    }
    CHECK(placement.back().first == static_cast<std::uint64_t>(result_nails(job).size()));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: a stop during the placement ends the job in phase 3 with no nail",
          "[anchored]") {
    fstest::ScratchDir dir("anchored-stop");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("stop.loomora"), 120, 2, &ids, &project));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);

    // A non-zero return of the callback during the placement stops the job (contracts/c-api.md
    // section 2).
    CHECK(loomora_path_job_advance(job, 100000, stop_at_once, nullptr) == LOOMORA_ERR_CANCELED);
    CHECK(progress_of(job).phase == 3u);
    CHECK(loomora_path_job_nail_count(job) == 0);
    CHECK(loomora_path_job_step_count(job) == 0);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: a start nail that is not null is refused", "[anchored]") {
    fstest::ScratchDir dir("anchored-start-nail");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("start-nail.loomora"), 120, 2, &ids, &project));
    const std::string request = "{\"string\":1,\"start_nail\":3}";
    char message[256];
    message[0] = '\0';
    CHECK(loomora_path_validate(project, request.c_str(), kAvailableBytes, message,
                                sizeof message) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(std::strncmp(message, "start_nail: ", 12) == 0);
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    CHECK(loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide,
                                  kAvailableBytes, &job) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(job == nullptr);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: the segments and the preview use the placed nails", "[anchored]") {
    fstest::ScratchDir dir("anchored-segments");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("segments.loomora"), 120, 2, &ids, &project));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    const std::vector<Nail> nails = result_nails(job);

    // Each end of a segment lies 1.1 mm from the center of a placed nail (the endpoints of the
    // string).
    const int64_t count = loomora_path_job_segments(job, nullptr, 0);
    REQUIRE(count > 0);
    std::vector<loomora_path_segment> segments(static_cast<std::size_t>(count));
    REQUIRE(loomora_path_job_segments(job, &segments[0], segments.size()) == count);
    for (std::size_t i = 0; i < segments.size(); ++i) {
        INFO("segment " << i);
        CHECK(nearest_nail_mm(nails, segments[i].ax, segments[i].ay) <= kNailReachMm + 0.01);
        CHECK(nearest_nail_mm(nails, segments[i].bx, segments[i].by) <= kNailReachMm + 0.01);
    }

    // The preview of the run: the size query gives 4 bytes per pixel of the square frame.
    uint32_t w = 0;
    uint32_t h = 0;
    const int64_t bytes = loomora_path_job_preview(job, 256, nullptr, 0, &w, &h);
    REQUIRE(bytes > 0);
    CHECK(bytes == static_cast<int64_t>(4u * w * h));
    CHECK(w == h);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: the result holds the String with its anchored rules and its nails, and "
          "no layout",
          "[anchored]") {
    fstest::ScratchDir dir("anchored-result");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("result.loomora"), 120, 2, &ids, &project));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);

    rapidjson::Document doc;
    doc.Parse(result_text(job).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc.HasMember("string"));
    CHECK(doc["string"]["id"].GetUint() == 1u);
    CHECK(std::string(doc["string"]["name"].GetString()) == "Anchored");
    REQUIRE(doc["string"].HasMember("anchored"));
    CHECK(doc["string"]["anchored"]["max_nails"].GetUint() == 120u);
    CHECK(std::string(doc["string"]["anchored"]["placement"].GetString()) == "edge");

    // The nails of the run are the member nails, and an anchored result names no layout.
    REQUIRE(doc.HasMember("nails"));
    REQUIRE(doc["nails"].IsArray());
    CHECK(static_cast<std::size_t>(doc["nails"].Size()) == result_nails(job).size());
    CHECK_FALSE(doc.HasMember("layout"));
    if (doc["nails"].Size() > 0) {
        const rapidjson::Value &first = doc["nails"][0];
        CHECK(first.HasMember("id"));
        CHECK(first.HasMember("diameter"));
        CHECK(first.HasMember("kind"));
    }

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: the second of two anchored sets of its image places with its own rules",
          "[anchored]") {
    fstest::ScratchDir dir("anchored-second-set");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored_with(dir.file("second-set.loomora"), two_sets_compute, 2, 40, 2, &ids,
                               &project));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    REQUIRE(progress_of(job).phase == 2u);

    // Set 2 caps the run at 40 nails. Set 1 would allow 200 on this disk.
    CHECK(result_nails(job).size() == 40u);
    rapidjson::Document doc;
    doc.Parse(result_text(job).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc["string"].HasMember("anchored"));
    CHECK(doc["string"]["anchored"]["max_nails"].GetUint() == 40u);
    CHECK_FALSE(doc["string"]["anchored"].HasMember("image"));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: a set that belongs to another image is refused", "[anchored]") {
    // The editor refuses a String whose set belongs to another image, so no job can name such a set.
    loomora_editor *editor = nullptr;
    REQUIRE(loomora_editor_create(path_reference::project_random(), kName,
                                  path_reference::kCreatedAt, &editor) == 0);
    path_reference::Ids ids;
    REQUIRE(add_anchored_items(editor, &ids) == 0);
    uint32_t other = 0;
    REQUIRE(add_other_image(editor, &other) == 0);
    REQUIRE(add_anchored_sets(editor, other, 1) == 0);
    const std::string compute =
        compute_with_sets(ids, 1, "\"1\":" + edge_set_json(other, 120, 2), 2);
    CHECK(path_reference::set_compute_text(editor, compute) == LOOMORA_ERR_INVALID_ITEM);
    loomora_editor_close(editor);
}

TEST_CASE("anchored String: a set that the project lacks is refused by the job", "[anchored]") {
    fstest::ScratchDir dir("anchored-missing-set");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored_with(dir.file("missing-set.loomora"), missing_set_compute, 1, 120, 2,
                               &ids, &project));
    const std::string request = "{\"string\":1}";
    char msg[256] = {0};
    CHECK(loomora_path_validate(project, request.c_str(), kAvailableBytes, msg, sizeof msg) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(std::string(msg) == "anchored: no anchored set 7 in the project");
    loomora_project_close(project);
}

TEST_CASE("anchored String: a transparent border counts as white, no nail on the border",
          "[anchored]") {
    fstest::ScratchDir dir("anchored-transparent");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("transparent.loomora"), 120, 2, &ids, &project));
    const std::vector<std::uint8_t> target = transparent_border_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    REQUIRE(progress_of(job).phase == 2u);

    // The image covers the frame: its border is the square of kOutlineRadiusMm around the center.
    // Over white the black disk is the only edge, so no nail lands on the transparent border.
    const std::vector<Nail> nails = result_nails(job);
    REQUIRE(nails.size() >= 2u);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(kOutlineRadiusMm - std::max(std::fabs(nails[i].x), std::fabs(nails[i].y)) > 1.0);
    }

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: a density fill places no nail on a transparent border and draws lines",
          "[anchored]") {
    // The disk of transparent_border_rgba covers 0.3 of the frame side, so its radius is 150 mm. The border is
    // the uncovered part of the target: it gives no nail (spec 007, data-model geometry.crop), so every nail lies
    // on the disk and the job draws lines from it.
    fstest::ScratchDir dir("anchored-density-transparent");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(
        open_anchored_with(dir.file("density.loomora"), density_compute, 1, 50, 2, &ids, &project));
    const std::vector<std::uint8_t> target = transparent_border_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    REQUIRE(progress_of(job).phase == 2u);
    CHECK(progress_of(job).lines > 0u);

    const double disk_radius_mm = 0.3 * 2.0 * kOutlineRadiusMm;
    const std::vector<Nail> nails = result_nails(job);
    REQUIRE(nails.size() >= 2u);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(std::hypot(nails[i].x, nails[i].y) <= disk_radius_mm + 1.0);
    }

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: a motif fill of solid shapes places nails inside the frame",
          "[anchored]") {
    fstest::ScratchDir dir("anchored-motif");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    // 200 nails: the pair table of the job (Job::estimate_bytes) must fit the 1 GiB budget of the test.
    REQUIRE(open_anchored(dir.file("motif.loomora"), 200, 2, &ids, &project, true));
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    REQUIRE(progress_of(job).phase == 2u);

    // The hatching lines cross the disk, so the motif places nails on its edge.
    const std::vector<Nail> nails = result_nails(job);
    CHECK(nails.size() > 0u);
    CHECK(loomora_path_job_nail_count(job) == static_cast<int64_t>(nails.size()));
    for (std::size_t i = 0; i < nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(std::hypot(nails[i].x, nails[i].y) <= kOutlineRadiusMm + 1e-6);
        CHECK_FALSE(in_exclusion(nails[i]));
    }

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: max_nails of 100000 fits the budget and places nails", "[anchored]") {
    // The cap of the contract is 100,000 nails. Validate and create check the memory of the frame and the
    // canvas only, and the run charges its tables and heaps against the budget as it places lines, so the
    // cap alone must not refuse the job. The disk edge is about 942 mm long, so at most about 470 nails fit
    // at 2 mm between centers, far below the cap.
    fstest::ScratchDir dir("anchored-cap-max");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("cap-max.loomora"), 100000, 2, &ids, &project));
    const std::string request = "{\"string\":1}";
    char message[256];
    message[0] = '\0';
    CHECK(loomora_path_validate(project, request.c_str(), kAvailableBytes, message, sizeof message) == 0);
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    REQUIRE(progress_of(job).phase == 2u);

    // A run needs at least 2 anchored nails (place_anchored), and the placement never exceeds the cap.
    const std::vector<Nail> nails = result_nails(job);
    CHECK(nails.size() >= 2u);
    CHECK(nails.size() <= 100000u);
    CHECK(loomora_path_job_nail_count(job) == static_cast<int64_t>(nails.size()));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE(
    "anchored String: a cap of 100,000 nails at 60 mm fits the budget and places at most the bound",
    "[anchored]") {
    // The frame is a 500 mm square (frame_json): at 60 mm between centers at most 98 nails fit, which
    // is the bound of Job::placeable_nails (97.85 rounded up). The placement stops at that bound, so
    // the run holds at most 98 nails, whatever the cap.
    fstest::ScratchDir dir("anchored-cap-sparse");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("cap-sparse.loomora"), 100000, 60, &ids, &project));
    const std::string request = "{\"string\":1}";
    char message[256];
    message[0] = '\0';
    CHECK(loomora_path_validate(project, request.c_str(), kAvailableBytes, message,
                                sizeof message) == 0);
    const std::vector<std::uint8_t> target = disk_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    REQUIRE(progress_of(job).phase == 2u);

    const std::vector<Nail> nails = result_nails(job);
    CHECK(nails.size() >= 2u);
    CHECK(nails.size() <= 98u);
    CHECK(loomora_path_job_nail_count(job) == static_cast<int64_t>(nails.size()));

    loomora_path_job_free(job);
    loomora_project_close(project);
}

namespace {

// The least available_bytes that loomora_path_validate accepts for `request`, by bisection. `high` must be
// accepted. Validate accepts a larger budget whenever it accepts a smaller one, so the search is exact.
uint64_t least_accepted_budget(const loomora_project *project, const std::string &request, uint64_t high) {
    char msg[256];
    msg[0] = '\0';
    REQUIRE(loomora_path_validate(project, request.c_str(), high, msg, sizeof msg) == 0);
    uint64_t refused = 0; // no canvas fits 0 bytes
    while (high - refused > 1) {
        const uint64_t middle = refused + (high - refused) / 2;
        if (loomora_path_validate(project, request.c_str(), middle, msg, sizeof msg) == 0)
            high = middle;
        else
            refused = middle;
    }
    return high;
}

// Creates the job of the String 1 on `available` bytes and advances it to its end. Returns 0 when the run ends,
// else the code that advance returned, which must be LOOMORA_ERR_NO_MEMORY. The job is left in *job.
int32_t run_on_budget(const loomora_project *project, const std::vector<std::uint8_t> &target, uint64_t available,
                      loomora_path_job **job) {
    const std::string request = "{\"string\":1}";
    REQUIRE(loomora_path_job_create(project, request.c_str(), &target[0], kTargetSide, kTargetSide, available,
                                    job) == 0);
    for (int i = 0; i < 100000 && progress_of(*job).phase < 2u; ++i) {
        const int32_t rc = loomora_path_job_advance(*job, 100000, nullptr, nullptr);
        if (rc != 0) {
            REQUIRE(rc == LOOMORA_ERR_NO_MEMORY);
            return rc;
        }
    }
    return 0;
}

// True when the run ends on `available` bytes.
bool run_ends_on(const loomora_project *project, const std::vector<std::uint8_t> &target, uint64_t available) {
    loomora_path_job *job = nullptr;
    const bool ends = run_on_budget(project, target, available, &job) == 0;
    loomora_path_job_free(job);
    return ends;
}

} // namespace

TEST_CASE("anchored String: a budget that holds the canvas but not the run's heaps stops the job with no line",
          "[anchored]") {
    fstest::ScratchDir dir("anchored-budget");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    // The candidate heaps belong to the CPU engine.
    REQUIRE(open_anchored_with(dir.file("budget.loomora"), cpu_compute, 1, 120, 2, &ids, &project));
    const std::string request = "{\"string\":1}";
    const std::vector<std::uint8_t> target = disk_rgba();
    const uint64_t one_mib = 1024ull * 1024ull;

    // The least budget that validate and create accept holds the canvas of the lowest level only. The run
    // needs more than that: its table and its candidate heaps are charged on top of the canvas.
    const uint64_t least = least_accepted_budget(project, request, kAvailableBytes);
    REQUIRE(least < kAvailableBytes);
    CHECK_FALSE(run_ends_on(project, target, least));
    REQUIRE(run_ends_on(project, target, least + one_mib));

    // The least budget the run ends on, between the two above: bisection on the budget, with the run's
    // charges growing with the budget only through the admissible heaps and the table.
    uint64_t refused = least;
    uint64_t accepted = least + one_mib;
    while (accepted - refused > 1) {
        const uint64_t middle = refused + (accepted - refused) / 2;
        if (run_ends_on(project, target, middle))
            accepted = middle;
        else
            refused = middle;
    }

    // One byte less than the least budget that ends the run: create accepts it, and advance stops at the
    // step that does not fit, before any line is drawn.
    loomora_path_job *job = nullptr;
    REQUIRE(run_on_budget(project, target, accepted - 1, &job) == LOOMORA_ERR_NO_MEMORY);
    const loomora_path_progress p = progress_of(job);
    CHECK(p.phase == 3u);
    CHECK(p.stop_reason == 0u);
    CHECK(p.lines == 0u);
    CHECK(p.level == 2u);
    CHECK(loomora_path_job_step_count(job) == 0);

    // The refusal names the step: the candidate heap of a nail, which the job reports through the result.
    char message[512];
    message[0] = '\0';
    CHECK(loomora_path_job_result_json(job, kName, kCreated, nullptr, 0, message, sizeof message) ==
          LOOMORA_ERR_INVALID_ITEM);
    CHECK(std::string(message).find("candidate heap") != std::string::npos);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

// ---- The fill of an anchored motif in the vector run (spec 010, ADR 0043) ----

namespace {

// A black square of 312 pixels centered on a white RGBA8 target. Its half side is about 152.3 mm, so
// each corner lies 2.3 mm from the nearest end of a hatching line at a 5 mm step: no corner is
// dropped for the minimum distance of 2 mm.
std::vector<std::uint8_t> square_rgba() {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(kTargetSide) * kTargetSide * 4u, 255);
    for (std::uint32_t y = 100; y < 412; ++y)
        for (std::uint32_t x = 100; x < 412; ++x) {
            const std::size_t at = (static_cast<std::size_t>(y) * kTargetSide + x) * 4u;
            px[at] = 0;
            px[at + 1] = 0;
            px[at + 2] = 0;
        }
    return px;
}

// The compute text of a vector String: `base` with the mode vector and the String's fill `fill`, a
// member text such as "\"fill_pattern\":\"hatching\"". The motif of the set is the one of
// `base`. The line limit lets the whole pattern be drawn.
std::string vector_compute(const std::string &base, const std::string &fill) {
    const std::string vector = replace_text(base, "\"mode\":\"photo\"", "\"mode\":\"vector\"");
    const std::string unlimited =
        replace_text(vector, "\"line_count\":10,", "\"line_count\":10000,");
    return replace_text(unlimited, "\"fill_pattern\":\"none\"", fill);
}

// A vector String with the fill hatching, on the set of the hatching motif (5 mm steps).
std::string vector_hatching_compute(const path_reference::Ids &ids, unsigned max_nails,
                                    unsigned min_distance_mm) {
    return vector_compute(motif_compute(ids, max_nails, min_distance_mm),
                          "\"fill_pattern\":\"hatching\"");
}

// A vector String with the fill eulerian_path, on a set with the eulerian_path motif.
std::string vector_eulerian_compute(const path_reference::Ids &ids, unsigned max_nails,
                                    unsigned min_distance_mm) {
    const std::string motif =
        replace_text(motif_compute(ids, max_nails, min_distance_mm),
                     "\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":0,\"step_mm\":5}",
                     "\"pattern\":\"eulerian_path\"");
    return vector_compute(motif, "\"fill_pattern\":\"eulerian_path\"");
}

// Creates the job of the String 1, a vector String, on `target`, with 1 GiB available. The job is
// created by path::Job::create, which gives access to its vector input and its placed nails. The
// request takes the members of the String first, as the C API does.
std::unique_ptr<loomora::path::Job> vector_job_of(const loomora_project *project,
                                                  const std::vector<std::uint8_t> &target) {
    char msg[512];
    std::memset(msg, 0, sizeof msg);
    const std::string string_request = "{\"string\":1}";
    std::string request;
    REQUIRE(loomora::path::resolve_string(*project->reader, string_request.c_str(),
                                          string_request.size(), &request, msg, sizeof msg) == 0);
    std::unique_ptr<loomora::path::Job> job;
    REQUIRE(loomora::path::Job::create(*project->reader, request.c_str(), request.size(),
                                       &target[0], kTargetSide, kTargetSide, kAvailableBytes, &job,
                                       msg, sizeof msg, nullptr) == 0);
    return job;
}

// Advances the vector job until it is finished or stopped. Every advance call must succeed.
void run_vector_job(loomora::path::Job &job) {
    const std::uint32_t finished = static_cast<std::uint32_t>(loomora::path::kJobFinished);
    const std::uint32_t stopped = static_cast<std::uint32_t>(loomora::path::kJobStopped);
    for (int call = 0; call < 100000; ++call) {
        const std::uint32_t phase = job.progress().phase;
        if (phase == finished || phase == stopped)
            return;
        REQUIRE(job.advance(1000, nullptr, nullptr) == 0);
    }
    FAIL("the vector job of the anchored String did not end");
}

} // namespace

TEST_CASE("test_anchored_motif_feeds_vector_run", "[anchored]") {
    fstest::ScratchDir dir("anchored-vector-motif");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored_with(dir.file("vector-motif.loomora"), vector_hatching_compute, 1, 200, 2,
                               &ids, &project));
    std::unique_ptr<loomora::path::Job> job = vector_job_of(project, disk_rgba());

    // The vector input holds the hatching motif of the anchored set, with its 5 mm step.
    CHECK(job->vector_input().has_motif);
    CHECK(job->vector_input().motif.pattern == loomora::placement::MotifPattern::kHatching);
    CHECK(job->vector_input().motif.hatching.step_um == 5000);

    // The run draws the hatching: the route is not empty and no error is reported.
    run_vector_job(*job);
    CHECK(job->placement_failure().empty());
    CHECK(job->step_count() > 0u);
    job.reset();
    loomora_project_close(project);
}

TEST_CASE("test_anchored_corner_nail_takes_no_part_in_hatching", "[anchored]") {
    fstest::ScratchDir dir("anchored-vector-corner");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored_with(dir.file("vector-corner.loomora"), vector_hatching_compute, 1, 200,
                               2, &ids, &project));
    std::unique_ptr<loomora::path::Job> job = vector_job_of(project, square_rgba());
    run_vector_job(*job);
    REQUIRE(job->placement_failure().empty());

    // The four sharp corners of the square are corner nails (kind boundary or exclusion boundary).
    std::vector<std::uint32_t> corners;
    const std::vector<loomora::path::JobNail> &nails = job->placed_nails();
    for (std::size_t i = 0; i < nails.size(); ++i)
        if (nails[i].kind != loomora::placement::kKindInterior)
            corners.push_back(nails[i].id);
    CHECK(corners.size() == 4u);

    // A corner nail is an end of its two outline strings only, so two pattern strings touch it. A
    // hatching pair on it would add a third. The strings are the steps: the step with nail `to` of
    // kind `kind` is the string from the previous nail (the start nail 0 for the first step).
    const std::uint64_t count = job->step_count();
    std::vector<loomora::path::JobStep> steps(static_cast<std::size_t>(count));
    if (count > 0u)
        REQUIRE(job->read_steps(0, static_cast<std::size_t>(count), &steps[0]) ==
                static_cast<std::size_t>(count));
    for (std::size_t c = 0; c < corners.size(); ++c) {
        std::size_t touching = 0;
        std::uint32_t from = 0;
        for (std::size_t i = 0; i < steps.size(); ++i) {
            if (steps[i].kind == 0u && (steps[i].nail == corners[c] || from == corners[c]))
                ++touching;
            from = steps[i].nail;
        }
        INFO("corner nail " << corners[c]);
        CHECK(touching == 2u);
    }
    job.reset();
    loomora_project_close(project);
}

TEST_CASE("test_anchored_eulerian_places_outline_nails", "[anchored]") {
    fstest::ScratchDir dir("anchored-vector-eulerian");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored_with(dir.file("vector-eulerian.loomora"), vector_eulerian_compute, 1, 200,
                               2, &ids, &project));
    std::unique_ptr<loomora::path::Job> job = vector_job_of(project, disk_rgba());
    CHECK(job->vector_input().motif.pattern == loomora::placement::MotifPattern::kEulerianPath);
    run_vector_job(*job);
    CHECK(job->placement_failure().empty());

    // The Eulerian path places the outline nails of the disk: an outline is at least 3 nails, and
    // none of them is an interior nail.
    const std::vector<loomora::path::JobNail> &nails = job->placed_nails();
    CHECK(nails.size() >= 3u);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        INFO("nail " << nails[i].id);
        CHECK(nails[i].kind == loomora::placement::kKindBoundary);
    }
    CHECK(job->step_count() > 0u);
    job.reset();
    loomora_project_close(project);
}

// ---- The vector fill of an anchored String is the pattern of its set (owner rule) ----

namespace {

// A vector String with the fill polygonal_patterns, on the set of the hatching motif.
std::string vector_polygonal_compute(const path_reference::Ids &ids, unsigned max_nails,
                                     unsigned min_distance_mm) {
    return vector_compute(motif_compute(ids, max_nails, min_distance_mm),
                          "\"fill_pattern\":\"polygonal_patterns\"");
}

// A vector String with the fill hatching, on the Edge set, which has no motif.
std::string vector_edge_compute(const path_reference::Ids &ids, unsigned max_nails,
                                unsigned min_distance_mm) {
    return vector_compute(anchored_compute(ids, max_nails, min_distance_mm),
                          "\"fill_pattern\":\"hatching\"");
}

// Validates the request {"string":1} of the project. The refusal is written to msg.
int32_t validate_string(const loomora_project *project, char *msg, std::size_t cap) {
    const std::string request = "{\"string\":1}";
    return loomora_path_validate(project, request.c_str(), kAvailableBytes, msg, cap);
}

// vector_hatching_compute with a polygonal_patterns object beside the chosen hatching object. The
// String fills with hatching, so the polygonal object is one of another pattern.
std::string vector_hatching_with_polygonal_compute(const path_reference::Ids &ids,
                                                   unsigned max_nails, unsigned min_distance_mm) {
    return replace_text(
        vector_hatching_compute(ids, max_nails, min_distance_mm), "\"fill_pattern\":\"hatching\"",
        "\"fill_pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5},"
        "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":10}");
}

} // namespace

TEST_CASE("test_anchored_string_ignores_unchosen_pattern_object_when_stale", "[anchored][vector]") {
    fstest::ScratchDir dir("anchored-unchosen-object");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored_with(dir.file("unchosen-object.loomora"),
                               vector_hatching_with_polygonal_compute, 1, 200, 2, &ids, &project));

    // The stored compute holds the chosen hatching object and a polygonal_patterns object that
    // hatching does not use. The request {"string":1} is not refused: the copy of the compute
    // leaves the unchosen object out.
    char msg[1024];
    std::memset(msg, 0, sizeof msg);
    CHECK(validate_string(project, msg, sizeof msg) == 0);
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, disk_rgba(), &job) == 0);
    REQUIRE(job != nullptr);
    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("test_anchored_string_vector_fill_from_set", "[anchored][vector]") {
    fstest::ScratchDir dir("anchored-vector-from-set");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored_with(dir.file("vector-from-set.loomora"), vector_hatching_compute, 1, 200,
                               2, &ids, &project));

    // The set holds a hatching motif and the String fills with hatching: the vector run is accepted.
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, disk_rgba(), &job) == 0);
    REQUIRE(job != nullptr);
    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("test_anchored_string_vector_fill_must_match_set", "[anchored][vector]") {
    fstest::ScratchDir dir("anchored-vector-must-match");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored_with(dir.file("vector-must-match.loomora"), vector_polygonal_compute, 1,
                               200, 2, &ids, &project));

    // The String fills with polygonal_patterns, the set has a hatching motif: both the validation and the job refuse.
    char msg[1024];
    std::memset(msg, 0, sizeof msg);
    CHECK(validate_string(project, msg, sizeof msg) == LOOMORA_ERR_INVALID_ITEM);
    const std::string text(msg);
    CHECK(text.find("\"code\":\"motif_of_other_pattern\"") != std::string::npos);
    CHECK(text.find("the String 1 fills with polygonal_patterns") != std::string::npos);
    CHECK(text.find("its anchored nail set has the motif hatching") != std::string::npos);
    loomora_path_job *job = nullptr;
    CHECK(create_job(project, disk_rgba(), &job) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(job == nullptr);
    loomora_project_close(project);
}

TEST_CASE("test_anchored_string_without_motif_refuses_vector_fill", "[anchored][vector]") {
    fstest::ScratchDir dir("anchored-vector-no-motif");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored_with(dir.file("vector-no-motif.loomora"), vector_edge_compute, 1, 200, 2,
                               &ids, &project));

    // The set is an Edge set, with no motif: a vector fill is refused explicitly, and no job is made.
    char msg[1024];
    std::memset(msg, 0, sizeof msg);
    CHECK(validate_string(project, msg, sizeof msg) == LOOMORA_ERR_INVALID_ITEM);
    const std::string text(msg);
    CHECK(text.find("\"code\":\"pattern_not_vector\"") != std::string::npos);
    CHECK(text.find("the String 1 has an anchored nail set with no motif") != std::string::npos);
    loomora_path_job *job = nullptr;
    CHECK(create_job(project, disk_rgba(), &job) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(job == nullptr);
    loomora_project_close(project);
}

TEST_CASE("test_anchored_string_without_motif_runs_as_photograph", "[anchored]") {
    fstest::ScratchDir dir("anchored-photo-no-motif");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("photo-no-motif.loomora"), 200, 2, &ids, &project));

    // The Edge set gives no vector fill, and its String has fill none: it runs as a photograph.
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, disk_rgba(), &job) == 0);
    REQUIRE(job != nullptr);
    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("anchored String: a corner nail of a motif is written with corner true", "[anchored]") {
    // The square has four sharp corners, and the motif run keeps them as corner nails (ADR 0043).
    fstest::ScratchDir dir("anchored-motif-corner");
    path_reference::Ids ids;
    loomora_project *project = nullptr;
    REQUIRE(open_anchored(dir.file("motif-corner.loomora"), 200, 2, &ids, &project, true));
    const std::vector<std::uint8_t> target = square_rgba();
    loomora_path_job *job = nullptr;
    REQUIRE(create_job(project, target, &job) == 0);
    run_to_end(job);
    REQUIRE(progress_of(job).phase == 2u);

    rapidjson::Document doc;
    doc.Parse(result_text(job).c_str());
    REQUIRE(doc.IsObject());
    REQUIRE(doc["nails"].IsArray());
    std::size_t corners = 0;
    for (rapidjson::SizeType i = 0; i < doc["nails"].Size(); ++i) {
        const rapidjson::Value &nail = doc["nails"][i];
        if (nail.HasMember("corner") && nail["corner"].GetBool())
            ++corners;
    }
    CHECK(corners > 0u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}
