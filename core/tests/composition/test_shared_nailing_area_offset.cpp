// Shared nailing area of the compositions (spec 011, ADR 0044 point 2, ADR 0038): the nails of a
// nailing area are stored once, and the nailing area offset moves them for every composition that
// uses the nailing area. Internal unit test of composition/fit.hpp, which takes the nailing area
// offset as an argument. Tagged [composition][shared-nailing-area].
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

// The support of the tests: a 200 mm square centred on the origin, its edges at +-100 mm,
// counter-clockwise.
std::vector<model::Point> square_support() {
    std::vector<model::Point> outline;
    outline.push_back(model::Point(-100.0, -100.0));
    outline.push_back(model::Point(100.0, -100.0));
    outline.push_back(model::Point(100.0, 100.0));
    outline.push_back(model::Point(-100.0, 100.0));
    return outline;
}

// The nailing area of the tests: four nails stored relative to the centre of the support, one on
// each edge, in the order of their ids (1 at (100, 0) mm, 2 at (0, 100) mm, 3 at (-100, 0) mm, 4 at
// (0, -100) mm). Diameter 1.2 mm.
model::NailTable nailing_area_nails() {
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

// The nails of the nailing area moved by the offset (x, y) in mm, as a table of its own.
model::NailTable shifted(const model::NailTable &nailing_area, double offset_x_mm,
                         double offset_y_mm) {
    model::NailTable moved;
    for (std::size_t i = 0; i < nailing_area.size(); ++i) {
        model::Nail nail = nailing_area.get(i);
        nail.x += offset_x_mm;
        nail.y += offset_y_mm;
        moved.add(nail);
    }
    return moved;
}

double tolerance_mm() { return loomora::format::limits().nail_in_frame_tolerance_mm; }

} // namespace

TEST_CASE("two compositions on one nailing area share the nailing area nails shifted by the "
          "nailing area offset",
          "[composition][shared-nailing-area]") {
    const std::vector<model::Point> support = square_support();
    const model::NailTable nailing_area = nailing_area_nails();
    // The offset belongs to the nailing area, so both compositions pass the same offset. With
    // offset zero every nail fits. An offset of +0.5 mm on x moves nail 1 (at 100 mm) 0.5 mm beyond
    // its edge, index 0. An offset of -0.5 mm on x moves nail 3 (at -100 mm) 0.5 mm beyond its
    // edge, index 2.
    CHECK(composition::first_nail_outside(support, nailing_area, 0.0, 0.0, tolerance_mm()) ==
          nailing_area.size());
    CHECK(composition::first_nail_outside(support, nailing_area, 0.5, 0.0, tolerance_mm()) == 0u);
    CHECK(composition::first_nail_outside(support, nailing_area, -0.5, 0.0, tolerance_mm()) == 2u);
    // The first and the second composition get the same answer, equal to the check of the moved
    // nailing area nails.
    const std::size_t first_composition =
        composition::first_nail_outside(support, nailing_area, 0.5, 0.0, tolerance_mm());
    const std::size_t second_composition =
        composition::first_nail_outside(support, nailing_area, 0.5, 0.0, tolerance_mm());
    const model::NailTable moved = shifted(nailing_area, 0.5, 0.0);
    CHECK(second_composition == first_composition);
    CHECK(first_composition ==
          composition::first_nail_outside(support, moved, 0.0, 0.0, tolerance_mm()));
    // The check does not change the nailing area nails.
    REQUIRE(nailing_area.size() == 4u);
    CHECK(nailing_area.x[0] == 100.0);
    CHECK(nailing_area.y[1] == 100.0);
}

TEST_CASE("the nailing area offset moves every nailing area nail alike",
          "[composition][shared-nailing-area]") {
    const std::vector<model::Point> support = square_support();
    const model::NailTable nailing_area = nailing_area_nails();
    // Offsets from -1 mm to +1 mm on x, and on y in steps of 0.2 mm: the check with the nailing
    // area offset gives the same answer as the check of the nailing area nails moved by that
    // offset, at zero offset.
    for (int ix = -20; ix <= 20; ++ix) {
        for (int iy = -5; iy <= 5; ++iy) {
            const double ox = ix * 0.05;
            const double oy = iy * 0.2;
            INFO("offset " << ox << " mm, " << oy << " mm");
            const model::NailTable moved = shifted(nailing_area, ox, oy);
            CHECK(composition::first_nail_outside(support, nailing_area, ox, oy, tolerance_mm()) ==
                  composition::first_nail_outside(support, moved, 0.0, 0.0, tolerance_mm()));
        }
    }
}

TEST_CASE("a nailing area offset beyond the tolerance refuses a nailing area nail",
          "[composition][shared-nailing-area]") {
    const std::vector<model::Point> support = square_support();
    const model::NailTable nailing_area = nailing_area_nails();
    // Nail 1 moved by 0.005 mm lies inside the 0.01 mm tolerance of the format. Moved by 0.02 mm it
    // lies outside.
    CHECK(composition::first_nail_outside(support, nailing_area, 0.005, 0.0, tolerance_mm()) ==
          nailing_area.size());
    CHECK(composition::first_nail_outside(support, nailing_area, 0.02, 0.0, tolerance_mm()) == 0u);
    // The nailing area at zero offset is still accepted after that refusal.
    CHECK(composition::first_nail_outside(support, nailing_area, 0.0, 0.0, tolerance_mm()) ==
          nailing_area.size());
}

TEST_CASE("a nailing area with no nail leaves no nail outside the support",
          "[composition][shared-nailing-area]") {
    const model::NailTable empty;
    CHECK(composition::first_nail_outside(square_support(), empty, 3.0, -4.0, tolerance_mm()) ==
          0u);
}
