// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/design.hpp"
#include "fsim/frontend/diagnostic.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fsim::frontend {

// Materialize the finite cross-bin denominator before the first sample. The
// operation is idempotent and publishes no partial state on resource failure.
[[nodiscard]] bool initialize_systemverilog_cross_inventory(
    SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    std::vector<Diagnostic>& diagnostics);

// The bins a cross without explicit cross bins has (19.6): the product of
// its operands' regular bin counts; none when an operand has bins the
// inventory does not cross (transition, default, array bins).
[[nodiscard]] std::optional<std::uint64_t> systemverilog_cross_tuple_count(
    const SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const SystemVerilogCoverageDeclaration& cross);

// Whether the bin `bin_identity` of `coverpoint` (an explicit bin, or an
// automatic bin of `instance`) has a value in the value list of a
// `binsof(...) intersect` (19.6.1.1); none when no bin has that identity.
[[nodiscard]] std::optional<bool> systemverilog_coverage_bin_intersects(
    const SystemVerilogCovergroupInstance& instance,
    const SystemVerilogCovergroupDeclaration& declaration,
    const SystemVerilogCoverageDeclaration& coverpoint,
    std::string_view bin_identity,
    std::span<const Token> tokens);

} // namespace fsim::frontend
