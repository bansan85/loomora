// Fuzz target of the path computation request (spec 006, T077, FR-011): the request JSON of compute_path (path/request.hpp)
// is parsed and validated over the input bytes. The parser must never crash, hang, leak or leave undefined behaviour
// whatever the bytes are; a refusal is an error code and a message, never a fault.
//
//   loomora_fuzz_path_request -timeout=5 corpus-dir seed-dir...   (libFuzzer, when the compiler has it)
//   loomora_fuzz_path_request --seconds 300 seed-dir...           (mutation loop, fuzz_loop.cpp, other hosts)
//
// The seeds are valid requests (one JSON object per file, as in data-model.md, request table); the mutations of
// them reach the parser's field checks, and random bytes reach its syntax checks. The same entry point is called by
// the mutation loop of fuzz_loop.cpp.
#include <cstddef>
#include <cstdint>

#include "path/request.hpp"

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size) {
    loomora::path::Request request;
    char msg[256];
    msg[0] = '\0';
    // The input is not NUL-terminated: the length is passed, the parser does not read past it.
    const std::int32_t rc = loomora::path::parse_request(reinterpret_cast<const char *>(data), size, &request, msg,
                                                         sizeof msg);
    (void)rc; // 0 for a valid request, an error code with a message otherwise: both are expected outcomes
    return 0;
}
