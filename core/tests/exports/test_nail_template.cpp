// The nail template of the nail plan (spec 013, T002): loomora_export_nail_template through the
// public C API. The numbers (the label of a nail, or its identifier), the outline of a nailing
// area, the crosshair, the registration marks, the tiling, the cancel and the refusals. The sheets
// are read with nail_plan_read (operators, texts and paths).
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "nail_plan_read.hpp"

namespace {

using nail_plan_read::Operator;
using nail_plan_read::Path;
using nail_plan_read::Point;
using nail_plan_read::Text;

const double kPointsPerMm = 72.0 / 25.4;
// The writer prints points with three decimals, so a position is exact to about 0.0004 mm. The tolerance is far
// above that and far below the 0.5 mm of the requirements.
const double kTolMm = 0.01;
const double kNumberSizePt = 6.0; // the nail numbers, 6 pt Helvetica (spec 013, research R5)
const double kCaptionSizePt = 7.0;
const double kEdgeMm = 10.0;      // a crosshair lies at least this far from the edges of an A4 sheet
const std::size_t kResolveCap = 4096; // room for the points of every outline the tests use

double mm_of(double points) { return points / kPointsPerMm; }

bool near_mm(double a, double b) { return std::fabs(a - b) < kTolMm; }

// The points, converted from points to millimetres.
std::vector<Point> in_mm(const std::vector<Point> &points) {
    std::vector<Point> out;
    for (std::size_t i = 0; i < points.size(); ++i) {
        Point p;
        p.x = mm_of(points[i].x);
        p.y = mm_of(points[i].y);
        out.push_back(p);
    }
    return out;
}

// The bounding box of points, in the unit of the points.
struct Box {
    double x0;
    double y0;
    double x1;
    double y1;
};

Box bounds(const std::vector<Point> &points) {
    REQUIRE(!points.empty());
    Box b;
    b.x0 = points[0].x;
    b.x1 = points[0].x;
    b.y0 = points[0].y;
    b.y1 = points[0].y;
    for (std::size_t i = 1; i < points.size(); ++i) {
        b.x0 = std::min(b.x0, points[i].x);
        b.x1 = std::max(b.x1, points[i].x);
        b.y0 = std::min(b.y0, points[i].y);
        b.y1 = std::max(b.y1, points[i].y);
    }
    return b;
}

struct Collected {
    std::string bytes;
    uint64_t sink_calls;
    bool refuse_sink; // the sink returns 1 from its second call on
    std::vector<uint64_t> progress_done;
    bool refuse_progress; // the progress callback returns 1 after its first page
    Collected() : sink_calls(0), refuse_sink(false), refuse_progress(false) {}
};

int32_t collect_sink(void *user, const uint8_t *data, size_t len) {
    Collected *c = static_cast<Collected *>(user);
    if (c->refuse_sink && c->sink_calls >= 1)
        return 1;
    ++c->sink_calls;
    c->bytes.append(reinterpret_cast<const char *>(data), len);
    return 0;
}

int32_t collect_progress(void *user, uint64_t done, uint64_t total) {
    (void)total;
    Collected *c = static_cast<Collected *>(user);
    // No REQUIRE here: a Catch2 exception would cross the C API and come back as an internal error.
    c->progress_done.push_back(done);
    return c->refuse_progress && done >= 1 ? 1 : 0;
}

// The options of the template at scale 100, with the paper, the overlap and the print margin of a test.
loomora_pdf_template_options options(double width, double height, int32_t page, double overlap, double margin) {
    loomora_pdf_template_options o = loomora_pdf_template_options(); // zeroed first
    o.width_mm = width;
    o.height_mm = height;
    o.scale_percent = 100.0;
    o.page = page;
    o.overlap_mm = overlap;
    o.margin_mm = margin;
    return o;
}

loomora_nail nail(uint32_t id, double x, double y, double diameter) {
    loomora_nail n = loomora_nail(); // zeroed first
    n.id = id;
    n.x = x;
    n.y = y;
    n.diameter = diameter;
    return n;
}

// Runs the nail template. `labels` is empty (no labels) or holds one entry per nail, NULL for a
// nail without a label. `shape` and `nailing_area_name` may be NULL. The bytes are appended to
// `out`. Returns the code of the call.
int32_t run(const loomora_pdf_template_options &opt, const std::vector<loomora_nail> &nails,
            const std::vector<const char *> &labels, const char *shape,
            const char *nailing_area_name, Collected &out, loomora_progress_fn progress = nullptr) {
    loomora_nail_template_input input = loomora_nail_template_input(); // zeroed first
    input.nails = nails.empty() ? nullptr : nails.data();
    input.labels = labels.empty() ? nullptr : labels.data();
    input.nail_count = nails.size();
    input.shape_json = shape;
    input.nailing_area_name = nailing_area_name;
    return loomora_export_nail_template(&opt, &input, collect_sink, &out, progress);
}

// The bytes of a template that must succeed.
std::string render(const loomora_pdf_template_options &opt, const std::vector<loomora_nail> &nails,
                   const std::vector<const char *> &labels = std::vector<const char *>(),
                   const char *shape = nullptr, const char *nailing_area_name = nullptr) {
    Collected out;
    REQUIRE(run(opt, nails, labels, shape, nailing_area_name, out) == 0);
    return out.bytes;
}

// The operators and the stroked paths of every sheet, in page order.
struct Sheets {
    std::vector<std::vector<Operator> > ops;
    std::vector<std::vector<Path> > paths;
};

Sheets read_sheets(const std::string &pdf) {
    Sheets s;
    const std::vector<std::string> streams = nail_plan_read::sheets(pdf);
    for (std::size_t i = 0; i < streams.size(); ++i) {
        s.ops.push_back(nail_plan_read::operators(streams[i]));
        s.paths.push_back(nail_plan_read::paths(s.ops.back()));
    }
    return s;
}

// The texts of one sheet that are set in `size` points.
std::vector<Text> texts_of_size(const std::vector<Operator> &ops, double size) {
    std::vector<Text> out;
    const std::vector<Text> all = nail_plan_read::texts(ops);
    for (std::size_t i = 0; i < all.size(); ++i)
        if (std::fabs(all[i].size - size) < 1e-6)
            out.push_back(all[i]);
    return out;
}

// The nail numbers of one sheet, sorted.
std::vector<std::string> number_strings(const std::vector<Operator> &ops) {
    std::vector<std::string> out;
    const std::vector<Text> numbers = texts_of_size(ops, kNumberSizePt);
    for (std::size_t i = 0; i < numbers.size(); ++i)
        out.push_back(numbers[i].text);
    std::sort(out.begin(), out.end());
    return out;
}

// The caption lines of one sheet, in the order of the stream (the first line is the first one).
std::vector<std::string> caption_lines(const std::vector<Operator> &ops) {
    std::vector<std::string> out;
    const std::vector<Text> captions = texts_of_size(ops, kCaptionSizePt);
    for (std::size_t i = 0; i < captions.size(); ++i)
        out.push_back(captions[i].text);
    return out;
}

// The centre of a cross: a horizontal stroke, then a vertical one, through one centre. This is a registration
// mark or the crosshair. Returns false for every other path.
bool cross_centre(const Path &p, Point *centre) {
    if (p.moves != 2 || p.points.size() != 4 || p.curves != 0 || p.closed)
        return false;
    const Point &a = p.points[0];
    const Point &b = p.points[1];
    const Point &c = p.points[2];
    const Point &d = p.points[3];
    if (!near_mm(a.y, b.y) || !near_mm(c.x, d.x))
        return false;
    centre->x = c.x;
    centre->y = a.y;
    return true;
}

// The centres of all the crosses of one sheet, in millimetres.
std::vector<Point> crosses_of(const std::vector<Path> &paths) {
    std::vector<Point> out;
    for (std::size_t i = 0; i < paths.size(); ++i) {
        Point c;
        if (cross_centre(paths[i], &c)) {
            Point m;
            m.x = mm_of(c.x);
            m.y = mm_of(c.y);
            out.push_back(m);
        }
    }
    return out;
}

// The crosses whose centre lies at least kEdgeMm inside an A4 sheet: the crosshair. The registration marks sit on
// the printable corners, closer to the edges. Centres in millimetres.
std::vector<Point> crosshairs(const std::vector<Path> &paths) {
    std::vector<Point> out;
    const std::vector<Point> all = crosses_of(paths);
    for (std::size_t i = 0; i < all.size(); ++i)
        if (all[i].x >= kEdgeMm && all[i].x <= 210.0 - kEdgeMm && all[i].y >= kEdgeMm && all[i].y <= 297.0 - kEdgeMm)
            out.push_back(all[i]);
    return out;
}

// True when one of the points lies within kTolMm of (x, y), in millimetres.
bool has_point(const std::vector<Point> &points, double x, double y) {
    for (std::size_t i = 0; i < points.size(); ++i)
        if (near_mm(points[i].x, x) && near_mm(points[i].y, y))
            return true;
    return false;
}

// A point of the given millimetres.
Point at_mm(double x, double y) {
    Point p;
    p.x = x;
    p.y = y;
    return p;
}

// The arms of the registration marks of one sheet, in millimetres. A mark is one path of four points: its corner, the
// end of its horizontal arm, the corner again, the end of its vertical arm. The path is split into its two arms.
// The crosshair is a cross, whose first and third points differ, so it is not a mark.
std::vector<std::vector<Point> > arms_of(const std::vector<Path> &paths) {
    std::vector<std::vector<Point> > out;
    for (std::size_t i = 0; i < paths.size(); ++i) {
        const Path &p = paths[i];
        if (p.moves != 2 || p.points.size() != 4 || p.curves != 0 || p.closed)
            continue;
        const std::vector<Point> mm = in_mm(p.points);
        if (!near_mm(mm[0].x, mm[2].x) || !near_mm(mm[0].y, mm[2].y))
            continue;
        out.push_back(std::vector<Point>(mm.begin(), mm.begin() + 2));
        out.push_back(std::vector<Point>(mm.begin() + 2, mm.end()));
    }
    return out;
}

// True when one of the arms runs from `from` to `to`, in millimetres.
bool has_arm(const std::vector<std::vector<Point> > &arms, const Point &from, const Point &to) {
    for (std::size_t i = 0; i < arms.size(); ++i)
        if (near_mm(arms[i][0].x, from.x) && near_mm(arms[i][0].y, from.y) && near_mm(arms[i][1].x, to.x) &&
            near_mm(arms[i][1].y, to.y))
            return true;
    return false;
}

// The registration marks of one sheet, as their corners in millimetres. Each arm starts at its corner, so a corner
// is listed once for each of its two arms.
std::vector<Point> mark_corners(const std::vector<Path> &paths) {
    std::vector<Point> out;
    const std::vector<std::vector<Point> > arms = arms_of(paths);
    for (std::size_t i = 0; i < arms.size(); ++i)
        out.push_back(arms[i][0]);
    return out;
}

// A nail circle, in millimetres.
struct Disc {
    Point centre;
    double diameter;
};

// The circles of one sheet: one m and four c, whose points are the four axis points of the circle.
std::vector<Disc> discs_of(const std::vector<Path> &paths) {
    std::vector<Disc> out;
    for (std::size_t i = 0; i < paths.size(); ++i) {
        const Path &p = paths[i];
        if (p.moves != 1 || p.curves != 4 || p.closed)
            continue;
        const Box b = bounds(in_mm(p.points));
        REQUIRE(near_mm(b.x1 - b.x0, b.y1 - b.y0));
        Disc d;
        d.centre.x = (b.x0 + b.x1) / 2;
        d.centre.y = (b.y0 + b.y1) / 2;
        d.diameter = b.x1 - b.x0;
        out.push_back(d);
    }
    return out;
}

// The outline of a single sheet, its box and the origin of the template. The outline is the one closed path of the
// sheet. Its points are in points. The box and the origin are in millimetres.
struct Layout {
    std::vector<Point> outline;
    Box box;
    Point origin;
};

Layout layout_of(const Sheets &s) {
    REQUIRE(s.paths.size() == 1);
    Layout l = Layout(); // zeroed first
    std::size_t closed = 0;
    for (std::size_t i = 0; i < s.paths[0].size(); ++i) {
        if (!s.paths[0][i].closed)
            continue;
        ++closed;
        l.outline = s.paths[0][i].points;
    }
    REQUIRE(closed == 1);
    l.box = bounds(in_mm(l.outline));
    const std::vector<Point> marks = crosshairs(s.paths[0]);
    REQUIRE(marks.size() == 1);
    l.origin = marks[0];
    return l;
}

// The outline box has the size given, and its centre is the origin of the template.
void check_box(const Layout &l, double width_mm, double height_mm) {
    REQUIRE(near_mm(l.box.x1 - l.box.x0, width_mm));
    REQUIRE(near_mm(l.box.y1 - l.box.y0, height_mm));
    REQUIRE(near_mm((l.box.x0 + l.box.x1) / 2, l.origin.x));
    REQUIRE(near_mm((l.box.y0 + l.box.y1) / 2, l.origin.y));
}

// Even-odd rule: true when (x, y) lies inside the closed polygon, whose last point joins its first.
bool inside(const std::vector<Point> &poly, double x, double y) {
    bool in = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const bool spans = (poly[i].y > y) != (poly[j].y > y);
        if (spans && x < (poly[j].x - poly[i].x) * (y - poly[i].y) / (poly[j].y - poly[i].y) + poly[i].x)
            in = !in;
    }
    return in;
}

} // namespace

TEST_CASE("exports.nail_template_prints_label_or_identifier", "[exports]") {
    // A label replaces the identifier of its nail. The identifier is printed when the label entry is NULL.
    const std::vector<loomora_nail> nails = {nail(7, 0.0, 0.0, 2.0), nail(9, 20.0, 0.0, 2.0)};
    const std::vector<const char *> labels = {"A1", nullptr};
    const Sheets s = read_sheets(render(options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0), nails, labels));
    REQUIRE(s.ops.size() == 1);
    const std::vector<std::string> want = {"9", "A1"};
    REQUIRE(number_strings(s.ops[0]) == want);
}

TEST_CASE("exports.nail_template_label_length_and_utf8", "[exports]") {
    // A label is UTF-8 of at most 64 bytes (the format rule, data-model.md).
    const std::vector<loomora_nail> one = {nail(1, 0.0, 0.0, 2.0)};
    const loomora_pdf_template_options opt = options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0);
    const std::string longest(64, 'x');
    const std::string too_long(65, 'x');
    const std::string not_utf8 = "A\xFF";
    const std::string accented = "A\xC3\xA9"; // valid UTF-8, 3 bytes
    const std::vector<const char *> at_limit = {longest.c_str()};
    const std::vector<const char *> over_limit = {too_long.c_str()};
    const std::vector<const char *> invalid = {not_utf8.c_str()};
    const std::vector<const char *> valid = {accented.c_str()};
    Collected out;
    REQUIRE(run(opt, one, at_limit, nullptr, nullptr, out) == 0);
    REQUIRE(run(opt, one, over_limit, nullptr, nullptr, out) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(run(opt, one, invalid, nullptr, nullptr, out) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(run(opt, one, valid, nullptr, nullptr, out) == 0);
}

TEST_CASE("exports.nail_template_outline_box_ignores_frame_size", "[exports]") {
    // With a shape, width_mm and height_mm are not read: a 1 mm frame must not shrink the 200 x 150 mm outline.
    const char *shape = "{\"shape\":\"rectangle\",\"width_mm\":200,\"height_mm\":150}";
    const std::string pdf = render(options(1.0, 1.0, LOOMORA_PAGE_A4, 10.0, 5.0), {}, {}, shape);
    check_box(layout_of(read_sheets(pdf)), 200.0, 150.0);
}

TEST_CASE("exports.nail_template_shape_needs_scale_100", "[exports]") {
    const char *shape = "{\"shape\":\"circle\",\"width_mm\":60,\"height_mm\":60}";
    loomora_pdf_template_options opt = options(60.0, 60.0, LOOMORA_PAGE_A4, 10.0, 5.0);
    Collected out;
    opt.scale_percent = 50.0;
    REQUIRE(run(opt, {}, {}, shape, nullptr, out) == LOOMORA_ERR_INVALID);
    opt.scale_percent = 100.0;
    REQUIRE(run(opt, {}, {}, shape, nullptr, out) == 0);
}

TEST_CASE("exports.nail_template_outline_is_one_closed_path", "[exports]") {
    // A rectangle is one path: a move, three lines, the closing h and the stroke S. No other closed path is drawn.
    const char *shape = "{\"shape\":\"rectangle\",\"width_mm\":200,\"height_mm\":150}";
    const Sheets s = read_sheets(render(options(1.0, 1.0, LOOMORA_PAGE_A4, 10.0, 5.0), {}, {}, shape));
    REQUIRE(s.paths.size() == 1);
    std::size_t closed = 0;
    for (std::size_t i = 0; i < s.paths[0].size(); ++i) {
        if (!s.paths[0][i].closed)
            continue;
        ++closed;
        REQUIRE(s.paths[0][i].moves == 1);
        REQUIRE(s.paths[0][i].curves == 0);
        REQUIRE(s.paths[0][i].points.size() == 4);
    }
    REQUIRE(closed == 1);
}

TEST_CASE("exports.nail_template_crosshair_on_sheets_holding_origin", "[exports]") {
    // A 300 x 200 mm frame, A4, 5 mm margin, 10 mm overlap: two sheets. The origin is at 150 mm plus the margin from
    // the left edge of the first sheet and at 100 mm plus the margin from its bottom. The second sheet starts 190 mm
    // further on the drawing, so its window does not reach the origin.
    const Sheets s = read_sheets(render(options(300.0, 200.0, LOOMORA_PAGE_A4, 10.0, 5.0), {}));
    REQUIRE(s.paths.size() == 2);
    const std::vector<Point> first = crosshairs(s.paths[0]);
    REQUIRE(first.size() == 1);
    REQUIRE(near_mm(first[0].x, 155.0));
    REQUIRE(near_mm(first[0].y, 105.0));
    REQUIRE(crosshairs(s.paths[1]).empty());
}

TEST_CASE("exports.nail_template_nailing_area_name_is_first_caption_line", "[exports]") {
    // The nailing area name is the first caption line. A character outside printable ASCII prints
    // as '?' (two bytes here).
    const loomora_pdf_template_options opt = options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0);
    const std::string plain = "Plan A";
    const std::string accented = "Z\xC3\xA9";
    const std::vector<std::string> named = caption_lines(read_sheets(render(opt, {}, {}, nullptr, plain.c_str())).ops[0]);
    REQUIRE(!named.empty());
    REQUIRE(named[0] == "Plan A");
    const std::vector<std::string> printed =
        caption_lines(read_sheets(render(opt, {}, {}, nullptr, accented.c_str())).ops[0]);
    REQUIRE(!printed.empty());
    REQUIRE(printed[0] == "Z??");
}

TEST_CASE("exports.nail_template_refuses_bad_input", "[exports]") {
    const loomora_pdf_template_options opt = options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0);
    const std::vector<loomora_nail> one = {nail(1, 0.0, 0.0, 2.0)};
    const std::vector<loomora_nail> not_finite = {nail(2, std::nan(""), 0.0, 2.0)};
    const std::vector<loomora_nail> negative = {nail(3, 0.0, 0.0, -2.0)};
    const std::vector<const char *> none;
    const char *refused_shape = "{\"shape\":\"rectangle\",\"width_mm\":5,\"height_mm\":50}";
    Collected out;

    // NULL options, input or sink.
    loomora_nail_template_input input = loomora_nail_template_input();
    input.nails = one.data();
    input.nail_count = one.size();
    REQUIRE(loomora_export_nail_template(nullptr, &input, collect_sink, &out, nullptr) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_export_nail_template(&opt, nullptr, collect_sink, &out, nullptr) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_export_nail_template(&opt, &input, nullptr, &out, nullptr) == LOOMORA_ERR_INVALID);

    // A count above 0 with NULL nails.
    loomora_nail_template_input no_nails = loomora_nail_template_input();
    no_nails.nail_count = 2;
    REQUIRE(loomora_export_nail_template(&opt, &no_nails, collect_sink, &out, nullptr) == LOOMORA_ERR_INVALID);

    // Options out of range: an unknown page, a margin above 50 mm or below 0, an overlap below 0 or not below the
    // printable width (210 mm on A4 with no margin).
    REQUIRE(run(options(100.0, 100.0, 3, 10.0, 5.0), one, none, nullptr, nullptr, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, 51.0), one, none, nullptr, nullptr, out) ==
            LOOMORA_ERR_INVALID);
    REQUIRE(run(options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, -1.0), one, none, nullptr, nullptr, out) ==
            LOOMORA_ERR_INVALID);
    REQUIRE(run(options(100.0, 100.0, LOOMORA_PAGE_A4, -1.0, 5.0), one, none, nullptr, nullptr, out) ==
            LOOMORA_ERR_INVALID);
    REQUIRE(run(options(100.0, 100.0, LOOMORA_PAGE_A4, 210.0, 0.0), one, none, nullptr, nullptr, out) ==
            LOOMORA_ERR_INVALID);

    // More than 10,000 sheets.
    REQUIRE(run(options(1.0e6, 1.0e6, LOOMORA_PAGE_A4, 0.0, 0.0), one, none, nullptr, nullptr, out) ==
            LOOMORA_ERR_INVALID);

    // Nail values: a position that is not finite, a negative diameter.
    REQUIRE(run(opt, not_finite, none, nullptr, nullptr, out) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(run(opt, negative, none, nullptr, nullptr, out) == LOOMORA_ERR_INVALID_ITEM);

    // A shape refused by the resolver keeps the code of the resolver (a width below the 10 mm minimum).
    const int32_t resolver = loomora_shape_resolve(refused_shape, nullptr, 0, nullptr);
    REQUIRE(resolver == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(run(opt, one, none, refused_shape, nullptr, out) == resolver);
}

TEST_CASE("exports.nail_template_cancel_by_sink_and_progress", "[exports]") {
    // A 300 x 200 mm frame on A4 with a 5 mm margin and a 10 mm overlap has two sheets, so the progress callback runs
    // after the first one and the second sink write follows it.
    const loomora_pdf_template_options opt = options(300.0, 200.0, LOOMORA_PAGE_A4, 10.0, 5.0);
    const std::vector<loomora_nail> none;
    const std::vector<const char *> no_labels;

    Collected refused_sink;
    refused_sink.refuse_sink = true;
    REQUIRE(run(opt, none, no_labels, nullptr, nullptr, refused_sink) == LOOMORA_ERR_CANCELLED);

    Collected refused_progress;
    refused_progress.refuse_progress = true;
    REQUIRE(run(opt, none, no_labels, nullptr, nullptr, refused_progress, collect_progress) == LOOMORA_ERR_CANCELLED);
    const std::vector<uint64_t> want = {1};
    REQUIRE(refused_progress.progress_done == want);
}

TEST_CASE("exports.nail_template_overlap_nail_on_both_sheets", "[exports]") {
    // A 300 x 100 mm frame, A4, 5 mm margin, 10 mm overlap: the second sheet starts 190 mm further on the drawing. The
    // nail 45 mm from the centre lies in the overlap band: at 200 mm on the first sheet and at 10 mm on the second.
    const std::vector<loomora_nail> nails = {nail(77, 45.0, 0.0, 2.0)};
    const Sheets s = read_sheets(render(options(300.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0), nails));
    REQUIRE(s.paths.size() == 2);
    const double at_x[2] = {200.0, 10.0};
    const std::vector<std::string> want = {"77"};
    for (std::size_t k = 0; k < 2; ++k) {
        REQUIRE(number_strings(s.ops[k]) == want);
        const std::vector<Disc> discs = discs_of(s.paths[k]);
        REQUIRE(discs.size() == 1);
        REQUIRE(near_mm(discs[0].centre.x, at_x[k]));
        REQUIRE(near_mm(discs[0].centre.y, 55.0));
    }
}

TEST_CASE("exports.nail_template_identical_bytes_on_two_runs", "[exports]") {
    std::vector<loomora_nail> nails;
    std::vector<std::string> text(2000);
    std::vector<const char *> labels(2000, nullptr);
    for (uint32_t i = 0; i < 2000; ++i) {
        nails.push_back(nail(i, -500.0 + (i * 37) % 1000, -250.0 + (i * 53) % 500, 1.0 + (i % 7) * 0.5));
        if (i % 2 == 0) {
            text[i] = "N" + std::to_string(i);
            labels[i] = text[i].c_str(); // text is not resized after this point, so the pointers stay valid
        }
    }
    const loomora_pdf_template_options big = options(1000.0, 500.0, LOOMORA_PAGE_A3, 12.5, 5.0);
    const std::string first = render(big, nails, labels);
    const std::string second = render(big, nails, labels);
    REQUIRE(first.size() > 1000);
    REQUIRE(first == second);
}

TEST_CASE("exports.nail_template_writes_100000_nails", "[exports]") {
    // A 400 x 160 mm frame on A4 with a 5 mm margin and a 10 mm overlap: three sheets in one row.
    std::vector<loomora_nail> nails;
    nails.reserve(100000);
    for (uint32_t i = 0; i < 100000; ++i)
        nails.push_back(nail(i, (i % 500) * 0.8 - 200.0, (i / 500) * 0.8 - 80.0, 2.0));
    Collected out;
    REQUIRE(run(options(400.0, 160.0, LOOMORA_PAGE_A4, 10.0, 5.0), nails, {}, nullptr, nullptr, out) == 0);
    REQUIRE(nail_plan_read::sheets(out.bytes).size() == 3);
}

TEST_CASE("exports.nail_template_outline_is_actual_size", "[exports]") {
    // FR-005 and SC-002: a 200 x 150 mm nailing area at 100 % spans 200 x 150 mm on the sheet,
    // within 0.01 mm.
    const char *shape = "{\"shape\":\"ellipse\",\"width_mm\":200,\"height_mm\":150}";
    const std::string pdf = render(options(200.0, 150.0, LOOMORA_PAGE_A4, 10.0, 5.0), {}, {}, shape);
    check_box(layout_of(read_sheets(pdf)), 200.0, 150.0);
}

// One shape of the eleven, with the size of the outline box the sheet must show.
struct ShapeCase {
    const char *json;
    double width_mm;
    double height_mm;
};

// The nails on a 3 mm grid inside the outline are drawn at their places in the frame of the outline, and the outline
// is centred on the origin with the size of the case.
void check_shape(const ShapeCase &c) {
    // The outline of the resolver is y down, its frame is y up (resolve_nailing_area_frame negates
    // y).
    std::vector<double> xy(2 * kResolveCap);
    std::size_t count = 0;
    REQUIRE(loomora_shape_resolve(c.json, &xy[0], kResolveCap, &count) == 0);
    std::vector<Point> frame;
    for (std::size_t i = 0; i < count; ++i) {
        Point p;
        p.x = xy[2 * i];
        p.y = -xy[2 * i + 1];
        frame.push_back(p);
    }
    const Box box = bounds(frame);
    std::vector<loomora_nail> nails;
    for (double y = box.y0 + 1.5; y < box.y1; y += 3.0)
        for (double x = box.x0 + 1.5; x < box.x1; x += 3.0)
            if (inside(frame, x, y))
                nails.push_back(nail(static_cast<uint32_t>(nails.size() + 1), x, y, 2.0));
    REQUIRE(nails.size() >= 10);

    const Sheets s = read_sheets(render(options(60.0, 40.0, LOOMORA_PAGE_A4, 10.0, 5.0), nails, {}, c.json));
    const Layout l = layout_of(s);
    check_box(l, c.width_mm, c.height_mm);

    // The drawn outline, relative to the origin, is the frame of the nails.
    std::vector<Point> drawn;
    const std::vector<Point> outline_mm = in_mm(l.outline);
    for (std::size_t i = 0; i < outline_mm.size(); ++i) {
        Point p;
        p.x = outline_mm[i].x - l.origin.x;
        p.y = outline_mm[i].y - l.origin.y;
        drawn.push_back(p);
    }
    const std::vector<Disc> discs = discs_of(s.paths[0]);
    REQUIRE(discs.size() == nails.size());
    for (std::size_t k = 0; k < nails.size(); ++k) {
        bool at_place = false;
        for (std::size_t j = 0; j < discs.size(); ++j)
            if (near_mm(discs[j].centre.x, l.origin.x + nails[k].x) && near_mm(discs[j].centre.y, l.origin.y + nails[k].y))
                at_place = true;
        REQUIRE(at_place);
    }
    for (std::size_t j = 0; j < discs.size(); ++j)
        REQUIRE(inside(drawn, discs[j].centre.x - l.origin.x, discs[j].centre.y - l.origin.y));
}

TEST_CASE("exports.nail_template_eleven_shapes_match_outline", "[exports]") {
    // Regular shapes (circle, square, regular_polygon, star, crescent) are a square of the shorter side. The others
    // fill the 60 x 40 mm box. A free silhouette keeps the size of its polyline: 50 x 35 mm.
    const ShapeCase cases[] = {
        {"{\"shape\":\"circle\",\"width_mm\":60,\"height_mm\":40}", 40.0, 40.0},
        {"{\"shape\":\"ellipse\",\"width_mm\":60,\"height_mm\":40}", 60.0, 40.0},
        {"{\"shape\":\"rectangle\",\"width_mm\":60,\"height_mm\":40}", 60.0, 40.0},
        {"{\"shape\":\"square\",\"width_mm\":60,\"height_mm\":40}", 40.0, 40.0},
        {"{\"shape\":\"regular_polygon\",\"width_mm\":60,\"height_mm\":40,\"sides\":6}", 40.0, 40.0},
        {"{\"shape\":\"heart\",\"width_mm\":60,\"height_mm\":40}", 60.0, 40.0},
        {"{\"shape\":\"drop\",\"width_mm\":60,\"height_mm\":40}", 60.0, 40.0},
        {"{\"shape\":\"star\",\"width_mm\":60,\"height_mm\":40}", 40.0, 40.0},
        {"{\"shape\":\"clover\",\"width_mm\":60,\"height_mm\":40}", 60.0, 40.0},
        {"{\"shape\":\"crescent\",\"width_mm\":60,\"height_mm\":40}", 40.0, 40.0},
        {"{\"shape\":\"free\",\"polyline\":[[0,0],[50,0],[50,20],[20,35],[0,20]]}", 50.0, 35.0},
    };
    for (std::size_t i = 0; i < sizeof cases / sizeof cases[0]; ++i) {
        INFO("shape " << cases[i].json);
        check_shape(cases[i]);
    }
}

TEST_CASE("exports.nail_template_zero_nails_draws_outline_only", "[exports]") {
    // With a shape and no nail: the outline and the crosshair are drawn, and no number is written.
    const char *shape = "{\"shape\":\"rectangle\",\"width_mm\":200,\"height_mm\":150}";
    const Sheets s = read_sheets(render(options(200.0, 150.0, LOOMORA_PAGE_A4, 10.0, 5.0), {}, {}, shape));
    check_box(layout_of(s), 200.0, 150.0);
    REQUIRE(number_strings(s.ops[0]).empty());
    REQUIRE(discs_of(s.paths[0]).empty());
}

TEST_CASE("exports.nail_template_duplicate_numbers_both_drawn", "[exports]") {
    // Two nails with the same label are both drawn with that number. The plan is not refused.
    const std::vector<loomora_nail> nails = {nail(3, 0.0, 0.0, 2.0), nail(4, 20.0, 0.0, 2.0)};
    const std::vector<const char *> labels = {"X", "X"};
    const Sheets s = read_sheets(render(options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0), nails, labels));
    REQUIRE(s.paths.size() == 1);
    const std::vector<std::string> want = {"X", "X"};
    REQUIRE(number_strings(s.ops[0]) == want);
    REQUIRE(discs_of(s.paths[0]).size() == 2);
}

TEST_CASE("exports.nail_template_upright_numbers", "[exports]") {
    // FR-008: a number is not rotated on a portrait sheet. Each text matrix, if one is set, is a scale with no skew.
    const std::vector<loomora_nail> nails = {nail(1, 0.0, 0.0, 2.0), nail(2, 20.0, 5.0, 2.0)};
    const Sheets s = read_sheets(render(options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0), nails));
    REQUIRE(s.ops.size() == 1);
    REQUIRE(number_strings(s.ops[0]).size() == 2);
    for (std::size_t i = 0; i < s.ops[0].size(); ++i) {
        const Operator &op = s.ops[0][i];
        if (op.name != "Tm")
            continue;
        REQUIRE(op.numbers.size() == 6);
        REQUIRE(std::fabs(op.numbers[1]) < 1e-9);
        REQUIRE(std::fabs(op.numbers[2]) < 1e-9);
        REQUIRE(op.numbers[0] > 0.0);
        REQUIRE(op.numbers[3] > 0.0);
    }
}

TEST_CASE("exports.nail_template_margin_and_overlap_tiling", "[exports]") {
    // FR-010: with a 5 mm margin the printable width is 210 - 10 = 200 mm, and its registration marks sit at 5 mm and
    // 205 mm. With a 10 mm overlap the second sheet starts 190 mm further on the drawing: the nail 45 mm from the
    // centre of the 300 mm frame lies at 10 mm on the second sheet. Without the overlap it would lie at 0 mm.
    const std::vector<loomora_nail> nails = {nail(1, 45.0, 0.0, 2.0)};
    const Sheets s = read_sheets(render(options(300.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0), nails));
    REQUIRE(s.paths.size() == 2);
    const std::vector<Point> marks = mark_corners(s.paths[0]);
    REQUIRE(has_point(marks, 5.0, 5.0));
    REQUIRE(has_point(marks, 205.0, 5.0));
    REQUIRE(has_point(marks, 5.0, 292.0));
    REQUIRE(has_point(marks, 205.0, 292.0));
    const std::vector<Disc> discs = discs_of(s.paths[1]);
    REQUIRE(discs.size() == 1);
    REQUIRE(near_mm(discs[0].centre.x, 10.0));
    REQUIRE(near_mm(discs[0].centre.y, 55.0));
}

TEST_CASE("exports.nail_template_black_on_white", "[exports]") {
    // FR-014: the sheet sets no colour other than black. A grey level is 0, and no other colour operator appears.
    const char *shape = "{\"shape\":\"circle\",\"width_mm\":60,\"height_mm\":60}";
    const std::vector<loomora_nail> nails = {nail(1, 0.0, 0.0, 2.0), nail(2, 10.0, 0.0, 2.0)};
    const std::vector<const char *> labels = {"A", nullptr};
    const Sheets s = read_sheets(render(options(60.0, 60.0, LOOMORA_PAGE_A4, 10.0, 5.0), nails, labels, shape));
    REQUIRE(s.ops.size() == 1);
    const char *const colour_operators[] = {"rg", "RG", "k", "K", "cs", "CS", "sc", "SC", "scn", "SCN"};
    for (std::size_t i = 0; i < s.ops[0].size(); ++i) {
        const Operator &op = s.ops[0][i];
        if (op.name == "g" || op.name == "G") {
            REQUIRE(op.numbers.size() == 1);
            REQUIRE(op.numbers[0] == 0.0);
        }
        for (std::size_t k = 0; k < sizeof colour_operators / sizeof colour_operators[0]; ++k)
            REQUIRE(op.name != colour_operators[k]);
    }
}

TEST_CASE("exports.nail_template_circles_and_registration_marks", "[exports]") {
    // FR-006: each nail is one circle of its diameter at its position. FR-011: four registration marks at the corners
    // of the printable area, 5 mm from the edges with a 5 mm margin. The frame is 100 x 100 mm, so the origin lies at
    // 55 mm from the left and the bottom edge of the page.
    const std::vector<loomora_nail> nails = {nail(1, 0.0, 0.0, 2.0), nail(2, -30.0, 20.0, 4.0),
                                             nail(3, 25.0, -10.0, 6.0)};
    const Sheets s = read_sheets(render(options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0), nails));
    REQUIRE(s.paths.size() == 1);
    const std::vector<Disc> discs = discs_of(s.paths[0]);
    REQUIRE(discs.size() == nails.size());
    for (std::size_t k = 0; k < nails.size(); ++k) {
        bool drawn = false;
        for (std::size_t j = 0; j < discs.size(); ++j)
            if (near_mm(discs[j].centre.x, 55.0 + nails[k].x) && near_mm(discs[j].centre.y, 55.0 + nails[k].y) &&
                near_mm(discs[j].diameter, nails[k].diameter))
                drawn = true;
        REQUIRE(drawn);
    }
    const std::vector<Point> marks = mark_corners(s.paths[0]);
    REQUIRE(has_point(marks, 5.0, 5.0));
    REQUIRE(has_point(marks, 205.0, 5.0));
    REQUIRE(has_point(marks, 5.0, 292.0));
    REQUIRE(has_point(marks, 205.0, 292.0));
}

TEST_CASE("exports.nail_template_marks_at_printable_corners", "[exports]") {
    // Each registration mark is two arms of 3 mm. They start at a printable corner and point into the printable area,
    // so each mark sits on its corner for every margin, and no point of the sheet lies off the page. A 100 x 100 mm
    // frame with no nail and no shape: one A4 sheet, the crosshair and the four marks.
    const double margins[] = {0.0, 1.0, 2.0, 3.0, 5.0};
    for (std::size_t k = 0; k < sizeof margins / sizeof margins[0]; ++k) {
        const double m = margins[k];
        INFO("margin " << m << " mm");
        const Sheets s = read_sheets(render(options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, m), {}));
        REQUIRE(s.paths.size() == 1);
        // Eight arms: a horizontal and a vertical one at each corner, each from the corner 3 mm into the sheet.
        const std::vector<std::vector<Point> > arms = arms_of(s.paths[0]);
        REQUIRE(arms.size() == 8);
        const double right = 210.0 - m;
        const double top = 297.0 - m;
        REQUIRE(has_arm(arms, at_mm(m, m), at_mm(m + 3.0, m)));
        REQUIRE(has_arm(arms, at_mm(m, m), at_mm(m, m + 3.0)));
        REQUIRE(has_arm(arms, at_mm(right, m), at_mm(right - 3.0, m)));
        REQUIRE(has_arm(arms, at_mm(right, m), at_mm(right, m + 3.0)));
        REQUIRE(has_arm(arms, at_mm(m, top), at_mm(m + 3.0, top)));
        REQUIRE(has_arm(arms, at_mm(m, top), at_mm(m, top - 3.0)));
        REQUIRE(has_arm(arms, at_mm(right, top), at_mm(right - 3.0, top)));
        REQUIRE(has_arm(arms, at_mm(right, top), at_mm(right, top - 3.0)));
        // No point of the sheet lies off the page.
        for (std::size_t j = 0; j < s.paths[0].size(); ++j) {
            const Box b = bounds(in_mm(s.paths[0][j].points));
            REQUIRE(b.x0 >= -kTolMm);
            REQUIRE(b.y0 >= -kTolMm);
            REQUIRE(b.x1 <= 210.0 + kTolMm);
            REQUIRE(b.y1 <= 297.0 + kTolMm);
        }
    }
}

namespace {

// The right edge of the printable area of an A4 sheet with a 5 mm margin, in points.
const double kPrintableRightPt = (210.0 - 5.0) * kPointsPerMm;

// The width of a caption line as the writer bounds it: one em of 7 pt per byte of the literal, escapes included.
double caption_bound_pt(const std::string &text) {
    double bytes = 0;
    for (std::size_t i = 0; i < text.size(); ++i)
        bytes += (text[i] == '(' || text[i] == ')' || text[i] == '\\') ? 2 : 1;
    return bytes * kCaptionSizePt;
}

// The lines of the nailing area name: the 7 pt texts before the first line of the caption, which
// starts "Loomora template".
std::vector<Text> nailing_area_name_lines(const std::vector<Operator> &ops) {
    std::vector<Text> lines;
    const std::vector<Text> captions = texts_of_size(ops, kCaptionSizePt);
    for (std::size_t i = 0; i < captions.size(); ++i) {
        if (captions[i].text.compare(0, 16, "Loomora template") == 0)
            break;
        lines.push_back(captions[i]);
    }
    return lines;
}

// Writes a sheet whose nailing area name is `name`, then checks its name lines: joined with
// `separator` they give the name, and none of them passes the right edge of the printable area.
void check_nailing_area_name(const std::string &name, const std::string &separator) {
    const loomora_pdf_template_options opt = options(100.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0);
    const Sheets s = read_sheets(render(opt, {}, {}, nullptr, name.c_str()));
    REQUIRE(s.ops.size() == 1);
    const std::vector<Text> lines = nailing_area_name_lines(s.ops[0]);
    REQUIRE(lines.size() < texts_of_size(s.ops[0], kCaptionSizePt).size());
    std::string joined;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i != 0)
            joined += separator;
        joined += lines[i].text;
        REQUIRE(lines[i].x + caption_bound_pt(lines[i].text) <= kPrintableRightPt + kTolMm * kPointsPerMm);
    }
    REQUIRE(joined == name);
}

} // namespace

TEST_CASE("exports.nail_template_long_nailing_area_name_stays_on_page", "[exports]") {
    // A word of 200 bytes does not fit a line of 71 bytes (A4, 5 mm margin, 10 mm overlap): it is broken where the
    // line is full, and its pieces, joined without a separator, give the word. A W is one of the widest letters.
    check_nailing_area_name(std::string(200, 'W'), "");
    // A name with spaces wraps at the spaces, and its lines joined with one space give the name.
    check_nailing_area_name("Nailing area A north east, the long outline that wraps across several "
                            "caption lines of the sheet",
                            " ");
}
