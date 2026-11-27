// Floating-point precision of the placement (spec 005, research R4). On 32-bit x86 without SSE2 the doubles are
// computed by the x87 unit, whose precision control is 64-bit extended by default: the intermediate results
// carry 80 bits, so the density, the radii and the Lloyd centroids can differ in the last bit from the x86-64
// build, and so can the nails. FpPrecisionGuard sets the precision control to 53 bits for the lifetime of a run
// and restores the saved control word afterwards, on every return path. With SSE2 (and on x86-64) the doubles are
// computed in SSE2 registers at 53 bits, and the guard does nothing. Internal header, never installed.
#ifndef LOOMORA_PLACEMENT_FP_MODE_HPP
#define LOOMORA_PLACEMENT_FP_MODE_HPP

// 1 on a 32-bit x86 build without SSE2 (the x87 unit computes the doubles), 0 elsewhere. GCC and Clang define
// __SSE2__ with -msse2; MSVC defines _M_IX86_FP as 2 with /arch:SSE2 (1 with /arch:SSE is not enough: the
// doubles still use x87).
#if (defined(__i386__) || defined(_M_IX86)) && !(defined(__SSE2__) || (defined(_M_IX86_FP) && _M_IX86_FP >= 2))
#define LOOMORA_FP_X87_53BIT 1
#else
#define LOOMORA_FP_X87_53BIT 0
#endif

// The control word of the x87 unit or of MSVC: GCC and Clang on x86 read it with fnstcw / fldcw, MSVC with
// _controlfp_s. Any other build has no such control word and reports the IEEE double precision (53 bits).
#if defined(_MSC_VER) && (defined(_M_IX86) || defined(_M_X64))
#define LOOMORA_FP_CW_MSVC 1
#include <float.h>
#elif defined(__GNUC__) && (defined(__i386__) || defined(__x86_64__))
#define LOOMORA_FP_CW_X87 1
#else
#define LOOMORA_FP_CW_NONE 1
#endif

#if LOOMORA_FP_X87_53BIT && !(LOOMORA_FP_CW_X87 || LOOMORA_FP_CW_MSVC)
#error "fp_mode.hpp: the precision guard of 32-bit x86 needs GCC, Clang or MSVC"
#endif

namespace loomora {
namespace placement {

#if LOOMORA_FP_CW_X87

typedef unsigned short fp_control_t;

// The x87 control word of the calling thread.
inline fp_control_t fp_control_get() {
    fp_control_t cw = 0;
    __asm__ __volatile__("fnstcw %0" : "=m"(cw));
    return cw;
}

// Writes the x87 control word of the calling thread.
inline void fp_control_set(fp_control_t cw) {
    __asm__ __volatile__("fldcw %0" : : "m"(cw));
}

// The control word with its precision field (bits 8 and 9, mask 0x0300) set to 53 bits (binary 10, 0x0200).
inline fp_control_t fp_control_with_53bit(fp_control_t cw) {
    return static_cast<fp_control_t>((cw & ~0x0300u) | 0x0200u);
}

// The precision field: 0x0000 (24 bits), 0x0200 (53 bits) or 0x0300 (64 bits, extended).
inline unsigned int fp_precision_bits() {
    return static_cast<unsigned int>(fp_control_get() & 0x0300u);
}

#elif LOOMORA_FP_CW_MSVC

typedef unsigned int fp_control_t;

// The control word of the calling thread: _controlfp_s with an empty mask only reads it.
inline fp_control_t fp_control_get() {
    unsigned int cw = 0;
    _controlfp_s(&cw, 0, 0);
    return cw;
}

// Writes the precision field (_MCW_PC) of cw, and nothing else.
inline void fp_control_set(fp_control_t cw) {
    unsigned int current = 0;
    _controlfp_s(&current, cw, _MCW_PC);
}

// The control word with its precision field set to 53 bits (_PC_53).
inline fp_control_t fp_control_with_53bit(fp_control_t cw) {
    return (cw & ~static_cast<unsigned int>(_MCW_PC)) | _PC_53;
}

// The precision field, in the layout of the x87 field: 0x0000, 0x0200 or 0x0300.
inline unsigned int fp_precision_bits() {
    const unsigned int precision = fp_control_get() & static_cast<unsigned int>(_MCW_PC);
    if (precision == _PC_24)
        return 0x0000u;
    if (precision == _PC_53)
        return 0x0200u;
    return 0x0300u;
}

#else

typedef unsigned int fp_control_t;

// No x87 control word: the doubles are IEEE 53-bit, reported as the 53-bit field.
inline unsigned int fp_precision_bits() {
    return 0x0200u;
}

#endif

// Sets the doubles to 53-bit precision for its lifetime on a 32-bit x86 build without SSE2 (LOOMORA_FP_X87_53BIT),
// and restores the saved control word in its destructor. Does nothing on the other builds. Declare one at the
// start of the computation, on the thread that computes. Not copyable.
class FpPrecisionGuard {
public:
    FpPrecisionGuard() {
#if LOOMORA_FP_X87_53BIT
        saved_ = fp_control_get();
        fp_control_set(fp_control_with_53bit(saved_));
#endif
    }

    ~FpPrecisionGuard() {
#if LOOMORA_FP_X87_53BIT
        fp_control_set(saved_);
#endif
    }

    FpPrecisionGuard(const FpPrecisionGuard &) = delete;
    FpPrecisionGuard &operator=(const FpPrecisionGuard &) = delete;

private:
#if LOOMORA_FP_X87_53BIT
    fp_control_t saved_;
#endif
};

} // namespace placement
} // namespace loomora

#endif // LOOMORA_PLACEMENT_FP_MODE_HPP
