// Benchmark of the placement (spec 005, T066; quickstart.md; SC-004 and SC-005). It is not a test: the
// optional target loomora_bench_placement builds it (core/tests/CMakeLists.txt, EXCLUDE_FROM_ALL), and
// ctest does not run it. Usage: loomora_bench_placement [count], the number of nails of the large scenario
// (5 to 100000, default 100000). Time it in Release only.
//
// The seven methods (outline, edge with Canny, density with blue noise, Poisson disk and Voronoi
// halftoning, mesh with the adaptive grid and with the Delaunay triangulation) run in two scenarios:
//   large: count nails on a 3,000 mm square support, minimum distance 0.1 mm. The outline of that support
//          is 12,000 mm long, so the outline can reach 100,000 nails; a 300 mm support could not
//          (1,200 mm / 0.1 mm is 12,000 nails at most). The mesh spacing is 9 mm, so the count cap of
//          research R8 acts on the mesh.
//   small: 200 nails on a 300 mm square support, minimum distance 2 mm: the case of SC-004.
// Both use the same synthetic picture of 1,000 by 1,000 pixels: a black and white checkerboard of 40 pixel
// squares (every boundary is a strong edge, so the Canny thresholds of the benchmark find edges), with a
// diagonal ramp inside a disc (so the density field varies). The edge and outline methods
// place nails on the outer contour, the density and mesh methods in the interior only (data-model.md
// section 1).
//
// Stop latency (SC-005): a run of the large scenario is asked to stop 0.2 s after its start, from another
// thread. The latency is the time from that request to the return of place(), which must hold no nail.
// Max gap: the longest time between two calls of the progress callback, the start and the end of the run
// included. It is the longest time the run goes without answering its caller.
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>
#include <thread>
#include <vector>

#include "placement/geometry.hpp"
#include "placement/params.hpp"
#include "placement/placement.hpp"
#include "placement/raster.hpp"

namespace placement = loomora::placement;

namespace {

typedef std::chrono::steady_clock Clock;

const double kLargeSideMm = 3000.0;
const double kLargeDistanceMm = 0.1;
const double kLargeSpacingMm = 9.0;
const std::uint32_t kSmallCount = 200;
const double kSmallSideMm = 300.0;
const double kSmallDistanceMm = 2.0;
const double kSmallSpacingMm = 20.0;
const double kNailDiameterMm = 1.0;
const std::uint32_t kPictureSide = 1000;
const double kStopDelayS = 0.2;
const double kSc004LimitS = 5.0;
const double kSc005LimitS = 1.0;

// One method of the benchmark: its placement, its density, edge or mesh member, and its nailing
// areas.
struct Method {
    const char *label;     // the row of the tables
    const char *placement; // "outline", "edge", "density" or "mesh"
    const char *sub;       // detector, density method or mesh method; NULL for the outline
    bool interior;         // true: the interior only (density, mesh); false: the outer contour only
};

const Method kMethods[] = {
    {"outline", "outline", NULL, false},
    {"edge (Canny)", "edge", "canny", false},
    {"density, blue noise", "density", "blue_noise", true},
    {"density, Poisson disk", "density", "poisson_disk_sampling", true},
    {"density, Voronoi", "density", "voronoi_halftoning", true},
    {"mesh, adaptive grid", "mesh", "adaptive_grid", true},
    {"mesh, Delaunay", "mesh", "delaunay_triangulation", true},
};
const std::size_t kMethodCount = sizeof(kMethods) / sizeof(kMethods[0]);

double seconds_between(Clock::time_point from, Clock::time_point to) {
    return std::chrono::duration<double>(to - from).count();
}

std::string number(double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6f", value);
    return std::string(buffer);
}

// The synthetic picture: a black and white checkerboard of 40 pixel squares, with a diagonal ramp inside a disc.
placement::Raster make_picture() {
    placement::Raster picture;
    picture.width = kPictureSide;
    picture.height = kPictureSide;
    picture.luma.resize(static_cast<std::size_t>(kPictureSide) * kPictureSide);
    for (std::uint32_t y = 0; y < kPictureSide; ++y) {
        for (std::uint32_t x = 0; x < kPictureSide; ++x) {
            std::uint32_t value = ((x / 40 + y / 40) % 2 == 0) ? 0 : 255;
            const std::int64_t dx = static_cast<std::int64_t>(x) - 500;
            const std::int64_t dy = static_cast<std::int64_t>(y) - 500;
            if (dx * dx + dy * dy < 300 * 300)
                value = (x + y) * 255 / (2 * (kPictureSide - 1));
            picture.luma[static_cast<std::size_t>(y) * kPictureSide + x] = static_cast<std::uint8_t>(value);
        }
    }
    return picture;
}

// The params_json text of a method (the same members the UI sends; parse_params checks them).
std::string params_json(const Method &method, std::uint32_t count, double distance_mm, double spacing_mm) {
    const std::string kind = method.placement;
    std::string json = "{\"frame\":1,\"layout\":1";
    if (kind != "outline")
        json += ",\"image\":7";
    json += ",\"placement\":\"" + kind + "\"";
    json += method.interior ? ",\"targets\":{\"outer\":false,\"exclusions\":false,\"interior\":true}"
                            : ",\"targets\":{\"outer\":true,\"exclusions\":false,\"interior\":false}";
    if (kind == "edge") {
        // The benchmark picture is a checkerboard of squares: a Solid shapes picture (spec 008, FR-002).
        json += ",\"picture_type\":\"solid_shapes\"";
        json += std::string(",\"edge\":{\"detector\":\"") + method.sub +
                "\",\"low_threshold\":50,\"high_threshold\":150}";
    } else if (kind == "density") {
        json += std::string(",\"density\":{\"method\":\"") + method.sub + "\",\"percent\":50}";
    } else if (kind == "mesh") {
        json += std::string(",\"mesh\":{\"method\":\"") + method.sub +
                "\",\"grid_spacing_mm\":" + number(spacing_mm) + "}";
    }
    json += ",\"count\":" + std::to_string(count) + ",\"seed\":\"0123456789abcdef\"";
    json += ",\"computed_name\":\"benchmark\",\"min_distance_mm\":" + number(distance_mm);
    json += ",\"nail_diameter_mm\":" + number(kNailDiameterMm) + "}";
    return json;
}

// The frame of a scenario: a square support centred on the origin, with the picture for every method but the
// outline (which takes none, as the UI does).
placement::Geometry geometry_of(const Method &method, double side_mm, const placement::Raster &picture) {
    placement::Geometry geometry = placement::Geometry();
    geometry.width_mm = side_mm;
    geometry.height_mm = side_mm;
    const double h = side_mm / 2.0;
    geometry.outline.push_back(placement::Point{-h, -h});
    geometry.outline.push_back(placement::Point{h, -h});
    geometry.outline.push_back(placement::Point{h, h});
    geometry.outline.push_back(placement::Point{-h, h});
    if (std::string(method.placement) != "outline")
        geometry.raster = picture;
    return geometry;
}

// State of one run seen by its progress callback: the time of the last call, the longest gap so far, and the
// stop request (set from another thread).
struct Probe {
    Probe() : last(), max_gap_s(0.0), stop(false) {}
    Clock::time_point last;
    double max_gap_s;
    std::atomic<bool> stop;
};

std::int32_t on_progress(void *user, std::uint64_t, std::uint64_t) {
    Probe *probe = static_cast<Probe *>(user);
    const Clock::time_point now = Clock::now();
    const double gap = seconds_between(probe->last, now);
    if (gap > probe->max_gap_s)
        probe->max_gap_s = gap;
    probe->last = now;
    return probe->stop.load() ? 1 : 0;
}

// One run of place(), timed from the call to its return.
struct Timed {
    placement::Result result;
    double seconds;
    double max_gap_s;
    Clock::time_point end;
};

Timed timed_run(const std::string &json, const placement::Geometry &geometry, Probe &probe) {
    Timed timed;
    probe.last = Clock::now();
    const Clock::time_point start = probe.last;
    const placement::Params params = placement::parse_params(json.c_str(), json.size());
    timed.result = placement::place(params, geometry, on_progress, &probe);
    timed.end = Clock::now();
    const double tail = seconds_between(probe.last, timed.end);
    timed.max_gap_s = probe.max_gap_s > tail ? probe.max_gap_s : tail;
    timed.seconds = seconds_between(start, timed.end);
    return timed;
}

// Shared between a run and its stop thread: whether the run was still going when the stop was requested.
struct StopState {
    StopState() : finished(false), requested(false), requested_at() {}
    std::atomic<bool> finished;
    bool requested;
    Clock::time_point requested_at;
};

// Requests the stop of the run of `probe` after delay_s seconds, unless the run has finished before.
void request_stop(Probe *probe, StopState *state, double delay_s) {
    const Clock::time_point begin = Clock::now();
    while (!state->finished.load()) {
        if (seconds_between(begin, Clock::now()) >= delay_s) {
            state->requested_at = Clock::now();
            state->requested = true;
            probe->stop.store(true);
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

void print_row(const char *label, const Timed &timed) {
    const placement::Report &report = timed.result.report;
    char spacing[32] = "-";
    if (report.has_spacing)
        std::snprintf(spacing, sizeof(spacing), "%.3f", static_cast<double>(report.spacing_um) / 1000.0);
    std::printf("%-22s %8u %-11s %10.3f %12.3f %13s\n", label, static_cast<unsigned int>(report.placed),
                placement::reason_name(report.reason), timed.seconds, timed.max_gap_s, spacing);
}

void print_header() {
    std::printf("%-22s %8s %-11s %10s %12s %13s\n", "method", "placed", "reason", "time (s)",
                "max gap (s)", "spacing (mm)");
}

// Runs the seven methods of the large scenario and prints them. worst_gap_s is the longest max gap, in seconds.
void run_large(std::uint32_t count, const placement::Raster &picture, double &worst_gap_s) {
    std::printf("\nlarge scenario: %u nails, support %.0f x %.0f mm, minimum distance %.1f mm, "
                "mesh spacing %.1f mm\n",
                static_cast<unsigned int>(count), kLargeSideMm, kLargeSideMm, kLargeDistanceMm,
                kLargeSpacingMm);
    print_header();
    worst_gap_s = 0.0;
    for (std::size_t i = 0; i < kMethodCount; ++i) {
        Probe probe;
        const std::string json = params_json(kMethods[i], count, kLargeDistanceMm, kLargeSpacingMm);
        const Timed timed = timed_run(json, geometry_of(kMethods[i], kLargeSideMm, picture), probe);
        print_row(kMethods[i].label, timed);
        if (timed.max_gap_s > worst_gap_s)
            worst_gap_s = timed.max_gap_s;
    }
}

// Runs each method of the large scenario with a stop request after kStopDelayS. Returns false when a stopped
// run kept nails or answered after kSc005LimitS; worst_latency_s is the longest latency of the stopped runs.
bool run_stops(std::uint32_t count, const placement::Raster &picture, double &worst_latency_s) {
    std::printf("\nstop latency (SC-005): stop requested %.1f s after the start, large scenario\n", kStopDelayS);
    std::printf("%-22s %-10s %10s %10s %14s\n", "method", "outcome", "time (s)", "nails", "latency (s)");
    bool ok = true;
    worst_latency_s = 0.0;
    for (std::size_t i = 0; i < kMethodCount; ++i) {
        Probe probe;
        StopState state;
        std::thread watcher(request_stop, &probe, &state, kStopDelayS);
        const std::string json = params_json(kMethods[i], count, kLargeDistanceMm, kLargeSpacingMm);
        const Timed timed = timed_run(json, geometry_of(kMethods[i], kLargeSideMm, picture), probe);
        state.finished.store(true);
        watcher.join();
        const std::size_t nails = timed.result.nails.size();
        if (timed.result.cancelled && state.requested) {
            const double latency = seconds_between(state.requested_at, timed.end);
            if (latency > worst_latency_s)
                worst_latency_s = latency;
            if (latency > kSc005LimitS || nails != 0)
                ok = false;
            std::printf("%-22s %-10s %10.3f %10u %14.3f\n", kMethods[i].label, "stopped", timed.seconds,
                        static_cast<unsigned int>(nails), latency);
        } else {
            std::printf("%-22s %-10s %10.3f %10u %14s\n", kMethods[i].label, "completed", timed.seconds,
                        static_cast<unsigned int>(nails), "-");
        }
    }
    return ok;
}

// Runs the seven methods of the small scenario (SC-004). Returns false when a method takes more than
// kSc004LimitS; worst_s is the longest time. A method that places fewer than kSmallCount nails is printed
// in the table (its reason says why: the count cap, the minimum distance or the picture) and sets
// short_count; that is not a timing failure.
bool run_small(const placement::Raster &picture, double &worst_s, bool &short_count) {
    std::printf("\nsmall scenario (SC-004): %u nails, support %.0f x %.0f mm, minimum distance %.1f mm, "
                "mesh spacing %.1f mm\n",
                static_cast<unsigned int>(kSmallCount), kSmallSideMm, kSmallSideMm, kSmallDistanceMm,
                kSmallSpacingMm);
    print_header();
    bool ok = true;
    worst_s = 0.0;
    short_count = false;
    for (std::size_t i = 0; i < kMethodCount; ++i) {
        Probe probe;
        const std::string json = params_json(kMethods[i], kSmallCount, kSmallDistanceMm, kSmallSpacingMm);
        const Timed timed = timed_run(json, geometry_of(kMethods[i], kSmallSideMm, picture), probe);
        print_row(kMethods[i].label, timed);
        if (timed.seconds > worst_s)
            worst_s = timed.seconds;
        if (timed.result.report.placed < kSmallCount)
            short_count = true;
        if (timed.seconds > kSc004LimitS)
            ok = false;
    }
    return ok;
}

} // namespace

int main(int argc, char **argv) {
    std::uint32_t large_count = 100000;
    if (argc > 2) {
        std::fprintf(stderr, "usage: %s [count]\n", argv[0]);
        return 2;
    }
    if (argc == 2) {
        char *end = NULL;
        const unsigned long value = std::strtoul(argv[1], &end, 10);
        if (end == argv[1] || *end != '\0' || value < 5 || value > 100000) {
            std::fprintf(stderr, "count must be a number from 5 to 100000\n");
            return 2;
        }
        large_count = static_cast<std::uint32_t>(value);
    }
#ifdef NDEBUG
    std::printf("build: optimised (NDEBUG defined)\n");
#else
    std::printf("build: NOT optimised (NDEBUG not defined): the timings are not meaningful\n");
#endif
    try {
        const placement::Raster picture = make_picture();
        double large_gap_s = 0.0;
        run_large(large_count, picture, large_gap_s);
        double stop_latency_s = 0.0;
        const bool stop_ok = run_stops(large_count, picture, stop_latency_s);
        double small_worst_s = 0.0;
        bool short_count = false;
        const bool small_ok = run_small(picture, small_worst_s, short_count);

        std::printf("\nSC-004 time (%u nails in %.0f s or less, all methods): %s (slowest %.3f s)\n",
                    static_cast<unsigned int>(kSmallCount), kSc004LimitS, small_ok ? "PASS" : "FAIL",
                    small_worst_s);
        if (short_count)
            std::printf("SC-004 count: some methods placed fewer than %u nails (see the reason column)\n",
                        static_cast<unsigned int>(kSmallCount));
        else
            std::printf("SC-004 count: every method placed %u nails\n", static_cast<unsigned int>(kSmallCount));
        std::printf("SC-005 stop (answered in %.0f s or less, no nail kept): %s (slowest latency %.3f s)\n",
                    kSc005LimitS, stop_ok ? "PASS" : "FAIL", stop_latency_s);
        std::printf("SC-005 info (longest gap between two progress calls, large scenario): %.3f s; "
                    "not a window-freeze measure, the run must be off the UI thread\n",
                    large_gap_s);
        return (small_ok && stop_ok) ? 0 : 1;
    } catch (const std::exception &error) {
        std::fprintf(stderr, "benchmark failed: %s\n", error.what());
        return 2;
    }
}
