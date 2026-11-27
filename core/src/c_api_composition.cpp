// C API of the composition (spec 007, T011; contracts/c-api.md, section 1). Stub: the containment check is
// not implemented yet, so every call refuses with LOOMORA_ERR_INTERNAL and reads or writes nothing. The
// tests of core/tests/composition/ fail on this stub until the real check replaces it.
#include "../include/loomora.h"
#include "../include/loomora_composition.h"

int32_t loomora_composition_fit_check(const loomora_editor *e, uint32_t frame, uint32_t layout,
                                      double offset_x_mm, double offset_y_mm, char *field,
                                      size_t field_cap, char *message, size_t message_cap) {
    (void)e;
    (void)frame;
    (void)layout;
    (void)offset_x_mm;
    (void)offset_y_mm;
    (void)field;
    (void)field_cap;
    (void)message;
    (void)message_cap;
    return LOOMORA_ERR_INTERNAL;
}
