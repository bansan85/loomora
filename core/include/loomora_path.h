/* Loomora backend: public C API, path computation (spec 006).
   Included at the end of loomora.h, after loomora_project.h; do not include it first (it relies on
   LOOMORA_API and uint32_t defined there). Valid as C89 and C++98. LOOMORA_ABI_VERSION is unchanged:
   the functions are additive, and a caller checks loomora_path_api_version() before using them.
   Contract: specs/006-path-computation/contracts/c-api-path.md. */
#ifndef LOOMORA_PATH_H
#define LOOMORA_PATH_H

#ifdef __cplusplus
extern "C" {
#endif

/* Version of the path computation API: 1. Never fails. */
LOOMORA_API uint32_t loomora_path_api_version(void);

#ifdef __cplusplus
}
#endif

#endif
