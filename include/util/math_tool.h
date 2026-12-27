#ifndef MATH_TOOL_H
#define MATH_TOOL_H

#include <cmath>
#include <limits>

namespace adef {

inline double pi() { return std::atan2(0, -1); }

template<typename T>
constexpr T epsilon() { return std::numeric_limits<T>::epsilon(); }

inline bool is_less(double lhs, double rhs) { return std::isless(lhs, rhs); }

inline bool is_greater(double lhs, double rhs) { return std::isgreater(lhs, rhs); }

inline bool is_equal(double lhs, double rhs)
{
    return std::abs(lhs - rhs) < epsilon<double>();
}

inline bool is_less_equal(double lhs, double rhs)
{
    return is_less(lhs, rhs) || is_equal(lhs, rhs);
}

inline bool is_greater_equal(double lhs, double rhs)
{
    return is_greater(lhs, rhs) || is_equal(lhs, rhs);
}

}

#endif
