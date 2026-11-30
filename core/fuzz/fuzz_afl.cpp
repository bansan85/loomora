// AFL++ entry of the .loomora reader (T072): AFL++ hands each test case as a file, the path being the
// argument that replaces @@, or on stdin when there is no argument. The bytes are passed to the same
// entry point as the libFuzzer target and the mutation loop (LLVMFuzzerTestOneInput of fuzz_project.cpp).
// No libFuzzer is needed: the compiler wrapper of AFL++ instruments the backend for the coverage.
//
//   CC=afl-gcc-fast CXX=afl-g++-fast cmake -S . -B ~/loomora-build/fuzz-afl -DLOOMORA_BUILD_FUZZ=ON
//   cmake --build ~/loomora-build/fuzz-afl --target loomora_fuzz_afl
//   afl-fuzz -i <seeds> -o <out> -- ~/loomora-build/fuzz-afl/loomora_fuzz_afl @@
//   loomora_fuzz_afl file.loomora        (replays one input, without AFL++)
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t *data, std::size_t size);

namespace {

// Reads the whole stream. Returns false on a read error.
bool read_all(std::FILE *f, std::vector<std::uint8_t> &out) {
    std::uint8_t chunk[65536];
    for (;;) {
        const std::size_t n = std::fread(chunk, 1, sizeof chunk, f);
        out.insert(out.end(), chunk, chunk + n);
        if (n < sizeof chunk)
            return std::ferror(f) == 0;
    }
}

} // namespace

int main(int argc, char **argv) {
    std::FILE *f = stdin;
    if (argc > 1) {
        f = std::fopen(argv[1], "rb");
        if (!f) {
            std::perror(argv[1]);
            return 2;
        }
    }
    std::vector<std::uint8_t> input;
    const bool ok = read_all(f, input);
    if (f != stdin)
        std::fclose(f);
    if (!ok) {
        std::fprintf(stderr, "loomora_fuzz_afl: read error\n");
        return 2;
    }
    LLVMFuzzerTestOneInput(input.empty() ? nullptr : input.data(), input.size());
    return 0;
}
