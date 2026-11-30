// The zone of a layout in the frame of the nails (shape.hpp, resolve_zone_frame): the outline of resolve_zone with
// its y negated. The outline is written y downwards, the frame of the placement and of the nails has y up; a zone
// taken without the change lies mirrored over the picture (the nails follow the mirror image).
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "shape/shape.hpp"

namespace shape = loomora::shape;

TEST_CASE("shape.zone_frame_is_the_outline_with_y_up", "[shape][zone]") {
    // A heart is not symmetric about the horizontal axis: its tip is the lowest point on the screen (largest y).
    const char *json = "{\"shape\":\"heart\",\"width_mm\":200,\"height_mm\":160}";
    rapidjson::Document doc;
    shape::parse_text(json, std::strlen(json), doc);
    const std::vector<shape::Point> down = shape::resolve_zone(doc, std::string());
    const std::vector<shape::Point> up = shape::resolve_zone_frame(doc, std::string());
    REQUIRE(down.size() >= 3);
    REQUIRE(up.size() == down.size());

    std::size_t tip = 0;
    for (std::size_t i = 0; i < down.size(); ++i) {
        CHECK(up[i].x == down[i].x);
        CHECK(up[i].y == 0.0 - down[i].y);
        if (down[i].y > down[tip].y)
            tip = i;
    }
    // The tip is the lowest point of the outline in the shape (largest y) and the lowest point of the zone, which
    // is the one with the smallest y, in the frame.
    CHECK(down[tip].y > 0.0);
    CHECK(up[tip].y < 0.0);
    std::size_t lowest = 0;
    for (std::size_t i = 0; i < up.size(); ++i)
        if (up[i].y < up[lowest].y)
            lowest = i;
    CHECK(lowest == tip);
}
