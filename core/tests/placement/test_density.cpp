// Density field (spec 005, T045; research R7): rho = (1 - s) + s * d on the working grid. Checked here:
// the dependence on the darkness at 100 % (SC-006: the dark half gets at least twice the rho of the
// light half), the uniform field at 0 %, the formula between the two ends, the all-zero rule (a white
// image at 100 % gives rho 1 everywhere), the floor 0.02 for the radii, and the grid size of the box
// rule.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "placement/density.hpp"
#include "placement/grid.hpp"
#include "placement/prng.hpp"
#include "placement/raster.hpp"

using loomora::placement::DensityField;
using loomora::placement::Raster;
using loomora::placement::density_field;
using loomora::placement::density_for_radius;
using loomora::placement::kDensityFloor;

namespace {

// A raster of width x height pixels, all of the same luma.
Raster make_raster(std::uint32_t width, std::uint32_t height, std::uint8_t luma) {
    Raster raster;
    raster.width = width;
    raster.height = height;
    raster.luma.assign(static_cast<std::size_t>(width) * height, luma);
    return raster;
}

// An image of 8 by 2 pixels: the left four columns have luma dark, the right four have luma light.
Raster two_halves(std::uint8_t dark, std::uint8_t light) {
    Raster raster = make_raster(8, 2, dark);
    for (std::size_t y = 0; y < 2; ++y)
        for (std::size_t x = 4; x < 8; ++x)
            raster.luma[y * 8 + x] = light;
    return raster;
}

// Mean of the field over the columns [first, last), every row.
double mean_over_columns(const DensityField &field, std::uint32_t first, std::uint32_t last) {
    double sum = 0.0;
    std::size_t count = 0;
    for (std::uint32_t row = 0; row < field.height; ++row)
        for (std::uint32_t column = first; column < last; ++column) {
            sum += field.rho[static_cast<std::size_t>(row) * field.width + column];
            ++count;
        }
    return sum / static_cast<double>(count);
}

} // namespace

TEST_CASE("at density 100 % a dark image has a higher rho than a light one", "[placement][density]") {
    const DensityField dark = density_field(make_raster(4, 4, 0), 100.0);
    const DensityField light = density_field(make_raster(4, 4, 200), 100.0);
    // Both images are flat: no variation, so no_detail (R7 edge case); their rho values are kept.
    REQUIRE(dark.no_detail);
    REQUIRE(light.no_detail);
    REQUIRE(dark.rho[0] == Approx(1.0));
    REQUIRE(light.rho[0] == Approx(1.0 - 200.0 / 255.0));
    REQUIRE(dark.rho[0] > light.rho[0]);
    REQUIRE(dark.rho[0] >= 2.0 * light.rho[0]);
}

TEST_CASE("at density 100 % the dark half gets at least twice the rho of the light half (SC-006)",
          "[placement][density]") {
    // Dark half luma 40 (d = 0.843), light half luma 200 (d = 0.216): the ratio of means is about 3.9.
    const DensityField field = density_field(two_halves(40, 200), 100.0);
    REQUIRE(field.width == 8);
    REQUIRE(field.height == 2);
    const double dark_half = mean_over_columns(field, 0, 4);
    const double light_half = mean_over_columns(field, 4, 8);
    REQUIRE(dark_half >= 2.0 * light_half);
}

TEST_CASE("at density 0 % rho is 1 everywhere, whatever the image", "[placement][density]") {
    const DensityField halves = density_field(two_halves(0, 255), 0.0);
    REQUIRE_FALSE(halves.no_detail);
    for (double value : halves.rho)
        REQUIRE(value == 1.0);

    // A flat image gives no_detail at any density, the rho of 1 is kept.
    const DensityField white = density_field(make_raster(3, 2, 255), 0.0);
    REQUIRE(white.no_detail);
    for (double value : white.rho)
        REQUIRE(value == 1.0);
}

TEST_CASE("between the two ends rho is (1 - s) + s d", "[placement][density]") {
    // Density 50 %: luma 200 gives rho = 0.5 + 0.5 * (55 / 255); luma 255 (d = 0) gives 0.5.
    const DensityField mid = density_field(make_raster(2, 2, 200), 50.0);
    REQUIRE(mid.rho[0] == Approx(0.5 + 0.5 * (1.0 - 200.0 / 255.0)));
    // Both images are flat, so no_detail (R7 edge case).
    REQUIRE(mid.no_detail);

    const DensityField white = density_field(make_raster(2, 2, 255), 50.0);
    REQUIRE(white.rho[0] == Approx(0.5));
    REQUIRE(white.no_detail);
}

TEST_CASE("a white image at 100 % gives rho 1 everywhere and no_detail (all-zero rule)",
          "[placement][density]") {
    const DensityField field = density_field(make_raster(3, 2, 255), 100.0);
    REQUIRE(field.no_detail);
    REQUIRE(field.rho.size() == 6);
    for (double value : field.rho)
        REQUIRE(value == 1.0);
}

TEST_CASE("the floor 0.02 applies to the radii, and the field keeps its zeros", "[placement][density]") {
    REQUIRE(kDensityFloor == 0.02);
    REQUIRE(density_for_radius(0.0) == 0.02);
    REQUIRE(density_for_radius(0.01) == 0.02);
    REQUIRE(density_for_radius(0.5) == 0.5);
    REQUIRE(density_for_radius(1.0) == 1.0);

    // Dark left half, white right half, density 100 %: the white cells are 0 in the field (not all
    // zero, so no all-zero rule), and the floor is applied only where a radius is computed.
    const DensityField field = density_field(two_halves(0, 255), 100.0);
    REQUIRE_FALSE(field.no_detail);
    REQUIRE(field.rho[0] == 1.0);
    REQUIRE(field.rho[4] == 0.0);
    REQUIRE(density_for_radius(field.rho[4]) == 0.02);
}

TEST_CASE("the field is sampled on the working grid of the box rule", "[placement][density]") {
    // 2048 by 1030: box 2, so the grid is 1024 by 515.
    const DensityField wide = density_field(make_raster(2048, 1030, 77), 100.0);
    REQUIRE(wide.width == 1024);
    REQUIRE(wide.height == 515);
    REQUIRE(wide.rho.size() == static_cast<std::size_t>(1024) * 515);
    REQUIRE(wide.rho[0] == Approx(1.0 - 77.0 / 255.0));

    // 1025 by 1025: box 2, so the grid is 513 by 513, partial last row and column included.
    const DensityField square = density_field(make_raster(1025, 1025, 0), 100.0);
    REQUIRE(square.width == 513);
    REQUIRE(square.height == 513);
    REQUIRE(square.rho.size() == static_cast<std::size_t>(513) * 513);

    // At most 1024 by 1024: the image is its own grid.
    const DensityField own = density_field(make_raster(300, 200, 0), 100.0);
    REQUIRE(own.width == 300);
    REQUIRE(own.height == 200);

    // Each cell holds the mean of its box, rounded half up, before the darkness is taken: pairs
    // (255, 0) give luma 128 (127.5 rounded up), so the first cell has d = 1 - 128 / 255.
    Raster row = make_raster(2048, 1, 0);
    for (std::uint32_t x = 0; x < 1024; x += 2)
        row.luma[x] = 255;
    const DensityField pairs = density_field(row, 100.0);
    REQUIRE(pairs.width == 1024);
    REQUIRE(pairs.height == 1);
    REQUIRE(pairs.rho[0] == Approx(1.0 - 128.0 / 255.0));
}

// ---- The three placement methods (T047 to T049) ----

namespace {

using loomora::placement::DensityEnd;
using loomora::placement::DensityHooks;
using loomora::placement::DensityResult;
using loomora::placement::DistanceGrid;
using loomora::placement::FrameBox;
using loomora::placement::PointUm;
using loomora::placement::PoissonRadius;
using loomora::placement::Prng;
using loomora::placement::blue_noise;
using loomora::placement::poisson_disk;
using loomora::placement::voronoi_halftoning;

enum class Method { kBlue, kPoissonVariable, kPoissonConstant, kDartVariable, kDartConstant, kVoronoi };

const Method kAllMethods[] = {Method::kBlue,          Method::kPoissonVariable, Method::kPoissonConstant,
                              Method::kDartVariable,  Method::kDartConstant,    Method::kVoronoi};

// The frame of the tests: 10 by 5 mm, centred on the origin.
const FrameBox kFrame = {10.0, 5.0};

// A field of width by height cells, every rho equal to value.
DensityField flat_field(std::uint32_t width, std::uint32_t height, double value) {
    DensityField field;
    field.width = width;
    field.height = height;
    field.rho.assign(static_cast<std::size_t>(width) * height, value);
    field.no_detail = false;
    return field;
}

// The hooks of a run: accepts is the d_min test of Context::accepts (a DistanceGrid), add keeps the
// point, attempt is true for the first `limit` calls.
class Recorder {
  public:
    Recorder(std::int64_t d_um, std::uint64_t limit) : grid_(d_um), attempts_(0), limit_(limit) {}

    DensityHooks hooks() {
        DensityHooks h;
        h.accepts = [this](const PointUm &p) { return grid_.accepts(p.x, p.y); };
        h.add = [this](const PointUm &p) {
            grid_.insert(p.x, p.y, static_cast<std::uint32_t>(nails_.size()));
            nails_.push_back(p);
        };
        h.attempt = [this]() { return ++attempts_ <= limit_; };
        return h;
    }

    const std::vector<PointUm> &nails() const { return nails_; }
    std::uint64_t calls() const { return attempts_; }

  private:
    DistanceGrid grid_;
    std::vector<PointUm> nails_;
    std::uint64_t attempts_;
    std::uint64_t limit_;
};

struct Run {
    std::vector<PointUm> nails;
    DensityResult result;
    std::uint64_t calls; // calls of attempt()
};

Run run(Method method, const DensityField &field, const FrameBox &frame, std::int64_t d_um,
        std::uint32_t count, std::uint64_t seed, std::uint64_t attempts = 1000000) {
    Recorder recorder(d_um, attempts);
    Prng prng(seed);
    const DensityHooks hooks = recorder.hooks();
    Run out;
    switch (method) {
    case Method::kBlue:
        out.result = blue_noise(field, frame, d_um, count, prng, hooks);
        break;
    case Method::kPoissonVariable:
        out.result = poisson_disk(field, frame, d_um, count, PoissonRadius::kVariable, prng, hooks);
        break;
    case Method::kPoissonConstant:
        out.result = poisson_disk(field, frame, d_um, count, PoissonRadius::kConstant, prng, hooks);
        break;
    case Method::kDartVariable:
        out.result = poisson_dart_throwing(field, frame, d_um, count, PoissonRadius::kVariable, prng, hooks);
        break;
    case Method::kDartConstant:
        out.result = poisson_dart_throwing(field, frame, d_um, count, PoissonRadius::kConstant, prng, hooks);
        break;
    case Method::kVoronoi:
        out.result = voronoi_halftoning(field, frame, count, prng, hooks);
        break;
    }
    out.nails = recorder.nails();
    out.calls = recorder.calls();
    return out;
}

// True when two runs gave the same points in the same order.
bool same_points(const std::vector<PointUm> &a, const std::vector<PointUm> &b) {
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].x != b[i].x || a[i].y != b[i].y)
            return false;
    return true;
}

// True when every pair of points is at least d_um apart (squared integer distances).
bool all_apart(const std::vector<PointUm> &points, std::int64_t d_um) {
    for (std::size_t i = 0; i < points.size(); ++i)
        for (std::size_t j = i + 1; j < points.size(); ++j) {
            const std::int64_t dx = points[i].x - points[j].x;
            const std::int64_t dy = points[i].y - points[j].y;
            if (dx * dx + dy * dy < d_um * d_um)
                return false;
        }
    return true;
}

// Number of points on the left (x below zero) of the frame.
std::size_t count_left(const std::vector<PointUm> &points) {
    std::size_t left = 0;
    for (const PointUm &p : points)
        if (p.x < 0)
            ++left;
    return left;
}

} // namespace

TEST_CASE("each density method gives the same points for the same seed", "[placement][density]") {
    const DensityField field = flat_field(16, 8, 1.0);
    for (Method method : kAllMethods) {
        const Run first = run(method, field, kFrame, 500, 40, 7);
        const Run second = run(method, field, kFrame, 500, 40, 7);
        REQUIRE_FALSE(first.nails.empty());
        REQUIRE(same_points(first.nails, second.nails));
        REQUIRE(first.result.end == second.result.end);
    }
}

TEST_CASE("no two nails of a density method are closer than d_min", "[placement][density]") {
    // Left half rho 0.2, right half rho 1: the variable radius of the Poisson disk changes.
    DensityField field = flat_field(16, 8, 1.0);
    for (std::uint32_t row = 0; row < 8; ++row)
        for (std::uint32_t column = 0; column < 8; ++column)
            field.rho[row * 16 + column] = 0.2;
    for (Method method : kAllMethods) {
        const Run run_result = run(method, field, kFrame, 400, 60, 3);
        REQUIRE_FALSE(run_result.nails.empty());
        REQUIRE(all_apart(run_result.nails, 400));
        REQUIRE(run_result.result.placed == run_result.nails.size());
    }
}

TEST_CASE("the count of a density method never exceeds the request", "[placement][density]") {
    const DensityField field = flat_field(16, 8, 1.0);
    for (Method method : kAllMethods) {
        const Run run_result = run(method, field, kFrame, 200, 10, 11);
        REQUIRE(run_result.nails.size() <= 10);
        REQUIRE(run_result.result.placed == run_result.nails.size());
        // Plenty of room: every request is met.
        REQUIRE(run_result.nails.size() == 10);
    }
}

TEST_CASE("a density method places no nail where rho is zero", "[placement][density]") {
    // 4 by 2 cells: the left two columns (x below zero) have rho 0, the right two have rho 1.
    DensityField field = flat_field(4, 2, 1.0);
    for (std::uint32_t row = 0; row < 2; ++row)
        for (std::uint32_t column = 0; column < 2; ++column)
            field.rho[row * 4 + column] = 0.0;
    for (Method method : kAllMethods) {
        const Run run_result = run(method, field, kFrame, 500, 20, 5);
        REQUIRE_FALSE(run_result.nails.empty());
        for (const PointUm &p : run_result.nails)
            REQUIRE(p.x >= 0);
    }
}

TEST_CASE("a field with no positive rho gives no nail and no_room", "[placement][density]") {
    const DensityField field = flat_field(4, 4, 0.0);
    for (Method method : kAllMethods) {
        const Run run_result = run(method, field, kFrame, 500, 20, 2);
        REQUIRE(run_result.nails.empty());
        REQUIRE(run_result.result.placed == 0);
        REQUIRE(run_result.result.end == DensityEnd::kNoRoom);
    }
}

TEST_CASE("a uniform field spreads the nails over both halves of the frame",
          "[placement][density]") {
    const DensityField field = flat_field(16, 8, 1.0);
    for (Method method : kAllMethods) {
        // 120 nails: near the saturation of the Poisson disk here, so its cluster covers the frame.
        const Run run_result = run(method, field, kFrame, 500, 120, 9);
        const std::size_t left = count_left(run_result.nails);
        const std::size_t right = run_result.nails.size() - left;
        INFO("method " << static_cast<int>(method) << " left " << left << " right " << right);
        REQUIRE(left >= 5);
        REQUIRE(right >= 5);
    }
}

TEST_CASE("50 failed iterations end a rejection method with no_room", "[placement][density]") {
    // A frame of 1 by 1 mm holds only a few nails at 0.6 mm: the rejection methods run out of room.
    const FrameBox small = {1.0, 1.0};
    const DensityField field = flat_field(1, 1, 1.0);
    const Method rejection[] = {Method::kBlue, Method::kPoissonVariable, Method::kPoissonConstant,
                                Method::kDartVariable, Method::kDartConstant};
    for (Method method : rejection) {
        const Run run_result = run(method, field, small, 600, 100, 4);
        REQUIRE(run_result.result.end == DensityEnd::kNoRoom);
        REQUIRE(run_result.nails.size() < 100);
        REQUIRE(run_result.nails.size() >= 1);
        REQUIRE(all_apart(run_result.nails, 600));
    }
}

TEST_CASE("an attempt that asks to stop cancels a density method", "[placement][density]") {
    const DensityField field = flat_field(16, 8, 1.0);
    for (Method method : kAllMethods) {
        const Run run_result = run(method, field, kFrame, 500, 20, 1, 0);
        REQUIRE(run_result.result.end == DensityEnd::kCancelled);
        REQUIRE(run_result.nails.empty());
    }
}

TEST_CASE("the Voronoi check pass drops the sites that conflict", "[placement][density]") {
    // 200 sites in 1 by 1 mm at 0.3 mm: the Lloyd sites are closer than d_min, so some are dropped.
    const FrameBox small = {1.0, 1.0};
    const DensityField field = flat_field(16, 16, 1.0);
    const Run run_result = run(Method::kVoronoi, field, small, 300, 200, 6);
    REQUIRE(run_result.result.end == DensityEnd::kMinDistance);
    REQUIRE(run_result.nails.size() < 200);
    REQUIRE(all_apart(run_result.nails, 300));
}

TEST_CASE("an attempt that asks to stop cancels the Voronoi method at once",
          "[placement][density]") {
    // 10 000 cells, 3 000 sites: the second call of attempt() asks to stop, in the first Lloyd
    // step.
    const DensityField field = flat_field(100, 100, 1.0);
    const Run run_result = run(Method::kVoronoi, field, kFrame, 100, 3000, 5, 1);
    REQUIRE(run_result.result.end == DensityEnd::kCancelled);
    REQUIRE(run_result.nails.empty());
    REQUIRE(run_result.calls <= 3u);
}

TEST_CASE("the Voronoi method calls attempt() once per cell of a Lloyd step",
          "[placement][density]") {
    // One call before the first Lloyd step, then one per cell: the 1,000th call (the 999th cell of
    // the step) asks to stop, so the method stops inside its first Lloyd step (research R10).
    const DensityField field = flat_field(100, 100, 1.0);
    const Run run_result = run(Method::kVoronoi, field, kFrame, 100, 3000, 5, 999);
    REQUIRE(run_result.result.end == DensityEnd::kCancelled);
    REQUIRE(run_result.calls == 1000u);
}

// ---- The contour part of the density placement (T050) ----

namespace {

using loomora::placement::contour_density_placement;
using loomora::placement::ContourNailingAreaResult;
using loomora::placement::ContourPlacement;
using loomora::placement::Point;

// A closed square of the given side in millimetres, centred on (cx, cy).
std::vector<Point> square_mm(double cx, double cy, double side) {
    const double h = side / 2.0;
    const Point corners[] = {{cx - h, cy - h}, {cx + h, cy - h}, {cx + h, cy + h}, {cx - h, cy + h}};
    return std::vector<Point>(corners, corners + 4);
}

// The contour part of one run: a fresh set of hooks (minimum distance d_um, at most limit attempts).
ContourPlacement place_contours(const DensityField &field, std::int64_t d_um, std::uint32_t count,
                                const std::vector<std::vector<Point> > &contours,
                                double interior_area_mm2 = 0.0, double interior_mean_rho = 0.0,
                                std::uint64_t limit = 1000000) {
    Recorder recorder(d_um, limit);
    return contour_density_placement(field, kFrame, d_um, count, contours, interior_area_mm2,
                                     interior_mean_rho, recorder.hooks());
}

// The nails of a placement, nailing area after nailing area, in generation order.
std::vector<PointUm> nails_of(const ContourPlacement &placement) {
    std::vector<PointUm> all;
    for (const ContourNailingAreaResult &nailing_area : placement.contours)
        all.insert(all.end(), nailing_area.nails.begin(), nailing_area.nails.end());
    return all;
}

} // namespace

TEST_CASE("the shares of the nailing areas add up to the count, the interior included",
          "[placement][density]") {
    const DensityField field = flat_field(4, 4, 1.0);
    const std::vector<std::vector<Point> > contours = {square_mm(-2.5, 0.0, 4.0), square_mm(2.5, 0.0, 4.0)};
    const ContourPlacement placement = place_contours(field, 1000, 7, contours, 20.0, 1.0);
    std::uint32_t total = placement.interior_share;
    for (const ContourNailingAreaResult &nailing_area : placement.contours)
        total += nailing_area.share;
    REQUIRE(total == 7);
    REQUIRE(placement.interior_share > 0);
}

TEST_CASE("a remainder tie goes to the lower nailing area index", "[placement][density]") {
    // Two identical squares have the same expected count: the spare nail goes to the first one.
    const DensityField field = flat_field(4, 4, 1.0);
    const std::vector<std::vector<Point> > twins = {square_mm(-2.5, 0.0, 4.0), square_mm(2.5, 0.0, 4.0)};
    const ContourPlacement one = place_contours(field, 1000, 1, twins);
    REQUIRE(one.contours[0].share == 1);
    REQUIRE(one.contours[1].share == 0);
    const ContourPlacement three = place_contours(field, 1000, 3, twins);
    REQUIRE(three.contours[0].share == 2);
    REQUIRE(three.contours[1].share == 1);
}

TEST_CASE("the count above floor(L / d_min) is dropped, not placed", "[placement][density]") {
    // A square of 4 mm: L = 16 mm and d_min = 2 mm, so the cap is 8. Asked 20, the nailing area
    // makes at most 8 attempts: the limit of 8 attempts would cancel a run that placed more.
    const DensityField field = flat_field(4, 4, 1.0);
    const std::vector<std::vector<Point> > one = {square_mm(0.0, 0.0, 4.0)};
    const ContourPlacement placement = place_contours(field, 2000, 20, one, 0.0, 0.0, 8);
    REQUIRE(placement.contours[0].share == 20);
    REQUIRE(placement.contours[0].placed <= 8);
    REQUIRE(placement.contours[0].end != DensityEnd::kCancelled);
}

TEST_CASE("no two contour nails of a run are closer than d_min", "[placement][density]") {
    const DensityField field = flat_field(4, 4, 1.0);
    const std::vector<std::vector<Point> > contours = {square_mm(-2.5, 0.0, 4.0), square_mm(2.5, 0.0, 4.0)};
    const ContourPlacement placement = place_contours(field, 1000, 12, contours);
    const std::vector<PointUm> all = nails_of(placement);
    REQUIRE_FALSE(all.empty());
    REQUIRE(all_apart(all, 1000));
    for (const ContourNailingAreaResult &nailing_area : placement.contours)
        REQUIRE(nailing_area.placed == nailing_area.nails.size());
}

TEST_CASE("the same input gives the same contour nails", "[placement][density]") {
    const DensityField field = flat_field(4, 4, 1.0);
    const std::vector<std::vector<Point> > contours = {square_mm(-2.5, 0.0, 4.0), square_mm(2.5, 0.0, 4.0)};
    const ContourPlacement first = place_contours(field, 1000, 12, contours, 10.0, 1.0);
    const ContourPlacement second = place_contours(field, 1000, 12, contours, 10.0, 1.0);
    REQUIRE_FALSE(nails_of(first).empty());
    REQUIRE(same_points(nails_of(first), nails_of(second)));
    REQUIRE(first.interior_share == second.interior_share);
}

TEST_CASE("a contour with rho 0 all along it gets no nail", "[placement][density]") {
    // Columns 0 and 1 (x below 0) have rho 1, columns 2 and 3 have rho 0.
    DensityField field = flat_field(4, 4, 1.0);
    for (std::uint32_t row = 0; row < 4; ++row)
        for (std::uint32_t column = 2; column < 4; ++column)
            field.rho[row * 4 + column] = 0.0;
    const std::vector<Point> dark = square_mm(-3.0, 0.0, 2.0); // x in [-4, -2]: columns 0 and 1
    const std::vector<Point> white = square_mm(3.0, 0.0, 2.0); // x in [2, 4]: columns 2 and 3
    const std::vector<std::vector<Point> > both = {dark, white};
    const ContourPlacement placement = place_contours(field, 1000, 4, both);
    REQUIRE(placement.contours[0].placed > 0);
    REQUIRE(placement.contours[1].share == 0);
    REQUIRE(placement.contours[1].nails.empty());

    // Alone, the white contour has no expected count: no nailing area gets a nail.
    const std::vector<std::vector<Point> > white_only = {white};
    const ContourPlacement alone = place_contours(field, 1000, 4, white_only);
    REQUIRE(alone.contours[0].placed == 0);
    REQUIRE(alone.contours[0].nails.empty());
}

TEST_CASE("contour nails sit at the equal-mass quantiles of the contour", "[placement][density]") {
    // Uniform rho, a 4 mm square (perimeter 16 mm) from its first vertex (-2, -2): the 4 nails sit at 2,
    // 6, 10 and 14 mm of arc, that is (0, -2), (2, 0), (0, 2) and (-2, 0) mm.
    const DensityField field = flat_field(4, 4, 1.0);
    const std::vector<std::vector<Point> > one = {square_mm(0.0, 0.0, 4.0)};
    const ContourPlacement placement = place_contours(field, 1000, 4, one);
    const std::vector<PointUm> nails = nails_of(placement);
    REQUIRE(nails.size() == 4);
    const std::int64_t expected[4][2] = {{0, -2000}, {2000, 0}, {0, 2000}, {-2000, 0}};
    for (std::size_t k = 0; k < 4; ++k) {
        REQUIRE(nails[k].x == expected[k][0]);
        REQUIRE(nails[k].y == expected[k][1]);
    }
}

TEST_CASE("the shares follow the expected counts, so a denser contour gets more", "[placement][density]") {
    // Left half rho 1, right half rho 3. Two 8 mm perimeters, one in each half: E = mean_rho * L / d_min
    // gives 8 and 24, so 4 nails split 1 and 3.
    DensityField field = flat_field(4, 4, 1.0);
    for (std::uint32_t row = 0; row < 4; ++row)
        for (std::uint32_t column = 2; column < 4; ++column)
            field.rho[row * 4 + column] = 3.0;
    const std::vector<std::vector<Point> > halves = {square_mm(-3.0, 0.0, 2.0), square_mm(3.0, 0.0, 2.0)};
    const ContourPlacement placement = place_contours(field, 1000, 4, halves);
    REQUIRE(placement.contours[0].share == 1);
    REQUIRE(placement.contours[1].share == 3);
}

TEST_CASE("a cell with no placeable share has rho 0 at any density", "[placement][density]") {
    // The right half of the image is uncovered: its pixels give no nail (spec 007, data-model
    // geometry.crop). Its rho is 0 at 0, 20 and 100 %, and the placeable left half keeps a rho
    // above 0.
    Raster raster = make_raster(8, 2, 100);
    raster.placeable.assign(16, 255);
    for (std::size_t y = 0; y < 2; ++y)
        for (std::size_t x = 4; x < 8; ++x)
            raster.placeable[y * 8 + x] = 0;
    for (double percent : {0.0, 20.0, 100.0}) {
        INFO("density " << percent << " %");
        const DensityField field = density_field(raster, percent);
        REQUIRE(field.width == 8u);
        REQUIRE(field.height == 2u);
        for (std::uint32_t row = 0; row < field.height; ++row)
            for (std::uint32_t column = 0; column < field.width; ++column) {
                const double rho = field.rho[static_cast<std::size_t>(row) * field.width + column];
                if (column < 4)
                    CHECK(rho > 0.0);
                else
                    CHECK(rho == 0.0);
            }
    }
}
