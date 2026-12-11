// Thumbnail of a vector run (spec 011, UI scenario compute-path-vector, step 19). Written test
// first, against the public C API. The project is the one of that scenario: a 100 mm frame, a black
// centred square of 50 mm, a contour layout (nails on the outline of the square, no motif) with a
// minimum distance of 2 mm and a nail diameter of 2 mm, one spool of 0.2 mm. The hatching run (45
// degrees, 5 mm) adds nails to such a layout, and its steps name them by index. The run is driven
// to its end, then loomora_path_job_thumbnail_png, loomora_path_job_canvas_png and
// loomora_path_job_preview must draw it. Every case is tagged [path].

#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_path.h"
#include "../format/fs_test_util.hpp"
#include "fixtures/reference_project.hpp"

namespace {

namespace fx = path_reference;
typedef fx::Bytes Bytes;
typedef std::unique_ptr<loomora_editor, void (*)(loomora_editor *)> EditorPtr;

const std::uint32_t kSidePx = 100; // the frame and the picture: 1 px per mm
const double kSideMm = 100.0;
const double kSquareHalfMm = 25.0; // the black square of the picture is 50 mm wide
const std::uint64_t kAvailableBytes = 512ull * 1024ull * 1024ull;
const int kMaxCalls = 100000;         // bound on the advance calls of one run
const std::size_t kContourNails = 40; // the nails of the layout, on the outline of the square
const char *const kHatching = "\"hatching\":{\"angle_deg\":45,\"step_mm\":5}";

std::string u_text(std::uint64_t v) { return fx::uint_text(static_cast<unsigned long>(v)); }

// The picture: 1 px per mm, row 0 at the top, black inside the centred square and white outside.
Bytes picture_rgba() {
    Bytes rgba(static_cast<std::size_t>(kSidePx) * kSidePx * 4);
    for (std::uint32_t y = 0; y < kSidePx; ++y) {
        for (std::uint32_t x = 0; x < kSidePx; ++x) {
            const double px = x + 0.5 - kSideMm / 2.0;
            const double py = kSideMm / 2.0 - (y + 0.5);
            const bool inside = std::fabs(px) < kSquareHalfMm && std::fabs(py) < kSquareHalfMm;
            std::uint8_t *p = &rgba[(static_cast<std::size_t>(y) * kSidePx + x) * 4];
            p[0] = p[1] = p[2] = inside ? 0 : 255;
            p[3] = 255;
        }
    }
    return rgba;
}

// An RGBA8 PNG of w x h pixels in one stored deflate block (the raw rows must fit in 65535 bytes).
Bytes png_of(std::uint32_t w, std::uint32_t h, const Bytes &rgba) {
    Bytes raw;
    for (std::uint32_t y = 0; y < h; ++y) {
        raw.push_back(0); // filter: none
        const std::size_t row = static_cast<std::size_t>(y) * w * 4;
        raw.insert(raw.end(), rgba.begin() + static_cast<std::ptrdiff_t>(row),
                   rgba.begin() +
                       static_cast<std::ptrdiff_t>(row + static_cast<std::size_t>(w) * 4));
    }
    REQUIRE(raw.size() <= 65535);
    const std::size_t n = raw.size();
    Bytes z;
    z.push_back(0x78);
    z.push_back(0x01);
    z.push_back(1); // final stored block
    z.push_back(static_cast<std::uint8_t>(n & 0xFF));
    z.push_back(static_cast<std::uint8_t>(n >> 8));
    z.push_back(static_cast<std::uint8_t>(~n & 0xFF));
    z.push_back(static_cast<std::uint8_t>((~n >> 8) & 0xFF));
    z.insert(z.end(), raw.begin(), raw.end());
    std::uint32_t a = 1, b = 0;
    for (std::size_t i = 0; i < n; ++i) {
        a = (a + raw[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    fx::put_be32(z, (b << 16) | a);

    Bytes png;
    static const std::uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    png.insert(png.end(), sig, sig + 8);
    Bytes ihdr;
    fx::put_be32(ihdr, w);
    fx::put_be32(ihdr, h);
    ihdr.push_back(8); // bit depth
    ihdr.push_back(6); // RGBA
    ihdr.push_back(0); // compression
    ihdr.push_back(0); // filter
    ihdr.push_back(0); // interlace
    fx::png_chunk(png, "IHDR", ihdr);
    fx::png_chunk(png, "IDAT", z);
    fx::png_chunk(png, "IEND", Bytes());
    return png;
}

std::string frame_text() {
    return "{\"name\":\"Square "
           "100\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":100,\"height_mm\":100},"
           "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_"
           "mm\":100,"
           "\"height_mm\":100},\"polyline\":" +
           fx::square_polyline(0.0, 0.0, 50.0) + "},\"exclusions\":[],\"surface\":\"plane\"}";
}

const char *const kSpoolText =
    "{\"name\":\"String\",\"color\":\"#101010\",\"opacity\":0.6,\"diameter_mm\":0.2}";
const char *const kImageText = "{\"name\":\"Picture\",\"color_mode\":\"color\",\"shape\":"
                               "\"square\",\"width_px\":100,\"height_px\":100}";

// compute.json: the layout settings and the solid shapes picture type of the scenario.
std::string compute_text(const fx::Ids &ids) {
    const std::string layout = u_text(ids.layout);
    const std::string image = u_text(ids.image);
    return "{\"version\":1,\"layouts\":{\"" + layout +
           "\":{\"min_distance_mm\":2,\"nail_diameter_mm\":2}},"
           "\"images\":{\"" +
           image +
           "\":{\"adjustments\":{\"brightness\":0,\"contrast\":0,\"gamma\":1,\"blur\":0,"
           "\"threshold\":128,\"grayscale\":false,\"invert\":false,\"invert_mode\":\"auto\","
           "\"type\":\"solid_shapes\","
           "\"mode\":\"color\"}}},"
           "\"compute_path\":{\"mode\":\"photo\",\"fill_pattern\":\"none\",\"line_count\":3000,"
           "\"string_diameter_mm\":0.2,\"contrast\":0,\"resolution\":\"standard\",\"engine\":"
           "\"auto\","
           "\"strategy\":\"sequential\",\"algorithm\":\"greedy\",\"max_length_m\":300,\"error_"
           "threshold_pct\":1,"
           "\"start_nail\":null,\"seed\":42,\"compare_strategies\":false,\"frame\":" +
           u_text(ids.frame) + ",\"layout\":" + layout + ",\"image\":" + image + ",\"spools\":[" +
           u_text(ids.spool) + "],\"result_name\":\"Vector test\"}}";
}

std::string request_text(const fx::Ids &ids) {
    return "{\"mode\":\"vector\",\"engine\":\"cpu\",\"frame\":" + u_text(ids.frame) +
           ",\"layout\":" + u_text(ids.layout) + ",\"image\":" + u_text(ids.image) +
           ",\"spools\":[" + u_text(ids.spool) + "],\"fill_pattern\":\"hatching\"," + kHatching +
           ",\"line_count\":10000,\"max_length_m\":10000,\"error_threshold_pct\":0,"
           "\"transparency\":50,"
           "\"resolution\":\"standard\",\"start_nail\":null}";
}

// `count` nails evenly spaced on the outline of the square, starting at its lower left corner.
std::vector<loomora_nail> contour_nails(std::size_t count) {
    const double side = 2.0 * kSquareHalfMm;
    std::vector<loomora_nail> nails;
    for (std::size_t k = 0; k < count; ++k) {
        const double s = 4.0 * side * static_cast<double>(k) / static_cast<double>(count);
        const int edge = static_cast<int>(s / side);
        const double t = s - edge * side;
        double x = 0.0;
        double y = 0.0;
        if (edge == 0) {
            x = -kSquareHalfMm + t;
            y = -kSquareHalfMm;
        } else if (edge == 1) {
            x = kSquareHalfMm;
            y = -kSquareHalfMm + t;
        } else if (edge == 2) {
            x = kSquareHalfMm - t;
            y = kSquareHalfMm;
        } else {
            x = -kSquareHalfMm;
            y = kSquareHalfMm - t;
        }
        loomora_nail nail = loomora_nail();
        nail.id = static_cast<std::uint32_t>(k);
        nail.kind = 1; // boundary
        nail.x = fx::round3(x);
        nail.y = fx::round3(y);
        nail.diameter = 2.0;
        nails.push_back(nail);
    }
    return nails;
}

// The saved and reopened project of the scenario. The handle is closed with the object.
struct Project {
    loomora_project *handle;
    fx::Ids ids;
    Bytes target;
    Project() : handle(nullptr) { std::memset(&ids, 0, sizeof ids); }
    ~Project() {
        if (handle != nullptr)
            loomora_project_close(handle);
    }
    Project(const Project &) = delete;
    Project &operator=(const Project &) = delete;
};

void build_project(const std::string &file, Project *project) {
    loomora_editor *raw = nullptr;
    REQUIRE(loomora_editor_create(fx::project_random(), "Solid vector", fx::kCreatedAt, &raw) == 0);
    EditorPtr editor(raw, loomora_editor_close);
    REQUIRE(loomora_editor_add_frame(editor.get(), frame_text().c_str(), &project->ids.frame) == 0);
    REQUIRE(loomora_editor_add_spool(editor.get(), kSpoolText, &project->ids.spool) == 0);
    std::vector<loomora_nail> nails = contour_nails(kContourNails);
    REQUIRE(loomora_editor_add_layout(editor.get(), project->ids.frame,
                                      "{\"name\":\"Vector layout\"}", &nails[0], nails.size(),
                                      &project->ids.layout) == 0);
    project->ids.nails = static_cast<std::uint32_t>(nails.size());

    project->target = picture_rgba();
    const Bytes picture = png_of(kSidePx, kSidePx, project->target);
    const Bytes thumb = fx::make_gradient_png(64, 64);
    REQUIRE(loomora_editor_add_image(editor.get(), kImageText, &picture[0], picture.size(),
                                     &picture[0], picture.size(), &thumb[0], thumb.size(),
                                     &project->ids.image) == 0);
    REQUIRE(fx::set_compute_text(editor.get(), compute_text(project->ids)) == 0);
    REQUIRE(fx::save_project(editor.get(), file.c_str()) == 0);
    editor.reset();

    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(file.c_str(), nullptr, nullptr, &project->handle, &report) ==
            0);
    loomora_report_free(report);
    REQUIRE(project->handle != nullptr);
}

int32_t quiet_progress(void *, uint64_t, uint64_t) { return 0; }

// The job of the scenario's request, driven until it is finished or stopped.
struct Run {
    loomora_path_job *job;
    Run() : job(nullptr) {}
    ~Run() {
        if (job != nullptr)
            loomora_path_job_free(job);
    }
    Run(const Run &) = delete;
    Run &operator=(const Run &) = delete;
};

void run_to_end(const Project &project, Run *run) {
    const std::string request = request_text(project.ids);
    REQUIRE(loomora_path_job_create(project.handle, request.c_str(), &project.target[0], kSidePx,
                                    kSidePx, kAvailableBytes, &run->job) == 0);
    REQUIRE(run->job != nullptr);
    for (int calls = 0; calls < kMaxCalls; ++calls) {
        loomora_path_progress p = loomora_path_progress();
        REQUIRE(loomora_path_job_progress(run->job, &p) == 0);
        if (p.phase == 2 || p.phase == 3)
            return;
        REQUIRE(loomora_path_job_advance(run->job, 1000, quiet_progress, nullptr) == 0);
    }
    FAIL("the run did not finish");
}

bool is_png(const Bytes &data) {
    static const std::uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    return data.size() > 8 && std::memcmp(&data[0], sig, sizeof sig) == 0;
}

} // namespace

TEST_CASE("test_vector_hatching_job_draws_thumbnail", "[path]") {
    fstest::ScratchDir dir("vector-thumbnail");
    Project project;
    build_project(dir.file("thumbnail.loomora"), &project);
    Run run;
    run_to_end(project, &run);
    REQUIRE(loomora_path_job_step_count(run.job) > 0);

    const int64_t size = loomora_path_job_thumbnail_png(run.job, nullptr, 0);
    REQUIRE(size > 8);
    Bytes png(static_cast<std::size_t>(size));
    REQUIRE(loomora_path_job_thumbnail_png(run.job, &png[0], png.size()) == size);
    CHECK(is_png(png));
}

TEST_CASE("test_vector_hatching_job_draws_canvas_and_preview", "[path]") {
    fstest::ScratchDir dir("vector-thumbnail");
    Project project;
    build_project(dir.file("canvas.loomora"), &project);
    Run run;
    run_to_end(project, &run);

    const int64_t canvas = loomora_path_job_canvas_png(run.job, nullptr, 0);
    REQUIRE(canvas > 8);
    Bytes png(static_cast<std::size_t>(canvas));
    REQUIRE(loomora_path_job_canvas_png(run.job, &png[0], png.size()) == canvas);
    CHECK(is_png(png));

    uint32_t w = 0;
    uint32_t h = 0;
    const int64_t rgba = loomora_path_job_preview(run.job, 128, nullptr, 0, &w, &h);
    REQUIRE(rgba > 0);
    CHECK(static_cast<uint64_t>(rgba) == static_cast<uint64_t>(w) * h * 4u);
}
