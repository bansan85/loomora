// Export of a nail table (spec 004, FR-020, T076): CSV, TSV, JSON, SVG, DXF and drilling G-code written
// into a string, the reverse of nails_io.hpp. The C API (c_api_nails.cpp) copies the nails and labels of
// the caller and hands back the text. Internal header, never installed; no exception other than
// FormatError (LOOMORA_ERR_INVALID_ITEM) and std::bad_alloc leaves these functions.
#ifndef LOOMORA_NAILS_IO_NAILS_EXPORT_HPP
#define LOOMORA_NAILS_IO_NAILS_EXPORT_HPP

#include <string>
#include <vector>

#include "nails_io/nails_io.hpp"

namespace loomora {
namespace nails_io {

// The values of LOOMORA_NAILS_EXPORT_* (loomora_nails.h).
enum ExportFormat { kExportCsv = 1, kExportTsv = 2, kExportJson = 3, kExportSvg = 4, kExportDxf = 5, kExportGcode = 6 };

// Writes `nails` in `format` into `out` (replaced). The table is checked as validate_nails checks it, then each
// label (at most kMaxLabel bytes, valid UTF-8, no character this format cannot hold), then the G-code feed
// (finite, at least 0.001 mm/min). `feed_mm_min` is ignored by the other formats.
// Throws FormatError(LOOMORA_ERR_INVALID_ITEM) at the first refusal; its message names the nail or the label.
void export_nails(ExportFormat format, const std::vector<Nail> &nails, double feed_mm_min, std::string &out);

} // namespace nails_io
} // namespace loomora

#endif
