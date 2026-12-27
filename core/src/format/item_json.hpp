// The JSON text of the items of a project (project-format.md section 4), in both directions for the
// fields the editor needs:
//
//   *_json(item)       writes the compact JSON entry of an item: keys in the order of the schema
//                      `properties` (the model headers give each order), numbers as in
//                      json/json_out.hpp. Used by the project writer.
//   parse_*_json(text) reads the JSON an application hands to the editor (loomora_editor_add_*):
//                      any key order and whitespace, unknown keys ignored, and the fields the editor
//                      owns (`id`, and for a layout `frame` and `nail_count`, for an image the
//                      `source`, `target` and `thumbnail` entries, for a result `steps`,
//                      `thumbnail` and `settings`) are ignored: the editor derives them. A text that
//                      is not valid JSON or lacks a field throws FormatError(LOOMORA_ERR_INVALID_ITEM)
//                      carrying the schema.* issue.
//                      A frame is read as 2D or 3D (depth_mm, body, and the optional description of the
//                      "mesh" object: watertight, manifold, source, construction; the counts and flags
//                      of the mesh are the editor's). A layout's "frame" is read when present (0 when
//                      absent) so a replace can refuse a change of it.
//
// The rules of the data model are NOT checked here (model::check_* do it, with the item identifier
// the editor allocates).
#ifndef LOOMORA_FORMAT_ITEM_JSON_HPP
#define LOOMORA_FORMAT_ITEM_JSON_HPP

#include <string>
#include <vector>

#include "format/model/anchored.hpp"
#include "format/model/frame.hpp"
#include "format/model/image.hpp"
#include "format/model/layout.hpp"
#include "format/model/project.hpp"
#include "format/model/result.hpp"
#include "format/model/spool.hpp"

namespace loomora {
namespace format {

// ---- writing ----------------------------------------------------------------------------------
std::string spools_json(const std::vector<model::Spool> &spools); // {"spools":[...]}
std::string spool_json(const model::Spool &spool);                // one element of that array
std::string frame_json(const model::Frame &frame);
std::string layout_json(const model::Layout &layout);
std::string anchored_json(const model::AnchoredSet &set);
// anchored_json with a "placement" member: the token of the set's rules, or null when `placement`
// is null (the set has no rules yet).
std::string anchored_listing_json(const model::AnchoredSet &set, const std::string *placement);
std::string image_json(const model::Image &image);
std::string result_json(const model::Result &result);
std::string manifest_json(const model::Manifest &manifest);
// The object of the present members of `settings` ("{}" when none), as the `export` member is
// written.
std::string export_settings_json(const model::ExportSettings &settings);

// ---- reading (editor input) -------------------------------------------------------------------
void parse_spool_json(const std::string &text, model::Spool &out);
void parse_frame_json(const std::string &text, model::Frame &out);
void parse_layout_json(const std::string &text, model::Layout &out);
// The file form of an anchored set: every member required, no other member (refused with
// foreign_member).
void parse_anchored_json(const std::string &text, model::AnchoredSet &out);
// The name of a new anchored set from the JSON of its add: the closed object {"name"} ("id" is
// ignored). The image is not in the JSON: the add takes it as an argument.
std::string anchored_name_of_json(const std::string &text);
void parse_image_json(const std::string &text, model::Image &out);
// The object text of loomora_editor_set_export: the members of the export settings, read as
// model::parse_export_settings reads them. Not valid JSON, not an object, a member of the wrong
// type or an unknown token throws FormatError(LOOMORA_ERR_INVALID_ITEM) carrying the member's path.
void parse_export_settings_json(const std::string &text, model::ExportSettings &out);
// The array text of loomora_editor_set_result_bookmarks: one object with `step` per bookmark. Not
// valid JSON, not an array, or an element of the wrong type throws
// FormatError(LOOMORA_ERR_INVALID_ITEM) carrying the path.
void parse_bookmarks_json(const std::string &text, std::vector<model::Bookmark> &out);
// `nails` receives the nails of an anchored run (the "nails" array of the text); empty otherwise.
void parse_result_json(const std::string &text, model::Result &out, model::NailTable &nails);

// Parses a free JSON object (settings.json, shape params) and returns it compact; throws
// FormatError(LOOMORA_ERR_INVALID_ITEM) when `text` is not a JSON object.
std::string compact_json_object(const std::string &text, const std::string &what);

} // namespace format
} // namespace loomora

#endif
