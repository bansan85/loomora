// C API of the composition (spec 007, T026; contracts/c-api.md, sections 1 and 4): containment of a layout on
// its support through loomora_composition_fit_check. The cases are those of section 4: nails inside, one nail
// outside (field offset), a nail exactly on the border, a non-finite offset, an unknown layout, a layout of
// another frame, a NULL editor, and the buffers truncated to their caps. Tagged [composition]. They fail on the
// stub of core/src/c_api_composition.cpp until the containment check is implemented.
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>

#include "../../include/loomora.h"
#include "../../include/loomora_composition.h"
#include "../basic_project.hpp"

namespace {

const double kNaN = std::numeric_limits<double>::quiet_NaN();
const double kInfinity = std::numeric_limits<double>::infinity();

// A second 2D frame (200 mm square, no layout), built through the public API.
int32_t add_second_frame(loomora_editor *e, uint32_t *frame) {
    const char *json =
        "{\"name\":\"Second\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":200,\"height_mm\":200},"
        "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_mm\":200,"
        "\"height_mm\":200},\"polyline\":[[-100,-100],[100,-100],[100,100],[-100,100]]},"
        "\"exclusions\":[],\"surface\":\"plane\"}";
    return loomora_editor_add_frame(e, json, frame);
}

// A layout of three boundary nails on the frame of basic_project (the outline is a 500 mm square, its edges
// at +-250 mm): id 0 at the centre, id 7 at (240, 0) mm, id 9 at (0, 100) mm. Every nail has a 2 mm diameter,
// so a nail of radius 1 mm. The ids differ from the indexes on purpose: the refusal names the id.
int32_t add_probe_layout(loomora_editor *e, uint32_t frame, uint32_t *layout) {
    const uint32_t ids[3] = {0, 7, 9};
    const double xs[3] = {0.0, 240.0, 0.0};
    const double ys[3] = {0.0, 0.0, 100.0};
    loomora_nail nails[3];
    for (size_t i = 0; i < 3; ++i) {
        nails[i] = loomora_nail();
        nails[i].id = ids[i];
        nails[i].kind = 1;
        nails[i].x = xs[i];
        nails[i].y = ys[i];
        nails[i].diameter = 2;
    }
    return loomora_editor_add_layout(e, frame, "{\"name\":\"Probe\"}", nails, 3, layout);
}

// The project of every case: the square frame of basic_project with its circle layout (200 mm radius), a
// probe layout of three nails on the same frame, and a second frame with no layout.
struct Fixture {
    loomora_editor *editor;
    uint32_t frame;
    uint32_t circle;
    uint32_t probe;
    uint32_t other_frame;

    Fixture() : editor(NULL), frame(0), circle(0), probe(0), other_frame(0) {
        REQUIRE(basic_project::create(&editor) == 0);
        REQUIRE(basic_project::add_frame_and_layout(editor, &frame, &circle) == 0);
        REQUIRE(add_probe_layout(editor, frame, &probe) == 0);
        REQUIRE(add_second_frame(editor, &other_frame) == 0);
    }
    ~Fixture() { loomora_editor_close(editor); }

  private:
    Fixture(const Fixture &);
    Fixture &operator=(const Fixture &);
};

// The return code of one call and the texts written into the two buffers.
struct Outcome {
    int32_t rc;
    std::string field;
    std::string message;
};

Outcome check(const loomora_editor *e, uint32_t frame, uint32_t layout, double x, double y) {
    char field[64];
    char message[256];
    field[0] = '\0';
    message[0] = '\0';
    Outcome out;
    out.rc = loomora_composition_fit_check(e, frame, layout, x, y, field, sizeof field, message, sizeof message);
    out.field = field;
    out.message = message;
    return out;
}

} // namespace

TEST_CASE("nails inside the support are accepted", "[composition]") {
    Fixture f;
    CHECK(check(f.editor, f.frame, f.circle, 0.0, 0.0).rc == 0);
    CHECK(check(f.editor, f.frame, f.circle, 20.0, -20.0).rc == 0);
    CHECK(check(f.editor, f.frame, f.probe, 0.0, 0.0).rc == 0);
}

TEST_CASE("one nail outside the support is refused with field offset", "[composition]") {
    Fixture f;
    // Nail 7 (240 mm) moves to 260 mm, beyond the 250 mm edge; nails 0 and 9 stay inside.
    const Outcome o = check(f.editor, f.frame, f.probe, 20.0, 0.0);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(o.field == "offset");
    CHECK(o.message == "offset: nail 7 would leave the support");
}

TEST_CASE("a nail exactly on the border is accepted", "[composition]") {
    Fixture f;
    // Nail 7 has its centre at 249 mm and its radius of 1 mm: its edge touches the 250 mm border.
    CHECK(check(f.editor, f.frame, f.probe, 9.0, 0.0).rc == 0);
}

TEST_CASE("a non-finite offset is refused with LOOMORA_ERR_INVALID", "[composition]") {
    Fixture f;
    CHECK(check(f.editor, f.frame, f.circle, kNaN, 0.0).rc == LOOMORA_ERR_INVALID);
    CHECK(check(f.editor, f.frame, f.circle, 0.0, kNaN).rc == LOOMORA_ERR_INVALID);
    CHECK(check(f.editor, f.frame, f.circle, kInfinity, 0.0).rc == LOOMORA_ERR_INVALID);
    CHECK(check(f.editor, f.frame, f.circle, 0.0, -kInfinity).rc == LOOMORA_ERR_INVALID);
}

TEST_CASE("an unknown layout is refused with field layout", "[composition]") {
    Fixture f;
    const Outcome o = check(f.editor, f.frame, 999, 0.0, 0.0);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(o.field == "layout");
}

TEST_CASE("a layout of another frame is refused", "[composition]") {
    Fixture f;
    // The circle layout belongs to the square frame, not to the second frame.
    const Outcome o = check(f.editor, f.other_frame, f.circle, 0.0, 0.0);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK((o.field == "layout" || o.field == "frame"));
}

TEST_CASE("a NULL editor is refused with LOOMORA_ERR_INVALID", "[composition]") {
    CHECK(check(NULL, 1, 1, 0.0, 0.0).rc == LOOMORA_ERR_INVALID);
}

TEST_CASE("truncated buffers are NUL-terminated and cut to the caps", "[composition]") {
    Fixture f;
    const std::string full_field = "offset";
    const std::string full_message = "offset: nail 7 would leave the support";

    // Field cap 3 (two characters and the NUL), message cap 10 (nine characters and the NUL).
    char field[3];
    char message[10];
    std::memset(field, 'x', sizeof field);
    std::memset(message, 'x', sizeof message);
    const int32_t rc = loomora_composition_fit_check(f.editor, f.frame, f.probe, 20.0, 0.0, field, sizeof field,
                                                     message, sizeof message);
    REQUIRE(rc == LOOMORA_ERR_INVALID_ITEM);
    const size_t field_len = std::strlen(field);
    const size_t message_len = std::strlen(message);
    REQUIRE(field_len < sizeof field);
    REQUIRE(message_len < sizeof message);
    CHECK(full_field.compare(0, field_len, field) == 0);
    CHECK(full_message.compare(0, message_len, message) == 0);

    // A cap of one byte leaves room for the NUL only.
    char tiny_field[1];
    char tiny_message[1];
    tiny_field[0] = 'x';
    tiny_message[0] = 'x';
    CHECK(loomora_composition_fit_check(f.editor, f.frame, f.probe, 20.0, 0.0, tiny_field, sizeof tiny_field,
                                        tiny_message, sizeof tiny_message) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(tiny_field[0] == '\0');
    CHECK(tiny_message[0] == '\0');
}
