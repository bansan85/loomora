// Import and validation of nail tables (spec 004, FR-020): CSV, TSV, JSON, SVG and DXF read from a
// caller buffer, all or nothing. The parsers report every problem as an Issue of the Report whose
// item_id is the 1-based line number (loomora_nails.h lists the codes); an import that has an error
// returns no nail. The C API (c_api_nails.cpp) is a thin layer over this header. Internal header,
// never installed; no exception other than FormatError (LOOMORA_ERR_INVALID, from Frame::parse) and
// std::bad_alloc leaves these functions.
#ifndef LOOMORA_NAILS_IO_NAILS_IO_HPP
#define LOOMORA_NAILS_IO_NAILS_IO_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "format/report.hpp"

namespace loomora {
namespace nails_io {

// The values of LOOMORA_NAILS_* (loomora_nails.h).
enum Format { kCsv = 1, kTsv = 2, kJson = 3, kSvg = 4, kDxf = 5 };

// The values of loomora_nail.kind.
enum NailKind { kBoundary = 1, kExclusionBoundary = 2, kInterior = 3 };

struct Nail {
    std::uint32_t id;
    std::uint32_t kind;
    double x, y;
    double diameter;
    std::string label; // UTF-8, at most kMaxLabel bytes, "" when the nail has none

    Nail() : id(0), kind(kBoundary), x(0), y(0), diameter(0) {}
};

extern const double kFrameToleranceMm;  // 0.01: a nail this close to the outline is inside
extern const double kDefaultDiameterMm; // 2: the diameter of a nail that has none
extern const std::size_t kMaxErrors;    // 100: errors listed before the import stops
extern const std::size_t kMaxWarnings;  // 100: warnings listed by validate_nails
extern const std::size_t kMaxLabel;     // 64 bytes

// The outline the nails must lie in, read from the text of a frame.json.
class Frame {
  public:
    Frame() : min_x_(0), min_y_(0), max_x_(0), max_y_(0) {}

    // Reads `json`: the outline polyline, or the width_mm x height_mm rectangle centered on the origin
    // when there is no polyline (a frame with neither has no outline: everything is inside). Throws
    // FormatError(LOOMORA_ERR_INVALID) when the text is not a JSON object, or a polyline has fewer than
    // 3 points or a point that is not a pair of finite numbers, or a dimension is not a positive finite
    // number.
    static Frame parse(const char *json, std::size_t len);

    // The frame of a closed polygon given as x, y pairs (at least 3 points, finite coordinates).
    static Frame from_polygon(const std::vector<std::pair<double, double> > &points);

    bool has_outline() const { return !polygon_.empty(); }
    // True when (x, y) is inside the outline or within kFrameToleranceMm of it.
    bool contains(double x, double y) const;

  private:
    struct Point {
        double x, y;
    };
    std::vector<Point> polygon_;
    double min_x_, min_y_, max_x_, max_y_;
};

// Parses `len` bytes at `data` as `format`. On return `report` holds the issues; when it has an error
// `out` is empty. `frame` may be null (no frame check).
void import_nails(Format format, const char *data, std::size_t len, const Frame *frame, std::vector<Nail> &out,
                  format::Report &report);

// The checks of loomora_nails_validate: errors first, then the minimum distance warnings. The item_id of
// an issue is the id of the nail.
void validate_nails(const std::vector<Nail> &nails, const Frame *frame, double min_distance, format::Report &report);

// The limits a layout keeps in compute.json (loomora_nails_check_limits): every nail outside
// `nailing_area` (null: no nailing area) is a nails.outside_nailing_area error, and a count above
// `max_nails` (0: no maximum) is one nails.too_many error.
void check_layout_limits(const std::vector<Nail> &nails, const Frame *nailing_area,
                         std::uint32_t max_nails, format::Report &report);

// ---- shared by the parsers (not part of the C API) ----------------------------------------------

// Collects the nails and the issues of one import: the duplicate and frame checks of every format.
class Collector {
  public:
    Collector(const Frame *frame, std::vector<Nail> &out, format::Report &report)
        : frame_(frame), out_(out), report_(report), errors_(0), stopped_(false) {}

    // Reports an error of this code at `line`: the message is "line <line>: <what>". After kMaxErrors errors
    // the next one is replaced by a nails.too_many_errors issue and stopped() becomes true.
    void error(std::size_t line, const char *code, const std::string &what);
    // Adds `nail` read at `line` unless its id is already used or it is outside the frame (each is an error).
    void add(std::size_t line, const Nail &nail);
    bool stopped() const { return stopped_; }
    std::size_t count() const { return out_.size(); }
    bool has_errors() const { return errors_ != 0; }

  private:
    const Frame *frame_;
    std::vector<Nail> &out_;
    format::Report &report_;
    std::size_t errors_;
    bool stopped_;
    std::unordered_map<std::uint32_t, std::size_t> first_line_; // id -> line of its first use
};

enum NumberStatus { kNumberOk, kNumberSyntax, kNumberNotFinite };

// Parses the decimal number in [b, e) (surrounding spaces ignored; locale independent): digits with an
// optional sign, fraction and exponent. "nan", "inf" and "infinity" (any case, optional sign) and a value
// out of the range of a double are kNumberNotFinite; anything else that is not a number is kNumberSyntax.
NumberStatus parse_number(const char *b, const char *e, double &value);

// Reads the number in [b, e) named `name` for the nail at `line`: an empty text is a nails.column error, a
// text that is not a number nails.number, a value that is not finite nails.not_finite. Returns true and sets
// `value` when it is a finite number.
bool number_field(Collector &c, std::size_t line, const char *b, const char *e, const char *name, double &value);

// Parses an identifier: decimal digits only, at most 4294967295.
bool parse_id(const char *b, const char *e, std::uint32_t &value);

// "boundary", "exclusion_boundary" or "interior" (any case, spaces ignored) -> NailKind.
bool parse_kind(const char *b, const char *e, std::uint32_t &kind);

// True when [b, e) is strictly valid UTF-8 (no overlong form, surrogate, value above U+10FFFF, stray
// continuation byte or truncated sequence).
bool valid_utf8(const char *b, const char *e);

// Checks a label read at `line` (UTF-8, at most kMaxLabel bytes); reports and returns false when it is not.
bool check_label(Collector &c, std::size_t line, const std::string &label);

// The 1-based line of a byte offset, for offsets asked in increasing order (restarts when asked back).
class LineCounter {
  public:
    LineCounter(const char *data, std::size_t len) : data_(data), len_(len), pos_(0), line_(1) {}
    std::size_t line_at(std::size_t offset);

  private:
    const char *data_;
    std::size_t len_, pos_, line_;
};

// "%g" text of a number, for the messages.
std::string show(double value);
std::string show(std::uint64_t value);

// The parsers of each format; `data` starts after a byte order mark.
void import_table(const char *data, std::size_t len, char delimiter, bool quotes, Collector &c);
void import_json(const char *data, std::size_t len, Collector &c);
void import_svg(const char *data, std::size_t len, Collector &c);
void import_dxf(const char *data, std::size_t len, Collector &c);

} // namespace nails_io
} // namespace loomora

#endif
