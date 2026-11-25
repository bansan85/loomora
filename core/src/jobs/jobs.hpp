// Validation and normalisation of the compute parameters entry x-loomora/jobs.json (spec 004, T016;
// the frozen schema, the closed token lists and the practical maxima are in ADR 0025). The module is
// independent of the editor: the caller gives the ids of the items that exist. No exception other than
// FormatError leaves validate().
#ifndef LOOMORA_JOBS_JOBS_HPP
#define LOOMORA_JOBS_JOBS_HPP

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>

#include "format/report.hpp"

namespace loomora {
namespace jobs {

// The archive entry of the compute parameters.
extern const char *const kEntryName; // "x-loomora/jobs.json"

// The items an id of the document may name.
struct ItemIds {
    std::set<std::uint32_t> frames, layouts, images;
};

// Checks the UTF-8 JSON text `json` against the schema and returns it normalised: compact, members in
// their input order, unknown members kept (not those of the closed objects: edge, density, mesh, targets,
// hatching, polygonal_patterns, least_squares, metaheuristic). The members an entry saved before ADR 0028
// lacks get the defaults of the page, added at the end of their object, so the text returned is complete.
// A layouts or images entry, a compute_nails object and a frame, layout or image member of compute_path
// that names an id absent from `items` are removed, one warning of code "jobs.pruned" added to `warnings`
// for each such id (the pruning is done here, when the caller validates, not on save;
// compute_path.start_nail is never pruned). The spools of compute_path are checked (distinct ids) but not
// pruned: ItemIds holds no spool ids (ADR 0028, point 5). Nothing is clamped or repaired: anything else
// wrong (syntax, a number that is not finite, a type, a range, a token outside its closed list, a missing
// member of a present object, an object that does not match its placement, pattern or algorithm) throws
// FormatError(LOOMORA_ERR_INVALID_ITEM) whose issue (code "jobs.*", entry
// kEntryName) has a message that starts with the field name, such as "compute_path.resolution".
std::string validate(const char *json, std::size_t len, const ItemIds &items, format::Report &warnings);

} // namespace jobs
} // namespace loomora

#endif
