// cmake/loomora_clipper2_compat.h: force-included (-include) by cmake/loomora_clipper2.cmake, only when
// LOOMORA_CLIPPER2_MAX_ALIGN_SHIM is ON (GCC older than 4.9). The Clipper2 port uses std::max_align_t
// (clipper.engine.h, in the templates Arena::New and Arena::NewAtBack, and clipper.engine.cpp), which the
// libstdc++ of GCC 4.8 does not declare in namespace std, while the global ::max_align_t of <stddef.h>
// exists. Every other compiler does not include this file.
#ifndef LOOMORA_CLIPPER2_COMPAT_H
#define LOOMORA_CLIPPER2_COMPAT_H

#include <stddef.h>

namespace std {
using ::max_align_t;
}

#endif
