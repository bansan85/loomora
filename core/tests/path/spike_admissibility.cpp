// Spike S-P1 (spec 006, research D6, plan step 8): time and memory of the admissibility build on a circular frame.
//
// Not registered with ctest. Usage: spike_admissibility <nails> [budget_s]
//   nails     number of nails, evenly spaced on a circle of radius 240 mm
//   budget_s  optional: stop the build after this many seconds of build time (0 or absent: full build)
//
// Layout (all lengths in millimetres, converted to micrometres): outline a 360-gon of radius 500 mm, two rectangular
// exclusions inside the nail circle, nails of radius 1 mm, string diameter 0.2 mm, minimum step 2 mm (the layout's
// minimum distance is not given by the requirements, so 2 mm is a value of this spike only).
//
// Output: build time (steady_clock, from the constructor to the last build_step), VmHWM (peak resident set size of
// the process, /proc/self/status) before and after the build, the table size in bits, and when the build is
// complete, the number of admissible entries (the candidates of the greedy, research D7) and the size of a
// candidate heap entry, to estimate the heap memory of the greedy (the heaps are not built here).
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#include "path/admissibility.hpp"
#include "path/geometry.hpp"

namespace {

using loomora::path::AdmissibilityInput;
using loomora::path::AdmissibilityTable;
using loomora::path::NailGeometry;
using loomora::path::Point;
using loomora::path::Rotation;

const double kPi = 3.14159265358979323846;

Point um(double x_mm, double y_mm) {
    Point p;
    p.x = static_cast<std::int64_t>(std::llround(x_mm * 1000.0));
    p.y = static_cast<std::int64_t>(std::llround(y_mm * 1000.0));
    return p;
}

// Layout of a candidate heap entry of research D7 (greedy.cpp, struct Candidate), field for field.
struct CandidateLayout {
    std::int64_t gain;
    std::size_t nail;
    Rotation rotation;
    Point leave;
    Point arrive;
    double length;
    double leave_angle;
    double arrive_angle;
};

AdmissibilityInput build_input(std::size_t nails) {
    AdmissibilityInput in;
    const int frame_vertices = 360;
    for (int k = 0; k < frame_vertices; ++k) {
        const double a = 2.0 * kPi * k / frame_vertices;
        in.region.outline.push_back(um(500.0 * std::cos(a), 500.0 * std::sin(a)));
    }
    std::vector<Point> hole_a;
    hole_a.push_back(um(-150.0, -20.0));
    hole_a.push_back(um(-110.0, -20.0));
    hole_a.push_back(um(-110.0, 20.0));
    hole_a.push_back(um(-150.0, 20.0));
    std::vector<Point> hole_b;
    hole_b.push_back(um(110.0, -20.0));
    hole_b.push_back(um(150.0, -20.0));
    hole_b.push_back(um(150.0, 20.0));
    hole_b.push_back(um(110.0, 20.0));
    in.region.exclusions.push_back(hole_a);
    in.region.exclusions.push_back(hole_b);
    for (std::size_t k = 0; k < nails; ++k) {
        const double a = 2.0 * kPi * static_cast<double>(k) / static_cast<double>(nails);
        NailGeometry n;
        n.centre = um(240.0 * std::cos(a), 240.0 * std::sin(a));
        n.radius = 1000;  // 1 mm, in micrometres
        in.nails.push_back(n);
    }
    in.string_diameter = 200;  // 0.2 mm
    in.min_step = 2000;        // 2 mm (spike value)
    return in;
}

// A field of /proc/self/status in kB (VmHWM: peak resident set size), or -1.
long status_kb(const char *key) {
    std::ifstream f("/proc/self/status");
    std::string line;
    const std::size_t len = std::strlen(key);
    while (std::getline(f, line)) {
        if (line.compare(0, len, key) == 0 && line.size() > len && line[len] == ':')
            return std::strtol(line.c_str() + len + 1, NULL, 10);
    }
    return -1;
}

} // namespace

int main(int argc, char **argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: %s <nails> [budget_s]\n", argv[0]);
        return 2;
    }
    const std::size_t n = static_cast<std::size_t>(std::strtoul(argv[1], NULL, 10));
    const double budget = argc > 2 ? std::atof(argv[2]) : 0.0;
    const std::size_t total_pairs = n * (n - 1) / 2;
    const std::size_t chunk = 1024;  // pairs per build_step call; the time budget is checked between calls

    const AdmissibilityInput input = build_input(n);
    const long hwm_before = status_kb("VmHWM");

    typedef std::chrono::steady_clock Clock;
    const Clock::time_point t0 = Clock::now();
    AdmissibilityTable *table = new AdmissibilityTable(input);
    std::size_t pairs_done = 0;
    bool done = false;
    while (!done) {
        done = table->build_step(chunk);
        pairs_done += chunk;
        if (budget > 0.0 && !done &&
            std::chrono::duration<double>(Clock::now() - t0).count() >= budget)
            break;
    }
    const double seconds = std::chrono::duration<double>(Clock::now() - t0).count();
    if (pairs_done > total_pairs)
        pairs_done = total_pairs;
    const long hwm_after = status_kb("VmHWM");
    const long rss_after = status_kb("VmRSS");

    std::printf("nails=%zu pairs_total=%zu pairs_done=%zu complete=%d\n", n, total_pairs, pairs_done, done ? 1 : 0);
    std::printf("build_seconds=%.3f\n", seconds);
    if (pairs_done > 0)
        std::printf("seconds_per_1000_pairs=%.4f\n", 1000.0 * seconds / static_cast<double>(pairs_done));
    std::printf("table_bits=0 (on demand: nothing is precomputed; 4 * n * n bits were the former table)\n");
    std::printf("candidate_entry_bytes=%zu\n", sizeof(CandidateLayout));
    std::printf("VmHWM_before_build_kB=%ld VmHWM_after_build_kB=%ld VmRSS_after_build_kB=%ld\n", hwm_before,
                hwm_after, rss_after);

    if (done) {
        std::size_t admissible = 0;
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = 0; j < n; ++j)
                for (int ri = 0; ri < 2; ++ri)
                    for (int rj = 0; rj < 2; ++rj)
                        if (i != j && table->admissible(i, static_cast<Rotation>(ri), j, static_cast<Rotation>(rj)))
                            ++admissible;
        std::printf("admissible_entries=%zu candidate_heap_upper_bytes=%zu\n", admissible,
                    admissible * sizeof(CandidateLayout));
    }
    delete table;
    return 0;
}
