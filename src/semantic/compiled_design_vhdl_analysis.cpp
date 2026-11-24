// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis.hpp"

#include "compiled_design_vhdl_analysis_internal.hpp"
#include "compiled_design_vhdl_instantiation.hpp"
#include "compiled_design_vhdl_typing_internal.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <string>
#include <utility>
#include <vector>

namespace fsim::semantic {


namespace {

/// The generic declarations (by id value) of the local interface lists of a
/// unit whose interface packages get a formal copy besides an entity's
/// (6.5.5): the generic clauses of the component declarations of its items
/// (6.8) and of the block headers of its block statements at any depth
/// (11.2), each the declarations of the block's own region the header
/// declares.
[[nodiscard]] std::unordered_set<std::uint32_t> local_interface_generics(
    const CompiledDesign& design, const vhdl::Unit* const unit,
    const CompiledVhdlUnitItems& items)
{
    std::unordered_set<std::uint32_t> result;
    for (const auto position : items.declarations) {
        const auto& declaration = design.vhdl_hir.declarations()[position];
        if (declaration.component) {
            for (const auto generic : declaration.component->generics) {
                result.insert(generic.value());
            }
        }
    }
    if (unit == nullptr) {
        return result;
    }
    std::vector<const vhdl::GenerateRegion*> pending;
    for (const auto& region : unit->generates) {
        pending.push_back(&region);
    }
    while (!pending.empty()) {
        const auto* const region = pending.back();
        pending.pop_back();
        if (region->kind == vhdl::GenerateKind::block) {
            for (const auto id : region->declarations) {
                const auto* const declaration = design.vhdl_hir.find_declaration(id);
                if (declaration != nullptr && declaration->scope == region->scope
                    && vhdl::is_generic_formal(declaration->form)) {
                    result.insert(id.value());
                }
            }
        }
        for (const auto& nested : region->nested) {
            pending.push_back(&nested);
        }
    }
    return result;
}

/// An interface package of an entity's, a component's or a block header's
/// generic clause (6.5.5, 11.2) whose formal copy is not made yet: its
/// actual is bound when the design is elaborated, so its region is a copy
/// of the template's with the open formals kept (Analysis::instantiate).
[[nodiscard]] bool open_interface_package(const vhdl::Unit& unit,
    const vhdl::Declaration& declaration,
    const std::unordered_set<std::uint32_t>& local_generics)
{
    return declaration.form == vhdl::DeclarationForm::generic_package && declaration.package
        && !declaration.nested_scope
        && ((unit.kind == vhdl::UnitKind::entity && declaration.scope == unit.scope)
            || local_generics.contains(declaration.id.value()));
}

} // namespace

namespace {

using namespace vhdl_names;

diagnostic::SourceSpan to_span(const Model& model, const SourceSpanId id)
{
    diagnostic::SourceSpan span;
    if (const auto* const found = find_source_span(model, id); found != nullptr) {
        span.path = found->logical_name;
        span.begin = { found->begin.line, found->begin.column, found->begin.offset };
        span.end = { found->end.line, found->end.column, found->end.offset };
    }
    return span;
}

bool overloadable(const vhdl::Declaration& declaration)
{
    switch (declaration.form) {
    case vhdl::DeclarationForm::function:
    case vhdl::DeclarationForm::procedure:
    case vhdl::DeclarationForm::generic_function:
    case vhdl::DeclarationForm::generic_procedure:
    case vhdl::DeclarationForm::generic_function_template:
    case vhdl::DeclarationForm::generic_procedure_template:
    case vhdl::DeclarationForm::generic_function_instance:
    case vhdl::DeclarationForm::generic_procedure_instance:
    case vhdl::DeclarationForm::enumeration_literal:
        return true;
    case vhdl::DeclarationForm::alias:
        return static_cast<bool>(declaration.alias_signature);
    default:
        return false;
    }
}

class Analysis {
public:
    Analysis(CompiledDesign& design, diagnostic::Engine& diagnostics,
        const std::span<const VhdlAvailablePrimary> available,
        const std::span<const VhdlInstanceBinding> bindings)
        : design_(design)
        , diagnostics_(diagnostics)
        , regions_(design, available)
        , lookup_(regions_)
        , all_(support::vhdl_symbol("all"))
    {
        // BD2 E1 R1: by label, asked per instance name; each label's
        // bindings in the order given. A binding with no target (a resolver
        // only) retargets nothing: the instance keeps its entity aspect.
        for (const auto& binding : bindings) {
            if (binding.target != VhdlInstanceBinding::Target::none) {
                bound_labels_[binding.label.index()].push_back(binding);
            }
        }
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 vector.
            for (const auto& binding : bindings) {
                if (binding.target != VhdlInstanceBinding::Target::none) {
                    shadow_bound_labels_.push_back(binding.label);
                }
            }
        }
    }

    [[nodiscard]] bool run(std::span<const UnitId> units)
    {
        const std::set<std::uint32_t> wanted = [&] {
            std::set<std::uint32_t> ids;
            for (const auto id : units) {
                ids.insert(id.value());
            }
            return ids;
        }();
        std::vector<UnitId> analyzed;
        const std::function<void(ExpressionId, ScopeId)> move_scope
            = [&](const ExpressionId id, const ScopeId scope) {
                  move_expression_scope(id, scope);
              };
        for (const auto& unit : design_.vhdl_hir.units()) {
            if (!unit.id.valid() || !wanted.contains(unit.id.value())
                || regions_.primary_missing(unit.id)) {
                continue;
            }
            check_homographs(unit);
            std::vector<StatementId> unresolved_loops;
            visit_names(design_.vhdl_hir, unit,
                [&](const NameSite& site) {
                    // A generic-mapped package copy keeps the meaning its
                    // names have in the template (4.9; gate BD2 E3).
                    if (!regions_.instance_copy(site.scope)) {
                        resolve(site);
                    }
                },
                unresolved_loops, &move_scope);
            // 10.11, 10.12: the label of an exit or next statement denotes
            // an enclosing loop.
            for (const auto id : unresolved_loops) {
                const auto statement = design_.find_statement(id);
                if (statement && statement->vhdl != nullptr
                    && statement->vhdl->loop_control_label.empty()) {
                    error("FSIM-VHDL-LOOP-001",
                        std::string { statement->vhdl->kind
                                    == vhdl::StatementKind::next_loop
                                ? "a next"
                                : "an exit" }
                            + " statement is not within a loop statement",
                        statement->vhdl->source);
                } else if (statement && statement->vhdl != nullptr) {
                    error("FSIM-VHDL-NAME-001",
                        "loop label '" + statement->vhdl->loop_control_label
                            + "' of an exit or next statement denotes no enclosing loop",
                        statement->vhdl->source);
                }
            }
            analyzed.push_back(unit.id);
        }
        if (failed_) {
            return false;
        }
        // 11.2: the formals of the block headers' maps, before typing types
        // the actuals by them.
        resolve_block_formals(analyzed);
        // A view interface's subtype first: an O'SUBTYPE of it reads it.
        complete_view_interfaces(analyzed);
        for (const auto unit : analyzed) {
            complete_vhdl_object_subtypes(design_, unit);
            link_protected_bodies(unit);
        }
        complete_conversion_signals();
        // The written forms the stored names decide (8.4, 8.5), before
        // typing reads them.
        complete_written_forms(analyzed, std::nullopt);
        // Expression typing (9.3, 12.5) on the resolved names.
        if (!type_vhdl_expressions(design_, regions_, lookup_, analyzed, diagnostics_)) {
            return false;
        }
        // 4.4: each subprogram instantiation becomes the copy of its
        // uninstantiated subprogram, made from the analyzed and typed
        // template like a package copy (4.9). The calls of an instance are
        // then typed against the copied subprogram's profile.
        bool instantiated { };
        if (!instantiate_subprograms(analyzed, instantiated)) {
            return false;
        }
        if (instantiated
            && !type_vhdl_expressions(design_, regions_, lookup_, analyzed, diagnostics_)) {
            return false;
        }
        // 6.5.6.2: the formal generic subprograms of the instantiations, on
        // the typed profiles.
        bind_instance_subprograms();
        // 6.5.2: the element designators of the mode views, on the record
        // types analysis and typing decided (the views are composed after
        // analysis, compose_vhdl_mode_views).
        resolve_mode_view_designators(analyzed);
        // 6.5.7.1: the record elements the formal parts of block port
        // groups select, on the record types analysis decided.
        resolve_block_formal_subelements(analyzed);
        return true;
    }

    /// 5.6.3: a protected type body completes the protected type its
    /// designator denotes (12.1 o: one declarative region). The body's base
    /// subtype indication is stored as that type's mark (written mark
    /// selecting the protected type declaration, analyzed; target its
    /// type): a body declares no type of its own. Readers take the link
    /// from it; the anchors keep it across units (a package body's body of
    /// a protected type of its package).
    void link_protected_bodies(const UnitId unit)
    {
        const auto* const items = design_.vhdl_unit_items(unit);
        if (items == nullptr) {
            return;
        }
        const std::vector<std::uint32_t> positions(items->types.begin(), items->types.end());
        for (const auto position : positions) {
            const auto& body = design_.vhdl_hir.types()[position];
            if (body.form != vhdl::TypeForm::protected_body
                || (body.base.written_type_mark && body.base.written_type_mark->analyzed)) {
                continue;
            }
            const auto declared = regions_.protected_type_of_body(body.declaration);
            const auto* const declaration
                = declared ? design_.vhdl_hir.find_declaration(*declared) : nullptr;
            if (declaration == nullptr || !declaration->declared_type) {
                continue;
            }
            vhdl::Name mark;
            mark.spelling = declaration->name;
            mark.canonical = support::canonical_vhdl_spelling(declaration->name);
            mark.symbol = support::vhdl_symbol(mark.text());
            mark.source = body.source;
            mark.selected = declaration->id;
            mark.analyzed = true;
            auto& stored = design_.vhdl_hir.mutable_types()[position];
            stored.base.type_mark.spelling = declaration->name;
            stored.base.type_mark.target = *declaration->declared_type;
            stored.base.type_mark.source = body.source;
            stored.base.written_type_mark = std::move(mark);
        }
    }

    /// Names and expression types of the region `region` of `unit` (and
    /// the regions it encloses) only, ahead of the rest of the unit: an
    /// uninstantiated package declared in the unit that instantiates it.
    [[nodiscard]] bool analyze_region(const UnitId unit, const ScopeId region)
    {
        const auto view = design_.find_unit(unit);
        if (!view || view->vhdl == nullptr) {
            return false;
        }
        visit_names(design_.vhdl_hir, *view->vhdl, [&](const NameSite& site) {
            if (regions_.encloses(region, site.scope) && !regions_.instance_copy(site.scope)) {
                resolve(site);
            }
        });
        if (failed_) {
            return false;
        }
        const std::vector<UnitId> one { unit };
        complete_view_interfaces(one);
        complete_vhdl_object_subtypes(design_, unit);
        link_protected_bodies(unit);
        complete_written_forms(one, region);
        return type_vhdl_region(design_, regions_, lookup_, unit, region, diagnostics_);
    }

    /// Gate BD2 K3 (e): the written forms whose meaning depends on what
    /// their names denote, decided on the names analysis stored (12.3,
    /// 12.4) before typing reads the forms (9.3, 12.5):
    /// - a call `n(a)` whose name denotes an object is an indexed name of
    ///   it (8.4), or of a record element it selects (8.3);
    /// - a call whose name denotes a function without parameters (the only
    ///   function of that designator), or a method of a protected object
    ///   declared only as such functions (5.6.2), calls it and indexes its
    ///   result (8.1, 9.3.4);
    /// - an indexed name whose one index is a discrete subtype name is a
    ///   slice over the subtype's range in its direction (8.5);
    /// - a call of a function with formals of unspecified types (VHDL-2019
    ///   6.5.2, 6.5.3) records the type identities its actuals infer when
    ///   exactly one profile infers one consistent identity per formal.
    /// The indexed name's prefix and the slice's bounds are new nodes of the
    /// call's scope and source. Only expressions of `units` (of `region`
    /// when given) are completed; a generic-mapped package copy keeps its
    /// template's forms (4.9). Completing a form twice changes nothing.
    void complete_written_forms(
        const std::vector<UnitId>& units, const std::optional<ScopeId> region)
    {
        auto& hir = design_.vhdl_hir;
        std::vector<std::uint32_t> positions;
        for (const auto unit : units) {
            const auto* const items = design_.vhdl_unit_items(unit);
            if (items != nullptr) {
                positions.insert(
                    positions.end(), items->expressions.begin(), items->expressions.end());
            }
        }
        std::ranges::sort(positions);
        positions.erase(std::ranges::unique(positions).begin(), positions.end());
        std::erase_if(positions, [&](const std::uint32_t position) {
            const auto scope = hir.expressions()[position].scope;
            return regions_.instance_copy(scope)
                || (region && !regions_.encloses(*region, scope));
        });
        if (positions.empty()) {
            return;
        }
        scalar_directions_.reset();
        const auto add_node = [&](const vhdl::Expression& from, const char* detail) {
            vhdl::Expression node;
            node.origin = design_.semantics.add_origin(
                OriginKind::parsed, from.source, from.origin, detail);
            node.id = design_.semantics.add_expression_identity(
                from.scope, from.source, node.origin);
            node.scope = from.scope;
            node.source = from.source;
            return node;
        };
        // Indexed names (8.4).
        std::vector<vhdl::Expression> prefixes;
        for (const auto position : positions) {
            auto& expression = hir.mutable_expressions()[position];
            const auto* const detail = indexed_name(expression);
            if (detail == nullptr) {
                continue;
            }
            auto prefix = add_node(expression, detail);
            prefix.kind = vhdl::ExpressionKind::name;
            prefix.text = expression.text;
            prefix.referenced_name = std::move(expression.referenced_name);
            expression.kind = vhdl::ExpressionKind::index;
            expression.text = "index";
            expression.referenced_name.reset();
            expression.operands.insert(expression.operands.begin(), prefix.id);
            expression.argument_names.clear();
            expression.argument_symbols.clear();
            prefixes.push_back(std::move(prefix));
        }
        if (!prefixes.empty()) {
            for (auto& prefix : prefixes) {
                hir.mutable_expressions().push_back(std::move(prefix));
            }
            hir.note_structure_changed();
        }
        // Subtype slices (8.5).
        std::vector<vhdl::Expression> bounds;
        for (const auto position : positions) {
            const auto descending = subtype_slice(hir.expressions()[position]);
            if (!descending) {
                continue;
            }
            auto& expression = hir.mutable_expressions()[position];
            const auto operand = expression.operands[1];
            const auto bound = [&](const char* attribute) {
                auto value = add_node(expression, "VHDL subtype slice bound");
                value.kind = vhdl::ExpressionKind::call;
                value.text = attribute;
                value.operands.push_back(operand);
                const auto id = value.id;
                bounds.push_back(std::move(value));
                return id;
            };
            const auto left = bound("'left");
            const auto right = bound("'right");
            expression.kind = vhdl::ExpressionKind::slice;
            expression.text = *descending ? "downto" : "to";
            expression.range_direction = *descending ? vhdl::WrittenRangeDirection::downto
                                                     : vhdl::WrittenRangeDirection::to;
            expression.operands = { expression.operands[0], left, right };
        }
        if (!bounds.empty()) {
            for (auto& bound : bounds) {
                hir.mutable_expressions().push_back(std::move(bound));
            }
            hir.note_structure_changed();
        }
        // Unspecified-type inference (VHDL-2019 6.5.2, 6.5.3).
        for (const auto position : positions) {
            infer_unspecified_types(position);
        }
    }

    /// The declaration an analyzed name selects, or nullptr.
    [[nodiscard]] const vhdl::Declaration* analyzed_selection(const vhdl::Name& name) const
    {
        return name.analyzed && name.selected
            ? design_.vhdl_hir.find_declaration(*name.selected)
            : nullptr;
    }

    [[nodiscard]] const vhdl::Declaration* analyzed_selection(
        const std::optional<vhdl::Name>& name) const
    {
        return name ? analyzed_selection(*name) : nullptr;
    }

    /// The type a subtype mark denotes through subtypes and aliases (6.3),
    /// or nullptr.
    [[nodiscard]] const vhdl::TypeDefinition* base_definition(TypeId type) const
    {
        std::unordered_set<std::uint32_t> visited;
        while (type.valid() && visited.insert(type.value()).second) {
            const auto* const found = design_.vhdl_hir.find_type(type);
            if (found == nullptr) {
                return nullptr;
            }
            if (found->form != vhdl::TypeForm::subtype && found->form != vhdl::TypeForm::alias) {
                return found;
            }
            type = found->base.type_mark.target;
        }
        return nullptr;
    }

    /// The origin detail of the prefix when the call `expression` is an
    /// indexed name (complete_written_forms), else nullptr.
    [[nodiscard]] const char* indexed_name(const vhdl::Expression& expression) const
    {
        if (expression.kind != vhdl::ExpressionKind::call || expression.operands.empty()
            || std::ranges::any_of(expression.argument_names,
                [](const std::string& argument) { return !argument.empty(); })
            || !expression.referenced_name || !expression.referenced_name->analyzed) {
            return nullptr;
        }
        const auto& name = *expression.referenced_name;
        if (parameterless_method(name)) {
            return "VHDL indexed function result";
        }
        const auto* const declaration = analyzed_selection(name);
        if (declaration == nullptr) {
            return nullptr;
        }
        // A function without parameters called with actuals is called and
        // its result indexed (8.1, 9.3.4): the one function of the name.
        const auto parameterless = [&](const DeclarationId id) {
            const auto* const candidate = design_.vhdl_hir.find_declaration(id);
            return candidate != nullptr && candidate->callable && candidate->callable->function
                && candidate->callable->formals.empty();
        };
        if (declaration->callable && declaration->callable->function
            && declaration->callable->formals.empty() && declaration->callable->return_type
            && std::ranges::all_of(name.overloads, parameterless)) {
            return "VHDL indexed function result";
        }
        const auto indexed_object = [](const vhdl::DeclarationForm form) {
            using Form = vhdl::DeclarationForm;
            return form == Form::generic_constant || form == Form::port || form == Form::signal
                || form == Form::constant || form == Form::variable || form == Form::alias;
        };
        // An object alias without a subtype indication denotes its object
        // and has that object's subtype (6.6.2), also an alias of a
        // subelement of an object (`alias a is s.f`).
        const auto untyped_object_alias = [&] {
            if (declaration->form != vhdl::DeclarationForm::alias || declaration->subtype
                || !declaration->alias_target || declaration->alias_signature
                || expression.operands.size() != 1U) {
                return false;
            }
            if (!declaration->alias_target->selected) {
                return declaration->initializer.has_value();
            }
            const auto* const aliased
                = design_.vhdl_hir.find_declaration(*declaration->alias_target->selected);
            return aliased != nullptr && aliased->subtype && !aliased->callable
                && indexed_object(aliased->form);
        };
        if ((!declaration->subtype && !untyped_object_alias())
            || !indexed_object(declaration->form)) {
            return nullptr;
        }
        const auto* const type = declaration->subtype
            ? base_definition(declaration->subtype->type_mark.target)
            : nullptr;
        if (expression.operands.size() > 1U) {
            // Several actuals index a multidimensional array only when there
            // is one per dimension; the character literal indices of an
            // enumeration-indexed table (`t('1', '0')`) are an indexed name
            // here, while integer indices keep the call form that lowers.
            const auto character_index = std::ranges::any_of(
                expression.operands, [&](const ExpressionId operand) {
                    const auto* const found = design_.vhdl_hir.find_expression(operand);
                    return found != nullptr && found->kind == vhdl::ExpressionKind::logic_literal;
                });
            if (!character_index || type == nullptr || type->form != vhdl::TypeForm::array
                || type->array_dimensions.size() != expression.operands.size()) {
                return nullptr;
            }
        }
        // The name denotes the object itself, or a record element of it
        // (`v.re1(1)`, 8.3: the stored result is the object prefix and the
        // rest selects elements by its record type). A method of a
        // protected object is no indexed name of the object.
        if (name.selected_parts != 0U
            && (type == nullptr || type->form != vhdl::TypeForm::record)) {
            return nullptr;
        }
        return "VHDL indexed-name prefix";
    }

    /// Whether `name` denotes a method of a protected object (8.3, 5.6.2)
    /// that the protected type declares only as functions without
    /// parameters returning a value: `obj.f(i)` calls f and indexes its
    /// result (9.3.4, 8.4).
    [[nodiscard]] bool parameterless_method(const vhdl::Name& name) const
    {
        const auto* object = analyzed_selection(name);
        // 6.6.2: an alias of a shared variable of a protected type is a
        // prefix of method calls as the variable is.
        if (object != nullptr && object->form == vhdl::DeclarationForm::alias
            && !object->alias_signature && object->alias_target
            && object->alias_target->selected) {
            object = design_.vhdl_hir.find_declaration(*object->alias_target->selected);
        }
        if (object == nullptr || object->callable || !object->subtype) {
            return false;
        }
        const auto parts = selected_parts(name);
        if (parts.size() < 2U || name.selected_parts + 1U != parts.size()) {
            return false;
        }
        const auto* const type = base_definition(object->subtype->type_mark.target);
        if (type == nullptr || type->form != vhdl::TypeForm::protected_type) {
            return false;
        }
        // The designator selects the methods of the type (8.3).
        bool found = false;
        for (const auto id : type->protected_members) {
            const auto* const member = design_.vhdl_hir.find_declaration(id);
            if (member == nullptr || support::vhdl_symbol(member->name) != parts.back()) {
                continue;
            }
            if (!member->callable || !member->callable->function
                || !member->callable->formals.empty() || !member->callable->return_type) {
                return false;
            }
            found = true;
        }
        return found;
    }

    /// The direction (true: descending) of the range of the discrete
    /// subtype whose name is the one index of the indexed name
    /// `expression` (8.5); nullopt when it is no subtype slice.
    [[nodiscard]] std::optional<bool> subtype_slice(const vhdl::Expression& expression)
    {
        if (expression.kind != vhdl::ExpressionKind::index || expression.operands.size() != 2U) {
            return std::nullopt;
        }
        const auto* const operand = design_.vhdl_hir.find_expression(expression.operands[1]);
        if (operand == nullptr || operand->kind != vhdl::ExpressionKind::name) {
            return std::nullopt;
        }
        const auto* const declaration = analyzed_selection(operand->referenced_name);
        if (declaration == nullptr
            || (declaration->form != vhdl::DeclarationForm::type
                && declaration->form != vhdl::DeclarationForm::subtype)) {
            return std::nullopt;
        }
        // The direction of the subtype's own range, or of its type's.
        std::optional<bool> descending;
        if (declaration->subtype) {
            for (const auto& constraint : declaration->subtype->constraints) {
                if (constraint.kind == vhdl::RangeKind::discrete) {
                    descending = constraint.descending;
                }
            }
        }
        if (!descending) {
            // The direction of the last scalar range of the types the
            // declaration defines: indexed by declaration once per pass.
            if (!scalar_directions_) {
                scalar_directions_.emplace();
                for (const auto& type : design_.vhdl_hir.types()) {
                    if (type.scalar_range) {
                        (*scalar_directions_)[type.declaration.value()]
                            = type.scalar_range->descending;
                    }
                }
            }
            if (const auto found = scalar_directions_->find(declaration->id.value());
                found != scalar_directions_->end()) {
                descending = found->second;
            }
        }
        return descending;
    }

    /// The type identity of an actual for the unspecified-type inference:
    /// its nominal type, or the subtype of the declaration its analyzed
    /// name selects (the type its mark denotes, or the STANDARD row).
    [[nodiscard]] std::optional<std::string> actual_type_identity(
        const vhdl::Expression& actual) const
    {
        if (!actual.nominal_type.empty()) {
            return "nominal:" + actual.nominal_type;
        }
        const auto* const declaration = analyzed_selection(actual.referenced_name);
        if (declaration == nullptr || !declaration->subtype) {
            return std::nullopt;
        }
        const auto& subtype = *declaration->subtype;
        if (subtype.type_mark.target.valid()) {
            return "type:" + std::to_string(subtype.type_mark.target.value());
        }
        // A STANDARD type or subtype has no declaration (16.3): its row.
        if (subtype.written_type_mark && subtype.written_type_mark->analyzed
            && subtype.written_type_mark->standard != support::StandardDeclaration::none) {
            return "standard:"
                + std::to_string(static_cast<unsigned>(subtype.written_type_mark->standard));
        }
        return std::nullopt;
    }

    /// The unspecified-type inference of the call at `position`
    /// (complete_written_forms). The candidates are the functions its
    /// analyzed name denotes; typing chooses the callee (12.5).
    void infer_unspecified_types(const std::uint32_t position)
    {
        auto& hir = design_.vhdl_hir;
        const auto& expression = hir.expressions()[position];
        if (expression.kind != vhdl::ExpressionKind::call || !expression.referenced_name
            || !expression.referenced_name->analyzed) {
            return;
        }
        const auto& name = *expression.referenced_name;
        auto candidates = name.overloads;
        if (name.selected && std::ranges::find(candidates, *name.selected) == candidates.end()) {
            candidates.push_back(*name.selected);
        }
        std::vector<std::vector<std::string>> inferred;
        bool unspecified = false;
        for (const auto id : candidates) {
            const auto* const candidate = hir.find_declaration(id);
            if (candidate == nullptr || !candidate->callable || !candidate->callable->function
                || candidate->callable->formals.size() != expression.operands.size()) {
                continue;
            }
            const auto& formals = candidate->callable->formals;
            // 6.5.7.1: positional actuals, then named ones by the formal's
            // designator (15.4: by symbol).
            std::vector<const vhdl::Expression*> actuals(formals.size());
            bool associated = true;
            for (std::size_t index { }; index < expression.operands.size(); ++index) {
                std::size_t formal = index;
                if (index < expression.argument_symbols.size()
                    && expression.argument_symbols[index].valid()) {
                    const auto named = std::ranges::find_if(formals, [&](const DeclarationId f) {
                        const auto* const declared = hir.find_declaration(f);
                        return declared != nullptr
                            && support::vhdl_symbol(declared->name)
                            == expression.argument_symbols[index];
                    });
                    if (named == formals.end()) {
                        associated = false;
                        break;
                    }
                    formal = static_cast<std::size_t>(std::distance(formals.begin(), named));
                }
                if (actuals[formal] != nullptr) {
                    associated = false;
                    break;
                }
                actuals[formal] = hir.find_expression(expression.operands[index]);
            }
            if (!associated || std::ranges::find(actuals, nullptr) != actuals.end()) {
                continue;
            }
            std::map<std::string, std::string> inference;
            bool uses = false;
            bool valid = true;
            for (std::size_t index { }; index < formals.size(); ++index) {
                const auto* const formal = hir.find_declaration(formals[index]);
                if (formal == nullptr || !formal->subtype
                    || formal->subtype->unspecified_class == vhdl::UnspecifiedTypeClass::none) {
                    continue;
                }
                uses = true;
                const auto identity = actual_type_identity(*actuals[index]);
                if (!identity) {
                    valid = false;
                    break;
                }
                const auto key = formal->subtype->unspecified_inference_identity.empty()
                    ? std::to_string(index)
                    : formal->subtype->unspecified_inference_identity;
                const auto [found, inserted] = inference.emplace(key, *identity);
                if (!inserted && found->second != *identity) {
                    valid = false;
                    break;
                }
            }
            unspecified = unspecified || uses;
            if (!uses || !valid) {
                continue;
            }
            std::vector<std::string> identities;
            identities.reserve(inference.size());
            for (const auto& [key, identity] : inference) {
                identities.push_back(key + "=" + identity);
            }
            std::ranges::sort(identities);
            inferred.push_back(std::move(identities));
        }
        if (!unspecified) {
            return;
        }
        auto& stored = hir.mutable_expressions()[position];
        stored.inferred_type_identities.clear();
        stored.unspecified_type_inference_unique = inferred.size() == 1U;
        if (stored.unspecified_type_inference_unique) {
            stored.inferred_type_identities = std::move(inferred.front());
        }
    }

    /// The subprogram instance (4.4) of every subprogram instantiation
    /// declared in `units` (explicit, or the implicit instance of a call
    /// with a generic map, 9.3.4): the template's region (its generic clause
    /// and subprogram) copied under the generic map actuals (6.5.7.2) into
    /// the instantiation's nested scope; the instance then denotes the
    /// copied subprogram. A template whose body is in a package body gets
    /// the body copy at elaboration (copy_instance_bodies, 13.5).
    /// `instantiated` tells whether a copy was made.
    [[nodiscard]] bool instantiate_subprograms(std::span<const UnitId> units, bool& instantiated)
    {
        instantiated = false;
        for (const auto unit : units) {
            const auto* const items = design_.vhdl_unit_items(unit);
            if (items == nullptr) {
                continue;
            }
            std::vector<std::uint32_t> pending;
            for (const auto position : items->declarations) {
                const auto& declaration = design_.vhdl_hir.declarations()[position];
                if ((declaration.form == vhdl::DeclarationForm::generic_function_instance
                        || declaration.form == vhdl::DeclarationForm::generic_procedure_instance)
                    && declaration.package && !declaration.nested_scope
                    && !regions_.instance_copy(declaration.scope)) {
                    pending.push_back(position);
                }
            }
            for (const auto position : pending) {
                // A copy (not a reference): instantiating grows the table.
                const auto declaration = design_.vhdl_hir.declarations()[position];
                const auto* const template_declaration = subprogram_template(declaration);
                if (template_declaration == nullptr) {
                    return false;
                }
                const auto template_scope = *template_declaration->nested_scope;
                const auto* const template_unit = regions_.unit_of(template_scope);
                if (template_unit == nullptr) {
                    return false;
                }
                VhdlPackageInstantiation request;
                request.template_unit = template_unit->id;
                request.template_scope = template_scope;
                request.target_unit = unit;
                request.target_parent = declaration.scope;
                request.name = declaration.name;
                if (!bind_actuals(declaration, template_scope, request)) {
                    return false;
                }
                std::string message;
                auto copy = instantiate_vhdl_package(design_, request, message);
                if (!copy) {
                    error("FSIM-VHDL-INST-002",
                        "subprogram instantiation '" + declaration.name + "': " + message,
                        declaration.source);
                    return false;
                }
                design_.mutable_vhdl().mutable_declarations()[position].nested_scope
                    = copy->scope;
                design_.mutable_vhdl().note_structure_changed();
                instantiated = true;
            }
        }
        return !failed_;
    }

    /// The scopes of generic-mapped package copies made before this
    /// analysis (gate BD2 E3).
    void use_instance_members(
        std::unordered_map<std::uint32_t, VhdlInstantiationResult>& members)
    {
        instance_members_ = &members;
    }

    /// Where to note the declarations whose type mark is a simple name that
    /// is also a visible library logical name (note_library_named_mark).
    void collect_library_named_marks(std::vector<DeclarationId>* marks)
    {
        library_named_marks_ = marks;
    }

    /// The generic-mapped package (4.9) of every package instantiation
    /// declared in `units`: its uninstantiated package name and generic map
    /// actuals are resolved at the instantiation (6.5.7.2), then the
    /// analyzed template's region is copied under those actuals
    /// (instantiate_vhdl_package) and becomes the instance's region.
    /// `pending` receives an uninstantiated package of this compile run that
    /// is declared within the instantiating unit, before the instantiation,
    /// and not yet analyzed (a package declaration of a block or generate
    /// declarative part, 3.3.2/11.2, which the parser keeps as a unit of its
    /// own after the enclosing one): the caller analyzes it first (13.5:
    /// textual order) and instantiates again. Any other template that is
    /// not analyzed is FSIM-VHDL-INST-001.
    [[nodiscard]] bool instantiate(std::span<const UnitId> units,
        const std::unordered_set<std::uint32_t>& done,
        const std::unordered_set<std::uint32_t>& run,
        std::optional<UnitId>& pending, bool& more)
    {
        more = false;
        struct Pending {
            DeclarationId id;
            std::uint32_t position { };
            UnitId template_unit;
            ScopeId template_scope;
            // A formal copy of an interface package (6.5.5).
            bool formal { };
        };
        const auto analyzed = [&](const UnitId unit) {
            const auto scope = regions_.unit_scope(unit);
            const auto* const record = scope ? regions_.unit_of(*scope) : nullptr;
            return record != nullptr && (record->analyzed || done.contains(unit.value()));
        };
        for (const auto unit : units) {
            const auto* const items = design_.vhdl_unit_items(unit);
            const auto unit_scope = regions_.unit_scope(unit);
            const auto* const record = unit_scope ? regions_.unit_of(*unit_scope) : nullptr;
            if (items == nullptr) {
                continue;
            }
            std::vector<Pending> instances;
            bool later_instances = false;
            const auto local_generics = local_interface_generics(design_, record, *items);
            for (const auto position : items->declarations) {
                const auto& declaration = design_.vhdl_hir.declarations()[position];
                const bool instance = declaration.form
                        == vhdl::DeclarationForm::package_instance
                    && declaration.package && !declaration.nested_scope;
                const bool formal = !instance && record != nullptr
                    && (open_interface_package(*record, declaration, local_generics)
                        // An open formal package kept by a formal copy has a
                        // formal copy of its own (6.5.5: `p.q.T`).
                        || (declaration.form == vhdl::DeclarationForm::generic_package
                            && declaration.package && !declaration.nested_scope
                            && regions_.instance_copy(declaration.scope)));
                if (!instance && !formal) {
                    continue;
                }
                // One instantiation at a time, in declaration order: a later
                // one may name an earlier instance (12.3: visible from the
                // end of its declaration), whose names denote its copy (4.9),
                // so its names are resolved once that copy exists.
                if (!instances.empty()) {
                    later_instances = true;
                    break;
                }
                instances.push_back({ declaration.id, position, { }, { }, formal });
            }
            // The uninstantiated package of each instantiation (4.9).
            for (auto& instance : instances) {
                const auto& declaration = design_.vhdl_hir.declarations()[instance.position];
                // A formal package kept by a copy names its template as the
                // template declaration does (4.9: in the template's context).
                const auto* const origin = regions_.instance_copy(declaration.scope)
                        && declaration.instance_origin
                    ? design_.vhdl_hir.find_declaration(*declaration.instance_origin)
                    : nullptr;
                if (origin == nullptr) {
                    // The types and subtypes declared before the
                    // instantiation (12.3: visible from the end of their
                    // declarations; an actual such as a record type whose
                    // elements name them, 6.5.7.2) have their names
                    // resolved before its actuals are bound, as the unit's
                    // walk resolves them later again with the same result.
                    for (const auto earlier : items->declarations) {
                        if (earlier == instance.position) {
                            break;
                        }
                        const auto& preceding = design_.vhdl_hir.declarations()[earlier];
                        if (preceding.form != vhdl::DeclarationForm::type
                            && preceding.form != vhdl::DeclarationForm::subtype) {
                            continue;
                        }
                        visit_declaration_names(design_.vhdl_hir, preceding.id,
                            [&](const NameSite& site) {
                                if (!regions_.instance_copy(site.scope)) {
                                    resolve(site);
                                }
                            });
                        if (failed_) {
                            return false;
                        }
                    }
                    visit_declaration_names(design_.vhdl_hir, instance.id,
                        [&](const NameSite& site) { resolve(site); });
                    if (failed_) {
                        return false;
                    }
                }
                const auto template_region = lookup_.template_region(
                    lookup_.instance_template(origin != nullptr ? *origin : declaration));
                if (!template_region) {
                    error("FSIM-VHDL-NAME-001",
                        "'" + std::string { declaration.package->template_name.text() }
                            + "' does not denote an uninstantiated package",
                        declaration.package->template_name.source);
                    return false;
                }
                const auto template_unit = template_region->unit;
                instance.template_unit = template_unit;
                instance.template_scope = template_region->scope;
                // An uninstantiated package declared earlier in this unit
                // (4.7, 11.2: a declarative item; visible from the end of its
                // declaration, 12.3) is complete before the instantiation:
                // its region is analyzed and typed now, then copied.
                if (!analyzed(template_unit) && template_region->declaration
                    && template_unit == unit) {
                    if (!analyze_region(unit, template_region->scope)) {
                        return false;
                    }
                } else if (!analyzed(template_unit)) {
                    const auto unit_record = [&](const UnitId id) -> const vhdl::Unit* {
                        const auto scope = regions_.unit_scope(id);
                        return scope ? regions_.unit_of(*scope) : nullptr;
                    };
                    const auto* const owner = unit_record(unit);
                    const auto* const nested = unit_record(template_unit);
                    if (owner != nullptr && nested != nullptr
                        && run.contains(template_unit.value())
                        && precedes(regions_.begin(owner->source), regions_.begin(nested->source))
                        && precedes(regions_.end(nested->source), regions_.begin(declaration.source))) {
                        pending = template_unit;
                        return false;
                    }
                    // 13.5: design units are analyzed in order; the
                    // uninstantiated package precedes its instantiation.
                    error("FSIM-VHDL-INST-001",
                        "the uninstantiated package '"
                            + std::string { declaration.package->template_name.text() }
                            + "' is not analyzed before its instantiation (13.5)",
                        declaration.package->template_name.source);
                    return false;
                }
            }
            for (const auto& instance : instances) {
                // A copy (not a reference): instantiating grows the table.
                const auto declaration = design_.vhdl_hir.declarations()[instance.position];
                VhdlPackageInstantiation request;
                request.template_unit = instance.template_unit;
                request.template_scope = instance.template_scope;
                request.target_unit = unit;
                request.target_parent = declaration.scope;
                request.name = declaration.name;
                formal_copy_ = instance.formal;
                const bool bound = bind_actuals(declaration, instance.template_scope, request);
                formal_copy_ = false;
                if (!bound) {
                    return false;
                }
                std::string message;
                auto copy = instantiate_vhdl_package(design_, request, message);
                if (!copy) {
                    error("FSIM-VHDL-INST-002",
                        "package instantiation '" + declaration.name + "': " + message,
                        declaration.source);
                    return false;
                }
                auto& instance_record
                    = design_.mutable_vhdl().mutable_declarations()[instance.position];
                instance_record.nested_scope = copy->scope;
                design_.mutable_vhdl().note_structure_changed();
                instance_members_->emplace(instance.id.value(), std::move(*copy));
                // A later instantiation of the unit may name this instance
                // (12.3: it is visible from the end of its declaration and
                // denotes the copy): it is made over regions that hold it.
                // A formal copy may keep formal packages whose own formal
                // copies are made in the next round.
                if (instance.formal || later_instances) {
                    more = true;
                    return !failed_;
                }
            }
        }
        return !failed_;
    }

    /// The copy of the uninstantiated package's body (4.9: the generic-mapped
    /// package has a body when the uninstantiated package has one) under the
    /// package copy `copy`, where the body is in the design
    /// (instantiate_vhdl_package_bodies, at elaboration: 13.5). `made` gets
    /// the body copy's declarations.
    [[nodiscard]] bool copy_template_body(const UnitId body_unit, const ScopeId body_scope,
        const VhdlPackageInstantiation& request, VhdlInstantiationResult& copy_result,
        const std::string& instance_name, const SourceSpanId instance_source,
        const std::unordered_set<std::uint32_t>& done,
        std::vector<DeclarationId>* made = nullptr)
    {
        auto* const copy = &copy_result;
        std::string message;
        const auto unit_scope = regions_.unit_scope(body_unit);
        const auto* const record = unit_scope ? regions_.unit_of(*unit_scope) : nullptr;
        if (record == nullptr || !(record->analyzed || done.contains(body_unit.value()))) {
            return true;
        }
        VhdlPackageInstantiation body_request = request;
        body_request.template_unit = body_unit;
        body_request.template_scope = body_scope;
        body_request.target_parent = copy->scope;
        body_request.target_scope.reset();
        body_request.declaration_copies = &copy->origin;
        body_request.type_copies = &copy->types;
        body_request.value_copies = &copy->values;
        auto body_copy = instantiate_vhdl_package(design_, body_request, message);
        if (!body_copy) {
            error("FSIM-VHDL-INST-002",
                "package instantiation '" + instance_name + "' (body): " + message,
                instance_source);
            return false;
        }
        // Each subprogram of the declaration copy is completed by the
        // conforming subprogram body of the body copy (4.10: same
        // designator, profiles of the same types), each deferred constant by
        // its full declaration (4.8).
        pair_bodies(copy->origin, body_copy->declarations);
        auto& table = design_.mutable_vhdl().mutable_declarations();
        for (const auto& [template_id, copy_id] : copy->origin) {
            const auto* const original = design_.vhdl_hir.find_declaration(
                DeclarationId::from_index(template_id));
            if (original == nullptr || !original->completion) {
                continue;
            }
            const auto completed = body_copy->origin.find(original->completion->value());
            if (completed == body_copy->origin.end()) {
                continue;
            }
            const auto* const found
                = design_.vhdl_hir.find_declaration(DeclarationId::from_index(copy_id));
            if (found == nullptr) {
                continue;
            }
            auto& completed_copy = table[static_cast<std::size_t>(
                found - design_.vhdl_hir.declarations().data())];
            completed_copy.completion = DeclarationId::from_index(completed->second);
            completed_copy.completion_source = original->completion_source;
        }
        if (made != nullptr) {
            *made = body_copy->declarations;
        }
        design_.mutable_vhdl().note_structure_changed();
        return true;
    }

    /// instantiate_vhdl_package_bodies: every package instantiation of the
    /// design, then those inside the body copies it makes.
    [[nodiscard]] bool copy_instance_bodies()
    {
        const bool completed = complete_local_packages();
        std::unordered_map<std::uint32_t, VhdlInstantiationResult> no_members;
        instance_members_ = &no_members;
        struct Work {
            // A local instantiation (invalid for a design-unit one).
            DeclarationId declaration;
            UnitId unit;
        };
        std::vector<Work> work;
        for (const auto& unit : design_.vhdl_hir.units()) {
            if (!unit.id.valid()) {
                continue;
            }
            if (unit.package_instance) {
                work.push_back({ { }, unit.id });
            }
            const auto* const items = design_.vhdl_unit_items(unit.id);
            if (items == nullptr) {
                continue;
            }
            for (const auto position : items->declarations) {
                const auto& declaration = design_.vhdl_hir.declarations()[position];
                // An instantiation inside an uninstantiated package or its
                // body is part of the template: it gets its body where the
                // template body is copied (below), never as written.
                if (declaration.form == vhdl::DeclarationForm::package_instance
                    && declaration.package && declaration.nested_scope
                    && !in_uninstantiated_package(declaration.scope)) {
                    work.push_back({ declaration.id, unit.id });
                }
            }
        }
        const std::unordered_set<std::uint32_t> done;
        // A body copy changes the tables even when it declares nothing (an
        // empty template body still gets its region and completions, 4.8).
        const bool copied = !work.empty();
        for (std::size_t next { }; next < work.size(); ++next) {
            const auto item = work[next];
            std::vector<DeclarationId> made;
            if (!copy_instance_body(item.declaration, item.unit, done, made)) {
                return false;
            }
            for (const auto id : made) {
                const auto* const declaration = design_.vhdl_hir.find_declaration(id);
                if (declaration != nullptr
                    && declaration->form == vhdl::DeclarationForm::package_instance
                    && declaration->package && declaration->nested_scope) {
                    work.push_back({ id, item.unit });
                }
            }
        }
        // The bodies of subprogram instances (4.4) whose template body is
        // in a package body: declared in a unit, or in a package copy made
        // above (its declaration or body region).
        bool subprogram_copied { };
        {
            std::unordered_set<std::uint32_t> seen;
            std::vector<std::pair<DeclarationId, UnitId>> instances;
            const auto consider = [&](const DeclarationId id, const UnitId unit) {
                const auto* const declaration = design_.vhdl_hir.find_declaration(id);
                if (declaration != nullptr
                    && (declaration->form == vhdl::DeclarationForm::generic_function_instance
                        || declaration->form
                            == vhdl::DeclarationForm::generic_procedure_instance)
                    && declaration->nested_scope && !in_uninstantiated_package(declaration->scope)
                    && seen.insert(id.value()).second) {
                    instances.emplace_back(id, unit);
                }
            };
            for (const auto& unit : design_.vhdl_hir.units()) {
                if (!unit.id.valid()) {
                    continue;
                }
                if (const auto* const items = design_.vhdl_unit_items(unit.id)) {
                    for (const auto position : items->declarations) {
                        consider(design_.vhdl_hir.declarations()[position].id, unit.id);
                    }
                }
            }
            for (const auto& [id, unit] : instances) {
                bool made { };
                if (!copy_subprogram_body(id, unit, made)) {
                    return false;
                }
                subprogram_copied = subprogram_copied || made;
            }
        }
        // The lookup sections built while copying index the tables before
        // the copies (validate_compiled_design requires current sections).
        if (completed || copied || subprogram_copied) {
            design_.refresh_lookup_indexes();
        }
        return !failed_;
    }

private:
    /// 4.8: the subprogram declarations and deferred constants of each
    /// package declaration that is a declarative item (4.7) are completed by
    /// the subprogram bodies and full constant declarations of its package
    /// body. Made where the design holds both (at elaboration, like a
    /// package unit and its body: 13.5). Whether any completion was set.
    [[nodiscard]] bool complete_local_packages()
    {
        bool completed { };
        for (const auto& [package_id, body_id] : regions_.local_package_bodies()) {
            const auto* const package
                = design_.vhdl_hir.find_declaration(DeclarationId::from_index(package_id));
            const auto* const body = design_.vhdl_hir.find_declaration(body_id);
            if (package == nullptr || body == nullptr || !package->nested_scope
                || !body->nested_scope) {
                continue;
            }
            const auto package_scope = *package->nested_scope;
            const auto body_scope = *body->nested_scope;
            // Copies: the children lists are read while the table changes.
            const auto declarations = package->children;
            const auto bodies = body->children;
            complete_subprograms(declarations, bodies,
                [&](const vhdl::Declaration& declaration, const vhdl::Declaration& candidate) {
                    return declaration.scope == package_scope && candidate.scope == body_scope;
                });
            // Deferred constants: the full declaration of the same designator
            // in the body (4.8).
            std::unordered_map<std::uint32_t, DeclarationId> full;
            for (const auto id : bodies) {
                const auto* const candidate = design_.vhdl_hir.find_declaration(id);
                if (candidate != nullptr && candidate->form == vhdl::DeclarationForm::constant
                    && !candidate->deferred && candidate->scope == body_scope) {
                    full.try_emplace(support::vhdl_symbol(candidate->name).index(), id);
                }
            }
            auto& table = design_.mutable_vhdl().mutable_declarations();
            for (const auto id : declarations) {
                const auto* const deferred = design_.vhdl_hir.find_declaration(id);
                if (deferred == nullptr || deferred->form != vhdl::DeclarationForm::constant
                    || !deferred->deferred || deferred->completion
                    || deferred->scope != package_scope) {
                    continue;
                }
                const auto found = full.find(support::vhdl_symbol(deferred->name).index());
                if (found == full.end()) {
                    continue;
                }
                const auto* const target = design_.vhdl_hir.find_declaration(found->second);
                auto& record = table[static_cast<std::size_t>(
                    deferred - design_.vhdl_hir.declarations().data())];
                record.completion = found->second;
                record.completion_source = target->source;
            }
            completed = true;
        }
        if (completed) {
            design_.mutable_vhdl().note_structure_changed();
        }
        return completed;
    }

    /// Whether `scope` lies in an uninstantiated package (a package unit
    /// with a generic clause, 4.7) or its body (12.1 d).
    [[nodiscard]] bool in_uninstantiated_package(const ScopeId scope)
    {
        std::optional<ScopeId> current = scope;
        while (current) {
            const auto* const region = regions_.find(*current);
            if (region == nullptr) {
                return false;
            }
            if (generic_package_unit(region->unit)
                || regions_.generic_local_package(*current)) {
                return true;
            }
            current = region->enclosing;
        }
        return false;
    }

    [[nodiscard]] bool generic_package_unit(const UnitId unit)
    {
        if (const auto found = generic_units_.find(unit.value()); found != generic_units_.end()) {
            return found->second;
        }
        bool generic { };
        const auto view = design_.find_unit(unit);
        const auto* const items = design_.vhdl_unit_items(unit);
        if (view && view->vhdl != nullptr && view->vhdl->kind == vhdl::UnitKind::package
            && items != nullptr) {
            using Form = vhdl::DeclarationForm;
            generic = std::ranges::any_of(items->declarations, [&](const std::uint32_t position) {
                const auto& declaration = design_.vhdl_hir.declarations()[position];
                return declaration.scope == view->vhdl->scope
                    && (declaration.form == Form::generic_constant
                        || declaration.form == Form::generic_type
                        || declaration.form == Form::generic_function
                        || declaration.form == Form::generic_procedure
                        || declaration.form == Form::generic_package);
            });
        }
        generic_units_.emplace(unit.value(), generic);
        return generic;
    }

    /// The copy maps (VhdlInstantiationResult) of the copy region rooted at
    /// `root` (4.9: a generic-mapped package or subprogram), from the
    /// design's copy index: template record (any of an origin chain) ->
    /// copy, for declarations, TypeDefinitions and values. A snapshot: the
    /// copies being made change the design (and the index) while it is used.
    [[nodiscard]] VhdlInstantiationResult copy_members(const ScopeId root) const
    {
        VhdlInstantiationResult result;
        result.scope = root;
        const auto declarations = design_.vhdl_copy_declarations(root);
        result.declarations.assign(declarations.begin(), declarations.end());
        if (const auto* const maps = design_.vhdl_copy_maps(root)) {
            result.origin = maps->declarations;
            result.types = maps->types;
            result.values = maps->values;
        }
        return result;
    }

    /// The uninstantiated subprogram that the subprogram instantiation
    /// `instance` names (4.4): the generic subprogram of the instance's kind
    /// that its uninstantiated subprogram name denotes. A template declared
    /// in a package and its body in the package body are one template (4.10):
    /// the declaration is taken. Reports and returns nullptr when the name
    /// denotes none or several.
    [[nodiscard]] const vhdl::Declaration* subprogram_template(const vhdl::Declaration& instance)
    {
        const auto wanted = instance.form == vhdl::DeclarationForm::generic_function_instance
            ? vhdl::DeclarationForm::generic_function_template
            : vhdl::DeclarationForm::generic_procedure_template;
        const auto& name = instance.package->template_name;
        std::vector<const vhdl::Declaration*> found;
        const auto consider = [&](const DeclarationId id) {
            const auto* const candidate = design_.vhdl_hir.find_declaration(id);
            if (candidate != nullptr && candidate->form == wanted && candidate->nested_scope
                && std::ranges::find(found, candidate) == found.end()) {
                found.push_back(candidate);
            }
        };
        if (name.selected) {
            consider(*name.selected);
        }
        for (const auto id : name.overloads) {
            consider(id);
        }
        const auto body_of = [&](const vhdl::Declaration& body, const vhdl::Declaration& declaration) {
            const auto* const declaration_unit = regions_.unit_of(declaration.scope);
            const auto* const body_unit = regions_.unit_of(body.scope);
            const auto package_body = declaration_unit != nullptr
                ? regions_.package_body(declaration_unit->id)
                : std::nullopt;
            return body_unit != nullptr && package_body && *package_body == body_unit->id
                && support::vhdl_symbol(body.name) == support::vhdl_symbol(declaration.name);
        };
        std::erase_if(found, [&](const vhdl::Declaration* candidate) {
            return std::ranges::any_of(found, [&](const vhdl::Declaration* other) {
                return other != candidate && body_of(*candidate, *other);
            });
        });
        if (found.size() == 1U) {
            return found.front();
        }
        error(found.empty() ? "FSIM-VHDL-NAME-001" : "FSIM-VHDL-NAME-002",
            "'" + std::string { name.text() }
                + (found.empty() ? "' does not denote an uninstantiated subprogram (4.4)"
                                 : "' denotes more than one uninstantiated subprogram (4.4)"),
            name.source);
        return nullptr;
    }

    /// The template body in package body `body_unit` of the template
    /// declaration `declaration` (4.10): the generic subprogram of the same
    /// kind and designator declared in the package body's region whose
    /// generic clause has formals of the same kinds in order and whose
    /// subprogram has as many formals; nullptr for none or several.
    [[nodiscard]] const vhdl::Declaration* template_body(const vhdl::Declaration& declaration,
        const UnitId body_unit) const
    {
        const auto body_scope = regions_.unit_scope(body_unit);
        const auto* const items = design_.vhdl_unit_items(body_unit);
        if (!body_scope || items == nullptr || declaration.children.empty()) {
            return nullptr;
        }
        const auto shape = [&](const vhdl::Declaration& candidate) {
            std::vector<vhdl::DeclarationForm> forms;
            std::size_t formals { };
            for (const auto child : candidate.children) {
                const auto* const record = design_.vhdl_hir.find_declaration(child);
                if (record == nullptr) {
                    continue;
                }
                if (record->callable) {
                    formals = record->callable->formals.size();
                } else {
                    forms.push_back(record->form);
                }
            }
            return std::pair { forms, formals };
        };
        const auto wanted = shape(declaration);
        const vhdl::Declaration* found = nullptr;
        for (const auto position : items->declarations) {
            const auto& candidate = design_.vhdl_hir.declarations()[position];
            if (candidate.scope != *body_scope || candidate.form != declaration.form
                || !candidate.nested_scope
                || support::vhdl_symbol(candidate.name) != support::vhdl_symbol(declaration.name)
                || shape(candidate) != wanted) {
                continue;
            }
            if (found != nullptr) {
                return nullptr;
            }
            found = &candidate;
        }
        return found;
    }

    /// The body copy of subprogram instance `id` of `unit` (4.4) when its
    /// copied subprogram has no body and its template's body is in the
    /// package body of the template's package; `made` tells whether one was
    /// copied.
    [[nodiscard]] bool copy_subprogram_body(const DeclarationId id, const UnitId unit, bool& made)
    {
        made = false;
        const auto* const instance = design_.vhdl_hir.find_declaration(id);
        if (instance == nullptr || !instance->package || !instance->nested_scope) {
            return true;
        }
        const auto root = *instance->nested_scope;
        const auto* const subprogram = vhdl_instance_subprogram(design_, *instance);
        if (subprogram == nullptr || subprogram->callable->defined || subprogram->completion
            || !subprogram->instance_origin) {
            return true;
        }
        const auto owner = design_.declaration_owner(*subprogram->instance_origin);
        const auto* const template_declaration
            = owner ? design_.vhdl_hir.find_declaration(*owner) : nullptr;
        if (template_declaration == nullptr || !template_declaration->nested_scope) {
            return true;
        }
        const auto* const template_unit = regions_.unit_of(template_declaration->scope);
        const auto body_unit
            = template_unit != nullptr ? regions_.package_body(template_unit->id) : std::nullopt;
        if (!body_unit) {
            return true;
        }
        const auto* const body = template_body(*template_declaration, *body_unit);
        if (body == nullptr) {
            return true;
        }
        const auto body_scope = *body->nested_scope;
        VhdlPackageInstantiation request;
        request.template_unit = *body_unit;
        request.template_scope = body_scope;
        request.target_unit = unit;
        request.target_parent = root;
        request.name = instance->name;
        // `instance` points into the declaration table, which grows.
        const vhdl::Declaration bound_instance = *instance;
        auto existing = copy_members(root);
        request.declaration_copies = &existing.origin;
        request.type_copies = &existing.types;
        request.value_copies = &existing.values;
        bound_copy_ = &existing;
        const bool bound = bind_actuals(bound_instance, body_scope, request);
        bound_copy_ = nullptr;
        if (!bound) {
            return false;
        }
        std::string message;
        auto body_copy = instantiate_vhdl_package(design_, request, message);
        if (!body_copy) {
            error("FSIM-VHDL-INST-002",
                "subprogram instantiation '" + bound_instance.name + "' (body): " + message,
                bound_instance.source);
            return false;
        }
        pair_bodies(existing.origin, body_copy->declarations);
        design_.mutable_vhdl().note_structure_changed();
        made = true;
        return true;
    }

    /// The body copy of one instantiation (copy_instance_bodies).
    [[nodiscard]] bool copy_instance_body(const DeclarationId local, const UnitId unit,
        const std::unordered_set<std::uint32_t>& done, std::vector<DeclarationId>& made)
    {
        const auto view = design_.find_unit(unit);
        const auto* const unit_record = view ? view->vhdl : nullptr;
        if (unit_record == nullptr) {
            return true;
        }
        vhdl::Declaration synthesized;
        const vhdl::Declaration* instance = nullptr;
        if (local.valid()) {
            instance = design_.vhdl_hir.find_declaration(local);
        } else if (unit_record->package_instance) {
            synthesized.form = vhdl::DeclarationForm::package_instance;
            synthesized.package = *unit_record->package_instance;
            synthesized.scope = unit_record->scope;
            synthesized.source = unit_record->source;
            synthesized.name = unit_record->name;
            instance = &synthesized;
        }
        if (instance == nullptr || !instance->package) {
            return true;
        }
        // A copied instantiation names its template as the template
        // declaration does (4.9).
        const auto* const origin = instance->instance_origin
            ? design_.vhdl_hir.find_declaration(*instance->instance_origin)
            : nullptr;
        const auto template_region = lookup_.template_region(
            lookup_.instance_template(origin != nullptr ? *origin : *instance));
        if (!template_region) {
            return true;
        }
        // The template's body: the secondary unit of a primary package, or
        // the package body declared with a package declaration that is a
        // declarative item (4.8).
        std::optional<std::pair<UnitId, ScopeId>> body;
        if (template_region->declaration) {
            const auto local_body = regions_.local_package_body(*template_region->declaration);
            const auto* const body_declaration
                = local_body ? design_.vhdl_hir.find_declaration(*local_body) : nullptr;
            const auto& scopes = design_.semantics.scopes();
            if (body_declaration != nullptr && body_declaration->nested_scope
                && body_declaration->nested_scope->value() < scopes.size()) {
                body.emplace(scopes[body_declaration->nested_scope->value()].unit,
                    *body_declaration->nested_scope);
            }
        } else if (const auto body_unit = regions_.package_body(template_region->unit)) {
            if (const auto body_scope = regions_.unit_scope(*body_unit)) {
                body.emplace(*body_unit, *body_scope);
            }
        }
        if (!body) {
            return true;
        }
        const auto template_scope = std::optional { template_region->scope };
        const auto region = local.valid() ? instance->nested_scope : std::optional { unit_record->scope };
        if (!region) {
            return true;
        }
        VhdlPackageInstantiation request;
        request.template_unit = template_region->unit;
        request.template_scope = *template_scope;
        request.target_unit = unit;
        if (local.valid()) {
            request.target_parent = instance->scope;
        } else {
            request.target_scope = unit_record->scope;
        }
        request.name = instance->name;
        const auto name = instance->name;
        const auto source = instance->source;
        // `instance` may point into the declaration table, which grows.
        const vhdl::Declaration bound_instance = *instance;
        auto existing = copy_members(*region);
        bound_copy_ = &existing;
        const bool bound = bind_actuals(bound_instance, *template_scope, request);
        bound_copy_ = nullptr;
        if (!bound) {
            return false;
        }
        return copy_template_body(body->first, body->second, request, existing, name, source,
            done, &made);
    }

public:

    /// A design-unit package instantiation `package X is new G generic map
    /// (...)` (4.9): the unit, analyzed (its context clause, uninstantiated
    /// package name and generic map actuals resolved in its own context,
    /// 6.5.7.2), receives the generic-mapped copy of G's region in its own
    /// unit scope, as a package declaration's region, then the copy of G's
    /// body.
    [[nodiscard]] bool instantiate_unit(const UnitId unit,
        const std::unordered_set<std::uint32_t>& done)
    {
        const auto unit_scope = regions_.unit_scope(unit);
        const auto* const record = unit_scope ? regions_.unit_of(*unit_scope) : nullptr;
        if (record == nullptr || !record->package_instance) {
            return true;
        }
        vhdl::Declaration instance;
        instance.form = vhdl::DeclarationForm::package_instance;
        instance.package = *record->package_instance;
        instance.scope = *unit_scope;
        instance.source = record->source;
        instance.name = record->name;
        const auto template_region
            = lookup_.template_region(lookup_.instance_template(instance));
        if (!template_region) {
            error("FSIM-VHDL-NAME-001",
                "'" + std::string { instance.package->template_name.text() }
                    + "' does not denote an uninstantiated package",
                instance.package->template_name.source);
            return false;
        }
        const auto template_scope = std::optional { template_region->scope };
        const auto template_unit_scope = regions_.unit_scope(template_region->unit);
        const auto* const template_record
            = template_unit_scope ? regions_.unit_of(*template_unit_scope) : nullptr;
        if (template_record == nullptr
            || !(template_record->analyzed || done.contains(template_region->unit.value()))) {
            // 13.5: design units are analyzed in order; the uninstantiated
            // package precedes its instantiation.
            error("FSIM-VHDL-INST-001",
                "the uninstantiated package '"
                    + std::string { instance.package->template_name.text() }
                    + "' is not analyzed before its instantiation (13.5)",
                instance.package->template_name.source);
            return false;
        }
        VhdlPackageInstantiation request;
        request.template_unit = template_region->unit;
        request.template_scope = *template_scope;
        request.target_unit = unit;
        request.target_scope = *unit_scope;
        request.name = record->name;
        const auto name = record->name;
        const auto source = record->source;
        if (!bind_actuals(instance, *template_scope, request)) {
            return false;
        }
        std::string message;
        auto copy = instantiate_vhdl_package(design_, request, message);
        if (!copy) {
            error("FSIM-VHDL-INST-002", "package instantiation '" + name + "': " + message,
                source);
            return false;
        }
        design_.mutable_vhdl().note_structure_changed();
        return !failed_;
    }

private:
    /// The copy maps of the copy region rooted at `root` (a local or
    /// design-unit package instance, 4.9; copy_members), kept for the
    /// analysis (VhdlGenericActual::package_copy points at them); none for
    /// a region without copies.
    [[nodiscard]] const VhdlInstantiationResult* region_copy(const ScopeId root)
    {
        const auto key = root.value();
        if (const auto found = region_copies_.find(key); found != region_copies_.end()) {
            return &found->second;
        }
        auto copy = copy_members(root);
        if (copy.origin.empty()) {
            return nullptr;
        }
        return &region_copies_.emplace(key, std::move(copy)).first->second;
    }

    /// Sets the completion of each subprogram declaration copy (values of
    /// `copies`) to the subprogram body among `bodies` that conforms to it
    /// (4.10): the same designator symbol, function or procedure, and
    /// formals and result of the same types in order.
    void pair_bodies(const std::unordered_map<std::uint32_t, std::uint32_t>& copies,
        const std::vector<DeclarationId>& bodies)
    {
        std::vector<DeclarationId> declarations;
        declarations.reserve(copies.size());
        for (const auto& [template_id, copy_id] : copies) {
            (void)template_id;
            declarations.push_back(DeclarationId::from_index(copy_id));
        }
        // A body of the package body region that corresponds to the
        // declaration's own region (4.7: the body's region is an extension
        // of the declaration's; nested instance regions have their own
        // bodies).
        const auto& scopes = design_.semantics.scopes();
        complete_subprograms(declarations, bodies,
            [&](const vhdl::Declaration& declaration, const vhdl::Declaration& body) {
                return body.scope.valid() && body.scope.value() < scopes.size()
                    && scopes[body.scope.value()].parent == std::optional { declaration.scope };
            });
    }

    /// 4.8, 4.10: each subprogram declaration of `declarations` without a
    /// body is completed by the conforming subprogram body of `bodies` (same
    /// designator and kind, profiles of the same types) in the region
    /// `in_body_region` accepts.
    template <typename BodyRegion>
    void complete_subprograms(const std::vector<DeclarationId>& declarations,
        const std::vector<DeclarationId>& bodies, const BodyRegion& in_body_region)
    {
        const Types types { design_ };
        const auto symbol_of = [](const vhdl::Declaration& declaration) {
            return support::vhdl_symbol(declaration.name);
        };
        const auto profile = [&](const vhdl::Declaration& declaration) {
            std::vector<vhdl::TypeIdentity> result;
            for (const auto formal : declaration.callable->formals) {
                const auto* const record = design_.vhdl_hir.find_declaration(formal);
                result.push_back(record == nullptr ? vhdl::TypeIdentity { }
                                                   : types.of_object(*record));
            }
            if (declaration.callable->return_type) {
                result.push_back(types.of_subtype(*declaration.callable->return_type));
            }
            return result;
        };
        std::unordered_map<std::uint32_t, std::vector<const vhdl::Declaration*>> by_symbol;
        for (const auto id : bodies) {
            const auto* const body = design_.vhdl_hir.find_declaration(id);
            if (body != nullptr && body->callable && body->callable->defined) {
                by_symbol[symbol_of(*body).index()].push_back(body);
            }
        }
        std::vector<std::pair<DeclarationId, DeclarationId>> completions;
        for (const auto declaration_id : declarations) {
            const auto* const declaration = design_.vhdl_hir.find_declaration(declaration_id);
            if (declaration == nullptr || !declaration->callable
                || declaration->callable->defined || declaration->completion) {
                continue;
            }
            const auto found = by_symbol.find(symbol_of(*declaration).index());
            if (found == by_symbol.end()) {
                continue;
            }
            const auto wanted = profile(*declaration);
            for (const auto* const body : found->second) {
                if (body->callable->function == declaration->callable->function
                    && in_body_region(*declaration, *body)
                    && profile(*body) == wanted) {
                    completions.emplace_back(declaration->id, body->id);
                    break;
                }
            }
        }
        auto& table = design_.mutable_vhdl().mutable_declarations();
        for (const auto& [declaration, body] : completions) {
            const auto* const found = design_.vhdl_hir.find_declaration(declaration);
            if (found == nullptr) {
                continue;
            }
            table[static_cast<std::size_t>(found - design_.vhdl_hir.declarations().data())]
                .completion = body;
        }
    }

    /// 6.5.7.2: the actual of each formal generic of the template whose
    /// region is `template_scope`, from the instantiation's generic map
    /// (named formals by their designator's symbol among the formals,
    /// positional ones by position), else the formal's default.
    /// The subtype an actual `O'SUBTYPE` denotes (16.2.2: the subtype of
    /// the object O that the analyzed prefix name selects); none for any
    /// other actual.
    [[nodiscard]] std::optional<vhdl::SubtypeIndication> subtype_attribute_actual(
        const ExpressionId id) const
    {
        const auto* const expression = design_.vhdl_hir.find_expression(id);
        if (expression == nullptr || expression->operands.size() != 1U
            || !expression->text.starts_with('\'')
            || predefined_attribute(support::vhdl_symbol(std::string_view { expression->text }.substr(1U)),
                   edition_of(regions_, expression->scope))
                != vhdl::PredefinedAttribute::subtype) {
            return std::nullopt;
        }
        const auto* const prefix = design_.vhdl_hir.find_expression(expression->operands.front());
        const auto* const object = prefix != nullptr && prefix->referenced_name
                && prefix->referenced_name->selected
            ? design_.vhdl_hir.find_declaration(*prefix->referenced_name->selected)
            : nullptr;
        if (object == nullptr || !vhdl::is_value_object_form(object->form) || !object->subtype) {
            return std::nullopt;
        }
        return *object->subtype;
    }

    [[nodiscard]] bool bind_actuals(const vhdl::Declaration& instance,
        const ScopeId template_scope, VhdlPackageInstantiation& request)
    {
        std::vector<const vhdl::Declaration*> formals;
        const auto* const unit = regions_.unit_of(template_scope);
        const auto* const items = unit == nullptr ? nullptr : design_.vhdl_unit_items(unit->id);
        if (items == nullptr) {
            return false;
        }
        for (const auto position : items->declarations) {
            const auto& declaration = design_.vhdl_hir.declarations()[position];
            if (declaration.scope != template_scope) {
                continue;
            }
            switch (declaration.form) {
            case vhdl::DeclarationForm::generic_constant:
            case vhdl::DeclarationForm::generic_type:
            case vhdl::DeclarationForm::generic_function:
            case vhdl::DeclarationForm::generic_procedure:
            case vhdl::DeclarationForm::generic_package:
                formals.push_back(&declaration);
                break;
            default:
                break;
            }
        }
        const GenericMapSite site { instance.package->generic_map, instance.name,
            instance.scope, instance.source, true, true };
        return bind_generic_map(site, formals, request.actuals, nullptr);
    }

    /// A generic map and the place it is written (6.5.7.2): a package or
    /// subprogram instantiation's (errors reported here, generic package
    /// actuals bound), or a component, entity or block instantiation's
    /// (errors left to the elaboration of the instance, generic packages
    /// bound by the interface-package substitution).
    struct GenericMapSite {
        std::span<const vhdl::Association> map;
        std::string_view name;
        ScopeId scope;
        SourceSpanId source;
        bool report { };
        bool packages { };
    };

    /// The actuals of `formals` (a generic clause, in order) that the
    /// generic map of `site` associates (6.5.7.1-6.5.7.2), one per formal in
    /// `actuals`; `bound`, when given, receives each formal's association
    /// position in the map (none for an unassociated formal). One binder
    /// for 4.9 package copies, 4.4 subprogram copies and the generic maps of
    /// component and entity instantiations (gate BD2 K4 C4b).
    [[nodiscard]] bool bind_generic_map(const GenericMapSite& site,
        const std::span<const vhdl::Declaration* const> formals,
        std::vector<VhdlGenericActual>& actuals,
        std::vector<std::optional<std::size_t>>* const bound_positions)
    {
        std::vector<const vhdl::Association*> bound(formals.size(), nullptr);
        if (bound_positions != nullptr) {
            bound_positions->assign(formals.size(), std::nullopt);
        }
        std::size_t positional { };
        for (std::size_t position { }; position < site.map.size(); ++position) {
            const auto& association = site.map[position];
            std::optional<std::size_t> index;
            if (association.formal) {
                // A formal designator denotes the formal generic declared with
                // that designator (6.5.7.1): compared by interned symbol; an
                // operator symbol designates the operator (`"+" => f`, 4.5.2).
                const auto unquoted = [](std::string_view text) {
                    return text.size() >= 2U && text.front() == '"' && text.back() == '"'
                        ? text.substr(1U, text.size() - 2U)
                        : text;
                };
                const auto designator = support::vhdl_symbol(unquoted(association.formal->text()));
                for (std::size_t i { }; i < formals.size(); ++i) {
                    if (support::vhdl_symbol(unquoted(formals[i]->name)) == designator) {
                        index = i;
                        break;
                    }
                }
            } else if (positional < formals.size()) {
                index = positional++;
            }
            if (!index || bound[*index] != nullptr) {
                if (site.report) {
                    error("FSIM-VHDL-INST-003",
                        "the generic map of '" + std::string { site.name }
                            + "' associates no formal generic or one formal twice (6.5.7.2)",
                        association.source);
                }
                return false;
            }
            bound[*index] = &association;
            if (bound_positions != nullptr) {
                (*bound_positions)[*index] = position;
            }
        }
        // The instantiating unit's edition (canonical types, owner 11-23).
        const auto* const site_unit = regions_.unit_of(site.scope);
        const Types types { design_,
            site_unit == nullptr ? std::string { } : site_unit->standard };
        // By a formal generic type's TypeDefinition id value: its actual's
        // type (the profile of a later formal subprogram is read with it).
        std::unordered_map<std::uint32_t, vhdl::TypeIdentity> substitution;
        // The same by the formal generic type's declaration id value.
        std::unordered_map<std::uint32_t, vhdl::TypeIdentity> substitution_by_declaration;
        for (std::size_t i { }; i < formals.size(); ++i) {
            const auto& formal = *formals[i];
            const auto* const association = bound[i];
            VhdlGenericActual actual;
            actual.formal = formal.id;
            const bool box = association == nullptr
                || association->kind == vhdl::AssociationKind::default_box;
            // A formal copy (6.5.5): an open formal stays a formal.
            if (formal_copy_ && box) {
                actual.keep_formal = true;
                actuals.push_back(std::move(actual));
                continue;
            }
            switch (formal.form) {
            case vhdl::DeclarationForm::generic_constant:
                if (!box && association->expression) {
                    actual.value = association->expression;
                }
                break;
            case vhdl::DeclarationForm::generic_type:
                if (!box && association->type) {
                    actual.type = association->type;
                } else if (const auto object_subtype = !box && association->expression
                        ? subtype_attribute_actual(*association->expression)
                        : std::nullopt) {
                    // `x'subtype` (16.2.2): the subtype of the object.
                    actual.type = *object_subtype;
                } else if (!box && association->expression) {
                    // A type mark the parser took for an expression (it
                    // cannot tell a formal type from a formal constant): the
                    // subtype it denotes (6.5.7.2, 6.3).
                    const auto* expression
                        = design_.vhdl_hir.find_expression(*association->expression);
                    // `T(7 downto 0)` parsed as a slice of the name T: the
                    // mark is the prefix, the range its index constraint.
                    const vhdl::Expression* sliced = nullptr;
                    if (expression != nullptr && expression->kind == vhdl::ExpressionKind::slice
                        && expression->operands.size() == 3U) {
                        sliced = expression;
                        expression = design_.vhdl_hir.find_expression(expression->operands[0]);
                    }
                    if (expression != nullptr && expression->referenced_name
                        && (expression->kind == vhdl::ExpressionKind::name
                            || expression->kind == vhdl::ExpressionKind::call
                            || expression->kind == vhdl::ExpressionKind::index)
                        && (expression->referenced_name->selected
                            || expression->referenced_name->standard
                                != support::StandardDeclaration::none)) {
                        vhdl::SubtypeIndication subtype;
                        // `T(7 downto 0)`: an index constraint of the mark
                        // (5.3.2.2, 6.3).
                        if (sliced != nullptr) {
                            slice_constraint(*sliced, subtype);
                        } else if (expression->kind != vhdl::ExpressionKind::name
                            && !index_constraints(*expression, subtype)) {
                            if (site.report) {
                                error("FSIM-VHDL-INST-002",
                                    "package instantiation '" + std::string { site.name }
                                        + "': the actual of formal generic type '" + formal.name
                                        + "' is not a subtype indication (6.5.7.2)",
                                    association->source);
                            }
                            return false;
                        }
                        const auto& mark = *expression->referenced_name;
                        subtype.written_type_mark = mark;
                        subtype.type_mark.spelling = std::string { mark.text() };
                        subtype.type_mark.source = mark.source;
                        subtype.type_mark.target = vhdl::mark_target(design_.vhdl_hir, mark);
                        // A mark selecting another instance's copy of a
                        // formal generic type (`subtype T is <actual>`, no
                        // type of its own) denotes that actual subtype: the
                        // copy's indication is the actual (6.3, 6.5.7.2), so
                        // every route to it gives the same subtype.
                        while (mark.selected && subtype.constraints.empty()
                            && subtype.element_constraints.empty()) {
                            const auto* const copied
                                = design_.vhdl_hir.find_declaration(*subtype.written_type_mark->selected);
                            if (copied == nullptr || copied->form != vhdl::DeclarationForm::subtype
                                || copied->declared_type || !copied->subtype || !copied->instance_origin) {
                                break;
                            }
                            const auto* const origin = design_.vhdl_hir.find_declaration(*copied->instance_origin);
                            if (origin == nullptr || !vhdl::is_interface_type(origin->form)
                                || *copied->subtype == subtype) {
                                break;
                            }
                            subtype = *copied->subtype;
                            if (!subtype.written_type_mark || !subtype.written_type_mark->selected) {
                                break;
                            }
                        }
                        // The actual is a subtype of the type its mark
                        // denotes, with that subtype's executable properties
                        // (domain, width, signedness; 6.3, 6.5.7.2).
                        if (const auto* const scope = design_.find_scope(expression->scope);
                            scope != nullptr) {
                            const CompiledDesignResolver resolver { design_, scope->unit };
                            if (const auto effective
                                = resolver.effective_vhdl_subtype(subtype, expression->scope)) {
                                subtype.domain = effective->domain;
                                subtype.executable_width = effective->executable_width;
                                subtype.integer_storage_width = effective->integer_storage_width;
                                subtype.signed_value = effective->signed_value;
                                subtype.builtin_type = effective->builtin_type;
                                subtype.unconstrained = effective->unconstrained;
                                subtype.provided_type = effective->provided_type;
                            }
                        }
                        actual.type = std::move(subtype);
                    }
                }
                if (actual.type) {
                    actual.type_identity = types.of_subtype(*actual.type);
                    if (formal.declared_type) {
                        substitution.emplace(formal.declared_type->value(), actual.type_identity);
                    }
                    substitution_by_declaration.emplace(formal.id.value(), actual.type_identity);
                    actual.type_operations = type_operations(types, actual.type_identity);
                    // The anonymous parts denote the actual's parts (6.5.3).
                    actual.parts = vhdl_generic_type_parts(design_, types, formal,
                        actual.type_identity);
                    for (const auto& part : actual.parts) {
                        const auto* const part_declaration
                            = design_.vhdl_hir.find_declaration(part.declaration);
                        if (part_declaration != nullptr && part_declaration->declared_type) {
                            substitution.emplace(
                                part_declaration->declared_type->value(), part.identity);
                        }
                        substitution_by_declaration.emplace(
                            part.declaration.value(), part.identity);
                    }
                }
                break;
            case vhdl::DeclarationForm::generic_function:
            case vhdl::DeclarationForm::generic_procedure:
                bind_subprogram(site, formal, box ? nullptr : association, types,
                    substitution, substitution_by_declaration, actual);
                break;
            case vhdl::DeclarationForm::generic_package:
                if (site.packages && !box && association->expression) {
                    const auto* const expression
                        = design_.vhdl_hir.find_expression(*association->expression);
                    const VhdlInstantiationResult* members = nullptr;
                    // A body copy made when the design is elaborated: the
                    // instance's copy declares the formal package denoting
                    // the actual's region (6.5.5; made when the instance was
                    // analyzed), no name is resolved again.
                    const auto* const formal_copy = [&]() -> const vhdl::Declaration* {
                        if (bound_copy_ == nullptr) {
                            return nullptr;
                        }
                        const auto found = bound_copy_->origin.find(formal.id.value());
                        return found == bound_copy_->origin.end()
                            ? nullptr
                            : design_.vhdl_hir.find_declaration(
                                  DeclarationId::from_index(found->second));
                    }();
                    if (formal_copy != nullptr && formal_copy->nested_scope) {
                        const auto region = *formal_copy->nested_scope;
                        actual.package_region = region;
                        members = region_copy(region);
                    } else if (expression != nullptr && expression->referenced_name
                        && expression->referenced_name->selected) {
                        const auto actual_instance = *expression->referenced_name->selected;
                        actual.package = actual_instance;
                        if (const auto found = instance_members_->find(actual_instance.value());
                            found != instance_members_->end()) {
                            members = &found->second;
                        }
                        if (const auto* const declared
                            = design_.vhdl_hir.find_declaration(actual_instance);
                            declared != nullptr && declared->nested_scope) {
                            actual.package_region = declared->nested_scope;
                            if (members == nullptr) {
                                members = region_copy(*declared->nested_scope);
                            }
                        }
                    } else if (expression != nullptr && expression->referenced_name) {
                        // A design-unit package instantiation (4.9) as the
                        // actual (`fixed_pkg => IEEE.fixed_pkg`).
                        const auto denotation = lookup_.denote_name(*expression->referenced_name,
                            expression->scope, regions_.end(expression->source));
                        const auto* const unit_record = denotation.kind == Denotation::Kind::unit
                            ? [&]() -> const vhdl::Unit* {
                                  const auto scope = regions_.unit_scope(denotation.unit);
                                  return scope ? regions_.unit_of(*scope) : nullptr;
                              }()
                            : nullptr;
                        if (unit_record != nullptr && unit_record->package_instance) {
                            members = region_copy(unit_record->scope);
                            actual.package_region = unit_record->scope;
                        }
                    }
                    if (members != nullptr) {
                        {
                            actual.package_copy = members;
                            // `g.T` for a formal generic type T of the actual's
                            // template denotes the actual's subtype (6.5.5).
                            for (const auto& [template_id, copy_id] : members->origin) {
                                const auto* const original = design_.vhdl_hir.find_declaration(
                                    DeclarationId::from_index(template_id));
                                const auto* const copied = design_.vhdl_hir.find_declaration(
                                    DeclarationId::from_index(copy_id));
                                if (original == nullptr || copied == nullptr
                                    || !vhdl::is_interface_type(original->form)
                                    || !copied->subtype) {
                                    continue;
                                }
                                actual.package_type_subtypes.emplace(
                                    template_id, &*copied->subtype);
                                if (original->declared_type) {
                                    actual.package_type_identities.emplace(
                                        original->declared_type->value(),
                                        types.of_subtype(*copied->subtype));
                                }
                            }
                        }
                    }
                }
                break;
            default:
                break;
            }
            actuals.push_back(std::move(actual));
        }
        return true;
    }

    /// The operator designator of an operator symbol (`"="` / `=`), or
    /// empty for an identifier.
    [[nodiscard]] static std::string operator_designator(std::string_view text)
    {
        if (text.size() >= 2U && text.front() == '"' && text.back() == '"') {
            text = text.substr(1U, text.size() - 2U);
        }
        if (text.empty() || std::isalpha(static_cast<unsigned char>(text.front())) != 0) {
            // and/or/... are operator symbols written as words.
            static constexpr std::string_view words[] { "and", "or", "nand", "nor", "xor",
                "xnor", "not", "abs", "mod", "rem", "sll", "srl", "sla", "sra", "rol", "ror" };
            std::string lowered;
            for (const char c : text) {
                lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
            }
            return std::ranges::find(words, lowered) != std::end(words) ? lowered : std::string { };
        }
        return std::string { text };
    }

    /// 6.5.7.2, 6.5.6.2: the actual of formal generic subprogram `formal`:
    /// the subprogram the association's name denotes, else (box or
    /// `is <>`) the subprogram visible at the instantiation with the
    /// formal's designator; either way the one whose parameter and result
    /// type profile is the formal's after its formal generic types are
    /// replaced by their actuals (`substitution`). An explicit declaration
    /// hides an implicit predefined homograph (12.3); a predefined
    /// operation (STANDARD row, implicit operation of a type) has no
    /// declaration and is recorded by identity. Leaves `actual` unbound
    /// when nothing fits (the copy reports INST-002).
    void bind_subprogram(const GenericMapSite& site, const vhdl::Declaration& formal,
        const vhdl::Association* association, const Types& types,
        const std::unordered_map<std::uint32_t, vhdl::TypeIdentity>& substitution,
        const std::unordered_map<std::uint32_t, vhdl::TypeIdentity>& substitution_by_declaration,
        VhdlGenericActual& actual)
    {
        if (!formal.callable) {
            return;
        }
        const Operations operations { types };
        auto wanted = operations.of_declaration(formal);
        // A formal's or the result's subtype whose mark denotes a formal
        // generic type has the actual's type (6.5.3); the typing gives an
        // interface type no type of its own.
        const auto substituted = [&](const std::optional<vhdl::SubtypeIndication>& subtype,
                                     vhdl::TypeIdentity& type) {
            if (subtype && subtype->written_type_mark && subtype->written_type_mark->selected) {
                if (const auto found
                    = substitution_by_declaration.find(subtype->written_type_mark->selected->value());
                    found != substitution_by_declaration.end()) {
                    type = found->second;
                    return;
                }
            }
            if (type.kind == vhdl::TypeIdentity::Kind::declared && type.declared.valid()) {
                if (const auto found = substitution.find(type.declared.value());
                    found != substitution.end()) {
                    type = found->second;
                }
            }
        };
        for (std::size_t index { }; index < wanted.parameters.size()
             && index < formal.callable->formals.size(); ++index) {
            const auto* const parameter = design_.vhdl_hir.find_declaration(formal.callable->formals[index]);
            substituted(parameter == nullptr ? std::optional<vhdl::SubtypeIndication> { }
                                             : parameter->subtype,
                wanted.parameters[index]);
        }
        substituted(formal.callable->return_type, wanted.result);
        const auto fits = [&](const Profile& profile) {
            return profile.parameters == wanted.parameters && profile.result == wanted.result;
        };

        const vhdl::Name* name = nullptr;
        std::string designator_text;
        if (association != nullptr && association->expression) {
            const auto* const expression = design_.vhdl_hir.find_expression(*association->expression);
            if (expression == nullptr) {
                return;
            }
            if (expression->referenced_name) {
                name = &*expression->referenced_name;
                designator_text = operator_designator(name->text());
            } else if (expression->kind == vhdl::ExpressionKind::string_literal) {
                designator_text = operator_designator(expression->text);
                if (designator_text.empty()) {
                    return;
                }
            } else {
                return;
            }
        } else if (formal.callable->default_box) {
            designator_text = operator_designator(formal.name);
        } else if (formal.callable->default_callable) {
            name = &*formal.callable->default_callable;
            designator_text = operator_designator(name->text());
        } else {
            return;
        }

        std::vector<DeclarationId> explicit_ids;
        if (name != nullptr) {
            for (const auto id : name->overloads) {
                explicit_ids.push_back(id);
            }
            if (name->selected) {
                explicit_ids.push_back(*name->selected);
            }
        }
        const bool simple = name == nullptr || name->text().find('.') == std::string_view::npos;
        std::optional<Resolution> resolution;
        if (simple) {
            const auto designator = name != nullptr ? name->symbol
                : support::vhdl_symbol(designator_text.empty() ? formal.name : designator_text);
            resolution = lookup_.visible(designator, site.scope, regions_.begin(site.source));
            if (name == nullptr || explicit_ids.empty()) {
                for (const auto id : resolution->candidates) {
                    explicit_ids.push_back(id);
                }
            }
        }
        // A candidate declared in a unit of this run before the
        // instantiation (12.3) has its profile's names resolved here: the
        // walk of its unit comes after the instantiation (which it needs).
        for (const auto id : explicit_ids) {
            const auto* const candidate = design_.vhdl_hir.find_declaration(id);
            const auto* const unit = candidate == nullptr ? nullptr : regions_.unit_of(candidate->scope);
            if (unit != nullptr && !unit->analyzed && candidate->callable) {
                visit_declaration_names(design_.vhdl_hir, id,
                    [&](const NameSite& site) { resolve(site); });
            }
        }
        // Explicit subprograms first (they hide predefined homographs).
        std::optional<DeclarationId> chosen;
        for (auto id : explicit_ids) {
            const auto* candidate = design_.vhdl_hir.find_declaration(id);
            // A subprogram instance denotes the subprogram its copy declares
            // (4.4).
            if (candidate != nullptr) {
                if (const auto* const subprogram = vhdl_instance_subprogram(design_, *candidate)) {
                    candidate = subprogram;
                    id = subprogram->id;
                }
            }
            if (candidate == nullptr || !candidate->callable
                || candidate->callable->function != formal.callable->function
                || !fits(operations.of_declaration(*candidate))) {
                continue;
            }
            // A subprogram declaration and its body are one subprogram
            // (4.2.1); the body is the one elaboration executes.
            if (!chosen || candidate->callable->defined) {
                chosen = id;
            }
        }
        if (chosen) {
            actual.subprogram = chosen;
            return;
        }
        // A predefined function that is not an operator (TO_STRING,
        // MINIMUM, ...: 5.2.6, 16.3) is named by its identifier.
        std::string identifier;
        if (designator_text.empty()) {
            const std::string_view text = name != nullptr ? name->text() : std::string_view { formal.name };
            if (!text.empty() && std::isalpha(static_cast<unsigned char>(text.front())) != 0
                && text.find('.') == std::string_view::npos) {
                for (const char c : text) {
                    identifier.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
                }
            }
        }
        if (!resolution || (designator_text.empty() && identifier.empty())) {
            return;
        }
        const auto symbol = support::vhdl_symbol(designator_text.empty() ? identifier : designator_text);
        const auto edition = edition_of(regions_, site.scope);
        for (const auto& entry : resolution->standard) {
            if (entry.kind == StandardEntry::Kind::function
                && fits(operations.of_standard(entry.declaration))) {
                actual.subprogram_standard = entry.declaration;
                actual.subprogram_designator = designator_text;
                actual.subprogram_identifier = identifier;
                return;
            }
        }
        for (const auto id : resolution->implicit) {
            const auto* const type = design_.vhdl_hir.find_declaration(id);
            if (type == nullptr) {
                continue;
            }
            for (const auto& profile : operations.implicit(*type, symbol, edition)) {
                if (fits(profile)) {
                    actual.subprogram_operation = profile.operation;
                    actual.subprogram_designator = designator_text;
                    actual.subprogram_identifier = identifier;
                    return;
                }
            }
        }
    }

    /// The index constraint of a type actual `T(l to r)` the parser made a
    /// slice of the name T (operands: prefix, left, right).
    void slice_constraint(const vhdl::Expression& slice, vhdl::SubtypeIndication& subtype) const
    {
        vhdl::RangeConstraint range;
        range.kind = vhdl::RangeKind::array_index;
        range.left_expression = slice.operands[1];
        range.right_expression = slice.operands[2];
        range.descending = slice.range_direction == vhdl::WrittenRangeDirection::downto;
        range.source = slice.source;
        range.left = integer_literal(slice.operands[1]);
        range.right = integer_literal(slice.operands[2]);
        subtype.constraints.push_back(range);
        subtype.unconstrained = false;
    }

    [[nodiscard]] std::optional<std::int64_t> integer_literal(const ExpressionId id) const
    {
        const auto* const bound = design_.vhdl_hir.find_expression(id);
        if (bound == nullptr || bound->kind != vhdl::ExpressionKind::integer_literal) {
            return std::nullopt;
        }
        std::int64_t value { };
        const auto* const end = bound->text.data() + bound->text.size();
        const auto parsed = std::from_chars(bound->text.data(), end, value);
        return parsed.ec == std::errc { } && parsed.ptr == end ? std::optional { value } : std::nullopt;
    }

    /// The index constraint `T(r1, r2, ...)` of a type actual written as a
    /// call or index expression (5.3.2.2): each operand a range `l to r` /
    /// `l downto r`. False when an operand is no such range.
    [[nodiscard]] bool index_constraints(const vhdl::Expression& expression,
        vhdl::SubtypeIndication& subtype) const
    {
        for (const auto operand_id : expression.operands) {
            const auto* const operand = design_.vhdl_hir.find_expression(operand_id);
            if (operand == nullptr || operand->kind != vhdl::ExpressionKind::binary
                || operand->range_direction == vhdl::WrittenRangeDirection::none
                || operand->operands.size() != 2U) {
                return false;
            }
            vhdl::RangeConstraint range;
            range.kind = vhdl::RangeKind::array_index;
            range.left_expression = operand->operands[0];
            range.right_expression = operand->operands[1];
            range.descending = operand->range_direction == vhdl::WrittenRangeDirection::downto;
            range.source = operand->source;
            range.left = integer_literal(operand->operands[0]);
            range.right = integer_literal(operand->operands[1]);
            subtype.constraints.push_back(range);
        }
        subtype.unconstrained = false;
        return !subtype.constraints.empty();
    }

    /// By package instantiation declaration id value: its copy maps (each
    /// template declaration, TypeDefinition and value; instantiate(); shared
    /// by the waves).
    std::unordered_map<std::uint32_t, VhdlInstantiationResult>* instance_members_ { };
    // Set while the actuals of a body copy are bound (copy_instance_body):
    // the instance's existing copy (formal packages' actual regions).
    const VhdlInstantiationResult* bound_copy_ { };
    // Whether a unit is an uninstantiated package (generic_package_unit).
    std::unordered_map<std::uint32_t, bool> generic_units_;
    // Copy regions' copy maps by root scope id value (region_copy).
    std::unordered_map<std::uint32_t, VhdlInstantiationResult> region_copies_;
    // Set while a formal copy (6.5.5) is bound: open formals stay formals.
    bool formal_copy_ { };

    // 12.3: two declarations immediately within the same declarative region
    // shall not be homographs; with at least one of them not overloadable
    // they are homographs whatever their profiles. An architecture or a
    // package body extends its primary unit's region (12.1 c, d). A
    // declaration and its completion (deferred constant, 4.8) and a
    // protected type and its body (5.6.3) are one entity. Overloadable
    // homographs (same parameter and result type profile) are left to the
    // typing (BD2).
    void check_homographs(const vhdl::Unit& unit)
    {
        const auto* const items = design_.vhdl_unit_items(unit.id);
        if (items == nullptr) {
            return;
        }
        const auto& declarations = design_.vhdl_hir.declarations();
        const auto symbol_of = [](const vhdl::Declaration& d) -> support::SymbolId {
            if (d.name.empty()) {
                return { };
            }
            if (!d.spelling.empty() && support::is_extended_vhdl_identifier(d.spelling)) {
                return support::vhdl_symbol(d.spelling);
            }
            return support::vhdl_symbol(d.name);
        };
        const auto protected_body = [&](const vhdl::Declaration& d) {
            if (d.form != vhdl::DeclarationForm::type || !d.declared_type) {
                return false;
            }
            const auto* const type = design_.vhdl_hir.find_type(*d.declared_type);
            return type != nullptr && type->form == vhdl::TypeForm::protected_body;
        };
        // A package body declares no name (4.8).
        const auto excluded = [&](const vhdl::Declaration& d) {
            return d.form == vhdl::DeclarationForm::attribute_specification
                || d.form == vhdl::DeclarationForm::package_body
                || d.formal_conversion_signal || protected_body(d);
        };
        // The alternatives and else part of one conditional or selection
        // generate (11.8) are HIR regions of its scope; an alternative
        // without a label carries the generate's label: not homographs.
        // (Two explicit alternative labels alike are not told apart here;
        // E1 residue.)
        std::unordered_set<std::uint32_t> branch_regions;
        {
            std::vector<const vhdl::GenerateRegion*> pending;
            for (const auto& region : unit.generates) {
                pending.push_back(&region);
            }
            while (!pending.empty()) {
                const auto* const region = pending.back();
                pending.pop_back();
                if (region->kind == vhdl::GenerateKind::conditional
                    || region->kind == vhdl::GenerateKind::selection) {
                    // Its alternatives and else part: an alternative
                    // without a label is named by the generate's label.
                    for (const auto& nested : region->nested) {
                        branch_regions.insert(nested.declaration.value());
                    }
                }
                for (const auto& nested : region->nested) {
                    pending.push_back(&nested);
                }
            }
        }
        const auto branches = [&](const vhdl::Declaration& a, const vhdl::Declaration& b) {
            return a.form == vhdl::DeclarationForm::generated
                && b.form == vhdl::DeclarationForm::generated
                && branch_regions.contains(a.id.value())
                && branch_regions.contains(b.id.value());
        };
        // The primary unit's scope when `scope` is this secondary unit's own.
        std::optional<ScopeId> primary_scope;
        if (unit.kind == vhdl::UnitKind::architecture
            || (unit.kind == vhdl::UnitKind::package && !unit.primary_name.empty())) {
            if (const auto* const region = regions_.find(unit.scope)) {
                primary_scope = region->enclosing;
            }
        }
        const auto conflict = [&](const vhdl::Declaration& later,
                                  const ScopeId region_scope,
                                  const support::SymbolId symbol,
                                  const bool same_scope_order) -> const vhdl::Declaration* {
            const auto* const region = regions_.find(region_scope);
            if (region == nullptr) {
                return nullptr;
            }
            const auto found = region->declared.find(symbol.index());
            if (found == region->declared.end()) {
                return nullptr;
            }
            for (const auto id : found->second) {
                if (id == later.id) {
                    if (same_scope_order) {
                        break; // report each pair once, at the later one
                    }
                    continue;
                }
                const auto view = design_.find_declaration(id);
                if (!view || view->vhdl == nullptr) {
                    continue;
                }
                const auto& earlier = *view->vhdl;
                if (earlier.scope != region_scope || excluded(earlier)
                    || branches(earlier, later)
                    || (overloadable(earlier) && overloadable(later))
                    || earlier.completion == later.id
                    || later.completion == earlier.id
                    // A deferred constant and its full declaration in a
                    // body compiled on its own (no completion link, 4.8).
                    || (earlier.form == vhdl::DeclarationForm::constant
                        && later.form == vhdl::DeclarationForm::constant
                        && (earlier.deferred || later.deferred))) {
                    continue;
                }
                return &earlier;
            }
            return nullptr;
        };
        for (const auto position : items->declarations) {
            const auto& declaration = declarations[position];
            if (excluded(declaration) || !declaration.scope.valid()) {
                continue;
            }
            const auto symbol = symbol_of(declaration);
            if (!symbol.valid()) {
                continue;
            }
            const auto* earlier = conflict(declaration, declaration.scope, symbol, true);
            if (earlier == nullptr && primary_scope && declaration.scope == unit.scope) {
                earlier = conflict(declaration, *primary_scope, symbol, false);
            }
            if (earlier != nullptr) {
                error("FSIM-VHDL-NAME-004",
                    "'" + declaration.name
                        + "' is a homograph of a declaration immediately within the same "
                          "declarative region (IEEE 1076-2019 12.3)",
                    declaration.source, { earlier->source }, "earlier declaration");
            }
        }
    }

    // The named constructs of the design (8.3, 10.11, 16.2.5), built once:
    // by the scope a construct owns, and by (region declaring the label,
    // label symbol) for the label of a construct (11.1, 10.10).
    struct ConstructIndex {
        std::unordered_map<std::uint32_t, vhdl::ConstructDenotation> by_scope;
        std::unordered_map<std::uint64_t, vhdl::ConstructDenotation> by_label;
    };

    static std::uint64_t label_key(const ScopeId region, const support::SymbolId label)
    {
        return (static_cast<std::uint64_t>(region.value()) << 32U) | label.index();
    }

    void build_constructs()
    {
        constructs_.emplace();
        auto& index = *constructs_;
        const auto& hir = design_.vhdl_hir;
        const auto add_scope = [&](const ScopeId scope, vhdl::ConstructDenotation entry) {
            entry.scope = scope;
            index.by_scope.emplace(scope.value(), std::move(entry));
        };
        for (const auto& unit : hir.units()) {
            if (!unit.id.valid() || !unit.scope.valid()) {
                continue;
            }
            vhdl::ConstructDenotation entry;
            switch (unit.kind) {
            case vhdl::UnitKind::entity:
                entry.kind = vhdl::ConstructKind::entity;
                break;
            case vhdl::UnitKind::architecture:
                entry.kind = vhdl::ConstructKind::architecture;
                break;
            case vhdl::UnitKind::package:
                entry.kind = vhdl::ConstructKind::package;
                break;
            default:
                continue;
            }
            add_scope(unit.scope, std::move(entry));
        }
        for (const auto& process : hir.processes()) {
            if (process.id.valid() && process.scope.valid()) {
                vhdl::ConstructDenotation entry;
                entry.kind = vhdl::ConstructKind::process;
                entry.process = process.id;
                add_scope(process.scope, std::move(entry));
            }
        }
        // Generate regions, with the alternatives of an if or case generate
        // (11.8), nested ones by an explicit stack.
        const auto add_generates = [&](const std::vector<vhdl::GenerateRegion>& roots) {
            std::vector<const vhdl::GenerateRegion*> pending;
            for (const auto& root : roots) {
                pending.push_back(&root);
            }
            while (!pending.empty()) {
                const auto* const region = pending.back();
                pending.pop_back();
                vhdl::ConstructDenotation entry;
                entry.kind = vhdl::ConstructKind::generate;
                if (region->scope.valid()) {
                    add_scope(region->scope, entry);
                }
                for (const auto& alternative : region->alternatives) {
                    if (alternative.scope.valid()) {
                        add_scope(alternative.scope, entry);
                    }
                }
                for (const auto& nested : region->nested) {
                    pending.push_back(&nested);
                }
            }
        };
        for (const auto& unit : hir.units()) {
            add_generates(unit.generates);
        }
        for (const auto& statement : hir.statements()) {
            if (!statement.id.valid()) {
                continue;
            }
            vhdl::ConstructDenotation entry;
            entry.statement = statement.id;
            switch (statement.kind) {
            case vhdl::StatementKind::loop:
                entry.kind = vhdl::ConstructKind::loop;
                break;
            case vhdl::StatementKind::block:
                entry.kind = vhdl::ConstructKind::block;
                break;
            default:
                entry.kind = vhdl::ConstructKind::statement;
                break;
            }
            // The label of a loop names its region (10.10); the label of
            // another statement is declared in the statement's own region
            // (11.1).
            if (statement.nested_scope) {
                add_scope(*statement.nested_scope, entry);
                if (!statement.loop_label.empty()) {
                    if (const auto* const region = regions_.find(*statement.nested_scope);
                        region != nullptr && region->enclosing) {
                        auto labeled = entry;
                        labeled.scope = *statement.nested_scope;
                        index.by_label.emplace(
                            label_key(*region->enclosing,
                                support::vhdl_symbol(statement.loop_label)),
                            std::move(labeled));
                    }
                }
            }
            if (!statement.label.empty() && statement.scope.valid()) {
                auto labeled = entry;
                if (statement.nested_scope) {
                    labeled.scope = *statement.nested_scope;
                }
                index.by_label.emplace(
                    label_key(statement.scope, support::vhdl_symbol(statement.label)),
                    std::move(labeled));
            }
        }
        for (const auto& instance : hir.instances()) {
            if (instance.id.valid() && instance.scope.valid() && !instance.name.empty()) {
                vhdl::ConstructDenotation entry;
                entry.kind = vhdl::ConstructKind::instance;
                entry.instance = instance.id;
                index.by_label.emplace(
                    label_key(instance.scope, support::vhdl_symbol(instance.name)),
                    std::move(entry));
            }
        }
        for (const auto& declaration : hir.declarations()) {
            if (declaration.nested_scope
                && (declaration.form == vhdl::DeclarationForm::function
                    || declaration.form == vhdl::DeclarationForm::procedure)) {
                vhdl::ConstructDenotation entry;
                entry.kind = vhdl::ConstructKind::subprogram;
                add_scope(*declaration.nested_scope, std::move(entry));
            }
        }
        // The name of a named scope is declared in its parent region (11.1),
        // as the regions declare it.
        for (const auto& scope : design_.semantics.scopes()) {
            if (scope.role != ScopeRole::named || !scope.parent || scope.name.empty()) {
                continue;
            }
            const auto owner = index.by_scope.find(scope.id.value());
            if (owner != index.by_scope.end()) {
                index.by_label.emplace(
                    label_key(*scope.parent, support::vhdl_symbol(scope.name)),
                    owner->second);
            }
        }
    }

    // The construct the leading part `designator` of a name written in
    // `site_scope` denotes: the enclosing construct `first` names (a region
    // denotation), or a label declared in an enclosing region (11.1, 12.3).
    void store_construct(vhdl::Name& name, const Denotation& first,
        const bool first_undeclared, const support::SymbolId designator,
        const ScopeId site_scope, const bool expanded)
    {
        name.construct = { };
        name.construct_parts = 0;
        if (!constructs_) {
            build_constructs();
        }
        const vhdl::ConstructDenotation* found = nullptr;
        const auto generated_scope = [&]() -> std::optional<ScopeId> {
            // A block or generate label the HIR declares (form generated):
            // outside its construct it denotes no region (classify), but
            // the name still names that construct (8.3: only allowed
            // within it; vests tc1025). Only as the prefix of an expanded
            // name: the label alone (`gen'SIMPLE_NAME`) denotes the
            // statement as before (nvc issue1125).
            if (!expanded || first.kind != Denotation::Kind::object
                || !first.declaration) {
                return std::nullopt;
            }
            const auto view = design_.find_declaration(*first.declaration);
            if (!view || view->vhdl == nullptr
                || view->vhdl->form != vhdl::DeclarationForm::generated) {
                return std::nullopt;
            }
            return view->vhdl->nested_scope;
        };
        if (first.kind == Denotation::Kind::region && first.scope) {
            const auto entry = constructs_->by_scope.find(first.scope->value());
            if (entry != constructs_->by_scope.end()) {
                found = &entry->second;
            }
        } else if (const auto scope = generated_scope()) {
            const auto entry = constructs_->by_scope.find(scope->value());
            if (entry != constructs_->by_scope.end()) {
                found = &entry->second;
            }
        } else if (first_undeclared) {
            // The innermost region of the enclosing chain that declares the
            // label (12.3: it hides outer ones).
            std::optional<ScopeId> current = site_scope;
            for (std::size_t steps = 0; current && steps < 4096U; ++steps) {
                const auto* const region = regions_.find(*current);
                if (region == nullptr) {
                    break;
                }
                if (region->undeclared.contains(designator.index())) {
                    const auto entry
                        = constructs_->by_label.find(label_key(*current, designator));
                    if (entry != constructs_->by_label.end()) {
                        found = &entry->second;
                    }
                    break;
                }
                current = region->enclosing;
            }
        }
        if (found != nullptr) {
            name.construct = *found;
            name.construct_parts = 1;
        }
    }

    void error(const char* code, std::string message, const SourceSpanId source,
        const std::vector<SourceSpanId>& notes = {},
        const char* note_label = "conflicting use clause")
    {
        if (quiet_) {
            return;
        }
        failed_ = true;
        diagnostic::Diagnostic report;
        report.severity = diagnostic::Severity::error;
        report.code = code;
        report.message = std::move(message);
        report.span = to_span(design_.semantics, source);
        for (const auto note : notes) {
            report.notes.push_back(
                { note_label, to_span(design_.semantics, note) });
        }
        diagnostics_.report(std::move(report));
    }

    void store(vhdl::Name& name, const Resolution& resolution) const
    {
        if (resolution.status != Visibility::found) {
            return;
        }
        // The stored fields hold the whole result only for declarations,
        // STANDARD entries and implicit operations; a library unit (13.1),
        // STD.STANDARD, a served package or an implicitly declared entity
        // without a declaration is recorded as that entity. Each resolution
        // replaces the name's whole earlier result.
        store_entity(name, resolution);
        name.analyzed = name.entity == vhdl::NameEntity::none;
        // The stored fields are the whole 12.3/12.4 result, also when it is
        // an entity without a declaration (they stay empty then): what the
        // HIR builder pre-selected by spelling in the same scope (an alias
        // `"+" is "+"` found itself) is replaced.
        name.selected.reset();
        name.overloads.clear();
        name.standard = support::StandardDeclaration::none;
        // One STANDARD type, subtype or attribute (16.3): no declaration
        // exists for it; the typing (D4) reads its row.
        if (resolution.candidates.empty() && resolution.standard.size() == 1U
            && (resolution.standard.front().kind == StandardEntry::Kind::type
                || resolution.standard.front().kind
                    == StandardEntry::Kind::attribute)) {
            name.standard = resolution.standard.front().declaration;
            return;
        }
        if (resolution.candidates.empty()) {
            return;
        }
        const auto* const first
            = design_.vhdl_hir.find_declaration(resolution.candidates.front());
        const bool over = first != nullptr && overloadable(*first);
        name.overloads = resolution.candidates;
        if (!over || resolution.candidates.size() == 1) {
            name.selected = resolution.candidates.front();
        } else {
            name.selected.reset();
        }
    }

    // The entity `resolution` denotes when it is no declaration (12.3, 13.1).
    void store_entity(vhdl::Name& name, const Resolution& resolution) const
    {
        name.entity = vhdl::NameEntity::none;
        name.entity_library = { };
        name.entity_unit = { };
        name.served_member = support::VhdlReflectionMember::none;
        if (resolution.units.size() == 1U) {
            const auto scope = regions_.unit_scope(resolution.units.front());
            const auto* const unit = scope ? regions_.unit_of(*scope) : nullptr;
            name.entity = vhdl::NameEntity::library_unit;
            if (unit != nullptr) {
                name.entity_library = support::vhdl_symbol(unit->library);
                name.entity_unit = support::vhdl_symbol(unit->name);
            }
        } else if (!resolution.units.empty()) {
            name.entity = vhdl::NameEntity::library_unit;
        } else if (resolution.available_unit) {
            name.entity = vhdl::NameEntity::library_unit;
            name.entity_library = resolution.available_library;
            name.entity_unit = resolution.available_name;
        } else if (resolution.standard_package) {
            name.entity = vhdl::NameEntity::standard_package;
        } else if (resolution.served_package.valid()) {
            name.entity = vhdl::NameEntity::served;
            name.entity_unit = resolution.served_package;
        } else if (resolution.candidates.empty() && resolution.standard.empty()
            && resolution.implicit.empty() && !resolution.undeclared
            && (!resolution.served.empty() || !resolution.served_implicit.empty())) {
            // Entities of a compiler-served package that have no
            // declaration (2019 16.12): the one declaration of the package
            // the name denotes (a type, subtype, the alias or a TYPE_CLASS
            // literal), which the typing reads; none when only its implicit
            // operations or several are visible (the typing looks them up).
            name.entity = vhdl::NameEntity::served;
            name.entity_unit = resolution.served_unit;
            if (resolution.served.size() == 1U) {
                name.served_member = resolution.served.front();
            }
        } else if (resolution.undeclared) {
            name.entity = vhdl::NameEntity::undeclared;
        }
    }

    // The native standard package (D2's designator index) a use clause in
    // force at `site` names (a package whose declarations carry native
    // intrinsics) that declares `designator` in some edition but not in
    // that of the unit `site` is in; null when none does.
    [[nodiscard]] const VhdlNativeIntrinsic* package_in_other_edition(
        const NameSite& site, const std::string& designator) const
    {
        const auto* const unit = regions_.unit_of(site.scope);
        if (unit == nullptr) {
            return nullptr;
        }
        const auto standard = project::parse_vhdl_standard(unit->standard);
        if (!standard) {
            return nullptr;
        }
        auto folded = designator;
        std::ranges::transform(folded, folded.begin(), [](const char c) {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        });
        const auto own = 1U << static_cast<unsigned>(*standard);
        // The native package of the used unit: that of any declaration of
        // its region with an intrinsic.
        const auto native_package = [&](const UnitId used)
            -> const VhdlNativeIntrinsic* {
            const auto scope = regions_.unit_scope(used);
            const auto* const region
                = scope ? regions_.find(*scope) : nullptr;
            if (region == nullptr) {
                return nullptr;
            }
            for (const auto& [symbol, ids] : region->declared) {
                for (const auto id : ids) {
                    const auto view = regions_.design().find_declaration(id);
                    if (view && view->vhdl != nullptr
                        && view->vhdl->native_intrinsic != 0U) {
                        return vhdl_native_intrinsic(
                            view->vhdl->native_intrinsic);
                    }
                }
            }
            return nullptr;
        };
        std::optional<ScopeId> scope = site.scope;
        for (std::size_t depth { }; scope && depth < 256U; ++depth) {
            const auto* const region = regions_.find(*scope);
            if (region == nullptr) {
                break;
            }
            for (const auto& clause : region->uses) {
                if ((clause.kind != UseClause::Kind::member
                        && clause.kind != UseClause::Kind::all_of_package)
                    || !clause.unit.valid()) {
                    continue;
                }
                const auto* const native = native_package(clause.unit);
                if (native == nullptr) {
                    continue;
                }
                const auto editions = vhdl_native_designator_editions(
                    native->package_id, folded);
                if (editions != 0U && (editions & own) == 0U) {
                    return native;
                }
            }
            scope = region->enclosing;
        }
        return nullptr;
    }

    // Reports for a non-found resolution; true when it was found.
    bool check(const Resolution& resolution, const vhdl::Name& name,
        const std::string& missing)
    {
        checked_status_ = resolution.status;
        switch (resolution.status) {
        case Visibility::found:
            return true;
        case Visibility::not_found:
            error("FSIM-VHDL-NAME-001",
                "no visible declaration of '" + missing + "'", name.source);
            return false;
        case Visibility::ambiguous:
            error("FSIM-VHDL-NAME-002",
                "'" + missing
                    + "' is ambiguous: potentially visible through more than one use clause",
                name.source, resolution.conflicting_uses);
            return false;
        }
        return false;
    }

    // The spelling of part `index` of a selected name, for messages only.
    static std::string part_text(const vhdl::Name& name, const std::size_t index)
    {
        std::size_t begin = 0;
        for (std::size_t i = 0; i < index; ++i) {
            const auto dot = name.spelling.find('.', begin);
            if (dot == std::string::npos) {
                return name.spelling;
            }
            begin = dot + 1;
        }
        const auto dot = name.spelling.find('.', begin);
        return name.spelling.substr(
            begin, dot == std::string::npos ? std::string::npos : dot - begin);
    }

    /// The scope `name` is resolved in (12.1, 12.3, 12.4). A name the front
    /// end copied from another declaration (the element subtypes of a mode
    /// view, 6.5.2; the value of a user attribute, 7.2; the subtype of an
    /// implicit formal-conversion signal, 6.5.7.1) keeps the text position of
    /// the declaration it was written in, and denotes what is visible there:
    /// the innermost scope of the unit whose text holds that position, unless
    /// that scope encloses the scope the copy is used in.
    [[nodiscard]] ScopeId scope_of_source(
        const NameSite& site, const vhdl::Name& name) const
    {
        // A block specification or the component name of a component
        // configuration is resolved in the configured block's region, of
        // another unit than the configuration's text (3.4.2, 3.4.3).
        if (site.role == NameRole::use_clause
            || site.role == NameRole::specification_component
            || site.role == NameRole::block_specification
            || site.role == NameRole::configuration_component) {
            return site.scope;
        }
        const auto begin = regions_.begin(name.source);
        if (!begin.ordered) {
            return site.scope;
        }
        const auto within = [&](const SourceSpanId span) {
            const auto from = regions_.begin(span);
            const auto to = regions_.end(span);
            return from.ordered && from.file == begin.file
                && from.offset <= begin.offset && begin.offset <= to.offset;
        };
        // A component declaration's region (its local generics and ports,
        // 4.5): the region a binding indication's actuals are resolved in
        // (7.3.2.2, 7.3.2.3), though their text is the configuration
        // specification's.
        // The HIR gives a component declaration a nested scope with the
        // declaration's own text (a block with only generics is no
        // component: its generic map actuals belong to the enclosing region,
        // 11.2).
        const auto component_region_indexed = [&](const ScopeId candidate) {
            if (const auto memo = component_regions_.find(candidate.value());
                memo != component_regions_.end()) {
                return memo->second;
            }
            const auto answer = [&] {
                const auto* const nested = design_.find_scope(candidate);
                if (nested == nullptr || !nested->parent) {
                    return false;
                }
                const auto* const parent = regions_.find(*nested->parent);
                if (parent == nullptr) {
                    return false;
                }
                // The source spans of the parent region's components, once
                // per parent.
                auto sources = component_sources_.find(nested->parent->value());
                if (sources == component_sources_.end()) {
                    std::unordered_set<std::uint32_t> spans;
                    for (const auto& entry : parent->declared) {
                        for (const DeclarationId id : entry.second) {
                            const auto view = design_.find_declaration(id);
                            if (view && view->vhdl != nullptr
                                && view->vhdl->form
                                    == vhdl::DeclarationForm::component) {
                                spans.insert(view->vhdl->source.value());
                            }
                        }
                    }
                    sources = component_sources_
                                  .emplace(nested->parent->value(), std::move(spans))
                                  .first;
                }
                return sources->second.contains(nested->source.value());
            }();
            component_regions_.emplace(candidate.value(), answer);
            return answer;
        };
        const auto component_region = [&](const ScopeId candidate) {
            const bool answer = component_region_indexed(candidate);
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop over the
                // parent region's declared names.
                const auto old_answer = [&] {
                    const auto* const nested = design_.find_scope(candidate);
                    if (nested == nullptr || !nested->parent) {
                        return false;
                    }
                    const auto* const parent = regions_.find(*nested->parent);
                    if (parent == nullptr) {
                        return false;
                    }
                    return std::ranges::any_of(parent->declared, [&](const auto& entry) {
                        return std::ranges::any_of(entry.second, [&](const DeclarationId id) {
                            const auto view = design_.find_declaration(id);
                            return view && view->vhdl != nullptr
                                && view->vhdl->form == vhdl::DeclarationForm::component
                                && view->vhdl->source == nested->source;
                        });
                    });
                }();
                if (old_answer != answer) {
                    semantic::detail::lookup_shadow_mismatch(
                        "compiled_design_vhdl_analysis.cpp:Analysis::scope_of_source: "
                        "component region");
                }
            }
            return answer;
        };
        if (component_region(site.scope)) {
            return site.scope;
        }
        const auto* const scope = design_.find_scope(site.scope);
        // A name written in the scope itself is resolved there (also the
        // actuals of a block's generic map, resolved in the enclosing
        // region); one whose text a nested component declaration holds (the
        // port subtype of a component, which an implicit formal-conversion
        // signal of the architecture copies, 6.5.7.1) was written in that
        // component's region.
        const auto holder = regions_.child_scope_holding(site.scope, name.source);
        if (scope == nullptr
            || (within(scope->source) && !(holder && component_region(*holder)))) {
            return site.scope;
        }
        const auto* owner = regions_.unit_of(site.scope);
        if (owner == nullptr) {
            return site.scope;
        }
        if (!within(owner->source)) {
            // Another design unit: the smallest one holding the position.
            const vhdl::Unit* best = nullptr;
            if (!unit_spans_) {
                auto& by_file = unit_spans_.emplace();
                const auto& units = design_.vhdl_hir.units();
                for (std::size_t position { }; position < units.size(); ++position) {
                    const auto& unit = units[position];
                    if (!unit.id.valid()) {
                        continue;
                    }
                    const auto from = regions_.begin(unit.source);
                    if (!from.ordered) {
                        continue;
                    }
                    const auto to = regions_.end(unit.source);
                    by_file[from.file.value()].spans.push_back(
                        { from.offset, to.offset, to.offset - from.offset,
                            position });
                }
                for (auto& [file, spans] : by_file) {
                    std::ranges::sort(spans.spans, [](const auto& l, const auto& r) {
                        return l.begin != r.begin ? l.begin < r.begin
                                                  : l.position < r.position;
                    });
                    std::uint64_t running { };
                    for (const auto& span : spans.spans) {
                        running = std::max(running, span.end);
                        spans.running_end.push_back(running);
                    }
                }
            }
            if (const auto file = unit_spans_->find(begin.file.value());
                file != unit_spans_->end()) {
                const auto& spans = file->second;
                // The units beginning at or before the position, nearest
                // first, while some earlier one still reaches it. The
                // narrowest holder wins, the first in table order on a tie.
                std::size_t at = static_cast<std::size_t>(std::ranges::upper_bound(
                    spans.spans, begin.offset, {}, &UnitSpan::begin)
                    - spans.spans.begin());
                const UnitSpan* chosen = nullptr;
                for (; at-- > 0U && spans.running_end[at] >= begin.offset;) {
                    const auto& span = spans.spans[at];
                    if (span.end < begin.offset) {
                        continue;
                    }
                    if (chosen == nullptr || span.width < chosen->width
                        || (span.width == chosen->width
                            && span.position < chosen->position)) {
                        chosen = &span;
                    }
                }
                if (chosen != nullptr) {
                    best = &design_.vhdl_hir.units()[chosen->position];
                }
            }
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every unit.
                const vhdl::Unit* old_best = nullptr;
                std::uint64_t old_best_width = 0;
                for (const auto& unit : design_.vhdl_hir.units()) {
                    if (!unit.id.valid() || !within(unit.source)) {
                        continue;
                    }
                    const auto width = regions_.end(unit.source).offset
                        - regions_.begin(unit.source).offset;
                    if (old_best == nullptr || width < old_best_width) {
                        old_best = &unit;
                        old_best_width = width;
                    }
                }
                if (old_best != best) {
                    semantic::detail::lookup_shadow_mismatch(
                        "compiled_design_vhdl_analysis.cpp:Analysis::scope_of_source: "
                        "smallest unit holding a position");
                }
            }
            if (best == nullptr) {
                return site.scope;
            }
            owner = best;
        }
        const auto written = regions_.innermost_scope(*owner, name.source);
        std::optional<ScopeId> current = site.scope;
        for (std::size_t steps = 0; current && steps < 4096U; ++steps) {
            if (*current == written) {
                return site.scope;
            }
            const auto* const region = regions_.find(*current);
            if (region == nullptr) {
                break;
            }
            current = region->enclosing;
        }
        return written;
    }

    void resolve(const NameSite& written_at)
    {
        resolve_site(written_at);
        derive_mark_target(written_at);
        note_library_named_mark(written_at);
    }

    /// A declaration's own type mark that is a simple name analysis
    /// resolved to a declaration while a library logical name of the same
    /// designator is visible there too (13.2): the check pass decides with
    /// the stored result whether that library name hides the declaration
    /// (IEEE 1076-1993 10.3, 10.4: a declaration only potentially visible
    /// through a use clause, FSIM-ELAB-VHTYPE-006). Only regions know which
    /// library names are visible where.
    void note_library_named_mark(const NameSite& written_at)
    {
        if (library_named_marks_ == nullptr || !written_at.declaration
            || written_at.indication == nullptr || written_at.name == nullptr
            || !written_at.indication->written_type_mark
            || written_at.name != &*written_at.indication->written_type_mark) {
            return;
        }
        const auto& mark = *written_at.name;
        if (!mark.analyzed || !mark.selected || mark.selected_parts != 0U) {
            return;
        }
        const auto parts = selected_parts(mark);
        if (parts.size() != 1U) {
            return;
        }
        const auto scope = scope_of_source(written_at, mark);
        if (regions_.library_visible(parts.front(), scope, regions_.begin(mark.source))) {
            library_named_marks_->push_back(*written_at.declaration);
        }
    }

    /// A subtype indication has one answer, its written type mark as
    /// analysis resolved it where it is written (12.3, 12.4); the model type
    /// the indication names (type_mark.target) is derived from it: the type
    /// the selected type or subtype declaration declares (6.2, 6.3). The
    /// HIR builder's target, found by spelling through every use clause of
    /// the unit (and, through a package instance, the template's type, not
    /// the 4.9 copy's), is replaced.
    void derive_mark_target(const NameSite& written_at)
    {
        auto* const indication = written_at.indication;
        if (indication == nullptr || written_at.name == nullptr
            || !indication->written_type_mark
            || written_at.name != &*indication->written_type_mark) {
            return;
        }
        const auto& mark = *written_at.name;
        if (!mark.analyzed || mark.selected_parts != 0U) {
            return;
        }
        // The compiler-provided type the mark denotes (16.3-16.8) is the
        // mark's too: a STANDARD row by the row (no declaration is kept for
        // it), a declared type by its native identity.
        if (!mark.selected) {
            if (mark.standard != support::StandardDeclaration::none) {
                indication->provided_type
                    = provided_type_of(mark.standard).value_or(vhdl::ProvidedType::none);
            }
            // Every edition mixes (owner 11-23, rule 3): VHDL-1987 CHARACTER
            // has the 128 characters NUL to DEL (1076-1987 14.2), a subtype of
            // the 256-value CHARACTER of the later editions, so a value of a
            // newer unit crossing into a 1987 object is range checked.
            if (mark.standard == support::StandardDeclaration::character
                && indication->constraints.empty()
                && edition_of(regions_, written_at.scope) == 1987U) {
                vhdl::RangeConstraint range;
                range.kind = vhdl::RangeKind::enumeration;
                range.left = 0;
                range.right = 127;
                range.source = mark.source;
                indication->constraints.push_back(range);
            }
            return;
        }
        // A member of an interface package's formal copy (`p.arr_t`, 6.5.5)
        // has the formal copy's type here; each instance's substitution
        // (gate BD2 K2a) maps it to the actual instance's copy (6.5.7.2).
        indication->type_mark.target = vhdl::mark_target(design_.vhdl_hir, mark);
        indication->provided_type = CompiledDesignResolver { design_, UnitId { } }
                                        .vhdl_provided_type_of(indication->type_mark.target);
    }

    void resolve_site(const NameSite& written_at)
    {
        if (written_at.name == nullptr) {
            return;
        }
        NameSite site = written_at;
        site.scope = scope_of_source(written_at, *written_at.name);
        vhdl::Name& name = *site.name;
        if (semantic::detail::verify_lookup_shadow() && site.instance != nullptr
            && !site.instance->component && !site.instance->configuration) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find over the vector.
            const bool old_bound = std::ranges::find(shadow_bound_labels_,
                                       support::vhdl_symbol(site.instance->name))
                != shadow_bound_labels_.end();
            const bool new_bound = bound_labels_.contains(
                support::vhdl_symbol(site.instance->name).index());
            if (old_bound != new_bound) {
                semantic::detail::lookup_shadow_mismatch(
                    "compiled_design_vhdl_analysis.cpp:Analysis::resolve: "
                    "bound instance label");
            }
        }
        if (site.instance != nullptr && !site.instance->component
            && !site.instance->configuration) {
            if (const auto bound = bound_labels_.find(
                    support::vhdl_symbol(site.instance->name).index());
                bound != bound_labels_.end()) {
                // A project binding names this instance's target (resolved
                // and checked at elaboration, validate_bindings). A binding
                // `TOP.L` applies only to the instances L of TOP's own units
                // (the path names the instantiating design unit). A longer
                // path's parent is an instance label analysis cannot place,
                // so analysis leaves such an instance as written; elaboration
                // retargets it (owner decision 11-24). The instance L is the
                // one in the statement part of TOP's own architecture: an
                // instance L of a block or generate in it has the path
                // TOP.B.L (11.2, 11.8), which no TOP.L binding names.
                const auto* const holder = regions_.unit_of(site.scope);
                const bool unit_level = holder != nullptr
                    && site.instance->scope == holder->scope;
                const auto holder_entity = holder == nullptr ? support::SymbolId { }
                    : support::vhdl_symbol(holder->kind == vhdl::UnitKind::entity
                            ? holder->name
                            : holder->primary_name);
                std::vector<VhdlInstanceBinding> applying;
                for (const auto& binding : bound->second) {
                    if (unit_level && binding.parent_is_top
                        && binding.parent == holder_entity) {
                        applying.push_back(binding);
                    }
                }
                if (!applying.empty()) {
                    bind_retargeted_instance(site, applying);
                    return;
                }
            }
        }
        auto parts = selected_parts(name);
        // A direct instantiation's `L.E(A)` (11.7.1): the architecture is
        // the entity's, named by context; E (or L.E) is resolved here.
        if (support::VhdlTargetSpelling target;
            site.role == NameRole::unit_reference
            && support::split_vhdl_target(name.text(), target)
            && target.has_architecture) {
            auto unit = name;
            const auto text = name.text();
            unit.canonical = std::string { text.substr(
                0U, static_cast<std::size_t>(
                        target.unit.data() + target.unit.size() - text.data())) };
            unit.spelling = unit.canonical;
            parts = selected_parts(unit);
        }
        if (parts.empty()) {
            return;
        }
        const TextPoint at = regions_.begin(name.source);
        if (site.locals && site.role == NameRole::ordinary
            && resolve_local(site, name, parts)) {
            return;
        }
        if (site.role == NameRole::block_specification) {
            const auto region = configured_region(site, parts);
            if (site.region != nullptr) {
                *site.region = region;
            }
            // 3.4.2, 12.3: the names of its configuration items see the
            // declarations visible at the end of the block's declarative
            // part (Lookup::visible).
            const auto* const unit = regions_.unit_of(site.scope);
            if (region && unit != nullptr && site.configured_text.valid()) {
                regions_.configure_block(unit->id, regions_.begin(site.configured_text),
                    regions_.end(site.configured_text), *region);
            }
            return;
        }
        if (site.role == NameRole::configuration_component) {
            // Visible at the end of the configured block's declarative part
            // (7.3.1): the end of its unit's text. Only a component
            // declaration is stored; anything else is left to the link.
            const auto* const unit = regions_.unit_of(site.scope);
            const TextPoint end = unit != nullptr ? regions_.end(unit->source) : at;
            const bool was_quiet = quiet_;
            quiet_ = true;
            auto copy = name;
            resolve_ordinary(site, copy, parts, end);
            quiet_ = was_quiet;
            const auto view = copy.analyzed && copy.selected
                ? design_.find_declaration(*copy.selected)
                : std::optional<CompiledDeclarationView> { };
            if (view && view->vhdl != nullptr
                && view->vhdl->form == vhdl::DeclarationForm::component) {
                name = std::move(copy);
            }
            return;
        }
        if (site.role == NameRole::use_clause) {
            resolve_use(site, name, parts, at);
        } else if (site.role == NameRole::specification_component) {
            NameSite at_specification = site;
            if (const auto* unit = design_.vhdl_scope_unit(site.scope); unit != nullptr) {
                at_specification.scope = regions_.innermost_scope(*unit, name.source);
            }
            resolve_ordinary(at_specification, name, parts, at);
        } else if (site.role == NameRole::conversion_function) {
            // Only a conversion found by visibility is stored: function
            // names, or one type mark (a type conversion, 6.5.7.1, 9.3.6).
            const bool was_quiet = quiet_;
            quiet_ = true;
            auto copy = name;
            resolve_ordinary(site, copy, parts, at);
            quiet_ = was_quiet;
            const bool functions = copy.analyzed
                && (copy.selected || !copy.overloads.empty())
                && std::ranges::all_of(copy.overloads, [&](const DeclarationId id) {
                       const auto view = design_.find_declaration(id);
                       return view && view->vhdl != nullptr
                           && view->vhdl->form == vhdl::DeclarationForm::function;
                   })
                && (!copy.selected || [&] {
                       const auto view = design_.find_declaration(*copy.selected);
                       using Form = vhdl::DeclarationForm;
                       return view && view->vhdl != nullptr
                           && (view->vhdl->form == Form::function
                               || (copy.overloads.empty()
                                   && (view->vhdl->form == Form::type
                                       || view->vhdl->form == Form::subtype)));
                   }());
            if (functions) {
                name = std::move(copy);
            }
        } else if (site.role == NameRole::aggregate_choice) {
            // A record element simple name has no visible declaration of
            // its own: nothing found is no error here (9.3.3.1), and typing
            // makes a record aggregate's element name denote the element.
            const bool was_quiet = quiet_;
            quiet_ = true;
            auto copy = name;
            resolve_ordinary(site, copy, parts, at);
            quiet_ = was_quiet;
            if (copy.analyzed) {
                name = std::move(copy);
            }
        } else if (site.role == NameRole::mode_view) {
            resolve_mode_view_name(site, name, parts, at);
        } else if (site.role == NameRole::implicit_guard) {
            // 11.6: the signal GUARD visible at the guarded assignment;
            // nothing else it may denote is stored, and nothing found is
            // no error here (elaboration reports the assignment).
            const bool was_quiet = quiet_;
            quiet_ = true;
            auto copy = name;
            resolve_ordinary(site, copy, parts, at);
            quiet_ = was_quiet;
            const auto view = copy.analyzed && copy.selected
                ? design_.find_declaration(*copy.selected)
                : std::optional<CompiledDeclarationView> { };
            if (view && view->vhdl != nullptr
                && (view->vhdl->form == vhdl::DeclarationForm::signal
                    || view->vhdl->form == vhdl::DeclarationForm::port)) {
                name = std::move(copy);
            }
        } else if (site.role == NameRole::binding_type_actual) {
            const bool was_quiet = quiet_;
            quiet_ = true;
            auto copy = name;
            resolve_ordinary(site, copy, parts, at);
            quiet_ = was_quiet;
            using Form = vhdl::DeclarationForm;
            const bool type_mark = copy.analyzed && copy.overloads.empty()
                && (copy.selected
                        ? [&] {
                              const auto view = design_.find_declaration(*copy.selected);
                              return view && view->vhdl != nullptr
                                  && (view->vhdl->form == Form::type
                                      || view->vhdl->form == Form::subtype);
                          }()
                        : copy.standard != support::StandardDeclaration::none
                            && provided_type_of(copy.standard).has_value());
            if (type_mark) {
                name = std::move(copy);
            }
        } else {
            target_ = std::nullopt;
            resolve_ordinary(site, name, parts, at);
            // An entity aspect naming the entity whose architecture
            // encloses the instance (a recursive instance) denotes that
            // enclosing named construct (8.3): its unit is the entity.
            if (site.instance != nullptr && site.role == NameRole::unit_reference
                && target_ && target_->units.empty() && target_->candidates.empty()
                && name.entity == vhdl::NameEntity::construct
                && name.construct.kind == vhdl::ConstructKind::entity
                && name.construct.scope) {
                if (const auto* const region = regions_.find(*name.construct.scope);
                    region != nullptr && regions_.unit_scope(region->unit) == name.construct.scope) {
                    target_->units = { region->unit };
                }
            }
            if (site.instance != nullptr && site.role == NameRole::unit_reference
                && target_ && !site.instance->configuration) {
                resolve_formals(*site.instance, *target_);
            } else if (site.instance != nullptr && site.role == NameRole::unit_reference
                && target_ && site.instance->configuration && target_->units.size() == 1U
                && target_->candidates.empty()) {
                // 11.7.1, 7.3.2.2: the maps of a `configuration C`
                // instantiation associate the formals of the entity C
                // configures; the formals and the box defaults (6.5.6.2,
                // decided at the instantiation) are those of that entity.
                const auto view = design_.find_unit(target_->units.front());
                const auto entity = view && view->vhdl != nullptr
                    ? configured_entity(*view->vhdl)
                    : std::nullopt;
                if (entity) {
                    Resolution configured;
                    configured.status = Visibility::found;
                    configured.units = { *entity };
                    resolve_formals(*site.instance, configured);
                }
            }
            if (site.generic_map != nullptr && target_) {
                resolve_template_formals(*site.generic_map, *target_);
            }
            if (site.binding != nullptr && site.role == NameRole::unit_reference && target_) {
                resolve_binding_formals(*site.binding, *target_, site.region);
            }
        }
    }

    // 12.3 k, l: at the actual part of an association of a binding
    // indication, the local generics and ports of the component are visible
    // by selection, and every directly visible homograph is hidden there.
    // A name whose first simple name declares a local denotes it (the rest
    // of the name selects an element of it by type, or a member of a local
    // generic package's formal copy, 8.3); false when it declares none (the
    // name is then resolved as visible at the binding indication).
    bool resolve_local(const NameSite& site, vhdl::Name& name,
        const std::vector<support::SymbolId>& parts)
    {
        const auto* const region = regions_.find(*site.locals);
        if (region == nullptr) {
            return false;
        }
        const auto declared = region->declared.find(parts.front().index());
        if (declared == region->declared.end()) {
            return false;
        }
        std::optional<DeclarationId> local;
        for (const auto id : declared->second) {
            const auto view = design_.find_declaration(id);
            if (view && view->vhdl != nullptr && view->vhdl->scope == *site.locals
                && (view->vhdl->form == vhdl::DeclarationForm::port
                    || vhdl::is_generic_formal(view->vhdl->form))) {
                local = id;
                break;
            }
        }
        if (!local) {
            return false;
        }
        Resolution resolution;
        resolution.status = Visibility::found;
        resolution.candidates = { *local };
        auto denotation = lookup_.denote(resolution);
        std::size_t denoted_parts = parts.size();
        for (std::size_t i = 1; i < parts.size(); ++i) {
            if (denotation.kind == Denotation::Kind::object
                || denotation.kind == Denotation::Kind::none) {
                denoted_parts = i;
                break; // 8.3, 8.4: the rest is selected by type
            }
            resolution = lookup_.member(denotation, parts[i], site.scope);
            if (resolution.status != Visibility::found) {
                return true; // not stored: the link resolves it
            }
            denotation = lookup_.denote(resolution);
        }
        store(name, resolution);
        if (denoted_parts < parts.size()) {
            name.selected_parts = static_cast<std::uint8_t>(
                std::min<std::size_t>(denoted_parts, 255U));
        }
        return true;
    }

    // 3.4.1: the entity declaration a configuration declaration configures:
    // its entity name denotes an entity declaration of the configuration's
    // library, found by its symbol (13.1). None when no such entity, or
    // more than one, is known.
    [[nodiscard]] std::optional<UnitId> configured_entity(const vhdl::Unit& configuration) const
    {
        if (configuration.kind != vhdl::UnitKind::configuration) {
            return std::nullopt;
        }
        const auto symbol = support::vhdl_symbol(support::encode_vhdl_identifier(
            configuration.primary_name, configuration.extended_primary_name));
        std::optional<UnitId> entity;
        for (const auto candidate : regions_.primary_units(
                 regions_.library_of(configuration), symbol, &configuration)) {
            const auto view = design_.find_unit(candidate);
            if (!view || view->vhdl == nullptr || view->vhdl->kind != vhdl::UnitKind::entity) {
                continue;
            }
            if (entity) {
                return std::nullopt;
            }
            entity = candidate;
        }
        return entity;
    }

    /// A direct entity instantiation (11.7.1) whose label project bindings
    /// name (project::Binding, `fsim::bind add INSTANCE -target ...`): its
    /// entity aspect is left unresolved, since the binding names the unit
    /// elaboration instantiates (validate_bindings, compiled_instance_target).
    /// When every binding of the label names the same VHDL entity, the
    /// instance's formals are that entity's and the actual of each formal
    /// generic subprogram its generic map leaves to a box default is decided
    /// here, at the instantiation (6.5.6.2: the subprogram with the formal's
    /// designator visible there whose profile conforms), exactly as for an
    /// instance of that entity (resolve_formals, bind_instance_subprograms).
    /// Otherwise nothing is decided here: elaboration binds each instance
    /// path to its own target, and an instance that relies on a box default
    /// of an entity one of the bindings names has no decided actual for
    /// every target (FSIM-VHDL-NAME-005; a `sv:` or `systemc:` target is
    /// no VHDL entity and decides none).
    void bind_retargeted_instance(const NameSite& site,
        const std::vector<VhdlInstanceBinding>& bindings)
    {
        auto& instance = *site.instance;
        const auto* const unit = regions_.unit_of(site.scope);
        std::vector<UnitId> entities;
        std::unordered_set<std::uint32_t> named;
        bool same = !bindings.empty();
        for (const auto& binding : bindings) {
            const auto entity = binding_entity(binding, unit);
            if (!entity) {
                same = false;
                continue;
            }
            if (named.insert(entity->value()).second) {
                entities.push_back(*entity);
            }
        }
        if (same && entities.size() == 1U) {
            Resolution bound;
            bound.status = Visibility::found;
            bound.units = { entities.front() };
            resolve_formals(instance, bound);
            return;
        }
        for (const auto entity : entities) {
            const auto* const formal = box_default_relied_on(instance, entity);
            if (formal == nullptr) {
                continue;
            }
            const auto view = design_.find_unit(entity);
            error("FSIM-VHDL-NAME-005",
                "the box default of formal generic subprogram '" + formal->name
                    + "' of entity '" + (view && view->vhdl != nullptr ? view->vhdl->name : "")
                    + "' cannot be decided at instance '" + instance.name
                    + "': the project bindings of label '" + instance.name
                    + "' do not all name that entity (IEEE 1076-2019 6.5.6.2)",
                instance.source);
            return;
        }
    }

    /// The entity declaration a project binding's `vhdl:[L.]E[(A)]` target
    /// names, found by its stored symbols in the library units' index
    /// (13.1): the entity E of library L (WORK, or no library written: the
    /// library of `from`, the design unit holding the instance, 13.2) with
    /// the architecture A when one is written. None for any other binding,
    /// or when no such entity (or more than one) is known.
    [[nodiscard]] std::optional<UnitId> binding_entity(
        const VhdlInstanceBinding& binding, const vhdl::Unit* const from) const
    {
        if (binding.target != VhdlInstanceBinding::Target::vhdl || from == nullptr
            || !binding.entity.valid()) {
            return std::nullopt;
        }
        const auto library = binding.library.valid() && binding.library != work_
            ? binding.library
            : regions_.library_of(*from);
        std::optional<UnitId> entity;
        for (const auto candidate : regions_.primary_units(library, binding.entity, from)) {
            const auto view = design_.find_unit(candidate);
            if (!view || view->vhdl == nullptr || view->vhdl->kind != vhdl::UnitKind::entity) {
                continue;
            }
            if (entity) {
                return std::nullopt;
            }
            entity = candidate;
        }
        if (entity && binding.architecture.valid()
            && !regions_.architecture(*entity, binding.architecture)) {
            return std::nullopt;
        }
        return entity;
    }

    /// The first formal generic subprogram with a box default (6.5.6.2) of
    /// the generic clause of `entity` that the generic map of `instance`
    /// leaves to its default: associated by no positional or named
    /// association (6.5.7.1), or with `open` or `<>`. Nullptr when none.
    [[nodiscard]] const vhdl::Declaration* box_default_relied_on(
        const vhdl::Instance& instance, const UnitId entity) const
    {
        using Form = vhdl::DeclarationForm;
        const auto scope = regions_.unit_scope(entity);
        if (!scope) {
            return nullptr;
        }
        const auto members = design_.vhdl_declarations_in_scope(*scope);
        if (!members) {
            return nullptr;
        }
        std::vector<const vhdl::Association*> positional;
        std::unordered_map<std::uint32_t, const vhdl::Association*> by_designator;
        for (const auto& association : instance.generic_map) {
            if (!association.formal) {
                positional.push_back(&association);
                continue;
            }
            const auto parts = selected_parts(*association.formal);
            if (!parts.empty()) {
                by_designator.try_emplace(parts.front().index(), &association);
            }
        }
        std::size_t position { };
        for (const auto id : *members) {
            const auto view = design_.find_declaration(id);
            if (!view || view->vhdl == nullptr) {
                continue;
            }
            const auto& generic = *view->vhdl;
            const auto form = generic.form;
            if (form != Form::generic_constant && form != Form::generic_type
                && form != Form::generic_function && form != Form::generic_procedure
                && form != Form::generic_package) {
                continue;
            }
            const auto index = position++;
            if ((form != Form::generic_function && form != Form::generic_procedure)
                || !generic.callable || !generic.callable->default_box) {
                continue;
            }
            const vhdl::Association* association = index < positional.size()
                ? positional[index]
                : nullptr;
            if (association == nullptr) {
                const auto found = by_designator.find(support::vhdl_symbol(generic.name).index());
                association = found != by_designator.end() ? found->second : nullptr;
            }
            if (association == nullptr || association->kind == vhdl::AssociationKind::open
                || association->kind == vhdl::AssociationKind::default_box) {
                return &generic;
            }
        }
        return nullptr;
    }

    // 3.4.1-3.4.3: the region the block specification of a block
    // configuration denotes: an architecture body, named by its simple
    // name, of the entity of the configuration declaration (the outermost
    // block configuration, 3.4.1) or of the entity a component
    // configuration binds (3.4.3: `within` is that entity's scope); else
    // the label of a block or generate statement immediately within the
    // enclosing block (`within`, 3.4.2). None when it is not found.
    [[nodiscard]] std::optional<ScopeId> configured_region(const NameSite& site,
        const std::vector<support::SymbolId>& parts)
    {
        if (parts.size() != 1U) {
            return std::nullopt;
        }
        std::optional<UnitId> entity;
        if (!site.within) {
            const auto* const unit = regions_.unit_of(site.scope);
            if (unit == nullptr || unit->kind != vhdl::UnitKind::configuration) {
                return std::nullopt;
            }
            entity = configured_entity(*unit);
        } else {
            const auto* const region = regions_.find(*site.within);
            const auto* const unit = regions_.unit_of(*site.within);
            if (region == nullptr || unit == nullptr) {
                return std::nullopt;
            }
            if (unit->kind == vhdl::UnitKind::entity
                && regions_.unit_scope(region->unit) == *site.within) {
                entity = region->unit;
            } else {
                // 3.4.2: a block or generate statement label of the block.
                if (!constructs_) {
                    build_constructs();
                }
                const auto found
                    = constructs_->by_label.find(label_key(*site.within, parts.front()));
                if (found == constructs_->by_label.end() || !found->second.scope
                    || (found->second.kind != vhdl::ConstructKind::block
                        && found->second.kind != vhdl::ConstructKind::generate)) {
                    return std::nullopt;
                }
                return found->second.scope;
            }
        }
        if (!entity) {
            return std::nullopt;
        }
        const auto architecture = regions_.architecture(*entity, parts.front());
        const auto view = architecture ? design_.find_unit(*architecture)
                                       : std::optional<CompiledUnitView> { };
        if (!view || view->vhdl == nullptr || !view->vhdl->scope.valid()) {
            return std::nullopt;
        }
        return view->vhdl->scope;
    }

    // 7.3.2.2, 12.3 k, l: an actual of a configuration specification's
    // binding indication that names a local of the component is read in the
    // component's declarative region, which becomes the expression's scope
    // (and its semantic identity's). Only within one unit: the component's
    // region is in the specification's unit (a component of a package keeps
    // the actual's scope).
    void move_expression_scope(const ExpressionId id, const ScopeId scope)
    {
        const auto& identities = design_.semantics.expression_identities();
        const auto& scopes = design_.semantics.scopes();
        if (!scope.valid() || scope.value() >= scopes.size()
            || id.value() >= identities.size()) {
            return;
        }
        const auto current = identities[id.value()].scope;
        if (!current.valid() || current.value() >= scopes.size()
            || scopes[current.value()].unit != scopes[scope.value()].unit) {
            return;
        }
        const auto* const found = design_.vhdl_hir.find_expression(id);
        if (found == nullptr) {
            return;
        }
        auto& expression = design_.vhdl_hir.mutable_expressions()
            [static_cast<std::size_t>(found - design_.vhdl_hir.expressions().data())];
        expression.scope = scope;
        design_.semantics.rebind_expression_scope(id, scope);
    }

    // 12.3 m, n: the formal part of a named association of a binding
    // indication's generic or port map names a formal generic or port of
    // the entity its entity aspect denotes, found by its symbol in the
    // entity's region. A port map formal part `f(s)` whose `f` is no port
    // of the entity converts the port `s` (6.5.7.1): the parser kept it as
    // the individual-association group of `f`, each choice naming a port
    // of mode out, inout or buffer, with one call `f(s)` per element; the
    // association is marked and each `s` bound to its port (the typing of
    // the calls decides `f`, 12.5). The entity's scope is given back
    // (`region`).
    void resolve_binding_formals(vhdl::BindingIndication& binding, const Resolution& target,
        std::optional<ScopeId>* region_out)
    {
        if (target.units.size() != 1U || !target.candidates.empty()) {
            return;
        }
        const auto scope = regions_.unit_scope(target.units.front());
        const auto* const unit = scope ? regions_.unit_of(*scope) : nullptr;
        const auto* const region = scope ? regions_.find(*scope) : nullptr;
        if (unit == nullptr || region == nullptr || unit->kind != vhdl::UnitKind::entity) {
            return;
        }
        if (region_out != nullptr) {
            *region_out = *scope;
        }
        // The formal generic or port of the entity declared by `symbol`.
        const auto formal_named = [&](const support::SymbolId symbol,
                                      const bool ports) -> const vhdl::Declaration* {
            const auto declared = region->declared.find(symbol.index());
            if (declared == region->declared.end()) {
                return nullptr;
            }
            for (const auto id : declared->second) {
                const auto view = design_.find_declaration(id);
                if (view && view->vhdl != nullptr && view->vhdl->scope == *scope
                    && (ports ? view->vhdl->form == vhdl::DeclarationForm::port
                              : vhdl::is_generic_formal(view->vhdl->form))) {
                    return view->vhdl;
                }
            }
            return nullptr;
        };
        // The port of the entity a simple-name expression names (a choice
        // of a conversion group, the operand of its call).
        const auto port_expression = [&](const ExpressionId id) -> const vhdl::Declaration* {
            const auto* const found = design_.vhdl_hir.find_expression(id);
            if (found == nullptr || found->kind != vhdl::ExpressionKind::name
                || !found->referenced_name) {
                return nullptr;
            }
            const auto parts = selected_parts(*found->referenced_name);
            return parts.size() == 1U ? formal_named(parts.front(), true) : nullptr;
        };
        const auto bind_port = [&](const ExpressionId id, const vhdl::Declaration& port) {
            const auto* const found = design_.vhdl_hir.find_expression(id);
            if (found == nullptr) {
                return;
            }
            auto& expression = design_.vhdl_hir.mutable_expressions()
                [static_cast<std::size_t>(found - design_.vhdl_hir.expressions().data())];
            expression.referenced_name->selected = port.id;
            expression.referenced_name->overloads.clear();
            expression.referenced_name->analyzed = true;
        };
        const auto converted = [&](const vhdl::Association& association) {
            if (association.kind != vhdl::AssociationKind::expression
                || !association.expression) {
                return false;
            }
            const auto* const group = design_.vhdl_hir.find_expression(*association.expression);
            if (group == nullptr || group->kind != vhdl::ExpressionKind::aggregate
                || group->marker != support::ExpressionMarker::vhdl_formal_subelements
                || group->associations.empty()
                || association.formal_conversion_calls.size() != group->associations.size()) {
                return false;
            }
            return std::ranges::all_of(group->associations,
                [&](const vhdl::AggregateAssociation& element) {
                    if (element.choices.size() != 1U) {
                        return false;
                    }
                    const auto* const port = port_expression(element.choices.front());
                    return port != nullptr
                        && (port->direction == vhdl::Direction::output
                            || port->direction == vhdl::Direction::inout
                            || port->direction == vhdl::Direction::buffer);
                });
        };
        const auto bind = [&](std::vector<vhdl::Association>& map, const bool ports) {
            for (auto& association : map) {
                // Whether `f(s) => d` converts is decided here, by the
                // entity's ports (6.5.7.1), not by what the association
                // holds.
                if (!association.formal || association.formal->analyzed) {
                    continue;
                }
                const auto parts = selected_parts(*association.formal);
                if (parts.empty()) {
                    continue;
                }
                if (const auto* const formal = formal_named(parts.front(), ports)) {
                    // The rest of a selected formal (`outer.a`) is an
                    // element selected by type (8.3).
                    association.formal->selected = formal->id;
                    association.formal->overloads.clear();
                    association.formal->analyzed = true;
                    association.formal_conversion = false;
                    continue;
                }
                association.formal_conversion = ports && converted(association);
                if (!association.formal_conversion) {
                    continue;
                }
                const auto* const group
                    = design_.vhdl_hir.find_expression(*association.expression);
                const auto elements = group->associations;
                for (std::size_t index { }; index < elements.size(); ++index) {
                    const auto choice = elements[index].choices.front();
                    const auto* const port = port_expression(choice);
                    bind_port(choice, *port);
                    const auto* const call = design_.vhdl_hir.find_expression(
                        association.formal_conversion_calls[index]);
                    if (call != nullptr && !call->operands.empty()
                        && port_expression(call->operands.front()) == port) {
                        bind_port(call->operands.front(), *port);
                    }
                }
            }
        };
        bind(binding.generic_map, false);
        bind(binding.port_map, true);
    }

    // The formals of a package instantiation's named generic associations
    // (4.9, 6.5.7.1): each formal designator is a formal generic of the
    // uninstantiated package's generic clause, found by its symbol in that
    // region (an operator symbol of a generic function too).
    void resolve_template_formals(std::vector<vhdl::Association>& map,
        const Resolution& target)
    {
        std::optional<ScopeId> scope;
        if (target.units.size() == 1U && target.candidates.empty()) {
            scope = regions_.unit_scope(target.units.front());
        } else if (target.candidates.size() == 1U && target.units.empty()) {
            if (const auto view = design_.find_declaration(target.candidates.front());
                view && view->vhdl != nullptr && view->vhdl->nested_scope) {
                scope = *view->vhdl->nested_scope;
            }
        }
        const Region* const region = scope ? regions_.find(*scope) : nullptr;
        if (region == nullptr) {
            return;
        }
        for (auto& association : map) {
            if (!association.formal || association.formal->analyzed
                || association.formal_conversion) {
                continue;
            }
            const auto text = association.formal->text();
            auto declared = region->declared.find(support::vhdl_symbol(text).index());
            if (declared == region->declared.end() && text.size() >= 2U
                && text.front() == '"' && text.back() == '"') {
                declared = region->declared.find(
                    support::vhdl_symbol(text.substr(1U, text.size() - 2U)).index());
            }
            if (declared == region->declared.end()) {
                continue;
            }
            for (const auto id : declared->second) {
                const auto view = design_.find_declaration(id);
                if (view && view->vhdl != nullptr && view->vhdl->scope == *scope
                    && vhdl::is_generic_formal(view->vhdl->form)) {
                    association.formal->selected = id;
                    association.formal->overloads.clear();
                    association.formal->analyzed = true;
                    break;
                }
            }
        }
    }

    // The formals of an instance's named associations (6.5.7): each formal
    // designator is an interface declaration of the instantiated entity or
    // component, found by its symbol among that interface list (an operator
    // symbol of a generic function too). Individual associations of one
    // formal (`p(1) => a, p(2) => b`, `p.x => c`) are one association of
    // `p` whose element choices the parser grouped (6.5.7.1); an instance's
    // formal conversions `f(s) => d` are parsed as `s` associated with an
    // implicit signal.
    void resolve_formals(vhdl::Instance& instance, const Resolution& target)
    {
        using Form = vhdl::DeclarationForm;
        const vhdl::ComponentProfile* component = nullptr;
        const Region* entity = nullptr;
        if (target.units.size() == 1U) {
            if (const auto scope = regions_.unit_scope(target.units.front())) {
                entity = regions_.find(*scope);
            }
        } else if (target.candidates.size() == 1U) {
            if (const auto view = design_.find_declaration(target.candidates.front());
                view && view->vhdl != nullptr && view->vhdl->form == Form::component
                && view->vhdl->component) {
                component = &*view->vhdl->component;
            }
        }
        if (component == nullptr && entity == nullptr) {
            return;
        }
        const auto interface = [](const vhdl::Declaration& declaration, const bool ports) {
            return ports ? declaration.form == Form::port
                         : declaration.form == Form::generic_constant
                    || declaration.form == Form::generic_type
                    || declaration.form == Form::generic_function
                    || declaration.form == Form::generic_procedure
                    || declaration.form == Form::generic_package;
        };
        const auto bind = [&](std::vector<vhdl::Association>& map, const bool ports) {
            for (auto& association : map) {
                if (!association.formal || association.formal->analyzed
                    || association.formal_conversion) {
                    continue;
                }
                const auto parts = selected_parts(*association.formal);
                if (parts.empty()) {
                    continue;
                }
                std::optional<DeclarationId> found;
                const auto consider = [&](const DeclarationId id) {
                    const auto view = design_.find_declaration(id);
                    if (!found && view && view->vhdl != nullptr
                        && interface(*view->vhdl, ports)
                        && support::vhdl_symbol(view->vhdl->name) == parts.front()) {
                        found = id;
                    }
                };
                if (component != nullptr) {
                    for (const auto id : ports ? component->ports : component->generics) {
                        consider(id);
                    }
                } else if (const auto declared = entity->declared.find(parts.front().index());
                    declared != entity->declared.end()) {
                    for (const auto id : declared->second) {
                        consider(id);
                    }
                }
                if (!found) {
                    continue;
                }
                // The rest of a selected formal (`outer.a`) is an element
                // selected by type (8.3).
                association.formal->selected = *found;
                association.formal->overloads.clear();
                association.formal->analyzed = true;
                if (ports && association.expression) {
                    conversion_formals_.emplace_back(*association.expression, *found);
                }
            }
        };
        bind(instance.generic_map, false);
        bind(instance.port_map, true);
        // The generic clause in declaration order (positional association,
        // 6.5.7.1), kept when it declares a formal generic subprogram.
        std::vector<DeclarationId> generics;
        if (component != nullptr) {
            generics = component->generics;
        } else if (const auto scope = regions_.unit_scope(target.units.front())) {
            if (const auto members = design_.vhdl_declarations_in_scope(*scope)) {
                for (const auto id : *members) {
                    const auto view = design_.find_declaration(id);
                    if (view && view->vhdl != nullptr && interface(*view->vhdl, false)) {
                        generics.push_back(id);
                    }
                }
            }
        }
        const bool subprograms = std::ranges::any_of(generics, [&](const DeclarationId id) {
            const auto view = design_.find_declaration(id);
            return view && view->vhdl != nullptr
                && (view->vhdl->form == Form::generic_function
                    || view->vhdl->form == Form::generic_procedure);
        });
        if (subprograms) {
            instance_generics_.emplace_back(instance.id, std::move(generics));
        }
    }

    /// 6.5.6.2, 6.5.7.2 (gate BD2 K4 C4b): the actual of each formal generic
    /// subprogram of a component or entity instantiation, decided at the
    /// instantiation by the binder of 4.9/4.4 copies (the formal's profile
    /// with the instance's generic type actuals; an explicit subprogram
    /// before a predefined one, 12.3; a box or default name resolved where
    /// the generic map is written). An associated actual stores the result
    /// on its expression (resolved_declaration, resolved_standard or
    /// predefined_operation); a default becomes an `implied` association
    /// whose expression carries it. Elaboration reads the stored result. An
    /// actual nothing fits stays undecided (its error is the instance's
    /// elaboration error).
    void bind_instance_subprograms()
    {
        using Form = vhdl::DeclarationForm;
        for (const auto& [instance_id, generics] : instance_generics_) {
            const auto* const found = design_.vhdl_hir.find_instance(instance_id);
            if (found == nullptr) {
                continue;
            }
            const auto position
                = static_cast<std::size_t>(found - design_.vhdl_hir.instances().data());
            std::vector<const vhdl::Declaration*> formals;
            for (const auto id : generics) {
                formals.push_back(design_.vhdl_hir.find_declaration(id));
            }
            if (std::ranges::find(formals, nullptr) != formals.end()) {
                continue;
            }
            std::vector<VhdlGenericActual> actuals;
            std::vector<std::optional<std::size_t>> bound;
            {
                const auto& instance = *found;
                const GenericMapSite site { instance.generic_map, instance.name,
                    instance.scope, instance.source, false, false };
                if (!bind_generic_map(site, formals, actuals, &bound)) {
                    continue;
                }
            }
            for (std::size_t index { }; index < formals.size() && index < actuals.size(); ++index) {
                const auto& formal = *formals[index];
                const auto& actual = actuals[index];
                if ((formal.form != Form::generic_function && formal.form != Form::generic_procedure)
                    || (!actual.subprogram
                        && actual.subprogram_standard == support::StandardDeclaration::none
                        && actual.subprogram_operation == vhdl::PredefinedOperation::none)) {
                    continue;
                }
                auto& instance = design_.vhdl_hir.mutable_instances()[position];
                auto* association = bound[index] ? &instance.generic_map[*bound[index]] : nullptr;
                if (association != nullptr && association->kind == vhdl::AssociationKind::expression
                    && association->expression) {
                    store_subprogram_actual(*association->expression, actual);
                    continue;
                }
                // The default (6.5.6.2): an implied association of the formal.
                const auto expression = implied_subprogram_actual(instance, formal, actual);
                auto& map = design_.vhdl_hir.mutable_instances()[position].generic_map;
                if (association != nullptr) {
                    association = &map[*bound[index]];
                    association->kind = vhdl::AssociationKind::implied;
                    association->expression = expression;
                    continue;
                }
                vhdl::Association implied;
                vhdl::Name designator;
                designator.spelling = formal.name;
                designator.canonical = support::canonical_vhdl_spelling(formal.name);
                designator.symbol = support::vhdl_symbol(designator.text());
                designator.selected = formal.id;
                designator.analyzed = true;
                implied.formal = std::move(designator);
                implied.kind = vhdl::AssociationKind::implied;
                implied.expression = expression;
                implied.source = design_.vhdl_hir.instances()[position].source;
                map.push_back(std::move(implied));
            }
        }
        instance_generics_.clear();
    }

    /// The stored result of a formal generic subprogram's actual (C4b).
    void store_subprogram_actual(const ExpressionId id, const VhdlGenericActual& actual)
    {
        const auto* const found = design_.vhdl_hir.find_expression(id);
        if (found == nullptr) {
            return;
        }
        auto& expression = design_.vhdl_hir.mutable_expressions()
            [static_cast<std::size_t>(found - design_.vhdl_hir.expressions().data())];
        if (actual.subprogram) {
            expression.resolved_declaration = *actual.subprogram;
        } else if (actual.subprogram_standard != support::StandardDeclaration::none) {
            expression.resolved_standard = actual.subprogram_standard;
        } else {
            expression.predefined_operation = actual.subprogram_operation;
        }
    }

    /// The expression of an implied association (C4b): the default's
    /// subprogram written as its designator at the instantiation, an
    /// operator symbol as a string literal (4.5.2), with the stored result.
    [[nodiscard]] ExpressionId implied_subprogram_actual(const vhdl::Instance& instance,
        const vhdl::Declaration& formal, const VhdlGenericActual& actual)
    {
        vhdl::Expression expression;
        expression.id = design_.semantics.add_expression_identity(
            instance.scope, instance.source, instance.origin);
        expression.scope = instance.scope;
        expression.source = instance.source;
        expression.origin = instance.origin;
        const auto* const chosen = actual.subprogram
            ? design_.vhdl_hir.find_declaration(*actual.subprogram)
            : nullptr;
        if (!actual.subprogram_designator.empty()) {
            expression.kind = vhdl::ExpressionKind::string_literal;
            expression.text = "\"" + actual.subprogram_designator + "\"";
        } else {
            vhdl::Name name;
            name.spelling = chosen != nullptr ? chosen->name
                : !actual.subprogram_identifier.empty() ? actual.subprogram_identifier
                : formal.name;
            name.canonical = support::canonical_vhdl_spelling(name.spelling);
            name.symbol = support::vhdl_symbol(name.text());
            name.selected = actual.subprogram;
            name.standard = actual.subprogram_standard;
            name.analyzed = true;
            expression.text = name.spelling;
            if (vhdl::operator_designator(name.spelling)) {
                expression.kind = vhdl::ExpressionKind::string_literal;
            } else {
                expression.kind = vhdl::ExpressionKind::name;
                expression.referenced_name = std::move(name);
            }
        }
        const auto id = expression.id;
        design_.vhdl_hir.mutable_expressions().push_back(std::move(expression));
        design_.vhdl_hir.note_structure_changed();
        store_subprogram_actual(id, actual);
        return id;
    }

    // The implicit signal of a formal part f(s) (6.5.7.1) has its formal's
    // subtype: its written type mark is the formal declaration's, as
    // analyzed in the formal's unit (run after every unit's names).
    // A record mode-view interface without a subtype indication of its own
    // has the view's record subtype (IEEE 1076-2019 6.5.2), as analyzed
    // where the view is declared (its type mark resolved there); a converse
    // view's is its base view's (6.5.2, 16.2.6). The view names are the
    // ones analysis stored (gate BD2 K3: the mode views are composed after
    // analysis, compose_vhdl_mode_views); every interface of the units
    // (ports, component ports, parameters) is given it before typing.
    void complete_view_interfaces(const std::vector<UnitId>& units)
    {
        auto& hir = design_.vhdl_hir;
        for (const auto unit_id : units) {
            const auto* const items = design_.vhdl_unit_items(unit_id);
            if (items == nullptr) {
                continue;
            }
            const std::vector<std::uint32_t> positions(
                items->declarations.begin(), items->declarations.end());
            for (const auto position : positions) {
                const auto& interface = hir.declarations()[position];
                // Given once: the region of a unit is analyzed and typed
                // ahead of the rest (analyze_region).
                if (!interface.interface_view || interface.interface_view->explicit_subtype
                    || (interface.subtype && interface.subtype->written_type_mark)
                    || interface.interface_view->form != vhdl::ModeViewElementForm::record_view
                    || regions_.instance_copy(interface.scope)) {
                    continue;
                }
                const auto* const record = view_record_subtype(interface.interface_view->view);
                if (record == nullptr || !record->written_type_mark
                    || !record->written_type_mark->analyzed) {
                    continue;
                }
                auto subtype = *record;
                hir.mutable_declarations()[position].subtype = std::move(subtype);
            }
        }
    }

    /// The record subtype of the mode view an analyzed view name denotes,
    /// through converse views (6.5.2, 16.2.6); nullptr when the name
    /// denotes no mode view.
    [[nodiscard]] const vhdl::SubtypeIndication* view_record_subtype(
        const vhdl::Name& view_name) const
    {
        const auto* view = analyzed_selection(view_name);
        std::unordered_set<std::uint32_t> visited;
        while (view != nullptr && view->mode_view && visited.insert(view->id.value()).second) {
            if (!view->mode_view->converse_of) {
                return &view->mode_view->record_subtype;
            }
            view = analyzed_selection(*view->mode_view->converse_of);
        }
        return nullptr;
    }

    /// The record type a mode view's record subtype indication denotes
    /// (6.5.2): its type mark's target, else the type its analyzed written
    /// mark's declaration declares, through subtypes and aliases (6.3,
    /// 6.6.2); nullptr when that is no record type. The type the composer
    /// (compose_vhdl_mode_views) takes for the view.
    [[nodiscard]] const vhdl::TypeDefinition* view_record_type(
        const vhdl::SubtypeIndication& subtype) const
    {
        const auto* type = base_definition(subtype.type_mark.target);
        if (type == nullptr && subtype.written_type_mark
            && subtype.written_type_mark->analyzed) {
            type = base_definition(
                vhdl::mark_target(design_.vhdl_hir, *subtype.written_type_mark));
        }
        return type != nullptr && type->form == vhdl::TypeForm::record ? type : nullptr;
    }

    /// IEEE 1076-2019 6.5.2: each element designator of a mode view
    /// declaration denotes an element of the view's record subtype. Like
    /// the suffix of a selected name that selects a record element (8.3) or
    /// an element choice of a record aggregate (9.3.3.2), it is resolved by
    /// that record type, not by visibility: the element whose identifier is
    /// the designator's (15.4). The element's position is stored
    /// (ModeViewElement::record_element) and every later reader, the
    /// composer and the elaborator, indexes by it (gate BD2 K3). A
    /// designator that denotes no element of the type keeps none: the view
    /// is then not composed, and the check step reports it with the views
    /// that omit an element or apply a nested view to an incompatible
    /// element (FSIM-VHDL-SEM-110). The parser rejects a designator written
    /// twice (FSIM-VHDL-SEM-107). A converse view (6.5.2, 16.2.6) takes its
    /// base view's elements when composed. A generic-mapped package copy's
    /// view (4.9) keeps the positions copied from its template, whose
    /// record type's elements the copy's has in the same order, or takes
    /// them here when the copy was made before its template's were.
    void resolve_mode_view_designators(const std::vector<UnitId>& units)
    {
        auto& hir = design_.vhdl_hir;
        // The positions of a record type's elements by identifier, built
        // once per record type.
        std::unordered_map<std::uint32_t, std::unordered_map<std::uint32_t, std::uint32_t>>
            record_positions;
        for (const auto unit_id : units) {
            const auto* const items = design_.vhdl_unit_items(unit_id);
            if (items == nullptr) {
                continue;
            }
            const std::vector<std::uint32_t> positions(
                items->declarations.begin(), items->declarations.end());
            for (const auto position : positions) {
                const auto& declaration = hir.declarations()[position];
                if (!declaration.mode_view || declaration.mode_view->converse_of
                    || declaration.mode_view->elements.empty()) {
                    continue;
                }
                const auto* const record
                    = view_record_type(declaration.mode_view->record_subtype);
                if (record == nullptr) {
                    continue;
                }
                auto [entry, inserted] = record_positions.try_emplace(record->id.value());
                if (inserted) {
                    entry->second.reserve(record->record_elements.size());
                    for (std::uint32_t index { }; index < record->record_elements.size(); ++index) {
                        entry->second.emplace(
                            support::vhdl_symbol(record->record_elements[index].name).index(),
                            index);
                    }
                }
                const auto* const by_identifier = &entry->second;
                for (auto& element : hir.mutable_declarations()[position].mode_view->elements) {
                    const auto symbol = element.element.symbol.valid()
                        ? element.element.symbol
                        : support::vhdl_symbol(element.element.text());
                    if (const auto found = by_identifier->find(symbol.index());
                        found != by_identifier->end()) {
                        element.record_element = found->second;
                    }
                }
            }
        }
    }

    /// The block statements (11.2) of `units`, the generate regions of kind
    /// block at any depth, in no particular order.
    [[nodiscard]] std::vector<vhdl::GenerateRegion*> block_regions(
        const std::vector<UnitId>& units)
    {
        std::unordered_set<std::uint32_t> wanted;
        for (const auto unit : units) {
            wanted.insert(unit.value());
        }
        // The units table is taken for writing only when a unit of `units`
        // has a block (a mutation advances the HIR's revision).
        const auto has_block = [](const auto& self, const vhdl::GenerateRegion& region) -> bool {
            return region.kind == vhdl::GenerateKind::block
                || std::ranges::any_of(region.nested, [&](const vhdl::GenerateRegion& nested) {
                       return self(self, nested);
                   });
        };
        const auto& units_table = design_.vhdl_hir.units();
        if (std::ranges::none_of(units_table, [&](const vhdl::Unit& unit) {
                return unit.id.valid() && wanted.contains(unit.id.value())
                    && std::ranges::any_of(unit.generates, [&](const vhdl::GenerateRegion& region) {
                           return has_block(has_block, region);
                       });
            })) {
            return { };
        }
        std::vector<vhdl::GenerateRegion*> blocks;
        std::vector<vhdl::GenerateRegion*> pending;
        for (auto& unit : design_.vhdl_hir.mutable_units()) {
            if (!unit.id.valid() || !wanted.contains(unit.id.value())) {
                continue;
            }
            for (auto& region : unit.generates) {
                pending.push_back(&region);
            }
        }
        while (!pending.empty()) {
            auto* const region = pending.back();
            pending.pop_back();
            if (region->kind == vhdl::GenerateKind::block) {
                blocks.push_back(region);
            }
            for (auto& nested : region->nested) {
                pending.push_back(&nested);
            }
        }
        return blocks;
    }

    /// IEEE 1076-2019 11.2, 6.5.6.1, 6.5.7.1: a formal designator of a block
    /// header's generic or port map denotes an interface declaration of
    /// that block's generic or port clause, found by its identifier (15.4)
    /// among the block's own interface declarations, as an instance's
    /// formals are among the instantiated unit's (resolve_formals). The
    /// declaration is stored as the formal's selection (gate BD2 K3):
    /// typing types the actuals by it and elaboration associates by it.
    /// A selected formal (`p.x`) names its base port; the rest selects an
    /// element by type (8.3). A formal no interface declaration of the
    /// block declares stays unanalyzed.
    void resolve_block_formals(const std::vector<UnitId>& units)
    {
        for (auto* const region : block_regions(units)) {
            std::unordered_map<std::uint32_t, DeclarationId> ports;
            std::unordered_map<std::uint32_t, DeclarationId> generics;
            for (const auto id : region->declarations) {
                const auto view = design_.find_declaration(id);
                if (!view || view->vhdl == nullptr || view->vhdl->scope != region->scope) {
                    continue;
                }
                if (view->vhdl->form == vhdl::DeclarationForm::port) {
                    ports.try_emplace(support::vhdl_symbol(view->vhdl->name).index(), id);
                } else if (vhdl::is_generic_formal(view->vhdl->form)) {
                    generics.try_emplace(support::vhdl_symbol(view->vhdl->name).index(), id);
                }
            }
            const auto bind = [&](std::vector<vhdl::Association>& map,
                                  const std::unordered_map<std::uint32_t, DeclarationId>& clause) {
                for (auto& association : map) {
                    if (!association.formal || association.formal->analyzed
                        || association.formal_conversion) {
                        continue;
                    }
                    const auto parts = selected_parts(*association.formal);
                    if (parts.empty()) {
                        continue;
                    }
                    const auto found = clause.find(parts.front().index());
                    if (found == clause.end()) {
                        continue;
                    }
                    association.formal->selected = found->second;
                    association.formal->overloads.clear();
                    association.formal->analyzed = true;
                }
            };
            bind(region->generic_map, generics);
            bind(region->port_map, ports);
        }
    }

    /// IEEE 1076-2019 6.5.7.1, 8.3: in the group of the individual
    /// associations `f.e => a` of a block's record port f (the parser's
    /// aggregate marked vhdl_formal_subelements), each choice is the simple
    /// name of an element of f's record type, resolved by that type, not by
    /// visibility: the element whose identifier is the choice's (15.4). Its
    /// position is stored (AggregateAssociation::record_element, gate BD2
    /// K3), and the choices of a nested group (`f.e.g => a`) by the record
    /// type of element e. Elaboration routes the parts by these positions.
    void resolve_block_formal_subelements(const std::vector<UnitId>& units)
    {
        std::unordered_map<std::uint32_t, std::unordered_map<std::uint32_t, std::uint32_t>>
            record_positions;
        for (auto* const region : block_regions(units)) {
            for (const auto& association : region->port_map) {
                if (!association.formal || !association.formal->analyzed
                    || !association.formal->selected || !association.expression
                    || selected_parts(*association.formal).size() != 1U) {
                    continue;
                }
                const auto formal = design_.find_declaration(*association.formal->selected);
                if (!formal || formal->vhdl == nullptr || !formal->vhdl->subtype) {
                    continue;
                }
                if (const auto* const record = view_record_type(*formal->vhdl->subtype)) {
                    store_subelement_positions(*association.expression, *record,
                        record_positions);
                }
            }
        }
    }

    void store_subelement_positions(const ExpressionId group,
        const vhdl::TypeDefinition& record,
        std::unordered_map<std::uint32_t, std::unordered_map<std::uint32_t, std::uint32_t>>&
            record_positions)
    {
        auto& hir = design_.vhdl_hir;
        const auto view = design_.find_expression(group);
        if (!view || view->vhdl == nullptr
            || view->vhdl->kind != vhdl::ExpressionKind::aggregate
            || view->vhdl->marker != support::ExpressionMarker::vhdl_formal_subelements) {
            return;
        }
        const auto position
            = static_cast<std::size_t>(view->vhdl - hir.expressions().data());
        auto [entry, inserted] = record_positions.try_emplace(record.id.value());
        if (inserted) {
            entry->second.reserve(record.record_elements.size());
            for (std::uint32_t index { }; index < record.record_elements.size(); ++index) {
                entry->second.emplace(
                    support::vhdl_symbol(record.record_elements[index].name).index(), index);
            }
        }
        const auto* const by_identifier = &entry->second;
        const auto count = hir.expressions()[position].associations.size();
        for (std::size_t item { }; item < count; ++item) {
            const auto& association = hir.expressions()[position].associations[item];
            if (association.choices.size() != 1U) {
                continue;
            }
            const auto choice = design_.find_expression(association.choices.front());
            if (!choice || choice->vhdl == nullptr
                || choice->vhdl->kind != vhdl::ExpressionKind::name
                || !choice->vhdl->referenced_name) {
                continue;
            }
            const auto parts = selected_parts(*choice->vhdl->referenced_name);
            if (parts.size() != 1U) {
                continue;
            }
            const auto found = by_identifier->find(parts.front().index());
            if (found == by_identifier->end()) {
                continue;
            }
            const auto element = found->second;
            const auto value = association.value;
            hir.mutable_expressions()[position].associations[item].record_element = element;
            if (const auto* const nested
                = view_record_type(record.record_elements[element].subtype)) {
                // The table of `record` stays in place: an unordered_map
                // keeps its elements' addresses when the nested call adds.
                store_subelement_positions(value, *nested, record_positions);
            }
        }
    }

    void complete_conversion_signals()
    {
        auto& declarations = design_.vhdl_hir.mutable_declarations();
        for (const auto& [actual, formal] : conversion_formals_) {
            const auto expression = design_.find_expression(actual);
            if (!expression || expression->vhdl == nullptr
                || expression->vhdl->kind != vhdl::ExpressionKind::name
                || !expression->vhdl->referenced_name
                || !expression->vhdl->referenced_name->selected) {
                continue;
            }
            const auto signal = design_.find_declaration(
                *expression->vhdl->referenced_name->selected);
            const auto port = design_.find_declaration(formal);
            if (!signal || signal->vhdl == nullptr || !signal->vhdl->formal_conversion_signal
                || !signal->vhdl->subtype || !port || port->vhdl == nullptr
                || !port->vhdl->subtype || !port->vhdl->subtype->written_type_mark) {
                continue;
            }
            const auto position = static_cast<std::size_t>(
                signal->vhdl - design_.vhdl_hir.declarations().data());
            declarations.at(position).subtype->written_type_mark
                = port->vhdl->subtype->written_type_mark;
        }
        conversion_formals_.clear();
    }

    void resolve_ordinary(const NameSite& site, vhdl::Name& name,
        const std::vector<support::SymbolId>& parts, const TextPoint& at)
    {
        Resolution resolution;
        Denotation denotation
            = lookup_.denote(parts[0], site.scope, at, resolution);
        const Denotation first = denotation;
        const bool first_undeclared = resolution.status == Visibility::found
            && resolution.undeclared && resolution.candidates.empty();
        if (denotation.kind == Denotation::Kind::none
            && resolution.status != Visibility::found) {
            if (resolution.status == Visibility::not_found && parts.size() == 1U) {
                // Kept code (owner 11-19): a name a used standard package
                // declares only in other editions (16.4; e.g. SREAD and
                // TO_HSTRING are VHDL-2008).
                if (const auto* const package
                    = package_in_other_edition(site, part_text(name, 0));
                    package != nullptr) {
                    error("FSIM-ELAB-VHSTD-001",
                        "'" + part_text(name, 0)
                            + "' names no visible declaration: "
                            + std::string { package->library } + '.'
                            + std::string { package->package }
                            + " declares it only in another VHDL edition",
                        name.source);
                    return;
                }
            }
            (void)check(resolution, name, part_text(name, 0));
            return;
        }
        std::size_t denoted_parts = parts.size();
        for (std::size_t i = 1; i < parts.size(); ++i) {
            if (denotation.kind == Denotation::Kind::object
                || denotation.kind == Denotation::Kind::none) {
                denoted_parts = i;
                break; // 8.3, 8.4: the rest is selected by type
            }
            resolution = lookup_.member(denotation, parts[i], site.scope);
            if (resolution.status == Visibility::not_found) {
                error("FSIM-VHDL-NAME-003",
                    "'" + prefix_text(name, i) + "' has no member '"
                        + part_text(name, i) + "'",
                    name.source);
                return;
            }
            if (!check(resolution, name, part_text(name, i))) {
                return;
            }
            denotation = lookup_.denote(resolution);
        }
        store(name, resolution);
        target_ = resolution;
        store_construct(
            name, first, first_undeclared, parts[0], site.scope, parts.size() > 1U);
        if (denoted_parts < parts.size()) {
            name.selected_parts = static_cast<std::uint8_t>(
                std::min<std::size_t>(denoted_parts, 255U));
        }
        // The simple name of an enclosing named construct (an entity,
        // architecture, process, block, generate or loop label, 8.3): no
        // HIR declaration; `construct` holds it.
        if (parts.size() == 1U && denotation.kind == Denotation::Kind::region
            && resolution.status != Visibility::found) {
            name.analyzed = false;
            name.entity = vhdl::NameEntity::construct;
        }
    }

    /// IEEE 1076-2019 6.5.2: the mode view name of a view-based interface
    /// denotes a mode view declaration visible at the interface (12.3,
    /// 12.4). Resolved without the visibility errors; a name that is not
    /// visible (no declaration, a selected name with no such member), is
    /// ambiguous (homographs made potentially visible by several use
    /// clauses, 12.4) or denotes anything but a mode view is
    /// FSIM-VHDL-SEM-109, reported here from that resolution. Only a mode
    /// view found is stored: the composer (compose_vhdl_mode_views) and
    /// elaboration read it (gate BD2 K3).
    void resolve_mode_view_name(const NameSite& site, vhdl::Name& name,
        const std::vector<support::SymbolId>& parts, const TextPoint& at)
    {
        const bool was_quiet = quiet_;
        quiet_ = true;
        checked_status_ = Visibility::found;
        auto copy = name;
        resolve_ordinary(site, copy, parts, at);
        quiet_ = was_quiet;
        const auto* const view = copy.analyzed && copy.selected
            ? design_.vhdl_hir.find_declaration(*copy.selected)
            : nullptr;
        if (view != nullptr && view->mode_view) {
            name = std::move(copy);
            return;
        }
        const auto* const interface = site.declaration
            ? design_.vhdl_hir.find_declaration(*site.declaration)
            : nullptr;
        const std::string interface_name
            = interface != nullptr ? interface->name : std::string { };
        const std::string view_name
            = name.spelling.empty() ? std::string { name.text() } : name.spelling;
        error("FSIM-VHDL-SEM-109",
            checked_status_ == Visibility::ambiguous
                ? "mode view '" + view_name
                    + "' is visible from multiple packages for interface '"
                    + interface_name + "'"
                : "mode view '" + view_name + "' is not visible for interface '"
                    + interface_name + "'",
            name.source);
    }

    static std::string prefix_text(const vhdl::Name& name, const std::size_t count)
    {
        std::string text;
        for (std::size_t i = 0; i < count; ++i) {
            if (i != 0) {
                text += '.';
            }
            text += part_text(name, i);
        }
        return text;
    }

    void resolve_use(const NameSite& site, vhdl::Name& name,
        const std::vector<support::SymbolId>& parts, const TextPoint& at)
    {
        Denotation denotation;
        Resolution resolution;
        if (regions_.library_visible(parts[0], site.scope, at)) {
            denotation.kind = Denotation::Kind::library;
            denotation.library = parts[0];
        } else {
            // A prefix that is not a library logical name: a package made
            // visible by an earlier use clause, a package instance or an
            // enclosing package (12.4, 8.3).
            denotation = lookup_.denote(parts[0], site.scope, at, resolution);
            if (denotation.kind == Denotation::Kind::none
                || denotation.kind == Denotation::Kind::object) {
                if (resolution.status == Visibility::found) {
                    resolution.status = Visibility::not_found;
                }
                (void)check(resolution, name, part_text(name, 0));
                return;
            }
        }
        for (std::size_t i = 1; i < parts.size(); ++i) {
            if (i + 1 == parts.size() && parts[i] == all_) {
                // `L.P.all` (12.4): the clause makes every declaration of
                // what its prefix denotes potentially visible. The prefix's
                // denotation is stored (a library unit, STD.STANDARD, a
                // served package or a package instance declaration) with
                // its part count in selected_parts; a library prefix
                // (`L.all`) names no one unit and is not stored.
                if (denotation.kind != Denotation::Kind::library
                    && resolution.status == Visibility::found) {
                    store(name, resolution);
                    name.selected_parts
                        = static_cast<std::uint8_t>(std::min<std::size_t>(i, 255U));
                }
                return;
            }
            resolution = lookup_.member(denotation, parts[i], site.scope);
            if (resolution.status == Visibility::not_found) {
                error("FSIM-VHDL-NAME-003",
                    "'" + prefix_text(name, i) + "' has no member '"
                        + part_text(name, i) + "'",
                    name.source);
                return;
            }
            if (!check(resolution, name, part_text(name, i))) {
                return;
            }
            denotation = lookup_.denote(resolution);
        }
        // A clause naming a unit (`use L.P;`; a context reference `context
        // L.C;`, 13.4) stores the library unit (NameEntity::library_unit), a
        // clause naming a member of a package or region its declarations; a
        // library alone names no unit.
        if (denotation.kind != Denotation::Kind::library) {
            store(name, resolution);
        }
    }

    /// By label symbol index: the project bindings of that label.
    std::unordered_map<std::uint32_t, std::vector<VhdlInstanceBinding>> bound_labels_;
    std::vector<DeclarationId>* library_named_marks_ { };
    // BD2 E2 shadow (verify only): the bound labels as the 2ca63ec8 vector.
    std::vector<support::SymbolId> shadow_bound_labels_;
    // BD2 E1 R1: scope_of_source memos, built once per run.
    // Per parent region: the source spans of its component declarations.
    mutable std::unordered_map<std::uint32_t, std::unordered_set<std::uint32_t>>
        component_sources_;
    // Per scope: whether it is a component declaration's region.
    mutable std::unordered_map<std::uint32_t, bool> component_regions_;
    // The design units with an ordered beginning, by file, sorted by
    // beginning (offset, table position) with the running maximum of the
    // ends, for the smallest unit holding a position.
    struct UnitSpan {
        std::uint64_t begin { };
        std::uint64_t end { };
        std::uint64_t width { };
        std::size_t position { };
    };
    struct UnitSpans {
        std::vector<UnitSpan> spans;
        std::vector<std::uint64_t> running_end;
    };
    mutable std::optional<std::unordered_map<std::uint32_t, UnitSpans>> unit_spans_;
    std::optional<ConstructIndex> constructs_;
    // The final resolution of the last ordinary name (an instance target).
    std::optional<Resolution> target_;
    // Set while a name whose absence is no error is resolved.
    bool quiet_ { };
    // The status of the last resolution check() saw (a mode view name's
    // SEM-109 message tells an ambiguous name from one not visible).
    Visibility checked_status_ { Visibility::found };
    // (port map actual, formal port) of resolved instance formals.
    std::vector<std::pair<ExpressionId, DeclarationId>> conversion_formals_;
    /// The generic clause (in order) of the entity or component each
    /// instantiation of the analyzed units names, when it declares a formal
    /// generic subprogram (bound after typing, C4b).
    std::vector<std::pair<InstanceId, std::vector<DeclarationId>>> instance_generics_;
    CompiledDesign& design_;
    diagnostic::Engine& diagnostics_;
    Regions regions_;
    Lookup lookup_;
    support::SymbolId all_;
    support::SymbolId work_ { support::vhdl_symbol("work") };
    bool failed_ { };
    /// complete_written_forms: the direction of the last scalar range of
    /// the types each declaration defines (by declaration id), made once
    /// per pass when a subtype slice needs it.
    std::optional<std::unordered_map<std::uint32_t, bool>> scalar_directions_;
};

} // namespace

VhdlInstanceBinding vhdl_instance_binding(
    const std::string_view instance, const std::optional<std::string_view> target)
{
    VhdlInstanceBinding result;
    const auto dot = support::rfind_outside_vhdl_extended_identifier(instance, '.');
    result.label = support::vhdl_symbol(
        dot == std::string_view::npos ? instance : instance.substr(dot + 1U));
    if (dot != std::string_view::npos) {
        const auto prefix = instance.substr(0U, dot);
        const auto above = support::rfind_outside_vhdl_extended_identifier(prefix, '.');
        result.parent = support::vhdl_symbol(
            above == std::string_view::npos ? prefix : prefix.substr(above + 1U));
        result.parent_is_top = above == std::string_view::npos;
    }
    if (!target) {
        return result;
    }
    const auto colon = target->find(':');
    const auto language = colon == std::string_view::npos
        ? std::string_view { }
        : target->substr(0U, colon);
    if (language == "sv" || language == "systemc") {
        result.target = VhdlInstanceBinding::Target::foreign;
        return result;
    }
    support::VhdlTargetSpelling spelling;
    if (language != "vhdl"
        || !support::split_vhdl_target(target->substr(colon + 1U), spelling)
        || spelling.unit.empty()
        || (spelling.has_library && spelling.library.empty())
        || (spelling.has_architecture && spelling.architecture.empty())) {
        result.target = VhdlInstanceBinding::Target::malformed;
        return result;
    }
    result.target = VhdlInstanceBinding::Target::vhdl;
    if (spelling.has_library) {
        result.library = support::vhdl_symbol(spelling.library);
    }
    result.entity = support::vhdl_symbol(spelling.unit);
    if (spelling.has_architecture) {
        result.architecture = support::vhdl_symbol(spelling.architecture);
    }
    return result;
}

bool instantiate_vhdl_package_bodies(CompiledDesign& design, diagnostic::Engine& diagnostics)
{
    Analysis analysis(design, diagnostics, { }, { });
    return analysis.copy_instance_bodies();
}

bool analyze_vhdl_names(CompiledDesign& design, const std::span<const UnitId> units,
    diagnostic::Engine& diagnostics,
    const std::span<const VhdlAvailablePrimary> available,
    const std::span<const VhdlInstanceBinding> bindings,
    std::vector<DeclarationId>* const library_named_type_marks)
{
    // Gate BD2 E3: the generic-mapped packages of the new units' package
    // instantiations (4.9) are copied first, then every name is analyzed
    // over regions that hold them.
    // Design units are analyzed in order (13.5): the units before one that
    // declares a package instantiation are analyzed, then its generic-mapped
    // packages (4.9) are made, then analysis goes on.
    const auto instance_unit = [&](const UnitId unit) {
        const auto view = design.find_unit(unit);
        const auto* const record = view ? view->vhdl : nullptr;
        const auto* const items = design.vhdl_unit_items(unit);
        return record != nullptr && record->package_instance && items != nullptr
            && items->declarations.empty();
    };
    const auto declares_instances = [&](const UnitId unit) {
        if (instance_unit(unit)) {
            return true;
        }
        const auto* const items = design.vhdl_unit_items(unit);
        if (items == nullptr) {
            return false;
        }
        const auto view = design.find_unit(unit);
        const auto local_generics = local_interface_generics(
            design, view ? view->vhdl : nullptr, *items);
        return std::ranges::any_of(items->declarations, [&](const std::uint32_t position) {
            const auto& declaration = design.vhdl_hir.declarations()[position];
            return declaration.form == vhdl::DeclarationForm::package_instance
                || (view && view->vhdl != nullptr
                    && open_interface_package(*view->vhdl, declaration, local_generics));
        });
    };
    if (!std::ranges::any_of(units, declares_instances)) {
        Analysis analysis(design, diagnostics, available, bindings);
        analysis.collect_library_named_marks(library_named_type_marks);
        return analysis.run(units);
    }
    std::unordered_set<std::uint32_t> done;
    std::unordered_map<std::uint32_t, VhdlInstantiationResult> members;
    std::vector<UnitId> batch;
    const auto analyze_batch = [&]() {
        if (batch.empty()) {
            return true;
        }
        Analysis analysis(design, diagnostics, available, bindings);
        analysis.collect_library_named_marks(library_named_type_marks);
        analysis.use_instance_members(members);
        if (!analysis.run(batch)) {
            return false;
        }
        for (const auto unit : batch) {
            done.insert(unit.value());
        }
        batch.clear();
        return true;
    };
    std::unordered_set<std::uint32_t> run;
    for (const auto unit : units) {
        run.insert(unit.value());
    }
    // Units analyzed ahead of their position (a package declared in a block
    // of a later unit, analyzed before that unit's instantiations).
    std::unordered_set<std::uint32_t> ahead;
    std::vector<std::uint32_t> visiting;
    const auto process = [&](const auto& self, const UnitId unit) -> bool {
        if (instance_unit(unit)) {
            // Its own names first (13.5: analyzed in order), then the copy.
            if (!analyze_batch()) {
                return false;
            }
            batch.push_back(unit);
            if (!analyze_batch()) {
                return false;
            }
            Analysis instantiation(design, diagnostics, available, bindings);
            instantiation.collect_library_named_marks(library_named_type_marks);
            instantiation.use_instance_members(members);
            return instantiation.instantiate_unit(unit, done);
        }
        if (declares_instances(unit)) {
            if (!analyze_batch()) {
                return false;
            }
            for (;;) {
                Analysis instantiation(design, diagnostics, available, bindings);
                instantiation.collect_library_named_marks(library_named_type_marks);
                instantiation.use_instance_members(members);
                const UnitId one[] { unit };
                std::optional<UnitId> pending;
                bool more = false;
                if (instantiation.instantiate(one, done, run, pending, more)) {
                    if (more) {
                        continue;
                    }
                    break;
                }
                if (!pending || done.contains(pending->value())
                    || std::ranges::find(visiting, pending->value()) != visiting.end()) {
                    return false;
                }
                visiting.push_back(unit.value());
                const bool analyzed_ahead = self(self, *pending) && analyze_batch();
                visiting.pop_back();
                if (!analyzed_ahead) {
                    return false;
                }
                ahead.insert(pending->value());
            }
        }
        batch.push_back(unit);
        return true;
    };
    for (const auto unit : units) {
        if (ahead.contains(unit.value())) {
            continue;
        }
        if (!process(process, unit)) {
            return false;
        }
    }
    return analyze_batch();
}

} // namespace fsim::semantic
