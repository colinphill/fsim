// SPDX-License-Identifier: Apache-2.0
// Compile-time VHDL expression typing (gate BD build D4): the overload
// resolution of every complete context (IEEE 1076-2019 12.5) over the
// operand and operator rules of 9.3 and 9.2, on the names that name analysis
// resolved (compiled_design_vhdl_analysis*.cpp).
//
// Each node first gets every interpretation its operands allow (bottom up:
// a type and what the node is, with the type each operand must then have);
// each complete context then selects the one interpretation its own
// context allows (top down) and stores it. An interpretation's cost counts
// the implicit conversions of universal operands it needs (9.3.6): one is
// legal only when no interpretation needs fewer.
#include "compiled_design_vhdl_typing_internal.hpp"

#include "fsim/project/project.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/semantic/vhdl_interface_package_map.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "compiled_design_vhdl_instantiation.hpp"
#include "fsim/semantic/vhdl_standard_catalog.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/support/expression_marker.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/semantic/trace_location.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <source_location>
#include <map>
#include <set>
#include <tuple>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <optional>
#include <stdexcept>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::semantic::vhdl_names {
namespace {

using vhdl::Expression;
using vhdl::ExpressionKind;
using vhdl::Interpretation;
using Marker = support::ExpressionMarker;

/// The type of a literal, aggregate, null or allocator, which only its
/// context decides (9.3.2, 9.3.3, 9.3.7).
enum class Pseudo : std::uint8_t { none, string, aggregate, null_value, allocator };

/// One interpretation of a node.
struct Meaning {
    Type type;
    Pseudo pseudo { Pseudo::none };
    /// allocator: the designated base type.
    Type designated;
    Interpretation kind { Interpretation::none };
    DeclarationId declaration;
    support::StandardDeclaration standard { support::StandardDeclaration::none };
    vhdl::PredefinedOperation operation { vhdl::PredefinedOperation::none };
    std::optional<vhdl::PredefinedAttribute> attribute;
    /// A method of a STD.REFLECTION protected type (2019 16.12): its row of
    /// support::vhdl_reflection_methods (Profile::served_method).
    std::optional<std::uint16_t> served_method;
    std::uint64_t served_receiver_methods { };
    /// The type each operand must have (none: the operand is typed without
    /// a context, or not at all), parallel to the node's operands.
    std::vector<Type> operands;
    /// The position of the formal each operand is associated with in the
    /// callee's formal list (calls; vhdl::no_formal for none).
    std::vector<std::uint32_t> formals;
    /// Parallel to `operands`: for an operand that is an aggregate the
    /// parser made of a conversion formal `F(f) => actual` (4.3.2.2), the
    /// actual inside it, which has the type recorded in `operands`.
    std::vector<ExpressionId> inner;
    /// Parallel to `inner`: the conversion function or type mark F of the
    /// folded conversion formal, as the Name stored on the aggregate.
    std::vector<std::optional<vhdl::Name>> conversions;
    /// The implicit conversions this interpretation and its operands need.
    unsigned cost { };
    /// The node denotes a type or subtype (a type mark), a signal.
    bool type_mark { };
    bool signal { };
    /// The node denotes a range (an attribute 'RANGE, `L to R`).
    bool range { };
    /// A convertible universal operand (9.3.6): a numeric literal, an
    /// attribute, or the division of two values of one physical type; only
    /// such an operand is implicitly converted.
    bool convertible { };
    /// A parameter or index type this pass cannot determine: the node is
    /// not typed (census), rather than letting any operand fit.
    bool open { };
    /// The implicit dereferences of this reading (vhdl::Expression::
    /// implicit_dereferences: bit 0 the prefix, bit i a selected name's
    /// value before part i; 8.1, 8.3).
    std::uint64_t dereferences { };
    /// A selected name of an object: the element position each suffix
    /// selects (vhdl::Name::element_positions); empty when not all found.
    std::vector<std::uint32_t> element_positions;
    /// The count of those suffixes (verify mode checks that a decided
    /// reading stores a position for each, store_element_positions).
    std::size_t element_suffixes { };
    /// The suffixes after the object that are `all` (vhdl::Name::
    /// all_suffixes: bit i the i-th suffix after the object's parts).
    std::uint64_t all_suffixes { };
    /// A selected name read as an object: its parts, and those denoting
    /// the object (vhdl::Name::part_count, object_parts).
    std::uint8_t part_count { };
    std::uint8_t object_parts { };
};

struct Interpretations {
    std::vector<Meaning> list;
    /// The node's form is not typed by this pass (yet): no error.
    bool unmodeled { };
};

/// How well an interpretation of type `have` fits a context of type
/// `want`: 0 not at all, 1 through the implicit conversion of a universal
/// operand (9.3.6), 2 exactly.
[[nodiscard]] int fit_types(const Types& types, const Type& have, const Type& want)
{
    if (!have || !want) {
        return 0;
    }
    if (have == want) {
        return 2;
    }
    if (have.kind == Type::Kind::universal_integer
        && types.class_of(want) == TypeClass::integer) {
        return 1;
    }
    if (have.kind == Type::Kind::universal_real
        && types.class_of(want) == TypeClass::floating) {
        return 1;
    }
    return 0;
}

class Typing {
public:
    // `edition`: the edition of the units typed (Types' canonical target).
    // `written`: the scope a copied node's text is resolved in (7.2;
    // type_vhdl_expressions), or nullptr.
    Typing(CompiledDesign& design, const Regions& regions, const Lookup& lookup,
        diagnostic::Engine& diagnostics, std::string edition,
        const WrittenScope* written = nullptr)
        : design_ { design }
        , regions_ { regions }
        , lookup_ { lookup }
        , diagnostics_ { diagnostics }
        , types_ { regions.design(), std::move(edition) }
        , operations_ { types_ }
        , written_scope_ { written != nullptr && *written ? written : nullptr }
    {
        auto& expressions = design_.vhdl_hir.mutable_expressions();
        for (std::size_t index { }; index < expressions.size(); ++index) {
            expression_index_.emplace(expressions[index].id.value(), index);
        }
        for (const auto& declaration : design_.vhdl_hir.declarations()) {
            if (declaration.callable && declaration.nested_scope) {
                callables_.emplace(declaration.nested_scope->value(), declaration.id);
            }
        }
        for (const auto& type : design_.vhdl_hir.types()) {
            for (const auto& unit : type.physical_units) {
                physical_units_.emplace(unit.declaration.value(), type.id);
            }
        }
        for (const auto& declaration : design_.vhdl_hir.declarations()) {
            scope_declarations_[declaration.scope.value()].push_back(declaration.id);
            // 7.2: the attribute specifications of each declarative region,
            // by the simple name of the attribute they specify (a
            // specification declares no name of the region, 12.3; 12.3 i:
            // an attribute name selects the attribute by that name).
            if (declaration.form == vhdl::DeclarationForm::attribute_specification
                && declaration.attribute && declaration.attribute->designator) {
                const auto& designator = *declaration.attribute->designator;
                const auto parts = selected_parts(designator);
                if (designator.analyzed && parts.size() == 1U
                    && (designator.selected
                        || designator.standard != support::StandardDeclaration::none)) {
                    specifications_[{ declaration.scope.value(), parts.front().index() }]
                        .push_back(declaration.id);
                }
            }
        }
    }

    /// The identity of an attribute: its declaration, or the STD.STANDARD
    /// attribute (FOREIGN, 16.3).
    [[nodiscard]] static std::uint64_t attribute_key(const DeclarationId attribute) noexcept
    {
        return attribute.value();
    }
    [[nodiscard]] static std::uint64_t attribute_key(
        const support::StandardDeclaration attribute) noexcept
    {
        return (std::uint64_t { 1 } << 63U) | static_cast<std::uint64_t>(attribute);
    }

    bool run(const std::span<const UnitId> units)
    {
        for (const auto unit : units) {
            if (unit.valid()) {
                units_.insert(unit.value());
            }
        }
        // 7.2, 8.6: each user-defined attribute name is given the value of
        // the specification decorating the named entity its prefix denotes.
        bind_user_attribute_names();
        // 7.2, 20.2.4: the subprograms and architectures FOREIGN decorates.
        mark_foreign();
        // 7.2: an attribute of a design unit is specified in its own
        // declarative part.
        check_design_unit_specifications();
        // 7.2: the value of a user-defined attribute name is a copy of its
        // specification's expression, which keeps the text positions of the
        // specification: its nodes are typed where that text is written
        // (12.3), as name analysis resolved its names, not in the scope of
        // the use with the specification's positions.
        if (written_scope_ != nullptr) {
            for (const auto position : owned_positions(&CompiledVhdlUnitItems::expressions)) {
                const auto& e = design_.vhdl_hir.expressions()[position];
                if (e.user_attribute_value) {
                    note_copied_value(e);
                }
            }
        }
        // Parameters first (10.10, 11.8): a parameter's type is that of
        // its range, which the statements of its region read. Generate
        // regions, then loops from the outermost in.
        for (const auto& unit : design_.vhdl_hir.units()) {
            if (unit.id.valid() && units_.contains(unit.id.value())) {
                for (const auto& region : unit.generates) {
                    type_generate(region);
                }
            }
        }
        // BD2 E1 R1: the records of the units analyzed here, from the
        // design's per-unit item index, in table order (the order the
        // whole-table walks visited them).
        const auto& statement_table = design_.vhdl_hir.statements();
        const auto statement_items = owned_positions(&CompiledVhdlUnitItems::statements);
        shadow_owned(statement_table, &CompiledVhdlUnitItems::statements,
            [&](const vhdl::Statement& statement) { return owned(statement.scope); },
            [](const vhdl::Statement&) { return true; },
            "compiled_design_vhdl_typing.cpp:Typing::run: statements of the units");
        std::vector<std::pair<std::size_t, const vhdl::Statement*>> loops;
        for (const auto position : statement_items) {
            const auto& statement = statement_table[position];
            if (statement.kind == vhdl::StatementKind::loop && statement.loop_initial
                && statement.nested_scope && !statement.loop_variable.empty()) {
                loops.emplace_back(depth_of(*statement.nested_scope), &statement);
            }
        }
        std::ranges::stable_sort(loops, { }, &std::pair<std::size_t, const vhdl::Statement*>::first);
        for (const auto& [depth, statement] : loops) {
            (void)depth;
            const auto type = statement->loop_range_type
                ? select_marked_bounds(*statement->loop_range_type,
                      *statement->loop_initial, statement->loop_limit)
                : select_bounds(*statement->loop_initial, statement->loop_limit);
            if (!type) {
                continue;
            }
            const auto parameter = support::vhdl_symbol(statement->loop_variable);
            if (const auto found = scope_declarations_.find(statement->nested_scope->value());
                found != scope_declarations_.end()) {
                for (const auto id : found->second) {
                    const auto* candidate = declaration(id);
                    if (candidate != nullptr && declaration_symbol(*candidate) == parameter) {
                        parameter_types_[id.value()] = type;
                        store_parameter_type(*candidate, type);
                    }
                }
            }
        }
        shadow_owned(design_.vhdl_hir.declarations(), &CompiledVhdlUnitItems::declarations,
            [&](const vhdl::Declaration& declaration) { return owned(declaration.scope); },
            [](const vhdl::Declaration&) { return true; },
            "compiled_design_vhdl_typing.cpp:Typing::run: declarations of the units");
        for (const auto position : owned_positions(&CompiledVhdlUnitItems::declarations)) {
            type_declaration(design_.vhdl_hir.declarations()[position]);
            type_alias_target(position);
        }
        shadow_owned(design_.vhdl_hir.types(), &CompiledVhdlUnitItems::types,
            [&](const vhdl::TypeDefinition& type) {
                const auto* owner = design_.vhdl_hir.find_declaration(type.declaration);
                return owner != nullptr && owned(owner->scope);
            },
            [&](const vhdl::TypeDefinition& type) {
                return design_.vhdl_hir.find_declaration(type.declaration) != nullptr;
            },
            "compiled_design_vhdl_typing.cpp:Typing::run: types of the units");
        for (const auto position : owned_positions(&CompiledVhdlUnitItems::types)) {
            const auto& type = design_.vhdl_hir.types()[position];
            const auto* owner = design_.vhdl_hir.find_declaration(type.declaration);
            if (owner != nullptr) {
                type_definition(type, owner->scope);
            }
        }
        for (const auto position : statement_items) {
            type_statement(statement_table[position]);
        }
        // A process's sensitivity list (11.3: each name is a static signal
        // name, 10.2) is typed as a wait statement's sensitivity clause is:
        // an attribute name in it (S'TRANSACTION, S'STABLE) stores its
        // predefined attribute (16.2.4), which lowering reads.
        shadow_owned(design_.vhdl_hir.processes(), &CompiledVhdlUnitItems::processes,
            [&](const vhdl::Process& process) { return owned(process.scope); },
            [](const vhdl::Process&) { return true; },
            "compiled_design_vhdl_typing.cpp:Typing::run: processes of the units");
        for (const auto position : owned_positions(&CompiledVhdlUnitItems::processes)) {
            for (const auto& sensitivity : design_.vhdl_hir.processes()[position].sensitivities) {
                if (sensitivity.expression) {
                    (void)select(*sensitivity.expression, { });
                }
            }
        }
        shadow_owned(design_.vhdl_hir.instances(), &CompiledVhdlUnitItems::instances,
            [&](const vhdl::Instance& instance) { return owned(instance.scope); },
            [](const vhdl::Instance&) { return true; },
            "compiled_design_vhdl_typing.cpp:Typing::run: instances of the units");
        for (const auto position : owned_positions(&CompiledVhdlUnitItems::instances)) {
            type_instance(design_.vhdl_hir.instances()[position]);
        }
        // The binding indications of configuration declarations and
        // configuration specifications (7.3.2).
        for (std::size_t position { }; position < design_.vhdl_hir.units().size(); ++position) {
            const auto& unit = design_.vhdl_hir.units()[position];
            if (unit.id.valid() && units_.contains(unit.id.value())
                && (unit.configuration || !unit.component_configurations.empty())) {
                type_configurations(design_.vhdl_hir.mutable_units()[position]);
            }
        }
        // A design unit that is a package instantiation (4.9).
        for (const auto& unit : design_.vhdl_hir.units()) {
            if (!unit.id.valid() || !unit.package_instance) {
                continue;
            }
            if (const auto scope = regions_.unit_scope(unit.id); scope && owned(*scope)) {
                type_package_map(*unit.package_instance, *scope);
            }
        }
        // A physical literal has the type of its unit whatever its context
        // (5.2.4.1, 9.3.2): one left untyped under an unmodeled parent (a
        // projected package's aggregate, BD2) is typed alone.
        std::vector<ExpressionId> physical;
        shadow_owned(design_.vhdl_hir.expressions(), &CompiledVhdlUnitItems::expressions,
            [&](const Expression& e) { return owned(e.scope); },
            [](const Expression&) { return true; },
            "compiled_design_vhdl_typing.cpp:Typing::run: expressions of the units");
        for (const auto position : owned_positions(&CompiledVhdlUnitItems::expressions)) {
            auto& e = design_.vhdl_hir.mutable_expressions()[position];
            if (e.marker == support::ExpressionMarker::vhdl_physical
                && !typed_.contains(e.id.value())) {
                physical.push_back(e.id);
            }
            // A qualified expression's name is its type mark (9.3.5),
            // whether or not its operand was typed: the name records the
            // mark as analysis resolved it (record_on_name does so for a
            // typed one), so no later phase looks it up by its spelling
            // (gate BD2 K3).
            if (e.marker == support::ExpressionMarker::vhdl_qualified
                && e.referenced_name && !e.referenced_name->analyzed
                && e.qualified_type_mark && e.qualified_type_mark->analyzed) {
                auto& name = *e.referenced_name;
                const auto& mark = *e.qualified_type_mark;
                name.selected = mark.selected;
                name.overloads = mark.overloads;
                name.standard = mark.standard;
                name.selected_parts = mark.selected_parts;
                name.analyzed = true;
            }
        }
        for (const auto id : physical) {
            const auto& found = interpret(id);
            if (!found.unmodeled && found.list.size() == 1U && found.list.front().type) {
                (void)select(id, found.list.front().type);
            }
        }
        census();
        operator_census();
        return !failed_;
    }

private:
    // ---- access ----------------------------------------------------------

    /// The positions, in table order, of the records of one HIR table that
    /// belong to the units this run analyzes (BD2 E1 R1: from the design's
    /// per-unit item index; the same records `owned(scope)` accepted).
    [[nodiscard]] std::vector<std::uint32_t> owned_positions(
        std::vector<std::uint32_t> CompiledVhdlUnitItems::* table) const
    {
        std::vector<std::uint32_t> positions;
        for (const auto unit : units_) {
            const auto* items = design_.vhdl_unit_items(UnitId::from_index(unit));
            if (items == nullptr) {
                continue;
            }
            const auto& listed = items->*table;
            positions.insert(positions.end(), listed.begin(), listed.end());
        }
        std::ranges::sort(positions);
        // A generic-mapped package copy keeps its template's typing (4.9;
        // gate BD2 E3): not owned (see owned()).
        {
            const auto& hir = design_.vhdl_hir;
            const auto copy = [&](const std::uint32_t position) {
                if (table == &CompiledVhdlUnitItems::declarations) {
                    return regions_.instance_copy(hir.declarations()[position].scope);
                }
                if (table == &CompiledVhdlUnitItems::types) {
                    const auto* owner
                        = hir.find_declaration(hir.types()[position].declaration);
                    return owner != nullptr && regions_.instance_copy(owner->scope);
                }
                if (table == &CompiledVhdlUnitItems::statements) {
                    return regions_.instance_copy(hir.statements()[position].scope);
                }
                if (table == &CompiledVhdlUnitItems::expressions) {
                    return regions_.instance_copy(hir.expressions()[position].scope);
                }
                if (table == &CompiledVhdlUnitItems::instances) {
                    return regions_.instance_copy(hir.instances()[position].scope);
                }
                if (table == &CompiledVhdlUnitItems::processes) {
                    return regions_.instance_copy(hir.processes()[position].scope);
                }
                return false;
            };
            std::erase_if(positions, copy);
            if (within_) {
                const auto outside = [&](const std::uint32_t position) {
                    if (table == &CompiledVhdlUnitItems::declarations) {
                        return !in_region(hir.declarations()[position].scope);
                    }
                    if (table == &CompiledVhdlUnitItems::types) {
                        const auto* owner
                            = hir.find_declaration(hir.types()[position].declaration);
                        return owner == nullptr || !in_region(owner->scope);
                    }
                    if (table == &CompiledVhdlUnitItems::statements) {
                        return !in_region(hir.statements()[position].scope);
                    }
                    if (table == &CompiledVhdlUnitItems::expressions) {
                        return !in_region(hir.expressions()[position].scope);
                    }
                    if (table == &CompiledVhdlUnitItems::instances) {
                        return !in_region(hir.instances()[position].scope);
                    }
                    if (table == &CompiledVhdlUnitItems::processes) {
                        return !in_region(hir.processes()[position].scope);
                    }
                    return false;
                };
                std::erase_if(positions, outside);
            }
        }
        return positions;
    }

    /// BD2 E2 shadow (verify only): the 2ca63ec8 whole-table walk (every
    /// record of `table` whose `old_owned` holds, in table order) against
    /// the per-unit index positions that `accept` keeps.
    template <typename Table, typename OldOwned, typename Accept>
    void shadow_owned(const Table& table,
        std::vector<std::uint32_t> CompiledVhdlUnitItems::* member,
        const OldOwned& old_owned, const Accept& accept, const char* site) const
    {
        if (!semantic::lookup_verify_enabled()) {
            return;
        }
        static_cast<void>(semantic::checked_find(
            site,
            [&] {
                std::vector<std::uint32_t> positions;
                for (const auto position : owned_positions(member)) {
                    if (accept(table[position])) {
                        positions.push_back(position);
                    }
                }
                return positions;
            },
            [&] {
                std::vector<std::uint32_t> positions;
                for (std::size_t position { }; position < table.size();
                    ++position) {
                    if (old_owned(table[position])) {
                        positions.push_back(
                            static_cast<std::uint32_t>(position));
                    }
                }
                return positions;
            }));
    }

    [[nodiscard]] bool owned(const ScopeId scope) const
    {
        if (regions_.instance_copy(scope)) {
            return false; // a generic-mapped copy (4.9, 4.4; BD2 E3)
        }
        const auto* unit = regions_.unit_of(scope);
        return unit != nullptr && unit->id.valid() && units_.contains(unit->id.value())
            && in_region(scope);
    }

    /// Whether `scope` is the region this run is limited to or one it
    /// encloses (type_vhdl_region); always true for a run over whole units.
    [[nodiscard]] bool in_region(const ScopeId scope) const
    {
        if (!within_) {
            return true;
        }
        const auto& scopes = design_.semantics.scopes();
        std::optional<ScopeId> current = scope;
        for (std::size_t steps { }; current && steps < 4096U; ++steps) {
            if (*current == *within_) {
                return true;
            }
            if (current->value() >= scopes.size()) {
                return false;
            }
            current = scopes[current->value()].parent;
        }
        return false;
    }

public:
    /// Limits the run to the region `region` (type_vhdl_region).
    void limit_to(const ScopeId region) { within_ = region; }

private:

    [[nodiscard]] Expression* node(const ExpressionId id)
    {
        const auto found = expression_index_.find(id.value());
        return found == expression_index_.end()
            ? nullptr
            : &design_.vhdl_hir.mutable_expressions()[found->second];
    }

    /// The scope the names, literals and operators of node `e` are
    /// resolved in (12.3): the node's scope, or for a node of a user
    /// attribute's copied value the scope its text is written in (7.2).
    [[nodiscard]] ScopeId scope_of(const Expression& e) const
    {
        if (const auto found = copied_scopes_.find(e.id.value()); found != copied_scopes_.end()) {
            return found->second;
        }
        return e.scope;
    }

    /// Records the scope of every node of the copied value `copy` (7.2):
    /// where its text is written, as name analysis decides it.
    void note_copied_value(const Expression& copy)
    {
        std::vector<ExpressionId> pending { copy.id };
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            const auto* const e = node(id);
            if (e == nullptr || copied_scopes_.contains(id.value())) {
                continue;
            }
            copied_scopes_.emplace(id.value(), (*written_scope_)(e->scope, e->source));
            pending.insert(pending.end(), e->operands.begin(), e->operands.end());
            for (const auto& association : e->associations) {
                pending.insert(pending.end(), association.choices.begin(), association.choices.end());
                pending.push_back(association.value);
            }
        }
    }

    /// Whether `id` is a subprogram body (its declarative region holds its
    /// declarations and statements, 4.3).
    [[nodiscard]] bool subprogram_body(const DeclarationId id) const
    {
        const auto* found = declaration(id);
        return found != nullptr && found->callable && found->callable->defined;
    }

    /// The declarative region `scope` declares into: an architecture or a
    /// package body extends the region of its primary unit (12.1 c, d), so
    /// its unit scope stands for the primary unit's.
    [[nodiscard]] ScopeId declarative_region(const ScopeId scope) const
    {
        const auto* unit = regions_.unit_of(scope);
        if (unit == nullptr || unit->scope != scope
            || !(unit->kind == vhdl::UnitKind::architecture
                || (unit->kind == vhdl::UnitKind::package && !unit->primary_name.empty()))) {
            return scope;
        }
        const auto* region = regions_.find(scope);
        return region != nullptr && region->enclosing ? *region->enclosing : scope;
    }

    /// How far out from the reference's scope `reference` the region `scope`
    /// encloses it (0: the reference's own region), by the region chain
    /// (12.1); nullopt when `scope` does not enclose the reference (a
    /// declaration of it is then visible only through a use clause, 12.4).
    [[nodiscard]] std::optional<std::size_t> enclosing_depth(const ScopeId scope,
        ScopeId reference) const
    {
        for (std::size_t depth { }; depth < 4096U; ++depth) {
            if (reference == scope) {
                return depth;
            }
            const auto* region = regions_.find(reference);
            if (region == nullptr || !region->enclosing) {
                break;
            }
            reference = *region->enclosing;
        }
        return std::nullopt;
    }

    enum class HomographOrder : std::uint8_t {
        /// One subprogram: its declaration and its body (4.2.1, 4.3).
        same,
        /// The first hides the second (12.3, 12.4 a).
        first_hides,
        second_hides,
        /// Both made directly visible (12.4 c): overload resolution
        /// considers both (12.5).
        both,
    };

    /// Two explicitly declared overloadable homographs (same parameter and
    /// result type profile, 12.3) seen from a reference in `reference`:
    /// declared immediately within the same declarative region, a
    /// subprogram declaration and a subprogram body are one subprogram
    /// (4.10: the body completes the declaration it conforms to), while
    /// two declarations or two bodies are distinct homographs (an error
    /// outside a generic-mapped copy, 12.3; in a copy, 4.9, both stay and a
    /// call both fit is ambiguous, 12.5); otherwise a homograph in a region
    /// enclosing the reference hides one in a region further out (12.3) and
    /// one only potentially visible through a use clause (12.4 a);
    /// homographs only potentially visible through use clauses, declared in
    /// different regions, are both made directly visible (12.4 c).
    [[nodiscard]] HomographOrder homograph_order(const DeclarationId first,
        const DeclarationId second, const ScopeId reference) const
    {
        if (first == second) {
            return HomographOrder::same;
        }
        const auto* a = declaration(first);
        const auto* b = declaration(second);
        if (a == nullptr || b == nullptr) {
            throw std::logic_error { "VHDL typing: an overload profile names no declaration" };
        }
        if (declarative_region(a->scope) == declarative_region(b->scope)) {
            return subprogram_body(first) != subprogram_body(second)
                ? HomographOrder::same
                : HomographOrder::both;
        }
        const auto depth_a = enclosing_depth(a->scope, reference);
        const auto depth_b = enclosing_depth(b->scope, reference);
        if (depth_a && (!depth_b || *depth_a < *depth_b)) {
            return HomographOrder::first_hides;
        }
        if (depth_b && (!depth_a || *depth_b < *depth_a)) {
            return HomographOrder::second_hides;
        }
        return HomographOrder::both;
    }

    [[nodiscard]] const vhdl::Declaration* declaration(const DeclarationId id) const
    {
        return design_.vhdl_hir.find_declaration(id);
    }

    [[nodiscard]] std::uint16_t year(const ScopeId scope) const
    {
        return edition_of(regions_, scope);
    }

    [[nodiscard]] Type standard_type(const support::StandardDeclaration row) const
    {
        return Types::standard(row);
    }

    // Every edition mixes (owner 11-23, rule 6), but a VHDL-1987 subprogram
    // with a parameter of a file type (a 1987 file parameter is an interface
    // object of mode IN or OUT, not a file object, 1076-1987 4.3.3) cannot
    // be called from a unit of another edition.
    void check_1987_file_parameters(const DeclarationId callee, const ScopeId caller,
        const SourceSpanId source)
    {
        const auto* const declaration = this->declaration(callee);
        if (declaration == nullptr || !declaration->callable) {
            return;
        }
        const auto* const callee_unit = regions_.unit_of(declaration->scope);
        const auto* const caller_unit = regions_.unit_of(caller);
        if (callee_unit == nullptr || caller_unit == nullptr
            || callee_unit->standard != "1987" || caller_unit->standard == "1987") {
            return;
        }
        for (const auto formal : declaration->callable->formals) {
            const auto* const record = this->declaration(formal);
            if (record != nullptr
                && types_.class_of(types_.of_object(*record)) == TypeClass::file) {
                error("FSIM-FE-VHORDER-011",
                    "a VHDL-" + caller_unit->standard + " unit cannot call VHDL-1987 subprogram '"
                        + declaration->name + "': its parameter '" + record->name
                        + "' is a VHDL-1987 file parameter",
                    source);
                return;
            }
        }
    }

    // ---- diagnostics -----------------------------------------------------

    /// One record of a typing trace channel at `source`.
    void trace_typing(const support::TraceChannel channel, const SourceSpanId source,
        const std::string& text) const
    {
        support::trace(channel, trace_location(design_.semantics, source), text);
    }

    void error(const char* code, const std::string& message, const SourceSpanId source,
        std::vector<std::string> notes = { },
        const std::source_location where = std::source_location::current())
    {
        if (quiet_ != 0U) {
            ++quiet_errors_;
            return;
        }
        failed_ = true;
        diagnostic::Diagnostic report;
        report.origin = where;
        report.severity = diagnostic::Severity::error;
        report.code = code;
        report.message = message;
        if (const auto* const found = find_source_span(design_.semantics, source);
            found != nullptr) {
            report.span.path = found->logical_name;
            report.span.begin = { found->begin.line, found->begin.column, found->begin.offset };
            report.span.end = { found->end.line, found->end.column, found->end.offset };
        }
        for (auto& note : notes) {
            report.notes.push_back({ std::move(note), report.span });
        }
        diagnostics_.report(std::move(report));
    }

    [[nodiscard]] std::string describe_operands(const Expression& expression)
    {
        std::string text;
        for (std::size_t index { }; index < expression.operands.size(); ++index) {
            const auto& found = interpret(expression.operands[index]);
            if (index != 0U) {
                text += ", ";
            }
            std::vector<std::string> names;
            for (const auto& meaning : found.list) {
                std::string name = meaning.pseudo == Pseudo::string ? "a string literal"
                    : meaning.pseudo == Pseudo::aggregate           ? "an aggregate"
                    : meaning.pseudo == Pseudo::null_value          ? "null"
                    : meaning.pseudo == Pseudo::allocator           ? "an allocator"
                                                                    : types_.describe(meaning.type);
                if (std::ranges::find(names, name) == names.end()) {
                    names.push_back(std::move(name));
                }
            }
            if (names.empty()) {
                text += "?";
            }
            for (std::size_t n { }; n < names.size(); ++n) {
                text += (n == 0U ? "" : " | ") + names[n];
            }
        }
        return text;
    }

    [[nodiscard]] std::string describe_meaning(const Meaning& meaning) const
    {
        std::string text;
        if (meaning.declaration.valid()) {
            if (const auto* found = declaration(meaning.declaration)) {
                text += found->name;
            }
        } else if (meaning.standard != support::StandardDeclaration::none) {
            text += "STD.STANDARD";
        } else if (meaning.operation != vhdl::PredefinedOperation::none) {
            text += "predefined";
        }
        text += " (";
        for (std::size_t index { }; index < meaning.operands.size(); ++index) {
            text += (index == 0U ? "" : ", ") + types_.describe(meaning.operands[index]);
        }
        text += ") return " + types_.describe(meaning.type);
        return text;
    }

    /// The expression as a diagnostic names it: its name or text; an
    /// allocator by `new` and its subtype mark (9.3.7), a physical literal
    /// by its unit (5.2.4), a qualified expression by its type mark (9.3.5).
    [[nodiscard]] std::string shown(const Expression& expression)
    {
        if (expression.referenced_name && !expression.referenced_name->spelling.empty()) {
            return expression.referenced_name->spelling;
        }
        if (!expression.text.empty()) {
            return expression.text;
        }
        if (expression.kind == vhdl::ExpressionKind::aggregate) {
            return "aggregate";
        }
        switch (expression.marker) {
        case support::ExpressionMarker::vhdl_new:
        case support::ExpressionMarker::vhdl_new_qualified: {
            const auto* const allocated
                = expression.operands.empty() ? nullptr : node(expression.operands.front());
            return allocated == nullptr || allocated->marker_argument.empty()
                ? std::string { "new" }
                : "new " + allocated->marker_argument;
        }
        case support::ExpressionMarker::vhdl_physical:
        case support::ExpressionMarker::vhdl_qualified:
        case support::ExpressionMarker::vhdl_subtype:
            return expression.marker_argument;
        default:
            return expression.text;
        }
    }

    // ---- candidates ------------------------------------------------------

    /// What the expanded name `name` (8.3: `P.F`, `work.P.F`) denotes by
    /// visibility, as name analysis resolves it (the declarations, STANDARD
    /// functions and implicit operations of the package or region its prefix
    /// denotes); nullopt when a prefix is an object or the member is not
    /// found.
    [[nodiscard]] std::optional<Resolution> expanded(const vhdl::Name& name, const ScopeId scope,
        const SourceSpanId source) const
    {
        const auto parts = selected_parts(name);
        if (parts.size() < 2U) {
            return std::nullopt;
        }
        Resolution resolution;
        auto denotation = lookup_.denote(parts.front(), scope, regions_.begin(source), resolution);
        for (std::size_t index = 1; index < parts.size(); ++index) {
            if (denotation.kind == Denotation::Kind::object
                || denotation.kind == Denotation::Kind::none) {
                return std::nullopt;
            }
            resolution = lookup_.member(denotation, parts[index], scope);
            if (resolution.status != Visibility::found) {
                return std::nullopt;
            }
            denotation = lookup_.denote(resolution);
        }
        return resolution;
    }

    /// The profiles overloads() gives: a set the typing keeps (by
    /// reference) or one built for the call (owned).
    class OverloadSet {
    public:
        explicit OverloadSet(const std::vector<Profile>* kept) noexcept
            : kept_ { kept }
        {
        }
        explicit OverloadSet(std::vector<Profile>&& built) noexcept
            : built_ { std::move(built) }
        {
        }
        [[nodiscard]] const std::vector<Profile>& profiles() const noexcept
        {
            return kept_ != nullptr ? *kept_ : built_;
        }
        [[nodiscard]] auto begin() const noexcept { return profiles().begin(); }
        [[nodiscard]] auto end() const noexcept { return profiles().end(); }
        [[nodiscard]] bool empty() const noexcept { return profiles().empty(); }
        [[nodiscard]] std::size_t size() const noexcept { return profiles().size(); }

    private:
        const std::vector<Profile>* kept_ { };
        std::vector<Profile> built_;
    };

    /// The profiles of every subprogram, enumeration literal, STANDARD
    /// function and implicit operation `designator` denotes at the node.
    /// A simple name's set depends only on the designator, the scope and
    /// what is visible there (12.3, 12.4): it is built once per such key
    /// and kept for the typing's run (a package body names the same
    /// operators and subprograms from many places; analysis plan D1).
    [[nodiscard]] OverloadSet overloads(const support::SymbolId designator,
        const ScopeId scope, const SourceSpanId source, const vhdl::Name* name,
        const Resolution* known = nullptr)
    {
        // A method of a protected-type object (5.6.2): the subprograms of
        // that designator the object's protected type declares, selected by
        // the object's type (8.3), not by visibility.
        if (name != nullptr && method_name(*name)) {
            return OverloadSet { method_overloads(*name, designator) };
        }
        if (name != nullptr && selected_parts(*name).size() > 1U) {
            return OverloadSet { build_overloads(designator, scope, source, name, nullptr) };
        }
        // `known`: the caller's lookup_.visible() of this designator at
        // this node (the same resolution).
        std::optional<Resolution> computed;
        const auto& resolution = known != nullptr
            ? *known
            : computed.emplace(lookup_.visible(designator, scope, regions_.begin(source)));
        auto& key = overload_key_;
        key.clear();
        const auto add_ids = [&](const auto& ids) {
            key.push_back(static_cast<std::uint32_t>(ids.size()));
            for (const auto id : ids) {
                key.push_back(id.value());
            }
        };
        key.push_back(designator.index());
        key.push_back(scope.value());
        add_ids(resolution.candidates);
        add_ids(resolution.implicit);
        key.push_back(static_cast<std::uint32_t>(resolution.standard.size()));
        for (const auto& entry : resolution.standard) {
            key.push_back((static_cast<std::uint32_t>(entry.declaration) << 8U)
                | static_cast<std::uint32_t>(entry.kind));
        }
        key.push_back(static_cast<std::uint32_t>(resolution.served.size()));
        for (const auto member : resolution.served) {
            key.push_back(static_cast<std::uint32_t>(member));
        }
        key.push_back(static_cast<std::uint32_t>(resolution.served_implicit.size()));
        for (const auto member : resolution.served_implicit) {
            key.push_back(static_cast<std::uint32_t>(member));
        }
        if (const auto found = overload_sets_.find(std::span<const std::uint32_t> { key });
            found != overload_sets_.end()) {
            if (lookup_verify_enabled()
                && build_overloads(designator, scope, source, nullptr, &resolution)
                    != found->second) {
                lookup_mismatch("vhdl typing overload set memo");
            }
            return OverloadSet { &found->second };
        }
        auto built = build_overloads(designator, scope, source, nullptr, &resolution);
        // The memo keeps at most kOverloadMemoProfiles profiles (~13 MB): a
        // design of many process or subprogram scopes would otherwise keep
        // one set per scope and operator to the end of typing (5,000
        // processes: +118 MB peak RSS uncapped, +51 MB at 262,144); past
        // that a set is built for its call.
        if (overload_memo_profiles_ + built.size() > kOverloadMemoProfiles) {
            return OverloadSet { std::move(built) };
        }
        overload_memo_profiles_ += built.size();
        return OverloadSet {
            &overload_sets_.emplace(key, std::move(built)).first->second
        };
    }

    /// overloads() without its memo: `visible` is the resolution of a
    /// simple name (nullptr for an expanded name, `name`).
    [[nodiscard]] std::vector<Profile> build_overloads(const support::SymbolId designator,
        const ScopeId scope, const SourceSpanId source, const vhdl::Name* name,
        const Resolution* visible)
    {
        std::vector<Profile> result;
        // A hash of each kept profile's parameter and result types, parallel
        // to `result`: a profile is compared only with those of its hash
        // (C4: a designator such as "=" has hundreds of profiles, and every
        // added one was compared with each kept one).
        std::vector<std::uint64_t> result_keys;
        const auto profile_key = [](const Profile& profile) {
            std::uint64_t key = 0xcbf29ce484222325ULL ^ profile.parameters.size();
            const auto mix = [&](const Type& type) {
                for (const std::uint64_t part : { static_cast<std::uint64_t>(type.kind),
                         static_cast<std::uint64_t>(type.declared.value()),
                         static_cast<std::uint64_t>(type.standard),
                         static_cast<std::uint64_t>(type.served),
                         static_cast<std::uint64_t>(type.interface_object.value()) }) {
                    key = (key ^ part) * 0x100000001b3ULL;
                }
            };
            for (const auto& parameter : profile.parameters) {
                mix(parameter);
            }
            mix(profile.result);
            return key;
        };
        const auto edition = year(scope);
        const auto add = [&](Profile profile) {
            // An explicit declaration hides an implicit predefined operation
            // it is a homograph of (12.3, 12.4 b).
            // Two explicit homographs (homograph_order): a subprogram body
            // and its declaration are one subprogram (4.2.1, 4.3), stored by
            // its body where both are visible (elaboration executes the
            // body); a homograph declared in a region enclosing the node
            // hides one further out or one only use-visible (12.3, 12.4 a);
            // use-visible homographs of different regions are both visible
            // (12.4 c), so a call both fit is ambiguous (12.5).
            const auto key = profile_key(profile);
            for (std::size_t position = 0; position < result.size(); ++position) {
                if (result_keys[position] != key) {
                    continue;
                }
                auto& existing = result[position];
                if (existing.parameters == profile.parameters
                    && existing.result == profile.result
                    && (existing.source != Profile::Source::implicit
                        || profile.source == Profile::Source::implicit)) {
                    if (existing.source == Profile::Source::declaration
                        && profile.source == Profile::Source::declaration) {
                        switch (homograph_order(existing.declaration, profile.declaration, scope)) {
                        case HomographOrder::same:
                            if (subprogram_body(profile.declaration)
                                && !subprogram_body(existing.declaration)) {
                                existing = std::move(profile);
                            }
                            return;
                        case HomographOrder::first_hides:
                            return;
                        case HomographOrder::second_hides:
                            existing = std::move(profile);
                            return;
                        case HomographOrder::both:
                            continue;
                        }
                    }
                    return;
                }
            }
            result.push_back(std::move(profile));
            result_keys.push_back(key);
        };
        // A subprogram or enumeration literal, or an alias of one, which
        // denotes it (6.6.3).
        const auto overloadable = [](const vhdl::Declaration* found) {
            return found != nullptr
                && (found->callable || found->form == vhdl::DeclarationForm::enumeration_literal);
        };
        // 6.6.3: the signature of an alias selects the one subprogram or
        // literal whose parameter and result type profile it matches.
        const auto signature_matches = [&](const vhdl::AliasSignature& signature,
                                           const Profile& profile) {
            return alias_signature_matches(signature, profile);
        };
        // The signatures of the aliases being expanded, outermost first: an
        // alias of an alias (6.6.3, `alias h is to_hex_string [T return
        // string]` where TO_HEX_STRING is itself an alias in one or more
        // packages) denotes the subprograms every alias on the way selects.
        std::vector<const vhdl::AliasSignature*> signatures;
        const auto admitted = [&](const Profile& profile) {
            return std::ranges::none_of(signatures, [&](const vhdl::AliasSignature* signature) {
                return !signature_matches(*signature, profile);
            });
        };
        // 12.3: within the region R declaring type `type`, an explicit
        // homograph declared immediately within R hides the implicit
        // operation `implicit` of the type; outside R the operation is
        // reached only through R (a use clause or a selected name), which
        // then identifies that homograph in its place (12.4, 1076-2008 and
        // later: `use P.T` identifies the implicit operations for T not
        // hidden by such homographs, and the homographs that hide them).
        // Within R, visibility already gives the homograph where its scope
        // has begun. The profile to add: the homograph's, else `implicit`.
        const auto unhidden = [&](const vhdl::Declaration& type, Profile implicit,
                                  const support::SymbolId named) -> Profile {
            if (regions_.encloses(type.scope, scope)) {
                return implicit;
            }
            const auto* const region = regions_.find(type.scope);
            if (region == nullptr) {
                return implicit;
            }
            const auto found = region->declared.find(named.index());
            if (found == region->declared.end()) {
                return implicit;
            }
            for (const auto id : found->second) {
                const auto* const homograph = declaration(id);
                if (homograph == nullptr || !homograph->callable) {
                    continue;
                }
                auto profile = operations_.of_declaration(*homograph);
                if (profile.parameters == implicit.parameters
                    && profile.result == implicit.result) {
                    return profile;
                }
            }
            return implicit;
        };
        // The implicitly declared operations (5.2.6, 5.3.2.4, 9.2) and the
        // STANDARD functions (16.3) a resolution denotes: they have no
        // declaration a name could store; `signature` (an alias's) selects.
        const auto add_predefined = [&](const Resolution& resolution,
                                        const support::SymbolId named,
                                        const vhdl::AliasSignature* signature) {
            for (const auto& entry : resolution.standard) {
                if (entry.kind != StandardEntry::Kind::function) {
                    continue;
                }
                auto profile = operations_.of_standard(entry.declaration);
                if ((signature == nullptr || signature_matches(*signature, profile))
                    && admitted(profile)) {
                    add(std::move(profile));
                }
            }
            for (const auto id : resolution.implicit) {
                if (const auto* type = declaration(id)) {
                    for (auto& implicit : operations_.implicit(*type, named, edition)) {
                        auto profile = unhidden(*type, std::move(implicit), named);
                        if ((signature == nullptr || signature_matches(*signature, profile))
                            && admitted(profile)) {
                            add(std::move(profile));
                        }
                    }
                }
            }
            for (auto& profile : served_profiles(resolution, named, edition)) {
                if ((signature == nullptr || signature_matches(*signature, profile))
                    && admitted(profile)) {
                    add(std::move(profile));
                }
            }
        };
        const auto add_declaration = [&](const vhdl::Declaration* found, const auto& self,
                                         const std::size_t depth) -> void {
            // A subprogram instance denotes the subprogram its copy declares
            // (4.4).
            if (found != nullptr) {
                if (const auto* const subprogram = vhdl_instance_subprogram(design_, *found)) {
                    found = subprogram;
                }
            }
            if (found != nullptr && found->form == vhdl::DeclarationForm::alias
                && !found->subtype && found->alias_target) {
                if (depth > 64U) {
                    throw std::logic_error { "VHDL typing: a subprogram alias refers to itself" };
                }
                if (found->alias_signature) {
                    signatures.push_back(&*found->alias_signature);
                }
                std::vector<DeclarationId> targets = found->alias_target->overloads;
                if (found->alias_target->selected
                    && std::ranges::find(targets, *found->alias_target->selected) == targets.end()) {
                    targets.push_back(*found->alias_target->selected);
                }
                for (const auto target_id : targets) {
                    const auto* target = declaration(target_id);
                    if (target != nullptr && target->form == vhdl::DeclarationForm::alias
                        && !target->subtype && target->alias_target && target != found) {
                        self(target, self, depth + 1U);
                        continue;
                    }
                    if (!overloadable(target)) {
                        continue;
                    }
                    auto profile = operations_.of_declaration(*target);
                    if (!admitted(profile)) {
                        continue;
                    }
                    add(std::move(profile));
                }
                if (found->alias_signature) {
                    // An alias of an implicitly declared operation or of a
                    // STANDARD function (6.6.3, e.g. TO_STRING of 5.2.6):
                    // the target name denotes no declaration of it.
                    const auto target_parts = selected_parts(*found->alias_target);
                    if (!target_parts.empty()) {
                        const auto at = regions_.begin(found->alias_target->source);
                        const auto target_resolution = target_parts.size() > 1U
                            ? expanded(*found->alias_target, found->scope, found->alias_target->source)
                            : std::optional<Resolution> { lookup_.visible(target_parts.back(), found->scope, at) };
                        if (target_resolution) {
                            add_predefined(*target_resolution, target_parts.back(), &*found->alias_signature);
                        }
                    }
                }
                if (found->alias_signature) {
                    signatures.pop_back();
                }
                return;
            }
            if (overloadable(found)) {
                auto profile = operations_.of_declaration(*found);
                if (admitted(profile)) {
                    add(std::move(profile));
                }
            }
        };
        // An expanded name (`P.F`, `work.P.F`): what name analysis stored,
        // and the implicit operations and STANDARD functions of the prefix
        // (they have no declaration to store, 12.3, 8.3).
        if (name != nullptr && selected_parts(*name).size() > 1U) {
            for (const auto id : name->overloads) {
                add_declaration(declaration(id), add_declaration, 0U);
            }
            if (name->selected && name->overloads.empty()) {
                add_declaration(declaration(*name->selected), add_declaration, 0U);
            }
            if (const auto prefix_resolution = expanded(*name, scope, source)) {
                add_predefined(*prefix_resolution, selected_parts(*name).back(), nullptr);
            }
            return result;
        }
        const auto& resolution = *visible;
        for (const auto id : resolution.candidates) {
            add_declaration(declaration(id), add_declaration, 0U);
        }
        for (const auto& entry : resolution.standard) {
            if (entry.kind == StandardEntry::Kind::function) {
                add(operations_.of_standard(entry.declaration));
            } else if (entry.kind == StandardEntry::Kind::literal
                || entry.kind == StandardEntry::Kind::unit) {
                Profile literal;
                literal.source = Profile::Source::standard;
                literal.standard = entry.declaration;
                literal.result = types_.of_standard(entry.declaration);
                add(std::move(literal));
            }
        }
        for (const auto id : resolution.implicit) {
            if (const auto* type = declaration(id)) {
                for (auto& implicit : operations_.implicit(*type, designator, edition)) {
                    add(unhidden(*type, std::move(implicit), designator));
                }
            }
        }
        for (auto& profile : served_profiles(resolution, designator, edition)) {
            add(std::move(profile));
        }
        return result;
    }

    /// Whether the whole of `name` (`parts` parts) is, as analysis stored
    /// it, an entity that is no object or value (7.1, 9.1): a library
    /// (13.2), a library unit (13.1), STD.STANDARD itself (16.3), or an
    /// enclosing named construct (8.3) other than a subprogram, whose
    /// simple name in a call is the subprogram.
    [[nodiscard]] static bool denotes_no_value(const vhdl::Name& name,
        const std::size_t parts) noexcept
    {
        switch (name.entity) {
        case vhdl::NameEntity::library:
        case vhdl::NameEntity::library_unit:
        case vhdl::NameEntity::standard_package:
            return true;
        case vhdl::NameEntity::construct:
            return static_cast<std::size_t>(name.construct_parts) == parts
                && name.construct.kind != vhdl::ConstructKind::none
                && name.construct.kind != vhdl::ConstructKind::subprogram;
        default:
            return false;
        }
    }

    /// The type or subtype of the compiler-served STD.REFLECTION (2019
    /// 16.12) a type mark `name` denotes as analysis stored it; none for
    /// any other name (a TYPE_CLASS literal too).
    [[nodiscard]] static support::VhdlReflectionMember served_mark(const vhdl::Name& name) noexcept
    {
        if (name.entity != vhdl::NameEntity::served
            || name.served_member == support::VhdlReflectionMember::none
            || support::vhdl_reflection_declaration(name.served_member).kind
                == support::VhdlReflectionKind::literal) {
            return support::VhdlReflectionMember::none;
        }
        return name.served_member;
    }

    /// The overloadable entities of STD.REFLECTION (2019 16.12) a
    /// resolution denotes, which have no declaration: TYPE_CLASS's
    /// literals (5.2.2.1) and the operations its types implicitly declare
    /// (5.2.6, 5.3.2.4, 5.4.3).
    [[nodiscard]] std::vector<Profile> served_profiles(const Resolution& resolution,
        const support::SymbolId designator, const std::uint16_t edition) const
    {
        std::vector<Profile> result;
        for (const auto member : resolution.served) {
            const auto& row = support::vhdl_reflection_declaration(member);
            if (row.kind != support::VhdlReflectionKind::literal) {
                continue;
            }
            Profile literal;
            literal.source = Profile::Source::served;
            literal.served = member;
            literal.result = Types::served(row.related);
            result.push_back(std::move(literal));
        }
        for (const auto type : resolution.served_implicit) {
            for (auto& profile : operations_.implicit_served(type, designator, edition)) {
                result.push_back(std::move(profile));
            }
        }
        return result;
    }

    /// TRUE and FALSE are identifiers (5.2.2.1, 15.4) the front end reads
    /// as BOOLEAN's literals: the node denotes what the identifier denotes
    /// where it is written (12.3, 12.4). BOOLEAN's literal (a STD.STANDARD
    /// entry, no declaration) is one interpretation while it is visible;
    /// a declared enumeration literal or a parameterless function of the
    /// designator overloads it; an object or other non-overloadable
    /// declaration of an inner region hides it (12.3: a homograph), and is
    /// the only interpretation (a constant `true`). A package without
    /// declarations that may supply the designator leaves it unmodeled.
    [[nodiscard]] Interpretations boolean_literal(const Expression& expression)
    {
        Interpretations result;
        if (!expression.source.valid()
            || expression.marker == support::ExpressionMarker::vhdl_implicit_true) {
            // A node the front end made (no identifier was written: the
            // condition of a wait or loop statement written without one,
            // 10.2, 10.10): the literal of BOOLEAN it stands for.
            Meaning meaning;
            meaning.type = standard_type(support::StandardDeclaration::boolean);
            meaning.kind = Interpretation::enumeration_literal;
            meaning.standard = support::StandardDeclaration::boolean;
            result.list.push_back(std::move(meaning));
            return result;
        }
        const auto symbol = support::vhdl_symbol(expression.text);
        const auto resolution = lookup_.visible(symbol, scope_of(expression),
            regions_.begin(expression.source));
        for (const auto id : resolution.candidates) {
            if (const auto* const found = declaration(id)) {
                if (auto meaning = denoted(*found, expression.scope)) {
                    result.list.push_back(std::move(*meaning));
                }
            }
        }
        // The overloadable meanings, BOOLEAN's literal among them (a
        // STANDARD entry, Profile::Source::standard).
        for (const auto& profile : overloads(symbol, scope_of(expression), expression.source,
                 nullptr)) {
            auto meaning = apply(profile, { }, { }, 0U);
            if (meaning && meaning->type
                && std::ranges::none_of(result.list, [&](const Meaning& other) {
                       return other.type == meaning->type
                           && other.declaration == meaning->declaration;
                   })) {
                result.list.push_back(std::move(*meaning));
            }
        }
        if (result.list.empty() && resolution.undeclared) {
            result.unmodeled = true;
        }
        return result;
    }

    /// The enumeration types having character literal `symbol` visible at
    /// the node (5.2.2.1, 12.3): declared literals by visibility, and those
    /// of STANDARD's BIT and CHARACTER, whose literals are not names.
    [[nodiscard]] std::vector<Meaning> character_literal(const Expression& expression)
    {
        std::vector<Meaning> result;
        const auto symbol = support::vhdl_symbol(expression.text);
        const auto resolution = lookup_.visible(symbol, scope_of(expression),
            regions_.begin(expression.source));
        for (const auto id : resolution.candidates) {
            const auto* found = declaration(id);
            if (found == nullptr || found->form != vhdl::DeclarationForm::enumeration_literal) {
                continue;
            }
            Meaning meaning;
            meaning.type = types_.of_literal(*found);
            meaning.kind = Interpretation::enumeration_literal;
            meaning.declaration = id;
            if (meaning.type && std::ranges::none_of(result,
                    [&](const Meaning& other) { return other.type == meaning.type; })) {
                result.push_back(std::move(meaning));
            }
        }
        const auto edition = year(scope_of(expression));
        for (const auto row : { support::StandardDeclaration::bit,
                 support::StandardDeclaration::character }) {
            const auto type = standard_type(row);
            if (types_.has_literal(type, symbol, edition)
                && std::ranges::none_of(result,
                    [&](const Meaning& other) { return other.type == type; })) {
                Meaning meaning;
                meaning.type = type;
                meaning.kind = Interpretation::enumeration_literal;
                meaning.standard = row;
                result.push_back(std::move(meaning));
            }
        }
        return result;
    }

    // ---- profile application ----------------------------------------------

    /// The cost of operand `operand` having type `want` (its cheapest
    /// interpretation of that type); nullopt when none fits.
    [[nodiscard]] std::optional<unsigned> operand_cost(const ExpressionId operand, const Type& want)
    {
        const auto& found = interpret(operand);
        if (found.unmodeled) {
            // The parser's group of the subelement associations of one formal
            // (4.3.2.2, 6.5.7.1) is no written aggregate and has no type of
            // its own, but its actuals have the types of the parts they
            // associate: they decide among overloads (12.5). Any other
            // operand not typed here is no constraint (census).
            const auto* group = node(operand);
            if (group != nullptr && group->kind == ExpressionKind::aggregate
                && group->marker == Marker::vhdl_formal_subelements && want
                && !aggregate_fits(operand, want)) {
                return std::nullopt;
            }
            return 0U;
        }
        if (!want) {
            ++open_operands_; // the operand's type is not known here (census)
            return 0U;
        }
        std::optional<unsigned> best;
        for (const auto& meaning : found.list) {
            const auto fit = fits(meaning, want);
            if (fit == 0) {
                continue;
            }
            if (meaning.pseudo == Pseudo::aggregate && !aggregate_fits(operand, want)) {
                continue;
            }
            const auto cost = meaning.cost + (fit == 1 ? 1U : 0U);
            if (!best || cost < *best) {
                best = cost;
            }
        }
        return best;
    }

    /// Whether the individual-association group `operand` (the parser's
    /// aggregate of the subelement associations `f(i) => a`, `f.x => b` of
    /// one formal, 6.5.7.1) fits a formal of type `want`: each actual has
    /// the type of the formal's part it names, so it takes part in
    /// overload resolution (12.5). A written aggregate does not: its type
    /// is determined from the context alone (9.3.3.1), so it fits every
    /// composite type of its kind. An element not typed here fits.
    [[nodiscard]] bool aggregate_fits(const ExpressionId operand, const Type& want)
    {
        const auto* e = node(operand);
        if (e == nullptr || e->kind != ExpressionKind::aggregate
            || e->marker != Marker::vhdl_formal_subelements) {
            return true;
        }
        const auto associations = e->associations;
        const auto type_class = types_.class_of(want);
        if (type_class == TypeClass::array && types_.dimensions(want) == 1U) {
            const auto element = types_.element(want);
            if (!element) {
                return true;
            }
            for (const auto& association : associations) {
                // A formal part may be a slice of the formal (4.3.2.2,
                // 6.5.7.1), whose actual has the formal's type.
                if (!operand_cost(association.value, element)
                    && !operand_cost(association.value, want)) {
                    return false;
                }
            }
            return true;
        }
        if (type_class == TypeClass::record) {
            for (const auto& association : associations) {
                if (association.positional() || association.choices.size() != 1U
                    || association.choice_marker != Marker::none) {
                    continue; // by position or `others`: decided when selected
                }
                // The choice is the simple name of an element of the
                // formal's record type (6.5.7.1, 8.3), by its symbol: its
                // lexical identity (15.4.3), not its decoded text.
                const auto* const choice = node(association.choices.front());
                if (choice == nullptr || choice->kind != ExpressionKind::name
                    || !choice->referenced_name) {
                    continue;
                }
                const auto parts = selected_parts(*choice->referenced_name);
                if (parts.size() != 1U) {
                    continue;
                }
                const auto element = types_.record_element(want, parts.front());
                if (element && !operand_cost(association.value, element)) {
                    return false;
                }
            }
        }
        return true;
    }

    /// How well `meaning` fits a context of type `want` (see fit_types);
    /// a pseudo type fits every type of its kind (9.3.2, 9.3.3, 9.3.7).
    [[nodiscard]] int fits(const Meaning& meaning, const Type& want) const
    {
        if (!want) {
            return 0;
        }
        switch (meaning.pseudo) {
        case Pseudo::none: {
            const auto fit = fit_types(types_, meaning.type, want);
            return fit == 1 && !meaning.convertible ? 0 : fit;
        }
        case Pseudo::string:
            return types_.string_type(want) ? 2 : 0;
        case Pseudo::aggregate: {
            const auto type_class = types_.class_of(want);
            return type_class == TypeClass::array || type_class == TypeClass::record ? 2 : 0;
        }
        case Pseudo::null_value:
            return types_.class_of(want) == TypeClass::access ? 2 : 0;
        case Pseudo::allocator:
            return types_.class_of(want) == TypeClass::access
                    && types_.designated(want) == meaning.designated
                ? 2
                : 0;
        }
        return 0;
    }

    // ---- formal parts (4.3.2.2, 6.5.7.1) -----------------------------------

    /// What a formal part written in a named association associates.
    struct Association {
        /// The position of the formal in the callee's formal list.
        std::size_t formal { };
        /// The whole formal, not a part of it (`f(i)`, `f.x`).
        bool whole { true };
        /// The actual has the type of the formal itself.
        bool plain { true };
        /// The type the actual has (not plain).
        Type actual;
        /// That type is not decided here (census).
        bool unknown { };
        /// A conversion formal `F(f) => actual` the parser folded into an
        /// aggregate actual (one association, the formal as its choice):
        /// the actual inside it.
        ExpressionId inner;
        /// The conversion function or type mark F of `F(f) => actual`: its
        /// stored result (selected = the type mark's declaration, overloads =
        /// the conversion functions whose parameter has the formal's type).
        std::optional<vhdl::Name> conversion;
    };

    /// The formal of `profile` the written formal part `written` of a named
    /// association names (4.3.2.2): a formal designator `f`, `f(i)`, `f.x`,
    /// or `F(designator)` with a conversion function or type mark F, and
    /// the type its actual `actual` has; nullopt when it names no formal.
    [[nodiscard]] std::optional<Association> associate(const Profile& profile,
        const support::SymbolId symbol, const Expression* actual)
    {
        const auto formal_named = [&](const support::SymbolId symbol) {
            std::optional<std::size_t> match;
            for (std::size_t formal { }; formal < profile.formal_names.size(); ++formal) {
                if (profile.formal_names[formal] == symbol) {
                    match = formal;
                }
            }
            return match;
        };
        // The stored formal text is the base name of the formal part alone
        // (the parser keeps the structure of `f(i)`, `f.x` and `F(f)` in
        // the group aggregate of the actual, 6.5.7.1): no parsing of text.
        const auto group = actual != nullptr && actual->kind == ExpressionKind::aggregate
            && actual->marker == Marker::vhdl_formal_subelements;
        if (const auto formal = formal_named(symbol)) {
            // `f`, or a partial formal `f(i)`, `f.x`, `f(a to b)`: the
            // group's choices select the parts (aggregate_fits walks them
            // against the formal's type, 4.3.2.2), so the actual is typed
            // against the whole formal here.
            Association result;
            result.formal = *formal;
            return result;
        }
        // function_name ( formal_designator ) or type_mark ( formal_designator ):
        // the parser reads `F(f) => actual` as an individual association of
        // the formal F, a group whose one choice is the designator f (4.3.2.2).
        if (!group || actual->associations.size() != 1U
            || actual->associations.front().choices.size() != 1U) {
            return std::nullopt;
        }
        const auto* choice = node(actual->associations.front().choices.front());
        if (choice == nullptr || choice->kind != ExpressionKind::name || !choice->referenced_name) {
            return std::nullopt;
        }
        const auto designator = selected_parts(*choice->referenced_name);
        if (designator.size() != 1U) {
            return std::nullopt; // `F(r.f)`, `F(f(i))`: no simple designator
        }
        const ExpressionId folded = actual->associations.front().value;
        // `F(f, g) => a`: the parser nests one group per further selector,
        // marked vhdl_formal_subelements_nested (a written aggregate actual
        // is not). 4.3.2.2: `F(formal_designator)` holds one designator, so
        // this names no formal.
        if (const auto* value = node(folded); value != nullptr
            && value->kind == ExpressionKind::aggregate
            && value->marker == Marker::vhdl_formal_subelements_nested) {
            return std::nullopt;
        }
        const auto formal = formal_named(designator.front());
        if (!formal) {
            return std::nullopt;
        }
        Association result;
        result.formal = *formal;
        result.whole = true;
        result.plain = false;
        result.unknown = true;
        result.inner = folded;
        const auto designated = profile.parameters[*formal];
        if (designated && actual != nullptr) {
            // The conversion function's result (the formal converts to the
            // actual's type), else the type mark.
            std::vector<Type> types;
            const auto add = [&](const Type& type) {
                if (type && std::ranges::find(types, type) == types.end()) {
                    types.push_back(type);
                }
            };
            for (const auto& candidate : overloads(symbol, actual->scope, actual->source, nullptr)) {
                if (candidate.parameters.size() == 1U && candidate.parameters.front() == designated) {
                    add(candidate.result);
                }
            }
            if (types.empty()) {
                const auto resolution = lookup_.visible(symbol, actual->scope,
                    regions_.begin(actual->source));
                for (const auto id : resolution.candidates) {
                    const auto* found = declaration(id);
                    if (found != nullptr
                        && (found->form == vhdl::DeclarationForm::type
                            || found->form == vhdl::DeclarationForm::subtype)) {
                        add(types_.of_type_declaration(*found));
                    }
                }
                for (const auto& entry : resolution.standard) {
                    if (entry.kind == StandardEntry::Kind::type) {
                        add(types_.of_standard(entry.declaration));
                    }
                }
            }
            if (types.size() == 1U) {
                result.actual = types.front();
                result.unknown = false;
            }
        }
        // 4.3.2.2, 6.5.7.1: the stored result of the conversion's name, which
        // elaboration reads instead of looking F up again.
        vhdl::Name conversion;
        conversion.spelling = std::string { support::SymbolTable::global().text(symbol) };
        conversion.canonical = conversion.spelling;
        conversion.symbol = symbol;
        conversion.analyzed = true;
        if (actual != nullptr) {
            conversion.source = actual->source;
            if (designated) {
                for (const auto& candidate : overloads(symbol, actual->scope, actual->source, nullptr)) {
                    if (candidate.source == Profile::Source::declaration
                        && candidate.parameters.size() == 1U
                        && candidate.parameters.front() == designated) {
                        conversion.overloads.push_back(candidate.declaration);
                    }
                }
            }
            if (conversion.overloads.empty()) {
                const auto resolution = lookup_.visible(symbol, actual->scope,
                    regions_.begin(actual->source));
                for (const auto id : resolution.candidates) {
                    const auto* found = declaration(id);
                    if (found != nullptr
                        && (found->form == vhdl::DeclarationForm::type
                            || found->form == vhdl::DeclarationForm::subtype)) {
                        conversion.selected = id;
                    }
                }
                for (const auto& entry : resolution.standard) {
                    if (entry.kind == StandardEntry::Kind::type) {
                        conversion.standard = entry.declaration;
                    }
                }
            } else if (conversion.overloads.size() == 1U) {
                conversion.selected = conversion.overloads.front();
            }
        }
        result.conversion = std::move(conversion);
        return result;
    }

    /// Notes that this run met `found`, a subprogram instance whose copy
    /// is not made yet (generic_subprogram), when the analysis of these
    /// units copies it after this run (it has its template and is no member
    /// of a copy; Analysis::instantiate_subprograms, 4.4): the units are
    /// typed again against the copy, so this run's census is provisional.
    void note_pending_instance(const vhdl::Declaration& found)
    {
        if (found.package && !found.nested_scope && !regions_.instance_copy(found.scope)) {
            instances_pending_ = true;
        }
    }

    /// Whether `profile` is a function's, also when its result is of an
    /// interface type (6.5.3), which has no type here.
    [[nodiscard]] bool function_profile(const Profile& profile) const
    {
        if (profile.result) {
            return true;
        }
        if (profile.source != Profile::Source::declaration) {
            return false;
        }
        const auto* found = declaration(profile.declaration);
        return found != nullptr && found->callable && found->callable->return_type.has_value();
    }

    /// The subtype indication of the formal at `formal` of the declared
    /// subprogram of `profile` when it is an unspecified type indication of
    /// a scalar or private class (IEEE 1076-2019 6.5.2, 6.5.3, 5.8.2-5.8.7):
    /// the formal's type is anonymous, inferred from its actual. Nullptr
    /// otherwise (array, access and file classes stay open).
    [[nodiscard]] const vhdl::SubtypeIndication* anonymous_formal_subtype(
        const Profile& profile, const std::size_t formal) const
    {
        if (profile.source != Profile::Source::declaration) {
            return nullptr;
        }
        const auto* const callable = declaration(profile.declaration);
        if (callable == nullptr || !callable->callable
            || formal >= callable->callable->formals.size()) {
            return nullptr;
        }
        const auto* const parameter = declaration(callable->callable->formals[formal]);
        return parameter != nullptr
                && types_.of_type_declaration(*parameter).kind == Type::Kind::anonymous
            ? &*parameter->subtype
            : nullptr;
    }

    /// The type of the actual `actual` of a formal of the anonymous type of
    /// class `type_class` (IEEE 1076-2019 6.5.3, 5.8.2-5.8.7): its one
    /// interpretation of a type of that class. Nullopt when the actual is
    /// not typed here, has interpretations of several such types, or only a
    /// universal type (no type to infer).
    [[nodiscard]] std::optional<Type> inferred_actual_type(const ExpressionId actual,
        const vhdl::UnspecifiedTypeClass type_class)
    {
        const auto admits = [&](const TypeClass of) {
            using Class = vhdl::UnspecifiedTypeClass;
            switch (type_class) {
            case Class::private_type:
                // 5.8.2: any type but a file or protected type.
                return of != TypeClass::none && of != TypeClass::file
                    && of != TypeClass::protected_type
                    && of != TypeClass::universal_integer
                    && of != TypeClass::universal_real;
            case Class::scalar:
                return of == TypeClass::enumeration || of == TypeClass::integer
                    || of == TypeClass::physical || of == TypeClass::floating;
            case Class::discrete:
                return of == TypeClass::enumeration || of == TypeClass::integer;
            case Class::integer:
                return of == TypeClass::integer;
            case Class::physical:
                return of == TypeClass::physical;
            case Class::floating:
                return of == TypeClass::floating;
            default:
                return false;
            }
        };
        const auto& found = interpret(actual);
        if (found.unmodeled) {
            return std::nullopt;
        }
        std::optional<Type> result;
        for (const auto& meaning : found.list) {
            if (!meaning.type || meaning.pseudo != Pseudo::none || meaning.type_mark
                || !admits(types_.class_of(meaning.type))) {
                continue;
            }
            if (result && *result != meaning.type) {
                return std::nullopt;
            }
            result = meaning.type;
        }
        return result;
    }

    /// Applies `profile` to the actuals `operands` with the formal
    /// designators `names` (empty: positional; 6.5.7.1, 4.2.2.1); the
    /// interpretation, or nullopt when the actuals do not fit.
    [[nodiscard]] std::optional<Meaning> apply(const Profile& profile,
        const std::vector<ExpressionId>& operands, const std::span<const support::SymbolId> names,
        const std::size_t first)
    {
        if (profile.source == Profile::Source::declaration) {
            if (const auto* found = declaration(profile.declaration);
                found != nullptr && generic_subprogram(*found)) {
                // An instance of a generic subprogram whose copy is not
                // made yet (4.4): its profile is the copy's; the call is
                // census-counted, not typed. An instantiation the analysis
                // of these units copies after this run (it has its template
                // and is no member of a copy) makes this run provisional:
                // the units are typed again against the copy.
                note_pending_instance(*found);
                Meaning meaning;
                meaning.type = profile.result;
                meaning.open = true;
                meaning.kind = Interpretation::function_call;
                meaning.declaration = profile.declaration;
                meaning.operands.resize(operands.size());
                meaning.formals.resize(operands.size(), vhdl::no_formal);
                return meaning;
            }
        }
        const auto count = operands.size() - first;
        std::vector<std::optional<std::size_t>> formal_of(count);
        std::vector<std::optional<Association>> associations(count);
        std::vector<bool> taken(profile.parameters.size());
        std::vector<bool> partial(profile.parameters.size());
        bool named = false;
        for (std::size_t index { }; index < count; ++index) {
            const auto position = index + first;
            const bool is_named = position < names.size() && names[position].valid();
            if (is_named) {
                named = true;
                const auto written = associate(profile, names[position], node(operands[position]));
                if (!written) {
                    return std::nullopt;
                }
                // 6.5.7.1: a formal is associated once as a whole, or by
                // several parts.
                if (taken[written->formal] && (written->whole || !partial[written->formal])) {
                    return std::nullopt;
                }
                formal_of[index] = written->formal;
                taken[written->formal] = true;
                if (!written->whole) {
                    partial[written->formal] = true;
                }
                if (!written->plain) {
                    associations[index] = *written;
                }
            } else {
                if (named || index >= profile.parameters.size()) {
                    return std::nullopt; // positional after named (6.5.7.1)
                }
                formal_of[index] = index;
                taken[index] = true;
            }
        }
        for (std::size_t formal { }; formal < profile.parameters.size(); ++formal) {
            if (!taken[formal]
                && (formal >= profile.defaults.size() || !profile.defaults[formal])) {
                return std::nullopt;
            }
        }
        Meaning meaning;
        meaning.type = profile.result;
        // A function whose result type is an interface type (6.5.3) has an
        // unknown result type (BD2, V4).
        meaning.open = function_profile(profile) && unknown_type(profile.result);
        meaning.operands.resize(operands.size());
        meaning.formals.resize(operands.size(), vhdl::no_formal);
        // IEEE 1076-2019 6.5.2, 6.5.3: the anonymous type of a formal
        // written with an unspecified type indication (`L, R : type is range
        // <>`) is the type of its actual; each formal has its own (6.4.2.1:
        // the parser gives each object of an identifier list its own
        // inference identity). Actuals that infer no one type leave the
        // call open: elaboration reports it (FSIM-ELAB-VHUNSPEC-001).
        std::map<std::string, Type> inferred;
        for (std::size_t index { }; index < count; ++index) {
            const auto formal = *formal_of[index];
            // 4.3.2.2: the actual of a partial formal or of a formal with a
            // conversion has the type of that part, or the conversion's.
            auto want = profile.parameters[formal];
            if (unknown_type(want)) {
                const auto* const subtype = associations[index]
                    ? nullptr
                    : anonymous_formal_subtype(profile, formal);
                const auto actual_type = subtype != nullptr
                    ? inferred_actual_type(operands[index + first], subtype->unspecified_class)
                    : std::nullopt;
                if (!actual_type) {
                    meaning.open = true; // a classified interface type (6.5.3, 5.8.3-5.8.10)
                } else {
                    const auto key = subtype->unspecified_inference_identity.empty()
                        ? "#" + std::to_string(formal)
                        : subtype->unspecified_inference_identity;
                    const auto [found, inserted] = inferred.emplace(key, *actual_type);
                    if (!inserted && found->second != *actual_type) {
                        meaning.open = true;
                    } else {
                        want = *actual_type;
                    }
                }
            }
            if (associations[index]) {
                want = associations[index]->actual;
                meaning.open = meaning.open || associations[index]->unknown;
            }
            const auto written_actual = associations[index] && associations[index]->inner.valid()
                ? associations[index]->inner
                : operands[index + first];
            auto cost = operand_cost(written_actual, want);
            if (!cost && associations[index] && associations[index]->inner.valid()) {
                // 6.5.7.1: with a conversion formal `F(f) => G(a)`, the
                // actual part may be a conversion G of the actual designator
                // a: a has the type F converts the formal to, and G's result
                // the formal's type (an inout formal converts both ways).
                const auto* converted = node(written_actual);
                if (converted != nullptr && converted->kind == ExpressionKind::call
                    && converted->operands.size() == 1U
                    && operand_cost(converted->operands.front(), want)
                    && operand_cost(written_actual, profile.parameters[formal])) {
                    cost = operand_cost(converted->operands.front(), want);
                    // G(a) itself is typed as the formal's type; a takes
                    // the type F converts to through G's resolution.
                    want = profile.parameters[formal];
                }
            }
            if (!cost) {
                return std::nullopt;
            }
            meaning.cost += *cost;
            meaning.operands[index + first] = want;
            if (written_actual != operands[index + first]) {
                meaning.inner.resize(operands.size());
                meaning.inner[index + first] = written_actual;
                meaning.conversions.resize(operands.size());
                if (associations[index]) {
                    meaning.conversions[index + first] = associations[index]->conversion;
                }
            }
            // For an implicit operation the position is in its 5.x profile
            // (FILE_OPEN(STATUS, F, ...) = 0, 1, ...); only procedure calls
            // store those (the lowerer reads them for file operations).
            meaning.formals[index + first] = static_cast<std::uint32_t>(formal);
        }
        switch (profile.source) {
        case Profile::Source::declaration: {
            const auto* found = declaration(profile.declaration);
            meaning.kind = found != nullptr
                    && found->form == vhdl::DeclarationForm::enumeration_literal
                ? Interpretation::enumeration_literal
                : Interpretation::function_call;
            meaning.declaration = profile.declaration;
            break;
        }
        case Profile::Source::standard:
            meaning.kind = !profile.parameters.empty() || !types_.of_standard(profile.standard)
                ? Interpretation::function_call
                : types_.class_of(profile.result) == TypeClass::physical
                ? Interpretation::physical_literal
                : Interpretation::enumeration_literal;
            meaning.standard = profile.standard;
            break;
        case Profile::Source::implicit:
            meaning.kind = Interpretation::operation;
            meaning.declaration = profile.declaration;
            meaning.operation = profile.operation;
            // 9.3.6: P / P of one physical type is a convertible operand.
            break;
        case Profile::Source::served:
            // A method of a STD.REFLECTION protected type, or a TYPE_CLASS
            // literal (2019 16.12): no declaration; the type is stored.
            meaning.kind = profile.served_method ? Interpretation::function_call
                                                 : Interpretation::enumeration_literal;
            meaning.served_method = profile.served_method;
            meaning.served_receiver_methods = profile.served_receiver_methods;
            break;
        }
        // 9.3.6: P / P of one physical type (universal_integer) is a
        // convertible universal operand; no other predefined operation has
        // that profile.
        meaning.convertible = profile.source != Profile::Source::declaration
            && profile.result.kind == Type::Kind::universal_integer
            && profile.parameters.size() == 2U && profile.parameters[0] == profile.parameters[1]
            && types_.class_of(profile.parameters[0]) == TypeClass::physical;
        return meaning;
    }

    // ---- bottom-up interpretation -------------------------------------------

    const Interpretations& interpret(const ExpressionId id)
    {
        if (const auto found = interpretations_.find(id.value());
            found != interpretations_.end()) {
            return found->second;
        }
        // A node is interpreted once; a cycle (impossible in a tree) would
        // see the placeholder.
        interpretations_.emplace(id.value(), Interpretations { { }, true });
        auto computed = compute(id);
        // A value of a type this pass cannot determine (an interface type,
        // 6.5.3) is not typed (census), whatever its operands.
        if (std::ranges::any_of(computed.list, [](const Meaning& meaning) {
                return meaning.pseudo == Pseudo::none && !meaning.type && !meaning.range
                    && !meaning.type_mark;
            })) {
            computed.list.clear();
            computed.unmodeled = true;
        }
        auto& slot = interpretations_[id.value()];
        slot = std::move(computed);
        return slot;
    }

    Interpretations compute(const ExpressionId id)
    {
        Interpretations result;
        const auto* expression = node(id);
        if (expression == nullptr) {
            result.unmodeled = true;
            return result;
        }
        const auto& e = *expression;
        // The value of a user-defined attribute name (7.2, 16.2) is the
        // front end's copy of its specification's expression, qualified by
        // the attribute's type mark (9.3.5): typed as that qualified
        // expression, by the mark name analysis resolved. A copy without
        // the mark is not modeled.
        if (e.user_attribute_value
            && (e.marker != Marker::vhdl_qualified || !e.qualified_type_mark
                || !e.qualified_type_mark->analyzed)) {
            result.unmodeled = true;
            return result;
        }
        switch (e.marker) {
        case Marker::vhdl_physical:
            return physical(e);
        case Marker::vhdl_qualified:
            return qualified(e);
        case Marker::vhdl_null: {
            Meaning meaning;
            meaning.pseudo = Pseudo::null_value;
            meaning.kind = Interpretation::null_value;
            result.list.push_back(std::move(meaning));
            return result;
        }
        case Marker::vhdl_member:
            return member(e);
        case Marker::vhdl_external:
            return external(e);
        case Marker::vhdl_subtype: {
            // The subtype indication of an allocator or an external name
            // (9.3.7, 8.7): its type mark as analysis resolved it.
            const auto type = e.qualified_type_mark ? mark_type(*e.qualified_type_mark) : Type { };
            if (!type) {
                result.unmodeled = true;
                return result;
            }
            Meaning meaning;
            meaning.type = type;
            meaning.kind = Interpretation::type_mark;
            meaning.type_mark = true;
            result.list.push_back(std::move(meaning));
            return result;
        }
        case Marker::vhdl_element_constraint: {
            // An allocator's element constraint (5.3.2.2, 9.3.7): it denotes
            // no value; its ranges are typed each on its own, as the index
            // ranges of the subtype indication it follows are.
            Meaning meaning;
            meaning.kind = Interpretation::type_mark;
            meaning.type_mark = true;
            result.list.push_back(std::move(meaning));
            return result;
        }
        case Marker::vhdl_dereference:
            return dereference(e);
        case Marker::vhdl_new:
        case Marker::vhdl_new_qualified:
            return allocator(e);
        case Marker::vhdl_implicit_true:
            return boolean_literal(e);
        case Marker::vhdl_psl_prev:
        case Marker::vhdl_psl_countones:
        case Marker::vhdl_psl_onehot:
        case Marker::vhdl_psl_onehot0:
        case Marker::vhdl_psl_isunknown:
            return psl_builtin(e);
        case Marker::none:
            break;
        default:
            result.unmodeled = true;
            return result;
        }
        switch (e.kind) {
        case ExpressionKind::integer_literal: {
            Meaning meaning;
            meaning.type = Types::universal_integer();
            meaning.kind = Interpretation::literal;
            meaning.convertible = true;
            result.list.push_back(std::move(meaning));
            return result;
        }
        case ExpressionKind::real_literal: {
            Meaning meaning;
            meaning.type = Types::universal_real();
            meaning.kind = Interpretation::literal;
            meaning.convertible = true;
            result.list.push_back(std::move(meaning));
            return result;
        }
        case ExpressionKind::boolean_literal:
            return boolean_literal(e);
        case ExpressionKind::logic_literal:
            result.list = character_literal(e);
            return result;
        case ExpressionKind::string_literal: {
            Meaning meaning;
            meaning.pseudo = Pseudo::string;
            meaning.kind = Interpretation::literal;
            result.list.push_back(std::move(meaning));
            return result;
        }
        case ExpressionKind::aggregate: {
            Meaning meaning;
            meaning.pseudo = Pseudo::aggregate;
            meaning.kind = Interpretation::aggregate;
            result.list.push_back(std::move(meaning));
            return result;
        }
        case ExpressionKind::name:
            return name(e);
        case ExpressionKind::unary:
            return operation(e, operator_designator(e.operator_symbol), 0U, operator_name(e));
        case ExpressionKind::binary:
            if (range_node(e)) {
                return range(e);
            }
            return operation(e, operator_designator(e.operator_symbol), 0U, operator_name(e));
        case ExpressionKind::call:
            return call(e);
        case ExpressionKind::index:
            return index(e);
        case ExpressionKind::slice:
            return slice(e);
        case ExpressionKind::conditional:
            return conditional(e);
        default:
            result.unmodeled = true;
            return result;
        }
    }

    /// What a declaration denotes as a primary (an object, a type mark).
    [[nodiscard]] std::optional<Meaning> denoted(const vhdl::Declaration& found, const ScopeId scope)
    {
        Meaning meaning;
        meaning.declaration = found.id;
        // An object alias of a signal (6.6.2), found below.
        bool alias_of_signal = false;
        using Form = vhdl::DeclarationForm;
        switch (found.form) {
        case Form::type:
        case Form::subtype:
        // An interface type (6.5.3) and an index, element or designated
        // part of one (5.8.8-5.8.10) are type marks too: the type of their
        // own the template is typed against (5.8), which a 4.9 copy or a
        // specialization keeps for the actual (T'POS(T'HIGH), 16.2.2).
        case Form::generic_type:
        case Form::interface_type_part:
            meaning.type = types_.of_type_declaration(found);
            meaning.kind = Interpretation::type_mark;
            meaning.type_mark = true;
            return meaning.type ? std::optional { meaning } : std::nullopt;
        case Form::alias:
            if (!found.subtype && found.alias_target && found.alias_target->selected) {
                if (const auto* target = declaration(*found.alias_target->selected)) {
                    if (target->form == Form::type || target->form == Form::subtype) {
                        return denoted(*target, scope);
                    }
                }
            }
            if (found.alias_signature) {
                return std::nullopt; // a subprogram or literal alias (6.6.3), no object
            }
            if (!found.subtype && found.initializer) {
                // 6.6.2: an object alias without subtype indication denotes
                // the named object, which may be an element, a slice or a
                // field of the alias target's prefix: the alias has the type
                // of that name (the HIR keeps it as the initializer).
                const auto& named = interpret(*found.initializer);
                if (named.unmodeled || named.list.size() != 1U || !named.list.front().type
                    || named.list.front().pseudo != Pseudo::none
                    || named.list.front().type_mark) {
                    return std::nullopt;
                }
                meaning.type = named.list.front().type;
                meaning.kind = Interpretation::object;
                meaning.signal = named.list.front().signal;
                return meaning;
            }
            // 6.6.2: an object alias denotes the named object (with a
            // subtype indication, viewed with that subtype): an alias of a
            // signal is a signal (its attributes, 16.2.4). The HIR keeps a
            // compound name as the initializer, a simple name as the alias
            // target.
            if (found.initializer) {
                const auto& named = interpret(*found.initializer);
                alias_of_signal = !named.unmodeled && named.list.size() == 1U
                    && named.list.front().signal;
            } else if (found.alias_target && found.alias_target->selected) {
                if (const auto* target = declaration(*found.alias_target->selected);
                    target != nullptr && target != &found) {
                    const auto target_meaning = denoted(*target, scope);
                    alias_of_signal = target_meaning && target_meaning->signal;
                }
            }
            [[fallthrough]];
        case Form::constant:
            // 5.2.4.1: a unit name alone is a physical literal (its abstract
            // literal is 1), as a unit of STD.STANDARD.TIME is (`ns`): typed
            // as physical() types `3 tock`, by the type that lists the unit.
            if (const auto unit = physical_units_.find(found.id.value());
                unit != physical_units_.end()) {
                meaning.type = Types::declared(unit->second);
                meaning.kind = Interpretation::physical_literal;
                return meaning;
            }
            [[fallthrough]];
        case Form::port:
        case Form::signal:
        case Form::variable:
        case Form::file:
        case Form::generic_constant:
        case Form::generate_parameter: {
            // A loop or generate parameter has the type of its range
            // (10.10, 11.8).
            if (const auto parameter = parameter_types_.find(found.id.value());
                parameter != parameter_types_.end()) {
                meaning.type = parameter->second;
            } else if (const auto anonymous = types_.of_type_declaration(found);
                       anonymous.kind == Type::Kind::anonymous) {
                // IEEE 1076-2019 6.5.2, 6.4.2.1: an interface object written
                // with an unspecified type indication has the anonymous
                // formal generic type it implies, its own, within the
                // template (a call's or instance's actual is typed against
                // the profile, which leaves the formal's type open).
                meaning.type = anonymous;
            } else {
                meaning.type = types_.of_object(found);
            }
            meaning.kind = Interpretation::object;
            // A port is a signal (6.5.2); a subprogram formal (also a port
            // declaration in the HIR) of class variable or file is not.
            meaning.signal = alias_of_signal || found.form == Form::signal
                || found.object_class == vhdl::ObjectClass::signal
                || (found.form == Form::port
                    && found.object_class != vhdl::ObjectClass::variable
                    && found.object_class != vhdl::ObjectClass::file);
            if (!meaning.type) {
                return std::nullopt;
            }
            return meaning;
        }
        default:
            (void)scope;
            return std::nullopt;
        }
    }

    Interpretations name(const Expression& e)
    {
        Interpretations result;
        if (!e.referenced_name) {
            result.unmodeled = true;
            return result;
        }
        const auto& name = *e.referenced_name;
        const auto parts = selected_parts(name);
        if (parts.empty()) {
            result.unmodeled = true;
            return result;
        }
        // 8.3: an expanded name whose prefix denotes a process, block,
        // generate, loop or other statement, or a subprogram, is written only
        // within that construct (an entity, architecture or package is named
        // from anywhere).
        if (e.marker == Marker::none && name.construct_parts == 1U && parts.size() > 1U
            && name.construct.scope && construct_outside(e, name)) {
            report_once(e.id.value(), "FSIM-VHDL-NAME-010",
                "expanded name '" + std::string { name.text() }
                    + "' does not denote a declaration of the construct named by its prefix: "
                      "it is written outside that construct (IEEE 1076-2019 8.3)",
                e.source);
            result.unmodeled = true;
            return result;
        }
        // A library logical name (13.2) denotes no object or value, so it
        // has no interpretation as a primary (9.1): an operation with it as
        // an operand fits nothing.
        if (parts.size() == 1U && !name.selected && name.overloads.empty()
            && name.standard == support::StandardDeclaration::none
            && regions_.library_visible(parts.front(), scope_of(e), regions_.begin(e.source))) {
            return result;
        }
        // The only names that are primaries denote objects or values (IEEE
        // 1076-1993 7.1, 1076-2019 9.1): a name analysis resolved, as a
        // whole, to a library, a library unit, STD.STANDARD itself or an
        // enclosing named construct other than a subprogram (an entity or
        // architecture name, a label, 8.3) denotes neither, so it has no
        // interpretation (12.5).
        if (!name.selected && name.overloads.empty()
            && name.standard == support::StandardDeclaration::none
            && denotes_no_value(name, parts.size())) {
            return result;
        }
        // A STANDARD type or subtype mark.
        if (name.standard != support::StandardDeclaration::none) {
            Meaning meaning;
            meaning.type = types_.of_standard(name.standard);
            meaning.kind = Interpretation::type_mark;
            meaning.type_mark = true;
            meaning.standard = name.standard;
            if (meaning.type) {
                result.list.push_back(std::move(meaning));
                return result;
            }
            result.unmodeled = true;
            return result;
        }
        // A type or subtype mark of the compiler-served STD.REFLECTION
        // (2019 16.12), which has no declaration: the type its row names.
        if (const auto served = served_mark(name); served != support::VhdlReflectionMember::none) {
            Meaning meaning;
            meaning.type = Types::served(served);
            meaning.kind = Interpretation::type_mark;
            meaning.type_mark = true;
            result.list.push_back(std::move(meaning));
            return result;
        }
        // A member of a package instance or a generic subprogram (4.9,
        // 4.4): typed with the instance in BD2 (V4).
        if (generic_named(parts.back(), scope_of(e), e.source, name)) {
            result.unmodeled = true;
            return result;
        }
        // A selected name whose prefix denotes an object: the suffixes
        // select record elements (8.3).
        if (parts.size() > 1U && name.selected) {
            if (const auto* found = declaration(*name.selected);
                found != nullptr && found->form != vhdl::DeclarationForm::function
                && !found->callable) {
                if (auto object = denoted(*found, e.scope)) {
                    // How many parts name analysis consumed: as it stored
                    // them (Name::selected_parts, the parts up to the
                    // object), else those up to the object's designator
                    // (the first part matching it).
                    std::size_t consumed = parts.size();
                    const bool stored_split
                        = name.selected_parts != 0U && name.selected_parts < parts.size();
                    bool matched { };
                    if (stored_split) {
                        consumed = name.selected_parts;
                    } else {
                        const auto designator = support::vhdl_symbol(
                            !found->spelling.empty() && support::is_extended_vhdl_identifier(found->spelling)
                                ? std::string_view { found->spelling }
                                : std::string_view { found->name });
                        for (std::size_t index { }; index < parts.size(); ++index) {
                            if (parts[index] == designator) {
                                consumed = index + 1U;
                                matched = true;
                                break;
                            }
                        }
                    }
                    if (object->type_mark) {
                        result.list.push_back(std::move(*object));
                        return result;
                    }
                    auto type = object->type;
                    static const auto all = support::vhdl_symbol("all"); // interned once
                    // Whether the suffixes before `index` only dereference
                    // the object (`p.all`), so they still denote it.
                    bool object_itself = true;
                    std::uint64_t dereferences { };
                    // The element each suffix selects, by the element's
                    // lexical identity (vhdl::Name::element_positions).
                    std::vector<std::uint32_t> positions;
                    bool positioned = true;
                    std::size_t element_suffixes { };
                    std::uint64_t all_suffixes { };
                    for (std::size_t index = consumed; index < parts.size() && type; ++index) {
                        // 8.3: the suffix `all` denotes the object the
                        // access value designates (`p.all.m` of a protected
                        // object p designates, 5.4.1).
                        if (parts[index] == all) {
                            if (index - consumed < 64U) {
                                all_suffixes |= std::uint64_t { 1 } << (index - consumed);
                            } else {
                                positioned = false;
                            }
                            type = types_.class_of(type) == TypeClass::access
                                ? types_.designated(type) : Type { };
                            continue;
                        }
                        if (types_.class_of(type) == TypeClass::access) {
                            type = types_.designated(type); // implicit dereference (8.3)
                            if (index < 64U) {
                                dereferences |= std::uint64_t { 1 } << index;
                            }
                        }
                        // The last suffix of a protected-type object is a
                        // method: a call without actuals (5.6.2, 9.3.4).
                        if (index + 1U == parts.size() && object_itself
                            && types_.class_of(type) == TypeClass::protected_type) {
                            for (const auto& profile : method_overloads(name, parts[index])) {
                                if (!function_profile(profile)) {
                                    continue;
                                }
                                if (auto meaning = apply(profile, e.operands, e.argument_symbols, 0U)) {
                                    meaning->dereferences = dereferences;
                                    result.list.push_back(std::move(*meaning));
                                }
                            }
                            if (result.list.empty()) {
                                result.unmodeled = true;
                                // A mirror has the methods of its protected
                                // type of STD.REFLECTION and no others.
                                if (type.kind == Type::Kind::served
                                    && operations_.served_methods(
                                                      type.served, parts[index])
                                           .empty()) {
                                    report_unknown_mirror_method(e, index);
                                }
                            }
                            return result;
                        }
                        // A mirror's method in the middle of the name is called
                        // without actuals, and the next suffix selects from the
                        // mirror it returns (8.3, 9.3.4, 2019 16.12).
                        if (object_itself && type.kind == Type::Kind::served
                            && types_.class_of(type) == TypeClass::protected_type) {
                            const auto step = served_receiver_method(type, parts[index]);
                            if (!step) {
                                if (operations_.served_methods(type.served, parts[index])
                                        .empty()) {
                                    report_unknown_mirror_method(e, index);
                                } else {
                                    report_missing_element(e, index);
                                }
                                result.unmodeled = true;
                                return result;
                            }
                            type = step->result;
                            continue;
                        }
                        object_itself = false;
                        ++element_suffixes;
                        const auto position = types_.record_element_position(type, parts[index]);
                        if (position) {
                            positions.push_back(*position);
                        } else {
                            positioned = false;
                        }
                        const auto element = types_.record_element(type, parts[index]);
                        // 8.3: a suffix selecting from an object of a record
                        // type is the simple name of an element of that
                        // record type.
                        // An object of no record, access or protected type
                        // has no elements a suffix could select (an array
                        // object's are selected by index, 8.4).
                        if (!element && stored_split
                            && types_.lacks_record_element(type, parts[index])) {
                            report_missing_element(e, index);
                        } else if (!element && (stored_split || matched)
                            && selects_nothing(type)) {
                            report_missing_element(e, index);
                        }
                        type = element;
                    }
                    if (!type) {
                        result.unmodeled = true;
                        return result;
                    }
                    object->type = type;
                    object->kind = consumed == parts.size() ? Interpretation::object
                                                            : Interpretation::member;
                    object->dereferences = dereferences;
                    if (positioned && !positions.empty()) {
                        object->element_positions = std::move(positions);
                    }
                    object->element_suffixes = element_suffixes;
                    object->all_suffixes = positioned ? all_suffixes : 0U;
                    if (parts.size() < 256U) {
                        object->part_count = static_cast<std::uint8_t>(parts.size());
                        object->object_parts = static_cast<std::uint8_t>(consumed);
                    }
                    result.list.push_back(std::move(*object));
                    return result;
                }
                // 6.6.2, 8.3: an alias whose aliased name has no stored
                // declaration (a library logical name, or a library unit,
                // package or library prefix analysis selected nothing of,
                // Lookup::aliased) denotes no object: no suffix selects an
                // element of it, and the selected name denotes nothing
                // elaboration could resolve.
                if (found->form == vhdl::DeclarationForm::alias && !found->alias_signature
                    && found->alias_target
                    && found->alias_target->standard == support::StandardDeclaration::none
                    && (found->alias_target->entity != vhdl::NameEntity::none
                        || !found->alias_target->selected)
                    && (!found->initializer || node(*found->initializer) == nullptr
                        || node(*found->initializer)->kind == ExpressionKind::name)) {
                    report_once(e.id.value(), "FSIM-VHDL-NAME-003",
                        "'" + shown(e) + "': the alias '" + found->name
                            + "' that its prefix names denotes no object, and no library, "
                              "library unit or package whose declaration a suffix selects "
                              "(IEEE 1076-2019 6.6.2, 8.3)",
                        e.source);
                    result.unmodeled = true;
                    return result;
                }
            }
        }
        // A non-overloadable declaration. A subprogram instance is
        // overloadable (12.3) though it carries no callable record: it
        // denotes the subprogram its copy declares (4.4), whose call
        // without actuals (9.3.4) the overloads below type.
        if (name.selected && name.overloads.size() <= 1U) {
            if (const auto* found = declaration(*name.selected)) {
                if (!found->callable && found->form != vhdl::DeclarationForm::enumeration_literal
                    && found->form != vhdl::DeclarationForm::generic_function_instance
                    && found->form != vhdl::DeclarationForm::generic_procedure_instance
                    && !found->alias_signature) {
                    if (auto meaning = denoted(*found, e.scope)) {
                        result.list.push_back(std::move(*meaning));
                        return result;
                    }
                    result.unmodeled = true;
                    return result;
                }
            }
        }
        // Overloadable: every function called without actuals and every
        // enumeration literal (4.2.2.1, 5.2.2.1).
        const auto designator = parts.back();
        if (parts.size() == 1U && !name.selected && name.overloads.empty()) {
            // A statement label (implicitly declared, 11.1) denotes no
            // value: the name has no interpretation (12.3, 12.5).
            const auto visible = lookup_.visible(designator, scope_of(e), regions_.begin(e.source));
            if (visible.undeclared
                && visible.candidates.empty() && visible.units.empty()) {
                return result;
            }
        }
        // 9.3.4, 12.5: a name that denotes only subprograms is a function
        // call without actuals; it has no interpretation when every one of
        // them is a procedure (no value, 4.2.1) or has a formal without a
        // default (6.5.7.1: a missing actual). A function whose result is of
        // an unknown type (6.5.3), or an uncopied subprogram instance (4.4),
        // leaves it unmodeled.
        const auto profiles = overloads(designator, scope_of(e), e.source, &name);
        bool fits_none = !profiles.empty();
        for (const auto& profile : profiles) {
            auto meaning = apply(profile, { }, { }, 0U);
            if (meaning && meaning->type) {
                result.list.push_back(std::move(*meaning));
            } else if (meaning && (meaning->open || function_profile(profile))) {
                fits_none = false;
            }
        }
        if (result.list.empty() && !fits_none) {
            // A name the pass has no model for.
            result.unmodeled = true;
        }
        return result;
    }

    [[nodiscard]] std::size_t depth_of(ScopeId scope) const
    {
        std::size_t depth { };
        for (; depth < 4096U; ++depth) {
            const auto* region = regions_.find(scope);
            if (region == nullptr || !region->enclosing) {
                break;
            }
            scope = *region->enclosing;
        }
        return depth;
    }

    /// Whether `name` denotes uninstantiated subprograms only (4.2.1): no
    /// stored selection or overload is anything else, and one is a
    /// template. Such a name shall not be called except recursively within
    /// its own body, where the subprogram the template region declares is
    /// the callee instead.
    [[nodiscard]] bool names_uninstantiated_only(const vhdl::Name& name) const
    {
        using Form = vhdl::DeclarationForm;
        bool any { };
        const auto template_declaration = [&](const DeclarationId id) {
            const auto* found = declaration(id);
            const bool is_template = found != nullptr
                && (found->form == Form::generic_function_template
                    || found->form == Form::generic_procedure_template);
            any = any || is_template;
            return is_template;
        };
        if (name.selected && !template_declaration(*name.selected)) {
            return false;
        }
        return std::ranges::all_of(name.overloads, template_declaration) && any;
    }

    /// Whether the construct the prefix of the expanded name `name` denotes
    /// is a statement or subprogram the node `e` is outside of (8.3).
    [[nodiscard]] bool construct_outside(const Expression& e, const vhdl::Name& name) const
    {
        using Kind = vhdl::ConstructKind;
        switch (name.construct.kind) {
        case Kind::process:
        case Kind::block:
        case Kind::generate:
        case Kind::loop:
        case Kind::statement:
        case Kind::subprogram:
            break;
        default:
            return false;
        }
        return !semantic::scope_within(design_.semantics, scope_of(e), *name.construct.scope);
    }

    /// Whether no suffix selects from an object of `type` (8.3): its type
    /// is known and is no record, access or protected type.
    [[nodiscard]] bool selects_nothing(const Type& type) const
    {
        switch (types_.class_of(type)) {
        case TypeClass::none:
        case TypeClass::record:
        case TypeClass::access:
        case TypeClass::protected_type:
            return false;
        default:
            return !unknown_type(type);
        }
    }

    /// The suffix at `index` (0-based) of the selected name `e` is the name
    /// of no method of the mirror its prefix denotes (8.3, 2019 16.12).
    void report_unknown_mirror_method(const Expression& e, const std::size_t index)
    {
        report_once(e.id.value(), "FSIM-VHDL-NAME-009",
            "selected name '" + shown(e) + "': suffix " + std::to_string(index + 1U)
                + " is not the name of a method of the mirror its prefix denotes "
                  "(IEEE 1076-2019 8.3, 16.12)",
            e.source);
    }

    /// 8.3: the suffix at `index` (0-based) of the selected name `e`
    /// selects from an object of a record type but is the simple name of no
    /// element of that type, or from an object of a type that has no
    /// elements a suffix selects (selects_nothing). The name is wrong in any
    /// context it is interpreted in (its interpretation is made once,
    /// bottom-up), so it is reported once, also while a context is typed
    /// quietly.
    void report_missing_element(const Expression& e, const std::size_t index)
    {
        if (!reported_.insert(e.id.value()).second) {
            return;
        }
        const auto saved = quiet_;
        quiet_ = 0U;
        error("FSIM-VHDL-NAME-009",
            "selected name '" + shown(e) + "': suffix " + std::to_string(index + 1U)
                + " is not the simple name of an element of the record type of the "
                  "object its prefix denotes (IEEE 1076-2019 8.3)",
            e.source);
        quiet_ = saved;
    }

    /// The call of an uninstantiated subprogram (4.2.1), reported once.
    void report_uninstantiated_call(const vhdl::Name& name, const std::uint32_t key,
        const SourceSpanId source)
    {
        if (!reported_.insert(key).second) {
            return;
        }
        error("FSIM-VHDL-TYPE-004",
            "'" + name.spelling + "' denotes an uninstantiated subprogram, which "
                "shall not be called except recursively within its own body "
                "(IEEE 1076-2019 4.2.1)",
            source);
    }

    // ---- rules of names, conversions and calls (BD2 K5 A2a) ----------------

    /// Reports `text` with `code` at `source` once per key `key`, also while
    /// a context is typed quietly (report_missing_element): the construct is
    /// wrong in every reading of its context.
    void report_once(const std::uint32_t key, const char* code, const std::string& text,
        const SourceSpanId source)
    {
        if (!reported_.insert(key).second) {
            return;
        }
        if (support::trace_enabled(support::TraceChannel::vhdl_typing)) {
            trace_typing(support::TraceChannel::vhdl_typing, source,
                "rejected (" + std::string { code } + "): " + text);
        }
        const auto saved = quiet_;
        quiet_ = 0U;
        error(code, text, source);
        quiet_ = saved;
    }

    /// What a name written where a value is required denotes when it is no
    /// value (IEEE 1076-2019 9.1: "the only names allowed as primaries are
    /// attribute names that yield values and names denoting objects or
    /// values"): a type or subtype mark, a component, a package instance or
    /// the label of a block or generate statement (`mark`, its declaration
    /// as analysis stored it); or, as an actual (6.5.7.1), an enclosing
    /// named construct (an entity, architecture or statement label, 8.3:
    /// `construct`).
    enum class NoValue : std::uint8_t { none, mark, construct };

    [[nodiscard]] NoValue no_value(const ExpressionId id, const bool actual)
    {
        const auto* const e = node(id);
        if (e == nullptr || e->kind != ExpressionKind::name || e->marker != Marker::none
            || !e->referenced_name || !e->operands.empty() || e->user_attribute_value) {
            return NoValue::none;
        }
        const auto& name = *e->referenced_name;
        const auto parts = selected_parts(name);
        if (parts.empty()) {
            return NoValue::none;
        }
        if (actual) {
            if (name.selected || !name.overloads.empty()
                || name.standard != support::StandardDeclaration::none
                || name.entity != vhdl::NameEntity::construct
                || static_cast<std::size_t>(name.construct_parts) != parts.size()) {
                return NoValue::none;
            }
            using Kind = vhdl::ConstructKind;
            switch (name.construct.kind) {
            case Kind::entity:
            case Kind::architecture:
            case Kind::process:
            case Kind::block:
            case Kind::generate:
            case Kind::loop:
            case Kind::statement:
            case Kind::instance:
                return NoValue::construct;
            default:
                return NoValue::none;
            }
        }
        const auto& found = interpret(id);
        if (!found.unmodeled && !found.list.empty()
            && std::ranges::all_of(found.list, [](const Meaning& meaning) {
                   return meaning.type_mark && meaning.kind == Interpretation::type_mark;
               })) {
            return NoValue::mark;
        }
        if (name.selected && name.overloads.size() <= 1U
            && (name.selected_parts == 0U || name.selected_parts >= parts.size())) {
            using Form = vhdl::DeclarationForm;
            if (const auto* const found_declaration = declaration(*name.selected);
                found_declaration != nullptr
                && (found_declaration->form == Form::component
                    || found_declaration->form == Form::package_instance
                    || found_declaration->form == Form::generated)) {
                return NoValue::mark;
            }
        }
        return NoValue::none;
    }

    /// 9.1: reports the name `id` written where a value (or, `actual`, the
    /// actual of a formal generic constant or port, 6.5.7.1) is required
    /// when it denotes none. True when it denotes none (reported here or
    /// before): the caller does not type it.
    bool report_no_value(const ExpressionId id, const bool actual)
    {
        const auto kind = no_value(id, actual);
        if (kind == NoValue::none) {
            return false;
        }
        const auto* const e = node(id);
        unmodeled_.insert(id.value());
        if (kind == NoValue::mark) {
            report_once(id.value(), "FSIM-VHDL-NAME-007",
                "VHDL name '" + shown(*e)
                    + "' denotes a type, subtype or design unit, not a value (IEEE 1076-2019 9.1)",
                e->source);
        } else {
            report_once(id.value(), "FSIM-VHDL-NAME-008",
                "VHDL label or design unit name '" + shown(*e)
                    + "' is not a value and cannot be an actual (IEEE 1076-2019 9.1, 6.5.7.1)",
                e->source);
        }
        return true;
    }

    /// 5.2.1: both bounds of a range are expressions (9.1); a bound that is
    /// a name of no value is reported. True when one is.
    bool range_bounds_name_no_value(const vhdl::RangeConstraint& range)
    {
        if (!range.left_expression || !range.right_expression) {
            return false;
        }
        const bool left = report_no_value(*range.left_expression, false);
        const bool right = report_no_value(*range.right_expression, false);
        return left || right;
    }

    /// 5.2.3.1, 5.2.5.1: the bounds of the range constraint of an integer
    /// type definition are each of some integer type, those of a floating
    /// type definition each of some floating-point type (the two need not
    /// have one type): bounds of an integer and a floating type, or of any
    /// other class, define neither. Decided on the bounds as typed alone.
    void check_scalar_definition_bounds(const vhdl::RangeConstraint& range,
        const vhdl::Declaration& d)
    {
        if (!range.left_expression || !range.right_expression) {
            return;
        }
        enum class Domain : std::uint8_t { other, integer, floating };
        const auto domain = [&](const ExpressionId id) -> std::optional<Domain> {
            const auto* const bound = node(id);
            if (bound == nullptr || !typed_.contains(id.value()) || !bound->type) {
                return std::nullopt;
            }
            switch (types_.class_of(bound->type)) {
            case TypeClass::integer:
            case TypeClass::universal_integer:
                return Domain::integer;
            case TypeClass::floating:
            case TypeClass::universal_real:
                return Domain::floating;
            case TypeClass::none:
                return std::nullopt;
            default:
                return Domain::other;
            }
        };
        const auto left = domain(*range.left_expression);
        const auto right = domain(*range.right_expression);
        if (!left || !right || (*left == *right && *left != Domain::other)) {
            return;
        }
        report_once(range.left_expression->value(), "FSIM-VHDL-RANGE-001",
            "the bounds of a VHDL range must have the same type, integer or floating point: "
            "the bounds of the range of type '" + d.name
                + "' are of an integer type and a floating-point type, or of neither "
                  "(IEEE 1076-2019 5.2.3.1, 5.2.5.1)",
            range.source.valid() ? range.source : node(*range.left_expression)->source);
    }

    /// IEEE 1076-2019 5.2.3.1, 5.2.5.1: a range constraint without units
    /// defines an integer type when its bounds are of an integer type, a
    /// floating type when they are of a floating type. The front end keeps
    /// every such declaration as a subtype of INTEGER (the class needs the
    /// types of the bounds, which may be constants of another package);
    /// once the bounds are typed, a floating type definition is given the
    /// representation of a floating type here: its class, and in the type's
    /// base and the declaration's subtype indication the REAL row, domain,
    /// width, sign and storage the HIR builder copied from INTEGER, with
    /// its range a discrete range (no integer scalar_range). Bounds of
    /// different classes are FSIM-VHDL-RANGE-001 (check_scalar_definition_bounds).
    void decide_scalar_definition_class(const vhdl::Declaration& d,
        const vhdl::TypeDefinition& defined)
    {
        if (defined.floating_type || !d.subtype) {
            return;
        }
        const auto floating_bound = [&](const std::optional<ExpressionId>& id) {
            const auto* const bound = id ? node(*id) : nullptr;
            if (bound == nullptr || !typed_.contains(id->value()) || !bound->type) {
                return false;
            }
            const auto type_class = types_.class_of(bound->type);
            return type_class == TypeClass::floating || type_class == TypeClass::universal_real;
        };
        const auto range = std::ranges::find_if(d.subtype->constraints,
            [](const vhdl::RangeConstraint& constraint) {
                return constraint.left_expression && constraint.right_expression;
            });
        if (range == d.subtype->constraints.end() || !floating_bound(range->left_expression)
            || !floating_bound(range->right_expression)) {
            return;
        }
        if (defined.scalar_range && defined.scalar_range->left_expression
            && defined.scalar_range->right_expression) {
            // The copy of the bounds the builder made for the integer
            // type's range: typed like the declaration's own (5.2.5.1)
            // before the floating representation drops it.
            type_scalar_bounds(*defined.scalar_range->left_expression,
                *defined.scalar_range->right_expression);
        }
        const auto floating = [](vhdl::SubtypeIndication& subtype) {
            constexpr auto real = support::StandardDeclaration::real;
            subtype.domain = vhdl::ValueDomain::bit2;
            subtype.executable_width = 64U;
            subtype.signed_value = true;
            subtype.integer_storage_width = 0U;
            subtype.type_mark.spelling = std::string { support::name(real) };
            if (subtype.written_type_mark) {
                subtype.written_type_mark->standard = real;
            }
            if (const auto provided = provided_type_of(real)) {
                subtype.provided_type = *provided;
            }
            for (auto& constraint : subtype.constraints) {
                if (constraint.kind == vhdl::RangeKind::integer) {
                    constraint.kind = vhdl::RangeKind::discrete;
                }
            }
        };
        const auto& types = design_.vhdl_hir.types();
        const auto& declarations = design_.vhdl_hir.declarations();
        if (types.empty() || declarations.empty() || &defined < types.data()
            || &defined >= types.data() + types.size() || &d < declarations.data()
            || &d >= declarations.data() + declarations.size()) {
            throw std::logic_error("scalar type definition outside the HIR tables");
        }
        const auto type_position = static_cast<std::size_t>(&defined - types.data());
        const auto declaration_position = static_cast<std::size_t>(&d - declarations.data());
        auto& type = design_.vhdl_hir.mutable_types()[type_position];
        type.floating_type = true;
        type.scalar_range.reset();
        floating(type.base);
        auto& declaration = design_.vhdl_hir.mutable_declarations()[declaration_position];
        if (declaration.subtype) {
            floating(*declaration.subtype);
        }
    }

    /// IEEE 1076-1993 7.3.5 (1987-2002): two array types are closely related
    /// only when, for each index position, the index types are the same or
    /// closely related. Types::closely_related decides the index types it
    /// knows; a dimension written as a discrete range has the type of its
    /// bounds (5.3.2.2), which index_of decides here.
    void check_conversion_index_types(const Expression& e, const Type& target, const Type& source)
    {
        const auto edition = year(scope_of(e));
        if (edition == 0U || edition >= 2008U || target == source
            || types_.class_of(target) != TypeClass::array
            || types_.class_of(source) != TypeClass::array) {
            return;
        }
        const auto dimensions = types_.dimensions(target);
        if (dimensions != types_.dimensions(source)) {
            return;
        }
        const auto integer_class = [&](const Type& type) {
            const auto type_class = types_.class_of(type);
            return type_class == TypeClass::integer || type_class == TypeClass::universal_integer;
        };
        for (std::size_t dimension { }; dimension < dimensions; ++dimension) {
            const auto target_index = index_of(target, dimension);
            const auto source_index = index_of(source, dimension);
            if (!target_index || !source_index || target_index == source_index
                || (integer_class(target_index) && integer_class(source_index))) {
                continue;
            }
            report_once(e.id.value(), "FSIM-VHDL-CONV-002",
                "a VHDL array type conversion requires closely related index types: index "
                    + std::to_string(dimension + 1U) + " of " + types_.describe(target) + " is "
                    + types_.describe(target_index) + ", of the operand's type "
                    + types_.describe(source_index) + " (IEEE 1076-1993 7.3.5)",
                e.source);
            return;
        }
    }

    /// Whether `subtype` is an array subtype that is not fully constrained
    /// (5.3.2.1): its type mark denotes an unconstrained array type, or a
    /// subtype of one adding no index constraint, and it adds none. False
    /// when that is not known here.
    [[nodiscard]] bool unconstrained_array(const vhdl::SubtypeIndication& subtype,
        const unsigned depth = 0U) const
    {
        if (depth > 64U || !subtype.constraints.empty() || !subtype.element_constraints.empty()
            || types_.class_of(types_.of_subtype(subtype)) != TypeClass::array) {
            return false;
        }
        const auto& mark = subtype.written_type_mark;
        if (!mark || !mark->analyzed) {
            return false;
        }
        if (mark->standard != support::StandardDeclaration::none) {
            return true; // the array types of STD.STANDARD are unconstrained (16.3)
        }
        const auto* const marked = mark->selected ? declaration(*mark->selected) : nullptr;
        if (marked == nullptr) {
            return false;
        }
        using Form = vhdl::DeclarationForm;
        if (marked->form == Form::subtype && marked->subtype) {
            return unconstrained_array(*marked->subtype, depth + 1U);
        }
        if (marked->form == Form::type && marked->declared_type) {
            const auto* const definition = design_.vhdl_hir.find_type(*marked->declared_type);
            return definition != nullptr && definition->form == vhdl::TypeForm::array
                && std::ranges::any_of(definition->array_dimensions,
                    [](const vhdl::ArrayDimension& dimension) { return dimension.unconstrained; });
        }
        return false;
    }

    /// Whether the aggregate `e` (as written) has an others choice (9.3.3).
    [[nodiscard]] bool others_choice(const Expression& e)
    {
        for (const auto& association : e.associations) {
            if (association.choice_marker == Marker::vhdl_others_choice) {
                return true;
            }
            for (const auto choice : association.choices) {
                const auto* const written = node(choice);
                if (written != nullptr
                    && (written->kind == ExpressionKind::default_choice
                        || written->marker == Marker::vhdl_others_choice)) {
                    return true;
                }
            }
        }
        return false;
    }

    /// Whether the actual `id` may be a name denoting a signal (4.2.2.2);
    /// false only when it is known to denote none (a literal, an operation,
    /// a variable, constant or function result). An external name (8.7) or
    /// an object alias is not decided here.
    [[nodiscard]] bool may_be_signal(const ExpressionId id)
    {
        const auto* const actual = node(id);
        if (actual == nullptr || actual->marker == Marker::vhdl_external) {
            return true;
        }
        if (actual->referenced_name && actual->referenced_name->selected) {
            const auto* const named = declaration(*actual->referenced_name->selected);
            if (named == nullptr || named->form == vhdl::DeclarationForm::alias) {
                return true;
            }
        }
        for (const auto operand : actual->operands) {
            const auto* const prefix = node(operand);
            if (prefix != nullptr && prefix->marker == Marker::vhdl_external) {
                return true;
            }
        }
        const auto& found = interpret(id);
        if (found.unmodeled || found.list.empty()) {
            return true;
        }
        return std::ranges::any_of(found.list, [](const Meaning& meaning) { return meaning.signal; });
    }

    /// The actuals of the call of the subprogram `chosen` declares (4.2.2.2,
    /// 6.5.7.1, 9.3.3.3): the actual of a formal of class signal is a name
    /// denoting a signal; an array aggregate with an others choice is the
    /// actual of no formal that is not of a fully constrained array subtype.
    /// Whole-formal associations only (a formal designator that is a slice
    /// name gives the aggregate its index range).
    void check_call_actuals(const Meaning& chosen, const std::vector<ExpressionId>& actuals,
        const bool function, const SourceSpanId source)
    {
        const auto* const callee = chosen.operation == vhdl::PredefinedOperation::none
                && chosen.declaration.valid()
            ? declaration(chosen.declaration)
            : nullptr;
        if (callee == nullptr || !callee->callable) {
            return;
        }
        const std::string what = function ? "function" : "procedure";
        for (std::size_t index { }; index < actuals.size() && index < chosen.formals.size(); ++index) {
            const auto position = chosen.formals[index];
            if (position == vhdl::no_formal || position >= callee->callable->formals.size()
                || (index < chosen.inner.size() && chosen.inner[index].valid())) {
                continue;
            }
            const auto* const formal = declaration(callee->callable->formals[position]);
            const auto* const actual = node(actuals[index]);
            if (formal == nullptr || actual == nullptr || vhdl::open_actual(*actual)
                || (actual->kind == ExpressionKind::aggregate
                    && (actual->marker == Marker::vhdl_formal_subelements
                        || actual->marker == Marker::vhdl_formal_subelements_nested))) {
                continue;
            }
            if (formal->object_class == vhdl::ObjectClass::signal && !may_be_signal(actuals[index])) {
                report_once(actuals[index].value(), "FSIM-VHDL-ASSOC-002",
                    "the actual for signal formal '" + formal->name + "' of " + what + " '"
                        + callee->name + "' is not a signal name (IEEE 1076-2019 4.2.2.2, "
                        "6.5.7.1)",
                    function ? source : actual->source);
                continue;
            }
            if (actual->kind == ExpressionKind::aggregate && actual->marker == Marker::none
                && formal->subtype && others_choice(*actual) && unconstrained_array(*formal->subtype)) {
                report_once(actuals[index].value(), "FSIM-VHDL-ASSOC-003",
                    "the actual for formal '" + formal->name + "' of " + what + " '" + callee->name
                        + "' is an array aggregate with an others choice, but the formal is not "
                          "of a fully constrained array subtype (IEEE 1076-2019 9.3.3.3)",
                    actual->source);
            }
        }
    }

    /// 9.3.3.3 e): an array aggregate with an others choice is the value
    /// of an assignment only when the target's subtype is fully constrained
    /// or the target is a slice name. A whole interface object (a formal
    /// parameter or a port, 6.5.2) declared of an unconstrained array
    /// subtype is neither: its index range comes from the actual.
    void check_others_assignment_value(const vhdl::Statement& s)
    {
        if (!s.target) {
            return;
        }
        const auto* const target = node(*s.target);
        if (target == nullptr) {
            return;
        }
        // The object an access value designates (`p.all`, 8.3) is no
        // declared object: an access type designating an array subtype that
        // is not fully constrained gives the aggregate no index range.
        std::string object_name;
        if (target->marker == Marker::vhdl_dereference && target->operands.size() == 1U) {
            const auto* const prefix = node(target->operands.front());
            const auto* const access = prefix != nullptr
                    && prefix->type.kind == vhdl::TypeIdentity::Kind::declared
                ? design_.vhdl_hir.find_type(prefix->type.declared)
                : nullptr;
            if (access == nullptr || access->form != vhdl::TypeForm::access
                || !access->designated_subtype
                || !unconstrained_array(*access->designated_subtype)) {
                return;
            }
            object_name = prefix->text + ".all";
        } else {
            if (target->kind != ExpressionKind::name || !target->operands.empty()
                || !target->referenced_name || !target->referenced_name->selected
                || target->referenced_name->selected_parts != 0U) {
                return;
            }
            const auto* const object = declaration(*target->referenced_name->selected);
            if (object == nullptr || object->direction == vhdl::Direction::unknown
                || object->form == vhdl::DeclarationForm::alias || !object->subtype
                || !unconstrained_array(*object->subtype)) {
                return;
            }
            object_name = object->name;
        }
        const auto check = [&](const auto& self, const ExpressionId value, const unsigned depth) -> void {
            const auto* const written = node(value);
            if (written == nullptr || depth > 64U) {
                return;
            }
            if (written->kind == ExpressionKind::conditional) {
                for (const auto operand : written->operands) {
                    self(self, operand, depth + 1U);
                }
                return;
            }
            if (written->kind == ExpressionKind::aggregate && written->marker == Marker::none
                && others_choice(*written)) {
                report_once(value.value(), "FSIM-VHDL-SEM-132",
                    "an array aggregate with an others choice is assigned to '" + object_name
                        + "', which is not of a fully constrained array subtype (IEEE 1076-2019 "
                          "9.3.3.3)",
                    written->source);
            }
        };
        if (s.value) {
            check(check, *s.value, 0U);
        }
        for (const auto& element : s.waveform) {
            if (!element.disconnect) {
                check(check, element.value, 0U);
            }
        }
    }

    /// 4.2.2.1, 6.5.7.1, 8.3: in the group of the individual associations
    /// `f.e => a` of a record formal f of the subprogram `chosen` declares
    /// (the parser's aggregate marked vhdl_formal_subelements), each choice
    /// is the simple name of an element of f's record type -- the type of
    /// the formal of the callee overload resolution chose (12.5), so it is
    /// decided here, not at analysis. The element whose identifier has the
    /// choice's lexical identity (15.4.3) is stored on the association
    /// (AggregateAssociation::record_element, as analysis stores it for the
    /// port groups of a port map), and the choices of a nested group
    /// (`f.e.g => a`) by the record type of element e. A conversion formal
    /// `F(f) => a` (chosen.inner) associates the whole formal: no group.
    void store_call_group_elements(const Meaning& chosen, const std::vector<ExpressionId>& actuals)
    {
        for (std::size_t index { }; index < actuals.size() && index < chosen.operands.size();
             ++index) {
            if (index < chosen.inner.size() && chosen.inner[index].valid()) {
                continue;
            }
            store_group_elements(actuals[index], chosen.operands[index], false);
        }
    }

    void store_group_elements(const ExpressionId id, const Type& record, const bool nested)
    {
        const auto* const group = node(id);
        if (group == nullptr || group->kind != ExpressionKind::aggregate
            || !(group->marker == Marker::vhdl_formal_subelements
                || (nested && group->marker == Marker::vhdl_formal_subelements_nested))
            || types_.class_of(record) != TypeClass::record) {
            return;
        }
        const auto count = group->associations.size();
        for (std::size_t item { }; item < count; ++item) {
            auto& association = node(id)->associations[item];
            if (association.choices.size() != 1U) {
                continue;
            }
            const auto* const choice = node(association.choices.front());
            if (choice == nullptr || choice->kind != ExpressionKind::name
                || !choice->referenced_name) {
                continue;
            }
            const auto parts = selected_parts(*choice->referenced_name);
            if (parts.size() != 1U) {
                continue;
            }
            const auto position = types_.record_element_position(record, parts.front());
            association.record_element = position;
            // The choice names that element, as a record aggregate's
            // element choice does (Name::element_positions, 9.3.3.2).
            auto& choice_name = *node(association.choices.front())->referenced_name;
            choice_name.element_positions.clear();
            if (position) {
                choice_name.element_positions.push_back(*position);
            }
            const auto value = association.value;
            if (position) {
                store_group_elements(value, types_.record_element(record, parts.front()), true);
            }
        }
    }

    /// 7.2: an attribute specification names, by simple names, named
    /// entities of its entity class declared before it immediately within
    /// its declarative part; one with `others` or `all` is the last for its
    /// attribute and entity class there; its value has the attribute's type.
    /// The entity classes decided: signal, variable, constant, type, subtype.
    void check_attribute_specification(const vhdl::Declaration& d)
    {
        const auto& profile = *d.attribute;
        using Class = support::VhdlEntityClass;
        using Form = vhdl::DeclarationForm;
        const auto* const attribute = profile.designator && profile.designator->analyzed
                && profile.designator->selected
            ? declaration(*profile.designator->selected)
            : nullptr;
        const std::uint64_t attribute_key = attribute != nullptr
            ? (std::uint64_t { 1 } << 63U) | attribute->id.value()
            : support::vhdl_symbol(d.name).index();
        const auto key = std::tuple { d.scope.value(), attribute_key,
            static_cast<std::uint8_t>(profile.entity_class_kind) };
        const bool closed = closed_specifications_.contains(key);
        if (profile.name_list != support::VhdlEntityNameList::designators) {
            closed_specifications_.insert(key);
        }
        const auto decided = profile.entity_class_kind == Class::signal
            || profile.entity_class_kind == Class::variable
            || profile.entity_class_kind == Class::constant
            || profile.entity_class_kind == Class::type
            || profile.entity_class_kind == Class::subtype;
        const auto class_of_entity = [&](const vhdl::Declaration& entity) {
            // A subprogram formal's class follows its mode and explicit
            // class (6.5.2), which its form does not keep.
            if (entity.form == Form::port && callables_.contains(entity.scope.value())) {
                return true;
            }
            switch (profile.entity_class_kind) {
            case Class::signal:
                return entity.form == Form::signal || entity.form == Form::port;
            case Class::variable:
                return entity.form == Form::variable;
            case Class::constant:
                return entity.form == Form::constant || entity.form == Form::generic_constant;
            case Class::type:
                return entity.form == Form::type;
            case Class::subtype:
                return entity.form == Form::subtype;
            default:
                return true;
            }
        };
        const auto* const region = regions_.find(d.scope);
        for (const auto& entity : profile.entity_names) {
            if (closed) {
                report_once(d.id.value() | 0x80000000U, "FSIM-VHDL-ATTR-001",
                    "an attribute specification for '" + entity.spelling
                        + "' follows one for others or all (IEEE 1076-2019 7.2)",
                    d.source);
                break;
            }
            if (!decided) {
                continue;
            }
            const auto parts = selected_parts(entity);
            if (parts.size() > 1U) {
                report_once(d.id.value() | 0x80000000U, "FSIM-VHDL-ATTR-001",
                    "an attribute specification names entities by simple names: '"
                        + entity.spelling + "' is no entity tag (IEEE 1076-2019 7.2)",
                    d.source);
                continue;
            }
            if (parts.size() != 1U || region == nullptr) {
                continue;
            }
            const auto declared = region->declared.find(parts.front().index());
            if (declared == region->declared.end()) {
                continue;
            }
            const auto visible = lookup_.visible(parts.front(), d.scope, regions_.begin(d.source));
            bool any { };
            bool before { };
            bool matching { };
            bool alias { };
            for (const auto id : declared->second) {
                const auto* const entity_declaration = declaration(id);
                if (entity_declaration == nullptr
                    || entity_declaration->form == Form::attribute_declaration
                    || entity_declaration->form == Form::attribute_specification) {
                    continue;
                }
                any = true;
                alias = alias || entity_declaration->form == Form::alias;
                if (std::ranges::find(visible.candidates, id) != visible.candidates.end()) {
                    before = true;
                    matching = matching || class_of_entity(*entity_declaration);
                }
            }
            if (!any || alias) {
                continue;
            }
            if (!before) {
                report_once(d.id.value() | 0x80000000U, "FSIM-VHDL-ATTR-001",
                    "attribute specification names '" + entity.spelling
                        + "' before its declaration (IEEE 1076-2019 7.2)",
                    d.source);
            } else if (!matching) {
                report_once(d.id.value() | 0x80000000U, "FSIM-VHDL-ATTR-001",
                    "'" + entity.spelling + "' is not of entity class " + profile.entity_class
                        + " (IEEE 1076-2019 7.2)",
                    d.source);
            }
        }
        // The value has the type of the attribute (7.2).
        const auto value = profile.value ? profile.value : d.initializer;
        if (attribute == nullptr || attribute->form != Form::attribute_declaration || !value) {
            return;
        }
        const auto* const subtype = attribute->subtype ? &*attribute->subtype
            : attribute->attribute && attribute->attribute->subtype ? &*attribute->attribute->subtype
                                                                    : nullptr;
        const auto type = subtype != nullptr ? types_.of_subtype(*subtype) : Type { };
        if (unknown_type(type)) {
            return;
        }
        const auto& found = interpret(*value);
        // The value is an expression of the attribute's type (7.2): typed
        // in that context when it fits, as a constant's initial value is.
        if (found.unmodeled) {
            (void)select(*value, type);
            return;
        }
        if (found.list.empty()) {
            return;
        }
        if (operand_cost(*value, type)) {
            (void)select(*value, type);
            return;
        }
        const auto* const written = node(*value);
        report_once(value->value(), "FSIM-VHDL-ATTR-001",
            "the value of attribute '" + d.name + "' does not have the attribute's type "
                + types_.describe(type) + " (IEEE 1076-2019 7.2)",
            written != nullptr ? written->source : d.source);
    }

    /// A subprogram instance whose copy is not made yet (4.4): its profile
    /// is known only from the copy, so a call of it is open.
    [[nodiscard]] bool generic_subprogram(const vhdl::Declaration& found) const
    {
        // An instance whose copy is made declares an ordinary subprogram.
        if (vhdl_instance_subprogram(design_, found) != nullptr) {
            return false;
        }
        // A formal generic subprogram (6.5.4) of any generic clause has its
        // declared profile (in terms of the formal generic types) and is
        // typed like any subprogram; the instance or specialization
        // substitutes the actual. An uninstantiated subprogram is no
        // candidate of a call (4.2.1: it shall not be called, except
        // recursively within its own body, where the subprogram its
        // template region declares is visible with its generics as
        // declared and is the callee; in an instance the copy maps it to
        // the instance, 4.4); its template declaration has no profile.
        using Form = vhdl::DeclarationForm;
        return found.form == Form::generic_function_instance
            || found.form == Form::generic_procedure_instance;
    }

    /// 6.6.3: whether the parameter and result type profile of `profile`
    /// is the one the alias signature `signature` names.
    [[nodiscard]] bool alias_signature_matches(const vhdl::AliasSignature& signature,
        const Profile& profile) const
    {
        if (signature.parameters.size() != profile.parameters.size()) {
            return false;
        }
        for (std::size_t index { }; index < signature.parameters.size(); ++index) {
            if (types_.of_subtype(signature.parameters[index]) != profile.parameters[index]) {
                return false;
            }
        }
        return !signature.result || types_.of_subtype(*signature.result) == profile.result;
    }

    /// The method `designator` of a protected type of STD.REFLECTION that a
    /// name may call without actuals in front of another suffix.
    [[nodiscard]] std::optional<Profile> served_receiver_method(const Type& type,
        const support::SymbolId designator) const
    {
        for (auto& profile : operations_.served_methods(type.served, designator)) {
            if (profile.result && std::ranges::all_of(profile.defaults, std::identity { })) {
                return std::move(profile);
            }
        }
        return std::nullopt;
    }

    /// The methods `designator` of the protected type of the object a
    /// method name's prefix denotes (5.6.2), each as a profile, or the one
    /// method a method alias's signature names (6.6.3); empty when the
    /// prefix is no object of a protected type.
    [[nodiscard]] std::vector<Profile> method_overloads(const vhdl::Name& name,
        const support::SymbolId designator, const unsigned depth = 0U) const
    {
        std::vector<Profile> result;
        const auto* object = name.selected ? declaration(*name.selected) : nullptr;
        // 6.6.3: an alias with a signature of a method (`alias inc is
        // pt.increment [];`) denotes the method of the target's object
        // whose profile the signature names; the target's suffix is the
        // method's designator.
        const vhdl::AliasSignature* signature = nullptr;
        auto member_designator = designator;
        if (object != nullptr && object->form == vhdl::DeclarationForm::alias
            && object->alias_signature) {
            if (!object->alias_target || !object->alias_target->selected) {
                return result;
            }
            const auto target_parts = selected_parts(*object->alias_target);
            if (target_parts.size() < 2U) {
                return result;
            }
            signature = &*object->alias_signature;
            member_designator = target_parts.back();
            object = declaration(*object->alias_target->selected);
        }
        // 6.6.2: an alias of a shared variable of a protected type denotes
        // the variable.
        if (object != nullptr && object->form == vhdl::DeclarationForm::alias) {
            if (object->alias_signature || !object->alias_target
                || !object->alias_target->selected) {
                return result;
            }
            object = declaration(*object->alias_target->selected);
        }
        if (object == nullptr || !object->subtype) {
            return result;
        }
        auto type = types_.of_subtype(*object->subtype);
        // 8.3: a prefix that denotes an access value is implicitly
        // dereferenced (`p.m` and `p.all.m` with p of an access type
        // designating a protected type, 5.4.1): the methods are those of
        // the designated protected type (5.6.2). A mirror of the
        // compiler-served STD.REFLECTION (2019 16.12) is such an access
        // value; its methods are the package's, which have no declarations.
        if (types_.class_of(type) == TypeClass::access) {
            type = types_.designated(type);
        }
        if (type.kind == Type::Kind::served) {
            // The mirrors' methods the name calls before its last one.
            std::uint64_t receiver_methods { };
            const auto& written = signature != nullptr
                ? *declaration(*name.selected)->alias_target
                : name;
            const auto parts = selected_parts(written);
            static const auto all = support::vhdl_symbol("all"); // interned once
            unsigned shift { };
            for (std::size_t index = written.selected_parts;
                 index != 0U && index + 1U < parts.size(); ++index) {
                if (types_.class_of(type) == TypeClass::access) {
                    type = types_.designated(type);
                }
                if (parts[index] == all) {
                    continue;
                }
                const auto step = types_.class_of(type) == TypeClass::protected_type
                    ? served_receiver_method(type, parts[index])
                    : std::nullopt;
                if (!step || shift == 64U || signature != nullptr) {
                    return result;
                }
                receiver_methods |= (std::uint64_t { *step->served_method } + 1U) << shift;
                shift += 16U;
                type = step->result;
            }
            if (types_.class_of(type) == TypeClass::access) {
                type = types_.designated(type);
            }
            if (type.kind != Type::Kind::served
                || types_.class_of(type) != TypeClass::protected_type) {
                return result;
            }
            for (auto& profile : operations_.served_methods(type.served, member_designator)) {
                profile.served_receiver_methods = receiver_methods;
                if (signature == nullptr || alias_signature_matches(*signature, profile)) {
                    result.push_back(std::move(profile));
                }
            }
            return result;
        }
        if (!type || types_.class_of(type) != TypeClass::protected_type) {
            return result;
        }
        const auto* const definition = design_.vhdl_hir.find_type(type.declared);
        if (definition == nullptr) {
            return result;
        }
        for (const auto id : definition->protected_members) {
            const auto* const member = declaration(id);
            if (member == nullptr || !(declaration_symbol(*member) == member_designator)) {
                continue;
            }
            if (member->callable) {
                auto profile = operations_.of_declaration(*member);
                if (signature == nullptr || alias_signature_matches(*signature, profile)) {
                    result.push_back(std::move(profile));
                }
                continue;
            }
            // 5.6.2 (2019), 6.6.3: a method alias the protected type
            // declares (`alias inc1 is c1.increment [];` of its private
            // variable c1) denotes the method of the target's object whose
            // profile its signature names: `obj.inc1` calls it.
            if (member->form != vhdl::DeclarationForm::alias || !member->alias_signature
                || !member->alias_target || !member->alias_target->selected) {
                continue;
            }
            const auto target_parts = selected_parts(*member->alias_target);
            if (target_parts.size() < 2U) {
                continue;
            }
            if (depth > 64U) {
                throw std::logic_error { "VHDL typing: a method alias refers to itself" };
            }
            for (auto& profile :
                method_overloads(*member->alias_target, target_parts.back(), depth + 1U)) {
                if (alias_signature_matches(*member->alias_signature, profile)
                    && (signature == nullptr || alias_signature_matches(*signature, profile))) {
                    result.push_back(std::move(profile));
                }
            }
        }
        return result;
    }

    /// Whether `name` denotes a method whose profiles typing does not model:
    /// a method name (or a method alias with a signature, 6.6.3) whose
    /// object's protected type is not known or declares no such method.
    [[nodiscard]] bool unmodeled_method(const vhdl::Name& name,
        const support::SymbolId designator) const
    {
        return method_name(name) && method_overloads(name, designator).empty();
    }

    /// Whether `name` selects a method its object's protected type declares
    /// (5.6.2; a STD.REFLECTION mirror's too, 16.12): `obj.m(a)` is then a
    /// call of m with the actuals `a` (9.3.4), or `obj.m` called without
    /// actuals and its result indexed (8.4), never an indexed name of the
    /// object (8.3). The function-call path of call() tries both readings.
    [[nodiscard]] bool selects_method(const vhdl::Name& name,
        const support::SymbolId designator) const
    {
        return method_name(name) && !method_overloads(name, designator).empty();
    }

    /// Whether `name` selects a method of a protected-type object (5.6.2):
    /// the prefix denotes an object.
    /// The implicit dereference of the method call `name` (`p.m`, p an
    /// object of an access type designating a protected type; 8.3, 5.6.2):
    /// the bit of the method's part (vhdl::Expression::implicit_dereferences);
    /// none for `p.all.m` or an alias of a method (6.6.3).
    [[nodiscard]] std::uint64_t method_dereferences(const vhdl::Name& name) const
    {
        if (!method_name(name)) {
            return 0U;
        }
        const auto parts = selected_parts(name);
        static const auto all = support::vhdl_symbol("all"); // interned once
        if (parts.size() < 2U || parts.size() > 64U || parts[parts.size() - 2U] == all
            || (name.selected_parts != 0U && name.selected_parts + 1U != parts.size())) {
            return 0U;
        }
        const auto* object = declaration(*name.selected);
        if (object != nullptr && object->form == vhdl::DeclarationForm::alias) {
            if (object->alias_signature || !object->alias_target
                || !object->alias_target->selected) {
                return 0U;
            }
            object = declaration(*object->alias_target->selected);
        }
        if (object == nullptr || !object->subtype
            || types_.class_of(types_.of_subtype(*object->subtype)) != TypeClass::access) {
            return 0U;
        }
        return std::uint64_t { 1 } << (parts.size() - 1U);
    }

    [[nodiscard]] bool method_name(const vhdl::Name& name) const
    {
        if (!name.selected) {
            return false;
        }
        const auto* found = declaration(*name.selected);
        if (found == nullptr) {
            return false;
        }
        using Form = vhdl::DeclarationForm;
        const auto is_object = [&](const vhdl::Declaration& named) {
            return !named.callable && named.form != Form::enumeration_literal;
        };
        const auto denotes_object = [&](const vhdl::Declaration& named) {
            return is_object(named) && named.form != Form::type && named.form != Form::subtype;
        };
        // 6.6.3: an alias with a signature of a method of a protected-type
        // object (`alias inc is pt.increment [];`) denotes the method.
        if (found->form == Form::alias && found->alias_signature && found->alias_target
            && found->alias_target->selected) {
            const auto* target = declaration(*found->alias_target->selected);
            if (target != nullptr && denotes_object(*target)) {
                return true;
            }
        }
        if (selected_parts(name).size() < 2U) {
            return false;
        }
        // 6.6.2: an alias of a shared variable of a protected type is a
        // prefix of method calls as the variable is.
        if (found->form == Form::alias) {
            if (found->alias_signature || !found->alias_target || !found->alias_target->selected) {
                return false;
            }
            const auto* target = declaration(*found->alias_target->selected);
            return target != nullptr && denotes_object(*target);
        }
        // An object (6.4.2): a type, subtype or package prefix of an
        // expanded name selects a declaration in it (8.3), no method.
        return vhdl::is_value_object_form(found->form) || found->form == Form::file
            || found->form == Form::generate_parameter;
    }

    /// Whether `name` denotes members of a package fsim serves without
    /// declarations (Region::undeclared: VITAL, Synopsys; their sources
    /// are analyzed in gate BD2): the call is census-counted, not typed.
    [[nodiscard]] bool undeclared(const support::SymbolId designator,
        const ScopeId scope, const SourceSpanId source, const vhdl::Name& name) const
    {
        if (selected_parts(name).size() > 1U) {
            if (name.selected || !name.overloads.empty()) {
                return false;
            }
            // Name analysis stores no declaration for the implicit
            // operations and STANDARD functions of a package (12.3): the
            // member is then declared when the prefix denotes such.
            const auto resolution = expanded(name, scope, source);
            return !resolution
                || (resolution->candidates.empty() && resolution->implicit.empty()
                    && resolution->standard.empty() && resolution->served.empty()
                    && resolution->served_implicit.empty());
        }
        return lookup_.visible(designator, scope, regions_.begin(source)).undeclared;
    }

    /// Whether `name` denotes an instance of a generic subprogram whose copy
    /// is not made yet (4.4), or `I.F` of a package instance whose copy is
    /// not made (4.9): the profile is known from the copy.
    [[nodiscard]] bool generic_named(const support::SymbolId designator,
        const ScopeId scope, const SourceSpanId source, const vhdl::Name& name)
    {
        const auto generic = [&](const DeclarationId id) {
            const auto* found = declaration(id);
            if (found == nullptr || !generic_subprogram(*found)) {
                return false;
            }
            note_pending_instance(*found);
            return true;
        };
        const auto parts = selected_parts(name);
        // (R9: a lookup only for a designator some declaration could
        // answer; verify mode looks up every one and compares.)
        refresh_generic_names();
        if (parts.size() > 1U) {
            // `I.F` through a package instance (4.9) selects F of the
            // instance, whose profile follows the instance's generic map.
            const bool skip_prefix = !instance_names_.contains(parts.front().index());
            if (skip_prefix && !lookup_verify_enabled()) {
                return std::ranges::any_of(name.overloads, generic)
                    || (name.selected && generic(*name.selected));
            }
            const auto prefix = lookup_.visible(parts.front(), scope, regions_.begin(source));
            // An instance whose generic-mapped package copy (4.9) is made
            // (its nested scope is declared in the instance's own region)
            // declares F with the actuals substituted: typed like any name.
            const bool instance = std::ranges::any_of(prefix.candidates, [&](const DeclarationId id) {
                const auto* found = declaration(id);
                if (found == nullptr || found->form != vhdl::DeclarationForm::package_instance) {
                    return false;
                }
                const auto copy = found->nested_scope
                    ? design_.vhdl_copy_region(*found->nested_scope)
                    : std::nullopt;
                return !(copy && copy->root == *found->nested_scope);
            });
            if (skip_prefix && instance) {
                lookup_mismatch("Typing::generic_named: a package instance outside the name set");
            }
            return instance || std::ranges::any_of(name.overloads, generic)
                || (name.selected && generic(*name.selected));
        }
        if (!generic_names_.contains(designator.index())) {
            if (lookup_verify_enabled()
                && std::ranges::any_of(
                    lookup_.visible(designator, scope, regions_.begin(source)).candidates, generic)) {
                lookup_mismatch("Typing::generic_named: a generic subprogram outside the name set");
            }
            return false;
        }
        return std::ranges::any_of(
            lookup_.visible(designator, scope, regions_.begin(source)).candidates, generic);
    }

    // The names of the generic subprogram instances and of the package
    // instances the design declares (generic_named), built again when the
    // declaration table grew.
    void refresh_generic_names()
    {
        const auto& declarations = design_.vhdl_hir.declarations();
        if (declarations.size() == generic_names_for_) {
            return;
        }
        generic_names_.clear();
        instance_names_.clear();
        using Form = vhdl::DeclarationForm;
        for (const auto& declaration : declarations) {
            if (declaration.form == Form::generic_function_instance
                || declaration.form == Form::generic_procedure_instance) {
                // (Keyed as the regions key a declaration: an extended
                // identifier by its spelling; audit F1.)
                generic_names_.insert(declaration_symbol(declaration).index());
            } else if (declaration.form == Form::package_instance) {
                instance_names_.insert(declaration_symbol(declaration).index());
            }
        }
        generic_names_for_ = declarations.size();
    }
    std::unordered_set<std::uint64_t> generic_names_;
    std::unordered_set<std::uint64_t> instance_names_;
    std::size_t generic_names_for_ { static_cast<std::size_t>(-1) };

    /// Whether `e` is a range `L to R` / `L downto R` (5.2.1): the parser
    /// gives it as a binary node with a stored direction.
    [[nodiscard]] static bool range_node(const Expression& e)
    {
        if (e.kind != ExpressionKind::binary || e.operands.size() != 2U) {
            return false;
        }
        if (support::vhdl_case_range(e.marker)) {
            return true;
        }
        if (e.marker != Marker::none) {
            return false;
        }
        return e.range_direction != vhdl::WrittenRangeDirection::none;
    }

    /// A range's interpretations: one per type both bounds can have (5.2.1,
    /// 5.3.2.2); a universal_integer range is also one of INTEGER.
    Interpretations range(const Expression& e)
    {
        Interpretations result;
        if (unmodeled_operand(e, 0U)) {
            result.unmodeled = true;
            return result;
        }
        const auto& lefts = interpret(e.operands[0]);
        const auto& rights = interpret(e.operands[1]);
        for (const auto& type : bound_types(lefts, rights)) {
            Meaning meaning;
            meaning.type = type;
            meaning.kind = Interpretation::literal;
            meaning.range = true;
            // A range of universal bounds converts as its bounds do.
            meaning.convertible = type.kind == Type::Kind::universal_integer
                || type.kind == Type::Kind::universal_real;
            meaning.operands = { type, type };
            meaning.formals.resize(2U, vhdl::no_formal);
            result.list.push_back(std::move(meaning));
        }
        return result;
    }

    /// Whether every operand from `first` on is a discrete range: `L to R`,
    /// a range attribute or a discrete subtype mark (5.3.2.1, 8.5).
    [[nodiscard]] bool discrete_ranges(const Expression& e, const std::size_t first)
    {
        if (e.operands.size() <= first) {
            return false;
        }
        for (std::size_t index = first; index < e.operands.size(); ++index) {
            const auto* operand = node(e.operands[index]);
            if (operand != nullptr && range_node(*operand)) {
                continue;
            }
            const auto& found = interpret(e.operands[index]);
            if (found.unmodeled || found.list.empty()
                || std::ranges::any_of(found.list, [](const Meaning& meaning) {
                       return !meaning.range && !meaning.type_mark;
                   })) {
                return false;
            }
        }
        return true;
    }

    /// Whether an operand from `first` on is not typed by this pass: the
    /// node is then not typed either (no interpretation is decided on an
    /// operand that fits any type).
    /// Whether the actual `id` of a call is one the pass does not model. The
    /// parser's group of the subelement associations of one formal, or of a
    /// conversion formal `F(f) => a` (4.3.2.2, 6.5.7.1), has no type of its
    /// own: it is modeled when its actuals are, which then decide (12.5).
    [[nodiscard]] bool actual_unmodeled(const ExpressionId id)
    {
        // A group of subelement associations (6.5.7.1), and the group the
        // parser nests in it for a further selector, is unmodeled when one
        // of its actuals is.
        const auto* group = node(id);
        if (group != nullptr && group->kind == ExpressionKind::aggregate
            && (group->marker == Marker::vhdl_formal_subelements
                || group->marker == Marker::vhdl_formal_subelements_nested)) {
            const auto associations = group->associations;
            return std::ranges::any_of(associations, [&](const auto& association) {
                return !association.value.valid() || actual_unmodeled(association.value);
            });
        }
        return interpret(id).unmodeled;
    }

    [[nodiscard]] bool unmodeled_operand(const Expression& e, const std::size_t first)
    {
        for (std::size_t index = first; index < e.operands.size(); ++index) {
            if (interpret(e.operands[index]).unmodeled) {
                return true;
            }
        }
        return false;
    }

    /// The designator an operator node looks up (4.2, 9.2, 12.3): the symbol
    /// of the operator the parser assigned (Expression::operator_symbol,
    /// gate BD2 E7.0), interned once per operator.
    [[nodiscard]] static support::SymbolId operator_designator(const support::VhdlOperator op)
    {
        static const auto designators = [] {
            std::array<support::SymbolId, support::vhdl_operator_texts.size()> table { };
            for (std::size_t index { }; index < table.size(); ++index) {
                table[index] = support::vhdl_symbol(support::vhdl_operator_texts[index]);
            }
            return table;
        }();
        const auto index = static_cast<std::size_t>(op);
        return index < designators.size() ? designators[index] : designators.front();
    }

    /// The name of an operator symbol call `P."-"(x)` (4.2.1, 8.3): its
    /// expanded name selects the operator from P; an operator written as an
    /// expression has none (nullptr).
    [[nodiscard]] static const vhdl::Name* operator_name(const Expression& e)
    {
        return e.operator_symbol_call && e.referenced_name ? &*e.referenced_name : nullptr;
    }

    /// IEEE 1076-2019 6.5.2, 5.8.2-5.8.7: the operations designated
    /// `designator` that the anonymous formal generic type of an interface
    /// object implicitly declares (those of its class, as for a named
    /// interface type), for each such type an interpretation of an operand
    /// of `operands` (from `first`) has. The type is declared in the generic
    /// list of the subprogram or design entity the object belongs to, so
    /// its operations are visible wherever the object is (12.3); they have
    /// no declaration a lookup could find.
    [[nodiscard]] std::vector<Profile> anonymous_operations(
        const std::vector<ExpressionId>& operands, const std::size_t first,
        const support::SymbolId designator, const ScopeId scope)
    {
        std::vector<Profile> profiles;
        std::unordered_set<std::uint32_t> added;
        for (std::size_t index = first; index < operands.size(); ++index) {
            std::vector<DeclarationId> objects;
            for (const auto& meaning : interpret(operands[index]).list) {
                if (meaning.type.kind == Type::Kind::anonymous && !meaning.type_mark
                    && added.insert(meaning.type.interface_object.value()).second) {
                    objects.push_back(meaning.type.interface_object);
                }
            }
            for (const auto object : objects) {
                if (const auto* const declared = declaration(object)) {
                    auto implicit = operations_.implicit(*declared, designator, year(scope));
                    profiles.insert(profiles.end(), std::make_move_iterator(implicit.begin()),
                        std::make_move_iterator(implicit.end()));
                }
            }
        }
        return profiles;
    }

    /// Whether apply(profile, operands, {}, first) certainly fails: an
    /// operand whose formal has a known type has no interpretation of that
    /// type (apply's operand_cost check without names or conversions). A
    /// generic subprogram's profile is applied unchecked (apply's first
    /// case), so it never misfits here.
    [[nodiscard]] bool operator_operands_misfit(const Profile& profile,
        const std::vector<ExpressionId>& operands, const std::size_t first)
    {
        if (profile.source == Profile::Source::declaration) {
            if (const auto* found = declaration(profile.declaration);
                found != nullptr && generic_subprogram(*found)) {
                return false;
            }
        }
        for (std::size_t index { }; index + first < operands.size()
             && index < profile.parameters.size(); ++index) {
            const auto& want = profile.parameters[index];
            if (unknown_type(want)) {
                continue;
            }
            if (!operand_cost(operands[index + first], want)) {
                return true;
            }
        }
        return false;
    }

    Interpretations operation(const Expression& e, const support::SymbolId designator,
        const std::size_t first, const vhdl::Name* expanded_name = nullptr)
    {
        Interpretations result;
        // `P."+"(a, b)` (4.2.1, 8.3): the operator is selected from the
        // package P, not by visibility.
        const bool selected = expanded_name != nullptr && selected_parts(*expanded_name).size() > 1U;
        const char* unmodeled = nullptr;
        if (unmodeled_operand(e, first)) {
            unmodeled = "an operand is unmodeled";
        } else if (selected) {
            if (undeclared(selected_parts(*expanded_name).back(), scope_of(e), e.source,
                    *expanded_name)) {
                unmodeled = "the selected prefix declares no such operator (a package without declarations)";
            } else if (generic_named(selected_parts(*expanded_name).back(), scope_of(e), e.source,
                           *expanded_name)) {
                unmodeled = "the operator is selected from a generic-named prefix";
            }
        }
        std::optional<Resolution> visible;
        if (unmodeled == nullptr && !selected) {
            visible.emplace(lookup_.visible(designator, scope_of(e), regions_.begin(e.source)));
            if (visible->undeclared) {
                unmodeled = "a package without declarations supplies the operator";
            }
        }
        if (unmodeled != nullptr) {
            // An operator a package without declarations supplies (the
            // Synopsys packages, BD2) is census-counted, not typed.
            note_undecided(e, unmodeled);
            result.unmodeled = true;
            return result;
        }
        // The operator's overloads, then those of anonymous types of the
        // operands (in this order, as one list before).
        const auto candidates = overloads(designator, scope_of(e), e.source,
            selected ? expanded_name : nullptr, visible ? &*visible : nullptr);
        const auto anonymous = selected
            ? std::vector<Profile> { }
            : anonymous_operations(e.operands, first, designator, scope_of(e));
        for (const auto* list : { &candidates.profiles(), &anonymous }) {
            for (const auto& profile : *list) {
                if (profile.parameters.size() != e.operands.size() - first
                    || !function_profile(profile)) {
                    continue;
                }
                // apply() rejects a profile one of whose operands has no
                // interpretation of its formal's (known) type; that check
                // first, without apply's allocations (most of an operator's
                // overloads are other types' predefined operations).
                if (operator_operands_misfit(profile, e.operands, first)) {
                    if (lookup_verify_enabled() && apply(profile, e.operands, { }, first)) {
                        lookup_mismatch("vhdl typing operator prefilter");
                    }
                    continue;
                }
                if (auto meaning = apply(profile, e.operands, { }, first)) {
                    result.list.push_back(std::move(*meaning));
                }
            }
        }
        result = without_open(std::move(result));
        if (result.unmodeled) {
            note_undecided(e, "an interpretation has a parameter of unknown type (open)");
        }
        return result;
    }

    /// A node one of whose interpretations has a parameter of unknown type
    /// is not typed (its operands could fit that parameter).
    [[nodiscard]] static Interpretations without_open(Interpretations result)
    {
        if (std::ranges::any_of(result.list, [](const Meaning& meaning) { return meaning.open; })) {
            result.list.clear();
            result.unmodeled = true;
        }
        return result;
    }

    Interpretations call(const Expression& e)
    {
        Interpretations result;
        // A predefined attribute name: the prefix is operand 0 (16.2).
        if (!e.text.empty() && e.text.front() == '\'') {
            return attribute(e);
        }
        if (e.operator_symbol_call) {
            // 4.5.2, 9.3.4: an operator symbol call is the operator applied
            // to its actuals; its designator is the operator the parser
            // stored (gate BD2 E7.0), never its text. The parser makes such
            // a call an operator node; a call node without a stored
            // operator is not modeled.
            if (e.operator_symbol == support::VhdlOperator::none) {
                if (support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                    trace_typing(support::TraceChannel::vhdl_typing, e.source,
                        "operator symbol call '" + e.text
                            + "' has no stored operator: left untyped (unmodeled)");
                }
                result.unmodeled = true;
                return result;
            }
            return operation(e, operator_designator(e.operator_symbol), 0U, operator_name(e));
        }
        if (!e.referenced_name) {
            result.unmodeled = true;
            return result;
        }
        const auto& name = *e.referenced_name;
        const auto parts = selected_parts(name);
        if (parts.empty()) {
            result.unmodeled = true;
            return result;
        }
        // A type conversion `T(x)` (9.3.6) or an indexed name of an object.
        const auto served = served_mark(name);
        if (name.standard != support::StandardDeclaration::none
            || served != support::VhdlReflectionMember::none
            || (name.selected && name.overloads.size() <= 1U)) {
            std::optional<Meaning> prefix;
            if (name.standard != support::StandardDeclaration::none) {
                Meaning mark;
                mark.type = types_.of_standard(name.standard);
                mark.type_mark = true;
                prefix = mark;
            } else if (served != support::VhdlReflectionMember::none) {
                // A STD.REFLECTION type mark (2019 16.12): `index(1)`.
                Meaning mark;
                mark.type = Types::served(served);
                mark.type_mark = true;
                prefix = mark;
            } else if (const auto* found = declaration(*name.selected);
                       found != nullptr && !found->callable
                       && found->form != vhdl::DeclarationForm::enumeration_literal
                       && !found->alias_signature
                       && !selects_method(name, parts.back())) {
                // `rec.field(i)`: the object prefix with its element suffixes.
                Expression as_name = e;
                as_name.kind = ExpressionKind::name;
                as_name.operands.clear();
                auto named = this->name(as_name);
                if (named.list.size() == 1U) {
                    prefix = named.list.front();
                }
            }
            if (prefix && prefix->type_mark && discrete_ranges(e, 0U)) {
                // An index constraint (5.3.2.2): `T(1 to N)` is a subtype.
                if (types_.class_of(prefix->type) != TypeClass::array
                    || types_.dimensions(prefix->type) != e.operands.size()) {
                    // A type mark of no array type takes no index
                    // constraint (5.3.2.2): `T(x)` is a type conversion
                    // (9.3.6), whose operand is an expression (9.1).
                    if (e.operands.size() == 1U
                        && types_.class_of(prefix->type) != TypeClass::array
                        && types_.class_of(prefix->type) != TypeClass::access
                        && types_.class_of(prefix->type) != TypeClass::none) {
                        (void)report_no_value(e.operands.front(), false);
                    }
                    result.unmodeled = true;
                    return result;
                }
                Meaning meaning;
                meaning.type = prefix->type;
                meaning.kind = Interpretation::type_mark;
                meaning.type_mark = true;
                meaning.standard = name.standard;
                for (std::size_t dimension { }; dimension < e.operands.size(); ++dimension) {
                    meaning.operands.push_back(index_of(prefix->type, dimension));
                }
                meaning.formals.resize(e.operands.size(), vhdl::no_formal);
                result.list.push_back(std::move(meaning));
                return result;
            }
            if (prefix && prefix->type_mark) {
                if (e.operands.size() != 1U) {
                    // 9.3.6: a type conversion has one operand; a type mark
                    // with a list of expressions (no discrete range) is no
                    // index constraint either (5.3.2.2).
                    if (std::ranges::all_of(e.operands, [&](const ExpressionId operand) {
                            const auto* const written = node(operand);
                            if (written == nullptr || range_node(*written)) {
                                return false;
                            }
                            const auto& found = interpret(operand);
                            return !found.unmodeled && !found.list.empty()
                                && std::ranges::none_of(found.list, [](const Meaning& meaning) {
                                       return meaning.range || meaning.type_mark;
                                   });
                        })) {
                        report_once(e.id.value(), "FSIM-VHDL-CONV-001",
                            "the VHDL type conversion '" + shown(e)
                                + "' has more than one operand (IEEE 1076-2019 9.3.6)",
                            e.source);
                    }
                    result.unmodeled = true;
                    return result;
                }
                Meaning meaning;
                meaning.type = prefix->type;
                meaning.kind = Interpretation::conversion;
                meaning.standard = name.standard;
                meaning.operands.resize(1U); // typed without context (9.3.6)
                meaning.formals.resize(1U, vhdl::no_formal);
                result.list.push_back(std::move(meaning));
                return result;
            }
            if (prefix) {
                auto type = prefix->type;
                // The named object's own dereferences, and the prefix's
                // (8.4, 8.5: an indexed or slice name of an access value).
                auto dereferences = prefix->dereferences;
                if (types_.class_of(type) == TypeClass::access) {
                    type = types_.designated(type);
                    dereferences |= 1U;
                }
                if (types_.class_of(type) == TypeClass::array && e.operands.size() == 1U
                    && discrete_ranges(e, 0U)) {
                    // A slice (8.5).
                    const auto want = index_of(type, 0U);
                    const auto cost = operand_cost(e.operands.front(), want);
                    if (!cost) {
                        return result;
                    }
                    Meaning meaning;
                    meaning.type = type;
                    meaning.kind = Interpretation::slice;
                    meaning.declaration = prefix->declaration;
                    meaning.signal = prefix->signal;
                    meaning.dereferences = dereferences;
                    // The elements the suffixes of the call-form name
                    // `rec.field(a to b)` select (Name::element_positions).
                    meaning.element_positions = prefix->element_positions;
                    meaning.element_suffixes = prefix->element_suffixes;
                    meaning.all_suffixes = prefix->all_suffixes;
                    meaning.part_count = prefix->part_count;
                    meaning.object_parts = prefix->object_parts;
                    meaning.cost = *cost;
                    meaning.operands = { want };
                    meaning.formals.resize(1U, vhdl::no_formal);
                    result.list.push_back(std::move(meaning));
                    return result;
                }
                if (types_.class_of(type) == TypeClass::array
                    && types_.dimensions(type) == e.operands.size()) {
                    Meaning meaning;
                    meaning.type = types_.element(type);
                    meaning.kind = Interpretation::index;
                    meaning.declaration = prefix->declaration;
                    meaning.signal = prefix->signal;
                    meaning.dereferences = dereferences;
                    // The elements the suffixes of the call-form name
                    // `rec.field(i)` select (Name::element_positions).
                    meaning.element_positions = prefix->element_positions;
                    meaning.element_suffixes = prefix->element_suffixes;
                    meaning.all_suffixes = prefix->all_suffixes;
                    meaning.part_count = prefix->part_count;
                    meaning.object_parts = prefix->object_parts;
                    for (std::size_t dimension { }; dimension < e.operands.size(); ++dimension) {
                        const auto want = index_of(type, dimension);
                        const auto cost = operand_cost(e.operands[dimension], want);
                        if (!cost) {
                            return result;
                        }
                        meaning.cost += *cost;
                        meaning.operands.push_back(want);
                    }
                    meaning.formals.resize(e.operands.size(), vhdl::no_formal);
                    result.list.push_back(std::move(meaning));
                    return result;
                }
                result.unmodeled = true;
                return result;
            }
        }
        // A function call (a method of a protected object too, 5.6.2). Its
        // actuals decide among the overloads as a procedure call's do
        // (12.5): the group of the subelement associations of one formal
        // (6.5.7.1) is modeled when its actuals are, and OPEN supplies no
        // value (6.5.7.1: the formal's default is used), so it fits every
        // formal (operand_cost) and leaves the call typed.
        if (unmodeled_method(name, parts.back())
            || undeclared(parts.back(), scope_of(e), e.source, name)
            || generic_named(parts.back(), scope_of(e), e.source, name)
            || std::ranges::any_of(e.operands, [&](const ExpressionId operand) {
                   const auto* const actual = node(operand);
                   return !(actual != nullptr && vhdl::open_actual(*actual))
                       && actual_unmodeled(operand);
               })) {
            result.unmodeled = true;
            return result;
        }
        const auto candidates = overloads(parts.back(), scope_of(e), e.source, &name);
        const auto anonymous = parts.size() == 1U
            ? anonymous_operations(e.operands, 0U, parts.back(), scope_of(e))
            : std::vector<Profile> { };
        for (const auto* list : { &candidates.profiles(), &anonymous }) {
            for (const auto& profile : *list) {
                if (!function_profile(profile)) {
                    continue;
                }
                if (auto meaning = apply(profile, e.operands, e.argument_symbols, 0U)) {
                    meaning->dereferences = method_dereferences(name);
                    result.list.push_back(std::move(*meaning));
                }
            }
        }
        // A call without actuals whose result is indexed: `f(i)` with an f
        // every formal of which has a default, returning an array (8.4,
        // 4.2.2.1).
        for (const auto& profile : overloads(parts.back(), scope_of(e), e.source, &name)) {
            if (!profile.result
                || !std::ranges::all_of(profile.defaults, [](const bool d) { return d; })
                || profile.defaults.size() != profile.parameters.size()
                || types_.class_of(profile.result) != TypeClass::array
                || types_.dimensions(profile.result) != e.operands.size()
                || !e.argument_names.empty()) {
                continue;
            }
            Meaning meaning;
            meaning.type = types_.element(profile.result);
            meaning.kind = Interpretation::index;
            meaning.declaration = profile.declaration;
            meaning.standard = profile.standard;
            // A parameterless STD.REFLECTION method (2019 16.12) has no
            // declaration: the call node stores its method row (store()).
            meaning.served_method = profile.served_method;
            meaning.served_receiver_methods = profile.served_receiver_methods;
            bool ok = true;
            for (std::size_t dimension { }; dimension < e.operands.size(); ++dimension) {
                const auto want = index_of(profile.result, dimension);
                const auto cost = operand_cost(e.operands[dimension], want);
                if (!cost) {
                    ok = false;
                    break;
                }
                meaning.cost += *cost;
                meaning.operands.push_back(want);
            }
            meaning.formals.resize(e.operands.size(), vhdl::no_formal);
            if (ok) {
                result.list.push_back(std::move(meaning));
            }
        }
        return without_open(std::move(result));
    }

    /// Whether the prefix of an indexed or slice name is a type conversion
    /// (9.3.6), which is neither a name nor a function call (8.1): reported.
    bool conversion_prefix(const Expression& e, const Interpretations& prefix)
    {
        if (prefix.list.size() != 1U
            || prefix.list.front().kind != Interpretation::conversion) {
            return false;
        }
        report_once(e.id.value(), "FSIM-VHDL-TYPE-007",
            "the prefix of an indexed or slice name is a type conversion, which "
            "is neither a name nor a function call (IEEE 1076-2019 8.1)",
            e.source);
        return true;
    }

    Interpretations index(const Expression& e)
    {
        Interpretations result;
        if (e.operands.empty()) {
            result.unmodeled = true;
            return result;
        }
        const auto& prefix = interpret(e.operands.front());
        if (prefix.unmodeled || conversion_prefix(e, prefix)) {
            result.unmodeled = true;
            return result;
        }
        for (const auto& candidate : prefix.list) {
            auto type = candidate.type;
            if (types_.class_of(type) == TypeClass::access) {
                type = types_.designated(type);
            }
            if (types_.class_of(type) == TypeClass::array && e.operands.size() == 2U
                && discrete_ranges(e, 1U)) {
                if (candidate.type_mark && type != candidate.type) {
                    continue; // an access type mark takes no index constraint here
                }
                const auto want = index_of(type, 0U);
                const auto cost = operand_cost(e.operands[1], want);
                if (!cost) {
                    continue;
                }
                Meaning meaning;
                meaning.type = type;
                // A type mark with a discrete range is an index constraint
                // (5.3.2.2): `T(r)` denotes a subtype of T, not a slice (8.5).
                meaning.kind = candidate.type_mark ? Interpretation::type_mark
                                                   : Interpretation::slice;
                meaning.type_mark = candidate.type_mark;
                meaning.signal = candidate.signal;
                meaning.dereferences = !candidate.type_mark && !(type == candidate.type) ? 1U : 0U;
                meaning.operands = { candidate.type, want };
                meaning.cost = candidate.cost + *cost;
                result.list.push_back(std::move(meaning));
                continue;
            }
            if (types_.class_of(type) != TypeClass::array
                || types_.dimensions(type) != e.operands.size() - 1U) {
                continue;
            }
            Meaning meaning;
            meaning.type = types_.element(type);
            meaning.kind = Interpretation::index;
            meaning.signal = candidate.signal;
            meaning.dereferences = !candidate.type_mark && !(type == candidate.type) ? 1U : 0U;
            meaning.operands.push_back(candidate.type);
            meaning.cost = candidate.cost;
            bool ok = true;
            for (std::size_t dimension { }; dimension + 1U < e.operands.size(); ++dimension) {
                const auto want = index_of(type, dimension);
                const auto cost = operand_cost(e.operands[dimension + 1U], want);
                if (!cost) {
                    ok = false;
                    break;
                }
                meaning.cost += *cost;
                meaning.operands.push_back(want);
            }
            if (ok) {
                result.list.push_back(std::move(meaning));
            }
        }
        return result;
    }

    Interpretations slice(const Expression& e)
    {
        Interpretations result;
        if (e.operands.size() != 3U) {
            result.unmodeled = true;
            return result;
        }
        const auto& prefix = interpret(e.operands.front());
        if (prefix.unmodeled || conversion_prefix(e, prefix)) {
            result.unmodeled = true;
            return result;
        }
        for (const auto& candidate : prefix.list) {
            auto type = candidate.type;
            if (types_.class_of(type) == TypeClass::access) {
                type = types_.designated(type);
            }
            if (types_.class_of(type) != TypeClass::array || types_.dimensions(type) != 1U
                || (candidate.type_mark && type != candidate.type)) {
                continue;
            }
            const auto want = index_of(type, 0U);
            const auto left = operand_cost(e.operands[1], want);
            const auto right = operand_cost(e.operands[2], want);
            if (!left || !right) {
                continue;
            }
            Meaning meaning;
            meaning.type = type;
            // `T(L to R)` with a type mark T is an index constraint
            // (5.3.2.2): a subtype of T, not a slice (8.5).
            meaning.kind = candidate.type_mark ? Interpretation::type_mark
                                               : Interpretation::slice;
            meaning.type_mark = candidate.type_mark;
            meaning.signal = candidate.signal;
            meaning.dereferences = !candidate.type_mark && !(type == candidate.type) ? 1U : 0U;
            meaning.operands = { candidate.type, want, want };
            meaning.cost = candidate.cost + *left + *right;
            result.list.push_back(std::move(meaning));
        }
        return result;
    }

    Interpretations conditional(const Expression& e)
    {
        Interpretations result;
        if (e.operands.size() != 3U) {
            result.unmodeled = true;
            return result;
        }
        const auto boolean = standard_type(support::StandardDeclaration::boolean);
        // The type of a conditional expression is that of its values, from
        // the context (9.3.8, 12.5): every type some value can have and every
        // value fits (a universal value converts, 9.3.6).
        std::vector<Type> types;
        // The pseudo kinds every value can have (string literals,
        // aggregates, null): the context then gives the type (9.3.2).
        std::optional<std::vector<Pseudo>> pseudos;
        for (const auto value : { e.operands[1], e.operands[2] }) {
            const auto found = interpret(value); // copy: the map may grow
            if (found.unmodeled) {
                result.unmodeled = true;
                return result;
            }
            std::vector<Pseudo> kinds;
            for (const auto& candidate : found.list) {
                if (candidate.pseudo == Pseudo::none && candidate.type
                    && std::ranges::find(types, candidate.type) == types.end()) {
                    types.push_back(candidate.type);
                }
                if (candidate.pseudo == Pseudo::none || candidate.pseudo == Pseudo::allocator) {
                    continue;
                }
                const auto has = [&](const Pseudo kind) {
                    return pseudos && std::ranges::find(*pseudos, kind) != pseudos->end();
                };
                // Every type a string literal fits (a one-dimensional
                // character array, 9.3.2) an aggregate fits too: a string
                // literal and an aggregate share the string literal's kind
                // (`v := (others => '1') when c else "1111ZZZZ";`, 10.5.3).
                auto kind = candidate.pseudo;
                if (pseudos && !has(kind)) {
                    if ((kind == Pseudo::aggregate && has(Pseudo::string))
                        || (kind == Pseudo::string && has(Pseudo::aggregate))) {
                        kind = Pseudo::string;
                    } else {
                        continue;
                    }
                }
                if (std::ranges::find(kinds, kind) == kinds.end()) {
                    kinds.push_back(kind);
                }
            }
            pseudos = std::move(kinds);
        }
        if (types.empty() && pseudos) {
            for (const auto pseudo : *pseudos) {
                Meaning meaning;
                meaning.pseudo = pseudo;
                meaning.kind = Interpretation::operation;
                meaning.operands = { boolean, Type { }, Type { } };
                result.list.push_back(std::move(meaning));
            }
            return result;
        }
        for (const auto& type : types) {
            const auto then_cost = operand_cost(e.operands[1], type);
            const auto else_cost = then_cost ? operand_cost(e.operands[2], type) : std::nullopt;
            if (!then_cost || !else_cost) {
                continue;
            }
            Meaning meaning;
            meaning.type = type;
            meaning.kind = Interpretation::operation;
            meaning.operands = { boolean, type, type };
            meaning.cost = *then_cost + *else_cost;
            // 9.3.6, 9.3.8: universal values convert to the context's type.
            meaning.convertible = type.kind == Type::Kind::universal_integer
                || type.kind == Type::Kind::universal_real;
            result.list.push_back(std::move(meaning));
        }
        return result;
    }

    Interpretations physical(const Expression& e)
    {
        Interpretations result;
        const auto symbol = support::vhdl_symbol(e.marker_argument);
        const auto scope = scope_of(e);
        const auto at = regions_.begin(e.source);
        // A unit name written as an expanded name (`5 work.p.cm`, 5.2.4.1,
        // 8.3): its prefix denotes a library, a primary unit or a region by
        // visibility, and the unit is selected from it; else the unit name
        // is a simple name resolved by visibility (12.3).
        Resolution resolution;
        const auto* const written = e.referenced_name && !e.referenced_name->spelling.empty()
            ? &*e.referenced_name
            : nullptr;
        if (written == nullptr) {
            resolution = lookup_.visible(symbol, scope, at);
        } else {
            // As name analysis resolves an expanded name (resolve_ordinary):
            // a library prefix is denoted through its logical name (13.2),
            // not a visible declaration, so the denotation decides.
            const auto parts = selected_parts(*written);
            auto denotation = parts.size() >= 2U
                ? lookup_.denote(parts.front(), scope, at, resolution)
                : Denotation { };
            for (std::size_t i = 1; i < parts.size(); ++i) {
                if (denotation.kind == Denotation::Kind::none
                    || denotation.kind == Denotation::Kind::object) {
                    resolution = Resolution { };
                    break;
                }
                resolution = lookup_.member(denotation, parts[i], scope);
                if (resolution.status != Visibility::found) {
                    break;
                }
                denotation = lookup_.denote(resolution);
            }
            if (parts.size() < 2U) {
                resolution = Resolution { };
            }
        }
        // The unit name a physical literal uses (5.2.4.1): a declared unit
        // (its declaration) or a unit of STD.STANDARD.TIME (its row).
        struct Found {
            Type type;
            DeclarationId declaration;
            support::StandardDeclaration standard { support::StandardDeclaration::none };
        };
        std::vector<Found> found;
        for (const auto& entry : resolution.standard) {
            if (entry.kind == StandardEntry::Kind::unit) {
                found.push_back({ types_.of_standard(entry.declaration), { }, entry.declaration });
            }
        }
        for (const auto id : resolution.candidates) {
            if (const auto unit = physical_units_.find(id.value()); unit != physical_units_.end()) {
                found.push_back({ Types::declared(unit->second), id, support::StandardDeclaration::none });
            }
        }
        for (const auto& [type, declaration, standard] : found) {
            Meaning meaning;
            meaning.type = type;
            meaning.declaration = declaration;
            meaning.standard = standard;
            meaning.kind = Interpretation::physical_literal;
            meaning.operands.resize(e.operands.size()); // the abstract literal
            meaning.formals.resize(e.operands.size(), vhdl::no_formal);
            result.list.push_back(std::move(meaning));
        }
        if (result.list.empty()) {
            // The unit name is a name (5.2.4.1) resolved by visibility like
            // any other (12.3): no visible declaration of it is an error.
            if (resolution.status == Visibility::not_found
                && !reported_.contains(e.id.value())) {
                if (quiet_ == 0U) {
                    reported_.insert(e.id.value());
                }
                error("FSIM-VHDL-NAME-001",
                    "no visible declaration of '"
                        + (written != nullptr ? written->spelling : e.marker_argument) + "'",
                    e.source);
            }
            result.unmodeled = true;
        }
        return result;
    }

    /// The type a type mark name (a qualified expression's or allocator's)
    /// denotes.
    [[nodiscard]] Type mark_type(const vhdl::Name& mark)
    {
        if (mark.standard != support::StandardDeclaration::none) {
            return types_.of_standard(mark.standard);
        }
        // A type of the compiler-served STD.REFLECTION (2019 16.12), which
        // has no declaration: the type its stored member is.
        if (const auto served = served_mark(mark);
            served != support::VhdlReflectionMember::none) {
            return Types::served(served);
        }
        if (mark.selected) {
            if (const auto* found = declaration(*mark.selected)) {
                return types_.of_type_declaration(*found);
            }
        }
        return { };
    }

    Interpretations qualified(const Expression& e)
    {
        Interpretations result;
        const auto* mark = e.qualified_type_mark ? &*e.qualified_type_mark
            : e.referenced_name ? &*e.referenced_name
                                : nullptr;
        const auto type = mark == nullptr ? Type { } : mark_type(*mark);
        if (!type || e.operands.size() != 1U) {
            result.unmodeled = true;
            return result;
        }
        Meaning meaning;
        meaning.type = type;
        meaning.kind = Interpretation::qualified;
        meaning.operands = { type };
        meaning.formals.resize(1U, vhdl::no_formal);
        result.list.push_back(std::move(meaning));
        return result;
    }

    /// An external name (8.7): the object it denotes has the type of its
    /// subtype indication's type mark; its path (operand 0) is resolved at
    /// elaboration, not typed here.
    Interpretations external(const Expression& e)
    {
        Interpretations result;
        // The subtype indication is operand 1 (a vhdl_subtype node holding
        // its mark as analysis resolved it).
        const auto* const subtype = e.operands.size() == 2U ? node(e.operands[1]) : nullptr;
        const auto* const mark = e.qualified_type_mark ? &*e.qualified_type_mark
            : subtype != nullptr && subtype->marker == Marker::vhdl_subtype
                && subtype->qualified_type_mark
            ? &*subtype->qualified_type_mark
            : nullptr;
        const auto type = mark != nullptr ? mark_type(*mark) : Type { };
        if (!type) {
            result.unmodeled = true;
            return result;
        }
        Meaning meaning;
        meaning.type = type;
        meaning.kind = Interpretation::object;
        meaning.operands = { Type { }, type };
        meaning.formals.resize(e.operands.size(), vhdl::no_formal);
        result.list.push_back(std::move(meaning));
        return result;
    }

    Interpretations allocator(const Expression& e)
    {
        Interpretations result;
        if (e.operands.empty()) {
            result.unmodeled = true;
            return result;
        }
        const auto* subtype = node(e.operands.front());
        const auto* mark = subtype == nullptr ? nullptr
            : subtype->qualified_type_mark ? &*subtype->qualified_type_mark
            : subtype->referenced_name     ? &*subtype->referenced_name
                                           : nullptr;
        const auto type = mark == nullptr ? Type { } : mark_type(*mark);
        if (!type) {
            result.unmodeled = true;
            return result;
        }
        Meaning meaning;
        meaning.pseudo = Pseudo::allocator;
        meaning.designated = type;
        meaning.kind = Interpretation::allocator;
        meaning.operands.resize(e.operands.size());
        if (e.operands.size() > 1U) {
            meaning.operands[1] = type; // the qualified initial value
        }
        meaning.formals.resize(e.operands.size(), vhdl::no_formal);
        result.list.push_back(std::move(meaning));
        return result;
    }

    /// 8.3: `F.e`, F the simple name of one function and the name outside
    /// it, selects an element of the record F's call without actuals
    /// returns: reported when the result type is a scalar or array type, or
    /// a record type without that element (an expanded name of F's own
    /// declarations is written only within F). True when reported.
    bool report_function_result_selection(const Expression& e, const support::SymbolId element)
    {
        const auto* const prefix = node(e.operands.front());
        if (e.marker != Marker::vhdl_member || prefix == nullptr
            || prefix->kind != ExpressionKind::name || !prefix->referenced_name) {
            return false;
        }
        const auto& name = *prefix->referenced_name;
        if (!name.analyzed || name.overloads.size() != 1U || name.selected_parts != 0U) {
            return false;
        }
        const auto* const function = declaration(name.overloads.front());
        if (function == nullptr || !function->callable || !function->callable->function
            || !function->callable->return_type) {
            return false;
        }
        if (function->nested_scope
            && semantic::scope_within(design_.semantics, scope_of(e), *function->nested_scope)) {
            return false;
        }
        const auto result = types_.of_subtype(*function->callable->return_type);
        if (unknown_type(result)) {
            return false;
        }
        switch (types_.class_of(result)) {
        case TypeClass::record:
            if (!types_.lacks_record_element(result, element)) {
                return false;
            }
            break;
        case TypeClass::enumeration:
        case TypeClass::integer:
        case TypeClass::floating:
        case TypeClass::physical:
        case TypeClass::array:
            break;
        default:
            return false; // access, protected, file: selected through the value
        }
        report_once(e.id.value(), "FSIM-VHDL-NAME-010",
            "expanded name '" + prefix->text + "." + e.marker_argument
                + "' does not denote a declaration of the construct named by its prefix, "
                  "nor an element of the function's result (IEEE 1076-2019 8.3)",
            e.source);
        return true;
    }

    Interpretations member(const Expression& e)
    {
        Interpretations result;
        if (e.operands.size() != 1U) {
            result.unmodeled = true;
            return result;
        }
        if (report_function_result_selection(e, support::vhdl_symbol(e.marker_argument.empty()
                    ? std::string_view { e.text }
                    : std::string_view { e.marker_argument }))) {
            result.unmodeled = true;
            return result;
        }
        const auto& prefix = interpret(e.operands.front());
        if (prefix.unmodeled) {
            result.unmodeled = true;
            return result;
        }
        const auto element = support::vhdl_symbol(e.marker_argument.empty()
                ? std::string_view { e.text }
                : std::string_view { e.marker_argument });
        for (const auto& candidate : prefix.list) {
            auto type = candidate.type;
            const bool dereferenced = types_.class_of(type) == TypeClass::access;
            if (dereferenced) {
                type = types_.designated(type);
            }
            const auto selected = types_.record_element(type, element);
            if (!selected) {
                continue;
            }
            Meaning meaning;
            meaning.type = selected;
            meaning.dereferences = dereferenced ? 1U : 0U;
            meaning.kind = Interpretation::member;
            meaning.signal = candidate.signal;
            meaning.operands = { candidate.type };
            meaning.cost = candidate.cost;
            result.list.push_back(std::move(meaning));
        }
        if (result.list.empty()) {
            result.unmodeled = true; // e.g. a protected method (5.6.2)
        }
        return result;
    }

    Interpretations dereference(const Expression& e)
    {
        Interpretations result;
        if (e.operands.size() != 1U) {
            result.unmodeled = true;
            return result;
        }
        const auto& prefix = interpret(e.operands.front());
        if (prefix.unmodeled) {
            result.unmodeled = true;
            return result;
        }
        for (const auto& candidate : prefix.list) {
            if (types_.class_of(candidate.type) != TypeClass::access) {
                continue;
            }
            Meaning meaning;
            meaning.type = types_.designated(candidate.type);
            meaning.kind = Interpretation::dereference;
            meaning.operands = { candidate.type };
            meaning.cost = candidate.cost;
            result.list.push_back(std::move(meaning));
        }
        return result;
    }

    // A user-defined attribute name `x'a` (7.2, 16.2.1): its designator
    // denotes an attribute declaration by visibility (6.7, 12.3); the value
    // has the type of that declaration's subtype. The prefix is a named
    // entity (7.2), not typed here.
    Interpretations user_attribute(const Expression& e, const support::SymbolId designator)
    {
        Interpretations result;
        const auto resolution = lookup_.visible(designator, scope_of(e), regions_.begin(e.source));
        const vhdl::Declaration* found = nullptr;
        for (const auto id : resolution.candidates) {
            const auto* candidate = declaration(id);
            if (candidate == nullptr
                || candidate->form != vhdl::DeclarationForm::attribute_declaration) {
                continue;
            }
            if (found != nullptr) {
                result.unmodeled = true;
                return result;
            }
            found = candidate;
        }
        const auto type = found != nullptr && found->subtype
            ? types_.of_subtype(*found->subtype) : Type { };
        if (!type || e.operands.size() != 1U) {
            result.unmodeled = true;
            return result;
        }
        Meaning meaning;
        meaning.type = type;
        meaning.kind = Interpretation::attribute;
        meaning.declaration = found->id;
        meaning.operands.resize(1U);
        meaning.formals.resize(1U, vhdl::no_formal);
        unmodeled_.insert(e.operands.front().value());
        result.list.push_back(std::move(meaning));
        return result;
    }

    // ---- user-defined attribute names (7.2, 8.6) ------------------------

    /// A named entity an attribute specification can decorate (7.2): a
    /// declaration (aliases followed, 6.6, 8.6), a design unit, or a
    /// statement label without a declaration of its own (11.1). `region`
    /// is the declarative region whose attribute specifications may
    /// decorate it; `designator` the simple name of a unit or label.
    struct AttributedEntity {
        enum class Kind : std::uint8_t { declaration, unit, label };
        Kind kind { Kind::declaration };
        DeclarationId declaration;
        UnitId unit;
        ScopeId region;
        support::SymbolId designator;
    };

    /// Whether `e` is a user-defined attribute name the parser wrote
    /// (`x'a`, operand 0 the prefix) and typing has not given its value.
    [[nodiscard]] bool unbound_user_attribute(const Expression& e) const
    {
        if (e.user_attribute_value || e.kind != vhdl::ExpressionKind::call
            || e.marker != support::ExpressionMarker::none || e.operands.size() != 1U
            || e.text.size() < 2U || e.text.front() != '\'') {
            return false;
        }
        return !predefined_attribute(
            support::vhdl_symbol(std::string_view { e.text }.substr(1U)), year(e.scope));
    }

    /// 7.2, 8.6: every user-defined attribute name of the units typed here
    /// becomes the qualified expression of its attribute's type mark whose
    /// operand is a copy of the value of the specification decorating the
    /// named entity its prefix denotes (bind_user_attribute).
    void bind_user_attribute_names()
    {
        std::vector<ExpressionId> names;
        for (const auto position : owned_positions(&CompiledVhdlUnitItems::expressions)) {
            const auto& e = design_.vhdl_hir.expressions()[position];
            if (unbound_user_attribute(e)) {
                names.push_back(e.id);
            }
        }
        for (const auto id : names) {
            bind_user_attribute(id, 0U);
        }
    }

    /// The attribute name `id` (`x'a`): the named entity its prefix
    /// denotes as name analysis stored it (with the signature after it,
    /// 8.6), and the attribute specification decorating that entity with an
    /// attribute whose simple name is the designator (12.3 i: the attribute
    /// is visible by selection there; 7.2: the specification is declared in
    /// the declarative part that declares the entity and precedes the name).
    /// The node becomes the qualified expression of the attribute
    /// declaration's type mark (6.7, 9.3.5; the mark as analysis resolved it
    /// where the attribute is declared) whose operand is a copy of the
    /// specification's value; the copy keeps the specification's names and
    /// text positions (12.3).
    void bind_user_attribute(const ExpressionId id, const unsigned depth)
    {
        const auto* const found = node(id);
        if (found == nullptr || !unbound_user_attribute(*found)) {
            return;
        }
        const Expression written = *found;
        const auto designator_text = std::string { std::string_view { written.text }.substr(1U) };
        const auto designator = support::vhdl_symbol(designator_text);
        const auto at = regions_.begin(written.source);
        const auto* const prefix = node(written.operands.front());
        if (prefix == nullptr || !prefix->referenced_name) {
            return;
        }
        const auto prefix_name = *prefix->referenced_name;
        const auto prefix_text = std::string { prefix_name.spelling.empty()
                ? prefix_name.text() : std::string_view { prefix_name.spelling } };
        if (prefix_name.selected_parts != 0U) {
            report_once(id.value(), "FSIM-VHDL-ATTR-002",
                "the prefix of the attribute name '" + prefix_text + "'" + designator_text
                    + "' denotes an element of an object, which no attribute decorates "
                      "(IEEE 1076-2019 8.6)",
                written.source);
            return;
        }
        const auto entities = attributed_entities(prefix_name, written);
        // The specifications decorating each entity the prefix denotes.
        std::vector<const vhdl::Declaration*> decorated;
        for (const auto& entity : entities) {
            const auto specifications = decorating_specifications(entity, designator, at);
            decorated.insert(decorated.end(), specifications.begin(), specifications.end());
        }
        if (decorated.size() > 1U
            || (decorated.size() == 1U && entities.size() > 1U)) {
            report_once(id.value(), "FSIM-VHDL-ATTR-002",
                "the attribute name '" + prefix_text + "'" + designator_text
                    + "' is ambiguous: its prefix denotes several named entities (overloaded "
                      "subprograms or enumeration literals a signature selects one of), or "
                      "several attributes of that name decorate it (IEEE 1076-2019 8.6, 12.3)",
                written.source);
            return;
        }
        if (decorated.empty()) {
            // An attribute of that name visible where the name is written
            // (an attribute declaration or STD.STANDARD's FOREIGN) decorates
            // no named entity the prefix denotes (7.2 NOTE 1); otherwise the
            // designator names no attribute at all.
            const auto visible = lookup_.visible(designator, scope_of(written), at);
            const auto declared = std::ranges::any_of(visible.candidates,
                                      [&](const DeclarationId candidate) {
                                          const auto* const found = declaration(candidate);
                                          return found != nullptr
                                              && found->form
                                                  == vhdl::DeclarationForm::attribute_declaration;
                                      })
                || std::ranges::any_of(visible.standard, [](const StandardEntry& entry) {
                       return entry.kind == StandardEntry::Kind::attribute;
                   });
            if (declared) {
                report_once(id.value(), "FSIM-VHDL-ATTR-002",
                    "'" + prefix_text + "' has no attribute '" + designator_text
                        + "': no attribute specification of it decorates the named entity '"
                        + prefix_text + "' before this name (IEEE 1076-2019 7.2, 8.6)",
                    written.source);
            } else {
                report_once(id.value(), "FSIM-VHDL-SEM-030",
                    "'" + designator_text
                        + "' is no predefined attribute, no attribute of that name decorates '"
                        + prefix_text
                        + "', and no attribute declaration of it is visible (IEEE 1076-2019 "
                          "8.6, 12.3)",
                    written.source);
            }
            return;
        }
        const auto* const specification = decorated.front();
        const auto value = specification->attribute->value
            ? specification->attribute->value
            : specification->initializer;
        // The attribute the specification's designator denotes where it is
        // written (7.2): an attribute declaration, or STD.STANDARD's FOREIGN.
        const auto& specified = *specification->attribute->designator;
        const auto* const attribute
            = specified.selected ? declaration(*specified.selected) : nullptr;
        const auto standard = specified.standard;
        // The attribute declaration's type mark, as name analysis resolved
        // it where the attribute is declared (6.7); FOREIGN's is STRING.
        std::optional<vhdl::Name> mark;
        if (attribute != nullptr) {
            const auto* const subtype = attribute->attribute && attribute->attribute->subtype
                ? &*attribute->attribute->subtype
                : attribute->subtype ? &*attribute->subtype : nullptr;
            if (subtype != nullptr && subtype->written_type_mark
                && subtype->written_type_mark->analyzed) {
                mark = *subtype->written_type_mark;
            }
        } else if (standard == support::StandardDeclaration::attribute_foreign) {
            vhdl::Name string;
            string.spelling = "string";
            string.canonical = "string";
            string.symbol = support::vhdl_symbol("string");
            string.standard = support::StandardDeclaration::string;
            string.analyzed = true;
            mark = std::move(string);
        }
        if (!value || !mark) {
            return;
        }
        if (support::trace_enabled(support::TraceChannel::vhdl_typing)) {
            trace_typing(support::TraceChannel::vhdl_typing, written.source,
                "user attribute '" + designator_text + "' of '" + prefix_text
                    + "': the value of the specification at "
                    + trace_source_text(design_.semantics, specification->source));
        }
        // A user-defined attribute name in the value is given its own value
        // first (where the specification is written), then copied.
        if (depth > 64U) {
            report_once(id.value(), "FSIM-VHDL-ATTR-002",
                "the value of attribute '" + designator_text + "' of '" + prefix_text + "' depends on itself (IEEE 1076-2019 7.2)",
                written.source);
            return;
        }
        for (const auto inner : value_nodes(*value)) {
            bind_user_attribute(inner, depth + 1U);
        }
        // The value takes the place of the prefix, which no node refers to
        // once the attribute name denotes the value (a prefix is one name
        // node: 8.6, its element forms are rejected above).
        const auto copy = copy_value(*value, written.scope, written.origin, written.operands.front());
        if (support::trace_enabled(support::TraceChannel::vhdl_typing)) {
            trace_typing(support::TraceChannel::vhdl_typing, written.source,
                "user attribute '" + designator_text + "' of '" + prefix_text + "': value node #"
                    + std::to_string(copy.value())
                    + (copy == written.operands.front() ? " replaces the prefix node"
                                                       : " is a new node"));
        }
        auto& target = *node(id);
        mark->source = written.source;
        target.text.clear();
        target.marker = support::ExpressionMarker::vhdl_qualified;
        target.marker_argument = mark->spelling.empty() ? std::string { mark->text() }
                                                        : mark->spelling;
        target.referenced_name = *mark;
        target.qualified_type_mark = std::move(*mark);
        target.operands = { copy };
        target.nominal_type.clear();
        target.attribute_signature.reset();
        target.user_attribute_value = true;
    }

    /// 7.2: "An attribute specification for an attribute of a design unit
    /// (i.e., an entity declaration, an architecture, a configuration, or a
    /// package) shall appear immediately within the declarative part of
    /// that design unit." A specification of one of those entity classes
    /// in a design unit of another kind, in a region nested in the design
    /// unit's (a block, process or subprogram), or naming a design unit
    /// other than the one it is written in, is FSIM-VHDL-SEM-118. The design unit
    /// is the one whose region holds the specification (a package body's
    /// is its package's, 12.1 d); a package declared as a declarative item
    /// (4.7) is no design unit.
    void check_design_unit_specifications()
    {
        using Class = support::VhdlEntityClass;
        for (const auto position : owned_positions(&CompiledVhdlUnitItems::declarations)) {
            const auto& d = design_.vhdl_hir.declarations()[position];
            if (d.form != vhdl::DeclarationForm::attribute_specification || !d.attribute) {
                continue;
            }
            const auto& profile = *d.attribute;
            std::optional<vhdl::UnitKind> required;
            switch (profile.entity_class_kind) {
            case Class::entity:
                required = vhdl::UnitKind::entity;
                break;
            case Class::architecture:
                required = vhdl::UnitKind::architecture;
                break;
            case Class::package:
                required = vhdl::UnitKind::package;
                break;
            case Class::configuration:
                required = vhdl::UnitKind::configuration;
                break;
            default:
                break;
            }
            const auto* const unit = required ? regions_.unit_of(d.scope) : nullptr;
            if (unit == nullptr) {
                continue;
            }
            // Immediately within: the unit's own region, not a block,
            // process or subprogram in it (vests tc3106).
            bool outside = unit->kind != *required || unit->scope != d.scope;
            if (!outside && profile.name_list == support::VhdlEntityNameList::designators) {
                const auto unit_symbol = support::vhdl_symbol(
                    support::encode_vhdl_identifier(unit->name, unit->extended_name));
                for (const auto& written : profile.entity_names) {
                    const auto parts = selected_parts(written);
                    if (parts.size() == 1U && parts.front() != unit_symbol) {
                        outside = true;
                    }
                }
            }
            if (outside) {
                error("FSIM-VHDL-SEM-118",
                    "an attribute of a design unit must be specified in that unit's own "
                    "declarative part (IEEE 1076-2019 7.2)",
                    d.source);
            }
        }
    }

    // ---- the FOREIGN attribute (7.2, 16.3, 20.2.4) ----------------------

    /// The value of a FOREIGN specification when it is a string literal.
    [[nodiscard]] std::optional<std::string> foreign_value(
        const vhdl::Declaration& specification) const
    {
        const auto value = specification.attribute->value
            ? specification.attribute->value
            : specification.initializer;
        const auto* const found = value ? design_.vhdl_hir.find_expression(*value) : nullptr;
        if (found == nullptr || !found->decoded_string) {
            return std::nullopt;
        }
        return *found->decoded_string;
    }

    /// 7.2, 20.2.4 (14.4.1, 20.4.2): each subprogram declaration and each
    /// architecture of the units typed here that an attribute specification
    /// of STD.STANDARD's FOREIGN decorates is foreign, with that
    /// specification's value; the first specification decorating an entity
    /// gives it (an `others` one decorates only entities no earlier one
    /// named). Then each subprogram body of these units completing a foreign
    /// declaration (4.10: in the same region, or in the package declaration
    /// a package body's region extends, 12.1 d) is foreign with its value.
    void mark_foreign()
    {
        using Form = vhdl::DeclarationForm;
        using Class = support::VhdlEntityClass;
        std::vector<std::pair<DeclarationId, std::optional<std::string>>> subprograms;
        std::unordered_set<std::uint32_t> named;
        std::vector<std::pair<const vhdl::Unit*, std::optional<std::string>>> architectures;
        const auto positions = owned_positions(&CompiledVhdlUnitItems::declarations);
        std::unordered_set<std::uint32_t> owned;
        owned.reserve(positions.size());
        for (const auto position : positions) {
            owned.insert(design_.vhdl_hir.declarations()[position].id.value());
        }
        const auto subprogram = [](const vhdl::Declaration& d) {
            return d.callable && (d.form == Form::function || d.form == Form::procedure);
        };
        for (const auto position : positions) {
            const auto& d = design_.vhdl_hir.declarations()[position];
            if (d.form != Form::attribute_specification || !d.attribute
                || !d.attribute->designator || !d.attribute->designator->analyzed
                || d.attribute->designator->standard
                    != support::StandardDeclaration::attribute_foreign) {
                continue;
            }
            const auto& profile = *d.attribute;
            const auto value = foreign_value(d);
            if (profile.entity_class_kind == Class::architecture) {
                const auto* const unit = regions_.unit_of(d.scope);
                if (unit == nullptr || unit->scope != d.scope
                    || unit->kind != vhdl::UnitKind::architecture) {
                    continue;
                }
                AttributedEntity entity;
                entity.kind = AttributedEntity::Kind::unit;
                entity.unit = unit->id;
                entity.region = d.scope;
                entity.designator = support::vhdl_symbol(
                    support::encode_vhdl_identifier(unit->name, unit->extended_name));
                if (decorates(d, entity)) {
                    architectures.emplace_back(unit, value);
                }
                continue;
            }
            if (profile.entity_class_kind != Class::function
                && profile.entity_class_kind != Class::procedure) {
                continue;
            }
            const auto decorate = [&](const vhdl::Declaration& candidate) {
                if (!subprogram(candidate)) {
                    return;
                }
                AttributedEntity entity;
                entity.kind = AttributedEntity::Kind::declaration;
                entity.declaration = candidate.id;
                entity.region = d.scope;
                if (decorates(d, entity)) {
                    subprograms.emplace_back(candidate.id, value);
                }
            };
            if (profile.name_list == support::VhdlEntityNameList::designators) {
                // The subprograms of the region its designators name.
                const auto* const region = regions_.find(d.scope);
                if (region == nullptr) {
                    continue;
                }
                for (const auto& written : profile.entity_names) {
                    const auto parts = selected_parts(written);
                    if (parts.size() != 1U) {
                        continue;
                    }
                    const auto declared = region->declared.find(parts.front().index());
                    if (declared == region->declared.end()) {
                        continue;
                    }
                    // 7.2: a designator denotes the named entities its
                    // simple name declares in the region; an alias there
                    // denotes the entity it aliases, wherever that is
                    // declared ("An attribute specification may reference a
                    // named entity by using an alias for that entity in the
                    // entity name list"). Only a declaration of the units
                    // typed here can be marked: another design unit's stored
                    // HIR is not this analysis's to change.
                    for (const auto id : declared->second) {
                        const auto* const entity = aliased_entity(id);
                        if (entity == nullptr) {
                            continue;
                        }
                        if (!owned.contains(entity->id.value())) {
                            if (support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                                trace_typing(support::TraceChannel::vhdl_typing, d.source,
                                    "FOREIGN of '" + entity->name
                                        + "' through an alias: declared in another design unit, "
                                          "not marked");
                            }
                            continue;
                        }
                        named.insert(entity->id.value());
                        decorate(*entity);
                    }
                }
                continue;
            }
            // `others` and `all`: every subprogram of the class declared
            // immediately within the region (NOTE 7 excludes no
            // subprogram), `others` only those no earlier one named.
            if (const auto found = scope_declarations_.find(d.scope.value());
                found != scope_declarations_.end()) {
                for (const auto id : found->second) {
                    const auto* const candidate = declaration(id);
                    if (candidate == nullptr
                        || (profile.name_list == support::VhdlEntityNameList::others
                            && named.contains(id.value()))) {
                        continue;
                    }
                    decorate(*candidate);
                }
            }
        }
        auto& declarations = design_.vhdl_hir.mutable_declarations();
        const auto mark = [&](const DeclarationId id, const std::optional<std::string>& value) {
            const auto* const found = design_.vhdl_hir.find_declaration(id);
            if (found == nullptr || !found->callable || found->callable->foreign) {
                return;
            }
            auto& callable = *declarations[static_cast<std::size_t>(
                found - design_.vhdl_hir.declarations().data())].callable;
            callable.foreign = true;
            if (value) {
                callable.foreign_value = *value;
            }
            if (support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                trace_typing(support::TraceChannel::vhdl_typing, found->source,
                    "foreign subprogram '" + found->name + "'"
                        + (value ? ": " + *value : std::string { }));
            }
        };
        for (const auto& [id, value] : subprograms) {
            mark(id, value);
        }
        auto& units = design_.vhdl_hir.mutable_units();
        for (const auto& [unit, value] : architectures) {
            const auto* const begin = design_.vhdl_hir.units().data();
            if (value && unit >= begin && unit < begin + units.size() && !unit->foreign_value) {
                units[static_cast<std::size_t>(unit - begin)].foreign_value = *value;
                if (support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                    trace_typing(support::TraceChannel::vhdl_typing, unit->source,
                        "foreign architecture '" + unit->name + "': " + *value);
                }
            }
        }
        // The bodies completing foreign declarations.
        for (const auto position : positions) {
            const auto& body = design_.vhdl_hir.declarations()[position];
            if (!subprogram(body) || !body.callable->defined || body.callable->foreign) {
                continue;
            }
            if (const auto* const completed = completed_declaration(body);
                completed != nullptr && completed->callable->foreign) {
                mark(body.id, completed->callable->foreign_value
                        ? std::optional<std::string> { *completed->callable->foreign_value }
                        : std::nullopt);
            }
        }
    }

    /// 4.10, 12.1 d: the subprogram declaration the subprogram body `body`
    /// completes: one of its designator declared before it in its region,
    /// or in the region a secondary unit's region extends (a package
    /// body's package), of the same kind and with a profile of the same
    /// types; none for a body that is its own declaration.
    [[nodiscard]] const vhdl::Declaration* completed_declaration(
        const vhdl::Declaration& body) const
    {
        const auto symbol = declaration_symbol(body);
        const auto* region = regions_.find(body.scope);
        const auto* const unit = regions_.unit_of(body.scope);
        const auto body_profile = operations_.of_declaration(body);
        for (unsigned step { }; region != nullptr && step < 2U; ++step) {
            if (const auto declared = region->declared.find(symbol.index());
                declared != region->declared.end()) {
                for (const auto id : declared->second) {
                    const auto* const candidate = declaration(id);
                    if (candidate == nullptr || candidate->id == body.id || !candidate->callable
                        || candidate->callable->defined
                        || candidate->form != body.form) {
                        continue;
                    }
                    const auto profile = operations_.of_declaration(*candidate);
                    if (profile.parameters == body_profile.parameters
                        && profile.result == body_profile.result) {
                        return candidate;
                    }
                }
            }
            // The region a secondary unit's region extends (12.1 d).
            if (unit == nullptr || unit->scope != region->scope || !region->enclosing) {
                break;
            }
            region = regions_.find(*region->enclosing);
        }
        return nullptr;
    }

    /// The nodes of the expression tree `root` (operands and aggregate
    /// associations), root first.
    [[nodiscard]] std::vector<ExpressionId> value_nodes(const ExpressionId root)
    {
        std::vector<ExpressionId> result;
        std::unordered_set<std::uint32_t> seen;
        std::vector<ExpressionId> pending { root };
        while (!pending.empty()) {
            const auto id = pending.back();
            pending.pop_back();
            const auto* const e = node(id);
            if (e == nullptr || !seen.insert(id.value()).second) {
                continue;
            }
            result.push_back(id);
            pending.insert(pending.end(), e->operands.begin(), e->operands.end());
            for (const auto& association : e->associations) {
                pending.insert(pending.end(), association.choices.begin(),
                    association.choices.end());
                pending.push_back(association.value);
            }
        }
        return result;
    }

    /// A copy of the expression tree `root` as nodes of `scope` (the
    /// attribute name's), with new identities; the names keep what analysis
    /// stored where the original's text is written, and the nodes its text
    /// positions (7.2, 12.3). The copy of `root` takes the place of the
    /// node `into` (the attribute name's prefix, which the value replaces):
    /// its identity and its slot of the expression table, so no node is
    /// left that nothing refers to.
    [[nodiscard]] ExpressionId copy_value(const ExpressionId root, const ScopeId scope,
        const OriginId parent, const ExpressionId into)
    {
        const auto originals = value_nodes(root);
        std::unordered_map<std::uint32_t, ExpressionId> copies;
        std::vector<Expression> made;
        made.reserve(originals.size());
        // The slot of `into`, when it is a node with no nodes of its own.
        std::optional<std::size_t> replaced;
        OriginId replaced_origin;
        if (const auto* const found = node(into);
            found != nullptr && found->operands.empty() && found->associations.empty()) {
            replaced = static_cast<std::size_t>(
                found - design_.vhdl_hir.expressions().data());
            replaced_origin = found->origin;
        }
        for (const auto original : originals) {
            auto copy = *node(original);
            if (original == root && replaced) {
                copy.origin = replaced_origin;
                copy.id = into;
            } else {
                copy.origin = design_.semantics.add_origin(
                    OriginKind::parsed, copy.source, parent, "VHDL user attribute value");
                copy.id = design_.semantics.add_expression_identity(scope, copy.source, copy.origin);
            }
            copy.scope = scope;
            // The unfolded call of a folded literal indexes the original's
            // nodes (VHPI static model only).
            copy.unfolded_call.reset();
            copies.emplace(original.value(), copy.id);
            made.push_back(std::move(copy));
        }
        const auto mapped = [&](ExpressionId& id) {
            if (const auto found = copies.find(id.value()); found != copies.end()) {
                id = found->second;
            }
        };
        for (auto& copy : made) {
            for (auto& operand : copy.operands) {
                mapped(operand);
            }
            for (auto& association : copy.associations) {
                for (auto& choice : association.choices) {
                    mapped(choice);
                }
                mapped(association.value);
            }
        }
        const auto result = copies.at(root.value());
        auto& table = design_.vhdl_hir.mutable_expressions();
        for (auto& copy : made) {
            if (replaced && copy.id == into) {
                table[*replaced] = std::move(copy);
                continue;
            }
            expression_index_.emplace(copy.id.value(), table.size());
            table.push_back(std::move(copy));
        }
        design_.vhdl_hir.note_structure_changed();
        return result;
    }

    /// Makes condition node `id` the application of the condition operator
    /// to it (IEEE 1076-2008 9.2.9: `?? c`, the operator a non-BOOLEAN
    /// condition is converted by): the node becomes the unary operator
    /// node, keeping its identity (what refers to the condition refers to
    /// the conversion), and its former contents move to a new operand node.
    void apply_condition_operator(const ExpressionId id)
    {
        auto& table = design_.vhdl_hir.mutable_expressions();
        const auto slot = expression_index_.at(id.value());
        auto operand = table[slot];
        operand.origin = design_.semantics.add_origin(
            OriginKind::parsed, operand.source, operand.origin, "VHDL implicit condition operator");
        operand.id = design_.semantics.add_expression_identity(
            operand.scope, operand.source, operand.origin);
        if (const auto copied = copied_scopes_.find(id.value()); copied != copied_scopes_.end()) {
            copied_scopes_.emplace(operand.id.value(), copied->second);
        }
        Expression applied;
        applied.id = id;
        applied.scope = operand.scope;
        applied.source = operand.source;
        applied.origin = table[slot].origin;
        applied.kind = vhdl::ExpressionKind::unary;
        applied.operator_symbol = support::VhdlOperator::condition;
        applied.text = "??";
        applied.operands = { operand.id };
        // The operator's designator, as the HIR builder names a written
        // operator (its call is the declaration typing selects, 12.5).
        vhdl::Name designator;
        designator.spelling = "??";
        designator.canonical = support::canonical_vhdl_spelling(designator.spelling);
        designator.symbol = support::vhdl_symbol(designator.spelling);
        designator.source = applied.source;
        applied.referenced_name = std::move(designator);
        // The operand's interpretations stay its own; the operator node's
        // are computed again.
        if (const auto found = interpretations_.find(id.value()); found != interpretations_.end()) {
            interpretations_.emplace(operand.id.value(), found->second);
            interpretations_.erase(found);
        }
        table[slot] = std::move(applied);
        expression_index_.emplace(operand.id.value(), table.size());
        table.push_back(std::move(operand));
        design_.vhdl_hir.note_structure_changed();
    }

    /// The named entities the analyzed prefix `name` of attribute name
    /// `written` denotes (7.2, 8.6): its declarations (several only for
    /// overloaded subprograms or enumeration literals, which the signature
    /// after the prefix narrows, 4.5.3), the design unit, or the label.
    [[nodiscard]] std::vector<AttributedEntity> attributed_entities(
        const vhdl::Name& name, const Expression& written) const
    {
        std::vector<AttributedEntity> result;
        const auto parts = selected_parts(name);
        const auto simple = parts.empty() ? support::SymbolId { } : parts.back();
        std::vector<DeclarationId> candidates = name.overloads;
        if (candidates.empty() && name.selected) {
            candidates.push_back(*name.selected);
        }
        if (!candidates.empty()) {
            // A subprogram body visible with its declaration denotes the
            // declaration it completes (7.2: subprogram bodies cannot be
            // decorated).
            std::unordered_set<std::uint32_t> completions;
            for (const auto candidate : candidates) {
                if (const auto* const found = declaration(candidate);
                    found != nullptr && found->completion) {
                    completions.insert(found->completion->value());
                }
            }
            std::unordered_set<std::uint32_t> added;
            for (const auto candidate : candidates) {
                if (completions.contains(candidate.value())) {
                    continue;
                }
                const auto* const entity = aliased_entity(candidate);
                if (entity == nullptr) {
                    continue;
                }
                if (written.attribute_signature && !signature_selects(*written.attribute_signature, *entity)) {
                    continue;
                }
                if (!added.insert(entity->id.value()).second) {
                    continue;
                }
                AttributedEntity attributed;
                attributed.kind = AttributedEntity::Kind::declaration;
                attributed.declaration = entity->id;
                attributed.region = entity->scope;
                result.push_back(attributed);
            }
            return result;
        }
        const auto unit_entity = [&](const UnitId unit) {
            const auto view = design_.find_unit(unit);
            const auto scope = view && view->vhdl != nullptr ? view->vhdl->scope : ScopeId { };
            if (!scope.valid()) {
                return;
            }
            AttributedEntity attributed;
            attributed.kind = AttributedEntity::Kind::unit;
            attributed.unit = unit;
            attributed.region = scope;
            attributed.designator = support::vhdl_symbol(support::encode_vhdl_identifier(
                view->vhdl->name, view->vhdl->extended_name));
            result.push_back(attributed);
        };
        if (name.entity == vhdl::NameEntity::library_unit && name.entity_unit.valid()) {
            const auto units = regions_.primary_units(
                name.entity_library, name.entity_unit, regions_.unit_of(written.scope));
            if (units.size() == 1U) {
                unit_entity(units.front());
            }
            return result;
        }
        if (name.entity == vhdl::NameEntity::construct && name.construct.scope
            && (name.construct.kind == vhdl::ConstructKind::entity
                || name.construct.kind == vhdl::ConstructKind::architecture
                || name.construct.kind == vhdl::ConstructKind::package)) {
            if (const auto* const unit = regions_.unit_of(*name.construct.scope);
                unit != nullptr && unit->scope == *name.construct.scope) {
                unit_entity(unit->id);
            }
            return result;
        }
        if ((name.entity == vhdl::NameEntity::construct
                || name.entity == vhdl::NameEntity::undeclared)
            && parts.size() == 1U) {
            // A label (11.1): declared in the innermost enclosing region
            // that declares it (12.3).
            std::optional<ScopeId> current = written.scope;
            for (std::size_t steps { }; current && steps < 4096U; ++steps) {
                const auto* const region = regions_.find(*current);
                if (region == nullptr) {
                    break;
                }
                if (region->undeclared.contains(simple.index())) {
                    AttributedEntity attributed;
                    attributed.kind = AttributedEntity::Kind::label;
                    attributed.region = *current;
                    attributed.designator = simple;
                    result.push_back(attributed);
                    break;
                }
                current = region->enclosing;
            }
        }
        return result;
    }

    /// The entity `id` denotes: an alias denotes the aliased entity (6.6,
    /// 7.2, 8.6), as name analysis or typing stored its target.
    [[nodiscard]] const vhdl::Declaration* aliased_entity(const DeclarationId id) const
    {
        const auto* entity = declaration(id);
        for (unsigned steps { }; entity != nullptr && steps < 64U; ++steps) {
            if (entity->form != vhdl::DeclarationForm::alias || !entity->alias_target
                || !entity->alias_target->selected) {
                return entity;
            }
            entity = declaration(*entity->alias_target->selected);
        }
        return entity;
    }

    /// 4.5.3: whether the signature names the parameter and result type
    /// profile of the subprogram or enumeration literal `entity` (none
    /// matches any other entity, 8.6).
    [[nodiscard]] bool signature_selects(
        const vhdl::AliasSignature& signature, const vhdl::Declaration& entity) const
    {
        if (entity.form != vhdl::DeclarationForm::enumeration_literal && !entity.callable) {
            return false;
        }
        return alias_signature_matches(signature, operations_.of_declaration(entity));
    }

    /// The attribute specifications that decorate `entity` (7.2) with an
    /// attribute whose simple name is `designator` (12.3 i), one per
    /// attribute: for each, the first one declared immediately within the
    /// entity's declarative region, before `at`, whose entity class is the
    /// entity's and whose entity name list names it (a designator denoting
    /// it, with a matching signature), or is `others` (with no earlier
    /// specification naming it) or `all`.
    [[nodiscard]] std::vector<const vhdl::Declaration*> decorating_specifications(
        const AttributedEntity& entity, const support::SymbolId designator,
        const TextPoint& at) const
    {
        std::vector<const vhdl::Declaration*> result;
        const auto found = specifications_.find({ entity.region.value(), designator.index() });
        if (found == specifications_.end()) {
            return result;
        }
        std::unordered_set<std::uint64_t> attributes;
        for (const auto id : found->second) {
            const auto* const specification = declaration(id);
            if (specification == nullptr || !specification->attribute
                || !specification->attribute->designator) {
                continue;
            }
            const auto& specified = *specification->attribute->designator;
            const auto key = specified.selected ? attribute_key(*specified.selected)
                                                : attribute_key(specified.standard);
            if (attributes.contains(key)) {
                continue;
            }
            // 7.2: it precedes every reference to the attribute.
            const auto end = regions_.end(specification->source);
            if (end.ordered && at.ordered && end.file == at.file && !precedes(end, at)) {
                continue;
            }
            if (decorates(*specification, entity)) {
                attributes.insert(key);
                result.push_back(specification);
            }
        }
        return result;
    }

    /// 7.2: whether the specification decorates `entity`, declared in its
    /// region.
    [[nodiscard]] bool decorates(
        const vhdl::Declaration& specification, const AttributedEntity& entity) const
    {
        const auto& profile = *specification.attribute;
        if (!of_entity_class(profile.entity_class_kind, entity)) {
            return false;
        }
        if (profile.name_list != support::VhdlEntityNameList::designators) {
            // NOTE 7: never an interface object of a design unit, block or
            // subprogram.
            return !interface_entity(entity);
        }
        for (std::size_t index { }; index < profile.entity_names.size(); ++index) {
            const auto parts = selected_parts(profile.entity_names[index]);
            if (parts.size() != 1U) {
                continue; // no entity tag (FSIM-VHDL-ATTR-001)
            }
            const auto tag = parts.front();
            const auto* const signature = index < profile.entity_signatures.size()
                    && profile.entity_signatures[index]
                ? &*profile.entity_signatures[index]
                : nullptr;
            if (designates(tag, signature, specification.scope, entity)) {
                return true;
            }
        }
        return false;
    }

    /// 7.2: whether the entity designator `tag` (with `signature`) of a
    /// specification in `scope` denotes `entity`: a named entity of that
    /// simple name declared immediately within the region (an alias of it,
    /// 7.2), its signature naming its profile (4.5.3).
    [[nodiscard]] bool designates(const support::SymbolId tag,
        const vhdl::AliasSignature* signature, const ScopeId scope,
        const AttributedEntity& entity) const
    {
        if (entity.kind != AttributedEntity::Kind::declaration) {
            return tag == entity.designator;
        }
        const auto* const region = regions_.find(scope);
        if (region == nullptr) {
            return false;
        }
        const auto declared = region->declared.find(tag.index());
        if (declared == region->declared.end()) {
            return false;
        }
        for (const auto id : declared->second) {
            const auto* const named = aliased_entity(id);
            if (named == nullptr || named->id != entity.declaration) {
                continue;
            }
            if (signature == nullptr || signature_selects(*signature, *named)) {
                return true;
            }
        }
        return false;
    }

    /// NOTE 7 of 7.2: an interface object (a port or generic of a design
    /// unit or block, a formal parameter of a subprogram).
    [[nodiscard]] bool interface_entity(const AttributedEntity& entity) const
    {
        if (entity.kind != AttributedEntity::Kind::declaration) {
            return false;
        }
        const auto* const found = declaration(entity.declaration);
        return found != nullptr
            && (found->form == vhdl::DeclarationForm::port
                || vhdl::is_generic_formal(found->form));
    }

    /// 7.2: whether `entity` is of the entity class `entity_class`.
    [[nodiscard]] bool of_entity_class(
        const support::VhdlEntityClass entity_class, const AttributedEntity& entity) const
    {
        using Class = support::VhdlEntityClass;
        using Form = vhdl::DeclarationForm;
        if (entity.kind == AttributedEntity::Kind::label) {
            return entity_class == Class::label;
        }
        if (entity.kind == AttributedEntity::Kind::unit) {
            const auto view = design_.find_unit(entity.unit);
            if (!view || view->vhdl == nullptr) {
                return false;
            }
            switch (view->vhdl->kind) {
            case vhdl::UnitKind::entity:
                return entity_class == Class::entity;
            case vhdl::UnitKind::architecture:
                return entity_class == Class::architecture;
            case vhdl::UnitKind::configuration:
                return entity_class == Class::configuration;
            case vhdl::UnitKind::package:
                return entity_class == Class::package;
            default:
                return false;
            }
        }
        const auto* const found = declaration(entity.declaration);
        if (found == nullptr) {
            return false;
        }
        // A subprogram formal's class follows its mode and explicit class
        // (6.5.2), which its form does not keep.
        if (found->form == Form::port && callables_.contains(found->scope.value())) {
            return entity_class == Class::signal || entity_class == Class::variable
                || entity_class == Class::constant || entity_class == Class::file;
        }
        if (physical_units_.contains(found->id.value())) {
            return entity_class == Class::units;
        }
        switch (found->form) {
        case Form::signal:
        case Form::port:
            return entity_class == Class::signal;
        case Form::variable:
            return entity_class == Class::variable;
        case Form::constant:
        case Form::generic_constant:
            return entity_class == Class::constant;
        case Form::type:
        case Form::generic_type:
            return entity_class == Class::type;
        case Form::subtype:
            return entity_class == Class::subtype;
        case Form::function:
        case Form::generic_function:
        case Form::generic_function_template:
        case Form::generic_function_instance:
            return entity_class == Class::function;
        case Form::procedure:
        case Form::generic_procedure:
        case Form::generic_procedure_template:
        case Form::generic_procedure_instance:
            return entity_class == Class::procedure;
        case Form::component:
            return entity_class == Class::component;
        case Form::enumeration_literal:
            return entity_class == Class::literal;
        case Form::group_instance:
            return entity_class == Class::group;
        case Form::file:
            return entity_class == Class::file;
        case Form::package_instance:
        case Form::package_declaration:
        case Form::generic_package:
            return entity_class == Class::package;
        case Form::mode_view:
            return entity_class == Class::view;
        case Form::generated:
            // The label of a block or generate statement (11.2, 11.8).
            return entity_class == Class::label;
        default:
            return false;
        }
    }

    Interpretations attribute(const Expression& e)
    {
        Interpretations result;
        if (e.operands.empty()) {
            result.unmodeled = true;
            return result;
        }
        const auto edition = year(scope_of(e));
        const auto designator = support::vhdl_symbol(std::string_view { e.text }.substr(1U));
        const auto predefined = predefined_attribute(designator, edition);
        if (!predefined) {
            return user_attribute(e, designator);
        }
        const auto& prefix = interpret(e.operands.front());
        if ((prefix.unmodeled || prefix.list.empty()) && e.operands.size() == 1U
            && (*predefined == vhdl::PredefinedAttribute::simple_name
                || *predefined == vhdl::PredefinedAttribute::instance_name
                || *predefined == vhdl::PredefinedAttribute::path_name)) {
            // 16.2.5: any named entity (a design unit, a label) is the
            // prefix; the result is STRING whatever it is.
            Meaning meaning;
            meaning.type = standard_type(support::StandardDeclaration::string);
            meaning.kind = Interpretation::attribute;
            meaning.attribute = *predefined;
            meaning.operands.resize(1U);
            meaning.formals.resize(1U, vhdl::no_formal);
            unmodeled_.insert(e.operands.front().value());
            result.list.push_back(std::move(meaning));
            return result;
        }
        if (!prefix.unmodeled && prefix.list.empty()) {
            // A prefix that is itself an attribute name of no interpretation
            // (16.2: `O'BASE` of an object O, whose prefix is no type mark)
            // leaves this attribute name none: the context reports it.
            if (const auto* const inner = node(e.operands.front());
                inner != nullptr && inner->kind == ExpressionKind::call
                && inner->marker == Marker::none && inner->text.size() > 1U
                && inner->text.front() == '\'') {
                return result;
            }
        }
        if (prefix.unmodeled || prefix.list.size() != 1U) {
            // The prefix of an attribute name is typed without context
            // (16.2.1); an overloaded prefix is not modeled.
            result.unmodeled = true;
            return result;
        }
        const auto& candidate = prefix.list.front();
        // A prefix is a name or a function call (8.1); a type conversion
        // (9.3.6) is neither (F-K-V181).
        if (candidate.kind == Interpretation::conversion) {
            report_once(e.id.value(), "FSIM-VHDL-TYPE-007",
                "the prefix of attribute name '" + shown(e)
                    + "' is a type conversion, which is neither a name nor a "
                      "function call (IEEE 1076-2019 8.1, 16.2.1)",
                e.source);
            result.unmodeled = true;
            return result;
        }
        const auto prefix_kind = candidate.type_mark ? AttributePrefix::type_mark
            : candidate.signal                       ? AttributePrefix::signal
            : candidate.kind == Interpretation::object
                || candidate.kind == Interpretation::index
                || candidate.kind == Interpretation::slice
                || candidate.kind == Interpretation::member
                || candidate.kind == Interpretation::dereference
                || candidate.kind == Interpretation::function_call
            ? AttributePrefix::object
            : AttributePrefix::named_entity;
        std::size_t dimension { };
        if (e.operands.size() > 1U) {
            if (const auto* argument = node(e.operands[1]);
                argument != nullptr && argument->kind == ExpressionKind::integer_literal) {
                const auto value = std::strtoull(argument->text.c_str(), nullptr, 10);
                dimension = value == 0U ? 0U : static_cast<std::size_t>(value - 1U);
            }
        }
        auto profile = attribute_profile(types_, *predefined, prefix_kind,
            candidate.type, dimension, edition);
        bool dereferenced { };
        if (!profile && !candidate.type_mark
            && types_.class_of(candidate.type) == TypeClass::access) {
            // A prefix of an access type is appropriate for the designated
            // type (8.1): `p'length` of an access to an array.
            profile = attribute_profile(types_, *predefined, AttributePrefix::object,
                types_.designated(candidate.type), dimension, edition);
            dereferenced = profile.has_value();
        }
        if (!profile && prefix_kind == AttributePrefix::object
            && range_name_bounds_.contains(e.id.value())
            && (*predefined == vhdl::PredefinedAttribute::left
                || *predefined == vhdl::PredefinedAttribute::right)
            && candidate.type.kind == Type::Kind::declared
            && types_.class_of(candidate.type) == TypeClass::record) {
            // A discrete range written as an object of a range record type
            // is a range expression (IEEE 1076-2019 5.2.1, 5.3.3.2): its
            // bounds are the LEFT and RIGHT elements of the template.
            const auto* const record = design_.vhdl_hir.find_type(candidate.type.declared);
            if (record != nullptr && record->range_record) {
                const auto element = types_.record_element(candidate.type,
                    support::vhdl_symbol(
                        *predefined == vhdl::PredefinedAttribute::left ? "left" : "right"));
                if (element) {
                    AttributeProfile bound;
                    bound.attribute = *predefined;
                    bound.result = element;
                    profile = bound;
                }
            }
        }
        if (!profile) {
            Meaning none;
            (void)none;
            return result; // no interpretation: TYPE-001 at the context
        }
        if (!profile->result) {
            // A dimension written as a discrete range names no index
            // subtype; its type is that of the bounds (5.3.2.2), which the
            // core decides (index_of): A'LEFT, A'RANGE, A'INDEX, ... of
            // `array (1 to 6) of T` are INTEGER (16.2.3).
            using A = vhdl::PredefinedAttribute;
            const auto attribute = profile->attribute;
            if (attribute == A::left || attribute == A::right || attribute == A::high
                || attribute == A::low || attribute == A::range
                || attribute == A::reverse_range || attribute == A::index) {
                const auto array = types_.class_of(candidate.type) == TypeClass::array
                    ? candidate.type
                    : !candidate.type_mark
                        && types_.class_of(candidate.type) == TypeClass::access
                    ? types_.designated(candidate.type)
                    : Type { };
                if (array && types_.class_of(array) == TypeClass::array) {
                    profile->result = index_of(array, dimension);
                }
            }
        }
        Meaning meaning;
        meaning.type = profile->result;
        meaning.kind = Interpretation::attribute;
        meaning.dereferences = dereferenced ? 1U : 0U;
        meaning.convertible = true;
        meaning.attribute = profile->attribute;
        meaning.type_mark = profile->subtype;
        meaning.signal = profile->signal;
        meaning.range = profile->range;
        meaning.operands.resize(e.operands.size());
        meaning.formals.resize(e.operands.size(), vhdl::no_formal);
        meaning.operands[0] = Type { }; // the prefix: typed without context
        if (e.operands.size() > 1U) {
            switch (profile->argument) {
            case AttributeArgument::dimension:
                meaning.operands[1] = Types::universal_integer();
                break;
            case AttributeArgument::prefix_base:
                meaning.operands[1] = candidate.type;
                break;
            case AttributeArgument::string:
                meaning.operands[1] = standard_type(support::StandardDeclaration::string);
                break;
            case AttributeArgument::time:
                meaning.operands[1] = standard_type(support::StandardDeclaration::time);
                break;
            case AttributeArgument::any_integer:
            case AttributeArgument::none:
                break;
            }
        }
        if (!meaning.type && !meaning.range && !meaning.type_mark) {
            result.unmodeled = true; // 'CONVERSE
            return result;
        }
        if (meaning.range) {
            meaning.type = profile->result;
        }
        result.list.push_back(std::move(meaning));
        return result;
    }

    // ---- top-down selection ---------------------------------------------

    /// Selects the interpretation of complete context `id` that fits
    /// `expected` (none: the context gives no type; the node's own
    /// interpretations must agree), stores it and its operands'. Returns the
    /// selected type (none on error or for an untyped node). `mark`: the
    /// node may be a type mark (a discrete range or the prefix of an index
    /// constraint, 5.3.2.2, 8.5; a subtype actual, 6.5.7.2); otherwise a
    /// context of a type requires a value (9.1).
    Type select(const ExpressionId id, const Type& expected, const bool condition = false,
        const bool mark = false)
    {
        auto* e = node(id);
        if (e == nullptr) {
            return { };
        }
        if (expected && !mark && report_no_value(id, false)) {
            return { };
        }
        auto found = interpret(id); // copy: the map may grow
        // The prefix of 'SIMPLE_NAME / 'PATH_NAME / 'INSTANCE_NAME that
        // attribute() already took as a named entity (a label, 16.2.5) is
        // not a value to type.
        if (found.list.empty() && unmodeled_.contains(id.value())) {
            found.unmodeled = true;
        }
        if (expected && unknown_type(expected)) {
            found.unmodeled = true; // a classified interface type (6.5.3, 5.8.3-5.8.10)
            note_undecided(*e, "its context is a classified interface type");
        }
        if (found.unmodeled) {
            unmodeled_.insert(id.value());
            if (quiet_ == 0U && support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                trace_typing(support::TraceChannel::vhdl_typing, e->source,
                    "'" + shown(*e) + "' is left untyped here (unmodeled"
                        + (expected && unknown_type(expected)
                                ? std::string { ": a classified interface type" }
                                : std::string { }) + "); its operands type themselves");
            }
            // Operands are still typed where they decide themselves; no
            // error is reported under a node the pass does not type, but the
            // operand of an operator is a value whatever the operator (9.1,
            // 9.2): a name of no value there is wrong in any reading.
            const bool operator_node = (e->kind == ExpressionKind::unary
                                           || e->kind == ExpressionKind::binary)
                && e->marker == Marker::none && !range_node(*e);
            ++quiet_;
            for (const auto operand : e->operands) {
                if (operator_node && report_no_value(operand, false)) {
                    continue;
                }
                select_free(operand);
            }
            --quiet_;
            return { };
        }
        if (found.list.empty()) {
            if (e->referenced_name && names_uninstantiated_only(*e->referenced_name)) {
                report_uninstantiated_call(*e->referenced_name, id.value(), e->source);
                return { };
            }
            if (!reported_.contains(id.value())) {
                reported_.insert(id.value());
                note_undecided(*e, quiet_ == 0U
                        ? "no interpretation fits its operands (FSIM-VHDL-TYPE-001)"
                        : "no interpretation fits its operands under an untyped context");
                if (quiet_ == 0U && support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                    trace_typing(support::TraceChannel::vhdl_typing, e->source,
                        "'" + shown(*e) + "' has no interpretation (FSIM-VHDL-TYPE-001)");
                }
                error("FSIM-VHDL-TYPE-001",
                    "no interpretation of '" + shown(*e) + "' fits"
                        + (e->operands.empty() ? std::string { }
                                               : " its operands (" + describe_operands(*e) + ")")
                        + " (IEEE 1076-2019 12.5)",
                    e->source);
            }
            return { };
        }
        std::vector<const Meaning*> candidates;
        unsigned best = std::numeric_limits<unsigned>::max();
        const auto cost_of = [&](const Meaning& meaning) -> std::optional<unsigned> {
            if (!expected) {
                return meaning.cost;
            }
            const auto fit = fits(meaning, expected);
            if (fit == 0) {
                return std::nullopt;
            }
            return meaning.cost + (fit == 1 ? 1U : 0U);
        };
        for (const auto& meaning : found.list) {
            const auto cost = cost_of(meaning);
            if (!cost) {
                continue;
            }
            if (*cost < best) {
                best = *cost;
                candidates.clear();
            }
            if (*cost == best) {
                candidates.push_back(&meaning);
            }
        }
        // 2008 9.2.9: a condition that is not BOOLEAN is converted by the
        // condition operator ?? when exactly one such operator fits.
        if (candidates.empty() && condition && year(scope_of(*e)) >= 2008U) {
            static const auto symbol = support::vhdl_symbol("??"); // interned once
            std::vector<Type> converted;
            for (const auto& profile : overloads(symbol, scope_of(*e), e->source, nullptr)) {
                if (profile.parameters.size() != 1U || profile.result != expected) {
                    continue;
                }
                for (const auto& meaning : found.list) {
                    if (fits(meaning, profile.parameters.front()) == 2
                        && std::ranges::find(converted, profile.parameters.front())
                            == converted.end()) {
                        converted.push_back(profile.parameters.front());
                    }
                }
            }
            if (converted.size() == 1U) {
                if (support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                    trace_typing(support::TraceChannel::vhdl_typing, e->source,
                        "condition '" + shown(*e) + "' is converted by ?? from "
                            + types_.describe(converted.front()) + " (9.2.9)");
                }
                // A declared ?? (not BIT's predefined one, nor STD_ULOGIC's
                // of STD_LOGIC_1164, which the tool implements natively,
                // 16.7): the condition is its call, `?? c` (9.2.9), typed as
                // written.
                const bool declared = std::ranges::any_of(
                    overloads(symbol, scope_of(*e), e->source, nullptr),
                    [&](const Profile& profile) {
                        const auto* const declaration = profile.source
                                == Profile::Source::declaration
                            ? design_.vhdl_hir.find_declaration(profile.declaration)
                            : nullptr;
                        return declaration != nullptr
                            && vhdl_native_of(*declaration) == nullptr
                            && profile.parameters.size() == 1U
                            && profile.parameters.front() == converted.front()
                            && profile.result == expected;
                    });
                if (support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                    trace_typing(support::TraceChannel::vhdl_typing, e->source,
                        std::string { "condition's ?? is " }
                            + (declared ? "declared: the node becomes `?? c`" : "predefined"));
                }
                if (declared) {
                    apply_condition_operator(id);
                    return select(id, expected, false);
                }
                return select(id, converted.front(), false);
            }
        }
        if (candidates.empty()) {
            if (!reported_.contains(id.value())) {
                reported_.insert(id.value());
                note_undecided(*e, quiet_ == 0U
                        ? "no interpretation has the context type (FSIM-VHDL-TYPE-001)"
                        : "no interpretation has the context type under an untyped context");
                if (quiet_ == 0U && support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                    trace_typing(support::TraceChannel::vhdl_typing, e->source,
                        "none of the " + std::to_string(found.list.size()) + " interpretations of '"
                            + shown(*e) + "' has type " + types_.describe(expected)
                            + " (FSIM-VHDL-TYPE-001)");
                }
                error("FSIM-VHDL-TYPE-001",
                    "no interpretation of '" + shown(*e) + "' has type "
                        + types_.describe(expected)
                        + (e->operands.empty() ? std::string { }
                                               : " with operands (" + describe_operands(*e) + ")")
                        + " (IEEE 1076-2019 12.5)",
                    e->source);
            }
            return { };
        }
        if (!expected && candidates.size() > 1U) {
            // Without a context type, the interpretations must agree on one
            // type; a universal one gives way to none other here.
            std::vector<const Meaning*> distinct;
            for (const auto* candidate : candidates) {
                if (std::ranges::none_of(distinct, [&](const Meaning* other) {
                        return other->type == candidate->type && other->pseudo == candidate->pseudo;
                    })) {
                    distinct.push_back(candidate);
                }
            }
            if (distinct.size() == 1U && candidates.size() > 1U) {
                // One type, several meanings (homograph overloads): ambiguous.
            }
        }
        if (candidates.size() > 1U) {
            note_undecided(*e, quiet_ == 0U ? "ambiguous (FSIM-VHDL-TYPE-002)"
                                            : "ambiguous under an untyped context");
            if (!reported_.contains(id.value())) {
                reported_.insert(id.value());
                if (quiet_ == 0U && support::trace_enabled(support::TraceChannel::vhdl_overload)) {
                    std::string listed;
                    for (const auto* candidate : candidates) {
                        listed += (listed.empty() ? "" : "; ") + describe_meaning(*candidate);
                    }
                    trace_typing(support::TraceChannel::vhdl_overload, e->source,
                        "'" + shown(*e) + "' is ambiguous: " + std::to_string(candidates.size())
                            + " of " + std::to_string(found.list.size())
                            + " interpretations fit at cost " + std::to_string(best)
                            + (expected ? " for type " + types_.describe(expected) : std::string { })
                            + ": " + listed + " (FSIM-VHDL-TYPE-002)");
                }
                std::vector<std::string> notes;
                for (const auto* candidate : candidates) {
                    notes.push_back("candidate: " + describe_meaning(*candidate));
                }
                error("FSIM-VHDL-TYPE-002",
                    "'" + shown(*e) + "' is ambiguous: "
                        + std::to_string(candidates.size())
                        + " interpretations fit"
                        + (expected ? " type " + types_.describe(expected) : std::string { })
                        + " (IEEE 1076-2019 12.5)",
                    e->source, std::move(notes));
            }
            return { };
        }
        const auto chosen = *candidates.front();
        if (chosen.pseudo != Pseudo::none && !expected) {
            note_undecided(*e, quiet_ == 0U
                    ? "its type is not determined by its context (FSIM-VHDL-TYPE-003)"
                    : "its type is not determined under an untyped context");
            if (!reported_.contains(id.value())) {
                reported_.insert(id.value());
                if (quiet_ == 0U && support::trace_enabled(support::TraceChannel::vhdl_typing)) {
                    trace_typing(support::TraceChannel::vhdl_typing, e->source,
                        "the type of '" + shown(*e)
                            + "' is not determined by its context (FSIM-VHDL-TYPE-003)");
                }
                error("FSIM-VHDL-TYPE-003",
                    "the type of '" + shown(*e)
                        + "' is not determined by its context (IEEE 1076-2019 9.3.2, 9.3.3, 12.5)",
                    e->source);
            }
            return { };
        }
        if (found.list.size() > 1U && support::trace_enabled(support::TraceChannel::vhdl_overload)) {
            std::size_t fitting { };
            for (const auto& meaning : found.list) {
                fitting += cost_of(meaning) ? 1U : 0U;
            }
            trace_typing(support::TraceChannel::vhdl_overload, e->source,
                "'" + shown(*e) + "' chose " + describe_meaning(chosen) + " among "
                    + std::to_string(found.list.size()) + " interpretations ("
                    + std::to_string(fitting) + " fit"
                    + (expected ? " type " + types_.describe(expected)
                                : std::string { " with no context type" })
                    + "; least cost " + std::to_string(best) + ")");
        }
        store(*e, chosen, expected);
        // The type the chosen interpretation gives the node, the context of
        // an enclosing construct (an assignment's target types its value):
        // store() keeps no anonymous type of an interface object (6.5.2) on
        // the node, but within its template the object has that type.
        const Type typed = chosen.pseudo == Pseudo::none && chosen.type.kind == Type::Kind::anonymous
            ? chosen.type
            : node(id)->type;
        // Operands, top down (an aggregate's operands are its element
        // values, typed by select_aggregate).
        if (chosen.kind == Interpretation::conversion && e->operands.size() == 1U) {
            // 9.3.6: the operand is typed alone; its type shall be closely
            // related to the target type.
            const auto operand = e->operands.front();
            if (report_no_value(operand, false)) {
                return typed;
            }
            const auto source = select(operand, { });
            if (source && types_.class_of(source) != TypeClass::none
                && types_.class_of(chosen.type) != TypeClass::none
                && !types_.closely_related(chosen.type, source, year(scope_of(*e)))) {
                error("FSIM-VHDL-TYPE-001",
                    "the operand of the conversion to " + types_.describe(chosen.type)
                        + " has type " + types_.describe(source)
                        + ", which is not closely related (IEEE 1076-2019 9.3.6)",
                    e->source);
            } else if (source) {
                check_conversion_index_types(*node(id), chosen.type, source);
            }
            return typed;
        }
        const auto operands = e->kind == ExpressionKind::aggregate
            ? std::vector<ExpressionId> { }
            : e->operands;
        for (std::size_t index { }; index < operands.size(); ++index) {
            auto want = index < chosen.operands.size() ? chosen.operands[index] : Type { };
            // A type mark is a discrete range of a slice or an index
            // constraint, or the prefix of a name (5.3.2.2, 8.4, 8.5); any
            // other operand of a chosen interpretation is a value (9.1).
            const bool operand_mark = chosen.kind == Interpretation::type_mark
                || chosen.kind == Interpretation::slice
                || (index == 0U
                    && (chosen.kind == Interpretation::index
                        || chosen.kind == Interpretation::member
                        || chosen.kind == Interpretation::dereference
                        || chosen.kind == Interpretation::attribute));
            if (chosen.range && expected && range_node(*e)) {
                want = expected; // the bounds of a range have the range's type
            }
            if (e->kind == ExpressionKind::conditional && index > 0U && !want) {
                want = expected; // pseudo-typed values: the context's type (9.3.2)
            }
            if (e->kind == ExpressionKind::conditional && index == 0U) {
                this->condition(operands[index]); // 9.2.9: a condition (?? applies)
                continue;
            }
            if (e->marker == Marker::vhdl_external && index == 0U) {
                continue; // the path, resolved at elaboration (8.7)
            }
            if (select_inner(chosen, index, operands[index], want)) {
                continue;
            }
            if (want) {
                select(operands[index], want, false, operand_mark);
            } else {
                select_free(operands[index]);
            }
        }
        if (e->kind == ExpressionKind::aggregate) {
            select_aggregate(id, chosen.pseudo == Pseudo::aggregate ? expected : chosen.type, 0U);
        }
        // After the operands are typed in written order (chosen.operands is
        // parallel to it).
        operator_call(*node(id), chosen);
        first_dimension(*node(id), chosen);
        if (chosen.kind == Interpretation::function_call) {
            store_call_group_elements(chosen, node(id)->operands);
        }
        if (chosen.kind == Interpretation::function_call
            && chosen.operation == vhdl::PredefinedOperation::none) {
            check_call_actuals(chosen, node(id)->operands, true, node(id)->source);
        }
        return typed;
    }

    /// An operand that is the aggregate of a folded conversion formal
    /// (Association::inner): the actual inside it is typed, the aggregate and
    /// its choice (the formal's name) are not typed here (census).
    bool select_inner(const Meaning& chosen, const std::size_t index, const ExpressionId operand,
        const Type& want)
    {
        if (index >= chosen.inner.size() || !chosen.inner[index].valid()) {
            return false;
        }
        auto* aggregate = node(operand);
        if (aggregate != nullptr) {
            // The conversion's stored result, for elaboration (6.5.7.1).
            if (index < chosen.conversions.size() && chosen.conversions[index]) {
                aggregate->referenced_name = chosen.conversions[index];
            }
            for (const auto& association : aggregate->associations) {
                for (const auto choice : association.choices) {
                    unmodeled_.insert(choice.value());
                }
            }
        }
        unmodeled_.insert(operand.value());
        if (want) {
            (void)select(chosen.inner[index], want);
        }
        return true;
    }

    /// Types an operand that has no context type (a conversion operand, an
    /// attribute prefix): its own interpretations must decide (9.3.6, 16.2).
    void select_free(const ExpressionId id)
    {
        const auto& found = interpret(id);
        if (found.unmodeled) {
            (void)select(id, { });
            return;
        }
        // Prefer one interpretation of the cheapest cost; a universal type
        // stays universal.
        (void)select(id, { });
    }

    /// The element positions of the decided reading `meaning` of a selected
    /// name (vhdl::Name::element_positions, 8.3, 15.4.3). Verify mode
    /// (FSIM_VERIFY_LOOKUP_INDEXES=1): every element suffix of a reading
    /// typing accepts has its stored position; a gap aborts.
    void store_element_positions(Expression& e, const Meaning& meaning)
    {
        if (e.referenced_name
            && (!meaning.element_positions.empty() || meaning.all_suffixes != 0U)) {
            e.referenced_name->element_positions = meaning.element_positions;
            e.referenced_name->all_suffixes = meaning.all_suffixes;
        }
        if (e.referenced_name && meaning.part_count != 0U) {
            e.referenced_name->part_count = meaning.part_count;
            e.referenced_name->object_parts = meaning.object_parts;
        }
        if (semantic::lookup_verify_enabled() && meaning.element_suffixes != 0U
            && (!e.referenced_name
                || e.referenced_name->element_positions.size() != meaning.element_suffixes)) {
            std::fprintf(stderr, "FSIM_VERIFY_LOOKUP_INDEXES: '%s' (expression %u): %zu element "
                "suffixes accepted, %zu positions stored\n",
                shown(e).c_str(), static_cast<unsigned>(e.id.value()), meaning.element_suffixes,
                e.referenced_name ? e.referenced_name->element_positions.size() : std::size_t { });
            semantic::lookup_mismatch("typing: selected-name element positions");
        }
    }

    /// The elements and choices of aggregate `id` of type `type` (9.3.3);
    /// `dimension` > 0 for the subaggregates of a multidimensional array.
    void select_aggregate(const ExpressionId id, const Type& type, const std::size_t dimension)
    {
        auto* e = node(id);
        if (e == nullptr || !type) {
            return;
        }
        const auto associations = e->associations;
        const auto type_class = types_.class_of(type);
        if (type_class == TypeClass::record) {
            // 9.3.3.2: positional associations take the elements in order;
            // `others` the remaining elements, which shall have one type.
            const auto* definition = design_.vhdl_hir.find_type(type.declared);
            if (definition == nullptr) {
                return;
            }
            std::vector<Type> elements;
            for (const auto& element : definition->record_elements) {
                elements.push_back(types_.of_subtype(element.subtype));
            }
            // The elements a named association's choices denote: each choice
            // is an element simple name (9.3.3.2), `A | B =>` names several,
            // selected by the aggregate's type, not by visibility.
            // An element simple name names the element whose identifier
            // has its lexical identity (RecordElement::symbol, 15.4.3).
            const auto chosen_elements = [&](const vhdl::AggregateAssociation& association) {
                std::vector<std::size_t> indexes;
                const auto add = [&](const std::string_view spelling) {
                    if (const auto index = types_.record_element_position(
                            type, support::vhdl_symbol(spelling))) {
                        indexes.push_back(*index);
                    }
                };
                if (association.choices.empty()) {
                    add(association.choice_spelling);
                    return indexes;
                }
                for (const auto choice : association.choices) {
                    const auto* const named = node(choice);
                    if (named != nullptr && named->kind == ExpressionKind::name
                        && named->referenced_name) {
                        add(named->referenced_name->spelling);
                    }
                }
                return indexes;
            };
            const auto element_choice = [&](const vhdl::AggregateAssociation& association) {
                if (association.choice_marker == Marker::none) {
                    return !association.choice_spelling.empty() || !association.choices.empty();
                }
                // `A | B =>`: the parser marks a choice list an array
                // choice; in a record aggregate each choice is an element
                // simple name (9.3.3.2).
                return association.choice_marker == Marker::vhdl_array_choice
                    && !association.choices.empty()
                    && std::ranges::all_of(association.choices, [&](const ExpressionId choice) {
                           const auto* const named = node(choice);
                           return named != nullptr && named->kind == ExpressionKind::name
                               && named->referenced_name;
                       });
            };
            std::vector<bool> named(elements.size());
            std::size_t position { };
            for (const auto& association : associations) {
                if (association.positional()) {
                    if (position < named.size()) {
                        named[position] = true;
                    }
                    ++position;
                } else if (element_choice(association)) {
                    for (const auto index : chosen_elements(association)) {
                        named[index] = true;
                    }
                }
            }
            position = 0U;
            for (const auto& association : associations) {
                Type element;
                if (association.positional()) {
                    if (position < elements.size()) {
                        element = elements[position];
                    }
                    ++position;
                } else if (association.choice_marker == Marker::vhdl_others_choice) {
                    for (std::size_t index { }; index < elements.size(); ++index) {
                        if (named[index]) {
                            continue;
                        }
                        if (!element) {
                            element = elements[index];
                        } else if (element != elements[index]) {
                            element = { };
                            break;
                        }
                    }
                } else if (element_choice(association)) {
                    // 9.3.3.2: the elements several choices name shall have
                    // one type, that of the element association's value.
                    bool first = true;
                    for (const auto index : chosen_elements(association)) {
                        const auto& chosen = elements[index];
                        if (first) {
                            element = chosen;
                            first = false;
                        } else if (element != chosen) {
                            element = { };
                            break;
                        }
                    }
                    // The choice is an element simple name, selected by the
                    // aggregate's type (9.3.3.2), not a visible declaration.
                    for (const auto choice : association.choices) {
                        if (auto* const choice_node = node(choice);
                            choice_node != nullptr && choice_node->kind == ExpressionKind::name) {
                            store_pseudo(choice, Interpretation::member);
                            if (choice_node->referenced_name) {
                                auto& choice_name = *choice_node->referenced_name;
                                choice_name.selected.reset();
                                choice_name.overloads.clear();
                                choice_name.analyzed = true;
                                // The element the choice names, by its
                                // lexical identity (Name::element_positions).
                                const auto element_position = types_.record_element_position(
                                    type, support::vhdl_symbol(choice_name.spelling));
                                choice_name.element_positions.clear();
                                if (element_position) {
                                    choice_name.element_positions.push_back(*element_position);
                                }
                                // A choice that names no element keeps none:
                                // the aggregate check reports it (9.3.3.2,
                                // FSIM-ELAB-VHAGG-008).
                            } else if (semantic::lookup_verify_enabled()) {
                                // Verify mode: a choice typing takes as an
                                // element simple name has a name to store
                                // the element's position on.
                                std::fprintf(stderr, "FSIM_VERIFY_LOOKUP_INDEXES: element choice "
                                    "(expression %u) has no name to store its position\n",
                                    static_cast<unsigned>(choice.value()));
                                semantic::lookup_mismatch(
                                    "typing: record aggregate choice position");
                            }
                        }
                    }
                }
                if (element) {
                    select(association.value, element);
                } else {
                    unmodeled_.insert(association.value.value());
                }
            }
            return;
        }
        if (type_class != TypeClass::array) {
            return;
        }
        const auto dimensions = types_.dimensions(type);
        const auto index_type = index_of(type, dimension);
        for (const auto& association : associations) {
            for (const auto choice : association.choices) {
                select_range_or_value(choice, index_type);
            }
            if (dimension + 1U < dimensions) {
                const auto* value = node(association.value);
                if (value != nullptr && value->kind == ExpressionKind::aggregate) {
                    store_pseudo(association.value, Interpretation::aggregate);
                    select_aggregate(association.value, type, dimension + 1U);
                } else if (value != nullptr && value->kind == ExpressionKind::string_literal) {
                    store_pseudo(association.value, Interpretation::literal);
                } else {
                    unmodeled_.insert(association.value.value());
                }
                continue;
            }
            // 9.3.3.3 (2008): a positional or named element of a
            // one-dimensional aggregate is an element or a slice of the
            // aggregate's type.
            const auto element = types_.element(type);
            if (!element) {
                // An element of an interface type (6.5.3): not typed here.
                unmodeled_.insert(association.value.value());
                continue;
            }
            const auto value = interpret(association.value); // copy: the map may grow
            bool element_fits = value.unmodeled;
            bool array_fits = false;
            const bool slices = dimensions == 1U && year(scope_of(*e)) >= 2008U;
            for (const auto& meaning : value.list) {
                element_fits = element_fits || fits(meaning, element) != 0;
                // A nested aggregate or string literal (pseudo) as well.
                array_fits = array_fits || (slices && fits(meaning, type) != 0);
            }
            select(association.value, element_fits || !array_fits ? element : type);
        }
        (void)e;
    }

    void store_pseudo(const ExpressionId id, const Interpretation kind)
    {
        if (auto* e = node(id)) {
            e->interpretation = kind;
            typed_.insert(id.value());
        }
    }

    /// A choice or range bound: a range `L to R` / `L downto R` (a binary
    /// node of a choice), a range attribute, or a value, of type `want`.
    void select_range_or_value(const ExpressionId id, const Type& want)
    {
        auto* e = node(id);
        if (e == nullptr) {
            return;
        }
        if (e->kind == ExpressionKind::default_choice || e->marker == Marker::vhdl_others_choice) {
            store_pseudo(id, Interpretation::literal);
            return;
        }
        if (range_node(*e)) {
            (void)select(id, want);
            return;
        }
        // A discrete subtype indication or range attribute as a choice.
        const auto& found = interpret(id);
        if (!found.unmodeled && found.list.size() == 1U
            && (found.list.front().type_mark || found.list.front().range)) {
            (void)select(id, { });
            return;
        }
        select(id, want);
    }

    /// The types both bounds of a range can have (5.3.2.2): a type both
    /// have, or the type one has and the other's universal type converts
    /// to; a non-universal type wins over the universal one it converts.
    [[nodiscard]] std::vector<Type> bound_types(const Interpretations& lefts,
        const Interpretations& rights) const
    {
        // 5.3.2.2: both bounds universal_integer (universal_real) have the
        // universal type, whatever other types their operators could give
        // (12.5: no implicit conversion is needed).
        const auto has_universal = [](const Interpretations& found, const Type::Kind kind) {
            return std::ranges::any_of(found.list, [&](const Meaning& meaning) {
                return meaning.pseudo == Pseudo::none && meaning.type.kind == kind;
            });
        };
        if (has_universal(lefts, Type::Kind::universal_integer)
            && has_universal(rights, Type::Kind::universal_integer)) {
            return { Types::universal_integer() };
        }
        if (has_universal(lefts, Type::Kind::universal_real)
            && has_universal(rights, Type::Kind::universal_real)) {
            return { Types::universal_real() };
        }
        std::vector<Type> common;
        const auto add = [&](const Type& type) {
            if (type && std::ranges::find(common, type) == common.end()) {
                common.push_back(type);
            }
        };
        for (const auto& l : lefts.list) {
            for (const auto& r : rights.list) {
                if (l.pseudo != Pseudo::none || r.pseudo != Pseudo::none) {
                    continue;
                }
                if (l.type == r.type) {
                    add(l.type);
                } else if (fit_types(types_, l.type, r.type) != 0) {
                    add(r.type);
                } else if (fit_types(types_, r.type, l.type) != 0) {
                    add(l.type);
                }
            }
        }
        // A non-universal type wins over the universal one it converts.
        if (common.size() > 1U) {
            std::erase_if(common, [&](const Type& type) {
                return type.kind == Type::Kind::universal_integer
                    || type.kind == Type::Kind::universal_real;
            });
        }
        return common;
    }

    /// The index type of dimension `dimension` of array type `array`: its
    /// index subtype's type, or for a discrete range in the array
    /// definition the type of the range's bounds (5.3.2.1, 5.3.2.2).
    [[nodiscard]] Type index_of(const Type& array, const std::size_t dimension)
    {
        if (auto type = types_.index(array, dimension)) {
            return type;
        }
        if (array.kind != Type::Kind::declared) {
            return { };
        }
        const auto* definition = design_.vhdl_hir.find_type(array.declared);
        if (definition == nullptr || dimension >= definition->array_dimensions.size()
            || !definition->array_dimensions[dimension].constraint) {
            return { };
        }
        const auto& range = *definition->array_dimensions[dimension].constraint;
        if (range.left_expression && range.right_expression) {
            const auto& lefts = interpret(*range.left_expression);
            const auto& rights = interpret(*range.right_expression);
            if (lefts.unmodeled || rights.unmodeled) {
                return { };
            }
            const auto common = bound_types(lefts, rights);
            if (common.size() != 1U) {
                return { };
            }
            return common.front().kind == Type::Kind::universal_integer
                ? standard_type(support::StandardDeclaration::integer)
                : common.front();
        }
        if (range.left_expression) {
            // A range attribute or discrete subtype name (5.3.2.1).
            const auto& found = interpret(*range.left_expression);
            return !found.unmodeled && found.list.size() == 1U ? found.list.front().type : Type { };
        }
        if (range.kind == vhdl::RangeKind::integer && range.left && range.right) {
            // Literal bounds folded by the front end: universal_integer,
            // so INTEGER (5.3.2.2).
            return standard_type(support::StandardDeclaration::integer);
        }
        return { };
    }

    /// The type of a discrete range written as a subtype indication
    /// `T range L to R` (5.3.2.2, 10.10): the base type of the type mark
    /// `mark`, the context in which both bounds are typed; none when the
    /// mark denotes no subtype (the error is the mark's).
    Type select_marked_bounds(const ExpressionId mark, const ExpressionId left,
        const std::optional<ExpressionId> right)
    {
        const auto type = subtype_actual(mark);
        if (!type) {
            (void)select(mark, { });
            (void)select(left, { });
            if (right) {
                (void)select(*right, { });
            }
            return { };
        }
        select_subtype_actual(mark);
        (void)select(left, type);
        if (right) {
            (void)select(*right, type);
        }
        return type;
    }

    /// The type of a discrete range given by two bounds (5.3.2.2, 10.10,
    /// 11.8): the one type both bounds can have; INTEGER when both are
    /// universal_integer (5.3.2.2 note) or `universal` when `universal_ok`.
    Type select_bounds(const ExpressionId left, const std::optional<ExpressionId> right)
    {
        if (!right) {
            // A discrete subtype indication or a range attribute.
            const auto& found = interpret(left);
            if (found.unmodeled || found.list.size() != 1U) {
                return select(left, { });
            }
            const auto type = found.list.front().type;
            (void)select(left, { });
            return type;
        }
        // 5.2.1: each bound of a range is an expression (9.1).
        const bool left_mark = report_no_value(left, false);
        if (report_no_value(*right, false) || left_mark) {
            return { };
        }
        const auto& lefts = interpret(left);
        const auto& rights = interpret(*right);
        if (lefts.unmodeled || rights.unmodeled) {
            (void)select(left, { });
            (void)select(*right, { });
            return { };
        }
        const auto common = bound_types(lefts, rights);
        Type type = common.size() == 1U ? common.front() : Type { };
        if (type.kind == Type::Kind::universal_integer) {
            type = standard_type(support::StandardDeclaration::integer);
        }
        if (!type) {
            const auto* e = node(left);
            if (e != nullptr && !reported_.contains(left.value())) {
                reported_.insert(left.value());
                error(common.empty() ? "FSIM-VHDL-TYPE-001" : "FSIM-VHDL-TYPE-002",
                    common.empty()
                        ? "the bounds of the range have no common discrete type (IEEE 1076-2019 5.3.2.2, 12.5)"
                        : "the type of the range is ambiguous (IEEE 1076-2019 5.3.2.2, 12.5)",
                    e->source);
            }
            return { };
        }
        select(left, type);
        select(*right, type);
        return type;
    }

    // The type of a loop parameter is the type of its discrete range (10.10;
    // 5.3.2.2 for universal_integer bounds): stored as the parameter's type
    // mark, a type declaration or a STD.STANDARD row (the HIR's placeholder
    // subtype carries no written mark).
    void store_parameter_type(const vhdl::Declaration& parameter, const Type& type)
    {
        vhdl::Name mark;
        if (type.kind == Type::Kind::standard) {
            mark.standard = type.standard;
        } else if (type.kind == Type::Kind::universal_integer) {
            mark.standard = support::StandardDeclaration::integer;
        } else if (type.kind == Type::Kind::declared) {
            const auto* definition = design_.vhdl_hir.find_type(type.declared);
            if (definition == nullptr || !definition->declaration.valid()) {
                return;
            }
            mark.selected = definition->declaration;
        } else {
            return;
        }
        auto& declarations = design_.vhdl_hir.mutable_declarations();
        const auto position = static_cast<std::size_t>(&parameter - design_.vhdl_hir.declarations().data());
        if (position >= declarations.size() || !declarations[position].subtype) {
            return;
        }
        auto& subtype = *declarations[position].subtype;
        // The mark names the decided type (10.10, 11.8), not the HIR's
        // INTEGER placeholder.
        if (type.kind == Type::Kind::declared) {
            mark.spelling = design_.vhdl_hir.find_type(type.declared)->name;
        } else {
            mark.spelling = std::string { support::name(mark.standard) };
        }
        mark.canonical = support::canonical_vhdl_spelling(mark.spelling);
        mark.symbol = support::vhdl_symbol(mark.text());
        mark.analyzed = true;
        // The parameter's type (10.10, 11.8) is the stored mark; the HIR's
        // INTEGER type_mark is the storage representation (values of a
        // discrete type are held as positions), which the runtime binding
        // of the parameter sizes from.
        subtype.written_type_mark = std::move(mark);
    }

    /// P'BASE denotes the base type of the type or subtype P denotes (or,
    /// from 1076-2019, of the object P names) and is allowed only as the
    /// prefix of another attribute (IEEE 1076-2019 16.2.2): the attribute
    /// name becomes the type mark of that base type, stored analyzed (the
    /// type's declaration, or its STD.STANDARD row), so every later reader
    /// reads the prefix `T'BASE'LEFT` as the type mark of the base type.
    /// The base type is typing's (a Type is a base type, 5.1), never the
    /// prefix's spelling. A base type without a declaration (none, a
    /// universal or served type) leaves the attribute name as written.
    void denote_base_type(Expression& e, const Type& type)
    {
        vhdl::Name mark;
        if (type.kind == Type::Kind::standard) {
            mark.standard = type.standard;
            mark.spelling = std::string { support::name(type.standard) };
        } else if (type.kind == Type::Kind::declared) {
            const auto* const definition = design_.vhdl_hir.find_type(type.declared);
            if (definition == nullptr || !definition->declaration.valid()) {
                return;
            }
            mark.selected = definition->declaration;
            mark.spelling = definition->name;
        } else {
            return;
        }
        mark.canonical = support::canonical_vhdl_spelling(mark.spelling);
        mark.symbol = support::vhdl_symbol(mark.text());
        mark.source = e.source;
        mark.analyzed = true;
        e.kind = vhdl::ExpressionKind::name;
        e.text = mark.spelling;
        e.operands.clear();
        e.argument_names.clear();
        e.argument_symbols.clear();
        e.predefined_attribute.reset();
        e.resolved_declaration.reset();
        e.resolved_formals.clear();
        e.interpretation = Interpretation::type_mark;
        e.type = type;
        const auto declared = mark.selected ? *mark.selected : DeclarationId { };
        const auto standard = mark.standard;
        e.referenced_name = std::move(mark);
        stamp_denoted(e, standard, declared);
    }

    /// No type, or a type the pass does not model: a classified interface
    /// type (5.8.3-5.8.10). An unclassified or private interface type is
    /// modeled (its operations are "=" and "/=", 5.8.2).
    [[nodiscard]] bool unknown_type(const Type& type) const
    {
        return !type
            || (types_.class_of(type) == TypeClass::none
                && types_.interface_declaration(type) == nullptr);
    }

    void store(Expression& e, const Meaning& meaning, const Type& expected)
    {
        typed_.insert(e.id.value());
        e.interpretation = meaning.kind;
        e.type = meaning.pseudo == Pseudo::none ? meaning.type : expected;
        if (e.type.kind == Type::Kind::anonymous) {
            // The anonymous type of an interface object (6.5.2) is the
            // template's: elaboration types the actual (TypeIdentity::Kind).
            e.type = { };
        }
        e.resolved_standard = meaning.standard;
        e.predefined_operation = meaning.operation;
        e.predefined_attribute = meaning.attribute;
        // The STD.REFLECTION method the call selected (16.12): no
        // declaration exists for it; the lowering decides by the row.
        e.served_method = meaning.served_method;
        e.served_receiver_methods = meaning.served_receiver_methods;
        e.implicit_dereferences = meaning.dereferences;
        e.resolved_formals.clear();
        if (meaning.kind != Interpretation::operation
            && std::ranges::any_of(meaning.formals, [](const std::uint32_t formal) { return formal != vhdl::no_formal; })) {
            e.resolved_formals = meaning.formals;
        }
        if ((meaning.kind == Interpretation::function_call
                || meaning.kind == Interpretation::enumeration_literal
                || meaning.kind == Interpretation::physical_literal
                || meaning.kind == Interpretation::attribute)
            && meaning.declaration.valid()) {
            e.resolved_declaration = meaning.declaration;
            if (meaning.kind == Interpretation::function_call) {
                check_1987_file_parameters(meaning.declaration, scope_of(e), e.source);
            }
        } else if (meaning.kind == Interpretation::index && meaning.declaration.valid()) {
            // `f(i)` read as `f()(i)` (8.4, 4.2.2.1): the element of the
            // result of a call of f without actuals; f is the callee. An
            // indexed name of an object records no declaration here.
            if (const auto* const callee = declaration(meaning.declaration);
                callee != nullptr && callee->callable) {
                e.resolved_declaration = meaning.declaration;
            }
        }
        record_on_name(e, meaning);
        store_element_positions(e, meaning);
        name_boolean_literal(e, meaning);
        decide_boolean_value(e, meaning);
        if (meaning.kind == Interpretation::attribute
            && meaning.attribute == vhdl::PredefinedAttribute::base) {
            denote_base_type(e, e.type);
            return;
        }
        // A name that denotes a type (the prefix TIME of TIME'VALUE, 16.2)
        // and a qualified expression (`time'(x)`, 9.3.5) record the
        // compiler-provided type their mark denotes (16.3-16.8).
        if (meaning.kind == Interpretation::type_mark) {
            stamp_denoted(e, meaning.standard, meaning.declaration);
        } else if (meaning.kind == Interpretation::qualified) {
            const auto* const mark = e.qualified_type_mark ? &*e.qualified_type_mark
                : e.referenced_name                         ? &*e.referenced_name
                                                            : nullptr;
            if (mark != nullptr && mark->selected_parts == 0U) {
                stamp_denoted(e, mark->standard,
                    mark->selected ? *mark->selected : DeclarationId { });
            }
        }
    }

    /// A node the front end read as BOOLEAN's literal TRUE or FALSE whose
    /// interpretation is a declaration (boolean_literal: a declared
    /// enumeration literal or parameterless function overloading it, an
    /// object hiding it; 12.3, 12.5) is the name of that declaration, stored
    /// as any analyzed name is: every reader takes its value from the
    /// declaration, never BOOLEAN's from the designator.
    void name_boolean_literal(Expression& e, const Meaning& meaning) const
    {
        if (e.kind != ExpressionKind::boolean_literal || !meaning.declaration.valid()) {
            return;
        }
        vhdl::Name name;
        name.spelling = e.text;
        name.canonical = support::canonical_vhdl_spelling(name.spelling);
        name.symbol = support::vhdl_symbol(e.text);
        name.source = e.source;
        name.selected = meaning.declaration;
        if (meaning.kind != Interpretation::object) {
            name.overloads = { meaning.declaration };
        }
        name.analyzed = true;
        e.referenced_name = std::move(name);
        e.kind = ExpressionKind::name;
    }

    /// A boolean_literal node left after name_boolean_literal denotes a
    /// literal of STD.STANDARD's BOOLEAN (5.2.2.1, 16.3): the one whose
    /// designator is the identifier written (15.4), TRUE for the condition
    /// the parser supplies (marker vhdl_implicit_true). A value the pass
    /// that made a node already stored is kept.
    static void decide_boolean_value(Expression& e, const Meaning& meaning)
    {
        if (e.kind != ExpressionKind::boolean_literal || meaning.declaration.valid()
            || e.boolean_value) {
            return;
        }
        e.boolean_value = e.marker == support::ExpressionMarker::vhdl_implicit_true
            ? std::optional { true }
            : standard_boolean_literal(support::vhdl_symbol(e.text));
    }

    /// The name an expression writes records the declaration its
    /// interpretation selected (12.3, 12.5): the callee, literal, unit,
    /// attribute or type mark, and a qualified expression's mark. It is
    /// analyzed from then on, so the link rebinds it and no later phase
    /// looks it up again by its spelling. A meaning with no declaration (a
    /// STANDARD row, a predefined operation or attribute) is an analyzed
    /// name with no selection: resolved_standard, predefined_operation and
    /// predefined_attribute hold it.
    void record_on_name(Expression& e, const Meaning& meaning)
    {
        if (!e.referenced_name) {
            return;
        }
        if (e.referenced_name->analyzed) {
            // The name's visible declarations were stored before its context
            // was known: a literal of STANDARD the context selected (SOH of
            // CHARACTER, ERROR of SEVERITY_LEVEL; 12.5, 16.3) isn't the
            // declared literal that overloads it.
            if (meaning.kind == Interpretation::enumeration_literal
                && !meaning.declaration.valid()
                && meaning.standard != support::StandardDeclaration::none) {
                e.referenced_name->selected.reset();
                e.referenced_name->overloads.clear();
            }
            return;
        }
        auto& name = *e.referenced_name;
        // A qualified expression's name is its type mark (9.3.5), never a
        // method: the mark as analysis resolved it.
        if (meaning.kind == Interpretation::qualified) {
            if (e.qualified_type_mark && e.qualified_type_mark->analyzed
                && &*e.qualified_type_mark != &name) {
                name.selected = e.qualified_type_mark->selected;
                name.overloads = e.qualified_type_mark->overloads;
                name.standard = e.qualified_type_mark->standard;
                name.selected_parts = e.qualified_type_mark->selected_parts;
                name.analyzed = true;
            }
            return;
        }
        // A method name's selection is its prefix object (8.3, 5.6.2);
        // resolved_declaration holds the method.
        if (method_name(name)) {
            return;
        }
        std::optional<DeclarationId> selected;
        switch (meaning.kind) {
        case Interpretation::function_call:
        case Interpretation::enumeration_literal:
        case Interpretation::physical_literal:
        case Interpretation::attribute:
        case Interpretation::type_mark:
            if (meaning.declaration.valid()) {
                selected = meaning.declaration;
            }
            break;
        case Interpretation::operation:
            // An implicit operation (5.x): its declaration is the type's,
            // not a callee the name selects.
            break;
        default:
            return;
        }
        if (!selected) {
            if (meaning.standard == support::StandardDeclaration::none
                && meaning.operation == vhdl::PredefinedOperation::none
                && !meaning.attribute) {
                return;
            }
            name.selected.reset();
            name.overloads.clear();
            name.analyzed = true;
            return;
        }
        name.selected = selected;
        name.overloads = { *selected };
        name.analyzed = true;
    }

    /// The compiler-provided type a type mark denotes (16.3-16.8), on the
    /// expression `e` that writes it: a STANDARD row by the row, a declared
    /// type by its native identity; nothing for another type.
    void stamp_denoted(Expression& e, const support::StandardDeclaration standard,
        const DeclarationId declared)
    {
        auto provided = standard != support::StandardDeclaration::none
            ? provided_type_of(standard).value_or(vhdl::ProvidedType::none)
            : vhdl::ProvidedType::none;
        if (provided == vhdl::ProvidedType::none && declared.valid()) {
            const auto* const found = declaration(declared);
            if (found != nullptr && found->declared_type) {
                provided = CompiledDesignResolver { design_, UnitId { } }.vhdl_provided_type_of(
                    *found->declared_type);
            }
        }
        if (provided != vhdl::ProvidedType::none) {
            e.denoted_provided_type = provided;
        }
    }

    /// A function call whose name denotes a predefined operator through a
    /// subprogram alias (6.6.3: an alias of an implicitly declared operation
    /// or of a STANDARD operator), with no declaration of its own: the call
    /// applies that operator to its actuals, so it becomes the operator node
    /// the operator symbol call `"+"(l, r)` is (9.2, 4.5.2), its operands in
    /// formal order.
    void operator_call(Expression& e, const Meaning& meaning)
    {
        // An implicit operation's meaning carries its type's declaration
        // (5.x), not a subprogram of its own; an explicit function stays a call.
        if (e.kind != vhdl::ExpressionKind::call
            || (meaning.kind == Interpretation::function_call && meaning.declaration.valid())
            || (e.operands.size() != 1U && e.operands.size() != 2U)
            || (meaning.kind != Interpretation::operation
                && meaning.kind != Interpretation::function_call)) {
            return;
        }
        auto op = vhdl::operator_of_predefined(meaning.operation, e.operands.size());
        if (op == support::VhdlOperator::none
            && meaning.standard != support::StandardDeclaration::none) {
            // A STANDARD operator row (16.3): its designator is an operator
            // symbol (4.2).
            op = vhdl::standard_operator_symbol(meaning.standard);
        }
        if (op == support::VhdlOperator::none) {
            return;
        }
        if (meaning.formals.size() == e.operands.size()) {
            std::vector<ExpressionId> ordered(e.operands.size());
            std::vector<bool> placed(e.operands.size());
            bool complete = true;
            for (std::size_t index { }; index < e.operands.size(); ++index) {
                const auto formal = meaning.formals[index];
                if (formal >= ordered.size() || placed[formal]) {
                    complete = false;
                    break;
                }
                ordered[formal] = e.operands[index];
                placed[formal] = true;
            }
            if (complete) {
                e.operands = std::move(ordered);
            }
        }
        e.kind = e.operands.size() == 2U ? vhdl::ExpressionKind::binary
                                         : vhdl::ExpressionKind::unary;
        e.text = std::string { support::vhdl_operator_text(op) };
        e.operator_symbol = op;
        e.operator_symbol_call = true;
        e.argument_names.clear();
        e.argument_symbols.clear();
        e.resolved_formals.clear();
        e.referenced_name.reset();
    }

    /// The dimension of an array attribute is 1 when it is left out (16.2.3):
    /// `A'LENGTH(1)` is stored as `A'LENGTH`, the one form later phases read.
    void first_dimension(Expression& e, const Meaning& meaning)
    {
        using A = vhdl::PredefinedAttribute;
        if (meaning.kind != Interpretation::attribute || !meaning.attribute
            || e.operands.size() != 2U || e.marker != support::ExpressionMarker::none) {
            return;
        }
        switch (*meaning.attribute) {
        case A::left:
        case A::right:
        case A::high:
        case A::low:
        case A::range:
        case A::reverse_range:
        case A::length:
        case A::ascending:
            break;
        default:
            return;
        }
        const auto* const argument = node(e.operands[1]);
        if (argument == nullptr || argument->kind != ExpressionKind::integer_literal
            || argument->text != "1") {
            return;
        }
        // A scalar prefix has no dimensions: `T'LEFT(1)` stays as written and
        // is an error (16.2.2).
        const auto& prefix = interpret(e.operands.front());
        if (std::ranges::none_of(prefix.list, [&](const Meaning& candidate) {
                const auto type_class = types_.class_of(candidate.type);
                return type_class == TypeClass::array || type_class == TypeClass::access;
            })) {
            return;
        }
        e.operands.resize(1U);
        if (e.argument_names.size() > 1U) {
            e.argument_names.resize(1U);
        }
        if (e.argument_symbols.size() > 1U) {
            e.argument_symbols.resize(1U);
        }
        if (e.resolved_formals.size() > 1U) {
            e.resolved_formals.resize(1U);
        }
    }

    // ---- contexts ---------------------------------------------------------

    void condition(const ExpressionId id)
    {
        (void)select(id, standard_type(support::StandardDeclaration::boolean), true);
    }

    /// The constraints of a subtype indication (5.2.1, 5.3.2.2, 6.3).
    /// `declared`: the type an array type declaration defines, whose
    /// indication (its type definition) is typed against it (5.3.2.1).
    void type_subtype(const vhdl::SubtypeIndication& subtype, const Type& declared = { })
    {
        const auto base = declared ? declared : types_.of_subtype(subtype);
        if (!base) {
            return;
        }
        const auto type_class = types_.class_of(base);
        // 5.3.2.2, 6.3: an index constraint of an access type constrains the
        // designated array type.
        const auto constrained = type_class == TypeClass::access
                && types_.class_of(types_.designated(base)) == TypeClass::array
            ? types_.designated(base)
            : base;
        for (std::size_t index { }; index < subtype.constraints.size(); ++index) {
            const auto& range = subtype.constraints[index];
            const bool array = types_.class_of(constrained) == TypeClass::array;
            if (array && range.kind != vhdl::RangeKind::array_index) {
                // 5.2.1: the bounds of a range constraint are of the type
                // mark's base type, here an array type, which no range has
                // (a range constraint on an array mark is an analysis
                // error, 6.3); they are not of an index type, which only an
                // index constraint gives them (5.3.2.2).
                for (const auto& bound : { range.left_expression, range.right_expression }) {
                    if (bound) {
                        unmodeled_.insert(bound->value());
                    }
                }
                continue;
            }
            const auto want = array ? index_of(constrained, index) : base;
            type_range(range, want);
        }
        // 5.3.3 record constraints (and 5.3.2.2 array element constraints):
        // each element constraint's path selects an element by type (8.3),
        // and its index constraint's bounds are of that element's index
        // types. Each path step is one selection (ElementConstraint): ""
        // the element subtype of an array (5.3.2.2), a simple name the
        // record element it names (5.3.3).
        for (const auto& element : subtype.element_constraints) {
            auto current = constrained;
            for (const auto& step : element.path) {
                if (!current) {
                    break;
                }
                const auto step_class = types_.class_of(current);
                if (step.empty()) {
                    current = step_class == TypeClass::array ? types_.element(current) : Type { };
                } else {
                    current = step_class == TypeClass::record
                        ? types_.record_element(current, support::vhdl_symbol(step))
                        : Type { };
                }
            }
            for (std::size_t index { }; index < element.constraints.size(); ++index) {
                const auto want = current && types_.class_of(current) == TypeClass::array
                    ? index_of(current, index)
                    : Type { };
                if (want) {
                    type_range(element.constraints[index], want);
                    continue;
                }
                for (const auto& bound : { element.constraints[index].left_expression,
                         element.constraints[index].right_expression }) {
                    if (bound) {
                        unmodeled_.insert(bound->value());
                    }
                }
            }
        }
    }

    /// The bounds of an integer, floating or physical type definition
    /// (3.1.2, 5.2.3.1, 5.2.5.1): each is of some integer (floating) type,
    /// the two need not be of one type; they are typed alone unless one type
    /// is common to both.
    void type_scalar_bounds(const ExpressionId left, const ExpressionId right)
    {
        const bool left_mark = report_no_value(left, false);
        if (report_no_value(right, false) || left_mark) {
            return;
        }
        const auto& lefts = interpret(left);
        const auto& rights = interpret(right);
        if (lefts.unmodeled || rights.unmodeled || bound_types(lefts, rights).size() != 1U) {
            (void)select(left, { });
            (void)select(right, { });
            return;
        }
        (void)select_bounds(left, right);
    }

    void type_range(const vhdl::RangeConstraint& range, const Type& want)
    {
        if (range.direction_from_bounds) {
            for (const auto& bound : { range.left_expression, range.right_expression }) {
                if (bound) {
                    range_name_bounds_.insert(bound->value());
                }
            }
        }
        if (range_bounds_name_no_value(range)) {
            return;
        }
        if (range.left_expression && range.right_expression && !want) {
            (void)select_bounds(*range.left_expression, range.right_expression);
            return;
        }
        for (const auto& bound : { range.left_expression, range.right_expression }) {
            if (bound) {
                select_range_or_value(*bound, want);
            }
        }
    }

    void type_declaration(const vhdl::Declaration& d)
    {
        using Form = vhdl::DeclarationForm;
        // A package or subprogram instantiation's generic map (4.9, 4.4,
        // 6.5.7.2); a call with a generic map is the call of such an
        // implicit instance (9.3.4).
        if ((d.form == Form::package_instance || d.form == Form::generic_function_instance
                || d.form == Form::generic_procedure_instance)
            && d.package) {
            type_package_map(*d.package, d.scope, d.form != Form::package_instance);
        }
        const auto* defined = d.declared_type
            ? design_.vhdl_hir.find_type(*d.declared_type)
            : nullptr;
        if (defined != nullptr && defined->scalar_type && d.subtype) {
            // An integer or floating type definition: each bound is of some
            // integer (floating) type, typed without context (5.2.3.1,
            // 5.2.5.1); the INTEGER/REAL representation is no context.
            for (const auto& range : d.subtype->constraints) {
                if (range_bounds_name_no_value(range)) {
                    continue;
                }
                for (const auto& bound : { range.left_expression, range.right_expression }) {
                    if (bound) {
                        select_range_or_value(*bound, Type { });
                    }
                }
                check_scalar_definition_bounds(range, d);
            }
            decide_scalar_definition_class(d, *defined);
        } else if (d.subtype) {
            // An array type declaration's indication is its type definition:
            // its index constraint constrains the type the declaration
            // defines (5.3.2.1), not a type its mark resolves to (none
            // before a local declaration's type exists).
            type_subtype(*d.subtype,
                defined != nullptr && d.form == Form::type
                        && defined->form == vhdl::TypeForm::array
                    ? types_.of_type_declaration(d)
                    : Type { });
        }
        if (d.callable && d.callable->return_type) {
            type_subtype(*d.callable->return_type);
        }
        if (d.initializer) {
            switch (d.form) {
            case Form::constant:
            case Form::signal:
            case Form::variable:
            case Form::port:
            case Form::generic_constant:
                if (d.subtype) {
                    const auto type = types_.of_subtype(*d.subtype);
                    if (type) {
                        (void)select(*d.initializer, type);
                    } else {
                        unmodeled_.insert(d.initializer->value());
                    }
                }
                break;
            case Form::alias:
                // 6.6.2: an object alias's name denotes an object (an
                // element, slice or field too) of the base type of the
                // alias's subtype indication, or, without one, of the
                // type of that name.
                if (d.alias_signature) {
                    unmodeled_.insert(d.initializer->value());
                } else if (d.subtype) {
                    const auto type = types_.of_subtype(*d.subtype);
                    if (type) {
                        (void)select(*d.initializer, type);
                    } else {
                        unmodeled_.insert(d.initializer->value());
                    }
                } else {
                    const auto& named = interpret(*d.initializer);
                    if (!named.unmodeled && named.list.size() == 1U && named.list.front().type
                        && named.list.front().pseudo == Pseudo::none
                        && !named.list.front().type_mark) {
                        (void)select(*d.initializer, named.list.front().type);
                    } else {
                        unmodeled_.insert(d.initializer->value());
                    }
                }
                break;
            case Form::file:
                // The file logical name (5.5.2).
                (void)select(*d.initializer, standard_type(support::StandardDeclaration::string));
                break;
            case Form::attribute_specification:
                if (d.attribute && d.attribute->subtype) {
                    const auto type = types_.of_subtype(*d.attribute->subtype);
                    if (type) {
                        (void)select(*d.initializer, type);
                    }
                } else {
                    unmodeled_.insert(d.initializer->value());
                }
                break;
            default:
                unmodeled_.insert(d.initializer->value());
                break;
            }
        }
        if (d.form == vhdl::DeclarationForm::attribute_specification && d.attribute
            && !d.attribute->subtype) {
            check_attribute_specification(d);
        }
        if (d.file_open_kind) {
            (void)select(*d.file_open_kind, standard_type(support::StandardDeclaration::file_open_kind));
        }
        if (d.attribute && d.attribute->value && d.attribute->subtype && !d.initializer) {
            const auto type = types_.of_subtype(*d.attribute->subtype);
            if (type) {
                (void)select(*d.attribute->value, type);
            }
        }
    }

    /// 6.6.3: the signature of a subprogram or enumeration literal alias
    /// selects exactly one of the subprograms or literals its name denotes;
    /// name analysis stored the whole visible overload set (12.3), the
    /// alias's stored target is made exact here:
    ///  - an explicit subprogram or literal: `selected` = overloads = it;
    ///  - a STD.STANDARD operation (16.3): `standard` = its row, no
    ///    declaration (readers of an alias target find no declaration);
    ///  - an operation a type declaration implicitly declares (5.2.6, 9.2):
    ///    nothing is stored (selected, overloads and standard stay empty:
    ///    no declaration exists for it, 12.3) and the signature, which
    ///    selects it, stays the alias's denotation.
    /// No match, or more than one, is an error. A target whose profiles
    /// compile-time typing does not model (generic subprograms, projected
    /// packages, methods of protected objects, unresolved types) stays as
    /// name analysis stored it.
    void type_alias_target(const std::size_t position)
    {
        using Form = vhdl::DeclarationForm;
        const auto& alias = design_.vhdl_hir.declarations()[position];
        if (alias.form != Form::alias || alias.subtype || !alias.alias_signature
            || !alias.alias_target || !alias.alias_target->analyzed) {
            return;
        }
        const auto& name = *alias.alias_target;
        const auto parts = selected_parts(name);
        if (parts.empty() || method_name(name)
            || undeclared(parts.back(), alias.scope, name.source, name)
            || generic_named(parts.back(), alias.scope, name.source, name)) {
            return;
        }
        // An alias of an uninstantiated subprogram (4.2.1, 6.6.3): its
        // template declaration has no profile here; the alias stays as
        // name analysis stored it.
        const auto uninstantiated = [&](const DeclarationId id) {
            const auto* found = declaration(id);
            return found != nullptr
                && (found->form == Form::generic_function_template
                    || found->form == Form::generic_procedure_template);
        };
        if (std::ranges::any_of(name.overloads, uninstantiated)
            || (name.selected && uninstantiated(*name.selected))) {
            return;
        }
        const auto& signature = *alias.alias_signature;
        std::vector<Type> signature_types;
        for (const auto& parameter : signature.parameters) {
            signature_types.push_back(types_.of_subtype(parameter));
        }
        Type signature_result;
        if (signature.result) {
            signature_result = types_.of_subtype(*signature.result);
        }
        if (std::ranges::any_of(signature_types, [&](const Type& type) { return unknown_type(type); })
            || (signature.result && unknown_type(signature_result))) {
            return;
        }
        const auto candidates = overloads(parts.back(), alias.scope, name.source, &name);
        if (candidates.empty()) {
            return;
        }
        const auto function_of = [&](const Profile& profile) {
            if (profile.result) {
                return true;
            }
            if (profile.source != Profile::Source::declaration) {
                return false;
            }
            const auto* found = declaration(profile.declaration);
            return found != nullptr
                && (found->form == Form::enumeration_literal
                    || (found->callable && found->callable->return_type.has_value()));
        };
        std::vector<const Profile*> matches;
        for (const auto& profile : candidates) {
            const bool function = function_of(profile);
            if (std::ranges::any_of(profile.parameters, [&](const Type& type) { return unknown_type(type); })
                || (function && unknown_type(profile.result))) {
                return; // a profile this analysis does not model
            }
            if (function != signature.result.has_value()
                || profile.parameters != signature_types
                || (function && profile.result != signature_result)) {
                continue;
            }
            const bool seen = std::ranges::any_of(matches, [&](const Profile* known) {
                return known->source == profile.source
                    && known->declaration == profile.declaration
                    && known->standard == profile.standard
                    && known->operation == profile.operation
                    && known->served == profile.served
                    && known->served_method == profile.served_method;
            });
            if (!seen) {
                matches.push_back(&profile);
            }
        }
        if (matches.size() != 1U) {
            const bool none = matches.empty();
            error(none ? "FSIM-VHDL-NAME-001" : "FSIM-VHDL-NAME-002",
                none ? "the signature of the alias selects no subprogram or enumeration literal its name denotes (IEEE 1076-2019 6.6.3)"
                     : "the signature of the alias selects more than one subprogram or enumeration literal (IEEE 1076-2019 6.6.3)",
                name.source);
            return;
        }
        const auto& match = *matches.front();
        auto& target = *design_.vhdl_hir.mutable_declarations()[position].alias_target;
        target.selected.reset();
        target.overloads.clear();
        target.standard = support::StandardDeclaration::none;
        target.predefined_operation = vhdl::PredefinedOperation::none;
        switch (match.source) {
        case Profile::Source::declaration:
            target.selected = match.declaration;
            target.overloads.push_back(match.declaration);
            break;
        case Profile::Source::standard:
            target.standard = match.standard;
            break;
        case Profile::Source::implicit:
            // An implicitly declared operation (5.x, 9.2) has no
            // declaration: the alias stores which one its signature selected
            // (its types are the signature's), so no later phase looks the
            // target up again (gate BD2 K4).
            target.predefined_operation = match.operation;
            break;
        case Profile::Source::served:
            // A STD.REFLECTION method or literal (2019 16.12) has no
            // declaration and no stored identity a target could hold.
            break;
        }
    }

    void type_definition(const vhdl::TypeDefinition& type, const ScopeId scope)
    {
        (void)scope;
        // A declared integer or floating type's base is its INTEGER/REAL
        // representation, no context for its bounds (scalar_range below).
        if ((type.form == vhdl::TypeForm::subtype || type.form == vhdl::TypeForm::alias)
            && !type.scalar_type) {
            type_subtype(type.base);
        }
        if (type.scalar_range) {
            // An integer, floating or physical type definition: the bounds
            // have any integer (floating) type (5.2.3.1, 5.2.5.1).
            const auto& range = *type.scalar_range;
            if (range.left_expression && range.right_expression) {
                type_scalar_bounds(*range.left_expression, *range.right_expression);
            }
        }
        const auto self = Types::declared(type.id);
        for (std::size_t index { }; index < type.array_dimensions.size(); ++index) {
            const auto& dimension = type.array_dimensions[index];
            if (dimension.constraint) {
                type_range(*dimension.constraint, index_of(self, index));
            }
        }
        if (type.element_subtype) {
            type_subtype(*type.element_subtype);
        }
        for (const auto& element : type.record_elements) {
            type_subtype(element.subtype);
        }
        if (type.designated_subtype) {
            type_subtype(*type.designated_subtype);
        }
        for (const auto& unit : type.physical_units) {
            if (unit.scale) {
                (void)select(*unit.scale, self);
            }
        }
    }

    /// The result type of the function whose body holds `scope`.
    [[nodiscard]] Type enclosing_result(ScopeId scope) const
    {
        for (std::size_t depth { }; depth < 256U; ++depth) {
            if (const auto found = callables_.find(scope.value()); found != callables_.end()) {
                const auto* callable = design_.vhdl_hir.find_declaration(found->second);
                return callable == nullptr ? Type { } : types_.result_of(*callable);
            }
            const auto* region = regions_.find(scope);
            if (region == nullptr || !region->enclosing) {
                return { };
            }
            scope = *region->enclosing;
        }
        return { };
    }

    /// A delay `N unit` the front end folded to its magnitude and unit name
    /// (no expression node): the unit is a name resolved by visibility
    /// like any physical literal's (5.2.4.1, 12.3), and a delay is of type
    /// TIME (10.2, 10.5.2.1), so it must denote a unit of STD.STANDARD.TIME
    /// where it is written: an object `ns` or the design unit `ns` hides it
    /// (12.3, 12.4 a)). The folded spelling is the unit's own (an alias or
    /// a declared unit is no TIME unit row), which lowering reads.
    void check_folded_delay_unit(const vhdl::DelayValue& value, const ScopeId scope)
    {
        if (value.expression || value.unit.empty() || !scope.valid()) {
            return;
        }
        const auto resolution = lookup_.visible(
            support::vhdl_symbol(value.unit), scope, regions_.begin(value.source));
        for (const auto& entry : resolution.standard) {
            if (entry.kind == StandardEntry::Kind::unit
                && entry.declaration == support::StandardDeclaration::time) {
                return;
            }
        }
        if (resolution.status == Visibility::not_found) {
            error("FSIM-VHDL-NAME-001",
                "no visible declaration of '" + value.unit + "'", value.source);
            return;
        }
        error("FSIM-VHDL-TYPE-001",
            "no interpretation of '" + value.unit
                + "' fits: it denotes no unit of type TIME here (IEEE 1076-2019 5.2.4.1, 12.5)",
            value.source);
    }

    void type_delay(const std::optional<vhdl::Delay>& delay, const ScopeId scope)
    {
        if (!delay) {
            return;
        }
        const auto time = standard_type(support::StandardDeclaration::time);
        const auto one = [&](const vhdl::DelayValue& value) {
            if (value.expression) {
                (void)select(*value.expression, time);
            }
            check_folded_delay_unit(value, scope);
        };
        one(delay->primary);
        for (const auto& value : { delay->minimum, delay->typical, delay->maximum }) {
            if (value) {
                one(*value);
            }
        }
        for (const auto& additional : delay->additional) {
            type_delay(additional, scope);
        }
    }

    void type_statement(const vhdl::Statement& s)
    {
        using Kind = vhdl::StatementKind;
        switch (s.kind) {
        case Kind::signal_assignment:
        case Kind::variable_assignment:
        case Kind::force: {
            Type target;
            const auto* written = s.target ? node(*s.target) : nullptr;
            if (written != nullptr && written->kind == ExpressionKind::aggregate) {
                // 10.5.2.1, 10.6.2.1: an aggregate target's type is that of
                // the value, typed without it (a composite type).
                std::optional<ExpressionId> source = s.value;
                if (!source && !s.waveform.empty() && !s.waveform.front().disconnect) {
                    source = s.waveform.front().value;
                }
                if (source) {
                    target = select(*source, { });
                }
                const auto target_class = target ? types_.class_of(target) : TypeClass::none;
                if (target_class == TypeClass::array || target_class == TypeClass::record) {
                    store_pseudo(*s.target, Interpretation::aggregate);
                    if (auto* stored = node(*s.target)) {
                        stored->type = target;
                    }
                    select_aggregate(*s.target, target, 0U);
                } else {
                    unmodeled_.insert(s.target->value());
                }
                for (const auto& element : s.waveform) {
                    if (source && element.value == *source) {
                        type_delay(element.delay, s.scope);
                        continue;
                    }
                    if (!element.disconnect && target) {
                        (void)select(element.value, target);
                    }
                    type_delay(element.delay, s.scope);
                }
                break;
            }
            // 10.5.2.1, 10.6.2.1: the target names a signal or a variable,
            // so it denotes an object (9.1).
            if (s.target && !report_no_value(*s.target, false)) {
                target = select(*s.target, { });
            }
            if (s.value) {
                if (target) {
                    (void)select(*s.value, target);
                } else {
                    unmodeled_.insert(s.value->value());
                }
            }
            for (const auto& element : s.waveform) {
                if (!element.disconnect) {
                    if (target) {
                        (void)select(element.value, target);
                    } else {
                        unmodeled_.insert(element.value.value());
                    }
                } else {
                    store_pseudo(element.value, Interpretation::null_value);
                }
                type_delay(element.delay, s.scope);
            }
            if (target) {
                check_others_assignment_value(s);
            }
            if (s.selected_assignment || !s.alternatives.empty()) {
                // A selected assignment: the selector is `condition`.
            }
            break;
        }
        case Kind::return_statement:
            if (s.value) {
                const auto result = enclosing_result(s.scope);
                if (result) {
                    (void)select(*s.value, result);
                } else {
                    unmodeled_.insert(s.value->value());
                }
            }
            break;
        case Kind::assertion:
        case Kind::report:
            if (s.report) {
                (void)select(*s.report, standard_type(support::StandardDeclaration::string));
            }
            if (s.severity) {
                (void)select(*s.severity, standard_type(support::StandardDeclaration::severity_level));
            }
            break;
        case Kind::procedure_call:
            type_procedure(s);
            break;
        case Kind::loop:
            break; // the range: typed first (run)
        case Kind::psl_sample:
            type_psl_sample(s);
            break;
        default:
            break;
        }
        // Conditions and selectors.
        if (s.condition) {
            const bool selection = s.kind == Kind::selection || s.selected_assignment;
            if (selection) {
                // 10.9, 10.5.4: the selector is an expression (9.1).
                const auto selector = report_no_value(*s.condition, false)
                    ? Type { }
                    : select(*s.condition, { });
                for (const auto& alternative : s.alternatives) {
                    for (const auto choice : alternative.choices) {
                        if (selector) {
                            select_range_or_value(choice, selector);
                        } else {
                            unmodeled_.insert(choice.value());
                        }
                    }
                }
            } else if (s.kind == Kind::loop && s.loop_initial) {
                // A for loop's synthesized compare (the parser's form).
                unmodeled_.insert(s.condition->value());
            } else {
                condition(*s.condition);
            }
        } else {
            for (const auto& alternative : s.alternatives) {
                for (const auto choice : alternative.choices) {
                    unmodeled_.insert(choice.value());
                }
            }
        }
        if (s.guard) {
            // A guarded assignment's implied name GUARD (11.6) that analysis
            // found no signal for has no meaning to type: elaboration
            // reports the assignment.
            const auto* const guard = node(*s.guard);
            if (s.guarded_assignment && guard != nullptr && guard->referenced_name
                && !guard->referenced_name->analyzed) {
                unmodeled_.insert(s.guard->value());
            } else if (s.guarded_assignment) {
                // The signal GUARD is a block's implicit GUARD or an
                // explicitly declared signal of type BOOLEAN (11.6): the name
                // is no condition, so no condition operator ?? converts it
                // (9.2.9 applies to conditions only).
                (void)select(*s.guard, standard_type(support::StandardDeclaration::boolean));
            } else {
                condition(*s.guard);
            }
        }
        type_delay(s.delay, s.scope);
        type_delay(s.rejection_limit, s.scope);
        type_delay(s.disconnection_delay, s.scope);
        for (const auto& sensitivity : s.sensitivities) {
            if (sensitivity.expression) {
                (void)select(*sensitivity.expression, { });
            }
        }
    }

    /// A PSL sampling statement (gate BD2 F-K-V123): each leaf is a PSL
    /// Boolean, a condition (IEEE 1076-2019 9.2.9: the condition operator
    /// applies implicitly), and each report String has type STRING (IEEE
    /// 1850-2010 5.1.5). The names after the conditions of a check-only
    /// statement each denote one object or value (1076-2019 8.1).
    void type_psl_sample(const vhdl::Statement& s)
    {
        if (!s.psl_sample) {
            return;
        }
        for (std::size_t index { }; index < s.procedure_arguments.size(); ++index) {
            const auto actual = s.procedure_arguments[index].actual;
            if (index < s.psl_sample->leaf_count) {
                psl_boolean(actual, s.scope);
            } else if (s.psl_sample->check_only) {
                // A name applied to a part holding a formal (`f(a)`) is
                // resolved by analysis only (12.3; IEEE 1850-2010 6.3.1).
                const auto* name = node(actual);
                if (name == nullptr
                    || name->marker
                        != support::ExpressionMarker::vhdl_psl_name_check) {
                    (void)select(actual, { });
                }
            } else {
                (void)select(actual, standard_type(support::StandardDeclaration::string));
            }
        }
    }

    /// A PSL Boolean (IEEE 1850-2010 5.1.2): BOOLEAN, or a Bit type, BIT or
    /// STD_ULOGIC and its subtypes (5.1.1: "Any Bit type is interpretable as
    /// a Boolean type"), in every edition. From 2008 the condition operator
    /// gives a Bit type its truth (1076-2008 9.2.9); before 2008 a BIT or a
    /// STD_ULOGIC leaf has the same truth, '1' (and 'H'), by 1850's
    /// definition of True. STD_ULOGIC is identified natively, never by name.
    void psl_boolean(const ExpressionId id, const ScopeId scope)
    {
        if (year(scope) >= 2008U) {
            condition(id);
            return;
        }
        const auto boolean = standard_type(support::StandardDeclaration::boolean);
        const auto bit = standard_type(support::StandardDeclaration::bit);
        const auto readings = interpret(id); // copy: the map may grow
        std::vector<Type> bit_types;
        bool has_boolean { };
        for (const auto& reading : readings.list) {
            if (reading.type_mark || reading.range || reading.pseudo != Pseudo::none
                || !reading.type) {
                continue;
            }
            if (reading.type == boolean) {
                has_boolean = true;
            } else if ((reading.type == bit
                           || (reading.type.kind == Type::Kind::declared
                               && vhdl_native_logic9(types_.design(), reading.type.declared)))
                && std::ranges::find(bit_types, reading.type) == bit_types.end()) {
                bit_types.push_back(reading.type);
            }
        }
        if (!has_boolean && bit_types.size() == 1U) {
            (void)select(id, bit_types.front());
            return;
        }
        condition(id);
    }

    /// A PSL built-in function call (IEEE 1850-2010 5.2.3): prev(e) has the
    /// type of its argument, one reading per reading of it (5.2.3.1);
    /// countones() is a Number, STD.STANDARD.INTEGER, and onehot(),
    /// onehot0() and isunknown() Booleans, STD.STANDARD.BOOLEAN (5.1.2,
    /// 5.1.4), of a BitVector argument typed by itself (5.1.3).
    Interpretations psl_builtin(const Expression& e)
    {
        Interpretations result;
        if (e.operands.size() != 1U) {
            result.unmodeled = true;
            return result;
        }
        if (e.marker == Marker::vhdl_psl_prev) {
            const auto readings = interpret(e.operands.front()); // copy: the map may grow
            if (readings.unmodeled) {
                result.unmodeled = true;
                return result;
            }
            for (const auto& reading : readings.list) {
                if (reading.type_mark || reading.range || reading.pseudo != Pseudo::none
                    || !reading.type) {
                    continue;
                }
                Meaning meaning;
                meaning.type = reading.type;
                meaning.kind = Interpretation::psl_builtin;
                meaning.operands = { reading.type };
                meaning.cost = reading.cost;
                meaning.signal = false;
                result.list.push_back(std::move(meaning));
            }
            return result;
        }
        Meaning meaning;
        meaning.type = standard_type(e.marker == Marker::vhdl_psl_countones
                ? support::StandardDeclaration::integer
                : support::StandardDeclaration::boolean);
        meaning.kind = Interpretation::psl_builtin;
        meaning.operands = { Type { } };
        result.list.push_back(std::move(meaning));
        return result;
    }

    void type_procedure(const vhdl::Statement& s)
    {
        if (s.predefined_operation != vhdl::PredefinedOperation::none) {
            // Retyping starts clean (idempotent): the pick below stores it.
            auto& stale = design_.vhdl_hir.mutable_statements()[statement_position(s)];
            stale.predefined_operation = vhdl::PredefinedOperation::none;
            stale.predefined_operation_type = { };
        }
        const auto parts = selected_parts(s.procedure);
        if (parts.empty()) {
            return;
        }
        if (unmodeled_method(s.procedure, parts.back())
            || undeclared(parts.back(), s.scope, s.source, s.procedure)
            || generic_named(parts.back(), s.scope, s.source, s.procedure)) {
            // A call of an unmodeled method, of a package fsim serves
            // undeclared or of a generic subprogram: census, not typed yet.
            for (const auto& argument : s.procedure_arguments) {
                unmodeled_.insert(argument.actual.value());
            }
            return;
        }
        std::vector<ExpressionId> actuals;
        std::vector<support::SymbolId> names;
        for (const auto& argument : s.procedure_arguments) {
            actuals.push_back(argument.actual);
            names.push_back(argument.formal ? argument.formal->symbol : support::SymbolId { });
        }
        std::vector<Meaning> fitting;
        unsigned best = std::numeric_limits<unsigned>::max();
        for (const auto& profile : overloads(parts.back(), s.scope, s.source, &s.procedure)) {
            if (function_profile(profile)) {
                continue;
            }
            auto meaning = apply(profile, actuals, names, 0U);
            if (!meaning) {
                continue;
            }
            meaning->declaration = profile.declaration;
            meaning->standard = profile.standard;
            meaning->operation = profile.operation;
            if (meaning->cost < best) {
                best = meaning->cost;
                fitting.clear();
            }
            if (meaning->cost == best) {
                fitting.push_back(std::move(*meaning));
            }
        }
        if (std::ranges::any_of(fitting, [](const Meaning& meaning) { return meaning.open; })) {
            for (const auto actual : actuals) {
                unmodeled_.insert(actual.value());
            }
            return; // a formal of unknown type (census)
        }
        if (fitting.size() != 1U) {
            // An actual the pass does not model fits every formal: no
            // decision (census), neither "none" nor "ambiguous".
            if (std::ranges::any_of(actuals, [&](const ExpressionId id) {
                    return actual_unmodeled(id);
                })) {
                for (const auto actual : actuals) {
                    unmodeled_.insert(actual.value());
                }
                return;
            }
            if (fitting.empty() && names_uninstantiated_only(s.procedure)) {
                error("FSIM-VHDL-TYPE-004",
                    "'" + s.procedure.spelling + "' denotes an uninstantiated subprogram, "
                        "which shall not be called except recursively within its own "
                        "body (IEEE 1076-2019 4.2.1)",
                    s.source);
                return;
            }
            error(fitting.empty() ? "FSIM-VHDL-TYPE-001" : "FSIM-VHDL-TYPE-002",
                fitting.empty()
                    ? "no visible procedure '" + s.procedure.spelling + "' fits the actuals (IEEE 1076-2019 12.5)"
                    : "the call of procedure '" + s.procedure.spelling + "' is ambiguous: "
                        + std::to_string(fitting.size()) + " procedures fit (IEEE 1076-2019 12.5)",
                s.source);
            return;
        }
        const auto& chosen = fitting.front();
        auto& statement = design_.vhdl_hir.mutable_statements()[statement_position(s)];
        if (chosen.declaration.valid() && chosen.operation == vhdl::PredefinedOperation::none) {
            statement.resolved_procedure = chosen.declaration;
            check_1987_file_parameters(chosen.declaration, s.scope, s.source);
        }
        // 5.4.3, 5.5.2: an implicit operation (DEALLOCATE, a file operation)
        // has no declaration; the operation and the type of its first
        // operand (the file or access type) are stored instead.
        if (chosen.operation != vhdl::PredefinedOperation::none) {
            statement.predefined_operation = chosen.operation;
            // The FILE (or access) operand: FILE_OPEN with a STATUS result
            // has the status first, the file second.
            const std::size_t at = chosen.operation == vhdl::PredefinedOperation::file_open_status ? 1U : 0U;
            if (at < chosen.operands.size()) {
                statement.predefined_operation_type = chosen.operands[at];
            }
        }
        statement.resolved_formals.clear();
        if (std::ranges::any_of(chosen.formals, [](const std::uint32_t formal) { return formal != vhdl::no_formal; })) {
            statement.resolved_formals = chosen.formals;
        }
        // 6.5.7.1: the conversion F of a formal part `F(f) => actual`, as
        // the analyzed Name the typing decided (anchored by the stamp).
        for (std::size_t index { }; index < statement.procedure_arguments.size(); ++index) {
            auto& argument = statement.procedure_arguments[index];
            argument.conversion.reset();
            if (index < chosen.conversions.size() && chosen.conversions[index]) {
                auto conversion = *chosen.conversions[index];
                if (argument.formal) {
                    conversion.spelling = argument.formal->spelling;
                    conversion.canonical = argument.formal->canonical;
                    if (argument.formal->symbol.valid()) {
                        conversion.symbol = argument.formal->symbol;
                    }
                    conversion.source = argument.formal->source;
                }
                argument.conversion = std::move(conversion);
            }
        }
        for (std::size_t index { }; index < actuals.size(); ++index) {
            if (select_inner(chosen, index, actuals[index], chosen.operands[index])) {
                continue;
            }
            if (chosen.operands[index]) {
                (void)select(actuals[index], chosen.operands[index]);
            }
        }
        store_call_group_elements(chosen, actuals);
        check_variable_formals(chosen, actuals);
        check_call_actuals(chosen, actuals, false, s.source);
    }

    /// 6.5.7.1, 4.2.2.2: the actual associated with a formal of class
    /// variable shall be a variable; a signal is not. Decided on the
    /// subprogram the call resolved to, whole-formal associations only.
    void check_variable_formals(const Meaning& chosen, const std::vector<ExpressionId>& actuals)
    {
        const auto* callee = chosen.operation == vhdl::PredefinedOperation::none
                && chosen.declaration.valid()
            ? declaration(chosen.declaration)
            : nullptr;
        if (callee == nullptr || !callee->callable) {
            return;
        }
        for (std::size_t index { }; index < actuals.size() && index < chosen.formals.size(); ++index) {
            const auto position = chosen.formals[index];
            if (position == vhdl::no_formal || position >= callee->callable->formals.size()
                || (index < chosen.inner.size() && chosen.inner[index].valid())) {
                continue;
            }
            const auto* formal = declaration(callee->callable->formals[position]);
            if (formal == nullptr || formal->object_class != vhdl::ObjectClass::variable) {
                continue;
            }
            const auto& found = interpret(actuals[index]);
            if (found.unmodeled || found.list.size() != 1U
                || found.list.front().kind != Interpretation::object || !found.list.front().signal) {
                continue;
            }
            const auto* actual = node(actuals[index]);
            if (actual != nullptr && !reported_.contains(actuals[index].value())) {
                reported_.insert(actuals[index].value());
                error("FSIM-VHDL-ASSOC-001",
                    "the actual associated with variable formal '" + formal->name
                        + "' is a signal; it shall be a variable (IEEE 1076-2019 4.2.2.2, 6.5.7.1)",
                    actual->source);
            }
        }
    }

    [[nodiscard]] std::size_t statement_position(const vhdl::Statement& s) const
    {
        const auto& statements = design_.vhdl_hir.statements();
        return static_cast<std::size_t>(&s - statements.data());
    }

    /// Formal generics and ports, each in declaration order (6.5.6.2,
    /// 6.5.6.3): the formals positional associations denote (6.5.7.1).
    struct InterfaceClause {
        std::vector<DeclarationId> generics;
        std::vector<DeclarationId> ports;
        /// The instantiated unit has no VHDL declaration: a design entity of
        /// another language bound at elaboration (UG900 mixed language), so
        /// no formal gives its actuals a type.
        bool undeclared { };
    };

    void type_instance(const vhdl::Instance& instance)
    {
        // An actual is typed by its formal's subtype (6.5.6.2, 6.5.7.1): the
        // formal D3 bound by name (resolve_formals) when the association
        // names the whole formal and converts nothing, or, for a positional
        // association, the formal at its position in the interface list of
        // the instantiated entity or component (6.5.7.1: positional
        // associations precede named ones). The actual of a formal generic
        // type is a subtype indication (6.5.7.2, select_subtype_actual).
        // Partial formals (`f(i)`, `f.x`), formal conversions and formals
        // whose type this generic map does not decide are left unmodeled.
        type_interface_maps(instance_interface_clause(instance), instance.generic_map,
            instance.port_map);
    }

    /// The generic map and port map of a component instantiation or of a
    /// block header (6.5.6.2, 6.5.6.3, 11.2) whose formals `clause` lists,
    /// typed as type_instance says. The actual of a formal generic
    /// subprogram is no typed expression here: analysis decides it on the
    /// typed profiles (bind_instance_subprograms, bind_block_subprograms;
    /// 6.5.6.2, 6.5.7.2).
    void type_interface_maps(const InterfaceClause& clause,
        const std::vector<vhdl::Association>& generic_map,
        const std::vector<vhdl::Association>& port_map)
    {
        for (const auto* map : { &generic_map, &port_map }) {
            const bool ports = map == &port_map;
            const auto& formals = ports ? clause.ports : clause.generics;
            std::size_t positional { };
            for (const auto& association : *map) {
                if (ports && association.formal_conversion) {
                    type_port_formal_conversion(association);
                    continue;
                }
                std::optional<DeclarationId> formal_id;
                if (!association.formal) {
                    if (positional < formals.size()) {
                        formal_id = formals[positional];
                    }
                    ++positional;
                } else if (association.formal->analyzed && association.formal->selected
                    && !association.formal_conversion
                    && selected_parts(*association.formal).size() == 1U) {
                    formal_id = *association.formal->selected;
                }
                if (!association.expression) {
                    continue;
                }
                const auto id = *association.expression;
                if (formal_id && association.kind == vhdl::AssociationKind::expression) {
                    if (const auto* const formal = declaration(*formal_id);
                        formal != nullptr && formal->form == vhdl::DeclarationForm::generic_package) {
                        type_package_actual(id);
                        continue;
                    }
                    if (const auto* const formal = declaration(*formal_id);
                        formal != nullptr && formal->form == vhdl::DeclarationForm::generic_type) {
                        select_subtype_actual(id);
                        continue;
                    }
                }
                // 6.5.7.1, 9.1: the actual of a formal generic constant or
                // port is an expression (or a signal name, which denotes an
                // object): a label or design unit name is none.
                if (formal_id && association.kind == vhdl::AssociationKind::expression
                    && report_no_value(id, true)) {
                    continue;
                }
                Type type;
                if (association.kind == vhdl::AssociationKind::expression && formal_id) {
                    if (const auto* formal = declaration(*formal_id);
                        formal != nullptr && formal->subtype
                        && (formal->form == vhdl::DeclarationForm::port
                            || formal->form == vhdl::DeclarationForm::generic_constant)) {
                        // A formal whose type is a member of an interface
                        // package's formal copy (6.5.5, `complex_pkg.complex`)
                        // has, in this instance, the type of the actual
                        // instance this generic map associates (6.5.7.2):
                        // the copy declaring the same template declaration.
                        const auto& mark = formal->subtype->written_type_mark;
                        const auto marked = mark && mark->selected
                            ? std::optional { *mark->selected }
                            : std::nullopt;
                        if (marked && interface_packages_.interface_of(*marked)) {
                            type = instance_formal_type(generic_map, *marked);
                        } else if (const auto actual = marked
                                ? generic_type_in_map(generic_map, formal->scope, *marked)
                                : std::nullopt) {
                            type = *actual;
                        } else {
                            type = types_.of_subtype(*formal->subtype);
                        }
                        // 6.5.7.1: the conversion of an actual associated with
                        // an out or buffer port converts the formal's value to
                        // the actual designator's type: `f(sig)` has the type
                        // of sig, not of the formal.
                        const auto* actual = node(id);
                        if (formal->form == vhdl::DeclarationForm::port
                            && (formal->direction == vhdl::Direction::output
                                || formal->direction == vhdl::Direction::buffer)
                            && actual != nullptr && actual->kind == ExpressionKind::call) {
                            type = { };
                        }
                    }
                }
                if (type && types_.class_of(type) != TypeClass::none) {
                    (void)select(id, type);
                    select_formal_group_choices(id, type);
                } else if (const auto universal = clause.undeclared && !formal_id
                        && association.kind == vhdl::AssociationKind::expression
                        ? context_free_universal(id)
                        : Type { }) {
                    // 9.3.6, 12.5: no formal declaration gives the actual a
                    // type, so a universal expression keeps its universal
                    // type (`-3`: predefined "-" of universal_integer).
                    (void)select(id, universal);
                } else {
                    unmodeled_.insert(id.value());
                }
            }
        }
    }

    /// 6.5.7.1: a formal part `f(s)` of an instance's or block's port map
    /// (Association::formal_conversion, marked by name analysis with the
    /// target's ports) converts the port `s` to the type of its actual
    /// designator. Each element's actual is typed without a context (a
    /// signal name; for an inout port possibly an actual part `g(d)`, whose
    /// type is the port's), and each call `f(s)` by the actual's type when
    /// the actual is a name, else without a context. The group itself has
    /// no value and stays unmodeled.
    void type_port_formal_conversion(const vhdl::Association& association)
    {
        if (!association.expression) {
            return;
        }
        unmodeled_.insert(association.expression->value());
        const auto* const group = node(*association.expression);
        if (group == nullptr
            || group->associations.size() != association.formal_conversion_calls.size()) {
            return;
        }
        const auto elements = group->associations; // copy: typing may add nodes
        for (std::size_t index { }; index < elements.size(); ++index) {
            const auto call_id = association.formal_conversion_calls[index];
            const auto* const actual = node(elements[index].value);
            const bool designator = actual != nullptr
                && actual->kind != ExpressionKind::call;
            const auto local = select(elements[index].value, Type { });
            if (!local) {
                unmodeled_.insert(call_id.value());
                continue;
            }
            (void)select(call_id, designator ? local : Type { });
        }
    }

    /// The universal type of the expression `id` typed without a context
    /// (9.3.6): its one interpretation of type universal_integer or
    /// universal_real (abstract literals and the predefined operators of
    /// the universal types, 9.2); none when it has no such interpretation,
    /// several, or an unmodeled part.
    [[nodiscard]] Type context_free_universal(const ExpressionId id)
    {
        const auto& found = interpret(id);
        if (found.unmodeled) {
            return { };
        }
        Type universal;
        for (const auto& meaning : found.list) {
            if (meaning.pseudo != Pseudo::none
                || (meaning.type.kind != Type::Kind::universal_integer
                    && meaning.type.kind != Type::Kind::universal_real)) {
                continue;
            }
            if (universal && universal != meaning.type) {
                return { };
            }
            universal = meaning.type;
        }
        return universal;
    }

    /// The choices of the parser's group of the subelement associations of
    /// one array formal (`f(i) =>`, `f(a to b) =>`, `f(x'range) =>`; 4.3.2.2,
    /// 6.5.7.1): each is a value or a discrete range of the formal's index
    /// subtype, typed as an array aggregate's choices are (9.3.3.3), so a
    /// range attribute in one stores its predefined attribute (16.2). The
    /// group itself has no type of its own and stays unmodeled.
    void select_formal_group_choices(const ExpressionId id, const Type& type)
    {
        const auto* const group = node(id);
        if (group == nullptr || group->kind != ExpressionKind::aggregate
            || group->marker != Marker::vhdl_formal_subelements
            || types_.class_of(type) != TypeClass::array) {
            return;
        }
        const auto index_type = index_of(type, 0U);
        if (!index_type) {
            return;
        }
        const auto associations = group->associations;
        for (const auto& association : associations) {
            for (const auto choice : association.choices) {
                select_range_or_value(choice, index_type);
            }
        }
    }

    /// The actual of a formal generic package (6.5.7.2): the name of a
    /// package instance, which analysis bound to the instance (a library
    /// unit or a declaration); it is analyzed as it stands.
    void type_package_actual(const ExpressionId id)
    {
        auto* const actual = node(id);
        if (actual != nullptr && actual->kind == ExpressionKind::name
            && actual->referenced_name
            && (actual->referenced_name->selected
                || actual->referenced_name->entity == vhdl::NameEntity::library_unit)) {
            actual->referenced_name->analyzed = true;
            typed_.insert(id.value());
        } else {
            unmodeled_.insert(id.value());
        }
    }

    /// The generic map of a package or subprogram instantiation (4.9, 4.4,
    /// 6.5.7.2; the implicit instance of a call with a generic map, 9.3.4),
    /// typed as an instance's (6.5.6.2, 6.5.7.1): a generic constant's
    /// actual by its formal's subtype -- for a formal of a generic type of
    /// the same clause, the type of the subtype this map associates with
    /// that type (6.5.3); a generic type's actual as a subtype indication
    /// (select_subtype_actual); an interface package's actual (6.5.7.2: the
    /// name of a package instance) is the name analysis bound, analyzed as
    /// it stands. The formals are the template's generic clause in order
    /// (positional associations precede named ones). Generic subprogram
    /// formals stay unmodeled here: the instantiation's binder decides
    /// their actuals (6.5.7.2, Analysis::bind_generic_map).
    void type_package_map(const vhdl::PackageProfile& profile, const ScopeId scope,
        const bool subprogram = false)
    {
        std::vector<DeclarationId> formals;
        std::optional<ScopeId> template_scope;
        if (profile.template_name.selected) {
            if (const auto* const found = declaration(*profile.template_name.selected);
                found != nullptr && found->nested_scope) {
                template_scope = *found->nested_scope;
            }
        } else if (!profile.template_name.overloads.empty()) {
            // An uninstantiated subprogram named by an overloadable name
            // (4.4, 12.3): the one generic subprogram the name denotes.
            // Several leave the formals undecided here (the instantiation
            // chooses its template, Analysis::subprogram_template).
            std::size_t templates { };
            for (const auto id : profile.template_name.overloads) {
                const auto* const found = declaration(id);
                if (found != nullptr && found->nested_scope
                    && (found->form == vhdl::DeclarationForm::generic_function_template
                        || found->form == vhdl::DeclarationForm::generic_procedure_template)) {
                    template_scope = *found->nested_scope;
                    ++templates;
                }
            }
            if (templates != 1U) {
                template_scope.reset();
            }
        } else if (!subprogram) {
            const auto denotation = lookup_.denote_name(
                profile.template_name, scope, regions_.end(profile.template_name.source));
            if (denotation.kind == Denotation::Kind::unit) {
                template_scope = regions_.unit_scope(denotation.unit);
            } else if (denotation.scope) {
                template_scope = *denotation.scope;
            }
        }
        if (template_scope) {
            if (const auto members = design_.vhdl_declarations_in_scope(*template_scope)) {
                for (const auto id : *members) {
                    const auto* const member = declaration(id);
                    if (member != nullptr && member->scope == *template_scope
                        && vhdl::is_generic_formal(member->form)) {
                        formals.push_back(id);
                    }
                }
            }
        }
        std::size_t positional { };
        for (const auto& association : profile.generic_map) {
            std::optional<DeclarationId> formal_id;
            if (!association.formal) {
                if (positional < formals.size()) {
                    formal_id = formals[positional];
                }
                ++positional;
            } else if (association.formal->analyzed && association.formal->selected
                && !association.formal_conversion
                && selected_parts(*association.formal).size() == 1U) {
                formal_id = *association.formal->selected;
            }
            if (!association.expression) {
                continue;
            }
            const auto id = *association.expression;
            const auto* const formal = formal_id ? declaration(*formal_id) : nullptr;
            if (formal == nullptr || association.kind != vhdl::AssociationKind::expression) {
                unmodeled_.insert(id.value());
                continue;
            }
            if (formal->form == vhdl::DeclarationForm::generic_package) {
                type_package_actual(id);
                continue;
            }
            if (formal->form == vhdl::DeclarationForm::generic_type) {
                select_subtype_actual(id);
                continue;
            }
            if (formal->form != vhdl::DeclarationForm::generic_constant || !formal->subtype) {
                unmodeled_.insert(id.value());
                continue;
            }
            const auto& mark = formal->subtype->written_type_mark;
            const auto* const marked = mark && mark->selected ? declaration(*mark->selected) : nullptr;
            // A formal of a generic type of this clause has, in this
            // instance, the actual's type (6.5.3, 6.5.7.2); none when the
            // map does not decide it (no association: an error the binder
            // reports).
            const auto actual = marked != nullptr && template_scope
                ? generic_type_in_map(profile.generic_map, *template_scope, marked->id)
                : std::nullopt;
            const auto type = actual ? *actual
                : marked != nullptr && marked->form == vhdl::DeclarationForm::generic_type
                ? Type { }
                : types_.of_subtype(*formal->subtype);
            if (type && types_.class_of(type) != TypeClass::none) {
                (void)select(id, type);
            } else {
                unmodeled_.insert(id.value());
            }
        }
    }

    /// The interface lists of the entity or component `instance`
    /// instantiates, each in declaration order (the formals positional
    /// associations denote, 6.5.7.1); empty when analysis does not decide
    /// the target (a configuration instance, an unbound name).
    [[nodiscard]] InterfaceClause instance_interface_clause(const vhdl::Instance& instance)
    {
        InterfaceClause clause;
        if (instance.configuration) {
            return clause;
        }
        if (instance.target.selected) {
            const auto* const component = declaration(*instance.target.selected);
            if (component != nullptr && component->form == vhdl::DeclarationForm::component
                && component->component) {
                clause.generics = component->component->generics;
                clause.ports = component->component->ports;
            }
            return clause;
        }
        const auto denotation = lookup_.denote_name(
            instance.target, instance.scope, regions_.end(instance.source));
        if (denotation.kind != Denotation::Kind::unit) {
            // An entity instantiation naming no VHDL design unit (11.7.2):
            // a module of another language bound at elaboration.
            clause.undeclared = denotation.kind == Denotation::Kind::none;
            return clause;
        }
        const auto scope = regions_.unit_scope(denotation.unit);
        return scope ? entity_interface_clause(*scope) : clause;
    }

    /// The formal generics and ports declared in the entity region `scope`,
    /// each in declaration order (6.5.6.1, 6.5.6.3).
    [[nodiscard]] InterfaceClause entity_interface_clause(const ScopeId scope)
    {
        InterfaceClause clause;
        const auto members = design_.vhdl_declarations_in_scope(scope);
        if (!members) {
            return clause;
        }
        for (const auto id : *members) {
            const auto* const member = declaration(id);
            if (member == nullptr || member->scope != scope) {
                continue;
            }
            if (member->form == vhdl::DeclarationForm::port) {
                clause.ports.push_back(id);
            } else if (vhdl::is_generic_formal(member->form)) {
                clause.generics.push_back(id);
            }
        }
        return clause;
    }

    /// The binding indications of the configuration declarations and
    /// configuration specifications of `unit` (7.3.2): the component
    /// configurations, at any depth of block configuration.
    void type_configurations(vhdl::Unit& unit)
    {
        for (auto& item : unit.component_configurations) {
            type_component_configuration(item, unit.scope);
        }
        if (unit.configuration) {
            type_block_configuration(*unit.configuration, unit.scope);
        }
    }

    void type_block_configuration(vhdl::BlockConfiguration& block, const ScopeId scope)
    {
        if (block.generate_index) {
            type_generate_specification(block, scope);
        }
        for (auto& item : block.components) {
            type_component_configuration(item, scope);
        }
        for (auto& nested : block.blocks) {
            type_block_configuration(nested, scope);
        }
    }

    /// The generate specification of the block configuration `block` of the
    /// configuration declaration whose region is `scope` (3.4.2,
    /// `for g(k - 1)`): for a for generate statement, a static expression
    /// or discrete range whose type is that of the generate parameter. The
    /// block specification denotes the generate statement's region (analysis
    /// registered it, Regions::configure_block), whose first declaration is
    /// its parameter (the HIR declares it with the statement's header,
    /// before the body, 11.8). An alternative label (an if or case generate
    /// statement), or a block analysis did not find, stays unmodeled.
    void type_generate_specification(const vhdl::BlockConfiguration& block, const ScopeId scope)
    {
        const auto id = *block.generate_index;
        const auto* const configuration = design_.find_scope(scope);
        const auto* const configured = configuration != nullptr
            ? regions_.configured_block(configuration->unit, regions_.begin(block.source))
            : nullptr;
        const auto members = configured != nullptr
            ? design_.vhdl_declarations_in_scope(configured->block)
            : std::nullopt;
        const auto* const parameter = members && !members->empty()
            ? declaration(members->front())
            : nullptr;
        if (parameter == nullptr || parameter->form != vhdl::DeclarationForm::generate_parameter
            || parameter->scope != configured->block || !parameter->subtype) {
            unmodeled_.insert(id.value());
            return;
        }
        // The type typing decided for the parameter (type_generate), stored
        // on its subtype's mark when another run typed the architecture.
        const auto decided = parameter_types_.find(parameter->id.value());
        const auto type = decided != parameter_types_.end()
            ? decided->second
            : types_.of_subtype(*parameter->subtype);
        if (!type || types_.class_of(type) == TypeClass::none) {
            unmodeled_.insert(id.value());
            return;
        }
        select_range_or_value(id, type);
    }

    void type_component_configuration(vhdl::ComponentConfiguration& item,
        const ScopeId scope)
    {
        const auto* const component = item.component.analyzed && item.component.selected
            ? declaration(*item.component.selected)
            : nullptr;
        if (component != nullptr && component->form == vhdl::DeclarationForm::component
            && component->component && component->nested_scope) {
            type_binding(item.binding, *component, scope);
        }
        if (item.block_configuration) {
            type_block_configuration(*item.block_configuration, scope);
        }
    }

    /// The maps of a binding indication of the component `component`
    /// (7.3.2.2), typed as an instance's (type_instance) in terms of the
    /// component's interface: the actual of a formal is typed by the
    /// formal's subtype, where a formal generic type of the entity denotes
    /// the subtype the binding's generic map associates with it -- the
    /// default generic map (7.3.3) associates each local generic with the
    /// formal of the same simple name -- and a member of an interface
    /// package's formal copy the corresponding member of the component's
    /// interface package associated with it (6.5.3, 6.5.5, 6.5.7.2); a
    /// local named by an actual (12.3 k, l) has its declared subtype, in
    /// terms of the component's interface types. A formal generic type's
    /// actual is a subtype indication, an interface package's the name of
    /// a package. Partial formals, formal conversions and formals the
    /// binding does not decide stay unmodeled. The actual of a formal
    /// generic subprogram is no typed expression here: analysis decides it
    /// on the typed profiles, as an instance's (bind_binding_subprograms;
    /// 6.5.6.2, 6.5.7.2).
    void type_binding(vhdl::BindingIndication& binding, const vhdl::Declaration& component,
        const ScopeId scope)
    {
        if (binding.kind != vhdl::BindingKind::entity || binding.entity.text().empty()
            || (binding.generic_map.empty() && binding.port_map.empty())) {
            return;
        }
        const auto denotation = lookup_.denote_name(
            binding.entity, scope, regions_.end(binding.source));
        const auto entity = denotation.kind == Denotation::Kind::unit
            ? regions_.unit_scope(denotation.unit)
            : std::nullopt;
        if (!entity) {
            return;
        }
        const auto clause = entity_interface_clause(*entity);
        for (auto* map : { &binding.generic_map, &binding.port_map }) {
            const bool ports = map == &binding.port_map;
            const auto& formals = ports ? clause.ports : clause.generics;
            std::size_t positional { };
            for (auto& association : *map) {
                if (association.formal_conversion) {
                    type_formal_conversion(association, binding, component, clause);
                    continue;
                }
                std::optional<DeclarationId> formal_id;
                if (!association.formal) {
                    if (positional < formals.size()) {
                        formal_id = formals[positional];
                    }
                    ++positional;
                } else if (association.formal->analyzed && association.formal->selected
                    && !association.formal_conversion
                    && selected_parts(*association.formal).size() == 1U) {
                    formal_id = *association.formal->selected;
                }
                if (!association.expression) {
                    continue;
                }
                const auto id = *association.expression;
                const auto* const formal = formal_id ? declaration(*formal_id) : nullptr;
                if (formal == nullptr || association.kind != vhdl::AssociationKind::expression) {
                    unmodeled_.insert(id.value());
                    continue;
                }
                if (formal->form == vhdl::DeclarationForm::generic_package) {
                    type_package_actual(id);
                    continue;
                }
                if (formal->form == vhdl::DeclarationForm::generic_type) {
                    select_subtype_actual(id);
                    continue;
                }
                Type type;
                if (formal->subtype
                    && (formal->form == vhdl::DeclarationForm::port
                        || formal->form == vhdl::DeclarationForm::generic_constant)) {
                    type = binding_formal_type(binding, component, clause, *formal);
                    // 6.5.7.1: the conversion of an actual associated with
                    // an out or buffer port converts the formal's value to
                    // the actual designator's type.
                    const auto* actual = node(id);
                    if (formal->form == vhdl::DeclarationForm::port
                        && (formal->direction == vhdl::Direction::output
                            || formal->direction == vhdl::Direction::buffer)
                        && actual != nullptr && actual->kind == ExpressionKind::call) {
                        type = { };
                    }
                }
                // An interface type of the component (6.5.3) is a type here:
                // the local it names has that type.
                if (!unknown_type(type)) {
                    (void)select(id, type);
                } else {
                    unmodeled_.insert(id.value());
                }
            }
        }
    }

    /// 6.5.7.1: a formal part `f(s)` (Association::formal_conversion, marked
    /// by name analysis) converts the port `s` to the type of the local it
    /// is associated with: each call `f(s)` of the group is typed by that
    /// local's type, and `f` is the function every call selects
    /// (Association::conversion; a type conversion or calls that do not
    /// agree leave it open). A port whose type the binding maps (an
    /// interface type of the entity) leaves its call unmodeled, as does a
    /// call whose port name analysis did not bind.
    void type_formal_conversion(vhdl::Association& association,
        const vhdl::BindingIndication& binding, const vhdl::Declaration& component,
        const InterfaceClause& clause)
    {
        association.conversion.reset();
        if (!association.expression) {
            return;
        }
        // The group is no value: its elements are typed one by one.
        unmodeled_.insert(association.expression->value());
        const auto* const group = node(*association.expression);
        if (group == nullptr
            || group->associations.size() != association.formal_conversion_calls.size()) {
            return;
        }
        const auto elements = group->associations; // copy: typing may add nodes
        std::optional<DeclarationId> function;
        bool agreed = true;
        for (std::size_t index { }; index < elements.size(); ++index) {
            const auto call_id = association.formal_conversion_calls[index];
            const auto local = select(elements[index].value, Type { });
            const auto* const call = node(call_id);
            const auto* const operand = call != nullptr && !call->operands.empty()
                ? node(call->operands.front())
                : nullptr;
            const auto* const port = operand != nullptr && operand->referenced_name
                    && operand->referenced_name->analyzed && operand->referenced_name->selected
                ? declaration(*operand->referenced_name->selected)
                : nullptr;
            if (!local || port == nullptr || port->form != vhdl::DeclarationForm::port
                || !port->subtype
                || binding_formal_type(binding, component, clause, *port)
                    != types_.of_subtype(*port->subtype)) {
                unmodeled_.insert(call_id.value());
                agreed = false;
                continue;
            }
            (void)select(call_id, local);
            const auto* const typed = node(call_id);
            const auto chosen = typed != nullptr ? typed->resolved_declaration
                                                 : std::optional<DeclarationId> { };
            if (!chosen || (function && *function != *chosen)) {
                agreed = false;
                continue;
            }
            function = chosen;
        }
        if (agreed && function && association.formal) {
            auto name = *association.formal;
            name.selected = function;
            name.overloads.clear();
            name.analyzed = true;
            association.conversion = std::move(name);
        }
    }

    /// The type, in `binding`, of the entity formal `formal` (binding_type):
    /// in terms of the interface of `component`; none when the binding does
    /// not decide it at analysis.
    [[nodiscard]] Type binding_formal_type(const vhdl::BindingIndication& binding,
        const vhdl::Declaration& component, const InterfaceClause& clause,
        const vhdl::Declaration& formal)
    {
        const auto& mark = formal.subtype->written_type_mark;
        const auto marked = mark && mark->selected
            ? std::optional { *mark->selected }
            : std::nullopt;
        // 7.3.3: without a generic map aspect, each formal generic is
        // associated with the local generic of the same simple name.
        const auto local_named = [&](const vhdl::Declaration& generic) -> const vhdl::Declaration* {
            const auto* const region = regions_.find(*component.nested_scope);
            if (region == nullptr) {
                return nullptr;
            }
            // The generic's designator as the regions key it (15.4).
            const auto designator = support::vhdl_symbol(
                !generic.spelling.empty() && support::is_extended_vhdl_identifier(generic.spelling)
                    ? std::string_view { generic.spelling }
                    : std::string_view { generic.name });
            const auto declared = region->declared.find(designator.index());
            if (declared == region->declared.end()) {
                return nullptr;
            }
            for (const auto id : declared->second) {
                const auto* const local = declaration(id);
                if (local != nullptr && local->scope == *component.nested_scope
                    && vhdl::is_generic_formal(local->form)) {
                    return local;
                }
            }
            return nullptr;
        };
        if (marked) {
            if (const auto interface = interface_packages_.interface_of(*marked)) {
                // The component's interface package associated with the
                // entity's (6.5.7.2): its formal copy holds the counterpart.
                VhdlInterfaceActuals actuals;
                if (binding.generic_map.empty()) {
                    const auto* const generic = declaration(*interface);
                    const auto* const local = generic != nullptr ? local_named(*generic) : nullptr;
                    if (local != nullptr && local->form == vhdl::DeclarationForm::generic_package) {
                        actuals.emplace(interface->value(),
                            VhdlPackageInstanceActual { local->id, std::nullopt });
                    }
                } else {
                    const auto nested = *component.nested_scope;
                    actuals = interface_packages_.instance_actuals(binding.generic_map,
                        clause.generics,
                        [&](const DeclarationId id) -> std::optional<VhdlPackageInstanceActual> {
                            const auto* const local = declaration(id);
                            if (local != nullptr && local->scope == nested
                                && local->form == vhdl::DeclarationForm::generic_package) {
                                return VhdlPackageInstanceActual { id, std::nullopt };
                            }
                            return std::nullopt;
                        });
                }
                const auto mapped = interface_packages_.counterpart(
                    *marked, VhdlInterfacePackageMap::actual_of(actuals));
                const auto* const copy = mapped ? declaration(*mapped) : nullptr;
                if (copy == nullptr) {
                    return { };
                }
                if (copy->form == vhdl::DeclarationForm::subtype && copy->subtype) {
                    return types_.of_subtype(*copy->subtype);
                }
                return types_.of_type_declaration(*copy);
            }
            const auto* const generic = declaration(*marked);
            if (generic != nullptr && generic->form == vhdl::DeclarationForm::generic_type
                && generic->scope == formal.scope) {
                if (!binding.generic_map.empty()) {
                    return generic_type_in_map(binding.generic_map, formal.scope, *marked)
                        .value_or(Type { });
                }
                const auto* const local = local_named(*generic);
                return local != nullptr && local->form == vhdl::DeclarationForm::generic_type
                    ? types_.of_type_declaration(*local)
                    : Type { };
            }
        }
        return types_.of_subtype(*formal.subtype);
    }

    /// The type, in an instance with generic map `map` (of an entity,
    /// component, package or subprogram), of a formal whose subtype is
    /// marked with `mark` when `mark` is a generic type of the instantiated
    /// unit (declared in `formal_scope`, the region of its generic clause):
    /// the base type of the actual subtype the generic map associates with
    /// it (6.5.3, 6.5.7.2; named, or positional in the order of the generic
    /// clause, 6.5.7.1); none when the map leaves it undecided at analysis.
    /// nullopt when `mark` is no generic type of that clause.
    [[nodiscard]] std::optional<Type> generic_type_in_map(
        const std::span<const vhdl::Association> map, const ScopeId formal_scope,
        const DeclarationId mark)
    {
        const auto* const generic = declaration(mark);
        if (generic == nullptr || generic->form != vhdl::DeclarationForm::generic_type
            || generic->scope != formal_scope) {
            return std::nullopt;
        }
        std::optional<std::size_t> position;
        if (const auto members = design_.vhdl_declarations_in_scope(formal_scope)) {
            std::size_t index { };
            for (const auto id : *members) {
                if (id == mark) {
                    position = index;
                    break;
                }
                const auto* const member = declaration(id);
                if (member != nullptr && vhdl::is_generic_formal(member->form)) {
                    ++index;
                }
            }
        }
        const vhdl::Association* bound = nullptr;
        std::size_t positional { };
        for (const auto& association : map) {
            if (association.formal) {
                if (association.formal->selected && *association.formal->selected == mark) {
                    bound = &association;
                    break;
                }
                continue;
            }
            if (position && positional == *position) {
                bound = &association;
                break;
            }
            ++positional;
        }
        return bound == nullptr ? Type { } : generic_type_actual(*bound);
    }

    /// The base type of the subtype a generic map associates with a formal
    /// generic type (6.5.7.2): its subtype indication, or the type mark
    /// (with an index constraint, `T(7 downto 0)`) the parser kept as an
    /// expression, or any other subtype indication written as an expression
    /// (`x'SUBTYPE`, subtype_actual); none for any other actual.
    [[nodiscard]] Type generic_type_actual(const vhdl::Association& association)
    {
        if (association.type) {
            return types_.of_subtype(*association.type);
        }
        if (association.kind != vhdl::AssociationKind::expression || !association.expression) {
            return { };
        }
        const auto* expression = node(*association.expression);
        if (expression != nullptr && expression->kind == ExpressionKind::slice
            && !expression->operands.empty()) {
            expression = node(expression->operands.front());
        }
        if (expression == nullptr || !expression->referenced_name
            || (expression->kind != ExpressionKind::name && expression->kind != ExpressionKind::call
                && expression->kind != ExpressionKind::index)) {
            return subtype_actual(*association.expression);
        }
        const auto& mark = *expression->referenced_name;
        if (mark.selected) {
            const auto* const declared = declaration(*mark.selected);
            return declared != nullptr
                    && (declared->form == vhdl::DeclarationForm::type
                        || declared->form == vhdl::DeclarationForm::subtype
                        || declared->form == vhdl::DeclarationForm::generic_type)
                ? types_.of_type_declaration(*declared)
                : subtype_actual(*association.expression);
        }
        return mark.standard != support::StandardDeclaration::none
            ? types_.of_standard(mark.standard)
            : subtype_actual(*association.expression);
    }

    /// The declaration of the interface type (6.5.3) the simple name `e`
    /// denotes (a formal generic type, or an anonymous part of one, of an
    /// enclosing generic clause); nullptr for any other expression.
    [[nodiscard]] const vhdl::Declaration* interface_mark(const Expression& e) const
    {
        if (e.kind != ExpressionKind::name || !e.operands.empty() || !e.referenced_name
            || !e.referenced_name->selected) {
            return nullptr;
        }
        const auto* const found = declaration(*e.referenced_name->selected);
        return found != nullptr && vhdl::is_interface_type(found->form) && found->declared_type
            ? found
            : nullptr;
    }

    /// The base type of the subtype indication `id` writes as the actual of
    /// a formal generic type (6.5.7.2: the parser cannot tell a type actual
    /// from a value): a type mark (6.3), one with an index constraint
    /// (`T(7 downto 0)`, 5.3.2.2), an attribute name denoting a subtype
    /// (`x'SUBTYPE`, `T'BASE`, `A'ELEMENT`, 16.2), or an interface type of
    /// an enclosing generic clause (6.5.3). Typed without context: every
    /// interpretation must denote one subtype (12.5); none otherwise (an
    /// actual that is no subtype indication is the binder's error).
    [[nodiscard]] Type subtype_actual(const ExpressionId id)
    {
        const auto* const e = node(id);
        if (e == nullptr) {
            return { };
        }
        if (const auto* const mark = interface_mark(*e)) {
            return types_.of_type_declaration(*mark);
        }
        const auto& found = interpret(id);
        if (found.unmodeled) {
            return { };
        }
        Type type;
        for (const auto& meaning : found.list) {
            if (!meaning.type_mark || !meaning.type || (type && meaning.type != type)) {
                return { };
            }
            type = meaning.type;
        }
        return type;
    }

    /// Types the actual `id` of a formal generic type (6.5.7.2) as the
    /// subtype indication it denotes (subtype_actual); unmodeled when it
    /// denotes none.
    void select_subtype_actual(const ExpressionId id)
    {
        const auto type = subtype_actual(id);
        auto* const e = node(id);
        if (e == nullptr || !type) {
            unmodeled_.insert(id.value());
            return;
        }
        if (const auto* const mark = interface_mark(*e)) {
            // 6.5.3: the name of a formal generic type denotes that
            // interface type; no other meaning to select (it is no
            // overloadable name, 12.3).
            Meaning meaning;
            meaning.type = type;
            meaning.kind = Interpretation::type_mark;
            meaning.type_mark = true;
            meaning.declaration = mark->id;
            store(*e, meaning, type);
            return;
        }
        (void)select(id, type, false, true);
    }

    /// The type, under `generic_map`, of the formal copy member `member` of
    /// an interface package of the instantiated entity or component, or of
    /// the block whose header the map is (6.5.5, 6.5.7.2, 11.2); none when
    /// this generic map does not decide the actual at analysis (positional
    /// or forwarded interface actuals: elaboration checks them).
    [[nodiscard]] Type instance_formal_type(const std::vector<vhdl::Association>& generic_map,
        const DeclarationId member)
    {
        // The shared environment builder (D2); positional associations
        // and forwarded interface actuals are left to elaboration.
        const auto actuals = interface_packages_.instance_actuals(generic_map, { }, { });
        const auto actual_of = VhdlInterfacePackageMap::actual_of(actuals);
        const auto mapped = interface_packages_.counterpart(member, actual_of);
        const auto* const copy = mapped ? declaration(*mapped) : nullptr;
        if (copy == nullptr) {
            return { };
        }
        if (copy->form == vhdl::DeclarationForm::subtype && copy->subtype) {
            return types_.of_subtype(*copy->subtype);
        }
        return types_.of_type_declaration(*copy);
    }

    void type_generate(const vhdl::GenerateRegion& region)
    {
        switch (region.kind) {
        case vhdl::GenerateKind::conditional:
            if (region.condition) {
                condition(*region.condition);
            }
            break;
        case vhdl::GenerateKind::iterative:
            if (region.initial && region.condition) {
                // The parser gives the range as `initial` and the right
                // operand of the synthesized compare `condition`.
                const auto* compare = node(*region.condition);
                if (compare != nullptr && compare->operands.size() == 2U) {
                    const auto type = select_bounds(*region.initial, compare->operands[1]);
                    if (type && region.parameter) {
                        if (const auto* parameter = declaration(*region.parameter)) {
                            parameter_types_[region.parameter->value()] = type;
                            store_parameter_type(*parameter, type);
                        }
                    }
                    // The parser's iteration scheme: the compare of the
                    // parameter with the right bound, an ordering operator
                    // of every discrete type (9.2.3), and over an integer
                    // range the step, of the parameter's type (11.8). Over
                    // an enumeration range the step `+ 1` denotes no
                    // operation (no "+" of the type): it stays unmodeled.
                    const auto parameter_class = type ? types_.class_of(type) : TypeClass::none;
                    const bool integer = parameter_class == TypeClass::integer
                        || parameter_class == TypeClass::universal_integer;
                    if (region.parameter
                        && (integer || parameter_class == TypeClass::enumeration)) {
                        condition(*region.condition);
                    } else {
                        unmodeled_.insert(region.condition->value());
                    }
                    if (region.iteration) {
                        if (region.parameter && integer) {
                            (void)select(*region.iteration, type);
                        } else {
                            unmodeled_.insert(region.iteration->value());
                        }
                    }
                }
            }
            break;
        case vhdl::GenerateKind::selection:
            // The choices of a case-generate have the type of its selector
            // (11.8, 10.9): the selector decides alone, each choice (a value
            // or the bounds of a range) is typed against it.
            if (region.condition) {
                // 11.8: the selector is an expression (9.1).
                const auto selector = report_no_value(*region.condition, false)
                    ? Type { }
                    : select(*region.condition, { });
                for (const auto& alternative : region.alternatives) {
                    for (const auto& choice : alternative.choices) {
                        if (!selector) {
                            unmodeled_.insert(choice.left.value());
                            if (choice.right) {
                                unmodeled_.insert(choice.right->value());
                            }
                        } else if (choice.right) {
                            (void)select(choice.left, selector);
                            (void)select(*choice.right, selector);
                        } else {
                            select_range_or_value(choice.left, selector);
                        }
                    }
                }
            }
            break;
        case vhdl::GenerateKind::block: {
            // The guard condition of a guarded block (11.2): a condition
            // (9.2.9), the value of the block's implicit GUARD signal.
            if (region.condition) {
                condition(*region.condition);
            }
            // A block header (11.2): its formal generics and ports are the
            // region's interface declarations, each in declaration order
            // (6.5.6.2, 6.5.6.3); the actuals of its generic and port maps
            // are typed by them as an instance's are.
            InterfaceClause clause;
            for (const auto id : region.declarations) {
                const auto* const member = declaration(id);
                if (member == nullptr || member->scope != region.scope) {
                    continue;
                }
                if (member->form == vhdl::DeclarationForm::port) {
                    clause.ports.push_back(id);
                } else if (vhdl::is_generic_formal(member->form)) {
                    clause.generics.push_back(id);
                }
            }
            type_interface_maps(clause, region.generic_map, region.port_map);
            break;
        }
        }
        for (const auto& nested : region.nested) {
            type_generate(nested);
        }
    }

    // ---- census -------------------------------------------------------------

    /// Whether `e` is an operator node (9.2): unary or binary, not a range,
    /// not synthesized.
    [[nodiscard]] static bool operator_node(const Expression& e)
    {
        return (e.kind == ExpressionKind::unary || e.kind == ExpressionKind::binary)
            && e.marker == Marker::none && !range_node(e);
    }

    /// Records why typing leaves operator node `e` undecided, for the
    /// census (vhdl-operator-undecided); the first reason noted stays.
    void note_undecided(const Expression& e, const char* reason)
    {
        if (support::trace_enabled(support::TraceChannel::vhdl_operator_undecided)
            && operator_node(e)) {
            undecided_reasons_.try_emplace(e.id.value(), reason);
        }
    }

    /// The census of trace channel vhdl-operator-undecided (gate BD2 E7.0):
    /// one record per operator node of the units this run typed that has
    /// neither a predefined operation nor a declared function
    /// (vhdl::applied_operator reads it as undecided), with the operator,
    /// its arity and the reason. It reads results only.
    void operator_census()
    {
        if (!support::trace_enabled(support::TraceChannel::vhdl_operator_undecided)) {
            return;
        }
        // 4.4: a run that met calls of subprogram instances not yet copied
        // is followed by the run over the same units against the copies
        // (Analysis: instantiate_subprograms, then typing again); that run
        // reports the operators it leaves undecided.
        if (instances_pending_) {
            trace_typing(support::TraceChannel::vhdl_operator_undecided, SourceSpanId { },
                "provisional run (subprogram instances are copied and the units typed "
                "again, IEEE 1076-2019 4.4): its operators are counted by that run");
            return;
        }
        static constexpr std::array<std::string_view, 19> interpretations {
            "none", "object", "function_call", "enumeration_literal", "operation",
            "conversion", "qualified", "index", "slice", "member", "dereference",
            "attribute", "literal", "aggregate", "allocator", "null_value",
            "physical_literal", "type_mark", "psl_builtin",
        };
        static_assert(interpretations.size()
            == static_cast<std::size_t>(Interpretation::last) + 1U);
        for (const auto position : owned_positions(&CompiledVhdlUnitItems::expressions)) {
            const auto& e = design_.vhdl_hir.expressions()[position];
            if (!operator_node(e) || !owned(e.scope)
                || vhdl::applied_operator(e).application
                    != vhdl::OperatorApplication::undecided) {
                continue;
            }
            std::string reason;
            if (e.operator_symbol == support::VhdlOperator::none) {
                // A node a pass synthesized without the operator it applies
                // (gate BD2 E7.0: every operator node carries one).
                reason = "no operator symbol (synthesized without one)";
            } else if (const auto noted = undecided_reasons_.find(e.id.value());
                noted != undecided_reasons_.end()) {
                reason = noted->second;
            } else if (typed_.contains(e.id.value())) {
                reason = "typed as "
                    + std::string { interpretations[static_cast<std::size_t>(e.interpretation)] }
                    + (e.resolved_standard != support::StandardDeclaration::none
                              ? std::string { " (a STANDARD row)" }
                              : std::string { })
                    + " with neither an operation nor a declaration";
            } else if (unmodeled_.contains(e.id.value())) {
                reason = "left untyped (unmodeled) by its context";
            } else {
                reason = "no typed context reached it";
            }
            trace_typing(support::TraceChannel::vhdl_operator_undecided, e.source,
                "'" + std::string { support::vhdl_operator_text(e.operator_symbol) } + "' ("
                    + (e.kind == ExpressionKind::unary ? "unary" : "binary")
                    + ") undecided: " + reason);
        }
    }

    /// Development census (gate BD D4/D4b): with FSIM_D4_TYPING_CENSUS set
    /// to a file, every analyzed unit appends one line per expression the
    /// pass did not type (`unmodeled|unreached<TAB>kind<TAB>marker<TAB>text`)
    /// and a `summary<TAB>typed<TAB>unmodeled<TAB>unreached<TAB>open` line.
    /// It reads results only; analysis is the same with or without it.
    void census()
    {
        const char* path = std::getenv("FSIM_D4_TYPING_CENSUS");
        if (path == nullptr) {
            return;
        }
        auto out = support::native_fs::open_ofstream(std::filesystem::path { path },
            std::ios::app);
        if (!out) {
            return;
        }
        std::size_t typed { };
        std::size_t unmodeled { };
        std::size_t unreached { };
        for (const auto position : owned_positions(&CompiledVhdlUnitItems::expressions)) {
            const auto& e = design_.vhdl_hir.expressions()[position];
            if (typed_.contains(e.id.value())) {
                ++typed;
                continue;
            }
            const bool counted = unmodeled_.contains(e.id.value());
            ++(counted ? unmodeled : unreached);
            out << (counted ? "unmodeled\t" : "unreached\t") << static_cast<unsigned>(e.kind)
                << '\t' << static_cast<unsigned>(e.marker) << '\t' << e.text << '\n';
        }
        out << "summary\t" << typed << '\t' << unmodeled << '\t' << unreached << '\t'
            << open_operands_ << '\n';
    }

    CompiledDesign& design_;
    const Regions& regions_;
    const Lookup& lookup_;
    diagnostic::Engine& diagnostics_;
    Types types_;
    // Names through interface packages (6.5.5; instance_formal_type).
    VhdlInterfacePackageMap interface_packages_ { design_ };
    Operations operations_;
    std::unordered_set<std::uint32_t> units_;
    /// The attribute specifications of each declarative region by the
    /// simple name (symbol index) of the attribute they specify, in
    /// declaration order (7.2, 12.3 i).
    std::map<std::pair<std::uint32_t, std::uint64_t>, std::vector<DeclarationId>>
        specifications_;
    /// The region a run is limited to (type_vhdl_region), none for units.
    std::optional<ScopeId> within_;
    std::unordered_map<std::uint32_t, std::size_t> expression_index_;
    std::unordered_map<std::uint32_t, DeclarationId> callables_;
    // overloads()'s memo: a simple name's profile set by its key words
    // (designator, scope, and what the resolution holds), found by a view
    // of the key built in overload_key_. Entries never move (node-based),
    // so an OverloadSet refers to its entry while others are added.
    struct OverloadKeyHash {
        using is_transparent = void;
        std::size_t operator()(const std::span<const std::uint32_t> words) const noexcept
        {
            std::uint64_t hash = 0xcbf29ce484222325ULL;
            for (const auto word : words) {
                hash = (hash ^ word) * 0x100000001b3ULL;
            }
            return static_cast<std::size_t>(hash ^ (hash >> 29U));
        }
        std::size_t operator()(const std::vector<std::uint32_t>& words) const noexcept
        {
            return (*this)(std::span<const std::uint32_t> { words });
        }
    };
    struct OverloadKeyEqual {
        using is_transparent = void;
        bool operator()(const std::span<const std::uint32_t> left,
            const std::span<const std::uint32_t> right) const noexcept
        {
            return std::ranges::equal(left, right);
        }
    };
    std::unordered_map<std::vector<std::uint32_t>, std::vector<Profile>,
        OverloadKeyHash, OverloadKeyEqual>
        overload_sets_;
    std::vector<std::uint32_t> overload_key_;
    static constexpr std::size_t kOverloadMemoProfiles = 65'536U;
    std::size_t overload_memo_profiles_ { };
    /// The scope each node of a user attribute's copied value is typed in
    /// (7.2; note_copied_value), by expression id.
    const WrittenScope* written_scope_ { };
    std::unordered_map<std::uint32_t, ScopeId> copied_scopes_;
    std::unordered_map<std::uint32_t, TypeId> physical_units_;
    std::unordered_map<std::uint32_t, Type> parameter_types_;
    std::unordered_map<std::uint32_t, std::vector<DeclarationId>> scope_declarations_;
    std::unordered_map<std::uint32_t, Interpretations> interpretations_;
    std::unordered_set<std::uint32_t> typed_;
    std::unordered_set<std::uint32_t> unmodeled_;
    /// The bounds `X'LEFT` / `X'RIGHT` the front end made of a discrete
    /// range written as one name X (direction_from_bounds), by expression
    /// id: X may be an object of a range record type, a range expression
    /// (IEEE 1076-2019 5.2.1), whose bounds are its LEFT and RIGHT elements.
    std::unordered_set<std::uint32_t> range_name_bounds_;
    std::unordered_set<std::uint32_t> reported_;
    /// The reason each operator node is left undecided, by expression id
    /// (note_undecided; filled only when vhdl-operator-undecided is on).
    std::unordered_map<std::uint32_t, const char*> undecided_reasons_;
    /// The attribute specifications with `others` or `all` seen (7.2), by
    /// declarative region, attribute and entity class.
    std::set<std::tuple<std::uint32_t, std::uint64_t, std::uint8_t>> closed_specifications_;
    std::size_t open_operands_ { };
    unsigned quiet_ { };
    std::size_t quiet_errors_ { };
    bool failed_ { };
    /// Whether this run met a call of a subprogram instance the analysis
    /// copies after it (apply; 4.4): the units are typed again against the
    /// copy, so this run's census is provisional (operator_census).
    bool instances_pending_ { };
};

} // namespace

bool type_vhdl_expressions(CompiledDesign& design, const Regions& regions, const Lookup& lookup,
    const std::span<const UnitId> units, diagnostic::Engine& diagnostics,
    const WrittenScope* const written)
{
    // Every edition mixes (owner 11-23): the units of each edition are typed
    // with that edition's view of the compiler-served types (Types), the
    // oldest first -- a unit depends only on units of its edition or older
    // (FSIM-FE-VHORDER-011). Four-digit years order as text.
    std::map<std::string, std::vector<UnitId>> by_edition;
    for (const auto unit : units) {
        const auto view = design.find_unit(unit);
        by_edition[view && view->vhdl != nullptr ? view->vhdl->standard : std::string { }]
            .push_back(unit);
    }
    bool typed = true;
    for (auto& [edition, group] : by_edition) {
        Typing typing { design, regions, lookup, diagnostics, edition, written };
        typed = typing.run(group) && typed;
    }
    return typed;
}

bool type_vhdl_region(CompiledDesign& design, const Regions& regions, const Lookup& lookup,
    const UnitId unit, const ScopeId region, diagnostic::Engine& diagnostics)
{
    const auto view = design.find_unit(unit);
    Typing typing { design, regions, lookup, diagnostics,
        view && view->vhdl != nullptr ? view->vhdl->standard : std::string { } };
    typing.limit_to(region);
    const UnitId one[] { unit };
    return typing.run(one);
}

} // namespace fsim::semantic::vhdl_names
