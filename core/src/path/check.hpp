// Path computation, project checks (spec 006, spec 014): the rules of the request table of
// data-model.md that need the project (frame, layout, image, spool, start nail, string diameter,
// compute.json), and the String of the request. loomora_path_validate and Job::create both call
// check_project, so each rule is written once (FR-010, FR-011). A refusal is
// LOOMORA_ERR_INVALID_ITEM with "<field>: <reason>" in the message buffer.
#ifndef LOOMORA_PATH_CHECK_HPP
#define LOOMORA_PATH_CHECK_HPP

#include <cstddef>
#include <cstdint>
#include <string>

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
    // The nails of the job: the request's "nails" member when given, else the layout's moved to the
    // layout offset. Empty with anchored nails: the job places them.
    format::model::NailTable nails;
    std::size_t start;              // index in nails of the start nail (0 when the request names none)
    double min_distance_mm;         // layouts.<id>.min_distance_mm, or the rule of the anchored set
    format::json::Document compute; // compute.json, normalized by the jobs module (image adjustments, research D2)
    std::uint32_t frame = 0;
    std::uint32_t layout = 0;       // the layout of the job, 0 with anchored nails
    std::uint32_t image = 0;
    bool has_string = false;        // the request names a String
    std::uint32_t string_id = 0;
    bool anchored = false; // the job places the nails: the String names an anchored set
    // The rules of the String's set, without "image" (ADR 0048, point 8). Null without a set.
    format::json::Document anchored_rules;
};

// The request text with the String it names resolved (spec 014, contracts/c-api.md section 1). The
// frame, layout, image, spools and every member of the compute parameters of the String are added
// to the request when it does not give them. A member the request gives must equal the String's:
// frame, layout and image are refused under the field string, the others under their own name. A
// request that names no String is copied unchanged, and so is a request whose "string" is not an
// identifier or whose text is not an object: parse_request refuses those. Returns 0 and fills *out,
// or LOOMORA_ERR_INVALID_ITEM with "<field>: <reason>" in msg (cap bytes, NUL-terminated).
std::int32_t resolve_string(const format::ProjectReader &project, const char *json, std::size_t len,
                            std::string *out, char *msg, std::size_t cap);

// Checks the request against the project, in the order of the request table. The image's size is not checked: any
// proportions are accepted, and the job takes the part that fits the frame box (frame_window). Returns 0 and fills
// *out, or LOOMORA_ERR_INVALID_ITEM with "<field>: <reason>" in msg (cap bytes, NUL-terminated). A FormatError raised
// while reading the project is returned with its own code and message.
std::int32_t check_project(const format::ProjectReader &project, const Request &rq, Checked *out, char *msg,
                           std::size_t cap);

// True when the placement of an anchored set is the motif (ADR 0044): the set gives a vector fill of its motif.
// `rules` is the rules of the set, or its entry of compute.json.
bool is_motif_placement(const format::json::Value &rules);

} // namespace path
} // namespace loomora

#endif
