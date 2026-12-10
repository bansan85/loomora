// Shared zone of the compositions (spec 011, ADR 0044 point 2, ADR 0035 point 4): the nails of a zone are checked
// against the support with the offset of each composition that uses the zone. The zone nails are the same for every
// composition, and the offset of one composition does not change them for the others. Internal unit test of
// composition/fit.hpp, which takes the offset as an argument. Tagged [composition][shared-zone].
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

#include "composition/fit.hpp"
#include "format/limits.hpp"
#include "format/model/frame.hpp"
#include "format/model/layout.hpp"

namespace composition = loomora::composition;
namespace model = loomora::format::model;

namespace {

// The support of the tests: a 200 mm square centred on the origin, its edges at +-100 mm, counter-clockwise.
std::vector<model::Point> square_support() {
    std::vector<model::Point> outline;
    outline.push_back(model::Point(-100.0, -100.0));
    outline.push_back(model::Point(100.0, -100.0));
    outline.push_back(model::Point(100.0, 100.0));
    outline.push_back(model::Point(-100.0, 100.0));
    return outline;
}

// The zone of the tests: four nails stored relative to the centre of the support, one on each edge, in the order
// of their ids (1 at (100, 0) mm, 2 at (0, 100) mm, 3 at (-100, 0) mm, 4 at (0, -100) mm). Diameter 1.2 mm.
model::NailTable zone_nails() {
    const double xs[4] = {100.0, 0.0, -100.0, 0.0};
    const double ys[4] = {0.0, 100.0, 0.0, -100.0};
    model::NailTable nails;
    for (std::size_t i = 0; i < 4; ++i) {
        model::Nail nail;
        nail.id = static_cast<std::uint32_t>(i + 1);
        nail.x = xs[i];
        nail.y = ys[i];
        nail.diameter = 1.2;
        nails.add(nail);
    }
    return nails;
}

// The nails of a composition with the offset (x, y) in mm: every zone nail moved by the offset, as a table of its own.
model::NailTable shifted(const model::NailTable &zone, double offset_x_mm, double offset_y_mm) {
    model::NailTable moved;
    for (std::size_t i = 0; i < zone.size(); ++i) {
        model::Nail nail = zone.get(i);
        nail.x += offset_x_mm;
        nail.y += offset_y_mm;
        moved.add(nail);
    }
    return moved;
}

double tolerance_mm() { return loomora::format::limits().nail_in_frame_tolerance_mm; }

} // namespace

TEST_CASE("two compositions sharing a zone check its nails with their own offsets", "[composition][shared-zone]") {
    const std::vector<model::Point> support = square_support();
    const model::NailTable zone = zone_nails();
    // Offset zero: every nail fits. Offset +0.5 mm on x: nail 1 (at 100 mm) is 0.5 mm beyond its edge, index 0.
    // Offset -0.5 mm on x: nail 3 (at -100 mm) is 0.5 mm beyond its edge, index 2.
    CHECK(composition::first_nail_outside(support, zone, 0.0, 0.0, tolerance_mm()) == zone.size());
    CHECK(composition::first_nail_outside(support, zone, 0.5, 0.0, tolerance_mm()) == 0u);
    CHECK(composition::first_nail_outside(support, zone, -0.5, 0.0, tolerance_mm()) == 2u);
    // The check left the zone as it was: the offsets of the compositions do not change the zone nails.
    REQUIRE(zone.size() == 4u);
    CHECK(zone.x[0] == 100.0);
    CHECK(zone.y[1] == 100.0);
}

TEST_CASE("a composition checks the zone nails as if they were shifted by its offset", "[composition][shared-zone]") {
    const std::vector<model::Point> support = square_support();
    const model::NailTable zone = zone_nails();
    // Offsets from -1 mm to +1 mm on x, and on y in steps of 0.2 mm: the check with the offset gives the same answer as
    // the check of the zone nails moved by that offset, with no offset.
    for (int ix = -20; ix <= 20; ++ix) {
        for (int iy = -5; iy <= 5; ++iy) {
            const double ox = ix * 0.05;
            const double oy = iy * 0.2;
            INFO("offset " << ox << " mm, " << oy << " mm");
            const model::NailTable moved = shifted(zone, ox, oy);
            CHECK(composition::first_nail_outside(support, zone, ox, oy, tolerance_mm()) ==
                  composition::first_nail_outside(support, moved, 0.0, 0.0, tolerance_mm()));
        }
    }
}

TEST_CASE("a composition offset beyond the tolerance refuses a shared zone nail", "[composition][shared-zone]") {
    const std::vector<model::Point> support = square_support();
    const model::NailTable zone = zone_nails();
    // Nail 1 moved by 0.005 mm lies inside the 0.01 mm tolerance of the format. Moved by 0.02 mm it lies outside.
    CHECK(composition::first_nail_outside(support, zone, 0.005, 0.0, tolerance_mm()) == zone.size());
    CHECK(composition::first_nail_outside(support, zone, 0.02, 0.0, tolerance_mm()) == 0u);
    // A composition at offset zero, checked after that refusal, still accepts the zone.
    CHECK(composition::first_nail_outside(support, zone, 0.0, 0.0, tolerance_mm()) == zone.size());
}

TEST_CASE("a zone with no nail leaves no nail outside the support", "[composition][shared-zone]") {
    const model::NailTable empty;
    CHECK(composition::first_nail_outside(square_support(), empty, 3.0, -4.0, tolerance_mm()) == 0u);
}
