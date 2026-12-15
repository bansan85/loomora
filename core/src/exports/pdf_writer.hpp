// A PDF 1.4 writer for the export of the functional UI (spec 004, research D8): numbered objects, the
// cross-reference table and the trailer, stroked paths and text in the standard Helvetica font, and
// Flate-compressed content streams through the vendored zlib. The output is deterministic: the objects are
// numbered in the order they are created, no timestamp and no random identifier is written, and numbers
// are formatted without the locale. Bytes go to a ByteSink as they are produced; nothing is kept but the
// offset of each object.
#ifndef LOOMORA_EXPORTS_PDF_WRITER_HPP
#define LOOMORA_EXPORTS_PDF_WRITER_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace loomora {
namespace exports {

// Receives the bytes of a document, in order. Returns false to stop the write: the writer then throws
// FormatError(LOOMORA_ERR_CANCELLED).
class ByteSink {
  public:
    virtual ~ByteSink() {}
    virtual bool write(const char *data, std::size_t len) = 0;
};

// Appends `value` with at most three decimals and no trailing zeros ("12.5", "3", "0.125"). The
// rounding is half away from zero; the result never has a minus sign when it rounds to zero.
void append_number(std::string &out, double value);

// Appends a decimal integer.
void append_integer(std::string &out, std::uint64_t value);

// The operators of one page's content stream. Coordinates are PDF points (1/72 inch), the origin at the
// bottom left of the page. The text uses the font resource /F1 of the page (Helvetica, see pdf_template).
class Content {
  public:
    void save_state();    // q
    void restore_state(); // Q
    // Restricts the drawing that follows to the rectangle (re W n).
    void clip_rect(double x, double y, double width, double height);
    void line_width(double width);
    // One stroked segment (m l S).
    void line(double x1, double y1, double x2, double y2);
    // One closed stroked polygon: m to the first point, l to each further point, then h and S. Writes nothing
    // for an empty list.
    void polygon(const std::vector<std::pair<double, double> > &points);
    // One stroked circle, drawn as four Bezier arcs (the usual kappa approximation).
    void circle(double cx, double cy, double radius);
    // A comment line of the content stream: "% text".
    void comment(const std::string &text);
    // The dash pattern of the strokes that follow: `on` then `off` points, phase 0 ([on off] 0 d).
    void dash(double on, double off);
    // One stroked rectangle outline (re S).
    void stroke_rect(double x, double y, double width, double height);
    // The crosshair: a cross of two segments, horizontal then vertical, both arms `arm` points long from the
    // centre (cx, cy), drawn in one stroke (m l m l S).
    void cross(double cx, double cy, double arm);
    // A registration mark at the corner (cx, cy): the horizontal arm runs to (end_x, cy) and the vertical arm to
    // (cx, end_y). Both arms are one line, "cx cy m end_x cy l cx cy m cx end_y l S", the shape of a cross line.
    void corner_mark(double cx, double cy, double end_x, double end_y);
    // A text string in Helvetica. Characters outside printable ASCII are written as '?': the standard
    // font has no other glyph without an encoding table.
    void text(double x, double y, double size, const std::string &ascii);

    const std::string &bytes() const { return buf_; }

  private:
    std::string buf_;
};

// Writes one document. Usage: reserve the objects, write each one (object or flate_stream) in any order,
// then finish() once, with the catalog. Every reserved object must be written before finish().
class PdfWriter {
  public:
    explicit PdfWriter(ByteSink &sink);

    // The number of the next object (numbers start at 1 and are never reused).
    std::uint32_t reserve();

    // Writes "num 0 obj", `body` (a PDF value, usually a dictionary) and "endobj".
    void object(std::uint32_t num, const std::string &body);

    // Writes a stream object whose data is `data` compressed with zlib (FlateDecode).
    void flate_stream(std::uint32_t num, const std::string &data);

    // Writes the cross-reference table and the trailer; `root` is the catalog object. Nothing can be
    // written after it.
    void finish(std::uint32_t root);

  private:
    // Records the offset of object `num` (the next bytes written) after checking that it was reserved and
    // not written yet.
    void begin_object(std::uint32_t num);
    void put(const std::string &text);

    ByteSink &sink_;
    std::uint64_t pos_;
    bool finished_;
    // offsets_[n] is the offset of object n (index 0 unused); kUnwritten until the object is written.
    std::vector<std::uint64_t> offsets_;
};

} // namespace exports
} // namespace loomora

#endif
