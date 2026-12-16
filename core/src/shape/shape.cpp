#include "shape/shape.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "loomora.h"
#include "format/json/json_in.hpp"
#include "format/json/json_out.hpp"
#include "format/limits.hpp"
#include "format/model/common.hpp"
#include "format/report.hpp"
#include "format/validate/geometry.hpp"

namespace loomora {
namespace shape {

namespace {

using format::FormatError;
using format::Issue;
using rapidjson::Value;

const double kPi = 3.14159265358979323846;
const int kCurveSamples = 192;        // circle, ellipse, heart, drop: points of the closed curve
const int kCloverSamples = 384;       // clover: fewest samples over the full turn, rounded up to a multiple of the petals
const int kCloverSamplesPerPetal = 100; // clover: samples per petal and the gap after it
const int kCornerSteps = 12;          // rounded rectangle: segments of a corner arc
const int kArcSamples = 192;          // crescent: points of a full circle (an arc takes its share)
const double kCoordLimit = 1e6;       // a point of a free silhouette, mm

struct KindName {
    Kind kind;
    const char *token;
    const char *outline_type;
};

const KindName kKinds[] = {
    {kCircle, "circle", "circle"},
    {kEllipse, "ellipse", "ellipse"},
    {kRectangle, "rectangle", "rectangle"},
    {kSquare, "square", "rectangle"},
    {kRegularPolygon, "regular_polygon", "polygon"},
    {kHeart, "heart", "heart"},
    {kDrop, "drop", "polygon"},
    {kStar, "star", "star"},
    {kClover, "clover", "polygon"},
    {kCloverDisk, "clover_disk", "polygon"},
    {kCrescent, "crescent", "polygon"},
    {kFree, "free", "svg"},
};

const KindName &name_of(Kind kind) {
    for (std::size_t i = 0; i < sizeof(kKinds) / sizeof(kKinds[0]); ++i)
        if (kKinds[i].kind == kind)
            return kKinds[i];
    return kKinds[0];
}

std::string show(double d) { return format::json::format_double(d); }

std::string join(const std::string &prefix, const char *name) {
    return prefix.empty() ? std::string(name) : prefix + "." + name;
}

std::string type_name(const Value &v) {
    switch (v.GetType()) {
    case rapidjson::kNullType: return "null";
    case rapidjson::kFalseType:
    case rapidjson::kTrueType: return "a boolean";
    case rapidjson::kObjectType: return "an object";
    case rapidjson::kArrayType: return "an array";
    case rapidjson::kStringType: return "a string";
    default: return "a number";
    }
}

const Value *find(const Value &obj, const char *name) {
    Value::ConstMemberIterator it = obj.FindMember(name);
    return it == obj.MemberEnd() ? nullptr : &it->value;
}

// ---- typed members --------------------------------------------------------------------------------------

// A number from lo to hi (both inclusive) at `field`; `deflt` when the member is absent and not required.
double number_at(const Value &obj, const char *name, const std::string &prefix, double lo, double hi,
                 bool required, double deflt) {
    const std::string field = join(prefix, name);
    const Value *v = find(obj, name);
    if (v == nullptr) {
        if (required)
            refuse("shape.missing", field, "required member is missing");
        return deflt;
    }
    if (!v->IsNumber())
        refuse("shape.type", field, "must be a number, found " + type_name(*v));
    const double d = v->GetDouble();
    if (!std::isfinite(d) || d < lo || d > hi)
        refuse("shape.value", field, "must be from " + show(lo) + " to " + show(hi));
    return d;
}

// An integer from lo to hi at `field` (a JSON number with a fraction is not one, 5.0 is).
int integer_at(const Value &obj, const char *name, const std::string &prefix, int lo, int hi, int deflt) {
    const std::string field = join(prefix, name);
    const Value *v = find(obj, name);
    if (v == nullptr)
        return deflt;
    if (!v->IsNumber())
        refuse("shape.type", field, "must be an integer, found " + type_name(*v));
    const double d = v->GetDouble();
    if (!std::isfinite(d) || d != std::floor(d) || d < lo || d > hi)
        refuse("shape.value", field,
               "must be an integer from " + show(static_cast<double>(lo)) + " to " + show(static_cast<double>(hi)));
    return static_cast<int>(d);
}

// The shape of a clover from its former "form" member: "central_disk" is clover_disk, "through_centre" or
// no member is clover. Any other value is refused, as an unknown shape token is.
Kind clover_kind_at(const Value &obj, const std::string &prefix) {
    const Value *v = find(obj, "form");
    if (v == nullptr)
        return kClover;
    if (!v->IsString())
        refuse("shape.type", join(prefix, "form"), "must be a string, found " + type_name(*v));
    const std::string token(v->GetString(), v->GetStringLength());
    if (token == "central_disk")
        return kCloverDisk;
    if (token == "through_centre")
        return kClover;
    refuse("shape.token", join(prefix, "form"), "must be one of through_centre, central_disk");
}

// The members of a clover and of a clover_disk: the petals, and the petal width when the member is given.
void read_petals(const Value &object, const std::string &prefix, Spec &s) {
    s.petals = integer_at(object, "petals", prefix, 3, 20, s.petals);
    if (find(object, "petal_width_percent") != nullptr) {
        s.petal_width_given = true;
        s.petal_width_percent = number_at(object, "petal_width_percent", prefix, 1, 100, true, 0);
    }
}

bool parse_kind(const std::string &token, Kind &out) {
    for (std::size_t i = 0; i < sizeof(kKinds) / sizeof(kKinds[0]); ++i)
        if (token == kKinds[i].token) {
            out = kKinds[i].kind;
            return true;
        }
    return false;
}

// The points of a free silhouette: [[x, y], ...] with at least 3 entries.
void parse_polyline(const Value &obj, const std::string &prefix, std::vector<Point> &out) {
    const std::string field = join(prefix, "polyline");
    const Value *v = find(obj, "polyline");
    if (v == nullptr)
        refuse("shape.missing", field, "required member is missing");
    if (!v->IsArray())
        refuse("shape.type", field, "must be an array of [x, y] points, found " + type_name(*v));
    if (v->Size() < 3)
        refuse("shape.value", field, "needs at least 3 points");
    if (v->Size() > kMaxFreePoints)
        refuse("shape.value", field, "has more than " + format::json::dec(kMaxFreePoints) + " points");
    out.clear();
    out.reserve(v->Size());
    for (rapidjson::SizeType i = 0; i < v->Size(); ++i) {
        const std::string at = field + "[" + format::json::dec(i) + "]";
        const Value &p = (*v)[i];
        if (!p.IsArray() || p.Size() != 2)
            refuse("shape.type", at, "must be an array of two numbers");
        double xy[2];
        for (rapidjson::SizeType k = 0; k < 2; ++k) {
            const std::string c = at + "[" + format::json::dec(k) + "]";
            if (!p[k].IsNumber())
                refuse("shape.type", c, "must be a number, found " + type_name(p[k]));
            xy[k] = p[k].GetDouble();
            if (!std::isfinite(xy[k]) || xy[k] < -kCoordLimit || xy[k] > kCoordLimit)
                refuse("shape.value", c, "must be from " + show(-kCoordLimit) + " to " + show(kCoordLimit));
        }
        out.push_back(Point(xy[0], xy[1]));
    }
}

// ---- geometry -------------------------------------------------------------------------------------------

double round6(double v) { return std::floor(v * 1e6 + 0.5) / 1e6 + 0.0; } // + 0.0: no negative zero

struct Box {
    double minx, miny, maxx, maxy;
};

Box box_of(const std::vector<Point> &p) {
    Box b;
    b.minx = b.maxx = p[0].x;
    b.miny = b.maxy = p[0].y;
    for (std::size_t i = 1; i < p.size(); ++i) {
        if (p[i].x < b.minx) b.minx = p[i].x;
        if (p[i].x > b.maxx) b.maxx = p[i].x;
        if (p[i].y < b.miny) b.miny = p[i].y;
        if (p[i].y > b.maxy) b.maxy = p[i].y;
    }
    return b;
}

double area_of(const std::vector<Point> &p) {
    double a = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const Point &q = p[i];
        const Point &r = p[(i + 1) % p.size()];
        a += q.x * r.y - r.x * q.y;
    }
    return std::fabs(a) / 2;
}

// Drops a point equal to the one before it, and the last when equal to the first.
void drop_repeats(std::vector<Point> &p) {
    std::vector<Point> out;
    out.reserve(p.size());
    for (std::size_t i = 0; i < p.size(); ++i)
        if (out.empty() || p[i].x != out.back().x || p[i].y != out.back().y)
            out.push_back(p[i]);
    while (out.size() > 1 && out.back().x == out[0].x && out.back().y == out[0].y)
        out.pop_back();
    p.swap(out);
}

void add_arc(std::vector<Point> &p, double cx, double cy, double radius, double start) {
    for (int i = 0; i <= kCornerSteps; ++i) {
        const double t = start + kPi / 2 * i / kCornerSteps;
        p.push_back(Point(cx + radius * std::cos(t), cy + radius * std::sin(t)));
    }
}

std::vector<Point> rounded_rectangle(double width, double height, double corner_percent) {
    const double hw = width / 2, hh = height / 2;
    double radius = corner_percent / 100 * (width < height ? width : height);
    const double limit = hw < hh ? hw : hh;
    if (radius > limit) radius = limit;
    std::vector<Point> p;
    if (radius <= 0) {
        p.push_back(Point(-hw, -hh));
        p.push_back(Point(hw, -hh));
        p.push_back(Point(hw, hh));
        p.push_back(Point(-hw, hh));
        return p;
    }
    add_arc(p, hw - radius, -(hh - radius), radius, -kPi / 2);
    add_arc(p, hw - radius, hh - radius, radius, 0);
    add_arc(p, -(hw - radius), hh - radius, radius, kPi / 2);
    add_arc(p, -(hw - radius), -(hh - radius), radius, kPi);
    return p;
}

// The unit disc minus a disc of radius r centred at (d, 0): the outer arc from the upper to the lower
// intersection of the two circles, then the inner arc back (the circles cross: r + d > 1, checked before).
std::vector<Point> crescent(double r, double d) {
    const double xi = (1 + d * d - r * r) / (2 * d);
    const double yi = std::sqrt(1 - xi * xi);
    const double outer_from = std::atan2(yi, xi);          // the outer arc goes the long way round
    const double outer_span = 2 * kPi - 2 * outer_from;
    const double inner_from = std::atan2(yi, xi - d);
    const double inner_span = 2 * kPi - 2 * inner_from;
    int outer_n = static_cast<int>(std::ceil(outer_span / (2 * kPi) * kArcSamples));
    int inner_n = static_cast<int>(std::ceil(inner_span / (2 * kPi) * kArcSamples));
    if (outer_n < 2) outer_n = 2;
    if (inner_n < 2) inner_n = 2;
    std::vector<Point> p;
    for (int i = 0; i <= outer_n; ++i) {
        const double t = outer_from + outer_span * i / outer_n;
        p.push_back(Point(std::cos(t), std::sin(t)));
    }
    p.back() = Point(xi, -yi);
    p[0] = Point(xi, yi);
    for (int i = inner_n - 1; i >= 1; --i) { // the end points are those of the outer arc
        const double t = inner_from + inner_span * i / inner_n;
        p.push_back(Point(d + r * std::cos(t), r * std::sin(t)));
    }
    return p;
}

// The radius of a petal at x radians from its axis: cos x - cot(alpha) |sin x|, zero beyond |x| = alpha (the arcs of
// the petal are circles through the centre). cot_alpha is cot(alpha), see petal_cot.
double petal(double x, double cot_alpha) {
    return std::max(0.0, std::cos(x) - cot_alpha * std::fabs(std::sin(x)));
}

// The cot(alpha) of the petals. A width given: the petal arc passes the centre, the tip (1, 0) and the point (1/2, h) of
// the half width h at half the length, so cot(alpha) = (1/4 - h^2) / h. Without a width: alpha = pi / (2 n), the
// former construction, kept for the frames that do not give one.
double petal_cot(const Spec &s) {
    if (s.petal_width_given) {
        const double h = s.petal_width_percent / 200;
        return (0.25 - h * h) / h;
    }
    const double alpha = kPi / (2 * s.petals);
    return std::cos(alpha) / std::sin(alpha);
}

// The points of the shape in its own units, y downwards.
std::vector<Point> natural(const Spec &s, double width, double height) {
    std::vector<Point> p;
    switch (s.kind) {
    case kCircle:
    case kEllipse:
        for (int i = 0; i < kCurveSamples; ++i) {
            const double t = 2 * kPi * i / kCurveSamples;
            p.push_back(Point(std::cos(t), std::sin(t)));
        }
        break;
    case kRectangle:
    case kSquare:
        p = rounded_rectangle(width, height, s.corner_percent);
        break;
    case kRegularPolygon:
        for (int i = 0; i < s.sides; ++i) {
            const double t = -kPi / 2 + 2 * kPi * i / s.sides;
            p.push_back(Point(std::cos(t), std::sin(t)));
        }
        break;
    case kHeart:
        // x = 16 sin^3 t, y = 13 cos t - 5 cos 2t - 2 cos 3t - cos 4t (y up in the formula, so flipped)
        for (int i = 0; i < kCurveSamples; ++i) {
            const double t = 2 * kPi * i / kCurveSamples;
            const double st = std::sin(t);
            const double y = 13 * std::cos(t) - 5 * std::cos(2 * t) - 2 * std::cos(3 * t) - std::cos(4 * t);
            p.push_back(Point(16 * st * st * st, -y));
        }
        break;
    case kDrop:
        // x = sin t sin^m(t / 2), y = -cos t: the tip at the top (t = 0), the round end at the bottom (t = pi)
        for (int i = 0; i < kCurveSamples; ++i) {
            const double t = 2 * kPi * i / kCurveSamples;
            p.push_back(Point(std::sin(t) * std::pow(std::sin(t / 2), s.exponent), -std::cos(t)));
        }
        break;
    case kStar: {
        const double inner = s.inner_percent / 100;
        for (int i = 0; i < 2 * s.points; ++i) {
            const double radius = i % 2 == 0 ? 1 : inner;
            const double t = -kPi / 2 + i * kPi / s.points;
            p.push_back(Point(radius * std::cos(t), radius * std::sin(t)));
        }
        break;
    }
    case kClover:
    case kCloverDisk: {
        // The radius is the largest petal (the petals do not overlap), raised to the central disc of clover_disk.
        // A multiple of n samples puts every tip on a sample: a tip is a corner.
        const int n = s.petals;
        const double cot_alpha = petal_cot(s);
        const double floor_radius = s.kind == kCloverDisk ? s.disc_percent / 100 : 0;
        const int samples = n * ((std::max(kCloverSamples, kCloverSamplesPerPetal * n) + n - 1) / n);
        for (int i = 0; i < samples; ++i) {
            const double t = 2 * kPi * i / samples;
            double rho = 0;
            for (int k = 0; k < n; ++k)
                rho = std::max(rho, petal(t - 2 * kPi * k / n, cot_alpha));
            const double r = std::max(rho, floor_radius);
            p.push_back(Point(r * std::cos(t), r * std::sin(t)));
        }
        break;
    }
    case kCrescent:
        p = crescent(s.crescent_percent / 100, s.offset_percent / 100);
        break;
    case kFree:
        p = s.polyline;
        break;
    }
    return p;
}

} // namespace

// ---- public ---------------------------------------------------------------------------------------------

void refuse(const char *code, const std::string &field, const std::string &why) {
    Issue issue;
    issue.severity = format::kError;
    issue.code = code;
    issue.entry = "shape";
    issue.message = field + ": " + why;
    throw FormatError(LOOMORA_ERR_INVALID_ITEM, issue);
}

Spec::Spec()
    : kind(kCircle), has_size(true), width_mm(0), height_mm(0), sides(5), points(5), inner_percent(50),
      petals(3), petal_width_given(false), petal_width_percent(0), disc_percent(100.0 / 3),
      crescent_percent(80), offset_percent(50), corner_percent(0), exponent(1) {}

const char *token_of(Kind kind) { return name_of(kind).token; }

const char *outline_type_of(Kind kind) { return name_of(kind).outline_type; }

void parse_text(const char *json, std::size_t len, rapidjson::Document &doc) {
    try {
        format::json::parse_document(json, len, doc, "shape");
    } catch (const FormatError &err) {
        refuse("shape.syntax", "json", err.what());
    }
    if (!doc.IsObject())
        refuse("shape.type", "json", "must be an object, found " + type_name(doc));
}

// Reads the parameters of one shape. A clover's "form" member selects its shape: "central_disk" gives
// clover_disk, "through_centre" or no member gives clover, and any other value is refused.
Spec parse_spec(const Value &object, const std::string &prefix) {
    Spec s;
    const Value *shape = find(object, "shape");
    if (shape == nullptr)
        refuse("shape.missing", join(prefix, "shape"), "required member is missing");
    if (!shape->IsString())
        refuse("shape.type", join(prefix, "shape"), "must be a string, found " + type_name(*shape));
    if (!parse_kind(std::string(shape->GetString(), shape->GetStringLength()), s.kind)) {
        std::string list;
        for (std::size_t i = 0; i < sizeof(kKinds) / sizeof(kKinds[0]); ++i)
            list += std::string(i == 0 ? "" : ", ") + kKinds[i].token;
        refuse("shape.token", join(prefix, "shape"), "must be one of " + list);
    }
    if (s.kind == kFree) {
        const bool has_w = find(object, "width_mm") != nullptr;
        const bool has_h = find(object, "height_mm") != nullptr;
        s.has_size = has_w || has_h;
        if (s.has_size) {
            s.width_mm = number_at(object, "width_mm", prefix, kMinSizeMm, kMaxSizeMm, true, 0);
            s.height_mm = number_at(object, "height_mm", prefix, kMinSizeMm, kMaxSizeMm, true, 0);
        }
        parse_polyline(object, prefix, s.polyline);
        return s;
    }
    s.width_mm = number_at(object, "width_mm", prefix, kMinSizeMm, kMaxSizeMm, true, 0);
    s.height_mm = number_at(object, "height_mm", prefix, kMinSizeMm, kMaxSizeMm, true, 0);
    switch (s.kind) {
    case kRegularPolygon:
        s.sides = integer_at(object, "sides", prefix, 3, 50, s.sides);
        break;
    case kStar:
        s.points = integer_at(object, "points", prefix, 4, 50, s.points);
        s.inner_percent = number_at(object, "inner_percent", prefix, 1, 99, false, s.inner_percent);
        break;
    case kClover:
        read_petals(object, prefix, s);
        s.kind = clover_kind_at(object, prefix);
        break;
    case kCloverDisk:
        read_petals(object, prefix, s);
        s.disc_percent = number_at(object, "disc_percent", prefix, 1, 99, false, s.disc_percent);
        break;
    case kCrescent:
        s.crescent_percent = number_at(object, "crescent_percent", prefix, 10, 100, false, s.crescent_percent);
        s.offset_percent = number_at(object, "offset_percent", prefix, 0, 100, false, s.offset_percent);
        if (s.crescent_percent + s.offset_percent <= 100)
            refuse("shape.value", join(prefix, "offset_percent"),
                   "must be above " + show(100 - s.crescent_percent) +
                       " so that the two circles cross (crescent_percent + offset_percent above 100)");
        break;
    case kRectangle:
    case kSquare:
        s.corner_percent = number_at(object, "corner_percent", prefix, 0, 50, false, s.corner_percent);
        break;
    case kDrop:
        s.exponent = number_at(object, "exponent", prefix, 0.5, 4, false, s.exponent);
        break;
    default:
        break;
    }
    return s;
}

FrameParams parse_frame(const Value &root) {
    FrameParams f;
    f.outline = parse_spec(root, std::string());
    f.name = token_of(f.outline.kind);
    if (const Value *n = find(root, "name")) {
        if (!n->IsString())
            refuse("shape.type", "name", "must be a string, found " + type_name(*n));
        if (n->GetStringLength() > format::model::kMaxNameBytes)
            refuse("shape.value", "name",
                   "must be at most " + format::json::dec(format::model::kMaxNameBytes) + " bytes");
        f.name.assign(n->GetString(), n->GetStringLength());
    }
    if (const Value *b = find(root, "background")) {
        if (!b->IsString())
            refuse("shape.type", "background", "must be a string, found " + type_name(*b));
        f.background.assign(b->GetString(), b->GetStringLength());
        if (!format::model::is_hex_color(f.background))
            refuse("shape.value", "background", "must be #rrggbb");
    }
    if (const Value *ex = find(root, "exclusions")) {
        if (!ex->IsArray())
            refuse("shape.type", "exclusions", "must be an array, found " + type_name(*ex));
        if (ex->Size() > kMaxExclusions)
            refuse("shape.value", "exclusions", "has more than " + format::json::dec(kMaxExclusions) + " entries");
        for (rapidjson::SizeType i = 0; i < ex->Size(); ++i) {
            const std::string at = "exclusions[" + format::json::dec(i) + "]";
            const Value &e = (*ex)[i];
            if (!e.IsObject())
                refuse("shape.type", at, "must be an object, found " + type_name(e));
            Placed placed;
            placed.spec = parse_spec(e, at);
            placed.x_mm = number_at(e, "x_mm", at, -kMaxOffsetMm, kMaxOffsetMm, false, 0);
            placed.y_mm = number_at(e, "y_mm", at, -kMaxOffsetMm, kMaxOffsetMm, false, 0);
            f.exclusions.push_back(placed);
        }
    }
    return f;
}

std::vector<Point> resolve(const Spec &spec, const std::string &prefix) {
    double w = spec.width_mm, h = spec.height_mm;
    const bool regular = spec.kind == kCircle || spec.kind == kSquare || spec.kind == kRegularPolygon ||
                         spec.kind == kStar || spec.kind == kCrescent;
    if (regular)
        w = h = (w < h ? w : h);
    std::vector<Point> p = natural(spec, w, h);
    drop_repeats(p);
    const std::string field = join(prefix, spec.kind == kFree ? "polyline" : "shape");
    if (p.size() < 3)
        refuse("shape.value", field, "needs at least 3 distinct points");
    const Box b = box_of(p);
    const double dx = b.maxx - b.minx, dy = b.maxy - b.miny;
    if (!(dx > 0) || !(dy > 0) || !(area_of(p) > 1e-9 * dx * dy))
        refuse("shape.value", field, "has no area");
    const bool scaled = spec.kind != kFree || spec.has_size;
    const double tw = scaled ? w : dx, th = scaled ? h : dy;
    for (std::size_t i = 0; i < p.size(); ++i) {
        p[i].x = round6((p[i].x - b.minx) / dx * tw - tw / 2);
        p[i].y = round6((p[i].y - b.miny) / dy * th - th / 2);
    }
    drop_repeats(p); // two points that rounding made equal
    if (p.size() < 3)
        refuse("shape.value", field, "needs at least 3 distinct points");
    return p;
}

std::vector<Point> resolve_zone(const Value &object, const std::string &prefix) {
    return resolve(parse_spec(object, prefix), prefix);
}

std::vector<Point> resolve_zone_frame(const Value &object, const std::string &prefix) {
    std::vector<Point> p = resolve_zone(object, prefix);
    for (std::size_t i = 0; i < p.size(); ++i)
        p[i].y = 0.0 - p[i].y; // + 0.0 of the subtraction: no negative zero (as the offsets of the placement)
    return p;
}

ResolvedFrame resolve_frame(const FrameParams &frame) {
    ResolvedFrame out;
    out.outline = resolve(frame.outline);
    const format::Polygon outline(out.outline);
    const double tol = format::limits().nail_in_frame_tolerance_mm;
    for (std::size_t i = 0; i < frame.exclusions.size(); ++i) {
        const std::string at = "exclusions[" + format::json::dec(i) + "]";
        const Placed &pl = frame.exclusions[i];
        std::vector<Point> p = resolve(pl.spec, at);
        for (std::size_t k = 0; k < p.size(); ++k) {
            p[k].x = round6(p[k].x + pl.x_mm);
            p[k].y = round6(p[k].y + pl.y_mm);
            if (!outline.contains(p[k].x, p[k].y) && !outline.near_boundary(p[k].x, p[k].y, tol))
                refuse("shape.inside", at,
                       "is not inside the outline (point " + format::json::dec(k) + ")");
        }
        out.exclusions.push_back(p);
    }
    return out;
}

namespace {

void write_points(format::json::JsonWriter &w, const std::vector<Point> &p) {
    w.begin_array();
    for (std::size_t i = 0; i < p.size(); ++i) {
        w.begin_array();
        w.number(p[i].x);
        w.number(p[i].y);
        w.end_array();
    }
    w.end_array();
}

// The params of a free silhouette carry the points it was given, so that they resolve again.
void write_params(format::json::JsonWriter &w, const Spec &s, const Placed *placed) {
    w.key("params");
    w.begin_object();
    w.field_string("shape", token_of(s.kind));
    if (s.has_size) {
        w.field_number("width_mm", s.width_mm);
        w.field_number("height_mm", s.height_mm);
    }
    switch (s.kind) {
    case kRegularPolygon:
        w.key("sides");
        w.integer(s.sides);
        break;
    case kStar:
        w.key("points");
        w.integer(s.points);
        w.field_number("inner_percent", s.inner_percent);
        break;
    case kClover:
    case kCloverDisk:
        w.key("petals");
        w.integer(s.petals);
        if (s.petal_width_given)
            w.field_number("petal_width_percent", s.petal_width_percent);
        if (s.kind == kCloverDisk)
            w.field_number("disc_percent", s.disc_percent);
        break;
    case kCrescent:
        w.field_number("crescent_percent", s.crescent_percent);
        w.field_number("offset_percent", s.offset_percent);
        break;
    case kRectangle:
    case kSquare:
        w.field_number("corner_percent", s.corner_percent);
        break;
    case kDrop:
        w.field_number("exponent", s.exponent);
        break;
    case kFree:
        w.key("polyline");
        write_points(w, s.polyline);
        break;
    default:
        break;
    }
    if (placed != nullptr) {
        w.field_number("x_mm", placed->x_mm);
        w.field_number("y_mm", placed->y_mm);
    }
    w.end_object();
}

void write_shape(format::json::JsonWriter &w, const Spec &s, const Placed *placed, const std::vector<Point> &p) {
    w.begin_object();
    w.field_string("type", outline_type_of(s.kind));
    write_params(w, s, placed);
    w.key("polyline");
    write_points(w, p);
    w.end_object();
}

} // namespace

std::string frame_json(const FrameParams &frame, const ResolvedFrame &resolved) {
    const Box b = box_of(resolved.outline);
    std::string out;
    format::json::JsonWriter w(out);
    w.begin_object();
    w.field_string("name", frame.name);
    w.field_string("kind", "2d");
    w.key("dimensions");
    w.begin_object();
    w.field_number("width_mm", b.maxx - b.minx);
    w.field_number("height_mm", b.maxy - b.miny);
    w.end_object();
    w.field_string("background", frame.background);
    w.key("outline");
    write_shape(w, frame.outline, nullptr, resolved.outline);
    w.key("exclusions");
    w.begin_array();
    for (std::size_t i = 0; i < resolved.exclusions.size(); ++i)
        write_shape(w, frame.exclusions[i].spec, &frame.exclusions[i], resolved.exclusions[i]);
    w.end_array();
    w.field_string("surface", "plane");
    w.end_object();
    return out;
}

} // namespace shape
} // namespace loomora
