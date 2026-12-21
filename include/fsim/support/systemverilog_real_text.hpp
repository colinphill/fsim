// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstdio>
#include <string>

namespace fsim::support {

/// The text of a SystemVerilog real value: the shortest decimal form that reads
/// back as the same IEEE 754 binary64 value (17 significant digits), with a
/// point or an exponent so it is a real literal (IEEE 1800-2023 5.7.2), as a
/// specialization's value actual names itself (20.6.1). `inf` and `nan` keep
/// their spelling.
[[nodiscard]] inline std::string systemverilog_real_text(const double value)
{
    char digits[40];
    std::snprintf(digits, sizeof digits, "%.17g", value);
    std::string text { digits };
    if (text.find_first_of(".eEn") == std::string::npos) {
        text += ".0";
    }
    return text;
}

} // namespace fsim::support
