// Path computation, job chunks (spec 006, T047, FR-014): advancing a job one line per call gives the same steps and
// progress as advancing it N lines in one call, and the admissibility table built in several chunks equals one
// build (research D6, D8; contracts/c-api-path.md "Ordering and determinism guarantees").
// Public C API (loomora_path.h) for the job, internal AdmissibilityTable (path/admissibility.hpp) for the chunks.
// Expected values are derived from the contract and the data model, not from the implementation:
//   - line_limit stop: after N lines the job is finished with stop reason 1 (data-model, stop conditions);
//   - no line: step count 0, string length 0, error 100 % (E = E0); with N lines: step count N + 1;
//   - the canvas covers the 500 mm frame bounding box at 0.2 mm per pixel (research D2): 2500 x 2500 pixels;
//   - the start is the first nail of the layout (start_nail null), a start record (type 1), then segments (type 0).
// Fails until the job (T051) and the C API (T053) exist. Built with the project of the reference fixture (T045),
// 24 nails, written to LOOMORA_PATH_TEST_PROJECT in the build directory.
#include <catch2/catch.hpp>

#include <rapidjson/document.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "fixtures/reference_project.hpp"
#include "path/admissibility.hpp"

#ifndef LOOMORA_PATH_TEST_PROJECT
#define LOOMORA_PATH_TEST_PROJECT "path-job-chunks.loomora"
#endif

namespace {

namespace fx = path_reference;
namespace path = loomora::path;

const std::uint32_t kLines = 12;
const std::uint64_t kAvailableBytes = 512ull * 1024ull * 1024ull; // the 2500 x 2500 canvas fits

struct Recorder {
    std::vector<std::uint64_t> done;
    std::vector<std::uint64_t> total;
};

int32_t record(void *user, uint64_t done, uint64_t total) {
    Recorder *r = static_cast<Recorder *>(user);
    r->done.push_back(done);
    r->total.push_back(total);
    return 0; // never cancels
}

// The reference project with 24 nails, saved and opened through the C API. With `second`, a second spool is added to
// it, and its id is written there.
loomora_project *open_reference(fx::Ids *ids, uint32_t *second = nullptr) {
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, fx::kSmallNailCount, ids, "Path job chunks") == 0);
    if (second != nullptr)
        REQUIRE(loomora_editor_add_spool(editor, fx::spool_json().c_str(), second) == 0);
    const int32_t saved = fx::save_project(editor, LOOMORA_PATH_TEST_PROJECT);
    loomora_editor_close(editor);
    REQUIRE(saved == 0);

    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(LOOMORA_PATH_TEST_PROJECT, nullptr, nullptr, &project, &report);
    loomora_report_free(report);
    REQUIRE(rc == 0);
    REQUIRE(project != nullptr);
    return project;
}

// The request of data-model.md (members of the table), on the CPU engine, with the given number of lines.
std::string request_json(const fx::Ids &ids, std::uint32_t lines) {
    return "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
           ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) + "]," +
           "\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\",\"engine\":\"cpu\"," +
           "\"line_count\":" + fx::uint_text(lines) + ",\"max_length_m\":300,\"error_threshold_pct\":0," +
           "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\"," +
           "\"start_nail\":null}";
}

// A 64 x 64 opaque RGBA8 target: a grey gradient, dark at the top left, light at the bottom right.
std::vector<std::uint8_t> target_pixels() {
    const std::uint32_t side = 64;
    std::vector<std::uint8_t> rgba(side * side * 4);
    for (std::uint32_t y = 0; y < side; ++y) {
        for (std::uint32_t x = 0; x < side; ++x) {
            const std::uint8_t v = static_cast<std::uint8_t>((x + y) * 255 / (2 * (side - 1)));
            std::uint8_t *p = &rgba[(y * side + x) * 4];
            p[0] = v;
            p[1] = v;
            p[2] = v;
            p[3] = 255;
        }
    }
    return rgba;
}

loomora_path_job *create_job(const loomora_project *project, const fx::Ids &ids, std::uint32_t lines) {
    const std::string json = request_json(ids, lines);
    const std::vector<std::uint8_t> target = target_pixels();
    loomora_path_job *job = nullptr;
    const int32_t rc = loomora_path_job_create(project, json.c_str(), &target[0], 64, 64, kAvailableBytes, &job);
    REQUIRE(rc == 0);
    REQUIRE(job != nullptr);
    return job;
}

loomora_path_progress progress_of(const loomora_path_job *job) {
    loomora_path_progress out = loomora_path_progress();
    REQUIRE(loomora_path_job_progress(job, &out) == 0);
    return out;
}

std::vector<loomora_step> steps_of(const loomora_path_job *job) {
    const int64_t count = loomora_path_job_step_count(job);
    REQUIRE(count >= 0);
    std::vector<loomora_step> out(static_cast<std::size_t>(count));
    if (count > 0)
        REQUIRE(loomora_path_job_read_steps(job, 0, out.size(), &out[0]) == count);
    return out;
}

void same_progress(const loomora_path_progress &a, const loomora_path_progress &b) {
    REQUIRE(a.phase == b.phase);
    REQUIRE(a.stop_reason == b.stop_reason);
    REQUIRE(a.lines == b.lines);
    REQUIRE(a.length_mm == b.length_mm);
    REQUIRE(a.error_percent == b.error_percent);
    REQUIRE(a.level == b.level);
    REQUIRE(a.canvas_w == b.canvas_w);
    REQUIRE(a.canvas_h == b.canvas_h);
}

void same_steps(const std::vector<loomora_step> &a, const std::vector<loomora_step> &b) {
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("step " << i);
        REQUIRE(a[i].nail == b[i].nail);
        REQUIRE(a[i].spool_index == b[i].spool_index);
        REQUIRE(a[i].rotation == b[i].rotation);
        REQUIRE(a[i].type == b[i].type);
        REQUIRE(a[i].level == b[i].level);
    }
}

// Nail positions of the layout in micrometres (the fixture's 240 mm circle; the admissibility input).
std::vector<path::NailGeometry> nails_um(std::uint32_t count) {
    std::vector<path::NailGeometry> nails;
    for (std::uint32_t i = 0; i < count; ++i) {
        const double a = 2.0 * fx::kPi * i / count;
        path::NailGeometry n = path::NailGeometry();
        n.centre.x = static_cast<std::int64_t>(std::floor(240000.0 * std::cos(a) + 0.5));
        n.centre.y = static_cast<std::int64_t>(std::floor(240000.0 * std::sin(a) + 0.5));
        n.radius = 1000; // 2 mm nails
        nails.push_back(n);
    }
    return nails;
}

path::Point point_um(double x_mm, double y_mm) {
    path::Point p;
    p.x = static_cast<std::int64_t>(std::floor(x_mm * 1000.0 + 0.5));
    p.y = static_cast<std::int64_t>(std::floor(y_mm * 1000.0 + 0.5));
    return p;
}

} // namespace

TEST_CASE("path job: advance(1) repeated N times gives the steps and progress of advance(N)", "[path]") {
    fx::Ids ids = fx::Ids();
    loomora_project *project = open_reference(&ids);
    loomora_path_job *one = create_job(project, ids, kLines);
    loomora_path_job *all = create_job(project, ids, kLines);

    // A fresh job has no line: the progress is the prepare or the run phase with 0 lines.
    CHECK(progress_of(one).lines == 0);
    CHECK(loomora_path_job_step_count(one) == 0);

    // One line per call: the callback is called once per call, with done = 1 .. N and total = N.
    Recorder one_rec;
    loomora_path_progress previous = progress_of(one);
    double previous_error = 100.0; // E = E0 before any line: 100 * sqrt(E / E0) = 100
    double previous_length = 0.0;  // no string before the first line
    for (std::uint32_t k = 1; k <= kLines; ++k) {
        INFO("line " << k);
        REQUIRE(loomora_path_job_advance(one, 1, &record, &one_rec) == 0);
        const loomora_path_progress now = progress_of(one);
        REQUIRE(now.lines == k);
        REQUIRE(now.phase == (k < kLines ? 1u : 2u)); // run, then finished at the line limit
        // Progress never goes backwards; the error decreases at every accepted line (SC-005).
        REQUIRE(now.error_percent < previous_error);
        REQUIRE(now.length_mm > previous_length);
        REQUIRE(now.lines >= previous.lines);
        previous = now;
        previous_error = now.error_percent;
        previous_length = now.length_mm;
    }
    // The first call also builds the one preparation block of the 24 nails (276 pairs, research D6), so its callback
    // with 0 lines comes first, then one callback per line.
    REQUIRE(one_rec.done.size() == kLines + 1);
    REQUIRE(one_rec.total.size() == kLines + 1);
    for (std::uint32_t k = 0; k <= kLines; ++k) {
        REQUIRE(one_rec.done[k] == k);
        REQUIRE(one_rec.total[k] == kLines);
    }

    // The job is finished at the line limit: stop reason 1 (line_limit), canvas 2500 x 2500 at level 0.
    const loomora_path_progress finished = progress_of(one);
    REQUIRE(finished.phase == 2);
    REQUIRE(finished.stop_reason == 1);
    REQUIRE(finished.lines == kLines);
    REQUIRE(finished.level == 0);
    REQUIRE(finished.canvas_w == 2500);
    REQUIRE(finished.canvas_h == 2500);

    // Advancing a finished job returns 0 and does nothing.
    REQUIRE(loomora_path_job_advance(one, 1, nullptr, nullptr) == 0);
    same_progress(progress_of(one), finished);

    // The same N lines in one call: the callback is called after each line as well.
    Recorder all_rec;
    REQUIRE(loomora_path_job_advance(all, kLines, &record, &all_rec) == 0);
    same_progress(progress_of(all), finished);
    REQUIRE(all_rec.done == one_rec.done);
    REQUIRE(all_rec.total == one_rec.total);

    // Steps: N + 1 records, the start first (type 1) at the first nail of the layout (nail 0), then segments.
    const std::vector<loomora_step> steps = steps_of(one);
    REQUIRE(steps.size() == kLines + 1);
    REQUIRE(loomora_path_job_step_count(one) == static_cast<int64_t>(kLines + 1));
    REQUIRE(steps[0].type == 1);
    REQUIRE(steps[0].nail == 0);
    for (std::size_t i = 1; i < steps.size(); ++i) {
        INFO("step " << i);
        REQUIRE(steps[i].type == 0);
        REQUIRE(steps[i].spool_index == 0);
        REQUIRE(steps[i].level == 0);
        REQUIRE(steps[i].rotation <= 1);
        REQUIRE(steps[i].nail < ids.nails);
    }
    same_steps(steps, steps_of(all));

    // Reading from the middle gives the same records as the whole read.
    std::vector<loomora_step> middle(5);
    REQUIRE(loomora_path_job_read_steps(one, 4, middle.size(), &middle[0]) == 5);
    for (std::size_t i = 0; i < middle.size(); ++i) {
        REQUIRE(middle[i].nail == steps[4 + i].nail);
        REQUIRE(middle[i].rotation == steps[4 + i].rotation);
        REQUIRE(middle[i].type == steps[4 + i].type);
    }

    loomora_path_job_free(one);
    loomora_path_job_free(all);
    loomora_project_close(project);
}

TEST_CASE("path admissibility: the table built in several chunks equals one build", "[path]") {
    // The inputs of the fixture: a 500 mm circular outline (micrometres), the two 60 mm square exclusions, 24 nails
    // of 1 mm radius on a 240 mm circle, a 0.2 mm string and a 1 mm minimum step (compute.json of the fixture).
    path::AdmissibilityInput input;
    for (std::uint32_t i = 0; i < 360; ++i) {
        const double a = 2.0 * fx::kPi * i / 360.0;
        input.region.outline.push_back(point_um(250.0 * std::cos(a), 250.0 * std::sin(a)));
    }
    std::vector<path::Point> square_a;
    square_a.push_back(point_um(-140.0, 30.0));
    square_a.push_back(point_um(-80.0, 30.0));
    square_a.push_back(point_um(-80.0, 90.0));
    square_a.push_back(point_um(-140.0, 90.0));
    std::vector<path::Point> square_b;
    square_b.push_back(point_um(80.0, -90.0));
    square_b.push_back(point_um(140.0, -90.0));
    square_b.push_back(point_um(140.0, -30.0));
    square_b.push_back(point_um(80.0, -30.0));
    input.region.exclusions.push_back(square_a);
    input.region.exclusions.push_back(square_b);
    input.nails = nails_um(fx::kSmallNailCount);
    input.string_diameter = 200;
    input.min_step = 1000;

    path::AdmissibilityTable whole(input);
    REQUIRE(whole.build_step(1000000) == true);
    REQUIRE(whole.complete());

    path::AdmissibilityTable chunks(input);
    std::size_t calls = 0;
    bool done = false;
    while (!done) {
        done = chunks.build_step(7); // seven unordered nail pairs per call
        ++calls;
        REQUIRE(calls < 1000);
    }
    REQUIRE(calls > 1); // the build really was split
    REQUIRE(chunks.complete());

    const std::size_t n = input.nails.size();
    const path::Rotation rotations[2] = {path::kClockwise, path::kCounterClockwise};
    std::size_t admissible_count = 0;
    std::size_t adjacent_count = 0;
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = 0; j < n; ++j) {
            for (int a = 0; a < 2; ++a) {
                for (int b = 0; b < 2; ++b) {
                    INFO("i " << i << " j " << j << " ri " << a << " rj " << b);
                    const bool w = whole.admissible(i, rotations[a], j, rotations[b]);
                    REQUIRE(chunks.admissible(i, rotations[a], j, rotations[b]) == w);
                    // An unordered pair: read from the other end, both windings are reversed (symmetry of D6).
                    REQUIRE(whole.admissible(j, rotations[1 - b], i, rotations[1 - a]) == w);
                    // A segment from a nail to itself is never admissible.
                    if (i == j)
                        REQUIRE(w == false);
                    if (w)
                        ++admissible_count;
                    if (w && (j == (i + 1) % n || i == (j + 1) % n))
                        ++adjacent_count;
                }
            }
        }
    }
    // Neighbouring nails of the ring are linked by admissible tangents (the test is not vacuous).
    REQUIRE(admissible_count > 0);
    REQUIRE(adjacent_count > 0);
}

TEST_CASE("path job: several spools are woven in request order, and the result lists them in that order",
          "[path][spools]") {
    fx::Ids ids;
    uint32_t second = 0;
    loomora_project *project = open_reference(&ids, &second);
    // The first spool of the request is `ids.spool`, then `second`. Each has a budget of max_length_m (20 mm).
    const std::string request =
        "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
        ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(ids.spool) + "," +
        fx::uint_text(second) + "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"sequential\"," +
        "\"engine\":\"cpu\",\"line_count\":400,\"max_length_m\":0.02,\"error_threshold_pct\":0," +
        "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\",\"start_nail\":null}";
    const std::vector<std::uint8_t> target = target_pixels();
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, request.c_str(), &target[0], 64, 64, kAvailableBytes, &job) == 0);
    for (int i = 0; i < 1000 && progress_of(job).phase < 2u; ++i)
        REQUIRE(loomora_path_job_advance(job, 100000, nullptr, nullptr) == 0);
    REQUIRE(progress_of(job).phase >= 2u);

    // Each step names its spool by its position in the request. The steps of the first spool come before those of
    // the second, and the second starts at the nail where the first ended.
    const std::vector<loomora_step> steps = steps_of(job);
    REQUIRE(steps.size() > 1u);
    bool seen_second = false;
    for (std::size_t i = 0; i < steps.size(); ++i) {
        INFO("step " << i);
        REQUIRE(steps[i].spool_index < 2u);
        if (steps[i].spool_index == 1u) {
            if (!seen_second) {
                seen_second = true;
                CHECK(steps[i].type == 1);
                if (i > 0)
                    CHECK(steps[i].nail == steps[i - 1].nail);
            }
        } else {
            CHECK_FALSE(seen_second);
        }
    }

    // The result lists the two spools of the request, in request order.
    const int64_t size = loomora_path_job_result_json(job, "Two spools", "2026-12-29T10:00:00Z", nullptr, 0, nullptr, 0);
    REQUIRE(size > 0);
    std::vector<char> text(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_result_json(job, "Two spools", "2026-12-29T10:00:00Z", &text[0], text.size(), nullptr,
                                         0) == size);
    rapidjson::Document doc;
    doc.Parse(&text[0]);
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc["spools"].IsArray());
    REQUIRE(doc["spools"].Size() == 2u);
    CHECK(doc["spools"][0]["spool"].GetUint() == ids.spool);
    CHECK(doc["spools"][1]["spool"].GetUint() == second);

    loomora_path_job_free(job);
    loomora_project_close(project);
}

TEST_CASE("path job: with two colour spools, the spool whose ink the target needs draws the first line",
          "[path][spools][colour]") {
    // The green spool is first in the request, the red one second. A red target takes red ink: green ink absorbs
    // the red channel and gains nothing on it, so the first line is the red spool's (interleaved weaving).
    fx::Ids ids;
    loomora_editor *editor = nullptr;
    REQUIRE(fx::build_reference_project(&editor, fx::kSmallNailCount, &ids, "Path job colour") == 0);
    uint32_t green = 0;
    uint32_t red = 0;
    REQUIRE(loomora_editor_add_spool(
                editor, "{\"name\":\"Green\",\"color\":\"#00ff00\",\"opacity\":0.6,\"diameter_mm\":0.2}", &green) == 0);
    REQUIRE(loomora_editor_add_spool(
                editor, "{\"name\":\"Red\",\"color\":\"#ff0000\",\"opacity\":0.6,\"diameter_mm\":0.2}", &red) == 0);
    const int32_t saved = fx::save_project(editor, LOOMORA_PATH_TEST_PROJECT);
    loomora_editor_close(editor);
    REQUIRE(saved == 0);
    loomora_project *project = nullptr;
    loomora_report *report = nullptr;
    const int32_t rc = loomora_project_open_path(LOOMORA_PATH_TEST_PROJECT, nullptr, nullptr, &project, &report);
    loomora_report_free(report);
    REQUIRE(rc == 0);

    const std::string request =
        "{\"frame\":" + fx::uint_text(ids.frame) + ",\"layout\":" + fx::uint_text(ids.layout) +
        ",\"image\":" + fx::uint_text(ids.image) + ",\"spools\":[" + fx::uint_text(green) + "," +
        fx::uint_text(red) + "],\"mode\":\"photo\",\"algorithm\":\"greedy\",\"strategy\":\"interleaved\"," +
        "\"engine\":\"cpu\",\"line_count\":400,\"max_length_m\":0.02,\"error_threshold_pct\":0," +
        "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\",\"start_nail\":null}";
    // A 64 x 64 opaque red target.
    std::vector<std::uint8_t> target(64 * 64 * 4);
    for (std::size_t i = 0; i < target.size(); i += 4) {
        target[i] = 255;
        target[i + 1] = 0;
        target[i + 2] = 0;
        target[i + 3] = 255;
    }
    loomora_path_job *job = nullptr;
    REQUIRE(loomora_path_job_create(project, request.c_str(), &target[0], 64, 64, kAvailableBytes, &job) == 0);
    for (int i = 0; i < 1000 && progress_of(job).phase < 2u; ++i)
        REQUIRE(loomora_path_job_advance(job, 100000, nullptr, nullptr) == 0);
    REQUIRE(progress_of(job).phase >= 2u);

    // Step 0 is the start of the red spool (index 1 in the request), step 1 its first line.
    const std::vector<loomora_step> steps = steps_of(job);
    REQUIRE(steps.size() > 1u);
    CHECK(steps[0].spool_index == 1u);
    CHECK(steps[1].spool_index == 1u);

    loomora_path_job_free(job);
    loomora_project_close(project);
}
