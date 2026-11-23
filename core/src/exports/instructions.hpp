// The manual instructions of a stored result (spec 004, FR-027; requirements §8.2): the text list
// and the CSV list, one line per step in weaving order, and the illustrated data sheet, a PDF 1.4
// document written with the PDF writer (pdf_writer.hpp). Every format is read from the stored
// sequence range by range and written through a ByteSink, so a 5,000,000-step result is never held
// in memory. The same arguments give the same bytes.
#ifndef LOOMORA_EXPORTS_INSTRUCTIONS_HPP
#define LOOMORA_EXPORTS_INSTRUCTIONS_HPP

#include <cstddef>
#include <cstdint>
#include <functional>

#include "pdf_writer.hpp"

namespace loomora {
namespace format {
class ProjectReader;
}
namespace exports {

// The formats (the values of LOOMORA_INSTRUCTIONS_* in loomora_export.h).
enum InstructionFormat {
    kInstructionsTextList =
        1, // "step=1 nail=12 label=L12 spool=2 dir=CW type=start level=0", one line per step
    kInstructionsCsvList =
        2, // RFC 4180 (CRLF, quotes where needed), a header line, then one row per step
    kInstructionsSheet = 3 // the illustrated data sheet (PDF)
};

// The options (a JSON object; "{}" gives the defaults). Unknown members are ignored.
struct InstructionOptions {
    // The margin added to the string length of each spool on the sheet, in percent: 0 to 100,
    // default 10 (requirements §8.2, "total string length per color, with a 10% safety margin").
    double safety_margin_percent;
};

// Parses the options text. Throws FormatError(LOOMORA_ERR_INVALID) for a NULL text, a text that is
// not a JSON object, or a margin that is not a number from 0 to 100.
InstructionOptions parse_instruction_options(const char *json, std::size_t len);

// Called after each block of steps (the lists) or each page (the sheet), with the units done and in
// all; returns false to stop the export.
typedef std::function<bool(std::uint64_t done, std::uint64_t total)> InstructionProgress;

// Writes the instructions of result `result` through `sink`. Throws FormatError:
// LOOMORA_ERR_INVALID for an unknown format or a sheet of more than 10,000 pages;
// LOOMORA_ERR_NOT_FOUND for an unknown result; LOOMORA_ERR_CORRUPT when the stored sequence refers
// to a spool or a nail the result does not have; LOOMORA_ERR_CANCELLED when the sink or the
// progress callback returns false. The bytes already handed to the sink are not taken back.
void write_instructions(const format::ProjectReader &reader, std::uint32_t result, int format_id,
                        const InstructionOptions &options, ByteSink &sink,
                        const InstructionProgress &progress);

} // namespace exports
} // namespace loomora

#endif
