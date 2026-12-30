// The motif request refuses a nailing area with no nail inside its shape (spec 011, US4, Q8). The
// nailing area is a 2 mm by 20 mm sliver. Hatching lines cross it, and each chord is 2 mm long, so
// a minimum distance above 2 mm drops every nail. Each case runs loomora_placement_run with the
// method motif and reads the answer of the handle.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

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

// The answer of a motif request: the report of the handle, parsed.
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

// A request of the method motif: hatching at 0 degrees with the step `step_mm`, and the minimum distance
// `min_distance_mm`. Both are JSON numbers as text.
std::string hatching_request(const std::string &step_mm, const std::string &min_distance_mm) {
    return "{\"method\":\"motif\",\"motif\":{\"pattern\":\"hatching\",\"hatching\":{\"angle_deg\":0,\"step_mm\":" +
           step_mm + "}},\"min_distance_mm\":" + min_distance_mm + ",\"nail_diameter_mm\":2}";
}

std::string text_of(const rapidjson::Value &doc, const char *member) {
    REQUIRE(doc.HasMember(member));
    REQUIRE(doc[member].IsString());
    return std::string(doc[member].GetString(), doc[member].GetStringLength());
}

// Runs the request on the sliver: 2 mm wide, 20 mm tall, centered on the origin, in a 100 mm frame. Fails the test
// when the run itself fails, because a refused motif is an answer and not an error.
void run_sliver(const std::string &params, Answer &answer) {
    Editor editor;
    const loomora_point corners[4] = {{-1.0, -10.0}, {1.0, -10.0}, {1.0, 10.0}, {-1.0, 10.0}};
    loomora_placement_input in = loomora_placement_input();
    in.params_json = params.c_str();
    in.width_mm = 100.0;
    in.height_mm = 100.0;
    in.outline = corners;
    in.outline_count = 4;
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

} // namespace

TEST_CASE("test_motif_nailing_area_with_no_nail_inside_is_refused", "[placement][motif]") {
    // Four lines cross the sliver at 5 mm steps, each chord is 2 mm, and the minimum distance is 3
    // mm: every nail is dropped. The answer names the nailing area reason of spec 011, not
    // no_string_fits.
    Answer answer;
    run_sliver(hatching_request("5", "3"), answer);
    CHECK(answer.nails == 0);
    CHECK(text_of(answer.doc, "status") == "refused");
    CHECK(text_of(answer.doc, "code") == "no_nail_in_shape");
    CHECK(text_of(answer.doc, "reason") == "no nail of the layout lies in the shape");
}

TEST_CASE("test_motif_nailing_area_chord_ends_on_its_edge_keep_no_nail", "[placement][motif]") {
    // The same sliver with a minimum distance of 1.5 mm. The sliver is the support, so the ends of
    // the four 2 mm chords lie on its edge: every end is dropped for the minimum distance (eight
    // nails). The answer is accepted with no nail, and the refusals are counted in
    // dropped_min_distance.
    Answer answer;
    run_sliver(hatching_request("5", "1.5"), answer);
    CHECK(text_of(answer.doc, "status") == "ok");
    CHECK(answer.nails == 0);
    REQUIRE(answer.doc["dropped_min_distance"].IsUint64());
    CHECK(answer.doc["dropped_min_distance"].GetUint64() == 8u);
}

TEST_CASE("test_motif_nailing_area_with_no_line_keeps_no_string_fits", "[placement][motif]") {
    // A 50 mm step leaves no line across the sliver. That is the V4 refusal of spec 010, not the
    // nailing area reason.
    Answer answer;
    run_sliver(hatching_request("50", "1.5"), answer);
    CHECK(answer.nails == 0);
    CHECK(text_of(answer.doc, "status") == "refused");
    CHECK(text_of(answer.doc, "code") == "no_string_fits");
}
