// Path computation, project checks (spec 006): the rules of the request table of data-model.md that need the project
// (frame, layout, image, spool, start nail, string diameter, compute.json). loomora_path_validate and Job::create both
// call check_project, so each rule is written once (FR-010, FR-011). A refusal is LOOMORA_ERR_INVALID_ITEM with
// "<field>: <reason>" in the message buffer.
#ifndef LOOMORA_PATH_CHECK_HPP
#define LOOMORA_PATH_CHECK_HPP

#include <cstddef>
#include <cstdint>

#include "format/json/json_in.hpp"
#include "format/model/layout.hpp"

namespace loomora {
namespace format {
class ProjectReader;
}
namespace path {

struct Request;

// What the checks read from the project for the job. The job copies it, so the project can be closed afterwards.
struct Checked {
    format::model::NailTable nails; // the nails of the layout, in the order of the layout
    std::size_t start;              // index in nails of the start nail (0 when the request names none)
    double min_distance_mm;         // compute.json, layouts.<lid>.min_distance_mm
    double string_diameter_mm;      // the request's diameter, else the spool's
    format::json::Document compute; // compute.json, normalised by the jobs module (image adjustments, research D2)
    // The ids the job uses: the request's, or the composition's when the request names one (D8).
    std::uint32_t frame = 0;
    std::uint32_t layout = 0;
    std::uint32_t image = 0;
    bool has_composition = false;
    std::uint32_t composition = 0; // the id of the composition, in compute.json "compositions"
    double offset_x_mm = 0.0;      // the composition offset, mm (0 without a composition)
    double offset_y_mm = 0.0;
};

// Checks the request against the project, in the order of the request table. target_w and target_h are the pixel
// size of the picture the job uses (the target raster); both 0 takes the size stored for the image (loomora_path_validate).
// Returns 0 and fills *out, or LOOMORA_ERR_INVALID_ITEM with "<field>: <reason>" in msg (cap bytes, NUL-terminated).
// A FormatError raised while reading the project is returned with its own code and message.
std::int32_t check_project(const format::ProjectReader &project, const Request &rq, std::uint32_t target_w,
                           std::uint32_t target_h, Checked *out, char *msg, std::size_t cap);

} // namespace path
} // namespace loomora

#endif
