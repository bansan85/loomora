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
// The picture type of the singular-point placement (spec 008, FR-002): the type stored with the picture, sent by the
// UI as picture_type. It decides the detection; nothing infers it from the raster.
enum PictureType { kSolidShapes = 0, kPhotograph = 1 };
// The crop of the picture (spec 012, FR-013): kCircular makes the pixels outside the ellipse inscribed in the picture
// count as no picture. The values follow the order of the tokens "rectangular" and "circular" in params.cpp.
enum Fit { kRectangular = 0, kCircular = 1 };

// The target zones of a placement (spec 008, FR-012). Filled by zones_of, never read from the file.
struct Targets {
    bool outer;
    bool exclusions;
    bool interior;
};

// The checked parameters. The members that a placement does not use keep their zero value.
struct Params {
    std::uint32_t frame;
    std::uint32_t layout;
    bool has_image;      // false when the params have no picture id (see needs_picture)
    std::uint32_t image; // meaningful only when has_image
    Placement placement;
    Targets targets;
    std::string computed_name; // 1 to 256 bytes of UTF-8
    Fit fit;                   // kRectangular when params_json has no "fit" (spec 012, FR-013)

    bool has_picture_type;                       // true when picture_type is in params_json
    PictureType picture_type;                    // edge required, mesh required with contours: solid_shapes or photograph (spec 008, FR-002)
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

    std::uint32_t count;                         // 5 to 100000 (ADR 0033)
    std::uint64_t seed;                          // the 16 hexadecimal digits of compute_nails.seed
    double min_distance_mm;                      // greater than 0, at most 1000
    double nail_diameter_mm;                     // greater than 0, at most 100
    std::uint32_t max_nails;                     // the layout's maximum (1 to 100000), 0 when it has none
    std::vector<std::pair<double, double> > zone; // the layout's zone (closed polygon, x y), empty when it has none
    double offset_x_mm;                           // composition_offset_mm[0], any finite value, 0 when absent
    double offset_y_mm;                           // composition_offset_mm[1], any finite value, 0 when absent
};

// The zones of a placement (FR-012): outline takes the outer and exclusion contours; edge, density and mesh
// take the outer, exclusion and interior zones. Params.targets is filled from it.
Targets zones_of(Placement placement);

// True when the mesh takes the contours of the solid shape (ADR 0036): for a solid shape picture, unless mesh.contours is
// given false; never for a photograph, or when the picture type is not in params_json. Only the mesh placement reads it.
bool contours_on(const Params &params);

// True when the placement needs a picture: edge, density, and a mesh with contours (contours_on). The outline and the
// mesh without contours (the zone-only grid) run without one.
bool needs_picture(const Params &params);

// The crop of a parsed params document (FR-013): kRectangular when the member "fit" is absent, else its token.
// Throws the refusal of the field fit for any other value. parse_params and the motif request both read it.
Fit read_fit(const format::json::Value &doc);

// Parses and checks the params_json text of `len` bytes. At most limits.hpp kMaxParamsBytes bytes.
// Throws format::FormatError with LOOMORA_ERR_INVALID_ITEM for the first member refused, and
// LOOMORA_ERR_INVALID for a NULL text. Nothing is clamped or repaired.
Params parse_params(const char *json, std::size_t len);

} // namespace placement
} // namespace loomora

#endif
