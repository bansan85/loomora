// Compiled as C++98 (-std=c++98 -pedantic-errors, see core/tests/CMakeLists.txt) to prove that the
// public header is valid C++98. No standard library header: the header must stand alone.
#include "loomora.h"
// The spec 004 headers are included by loomora.h; including them again proves their guards
#include "loomora_shape.h"
#include "loomora_nails.h"
#include "loomora_image.h"
#include "loomora_export.h"
#include "loomora_workshop.h"
// The spec 005 header is not included by loomora.h: it is included here, after loomora.h, as C++98.
#include "loomora_placement.h"
// The spec 006 header is included by loomora.h as well; including it again proves its guard
#include "loomora_path.h"

extern "C" int loomora_header_cpp98_check(void);

extern "C" int loomora_header_cpp98_check(void) {
    loomora_project *project = 0;
    loomora_editor *editor = 0;
    loomora_report *report = 0;
    loomora_progress_fn progress = 0;
    loomora_sink_fn sink = 0;
    int32_t major = 0;
    int32_t minor = 0;
    uint8_t random16[16];
    char uuid[37];
    uint8_t pixel[4] = {255, 255, 255, 255};
    int32_t image_type = 0;
    int32_t image_mode = 0;
    int32_t image_width = 0;
    int32_t image_height = 0;
    loomora_nail_list *nail_list = 0;
    for (int i = 0; i < 16; ++i)
        random16[i] = static_cast<uint8_t>(i);
    (void)project;
    (void)editor;
    (void)report;
    (void)progress;
    (void)sink;
    if (loomora_format_version(&major, &minor) != 1u)
        return 1;
    if (LOOMORA_ERR_IO != -10 || LOOMORA_ERR_TOO_LARGE_FOR_PLATFORM != -22)
        return 2;
    if (loomora_uuid4_from_random(random16, uuid) != 0)
        return 3;
    // The shape block (spec 004): declared and callable as C++98; a NULL text is LOOMORA_ERR_INVALID.
    size_t shape_count = 0;
    if (loomora_shape_resolve(0, 0, 0, &shape_count) != LOOMORA_ERR_INVALID)
        return 5;
    if (loomora_shape_validate(0, &report) != LOOMORA_ERR_INVALID)
        return 6;
    if (loomora_shape_frame_json(0, 0, 0) != LOOMORA_ERR_INVALID)
        return 7;
    // The image operations: declared, callable, and the null pointer refused.
    if (LOOMORA_IMAGE_ADJ_INVERT != 4 || LOOMORA_IMAGE_MASK_CIRCLE != 4)
        return 8;
    if (loomora_image_adjust(pixel, 1, 1, 0.0, 0.0, 1.0, 0.0, 128, 0u, 0, 0, 0, 0) != 4)
        return 9;
    if (loomora_image_adjust(0, 1, 1, 0.0, 0.0, 1.0, 0.0, 128, 0u, 0, 0, 0, 0) != LOOMORA_ERR_INVALID)
        return 10;
    if (loomora_image_crop_rotate(pixel, 1, 1, 0u, 90.0, 0, 0, 0, 0, &image_width, &image_height, 0, 0) != 4)
        return 11;
    if (loomora_image_thumbnail(pixel, 1, 1, 256, &image_width, &image_height, 0, 0) != 4)
        return 12;
    if (loomora_image_detect(pixel, 1, 1, &image_type, &image_mode) != 0 ||
        image_type != LOOMORA_IMAGE_TYPE_SOLID_SHAPES || image_mode != LOOMORA_IMAGE_MODE_GRAY)
        return 13;
    if (loomora_nails_import(LOOMORA_NAILS_JSON, 0, 0, 0, &nail_list, 0) != LOOMORA_ERR_INVALID_ITEM)
        return 14; // an empty buffer is an empty file: refused, no list
    if (nail_list != 0 || LOOMORA_NAILS_CSV != 1 || LOOMORA_NAILS_DXF != 5)
        return 15;
    if (loomora_nail_list_count(0) != LOOMORA_ERR_INVALID)
        return 16;
    // The export block (spec 004): declared and callable as C++98; a NULL nails array with a count is refused.
    if (loomora_nails_export(LOOMORA_NAILS_EXPORT_GCODE, 0, 0, 1, 1.0, 0, 0) != LOOMORA_ERR_INVALID)
        return 17;
    // The instructions export (spec 004, T074): declared and callable as C++98; a NULL project is
    // LOOMORA_ERR_INVALID.
    if (loomora_export_instructions(0, 0, LOOMORA_INSTRUCTIONS_TEXT_LIST, "{}", sink, 0, progress) !=
        LOOMORA_ERR_INVALID)
        return 18;
    // The machine files (spec 004, T075): declared and callable as C++98; a NULL project is LOOMORA_ERR_INVALID.
    if (loomora_export_machine(0, 0, LOOMORA_MACHINE_GCODE, "{}", sink, 0, progress) != LOOMORA_ERR_INVALID)
        return 19;
    // The placement block (spec 005): the seven functions are declared and callable as C++98; a NULL editor or
    // handle is LOOMORA_ERR_INVALID.
    if (loomora_placement_check(0, 0, 0, 0, 0, 0, 0) != LOOMORA_ERR_INVALID)
        return 20;
    if (loomora_placement_run(0, 0, 0, 0, 0, 0, 0) != LOOMORA_ERR_INVALID)
        return 21;
    if (loomora_placement_count(0) != LOOMORA_ERR_INVALID)
        return 22;
    if (loomora_placement_read(0, 0, 0) != LOOMORA_ERR_INVALID)
        return 23;
    if (loomora_placement_report(0, 0, 0) != LOOMORA_ERR_INVALID)
        return 24;
    if (loomora_placement_validate(0, 0, 0, 0, 0, 0) != LOOMORA_ERR_INVALID)
        return 25;
    loomora_placement_free(0);
    return loomora_abi_version() == 1u ? 0 : 4;
}
