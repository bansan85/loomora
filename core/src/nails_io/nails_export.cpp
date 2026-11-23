// Writers of the nail table formats (spec 004, FR-020). The numbers do not depend on the process locale:
// snprintf prints them with the locale's decimal point, which is replaced by '.', and each one is the
// shortest of 15 to 17 significant digits that parse_number (the importer's reader, exact) reads back as the
// same double; G-code millimetres have 3 decimals. No stream: the Legacy floors build without <iostream>.
#include "nails_io/nails_export.hpp"

#include <clocale>
#include <cstdio>
#include <limits>

#include "format/report.hpp"
#include "loomora.h"

namespace loomora {
namespace nails_io {

namespace {

const double kMinFeedMmPerMin = 0.001;

// The text of a number through snprintf, with the decimal point of the process locale replaced by '.'.
void normalise_point(std::string &text) {
    const std::lconv *lc = std::localeconv();
    const char point = lc != nullptr && lc->decimal_point != nullptr && lc->decimal_point[0] != '\0'
                           ? lc->decimal_point[0]
                           : '.';
    if (point == '.')
        return;
    for (std::size_t i = 0; i < text.size(); ++i)
        if (text[i] == point)
            text[i] = '.';
}

// A finite number of at most 400 characters (a double of 309 digits before the point, a sign and 3 decimals fit).
std::string fixed_text(double value, int decimals) {
    char buf[400];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, value);
    std::string text(buf);
    normalise_point(text);
    return text;
}

std::string general_text(double value, int digits) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*g", digits, value);
    std::string text(buf);
    normalise_point(text);
    return text;
}

// The shortest text of a finite number that reads back as the same double (zero, -0 included, is "0").
std::string number_text(double value) {
    if (value == 0)
        return "0";
    for (int digits = 15; digits < 17; ++digits) {
        const std::string text = general_text(value, digits);
        double back = 0;
        if (parse_number(text.data(), text.data() + text.size(), back) == kNumberOk && back == value)
            return text;
    }
    return general_text(value, 17);
}

// Millimetres and feed of G-code: 3 decimals, and "-0.000" is written "0.000".
std::string gcode_number(double value) {
    std::string text = fixed_text(value, 3);
    if (text == "-0.000")
        text = "0.000";
    return text;
}

const char *kind_name(std::uint32_t kind) {
    switch (kind) {
    case kExclusionBoundary: return "exclusion_boundary";
    case kInterior: return "interior";
    default: return "boundary";
    }
}

// A CSV field: quoted, with its quotes doubled, when it holds a comma, a quote or a line break.
void append_csv_field(std::string &out, const std::string &label) {
    if (label.find_first_of(",\"\r\n") == std::string::npos) {
        out += label;
        return;
    }
    out += '"';
    for (std::size_t i = 0; i < label.size(); ++i) {
        if (label[i] == '"')
            out += '"';
        out += label[i];
    }
    out += '"';
}

// A JSON string: the quote, the backslash and the control characters are escaped; other bytes are UTF-8 as they are.
void append_json_string(std::string &out, const std::string &text) {
    static const char kHex[] = "0123456789abcdef";
    out += '"';
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(text[i]);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) {
                out += "\\u00";
                out += kHex[c >> 4];
                out += kHex[c & 0x0F];
            } else {
                out += static_cast<char>(c);
            }
        }
    }
    out += '"';
}

// The value of an XML attribute: the markup characters, and the tab and the line breaks as references (so
// that the reader keeps them: attribute value normalisation would turn them into spaces).
void append_xml_attribute(std::string &out, const std::string &text) {
    for (std::size_t i = 0; i < text.size(); ++i) {
        switch (text[i]) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        case '\t': out += "&#9;"; break;
        case '\n': out += "&#10;"; break;
        case '\r': out += "&#13;"; break;
        default: out += text[i];
        }
    }
}

// The checks of one label: the size and the encoding of every format, then the characters the format cannot hold.
void check_label(ExportFormat format, const Nail &nail) {
    const std::string &label = nail.label;
    const std::string who = "the label of nail " + show(static_cast<std::uint64_t>(nail.id));
    if (label.size() > kMaxLabel)
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM,
                                  who + " is longer than " + show(static_cast<std::uint64_t>(kMaxLabel)) + " bytes");
    if (!valid_utf8(label.data(), label.data() + label.size()))
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, who + " is not valid UTF-8");
    for (std::size_t i = 0; i < label.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(label[i]);
        bool refused = false;
        switch (format) {
        case kExportTsv: refused = c == '\t' || c == '\r' || c == '\n'; break;
        case kExportDxf: refused = c == '\r' || c == '\n'; break;
        case kExportSvg: refused = c < 0x20 && c != '\t' && c != '\n' && c != '\r'; break;
        default: break;
        }
        if (refused)
            throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, who + " holds a character this format cannot hold");
    }
}

// CSV (',') and TSV ('\t'): the header, then one nail per line, CRLF line ends.
void write_table(std::string &out, const std::vector<Nail> &nails, char sep) {
    out += "id";
    out += sep;
    out += "label";
    out += sep;
    out += "x_mm";
    out += sep;
    out += "y_mm\r\n";
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const Nail &n = nails[i];
        out += show(static_cast<std::uint64_t>(n.id));
        out += sep;
        if (sep == ',')
            append_csv_field(out, n.label);
        else
            out += n.label;
        out += sep;
        out += number_text(n.x);
        out += sep;
        out += number_text(n.y);
        out += "\r\n";
    }
}

// The objects of the nails.json shape: id, label, x and y, one object per line.
void write_json(std::string &out, const std::vector<Nail> &nails) {
    out += "[\n";
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const Nail &n = nails[i];
        out += "  {\"id\": ";
        out += show(static_cast<std::uint64_t>(n.id));
        out += ", \"label\": ";
        append_json_string(out, n.label);
        out += ", \"x\": ";
        out += number_text(n.x);
        out += ", \"y\": ";
        out += number_text(n.y);
        out += i + 1 < nails.size() ? "},\n" : "}\n";
    }
    out += "]\n";
}

// One circle per nail (r = half the diameter), in millimetres; the viewBox is the box around the circles.
void write_svg(std::string &out, const std::vector<Nail> &nails) {
    double min_x = 0, min_y = 0, max_x = 0, max_y = 0;
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const double r = nails[i].diameter / 2;
        const double lo_x = nails[i].x - r, hi_x = nails[i].x + r;
        const double lo_y = nails[i].y - r, hi_y = nails[i].y + r;
        if (i == 0 || lo_x < min_x)
            min_x = lo_x;
        if (i == 0 || hi_x > max_x)
            max_x = hi_x;
        if (i == 0 || lo_y < min_y)
            min_y = lo_y;
        if (i == 0 || hi_y > max_y)
            max_y = hi_y;
    }
    out += "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out += "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"";
    out += number_text(min_x) + " " + number_text(min_y) + " " + number_text(max_x - min_x) + " " +
           number_text(max_y - min_y);
    out += "\">\n";
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const Nail &n = nails[i];
        out += "  <circle id=\"nail-" + show(static_cast<std::uint64_t>(n.id)) + "\" cx=\"" + number_text(n.x) +
               "\" cy=\"" + number_text(n.y) + "\" r=\"" + number_text(n.diameter / 2) + "\"";
        if (!n.label.empty()) {
            out += " data-label=\"";
            append_xml_attribute(out, n.label);
            out += "\"";
        }
        out += " data-kind=\"";
        out += kind_name(n.kind);
        out += "\"/>\n";
    }
    out += "</svg>\n";
}

// ASCII DXF (CRLF): a HEADER with $INSUNITS 4 (millimetres), then one POINT per nail on layer NAILS, with the
// application data LOOMORA (id, label). The label is group 1000, written only when there is one.
void write_dxf(std::string &out, const std::vector<Nail> &nails) {
    out += "0\r\nSECTION\r\n2\r\nHEADER\r\n9\r\n$INSUNITS\r\n70\r\n4\r\n0\r\nENDSEC\r\n";
    out += "0\r\nSECTION\r\n2\r\nENTITIES\r\n";
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const Nail &n = nails[i];
        out += "0\r\nPOINT\r\n8\r\nNAILS\r\n10\r\n";
        out += number_text(n.x);
        out += "\r\n20\r\n";
        out += number_text(n.y);
        out += "\r\n1001\r\nLOOMORA\r\n1071\r\n";
        out += show(static_cast<std::uint64_t>(n.id));
        out += "\r\n";
        if (!n.label.empty()) {
            out += "1000\r\n";
            out += n.label;
            out += "\r\n";
        }
    }
    out += "0\r\nENDSEC\r\n0\r\nEOF\r\n";
}

// Drilling G-code: one G1 move per nail at the feed (millimetres per minute), the id as the comment. The labels
// are not written (no importer reads G-code; the id identifies the nail on the machine).
void write_gcode(std::string &out, const std::vector<Nail> &nails, double feed_mm_min) {
    const std::string feed = gcode_number(feed_mm_min);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        const Nail &n = nails[i];
        out += "G1 X" + gcode_number(n.x) + " Y" + gcode_number(n.y) + " F" + feed + " ; nail " +
               show(static_cast<std::uint64_t>(n.id)) + "\n";
    }
}

} // namespace

void export_nails(ExportFormat format, const std::vector<Nail> &nails, double feed_mm_min, std::string &out) {
    out.clear();
    if (nails.empty())
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "the table holds no nail");
    format::Report report;
    validate_nails(nails, nullptr, 0, report);
    for (std::size_t i = 0; i < report.issues().size(); ++i) {
        const format::Issue &issue = report.issues()[i];
        if (issue.severity == format::kError)
            throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, issue);
    }
    for (std::size_t i = 0; i < nails.size(); ++i)
        check_label(format, nails[i]);
    if (format == kExportGcode &&
        !(feed_mm_min >= kMinFeedMmPerMin && feed_mm_min <= std::numeric_limits<double>::max()))
        throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, "the feed rate must be a finite number of at least 0.001");

    switch (format) {
    case kExportCsv: write_table(out, nails, ','); break;
    case kExportTsv: write_table(out, nails, '\t'); break;
    case kExportJson: write_json(out, nails); break;
    case kExportSvg: write_svg(out, nails); break;
    case kExportDxf: write_dxf(out, nails); break;
    case kExportGcode: write_gcode(out, nails, feed_mm_min); break;
    }
}

} // namespace nails_io
} // namespace loomora
