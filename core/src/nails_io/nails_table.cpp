// CSV and TSV nail tables: a header line, then one nail per line.
#include "nails_io/nails_io.hpp"

#include <cstring>

namespace loomora {
namespace nails_io {

namespace {

enum RecordStatus { kRecordOk, kRecordUnterminated, kRecordBadQuote };

bool is_blank_char(char c) { return c == ' ' || c == '\t' || c == '\r'; }

// Reads one record from `p` (a field is quoted when `quotes` and it starts with a quote: "" is a quote, the
// delimiter and the line break are plain text inside) and leaves `p` after its line break.
RecordStatus read_record(const char *&p, const char *end, char delim, bool quotes, std::vector<std::string> &fields) {
    fields.clear();
    std::string cur;
    for (;;) {
        cur.clear();
        if (quotes && p < end && *p == '"') {
            ++p;
            for (;;) {
                if (p == end)
                    return kRecordUnterminated;
                if (*p == '"') {
                    if (p + 1 < end && p[1] == '"') {
                        cur += '"';
                        p += 2;
                        continue;
                    }
                    ++p;
                    break;
                }
                cur += *p++;
            }
            const bool at_break = p == end || *p == '\n' || (*p == '\r' && (p + 1 == end || p[1] == '\n'));
            if (!at_break && *p != delim)
                return kRecordBadQuote;
            if (p < end && *p == '\r')
                ++p;
        } else {
            while (p < end && *p != delim && *p != '\n')
                cur += *p++;
            if ((p == end || *p == '\n') && !cur.empty() && cur[cur.size() - 1] == '\r')
                cur.erase(cur.size() - 1);
        }
        fields.push_back(cur);
        if (p < end && *p == delim) {
            ++p;
            continue;
        }
        if (p < end && *p == '\n')
            ++p;
        return kRecordOk;
    }
}

std::string lower_trimmed(const std::string &s) {
    std::size_t b = 0, e = s.size();
    while (b < e && is_blank_char(s[b]))
        ++b;
    while (e > b && is_blank_char(s[e - 1]))
        --e;
    std::string out(s, b, e - b);
    for (std::size_t i = 0; i < out.size(); ++i)
        if (out[i] >= 'A' && out[i] <= 'Z')
            out[i] = static_cast<char>(out[i] - 'A' + 'a');
    return out;
}

bool blank_field(const std::string &s) {
    for (std::size_t i = 0; i < s.size(); ++i)
        if (!is_blank_char(s[i]))
            return false;
    return true;
}

struct Columns {
    int id, x, y, label, diameter, kind;
    std::size_t count;
    Columns() : id(-1), x(-1), y(-1), label(-1), diameter(-1), kind(-1), count(0) {}
};

// One data row; reports the first problem of the row and returns.
void read_row(Columns &col, const std::vector<std::string> &f, std::size_t line, std::uint64_t row, Collector &c) {
    if (f.size() != col.count) {
        c.error(line, "nails.column",
                "expected " + show(static_cast<std::uint64_t>(col.count)) + " fields, found " +
                    show(static_cast<std::uint64_t>(f.size())));
        return;
    }
    Nail n;
    n.diameter = kDefaultDiameterMm;
    if (col.id >= 0) {
        const std::string &s = f[static_cast<std::size_t>(col.id)];
        if (blank_field(s)) {
            c.error(line, "nails.column", "the value of id is missing");
            return;
        }
        if (!parse_id(s.data(), s.data() + s.size(), n.id)) {
            c.error(line, "nails.number", "id '" + s + "' is not an integer from 0 to 4294967295");
            return;
        }
    } else {
        n.id = static_cast<std::uint32_t>(row);
    }
    const std::string &sx = f[static_cast<std::size_t>(col.x)];
    const std::string &sy = f[static_cast<std::size_t>(col.y)];
    if (!number_field(c, line, sx.data(), sx.data() + sx.size(), "x", n.x) ||
        !number_field(c, line, sy.data(), sy.data() + sy.size(), "y", n.y))
        return;
    if (col.diameter >= 0) {
        const std::string &s = f[static_cast<std::size_t>(col.diameter)];
        if (!blank_field(s)) {
            if (!number_field(c, line, s.data(), s.data() + s.size(), "diameter", n.diameter))
                return;
            if (!(n.diameter > 0)) {
                c.error(line, "nails.value", "the diameter must be greater than 0");
                return;
            }
        }
    }
    if (col.kind >= 0) {
        const std::string &s = f[static_cast<std::size_t>(col.kind)];
        if (!blank_field(s) && !parse_kind(s.data(), s.data() + s.size(), n.kind)) {
            c.error(line, "nails.value", "the kind '" + s + "' is not boundary, exclusion_boundary or interior");
            return;
        }
    }
    if (col.label >= 0) {
        n.label = f[static_cast<std::size_t>(col.label)];
        if (!check_label(c, line, n.label))
            return;
    }
    c.add(line, n);
}

} // namespace

bool number_field(Collector &c, std::size_t line, const char *b, const char *e, const char *name, double &value);

void import_table(const char *data, std::size_t len, char delimiter, bool quotes, Collector &c) {
    const char *p = data;
    const char *const end = data + len;
    std::size_t line = 1;
    std::vector<std::string> fields;
    Columns col;
    bool have_header = false;
    std::uint64_t row = 0;
    while (p < end && !c.stopped()) {
        // A blank line (spaces, and tabs when the delimiter is not a tab) is skipped.
        const char *q = p;
        while (q < end && (*q == ' ' || *q == '\r' || (*q == '\t' && delimiter != '\t')))
            ++q;
        if (q == end || *q == '\n') {
            p = q < end ? q + 1 : q;
            ++line;
            continue;
        }
        const char *const start = p;
        const std::size_t record_line = line;
        const RecordStatus st = read_record(p, end, delimiter, quotes, fields);
        if (st == kRecordUnterminated) {
            c.error(record_line, "nails.syntax", "a quoted field is not closed");
            return;
        }
        if (st == kRecordBadQuote) {
            c.error(record_line, "nails.syntax", "text follows the closing quote of a field");
            return;
        }
        for (const char *s = start; s < p; ++s)
            if (*s == '\n')
                ++line;
        if (!have_header) {
            have_header = true;
            col.count = fields.size();
            for (std::size_t i = 0; i < fields.size(); ++i) {
                const std::string name = lower_trimmed(fields[i]);
                const int idx = static_cast<int>(i);
                if (name == "id" && col.id < 0)
                    col.id = idx;
                else if ((name == "x" || name == "x_mm") && col.x < 0)
                    col.x = idx;
                else if ((name == "y" || name == "y_mm") && col.y < 0)
                    col.y = idx;
                else if (name == "label" && col.label < 0)
                    col.label = idx;
                else if ((name == "diameter" || name == "diameter_mm") && col.diameter < 0)
                    col.diameter = idx;
                else if (name == "kind" && col.kind < 0)
                    col.kind = idx;
            }
            if (col.x < 0 || col.y < 0) {
                c.error(record_line, "nails.column",
                        std::string("the header has no ") + (col.x < 0 ? "x (or x_mm)" : "y (or y_mm)") + " column");
                return;
            }
            continue;
        }
        read_row(col, fields, record_line, row, c);
        ++row;
    }
}

} // namespace nails_io
} // namespace loomora
