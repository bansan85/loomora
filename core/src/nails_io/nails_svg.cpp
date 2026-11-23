// SVG nail files: one nail per <circle> (cx, cy, r, id "nail-<n>", data-label, data-kind). A small
// scanner, not an XML parser: it reads the tags, the attributes and their entities and skips the rest.
#include "nails_io/nails_io.hpp"

#include <algorithm>
#include <cstring>

namespace loomora {
namespace nails_io {

namespace {

typedef std::vector<std::pair<std::string, std::string> > Attributes;

bool is_xml_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

const char *find_text(const char *b, const char *e, const char *pattern) {
    return std::search(b, e, pattern, pattern + std::strlen(pattern));
}

bool starts_with(const char *p, const char *e, const char *prefix) {
    const std::size_t n = std::strlen(prefix);
    return static_cast<std::size_t>(e - p) >= n && std::memcmp(p, prefix, n) == 0;
}

void put_utf8(std::string &out, std::uint32_t cp) {
    if (cp < 0x80) {
        out += static_cast<char>(cp);
    } else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

// Replaces the five predefined entities and the numeric references; false for anything else.
bool decode_entities(const std::string &raw, std::string &out) {
    out.clear();
    for (std::size_t i = 0; i < raw.size(); ++i) {
        if (raw[i] != '&') {
            out += raw[i];
            continue;
        }
        const std::size_t semi = raw.find(';', i);
        if (semi == std::string::npos || semi == i + 1)
            return false;
        const std::string name = raw.substr(i + 1, semi - i - 1);
        if (name == "amp")
            out += '&';
        else if (name == "lt")
            out += '<';
        else if (name == "gt")
            out += '>';
        else if (name == "quot")
            out += '"';
        else if (name == "apos")
            out += '\'';
        else if (name[0] == '#') {
            const bool hex = name.size() > 1 && (name[1] == 'x' || name[1] == 'X');
            const std::size_t first = hex ? 2 : 1;
            if (first >= name.size() || name.size() - first > 8)
                return false;
            std::uint32_t cp = 0;
            for (std::size_t k = first; k < name.size(); ++k) {
                const char ch = name[k];
                std::uint32_t d;
                if (ch >= '0' && ch <= '9')
                    d = static_cast<std::uint32_t>(ch - '0');
                else if (hex && ch >= 'a' && ch <= 'f')
                    d = static_cast<std::uint32_t>(ch - 'a' + 10);
                else if (hex && ch >= 'A' && ch <= 'F')
                    d = static_cast<std::uint32_t>(ch - 'A' + 10);
                else
                    return false;
                cp = cp * (hex ? 16 : 10) + d;
            }
            if (cp == 0 || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
                return false;
            put_utf8(out, cp);
        } else {
            return false;
        }
        i = semi;
    }
    return true;
}

const std::string *find_attribute(const Attributes &a, const char *name) {
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i].first == name)
            return &a[i].second;
    return nullptr;
}

// The length of an attribute: a number, optionally followed by mm. Any other unit is refused.
bool svg_length(Collector &c, std::size_t line, const std::string &raw, const char *name, double &value) {
    std::string text;
    if (!decode_entities(raw, text)) {
        c.error(line, "nails.syntax", std::string("the value of ") + name + " has an unknown entity");
        return false;
    }
    const char *b = text.data();
    const char *e = b + text.size();
    while (b < e && is_xml_space(*b))
        ++b;
    while (e > b && is_xml_space(e[-1]))
        --e;
    // The longest prefix that has the shape of a number.
    const char *p = b;
    if (p < e && (*p == '+' || *p == '-'))
        ++p;
    const char *digits = p;
    while (p < e && *p >= '0' && *p <= '9')
        ++p;
    if (p < e && *p == '.') {
        ++p;
        while (p < e && *p >= '0' && *p <= '9')
            ++p;
    }
    const bool has_digit = p > digits && !(p == digits + 1 && *digits == '.');
    if (has_digit && p < e && (*p == 'e' || *p == 'E')) {
        const char *q = p + 1;
        if (q < e && (*q == '+' || *q == '-'))
            ++q;
        const char *exp_digits = q;
        while (q < e && *q >= '0' && *q <= '9')
            ++q;
        if (q > exp_digits)
            p = q;
    }
    const char *number_end = has_digit ? p : b;
    if (!has_digit) {
        double ignored;
        if (parse_number(b, e, ignored) == kNumberNotFinite)
            c.error(line, "nails.not_finite", std::string(name) + " '" + std::string(b, e) + "' is not a finite number");
        else
            c.error(line, "nails.number", std::string(name) + " '" + std::string(b, e) + "' is not a number");
        return false;
    }
    const char *suffix = number_end;
    while (suffix < e && is_xml_space(*suffix))
        ++suffix;
    if (suffix < e) {
        std::string unit(suffix, e);
        for (std::size_t i = 0; i < unit.size(); ++i)
            if (unit[i] >= 'A' && unit[i] <= 'Z')
                unit[i] = static_cast<char>(unit[i] - 'A' + 'a');
        bool letters = true;
        for (std::size_t i = 0; i < unit.size(); ++i)
            if (!((unit[i] >= 'a' && unit[i] <= 'z') || unit[i] == '%'))
                letters = false;
        if (!letters) {
            c.error(line, "nails.number", std::string(name) + " '" + std::string(b, e) + "' is not a number");
            return false;
        }
        if (unit != "mm") {
            c.error(line, "nails.unit",
                    std::string(name) + " '" + std::string(b, e) + "' is not in millimetres (use mm or no unit)");
            return false;
        }
    }
    return number_field(c, line, b, number_end, name, value);
}

struct Open {
    std::string name;
    std::size_t transform_line; // 0: no transform attribute
    bool reported;
    Open() : transform_line(0), reported(false) {}
};

std::string local_name(const std::string &name) {
    const std::size_t colon = name.rfind(':');
    return colon == std::string::npos ? name : name.substr(colon + 1);
}

void read_circle(const Attributes &a, std::size_t line, std::uint64_t index, Collector &c) {
    const std::string *cx = find_attribute(a, "cx");
    const std::string *cy = find_attribute(a, "cy");
    if (cx == nullptr || cy == nullptr) {
        c.error(line, "nails.column", std::string("the circle has no ") + (cx == nullptr ? "cx" : "cy") + " attribute");
        return;
    }
    Nail n;
    n.diameter = kDefaultDiameterMm;
    n.id = static_cast<std::uint32_t>(index);
    if (!svg_length(c, line, *cx, "cx", n.x) || !svg_length(c, line, *cy, "cy", n.y))
        return;
    if (const std::string *r = find_attribute(a, "r")) {
        double radius;
        if (!svg_length(c, line, *r, "r", radius))
            return;
        if (!(radius > 0)) {
            c.error(line, "nails.value", "the radius must be greater than 0");
            return;
        }
        n.diameter = 2 * radius;
    }
    if (const std::string *id = find_attribute(a, "id")) {
        std::string text;
        if (decode_entities(*id, text) && text.compare(0, 5, "nail-") == 0) {
            std::uint32_t v;
            if (!parse_id(text.data() + 5, text.data() + text.size(), v)) {
                c.error(line, "nails.number", "the id '" + text + "' must be nail- followed by an integer");
                return;
            }
            n.id = v;
        }
    }
    if (const std::string *kind = find_attribute(a, "data-kind")) {
        std::string text;
        if (!decode_entities(*kind, text)) {
            c.error(line, "nails.syntax", "data-kind has an unknown entity");
            return;
        }
        if (!parse_kind(text.data(), text.data() + text.size(), n.kind)) {
            c.error(line, "nails.value", "the kind '" + text + "' is not boundary, exclusion_boundary or interior");
            return;
        }
    }
    if (const std::string *label = find_attribute(a, "data-label")) {
        if (!decode_entities(*label, n.label)) {
            c.error(line, "nails.syntax", "data-label has an unknown entity");
            return;
        }
        if (!check_label(c, line, n.label))
            return;
    }
    c.add(line, n);
}

} // namespace

void import_svg(const char *data, std::size_t len, Collector &c) {
    LineCounter lines(data, len);
    const char *p = data;
    const char *const end = data + len;
    std::vector<Open> stack;
    std::uint64_t index = 0;
    while (p < end && !c.stopped()) {
        const char *lt = static_cast<const char *>(std::memchr(p, '<', static_cast<std::size_t>(end - p)));
        if (lt == nullptr)
            break;
        const std::size_t line = lines.line_at(static_cast<std::size_t>(lt - data));
        p = lt;
        if (starts_with(p, end, "<!--")) {
            const char *close = find_text(p + 4, end, "-->");
            if (close == end) {
                c.error(line, "nails.syntax", "a comment is not closed");
                return;
            }
            p = close + 3;
        } else if (starts_with(p, end, "<![CDATA[")) {
            const char *close = find_text(p + 9, end, "]]>");
            if (close == end) {
                c.error(line, "nails.syntax", "a CDATA section is not closed");
                return;
            }
            p = close + 3;
        } else if (starts_with(p, end, "<?")) {
            const char *close = find_text(p + 2, end, "?>");
            if (close == end) {
                c.error(line, "nails.syntax", "a processing instruction is not closed");
                return;
            }
            p = close + 2;
        } else if (starts_with(p, end, "<!")) {
            int brackets = 0;
            const char *q = p + 2;
            for (; q < end && !(*q == '>' && brackets == 0); ++q) {
                if (*q == '[')
                    ++brackets;
                else if (*q == ']')
                    --brackets;
            }
            if (q == end) {
                c.error(line, "nails.syntax", "a declaration is not closed");
                return;
            }
            p = q + 1;
        } else if (starts_with(p, end, "</")) {
            const char *gt = static_cast<const char *>(std::memchr(p, '>', static_cast<std::size_t>(end - p)));
            if (gt == nullptr) {
                c.error(line, "nails.syntax", "an end tag is not closed");
                return;
            }
            const char *b = p + 2;
            const char *e = gt;
            while (e > b && is_xml_space(e[-1]))
                --e;
            const std::string name = local_name(std::string(b, e));
            for (std::size_t i = stack.size(); i > 0; --i)
                if (stack[i - 1].name == name) {
                    stack.resize(i - 1);
                    break;
                }
            p = gt + 1;
        } else {
            // A start tag: name, attributes, then > or />.
            const char *q = p + 1;
            const char *name_b = q;
            while (q < end && !is_xml_space(*q) && *q != '/' && *q != '>')
                ++q;
            const std::string name = local_name(std::string(name_b, q));
            Attributes attrs;
            bool self_closing = false;
            for (;;) {
                while (q < end && is_xml_space(*q))
                    ++q;
                if (q == end) {
                    c.error(line, "nails.syntax", "a tag is not closed");
                    return;
                }
                if (*q == '>') {
                    ++q;
                    break;
                }
                if (*q == '/') {
                    if (q + 1 < end && q[1] == '>') {
                        self_closing = true;
                        q += 2;
                        break;
                    }
                    c.error(line, "nails.syntax", "a / in a tag is not followed by >");
                    return;
                }
                const char *attr_b = q;
                while (q < end && !is_xml_space(*q) && *q != '=' && *q != '>' && *q != '/')
                    ++q;
                const std::string attr(attr_b, q);
                while (q < end && is_xml_space(*q))
                    ++q;
                if (attr.empty() || q == end || *q != '=') {
                    c.error(line, "nails.syntax", "the attribute '" + attr + "' has no value");
                    return;
                }
                ++q;
                while (q < end && is_xml_space(*q))
                    ++q;
                if (q == end || (*q != '"' && *q != '\'')) {
                    c.error(line, "nails.syntax", "the value of the attribute '" + attr + "' is not quoted");
                    return;
                }
                const char quote = *q++;
                const char *close = static_cast<const char *>(std::memchr(q, quote, static_cast<std::size_t>(end - q)));
                if (close == nullptr) {
                    c.error(line, "nails.syntax", "the value of the attribute '" + attr + "' is not closed");
                    return;
                }
                attrs.push_back(std::make_pair(local_name(attr), std::string(q, close)));
                q = close + 1;
            }
            p = q;
            const std::string *transform = find_attribute(attrs, "transform");
            if (name == "circle") {
                bool refused = false;
                if (transform != nullptr) {
                    c.error(line, "nails.svg_transform", "a transform attribute is not supported (user units are millimetres)");
                    refused = true;
                }
                for (std::size_t i = 0; i < stack.size(); ++i)
                    if (stack[i].transform_line != 0 && !stack[i].reported) {
                        stack[i].reported = true;
                        c.error(stack[i].transform_line, "nails.svg_transform",
                                "a transform attribute is not supported (user units are millimetres)");
                        refused = true;
                    } else if (stack[i].transform_line != 0) {
                        refused = true;
                    }
                if (!refused)
                    read_circle(attrs, line, index, c);
                ++index;
            }
            if (!self_closing) {
                Open open;
                open.name = name;
                open.transform_line = transform != nullptr ? line : 0;
                stack.push_back(open);
            }
        }
    }
}

} // namespace nails_io
} // namespace loomora
