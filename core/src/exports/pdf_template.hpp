// The tiled PDF template of the nail positioning page (spec 004, research D8): the bounding box of a frame
// and its nails, drawn at a scale on portrait A4 or A3 pages that overlap, with registration marks at the
// corners of every tile and overlap bands along the shared edges. One page per tile, the rows from the
// bottom, the tiles of a row from the left.
#ifndef LOOMORA_EXPORTS_PDF_TEMPLATE_HPP
#define LOOMORA_EXPORTS_PDF_TEMPLATE_HPP

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "pdf_writer.hpp"

namespace loomora {
namespace exports {

// Page sizes of the template; the same numbers as LOOMORA_PAGE_A4 and LOOMORA_PAGE_A3.
const int kPageA4 = 1;
const int kPageA3 = 2;

struct TemplateOptions {
    double width_mm;      // bounding box of the frame at 100 %, mm
    double height_mm;
    double scale_percent; // 1 to 1000; 100 is the actual size
    int page;             // kPageA4 or kPageA3
    double overlap_mm;    // on the paper, between neighbouring tiles: 0 up to the printable area, not reached
    double margin_mm;     // on each edge of the page: 0 to 50; the tiles lie inside the page less this margin
};

struct TemplateNail {
    double x; // centre, mm, origin at the centre of the frame, y upwards
    double y;
    double diameter; // mm at 100 %
    std::string number; // printed beside the circle at actual size. The caller checks its length and encoding
};

// The nailing area of a nail plan, in the frame of the nails: its outline and its name.
struct TemplateNailingArea {
    // A closed polygon, mm at 100 %, its last point joining the first: at least 3 finite points, as the shape
    // resolver gives them. Empty: the box of the options, centred on the origin.
    std::vector<std::pair<double, double> > outline;
    std::string name; // the first caption line. Empty: no name
};

// Called after each page with the pages written and the pages in all; returns false to stop the export.
typedef std::function<bool(std::uint64_t done, std::uint64_t total)> TemplateProgress;

// Writes the whole PDF 1.4 document through `sink`, with the box of the options as the outline and
// no nailing area name. Throws format::FormatError: LOOMORA_ERR_INVALID for options out of range or
// a template of more than 10,000 pages, LOOMORA_ERR_INVALID_ITEM for a nail whose values are not
// finite or whose diameter is negative, LOOMORA_ERR_CANCELLED when the sink or the progress
// callback stops the export. The bytes already handed to the sink are not taken back.
void write_pdf_template(const TemplateOptions &options, const std::vector<TemplateNail> &nails, ByteSink &sink,
                        const TemplateProgress &progress);

// Writes the nail plan: the same document with the outline of `nailing_area` in place of the box,
// and its name as the first caption line. The origin is the centre of the outline's box. Throws as
// write_pdf_template.
void write_nail_template(const TemplateOptions &options, const std::vector<TemplateNail> &nails,
                         const TemplateNailingArea &nailing_area, ByteSink &sink,
                         const TemplateProgress &progress);

} // namespace exports
} // namespace loomora

#endif
