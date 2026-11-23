// The machine files of a stored result (machine.hpp) over the project reader.
//
// The G-code, the machine JSON and the machine CSV read the sequence once, in weaving order, in blocks.
// The structured SVG reads it once for its steps (XML comments, in weaving order, as the text lists
// do) and once more for each spool: a layer is the path through the nails of one spool, and the
// weaving order interleaves the spools. The nails of the layout are loaded once (positions and
// labels, read as the validator reads them); a step finds its nail by identifier.
#include "machine.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "../../include/loomora.h"
#include "format/codec/sequence_codec.hpp"
#include "format/json/json_in.hpp"
#include "format/model/layout.hpp"
#include "format/project_reader.hpp"
#include "format/report.hpp"
#include "step_stream.hpp"

namespace loomora {
namespace exports {

namespace {

using format::FormatError;
using format::ProjectReader;
using format::ResultRecord;
using format::SequenceStep;

const double kDefaultFeedRate = 1000.0;
const double kMaxFeedRate = 100000.0;

// The nails of the layout, by identifier. The table is loaded once; a step looks its nail up.
class Nails {
  public:
    Nails(const ProjectReader &reader, std::uint32_t layout)
        : min_x_(0), max_x_(0), min_y_(0), max_y_(0) {
        reader.load_nails(layout, table_);
        for (std::size_t i = 0; i < table_.size(); ++i) {
            index_[table_.id[i]] = i;
            const double x = table_.x[i];
            const double y = table_.y[i];
            if (i == 0 || x < min_x_)
                min_x_ = x;
            if (i == 0 || x > max_x_)
                max_x_ = x;
            if (i == 0 || y < min_y_)
                min_y_ = y;
            if (i == 0 || y > max_y_)
                max_y_ = y;
        }
    }

    // The index of the nail with identifier `id`; LOOMORA_ERR_CORRUPT when the layout has no such nail.
    std::size_t find(std::uint32_t id) const {
        const std::map<std::uint32_t, std::size_t>::const_iterator it = index_.find(id);
        if (it == index_.end())
            fail(LOOMORA_ERR_CORRUPT, "a step refers to a nail that the layout does not have");
        return it->second;
    }

    double x(std::size_t index) const { return table_.x[index]; }
    double y(std::size_t index) const { return table_.y[index]; }

    // The label of the nail at `index`, or null.
    const std::string *label(std::size_t index) const { return table_.label_at(index); }

    // The extent of the nail centres (0 for an empty layout).
    double min_x() const { return min_x_; }
    double max_x() const { return max_x_; }
    double min_y() const { return min_y_; }
    double max_y() const { return max_y_; }

  private:
    format::model::NailTable table_;
    std::map<std::uint32_t, std::size_t> index_;
    double min_x_, max_x_, min_y_, max_y_;
};

// The last step of a spool: the from fields of the machine JSON and CSV (none before its first step).
struct LastStep {
    bool has;
    std::uint32_t nail;
    bool ccw;

    LastStep() : has(false), nail(0), ccw(false) {}
};

void remember(LastStep &last, const SequenceStep &s) {
    last.has = true;
    last.nail = s.nail_id;
    last.ccw = s.ccw;
}

// The label as the text formats write it: on one line, "-" when the nail has none.
std::string label_text(const std::string *label) {
    return label != nullptr ? one_line(*label) : std::string("-");
}

// A label in an XML comment, which cannot hold "--". A label that holds "--" or "%" is written with each
// "%" as %25 and each "-" as %2D; any other label is written as it is.
std::string comment_label(const std::string &text) {
    if (text.find("--") == std::string::npos && text.find('%') == std::string::npos)
        return text;
    std::string out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%')
            out += "%25";
        else if (text[i] == '-')
            out += "%2D";
        else
            out += text[i];
    }
    return out;
}

// The step fields: "step=1 nail=12 label=L12 spool=2 dir=CW type=start level=0".
void step_fields(std::string &out, std::uint64_t step, const SequenceStep &s, std::uint32_t spool,
                 const std::string &label) {
    out += "step=";
    append_integer(out, step);
    out += " nail=";
    append_integer(out, s.nail_id);
    out += " label=";
    out += label;
    out += " spool=";
    append_integer(out, spool);
    out += " dir=";
    out += dir_name(s.ccw);
    out += " type=";
    out += type_name(s.type);
    out += " level=";
    append_integer(out, s.level);
}

// A JSON string: quotes and backslashes escaped, control characters as \u00XX, other bytes as they are.
void json_string(std::string &out, const std::string &text) {
    static const char kHex[] = "0123456789abcdef";
    out += '"';
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == '"') {
            out += "\\\"";
        } else if (c == '\\') {
            out += "\\\\";
        } else if (c < 0x20) {
            out += "\\u00";
            out += kHex[c >> 4];
            out += kHex[c & 0x0F];
        } else {
            out += static_cast<char>(c);
        }
    }
    out += '"';
}

// Calls `each(number, step)` for each step of the result in weaving order (the number counts from 1),
// block by block. After each block `progress` is called with done = `base` plus the steps read so far
// and total = `all`.
template <typename Each>
void walk(const ProjectReader &reader, std::uint32_t result, std::uint64_t count, std::uint64_t base,
          std::uint64_t all, const MachineProgress &progress, Each each) {
    StepBlocks blocks(reader, result, count);
    std::vector<SequenceStep> block;
    while (blocks.next(block)) {
        const std::uint64_t first = blocks.done() - block.size();
        for (std::size_t i = 0; i < block.size(); ++i)
            each(first + i + 1, block[i]);
        if (progress && !progress(base + blocks.done(), all))
            fail(LOOMORA_ERR_CANCELLED, "the progress callback stopped the export");
    }
}

// The weaving G-code: a G1 move to the nail of each step, the step fields in a comment of the same line.
void write_gcode(const ProjectReader &reader, const ResultRecord &record, std::uint32_t result,
                 const MachineOptions &options, Output &out, const MachineProgress &progress) {
    const std::uint64_t total = record.result.steps;
    const Nails nails(reader, record.result.layout);
    std::string feed;
    append_number(feed, options.feed_rate);
    std::string head = "; Loomora weaving G-code: result ";
    append_integer(head, result);
    head += ", ";
    append_integer(head, total);
    head += " steps\nG21 ; millimetres\nG90 ; absolute positions\n";
    out.add(head);
    walk(reader, result, total, 0, total, progress, [&](std::uint64_t number, const SequenceStep &s) {
        const std::size_t i = nails.find(s.nail_id);
        const std::uint32_t spool = record.result.spools[checked_spool(record, s)].spool;
        std::string line = "G1 X";
        append_number(line, nails.x(i));
        line += " Y";
        append_number(line, nails.y(i));
        line += " F";
        line += feed;
        line += " ; ";
        step_fields(line, number, s, spool, label_text(nails.label(i)));
        line += '\n';
        out.add(line);
    });
}

double at_least_one(double value) { return value > 1.0 ? value : 1.0; }

// The structured SVG at 1:1: the steps as XML comments in weaving order, then one group per spool with
// the path through its nails. The layout is moved so that its smallest abscissa is 0 and the Y axis
// points down.
void write_svg(const ProjectReader &reader, const ResultRecord &record, std::uint32_t result, Output &out,
               const MachineProgress &progress) {
    const std::uint64_t total = record.result.steps;
    const std::size_t spools = record.result.spools.size();
    const std::uint64_t all = total * (spools + 1);
    const Nails nails(reader, record.result.layout);
    const double width = at_least_one(nails.max_x() - nails.min_x());
    const double height = at_least_one(nails.max_y() - nails.min_y());

    std::string head = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"";
    append_number(head, width);
    head += "mm\" height=\"";
    append_number(head, height);
    head += "mm\" viewBox=\"0 0 ";
    append_number(head, width);
    head += ' ';
    append_number(head, height);
    head += "\">\n<desc>Loomora weaving path, result ";
    append_integer(head, result);
    head += ", ";
    append_integer(head, total);
    head += " steps; one unit is one millimetre; one layer per spool</desc>\n<g id=\"steps\">\n";
    out.add(head);
    walk(reader, result, total, 0, all, progress, [&](std::uint64_t number, const SequenceStep &s) {
        const std::size_t i = nails.find(s.nail_id);
        const std::uint32_t spool = record.result.spools[checked_spool(record, s)].spool;
        std::string line = "<!-- ";
        step_fields(line, number, s, spool, comment_label(label_text(nails.label(i))));
        line += " -->\n";
        out.add(line);
    });
    out.add("</g>\n");

    for (std::size_t k = 0; k < spools; ++k) {
        std::string open = "<g id=\"layer_spool_";
        append_integer(open, record.result.spools[k].spool);
        open += "\">";
        out.add(open);
        bool first = true;
        walk(reader, result, total, total * (k + 1), all, progress,
             [&](std::uint64_t, const SequenceStep &s) {
                 if (s.spool_index != k)
                     return;
                 const std::size_t i = nails.find(s.nail_id);
                 std::string text = first ? "<path fill=\"none\" stroke=\"#000000\" stroke-width=\"0.1\" d=\"M "
                                          : " L ";
                 first = false;
                 append_number(text, nails.x(i) - nails.min_x());
                 text += ' ';
                 append_number(text, nails.max_y() - nails.y(i));
                 out.add(text);
             });
        out.add(first ? "</g>\n" : "\"/></g>\n");
    }
    out.add("</svg>\n");
}

// The machine JSON: an array with one object per step.
void write_json(const ProjectReader &reader, const ResultRecord &record, std::uint32_t result, Output &out,
                const MachineProgress &progress) {
    const std::uint64_t total = record.result.steps;
    const Nails nails(reader, record.result.layout);
    std::vector<LastStep> last(record.result.spools.size());
    bool first = true;
    out.add("[");
    walk(reader, result, total, 0, total, progress, [&](std::uint64_t number, const SequenceStep &s) {
        const std::size_t k = checked_spool(record, s);
        const std::size_t i = nails.find(s.nail_id);
        const LastStep &prev = last[k];
        std::string text = first ? "\n{" : ",\n{";
        first = false;
        text += "\"step\":";
        append_integer(text, number);
        text += ",\"from_nail\":";
        if (prev.has)
            append_integer(text, prev.nail);
        else
            text += "null";
        text += ",\"from_side\":";
        if (prev.has) {
            text += '"';
            text += dir_name(prev.ccw);
            text += '"';
        } else {
            text += "null";
        }
        text += ",\"to_nail\":";
        append_integer(text, s.nail_id);
        text += ",\"to_side\":\"";
        text += dir_name(s.ccw);
        text += "\",\"spool_id\":";
        append_integer(text, record.result.spools[k].spool);
        text += ",\"type\":\"";
        text += type_name(s.type);
        text += "\",\"level\":";
        append_integer(text, s.level);
        text += ",\"label\":";
        const std::string *label = nails.label(i);
        if (label != nullptr)
            json_string(text, *label);
        else
            text += "null";
        text += '}';
        out.add(text);
        remember(last[k], s);
    });
    out.add("\n]\n");
}

// The machine CSV: a header line with the members of the machine JSON, then one row per step (RFC 4180,
// CRLF). An empty from_nail, from_side or label cell is null.
void write_machine_csv(const ProjectReader &reader, const ResultRecord &record, std::uint32_t result,
                       Output &out, const MachineProgress &progress) {
    const std::uint64_t total = record.result.steps;
    const Nails nails(reader, record.result.layout);
    std::vector<LastStep> last(record.result.spools.size());
    out.add("step,from_nail,from_side,to_nail,to_side,spool_id,type,level,label\r\n");
    walk(reader, result, total, 0, total, progress, [&](std::uint64_t number, const SequenceStep &s) {
        const std::size_t k = checked_spool(record, s);
        const std::size_t i = nails.find(s.nail_id);
        const LastStep &prev = last[k];
        std::string row;
        append_integer(row, number);
        row += ',';
        if (prev.has)
            append_integer(row, prev.nail);
        row += ',';
        if (prev.has)
            row += dir_name(prev.ccw);
        row += ',';
        append_integer(row, s.nail_id);
        row += ',';
        row += dir_name(s.ccw);
        row += ',';
        append_integer(row, record.result.spools[k].spool);
        row += ',';
        row += type_name(s.type);
        row += ',';
        append_integer(row, s.level);
        row += ',';
        const std::string *label = nails.label(i);
        if (label != nullptr)
            csv_field(row, *label);
        row += "\r\n";
        out.add(row);
        remember(last[k], s);
    });
}

} // namespace

MachineOptions parse_machine_options(const char *json, std::size_t len) {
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
    MachineOptions options;
    options.feed_rate = kDefaultFeedRate;
    if (doc.HasMember("feed_rate")) {
        const format::json::Value &feed = doc["feed_rate"];
        if (!feed.IsNumber() || !(feed.GetDouble() > 0 && feed.GetDouble() <= kMaxFeedRate))
            fail(LOOMORA_ERR_INVALID, "feed_rate must be a number above 0 and at most 100000");
        options.feed_rate = feed.GetDouble();
    }
    return options;
}

void write_machine(const ProjectReader &reader, std::uint32_t result, int format_id,
                   const MachineOptions &options, ByteSink &sink, const MachineProgress &progress) {
    if (format_id != kMachineGcode && format_id != kMachineSvg && format_id != kMachineJson &&
        format_id != kMachineCsv)
        fail(LOOMORA_ERR_INVALID, "unknown machine format");
    const ResultRecord *record = reader.result(result);
    if (record == nullptr)
        fail(LOOMORA_ERR_NOT_FOUND, "no result with this identifier");
    Output out(sink);
    switch (format_id) {
    case kMachineGcode:
        write_gcode(reader, *record, result, options, out, progress);
        break;
    case kMachineSvg:
        write_svg(reader, *record, result, out, progress);
        break;
    case kMachineJson:
        write_json(reader, *record, result, out, progress);
        break;
    default:
        write_machine_csv(reader, *record, result, out, progress);
        break;
    }
    out.flush();
}

} // namespace exports
} // namespace loomora
