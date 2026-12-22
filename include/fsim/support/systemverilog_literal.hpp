// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <string_view>

namespace fsim::support {

/// Whether `text` is a based literal written signed: an `s` after the
/// apostrophe (`8'shf0`; IEEE 1800-2023 5.7.1).
[[nodiscard]] constexpr bool systemverilog_based_literal_signed(
    const std::string_view text) noexcept
{
    const auto quote = text.find('\'');
    return quote != std::string_view::npos && quote + 1U < text.size()
        && (text[quote + 1U] == 's' || text[quote + 1U] == 'S');
}

} // namespace fsim::support
