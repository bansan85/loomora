// Benchmark of the path computation (spec 006, T078): the greedy run of the reference project (fixtures/reference_project.hpp)
// with 250 nails, 3000 lines, standard resolution, timed with std::chrono (steady_clock, wall time).
//
// Not registered with ctest (EXCLUDE_FROM_ALL target). Build and run by hand:
//   cmake --build <dir> --target loomora_bench_path
//   loomora_bench_path [project-path]
//   loomora_bench_path vector [project-path]
// The mode vector (spec 010, T096 and T098) measures SC-004 and SC-005 on the same reference layout of 250 nails: every
// pattern that adds nails (hatching, triangulation, polygonal patterns, both pairings) is run to its end on a contour
// layout and must finish within 2 minutes. The Eulerian path is not timed: it draws the sides between nails that lie on the
// outline of the shape, and the nails of the reference ring cannot lie on the outline traced from a pixel image
// (SC-004), then Stop is requested from the progress callback at the 20th string and the time from the request to the
// return of loomora_path_job_advance must be under 1 second (SC-005). The image is a black disk of 252 px on white in
// the 512 px target. The exit status is 1 when a bound is exceeded or a run fails.
// The error threshold is 0, so that the line limit ends the run (as in the determinism tests). The run stops at a
// budget of 600 s of wall time, checked after each chunk of 50 lines: the lines reached at the budget are printed.
// The project is written to project-path (default: bench-path.loomora in the current directory) and removed at the end.
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_path.h"
#include "fixtures/reference_project.hpp"

namespace {

namespace fx = path_reference;
typedef std::chrono::steady_clock clock_type;

const std::uint32_t kLines = 3000;
const std::uint32_t kChunk = 50;
const double kBudgetSeconds = 600.0;
const std::uint32_t kSide = 512;                                  // the size of the reference image
const std::uint64_t kAvailableBytes = 512ull * 1024ull * 1024ull; // the standard canvas fits (D9)

// The request of data-model.md (request table): standard resolution, the line limit as the only stop.
std::string request_json(const fx::Ids &ids) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) + "]," +
           "\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\",\"engine\":\"auto\"," +
           // The length cap is removed (100000 m, the largest accepted): the search ends by itself, SC-001 counts its end.
           "\"line_count\":" + fx::uint_text(kLines) + ",\"max_length_m\":100000,\"error_threshold_pct\":0," +
           "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\"," +
           "\"start_nail\":null}";
}

// A grey gradient of kSide x kSide opaque RGBA8 pixels: the target of the job.
std::vector<std::uint8_t> target_pixels() {
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(kSide) * kSide * 4);
    for (std::uint32_t y = 0; y < kSide; ++y) {
        for (std::uint32_t x = 0; x < kSide; ++x) {
            const std::uint8_t v = static_cast<std::uint8_t>((x + y) * 255 / (2 * (kSide - 1)));
            std::uint8_t *p = &rgba[(static_cast<std::size_t>(y) * kSide + x) * 4];
            p[0] = v;
            p[1] = v;
            p[2] = v;
            p[3] = 255;
        }
    }
    return rgba;
}

double seconds_since(clock_type::time_point start) {
    return std::chrono::duration<double>(clock_type::now() - start).count();
}

// ---- the vector mode (SC-004 and SC-005) ----

const double kVectorBudgetSeconds = 120.0; // SC-004
const double kStopBudgetSeconds = 1.0;     // SC-005
const std::uint64_t kStopAtString = 20;

// The target of a vector run: a black disk of 252 px on white, as RGBA8.
std::vector<std::uint8_t> disk_pixels() {
    std::vector<std::uint8_t> rgba(static_cast<std::size_t>(kSide) * kSide * 4, 255);
    const double centre = (kSide - 1) / 2.0;
    for (std::uint32_t y = 0; y < kSide; ++y) {
        for (std::uint32_t x = 0; x < kSide; ++x) {
            const double dx = x - centre, dy = y - centre;
            if (dx * dx + dy * dy <= 252.0 * 252.0) {
                std::uint8_t *p = &rgba[(static_cast<std::size_t>(y) * kSide + x) * 4];
                p[0] = p[1] = p[2] = 0;
            }
        }
    }
    return rgba;
}

std::string vector_request_json(const fx::Ids &ids, const std::string &pattern, const std::string &members) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) + "]," +
           "\"mode\":\"vector\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\",\"engine\":\"cpu\"," +
           "\"fill_pattern\":\"" + pattern + "\"," + members +
           "\"line_count\":100000,\"max_length_m\":100000,\"error_threshold_pct\":0,"
           "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\",\"start_nail\":null}";
}

// The time of the request of Stop: set by the callback of the run, read after loomora_path_job_advance returns.
struct StopProbe {
    std::uint64_t at;
    bool requested;
    clock_type::time_point when;
    StopProbe() : at(0), requested(false) {}
};

int32_t stop_callback(void *user, std::uint64_t done, std::uint64_t) {
    StopProbe *probe = static_cast<StopProbe *>(user);
    if (done >= probe->at && !probe->requested) {
        probe->requested = true;
        probe->when = clock_type::now();
        return 1;
    }
    return probe->requested ? 1 : 0;
}

struct Pattern {
    const char *name;
    const char *token;
    const char *members;
};

int bench_vector(const std::string &path) {
    const Pattern patterns[] = {
        {"hatching 45 deg, 5 mm", "hatching", "\"hatching\":{\"angle_deg\":45,\"step_mm\":5},"},
        {"triangulation 10 mm, greedy_local", "triangulation",
         "\"triangulation\":{\"spacing_mm\":10},\"pairing\":\"greedy_local\","},
        {"triangulation 10 mm, exact", "triangulation", "\"triangulation\":{\"spacing_mm\":10},\"pairing\":\"exact\","},
        {"polygonal squares 10 mm, greedy_local", "polygonal_patterns",
         "\"polygonal_patterns\":{\"shape\":\"squares\",\"cell_size_mm\":10},\"pairing\":\"greedy_local\","},
        {"polygonal honeycomb 10 mm, exact", "polygonal_patterns",
         "\"polygonal_patterns\":{\"shape\":\"honeycomb\",\"cell_size_mm\":10},\"pairing\":\"exact\","},
    };

    loomora_editor *editor = nullptr;
    fx::Ids ids;
    if (fx::build_reference_project(&editor, fx::kReferenceNailCount, &ids) != 0 || editor == nullptr) {
        std::fprintf(stderr, "bench_path vector: the reference project could not be built\n");
        return 1;
    }
    // A String on a solid shape image needs an anchored set (ADR 0048), which the reference project
    // lacks.
    std::uint32_t set = 0;
    if (loomora_editor_add_anchored(editor, ids.image, "{\"name\":\"Edge\"}", &set) != 0) {
        std::fprintf(stderr, "bench_path vector: the anchored set could not be added\n");
        loomora_editor_close(editor);
        return 1;
    }
    // The compute.json of the reference project says photograph: it becomes solid shapes.
    std::string compute = fx::compute_json(ids);
    const std::string photograph = "\"type\":\"photograph\"";
    compute.replace(compute.find(photograph), photograph.size(), "\"type\":\"solid_shapes\"");
    // The saved counter of the set added above.
    compute.insert(1, "\"next_anchored_id\":2,");
    if (fx::set_compute_text(editor, compute) != 0 || fx::save_project(editor, path.c_str()) != 0) {
        std::fprintf(stderr, "bench_path vector: the project could not be written to %s\n", path.c_str());
        loomora_editor_close(editor);
        return 1;
    }
    loomora_editor_close(editor);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    const int32_t opened = loomora_project_open_path(path.c_str(), nullptr, nullptr, &project, &report);
    loomora_report_free(report);
    if (opened != 0 || project == nullptr) {
        std::fprintf(stderr, "bench_path vector: the project could not be opened\n");
        return 1;
    }

    const std::vector<std::uint8_t> target = disk_pixels();
    int failures = 0;
    std::printf("vector path benchmark: reference project, %u nails (contour layout), %u x %u target\n",
                static_cast<unsigned>(fx::kReferenceNailCount), static_cast<unsigned>(kSide), static_cast<unsigned>(kSide));
    std::printf("SC-004: each pattern runs to its end within %.0f s\n", kVectorBudgetSeconds);
    for (std::size_t k = 0; k < sizeof patterns / sizeof patterns[0]; ++k) {
        const std::string json = vector_request_json(ids, patterns[k].token, patterns[k].members);
        const clock_type::time_point start = clock_type::now();
        loomora_path_job *job = nullptr;
        const int32_t created = loomora_path_job_create(project, json.c_str(), target.data(), kSide, kSide,
                                                        kAvailableBytes, &job);
        if (created != 0 || job == nullptr) {
            std::printf("  FAIL %-40s the job could not be created (code %d)\n", patterns[k].name, static_cast<int>(created));
            ++failures;
            continue;
        }
        loomora_path_progress progress = loomora_path_progress();
        while (loomora_path_job_advance(job, 1000, nullptr, nullptr) == 0 && loomora_path_job_progress(job, &progress) == 0 &&
               progress.phase < 2 && seconds_since(start) <= kVectorBudgetSeconds * 2) {
        }
        const double seconds = seconds_since(start);
        const bool ok = progress.phase >= 2 && progress.stop_reason == 6 && seconds <= kVectorBudgetSeconds;
        std::printf("  %s %-40s %8.3f s, %llu strings, stop reason %u\n", ok ? "PASS" : "FAIL", patterns[k].name, seconds,
                    static_cast<unsigned long long>(progress.lines), static_cast<unsigned>(progress.stop_reason));
        failures += ok ? 0 : 1;
        loomora_path_job_free(job);
    }

    std::printf("SC-005: Stop requested at string %llu takes effect within %.0f s\n",
                static_cast<unsigned long long>(kStopAtString), kStopBudgetSeconds);
    for (std::size_t k = 0; k < sizeof patterns / sizeof patterns[0]; ++k) {
        const std::string json = vector_request_json(ids, patterns[k].token, patterns[k].members);
        loomora_path_job *job = nullptr;
        if (loomora_path_job_create(project, json.c_str(), target.data(), kSide, kSide, kAvailableBytes, &job) != 0 ||
            job == nullptr) {
            std::printf("  FAIL %-40s the job could not be created\n", patterns[k].name);
            ++failures;
            continue;
        }
        StopProbe probe;
        probe.at = kStopAtString;
        // The preparation runs in chunks, one per call: the calls go on until the job ends or the callback stops it.
        int32_t rc = 0;
        loomora_path_progress progress = loomora_path_progress();
        double seconds = -1.0;
        while (rc == 0 && loomora_path_job_progress(job, &progress) == 0 && progress.phase < 2) {
            rc = loomora_path_job_advance(job, 100000, stop_callback, &probe);
            if (probe.requested)
                seconds = seconds_since(probe.when);
        }
        loomora_path_job_progress(job, &progress);
        // A pattern with fewer than 20 strings ends by itself before the callback asks: nothing to measure.
        const bool measured = probe.requested;
        const bool ok = !measured || (rc != 0 && seconds <= kStopBudgetSeconds && progress.stop_reason == 5 &&
                                      progress.lines == kStopAtString);
        std::printf("  %s %-40s %s %.3f s after the request, %llu strings kept, stop reason %u\n", ok ? "PASS" : "FAIL",
                    patterns[k].name, measured ? "stopped" : "ended before the request", measured ? seconds : 0.0,
                    static_cast<unsigned long long>(progress.lines), static_cast<unsigned>(progress.stop_reason));
        failures += ok ? 0 : 1;
        loomora_path_job_free(job);
    }

    loomora_project_close(project);
    std::remove(path.c_str());
    std::printf("vector path benchmark: %s\n", failures == 0 ? "all bounds met" : "a bound was exceeded");
    return failures == 0 ? 0 : 1;
}

} // namespace

int main(int argc, char **argv) {
    if (argc > 1 && std::string(argv[1]) == "vector")
        return bench_vector(argc > 2 ? argv[2] : "bench-path-vector.loomora");
    const std::string path = argc > 1 ? argv[1] : "bench-path.loomora";

    loomora_editor *editor = nullptr;
    fx::Ids ids;
    if (fx::build_reference_project(&editor, fx::kReferenceNailCount, &ids) != 0 || editor == nullptr) {
        std::fprintf(stderr, "bench_path: the reference project could not be built\n");
        return 1;
    }
    const int32_t saved = fx::save_project(editor, path.c_str());
    loomora_editor_close(editor);
    if (saved != 0) {
        std::fprintf(stderr, "bench_path: the project could not be saved to %s\n", path.c_str());
        return 1;
    }
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    const int32_t opened = loomora_project_open_path(path.c_str(), nullptr, nullptr, &project, &report);
    loomora_report_free(report);
    if (opened != 0 || project == nullptr) {
        std::fprintf(stderr, "bench_path: the project could not be opened\n");
        return 1;
    }

    const std::vector<std::uint8_t> target = target_pixels();
    const std::string json = request_json(ids);
    loomora_path_job *job = nullptr;
    const clock_type::time_point create_start = clock_type::now();
    const int32_t created = loomora_path_job_create(project, json.c_str(), target.data(), kSide, kSide,
                                                    kAvailableBytes, &job);
    const double create_seconds = seconds_since(create_start);
    if (created != 0 || job == nullptr) {
        std::fprintf(stderr, "bench_path: the job could not be created (code %d)\n", static_cast<int>(created));
        loomora_project_close(project);
        std::remove(path.c_str());
        return 1;
    }

    // The greedy run: chunks of kChunk lines until the job is finished, the line count is reached or the budget ends it.
    loomora_path_progress progress = loomora_path_progress();
    bool budget_reached = false;
    const clock_type::time_point run_start = clock_type::now();
    for (;;) {
        if (loomora_path_job_advance(job, kChunk, nullptr, nullptr) != 0)
            break;
        if (loomora_path_job_progress(job, &progress) != 0 || progress.phase >= 2 || progress.lines >= kLines)
            break;
        if (seconds_since(run_start) > kBudgetSeconds) {
            budget_reached = true;
            break;
        }
    }
    const double run_seconds = seconds_since(run_start);
    loomora_path_job_progress(job, &progress);

    std::printf("path benchmark: reference project, %u nails, %u x %u target, standard resolution, %u lines requested\n",
                static_cast<unsigned>(fx::kReferenceNailCount), static_cast<unsigned>(kSide),
                static_cast<unsigned>(kSide), static_cast<unsigned>(kLines));
    std::printf("job creation (admissibility build): %.3f s\n", create_seconds);
    std::printf("greedy run: %.3f s wall time, %llu lines, stop reason %u, length %.1f mm, error %.3f %%\n",
                run_seconds, static_cast<unsigned long long>(progress.lines),
                static_cast<unsigned>(progress.stop_reason), progress.length_mm, progress.error_percent);
    if (budget_reached)
        std::printf("the run reached the budget of %.0f s before the line count\n", kBudgetSeconds);

    loomora_path_job_free(job);
    loomora_project_close(project);
    std::remove(path.c_str());
    return 0;
}
