// Project (manifest.json, data-model.md "Project (manifest)"): the table of contents of a
// .loomora file. Items themselves (Frame, Layout, Image, Spool, Result) are in their own headers.
//
// How the pieces fit (used by the editor, the reader, the writer and the validator):
//   - an item kind has an `order` list (the display order, a permutation of the existing
//     identifiers) and a `next_id` counter that only increases: a new item takes `next_id` and
//     the counter moves up by one; a removed identifier is never reused;
//   - `counts` equals the length of the `order` lists;
//   - `entries` lists every archive entry except `mimetype` and `manifest.json`, in the canonical
//     entry order of project-format.md section 2 (a vector, not a map: the order is the one
//     written), with the uncompressed size and the SHA-256.
#ifndef LOOMORA_FORMAT_MODEL_PROJECT_HPP
#define LOOMORA_FORMAT_MODEL_PROJECT_HPP

#include <cstdint>
#include <string>
#include <vector>

#include "format/model/common.hpp"

namespace loomora {
namespace format {
namespace model {

enum Profile { kProfileFull = 0, kProfileLight = 1 };

const char *to_string(Profile p);
bool parse_profile(const std::string &text, Profile &out);

struct Version {
    std::uint32_t major = kFormatMajor;
    std::uint32_t minor = kFormatMinor;
};
// "M.m".
std::string version_text(const Version &v);
// Parses "M.m" (two decimal numbers, no sign or space); false otherwise.
bool parse_version(const std::string &text, Version &out);
// True when `a` is above `b` (major, then minor).
bool version_above(const Version &a, const Version &b);

struct FormatId {
    std::string name = "loomora"; // fixed
    std::uint32_t major = kFormatMajor;
    std::uint32_t minor = kFormatMinor;
};

struct Generator { // informational
    std::string application;
    std::string version;
    std::string platform;
    std::string architecture;
};

// The five item kinds, for the per-kind counters and lists (JSON keys differ: `next_id` uses the
// singular, `counts` and `order` the plural).
struct Counts {
    std::uint64_t frames = 0, layouts = 0, images = 0, spools = 0, results = 0;
};
// The range of each next_id counter (ADR 0030): from 1 to 4294967296, one past the largest identifier
// (identifiers are 32-bit, 4294967295 included). The counter is 64-bit.
const std::uint64_t kNextIdMin = 1;
const std::uint64_t kNextIdMax = 4294967296ull;
struct NextIds {
    std::uint64_t frame = 1, layout = 1, image = 1, spool = 1, result = 1;
};
struct IdLists {
    std::vector<std::uint32_t> frames, layouts, images, spools, results;
};

struct ManifestEntry {
    std::string path;         // archive entry name
    std::uint64_t size = 0;   // uncompressed size
    std::string sha256;       // 64 lowercase hex characters
};

// Feature names of `required_features`.
extern const char *const kFeatureSurfaceMesh;     // "surface_mesh"
extern const char *const kFeatureStringLevels;    // "string_levels"
extern const char *const kFeatureMultiViewTarget; // "multi_view_target"

// ---- export settings (manifest.json `export`) ----
// What the export pages hold, so that a reopened project shows the same choices. Every member is
// optional: an absent one leaves its has_* flag false and the UI supplies its default. A present
// object holds every member of it.
enum ExportPaper { kExportPaperA4 = 0, kExportPaperA3 = 1 };          // "A4", "A3"
enum ExportOutput { kExportOutputPdf = 0, kExportOutputPrinter = 1 }; // "pdf", "printer"
enum ExportNailFile { // "csv", "json", "dxf", "svg", "gcode"
    kNailFileCsv = 0,
    kNailFileJson = 1,
    kNailFileDxf = 2,
    kNailFileSvg = 3,
    kNailFileGCode = 4
};
enum ExportResults { kExportResultsAll = 0, kExportResultsSelected = 1 }; // "all", "selected"

const char *to_string(ExportPaper p);
bool parse_export_paper(const std::string &text, ExportPaper &out);
const char *to_string(ExportOutput o);
bool parse_export_output(const std::string &text, ExportOutput &out);
const char *to_string(ExportNailFile f);
bool parse_export_nail_file(const std::string &text, ExportNailFile &out);
const char *to_string(ExportResults r);
bool parse_export_results(const std::string &text, ExportResults &out);

// transfer: the profile of the export, the results (all, or the checked ones) and the checked
// results.
struct TransferSettings {
    Profile profile = kProfileFull;
    ExportResults results = kExportResultsAll;
    std::vector<std::uint32_t>
        checked; // result identifiers, no repeat, each one a result of the project
};

// template: the tiles of the nail template (Positioning page).
struct TemplateSettings {
    ExportPaper paper = kExportPaperA4;
    ExportOutput output = kExportOutputPdf;
    std::string printer;   // printer name, "" when none
    double margin_mm = 0;  // 0 to 50
    double overlap_mm = 0; // 0 or more, below the printable area that the export checks
};

// nail_file: the nail file of the Positioning page, with its G-code feed.
struct NailFileSettings {
    ExportNailFile format = kNailFileCsv;
    double feed_rate = 0; // above 0, at most 100000
};

// nail_plan: the paper of the nail plan.
struct NailPlanSettings {
    ExportPaper paper = kExportPaperA4;
};

// JSON key order: safety_margin_percent, feed_rate, transfer, template, nail_file, nail_plan.
struct ExportSettings {
    bool has_safety_margin_percent = false;
    double safety_margin_percent = 0; // 0 to 100
    bool has_feed_rate = false;
    double feed_rate = 0; // above 0, at most 100000: the G-code feed of the path export
    bool has_transfer = false;
    TransferSettings transfer;
    bool has_template = false;
    TemplateSettings template_settings;
    bool has_nail_file = false;
    NailFileSettings nail_file;
    bool has_nail_plan = false;
    NailPlanSettings nail_plan;

    // True when at least one member is present.
    bool any() const {
        return has_safety_margin_percent || has_feed_rate || has_transfer || has_template ||
               has_nail_file || has_nail_plan;
    }
};

// JSON key order: format, min_reader, project_id, title, created_at, modified_at, generator,
// profile, editable, counts, next_id, order, required_features, entries, export, extensions.
struct Manifest {
    FormatId format;
    Version min_reader;
    std::string project_id;           // UUID v4, lowercase canonical
    std::string title;                // up to 1,024 bytes, may be empty
    std::string created_at;           // YYYY-MM-DDTHH:MM:SS[.fff]Z, supplied by the caller
    std::string modified_at;          // same; modified_at >= created_at is not enforced
    Generator generator;
    Profile profile = kProfileFull;
    bool editable = true;             // false for light
    Counts counts;
    NextIds next_id;
    IdLists order;
    std::vector<std::string> required_features; // subset of the three feature names, no repeat
    std::vector<ManifestEntry> entries;
    ExportSettings export_settings; // the `export` member, written when one of its members is present
    std::string extensions_json = "{}"; // compact JSON object, keys namespace.key; never interpreted
};

// The rules of the manifest on its own: format name, min_reader not above format, project_id,
// title, timestamps, light implies not editable, counts equal to the order lists, order lists
// without repeat, next_id above every identifier, required_features known and without repeat,
// entries without repeat, with a SHA-256 pattern and never `mimetype` or `manifest.json`, and the
// export settings (check_export_settings). (That `required_features` is derived from the content
// and that `entries` matches the archive is checked by the validator.)
void check_manifest(const Manifest &manifest, Report &report);

// The rules of the export settings: each number in its range, the printer name at most 1,024
// bytes, the checked results without repeat and each one in `results` (the result identifiers of
// the project). A refusal names the member, as `export.template.margin_mm`.
void check_export_settings(const ExportSettings &settings,
                           const std::vector<std::uint32_t> &results, Report &report);

} // namespace model
} // namespace format
} // namespace loomora

#endif
