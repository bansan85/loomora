// The tiled template (pdf_template.hpp) over the PDF writer (pdf_writer.hpp).
//
// Geometry, in millimetres of paper. The drawing is the bounding box of the outline at the scale
// (the box of the options without a nailing area), its bottom left corner at (0, 0), and the origin
// of the template is its middle. A tile is a window of the page: the printable area, the page less
// the print margin on each edge (there is no glue margin: gluing is done by the overlap only). The
// windows advance by the window size less the overlap, so two neighbouring tiles share `overlap`
// millimetres. The number of tiles along an axis is the smallest one whose windows cover the
// drawing: one when the drawing fits the window, else ceil((extent - overlap) / (window -
// overlap)), at least 2.
//
// Example (the one of the test of this module): a 300 x 200 mm frame at 100 % on A4 (210 x 297 mm,
// window 210 x 297 mm without margin), overlap 10 mm. Along x, 300 > 210 and the step is 210 - 10 =
// 200 mm, so ceil((300 - 10) / 200) = ceil(1.45) = 2 columns; along y, 200 <= 297 gives one row.
// Two pages. With a margin of 5 mm the window is 200 x 287 mm: ceil((300 - 10) / 190) = 2 columns,
// still two pages.
#include "pdf_template.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "../../include/loomora.h"
#include "format/report.hpp"

namespace loomora {
namespace exports {

namespace {

using loomora::format::FormatError;

const double kMarkArmMm = 3.0;          // the arm of a registration mark, and of the crosshair
const double kCaptionGapMm = 2.0;     // clearance between the caption and the overlap bands and the marks
const double kCaptionLeadingMm = 3.5; // distance between the baselines of two lines of the caption
const double kCaptionSizePt = 7.0;
const double kLineWidthPt = 0.5;
const double kBandDashPt = 3.0; // the overlap bands are dashed: 3 points drawn, 2 points blank
const double kBandGapPt = 2.0;
const double kPointsPerMm = 72.0 / 25.4;
const std::uint64_t kMaxPages = 10000;
const double kMaxMarginMm = 50.0; // the print margin, on each edge of the page
const double kEpsilon = 1e-9; // absorbs the rounding of the quotient of the tile count
const double kNumberSizePt = 6.0;       // the nail numbers
const double kNumberGapMm = 0.5;        // clearance between a nail and its number, on the paper
const double kNumberHalfHeightMm = 1.5; // bounds the glyphs of a number above and below its centre
const double kGlyphEm = 1.1;            // bounds the advance of a glyph: Helvetica advances are about 1 em at most
const double kCapHeightEm = 0.718;      // Helvetica capital height: a number is centred on its capitals

struct PageSize {
    double width_mm;
    double height_mm;
};

PageSize page_size(int page) {
    PageSize size = {210.0, 297.0}; // A4, portrait
    if (page == kPageA3) {
        size.width_mm = 297.0;
        size.height_mm = 420.0;
    }
    return size;
}

// The geometry of the tiling, computed once from the options.
struct Plan {
    std::uint64_t columns;
    std::uint64_t rows;
    double page_width_mm;
    double page_height_mm;
    double margin_mm;        // the print margin on each edge of the page
    double window_width_mm;  // the part of the page a tile shows: the printable area, the page less the margin
    double window_height_mm;
    double step_x_mm;        // distance between the origins of two tiles, on the drawing
    double step_y_mm;
    double centre_x_mm;      // the centre of the box of the outline, in the frame of the nails: the origin
    double centre_y_mm;
    double extent_width_mm;  // the box of the outline at the scale. The origin is at its middle
    double extent_height_mm;
    double scale;            // scale_percent / 100
};

[[noreturn]] void refuse(const std::string &message) { throw FormatError(LOOMORA_ERR_INVALID, message); }

// The number of tiles along one axis (see the comment at the top of the file). Never below 1, and a
// fractional quotient is rounded up after a tolerance, so an exact multiple does not gain a tile.
double tiles_along(double extent, double window, double overlap) {
    if (extent <= window)
        return 1.0;
    const double step = window - overlap;
    return std::max(2.0, std::ceil((extent - overlap) / step - kEpsilon));
}

// A point of an outline, in millimetres in the frame of the nails.
typedef std::pair<double, double> MmPoint;

// The bounding box of an outline, in millimetres in the frame of the nails.
struct Bounds {
    double min_x;
    double min_y;
    double max_x;
    double max_y;
};

// The outline of the sheets: the outline of the nailing area or, without one, the corners of the
// box of the options, centred on the origin.
std::vector<MmPoint> outline_of(const TemplateOptions &options,
                                const TemplateNailingArea &nailing_area) {
    if (!nailing_area.outline.empty())
        return nailing_area.outline;
    if (!(std::isfinite(options.width_mm) && options.width_mm > 0))
        refuse("width_mm must be a positive number");
    if (!(std::isfinite(options.height_mm) && options.height_mm > 0))
        refuse("height_mm must be a positive number");
    const double half_width = options.width_mm / 2;
    const double half_height = options.height_mm / 2;
    std::vector<MmPoint> box;
    box.push_back(MmPoint(-half_width, -half_height));
    box.push_back(MmPoint(half_width, -half_height));
    box.push_back(MmPoint(half_width, half_height));
    box.push_back(MmPoint(-half_width, half_height));
    return box;
}

// The bounding box of an outline, which is not empty.
Bounds bounds_of(const std::vector<MmPoint> &outline) {
    Bounds box = {outline[0].first, outline[0].second, outline[0].first, outline[0].second};
    for (std::size_t i = 1; i < outline.size(); ++i) {
        box.min_x = std::min(box.min_x, outline[i].first);
        box.min_y = std::min(box.min_y, outline[i].second);
        box.max_x = std::max(box.max_x, outline[i].first);
        box.max_y = std::max(box.max_y, outline[i].second);
    }
    return box;
}

Plan make_plan(const TemplateOptions &options, const Bounds &box) {
    if (!(options.scale_percent > 0 && options.scale_percent <= 1000))
        refuse("scale_percent must be above 0 and at most 1000");
    if (options.page != kPageA4 && options.page != kPageA3)
        refuse("page must be LOOMORA_PAGE_A4 or LOOMORA_PAGE_A3");

    const PageSize size = page_size(options.page);
    Plan plan;
    plan.page_width_mm = size.width_mm;
    plan.page_height_mm = size.height_mm;
    if (!(options.margin_mm >= 0 && options.margin_mm <= kMaxMarginMm))
        refuse("margin_mm must be 0 up to 50 mm");
    plan.margin_mm = options.margin_mm;
    plan.window_width_mm = size.width_mm - 2 * options.margin_mm;
    plan.window_height_mm = size.height_mm - 2 * options.margin_mm;
    if (!(options.overlap_mm >= 0 && options.overlap_mm < plan.window_width_mm &&
          options.overlap_mm < plan.window_height_mm))
        refuse("overlap_mm must be 0 or more and less than the width and height of the printable area");
    plan.step_x_mm = plan.window_width_mm - options.overlap_mm;
    plan.step_y_mm = plan.window_height_mm - options.overlap_mm;
    plan.scale = options.scale_percent / 100.0;
    plan.centre_x_mm = (box.min_x + box.max_x) / 2;
    plan.centre_y_mm = (box.min_y + box.max_y) / 2;
    plan.extent_width_mm = (box.max_x - box.min_x) * plan.scale;
    plan.extent_height_mm = (box.max_y - box.min_y) * plan.scale;

    // Counted as doubles first: a huge drawing must not overflow the integer conversion.
    const double columns = tiles_along(plan.extent_width_mm, plan.window_width_mm, options.overlap_mm);
    const double rows = tiles_along(plan.extent_height_mm, plan.window_height_mm, options.overlap_mm);
    if (columns * rows > static_cast<double>(kMaxPages))
        refuse("the template would take more than 10000 pages: use a smaller drawing or scale");
    plan.columns = static_cast<std::uint64_t>(columns);
    plan.rows = static_cast<std::uint64_t>(rows);
    return plan;
}

// A nail in drawing coordinates (paper millimetres at the scale), with its number.
struct DrawnNail {
    double x;
    double y;
    double radius;
    std::string number;
    double number_mm; // a bound on the width of the number, paper millimetres
};

double to_points(double mm) { return mm * kPointsPerMm; }

// The drawing point of a point of the frame: the centre of the box goes to the middle of the drawing.
MmPoint to_drawing(const Plan &plan, double x, double y) {
    return MmPoint((x - plan.centre_x_mm) * plan.scale + plan.extent_width_mm / 2,
                   (y - plan.centre_y_mm) * plan.scale + plan.extent_height_mm / 2);
}

// One overlap band: the dashed outline of the rectangle (x, y, width, height), in millimetres of the page.
void overlap_band(Content &content, double x, double y, double width, double height) {
    content.comment("overlap band");
    content.stroke_rect(to_points(x), to_points(y), to_points(width), to_points(height));
}

// The caption of a tile: the scale, the overlap and the position of the tile.
std::string caption_of(const TemplateOptions &options, std::uint64_t index, std::uint64_t total,
                       std::uint64_t column, std::uint64_t row) {
    std::string text;
    text += "Loomora template, scale ";
    append_number(text, options.scale_percent);
    text += " %, ";
    text += options.page == kPageA3 ? "A3" : "A4";
    text += ", overlap ";
    append_number(text, options.overlap_mm);
    text += " mm, tile ";
    append_integer(text, index + 1);
    text += " of ";
    append_integer(text, total);
    text += " (column ";
    append_integer(text, column + 1);
    text += ", row ";
    append_integer(text, row + 1);
    text += ")";
    return text;
}

// The bytes of one character in the content stream: a parenthesis or a backslash is written with an escape.
std::size_t char_bytes(char c) { return (c == '(' || c == ')' || c == '\\') ? 2 : 1; }

// The bytes of a text in the content stream.
std::size_t literal_bytes(const std::string &text) {
    std::size_t bytes = 0;
    for (std::size_t i = 0; i < text.size(); ++i)
        bytes += char_bytes(text[i]);
    return bytes;
}

// Splits a caption into lines of at most `capacity` literal bytes, at the spaces. A word that does not fit a line
// is broken where the line is full, so every line holds at least one character. Width: one em of the caption size
// per byte, the bound the writer uses for the caption (the widest Helvetica glyph is 1.015 em, and the clearance to
// the page edge covers the excess).
std::vector<std::string> wrap_caption(const std::string &text, std::size_t capacity) {
    std::vector<std::string> lines;
    std::string line;
    std::size_t width = 0; // literal bytes of the line being built
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t end = text.find(' ', start);
        if (end == std::string::npos)
            end = text.size();
        const std::string word = text.substr(start, end - start);
        if (!line.empty() && width + 1 + literal_bytes(word) > capacity) {
            lines.push_back(line);
            line.clear();
            width = 0;
        }
        if (!line.empty()) {
            line += ' ';
            width += 1;
        }
        for (std::size_t i = 0; i < word.size(); ++i) {
            const std::size_t bytes = char_bytes(word[i]);
            if (!line.empty() && width + bytes > capacity) {
                lines.push_back(line);
                line.clear();
                width = 0;
            }
            line += word[i];
            width += bytes;
        }
        start = end + 1;
    }
    if (!line.empty())
        lines.push_back(line);
    return lines;
}

// The nail in drawing millimetres. A position that is not finite or a negative diameter is refused with the index
// of the nail.
DrawnNail drawn_nail(const Plan &plan, std::size_t index, const TemplateNail &nail) {
    if (!(std::isfinite(nail.x) && std::isfinite(nail.y) && std::isfinite(nail.diameter) && nail.diameter >= 0)) {
        std::string message = "nail ";
        append_integer(message, index);
        message += ": x and y must be finite and the diameter a number of 0 or more";
        throw FormatError(LOOMORA_ERR_INVALID_ITEM, message);
    }
    const MmPoint centre = to_drawing(plan, nail.x, nail.y);
    DrawnNail d;
    d.x = centre.first;
    d.y = centre.second;
    d.radius = nail.diameter * plan.scale / 2;
    d.number = nail.number;
    d.number_mm = literal_bytes(nail.number) * kNumberSizePt * kGlyphEm / kPointsPerMm;
    return d;
}

// What the sheets of one template share: the options, the plan, the outline and the nails in
// drawing millimetres, and the nailing area name.
struct Drawing {
    TemplateOptions options;
    Plan plan;
    std::vector<MmPoint> outline;
    std::vector<DrawnNail> nails;
    std::string nailing_area_name;
};

// One sheet: the tile of the drawing it shows, and where the drawing lands on the page (page = drawing + shift).
struct Tile {
    std::uint64_t column;
    std::uint64_t row;
    double origin_x_mm; // lower left corner of the window, in drawing millimetres
    double origin_y_mm;
    double shift_x_mm;
    double shift_y_mm;
};

Tile make_tile(const Plan &plan, std::uint64_t column, std::uint64_t row) {
    Tile tile;
    tile.column = column;
    tile.row = row;
    tile.origin_x_mm = static_cast<double>(column) * plan.step_x_mm;
    tile.origin_y_mm = static_cast<double>(row) * plan.step_y_mm;
    tile.shift_x_mm = plan.margin_mm - tile.origin_x_mm;
    tile.shift_y_mm = plan.margin_mm - tile.origin_y_mm;
    return tile;
}

// The outline of the nailing area, or the box of the options, as one closed path, clipped to the
// window.
void draw_outline(Content &content, const Drawing &drawing, const Tile &tile) {
    std::vector<std::pair<double, double> > page;
    for (std::size_t i = 0; i < drawing.outline.size(); ++i)
        page.push_back(std::make_pair(to_points(drawing.outline[i].first + tile.shift_x_mm),
                                      to_points(drawing.outline[i].second + tile.shift_y_mm)));
    content.comment("outline");
    content.polygon(page);
}

// True when the circle of the nail, or its number, may meet the window of the tile. The number is set right of
// the circle, so the reach of a nail goes further to the right than its circle.
bool may_meet_window(const DrawnNail &nail, const Plan &plan, const Tile &tile) {
    const double right = tile.origin_x_mm + plan.window_width_mm;
    const double top = tile.origin_y_mm + plan.window_height_mm;
    const double half_height = std::max(nail.radius, kNumberHalfHeightMm);
    return nail.x - nail.radius < right &&
           nail.x + nail.radius + kNumberGapMm + nail.number_mm > tile.origin_x_mm &&
           nail.y - half_height < top && nail.y + half_height > tile.origin_y_mm;
}

// The circles of the nails and their numbers, for the nails that may meet the window of the tile. The number
// starts right of the circle and its capitals are centred on the nail.
void draw_nails(Content &content, const Drawing &drawing, const Tile &tile) {
    const Plan &plan = drawing.plan;
    for (std::size_t i = 0; i < drawing.nails.size(); ++i) {
        const DrawnNail &nail = drawing.nails[i];
        // Skipped unless the nail may meet the window: most nails of a large template are on other tiles.
        if (!may_meet_window(nail, plan, tile))
            continue;
        const double x = nail.x + tile.shift_x_mm;
        const double y = nail.y + tile.shift_y_mm;
        content.circle(to_points(x), to_points(y), to_points(nail.radius));
        content.text(to_points(x + nail.radius + kNumberGapMm), to_points(y) - kNumberSizePt * kCapHeightEm / 2,
                     kNumberSizePt, nail.number);
    }
}

// The crosshair at the origin, which is the middle of the drawing, on each sheet whose window holds it.
void draw_crosshair(Content &content, const Drawing &drawing, const Tile &tile) {
    const Plan &plan = drawing.plan;
    const double x = plan.extent_width_mm / 2;
    const double y = plan.extent_height_mm / 2;
    if (x < tile.origin_x_mm || x > tile.origin_x_mm + plan.window_width_mm || y < tile.origin_y_mm ||
        y > tile.origin_y_mm + plan.window_height_mm)
        return;
    content.comment("crosshair");
    content.cross(to_points(x + tile.shift_x_mm), to_points(y + tile.shift_y_mm), to_points(kMarkArmMm));
}

// The overlap bands: a dashed outline over the overlap zone along each edge shared with a neighbouring
// tile. The zone on the left and at the bottom is the first `overlap` millimetres of the window, the one on
// the right and at the top the last ones (the same drawing as the neighbour's). None when the overlap is 0.
void draw_bands(Content &content, const Drawing &drawing, const Tile &tile) {
    const Plan &plan = drawing.plan;
    const double overlap = drawing.options.overlap_mm;
    // The window on the page, in millimetres: from the margin to the page less the margin.
    const double left = plan.margin_mm;
    const double bottom = plan.margin_mm;
    const double right = plan.page_width_mm - plan.margin_mm;
    const double top = plan.page_height_mm - plan.margin_mm;
    if (overlap > 0) {
        content.dash(kBandDashPt, kBandGapPt);
        if (tile.column > 0)
            overlap_band(content, left, bottom, overlap, plan.window_height_mm);
        if (tile.column + 1 < plan.columns)
            overlap_band(content, right - overlap, bottom, overlap, plan.window_height_mm);
        if (tile.row > 0)
            overlap_band(content, left, bottom, plan.window_width_mm, overlap);
        if (tile.row + 1 < plan.rows)
            overlap_band(content, left, top - overlap, plan.window_width_mm, overlap);
    }
}

// Registration marks at the four corners of the printable area, drawn outside the clip. A mark is two arms of
// kMarkArmMm, on one line, from its corner into the printable area, so no arm leaves the page whatever the margin.
void draw_marks(Content &content, const Plan &plan) {
    const double left = plan.margin_mm;
    const double bottom = plan.margin_mm;
    const double right = plan.page_width_mm - plan.margin_mm;
    const double top = plan.page_height_mm - plan.margin_mm;
    // Each corner, with the direction of its arms along x and along y (+1 or -1, into the printable area).
    const double corners[4][4] = {
        {left, bottom, 1, 1}, {right, bottom, -1, 1}, {left, top, 1, -1}, {right, top, -1, -1}};
    for (int i = 0; i < 4; ++i) {
        const double x = corners[i][0];
        const double y = corners[i][1];
        content.comment("registration mark");
        // shortcut: butt caps leave each outer corner about half a line width short (0.18 mm at 1 pt),
        // upgrade with round caps (J 1) when the owner needs exact corners.
        content.corner_mark(to_points(x), to_points(y), to_points(x + corners[i][2] * kMarkArmMm),
                            to_points(y + corners[i][3] * kMarkArmMm));
    }
}

// The caption is wrapped to the room inside the overlap bands and the marks, which lies between
// `clear` and the page less `clear` on each axis: `clear` reaches past every band (margin +
// overlap, from the page edge) and every mark (margin + its arm), so no glyph box meets a band or a
// mark, whatever the margin. Lines start at the bottom left of the room, the first line on top, and
// the nailing area name (if any) is the first line. Width bound: one em of 7 pt per byte.
void draw_caption(Content &content, const Drawing &drawing, const Tile &tile) {
    const Plan &plan = drawing.plan;
    const double clear = plan.margin_mm + std::max(drawing.options.overlap_mm, kMarkArmMm);
    const double room_mm = plan.page_width_mm - 2 * clear - 2 * kCaptionGapMm;
    const std::size_t capacity =
        room_mm > 0 ? static_cast<std::size_t>(room_mm * kPointsPerMm / kCaptionSizePt) : 0;
    const std::uint64_t index = tile.row * plan.columns + tile.column;
    const std::uint64_t total = plan.columns * plan.rows;
    std::vector<std::string> lines =
        wrap_caption(caption_of(drawing.options, index, total, tile.column, tile.row), capacity);
    if (!drawing.nailing_area_name.empty()) {
        const std::vector<std::string> name = wrap_caption(drawing.nailing_area_name, capacity);
        lines.insert(lines.begin(), name.begin(), name.end());
    }
    const double origin_mm = clear + kCaptionGapMm;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const double baseline_mm = origin_mm + static_cast<double>(lines.size() - 1 - i) * kCaptionLeadingMm;
        content.text(to_points(origin_mm), to_points(baseline_mm), kCaptionSizePt, lines[i]);
    }
}

// The content stream of one tile: the drawing clipped to the window (the printable area), the registration
// marks and the caption.
Content tile_content(const Drawing &drawing, const Tile &tile) {
    const Plan &plan = drawing.plan;
    Content content;
    // The drawing, clipped to the window: the printable area.
    content.save_state();
    content.clip_rect(to_points(plan.margin_mm), to_points(plan.margin_mm), to_points(plan.window_width_mm),
                      to_points(plan.window_height_mm));
    content.line_width(kLineWidthPt);
    draw_outline(content, drawing, tile);
    draw_nails(content, drawing, tile);
    draw_crosshair(content, drawing, tile);
    draw_bands(content, drawing, tile);
    content.restore_state();
    draw_marks(content, plan);
    draw_caption(content, drawing, tile);
    return content;
}

std::string reference(std::uint32_t num) {
    std::string text;
    append_integer(text, num);
    text += " 0 R";
    return text;
}

// The drawing of a template. Every refusal of the options, the outline and the nails comes before the first byte.
Drawing prepare_drawing(const TemplateOptions &options, const std::vector<TemplateNail> &nails,
                        const TemplateNailingArea &nailing_area) {
    const std::vector<MmPoint> outline = outline_of(options, nailing_area);
    Drawing drawing;
    drawing.options = options;
    drawing.plan = make_plan(options, bounds_of(outline));
    drawing.nailing_area_name = nailing_area.name;
    for (std::size_t i = 0; i < outline.size(); ++i)
        drawing.outline.push_back(to_drawing(drawing.plan, outline[i].first, outline[i].second));
    drawing.nails.reserve(nails.size());
    for (std::size_t i = 0; i < nails.size(); ++i)
        drawing.nails.push_back(drawn_nail(drawing.plan, i, nails[i]));
    return drawing;
}

} // namespace

void write_nail_template(const TemplateOptions &options, const std::vector<TemplateNail> &nails,
                         const TemplateNailingArea &nailing_area, ByteSink &sink,
                         const TemplateProgress &progress) {
    const Drawing drawing = prepare_drawing(options, nails, nailing_area);
    const Plan &plan = drawing.plan;

    // Object numbers are fixed by the order of creation: 1 catalog, 2 page tree, 3 font, then the
    // content stream and the page of each tile, in tile order.
    PdfWriter writer(sink);
    const std::uint32_t catalog = writer.reserve();
    const std::uint32_t pages = writer.reserve();
    const std::uint32_t font = writer.reserve();
    writer.object(font, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");
    {
        std::string body = "<< /Type /Catalog /Pages ";
        body += reference(pages);
        body += " >>";
        writer.object(catalog, body);
    }

    std::string media_box = "[0 0 ";
    append_number(media_box, to_points(plan.page_width_mm));
    media_box += ' ';
    append_number(media_box, to_points(plan.page_height_mm));
    media_box += ']';

    const std::uint64_t total = plan.columns * plan.rows;
    std::vector<std::uint32_t> kids;
    kids.reserve(static_cast<std::size_t>(total));
    for (std::uint64_t row = 0; row < plan.rows; ++row) {
        for (std::uint64_t column = 0; column < plan.columns; ++column) {
            const std::uint64_t index = row * plan.columns + column;
            const Content content = tile_content(drawing, make_tile(plan, column, row));
            const std::uint32_t content_num = writer.reserve();
            writer.flate_stream(content_num, content.bytes());
            const std::uint32_t page_num = writer.reserve();
            std::string body = "<< /Type /Page /Parent ";
            body += reference(pages);
            body += " /MediaBox ";
            body += media_box;
            body += " /Contents ";
            body += reference(content_num);
            body += " /Resources << /Font << /F1 ";
            body += reference(font);
            body += " >> >> >>";
            writer.object(page_num, body);
            kids.push_back(page_num);
            if (progress && !progress(index + 1, total))
                throw FormatError(LOOMORA_ERR_CANCELLED, "the progress callback stopped the export");
        }
    }

    std::string body = "<< /Type /Pages /Kids [";
    for (std::size_t i = 0; i < kids.size(); ++i) {
        if (i != 0)
            body += ' ';
        body += reference(kids[i]);
    }
    body += "] /Count ";
    append_integer(body, kids.size());
    body += " >>";
    writer.object(pages, body);
    writer.finish(catalog);
}

void write_pdf_template(const TemplateOptions &options, const std::vector<TemplateNail> &nails, ByteSink &sink,
                        const TemplateProgress &progress) {
    write_nail_template(options, nails, TemplateNailingArea(), sink, progress);
}

} // namespace exports
} // namespace loomora
