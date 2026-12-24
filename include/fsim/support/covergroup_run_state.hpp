// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/support/systemverilog_builtin_type.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fsim::support {

// What sampling a covergroup instance changes (IEEE 1800-2023 19.5 to 19.8).
// The compiled design's instance, the running design's and the sampler's hold
// these same records.

struct CoverageBinHit {
    std::uint64_t coverage_declaration_index { };
    std::uint64_t bin_declaration_index { };
    std::string identity;
    std::optional<std::int64_t> automatic_value;
    std::string automatic_value_bits;
    std::string automatic_unknown_bits;
    std::uint32_t automatic_width { 64U };
    bool automatic_signed { };
    std::uint64_t hit_count { };
    std::uint64_t at_least { 1U };
    bool covered { };
};

struct CoverageTransitionProgress {
    std::uint64_t coverage_declaration_index { };
    std::uint64_t bin_declaration_index { };
    std::uint64_t sequence_index { };
    std::uint64_t step_index { };
    std::uint32_t repetition_count { };
    std::uint32_t samples_since_step { };
};

struct CoveragePreviousSample {
    std::uint64_t coverage_declaration_index { };
    std::int64_t value { };
    std::uint64_t unknown_mask { };
    std::uint32_t width { 64U };
    std::string value_bits;
    std::string unknown_bits;
    bool signed_value { };
};

struct CoverageCrossBinState {
    std::uint64_t coverage_declaration_index { };
    std::optional<std::uint64_t> bin_declaration_index;
    std::string identity;
    std::vector<std::string> operand_bin_identities;
    std::uint64_t hit_count { };
    std::uint64_t exclusion_count { };
    std::uint32_t weight { 1U };
    std::uint32_t goal { 100U };
    std::uint64_t at_least { 1U };
    bool covered { };
    bool excluded { };
};

struct CoverageIllegalBinReport {
    std::string bin_identity;
    std::int64_t sampled_value { };
    std::uint64_t sampled_unknown_mask { };
    std::uint32_t sampled_width { 64U };
    std::string sampled_value_bits;
    std::string sampled_unknown_bits;
    bool sampled_signed { };
    SystemVerilogScalarKind sampled_scalar_kind { SystemVerilogScalarKind::None };
    std::uint64_t sampled_scalar_bits { };
};

// Applies `operation` to each part of two instances' run states, whichever of
// the instance records they are.
template <typename Left, typename Right, typename Operation>
void for_each_covergroup_run_state(
    Left& left, Right& right, const Operation& operation)
{
    operation(left.bin_hits, right.bin_hits);
    operation(left.transition_progress, right.transition_progress);
    operation(left.previous_samples, right.previous_samples);
    operation(left.cross_bin_state, right.cross_bin_state);
    operation(left.illegal_bin_reports, right.illegal_bin_reports);
    operation(left.cross_inventory_initialized, right.cross_inventory_initialized);
}

template <typename Destination, typename Source>
void copy_covergroup_run_state(Destination& destination, const Source& source)
{
    for_each_covergroup_run_state(destination, source,
        [](auto& output, const auto& input) { output = input; });
}

} // namespace fsim::support
