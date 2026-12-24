// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/design.hpp"
#include "fsim/frontend/diagnostic.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fsim::frontend {

struct SystemVerilogCoverageSampleValue {
    SystemVerilogCoverageSampleValue() = default;
    SystemVerilogCoverageSampleValue(
        const std::int64_t input_value,
        const std::uint64_t input_unknown_mask,
        const std::uint32_t input_width,
        std::string input_value_bits = { },
        std::string input_unknown_bits = { },
        const bool input_signed = false)
        : value(input_value)
        , unknown_mask(input_unknown_mask)
        , width(input_width)
        , value_bits(std::move(input_value_bits))
        , unknown_bits(std::move(input_unknown_bits))
        , signed_value(input_signed)
    {
    }

    std::int64_t value { };
    std::uint64_t unknown_mask { };
    std::uint32_t width { 64U };
    // Canonical MSB-first value/unknown planes for arbitrary-width samples.
    // Empty planes preserve the scalar compatibility projection above.
    std::string value_bits;
    std::string unknown_bits;
    bool signed_value { };
    SystemVerilogScalarKind scalar_kind { SystemVerilogScalarKind::None };
    std::uint64_t scalar_bits { };
    // The named values of the coverpoint's enumeration type, each at the
    // type's width (empty: not an enumeration). Automatic bins are then
    // one per named value (IEEE 1800-2023 19.5.3). Not owned: the sampler
    // reads it only during the sample.
    std::span<const std::uint64_t> enum_values;

    [[nodiscard]] bool is_real() const noexcept
    {
        return scalar_kind == SystemVerilogScalarKind::ShortReal
            || scalar_kind == SystemVerilogScalarKind::Real
            || scalar_kind == SystemVerilogScalarKind::Realtime;
    }
    [[nodiscard]] std::optional<double> real_value() const noexcept;
};

struct SystemVerilogCoverageSampleResult {
    std::vector<std::string> hit_bin_identities;
    std::optional<std::string> selected_bin_identity;
    // This sample made the coverpoint's automatic bins (its first sample).
    bool automatic_bins_created { };
    bool ignored { };
    bool illegal { };
    bool threshold_reached { };
    bool hit_count_overflow { };
};

// One sampled value of a coverpoint. The values of the `iff` guards of a
// coverpoint or cross (IEEE 1800-2023 19.5, 19.6), in the order of
// systemverilog_coverage_guards: true when the guard's value is (12.4). A
// cross has an input only for its guards.
struct SystemVerilogCovergroupSampleInput {
    std::size_t coverage_declaration_index { };
    SystemVerilogCoverageSampleValue value;
    std::vector<bool> guards { };
};

struct SystemVerilogCovergroupSampledCoverpoint {
    std::size_t coverage_declaration_index { };
    SystemVerilogCoverageSampleResult result;
};

struct SystemVerilogCovergroupSampleResult {
    std::vector<SystemVerilogCovergroupSampledCoverpoint> coverpoints;
    std::vector<std::string> hit_cross_bin_identities;
    std::vector<std::string> excluded_cross_bin_identities;
};

// The distinct `iff` guards of a coverpoint or cross: its own first, then its
// bins' in declaration order. Bins of one bin array share a guard, and so do
// guards written alike: they are expressions of one scope. The parser, the
// sample call and the sampler number a guard by this order.
[[nodiscard]] std::vector<const std::vector<Token>*>
systemverilog_coverage_guards(const SystemVerilogCoverageDeclaration& item);

// Evaluates a retained covergroup `with` expression against one candidate
// value. The same evaluator is used while distributing bin arrays and while
// sampling non-array bins.
[[nodiscard]] bool systemverilog_coverage_with_allows(
    std::span<const Token> tokens,
    const SystemVerilogCoverageSampleValue& value);

[[nodiscard]] SystemVerilogCoverageSampleResult
sample_systemverilog_coverpoint(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    std::size_t coverage_declaration_index,
    const SystemVerilogCoverageSampleValue& value,
    std::vector<Diagnostic>& diagnostics,
    const std::vector<bool>& guards = { });

[[nodiscard]] SystemVerilogCoverageSampleResult
sample_systemverilog_coverpoint(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    std::size_t coverage_declaration_index,
    std::int64_t value,
    std::vector<Diagnostic>& diagnostics,
    const std::vector<bool>& guards = { });

[[nodiscard]] SystemVerilogCovergroupSampleResult
sample_systemverilog_covergroup(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    std::span<const SystemVerilogCovergroupSampleInput> inputs,
    std::vector<Diagnostic>& diagnostics);

} // namespace fsim::frontend
