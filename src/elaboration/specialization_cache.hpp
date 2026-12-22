// SPDX-License-Identifier: Apache-2.0
//
// Elaboration's derived data for one SpecializedHirUnit, kept in the unit's
// client cache so it lives exactly as long as the specialization (copies
// share it; replace() detaches it).
#pragma once

#include "hierarchy_sv_constant_evaluator.hpp"
#include "hierarchy_sv_constant_program.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"

#include <array>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>

namespace fsim::elaboration {

/// Constant-evaluation results for one specialization. Specializations in
/// the same overlay class whose overlay determines them share one instance
/// (HierarchyBuilder::overlay_class).
struct SpecializationConstants {
    /// Held (semantic::detail::SharedCacheLock) for each lookup and each
    /// insert of this instance's own tables, never while computing a value:
    /// lowerers on several threads share the constants.
    std::mutex mutex;
    /// The same for the unit_* tables, which derived occurrence
    /// specializations share with this one.
    std::shared_ptr<std::mutex> unit_mutex { std::make_shared<std::mutex>() };
    /// evaluate_hir_systemverilog_constant results and errors.
    std::unordered_map<std::uint32_t,
        std::pair<std::optional<HirSystemVerilogConstant>, std::string>>
        expressions;
    /// Values of declarations outside any constant-function frame that
    /// depend on hierarchy identities, by declaration.
    std::unordered_map<std::uint32_t, HirSystemVerilogConstant> declarations;
    /// Values of unit-scope declarations that read no hierarchy identity,
    /// shared with derived occurrence specializations.
    std::shared_ptr<std::unordered_map<std::uint32_t, HirSystemVerilogConstant>>
        unit_declarations { std::make_shared<std::unordered_map<std::uint32_t,
            HirSystemVerilogConstant>>() };
    /// Values of expressions whose evaluation reads no hierarchy identity,
    /// shared with derived occurrence specializations like
    /// unit_declarations.
    std::shared_ptr<std::unordered_map<std::uint32_t, HirSystemVerilogConstant>>
        unit_expressions { std::make_shared<std::unordered_map<std::uint32_t,
            HirSystemVerilogConstant>>() };
    /// A constant function call's converted result and the work units its
    /// evaluation consumed.
    struct CallResult {
        HirSystemVerilogConstant value;
        std::uint64_t work { };
    };
    /// Results of constant function calls that read no hierarchy identity,
    /// by callable and converted argument values (call_memo_key); shared
    /// with derived occurrence specializations like unit_declarations.
    std::shared_ptr<std::unordered_map<std::string, CallResult>> unit_calls {
        std::make_shared<std::unordered_map<std::string, CallResult>>()
    };
    /// Compiled constant functions (hierarchy_sv_constant_program.hpp), by
    /// callable; null for a function that does not compile. A program folds
    /// no hierarchy identity, so it is shared like unit_calls.
    std::shared_ptr<std::unordered_map<std::uint32_t,
        std::shared_ptr<const sv_constant_program::Program>>>
        unit_programs { std::make_shared<std::unordered_map<std::uint32_t,
            std::shared_ptr<const sv_constant_program::Program>>>() };
    /// Resolved widths and signs of declaration and callable types, by type
    /// record.
    std::unordered_map<const void*,
        std::pair<std::optional<std::uint64_t>, bool>>
        record_type_shapes;
    /// Whether declaration types without unpacked dimensions are unpacked
    /// aggregates, by type record; with no dimension bounds to evaluate the
    /// answer reads no constant-function frame.
    std::unordered_map<const void*, bool> record_unpacked_aggregates;
    /// Parsed integer and logic literals and their errors, by expression
    /// record; index 1 holds parses as integer literals.
    std::array<std::unordered_map<const void*,
        std::pair<std::optional<HirSystemVerilogConstant>, std::string>>, 2>
        literals;
    /// HirConstantEvaluator::declaration_type results, by declaration.
    std::unordered_map<std::uint32_t,
        std::optional<semantic::sv::TypeReference>> declaration_types;
    /// Whether a named packed array base can hold packed structures, by
    /// name expression record.
    std::unordered_map<const void*, bool> structure_array_names;
    /// Self-determined widths of expressions (HirConstantEvaluator), by
    /// expression.
    std::unordered_map<std::uint32_t, std::optional<std::uint32_t>>
        expression_widths;
    /// Whether expressions are real-valued (HirConstantEvaluator), by
    /// expression.
    std::unordered_map<std::uint32_t, bool> real_valued;
    /// The facts HirConstantEvaluator::evaluate_binary reads from a binary
    /// expression's operator and declared operands.
    struct BinaryPlan {
        bool real_operator { };
        bool logical_operator { };
        bool arithmetic_context { };
        bool relational_context { };
        bool left_context { };
        bool contextual { };
        bool real_operand { };
        bool chandle_operand { };
        bool left_context_determined { };
        bool right_context_determined { };
        std::optional<std::uint32_t> left_width;
        std::optional<std::uint32_t> right_width;
    };
    /// By expression.
    std::unordered_map<std::uint32_t, BinaryPlan> binary_plans;
    /// Fixed one-dimensional unpacked array types through typedefs, by type
    /// record, with the scope they were resolved in.
    std::unordered_map<const void*, std::pair<semantic::ScopeId,
        std::optional<semantic::sv::TypeReference>>>
        unpacked_array_types;
    /// systemverilog_constant_name_declaration results, by expression record.
    std::unordered_map<const void*, std::optional<semantic::DeclarationId>>
        name_declarations;
};

/// Lowerer::hir_vhdl_unspecified_inference_failure results, by process and
/// by concurrent statement: a property of the specialized HIR alone, so
/// equal interface specializations share one (REPLAN R5 instance share).
struct VhdlUnspecifiedInferenceMemo {
    std::mutex mutex;
    std::unordered_map<std::uint32_t, std::optional<semantic::SourceSpanId>>
        processes;
    std::unordered_map<std::uint32_t, std::optional<semantic::SourceSpanId>>
        statements;
};

struct SpecializationCache {
    static constexpr std::uint32_t unassigned
        = std::numeric_limits<std::uint32_t>::max();

    std::shared_ptr<SpecializationConstants> constants {
        std::make_shared<SpecializationConstants>()
    };
    /// HierarchyBuilder::overlay_class.
    std::uint32_t overlay_class { unassigned };
    /// Whether the overlay alone determines the specialization (no
    /// replacement records): every specialization of its class is then the
    /// same, set with overlay_class.
    bool overlay_determined { };
    /// VHDL signal types and layouts by subtype indication
    /// (hierarchy_packages.cpp, CompiledVhdlSignalTypeMemo); equal
    /// interface specializations share one.
    std::shared_ptr<void> vhdl_signal_types;
    /// Shared by equal interface specializations, as vhdl_signal_types.
    std::shared_ptr<VhdlUnspecifiedInferenceMemo> vhdl_unspecified_inference;
};

[[nodiscard]] inline SpecializationCache& specialization_cache(
    const semantic::SpecializedHirUnit& specialization)
{
    auto& cache = specialization.client_cache();
    semantic::detail::SharedCacheLock lock {
        semantic::detail::shared_cache_creation_mutex()
    };
    if (!cache) {
        cache = std::make_shared<SpecializationCache>();
    }
    return *static_cast<SpecializationCache*>(cache.get());
}

[[nodiscard]] inline VhdlUnspecifiedInferenceMemo&
vhdl_unspecified_inference_memo(
    const semantic::SpecializedHirUnit& specialization)
{
    auto& cache = specialization_cache(specialization);
    semantic::detail::SharedCacheLock lock {
        semantic::detail::shared_cache_creation_mutex()
    };
    if (!cache.vhdl_unspecified_inference) {
        cache.vhdl_unspecified_inference
            = std::make_shared<VhdlUnspecifiedInferenceMemo>();
    }
    return *cache.vhdl_unspecified_inference;
}

/// `parent` with other hierarchy identities (with_hierarchy_identities). The
/// result keeps the parent's unit-scope declaration and expression values
/// and constant function results, which read no hierarchy identity.
[[nodiscard]] inline semantic::SpecializedHirUnit
derive_occurrence_specialization(
    const semantic::SpecializedHirUnit& parent,
    const std::span<const semantic::SpecializedHirNamedIdentity> identities)
{
    auto derived = parent.with_hierarchy_identities(identities);
    auto& derived_constants = *specialization_cache(derived).constants;
    const auto& parent_constants = *specialization_cache(parent).constants;
    derived_constants.unit_mutex = parent_constants.unit_mutex;
    derived_constants.unit_declarations = parent_constants.unit_declarations;
    derived_constants.unit_expressions = parent_constants.unit_expressions;
    derived_constants.unit_calls = parent_constants.unit_calls;
    derived_constants.unit_programs = parent_constants.unit_programs;
    return derived;
}

} // namespace fsim::elaboration
