// loomora_path_fixture (T045): writes the two reference projects of spec 006 into a directory:
//   <dir>/path-reference.loomora        250 nails (the reference layout, SC-001 and SC-003), String "Test"
//   <dir>/path-reference-small.loomora  24 nails (the small variant)
// Both are built by reference_project.hpp through the public C API and checked by tools/check_loomora.py.
// Registered in core/tests/CMakeLists.txt (host builds only); tools/run_ui_tests.py runs it for the compute-path scenario.
//
// Usage: loomora_path_fixture <output-directory>
// Exit status: 0 both files written, 1 a file could not be built or saved, 2 usage error.
#include <cstdio>
#include <string>

#include "reference_project.hpp"

namespace {

int write_project(const std::string &path, std::uint32_t nail_count, const char *title,
                  bool with_string) {
    loomora_editor *editor = nullptr;
    path_reference::Ids ids = path_reference::Ids();
    int32_t rc =
        path_reference::build_reference_project(&editor, nail_count, &ids, title, with_string);
    if (rc != 0) {
        std::fprintf(stderr, "%s: building the project failed (code %ld)\n", path.c_str(), static_cast<long>(rc));
        return 1;
    }
    rc = path_reference::save_project(editor, path.c_str());
    loomora_editor_close(editor);
    if (rc != 0) {
        std::fprintf(stderr, "%s: saving failed (code %ld)\n", path.c_str(), static_cast<long>(rc));
        return 1;
    }
    std::printf("%s: %u nails, frame %u, layout %u, image %u, spool %u\n", path.c_str(),
                static_cast<unsigned>(ids.nails), static_cast<unsigned>(ids.frame),
                static_cast<unsigned>(ids.layout), static_cast<unsigned>(ids.image),
                static_cast<unsigned>(ids.spool));
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    if (argc != 2) {
        std::fprintf(stderr, "usage: loomora_path_fixture <output-directory>\n");
        return 2;
    }
    const std::string dir = argv[1];
    if (write_project(dir + "/path-reference.loomora", path_reference::kReferenceNailCount, "Path reference", true) != 0)
        return 1;
    if (write_project(dir + "/path-reference-small.loomora", path_reference::kSmallNailCount,
                      "Path reference (small)", false) != 0)
        return 1;
    return 0;
}
