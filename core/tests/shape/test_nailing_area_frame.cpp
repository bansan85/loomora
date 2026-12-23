// The nailing area of a layout (shape.hpp, resolve_nailing_area): the outline of the shape with y up,
// the frame of the placement and of the nails (spec 002 FR-015). It is the same frame as a support's
// outline, so no sign change is needed.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "shape/shape.hpp"

namespace shape = loomora::shape;

TEST_CASE("shape.nailing_area_is_the_outline_with_y_up", "[shape][nailing-area]") {
    // A heart is not symmetric about the horizontal axis: its tip is the lowest point (smallest y, Y up), on x = 0.
    const char *json = "{\"shape\":\"heart\",\"width_mm\":200,\"height_mm\":160}";
    rapidjson::Document doc;
    shape::parse_text(json, std::strlen(json), doc);
    const std::vector<shape::Point> area = shape::resolve_nailing_area(doc, std::string());
    REQUIRE(area.size() >= 3);

    std::size_t lowest = 0;
    for (std::size_t i = 0; i < area.size(); ++i)
        if (area[i].y < area[lowest].y)
            lowest = i;
    CHECK(std::fabs(area[lowest].x) < 1e-6);
    CHECK(area[lowest].y == Approx(-80.0).margin(1e-6));
}

// The nailing area of a layout takes the details of its shape as a support does: the petals of a
// clover and the exponent of a drop change the outline.
static bool same_outline(const std::vector<shape::Point> &a, const std::vector<shape::Point> &b) {
    if (a.size() != b.size())
        return false;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].x != b[i].x || a[i].y != b[i].y)
            return false;
    return true;
}

TEST_CASE("shape.nailing_area_reads_the_details_of_its_shape", "[shape][nailing-area]") {
    const char *three = "{\"shape\":\"clover\",\"width_mm\":200,\"height_mm\":200,\"petals\":3}";
    const char *five = "{\"shape\":\"clover\",\"width_mm\":200,\"height_mm\":200,\"petals\":5}";
    rapidjson::Document doc_three;
    rapidjson::Document doc_five;
    shape::parse_text(three, std::strlen(three), doc_three);
    shape::parse_text(five, std::strlen(five), doc_five);
    CHECK_FALSE(same_outline(shape::resolve_nailing_area(doc_three, std::string()),
                             shape::resolve_nailing_area(doc_five, std::string())));

    const char *drop_one = "{\"shape\":\"drop\",\"width_mm\":200,\"height_mm\":200,\"exponent\":1}";
    const char *drop_three =
        "{\"shape\":\"drop\",\"width_mm\":200,\"height_mm\":200,\"exponent\":3}";
    rapidjson::Document doc_drop_one;
    rapidjson::Document doc_drop_three;
    shape::parse_text(drop_one, std::strlen(drop_one), doc_drop_one);
    shape::parse_text(drop_three, std::strlen(drop_three), doc_drop_three);
    CHECK_FALSE(same_outline(shape::resolve_nailing_area(doc_drop_one, std::string()),
                             shape::resolve_nailing_area(doc_drop_three, std::string())));
}
