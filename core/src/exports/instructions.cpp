// The instructions of a stored result (instructions.hpp) over the project reader and the PDF
// writer.
//
// The lists read the sequence in blocks of kBlockSteps and hand the text to the sink in pieces of
// about kFlushBytes. The data sheet is built in memory first (its pages are small: one line per
// used nail, the drawing of the layout), so a refused or corrupt result writes nothing; then the
// pages go to the PDF writer.
//
// Layout of the sheet, millimetres from the top of an A4 page (210 x 297): the title and four lines
// of summary; the spool table (one row per spool of the selection: length, length with the safety
// margin, steps); the layout drawn to scale in a 180 x 120 mm box, never enlarged; the passes per
// nail (nails with at least one pass, three columns, in identifier order). A table that does not
// fit goes on the next page with its heading. Each page has a footer with its number.
#include "instructions.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "../../include/loomora.h"
#include "format/codec/sequence_codec.hpp"
#include "format/json/json_in.hpp"
#include "format/model/layout.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"

namespace loomora {
namespace exports {

namespace {

using format::FormatError;
using format::ProjectReader;
using format::SequenceStep;

const std::uint64_t kBlockSteps = 4096;     // steps read from the sequence at a time
const std::size_t kFlushBytes = 64 * 1024;  // text handed to the sink at a time
const std::uint64_t kMaxSheetPages = 10000; // the bound of the PDF template too
const double kDefaultMarginPercent = 10.0;
const double kPointsPerMm = 72.0 / 25.4;
const double kPageWidthMm = 210.0; // A4, portrait
const double kPageHeightMm = 297.0;
const double kRuleWidthPt = 0.5;
const double kLeftMm = 15.0;
const double kTopMm = 15.0;     // the first line of a page
const double kBottomMm = 278.0; // no table row goes below this line
const double kFooterMm = 287.0;
const double kDrawingWidthMm = 180.0;
const double kDrawingHeightMm = 120.0;
const double kRowMm = 6.0;     // a row of the spool table
const double kNailRowMm = 5.0; // a row of the nail table (three nails)
const double kGapMm = 8.0;     // between two sections
const double kCaptionMm = 6.0;
const double kNailBlockMm = 62.0; // width of one column of nails in the nail table
const int kNailColumns = 3;
const std::size_t kMaxNameChars = 40;
const std::size_t kMaxLabelChars = 16;
const std::size_t kMaxProjectChars = 90;
const std::size_t kMaxResultChars = 80;

[[noreturn]] void fail(int code, const std::string &message) { throw FormatError(code, message); }

double to_points(double mm) { return mm * kPointsPerMm; }

std::string number_of(std::uint64_t value) {
    std::string text;
    append_integer(text, value);
    return text;
}

std::string decimal_of(double value) {
    std::string text;
    append_number(text, value);
    return text;
}

std::string cut(const std::string &text, std::size_t max) {
    return text.size() <= max ? text : text.substr(0, max);
}

// A text kept on one line of the text list: control characters become spaces.
std::string one_line(const std::string &text) {
    std::string out = text;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(out[i]);
        if (c < 0x20 || c == 0x7F)
            out[i] = ' ';
    }
    return out;
}

const char *type_name(format::StepType type) {
    return type == format::kStepStart ? "start" : type == format::kStepEnd ? "end" : "segment";
}

const char *dir_name(bool ccw) { return ccw ? "CCW" : "CW"; }

// The position in the spool selection of the result of a step, checked (the validator checks it
// too).
std::size_t checked_spool(const format::ResultRecord &record, const SequenceStep &step) {
    if (step.spool_index >= record.result.spools.size())
        fail(LOOMORA_ERR_CORRUPT, "a step refers to a spool that the result does not select");
    return step.spool_index;
}

// The text of the sink: the bytes are handed over in pieces of about kFlushBytes. A refusal by the
// sink cancels the export.
class Output {
  public:
    explicit Output(ByteSink &sink) : sink_(sink) {}

    void add(const std::string &text) {
        buf_ += text;
        if (buf_.size() >= kFlushBytes)
            flush();
    }

    void flush() {
        if (buf_.empty())
            return;
        if (!sink_.write(buf_.data(), buf_.size()))
            fail(LOOMORA_ERR_CANCELLED, "the sink stopped the export");
        buf_.clear();
    }

  private:
    ByteSink &sink_;
    std::string buf_;
};

// The steps of a result, read in blocks in weaving order.
class StepBlocks {
  public:
    StepBlocks(const ProjectReader &reader, std::uint32_t result, std::uint64_t total)
        : reader_(reader), result_(result), total_(total), done_(0) {}

    // Replaces `block` with the next steps; false at the end of the sequence.
    bool next(std::vector<SequenceStep> &block) {
        if (done_ >= total_)
            return false;
        const std::uint64_t left = total_ - done_;
        const std::size_t want = static_cast<std::size_t>(left < kBlockSteps ? left : kBlockSteps);
        reader_.read_steps(result_, done_, want, block);
        if (block.empty())
            fail(LOOMORA_ERR_CORRUPT, "the sequence of the result is shorter than its step count");
        done_ += block.size();
        return true;
    }

    // The steps read so far.
    std::uint64_t done() const { return done_; }

  private:
    const ProjectReader &reader_;
    std::uint32_t result_;
    std::uint64_t total_;
    std::uint64_t done_;
};

// The label of a nail of the layout, looked up once per nail (the reader's lookup reads the block
// of nails that holds the identifier).
class Labels {
  public:
    struct Label {
        bool has;
        std::string text;
        Label() : has(false) {}
    };

    Labels(const ProjectReader &reader, std::uint32_t layout) : reader_(reader), layout_(layout) {}

    const Label &get(std::uint32_t nail) {
        const std::map<std::uint32_t, Label>::const_iterator found = cache_.find(nail);
        if (found != cache_.end())
            return found->second;
        Label label;
        if (!reader_.read_nail_label(layout_, nail, label.text, label.has))
            fail(LOOMORA_ERR_CORRUPT,
                 "a step refers to nail " + number_of(nail) + ", which the layout does not have");
        cache_[nail] = label;
        return cache_[nail];
    }

  private:
    const ProjectReader &reader_;
    std::uint32_t layout_;
    std::map<std::uint32_t, Label> cache_;
};

// One line of the text list: "step=1 nail=12 label=L12 spool=2 dir=CW type=start level=0"
// ("label=-" when the nail has no label).
void text_line(std::string &out, std::uint64_t step, const SequenceStep &s, std::uint32_t spool,
               const Labels::Label &label) {
    out += "step=";
    append_integer(out, step);
    out += " nail=";
    append_integer(out, s.nail_id);
    out += " label=";
    out += label.has ? one_line(label.text) : std::string("-");
    out += " spool=";
    append_integer(out, spool);
    out += " dir=";
    out += dir_name(s.ccw);
    out += " type=";
    out += type_name(s.type);
    out += " level=";
    append_integer(out, s.level);
    out += '\n';
}

// A CSV field (RFC 4180): quoted when it holds a comma, a quote or a line break, the quotes
// doubled.
void csv_field(std::string &out, const std::string &text) {
    if (text.find_first_of(",\"\r\n") == std::string::npos) {
        out += text;
        return;
    }
    out += '"';
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '"')
            out += '"';
        out += text[i];
    }
    out += '"';
}

// One row of the CSV list, in the columns of its header: step,nail,label,spool,dir,type,level.
void csv_row(std::string &out, std::uint64_t step, const SequenceStep &s, std::uint32_t spool,
             const Labels::Label &label) {
    append_integer(out, step);
    out += ',';
    append_integer(out, s.nail_id);
    out += ',';
    csv_field(out, label.has ? label.text : std::string());
    out += ',';
    append_integer(out, spool);
    out += ',';
    out += dir_name(s.ccw);
    out += ',';
    out += type_name(s.type);
    out += ',';
    append_integer(out, s.level);
    out += "\r\n";
}

void write_list(const ProjectReader &reader, const format::ResultRecord &record,
                std::uint32_t result, bool csv, Output &out, const InstructionProgress &progress) {
    const std::uint64_t total = record.result.steps;
    Labels labels(reader, record.result.layout);
    StepBlocks blocks(reader, result, total);
    std::vector<SequenceStep> block;
    std::string line;
    if (csv)
        out.add("step,nail,label,spool,dir,type,level\r\n");
    while (blocks.next(block)) {
        for (std::size_t i = 0; i < block.size(); ++i) {
            const SequenceStep &s = block[i];
            const std::uint64_t step = blocks.done() - block.size() + i + 1;
            const Labels::Label &label = labels.get(s.nail_id);
            const std::uint32_t spool = record.result.spools[checked_spool(record, s)].spool;
            line.clear();
            if (csv)
                csv_row(line, step, s, spool, label);
            else
                text_line(line, step, s, spool, label);
            out.add(line);
        }
        if (progress && !progress(blocks.done(), total))
            fail(LOOMORA_ERR_CANCELLED, "the progress callback stopped the export");
    }
}

// ---- the data sheet
// ------------------------------------------------------------------------------------

double px(double mm) { return to_points(mm); }
double py(double top_mm) {
    return to_points(kPageHeightMm - top_mm);
} // top_mm is measured from the top

// Text whose baseline is at `baseline` millimetres from the top, its left end at `x`.
void text_at(Content &c, double x, double baseline, double size, const std::string &ascii) {
    c.text(px(x), py(baseline), size, ascii);
}

void line_at(Content &c, double x1, double y1, double x2, double y2) {
    c.line(px(x1), py(y1), px(x2), py(y2));
}

void circle_at(Content &c, double cx, double cy, double radius) {
    c.circle(px(cx), py(cy), px(radius));
}

// The pages of the sheet, filled from the top. `y` is the line where the next item starts
// (millimetres from the top of the page).
class Sheet {
  public:
    Sheet() : y_(kTopMm) { new_page(); }

    double y() const { return y_; }
    void advance(double mm) { y_ += mm; }
    void move_to(double y) { y_ = y; }

    // True when `mm` millimetres fit above the bottom line of the table area.
    bool fits(double mm) const { return y_ + mm <= kBottomMm; }

    void new_page() {
        pages_.push_back(Content());
        pages_.back().line_width(kRuleWidthPt);
        y_ = kTopMm;
    }

    Content &current() { return pages_.back(); }
    std::vector<Content> &pages() { return pages_; }

  private:
    std::vector<Content> pages_;
    double y_;
};

// The extent of the layout: its nails with their diameters, in millimetres of the layout.
struct Extent {
    double minx, miny, maxx, maxy;
};

Extent extent_of(const format::model::NailTable &nails) {
    Extent e = {0, 0, 0, 0};
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const double r = nails.diameter[i] / 2;
        const double lo_x = nails.x[i] - r;
        const double hi_x = nails.x[i] + r;
        const double lo_y = nails.y[i] - r;
        const double hi_y = nails.y[i] + r;
        if (i == 0) {
            e.minx = lo_x;
            e.maxx = hi_x;
            e.miny = lo_y;
            e.maxy = hi_y;
        } else {
            e.minx = std::min(e.minx, lo_x);
            e.maxx = std::max(e.maxx, hi_x);
            e.miny = std::min(e.miny, lo_y);
            e.maxy = std::max(e.maxy, hi_y);
        }
    }
    return e;
}

// The layout drawn to scale in the box below the current line: the extent (diameters included)
// fitted in the box and never enlarged. The outline is the rectangle of the extent.
void draw_layout(Sheet &sheet, const format::model::NailTable &nails, const Extent &e) {
    const double width = std::max(e.maxx - e.minx, 1.0);
    const double height = std::max(e.maxy - e.miny, 1.0);
    const double scale =
        std::min(1.0, std::min(kDrawingWidthMm / width, kDrawingHeightMm / height));
    const double left = kLeftMm + (kDrawingWidthMm - width * scale) / 2;
    const double top = sheet.y() + (kDrawingHeightMm - height * scale) / 2;
    const double right = left + width * scale;
    const double bottom = top + height * scale;

    Content &c = sheet.current();
    line_at(c, left, top, right, top);
    line_at(c, right, top, right, bottom);
    line_at(c, right, bottom, left, bottom);
    line_at(c, left, bottom, left, top);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const double cx = left + (nails.x[i] - e.minx) * scale;
        const double cy = top + (e.maxy - nails.y[i]) * scale;
        circle_at(c, cx, cy, nails.diameter[i] / 2 * scale);
    }
    sheet.advance(kDrawingHeightMm);
    text_at(c, kLeftMm, sheet.y() + 4, 7,
            "Nails to scale: " + decimal_of(scale * 100) +
                " % of the actual size; the layout measures " + decimal_of(width) + " x " +
                decimal_of(height) + " mm with the nail diameters.");
    sheet.advance(kCaptionMm);
}

// The header of the spool table at the current line (one row high).
void spool_header(Sheet &sheet, double margin) {
    Content &c = sheet.current();
    const double baseline = sheet.y() + 4.5;
    text_at(c, kLeftMm, baseline, 8, "Spool");
    text_at(c, 32, baseline, 8, "Name");
    text_at(c, 110, baseline, 8, "Length (mm)");
    text_at(c, 145, baseline, 8, "With " + decimal_of(margin) + " % margin (mm)");
    text_at(c, 180, baseline, 8, "Steps");
    line_at(c, kLeftMm, sheet.y() + kRowMm, 195, sheet.y() + kRowMm);
    sheet.advance(kRowMm);
}

// The header of the nail table at the current line (one row high).
void nail_header(Sheet &sheet) {
    Content &c = sheet.current();
    const double baseline = sheet.y() + 3.5;
    for (int b = 0; b < kNailColumns; ++b) {
        const double x = kLeftMm + b * kNailBlockMm;
        text_at(c, x, baseline, 8, "Nail");
        text_at(c, x + 14, baseline, 8, "Label");
        text_at(c, x + 50, baseline, 8, "Passes");
    }
    line_at(c, kLeftMm, sheet.y() + kNailRowMm, 195, sheet.y() + kNailRowMm);
    sheet.advance(kNailRowMm);
}

// The data sheet: the pages are built here and written by write_document.
void build_sheet(const ProjectReader &reader, const format::ResultRecord &record,
                 std::uint32_t result, const InstructionOptions &options,
                 std::vector<Content> &pages) {
    const std::vector<format::model::ResultSpool> &spools = record.result.spools;
    const double margin = options.safety_margin_percent;

    // One pass over the sequence: the passes of each nail and the steps of each spool.
    std::map<std::uint32_t, std::uint64_t> passes;
    std::vector<std::uint64_t> spool_steps(spools.size(), 0);
    StepBlocks blocks(reader, result, record.result.steps);
    std::vector<SequenceStep> block;
    while (blocks.next(block)) {
        for (std::size_t i = 0; i < block.size(); ++i) {
            ++passes[block[i].nail_id];
            ++spool_steps[checked_spool(record, block[i])];
        }
    }

    format::model::NailTable nails;
    reader.load_nails(record.result.layout, nails);
    Labels labels(reader, record.result.layout);

    const std::string title =
        reader.manifest().title.empty() ? std::string("(untitled)") : reader.manifest().title;

    Sheet sheet;
    Content &first = sheet.current();
    text_at(first, kLeftMm, 25, 16, "Loomora data sheet");
    text_at(first, kLeftMm, 33, 10, "Project: " + cut(title, kMaxProjectChars));
    text_at(first, kLeftMm, 39, 10,
            "Result: " + cut(record.result.name, kMaxResultChars) + ", created " +
                record.result.created_at);
    text_at(first, kLeftMm, 45, 10,
            "Steps (lines): " + number_of(record.result.steps) + ", nails in the layout: " +
                number_of(nails.size()) + ", nails with a pass: " + number_of(passes.size()));
    sheet.move_to(55);

    // The spool table: one row per spool of the selection, in the order of the result.
    spool_header(sheet, margin);
    for (std::size_t i = 0; i < spools.size(); ++i) {
        if (!sheet.fits(kRowMm)) {
            sheet.new_page();
            spool_header(sheet, margin);
        }
        const format::SpoolRecord *spool = reader.spool(spools[i].spool);
        Content &c = sheet.current();
        const double baseline = sheet.y() + 4.5;
        text_at(c, kLeftMm, baseline, 8, number_of(spools[i].spool));
        text_at(c, 32, baseline, 8,
                spool == nullptr ? std::string() : cut(spool->spool.name, kMaxNameChars));
        text_at(c, 110, baseline, 8, decimal_of(spools[i].length_mm));
        text_at(c, 145, baseline, 8, decimal_of(spools[i].length_mm * (1 + margin / 100)));
        text_at(c, 180, baseline, 8, number_of(spool_steps[i]));
        sheet.advance(kRowMm);
    }

    // The layout, to scale.
    sheet.advance(kGapMm);
    if (!sheet.fits(kDrawingHeightMm + kCaptionMm)) {
        sheet.new_page();
    }
    if (nails.size() == 0) {
        text_at(sheet.current(), kLeftMm, sheet.y() + 4, 10, "The layout has no nail.");
        sheet.advance(kRowMm);
    } else {
        draw_layout(sheet, nails, extent_of(nails));
    }

    // The passes per nail: the nails with at least one pass, in identifier order (map order).
    sheet.advance(kGapMm);
    if (!sheet.fits(kNailRowMm * 3 + 8)) {
        sheet.new_page();
    }
    text_at(sheet.current(), kLeftMm, sheet.y() + 4, 10,
            "Passes per nail (nails with at least one pass)");
    sheet.advance(8);
    nail_header(sheet);
    std::vector<std::pair<std::uint32_t, std::uint64_t>> used(passes.begin(), passes.end());
    for (std::size_t i = 0; i < used.size(); i += kNailColumns) {
        if (!sheet.fits(kNailRowMm)) {
            sheet.new_page();
            nail_header(sheet);
        }
        Content &c = sheet.current();
        const double baseline = sheet.y() + 3.5;
        for (int b = 0; b < kNailColumns && i + b < used.size(); ++b) {
            const std::pair<std::uint32_t, std::uint64_t> &row = used[i + b];
            const Labels::Label &label = labels.get(row.first);
            const double x = kLeftMm + b * kNailBlockMm;
            text_at(c, x, baseline, 8, number_of(row.first));
            text_at(c, x + 14, baseline, 8,
                    label.has ? cut(one_line(label.text), kMaxLabelChars) : std::string());
            text_at(c, x + 50, baseline, 8, number_of(row.second));
        }
        sheet.advance(kNailRowMm);
    }

    pages.swap(sheet.pages());
    if (pages.size() > kMaxSheetPages)
        fail(LOOMORA_ERR_INVALID, "the data sheet would take more than 10000 pages");
    for (std::size_t i = 0; i < pages.size(); ++i) {
        std::string footer =
            "Loomora data sheet, page " + number_of(i + 1) + " of " + number_of(pages.size());
        text_at(pages[i], kLeftMm, kFooterMm, 7, footer);
    }
}

std::string reference(std::uint32_t num) {
    std::string text;
    append_integer(text, num);
    text += " 0 R";
    return text;
}

// The PDF document of the pages: one Helvetica font, one page per content stream, the progress
// after each.
void write_document(const std::vector<Content> &pages, ByteSink &sink,
                    const InstructionProgress &progress) {
    PdfWriter writer(sink);
    const std::uint32_t catalog = writer.reserve();
    const std::uint32_t tree = writer.reserve();
    const std::uint32_t font = writer.reserve();
    writer.object(
        font, "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica /Encoding /WinAnsiEncoding >>");

    std::string media = "[0 0 ";
    append_number(media, to_points(kPageWidthMm));
    media += ' ';
    append_number(media, to_points(kPageHeightMm));
    media += ']';

    std::vector<std::uint32_t> kids;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        const std::uint32_t content = writer.reserve();
        writer.flate_stream(content, pages[i].bytes());
        const std::uint32_t page = writer.reserve();
        std::string body = "<< /Type /Page /Parent " + reference(tree) + " /MediaBox " + media +
                           " /Contents " + reference(content) + " /Resources << /Font << /F1 " +
                           reference(font) + " >> >> >>";
        writer.object(page, body);
        kids.push_back(page);
        if (progress && !progress(i + 1, pages.size()))
            fail(LOOMORA_ERR_CANCELLED, "the progress callback stopped the export");
    }

    std::string kids_text = "<< /Type /Pages /Kids [";
    for (std::size_t i = 0; i < kids.size(); ++i) {
        if (i != 0)
            kids_text += ' ';
        kids_text += reference(kids[i]);
    }
    kids_text += "] /Count ";
    append_integer(kids_text, kids.size());
    kids_text += " >>";
    writer.object(tree, kids_text);
    writer.object(catalog, "<< /Type /Catalog /Pages " + reference(tree) + " >>");
    writer.finish(catalog);
}

} // namespace

InstructionOptions parse_instruction_options(const char *json, std::size_t len) {
    if (json == nullptr)
        fail(LOOMORA_ERR_INVALID, "the options are missing");
    format::json::Document doc;
    try {
        format::json::parse_document(json, len, doc, "options");
    } catch (const FormatError &) {
        fail(LOOMORA_ERR_INVALID, "the options are not a JSON text");
    }
    if (!doc.IsObject())
        fail(LOOMORA_ERR_INVALID, "the options are not a JSON object");
    InstructionOptions options;
    options.safety_margin_percent = kDefaultMarginPercent;
    if (doc.HasMember("safety_margin_percent")) {
        const format::json::Value &margin = doc["safety_margin_percent"];
        if (!margin.IsNumber() || !(margin.GetDouble() >= 0 && margin.GetDouble() <= 100))
            fail(LOOMORA_ERR_INVALID, "safety_margin_percent must be a number from 0 to 100");
        options.safety_margin_percent = margin.GetDouble();
    }
    return options;
}

void write_instructions(const ProjectReader &reader, std::uint32_t result, int format_id,
                        const InstructionOptions &options, ByteSink &sink,
                        const InstructionProgress &progress) {
    if (format_id != kInstructionsTextList && format_id != kInstructionsCsvList &&
        format_id != kInstructionsSheet)
        fail(LOOMORA_ERR_INVALID, "unknown instruction format");
    const format::ResultRecord *record = reader.result(result);
    if (record == nullptr)
        fail(LOOMORA_ERR_NOT_FOUND, "no result with this identifier");
    if (format_id == kInstructionsSheet) {
        std::vector<Content> pages;
        build_sheet(reader, *record, result, options, pages);
        write_document(pages, sink, progress);
        return;
    }
    Output out(sink);
    write_list(reader, *record, result, format_id == kInstructionsCsvList, out, progress);
    out.flush();
}

} // namespace exports
} // namespace loomora
