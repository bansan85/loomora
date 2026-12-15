// The PDF 1.4 writer (pdf_writer.hpp). Every failure is a format::FormatError carrying its LOOMORA_ERR_* code.
#include "pdf_writer.hpp"

#include <cmath>
#include <cstring>

#include "../../include/loomora.h"
#include "format/endian.hpp"
#include "format/report.hpp"
#include "zlib.h"

namespace loomora {
namespace exports {

namespace {

using loomora::format::FormatError;

const std::uint64_t kUnwritten = ~static_cast<std::uint64_t>(0);

// The Flate (zlib format, FlateDecode) compression of `in`, with the default level of the pinned zlib.
// Output is a function of the input and the zlib version only.
class Deflater {
  public:
    Deflater() : ok_(false) {
        std::memset(&zs_, 0, sizeof zs_);
        ok_ = deflateInit(&zs_, Z_DEFAULT_COMPRESSION) == Z_OK;
    }
    ~Deflater() {
        if (ok_)
            deflateEnd(&zs_);
    }
    bool ok() const { return ok_; }
    z_stream &stream() { return zs_; }

  private:
    z_stream zs_;
    bool ok_;
};

std::string flate_compress(const std::string &in) {
    if (format::exceeds_u32(in.size()))
        throw FormatError(LOOMORA_ERR_TOO_LARGE_FOR_PLATFORM, "a content stream is over 4 GiB");
    Deflater deflater;
    if (!deflater.ok())
        throw FormatError(LOOMORA_ERR_NO_MEMORY, "zlib could not start the deflate stream");
    z_stream &zs = deflater.stream();
    zs.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in.data()));
    zs.avail_in = static_cast<uInt>(in.size());
    std::string out;
    unsigned char chunk[16384];
    for (;;) {
        zs.next_out = chunk;
        zs.avail_out = sizeof chunk;
        const int ret = deflate(&zs, Z_FINISH);
        if (ret != Z_OK && ret != Z_STREAM_END && ret != Z_BUF_ERROR)
            throw FormatError(LOOMORA_ERR_INTERNAL, "zlib failed to deflate a content stream");
        out.append(reinterpret_cast<const char *>(chunk), sizeof chunk - zs.avail_out);
        if (ret == Z_STREAM_END)
            break;
        if (ret == Z_BUF_ERROR && zs.avail_out != 0)
            throw FormatError(LOOMORA_ERR_INTERNAL, "zlib made no progress on a content stream");
    }
    return out;
}

// A cross-reference entry: the offset in ten digits, the generation 00000, "n" (in use), and the
// two-byte end of line. Every entry is exactly 20 bytes long, as the format requires.
void append_xref_entry(std::string &out, std::uint64_t offset) {
    std::string digits;
    append_integer(digits, offset);
    if (digits.size() > 10)
        throw FormatError(LOOMORA_ERR_TOO_LARGE_FOR_PLATFORM, "the document is over 10 GB");
    out.append(10 - digits.size(), '0');
    out += digits;
    out += " 00000 n \n";
}

} // namespace

void append_integer(std::string &out, std::uint64_t value) {
    char buf[24];
    std::size_t at = sizeof buf;
    do {
        buf[--at] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value != 0);
    out.append(buf + at, sizeof buf - at);
}

void append_number(std::string &out, double value) {
    // Values that are not finite or far outside any page are never produced by the template; they are
    // written as 0 so the output stays well formed and deterministic.
    if (!(value > -1e12 && value < 1e12))
        value = 0.0;
    const double scaled = value * 1000.0;
    const double rounded = scaled < 0 ? -std::floor(-scaled + 0.5) : std::floor(scaled + 0.5);
    const std::uint64_t magnitude = static_cast<std::uint64_t>(rounded < 0 ? -rounded : rounded);
    if (rounded < 0 && magnitude != 0)
        out += '-';
    append_integer(out, magnitude / 1000);
    const std::uint64_t fraction = magnitude % 1000;
    if (fraction != 0) {
        char digits[3] = {static_cast<char>('0' + fraction / 100), static_cast<char>('0' + (fraction / 10) % 10),
                          static_cast<char>('0' + fraction % 10)};
        std::size_t len = 3;
        while (digits[len - 1] == '0')
            --len;
        out += '.';
        out.append(digits, len);
    }
}

void Content::save_state() { buf_ += "q\n"; }

void Content::restore_state() { buf_ += "Q\n"; }

void Content::clip_rect(double x, double y, double width, double height) {
    append_number(buf_, x);
    buf_ += ' ';
    append_number(buf_, y);
    buf_ += ' ';
    append_number(buf_, width);
    buf_ += ' ';
    append_number(buf_, height);
    buf_ += " re W n\n";
}

void Content::line_width(double width) {
    append_number(buf_, width);
    buf_ += " w\n";
}

void Content::line(double x1, double y1, double x2, double y2) {
    append_number(buf_, x1);
    buf_ += ' ';
    append_number(buf_, y1);
    buf_ += " m ";
    append_number(buf_, x2);
    buf_ += ' ';
    append_number(buf_, y2);
    buf_ += " l S\n";
}

void Content::polygon(const std::vector<std::pair<double, double> > &points) {
    if (points.empty())
        return;
    for (std::size_t i = 0; i < points.size(); ++i) {
        append_number(buf_, points[i].first);
        buf_ += ' ';
        append_number(buf_, points[i].second);
        buf_ += (i == 0 ? " m\n" : " l\n");
    }
    buf_ += "h\nS\n";
}

void Content::circle(double cx, double cy, double radius) {
    // The control points of a quarter arc of a unit circle: 4 (sqrt(2) - 1) / 3.
    const double k = 0.5522847498 * radius;
    const double x[] = {cx + radius, cx, cx - radius, cx};
    const double y[] = {cy, cy + radius, cy, cy - radius};
    // From each axis point, the two control points of the arc that follows it (counter-clockwise).
    const double c1x[] = {cx + radius, cx - k, cx - radius, cx + k};
    const double c1y[] = {cy + k, cy + radius, cy - k, cy - radius};
    const double c2x[] = {cx + k, cx - radius, cx - k, cx + radius};
    const double c2y[] = {cy + radius, cy + k, cy - radius, cy - k};
    append_number(buf_, x[0]);
    buf_ += ' ';
    append_number(buf_, y[0]);
    buf_ += " m\n";
    for (int i = 0; i < 4; ++i) {
        const int next = (i + 1) % 4;
        append_number(buf_, c1x[i]);
        buf_ += ' ';
        append_number(buf_, c1y[i]);
        buf_ += ' ';
        append_number(buf_, c2x[i]);
        buf_ += ' ';
        append_number(buf_, c2y[i]);
        buf_ += ' ';
        append_number(buf_, x[next]);
        buf_ += ' ';
        append_number(buf_, y[next]);
        buf_ += " c\n";
    }
    buf_ += "S\n";
}

void Content::comment(const std::string &text) {
    buf_ += "% ";
    buf_ += text;
    buf_ += '\n';
}

void Content::dash(double on, double off) {
    buf_ += '[';
    append_number(buf_, on);
    buf_ += ' ';
    append_number(buf_, off);
    buf_ += "] 0 d\n";
}

void Content::stroke_rect(double x, double y, double width, double height) {
    append_number(buf_, x);
    buf_ += ' ';
    append_number(buf_, y);
    buf_ += ' ';
    append_number(buf_, width);
    buf_ += ' ';
    append_number(buf_, height);
    buf_ += " re S\n";
}

void Content::cross(double cx, double cy, double arm) {
    append_number(buf_, cx - arm);
    buf_ += ' ';
    append_number(buf_, cy);
    buf_ += " m ";
    append_number(buf_, cx + arm);
    buf_ += ' ';
    append_number(buf_, cy);
    buf_ += " l ";
    append_number(buf_, cx);
    buf_ += ' ';
    append_number(buf_, cy - arm);
    buf_ += " m ";
    append_number(buf_, cx);
    buf_ += ' ';
    append_number(buf_, cy + arm);
    buf_ += " l S\n";
}

void Content::corner_mark(double cx, double cy, double end_x, double end_y) {
    append_number(buf_, cx);
    buf_ += ' ';
    append_number(buf_, cy);
    buf_ += " m ";
    append_number(buf_, end_x);
    buf_ += ' ';
    append_number(buf_, cy);
    buf_ += " l ";
    append_number(buf_, cx);
    buf_ += ' ';
    append_number(buf_, cy);
    buf_ += " m ";
    append_number(buf_, cx);
    buf_ += ' ';
    append_number(buf_, end_y);
    buf_ += " l S\n";
}

void Content::text(double x, double y, double size, const std::string &ascii) {
    buf_ += "BT\n/F1 ";
    append_number(buf_, size);
    buf_ += " Tf\n";
    append_number(buf_, x);
    buf_ += ' ';
    append_number(buf_, y);
    buf_ += " Td\n(";
    for (std::size_t i = 0; i < ascii.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(ascii[i]);
        if (c == '(' || c == ')' || c == '\\') {
            buf_ += '\\';
            buf_ += static_cast<char>(c);
        } else if (c < 0x20 || c > 0x7E) {
            buf_ += '?';
        } else {
            buf_ += static_cast<char>(c);
        }
    }
    buf_ += ") Tj\nET\n";
}

PdfWriter::PdfWriter(ByteSink &sink) : sink_(sink), pos_(0), finished_(false) {
    offsets_.push_back(kUnwritten); // object 0 is the free head of the table, never written
    std::string header = "%PDF-1.4\n%";
    // Four bytes above 127 tell the tools that the file is binary (the usual recommendation).
    header += static_cast<char>(0xE2);
    header += static_cast<char>(0xE3);
    header += static_cast<char>(0xCF);
    header += static_cast<char>(0xD3);
    header += '\n';
    put(header);
}

std::uint32_t PdfWriter::reserve() {
    if (finished_)
        throw FormatError(LOOMORA_ERR_INTERNAL, "an object was reserved after the trailer");
    offsets_.push_back(kUnwritten);
    return static_cast<std::uint32_t>(offsets_.size() - 1);
}

void PdfWriter::object(std::uint32_t num, const std::string &body) {
    std::string text;
    append_integer(text, num);
    text += " 0 obj\n";
    text += body;
    text += "\nendobj\n";
    begin_object(num);
    put(text);
}

void PdfWriter::flate_stream(std::uint32_t num, const std::string &data) {
    const std::string packed = flate_compress(data);
    std::string text;
    append_integer(text, num);
    text += " 0 obj\n<< /Length ";
    append_integer(text, packed.size());
    text += " /Filter /FlateDecode >>\nstream\n";
    text += packed;
    text += "\nendstream\nendobj\n";
    begin_object(num);
    put(text);
}

void PdfWriter::finish(std::uint32_t root) {
    if (finished_)
        throw FormatError(LOOMORA_ERR_INTERNAL, "the trailer is written twice");
    if (root < 1 || root >= offsets_.size())
        throw FormatError(LOOMORA_ERR_INTERNAL, "the catalog is not a reserved object");
    for (std::size_t n = 1; n < offsets_.size(); ++n)
        if (offsets_[n] == kUnwritten)
            throw FormatError(LOOMORA_ERR_INTERNAL, "a reserved object was never written");
    finished_ = true;
    const std::uint64_t xref_at = pos_;
    std::string text = "xref\n0 ";
    append_integer(text, offsets_.size());
    text += "\n0000000000 65535 f \n";
    for (std::size_t n = 1; n < offsets_.size(); ++n)
        append_xref_entry(text, offsets_[n]);
    text += "trailer\n<< /Size ";
    append_integer(text, offsets_.size());
    text += " /Root ";
    append_integer(text, root);
    text += " 0 R >>\nstartxref\n";
    append_integer(text, xref_at);
    text += "\n%%EOF\n";
    put(text);
}

void PdfWriter::begin_object(std::uint32_t num) {
    if (finished_)
        throw FormatError(LOOMORA_ERR_INTERNAL, "an object is written after the trailer");
    if (num < 1 || num >= offsets_.size())
        throw FormatError(LOOMORA_ERR_INTERNAL, "an object is written without being reserved");
    if (offsets_[num] != kUnwritten)
        throw FormatError(LOOMORA_ERR_INTERNAL, "an object is written twice");
    offsets_[num] = pos_;
}

void PdfWriter::put(const std::string &text) {
    if (!sink_.write(text.data(), text.size()))
        throw FormatError(LOOMORA_ERR_CANCELLED, "the output sink stopped the write");
    pos_ += text.size();
}

} // namespace exports
} // namespace loomora
