/* Loomora backend: public C API, composition of a layout on its support (spec 007).
   Included at the end of loomora.h, after loomora_path.h; do not include it first (it relies on
   LOOMORA_API, the LOOMORA_ERR_* codes and the loomora_editor type defined there). Valid as C89 and
   C++98. LOOMORA_ABI_VERSION is unchanged: the function is additive.
   Contract: docs/implementation/specs/007-job-composition/contracts/c-api.md, section 1. */
#ifndef LOOMORA_COMPOSITION_H
#define LOOMORA_COMPOSITION_H

#ifdef __cplusplus
extern "C" {
#endif

/* Containment of a layout on its support, shifted by the composition offset (offset in millimetres,
   origin at the centre of the support, the layout nails stored relative to that centre).
   Returns 0 when every nail of the layout, shifted by (offset_x_mm, offset_y_mm), lies inside the
   outline of the frame (its centre and its radius, with the tolerance of the nails-within-frame rule).
   On a refusal, field and message receive a NUL-terminated text truncated to the caps:
   - LOOMORA_ERR_INVALID_ITEM and field "offset", message "offset: nail <id> would leave the support",
     when a nail would leave the support;
   - LOOMORA_ERR_INVALID_ITEM with field "frame" or "layout", when frame or layout does not exist or
     does not belong to frame.
   Returns LOOMORA_ERR_INVALID for a NULL editor or a non-finite offset. Does not change the editor. */
LOOMORA_API int32_t loomora_composition_fit_check(const loomora_editor *e, uint32_t frame, uint32_t layout,
                                                  double offset_x_mm, double offset_y_mm, char *field,
                                                  size_t field_cap, char *message, size_t message_cap);

#ifdef __cplusplus
}
#endif

#endif
