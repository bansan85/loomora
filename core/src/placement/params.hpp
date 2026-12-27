// Parameters of the placement (spec 005, data-model.md sections 1 and 2): the params_json text of
// loomora_placement_input (the compute_nails block, plus min_distance_mm and nail_diameter_mm of the
// chosen layout), parsed and checked by the rules of those sections. The rules live here, never in
// a UI. A refusal is LOOMORA_ERR_INVALID_ITEM with the message "<field>: <why>", where the field is the
// dotted JSON path of the member refused (such as "density.percent"). Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_PARAMS_HPP
#define LOOMORA_PLACEMENT_PARAMS_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "format/json/json_in.hpp"

namespace loomora {
namespace placement {

enum Placement { kOutline = 0, kEdge = 1, kDensity = 2, kMesh = 3 };
enum Detector { kCanny = 0, kSobel = 1 };
enum DensityMethod { kBlueNoise = 0, kVoronoiHalftoning = 1, kPoissonDiskSampling = 2 };
enum MeshMethod { kAdaptiveGrid = 0, kDelaunayTriangulation = 1 };
// The image type of the singular-point placement (spec 008, FR-002): the type stored with the image, sent by the
// UI as image_type. It decides the detection; nothing infers it from the raster.
enum ImageType { kSolidShapes = 0, kPhotograph = 1 };

// The target nailing areas of a placement (spec 008, FR-012). Filled by nailing_areas_of, never
// read from the file.
struct Targets {
    bool outer;
    bool exclusions;
    bool interior;
};

// The checked parameters. The members that a placement does not use keep their zero value.
struct Params {
    std::uint32_t frame;
    std::uint32_t layout;
    bool has_image;      // false when the params have no image id (see needs_image)
    std::uint32_t image; // meaningful only when has_image
    Placement placement;
    Targets targets;
    std::string computed_name; // 1 to 256 bytes of UTF-8

    bool has_image_type;                       // true when image_type is in params_json
    ImageType image_type;                    // edge required, mesh required with contours: solid_shapes or photograph (spec 008, FR-002)
    Detector detector;                           // edge only
    std::uint32_t low_threshold;                 // edge only, 0 to 255
    std::uint32_t high_threshold;                // edge only, 0 to 255, at least low_threshold
    bool has_black_white_threshold;              // edge only: false when the member is absent (Otsu default)
    std::uint32_t black_white_threshold;         // edge only, 0 to 255, meaningful when has_black_white_threshold

    DensityMethod density_method;                // density only
    double density_percent;                      // density only, 0 to 100

    MeshMethod mesh_method;                      // mesh only
    double grid_spacing_mm;                      // mesh only, 1 to 100
    bool has_contours;                           // mesh only: true when mesh.contours is in params_json (ADR 0036)
    bool contours;                               // mesh only, meaningful when has_contours: the contours of the shape
    bool outline;                                // interior fill only: the nailing area outline takes nails
    // The support edge rule: true (the default) keeps every nail at least the minimum distance from
    // the outline of the support. False drops that rule, so the minimum distance holds between
    // nails only, and the nails stay in the outline.
    bool support_edge_rule = true;

    std::uint32_t count;                         // 5 to 100000 (ADR 0033)
    std::uint64_t seed;                          // the 16 hexadecimal digits of compute_nails.seed
    double min_distance_mm;                      // greater than 0, at most 1000
    double nail_diameter_mm;                     // greater than 0, at most 100
    std::uint32_t max_nails;                     // the layout's maximum (1 to 100000), 0 when it has none
    std::vector<std::pair<double, double>>
        nailing_area; // the layout's nailing area (closed polygon, x y), empty when it has none
    // The offset of the layout on its support, in mm, y up (layout_offset of params_json). The run
    // shifts the support by it when has_layout_offset is true, else by the stored offset of the
    // layout (zero when the layout is not stored).
    bool has_layout_offset;
    double layout_x_mm;
    double layout_y_mm;
};

// The nailing areas of a placement (FR-012): outline takes the outer and exclusion contours; edge,
// density and mesh take the outer, exclusion and interior nailing areas. Params.targets is filled
// from it.
Targets nailing_areas_of(Placement placement);

// True when the mesh takes the contours of the solid shape (ADR 0036): for a solid shape image, unless mesh.contours is
// given false; never for a photograph, or when the image type is not in params_json. Only the mesh placement reads it.
bool contours_on(const Params &params);

// True when the placement needs an image: edge, density, and a mesh with contours (contours_on).
// The outline and the mesh without contours (the nailing-area-only grid) run without one.
bool needs_image(const Params &params);

// Parses and checks the params_json text of `len` bytes. At most limits.hpp kMaxParamsBytes bytes.
// Throws format::FormatError with LOOMORA_ERR_INVALID_ITEM for the first member refused, and
// LOOMORA_ERR_INVALID for a NULL text. Nothing is clamped or repaired.
Params parse_params(const char *json, std::size_t len);

} // namespace placement
} // namespace loomora

#endif
