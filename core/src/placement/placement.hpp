// Placement of the nails (spec 005, T024; research R9 to R11; data-model.md sections 3 and 4): the
// dispatch by placement, the progress and the cancel of a run, the nails of a run in the module's
// own units (integer micrometers), the report, and the records of loomora_nail at the output
// boundary. The four methods (outline, edge, density, mesh) are plugged in through method_of() in
// placement.cpp: a method is a function that places nails through a Context. Until a method is
// implemented, its placement gives no nails and the reason no_nailing_area. Internal header, never
// installed.
#ifndef LOOMORA_PLACEMENT_PLACEMENT_HPP
#define LOOMORA_PLACEMENT_PLACEMENT_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "loomora.h"
#include "placement/geometry.hpp"
#include "placement/grid.hpp"
#include "placement/params.hpp"
#include "placement/raster.hpp"

namespace loomora {
namespace placement {

// The progress callback is called after every kProgressInterval candidate attempts and after every
// kProgressInterval accepted nails (research R10).
constexpr std::uint64_t kProgressInterval = 1000;

// Why fewer nails than requested were placed (data-model.md section 4). kNone: nothing was missing.
enum Reason {
    kNone = 0,
    kNoRoom,
    kMinDistance,
    kNoEdge,
    kNoDetail,
    kNoNailingArea,
    kOutsideNailingArea,
    kNoSingular
};

// Kind of a nail, as loomora_nail.kind (data-model.md section 4).
enum NailKind { kKindBoundary = 1, kKindExclusionBoundary = 2, kKindInterior = 3 };

// A nail in the module's units: integer micrometers in the frame convention (research R9). Only the
// output boundary turns them into millimeters.
struct PlacedNail {
    std::uint32_t kind; // NailKind
    std::int64_t x_um;
    std::int64_t y_um;
};

// The frame the placement works on, in millimeters, in the frame of the nails of the layout: the
// bounding box (width_mm by height_mm, centered on (centre_x_mm, centre_y_mm), the center of the
// support, which is minus the layout offset), the outline, the exclusion polygons, and the adjusted
// luminance raster (width 0 when the placement uses no image). The outline and the exclusions are
// in that same frame.
struct Geometry {
    double width_mm = 0.0;
    double height_mm = 0.0;
    double centre_x_mm = 0.0;
    double centre_y_mm = 0.0;
    std::vector<Point> outline;
    std::vector<std::vector<Point> > exclusions;
    Raster raster;
};

// Progress and cancel of one run (research R10). attempt() counts one candidate and calls the
// callback when kProgressInterval candidates or accepted nails have passed since its last call.
// finish() calls it once more at the end, unless nothing changed since its last call. The callback
// gets done = nails accepted and total = the requested count. A non-zero return cancels the run:
// attempt() and finish() then return false and no further call is made. A NULL callback is never
// called.
class Progress {
  public:
    Progress(loomora_progress_fn fn, void *user, std::uint64_t total);

    // Counts one candidate attempt. Returns false once the run must stop.
    bool attempt();

    // Counts one accepted nail.
    void accepted();

    // Ends the run. Returns false when the run was canceled.
    bool finish();

    bool cancelled() const { return cancelled_; }

  private:
    // Calls the callback now. Returns false when it asks to stop.
    bool call();

    loomora_progress_fn fn_;
    void *user_;
    std::uint64_t total_;
    std::uint64_t attempts_;
    std::uint64_t accepted_;
    std::uint64_t last_attempts_; // attempts and accepted nails at the last call
    std::uint64_t last_accepted_;
    bool called_;
    bool cancelled_;
};

// The state a method works with: the parameters, the geometry, the progress, the distance grid shared
// by all methods (research R9), the nails accepted so far in generation order, and the effective
// spacing of the mesh.
class Context {
  public:
    Context(const Params &params, const Geometry &geometry, Progress &progress);

    const Params &params() const { return params_; }
    const Geometry &geometry() const { return geometry_; }

    // Counts one candidate attempt. A method checks it after each attempt and returns when it is false.
    bool attempt() { return progress_.attempt(); }

    // True when (x_um, y_um) is at least the minimum distance away from every nail accepted so far
    // and from the support edge (clear_of_edge).
    bool accepts(std::int64_t x_um, std::int64_t y_um) const;

    // True when (x_um, y_um) is at least the minimum distance away from the outline of the support,
    // the physical edge before the clip to the nailing area. Always true when
    // params.support_edge_rule is false.
    bool clear_of_edge(std::int64_t x_um, std::int64_t y_um) const;

    // Keeps a nail of the given NailKind at (x_um, y_um), in generation order. The caller checks
    // accepts() first.
    void add_nail(std::uint32_t kind, std::int64_t x_um, std::int64_t y_um);

    const std::vector<PlacedNail> &nails() const { return nails_; }

    // Effective spacing of the mesh, in micrometers. It starts at the requested grid_spacing_mm.
    std::int64_t spacing_um() const { return spacing_um_; }
    void set_spacing_um(std::int64_t spacing_um) { spacing_um_ = spacing_um; }
    // Nails of the singular-point placement (FR-009): on the singular points, and on the shape outline (FR-007a).
    void set_singular_counts(std::uint32_t singular, std::uint32_t outline) {
        placed_singular_ = singular;
        placed_outline_ = outline;
    }
    std::uint32_t placed_singular() const { return placed_singular_; }
    std::uint32_t placed_outline() const { return placed_outline_; }
    // Shape sides that the Delaunay mode could not keep as constraints (ADR 0036), set by place_mesh.
    void set_dropped_constraint_sides(std::uint64_t dropped) { dropped_constraint_sides_ = dropped; }
    std::uint64_t dropped_constraint_sides() const { return dropped_constraint_sides_; }

  private:
    const Params &params_;
    const Geometry &geometry_;
    Progress &progress_;
    std::int64_t min_distance_um_; // the minimum distance, at least 1 micrometer
    DistanceGrid grid_;
    std::vector<PlacedNail> nails_;
    std::int64_t spacing_um_;
    std::uint32_t placed_singular_;
    std::uint32_t placed_outline_;
    std::uint64_t dropped_constraint_sides_;
};

// A placement method: it places nails with ctx.add_nail(), counts each candidate with ctx.attempt()
// and returns as soon as attempt() is false. It returns the reason of its run.
typedef Reason (*MethodFn)(Context &ctx);

// The report of a run (data-model.md section 4).
struct Report {
    std::uint32_t requested;
    std::uint32_t placed;
    Reason reason;
    bool has_spacing;        // mesh only
    std::int64_t spacing_um; // effective spacing, micrometers, when has_spacing
    Targets nailing_areas; // the nailing areas of the placement (nailing_areas_of, research R6; no
                           // stored targets member)
    std::uint32_t placed_outer;
    std::uint32_t placed_exclusions;
    std::uint32_t placed_interior;
    std::uint32_t placed_singular; // singular-point placement: nails on singular points (FR-009)
    std::uint32_t placed_outline;  // singular-point placement: nails on the shape outline (FR-007a)
    bool has_constraint_sides;     // mesh with contours only: dropped_constraint_sides is written in the report
    std::uint64_t dropped_constraint_sides; // mesh with contours: shape sides Delaunay could not keep (ADR 0036)
};

// The outcome of a run. A canceled run has no nails, and its report is not meaningful.
struct Result {
    bool cancelled;
    std::vector<PlacedNail> nails;
    Report report;
};

// The method of a placement, or NULL when that method is not implemented yet.
MethodFn method_of(Placement placement);

// The geometry of the nailing area of the layout: the outline clipped to the nailing area, the
// exclusion polygons, and the frame centered on the origin. The raster is not copied: the result has
// an empty raster, and the caller keeps the image of the geometry it gives.
Geometry geometry_in_nailing_area(const Geometry &geometry, const Params &params);

// Runs `method` for the parameters and the geometry, with the progress callback (research R10). A
// NULL method places no nails and gives the reason no_nailing_area. The run ends with one call of
// the progress callback (Progress::finish), so a cancel is seen there too.
Result run_method(const Params &params, const Geometry &geometry, MethodFn method,
                  loomora_progress_fn progress, void *user);

// Runs the method of params.placement (run_method with method_of).
Result place(const Params &params, const Geometry &geometry, loomora_progress_fn progress,
             void *user);

// The records of loomora_nail of a result (research R11): ids 1..N in generation order, x and y as
// k / 1000 mm, diameter diameter_mm, kind as placed, flags 0, the 2D fields 0.
std::vector<loomora_nail> to_records(const Result &result, double diameter_mm);

// The name of a reason, as the report writes it.
const char *reason_name(Reason reason);

// The report of data-model.md section 4 as compact JSON. effective_spacing_mm is written for the
// mesh only, and placed_per_nailing_area lists the nailing areas selected.
std::string report_json(const Report &report);

} // namespace placement
} // namespace loomora

#endif
