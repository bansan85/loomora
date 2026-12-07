// Embedded kernel text (spec 009, research D2). The HLSL files of core/src/path/gpu/shaders/ are
// written into the build tree as C string literals by cmake/loomora_gpu_shaders.cmake, which also
// defines shader_text. This header only declares it. Offers: shader_text(file_name). Hides: the
// escaping of the text and the list of embedded files.
#ifndef LOOMORA_PATH_GPU_SHADER_TEXT_HPP
#define LOOMORA_PATH_GPU_SHADER_TEXT_HPP

namespace loomora {
namespace path {
namespace gpu {

// Text of the embedded kernel file named file_name, for example "gains.hlsl". Returns a pointer to
// static text, or nullptr when file_name is null or names no embedded file. The text is never freed
// and never changes. Never fails.
const char *shader_text(const char *file_name);

} // namespace gpu
} // namespace path
} // namespace loomora

#endif
