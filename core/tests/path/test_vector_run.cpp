// Vector path run (spec 010, iteration 1: T024, T024a to T024d, T047 and T056). Written test first, against the public
// C API: the motif is placed with loomora_placement_run, the project is saved and opened, and the vector run goes
// through the job functions of loomora_path.h. Every case is tagged [path]. Expected values come from
// contracts/vector-run.md, contracts/motif-layout.md, data-model.md (E-5, E-6, E-9 and section 3) and quickstart.md
// (Q-3, Q-6, Q-7, Q-9, Q-10, Q-14), not from the implementation.
//
// What the implementation must provide for these cases (checked when the owner asks for a run):
// - Request: "mode":"vector", "engine", "frame", "layout", "image", "spools" (spool ids), "fill_pattern", the pattern
//   object named after the pattern, "pairing" (triangulation and polygonal_patterns only), "line_count",
//   "max_length_m", "error_threshold_pct", "transparency", "resolution" and "start_nail".
// - Refusal: loomora_path_validate returns non-zero and writes {"status":"refused","code":...,"reason":...} to msg.
// - Result object (loomora_path_job_result_json): "steps" (index, from, to, kind, winding, spool), "line_count",
//   "string_length_m", "residual_error_pct", "stop_reason", "duplicated_strings", "added_strings", "left_out_strings"
//   and "added_nails" (index, x_um, y_um).
// - Compute nails: loomora_placement_run with the params "method":"motif", "motif", "frame", "computed_name",
//   "min_distance_mm" and "nail_diameter_mm". The outline is the frame, the support, with no hole.
// - Layout record: "motif" next to "name". compute.json layouts block: "min_distance_mm", "nail_diameter_mm" and
//   "max_nails" (the cap of V3).
// - Image: 100 px for the 100 mm frame, row 0 at the top. The shapes of this file lie within 50 mm of the centre.
//   loomora_step.rotation holds the winding (0 or 1) and loomora_step.spool_index the index of the request spool.
// - Reference vectors VECTORS_010_JSON (tasks T044, written by tools/gen_vector_vectors.py): {"images":{name:{"outer":
//   [ring...], "holes":[ring...], "bounding_box_um"}}, "cases":[{"id", "image", "pattern", "parameters", "layout",
//   "nails", "strings"}]}. A ring is a list of [x_um, y_um] points in the frame, in micrometres. "parameters" holds the
//   members of the pattern object. "layout" is "motif" (the nails are placed from the motif) or "contour" (the nails are
//   the contour layout, the Eulerian path). "nails" holds {"index", "x_um", "y_um"} in index order. "strings" holds
//   [from, to] pairs of nail indices, each pair sorted and the list sorted, for the pattern strings only.

#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "../../include/loomora.h"
#include "../../include/loomora_placement.h"
#include "../format/fs_test_util.hpp"
#include "fixtures/reference_project.hpp"
#include "c_api_project_editor_handle.hpp"
#include "c_api_project_reader_handle.hpp"
#include "format/codec/nails_codec.hpp"
#include "format/json/json_in.hpp"
#include "format/model/layout.hpp"
#include "path/job.hpp"

#ifndef VECTORS_010_JSON
#define VECTORS_010_JSON "core/tests/vectors-010.json"
#endif

namespace {

namespace fx = path_reference;
namespace codec = loomora::format::codec;
namespace json = loomora::format::json;
namespace model = loomora::format::model;
typedef json::Document Document;
typedef json::Fields Fields;
typedef json::Value Value;
typedef fx::Bytes Bytes;
typedef std::vector<loomora_point> Ring;
typedef std::pair<std::uint64_t, std::uint64_t> Pair;

const char *const kEntry = "vectors-010.json";
const char *const kRunName = "Vector run";
const std::uint64_t kAvailableBytes = 512ull * 1024ull * 1024ull;
const std::uint32_t kSidePx = 100; // the frame and the image: 1 px per mm
const double kSideMm = 100.0;
const double kSquareHalfMm = 25.0;      // the 50 mm square of the quickstart
const double kFrameHalfMm = 50.0;       // the 100 mm frame: its outline is the support edge
const double kEdgeSquareHalfMm = 49.0;  // 1 mm from the support edge, under the minimum distance
const double kClearSquareHalfMm = 47.0; // 3 mm from the support edge, over the minimum distance
const double kMinDistanceMm = 2.0;      // the layout minimum distance of every case (quickstart Q-1)
const double kToleranceMm = 0.001;      // 1 um (R-13)
const std::uint32_t kContourNails = 40; // the outline nails of a contour layout (spec US1, scenario 1)
const std::uint32_t kGenerousLines = 10000;
const double kGenerousLengthM = 10000.0;
const int kMaxCalls = 100000;           // bound on the advance calls of one run

// ---- values and text ----

loomora_point point_of(double x, double y) {
    loomora_point p = {x, y};
    return p;
}

std::string g_text(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%g", v);
    return buf;
}

std::string u_text(std::uint64_t v) { return fx::uint_text(static_cast<unsigned long>(v)); }

std::int64_t um_of(double mm) { return static_cast<std::int64_t>(std::llround(mm * 1000.0)); }

// The integer at index i of a pair or list of numbers in the reference vectors.
std::int64_t whole_at(const Value &list, std::size_t i) {
    return static_cast<std::int64_t>(std::llround(json::as_number(json::array_item(list, i, kEntry, ""), kEntry, "")));
}

Pair pair_of(std::uint64_t a, std::uint64_t b) { return a < b ? Pair(a, b) : Pair(b, a); }

// ---- geometry in frame millimetres ----

double distance_mm(loomora_point a, loomora_point b) { return std::hypot(a.x - b.x, a.y - b.y); }

double segment_distance(loomora_point p, loomora_point a, loomora_point b) {
    const double vx = b.x - a.x, vy = b.y - a.y;
    const double len2 = vx * vx + vy * vy;
    double t = len2 > 0.0 ? ((p.x - a.x) * vx + (p.y - a.y) * vy) / len2 : 0.0;
    t = std::min(1.0, std::max(0.0, t));
    return std::hypot(p.x - (a.x + t * vx), p.y - (a.y + t * vy));
}

double distance_to_rings(const std::vector<Ring> &rings, loomora_point p) {
    double best = 1e300;
    for (std::size_t r = 0; r < rings.size(); ++r) {
        const Ring &ring = rings[r];
        for (std::size_t i = 0; i < ring.size(); ++i)
            best = std::min(best, segment_distance(p, ring[i], ring[(i + 1) % ring.size()]));
    }
    return best;
}

// Even-odd test over all rings: the holes are the rings after the first.
bool inside_rings(const std::vector<Ring> &rings, loomora_point p) {
    bool inside = false;
    for (std::size_t r = 0; r < rings.size(); ++r) {
        const Ring &ring = rings[r];
        for (std::size_t i = 0, j = ring.empty() ? 0 : ring.size() - 1; i < ring.size(); j = i++) {
            const bool straddles = (ring[i].y > p.y) != (ring[j].y > p.y);
            if (straddles && p.x < (ring[j].x - ring[i].x) * (p.y - ring[i].y) / (ring[j].y - ring[i].y) + ring[i].x)
                inside = !inside;
        }
    }
    return inside;
}

// Inside the shape or on its outline, with the 1 um tolerance of R-13.
bool inside_or_on(const std::vector<Ring> &rings, loomora_point p) {
    return inside_rings(rings, p) || distance_to_rings(rings, p) <= kToleranceMm;
}

// True when the segment a to b lies inside the shape or on its outline. The segment is cut where it crosses the outline,
// and the middle of each piece is tested.
bool segment_inside(const std::vector<Ring> &rings, loomora_point a, loomora_point b) {
    std::vector<double> cuts;
    cuts.push_back(0.0);
    cuts.push_back(1.0);
    const double rx = b.x - a.x, ry = b.y - a.y;
    for (std::size_t r = 0; r < rings.size(); ++r) {
        const Ring &ring = rings[r];
        for (std::size_t i = 0; i < ring.size(); ++i) {
            const loomora_point p = ring[i];
            const loomora_point q = ring[(i + 1) % ring.size()];
            const double sx = q.x - p.x, sy = q.y - p.y;
            const double den = rx * sy - ry * sx;
            if (std::fabs(den) < 1e-12)
                continue;
            const double wx = p.x - a.x, wy = p.y - a.y;
            const double t = (wx * sy - wy * sx) / den;
            const double u = (wx * ry - wy * rx) / den;
            if (t > 0.0 && t < 1.0 && u >= 0.0 && u <= 1.0)
                cuts.push_back(t);
        }
    }
    std::sort(cuts.begin(), cuts.end());
    for (std::size_t k = 0; k + 1 < cuts.size(); ++k) {
        if (cuts[k + 1] - cuts[k] < 1e-12)
            continue;
        const double t = (cuts[k] + cuts[k + 1]) / 2.0;
        if (!inside_or_on(rings, point_of(a.x + t * rx, a.y + t * ry)))
            return false;
    }
    return true;
}

Ring square_ring(double half) {
    Ring ring;
    ring.push_back(point_of(-half, -half));
    ring.push_back(point_of(half, -half));
    ring.push_back(point_of(half, half));
    ring.push_back(point_of(-half, half));
    return ring;
}

// The rectangle from (left, bottom) to (right, top) mm, with the vertex order of square_ring.
Ring box_ring(double left, double bottom, double right, double top) {
    Ring ring;
    ring.push_back(point_of(left, bottom));
    ring.push_back(point_of(right, bottom));
    ring.push_back(point_of(right, top));
    ring.push_back(point_of(left, top));
    return ring;
}

Ring circle_ring(double radius, std::size_t count) {
    Ring ring;
    for (std::size_t k = 0; k < count; ++k) {
        const double a = 2.0 * fx::kPi * static_cast<double>(k) / static_cast<double>(count);
        ring.push_back(point_of(radius * std::cos(a), radius * std::sin(a)));
    }
    return ring;
}

// The point at arc length s along the ring, s from its first vertex.
loomora_point point_on_ring(const Ring &ring, double s) {
    double along = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const loomora_point a = ring[i], b = ring[(i + 1) % ring.size()];
        const double len = distance_mm(a, b);
        if (s <= along + len || i + 1 == ring.size()) {
            const double t = len > 0.0 ? std::min(1.0, std::max(0.0, (s - along) / len)) : 0.0;
            return point_of(a.x + t * (b.x - a.x), a.y + t * (b.y - a.y));
        }
        along += len;
    }
    return ring.front();
}

// The arc length from the first vertex of the ring to the point of its outline nearest to p.
double arc_position(const Ring &ring, loomora_point p) {
    double best_distance = 1e300, best_s = 0.0, along = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const loomora_point a = ring[i], b = ring[(i + 1) % ring.size()];
        const double len = distance_mm(a, b);
        const double d = segment_distance(p, a, b);
        if (d < best_distance) {
            best_distance = d;
            const double t = len > 0.0 ? ((p.x - a.x) * (b.x - a.x) + (p.y - a.y) * (b.y - a.y)) / (len * len) : 0.0;
            best_s = along + std::min(1.0, std::max(0.0, t)) * len;
        }
        along += len;
    }
    return best_s;
}

// The end of the hatching line at `offset` mm from the centre of a square of half side `half`, on the side of the larger
// position along the line. The line direction is (cos, sin) of the angle and its normal is (-sin, cos).
loomora_point hatching_line_end(double half, double offset, double angle_deg) {
    const double angle = angle_deg * fx::kPi / 180.0;
    const double dx = std::cos(angle), dy = std::sin(angle);
    const double px = offset * -dy, py = offset * dx;
    loomora_point best = point_of(0.0, 0.0);
    double best_t = -1e300;
    const double sides[2] = {-half, half};
    for (int k = 0; k < 2; ++k) {
        double t = (sides[k] - px) / dx;
        double y = py + t * dy;
        if (std::fabs(y) <= half + 1e-9 && t > best_t) {
            best_t = t;
            best = point_of(sides[k], y);
        }
        t = (sides[k] - py) / dy;
        const double x = px + t * dx;
        if (std::fabs(x) <= half + 1e-9 && t > best_t) {
            best_t = t;
            best = point_of(x, sides[k]);
        }
    }
    return best;
}

loomora_nail nail_at(std::uint32_t id, loomora_point p) {
    loomora_nail nail = loomora_nail();
    nail.id = id;
    nail.kind = 1; // boundary
    nail.x = fx::round3(p.x);
    nail.y = fx::round3(p.y);
    nail.diameter = 2.0;
    return nail;
}

// `count` nails spaced evenly along the ring, the first one `offset_mm` after its first vertex.
std::vector<loomora_nail> ring_nails(const Ring &ring, std::size_t count, double offset_mm) {
    double perimeter = 0.0;
    for (std::size_t i = 0; i < ring.size(); ++i)
        perimeter += distance_mm(ring[i], ring[(i + 1) % ring.size()]);
    std::vector<loomora_nail> nails;
    for (std::size_t k = 0; k < count; ++k) {
        const double s = std::fmod(offset_mm + perimeter * static_cast<double>(k) / static_cast<double>(count), perimeter);
        nails.push_back(nail_at(static_cast<std::uint32_t>(k), point_on_ring(ring, s)));
    }
    return nails;
}

// The five nails of the Eulerian box in the order of its outline: two on the top side, `third`
// (the fifth nail), and two on the bottom side.
std::vector<loomora_nail> box_nails(loomora_point third) {
    std::vector<loomora_nail> nails;
    nails.push_back(nail_at(0, point_of(-20.0, 20.0)));
    nails.push_back(nail_at(1, point_of(20.0, 20.0)));
    nails.push_back(nail_at(2, third));
    nails.push_back(nail_at(3, point_of(20.0, -20.0)));
    nails.push_back(nail_at(4, point_of(-20.0, -20.0)));
    return nails;
}

// `count` nails evenly spaced on a circle of `radius` mm.
std::vector<loomora_nail> circle_nails(double radius, std::size_t count) {
    const Ring ring = circle_ring(radius, count);
    std::vector<loomora_nail> nails;
    for (std::size_t k = 0; k < count; ++k)
        nails.push_back(nail_at(static_cast<std::uint32_t>(k), ring[k]));
    return nails;
}

// ---- images ----

// An image of a test: its shape rings in frame millimetres (the `outer` outer rings first, then the holes), or a
// photograph, and the luma of the pixels outside the shape.
struct Scene {
    std::string name;
    std::vector<Ring> rings;
    bool photograph;
    std::uint8_t outside;
    std::size_t outer;
};

Scene solid_scene(const std::string &name, const std::vector<Ring> &rings) {
    Scene scene = {name, rings, false, 255, 1};
    return scene;
}

Scene square_scene(double half) { return solid_scene("square", std::vector<Ring>(1, square_ring(half))); }

// The box of the Eulerian support edge cases: its right side at x = 49 mm lies 1 mm from the
// support edge, and a nail at x = 47.5 mm on its top side (y = 20 mm) lies 2.5 mm from it.
Scene eulerian_box_scene() {
    return solid_scene("eulerian-box", std::vector<Ring>(1, box_ring(-40.0, -20.0, 49.0, 20.0)));
}

// The RGBA pixels of the scene: 1 px per mm, row 0 at the top, black inside the shape.
Bytes raster_of(const Scene &scene) {
    Bytes rgba(static_cast<std::size_t>(kSidePx) * kSidePx * 4);
    for (std::uint32_t y = 0; y < kSidePx; ++y) {
        for (std::uint32_t x = 0; x < kSidePx; ++x) {
            std::uint8_t *p = &rgba[(static_cast<std::size_t>(y) * kSidePx + x) * 4];
            if (scene.photograph) {
                p[0] = static_cast<std::uint8_t>(x * 255u / (kSidePx - 1));
                p[1] = static_cast<std::uint8_t>(y * 255u / (kSidePx - 1));
                p[2] = 128;
            } else {
                const loomora_point centre = point_of(x + 0.5 - kSideMm / 2.0, kSideMm / 2.0 - (y + 0.5));
                const std::uint8_t v = inside_rings(scene.rings, centre) ? 0 : scene.outside;
                p[0] = v;
                p[1] = v;
                p[2] = v;
            }
            p[3] = 255;
        }
    }
    return rgba;
}

// An RGBA8 PNG of w x h pixels, in one stored deflate block (the raw rows must fit in 65535 bytes).
Bytes png_of(std::uint32_t w, std::uint32_t h, const Bytes &rgba) {
    Bytes raw;
    for (std::uint32_t y = 0; y < h; ++y) {
        raw.push_back(0); // filter: none
        const std::size_t row = static_cast<std::size_t>(y) * w * 4;
        raw.insert(raw.end(), rgba.begin() + static_cast<std::ptrdiff_t>(row),
                   rgba.begin() + static_cast<std::ptrdiff_t>(row + static_cast<std::size_t>(w) * 4));
    }
    REQUIRE(raw.size() <= 65535);
    const std::size_t n = raw.size();
    Bytes z;
    z.push_back(0x78);
    z.push_back(0x01);
    z.push_back(1); // final stored block
    z.push_back(static_cast<std::uint8_t>(n & 0xFF));
    z.push_back(static_cast<std::uint8_t>(n >> 8));
    z.push_back(static_cast<std::uint8_t>(~n & 0xFF));
    z.push_back(static_cast<std::uint8_t>((~n >> 8) & 0xFF));
    z.insert(z.end(), raw.begin(), raw.end());
    std::uint32_t a = 1, b = 0;
    for (std::size_t i = 0; i < n; ++i) {
        a = (a + raw[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    fx::put_be32(z, (b << 16) | a);

    Bytes png;
    static const std::uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    png.insert(png.end(), sig, sig + 8);
    Bytes ihdr;
    fx::put_be32(ihdr, w);
    fx::put_be32(ihdr, h);
    ihdr.push_back(8); // bit depth
    ihdr.push_back(6); // RGBA
    ihdr.push_back(0); // compression
    ihdr.push_back(0); // filter
    ihdr.push_back(0); // interlace
    fx::png_chunk(png, "IHDR", ihdr);
    fx::png_chunk(png, "IDAT", z);
    fx::png_chunk(png, "IEND", Bytes());
    return png;
}

// ---- JSON texts of the items and the requests ----

std::string frame_text() {
    return "{\"name\":\"Square 100\",\"kind\":\"2d\",\"dimensions\":{\"width_mm\":100,\"height_mm\":100},"
           "\"background\":\"#ffffff\",\"outline\":{\"type\":\"rectangle\",\"params\":{\"width_mm\":100,"
           "\"height_mm\":100},\"polyline\":" + fx::square_polyline(0.0, 0.0, 50.0) +
           "},\"exclusions\":[],\"surface\":\"plane\"}";
}

std::string spool_text(double diameter_mm) {
    return "{\"name\":\"String\",\"color\":\"#101010\",\"opacity\":0.6,\"diameter_mm\":" + g_text(diameter_mm) + "}";
}

std::string image_text() {
    return "{\"name\":\"Image\",\"color_mode\":\"color\",\"shape\":\"square\",\"width_px\":100,"
           "\"height_px\":100}";
}

// The members of a pattern object, written as the request and the motif both hold them.
std::string hatching_members(double angle_deg, double step_mm) {
    return "\"angle_deg\":" + g_text(angle_deg) + ",\"step_mm\":" + g_text(step_mm);
}

// The members of a pattern object read from the reference vectors: numbers and strings only.
std::string members_text(const Value &object) {
    std::string out;
    for (Value::ConstMemberIterator m = object.MemberBegin(); m != object.MemberEnd(); ++m) {
        if (!out.empty())
            out += ",";
        out += "\"" + std::string(m->name.GetString()) + "\":";
        if (m->value.IsString())
            out += "\"" + std::string(m->value.GetString()) + "\"";
        else
            out += g_text(m->value.GetDouble());
    }
    return out;
}

// The pattern object of a request: "name":{members}.
std::string object_text(const std::string &pattern, const std::string &members) {
    return "\"" + pattern + "\":{" + members + "}";
}

// The motif object of the layout record (contracts/motif-layout.md section 1).
std::string motif_text(const std::string &pattern, const std::string &members) {
    return "{\"pattern\":\"" + pattern + "\"," + object_text(pattern, members) + "}";
}

std::string hatching_motif(double angle_deg, double step_mm) {
    return motif_text("hatching", hatching_members(angle_deg, step_mm));
}

// The layout record: its name and, for a motif layout, the motif.
std::string layout_text(const std::string &motif) {
    std::string text = "{\"name\":\"Layout\"";
    if (!motif.empty())
        text += ",\"motif\":" + motif;
    return text + "}";
}

// compute.json: the layout settings (minimum distance, nail diameter and the cap of V3) and the
// image type. The vector request names its own ids and parameters.
std::string compute_text(const fx::Ids &ids, std::uint32_t max_nails, bool photograph) {
    const std::string layout = u_text(ids.layout);
    const std::string image = u_text(ids.image);
    std::string limits = "\"min_distance_mm\":2,\"nail_diameter_mm\":2";
    if (max_nails != 0)
        limits += ",\"max_nails\":" + u_text(max_nails);
    const std::string type = photograph ? "photograph" : "solid_shapes";
    // The saved counter of the anchored set 1 that build_project adds to a solid shape image.
    const std::string next_set = photograph ? "" : "\"next_anchored_id\":2,";
    return "{\"version\":1," + next_set + "\"layouts\":{\"" + layout + "\":{" + limits +
           "}},"
           "\"images\":{\"" +
           image +
           "\":{\"adjustments\":{\"brightness\":0,\"contrast\":0,\"gamma\":1,\"blur\":0,"
           "\"threshold\":128,\"grayscale\":false,\"invert\":false,\"invert_mode\":\"auto\","
           "\"type\":\"" +
           type + "\",\"mode\":\"color\"}}}}";
}

// A vector request of contracts/vector-run.md section 1 on the layout, the image and the spool of the project.
struct Request {
    std::string engine;     // "auto", "cpu" or "gpu"
    std::string fill;       // the fill pattern token
    std::string object;     // the pattern object, empty when there is none
    std::string extra;      // more members, each one followed by a comma, or empty
    std::uint32_t line_count;
    double max_length_m;
    std::string start_nail; // JSON text: a nail id or null (the first nail of the layout). The ids of a motif layout start at 1.
    Request()
        : engine("cpu"), fill("hatching"), line_count(kGenerousLines), max_length_m(kGenerousLengthM), start_nail("null") {}
};

Request hatching_request(double angle_deg, double step_mm) {
    Request request;
    request.object = object_text("hatching", hatching_members(angle_deg, step_mm));
    return request;
}

Request eulerian_request() {
    Request request;
    request.fill = "eulerian_path";
    return request;
}

std::string request_text(const fx::Ids &ids, const Request &request) {
    std::string text = "{\"mode\":\"vector\",\"engine\":\"" + request.engine + "\",\"frame\":" + u_text(ids.frame) +
                       ",\"layout\":" + u_text(ids.layout) + ",\"image\":" + u_text(ids.image) + ",\"spools\":[" +
                       u_text(ids.spool) + "],\"fill_pattern\":\"" + request.fill + "\",";
    if (!request.object.empty())
        text += request.object + ",";
    text += request.extra;
    text += "\"line_count\":" + u_text(request.line_count) + ",\"max_length_m\":" + g_text(request.max_length_m) +
            ",\"error_threshold_pct\":0,\"transparency\":50,\"resolution\":\"standard\",\"start_nail\":" +
            request.start_nail + "}";
    return text;
}

// ---- projects ----

// What a project of a test holds: the image, the layout (its motif placed here, or its contour nails) and the spool.
struct Setup {
    Scene scene;
    std::string motif;                  // the motif object text, empty for a contour layout
    std::vector<loomora_nail> contour;  // the nails of a contour layout
    std::uint32_t max_nails;            // the cap of the layout (V3), 0 for none
    double diameter_mm;                 // the spool string diameter
    explicit Setup(const Scene &s) : scene(s), max_nails(0), diameter_mm(0.2) {}
};

// A saved and reopened project. `nails` are the layout nails in index order, `target` the image of the job.
struct Project {
    loomora_project *handle;
    fx::Ids ids;
    std::vector<loomora_nail> nails;
    Bytes target;
    Project() : handle(nullptr) {
        ids.frame = 0;
        ids.layout = 0;
        ids.image = 0;
        ids.spool = 0;
        ids.nails = 0;
    }
    ~Project() {
        if (handle != nullptr)
            loomora_project_close(handle);
    }
    Project(const Project &) = delete;
    Project &operator=(const Project &) = delete;
};

typedef std::unique_ptr<loomora_editor, void (*)(loomora_editor *)> EditorPtr;

// Compute nails: the motif of the setup placed on the solid shapes of its image. The input of
// loomora_placement_run holds the frame as the outline, the support whose edge the nails keep away
// from, and the image as the gray raster, row 0 at the top. The method motif places the motif on
// each shape traced from the raster, as the run does, so the other outer rings of an image with
// several are placed too.
std::vector<loomora_nail> place_motif(loomora_editor *editor, const Setup &setup, std::uint32_t frame) {
    Ring outline = square_ring(kFrameHalfMm);
    const std::string params = "{\"method\":\"motif\",\"motif\":" + setup.motif + ",\"frame\":" + u_text(frame) +
                               ",\"computed_name\":\"Motif\",\"min_distance_mm\":2,\"nail_diameter_mm\":2}";
    loomora_placement_input in = loomora_placement_input();
    in.params_json = params.c_str();
    in.width_mm = kSideMm;
    in.height_mm = kSideMm;
    in.outline = &outline[0];
    in.outline_count = outline.size();
    const Bytes rgba = raster_of(setup.scene);
    Bytes gray(static_cast<std::size_t>(kSidePx) * kSidePx);
    for (std::size_t i = 0; i < gray.size(); ++i)
        gray[i] = rgba[i * 4]; // the scene is grey: the red channel is the luma
    in.gray = &gray[0];
    in.gray_width = kSidePx;
    in.gray_height = kSidePx;
    loomora_placement *out = nullptr;
    char field[128];
    std::memset(field, 0, sizeof field);
    const int32_t rc = loomora_placement_run(editor, &in, nullptr, nullptr, &out, field, sizeof field);
    REQUIRE(rc == 0);
    const int64_t count = loomora_placement_count(out);
    std::vector<loomora_nail> nails(count > 0 ? static_cast<std::size_t>(count) : 0);
    const int64_t read = count > 0 ? loomora_placement_read(out, &nails[0], nails.size()) : 0;
    loomora_placement_free(out);
    REQUIRE(read == count);
    REQUIRE(count > 0);
    return nails;
}

void open_into(const std::string &file, Project *project) {
    loomora_report *report = nullptr;
    REQUIRE(loomora_project_open_path(file.c_str(), nullptr, nullptr, &project->handle, &report) == 0);
    loomora_report_free(report);
    REQUIRE(project->handle != nullptr);
}

// Builds the project of `setup` in `file`: the frame, the spool, the layout, the image and the compute settings. It
// is saved, then opened into `project`.
void build_project(const Setup &setup, const std::string &file, Project *project) {
    loomora_editor *raw = nullptr;
    REQUIRE(loomora_editor_create(fx::project_random(), kRunName, fx::kCreatedAt, &raw) == 0);
    EditorPtr editor(raw, loomora_editor_close);
    REQUIRE(loomora_editor_add_frame(editor.get(), frame_text().c_str(), &project->ids.frame) == 0);
    REQUIRE(loomora_editor_add_spool(editor.get(), spool_text(setup.diameter_mm).c_str(), &project->ids.spool) == 0);
    std::vector<loomora_nail> nails = setup.contour;
    if (!setup.motif.empty())
        nails = place_motif(editor.get(), setup, project->ids.frame);
    REQUIRE(loomora_editor_add_layout(editor.get(), project->ids.frame, layout_text(setup.motif).c_str(),
                                      nails.empty() ? nullptr : &nails[0], nails.size(), &project->ids.layout) == 0);
    project->ids.nails = static_cast<std::uint32_t>(nails.size());
    project->nails = nails;

    project->target = raster_of(setup.scene);
    const Bytes image = png_of(kSidePx, kSidePx, project->target);
    const Bytes thumb = fx::make_gradient_png(64, 64);
    REQUIRE(loomora_editor_add_image(editor.get(), image_text().c_str(), &image[0], image.size(),
                                     &image[0], image.size(), &thumb[0], thumb.size(),
                                     &project->ids.image) == 0);
    // A solid shape image keeps an anchored set (ADR 0048): the path job refuses it without one. No
    // request of these tests names it.
    if (!setup.scene.photograph) {
        std::uint32_t set = 0;
        REQUIRE(loomora_editor_add_anchored(editor.get(), project->ids.image, "{\"name\":\"Edge\"}",
                                            &set) == 0);
    }
    REQUIRE(fx::set_compute_text(editor.get(), compute_text(project->ids, setup.max_nails, setup.scene.photograph)) == 0);
    REQUIRE(fx::save_project(editor.get(), file.c_str()) == 0);
    editor.reset();
    open_into(file, project);
}

std::unique_ptr<Project> make_project(const Setup &setup, const std::string &file) {
    std::unique_ptr<Project> project(new Project());
    build_project(setup, file, project.get());
    return project;
}

// The project of the 50 mm square with the hatching motif at 45 degrees and 5 mm (quickstart Q-1).
std::unique_ptr<Project> hatching_project(const std::string &file) {
    Setup setup(square_scene(kSquareHalfMm));
    setup.motif = hatching_motif(45.0, 5.0);
    return make_project(setup, file);
}

// The project of the 50 mm square with a contour layout of `count` outline nails, offset `offset_mm` along it.
std::unique_ptr<Project> contour_project(const std::string &file, std::size_t count, double offset_mm) {
    Setup setup(square_scene(kSquareHalfMm));
    setup.contour = ring_nails(square_ring(kSquareHalfMm), count, offset_mm);
    return make_project(setup, file);
}

std::string read_file(const std::string &path) {
    std::ifstream in(path.c_str(), std::ios::binary);
    REQUIRE(in.good());
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

// ---- runs and results ----

// One step of a run as the result object holds it (E-6).
struct Step {
    std::uint64_t index;
    std::uint64_t from;
    std::uint64_t to;
    std::string kind;
    double winding;
    std::uint32_t spool;
};

bool same_step(const Step &a, const Step &b) {
    return a.index == b.index && a.from == b.from && a.to == b.to && a.kind == b.kind && a.winding == b.winding &&
           a.spool == b.spool;
}

// The result of a run (E-9). `nails` holds the layout nails, then the added nails at their indices (E-8).
struct Outcome {
    std::vector<Step> steps;
    std::vector<loomora_point> nails;
    std::vector<std::uint64_t> added;
    std::uint32_t stop_reason;
    std::uint64_t line_count;
    double length_m;
    double residual_pct;
    std::uint64_t duplicated;
    std::uint64_t added_strings;
    std::uint64_t left_out;
    Outcome()
        : stop_reason(0), line_count(0), length_m(0.0), residual_pct(0.0), duplicated(0), added_strings(0), left_out(0) {}
};

// A job and its result. The job is freed with the run.
struct Run {
    loomora_path_job *job;
    std::string text;
    Document doc;
    Outcome outcome;
    Run() : job(nullptr) {}
    ~Run() {
        if (job != nullptr)
            loomora_path_job_free(job);
    }
    Run(const Run &) = delete;
    Run &operator=(const Run &) = delete;
};

int32_t quiet_progress(void *, uint64_t, uint64_t) { return 0; }

// Records the done count of every progress call.
struct Seen {
    std::vector<std::uint64_t> done;
};

int32_t record_done(void *user, uint64_t done, uint64_t) {
    static_cast<Seen *>(user)->done.push_back(done);
    return 0;
}

// Asks for a stop when the done count reaches `lines` (the callback runs after each line, contracts/c-api-path.md).
struct StopAt {
    std::uint64_t lines;
    StopAt() : lines(0) {}
};

int32_t stop_at_lines(void *user, uint64_t done, uint64_t) {
    return done == static_cast<StopAt *>(user)->lines ? 1 : 0;
}

loomora_path_progress progress_of(const loomora_path_job *job) {
    loomora_path_progress out = loomora_path_progress();
    REQUIRE(loomora_path_job_progress(job, &out) == 0);
    return out;
}

std::unique_ptr<Run> create_run(const Project &project, const std::string &request) {
    std::unique_ptr<Run> run(new Run());
    // The job has no message buffer: the refusal text is the one loomora_path_validate gives, kept in the report.
    char refusal[2048];
    refusal[0] = '\0';
    loomora_path_validate(project.handle, request.c_str(), kAvailableBytes, refusal, sizeof refusal);
    INFO("loomora_path_validate: " << refusal);
    REQUIRE(loomora_path_job_create(project.handle, request.c_str(), &project.target[0], kSidePx, kSidePx,
                                    kAvailableBytes, &run->job) == 0);
    REQUIRE(run->job != nullptr);
    return run;
}

// Advances the job in chunks until it is finished or stopped.
void drive_to_end(loomora_path_job *job) {
    for (int calls = 0; calls < kMaxCalls; ++calls) {
        const loomora_path_progress p = progress_of(job);
        if (p.phase == 2 || p.phase == 3)
            return;
        REQUIRE(loomora_path_job_advance(job, 1000, quiet_progress, nullptr) == 0);
    }
    FAIL("the run did not finish");
}

// The result object of the job, as the C API writes it.
std::string result_text(const loomora_path_job *job) {
    char why[512];
    why[0] = '\0';
    const int64_t size = loomora_path_job_result_json(job, kRunName, fx::kCreatedAt, nullptr, 0, why, sizeof why);
    INFO("loomora_path_job_result_json: " << why);
    REQUIRE(size > 0);
    std::vector<char> buf(static_cast<std::size_t>(size) + 1u);
    REQUIRE(loomora_path_job_result_json(job, kRunName, fx::kCreatedAt, &buf[0], buf.size(), nullptr, 0) == size);
    return std::string(&buf[0], static_cast<std::size_t>(size));
}

Outcome read_outcome(const Document &doc, const std::vector<loomora_nail> &layout) {
    const Fields root(doc, kEntry, "");
    Outcome out;
    for (std::size_t i = 0; i < layout.size(); ++i)
        out.nails.push_back(point_of(layout[i].x, layout[i].y));
    const Value &added = root.array("added_nails");
    for (std::size_t i = 0; i < json::array_size(added, kEntry, "added_nails"); ++i) {
        const Fields nail(json::array_item(added, i, kEntry, "added_nails"), kEntry, "added_nails");
        const std::uint64_t index = nail.u64("index");
        REQUIRE(index == out.nails.size());
        out.added.push_back(index);
        out.nails.push_back(point_of(nail.number("x_um") / 1000.0, nail.number("y_um") / 1000.0));
    }
    const Value &steps = root.array("steps");
    for (std::size_t i = 0; i < json::array_size(steps, kEntry, "steps"); ++i) {
        const Fields step(json::array_item(steps, i, kEntry, "steps"), kEntry, "steps");
        Step s;
        s.index = step.u64("index");
        s.from = step.u64("from");
        s.to = step.u64("to");
        s.kind = step.string("kind", 16);
        s.winding = step.number("winding");
        s.spool = step.u32("spool");
        out.steps.push_back(s);
    }
    out.stop_reason = root.u32("stop_reason");
    out.line_count = root.u64("line_count");
    out.length_m = root.number("string_length_m");
    out.residual_pct = root.number("residual_error_pct");
    out.duplicated = root.u64("duplicated_strings");
    out.added_strings = root.u64("added_strings");
    out.left_out = root.u64("left_out_strings");
    return out;
}

void read_run(Run *run, const std::vector<loomora_nail> &layout) {
    run->text = result_text(run->job);
    json::parse_document(run->text.data(), run->text.size(), run->doc, kEntry);
    run->outcome = read_outcome(run->doc, layout);
}

std::unique_ptr<Run> run_to_end(const Project &project, const std::string &request) {
    std::unique_ptr<Run> run = create_run(project, request);
    drive_to_end(run->job);
    const loomora_path_progress end = progress_of(run->job);
    INFO("the run ended with the phase " << end.phase << ", the stop reason " << end.stop_reason << " and " << end.lines
                                         << " lines");
    read_run(run.get(), project.nails);
    return run;
}

// The checks every vector result meets, whatever its pattern: the counts of the steps (E-9, R-12), the continuity of the
// steps (FR-009), the two different nails of each string (FR-002) and the containment of each pattern string (FR-003).
// Joining strings are checked for their nails only: two separate parts have no string inside the shape between them
// (O-6, quickstart Q-14).
void check_outcome(const Outcome &o, const std::vector<Ring> &rings) {
    REQUIRE(o.line_count == o.steps.size());
    std::uint64_t duplicated = 0;
    std::uint64_t joins = 0;
    double total_mm = 0.0;
    for (std::size_t i = 0; i < o.steps.size(); ++i) {
        const Step &s = o.steps[i];
        INFO("step " << i);
        REQUIRE(s.from < o.nails.size());
        REQUIRE(s.to < o.nails.size());
        CHECK(s.index == static_cast<std::uint64_t>(i));
        CHECK(s.from != s.to);
        CHECK((s.kind == "pattern" || s.kind == "duplicated" || s.kind == "joining"));
        if (i > 0)
            CHECK(s.from == o.steps[i - 1].to);
        if (s.kind == "duplicated")
            ++duplicated;
        if (s.kind == "joining")
            ++joins;
        else
            CHECK(segment_inside(rings, o.nails[s.from], o.nails[s.to]));
        total_mm += distance_mm(o.nails[s.from], o.nails[s.to]);
    }
    CHECK(o.duplicated == duplicated);
    CHECK(o.added_strings == joins);
    CHECK(std::fabs(total_mm - o.length_m * 1000.0) <= kToleranceMm * static_cast<double>(o.steps.size() + 1));
}

// The unordered pattern strings of a run, sorted.
std::vector<Pair> pattern_pairs(const Outcome &o) {
    std::vector<Pair> pairs;
    for (std::size_t i = 0; i < o.steps.size(); ++i)
        if (o.steps[i].kind == "pattern")
            pairs.push_back(pair_of(o.steps[i].from, o.steps[i].to));
    std::sort(pairs.begin(), pairs.end());
    return pairs;
}

// The sides of the square of half side `half` (mm) that a point lies on, as a bit set: 1 for x = -half, 2 for x = half,
// 4 for y = -half and 8 for y = half, within the tolerance.
unsigned square_sides_of(loomora_point p, double half) {
    unsigned bits = 0;
    if (std::fabs(p.x + half) <= kToleranceMm)
        bits |= 1u;
    if (std::fabs(p.x - half) <= kToleranceMm)
        bits |= 2u;
    if (std::fabs(p.y + half) <= kToleranceMm)
        bits |= 4u;
    if (std::fabs(p.y - half) <= kToleranceMm)
        bits |= 8u;
    return bits;
}

// The outline of the square is drawn before its fill (spec 010, FR-009). The first steps, one per nail of the run, are
// the sides of the outline: each has both ends on one side of the square, each nail is the start of exactly one of them,
// and the last one returns to the start of the first.
void check_outline_first(const Outcome &o, double half) {
    const std::size_t nails = o.nails.size();
    REQUIRE(nails > 0u);
    REQUIRE(o.steps.size() > nails);
    std::vector<std::size_t> starts(nails, 0);
    for (std::size_t i = 0; i < nails; ++i) {
        const Step &s = o.steps[i];
        INFO("outline step " << i);
        REQUIRE(s.from < nails);
        REQUIRE(s.to < nails);
        CHECK(s.kind == "pattern");
        CHECK((square_sides_of(o.nails[s.from], half) & square_sides_of(o.nails[s.to], half)) != 0u);
        ++starts[s.from];
    }
    for (std::size_t k = 0; k < nails; ++k) {
        INFO("nail " << k);
        CHECK(starts[k] == 1u);
    }
    CHECK(o.steps[nails - 1].to == o.steps[0].from);
}

// A nail by its position in whole micrometres, and a string by the positions of its two ends (the smaller first).
typedef std::pair<std::int64_t, std::int64_t> Position;
typedef std::pair<Position, Position> Segment;

Position position_of(loomora_point p) { return Position(um_of(p.x), um_of(p.y)); }

// The strings of `pairs` (indices into `nails`) as segments between positions, sorted. The reference vectors number the
// nails by (x_um, y_um), while the placement numbers the nails of a hatching part as a pair (motif.hpp): the strings of
// both are compared by where their ends are, not by the number of the nail.
std::vector<Segment> segments_of(const std::vector<Pair> &pairs, const std::vector<loomora_point> &nails) {
    std::vector<Segment> out;
    for (std::size_t i = 0; i < pairs.size(); ++i) {
        REQUIRE(pairs[i].first < nails.size());
        REQUIRE(pairs[i].second < nails.size());
        const Position a = position_of(nails[static_cast<std::size_t>(pairs[i].first)]);
        const Position b = position_of(nails[static_cast<std::size_t>(pairs[i].second)]);
        out.push_back(a < b ? Segment(a, b) : Segment(b, a));
    }
    std::sort(out.begin(), out.end());
    return out;
}

// The string between two positions, its ends in the order of Position, as segments_of lists it.
Segment segment_between(loomora_point a, loomora_point b) {
    const Position pa = position_of(a), pb = position_of(b);
    return pa < pb ? Segment(pa, pb) : Segment(pb, pa);
}

// ---- triangulation properties (Q20) ----

// The points of `nails` that lie on the outline: on a ring of the shape, within the 1 um tolerance (R-13).
std::vector<loomora_point> outline_nails_of(const std::vector<Ring> &rings, const std::vector<loomora_point> &nails) {
    std::vector<loomora_point> out;
    for (std::size_t i = 0; i < nails.size(); ++i)
        if (distance_to_rings(rings, nails[i]) <= kToleranceMm)
            out.push_back(nails[i]);
    return out;
}

// The sides of the outline between `outline` nails: for each ring of the shape, its nails in the order along the ring and
// each consecutive pair, the last one with the first one. A side is a segment between two positions, sorted.
std::vector<Segment> outline_sides_of(const std::vector<Ring> &rings, const std::vector<loomora_point> &outline) {
    std::vector<std::vector<std::pair<double, loomora_point> > > by_ring(rings.size());
    for (std::size_t i = 0; i < outline.size(); ++i) {
        std::size_t best = 0;
        double best_distance = 1e300;
        for (std::size_t r = 0; r < rings.size(); ++r) {
            const double d = distance_to_rings(std::vector<Ring>(1, rings[r]), outline[i]);
            if (d < best_distance) {
                best_distance = d;
                best = r;
            }
        }
        by_ring[best].push_back(std::make_pair(arc_position(rings[best], outline[i]), outline[i]));
    }
    std::vector<Segment> sides;
    for (std::size_t r = 0; r < rings.size(); ++r) {
        std::vector<std::pair<double, loomora_point> > &on = by_ring[r];
        std::sort(on.begin(), on.end(),
                  [](const std::pair<double, loomora_point> &a, const std::pair<double, loomora_point> &b) {
                      return a.first < b.first;
                  });
        if (on.size() < 2)
            continue;
        for (std::size_t k = 0; k < on.size(); ++k) {
            const Position a = position_of(on[k].second);
            const Position b = position_of(on[(k + 1) % on.size()].second);
            sides.push_back(a < b ? Segment(a, b) : Segment(b, a));
        }
    }
    std::sort(sides.begin(), sides.end());
    sides.erase(std::unique(sides.begin(), sides.end()), sides.end());
    return sides;
}

// True when a circle through the nails ia and ib has no other nail strictly inside, by brute force over the nail set. A
// circle through a and b has its centre on the bisector, at the signed distance t from the middle m of a and b. In the
// frame of m, with u along a to b and v along the bisector, a nail p is strictly inside the circle when 2 v t is larger
// than u^2 + v^2 - h^2 (h is half the distance of a and b). A nail with v > 0 so bounds t from above by T, a nail with
// v < 0 bounds it from below by T, T = (u^2 + v^2 - h^2) / (2 v), and a nail on the line of a and b is inside for every t
// when it lies between them. A circle exists when the largest lower bound does not exceed the smallest upper bound.
// With `visible_only` the nails that the middle of the edge does not see inside the shape (across a hole or a concavity)
// are left out, which is the empty-circle rule of a constrained Delaunay triangulation (Triangle, switch p).
bool empty_circle_exists(const std::vector<Ring> &rings, const std::vector<loomora_point> &nails, std::size_t ia,
                         std::size_t ib, bool visible_only) {
    const double eps = 1e-6;
    const loomora_point a = nails[ia], b = nails[ib];
    const loomora_point m = point_of((a.x + b.x) / 2.0, (a.y + b.y) / 2.0);
    const double h = distance_mm(a, b) / 2.0;
    const double ex = (b.x - a.x) / (2.0 * h), ey = (b.y - a.y) / (2.0 * h);
    const double nx = -ey, ny = ex;
    double lower = -1e300, upper = 1e300;
    for (std::size_t k = 0; k < nails.size(); ++k) {
        if (k == ia || k == ib)
            continue;
        const loomora_point p = nails[k];
        if (visible_only && !segment_inside(rings, m, p))
            continue;
        const double u = (p.x - m.x) * ex + (p.y - m.y) * ey;
        const double v = (p.x - m.x) * nx + (p.y - m.y) * ny;
        if (std::fabs(v) < 1e-9) {
            if (std::fabs(u) < h - eps)
                return false;
            continue;
        }
        const double bound = (u * u + v * v - h * h) / (2.0 * v);
        if (v > 0.0)
            upper = std::min(upper, bound);
        else
            lower = std::max(lower, bound);
    }
    return lower <= upper + eps;
}

// What the minimum-angle check of a mesh found: the number of triangles it applied to and the smallest angle (degrees).
struct AngleStats {
    std::size_t triangles;
    double min_angle_deg;
    AngleStats() : triangles(0), min_angle_deg(180.0) {}
};

// The angle at p between the directions to q and to r, in degrees.
double angle_deg_at(loomora_point p, loomora_point q, loomora_point r) {
    const double ax = q.x - p.x, ay = q.y - p.y, bx = r.x - p.x, by = r.y - p.y;
    return std::atan2(std::fabs(ax * by - ay * bx), ax * bx + ay * by) * 180.0 / fx::kPi;
}

// The triangles whose three sides are all pattern strings and whose circumcircle has no other nail strictly inside, by
// brute force over the nail set, and the smallest angle among them.
AngleStats triangle_angles(const std::vector<loomora_point> &nails, const std::vector<Pair> &strings) {
    AngleStats stats;
    const std::size_t n = nails.size();
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
            if (!std::binary_search(strings.begin(), strings.end(), pair_of(i, j)))
                continue;
            for (std::size_t k = j + 1; k < n; ++k) {
                if (!std::binary_search(strings.begin(), strings.end(), pair_of(i, k)) ||
                    !std::binary_search(strings.begin(), strings.end(), pair_of(j, k)))
                    continue;
                const loomora_point a = nails[i], b = nails[j], c = nails[k];
                const double d = 2.0 * (a.x * (b.y - c.y) + b.x * (c.y - a.y) + c.x * (a.y - b.y));
                if (std::fabs(d) < 1e-9)
                    continue;
                const double a2 = a.x * a.x + a.y * a.y, b2 = b.x * b.x + b.y * b.y, c2 = c.x * c.x + c.y * c.y;
                const loomora_point centre =
                    point_of((a2 * (b.y - c.y) + b2 * (c.y - a.y) + c2 * (a.y - b.y)) / d,
                             (a2 * (c.x - b.x) + b2 * (a.x - c.x) + c2 * (b.x - a.x)) / d);
                const double r2 = (a.x - centre.x) * (a.x - centre.x) + (a.y - centre.y) * (a.y - centre.y);
                bool empty = true;
                for (std::size_t q = 0; q < n && empty; ++q) {
                    if (q == i || q == j || q == k)
                        continue;
                    const double dx = nails[q].x - centre.x, dy = nails[q].y - centre.y;
                    empty = dx * dx + dy * dy >= r2 * (1.0 - 1e-9);
                }
                if (!empty)
                    continue;
                ++stats.triangles;
                stats.min_angle_deg = std::min(stats.min_angle_deg, std::min(angle_deg_at(a, b, c),
                                                                             std::min(angle_deg_at(b, a, c),
                                                                                      angle_deg_at(c, a, b))));
            }
        }
    }
    return stats;
}

// The smallest corner angle of the rings of the shape, in degrees (the angle between the two sides at a vertex).
double smallest_corner_deg(const std::vector<Ring> &rings) {
    double smallest = 180.0;
    for (std::size_t r = 0; r < rings.size(); ++r) {
        const Ring &ring = rings[r];
        for (std::size_t i = 0; i < ring.size(); ++i)
            smallest = std::min(smallest, angle_deg_at(ring[i], ring[(i + ring.size() - 1) % ring.size()],
                                                       ring[(i + 1) % ring.size()]));
    }
    return smallest;
}

// The checks of a triangulation case (Q20). The interior nails and the interior strings of the fixture are not compared:
// the product places its interior nails as Poisson points that Triangle refines (research R-06), which the test cannot
// reproduce independently, whereas the fixture takes them from a jittered grid that the spec does not fix. What the
// fixture fixes, and what is compared exactly, are the outline nails (those on a ring of the shape) and the sides of the
// outline between them. The rest is checked as properties of the product output, by brute force, without Triangle:
// every pattern string is admissible and a Delaunay edge of the nail set, every outline side is a pattern string, and
// the triangles of the mesh keep a minimum angle.
void check_triangulation_case(const Scene &scene, const std::vector<loomora_point> &expected_nails,
                              const Outcome &o) {
    const std::vector<Ring> &rings = scene.rings;

    // 1. The outline nails of the product equal those of the fixture, as sets of positions.
    const std::vector<loomora_point> want_outline = outline_nails_of(rings, expected_nails);
    const std::vector<loomora_point> got_outline = outline_nails_of(rings, o.nails);
    std::vector<Position> want_positions, got_positions;
    for (std::size_t i = 0; i < want_outline.size(); ++i)
        want_positions.push_back(position_of(want_outline[i]));
    for (std::size_t i = 0; i < got_outline.size(); ++i)
        got_positions.push_back(position_of(got_outline[i]));
    std::sort(want_positions.begin(), want_positions.end());
    std::sort(got_positions.begin(), got_positions.end());
    CHECK(got_positions.size() == want_positions.size());
    CHECK(got_positions == want_positions);

    // 2. Every side of the outline of the fixture is a string of the run.
    const std::vector<Pair> strings = pattern_pairs(o);
    const std::vector<Segment> got_segments = segments_of(strings, o.nails);
    const std::vector<Segment> want_sides = outline_sides_of(rings, want_outline);
    for (std::size_t i = 0; i < want_sides.size(); ++i) {
        INFO("outline side " << i << " of the fixture");
        CHECK(std::binary_search(got_segments.begin(), got_segments.end(), want_sides[i]));
    }

    // 3a. Each string lies inside the shape or on its outline and is at least the minimum distance long.
    // 3b. Each string is a Delaunay edge of the nail set of the run: a circle through its two ends holds no other nail
    //     strictly inside. The empty-circle test is the exact one of empty_circle_exists. Triangle makes a constrained
    //     triangulation, so a nail that the middle of the string does not see inside the shape (across a hole or a
    //     concavity) is not counted when the plain test fails.
    for (std::size_t i = 0; i < strings.size(); ++i) {
        const loomora_point a = o.nails[static_cast<std::size_t>(strings[i].first)];
        const loomora_point b = o.nails[static_cast<std::size_t>(strings[i].second)];
        INFO("string " << i << " from " << a.x << "," << a.y << " to " << b.x << "," << b.y);
        CHECK(segment_inside(rings, a, b));
        CHECK(distance_mm(a, b) >= kMinDistanceMm - kToleranceMm);
        CHECK((empty_circle_exists(rings, o.nails, static_cast<std::size_t>(strings[i].first),
                                   static_cast<std::size_t>(strings[i].second), false) ||
               empty_circle_exists(rings, o.nails, static_cast<std::size_t>(strings[i].first),
                                   static_cast<std::size_t>(strings[i].second), true)));
    }

    // 3c. Every side of the outline between the outline nails of the run is a string of the run.
    const std::vector<Segment> got_sides = outline_sides_of(rings, got_outline);
    for (std::size_t i = 0; i < got_sides.size(); ++i) {
        INFO("outline side " << i << " of the run");
        CHECK(std::binary_search(got_segments.begin(), got_segments.end(), got_sides[i]));
    }

    // 3d. The triangles whose three sides are strings and whose circumcircle is empty have all their angles at least 20
    //     degrees (the angle bound of the refinement), unless a corner of the outline of the fixture is below 40 degrees.
    //     A case without such triangle passes: the count is in the report of the check.
    const double corner = smallest_corner_deg(rings);
    if (corner >= 40.0) {
        const AngleStats stats = triangle_angles(o.nails, strings);
        INFO("triangles checked for the minimum angle: " << stats.triangles << ", smallest angle " << stats.min_angle_deg);
        CHECK((stats.triangles == 0 || stats.min_angle_deg >= 20.0 - 0.01));
    }
}

// ---- refusals ----

struct Refusal {
    int32_t rc;
    std::string code;
    std::string reason;
    Refusal() : rc(0) {}
};

// The refusal of a request: loomora_path_job_create must refuse it, and the text of the refusal gives its code and reason.
// The C API gives the return code only, and loomora_path_validate has not the pixels of the target, so it cannot refuse
// what the shapes of the image decide (no_solid_shape, no_nail_in_shape, no_string_fits, the nails a run adds). The
// text comes from loomora_path_validate when it refuses, and else from the module function that loomora_path_job_create
// calls last, loomora::path::Job::create, which has the message buffer (the same request, the same target).
Refusal refusal_of(const Project &project, const std::string &request) {
    char msg[2048];
    std::memset(msg, 0, sizeof msg);
    Refusal refused;
    loomora_path_job *job = nullptr;
    refused.rc = loomora_path_job_create(project.handle, request.c_str(), &project.target[0], kSidePx, kSidePx,
                                         kAvailableBytes, &job);
    REQUIRE(refused.rc != 0);
    REQUIRE(job == nullptr);
    if (loomora_path_validate(project.handle, request.c_str(), kAvailableBytes, msg, sizeof msg) == 0) {
        std::unique_ptr<loomora::path::Job> created;
        REQUIRE(loomora::path::Job::create(*project.handle->reader, request.c_str(), request.size(), &project.target[0],
                                           kSidePx, kSidePx, kAvailableBytes, &created, msg, sizeof msg,
                                           nullptr) == refused.rc);
    }
    Document doc;
    json::parse_document(msg, std::strlen(msg), doc, kEntry);
    const Fields root(doc, kEntry, "");
    REQUIRE(root.string("status", 16) == "refused");
    refused.code = root.string("code", 64);
    refused.reason = root.string("reason", 512);
    return refused;
}

// The request must pass loomora_path_validate.
void require_valid(const Project &project, const std::string &request) {
    char msg[2048];
    std::memset(msg, 0, sizeof msg);
    REQUIRE(loomora_path_validate(project.handle, request.c_str(), kAvailableBytes, msg, sizeof msg) == 0);
}

// ---- reference vectors ----

void load_vectors(Document *doc) {
    std::ifstream in(VECTORS_010_JSON, std::ios::binary);
    REQUIRE(in.good());
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    json::parse_document(text.data(), text.size(), *doc, kEntry);
}

// The rings of a list of rings of the reference vectors: points as [x_um, y_um], returned in frame millimetres.
std::vector<Ring> rings_of(const Value &list, const char *path) {
    std::vector<Ring> rings;
    for (std::size_t r = 0; r < json::array_size(list, kEntry, path); ++r) {
        const Value &ring = json::array_item(list, r, kEntry, path);
        Ring points;
        for (std::size_t i = 0; i < json::array_size(ring, kEntry, path); ++i) {
            const Value &pt = json::array_item(ring, i, kEntry, path);
            points.push_back(point_of(static_cast<double>(whole_at(pt, 0)) / 1000.0,
                                      static_cast<double>(whole_at(pt, 1)) / 1000.0));
        }
        rings.push_back(points);
    }
    return rings;
}

// The images of the reference vectors by name: the outer rings first, then the holes (even-odd rule).
std::map<std::string, Scene> scenes_of(const Value &images) {
    REQUIRE(images.IsObject());
    std::map<std::string, Scene> scenes;
    for (Value::ConstMemberIterator m = images.MemberBegin(); m != images.MemberEnd(); ++m) {
        const std::string name = m->name.GetString();
        const Fields image(m->value, kEntry, "images." + name);
        std::vector<Ring> rings = rings_of(image.array("outer"), "outer");
        const std::size_t outer = rings.size();
        const std::vector<Ring> holes = rings_of(image.array("holes"), "holes");
        rings.insert(rings.end(), holes.begin(), holes.end());
        Scene scene = {name, rings, false, 255, outer};
        scenes.insert(std::make_pair(name, scene));
    }
    return scenes;
}

// The nails of a case as {"index", "x_um", "y_um"} objects, in index order, as frame millimetres.
std::vector<loomora_point> case_nails(const Value &list) {
    std::vector<loomora_point> nails;
    for (std::size_t i = 0; i < json::array_size(list, kEntry, "nails"); ++i) {
        const Fields nail(json::array_item(list, i, kEntry, "nails"), kEntry, "nails");
        REQUIRE(nail.u64("index") == i);
        nails.push_back(point_of(nail.number("x_um") / 1000.0, nail.number("y_um") / 1000.0));
    }
    return nails;
}

} // namespace

// ---- T024: the reference vectors ----

// The triangulation cases do not compare the interior nails and the interior strings of the fixture. The product places
// them as Poisson points that Triangle refines (research R-06), which cannot be reproduced independently, while the
// fixture takes them from a jittered grid that the spec does not fix. Those cases compare the outline nails and the
// outline sides exactly and check the other properties of the output (check_triangulation_case, decision Q20).
TEST_CASE("test_vector_matches_reference_vectors", "[path]") {
    Document vectors;
    load_vectors(&vectors);
    const Fields root(vectors, kEntry, "");
    const std::map<std::string, Scene> scenes = scenes_of(root.get("images"));
    const Value &cases = root.array("cases");
    fstest::ScratchDir dir("vector-run-vectors");
    for (std::size_t c = 0; c < json::array_size(cases, kEntry, "cases"); ++c) {
        const Fields entry(json::array_item(cases, c, kEntry, "cases"), kEntry, "cases");
        const std::string id = entry.string("id", 64);
        const std::string pattern = entry.string("pattern", 32);
        const std::string layout = entry.string("layout", 16);
        const std::map<std::string, Scene>::const_iterator found =
            scenes.find(entry.string("image", 64));
        INFO("case " << id);
        REQUIRE(found != scenes.end());
        const Scene &scene = found->second;
        const std::string members = members_text(entry.get("parameters"));
        const std::vector<loomora_point> expected_nails = case_nails(entry.get("nails"));

        // A motif layout is placed from the motif of the case. A contour layout (the Eulerian path) holds the nails of
        // the case as written.
        Setup setup(scene);
        REQUIRE((layout == "motif" || layout == "contour"));
        if (layout == "motif") {
            setup.motif = motif_text(pattern, members);
        } else {
            for (std::size_t i = 0; i < expected_nails.size(); ++i)
                setup.contour.push_back(nail_at(static_cast<std::uint32_t>(i), expected_nails[i]));
        }
        std::unique_ptr<Project> project = make_project(setup, dir.file(id + ".loomora"));

        // The triangulation cases of a motif layout: the interior nails and strings of the fixture are not compared, the
        // outline is, and the rest is checked as properties of the output (check_triangulation_case, decision Q20).
        if (pattern == "triangulation" && layout == "motif") {
            Request triangulation;
            triangulation.fill = pattern;
            if (!members.empty())
                triangulation.object = object_text(pattern, members);
            std::unique_ptr<Run> triangulated = run_to_end(*project, request_text(project->ids, triangulation));
            CHECK(triangulated->outcome.stop_reason == 6);
            CHECK(triangulated->outcome.added.empty());
            check_triangulation_case(scene, expected_nails, triangulated->outcome);
            check_outcome(triangulated->outcome, scene.rings);
            continue;
        }

        // The layout nails are the nails of the vectors, at the same positions (T044). The number of a nail is not
        // compared: the vectors number the nails by (x_um, y_um), the placement keeps the two ends of a part together.
        REQUIRE(project->nails.size() == expected_nails.size());
        {
            std::vector<Position> got_positions, want_positions;
            for (std::size_t i = 0; i < project->nails.size(); ++i) {
                got_positions.push_back(Position(um_of(project->nails[i].x), um_of(project->nails[i].y)));
                want_positions.push_back(position_of(expected_nails[i]));
            }
            std::sort(got_positions.begin(), got_positions.end());
            std::sort(want_positions.begin(), want_positions.end());
            for (std::size_t i = 0; i < got_positions.size(); ++i) {
                CHECK(got_positions[i].first == want_positions[i].first);
                CHECK(got_positions[i].second == want_positions[i].second);
            }
        }

        std::vector<Pair> expected;
        const Value &strings = entry.array("strings");
        for (std::size_t s = 0; s < json::array_size(strings, kEntry, "strings"); ++s) {
            const Value &pair = json::array_item(strings, s, kEntry, "strings");
            expected.push_back(pair_of(static_cast<std::uint64_t>(whole_at(pair, 0)),
                                       static_cast<std::uint64_t>(whole_at(pair, 1))));
        }
        const std::vector<Segment> expected_segments = segments_of(expected, expected_nails);

        Request request;
        request.fill = pattern;
        if (!members.empty())
            request.object = object_text(pattern, members);
        std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, request));
        CHECK(run->outcome.stop_reason == 6);
        CHECK(run->outcome.added.empty());
        CHECK(segments_of(pattern_pairs(run->outcome), run->outcome.nails) == expected_segments);
        check_outcome(run->outcome, scene.rings);
    }
}

TEST_CASE("test_contour_run_leaves_layout_unchanged", "[path]") {
    fstest::ScratchDir dir("vector-run-unchanged");
    const std::string file = dir.file("contour.loomora");
    std::unique_ptr<Project> project = contour_project(file, kContourNails, 0.0);
    const std::string before = read_file(file);
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    CHECK(read_file(file) == before);
    CHECK(loomora_layout_nail_count(project->handle, project->ids.layout) == static_cast<int64_t>(kContourNails));
    check_outcome(run->outcome, square_scene(kSquareHalfMm).rings);
}

TEST_CASE("test_contour_run_returns_added_nails", "[path]") {
    fstest::ScratchDir dir("vector-run-added");
    const Scene scene = square_scene(kSquareHalfMm);
    std::unique_ptr<Project> project = contour_project(dir.file("added.loomora"), kContourNails, 0.0);
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    const Outcome &o = run->outcome;
    REQUIRE(!o.added.empty());
    for (std::size_t k = 0; k < o.added.size(); ++k) {
        CHECK(o.added[k] == static_cast<std::uint64_t>(kContourNails + k));
        const loomora_point p = o.nails[o.added[k]];
        INFO("added nail " << o.added[k]);
        CHECK(inside_or_on(scene.rings, p));
        for (std::size_t i = 0; i < kContourNails; ++i)
            CHECK(distance_mm(p, o.nails[i]) >= kMinDistanceMm - kToleranceMm);
    }
    for (std::size_t s = 0; s < o.steps.size(); ++s) {
        const std::uint64_t ends[2] = {o.steps[s].from, o.steps[s].to};
        for (int e = 0; e < 2; ++e) {
            if (ends[e] >= kContourNails)
                CHECK(std::find(o.added.begin(), o.added.end(), ends[e]) != o.added.end());
        }
    }
    check_outcome(o, scene.rings);
}

// The owner rule of every placement: a contour-run candidate closer than the minimum distance to
// the support edge is not kept. The right side of the shape lies 1 mm from the support edge, so no
// nail is added on it. The other sides are clear, so the run still draws strings.
TEST_CASE("test_contour_run_refuses_candidate_on_support_edge", "[path]") {
    fstest::ScratchDir dir("vector-run-support-edge");
    const Scene scene = solid_scene(
        "near-edge", std::vector<Ring>(1, box_ring(-kClearSquareHalfMm, -kClearSquareHalfMm,
                                                   kEdgeSquareHalfMm, kClearSquareHalfMm)));
    Setup setup(scene);
    setup.contour = ring_nails(square_ring(kSquareHalfMm), kContourNails, 0.0);
    std::unique_ptr<Project> project = make_project(setup, dir.file("support-edge.loomora"));
    std::unique_ptr<Run> run =
        run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    const Outcome &o = run->outcome;
    REQUIRE(!o.added.empty());
    for (std::size_t k = 0; k < o.added.size(); ++k) {
        const loomora_point p = o.nails[o.added[k]];
        INFO("added nail " << o.added[k]);
        const double edge_mm = kFrameHalfMm - std::max(std::fabs(p.x), std::fabs(p.y));
        CHECK(edge_mm >= kMinDistanceMm - kToleranceMm);
    }
    CHECK(o.left_out > 0);
    check_outcome(o, scene.rings);
}

// A candidate at least the minimum distance from the support edge is kept. The shape lies 3 mm
// from the edge, so its candidates are kept.
TEST_CASE("test_contour_run_keeps_candidate_clear_of_support_edge", "[path]") {
    fstest::ScratchDir dir("vector-run-clear-edge");
    const Scene scene = square_scene(kClearSquareHalfMm);
    Setup setup(scene);
    setup.contour = ring_nails(square_ring(kSquareHalfMm), kContourNails, 0.0);
    std::unique_ptr<Project> project = make_project(setup, dir.file("clear-edge.loomora"));
    std::unique_ptr<Run> run =
        run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    const Outcome &o = run->outcome;
    REQUIRE(!o.added.empty());
    for (std::size_t k = 0; k < o.added.size(); ++k) {
        const loomora_point p = o.nails[o.added[k]];
        INFO("added nail " << o.added[k]);
        const double edge_mm = kFrameHalfMm - std::max(std::fabs(p.x), std::fabs(p.y));
        CHECK(edge_mm >= kMinDistanceMm - kToleranceMm);
    }
    check_outcome(o, scene.rings);
}

// The owner rule of every placement, for the Eulerian path: a layout nail closer than the minimum
// distance to the support edge is refused. This nail lies 1 mm from the edge, so the outline is
// cut there: the nail and the two strings that end on it are left out, and the outline goes on
// from the nail before it to the nail after it with a joining string.
TEST_CASE("test_eulerian_refuses_nail_on_support_edge", "[path]") {
    fstest::ScratchDir dir("vector-run-eulerian-edge");
    const Scene scene = eulerian_box_scene();
    Setup setup(scene);
    setup.contour = box_nails(point_of(49.0, 0.0));
    std::unique_ptr<Project> project = make_project(setup, dir.file("eulerian-edge.loomora"));
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, eulerian_request()));
    const Outcome &o = run->outcome;
    const Position refused = position_of(point_of(49.0, 0.0));
    CHECK(o.stop_reason == 6);
    CHECK(o.added.empty());
    CHECK(o.left_out == 2);
    CHECK(o.added_strings == 1);
    for (std::size_t i = 0; i < o.steps.size(); ++i) {
        INFO("step " << i);
        CHECK(position_of(o.nails[static_cast<std::size_t>(o.steps[i].from)]) != refused);
        CHECK(position_of(o.nails[static_cast<std::size_t>(o.steps[i].to)]) != refused);
    }
    std::vector<Segment> want;
    want.push_back(segment_between(point_of(-20.0, 20.0), point_of(20.0, 20.0)));
    want.push_back(segment_between(point_of(20.0, -20.0), point_of(-20.0, -20.0)));
    want.push_back(segment_between(point_of(-20.0, -20.0), point_of(-20.0, 20.0)));
    std::sort(want.begin(), want.end());
    CHECK(segments_of(pattern_pairs(o), o.nails) == want);
    check_outcome(o, scene.rings);
}

// A layout nail at least the minimum distance from the support edge is kept. This nail lies
// 2.5 mm from the edge, so the outline is walked as before: one string per side of the box, none
// left out and no joining string.
TEST_CASE("test_eulerian_keeps_nail_clear_of_support_edge", "[path]") {
    fstest::ScratchDir dir("vector-run-eulerian-clear");
    const Scene scene = eulerian_box_scene();
    Setup setup(scene);
    setup.contour = box_nails(point_of(47.5, 20.0));
    std::unique_ptr<Project> project = make_project(setup, dir.file("eulerian-clear.loomora"));
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, eulerian_request()));
    const Outcome &o = run->outcome;
    CHECK(o.stop_reason == 6);
    CHECK(o.left_out == 0);
    CHECK(o.added_strings == 0);
    CHECK(o.steps.size() == 5);
    std::vector<Segment> want;
    want.push_back(segment_between(point_of(-20.0, 20.0), point_of(20.0, 20.0)));
    want.push_back(segment_between(point_of(20.0, 20.0), point_of(47.5, 20.0)));
    want.push_back(segment_between(point_of(47.5, 20.0), point_of(20.0, -20.0)));
    want.push_back(segment_between(point_of(20.0, -20.0), point_of(-20.0, -20.0)));
    want.push_back(segment_between(point_of(-20.0, -20.0), point_of(-20.0, 20.0)));
    std::sort(want.begin(), want.end());
    CHECK(segments_of(pattern_pairs(o), o.nails) == want);
    check_outcome(o, scene.rings);
}

// The value needs the layer count of the reference image (ADR 0039 point 4). This case checks the scope of the error
// (FR-011): the pixels outside the shape do not count, so two images that differ only outside give the same error.
TEST_CASE("test_residual_error_is_transmittance_error", "[path]") {
    fstest::ScratchDir dir("vector-run-residual");
    const Scene white = square_scene(kSquareHalfMm);
    Scene grey = white;
    grey.outside = 128;
    const Scene scenes[2] = {white, grey};
    const char *names[2] = {"white.loomora", "grey.loomora"};
    double residual[2] = {0.0, 0.0};
    for (int k = 0; k < 2; ++k) {
        Setup setup(scenes[k]);
        setup.motif = hatching_motif(45.0, 5.0);
        std::unique_ptr<Project> project = make_project(setup, dir.file(names[k]));
        std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
        residual[k] = run->outcome.residual_pct;
        CHECK(residual[k] >= 0.0);
        CHECK(residual[k] <= 100.0);
        check_outcome(run->outcome, scenes[k].rings);
    }
    CHECK(residual[0] == residual[1]);
}

TEST_CASE("test_step_records_winding_and_spool", "[path]") {
    fstest::ScratchDir dir("vector-run-winding");
    const std::string file = dir.file("winding.loomora");
    std::unique_ptr<Project> project = hatching_project(file);
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    const Outcome &o = run->outcome;
    REQUIRE(!o.steps.empty());
    for (std::size_t i = 0; i < o.steps.size(); ++i) {
        CHECK((o.steps[i].winding == 0.0 || o.steps[i].winding == 1.0));
        CHECK(o.steps[i].spool == project->ids.spool);
    }

    // The job reports each step with its rotation (the winding) and the index of its spool in the request.
    const std::size_t count = o.steps.size();
    REQUIRE(loomora_path_job_step_count(run->job) == static_cast<int64_t>(count));
    std::vector<loomora_step> job_steps(count);
    REQUIRE(loomora_path_job_read_steps(run->job, 0, count, &job_steps[0]) == static_cast<int64_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        CHECK(static_cast<double>(job_steps[i].rotation) == o.steps[i].winding);
        CHECK(job_steps[i].spool_index == 0u);
    }

    // Stored in the project, saved and reopened: the same values come back (FR-010).
    loomora_editor *raw = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_editor_open_path(file.c_str(), nullptr, nullptr, &raw, &report) == 0);
    loomora_report_free(report);
    EditorPtr editor(raw, loomora_editor_close);
    const Bytes thumb = fx::make_gradient_png(64, 64);
    uint32_t result_id = 0;
    INFO("the result object of the job: " << run->text);
    REQUIRE(loomora_editor_add_result(editor.get(), run->text.c_str(), &job_steps[0], count, &thumb[0], thumb.size(),
                                      nullptr, &result_id) == 0);
    const std::string stored = dir.file("winding-stored.loomora");
    REQUIRE(fx::save_project(editor.get(), stored.c_str()) == 0);
    editor.reset();
    Project reopened;
    open_into(stored, &reopened);
    REQUIRE(loomora_result_step_count(reopened.handle, result_id) == static_cast<int64_t>(count));
    std::vector<loomora_step> back(count);
    REQUIRE(loomora_result_read_steps(reopened.handle, result_id, 0, count, &back[0]) == static_cast<int64_t>(count));
    for (std::size_t i = 0; i < count; ++i) {
        CHECK(back[i].nail == job_steps[i].nail);
        CHECK(back[i].rotation == job_steps[i].rotation);
        CHECK(back[i].spool_index == job_steps[i].spool_index);
    }
}

// Progress reports carry the counts of the result (FR-016): after each line, the lines and the length of the report equal
// the steps recorded so far, and the last report equals the result.
TEST_CASE("test_progress_carries_result_counts", "[path]") {
    fstest::ScratchDir dir("vector-run-progress");
    std::unique_ptr<Project> project = hatching_project(dir.file("progress.loomora"));
    std::unique_ptr<Run> run = create_run(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    Seen seen;
    double previous_length = 0.0;
    for (int calls = 0; calls < kMaxCalls; ++calls) {
        const loomora_path_progress before = progress_of(run->job);
        if (before.phase == 2 || before.phase == 3)
            break;
        REQUIRE(loomora_path_job_advance(run->job, 1, record_done, &seen) == 0);
        const loomora_path_progress now = progress_of(run->job);
        CHECK(now.lines == static_cast<std::uint64_t>(loomora_path_job_step_count(run->job)));
        if (!seen.done.empty())
            CHECK(seen.done.back() == now.lines);
        CHECK(now.length_mm >= previous_length);
        previous_length = now.length_mm;
    }
    const loomora_path_progress last = progress_of(run->job);
    read_run(run.get(), project->nails);
    const Outcome &o = run->outcome;
    CHECK(last.lines == o.line_count);
    CHECK(std::fabs(last.length_mm - o.length_m * 1000.0) <= kToleranceMm * static_cast<double>(o.steps.size() + 1));
    check_outcome(o, square_scene(kSquareHalfMm).rings);
}

// A generated nail closer than the layout minimum distance to a layout nail is not added, and the string that needs it is
// left out (FR-019 b, FR-008). The layout is shifted so that one of its nails lies 1 mm from an end of a hatching line.
TEST_CASE("test_close_generated_nail_string_left_out", "[path]") {
    fstest::ScratchDir dir("vector-run-left-out");
    // 20 nails on the outline, 10 mm apart: a generated nail may lie 2 mm or more from a layout nail on 60 percent of the
    // outline, so that lines are drawn besides the one that is left out. At 5 mm apart no generated nail has room.
    const std::uint32_t layout_nails = 20;
    const double spacing_mm = 200.0 / layout_nails;
    const Ring ring = square_ring(kSquareHalfMm);
    const loomora_point end = hatching_line_end(kSquareHalfMm, 2.5, 45.0);
    const double offset = std::fmod(arc_position(ring, end) + 1.0, spacing_mm);
    std::unique_ptr<Project> project = contour_project(dir.file("left-out.loomora"), layout_nails, offset);
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    const Outcome &o = run->outcome;
    CHECK(o.left_out >= 1);
    for (std::size_t k = 0; k < o.added.size(); ++k) {
        for (std::size_t i = 0; i < layout_nails; ++i)
            CHECK(distance_mm(o.nails[o.added[k]], o.nails[i]) >= kMinDistanceMm - kToleranceMm);
    }
    check_outcome(o, square_scene(kSquareHalfMm).rings);
}

// ---- T047: refusals of a vector run ----

TEST_CASE("test_gpu_engine_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-gpu");
    std::unique_ptr<Project> project = hatching_project(dir.file("gpu.loomora"));
    Request request = hatching_request(45.0, 5.0);
    request.engine = "gpu";
    const Refusal refused = refusal_of(*project, request_text(project->ids, request));
    CHECK(refused.code == "gpu_engine");
    CHECK(refused.reason == "vector runs on the CPU only");
    const char *engines[2] = {"auto", "cpu"};
    for (int k = 0; k < 2; ++k) {
        INFO("engine " << engines[k]);
        request.engine = engines[k];
        require_valid(*project, request_text(project->ids, request));
    }
}

TEST_CASE("test_photograph_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-photo");
    Scene photo = square_scene(kSquareHalfMm);
    photo.photograph = true;
    Setup setup(photo);
    setup.motif = hatching_motif(45.0, 5.0);
    std::unique_ptr<Project> project = make_project(setup, dir.file("photo.loomora"));
    const Refusal refused = refusal_of(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    CHECK(refused.code == "not_solid_shapes");
    CHECK(refused.reason == "the image is not solid shapes");
}

TEST_CASE("test_parameter_mismatch_names_parameter", "[path]") {
    fstest::ScratchDir dir("vector-run-mismatch");
    std::unique_ptr<Project> project = hatching_project(dir.file("mismatch.loomora"));
    const Refusal refused = refusal_of(*project, request_text(project->ids, hatching_request(30.0, 5.0)));
    CHECK(refused.code == "parameter_mismatch");
    CHECK(refused.reason == "the motif was made with angle_deg = 45, the run asks for 30: make a new motif in Compute nails");
}

TEST_CASE("test_motif_of_other_pattern_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-other");
    std::unique_ptr<Project> project = hatching_project(dir.file("other.loomora"));
    Request request;
    request.fill = "triangulation";
    request.object = object_text("triangulation", "\"spacing_mm\":10");
    const Refusal refused = refusal_of(*project, request_text(project->ids, request));
    CHECK(refused.code == "motif_of_other_pattern");
    CHECK(refused.reason == "fill_pattern: the request fills with triangulation, but the layout " +
                                u_text(project->ids.layout) + " has the motif hatching");
}

TEST_CASE("test_eulerian_layout_accepts_eulerian_run", "[path]") {
    // The layout holds an Eulerian motif and the run asks for the Eulerian path: no pattern
    // mismatch.
    fstest::ScratchDir dir("vector-run-eulerian-layout");
    Setup setup(square_scene(kSquareHalfMm));
    setup.motif = motif_text("eulerian_path", "\"spacing_mm\":5");
    std::unique_ptr<Project> project = make_project(setup, dir.file("eulerian-layout.loomora"));
    require_valid(*project, request_text(project->ids, eulerian_request()));
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, eulerian_request()));
    CHECK_FALSE(run->outcome.steps.empty());
}

TEST_CASE("test_eulerian_layout_refuses_hatching_run", "[path]") {
    // The layout holds an Eulerian motif and the run asks for hatching: refused, naming both
    // patterns.
    fstest::ScratchDir dir("vector-run-eulerian-layout-other");
    Setup setup(square_scene(kSquareHalfMm));
    setup.motif = motif_text("eulerian_path", "\"spacing_mm\":5");
    std::unique_ptr<Project> project =
        make_project(setup, dir.file("eulerian-layout-other.loomora"));
    const Refusal refused =
        refusal_of(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    CHECK(refused.code == "motif_of_other_pattern");
    CHECK(refused.reason == "fill_pattern: the request fills with hatching, but the layout " +
                                u_text(project->ids.layout) + " has the motif eulerian_path");
}

TEST_CASE("test_pattern_not_vector_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-none");
    std::unique_ptr<Project> project = hatching_project(dir.file("none.loomora"));
    Request request;
    request.fill = "none";
    const Refusal refused = refusal_of(*project, request_text(project->ids, request));
    CHECK(refused.code == "pattern_not_vector");
    CHECK(refused.reason == "fill_pattern none is not a vector pattern: choose hatching, triangulation, polygonal_patterns or eulerian_path");
}

TEST_CASE("test_no_solid_shape_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-blank");
    Setup setup(solid_scene("blank", std::vector<Ring>()));
    setup.contour = ring_nails(square_ring(kSquareHalfMm), kContourNails, 0.0);
    std::unique_ptr<Project> project = make_project(setup, dir.file("blank.loomora"));
    const Refusal refused = refusal_of(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    CHECK(refused.code == "no_solid_shape");
    CHECK(refused.reason == "no solid shape lies in the layout");
}

TEST_CASE("test_no_nail_in_shape_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-outside");
    Setup setup(square_scene(kSquareHalfMm));
    setup.contour = circle_nails(45.0, 12); // every nail lies outside the 50 mm square
    std::unique_ptr<Project> project = make_project(setup, dir.file("outside.loomora"));
    const Refusal refused = refusal_of(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    CHECK(refused.code == "no_nail_in_shape");
    CHECK(refused.reason == "no nail of the layout lies in the shape");
}

TEST_CASE("test_start_nail_missing_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-start");
    std::unique_ptr<Project> project = hatching_project(dir.file("start.loomora"));
    Request request = hatching_request(45.0, 5.0);
    request.start_nail = "999";
    const Refusal refused = refusal_of(*project, request_text(project->ids, request));
    CHECK(refused.code == "start_nail_missing");
    CHECK(refused.reason == "start nail 999 is not a nail of the layout");
}

TEST_CASE("test_no_string_fits_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-fits");
    std::unique_ptr<Project> project = contour_project(dir.file("fits.loomora"), kContourNails, 0.0);
    const Refusal refused = refusal_of(*project, request_text(project->ids, hatching_request(45.0, 100.0)));
    CHECK(refused.code == "no_string_fits");
    CHECK(refused.reason == "no string of the pattern fits the shape: no line of hatching crosses the shape at this step");
}

TEST_CASE("test_run_step_below_diameter_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-diameter");
    Setup setup(square_scene(kSquareHalfMm));
    setup.motif = hatching_motif(45.0, 2.0);
    setup.diameter_mm = 3.0;
    std::unique_ptr<Project> project = make_project(setup, dir.file("diameter.loomora"));
    const Refusal refused = refusal_of(*project, request_text(project->ids, hatching_request(45.0, 2.0)));
    CHECK(refused.code == "step_below_string_diameter");
    CHECK(refused.reason.find("spool string diameter") != std::string::npos);
}

TEST_CASE("test_run_nail_cap_exceeded_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-cap");
    Setup setup(square_scene(kSquareHalfMm));
    setup.contour = ring_nails(square_ring(kSquareHalfMm), kContourNails, 0.0);
    setup.max_nails = kContourNails; // the run adds nails, so the layout plus the added nails is above the cap
    std::unique_ptr<Project> project = make_project(setup, dir.file("cap.loomora"));
    const Refusal refused = refusal_of(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    CHECK(refused.code == "nail_cap_exceeded");
    CHECK(refused.reason.find("40") != std::string::npos);
}

TEST_CASE("test_run_foreign_member_refused", "[path]") {
    fstest::ScratchDir dir("vector-run-foreign");
    std::unique_ptr<Project> project = hatching_project(dir.file("foreign.loomora"));
    Request request = hatching_request(45.0, 5.0);
    request.extra = "\"pairing\":\"greedy_local\",";
    const Refusal refused = refusal_of(*project, request_text(project->ids, request));
    CHECK(refused.code == "foreign_member");
    CHECK(refused.reason == "pairing is not a member of hatching");
}

// ---- T056: the run to its end, and the stop reasons ----

TEST_CASE("test_pattern_complete_reports_6", "[path]") {
    fstest::ScratchDir dir("vector-run-complete");
    std::unique_ptr<Project> project = hatching_project(dir.file("complete.loomora"));
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    const Outcome &o = run->outcome;
    CHECK(o.stop_reason == 6);
    // Each corner of the square holds a corner nail on the outline, and no hatching part takes it. A part that cuts a
    // corner now joins two nails that are not consecutive on the outline, so no string is drawn twice (FR-009).
    CHECK(o.duplicated == 0u);
    // The hatching of the 50 mm square has 14 parts, and the zigzag joins them with 13 joining strings (O-6, R-05).
    CHECK(o.added_strings == 13u);
    CHECK(o.left_out == 0u);
    check_outcome(o, square_scene(kSquareHalfMm).rings);
}

// The outline of a solid shape is drawn before its hatching (owner's request): the first steps go round the whole
// outline, every layout nail once, and the zigzag of the hatching follows from where the outline ends.
TEST_CASE("test_hatching_wraps_outline_before_fill", "[path]") {
    fstest::ScratchDir dir("vector-run-wrap");
    std::unique_ptr<Project> project = hatching_project(dir.file("wrap.loomora"));
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    const Outcome &o = run->outcome;
    CHECK(o.nails.size() == project->nails.size());
    check_outline_first(o, kSquareHalfMm);
    check_outcome(o, square_scene(kSquareHalfMm).rings);
}

// The same on a contour layout: the nails of the outline are the layout nails and the nails the run added.
TEST_CASE("test_contour_hatching_wraps_outline_before_fill", "[path]") {
    fstest::ScratchDir dir("vector-run-wrap-contour");
    std::unique_ptr<Project> project = contour_project(dir.file("wrap-contour.loomora"), kContourNails, 0.0);
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, hatching_request(45.0, 5.0)));
    const Outcome &o = run->outcome;
    REQUIRE(!o.added.empty());
    CHECK(o.nails.size() == kContourNails + o.added.size());
    check_outline_first(o, kSquareHalfMm);
    check_outcome(o, square_scene(kSquareHalfMm).rings);
}

// The 50 mm square with the hatching motif of `plain` (saved in `plain_file`) and one more layout nail flagged as a corner,
// saved to `file` and opened. The nail sits on the bottom side of the square, half way between the two nails of that side
// that lie furthest apart. Every hatching line is at least 2.5 mm from it, so it blocks no string either.
std::unique_ptr<Project> corner_project(const std::string &plain_file, const Project &plain, const std::string &file) {
    std::vector<double> along;
    for (std::size_t i = 0; i < plain.nails.size(); ++i)
        if (std::fabs(plain.nails[i].y + kSquareHalfMm) <= kToleranceMm)
            along.push_back(plain.nails[i].x);
    REQUIRE(along.size() >= 2u);
    std::sort(along.begin(), along.end());
    double widest = -1.0, at = 0.0;
    for (std::size_t i = 0; i + 1 < along.size(); ++i) {
        if (along[i + 1] - along[i] > widest) {
            widest = along[i + 1] - along[i];
            at = (along[i] + along[i + 1]) / 2.0;
        }
    }
    const loomora_point corner = point_of(fx::round3(at), -kSquareHalfMm);
    std::uint32_t highest = 0;
    for (std::size_t i = 0; i < plain.nails.size(); ++i)
        highest = std::max(highest, static_cast<std::uint32_t>(plain.nails[i].id));
    const std::uint32_t id = highest + 1;

    // The flagged nail is read from a nails.json text by the codec: the C API has no flag for a corner nail.
    const std::string text = "{\"nails\":[{\"id\":" + u_text(id) + ",\"x\":" + g_text(corner.x) + ",\"y\":" + g_text(corner.y) +
                             ",\"diameter\":2,\"kind\":\"boundary\",\"corner\":true}]}";
    json::MemoryByteReader reader(text.data(), text.size());
    model::NailTable extra(false);
    codec::read_nails(reader, false, extra, "corner.json", 1);

    loomora_editor *raw = nullptr;
    loomora_report *report = nullptr;
    REQUIRE(loomora_editor_open_path(plain_file.c_str(), nullptr, nullptr, &raw, &report) == 0);
    loomora_report_free(report);
    REQUIRE(raw != nullptr);
    EditorPtr handle(raw, loomora_editor_close);
    const model::NailTable &old = handle->editor.layout_nails(plain.ids.layout);
    model::NailTable table(false);
    table.reserve(old.size() + 1);
    for (std::size_t i = 0; i < old.size(); ++i)
        table.add(old.get(i));
    table.add(extra.get(0));
    handle->editor.replace_layout_nails(plain.ids.layout, table, true);
    REQUIRE(fx::save_project(handle.get(), file.c_str()) == 0);
    handle.reset();

    std::unique_ptr<Project> flagged(new Project());
    open_into(file, flagged.get());
    flagged->ids = plain.ids;
    flagged->nails = plain.nails;
    flagged->nails.push_back(nail_at(id, corner));
    flagged->ids.nails = static_cast<std::uint32_t>(flagged->nails.size());
    flagged->target = plain.target;
    return flagged;
}

// The strings of a run after its outline (the first steps, one per nail of the run, see check_outline_first), as segments
// between positions, sorted.
std::vector<Segment> hatching_segments(const Outcome &o) {
    std::vector<Pair> pairs;
    for (std::size_t i = o.nails.size(); i < o.steps.size(); ++i)
        if (o.steps[i].kind == "pattern")
            pairs.push_back(pair_of(o.steps[i].from, o.steps[i].to));
    return segments_of(pairs, o.nails);
}

// A nail flagged as a corner takes no part in the hatching: the strings after the outline are those of the run without it.
// The outline keeps it, and its two outline strings lie on the bottom side of the square.
TEST_CASE("test_corner_nail_takes_no_part_in_hatching", "[path]") {
    fstest::ScratchDir dir("vector-run-corner");
    const std::string plain_file = dir.file("corner-plain.loomora");
    std::unique_ptr<Project> plain = hatching_project(plain_file);
    std::unique_ptr<Project> flagged = corner_project(plain_file, *plain, dir.file("corner-flagged.loomora"));
    const Request request = hatching_request(45.0, 5.0);
    std::unique_ptr<Run> plain_run = run_to_end(*plain, request_text(plain->ids, request));
    std::unique_ptr<Run> flagged_run = run_to_end(*flagged, request_text(flagged->ids, request));
    const Outcome &o = flagged_run->outcome;
    const std::vector<Ring> rings = square_scene(kSquareHalfMm).rings;
    CHECK(o.nails.size() == plain_run->outcome.nails.size() + 1u);
    check_outline_first(o, kSquareHalfMm);
    check_outline_first(plain_run->outcome, kSquareHalfMm);
    check_outcome(o, rings);
    check_outcome(plain_run->outcome, rings);

    // The corner nail is the last nail of the run. The pattern strings with it as an end are its two outline strings.
    const std::uint64_t corner = o.nails.size() - 1;
    std::size_t touching = 0;
    for (std::size_t i = 0; i < o.steps.size(); ++i) {
        const Step &s = o.steps[i];
        if (s.kind != "pattern" || (s.from != corner && s.to != corner))
            continue;
        ++touching;
        CHECK((square_sides_of(o.nails[s.from], kSquareHalfMm) & square_sides_of(o.nails[s.to], kSquareHalfMm) & 4u) != 0u);
    }
    CHECK(touching == 2u);
    CHECK(!hatching_segments(o).empty());
    CHECK(hatching_segments(o) == hatching_segments(plain_run->outcome));
}

// Stop keeps exactly the strings drawn before it took effect: the steps of the stopped run are the first steps of the
// full run. The callback uses no clock (T056).
TEST_CASE("test_stop_keeps_strings_drawn", "[path]") {
    fstest::ScratchDir dir("vector-run-stop");
    std::unique_ptr<Project> project = hatching_project(dir.file("stop.loomora"));
    const std::string request = request_text(project->ids, hatching_request(45.0, 5.0));
    std::unique_ptr<Run> full = run_to_end(*project, request);
    const std::uint32_t k = GENERATE(1u, 4u, 9u);
    INFO("stop after line " << k);
    std::unique_ptr<Run> stopped = create_run(*project, request);
    StopAt stop;
    stop.lines = k;
    REQUIRE(loomora_path_job_advance(stopped->job, kGenerousLines, stop_at_lines, &stop) == LOOMORA_ERR_CANCELLED);
    const loomora_path_progress p = progress_of(stopped->job);
    CHECK(p.phase == 3);
    CHECK(p.stop_reason == 5);
    CHECK(p.lines == k);
    read_run(stopped.get(), project->nails);
    const Outcome &o = stopped->outcome;
    CHECK(o.stop_reason == 5);
    REQUIRE(o.steps.size() == k);
    for (std::size_t i = 0; i < o.steps.size(); ++i)
        CHECK(same_step(o.steps[i], full->outcome.steps[i]));
    check_outcome(o, square_scene(kSquareHalfMm).rings);
}

TEST_CASE("test_same_input_same_sequence", "[path]") {
    fstest::ScratchDir dir("vector-run-same");
    std::unique_ptr<Project> project = hatching_project(dir.file("same.loomora"));
    const std::string request = request_text(project->ids, hatching_request(45.0, 5.0));
    std::unique_ptr<Run> first = run_to_end(*project, request);
    std::unique_ptr<Run> second = run_to_end(*project, request);
    REQUIRE(first->outcome.steps.size() == second->outcome.steps.size());
    for (std::size_t i = 0; i < first->outcome.steps.size(); ++i)
        CHECK(same_step(first->outcome.steps[i], second->outcome.steps[i]));
    check_outcome(second->outcome, square_scene(kSquareHalfMm).rings);
}

// The line limit ends a run before its pattern is complete (edge case "Limit reached early").
TEST_CASE("test_line_limit_stops_with_reason_1", "[path]") {
    fstest::ScratchDir dir("vector-run-lines");
    std::unique_ptr<Project> project = hatching_project(dir.file("lines.loomora"));
    Request request = hatching_request(45.0, 5.0);
    request.line_count = 2;
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, request));
    CHECK(run->outcome.stop_reason == 1);
    REQUIRE(run->outcome.steps.size() == 2u);
    check_outcome(run->outcome, square_scene(kSquareHalfMm).rings);
}

// The length limit stops the run at the first string that reaches it (edge case "Limit reached early").
TEST_CASE("test_length_limit_stops_with_reason_2", "[path]") {
    fstest::ScratchDir dir("vector-run-length");
    std::unique_ptr<Project> project = hatching_project(dir.file("length.loomora"));
    Request request = hatching_request(45.0, 5.0);
    request.max_length_m = 0.1;
    std::unique_ptr<Run> run = run_to_end(*project, request_text(project->ids, request));
    const Outcome &o = run->outcome;
    CHECK(o.stop_reason == 2);
    double total_mm = 0.0;
    double before_last_mm = 0.0;
    for (std::size_t i = 0; i < o.steps.size(); ++i) {
        const double len = distance_mm(o.nails[o.steps[i].from], o.nails[o.steps[i].to]);
        if (i + 1 < o.steps.size())
            before_last_mm += len;
        total_mm += len;
    }
    CHECK(total_mm >= 100.0 - 0.01);
    CHECK(before_last_mm < 100.0 + 0.01);
    check_outcome(o, square_scene(kSquareHalfMm).rings);
}
