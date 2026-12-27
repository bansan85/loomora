// Result (result.json, data-model.md "Result"): one computed weaving of an image on a layout, with
// the spools used. The step sequence is in sequence.bin (codec/sequence_codec.hpp).
#ifndef LOOMORA_FORMAT_MODEL_RESULT_HPP
#define LOOMORA_FORMAT_MODEL_RESULT_HPP

#include <cstdint>
#include <string>
#include <vector>

#include "format/model/common.hpp"
#include "format/model/frame.hpp"
#include "format/model/project.hpp"

namespace loomora {
namespace format {
namespace model {

enum Projection { kProjectionOrthographic = 0, kProjectionPerspective = 1 };

const char *to_string(Projection p);
bool parse_projection(const std::string &text, Projection &out);

// The view of a 3D result image. JSON key order: position, target, up, projection, size or
// fov_deg, weight.
struct View {
    double position[3] = {0, 0, 0};
    double target[3] = {0, 0, 0};
    double up[3] = {0, 1, 0};
    Projection projection = kProjectionOrthographic;
    double size = 0;                 // orthographic: > 0 (written as "size")
    double fov_deg = 0;              // perspective: in (0, 180) (written as "fov_deg")
    double weight = 1;               // >= 0
};

// One element of `images`: the image, and for a 3D frame its view.
struct ResultImage {
    std::uint32_t image = 0;
    bool has_view = false;
    View view;
};

// One element of `spools`: the spool selection with the length chosen.
struct ResultSpool {
    std::uint32_t spool = 0;
    double length_mm = 0;            // > 0 (and not above available_length_mm: checked by the validator)
};

// One element of `added_nails` (spec 010 data-model E-8): a nail a vector run on a contour layout added to the
// layout. It is stored with the result only, the layout is never written. JSON key order: index, x_um, y_um.
struct AddedNail {
    std::uint32_t index = 0;         // continues after the last index of the layout, distinct within the result
    std::int64_t x_um = 0;           // integer micrometres, in the frame coordinates
    std::int64_t y_um = 0;           // integer micrometres, in the frame coordinates
};

// One element of `bookmarks` (the workshop bookmarks of a result): a step the user kept. JSON key
// order: step.
struct Bookmark {
    std::uint64_t step = 0; // from 1 to the steps of the result (validator)
};

// The most bookmarks one result keeps (the workshop accepts no more).
const std::size_t kMaxBookmarks = 256;

// JSON key order: id, name, created_at, frame, layout or nails, images, spools, steps, levels,
// thumbnail, settings, string, added_nails, added_strings, duplicated_strings, left_out_strings,
// stop_reason, bookmarks. The four counts and lists before stop_reason are the vector run members
// (spec 010 contracts/vector-run.md section 3): written for every result, 0 or an empty list when
// none. `bookmarks` is written only when it holds a step.
struct Result {
    std::uint32_t id = 0;
    std::string name;                // up to 256 bytes
    std::string created_at;          // ISO 8601 UTC, supplied by the caller
    std::uint32_t frame = 0;         // exists
    // Exactly one of `has_layout` and `has_nails` (check_result). A run on a layout names it; an
    // anchored run stores its own nails (spec 014, research R8).
    bool has_layout = false;
    std::uint32_t layout =
        0; // exists and belongs to `frame` (validator); meaningful when has_layout
    bool has_nails = false;
    EntryRef nails; // results/<rid>/nails.json, in the form of a layout nails.json; when has_nails
    std::string string_json; // the String snapshot as compact JSON, "" when the run named no String
    std::vector<ResultImage> images; // 2D frame: exactly one, no view; 3D: one or more, each with a view
    std::vector<ResultSpool> spools; // the spool selection: at least one, no repeat
    std::uint64_t steps = 0;         // equals the record count of sequence.bin (validator)
    bool levels = false;             // sequence.bin header bit 0; true requires `string_levels`
    EntryRef thumbnail;              // both profiles
    bool has_settings = false;       // full profile only
    EntryRef settings;               // entry settings.json
    std::vector<AddedNail> added_nails;     // nails added by a vector run on a contour layout, else empty
    std::uint64_t added_strings = 0;        // joining strings drawn (spec 010 O-6), 0 when none
    std::uint64_t duplicated_strings = 0;   // pattern strings drawn a second time (spec 010 FR-009), 0 when none
    std::uint64_t left_out_strings = 0;     // pattern strings left out for a missing end nail (FR-008), 0 when none
    bool has_stop_reason = false;           // a vector run stores why it stopped (spec 010 E-10); a photographic one does not
    std::uint32_t stop_reason = 0;          // 1 to 6 (data-model E-10), meaningful when has_stop_reason
    std::vector<Bookmark> bookmarks; // at most kMaxBookmarks, no repeated step, empty when none
};

// `frame_kind` is the kind of the result's frame (it decides how many images and whether views
// are expected); `profile` light has no settings.
void check_result(const Result &result, FrameKind frame_kind, Profile profile, const std::string &entry,
                  Report &report);

} // namespace model
} // namespace format
} // namespace loomora

#endif
