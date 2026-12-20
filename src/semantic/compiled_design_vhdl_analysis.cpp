// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis.hpp"

#include "compiled_design_vhdl_analysis_internal.hpp"
#include "compiled_design_vhdl_instantiation.hpp"
#include "compiled_design_vhdl_typing_internal.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"
#include "fsim/semantic/vhdl_standard_catalog.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/semantic/trace_location.hpp"
#include "fsim/support/expression_marker.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <source_location>
#include <algorithm>
#include <cctype>
#include <charconv>
#include <deque>
#include <limits>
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
        // bindings in the order given, every one of them: a binding with no
        // target (a resolver only) retargets nothing, but it still names its
        // instance, and two bindings naming one instance are a duplicate
        // (FSIM-ELAB-BIND-010) whatever their targets.
        for (const auto& binding : bindings) {
            bound_labels_[binding.label.index()].push_back(binding);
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
        const auto walked = [&](const vhdl::Unit& unit) {
            return unit.id.valid() && wanted.contains(unit.id.value())
                && !regions_.primary_missing(unit.id);
        };
        // 11.2: the formals of the block headers' maps, found among the
        // blocks' own interface declarations, before the walk visits the
        // maps (an individual-association group's choices are index
        // expressions of a formal of the block, 6.5.7.1) and before typing
        // types the actuals by them.
        {
            std::vector<UnitId> units_walked;
            for (const auto& unit : design_.vhdl_hir.units()) {
                if (walked(unit)) {
                    units_walked.push_back(unit.id);
                }
            }
            resolve_block_formals(units_walked);
        }
        std::vector<UnitId> analyzed;
        const std::function<void(ExpressionId, ScopeId)> move_scope
            = [&](const ExpressionId id, const ScopeId scope) {
                  move_expression_scope(id, scope);
              };
        for (const auto& unit : design_.vhdl_hir.units()) {
            if (!walked(unit)) {
                continue;
            }
            check_homographs(unit);
            // 6.6.3: a nonobject alias of an enumeration or physical type
            // declares its implicit aliases once its name is resolved, so
            // the names after it see them (Regions::declare_type_alias).
            std::unordered_map<const vhdl::Name*, std::size_t> alias_targets;
            if (const auto* const items = design_.vhdl_unit_items(unit.id)) {
                const auto& declarations = design_.vhdl_hir.declarations();
                for (const auto position : items->declarations) {
                    const auto& declaration = declarations[position];
                    if (declaration.form == vhdl::DeclarationForm::alias
                        && declaration.alias_target) {
                        alias_targets.emplace(&*declaration.alias_target, position);
                    }
                }
            }
            std::vector<StatementId> unresolved_loops;
            visit_names(design_.vhdl_hir, unit,
                [&](const NameSite& site) {
                    // A generic-mapped package copy keeps the meaning its
                    // names have in the template (4.9; gate BD2 E3).
                    if (!regions_.instance_copy(site.scope)) {
                        resolve(site);
                        if (const auto found = alias_targets.find(site.name);
                            found != alias_targets.end()) {
                            regions_.declare_type_alias(
                                design_.vhdl_hir.declarations()[found->second]);
                        }
                    }
                },
                unresolved_loops, &move_scope);
            check_overloadable_homographs(unit);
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
        // 6.6.2: an object alias whose name denotes a whole object.
        complete_whole_object_aliases(analyzed);
        // A view interface's subtype first: an O'SUBTYPE of it reads it.
        complete_view_interfaces(analyzed);
        for (const auto unit : analyzed) {
            complete_vhdl_object_subtypes(design_, unit);
            link_protected_bodies(unit);
            link_subprogram_bodies(unit);
        }
        link_local_packages(analyzed);
        // The written forms the stored names decide (8.4, 8.5), before
        // typing reads them.
        complete_written_forms(analyzed, std::nullopt);
        // 6.6.2: a name through an alias of a part of an object denotes
        // that part, before typing reads the names.
        complete_part_alias_names(analyzed, std::nullopt);
        // Expression typing (9.3, 12.5) on the resolved names. A node of a
        // user attribute's copied value (7.2) is typed where its text is
        // written, as its names were resolved (scope_of_source).
        const vhdl_names::WrittenScope written
            = [this](const ScopeId used, const SourceSpanId text) {
                  NameSite site;
                  site.scope = used;
                  return scope_of_text(site, text);
              };
        if (!type_vhdl_expressions(design_, regions_, lookup_, analyzed, diagnostics_, &written)) {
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
            && !type_vhdl_expressions(design_, regions_, lookup_, analyzed, diagnostics_,
                &written)) {
            return false;
        }
        // 6.5.6.2: the formal generic subprograms of the instantiations, of
        // the block headers (11.2) and of the binding indications (7.3.2),
        // on the typed profiles.
        bind_instance_subprograms();
        bind_block_subprograms(analyzed);
        bind_binding_subprograms(analyzed);
        // 6.5.2: the element designators of the mode views, on the record
        // types analysis and typing decided (the views are composed after
        // analysis, compose_vhdl_mode_views).
        resolve_mode_view_designators(analyzed);
        // 6.5.7.1: the record elements the formal parts of port groups
        // select (blocks, instances, binding indications), on the record
        // types analysis decided.
        resolve_formal_subelements(analyzed);
        // 14.4.1: no signal is read by an expression of a declarative item
        // elaborated with the design hierarchy, on the typed expressions.
        check_elaboration_signal_reads(analyzed);
        // 6.5.6.1 (VHDL-2008 and earlier): no object of a port or parameter
        // interface list is named in another declaration of that list.
        check_interface_list_self_references(analyzed);
        // An error of the generic map bindings (FSIM-VHDL-INST-004/005)
        // fails the analysis as any other.
        return !failed_;
    }

    /// IEEE 1076-2019 6.6.2: an object alias denotes the object, or the
    /// element or slice of it, its name denotes. The parser cannot tell an
    /// expanded name (`p.s`, 8.3: the whole object S of package P) from a
    /// selected name of a record element (`r.f`), so it keeps a selected
    /// target as an expression, the form of an element or slice alias
    /// (Declaration::initializer). Name analysis decides: when the stored
    /// result of the target denotes the whole name (selected_parts 0), the
    /// alias denotes that whole named entity (an object, 6.6.2, or a type,
    /// subprogram, package, ..., 6.6.3) and keeps no expression; every
    /// reader then takes it by the stored result.
    void complete_whole_object_aliases(const std::vector<UnitId>& units)
    {
        auto& declarations = design_.vhdl_hir.mutable_declarations();
        for (const auto unit : units) {
            const auto* const items = design_.vhdl_unit_items(unit);
            if (items == nullptr) {
                continue;
            }
            for (const auto position : items->declarations) {
                auto& alias = declarations.at(position);
                // A name resolved to a library, library unit or served
                // package is stored as that entity, not `analyzed` (store).
                if (alias.form != vhdl::DeclarationForm::alias || !alias.initializer
                    || alias.alias_signature || !alias.alias_target
                    || (!alias.alias_target->analyzed
                        && alias.alias_target->entity == vhdl::NameEntity::none)
                    || alias.alias_target->selected_parts != 0U) {
                    continue;
                }
                const auto& target = *alias.alias_target;
                if (!target.selected && target.overloads.empty()
                    && target.entity == vhdl::NameEntity::none
                    && target.standard == support::StandardDeclaration::none) {
                    continue;
                }
                const auto* const named = design_.vhdl_hir.find_expression(*alias.initializer);
                if (named == nullptr || named->kind != vhdl::ExpressionKind::name) {
                    continue;
                }
                alias.initializer.reset();
            }
        }
    }

    /// IEEE 1076-2019 6.6.2 (1076-1993 4.3.3.1): an object alias of an
    /// element or slice of an object (`alias a is s(2 downto 1)`, `alias e
    /// is r.f`) denotes that part of the object, so a name whose prefix is
    /// such an alias (`a`, `a(1)`, `a(1 to 1)`, `e.g`, also through an alias
    /// of the alias) denotes the corresponding part of the aliased name.
    /// Every such name is rewritten once, here, into the alias's name with
    /// the name's own suffixes (8.3, 8.4, 8.5), so no later reader (typing,
    /// the hierarchy, the lowerer's target walkers) meets the alias.
    ///
    /// The alias views the part with the alias's own subtype: a name is
    /// rewritten when that view has the part's index ranges (no subtype
    /// indication, or one without an index constraint: 6.6.2, the alias has
    /// the subtype of the name). An alias whose subtype indication imposes
    /// other index ranges (`alias b : T(1 to 4) is v(5 to 8)`) keeps its
    /// view; only a whole assignment target of it is rewritten (an
    /// assignment is element by element, 10.5.2.1, 10.6.2.1). The prefix of
    /// a predefined attribute keeps the alias ('SIMPLE_NAME and 'PATH_NAME
    /// of an alias name the alias, 16.2.5; the array attributes read its
    /// view). Copied nodes take the use's scope; their names keep the
    /// stored results of the alias's names. The parts of a name of an
    /// alias declared in another unit are copied into the using unit.
    ///
    /// An output or buffer port of a block statement associated with an
    /// element or a slice of a signal denotes that part the same way
    /// (6.5.6.3, 6.5.7.1, 11.2; vhdl::block_port_denotes_actual_part, the
    /// rule elaboration declares such a port by): its names are rewritten
    /// into its actual, viewed with the port's index ranges when its
    /// subtype is index constrained.
    void complete_part_alias_names(
        const std::vector<UnitId>& units, const std::optional<ScopeId> region)
    {
        auto& hir = design_.vhdl_hir;
        std::vector<std::uint32_t> positions;
        std::vector<std::uint32_t> statement_positions;
        for (const auto unit : units) {
            const auto* const items = design_.vhdl_unit_items(unit);
            if (items != nullptr) {
                positions.insert(
                    positions.end(), items->expressions.begin(), items->expressions.end());
                statement_positions.insert(statement_positions.end(),
                    items->statements.begin(), items->statements.end());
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
        const auto attribute_call = [](const vhdl::Expression& e) {
            return e.kind == vhdl::ExpressionKind::call
                && e.marker == support::ExpressionMarker::none && !e.operands.empty()
                && !e.text.empty() && e.text.front() == '\'';
        };
        std::unordered_set<std::uint32_t> attribute_prefixes;
        for (const auto position : positions) {
            const auto& e = hir.expressions()[position];
            if (attribute_call(e)) {
                attribute_prefixes.insert(e.operands.front().value());
            }
        }
        std::unordered_set<std::uint32_t> whole_targets;
        for (const auto position : statement_positions) {
            const auto& statement = hir.statements()[position];
            if (statement.target) {
                whole_targets.insert(statement.target->value());
            }
        }
        // A port of a block that denotes the part of a signal its actual
        // names (vhdl::block_port_denotes_actual_part; IEEE 1076-2008
        // 6.5.6.3, 6.5.7.1, 11.2) is such a part alias of its actual
        // (6.6.2), viewed with the port's own index ranges when its subtype
        // is index constrained, like an alias with a subtype indication.
        struct BlockPortPart {
            ExpressionId actual;
            bool viewed { };
        };
        std::unordered_map<std::uint32_t, BlockPortPart> block_port_parts;
        // An indexed name of a multidimensional array object keeps the call
        // form (`m(i, j)`, 8.4; complete_written_forms keeps integer
        // indices so): its stored name denotes the object, never a
        // subprogram.
        const auto multidimensional_indexed_name = [&](const vhdl::Expression& e) {
            if (e.kind != vhdl::ExpressionKind::call
                || e.marker != support::ExpressionMarker::none || e.operands.size() < 2U
                || attribute_call(e) || !e.referenced_name || !e.referenced_name->analyzed
                || !e.referenced_name->selected || e.referenced_name->selected_parts != 0U
                || std::ranges::any_of(e.argument_names,
                    [](const std::string& argument) { return !argument.empty(); })) {
                return false;
            }
            const auto* const object = hir.find_declaration(*e.referenced_name->selected);
            using Form = vhdl::DeclarationForm;
            return object != nullptr && !object->callable
                && (object->form == Form::variable || object->form == Form::signal
                    || object->form == Form::constant || object->form == Form::generic_constant
                    || object->form == Form::port || object->form == Form::alias);
        };
        // The name (an alias's initializer or a block port's actual) of the
        // part a name denotes, through whole-object aliases without a
        // subtype indication; none when it denotes none or when the alias
        // or port views the part with other index ranges (unless `whole`).
        const auto part_alias = [&](const vhdl::Expression& e, const bool whole)
            -> std::optional<ExpressionId> {
            if (e.kind != vhdl::ExpressionKind::name || !e.referenced_name
                || !e.referenced_name->analyzed || !e.referenced_name->selected) {
                return std::nullopt;
            }
            const bool whole_name = whole && e.referenced_name->selected_parts == 0U;
            bool viewed { };
            auto id = *e.referenced_name->selected;
            for (int depth = 0; depth < 64; ++depth) {
                if (const auto port = block_port_parts.find(id.value());
                    port != block_port_parts.end()) {
                    return !(viewed || port->second.viewed) || whole_name
                        ? std::optional { port->second.actual }
                        : std::nullopt;
                }
                const auto* const alias = hir.find_declaration(id);
                if (alias == nullptr || alias->form != vhdl::DeclarationForm::alias
                    || alias->alias_signature || !alias->alias_target) {
                    return std::nullopt;
                }
                if (alias->subtype && index_constrained(*alias->subtype, 0U)) {
                    viewed = true;
                }
                if (alias->initializer) {
                    const auto* const root = hir.find_expression(*alias->initializer);
                    const bool static_name = root != nullptr
                        && (root->kind == vhdl::ExpressionKind::name
                            || root->kind == vhdl::ExpressionKind::index
                            || root->kind == vhdl::ExpressionKind::slice
                            || (root->kind == vhdl::ExpressionKind::call
                                && root->marker == support::ExpressionMarker::vhdl_member)
                            || multidimensional_indexed_name(*root));
                    return static_name && (!viewed || whole_name) ? alias->initializer
                                                                  : std::nullopt;
                }
                if (!alias->alias_target->analyzed || !alias->alias_target->selected
                    || alias->alias_target->selected_parts != 0U) {
                    return std::nullopt;
                }
                id = *alias->alias_target->selected;
            }
            return std::nullopt;
        };
        // The blocks' ports of `units` that denote a part, enclosing blocks
        // first: an actual that names such a port of an enclosing block, or
        // a part alias, denotes the part once rewritten, as elaboration then
        // sees it.
        {
            std::unordered_set<std::uint32_t> wanted;
            for (const auto unit : units) {
                wanted.insert(unit.value());
            }
            std::deque<const vhdl::GenerateRegion*> pending;
            for (const auto& unit : hir.units()) {
                if (unit.id.valid() && wanted.contains(unit.id.value())) {
                    for (const auto& generate : unit.generates) {
                        pending.push_back(&generate);
                    }
                }
            }
            while (!pending.empty()) {
                const auto* const block = pending.front();
                pending.pop_front();
                for (const auto& nested : block->nested) {
                    pending.push_back(&nested);
                }
                if (block->kind != vhdl::GenerateKind::block) {
                    continue;
                }
                const auto formals = block_port_formals(*block);
                for (std::size_t index { }; index < block->port_map.size(); ++index) {
                    const auto& association = block->port_map[index];
                    const auto* const formal
                        = formals[index] ? hir.find_declaration(*formals[index]) : nullptr;
                    if (formal == nullptr || !association.expression) {
                        continue;
                    }
                    const auto* actual = hir.find_expression(*association.expression);
                    for (int depth = 0; actual != nullptr
                         && actual->kind == vhdl::ExpressionKind::name && depth < 64;
                         ++depth) {
                        const auto root = part_alias(*actual, false);
                        if (!root) {
                            break;
                        }
                        actual = hir.find_expression(*root);
                    }
                    if (actual != nullptr
                        && vhdl::block_port_denotes_actual_part(
                            *formal, association.kind, actual->kind)) {
                        block_port_parts.try_emplace(formal->id.value(),
                            BlockPortPart { *association.expression,
                                formal->subtype && index_constrained(*formal->subtype, 0U) });
                    }
                }
            }
        }
        std::vector<vhdl::Expression> added;
        std::unordered_map<std::uint32_t, std::size_t> added_at;
        const auto node_of = [&](const ExpressionId id) -> std::optional<vhdl::Expression> {
            if (const auto found = added_at.find(id.value()); found != added_at.end()) {
                return added[found->second];
            }
            const auto* const found = hir.find_expression(id);
            return found != nullptr ? std::optional { *found } : std::nullopt;
        };
        const auto store = [&](vhdl::Expression node) {
            const auto id = node.id;
            added_at.emplace(id.value(), added.size());
            added.push_back(std::move(node));
            return id;
        };
        const auto fresh = [&](vhdl::Expression node, const vhdl::Expression& use) {
            node.origin = design_.semantics.add_origin(
                OriginKind::parsed, node.source, use.origin, "VHDL alias part");
            node.id = design_.semantics.add_expression_identity(use.scope, node.source, node.origin);
            node.scope = use.scope;
            return node;
        };
        // `expand(name, alias, use)`: the fields of the node the name through
        // `alias` denotes, its children new nodes of `use`'s scope;
        // `copy(id, use, depth)`: a new node of `use`'s scope with the
        // value of `id`, its names of part aliases expanded.
        std::function<std::optional<vhdl::Expression>(
            const vhdl::Expression&, ExpressionId, const vhdl::Expression&, int)>
            expand;
        std::function<ExpressionId(ExpressionId, const vhdl::Expression&, bool, int)> copy;
        // `view(node, use, whole, depth, copied)`: the node an indexed name
        // (or, as a whole assignment target, a slice) through a view
        // denotes; `copied` when the node's operands are those of another
        // node (a copy's, not yet copied): the result then keeps copies of
        // the operands it keeps, and the prefix it only reads is never
        // copied.
        std::function<std::optional<vhdl::Expression>(
            const vhdl::Expression&, const vhdl::Expression&, bool, int, bool)>
            view;
        const auto copy_children = [&](vhdl::Expression& node, const vhdl::Expression& use,
                                       const int depth) {
            const bool attribute = attribute_call(node);
            for (std::size_t index { }; index < node.operands.size(); ++index) {
                node.operands[index] = copy(node.operands[index], use,
                    attribute && index == 0U, depth + 1);
            }
            for (auto& association : node.associations) {
                for (auto& choice : association.choices) {
                    choice = copy(choice, use, false, depth + 1);
                }
                if (association.value.valid()) {
                    association.value = copy(association.value, use, false, depth + 1);
                }
            }
        };
        copy = [&](const ExpressionId id, const vhdl::Expression& use, const bool keep_alias,
                   const int depth) -> ExpressionId {
            auto node = node_of(id);
            if (!node || depth > 64) {
                return id;
            }
            if (!keep_alias) {
                if (const auto root = part_alias(*node, false)) {
                    if (auto expanded = expand(*node, *root, use, depth)) {
                        return store(fresh(std::move(*expanded), use));
                    }
                }
            }
            auto result = fresh(std::move(*node), use);
            // A name through a view is decided before its children are
            // copied: the view keeps only the copies it needs.
            if (auto viewed = view(result, use, false, depth + 1, true)) {
                viewed->id = result.id;
                viewed->origin = result.origin;
                return store(std::move(*viewed));
            }
            copy_children(result, use, depth);
            return store(std::move(result));
        };
        expand = [&](const vhdl::Expression& name, const ExpressionId part,
                     const vhdl::Expression& use, const int depth)
            -> std::optional<vhdl::Expression> {
            auto root = node_of(part);
            if (!root || depth > 64) {
                return std::nullopt;
            }
            // The parts of the name after the ones its stored result
            // denotes select record elements of the part (8.3).
            std::vector<std::string> elements;
            if (const auto parts_written = name.referenced_name->selected_parts;
                parts_written != 0U) {
                const auto parts = support::split_vhdl_selected_name(name.referenced_name->text());
                if (parts.size() <= parts_written) {
                    return std::nullopt;
                }
                for (auto written = parts.begin() + parts_written; written != parts.end(); ++written) {
                    elements.push_back(support::canonical_vhdl_spelling(*written));
                }
            }
            auto result = std::move(*root);
            if (auto viewed = view(result, use, false, depth + 1, true)) {
                result = std::move(*viewed);
            } else {
                copy_children(result, use, depth);
            }
            // A name root (`r.f`) is itself expanded when it names a part
            // alias in turn.
            if (result.kind == vhdl::ExpressionKind::name) {
                if (const auto inner = part_alias(result, false)) {
                    if (auto expanded = expand(result, *inner, use, depth + 1)) {
                        result = std::move(*expanded);
                    }
                }
            }
            for (const auto& element : elements) {
                const auto prefix = store(fresh(std::move(result), use));
                vhdl::Expression member;
                member.kind = vhdl::ExpressionKind::call;
                member.source = name.source;
                member.marker = support::ExpressionMarker::vhdl_member;
                member.marker_argument = element;
                member.operands.push_back(prefix);
                result = std::move(member);
            }
            return result;
        };
        // An alias whose subtype indication imposes its own index ranges
        // (`alias b : bit_vector(1 to 4) is x(7 downto 4)`), or a block port
        // viewing a part of its actual with its own (6.5.7.1), denotes the
        // part by position: its element at index i is the part's element at
        // the same position from the left (6.6.2: the alias has its own
        // subtype; 8.4; 10.5.2.1, 10.6.2.1: the elements correspond by
        // position). An indexed name of the view (`b(2)`) is rewritten into
        // the indexed name of the part (`x(7 downto 4)(6)`), the index
        // remapped by view_index; so is a slice of the view that is a whole
        // assignment target (an assignment is element by element), whose
        // own index range nothing reads. A slice read keeps the view's
        // index range ('LEFT of the slice, an unconstrained formal's range)
        // and is not rewritten. Through a chain of views the result is
        // rewritten again.
        struct ViewedPart {
            const vhdl::SubtypeIndication* view { };
            // The aliased name or the port's actual, else the name of the
            // object (or alias) an alias of a whole object names.
            std::optional<ExpressionId> part;
            const vhdl::Name* object { };
            // An alias's view (not a block port's).
            bool alias { };
        };
        const auto viewed_part = [&](const vhdl::Expression& e) -> std::optional<ViewedPart> {
            if (e.kind != vhdl::ExpressionKind::name || !e.referenced_name
                || !e.referenced_name->analyzed || !e.referenced_name->selected
                || e.referenced_name->selected_parts != 0U) {
                return std::nullopt;
            }
            auto id = *e.referenced_name->selected;
            for (int depth = 0; depth < 64; ++depth) {
                if (const auto port = block_port_parts.find(id.value());
                    port != block_port_parts.end()) {
                    const auto* const formal = hir.find_declaration(id);
                    if (!port->second.viewed || formal == nullptr || !formal->subtype) {
                        return std::nullopt;
                    }
                    return ViewedPart { &*formal->subtype, port->second.actual, nullptr };
                }
                const auto* const alias = hir.find_declaration(id);
                if (alias == nullptr || alias->form != vhdl::DeclarationForm::alias
                    || alias->alias_signature || !alias->alias_target) {
                    return std::nullopt;
                }
                if (alias->subtype && index_constrained(*alias->subtype, 0U)) {
                    if (alias->initializer) {
                        return ViewedPart { &*alias->subtype, alias->initializer, nullptr, true };
                    }
                    const auto& target = *alias->alias_target;
                    if (target.analyzed && target.selected && target.selected_parts == 0U) {
                        return ViewedPart { &*alias->subtype, std::nullopt, &target, true };
                    }
                    return std::nullopt;
                }
                // A part alias without a view denotes its part (part_alias).
                if (alias->initializer || !alias->alias_target->analyzed
                    || !alias->alias_target->selected
                    || alias->alias_target->selected_parts != 0U) {
                    return std::nullopt;
                }
                id = *alias->alias_target->selected;
            }
            return std::nullopt;
        };
        const auto literal_value = [&](const ExpressionId id) -> std::optional<std::int64_t> {
            const auto node = node_of(id);
            if (!node) {
                return std::nullopt;
            }
            // A negative literal: the sign "-" the parser stored (gate BD2
            // E7, Expression::operator_symbol) applied to an integer literal.
            if (node->kind == vhdl::ExpressionKind::unary
                && node->operator_symbol == support::VhdlOperator::minus
                && node->operands.size() == 1U) {
                const auto magnitude = node_of(node->operands.front());
                if (!magnitude || magnitude->kind != vhdl::ExpressionKind::integer_literal) {
                    return std::nullopt;
                }
                std::int64_t value { };
                const auto* const end = magnitude->text.data() + magnitude->text.size();
                const auto parsed = std::from_chars(magnitude->text.data(), end, value);
                return parsed.ec == std::errc { } && parsed.ptr == end ? std::optional { -value }
                                                                       : std::nullopt;
            }
            if (node->kind != vhdl::ExpressionKind::integer_literal) {
                return std::nullopt;
            }
            std::int64_t value { };
            const auto* const end = node->text.data() + node->text.size();
            const auto parsed = std::from_chars(node->text.data(), end, value);
            return parsed.ec == std::errc { } && parsed.ptr == end ? std::optional { value }
                                                                   : std::nullopt;
        };
        view = [&](const vhdl::Expression& node, const vhdl::Expression& use, const bool whole,
                   const int depth, const bool copied) -> std::optional<vhdl::Expression> {
            // `b(r'RANGE)` is a slice by the range (8.5), not an element: no
            // index to remap (the view's slice keeps the alias).
            const auto range_suffix = [&] {
                const auto suffix = node.operands.size() == 2U
                    ? node_of(node.operands[1]) : std::nullopt;
                return suffix && suffix->kind == vhdl::ExpressionKind::call
                    && (suffix->text == "'range" || suffix->text == "'reverse_range");
            };
            const bool indexed = node.kind == vhdl::ExpressionKind::index
                && node.operands.size() == 2U && !range_suffix();
            const bool sliced = whole && node.kind == vhdl::ExpressionKind::slice
                && node.operands.size() == 3U
                && node.range_direction != vhdl::WrittenRangeDirection::none;
            if ((!indexed && !sliced) || depth > 64) {
                return std::nullopt;
            }
            const auto prefix = node_of(node.operands[0]);
            // An element of a slice of the view (`b(2 to 3)(2)`, also the
            // aliased name `b(5 to 8)` of a view of a view): the slice has
            // the view's index range (8.5), so its bounds and the index are
            // remapped alike.
            const bool of_slice = indexed && prefix
                && prefix->kind == vhdl::ExpressionKind::slice && prefix->operands.size() == 3U
                && prefix->range_direction != vhdl::WrittenRangeDirection::none;
            const auto view_name_id = of_slice ? prefix->operands[0] : node.operands[0];
            const auto view_name = of_slice ? node_of(view_name_id) : prefix;
            const auto viewed = view_name ? viewed_part(*view_name) : std::nullopt;
            if (!viewed) {
                return std::nullopt;
            }
            const auto* const view_range = first_index_range(*viewed->view, 0U);
            // An enumeration index type (`array (color range <>)`): the
            // index arithmetic is on positions (audit r45 A4: a view with
            // bounds known only when elaborated read element I of the
            // object), whether or not a bound folds (audit r46 F1: a folded
            // enumeration bound sent `barr(lo to true)` down the integer
            // path).
            // Literal bounds too (audit r49: a view left to the lowering as
            // a rename read a signal's, a constant's or a shared variable's
            // elements mirrored).
            const auto* const enumeration_mark = view_range != nullptr
                ? enumeration_index_mark(*viewed->view, 0U)
                : nullptr;
            if (view_range == nullptr
                || (enumeration_mark == nullptr && !integer_indexed(*viewed->view, 0U))) {
                return std::nullopt;
            }
            // An element of a slice of an enumeration view is not remapped
            // through positions: the slice's copied bounds were left untyped
            // (audit r46 F3: FSIM-CLI-0003); such a slice is refused when it
            // is lowered (KF-1218-43, as for an integer view).
            if (enumeration_mark != nullptr && of_slice) {
                return std::nullopt;
            }
            const auto make = [&](const vhdl::ExpressionKind kind, std::string text,
                                  std::vector<ExpressionId> operands) {
                vhdl::Expression made;
                made.kind = kind;
                made.text = std::move(text);
                made.source = node.source;
                made.operands = std::move(operands);
                return store(fresh(std::move(made), use));
            };
            // An operator node of the index arithmetic (9.2): it carries the
            // operator it applies (Expression::operator_symbol, gate BD2
            // E7.0), which typing looks up; the text is its symbol.
            const auto make_operator = [&](const vhdl::ExpressionKind kind,
                                           const support::VhdlOperator op,
                                           std::vector<ExpressionId> operands) {
                vhdl::Expression made;
                made.kind = kind;
                made.text = std::string { support::vhdl_operator_text(op) };
                made.operator_symbol = op;
                made.source = node.source;
                made.operands = std::move(operands);
                return store(fresh(std::move(made), use));
            };
            // The part (`x(7 downto 4)`, `r.f`, `m(1)`), or a name of the
            // object an alias of a whole object names (`s`, or an alias).
            const auto part = [&]() -> ExpressionId {
                if (viewed->part) {
                    return copy(*viewed->part, use, false, depth + 1);
                }
                vhdl::Expression named;
                named.kind = vhdl::ExpressionKind::name;
                named.text = std::string { viewed->object->text() };
                named.source = node.source;
                named.referenced_name = *viewed->object;
                return store(fresh(std::move(named), use));
            };
            const auto is_slice = [](const vhdl::Expression& e) {
                return e.kind == vhdl::ExpressionKind::slice && e.operands.size() == 3U
                    && e.range_direction != vhdl::WrittenRangeDirection::none;
            };
            // The node the written part `id` denotes as a copy of it would
            // be (copy expands a name of a part alias with no view into its
            // part, 6.6.2), read where it is written: none for another name.
            const auto denoted = [&](ExpressionId id) -> std::optional<ExpressionId> {
                for (int follow = 0; follow < 64; ++follow) {
                    const auto at = node_of(id);
                    if (!at) {
                        return std::nullopt;
                    }
                    if (at->kind != vhdl::ExpressionKind::name || !at->referenced_name
                        || at->referenced_name->selected_parts != 0U) {
                        return id;
                    }
                    const auto root = part_alias(*at, false);
                    if (!root) {
                        return id;
                    }
                    id = *root;
                }
                return std::nullopt;
            };
            // A part that is a slice (`x(7 downto 4)`) is read where it is
            // written; a copy of it is made only where the result keeps it
            // (an element of it is the element of its prefix, 8.5, so the
            // slice itself is not kept for an indexed name).
            std::optional<ExpressionId> written_slice;
            if (viewed->part) {
                if (const auto at = denoted(*viewed->part)) {
                    if (const auto slice = node_of(*at); slice && is_slice(*slice)) {
                        written_slice = *at;
                    }
                }
            }
            std::optional<ExpressionId> object_copy;
            const auto object = [&]() {
                if (!object_copy) {
                    object_copy = part();
                }
                return *object_copy;
            };
            const auto object_node = written_slice ? node_of(*written_slice) : node_of(object());
            // The index range of the part: a slice's written range, an
            // object's (or alias's) declared index constraint, else unknown
            // (its 'LEFT and 'ASCENDING are read).
            ViewIndexRange object_range;
            if (object_node && is_slice(*object_node)) {
                object_range.left = literal_value(object_node->operands[1]);
                object_range.left_expression = object_node->operands[1];
                object_range.descending
                    = object_node->range_direction == vhdl::WrittenRangeDirection::downto;
            } else if (object_node && object_node->kind == vhdl::ExpressionKind::name
                && object_node->referenced_name && object_node->referenced_name->selected_parts == 0U) {
                const auto* const declared = analyzed_selection(*object_node->referenced_name);
                const auto* const range = declared != nullptr && declared->subtype
                    ? first_index_range(*declared->subtype, 0U)
                    : nullptr;
                if (range != nullptr) {
                    object_range = view_index_range(*range);
                }
            } else if (const auto* const element
                       = object_node ? selected_element_subtype(*object_node) : nullptr) {
                // A record element's declared index constraint (`r.f`).
                if (const auto* const range = first_index_range(*element, 0U)) {
                    object_range = view_index_range(*range);
                }
            }
            auto view_of = view_index_range(*view_range);
            // A left bound is copied into each use only when evaluating it
            // there gives the value it had when the view or the object was
            // elaborated (14.4.2.1, 14.4.2.6): literals and names of
            // objects no activation changes (a constant other than a loop
            // parameter, a generic, a formal of class constant) under
            // operators. Typing has not run yet: any other bound (a
            // variable's value, an attribute, a call) is read through the
            // view's or the object's 'LEFT, which elaboration evaluates
            // once (audit r43 P1: `alias a : string(n to ...) is v` read the
            // variable N at each element read). The view's 'LEFT is read so
            // only for the one index range a written direction gives
            // (lower_hir_vhdl_alias_view_attribute).
            const auto invariant_bound = [&](const auto& self, const ExpressionId id,
                                             const unsigned depth) -> bool {
                const auto bound = node_of(id);
                if (!bound || depth > 32U) {
                    return false;
                }
                switch (bound->kind) {
                case vhdl::ExpressionKind::integer_literal:
                case vhdl::ExpressionKind::real_literal:
                case vhdl::ExpressionKind::boolean_literal:
                case vhdl::ExpressionKind::logic_literal:
                    return true;
                case vhdl::ExpressionKind::unary:
                case vhdl::ExpressionKind::binary:
                    return !bound->operands.empty()
                        && std::ranges::all_of(bound->operands, [&](const ExpressionId operand) {
                               return self(self, operand, depth + 1U);
                           });
                case vhdl::ExpressionKind::name: {
                    if (!bound->referenced_name || !bound->referenced_name->analyzed
                        || !bound->referenced_name->selected
                        || bound->referenced_name->selected_parts != 0U
                        || bound->implicit_dereferences != 0U) {
                        return false;
                    }
                    const auto* const named
                        = hir.find_declaration(*bound->referenced_name->selected);
                    if (named == nullptr) {
                        return false;
                    }
                    switch (named->form) {
                    case vhdl::DeclarationForm::generic_constant:
                    case vhdl::DeclarationForm::enumeration_literal:
                        return true;
                    case vhdl::DeclarationForm::constant: {
                        const auto* const region = design_.find_scope(named->scope);
                        return region == nullptr || region->role != ScopeRole::loop_parameters;
                    }
                    case vhdl::DeclarationForm::port:
                        return named->object_class == vhdl::ObjectClass::constant;
                    default:
                        return false;
                    }
                }
                default:
                    return false;
                }
            };
            // The alias's own index range, or the one of the subtype its mark
            // names (6.3), whose elaboration took the bounds (14.4.2.3).
            const auto one_written_range = [&](const vhdl::SubtypeIndication& subtype) {
                const auto* indicated = &subtype;
                for (unsigned step { }; step < 64U; ++step) {
                    if (const auto ranges = std::ranges::count(indicated->constraints,
                            vhdl::RangeKind::array_index, &vhdl::RangeConstraint::kind);
                        ranges != 0) {
                        return ranges == 1 && !view_range->direction_from_bounds;
                    }
                    const auto& mark = indicated->written_type_mark;
                    const auto* const named = mark && mark->analyzed && mark->selected
                            && mark->selected_parts == 0U
                        ? hir.find_declaration(*mark->selected)
                        : nullptr;
                    if (named == nullptr || named->form != vhdl::DeclarationForm::subtype
                        || !named->subtype) {
                        return false;
                    }
                    indicated = &*named->subtype;
                }
                return false;
            };
            if (viewed->alias && !view_of.left && view_of.left_expression
                && one_written_range(*viewed->view)
                && !invariant_bound(invariant_bound, *view_of.left_expression, 0U)) {
                view_of.left_expression.reset();
            }
            // The object's declared range (not a slice's written one, whose
            // bounds a static name keeps static, 6.6.2, 8.1).
            if (viewed->alias && !object_range.left && object_range.left_expression
                && !(object_node && is_slice(*object_node))
                && !invariant_bound(invariant_bound, *object_range.left_expression, 0U)) {
                object_range.left_expression.reset();
            }
            // 'ASCENDING is no attribute of VHDL-1987 (1076-1993 14.1).
            if ((!view_of.descending || !object_range.descending)
                && edition_of(regions_, use.scope) < 1993U) {
                return std::nullopt;
            }
            // The view's direction, while the index of an element of a
            // whole array is built (vhdl_view_index_to, _downto).
            auto view_mark = support::ExpressionMarker::none;
            ViewIndexNodes nodes;
            nodes.literal = [&](const std::int64_t value) {
                const auto magnitude = make(vhdl::ExpressionKind::integer_literal,
                    std::to_string(value < 0 ? -static_cast<std::uint64_t>(value)
                                             : static_cast<std::uint64_t>(value)),
                    { });
                return value < 0
                    ? make_operator(vhdl::ExpressionKind::unary, support::VhdlOperator::minus,
                          { magnitude })
                    : magnitude;
            };
            nodes.binary = [&](const support::VhdlOperator op, const ExpressionId left,
                               const ExpressionId right) {
                return make_operator(vhdl::ExpressionKind::binary, op, { left, right });
            };
            nodes.negation = [&](const ExpressionId operand) {
                return make_operator(vhdl::ExpressionKind::unary, support::VhdlOperator::not_,
                    { operand });
            };
            nodes.conditional = [&](const ExpressionId condition, const ExpressionId when_true,
                                    const ExpressionId when_false) {
                vhdl::Expression made;
                made.kind = vhdl::ExpressionKind::conditional;
                made.text = "when";
                made.source = node.source;
                made.operands = { condition, when_true, when_false };
                made.marker = view_mark;
                return store(fresh(std::move(made), use));
            };
            nodes.copy = [&](const ExpressionId id) { return copy(id, use, false, depth + 1); };
            // The index as the result keeps it: the use's own (its node is
            // replaced), else a copy.
            nodes.own = [&](const ExpressionId id) { return copied ? nodes.copy(id) : id; };
            // 'LEFT / 'ASCENDING of the view (of the alias or port name,
            // which keeps its view, 16.2.3) and of the part.
            nodes.view_attribute = [&](const char* designator) {
                return make(vhdl::ExpressionKind::call, designator,
                    { copy(view_name_id, use, true, depth + 1) });
            };
            nodes.object_attribute = [&](const char* designator) {
                return make(vhdl::ExpressionKind::call, designator,
                    { copy(object(), use, true, depth + 1) });
            };
            nodes.literal_value = literal_value;
            if (enumeration_mark != nullptr) {
                const auto type_mark = [&] {
                    vhdl::Expression named;
                    named.kind = vhdl::ExpressionKind::name;
                    named.text = std::string { enumeration_mark->text() };
                    named.source = node.source;
                    named.referenced_name = *enumeration_mark;
                    return store(fresh(std::move(named), use));
                };
                nodes.position = [&, type_mark](const ExpressionId operand) {
                    return make(vhdl::ExpressionKind::call, "'pos", { type_mark(), operand });
                };
                nodes.value = [&, type_mark](const ExpressionId operand) {
                    return make(vhdl::ExpressionKind::call, "'val", { type_mark(), operand });
                };
                // Bounds are read as written or through 'LEFT, never as
                // folded numbers.
                view_of.left.reset();
                object_range.left.reset();
            }
            // A slice of the view keeps its elements' order: its direction
            // in the part is the written one when the view and the part
            // have the same direction, else the other.
            const auto remap_slice = [&](vhdl::Expression& slice) {
                if (!view_of.descending || !object_range.descending) {
                    return false;
                }
                const auto left = view_index(slice.operands[1], view_of, object_range, nodes);
                const auto right = view_index(slice.operands[2], view_of, object_range, nodes);
                if (!left || !right) {
                    return false;
                }
                slice.operands[0] = object();
                slice.operands[1] = *left;
                slice.operands[2] = *right;
                if (*view_of.descending != *object_range.descending) {
                    const bool downto
                        = slice.range_direction != vhdl::WrittenRangeDirection::downto;
                    slice.range_direction = downto ? vhdl::WrittenRangeDirection::downto
                                                   : vhdl::WrittenRangeDirection::to;
                    slice.text = downto ? "downto" : "to";
                }
                return true;
            };
            auto result = node;
            if (indexed) {
                // An element: a slice has its prefix's index values (8.5),
                // so the element of the part (or of a slice of the view,
                // `b(2 to 3)(2)`) at the remapped index is that element of
                // the object the slices are of. A written slice part is
                // stripped where it is written (through the names of part
                // aliases a copy expands), its prefix alone copied.
                std::optional<ExpressionId> element_source;
                if (written_slice) {
                    auto id = *written_slice;
                    for (int strip = 0; strip < 64; ++strip) {
                        const auto at = denoted(id);
                        const auto slice = at ? node_of(*at) : std::nullopt;
                        if (!slice || !is_slice(*slice)) {
                            break;
                        }
                        id = slice->operands[0];
                    }
                    element_source = id;
                }
                auto element_of
                    = element_source ? copy(*element_source, use, false, depth + 1) : object();
                const auto whole_part = element_of;
                for (int strip = 0; strip < 64; ++strip) {
                    const auto slice = node_of(element_of);
                    if (!slice || slice->kind != vhdl::ExpressionKind::slice
                        || slice->operands.size() != 3U
                        || slice->range_direction == vhdl::WrittenRangeDirection::none) {
                        break;
                    }
                    element_of = slice->operands[0];
                }
                // The part is the whole array the element is read from (no
                // slice of it stripped): an element's position in the view
                // is its position in that array.
                if (!written_slice && element_of == whole_part && view_of.descending) {
                    view_mark = *view_of.descending
                        ? support::ExpressionMarker::vhdl_view_index_downto
                        : support::ExpressionMarker::vhdl_view_index_to;
                }
                const auto index = view_index(node.operands[1], view_of, object_range, nodes);
                view_mark = support::ExpressionMarker::none;
                if (!index) {
                    return std::nullopt;
                }
                result.operands[0] = element_of;
                result.operands[1] = *index;
            } else if (!remap_slice(result)) {
                return std::nullopt;
            }
            // A view of a view (`alias c : T(0 to 3) is b;`).
            if (auto again = view(result, use, whole, depth + 1, false)) {
                result = std::move(*again);
            }
            return result;
        };
        // An indexed name or slice whose prefix selects record elements of
        // the object an alias of a whole object denotes (`ra.f(2)` of
        // `alias ra is r`; 6.6.2: the alias denotes the object, 8.3, 8.4)
        // indexes those elements of the object: its prefix becomes the
        // element selections of the object's name, as a part alias's
        // become those of its part (expand).
        const auto whole_alias_elements = [&](const vhdl::Expression& name,
                                              const vhdl::Expression& use)
            -> std::optional<ExpressionId> {
            if (name.kind != vhdl::ExpressionKind::name || !name.referenced_name
                || !name.referenced_name->analyzed || !name.referenced_name->selected
                || name.referenced_name->selected_parts == 0U) {
                return std::nullopt;
            }
            const vhdl::Name* object { };
            auto id = *name.referenced_name->selected;
            for (int depth = 0; depth < 64; ++depth) {
                const auto* const alias = hir.find_declaration(id);
                if (alias == nullptr) {
                    return std::nullopt;
                }
                if (alias->form != vhdl::DeclarationForm::alias) {
                    break;
                }
                if (alias->alias_signature || !alias->alias_target || alias->subtype
                    || alias->initializer || !alias->alias_target->analyzed
                    || !alias->alias_target->selected
                    || alias->alias_target->selected_parts != 0U) {
                    return std::nullopt;
                }
                object = &*alias->alias_target;
                id = *alias->alias_target->selected;
            }
            if (object == nullptr) {
                return std::nullopt;
            }
            const auto parts = support::split_vhdl_selected_name(name.referenced_name->text());
            const auto parts_written = name.referenced_name->selected_parts;
            if (parts.size() <= parts_written) {
                return std::nullopt;
            }
            vhdl::Expression named;
            named.kind = vhdl::ExpressionKind::name;
            named.text = std::string { object->text() };
            named.source = name.source;
            named.referenced_name = *object;
            auto result = store(fresh(std::move(named), use));
            for (auto part = parts.begin() + parts_written; part != parts.end(); ++part) {
                vhdl::Expression member;
                member.kind = vhdl::ExpressionKind::call;
                member.source = name.source;
                member.marker = support::ExpressionMarker::vhdl_member;
                member.marker_argument = support::canonical_vhdl_spelling(*part);
                member.operands.push_back(result);
                result = store(fresh(std::move(member), use));
            }
            return result;
        };
        bool changed { };
        for (const auto position : positions) {
            const auto use = hir.expressions()[position];
            if (attribute_prefixes.contains(use.id.value())) {
                continue;
            }
            if ((use.kind == vhdl::ExpressionKind::index
                    || use.kind == vhdl::ExpressionKind::slice)
                && !use.operands.empty()) {
                const auto prefix = node_of(use.operands[0]);
                if (const auto elements = prefix ? whole_alias_elements(*prefix, use)
                                                 : std::nullopt) {
                    auto rewritten = use;
                    rewritten.operands[0] = *elements;
                    hir.mutable_expressions()[position] = std::move(rewritten);
                    changed = true;
                    continue;
                }
            }
            if (auto viewed
                = view(use, use, whole_targets.contains(use.id.value()), 0, false)) {
                // The use keeps its identity, scope, source and origin.
                viewed->id = use.id;
                viewed->scope = use.scope;
                viewed->source = use.source;
                viewed->origin = use.origin;
                hir.mutable_expressions()[position] = std::move(*viewed);
                changed = true;
                continue;
            }
            const auto part = part_alias(use, whole_targets.contains(use.id.value()));
            if (!part) {
                continue;
            }
            auto expanded = expand(use, *part, use, 0);
            if (!expanded) {
                continue;
            }
            // The use keeps its identity, scope, source and origin.
            expanded->id = use.id;
            expanded->scope = use.scope;
            expanded->source = use.source;
            expanded->origin = use.origin;
            hir.mutable_expressions()[position] = std::move(*expanded);
            changed = true;
        }
        if (!added.empty()) {
            for (auto& node : added) {
                hir.mutable_expressions().push_back(std::move(node));
            }
        }
        if (changed || !added.empty()) {
            hir.note_structure_changed();
            scalar_directions_.reset();
        }
    }

    /// IEEE 1076-2019 14.4.1 (1076-2008 14.4.1, 1076-1993 12.3): the value
    /// of an object a primary of an expression evaluated by the elaboration
    /// of a declarative item denotes is defined when the primary is read,
    /// and a signal (a port of signal class, or an alias of either) has no
    /// value until the hierarchy is elaborated (14.7.5.2; NOTE 1: a signal
    /// cannot be referenced in expressions of the declarative items of an
    /// entity, architecture, block, generate or process statement or
    /// package, nor passed to a function called there). The declarative
    /// items of a subprogram or protected type body are elaborated when it
    /// is called or an object of it is created, which this rule leaves
    /// alone. The prefix of a predefined attribute whose value depends only
    /// on the prefix's subtype or name (16.2: 'LEFT, 'LENGTH, 'RANGE,
    /// 'SUBTYPE, 'PATH_NAME, ...; by the attribute typing stored, never its
    /// spelling) is no read; a signal attribute ('EVENT, 'LAST_VALUE,
    /// 'DELAYED, ...) or an object attribute of the value ('IMAGE, 'POS of
    /// an object) is. From VHDL-2000 on (1076-2000 12.3, 1076-2008 and
    /// 1076-2019 14.4.1) it is also an error if a primary that denotes a
    /// shared variable, or a method of the protected type of a shared
    /// variable (`sv.get`, whose name's stored object is the variable), is
    /// evaluated during the elaboration of a declarative item; VHDL-1993
    /// (12.3) has no such rule. Reports FSIM-VHDL-ELAB-001.
    /// A shared variable of no protected type declared in a unit compiled
    /// with the legacy-unprotected-shared-variable compatibility option
    /// (the option's token in the unit's comma-separated profile).
    [[nodiscard]] bool legacy_unprotected_shared(const vhdl::Declaration& declaration) const
    {
        if (!declaration.subtype) {
            return false;
        }
        const auto* const type = base_definition(declaration.subtype->type_mark.target);
        if (type == nullptr || type->form == vhdl::TypeForm::protected_type) {
            return false;
        }
        const auto* const unit = regions_.unit_of(declaration.scope);
        if (unit == nullptr) {
            return false;
        }
        constexpr std::string_view option { "legacy-unprotected-shared-variable" };
        std::string_view profile { unit->compatibility_profile };
        while (!profile.empty()) {
            const auto comma = profile.find(',');
            if (profile.substr(0U, comma) == option) {
                return true;
            }
            if (comma == std::string_view::npos) {
                break;
            }
            profile.remove_prefix(comma + 1U);
        }
        return false;
    }

    /// IEEE 1076-2008 6.5.6.1 (1076-1993 4.3.2.1): a name that denotes an
    /// interface object of a port or parameter interface list shall not
    /// appear in any interface declaration of that list except to declare
    /// it (`procedure X (Y1, Y2: INTEGER; Y3: INTEGER range Y1 to Y2)` and
    /// `port (P1: STRING; P2: STRING(P1'RANGE))` are illegal). VHDL-2019
    /// (6.5.6.1) permits it. A generic list keeps its own rule (its names
    /// may appear). Reports FSIM-VHDL-NAME-012.
    void check_interface_list_self_references(const std::vector<UnitId>& units)
    {
        // One report per written name: `a'RANGE` gives a range whose two
        // bound expressions both name `a` at the same place (R59-9).
        std::unordered_set<std::uint64_t> reported;
        const auto check_list = [&](const std::vector<DeclarationId>& list) {
            if (list.size() < 2U) {
                return;
            }
            std::unordered_set<std::uint32_t> members;
            for (const auto id : list) {
                members.insert(id.value());
            }
            for (const auto id : list) {
                const auto view = design_.find_declaration(id);
                if (!view || view->vhdl == nullptr) {
                    continue;
                }
                const auto& declaration = *view->vhdl;
                if (edition_of(regions_, declaration.scope) >= 2019U) {
                    return;
                }
                const auto visit = [&](const auto& self, const ExpressionId expression,
                                       const std::size_t depth) -> void {
                    const auto node = design_.find_expression(expression);
                    if (!node || node->vhdl == nullptr || depth > 256U) {
                        return;
                    }
                    const auto& e = *node->vhdl;
                    if (e.referenced_name && e.referenced_name->selected) {
                        const auto named = *e.referenced_name->selected;
                        const auto key = e.source.valid()
                            ? (std::uint64_t { named.value() } << 32U) | e.source.value()
                            : (std::uint64_t { 1U } << 63U) | e.id.value();
                        if (named != id && members.contains(named.value())
                            && reported.insert(key).second) {
                            const auto denoted = design_.find_declaration(named);
                            const auto name = denoted && denoted->vhdl != nullptr
                                ? denoted->vhdl->name
                                : e.text;
                            error("FSIM-VHDL-NAME-012",
                                "VHDL interface object '" + name
                                    + "' is named in the declaration of '" + declaration.name
                                    + "' of the same interface list; before VHDL-2019 a port "
                                      "or parameter interface list may not name its own "
                                      "objects (IEEE 1076-2008 6.5.6.1)",
                                e.source);
                        }
                    }
                    for (const auto operand : e.operands) {
                        self(self, operand, depth + 1U);
                    }
                    for (const auto& association : e.associations) {
                        self(self, association.value, depth + 1U);
                        for (const auto choice : association.choices) {
                            self(self, choice, depth + 1U);
                        }
                    }
                };
                const auto check = [&](const std::optional<ExpressionId>& expression) {
                    if (expression) {
                        visit(visit, *expression, 0U);
                    }
                };
                if (declaration.subtype) {
                    const auto& indication = *declaration.subtype;
                    check(indication.predefined_attribute_dimension);
                    for (const auto& range : indication.constraints) {
                        check(range.left_expression);
                        check(range.right_expression);
                    }
                    for (const auto& element : indication.element_constraints) {
                        for (const auto& range : element.constraints) {
                            check(range.left_expression);
                            check(range.right_expression);
                        }
                    }
                }
                check(declaration.initializer);
            }
        };
        const auto& table = design_.vhdl_hir;
        for (const auto unit_id : units) {
            const auto unit = design_.find_unit(unit_id);
            if (!unit || unit->vhdl == nullptr
                || unit->vhdl->standard_package_form != support::VhdlStandardPackageForm::none
                || !unit->vhdl->standard_package_revision.empty()) {
                continue;
            }
            const auto* const items = design_.vhdl_unit_items(unit_id);
            if (items == nullptr) {
                continue;
            }
            // The ports of one interface list share its region.
            std::map<std::uint32_t, std::vector<DeclarationId>> port_lists;
            for (const auto position : items->declarations) {
                const auto& declaration = table.declarations()[position];
                if (declaration.instance_origin || regions_.instance_copy(declaration.scope)) {
                    continue;
                }
                if (declaration.callable) {
                    check_list(declaration.callable->formals);
                } else if (declaration.form == vhdl::DeclarationForm::port) {
                    port_lists[declaration.scope.value()].push_back(declaration.id);
                }
            }
            for (const auto& [scope, list] : port_lists) {
                check_list(list);
            }
        }
    }

    void check_elaboration_signal_reads(const std::vector<UnitId>& units)
    {
        std::unordered_set<std::uint32_t> reported;
        enum class ElaborationRead : std::uint8_t { none, signal, shared_variable };
        const auto read_object = [&](const DeclarationId id) {
            auto current = id;
            for (int depth = 0; depth < 64; ++depth) {
                const auto view = design_.find_declaration(current);
                if (!view || view->vhdl == nullptr) {
                    return ElaborationRead::none;
                }
                const auto& declaration = *view->vhdl;
                using Form = vhdl::DeclarationForm;
                if (declaration.form == Form::signal) {
                    return ElaborationRead::signal;
                }
                if (declaration.form == Form::port) {
                    return declaration.object_class == vhdl::ObjectClass::signal
                        ? ElaborationRead::signal
                        : ElaborationRead::none;
                }
                if (declaration.form == Form::variable && declaration.shared) {
                    // A legacy unprotected shared variable of a unit that
                    // selected legacy-unprotected-shared-variable keeps the
                    // VHDL-1993 rules (12.3 has no shared-variable read
                    // rule): elaboration reads its initial value (owner
                    // 12-04). A protected one is read only by its methods.
                    return legacy_unprotected_shared(declaration)
                        ? ElaborationRead::none
                        : ElaborationRead::shared_variable;
                }
                // An object alias denotes its aliased object (6.6.2).
                if (declaration.form != Form::alias || !declaration.alias_target
                    || !declaration.alias_target->selected
                    || declaration.alias_signature) {
                    return ElaborationRead::none;
                }
                current = *declaration.alias_target->selected;
            }
            return ElaborationRead::none;
        };
        // Attributes whose value is a function of the prefix's subtype or of
        // its name, never of an object's value (16.2.2, 16.2.3, 16.2.5).
        const auto reads_no_value = [](const vhdl::PredefinedAttribute attribute) {
            using A = vhdl::PredefinedAttribute;
            switch (attribute) {
            case A::left: case A::right: case A::high: case A::low:
            case A::range: case A::reverse_range: case A::length:
            case A::ascending: case A::index: case A::designated_subtype:
            case A::element: case A::base: case A::subtype:
            case A::simple_name: case A::instance_name: case A::path_name:
                return true;
            default:
                return false;
            }
        };
        const auto report = [&](const vhdl::Expression& at, const DeclarationId object,
                                const ElaborationRead read) {
            if (!reported.insert(at.id.value()).second) {
                return;
            }
            const auto view = design_.find_declaration(object);
            const auto name = view && view->vhdl != nullptr ? view->vhdl->name : at.text;
            if (read == ElaborationRead::shared_variable) {
                error("FSIM-VHDL-ELAB-001",
                    "VHDL shared variable '" + name
                        + "' is read by an expression of a declarative item, which is "
                          "evaluated during elaboration (IEEE 1076-2019 14.4.1)",
                    at.source);
                return;
            }
            error("FSIM-VHDL-ELAB-001",
                "VHDL signal '" + name
                    + "' is read by an expression of a declarative item, which is "
                      "evaluated during elaboration, before any signal has a value "
                      "(IEEE 1076-2019 14.4.1)",
                at.source);
        };
        // The formals of the subprogram whose interface list is checked: a
        // formal may name an earlier one of its list (6.5.6.1), whose value
        // is the call's.
        std::unordered_set<std::uint32_t> own_formals;
        // `read`: the node's value is used (false for the prefix of an
        // attribute of reads_no_value, and the prefixes within it).
        const auto visit = [&](const auto& self, const ExpressionId id, const bool read,
                               const std::size_t depth) -> void {
            const auto view = design_.find_expression(id);
            if (!view || view->vhdl == nullptr || depth > 256U) {
                return;
            }
            const auto& e = *view->vhdl;
            // A user attribute's value replaces the attribute name (7.2): its
            // expression is the specification's, checked there.
            if (e.user_attribute_value) {
                return;
            }
            const auto operands = [&](const std::size_t from, const bool value) {
                for (std::size_t index = from; index < e.operands.size(); ++index) {
                    self(self, e.operands[index], value, depth + 1U);
                }
            };
            using Kind = vhdl::ExpressionKind;
            using Marker = support::ExpressionMarker;
            if (vhdl::attribute_name_node(e)) {
                if (!e.predefined_attribute) {
                    // Untyped: nothing is decided from it.
                    return;
                }
                const bool prefix_read = read && !reads_no_value(*e.predefined_attribute);
                if (!e.operands.empty()) {
                    self(self, e.operands.front(), prefix_read, depth + 1U);
                }
                operands(1U, true);
                return;
            }
            // The object a name, an indexed name kept as a call of the
            // object's name, or a selected name denotes (8.1, 8.3, 8.4).
            if ((e.kind == Kind::name || (e.kind == Kind::call && e.marker == Marker::none))
                && e.referenced_name && e.referenced_name->selected && read
                && !own_formals.contains(e.referenced_name->selected->value())) {
                const auto object = read_object(*e.referenced_name->selected);
                if (object == ElaborationRead::signal
                    || (object == ElaborationRead::shared_variable
                        && edition_of(regions_, e.scope) >= 2000U)) {
                    report(e, *e.referenced_name->selected, object);
                    return;
                }
            }
            // An indexed name, slice name, selected element or dereference
            // reads its prefix when the whole is read (8.1).
            if (e.kind == Kind::index || e.kind == Kind::slice
                || (e.kind == Kind::call
                    && (e.marker == Marker::vhdl_member
                        || e.marker == Marker::vhdl_dereference))) {
                if (!e.operands.empty()) {
                    self(self, e.operands.front(), read, depth + 1U);
                }
                operands(1U, true);
                return;
            }
            operands(0U, true);
            for (const auto& association : e.associations) {
                self(self, association.value, true, depth + 1U);
                for (const auto choice : association.choices) {
                    self(self, choice, true, depth + 1U);
                }
            }
        };
        const auto check = [&](const std::optional<ExpressionId>& id) {
            if (id) {
                visit(visit, *id, true, 0U);
            }
        };
        const auto check_range = [&](const vhdl::RangeConstraint& range) {
            check(range.left_expression);
            check(range.right_expression);
        };
        const auto check_indication = [&](const vhdl::SubtypeIndication& indication) {
            check(indication.predefined_attribute_dimension);
            for (const auto& range : indication.constraints) {
                check_range(range);
            }
            for (const auto& element : indication.element_constraints) {
                for (const auto& range : element.constraints) {
                    check_range(range);
                }
            }
        };
        // Whether `declaration` is elaborated with the design hierarchy: in
        // the declarative part of a unit, block, generate or process, not
        // in a subprogram's (its formals' region included: they are checked
        // with the subprogram's declaration) nor in a
        // protected type body's (5.6.3) nor a component declaration's (a
        // template, 2019 14.4.2.9), and no generic-mapped copy (4.9: its
        // template is checked).
        const auto elaborated_with_hierarchy = [&](const vhdl::Declaration& declaration) {
            if (declaration.instance_origin
                || regions_.instance_copy(declaration.scope)
                || design_.enclosing_callable(declaration.scope)) {
                return false;
            }
            const auto owner = design_.declaration_owner(declaration.id);
            const auto owner_view = owner ? design_.find_declaration(*owner)
                                          : std::optional<CompiledDeclarationView> { };
            return !(owner_view && owner_view->vhdl != nullptr
                && (owner_view->vhdl->form == vhdl::DeclarationForm::type
                    || owner_view->vhdl->form == vhdl::DeclarationForm::component
                    || owner_view->vhdl->callable));
        };
        const auto& table = design_.vhdl_hir;
        for (const auto unit_id : units) {
            const auto unit = design_.find_unit(unit_id);
            if (!unit || unit->vhdl == nullptr
                || unit->vhdl->standard_package_form != support::VhdlStandardPackageForm::none
                || !unit->vhdl->standard_package_revision.empty()) {
                continue;
            }
            const auto* const items = design_.vhdl_unit_items(unit_id);
            if (items == nullptr) {
                continue;
            }
            for (const auto position : items->declarations) {
                const auto& declaration = table.declarations()[position];
                if (!elaborated_with_hierarchy(declaration)) {
                    continue;
                }
                using Form = vhdl::DeclarationForm;
                switch (declaration.form) {
                case Form::constant:
                case Form::signal:
                case Form::variable:
                case Form::file:
                case Form::generic_constant:
                case Form::port:
                case Form::subtype:
                case Form::alias:
                    if (declaration.subtype) {
                        check_indication(*declaration.subtype);
                    }
                    // An alias's initializer is the aliased name, not a
                    // value read (6.6.2).
                    if (declaration.form != Form::alias && declaration.form != Form::subtype) {
                        check(declaration.initializer);
                    }
                    check(declaration.file_open_kind);
                    break;
                case Form::attribute_specification:
                    if (declaration.attribute) {
                        check(declaration.attribute->value);
                    }
                    break;
                case Form::function:
                case Form::procedure:
                    // Elaborating a subprogram declaration elaborates the
                    // subtype indication of each formal (14.4.2.1); a
                    // default expression is evaluated by a call (4.2.2.2).
                    if (declaration.callable) {
                        own_formals.clear();
                        for (const auto formal : declaration.callable->formals) {
                            own_formals.insert(formal.value());
                        }
                        for (const auto formal : declaration.callable->formals) {
                            const auto view = design_.find_declaration(formal);
                            if (view && view->vhdl != nullptr && view->vhdl->subtype) {
                                check_indication(*view->vhdl->subtype);
                            }
                        }
                        own_formals.clear();
                    }
                    break;
                default:
                    break;
                }
            }
            for (const auto position : items->types) {
                const auto& type = table.types()[position];
                const auto declaration = design_.find_declaration(type.declaration);
                if (!declaration || declaration->vhdl == nullptr
                    || !elaborated_with_hierarchy(*declaration->vhdl)) {
                    continue;
                }
                check_indication(type.base);
                if (type.scalar_range) {
                    check_range(*type.scalar_range);
                }
                for (const auto& dimension : type.array_dimensions) {
                    if (dimension.constraint) {
                        check_range(*dimension.constraint);
                    }
                }
                if (type.element_subtype) {
                    check_indication(*type.element_subtype);
                }
                for (const auto& element : type.record_elements) {
                    check_indication(element.subtype);
                }
            }
        }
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
        complete_whole_object_aliases(one);
        complete_written_forms(one, region);
        complete_part_alias_names(one, region);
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
        // Indexed names (8.4). The type of an alias of a part of an object
        // (`alias rr is recs(1)`, aliased_type) is read from its name in its
        // indexed form, so a round completes the names whose prefix is
        // such an alias of a name the round before completed.
        for (int round = 0; round < 8; ++round) {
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
            if (prefixes.empty()) {
                break;
            }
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

    /// The type of the object, or part of an object, the object alias
    /// `alias` denotes (6.6.2: an alias without a subtype indication has the
    /// subtype of its name), by the stored results of name analysis: through
    /// aliases of whole objects to the object's subtype, or the type of the
    /// aliased name of a part (named_type). Nullptr when they decide none.
    [[nodiscard]] const vhdl::TypeDefinition* aliased_type(
        const vhdl::Declaration& alias, const unsigned depth) const
    {
        const auto* current = &alias;
        for (unsigned hop = depth; hop < 64U; ++hop) {
            if (current->subtype) {
                return base_definition(current->subtype->type_mark.target);
            }
            if (current->form != vhdl::DeclarationForm::alias || current->alias_signature
                || !current->alias_target) {
                return nullptr;
            }
            if (current->initializer) {
                return named_type(*current->initializer, hop + 1U);
            }
            const auto& target = *current->alias_target;
            if (!target.analyzed || !target.selected || target.selected_parts != 0U) {
                return nullptr;
            }
            current = design_.vhdl_hir.find_declaration(*target.selected);
            if (current == nullptr) {
                return nullptr;
            }
        }
        return nullptr;
    }

    /// The type of the static name `id` (the name of an object alias, 6.6.2):
    /// an object, also with record element suffixes (8.3), an element of an
    /// array object (8.4, also still in its call form), a slice (8.5) or a
    /// record element selected from such a name. Nullptr when the stored
    /// results decide none.
    [[nodiscard]] const vhdl::TypeDefinition* named_type(
        const ExpressionId id, const unsigned depth) const
    {
        const auto* const node = design_.vhdl_hir.find_expression(id);
        if (node == nullptr || depth > 64U) {
            return nullptr;
        }
        const auto element_of_array = [&](const vhdl::TypeDefinition* array)
            -> const vhdl::TypeDefinition* {
            return array != nullptr && array->form == vhdl::TypeForm::array
                    && array->element_subtype
                ? base_definition(array->element_subtype->type_mark.target)
                : nullptr;
        };
        const auto object_type = [&](const vhdl::Name& name) -> const vhdl::TypeDefinition* {
            const auto* const declaration = analyzed_selection(name);
            if (declaration == nullptr || declaration->callable) {
                return nullptr;
            }
            const auto* type = declaration->subtype
                ? base_definition(declaration->subtype->type_mark.target)
                : aliased_type(*declaration, depth + 1U);
            if (name.selected_parts == 0U) {
                return type;
            }
            const auto parts = selected_parts(name);
            for (std::size_t index = name.selected_parts; index < parts.size(); ++index) {
                type = record_element_type(type, parts[index]);
            }
            return type;
        };
        switch (node->kind) {
        case vhdl::ExpressionKind::name:
            return node->referenced_name ? object_type(*node->referenced_name) : nullptr;
        case vhdl::ExpressionKind::index:
            return node->operands.empty() ? nullptr
                                          : element_of_array(named_type(node->operands[0], depth + 1U));
        case vhdl::ExpressionKind::slice:
            return node->operands.empty() ? nullptr : named_type(node->operands[0], depth + 1U);
        case vhdl::ExpressionKind::call:
            if (node->marker == support::ExpressionMarker::vhdl_member && !node->operands.empty()) {
                return record_element_type(named_type(node->operands[0], depth + 1U),
                    support::vhdl_symbol(node->marker_argument));
            }
            // An indexed name complete_written_forms has not yet given its
            // index form: an element of the array object it names.
            if (node->marker == support::ExpressionMarker::none && node->referenced_name
                && !node->operands.empty()) {
                return element_of_array(object_type(*node->referenced_name));
            }
            return nullptr;
        default:
            return nullptr;
        }
    }

    /// The type of the element `element` (its simple name's symbol, 8.3) of
    /// the record type `record`, by a table of the type's elements built
    /// once per record type; nullptr when `record` is no record type or has
    /// no such element.
    [[nodiscard]] const vhdl::TypeDefinition* record_element_type(
        const vhdl::TypeDefinition* record, const support::SymbolId element) const
    {
        const auto* const subtype = record_element_subtype(record, element);
        return subtype != nullptr ? base_definition(subtype->type_mark.target) : nullptr;
    }

    /// The declared subtype of the record element a selected name or an
    /// element selection names (`r.f`, 8.3), or nullptr.
    [[nodiscard]] const vhdl::SubtypeIndication* selected_element_subtype(
        const vhdl::Expression& node) const
    {
        if (node.kind == vhdl::ExpressionKind::name && node.referenced_name
            && node.referenced_name->selected_parts != 0U) {
            const auto& name = *node.referenced_name;
            const auto* const declaration = analyzed_selection(name);
            if (declaration == nullptr || declaration->callable) {
                return nullptr;
            }
            const auto* type = declaration->subtype
                ? base_definition(declaration->subtype->type_mark.target)
                : aliased_type(*declaration, 0U);
            const vhdl::SubtypeIndication* subtype { };
            const auto parts = selected_parts(name);
            for (std::size_t index = name.selected_parts; index < parts.size(); ++index) {
                subtype = record_element_subtype(type, parts[index]);
                type = subtype != nullptr ? base_definition(subtype->type_mark.target) : nullptr;
            }
            return subtype;
        }
        if (node.kind == vhdl::ExpressionKind::call
            && node.marker == support::ExpressionMarker::vhdl_member && !node.operands.empty()) {
            return record_element_subtype(named_type(node.operands[0], 0U),
                support::vhdl_symbol(node.marker_argument));
        }
        return nullptr;
    }

    /// The declared subtype of the element `element` of the record type
    /// `record`, by a table of the type's elements built once per record
    /// type; nullptr when `record` is no record type or has no such element.
    [[nodiscard]] const vhdl::SubtypeIndication* record_element_subtype(
        const vhdl::TypeDefinition* record, const support::SymbolId element) const
    {
        if (record == nullptr || record->form != vhdl::TypeForm::record) {
            return nullptr;
        }
        auto [entry, inserted] = record_element_positions_.try_emplace(record->id.value());
        if (inserted) {
            entry->second.reserve(record->record_elements.size());
            for (std::uint32_t index { }; index < record->record_elements.size(); ++index) {
                // By the element's lexical identity (15.4.3).
                entry->second.emplace(record->record_elements[index].symbol.index(), index);
            }
        }
        const auto found = entry->second.find(element.index());
        return found != entry->second.end() ? &record->record_elements[found->second].subtype
                                            : nullptr;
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
        // subelement of an object (`alias a is s.f`) and an alias of such an
        // alias (`alias c is v; alias e is c;`: e denotes v).
        const auto untyped_object_alias = [&] {
            if (declaration->form != vhdl::DeclarationForm::alias || declaration->subtype
                || !declaration->alias_target || declaration->alias_signature
                || expression.operands.size() != 1U) {
                return false;
            }
            const auto* alias = declaration;
            constexpr std::size_t max_alias_hops = 64U;
            for (std::size_t hop { }; hop < max_alias_hops; ++hop) {
                if (!alias->alias_target->selected) {
                    return alias->initializer.has_value();
                }
                const auto* const aliased
                    = design_.vhdl_hir.find_declaration(*alias->alias_target->selected);
                if (aliased == nullptr || aliased == alias || aliased->callable) {
                    return false;
                }
                if (aliased->subtype) {
                    return indexed_object(aliased->form);
                }
                if (aliased->form != vhdl::DeclarationForm::alias
                    || !aliased->alias_target || aliased->alias_signature) {
                    return false;
                }
                alias = aliased;
            }
            return false;
        };
        if ((!declaration->subtype && !untyped_object_alias())
            || !indexed_object(declaration->form)) {
            return nullptr;
        }
        // An object alias without a subtype indication has the subtype of
        // its name (6.6.2): `ra.f(2)` of `alias ra is r` and `rr.f(3)` of
        // `alias rr is recs(1)` index an element of the record object or
        // part the alias denotes (8.3, 8.4).
        const auto* const type = declaration->subtype
            ? base_definition(declaration->subtype->type_mark.target)
            : aliased_type(*declaration, 0U);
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
            if (member == nullptr || declaration_symbol(*member) != parts.back()) {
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
                            && declaration_symbol(*declared)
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
                // The instance holds the members of its copy as a package
                // declaration holds its own (4.9: the generic-mapped
                // package; 4.7), so a reader finds a member's owner.
                append_copy_members(instance.position, copy->scope, copy->declarations);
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
        std::vector<DeclarationId>* made = nullptr, ScopeId* body_region = nullptr)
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
        if (body_region != nullptr) {
            *body_region = body_copy->scope;
        }
        design_.mutable_vhdl().note_structure_changed();
        return true;
    }

    /// Records as children of the declaration at `position` those of the
    /// copied `declarations` that are declared in the copy region `region`
    /// itself (not in a region within it), in template order.
    void append_copy_members(const std::size_t position, const ScopeId region,
        const std::vector<DeclarationId>& declarations)
    {
        std::vector<DeclarationId> members;
        for (const auto id : declarations) {
            const auto* const member = design_.vhdl_hir.find_declaration(id);
            if (member != nullptr && member->scope == region) {
                members.push_back(id);
            }
        }
        auto& children = design_.mutable_vhdl().mutable_declarations()[position].children;
        children.insert(children.end(), members.begin(), members.end());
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
            ScopeId body_region;
            if (!copy_instance_body(item.declaration, item.unit, done, made, body_region)) {
                return false;
            }
            // The body copy's members are the local instance's as well
            // (4.9, 4.8): its variables are elaborated after those of the
            // declaration copy (14.4.2.1).
            if (item.declaration.valid() && body_region.valid()) {
                const auto* const local = design_.vhdl_hir.find_declaration(item.declaration);
                append_copy_members(
                    static_cast<std::size_t>(local - design_.vhdl_hir.declarations().data()),
                    body_region, made);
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
            trim_tables();
            design_.refresh_lookup_indexes();
        }
        return !failed_;
    }

private:
    // The copies were appended to the linked design's tables one by one: a
    // table that outgrew its storage doubled it, and the elaborated design
    // keeps it to the end (C4: cr_fc's expression table 54 MB in 109 MB of
    // storage). Lookup indexes hold table positions; the caller re-indexes
    // after this.
    void trim_tables()
    {
        auto& hir = design_.vhdl_hir;
        const auto slack = [](const auto& table) {
            return table.capacity() - table.size() > table.size() / 4U;
        };
#define FSIM_TRIM_VHDL_TABLE(name)                                             \
    if (slack(hir.name())) {                                                   \
        hir.mutable_##name().shrink_to_fit();                                  \
    }
        FSIM_TRIM_VHDL_TABLE(units)
        FSIM_TRIM_VHDL_TABLE(declarations)
        FSIM_TRIM_VHDL_TABLE(types)
        FSIM_TRIM_VHDL_TABLE(overload_sets)
        FSIM_TRIM_VHDL_TABLE(expressions)
        FSIM_TRIM_VHDL_TABLE(statements)
        FSIM_TRIM_VHDL_TABLE(processes)
        FSIM_TRIM_VHDL_TABLE(instances)
#undef FSIM_TRIM_VHDL_TABLE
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
                    full.try_emplace(declaration_symbol(*candidate).index(), id);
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
                const auto found = full.find(declaration_symbol(*deferred).index());
                if (found == full.end()) {
                    continue;
                }
                const auto* const target = design_.vhdl_hir.find_declaration(found->second);
                auto& record = table[static_cast<std::size_t>(
                    deferred - design_.vhdl_hir.declarations().data())];
                record.completion = found->second;
                record.completion_source = target->source;
            }
            // The package declaration is completed by its body (4.8, 12.1 d):
            // the lowerer elaborates the body's variables with its package's
            // (4.7, 14.4.2.1), and none of an uninstantiated package's (4.9).
            const auto* const declared
                = design_.vhdl_hir.find_declaration(DeclarationId::from_index(package_id));
            const auto* const completing = design_.vhdl_hir.find_declaration(body_id);
            if (declared != nullptr && completing != nullptr) {
                auto& record = table[static_cast<std::size_t>(
                    declared - design_.vhdl_hir.declarations().data())];
                record.completion = body_id;
                record.completion_source = completing->source;
            }
            completed = true;
        }
        if (completed) {
            design_.mutable_vhdl().note_structure_changed();
        }
        return completed;
    }

    /// Gate BD2 E5: the completions compile-time analysis stores (4.8,
    /// 4.10), so readers decide by the link and never pair by name: each
    /// package declaration that is a declarative item with its body, and
    /// the deferred constants and subprogram declarations of that package
    /// with their completions (complete_local_packages, the pairing the
    /// elaboration's instance-body copy makes as well). In verify mode the
    /// stored package links are checked once against name analysis's
    /// pairing (Regions::local_package_bodies, 12.1 d).
    void link_local_packages(const std::span<const UnitId> analyzed)
    {
        (void)complete_local_packages();
        if (!lookup_verify_enabled()) {
            return;
        }
        const auto& pairs = regions_.local_package_bodies();
        for (const auto unit : analyzed) {
            const auto* const items = design_.vhdl_unit_items(unit);
            if (items == nullptr) {
                continue;
            }
            for (const auto position : items->declarations) {
                const auto& package = design_.vhdl_hir.declarations()[position];
                // A generic-mapped copy (4.9) is completed as its template.
                if (package.form != vhdl::DeclarationForm::package_declaration
                    || package.instance_origin) {
                    continue;
                }
                const auto paired = pairs.find(package.id.value());
                const bool linked = paired == pairs.end()
                    ? !package.completion
                    : package.completion == std::optional { paired->second };
                if (!linked) {
                    lookup_mismatch("compiled_design_vhdl_analysis.cpp:link_local_packages: "
                                    "stored package completion");
                }
            }
        }
    }

    /// Gate BD2 E5: 4.2.1, 4.10: a subprogram declaration of a declarative
    /// part of `unit` is completed by the subprogram body of the same
    /// declarative part whose designator is the same identifier (15.4: one
    /// symbol per identifier) and whose profile has the same types
    /// (complete_subprograms). The pairs are made per region, among that
    /// region's declarations only. A declaration with no such body stays
    /// unlinked (the input of FSIM-ELAB-VHBODY-001 where the LRM requires
    /// the body there); one of a package or protected type declaration has
    /// its body in another region (4.8, 5.6.3), linked elsewhere.
    void link_subprogram_bodies(const UnitId unit)
    {
        const auto* const items = design_.vhdl_unit_items(unit);
        if (items == nullptr) {
            return;
        }
        struct Region {
            std::vector<DeclarationId> declarations;
            std::vector<DeclarationId> bodies;
        };
        std::unordered_map<std::uint32_t, Region> regions;
        for (const auto position : items->declarations) {
            const auto& subprogram = design_.vhdl_hir.declarations()[position];
            if ((subprogram.form != vhdl::DeclarationForm::function
                    && subprogram.form != vhdl::DeclarationForm::procedure)
                || !subprogram.callable || !subprogram.scope.valid()) {
                continue;
            }
            auto& region = regions[subprogram.scope.value()];
            if (subprogram.callable->defined) {
                region.bodies.push_back(subprogram.id);
            } else if (!subprogram.completion) {
                region.declarations.push_back(subprogram.id);
            }
        }
        for (const auto& [scope, region] : regions) {
            (void)scope;
            if (region.declarations.empty() || region.bodies.empty()) {
                continue;
            }
            complete_subprograms(region.declarations, region.bodies,
                [](const vhdl::Declaration&, const vhdl::Declaration&) { return true; });
        }
        link_template_bodies(unit);
    }

    /// The subprogram specification of uninstantiated subprogram
    /// `generic_subprogram` (4.2.1): the last declaration of its region (its
    /// generic clause's formals come first); nullptr for none.
    [[nodiscard]] const vhdl::Declaration* template_subprogram(
        const vhdl::Declaration& generic_subprogram) const
    {
        if (generic_subprogram.children.empty()) {
            return nullptr;
        }
        const auto* const subprogram
            = design_.vhdl_hir.find_declaration(generic_subprogram.children.back());
        return subprogram != nullptr && subprogram->callable ? subprogram : nullptr;
    }

    /// 4.2.1, 4.10: each uninstantiated subprogram declaration (a generic
    /// subprogram whose specification has no body) of a declarative part of
    /// `unit` is completed by the generic subprogram body of the same
    /// declarative part with its designator (15.4: one symbol per
    /// identifier) and kind whose generic list and subprogram specification
    /// conform to it (vhdl_specifications_conform); the link is on the
    /// generic subprogram declaration. One with no such body stays unlinked
    /// (FSIM-ELAB-VHBODY-001); one of a package declaration has its body in
    /// the package body (4.8).
    void link_template_bodies(const UnitId unit)
    {
        const auto* const items = design_.vhdl_unit_items(unit);
        if (items == nullptr) {
            return;
        }
        struct Region {
            std::vector<const vhdl::Declaration*> declarations;
            std::unordered_map<std::uint32_t, std::vector<const vhdl::Declaration*>> bodies;
        };
        std::unordered_map<std::uint32_t, Region> regions;
        for (const auto position : items->declarations) {
            const auto& generic_subprogram = design_.vhdl_hir.declarations()[position];
            if ((generic_subprogram.form != vhdl::DeclarationForm::generic_function_template
                    && generic_subprogram.form
                        != vhdl::DeclarationForm::generic_procedure_template)
                || !generic_subprogram.scope.valid() || !generic_subprogram.nested_scope) {
                continue;
            }
            const auto* const subprogram = template_subprogram(generic_subprogram);
            if (subprogram == nullptr) {
                continue;
            }
            auto& region = regions[generic_subprogram.scope.value()];
            if (subprogram->callable->defined) {
                region.bodies[declaration_symbol(generic_subprogram).index()]
                    .push_back(&generic_subprogram);
            } else if (!generic_subprogram.completion) {
                region.declarations.push_back(&generic_subprogram);
            }
        }
        std::vector<std::pair<std::size_t, const vhdl::Declaration*>> completions;
        for (const auto& [scope, region] : regions) {
            (void)scope;
            for (const auto* const declaration : region.declarations) {
                const auto found
                    = region.bodies.find(declaration_symbol(*declaration).index());
                if (found == region.bodies.end()) {
                    continue;
                }
                for (const auto* const body : found->second) {
                    if (body->form == declaration->form
                        && vhdl_specifications_conform(design_, *declaration, *body)) {
                        completions.emplace_back(static_cast<std::size_t>(
                                                     declaration
                                                     - design_.vhdl_hir.declarations().data()),
                            body);
                        break;
                    }
                }
            }
        }
        if (completions.empty()) {
            return;
        }
        auto& table = design_.mutable_vhdl().mutable_declarations();
        for (const auto& [position, body] : completions) {
            table[position].completion = body->id;
            table[position].completion_source = body->source;
        }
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
    /// the declaration is taken. A template declaration and the body that
    /// completes it in the same declarative part (the stored completion
    /// link, link_template_bodies; 4.2.1, 4.10) are one template too: the
    /// body is taken, so the copy has the body. Reports and returns nullptr
    /// when the name denotes none or several.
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
        // A declaration completed in its own declarative part denotes its
        // body (one template, the stored completion link).
        for (auto& candidate : found) {
            if (!candidate->completion) {
                continue;
            }
            const auto* const body = design_.vhdl_hir.find_declaration(*candidate->completion);
            if (body != nullptr && body->form == wanted && body->nested_scope
                && body->scope == candidate->scope) {
                candidate = body;
            }
        }
        std::ranges::sort(found);
        found.erase(std::ranges::unique(found).begin(), found.end());
        const auto body_of = [&](const vhdl::Declaration& body, const vhdl::Declaration& declaration) {
            const auto* const declaration_unit = regions_.unit_of(declaration.scope);
            const auto* const body_unit = regions_.unit_of(body.scope);
            const auto package_body = declaration_unit != nullptr
                ? regions_.package_body(declaration_unit->id)
                : std::nullopt;
            return body_unit != nullptr && package_body && *package_body == body_unit->id
                && declaration_symbol(body) == declaration_symbol(declaration);
        };
        std::erase_if(found, [&](const vhdl::Declaration* candidate) {
            return std::ranges::any_of(found, [&](const vhdl::Declaration* other) {
                return other != candidate && body_of(*candidate, *other);
            });
        });
        // The signature selects among overloaded templates (4.4): the one
        // whose profile it matches (4.5.3: the base type each type mark
        // denotes is that of the corresponding parameter, then of the
        // result). A type mark of the signature cannot denote a generic
        // type of a template (it is declared in the template's generic
        // list, not visible where the instantiation is written, 12.1), so
        // a parameter of such a type matches no type mark.
        if (found.size() > 1U && instance.alias_signature) {
            const Types types { design_ };
            const auto& signature = *instance.alias_signature;
            std::vector<vhdl::TypeIdentity> signature_profile;
            for (const auto& parameter : signature.parameters) {
                signature_profile.push_back(types.of_subtype(parameter));
            }
            if (signature.result) {
                signature_profile.push_back(types.of_subtype(*signature.result));
            }
            if (std::ranges::all_of(signature_profile, [](const vhdl::TypeIdentity& type) { return static_cast<bool>(type); })) {
                std::erase_if(found, [&](const vhdl::Declaration* candidate) {
                    // The subprogram the template declares: the last child
                    // of its region, after the generic declarations.
                    const auto* const subprogram = candidate->children.empty()
                        ? nullptr
                        : design_.vhdl_hir.find_declaration(candidate->children.back());
                    if (subprogram == nullptr || !subprogram->callable) {
                        return true;
                    }
                    const auto& callable = *subprogram->callable;
                    if (callable.formals.size() != signature.parameters.size()
                        || callable.return_type.has_value() != signature.result.has_value()) {
                        return true;
                    }
                    std::vector<vhdl::TypeIdentity> profile;
                    for (const auto formal : callable.formals) {
                        const auto* const record = design_.vhdl_hir.find_declaration(formal);
                        profile.push_back(record == nullptr ? vhdl::TypeIdentity { }
                                                            : types.of_object(*record));
                    }
                    if (callable.return_type) {
                        profile.push_back(types.of_subtype(*callable.return_type));
                    }
                    return profile != signature_profile;
                });
            }
        }
        if (found.size() == 1U) {
            return found.front();
        }
        const std::string what = instance.alias_signature
            ? (found.empty() ? "' denotes no uninstantiated subprogram the signature matches (4.4, 4.5.3)"
                             : "' denotes more than one uninstantiated subprogram the signature matches (4.4, 4.5.3)")
            : (found.empty() ? "' does not denote an uninstantiated subprogram (4.4)"
                             : "' denotes more than one uninstantiated subprogram (4.4)");
        error(found.empty() ? "FSIM-VHDL-NAME-001" : "FSIM-VHDL-NAME-002",
            "'" + std::string { name.text() } + what, name.source);
        return nullptr;
    }

    /// The parameter and result type profile of the subprogram template
    /// `template_declaration` declares (4.5.1, 4.10): for each formal, then
    /// for the result, its base type, or the position in the template's
    /// generic list of the generic type it denotes (each of a declaration
    /// and its body declares its own generic types, which conform by
    /// position). Empty when the template declares no subprogram.
    [[nodiscard]] std::vector<std::pair<std::size_t, vhdl::TypeIdentity>> template_profile(
        const vhdl::Declaration& template_declaration, const Types& types) const
    {
        std::vector<std::pair<std::size_t, vhdl::TypeIdentity>> profile;
        const auto* const subprogram = template_declaration.children.empty()
            ? nullptr
            : design_.vhdl_hir.find_declaration(template_declaration.children.back());
        if (subprogram == nullptr || !subprogram->callable) {
            return profile;
        }
        const auto key = [&](const vhdl::TypeIdentity& type) {
            // The anonymous type of a formal written with an unspecified
            // type indication (6.5.2) is that formal's own: a declaration
            // and its body conform there by position.
            if (type.kind == vhdl::TypeIdentity::Kind::anonymous) {
                return std::pair { std::numeric_limits<std::size_t>::max() - 1U,
                    vhdl::TypeIdentity { } };
            }
            // A generic type (6.5.3) has no type definition: the interface
            // declaration denotes it.
            if (const auto* const interface = types.interface_declaration(type)) {
                const auto& generics = template_declaration.children;
                for (std::size_t index { }; index + 1U < generics.size(); ++index) {
                    if (generics[index] == interface->id) {
                        return std::pair { index, vhdl::TypeIdentity { } };
                    }
                }
            }
            return std::pair { std::numeric_limits<std::size_t>::max(), type };
        };
        for (const auto formal : subprogram->callable->formals) {
            const auto* const record = design_.vhdl_hir.find_declaration(formal);
            profile.push_back(key(record == nullptr ? vhdl::TypeIdentity { }
                                                    : types.of_object(*record)));
        }
        if (subprogram->callable->return_type) {
            profile.push_back(key(types.of_subtype(*subprogram->callable->return_type)));
        }
        return profile;
    }

    /// The template body in package body `body_unit` of the template
    /// declaration `declaration` (4.10): the generic subprogram of the same
    /// kind and designator declared in the package body's region whose
    /// generic clause has formals of the same kinds in order and whose
    /// subprogram has the same parameter and result type profile (overloaded
    /// templates differ there, 4.5.1); nullptr for none or several.
    [[nodiscard]] const vhdl::Declaration* template_body(const vhdl::Declaration& declaration,
        const UnitId body_unit) const
    {
        const Types types { design_ };
        const auto wanted_profile = template_profile(declaration, types);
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
                || declaration_symbol(candidate) != declaration_symbol(declaration)
                || shape(candidate) != wanted
                || template_profile(candidate, types) != wanted_profile) {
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
        const std::unordered_set<std::uint32_t>& done, std::vector<DeclarationId>& made,
        ScopeId& body_region)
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
            done, &made, &body_region);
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
        // A body has its specification's designator (4.10), by identity
        // (15.4).
        const auto symbol_of = [](const vhdl::Declaration& declaration) {
            return vhdl::declared_identifier_symbol(declaration);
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
    /// bound by the interface-package substitution). An ambiguous actual of
    /// a formal generic subprogram (FSIM-VHDL-INST-004, bind_subprogram) is
    /// reported here for every site: nothing is chosen for it; so is an
    /// index constraint a generic type actual may not have (TYPE-006,
    /// check_index_constraint).
    struct GenericMapSite {
        std::span<const vhdl::Association> map;
        std::string_view name;
        ScopeId scope;
        SourceSpanId source;
        bool report { };
        bool packages { };
        /// An explicit actual of a formal generic subprogram that denotes no
        /// subprogram with a conforming profile is an error here (6.5.7.2):
        /// a block's generic map, whose formals and actuals are all in the
        /// unit analyzed.
        bool conforming { };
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
                        // The actual is a subtype indication like any other
                        // (6.5.7.2): an index constraint after the mark of an
                        // array subtype already index constrained, or of a
                        // scalar type, is an error wherever the generic map
                        // is written (5.3.2.2, 6.3).
                        check_index_constraint(subtype);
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
                // A body copy made when the design is elaborated: the
                // instance's copy declares the formal as an alias of the
                // actual analysis chose (instantiate_vhdl_package, 6.5.4,
                // 6.6.3); the body copy reads it, nothing is chosen again.
                if (stored_subprogram_actual(formal, actual)) {
                    break;
                }
                // An ambiguous actual is reported there and binds nothing.
                if (!bind_subprogram(site, formal, box ? nullptr : association, types,
                        substitution, substitution_by_declaration, actual)) {
                    return false;
                }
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

    /// While a body copy's actuals are bound (bound_copy_): the actual of
    /// formal generic subprogram `formal` as the instance's declaration copy
    /// stores it, the alias of the actual that copy declares for the formal
    /// (instantiate_vhdl_package: its target selects the actual declaration,
    /// or names the predefined operation by its STANDARD row or operation
    /// and the designator or identifier it is written with). False when
    /// there is no such copy (the actual is bound from the generic map).
    [[nodiscard]] bool stored_subprogram_actual(
        const vhdl::Declaration& formal, VhdlGenericActual& actual) const
    {
        if (bound_copy_ == nullptr) {
            return false;
        }
        // The copy region's maps hold the formal's alias as its counterpart
        // (not among the copied declarations, which the alias does not
        // stand for in the template).
        const auto* const maps = design_.vhdl_copy_maps(bound_copy_->scope);
        if (maps == nullptr) {
            return false;
        }
        const auto found = maps->counterparts.find(formal.id.value());
        if (found == maps->counterparts.end()) {
            return false;
        }
        const auto* const alias
            = design_.vhdl_hir.find_declaration(DeclarationId::from_index(found->second));
        if (alias == nullptr || alias->form != vhdl::DeclarationForm::alias
            || !alias->alias_target || !alias->alias_target->analyzed) {
            return false;
        }
        const auto& target = *alias->alias_target;
        if (target.selected) {
            actual.subprogram = *target.selected;
            return true;
        }
        if (target.standard == support::StandardDeclaration::none
            && target.predefined_operation == vhdl::PredefinedOperation::none) {
            return false;
        }
        actual.subprogram_standard = target.standard;
        actual.subprogram_operation = target.predefined_operation;
        // The copy wrote the designator when the actual is an operator
        // symbol, else the function's identifier (bind_subprogram).
        if (vhdl::operator_designator(target.spelling)) {
            actual.subprogram_designator = target.spelling;
        } else {
            actual.subprogram_identifier = target.spelling;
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
    ///
    /// The name, or the box, denotes exactly one subprogram (6.5.6.2,
    /// 6.5.7.2; 12.5: one interpretation of the complete context). The
    /// conforming explicit candidates that are one subprogram count once
    /// (one_subprogram; an alias denotes the subprogram it aliases, 6.6.3);
    /// when two or more distinct ones remain nothing is chosen: the error
    /// FSIM-VHDL-INST-004 names the formal and the candidates and the
    /// result is false (the generic map binds nothing more).
    [[nodiscard]] bool bind_subprogram(const GenericMapSite& site,
        const vhdl::Declaration& formal, const vhdl::Association* association,
        const Types& types,
        const std::unordered_map<std::uint32_t, vhdl::TypeIdentity>& substitution,
        const std::unordered_map<std::uint32_t, vhdl::TypeIdentity>& substitution_by_declaration,
        VhdlGenericActual& actual)
    {
        if (!formal.callable) {
            return true;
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
        // The actual of the formal, written in the generic map, denotes no
        // subprogram whose profile conforms to the formal's (6.5.7.2): an
        // error where the site decides it, else left unbound.
        const auto nonconforming = [&](const std::string_view written) {
            if (association == nullptr || !site.conforming) {
                return true;
            }
            error("FSIM-VHDL-INST-005",
                "the actual '" + std::string { written } + "' of formal generic "
                    + (formal.callable->function ? "function" : "procedure") + " '"
                    + formal.name + "' of '" + std::string { site.name }
                    + "' denotes no subprogram whose profile conforms to the formal's "
                      "(IEEE 1076-2019 6.5.7.2)",
                association->source.valid() ? association->source : site.source);
            return false;
        };
        if (association != nullptr && association->expression) {
            const auto* const expression = design_.vhdl_hir.find_expression(*association->expression);
            if (expression == nullptr) {
                return true;
            }
            if (expression->referenced_name) {
                name = &*expression->referenced_name;
                designator_text = operator_designator(name->text());
            } else if (expression->kind == vhdl::ExpressionKind::string_literal) {
                designator_text = operator_designator(expression->text);
                if (designator_text.empty()) {
                    return nonconforming(expression->text);
                }
            } else {
                return nonconforming(expression->text);
            }
        } else if (formal.callable->default_box) {
            designator_text = operator_designator(formal.name);
        } else if (formal.callable->default_callable) {
            name = &*formal.callable->default_callable;
            designator_text = operator_designator(name->text());
        } else {
            return true;
        }

        // vhdl-box-default records a formal left to its default (the box or
        // a subprogram-name default), vhdl-overload an explicit actual.
        const auto channel = association == nullptr ? support::TraceChannel::vhdl_box_default
                                                    : support::TraceChannel::vhdl_overload;
        std::size_t traced_candidates { };
        const auto record = [&](const std::string& outcome) {
            if (!support::trace_enabled(channel)) {
                return;
            }
            const std::string written = association != nullptr
                ? "the actual '" + (name != nullptr ? std::string { name->text() } : designator_text) + "'"
                : name != nullptr ? "the subprogram-name default '" + std::string { name->text() } + "'"
                                  : std::string { "the box default" };
            support::trace(channel,
                trace_location(design_.semantics,
                    association != nullptr && association->source.valid() ? association->source
                                                                          : site.source),
                written + " of formal generic subprogram '" + formal.name + "' of '"
                    + std::string { site.name } + "': " + outcome + " ("
                    + std::to_string(traced_candidates) + " visible candidates)");
        };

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
        bool from_lookup = false;
        const auto designator = !simple ? support::SymbolId { }
            : name != nullptr          ? name->symbol
                                       : support::vhdl_symbol(designator_text.empty() ? formal.name : designator_text);
        if (simple) {
            resolution = lookup_.visible(designator, site.scope, regions_.begin(site.source));
            if (name == nullptr || explicit_ids.empty()) {
                from_lookup = true;
                for (const auto id : resolution->candidates) {
                    explicit_ids.push_back(id);
                }
            }
        }
        // A candidate declared in a unit of this run before the
        // instantiation (12.3) has its profile's names resolved here: the
        // walk of its unit comes after the instantiation (which it needs).
        bool resolved_profiles = false;
        for (const auto id : explicit_ids) {
            const auto* const candidate = design_.vhdl_hir.find_declaration(id);
            const auto* const unit = candidate == nullptr ? nullptr : regions_.unit_of(candidate->scope);
            if (unit != nullptr && !unit->analyzed && candidate->callable) {
                visit_declaration_names(design_.vhdl_hir, id,
                    [&](const NameSite& site) { resolve(site); });
                resolved_profiles = true;
            }
        }
        // Hiding compares parameter and result type profiles (12.3, 12.4):
        // a candidate whose profile was unresolved when the lookup ran hid
        // nothing, so the lookup runs again with every profile resolved.
        if (from_lookup && resolved_profiles) {
            resolution = lookup_.visible(designator, site.scope, regions_.begin(site.source));
            explicit_ids.assign(resolution->candidates.begin(), resolution->candidates.end());
        }
        // Explicit subprograms first (they hide predefined homographs): the
        // distinct conforming subprograms among the candidates, one entry
        // per subprogram (6.5.6.2, 6.5.7.2, 12.5). The lookup already
        // removed the homographs hidden at the association (12.3, 12.4).
        std::vector<const vhdl::Declaration*> conforming;
        for (const auto id : explicit_ids) {
            const auto* const visible = design_.vhdl_hir.find_declaration(id);
            const auto* candidate = visible;
            // An alias of a subprogram denotes the subprogram its analyzed
            // name selects (6.6.3), also through an alias of an alias.
            for (std::size_t hop { }; candidate != nullptr && hop < max_alias_hops
                 && candidate->form == vhdl::DeclarationForm::alias
                 && candidate->alias_signature && candidate->alias_target
                 && candidate->alias_target->selected;
                 ++hop) {
                candidate = design_.vhdl_hir.find_declaration(*candidate->alias_target->selected);
            }
            // A subprogram instance denotes the subprogram its copy declares
            // (4.4).
            if (candidate != nullptr) {
                if (const auto* const subprogram = vhdl_instance_subprogram(design_, *candidate)) {
                    candidate = subprogram;
                }
            }
            if (candidate == nullptr || !candidate->callable
                || candidate->callable->function != formal.callable->function
                || !fits(operations.of_declaration(*candidate))) {
                continue;
            }
            const auto same = std::ranges::find_if(conforming,
                [&](const vhdl::Declaration* other) { return one_subprogram(*other, *candidate); });
            if (same == conforming.end()) {
                conforming.push_back(candidate);
                continue;
            }
            if (candidate->callable->defined && !(*same)->callable->defined) {
                // A subprogram declaration and its body are one subprogram
                // (4.2.1); the body is the one elaboration executes.
                *same = candidate;
            }
        }
        traced_candidates = explicit_ids.size();
        if (conforming.size() > 1U) {
            record("ambiguous: " + std::to_string(conforming.size())
                + " distinct conforming subprograms (FSIM-VHDL-INST-004)");
            report_ambiguous_subprogram(site, formal, association, name, conforming);
            return false;
        }
        if (!conforming.empty()) {
            actual.subprogram = conforming.front()->id;
            record("chose '" + conforming.front()->name + "' declared at "
                + trace_source_text(design_.semantics, conforming.front()->source));
            return true;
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
            record("no explicit subprogram conforms and no predefined one is named; left unbound");
            return nonconforming(name != nullptr ? name->text() : std::string_view { designator_text });
        }
        const auto symbol = support::vhdl_symbol(designator_text.empty() ? identifier : designator_text);
        const auto edition = edition_of(regions_, site.scope);
        for (const auto& entry : resolution->standard) {
            if (entry.kind == StandardEntry::Kind::function
                && fits(operations.of_standard(entry.declaration))) {
                actual.subprogram_standard = entry.declaration;
                actual.subprogram_designator = designator_text;
                actual.subprogram_identifier = identifier;
                record("chose the STD.STANDARD predefined '"
                    + (designator_text.empty() ? identifier : designator_text)
                    + "' (no explicit subprogram conforms)");
                return true;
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
                    record("chose the predefined '"
                        + (designator_text.empty() ? identifier : designator_text)
                        + "' of type '" + type->name + "' (no explicit subprogram conforms)");
                    return true;
                }
            }
        }
        record("no visible subprogram conforms; left unbound");
        return nonconforming(name != nullptr ? name->text() : std::string_view { designator_text });
    }

    /// The longest alias chain bind_subprogram follows (an alias of an
    /// alias ... of a subprogram, 6.6.3).
    static constexpr std::size_t max_alias_hops = 64U;

    /// Whether `a` and `b`, two declarations with conforming profiles that
    /// a formal generic subprogram's actual may denote, are one subprogram
    /// (4.2.1, 4.10): the same declaration; a subprogram declaration and
    /// the body that completes it by the stored link (4.8 local packages,
    /// 4.9 and 4.4 copies); or, where no link was made, a declaration and a
    /// body declared immediately within the same declarative region -- the
    /// body conforming to the declaration completes it (4.10), while two
    /// declarations or two bodies there are distinct homographs (12.3; in a
    /// generic-mapped copy both stay, 4.9). A declaration linked to its own
    /// body is never completed by another one.
    [[nodiscard]] static bool one_subprogram(const vhdl::Declaration& a,
        const vhdl::Declaration& b) noexcept
    {
        if (a.id == b.id || (a.completion && *a.completion == b.id)
            || (b.completion && *b.completion == a.id)) {
            return true;
        }
        // Only a subprogram declaration and a subprogram body (4.2.1, 4.3)
        // complete one another; a formal generic subprogram is neither.
        const auto subprogram = [](const vhdl::Declaration& declaration) {
            return (declaration.form == vhdl::DeclarationForm::function
                       || declaration.form == vhdl::DeclarationForm::procedure)
                && declaration.callable;
        };
        if (a.completion || b.completion || !subprogram(a) || !subprogram(b)) {
            return false;
        }
        return a.scope == b.scope && a.callable->defined != b.callable->defined;
    }

    /// FSIM-VHDL-INST-004: the actual of `formal` (the name `name` an
    /// association or a subprogram-name default writes, else the box
    /// default) denotes the distinct conforming subprograms `conforming`
    /// (6.5.6.2, 6.5.7.2, 12.5); each candidate's declaration is a note.
    void report_ambiguous_subprogram(const GenericMapSite& site, const vhdl::Declaration& formal,
        const vhdl::Association* association, const vhdl::Name* name,
        const std::span<const vhdl::Declaration* const> conforming)
    {
        const std::string count = std::to_string(conforming.size());
        const std::string formal_text = "formal generic subprogram '" + formal.name + "' of '"
            + std::string { site.name } + "'";
        std::string message;
        if (association != nullptr) {
            const std::string written = name != nullptr ? std::string { name->text() }
                                                        : std::string { formal.name };
            message = "the actual '" + written + "' of " + formal_text + " denotes " + count
                + " distinct subprograms whose profiles conform to the formal; it shall denote "
                  "exactly one (IEEE 1076-2019 6.5.7.2, 12.5)";
        } else if (name != nullptr) {
            message = "the subprogram-name default '" + std::string { name->text() } + "' of "
                + formal_text + " denotes " + count
                + " distinct subprograms whose profiles conform to the formal; it shall denote "
                  "exactly one (IEEE 1076-2019 6.5.6.2, 12.5)";
        } else {
            message = "the box default of " + formal_text + " is ambiguous: " + count
                + " distinct subprograms with its designator and a conforming profile are "
                  "directly visible at the generic association list (IEEE 1076-2019 6.5.6.2, "
                  "12.4, 12.5)";
        }
        std::vector<SourceSpanId> notes;
        notes.reserve(conforming.size());
        for (const auto* const candidate : conforming) {
            notes.push_back(candidate->source);
        }
        const auto source = association != nullptr && association->source.valid()
            ? association->source
            : site.source;
        error("FSIM-VHDL-INST-004", std::move(message), source, notes, "candidate subprogram");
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
        const auto symbol_of = [](const vhdl::Declaration& d) {
            return vhdl::declared_identifier_symbol(d);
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
                || protected_body(d);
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

    // 12.3: two overloadable declarations (4.5.1: subprograms, enumeration
    // literals, subprogram and literal aliases) immediately within the same
    // declarative region are homographs, an error, when they denote
    // different named entities and have the same parameter and result type
    // profile. An architecture or a package body extends its primary unit's
    // region (12.1 c, d). Run once the unit's names are resolved: a profile
    // is the root types its written type marks denote. A subprogram
    // declaration and its body are one subprogram (4.2.1, 4.3), linked or
    // not (a body in a package body compiled on its own); an alias denotes
    // what its name denotes (6.6.1). The region of a generic-mapped package
    // copy is exempt (12.3: the rule applies to the uninstantiated package).
    void check_overloadable_homographs(const vhdl::Unit& unit)
    {
        const auto* const items = design_.vhdl_unit_items(unit.id);
        if (items == nullptr) {
            return;
        }
        const auto& declarations = design_.vhdl_hir.declarations();
        std::optional<ScopeId> primary_scope;
        if (unit.kind == vhdl::UnitKind::architecture
            || (unit.kind == vhdl::UnitKind::package && !unit.primary_name.empty())) {
            if (const auto* const region = regions_.find(unit.scope)) {
                primary_scope = region->enclosing;
            }
        }
        // The declaration an overloadable declaration denotes: an alias's
        // resolved target (followed), else itself; nullopt for an alias whose
        // name analysis left without one declaration.
        const auto denoted = [&](const vhdl::Declaration& declaration)
            -> std::optional<DeclarationId> {
            const vhdl::Declaration* current = &declaration;
            for (std::size_t depth { }; depth < 64U; ++depth) {
                if (current->form != vhdl::DeclarationForm::alias) {
                    return current->id;
                }
                if (!current->alias_target || !current->alias_target->selected) {
                    return std::nullopt;
                }
                const auto* const next
                    = design_.vhdl_hir.find_declaration(*current->alias_target->selected);
                if (next == nullptr) {
                    return std::nullopt;
                }
                current = next;
            }
            return std::nullopt;
        };
        const auto checked = [&](const vhdl::Declaration& declaration) {
            return overloadable(declaration) && declaration.scope.valid()
                && !declaration.instance_origin
                && !regions_.instance_copy(declaration.scope);
        };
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
            const auto later_entity = denoted(later);
            if (!later_entity) {
                return nullptr;
            }
            for (const auto id : found->second) {
                if (id == later.id) {
                    if (same_scope_order) {
                        break; // each pair once, at the later one
                    }
                    continue;
                }
                const auto* const earlier = design_.vhdl_hir.find_declaration(id);
                if (earlier == nullptr || earlier->scope != region_scope
                    || !checked(*earlier) || one_subprogram(*earlier, later)
                    || (earlier->callable && later.callable
                        && earlier->callable->defined != later.callable->defined)) {
                    continue;
                }
                const auto earlier_entity = denoted(*earlier);
                if (!earlier_entity || *earlier_entity == *later_entity
                    || !same_overload_profile(design_, *earlier, later)) {
                    continue;
                }
                return earlier;
            }
            return nullptr;
        };
        for (const auto position : items->declarations) {
            const auto& declaration = declarations[position];
            if (!checked(declaration) || declaration.name.empty()) {
                continue;
            }
            const auto symbol = declaration_symbol(declaration);
            const auto* earlier = conflict(declaration, declaration.scope, symbol, true);
            if (earlier == nullptr && primary_scope && declaration.scope == unit.scope) {
                earlier = conflict(declaration, *primary_scope, symbol, false);
            }
            if (earlier != nullptr) {
                error("FSIM-VHDL-NAME-004",
                    "'" + declaration.name
                        + "' is a homograph of a declaration immediately within the same "
                          "declarative region: both are overloadable and have the same "
                          "parameter and result type profile (IEEE 1076-2019 12.3, 4.5.1)",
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
        const char* note_label = "conflicting use clause",
        const std::source_location where = std::source_location::current())
    {
        if (quiet_) {
            return;
        }
        failed_ = true;
        diagnostic::Diagnostic report;
        report.origin = where;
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
        return scope_of_text(site, name.source);
    }

    /// The same for the text at `text` held by a node of `site.scope` (a
    /// node of a user attribute's copied value, 7.2, which typing resolves
    /// where its names are: WrittenScope).
    [[nodiscard]] ScopeId scope_of_text(
        const NameSite& site, const SourceSpanId text) const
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
        const auto begin = regions_.begin(text);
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
            return component_region_indexed(candidate);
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
        const auto holder = regions_.child_scope_holding(site.scope, text);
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
            if (best == nullptr) {
                return site.scope;
            }
            owner = best;
        }
        const auto written = regions_.innermost_scope(*owner, text);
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
        // A repeated occurrence (NameSite::repeated) stores its own result
        // and reports nothing: the first occurrence reported its errors.
        const bool was_quiet = quiet_;
        quiet_ = quiet_ || written_at.repeated;
        resolve_site(written_at);
        denote_aliased_type(written_at);
        derive_mark_target(written_at);
        note_library_named_mark(written_at);
        quiet_ = was_quiet;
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

    /// A name that denotes a nonobject alias of a type or subtype (`alias T
    /// is P.T;`, a whole named entity: no subtype indication, no signature)
    /// denotes the type or subtype itself (6.6.3: the alias designator
    /// denotes the named entity), so the stored result is that declaration
    /// (or its STD.STANDARD row) and every reader (a subtype indication's
    /// model type, a qualified expression, an attribute prefix) takes the
    /// type from it; an alias of an alias is followed to the type.
    void denote_aliased_type(const NameSite& written_at)
    {
        auto* const name = written_at.name;
        if (name == nullptr || !name->analyzed || name->selected_parts != 0U || !name->selected) {
            return;
        }
        const vhdl::Name* denoted = name;
        for (std::size_t depth = 0U; depth < 64U && denoted->selected; ++depth) {
            const auto* const declaration = design_.vhdl_hir.find_declaration(*denoted->selected);
            if (declaration == nullptr || declaration->form != vhdl::DeclarationForm::alias
                || declaration->subtype || declaration->alias_signature
                || !declaration->alias_target || !declaration->alias_target->analyzed
                || declaration->alias_target->selected_parts != 0U) {
                break;
            }
            denoted = &*declaration->alias_target;
        }
        if (denoted == name) {
            return;
        }
        // A STD.STANDARD row aliased without a signature is a type, a
        // subtype or an attribute (6.6.3 requires a signature for a
        // subprogram or a literal): the row is the entity either way.
        if (denoted->standard == support::StandardDeclaration::none) {
            const auto* const target = denoted->selected
                ? design_.vhdl_hir.find_declaration(*denoted->selected)
                : nullptr;
            if (target == nullptr
                || (target->form != vhdl::DeclarationForm::type
                    && target->form != vhdl::DeclarationForm::subtype)) {
                return;
            }
        }
        // The alias in `overloads` (the result's one element) is the
        // aliased declaration too; a STANDARD row has no declaration.
        const auto alias = *name->selected;
        std::erase_if(name->overloads, [&](const DeclarationId id) {
            return id == alias && !denoted->selected;
        });
        std::ranges::replace(name->overloads, alias, denoted->selected.value_or(alias));
        name->selected = denoted->selected;
        name->standard = denoted->standard;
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
        // 6.3: a mark analysis resolved to a named entity that has no
        // declaration and is no type (a library, a design unit, STD.STANDARD
        // itself, a label or generate parameter, an enclosing construct:
        // `natural` in entity `natural` names the entity, 12.3) denotes no
        // type; a member of a served package of STD may be one. A mark that
        // is only an enclosing construct's name is unanalyzed with its
        // construct recorded (`blk.t` is analyzed as `t`).
        bool no_type = false;
        switch (mark.entity) {
        case vhdl::NameEntity::library:
        case vhdl::NameEntity::library_unit:
        case vhdl::NameEntity::standard_package:
        case vhdl::NameEntity::undeclared:
        case vhdl::NameEntity::construct:
            no_type = true;
            break;
        case vhdl::NameEntity::none:
            no_type = !mark.analyzed && mark.construct_parts != 0U;
            break;
        case vhdl::NameEntity::served:
            break;
        }
        if (no_type) {
            if (!indication->predefined_attribute) {
                error("FSIM-VHDL-NAME-006",
                    "type mark '" + std::string { mark.text() }
                        + "' denotes neither a type nor a subtype (IEEE 1076-2019 6.3)",
                    mark.source);
            }
            return;
        }
        if (!mark.analyzed || mark.selected_parts != 0U) {
            return;
        }
        check_written_type_mark(mark, *indication);
        // The compiler-provided type the mark denotes (16.3-16.8) is the
        // mark's too: a STANDARD row by the row (no declaration is kept for
        // it), a declared type by its native identity.
        if (!mark.selected) {
            // A mark that selects no declaration (a STANDARD row, a served
            // member) names no model type (6.3): the builder's target, found
            // by spelling through every use clause of the unit (a user BIT
            // that a use clause later in the region makes visible, 12.4), is
            // dropped, so every reader takes the type from the written mark.
            indication->type_mark.target = { };
            if (mark.standard != support::StandardDeclaration::none) {
                indication->provided_type
                    = provided_type_of(mark.standard).value_or(vhdl::ProvidedType::none);
                // STRING, BIT_VECTOR, BOOLEAN_VECTOR, INTEGER_VECTOR,
                // REAL_VECTOR and TIME_VECTOR (16.3) by the row the mark
                // denotes: the frontend's identity, found by the spelling's
                // visibility before analysis, is not the denotation (a
                // context reference, 13.4, hides nothing from it).
                if (const auto stored = CompiledDesignResolver { design_, UnitId { } }
                        .stored_vhdl_type_identity(mark, written_at.scope);
                    stored && !stored->type
                    && stored->builtin_type != vhdl::BuiltinTypeIdentity::none) {
                    indication->builtin_type = stored->builtin_type;
                }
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
            // INTEGER and its subtypes NATURAL and POSITIVE (16.3) have the
            // range of the edition's INTEGER (64-bit from VHDL-2019,
            // 5.2.3.1), by the STANDARD row the mark denotes; the frontend
            // decides no range from a mark's spelling (a design's own type
            // NATURAL has its own range, 12.3).
            if ((mark.standard == support::StandardDeclaration::integer
                    || mark.standard == support::StandardDeclaration::natural
                    || mark.standard == support::StandardDeclaration::positive)
                && indication->constraints.empty()) {
                const bool wide = edition_of(regions_, written_at.scope) >= 2019U;
                vhdl::RangeConstraint range;
                range.kind = vhdl::RangeKind::integer;
                range.left = mark.standard == support::StandardDeclaration::natural ? 0
                    : mark.standard == support::StandardDeclaration::positive       ? 1
                    : wide ? std::numeric_limits<std::int64_t>::min()
                           : std::int64_t { std::numeric_limits<std::int32_t>::min() };
                range.right = wide ? std::numeric_limits<std::int64_t>::max()
                                   : std::int64_t { std::numeric_limits<std::int32_t>::max() };
                range.source = mark.source;
                indication->constraints.push_back(range);
            }
            // TIME has the range of the edition's physical TIME (64-bit,
            // 5.2.4.2) and its subtype DELAY_LENGTH that range from 0 fs
            // (1993 on, 16.3), by the STANDARD row the mark denotes; the
            // frontend decides no range from a mark's spelling (a design's
            // own type TIME has its own range, 12.3).
            if ((mark.standard == support::StandardDeclaration::time
                    || mark.standard == support::StandardDeclaration::delay_length)
                && indication->constraints.empty()) {
                vhdl::RangeConstraint range;
                range.kind = vhdl::RangeKind::integer;
                range.left = mark.standard == support::StandardDeclaration::delay_length
                    ? 0
                    : std::numeric_limits<std::int64_t>::min();
                range.right = std::numeric_limits<std::int64_t>::max();
                range.source = mark.source;
                indication->constraints.push_back(range);
            }
            check_range_constraint(*indication);
            check_index_constraint(*indication);
            return;
        }
        // A mark the frontend took for a type the compiler supplies (its
        // STD.STANDARD REAL or TIME, a STD.REFLECTION type) by its spelling
        // that analysis resolved to a design's declaration (12.3: a
        // declaration of that simple name hides or replaces the STANDARD
        // one): the representation is the declared type's, so the
        // frontend's guess (value domain, width, signedness) is dropped and
        // every reader takes it from the target, never from the spelling.
        if (indication->type_mark.builtin_declaration) {
            indication->type_mark.builtin_declaration = false;
            indication->domain = vhdl::ValueDomain::unknown;
            indication->executable_width.reset();
            indication->signed_value = false;
            indication->integer_storage_width = 0U;
        }
        // A member of an interface package's formal copy (`p.arr_t`, 6.5.5)
        // has the formal copy's type here; each instance's substitution
        // (gate BD2 K2a) maps it to the actual instance's copy (6.5.7.2).
        indication->type_mark.target = vhdl::mark_target(design_.vhdl_hir, mark);
        indication->provided_type = CompiledDesignResolver { design_, UnitId { } }
                                        .vhdl_provided_type_of(indication->type_mark.target);
        // A mark of NUMERIC_STD's, NUMERIC_BIT's or STD_LOGIC_ARITH's
        // UNSIGNED or SIGNED, unconstrained array types (16.8.5.2, 16.8.5.3),
        // written without an index constraint denotes the unconstrained
        // type (5.3.2.2, 6.3): decided by the provided type the mark
        // denotes, never by its spelling.
        if (indication->constraints.empty()
            && indication->element_constraints.empty()) {
            switch (indication->provided_type) {
            case vhdl::ProvidedType::numeric_std_unsigned:
            case vhdl::ProvidedType::numeric_std_signed:
            case vhdl::ProvidedType::numeric_bit_unsigned:
            case vhdl::ProvidedType::numeric_bit_signed:
            case vhdl::ProvidedType::std_logic_arith_unsigned:
            case vhdl::ProvidedType::std_logic_arith_signed:
                indication->unconstrained = true;
                break;
            default:
                break;
            }
        }
        // A mark of a subtype declaration written without a constraint
        // denotes that subtype (6.3), unconstrained when the subtype it
        // names is (5.3.2.2): `subtype T is BIT_VECTOR`, or a subtype of
        // such a subtype, followed to the indication that decides it.
        if (!indication->unconstrained && indication->constraints.empty()
            && indication->element_constraints.empty()) {
            auto selected = mark.selected;
            // A chain of subtype declarations is finite (each names one
            // declared before it, 12.3); the bound only guards a malformed
            // HIR.
            for (std::size_t depth = 0U; selected && depth < 256U; ++depth) {
                const auto* const named = design_.vhdl_hir.find_declaration(*selected);
                if (named == nullptr || named->form != vhdl::DeclarationForm::subtype
                    || !named->subtype || !named->subtype->constraints.empty()
                    || !named->subtype->element_constraints.empty()) {
                    break;
                }
                if (named->subtype->unconstrained) {
                    indication->unconstrained = true;
                    break;
                }
                const auto& next = named->subtype->written_type_mark;
                if (next && !next->selected
                    && vhdl::standard_array_element(next->standard)
                        != support::StandardDeclaration::none) {
                    // An unconstrained STANDARD array (16.3).
                    indication->unconstrained = true;
                    break;
                }
                if (!next || !next->selected || next->selected_parts != 0U) {
                    break;
                }
                selected = next->selected;
            }
        }
        check_range_constraint(*indication);
        check_index_constraint(*indication);
    }

    /// 6.3: a type mark denotes a type or a subtype. A written type mark
    /// that analysis resolved to a subprogram, an enumeration literal, a
    /// package, a component, an object (6.4.2) or another named entity that
    /// is no type is an error (for O'SUBTYPE, O'ELEMENT, ... the mark is the
    /// attribute's prefix, decided by the attribute, 16.2). An alias is
    /// taken as written (6.6: an alias of a type denotes the type, an alias
    /// of an object an object).
    void check_written_type_mark(
        const vhdl::Name& mark, const vhdl::SubtypeIndication& indication)
    {
        if (indication.predefined_attribute) {
            return;
        }
        if (mark.selected && denotes_object(*mark.selected)) {
            error("FSIM-VHDL-NAME-011",
                "type mark '" + std::string { mark.text() }
                    + "' denotes an object, not a type or a subtype (IEEE 1076-2019 6.3); "
                      "the subtype of an object is written with the attribute 'SUBTYPE (16.2.2)",
                mark.source);
            return;
        }
        bool type_mark = true;
        if (!mark.selected) {
            // Only overloadable entities (subprograms, literals) are found
            // as overloads; a type never is (12.3).
            type_mark = mark.overloads.empty();
        } else if (const auto* const declaration
                   = design_.vhdl_hir.find_declaration(*mark.selected);
                   declaration != nullptr) {
            using Form = vhdl::DeclarationForm;
            switch (declaration->form) {
            case Form::function:
            case Form::procedure:
            case Form::generic_function:
            case Form::generic_procedure:
            case Form::generic_function_template:
            case Form::generic_procedure_template:
            case Form::generic_function_instance:
            case Form::generic_procedure_instance:
            case Form::generic_package:
            case Form::package_instance:
            case Form::package_declaration:
            case Form::package_body:
            case Form::component:
            case Form::enumeration_literal:
            case Form::generated:
            case Form::attribute_declaration:
            case Form::group_template:
            case Form::group_instance:
                type_mark = false;
                break;
            default:
                break;
            }
        }
        if (!type_mark) {
            error("FSIM-VHDL-NAME-006",
                "type mark '" + std::string { mark.text() }
                    + "' denotes neither a type nor a subtype (IEEE 1076-2019 6.3)",
                mark.source);
        }
    }

    /// Whether `declaration` is an object (6.4.2: a constant, signal,
    /// variable or file, an interface object among them) or an object alias
    /// (6.6.2: its name denotes an object, maybe through other aliases).
    [[nodiscard]] bool denotes_object(DeclarationId declaration) const
    {
        for (int depth = 0; depth < 64; ++depth) {
            const auto* const found = design_.vhdl_hir.find_declaration(declaration);
            if (found == nullptr) {
                return false;
            }
            if (vhdl::is_value_object_form(found->form)
                || found->form == vhdl::DeclarationForm::file
                || found->form == vhdl::DeclarationForm::generate_parameter) {
                return true;
            }
            if (found->form != vhdl::DeclarationForm::alias || found->alias_signature
                || !found->alias_target || !found->alias_target->analyzed
                || !found->alias_target->selected) {
                return false;
            }
            declaration = *found->alias_target->selected;
        }
        return false;
    }

    /// 5.2.1, 6.3: the bounds of a range constraint in a subtype indication
    /// are of the base type of its type mark, and a range is of a scalar
    /// type: a range constraint (not an index constraint, 5.3.2.2) applied
    /// to a type mark whose base type is an array type is an error. Other
    /// composite base types are the typing's (their bounds have no
    /// interpretation of that type, 12.5).
    void check_range_constraint(const vhdl::SubtypeIndication& indication)
    {
        if (indication.predefined_attribute
            || std::ranges::none_of(indication.constraints, [](const vhdl::RangeConstraint& range) {
                   return range.kind != vhdl::RangeKind::array_index;
               })) {
            return;
        }
        const auto base = vhdl_base_type_of(design_, indication);
        bool array = false;
        if (base.kind == vhdl::TypeIdentity::Kind::declared) {
            const auto* const type = design_.vhdl_hir.find_type(base.declared);
            array = type != nullptr && type->form == vhdl::TypeForm::array;
        } else if (base.kind == vhdl::TypeIdentity::Kind::standard) {
            using Standard = support::StandardDeclaration;
            switch (base.standard) {
            case Standard::string:
            case Standard::bit_vector:
            case Standard::boolean_vector:
            case Standard::integer_vector:
            case Standard::real_vector:
            case Standard::time_vector:
                array = true;
                break;
            default:
                break;
            }
        }
        if (!array) {
            return;
        }
        const auto range = std::ranges::find_if(indication.constraints,
            [](const vhdl::RangeConstraint& candidate) {
                return candidate.kind != vhdl::RangeKind::array_index;
            });
        error("FSIM-VHDL-TYPE-005",
            "a range constraint is applied to a type mark of an array type; an array subtype "
            "is constrained by an index constraint (IEEE 1076-2019 5.2.1, 5.3.2.2, 6.3)",
            range->source.valid() ? range->source : indication.type_mark.source);
    }

    /// Whether the type mark of `subtype` (its own constraints aside)
    /// denotes an array subtype with an index constraint (5.3.2.2: a
    /// constrained array type definition, or a subtype declared with an
    /// index constraint, maybe through further subtypes), or an access
    /// type or subtype whose designated subtype is one (5.4.1, 6.3). By the
    /// stored results of name analysis; false when they decide nothing.
    [[nodiscard]] bool mark_index_constrained(
        const vhdl::SubtypeIndication& subtype, const unsigned depth) const
    {
        const auto& mark = subtype.written_type_mark;
        if (depth > 64U || !mark || !mark->analyzed || !mark->selected
            || mark->selected_parts != 0U) {
            return false;
        }
        const auto* const declaration = design_.vhdl_hir.find_declaration(*mark->selected);
        if (declaration == nullptr) {
            return false;
        }
        if (declaration->form == vhdl::DeclarationForm::subtype && declaration->subtype) {
            return index_constrained(*declaration->subtype, depth + 1U);
        }
        if ((declaration->form != vhdl::DeclarationForm::type
                && declaration->form != vhdl::DeclarationForm::subtype)
            || !declaration->declared_type) {
            return false;
        }
        const auto* const type = design_.vhdl_hir.find_type(*declaration->declared_type);
        if (type == nullptr) {
            return false;
        }
        if (type->form == vhdl::TypeForm::subtype) {
            return index_constrained(type->base, depth + 1U);
        }
        if (type->form == vhdl::TypeForm::array) {
            return std::ranges::any_of(type->array_dimensions,
                [](const vhdl::ArrayDimension& dimension) {
                    return dimension.constraint && !dimension.unconstrained;
                });
        }
        return type->form == vhdl::TypeForm::access && type->designated_subtype
            && index_constrained(*type->designated_subtype, depth + 1U);
    }

    /// The first index range of `subtype` (5.3.2.2, 6.3): its own index
    /// constraint, else the one its type mark denotes (a subtype declared
    /// with an index constraint, maybe through further subtypes, or a
    /// constrained array type definition), by the stored results of name
    /// analysis; nullptr when they store none.
    [[nodiscard]] const vhdl::RangeConstraint* first_index_range(
        const vhdl::SubtypeIndication& subtype, const unsigned depth) const
    {
        for (const auto& range : subtype.constraints) {
            if (range.kind == vhdl::RangeKind::array_index) {
                return &range;
            }
        }
        const auto& mark = subtype.written_type_mark;
        if (depth > 64U || !mark || !mark->analyzed || !mark->selected
            || mark->selected_parts != 0U) {
            return nullptr;
        }
        const auto* const declaration = design_.vhdl_hir.find_declaration(*mark->selected);
        if (declaration == nullptr) {
            return nullptr;
        }
        if (declaration->form == vhdl::DeclarationForm::subtype && declaration->subtype) {
            return first_index_range(*declaration->subtype, depth + 1U);
        }
        if ((declaration->form != vhdl::DeclarationForm::type
                && declaration->form != vhdl::DeclarationForm::subtype)
            || !declaration->declared_type) {
            return nullptr;
        }
        const auto* const type = design_.vhdl_hir.find_type(*declaration->declared_type);
        if (type == nullptr) {
            return nullptr;
        }
        if (type->form == vhdl::TypeForm::subtype) {
            return first_index_range(type->base, depth + 1U);
        }
        if (type->form == vhdl::TypeForm::array && !type->array_dimensions.empty()
            && type->array_dimensions.front().constraint
            && !type->array_dimensions.front().unconstrained) {
            return &*type->array_dimensions.front().constraint;
        }
        return nullptr;
    }

    /// Whether the (first) index type of the array subtype `subtype` is an
    /// integer type, by the stored results: a predefined vector type of
    /// STANDARD or STD_LOGIC_1164 (index NATURAL or POSITIVE, 5.3.2.3,
    /// 16.3, 16.7), an index range with an integer literal bound, or an
    /// array type whose index subtype is INTEGER, NATURAL or POSITIVE.
    [[nodiscard]] bool integer_indexed(
        const vhdl::SubtypeIndication& subtype, const unsigned depth) const
    {
        if (subtype.builtin_type != vhdl::BuiltinTypeIdentity::none) {
            return true;
        }
        // A bound folded to an integer says so; bounds known only when the
        // view is elaborated (`std_logic_vector(vn + 7 downto vn)`) leave it
        // to the type mark's index subtype (audit r44 F3: such a view of an
        // inout formal was not remapped, its element I read as the object's
        // element I).
        for (const auto& range : subtype.constraints) {
            if (range.kind == vhdl::RangeKind::array_index) {
                if (range.left.has_value() || range.right.has_value()) {
                    return true;
                }
                break;
            }
        }
        const auto& mark = subtype.written_type_mark;
        if (depth > 64U || !mark || !mark->analyzed || !mark->selected
            || mark->selected_parts != 0U) {
            return false;
        }
        const auto* const declaration = design_.vhdl_hir.find_declaration(*mark->selected);
        if (declaration == nullptr) {
            return false;
        }
        if (declaration->form == vhdl::DeclarationForm::subtype && declaration->subtype) {
            return integer_indexed(*declaration->subtype, depth + 1U);
        }
        const auto* const type = declaration->declared_type
            ? design_.vhdl_hir.find_type(*declaration->declared_type)
            : nullptr;
        if (type == nullptr) {
            return false;
        }
        if (type->form == vhdl::TypeForm::subtype) {
            return integer_indexed(type->base, depth + 1U);
        }
        if (type->form != vhdl::TypeForm::array || type->array_dimensions.empty()) {
            return false;
        }
        const auto& dimension = type->array_dimensions.front();
        using Standard = support::StandardDeclaration;
        const auto index = dimension.index_subtype.standard;
        if (index == Standard::integer || index == Standard::natural
            || index == Standard::positive
            || (dimension.constraint
                && (dimension.constraint->left || dimension.constraint->right))) {
            return true;
        }
        // Any integer type or subtype as the index subtype (`type idx is
        // range 0 to 63`, `subtype small is integer range 0 to 63`; audit
        // r45 A4: such a view was not remapped, its element I read as the
        // object's element I). An enumeration index is not remapped here.
        if (dimension.implied_index_subtype) {
            return false;
        }
        vhdl::SubtypeIndication index_mark;
        index_mark.written_type_mark = dimension.index_subtype;
        try {
            return Types { design_ }.class_of(vhdl_base_type_of(design_, index_mark))
                == TypeClass::integer;
        } catch (const std::logic_error&) {
            return false;
        }
    }

    /// The index subtype mark of the first index of an array subtype
    /// whose index type is an enumeration type (5.2.2.1, 5.3.2.1); null
    /// otherwise.
    [[nodiscard]] const vhdl::Name* enumeration_index_mark(
        const vhdl::SubtypeIndication& subtype, const unsigned depth) const
    {
        const auto& mark = subtype.written_type_mark;
        if (depth > 64U || !mark || !mark->analyzed || !mark->selected
            || mark->selected_parts != 0U) {
            return nullptr;
        }
        const auto* const declaration = design_.vhdl_hir.find_declaration(*mark->selected);
        if (declaration == nullptr) {
            return nullptr;
        }
        if (declaration->form == vhdl::DeclarationForm::subtype && declaration->subtype) {
            return enumeration_index_mark(*declaration->subtype, depth + 1U);
        }
        const auto* const type = declaration->declared_type
            ? design_.vhdl_hir.find_type(*declaration->declared_type)
            : nullptr;
        if (type == nullptr) {
            return nullptr;
        }
        if (type->form == vhdl::TypeForm::subtype) {
            return enumeration_index_mark(type->base, depth + 1U);
        }
        if (type->form != vhdl::TypeForm::array || type->array_dimensions.empty()
            || type->array_dimensions.front().implied_index_subtype) {
            return nullptr;
        }
        // A declared type or subtype, or one of STD.STANDARD (BOOLEAN, BIT,
        // CHARACTER, SEVERITY_LEVEL; audit r46 F1: those were not remapped).
        const auto& index = type->array_dimensions.front().index_subtype;
        if (!index.analyzed || index.selected_parts != 0U
            || (!index.selected && index.standard == support::StandardDeclaration::none)) {
            return nullptr;
        }
        vhdl::SubtypeIndication index_mark;
        index_mark.written_type_mark = index;
        try {
            return Types { design_ }.class_of(vhdl_base_type_of(design_, index_mark))
                    == TypeClass::enumeration
                ? &index
                : nullptr;
        } catch (const std::logic_error&) {
            return nullptr;
        }
    }

    /// One index range of a view or of the part it views: its left bound
    /// (static, and as written) and its direction, each when known.
    struct ViewIndexRange {
        std::optional<std::int64_t> left;
        std::optional<ExpressionId> left_expression;
        std::optional<bool> descending;
    };

    [[nodiscard]] static ViewIndexRange view_index_range(const vhdl::RangeConstraint& range)
    {
        ViewIndexRange result;
        result.left = range.left;
        result.left_expression = range.left_expression;
        if (!range.direction_from_bounds) {
            result.descending = range.descending;
        } else if (range.left && range.right && *range.left != *range.right) {
            result.descending = *range.left > *range.right;
        }
        return result;
    }

    /// The nodes view_index builds, in the use's scope.
    struct ViewIndexNodes {
        std::function<ExpressionId(std::int64_t)> literal;
        std::function<ExpressionId(support::VhdlOperator, ExpressionId, ExpressionId)> binary;
        std::function<ExpressionId(ExpressionId, ExpressionId, ExpressionId)> conditional;
        /// `not` of a BOOLEAN.
        std::function<ExpressionId(ExpressionId)> negation;
        std::function<ExpressionId(ExpressionId)> copy;
        /// The index (or slice bound) as the result keeps it: the use's own
        /// node, or a copy when the node viewed is a copy's.
        std::function<ExpressionId(ExpressionId)> own;
        /// `'left` / `'ascending` of the view's name and of the part.
        std::function<ExpressionId(const char*)> view_attribute;
        std::function<ExpressionId(const char*)> object_attribute;
        std::function<std::optional<std::int64_t>(ExpressionId)> literal_value;
        /// An enumeration index (5.2.2.1): T'POS of an index or bound and
        /// T'VAL of the result, T the view's index type; else none.
        std::function<ExpressionId(ExpressionId)> position;
        std::function<ExpressionId(ExpressionId)> value;
    };

    /// IEEE 1076-2019 6.6.2, 6.5.7.1, 8.4: the index of the element of a
    /// part at the position the index `index` has in a view of it with
    /// other index ranges (an alias with a subtype indication, a formal
    /// with its own index range): with p the position from the left,
    /// p = i - view'LEFT (ascending view) or view'LEFT - i (descending), the
    /// part's index is part'LEFT + p (ascending part) or part'LEFT - p, that
    /// is part'LEFT +/- (i - view'LEFT), + when both have the same
    /// direction. Folded to a literal when the index, both left bounds and
    /// both directions are static; else integer arithmetic on the written
    /// bounds or the 'LEFT of the view and the part, and a conditional on
    /// their 'ASCENDING when a direction is not static. The index type is
    /// an integer type (the caller decides). None when nothing decides the
    /// part's left bound.
    [[nodiscard]] static std::optional<ExpressionId> view_index(const ExpressionId index,
        const ViewIndexRange& view, const ViewIndexRange& part, const ViewIndexNodes& nodes)
    {
        if (const auto value = nodes.literal_value(index); value && !nodes.position
            && view.left && part.left && view.descending && part.descending) {
            const auto distance = *value - *view.left;
            return nodes.literal(
                *view.descending == *part.descending ? *part.left + distance : *part.left - distance);
        }
        // An enumeration index is computed on positions (16.2.2 'POS,
        // 'VAL): a folded bound is known only as a value of the index type.
        const auto position = [&](const ExpressionId id) {
            return nodes.position ? nodes.position(id) : id;
        };
        const auto value = [&](const ExpressionId id) {
            return nodes.value ? nodes.value(id) : id;
        };
        const auto view_left = [&] {
            return view.left && !nodes.position ? nodes.literal(*view.left)
                : view.left_expression ? position(nodes.copy(*view.left_expression))
                                       : position(nodes.view_attribute("'left"));
        };
        const auto part_left = [&] {
            return part.left && !nodes.position ? nodes.literal(*part.left)
                : part.left_expression ? position(nodes.copy(*part.left_expression))
                                       : position(nodes.object_attribute("'left"));
        };
        using Op = support::VhdlOperator;
        const auto shifted = [&](const Op operation, const ExpressionId index_id) {
            return nodes.binary(operation, part_left(),
                nodes.binary(Op::minus, position(index_id), view_left()));
        };
        if (view.descending && part.descending) {
            return value(shifted(*view.descending == *part.descending ? Op::plus : Op::minus,
                nodes.own(index)));
        }
        // Whether both ascend or both descend: a static direction is
        // folded (`alias a : string(1 to v'length) is v` reads only
        // V'ASCENDING), else both 'ASCENDING are compared.
        const auto direction = [&](const std::optional<bool>& descending,
                                   const ExpressionId other) {
            return *descending ? nodes.negation(other) : other;
        };
        const auto same = view.descending
            ? direction(view.descending, nodes.object_attribute("'ascending"))
            : part.descending
            ? direction(part.descending, nodes.view_attribute("'ascending"))
            : nodes.binary(Op::eq, nodes.object_attribute("'ascending"),
                  nodes.view_attribute("'ascending"));
        return value(nodes.conditional(
            same, shifted(Op::plus, nodes.own(index)), shifted(Op::minus, nodes.copy(index))));
    }

    /// Whether `subtype` is index constrained: by its own constraint or by
    /// its type mark (mark_index_constrained).
    [[nodiscard]] bool index_constrained(
        const vhdl::SubtypeIndication& subtype, const unsigned depth) const
    {
        return std::ranges::any_of(subtype.constraints,
                   [](const vhdl::RangeConstraint& range) {
                       return range.kind == vhdl::RangeKind::array_index;
                   })
            || mark_index_constrained(subtype, depth);
    }

    /// 5.3.2.2, 5.4.1, 6.3 (1076-1993 3.2.1.1, 3.3): an index constraint
    /// follows only a type mark of an unconstrained array type or subtype,
    /// or of an access type or subtype whose designated subtype is one (the
    /// constraint then applies to the designated subtype). It is an error
    /// after a type mark of an array subtype already index constrained
    /// (`subtype b8 is b4(7 downto 0)`), of an access type or subtype whose
    /// designated subtype is (`access BIT_VECTOR(3 downto 0)`), or of a
    /// scalar type (`T(0 to 3)`, T an integer or enumeration type). By the
    /// stored results of name analysis; the bounds of a record type mark are
    /// the typing's (12.5).
    void check_index_constraint(const vhdl::SubtypeIndication& indication)
    {
        if (indication.predefined_attribute || !indication.written_type_mark) {
            return;
        }
        const auto index = std::ranges::find_if(indication.constraints,
            [](const vhdl::RangeConstraint& range) {
                return range.kind == vhdl::RangeKind::array_index;
            });
        if (index == indication.constraints.end()) {
            return;
        }
        const auto base = vhdl_base_type_of(design_, indication);
        enum class Mark : std::uint8_t { other, array, access, scalar };
        auto mark = Mark::other;
        // The class of the mark's base type (5.1): a declared integer or
        // floating type is kept as a subtype of its predefined base and has
        // the class its type definition gives.
        auto type_class = TypeClass::none;
        try {
            type_class = Types { design_ }.class_of(base);
        } catch (const std::logic_error&) {
            return;
        }
        switch (type_class) {
        case TypeClass::array:
            mark = Mark::array;
            break;
        case TypeClass::access:
            mark = Mark::access;
            break;
        case TypeClass::enumeration:
        case TypeClass::integer:
        case TypeClass::floating:
        case TypeClass::physical:
            mark = Mark::scalar;
            break;
        default:
            break;
        }
        const auto written = std::string { indication.written_type_mark->text() };
        const auto at = index->source.valid() ? index->source : indication.type_mark.source;
        switch (mark) {
        case Mark::array:
            if (mark_index_constrained(indication, 0U)) {
                error("FSIM-VHDL-TYPE-006",
                    "an index constraint is applied to type mark '" + written
                        + "' of an array subtype that is already index constrained "
                          "(IEEE 1076-2019 5.3.2.2, 6.3)",
                    at);
            }
            return;
        case Mark::access:
            if (mark_index_constrained(indication, 0U)) {
                error("FSIM-VHDL-TYPE-006",
                    "an index constraint is applied to access type mark '" + written
                        + "' whose designated subtype is already constrained (IEEE 1076-2019 "
                          "5.3.2.2, 5.4.1, 6.3)",
                    at);
            }
            return;
        case Mark::scalar:
            error("FSIM-VHDL-TYPE-006",
                "an index constraint is applied to type mark '" + written
                    + "' of a scalar type; only an array type mark takes one "
                      "(IEEE 1076-2019 5.3.2.2, 6.3)",
                at);
            return;
        case Mark::other:
            return;
        }
    }

    void resolve_site(const NameSite& written_at)
    {
        if (written_at.name == nullptr) {
            return;
        }
        NameSite site = written_at;
        site.scope = scope_of_source(written_at, *written_at.name);
        vhdl::Name& name = *site.name;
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
                // A binding names the instance when each of its parts names
                // the instance path's: the label and the top unit's name are
                // VHDL identifiers, spelled as elaboration spells them in
                // the instance path (support::binding_path_part_names: a
                // basic identifier ignoring case, an extended one exactly).
                const std::string_view holder_name = holder == nullptr ? std::string_view { }
                    : holder->kind == vhdl::UnitKind::entity ? std::string_view { holder->name }
                                                              : std::string_view { holder->primary_name };
                // `naming` is the first binding that names it; `named`
                // counts the distinct paths that do (a second binding of one
                // exact path is reported when elaboration starts,
                // FSIM-ELAB-BIND-010, and the first is the one applied).
                const VhdlInstanceBinding* naming { };
                std::size_t named { };
                for (const auto& binding : bound->second) {
                    if (unit_level && binding.parent_is_top
                        && binding.parent == holder_entity
                        && support::binding_path_part_names(
                            binding.label_spelling, site.instance->name, true)
                        && support::binding_path_part_names(
                            binding.parent_spelling, holder_name, true)) {
                        if (naming == nullptr) {
                            naming = &binding;
                            named = 1U;
                        } else if (binding.label_spelling != naming->label_spelling
                            || binding.parent_spelling != naming->parent_spelling) {
                            ++named;
                        }
                    }
                }
                if (named > 1U) {
                    // Two bindings (paths differing only in case) name this
                    // one instance: elaboration reports the duplicate
                    // (FSIM-ELAB-BIND-010) and elaborates no target for it,
                    // so analysis decides nothing from either binding and
                    // leaves the entity aspect unresolved.
                    return;
                }
                if (naming != nullptr
                    && naming->target != VhdlInstanceBinding::Target::none) {
                    bind_retargeted_instance(site, *naming);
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
            // 12.4: a use clause of a declarative part is resolved where it
            // is written, in the innermost region holding its text (a block,
            // process or subprogram, or a package declared there, whose
            // declarations it may name), as the regions place it (12.1).
            NameSite at_clause = site;
            if (const auto* unit = design_.vhdl_scope_unit(site.scope); unit != nullptr) {
                at_clause.scope = regions_.innermost_scope(*unit, name.source);
            }
            resolve_use(at_clause, name, parts, at);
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
                       return view && view->vhdl != nullptr
                           && view->vhdl->form == vhdl::DeclarationForm::function;
                   }());
            // One declared type or subtype: store() keeps the one
            // non-overloadable candidate as both `selected` and the only
            // overload (12.3).
            const bool declared_mark = copy.analyzed && copy.selected
                && std::ranges::all_of(copy.overloads,
                    [&](const DeclarationId id) { return id == *copy.selected; })
                && [&] {
                       const auto view = design_.find_declaration(*copy.selected);
                       using Form = vhdl::DeclarationForm;
                       return view && view->vhdl != nullptr
                           && (view->vhdl->form == Form::type
                               || view->vhdl->form == Form::subtype);
                   }();
            // One STD.STANDARD type or subtype (BIT, INTEGER, ...) is a type
            // mark too (16.3): the catalog row's kind says so.
            const bool standard_mark = copy.analyzed && !copy.selected
                && copy.overloads.empty()
                && copy.standard != support::StandardDeclaration::none
                && vhdl_standard_catalog()[support::catalog_row(copy.standard)].kind
                    == 't';
            if (functions || declared_mark || standard_mark) {
                name = std::move(copy);
            }
        } else if (site.role == NameRole::aggregate_choice
            || site.role == NameRole::generate_specification) {
            // A record element simple name has no visible declaration of
            // its own: nothing found is no error here (9.3.3.1), and typing
            // makes a record aggregate's element name denote the element.
            // An alternative label as a generate specification (3.4.2) is
            // found by no visibility either.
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
        } else if (site.role == NameRole::attribute_designator) {
            resolve_attribute_designator(site, name, parts, at);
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
    /// When the binding names a VHDL entity, the instance's formals are that
    /// entity's and the actual of each formal generic subprogram its generic
    /// map leaves to a box default is decided here, at the instantiation
    /// (6.5.6.2: the subprogram with the formal's designator visible there
    /// whose profile conforms), exactly as for an instance of that entity
    /// (resolve_formals, bind_instance_subprograms). `binding` is the one
    /// binding that names the instance (resolve_site decides nothing when
    /// two do). A `sv:` or `systemc:` target is no VHDL entity and decides
    /// nothing.
    void bind_retargeted_instance(const NameSite& site,
        const VhdlInstanceBinding& binding)
    {
        auto& instance = *site.instance;
        const auto* const unit = regions_.unit_of(site.scope);
        const auto entity = binding_entity(binding, unit);
        if (support::trace_enabled(support::TraceChannel::vhdl_box_default)) {
            const auto view = entity ? design_.find_unit(*entity) : std::nullopt;
            support::trace(support::TraceChannel::vhdl_box_default,
                trace_location(design_.semantics, instance.source),
                "instance '" + instance.name + "' is retargeted by the project binding '"
                    + binding.parent_spelling + '.' + binding.label_spelling + "': "
                    + (binding.target != VhdlInstanceBinding::Target::vhdl
                              ? std::string { "a non-VHDL target decides nothing at analysis" }
                          : view && view->vhdl != nullptr
                          ? "its formals and box defaults are those of entity '"
                              + view->vhdl->name + "'"
                          : std::string { "the target names no one known entity; nothing decided" }));
        }
        if (!entity) {
            return;
        }
        Resolution bound;
        bound.status = Visibility::found;
        bound.units = { *entity };
        resolve_formals(instance, bound);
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
                    retire_formal_conversion_calls(association);
                    continue;
                }
                association.formal_conversion = ports
                    && mark_formal_conversion(association,
                        [&](const support::SymbolId symbol) {
                            return formal_named(symbol, true);
                        });
            }
        };
        bind(binding.generic_map, false);
        bind(binding.port_map, true);
    }

    // 6.5.7.1: `f(s) => d` parses as the individual-association group of a
    // formal `f`; when `f` is no formal of the target, the group converts
    // ports if each element's choice is the simple name of an out, inout or
    // buffer port (`port_named` finds the target's port by its symbol: an
    // entity's, a component's or a block's). Then the association is
    // marked, and each choice and the operand of its call
    // (Association::formal_conversion_calls) are bound to their port.
    // Returns whether it converts.
    template <typename PortNamed>
    bool mark_formal_conversion(vhdl::Association& association, const PortNamed& port_named)
    {
        if (formal_conversion_marked(association, port_named)) {
            return true;
        }
        retire_formal_conversion_calls(association);
        return false;
    }

    // The calls `f(s)` the front end built for a port map group that may be
    // a formal conversion (Association::formal_conversion_calls), once
    // analysis has decided the group is not one: the formal names a port
    // and the group selects its subelements or slices (6.5.7.1), or `f`
    // converts no port of the target. Those calls and their operands are no
    // expressions of the design: they become invalid expressions without a
    // name, which no later phase resolves, types, validates or lowers.
    void retire_formal_conversion_calls(vhdl::Association& association)
    {
        auto& expressions = design_.vhdl_hir.mutable_expressions();
        std::vector<ExpressionId> pending = association.formal_conversion_calls;
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            const auto* const found = design_.vhdl_hir.find_expression(id);
            if (found == nullptr) {
                continue;
            }
            auto& expression = expressions[static_cast<std::size_t>(
                found - design_.vhdl_hir.expressions().data())];
            pending.insert(pending.end(), expression.operands.begin(),
                expression.operands.end());
            expression.kind = vhdl::ExpressionKind::invalid;
            expression.referenced_name.reset();
            expression.operands.clear();
        }
        association.formal_conversion_calls.clear();
    }

    template <typename PortNamed>
    bool formal_conversion_marked(vhdl::Association& association, const PortNamed& port_named)
    {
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
        // The port a simple-name expression names.
        const auto port_expression = [&](const ExpressionId id) -> const vhdl::Declaration* {
            const auto* const found = design_.vhdl_hir.find_expression(id);
            if (found == nullptr || found->kind != vhdl::ExpressionKind::name
                || !found->referenced_name || !found->operands.empty()) {
                return nullptr;
            }
            const auto parts = selected_parts(*found->referenced_name);
            return parts.size() == 1U ? port_named(parts.front()) : nullptr;
        };
        std::vector<std::pair<ExpressionId, const vhdl::Declaration*>> bound;
        for (std::size_t index { }; index < group->associations.size(); ++index) {
            const auto& element = group->associations[index];
            if (element.choices.size() != 1U) {
                return false;
            }
            const auto* const port = port_expression(element.choices.front());
            if (port == nullptr
                || (port->direction != vhdl::Direction::output
                    && port->direction != vhdl::Direction::inout
                    && port->direction != vhdl::Direction::buffer)) {
                return false;
            }
            bound.emplace_back(element.choices.front(), port);
            const auto* const call = design_.vhdl_hir.find_expression(
                association.formal_conversion_calls[index]);
            if (call != nullptr && call->operands.size() == 1U
                && port_expression(call->operands.front()) == port) {
                bound.emplace_back(call->operands.front(), port);
            }
        }
        for (const auto& [id, port] : bound) {
            const auto* const found = design_.vhdl_hir.find_expression(id);
            auto& expression = design_.vhdl_hir.mutable_expressions()
                [static_cast<std::size_t>(found - design_.vhdl_hir.expressions().data())];
            expression.referenced_name->selected = port->id;
            expression.referenced_name->overloads.clear();
            expression.referenced_name->analyzed = true;
        }
        return true;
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
    // `p` whose element choices the parser grouped (6.5.7.1); a group
    // under a name `f` that is no formal is a formal conversion `f(s) => d`
    // when its choices name out, inout or buffer ports
    // (mark_formal_conversion).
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
                        && declaration_symbol(*view->vhdl) == parts.front()) {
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
                    // `f(s) => d`: `f` converts the port `s` (6.5.7.1).
                    association.formal_conversion = ports
                        && mark_formal_conversion(association,
                            [&](const support::SymbolId symbol) -> const vhdl::Declaration* {
                                const vhdl::Declaration* port = nullptr;
                                const auto take = [&](const DeclarationId id) {
                                    const auto view = design_.find_declaration(id);
                                    if (port == nullptr && view && view->vhdl != nullptr
                                        && view->vhdl->form == Form::port
                                        && declaration_symbol(*view->vhdl) == symbol) {
                                        port = view->vhdl;
                                    }
                                };
                                if (component != nullptr) {
                                    for (const auto id : component->ports) {
                                        take(id);
                                    }
                                } else if (const auto declared
                                    = entity->declared.find(symbol.index());
                                    declared != entity->declared.end()) {
                                    for (const auto id : declared->second) {
                                        take(id);
                                    }
                                }
                                return port;
                            });
                    continue;
                }
                // The rest of a selected formal (`outer.a`) is an element
                // selected by type (8.3).
                association.formal->selected = *found;
                association.formal->overloads.clear();
                association.formal->analyzed = true;
                retire_formal_conversion_calls(association);
            }
        };
        bind(instance.generic_map, false);
        bind(instance.port_map, true);
        // Its port groups' element choices are resolved after typing, on
        // the record types analysis decided (resolve_formal_subelements).
        port_group_instances_.push_back(instance.id);
        // The generic clause in declaration order (positional association,
        // 6.5.7.1), kept when it declares a formal generic subprogram or
        // type.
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
        // Bound when it declares a formal generic subprogram (its actual is
        // decided here) or a formal generic type (its actual is a subtype
        // indication checked here, 6.5.7.2).
        const bool bound_formals = std::ranges::any_of(generics, [&](const DeclarationId id) {
            const auto view = design_.find_declaration(id);
            return view && view->vhdl != nullptr
                && (view->vhdl->form == Form::generic_function
                    || view->vhdl->form == Form::generic_procedure
                    || view->vhdl->form == Form::generic_type);
        });
        if (bound_formals) {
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
            const auto scope = found->scope;
            const auto source = found->source;
            const auto origin = found->origin;
            {
                const auto& instance = *found;
                const GenericMapSite site { instance.generic_map, instance.name,
                    instance.scope, instance.source, false, false };
                if (!bind_generic_map(site, formals, actuals, &bound)) {
                    continue;
                }
            }
            store_map_subprograms(
                [&]() -> std::vector<vhdl::Association>& {
                    return design_.vhdl_hir.mutable_instances()[position].generic_map;
                },
                formals, actuals, bound, scope, source, origin);
        }
        instance_generics_.clear();
    }

    /// The decided actuals of the formal generic subprograms of a generic
    /// map (gate BD2 K4 C4b; `actuals` and `bound` from bind_generic_map
    /// over `formals`), stored in the map `map_of()` gives: an associated
    /// actual on its expression (resolved_declaration, resolved_standard or
    /// predefined_operation); a default (6.5.6.2: the formal unassociated or
    /// associated with open) as an `implied` association of the formal
    /// whose expression, written at `scope`/`source`, carries it. An actual
    /// nothing fits stays undecided (its error is elaboration's).
    template <typename MapOf>
    void store_map_subprograms(const MapOf& map_of,
        const std::span<const vhdl::Declaration* const> formals,
        const std::span<const VhdlGenericActual> actuals,
        const std::span<const std::optional<std::size_t>> bound, const ScopeId scope,
        const SourceSpanId source, const OriginId origin)
    {
        using Form = vhdl::DeclarationForm;
        // A formal of this generic clause is never its own map's actual: the
        // actuals are read where the map is written, outside the region of
        // the formals (6.5.7.2; a block header's in the enclosing region,
        // 11.2). Such a choice stays undecided.
        std::unordered_set<std::uint32_t> own_formals;
        for (const auto* const formal : formals) {
            own_formals.insert(formal->id.value());
        }
        for (std::size_t index { }; index < formals.size() && index < actuals.size()
             && index < bound.size(); ++index) {
            const auto& formal = *formals[index];
            const auto& actual = actuals[index];
            if ((formal.form != Form::generic_function && formal.form != Form::generic_procedure)
                || (!actual.subprogram
                    && actual.subprogram_standard == support::StandardDeclaration::none
                    && actual.subprogram_operation == vhdl::PredefinedOperation::none)
                || (actual.subprogram && own_formals.contains(actual.subprogram->value()))) {
                continue;
            }
            auto* association = bound[index] ? &map_of()[*bound[index]] : nullptr;
            if (association != nullptr && association->kind == vhdl::AssociationKind::expression
                && association->expression) {
                store_subprogram_actual(*association->expression, actual);
                continue;
            }
            // The default (6.5.6.2): an implied association of the formal.
            const auto expression
                = implied_subprogram_actual(scope, source, origin, formal, actual);
            auto& map = map_of();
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
            implied.source = source;
            map.push_back(std::move(implied));
        }
    }

    /// 11.2, 6.5.6.2, 6.5.7.2 (gate BD2 K4): the actual of each formal
    /// generic subprogram of a block header, decided like an instance's
    /// (bind_instance_subprograms) against the block's generic clause and
    /// stored the same way (store_map_subprograms), so elaboration reads
    /// the stored result. The actuals of a block header are evaluated in
    /// the context of the enclosing declarative region (11.2), so a box
    /// default is the subprogram directly visible there at the block
    /// statement, not one of the block's own declarations (its formal
    /// generics and declarative items); an implied association's expression
    /// is written in that region.
    void bind_block_subprograms(const std::vector<UnitId>& units)
    {
        using Form = vhdl::DeclarationForm;
        for (auto* const region : block_regions(units)) {
            if (regions_.instance_copy(region->scope)) {
                continue;
            }
            const auto* const own = regions_.find(region->scope);
            if (own == nullptr || !own->enclosing) {
                continue;
            }
            // The block's generic clause in declaration order (positional
            // association, 6.5.7.1).
            std::vector<const vhdl::Declaration*> formals;
            bool bound_formals { };
            for (const auto id : region->declarations) {
                const auto* const declaration = design_.vhdl_hir.find_declaration(id);
                if (declaration == nullptr || declaration->scope != region->scope
                    || !vhdl::is_generic_formal(declaration->form)) {
                    continue;
                }
                // A formal generic type's actual is a subtype indication
                // checked by the binder (6.5.7.2).
                bound_formals = bound_formals || declaration->form == Form::generic_function
                    || declaration->form == Form::generic_procedure
                    || declaration->form == Form::generic_type;
                formals.push_back(declaration);
            }
            if (!bound_formals) {
                continue;
            }
            const auto enclosing = *own->enclosing;
            std::vector<VhdlGenericActual> actuals;
            std::vector<std::optional<std::size_t>> bound;
            const GenericMapSite site { region->generic_map, region->label, enclosing,
                region->source, false, false, true };
            if (!bind_generic_map(site, formals, actuals, &bound)) {
                continue;
            }
            store_map_subprograms(
                [region]() -> std::vector<vhdl::Association>& { return region->generic_map; },
                formals, actuals, bound, enclosing, region->source, region->origin);
        }
    }

    /// The configuration specifications (7.3.1) of one declarative part,
    /// by the component declaration they name (its id value): the labels of
    /// their instantiation lists (by symbol, 15.4) and whether one is
    /// `others` or `all`.
    struct SpecifiedComponent {
        std::unordered_set<std::uint32_t> labels;
        bool every { };
    };
    using SpecifiedComponents = std::unordered_map<std::uint32_t, SpecifiedComponent>;

    static void note_specification(
        SpecifiedComponents& specified, const vhdl::ComponentConfiguration& item)
    {
        if (!item.component.analyzed || !item.component.selected) {
            return;
        }
        auto& entry = specified[item.component.selected->value()];
        if (item.selection != vhdl::InstanceSelection::labels) {
            entry.every = true;
            return;
        }
        for (const auto& label : item.labels) {
            entry.labels.insert(support::vhdl_symbol(label).index());
        }
    }

    /// Whether a configuration specification of `specified` may already
    /// bind an instance `item` denotes (7.3.1, 7.3.2.1): the binding
    /// indication of `item` is then an incremental binding indication over
    /// that primary binding indication.
    [[nodiscard]] static bool specified_before(
        const SpecifiedComponents& specified, const vhdl::ComponentConfiguration& item)
    {
        if (!item.component.analyzed || !item.component.selected) {
            return false;
        }
        const auto found = specified.find(item.component.selected->value());
        if (found == specified.end()) {
            return false;
        }
        if (found->second.every || item.selection != vhdl::InstanceSelection::labels) {
            return true;
        }
        return std::ranges::any_of(item.labels, [&](const std::string& label) {
            return found->second.labels.contains(support::vhdl_symbol(label).index());
        });
    }

    /// 7.3.2, 6.5.6.2, 6.5.7.2 (gate BD2 K4): the actual of each formal
    /// generic subprogram of the entity an explicit binding indication
    /// (`use entity e(a) generic map (...)`) binds, decided like an
    /// instance's (bind_instance_subprograms) and stored the same way on the
    /// binding indication's generic map; elaboration composes that map with
    /// the instance's (7.3.2.2) and reads the stored result.
    ///
    /// The generic association list of the entity's formals is the binding
    /// indication's generic map, so an associated actual is the name written
    /// there and a box default is the subprogram directly visible at the
    /// binding indication (6.5.6.2): in the architecture for a
    /// configuration specification; in a configuration declaration with the
    /// declarations visible at the end of the configured block's
    /// declarative part (3.4.2, 12.3; Lookup::visible). An actual that names
    /// a local of the component (12.3 k) is that local, whose actual the
    /// instance's own map decided.
    ///
    /// An incremental binding indication (7.3.2.1: a component
    /// configuration of an instance a configuration specification already
    /// binds) rebinds only generic constants and ports: its map decides no
    /// generic subprogram and none of its defaults applies (the primary
    /// binding indication's actuals stand; NOTE 3 of 7.3.2.1). A binding
    /// indication without a generic map aspect (the default generic map
    /// aspect of 7.3.3 applies) or whose entity aspect names a configuration
    /// is left as it is.
    void bind_binding_subprograms(const std::vector<UnitId>& units)
    {
        // The configuration specifications of each architecture a block
        // configuration of a configuration declaration configures.
        std::unordered_map<std::uint32_t, SpecifiedComponents> architectures;
        const auto specifications = [&](const ScopeId block) -> const SpecifiedComponents* {
            const auto* const unit = regions_.unit_of(block);
            if (unit == nullptr || unit->kind != vhdl::UnitKind::architecture
                || unit->scope != block) {
                return nullptr;
            }
            auto [entry, inserted] = architectures.try_emplace(unit->id.value());
            if (inserted) {
                for (const auto& item : unit->component_configurations) {
                    note_specification(entry->second, item);
                }
            }
            return &entry->second;
        };
        for (const auto unit_id : units) {
            const auto view = design_.find_unit(unit_id);
            const auto* const found = view ? view->vhdl : nullptr;
            if (found == nullptr || !found->scope.valid()
                || (found->component_configurations.empty() && !found->configuration)) {
                continue;
            }
            const auto position
                = static_cast<std::size_t>(found - design_.vhdl_hir.units().data());
            if (position >= design_.vhdl_hir.units().size()) {
                continue;
            }
            auto& unit = design_.vhdl_hir.mutable_units()[position];
            if (unit.kind == vhdl::UnitKind::architecture) {
                // A configuration specification for a label an earlier one
                // bound is an incremental binding indication (7.3.1).
                SpecifiedComponents earlier;
                for (auto& item : unit.component_configurations) {
                    if (!specified_before(earlier, item)) {
                        bind_binding(unit, item);
                    }
                    note_specification(earlier, item);
                }
            } else if (unit.kind == vhdl::UnitKind::configuration && unit.configuration) {
                vhdl::for_each_component_configuration(unit,
                    [&](const std::uint32_t, vhdl::ComponentConfiguration& item) {
                        const auto* const configured
                            = regions_.configured_block(unit.id, regions_.begin(item.source));
                        const auto* const specified
                            = configured != nullptr ? specifications(configured->block) : nullptr;
                        if (specified == nullptr || !specified_before(*specified, item)) {
                            bind_binding(unit, item);
                        }
                    });
            }
        }
    }

    /// One primary binding indication of `unit` (bind_binding_subprograms).
    void bind_binding(const vhdl::Unit& unit, vhdl::ComponentConfiguration& item)
    {
        using Form = vhdl::DeclarationForm;
        auto& binding = item.binding;
        if (binding.kind != vhdl::BindingKind::entity || binding.entity.text().empty()
            || binding.generic_map.empty()) {
            return;
        }
        const auto denotation
            = lookup_.denote_name(binding.entity, unit.scope, regions_.end(binding.source));
        const auto entity = denotation.kind == Denotation::Kind::unit
            ? regions_.unit_scope(denotation.unit)
            : std::nullopt;
        const auto* const entity_unit = entity ? regions_.unit_of(*entity) : nullptr;
        if (entity_unit == nullptr || entity_unit->kind != vhdl::UnitKind::entity) {
            return;
        }
        // The entity's generic clause in declaration order (positional
        // association, 6.5.7.1).
        std::vector<const vhdl::Declaration*> formals;
        bool bound_formals { };
        if (const auto members = design_.vhdl_declarations_in_scope(*entity)) {
            for (const auto id : *members) {
                const auto* const declaration = design_.vhdl_hir.find_declaration(id);
                if (declaration == nullptr || declaration->scope != *entity
                    || !vhdl::is_generic_formal(declaration->form)) {
                    continue;
                }
                // A formal generic type's actual is a subtype indication
                // checked by the binder (6.5.7.2).
                bound_formals = bound_formals || declaration->form == Form::generic_function
                    || declaration->form == Form::generic_procedure
                    || declaration->form == Form::generic_type;
                formals.push_back(declaration);
            }
        }
        if (!bound_formals) {
            return;
        }
        const auto source = binding.source.valid() ? binding.source : item.source;
        std::vector<VhdlGenericActual> actuals;
        std::vector<std::optional<std::size_t>> bound;
        const GenericMapSite site { binding.generic_map, unit.name, unit.scope, source, false,
            false };
        if (!bind_generic_map(site, formals, actuals, &bound)) {
            return;
        }
        store_map_subprograms(
            [&binding]() -> std::vector<vhdl::Association>& { return binding.generic_map; },
            formals, actuals, bound, unit.scope, source, unit.origin);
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
    [[nodiscard]] ExpressionId implied_subprogram_actual(const ScopeId scope,
        const SourceSpanId source, const OriginId origin, const vhdl::Declaration& formal,
        const VhdlGenericActual& actual)
    {
        vhdl::Expression expression;
        expression.id = design_.semantics.add_expression_identity(scope, source, origin);
        expression.scope = scope;
        expression.source = source;
        expression.origin = origin;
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
                        // By the element's lexical identity (15.4.3).
                        entry->second.emplace(
                            record->record_elements[index].symbol.index(), index);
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
    /// block declares stays unanalyzed. A positional association's formal
    /// is the port at its position (block_port_formals).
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
                    ports.try_emplace(declaration_symbol(*view->vhdl).index(), id);
                } else if (vhdl::is_generic_formal(view->vhdl->form)) {
                    generics.try_emplace(declaration_symbol(*view->vhdl).index(), id);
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
                        // `f(s) => d`: `f` converts the block's port `s`
                        // (6.5.7.1).
                        association.formal_conversion = &clause == &ports
                            && mark_formal_conversion(association,
                                [&](const support::SymbolId symbol)
                                    -> const vhdl::Declaration* {
                                    const auto port = ports.find(symbol.index());
                                    return port == ports.end()
                                        ? nullptr
                                        : design_.vhdl_hir.find_declaration(port->second);
                                });
                        continue;
                    }
                    association.formal->selected = found->second;
                    association.formal->overloads.clear();
                    association.formal->analyzed = true;
                    retire_formal_conversion_calls(association);
                }
            };
            bind(region->generic_map, generics);
            bind(region->port_map, ports);
        }
    }

    /// IEEE 1076-2019 6.5.7.1, 11.2: the port each association of the port
    /// map of `block` associates, parallel to its port map: a named formal
    /// is the port resolve_block_formals stored for a formal designator
    /// that is the port's simple name; a positional association (one
    /// before any named association) associates the port at its position
    /// among the block's port declarations. None for a formal that selects
    /// a part of a port, one no port declares, or a surplus positional
    /// actual.
    [[nodiscard]] std::vector<std::optional<DeclarationId>> block_port_formals(
        const vhdl::GenerateRegion& block)
    {
        std::vector<DeclarationId> ports;
        for (const auto id : block.declarations) {
            const auto view = design_.find_declaration(id);
            if (view && view->vhdl != nullptr && view->vhdl->scope == block.scope
                && view->vhdl->form == vhdl::DeclarationForm::port) {
                ports.push_back(id);
            }
        }
        std::vector<std::optional<DeclarationId>> formals(block.port_map.size());
        std::size_t position { };
        bool named { };
        for (std::size_t index { }; index < block.port_map.size(); ++index) {
            const auto& association = block.port_map[index];
            if (association.formal) {
                named = true;
                if (association.formal->analyzed && association.formal->selected
                    && selected_parts(*association.formal).size() == 1U) {
                    formals[index] = association.formal->selected;
                }
            } else if (!named && position < ports.size()) {
                formals[index] = ports[position++];
            }
        }
        return formals;
    }

    /// IEEE 1076-2019 6.5.7.1, 8.3: in the group of the individual
    /// associations `f.e => a` of a block's record port f (the parser's
    /// aggregate marked vhdl_formal_subelements), each choice is the simple
    /// name of an element of f's record type, resolved by that type, not by
    /// visibility: the element whose identifier is the choice's (15.4). Its
    /// position is stored (AggregateAssociation::record_element, gate BD2
    /// K3), and the choices of a nested group (`f.e.g => a`) by the record
    /// type of element e. Elaboration routes the parts by these positions.
    /// The same holds for the port maps of the component and entity
    /// instantiations (11.7.1; formals bound by resolve_formals) and of the
    /// binding indications of configuration specifications and component
    /// configurations (7.3.2, 3.4.3; formals bound by
    /// resolve_binding_formals): every group whose formal resolved.
    void resolve_formal_subelements(const std::vector<UnitId>& units)
    {
        std::unordered_map<std::uint32_t, std::unordered_map<std::uint32_t, std::uint32_t>>
            record_positions;
        const auto port_map = [&](const std::vector<vhdl::Association>& map) {
            for (const auto& association : map) {
                if (!association.formal || !association.formal->analyzed
                    || !association.formal->selected || !association.expression
                    || association.formal_conversion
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
        };
        for (auto* const region : block_regions(units)) {
            port_map(region->port_map);
        }
        for (const auto id : port_group_instances_) {
            if (const auto* const instance = design_.vhdl_hir.find_instance(id)) {
                port_map(instance->port_map);
            }
        }
        port_group_instances_.clear();
        for (const auto unit_id : units) {
            const auto view = design_.find_unit(unit_id);
            if (!view || view->vhdl == nullptr) {
                continue;
            }
            vhdl::for_each_component_configuration(*view->vhdl,
                [&](const std::uint32_t, const vhdl::ComponentConfiguration& item) {
                    port_map(item.binding.port_map);
                    drop_conversion_candidates(item.binding.port_map);
                });
        }
    }

    /// IEEE 1076-2019 6.5.7.1: the front end makes the same group of a
    /// formal part `f.e =>`, `f(i) =>` and of a formal conversion
    /// `f(s) =>` in a binding indication, with a candidate call `f(s)` per
    /// group element (Association::formal_conversion_calls). When analysis
    /// bound f to a formal of the entity (resolve_binding_formals) the
    /// association converts nothing and the candidate calls are part of no
    /// expression: their names denote nothing (analyzed, no declaration),
    /// so no later reader of the unit takes them for unresolved names.
    void drop_conversion_candidates(const std::vector<vhdl::Association>& map)
    {
        auto& hir = design_.vhdl_hir;
        for (const auto& association : map) {
            if (association.formal_conversion || !association.formal
                || !association.formal->analyzed || !association.formal->selected) {
                continue;
            }
            for (const auto id : association.formal_conversion_calls) {
                const auto view = design_.find_expression(id);
                if (!view || view->vhdl == nullptr || !view->vhdl->referenced_name) {
                    continue;
                }
                const auto position
                    = static_cast<std::size_t>(view->vhdl - hir.expressions().data());
                auto& name = *hir.mutable_expressions()[position].referenced_name;
                name.selected.reset();
                name.overloads.clear();
                name.analyzed = true;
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
                // By the element's lexical identity (15.4.3).
                entry->second.emplace(record.record_elements[index].symbol.index(), index);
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
            trace_lookup(name, resolution, 1U);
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
                trace_lookup(name, resolution, i + 1U);
                error("FSIM-VHDL-NAME-003",
                    "'" + prefix_text(name, i) + "' has no member '"
                        + part_text(name, i) + "'",
                    name.source);
                return;
            }
            if (!check(resolution, name, part_text(name, i))) {
                trace_lookup(name, resolution, i + 1U);
                return;
            }
            denotation = lookup_.denote(resolution);
        }
        store(name, resolution);
        trace_lookup(name, resolution, denoted_parts);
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
        // The simple name of a visible library (13.2; `alias l is work;`,
        // 6.6.2: a library is a named entity): no declaration; the library
        // is stored, WORK as the working library of the unit the name is
        // written in, which it denotes there (13.2), so that a name
        // selected through an alias of it elsewhere denotes the same one.
        if (parts.size() == 1U && denotation.kind == Denotation::Kind::library
            && resolution.status != Visibility::found) {
            name.analyzed = false;
            name.selected.reset();
            name.overloads.clear();
            name.entity = vhdl::NameEntity::library;
            name.entity_library = denotation.library;
            if (name.entity_library == support::vhdl_symbol("work")) {
                if (const auto* const unit = regions_.unit_of(site.scope)) {
                    name.entity_library = regions_.library_of(*unit);
                }
            }
        }
    }

    /// vhdl-lookup: what an ordinary name resolves to by visibility (12.3,
    /// 12.4), its first `parts` parts looked up: the status, the counts of
    /// each kind of candidate and, for one declaration, where it is
    /// declared.
    void trace_lookup(const vhdl::Name& name, const Resolution& resolution,
        const std::size_t parts) const
    {
        if (!support::trace_enabled(support::TraceChannel::vhdl_lookup)) {
            return;
        }
        std::string text = "'" + std::string { name.text() } + "' ("
            + std::to_string(parts) + " part" + (parts == 1U ? "" : "s") + " looked up) -> ";
        text += resolution.status == Visibility::found ? "found"
            : resolution.status == Visibility::ambiguous ? "ambiguous"
                                                          : "not found";
        text += ": " + std::to_string(resolution.candidates.size()) + " declarations, "
            + std::to_string(resolution.standard.size()) + " STANDARD, "
            + std::to_string(resolution.implicit.size()) + " implicit, "
            + std::to_string(resolution.units.size()) + " units";
        if (resolution.standard_package) {
            text += ", STD.STANDARD";
        }
        if (resolution.served_package.valid()) {
            text += ", served package";
        }
        if (resolution.conflicting_uses.size() > 0U) {
            text += ", " + std::to_string(resolution.conflicting_uses.size())
                + " conflicting use clauses";
        }
        if (resolution.candidates.size() == 1U) {
            if (const auto* const declaration
                = design_.vhdl_hir.find_declaration(resolution.candidates.front());
                declaration != nullptr) {
                text += "; '" + declaration->name + "' declared at "
                    + trace_source_text(design_.semantics, declaration->source);
            }
        }
        support::trace(support::TraceChannel::vhdl_lookup,
            trace_location(design_.semantics, name.source), text);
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

    /// 7.2: the attribute designator of an attribute specification denotes
    /// an attribute declaration visible at the specification (a user one,
    /// or FOREIGN of STD.STANDARD, 16.3); anything else, nothing visible or
    /// an ambiguous name is FSIM-VHDL-SEM-099.
    void resolve_attribute_designator(const NameSite& site, vhdl::Name& name,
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
        if (copy.analyzed
            && ((view != nullptr
                    && view->form == vhdl::DeclarationForm::attribute_declaration)
                || (!copy.selected
                    && copy.standard == support::StandardDeclaration::attribute_foreign))) {
            name = std::move(copy);
            return;
        }
        const std::string designator
            = name.spelling.empty() ? std::string { name.text() } : name.spelling;
        error("FSIM-VHDL-SEM-099",
            checked_status_ == Visibility::ambiguous
                ? "VHDL attribute specification attribute designator '" + designator
                    + "' is visible from multiple packages"
                : "VHDL attribute specification references undeclared attribute '"
                    + designator + "'",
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

    /// 12.4: whether the prefix of a use clause's selected name denotes a
    /// library or a package: a primary package unit (a package declaration
    /// or a design-unit package instantiation, 4.9), a compiler-served
    /// package of STD, a package instance or interface package (6.5.5), a
    /// package declared as a declarative item (4.7), or the package that
    /// encloses the clause. A unit with no HIR here declares nothing that
    /// could be checked and is taken as written.
    [[nodiscard]] bool use_prefix_denotes_package(const Denotation& denotation) const
    {
        using Kind = Denotation::Kind;
        switch (denotation.kind) {
        case Kind::library:
        case Kind::standard_package:
        case Kind::served_package:
            return true;
        case Kind::unit: {
            if (!denotation.unit.valid()) {
                return true;
            }
            const auto view = design_.find_unit(denotation.unit);
            if (!view || view->vhdl == nullptr) {
                return true;
            }
            return view->vhdl->kind == vhdl::UnitKind::package
                && view->vhdl->primary_name.empty();
        }
        case Kind::region: {
            if (denotation.declaration) {
                const auto view = design_.find_declaration(*denotation.declaration);
                if (!view || view->vhdl == nullptr) {
                    return false;
                }
                using Form = vhdl::DeclarationForm;
                return view->vhdl->form == Form::package_instance
                    || view->vhdl->form == Form::generic_package
                    || view->vhdl->form == Form::package_declaration;
            }
            // An enclosing named construct: only a package's own region.
            if (!denotation.scope) {
                return false;
            }
            const auto* const unit = regions_.unit_of(*denotation.scope);
            return unit != nullptr && unit->kind == vhdl::UnitKind::package
                && unit->primary_name.empty()
                && regions_.unit_scope(unit->id) == denotation.scope;
        }
        case Kind::object:
        case Kind::none:
            return false;
        }
        return false;
    }

    /// Whether `resolution` found one package instance or interface package
    /// declaration (4.9, 6.5.5), which denotes its instance even where the
    /// denotation names the template's region (Lookup::template_of).
    [[nodiscard]] bool instance_resolution(const Resolution& resolution) const
    {
        if (resolution.status != Visibility::found || resolution.candidates.size() != 1U) {
            return false;
        }
        const auto* const declaration
            = design_.vhdl_hir.find_declaration(resolution.candidates.front());
        return declaration != nullptr
            && (declaration->form == vhdl::DeclarationForm::package_instance
                || declaration->form == vhdl::DeclarationForm::generic_package);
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
            // 12.4: what a use clause's selected name identifies is
            // contained within the package or library its prefix denotes;
            // a prefix denoting an uninstantiated package is an error.
            if (!use_prefix_denotes_package(denotation)) {
                error("FSIM-VHDL-NAME-005",
                    "the prefix '" + prefix_text(name, i)
                        + "' of a selected name in a use clause denotes neither a library "
                          "nor a package (IEEE 1076-2019 12.4)",
                    name.source);
                return;
            }
            if (!instance_resolution(resolution) && lookup_.template_region(denotation)) {
                error("FSIM-VHDL-NAME-005",
                    "the prefix '" + prefix_text(name, i)
                        + "' of a selected name in a use clause denotes an uninstantiated "
                          "package (IEEE 1076-2019 12.4)",
                    name.source);
                return;
            }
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
    /// The generic clause (in order) of the entity or component each
    /// instantiation of the analyzed units names, when it declares a formal
    /// generic subprogram (bound after typing, C4b).
    std::vector<std::pair<InstanceId, std::vector<DeclarationId>>> instance_generics_;
    /// The instances whose formals resolve_formals bound, for
    /// resolve_formal_subelements.
    std::vector<InstanceId> port_group_instances_;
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
    /// record_element_type: the position of each element of a record type
    /// (by the TypeDefinition id), by its simple name's symbol, made once
    /// per record type.
    mutable std::unordered_map<std::uint32_t, std::unordered_map<std::uint32_t, std::uint32_t>>
        record_element_positions_;
};

} // namespace

VhdlInstanceBinding vhdl_instance_binding(
    const std::string_view instance, const std::optional<std::string_view> target)
{
    VhdlInstanceBinding result;
    // The parts as every user of a binding path splits them
    // (support::split_binding_path).
    const auto parts = support::split_binding_path(instance);
    result.label_spelling = std::string { parts.back() };
    result.label = support::vhdl_symbol(result.label_spelling);
    if (parts.size() > 1U) {
        result.parent_spelling = std::string { parts[parts.size() - 2U] };
        result.parent = support::vhdl_symbol(result.parent_spelling);
        result.parent_is_top = parts.size() == 2U;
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
