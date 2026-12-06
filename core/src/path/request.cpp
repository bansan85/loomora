// Path computation, request (spec 006): see request.hpp.
//
// Every value is read through the JSON layer of the format (json_in.hpp): as_u32, as_number, as_string, is_null and
// the array accessors. A refusal is a format::FormatError with LOOMORA_ERR_INVALID_ITEM and the message
// "<field>: <rule>", turned into the output buffer by parse_request. Refusals are never raised inside a try block
// that would wrap them again, so the field name appears once.
#include "path/request.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>

#include "format/json/json_in.hpp"
#include "format/report.hpp"

namespace loomora {
namespace path {

namespace {

namespace json = format::json;

// The entry name of the request text, in the issues of the JSON reader.
const char kEntry[] = "request";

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

// A picture member (frame, layout or image): required when the request names no composition,
// optional otherwise, since the composition gives it (research D8). Returns whether the member is
// given; *out is set in that case.
bool picture_id(const json::Fields &root, const char *field, bool has_composition,
                std::uint32_t *out) {
    const json::Value *v = root.find(field);
    if (v == nullptr) {
        if (!has_composition)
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

// The one spool of "spools": an array of exactly one identifier (research D15). The existence is checked by the
// project, not here.
std::uint32_t spool_of(const json::Fields &root) {
    const json::Value *list = root.find("spools");
    if (list == nullptr)
        refuse("spools", "a required member is missing");
    const char *rule = "Select one spool: an array of exactly one spool id";
    std::size_t count = 0;
    bool is_array = true;
    try {
        count = json::array_size(*list, kEntry, std::string());
    } catch (const format::FormatError &) {
        is_array = false;
    }
    if (!is_array || count != 1)
        refuse("spools", rule);
    return id_of(json::array_item(*list, 0, kEntry, std::string()), "spools");
}

// Reads the members of the request text into `r`: the names, defaults and refusals of data-model.md, request table.
void read_request(const char *text, std::size_t len, Request &r) {
    json::Document doc;
    parse_text(text, len, doc);
    const json::Fields root = root_fields(doc);

    // composition: null or absent means none (research D8).
    const json::Value *composition = root.find("composition");
    r.has_composition = composition != nullptr && !json::is_null(*composition);
    r.composition = r.has_composition ? id_of(*composition, "composition") : 0u;
    r.has_frame = picture_id(root, "frame", r.has_composition, &r.frame);
    r.has_layout = picture_id(root, "layout", r.has_composition, &r.layout);
    r.has_image = picture_id(root, "image", r.has_composition, &r.image);
    r.spool = spool_of(root);

    // start_nail: null, or absent, is the first nail of the layout.
    const json::Value *start = root.find("start_nail");
    r.has_start_nail = start != nullptr && !json::is_null(*start);
    r.start_nail = r.has_start_nail ? id_of(*start, "start_nail") : 0u;

    // mode and algorithm: photo and greedy only (vector, least_squares and metaheuristic are refused).
    const std::string mode = word_of(root, "mode", "photo");
    if (mode == "vector")
        refuse("mode", "vector is refused, only photo is supported");
    if (mode != "photo")
        refuse("mode", "must be photo");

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

    // engine: auto, cpu or gpu. gpu_adapter: hardware or software. strategy: interleaved is refused.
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
    if (strategy == "interleaved")
        refuse("strategy", "interleaved is refused, only sequential is supported");
    if (strategy != "sequential")
        refuse("strategy", "must be sequential");
    r.strategy = kSequential;
}

} // namespace

std::int32_t parse_request(const char *json_text, std::size_t len, Request *out, char *msg, std::size_t cap) {
    if (msg != nullptr && cap > 0)
        msg[0] = '\0';
    if (json_text == nullptr || out == nullptr)
        return LOOMORA_ERR_INVALID;
    try {
        Request r = Request(); // value-initialised: every member zero (kStandard, kEngineAuto, kGpuAdapterHardware,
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
