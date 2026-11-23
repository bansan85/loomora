// The workshop of the functional UI (spec 004, T068 and T072; requirements section 10.3): the description of one
// step of a stored sequence in the four winding conventions, the unweaving search on the stored steps, and the
// progress store of one result. Pure C++ over plain data: the C binding (core/src/c_api_workshop.cpp) copies the
// sequence and the nails of the layout out of the project. The public contract is core/include/loomora_workshop.h.
// Every refusal is a format::FormatError whose code is a LOOMORA_ERR_* value; nothing else is thrown but
// std::bad_alloc. The rules of the lines are those of tools/gen_workshop_vectors.py.
#ifndef LOOMORA_WORKSHOP_WORKSHOP_HPP
#define LOOMORA_WORKSHOP_WORKSHOP_HPP

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace loomora {
namespace workshop {

// The winding conventions (the values of LOOMORA_WINDING_*).
enum Winding { kRelative = 0, kDial = 1, kTechnicalCw = 2, kTechnicalCcw = 3 };

// The unweaving searches the last kUnweaveWindow steps up to the current one (never before step 1).
const std::uint64_t kUnweaveWindow = 20;

// Bookmarks of one progress record (LOOMORA_PROGRESS_MAX_BOOKMARKS) and the longest time stamp it keeps.
const std::size_t kMaxBookmarks = 256;
const std::size_t kMaxUpdatedAt = 39;

// A position of a nail, in millimetres, y pointing up.
struct Point {
    double x;
    double y;
};

// A stored step: the fields of loomora_step that the workshop reads. The type of a step is not needed by the
// lines: the first step of a sequence is the start, by its position.
struct Step {
    std::uint32_t nail;
    std::uint32_t spool_index;
    bool ccw; // rotation 1
};

// A stored sequence, with the positions of the nails of its layout (every nail of a step is in `nails`).
struct Sequence {
    std::vector<Step> steps;
    std::map<std::uint32_t, Point> nails;
};

// The description of one step (1-based). next_nail is 0 at the last step.
struct Description {
    std::uint64_t step;
    std::uint64_t steps;
    std::uint32_t nail;
    std::uint32_t next_nail;
    std::uint32_t spool_index;
    bool ccw;
    std::string line;
};

// Describes step `step` in the winding convention `convention` (a Winding value). Refused with LOOMORA_ERR_INVALID
// for an unknown convention or a step outside 1 to the number of steps, with LOOMORA_ERR_CORRUPT when a nail of the
// sequence is not in the layout.
Description describe(const Sequence &seq, std::uint64_t step, int convention);

// Finds the step of the current nail: `nails` are the nails the user undid, last touched first (nails[0] is the nail
// of `current`, nails[j] the nail of the step j steps before it). Returns the one step that matches; refused with
// LOOMORA_ERR_NOT_FOUND when none matches, LOOMORA_ERR_AMBIGUOUS when several do, LOOMORA_ERR_INVALID for no nail or a
// `current` outside 1 to the number of steps.
std::uint64_t unweave(const Sequence &seq, std::uint64_t current, const std::vector<std::uint32_t> &nails);

// The progress of one result of one project: the step reached, the bookmarks (ascending steps kept by the user) and
// the time it was saved with (ISO 8601 UTC, supplied by the caller).
struct Progress {
    std::uint64_t step;
    std::vector<std::uint64_t> bookmarks;
    std::string updated_at;
};

// Saves the progress of (project_id, result_id) as one file of the folder `dir`. The file replaces the previous
// record atomically (a temporary file, flushed, then renamed over it): a failure leaves the previous record intact.
// Refused with LOOMORA_ERR_INVALID for a malformed identifier, time or bookmark count, with LOOMORA_ERR_IO on a
// write failure.
void save_progress(const std::string &dir, const std::string &project_id, std::uint32_t result_id,
                   const Progress &state);

// Loads the record of (project_id, result_id). Refused with LOOMORA_ERR_NOT_FOUND when no file exists (nothing is
// written), LOOMORA_ERR_CORRUPT when the file is damaged, is not a progress record, or names another project or
// result, LOOMORA_ERR_IO when it cannot be read.
Progress load_progress(const std::string &dir, const std::string &project_id, std::uint32_t result_id);

} // namespace workshop
} // namespace loomora

#endif
