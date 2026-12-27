// Reading the JSON entries of a project into the model structs (project-format.md section 4):
// manifest.json, spools.json, frame.json, layout.json, image.json, result.json and anchored.json.
// The input is a parsed DOM (json::parse_document). Unknown members are ignored (FR-020), except in
// the closed anchored.json. A missing required member, a value of the wrong type or a value outside
// its set is a FormatError(LOOMORA_ERR_CORRUPT) with the schema.* / num.not_finite codes of
// json_in.hpp. These functions only read: the rules of the data model (ranges, lengths, patterns)
// are the check_* functions of the model headers.
#ifndef LOOMORA_FORMAT_MODEL_MODEL_JSON_HPP
#define LOOMORA_FORMAT_MODEL_MODEL_JSON_HPP

#include <cstddef>
#include <string>
#include <vector>

#include "format/json/json_in.hpp"
#include "format/model/anchored.hpp"
#include "format/model/frame.hpp"
#include "format/model/image.hpp"
#include "format/model/layout.hpp"
#include "format/model/project.hpp"
#include "format/model/result.hpp"
#include "format/model/spool.hpp"

namespace loomora {
namespace format {
namespace model {

// Compact JSON text of a DOM value (keys in their parsed order).
std::string dump_json(const json::Value &value);

void parse_manifest(const json::Value &root, Manifest &out, const std::string &entry);
// Reads the members of an export object: the `export` member of manifest.json, or the object given
// to loomora_editor_set_export. `out` is reset first, so an absent member leaves its has_* flag
// false. A member of the wrong type, or a token outside its set, throws
// FormatError(LOOMORA_ERR_CORRUPT) with the schema.* code and the member's path. The ranges are
// check_export_settings'.
void parse_export_settings(const json::Fields &object, ExportSettings &out);
// `texts`, when not null, receives the compact JSON of each spool object (same order as `out`).
void parse_spools(const json::Value &root, std::vector<Spool> &out, std::vector<std::string> *texts,
                  const std::string &entry);
void parse_frame(const json::Value &root, Frame &out, const std::string &entry);
// Refuses a member of `object` that is not one of the `count` names (foreign_member, ADR 0028).
void refuse_foreign_members(const json::Value &object, const char *const *names, std::size_t count,
                            const std::string &entry);
// The whole anchored.json object: id, name and image required, no other member (ADR 0048 point 2).
void parse_anchored(const json::Value &root, AnchoredSet &out, const std::string &entry);
void parse_layout(const json::Value &root, Layout &out, const std::string &entry);
void parse_image(const json::Value &root, Image &out, const std::string &entry);
void parse_result(const json::Value &root, Result &out, const std::string &entry);

// Reads a `bookmarks` array into `out`: each element an object with the integer `step`. A value
// that is not an array or not an object throws FormatError(LOOMORA_ERR_CORRUPT) with the schema.*
// code and the path (`path` names the array). The count and the steps are check_result's.
void parse_bookmarks(const json::Value &list, const std::string &entry, const std::string &path,
                     std::vector<Bookmark> &out);

// Reads the optional `motif` member of the layout object `layout` (spec 010, contracts/motif-layout.md
// section 1). The object comes from a file or from the application, so it is untrusted: it is read
// by placement::parse_motif and by no other parser. A member that is absent leaves `out.has_motif`
// false and `out.motif` at its default. A refused object throws FormatError(LOOMORA_ERR_CORRUPT)
// whose issue code is the token of the refusal (`foreign_member`, `unknown_token`,
// `parameter_out_of_range`, `too_many_decimals`) and whose message carries the reason.
void read_layout_motif(const json::Fields &layout, Layout &out);

// Reads the vector run members of the result object `result` (spec 010, contracts/vector-run.md
// section 3): `added_nails`, `added_strings`, `duplicated_strings`, `left_out_strings` and the optional
// `stop_reason` (an integer, checked from 1 to 6 by check_result). A member
// that is absent leaves its empty list or its 0, so a file written before the vector mode reads
// back unchanged. A value of the wrong type, a count that is not an integer from 0 to 2^53, or a
// nail coordinate that is not an integer from -2^53 to 2^53 throws FormatError(LOOMORA_ERR_CORRUPT)
// with a schema.* code. The rules of the data model (distinct indices) are check_result's.
void read_result_run_members(const json::Fields &result, Result &out);

} // namespace model
} // namespace format
} // namespace loomora

#endif
