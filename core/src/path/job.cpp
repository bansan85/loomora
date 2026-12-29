// Path computation, job (spec 006): see job.hpp.
//
// Coordinates: the project is in millimetres, origin at the centre of the frame's bounding box, X right, Y up
// (requirements section 4, FR-015). The canvas rows of canvas.cpp and greedy.cpp grow with Y, so canvas row 0 is the
// bottom of the frame: the target is turned upside down when it is converted to luma, so that its top row lands on
// the last canvas row (research D2).
#include "path/job.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <map>
#include <new>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "format/json/json_in.hpp"
#include "format/model/common.hpp"
#include "format/model/frame.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"
#include "image_ops/image_ops.hpp"
#include "internal/config.hpp"
#include "loomora.h"
#include "loomora_image.h"
#include "path/admissibility.hpp"
#include "path/canvas.hpp"
#include "path/check.hpp"
#include "path/geometry.hpp"
#include "path/gpu/engine_choice.hpp"
#include "path/gpu/gpu_runtime.hpp"
#include "path/gpu/gpu_search.hpp"
#include "path/greedy.hpp"
#include "path/greedy_internal.hpp"
#include "path/image_shapes.hpp"
#include "path/line_search.hpp"
#include "path/request.hpp"
#include "path/vector_pattern.hpp"
#include "path/vector_route.hpp"
#include "placement/fp_mode.hpp"
#include "placement/limits.hpp"
#include "placement/motif.hpp"
#include "placement/params.hpp"
#include "placement/placement.hpp"
#include "placement/raster.hpp"

namespace loomora {
namespace path {

namespace {

namespace json = format::json;

const std::size_t kChunkPairs = 4096; // unordered nail pairs per prepare block (research D6)
// The nails loaded per build_step call: the largest count whose unordered pairs fit in kChunkPairs (the table loads
// nails, not pairs).
constexpr std::size_t nails_for_pairs(std::size_t pairs, std::size_t n = 1) {
    return (n + 1) * n / 2 <= pairs ? nails_for_pairs(pairs, n + 1) : n;
}
const std::size_t kChunkNails = nails_for_pairs(kChunkPairs);
// Bytes the admissibility table keeps per nail: two copies of the nail (the table's and the search input), and one grid
// entry of about 104 bytes (a node, its list of nails and its bucket).
// shortcut: a flat figure per nail, not the allocator's exact use. Count the grid entries when a budget must bound the
// table to the byte.
const std::uint64_t kGridBytesPerNail = 2 * sizeof(NailGeometry) + 112;
const double kMinBlur = 0.01;         // below this blur is off (loomora_image.h)

// The levels from the highest pixel density to the lowest (research D2, D9).
const Resolution kByDensity[3] = {kHighQuality, kStandard, kLowMemory};

void set_message(char *msg, std::size_t cap, const std::string &text) {
    if (msg == nullptr || cap == 0)
        return;
    const std::size_t n = std::min(text.size(), cap - 1);
    std::memcpy(msg, text.data(), n);
    msg[n] = '\0';
}

std::int32_t refuse(char *msg, std::size_t cap, const char *field, const char *text) {
    set_message(msg, cap, std::string(field) + ": " + text);
    return LOOMORA_ERR_INVALID_ITEM;
}

// Writes a refusal of a vector run to msg as {"status":"refused","code":"<token>","reason":"<text>"}, the same shape as
// the refusals of check_vector_run (c_api_path.cpp) and of Compute nails, and returns LOOMORA_ERR_INVALID_ITEM. Only
// the codes of the closed list of motif.hpp reach it. msg may be null.
std::int32_t refuse_vector(const placement::Refusal &refusal, char *msg, std::size_t cap) {
    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    w.StartObject();
    w.Key("status");
    w.String("refused");
    w.Key("code");
    w.String(placement::refusal_token(refusal.code));
    w.Key("reason");
    w.String(refusal.reason.c_str(), static_cast<rapidjson::SizeType>(refusal.reason.size()));
    w.EndObject();
    set_message(msg, cap, std::string(out.GetString(), out.GetSize()));
    return LOOMORA_ERR_INVALID_ITEM;
}

// The same, for a code and a reason that no shared check of motif.hpp writes.
std::int32_t refuse_vector(placement::RefusalCode code, const char *reason, char *msg, std::size_t cap) {
    placement::Refusal refusal;
    refusal.code = code;
    refusal.reason = reason;
    return refuse_vector(refusal, msg, cap);
}

// The pairing of the request (spec 010, FR-021): the token of the member "pairing", greedy_local when it is absent.
// The text has already been parsed by parse_request, so it is a JSON object. A value that is not "greedy_local" or
// "exact" is refused with the field "pairing". Returns 0 and *out, or LOOMORA_ERR_INVALID_ITEM with msg.
std::int32_t pairing_of_request(const char *text, std::size_t len, Pairing *out, char *msg, std::size_t cap) {
    *out = Pairing::kGreedyLocal;
    json::Document doc;
    json::parse_document(text, len, doc, "request");
    if (!doc.IsObject())
        return 0;
    json::Value::ConstMemberIterator it = doc.FindMember("pairing");
    if (it == doc.MemberEnd())
        return 0;
    if (it->value.IsString()) {
        const char *token = it->value.GetString();
        if (std::strcmp(token, "greedy_local") == 0)
            return 0;
        if (std::strcmp(token, "exact") == 0) {
            *out = Pairing::kExact;
            return 0;
        }
    }
    return refuse(msg, cap, "pairing", "must be greedy_local or exact");
}

// The image adjustments of compute.json for one image (research D2). An absent member is neutral (blur off below
// 0.01, gamma 1). The threshold step is on only when "threshold" is present: the UI writes it only while the step is
// on (ui/modern/windows-winui3/Prototype/ImageEditPipeline.cs).
struct Adjustments {
    double brightness;
    double contrast;
    double gamma;
    double blur;
    std::int32_t threshold;
    std::uint32_t flags;
    bool solid; // the image type is solid_shapes (the layer model, canvas.hpp); a photograph otherwise
    Adjustments() : brightness(0.0), contrast(0.0), gamma(1.0), blur(0.0), threshold(0), flags(0), solid(false) {}
};

const json::Value *member(const json::Value &object, const char *name) {
    if (!object.IsObject())
        return nullptr;
    json::Value::ConstMemberIterator it = object.FindMember(name);
    return it == object.MemberEnd() ? nullptr : &it->value;
}

double number_of(const json::Value &object, const char *name, double fallback) {
    const json::Value *v = member(object, name);
    return v != nullptr && v->IsNumber() ? v->GetDouble() : fallback;
}

bool flag_of(const json::Value &object, const char *name) {
    const json::Value *v = member(object, name);
    return v != nullptr && v->IsBool() && v->GetBool();
}

// The entry `id` of the section `section` of compute.json, or null.
const json::Value *entry_of(const json::Document &doc, const char *section, std::uint32_t id) {
    const json::Value *list = member(doc, section);
    return list != nullptr ? member(*list, json::dec(id).c_str()) : nullptr;
}

// True when the image entry `image` (images.<id> of compute.json) is of the type solid_shapes
// (images.<id>.adjustments.type, ADR 0037). An absent type is not solid shapes.
bool image_type_is_solid(const json::Value *image) {
    const json::Value *adj = image != nullptr ? member(*image, "adjustments") : nullptr;
    const json::Value *type = adj != nullptr ? member(*adj, "type") : nullptr;
    return type != nullptr && type->IsString() && std::strcmp(type->GetString(), "solid_shapes") == 0;
}

// The adjustments object `adj` of compute.json (null: none), as the job applies them (research D2,
// D5). The solid flag is not set here: see image_type_is_solid.
Adjustments adjustments_of(const json::Value *adj) {
    Adjustments a;
    if (adj == nullptr)
        return a;
    a.brightness = number_of(*adj, "brightness", 0.0);
    a.contrast = number_of(*adj, "contrast", 0.0);
    a.gamma = number_of(*adj, "gamma", 1.0);
    a.blur = number_of(*adj, "blur", 0.0);
    if (member(*adj, "threshold") != nullptr) {
        a.threshold = static_cast<std::int32_t>(number_of(*adj, "threshold", 0.0));
        a.flags |= LOOMORA_IMAGE_ADJ_THRESHOLD;
    }
    if (flag_of(*adj, "grayscale"))
        a.flags |= LOOMORA_IMAGE_ADJ_GRAYSCALE;
    if (flag_of(*adj, "invert"))
        a.flags |= LOOMORA_IMAGE_ADJ_INVERT;
    return a;
}

// The snapshot of the String of the job, as JSON text: {id, name, placement, geometry, adjustments,
// anchored}. The geometry and the adjustments are those of the image, the anchored rules those of
// the set the String uses (ADR 0048, point 8). The snapshot is copied when the job is created, so
// later edits leave it unchanged.
std::string string_snapshot_of(const Checked &c) {
    const json::Value *entry = entry_of(c.compute, "strings", c.string_id);
    const json::Value *image = entry_of(c.compute, "images", c.image);
    const json::Value *name = entry != nullptr ? member(*entry, "name") : nullptr;
    const json::Value *placement = entry != nullptr ? member(*entry, "placement") : nullptr;
    const json::Value *geometry = image != nullptr ? member(*image, "geometry") : nullptr;
    const json::Value *adjustments = image != nullptr ? member(*image, "adjustments") : nullptr;
    if (name == nullptr || placement == nullptr || geometry == nullptr || adjustments == nullptr)
        throw format::FormatError(
            LOOMORA_ERR_INVALID_ITEM,
            "string: the name, placement, geometry or adjustments are missing");
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    w.StartObject();
    w.Key("id");
    w.Uint(c.string_id);
    w.Key("name");
    name->Accept(w);
    w.Key("placement");
    placement->Accept(w);
    w.Key("geometry");
    geometry->Accept(w);
    w.Key("adjustments");
    adjustments->Accept(w);
    if (c.anchored) {
        w.Key("anchored");
        c.anchored_rules.Accept(w);
    }
    w.EndObject();
    return std::string(buffer.GetString(), buffer.GetSize());
}

// The name of a nail kind in nails.json (format/model/layout.hpp). The anchored fill places
// boundary, exclusion boundary and interior nails.
const char *kind_name_of(placement::NailKind kind) {
    switch (kind) {
    case placement::kKindExclusionBoundary:
        return "exclusion_boundary";
    case placement::kKindInterior:
        return "interior";
    default:
        return "boundary";
    }
}

// The outline or an exclusion of the frame, in integer micrometres.
Polygon polygon_um(const format::model::Shape &shape) {
    Polygon out;
    out.reserve(shape.polyline.size());
    for (std::size_t i = 0; i < shape.polyline.size(); ++i) {
        Point p;
        p.x = mm_to_um(shape.polyline[i].x);
        p.y = mm_to_um(shape.polyline[i].y);
        out.push_back(p);
    }
    return out;
}

// The RGBA of the target after the adjustments of compute.json (image_ops, research D2): tw by th pixels,
// straight alpha.
std::vector<std::uint8_t> adjusted_target(const std::uint8_t *rgba, std::uint32_t tw, std::uint32_t th,
                                          const Adjustments &adj) {
    const std::size_t bytes = static_cast<std::size_t>(tw) * th * 4;
    std::vector<std::uint8_t> adjusted(bytes);
    std::vector<std::uint8_t> scratch(adj.blur >= kMinBlur ? bytes : 0);
    const std::int64_t rc =
        image_ops::adjust(rgba, static_cast<std::int32_t>(tw), static_cast<std::int32_t>(th), adj.brightness,
                          adj.contrast, adj.gamma, adj.blur, adj.threshold, adj.flags, &adjusted[0], bytes,
                          scratch.empty() ? nullptr : &scratch[0], scratch.size());
    if (rc < 0 || static_cast<std::size_t>(rc) != bytes)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "images: the adjustments cannot be applied to the target");
    return adjusted;
}

// The target after the adjustments of compute.json (image_ops, research D2), cut to the window of
// the frame's proportions (frame_window, so that the image is not stretched), as luma over white
// with the rows turned upside down: row 0 is the bottom of the frame. The result has win.w by win.h
// entries. `alpha` receives the alpha of each of these pixels, in the same order.
std::vector<std::uint8_t> luma_of_target(const std::uint8_t *rgba, std::uint32_t tw,
                                         std::uint32_t th, const ImageWindow &win,
                                         const Adjustments &adj, std::vector<std::uint8_t> &alpha) {
    const std::vector<std::uint8_t> adjusted = adjusted_target(rgba, tw, th, adj);
    std::vector<std::uint8_t> luma(static_cast<std::size_t>(win.w) * win.h);
    alpha.assign(luma.size(), 0);
    for (std::uint32_t y = 0; y < win.h; ++y) {
        const std::size_t row = static_cast<std::size_t>(win.h - 1 - y) * win.w;
        for (std::uint32_t x = 0; x < win.w; ++x) {
            const std::uint8_t *p = &adjusted[(static_cast<std::size_t>(win.y + y) * tw + win.x + x) * 4];
            luma[row + x] = luma_over_white(p);
            alpha[row + x] = p[3];
        }
    }
    return luma;
}

// The luma of luma_of_target, box-resampled to nx by ny pixels, then converted to the Q8 number of string layers each
// pixel needs at the transparency of one layer (canvas.hpp: luma_layers_q8). The page contrast is not part of it.
std::vector<std::int64_t> layers_of_luma(const std::vector<std::uint8_t> &luma, const ImageWindow &win, bool solid,
                                         std::uint32_t nx, std::uint32_t ny, double transparency) {
    const std::vector<std::uint8_t> small = box_resample(luma, win.w, win.h, nx, ny);
    // One count per adjusted luma (256 integer logarithms), then a lookup for each pixel.
    const std::vector<std::int64_t> table = luma_layers_q8(transparency, solid);
    std::vector<std::int64_t> layers(small.size());
    for (std::size_t i = 0; i < small.size(); ++i)
        layers[i] = table[small[i]];
    return layers;
}

// One channel of a target pixel over the support colour, straight alpha, rounded half up:
// c a / 255 + b (255 - a) / 255. It is luma_over_white with the support colour in place of white.
std::uint8_t channel_over(std::uint8_t c, std::uint8_t alpha, std::uint8_t background) {
    return static_cast<std::uint8_t>((static_cast<std::uint32_t>(c) * alpha +
                                      static_cast<std::uint32_t>(background) * (255u - alpha) + 127u) /
                                     255u);
}

// The absorbance planes of the target for the colour model (colour separation, canvas.hpp): for each channel, the
// adjusted target composited over the support colour, cut to the window and turned upside down as luma_of_target does,
// box-resampled to nx by ny pixels, then converted to the target absorbance of each value. planes[c] receives nx * ny
// entries, row by row.
void target_absorbance_planes(const std::vector<std::uint8_t> &adjusted, std::uint32_t tw, const ImageWindow &win,
                              const std::uint8_t background[3], bool solid, std::uint32_t nx, std::uint32_t ny,
                              std::vector<std::int64_t> planes[3]) {
    // One absorbance per value (256 integer logarithms), then a lookup for each pixel.
    std::vector<std::int64_t> table(256);
    for (std::uint32_t v = 0; v < 256; ++v)
        table[v] = static_cast<std::int64_t>(target_absorbance_q32(static_cast<std::uint8_t>(v), solid));
    for (std::size_t c = 0; c < 3; ++c) {
        std::vector<std::uint8_t> channel(static_cast<std::size_t>(win.w) * win.h);
        for (std::uint32_t y = 0; y < win.h; ++y) {
            const std::size_t row = static_cast<std::size_t>(win.h - 1 - y) * win.w;
            for (std::uint32_t x = 0; x < win.w; ++x) {
                const std::uint8_t *p = &adjusted[(static_cast<std::size_t>(win.y + y) * tw + win.x + x) * 4];
                channel[row + x] = channel_over(p[c], p[3], background[c]);
            }
        }
        const std::vector<std::uint8_t> small = box_resample(channel, win.w, win.h, nx, ny);
        planes[c].resize(small.size());
        for (std::size_t i = 0; i < small.size(); ++i)
            planes[c][i] = table[small[i]];
    }
}

// The ink of a spool for the colour model (greedy.hpp): the absorbance of one layer of its colour at the transparency
// of the job. The colour is "#rrggbb", read as background_rgb_of reads it (canvas.hpp).
Ink ink_of_spool(const std::string &colour, double transparency) {
    std::uint8_t rgb[3];
    background_rgb_of(colour, rgb);
    Ink ink = Ink();
    ink_absorbance_q32(rgb, transparency, ink.absorbance);
    return ink;
}

// ---- the anchored fill (spec 014, research R1) ----

// The member `name` of `object`, which jobs::validate has checked to be present.
const json::Value &checked_member(const json::Value &object, const char *name) {
    const json::Value *value = member(object, name);
    if (value == nullptr)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                  std::string(name) + ": the member is missing");
    return *value;
}

// The text of a string member, which jobs::validate has checked.
std::string text_of(const json::Value &value) {
    if (!value.IsString())
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "string: a string is expected");
    return std::string(value.GetString(), value.GetStringLength());
}

// The seed of the anchored rules: 16 lowercase hexadecimal digits, read as one 64-bit value (ADR
// 0034).
std::uint64_t seed_of(const json::Value &seed) {
    const std::string digits = text_of(seed);
    if (digits.size() != 16)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                  "seed: must be 16 lowercase hexadecimal digits");
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < digits.size(); ++i) {
        const char c = digits[i];
        const std::uint64_t digit = c <= '9' ? static_cast<std::uint64_t>(c - '0')
                                             : static_cast<std::uint64_t>(c - 'a' + 10);
        value = value * 16 + digit;
    }
    return value;
}

// The fill of the anchored rules as the placement parameters, built in C++ (research R1). The
// count is the maximum number of nails (max_nails). computed_name is read by the layout name rule
// of the C API only, not by the placement.
placement::Params placement_params_of(const json::Value &rules, std::uint32_t frame,
                                      std::uint32_t image, bool solid) {
    placement::Params p = placement::Params();
    p.frame = frame;
    p.has_image = true;
    p.image = image;
    p.has_image_type = true;
    p.image_type = solid ? placement::kSolidShapes : placement::kPhotograph;

    const std::string token = text_of(checked_member(rules, "placement"));
    if (token == "edge") {
        const json::Value &edge = checked_member(rules, "edge");
        p.placement = placement::kEdge;
        p.detector = text_of(checked_member(edge, "detector")) == "sobel" ? placement::kSobel
                                                                          : placement::kCanny;
        p.low_threshold = static_cast<std::uint32_t>(number_of(edge, "low_threshold", 0.0));
        p.high_threshold = static_cast<std::uint32_t>(number_of(edge, "high_threshold", 0.0));
        if (member(edge, "black_white_threshold") != nullptr) {
            p.has_black_white_threshold = true;
            p.black_white_threshold =
                static_cast<std::uint32_t>(number_of(edge, "black_white_threshold", 0.0));
        }
    } else if (token == "density") {
        const json::Value &density = checked_member(rules, "density");
        p.placement = placement::kDensity;
        const std::string method = text_of(checked_member(density, "method"));
        if (method == "voronoi_halftoning")
            p.density_method = placement::kVoronoiHalftoning;
        else if (method == "poisson_disk_sampling")
            p.density_method = placement::kPoissonDiskSampling;
        else
            p.density_method = placement::kBlueNoise;
        p.density_percent = number_of(density, "percent", 0.0);
    } else if (token == "mesh") {
        const json::Value &mesh = checked_member(rules, "mesh");
        p.placement = placement::kMesh;
        p.mesh_method = text_of(checked_member(mesh, "method")) == "delaunay_triangulation"
                            ? placement::kDelaunayTriangulation
                            : placement::kAdaptiveGrid;
        p.grid_spacing_mm = number_of(mesh, "grid_spacing_mm", 0.0);
        // An anchored mesh always follows the contours of the solid shape (data-model.md, Anchored
        // rules).
        p.has_contours = true;
        p.contours = true;
    } else {
        throw format::FormatError(
            LOOMORA_ERR_INVALID_ITEM,
            "string: the placement of an anchored String is not edge, density or mesh");
    }
    p.targets = placement::nailing_areas_of(p.placement);
    p.count = static_cast<std::uint32_t>(number_of(rules, "max_nails", 0.0));
    p.max_nails = p.count;
    p.seed = seed_of(checked_member(rules, "seed"));
    p.min_distance_mm = number_of(rules, "min_distance_mm", 0.0);
    p.nail_diameter_mm = number_of(rules, "nail_diameter_mm", 0.0);
    return p;
}

// The motif request of the anchored rules (placement::run_motif): the motif object as JSON text,
// the sizes of the rules and the string diameter of the spool. The image type is checked by
// check_project, and passed on as well.
placement::MotifRequest motif_request_of(const json::Value &rules, bool solid,
                                         double string_diameter_mm) {
    placement::MotifRequest request;
    rapidjson::StringBuffer text;
    rapidjson::Writer<rapidjson::StringBuffer> writer(text);
    checked_member(rules, "motif").Accept(writer);
    request.motif_json.assign(text.GetString(), text.GetSize());
    request.min_distance_mm = number_of(rules, "min_distance_mm", 0.0);
    request.has_string_diameter = true;
    request.string_diameter_mm = string_diameter_mm;
    request.nail_diameter_mm = number_of(rules, "nail_diameter_mm", 0.0);
    request.max_nails = static_cast<std::uint32_t>(number_of(rules, "max_nails", 0.0));
    request.photograph = !solid;
    return request;
}

// True when the nail centre (x_um, y_um) lies inside the outline of the geometry and in none of its
// exclusions.
bool inside_frame(const placement::Geometry &geometry, std::int64_t x_um, std::int64_t y_um) {
    const double x = static_cast<double>(x_um) / 1000.0;
    const double y = static_cast<double>(y_um) / 1000.0;
    if (!placement::point_in_polygon(x, y, geometry.outline))
        return false;
    for (std::size_t h = 0; h < geometry.exclusions.size(); ++h)
        if (placement::point_in_polygon(x, y, geometry.exclusions[h]))
            return false;
    return true;
}

// A nail of an anchored motif run: the placed nail, and whether it is a corner nail. A corner nail takes no part in
// the hatching pairs (ADR 0043, points 3 and 4).
struct AnchoredNail {
    placement::PlacedNail placed;
    bool corner;
};

// The nails of a motif run on the image of the placement geometry (research R1): the nails of the
// motif, then the corner nails, as placement nails. The outline of the geometry is the support edge
// the nails keep away from. A refusal of the run is returned in `refusal` and the function returns
// false.
// shortcut: the motif run reads only the image, so the nails outside the frame are dropped after
// the run and the pattern is not clipped to the frame, which leaves gaps at its edge. Clip the
// pattern to the frame when a gap matters.
bool motif_nails_of(const placement::MotifRequest &request, const placement::Geometry &geometry,
                    std::vector<AnchoredNail> &nails, placement::Refusal &refusal) {
    const TracedImage image = trace_geometry(geometry);
    placement::MotifRequest with_edge = request;
    with_edge.outline = geometry.outline;
    placement::MotifRun run;
    if (!placement::run_motif(with_edge, solid_image_of(image.shapes), corner_points_of(image), run,
                              refusal))
        return false;
    // The nails of the Eulerian path lie on the outline of the shapes, so they are boundary nails.
    // shortcut: a nail on a hole is a boundary nail too, not an exclusion boundary nail, because
    // the ring of each nail is not read. Read the ring when the kind of a hole nail is reported.
    const placement::NailKind pattern_kind =
        run.motif.pattern == placement::MotifPattern::kEulerianPath ? placement::kKindBoundary
                                                                    : placement::kKindInterior;
    nails.clear();
    for (std::size_t i = 0; i < run.placement.nails.size(); ++i) {
        const placement::Nail &found = run.placement.nails[i];
        if (!inside_frame(geometry, found.x_um, found.y_um))
            continue;
        const placement::PlacedNail placed = {static_cast<std::uint32_t>(pattern_kind), found.x_um,
                                              found.y_um};
        const AnchoredNail nail = {placed, false};
        nails.push_back(nail);
    }
    for (std::size_t c = 0; c < run.corners.size(); ++c) {
        const placement::CornerPoint &found = run.corners[c];
        if (!inside_frame(geometry, found.x_um, found.y_um))
            continue;
        const placement::NailKind kind = found.side == placement::ContourSide::kOuter
                                             ? placement::kKindBoundary
                                             : placement::kKindExclusionBoundary;
        const placement::PlacedNail placed = {static_cast<std::uint32_t>(kind), found.x_um,
                                              found.y_um};
        const AnchoredNail nail = {placed, true};
        nails.push_back(nail);
    }
    return true;
}

// The placement raster of the target (placement/raster.hpp): the luma and the alpha of the frame
// window with row 0 at the top, and at most kMaxRasterSide pixels on the longer side. `luma` and
// `alpha` are the window with its bottom row first (luma_of_target).
placement::Raster placement_raster_of(const std::vector<std::uint8_t> &luma,
                                      const std::vector<std::uint8_t> &alpha,
                                      const ImageWindow &win) {
    std::uint32_t nw = win.w;
    std::uint32_t nh = win.h;
    const std::uint32_t longest = std::max(win.w, win.h);
    if (longest > placement::kMaxRasterSide) {
        const std::uint64_t side = placement::kMaxRasterSide;
        nw = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(win.w * side / longest));
        nh = std::max<std::uint32_t>(1, static_cast<std::uint32_t>(win.h * side / longest));
    }
    std::vector<std::uint8_t> small = luma;
    std::vector<std::uint8_t> small_alpha = alpha;
    if (nw != win.w || nh != win.h) {
        small = box_resample(luma, win.w, win.h, nw, nh);
        small_alpha = box_resample(alpha, win.w, win.h, nw, nh);
    }
    placement::Raster raster;
    raster.width = nw;
    raster.height = nh;
    raster.luma.resize(static_cast<std::size_t>(nw) * nh);
    raster.placeable.resize(static_cast<std::size_t>(nw) * nh);
    for (std::uint32_t row = 0; row < nh; ++row) {
        const std::size_t source = static_cast<std::size_t>(nh - 1 - row) * nw;
        std::memcpy(&raster.luma[static_cast<std::size_t>(row) * nw], &small[source], nw);
        std::memcpy(&raster.placeable[static_cast<std::size_t>(row) * nw], &small_alpha[source],
                    nw);
    }
    return raster;
}

// The points of an outline or an exclusion, in millimetres.
std::vector<placement::Point> points_mm_of(const format::model::Shape &shape) {
    std::vector<placement::Point> out;
    out.reserve(shape.polyline.size());
    for (std::size_t i = 0; i < shape.polyline.size(); ++i) {
        const placement::Point p = {shape.polyline[i].x, shape.polyline[i].y};
        out.push_back(p);
    }
    return out;
}

// The geometry of the placement of an anchored String (placement/params.hpp): the frame box,
// centred on the origin, its outline and exclusions, and the raster of the target.
placement::Geometry placement_geometry_of(const format::model::Frame &frame,
                                          placement::Raster raster) {
    placement::Geometry g;
    g.width_mm = frame.width_mm;
    g.height_mm = frame.height_mm;
    g.outline = points_mm_of(frame.outline);
    for (std::size_t i = 0; i < frame.exclusions.size(); ++i)
        g.exclusions.push_back(points_mm_of(frame.exclusions[i]));
    g.raster = std::move(raster);
    return g;
}

// The greedy callback of one advance. The search counts the lines of the whole run, so only the lines past those
// already reported are passed on; a non-zero return of cb cancels the run.
struct Forward {
    JobCallback cb;
    void *user;
    std::uint64_t reported;
    std::uint64_t total;
    bool cancelled;
};

int forward_line(void *p, std::size_t lines, std::size_t) {
    Forward *f = static_cast<Forward *>(p);
    if (f->cancelled)
        return 1;
    if (static_cast<std::uint64_t>(lines) > f->reported) {
        f->reported = lines;
        if (f->cb != nullptr && f->cb(f->user, lines, f->total) != 0)
            f->cancelled = true;
    }
    return f->cancelled ? 1 : 0;
}

// The capability report of a job without a GPU runtime: the GPU is not available to it.
gpu::CapabilityReport no_runtime_report() {
#if LOOMORA_HAS_GPU_ENGINE
    gpu::CapabilityReport report;
    report.reason = "The job has no GPU runtime.";
    return report;
#else
    return gpu::unusable_report(gpu::UnusableCause::kNoEngineInBuild);
#endif
}

// The report that the engine choice of a request reads: the one of the adapter kind the request asks for. A cpu
// request reads none, so it never starts the runtime.
gpu::CapabilityReport report_of(Engine requested, gpu::AdapterKind kind, gpu::GpuRuntime *runtime) {
    if (requested == kEngineCpu)
        return gpu::CapabilityReport();
    if (runtime == nullptr)
        return no_runtime_report();
    return runtime->capability(kind);
}

// The refusal of a gpu request: "engine: " and the reason (contracts/c-api-path-gpu.md, Request).
std::int32_t refuse_engine(char *msg, std::size_t cap, const gpu::EngineChoice &choice) {
    set_message(msg, cap, "engine: " + choice.reason);
    return choice.refusal == gpu::Refusal::kNoMemory ? LOOMORA_ERR_NO_MEMORY : LOOMORA_ERR_INVALID_ITEM;
}

// The one clock read used when the job has no GPU runtime (clock_for): std::clock in milliseconds, the wall time on
// Windows (the one platform with a GPU engine) and the processor time elsewhere.
std::uint64_t processor_now_ms(void *) {
    const std::uint64_t ticks = static_cast<std::uint64_t>(std::clock());
    return ticks * 1000u / static_cast<std::uint64_t>(CLOCKS_PER_SEC);
}

// The clock that times the advance calls: the runtime's clock, or processor_now_ms when the job has no runtime.
gpu::ClockSeam clock_for(gpu::GpuRuntime *runtime) {
    if (runtime != nullptr)
        return runtime->clock();
    gpu::ClockSeam seam;
    seam.now_ms = &processor_now_ms;
    seam.context = nullptr;
    return seam;
}

// Adds the clock time between its construction and its destruction to a total (the work of one advance call).
class ElapsedTimer {
  public:
    ElapsedTimer(const gpu::ClockSeam &clock, std::uint64_t *total_ms)
        : clock_(clock), total_ms_(total_ms), start_ms_(clock.now_ms(clock.context)) {}
    ~ElapsedTimer() { *total_ms_ += clock_.now_ms(clock_.context) - start_ms_; }
    ElapsedTimer(const ElapsedTimer &) = delete;
    ElapsedTimer &operator=(const ElapsedTimer &) = delete;

  private:
    gpu::ClockSeam clock_;
    std::uint64_t *total_ms_;
    std::uint64_t start_ms_;
};

// ---- the vector mode (spec 010) ----

const std::int64_t kLayerUnits = 256; // one string layer, in the Q8 units of the canvas (greedy.hpp)
const double kPi = 3.14159265358979323846;
const double kLatticeToleranceUm = 3.0; // the rounding of two lattice nodes to micrometres moves their distance by less

// The fill patterns a vector run draws (ADR 0025). kVectorNone is the pattern of a photographic request.
enum VectorPattern { kVectorNone, kVectorHatching, kVectorTriangulation, kVectorPolygonal, kVectorEulerian };

// One step of a vector run: the string from nail `from` to nail `to` (indices in the nail list of the run), its kind
// (0 pattern, 1 duplicated, 2 joining, as the result object writes it) and its winding (0 clockwise,
// 1 counter-clockwise).
struct VectorStep {
    std::size_t from;
    std::size_t to;
    std::uint8_t kind;
    std::uint8_t winding;
};

// True when the request names "mode":"vector". Then *pattern is its fill_pattern and *motif is the motif its pattern
// object holds, read by the one parser of the motif (placement::parse_motif), as defaults when the object is absent.
// request.cpp has already refused a wrong object, so a parse failure here leaves the defaults.
bool vector_request_of(const char *text, std::size_t len, VectorPattern *pattern, placement::Motif *motif) {
    *pattern = kVectorNone;
    json::Document doc;
    json::parse_document(text, len, doc, "request");
    if (!doc.IsObject())
        return false;
    const json::Value *mode = member(doc, "mode");
    if (mode == nullptr || !mode->IsString() || std::strcmp(mode->GetString(), "vector") != 0)
        return false;
    const json::Value *fill = member(doc, "fill_pattern");
    if (fill == nullptr || !fill->IsString())
        return true;
    const std::string token(fill->GetString(), fill->GetStringLength());
    if (token == "hatching")
        *pattern = kVectorHatching;
    else if (token == "triangulation")
        *pattern = kVectorTriangulation;
    else if (token == "polygonal_patterns")
        *pattern = kVectorPolygonal;
    else if (token == "eulerian_path")
        *pattern = kVectorEulerian;
    if (*pattern == kVectorNone || *pattern == kVectorEulerian)
        return true;
    const json::Value *object = member(doc, token.c_str());
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    w.StartObject();
    w.Key("pattern");
    w.String(token.c_str(), static_cast<rapidjson::SizeType>(token.size()));
    if (object != nullptr) {
        w.Key(token.c_str(), static_cast<rapidjson::SizeType>(token.size()));
        object->Accept(w);
    }
    w.EndObject();
    placement::Refusal refusal;
    placement::parse_motif(std::string(buffer.GetString(), buffer.GetSize()), *motif, refusal);
    return true;
}

// The motif pattern a fill pattern is the motif of. The Eulerian path has no motif.
bool motif_pattern_of(VectorPattern pattern, placement::MotifPattern *out) {
    switch (pattern) {
    case kVectorHatching:
        *out = placement::MotifPattern::kHatching;
        return true;
    case kVectorTriangulation:
        *out = placement::MotifPattern::kTriangulation;
        return true;
    case kVectorPolygonal:
        *out = placement::MotifPattern::kPolygonalPatterns;
        return true;
    default:
        return false;
    }
}

// The nail that a candidate of a contour run has no place for: it lies closer than the minimum
// distance to a layout nail or to the support edge, so it is not added (FR-019 b).
const std::size_t kNoNail = static_cast<std::size_t>(-1);

// The candidate nails and strings of the pattern on a contour layout (spec 010, FR-019 b, research O-5 option A),
// placed by one call of placement::place_motif on the image as a whole (every solid shape, one bounding box and one
// lattice or hatching family) with the parameters of the run. Contract: `nails` holds every candidate in generator order
// (the order of the placement), and `nails[k].index` is k. `nail_of[k]` is the index of the nail of the run that candidate k stands for: a layout nail at
// the same coordinates, an earlier added nail at the same coordinates, the candidate itself when it was added, or
// kNoNail when it was refused for lying closer than the minimum distance to a layout nail or to the
// support edge. `edges` are the candidate strings of the pattern, between candidate indices, and
// `edge_shape[e]` is the shape that holds edge e (the one that holds its middle, else one of its
// ends, else the first shape).
// `added` are the nails the run adds, in candidate order, and the nail at position k has the index (layout nail count
// + k). `has_refusal` is true when place_motif refused the image for a reason other than `no_string_fits` (such as a
// motif that needs more nails than the placement allows), and `refusal` is that refusal, so that a run with no candidate
// can report it instead of a misleading `no_string_fits`.
struct ContourCandidates {
    ContourCandidates() : has_refusal(false) {}
    std::vector<placement::Nail> nails;
    std::vector<std::size_t> nail_of;
    std::vector<placement::GraphEdge> edges;
    std::vector<std::size_t> edge_shape;
    std::vector<placement::Nail> added;
    bool has_refusal;
    placement::Refusal refusal;
};

// What plan_vector_route reads (spec 010, research R-05, R-09, R-10). `nails` and `table` are the nails of the layout
// (and, for a contour layout, the nails the run added) and the admissibility table built on them, and `shapes` the
// solid shapes of the image. `contour` is null unless the run is a contour run (FR-019 b).
struct PlanInput {
    VectorPattern pattern;
    bool use_motif;                   // the layout holds the motif of this pattern, in `motif`
    placement::Motif motif;
    Pairing pairing;
    std::size_t start;                // index of the start nail
    std::int64_t min_distance_um;     // the layout minimum distance
    // The support outline in mm: the edge that the nails keep away from.
    const std::vector<placement::Point> *outline;
    const AdmissibilityTable *table;
    const std::vector<NailGeometry> *nails;
    const std::vector<VectorShape> *shapes;
    const ContourCandidates *contour;
    PlanInput()
        : pattern(kVectorNone), use_motif(false), pairing(Pairing::kGreedyLocal), start(0),
          min_distance_um(0), outline(nullptr), table(nullptr), nails(nullptr), shapes(nullptr),
          contour(nullptr) {}
};

// The route of a vector run and the pattern strings left out for a missing end nail (FR-008).
struct Plan {
    Plan() : left_out(0) {}
    Route route;
    std::uint64_t left_out;
};

std::vector<placement::Nail> nails_of(const std::vector<NailGeometry> &geometry) {
    std::vector<placement::Nail> nails;
    nails.reserve(geometry.size());
    for (std::size_t k = 0; k < geometry.size(); ++k) {
        const placement::Nail nail = {k, geometry[k].centre.x, geometry[k].centre.y};
        nails.push_back(nail);
    }
    return nails;
}

// Distance of two nail centres, rounded half up to whole micrometres (research R-13).
std::int64_t distance_um(const placement::Nail &a, const placement::Nail &b) {
    const double dx = static_cast<double>(a.x_um - b.x_um), dy = static_cast<double>(a.y_um - b.y_um);
    return static_cast<std::int64_t>(std::floor(::hypot(dx, dy) + 0.5));
}

// True when a fill pattern run on this layout is a contour run (FR-019 b): the pattern has a motif and the layout holds
// none, so the run adds the nails the pattern needs. The Eulerian path has no motif and adds no nail.
bool is_contour_run(VectorPattern pattern, bool layout_has_motif) {
    placement::MotifPattern motif_pattern = placement::MotifPattern::kHatching;
    return !layout_has_motif && motif_pattern_of(pattern, &motif_pattern);
}

// The shape that holds a candidate edge: the one that holds its middle, else the one that holds one of its ends, else the
// first shape.
std::size_t edge_shape_of(const std::vector<VectorShape> &shapes, const placement::Nail &a, const placement::Nail &b) {
    const double ax = static_cast<double>(a.x_um), ay = static_cast<double>(a.y_um);
    const double bx = static_cast<double>(b.x_um), by = static_cast<double>(b.y_um);
    std::size_t s = shape_holding(shapes, (ax + bx) / 2.0, (ay + by) / 2.0);
    if (s >= shapes.size())
        s = shape_holding(shapes, ax, ay);
    if (s >= shapes.size())
        s = shape_holding(shapes, bx, by);
    return s < shapes.size() ? s : 0;
}

// Places the candidate nails of the pattern of `motif` on the image as a whole and keeps the ones
// that may be added (FR-019 b, research O-5 option A). An image that place_motif refuses gives no
// candidate. The candidates are taken in generator order and each one is treated alone. A candidate
// stands for the layout nail at its exact coordinates when there is one (nails at equal coordinates
// are one nail, research R-13). A candidate closer than `min_distance_um` (the distance rounded to
// whole micrometres, as the check of the strings reads it) to a layout nail, or to the support
// `outline` (nails_clear_of_edge), is refused. The others are added, or they stand for the added
// nail at their coordinates. `layout` holds the nails of the layout, which are never changed.
// Deterministic: the layout is searched by x then index, with no hash container and no pointer
// value.
ContourCandidates place_contour_candidates(const std::vector<VectorShape> &shapes,
                                           const placement::Motif &motif,
                                           const std::vector<placement::Point> &outline,
                                           std::int64_t min_distance_um,
                                           const std::vector<NailGeometry> &layout) {
    ContourCandidates result;
    std::vector<std::size_t> by_x(layout.size());
    for (std::size_t k = 0; k < by_x.size(); ++k)
        by_x[k] = k;
    std::sort(by_x.begin(), by_x.end(), [&layout](std::size_t a, std::size_t b) {
        if (layout[a].centre.x != layout[b].centre.x)
            return layout[a].centre.x < layout[b].centre.x;
        return a < b;
    });
    std::map<std::pair<std::int64_t, std::int64_t>, std::size_t> added_at;

    placement::MotifPlacement placed;
    placement::Refusal refusal;
    if (!placement::place_motif(solid_image_of(shapes), motif, min_distance_um, placed, refusal)) {
        // A pattern with no string or no nail in the shape adds no candidate and does not refuse the run.
        if (refusal.code != placement::RefusalCode::kNoStringFits &&
            refusal.code != placement::RefusalCode::kNoNailInShape) {
            result.has_refusal = true;
            result.refusal = refusal;
        }
        return result;
    }
    // The support edge rule of every placement: a candidate on the edge is refused, see below.
    const std::vector<bool> clear =
        placement::nails_clear_of_edge(outline, min_distance_um, placed.nails);
    for (std::size_t c = 0; c < placed.nails.size(); ++c) {
        const std::int64_t cx = placed.nails[c].x_um, cy = placed.nails[c].y_um;
        const placement::Nail candidate = {c, cx, cy};
        result.nails.push_back(candidate);

        // The layout nails whose x lies within the minimum distance of the candidate, in x then index order.
        std::size_t lo = 0, hi = by_x.size();
        while (lo < hi) {
            const std::size_t mid = lo + (hi - lo) / 2;
            if (layout[by_x[mid]].centre.x < cx - min_distance_um)
                lo = mid + 1;
            else
                hi = mid;
        }
        std::size_t same = kNoNail;
        bool too_close = false;
        for (std::size_t k = lo; k < by_x.size() && layout[by_x[k]].centre.x <= cx + min_distance_um; ++k) {
            const std::size_t i = by_x[k];
            if (layout[i].centre.x == cx && layout[i].centre.y == cy) {
                if (same == kNoNail || i < same)
                    same = i;
                continue;
            }
            const placement::Nail other = {i, layout[i].centre.x, layout[i].centre.y};
            if (distance_um(candidate, other) < min_distance_um)
                too_close = true;
        }
        std::size_t index = kNoNail;
        if (same != kNoNail) {
            index = same;
        } else if (!too_close && clear[c]) {
            const std::map<std::pair<std::int64_t, std::int64_t>, std::size_t>::const_iterator seen =
                added_at.find(std::make_pair(cx, cy));
            if (seen != added_at.end()) {
                index = seen->second;
            } else {
                index = layout.size() + result.added.size();
                const placement::Nail nail = {index, cx, cy};
                result.added.push_back(nail);
                added_at[std::make_pair(cx, cy)] = index;
            }
        }
        result.nail_of.push_back(index);
    }
    for (std::size_t e = 0; e < placed.edges.size(); ++e) {
        const placement::GraphEdge edge = {placed.edges[e].from, placed.edges[e].to,
                                           placed.edges[e].length_um};
        result.edges.push_back(edge);
        result.edge_shape.push_back(edge_shape_of(shapes, placed.nails[placed.edges[e].from],
                                                  placed.nails[placed.edges[e].to]));
    }
    return result;
}

// V4 `no_string_fits` for the candidates of a contour run (data-model.md section 3): the pattern has at least one string
// in the shapes of the image. The count that matters is the pattern's: the hatching parts, the lattice edges, or for
// the triangulation the nails (it needs 3 at least). When the candidates are empty because place_motif refused the image
// for another reason, that refusal is reported instead. Returns true when the rule holds and leaves `refusal` unchanged.
bool check_contour_fits(VectorPattern pattern, const ContourCandidates &candidates, placement::Refusal &refusal) {
    bool fits = true;
    placement::Refusal found;
    switch (pattern) {
    case kVectorHatching:
        fits = placement::check_hatching_lines(candidates.edges.size(), found);
        break;
    case kVectorPolygonal:
        fits = placement::check_lattice_edges(candidates.edges.size(), found);
        break;
    case kVectorTriangulation:
        fits = placement::check_triangulation_nails(candidates.nails.size(), found);
        break;
    default:
        break;
    }
    if (fits)
        return true;
    refusal = candidates.has_refusal && candidates.nails.empty() ? candidates.refusal : found;
    return false;
}

StringRules rules_of(const RegionGeometry &region, const PlanInput &in) {
    const StringRules rules = {region, *in.table, in.min_distance_um};
    return rules;
}

RegionGeometry region_of(const VectorShape &shape) {
    RegionGeometry region;
    region.outline = shape.outer;
    region.exclusions = shape.holes;
    return region;
}

// The nails of each shape, as indices in ascending order. A nail that no shape holds is in none of the lists.
std::vector<std::vector<std::size_t> > members_of(const std::vector<placement::Nail> &nails,
                                                  const std::vector<VectorShape> &shapes) {
    std::vector<std::vector<std::size_t> > members(shapes.size());
    for (std::size_t k = 0; k < nails.size(); ++k) {
        const std::size_t s =
            shape_holding(shapes, static_cast<double>(nails[k].x_um), static_cast<double>(nails[k].y_um));
        if (s < shapes.size())
            members[s].push_back(k);
    }
    return members;
}

// The nails of a list of members, renumbered by position in the list.
std::vector<placement::Nail> local_nails(const std::vector<placement::Nail> &nails,
                                         const std::vector<std::size_t> &members) {
    std::vector<placement::Nail> local;
    local.reserve(members.size());
    for (std::size_t k = 0; k < members.size(); ++k) {
        const placement::Nail nail = {k, nails[members[k]].x_um, nails[members[k]].y_um};
        local.push_back(nail);
    }
    return local;
}

// The outline cycles of the nails of a run (research R-10): for each shape, the nails on its outer outline, then the
// nails on each hole, each cycle in its order along the outline. A cycle with fewer than 3 nails is kept here and
// skipped by outline_route.
std::vector<std::vector<placement::Nail> > outline_cycles_of(const std::vector<placement::Nail> &nails,
                                                             const std::vector<VectorShape> &shapes) {
    std::vector<std::vector<placement::Nail> > cycles;
    const std::vector<std::vector<std::size_t> > members = members_of(nails, shapes);
    for (std::size_t s = 0; s < members.size(); ++s) {
        if (members[s].size() < 2)
            continue;
        const std::vector<PatternString> strings =
            outline_strings(local_nails(nails, members[s]), region_of(shapes[s]));
        std::vector<placement::Nail> cycle;
        std::size_t last_to = 0;
        for (std::size_t k = 0; k < strings.size(); ++k) {
            if (!cycle.empty() && strings[k].from != last_to) {
                cycles.push_back(cycle);
                cycle.clear();
            }
            cycle.push_back(nails[members[s][strings[k].from]]);
            last_to = strings[k].to;
        }
        if (!cycle.empty())
            cycles.push_back(cycle);
    }
    return cycles;
}

// Makes the cycle that holds the nail `start` the first one, starting at that nail. The first cycle takes the place of
// the start cycle. The cycles stay unchanged when no cycle holds the nail.
void enter_at_start(std::vector<std::vector<placement::Nail> > &cycles, std::size_t start) {
    for (std::size_t c = 0; c < cycles.size(); ++c) {
        std::size_t at = cycles[c].size();
        for (std::size_t k = 0; k < cycles[c].size(); ++k) {
            if (cycles[c][k].index == start) {
                at = k;
                break;
            }
        }
        if (at == cycles[c].size())
            continue;
        std::rotate(cycles[c].begin(), cycles[c].begin() + static_cast<std::ptrdiff_t>(at), cycles[c].end());
        std::swap(cycles[0], cycles[c]);
        break;
    }
}

// The route of hatching on the nails of a run (spec 010, solid shapes): the outline of each shape first, every outline
// nail wrapped once, then the parts from the nail where the outline ends.
Route hatching_route(const PlanInput &in, const std::vector<placement::Nail> &nails,
                     const std::vector<HatchingPart> &parts) {
    std::vector<std::vector<placement::Nail> > cycles = outline_cycles_of(nails, *in.shapes);
    enter_at_start(cycles, in.start);
    return outline_then_zigzag_route(cycles, parts, nails[in.start]);
}

placement::Graph graph_of(const std::vector<placement::Nail> &nails, const std::vector<PatternString> &strings) {
    placement::Graph graph;
    graph.nodes = nails;
    for (std::size_t k = 0; k < strings.size(); ++k) {
        const placement::GraphEdge edge = {strings[k].from, strings[k].to, strings[k].length_um};
        graph.edges.push_back(edge);
    }
    return graph;
}

// A nail with its position across and along a hatching line.
struct LinePosition {
    double across;
    double along;
    std::size_t index;
};

bool across_less(const LinePosition &a, const LinePosition &b) {
    if (a.across != b.across)
        return a.across < b.across;
    return a.index < b.index;
}

bool along_less(const LinePosition &a, const LinePosition &b) {
    if (a.along != b.along)
        return a.along < b.along;
    return a.index < b.index;
}

// The parts of the hatching lines on a list of nails, and the line and the position along it of each nail.
struct HatchingParts {
    placement::Graph parts;
    std::vector<std::size_t> line_of;
    std::vector<std::int64_t> offset_of;
};

// The nails that take part in the hatching parts of a motif layout, as ascending positions in `geometry`: every nail but
// the corner nails. The outline and the admissibility table keep the corner nails.
std::vector<std::size_t> hatching_members(const std::vector<NailGeometry> &geometry) {
    std::vector<std::size_t> members;
    members.reserve(geometry.size());
    for (std::size_t k = 0; k < geometry.size(); ++k) {
        if (!geometry[k].corner)
            members.push_back(k);
    }
    return members;
}

// Groups the nails at the positions `members` of `nails` by their position across the lines of a hatching motif (two
// nails of one line differ by a micrometre or two, two lines by the step), sorts each group along the line and takes the
// nails two by two: each pair is a part (research R-05). The two end nails of a part come as a pair on a line of the
// motif. The nails outside `members` take no part. Used for the members of a motif layout and for all the candidates of
// a contour run.
HatchingParts hatching_parts(const placement::Motif &motif, const std::vector<placement::Nail> &nails,
                             const std::vector<std::size_t> &members) {
    HatchingParts result;
    const double angle = motif.hatching.angle_deg * kPi / 180.0;
    const double along_x = std::cos(angle), along_y = std::sin(angle);
    std::vector<LinePosition> positions;
    positions.reserve(members.size());
    for (std::size_t m = 0; m < members.size(); ++m) {
        const std::size_t k = members[m];
        const double x = static_cast<double>(nails[k].x_um), y = static_cast<double>(nails[k].y_um);
        const LinePosition p = {-x * along_y + y * along_x, x * along_x + y * along_y, k};
        positions.push_back(p);
    }
    std::sort(positions.begin(), positions.end(), across_less);
    const double gap = static_cast<double>(motif.hatching.step_um) / 2.0;

    result.line_of.assign(nails.size(), 0);
    result.offset_of.assign(nails.size(), 0);
    result.parts.nodes = nails;
    std::size_t line = 0;
    std::size_t first = 0;
    while (first < positions.size()) {
        std::size_t last = first + 1;
        while (last < positions.size() && positions[last].across - positions[last - 1].across <= gap)
            ++last;
        std::vector<LinePosition> group(positions.begin() + static_cast<std::ptrdiff_t>(first),
                                        positions.begin() + static_cast<std::ptrdiff_t>(last));
        std::sort(group.begin(), group.end(), along_less);
        bool used = false;
        for (std::size_t k = 0; k + 1 < group.size(); k += 2) {
            const std::size_t a = group[k].index, b = group[k + 1].index;
            const placement::GraphEdge edge = {a, b, distance_um(nails[a], nails[b])};
            result.parts.edges.push_back(edge);
            result.line_of[a] = line;
            result.line_of[b] = line;
            result.offset_of[a] = static_cast<std::int64_t>(std::floor(group[k].along + 0.5));
            result.offset_of[b] = result.offset_of[a];
            used = true;
        }
        if (used)
            ++line;
        first = last;
    }
    return result;
}

// The route of hatching on a contour layout (FR-019 b): the outline of the shapes, then the parts of the candidate
// nails of the pattern. A part with an end that was refused (kNoNail) is left out and counted, the others are parts
// between nails of the run, which are layout nails or added nails. Each kept part passes the check of the strings.
Plan plan_hatching_contour(const PlanInput &in, const std::vector<placement::Nail> &nails) {
    Plan plan;
    const ContourCandidates &contour = *in.contour;
    if (contour.nails.size() < 2)
        return plan;
    std::vector<std::size_t> every(contour.nails.size());
    for (std::size_t k = 0; k < every.size(); ++k)
        every[k] = k;
    const HatchingParts candidates = hatching_parts(in.motif, contour.nails, every);
    placement::Graph parts;
    parts.nodes = nails;
    std::vector<std::size_t> line_of_part;
    std::vector<std::int64_t> offset_of_part;
    std::map<std::pair<std::size_t, std::size_t>, std::size_t> part_of;
    for (std::size_t e = 0; e < candidates.parts.edges.size(); ++e) {
        const std::size_t from = candidates.parts.edges[e].from, to = candidates.parts.edges[e].to;
        const std::size_t a = contour.nail_of[from], b = contour.nail_of[to];
        if (a == kNoNail || b == kNoNail || a == b) {
            ++plan.left_out;
            continue;
        }
        const placement::GraphEdge edge = {a, b, distance_um(nails[a], nails[b])};
        part_of.insert(std::make_pair(std::make_pair(a, b), parts.edges.size()));
        parts.edges.push_back(edge);
        line_of_part.push_back(candidates.line_of[from]);
        offset_of_part.push_back(candidates.offset_of[from]);
    }

    const RegionGeometry none = RegionGeometry();
    const PatternStrings kept = hatching_strings(parts, rules_of(none, in));
    std::vector<HatchingPart> hatching;
    for (std::size_t k = 0; k < kept.strings.size(); ++k) {
        const PatternString &s = kept.strings[k];
        const std::size_t p = part_of[std::make_pair(s.from, s.to)];
        const HatchingPart part = {line_of_part[p], offset_of_part[p], nails[s.from], nails[s.to], s.length_um};
        hatching.push_back(part);
    }
    plan.left_out += kept.left_out;
    plan.route = hatching_route(in, nails, hatching);
    return plan;
}

// The route of hatching on the nails of a hatching motif layout (research R-05): the outline of the shapes, then the
// zigzag of the parts. Each pair of the nails that are not corner nails is a part, kept when it passes the check of the
// strings. The corner nails take no part, and the outline keeps them.
Plan plan_hatching(const PlanInput &in, const std::vector<placement::Nail> &nails) {
    Plan plan;
    if (in.contour != nullptr)
        return plan_hatching_contour(in, nails);
    if (!in.use_motif || nails.size() < 2)
        return plan;
    const HatchingParts grouped = hatching_parts(in.motif, nails, hatching_members(*in.nails));
    const std::vector<std::size_t> &line_of = grouped.line_of;
    const std::vector<std::int64_t> &offset_of = grouped.offset_of;

    const RegionGeometry none = RegionGeometry();
    const PatternStrings kept = hatching_strings(grouped.parts, rules_of(none, in));
    std::vector<HatchingPart> hatching;
    for (std::size_t k = 0; k < kept.strings.size(); ++k) {
        const PatternString &s = kept.strings[k];
        const HatchingPart part = {line_of[s.from], offset_of[s.from], nails[s.from], nails[s.to], s.length_um};
        hatching.push_back(part);
    }
    plan.left_out = kept.left_out;
    plan.route = hatching_route(in, nails, hatching);
    return plan;
}

// The route of a triangulation layout (research R-09, R-11): the Delaunay triangulation of the nails of each shape, the
// strings that pass the check, then the circuit with the pairing of the request. A contour layout, which has no motif,
// is triangulated on its own nails and the nails the run added (FR-019 b).
Plan plan_triangulation(const PlanInput &in, const std::vector<placement::Nail> &nails) {
    Plan plan;
    const std::vector<std::vector<std::size_t> > members = members_of(nails, *in.shapes);
    placement::Graph mesh;
    mesh.nodes = nails;
    for (std::size_t s = 0; s < members.size(); ++s) {
        if (members[s].size() < 2)
            continue;
        const placement::Graph local =
            triangulation_graph(local_nails(nails, members[s]), region_of((*in.shapes)[s]));
        for (std::size_t e = 0; e < local.edges.size(); ++e) {
            const placement::GraphEdge edge = {members[s][local.edges[e].from], members[s][local.edges[e].to],
                                               local.edges[e].length_um};
            mesh.edges.push_back(edge);
        }
    }
    const RegionGeometry none = RegionGeometry();
    const PatternStrings kept = triangulation_strings(mesh, rules_of(none, in));
    plan.left_out = kept.left_out;
    // A contour run: the candidate strings of the pattern that need a refused candidate are left out (FR-019 b).
    if (in.contour != nullptr) {
        for (std::size_t e = 0; e < in.contour->edges.size(); ++e) {
            if (in.contour->nail_of[in.contour->edges[e].from] == kNoNail ||
                in.contour->nail_of[in.contour->edges[e].to] == kNoNail)
                ++plan.left_out;
        }
    }
    plan.route = graph_route(graph_of(nails, kept.strings), in.pairing, in.start);
    return plan;
}

// The route of the polygonal pattern on a contour layout (FR-019 b). The lattice edges are the candidate strings of
// each shape, between candidate nails. lattice_strings matches each end to a nail of the run by its coordinates, so a
// candidate that was refused has no nail, and the edge that needs it is left out and counted (FR-008). The other edges
// are kept when they lie inside the shape and pass the check of the strings.
Plan plan_polygonal_contour(const PlanInput &in, const std::vector<placement::Nail> &nails) {
    Plan plan;
    const ContourCandidates &contour = *in.contour;
    placement::Graph lattice;
    lattice.nodes = contour.nails;
    std::vector<PatternString> strings;
    for (std::size_t s = 0; s < in.shapes->size(); ++s) {
        lattice.edges.clear();
        for (std::size_t e = 0; e < contour.edges.size(); ++e) {
            if (contour.edge_shape[e] == s)
                lattice.edges.push_back(contour.edges[e]);
        }
        if (lattice.edges.empty())
            continue;
        const PatternStrings kept = lattice_strings(lattice, nails, rules_of(region_of((*in.shapes)[s]), in));
        strings.insert(strings.end(), kept.strings.begin(), kept.strings.end());
        plan.left_out += kept.left_out;
    }
    plan.route = graph_route(graph_of(nails, strings), in.pairing, in.start);
    return plan;
}

// The route of a polygonal layout (research R-07, R-09): the lattice edges are the pairs of nails one cell apart (every
// edge of the squares, the diamonds and the honeycomb is one cell long), and the edges inside the shape that pass the
// check of the strings are the strings.
Plan plan_polygonal(const PlanInput &in, const std::vector<placement::Nail> &nails) {
    Plan plan;
    if (in.contour != nullptr)
        return plan_polygonal_contour(in, nails);
    if (!in.use_motif || nails.size() < 2)
        return plan;
    const std::int64_t cell = in.motif.polygonal.cell_size_um;
    std::vector<LinePosition> by_x;
    for (std::size_t k = 0; k < nails.size(); ++k) {
        const LinePosition p = {static_cast<double>(nails[k].x_um), 0.0, k};
        by_x.push_back(p);
    }
    std::sort(by_x.begin(), by_x.end(), across_less);
    placement::Graph lattice;
    lattice.nodes = nails;
    for (std::size_t a = 0; a < by_x.size(); ++a) {
        for (std::size_t b = a + 1; b < by_x.size(); ++b) {
            if (by_x[b].across - by_x[a].across > static_cast<double>(cell) + kLatticeToleranceUm)
                break;
            const placement::Nail &na = nails[by_x[a].index];
            const placement::Nail &nb = nails[by_x[b].index];
            const double dx = static_cast<double>(na.x_um - nb.x_um), dy = static_cast<double>(na.y_um - nb.y_um);
            if (std::fabs(::hypot(dx, dy) - static_cast<double>(cell)) > kLatticeToleranceUm)
                continue;
            const std::size_t lo = std::min(na.index, nb.index), hi = std::max(na.index, nb.index);
            const placement::GraphEdge edge = {lo, hi, distance_um(na, nb)};
            lattice.edges.push_back(edge);
        }
    }
    std::vector<PatternString> strings;
    const std::vector<std::vector<std::size_t> > members = members_of(nails, *in.shapes);
    for (std::size_t s = 0; s < members.size(); ++s) {
        if (members[s].size() < 2)
            continue;
        const PatternStrings kept = lattice_strings(lattice, nails, rules_of(region_of((*in.shapes)[s]), in));
        strings.insert(strings.end(), kept.strings.begin(), kept.strings.end());
        plan.left_out += kept.left_out;
    }
    plan.route = graph_route(graph_of(nails, strings), in.pairing, in.start);
    return plan;
}

// Ends a chain of the outline walk: a chain of at least 2 nails is kept, then the chain is emptied.
void end_chain(std::vector<placement::Nail> *chain,
               std::vector<std::vector<placement::Nail>> *chains) {
    if (chain->size() >= 2)
        chains->push_back(*chain);
    chain->clear();
}

// Cuts the walk of one outline cycle at its refused nails (`clear` is false for them). The walk
// goes from the first nail of the cycle, through each nail, and back to it. A run of kept nails
// is a chain, so a refused nail ends one. Each string with a refused end is not drawn and is
// counted in `left_out` (FR-008).
void cut_cycle_at_refused(const std::vector<placement::Nail> &cycle, const std::vector<bool> &clear,
                          std::vector<std::vector<placement::Nail>> *chains,
                          std::uint64_t *left_out) {
    const std::size_t n = cycle.size();
    std::vector<placement::Nail> chain;
    for (std::size_t k = 0; k <= n; ++k) {
        const placement::Nail &nail = cycle[k % n];
        if (clear[nail.index])
            chain.push_back(nail);
        else
            end_chain(&chain, chains);
    }
    end_chain(&chain, chains);
    for (std::size_t k = 0; k < n; ++k) {
        if (!clear[cycle[k].index] || !clear[cycle[(k + 1) % n].index])
            ++*left_out;
    }
}

// The route of the Eulerian outline (research R-10): the nails on the outer outline and on each
// hole of each shape are one cycle each, walked once, the cycle of the start nail first and
// entered at the start nail. A nail closer than the minimum distance to the support outline is
// refused (FR-019 b, the owner rule): the walk is cut there, and the strings that end on it are
// left out. The other strings are drawn, and the chains they form are joined as cycles are.
Plan plan_eulerian(const PlanInput &in, const std::vector<placement::Nail> &nails) {
    Plan plan;
    std::vector<std::vector<placement::Nail> > cycles = outline_cycles_of(nails, *in.shapes);
    enter_at_start(cycles, in.start);
    const std::vector<bool> clear =
        placement::nails_clear_of_edge(*in.outline, in.min_distance_um, nails);
    std::vector<std::vector<placement::Nail>> chains;
    for (std::size_t c = 0; c < cycles.size(); ++c) {
        // A cycle with fewer than 3 nails is not a cycle and has no string (outline_route).
        if (cycles[c].size() >= 3)
            cut_cycle_at_refused(cycles[c], clear, &chains, &plan.left_out);
    }
    plan.route = outline_chains_route(chains);
    return plan;
}

// The strings and the route of the fill pattern of a vector run (spec 010). A contour layout, which has no motif, is
// run on its own nails for the Eulerian path. For the other patterns the run has added the nails the pattern needs
// (in.contour, T046), and the nails of the run are the nails of the layout then the added ones. The route of hatching
// draws the outline of the shapes before the fill (hatching_route).
Plan plan_vector_route(const PlanInput &in) {
    const std::vector<placement::Nail> nails = nails_of(*in.nails);
    if (nails.empty() || in.start >= nails.size())
        return Plan();
    switch (in.pattern) {
    case kVectorHatching:
        return plan_hatching(in, nails);
    case kVectorTriangulation:
        return plan_triangulation(in, nails);
    case kVectorPolygonal:
        return plan_polygonal(in, nails);
    case kVectorEulerian:
        return plan_eulerian(in, nails);
    default:
        return Plan();
    }
}

// The winding of one string: the rotation it leaves its nail with, and the one it reaches the other nail with. The pair
// continues the rotation of the previous string when the table admits one, as the greedy states do (research D4), then
// takes the first admitted pair. `admitted` is false when no pair is admitted, which only a joining string may meet.
struct Winding {
    Rotation leave;
    Rotation arrive;
    bool admitted;
};

Winding winding_of(const AdmissibilityTable &table, std::size_t i, std::size_t j, Rotation previous) {
    const Rotation other = previous == kClockwise ? kCounterClockwise : kClockwise;
    const Rotation pairs[4][2] = {{previous, previous}, {previous, other}, {other, other}, {other, previous}};
    for (int k = 0; k < 4; ++k) {
        if (table.admissible(i, pairs[k][0], j, pairs[k][1])) {
            const Winding w = {pairs[k][0], pairs[k][1], true};
            return w;
        }
    }
    const Winding none = {previous, previous, false};
    return none;
}

std::int64_t floor_div(std::int64_t a, std::int64_t b) {
    std::int64_t q = a / b;
    if (a % b != 0 && ((a < 0) != (b < 0)))
        --q;
    return q;
}

// Takes one string layer from each pixel of the shape that the string from a to b crosses (research D4): the pixels
// whose centre lies within half a string diameter e of the segment. The canvas is the one of the run, row by row.
void subtract_string(std::vector<std::int64_t> &residual, const std::vector<bool> &mask, const GreedyCanvas &canvas,
                     std::int64_t e, const Point &a, const Point &b) {
    const std::int64_t width = canvas.width, height = canvas.height, pixel = canvas.pixel_um;
    const std::int64_t ox = canvas.origin_x, oy = canvas.origin_y;
    const std::int64_t x0 = std::max<std::int64_t>(0, floor_div(std::min(a.x, b.x) - e - ox, pixel) - 1);
    const std::int64_t x1 = std::min<std::int64_t>(width - 1, floor_div(std::max(a.x, b.x) + e - ox, pixel) + 1);
    const std::int64_t y0 = std::max<std::int64_t>(0, floor_div(std::min(a.y, b.y) - e - oy, pixel) - 1);
    const std::int64_t y1 = std::min<std::int64_t>(height - 1, floor_div(std::max(a.y, b.y) + e - oy, pixel) + 1);
    const double dx = static_cast<double>(b.x - a.x), dy = static_cast<double>(b.y - a.y);
    const double len = ::hypot(dx, dy);
    for (std::int64_t iy = y0; iy <= y1; ++iy) {
        const std::int64_t cy = 2 * oy + (2 * iy + 1) * pixel; // doubled micrometres, as covers_pixel reads them
        const double yc = static_cast<double>(cy) / 2.0;
        std::int64_t xa = x0, xb = x1;
        if (dy == 0.0) {
            if (std::fabs(yc - static_cast<double>(a.y)) > static_cast<double>(e))
                continue;
        } else {
            // The centres within e / 2 of the line of the segment lie in this band of the row, widened by a pixel.
            const double xl = static_cast<double>(a.x) + (yc - static_cast<double>(a.y)) * dx / dy;
            const double half = (static_cast<double>(e) / 2.0) * len / std::fabs(dy) + static_cast<double>(pixel);
            const double lo = std::floor((xl - half - static_cast<double>(ox)) / static_cast<double>(pixel)) - 1.0;
            const double hi = std::ceil((xl + half - static_cast<double>(ox)) / static_cast<double>(pixel)) + 1.0;
            xa = static_cast<std::int64_t>(std::max(static_cast<double>(x0), lo));
            xb = static_cast<std::int64_t>(std::min(static_cast<double>(x1), hi));
        }
        for (std::int64_t ix = xa; ix <= xb; ++ix) {
            const std::size_t idx = static_cast<std::size_t>(iy * width + ix);
            if (!mask[idx])
                continue;
            const std::int64_t cx = 2 * ox + (2 * ix + 1) * pixel;
            if (detail::covers_pixel(cx, cy, 2 * a.x, 2 * a.y, 2 * b.x, 2 * b.y, e))
                residual[idx] -= kLayerUnits;
        }
    }
}

} // namespace

struct Job::Impl {
    std::uint32_t frame_id;
    std::uint32_t layout_id;
    std::uint32_t image_id;
    std::uint32_t spool_id;
    Weaving weaving;                           // how the spools are woven (the strategy of the request)
    std::vector<std::uint32_t> spool_ids;      // the spools of the request, in request order
    std::vector<std::int64_t> spool_length_um; // the string drawn on each spool, micrometres, in request order
    std::uint64_t line_count;
    std::uint32_t level;
    std::uint32_t canvas_w;
    std::uint32_t canvas_h;
    std::vector<std::uint32_t> nail_ids; // identifier of each nail index
    std::unique_ptr<AdmissibilityTable> table;
    RegionGeometry region; // the frame outline and exclusions, micrometres (research D6)
    Grid grid;             // the canvas grid of the run
    GreedyInput input;                     // canvas, table, nails and string of the run, moved into search at the first run
    std::unique_ptr<LineSearch> search;    // the run, kept between the advance calls (research D8)
    JobSource source;
    JobVector vector_input;               // the layout motif and the pairing (spec 010), set at creation
    std::uint32_t phase;
    std::uint32_t stop_reason;
    std::uint64_t lines;
    double length_um;
    double error_percent;
    std::vector<JobStep> steps;
    std::string string_snapshot;      // the String snapshot, empty without a String
    gpu::GpuRuntime *runtime;         // the GPU runtime of the job, null when it has none. The GPU search keeps it
    gpu::AdapterKind adapter_kind;    // the adapter of the GPU search (the request's gpu_adapter)
    gpu::ClockSeam clock;             // times the advance calls
    JobEngine engine;                 // the engine information. Its elapsed_ms and batches grow through advance
    const gpu::GpuSearch *gpu_search; // the search when the engine used is the GPU (owned by search), else null

    // The vector run (spec 010). vector_mode is true for a request with "mode":"vector". The run keeps the target
    // layers of each canvas pixel and what is left of them after the strings drawn, the mask of the pixels of the
    // shape, the route of the pattern and the strings drawn so far.
    bool vector_mode = false;
    VectorPattern v_pattern = kVectorNone;
    placement::Motif v_motif;               // the motif of the request's pattern object
    std::vector<VectorShape> v_shapes;      // the solid shapes of the image
    std::vector<std::int64_t> v_target;     // the target layers of each canvas pixel, Q8
    std::vector<std::int64_t> v_residual;   // what is left of them after the strings drawn
    std::vector<bool> v_mask;               // the pixels of the shape
    std::int64_t v_min_distance_um = 0;     // the layout minimum distance
    std::vector<placement::Point> v_outline; // support outline in mm, the nails' edge
    bool v_planned = false;                 // the route is computed
    std::vector<RouteString> v_route;       // the strings of the pattern in drawing order
    std::size_t v_next = 0;                 // the next string of the route
    std::uint64_t v_left_out = 0;           // pattern strings left out for a missing end nail (FR-008)
    std::vector<VectorStep> v_steps;        // the strings drawn so far
    Rotation v_rotation = kClockwise;       // the rotation the string reached its last nail with
    std::int64_t v_length_um = 0;           // the length of the strings drawn, micrometres
    bool v_contour_run = false;             // a contour layout run, which adds the nails the pattern needs (FR-019 b)
    ContourCandidates v_contour;            // its candidates and the nails it added, empty unless v_contour_run

    // Sets the admissibility table and the run input from the nails of the run (research D6, D7).
    // `centres` are the layout nails, for the canvas mask. `nails` also holds the nails a contour
    // run adds.
    void set_run_nails(const std::vector<NailGeometry> &nails, const std::vector<Point> &centres,
                       std::size_t start);

    // The anchored fill of a String (spec 014, research R1). Set at creation. The placement step,
    // the first part of the run, reads the parameters and the geometry, then sets the nails and the
    // table.
    bool anchored = false;
    bool placed = false;    // the placement step has placed its nails
    std::string image_name; // the name of the image, for the refusal of the placement step
    placement::Params placement_params;
    placement::Geometry placement_geometry;
    bool anchored_motif = false; // the fill is the motif run (motif_nails_of), not placement::place
    placement::MotifRequest motif_request; // the motif request of an anchored motif fill
    std::vector<JobNail> placed_nails; // the nails the placement step placed, in id order
    std::size_t layout_nail_count = 0; // the nails of the layout of a fixed String
    std::string failure;               // the refusal of the job: placement ("string: ") or budget ("memory: ")

    // The memory of the run: charged with the canvas at creation, then with the admissibility table and the search
    // tables and heaps as the run builds them. grid_charged tells whether the table has been charged.
    MemoryBudget budget{0};
    bool grid_charged = false;

    // The placement step of an anchored String (research R1, R2): places the nails with the cap
    // max_nails and reports (placed, max_nails) to cb, then sets the nails and the table of the
    // run. It returns 0. It returns LOOMORA_ERR_CANCELLED when cb stops it (phase 3, no nail), and
    // LOOMORA_ERR_INVALID_ITEM with `failure` when fewer than 2 nails are placed (phase 3).
    std::int32_t place_anchored(JobCallback cb, void *user);

    Impl()
        : frame_id(0), layout_id(0), image_id(0), spool_id(0), weaving(kWeaveSequential), line_count(0), level(0),
          canvas_w(0), canvas_h(0),
          phase(kJobPrepare), stop_reason(0), lines(0), length_um(0.0), error_percent(100.0),
          runtime(nullptr), adapter_kind(gpu::AdapterKind::kHardware), clock(clock_for(nullptr)),
          gpu_search(nullptr) {
        input.admissibility = nullptr;
        input.string_diameter = 0;
        input.transparency = 0.0;
        input.start_nail = 0;
        input.max_length = 0;
        input.error_threshold_percent = 0.0;
        source.spool_diameter_mm = 0.0;
        source.min_distance_mm = 0.0;
        source.string_diameter_mm = 0.0;
        engine.requested = kEngineAuto;
        engine.used = kEngineUsedCpu;
        engine.adapter_kind = kGpuAdapterHardware;
        engine.elapsed_ms = 0;
        engine.batches = 0;
    }
};

void Job::Impl::set_run_nails(const std::vector<NailGeometry> &nails,
                              const std::vector<Point> &centres, std::size_t start) {
    // The frame mask of the canvas. A vector run reads v_mask instead.
    if (!vector_mode) {
        const std::vector<bool> inside =
            region_mask(allowed_region(region.outline, region.exclusions), grid);
        const std::vector<bool> outline = outline_mask(centres, input.string_diameter, grid);
        input.canvas.mask.resize(inside.size());
        for (std::size_t p = 0; p < inside.size(); ++p)
            input.canvas.mask[p] = (inside[p] && outline[p]) ? 1 : 0;
    }
    AdmissibilityInput admissibility;
    admissibility.region = region;
    admissibility.nails = nails;
    admissibility.string_diameter = input.string_diameter;
    admissibility.min_step = v_min_distance_um;
    table.reset(new AdmissibilityTable(admissibility));

    input.nails = nails;
    input.admissibility = table.get();
    input.start_nail = start;
}

std::int32_t Job::Impl::place_anchored(JobCallback cb, void *user) {
    // 53-bit doubles on 32-bit x86 without SSE2, as the layout run.
    placement::FpPrecisionGuard guard;
    std::vector<AnchoredNail> found_nails;
    double nail_diameter_mm = placement_params.nail_diameter_mm;
    if (anchored_motif) {
        placement::Refusal refusal;
        if (!motif_nails_of(motif_request, placement_geometry, found_nails, refusal)) {
            failure = "string: image " + image_name + ": " + refusal.reason;
            phase = kJobStopped;
            stop_reason = 0;
            return LOOMORA_ERR_INVALID_ITEM;
        }
        nail_diameter_mm = motif_request.nail_diameter_mm;
        // shortcut: the motif run reports once, after its nails are placed, and not during the run.
        // Report per step when a motif of many nails must stop early.
        if (cb != nullptr && cb(user, found_nails.size(), motif_request.max_nails) != 0) {
            phase = kJobStopped;
            stop_reason = 5;
            return LOOMORA_ERR_CANCELLED;
        }
    } else {
        const placement::Result result =
            placement::place(placement_params, placement_geometry, cb, user);
        if (result.cancelled) {
            phase = kJobStopped;
            stop_reason = 5;
            return LOOMORA_ERR_CANCELLED;
        }
        for (std::size_t i = 0; i < result.nails.size(); ++i) {
            const AnchoredNail nail = {result.nails[i], false};
            found_nails.push_back(nail);
        }
    }
    if (found_nails.size() < 2) {
        failure = "string: image " + image_name + ": " + json::dec(found_nails.size()) +
                  " anchored nails placed, at least 2 are needed";
        phase = kJobStopped;
        stop_reason = 0;
        return LOOMORA_ERR_INVALID_ITEM;
    }

    const std::int64_t radius_um = mm_to_um(nail_diameter_mm / 2.0);
    std::vector<NailGeometry> nails;
    std::vector<Point> centres;
    nails.reserve(found_nails.size());
    centres.reserve(found_nails.size());
    for (std::size_t i = 0; i < found_nails.size(); ++i) {
        const placement::PlacedNail &found = found_nails[i].placed;
        JobNail nail;
        nail.id = static_cast<std::uint32_t>(i);
        nail.x_mm = static_cast<double>(found.x_um) / 1000.0;
        nail.y_mm = static_cast<double>(found.y_um) / 1000.0;
        nail.diameter_mm = nail_diameter_mm;
        nail.kind = static_cast<placement::NailKind>(found.kind);
        nail.corner = found_nails[i].corner;
        placed_nails.push_back(nail);

        NailGeometry n;
        n.centre.x = found.x_um;
        n.centre.y = found.y_um;
        n.radius = radius_um;
        n.corner = found_nails[i].corner;
        nails.push_back(n);
        centres.push_back(n.centre);
        nail_ids.push_back(nail.id);
    }
    set_run_nails(nails, centres, 0);
    placed = true;
    return 0;
}

Job::Job() : impl_(new Impl()) {}

Job::~Job() {}

std::int32_t Job::create(const format::ProjectReader &project, const char *json, std::size_t len,
                         const std::uint8_t *target, std::uint32_t tw, std::uint32_t th,
                         std::uint64_t available_bytes, std::unique_ptr<Job> *out, char *msg, std::size_t cap,
                         gpu::GpuRuntime *runtime) {
    if (out == nullptr)
        return LOOMORA_ERR_INVALID;
    out->reset();
    try {
        std::unique_ptr<Job> job(new Job());
        Impl &s = *job->impl_;
        s.budget = MemoryBudget(available_bytes);
        Request rq;
        const std::int32_t parsed = parse_request(json, len, &rq, msg, cap);
        if (parsed != 0)
            return parsed;
        s.spool_id = rq.spool;
        s.weaving = rq.strategy == kInterleaved ? kWeaveInterleaved : kWeaveSequential;
        s.spool_ids = rq.spools;
        s.spool_length_um.assign(rq.spools.size(), 0);
        s.line_count = rq.line_count;
        const std::int32_t paired = pairing_of_request(json, len, &s.vector_input.pairing, msg, cap);
        if (paired != 0)
            return paired;
        s.vector_mode = vector_request_of(json, len, &s.v_pattern, &s.v_motif);

        // The target raster (research D11), then the rules of the request that need the project (check.hpp), shared
        // with loomora_path_validate.
        if (target == nullptr || tw == 0 || th == 0)
            return refuse(msg, cap, "target", "no image");
        Checked checked;
        const std::int32_t checked_rc = check_project(project, rq, &checked, msg, cap);
        if (checked_rc != 0)
            return checked_rc;
        // The ids of the job: the request's, or the String's (research D8).
        s.frame_id = checked.frame;
        s.layout_id = checked.layout;
        s.image_id = checked.image;
        const format::FrameRecord *frame = project.frame(checked.frame);
        const format::SpoolRecord *spool = project.spool(rq.spool);
        // The motif of the layout, if it holds one, travels with the job to the run (spec 010, motif-layout.md).
        const format::LayoutRecord *layout_record = project.layout(checked.layout);
        if (layout_record != nullptr && layout_record->layout.has_motif) {
            s.vector_input.has_motif = true;
            s.vector_input.motif = layout_record->layout.motif;
        }
        const format::model::NailTable &nails_table = checked.nails;
        const std::size_t start = checked.start;

        // compute.json: the minimum step of the layout and the image adjustments.
        const double min_distance_mm = checked.min_distance_mm;
        // The adjustments of the image (research D5), and its anchored rules when the String has
        // anchored nails.
        const json::Value *image_entry = entry_of(checked.compute, "images", checked.image);
        const json::Value *adj =
            image_entry != nullptr ? member(*image_entry, "adjustments") : nullptr;
        Adjustments adjustments = adjustments_of(adj);
        adjustments.solid = image_type_is_solid(image_entry);
        const json::Value *rules = checked.anchored ? &checked.anchored_rules : nullptr;
        // The string diameter is the spool's (research D15), checked by check_project (at least 1 micrometre). Every
        // step of the job uses it, so the nail spacing, the admissibility and the canvas use it.
        // shortcut: all spools use the first spool's diameter and opacity, per-spool values needed when spools differ
        const double diameter_mm = spool->spool.diameter_mm;
        const std::int64_t e_um = mm_to_um(diameter_mm);
        // The opacity of one layer, the spool's: the same value for the layer counts of the target and for the greedy's
        // transmittance error (clamped to [0.001, 0.999] by the layer model, canvas.hpp).
        const double opacity = spool->spool.opacity;
        // The string budget of each spool, in request order: max_length_m, or the available length of the spool when
        // that is less.
        std::vector<std::int64_t> budgets;
        for (std::size_t k = 0; k < rq.spools.size(); ++k) {
            const format::SpoolRecord *listed = project.spool(rq.spools[k]);
            double max_length_mm = rq.max_length_m * 1000.0;
            if (listed->spool.has_available_length && listed->spool.available_length_mm < max_length_mm)
                max_length_mm = listed->spool.available_length_mm;
            budgets.push_back(mm_to_um(max_length_mm));
        }

        // The canvas at the level used (research D2, D9) and its mask: the frame, within the nail outline.
        const std::int64_t width_um = mm_to_um(frame->frame.width_mm);
        const std::int64_t height_um = mm_to_um(frame->frame.height_mm);
        // The nails the run is sized for: the layout nails, or the most an anchored String places,
        // which is its cap or the bound of the frame at the minimum distance, whichever is smaller
        // (Job::placeable_nails).
        std::size_t nail_budget = nails_table.size();
        if (rules != nullptr) {
            const std::uint64_t max_nails =
                static_cast<std::uint64_t>(number_of(*rules, "max_nails", 0.0));
            nail_budget = static_cast<std::size_t>(
                placeable_nails(max_nails, width_um, height_um, min_distance_mm));
        }
        std::uint32_t level = 0;
        CanvasSize size;
        if (!choose_level(rq.resolution, width_um, height_um, e_um, available_bytes, &level, &size))
            return LOOMORA_ERR_NO_MEMORY;
        // The canvas is the part of the memory known now: the run charges the rest as it goes.
        if (!s.budget.charge(fixed_bytes(size.nx, size.ny)))
            return LOOMORA_ERR_NO_MEMORY;

        // The engine used (research D8, D10). The canvas size is known, so a refused gpu request returns before the
        // mask, the canvas and the admissibility table are built. The level above is the same for both engines.
        const std::uint64_t layers = static_cast<std::uint64_t>(max_layers_q8(opacity)) + 1;
        gpu::JobSize engine_size;
        engine_size.width = size.nx;
        engine_size.height = size.ny;
        engine_size.nails = nail_budget;
        engine_size.lines = rq.line_count;
        engine_size.layers = layers;
        const gpu::AdapterKind kind =
            rq.gpu_adapter == kGpuAdapterSoftware ? gpu::AdapterKind::kSoftware : gpu::AdapterKind::kHardware;
        const gpu::CapabilityReport report = report_of(rq.engine, kind, runtime);
        gpu::EngineQuery query;
        query.requested = rq.engine;
        query.report = report;
        query.size = engine_size;
        query.auto_min_nails = 0; // Auto takes the GPU whenever the report is usable and the job fits (research D8)
        const gpu::EngineChoice choice = gpu::choose_engine(query);
        if (choice.refusal != gpu::Refusal::kNone)
            return refuse_engine(msg, cap, choice);

        const std::int64_t origin_x = -(width_um / 2);
        const std::int64_t origin_y = -(height_um / 2);

        RegionGeometry &region = s.region;
        region.outline = polygon_um(frame->frame.outline);
        for (std::size_t i = 0; i < frame->frame.exclusions.size(); ++i)
            region.exclusions.push_back(polygon_um(frame->frame.exclusions[i]));
        Grid &grid = s.grid;
        grid.left_um = origin_x;
        grid.top_um = origin_y;
        grid.pixel_um = size.pixel_um;
        grid.nx = size.nx;
        grid.ny = size.ny;

        GreedyCanvas &canvas = s.input.canvas;
        canvas.width = size.nx;
        canvas.height = size.ny;
        canvas.pixel_um = size.pixel_um;
        canvas.origin_x = origin_x;
        canvas.origin_y = origin_y;
        const ImageWindow window = frame_window(tw, th, width_um, height_um);
        std::vector<std::uint8_t> alpha;
        const std::vector<std::uint8_t> luma =
            luma_of_target(target, tw, th, window, adjustments, alpha);
        if (rq.spools.size() > 1) {
            // Several spools: the search separates the colours, with one residual per channel, so the luma layers
            // stay unused by the run (colour separation).
            std::uint8_t background[3];
            background_rgb_of(frame->frame.background, background);
            target_absorbance_planes(adjusted_target(target, tw, th, adjustments), tw, window, background,
                                     adjustments.solid, size.nx, size.ny, canvas.target_absorbance);
        } else {
            canvas.residual = layers_of_luma(luma, window, adjustments.solid, size.nx, size.ny, opacity);
        }
        if (s.vector_mode) {
            // The solid shapes of the image and their pixels on the canvas. The residual error of the run counts
            // these pixels only (FR-011), and a string takes its layers from them only.
            s.v_shapes = trace_shapes(luma, window.w, window.h, width_um, height_um, origin_x, origin_y);
            // `no_solid_shape`: the image holds no solid shape for the run (data-model.md section 3).
            if (s.v_shapes.empty())
                return refuse_vector(placement::RefusalCode::kNoSolidShape, "no solid shape lies in the layout", msg,
                                     cap);
            Region shape_region;
            for (std::size_t k = 0; k < s.v_shapes.size(); ++k) {
                shape_region.push_back(s.v_shapes[k].outer);
                for (std::size_t h = 0; h < s.v_shapes[k].holes.size(); ++h)
                    shape_region.push_back(s.v_shapes[k].holes[h]);
            }
            s.v_mask = region_mask(shape_region, grid);
            s.v_target = canvas.residual;
            s.v_residual = std::move(canvas.residual);
        }

        s.input.string_diameter = e_um;
        s.input.transparency = opacity;
        s.input.max_length = budgets[0];
        s.input.spool_max_length = budgets;
        if (rq.spools.size() > 1) {
            // The inks of the spools in request order. shortcut: all spools use the first spool's opacity, as they
            // use its diameter, per-spool opacities needed when spools differ.
            for (std::size_t k = 0; k < rq.spools.size(); ++k)
                s.input.inks.push_back(ink_of_spool(project.spool(rq.spools[k])->spool.color, opacity));
        }
        s.input.error_threshold_percent = rq.error_threshold_pct;
        s.v_min_distance_um = mm_to_um(min_distance_mm);
        s.v_outline = points_mm_of(frame->frame.outline);
        if (rules != nullptr) {
            // The nails are placed by the first advance call (research R1), which then sets the
            // table.
            s.anchored = true;
            s.image_name = project.image(checked.image)->image.name;
            s.placement_geometry =
                placement_geometry_of(frame->frame, placement_raster_of(luma, alpha, window));
            if (is_motif_placement(*rules)) {
                s.anchored_motif = true;
                s.motif_request = motif_request_of(*rules, adjustments.solid, diameter_mm);
                // The motif of the set feeds the vector run (spec 010). A motif that does not parse
                // keeps has_motif false: the placement step reads the same text and refuses it.
                placement::Refusal motif_refusal;
                if (placement::parse_motif(s.motif_request.motif_json, s.vector_input.motif,
                                           motif_refusal))
                    s.vector_input.has_motif = true;
            } else {
                s.placement_params =
                    placement_params_of(*rules, checked.frame, checked.image, adjustments.solid);
            }
        } else {
            s.layout_nail_count = nails_table.size();
            // The nails of the layout in micrometres (research D6, D7).
            std::vector<NailGeometry> nails;
            std::vector<Point> centres;
            nails.reserve(nails_table.size());
            centres.reserve(nails_table.size());
            s.nail_ids.reserve(nails_table.size());
            for (std::size_t i = 0; i < nails_table.size(); ++i) {
                NailGeometry n;
                n.centre.x = mm_to_um(nails_table.x[i]);
                n.centre.y = mm_to_um(nails_table.y[i]);
                n.radius = mm_to_um(nails_table.diameter[i] / 2.0);
                n.corner = nails_table.corner[i] != 0;
                nails.push_back(n);
                centres.push_back(n.centre);
                s.nail_ids.push_back(nails_table.id[i]);
            }
            // `no_nail_in_shape`: no nail of the job lies in a shape of the image (data-model.md
            // section 3), checked before the nails of a contour run are placed, so that a run with
            // nothing to join is refused at once.
            if (s.vector_mode) {
                bool any_in_shape = false;
                for (std::size_t i = 0; i < nails.size() && !any_in_shape; ++i)
                    any_in_shape =
                        shape_holding(s.v_shapes, static_cast<double>(nails[i].centre.x),
                                      static_cast<double>(nails[i].centre.y)) < s.v_shapes.size();
                if (!any_in_shape)
                    return refuse_vector(placement::RefusalCode::kNoNailInShape,
                                         placement::kNoNailInShapeReason, msg, cap);
            }
            // A contour layout run (FR-019 b, research O-5 option A): the run places the nails of
            // the pattern on the shapes of the image with the parameters of the request, keeps
            // every layout nail and adds the candidates that lie at least the minimum distance from
            // every nail of the job and from the support edge. The added nails follow the nails of
            // the job in the nail list of the run, so the admissibility table covers them, and they
            // have no nail identifier:
            // the layout is never written. They take the largest nail diameter of the layout.
            s.v_contour_run =
                s.vector_mode && is_contour_run(s.v_pattern, s.vector_input.has_motif);
            if (s.v_contour_run) {
                s.v_contour = place_contour_candidates(s.v_shapes, s.v_motif, s.v_outline,
                                                       mm_to_um(min_distance_mm), nails);
                // V4 `no_string_fits`: the pattern has no string in the shapes of the image.
                placement::Refusal fits;
                if (!check_contour_fits(s.v_pattern, s.v_contour, fits))
                    return refuse_vector(fits, msg, cap);
                // V3 `nail_cap_exceeded` at the run: the nails of the job plus the added nails
                // against the Maximum number of nails of the layout (compute.json,
                // layouts.<id>.max_nails, 0 or absent for no cap).
                const json::Value *layout_entry =
                    entry_of(checked.compute, "layouts", checked.layout);
                const json::Value *cap_value =
                    layout_entry != nullptr ? member(*layout_entry, "max_nails") : nullptr;
                const std::size_t nail_cap = cap_value != nullptr && cap_value->IsUint()
                                                 ? static_cast<std::size_t>(cap_value->GetUint())
                                                 : 0;
                placement::Refusal over;
                if (nail_cap != 0 && !placement::check_run_nail_cap(
                                         nails.size() + s.v_contour.added.size(), nail_cap, over))
                    return refuse_vector(over, msg, cap);
                double largest_mm = 0.0;
                for (std::size_t i = 0; i < nails_table.size(); ++i)
                    largest_mm = std::max(largest_mm, nails_table.diameter[i]);
                for (std::size_t k = 0; k < s.v_contour.added.size(); ++k) {
                    NailGeometry n;
                    n.centre.x = s.v_contour.added[k].x_um;
                    n.centre.y = s.v_contour.added[k].y_um;
                    n.radius = mm_to_um(largest_mm / 2.0);
                    n.corner = false;
                    nails.push_back(n);
                }
            }
            s.set_run_nails(nails, centres, start);
        }

        s.level = level;
        s.canvas_w = static_cast<std::uint32_t>(size.nx);
        s.canvas_h = static_cast<std::uint32_t>(size.ny);
        s.source.spool_color = spool->spool.color;
        for (std::size_t k = 0; k < rq.spools.size(); ++k)
            s.source.spool_colors.push_back(project.spool(rq.spools[k])->spool.color);
        s.source.spool_diameter_mm = spool->spool.diameter_mm;
        s.source.min_distance_mm = min_distance_mm;
        s.source.string_diameter_mm = diameter_mm;
        s.engine.requested = rq.engine;
        s.engine.used = choice.used;
        s.engine.adapter = choice.used == kEngineUsedGpu ? report.adapter : std::string();
        s.engine.adapter_kind = rq.gpu_adapter;
        s.engine.reason = choice.reason;
        s.runtime = runtime;
        s.adapter_kind = kind;
        s.clock = clock_for(runtime);

        if (checked.has_string)
            s.string_snapshot = string_snapshot_of(checked);
        *out = std::move(job);
        return 0;
    } catch (const format::FormatError &e) {
        set_message(msg, cap, e.what());
        return e.code();
    } catch (const std::bad_alloc &) {
        return LOOMORA_ERR_NO_MEMORY;
    } catch (...) {
        return LOOMORA_ERR_INTERNAL;
    }
}

std::int32_t Job::advance(std::uint32_t max_lines, JobCallback cb, void *user) {
    Impl &s = *impl_;
    if (max_lines == 0 || s.phase == kJobFinished || s.phase == kJobStopped)
        return 0;
    try {
        const ElapsedTimer timer(s.clock, &s.engine.elapsed_ms);
        // The placement step of an anchored String (research R1): the table and the run are built
        // on its nails.
        if (s.anchored && !s.placed) {
            const std::int32_t placement_rc = s.place_anchored(cb, user);
            if (placement_rc != 0)
                return placement_rc;
        }
        // Prepare (research D6): one bounded chunk of the admissibility table per call. The lines wait until the table
        // is complete. After each chunk cb is called with 0 lines drawn, so that a stop is seen within one chunk
        // (FR-007); a non-zero return stops the job with the same transition as the run.
        if (!s.table->complete()) {
            if (!s.grid_charged) {
                s.grid_charged = true;
                if (!s.budget.charge(s.input.nails.size() * kGridBytesPerNail))
                    throw MemoryBudgetExceeded("the admissibility table of " + json::dec(s.input.nails.size()) +
                                               " nails");
            }
            s.table->build_step(kChunkNails);
            if (cb != nullptr && cb(user, 0, s.line_count) != 0) {
                s.phase = kJobStopped;
                s.stop_reason = 5;
                return LOOMORA_ERR_CANCELLED;
            }
            if (!s.table->complete()) {
                s.phase = kJobPrepare;
                return 0;
            }
        }
        if (s.vector_mode)
            return run_vector(max_lines, cb, user);
        if (!s.search)
            start_search();
        s.phase = kJobRun;

        // Run: only the lines this call needs are drawn, the search keeps the state of the previous calls.
        const std::uint64_t target = std::min(s.line_count, s.lines + static_cast<std::uint64_t>(max_lines));
        Forward forward;
        forward.cb = cb;
        forward.user = user;
        forward.reported = s.lines;
        forward.total = s.line_count;
        forward.cancelled = false;
        const StopReason stop = s.search->run(static_cast<std::size_t>(target), &forward_line, &forward);
#if LOOMORA_HAS_GPU_ENGINE
        if (s.gpu_search != nullptr)
            s.engine.batches = s.gpu_search->batches();
#endif

        s.lines = s.search->lines();
        s.length_um = s.search->length_um();
        s.error_percent = s.search->error_percent();
        // The records of the lines drawn by this call (the start record is written with the first line, so the
        // records of a job with no line are none).
        if (s.lines > 0) {
            const std::vector<GreedyStep> &records = s.search->steps();
            for (std::size_t i = s.steps.size(); i < records.size(); ++i) {
                JobStep st;
                st.nail = s.nail_ids[records[i].nail];
                st.spool_index = static_cast<std::uint32_t>(records[i].spool);
                st.rotation = static_cast<std::uint8_t>(records[i].winding);
                st.type = records[i].kind == kStepStart ? 1 : 0;
                st.level = 0;
                st.kind = 0;
                s.steps.push_back(st);
                s.spool_length_um[records[i].spool] += records[i].length_um;
            }
        }

        // One spool: its length is the length of the run, since the GPU search gives no step lengths.
        if (s.spool_length_um.size() == 1)
            s.spool_length_um[0] = static_cast<std::int64_t>(s.length_um);
        if (forward.cancelled || stop == kStopUser) {
            s.phase = kJobStopped;
            s.stop_reason = 5;
            return LOOMORA_ERR_CANCELLED;
        }
        if (stop == kStopLineLimit && target < s.line_count) {
            s.phase = kJobRun; // the budget of this call is used up, the computation goes on
            s.stop_reason = 0;
        } else {
            s.phase = kJobFinished;
            s.stop_reason = static_cast<std::uint32_t>(stop);
        }
        return 0;
    } catch (const MemoryBudgetExceeded &e) {
        // A step of the run does not fit the budget. The job stops as a placement refusal does, with no further line.
        // The lines and steps of the earlier calls stay, and this call records none.
        s.failure = "memory: " + e.step() + " does not fit the budget of " + json::dec(s.budget.limit()) +
                    " bytes, " + json::dec(s.budget.charged()) + " bytes are charged";
        s.phase = kJobStopped;
        s.stop_reason = 0;
        return LOOMORA_ERR_NO_MEMORY;
    } catch (const std::bad_alloc &) {
        // The search or the table may be partly updated: the job stops at the progress and the steps of the last
        // complete call, and computes no further line.
        s.phase = kJobStopped;
        return LOOMORA_ERR_NO_MEMORY;
    } catch (...) {
        s.phase = kJobStopped;
        return LOOMORA_ERR_INTERNAL;
    }
}

void Job::plan_vector() {
    Impl &s = *impl_;
    PlanInput in;
    in.pattern = s.v_pattern;
    // The layout holds the motif of this pattern: the nails are those of its placement, and the motif has its
    // parameters.
    placement::MotifPattern wanted = placement::MotifPattern::kHatching;
    in.use_motif = s.vector_input.has_motif && motif_pattern_of(s.v_pattern, &wanted) &&
                   s.vector_input.motif.pattern == wanted;
    in.motif = in.use_motif ? s.vector_input.motif : s.v_motif;
    in.pairing = s.vector_input.pairing;
    in.start = s.input.start_nail;
    in.min_distance_um = s.v_min_distance_um;
    in.outline = &s.v_outline;
    in.table = s.table.get();
    in.nails = &s.input.nails;
    in.shapes = &s.v_shapes;
    in.contour = s.v_contour_run ? &s.v_contour : nullptr;
    const Plan plan = plan_vector_route(in);
    s.v_route = plan.route.strings;
    s.v_left_out = plan.left_out;
    s.v_next = 0;
    s.v_steps.reserve(s.v_route.size());
    s.steps.reserve(s.v_route.size());
    s.error_percent = vector_residual_percent(s.v_target, s.v_residual, s.v_mask, s.input.transparency);
    s.v_planned = true;
}

std::int32_t Job::run_vector(std::uint32_t max_lines, JobCallback cb, void *user) {
    Impl &s = *impl_;
    s.phase = kJobRun;
    if (!s.v_planned)
        plan_vector();

    std::uint32_t stop = kStopNone;
    bool cancelled = false;
    if (s.v_route.empty())
        stop = kStopPatternComplete; // no string at all: the pattern is complete before the first one
    std::uint32_t drawn = 0;
    while (stop == kStopNone && drawn < max_lines) {
        // One string: its winding, its layers taken from the canvas, its step (data-model.md E-6).
        const RouteString &rs = s.v_route[s.v_next++];
        const Winding w = winding_of(*s.table, rs.from, rs.to, s.v_rotation);
        Point from = s.input.nails[rs.from].centre;
        Point to = s.input.nails[rs.to].centre;
        detail::Candidate geometry;
        if (w.admitted && detail::candidate_geometry(s.input, rs.from, w.leave, rs.to, w.arrive, geometry)) {
            from = geometry.leave;
            to = geometry.arrive;
        }
        subtract_string(s.v_residual, s.v_mask, s.input.canvas, s.input.string_diameter, from, to);
        s.v_rotation = w.arrive;

        VectorStep step;
        step.from = rs.from;
        step.to = rs.to;
        step.kind = rs.kind == StringKind::kPattern ? 0 : (rs.kind == StringKind::kDuplicated ? 1 : 2);
        step.winding = static_cast<std::uint8_t>(w.arrive);
        s.v_steps.push_back(step);
        JobStep record;
        record.nail = rs.to < s.nail_ids.size() ? s.nail_ids[rs.to] : static_cast<std::uint32_t>(rs.to);
        record.spool_index = 0;
        record.rotation = step.winding;
        record.type = 0;
        record.level = 0;
        record.kind = step.kind;
        s.steps.push_back(record);
        s.v_length_um += rs.length_um;
        s.lines = s.v_steps.size();
        s.length_um = static_cast<double>(s.v_length_um);
        s.spool_length_um[0] = s.v_length_um;
        ++drawn;

        // The checks after each string, in the order of research R-12. 1: user stop (5), the callback that reports the
        // strings drawn and the line limit, as in the photographic run.
        if (cb != nullptr && cb(user, s.lines, s.line_count) != 0) {
            cancelled = true;
            break;
        }
        // 2: pattern complete (6), no pattern string and no joining string is left.
        if (s.v_next >= s.v_route.size()) {
            stop = kStopPatternComplete;
            break;
        }
        // 3: error threshold (3). The error is only computed here when the request has a threshold.
        if (s.input.error_threshold_percent > 0.0) {
            s.error_percent = vector_residual_percent(s.v_target, s.v_residual, s.v_mask, s.input.transparency);
            if (s.error_percent < s.input.error_threshold_percent) {
                stop = kStopErrorThreshold;
                break;
            }
        }
        // 4: line limit (1). 5: length limit (2), at the first string that reaches it.
        if (s.lines >= s.line_count) {
            stop = kStopLineLimit;
            break;
        }
        if (s.v_length_um >= s.input.max_length) {
            stop = kStopLengthLimit;
            break;
        }
    }
    s.error_percent = vector_residual_percent(s.v_target, s.v_residual, s.v_mask, s.input.transparency);

    if (cancelled) {
        s.phase = kJobStopped;
        s.stop_reason = kStopUser;
        return LOOMORA_ERR_CANCELLED;
    }
    if (stop != kStopNone) {
        s.phase = kJobFinished;
        s.stop_reason = stop;
    } else {
        s.phase = kJobRun; // the budget of this call is used up, the run goes on
        s.stop_reason = 0;
    }
    return 0;
}

JobProgress Job::progress() const {
    const Impl &s = *impl_;
    JobProgress p;
    p.phase = s.phase;
    p.stop_reason = s.stop_reason;
    p.lines = s.lines;
    p.length_mm = s.length_um / 1000.0;
    p.error_percent = s.error_percent;
    p.level = s.level;
    p.canvas_w = s.canvas_w;
    p.canvas_h = s.canvas_h;
    return p;
}

std::size_t Job::nail_count() const {
    const Impl &s = *impl_;
    return s.anchored ? s.placed_nails.size() : s.layout_nail_count;
}

const std::vector<JobNail> &Job::placed_nails() const { return impl_->placed_nails; }

const std::string &Job::placement_failure() const { return impl_->failure; }

const JobSource &Job::source() const { return impl_->source; }

const JobVector &Job::vector_input() const { return impl_->vector_input; }

JobEngine Job::engine() const { return impl_->engine; }

void Job::start_search() {
    Impl &s = *impl_;
#if LOOMORA_HAS_GPU_ENGINE
    if (s.engine.used == kEngineUsedGpu) {
        std::unique_ptr<gpu::GpuSearch> search(new gpu::GpuSearch(std::move(s.input), s.adapter_kind, *s.runtime));
        s.gpu_search = search.get();
        s.search = std::move(search);
        return;
    }
#endif
    s.search.reset(new GreedySearch(std::move(s.input), &s.budget, s.weaving));
}

std::uint64_t Job::step_count() const { return static_cast<std::uint64_t>(impl_->steps.size()); }

std::size_t Job::read_steps(std::uint64_t first, std::size_t count, JobStep *out) const {
    const std::vector<JobStep> &steps = impl_->steps;
    if (first >= steps.size() || out == nullptr)
        return 0;
    const std::size_t n = std::min(count, steps.size() - static_cast<std::size_t>(first));
    for (std::size_t i = 0; i < n; ++i)
        out[i] = steps[static_cast<std::size_t>(first) + i];
    return n;
}

std::size_t Job::step_nail_index(std::uint64_t step) const {
    const Impl &s = *impl_;
    if (!s.vector_mode || step >= s.v_steps.size())
        throw std::out_of_range("step_nail_index: not a step of a vector run");
    return s.v_steps[static_cast<std::size_t>(step)].to;
}

std::vector<JobAddedNail> Job::added_nails() const {
    const std::vector<placement::Nail> &added = impl_->v_contour.added;
    std::vector<JobAddedNail> out;
    out.reserve(added.size());
    for (std::size_t k = 0; k < added.size(); ++k) {
        JobAddedNail nail;
        nail.index = added[k].index;
        nail.x_mm = static_cast<double>(added[k].x_um) / 1000.0;
        nail.y_mm = static_cast<double>(added[k].y_um) / 1000.0;
        out.push_back(nail);
    }
    return out;
}

std::int32_t Job::result_json(const std::string &name, const std::string &created_at, std::string *out, char *msg,
                              std::size_t cap) const {
    const Impl &s = *impl_;
    if (out == nullptr)
        return LOOMORA_ERR_INVALID;
    if (name.empty() || name.size() > 256)
        return refuse(msg, cap, "name", "the name must have 1 to 256 bytes");
    if (s.phase != kJobFinished && s.phase != kJobStopped)
        return refuse(msg, cap, "phase", "the computation is not finished");
    // The refusal of the placement step is the message of the job (placement_failure), returned
    // here as its refusal path: the job has no line then.
    if (!s.failure.empty()) {
        set_message(msg, cap, s.failure);
        return LOOMORA_ERR_INVALID_ITEM;
    }
    if (s.lines == 0)
        return refuse(msg, cap, "lines", "a computation with no line cannot be saved");

    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    w.StartObject();
    w.Key("name");
    w.String(name.c_str(), static_cast<rapidjson::SizeType>(name.size()));
    w.Key("created_at");
    w.String(created_at.c_str(), static_cast<rapidjson::SizeType>(created_at.size()));
    w.Key("frame");
    w.Uint(s.frame_id);
    if (s.anchored) {
        // The nails the run placed, in the form of a layout nails.json (spec 014, research R8).
        w.Key("nails");
        w.StartArray();
        for (std::size_t i = 0; i < s.placed_nails.size(); ++i) {
            const JobNail &nail = s.placed_nails[i];
            w.StartObject();
            w.Key("id");
            w.Uint(nail.id);
            w.Key("x");
            w.Double(nail.x_mm);
            w.Key("y");
            w.Double(nail.y_mm);
            w.Key("diameter");
            w.Double(nail.diameter_mm);
            w.Key("kind");
            w.String(kind_name_of(nail.kind));
            if (nail.corner) {
                w.Key("corner");
                w.Bool(true);
            }
            w.EndObject();
        }
        w.EndArray();
    } else {
        w.Key("layout");
        w.Uint(s.layout_id);
    }
    w.Key("images");
    w.StartArray();
    w.StartObject();
    w.Key("image");
    w.Uint(s.image_id);
    w.EndObject();
    w.EndArray();
    // Every spool of the request, in request order. The length is research D10: the length used, rounded up to the
    // millimetre (the length is a whole number of micrometres).
    w.Key("spools");
    w.StartArray();
    for (std::size_t k = 0; k < s.spool_ids.size(); ++k) {
        const std::uint64_t length_mm = (static_cast<std::uint64_t>(s.spool_length_um[k]) + 999) / 1000;
        w.StartObject();
        w.Key("spool");
        w.Uint(s.spool_ids[k]);
        w.Key("length_mm");
        w.Uint64(length_mm);
        w.EndObject();
    }
    w.EndArray();
    w.Key("levels");
    w.Bool(false);
    if (!s.string_snapshot.empty()) {
        w.Key("string");
        w.RawValue(s.string_snapshot.data(), s.string_snapshot.size(), rapidjson::kObjectType);
    }
    if (s.vector_mode) {
        // The members of a vector result (data-model.md E-9, contracts/vector-run.md section 3). The counts are those
        // of the strings drawn, so a run that was stopped reports what it drew. The nails the run added (a contour
        // layout run, FR-019 b) are listed in index order, they continue after the last nail of the layout.
        std::uint64_t duplicated = 0;
        std::uint64_t joining = 0;
        for (std::size_t i = 0; i < s.v_steps.size(); ++i) {
            if (s.v_steps[i].kind == 1)
                ++duplicated;
            else if (s.v_steps[i].kind == 2)
                ++joining;
        }
        w.Key("mode");
        w.String("vector");
        w.Key("line_count");
        w.Uint64(static_cast<std::uint64_t>(s.v_steps.size()));
        w.Key("string_length_m");
        w.Double(static_cast<double>(s.v_length_um) / 1.0e6);
        w.Key("residual_error_pct");
        w.Double(s.error_percent);
        w.Key("stop_reason");
        w.Uint(s.stop_reason);
        w.Key("duplicated_strings");
        w.Uint64(duplicated);
        w.Key("added_strings");
        w.Uint64(joining);
        w.Key("left_out_strings");
        w.Uint64(s.v_left_out);
        w.Key("added_nails");
        w.StartArray();
        for (std::size_t i = 0; i < s.v_contour.added.size(); ++i) {
            w.StartObject();
            w.Key("index");
            w.Uint64(static_cast<std::uint64_t>(s.v_contour.added[i].index));
            w.Key("x_um");
            w.Int64(s.v_contour.added[i].x_um);
            w.Key("y_um");
            w.Int64(s.v_contour.added[i].y_um);
            w.EndObject();
        }
        w.EndArray();
        w.Key("steps");
        w.StartArray();
        for (std::size_t i = 0; i < s.v_steps.size(); ++i) {
            const VectorStep &step = s.v_steps[i];
            static const char *const kinds[3] = {"pattern", "duplicated", "joining"};
            w.StartObject();
            w.Key("index");
            w.Uint64(static_cast<std::uint64_t>(i));
            w.Key("from");
            w.Uint64(static_cast<std::uint64_t>(step.from));
            w.Key("to");
            w.Uint64(static_cast<std::uint64_t>(step.to));
            w.Key("kind");
            w.String(kinds[step.kind]);
            w.Key("winding");
            w.Uint(step.winding);
            w.Key("spool");
            w.Uint(s.spool_id);
            w.EndObject();
        }
        w.EndArray();
    }
    w.EndObject();
    out->assign(buffer.GetString(), buffer.GetSize());
    return 0;
}

std::uint64_t Job::fixed_bytes(std::uint64_t nx, std::uint64_t ny) {
    const std::uint64_t pixels = nx * ny;
    // The residual and the target layers are an int64 per pixel each (GreedyCanvas::residual, Q8 layer counts, and the
    // copy of the target kept by the search for the transmittance error): 16 bytes per pixel. The mask is one byte per
    // pixel (data-model.md, "Memory estimate"). The grid base is 4 bytes per column.
    return pixels * 16 + pixels + nx * 4;
}

std::uint64_t Job::estimate_bytes(std::uint64_t nx, std::uint64_t ny, std::uint64_t nails) {
    const std::uint64_t pairs = nails * nails;
    // A candidate heap entry (greedy_internal.hpp, struct Candidate) is 80 bytes, and there are at most 4 heap entries
    // per ordered nail pair. The bits of the GPU table are 4 bits per ordered pair.
    return fixed_bytes(nx, ny) + pairs * 4 / 8 + pairs * 4 * 80;
}

bool Job::choose_level(Resolution requested, std::int64_t width_um, std::int64_t height_um, std::int64_t e_um,
                       std::uint64_t available, std::uint32_t *level, CanvasSize *size) {
    std::size_t start = 0;
    while (kByDensity[start] != requested)
        ++start;
    for (std::size_t i = start; i < 3; ++i) {
        const CanvasSize c = canvas_size(width_um, height_um, e_um, kByDensity[i]);
        if (fixed_bytes(c.nx, c.ny) <= available) {
            *level = static_cast<std::uint32_t>(kByDensity[i]);
            *size = c;
            return true;
        }
    }
    return false;
}

std::uint64_t Job::placeable_nails(std::uint64_t max_nails, std::int64_t width_um,
                                   std::int64_t height_um, double min_distance_mm) {
    const double d =
        static_cast<double>(std::max<std::int64_t>(1, placement::round_to_um(min_distance_mm)));
    const double w = static_cast<double>(width_um);
    const double h = static_cast<double>(height_um);
    const double bound = 2.0 * w * h / (std::sqrt(3.0) * d * d) + (w + h) / d + 1.0;
    // The sum is rounded in floating point: the count is an integer, so rounding up keeps it an
    // upper bound.
    return std::min(max_nails, static_cast<std::uint64_t>(std::ceil(bound)));
}

} // namespace path
} // namespace loomora
