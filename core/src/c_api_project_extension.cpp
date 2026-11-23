// C binding of the extension entries of a project (loomora_project.h, "editor: 3D, edit, dependents"): a
// thin forwarding layer over ProjectEditor::set_extension. A try / catch (...) wraps the call, so no
// exception ever crosses a function declared here; no C++ type appears in a signature.
#include "../include/loomora.h"

#include <string>

#include "c_api_project_editor_handle.hpp"
#include "format/report.hpp"
#include "internal/config.hpp"

extern "C" {

int32_t loomora_editor_set_extension(loomora_editor *e, const char *name, const uint8_t *data, size_t len) {
    if (LOOMORA_UNLIKELY(e == nullptr || name == nullptr || (data == nullptr && len != 0)))
        return LOOMORA_ERR_INVALID;
    try {
        e->editor.set_extension(std::string(name), loomora::format::ByteSpan(data, len));
        return 0;
    } catch (...) {
        return loomora::format::code_of_current_exception();
    }
}

} // extern "C"
