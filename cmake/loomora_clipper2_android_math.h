// cmake/loomora_clipper2_android_math.h: force-included (-include) by cmake/loomora_clipper2.cmake, only when
// LOOMORA_CLIPPER2_ANDROID_MATH_SHIM is ON (the Android Legacy toolchain, cmake/toolchains/android-ndk-r15c.cmake,
// when a configure-time test shows that <cmath> and <cstdlib> do not declare std::round, std::nearbyint,
// std::ilogb and std::llabs). The gnustl (libstdc++ 4.9) of the NDK r15c does not define the C99 switches
// (_GLIBCXX_USE_C99_MATH_TR1 and _GLIBCXX_USE_C99) that make <cmath> and <cstdlib> re-export these functions
// into namespace std, while the headers of the platform declare them in the global namespace (math.h, stdlib.h
// or android/legacy_stdlib_inlines.h). The Clipper2 port calls them as std::round (clipper.core.h),
// std::nearbyint (clipper.core.h), std::ilogb (clipper.core.h, clipper.engine.h) and std::llabs
// (clipper.engine.cpp). Every other toolchain, the Android Modern UI (NDK r30, libc++) included, does not
// include this file.
//
// Adding names to namespace std is undefined behaviour in ISO C++ ([namespace.std]). A using-declaration of
// functions that the C library already declares is the smallest form of it: no new function is defined, std::X
// names the very ::X of the C library, which is what <cmath> itself does when the C99 switch is on. Only the
// double overload of the C function is visible (the float and long double overloads of a complete <cmath> are
// absent): the port calls these functions with double and integer operands only, and an integer operand
// converts to double as it does for the overloads of a complete <cmath>.
#ifndef LOOMORA_CLIPPER2_ANDROID_MATH_H
#define LOOMORA_CLIPPER2_ANDROID_MATH_H

#include <cmath>
#include <cstdlib>

#include <math.h>
#include <stdlib.h>

namespace std {
using ::round;
using ::nearbyint;
using ::ilogb;
using ::llabs;
}  // namespace std

#endif
