// Benchmark of the path computation (spec 006, T078): the greedy run of the reference project (fixtures/reference_project.hpp)
// with 250 nails, 3000 lines, standard resolution, timed with std::chrono (steady_clock, wall time).
//
// Not registered with ctest (EXCLUDE_FROM_ALL target). Build and run by hand:
//   cmake --build <dir> --target loomora_bench_path
//   loomora_bench_path [project-path]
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
           "\"transparency\":0.6,\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\"," +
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

} // namespace

int main(int argc, char **argv) {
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
