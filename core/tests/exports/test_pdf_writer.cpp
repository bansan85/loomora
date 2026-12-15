// The PDF template writer (spec 004, T073, research D8) through the C API: the structure of the document
// (header, end of file, the cross-reference offsets and the stream lengths), the determinism of the bytes,
// the page count of the tiling, the print margin and its registration marks, the cancel by the sink and by the
// progress callback, the refusals, the numbers and the crosshair of the template, and the outline polygon.
#include <catch2/catch.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "nail_plan_read.hpp"
#include "exports/pdf_template.hpp"
#include "format/report.hpp"
#include "loomora.h"

namespace {

// A sink that keeps nothing: the direct call of the writer, to read the report text of a refusal.
class NullSink : public loomora::exports::ByteSink {
  public:
    bool write(const char *, std::size_t) override { return true; }
};

struct Collected {
    std::string bytes;
    uint64_t sink_calls;
    bool refuse_sink; // the sink returns 1 from its second call on
    std::vector<uint64_t> progress_done;
    uint64_t progress_total;
    bool refuse_progress; // the progress callback returns 1 after its first page
    Collected() : sink_calls(0), refuse_sink(false), progress_total(0), refuse_progress(false) {}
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
    Collected *c = static_cast<Collected *>(user);
    // No REQUIRE here: a Catch2 exception would cross the C API and come back as an internal error.
    c->progress_done.push_back(done);
    c->progress_total = total;
    return c->refuse_progress && done >= 1 ? 1 : 0;
}

loomora_pdf_template_options options(double width, double height, double scale, int32_t page, double overlap,
                                     double margin = 0.0) {
    loomora_pdf_template_options o = loomora_pdf_template_options(); // zeroed first
    o.width_mm = width;
    o.height_mm = height;
    o.scale_percent = scale;
    o.page = page;
    o.overlap_mm = overlap;
    o.margin_mm = margin;
    return o;
}

loomora_nail nail_at(double x, double y, double diameter) {
    loomora_nail n;
    std::memset(&n, 0, sizeof n);
    n.x = x;
    n.y = y;
    n.diameter = diameter;
    return n;
}

// A small grid of nails inside a 300 x 200 mm frame, for the structure checks.
std::vector<loomora_nail> grid_nails() {
    std::vector<loomora_nail> nails;
    for (int i = -4; i <= 4; ++i)
        for (int j = -2; j <= 2; ++j)
            nails.push_back(nail_at(i * 30.0, j * 40.0, 2.0));
    return nails;
}

// Runs the export and returns its result code; the bytes are in `out`.
int32_t run(const loomora_pdf_template_options &opt, const std::vector<loomora_nail> &nails, Collected &out) {
    const loomora_nail *first = nails.empty() ? nullptr : nails.data();
    return loomora_export_pdf_template(&opt, first, nails.size(), collect_sink, &out, nullptr);
}

std::string render(const loomora_pdf_template_options &opt, const std::vector<loomora_nail> &nails) {
    Collected out;
    REQUIRE(run(opt, nails, out) == 0);
    return out.bytes;
}

size_t count_of(const std::string &text, const std::string &needle) {
    size_t n = 0;
    for (size_t at = text.find(needle); at != std::string::npos; at = text.find(needle, at + needle.size()))
        ++n;
    return n;
}

// The content stream of every page, in page order, read by the helper of the nail plan tests.
std::vector<std::string> content_streams(const std::string &pdf) { return nail_plan_read::sheets(pdf); }

// The numbers of a page: its texts of 6 pt, the size of the nail numbers.
std::vector<nail_plan_read::Text> numbers_of_page(const std::string &content) {
    std::vector<nail_plan_read::Text> numbers;
    const std::vector<nail_plan_read::Text> texts = nail_plan_read::texts(nail_plan_read::operators(content));
    for (size_t i = 0; i < texts.size(); ++i)
        if (texts[i].size == 6.0)
            numbers.push_back(texts[i]);
    return numbers;
}

// The centres of the crosses of a page, in millimetres: a horizontal stroke then a vertical one through one centre.
std::vector<std::pair<double, double> > cross_centres_mm(const std::string &content) {
    const double mm = 25.4 / 72.0;
    std::vector<std::pair<double, double> > centres;
    const std::vector<nail_plan_read::Path> paths = nail_plan_read::paths(nail_plan_read::operators(content));
    for (size_t i = 0; i < paths.size(); ++i) {
        const nail_plan_read::Path &p = paths[i];
        if (p.moves != 2 || p.points.size() != 4 || p.curves != 0 || p.closed)
            continue;
        centres.push_back(std::make_pair(p.points[2].x * mm, p.points[0].y * mm));
    }
    return centres;
}

// The eight numbers of a registration mark, in order: its two arms, "x y m x y l x y m x y l S". The operators
// (m, l, S) between the numbers are skipped.
std::vector<double> numbers_of_mark(const char *line) {
    std::vector<double> values;
    const char *p = line;
    while (values.size() < 8 && *p != '\0') {
        char *end = nullptr;
        const double value = std::strtod(p, &end);
        if (end == p) {
            ++p;
            continue;
        }
        values.push_back(value);
        p = end;
    }
    return values;
}

// Checks the registration marks of every page of `pdf` (A4). Each page has four marks, one on each corner of the
// printable area, `margin_mm` from the page edges. A mark is two arms of 3 mm, the horizontal one then the vertical
// one, each from its corner into the printable area, so every point lies on the page.
void check_marks(const std::string &pdf, double margin_mm) {
    const double mm = 72.0 / 25.4; // points per millimetre
    const double width = 210.0 * mm;
    const double height = 297.0 * mm;
    const double margin = margin_mm * mm;
    const double arm = 3.0 * mm;
    const double tolerance = 0.01; // the numbers are written with three decimals
    const std::string comment = "% registration mark\n";
    const std::vector<std::string> streams = content_streams(pdf);
    REQUIRE(streams.size() == count_of(pdf, "/Type /Page /"));
    for (const std::string &content : streams) {
        unsigned corners = 0; // one bit per corner: 0 bottom left, 1 bottom right, 2 top left, 3 top right
        size_t marks = 0;
        for (size_t at = content.find(comment); at != std::string::npos; at = content.find(comment, at + 1)) {
            // The arms: "x1 y m x2 y2 l S" then "x3 y3 m x4 y4 l S". Both start at the corner (x1, y) = (x3, y3).
            const std::vector<double> c = numbers_of_mark(content.c_str() + at + comment.size());
            REQUIRE(c.size() == 8);
            for (size_t k = 0; k < 8; k += 2) {
                REQUIRE(c[k] >= -tolerance);
                REQUIRE(c[k] <= width + tolerance);
                REQUIRE(c[k + 1] >= -tolerance);
                REQUIRE(c[k + 1] <= height + tolerance);
            }
            const double x = c[0];
            const double y = c[1];
            REQUIRE(std::fabs(c[3] - y) < tolerance);
            REQUIRE(std::fabs(c[4] - x) < tolerance);
            REQUIRE(std::fabs(c[5] - y) < tolerance);
            REQUIRE(std::fabs(c[6] - x) < tolerance);
            const bool at_left = std::fabs(x - margin) < tolerance;
            const bool at_right = std::fabs(x - (width - margin)) < tolerance;
            const bool at_bottom = std::fabs(y - margin) < tolerance;
            const bool at_top = std::fabs(y - (height - margin)) < tolerance;
            REQUIRE((at_left || at_right));
            REQUIRE((at_bottom || at_top));
            // Each arm points into the printable area.
            const double dx = at_left ? arm : -arm;
            const double dy = at_bottom ? arm : -arm;
            REQUIRE(std::fabs(c[2] - (x + dx)) < tolerance);
            REQUIRE(std::fabs(c[7] - (y + dy)) < tolerance);
            corners |= 1u << ((at_right ? 1u : 0u) + (at_top ? 2u : 0u));
            ++marks;
        }
        REQUIRE(marks == 4);
        REQUIRE(corners == 15u);
    }
}

// A box in points: [x0, x1] x [y0, y1].
struct Box {
    double x0, y0, x1, y1;
};

bool boxes_overlap(const Box &a, const Box &b) {
    return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1;
}

// The lines of the caption of a page, read from their text operators ("BT /F1 size Tf x y Td (literal) Tj ET"), in
// the order of the page, with a conservative box: a Helvetica advance is at most one em, so one em (the font size)
// per byte of the literal, escapes included, contains the text; the box runs from a quarter em below the baseline
// to one em above it.
struct Caption {
    double x;        // origin of the line, points
    double baseline; // points
    Box box;
};

std::vector<Caption> captions_of_page(const std::string &content) {
    std::vector<Caption> captions;
    for (size_t td = content.find(" Td\n"); td != std::string::npos; td = content.find(" Td\n", td + 1)) {
        const size_t line = content.rfind('\n', td - 1) + 1; // start of the "x y Td" line
        Caption caption;
        char *after = nullptr;
        caption.x = std::strtod(content.c_str() + line, &after);
        caption.baseline = std::strtod(after, nullptr);
        const size_t font = content.rfind("/F1 ", td);
        REQUIRE(font != std::string::npos);
        const double size = std::strtod(content.c_str() + font + 4, nullptr);
        if (size != 7.0) // the nail numbers are 6 pt: this reader checks the 7 pt caption only
            continue;
        const size_t open = td + 4; // the literal starts after " Td\n"
        REQUIRE(content[open] == '(');
        const size_t close = content.find(") Tj", open);
        REQUIRE(close != std::string::npos);
        const double bytes = static_cast<double>(close - open - 1);
        caption.box = Box{caption.x, caption.baseline - 0.25 * size, caption.x + bytes * size, caption.baseline + size};
        captions.push_back(caption);
    }
    return captions;
}

// The box of each registration mark of a page: the smallest box that holds both of its arms.
std::vector<Box> mark_boxes(const std::string &content) {
    const std::string comment = "% registration mark\n";
    std::vector<Box> boxes;
    for (size_t at = content.find(comment); at != std::string::npos; at = content.find(comment, at + 1)) {
        const std::vector<double> c = numbers_of_mark(content.c_str() + at + comment.size());
        REQUIRE(c.size() == 8);
        // The x values are c[0], c[2], c[4], c[6], the y values c[1], c[3], c[5], c[7], whichever way the arms point.
        const double x0 = std::min(std::min(c[0], c[2]), std::min(c[4], c[6]));
        const double x1 = std::max(std::max(c[0], c[2]), std::max(c[4], c[6]));
        const double y0 = std::min(std::min(c[1], c[3]), std::min(c[5], c[7]));
        const double y1 = std::max(std::max(c[1], c[3]), std::max(c[5], c[7]));
        boxes.push_back(Box{x0, y0, x1, y1});
    }
    return boxes;
}

const loomora_pdf_template_options kA4 = options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0);

} // namespace

TEST_CASE("exports.pdf_header_and_end_of_file", "[exports]") {
    const std::string pdf = render(kA4, grid_nails());
    REQUIRE(pdf.compare(0, 9, "%PDF-1.4\n") == 0);
    REQUIRE(pdf.size() >= 6);
    REQUIRE(pdf.compare(pdf.size() - 6, 6, "%%EOF\n") == 0);
}

TEST_CASE("exports.pdf_xref_offsets_point_at_objects", "[exports]") {
    const std::string pdf = render(kA4, grid_nails());
    const size_t start = pdf.rfind("startxref\n");
    REQUIRE(start != std::string::npos);
    const size_t xref_at = static_cast<size_t>(std::strtoull(pdf.c_str() + start + 10, nullptr, 10));
    REQUIRE(pdf.compare(xref_at, 7, "xref\n0 ") == 0);
    const size_t count_at = xref_at + 7;
    const size_t objects = static_cast<size_t>(std::strtoull(pdf.c_str() + count_at, nullptr, 10));
    REQUIRE(objects >= 4);
    // Entry 0 is the free head; entries 1 to objects - 1 are 20 bytes each: ten digits of offset, then
    // " 00000 n \n". Each offset must point at "<number> 0 obj".
    size_t at = pdf.find('\n', count_at) + 1;
    REQUIRE(pdf.compare(at, 20, "0000000000 65535 f \n") == 0);
    at += 20;
    for (size_t n = 1; n < objects; ++n, at += 20) {
        const std::string entry = pdf.substr(at, 20);
        REQUIRE(entry.substr(10) == " 00000 n \n");
        const size_t offset = static_cast<size_t>(std::strtoull(entry.c_str(), nullptr, 10));
        const std::string header = std::to_string(n) + " 0 obj\n";
        REQUIRE(pdf.compare(offset, header.size(), header) == 0);
    }
    REQUIRE(pdf.compare(at, 8, "trailer\n") == 0);
    const std::string size_entry = "/Size " + std::to_string(objects) + " /Root 1 0 R";
    REQUIRE(pdf.find(size_entry, at) != std::string::npos);
}

TEST_CASE("exports.pdf_stream_lengths_match_their_data", "[exports]") {
    const std::string pdf = render(kA4, grid_nails());
    size_t at = 0;
    size_t streams = 0;
    while ((at = pdf.find("/Length ", at)) != std::string::npos) {
        const size_t length = static_cast<size_t>(std::strtoull(pdf.c_str() + at + 8, nullptr, 10));
        const size_t data = pdf.find("stream\n", at) + 7;
        REQUIRE(pdf.compare(data + length, 10, "\nendstream") == 0);
        at = data + length;
        ++streams;
    }
    REQUIRE(streams == 2); // one content stream per page
    REQUIRE(count_of(pdf, "/Filter /FlateDecode") == 2);
}

TEST_CASE("exports.pdf_identical_bytes_on_two_runs", "[exports]") {
    std::vector<loomora_nail> nails;
    for (int i = 0; i < 2000; ++i)
        nails.push_back(nail_at(-500.0 + (i * 37) % 1000, -250.0 + (i * 53) % 500, 1.0 + (i % 7) * 0.5));
    const loomora_pdf_template_options big = options(1000.0, 500.0, 75.0, LOOMORA_PAGE_A3, 12.5);
    const std::string first = render(big, nails);
    const std::string second = render(big, nails);
    REQUIRE(first.size() > 1000);
    REQUIRE(first == second);
    REQUIRE(render(kA4, grid_nails()) == render(kA4, grid_nails()));
}

TEST_CASE("exports.pdf_page_count_300x200_a4_overlap_10", "[exports]") {
    // A4 is 210 x 297 mm; the window of a tile is the whole page (no glue margin). The frame at 100 % is
    // 300 x 200 mm. Along x the frame does not fit one window (300 > 210), the step between two tiles is
    // 210 - 10 = 200 mm, so the columns are ceil((300 - 10) / 200) = ceil(1.45) = 2: the second tile starts
    // at 200 mm and ends at 410 mm. Along y, 200 <= 297: one row. Two pages in all.
    const std::string pdf = render(kA4, grid_nails());
    REQUIRE(count_of(pdf, "/Type /Page /") == 2);
    REQUIRE(count_of(pdf, "/Type /Pages /") == 1);
    REQUIRE(pdf.find("/Count 2 >>") != std::string::npos);
    // 595.276 x 841.89 points: 210 x 297 mm at 72 / 25.4 points per millimetre.
    REQUIRE(pdf.find("/MediaBox [0 0 595.276 841.89]") != std::string::npos);
}

TEST_CASE("exports.pdf_page_count_1000x200_a3_overlap_10", "[exports]") {
    // A3 is 297 x 420 mm; the window is the whole page, 297 x 420 mm. Step 297 - 10 = 287 mm. Columns:
    // ceil((1000 - 10) / 287) = ceil(3.45) = 4 (three tiles end at 574 + 297 = 871 mm, short of 1000 mm).
    // Rows: 200 <= 420, one. Four pages.
    const std::string pdf = render(options(1000.0, 200.0, 100.0, LOOMORA_PAGE_A3, 10.0), grid_nails());
    REQUIRE(count_of(pdf, "/Type /Page /") == 4);
    REQUIRE(pdf.find("/MediaBox [0 0 841.89 1190.551]") != std::string::npos);
}

TEST_CASE("exports.pdf_progress_reports_each_page", "[exports]") {
    Collected out;
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 0, collect_sink, &out, collect_progress) == 0);
    REQUIRE(out.progress_done == std::vector<uint64_t>{1, 2});
    REQUIRE(out.progress_total == 2);
}

TEST_CASE("exports.pdf_cancel_by_sink_and_by_progress", "[exports]") {
    Collected sink_refused;
    sink_refused.refuse_sink = true;
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 0, collect_sink, &sink_refused, nullptr) ==
            LOOMORA_ERR_CANCELLED);

    Collected progress_refused;
    progress_refused.refuse_progress = true;
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 0, collect_sink, &progress_refused, collect_progress) ==
            LOOMORA_ERR_CANCELLED);
    REQUIRE(progress_refused.progress_done == std::vector<uint64_t>{1});
}

TEST_CASE("exports.pdf_refuses_bad_arguments", "[exports]") {
    Collected out;
    const std::vector<loomora_nail> none;
    REQUIRE(loomora_export_pdf_template(nullptr, nullptr, 0, collect_sink, &out, nullptr) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 0, nullptr, &out, nullptr) == LOOMORA_ERR_INVALID);
    REQUIRE(loomora_export_pdf_template(&kA4, nullptr, 3, collect_sink, &out, nullptr) == LOOMORA_ERR_INVALID);

    REQUIRE(run(options(300.0, 200.0, 0.0, LOOMORA_PAGE_A4, 10.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(300.0, 200.0, 1001.0, LOOMORA_PAGE_A4, 10.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(300.0, 200.0, 100.0, 3, 10.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(0.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(std::numeric_limits<double>::infinity(), 200.0, 100.0, LOOMORA_PAGE_A4, 10.0), none, out) ==
            LOOMORA_ERR_INVALID);
    // The overlap must stay below the width of the page (210 mm on A4).
    REQUIRE(run(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 210.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, -1.0), none, out) == LOOMORA_ERR_INVALID);
    // A drawing far too large for the page count limit.
    REQUIRE(run(options(1.0e6, 1.0e6, 1000.0, LOOMORA_PAGE_A4, 0.0), none, out) == LOOMORA_ERR_INVALID);

    const std::vector<loomora_nail> bad = {nail_at(0.0, 0.0, 2.0), nail_at(std::nan(""), 0.0, 2.0)};
    REQUIRE(run(kA4, bad, out) == LOOMORA_ERR_INVALID_ITEM);
    const std::vector<loomora_nail> negative = {nail_at(0.0, 0.0, -2.0)};
    REQUIRE(run(kA4, negative, out) == LOOMORA_ERR_INVALID_ITEM);
    REQUIRE(out.bytes.empty());
}

TEST_CASE("exports.pdf_margin_5mm_page_count_and_marks", "[exports]") {
    // A4 is 210 x 297 mm. A print margin of 5 mm on each edge leaves a printable area of 200 x 287 mm: the window
    // of a tile. The frame at 100 % is 300 x 200 mm. Along x, 300 > 200, so the step is 200 - 10 = 190 mm and the
    // columns are ceil((300 - 10) / 190) = ceil(1.526) = 2: the second tile starts at 190 mm and its window runs to
    // 390 mm, past the 300 mm of the frame. Along y, 200 <= 287: one row. Two pages in all.
    const std::string pdf = render(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0), grid_nails());
    REQUIRE(count_of(pdf, "/Type /Page /") == 2);
    REQUIRE(pdf.find("/Count 2 >>") != std::string::npos);
    // Each page: the four marks on the corners of the printable area, 5 mm from the edges, their arms on the page.
    check_marks(pdf, 5.0);
}

TEST_CASE("exports.pdf_margin_1mm_keeps_marks_on_page", "[exports]") {
    // The marks sit on the printable corners, 1 mm from the page edges, and their arms point inwards, so they stay on
    // the page. The printable area is 208 x 295 mm, the step 208 - 10 = 198 mm, the columns
    // ceil((300 - 10) / 198) = ceil(1.465) = 2 and the rows 1: two pages.
    const std::string pdf = render(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0, 1.0), grid_nails());
    REQUIRE(count_of(pdf, "/Type /Page /") == 2);
    check_marks(pdf, 1.0);
}

TEST_CASE("exports.pdf_margin_range_is_0_to_50_mm", "[exports]") {
    // 50 mm is accepted: the printable area is 110 x 197 mm, the columns ceil((300 - 10) / 100) = ceil(2.9) = 3 and
    // the rows ceil((200 - 10) / 187) = ceil(1.016) = 2: six pages.
    const std::vector<loomora_nail> none;
    Collected fifty;
    REQUIRE(run(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0, 50.0), none, fifty) == 0);
    REQUIRE(count_of(fifty.bytes, "/Type /Page /") == 6);

    // 51 mm and a negative margin are refused with LOOMORA_ERR_INVALID, and nothing is written.
    Collected out;
    REQUIRE(run(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0, 51.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(run(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0, -1.0), none, out) == LOOMORA_ERR_INVALID);
    // The overlap must stay below the printable width: 200 mm is not below 210 - 2 * 5 = 200 mm.
    REQUIRE(run(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 200.0, 5.0), none, out) == LOOMORA_ERR_INVALID);
    REQUIRE(out.bytes.empty());

    // The report text of the refusal names the field (the C API returns only the code).
    loomora::exports::TemplateOptions bad;
    bad.width_mm = 300.0;
    bad.height_mm = 200.0;
    bad.scale_percent = 100.0;
    bad.page = loomora::exports::kPageA4;
    bad.overlap_mm = 10.0;
    bad.margin_mm = 51.0;
    NullSink sink;
    try {
        loomora::exports::write_pdf_template(bad, std::vector<loomora::exports::TemplateNail>(), sink,
                                             loomora::exports::TemplateProgress());
        FAIL("a margin of 51 mm was accepted");
    } catch (const loomora::format::FormatError &error) {
        REQUIRE(error.code() == LOOMORA_ERR_INVALID);
        REQUIRE(std::string(error.what()).find("margin_mm") != std::string::npos);
    }
}

TEST_CASE("exports.pdf_caption_clear_of_bands_and_marks", "[exports]") {
    // A4, margin 5 mm, overlap 10 mm, the 300 x 200 mm frame at 100 % (two pages): tile 1 has a right band, tile 2
    // a left band. Points: 1 mm = 2.835 pt; a line of 7 pt takes 7 pt per byte at most.
    // Clearance: the bands reach 5 + 10 = 15 mm from the page edge, the marks 5 + 3 = 8 mm, so clear = 15 mm and the
    // caption origin is 15 + gap 2 = 17 mm. The room is 210 - 2 x 15 - 2 x 2 = 176 mm = 498.9 pt: a line takes at
    // most floor(498.9 / 7) = 71 bytes.
    // Wrap of "Loomora template, scale 100 %, A4, overlap 10 mm, tile 1 of 2 (column 1, row 1)" (79 characters, the two
    // parentheses escaped: 81 bytes): line 1 = "Loomora template, scale 100 %, A4, overlap 10 mm, tile 1 of
    // 2 (column" = 70 bytes; line 2 = "1, row 1)" = 10 bytes (adding "1," would make 73 > 71).
    // Baselines, leading 3.5 mm: line 1 at 17 + 3.5 = 20.5 mm, line 2 at 17 mm.
    // Caption boxes (x from the origin over bytes x 7 pt; y from 0.25 em = 0.62 mm below to 1 em = 2.47 mm above
    // the baseline):
    //   line 1: x [17, 17 + 70 x 7 pt = 17 + 172.9] = [17, 189.9] mm; y [20.5 - 0.62, 20.5 + 2.47] = [19.88, 22.97] mm
    //   line 2: x [17, 17 + 10 x 7 pt = 17 + 24.7] = [17, 41.7] mm;    y [17 - 0.62, 17 + 2.47] = [16.38, 19.47] mm
    // Bands, filled, whichever the tile has: left x [5, 15], y [5, 292]; right x [195, 205], y [5, 292]; bottom
    // x [5, 205], y [5, 15]; top x [5, 205], y [282, 292].
    // Marks (two arms of 3 mm from each printable corner, 5 mm from the edges): bottom left x [5, 8], y [5, 8],
    // bottom right x [202, 205], y [5, 8], top left x [5, 8], y [289, 292], top right x [202, 205], y [289, 292].
    // Line 1 stays left of the right band (189.9 < 195) and of the bottom right mark (189.9 < 202), above the bottom
    // band (19.88 > 15) and the bottom marks (19.88 > 8). Line 2 stays above the bottom band (16.38 > 15) and the bottom
    // marks (16.38 > 8), right of the left band (17 > 15). Both stay below the top band and the top marks (22.97 < 282).
    // No glyph box meets a band or a mark.
    const std::string pdf = render(options(300.0, 200.0, 100.0, LOOMORA_PAGE_A4, 10.0, 5.0), grid_nails());
    const std::vector<std::string> streams = content_streams(pdf);
    REQUIRE(streams.size() == 2);
    const double mm = 72.0 / 25.4;
    const Box bands[4] = {Box{5 * mm, 5 * mm, 15 * mm, 292 * mm}, Box{195 * mm, 5 * mm, 205 * mm, 292 * mm},
                          Box{5 * mm, 5 * mm, 205 * mm, 15 * mm}, Box{5 * mm, 282 * mm, 205 * mm, 292 * mm}};
    for (const std::string &content : streams) {
        const std::vector<Caption> captions = captions_of_page(content);
        REQUIRE(captions.size() == 2);
        REQUIRE(std::fabs(captions[0].x - 17.0 * mm) < 0.01);
        REQUIRE(std::fabs(captions[0].baseline - 20.5 * mm) < 0.01);
        REQUIRE(std::fabs(captions[1].x - 17.0 * mm) < 0.01);
        REQUIRE(std::fabs(captions[1].baseline - 17.0 * mm) < 0.01);
        const std::vector<Box> marks = mark_boxes(content);
        REQUIRE(marks.size() == 4);
        for (const Caption &caption : captions) {
            for (const Box &band : bands)
                REQUIRE(!boxes_overlap(caption.box, band));
            for (const Box &mark : marks)
                REQUIRE(!boxes_overlap(caption.box, mark));
        }
    }
}

namespace {

// True when one of the centres lies within 0.01 mm of (x, y).
bool has_centre(const std::vector<std::pair<double, double> > &centres, double x, double y) {
    for (size_t i = 0; i < centres.size(); ++i)
        if (std::fabs(centres[i].first - x) < 0.01 && std::fabs(centres[i].second - y) < 0.01)
            return true;
    return false;
}

} // namespace

TEST_CASE("exports.pdf_template_numbers_and_crosshair", "[exports]") {
    // One number per nail, its identifier, and the crosshair at the origin of the frame. A 100 x 100 mm frame on A4
    // with a 5 mm margin is one sheet: the origin lies 50 mm plus the margin from the left and the bottom edge.
    std::vector<loomora_nail> nails = {nail_at(0.0, 0.0, 2.0), nail_at(20.0, 0.0, 2.0), nail_at(-30.0, 20.0, 2.0)};
    nails[1].id = 1;
    nails[2].id = 2;
    const std::vector<std::string> streams = content_streams(render(options(100.0, 100.0, 100.0, LOOMORA_PAGE_A4,
                                                                            10.0, 5.0), nails));
    REQUIRE(streams.size() == 1);
    std::vector<std::string> printed;
    const std::vector<nail_plan_read::Text> numbers = numbers_of_page(streams[0]);
    for (size_t i = 0; i < numbers.size(); ++i)
        printed.push_back(numbers[i].text);
    std::sort(printed.begin(), printed.end());
    const std::vector<std::string> want = {"0", "1", "2"};
    REQUIRE(printed == want);
    REQUIRE(has_centre(cross_centres_mm(streams[0]), 55.0, 55.0));
}

TEST_CASE("exports.pdf_template_crosshair_on_sheets_holding_origin", "[exports]") {
    // The 300 x 200 mm frame of kA4 (A4, 10 mm overlap, no margin) has two sheets. The origin is at (150, 100) mm on
    // the first one. The second one starts 200 mm further on the drawing, so its window does not reach the origin.
    const std::vector<std::string> streams = content_streams(render(kA4, std::vector<loomora_nail>()));
    REQUIRE(streams.size() == 2);
    REQUIRE(has_centre(cross_centres_mm(streams[0]), 150.0, 100.0));
    // The registration marks sit on the corners of the page (no margin): no other cross lies inside it.
    const std::vector<std::pair<double, double> > second = cross_centres_mm(streams[1]);
    for (size_t i = 0; i < second.size(); ++i) {
        const bool inside_page = second[i].first > 10.0 && second[i].first < 200.0 && second[i].second > 10.0 &&
                                 second[i].second < 287.0;
        REQUIRE(!inside_page);
    }
}

TEST_CASE("exports.pdf_polygon_is_one_closed_path", "[exports]") {
    // Content::polygon: a move to the first point, a line to each further point, then h and S. One closed path.
    loomora::exports::Content content;
    std::vector<std::pair<double, double> > points;
    points.push_back(std::make_pair(1.0, 2.0));
    points.push_back(std::make_pair(3.0, 4.0));
    points.push_back(std::make_pair(5.0, 6.0));
    content.polygon(points);
    const std::vector<nail_plan_read::Operator> ops = nail_plan_read::operators(content.bytes());
    REQUIRE(ops.size() == 5);
    const std::string names[5] = {"m", "l", "l", "h", "S"};
    for (size_t i = 0; i < 5; ++i)
        REQUIRE(ops[i].name == names[i]);
    REQUIRE(ops[0].numbers.size() == 2);
    REQUIRE(ops[0].numbers[0] == 1.0);
    REQUIRE(ops[0].numbers[1] == 2.0);
    REQUIRE(ops[2].numbers.size() == 2);
    REQUIRE(ops[2].numbers[0] == 5.0);
    REQUIRE(ops[2].numbers[1] == 6.0);
    const std::vector<nail_plan_read::Path> paths = nail_plan_read::paths(ops);
    REQUIRE(paths.size() == 1);
    REQUIRE(paths[0].closed);
    REQUIRE(paths[0].moves == 1);
    REQUIRE(paths[0].points.size() == 3);
}

TEST_CASE("exports.pdf_corner_mark_is_one_cross_line", "[exports]") {
    // Content::corner_mark: the two arms of a registration mark on one line, "x y m x y l x y m x y l S", the shape the
    // checker of the template reads. The horizontal arm ends at (end_x, y), the vertical arm at (x, end_y).
    loomora::exports::Content content;
    content.corner_mark(10.0, 20.0, 13.0, 23.0);
    const std::string bytes = content.bytes();
    REQUIRE(count_of(bytes, "\n") == 1);
    const std::vector<nail_plan_read::Operator> ops = nail_plan_read::operators(bytes);
    REQUIRE(ops.size() == 5);
    const std::string names[5] = {"m", "l", "m", "l", "S"};
    for (size_t i = 0; i < 5; ++i)
        REQUIRE(ops[i].name == names[i]);
    const std::vector<nail_plan_read::Path> paths = nail_plan_read::paths(ops);
    REQUIRE(paths.size() == 1);
    REQUIRE(paths[0].moves == 2);
    REQUIRE(!paths[0].closed);
    REQUIRE(paths[0].points.size() == 4);
    REQUIRE(paths[0].points[0].x == 10.0);
    REQUIRE(paths[0].points[0].y == 20.0);
    REQUIRE(paths[0].points[1].x == 13.0);
    REQUIRE(paths[0].points[1].y == 20.0);
    REQUIRE(paths[0].points[2].x == 10.0);
    REQUIRE(paths[0].points[2].y == 20.0);
    REQUIRE(paths[0].points[3].x == 10.0);
    REQUIRE(paths[0].points[3].y == 23.0);
}
