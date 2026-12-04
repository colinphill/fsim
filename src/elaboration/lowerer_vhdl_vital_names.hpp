// SPDX-License-Identifier: Apache-2.0
#pragma once


#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

// Name helpers shared by the VITAL (IEEE 1076.4) lowerers.
namespace fsim::elaboration::vital_detail {

// The value of VITAL_Primitives' VitalDefaultResultMap ('U', 'X', '0', '1')
// or, with `z`, VitalDefaultResultZMap ('U', 'X', '0', '1', 'Z') (IEEE
// 1076.4-2000 13.3), leftmost element first: STD_ULOGIC values, not a name.
inline constexpr std::array<char, 5U> vital_default_result_map_values {
    'U', 'X', '0', '1', 'Z'
};
[[nodiscard]] constexpr std::string_view vital_default_result_map(
    const bool z) noexcept
{
    return { vital_default_result_map_values.data(), z ? 5U : 4U };
}

// The last '.'-separated part of a VITAL subprogram or type name.
[[nodiscard]] constexpr std::string_view vital_simple_name(
    const std::string_view name) noexcept
{
    const auto separator = name.find_last_of('.');
    return name.substr(
        separator == std::string_view::npos ? 0U : separator + 1U);
}

// Whether a native type entry is a standard-logic type that a VITAL signal
// may have: IEEE.STD_LOGIC_1164's STD_ULOGIC and STD_LOGIC and their vectors,
// which the subtypes of IEEE 1076.4-2000 9.1 (X01, X01Z, UX01, UX01Z) and
// every user subtype of them reach through their subtype chain. A signal of
// such a type that a SystemVerilog net or variable carries is stored in the
// four-state domain; its VHDL type, not the storage of the other language,
// decides whether VITAL may use it (IEEE 1800-2023 23.11 and IEEE 1076-2019
// 6.5.6.3 give the port mapping).
[[nodiscard]] inline bool vital_standard_logic_type(
    const semantic::VhdlNativeIntrinsic* const entry) noexcept
{
    using Name = semantic::VhdlNativeName;
    return entry != nullptr
        && entry->package_id
            == semantic::VhdlNativePackage::ieee_std_logic_1164
        && (entry->name == Name::std_logic || entry->name == Name::std_ulogic
            || entry->name == Name::std_logic_vector
            || entry->name == Name::std_ulogic_vector);
}

// The static values of the VITAL enumeration types, decoded from the
// position a static expression of the type has (its value, IEEE 1076-2008
// 5.2.2.1, 9.4), never from how the actual is spelled: a constant
// (`constant L : VitalTableSymbolType := '0'`) and a literal decode alike.

// VitalTableSymbolType's literals in declaration order (IEEE 1076.4-2000
// VITAL_Timing; src/vhdl/vital/*/vital_timing.vhdl). VitalEdgeSymbolType
// ('/' to '*'), VitalStateSymbolType ('/' to 'S') and VitalTruthSymbolType
// ('X' to 'Z') are its subtypes, so their values have these positions too.
inline constexpr std::string_view vital_table_symbols {
    "/\\PNrfpnRF^vEAD*X01-BZS"
};
[[nodiscard]] constexpr std::optional<char> vital_table_symbol(
    const std::optional<std::int64_t> position) noexcept
{
    if (!position || *position < 0
        || *position >= static_cast<std::int64_t>(vital_table_symbols.size())) {
        return std::nullopt;
    }
    return vital_table_symbols[static_cast<std::size_t>(*position)];
}

// The assertion severity of a STD.STANDARD.SEVERITY_LEVEL value: NOTE,
// WARNING, ERROR, FAILURE in declaration order (16.3).
[[nodiscard]] constexpr std::optional<runtime::simir::AssertionSeverity>
vital_severity(const std::optional<std::int64_t> position) noexcept
{
    using runtime::simir::AssertionSeverity;
    if (!position) {
        return std::nullopt;
    }
    switch (*position) {
    case 0: return AssertionSeverity::note;
    case 1: return AssertionSeverity::warning;
    case 2: return AssertionSeverity::error;
    case 3: return AssertionSeverity::failure;
    default: return std::nullopt;
    }
}

} // namespace fsim::elaboration::vital_detail
