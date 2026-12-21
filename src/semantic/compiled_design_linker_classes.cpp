// SPDX-License-Identifier: Apache-2.0
#include "compiled_design_linker_classes.hpp"
#include "fsim/support/stack_growth.hpp"

#include <ranges>
#include <set>
#include <unordered_map>

namespace fsim::semantic {
namespace {

// HIR records by id, built once per pass.
// Ids in a linked design need not be dense, and a missed dense slot made
// every lookup a scan over all records.
class ReferenceLookup {
public:
    explicit ReferenceLookup(const sv::Hir& hir)
    {
        index(hir.statements(), statements_);
        index(hir.declarations(), declarations_);
        index(hir.expressions(), expressions_);
        // Class identities as identifiers, and the class owning each
        // method (gate BE R5: identities are never split).
        for (const auto& declaration : hir.classes()) {
            auto path = sv::class_identity_path(declaration);
            class_paths_.try_emplace(
                sv::class_declaration_identity(declaration), path);
            class_paths_.try_emplace(
                declaration.canonical_identity, std::move(path));
            for (const auto& method : declaration.methods) {
                method_owners_.try_emplace(
                    method.canonical_identity, method.owner_identity);
            }
        }
    }

    // A class identity's identifiers; the identity as one opaque
    // identifier for a class this design does not hold.
    [[nodiscard]] support::ScopedName class_path(
        const std::string_view identity) const
    {
        const auto found = class_paths_.find(identity);
        return found != class_paths_.end() ? found->second
                                           : support::scoped_name(std::string { identity });
    }

    // The identity of the class declaring the method `identity`.
    [[nodiscard]] std::string_view method_owner(
        const std::string_view identity) const
    {
        const auto found = method_owners_.find(identity);
        return found == method_owners_.end() ? std::string_view { }
                                             : std::string_view { found->second };
    }

    [[nodiscard]] const sv::Statement* statement(const StatementId id) const
    {
        return lookup(statements_, id);
    }
    [[nodiscard]] const sv::Declaration* declaration(
        const DeclarationId id) const
    {
        return lookup(declarations_, id);
    }
    [[nodiscard]] const sv::Expression* expression(
        const ExpressionId id) const
    {
        return lookup(expressions_, id);
    }

private:
    template <typename Records, typename Record>
    static void index(const Records& records,
        std::unordered_map<std::uint32_t, const Record*>& result)
    {
        result.reserve(records.size());
        for (const auto& record : records) {
            if (record.id.valid())
                result.try_emplace(record.id.value(), &record);
        }
    }
    template <typename Record, typename IdType>
    static const Record* lookup(
        const std::unordered_map<std::uint32_t, const Record*>& records,
        const IdType id)
    {
        if (!id.valid())
            return nullptr;
        const auto found = records.find(id.value());
        return found == records.end() ? nullptr : found->second;
    }

    std::unordered_map<std::uint32_t, const sv::Statement*> statements_;
    std::unordered_map<std::uint32_t, const sv::Declaration*> declarations_;
    std::unordered_map<std::uint32_t, const sv::Expression*> expressions_;
    std::map<std::string, support::ScopedName, std::less<>> class_paths_;
    std::map<std::string, std::string, std::less<>> method_owners_;
};

// A reference to the class `identity`: its library and own name from the
// identity's identifiers (gate BE R5).
void append_reference(const ReferenceLookup& lookup,
    std::vector<CompiledReference>& references,
    const UnitId owner, const std::string_view identity,
    const SourceSpanId source)
{
    if (identity.empty())
        return;
    const auto path = lookup.class_path(identity);
    references.push_back({ CompiledReferenceKind::class_declaration,
        owner, path.scoped() ? path.first() : std::string { "work" },
        path.last(), std::string { identity }, source, std::nullopt });
}

void append_type_reference(const ReferenceLookup& lookup,
    std::vector<CompiledReference>& references,
    const UnitId owner, const sv::TypeReference& type,
    const SourceSpanId fallback_source)
{
    append_reference(lookup, references, owner, type.class_identity,
        type.target.source.valid() ? type.target.source : fallback_source);
    // A class-scoped type (`A::q_t`, IEEE 1800-2017 8.23) is declared in
    // its class, so the design links that class even when nothing else
    // names it: the class analysis stored as the qualifier (gate BD2 K3).
    // A link before analysis records no class for it; the link after
    // analysis records the one stored.
    if (type.class_identity.empty() && !type.target.resolved()
        && !type.class_scope.empty()) {
        append_reference(lookup, references, owner, type.qualifier.class_identity,
            type.target.source.valid() ? type.target.source
                                       : fallback_source);
    }
    // A virtual interface names an interface that need not be instantiated
    // (IEEE 1800-2017 25.9); the design links its definition.
    if (type.virtual_interface && !type.interface_type.empty()) {
        // An interface's name is one identifier (IEEE 1800-2023 25.9),
        // of the referencing unit's library.
        references.push_back({ CompiledReferenceKind::module, owner,
            std::string { "work" }, type.interface_type, { },
            type.target.source.valid() ? type.target.source
                                       : fallback_source,
            std::nullopt });
    }
    for (const auto& actual : type.interface_parameter_actuals) {
        if (actual.type) {
            append_type_reference(
                lookup, references, owner, *actual.type, actual.source);
            continue;
        }
        // A class named as a type actual (`C#(Item)`): the class analysis
        // recorded for the name (Name::selected_class, IEEE 1800-2023 8.25).
        const auto* found = actual.expression
            ? lookup.expression(*actual.expression)
            : nullptr;
        if (found != nullptr && found->referenced_name
            && !found->referenced_name->selected_class.empty()) {
            append_reference(lookup, references, owner,
                found->referenced_name->selected_class, actual.source);
            continue;
        }
        // Only analysis decides which class a name denotes (gate BD2 K3):
        // a link before analysis records no class for it; the link after
        // analysis records the one stored above.
    }
    for (const auto& element : type.container_element_types) {
        append_type_reference(lookup,
            references, owner, element, fallback_source);
    }
    for (const auto& class_owner : type.class_owner) {
        append_type_reference(lookup,
            references, owner, class_owner, fallback_source);
    }
}

void append_declaration_references(const ReferenceLookup& lookup,
    std::vector<CompiledReference>& references, UnitId owner,
    DeclarationId declaration_id,
    std::set<DeclarationId>& visited_declarations,
    std::set<StatementId>& visited_statements);

void append_statement_references(const ReferenceLookup& lookup,
    std::vector<CompiledReference>& references, const UnitId owner,
    const StatementId statement_id,
    std::set<DeclarationId>& visited_declarations,
    std::set<StatementId>& visited_statements)
{
    if (!fsim::support::stack_growth_detail::has_room()) {
        return fsim::support::with_stack(
            [&] { return append_statement_references(lookup, references, owner, statement_id, visited_declarations, visited_statements); });
    }
    if (!visited_statements.insert(statement_id).second)
        return;
    const auto* statement = lookup.statement(statement_id);
    if (statement == nullptr)
        return;
    for (const auto declaration : statement->declarations) {
        append_declaration_references(lookup, references, owner,
            declaration, visited_declarations, visited_statements);
    }
    const auto append_statements = [&](const auto& statements) {
        for (const auto child : statements) {
            append_statement_references(lookup, references, owner,
                child, visited_declarations, visited_statements);
        }
    };
    append_statements(statement->statements);
    append_statements(statement->else_statements);
    append_statements(statement->loop_updates);
    append_statements(statement->loop_initializations);
    for (const auto& alternative : statement->case_alternatives)
        append_statements(alternative.statements);
}

void append_declaration_references(const ReferenceLookup& lookup,
    std::vector<CompiledReference>& references, const UnitId owner,
    const DeclarationId declaration_id,
    std::set<DeclarationId>& visited_declarations,
    std::set<StatementId>& visited_statements)
{
    if (!fsim::support::stack_growth_detail::has_room()) {
        return fsim::support::with_stack(
            [&] { return append_declaration_references(lookup, references, owner, declaration_id, visited_declarations, visited_statements); });
    }
    if (!visited_declarations.insert(declaration_id).second)
        return;
    const auto* declaration = lookup.declaration(declaration_id);
    if (declaration == nullptr)
        return;
    if (declaration->type) {
        append_type_reference(lookup, references, owner,
            *declaration->type, declaration->source);
    }
    if (declaration->default_type) {
        append_type_reference(lookup, references, owner,
            *declaration->default_type, declaration->source);
    }
    if (declaration->callable) {
        append_type_reference(lookup, references, owner,
            declaration->callable->return_type, declaration->source);
        for (const auto formal : declaration->callable->formals) {
            append_declaration_references(
                lookup, references, owner, formal,
                visited_declarations, visited_statements);
        }
    }
    for (const auto child : declaration->children) {
        append_declaration_references(
            lookup, references, owner, child,
            visited_declarations, visited_statements);
    }
    for (const auto statement : declaration->statements) {
        append_statement_references(lookup, references, owner,
            statement, visited_declarations, visited_statements);
    }
}

void append_scoped_class_references(const CompiledDesign& design,
    const ReferenceLookup& lookup,
    std::vector<CompiledReference>& references)
{
    const auto& model = design.semantics;
    const auto owner_for = [&](const ScopeId scope) -> std::optional<UnitId> {
        if (!scope.valid() || scope.value() >= model.scopes().size())
            return std::nullopt;
        const auto owner = model.scopes()[scope.value()].unit;
        return owner.valid() && owner.value() < model.units().size()
            ? std::optional { owner } : std::nullopt;
    };
    const auto append_type = [&](const ScopeId scope,
                                 const sv::TypeReference& type,
                                 const SourceSpanId source) {
        if (const auto owner = owner_for(scope))
            append_type_reference(lookup, references, *owner, type, source);
    };
    for (const auto& declaration : design.systemverilog_hir.declarations()) {
        if (declaration.type)
            append_type(declaration.scope, *declaration.type, declaration.source);
        if (declaration.default_type)
            append_type(declaration.scope, *declaration.default_type, declaration.source);
        if (declaration.callable)
            append_type(declaration.scope, declaration.callable->return_type,
                declaration.source);
    }
    for (const auto& type : design.systemverilog_hir.types()) {
        if (!type.id.valid() || type.id.value() >= model.types().size())
            continue;
        const auto scope = model.types()[type.id.value()].scope;
        append_type(scope, type.base, type.source);
        for (const auto& member : type.members)
            append_type(scope, member.type, member.source);
        if (type.container && type.container->associative_index)
            append_type(scope, *type.container->associative_index, type.source);
    }
    for (const auto& instance : design.systemverilog_hir.instances()) {
        const auto append_actuals = [&](const auto& actuals) {
            for (const auto& actual : actuals) {
                if (actual.type)
                    append_type(instance.scope, *actual.type, actual.source);
            }
        };
        append_actuals(instance.parameters);
        append_actuals(instance.ports);
    }
    for (const auto& statement : design.systemverilog_hir.statements()) {
        const auto owner = owner_for(statement.scope);
        if (!owner)
            continue;
        append_reference(lookup, references, *owner, statement.class_handle_type,
            statement.source);
        if (statement.task_marker != support::ExpressionMarker::sv_task
            && statement.task_marker
                != support::ExpressionMarker::sv_base_method
            && statement.task_marker
                != support::ExpressionMarker::sv_static_task)
            continue;
        // The class declaring the marked method (gate BE R5: the method's
        // owner_identity, never a split identity).
        append_reference(lookup, references, *owner,
            lookup.method_owner(statement.task_marker_argument),
            statement.source);
    }
}

} // namespace

namespace {

std::optional<UnitId> class_owner(const CompiledDesign& design,
    const sv::ClassDeclaration& declaration, const FirstUnitByFile& by_file);

} // namespace

FirstUnitByFile first_units_by_file(const CompiledDesign& design)
{
    FirstUnitByFile units;
    const auto& spans = design.semantics.source_spans();
    for (const auto& item : design.systemverilog_hir.units()) {
        if (item.source.valid() && item.source.value() < spans.size()) {
            units.try_emplace(spans[item.source.value()].file.value(), item.id);
        }
    }
    return units;
}

std::optional<UnitId> compiled_class_owner(
    const CompiledDesign& design,
    const sv::ClassDeclaration& declaration,
    const FirstUnitByFile& units_by_file)
{
    return class_owner(design, declaration, units_by_file);
}

namespace {

std::optional<UnitId> class_owner(const CompiledDesign& design,
    const sv::ClassDeclaration& declaration, const FirstUnitByFile& by_file)
{
    if (declaration.scope.valid()
        && declaration.scope.value() < design.semantics.scopes().size()) {
        const auto unit
            = design.semantics.scopes()[declaration.scope.value()].unit;
        return unit.valid() ? std::optional<UnitId> { unit }
                            : std::nullopt;
    }
    // `lib::p::C`: package p of lib, by the identity's identifiers
    // (gate BE R5).
    if (const auto identity = sv::class_identity_path(declaration);
        identity.size() >= 3U) {
        const auto package = design.find_unit(
            UnitKind::systemverilog_package, identity.first(),
            identity.components[1U]);
        if (package)
            return package->identity->id;
    }
    if (!declaration.source.valid()
        || declaration.source.value()
            >= design.semantics.source_spans().size()) {
        return std::nullopt;
    }
    const auto file
        = design.semantics.source_spans()[declaration.source.value()].file;
    const auto found = by_file.find(file.value());
    return found == by_file.end()
        ? std::nullopt
        : std::optional<UnitId> { found->second };
}

} // namespace

void append_compiled_class_references(
    const CompiledDesign& design,
    std::vector<CompiledReference>& references)
{
    const ReferenceLookup lookup { design.systemverilog_hir };
    append_scoped_class_references(design, lookup, references);
    // The class a static selection names, with its actuals
    // (`Qux#(Foo)::get()`), and `type(data_type)` operands.
    const auto& scopes = design.semantics.scopes();
    for (const auto& expression : design.systemverilog_hir.expressions()) {
        if ((expression.class_owner.empty()
                && expression.type_operand.empty())
            || !expression.scope.valid()
            || expression.scope.value() >= scopes.size()) {
            continue;
        }
        const auto owner = scopes[expression.scope.value()].unit;
        for (const auto& type : expression.class_owner) {
            append_type_reference(lookup,
                references, owner, type, expression.source);
        }
        for (const auto& type : expression.type_operand) {
            append_type_reference(lookup,
                references, owner, type, expression.source);
        }
    }
    // The first type each alias declaration declares.
    std::unordered_map<std::uint32_t, const sv::TypeDefinition*>
        types_by_declaration;
    for (const auto& type : design.systemverilog_hir.types()) {
        if (type.declaration.valid()) {
            types_by_declaration.try_emplace(type.declaration.value(), &type);
        }
    }
    const auto units_by_file = first_units_by_file(design);
    for (const auto& declaration : design.systemverilog_hir.classes()) {
        const auto selected_owner = class_owner(
            design, declaration, units_by_file);
        if (!selected_owner) {
            continue;
        }
        const auto owner = *selected_owner;
        const auto append_relation = [&](const sv::ClassRelation& relation) {
            append_reference(lookup, references, owner,
                relation.declaration_identity, relation.source);
            for (const auto& actual : relation.actuals) {
                if (actual.type) {
                    append_type_reference(lookup,
                        references, owner, *actual.type, actual.source);
                }
            }
        };
        if (declaration.base) {
            append_relation(*declaration.base);
        } else {
            append_reference(lookup, references, owner,
                declaration.base_declaration_identity, declaration.source);
        }
        for (const auto& relation : declaration.extended_interfaces)
            append_relation(relation);
        for (const auto& relation : declaration.implemented_interfaces)
            append_relation(relation);
        for (const auto& parameter : declaration.parameters) {
            if (parameter.type) {
                append_type_reference(lookup,
                    references, owner, *parameter.type, parameter.source);
            }
            if (parameter.default_type) {
                append_type_reference(lookup, references, owner,
                    *parameter.default_type, parameter.source);
            }
        }
        for (const auto& property : declaration.properties) {
            append_type_reference(lookup,
                references, owner, property.type, property.source);
        }
        for (const auto alias : declaration.type_aliases) {
            const auto found = alias.valid()
                ? types_by_declaration.find(alias.value())
                : types_by_declaration.end();
            if (found == types_by_declaration.end())
                continue;
            const auto* type = found->second;
            append_type_reference(lookup,
                references, owner, type->base, type->source);
            for (const auto& member : type->members) {
                append_type_reference(lookup,
                    references, owner, member.type, member.source);
            }
        }
        std::set<DeclarationId> visited_declarations;
        std::set<StatementId> visited_statements;
        for (const auto member : declaration.member_declarations) {
            append_declaration_references(
                lookup, references, owner, member,
                visited_declarations, visited_statements);
        }
    }
}

} // namespace fsim::semantic
