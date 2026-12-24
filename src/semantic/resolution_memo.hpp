// SPDX-License-Identifier: Apache-2.0
//
// Resolutions and constant values of one SpecializedHirUnit that read only
// the compiled design and the unit's overlay. The unit owns them
// (SpecializedHirUnit::resolution_memo): copies share them, and replace()
// and select_generate() detach them. The iterations of one generate body
// also share a family memo (SpecializedHirUnit::iteration_family_memo) for
// the resolutions their generate parameters' values cannot change.
#pragma once

#include "fsim/semantic/compiled_design_resolver.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::semantic::detail {

struct ResolutionMemo {
    /// Held (SharedCacheLock) for each lookup and each insert, never while
    /// computing a value: lowerers on several threads share the memo.
    mutable std::mutex mutex;

    /// The family memos of the generate iterations derived from this unit
    /// (SpecializedHirUnit::with_hierarchy_identities), by the names of
    /// their generate parameters.
    std::map<std::vector<std::string>, std::shared_ptr<ResolutionMemo>>
        iteration_families;

    /// In a family memo: by use scope, the spellings through which a
    /// resolution there can see which iteration it is in.
    std::unordered_map<std::uint32_t, std::vector<std::string>>
        iteration_variant_names;
    /// In a family memo: by the scope of each iterative generate body of
    /// the unit, the names of the declarations nested in it whose value or
    /// subtype can differ between iterations (a process's constant
    /// initialized from the generate parameter; iteration_variant_names).
    std::optional<std::unordered_map<std::uint32_t, std::vector<std::string>>>
        iterative_body_names;

    struct EffectiveSubtype {
        ScopeId scope;
        vhdl::SubtypeIndication input;
        std::optional<vhdl::SubtypeIndication> result;
    };

    /// Subtypes kept in all.
    static constexpr std::size_t maximum_effective_subtypes { 65536U };

    /// CompiledDesignResolver::effective_vhdl_subtype results outside any
    /// binding frame, by a hash of the use scope and type mark.
    std::unordered_map<std::size_t, std::vector<EffectiveSubtype>>
        effective_subtypes;
    std::size_t effective_subtype_count { };

    /// The dependent member selections (sv_dependent_select, IEEE
    /// 1800-2023 8.25) this unit bound (SpecializedHirUnit::
    /// find_expression), by expression: the bound record, or null when the
    /// selection binds nothing here. A record stays put while the memo
    /// lives.
    std::unordered_map<std::uint32_t, std::unique_ptr<const sv::Expression>>
        dependent_selects;
    /// The dependent method call statements (task_marker
    /// sv_dependent_method) this unit bound (SpecializedHirUnit::
    /// find_statement), by statement, as dependent_selects keeps them.
    std::unordered_map<std::uint32_t, std::unique_ptr<const sv::Statement>>
        dependent_tasks;

    /// Values of expressions evaluated without bindings
    /// (SpecializedHirUnit::evaluate_integral_expression), by expression;
    /// empty for an expression found not to be constant.
    std::unordered_map<std::uint32_t, std::optional<std::int64_t>>
        integral_values;

    /// SpecializedHirUnit::vhdl_constant_descending, by declaration and
    /// element level.
    std::map<std::pair<std::uint32_t, std::size_t>, bool>
        vhdl_constant_directions;

    /// What the identity of one of the unit's generic actuals reads as: an
    /// integral value and a SystemVerilog string, each when it is one. An
    /// identity can hold a whole composite value (a VITAL delay array is
    /// tens of kilobytes), and every constant evaluation consults the
    /// actuals, so it is read once per unit. `source` is the actual record
    /// read, so an entry is never taken for another unit's actual.
    struct ParsedActual {
        const void* source { };
        std::optional<std::int64_t> value;
        std::optional<std::string> string;
    };
    /// By formal declaration.
    std::unordered_map<std::uint32_t, ParsedActual> parsed_actuals;

    /// The kinds of declaration constant evaluation resolves an
    /// expression's name to.
    enum class NamedDeclaration : std::uint8_t {
        evaluable_value,
        value_object,
        typed_value,
        attribute_prefix,
        alias,
        function,
        type,
    };
    [[nodiscard]] static std::uint64_t named_key(
        const NamedDeclaration kind, const ExpressionId expression) noexcept
    {
        return (static_cast<std::uint64_t>(kind) << 32U)
            | expression.value();
    }
    /// The declarations named by expressions in constant evaluation, by
    /// kind and expression.
    std::unordered_map<std::uint64_t, std::optional<DeclarationId>>
        named_declarations;

    /// The actual a VHDL block statement's generic map associates with one
    /// of the block's formal generics (IEEE 1076-2008 11.2, 6.5.6.2, 6.5.7.2).
    struct VhdlBlockGenericActual {
        /// The actual expression, written in the enclosing region of the
        /// same unit; none when the map leaves the formal unassociated or
        /// associates `open` (its default then applies).
        std::optional<ExpressionId> expression;
        /// The formal is associated in parts (individual association), or
        /// by a formal part analysis did not decide: no whole actual.
        bool individual { };
    };
    using VhdlBlockGenericActuals
        = std::unordered_map<std::uint32_t, VhdlBlockGenericActual>;
    /// Every formal generic of a block statement of the unit, by
    /// declaration; built once (vhdl_block_generic_actuals).
    std::shared_ptr<const VhdlBlockGenericActuals> vhdl_block_generic_actuals;
};

/// The spellings through which a resolution at `use_scope` in a generate
/// iteration of `family` can see which iteration it is in: every generate
/// parameter, every declaration of the iterative generate bodies around
/// `use_scope`, and the declarations nested deeper in them (in a process,
/// subprogram or block) whose value or subtype can differ between
/// iterations: an object whose subtype or initial value reads such a name,
/// and every subprogram, type, subtype and alias (IEEE 1076-2008 11.8,
/// 14.5.3). A declaration outside those
/// bodies cannot name one inside them, and names resolve by spelling, so a
/// resolution none of whose identifiers is spelled like these reads the same
/// in every iteration.
[[nodiscard]] const std::vector<std::string>& iteration_variant_names(
    const SpecializedHirUnit& unit, ScopeId use_scope,
    ResolutionMemo& family);

/// Whether an identifier token of `text` is spelled like one of `names`
/// (ignoring case), or the text holds one of their operator designators;
/// an extended identifier always is. `names` is in lower case and sorted
/// (operator designators, which start below 'A', come first), as
/// iteration_variant_names returns it.
[[nodiscard]] bool spelling_iteration_variant(
    std::string_view text, std::span<const std::string> names);

/// Whether no identifier of a VHDL expression tree is spelled like one of
/// `names` (iteration_variant_names).
[[nodiscard]] bool vhdl_expression_iteration_independent(
    const SpecializedHirUnit& unit, ExpressionId expression,
    std::span<const std::string> names, std::size_t depth = 0U);

} // namespace fsim::semantic::detail
