// SPDX-License-Identifier: Apache-2.0
#include "application_systemverilog_hir_internal.hpp"
#include "../elaboration/hir_output_conversion.hpp"
#include "fsim/semantic/systemverilog_type_state.hpp"
#include "application_internal.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/systemverilog_literal.hpp"

#include <algorithm>
#include <concepts>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>
#include <cstddef>
#include <iterator>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

namespace fsim::app::application_detail {
namespace {

    namespace sv = semantic::sv;

    struct TransparentStringHash {
        using is_transparent = void;

        [[nodiscard]] std::size_t operator()(
            const std::string_view value) const noexcept
        {
            return std::hash<std::string_view> { }(value);
        }
    };

    class SystemVerilogExecutableBuilder final {
    public:
        SystemVerilogExecutableBuilder(
            semantic::Model& model,
            sv::Hir& hir,
            systemverilog_hir_detail::SystemVerilogHirBuilder& type_builder)
            : model_(model)
            , hir_(hir)
            , type_builder_(type_builder)
        {
        }

        void add_design(const frontend::ParsedDesign& parsed)
        {
            for (std::size_t index = 0; index < parsed.units.size(); ++index) {
                const auto& input = parsed.units[index];
                if (input.language == frontend::Language::Vhdl2008) {
                    continue;
                }
                const auto unit_id = semantic::UnitId::from_index(
                    static_cast<std::uint32_t>(index));
                // BD2 E1 R2: the first HIR unit with the id, indexed.
                const auto position = symbols_.hir_unit_position(unit_id);
                if (position
                    == systemverilog_hir_detail::SystemVerilogModelSymbols::npos) {
                    throw std::logic_error { "missing SystemVerilog HIR unit" };
                }
                fill_unit(input, hir_.mutable_units()[position]);
            }
            fill_classes(parsed.systemverilog_classes, std::nullopt);
            resolve_expression_names();
        }

    private:
        using ExpressionCandidateIndex
            = std::unordered_map<std::uint64_t, std::vector<std::size_t>>;

        static constexpr std::size_t expression_candidate_index_threshold { 64U };

        [[nodiscard]] static std::uint64_t expression_candidate_key(
            const semantic::ScopeId scope,
            const semantic::SourceSpanId source) noexcept
        {
            return (static_cast<std::uint64_t>(scope.value()) << 32U)
                | static_cast<std::uint64_t>(source.value());
        }

        template<typename CandidateRange>
        void index_expression_candidates(
            std::optional<ExpressionCandidateIndex>& index,
            const CandidateRange& candidates) const
        {
            if (index || candidates.size() < expression_candidate_index_threshold) {
                return;
            }

            ExpressionCandidateIndex ordered_index;
            ordered_index.reserve(candidates.size());
            for (std::size_t candidate_index = 0;
                candidate_index < candidates.size(); ++candidate_index) {
                const auto& candidate = candidates[candidate_index];
                ordered_index[expression_candidate_key(
                    candidate.scope, candidate.source)]
                    .push_back(candidate_index);
            }
            index.emplace(std::move(ordered_index));
        }

        [[nodiscard]] semantic::SourceSpanId source(
            const frontend::SourceSpan& span)
        {
            return intern_semantic_span(model_, span);
        }

        [[nodiscard]] semantic::OriginId origin(
            const semantic::SourceSpanId span,
            const semantic::OriginId parent,
            const std::string_view detail)
        {
            return model_.add_origin(
                semantic::OriginKind::parsed, span, parent, std::string { detail });
        }

        [[nodiscard]] std::optional<semantic::ScopeId> parent_scope(
            const semantic::ScopeId scope) const noexcept
        {
            return model_.scopes()[scope.value()].parent;
        }

        [[nodiscard]] semantic::UnitId scope_unit(
            const semantic::ScopeId scope) const noexcept
        {
            return model_.scopes()[scope.value()].unit;
        }

        [[nodiscard]] bool append_imported_name_candidates(
            sv::Name& result,
            const semantic::ScopeId scope,
            const std::uint64_t source_order) const
        {
            const auto owner_position
                = symbols_.hir_unit_position(scope_unit(scope));
            if (owner_position
                == systemverilog_hir_detail::SystemVerilogModelSymbols::npos) {
                return false;
            }
            const auto owner = hir_.units().begin()
                + static_cast<std::ptrdiff_t>(owner_position);
            const auto append_declarations
                = [&](const support::SymbolId package_name,
                      const support::SymbolId declaration_name) {
                // BD2 E1 R2: the packages named like `package_name`, in
                // table order, then the old library filter.
                for (const auto package_position :
                    symbols_.hir_packages_named(package_name)) {
                    const auto& package = hir_.units()[package_position];
                    if (package.kind != sv::UnitKind::package
                        || package.library != owner->library
                        || unit_symbol(package) != package_name) {
                        continue;
                    }
                    for (const auto declaration_id : package.declarations) {
                        const auto* declaration
                            = hir_.find_declaration(declaration_id);
                        if (declaration == nullptr
                            || declaration->symbol != declaration_name
                            || std::ranges::find(
                                   result.overloads, declaration_id)
                                != result.overloads.end()) {
                            continue;
                        }
                        result.overloads.push_back(declaration_id);
                    }
                }
            };

            // `p::x` (26.3): the parts of the written name, from the
            // parser's identifiers.
            if (result.components.size() > 1U) {
                support::ScopedName qualifier;
                for (std::size_t position { };
                     position + 1U < result.components.size(); ++position) {
                    qualifier.components.push_back(
                        result.components[position].spelling);
                }
                append_declarations(
                    support::systemverilog_symbol(support::spelled(qualifier)),
                    result.components.back().symbol);
                return true;
            }

            const auto visible_at_use = [&](const sv::Import& import) {
                return source_order == 0U || import.source_order == 0U
                    || import.source_order < source_order;
            };
            const auto imports_at_this_scope = [&](const auto& imports) {
                bool explicit_import { };
                for (const auto& import : imports) {
                    if (!visible_at_use(import)) {
                        continue;
                    }
                    if (import.wildcard || !import.member
                        || import.member->symbol != result.symbol) {
                        continue;
                    }
                    explicit_import = true;
                    append_declarations(
                        import.package.symbol, result.symbol);
                }
                if (explicit_import) {
                    return true;
                }
                const auto before = result.overloads.size();
                for (const auto& import : imports) {
                    if (visible_at_use(import) && import.wildcard) {
                        append_declarations(
                            import.package.symbol, result.symbol);
                    }
                }
                return result.overloads.size() != before;
            };

            const auto block = block_imports_.find(scope);
            if (block != block_imports_.end()
                && imports_at_this_scope(block->second)) {
                return true;
            }
            if (owner->scope == scope
                && imports_at_this_scope(owner->imports)) {
                return true;
            }
            return false;
        }

        [[nodiscard]] bool genvar_scope(
            const semantic::ScopeId scope, const support::SymbolId symbol)
        {
            if (!genvar_scopes_) {
                genvar_scopes_.emplace();
                const auto collect = [&](const auto& self,
                    const std::vector<sv::GenerateRegion>& regions) -> void {
                    for (const auto& region : regions) {
                        if (region.kind == sv::GenerateKind::iterative
                            && !region.iterator.empty()) {
                            const auto iterator
                                = support::systemverilog_symbol(region.iterator);
                            genvar_scopes_->insert_or_assign(
                                region.scope, iterator);
                            // A process of the block has its own scope
                            // outside the block's scope chain.
                            for (const auto process : region.processes) {
                                const auto* found = hir_.find_process(process);
                                if (found != nullptr) {
                                    genvar_scopes_->insert_or_assign(
                                        found->scope, iterator);
                                }
                            }
                        }
                        self(self, region.nested);
                    }
                };
                for (const auto& unit : hir_.units()) {
                    collect(collect, unit.generates);
                }
            }
            const auto found = genvar_scopes_->find(scope);
            return found != genvar_scopes_->end() && found->second == symbol;
        }

        // `blk.v` names `v` of the enclosing named block `blk`, found by
        // searching upward from the use (IEEE 1800-2017 23.8, 23.9). Only a
        // block that encloses the use is bound here, so an automatic has one
        // activation; a name whose head is a declaration is a member select.
        [[nodiscard]] std::optional<std::vector<semantic::DeclarationId>>
        enclosing_block_member(
            const std::string_view spelling,
            const semantic::ScopeId scope,
            const bool scoped)
        {
            // A name written with `::` (its identifiers) is no block path.
            if (scoped || spelling.find('.') == std::string_view::npos
                || spelling.find_first_of("[(") != std::string_view::npos) {
                return std::nullopt;
            }
            std::vector<std::string_view> parts;
            for (std::size_t begin { };;) {
                const auto dot = spelling.find('.', begin);
                parts.push_back(spelling.substr(begin, dot - begin));
                if (dot == std::string_view::npos) {
                    break;
                }
                begin = dot + 1U;
            }
            if (std::ranges::any_of(parts, &std::string_view::empty)) {
                return std::nullopt;
            }
            // The written name's parts, interned once (IEEE 1800-2023 5.6).
            std::vector<support::SymbolId> symbols;
            symbols.reserve(parts.size());
            for (const auto part : parts) {
                symbols.push_back(support::systemverilog_symbol(part));
            }
            std::vector<semantic::ScopeId> ancestors;
            for (auto visible = std::optional { scope }; visible;
                 visible = parent_scope(*visible)) {
                ancestors.push_back(*visible);
            }
            std::size_t head = ancestors.size();
            for (std::size_t index { }; index < ancestors.size(); ++index) {
                if (!scope_symbols_.named(ancestors[index], symbols.front())
                         .empty()) {
                    return std::nullopt;
                }
                // A design unit's own name is left to hierarchical
                // references.
                if (scope_symbol(ancestors[index]) == symbols.front()) {
                    if (!parent_scope(ancestors[index])) {
                        return std::nullopt;
                    }
                    head = index;
                    break;
                }
            }
            if (head == ancestors.size()) {
                return std::nullopt;
            }
            auto target = head;
            for (std::size_t part = 1U; part + 1U < parts.size(); ++part) {
                do {
                    if (target == 0U) {
                        return std::nullopt;
                    }
                    --target;
                } while (!scope_symbol(ancestors[target]).valid()
                    || model_.scopes()[ancestors[target].value()].role
                        != semantic::ScopeRole::named);
                if (scope_symbol(ancestors[target]) != symbols[part]) {
                    return std::nullopt;
                }
            }
            auto named = scope_symbols_.named(ancestors[target], symbols.back());
            if (named.empty()) {
                return std::nullopt;
            }
            return std::vector<semantic::DeclarationId>(
                named.begin(), named.end());
        }

        // `components`: the identifiers of a name written with `::`
        // (sv::Name::components), else none.
        [[nodiscard]] sv::Name name(
            const std::string_view spelling,
            const frontend::SourceSpan& span,
            const semantic::ScopeId scope,
            const std::uint64_t source_order = 0U,
            std::vector<sv::ScopeComponent> components = { })
        {
            auto result = systemverilog_hir_detail::systemverilog_name(
                std::string { spelling }, source(span));
            result.source_order = source_order;
            result.components = std::move(components);
            if (const auto bound = enclosing_block_member(
                    spelling, scope, !result.components.empty())) {
                // The bound name is the block's own declaration.
                result.spelling = std::string {
                    spelling.substr(spelling.rfind('.') + 1U) };
                result.symbol = support::systemverilog_symbol(result.spelling);
                result.overloads = *bound;
                if (result.overloads.size() == 1) {
                    result.selected = result.overloads.front();
                }
                return result;
            }
            const auto lookup_symbol
                = systemverilog_hir_detail::systemverilog_lookup_symbol(result);
            auto visible_scope = std::optional<semantic::ScopeId> { scope };
            while (visible_scope) {
                const auto named = scope_symbols_.named(*visible_scope, lookup_symbol);
                result.overloads.insert(
                    result.overloads.end(), named.begin(), named.end());
                if (!result.overloads.empty()) {
                    break;
                }
                // A loop-generate block's genvar hides outer declarations of
                // its name (IEEE 1800-2017 27.4).
                if (genvar_scope(*visible_scope, lookup_symbol)) {
                    return result;
                }
                // A class scope holds the parameters it inherits before the
                // enclosing scope is searched (IEEE 1800-2023 8.13, 8.15).
                if (const auto inherited
                    = type_builder_.find_inherited_class_constant(
                        *visible_scope, lookup_symbol)) {
                    result.overloads.push_back(*inherited);
                    break;
                }
                if (append_imported_name_candidates(
                        result, *visible_scope, source_order)) {
                    break;
                }
                visible_scope = parent_scope(*visible_scope);
            }
            if (result.overloads.size() == 1) {
                result.selected = result.overloads.front();
            }
            return result;
        }

        // The item of a scoped member select (`pkg::obj.m`): its name's
        // selection, which the linker keeps through library objects (gate BE
        // H6; the dotted referenced name selects nothing).
        void select_scoped_item(sv::Expression& output,
            const frontend::Expression& input, const semantic::ScopeId scope)
        {
            if (!output.item_member || output.item_member->components.empty()) {
                return;
            }
            const auto spelling
                = systemverilog_hir_detail::systemverilog_scoped_item_spelling(
                    input);
            if (!spelling) {
                return;
            }
            auto item = name(*spelling, input.span, scope,
                input.systemverilog_source_order,
                systemverilog_hir_detail::systemverilog_scope_components(input));
            auto& target = output.item_member->components.front().name;
            target.selected = item.selected;
            target.overloads = std::move(item.overloads);
        }

        [[nodiscard]] sv::ExpressionKind expression_kind(
            const frontend::Expression& expression) const noexcept
        {
            switch (expression.marker) {
            case support::ExpressionMarker::sv_null:
                return sv::ExpressionKind::class_null;
            case support::ExpressionMarker::sv_new_constructor:
                return sv::ExpressionKind::class_allocation;
            case support::ExpressionMarker::sv_dollar_cast_class:
                return sv::ExpressionKind::class_cast;
            case support::ExpressionMarker::sv_property:
                return sv::ExpressionKind::class_property;
            case support::ExpressionMarker::sv_static_property:
                return sv::ExpressionKind::class_static_property;
            case support::ExpressionMarker::sv_method:
            case support::ExpressionMarker::sv_base_method:
            case support::ExpressionMarker::builtin_randomize:
            case support::ExpressionMarker::builtin_rand_mode:
            case support::ExpressionMarker::builtin_constraint_mode:
            case support::ExpressionMarker::builtin_get_randstate:
                return sv::ExpressionKind::class_method_call;
            case support::ExpressionMarker::sv_static_method:
                return sv::ExpressionKind::class_static_method_call;
            default:
                break;
            }
            switch (expression.kind) {
            case frontend::ExpressionKind::Invalid:
                return sv::ExpressionKind::invalid;
            case frontend::ExpressionKind::Identifier:
                return sv::ExpressionKind::name;
            case frontend::ExpressionKind::IntegerLiteral:
                return sv::ExpressionKind::integer_literal;
            case frontend::ExpressionKind::BooleanLiteral:
                return sv::ExpressionKind::boolean_literal;
            case frontend::ExpressionKind::LogicLiteral:
                return sv::ExpressionKind::logic_literal;
            case frontend::ExpressionKind::StringLiteral:
                return sv::ExpressionKind::string_literal;
            case frontend::ExpressionKind::Unary:
                return sv::ExpressionKind::unary;
            case frontend::ExpressionKind::Update:
                return sv::ExpressionKind::update;
            case frontend::ExpressionKind::Binary:
                return sv::ExpressionKind::binary;
            case frontend::ExpressionKind::Call:
                return sv::ExpressionKind::call;
            case frontend::ExpressionKind::Index:
                return sv::ExpressionKind::index;
            case frontend::ExpressionKind::Slice:
                return sv::ExpressionKind::slice;
            case frontend::ExpressionKind::Aggregate:
                return sv::ExpressionKind::assignment_pattern;
            case frontend::ExpressionKind::Concatenation:
                return sv::ExpressionKind::concatenation;
            case frontend::ExpressionKind::Replication:
                return sv::ExpressionKind::replication;
            case frontend::ExpressionKind::DefaultChoice:
                return sv::ExpressionKind::default_choice;
            case frontend::ExpressionKind::Conditional:
                return sv::ExpressionKind::invalid;
            case frontend::ExpressionKind::Pattern:
                return sv::ExpressionKind::pattern;
            }
            return sv::ExpressionKind::invalid;
        }

        [[nodiscard]] std::pair<semantic::ExpressionId, semantic::OriginId>
        expression_identity(
            const semantic::ScopeId scope,
            const semantic::SourceSpanId expression_source,
            const semantic::OriginId parent)
        {
            const auto& identities = model_.expression_identities();
            index_expression_candidates(
                expression_identity_candidate_index_, identities);
            const auto candidate_key
                = expression_candidate_key(scope, expression_source);
            const auto matching_identity = [&](const auto& identity)
                -> std::optional<std::pair<semantic::ExpressionId,
                    semantic::OriginId>> {
                if (identity.scope != scope || identity.source != expression_source
                    || claimed_expressions_.contains(identity.id.value())) {
                    return std::nullopt;
                }
                const auto& candidate_origin = model_.origins()[identity.origin.value()];
                if (candidate_origin.parent == parent
                    && candidate_origin.detail == "SystemVerilog expression") {
                    claimed_expressions_.insert(identity.id.value());
                    return std::pair { identity.id, identity.origin };
                }
                return std::nullopt;
            };
            if (expression_identity_candidate_index_) {
                const auto found = expression_identity_candidate_index_->find(
                    candidate_key);
                if (found != expression_identity_candidate_index_->end()) {
                    for (const auto candidate_index : found->second) {
                        if (const auto match = matching_identity(
                                identities[candidate_index])) {
                            return *match;
                        }
                    }
                }
            } else {
                for (const auto& identity : identities) {
                    if (const auto match = matching_identity(identity)) {
                        return *match;
                    }
                }
            }
            const auto expression_origin = origin(
                expression_source, parent, "SystemVerilog expression");
            const auto id = model_.add_expression_identity(
                scope, expression_source, expression_origin);
            // This new ID is claimed immediately and never unclaimed, so it
            // cannot become a reusable candidate in the one-time index.
            claimed_expressions_.insert(id.value());
            return { id, expression_origin };
        }

        [[nodiscard]] const sv::ClassDeclaration* visible_class(
            const std::string_view identity,
            const semantic::ScopeId scope) const
        {
            return semantic::checked_find(
                "application_systemverilog_executable_hir.cpp:"
                "visible_class: class visible from scope",
                [&] { return visible_class_indexed(identity, scope); },
                [&]() -> const sv::ClassDeclaration* {
                // The 2ca63ec8 find_if over every class.
                const auto symbol = support::systemverilog_symbol(identity);
                const auto visible = [&](const sv::ClassDeclaration& item) {
                    if (item.canonical_identity == identity) {
                        return true;
                    }
                    if (item.symbol != symbol || !item.scope.valid()) {
                        return false;
                    }
                    auto visible_scope
                        = std::optional<semantic::ScopeId> { scope };
                    const auto owner = parent_scope(item.scope);
                    while (visible_scope) {
                        if (owner == visible_scope) {
                            return true;
                        }
                        visible_scope = parent_scope(*visible_scope);
                    }
                    return false;
                };
                const auto old_found
                    = std::ranges::find_if(hir_.classes(), visible);
                return old_found != hir_.classes().end() ? &*old_found
                                                         : nullptr;
            });
        }

        [[nodiscard]] const sv::ClassDeclaration* visible_class_indexed(
            const std::string_view identity,
            const semantic::ScopeId scope) const
        {
            const auto symbol = support::systemverilog_symbol(identity);
            const auto visible = [&](const sv::ClassDeclaration& item) {
                if (item.canonical_identity == identity) {
                    return true;
                }
                if (item.symbol != symbol || !item.scope.valid()) {
                    return false;
                }
                auto visible_scope = std::optional<semantic::ScopeId> { scope };
                const auto owner = parent_scope(item.scope);
                while (visible_scope) {
                    if (owner == visible_scope) {
                        return true;
                    }
                    visible_scope = parent_scope(*visible_scope);
                }
                return false;
            };
            // BD2 E1 R2: the first class in table order that `visible`
            // accepts: the first class of this identity, or the first
            // earlier same-named class that is visible from `scope`.
            auto best = symbols_.hir_class_by_identity(identity);
            for (const auto position : symbols_.hir_classes_with_symbol(symbol)) {
                if (position >= best) {
                    break;
                }
                if (visible(hir_.classes()[position])) {
                    best = position;
                    break;
                }
            }
            return best == systemverilog_hir_detail::SystemVerilogModelSymbols::
                    npos
                ? nullptr
                : &hir_.classes()[best];
        }

        void bind_class_allocation(sv::Expression& output) const
        {
            if (output.kind != sv::ExpressionKind::class_allocation
                || output.class_identity.empty()) {
                return;
            }
            const auto declaration = visible_class(
                output.class_identity, output.scope);
            if (declaration != nullptr) {
                output.class_identity = declaration->canonical_identity;
            }
        }

        void bind_implicit_class_method(sv::Expression& output)
        {
            if (output.kind != sv::ExpressionKind::call
                || output.text.size() < 2U || output.text.front() != '.'
                || output.operands.empty()) {
                return;
            }
            const auto* receiver
                = hir_.find_expression(output.operands.front());
            if (receiver == nullptr
                || !receiver->referenced_name
                || !receiver->referenced_name->selected) {
                return;
            }
            auto* object
                = declaration_by_id(*receiver->referenced_name->selected);
            if (object == nullptr || !object->type) {
                return;
            }
            const auto class_identity = !object->type->class_identity.empty()
                ? std::string_view { object->type->class_identity }
                : std::string_view { object->type->target.spelling };
            if (class_identity.empty()) {
                return;
            }
            const auto declaration = visible_class(
                class_identity, output.scope);
            if (declaration == nullptr) {
                return;
            }
            const auto member_name = support::systemverilog_symbol(
                std::string_view { output.text }.substr(1U));
            const auto method = std::ranges::find_if(
                declaration->methods,
                [&](const sv::ClassMethod& candidate) {
                    return candidate.symbol == member_name
                        && !candidate.static_method;
                });
            if (method == declaration->methods.end()
                || std::ranges::any_of(
                    std::next(method), declaration->methods.end(),
                    [&](const sv::ClassMethod& candidate) {
                        return candidate.symbol == member_name
                            && !candidate.static_method;
                    })) {
                return;
            }
            object->type->value_form = sv::TypeForm::class_handle;
            object->type->class_identity
                = declaration->canonical_identity;
            object->type->executable_width = 64U;
            object->type->four_state = false;
            output.kind = sv::ExpressionKind::class_method_call;
            output.class_identity = declaration->canonical_identity;
            output.class_member_identity = method->canonical_identity;
            output.marker_member = method->name;
            output.class_checked = true;
            output.referenced_name.reset();
        }

        // `object.member` where `object` names one class-typed object: the
        // lowered receiver, the class it names and the member's name
        // (IEEE 1800-2017 8.4). `receiver_span_from_dot` narrows the
        // receiver's span to the text before the dot.
        struct ImplicitClassMember {
            semantic::ExpressionId receiver;
            const sv::ClassDeclaration* declaration { };
            std::string_view member;
            // The member's interned name (IEEE 1800-2023 5.6).
            support::SymbolId member_symbol;
            // The object's type is a type parameter of an enclosing class;
            // `declaration`, when present, is its default.
            bool type_parameter { };
        };
        [[nodiscard]] std::optional<ImplicitClassMember> implicit_class_member(
            const std::string_view dotted, const frontend::SourceSpan& span,
            const bool receiver_span_from_dot, const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            const auto dot = dotted.rfind('.');
            if (dot == std::string_view::npos || dot == 0U
                || dot + 1U >= dotted.size()
                || dotted.substr(0U, dot).find('.')
                    != std::string_view::npos) {
                return std::nullopt;
            }
            frontend::Expression receiver_input {
                frontend::ExpressionKind::Identifier,
                std::string { dotted.substr(0U, dot) }, { }, span
            };
            if (receiver_span_from_dot
                && receiver_input.span.end.offset
                    >= receiver_input.span.begin.offset
                && dot <= receiver_input.span.end.offset
                        - receiver_input.span.begin.offset) {
                receiver_input.span.end.offset
                    = receiver_input.span.begin.offset + dot;
                if (receiver_input.span.end.line
                    == receiver_input.span.begin.line) {
                    receiver_input.span.end.column
                        = receiver_input.span.begin.column + dot;
                }
            }
            const auto receiver_id = expression(
                receiver_input, scope, parent);
            if (!receiver_id) {
                return std::nullopt;
            }
            const auto* receiver = hir_.find_expression(*receiver_id);
            if (receiver == nullptr
                || !receiver->referenced_name
                || !receiver->referenced_name->selected) {
                return std::nullopt;
            }
            const auto* object
                = hir_.find_declaration(*receiver->referenced_name->selected);
            if (object == nullptr || !object->type) {
                return std::nullopt;
            }
            const auto identity = !object->type->class_identity.empty()
                ? std::string_view { object->type->class_identity }
                : std::string_view { object->type->target.spelling };
            const auto* declaration = visible_class(identity, scope);
            bool type_parameter { };
            if (declaration == nullptr) {
                type_parameter = enclosing_type_parameter(identity, scope);
                declaration = type_parameter_default_class(identity, scope);
            }
            if (declaration == nullptr && !type_parameter) {
                return std::nullopt;
            }
            return ImplicitClassMember { *receiver_id, declaration,
                dotted.substr(dot + 1U),
                support::systemverilog_symbol(dotted.substr(dot + 1U)),
                type_parameter };
        }

        // Whether `name` is a type parameter of a class enclosing `scope`.
        [[nodiscard]] bool enclosing_type_parameter(
            const std::string_view name, const semantic::ScopeId scope) const
        {
            return semantic::checked_find(
                "application_systemverilog_executable_hir.cpp:"
                "enclosing_type_parameter: class type parameter",
                [&] { return enclosing_type_parameter_indexed(name, scope); },
                [&] {
                // The 2ca63ec8 loop over every class per scope step.
                const auto symbol = support::systemverilog_symbol(name);
                bool old_result = false;
                for (auto visible = std::optional<semantic::ScopeId> { scope };
                     visible && !old_result;
                     visible = parent_scope(*visible)) {
                    for (const auto& item : hir_.classes()) {
                        if (item.scope == *visible
                            && std::ranges::any_of(item.parameters,
                                [&](const sv::ClassParameter& parameter) {
                                    return parameter.type_parameter
                                        && parameter.symbol == symbol;
                                })) {
                            old_result = true;
                            break;
                        }
                    }
                }
                return old_result;
            });
        }

        [[nodiscard]] bool enclosing_type_parameter_indexed(
            const std::string_view name, const semantic::ScopeId scope) const
        {
            const auto symbol = support::systemverilog_symbol(name);
            for (auto visible = std::optional<semantic::ScopeId> { scope };
                 visible; visible = parent_scope(*visible)) {
                // BD2 E1 R2: the classes of this scope, in table order.
                for (const auto position : symbols_.hir_classes_of_scope(*visible)) {
                    const auto& item = hir_.classes()[position];
                    if (std::ranges::any_of(item.parameters,
                            [&](const sv::ClassParameter& parameter) {
                                return parameter.type_parameter
                                    && parameter.symbol == symbol;
                            })) {
                        return true;
                    }
                }
            }
            return false;
        }

        // The class a type parameter of an enclosing class defaults to:
        // `T rec` in `class C #(type T = D)` names D's members; elaboration
        // selects the member of each specialization's actual by name (IEEE
        // 1800-2017 8.25).
        [[nodiscard]] const sv::ClassDeclaration* type_parameter_default_class(
            const std::string_view name, const semantic::ScopeId scope) const
        {
            return semantic::checked_find(
                "application_systemverilog_executable_hir.cpp:"
                "type_parameter_default_class: default class",
                [&] {
                    return type_parameter_default_class_indexed(name, scope);
                },
                [&] {
                // The 2ca63ec8 loop over every class per scope step.
                const auto symbol = support::systemverilog_symbol(name);
                const sv::ClassDeclaration* old_result = nullptr;
                bool done = false;
                for (auto visible = std::optional<semantic::ScopeId> { scope };
                     visible && !done; visible = parent_scope(*visible)) {
                    for (const auto& item : hir_.classes()) {
                        if (item.scope != *visible) {
                            continue;
                        }
                        const auto parameter = std::ranges::find_if(
                            item.parameters,
                            [&](const sv::ClassParameter& p) {
                                return p.type_parameter && p.symbol == symbol;
                            });
                        if (parameter == item.parameters.end()) {
                            continue;
                        }
                        done = true;
                        if (parameter->default_type) {
                            const auto& type = *parameter->default_type;
                            old_result = visible_class(
                                !type.class_identity.empty()
                                    ? std::string_view { type.class_identity }
                                    : std::string_view { type.target.spelling },
                                item.scope);
                        }
                        break;
                    }
                }
                return old_result;
            });
        }

        [[nodiscard]] const sv::ClassDeclaration*
        type_parameter_default_class_indexed(
            const std::string_view name, const semantic::ScopeId scope) const
        {
            const auto symbol = support::systemverilog_symbol(name);
            for (auto visible = std::optional<semantic::ScopeId> { scope };
                 visible; visible = parent_scope(*visible)) {
                for (const auto position : symbols_.hir_classes_of_scope(*visible)) {
                    const auto& item = hir_.classes()[position];
                    const auto parameter = std::ranges::find_if(
                        item.parameters, [&](const sv::ClassParameter& p) {
                            return p.type_parameter && p.symbol == symbol;
                        });
                    if (parameter == item.parameters.end()) {
                        continue;
                    }
                    if (!parameter->default_type) {
                        return nullptr;
                    }
                    const auto& type = *parameter->default_type;
                    return visible_class(!type.class_identity.empty()
                            ? std::string_view { type.class_identity }
                            : std::string_view { type.target.spelling },
                        item.scope);
                }
            }
            return nullptr;
        }

        // The one element of `range` satisfying `predicate`, or null.
        template <typename Range, typename Predicate>
        [[nodiscard]] static auto* unique_match(
            Range& range, const Predicate& predicate)
        {
            const auto found = std::ranges::find_if(range, predicate);
            return found == range.end()
                    || std::ranges::any_of(
                        std::next(found), range.end(), predicate)
                ? nullptr
                : &*found;
        }

        void bind_implicit_class_property(
            sv::Expression& output,
            const frontend::Expression& input,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            if (output.kind != sv::ExpressionKind::name
                || (output.referenced_name
                    && output.referenced_name->selected)) {
                return;
            }
            const auto access = implicit_class_member(
                input.text, input.span, true, scope, parent);
            if (!access) {
                return;
            }
            const auto* property = access->declaration == nullptr ? nullptr
                : unique_match(access->declaration->properties,
                      [&](const sv::ClassProperty& candidate) {
                          return candidate.symbol == access->member_symbol
                              && !candidate.static_storage
                              && candidate.visibility
                                  == sv::ClassVisibility::public_access;
                      });
            if (property == nullptr) {
                // Through a type parameter the member is the one each
                // specialization's actual class declares (IEEE 1800-2017
                // 8.25); elaboration selects it by name.
                if (access->type_parameter) {
                    output.kind = sv::ExpressionKind::class_property;
                    output.text.clear();
                    output.marker
                        = support::ExpressionMarker::sv_dependent_property;
                    output.marker_argument = std::string { access->member };
                    output.referenced_name.reset();
                    output.operands = { access->receiver };
                }
                return;
            }
            output.kind = sv::ExpressionKind::class_property;
            output.text.clear();
            output.marker = support::ExpressionMarker::sv_property;
            output.marker_argument = property->canonical_identity;
            output.marker_member = property->name;
            output.class_identity = access->declaration->canonical_identity;
            output.class_member_identity = property->canonical_identity;
            output.class_checked = true;
            output.referenced_name.reset();
            output.operands = { access->receiver };
        }

        [[nodiscard]] std::optional<semantic::ExpressionId>
        bind_implicit_class_task_call(
            sv::Statement& output,
            const frontend::Statement& input,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            if (input.kind != frontend::StatementKind::TaskCall
                || input.task_marker != support::ExpressionMarker::none
                || input.task_name.empty()
                || systemverilog_hir_detail::systemverilog_call_kind(
                       input.task_name)
                    == sv::CallKind::system) {
                return std::nullopt;
            }
            const auto access = implicit_class_member(
                input.task_name, input.span, false, scope, parent);
            if (!access || access->declaration == nullptr) {
                return std::nullopt;
            }
            const auto* method = unique_match(
                access->declaration->methods,
                [&](const sv::ClassMethod& candidate) {
                    return candidate.symbol == access->member_symbol
                        && candidate.kind == sv::ClassMethodKind::task
                        && !candidate.static_method
                        && candidate.visibility
                            == sv::ClassVisibility::public_access;
                });
            if (method == nullptr) {
                return std::nullopt;
            }
            output.task = sv::Name {
                { }, source(input.span), method->declaration,
                { method->declaration }
            };
            output.task_marker = support::ExpressionMarker::sv_task;
            output.task_marker_argument = method->canonical_identity;
            return access->receiver;
        }

        [[nodiscard]] std::optional<semantic::ExpressionId> expression(
            const frontend::Expression& input,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            if (input.kind == frontend::ExpressionKind::Invalid) {
                return std::nullopt;
            }
            const auto expression_source = source(input.span);
            const auto kind = expression_kind(input);
            const auto signed_value = input.kind
                    == frontend::ExpressionKind::IntegerLiteral
                || (input.kind == frontend::ExpressionKind::LogicLiteral
                    && support::systemverilog_based_literal_signed(input.text))
                || (input.call_result_width != 0U
                    && input.call_result_signed);
            const auto clocking_edge
                = input.kind == frontend::ExpressionKind::Call
                    && input.marker
                        == support::ExpressionMarker::sv_clocking_event
                ? edge_kind(static_cast<frontend::EdgeKind>(
                      input.call_result_width))
                : sv::EdgeKind::any;
            const auto& expressions = hir_.expressions();
            index_expression_candidates(
                hir_expression_candidate_index_, expressions);
            const auto candidate_key
                = expression_candidate_key(scope, expression_source);
            const auto matches_expression = [&](const sv::Expression& candidate) {
                if (claimed_expressions_.contains(candidate.id.value())
                    || candidate.scope != scope
                    || candidate.source != expression_source
                    || candidate.kind != kind
                    || candidate.text != input.text
                    || candidate.marker != input.marker
                    || candidate.marker_argument != input.marker_argument
                    || candidate.nominal_type != input.nominal_type
                    || candidate.decoded_string != input.decoded_string
                    || candidate.signed_value != signed_value
                    || candidate.clocking_edge != clocking_edge
                    || candidate.scalar_kind
                        != static_cast<sv::ScalarKind>(
                            input.systemverilog_scalar_kind)
                    || candidate.generated_text
                        != static_cast<sv::GeneratedTextKind>(
                            input.generated_text)
                    || candidate.pattern
                        != static_cast<sv::PatternKind>(
                            input.systemverilog_pattern)) {
                    return false;
                }
                const auto& candidate_origin
                    = model_.origins()[candidate.origin.value()];
                return candidate_origin.parent == parent
                    && candidate_origin.detail == "SystemVerilog expression";
            };
            const sv::Expression* existing { nullptr };
            if (hir_expression_candidate_index_) {
                const auto found = hir_expression_candidate_index_->find(
                    candidate_key);
                if (found != hir_expression_candidate_index_->end()) {
                    for (const auto candidate_index : found->second) {
                        const auto& candidate = expressions[candidate_index];
                        if (matches_expression(candidate)) {
                            existing = &candidate;
                            break;
                        }
                    }
                }
            } else {
                const auto found = std::ranges::find_if(
                    expressions, matches_expression);
                if (found != expressions.end()) {
                    existing = &*found;
                }
            }
            if (existing != nullptr) {
                claimed_expressions_.insert(existing->id.value());
                return existing->id;
            }
            const auto [id, expression_origin] = expression_identity(
                scope, expression_source, parent);
            sv::Expression output;
            output.id = id;
            output.scope = scope;
            output.kind = kind;
            output.text = input.text;
            output.source = expression_source;
            output.origin = expression_origin;
            output.nominal_type = input.nominal_type;
            output.class_identity = input.nominal_type;
            output.signed_value = signed_value;
            output.clocking_edge = clocking_edge;
            systemverilog_hir_detail::bind_systemverilog_class_operation(
                output, input);
            bind_class_allocation(output);
            output.class_checked = output.kind == sv::ExpressionKind::class_cast
                || output.kind == sv::ExpressionKind::class_property
                || output.kind == sv::ExpressionKind::class_method_call;
            output.decoded_string = input.decoded_string;
            // `type(data_type)` (IEEE 1800-2017 6.23).
            if (input.systemverilog_type_operand) {
                output.type_operand.push_back(type_reference(
                    *input.systemverilog_type_operand, input.span, scope,
                    parent));
            }
            if (input.systemverilog_class_owner) {
                output.class_owner.push_back(type_reference(
                    *input.systemverilog_class_owner, input.span, scope,
                    parent));
            }
            output.decimal_literal
                = systemverilog_hir_detail::systemverilog_decimal_literal(
                    input.systemverilog_decimal_literal);
            output.unbased_unsized = input.unbased_unsized;
            output.scalar_kind = static_cast<sv::ScalarKind>(
                input.systemverilog_scalar_kind);
            output.generated_text
                = static_cast<sv::GeneratedTextKind>(input.generated_text);
            output.pattern = static_cast<sv::PatternKind>(
                input.systemverilog_pattern);
            output.cast_target = input.systemverilog_cast_target;
            output.cast_builtin = input.systemverilog_cast_builtin;
            output.keyword_type = input.systemverilog_keyword_type;
            output.call_kind
                = systemverilog_hir_detail::systemverilog_call_kind(input);
            output.system_tf
                = systemverilog_hir_detail::systemverilog_system_tf(input);
            systemverilog_hir_detail::set_systemverilog_call_result(output, input);
            output.marker = input.marker;
            output.marker_argument = input.marker_argument;
            output.marker_member = input.marker_member;
            output.nominal_components = systemverilog_hir_detail::
                systemverilog_nominal_components(input);
            output.builtin_method = input.builtin_method;
            output.member_call = systemverilog_hir_detail::
                systemverilog_member_call(input, expression_source);
            if (input.kind == frontend::ExpressionKind::Index) {
                output.hierarchical = systemverilog_hir_detail::
                    systemverilog_dotted_name(input, expression_source);
            }
            if (input.kind == frontend::ExpressionKind::Identifier
                || (input.kind == frontend::ExpressionKind::Pattern
                    && input.systemverilog_pattern
                        == frontend::SystemVerilogPatternKind::bind)
                || (input.kind == frontend::ExpressionKind::Call
                    && input.marker == support::ExpressionMarker::none)) {
                output.referenced_name = name(
                    input.text, input.span, scope,
                    input.systemverilog_source_order,
                    systemverilog_hir_detail::systemverilog_scope_components(
                        input));
                output.referenced_name->selects_member = systemverilog_hir_detail::
                    systemverilog_scope_selects_member(input.name_components);
                // `C::T` in C: T itself (IEEE 1800-2023 8.23, 8.25.1),
                // resolved through the class's scope; the final name
                // resolution keeps it (Name::class_scoped).
                if (const auto scoped = systemverilog_hir_detail::
                        systemverilog_unadorned_class_scoped_name(input);
                    scoped && !output.referenced_name->selected) {
                    if (const auto parameter = systemverilog_hir_detail::
                            systemverilog_enclosing_class_type_parameter(
                                scoped->first, scoped->second, scope, model_,
                                hir_, [&](const semantic::ScopeId candidate) {
                                    const auto found
                                        = symbols_.hir_class_by_scope(candidate);
                                    return found
                                            == systemverilog_hir_detail::
                                                SystemVerilogModelSymbols::npos
                                        ? support::SymbolId { }
                                        : hir_.classes()[found].symbol;
                                },
                                [&](const semantic::ScopeId body,
                                    const support::SymbolId symbol) {
                                    return scope_symbols_.named(body, symbol);
                                })) {
                        output.referenced_name->overloads.assign(
                            1U, *parameter);
                        output.referenced_name->selected = *parameter;
                        output.referenced_name->class_scoped = true;
                    }
                }
                // `blk.v` bound to the block's own `v` is that variable,
                // not a member select of it (IEEE 1800-2017 23.9).
                if (input.kind == frontend::ExpressionKind::Identifier
                    && output.referenced_name->selected
                    && enclosing_block_member(input.text, scope,
                        frontend::expression_scoped(input))) {
                    output.text = input.text.substr(
                        input.text.rfind('.') + 1U);
                } else {
                    output.hierarchical = systemverilog_hir_detail::
                        systemverilog_dotted_name(input, expression_source);
                    output.item_member = systemverilog_hir_detail::
                        systemverilog_scoped_item_member(
                            input, expression_source);
                    output.member_select = output.item_member.has_value();
                    select_scoped_item(output, input, scope);
                }
            } else if (input.kind == frontend::ExpressionKind::Call
                && input.marker == support::ExpressionMarker::sv_cast
                && input.systemverilog_cast_target
                    == support::SystemVerilogCastTarget::named) {
                // A cast to a named type `T'(e)` names T (6.24.1).
                // The parser's identifiers of a scoped target (`p::t'(e)`).
                std::vector<sv::ScopeComponent> components;
                for (const auto& component : input.name_components) {
                    components.push_back({ component.name,
                        support::systemverilog_symbol(component.name) });
                }
                output.referenced_name = name(
                    input.marker_argument,
                    input.span,
                    scope,
                    input.systemverilog_source_order,
                    std::move(components));
            }
            // A function named without parentheses is a call with no
            // arguments (IEEE 1800-2017 13.4.1), except inside its own body,
            // where the name denotes the result variable.
            if (input.kind == frontend::ExpressionKind::Identifier
                && output.kind == sv::ExpressionKind::name
                && output.referenced_name
                && output.referenced_name->selected) {
                const auto* callable
                    = hir_.find_declaration(*output.referenced_name->selected);
                if (callable != nullptr
                    && callable->callable && callable->callable->function
                    && callable->callable->formals.empty()) {
                    bool inside = false;
                    for (auto visible = std::optional<semantic::ScopeId> {
                             scope };
                        visible; visible = parent_scope(*visible)) {
                        if (callable->nested_scope
                            && *visible == *callable->nested_scope) {
                            inside = true;
                            break;
                        }
                    }
                    if (!inside) {
                        output.kind = sv::ExpressionKind::call;
                    }
                }
            }
            // The constant selects of a dotted name's components (`a[1]` in
            // `u.a[1].m`, IEEE 1800-2023 23.6; gate BE H6).
            if (output.hierarchical
                && output.hierarchical->components.size()
                    == input.name_components.size()) {
                for (std::size_t position { };
                     position < input.name_components.size(); ++position) {
                    for (const auto& index :
                        input.name_components[position].indices) {
                        if (const auto index_id
                            = expression(index, scope, expression_origin)) {
                            output.hierarchical->components[position]
                                .indices.push_back(*index_id);
                        }
                    }
                }
            }
            output.argument_names = input.call_argument_names;
            const auto omitted = systemverilog_hir_detail::omit_systemverilog_call_arguments(
                input, output.referenced_name, hir_, output.argument_names);
            std::size_t first_operand { };
            for (std::size_t index = 0; index < input.operands.size(); ++index) {
                if (omitted[index]) {
                    continue;
                }
                // The handle a static member is selected through is no argument.
                if (index == 0U && input.systemverilog_static_receiver) {
                    output.class_receiver = expression(
                        input.operands.front(), scope, expression_origin);
                    if (!output.argument_names.empty()) {
                        output.argument_names.erase(output.argument_names.begin());
                    }
                    first_operand = 1U;
                    continue;
                }
                const auto& operand = input.operands[index];
                const auto operand_id = expression(operand, scope, expression_origin);
                if (operand_id) {
                    output.operands.push_back(*operand_id);
                }
                if (input.kind == frontend::ExpressionKind::Call) {
                    sv::CallAssociation association;
                    // The kept operand's name, which an omitted argument before
                    // it may have supplied.
                    const auto kept = static_cast<std::size_t>(
                        std::count(omitted.begin()
                            + static_cast<std::ptrdiff_t>(first_operand), omitted.begin()
                            + static_cast<std::ptrdiff_t>(index), false));
                    if (kept < output.argument_names.size()
                        && !output.argument_names[kept].empty()) {
                        association.formal = output.argument_names[kept];
                    }
                    association.actual = operand_id;
                    association.source = operand.valid()
                        ? source(operand.span)
                        : expression_source;
                    output.call_arguments.push_back(std::move(association));
                }
            }
            bind_implicit_class_method(output);
            bind_implicit_class_property(
                output, input, scope, expression_origin);
            if (input.kind == frontend::ExpressionKind::Aggregate) {
                for (std::size_t index = 0; index < output.operands.size(); ++index) {
                    sv::AssignmentPatternAssociation association;
                    association.value = output.operands[index];
                    association.source = index < input.operands.size()
                        ? source(input.operands[index].span)
                        : expression_source;
                    if (index < input.aggregate_choices.size()) {
                        association.choice_spelling = input.aggregate_choices[index];
                    }
                    association.choice_marker
                        = frontend::aggregate_choice_marker(input, index);
                    if (index < input.aggregate_choice_expressions.size()) {
                        for (const auto& choice :
                            input.aggregate_choice_expressions[index]) {
                            if (const auto choice_id = expression(
                                    choice, scope, expression_origin)) {
                                association.choices.push_back(*choice_id);
                            }
                        }
                    }
                    output.associations.push_back(std::move(association));
                }
            }
            const auto inline_marker = std::ranges::find(
                input.aggregate_choice_markers,
                support::ExpressionMarker::sv_inline_constraint);
            if (inline_marker != input.aggregate_choice_markers.end()) {
                const auto index = static_cast<std::size_t>(std::distance(
                    input.aggregate_choice_markers.begin(), inline_marker));
                if (index < input.aggregate_choice_expressions.size()) {
                    sv::AssignmentPatternAssociation association;
                    association.choice_marker
                        = support::ExpressionMarker::sv_inline_constraint;
                    association.source = expression_source;
                    for (const auto& constraint :
                        input.aggregate_choice_expressions[index]) {
                        if (const auto constraint_id = expression(
                                constraint, scope, expression_origin)) {
                            association.choices.push_back(*constraint_id);
                        }
                    }
                    if (!association.choices.empty()) {
                        association.value = association.choices.front();
                        output.associations.push_back(
                            std::move(association));
                    }
                }
            }
            // `randomize() with (names)`: the names bound to the object.
            const auto names_marker = std::ranges::find(
                input.aggregate_choice_markers,
                support::ExpressionMarker::sv_inline_constraint_names);
            if (names_marker != input.aggregate_choice_markers.end()) {
                const auto index = static_cast<std::size_t>(std::distance(
                    input.aggregate_choice_markers.begin(), names_marker));
                if (index < input.aggregate_choice_expressions.size()) {
                    sv::AssignmentPatternAssociation association;
                    association.choice_marker
                        = support::ExpressionMarker::sv_inline_constraint_names;
                    association.source = expression_source;
                    for (const auto& name :
                        input.aggregate_choice_expressions[index]) {
                        if (const auto name_id = expression(
                                name, scope, expression_origin)) {
                            association.choices.push_back(*name_id);
                        }
                    }
                    if (!association.choices.empty()) {
                        association.value = association.choices.front();
                        output.associations.push_back(
                            std::move(association));
                    }
                }
            }
            // The expression identity was claimed above. Keeping this append
            // out of the one-time candidate index therefore preserves the
            // original claimed-ID predicate for every later lookup.
            hir_.mutable_expressions().push_back(std::move(output));
            return id;
        }

        [[nodiscard]] sv::DelayValue delay_value(
            const std::uint64_t magnitude,
            const std::uint64_t divisor,
            const std::string& unit,
            const std::optional<frontend::Expression>& input_expression,
            const frontend::SourceSpan& span,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            return {
                magnitude,
                divisor,
                unit,
                input_expression
                    ? expression(*input_expression, scope, parent)
                    : std::nullopt,
                source(span),
                1U
            };
        }

        [[nodiscard]] sv::Delay delay(
            const frontend::Delay& input,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            sv::Delay output;
            output.primary = delay_value(
                input.magnitude, input.divisor, input.unit, input.expression,
                input.span, scope, parent);
            const auto alternative = [&](
                                         const std::optional<frontend::DelayAlternative>& value)
                -> std::optional<sv::DelayValue> {
                if (!value) {
                    return std::nullopt;
                }
                return delay_value(
                    value->magnitude, value->divisor, value->unit,
                    value->expression, value->span, scope, parent);
            };
            output.minimum = alternative(input.minimum);
            output.typical = alternative(input.typical);
            output.maximum = alternative(input.maximum);
            for (const auto& additional : input.additional_values) {
                output.additional.push_back(delay(
                    additional, scope, parent));
            }
            return output;
        }

        [[nodiscard]] sv::EdgeKind edge_kind(
            const frontend::EdgeKind kind) const noexcept
        {
            switch (kind) {
            case frontend::EdgeKind::Any:
                return sv::EdgeKind::any;
            case frontend::EdgeKind::Positive:
                return sv::EdgeKind::positive;
            case frontend::EdgeKind::Negative:
                return sv::EdgeKind::negative;
            }
            return sv::EdgeKind::any;
        }

        [[nodiscard]] sv::Sensitivity sensitivity(
            const frontend::Sensitivity& input,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            sv::Sensitivity output {
                edge_kind(input.edge),
                input.signal,
                expression(input.expression, scope, parent),
                source(input.span),
                input.systemverilog_source_order,
                input.guard
                    ? expression(*input.guard, scope, parent)
                    : std::optional<semantic::ExpressionId> { }
            };
            // `dif.clk`, `u[0].cb`: the name as an expression of the
            // parser's components (gate BE H3), also when the parser
            // rewrote the event's text (`vif.cb` waits on the block's
            // event member; gate BE H6: elaboration never reads the text).
            // A simple name with no expression of its own (`@(s)`): the
            // name as an expression too, so analysis selects its
            // declaration (gate BE H6).
            if (!output.expression && input.signal_components.size() < 2U
                && !input.signal.empty() && input.signal != "*"
                && (input.signal_components.empty()
                    || !input.signal_components.front().scoped)) {
                frontend::Expression name { frontend::ExpressionKind::Identifier,
                    input.signal, { }, input.span };
                name.systemverilog_source_order
                    = input.systemverilog_source_order;
                output.simple_name = expression(name, scope, parent);
            }
            if (input.signal_components.size() >= 2U) {
                frontend::Expression name { frontend::ExpressionKind::Identifier,
                    input.signal, { }, input.span };
                name.systemverilog_source_order
                    = input.systemverilog_source_order;
                bool scoped { };
                for (const auto& component : input.signal_components) {
                    scoped = scoped || component.scoped;
                    name.name_components.push_back(component);
                }
                if (!scoped) {
                    output.signal_name = expression(name, scope, parent);
                } else if (!output.expression
                    && !systemverilog_hir_detail::systemverilog_scope_selects_member(
                        input.signal_components)) {
                    // A scoped name (`@(pkg::e)`): the name as an
                    // expression of its identifiers, so analysis selects
                    // its declaration as for a simple name (gate BE R5).
                    output.simple_name = expression(name, scope, parent);
                }
            }
            return output;
        }

        [[nodiscard]] sv::StatementKind statement_kind(
            const frontend::StatementKind kind) const noexcept
        {
            switch (kind) {
            case frontend::StatementKind::Assignment:
                return sv::StatementKind::assignment;
            case frontend::StatementKind::Force:
                return sv::StatementKind::force;
            case frontend::StatementKind::Release:
                return sv::StatementKind::release;
            case frontend::StatementKind::If:
                return sv::StatementKind::conditional;
            case frontend::StatementKind::Case:
                return sv::StatementKind::selection;
            case frontend::StatementKind::Loop:
                return sv::StatementKind::loop;
            case frontend::StatementKind::Break:
                return sv::StatementKind::break_loop;
            case frontend::StatementKind::Continue:
                return sv::StatementKind::continue_loop;
            case frontend::StatementKind::Return:
                return sv::StatementKind::return_statement;
            case frontend::StatementKind::TaskCall:
            case frontend::StatementKind::ProcedureCall:
                return sv::StatementKind::task_call;
            case frontend::StatementKind::Assert:
                return sv::StatementKind::assertion;
            case frontend::StatementKind::Delay:
                return sv::StatementKind::delay_control;
            case frontend::StatementKind::WaitOn:
                return sv::StatementKind::event_control;
            case frontend::StatementKind::WaitUntil:
                return sv::StatementKind::wait_statement;
            case frontend::StatementKind::EventTrigger:
                return sv::StatementKind::event_trigger;
            case frontend::StatementKind::Fork:
                return sv::StatementKind::fork;
            case frontend::StatementKind::WaitFork:
                return sv::StatementKind::wait_fork;
            case frontend::StatementKind::DisableFork:
                return sv::StatementKind::disable_fork;
            case frontend::StatementKind::Disable:
                return sv::StatementKind::disable;
            case frontend::StatementKind::Display:
                return sv::StatementKind::display;
            case frontend::StatementKind::Report:
                return sv::StatementKind::report;
            case frontend::StatementKind::FileClose:
                return sv::StatementKind::file_close;
            case frontend::StatementKind::FileFlush:
                return sv::StatementKind::file_flush;
            case frontend::StatementKind::FileDisplay:
                return sv::StatementKind::file_display;
            case frontend::StatementKind::MemoryLoad:
                return sv::StatementKind::memory_transfer;
            case frontend::StatementKind::ContainerMethod:
                return sv::StatementKind::container_method;
            case frontend::StatementKind::MonitorControl:
                return sv::StatementKind::monitor_control;
            case frontend::StatementKind::Pause:
                return sv::StatementKind::pause;
            case frontend::StatementKind::Finish:
                return sv::StatementKind::finish;
            case frontend::StatementKind::Exit:
                return sv::StatementKind::exit_program;
            case frontend::StatementKind::Block:
                return sv::StatementKind::block;
            case frontend::StatementKind::Null:
                return sv::StatementKind::null_statement;
            case frontend::StatementKind::ProceduralAssign:
                return sv::StatementKind::procedural_assign;
            case frontend::StatementKind::Deassign:
                return sv::StatementKind::deassign;
            case frontend::StatementKind::WaitOrder:
                return sv::StatementKind::wait_order;
            case frontend::StatementKind::SvaMarker:
                return sv::StatementKind::sva_marker;
            // VHDL PSL sampling only (gate BD2 F-K-V123).
            case frontend::StatementKind::PslSample:
                return sv::StatementKind::null_statement;
            }
            return sv::StatementKind::null_statement;
        }

        [[nodiscard]] sv::AssignmentKind assignment_kind(
            const frontend::AssignmentKind kind) const noexcept
        {
            switch (kind) {
            case frontend::AssignmentKind::Blocking:
                return sv::AssignmentKind::blocking;
            case frontend::AssignmentKind::NonBlocking:
                return sv::AssignmentKind::nonblocking;
            case frontend::AssignmentKind::Continuous:
            case frontend::AssignmentKind::VhdlSignal:
                return sv::AssignmentKind::continuous;
            }
            return sv::AssignmentKind::blocking;
        }

        [[nodiscard]] sv::AssignmentControl assignment_control(
            const frontend::ProceduralAssignmentControl control) const noexcept
        {
            switch (control) {
            case frontend::ProceduralAssignmentControl::None:
                return sv::AssignmentControl::none;
            case frontend::ProceduralAssignmentControl::Delay:
                return sv::AssignmentControl::delay;
            case frontend::ProceduralAssignmentControl::Event:
                return sv::AssignmentControl::event;
            }
            return sv::AssignmentControl::none;
        }

        [[nodiscard]] sv::UpdateKind update_kind(
            const frontend::ProceduralUpdateKind kind) const noexcept
        {
            switch (kind) {
            case frontend::ProceduralUpdateKind::None:
                return sv::UpdateKind::none;
            case frontend::ProceduralUpdateKind::Compound:
                return sv::UpdateKind::compound;
            case frontend::ProceduralUpdateKind::Prefix:
                return sv::UpdateKind::prefix;
            case frontend::ProceduralUpdateKind::Postfix:
                return sv::UpdateKind::postfix;
            }
            return sv::UpdateKind::none;
        }

        [[nodiscard]] sv::ForkJoinKind fork_join_kind(
            const frontend::ForkJoinKind kind) const noexcept
        {
            switch (kind) {
            case frontend::ForkJoinKind::All:
                return sv::ForkJoinKind::all;
            case frontend::ForkJoinKind::Any:
                return sv::ForkJoinKind::any;
            case frontend::ForkJoinKind::None:
                return sv::ForkJoinKind::none;
            }
            return sv::ForkJoinKind::all;
        }

        [[nodiscard]] sv::CaseMatchKind case_match_kind(
            const frontend::CaseMatchKind kind) const noexcept
        {
            if (kind == frontend::CaseMatchKind::VhdlMatching) {
                return sv::CaseMatchKind::exact;
            }
            // The frontend and HIR enums deliberately share the executable
            // SystemVerilog values. Preserve out-of-range values as well so
            // the direct-HIR lowerer, rather than this projection, owns the
            // dedicated invalid-mode diagnostic.
            return static_cast<sv::CaseMatchKind>(kind);
        }

        [[nodiscard]] sv::CaseQualifier case_qualifier(
            const frontend::CaseQualifier qualifier) const noexcept
        {
            return static_cast<sv::CaseQualifier>(qualifier);
        }

        [[nodiscard]] semantic::TypeId find_type(
            const semantic::ScopeId scope,
            const support::ScopedName& spelling,
            const std::uint64_t source_order = 0U) const noexcept
        {
            // An anonymous type has no name; an empty spelling names nothing.
            if (spelling.empty()) {
                return { };
            }
            // The written name's identifiers, interned (IEEE 1800-2023 5.6).
            const auto written = systemverilog_hir_detail::systemverilog_type_name(spelling);
            auto visible_scope = std::optional { scope };
            while (visible_scope) {
                if (const auto local = model_symbols_.named(*visible_scope, written.whole);
                    !local.empty()) {
                    return local.front();
                }
                // A class scope holds the members it inherits before the
                // enclosing scope is searched (IEEE 1800-2023 8.13, 8.15).
                if (!written.qualifier.valid()) {
                    if (const auto inherited
                        = type_builder_.find_inherited_class_type(
                            *visible_scope, written.whole);
                        inherited.valid()) {
                        return inherited;
                    }
                }
                const auto block = block_imports_.find(*visible_scope);
                if (block != block_imports_.end()) {
                    // Block-level imports (26.3): explicit ones hide wildcards.
                    const auto resolve_imports = [&](const bool explicit_only) {
                        std::vector<semantic::TypeId> candidates;
                        bool explicit_import { };
                        for (const auto& import : block->second) {
                            if (source_order != 0U
                                && import.source_order != 0U
                                && import.source_order >= source_order) {
                                continue;
                            }
                            if (explicit_only
                                ? !import.member
                                    || import.member->symbol != written.whole
                                : !import.wildcard) {
                                continue;
                            }
                            explicit_import = explicit_import || explicit_only;
                            const auto selected = written.qualifier.valid()
                                ? semantic::TypeId { }
                                : systemverilog_hir_detail::find_systemverilog_package_type(
                                    model_, hir_, model_symbols_, *visible_scope,
                                    import.package.symbol, written.simple);
                            if (selected.valid()
                                && std::ranges::find(candidates, selected)
                                    == candidates.end()) {
                                candidates.push_back(selected);
                            }
                        }
                        return std::pair { candidates, explicit_import };
                    };
                    auto [candidates, explicit_import]
                        = resolve_imports(true);
                    if (!explicit_import) {
                        candidates = resolve_imports(false).first;
                    }
                    if (explicit_import || !candidates.empty()) {
                        return candidates.size() == 1U
                            ? candidates.front()
                            : semantic::TypeId { };
                    }
                }
                visible_scope = parent_scope(*visible_scope);
            }
            return systemverilog_hir_detail::find_systemverilog_hir_type(
                model_, hir_, model_symbols_, scope, written, source_order);
        }

        [[nodiscard]] sv::TypeReference type_reference(
            const frontend::Type& input,
            const frontend::SourceSpan& fallback,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            const auto spelling = input.named_type.empty()
                ? input.spelling
                : input.named_type;
            sv::TypeReference output;
            output.source_order = input.systemverilog_source_order;
            // `C::t` in C names t as though written inside C (8.25.1).
            const auto class_scoped_member = !input.named_type.empty()
                    && input.systemverilog_class_parameter_actuals.empty()
                    && !input.systemverilog_default_specialization
                ? systemverilog_hir_detail::
                      find_enclosing_systemverilog_class_type(model_, hir_,
                          model_symbols_, scope, frontend::named_type_name(input))
                : semantic::TypeId { };
            output.target = {
                input.named_type.empty() ? semantic::TypeId { }
                    : class_scoped_member.valid()
                    ? class_scoped_member
                    : find_type(scope, frontend::named_type_name(input),
                          input.systemverilog_source_order),
                source(input.named_type.empty() ? fallback : input.named_type_span),
                // Written inside C, `C::t` is the member t itself.
                class_scoped_member.valid()
                    ? frontend::named_type_name(input).last()
                    : spelling
            };
            if (!class_scoped_member.valid()
                && frontend::named_type_scoped(input)) {
                output.target_components
                    = frontend::named_type_name(input).components;
            }
            output.named = !input.named_type.empty();
            output.through_typedef = input.systemverilog_through_typedef;
            output.default_specialization
                = input.systemverilog_default_specialization;
            // A std package class is a named type (IEEE 1800-2023 9.7, 15.3,
            // 15.4, 8.30); its kind travels whether or not the name is kept. A
            // type or class of that name visible here hides the std package's
            // wildcard import (26.7).
            output.standard_class = output.target.target.valid()
                    || !input.systemverilog_class_declaration.empty()
                ? support::SystemVerilogStandardClass::none
                : input.systemverilog_standard_class;
            if (!output.named) {
                output.builtin = input.systemverilog_builtin;
                output.net_kind = input.systemverilog_net_kind;
            }
            // A procedural typedef cache can carry the cached frontend shape
            // of an alias whose lexical spelling now resolves to a different
            // visible declaration. Once the exact TypeId is known, its
            // TypeDefinition supplies the packed shape and value category.
            // Explicit inline types and packed arrays of simple typedefs keep
            // an empty named_type and retain their use-site shape below.
            const bool resolved_named_type = !input.named_type.empty()
                && output.target.target.valid();
            const auto type_form
                = systemverilog_hir_detail::systemverilog_type_form(input);
            output.value_form = resolved_named_type
                ? std::optional<sv::TypeForm> { }
                : std::optional<sv::TypeForm> { type_form };
            if (!input.systemverilog_class_declaration.empty()) {
                output.value_form = sv::TypeForm::class_handle;
                output.class_identity = input.systemverilog_class_declaration;
            }
            // A nested class keeps the class it is selected from (8.23), and a type
            // selected from the nested class passes it on (bind_qualifier).
            if (input.systemverilog_class_enclosing_selection) {
                output.class_owner.push_back(type_reference(
                    *input.systemverilog_class_enclosing_selection, fallback,
                    scope, parent));
            }
            output.virtual_interface = input.systemverilog_virtual_interface;
            output.interface_type = input.systemverilog_interface_type;
            output.interface_modport = input.systemverilog_interface_modport;
            output.class_scope = class_scoped_member.valid()
                ? std::string { }
                : input.systemverilog_type_scope;
            output.interface_parameter_actuals = systemverilog_hir_detail::
                systemverilog_class_parameter_actuals(
                    input, [&](const auto& span) { return source(span); },
                    [&](const auto& type, const auto& span) {
                        return type_reference(type, span, scope, parent);
                    },
                    [&](const auto& value) {
                        return expression(value, scope, parent);
                    });
            output.systemverilog_net_type = input.systemverilog_net_type;
            output.net_type_kind = input.systemverilog_net_type_kind;
            output.systemverilog_interconnect
                = input.systemverilog_interconnect;
            output.systemverilog_resolution_function
                = input.systemverilog_resolution_function;
            output.signed_value = !resolved_named_type && input.is_signed;
            output.executable_width = resolved_named_type
                ? std::optional<std::uint64_t> { }
                : input.width();
            // A named type is 4-state when the type it names is (IEEE
            // 1800-2023 6.18, 6.19).
            output.four_state = resolved_named_type
                ? sv::named_type_four_state(output, hir_)
                : input.domain == frontend::ValueDomain::Logic4
                    || input.domain == frontend::ValueDomain::Integer;
            if (!resolved_named_type) {
                if (input.packed_range) {
                    output.packed_range = sv::PackedRange {
                        input.packed_range->left,
                        input.packed_range->right,
                        std::nullopt,
                        std::nullopt,
                        input.packed_range->descending,
                        source(fallback)
                    };
                } else if (input.packed_range_expression) {
                    const auto& range = *input.packed_range_expression;
                    output.packed_range = sv::PackedRange {
                        std::nullopt,
                        std::nullopt,
                        expression(range.left, scope, parent),
                        expression(range.right, scope, parent),
                        range.descending.value_or(true),
                        source(range.span)
                    };
                }
                if (input.systemverilog_packed_dimensions.size() > 1U) {
                    for (const auto& range :
                        input.systemverilog_packed_dimensions) {
                        output.packed_dimensions.push_back({
                            std::nullopt,
                            std::nullopt,
                            expression(range.left, scope, parent),
                            expression(range.right, scope, parent),
                            range.descending.value_or(true),
                            source(range.span)
                        });
                    }
                }
            }
            for (const auto& range :
                input.systemverilog_interface_array_dimensions) {
                output.unpacked_dimensions.push_back({
                    std::nullopt,
                    std::nullopt,
                    expression(range.left, scope, parent),
                    expression(range.right, scope, parent),
                    range.descending.value_or(true),
                    source(range.span)
                });
            }
            if (input.systemverilog_container) {
                const auto& container = *input.systemverilog_container;
                output.container_form = type_form;
                output.queue_maximum = container.queue_maximum
                    ? expression(*container.queue_maximum, scope, parent)
                    : std::nullopt;
                if (container.associative_index_type) {
                    auto index_type = type_reference(
                        *container.associative_index_type, container.span,
                        scope, parent);
                    systemverilog_hir_detail::inherit_named_systemverilog_type_shape(index_type, hir_);
                    output.associative_index = index_type.target;
                    output.associative_index_metadata
                        = sv::make_associative_index_metadata(index_type);
                }
                for (const auto& range : container.static_range_expressions) {
                    output.unpacked_dimensions.push_back({ std::nullopt,
                        std::nullopt,
                        expression(range.left, scope, parent),
                        expression(range.right, scope, parent),
                        range.descending.value_or(true),
                        source(range.span) });
                }
                if (container.static_range_expressions.empty()
                    && container.static_range) {
                    output.unpacked_dimensions.push_back({ container.static_range->left,
                        container.static_range->right,
                        std::nullopt,
                        std::nullopt,
                        container.static_range->descending,
                        source(container.span) });
                }
                for (const auto& element : container.element_types) {
                    output.container_element_types.push_back(type_reference(
                        element, container.span, scope, parent));
                }
            }
            // An anonymous structure or union of a block-local declaration
            // is a type of its own, as at module level (IEEE 1800-2017
            // 7.2, 7.3); its members name its fields.
            const auto aggregate_form = output.value_form.value_or(
                sv::TypeForm::unresolved);
            if (input.named_type.empty() && !input.packed_members.empty()
                && !input.systemverilog_container
                && (aggregate_form == sv::TypeForm::packed_structure
                    || aggregate_form == sv::TypeForm::packed_union
                    || aggregate_form == sv::TypeForm::tagged_union
                    || aggregate_form == sv::TypeForm::unpacked_structure
                    || aggregate_form == sv::TypeForm::unpacked_union)) {
                const auto signature = systemverilog_hir_detail::
                    anonymous_aggregate_signature(input, scope);
                if (signature) {
                    if (const auto existing
                        = anonymous_aggregate_types_.find(*signature);
                        existing != anonymous_aggregate_types_.end()) {
                        output.target.target = existing->second;
                        if (input.systemverilog_type_of) {
                            output.type_of = expression(
                                *input.systemverilog_type_of, scope, parent);
                        }
                        return output;
                    }
                }
                const auto type_source = output.target.source;
                const auto type_origin = origin(
                    type_source, parent,
                    "anonymous SystemVerilog aggregate type");
                // An anonymous type has no name: it is an implicit type that
                // is reached by its id only.
                const auto base = output;
                const auto type_id = model_.add_type(scope,
                    semantic::TypeKind::implicit, std::string { },
                    base.target,
                    type_source, type_origin);
                output.target.target = type_id;
                sv::TypeDefinition definition;
                definition.id = type_id;
                definition.form = aggregate_form;
                definition.base = base;
                definition.source = type_source;
                definition.origin = type_origin;
                for (const auto& member : input.packed_members) {
                    frontend::Type member_type;
                    member_type.domain = member.domain;
                    member_type.spelling = member.spelling;
                    member_type.systemverilog_builtin
                        = member.systemverilog_builtin;
                    member_type.packed_range = member.packed_range;
                    member_type.is_signed = member.is_signed;
                    member_type.packed_range_expression
                        = member.packed_range_expression;
                    if (!member.nested_types.empty()) {
                        member_type = member.nested_types.front();
                    }
                    auto converted = type_reference(
                        member_type, member.span, scope, type_origin);
                    if (!converted.target.target.valid()
                        && member.nested_types.empty()) {
                        converted.target.target = find_type(
                            scope, support::scoped_name(member.spelling));
                    }
                    definition.members.push_back({ member.name,
                        support::SymbolId { },
                        std::move(converted),
                        member.lsb_offset,
                        source(member.span),
                        member.initializer
                            ? expression(
                                  *member.initializer, scope, type_origin)
                            : std::nullopt,
                        member.random });
                }
                hir_.mutable_types().push_back(std::move(definition));
                if (signature) {
                    anonymous_aggregate_types_.emplace(*signature, type_id);
                }
            }
            // `type(expression)` as a data type (IEEE 1800-2017 6.23).
            if (input.systemverilog_type_of) {
                output.type_of = expression(*input.systemverilog_type_of, scope, parent);
                // `type(this)` is the enclosing class's current
                // specialization; its operand stays in the HIR for the 8.11
                // context check (SEM-483).
                if (auto self = enclosing_class_type(
                        *input.systemverilog_type_of, scope, parent)) {
                    self->source_order = output.source_order;
                    return std::move(*self);
                }
            }
            return output;
        }

        // `type(this)` in class C (IEEE 1800-2023 6.23, 8.11, 8.25): the
        // class-handle type C #(.P1(P1), ...), each parameter of C its own
        // actual, so that in each specialization of C it names that
        // specialization. A value parameter's actual is bound to the formal's
        // declaration and a type parameter's to its type, not looked up by
        // name, so a method-local name cannot hide it. `this` is a keyword
        // (5.6.2): its spelling is lexical.
        // The operand of `type(this)`: the keyword alone (5.6.2).
        [[nodiscard]] static bool type_operand_is_this(
            const frontend::Expression& operand) noexcept
        {
            return operand.kind == frontend::ExpressionKind::Identifier
                && operand.text == "this" && operand.operands.empty()
                && operand.name_components.size() <= 1U;
        }

        [[nodiscard]] std::optional<sv::TypeReference> enclosing_class_type(
            const frontend::Expression& operand,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            if (!type_operand_is_this(operand)) {
                return std::nullopt;
            }
            for (std::optional<semantic::ScopeId> current { scope }; current;
                 current = parent_scope(*current)) {
                const auto found = symbols_.hir_class_by_scope(*current);
                if (found == systemverilog_hir_detail::
                        SystemVerilogModelSymbols::npos) {
                    continue;
                }
                const auto& owner = hir_.classes()[found];
                const auto operand_source = source(operand.span);
                sv::TypeReference self;
                self.value_form = sv::TypeForm::class_handle;
                self.class_identity = sv::class_declaration_identity(owner);
                self.target.source = operand_source;
                sv::set_type_target_identifier(self, owner.name);
                for (const auto& parameter : owner.parameters) {
                    sv::ActualAssociation actual;
                    actual.formal = parameter.name;
                    actual.source = operand_source;
                    const auto* formal = hir_.find_declaration(
                        parameter.declaration);
                    if (formal == nullptr) {
                        return std::nullopt;
                    }
                    if (parameter.type_parameter) {
                        if (!formal->declared_type) {
                            return std::nullopt;
                        }
                        actual.kind = sv::ActualKind::type;
                        sv::TypeReference bound;
                        bound.target = { *formal->declared_type,
                            operand_source, parameter.name };
                        bound.named = true;
                        actual.type = std::move(bound);
                    } else {
                        const auto [id, origin] = expression_identity(
                            owner.scope, operand_source, parent);
                        sv::Expression name;
                        name.id = id;
                        name.scope = owner.scope;
                        name.kind = sv::ExpressionKind::name;
                        name.text = parameter.name;
                        name.source = operand_source;
                        name.origin = origin;
                        name.referenced_name = sv::Name { parameter.name,
                            operand_source, parameter.declaration,
                            { parameter.declaration } };
                        hir_.mutable_expressions().push_back(std::move(name));
                        actual.expression = id;
                    }
                    self.interface_parameter_actuals.push_back(
                        std::move(actual));
                }
                return self;
            }
            return std::nullopt;
        }

        void fill_type_expressions(
            const frontend::Type& input,
            const frontend::SourceSpan& fallback,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            static_cast<void>(type_reference(input, fallback, scope, parent));
            for (const auto& member : input.packed_members) {
                if (!member.nested_types.empty()) {
                    fill_type_expressions(
                        member.nested_types.front(), member.span, scope, parent);
                } else if (member.packed_range_expression) {
                    static_cast<void>(expression(
                        member.packed_range_expression->left, scope, parent));
                    static_cast<void>(expression(
                        member.packed_range_expression->right, scope, parent));
                }
            }
        }

        [[nodiscard]] sv::Declaration* find_declaration(
            const semantic::ScopeId scope,
            const sv::DeclarationForm form,
            const std::string_view declaration_name,
            const frontend::SourceSpan& span)
        {
            const auto declaration_source = source(span);
            for (const auto id : scope_symbols_.named(
                     scope, support::systemverilog_symbol(declaration_name))) {
                auto* declaration = declaration_by_id(id);
                if (declaration != nullptr && declaration->form == form
                    && declaration->source == declaration_source) {
                    return declaration;
                }
            }
            return nullptr;
        }

        // The variables the pattern identifiers of `choice` declare (IEEE
        // 1800-2023 12.6), declared once each in `scope`.
        // Whether a case item's pattern declares an identifier (`.v`,
        // IEEE 1800-2023 12.6), at any depth.
        [[nodiscard]] static bool binds_pattern_variable(
            const frontend::Expression& choice)
        {
            return (choice.kind == frontend::ExpressionKind::Pattern
                       && choice.systemverilog_pattern
                           == frontend::SystemVerilogPatternKind::bind)
                || std::ranges::any_of(choice.operands, [](const auto& operand) {
                       return binds_pattern_variable(operand);
                   });
        }

        void pattern_variables(const frontend::Expression& choice,
            const semantic::ScopeId scope, const semantic::OriginId parent)
        {
            if (choice.kind == frontend::ExpressionKind::Pattern
                && choice.systemverilog_pattern
                    == frontend::SystemVerilogPatternKind::bind
                && !choice.text.empty()
                && scope_symbols_.named(
                       scope, support::systemverilog_symbol(choice.text))
                       .empty()) {
                const auto variable_source = source(choice.span);
                const auto variable_origin
                    = origin(variable_source, parent, choice.text);
                sv::Declaration output;
                output.id = model_.add_declaration(scope,
                    semantic::DeclarationKind::variable, choice.text,
                    variable_source, variable_origin);
                output.scope = scope;
                output.form = sv::DeclarationForm::variable;
                output.name = choice.text;
                output.lifetime = sv::Lifetime::automatic;
                output.source = variable_source;
                output.origin = variable_origin;
                output.pattern_variable = true;
                output.symbol = support::systemverilog_symbol(output.name);
                hir_.mutable_declarations().push_back(std::move(output));
            }
            // A bind may stand anywhere in the pattern: a tagged member's
            // pattern, a structure pattern's member (12.6).
            for (const auto& operand : choice.operands) {
                pattern_variables(operand, scope, parent);
            }
        }

        [[nodiscard]] semantic::DeclarationId block_variable(
            const frontend::VariableDeclaration& input,
            const semantic::ScopeId scope,
            const semantic::OriginId parent)
        {
            const auto variable_source = source(input.span);
            const auto variable_origin = origin(variable_source, parent, input.name);
            const auto declaration_id = model_.add_declaration(
                scope, semantic::DeclarationKind::variable, input.name,
                variable_source, variable_origin);
            sv::Declaration output;
            output.id = declaration_id;
            output.scope = scope;
            // A block `parameter` stays a constant a defparam can redefine
            // (IEEE 1800-2017 6.20.1, 23.10.1).
            output.form = input.systemverilog_parameter
                    && !input.type.systemverilog_container
                    && input.initializer
                ? sv::DeclarationForm::parameter
                : sv::DeclarationForm::variable;
            output.name = input.name;
            output.lifetime = input.systemverilog_automatic
                ? sv::Lifetime::automatic
                : input.systemverilog_static
                ? sv::Lifetime::static_lifetime
                : sv::Lifetime::implicit;
            output.source = variable_source;
            output.origin = variable_origin;
            output.synthesized = input.synthesized;
            output.type
                = type_reference(input.type, input.span, scope, variable_origin);
            output.declared_value = model_.add_value(
                scope,
                semantic::ValueKind::variable,
                input.name,
                output.type->target,
                variable_source,
                variable_origin);
            if (input.initializer) {
                output.initializer = expression(
                    *input.initializer, scope, variable_origin);
            }
            if (!output.symbol.valid() && !output.name.empty()) {
                output.symbol = support::systemverilog_symbol(output.name);
            }
            hir_.mutable_declarations().push_back(std::move(output));
            return declaration_id;
        }

        [[nodiscard]] semantic::StatementId statement(
            const frontend::Statement& input,
            const semantic::ScopeId enclosing_scope,
            const semantic::OriginId parent)
        {
            if (!fsim::support::stack_growth_detail::has_room()) {
                return fsim::support::with_stack(
                    [&] { return statement(input, enclosing_scope, parent); });
            }
            const auto statement_source = source(input.span);
            const auto statement_origin = origin(
                statement_source, parent,
                input.label.empty() ? "SystemVerilog statement" : input.label);
            const auto id = model_.add_statement_identity(
                enclosing_scope, statement_source, statement_origin);
            sv::Statement output;
            output.id = id;
            output.scope = enclosing_scope;
            output.kind = statement_kind(input.kind);
            output.label = input.label;
            output.source = statement_source;
            output.origin = statement_origin;
            output.source_order = input.systemverilog_source_order;
            auto child_scope = enclosing_scope;
            const bool declares_loop_variable
                = input.kind == frontend::StatementKind::Loop
                && input.loop_variable_declared
                && !input.loop_variable.empty();
            if (input.kind == frontend::StatementKind::Block
                || input.kind == frontend::StatementKind::Fork
                || declares_loop_variable
                || !input.declarations.empty()
                || !input.systemverilog_imports.empty()) {
                const auto scope_name = input.label.empty()
                    ? (input.kind == frontend::StatementKind::Fork
                              ? "<fork>"
                          : declares_loop_variable
                              ? "<loop>"
                              : "<block>")
                    : input.label;
                const auto scope_role = input.label.empty()
                    ? (input.kind == frontend::StatementKind::Fork
                              ? semantic::ScopeRole::unnamed_fork
                          : declares_loop_variable
                              ? semantic::ScopeRole::loop_parameters
                              : semantic::ScopeRole::unnamed_block)
                    : semantic::ScopeRole::named;
                child_scope = model_.add_scope(
                    scope_unit(enclosing_scope), enclosing_scope, scope_name,
                    statement_source, statement_origin, scope_role);
                output.nested_scope = child_scope;
                if (!input.systemverilog_imports.empty()) {
                    auto& imports = block_imports_[child_scope];
                    imports.reserve(input.systemverilog_imports.size());
                    for (const auto& input_import
                        : input.systemverilog_imports) {
                        sv::Import converted {
                            name(input_import.package, input_import.span,
                                child_scope,
                                input_import.systemverilog_source_order),
                            input_import.name.empty()
                                ? std::nullopt
                                : std::optional<sv::Name> { name(
                                      input_import.name, input_import.span,
                                      child_scope,
                                      input_import.systemverilog_source_order) },
                            input_import.name.empty(),
                            source(input_import.span),
                        };
                        systemverilog_hir_detail::copy_import_fields(converted, input_import);
                        imports.push_back(converted);
                        output.imports.push_back(std::move(converted));
                    }
                }
                // An inlined task call with locals carries its class's
                // typedefs (IEEE 1800-2017 8.23); declare them beside them.
                const bool task_call_scope
                    = input.kind == frontend::StatementKind::TaskCall
                    && child_scope != enclosing_scope;
                if ((input.kind == frontend::StatementKind::Block
                        || input.kind == frontend::StatementKind::Fork
                        || task_call_scope)
                    && !input.type_aliases.empty()) {
                    std::vector<std::pair<semantic::ScopeId, sv::Import>>
                        visible_imports;
                    auto import_scope = std::optional { child_scope };
                    while (import_scope) {
                        const auto found = block_imports_.find(*import_scope);
                        if (found != block_imports_.end()) {
                            for (const auto& imported : found->second) {
                                visible_imports.emplace_back(
                                    *import_scope, imported);
                            }
                        }
                        import_scope = parent_scope(*import_scope);
                    }
                    // A task call's list joins the caller's, class's and
                    // method's typedefs; the innermost of a name wins.
                    std::vector<frontend::TypeAliasDeclaration> task_aliases;
                    if (task_call_scope) {
                        for (auto index = input.type_aliases.size();
                            index != 0U; --index) {
                            const auto& alias = input.type_aliases[index - 1U];
                            if (std::ranges::none_of(task_aliases,
                                    [&](const auto& kept) {
                                        return kept.name == alias.name;
                                    })) {
                                task_aliases.push_back(alias);
                            }
                        }
                        std::ranges::reverse(task_aliases);
                    }
                    const auto aliases = task_call_scope
                        ? std::span<const frontend::TypeAliasDeclaration> {
                              task_aliases.data(), task_aliases.size() }
                        : std::span<const frontend::TypeAliasDeclaration> {
                              input.type_aliases.data(),
                              input.type_aliases.size() };
                    const auto alias_declarations
                        = type_builder_.add_statement_type_aliases(
                            aliases,
                            std::span<const std::pair<
                                semantic::ScopeId, sv::Import>> {
                                visible_imports },
                            child_scope,
                            statement_origin);
                    output.declarations.insert(
                        output.declarations.end(),
                        alias_declarations.begin(), alias_declarations.end());
                }
                // A for statement's first loop variable is the statement's
                // own (12.7.1); further ones are among its declarations. A
                // foreach statement declares each of its loop variables
                // among its declarations (12.7.3).
                const bool foreach_statement = input.foreach_collection.get().kind
                    != frontend::ExpressionKind::Invalid;
                if (declares_loop_variable && !foreach_statement) {
                    frontend::VariableDeclaration loop_variable;
                    loop_variable.name = input.loop_variable;
                    loop_variable.synthesized = input.loop_variable_synthesized;
                    // A declaration in the for initializer has automatic
                    // lifetime even inside a static callable (12.7.1).
                    loop_variable.systemverilog_automatic = true;
                    loop_variable.type = input.loop_variable_type
                        ? *input.loop_variable_type
                        : frontend::systemverilog_builtin_type(
                              frontend::ValueDomain::Integer,
                              support::SystemVerilogBuiltinType::int_type,
                              std::nullopt, true);
                    loop_variable.span = input.target.valid()
                        ? input.target.span
                        : input.span;
                    output.declarations.push_back(block_variable(
                        loop_variable, child_scope, statement_origin));
                }
                for (const auto& declaration : input.declarations) {
                    output.declarations.push_back(block_variable(
                        declaration, child_scope, statement_origin));
                }
            }
            output.assignment_kind = assignment_kind(input.assignment_kind);
            output.target = expression(input.target, child_scope, statement_origin);
            // The handle a static task is called through (8.10).
            if (input.value.marker
                    == support::ExpressionMarker::sv_static_call_selection
                && input.value.systemverilog_static_receiver) {
                output.class_receiver = expression(
                    input.value.operands.front(), child_scope, statement_origin);
            } else {
                output.value = expression(input.value, child_scope, statement_origin);
            }
            output.condition = expression(
                input.condition, child_scope, statement_origin);
            output.task = name(
                input.task_name, input.span, child_scope,
                input.systemverilog_source_order,
                systemverilog_hir_detail::systemverilog_task_scope_components(
                    input));
            output.task.selects_member = systemverilog_hir_detail::
                systemverilog_scope_selects_member(input.task_name_components);
            output.task_marker = input.task_marker;
            output.task_marker_argument = input.task_marker_argument;
            output.task_call_kind = input.task_marker
                    == support::ExpressionMarker::none
                ? systemverilog_hir_detail::systemverilog_call_kind(
                      input.task_name)
                : sv::CallKind::user;
            output.task_system_tf = output.task_call_kind == sv::CallKind::system
                ? support::system_tf_named(input.task_name)
                : support::SystemTf::none;
            // `u.t;`: the callee as a name expression of the parser's
            // components (gate BE H3).
            if (input.kind == frontend::StatementKind::TaskCall
                && output.task_call_kind == sv::CallKind::user
                && input.task_marker == support::ExpressionMarker::none
                && input.task_name_components.size() >= 2U) {
                frontend::Expression callee { frontend::ExpressionKind::Identifier,
                    input.task_name, { }, input.span };
                callee.systemverilog_source_order
                    = input.systemverilog_source_order;
                std::string spelled;
                bool scoped { };
                for (const auto& component : input.task_name_components) {
                    scoped = scoped || component.scoped;
                    spelled += (spelled.empty() ? "" : ".") + component.name;
                    for (const auto& index : component.indices) {
                        spelled += "[" + index.text + "]";
                    }
                    callee.name_components.push_back(component);
                }
                if (!scoped && spelled == input.task_name) {
                    output.task_callee
                        = expression(callee, child_scope, statement_origin);
                }
            }
            const auto implicit_class_receiver
                = bind_implicit_class_task_call(
                    output, input, child_scope, statement_origin);
            // A function called as a statement (IEEE 1800-2017 13.4.1)
            // discards its result; it lowers like `void'(f(...))`.
            const bool function_statement
                = input.kind == frontend::StatementKind::TaskCall
                && !input.task_name.empty()
                && output.task_call_kind == sv::CallKind::user
                && !output.task.overloads.empty()
                && std::ranges::all_of(output.task.overloads,
                    [&](const semantic::DeclarationId id) {
                        const auto* declaration = hir_.find_declaration(id);
                        return declaration != nullptr
                            && declaration->callable
                            && declaration->callable->function;
                    });
            if (function_statement) {
                frontend::Expression call;
                call.kind = frontend::ExpressionKind::Call;
                call.text = input.task_name;
                // The parser's identifiers (`p::f(1);`): the text is never
                // split (gate BE R5).
                call.name_components = input.task_name_components;
                call.span = input.span;
                call.systemverilog_source_order
                    = input.systemverilog_source_order;
                for (const auto& argument : input.task_arguments) {
                    call.operands.push_back(argument);
                }
                for (const auto& argument_name : input.task_argument_names) {
                    call.call_argument_names.push_back(argument_name);
                }
                output.kind = sv::StatementKind::container_method;
                output.value = expression(call, child_scope, statement_origin);
            }
            for (std::size_t index = 0; index < input.task_arguments.size(); ++index) {
                const auto& argument = input.task_arguments[index];
                sv::TaskAssociation association;
                if (index < input.task_argument_names.size()
                    && !input.task_argument_names[index].empty()) {
                    association.formal = input.task_argument_names[index];
                }
                association.actual = expression(
                    argument, child_scope, statement_origin);
                association.source = argument.valid()
                    ? source(argument.span)
                    : statement_source;
                output.task_arguments.push_back(std::move(association));
            }
            if (implicit_class_receiver) {
                output.task_arguments.insert(
                    output.task_arguments.begin(),
                    sv::TaskAssociation {
                        std::nullopt, *implicit_class_receiver,
                        statement_source
                    });
            }
            output.loop_variable = input.loop_variable;
            output.loop_variable_declared = input.loop_variable_declared;
            output.loop_initial = expression(
                input.loop_initial.get(), child_scope, statement_origin);
            output.loop_limit = expression(
                input.loop_limit.get(), child_scope, statement_origin);
            output.loop_update_target = expression(
                input.loop_update_target.get(), child_scope, statement_origin);
            for (const auto& initialization : input.loop_initializations) {
                output.loop_initializations.push_back(statement(
                    initialization, child_scope, statement_origin));
            }
            for (const auto& update : input.loop_updates) {
                output.loop_updates.push_back(statement(
                    update, child_scope, statement_origin));
            }
            output.loop_descending = input.loop_descending;
            output.loop_limit_exclusive = input.loop_limit_exclusive;
            output.loop_repeat = input.loop_repeat;
            output.loop_runtime = input.loop_runtime;
            output.loop_post_test = input.loop_post_test;
            output.fork_join = fork_join_kind(input.fork_join_kind);
            output.fork_isolate_register_frame
                = input.fork_isolate_register_frame;
            output.fork_detached = input.fork_detached;
            output.assignment_control = assignment_control(
                input.procedural_assignment_control);
            output.assignment_control_repeated = input.procedural_assignment_repeat;
            output.update_kind = update_kind(input.procedural_update_kind);
            output.update_operator = input.procedural_update_operator;
            if (input.delay) {
                output.delay = delay(*input.delay, child_scope, statement_origin);
            }
            output.clocking_cycle_delay = input.clocking_cycle_delay;
            output.clocking_cycle_count = expression(
                input.clocking_cycle_count.get(), child_scope, statement_origin);
            if (input.verilog_drive_strength) {
                output.drive_zero = static_cast<std::uint8_t>(
                    input.verilog_drive_strength->zero);
                output.drive_one = static_cast<std::uint8_t>(
                    input.verilog_drive_strength->one);
            }
            output.gate_primitive = input.gate_primitive;
            output.gate_driver_slot = input.gate_driver_slot;
            output.gate_driver_output = input.gate_driver_output;
            output.gate_driver_instance = input.gate_driver_instance;
            output.verilog_switch_driver = input.verilog_switch_driver;
            output.verilog_switch_bidirectional
                = input.verilog_switch_bidirectional;
            output.verilog_switch_resistive
                = input.verilog_switch_resistive;
            output.verilog_switch_source = expression(
                input.verilog_switch_source.get(),
                child_scope,
                statement_origin);
            output.verilog_switch_control = expression(
                input.verilog_switch_control.get(),
                child_scope,
                statement_origin);
            output.verilog_switch_active_high
                = input.verilog_switch_active_high;
            for (const auto& item : input.sensitivities) {
                output.sensitivities.push_back(sensitivity(
                    item, child_scope, statement_origin));
            }
            output.assertion_message = input.assertion_message;
            output.assertion_severity
                = elaboration::hir_assertion_severity(input.assertion_severity);
            output.assertion_has_pass_action = input.assertion_has_pass_action;
            output.assertion_has_failure_action = input.assertion_has_failure_action;
            output.immediate_directive = static_cast<
                sv::Statement::ImmediateDirective>(input.immediate_directive);
            output.immediate_deferred = input.immediate_deferred;
            output.foreach_collection = expression(
                input.foreach_collection.get(), child_scope, statement_origin);
            for (const auto& variable : input.foreach_variables) {
                output.foreach_variables.push_back(expression(
                    variable, child_scope, statement_origin));
            }
            if (!input.foreach_body_span.empty()) {
                output.foreach_body_source = source(input.foreach_body_span);
            }
            output.immediate_final = input.immediate_final;
            output.immediate_label = input.immediate_label;
            output.generated_role = input.generated_role;
            if (input.expect_property && expect_declarations_ != nullptr
                && *input.expect_property < expect_declarations_->size()) {
                output.expect_property = sv::ExpectPropertyReference {
                    expect_container_, *input.expect_property };
                expect_property_scopes_.insert_or_assign(
                    &(*expect_declarations_)[*input.expect_property],
                    enclosing_scope);
            }
            output.output_text = input.output_text;
            output.output_generated_text = static_cast<sv::GeneratedTextKind>(
                input.output_generated_text);
            if (input.sva_marker) {
                const auto& marker = *input.sva_marker;
                sv::SvaMarker projected;
                projected.kind = marker.kind;
                projected.outcome = marker.outcome;
                projected.directive = marker.directive;
                projected.slot = marker.slot;
                projected.name = marker.name;
                for (const auto& action : marker.actions) {
                    projected.actions.push_back({ action.report,
                        elaboration::hir_assertion_severity(action.severity),
                        action.newline, action.text, source(action.span),
                        static_cast<sv::GeneratedTextKind>(
                            action.generated_text) });
                }
                output.sva_marker = std::move(projected);
            }
            output.output_newline = input.output_newline;
            output.output_postponed = input.output_postponed;
            if (input.output_format) {
                output.output_format
                    = elaboration::hir_output_format(*input.output_format);
            }
            output.output_prefix = input.output_prefix;
            output.output_suffix = input.output_suffix;
            output.output_suppress_leading_zero = input.output_suppress_leading_zero;
            output.output_minimum_width = input.output_minimum_width;
            output.output_precision = input.output_precision;
            output.output_left_justify = input.output_left_justify;
            output.output_zero_pad = input.output_zero_pad;
            output.output_monitor = input.output_monitor;
            output.monitor_enabled = input.monitor_enabled;
            output.file_handle = expression(
                input.file_handle.get(), child_scope, statement_origin);
            output.memory_hex = input.memory_hex;
            output.memory_write = input.memory_write;
            for (const auto& item : input.output_values) {
                const auto value = expression(
                    item.value, child_scope, statement_origin);
                if (value
                    || item.format == frontend::OutputFormat::Hierarchy
                    || item.format == frontend::OutputFormat::Library
                    || item.format == frontend::OutputFormat::Time) {
                    output.output_values.push_back({ value,
                        elaboration::hir_output_format(item.format),
                        item.prefix,
                        item.suppress_leading_zero,
                        item.minimum_width,
                        item.left_justify,
                        item.zero_pad,
                        item.precision });
                }
            }
            output.output_trailing_text = input.output_trailing_text;
            for (const auto& argument : input.output_arguments) {
                // An empty argument stays in its place (37.42 detail 8).
                if (!argument.valid()) {
                    output.output_arguments.emplace_back();
                } else if (const auto value = expression(
                               argument, child_scope, statement_origin)) {
                    output.output_arguments.push_back(*value);
                }
            }
            output.output_source.assign(
                input.output_source.begin(), input.output_source.end());
            const auto transfer_type = !input.target.nominal_type.empty()
                ? input.target.nominal_type
                : input.value.nominal_type;
            if (!transfer_type.empty()
                && (input.kind == frontend::StatementKind::Assignment
                    || input.kind == frontend::StatementKind::Return)) {
                output.class_handle_transfer = true;
                output.class_handle_type = transfer_type;
            }
            for (const auto& child : input.statements) {
                output.statements.push_back(statement(
                    child, child_scope, statement_origin));
            }
            for (const auto& child : input.else_statements) {
                output.else_statements.push_back(statement(
                    child, child_scope, statement_origin));
            }
            output.case_match = case_match_kind(input.case_match_kind);
            output.matches_wildcard
                = case_match_kind(input.case_matches_wildcard);
            output.case_qualifier = case_qualifier(input.case_qualifier);
            for (const auto& alternative : input.case_alternatives) {
                sv::CaseAlternative converted;
                converted.is_default = alternative.is_default;
                converted.source = source(alternative.span);
                // A matches item's pattern identifiers are variables of a
                // scope over its pattern, guard and statement (12.6).
                auto item_scope = child_scope;
                if (input.case_match_kind == frontend::CaseMatchKind::Matches
                    && std::ranges::any_of(alternative.choices,
                        [&](const frontend::Expression& choice) {
                            return binds_pattern_variable(choice);
                        })) {
                    item_scope = model_.add_scope(scope_unit(child_scope),
                        child_scope, "<match>", converted.source,
                        statement_origin, semantic::ScopeRole::match);
                    for (const auto& choice : alternative.choices) {
                        pattern_variables(choice, item_scope, statement_origin);
                    }
                }
                for (const auto& choice : alternative.choices) {
                    if (const auto choice_id = expression(
                            choice, item_scope, statement_origin)) {
                        converted.choices.push_back(*choice_id);
                    }
                }
                for (const auto& child : alternative.statements) {
                    converted.statements.push_back(statement(
                        child, item_scope, statement_origin));
                }
                output.case_alternatives.push_back(std::move(converted));
            }
            hir_.mutable_statements().push_back(std::move(output));
            return id;
        }

        [[nodiscard]] sv::ProcessKind process_kind(
            const frontend::ProcessKind kind) const noexcept
        {
            switch (kind) {
            case frontend::ProcessKind::VerilogAlways:
                return sv::ProcessKind::always;
            case frontend::ProcessKind::SystemVerilogAlwaysFF:
                return sv::ProcessKind::always_ff;
            case frontend::ProcessKind::SystemVerilogAlwaysComb:
                return sv::ProcessKind::always_comb;
            case frontend::ProcessKind::SystemVerilogAlwaysLatch:
                return sv::ProcessKind::always_latch;
            case frontend::ProcessKind::Initial:
                return sv::ProcessKind::initial;
            case frontend::ProcessKind::Final:
                return sv::ProcessKind::final;
            case frontend::ProcessKind::VhdlProcess:
                return sv::ProcessKind::always;
            }
            return sv::ProcessKind::always;
        }

        [[nodiscard]] const sv::Declaration& existing_variable(
            const frontend::VariableDeclaration& input,
            const semantic::ScopeId scope)
        {
            auto found = find_declaration(
                scope, sv::DeclarationForm::variable, input.name, input.span);
            // A block parameter is projected as a constant of the block
            // (IEEE 1800-2017 6.20.1).
            for (const auto form : { sv::DeclarationForm::local_parameter,
                     sv::DeclarationForm::parameter }) {
                if (found == nullptr && input.systemverilog_local_parameter) {
                    found = find_declaration(
                        scope, form, input.name, input.span);
                }
            }
            if (found == nullptr) {
                throw std::logic_error { "missing SystemVerilog HIR process variable" };
            }
            return *found;
        }

        void fill_process(
            const frontend::Process& input,
            const semantic::ProcessId id,
            const std::vector<sv::ConcurrentAssertion>& assertions)
        {
            const auto& identity = model_.process_identities()[id.value()];
            sv::Process output;
            output.id = id;
            output.scope = identity.scope;
            output.kind = process_kind(input.kind);
            output.name = identity.name;
            output.source = identity.source;
            output.origin = identity.origin;
            output.concurrent_assertion
                = input.systemverilog_concurrent_assertion;
            output.synthesized = input.synthesized;
            output.declaration_initializer = input.declaration_initializer;
            output.source_order = input.systemverilog_source_order;
            if (input.body_block) {
                output.body_block = source(*input.body_block);
            }
            if (const auto directive = input.systemverilog_assertion_directive) {
                if (*directive >= assertions.size()) {
                    throw std::logic_error {
                        "SystemVerilog HIR assertion process without its "
                        "concurrent assertion statement" };
                }
                output.assertion = assertions[*directive].origin;
            }
            for (const auto& declaration : input.variables) {
                const auto* hir_declaration
                    = &existing_variable(declaration, identity.scope);
                fill_type_expressions(
                    declaration.type, declaration.span, identity.scope,
                    hir_declaration->origin);
                if (declaration.initializer) {
                    static_cast<void>(expression(
                        *declaration.initializer, identity.scope,
                        hir_declaration->origin));
                }
            }
            for (const auto& parameter : input.constants) {
                fill_parameter(parameter, identity.scope);
            }
            for (const auto& type : input.type_aliases) {
                fill_type_declaration(type, identity.scope);
            }
            for (const auto& function : input.functions) {
                fill_function(function, identity.scope);
            }
            const auto in_scope = declarations_in_scope(identity.scope);
            output.declarations.insert(
                output.declarations.end(), in_scope.begin(), in_scope.end());
            for (const auto& item : input.sensitivities) {
                output.sensitivities.push_back(sensitivity(
                    item, identity.scope, identity.origin));
            }
            for (const auto& item : input.statements) {
                output.statements.push_back(statement(
                    item, identity.scope, identity.origin));
            }
            hir_.mutable_processes().push_back(std::move(output));
        }

        void fill_parameter(
            const frontend::ParameterDeclaration& input,
            const semantic::ScopeId scope)
        {
            const auto form = input.kind == frontend::ParameterKind::Type
                ? sv::DeclarationForm::type_parameter
                : (input.local ? sv::DeclarationForm::local_parameter
                               : sv::DeclarationForm::parameter);
            auto* declaration = find_declaration(scope, form, input.name, input.span);
            if (declaration == nullptr) {
                return;
            }
            const auto declaration_origin = declaration->origin;
            fill_type_expressions(
                input.type, input.span, scope, declaration_origin);
            if (input.default_type) {
                fill_type_expressions(
                    *input.default_type, input.span, scope, declaration_origin);
            }
            if (input.kind != frontend::ParameterKind::Type) {
                static_cast<void>(expression(
                    input.default_value, scope, declaration_origin));
            }
        }

        template <typename Input>
        void fill_object(
            const Input& input,
            const semantic::ScopeId scope,
            const sv::DeclarationForm form,
            const std::optional<frontend::Expression>& initializer)
        {
            auto* declaration = find_declaration(scope, form, input.name, input.span);
            if (declaration == nullptr) {
                return;
            }
            const auto id = declaration->id;
            const auto declaration_origin = declaration->origin;
            // An object typed `type(this)` has the enclosing class's
            // handle type (6.23, 8.11), which the projection left a type
            // operator.
            if (input.type.systemverilog_type_of
                && type_operand_is_this(*input.type.systemverilog_type_of)) {
                declaration->type = type_reference(
                    input.type, input.span, scope, declaration_origin);
            } else {
                fill_type_expressions(
                    input.type, input.span, scope, declaration_origin);
            }
            if (initializer) {
                static_cast<void>(expression(
                    *initializer, scope, declaration_origin));
            }
            if constexpr (std::same_as<Input, frontend::SignalDeclaration>) {
                if (input.net_delay) {
                    const auto converted = delay(
                        *input.net_delay, scope, declaration_origin);
                    declaration_by_id(id)->delay = converted;
                }
            }
        }

        void fill_type_declaration(
            const frontend::TypeAliasDeclaration& input,
            const semantic::ScopeId scope)
        {
            auto* declaration = find_declaration(
                scope, sv::DeclarationForm::typedef_declaration,
                input.name, input.span);
            if (declaration == nullptr) {
                return;
            }
            const auto declaration_origin = declaration->origin;
            fill_type_expressions(
                input.type, input.span, scope, declaration_origin);
            for (const auto& member : input.type.packed_members) {
                if (member.initializer) {
                    static_cast<void>(expression(
                        *member.initializer, scope, declaration_origin));
                }
            }
            for (const auto& literal : input.enum_literals) {
                auto* literal_declaration = find_declaration(
                    scope, sv::DeclarationForm::enumeration_literal,
                    literal.name, literal.span);
                if (literal_declaration != nullptr) {
                    static_cast<void>(expression(
                        literal.value, scope, literal_declaration->origin));
                }
            }
        }

        void fill_function(
            const frontend::FunctionDeclaration& input,
            const semantic::ScopeId scope)
        {
            auto* declaration = find_declaration(
                scope, sv::DeclarationForm::function, input.name, input.span);
            if (declaration == nullptr || !declaration->nested_scope) {
                return;
            }
            const auto id = declaration->id;
            const auto callable_scope = *declaration->nested_scope;
            const auto callable_origin = declaration->origin;
            fill_type_expressions(
                input.return_type, input.span, scope, callable_origin);
            for (const auto& parameter : input.constants) {
                fill_parameter(parameter, callable_scope);
            }
            for (const auto& type : input.type_aliases) {
                fill_type_declaration(type, callable_scope);
            }
            for (const auto& argument : input.arguments) {
                fill_object(
                    argument, callable_scope, sv::DeclarationForm::port,
                    argument.default_value);
            }
            for (const auto& variable : input.variables) {
                fill_object(
                    variable, callable_scope, sv::DeclarationForm::variable,
                    variable.initializer);
            }
            for (const auto& nested : input.functions) {
                fill_function(nested, callable_scope);
            }
            std::vector<semantic::StatementId> statements;
            for (const auto& item : input.statements) {
                statements.push_back(statement(item, callable_scope, callable_origin));
            }
            declaration_by_id(id)->statements = std::move(statements);
        }

        void fill_task(
            const frontend::TaskDeclaration& input,
            const semantic::ScopeId scope)
        {
            auto* declaration = find_declaration(
                scope, sv::DeclarationForm::task, input.name, input.span);
            if (declaration == nullptr || !declaration->nested_scope) {
                return;
            }
            const auto id = declaration->id;
            const auto callable_scope = *declaration->nested_scope;
            const auto callable_origin = declaration->origin;
            for (const auto& argument : input.arguments) {
                fill_object(
                    argument, callable_scope, sv::DeclarationForm::port,
                    argument.default_value);
            }
            for (const auto& variable : input.variables) {
                fill_object(
                    variable, callable_scope, sv::DeclarationForm::variable,
                    variable.initializer);
            }
            std::vector<semantic::StatementId> statements;
            for (const auto& item : input.statements) {
                statements.push_back(statement(item, callable_scope, callable_origin));
            }
            declaration_by_id(id)->statements = std::move(statements);
        }

        void fill_class(
            const frontend::SystemVerilogClassDeclaration& input,
            const std::optional<semantic::ScopeId> parent_scope)
        {
            const auto input_source = source(input.span);
            // BD2 E1 R2: the first class in table order that matches: by
            // canonical identity for a top-level class, else among the
            // classes of this source (a source-keyed local map).
            const auto npos = systemverilog_hir_detail::
                SystemVerilogModelSymbols::npos;
            const std::size_t found = semantic::checked_find(
                "application_systemverilog_executable_hir.cpp:"
                "fill_class: class by source or identity",
                [&] {
                    std::size_t indexed = npos;
            if (!parent_scope) {
                if (!input.canonical_identity.empty()) {
                    indexed = symbols_.hir_class_by_identity(
                        input.canonical_identity);
                }
            } else {
                catch_up_classes_by_source();
                if (const auto same_source
                    = classes_by_source_.find(input_source.value());
                    same_source != classes_by_source_.end()) {
                    for (const auto position : same_source->second) {
                        const auto& item = hir_.classes()[position];
                        if (item.scope.valid()
                            && model_.scopes()[item.scope.value()].parent
                                == parent_scope) {
                            indexed = position;
                            break;
                        }
                    }
                }
            }
                    return indexed;
                },
                [&] {
                    // The 2ca63ec8 find_if over every class.
                    const auto old_found = std::ranges::find_if(
                        hir_.mutable_classes(),
                        [&](const sv::ClassDeclaration& item) {
                            if (parent_scope && item.source == input_source
                                && item.scope.valid()
                                && model_.scopes()[item.scope.value()].parent
                                    == parent_scope) {
                                return true;
                            }
                            return !parent_scope
                                && !input.canonical_identity.empty()
                                && item.canonical_identity
                                    == input.canonical_identity;
                        });
                    return old_found == hir_.mutable_classes().end()
                        ? npos
                        : static_cast<std::size_t>(std::distance(
                              hir_.mutable_classes().begin(), old_found));
                });
            if (found == npos)
                return;
            const auto class_scope = hir_.classes()[found].scope;
            for (const auto& method : input.methods) {
                if (method.kind
                    == frontend::SystemVerilogClassMethodKind::Task) {
                    fill_task(
                        systemverilog_hir_detail::class_task(method),
                        class_scope);
                } else {
                    fill_function(
                        systemverilog_hir_detail::class_function(method),
                        class_scope);
                }
            }
            fill_classes(input.nested_classes, class_scope);
        }

        void fill_classes(
            const std::vector<frontend::SystemVerilogClassDeclaration>& inputs,
            const std::optional<semantic::ScopeId> parent_scope)
        {
            for (const auto& input : inputs)
                fill_class(input, parent_scope);
        }

        // The gate, switch, pull and UDP instances of a scope in source order
        // (IEEE 1800-2023 28, 29, 37.35). A UDP entry refers to its Instance
        // record.
        void fill_primitives(
            const std::vector<frontend::VerilogPrimitiveInstance>& inputs,
            const std::vector<frontend::Instance>& instances,
            const std::vector<semantic::InstanceId>& instance_ids,
            const semantic::ScopeId scope,
            const semantic::OriginId parent_origin,
            std::vector<sv::PrimitiveInstance>& outputs)
        {
            std::vector<std::pair<std::uint64_t, sv::PrimitiveInstance>>
                entries;
            for (const auto& input : inputs) {
                sv::PrimitiveInstance output;
                switch (input.kind) {
                case frontend::VerilogPrimitiveClass::Gate:
                    output.kind = sv::PrimitiveKind::gate;
                    break;
                case frontend::VerilogPrimitiveClass::Switch:
                    output.kind = sv::PrimitiveKind::switch_device;
                    break;
                case frontend::VerilogPrimitiveClass::Pull:
                    output.kind = sv::PrimitiveKind::pull;
                    break;
                }
                output.keyword = input.keyword;
                output.name = input.name;
                output.array_member = input.array_member;
                output.array_index = input.array_index;
                output.array_left = input.array_left;
                output.array_right = input.array_right;
                for (const auto& terminal : input.terminals) {
                    sv::PrimitiveTerminal converted;
                    switch (terminal.direction) {
                    case frontend::VerilogPrimitiveTerminalDirection::Output:
                        converted.direction
                            = sv::PrimitiveTerminalDirection::output;
                        break;
                    case frontend::VerilogPrimitiveTerminalDirection::Inout:
                        converted.direction
                            = sv::PrimitiveTerminalDirection::inout;
                        break;
                    case frontend::VerilogPrimitiveTerminalDirection::Input:
                        converted.direction
                            = sv::PrimitiveTerminalDirection::input;
                        break;
                    }
                    converted.expression
                        = expression(terminal.expression, scope, parent_origin);
                    output.terminals.push_back(std::move(converted));
                }
                if (input.delay) {
                    output.delay = delay(*input.delay, scope, parent_origin);
                }
                if (input.drive_strength) {
                    output.drive_zero = static_cast<std::uint8_t>(
                        input.drive_strength->zero);
                    output.drive_one = static_cast<std::uint8_t>(
                        input.drive_strength->one);
                }
                output.source = source(input.span);
                entries.emplace_back(
                    input.span.begin.offset, std::move(output));
            }
            for (std::size_t index = 0U;
                 index < instances.size() && index < instance_ids.size();
                 ++index) {
                const auto& instance = instances[index];
                if (!instance.udp_instance) {
                    continue;
                }
                sv::PrimitiveInstance output;
                output.kind = sv::PrimitiveKind::udp;
                output.keyword = instance.unit_name;
                output.name = instance.anonymous ? std::string { }
                                                 : instance.name;
                output.udp_instance = instance_ids[index];
                output.source = source(instance.span);
                entries.emplace_back(
                    instance.span.begin.offset, std::move(output));
            }
            std::ranges::stable_sort(
                entries, {}, &std::pair<std::uint64_t,
                    sv::PrimitiveInstance>::first);
            for (auto& entry : entries) {
                outputs.push_back(std::move(entry.second));
            }
        }

        // A property or sequence expression tree with its expressions
        // resolved in `scope` (IEEE 1800-2023 37.50-37.54).
        sv::AssertionTree assertion_tree(
            const frontend::SystemVerilogAssertionTree& declared,
            const semantic::ScopeId scope, const semantic::OriginId origin)
        {
            sv::AssertionTree tree;
            const auto operand
                = [&](const frontend::SystemVerilogAssertionTreeOperand& input) {
                      sv::AssertionTreeOperand output;
                      output.node = input.node;
                      if (input.expression) {
                          output.expression
                              = expression(*input.expression, scope, origin);
                      }
                      for (const auto& item : input.match_items) {
                          output.match_items.push_back(
                              statement(item, scope, origin));
                      }
                      output.strong = input.strong;
                      return output;
                  };
            for (const auto& input : declared.nodes) {
                sv::AssertionTreeNode output;
                output.kind = static_cast<sv::AssertionTreeNode::Kind>(input.kind);
                output.op = static_cast<sv::AssertionOperator>(input.op);
                output.strong = input.strong;
                output.sequence = input.sequence;
                output.instance = input.instance;
                output.default_item = input.default_item;
                for (const auto& item : input.clock_events) {
                    output.clock_events.push_back(
                        sensitivity(item, scope, origin));
                }
                output.source = source(input.span);
                for (const auto& item : input.operands) {
                    output.operands.push_back(operand(item));
                }
                tree.nodes.push_back(std::move(output));
            }
            tree.root = operand(declared.root);
            for (const auto& value : declared.formal_defaults) {
                tree.formal_defaults.push_back(value
                        ? expression(*value, scope, origin)
                        : std::optional<semantic::ExpressionId> { });
            }
            return tree;
        }

        // The clocking events and the disable condition of a property or
        // sequence declaration (IEEE 1800-2023 37.50).
        void fill_assertion_declaration(
            const frontend::SystemVerilogAssertionDeclaration& declared,
            sv::AssertionDeclaration& converted,
            const semantic::ScopeId scope)
        {
            if (declared.clock && converted.clock) {
                for (const auto& item : declared.clock->events) {
                    converted.clock->events.push_back(sensitivity(
                        item, scope, converted.origin));
                }
            }
            if (declared.disable && converted.disable
                && declared.disable->condition) {
                converted.disable->condition = expression(
                    *declared.disable->condition, scope, converted.origin);
            }
            if (declared.tree) {
                converted.tree
                    = assertion_tree(*declared.tree, scope, converted.origin);
            }
        }

        // The action statements and the inferred clock events of an
        // assertion statement (IEEE 1800-2023 37.50).
        void fill_concurrent_assertion(
            const frontend::SystemVerilogConcurrentAssertion& declared,
            sv::ConcurrentAssertion& converted,
            const semantic::ScopeId scope)
        {
            for (const auto& action : declared.pass_action_statements) {
                converted.pass_statements.push_back(statement(
                    action, scope, converted.origin));
            }
            for (const auto& action : declared.failure_action_statements) {
                converted.failure_statements.push_back(statement(
                    action, scope, converted.origin));
            }
            for (const auto& item : declared.procedural_clock_events) {
                converted.inferred_clock_events.push_back(sensitivity(
                    item, scope, converted.origin));
            }
            if (declared.property_instance) {
                converted.property_instance = assertion_tree(
                    *declared.property_instance, scope, converted.origin);
            }
            // An inline cover sequence holds its own clock and disable
            // condition (16.14.3).
            if (declared.inline_sequence) {
                const auto& inline_sequence = *declared.inline_sequence;
                if (inline_sequence.clock) {
                    for (const auto& item : inline_sequence.clock->events) {
                        converted.inline_clock_events.push_back(sensitivity(
                            item, scope, converted.origin));
                    }
                }
                if (inline_sequence.disable
                    && inline_sequence.disable->condition) {
                    converted.inline_disable_condition = expression(
                        *inline_sequence.disable->condition, scope,
                        converted.origin);
                }
                if (inline_sequence.tree) {
                    converted.inline_tree = assertion_tree(
                        *inline_sequence.tree, scope, converted.origin);
                }
            }
        }

        void fill_generate_body(
            const frontend::GenerateBody& input,
            sv::GenerateRegion& output)
        {
            const ExpectDeclarationsScope expect_declarations { *this,
                input.systemverilog_assertion_declarations, output.scope };
            for (const auto& parameter : input.constants) {
                fill_parameter(parameter, output.scope);
            }
            for (const auto& type : input.type_aliases) {
                fill_type_declaration(type, output.scope);
            }
            for (const auto& signal : input.signals) {
                fill_object(
                    signal, output.scope,
                    signal.is_port ? sv::DeclarationForm::port
                                   : sv::DeclarationForm::net,
                    signal.default_value);
            }
            for (const auto& variable : input.variables) {
                fill_object(
                    variable, output.scope, sv::DeclarationForm::variable,
                    variable.initializer);
            }
            for (const auto& function : input.functions) {
                fill_function(function, output.scope);
            }
            for (const auto& task : input.tasks) {
                fill_task(task, output.scope);
            }
            fill_classes(input.systemverilog_classes, output.scope);
            for (std::size_t index = 0;
                index < input.processes.size() && index < output.processes.size();
                ++index) {
                fill_process(input.processes[index], output.processes[index],
                    output.concurrent_assertions);
            }
            for (const auto& item : input.concurrent_statements) {
                output.concurrent_statements.push_back(statement(
                    item, output.scope, output.origin));
            }
            fill_primitives(
                input.verilog_primitives, input.instances, output.instances,
                output.scope, output.origin, output.primitives);
            for (std::size_t index = 0;
                index < input.systemverilog_assertion_declarations.size()
                && index < output.assertion_declarations.size();
                ++index) {
                const auto& declared
                    = input.systemverilog_assertion_declarations[index];
                const auto expect_scope
                    = expect_property_scopes_.find(&declared);
                fill_assertion_declaration(declared,
                    output.assertion_declarations[index],
                    expect_scope != expect_property_scopes_.end()
                        ? expect_scope->second
                        : output.scope);
            }
            for (std::size_t index = 0;
                index < input.published_concurrent_assertions.size()
                && index < output.concurrent_assertions.size();
                ++index) {
                fill_concurrent_assertion(
                    input.published_concurrent_assertions[index],
                    output.concurrent_assertions[index], output.scope);
            }
            for (const auto& nested_input : input.generate_regions) {
                const auto nested_source = source(nested_input.span);
                const auto nested = std::ranges::find_if(
                    output.nested, [&](const sv::GenerateRegion& candidate) {
                        return candidate.source == nested_source;
                    });
                if (nested != output.nested.end()) {
                    fill_generate(nested_input, *nested);
                }
            }
        }

        void fill_generate(
            const frontend::GenerateRegion& input,
            sv::GenerateRegion& output)
        {
            static_cast<void>(expression(
                input.initial, output.scope, output.origin));
            static_cast<void>(expression(
                input.condition, output.scope, output.origin));
            static_cast<void>(expression(
                input.iteration, output.scope, output.origin));
            fill_generate_body(input.then_body, output);
            std::size_t nested_index = input.then_body.generate_regions.size();
            if (!input.else_scope.empty()
                || !input.else_body.constants.empty()
                || !input.else_body.type_aliases.empty()
                || !input.else_body.signals.empty()
                || !input.else_body.variables.empty()
                || !input.else_body.functions.empty()
                || !input.else_body.tasks.empty()
                || !input.else_body.systemverilog_aliases.empty()
                || !input.else_body.systemverilog_lets.empty()
                || !input.else_body.systemverilog_classes.empty()
                || !input.else_body.processes.empty()
                || !input.else_body.concurrent_statements.empty()
                || !input.else_body.instances.empty()
                || !input.else_body.generate_regions.empty()) {
                if (nested_index < output.nested.size()) {
                    fill_generate_body(input.else_body, output.nested[nested_index]);
                }
                ++nested_index;
            }
            for (std::size_t alternative_index = 0U;
                 alternative_index < input.alternatives.size();
                 ++alternative_index) {
                const auto& alternative
                    = input.alternatives[alternative_index];
                if (alternative_index >= output.alternatives.size()) {
                    ++nested_index;
                    continue;
                }
                auto& converted = output.alternatives[alternative_index];
                converted.source = source(alternative.span);
                converted.label = alternative.scope;
                converted.is_default = alternative.is_default;
                converted.choices.clear();
                for (const auto& choice : alternative.choices) {
                    const auto left = expression(
                        choice.left, output.scope, output.origin);
                    if (!left) {
                        continue;
                    }
                    sv::GenerateChoice converted_choice;
                    converted_choice.left = *left;
                    converted_choice.descending = choice.descending;
                    converted_choice.source = source(choice.span);
                    if (choice.right) {
                        converted_choice.right = expression(
                            *choice.right, output.scope, output.origin);
                    }
                    converted.choices.push_back(std::move(converted_choice));
                }
                if (nested_index < output.nested.size()) {
                    converted.scope = output.nested[nested_index].scope;
                    converted.alternative_discriminator
                        = output.nested[nested_index]
                              .alternative_discriminator;
                    fill_generate_body(
                        alternative.body, output.nested[nested_index]);
                    converted.class_declarations
                        = output.nested[nested_index].class_declarations;
                }
                ++nested_index;
            }
        }

        void fill_unit(
            const frontend::DesignUnit& input,
            sv::Unit& output)
        {
            const ExpectDeclarationsScope expect_declarations { *this,
                input.systemverilog_assertion_declarations, output.scope };
            for (std::size_t index = 0;
                index < input.systemverilog_aliases.size()
                && index < output.aliases.size();
                ++index) {
                const auto& input_alias = input.systemverilog_aliases[index];
                auto& alias = output.aliases[index];
                alias.terminals.clear();
                for (const auto& terminal : input_alias.terminals) {
                    if (const auto id = expression(
                            terminal, output.scope, alias.origin)) {
                        alias.terminals.push_back(*id);
                    }
                }
            }
            for (std::size_t index = 0;
                index < input.systemverilog_lets.size()
                && index < output.lets.size();
                ++index) {
                const auto& input_let = input.systemverilog_lets[index];
                auto& let = output.lets[index];
                for (std::size_t port_index = 0;
                    port_index < input_let.ports.size()
                    && port_index < let.ports.size();
                    ++port_index) {
                    const auto& input_port = input_let.ports[port_index];
                    auto& port = let.ports[port_index];
                    if (input_port.type) {
                        port.type = type_reference(
                            *input_port.type, input_port.span,
                            output.scope, let.origin);
                    }
                    if (input_port.default_value) {
                        port.default_value = expression(
                            *input_port.default_value,
                            output.scope, let.origin);
                    }
                }
                if (const auto id = expression(
                        input_let.expression, output.scope, let.origin)) {
                    let.expression = *id;
                }
            }
            for (const auto& parameter : input.parameters) {
                fill_parameter(parameter, output.scope);
            }
            for (const auto& type : input.type_aliases) {
                fill_type_declaration(type, output.scope);
            }
            for (const auto& port : input.ports) {
                fill_object(
                    port, output.scope, sv::DeclarationForm::port,
                    port.default_value);
            }
            for (const auto& signal : input.signals) {
                fill_object(
                    signal, output.scope,
                    signal.is_port ? sv::DeclarationForm::port
                                   : sv::DeclarationForm::net,
                    signal.default_value);
            }
            for (const auto& variable : input.variables) {
                fill_object(
                    variable, output.scope, sv::DeclarationForm::variable,
                    variable.initializer);
            }
            for (const auto& function : input.functions) {
                fill_function(function, output.scope);
            }
            for (const auto& task : input.tasks) {
                fill_task(task, output.scope);
            }
            fill_classes(input.systemverilog_classes, output.scope);
            for (std::size_t index = 0;
                index < input.processes.size() && index < output.processes.size();
                ++index) {
                fill_process(input.processes[index], output.processes[index],
                    output.concurrent_assertions);
            }
            for (const auto& item : input.concurrent_statements) {
                output.concurrent_statements.push_back(statement(
                    item, output.scope, output.origin));
            }
            fill_primitives(
                input.verilog_primitives, input.instances, output.instances,
                output.scope, output.origin, output.primitives);
            for (std::size_t index = 0;
                index < input.generate_regions.size()
                && index < output.generates.size();
                ++index) {
                fill_generate(input.generate_regions[index], output.generates[index]);
            }
            // Assertion parts the VPI publishes (IEEE 1800-2023 37.50):
            // clocking events, disable conditions and action statements.
            // Done last so the process statements claim their expressions
            // first.
            for (std::size_t index = 0;
                index < input.systemverilog_assertion_declarations.size()
                && index < output.assertion_declarations.size();
                ++index) {
                const auto& declared
                    = input.systemverilog_assertion_declarations[index];
                const auto expect_scope
                    = expect_property_scopes_.find(&declared);
                fill_assertion_declaration(declared,
                    output.assertion_declarations[index],
                    expect_scope != expect_property_scopes_.end()
                        ? expect_scope->second
                        : output.scope);
            }
            for (std::size_t index = 0;
                index < input.systemverilog_concurrent_assertions.size()
                && index < output.concurrent_assertions.size();
                ++index) {
                const auto& declared
                    = input.systemverilog_concurrent_assertions[index];
                fill_concurrent_assertion(
                    declared, output.concurrent_assertions[index], output.scope);
            }
        }

        void resolve_expression_names()
        {
            // The generate regions are complete now.
            genvar_scopes_.reset();
            for (auto& item : hir_.mutable_expressions()) {
                if (!item.referenced_name || item.referenced_name->class_scoped) {
                    // `C::T` resolved through the class's scope (8.23,
                    // 8.25.1) when the builder made it.
                    continue;
                }
                auto& name = *item.referenced_name;
                if (!name.symbol.valid()) {
                    name.symbol = support::systemverilog_symbol(name.spelling);
                }
                name.selected.reset();
                name.overloads.clear();
                const auto lookup_symbol
                    = systemverilog_hir_detail::systemverilog_lookup_symbol(name);
                auto visible_scope = std::optional<semantic::ScopeId> { item.scope };
                while (visible_scope) {
                    const auto named = scope_symbols_.named(*visible_scope, lookup_symbol);
                    name.overloads.insert(
                        name.overloads.end(), named.begin(), named.end());
                    if (!name.overloads.empty()) {
                        break;
                    }
                    // A loop-generate genvar hides outer declarations of its
                    // name (IEEE 1800-2017 27.4).
                    if (genvar_scope(*visible_scope, lookup_symbol)) {
                        break;
                    }
                    // A class scope holds the parameters it inherits before
                    // the enclosing scope is searched (IEEE 1800-2023 8.13,
                    // 8.15).
                    if (const auto inherited
                        = type_builder_.find_inherited_class_constant(
                            *visible_scope, lookup_symbol)) {
                        name.overloads.push_back(*inherited);
                        break;
                    }
                    if (append_imported_name_candidates(
                            name, *visible_scope, name.source_order)) {
                        break;
                    }
                    visible_scope = parent_scope(*visible_scope);
                }
                if (name.overloads.size() == 1) {
                    name.selected = name.overloads.front();
                }
            }
        }

        [[nodiscard]] std::span<const semantic::DeclarationId>
        declarations_in_scope(const semantic::ScopeId scope)
        {
            return scope_symbols_.in_scope(scope);
        }

        [[nodiscard]] sv::Declaration* declaration_by_id(
            const semantic::DeclarationId id)
        {
            return scope_symbols_.by_id(id);
        }

        // The interned name of a scope (IEEE 1800-2023 5.6), once per scope;
        // no symbol for an unnamed one.
        [[nodiscard]] support::SymbolId scope_symbol(const semantic::ScopeId scope)
        {
            if (scope_symbols_by_id_.size() <= scope.value()) {
                scope_symbols_by_id_.resize(model_.scopes().size());
            }
            auto& symbol = scope_symbols_by_id_.at(scope.value());
            if (!symbol.valid()) {
                const auto& name = model_.scopes()[scope.value()].name;
                if (!name.empty()) {
                    symbol = support::systemverilog_symbol(name);
                }
            }
            return symbol;
        }

        [[nodiscard]] support::SymbolId unit_symbol(const sv::Unit& unit) const
        {
            return scope_symbols_.unit_symbol(unit);
        }

        semantic::Model& model_;
        sv::Hir& hir_;
        systemverilog_hir_detail::SystemVerilogHirBuilder& type_builder_;
        mutable systemverilog_hir_detail::SystemVerilogScopeSymbols scope_symbols_ { hir_ };
        mutable systemverilog_hir_detail::SystemVerilogModelSymbols model_symbols_ { model_, hir_ };
        std::vector<support::SymbolId> scope_symbols_by_id_;
        std::map<semantic::ScopeId, std::vector<sv::Import>> block_imports_;
        // The assertion declarations of the unit or generate block whose
        // procedures and tasks are being converted, and the scope each
        // expect statement's property spec reads its names in: the scope
        // that holds the statement (IEEE 1800-2023 16.17, 37.73).
        const std::vector<frontend::SystemVerilogAssertionDeclaration>*
            expect_declarations_ { };
        semantic::ScopeId expect_container_;
        class ExpectDeclarationsScope {
        public:
            ExpectDeclarationsScope(SystemVerilogExecutableBuilder& builder,
                const std::vector<frontend::SystemVerilogAssertionDeclaration>&
                    declarations,
                const semantic::ScopeId container) noexcept
                : builder_(builder)
                , saved_(std::exchange(
                      builder.expect_declarations_, &declarations))
                , saved_container_(
                      std::exchange(builder.expect_container_, container))
            {
            }
            ExpectDeclarationsScope(const ExpectDeclarationsScope&) = delete;
            ExpectDeclarationsScope& operator=(
                const ExpectDeclarationsScope&) = delete;
            ~ExpectDeclarationsScope()
            {
                builder_.expect_declarations_ = saved_;
                builder_.expect_container_ = saved_container_;
            }

        private:
            SystemVerilogExecutableBuilder& builder_;
            const std::vector<frontend::SystemVerilogAssertionDeclaration>*
                saved_;
            semantic::ScopeId saved_container_;
        };
        std::unordered_map<const frontend::SystemVerilogAssertionDeclaration*,
            semantic::ScopeId>
            expect_property_scopes_;
        std::unordered_map<std::string, semantic::TypeId>
            anonymous_aggregate_types_;
        std::optional<std::map<semantic::ScopeId, support::SymbolId>> genvar_scopes_;
        std::set<std::uint32_t> claimed_expressions_;
        std::optional<ExpressionCandidateIndex> expression_identity_candidate_index_;
        std::optional<ExpressionCandidateIndex> hir_expression_candidate_index_;
        // BD2 E1 R2 (W5): the HIR unit and class indexes, extended over the
        // records appended since the last call, and the classes by source.
        mutable systemverilog_hir_detail::SystemVerilogModelSymbols symbols_ {
            model_, hir_
        };
        std::size_t classes_by_source_indexed_ { };
        std::unordered_map<std::uint32_t, std::vector<std::size_t>>
            classes_by_source_;
        void catch_up_classes_by_source()
        {
            const auto& classes = hir_.classes();
            if (classes.size() < classes_by_source_indexed_) {
                classes_by_source_.clear();
                classes_by_source_indexed_ = 0U;
            }
            for (; classes_by_source_indexed_ < classes.size();
                ++classes_by_source_indexed_) {
                classes_by_source_[classes[classes_by_source_indexed_]
                                       .source.value()]
                    .push_back(classes_by_source_indexed_);
            }
        }
    };

} // namespace

void complete_systemverilog_executable_hir(
    const frontend::ParsedDesign& parsed,
    semantic::Model& semantics,
    semantic::sv::Hir& hir,
    systemverilog_hir_detail::SystemVerilogHirBuilder& type_builder)
{
    SystemVerilogExecutableBuilder builder { semantics, hir, type_builder };
    builder.add_design(parsed);
}

} // namespace fsim::app::application_detail
