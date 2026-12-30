// Validation and normalization of the compute parameters entry compute.json (ADR 0029, spec 004,
// T016). The frozen schema, the closed token lists and the practical maxima are in ADR 0025. The
// Strings are in spec 014, data-model.md, and ADR 0035. The module is independent of the editor:
// the caller gives the ids of the items that exist. No exception other than FormatError leaves
// validate().
#ifndef LOOMORA_JOBS_JOBS_HPP
#define LOOMORA_JOBS_JOBS_HPP

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "format/report.hpp"

namespace loomora {
namespace jobs {

// The archive entry of the compute parameters.
extern const char *const kEntryName; // "compute.json"

// The size of an image in pixels (the source image, as imported).
struct ImageSize {
    std::uint64_t width;
    std::uint64_t height;
};

// The items an id of the document may name. `frames` holds every frame, 2D and 3D, and `frames_3d`
// the 3D ones. `frames_3d`, `layout_frame` and `image_size` are needed by the Strings (spec 014): a 3D
// frame cannot be a support, a layout belongs to its frame, and the crop is checked against the
// image. Ids are per kind, so a String reference is checked against the items of its own kind. A
// caller that does not fill them gets no refusal for those checks.
struct ItemIds {
    std::set<std::uint32_t> frames, layouts, images, spools;
    std::set<std::uint32_t> frames_3d;
    std::map<std::uint32_t, std::uint32_t> layout_frame; // layout id -> the frame it belongs to
    std::map<std::uint32_t, ImageSize> image_size;       // image id -> its size in pixels
    std::map<std::uint32_t, std::uint32_t> anchored_image; // anchored set id -> the image it belongs to
};

// Checks the UTF-8 JSON text `json` against the schema and returns it normalized: compact, members
// in their input order, unknown members kept, except the members of the closed objects (the
// placement and the geometry of a String, an anchored set, and the parameter objects
// of a fill). The members an entry saved before ADR 0028 lacks get the defaults of the page, added
// at the end of their object, so the text returned is complete. The image geometry gets its
// defaults (rotation 0, flips false), and its rotation is kept as typed, from -180 to 180. The
// entries of `layouts`, `images` and `anchored` that name an id absent from `items` are removed,
// one warning of code "jobs.pruned" for each. An anchored set that is pruned is not checked (a
// removed image leaves its sets behind). A String is never pruned: one that names a missing frame,
// layout or image, or that has no nail source, is kept with one warning of code
// "jobs.string_incomplete" for the first reason found. The spools of a String that name no spool
// are removed from its array, one warning each. Nothing else is clamped or repaired. Anything else
// wrong (syntax, a number that is not finite, a type, a range, a token outside its closed list, a
// missing member of a present object, a reference of a String to an item of another kind, a
// duplicate name (code "string.duplicate_name"), a layout and an anchored set in one String (code
// "string.nail_source_conflict"), a String on a solid shape image with no
// anchored set (code "string.solid_needs_anchored"), a fill the image type does not allow (code
// "jobs.fill_not_allowed"), a nails member of an anchored fill (code "jobs.nails_not_allowed"), an
// anchored set whose image is not in the project, an anchored member of an image, or a start nail
// on an anchored String) throws FormatError(LOOMORA_ERR_INVALID_ITEM) whose issue
// (code "jobs.*" or "string.*", entry kEntryName) has a message that starts with the field name,
// such as "strings.1.compute.resolution". A number that is not finite is refused by the JSON reader
// before any field is read: its message names no field.
std::string validate(const char *json, std::size_t len, const ItemIds &items, format::Report &warnings);

// The next_string_id of the text `json`, 0 when it has none or is not a well-formed JSON object
// (spec 014).
std::uint64_t next_string_id(const char *json, std::size_t len);

// True when the text `json` is a well-formed JSON object whose next_string_id is less than `than`,
// or has none (spec 014, data-model.md, rule 2: a value once saved is never lowered). A text that
// is not well-formed is not reported here: the store refuses it.
bool lowers_next_string_id(const char *json, std::size_t len, std::uint64_t than);

// Refuses the layouts member of the text `json` as validate does, such as a missing min_distance_mm.
// A text that is not a well-formed JSON object passes here: the store refuses it. Throws
// format::FormatError (LOOMORA_ERR_INVALID_ITEM) whose message starts with the field, such as
// "layouts.1.min_distance_mm".
void check_layouts_text(const char *json, std::size_t len);

// The kinds of item a String refers to (spec 014, S1).
enum class ItemKind { frame, layout, image };

// A String named by its id and its name ("" when it has none).
struct StringRef {
    std::uint32_t id;
    std::string name;
};

// The nail source of a frame: whether it has fixed nails, and the Strings that use the frame with
// an anchored set (ADR 0048, point 7). Those Strings do not block a layout on the frame.
struct FrameSource {
    bool fixed;
    std::vector<StringRef> blocked_by;
};

// An anchored set of an image: its id, and the Strings that use it (ADR 0048, point 7).
struct AnchoredSetSource {
    std::uint32_t id;
    std::vector<StringRef> blocked_by;
};

// The nail source of an image: whether it has anchored sets, the Strings that use one of its sets
// (`blocked_by`), and each of its sets in ascending id order (`sets`).
struct ImageSource {
    bool anchored;
    std::vector<StringRef> blocked_by;
    std::vector<AnchoredSetSource> sets;
};

// The nail sources of every frame and image of the project (data-model.md, Nail source).
struct NailSources {
    std::map<std::uint32_t, FrameSource> frames;
    std::map<std::uint32_t, ImageSource> images;
};

// The Strings of the text `json` that use the item `id` of `kind`, in ascending id order. Empty
// when the text is not a well-formed JSON object.
std::vector<StringRef> strings_using(const char *json, std::size_t len, ItemKind kind,
                                     std::uint32_t id);

// The text `json` without the Strings `ids`: compact, next_string_id unchanged. Throws
// format::FormatError (LOOMORA_ERR_INVALID_ITEM) when the text is not a well-formed JSON object.
std::string without_strings(const char *json, std::size_t len, const std::set<std::uint32_t> &ids);

// The nail sources of the project for the text `json`, over the items `items` (contracts/c-api.md
// section 3). Throws format::FormatError (LOOMORA_ERR_INVALID_ITEM) when the text is not a
// well-formed JSON object.
NailSources nail_sources(const char *json, std::size_t len, const ItemIds &items);

// The compact JSON text of `sources` (the output of loomora_jobs_nail_sources): "frames" maps each
// frame id to {"fixed", "blocked_by"}, and "images" maps each image id to {"anchored",
// "blocked_by", "sets"}, where "sets" is the array of {"id", "blocked_by"} of its anchored sets. A
// "blocked_by" lists {"string", "name"} of each String.
std::string nail_sources_json(const NailSources &sources);

// The rules of the anchored set that the String `string_id` of the text `json` uses: the members of
// anchored.<set> without "image", as compact JSON text. Empty when the String uses no set, or the
// set is not in the text (ADR 0048, point 8). Throws format::FormatError (LOOMORA_ERR_INVALID_ITEM)
// when the text is not a well-formed JSON object.
std::string anchored_rules_of_string(const char *json, std::size_t len, std::uint32_t string_id);

// The placement token of each anchored set of the text `json` that has rules: the member
// "placement" of anchored.<set>, keyed by set identifier. A set with no rules is absent. Throws
// format::FormatError (LOOMORA_ERR_INVALID_ITEM) when the text is not a well-formed JSON object, or
// when a set key or a placement is not as the format requires.
std::map<std::uint32_t, std::string> anchored_placements(const char *json, std::size_t len);

// The sizes, in mm, that the default lines and length of a String need (contracts/c-api.md
// section 7.1). The caller reads them from the project: a spool gives its available length when it
// has one, a support gives the smaller side of its outline bounding box, and a layout gives the
// smaller side of the extent of its nails. A size of 0 is not given.
struct StringSizes {
    std::map<std::uint32_t, double> spool_length_mm;
    std::map<std::uint32_t, double> frame_side_mm;
    std::map<std::uint32_t, double> layout_side_mm;
};

// The compact JSON text {"max_length_m": <number or null>, "line_count": <integer or null>} of the
// String object `json` (its members frame, layout and spools). Throws format::FormatError
// (LOOMORA_ERR_INVALID_ITEM) when the text is not a JSON object.
std::string string_defaults(const char *json, std::size_t len, const StringSizes &sizes);

// The compute.json text `json` with the type of the image `image` set to `type` (contracts/c-api.md
// section 7.2). The placement of each anchored set of the image that the new type does not allow
// becomes edge, and the fill objects of the set are kept. The warning "jobs.fill_reset" is added to
// `warnings` for each set, with its id. The anchored sets are items of the project, which this text
// does not hold: validate refuses a String on a solid shape image with no set. Throws
// format::FormatError (LOOMORA_ERR_INVALID_ITEM) when the text is not a JSON object or `type` is
// not an image type.
std::string set_image_type(const char *json, std::size_t len, std::uint32_t image, const char *type,
                           format::Report &warnings);

} // namespace jobs
} // namespace loomora

#endif
