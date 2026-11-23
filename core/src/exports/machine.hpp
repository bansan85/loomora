// The machine files of a stored result (spec 004, FR-027; requirements §8.3): the weaving G-code, the
// structured SVG, the machine JSON and the machine CSV. Each one is rebuilt from the stored sequence in
// weaving order, read in blocks (step_stream.hpp) and written through a ByteSink, so a 5,000,000-step
// result is never held in memory. The same arguments give the same bytes.
#ifndef LOOMORA_EXPORTS_MACHINE_HPP
#define LOOMORA_EXPORTS_MACHINE_HPP

#include <cstddef>
#include <cstdint>
#include <functional>

#include "pdf_writer.hpp"

namespace loomora {
namespace format {
class ProjectReader;
}
namespace exports {

// The formats (the values of LOOMORA_MACHINE_* in loomora_export.h).
enum MachineFormat {
    kMachineGcode = 1, // weaving G-code: a G1 move to each nail, the step fields in a comment
    kMachineSvg = 2,   // structured SVG: the steps as comments, one layer per spool
    kMachineJson = 3,  // an array with one object per step
    kMachineCsv = 4    // a header line, then one row per step
};

// The options (a JSON object; "{}" gives the defaults). Unknown members are ignored.
struct MachineOptions {
    double feed_rate; // mm per minute, above 0 and at most 100,000; default 1,000 (the F word)
};

// Parses the options text. Throws FormatError(LOOMORA_ERR_INVALID) for a NULL text, a text that is not
// a JSON object, or a feed rate that is not a number above 0 and at most 100,000.
MachineOptions parse_machine_options(const char *json, std::size_t len);

// Called after each block of steps, with the steps done and in all (for the structured SVG, the steps
// of the sequence read so far, its layers included); returns false to stop the export.
typedef std::function<bool(std::uint64_t done, std::uint64_t total)> MachineProgress;

// Writes the machine file of result `result` through `sink`. Throws FormatError: LOOMORA_ERR_INVALID
// for an unknown format; LOOMORA_ERR_NOT_FOUND for an unknown result; LOOMORA_ERR_CORRUPT when the
// stored sequence refers to a spool or a nail the result does not have; LOOMORA_ERR_CANCELLED when the
// sink or the progress callback returns false. The bytes already handed to the sink are not taken back.
void write_machine(const format::ProjectReader &reader, std::uint32_t result, int format_id,
                   const MachineOptions &options, ByteSink &sink, const MachineProgress &progress);

} // namespace exports
} // namespace loomora

#endif
