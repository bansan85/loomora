// Path computation, request (spec 006): see request.hpp.
//
// Every value is read through the JSON layer of the format (json_in.hpp): as_u32, as_number, as_string, is_null and
// the array accessors. A refusal is a format::FormatError with LOOMORA_ERR_INVALID_ITEM and the message
// "<field>: <rule>", turned into the output buffer by parse_request. Refusals are never raised inside a try block
// that would wrap them again, so the field name appears once.
#include "path/request.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include "format/codec/nails_codec.hpp"
#include "format/json/json_in.hpp"
#include "format/model/layout.hpp"
#include "format/report.hpp"
#include "internal/decimal.hpp"
#include "placement/motif.hpp"

namespace loomora {
namespace path {

namespace {

namespace json = format::json;

// The entry name of the request text, in the issues of the JSON reader.
const char kEntry[] = "request";

// The entry name of the nails member, in the issues of the nails codec.
const char kNailsEntry[] = "nails";

// The longest string accepted for a member that takes one of a few words (mode, resolution, ...).
const std::size_t kMaxWordBytes = 64;

// Refuses the member `field`: the message is "<field>: <rule>".
[[noreturn]] void refuse(const char *field, const std::string &rule) {
    throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, std::string(field) + ": " + rule);
}

// Copies `text` into `buf` (`cap` bytes, NUL-terminated); a longer text is cut.
void copy_message(const char *text, char *buf, std::size_t cap) {
    if (buf == nullptr || cap == 0)
        return;
    std::size_t n = std::strlen(text);
    if (n > cap - 1)
        n = cap - 1;
    std::memcpy(buf, text, n);
    buf[n] = '\0';
}

// The refusals below are raised after their catch block, never inside it: a throw from a catch handler crashes the
// unwinder of the clang AddressSanitizer build on Windows (found by the request fuzzer, on a truncated JSON text).

// Parses the request text into `doc`. A text that is not strict JSON is refused under the field "request".
void parse_text(const char *text, std::size_t len, json::Document &doc) {
    std::string rule;
    try {
        json::parse_document(text, len, doc, kEntry);
        return;
    } catch (const format::FormatError &e) {
        rule = e.what();
    }
    refuse("request", rule);
}

// The members of the root object; a root that is not an object is refused under the field "request".
json::Fields root_fields(const json::Document &doc) {
    std::string rule;
    try {
        return json::Fields(doc, kEntry, std::string());
    } catch (const format::FormatError &e) {
        rule = e.what();
    }
    refuse("request", rule);
}

// A JSON number, as a double; a value that is not a number is refused under `field`.
double number_of(const json::Value &v, const char *field) {
    std::string rule;
    try {
        return json::as_number(v, kEntry, std::string());
    } catch (const format::FormatError &e) {
        rule = e.what();
    }
    refuse(field, rule);
}

// An identifier (an unsigned 32-bit integer); a value that is not one is refused under `field`.
std::uint32_t id_of(const json::Value &v, const char *field) {
    std::string rule;
    try {
        return json::as_u32(v, kEntry, std::string());
    } catch (const format::FormatError &e) {
        rule = e.what();
    }
    refuse(field, rule);
}

// An image member (frame, layout or image): required when the request names no String, optional
// otherwise, since the String gives it (spec 014). Returns whether the member is given; *out is set
// in that case.
bool image_id(const json::Fields &root, const char *field, bool has_string, std::uint32_t *out) {
    const json::Value *v = root.find(field);
    if (v == nullptr) {
        if (!has_string)
            refuse(field, "a required member is missing");
        return false;
    }
    *out = id_of(*v, field);
    return true;
}

// A string member that takes one of a few words; `fallback` when the member is absent.
std::string word_of(const json::Fields &root, const char *field, const char *fallback) {
    const json::Value *v = root.find(field);
    if (v == nullptr)
        return fallback;
    std::string rule;
    try {
        return json::as_string(*v, kEntry, std::string(), kMaxWordBytes);
    } catch (const format::FormatError &e) {
        rule = e.what();
    }
    refuse(field, rule);
}

// A number in the range from `low` to `high`, `low` excluded when `low_open`; `rule` states the range in the
// refusal.
double real_in(const json::Value &v, const char *field, double low, bool low_open, double high, const char *rule) {
    const double d = number_of(v, field);
    const bool above_low = low_open ? d > low : d >= low;
    if (!above_low || d > high)
        refuse(field, std::string("must be ") + rule);
    return d;
}

// An integer from `low` to `high`; a fraction, or a value out of the range, is refused with the range.
std::uint32_t integer_in(const json::Value &v, const char *field, std::uint32_t low, std::uint32_t high) {
    const double d = number_of(v, field);
    if (d != std::floor(d) || d < static_cast<double>(low) || d > static_cast<double>(high))
        refuse(field, "must be an integer from " + json::dec(low) + " to " + json::dec(high));
    return static_cast<std::uint32_t>(d);
}

// The spools of "spools": an array of one or more distinct identifiers, in weaving order (research D15). Required
// unless the request names a String, which gives them (spec 014). Returns whether the member is given; *out holds
// the ids in that case. The existence is checked by the project, not here.
bool spools_of(const json::Fields &root, bool has_string, std::vector<std::uint32_t> *out) {
    const json::Value *list = root.find("spools");
    if (list == nullptr) {
        if (!has_string)
            refuse("spools", "a required member is missing");
        return false;
    }
    std::size_t count = 0;
    bool is_array = true;
    try {
        count = json::array_size(*list, kEntry, std::string());
    } catch (const format::FormatError &) {
        is_array = false;
    }
    if (!is_array)
        refuse("spools", "must be an array of spool ids");
    if (count == 0)
        refuse("spools", "Select at least one spool.");
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t id = id_of(json::array_item(*list, i, kEntry, std::string()), "spools");
        if (std::find(out->begin(), out->end(), id) != out->end())
            refuse("spools", "spool " + json::dec(id) + " is listed twice");
        out->push_back(id);
    }
    return true;
}

// ---- the vector mode (spec 010, contracts/vector-run.md section 1) ----

// The tokens of fill_pattern (ADR 0025) and of pairing (FR-021), as the refusal reasons list them.
const char kFillPatternList[] = "none, hatching, triangulation, polygonal_patterns, eulerian_path";
const char kPairingList[] = "greedy_local, exact";

// The members that hold the object of a pattern. A request holds the object of its own pattern only.
const char *const kPatternObjects[] = {"hatching", "triangulation", "polygonal_patterns", "eulerian_path"};

// Refuses a vector request: the message is the text {"status":"refused","code":"<token>","reason":"<text>"} of
// contracts/motif-layout.md section 3, with the code of the closed list of motif.hpp. parse_request copies it into the
// message buffer as it does for the other refusals.
[[noreturn]] void refuse_vector(placement::RefusalCode code, const std::string &reason) {
    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    w.StartObject();
    w.Key("status");
    w.String("refused");
    w.Key("code");
    w.String(placement::refusal_token(code));
    w.Key("reason");
    w.String(reason.c_str(), static_cast<rapidjson::SizeType>(reason.size()));
    w.EndObject();
    throw format::FormatError(LOOMORA_ERR_INVALID_ITEM, std::string(out.GetString(), out.GetSize()));
}

// The token of the member `field`, `fallback` when it is absent. A value that is not a text is refused with the code
// unknown_token, and `list` names the accepted tokens.
std::string token_of(const json::Fields &root, const char *field, const char *fallback, const char *list) {
    const json::Value *v = root.find(field);
    if (v == nullptr)
        return fallback;
    if (!v->IsString())
        refuse_vector(placement::RefusalCode::kUnknownToken,
                      std::string(field) + " value is not a text, it must be one of " + list);
    return std::string(v->GetString(), v->GetStringLength());
}

// The text of the motif of a request, in the form parse_motif reads: {"pattern":"<token>","<token>":{...}} where the
// object is the one of the request. An absent object is left out, so parse_motif gives every default. The parsing and
// the rules of the parameters are the ones of the Compute nails method (motif.cpp), there is no second parser.
std::string motif_text(const std::string &token, const json::Value *object) {
    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    w.StartObject();
    w.Key("pattern");
    w.String(token.c_str(), static_cast<rapidjson::SizeType>(token.size()));
    if (object != nullptr) {
        w.Key(token.c_str(), static_cast<rapidjson::SizeType>(token.size()));
        object->Accept(w);
    }
    w.EndObject();
    return std::string(out.GetString(), out.GetSize());
}

// Checks the members that only a vector request reads: fill_pattern and its object, and pairing. Then the engine: the
// vector run is CPU only, so "gpu" is refused and "auto" reads as "cpu" in r.engine. The order is the one of
// data-model.md section 3: the parameter checks (parse_motif, foreign member, unknown token), the engine, the pattern.
// The page values (line_count, max_length_m, error_threshold_pct, resolution, start_nail, spool) are the
// photographic ones and are read above. "transparency" is not read, as in a photographic request: the opacity of the
// run is the spool's. The values are only checked here: the run reads the motif of the request again to compare it
// with the motif of the layout (V5), and the pairing again at the creation of the job.
// The checks of the run that need the project (V1, the image, V5, V5b, V6 and the nail cap) are in c_api_path.cpp,
// after check_project, because the request holds no project. The GPU refusal is here, so that a vector request with the
// engine gpu is refused before the GPU choice of c_api_path.cpp is reached.
void check_vector(const json::Fields &root, Request &r) {
    if (r.spools.size() > 1)
        refuse("spools", "a vector run takes one spool");
    const std::string fill = token_of(root, "fill_pattern", "none", kFillPatternList);
    const bool none = fill == "none";
    const bool eulerian = fill == "eulerian_path";
    const bool graph = fill == "triangulation" || fill == "polygonal_patterns";
    if (!none && !eulerian && !graph && fill != "hatching")
        refuse_vector(placement::RefusalCode::kUnknownToken,
                      "fill_pattern value " + fill + " is not one of " + kFillPatternList);

    if (!none) {
        // A pattern object that is not the one of the pattern in use is a member of another pattern.
        for (std::size_t i = 0; i < sizeof kPatternObjects / sizeof kPatternObjects[0]; ++i)
            if (fill != kPatternObjects[i] && root.has(kPatternObjects[i]))
                refuse_vector(placement::RefusalCode::kForeignMember,
                              std::string(kPatternObjects[i]) + " is not a member of " + fill);

        // The compute schema declares no object for eulerian_path, so its member is refused here.
        if (eulerian && root.has("eulerian_path"))
            refuse_vector(
                placement::RefusalCode::kForeignMember,
                "eulerian_path is not a member of the request: eulerian_path has no object");

        // The object of the pattern is checked by the rules of the motif (parse_motif).
        const json::Value *object = root.find(fill.c_str());
        placement::Motif motif;
        placement::Refusal refusal;
        if (!placement::parse_motif(motif_text(fill, object), motif, refusal))
            refuse_vector(refusal.code, refusal.reason);

        // pairing: triangulation and polygonal_patterns only (D3).
        const json::Value *pairing = root.find("pairing");
        if (pairing != nullptr) {
            if (!graph)
                refuse_vector(placement::RefusalCode::kForeignMember, "pairing is not a member of " + fill);
            const std::string token = token_of(root, "pairing", "greedy_local", kPairingList);
            if (token != "greedy_local" && token != "exact")
                refuse_vector(placement::RefusalCode::kUnknownToken,
                              "pairing value " + token + " is not one of " + kPairingList);
        }
    }

    if (r.engine == kEngineGpu)
        refuse_vector(placement::RefusalCode::kGpuEngine, "vector runs on the CPU only");
    r.engine = kEngineCpu;

    if (none)
        refuse_vector(placement::RefusalCode::kPatternNotVector,
                      "fill_pattern none is not a vector pattern: choose hatching, triangulation, polygonal_patterns "
                      "or eulerian_path");
}

// ---- the nails member (spec 011, Q5) ----

// Refuses a repeated id of the member. check_nails would give the layout message, so the member is checked here.
void check_ids_unique(const format::model::NailTable &table) {
    std::vector<std::uint32_t> ids(table.id);
    std::sort(ids.begin(), ids.end());
    for (std::size_t i = 1; i < ids.size(); ++i)
        if (ids[i] == ids[i - 1])
            refuse("nails",
                   "nail " + loomora::internal::decimal(ids[i]) +
                       ": identifier used twice in the nails");
}

// The nails of the member "nails": an array of nail objects in the layout form of nails.json (project-format 4.3). The
// codec of nails.json reads them and model::check_nails checks their values, so a nail is accepted here exactly when a
// layout nail would be. A refusal names the field nails and the first problem found.
std::vector<format::model::Nail> nails_of(const json::Value &list) {
    if (!list.IsArray())
        refuse("nails", "must be an array of nails");
    rapidjson::StringBuffer out;
    rapidjson::Writer<rapidjson::StringBuffer> w(out);
    w.StartObject();
    w.Key("nails");
    list.Accept(w);
    w.EndObject();
    json::MemoryByteReader in(out.GetString(), out.GetSize());
    format::model::NailTable table(false);
    std::string rule;
    bool failed = false;
    try {
        format::codec::read_nails(in, false, table, kNailsEntry);
    } catch (const format::FormatError &e) {
        rule = e.what();
        failed = true;
    }
    if (failed)
        refuse("nails", rule);
    check_ids_unique(table);
    format::Report report;
    format::model::check_nails(table, kNailsEntry, 0u, report);
    for (std::size_t i = 0; i < report.count(); ++i)
        if (report.at(i).severity == format::kError)
            refuse("nails", report.at(i).message);
    std::vector<format::model::Nail> nails;
    nails.reserve(table.size());
    for (std::size_t i = 0; i < table.size(); ++i)
        nails.push_back(table.get(i));
    return nails;
}

// Reads the members of the request text into `r`: the names, defaults and refusals of data-model.md, request table.
void read_request(const char *text, std::size_t len, Request &r) {
    json::Document doc;
    parse_text(text, len, doc);
    const json::Fields root = root_fields(doc);

    // string: null or absent means none (spec 014, research R4).
    const json::Value *string_member = root.find("string");
    r.has_string = string_member != nullptr && !json::is_null(*string_member);
    r.string_id = r.has_string ? id_of(*string_member, "string") : 0u;
    r.has_frame = image_id(root, "frame", r.has_string, &r.frame);
    r.has_layout = image_id(root, "layout", r.has_string, &r.layout);
    r.has_image = image_id(root, "image", r.has_string, &r.image);
    r.has_spool = spools_of(root, r.has_string, &r.spools);
    r.spool = r.has_spool ? r.spools[0] : 0u;

    // start_nail: null, or absent, is the first nail of the layout.
    const json::Value *start = root.find("start_nail");
    r.has_start_nail = start != nullptr && !json::is_null(*start);
    r.start_nail = r.has_start_nail ? id_of(*start, "start_nail") : 0u;

    // nails: absent means the nails of the layout (research Q5).
    const json::Value *list = root.find("nails");
    r.has_nails = list != nullptr;
    if (r.has_nails)
        r.nails = nails_of(*list);

    // mode: photo (default) or vector (spec 010). The members of the vector mode are checked at the end. algorithm:
    // greedy only (least_squares and metaheuristic are refused).
    const std::string mode = word_of(root, "mode", "photo");
    const bool vector_mode = mode == "vector";
    if (!vector_mode && mode != "photo")
        refuse("mode", "must be photo or vector");

    const std::string algorithm = word_of(root, "algorithm", "greedy");
    if (algorithm == "least_squares" || algorithm == "metaheuristic")
        refuse("algorithm", algorithm + " is refused, only greedy is supported");
    if (algorithm != "greedy")
        refuse("algorithm", "must be greedy");

    const json::Value *v = root.find("line_count");
    r.line_count = v != nullptr ? integer_in(*v, "line_count", 1u, 100000u) : 3000u;

    v = root.find("max_length_m");
    r.max_length_m = v != nullptr ? real_in(*v, "max_length_m", 0.0, true, 100000.0,
                                            "greater than 0 and at most 100000")
                                  : 300.0;

    v = root.find("error_threshold_pct");
    r.error_threshold_pct = v != nullptr ? real_in(*v, "error_threshold_pct", 0.0, false, 100.0, "from 0 to 100")
                                         : 1.0;

    // string_diameter_mm is range-checked when present, and not used: the string is the diameter_mm of the spool
    // (research D15). The opacity is the spool's: a transparency member is not read, as any member outside the table.
    v = root.find("string_diameter_mm");
    r.has_string_diameter = v != nullptr;
    r.string_diameter_mm = r.has_string_diameter
                               ? real_in(*v, "string_diameter_mm", 0.0, true, 100.0,
                                         "greater than 0 and at most 100")
                               : 0.0;

    v = root.find("contrast");
    r.contrast = v != nullptr ? real_in(*v, "contrast", -100.0, false, 100.0, "from -100 to 100") : 0.0;

    const std::string resolution = word_of(root, "resolution", "standard");
    if (resolution == "standard")
        r.resolution = kStandard;
    else if (resolution == "high_quality")
        r.resolution = kHighQuality;
    else if (resolution == "low_memory")
        r.resolution = kLowMemory;
    else
        refuse("resolution", "must be standard, high_quality or low_memory");

    // engine: auto, cpu or gpu. gpu_adapter: hardware or software.
    const std::string engine = word_of(root, "engine", "auto");
    if (engine == "auto")
        r.engine = kEngineAuto;
    else if (engine == "cpu")
        r.engine = kEngineCpu;
    else if (engine == "gpu")
        r.engine = kEngineGpu;
    else
        refuse("engine", "must be auto, cpu or gpu");

    const std::string gpu_adapter = word_of(root, "gpu_adapter", "hardware");
    if (gpu_adapter == "hardware")
        r.gpu_adapter = kGpuAdapterHardware;
    else if (gpu_adapter == "software")
        r.gpu_adapter = kGpuAdapterSoftware;
    else
        refuse("gpu_adapter", "must be hardware or software");

    const std::string strategy = word_of(root, "strategy", "sequential");
    if (strategy == "sequential")
        r.strategy = kSequential;
    else if (strategy == "interleaved")
        r.strategy = kInterleaved;
    else
        refuse("strategy", "must be sequential or interleaved");

    // Several spools are woven on the CPU: the GPU search holds one string. auto takes the CPU, gpu is refused.
    if (r.spools.size() > 1) {
        if (r.engine == kEngineGpu)
            refuse("engine", "several spools run on the CPU only");
        r.engine = kEngineCpu;
    }

    if (vector_mode)
        check_vector(root, r);
}

} // namespace

std::int32_t parse_request(const char *json_text, std::size_t len, Request *out, char *msg, std::size_t cap) {
    if (msg != nullptr && cap > 0)
        msg[0] = '\0';
    if (json_text == nullptr || out == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        Request r = Request(); // value-initialized: every member zero (kStandard, kEngineAuto, kGpuAdapterHardware,
                               // kSequential are 0)
        read_request(json_text, len, r);
        *out = r;
        return 0;
    } catch (const format::FormatError &e) {
        copy_message(e.what(), msg, cap);
        return e.code();
    } catch (...) {
        return format::code_of_current_exception();
    }
}

} // namespace path
} // namespace loomora
