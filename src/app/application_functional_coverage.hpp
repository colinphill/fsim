// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/frontend/coverage_execution.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/systemverilog_coverage_state.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fsim::app::application_detail {

/// The functional coverage of a running simulation (IEEE 1800-2023 19): the
/// samples, option accesses and coverage queries of its covergroup
/// instances. `state` is the only record of what they change: a sample or a
/// calculation takes an instance's part of it and gives it back.
class FunctionalCoverage {
public:
    FunctionalCoverage(runtime::SystemVerilogCoverageState& state,
        const semantic::sv::Hir& hir, const semantic::Model& semantics)
        : state_ { state }
        , hir_ { hir }
        , semantics_ { semantics }
    {
    }

    void sample(std::string_view identity,
        std::span<const runtime::PackedLogic4> actuals,
        std::span<const std::uint8_t> signed_actuals,
        std::span<const frontend::SystemVerilogScalarKind> scalar_kinds,
        std::span<const std::vector<std::uint64_t>> enum_values,
        runtime::simir::CoverageSampleTrigger trigger,
        runtime::SimulationTick, std::uint64_t);
    /// A read or procedural assignment of an instance option (19.7) or a type
    /// option (19.7.1).
    void access_option(const runtime::simir::CoverageOption& operation,
        runtime::PackedLogic4& value, std::string& text);
    /// The percentage a coverage method or $get_coverage gives (19.8, 19.9),
    /// as a real.
    [[nodiscard]] runtime::PackedLogic4 query(
        const runtime::simir::CoverageQuery& query);
    /// start() and stop() of an instance (19.8); false when there is none.
    [[nodiscard]] bool control(const std::string& identity, bool start);

    /// `state` was replaced or merged into.
    void state_replaced() { prepared_ = false; }
    /// Makes the reports in `state` those of the samples taken.
    void refresh_reports();

    // Which mode the engine samples in, and the state a saved run keeps.
    frontend::SystemVerilogCoverageExecutionMode mode {
        frontend::SystemVerilogCoverageExecutionMode::Interpreter
    };
    frontend::SystemVerilogCoverageExecutionState execution;
    // The positions of the instances stop() left without samples.
    std::unordered_set<std::size_t> stopped;

private:
    // The run state of instances [first, last), held by their entries in
    // `instances_` for its lifetime.
    class Loan;

    void prepare();
    [[nodiscard]] std::size_t instance_index(std::string_view identity);
    [[nodiscard]] std::size_t declaration_index(
        const std::string& identity, std::uint32_t item) const;

    runtime::SystemVerilogCoverageState& state_;
    const semantic::sv::Hir& hir_;
    const semantic::Model& semantics_;
    // The definitions and, in the order of `state_.instances`, what sampling
    // does not change of each instance.
    std::vector<frontend::SystemVerilogCovergroupDeclaration> declarations_;
    std::vector<frontend::SystemVerilogCovergroupInstance> instances_;
    std::unordered_map<std::string_view, std::size_t> declaration_indices_;
    std::unordered_map<std::string_view, std::size_t> instance_indices_;
    std::vector<frontend::Diagnostic> diagnostics_;
    bool prepared_ { };
    bool reports_stale_ { };
};

} // namespace fsim::app::application_detail
