// Test helper of the nail plan tests (spec 013, T001): reads the sheets of a PDF written by the template writer
// (core/src/exports/pdf_writer.cpp), with the operators, texts and paths of each sheet. Test code only: it adds no
// library API. It is not a PDF parser: it reads the stream objects of the files the library writes.
#ifndef LOOMORA_TESTS_EXPORTS_NAIL_PLAN_READ_HPP
#define LOOMORA_TESTS_EXPORTS_NAIL_PLAN_READ_HPP

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "zlib.h"

namespace nail_plan_read {

// One operator of a content stream and its operands: the numbers in order, and the text of a literal string.
struct Operator {
    std::string name;
    std::vector<double> numbers;
    std::string text; // the literal string operand with its escapes resolved, empty when there is none
};

// A point in PDF points (1/72 inch), the origin at the bottom left of the page.
struct Point {
    double x;
    double y;
};

// A text shown by Tj: its position and size, set by the last Td (or Tm) and Tf before it.
struct Text {
    double x;
    double y;
    double size;
    std::string text;
};

// A stroked path, from its first m to its S: the points of m, l and c in order (a curve keeps its end point only),
// the number of m and of c, and whether h closes it before the stroke.
struct Path {
    std::vector<Point> points;
    std::size_t moves;
    std::size_t curves;
    bool closed;
};

// The inflated text of one FlateDecode stream. Throws std::runtime_error when the data does not inflate.
inline std::string decode_stream(const std::string &data) {
    z_stream zs;
    std::memset(&zs, 0, sizeof zs);
    if (inflateInit(&zs) != Z_OK)
        throw std::runtime_error("zlib could not start the inflate stream");
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.data()));
    zs.avail_in = static_cast<uInt>(data.size());
    std::string out;
    char buf[4096];
    int status = Z_OK;
    while (status == Z_OK) {
        zs.next_out = reinterpret_cast<Bytef *>(buf);
        zs.avail_out = static_cast<uInt>(sizeof buf);
        status = inflate(&zs, Z_NO_FLUSH);
        out.append(buf, sizeof buf - zs.avail_out);
    }
    inflateEnd(&zs);
    if (status != Z_STREAM_END)
        throw std::runtime_error("a content stream does not inflate");
    return out;
}

// The content stream of every page, in page order. A stream is framed by its /Length entry: its data follows the
// keyword "stream" and a newline, and ends right before "\nendstream". Throws std::runtime_error on a stream that is
// not framed so, or that does not inflate.
inline std::vector<std::string> sheets(const std::string &pdf_bytes) {
    std::vector<std::string> out;
    std::size_t at = 0;
    while ((at = pdf_bytes.find("/Length ", at)) != std::string::npos) {
        const std::size_t keyword = pdf_bytes.find("stream\n", at);
        if (keyword == std::string::npos)
            throw std::runtime_error("a /Length entry has no stream keyword");
        const std::size_t begin = keyword + 7;
        const std::size_t length =
            static_cast<std::size_t>(std::strtoull(pdf_bytes.c_str() + at + 8, nullptr, 10));
        if (length > pdf_bytes.size() - begin || pdf_bytes.compare(begin + length, 10, "\nendstream") != 0)
            throw std::runtime_error("a stream is not framed by its /Length");
        out.push_back(decode_stream(pdf_bytes.substr(begin, length)));
        at = begin + length;
    }
    return out;
}

inline bool is_blank(char c) {
    return c == ' ' || c == '\n' || c == '\r' || c == '\t' || c == '\f' || c == '\0';
}

inline bool is_delimiter(char c) {
    return is_blank(c) || c == '%' || c == '(' || c == ')' || c == '/' || c == '[' || c == ']' || c == '<' ||
           c == '>' || c == '{' || c == '}';
}

// The operators of a content stream, in order. Comments and names are skipped. The operands of an operator are
// its numbers and its literal string. Throws std::runtime_error on an unterminated string, a delimiter the writer
// never emits, or operands that no operator follows.
inline std::vector<Operator> operators(const std::string &content) {
    std::vector<Operator> ops;
    Operator pending; // the operands of the next operator
    std::size_t i = 0;
    while (i < content.size()) {
        const char c = content[i];
        if (is_blank(c)) {
            ++i;
        } else if (c == '%') {
            while (i < content.size() && content[i] != '\n' && content[i] != '\r')
                ++i;
        } else if (c == '/') {
            ++i;
            while (i < content.size() && !is_delimiter(content[i]))
                ++i;
        } else if (c == '[' || c == ']') {
            ++i;
        } else if (c == '(') {
            ++i;
            for (;;) {
                if (i >= content.size())
                    throw std::runtime_error("an unterminated string in a content stream");
                const char d = content[i++];
                if (d == ')')
                    break;
                if (d == '\\') {
                    if (i >= content.size())
                        throw std::runtime_error("an unterminated escape in a content stream");
                    pending.text += content[i++];
                } else {
                    pending.text += d;
                }
            }
        } else if (c == ')' || c == '<' || c == '>' || c == '{' || c == '}') {
            throw std::runtime_error("a delimiter the writer never emits, in a content stream");
        } else {
            const std::size_t start = i;
            while (i < content.size() && !is_delimiter(content[i]))
                ++i;
            const std::string token = content.substr(start, i - start);
            const char first = token[0];
            if (first == '+' || first == '-' || first == '.' || (first >= '0' && first <= '9')) {
                pending.numbers.push_back(std::strtod(token.c_str(), nullptr));
            } else {
                pending.name = token;
                ops.push_back(pending);
                pending = Operator();
            }
        }
    }
    if (!pending.numbers.empty() || !pending.text.empty())
        throw std::runtime_error("operands that no operator follows in a content stream");
    return ops;
}

// The texts shown by Tj, in order, each with the position and the size in effect when it was shown.
inline std::vector<Text> texts(const std::vector<Operator> &ops) {
    std::vector<Text> out;
    double x = 0.0;
    double y = 0.0;
    double size = 0.0;
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const Operator &op = ops[i];
        if (op.name == "Tf" && op.numbers.size() == 1) {
            size = op.numbers[0];
        } else if (op.name == "Td" && op.numbers.size() == 2) {
            x = op.numbers[0];
            y = op.numbers[1];
        } else if (op.name == "Tm" && op.numbers.size() == 6) {
            x = op.numbers[4];
            y = op.numbers[5];
        } else if (op.name == "Tj") {
            Text t;
            t.x = x;
            t.y = y;
            t.size = size;
            t.text = op.text;
            out.push_back(t);
        }
    }
    return out;
}

// The stroked paths of a content stream, in order. A path ends at its S. Operators that are not m, l, c, h or S
// (q, re, W, n, colours, text) do not belong to a path and are skipped.
inline std::vector<Path> paths(const std::vector<Operator> &ops) {
    std::vector<Path> out;
    Path current = Path();
    for (std::size_t i = 0; i < ops.size(); ++i) {
        const Operator &op = ops[i];
        Point p;
        if (op.name == "m" && op.numbers.size() == 2) {
            p.x = op.numbers[0];
            p.y = op.numbers[1];
            current.points.push_back(p);
            ++current.moves;
        } else if (op.name == "l" && op.numbers.size() == 2) {
            p.x = op.numbers[0];
            p.y = op.numbers[1];
            current.points.push_back(p);
        } else if (op.name == "c" && op.numbers.size() == 6) {
            p.x = op.numbers[4];
            p.y = op.numbers[5];
            current.points.push_back(p);
            ++current.curves;
        } else if (op.name == "h") {
            current.closed = true;
        } else if (op.name == "S") {
            if (current.moves != 0)
                out.push_back(current);
            current = Path();
        }
    }
    return out;
}

} // namespace nail_plan_read

#endif
