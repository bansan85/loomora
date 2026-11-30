// cmake/loomora_nanoflann_android_math.h: force-included (-include) by core/CMakeLists.txt into the targets that
// include nanoflann (loomora, loomora_shared), only when LOOMORA_NANOFLANN_ANDROID_LOG2_SHIM is ON (the Android
// Legacy toolchain, cmake/toolchains/android-ndk-r15c.cmake, when a configure-time test shows that <cmath> does not
// declare std::log2). nanoflann.hpp (third_party/nanoflann, v1.9.0) calls std::log2 in the constructor of
// KDTreeSingleIndexDynamicAdaptor; the call does not depend on a template parameter, so the name must exist even
// though the backend never uses that class. The gnustl (libstdc++ 4.9) of the NDK r15c re-exports log2 into
// namespace std only when _GLIBCXX_USE_C99_MATH_TR1 is defined, which its armeabi, armeabi-v7a and x86 builds do
// not do, and the C library has no log2 below API 18 (sysroot/usr/include/math.h: __INTRODUCED_IN(18)), so a
// using-declaration of ::log2 is not possible: the function is defined here from frexp and log (C89, every API
// level). Every other toolchain, the Android Modern UI (NDK r30, libc++) included, does not include this file.
//
// Adding a name to namespace std is undefined behaviour in ISO C++ ([namespace.std]); the same technique as the
// Clipper2 shims of this folder, limited to the one missing function. Only the double overload is declared: an
// integer or float operand converts to double, as it does for the overloads of a complete <cmath>.
#ifndef LOOMORA_NANOFLANN_ANDROID_MATH_H
#define LOOMORA_NANOFLANN_ANDROID_MATH_H

#include <cmath>

namespace std {
// x = m * 2^e with m in [0.5, 1): log2(x) = (e - 1) + log2(2m), exact for a power of two. 0 gives -inf, a
// negative number or a NaN gives a NaN, +inf gives +inf, as the C function does.
inline double log2(double x) {
    int exponent = 0;
    const double mantissa = std::frexp(x, &exponent);
    return static_cast<double>(exponent - 1) + std::log(2.0 * mantissa) / 0.69314718055994530942;
}
}  // namespace std

#endif
