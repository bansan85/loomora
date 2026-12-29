// Path computation, request (spec 006): the parsing and the validation of the computation request (member
// names, defaults and refusals of data-model.md), with the messages "<field>: <message>" (FR-010, FR-011).
// The declarations used by the path tests are here; the definitions come with the implementation (T038).
#ifndef LOOMORA_PATH_REQUEST_HPP
#define LOOMORA_PATH_REQUEST_HPP

#include <cstddef>
#include <cstdint>
#include <vector>

#include "../../include/loomora.h"
#include "format/model/layout.hpp"
#include "path/canvas.hpp"

namespace loomora {
namespace path {

// Engine of the request (spec 009). "auto" takes the GPU when it is usable and fits, else the CPU. "cpu" and "gpu"
// force one engine. A "gpu" request that the GPU cannot serve is refused at job creation (research D15).
enum Engine { kEngineAuto, kEngineCpu, kEngineGpu };

// Adapter of the GPU engine: "hardware" is the system GPU, "software" is WARP, for the tests (spec 009).
enum GpuAdapter { kGpuAdapterHardware, kGpuAdapterSoftware };

// Weaving strategy of the request, for several spools (field strategy).
enum Strategy { kSequential, kInterleaved };

// The members of the computation request that this feature reads (data-model.md, request table). A member absent
// from the JSON takes its default; the members with a default that depends on the spool say so with a flag.
struct Request {
    // The String the request names (spec 014, contracts/c-api.md section 1). With a String, frame,
    // layout, image and spools may be absent: the String gives them, and a given one must agree
    // with it (resolve_string, check.hpp).
    bool has_string;
    std::uint32_t string_id;
    bool has_frame; // false: no frame member (only possible with a String)
    std::uint32_t frame;
    bool has_layout;
    std::uint32_t layout;
    bool has_image;
    std::uint32_t image;
    bool has_spool;                // false: no spools member (only possible with a String)
    std::uint32_t spool;           // the first id of "spools": the spool whose diameter and opacity the run uses
    std::vector<std::uint32_t> spools; // the ids of "spools", distinct, in weaving order (one or more)
    bool has_start_nail;           // false when "start_nail" is null or absent: the first nail of the layout
    std::uint32_t start_nail;
    bool has_nails;                // true when "nails" is given: its nails replace the nails of the layout
    std::vector<format::model::Nail> nails; // the nails of "nails", in request order (layout form, nails.json)
    std::uint32_t line_count;      // default 3000
    double max_length_m;           // default 300
    double error_threshold_pct;    // default 1
    bool has_string_diameter;      // range-checked when true; not used, the string is the diameter_mm of the spool
    double string_diameter_mm;
    double contrast;               // default 0
    Resolution resolution;         // default standard
    Engine engine;                 // default auto
    GpuAdapter gpu_adapter;        // default hardware
    Strategy strategy;             // default sequential
};

// Parses the request of loomora_path_job_create (`len` bytes of JSON) and checks it with the rules that need no
// project. Returns 0 and fills *out, or LOOMORA_ERR_INVALID_ITEM and writes "<field>: <message>" to msg (cap bytes,
// NUL-terminated). The rules that need the project (existence and kind of frame, layout, image and spool, nail
// count, target, start nail) are checked by loomora_path_validate.
std::int32_t parse_request(const char *json, std::size_t len, Request *out, char *msg, std::size_t cap);

} // namespace path
} // namespace loomora

#endif
