// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "application_internal.hpp"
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
#include <deque>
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
        std::uint64_t object,
        runtime::PackedLogic4& value, std::string& text);
    /// The percentage a coverage method or $get_coverage gives (19.8, 19.9),
    /// as a real.
    [[nodiscard]] runtime::PackedLogic4 query(
        const runtime::simir::CoverageQuery& query, std::uint64_t object);
    /// start() and stop() of an instance (19.8); false when there is none.
    /// An empty identity: the object `object` is the handle of.
    [[nodiscard]] bool control(
        const std::string& identity, std::uint64_t object, bool start);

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
    // Adds a covergroup type of the run state to `declarations_`.
    void keep_declaration(
        const runtime::SystemVerilogCoverageDeclarationReference& reference);
    // The position of the type a `new`, a type option or a type query names,
    // made when it is the first use of the covergroup in its class
    // specialization.
    [[nodiscard]] std::size_t type_of(const std::string& covergroup,
        const std::string& class_specialization);
    // Adds an instance of the run state to `instances_`.
    void keep_instance(const semantic::sv::CovergroupInstance& instance);
    // `new` of a class's covergroup (19.4): the object's handle, which is its
    // position in `state_.instances` plus one.
    [[nodiscard]] std::uint64_t create(
        const runtime::simir::CoverageQuery& query);
    // The position of the object with this handle; an error for null.
    [[nodiscard]] std::size_t object_index(std::uint64_t handle);
    [[nodiscard]] std::size_t instance_index(std::string_view identity);
    // The covergroup of the declaration at `index`, which has the coverage
    // item `item` (0 for the covergroup itself).
    [[nodiscard]] const frontend::SystemVerilogCovergroupDeclaration&
    declaration_with_item(std::size_t index, std::uint32_t item) const;

    runtime::SystemVerilogCoverageState& state_;
    const semantic::sv::Hir& hir_;
    const semantic::Model& semantics_;
    // The definitions and, in the order of `state_.instances`, what sampling
    // does not change of each instance.
    std::vector<frontend::SystemVerilogCovergroupDeclaration> declarations_;
    std::vector<frontend::SystemVerilogCovergroupInstance> instances_;
    // The position in `declarations_` of each instance's type.
    std::vector<std::size_t> instance_types_;
    // What the operations name: a type, and an instance the design declares (a
    // class's objects have handles). The names are those of `names_`, which
    // stay in place as types are added.
    std::unordered_map<std::string_view, std::size_t> declaration_indices_;
    std::unordered_map<std::string_view, std::size_t> instance_indices_;
    std::deque<std::string> names_;
    SystemVerilogCoverageHirInventory inventory_;
    SystemVerilogCovergroupObjectTemplates templates_;
    std::vector<frontend::Diagnostic> diagnostics_;
    bool prepared_ { };
    bool reports_stale_ { };
};

} // namespace fsim::app::application_detail
