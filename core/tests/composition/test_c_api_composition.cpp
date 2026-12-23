// C API of the fit check of a fixed nail set on its support (spec 007, T026; spec 014): containment
// of a layout on its support through loomora_composition_fit_check (the name is kept). The offset
// is the one stored in the layout (x_mm, y_mm), so the check takes no offset argument. The cases:
// nails inside, one nail outside (field offset), a nail exactly on the border, the tolerance beyond
// the border, a layout moved by its offset, an unknown layout, a layout of another frame, a NULL
// editor, and the buffers truncated to their caps. Tagged [composition].
#include <catch2/catch.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <string>

#include "../../include/loomora.h"
#include "../../include/loomora_composition.h"
#include "../../include/loomora_shape.h"
#include "../basic_project.hpp"

namespace {

// A second 2D frame (200 mm square, no layout), built through the public API.
int32_t add_second_frame(loomora_editor *e, uint32_t *frame) {
    const char *json =
        "{\"name\":\"Second\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":200,\"height_mm\":200},"
        "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_mm\":200,"
        "\"height_mm\":200},\"polyline\":[[-100,-100],[100,-100],[100,100],[-100,100]]},"
        "\"exclusions\":[],\"surface\":\"plane\"}";
    return loomora_editor_add_frame(e, json, frame);
}

// The JSON of a layout named `name` at the offset (x, y) in mm. 17 significant digits: the value the reader
// gets back is the double given.
std::string layout_json(const char *name, double x, double y) {
    std::ostringstream out;
    out.precision(17);
    out << "{\"name\":\"" << name << "\",\"x_mm\":" << x << ",\"y_mm\":" << y << "}";
    return out.str();
}

// A layout of three boundary nails on the frame of basic_project (the outline is a 500 mm square, its edges
// at +-250 mm): id 0 at the centre, id 7 at (240, 0) mm, id 9 at (0, 100) mm. Every nail has a 2 mm diameter,
// so a nail of radius 1 mm. The ids differ from the indexes on purpose: the refusal names the id.
int32_t add_probe_layout(loomora_editor *e, uint32_t frame, double x, double y, uint32_t *layout) {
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
    const std::string json = layout_json("Probe", x, y);
    return loomora_editor_add_layout(e, frame, json.c_str(), nails, 3, layout);
}

// The project of every case: the square frame of basic_project with its circle layout (200 mm radius), a
// probe layout of three nails at offset zero on the same frame, and a second frame with no layout.
struct Fixture {
    loomora_editor *editor;
    uint32_t frame;
    uint32_t circle;
    uint32_t probe;
    uint32_t other_frame;

    Fixture() : editor(NULL), frame(0), circle(0), probe(0), other_frame(0) {
        REQUIRE(basic_project::create(&editor) == 0);
        REQUIRE(basic_project::add_frame_and_layout(editor, &frame, &circle) == 0);
        REQUIRE(add_probe_layout(editor, frame, 0.0, 0.0, &probe) == 0);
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

Outcome check(const loomora_editor *e, uint32_t frame, uint32_t layout) {
    char field[64];
    char message[256];
    field[0] = '\0';
    message[0] = '\0';
    Outcome out;
    out.rc = loomora_composition_fit_check(e, frame, layout, field, sizeof field, message, sizeof message);
    out.field = field;
    out.message = message;
    return out;
}

} // namespace

// A layout of the size of its support (a 200 mm square, the second frame of the fixture): four nails on the circle of
// radius 100 mm, which touches the four edges, with a diameter of 1.2 mm. Their centres lie on the edges and their discs
// cross them, as the nails of the frame of the image do. Ids 1 to 4; id 1 is at (100, 0) mm.
int32_t add_same_size_layout(loomora_editor *e, uint32_t frame, double x, double y, uint32_t *layout) {
    const uint32_t ids[4] = {1, 2, 3, 4};
    const double xs[4] = {100.0, 0.0, -100.0, 0.0};
    const double ys[4] = {0.0, 100.0, 0.0, -100.0};
    loomora_nail nails[4];
    for (size_t i = 0; i < 4; ++i) {
        nails[i] = loomora_nail();
        nails[i].id = ids[i];
        nails[i].kind = 1;
        nails[i].x = xs[i];
        nails[i].y = ys[i];
        nails[i].diameter = 1.2;
    }
    const std::string json = layout_json("Same size", x, y);
    return loomora_editor_add_layout(e, frame, json.c_str(), nails, 4, layout);
}

TEST_CASE("nails inside the support are accepted", "[composition]") {
    Fixture f;
    CHECK(check(f.editor, f.frame, f.circle).rc == 0);
    CHECK(check(f.editor, f.frame, f.probe).rc == 0);
    uint32_t moved = 0;
    REQUIRE(add_probe_layout(f.editor, f.frame, 5.0, -5.0, &moved) == 0);
    CHECK(check(f.editor, f.frame, moved).rc == 0);
}

TEST_CASE("one nail outside the support is refused with field offset", "[composition]") {
    Fixture f;
    uint32_t moved = 0;
    // Nail 7 (240 mm) moved by the layout offset of 20 mm to 260 mm, beyond the 250 mm edge; nails 0 and 9 stay inside.
    REQUIRE(add_probe_layout(f.editor, f.frame, 20.0, 0.0, &moved) == 0);
    const Outcome o = check(f.editor, f.frame, moved);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(o.field == "offset");
    CHECK(o.message == "offset: nail 7 would leave the support.");
}

TEST_CASE("a nail exactly on the border is accepted", "[composition]") {
    Fixture f;
    uint32_t moved = 0;
    // Nail 7 has its centre at 249 mm and its radius of 1 mm: its edge touches the 250 mm border.
    REQUIRE(add_probe_layout(f.editor, f.frame, 9.0, 0.0, &moved) == 0);
    CHECK(check(f.editor, f.frame, moved).rc == 0);
}

TEST_CASE("a layout of the size of its support is accepted at offset zero", "[composition]") {
    Fixture f;
    uint32_t same = 0;
    REQUIRE(add_same_size_layout(f.editor, f.other_frame, 0.0, 0.0, &same) == 0);
    // The nails touch the edges with their discs: the centres are on the edges, which the format accepts on its frame.
    CHECK(check(f.editor, f.other_frame, same).rc == 0);
    // Moved by 0.5 mm to the right, nail 1 (centre at 100.5 mm) lies 0.5 mm beyond the edge: refused.
    uint32_t shifted = 0;
    REQUIRE(add_same_size_layout(f.editor, f.other_frame, 0.5, 0.0, &shifted) == 0);
    const Outcome o = check(f.editor, f.other_frame, shifted);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(o.field == "offset");
    CHECK(o.message == "offset: nail 1 would leave the support.");
}

TEST_CASE("a nail whose centre is within the tolerance beyond the border is accepted", "[composition]") {
    Fixture f;
    uint32_t inside = 0, outside = 0;
    // Nail 7 moved by 10.005 mm lies 0.005 mm beyond the 250 mm edge, inside the 0.01 mm tolerance of the format.
    REQUIRE(add_probe_layout(f.editor, f.frame, 10.005, 0.0, &inside) == 0);
    CHECK(check(f.editor, f.frame, inside).rc == 0);
    // Moved by 10.02 mm it lies 0.02 mm beyond: refused.
    REQUIRE(add_probe_layout(f.editor, f.frame, 10.02, 0.0, &outside) == 0);
    const Outcome o = check(f.editor, f.frame, outside);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(o.message == "offset: nail 7 would leave the support.");
}

TEST_CASE("the check uses the offset stored in the layout", "[composition]") {
    Fixture f;
    uint32_t moved = 0;
    REQUIRE(add_probe_layout(f.editor, f.frame, 20.0, 0.0, &moved) == 0);
    REQUIRE(check(f.editor, f.frame, moved).rc == LOOMORA_ERR_INVALID_ITEM);
    // Moving the layout to offset zero, with the editor setter, makes the same nails fit.
    REQUIRE(loomora_editor_layout_set_offset(f.editor, moved, 0.0, 0.0) == 0);
    CHECK(check(f.editor, f.frame, moved).rc == 0);
}

TEST_CASE("an unknown layout is refused with field layout", "[composition]") {
    Fixture f;
    const Outcome o = check(f.editor, f.frame, 999);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(o.field == "layout");
}

TEST_CASE("a layout of another frame is refused", "[composition]") {
    Fixture f;
    // The circle layout belongs to the square frame, not to the second frame.
    const Outcome o = check(f.editor, f.other_frame, f.circle);
    REQUIRE(o.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK((o.field == "layout" || o.field == "frame"));
}

TEST_CASE("a NULL editor is refused with LOOMORA_ERR_INVALID", "[composition]") {
    char field[8];
    char message[8];
    CHECK(loomora_composition_fit_check(NULL, 1, 1, field, sizeof field, message, sizeof message) ==
          LOOMORA_ERR_INVALID);
}

TEST_CASE("truncated buffers are NUL-terminated and cut to the caps", "[composition]") {
    Fixture f;
    uint32_t moved = 0;
    REQUIRE(add_probe_layout(f.editor, f.frame, 20.0, 0.0, &moved) == 0);
    const std::string full_field = "offset";
    const std::string full_message = "offset: nail 7 would leave the support.";

    // Field cap 3 (two characters and the NUL), message cap 10 (nine characters and the NUL).
    char field[3];
    char message[10];
    std::memset(field, 'x', sizeof field);
    std::memset(message, 'x', sizeof message);
    const int32_t rc =
        loomora_composition_fit_check(f.editor, f.frame, moved, field, sizeof field, message, sizeof message);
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
    CHECK(loomora_composition_fit_check(f.editor, f.frame, moved, tiny_field, sizeof tiny_field, tiny_message,
                                        sizeof tiny_message) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(tiny_field[0] == '\0');
    CHECK(tiny_message[0] == '\0');
}

namespace {

// A 200 mm star of five points with an inner radius of 50 %, the support of the owner's sample. The frame is
// built by the core (loomora_shape_frame_json), so its outline is the one the editor stores.
int32_t add_star_frame(loomora_editor *e, uint32_t *frame) {
    const char *params = "{\"shape\":\"star\",\"width_mm\":200,\"height_mm\":200,\"points\":5,\"inner_percent\":50}";
    const int64_t size = loomora_shape_frame_json(params, NULL, 0);
    if (size <= 0)
        return LOOMORA_ERR_INTERNAL;
    std::string json(static_cast<size_t>(size), '\0');
    if (loomora_shape_frame_json(params, reinterpret_cast<uint8_t *>(&json[0]), json.size()) != size)
        return LOOMORA_ERR_INTERNAL;
    return loomora_editor_add_frame(e, json.c_str(), frame);
}

// A layout of eight nails on a circle of 40 mm radius about the origin (an 80 mm circle), 1 mm in diameter, at the
// offset (x, y) in mm.
int32_t add_circle_layout(loomora_editor *e, uint32_t frame, double x, double y, uint32_t *layout) {
    const double pi = 3.14159265358979323846;
    loomora_nail nails[8];
    for (size_t i = 0; i < 8; ++i) {
        const double t = 2.0 * pi * static_cast<double>(i) / 8.0;
        nails[i] = loomora_nail();
        nails[i].id = static_cast<uint32_t>(i + 1);
        nails[i].kind = 1;
        nails[i].x = 40.0 * std::cos(t);
        nails[i].y = 40.0 * std::sin(t);
        nails[i].diameter = 1;
    }
    const std::string json = layout_json("Circle 80", x, y);
    return loomora_editor_add_layout(e, frame, json.c_str(), nails, 8, layout);
}

// A layout of one nail at the centre of the support, 1 mm in diameter, at the offset (x, y) in mm.
int32_t add_centre_nail_layout(loomora_editor *e, uint32_t frame, double x, double y, uint32_t *layout) {
    loomora_nail nail = loomora_nail();
    nail.id = 1;
    nail.kind = 1;
    nail.x = 0.0;
    nail.y = 0.0;
    nail.diameter = 1;
    const std::string json = layout_json("Centre nail", x, y);
    return loomora_editor_add_layout(e, frame, json.c_str(), &nail, 1, layout);
}

// The project of the star cases: the basic project, and the star support of add_star_frame.
struct StarFixture {
    loomora_editor *editor;
    uint32_t frame;

    StarFixture() : editor(NULL), frame(0) {
        REQUIRE(basic_project::create(&editor) == 0);
        REQUIRE(add_star_frame(editor, &frame) == 0);
    }
    ~StarFixture() { loomora_editor_close(editor); }

  private:
    StarFixture(const StarFixture &);
    StarFixture &operator=(const StarFixture &);
};

} // namespace

TEST_CASE("an 80 mm circle moved 20 mm down inside the star is accepted", "[composition][star]") {
    // The star's bottom notch is 66 mm below the centre and the circle clears the outline by 45 mm at y = -20:
    // with Y up every nail is inside. A stored Y down outline refuses the nail on the lower side of the circle.
    StarFixture f;
    uint32_t circle = 0;
    REQUIRE(add_circle_layout(f.editor, f.frame, 0.0, -20.0, &circle) == 0);
    const Outcome out = check(f.editor, f.frame, circle);
    CHECK(out.rc == 0);
    CHECK(out.field.empty());
}

TEST_CASE("a nail 70 mm below the centre of the star is refused, 70 mm above it is accepted", "[composition][star]") {
    // Y up: the offset adds to the nail, so -70 mm puts the nail below the bottom notch (outside the star) and +70 mm
    // puts it in the top point (inside).
    StarFixture f;
    uint32_t below = 0, above = 0;
    REQUIRE(add_centre_nail_layout(f.editor, f.frame, 0.0, -70.0, &below) == 0);
    REQUIRE(add_centre_nail_layout(f.editor, f.frame, 0.0, 70.0, &above) == 0);
    const Outcome low = check(f.editor, f.frame, below);
    CHECK(low.rc == LOOMORA_ERR_INVALID_ITEM);
    CHECK(low.field == "offset");
    CHECK(check(f.editor, f.frame, above).rc == 0);
}
