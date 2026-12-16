// The shape (outline) module of the functional UI (spec 004, T048): loomora_shape_resolve, _validate and
// _frame_json through the public C API only. The expected areas, centroids and bounding boxes are read from
// shape_reference.json, written by tools/gen_shape_vectors.py (Python, closed forms and a dense numeric
// integration of the ideal curves, no code of the library), so the test does not compare the library with
// itself. The reference file is found next to this source (__FILE__): an unreadable file fails the tests.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include <rapidjson/document.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "../../include/loomora.h"

namespace {

const char *const kShapes[12] = {"circle",  "ellipse", "rectangle", "square",  "regular_polygon", "heart",
                                 "drop",    "star",    "clover",    "clover_disk", "crescent",    "free"};

struct Outline {
    int32_t rc;
    size_t count;
    std::vector<double> xy; // x, y pairs
};

// The parameters of a shape of the 200 x 200 mm default size; the members of `extra` (the text of the
// members of an object, without its braces) replace the default ones of the same name or are added.
std::string params(const std::string &shape, const std::string &extra = std::string()) {
    std::string base = "{\"shape\":\"" + shape + "\"";
    if (shape == "free")
        base += ",\"polyline\":[[0,0],[60,0],[60,20],[20,20],[20,80],[0,80]]";
    else
        base += ",\"width_mm\":200,\"height_mm\":200";
    base += "}";
    if (extra.empty())
        return base;
    rapidjson::Document d;
    d.Parse(base.c_str());
    rapidjson::Document e;
    e.Parse(("{" + extra + "}").c_str());
    REQUIRE(!e.HasParseError());
    for (rapidjson::Value::MemberIterator it = e.MemberBegin(); it != e.MemberEnd(); ++it) {
        rapidjson::Value::MemberIterator found = d.FindMember(it->name);
        if (found != d.MemberEnd()) {
            found->value.CopyFrom(it->value, d.GetAllocator());
        } else {
            rapidjson::Value name(it->name, d.GetAllocator());
            rapidjson::Value value(it->value, d.GetAllocator());
            d.AddMember(name, value, d.GetAllocator());
        }
    }
    rapidjson::StringBuffer buf;
    rapidjson::Writer<rapidjson::StringBuffer> w(buf);
    d.Accept(w);
    return std::string(buf.GetString(), buf.GetSize());
}

Outline resolve(const std::string &json) {
    Outline o;
    o.count = 0;
    o.rc = loomora_shape_resolve(json.c_str(), nullptr, 0, &o.count);
    if (o.rc == LOOMORA_ERR_CAPACITY) {
        o.xy.assign(2 * o.count + 2, 0.0);
        size_t again = 0;
        o.rc = loomora_shape_resolve(json.c_str(), &o.xy[0], o.count, &again);
        REQUIRE(again == o.count);
        o.xy.resize(2 * o.count);
    }
    return o;
}

// The text of the first issue of a report, "" without one.
std::string first_message(loomora_report *r) {
    if (r == nullptr || loomora_report_count(r) < 1)
        return std::string();
    const int64_t n = loomora_report_text(r, 0, 3, nullptr, 0);
    REQUIRE(n >= 0);
    std::string s(static_cast<size_t>(n), '\0');
    REQUIRE(loomora_report_text(r, 0, 3, reinterpret_cast<uint8_t *>(&s[0]), s.size()) == n);
    return s;
}

struct Validation {
    int32_t rc;
    int64_t errors;
    std::string message;
};

Validation validate(const std::string &json) {
    Validation v;
    loomora_report *r = nullptr;
    v.rc = loomora_shape_validate(json.c_str(), &r);
    REQUIRE(r != nullptr);
    v.errors = loomora_report_error_count(r);
    v.message = first_message(r);
    loomora_report_free(r);
    return v;
}

std::string frame_json(const std::string &json, int64_t *rc = nullptr) {
    const int64_t n = loomora_shape_frame_json(json.c_str(), nullptr, 0);
    if (rc != nullptr)
        *rc = n;
    if (n < 0)
        return std::string();
    std::string s(static_cast<size_t>(n), '\0');
    REQUIRE(loomora_shape_frame_json(json.c_str(), reinterpret_cast<uint8_t *>(&s[0]), s.size()) == n);
    return s;
}

struct Moments {
    double area, cx, cy, minx, miny, maxx, maxy;
};

// Shoelace area (absolute), centroid and bounding box of a polygon.
Moments moments_of(const std::vector<double> &xy) {
    Moments m;
    const size_t n = xy.size() / 2;
    double a = 0, sx = 0, sy = 0;
    m.minx = m.maxx = xy[0];
    m.miny = m.maxy = xy[1];
    for (size_t i = 0; i < n; ++i) {
        const double x0 = xy[2 * i], y0 = xy[2 * i + 1];
        const double x1 = xy[2 * ((i + 1) % n)], y1 = xy[2 * ((i + 1) % n) + 1];
        const double cross = x0 * y1 - x1 * y0;
        a += cross;
        sx += (x0 + x1) * cross;
        sy += (y0 + y1) * cross;
        m.minx = std::min(m.minx, x0);
        m.maxx = std::max(m.maxx, x0);
        m.miny = std::min(m.miny, y0);
        m.maxy = std::max(m.maxy, y0);
    }
    a *= 0.5;
    m.cx = sx / (6 * a);
    m.cy = sy / (6 * a);
    m.area = std::fabs(a);
    return m;
}

// A closed polyline: at least 3 points, every coordinate finite, no two equal consecutive points (the
// last one is not a copy of the first), and an area.
void check_closed_finite(const std::vector<double> &xy) {
    const size_t n = xy.size() / 2;
    REQUIRE(n >= 3);
    for (size_t i = 0; i < xy.size(); ++i)
        REQUIRE(std::isfinite(xy[i]));
    for (size_t i = 0; i < n; ++i) {
        const size_t j = (i + 1) % n;
        INFO("edge " << i);
        CHECK((xy[2 * i] != xy[2 * j] || xy[2 * i + 1] != xy[2 * j + 1]));
    }
    CHECK(moments_of(xy).area > 0);
}

std::string reference_path() {
    const std::string file = __FILE__;
    const size_t slash = file.find_last_of("/\\");
    return (slash == std::string::npos ? std::string() : file.substr(0, slash + 1)) + "shape_reference.json";
}

std::string to_text(const rapidjson::Value &v) {
    rapidjson::StringBuffer buf;
    rapidjson::Writer<rapidjson::StringBuffer> w(buf);
    v.Accept(w);
    return std::string(buf.GetString(), buf.GetSize());
}

} // namespace

TEST_CASE("shape.resolve_matches_the_independent_reference", "[shape]") {
    std::ifstream in(reference_path().c_str(), std::ios::binary);
    REQUIRE(in.is_open());
    std::stringstream ss;
    ss << in.rdbuf();
    rapidjson::Document ref;
    ref.Parse(ss.str().c_str());
    REQUIRE(!ref.HasParseError());
    const double centroid_tol = ref["tolerances"]["centroid_fraction_of_larger_side"].GetDouble();
    const double bbox_tol = ref["tolerances"]["bbox_mm"].GetDouble();
    const rapidjson::Value &cases = ref["cases"];
    REQUIRE(cases.IsArray());
    REQUIRE(cases.Size() >= 40);
    std::vector<std::string> seen; // the shapes the reference covers
    for (rapidjson::SizeType i = 0; i < cases.Size(); ++i) {
        const rapidjson::Value &c = cases[i];
        const std::string name = c["name"].GetString();
        const std::string shape = c["params"]["shape"].GetString();
        seen.push_back(shape);
        INFO("case " << name);
        const Outline o = resolve(to_text(c["params"]));
        REQUIRE(o.rc == 0);
        check_closed_finite(o.xy);
        const Moments m = moments_of(o.xy);
        const double area = c["area_mm2"].GetDouble();
        CHECK(std::fabs(m.area - area) <= c["area_tolerance_rel"].GetDouble() * area);
        const double w = c["width_mm"].GetDouble(), h = c["height_mm"].GetDouble();
        const double larger = std::max(w, h);
        CHECK(std::fabs(m.cx - c["centroid_mm"][0].GetDouble()) <= centroid_tol * larger);
        CHECK(std::fabs(m.cy - c["centroid_mm"][1].GetDouble()) <= centroid_tol * larger);
        CHECK(std::fabs(m.minx - c["bbox_mm"][0].GetDouble()) <= bbox_tol);
        CHECK(std::fabs(m.miny - c["bbox_mm"][1].GetDouble()) <= bbox_tol);
        CHECK(std::fabs(m.maxx - c["bbox_mm"][2].GetDouble()) <= bbox_tol);
        CHECK(std::fabs(m.maxy - c["bbox_mm"][3].GetDouble()) <= bbox_tol);
    }
    for (int k = 0; k < 12; ++k) {
        bool found = false;
        for (size_t s = 0; s < seen.size(); ++s)
            found = found || seen[s] == kShapes[k];
        INFO("shape " << kShapes[k]);
        CHECK(found);
    }
}

TEST_CASE("shape.each_of_the_twelve_shapes_resolves_to_a_closed_finite_polyline", "[shape]") {
    for (int k = 0; k < 12; ++k) {
        INFO("shape " << kShapes[k]);
        const Outline o = resolve(params(kShapes[k]));
        REQUIRE(o.rc == 0);
        check_closed_finite(o.xy);
        const Validation v = validate(params(kShapes[k]));
        CHECK(v.rc == 0);
        CHECK(v.errors == 0);
    }
}

TEST_CASE("shape.the_resolved_bounding_box_is_centred_on_the_origin", "[shape]") {
    // a regular shape is square (the shorter side), the others fill the box; y points down
    const Outline circle = resolve(params("circle", "\"width_mm\":300"));
    REQUIRE(circle.rc == 0);
    Moments m = moments_of(circle.xy);
    CHECK(m.maxx - m.minx == Approx(200).margin(1e-5));
    CHECK(m.maxy - m.miny == Approx(200).margin(1e-5));
    const Outline heart = resolve(params("heart", "\"width_mm\":300"));
    REQUIRE(heart.rc == 0);
    m = moments_of(heart.xy);
    CHECK(m.maxx - m.minx == Approx(300).margin(1e-5));
    CHECK(m.maxy - m.miny == Approx(200).margin(1e-5));
    CHECK(m.minx == Approx(-150).margin(1e-5));
    CHECK(m.miny == Approx(-100).margin(1e-5));
    // the lobes of the heart are at the top of the screen: the cleft (a point at x = 0) is above the tip
    double top_at_zero = 1e9, bottom_at_zero = -1e9;
    for (size_t i = 0; i < heart.xy.size() / 2; ++i)
        if (std::fabs(heart.xy[2 * i]) < 1e-6) {
            top_at_zero = std::min(top_at_zero, heart.xy[2 * i + 1]);
            bottom_at_zero = std::max(bottom_at_zero, heart.xy[2 * i + 1]);
        }
    CHECK(top_at_zero < bottom_at_zero);
    CHECK(bottom_at_zero == Approx(100).margin(1e-5)); // the tip, at the bottom
    CHECK(top_at_zero > -100 + 20);                    // the cleft, below the top of the lobes
}

TEST_CASE("shape.parameters_out_of_range_are_refused_with_the_field_name", "[shape]") {
    struct Row {
        std::string json;
        std::string field;
        bool resolve_refuses;
    };
    const std::string c = "\"width_mm\":200,\"height_mm\":200";
    const std::string cr = "{\"shape\":\"crescent\"," + c; // a crescent, to be closed by the row
    const std::string line = "[[0,0],[60,0],[60,20],[20,20],[20,80],[0,80]]";
    const Row rows[] = {
        {params("circle", "\"width_mm\":9.999"), "width_mm", true},
        {params("circle", "\"width_mm\":2000.001"), "width_mm", true},
        {params("circle", "\"height_mm\":9.999"), "height_mm", true},
        {params("circle", "\"height_mm\":2000.001"), "height_mm", true},
        {params("circle", "\"width_mm\":-5"), "width_mm", true},
        {params("circle", "\"width_mm\":\"wide\""), "width_mm", true},
        {"{\"shape\":\"circle\",\"height_mm\":200}", "width_mm", true},
        {"{\"shape\":\"circle\",\"width_mm\":200}", "height_mm", true},
        {params("regular_polygon", "\"sides\":2"), "sides", true},
        {params("regular_polygon", "\"sides\":51"), "sides", true},
        {params("regular_polygon", "\"sides\":5.5"), "sides", true},
        {params("regular_polygon", "\"sides\":\"five\""), "sides", true},
        {params("star", "\"points\":3"), "points", true},
        {params("star", "\"points\":51"), "points", true},
        {params("star", "\"inner_percent\":0.99"), "inner_percent", true},
        {params("star", "\"inner_percent\":99.01"), "inner_percent", true},
        {params("clover", "\"petals\":2"), "petals", true},
        {params("clover", "\"petals\":1"), "petals", true},
        {params("clover", "\"petals\":21"), "petals", true},
        {params("clover", "\"petals\":5,\"form\":\"other\""), "form", true},
        {params("clover", "\"petals\":5,\"form\":\"Central_disk\""), "form", true},
        {params("clover", "\"form\":5"), "form", true},
        {params("clover", "\"petals\":5,\"petal_width_percent\":0"), "petal_width_percent", true},
        {params("clover", "\"petals\":5,\"petal_width_percent\":100.01"), "petal_width_percent", true},
        {params("clover", "\"petals\":5,\"petal_width_percent\":\"wide\""), "petal_width_percent", true},
        {params("clover_disk", "\"petals\":2"), "petals", true},
        {params("clover_disk", "\"petals\":21"), "petals", true},
        {params("clover_disk", "\"petals\":5,\"disc_percent\":0.99"), "disc_percent", true},
        {params("clover_disk", "\"petals\":5,\"disc_percent\":99.01"), "disc_percent", true},
        {params("clover_disk", "\"petals\":5,\"petal_width_percent\":0"), "petal_width_percent", true},
        {params("clover-disk", "\"petals\":5"), "shape", true},
        {params("clover_disks", "\"petals\":5"), "shape", true},
        {params("central_disk", "\"petals\":5"), "shape", true},
        {params("crescent", "\"crescent_percent\":9.99"), "crescent_percent", true},
        {params("crescent", "\"crescent_percent\":100.01"), "crescent_percent", true},
        {params("crescent", "\"offset_percent\":-0.01"), "offset_percent", true},
        {params("crescent", "\"offset_percent\":100.01"), "offset_percent", true},
        {params("crescent", "\"crescent_percent\":60,\"offset_percent\":40"), "offset_percent", true},
        {params("crescent", "\"crescent_percent\":100,\"offset_percent\":0"), "offset_percent", true},
        {params("rectangle", "\"corner_percent\":-0.1"), "corner_percent", true},
        {params("rectangle", "\"corner_percent\":50.1"), "corner_percent", true},
        {params("square", "\"corner_percent\":50.1"), "corner_percent", true},
        {params("drop", "\"exponent\":0.49"), "exponent", true},
        {params("drop", "\"exponent\":50.01"), "exponent", true},
        {"{\"width_mm\":200,\"height_mm\":200}", "shape", true},
        {params("hexagon"), "shape", true},
        {"{\"shape\":7,\"width_mm\":200,\"height_mm\":200}", "shape", true},
        {"{\"shape\":\"free\"}", "polyline", true},
        {"{\"shape\":\"free\",\"polyline\":[[0,0],[10,0]]}", "polyline", true},
        {"{\"shape\":\"free\",\"polyline\":[[0,0],[10,0],[5]]}", "polyline[2]", true},
        {"{\"shape\":\"free\",\"polyline\":[[0,0],[10,0],[\"a\",5]]}", "polyline[2][0]", true},
        {"{\"shape\":\"free\",\"polyline\":[[0,0],[10,0],[20,0]]}", "polyline", true},
        {"{\"shape\":\"free\",\"polyline\":[[0,0],[0,10],[0,20]],\"width_mm\":100,\"height_mm\":100}",
         "polyline", true},
        {"{\"shape\":\"free\",\"polyline\":" + line + ",\"width_mm\":50}", "height_mm", true},
        {"{\"shape\":\"free\",\"polyline\":" + line + ",\"width_mm\":5,\"height_mm\":50}", "width_mm", true},
        {params("circle", "\"name\":7"), "name", false},
        {params("circle", "\"name\":\"" + std::string(257, 'n') + "\""), "name", false},
        {params("circle", "\"background\":\"red\""), "background", false},
        {params("circle", "\"background\":\"#12345\""), "background", false},
        {params("circle", "\"exclusions\":{}"), "exclusions", false},
        {params("circle", "\"exclusions\":[7]"), "exclusions[0]", false},
        {params("circle", "\"exclusions\":[{\"shape\":\"circle\",\"width_mm\":20,\"height_mm\":20,"
                          "\"x_mm\":\"left\"}]"),
         "exclusions[0].x_mm", false},
        {params("circle", "\"exclusions\":[{\"shape\":\"circle\",\"width_mm\":20,\"height_mm\":20},"
                          "{\"shape\":\"star\",\"width_mm\":20,\"height_mm\":20,\"points\":13}]"),
         "exclusions[1].points", false},
        {"[1,2]", "json", true},
        {cr + ",\"crescent_percent\":50}", "offset_percent", true},
    };
    for (size_t i = 0; i < sizeof(rows) / sizeof(rows[0]); ++i) {
        const Row &row = rows[i];
        INFO("row " << i << ": " << row.json.substr(0, 160));
        const Validation v = validate(row.json);
        CHECK(v.rc == LOOMORA_ERR_INVALID_ITEM);
        CHECK(v.errors >= 1);
        CHECK(v.message.compare(0, row.field.size() + 1, row.field + ":") == 0);
        CHECK(v.message.size() > row.field.size() + 2);
        int64_t rc = 0;
        frame_json(row.json, &rc);
        CHECK(rc == LOOMORA_ERR_INVALID_ITEM);
        if (row.resolve_refuses) {
            size_t count = 99;
            double sentinel[2] = {7.0, 7.0};
            CHECK(loomora_shape_resolve(row.json.c_str(), sentinel, 1, &count) == LOOMORA_ERR_INVALID_ITEM);
            CHECK(sentinel[0] == 7.0);
            CHECK(sentinel[1] == 7.0);
        } else {
            CHECK(resolve(row.json).rc == 0); // the outline itself is fine
        }
    }
}

TEST_CASE("shape.parameters_at_both_ends_of_the_ranges_are_accepted", "[shape]") {
    const std::string ok[] = {
        params("circle", "\"width_mm\":10,\"height_mm\":10"),
        params("circle", "\"width_mm\":2000,\"height_mm\":2000"),
        params("regular_polygon", "\"sides\":3"),
        params("regular_polygon", "\"sides\":50"),
        params("star", "\"points\":4,\"inner_percent\":1"),
        params("star", "\"points\":50,\"inner_percent\":99"),
        params("clover", "\"petals\":3"),
        params("clover", "\"petals\":4"),
        params("clover", "\"petals\":5,\"petal_width_percent\":1"),
        params("clover", "\"petals\":5,\"petal_width_percent\":100"),
        params("clover_disk", "\"petals\":3"),
        params("clover_disk", "\"petals\":5"),
        params("clover_disk", "\"petals\":20"),
        params("clover_disk", "\"petals\":5,\"disc_percent\":1"),
        params("clover_disk", "\"petals\":5,\"disc_percent\":99"),
        params("crescent", "\"crescent_percent\":10,\"offset_percent\":100"),
        params("crescent", "\"crescent_percent\":100,\"offset_percent\":100"),
        params("crescent", "\"crescent_percent\":100,\"offset_percent\":0.5"),
        params("rectangle", "\"corner_percent\":0"),
        params("rectangle", "\"corner_percent\":50"),
        params("square", "\"corner_percent\":50"),
        params("drop", "\"exponent\":0.5"),
        params("drop", "\"exponent\":4"),
        params("drop", "\"exponent\":50"),
        params("circle", "\"name\":\"" + std::string(256, 'n') + "\",\"background\":\"#aB09fF\""),
        // the members of the other shapes are ignored, whatever their value
        params("circle", "\"sides\":99,\"points\":0,\"exponent\":-3,\"petals\":\"x\",\"form\":7"),
    };
    for (size_t i = 0; i < sizeof(ok) / sizeof(ok[0]); ++i) {
        INFO("row " << i << ": " << ok[i].substr(0, 160));
        const Outline o = resolve(ok[i]);
        REQUIRE(o.rc == 0);
        check_closed_finite(o.xy);
        const Validation v = validate(ok[i]);
        CHECK(v.rc == 0);
        CHECK(v.errors == 0);
        int64_t rc = 0;
        frame_json(ok[i], &rc);
        CHECK(rc > 0);
    }
}

namespace {

// The radius of the ideal clover of `petals` petals at polar angle t (loomora_shape.h): the largest petal, and for
// the central disc at least one third of the radius.
double clover_radius(int petals, bool central_disk, double t) {
    const double pi = 3.14159265358979323846;
    const double alpha = pi / (2 * petals);
    const double cot = std::cos(alpha) / std::sin(alpha);
    double rho = 0;
    for (int k = 0; k < petals; ++k) {
        const double x = t - 2 * pi * k / petals;
        rho = std::max(rho, std::cos(x) - cot * std::fabs(std::sin(x)));
    }
    return central_disk ? std::max(rho, 1.0 / 3) : rho;
}

// The width / height ratio of the ideal clover, from its outline sampled densely with every tip among the samples.
// The outline is stretched to its box, so a box of this ratio scales it uniformly and keeps its distances in proportion.
double clover_aspect(int petals, bool central_disk) {
    const double pi = 3.14159265358979323846;
    const int steps = petals * (20000 / petals);
    double min_x = 1e9, max_x = -1e9, min_y = 1e9, max_y = -1e9;
    for (int i = 0; i < steps; ++i) {
        const double t = 2 * pi * i / steps;
        const double r = clover_radius(petals, central_disk, t);
        const double x = r * std::cos(t), y = r * std::sin(t);
        min_x = std::min(min_x, x);
        max_x = std::max(max_x, x);
        min_y = std::min(min_y, y);
        max_y = std::max(max_y, y);
    }
    return (max_x - min_x) / (max_y - min_y);
}

// The parameters of a clover of `petals` petals ("clover" or "clover_disk"), in a box that keeps the ideal shape in proportion.
std::string clover_params(int petals, const char *shape) {
    const bool disk = std::string(shape) == "clover_disk";
    return params(shape, "\"petals\":" + std::to_string(petals) + ",\"width_mm\":" +
                             std::to_string(200 * clover_aspect(petals, disk)) + ",\"height_mm\":200");
}

// The smallest and the largest distance from (cx, cy) of the points of the outline.
void distance_range(const std::vector<double> &xy, double cx, double cy, double &smallest, double &largest) {
    smallest = 1e9;
    largest = 0;
    for (size_t i = 0; i < xy.size() / 2; ++i) {
        const double d = std::hypot(xy[2 * i] - cx, xy[2 * i + 1] - cy);
        smallest = std::min(smallest, d);
        largest = std::max(largest, d);
    }
}

// The number of petals of the outline seen from (cx, cy): the runs of points that lie farther from the centre than the
// nearest point by more than 1 % of the largest distance. A clover has one run per petal; the central disc of
// clover_disk, which is a plateau, is below the level and makes no run.
size_t count_radial_peaks(const std::vector<double> &xy, double cx, double cy) {
    const size_t n = xy.size() / 2;
    std::vector<double> d(n);
    double largest = 0, smallest = 1e9;
    for (size_t i = 0; i < n; ++i) {
        d[i] = std::hypot(xy[2 * i] - cx, xy[2 * i + 1] - cy);
        largest = std::max(largest, d[i]);
        smallest = std::min(smallest, d[i]);
    }
    const double level = smallest + 0.01 * largest;
    size_t runs = 0;
    for (size_t i = 0; i < n; ++i) {
        const bool above = d[i] > level;
        const bool was_above = d[(i + n - 1) % n] > level;
        if (above && !was_above)
            ++runs;
    }
    return runs;
}

} // namespace

TEST_CASE("shape.clover_has_one_peak_per_petal_in_both_shapes", "[shape]") {
    // the distances from the centre of the outline have one local maximum per petal, whatever the shape
    for (int petals = 3; petals <= 20; ++petals) {
        for (const char *shape : {"clover", "clover_disk"}) {
            INFO("petals " << petals << ", shape " << shape);
            const Outline o = resolve(clover_params(petals, shape));
            REQUIRE(o.rc == 0);
            const Moments m = moments_of(o.xy);
            CHECK(count_radial_peaks(o.xy, m.cx, m.cy) == static_cast<size_t>(petals));
        }
    }
}

TEST_CASE("shape.clover_reaches_the_centre_between_two_petals", "[shape]") {
    // the centroid of a clover is its centre: the outline comes to it (radius 0) between the petals
    for (int petals : {3, 4, 5, 20}) {
        INFO("petals " << petals);
        const Outline o = resolve(clover_params(petals, "clover"));
        REQUIRE(o.rc == 0);
        const Moments m = moments_of(o.xy);
        double smallest = 0, largest = 0;
        distance_range(o.xy, m.cx, m.cy, smallest, largest);
        CHECK(smallest <= 1e-3);
        CHECK(largest > 1);
    }
}

TEST_CASE("shape.clover_disk_stops_petals_at_one_third_of_the_radius", "[shape]") {
    // the petals end on a central disc of one third of the radius: the smallest distance from the centre is a third
    // of the largest
    for (int petals = 3; petals <= 20; ++petals) {
        INFO("petals " << petals);
        const Outline o = resolve(clover_params(petals, "clover_disk"));
        REQUIRE(o.rc == 0);
        const Moments m = moments_of(o.xy);
        double smallest = 0, largest = 0;
        distance_range(o.xy, m.cx, m.cy, smallest, largest);
        CHECK(smallest / largest == Approx(1.0 / 3).margin(1e-3));
    }
}

TEST_CASE("shape.clover_form_central_disk_reads_as_clover_disk", "[shape]") {
    // A clover saved with the former "form" member: "central_disk" was the disc clover.
    const std::string saved = params("clover", "\"petals\":5,\"form\":\"central_disk\"");
    const Outline disk = resolve(saved);
    REQUIRE(disk.rc == 0);
    CHECK(disk.xy == resolve(params("clover_disk", "\"petals\":5")).xy);
    CHECK(disk.xy != resolve(params("clover", "\"petals\":5")).xy);
    // the params of the frame name the token that was read, and never the former member
    const std::string text = frame_json(saved);
    CHECK(text.find("\"shape\":\"clover_disk\"") != std::string::npos);
    CHECK(text.find("\"form\"") == std::string::npos);
}

TEST_CASE("shape.clover_form_through_centre_or_absent_reads_as_clover", "[shape]") {
    const Outline plain = resolve(params("clover", "\"petals\":5"));
    REQUIRE(plain.rc == 0);
    CHECK(plain.xy == resolve(params("clover", "\"petals\":5,\"form\":\"through_centre\"")).xy);
    CHECK(plain.xy == resolve(params("clover", "\"petals\":5,\"sine\":true")).xy);
    CHECK(plain.xy != resolve(params("clover_disk", "\"petals\":5")).xy);
    const std::string text = frame_json(params("clover", "\"petals\":5,\"form\":\"through_centre\""));
    CHECK(text.find("\"shape\":\"clover\"") != std::string::npos);
    CHECK(text.find("\"form\"") == std::string::npos);
}

TEST_CASE("shape.form_member_is_not_read_for_clover_disk", "[shape]") {
    // The former member belongs to the clover only: clover_disk ignores it, whatever its value.
    const Outline disk = resolve(params("clover_disk", "\"petals\":5"));
    REQUIRE(disk.rc == 0);
    CHECK(disk.xy == resolve(params("clover_disk", "\"petals\":5,\"form\":\"through_centre\"")).xy);
    CHECK(validate(params("clover_disk", "\"petals\":5,\"form\":\"other\"")).rc == 0);
}

TEST_CASE("shape.clover_disk_frame_is_a_polygon_named_by_its_own_token", "[shape]") {
    const std::string text = frame_json(params("clover_disk", "\"petals\":5"));
    CHECK(text.find("\"shape\":\"clover_disk\"") != std::string::npos);
    CHECK(text.find("\"type\":\"polygon\"") != std::string::npos);
}

TEST_CASE("shape.drop_has_its_tip_up_and_its_round_end_down", "[shape]") {
    // the tip is the highest point of the outline (x = 0), and the widest row is in the lower half: the round end
    const Outline o = resolve(params("drop"));
    REQUIRE(o.rc == 0);
    size_t top = 0, widest = 0;
    for (size_t i = 0; i < o.count; ++i) {
        if (o.xy[2 * i + 1] < o.xy[2 * top + 1])
            top = i;
        if (std::fabs(o.xy[2 * i]) > std::fabs(o.xy[2 * widest]))
            widest = i;
    }
    CHECK(std::fabs(o.xy[2 * top]) <= 1e-3);
    CHECK(o.xy[2 * widest + 1] > 0);
}

TEST_CASE("shape.drop_exponent_fifty_is_accepted_and_resolves", "[shape]") {
    const Outline o = resolve(params("drop", "\"exponent\":50"));
    REQUIRE(o.rc == 0);
    CHECK(moments_of(o.xy).area > 0);
}

TEST_CASE("shape.clover_without_petal_width_keeps_the_former_construction", "[shape]") {
    // the former petal angle pi / (2 n) is a petal width at half its length of tan(pi / (4 n)) of the radius
    const double pi = 3.14159265358979323846;
    for (int petals : {3, 5, 20}) {
        for (const char *shape : {"clover", "clover_disk"}) {
            INFO("petals " << petals << ", shape " << shape);
            const double width = 100 * std::tan(pi / (4 * petals));
            const Outline former = resolve(params(shape, "\"petals\":" + std::to_string(petals)));
            const Outline given = resolve(params(shape, "\"petals\":" + std::to_string(petals) +
                                                            ",\"petal_width_percent\":" + std::to_string(width)));
            REQUIRE(former.rc == 0);
            REQUIRE(given.rc == 0);
            REQUIRE(former.count == given.count);
            for (size_t i = 0; i < 2 * former.count; ++i)
                CHECK(std::fabs(former.xy[i] - given.xy[i]) <= 1e-3);
        }
    }
}

TEST_CASE("shape.clover_petal_width_changes_the_outline", "[shape]") {
    for (const char *shape : {"clover", "clover_disk"}) {
        INFO("shape " << shape);
        const Outline thin = resolve(params(shape, "\"petals\":5,\"petal_width_percent\":10"));
        const Outline wide = resolve(params(shape, "\"petals\":5,\"petal_width_percent\":40"));
        REQUIRE(thin.rc == 0);
        REQUIRE(wide.rc == 0);
        CHECK(thin.xy != wide.xy);
    }
}

TEST_CASE("shape.clover_disk_disc_percent_sets_the_radius_of_the_centre", "[shape]") {
    // the smallest distance from the centre is the disc percentage of the largest, in the box of the ideal shape
    for (int percent : {20, 50, 90}) {
        INFO("disc " << percent);
        const std::string extra = "\"petals\":5,\"disc_percent\":" + std::to_string(percent) +
                                  ",\"width_mm\":" + std::to_string(200 * clover_aspect(5, true)) + ",\"height_mm\":200";
        const Outline o = resolve(params("clover_disk", extra));
        REQUIRE(o.rc == 0);
        const Moments m = moments_of(o.xy);
        double smallest = 0, largest = 0;
        distance_range(o.xy, m.cx, m.cy, smallest, largest);
        CHECK(smallest / largest == Approx(percent / 100.0).margin(1e-3));
    }
}

TEST_CASE("shape.clover_frame_writes_the_petal_width_and_the_disc_only_when_given", "[shape]") {
    CHECK(frame_json(params("clover", "\"petals\":5")).find("petal_width_percent") == std::string::npos);
    CHECK(frame_json(params("clover", "\"petals\":5,\"petal_width_percent\":20")).find("petal_width_percent") !=
          std::string::npos);
    CHECK(frame_json(params("clover", "\"petals\":5,\"petal_width_percent\":20")).find("disc_percent") ==
          std::string::npos);
    CHECK(frame_json(params("clover_disk", "\"petals\":5")).find("disc_percent") != std::string::npos);
}

TEST_CASE("shape.a_malformed_text_is_refused_and_never_throws", "[shape]") {
    std::string deep(300, '[');
    deep += std::string(300, ']');
    const std::string bad[] = {"", "{", "{\"shape\":\"circle\",}", "not json", "{\"shape\":\"circle\"} x",
                               "{\"shape\":\"circle\",\"width_mm\":1e999,\"height_mm\":200}",
                               "{\"shape\":\"circle\",\"shape\":\"circle\"}", deep, "null", "\"circle\"",
                               "{\"shape\":\"\xff\"}"};
    for (size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        INFO("text " << i);
        const Validation v = validate(bad[i]);
        CHECK(v.rc == LOOMORA_ERR_INVALID_ITEM);
        CHECK(v.errors >= 1);
        CHECK(!v.message.empty());
        CHECK(resolve(bad[i]).rc == LOOMORA_ERR_INVALID_ITEM);
        int64_t rc = 0;
        frame_json(bad[i], &rc);
        CHECK(rc == LOOMORA_ERR_INVALID_ITEM);
    }
}

TEST_CASE("shape.null_pointers_and_capacity", "[shape]") {
    const std::string circle = params("circle");
    size_t count = 0;
    double xy[4] = {1, 2, 3, 4};
    CHECK(loomora_shape_resolve(nullptr, xy, 2, &count) == LOOMORA_ERR_INVALID);
    CHECK(loomora_shape_resolve(circle.c_str(), nullptr, 5, &count) == LOOMORA_ERR_INVALID);
    CHECK(loomora_shape_validate(nullptr, nullptr) == LOOMORA_ERR_INVALID);
    loomora_report *r = reinterpret_cast<loomora_report *>(1);
    CHECK(loomora_shape_validate(nullptr, &r) == LOOMORA_ERR_INVALID);
    CHECK(r == nullptr);
    CHECK(loomora_shape_frame_json(nullptr, nullptr, 0) == LOOMORA_ERR_INVALID);
    // a NULL report and a NULL count are allowed
    CHECK(loomora_shape_validate(circle.c_str(), nullptr) == 0);
    CHECK(loomora_shape_validate("{}", nullptr) == LOOMORA_ERR_INVALID_ITEM);
    // length query, then too small, then exact, then larger
    count = 0;
    CHECK(loomora_shape_resolve(circle.c_str(), nullptr, 0, &count) == LOOMORA_ERR_CAPACITY);
    REQUIRE(count >= 3);
    std::vector<double> buf(2 * count + 4, -1.0);
    size_t small = 0;
    CHECK(loomora_shape_resolve(circle.c_str(), &buf[0], count - 1, &small) == LOOMORA_ERR_CAPACITY);
    CHECK(small == count);
    for (size_t i = 0; i < buf.size(); ++i)
        CHECK(buf[i] == -1.0); // nothing written
    size_t exact = 0;
    CHECK(loomora_shape_resolve(circle.c_str(), &buf[0], count, &exact) == 0);
    CHECK(exact == count);
    CHECK(buf[2 * count] == -1.0); // nothing past the end
    CHECK(buf[2 * count + 1] == -1.0);
    size_t big = 0;
    CHECK(loomora_shape_resolve(circle.c_str(), &buf[0], buf.size() / 2, &big) == 0);
    CHECK(big == count);
    CHECK(loomora_shape_resolve(circle.c_str(), &buf[0], count, nullptr) == 0); // NULL count
    // frame_json: the length, a buffer one byte short stays untouched, the exact buffer is filled
    const int64_t n = loomora_shape_frame_json(circle.c_str(), nullptr, 0);
    REQUIRE(n > 0);
    std::vector<uint8_t> out(static_cast<size_t>(n) + 2, 0xAB);
    CHECK(loomora_shape_frame_json(circle.c_str(), &out[0], static_cast<size_t>(n) - 1) == n);
    for (size_t i = 0; i < out.size(); ++i)
        CHECK(out[i] == 0xAB);
    CHECK(loomora_shape_frame_json(circle.c_str(), &out[0], static_cast<size_t>(n)) == n);
    CHECK(out[static_cast<size_t>(n)] == 0xAB); // no NUL, nothing past the end
    CHECK(out[0] == '{');
    CHECK(out[static_cast<size_t>(n) - 1] == '}');
    CHECK(loomora_shape_frame_json(circle.c_str(), nullptr, static_cast<size_t>(n)) == LOOMORA_ERR_INVALID);
}

TEST_CASE("shape.free_silhouette_is_centred_and_scaled_only_when_a_size_is_given", "[shape]") {
    const std::string l = "\"polyline\":[[0,0],[60,0],[60,20],[20,20],[20,80],[0,80]]";
    const Outline as_given = resolve("{\"shape\":\"free\"," + l + "}");
    REQUIRE(as_given.rc == 0);
    CHECK(as_given.count == 6);
    Moments m = moments_of(as_given.xy);
    CHECK(m.minx == Approx(-30).margin(1e-6));
    CHECK(m.maxx == Approx(30).margin(1e-6));
    CHECK(m.miny == Approx(-40).margin(1e-6));
    CHECK(m.maxy == Approx(40).margin(1e-6));
    CHECK(m.area == Approx(2400).margin(1e-3));
    const Outline scaled = resolve("{\"shape\":\"free\"," + l + ",\"width_mm\":120,\"height_mm\":160}");
    REQUIRE(scaled.rc == 0);
    m = moments_of(scaled.xy);
    CHECK(m.maxx - m.minx == Approx(120).margin(1e-6));
    CHECK(m.maxy - m.miny == Approx(160).margin(1e-6));
    CHECK(m.area == Approx(9600).margin(1e-3));
    // a repeated first point does not make a seventh vertex, and a repeated vertex is dropped
    const Outline closed = resolve("{\"shape\":\"free\",\"polyline\":[[0,0],[60,0],[60,0],[30,50],[0,0]]}");
    REQUIRE(closed.rc == 0);
    CHECK(closed.count == 3);
    check_closed_finite(closed.xy);
}

TEST_CASE("shape.exclusions_must_lie_inside_the_outline", "[shape]") {
    const std::string circle = "{\"shape\":\"circle\",\"width_mm\":200,\"height_mm\":200,\"exclusions\":[";
    const std::string hole = "{\"shape\":\"circle\",\"width_mm\":20,\"height_mm\":20";
    CHECK(validate(circle + hole + "}]}").rc == 0);                        // at the centre
    CHECK(validate(circle + hole + ",\"x_mm\":60,\"y_mm\":-40}]}").rc == 0);
    CHECK(validate(circle + hole + ",\"x_mm\":80}]}").rc == 0);
    const Validation out = validate(circle + hole + "},{" + hole.substr(1) + ",\"x_mm\":95}]}");
    CHECK(out.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(out.message.compare(0, 14, "exclusions[1]:") == 0);
    CHECK(out.message.find("inside") != std::string::npos);
    CHECK(validate(circle + hole + ",\"y_mm\":-92}]}").rc == LOOMORA_ERR_INVALID_ITEM);
    // the exclusion is placed at its position: the polyline of the frame is the shape moved there
    const std::string json = frame_json(circle + hole + ",\"x_mm\":60,\"y_mm\":-40}]}");
    rapidjson::Document d;
    d.Parse<rapidjson::kParseFullPrecisionFlag>(json.c_str());
    REQUIRE(!d.HasParseError());
    REQUIRE(d["exclusions"].Size() == 1);
    std::vector<double> xy;
    const rapidjson::Value &pl = d["exclusions"][0]["polyline"];
    for (rapidjson::SizeType i = 0; i < pl.Size(); ++i) {
        xy.push_back(pl[i][0].GetDouble());
        xy.push_back(pl[i][1].GetDouble());
    }
    const Moments m = moments_of(xy);
    CHECK(m.cx == Approx(60).margin(1e-3));
    CHECK(m.cy == Approx(-40).margin(1e-3));
    CHECK(m.maxx - m.minx == Approx(20).margin(1e-5));
    CHECK(d["exclusions"][0]["params"]["x_mm"].GetDouble() == 60);
    CHECK(d["exclusions"][0]["params"]["y_mm"].GetDouble() == -40);
    // the outline of the same parameters does not read the exclusions
    CHECK(resolve(circle + hole + ",\"x_mm\":9999}]}").rc == 0);
}

TEST_CASE("shape.resolve_is_deterministic", "[shape]") {
    for (int k = 0; k < 11; ++k) {
        INFO("shape " << kShapes[k]);
        const Outline a = resolve(params(kShapes[k]));
        const Outline b = resolve(params(kShapes[k]));
        REQUIRE(a.rc == 0);
        CHECK(a.xy == b.xy);
        CHECK(frame_json(params(kShapes[k])) == frame_json(params(kShapes[k])));
        // the coordinates are rounded to 1e-6 mm: a platform that differs in the last bits writes the same file
        for (size_t i = 0; i < a.xy.size(); ++i)
            CHECK(std::fabs(a.xy[i] * 1e6 - std::floor(a.xy[i] * 1e6 + 0.5)) < 1e-6);
    }
}

namespace {

int32_t collect(void *user, const uint8_t *data, size_t len) {
    std::vector<uint8_t> *b = static_cast<std::vector<uint8_t> *>(user);
    b->insert(b->end(), data, data + len);
    return 0;
}

std::string item_json(const loomora_project *p, int32_t kind, uint32_t id) {
    const int64_t n = loomora_project_item_json(p, kind, id, nullptr, 0);
    REQUIRE(n >= 0);
    std::string s(static_cast<size_t>(n), '\0');
    REQUIRE(loomora_project_item_json(p, kind, id, reinterpret_cast<uint8_t *>(&s[0]), s.size()) == n);
    return s;
}

std::vector<double> polyline_of(const rapidjson::Value &shape) {
    std::vector<double> xy;
    const rapidjson::Value &pl = shape["polyline"];
    for (rapidjson::SizeType i = 0; i < pl.Size(); ++i) {
        xy.push_back(pl[i][0].GetDouble());
        xy.push_back(pl[i][1].GetDouble());
    }
    return xy;
}

} // namespace

TEST_CASE("shape.frame_json_is_accepted_by_the_editor_and_survives_a_round_trip", "[shape]") {
    const char *const types[11] = {"circle", "ellipse", "rectangle", "rectangle", "polygon", "heart",
                                   "polygon", "star", "polygon", "polygon", "polygon"};
    const uint8_t random16[16] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    loomora_editor *e = nullptr;
    REQUIRE(loomora_editor_create(random16, "shapes", "2026-11-22T09:00:00Z", &e) == 0);
    std::vector<std::string> inputs;
    for (int k = 0; k < 11; ++k)
        inputs.push_back(params(kShapes[k], std::string("\"name\":\"") + kShapes[k] + "\",\"background\":\"#102030\""));
    // an outline with two exclusions, one of them a heart
    inputs.push_back("{\"shape\":\"rectangle\",\"width_mm\":300,\"height_mm\":200,\"corner_percent\":10,"
                     "\"name\":\"Frame with holes\",\"exclusions\":[{\"shape\":\"circle\",\"width_mm\":40,"
                     "\"height_mm\":40,\"x_mm\":-80,\"y_mm\":10},{\"shape\":\"heart\",\"width_mm\":50,"
                     "\"height_mm\":50,\"x_mm\":70,\"y_mm\":-20}]}");
    // a clover with a set petal width, and a clover with a central disc with a petal width and a disc size
    inputs.push_back(params("clover", "\"petals\":5,\"petal_width_percent\":20"));
    inputs.push_back(params("clover_disk", "\"petals\":5,\"petal_width_percent\":20,\"disc_percent\":50"));
    std::vector<uint32_t> ids;
    for (size_t i = 0; i < inputs.size(); ++i) {
        INFO("input " << i);
        const std::string frame = frame_json(inputs[i]);
        REQUIRE(!frame.empty());
        uint32_t id = 0;
        REQUIRE(loomora_editor_add_frame(e, frame.c_str(), &id) == 0);
        ids.push_back(id);
    }
    // the same text replaces a frame (replace_item takes the same JSON)
    REQUIRE(loomora_editor_replace_item(e, LOOMORA_KIND_FRAME, ids[0], frame_json(inputs[0]).c_str(), 0) == 0);

    std::vector<uint8_t> bytes;
    REQUIRE(loomora_editor_save_stream(e, "2026-11-22T10:00:00Z", 0, collect, &bytes, nullptr) == 0);
    loomora_editor_close(e);
    loomora_project *p = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_memory(&bytes[0], bytes.size(), nullptr, nullptr, &p, &report) == 0);
    CHECK(loomora_report_error_count(report) == 0); // the validator of the file accepts the frames
    CHECK(loomora_report_count(report) == 0);
    loomora_report_free(report);
    REQUIRE(loomora_project_ids(p, LOOMORA_KIND_FRAME, nullptr, 0) == static_cast<int64_t>(inputs.size()));
    for (size_t i = 0; i < inputs.size(); ++i) {
        INFO("input " << i << ": " << inputs[i].substr(0, 100));
        rapidjson::Document d;
        d.Parse<rapidjson::kParseFullPrecisionFlag>(item_json(p, LOOMORA_KIND_FRAME, ids[i]).c_str());
        REQUIRE(!d.HasParseError());
        // the stored polyline is exactly the resolved one
        const Outline o = resolve(inputs[i]);
        REQUIRE(o.rc == 0);
        CHECK(polyline_of(d["outline"]) == o.xy);
        if (i < 11) {
            CHECK(std::string(d["outline"]["type"].GetString()) == types[i]);
            CHECK(std::string(d["outline"]["params"]["shape"].GetString()) == kShapes[i]);
            CHECK(std::string(d["name"].GetString()) == kShapes[i]);
            CHECK(std::string(d["background"].GetString()) == "#102030");
        }
        CHECK(std::string(d["kind"].GetString()) == "2d");
        CHECK(std::string(d["surface"].GetString()) == "plane");
        const Moments m = moments_of(o.xy);
        CHECK(d["dimensions"]["width_mm"].GetDouble() == Approx(m.maxx - m.minx).margin(1e-6));
        CHECK(d["dimensions"]["height_mm"].GetDouble() == Approx(m.maxy - m.miny).margin(1e-6));
        // the parameters come back as they were given, so that the shape can be edited again
        if (i < 11 && std::string(kShapes[i]) != "free") {
            CHECK(d["outline"]["params"]["width_mm"].GetDouble() == 200);
            CHECK(d["outline"]["params"]["height_mm"].GetDouble() == 200);
        }
    }
    // the frame with two exclusions
    rapidjson::Document holes;
    holes.Parse<rapidjson::kParseFullPrecisionFlag>(item_json(p, LOOMORA_KIND_FRAME, ids[11]).c_str());
    REQUIRE(!holes.HasParseError());
    REQUIRE(holes["exclusions"].Size() == 2);
    CHECK(std::string(holes["exclusions"][0]["type"].GetString()) == "circle");
    CHECK(std::string(holes["exclusions"][1]["type"].GetString()) == "heart");
    CHECK(moments_of(polyline_of(holes["exclusions"][1])).cx == Approx(70).margin(0.5));
    CHECK(holes["outline"]["params"]["corner_percent"].GetDouble() == 10);
    // the petal width and the disc size of the two clovers are kept in the file
    rapidjson::Document clover;
    clover.Parse<rapidjson::kParseFullPrecisionFlag>(item_json(p, LOOMORA_KIND_FRAME, ids[12]).c_str());
    REQUIRE(!clover.HasParseError());
    CHECK(std::string(clover["outline"]["params"]["shape"].GetString()) == "clover");
    CHECK(clover["outline"]["params"]["petal_width_percent"].GetDouble() == 20);
    CHECK(!clover["outline"]["params"].HasMember("disc_percent"));
    rapidjson::Document disk;
    disk.Parse<rapidjson::kParseFullPrecisionFlag>(item_json(p, LOOMORA_KIND_FRAME, ids[13]).c_str());
    REQUIRE(!disk.HasParseError());
    CHECK(std::string(disk["outline"]["params"]["shape"].GetString()) == "clover_disk");
    CHECK(disk["outline"]["params"]["petal_width_percent"].GetDouble() == 20);
    CHECK(disk["outline"]["params"]["disc_percent"].GetDouble() == 50);
    loomora_project_close(p);
}
