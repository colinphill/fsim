// SPDX-License-Identifier: Apache-2.0
#include "fsim/support/systemverilog_real_math.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace fsim::support {

std::optional<SystemVerilogRealMathFunction> systemverilog_real_math_function(
    const SystemTf routine)
{
    using Entry = std::pair<SystemTf, SystemVerilogRealMathFunction>;
    static const std::array functions {
        Entry { SystemTf::ln, { 1U, [](double x, double) { return std::log(x); } } },
        Entry { SystemTf::log10, { 1U, [](double x, double) { return std::log10(x); } } },
        Entry { SystemTf::exp, { 1U, [](double x, double) { return std::exp(x); } } },
        Entry { SystemTf::sqrt, { 1U, [](double x, double) { return std::sqrt(x); } } },
        Entry { SystemTf::pow, { 2U, [](double x, double y) { return std::pow(x, y); } } },
        Entry { SystemTf::floor, { 1U, [](double x, double) { return std::floor(x); } } },
        Entry { SystemTf::ceil, { 1U, [](double x, double) { return std::ceil(x); } } },
        Entry { SystemTf::sin, { 1U, [](double x, double) { return std::sin(x); } } },
        Entry { SystemTf::cos, { 1U, [](double x, double) { return std::cos(x); } } },
        Entry { SystemTf::tan, { 1U, [](double x, double) { return std::tan(x); } } },
        Entry { SystemTf::asin, { 1U, [](double x, double) { return std::asin(x); } } },
        Entry { SystemTf::acos, { 1U, [](double x, double) { return std::acos(x); } } },
        Entry { SystemTf::atan, { 1U, [](double x, double) { return std::atan(x); } } },
        Entry { SystemTf::atan2, { 2U, [](double y, double x) { return std::atan2(y, x); } } },
        Entry { SystemTf::hypot, { 2U, [](double x, double y) { return std::hypot(x, y); } } },
        Entry { SystemTf::sinh, { 1U, [](double x, double) { return std::sinh(x); } } },
        Entry { SystemTf::cosh, { 1U, [](double x, double) { return std::cosh(x); } } },
        Entry { SystemTf::tanh, { 1U, [](double x, double) { return std::tanh(x); } } },
        Entry { SystemTf::asinh, { 1U, [](double x, double) { return std::asinh(x); } } },
        Entry { SystemTf::acosh, { 1U, [](double x, double) { return std::acosh(x); } } },
        Entry { SystemTf::atanh, { 1U, [](double x, double) { return std::atanh(x); } } },
    };
    const auto found = std::ranges::find(functions, routine, &Entry::first);
    return found == functions.end() ? std::nullopt
                                    : std::optional { found->second };
}

} // namespace fsim::support
