// C binding of the path computation module (loomora_path.h). Only the version function exists so far; every
// entry point added by the story tasks wraps its body in try / catch (...), so no exception ever crosses a
// function declared here, and no C++ type appears in a signature.
#include "../include/loomora.h"

extern "C" {

uint32_t loomora_path_api_version(void) { return 1; }

} // extern "C"
