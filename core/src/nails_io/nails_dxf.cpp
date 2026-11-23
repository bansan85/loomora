// ASCII DXF nail files: one nail per POINT or CIRCLE of the ENTITIES section. Reads the file as
// (group code, value) line pairs; the line number of an error is that of the value it is about, or of the
// group code 0 that starts the entity when the entity as a whole is at fault.
#include "nails_io/nails_io.hpp"

#include <cstring>

namespace loomora {
namespace nails_io {

namespace {

enum Section { kSectionNone, kSectionHeader, kSectionEntities, kSectionOther };

struct Group {
    int code;
    std::size_t code_line;
    std::string value; // without the line end; leading spaces are kept (a label), trailing ones too
};

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r'; }

std::string trimmed(const std::string &s) {
    std::size_t b = 0, e = s.size();
    while (b < e && is_space(s[b]))
        ++b;
    while (e > b && is_space(s[e - 1]))
        --e;
    return s.substr(b, e - b);
}

std::string upper(std::string s) {
    for (std::size_t i = 0; i < s.size(); ++i)
        if (s[i] >= 'a' && s[i] <= 'z')
            s[i] = static_cast<char>(s[i] - 'a' + 'A');
    return s;
}

class Reader {
  public:
    Reader(const char *data, std::size_t len, Collector &c) : p_(data), end_(data + len), line_(0), c_(c) {}

    // 1 a group read, 0 the end of the text, -1 an error reported.
    int next(Group &g) {
        const char *q = p_;
        while (q < end_ && is_space(*q))
            ++q;
        if (q == end_ || (*q == '\n' && only_space_after(q))) {
            p_ = end_;
            return 0;
        }
        std::string code_text;
        if (!line(code_text)) {
            return 0;
        }
        g.code_line = line_;
        const std::string trimmed_code = trimmed(code_text);
        std::uint32_t code;
        if (trimmed_code.empty() || trimmed_code.size() > 4 ||
            !parse_id(trimmed_code.data(), trimmed_code.data() + trimmed_code.size(), code)) {
            c_.error(g.code_line, "nails.syntax", "a group code (an integer) was expected, found '" + trimmed_code + "'");
            return -1;
        }
        g.code = static_cast<int>(code);
        if (!line(g.value)) {
            c_.error(g.code_line, "nails.syntax", "the group code " + show(static_cast<std::uint64_t>(code)) + " has no value");
            return -1;
        }
        return 1;
    }

    std::size_t value_line() const { return line_; }

  private:
    bool only_space_after(const char *q) const {
        for (; q < end_; ++q)
            if (!is_space(*q) && *q != '\n')
                return false;
        return true;
    }

    // The next physical line without its line end; false at the end of the text.
    bool line(std::string &out) {
        if (p_ >= end_)
            return false;
        const char *e = static_cast<const char *>(std::memchr(p_, '\n', static_cast<std::size_t>(end_ - p_)));
        const char *stop = e == nullptr ? end_ : e;
        const char *text_end = stop;
        if (text_end > p_ && text_end[-1] == '\r')
            --text_end;
        out.assign(p_, text_end);
        p_ = e == nullptr ? end_ : e + 1;
        ++line_;
        return true;
    }

    const char *p_;
    const char *end_;
    std::size_t line_;
    Collector &c_;
};

struct Entity {
    bool active, is_nail, bad;
    std::size_t line;
    bool has_x, has_y, has_id, loomora_data;
    Nail nail;
    Entity() { reset(); }
    void reset() {
        active = is_nail = bad = false;
        line = 0;
        has_x = has_y = has_id = loomora_data = false;
        nail = Nail();
        nail.diameter = kDefaultDiameterMm;
    }
};

// Parses the value of a coordinate or radius group; reports at the line of the value.
bool dxf_number(Collector &c, std::size_t line, const std::string &value, const char *name, double &out) {
    return number_field(c, line, value.data(), value.data() + value.size(), name, out);
}

void finish(Entity &e, std::uint64_t &index, Collector &c) {
    if (e.active && e.is_nail) {
        if (!e.bad) {
            if (!e.has_x || !e.has_y)
                c.error(e.line, "nails.column", std::string("the entity has no group ") + (e.has_x ? "20 (y)" : "10 (x)"));
            else {
                if (!e.has_id)
                    e.nail.id = static_cast<std::uint32_t>(index);
                c.add(e.line, e.nail);
            }
        }
        ++index;
    }
    e.reset();
}

} // namespace

void import_dxf(const char *data, std::size_t len, Collector &c) {
    Reader in(data, len, c);
    Section section = kSectionNone;
    bool expect_section_name = false;
    std::string last_variable;
    Entity entity;
    std::uint64_t index = 0;
    Group g;
    for (;;) {
        if (c.stopped())
            return;
        const int st = in.next(g);
        if (st < 0)
            return;
        if (st == 0)
            break;
        const std::size_t value_line = in.value_line();
        if (g.code == 0) {
            finish(entity, index, c);
            expect_section_name = false;
            const std::string kind = upper(trimmed(g.value));
            if (kind == "EOF")
                break;
            if (kind == "SECTION") {
                expect_section_name = true;
                section = kSectionNone;
            } else if (kind == "ENDSEC") {
                section = kSectionNone;
            } else if (section == kSectionEntities) {
                entity.active = true;
                entity.line = g.code_line;
                entity.is_nail = kind == "POINT" || kind == "CIRCLE";
            }
            continue;
        }
        if (expect_section_name && g.code == 2) {
            const std::string name = upper(trimmed(g.value));
            section = name == "HEADER" ? kSectionHeader : name == "ENTITIES" ? kSectionEntities : kSectionOther;
            expect_section_name = false;
            continue;
        }
        if (section == kSectionHeader) {
            if (g.code == 9) {
                last_variable = upper(trimmed(g.value));
            } else if (g.code == 70 && last_variable == "$INSUNITS") {
                last_variable.clear();
                const std::string units = trimmed(g.value);
                if (units != "0" && units != "4")
                    c.error(value_line, "nails.unit",
                            "the drawing unit (INSUNITS " + units + ") is not millimetres or unitless");
            }
            continue;
        }
        if (section != kSectionEntities || !entity.active || !entity.is_nail || entity.bad)
            continue;
        switch (g.code) {
        case 10:
            entity.has_x = dxf_number(c, value_line, g.value, "x (group 10)", entity.nail.x);
            entity.bad = !entity.has_x;
            break;
        case 20:
            entity.has_y = dxf_number(c, value_line, g.value, "y (group 20)", entity.nail.y);
            entity.bad = !entity.has_y;
            break;
        case 40: {
            double radius = 0;
            if (!dxf_number(c, value_line, g.value, "the radius (group 40)", radius)) {
                entity.bad = true;
            } else if (!(radius > 0)) {
                c.error(value_line, "nails.value", "the radius must be greater than 0");
                entity.bad = true;
            } else {
                entity.nail.diameter = 2 * radius;
            }
            break;
        }
        case 8: {
            std::uint32_t kind;
            const std::string layer = trimmed(g.value);
            if (parse_kind(layer.data(), layer.data() + layer.size(), kind))
                entity.nail.kind = kind;
            break;
        }
        case 1001:
            entity.loomora_data = trimmed(g.value) == "LOOMORA";
            break;
        case 1071:
            if (entity.loomora_data) {
                const std::string text = trimmed(g.value);
                if (!parse_id(text.data(), text.data() + text.size(), entity.nail.id)) {
                    c.error(value_line, "nails.number", "the id '" + text + "' is not an integer from 0 to 4294967295");
                    entity.bad = true;
                } else {
                    entity.has_id = true;
                }
            }
            break;
        case 1000:
            if (entity.loomora_data) {
                entity.nail.label = g.value;
                if (!check_label(c, value_line, entity.nail.label))
                    entity.bad = true;
            }
            break;
        default: break;
        }
    }
    finish(entity, index, c);
}

} // namespace nails_io
} // namespace loomora
