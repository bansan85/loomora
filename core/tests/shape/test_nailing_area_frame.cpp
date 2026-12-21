// The nailing area of a layout in the frame of the nails (shape.hpp, resolve_nailing_area_frame):
// the outline of resolve_nailing_area with its y negated. The outline is written y downwards, the
// frame of the placement and of the nails has y up; a nailing area taken without the change lies
// mirrored over the image (the nails follow the mirror image).
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "shape/shape.hpp"

namespace shape = loomora::shape;

TEST_CASE("shape.nailing_area_frame_is_the_outline_with_y_up", "[shape][nailing-area]") {
    // A heart is not symmetric about the horizontal axis: its tip is the lowest point on the screen (largest y).
    const char *json = "{\"shape\":\"heart\",\"width_mm\":200,\"height_mm\":160}";
    rapidjson::Document doc;
    shape::parse_text(json, std::strlen(json), doc);
    const std::vector<shape::Point> down = shape::resolve_nailing_area(doc, std::string());
    const std::vector<shape::Point> up = shape::resolve_nailing_area_frame(doc, std::string());
    REQUIRE(down.size() >= 3);
    REQUIRE(up.size() == down.size());

    std::size_t tip = 0;
    for (std::size_t i = 0; i < down.size(); ++i) {
        CHECK(up[i].x == down[i].x);
        CHECK(up[i].y == 0.0 - down[i].y);
        if (down[i].y > down[tip].y)
            tip = i;
    }
    // The tip is the lowest point of the outline in the shape (largest y) and the lowest point of
    // the nailing area, which is the one with the smallest y, in the frame.
    CHECK(down[tip].y > 0.0);
    CHECK(up[tip].y < 0.0);
    std::size_t lowest = 0;
    for (std::size_t i = 0; i < up.size(); ++i)
        if (up[i].y < up[lowest].y)
            lowest = i;
    CHECK(lowest == tip);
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
