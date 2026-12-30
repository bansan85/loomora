// Benchmark of an anchored String (spec 014, research R11, SC-009): the time from
// loomora_path_job_create to the end of the first loomora_path_job_advance after which
// loomora_path_job_step_count is above 0, with at most 10,000 nails. It is not a test: the optional
// target loomora_bench_string_anchored builds it (core/tests/CMakeLists.txt, EXCLUDE_FROM_ALL), and
// ctest does not run it. Time it in Release only. Usage: loomora_bench_string_anchored (no
// argument).
//
// Two cases, each with a 2048 by 2048 target and a circular support of 400 mm
// (path_reference::frame_json). The project is built through the public C API, with the fixtures of
// tests/path/fixtures, and only the job is timed:
//   solid shapes with Edge: a black disk of 30 % of the side on white.
//   photograph with Density: a smooth gradient with a fine texture.
// Each case prints its time in milliseconds and the number of nails the job holds after that step.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../include/loomora.h"
#include "format/fs_test_util.hpp"
#include "path/fixtures/reference_project.hpp"

namespace {

typedef std::chrono::steady_clock Clock;

const std::uint32_t kSide = 2048; // the side of the image and the target, in pixels
const std::uint64_t kAvailableBytes = 1024ull * 1024ull * 1024ull; // the standard level fits
const double kSupportMm = 400.0; // the diameter of the circular support
const std::uint32_t kThumbSide = 64;
const unsigned kMaxNails = 10000;  // the maximum number of nails of the anchored rules
const unsigned kMinDistanceMm = 2; // the minimum distance of the rules, in mm
const char kName[] = "Bench anchored";

// The Edge object of the anchored rules: the Canny detector with the default thresholds.
const char kEdge[] =
    "\"edge\":{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150}";
// The Density object of the anchored rules: blue noise at 50 %.
const char kDensity[] = "\"density\":{\"method\":\"blue_noise\",\"percent\":50}";

// A black disk of 30 % of the side, centered, on white: RGBA8, top row first.
std::vector<std::uint8_t> solid_rgba() {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(kSide) * kSide * 4u, 255);
    const double half = kSide / 2.0;
    const double radius = 0.3 * kSide;
    for (std::uint32_t y = 0; y < kSide; ++y)
        for (std::uint32_t x = 0; x < kSide; ++x) {
            const double dx = x + 0.5 - half;
            const double dy = y + 0.5 - half;
            if (dx * dx + dy * dy < radius * radius) {
                const std::size_t i = (static_cast<std::size_t>(y) * kSide + x) * 4u;
                px[i] = 0;
                px[i + 1] = 0;
                px[i + 2] = 0;
            }
        }
    return px;
}

// A smooth gradient with a fine texture: RGBA8, top row first.
std::vector<std::uint8_t> photograph_rgba() {
    std::vector<std::uint8_t> px(static_cast<std::size_t>(kSide) * kSide * 4u, 255);
    for (std::uint32_t y = 0; y < kSide; ++y)
        for (std::uint32_t x = 0; x < kSide; ++x) {
            const std::size_t i = (static_cast<std::size_t>(y) * kSide + x) * 4u;
            const std::uint32_t texture = ((x * 7u) ^ (y * 13u)) & 31u;
            px[i] = static_cast<std::uint8_t>((x * 255u / kSide + texture) & 255u);
            px[i + 1] = static_cast<std::uint8_t>((y * 255u / kSide + texture) & 255u);
            px[i + 2] = static_cast<std::uint8_t>(((x + y) * 255u / (2u * kSide)) & 255u);
        }
    return px;
}

// image.json of the 2048 by 2048 image.
std::string image_json() {
    return "{\"name\":\"Bench\",\"color_mode\":\"color\",\"shape\":\"square\",\"width_px\":" +
           path_reference::uint_text(kSide) + ",\"height_px\":" + path_reference::uint_text(kSide) +
           "}";
}

// compute.json of the project: the String "Anchored bench" on the support and the image, which uses
// the anchored set 1 of the image. The set holds the image type `type`'s fill `fill` with its
// object `fill_object`, 10,000 nails at most.
std::string compute_text(const path_reference::Ids &ids, const std::string &type,
                         const std::string &fill, const std::string &fill_object) {
    const std::string image = path_reference::uint_text(ids.image);
    return "{\"version\":1,\"next_string_id\":2,\"next_anchored_id\":2,\"strings\":{\"1\":{"
           "\"name\":\"Anchored bench\",\"frame\":" +
           path_reference::uint_text(ids.frame) + ",\"image\":" + image +
           ",\"placement\":{\"zoom\":100,\"pan\":{\"x\":0,\"y\":0},"
           "\"crop\":{\"left\":0,\"top\":0,\"width\":1,\"height\":1}},"
           "\"spools\":[" +
           path_reference::uint_text(ids.spool) +
           "],\"anchored\":1,"
           "\"compute\":{\"mode\":\"photo\",\"algorithm\":\"greedy\",\"fill_pattern\":\"none\","
           "\"line_count\":3000,\"max_"
           "length_m\":300,"
           "\"error_threshold_pct\":0,\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":"
           "\"standard\","
           "\"engine\":\"auto\",\"strategy\":\"sequential\",\"start_nail\":null,"
           "\"result_name\":\"Anchored bench\"}}},"
           "\"anchored\":{\"1\":{\"image\":" +
           image + ",\"placement\":\"" + fill +
           "\",\"max_nails\":" + path_reference::uint_text(kMaxNails) +
           ",\"seed\":\"0123456789abcdef\",\"min_distance_mm\":" +
           path_reference::uint_text(kMinDistanceMm) +
           ","
           "\"nail_diameter_mm\":2," +
           fill_object +
           "}},"
           "\"images\":{\"" +
           image +
           "\":{\"adjustments\":{\"brightness\":0,\"contrast\":0,\"gamma\":1,\"blur\":0,"
           "\"threshold\":128,\"grayscale\":false,\"invert\":false,\"invert_mode\":\"auto\","
           "\"type\":\"" +
           type +
           "\",\"mode\":\"color\"},"
           "\"geometry\":{\"rotation\":0,\"flip_horizontal\":false,\"flip_vertical\":false}}}}";
}

// Builds the project of a case into `path`, saves it and opens it read-only into *project. Returns
// false on a failure.
bool build_project(const std::string &path, const std::string &type, const std::string &fill,
                   const std::string &fill_object, loomora_project **project) {
    *project = nullptr;
    loomora_editor *editor = nullptr;
    if (loomora_editor_create(path_reference::project_random(), kName, path_reference::kCreatedAt,
                              &editor) != 0)
        return false;
    path_reference::Ids ids;
    std::uint32_t set = 0;
    const std::string frame = path_reference::frame_json(kSupportMm);
    path_reference::Bytes source = path_reference::make_gradient_png(kSide, kSide);
    path_reference::Bytes thumb = path_reference::make_gradient_png(kThumbSide, kThumbSide);
    // The anchored set 1 of the image, which compute_text names (ADR 0048 point 1).
    const bool added =
        loomora_editor_add_frame(editor, frame.c_str(), &ids.frame) == 0 &&
        loomora_editor_add_image(editor, image_json().c_str(), &source[0], source.size(),
                                 &source[0], source.size(), &thumb[0], thumb.size(),
                                 &ids.image) == 0 &&
        loomora_editor_add_spool(editor, path_reference::spool_json().c_str(), &ids.spool) == 0 &&
        loomora_editor_add_anchored(editor, ids.image, "{\"name\":\"Bench set\"}", &set) == 0 &&
        set == 1;
    const bool built = added && path_reference::set_compute_text(
                                    editor, compute_text(ids, type, fill, fill_object)) == 0;
    const bool saved = built && path_reference::save_project(editor, path.c_str()) == 0;
    loomora_editor_close(editor);
    if (!saved)
        return false;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(path.c_str(), nullptr, nullptr, project, &report);
    loomora_report_free(report);
    return rc == 0 && *project != nullptr;
}

// The time of one job, in milliseconds: from loomora_path_job_create to the end of the first
// advance after which the job has a step. `nails` receives the nail count at that moment. Returns a
// negative value when the job fails or finishes before it has a step.
double time_to_first_step_ms(const loomora_project *project,
                             const std::vector<std::uint8_t> &target, int64_t *nails) {
    const std::string request = "{\"string\":1}";
    const Clock::time_point start = Clock::now();
    loomora_path_job *job = nullptr;
    if (loomora_path_job_create(project, request.c_str(), &target[0], kSide, kSide, kAvailableBytes,
                                &job) != 0)
        return -1.0;
    double ms = -1.0;
    for (;;) {
        if (loomora_path_job_advance(job, 1, nullptr, nullptr) != 0)
            break;
        const Clock::time_point end = Clock::now();
        if (loomora_path_job_step_count(job) > 0) {
            ms = std::chrono::duration<double, std::milli>(end - start).count();
            *nails = loomora_path_job_nail_count(job);
            break;
        }
        loomora_path_progress progress = loomora_path_progress();
        if (loomora_path_job_progress(job, &progress) != 0 || progress.phase >= 2u)
            break;
    }
    loomora_path_job_free(job);
    return ms;
}

// Builds one case, times it and prints the result. Returns false on a failure.
bool run_case(const std::string &path, const char *label, const std::string &type,
              const std::string &fill, const std::string &fill_object,
              const std::vector<std::uint8_t> &target) {
    loomora_project *project = nullptr;
    if (!build_project(path, type, fill, fill_object, &project)) {
        std::fprintf(stderr, "%s: the project cannot be built\n", label);
        return false;
    }
    int64_t nails = 0;
    const double ms = time_to_first_step_ms(project, target, &nails);
    loomora_project_close(project);
    if (ms < 0.0) {
        std::fprintf(stderr, "%s: the job has no step\n", label);
        return false;
    }
    std::printf("%s: %.1f ms, %lld nails\n", label, ms, static_cast<long long>(nails));
    return true;
}

} // namespace

int main() {
    fstest::ScratchDir dir("bench-string-anchored");
    const bool solid = run_case(dir.file("solid.loomora"), "solid shapes, Edge", "solid_shapes",
                                "edge", kEdge, solid_rgba());
    const bool photo = run_case(dir.file("photo.loomora"), "photograph, Density", "photograph",
                                "density", kDensity, photograph_rgba());
    return solid && photo ? 0 : 1;
}
