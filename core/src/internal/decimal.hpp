// core/src/internal/decimal.hpp: decimal text of an integer, in place of std::to_string.
//
// std::to_string is declared by <string> only when the C99 switch _GLIBCXX_USE_C99 is on, and the gnustl
// (libstdc++ 4.9) of the Android NDK r15c leaves it off (it is also missing on some old MinGW runtimes). This
// header-only function has the text of std::to_string for the integer types (no locale, a '-' for a negative
// value) and needs no C99 declaration.
#ifndef LOOMORA_INTERNAL_DECIMAL_HPP
#define LOOMORA_INTERNAL_DECIMAL_HPP

#include <string>
#include <type_traits>

namespace loomora {
namespace internal {

namespace decimal_detail {

inline std::string digits_of(unsigned long long value) {
    char buf[24];
    int n = 0;
    do {
        buf[n++] = static_cast<char>('0' + value % 10);
        value /= 10;
    } while (value != 0);
    std::string text;
    while (n > 0)
        text.push_back(buf[--n]);
    return text;
}

template <typename T> std::string of(T value, std::false_type /* unsigned */) {
    return digits_of(static_cast<unsigned long long>(value));
}

template <typename T> std::string of(T value, std::true_type /* signed */) {
    if (value >= 0)
        return digits_of(static_cast<unsigned long long>(value));
    // 0 - x is computed on the unsigned type, so the most negative value does not overflow.
    return "-" + digits_of(0ULL - static_cast<unsigned long long>(value));
}

} // namespace decimal_detail

// Decimal text of an integer of any width (at most 64 bits).
template <typename T> std::string decimal(T value) {
    static_assert(std::is_integral<T>::value, "decimal() takes an integer");
    return decimal_detail::of(value, std::integral_constant<bool, std::is_signed<T>::value>());
}

} // namespace internal
} // namespace loomora

#endif
