#include "nails_io/nails_io.hpp"

#include <cmath>
#include <stdio.h>
#include <cstring>
#include <limits>
#include <map>
#include <utility>

#include <rapidjson/document.h>
#include <rapidjson/memorystream.h>
#include <rapidjson/reader.h>

#include "loomora.h"
#include "format/model/common.hpp"

namespace loomora {
namespace nails_io {

const double kFrameToleranceMm = 0.01;
const double kDefaultDiameterMm = 2.0;
const std::size_t kMaxErrors = 100;
const std::size_t kMaxWarnings = 100;
const std::size_t kMaxLabel = format::model::kMaxLabelBytes;

using format::kError;
using format::kItemNone;
using format::kWarning;

namespace {

const double kDoubleMax = std::numeric_limits<double>::max();

bool finite(double v) { return v >= -kDoubleMax && v <= kDoubleMax; } // false for NaN and infinities

std::uint32_t clamp_line(std::size_t line) {
    return line > 0xFFFFFFFFu ? 0xFFFFFFFFu : static_cast<std::uint32_t>(line);
}

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

bool equals_nocase(const char *b, const char *e, const char *lower) {
    const std::size_t n = std::strlen(lower);
    if (static_cast<std::size_t>(e - b) != n)
        return false;
    for (std::size_t i = 0; i < n; ++i) {
        char c = b[i];
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
        if (c != lower[i])
            return false;
    }
    return true;
}

// Receives the one number of a JSON text.
class NumberHandler : public rapidjson::BaseReaderHandler<rapidjson::UTF8<>, NumberHandler> {
  public:
    NumberHandler() : value(0), seen(false) {}
    bool Int(int v) { return set(static_cast<double>(v)); }
    bool Uint(unsigned v) { return set(static_cast<double>(v)); }
    bool Int64(std::int64_t v) { return set(static_cast<double>(v)); }
    bool Uint64(std::uint64_t v) { return set(static_cast<double>(v)); }
    bool Double(double v) { return set(v); }
    double value;
    bool seen;

  private:
    bool set(double v) {
        value = v;
        seen = true;
        return true;
    }
};

} // namespace

NumberStatus parse_number(const char *b, const char *e, double &value) {
    while (b < e && is_space(*b))
        ++b;
    while (e > b && is_space(e[-1]))
        --e;
    if (b == e)
        return kNumberSyntax;
    const char *p = b;
    bool negative = false;
    if (*p == '+' || *p == '-') {
        negative = *p == '-';
        ++p;
    }
    if (equals_nocase(p, e, "nan") || equals_nocase(p, e, "inf") || equals_nocase(p, e, "infinity"))
        return kNumberNotFinite;
    // Grammar: digits [. digits] | . digits, then an optional exponent.
    const char *int_b = p;
    while (p < e && *p >= '0' && *p <= '9')
        ++p;
    const char *int_e = p;
    const char *frac_b = p, *frac_e = p;
    if (p < e && *p == '.') {
        ++p;
        frac_b = p;
        while (p < e && *p >= '0' && *p <= '9')
            ++p;
        frac_e = p;
    }
    if (int_b == int_e && frac_b == frac_e)
        return kNumberSyntax;
    bool exp_negative = false;
    const char *exp_b = p, *exp_e = p;
    bool has_exp = false;
    if (p < e && (*p == 'e' || *p == 'E')) {
        ++p;
        if (p < e && (*p == '+' || *p == '-')) {
            exp_negative = *p == '-';
            ++p;
        }
        exp_b = p;
        while (p < e && *p >= '0' && *p <= '9')
            ++p;
        exp_e = p;
        if (exp_b == exp_e)
            return kNumberSyntax;
        has_exp = true;
    }
    if (p != e)
        return kNumberSyntax;

    // The JSON text of the same number (no leading zero, a digit on each side of the point), read by the
    // reader of the format: the same exact conversion, whatever the C locale.
    while (int_b < int_e && *int_b == '0')
        ++int_b;
    std::string text;
    text.reserve(static_cast<std::size_t>(e - b) + 4);
    bool all_zero = true;
    for (const char *q = int_b; q < int_e; ++q)
        if (*q != '0')
            all_zero = false;
    for (const char *q = frac_b; q < frac_e; ++q)
        if (*q != '0')
            all_zero = false;
    if (all_zero) { // zero, whatever the exponent
        value = negative ? -0.0 : 0.0;
        return kNumberOk;
    }
    if (negative)
        text += '-';
    if (int_b == int_e)
        text += '0';
    else
        text.append(int_b, int_e);
    text += '.';
    if (frac_b == frac_e)
        text += '0';
    else
        text.append(frac_b, frac_e);
    if (has_exp) {
        while (exp_b < exp_e - 1 && *exp_b == '0')
            ++exp_b;
        text += exp_negative ? "e-" : "e";
        if (exp_e - exp_b > 6)
            text += "999999";
        else
            text.append(exp_b, exp_e);
    }
    rapidjson::MemoryStream stream(text.data(), text.size());
    NumberHandler handler;
    rapidjson::Reader reader;
    const rapidjson::ParseResult result = reader.Parse<rapidjson::kParseFullPrecisionFlag>(stream, handler);
    if (result.Code() == rapidjson::kParseErrorNumberTooBig)
        return kNumberNotFinite;
    if (result.IsError() || !handler.seen)
        return kNumberSyntax;
    if (!finite(handler.value))
        return kNumberNotFinite;
    value = handler.value;
    return kNumberOk;
}

bool number_field(Collector &c, std::size_t line, const char *b, const char *e, const char *name, double &value) {
    const char *t = b;
    while (t < e && is_space(*t))
        ++t;
    if (t == e) {
        c.error(line, "nails.column", std::string("the value of ") + name + " is missing");
        return false;
    }
    switch (parse_number(b, e, value)) {
    case kNumberOk: return true;
    case kNumberNotFinite:
        c.error(line, "nails.not_finite",
                std::string(name) + " '" + std::string(t, e) + "' is not a finite number");
        return false;
    case kNumberSyntax: break;
    }
    c.error(line, "nails.number", std::string(name) + " '" + std::string(t, e) + "' is not a number");
    return false;
}

bool parse_id(const char *b, const char *e, std::uint32_t &value) {
    while (b < e && is_space(*b))
        ++b;
    while (e > b && is_space(e[-1]))
        --e;
    if (b == e || e - b > 10)
        return false;
    std::uint64_t v = 0;
    for (; b < e; ++b) {
        if (*b < '0' || *b > '9')
            return false;
        v = v * 10 + static_cast<std::uint64_t>(*b - '0');
    }
    if (v > 0xFFFFFFFFull)
        return false;
    value = static_cast<std::uint32_t>(v);
    return true;
}

bool parse_kind(const char *b, const char *e, std::uint32_t &kind) {
    while (b < e && is_space(*b))
        ++b;
    while (e > b && is_space(e[-1]))
        --e;
    if (equals_nocase(b, e, "boundary"))
        kind = kBoundary;
    else if (equals_nocase(b, e, "exclusion_boundary"))
        kind = kExclusionBoundary;
    else if (equals_nocase(b, e, "interior"))
        kind = kInterior;
    else
        return false;
    return true;
}

bool valid_utf8(const char *b, const char *e) {
    while (b < e) {
        const unsigned char c = static_cast<unsigned char>(*b);
        std::size_t extra;
        std::uint32_t cp;
        if (c < 0x80) {
            ++b;
            continue;
        } else if (c >= 0xC2 && c <= 0xDF) {
            extra = 1;
            cp = c & 0x1Fu;
        } else if (c >= 0xE0 && c <= 0xEF) {
            extra = 2;
            cp = c & 0x0Fu;
        } else if (c >= 0xF0 && c <= 0xF4) {
            extra = 3;
            cp = c & 0x07u;
        } else {
            return false; // continuation byte, C0, C1, F5 and above
        }
        if (static_cast<std::size_t>(e - b) <= extra)
            return false; // truncated
        for (std::size_t i = 1; i <= extra; ++i) {
            const unsigned char d = static_cast<unsigned char>(b[i]);
            if ((d & 0xC0) != 0x80)
                return false;
            cp = (cp << 6) | (d & 0x3Fu);
        }
        if ((extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000) || cp > 0x10FFFF ||
            (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        b += extra + 1;
    }
    return true;
}

std::string show(double value) {
    char buf[40];
    ::snprintf(buf, sizeof buf, "%.6g", value);
    return buf;
}

std::string show(std::uint64_t value) {
    char buf[32];
    ::snprintf(buf, sizeof buf, "%llu", static_cast<unsigned long long>(value));
    return buf;
}

std::size_t LineCounter::line_at(std::size_t offset) {
    if (offset > len_)
        offset = len_;
    if (offset < pos_) {
        pos_ = 0;
        line_ = 1;
    }
    for (; pos_ < offset; ++pos_)
        if (data_[pos_] == '\n')
            ++line_;
    return line_;
}

// ---- Frame -------------------------------------------------------------------------------------

namespace {

[[noreturn]] void bad_frame(const std::string &why) {
    throw format::FormatError(LOOMORA_ERR_INVALID, "frame_json is not a frame: " + why);
}

double finite_number(const rapidjson::Value &v, const char *what) {
    if (!v.IsNumber() || !finite(v.GetDouble()))
        bad_frame(std::string(what) + " must be a finite number");
    return v.GetDouble();
}

} // namespace

Frame Frame::parse(const char *json, std::size_t len) {
    rapidjson::Document doc;
    rapidjson::MemoryStream stream(json, len);
    doc.ParseStream<rapidjson::kParseFullPrecisionFlag | rapidjson::kParseIterativeFlag>(stream);
    if (doc.HasParseError())
        bad_frame("not valid JSON");
    if (!doc.IsObject())
        bad_frame("not a JSON object");
    Frame frame;
    bool polyline_given = false;
    rapidjson::Value::ConstMemberIterator outline = doc.FindMember("outline");
    if (outline != doc.MemberEnd()) {
        if (!outline->value.IsObject())
            bad_frame("outline must be an object");
        rapidjson::Value::ConstMemberIterator poly = outline->value.FindMember("polyline");
        if (poly != outline->value.MemberEnd()) {
            if (!poly->value.IsArray())
                bad_frame("outline.polyline must be an array");
            polyline_given = true;
            const rapidjson::SizeType n = poly->value.Size();
            if (n != 0 && n < 3)
                bad_frame("outline.polyline needs at least 3 points");
            frame.polygon_.reserve(n);
            for (rapidjson::SizeType i = 0; i < n; ++i) {
                const rapidjson::Value &pt = poly->value[i];
                if (!pt.IsArray() || pt.Size() != 2)
                    bad_frame("a point of outline.polyline must be [x, y]");
                Point q;
                q.x = finite_number(pt[0], "a coordinate of outline.polyline");
                q.y = finite_number(pt[1], "a coordinate of outline.polyline");
                frame.polygon_.push_back(q);
            }
        }
    }
    if (!polyline_given) {
        rapidjson::Value::ConstMemberIterator dims = doc.FindMember("dimensions");
        if (dims != doc.MemberEnd()) {
            if (!dims->value.IsObject())
                bad_frame("dimensions must be an object");
            rapidjson::Value::ConstMemberIterator w = dims->value.FindMember("width_mm");
            rapidjson::Value::ConstMemberIterator h = dims->value.FindMember("height_mm");
            if (w != dims->value.MemberEnd() && h != dims->value.MemberEnd()) {
                const double hw = finite_number(w->value, "width_mm") / 2;
                const double hh = finite_number(h->value, "height_mm") / 2;
                if (!(hw > 0) || !(hh > 0))
                    bad_frame("width_mm and height_mm must be greater than 0");
                Point q;
                q.x = -hw;
                q.y = -hh;
                frame.polygon_.push_back(q);
                q.x = hw;
                frame.polygon_.push_back(q);
                q.y = hh;
                frame.polygon_.push_back(q);
                q.x = -hw;
                frame.polygon_.push_back(q);
            }
        }
    }
    frame.min_x_ = frame.min_y_ = frame.max_x_ = frame.max_y_ = 0;
    for (std::size_t i = 0; i < frame.polygon_.size(); ++i) {
        const Point &q = frame.polygon_[i];
        if (i == 0 || q.x < frame.min_x_)
            frame.min_x_ = q.x;
        if (i == 0 || q.x > frame.max_x_)
            frame.max_x_ = q.x;
        if (i == 0 || q.y < frame.min_y_)
            frame.min_y_ = q.y;
        if (i == 0 || q.y > frame.max_y_)
            frame.max_y_ = q.y;
    }
    return frame;
}

Frame Frame::from_polygon(const std::vector<std::pair<double, double> > &points) {
    Frame frame;
    frame.polygon_.reserve(points.size());
    for (std::size_t i = 0; i < points.size(); ++i) {
        Point q;
        q.x = points[i].first;
        q.y = points[i].second;
        frame.polygon_.push_back(q);
        if (i == 0 || q.x < frame.min_x_)
            frame.min_x_ = q.x;
        if (i == 0 || q.x > frame.max_x_)
            frame.max_x_ = q.x;
        if (i == 0 || q.y < frame.min_y_)
            frame.min_y_ = q.y;
        if (i == 0 || q.y > frame.max_y_)
            frame.max_y_ = q.y;
    }
    return frame;
}

bool Frame::contains(double x, double y) const {
    if (polygon_.empty())
        return true;
    const double tol = kFrameToleranceMm;
    if (x < min_x_ - tol || x > max_x_ + tol || y < min_y_ - tol || y > max_y_ + tol)
        return false;
    bool inside = false;
    const std::size_t n = polygon_.size();
    for (std::size_t i = 0, j = n - 1; i < n; j = i++) {
        const Point &a = polygon_[j];
        const Point &b = polygon_[i];
        // Within the tolerance of the edge a-b.
        const double dx = b.x - a.x, dy = b.y - a.y;
        const double len2 = dx * dx + dy * dy;
        double t = len2 > 0 ? ((x - a.x) * dx + (y - a.y) * dy) / len2 : 0;
        t = t < 0 ? 0 : (t > 1 ? 1 : t);
        const double ex = a.x + t * dx - x, ey = a.y + t * dy - y;
        if (ex * ex + ey * ey <= tol * tol)
            return true;
        // Even-odd crossing of the ray towards +x.
        if ((b.y > y) != (a.y > y) && x < dx * (y - a.y) / dy + a.x)
            inside = !inside;
    }
    return inside;
}

// ---- Collector ---------------------------------------------------------------------------------

void Collector::error(std::size_t line, const char *code, const std::string &what) {
    if (stopped_)
        return;
    const std::string prefix = "line " + show(static_cast<std::uint64_t>(line)) + ": ";
    if (errors_ >= kMaxErrors) {
        report_.add(kError, "nails.too_many_errors", std::string(),
                    prefix + "more than " + show(static_cast<std::uint64_t>(kMaxErrors)) +
                        " errors, the import stopped",
                    kItemNone, clamp_line(line));
        stopped_ = true;
        return;
    }
    ++errors_;
    report_.add(kError, code, std::string(), prefix + what, kItemNone, clamp_line(line));
}

void Collector::add(std::size_t line, const Nail &nail) {
    const std::pair<std::unordered_map<std::uint32_t, std::size_t>::iterator, bool> ins =
        first_line_.insert(std::make_pair(nail.id, line));
    if (!ins.second) {
        error(line, "nails.duplicate_id",
              "the id " + show(static_cast<std::uint64_t>(nail.id)) + " is already used on line " +
                  show(static_cast<std::uint64_t>(ins.first->second)));
        return;
    }
    if (frame_ != nullptr && !frame_->contains(nail.x, nail.y)) {
        error(line, "nails.outside_frame",
              "the nail " + show(static_cast<std::uint64_t>(nail.id)) + " at (" + show(nail.x) + ", " + show(nail.y) +
                  ") is outside the frame");
        return;
    }
    out_.push_back(nail);
}

bool check_label(Collector &c, std::size_t line, const std::string &label) {
    if (label.size() > kMaxLabel) {
        c.error(line, "nails.value",
                "the label is longer than " + show(static_cast<std::uint64_t>(kMaxLabel)) + " bytes");
        return false;
    }
    if (!valid_utf8(label.data(), label.data() + label.size())) {
        c.error(line, "nails.encoding", "the label is not valid UTF-8");
        return false;
    }
    return true;
}

// ---- import ------------------------------------------------------------------------------------

void import_nails(Format format, const char *data, std::size_t len, const Frame *frame, std::vector<Nail> &out,
                  format::Report &report) {
    out.clear();
    Collector c(frame, out, report);
    if (len >= 3 && static_cast<unsigned char>(data[0]) == 0xEF && static_cast<unsigned char>(data[1]) == 0xBB &&
        static_cast<unsigned char>(data[2]) == 0xBF) {
        data += 3;
        len -= 3;
    }
    bool blank = true;
    for (std::size_t i = 0; i < len && blank; ++i)
        blank = is_space(data[i]);
    if (blank) {
        c.error(1, "nails.empty", "the file is empty");
        return;
    }
    switch (format) {
    case kCsv: import_table(data, len, ',', true, c); break;
    case kTsv: import_table(data, len, '\t', false, c); break;
    case kJson: import_json(data, len, c); break;
    case kSvg: import_svg(data, len, c); break;
    case kDxf: import_dxf(data, len, c); break;
    }
    if (!c.has_errors() && out.empty())
        c.error(1, "nails.empty", "the file holds no nail");
    if (c.has_errors())
        out.clear();
}

// ---- validate ----------------------------------------------------------------------------------

namespace {

class Lister {
  public:
    Lister(format::Report &report, format::Severity severity, const char *summary_code, std::size_t cap,
           const char *what)
        : report_(report), severity_(severity), code_(summary_code), cap_(cap), listed_(0), what_(what),
          full_(false) {}
    // Adds the issue; the one after the cap is replaced by a line saying the rest is not listed.
    void add(const char *code, std::uint32_t id, const std::string &message) {
        if (full_)
            return;
        if (listed_ >= cap_) {
            report_.add(severity_, code_, std::string(),
                        "more than " + show(static_cast<std::uint64_t>(cap_)) + " " + what_ + ", the others are not listed",
                        kItemNone, id);
            full_ = true;
            return;
        }
        ++listed_;
        report_.add(severity_, code, std::string(), message, kItemNone, id);
    }
    bool full() const { return full_; }

  private:
    format::Report &report_;
    format::Severity severity_;
    const char *code_;
    std::size_t cap_, listed_;
    const char *what_;
    bool full_;
};

typedef std::pair<long long, long long> Cell;

bool cell_of(double v, double size, long long &cell) {
    const double c = std::floor(v / size);
    if (!(c > -4.0e18 && c < 4.0e18))
        return false;
    cell = static_cast<long long>(c);
    return true;
}

} // namespace

void check_layout_limits(const std::vector<Nail> &nails, const Frame *nailing_area,
                         std::uint32_t max_nails, format::Report &report) {
    if (max_nails != 0 && nails.size() > max_nails)
        report.add(kError, "nails.too_many", std::string(),
                   "the layout has " + show(static_cast<std::uint64_t>(nails.size())) + " nails, and at most " +
                       show(static_cast<std::uint64_t>(max_nails)) + " are allowed",
                   kItemNone, 0);
    if (nailing_area == nullptr)
        return;
    Lister errors(report, kError, "nails.too_many_errors", kMaxErrors, "errors");
    for (std::size_t i = 0; i < nails.size() && !errors.full(); ++i) {
        const Nail &n = nails[i];
        if (finite(n.x) && finite(n.y) && !nailing_area->contains(n.x, n.y))
            errors.add("nails.outside_nailing_area", n.id,
                       "the nail " + show(static_cast<std::uint64_t>(n.id)) + " at (" + show(n.x) +
                           ", " + show(n.y) + ") is outside the nailing area of the layout");
    }
}

void validate_nails(const std::vector<Nail> &nails, const Frame *frame, double min_distance, format::Report &report) {
    Lister errors(report, kError, "nails.too_many_errors", kMaxErrors, "errors");
    std::unordered_map<std::uint32_t, std::size_t> seen;
    for (std::size_t i = 0; i < nails.size() && !errors.full(); ++i) {
        const Nail &n = nails[i];
        const std::uint32_t id = n.id;
        const std::string who = "the nail " + show(static_cast<std::uint64_t>(id));
        const bool xy_finite = finite(n.x) && finite(n.y);
        if (!xy_finite)
            errors.add("nails.not_finite", id, who + " has a coordinate that is not finite");
        if (!finite(n.diameter))
            errors.add("nails.not_finite", id, who + " has a diameter that is not finite");
        else if (!(n.diameter > 0))
            errors.add("nails.value", id, who + " has a diameter that is not greater than 0");
        if (n.kind < kBoundary || n.kind > kInterior)
            errors.add("nails.value", id, who + " has a kind that is not 1, 2 or 3");
        if (!seen.insert(std::make_pair(id, i)).second)
            errors.add("nails.duplicate_id", id, who + " has an id that is already used");
        else if (xy_finite && frame != nullptr && !frame->contains(n.x, n.y))
            errors.add("nails.outside_frame", id,
                       who + " at (" + show(n.x) + ", " + show(n.y) + ") is outside the frame");
    }
    if (!(min_distance > 0) || !finite(min_distance))
        return;
    // Pairs closer than min_distance: a grid of cells of that size, each nail against its 3 x 3 cells.
    std::map<Cell, std::vector<std::size_t> > grid;
    std::vector<Cell> cells(nails.size());
    std::vector<bool> placed(nails.size(), false);
    for (std::size_t i = 0; i < nails.size(); ++i) {
        if (!finite(nails[i].x) || !finite(nails[i].y) ||
            !cell_of(nails[i].x, min_distance, cells[i].first) || !cell_of(nails[i].y, min_distance, cells[i].second))
            continue;
        placed[i] = true;
        grid[cells[i]].push_back(i);
    }
    Lister warnings(report, kWarning, "nails.min_distance", kMaxWarnings, "nails that are too close");
    for (std::size_t i = 0; i < nails.size() && !warnings.full(); ++i) {
        if (!placed[i])
            continue;
        for (long long dx = -1; dx <= 1 && !warnings.full(); ++dx) {
            for (long long dy = -1; dy <= 1 && !warnings.full(); ++dy) {
                std::map<Cell, std::vector<std::size_t> >::const_iterator it =
                    grid.find(Cell(cells[i].first + dx, cells[i].second + dy));
                if (it == grid.end())
                    continue;
                const std::vector<std::size_t> &bucket = it->second;
                for (std::size_t k = 0; k < bucket.size() && !warnings.full(); ++k) {
                    const std::size_t j = bucket[k];
                    if (j <= i)
                        continue;
                    const double ex = nails[j].x - nails[i].x, ey = nails[j].y - nails[i].y;
                    const double d = std::sqrt(ex * ex + ey * ey);
                    if (d < min_distance)
                        warnings.add("nails.min_distance", nails[i].id,
                                     "the nails " + show(static_cast<std::uint64_t>(nails[i].id)) + " and " +
                                         show(static_cast<std::uint64_t>(nails[j].id)) + " are " + show(d) +
                                         " mm apart, less than " + show(min_distance) + " mm");
                }
            }
        }
    }
}

} // namespace nails_io
} // namespace loomora
