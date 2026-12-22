// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/support/system_tf.hpp"

#include <cstddef>
#include <optional>

namespace fsim::support {

/// A real function of IEEE 1800-2023 20.8.2: how many arguments it takes
/// (one ignores the second) and its value.
struct SystemVerilogRealMathFunction {
    std::size_t arguments { };
    double (*evaluate)(double, double) { };
};

/// The function `routine` names, for the constant evaluators (11.2.1); none
/// for any other system function.
[[nodiscard]] std::optional<SystemVerilogRealMathFunction>
systemverilog_real_math_function(SystemTf routine);

} // namespace fsim::support
