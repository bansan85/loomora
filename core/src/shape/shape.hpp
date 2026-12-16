// The outline shapes of the functional UI (spec 004, T054): the parameters of the 12 shapes read from JSON
// and validated, the resolution to a closed polyline in mm, the placement of the exclusions and the JSON of a
// 2D frame. The geometry is the one of the WinUI 3 prototype (Prototype/ShapeOutline.cs) with the exact
// crescent. The public contract is core/include/loomora_shape.h. Every refusal is a
// format::FormatError(LOOMORA_ERR_INVALID_ITEM) whose issue (code "shape.*", entry "shape") has a message that
// starts with the field name ("sides: must be an integer from 3 to 50"); nothing else is thrown but
// std::bad_alloc.
#ifndef LOOMORA_SHAPE_SHAPE_HPP
#define LOOMORA_SHAPE_SHAPE_HPP

#include <cstddef>
#include <string>
#include <vector>

#include <rapidjson/document.h>

#include "format/model/frame.hpp"

namespace loomora {
namespace shape {

typedef format::model::Point Point;

enum Kind {
    kCircle,
    kEllipse,
    kRectangle,
    kSquare,
    kRegularPolygon,
    kHeart,
    kDrop,
    kStar,
    kClover,
    kCloverDisk,
    kCrescent,
    kFree
};

// The ranges of the parameters (loomora_shape.h).
const double kMinSizeMm = 10;
const double kMaxSizeMm = 2000;
const std::size_t kMaxFreePoints = 100000;
const std::size_t kMaxExclusions = 1000;
const double kMaxOffsetMm = 100000; // the position of an exclusion, either way

// The parameters of one shape. Members a shape does not read keep their defaults.
struct Spec {
    Kind kind;
    bool has_size;      // width_mm and height_mm were given (always true but for a free silhouette)
    double width_mm, height_mm;
    int sides;          // regular polygon: 3 to 50
    int points;         // star: 4 to 50
    double inner_percent;     // star: 1 to 99
    int petals;         // clover, clover_disk: 3 to 20
    bool petal_width_given;   // clover, clover_disk: petal_width_percent was given (else the former construction)
    double petal_width_percent; // clover, clover_disk: width of a petal at half its length, 1 to 100 (% of the radius)
    double disc_percent;      // clover_disk: radius of the central disc, 1 to 99 (% of the radius; default one third)
    double crescent_percent;  // crescent: 10 to 100
    double offset_percent;    // crescent: 0 to 100
    double corner_percent;    // rectangle, square: 0 to 50
    double exponent;    // drop: 0.5 to 50
    std::vector<Point> polyline; // free: the points as given
    Spec();
};

// A shape placed in the frame: the centre of its box, from the centre of the outline.
struct Placed {
    Spec spec;
    double x_mm, y_mm;
    Placed() : x_mm(0), y_mm(0) {}
};

// The parameters of a whole frame: the outline, its name and background, the exclusions.
struct FrameParams {
    Spec outline;
    std::string name;
    std::string background; // "#rrggbb"
    std::vector<Placed> exclusions;
    FrameParams() : background("#ffffff") {}
};

// The token of a kind ("regular_polygon") and the outline type of the file format it is stored as.
const char *token_of(Kind kind);
const char *outline_type_of(Kind kind);

// Parses `len` bytes of JSON into `doc` and requires an object. Throws FormatError (field "json").
void parse_text(const char *json, std::size_t len, rapidjson::Document &doc);

// The shape of the members of the object `object` (the root, or an element of "exclusions" when `prefix` is
// "exclusions[i]": the prefix of the field names in the messages). Validates every member the shape reads.
Spec parse_spec(const rapidjson::Value &object, const std::string &prefix);

// The members of a whole frame: parse_spec of the root, "name", "background", "exclusions".
FrameParams parse_frame(const rapidjson::Value &root);

// The closed polyline of a shape, centred at the origin, y downwards, rounded to 1e-6 mm, without a repeated
// point. Throws FormatError when the outline is degenerate (a free silhouette without area); `prefix` is the
// prefix of the field names in the message ("exclusions[1]").
std::vector<Point> resolve(const Spec &spec, const std::string &prefix = std::string());

// The zone a layout allows its nails in: parse_spec of `object` then resolve, the field names starting with `prefix`.
// The points stay y downwards, as the shape outlines are.
std::vector<Point> resolve_zone(const rapidjson::Value &object, const std::string &prefix);

// The same zone in the frame of the placement and of the nails (spec 002 FR-015: origin at the centre of the bounding
// box, x to the right, y UP): resolve_zone with the y of every point negated. The layouts and the nails are checked
// against this one, never against resolve_zone.
std::vector<Point> resolve_zone_frame(const rapidjson::Value &object, const std::string &prefix);

// The outline and the exclusions of a frame resolved, each exclusion moved to its position, and checked: every
// point of an exclusion inside the outline or within the tolerance of the format (0.01 mm).
struct ResolvedFrame {
    std::vector<Point> outline;
    std::vector<std::vector<Point> > exclusions;
};
ResolvedFrame resolve_frame(const FrameParams &frame);

// The JSON of the frame (loomora_shape.h), `resolved` being resolve_frame(frame).
std::string frame_json(const FrameParams &frame, const ResolvedFrame &resolved);

// Throws the refusal of a field: LOOMORA_ERR_INVALID_ITEM, code `code`, message "<field>: <why>".
[[noreturn]] void refuse(const char *code, const std::string &field, const std::string &why);

} // namespace shape
} // namespace loomora

#endif
