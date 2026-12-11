// Validation and normalisation of the compute parameters entry compute.json (ADR 0029; spec 004, T016;
// the frozen schema, the closed token lists and the practical maxima are in ADR 0025; the compositions are
// in spec 007, data-model.md, and ADR 0035). The module is independent of the editor: the caller gives the
// ids of the items that exist. No exception other than FormatError leaves validate().
#ifndef LOOMORA_JOBS_JOBS_HPP
#define LOOMORA_JOBS_JOBS_HPP

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>

#include "format/report.hpp"

namespace loomora {
namespace jobs {

// The archive entry of the compute parameters.
extern const char *const kEntryName; // "compute.json"

// The size of a picture in pixels (the source picture, as imported).
struct PictureSize {
    std::uint64_t width;
    std::uint64_t height;
};

// The items an id of the document may name. `frames` holds every frame, 2D and 3D; `frames_3d` the 3D ones.
// `frames_3d`, `layout_frame` and `image_size` are needed only by the compositions (spec 007): a 3D frame cannot be a
// support, a layout belongs to its frame, and the crop is checked against the picture. Ids are per kind, so a
// composition reference is checked against the items of its own kind. A caller that does not fill them gets no
// refusal for those checks.
struct ItemIds {
    std::set<std::uint32_t> frames, layouts, images, spools;
    std::set<std::uint32_t> frames_3d;
    std::map<std::uint32_t, std::uint32_t> layout_frame; // layout id -> the frame it belongs to
    std::map<std::uint32_t, PictureSize> image_size;     // picture id -> its size in pixels
};

// Checks the UTF-8 JSON text `json` against the schema and returns it normalised: compact, members in
// their input order, unknown members kept (not those of the closed objects: edge, density, mesh,
// hatching, polygonal_patterns, least_squares, metaheuristic, and the closed objects of a composition). The members
// an entry saved before ADR 0028 lacks get the defaults of the page, added at the end of their object, so the text
// returned is complete.
// The entries that name an id absent from `items` are removed, one warning of code "jobs.pruned" added to
// `warnings` for each such id: a layouts or images entry, a frame, layout or image member of compute_path, an entry of
// the spools array of compute_path (the others keep their order), and the composition member of compute_path when no
// composition has its id (that member only, ADR 0035, decision C of spec 007). The pruning is done here, when the
// caller validates, not on save; compute_path.start_nail is never pruned (ADR 0028, point 3).
// A composition is never pruned (ADR 0035): one that names a missing item is kept, with one warning of code
// "jobs.composition_incomplete" for the first missing item. The rotation of a composition is normalised to [0, 360).
// A composition without its fill (spec 011, section H) is incomplete, and kept as above.
// Nothing else is clamped or repaired: anything else
// wrong (syntax, a number that is not finite, a type, a range, a token outside its closed list, a missing
// member of a present object, an object that does not match its placement or pattern or algorithm, a reference of
// a composition to an item of another kind, a duplicate composition name, a fill with a nails member, a motif object
// that placement::parse_motif refuses, or a fill the picture type does not allow (codes jobs.nails_not_allowed,
// jobs.fill_not_allowed, ADR 0044)) throws
// FormatError(LOOMORA_ERR_INVALID_ITEM) whose issue (code "jobs.*", entry kEntryName) has a message that starts with
// the field name, such as "compute_path.resolution". A number that is not finite is refused by the JSON reader before
// any field is read: its message names no field.
std::string validate(const char *json, std::size_t len, const ItemIds &items, format::Report &warnings);

// The next_composition_id of the text `json`, 0 when it has none or is not a well-formed JSON object (spec 007).
std::uint64_t next_composition_id(const char *json, std::size_t len);

// True when the text `json` is a well-formed JSON object whose next_composition_id is less than `than`, or has none
// (spec 007, data-model.md, rule 2: a value once saved is never lowered). A text that is not well-formed is not
// reported here: the store refuses it.
bool lowers_next_composition_id(const char *json, std::size_t len, std::uint64_t than);

// The ids of the layouts that the compositions of the text `json` name (spec 011, FR-016). Empty when the text is not a
// well-formed JSON object, or when no composition names a layout. The caller refuses to remove a layout of the set.
std::set<std::uint32_t> composition_layouts(const char *json, std::size_t len);

// The compositions of the text `json` that name the layout `layout` (spec 011, FR-016): each composition id with its
// name (the member "name", "" when it has none), in ascending id order. A key that is not an item id names no
// composition. Empty when the text is not a well-formed JSON object.
std::map<std::uint32_t, std::string> compositions_using_layout(const char *json, std::size_t len, std::uint32_t layout);

} // namespace jobs
} // namespace loomora

#endif
