// GPU capability report (spec 009, data-model.md "GPU capability report", research D8 and D10,
// contracts/c-api-path-gpu.md): what the GPU engine found on this machine, the reason when the GPU
// cannot run, and the JSON of the report. Header only: it holds no Direct3D type and no state, so
// the pure engine choice compiles on every target. The runtime fills the report. This header offers
// the reason texts of research D8, the single-buffer limit and the JSON writer.
#ifndef LOOMORA_PATH_GPU_GPU_CAPABILITY_HPP
#define LOOMORA_PATH_GPU_GPU_CAPABILITY_HPP

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>

#include "internal/decimal.hpp"

namespace loomora {
namespace path {
namespace gpu {

// Failed step of the capability check. Each value has one reason of research D8, one line for the
// person.
enum class UnusableCause {
    kNoEngineInBuild,    // this build has no GPU engine
    kNoDriver,           // d3d12.dll or dxgi.dll is missing, or no hardware adapter exists
    kNoDirect3d12,       // no device at feature level 11_0 or above
    kNoShaderCompiler,   // d3dcompiler_47.dll is missing
    kKernelCompileFailed // a kernel of this build does not compile
};

// Reason text of a cause. Pre: cause is one of the values above. Returns a string with static
// storage duration. Never fails.
inline const char *unusable_reason(UnusableCause cause) {
    static const char *const kReasons[] = {
        "This build has no GPU engine.",
        "No graphics driver found.",
        "The graphics card does not support Direct3D 12 (feature level 11_0 needed).",
        "The shader compiler is missing.",
        "The graphics kernels did not compile.",
    };
    return kReasons[static_cast<std::size_t>(cause)];
}

// Failure of the GPU engine. what() is one line for the person (a reason of research D8), or a
// technical line that carries the HRESULT in hexadecimal (LOOMORA_ERR_INTERNAL of the C API).
class GpuError : public std::runtime_error {
  public:
    using std::runtime_error::runtime_error;
};

// GPU capability report (data-model.md). usable is false exactly when reason is not empty. Every
// number is zero when no adapter is found.
struct CapabilityReport {
    bool usable = false;
    std::string adapter;       // adapter name, UTF-8, empty when there is no adapter
    bool software = false;     // true only for the WARP adapter
    std::string feature_level; // "11_0", "11_1", ... or empty
    std::uint64_t dedicated_mb = 0;
    std::uint64_t budget_mb = 0;     // memory the engine may use now (research D10)
    std::uint64_t max_buffer_mb = 0; // largest single buffer, see max_buffer_mb_for
    std::string reason;              // one line of research D8, empty when usable
};

// Largest single buffer of the GPU engine in MB: min(max(128, dedicated_mb / 4), 2048) (research
// D10). Never fails.
inline std::uint64_t max_buffer_mb_for(std::uint64_t dedicated_mb) {
    const std::uint64_t quarter = dedicated_mb / 4;
    const std::uint64_t at_least_128 = quarter > 128 ? quarter : 128;
    return at_least_128 < 2048 ? at_least_128 : 2048;
}

// Report of an unusable GPU: the numbers are zero and reason names the failed step. Never fails.
inline CapabilityReport unusable_report(UnusableCause cause) {
    CapabilityReport report;
    report.reason = unusable_reason(cause);
    return report;
}

namespace detail {

// Appends text to out as a JSON string with its quotes. Quotes, backslashes and control bytes are
// escaped. Other bytes, the UTF-8 sequences included, are copied unchanged.
inline void append_json_string(std::string *out, const std::string &text) {
    static const char kHex[] = "0123456789abcdef";
    out->push_back('"');
    for (std::size_t i = 0; i < text.size(); ++i) {
        const unsigned char byte = static_cast<unsigned char>(text[i]);
        if (byte == '"' || byte == '\\') {
            out->push_back('\\');
            out->push_back(static_cast<char>(byte));
        } else if (byte < 0x20) {
            out->append("\\u00");
            out->push_back(kHex[byte >> 4]);
            out->push_back(kHex[byte & 0x0f]);
        } else {
            out->push_back(static_cast<char>(byte));
        }
    }
    out->push_back('"');
}

} // namespace detail

// JSON object of the report, with the members in the order of contracts/c-api-path-gpu.md and no
// spaces. Never fails.
inline std::string capability_report_json(const CapabilityReport &report) {
    std::string json = "{\"usable\":";
    json += report.usable ? "true" : "false";
    json += ",\"adapter\":";
    detail::append_json_string(&json, report.adapter);
    json += ",\"software\":";
    json += report.software ? "true" : "false";
    json += ",\"feature_level\":";
    detail::append_json_string(&json, report.feature_level);
    json += ",\"dedicated_mb\":" + internal::decimal(report.dedicated_mb);
    json += ",\"budget_mb\":" + internal::decimal(report.budget_mb);
    json += ",\"max_buffer_mb\":" + internal::decimal(report.max_buffer_mb);
    json += ",\"reason\":";
    detail::append_json_string(&json, report.reason);
    json += "}";
    return json;
}

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
