// The method `motif` of Compute nails (spec 010, T051, contracts/motif-layout.md sections 2 and 3),
// through the public C API: loomora_placement_run with "method":"motif". Written for T098 (coverage
// of the motif method): before this file the method was reached only through test_vector_run.cpp,
// which places a motif and does not read the answer. Expected values come from
// contracts/motif-layout.md and data-model.md section 3, not from the implementation.
//
// The request members are method, motif, min_distance_mm and nail_diameter_mm (required, Q17 of the
// owner's recommendations), and string_diameter_mm, max_nails and image_type (optional). An
// accepted motif is the answer
// {"status":"ok","nail_count","dropped_lines","dropped_min_distance","refused_strings","motif"}
// in the report of the handle, with the nails of the motif as the records of the handle. A refused
// motif is an answer
// too (return 0, no nail): {"status":"refused","code", "reason"} with the code and the text of
// data-model.md section 3. A member of the request that is missing or has the wrong type is refused
// with LOOMORA_ERR_INVALID_ITEM and its name in `field`.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"

namespace {

// A project to give an editor to loomora_placement_run. The run writes nothing to it.
struct Editor {
    loomora_editor *e;
    Editor() : e(NULL) { REQUIRE(basic_project::create(&e) == 0); }
    ~Editor() { loomora_editor_close(e); }

  private:
    Editor(const Editor &);
    Editor &operator=(const Editor &);
};

// The square support centered on the origin, in a 100 mm frame. Its half side is `half_mm`: the
// 50 mm square by default, or the 100 mm square of kWideHalfMm, which keeps 25 mm of clearance
// around the 50 mm image.
const double kWideHalfMm = 50.0;

struct Input {
    std::vector<loomora_point> outline;
    explicit Input(double half_mm = 25.0) {
        const double h = half_mm;
        const loomora_point corners[4] = {{-h, -h}, {h, -h}, {h, h}, {-h, h}};
        outline.assign(corners, corners + 4);
    }
    loomora_placement_input make(const std::string &params) const {
        loomora_placement_input in = loomora_placement_input();
        in.params_json = params.c_str();
        in.width_mm = 100.0;
        in.height_mm = 100.0;
        in.outline = &outline[0];
        in.outline_count = outline.size();
        return in;
    }
};

const char kHatching45[] = "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5}}";
const char kHatching0[] = "{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":0,\"step_mm\":5}}";

// The members of a request with a 2 mm minimum distance, or a 3 mm one, and a 2 mm nail.
const char kMembers[] = ",\"min_distance_mm\":2,\"nail_diameter_mm\":2";
const char kMembers3[] = ",\"min_distance_mm\":3,\"nail_diameter_mm\":2";

// The side of the gray raster of the tests, in pixels (one pixel per millimeter of the 100 mm frame).
const std::size_t kImageSide = 100;

// A request of the method motif with `extra` members (each starting with a comma) after the motif.
std::string request(const std::string &motif, const std::string &extra) {
    return "{\"method\":\"motif\",\"motif\":" + motif + extra + "}";
}

// The answer of an accepted or refused motif: the report of the handle, parsed.
struct Answer {
    loomora_placement *handle;
    rapidjson::Document doc;
    int64_t nails;
    Answer() : handle(NULL), nails(-1) {}
    ~Answer() { loomora_placement_free(handle); }

  private:
    Answer(const Answer &);
    Answer &operator=(const Answer &);
};

void run_ok(Editor &editor, const std::string &params, Answer &answer,
            const std::vector<uint8_t> *gray = NULL, double half_mm = 25.0) {
    Input input(half_mm);
    loomora_placement_input in = input.make(params);
    if (gray != NULL) {
        in.gray = &(*gray)[0];
        in.gray_width = static_cast<uint32_t>(kImageSide);
        in.gray_height = static_cast<uint32_t>(kImageSide);
    }
    char field[128];
    std::memset(field, 0, sizeof field);
    REQUIRE(loomora_placement_run(editor.e, &in, NULL, NULL, &answer.handle, field, sizeof field) == 0);
    REQUIRE(answer.handle != NULL);
    answer.nails = loomora_placement_count(answer.handle);
    const int64_t size = loomora_placement_report(answer.handle, NULL, 0);
    REQUIRE(size > 0);
    std::string text(static_cast<std::size_t>(size), '\0');
    REQUIRE(loomora_placement_report(answer.handle, &text[0], text.size()) == size);
    answer.doc.Parse(text.c_str(), text.size());
    REQUIRE_FALSE(answer.doc.HasParseError());
    REQUIRE(answer.doc.IsObject());
}

// The request is refused with LOOMORA_ERR_INVALID_ITEM and `field` names `name`.
void run_refused_member(Editor &editor, const std::string &params, const char *name) {
    INFO(params);
    Input input;
    const loomora_placement_input in = input.make(params);
    loomora_placement *out = NULL;
    char field[128];
    std::memset(field, 0, sizeof field);
    REQUIRE(loomora_placement_run(editor.e, &in, NULL, NULL, &out, field, sizeof field) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(out == NULL);
    CHECK(std::string(field) == name);
}

std::string text_of(const rapidjson::Value &doc, const char *member) {
    REQUIRE(doc.HasMember(member));
    REQUIRE(doc[member].IsString());
    return std::string(doc[member].GetString(), doc[member].GetStringLength());
}

// The image as a gray raster of kImageSide by kImageSide pixels over the 100 mm frame: one pixel is
// 1 mm, row 0 at the top. Luma 0 inside the 50 mm square (pixels 25 to 74) and 255 outside it. With
// `hole`, a 20 mm light square (pixels 40 to 59) is cut out of its center.
std::vector<uint8_t> square_image(bool hole) {
    std::vector<uint8_t> gray(kImageSide * kImageSide, static_cast<uint8_t>(255));
    for (std::size_t y = 25; y < 75; ++y) {
        for (std::size_t x = 25; x < 75; ++x)
            gray[y * kImageSide + x] = 0;
    }
    if (hole) {
        for (std::size_t y = 40; y < 60; ++y) {
            for (std::size_t x = 40; x < 60; ++x)
                gray[y * kImageSide + x] = 255;
        }
    }
    return gray;
}

// The records of the answer, in order.
std::vector<loomora_nail> records_of(const Answer &answer) {
    std::vector<loomora_nail> nails(static_cast<std::size_t>(answer.nails));
    if (!nails.empty())
        REQUIRE(loomora_placement_read(answer.handle, &nails[0], nails.size()) == answer.nails);
    return nails;
}

// The records with bit 2 of flags (the corner bit of a nail) set.
std::size_t corner_count(const std::vector<loomora_nail> &nails) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < nails.size(); ++i) {
        if ((nails[i].flags & 4u) != 0)
            ++count;
    }
    return count;
}

// The corner records at (x, y) mm of the kind.
std::size_t corners_at(const std::vector<loomora_nail> &nails, double x, double y, uint32_t kind) {
    std::size_t count = 0;
    for (std::size_t i = 0; i < nails.size(); ++i) {
        if ((nails[i].flags & 4u) != 0 && nails[i].x == x && nails[i].y == y && nails[i].kind == kind)
            ++count;
    }
    return count;
}

} // namespace

TEST_CASE("test_motif_method_requires_nail_diameter", "[placement][motif]") {
    // The contract names the member of the method `motif`: nail_diameter_mm is required, as the layout parameters of the
    // jobs module require it (a layout without one is refused). A value that is not above 0 and at most 100 is refused.
    Editor editor;
    run_refused_member(editor, request(kHatching45, ",\"min_distance_mm\":2"), "nail_diameter_mm");
    run_refused_member(editor, request(kHatching45, ",\"min_distance_mm\":2,\"nail_diameter_mm\":0"), "nail_diameter_mm");
    run_refused_member(editor, request(kHatching45, ",\"min_distance_mm\":2,\"nail_diameter_mm\":100.5"),
                       "nail_diameter_mm");
    run_refused_member(editor, request(kHatching45, ",\"min_distance_mm\":2,\"nail_diameter_mm\":\"2\""),
                       "nail_diameter_mm");
    Answer answer;
    run_ok(editor, request(kHatching45, ",\"min_distance_mm\":2,\"nail_diameter_mm\":2"), answer);
    CHECK(text_of(answer.doc, "status") == "ok");
}

TEST_CASE("test_motif_method_requires_min_distance_and_motif", "[placement][motif]") {
    // contracts/motif-layout.md section 2, Fields: motif and min_distance_mm are required.
    Editor editor;
    run_refused_member(editor, request(kHatching45, ",\"nail_diameter_mm\":2"), "min_distance_mm");
    run_refused_member(editor, request(kHatching45, ",\"min_distance_mm\":0,\"nail_diameter_mm\":2"), "min_distance_mm");
    run_refused_member(editor, "{\"method\":\"motif\",\"min_distance_mm\":2,\"nail_diameter_mm\":2}", "motif");
    run_refused_member(editor, "{\"method\":\"motif\",\"motif\":3,\"min_distance_mm\":2,\"nail_diameter_mm\":2}", "motif");
}

TEST_CASE("test_motif_method_ok_answer", "[placement][motif]") {
    // contracts/motif-layout.md section 3, Success: status ok, nail_count, dropped_lines,
    // dropped_min_distance, refused_strings and the motif with every member written out. The nails
    // of the handle are those of the answer, ids 1 to N. The 50 mm image lies inside a 100 mm
    // support, so no nail is on the support edge.
    Editor editor;
    Answer answer;
    const std::vector<uint8_t> gray = square_image(false);
    run_ok(editor, request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45}}",
                           ",\"min_distance_mm\":2,\"nail_diameter_mm\":2"),
           answer, &gray, kWideHalfMm);
    CHECK(text_of(answer.doc, "status") == "ok");
    REQUIRE(answer.doc["nail_count"].IsUint64());
    CHECK(static_cast<int64_t>(answer.doc["nail_count"].GetUint64()) == answer.nails);
    CHECK(answer.nails > 0);
    CHECK(answer.doc["dropped_lines"].GetUint64() == 0u);
    CHECK(answer.doc["dropped_min_distance"].GetUint64() == 0u);
    CHECK(answer.doc["refused_strings"].GetUint64() == 0u);
    // The step_mm that the request left out is written with its default of 5 mm.
    REQUIRE(answer.doc.HasMember("motif"));
    const rapidjson::Value &motif = answer.doc["motif"];
    CHECK(text_of(motif, "pattern") == "hatching");
    REQUIRE(motif.HasMember("hatching"));
    CHECK(motif["hatching"]["angle_deg"].GetDouble() == 45.0);
    CHECK(motif["hatching"]["step_mm"].GetDouble() == 5.0);
    std::vector<loomora_nail> nails(static_cast<std::size_t>(answer.nails));
    REQUIRE(loomora_placement_read(answer.handle, &nails[0], nails.size()) == answer.nails);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        CHECK(nails[i].id == static_cast<std::uint32_t>(i + 1));
        CHECK(nails[i].diameter == 2.0);
    }
}

TEST_CASE("test_motif_method_ignores_fit_member", "[placement][motif]") {
    // A fit member is not read: the run is the same with it and without it.
    Editor editor;
    const std::vector<uint8_t> dark(kImageSide * kImageSide, 0);
    const std::string members = ",\"min_distance_mm\":2,\"nail_diameter_mm\":2";
    Answer plain;
    run_ok(editor, request(kHatching0, members), plain, &dark);
    Answer with_fit;
    run_ok(editor, request(kHatching0, members + ",\"fit\":\"circular\""), with_fit, &dark);
    CHECK(text_of(with_fit.doc, "status") == "ok");
    CHECK(with_fit.nails == plain.nails);
}

TEST_CASE("test_motif_method_refusals_are_answers", "[placement][motif]") {
    // data-model.md section 3: a refused motif is an answer with the code and the reason, and no
    // nail. The order of the checks is the image, the parameters, V1, V2, V4, then V3.
    Editor editor;
    const std::string base = ",\"min_distance_mm\":2,\"nail_diameter_mm\":2";
    SECTION("a photograph is refused with not_solid_shapes") {
        Answer answer;
        run_ok(editor, request(kHatching45, base + ",\"image_type\":\"photograph\""), answer);
        CHECK(answer.nails == 0);
        CHECK(text_of(answer.doc, "status") == "refused");
        CHECK(text_of(answer.doc, "code") == "not_solid_shapes");
        CHECK(text_of(answer.doc, "reason") == "the image is not solid shapes");
    }
    SECTION("V1: a step below the spool string diameter") {
        Answer answer;
        run_ok(editor, request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":2}}",
                               base + ",\"string_diameter_mm\":3"),
               answer);
        CHECK(answer.nails == 0);
        CHECK(text_of(answer.doc, "code") == "step_below_string_diameter");
    }
    SECTION("V2: a cell below the layout minimum distance") {
        Answer answer;
        run_ok(editor,
               request("{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{\"shape\":\"squares\","
                       "\"cell_size_mm\":1}}",
                       base),
               answer);
        CHECK(answer.nails == 0);
        CHECK(text_of(answer.doc, "code") == "cell_below_min_distance");
        CHECK(text_of(answer.doc, "reason") ==
              "polygonal_patterns.cell_size_mm (1 mm) is below the layout minimum distance (2 mm)");
    }
    SECTION("V4: a step larger than the shape") {
        Answer answer;
        run_ok(editor, request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":100}}", base), answer);
        CHECK(answer.nails == 0);
        CHECK(text_of(answer.doc, "code") == "no_string_fits");
        CHECK(text_of(answer.doc, "reason") ==
              "no string of the pattern fits the shape: no line of hatching crosses the shape at this step");
    }
    SECTION("V3: more nails than the maximum of the layout") {
        // The cap counts the nails kept after the support edge check, so the image lies inside the
        // support.
        Answer answer;
        const std::vector<uint8_t> gray = square_image(false);
        run_ok(editor, request(kHatching45, base + ",\"max_nails\":5"), answer, &gray, kWideHalfMm);
        CHECK(answer.nails == 0);
        CHECK(text_of(answer.doc, "code") == "nail_cap_exceeded");
    }
    SECTION("a value out of its range and a member of another pattern") {
        Answer range;
        run_ok(editor, request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":0.5}}", base), range);
        CHECK(text_of(range.doc, "code") == "parameter_out_of_range");
        Answer foreign;
        run_ok(editor,
               request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"spacing_mm\":5}}", base), foreign);
        CHECK(text_of(foreign.doc, "code") == "foreign_member");
        Answer decimals;
        run_ok(editor, request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5.0005}}", base),
               decimals);
        CHECK(text_of(decimals.doc, "code") == "too_many_decimals");
        Answer token;
        run_ok(editor, request("{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{\"shape\":\"hexagons\"}}", base),
               token);
        CHECK(text_of(token.doc, "code") == "unknown_token");
    }
}

namespace {

// The answer of loomora_placement_validate and of loomora_placement_check for a request: the return code, the field and
// the message. Neither places nails, and a motif request needs no "frame".
struct Verdict {
    int32_t code;
    std::string field;
    std::string message;
    Verdict() : code(0) {}
};

Verdict validate_of(Editor &editor, const std::string &params) {
    INFO(params);
    Input input;
    const loomora_placement_input in = input.make(params);
    char field[128];
    char message[512];
    std::memset(field, 0, sizeof field);
    std::memset(message, 0, sizeof message);
    Verdict v;
    v.code = loomora_placement_validate(editor.e, &in, field, sizeof field, message, sizeof message);
    v.field = field;
    v.message = message;
    return v;
}

Verdict check_of(Editor &editor, const std::string &params, int32_t has_image) {
    INFO(params);
    char field[128];
    char message[512];
    std::memset(field, 0, sizeof field);
    std::memset(message, 0, sizeof message);
    Verdict v;
    v.code = loomora_placement_check(editor.e, params.c_str(), has_image, field, sizeof field,
                                     message, sizeof message);
    v.field = field;
    v.message = message;
    return v;
}

// The reason that loomora_placement_run gives for a request that it refuses as an answer.
std::string run_reason(Editor &editor, const std::string &params,
                       const std::vector<uint8_t> *gray = NULL, double half_mm = 25.0) {
    Answer answer;
    run_ok(editor, params, answer, gray, half_mm);
    CHECK(text_of(answer.doc, "status") == "refused");
    return text_of(answer.doc, "reason");
}

} // namespace

TEST_CASE("test_motif_validate_passes_a_valid_request_without_frame", "[placement][motif]") {
    // A motif request has no "frame" and no image rule: validate and check answer passed, with no
    // field and no message, as for a valid layout placement. The image type solid_shapes is
    // accepted.
    Editor editor;
    const std::string base = ",\"min_distance_mm\":2,\"nail_diameter_mm\":2";
    const std::string ok = request(kHatching45, base);
    const Verdict validated = validate_of(editor, ok);
    CHECK(validated.code == 0);
    CHECK(validated.field.empty());
    CHECK(validated.message.empty());
    for (int32_t has_image = 0; has_image < 2; ++has_image) {
        const Verdict checked = check_of(editor, ok, has_image);
        CHECK(checked.code == 0);
        CHECK(checked.field.empty());
        CHECK(checked.message.empty());
    }
    CHECK(validate_of(editor,
                      request(kHatching45,
                              base + ",\"image_type\":\"solid_shapes\",\"string_diameter_mm\":1"))
              .code == 0);
}

TEST_CASE("test_motif_validate_names_the_member_of_the_request", "[placement][motif]") {
    // A member that is missing or out of its type or range is refused as the run refuses it: LOOMORA_ERR_INVALID_ITEM,
    // the message "<field>: <why>" and the field before the colon.
    Editor editor;
    const std::string two = ",\"min_distance_mm\":2,\"nail_diameter_mm\":2";
    struct Case {
        std::string params;
        const char *field;
    };
    const Case cases[] = {
        {request(kHatching45, ",\"min_distance_mm\":2"), "nail_diameter_mm"},
        {request(kHatching45, ",\"nail_diameter_mm\":2"), "min_distance_mm"},
        {"{\"method\":\"motif\",\"min_distance_mm\":2,\"nail_diameter_mm\":2}", "motif"},
        {request(kHatching45, two + ",\"string_diameter_mm\":0"), "string_diameter_mm"},
        {request(kHatching45, two + ",\"max_nails\":0"), "max_nails"},
        {request(kHatching45, two + ",\"max_nails\":4"), "max_nails"},
        {request(kHatching45, two + ",\"image_type\":\"drawing\""), "image_type"},
    };
    for (std::size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        INFO(cases[i].params);
        const Verdict validated = validate_of(editor, cases[i].params);
        CHECK(validated.code == LOOMORA_ERR_INVALID_ITEM);
        CHECK(validated.field == cases[i].field);
        CHECK(validated.message.compare(0, validated.field.size() + 2, validated.field + ": ") == 0);
        const Verdict checked = check_of(editor, cases[i].params, 0);
        CHECK(checked.code == LOOMORA_ERR_INVALID_ITEM);
        CHECK(checked.field == cases[i].field);
        CHECK(checked.message == validated.message);
        // The run refuses the same request with the same code and field.
        run_refused_member(editor, cases[i].params, cases[i].field);
    }
}

TEST_CASE("test_motif_validate_gives_the_reason_of_the_run", "[placement][motif]") {
    // The refusals that the run gives as answers (the image, the parameters of the motif, V1, V2)
    // are refused by validate and check with LOOMORA_ERR_INVALID_ITEM, the message equal to the
    // reason of the answer and the field the member that the reason starts with (image_type for a
    // photograph).
    Editor editor;
    const std::string base = ",\"min_distance_mm\":2,\"nail_diameter_mm\":2";
    struct Case {
        std::string params;
        const char *field;
    };
    const Case cases[] = {
        {request(kHatching45, base + ",\"image_type\":\"photograph\""), "image_type"},
        {request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":0.5}}",
                 base),
         "hatching.step_mm"},
        {request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"spacing_mm\":5}}",
                 base),
         "spacing_mm"},
        {request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":2}}",
                 base + ",\"string_diameter_mm\":3"),
         "hatching.step_mm"},
        {request("{\"pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{\"shape\":"
                 "\"squares\",\"cell_size_mm\":1}}",
                 base),
         "polygonal_patterns.cell_size_mm"},
        {request("{\"pattern\":\"cubes\"}", base), "pattern"},
        {request("{\"hatching\":{}}", base), "pattern"},
    };
    for (std::size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        INFO(cases[i].params);
        const std::string reason = run_reason(editor, cases[i].params);
        const Verdict validated = validate_of(editor, cases[i].params);
        CHECK(validated.code == LOOMORA_ERR_INVALID_ITEM);
        CHECK(validated.message == reason);
        CHECK(validated.field == cases[i].field);
        const Verdict checked = check_of(editor, cases[i].params, 1);
        CHECK(checked.code == LOOMORA_ERR_INVALID_ITEM);
        CHECK(checked.message == reason);
        CHECK(checked.field == cases[i].field);
    }
}

TEST_CASE("test_motif_validate_does_not_place", "[placement][motif]") {
    // V4 (a step larger than the shape) and V3 (more nails than max_nails) need the nails: the run refuses them,
    // validate and check do not place and pass.
    Editor editor;
    const std::string base = ",\"min_distance_mm\":2,\"nail_diameter_mm\":2";
    const std::string v4 = request("{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":100}}", base);
    const std::string v3 = request(kHatching45, base + ",\"max_nails\":5");
    CHECK(run_reason(editor, v4).size() > 0);
    // Without an image the shape is the support, and every nail of the pattern lies on its edge. V3
    // needs an image inside the support, so that the run keeps nails to count.
    const std::vector<uint8_t> gray = square_image(false);
    CHECK(run_reason(editor, v3, &gray, kWideHalfMm).find("above the limit of 5") !=
          std::string::npos);
    CHECK(validate_of(editor, v4).code == 0);
    CHECK(validate_of(editor, v3).code == 0);
    CHECK(check_of(editor, v4, 0).code == 0);
    CHECK(check_of(editor, v3, 0).code == 0);
}

TEST_CASE("test_motif_validate_leaves_layout_requests_alone", "[placement][motif]") {
    // A request whose method is not motif is still read as a layout placement: it needs "frame".
    Editor editor;
    const Verdict v = validate_of(editor, "{\"method\":\"outline\",\"min_distance_mm\":2,\"nail_diameter_mm\":2}");
    CHECK(v.code != 0);
}

TEST_CASE("test_motif_method_corner_nails_on_the_hole_and_not_on_the_support_edge",
          "[placement][motif]") {
    // The sharp corners of the traced image get one nail each, unless they lie closer than the
    // minimum distance to the support edge. The 50 mm square is the support too, so its four
    // corners at (+-25, +-25) mm lie on the edge and are dropped (reason min_distance). The four
    // corners of the 20 mm hole at (+-10, +-10) mm are exclusion_boundary nails with bit 2 of
    // flags. The hatching ends (0 degrees, 5 mm step, lines at -22.5 to 22.5 mm) at x = +-25 mm
    // lie on the edge and are dropped too. The ends at x = +-10 mm keep kind interior and no corner
    // bit. The nearest kept hatching end is 2.5 mm from every hole corner, so a 2 mm minimum
    // distance keeps the four of them. The kept nails are the 8 hatching ends and the 4 hole
    // corners.
    Editor editor;
    const std::vector<uint8_t> gray = square_image(true);
    Answer answer;
    run_ok(editor, request(kHatching0, kMembers), answer, &gray);
    CHECK(text_of(answer.doc, "status") == "ok");
    const std::vector<loomora_nail> nails = records_of(answer);
    REQUIRE(nails.size() == 12u);
    CHECK(corner_count(nails) == 4);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        if ((nails[i].flags & 4u) == 0) {
            CHECK(nails[i].kind == 3);
            CHECK(nails[i].flags == 0u);
        }
    }
    const double outer[4][2] = {{-25, -25}, {-25, 25}, {25, -25}, {25, 25}};
    const double hole[4][2] = {{-10, -10}, {-10, 10}, {10, -10}, {10, 10}};
    for (std::size_t k = 0; k < 4; ++k) {
        CHECK(corners_at(nails, outer[k][0], outer[k][1], 1) == 0);
        CHECK(corners_at(nails, hole[k][0], hole[k][1], 2) == 1);
    }
    REQUIRE(answer.doc["nail_count"].IsUint64());
    CHECK(answer.doc["nail_count"].GetUint64() == nails.size());
    REQUIRE(answer.doc["dropped_min_distance"].IsUint64());
    CHECK(answer.doc["dropped_min_distance"].GetUint64() == 24u);
}

TEST_CASE("test_motif_method_plain_square_gives_four_corner_nails", "[placement][motif]") {
    // A square without a hole has four corners, all boundary nails with bit 2 of flags. The support
    // is wider than the square, so the corners keep the minimum distance from its edge.
    Editor editor;
    const std::vector<uint8_t> gray = square_image(false);
    Answer answer;
    run_ok(editor, request(kHatching0, kMembers), answer, &gray, kWideHalfMm);
    const std::vector<loomora_nail> nails = records_of(answer);
    CHECK(corner_count(nails) == 4);
    CHECK(corners_at(nails, -25, -25, 1) == 1);
    CHECK(corners_at(nails, -25, 25, 1) == 1);
    CHECK(corners_at(nails, 25, -25, 1) == 1);
    CHECK(corners_at(nails, 25, 25, 1) == 1);
}

TEST_CASE("test_motif_method_corner_nail_closer_than_min_distance_is_dropped", "[placement][motif]") {
    // The nearest hatching end is 2.5 mm from every corner, so a 3 mm minimum distance drops all eight corners. The
    // hatching ends are the same as with a 2 mm minimum distance, and nail_count counts them alone.
    // The support is wider than the image, so no nail is dropped for its edge.
    Editor editor;
    const std::vector<uint8_t> gray = square_image(true);
    Answer kept;
    run_ok(editor, request(kHatching0, kMembers), kept, &gray, kWideHalfMm);
    Answer dropped;
    run_ok(editor, request(kHatching0, kMembers3), dropped, &gray, kWideHalfMm);
    const std::vector<loomora_nail> nails = records_of(dropped);
    REQUIRE(nails.size() > 0);
    CHECK(corner_count(nails) == 0);
    for (std::size_t i = 0; i < nails.size(); ++i)
        CHECK(nails[i].kind == 3);
    CHECK(static_cast<std::size_t>(dropped.nails) + 8 == static_cast<std::size_t>(kept.nails));
    REQUIRE(dropped.doc["nail_count"].IsUint64());
    CHECK(dropped.doc["nail_count"].GetUint64() == nails.size());
}

namespace {

// The distance in mm from a nail to the edge of the square support of half side `half_mm`, centered
// on the origin. The nail lies inside the support.
double edge_distance_of(const loomora_nail &nail, double half_mm) {
    return std::min(half_mm - std::fabs(nail.x), half_mm - std::fabs(nail.y));
}

// The count of nails dropped for the minimum distance to the support edge, from the answer.
std::size_t dropped_min_distance_of(const Answer &answer) {
    REQUIRE(answer.doc["dropped_min_distance"].IsUint64());
    return static_cast<std::size_t>(answer.doc["dropped_min_distance"].GetUint64());
}

} // namespace

TEST_CASE("test_motif_method_nails_keep_the_minimum_distance_from_the_edge",
          "[placement][motif]") {
    // The support is a 52 mm square and the image the 50 mm square with its 20 mm hole. The
    // hatching ends at x = +-25 mm lie 1 mm from the support edge, under the 2 mm minimum distance:
    // 20 of them are dropped, and the four outer corners too. The ends at x = +-10 mm and the hole
    // corners lie 16 mm from the edge and are kept. The kept nails keep their order: they are the
    // nails of the same run on a wide support, without the dropped ones.
    Editor editor;
    const std::vector<uint8_t> gray = square_image(true);
    Answer tight;
    run_ok(editor, request(kHatching0, kMembers), tight, &gray, 26.0);
    Answer loose;
    run_ok(editor, request(kHatching0, kMembers), loose, &gray, kWideHalfMm);

    CHECK(text_of(tight.doc, "status") == "ok");
    CHECK(tight.nails == 12);
    CHECK(dropped_min_distance_of(tight) == 24u);
    const std::vector<loomora_nail> kept = records_of(tight);
    REQUIRE(kept.size() == 12u);
    for (std::size_t i = 0; i < kept.size(); ++i) {
        INFO("nail " << i);
        CHECK(edge_distance_of(kept[i], 26.0) >= 2.0);
    }

    CHECK(dropped_min_distance_of(loose) == 0u);
    const std::vector<loomora_nail> all = records_of(loose);
    std::vector<loomora_nail> expected;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (edge_distance_of(all[i], 26.0) >= 2.0)
            expected.push_back(all[i]);
    }
    REQUIRE(kept.size() == expected.size());
    for (std::size_t i = 0; i < kept.size(); ++i) {
        INFO("nail " << i);
        CHECK(kept[i].x == expected[i].x);
        CHECK(kept[i].y == expected[i].y);
        CHECK(kept[i].kind == expected[i].kind);
        CHECK(kept[i].flags == expected[i].flags);
    }
}

TEST_CASE("test_motif_method_nails_far_from_the_edge_are_all_kept", "[placement][motif]") {
    // A 100 mm support around the 50 mm square with its hole: every hatching end and every corner
    // lies 25 mm or more from the edge, so none is dropped. The run keeps the 28 hatching ends and
    // the 8 corners of the image.
    Editor editor;
    const std::vector<uint8_t> gray = square_image(true);
    Answer answer;
    run_ok(editor, request(kHatching0, kMembers), answer, &gray, kWideHalfMm);
    CHECK(text_of(answer.doc, "status") == "ok");
    CHECK(answer.nails == 36);
    CHECK(dropped_min_distance_of(answer) == 0u);
    const std::vector<loomora_nail> nails = records_of(answer);
    CHECK(corner_count(nails) == 8);
    CHECK(corners_at(nails, -25, -25, 1) == 1);
    CHECK(corners_at(nails, -25, 25, 1) == 1);
    CHECK(corners_at(nails, 25, -25, 1) == 1);
    CHECK(corners_at(nails, 25, 25, 1) == 1);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(edge_distance_of(nails[i], kWideHalfMm) >= 25.0);
    }
}

TEST_CASE("test_motif_method_triangulation_nails_on_the_edge_are_dropped", "[placement][motif]") {
    // The triangulation puts nails along the outline of the 50 mm square, 1 mm inside a 52 mm
    // support. Those nails are dropped for the minimum distance, and the interior nails that keep
    // 2 mm from the edge are kept.
    Editor editor;
    const std::vector<uint8_t> gray = square_image(false);
    const std::string motif =
        "{\"pattern\":\"triangulation\",\"triangulation\":{\"spacing_mm\":5}}";
    Answer answer;
    run_ok(editor, request(motif, kMembers), answer, &gray, 26.0);
    CHECK(text_of(answer.doc, "status") == "ok");
    CHECK(dropped_min_distance_of(answer) > 0u);
    CHECK(answer.nails > 0);
    const std::vector<loomora_nail> nails = records_of(answer);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        INFO("nail " << i);
        CHECK(edge_distance_of(nails[i], 26.0) >= 2.0);
    }
}
