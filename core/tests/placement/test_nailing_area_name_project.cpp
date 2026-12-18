// Nailing area name rule across the supports of a project (spec 012, FR-028, research R6): the
// computed name of a nailing area is unique in the project, so a name used by a layout of another
// support is refused by loomora_placement_run, loomora_placement_check and
// loomora_placement_validate, in both directions. A name used only in another project file is
// allowed. Through the public C API only. Tagged [placement][nailing_area_name].
#include <catch2/catch.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../basic_project.hpp"

namespace {

// Adds a 200 mm square support with one layout of one nail, named `layout_name`. Returns the ids by reference.
int32_t add_support_with_layout(loomora_editor *e, const char *layout_name, uint32_t *frame, uint32_t *layout) {
    const char *json =
        "{\"name\":\"Second\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":200,\"height_mm\":200},"
        "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_mm\":200,"
        "\"height_mm\":200},\"polyline\":[[-100,-100],[100,-100],[100,100],[-100,100]]},"
        "\"exclusions\":[],\"surface\":\"plane\"}";
    int32_t rc = loomora_editor_add_frame(e, json, frame);
    if (rc != 0)
        return rc;
    loomora_nail nail = loomora_nail();
    nail.id = 0;
    nail.kind = 1;
    nail.diameter = 2;
    const std::string layout_json = std::string("{\"name\":\"") + layout_name + "\"}";
    return loomora_editor_add_layout(e, *frame, layout_json.c_str(), &nail, 1, layout);
}

// A project with the 500 mm support of basic_project (its layout "Circle 200") and a second support whose layout
// is named `second_layout_name`.
struct Project {
    loomora_editor *editor;
    uint32_t frame_a;
    uint32_t layout_a;
    uint32_t frame_b;
    uint32_t layout_b;

    explicit Project(const char *second_layout_name)
        : editor(NULL), frame_a(0), layout_a(0), frame_b(0), layout_b(0) {
        REQUIRE(basic_project::create(&editor) == 0);
        REQUIRE(basic_project::add_frame_and_layout(editor, &frame_a, &layout_a) == 0);
        REQUIRE(add_support_with_layout(editor, second_layout_name, &frame_b, &layout_b) == 0);
    }
    ~Project() { loomora_editor_close(editor); }

  private:
    Project(const Project &);
    Project &operator=(const Project &);
};

// Parameters of an outline placement on `frame` for the layout `layout`, named `name`.
std::string outline_params(uint32_t frame, uint32_t layout, const std::string &name) {
    return "{\"frame\":" + basic_project::num(frame) + ",\"layout\":" + basic_project::num(layout) +
           ",\"placement\":\"outline\",\"targets\":{\"outer\":true,\"exclusions\":false,\"interior\":false},"
           "\"count\":100,\"seed\":\"0123456789abcdef\",\"computed_name\":\"" + name +
           "\",\"min_distance_mm\":2,\"nail_diameter_mm\":2}";
}

// Frees the handle of a run when the scope ends, also when a REQUIRE fails.
class HandleGuard {
  public:
    explicit HandleGuard(loomora_placement *h) : h_(h) {}
    ~HandleGuard() { loomora_placement_free(h_); }

  private:
    HandleGuard(const HandleGuard &);
    HandleGuard &operator=(const HandleGuard &);
    loomora_placement *h_;
};

// The outline of the 200 mm support, centred on the origin, for the outline placement.
loomora_placement_input outline_input(const std::string &json, const loomora_point *outline) {
    loomora_placement_input in = loomora_placement_input();
    in.params_json = json.c_str();
    in.width_mm = 200.0;
    in.height_mm = 200.0;
    in.outline = outline;
    in.outline_count = 4;
    return in;
}

// Runs the outline placement of `json`. Returns the code, sets the field of a refusal and the handle in *handle.
int32_t run_named(const loomora_editor *e, const std::string &json, std::string &field,
                  loomora_placement **handle) {
    const loomora_point outline[4] = {{-100.0, -100.0}, {100.0, -100.0}, {100.0, 100.0}, {-100.0, 100.0}};
    const loomora_placement_input in = outline_input(json, outline);
    char field_buf[64];
    field_buf[0] = '\0';
    *handle = NULL;
    const int32_t rc = loomora_placement_run(e, &in, NULL, NULL, handle, field_buf, sizeof field_buf);
    field = field_buf;
    return rc;
}

// Checks the parameters of `json` with the editor (the name rule of loomora_placement_check and of validate).
int32_t check_named(const loomora_editor *e, const std::string &json, std::string &field) {
    char field_buf[64];
    char message[256];
    field_buf[0] = '\0';
    message[0] = '\0';
    const int32_t rc = loomora_placement_check(e, json.c_str(), 0, field_buf, sizeof field_buf, message, sizeof message);
    field = field_buf;
    return rc;
}

// Validates the whole input of `json` (no picture, the outline of the support) with the editor.
int32_t validate_named(const loomora_editor *e, const std::string &json, std::string &field) {
    const loomora_point outline[4] = {{-100.0, -100.0}, {100.0, -100.0}, {100.0, 100.0}, {-100.0, 100.0}};
    const loomora_placement_input in = outline_input(json, outline);
    char field_buf[64];
    char message[256];
    field_buf[0] = '\0';
    message[0] = '\0';
    const int32_t rc = loomora_placement_validate(e, &in, field_buf, sizeof field_buf, message, sizeof message);
    field = field_buf;
    return rc;
}

} // namespace

TEST_CASE("test_nailing_area_name_taken_on_another_support_is_refused_both_ways",
          "[placement][nailing_area_name]") {
    Project p("Nailing area B");
    std::string field;
    loomora_placement *handle = NULL;

    // A name of the layout of the second support, asked on the first one.
    const std::string on_a = outline_params(p.frame_a, p.layout_a, "Nailing area B");
    CHECK(run_named(p.editor, on_a, field, &handle) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(field == "computed_name");
    CHECK(handle == NULL);
    CHECK(check_named(p.editor, on_a, field) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(field == "computed_name");
    CHECK(validate_named(p.editor, on_a, field) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(field == "computed_name");

    // The name of the layout of the first support, asked on the second one.
    const std::string on_b = outline_params(p.frame_b, p.layout_b, "Circle 200");
    CHECK(run_named(p.editor, on_b, field, &handle) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(field == "computed_name");
    CHECK(handle == NULL);
    CHECK(check_named(p.editor, on_b, field) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(field == "computed_name");
    CHECK(validate_named(p.editor, on_b, field) == LOOMORA_ERR_INVALID_ITEM);
    CHECK(field == "computed_name");
}

TEST_CASE("test_nailing_area_name_of_another_project_file_is_accepted",
          "[placement][nailing_area_name]") {
    Project first("Nailing area B");
    Project second("Nailing area X");
    std::string field;
    loomora_placement *handle = NULL;

    // "Nailing area X" is used only in the second project file, and "Nailing area B" only in the
    // first one.
    const int32_t rc =
        run_named(first.editor, outline_params(first.frame_a, first.layout_a, "Nailing area X"),
                  field, &handle);
    HandleGuard guard(handle);
    CHECK(rc == 0);
    CHECK(handle != NULL);

    loomora_placement *other = NULL;
    const int32_t other_rc =
        run_named(second.editor, outline_params(second.frame_a, second.layout_a, "Nailing area B"),
                  field, &other);
    HandleGuard other_guard(other);
    CHECK(other_rc == 0);
    CHECK(other != NULL);
}
