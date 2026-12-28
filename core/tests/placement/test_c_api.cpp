// C API of the placement (spec 005, T015; contracts/c-api-placement.md): loomora_placement_run with its
// editor, the name rule through the editor, the read functions of a result (count, read, report, free)
// and the rules of the handle. The rows of loomora_placement_check are tagged [check], those of
// loomora_placement_validate [validate].
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"
#include "c_api_placement_handle.hpp"
#include "placement/placement.hpp"

namespace placement = loomora::placement;

namespace {

const double kNaN = std::numeric_limits<double>::quiet_NaN();

// A project with one 2D frame ("Square 50") and its layout ("Circle 200"), built through the public API.
struct Fixture {
    loomora_editor *editor;
    uint32_t frame;
    uint32_t layout;

    Fixture() : editor(NULL), frame(0), layout(0) {
        REQUIRE(basic_project::create(&editor) == 0);
        REQUIRE(basic_project::add_frame_and_layout(editor, &frame, &layout) == 0);
    }
    ~Fixture() { loomora_editor_close(editor); }

  private:
    Fixture(const Fixture &);
    Fixture &operator=(const Fixture &);
};

// A second frame with one layout of its own (`layout`, named "Second 200"), to test that a layout name of another
// frame of the project is refused (FR-028). The layout is the one a run on this frame chooses, so a name taken from
// the first frame comes from a layout other than the chosen one.
uint32_t add_second_frame(loomora_editor *e, uint32_t *layout) {
    const char *frame =
        "{\"name\":\"Second\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":200,\"height_mm\":200},"
        "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_mm\":200,"
        "\"height_mm\":200},\"polyline\":[[-100,-100],[100,-100],[100,100],[-100,100]]},"
        "\"exclusions\":[],\"surface\":\"plane\"}";
    uint32_t id = 0;
    REQUIRE(loomora_editor_add_frame(e, frame, &id) == 0);
    loomora_nail nail = loomora_nail();
    nail.id = 0;
    nail.kind = 1;
    nail.diameter = 2;
    REQUIRE(loomora_editor_add_layout(e, id, "{\"name\":\"Second 200\"}", &nail, 1, layout) == 0);
    return id;
}

// The JSON array of the layouts of the editor, as text: the editor must stay unchanged by run.
std::string layouts_text(const loomora_editor *e) {
    const int64_t size = loomora_editor_items_json(e, LOOMORA_KIND_LAYOUT, NULL, 0);
    REQUIRE(size >= 2);
    std::string text(static_cast<size_t>(size), '\0');
    REQUIRE(loomora_editor_items_json(e, LOOMORA_KIND_LAYOUT, reinterpret_cast<uint8_t *>(&text[0]),
                                      text.size()) == size);
    return text;
}

// The compute_nails block of a run plus the layout members (data-model.md sections 1 and 2). The values
// are text, so that a test can write one the type would not hold (a count of 4, a distance of -1).
struct Spec {
    std::string placement;
    uint32_t frame;
    uint32_t layout;
    bool image;
    std::string name;
    std::string count;
    std::string min_distance;
    std::string targets;
    std::string method;
};

const char kOuterOnly[] = "\"outer\":true,\"exclusions\":false,\"interior\":false";
const char kInteriorOnly[] = "\"outer\":false,\"exclusions\":false,\"interior\":true";

std::string edge_method(const std::string &detector, const std::string &low, const std::string &high) {
    return "\"edge\":{\"detector\":\"" + detector + "\",\"low_threshold\":" + low + ",\"high_threshold\":" +
           high + "}";
}

// A valid block for `placement`: 100 nails, a 2 mm minimum distance, the image of the layout when
// the placement needs one. The nailing areas are those the rules accept for the placement.
Spec spec_for(const Fixture &f, const std::string &placement) {
    Spec s;
    s.placement = placement;
    s.frame = f.frame;
    s.layout = f.layout;
    s.image = placement != "outline";
    s.name = "Fresh name";
    s.count = "100";
    s.min_distance = "2";
    s.targets = kOuterOnly;
    if (placement == "edge")
        s.method = edge_method("canny", "50", "150");
    else if (placement == "density")
        s.method = "\"density\":{\"method\":\"blue_noise\",\"percent\":50}";
    else if (placement == "mesh") {
        s.targets = kInteriorOnly;
        s.method = "\"mesh\":{\"method\":\"adaptive_grid\",\"grid_spacing_mm\":5}";
    }
    return s;
}

std::string render(const Spec &s) {
    std::string json = "{\"frame\":" + basic_project::num(s.frame) + ",\"layout\":" + basic_project::num(s.layout);
    if (s.image)
        json += ",\"image\":7";
    json += ",\"placement\":\"" + s.placement + "\"";
    // The image of the fixture is flat, so it is a Solid shapes image (spec 008, FR-002).
    if (s.placement == "edge")
        json += ",\"image_type\":\"solid_shapes\"";
    json += ",\"targets\":{" + s.targets + "}";
    if (!s.method.empty())
        json += "," + s.method;
    json += ",\"count\":" + s.count + ",\"seed\":\"0123456789abcdef\",\"computed_name\":\"" + s.name + "\"";
    json += ",\"min_distance_mm\":" + s.min_distance + ",\"nail_diameter_mm\":2}";
    return json;
}

void add_point(std::vector<loomora_point> &points, double x, double y) {
    loomora_point p = {x, y};
    points.push_back(p);
}

// One input of loomora_placement_run: the params text, the outline, the exclusions and the raster, owned
// here. input() points into this object, so the object must not be copied while the input is used.
struct Call {
    std::string json;
    std::vector<loomora_point> outline;
    std::vector<loomora_point> exclusions;
    std::vector<size_t> exclusion_counts;
    std::vector<uint8_t> gray;
    double width_mm;
    double height_mm;
    uint32_t gray_width;
    uint32_t gray_height;

    Call() : width_mm(200.0), height_mm(200.0), gray_width(0), gray_height(0) {
        add_point(outline, -100.0, -100.0);
        add_point(outline, 100.0, -100.0);
        add_point(outline, 100.0, 100.0);
        add_point(outline, -100.0, 100.0);
    }

    loomora_placement_input input() const {
        loomora_placement_input in = loomora_placement_input();
        in.params_json = json.c_str();
        in.width_mm = width_mm;
        in.height_mm = height_mm;
        in.outline = outline.empty() ? NULL : &outline[0];
        in.outline_count = outline.size();
        in.exclusions = exclusions.empty() ? NULL : &exclusions[0];
        in.exclusion_counts = exclusion_counts.empty() ? NULL : &exclusion_counts[0];
        in.exclusion_total = exclusion_counts.size();
        in.gray = gray.empty() ? NULL : &gray[0];
        in.gray_width = gray_width;
        in.gray_height = gray_height;
        return in;
    }
};

// An image of w by h pixels: its luminance raster, row 0 at the top.
void with_image(Call &c, uint32_t w, uint32_t h) {
    c.gray_width = w;
    c.gray_height = h;
    c.gray.assign(static_cast<size_t>(w) * h, 128);
}

// The call of a spec: the image is given for every placement but the outline.
Call call_of(const Spec &s) {
    Call c;
    c.json = render(s);
    if (s.placement != "outline")
        with_image(c, 4, 4);
    return c;
}

// The progress callback under test: it counts its calls and returns `answer`.
struct Probe {
    int calls;
    int32_t answer;
    uint64_t total;
};

int32_t probe_fn(void *user, uint64_t done, uint64_t total) {
    Probe *probe = static_cast<Probe *>(user);
    probe->calls += 1;
    probe->total = total;
    (void)done;
    return probe->answer;
}

struct Outcome {
    int32_t rc;
    std::string field;
    loomora_placement *handle;
};

// Calls loomora_placement_run. The output starts as a non-NULL marker, so the test sees that a failed call
// sets it to NULL. `probe` may be NULL (no callback).
Outcome run_call(const loomora_editor *e, const Call &c, Probe *probe) {
    char field[128];
    field[0] = '\0';
    char marker = 0;
    loomora_placement *handle = reinterpret_cast<loomora_placement *>(&marker);
    loomora_progress_fn fn = NULL;
    if (probe != NULL)
        fn = probe_fn;
    const loomora_placement_input in = c.input();
    Outcome o;
    o.rc = loomora_placement_run(e, &in, fn, probe, &handle, field, sizeof field);
    o.field = field;
    o.handle = handle;
    return o;
}

// The JSON report of a handle, as text (the size is asked first, with buf = NULL).
std::string report_text(const loomora_placement *h) {
    const int64_t size = loomora_placement_report(h, NULL, 0);
    REQUIRE(size > 0);
    std::string text(static_cast<size_t>(size), '\0');
    REQUIRE(loomora_placement_report(h, &text[0], text.size()) == size);
    return text;
}

// The report is consistent with the handle: requested is the count asked, placed the number of nails read,
// and the reason is full_reason exactly when nothing was missing ("none", or "no_detail" for a density run on
// a flat image, R7).
void expect_report(const loomora_placement *h, uint32_t requested, const char *full_reason = "none") {
    rapidjson::Document doc;
    doc.Parse(report_text(h).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    REQUIRE(doc["requested"].GetUint() == requested);
    const int64_t placed = loomora_placement_count(h);
    REQUIRE(doc["placed"].GetUint() == static_cast<unsigned>(placed));
    const std::string reason = doc["reason"].GetString();
    if (static_cast<uint32_t>(placed) < requested)
        REQUIRE(reason != full_reason);
    else
        REQUIRE(reason == full_reason);
}

// The nails of a handle, read with the exact size.
std::vector<loomora_nail> nails_of(const loomora_placement *h) {
    const int64_t n = loomora_placement_count(h);
    REQUIRE(n >= 0);
    std::vector<loomora_nail> nails(static_cast<size_t>(n));
    if (n > 0)
        REQUIRE(loomora_placement_read(h, &nails[0], nails.size()) == n);
    else
        REQUIRE(loomora_placement_read(h, NULL, 0) == 0);
    return nails;
}

// Adds one member, such as "shape":{...}, to the params object of a call.
void add_member(Call &c, const std::string &member) {
    const size_t end = c.json.rfind('}');
    REQUIRE(end != std::string::npos);
    c.json = c.json.substr(0, end) + "," + member + "}";
}

// A synthetic method, for the read functions: one nail per millimetre along x, from 1 mm to kLineNails mm, each
// one a boundary nail. Only the outline is wired to its method (method_of gives place_outline); edge, density and
// mesh are not yet (method_of gives NULL), so this method is what gives a result with nails here.
const uint32_t kLineNails = 10;

placement::Reason line_method(placement::Context &ctx) {
    for (uint32_t k = 0; k < kLineNails; ++k) {
        if (!ctx.attempt())
            return placement::kNone;
        const std::int64_t x = static_cast<std::int64_t>(k + 1) * 1000; // micrometres
        if (ctx.accepts(x, 0))
            ctx.add_nail(placement::kKindBoundary, x, 0);
    }
    return placement::kNone;
}

placement::Result line_result() {
    placement::Params params = placement::Params();
    params.count = kLineNails;
    params.min_distance_mm = 1.0;
    params.nail_diameter_mm = 2.0;
    params.targets.outer = true;
    const placement::Geometry geometry = placement::Geometry();
    return placement::run_method(params, geometry, line_method, NULL, NULL);
}

} // namespace

TEST_CASE("placement run: each placement with its image gives a handle", "[placement][c_api]") {
    Fixture f;
    const char *placements[] = {"outline", "edge", "density", "mesh"};
    for (size_t i = 0; i < 4; ++i) {
        INFO(placements[i]);
        Probe probe = {0, 0, 0};
        Spec spec = spec_for(f, placements[i]);
        Call call = call_of(spec);
        // A density run places nails on the outer contour of its nailing area, and a nail on the
        // support edge is refused. A nailing area inside the support keeps every nail.
        if (std::string(placements[i]) == "density")
            add_member(call,
                       "\"shape\":{\"shape\":\"rectangle\",\"width_mm\":150,\"height_mm\":150}");
        const Outcome o = run_call(f.editor, call, &probe);
        REQUIRE(o.rc == 0);
        REQUIRE(o.handle != NULL);
        REQUIRE(probe.calls >= 1);
        REQUIRE(probe.total == 100u);
        // The image of the fixture is flat: a density run gives no_detail (R7), the others none.
        expect_report(o.handle, 100, std::string(placements[i]) == "density" ? "no_detail" : "none");
        loomora_placement_free(o.handle);
    }
}

TEST_CASE("placement run: an image-dependent fill writes no layout to the editor", "[placement][c_api]") {
    // The nails of an image-dependent fill belong to its String (spec 014), so a run stores
    // nothing in a nailing area.
    Fixture f;
    const char *placements[] = {"edge", "density", "mesh"};
    for (size_t i = 0; i < 3; ++i) {
        INFO(placements[i]);
        const std::string before = layouts_text(f.editor);
        const Outcome o = run_call(f.editor, call_of(spec_for(f, placements[i])), NULL);
        REQUIRE(o.rc == 0);
        REQUIRE(o.handle != NULL);
        REQUIRE(layouts_text(f.editor) == before);
        loomora_placement_free(o.handle);
    }
}

TEST_CASE("nails import: an imported file is stored as a nailing area with fixed nails",
          "[placement][c_api][nails]") {
    // FR-017: the nails of an imported file become the nails of a new nailing area, which holds
    // them as nailing-area-only nails.
    Fixture f;
    const std::string csv = "id,label,x,y,diameter,kind\n0,East,100,0,2,boundary\n1,West,-100,0,2,boundary\n";
    loomora_nail_list *list = NULL;
    loomora_report *report = NULL;
    REQUIRE(loomora_nails_import(LOOMORA_NAILS_CSV, reinterpret_cast<const uint8_t *>(csv.data()), csv.size(), NULL,
                                 &list, &report) == 0);
    REQUIRE(list != NULL);
    REQUIRE(loomora_nail_list_count(list) == 2);
    std::vector<loomora_nail> nails(2);
    REQUIRE(loomora_nail_list_read(list, 0, nails.size(), &nails[0]) == 2);
    loomora_nail_list_free(list);
    if (report != NULL)
        loomora_report_free(report);

    uint32_t added = 0;
    REQUIRE(loomora_editor_add_layout(f.editor, f.frame, "{\"name\":\"Imported\"}", &nails[0], nails.size(), &added) ==
            0);
    rapidjson::Document layouts;
    layouts.Parse(layouts_text(f.editor).c_str());
    REQUIRE_FALSE(layouts.HasParseError());
    bool found = false;
    for (rapidjson::SizeType i = 0; i < layouts.Size(); ++i) {
        if (layouts[i]["id"].GetUint() == added) {
            found = true;
            REQUIRE(layouts[i]["nail_count"].GetUint() == 2u);
        }
    }
    REQUIRE(found);
}

TEST_CASE("placement run: edge and density without an image are refused with field image",
          "[placement][c_api]") {
    // A mesh without contours is the nailing-area-only grid and needs no image
    // (test_grid_without_image.cpp).
    Fixture f;
    const char *placements[] = {"edge", "density"};
    for (size_t i = 0; i < 2; ++i) {
        INFO(placements[i]);
        Call call = call_of(spec_for(f, placements[i]));
        call.gray.clear();
        call.gray_width = 0;
        call.gray_height = 0;
        Probe probe = {0, 0, 0};
        const Outcome o = run_call(f.editor, call, &probe);
        REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
        REQUIRE(o.field == "image");
        REQUIRE(o.handle == NULL);
        REQUIRE(probe.calls == 0);
    }
}

TEST_CASE("placement run: a raster outside 1 to 4096 pixels a side is refused", "[placement][c_api]") {
    Fixture f;
    Call zero = call_of(spec_for(f, "outline"));
    zero.gray.assign(1, 9);
    zero.gray_width = 0;
    zero.gray_height = 1;
    Outcome o = run_call(f.editor, zero, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "image");
    REQUIRE(o.handle == NULL);

    Call wide = call_of(spec_for(f, "outline"));
    wide.gray.assign(4097, 9);
    wide.gray_width = 4097;
    wide.gray_height = 1;
    o = run_call(f.editor, wide, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "image");
    REQUIRE(o.handle == NULL);

    Call widest = call_of(spec_for(f, "outline"));
    widest.gray.assign(4096, 9);
    widest.gray_width = 4096;
    widest.gray_height = 1;
    o = run_call(f.editor, widest, NULL);
    REQUIRE(o.rc == 0);
    loomora_placement_free(o.handle);
}

TEST_CASE("placement run: count outside 5 to 100000 is refused with field count", "[placement][c_api]") {
    Fixture f;
    const char *refused[] = {"4", "100001", "5.5"};
    for (size_t i = 0; i < 3; ++i) {
        INFO(refused[i]);
        Spec s = spec_for(f, "outline");
        s.count = refused[i];
        const Outcome o = run_call(f.editor, call_of(s), NULL);
        REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
        REQUIRE(o.field == "count");
        REQUIRE(o.handle == NULL);
    }
    const char *accepted[] = {"5", "100000"};
    for (size_t i = 0; i < 2; ++i) {
        INFO(accepted[i]);
        Spec s = spec_for(f, "outline");
        s.count = accepted[i];
        const Outcome o = run_call(f.editor, call_of(s), NULL);
        REQUIRE(o.rc == 0);
        loomora_placement_free(o.handle);
    }
}

TEST_CASE("placement run: a high threshold below the low one is refused for both detectors",
          "[placement][c_api]") {
    Fixture f;
    const char *detectors[] = {"canny", "sobel"};
    for (size_t i = 0; i < 2; ++i) {
        INFO(detectors[i]);
        Spec refused = spec_for(f, "edge");
        refused.method = edge_method(detectors[i], "200", "100");
        const Outcome o = run_call(f.editor, call_of(refused), NULL);
        REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
        REQUIRE(o.field == "edge.high_threshold");
        REQUIRE(o.handle == NULL);

        Spec equal = spec_for(f, "edge");
        equal.method = edge_method(detectors[i], "100", "100");
        const Outcome ok = run_call(f.editor, call_of(equal), NULL);
        REQUIRE(ok.rc == 0);
        loomora_placement_free(ok.handle);
    }
}

TEST_CASE("placement run: min_distance_mm must be greater than 0", "[placement][c_api]") {
    Fixture f;
    const char *refused[] = {"0", "-1"};
    for (size_t i = 0; i < 2; ++i) {
        INFO(refused[i]);
        Spec s = spec_for(f, "outline");
        s.min_distance = refused[i];
        const Outcome o = run_call(f.editor, call_of(s), NULL);
        REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
        REQUIRE(o.field == "min_distance_mm");
        REQUIRE(o.handle == NULL);
    }
    Spec s = spec_for(f, "outline");
    s.min_distance = "0.5";
    const Outcome ok = run_call(f.editor, call_of(s), NULL);
    REQUIRE(ok.rc == 0);
    loomora_placement_free(ok.handle);
}

TEST_CASE("placement run: an empty computed_name is refused before the progress callback",
          "[placement][c_api]") {
    Fixture f;
    Spec s = spec_for(f, "outline");
    s.name = "";
    Probe probe = {0, 0, 0};
    const Outcome o = run_call(f.editor, call_of(s), &probe);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "computed_name");
    REQUIRE(o.handle == NULL);
    REQUIRE(probe.calls == 0);
}

TEST_CASE("placement run: a name used by a layout of the project is refused before the progress callback",
          "[placement][c_api]") {
    Fixture f;
    const std::string before = layouts_text(f.editor);
    Spec s = spec_for(f, "outline");
    s.layout = f.layout + 1; // not the layout that has the name
    s.name = "Circle 200"; // the layout of the same frame
    Probe probe = {0, 0, 0};
    const Outcome o = run_call(f.editor, call_of(s), &probe);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "computed_name");
    REQUIRE(o.handle == NULL);
    REQUIRE(probe.calls == 0);
    REQUIRE(layouts_text(f.editor) == before);
}

TEST_CASE("placement run: the name of the chosen layout itself is accepted", "[placement][c_api]") {
    Fixture f;
    Spec s = spec_for(f, "outline");
    s.name = "Circle 200"; // the chosen layout, whose nails the run replaces
    const Outcome o = run_call(f.editor, call_of(s), NULL);
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);
    loomora_placement_free(o.handle);
}

TEST_CASE("placement run: a name used by a layout of another frame of the project is refused",
          "[placement][c_api]") {
    Fixture f;
    uint32_t chosen = 0;
    const uint32_t other = add_second_frame(f.editor, &chosen);
    const std::string before = layouts_text(f.editor);
    Spec s = spec_for(f, "outline");
    s.frame = other;
    s.layout = chosen; // the layout of the second frame that the run replaces
    s.name = "Circle 200"; // the layout of the first frame: the nailing area names are unique in
                           // the project (FR-028)
    Probe probe = {0, 0, 0};
    const Outcome o = run_call(f.editor, call_of(s), &probe);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "computed_name");
    REQUIRE(o.handle == NULL);
    REQUIRE(probe.calls == 0);
    REQUIRE(layouts_text(f.editor) == before);
}

TEST_CASE("placement run: a NULL editor, input, output or params_json is refused with LOOMORA_ERR_INVALID",
          "[placement][c_api]") {
    Fixture f;
    const Call c = call_of(spec_for(f, "outline"));
    const loomora_placement_input in = c.input();
    char field[32];
    loomora_placement *out = NULL;

    REQUIRE(loomora_placement_run(NULL, &in, NULL, NULL, &out, field, sizeof field) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_placement_run(f.editor, NULL, NULL, NULL, &out, field, sizeof field) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_placement_run(f.editor, &in, NULL, NULL, NULL, field, sizeof field) == LOOMORA_ERR_INVALID);

    loomora_placement_input no_params = in;
    no_params.params_json = NULL;
    REQUIRE(loomora_placement_run(f.editor, &no_params, NULL, NULL, &out, field, sizeof field) ==
            LOOMORA_ERR_INVALID);

    loomora_placement_input no_outline = in;
    no_outline.outline = NULL;
    REQUIRE(loomora_placement_run(f.editor, &no_outline, NULL, NULL, &out, field, sizeof field) ==
            LOOMORA_ERR_INVALID);
    REQUIRE(out == NULL);
}

TEST_CASE("placement run: a cancel gives LOOMORA_ERR_CANCELLED and no handle", "[placement][c_api]") {
    Fixture f;
    Probe probe = {0, 1, 0}; // the callback asks to stop
    const Outcome o = run_call(f.editor, call_of(spec_for(f, "outline")), &probe);
    REQUIRE(o.rc == LOOMORA_ERR_CANCELLED);
    REQUIRE(o.handle == NULL);
    REQUIRE(probe.calls >= 1);
}

TEST_CASE("placement run: an outline has 3 to 100000 finite vertices and an area above 0",
          "[placement][c_api]") {
    Fixture f;

    Call two = call_of(spec_for(f, "outline"));
    two.outline.resize(2);
    Outcome o = run_call(f.editor, two, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "outline");
    REQUIRE(o.handle == NULL);

    Call flat = call_of(spec_for(f, "outline"));
    flat.outline.clear();
    add_point(flat.outline, 0.0, 0.0);
    add_point(flat.outline, 1.0, 1.0);
    add_point(flat.outline, 2.0, 2.0);
    o = run_call(f.editor, flat, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "outline");
    REQUIRE(o.handle == NULL);

    Call not_finite = call_of(spec_for(f, "outline"));
    not_finite.outline[1].x = kNaN;
    o = run_call(f.editor, not_finite, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "outline");
    REQUIRE(o.handle == NULL);

    Call hole = call_of(spec_for(f, "outline"));
    hole.exclusion_counts.push_back(2);
    add_point(hole.exclusions, 0.0, 0.0);
    add_point(hole.exclusions, 1.0, 1.0);
    o = run_call(f.editor, hole, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "exclusions");
    REQUIRE(o.handle == NULL);
}

TEST_CASE("placement run: a frame coordinate beyond 1,000,000 mm is refused with its field", "[placement][c_api]") {
    Fixture f;

    // The limit is inclusive: a square whose corners lie at exactly 1,000,000 mm on both axes is accepted.
    Call at_limit = call_of(spec_for(f, "outline"));
    at_limit.outline.clear();
    add_point(at_limit.outline, -1000000.0, -1000000.0);
    add_point(at_limit.outline, 1000000.0, -1000000.0);
    add_point(at_limit.outline, 1000000.0, 1000000.0);
    add_point(at_limit.outline, -1000000.0, 1000000.0);
    Outcome o = run_call(f.editor, at_limit, NULL);
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);
    loomora_placement_free(o.handle);

    // One millimetre more is refused, on x and on y, positive and negative.
    Call past_x = call_of(spec_for(f, "outline"));
    past_x.outline.clear();
    add_point(past_x.outline, -100.0, -100.0);
    add_point(past_x.outline, 1000001.0, -100.0);
    add_point(past_x.outline, 100.0, 100.0);
    o = run_call(f.editor, past_x, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "outline");
    REQUIRE(o.handle == NULL);

    Call past_y = call_of(spec_for(f, "outline"));
    past_y.outline.clear();
    add_point(past_y.outline, -100.0, -100.0);
    add_point(past_y.outline, 100.0, -100.0);
    add_point(past_y.outline, 100.0, -1000001.0);
    o = run_call(f.editor, past_y, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "outline");
    REQUIRE(o.handle == NULL);

    // An exclusion vertex is checked the same way, and the refusal names the exclusions.
    Call past_exclusion = call_of(spec_for(f, "outline"));
    past_exclusion.exclusion_counts.push_back(3);
    add_point(past_exclusion.exclusions, -10.0, -10.0);
    add_point(past_exclusion.exclusions, 10.0, -10.0);
    add_point(past_exclusion.exclusions, -1000001.0, 10.0);
    o = run_call(f.editor, past_exclusion, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "exclusions");
    REQUIRE(o.handle == NULL);
}

TEST_CASE("placement run: the width and height are finite and greater than 0", "[placement][c_api]") {
    Fixture f;
    Call zero_width = call_of(spec_for(f, "outline"));
    zero_width.width_mm = 0.0;
    Outcome o = run_call(f.editor, zero_width, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "width_mm");
    REQUIRE(o.handle == NULL);

    Call nan_height = call_of(spec_for(f, "outline"));
    nan_height.height_mm = kNaN;
    o = run_call(f.editor, nan_height, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "height_mm");
    REQUIRE(o.handle == NULL);
}

TEST_CASE("placement run: params_json that is not JSON or is too long is refused, one that is not UTF-8 is "
          "LOOMORA_ERR_INVALID",
          "[placement][c_api]") {
    Fixture f;
    Call broken = call_of(spec_for(f, "outline"));
    broken.json = "{";
    Outcome o = run_call(f.editor, broken, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "params_json");
    REQUIRE(o.handle == NULL);

    Call long_text = call_of(spec_for(f, "outline"));
    long_text.json = std::string(4097, ' ');
    o = run_call(f.editor, long_text, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "params_json");
    REQUIRE(o.handle == NULL);

    Call not_utf8 = call_of(spec_for(f, "outline"));
    not_utf8.json = "{\"name\":\"";
    not_utf8.json += static_cast<char>(0xff);
    not_utf8.json += "\"}";
    o = run_call(f.editor, not_utf8, NULL);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID);
    REQUIRE(o.handle == NULL);
}

TEST_CASE("placement run: the same input gives the same report and the same nails", "[placement][c_api]") {
    Fixture f;
    const Call c = call_of(spec_for(f, "outline"));
    const Outcome first = run_call(f.editor, c, NULL);
    const Outcome second = run_call(f.editor, c, NULL);
    REQUIRE(first.rc == 0);
    REQUIRE(second.rc == 0);
    REQUIRE(report_text(first.handle) == report_text(second.handle));
    REQUIRE(nails_of(first.handle).size() == nails_of(second.handle).size());
    loomora_placement_free(first.handle);
    loomora_placement_free(second.handle);
}

TEST_CASE("placement run: the outline of a plain support keeps no nail on its edge",
          "[placement][c_api]") {
    Fixture f;
    const std::string before = layouts_text(f.editor);
    const Outcome o = run_call(f.editor, call_of(spec_for(f, "outline")), NULL);
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);

    // The run writes nothing to the editor: its layouts are those of the fixture.
    REQUIRE(layouts_text(f.editor) == before);

    // Every nail of the outline lies on the 200 mm square edge of the call, under the 2 mm minimum:
    // none is kept.
    REQUIRE(loomora_placement_count(o.handle) == 0);

    // The report: the requested nails are not placed, and the refusals give min_distance.
    expect_report(o.handle, 100);
    rapidjson::Document doc;
    doc.Parse(report_text(o.handle).c_str());
    REQUIRE(std::string(doc["reason"].GetString()) == "min_distance");
    loomora_placement_free(o.handle);
}

namespace {

// The params of the outline call with extra members of the layout (its nailing area and its
// maximum) added at the end.
Call call_with_limits(const Fixture &f, const std::string &extra) {
    Call c = call_of(spec_for(f, "outline"));
    add_member(c, extra);
    return c;
}

} // namespace

TEST_CASE("placement run: the nailing area of the layout keeps the outline nails inside it",
          "[placement][c_api]") {
    Fixture f;
    // A nailing area that holds the whole 200 mm square: its nails all lie on the support edge, so
    // none is kept.
    Outcome o = run_call(f.editor,
                         call_with_limits(f, "\"shape\":{\"shape\":\"rectangle\",\"width_mm\":300,\"height_mm\":300}"),
                         NULL);
    REQUIRE(o.rc == 0);
    CHECK(loomora_placement_count(o.handle) == 0);
    loomora_placement_free(o.handle);

    // A nailing area that holds the left and right sides over 100 mm of height: the outline is
    // clipped to the
    // nailing area before the placement. Its two vertical sides are the support edge, so no nail
    // lies on them, and
    // the nails on the horizontal sides keep 2 mm from the vertical edges. The run is short of the
    // 100 requested.
    o = run_call(f.editor,
                 call_with_limits(f, "\"shape\":{\"shape\":\"rectangle\",\"width_mm\":200,\"height_mm\":100}"),
                 NULL);
    REQUIRE(o.rc == 0);
    const std::vector<loomora_nail> nails = nails_of(o.handle);
    REQUIRE_FALSE(nails.empty());
    CHECK(nails.size() < 100u);
    for (size_t k = 0; k < nails.size(); ++k) {
        CHECK(std::fabs(nails[k].y) <= 50.011);
        CHECK(std::fabs(nails[k].x) <= 98.011);
    }
    rapidjson::Document doc;
    doc.Parse(report_text(o.handle).c_str());
    REQUIRE_FALSE(doc.HasParseError());
    CHECK(std::string(doc["reason"].GetString()) == "min_distance");
    CHECK(doc["placed"].GetUint() == nails.size());

    // The caller adds the nails as a layout (the page's write, data-model.md section 5): the editor
    // gains one
    // layout, with the nails of the run.
    uint32_t added = 0;
    REQUIRE(loomora_editor_add_layout(f.editor, f.frame, "{\"name\":\"Narrow 100\"}", &nails[0],
                                      nails.size(), &added) == 0);
    rapidjson::Document layouts;
    layouts.Parse(layouts_text(f.editor).c_str());
    REQUIRE_FALSE(layouts.HasParseError());
    REQUIRE(layouts.Size() == 2u);
    bool found = false;
    for (rapidjson::SizeType i = 0; i < layouts.Size(); ++i) {
        if (layouts[i]["id"].GetUint() == added) {
            found = true;
            REQUIRE(layouts[i]["nail_count"].GetUint() == nails.size());
        }
    }
    REQUIRE(found);
    loomora_placement_free(o.handle);
}

TEST_CASE(
    "placement run: the nails of a layout with an offset lie inside the support at that offset",
    "[placement][c_api]") {
    Fixture f;
    // The layout is moved 75 mm along X. Its nails are stored relative to its own centre, so
    // shifted by the offset they must stay on the 200 mm square.
    REQUIRE(loomora_editor_layout_set_offset(f.editor, f.layout, 75.0, 0.0) == 0);
    // A 66 mm circle centred on the layout is the nailing area: at the origin of the nails it fits
    // the square only once the offset is applied.
    Outcome o = run_call(
        f.editor,
        call_with_limits(f, "\"shape\":{\"shape\":\"circle\",\"width_mm\":66,\"height_mm\":66}"),
        NULL);
    REQUIRE(o.rc == 0);
    const std::vector<loomora_nail> nails = nails_of(o.handle);
    REQUIRE(nails.size() > 0);
    for (size_t k = 0; k < nails.size(); ++k) {
        CHECK(std::fabs(nails[k].x + 75.0) <= 100.01);
        CHECK(std::fabs(nails[k].y) <= 100.01);
    }
    loomora_placement_free(o.handle);
}

TEST_CASE("placement run: a count above the maximum of the layout is refused with field count",
          "[placement][c_api]") {
    Fixture f;
    Outcome o = run_call(f.editor, call_with_limits(f, "\"max_nails\":99"), NULL);
    CHECK(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(o.field == "count");
    CHECK(o.handle == NULL);
    // The maximum is accepted: the run returns a handle (the outline of a plain support keeps no
    // nail).
    o = run_call(f.editor, call_with_limits(f, "\"max_nails\":100"), NULL);
    REQUIRE(o.rc == 0);
    REQUIRE(o.handle != NULL);
    CHECK(loomora_placement_count(o.handle) == 0);
    loomora_placement_free(o.handle);
}

TEST_CASE("placement run: a layout maximum below 5 is refused with field max_nails",
          "[placement][c_api]") {
    Fixture f;
    Outcome o = run_call(f.editor, call_with_limits(f, "\"max_nails\":4"), NULL);
    CHECK(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(o.field == "max_nails");
    CHECK(o.handle == NULL);
}

TEST_CASE("placement read: count, read and report of a handle with nails", "[placement][c_api]") {
    loomora_placement *h = new_placement_handle(line_result(), 2.0);
    REQUIRE(loomora_placement_count(h) == static_cast<int64_t>(kLineNails));

    // read: a buffer of fewer records is refused, the exact and the larger buffers take every nail.
    REQUIRE(loomora_placement_read(h, NULL, 0) == LOOMORA_ERR_CAPACITY);
    loomora_nail buf[kLineNails];
    REQUIRE(loomora_placement_read(h, buf, kLineNails - 1) == LOOMORA_ERR_CAPACITY);
    REQUIRE(loomora_placement_read(h, buf, kLineNails) == static_cast<int64_t>(kLineNails));
    for (uint32_t i = 0; i < kLineNails; ++i) {
        INFO(i);
        REQUIRE(buf[i].id == i + 1);
        REQUIRE(buf[i].kind == 1u);
        REQUIRE(buf[i].flags == 0u);
        REQUIRE(buf[i].x == static_cast<double>(i + 1));
        REQUIRE(buf[i].y == 0.0);
        REQUIRE(buf[i].diameter == 2.0);
        REQUIRE(buf[i].z == 0.0);
        REQUIRE(buf[i].length == 0.0);
        REQUIRE(buf[i].side == 0u);
        REQUIRE(buf[i].axis[0] == 0.0f);
        REQUIRE(buf[i].axis[1] == 0.0f);
        REQUIRE(buf[i].axis[2] == 0.0f);
        REQUIRE(buf[i].face_triangle == 0u);
    }
    loomora_nail larger[kLineNails + 2];
    REQUIRE(loomora_placement_read(h, larger, kLineNails + 2) == static_cast<int64_t>(kLineNails));

    // report: the size is asked with buf = NULL, a short buffer is refused, the exact one takes the text.
    const int64_t size = loomora_placement_report(h, NULL, 0);
    REQUIRE(size > 0);
    std::vector<char> text(static_cast<size_t>(size));
    REQUIRE(loomora_placement_report(h, &text[0], text.size() - 1) == LOOMORA_ERR_CAPACITY);
    REQUIRE(loomora_placement_report(h, &text[0], text.size()) == size);
    expect_report(h, kLineNails);
    rapidjson::Document doc;
    doc.Parse(report_text(h).c_str());
    REQUIRE(doc["placed_per_nailing_area"]["outer"].GetUint() == kLineNails);

    loomora_placement_free(h);
}

TEST_CASE("placement read: a handle without nails reads nothing", "[placement][c_api]") {
    placement::Params params = placement::Params();
    params.count = kLineNails;
    params.targets.outer = true;
    const placement::Geometry geometry = placement::Geometry();
    const placement::Result result = placement::run_method(params, geometry, NULL, NULL, NULL);
    loomora_placement *h = new_placement_handle(result, 2.0);
    REQUIRE(loomora_placement_count(h) == 0);
    REQUIRE(loomora_placement_read(h, NULL, 0) == 0);
    loomora_nail none[1];
    REQUIRE(loomora_placement_read(h, none, 1) == 0);
    expect_report(h, kLineNails);
    loomora_placement_free(h);
}

TEST_CASE("placement read: a NULL handle is refused and free accepts NULL", "[placement][c_api]") {
    loomora_nail buf[1];
    char text[8];
    REQUIRE(loomora_placement_count(NULL) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_placement_read(NULL, buf, 1) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_placement_report(NULL, text, sizeof text) == LOOMORA_ERR_INVALID);
    loomora_placement_free(NULL);
}

// The rows of loomora_placement_check (contracts/c-api-placement.md, Check).

namespace {

int32_t check_call(const loomora_editor *e, const std::string &json, int32_t has_image, std::string &field,
                   std::string &message) {
    char f[128];
    char m[256];
    f[0] = '\0';
    m[0] = '\0';
    const int32_t rc = loomora_placement_check(e, json.c_str(), has_image, f, sizeof f, m, sizeof m);
    field = f;
    message = m;
    return rc;
}

} // namespace

TEST_CASE("check: an empty name and a name used by a layout are refused with computed_name",
          "[placement][c_api][check]") {
    Fixture f;
    std::string field;
    std::string message;
    Spec empty = spec_for(f, "outline");
    empty.name = "";
    REQUIRE(check_call(f.editor, render(empty), 0, field, message) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(field == "computed_name");

    Spec taken = spec_for(f, "outline");
    taken.layout = f.layout + 1; // not the layout that has the name
    taken.name = "Circle 200";
    REQUIRE(check_call(f.editor, render(taken), 0, field, message) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(field == "computed_name");

    // The chosen layout may keep its own name: its nails are replaced.
    taken.layout = f.layout;
    REQUIRE(check_call(f.editor, render(taken), 0, field, message) == 0);
}

TEST_CASE("check: min_distance_mm 0 is refused with min_distance_mm", "[placement][c_api][check]") {
    Fixture f;
    std::string field;
    std::string message;
    Spec s = spec_for(f, "outline");
    s.min_distance = "0";
    REQUIRE(check_call(f.editor, render(s), 0, field, message) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(field == "min_distance_mm");
}

TEST_CASE("check: has_image 0 with edge or density is refused with image", "[placement][c_api][check]") {
    Fixture f;
    std::string field;
    std::string message;
    const char *placements[] = {"edge", "density"};
    for (size_t i = 0; i < 2; ++i) {
        INFO(placements[i]);
        REQUIRE(check_call(f.editor, render(spec_for(f, placements[i])), 0, field, message) ==
                LOOMORA_ERR_INVALID_ITEM);
        REQUIRE(field == "image");
    }
    REQUIRE(check_call(f.editor, render(spec_for(f, "outline")), 0, field, message) == 0);
    // A mesh without contours is the nailing-area-only grid and needs no image
    // (test_grid_without_image.cpp).
    REQUIRE(check_call(f.editor, render(spec_for(f, "mesh")), 0, field, message) == 0);
}

TEST_CASE("check: a valid input gives 0 with no message and the editor unchanged", "[placement][c_api][check]") {
    Fixture f;
    const std::string before = layouts_text(f.editor);
    std::string field;
    std::string message;
    REQUIRE(check_call(f.editor, render(spec_for(f, "edge")), 1, field, message) == 0);
    REQUIRE(message.empty());
    REQUIRE(layouts_text(f.editor) == before);
}

TEST_CASE("check: a NULL editor is refused with LOOMORA_ERR_INVALID", "[placement][c_api][check]") {
    Fixture f;
    std::string field;
    std::string message;
    REQUIRE(check_call(NULL, render(spec_for(f, "outline")), 0, field, message) == LOOMORA_ERR_INVALID);
}

TEST_CASE("check: a name used by another frame of the project is refused", "[placement][c_api][check]") {
    Fixture f;
    uint32_t chosen = 0;
    const uint32_t other = add_second_frame(f.editor, &chosen);
    Spec s = spec_for(f, "outline");
    s.frame = other;
    s.layout = chosen;
    s.name = "Circle 200";
    std::string field;
    std::string message;
    REQUIRE(check_call(f.editor, render(s), 0, field, message) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(field == "computed_name");
}

// The rows of loomora_placement_validate (contracts/c-api-placement.md, Validate). Its buffers start with
// a marker, so that a call which writes nothing is seen.

namespace {

struct Validation {
    int32_t rc;
    std::string field;
    std::string message;
    bool untouched; // field and message still hold the marker: nothing was written
};

Validation validate_call(const loomora_editor *e, const Call &c) {
    char field[128];
    char message[256];
    std::memset(field, '#', sizeof field - 1);
    std::memset(message, '#', sizeof message - 1);
    field[sizeof field - 1] = '\0';
    message[sizeof message - 1] = '\0';
    const loomora_placement_input in = c.input();
    Validation v;
    v.rc = loomora_placement_validate(e, &in, field, sizeof field, message, sizeof message);
    v.untouched = field[0] == '#' && message[0] == '#';
    v.field = v.untouched ? std::string() : std::string(field);
    v.message = v.untouched ? std::string() : std::string(message);
    return v;
}

// validate and run on the same input: the same code, and the same field when validate refuses; the run
// gives no handle then, and validate writes nothing when it accepts. Returns the code of both.
int32_t expect_same_as_run(const loomora_editor *e, const Call &c) {
    const Validation v = validate_call(e, c);
    const Outcome o = run_call(e, c, NULL);
    REQUIRE(v.rc == o.rc);
    if (v.rc == 0) {
        REQUIRE(v.untouched);
        REQUIRE(o.handle != NULL);
        loomora_placement_free(o.handle);
    } else {
        REQUIRE(o.handle == NULL);
        REQUIRE(v.field == o.field);
        if (v.rc == LOOMORA_ERR_INVALID_ITEM)
            REQUIRE(v.message.find(v.field + ": ") == 0);
    }
    return v.rc;
}

// A refusal of a rule of the input: validate and run agree, and the field is `field`.
void expect_refused_alike(const loomora_editor *e, const Call &c, const char *field) {
    REQUIRE(expect_same_as_run(e, c) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(validate_call(e, c).field == field);
}

// A square outline of `side_mm` millimetres a side, centred on the origin, and the frame of the same size.
void square_outline(Call &c, double side_mm) {
    const double h = side_mm / 2.0;
    c.outline.clear();
    add_point(c.outline, -h, -h);
    add_point(c.outline, h, -h);
    add_point(c.outline, h, h);
    add_point(c.outline, -h, h);
    c.width_mm = side_mm;
    c.height_mm = side_mm;
}

// A self-crossing outline (a bow-tie): the edge from (-100, -100) to (100, 100) crosses the edge from
// (100, -100) to (-100, 50). The lobes differ in area, so the signed area is not 0 (the area rule passes).
void bow_tie_outline(Call &c) {
    c.outline.clear();
    add_point(c.outline, -100.0, -100.0);
    add_point(c.outline, 100.0, 100.0);
    add_point(c.outline, 100.0, -100.0);
    add_point(c.outline, -100.0, 50.0);
}

// The mesh placement of the fixture with the given method and grid spacing (JSON number text).
Spec mesh_spec(const Fixture &f, const std::string &method, const std::string &spacing) {
    Spec s = spec_for(f, "mesh");
    s.method = "\"mesh\":{\"method\":\"" + method + "\",\"grid_spacing_mm\":" + spacing + "}";
    return s;
}

Spec adaptive_spec(const Fixture &f, const std::string &spacing) {
    return mesh_spec(f, "adaptive_grid", spacing);
}

Spec delaunay_spec(const Fixture &f, const std::string &spacing) {
    return mesh_spec(f, "delaunay_triangulation", spacing);
}

} // namespace

TEST_CASE("validate: a valid input gives 0 with no field or message and the editor unchanged",
          "[placement][c_api][validate]") {
    Fixture f;
    const std::string before = layouts_text(f.editor);
    const char *placements[] = {"outline", "edge", "density", "mesh"};
    for (size_t i = 0; i < 4; ++i) {
        INFO(placements[i]);
        const Validation v = validate_call(f.editor, call_of(spec_for(f, placements[i])));
        REQUIRE(v.rc == 0);
        REQUIRE(v.untouched);
    }
    const Validation delaunay = validate_call(f.editor, call_of(delaunay_spec(f, "5")));
    REQUIRE(delaunay.rc == 0);
    REQUIRE(delaunay.untouched);
    REQUIRE(layouts_text(f.editor) == before);
}

TEST_CASE("validate: a 2-vertex outline is refused as outline, as the run refuses it",
          "[placement][c_api][validate]") {
    Fixture f;
    Call two = call_of(spec_for(f, "outline"));
    two.outline.resize(2);
    const Validation v = validate_call(f.editor, two);
    REQUIRE(v.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.field == "outline");
    REQUIRE(v.message == "outline: must have from 3 to 100000 vertices");
    expect_refused_alike(f.editor, two, "outline");
}

TEST_CASE("validate: a 5000 mm frame at 1 mm spacing is refused as grid_spacing_mm, as the run does",
          "[placement][c_api][validate]") {
    Fixture f;
    Call adaptive = call_of(adaptive_spec(f, "1"));
    square_outline(adaptive, 5000.0);
    const Validation v = validate_call(f.editor, adaptive);
    REQUIRE(v.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.field == "grid_spacing_mm");
    REQUIRE(v.message == "grid_spacing_mm: the grid would have more than 4096 x 4096 cells");
    Probe probe = {0, 0, 0};
    const Outcome o = run_call(f.editor, adaptive, &probe);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(o.field == "grid_spacing_mm");
    REQUIRE(o.handle == NULL);
    REQUIRE(probe.calls == 0);

    Call delaunay = call_of(delaunay_spec(f, "1"));
    square_outline(delaunay, 5000.0);
    const Validation w = validate_call(f.editor, delaunay);
    REQUIRE(w.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(w.field == "grid_spacing_mm");
    REQUIRE(w.message == "grid_spacing_mm: the mesh would have more than 400,000 cells at this spacing; "
                         "increase the spacing");
}

TEST_CASE("validate: the adaptive grid cap is 4096 cells a side, on the requested spacing",
          "[placement][c_api][validate]") {
    Fixture f;
    Call at_cap = call_of(adaptive_spec(f, "1"));
    square_outline(at_cap, 4096.0);
    REQUIRE(validate_call(f.editor, at_cap).rc == 0);

    Call over_cap = call_of(adaptive_spec(f, "1"));
    square_outline(over_cap, 4097.0);
    const Validation v = validate_call(f.editor, over_cap);
    REQUIRE(v.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.field == "grid_spacing_mm");
}

TEST_CASE("validate: a bow-tie outline is refused as outline in the Delaunay mode, accepted adaptive",
          "[placement][c_api][validate]") {
    Fixture f;
    Call delaunay = call_of(delaunay_spec(f, "5"));
    bow_tie_outline(delaunay);
    const Validation v = validate_call(f.editor, delaunay);
    REQUIRE(v.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.field == "outline");
    REQUIRE(v.message ==
            "outline: the outline or an exclusion zone crosses or touches itself or another one");
    expect_refused_alike(f.editor, delaunay, "outline");

    Call adaptive = call_of(adaptive_spec(f, "5"));
    bow_tie_outline(adaptive);
    REQUIRE(validate_call(f.editor, adaptive).rc == 0);
    REQUIRE(expect_same_as_run(f.editor, adaptive) == 0);
}

TEST_CASE("validate: NULL editor, input, params_json or outline gives LOOMORA_ERR_INVALID",
          "[placement][c_api][validate]") {
    Fixture f;
    const Call c = call_of(spec_for(f, "outline"));
    const loomora_placement_input in = c.input();
    char field[32] = "keep";
    char message[32] = "keep";
    const size_t cap = sizeof field;

    REQUIRE(loomora_placement_validate(NULL, &in, field, cap, message, cap) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_placement_validate(f.editor, NULL, field, cap, message, cap) == LOOMORA_ERR_INVALID);

    loomora_placement_input no_params = in;
    no_params.params_json = NULL;
    REQUIRE(loomora_placement_validate(f.editor, &no_params, field, cap, message, cap) ==
            LOOMORA_ERR_INVALID);

    loomora_placement_input no_outline = in;
    no_outline.outline = NULL;
    REQUIRE(loomora_placement_validate(f.editor, &no_outline, field, cap, message, cap) ==
            LOOMORA_ERR_INVALID);

    loomora_placement_input no_exclusions = in;
    no_exclusions.exclusion_total = 1;
    REQUIRE(loomora_placement_validate(f.editor, &no_exclusions, field, cap, message, cap) ==
            LOOMORA_ERR_INVALID);

    REQUIRE(std::strcmp(field, "keep") == 0);
    REQUIRE(std::strcmp(message, "keep") == 0);
}

TEST_CASE("validate: a name used by a layout is refused as computed_name, editor unchanged",
          "[placement][c_api][validate]") {
    Fixture f;
    const std::string before = layouts_text(f.editor);
    Spec taken = spec_for(f, "outline");
    taken.layout = f.layout + 1; // not the layout that has the name
    taken.name = "Circle 200";
    const Validation v = validate_call(f.editor, call_of(taken));
    REQUIRE(v.rc == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(v.field == "computed_name");
    REQUIRE(v.message == "computed_name: a layout of the project already has this name");
    REQUIRE(layouts_text(f.editor) == before);
}

TEST_CASE("validate: refuses what the run refuses before its computation, with the same field",
          "[placement][c_api][validate]") {
    Fixture f;
    const std::string before = layouts_text(f.editor);

    Spec empty = spec_for(f, "outline");
    empty.name = "";
    expect_refused_alike(f.editor, call_of(empty), "computed_name");

    Spec few = spec_for(f, "outline");
    few.count = "4";
    expect_refused_alike(f.editor, call_of(few), "count");

    Spec no_distance = spec_for(f, "outline");
    no_distance.min_distance = "0";
    expect_refused_alike(f.editor, call_of(no_distance), "min_distance_mm");

    Call no_image = call_of(spec_for(f, "edge"));
    no_image.gray.clear();
    no_image.gray_width = 0;
    no_image.gray_height = 0;
    expect_refused_alike(f.editor, no_image, "image");

    Call wide = call_of(spec_for(f, "mesh"));
    with_image(wide, 5000, 1);
    expect_refused_alike(f.editor, wide, "image");

    Call no_width = call_of(spec_for(f, "outline"));
    no_width.width_mm = 0.0;
    expect_refused_alike(f.editor, no_width, "width_mm");

    Call not_finite = call_of(spec_for(f, "outline"));
    not_finite.outline[1].x = kNaN;
    expect_refused_alike(f.editor, not_finite, "outline");

    Call hole = call_of(spec_for(f, "outline"));
    hole.exclusion_counts.push_back(2);
    add_point(hole.exclusions, 0.0, 0.0);
    add_point(hole.exclusions, 1.0, 1.0);
    expect_refused_alike(f.editor, hole, "exclusions");

    // A zone so thin that no horizontal line through it has an interior point of 4 micrometres or more:
    // Triangle would have no hole for it, so the Delaunay mode refuses it before its computation.
    Call sliver = call_of(delaunay_spec(f, "5"));
    sliver.exclusion_counts.push_back(3);
    add_point(sliver.exclusions, -50.0, 0.0);
    add_point(sliver.exclusions, 50.0, 0.001);
    add_point(sliver.exclusions, -50.0, 0.002);
    expect_refused_alike(f.editor, sliver, "exclusions");
    REQUIRE(validate_call(f.editor, sliver).message ==
            "exclusions: no interior point of an exclusion zone was found");

    Call bow = call_of(delaunay_spec(f, "5"));
    bow_tie_outline(bow);
    expect_refused_alike(f.editor, bow, "outline");

    REQUIRE(layouts_text(f.editor) == before);
}
