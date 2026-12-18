// Parameters of the placement (spec 005, T013; data-model.md sections 1 and 2): one case per rule.
// Every refusal is LOOMORA_ERR_INVALID_ITEM and its message starts with the name of the field
// ("<field>: <why>"), the dotted JSON path of the member refused.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"
#include "format/report.hpp"
#include "placement/params.hpp"

using loomora::format::FormatError;
using loomora::placement::Params;
using loomora::placement::parse_params;
using loomora::placement::kCanny;
using loomora::placement::kDensity;
using loomora::placement::kPhotograph;
using loomora::placement::kSobel;
using loomora::placement::kSolidShapes;

namespace {

// The members of a params_json object: each name with the JSON text of its value.
typedef std::map<std::string, std::string> Members;

std::string object_of(const Members &members) {
    std::string text = "{";
    for (Members::const_iterator it = members.begin(); it != members.end(); ++it) {
        if (it != members.begin())
            text += ",";
        text += "\"" + it->first + "\":" + it->second;
    }
    return text + "}";
}

std::string targets(bool outer, bool exclusions, bool interior) {
    return std::string("{\"outer\":") + (outer ? "true" : "false") + ",\"exclusions\":" +
           (exclusions ? "true" : "false") + ",\"interior\":" + (interior ? "true" : "false") + "}";
}

std::string edge(const std::string &detector, const std::string &low, const std::string &high) {
    return "{\"detector\":\"" + detector + "\",\"low_threshold\":" + low + ",\"high_threshold\":" + high + "}";
}

std::string density(const std::string &method, const std::string &percent) {
    return "{\"method\":\"" + method + "\",\"percent\":" + percent + "}";
}

std::string mesh(const std::string &method, const std::string &spacing) {
    return "{\"method\":\"" + method + "\",\"grid_spacing_mm\":" + spacing + "}";
}

// A valid compute_nails block with the layout parameters of data-model.md section 2, for `placement`.
// The outline has no picture; the other placements have the picture with id 3.
Members valid(const std::string &placement) {
    Members m;
    m["frame"] = "1";
    m["layout"] = "2";
    m["placement"] = "\"" + placement + "\"";
    m["computed_name"] = "\"Computed nails\"";
    m["count"] = "200";
    m["seed"] = "\"0123456789abcdef\"";
    m["min_distance_mm"] = "2.5";
    m["nail_diameter_mm"] = "3";
    if (placement == "outline") {
        m["targets"] = targets(true, false, false);
    } else if (placement == "edge") {
        m["image"] = "3";
        m["picture_type"] = "\"solid_shapes\"";
        m["targets"] = targets(true, false, false);
        m["edge"] = edge("canny", "50", "150");
    } else if (placement == "density") {
        m["image"] = "3";
        m["targets"] = targets(true, false, true);
        m["density"] = density("blue_noise", "50");
    } else {
        m["image"] = "3";
        m["targets"] = targets(false, false, true);
        m["mesh"] = mesh("adaptive_grid", "10");
    }
    return m;
}

std::string text_of(const Members &m) { return object_of(m); }

std::string repeat(const std::string &unit, std::size_t times) {
    std::string s;
    for (std::size_t i = 0; i < times; ++i)
        s += unit;
    return s;
}

// Checks that `text` is refused with LOOMORA_ERR_INVALID_ITEM and that the message names `field`.
void refused(const std::string &text, const std::string &field) {
    INFO("expected a refusal naming '" << field << "' for " << text);
    try {
        parse_params(text.c_str(), text.size());
    } catch (const FormatError &e) {
        CHECK(e.code() == LOOMORA_ERR_INVALID_ITEM);
        const std::string prefix = field + ": ";
        CHECK(std::string(e.what()).compare(0, prefix.size(), prefix) == 0);
        return;
    }
    FAIL("the parameters were accepted; a refusal naming '" << field << "' was expected");
}

// Checks that `text` is accepted, and returns the parsed parameters.
Params accepted(const std::string &text) {
    INFO("expected an acceptance for " << text);
    return parse_params(text.c_str(), text.size());
}

} // namespace

TEST_CASE("params: each placement with its required members is accepted", "[placement][params]") {
    accepted(text_of(valid("outline")));
    accepted(text_of(valid("edge")));
    accepted(text_of(valid("density")));
    accepted(text_of(valid("mesh")));
}

TEST_CASE("params: a valid placement is read into its fields", "[placement][params]") {
    const Params p = accepted(text_of(valid("density")));
    CHECK(p.frame == 1);
    CHECK(p.layout == 2);
    CHECK(p.has_image);
    CHECK(p.image == 3);
    CHECK(p.placement == kDensity);
    // The nailing areas are those of the placement (FR-012), whatever the targets member says:
    // density takes all three.
    CHECK(p.targets.outer);
    CHECK(p.targets.exclusions);
    CHECK(p.targets.interior);
    CHECK(p.computed_name == "Computed nails");
    CHECK(p.density_percent == Approx(50.0));
    CHECK(p.count == 200);
    CHECK(p.seed == 0x0123456789abcdefULL);
    CHECK(p.min_distance_mm == Approx(2.5));
    CHECK(p.nail_diameter_mm == Approx(3.0));
}

TEST_CASE("params: count is an integer from 5 to 100000 and required", "[placement][params]") {
    Members m = valid("outline");
    m["count"] = "4";
    refused(text_of(m), "count");
    m["count"] = "100001";
    refused(text_of(m), "count");
    m["count"] = "200.5";
    refused(text_of(m), "count");
    m["count"] = "\"200\"";
    refused(text_of(m), "count");
    m.erase("count");
    refused(text_of(m), "count");
    m["count"] = "5";
    accepted(text_of(m));
    m["count"] = "100000";
    accepted(text_of(m));
}

TEST_CASE("params: seed is 16 lowercase hex digits and required", "[placement][params]") {
    Members m = valid("outline");
    const char *const bad[] = {"\"0123456789abcde\"",  "\"0123456789abcdef0\"", "\"0123456789ABCDEF\"",
                               "\"0123456789abcdeg\"", "\"0123456789abcde \"", "1234567890123456", "\"\""};
    for (std::size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        m["seed"] = bad[i];
        refused(text_of(m), "seed");
    }
    m.erase("seed");
    refused(text_of(m), "seed");
    m["seed"] = "\"0000000000000000\"";
    accepted(text_of(m));
    m["seed"] = "\"ffffffffffffffff\"";
    const Params p = accepted(text_of(m));
    CHECK(p.seed == 0xffffffffffffffffULL);
}

TEST_CASE("params: image is required for edge, density and a mesh with contours, optional otherwise",
          "[placement][params]") {
    const char *const pictured[] = {"edge", "density"};
    for (std::size_t i = 0; i < 2; ++i) {
        Members m = valid(pictured[i]);
        m.erase("image");
        refused(text_of(m), "image");
    }
    // A mesh takes the contours of a solid shape by default (ADR 0036): the picture is then required.
    Members contours = valid("mesh");
    contours["picture_type"] = "\"solid_shapes\"";
    contours.erase("image");
    refused(text_of(contours), "image");
    // Without contours the mesh is the nailing-area-only grid, which needs no picture.
    Members grid = valid("mesh");
    grid.erase("image");
    accepted(text_of(grid));
    Members outline = valid("outline");
    const Params without = accepted(text_of(outline));
    CHECK_FALSE(without.has_image);
    outline["image"] = "3";
    const Params with = accepted(text_of(outline));
    CHECK(with.has_image);
    CHECK(with.image == 3);
    outline["image"] = "-1";
    refused(text_of(outline), "image");
    outline["image"] = "4294967296";
    refused(text_of(outline), "image");
}

TEST_CASE("params: frame and layout are required integer ids", "[placement][params]") {
    const char *const ids[] = {"frame", "layout"};
    for (std::size_t i = 0; i < 2; ++i) {
        Members m = valid("edge");
        m.erase(ids[i]);
        refused(text_of(m), ids[i]);
        m[ids[i]] = "-1";
        refused(text_of(m), ids[i]);
        m[ids[i]] = "1.5";
        refused(text_of(m), ids[i]);
        m[ids[i]] = "\"1\"";
        refused(text_of(m), ids[i]);
        m[ids[i]] = "4294967296";
        refused(text_of(m), ids[i]);
    }
}

TEST_CASE("params: frame and layout accept the ids 0 and 4294967295", "[placement][params]") {
    Members m = valid("edge");
    m["frame"] = "0";
    m["layout"] = "4294967295";
    const Params p = accepted(text_of(m));
    CHECK(p.frame == 0);
    CHECK(p.layout == 4294967295U);
}

TEST_CASE("params: placement is one of outline, edge, density and mesh", "[placement][params]") {
    Members m = valid("outline");
    m["placement"] = "\"circle\"";
    refused(text_of(m), "placement");
    m["placement"] = "1";
    refused(text_of(m), "placement");
    m.erase("placement");
    refused(text_of(m), "placement");
}

TEST_CASE("params: edge thresholds are integers from 0 to 255, both required with edge", "[placement][params]") {
    Members m = valid("edge");
    m["edge"] = edge("canny", "-1", "150");
    refused(text_of(m), "edge.low_threshold");
    m["edge"] = edge("canny", "256", "256");
    refused(text_of(m), "edge.low_threshold");
    m["edge"] = edge("canny", "50.5", "150");
    refused(text_of(m), "edge.low_threshold");
    m["edge"] = edge("canny", "50", "256");
    refused(text_of(m), "edge.high_threshold");
    m["edge"] = edge("canny", "50", "-1");
    refused(text_of(m), "edge.high_threshold");
    m["edge"] = "{\"detector\":\"canny\",\"high_threshold\":150}";
    refused(text_of(m), "edge.low_threshold");
    m["edge"] = "{\"detector\":\"canny\",\"low_threshold\":50}";
    refused(text_of(m), "edge.high_threshold");
    m["edge"] = edge("laplace", "50", "150");
    refused(text_of(m), "edge.detector");
    m["edge"] = "{\"low_threshold\":50,\"high_threshold\":150}";
    refused(text_of(m), "edge.detector");
    m.erase("edge");
    refused(text_of(m), "edge");
    m["edge"] = edge("canny", "0", "0");
    accepted(text_of(m));
    m["edge"] = edge("sobel", "0", "255");
    accepted(text_of(m));
}

TEST_CASE("params: high_threshold is at least low_threshold for canny and for sobel", "[placement][params]") {
    Members m = valid("edge");
    m["edge"] = edge("canny", "150", "50");
    refused(text_of(m), "edge.high_threshold");
    m["edge"] = edge("sobel", "150", "50");
    refused(text_of(m), "edge.high_threshold");
    m["edge"] = edge("sobel", "50", "50");
    const Params sobel = accepted(text_of(m));
    CHECK(sobel.detector == kSobel);
    m["edge"] = edge("canny", "50", "50");
    const Params canny = accepted(text_of(m));
    CHECK(canny.detector == kCanny);
    CHECK(canny.low_threshold == 50);
    CHECK(canny.high_threshold == 50);
}

TEST_CASE("params: min_distance_mm is greater than 0, at most 1000 and required", "[placement][params]") {
    Members m = valid("outline");
    m["min_distance_mm"] = "0";
    refused(text_of(m), "min_distance_mm");
    m["min_distance_mm"] = "-2.5";
    refused(text_of(m), "min_distance_mm");
    m["min_distance_mm"] = "1000.5";
    refused(text_of(m), "min_distance_mm");
    m["min_distance_mm"] = "\"2.5\"";
    refused(text_of(m), "min_distance_mm");
    m.erase("min_distance_mm");
    refused(text_of(m), "min_distance_mm");
    m["min_distance_mm"] = "0.001";
    accepted(text_of(m));
    m["min_distance_mm"] = "1000";
    accepted(text_of(m));
}

TEST_CASE("params: nail_diameter_mm is greater than 0, at most 100 and required", "[placement][params]") {
    Members m = valid("outline");
    m["nail_diameter_mm"] = "0";
    refused(text_of(m), "nail_diameter_mm");
    m["nail_diameter_mm"] = "-1";
    refused(text_of(m), "nail_diameter_mm");
    m["nail_diameter_mm"] = "100.5";
    refused(text_of(m), "nail_diameter_mm");
    m.erase("nail_diameter_mm");
    refused(text_of(m), "nail_diameter_mm");
    m["nail_diameter_mm"] = "0.1";
    accepted(text_of(m));
    m["nail_diameter_mm"] = "100";
    accepted(text_of(m));
}

TEST_CASE("params: computed_name is 1 to 256 bytes of UTF-8 and required", "[placement][params]") {
    Members m = valid("outline");
    m["computed_name"] = "\"\"";
    refused(text_of(m), "computed_name");
    m["computed_name"] = "\"" + std::string(257, 'a') + "\"";
    refused(text_of(m), "computed_name");
    m["computed_name"] = "\"" + std::string(256, 'a') + "\"";
    accepted(text_of(m));
    // U+00E9 is two bytes in UTF-8: 129 of them are 258 bytes, 128 of them are 256 bytes.
    const std::string e_acute = "\xc3\xa9";
    m["computed_name"] = "\"" + repeat(e_acute, 129) + "\"";
    refused(text_of(m), "computed_name");
    m["computed_name"] = "\"" + repeat(e_acute, 128) + "\"";
    accepted(text_of(m));
    m["computed_name"] = "12";
    refused(text_of(m), "computed_name");
    m.erase("computed_name");
    refused(text_of(m), "computed_name");
}

TEST_CASE("params: the nailing areas follow the placement (FR-012)", "[placement][params]") {
    namespace pl = loomora::placement;
    // outline: outer and exclusions; edge, density and mesh: outer, exclusions and interior.
    pl::Targets z = pl::nailing_areas_of(pl::kOutline);
    CHECK(z.outer);
    CHECK(z.exclusions);
    CHECK_FALSE(z.interior);
    z = pl::nailing_areas_of(pl::kEdge);
    CHECK(z.outer);
    CHECK(z.exclusions);
    CHECK(z.interior);
    z = pl::nailing_areas_of(pl::kDensity);
    CHECK(z.outer);
    CHECK(z.exclusions);
    CHECK(z.interior);
    z = pl::nailing_areas_of(pl::kMesh);
    CHECK(z.outer);
    CHECK(z.exclusions);
    CHECK(z.interior);
}

TEST_CASE("params: a targets member is ignored, whatever its value, and never refused", "[placement][params]") {
    // A file that still holds targets opens: the member is not read, and the nailing areas are
    // those of the placement.
    Members density = valid("density");
    density["targets"] = targets(false, false, false);
    const Params a = accepted(text_of(density));
    CHECK(a.targets.outer);
    CHECK(a.targets.exclusions);
    CHECK(a.targets.interior);
    density["targets"] = "1";
    accepted(text_of(density));
    density["targets"] = "[true]";
    accepted(text_of(density));
    density["targets"] = "{\"outer\":true}";
    accepted(text_of(density));

    Members outline = valid("outline");
    outline["targets"] = targets(false, false, true);
    const Params b = accepted(text_of(outline));
    CHECK(b.targets.outer);
    CHECK(b.targets.exclusions);
    CHECK_FALSE(b.targets.interior);

    // A file without targets opens too.
    Members none = valid("mesh");
    none.erase("targets");
    const Params c = accepted(text_of(none));
    CHECK(c.targets.interior);
}

TEST_CASE("params: a fit member is ignored, whatever its value, and never refused",
          "[placement][params]") {
    // params_json holding a fit member opens, and the member is not read.
    Members density_members = valid("density");
    density_members["fit"] = "\"circular\"";
    accepted(text_of(density_members));
    density_members["fit"] = "\"square\"";
    accepted(text_of(density_members));
    density_members["fit"] = "null";
    accepted(text_of(density_members));
}

namespace {

// An edge object with the Canny thresholds and the black-and-white threshold given as JSON text.
std::string edge_with_threshold(const std::string &value) {
    return "{\"detector\":\"canny\",\"low_threshold\":50,\"high_threshold\":150,\"black_white_threshold\":" + value +
           "}";
}

} // namespace

TEST_CASE("params: edge.black_white_threshold is read when present, and absent means the Otsu default",
          "[placement][params]") {
    Members m = valid("edge");
    m["edge"] = edge_with_threshold("200");
    const Params p = accepted(text_of(m));
    CHECK(p.has_black_white_threshold);
    CHECK(p.black_white_threshold == 200u);

    m["edge"] = edge_with_threshold("0");
    const Params low = accepted(text_of(m));
    CHECK(low.has_black_white_threshold);
    CHECK(low.black_white_threshold == 0u);

    m["edge"] = edge_with_threshold("255");
    const Params high = accepted(text_of(m));
    CHECK(high.has_black_white_threshold);
    CHECK(high.black_white_threshold == 255u);

    // An older file has no member: the automatic threshold of the picture is used (computed by the core).
    m["edge"] = edge("canny", "50", "150");
    const Params absent = accepted(text_of(m));
    CHECK_FALSE(absent.has_black_white_threshold);
}

TEST_CASE("params: edge.black_white_threshold outside 0 to 255 is refused", "[placement][params]") {
    Members m = valid("edge");
    m["edge"] = edge_with_threshold("256");
    refused(text_of(m), "edge.black_white_threshold");
    m["edge"] = edge_with_threshold("-1");
    refused(text_of(m), "edge.black_white_threshold");
}

TEST_CASE("params: picture_type is required for edge and is solid_shapes or photograph (spec 008, FR-002)",
          "[placement][params]") {
    Members m = valid("edge");
    m.erase("picture_type");
    refused(text_of(m), "picture_type");
    m["picture_type"] = "\"tiger\"";
    refused(text_of(m), "picture_type");
    m["picture_type"] = "\"Photograph\"";
    refused(text_of(m), "picture_type");
    m["picture_type"] = "3";
    refused(text_of(m), "picture_type");
    m["picture_type"] = "\"solid_shapes\"";
    CHECK(accepted(text_of(m)).picture_type == kSolidShapes);
    m["picture_type"] = "\"photograph\"";
    CHECK(accepted(text_of(m)).picture_type == kPhotograph);
}

TEST_CASE("params: picture_type is not needed by outline, density or mesh, and is checked when present",
          "[placement][params]") {
    accepted(text_of(valid("outline")));
    accepted(text_of(valid("density")));
    accepted(text_of(valid("mesh")));
    Members density_typed = valid("density");
    density_typed["picture_type"] = "\"tiger\"";
    refused(text_of(density_typed), "picture_type");
}

TEST_CASE("params: density method and percent from 0 to 100 are required with density", "[placement][params]") {
    Members m = valid("density");
    m["density"] = density("random", "50");
    refused(text_of(m), "density.method");
    m["density"] = density("blue_noise", "-1");
    refused(text_of(m), "density.percent");
    m["density"] = density("blue_noise", "100.5");
    refused(text_of(m), "density.percent");
    m["density"] = density("blue_noise", "\"50\"");
    refused(text_of(m), "density.percent");
    m["density"] = "{\"method\":\"blue_noise\"}";
    refused(text_of(m), "density.percent");
    m.erase("density");
    refused(text_of(m), "density");
    m["density"] = density("voronoi_halftoning", "0");
    accepted(text_of(m));
    m["density"] = density("poisson_disk_sampling", "100");
    accepted(text_of(m));
}

TEST_CASE("params: mesh method and grid spacing from 1 to 100 mm are required with mesh", "[placement][params]") {
    Members m = valid("mesh");
    m["mesh"] = mesh("hexagonal", "10");
    refused(text_of(m), "mesh.method");
    m["mesh"] = mesh("adaptive_grid", "0.5");
    refused(text_of(m), "mesh.grid_spacing_mm");
    m["mesh"] = mesh("adaptive_grid", "100.5");
    refused(text_of(m), "mesh.grid_spacing_mm");
    m["mesh"] = "{\"method\":\"adaptive_grid\"}";
    refused(text_of(m), "mesh.grid_spacing_mm");
    m.erase("mesh");
    refused(text_of(m), "mesh");
    m["mesh"] = mesh("adaptive_grid", "1");
    accepted(text_of(m));
    m["mesh"] = mesh("delaunay_triangulation", "100");
    accepted(text_of(m));
}

TEST_CASE("params: params_json is at most 4096 bytes", "[placement][params]") {
    const std::string base = text_of(valid("outline"));
    // Trailing blanks are JSON whitespace: the text is padded to exactly 4096 bytes.
    const std::string full = base + std::string(4096 - base.size(), ' ');
    CHECK(full.size() == 4096);
    accepted(full);
    refused(full + " ", "params_json");
}

TEST_CASE("params: text that is not a JSON object is refused with its field", "[placement][params]") {
    refused("", "params_json");
    refused("{\"count\":", "params_json");
    refused("[]", "params_json");
}

TEST_CASE("params: the layout's maximum and nailing area are optional", "[placement][params]") {
    Members m = valid("outline");
    Params p = accepted(text_of(m));
    CHECK(p.max_nails == 0);
    CHECK(p.nailing_area.empty());

    m["max_nails"] = "200";
    m["shape"] = "{\"shape\":\"rectangle\",\"width_mm\":100,\"height_mm\":50}";
    p = accepted(text_of(m));
    CHECK(p.max_nails == 200);
    REQUIRE(p.nailing_area.size() >= 4);
    // The nailing area is in the frame of the nails, y up: the top-left corner of the rectangle is
    // at (-50, +25).
    CHECK(p.nailing_area[0].first == Approx(-50.0));
    CHECK(p.nailing_area[0].second == Approx(25.0));
}

TEST_CASE(
    "params: count above the layout's maximum, and a bad maximum or nailing area, are refused",
    "[placement][params]") {
    Members m = valid("outline");
    m["max_nails"] = "199";
    refused(text_of(m), "count");
    m["max_nails"] = "0";
    refused(text_of(m), "max_nails");
    m["max_nails"] = "100001";
    refused(text_of(m), "max_nails");
    m["max_nails"] = "\"200\"";
    refused(text_of(m), "max_nails");
    m.erase("max_nails");
    m["shape"] = "[]";
    refused(text_of(m), "shape");
    m["shape"] = "{\"shape\":\"circle\",\"width_mm\":1,\"height_mm\":1}";
    refused(text_of(m), "shape.width_mm");
}

// ---- composition offset (spec 007, T042; contracts/c-api.md section 2, research D7) ----
// Fails until the placement reads composition_offset_mm (T043): the member is ignored today.

namespace {

// The params of an outline placement on the frame and the layout `frame` and `layout` of an editor. `offset` is the
// JSON text of composition_offset_mm, or "" when the member is absent.
std::string outline_params(uint32_t frame, uint32_t layout, const std::string &offset) {
    Members m = valid("outline");
    m["frame"] = basic_project::num(frame);
    m["layout"] = basic_project::num(layout);
    if (!offset.empty())
        m["composition_offset_mm"] = offset;
    return text_of(m);
}

// Runs the outline placement of `params` on `editor`, with no picture: the square of 200 mm of test_c_api.cpp, from
// -100 to 100 mm on both axes. Returns the nails of the result; the run must succeed.
std::vector<loomora_nail> run_outline(const loomora_editor *editor, const std::string &params) {
    std::vector<loomora_point> outline;
    const double corners[4][2] = {{-100.0, -100.0}, {100.0, -100.0}, {100.0, 100.0}, {-100.0, 100.0}};
    for (std::size_t i = 0; i < 4; ++i) {
        loomora_point p = {corners[i][0], corners[i][1]};
        outline.push_back(p);
    }
    loomora_placement_input in = loomora_placement_input();
    in.params_json = params.c_str();
    in.width_mm = 200.0;
    in.height_mm = 200.0;
    in.outline = &outline[0];
    in.outline_count = outline.size();

    loomora_placement *handle = NULL;
    char field[128];
    field[0] = '\0';
    const int32_t rc = loomora_placement_run(editor, &in, NULL, NULL, &handle, field, sizeof field);
    INFO("the run refused field '" << field << "' for " << params);
    REQUIRE(rc == 0);
    REQUIRE(handle != NULL);
    const int64_t count = loomora_placement_count(handle);
    REQUIRE(count > 0);
    std::vector<loomora_nail> nails(static_cast<std::size_t>(count));
    REQUIRE(loomora_placement_read(handle, &nails[0], nails.size()) == count);
    loomora_placement_free(handle);
    return nails;
}

} // namespace

TEST_CASE("params: composition_offset_mm is an array of two numbers, and is refused otherwise",
          "[placement][params][composition]") {
    Members m = valid("outline");
    accepted(text_of(m)); // absent: the offset is [0, 0]
    m["composition_offset_mm"] = "[2.5,-1]";
    accepted(text_of(m));
    const char *const bad[] = {"5", "{\"x\":1,\"y\":2}", "\"[1,2]\"", "[]", "[1]", "[1,2,3]", "[1,\"2\"]", "[1,null]"};
    for (std::size_t i = 0; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        m["composition_offset_mm"] = bad[i];
        refused(text_of(m), "composition_offset_mm");
    }
}

TEST_CASE("params: a non-finite composition offset is refused (field params_json)",
          "[placement][params][composition]") {
    // An out-of-range number is not a finite double. The JSON reader refuses the whole document before the member
    // is read, so the field is params_json (contracts/c-api.md section 2).
    Members m = valid("outline");
    m["composition_offset_mm"] = "[1e400,0]";
    refused(text_of(m), "params_json");
    m["composition_offset_mm"] = "[0,-1e400]";
    refused(text_of(m), "params_json");
}

TEST_CASE("params: a zero composition offset gives the nails of no offset, and an offset moves them",
          "[placement][params][composition]") {
    loomora_editor *editor = NULL;
    uint32_t frame = 0;
    uint32_t layout = 0;
    REQUIRE(basic_project::create(&editor) == 0);
    REQUIRE(basic_project::add_frame_and_layout(editor, &frame, &layout) == 0);

    // Regression: [0, 0] gives the same nails as no member at all.
    const std::vector<loomora_nail> none = run_outline(editor, outline_params(frame, layout, ""));
    const std::vector<loomora_nail> zero = run_outline(editor, outline_params(frame, layout, "[0,0]"));
    REQUIRE(zero.size() == none.size());
    for (std::size_t i = 0; i < none.size(); ++i) {
        CHECK(zero[i].x == none[i].x);
        CHECK(zero[i].y == none[i].y);
    }

    // The outline moves by minus the offset (research D7): with [50, 0] it spans x from -150 to 50 mm, and every nail
    // lies in it (2 mm of tolerance). Without the offset the nails span -100 to 100 mm, so this fails until T043.
    const std::vector<loomora_nail> shifted = run_outline(editor, outline_params(frame, layout, "[50,0]"));
    for (std::size_t i = 0; i < shifted.size(); ++i) {
        INFO("nail " << shifted[i].id);
        CHECK(shifted[i].x >= -152.0);
        CHECK(shifted[i].x <= 52.0);
        CHECK(shifted[i].y >= -102.0);
        CHECK(shifted[i].y <= 102.0);
    }
    loomora_editor_close(editor);
}

namespace {

// A mesh object with the optional member contours, given as JSON text (true, false, or any other value to refuse).
std::string mesh_contours(const std::string &method, const std::string &spacing, const std::string &contours) {
    return "{\"method\":\"" + method + "\",\"grid_spacing_mm\":" + spacing + ",\"contours\":" + contours + "}";
}

} // namespace

// mesh.contours (ADR 0036, owner decision): an optional boolean of the mesh object. Absent on a solid shape picture means
// yes; absent on a photograph, or with no picture type, means no and is never refused. yes on a photograph is refused.
TEST_CASE("params: mesh.contours is an optional boolean, absent on a solid shape means yes",
          "[placement][params][contours]") {
    Members m = valid("mesh");
    m["picture_type"] = "\"solid_shapes\"";
    m["mesh"] = mesh("adaptive_grid", "10");
    const Params absent = accepted(text_of(m));
    CHECK_FALSE(absent.has_contours);
    CHECK(loomora::placement::contours_on(absent));
    m["mesh"] = mesh_contours("adaptive_grid", "10", "false");
    const Params no = accepted(text_of(m));
    CHECK(no.has_contours);
    CHECK_FALSE(loomora::placement::contours_on(no));
    m["mesh"] = mesh_contours("delaunay_triangulation", "10", "true");
    const Params yes = accepted(text_of(m));
    CHECK(yes.has_contours);
    CHECK(loomora::placement::contours_on(yes));
    m["mesh"] = mesh_contours("adaptive_grid", "10", "\"yes\"");
    refused(text_of(m), "mesh.contours");
    m["mesh"] = mesh_contours("adaptive_grid", "10", "1");
    refused(text_of(m), "mesh.contours");
    m["mesh"] = mesh_contours("adaptive_grid", "10", "null");
    refused(text_of(m), "mesh.contours");
}

TEST_CASE("params: mesh.contours on a photograph is off when absent or false, and refused when true",
          "[placement][params][contours]") {
    Members m = valid("mesh");
    m["picture_type"] = "\"photograph\"";
    m["mesh"] = mesh("adaptive_grid", "10");
    CHECK_FALSE(loomora::placement::contours_on(accepted(text_of(m))));
    m["mesh"] = mesh_contours("adaptive_grid", "10", "false");
    CHECK_FALSE(loomora::placement::contours_on(accepted(text_of(m))));
    m["mesh"] = mesh_contours("delaunay_triangulation", "10", "true");
    refused(text_of(m), "mesh.contours");
}

TEST_CASE("params: mesh.contours true needs the picture type; absent without it is off",
          "[placement][params][contours]") {
    Members m = valid("mesh"); // no picture_type: an older file
    m["mesh"] = mesh("adaptive_grid", "10");
    CHECK_FALSE(loomora::placement::contours_on(accepted(text_of(m))));
    m["mesh"] = mesh_contours("adaptive_grid", "10", "true");
    refused(text_of(m), "picture_type");
}
