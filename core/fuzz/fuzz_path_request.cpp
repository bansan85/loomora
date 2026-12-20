// Fuzz target of the path computation request (spec 006, T077, FR-011, and spec 010, T049): the request JSON of
// compute_path (path/request.hpp) is parsed and validated over the input bytes. The parser must never crash, hang,
// leak or leave undefined behaviour whatever the bytes are. A refusal is an error code and a message, never a fault.
//
//   loomora_fuzz_path_request -timeout=5 corpus-dir seed-dir...   (libFuzzer, when the compiler has it)
//   loomora_fuzz_path_request --seconds 300 seed-dir...           (mutation loop, fuzz_loop.cpp, other hosts)
//
// The seeds are valid requests (one JSON object per file, as in data-model.md, request table). The mutations of
// them reach the parser's field checks, and random bytes reach its syntax checks. The same entry point is called by
// the mutation loop of fuzz_loop.cpp.
//
// Each input is also parsed inside a vector-mode request (contracts/vector-run.md, section 1), once for each template
// of kTemplates. The input is the body of one member group: the object of a fill pattern, the value of pairing or of
// fill_pattern, or the object of a motif (the layout member of contracts/motif-layout.md, section 1). A request does
// not read a motif, so the parser only has to stay safe on it. The fuzzer thus reaches the members of the vector mode
// without a seed of its own.
#include <cstddef>
#include <cstdint>
#include <string>

#include "path/request.hpp"

namespace {

// The head of a vector-mode request: the page values and the image ids of contracts/vector-run.md,
// section 1.
const char kVectorHead[] = "{\"mode\":\"vector\",\"engine\":\"cpu\",\"frame\":0,\"layout\":0,\"image\":0,"
                           "\"spools\":[0],\"line_count\":100,\"max_length_m\":300,\"error_threshold_pct\":1,"
                           "\"resolution\":\"standard\",\"start_nail\":null,";

// The text before and after the fuzz input in a vector-mode request.
struct Template {
    const char *before;
    const char *after;
};

const Template kTemplates[] = {
    {"\"fill_pattern\":\"hatching\",\"hatching\":{", "}}"},
    {"\"fill_pattern\":\"triangulation\",\"triangulation\":{", "},\"pairing\":\"greedy_local\"}"},
    {"\"fill_pattern\":\"polygonal_patterns\",\"polygonal_patterns\":{", "},\"pairing\":\"exact\"}"},
    {"\"fill_pattern\":\"eulerian_path\",\"eulerian_path\":{", "}}"},
    {"\"fill_pattern\":\"triangulation\",\"triangulation\":{\"spacing_mm\":10},\"pairing\":", "}"},
    {"\"fill_pattern\":\"hatching\",\"hatching\":{\"angle_deg\":45,\"step_mm\":5},"
     "\"motif\":{\"pattern\":\"hatching\",\"hatching\":{",
     "}}}"},
    {"\"fill_pattern\":", "}"},
};

// One parse of `len` bytes. A refusal is an expected outcome, so the code and the message are not checked here.
void parse_once(const char *text, std::size_t len) {
    loomora::path::Request request;
    char msg[256];
    msg[0] = '\0';
    const std::int32_t rc = loomora::path::parse_request(text, len, &request, msg, sizeof msg);
    (void)rc; // 0 for a valid request, an error code with a message otherwise: both are expected outcomes
}

} // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    // The input is not NUL-terminated: the length is passed, the parser does not read past it.
    const char *text = reinterpret_cast<const char *>(data);
    parse_once(text, size);
    const std::string body = size == 0 ? std::string() : std::string(text, size);
    for (std::size_t i = 0; i < sizeof kTemplates / sizeof kTemplates[0]; ++i) {
        const std::string request = std::string(kVectorHead) + kTemplates[i].before + body + kTemplates[i].after;
        parse_once(request.data(), request.size());
    }
    return 0;
}
