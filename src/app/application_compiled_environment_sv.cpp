// SPDX-License-Identifier: Apache-2.0
#include "application_compiled_environment_sv.hpp"
#include "application_compiled_source.hpp"

#include "fsim/frontend/class_resolution.hpp"
#include "fsim/frontend/class_specialization_selection.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/systemverilog_structure_image.hpp"
#include "fsim/semantic/systemverilog_type_descriptor.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/trace.hpp"

#include <source_location>
#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <span>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace fsim::app::application_detail {
namespace {

namespace sv = semantic::sv;

std::string_view effective_library(std::string_view library)
{
    return library.empty() ? std::string_view { "work" } : library;
}

diagnostic::SourceSpan source_span(const frontend::SourceSpan& source)
{
    const auto position = [](const frontend::SourceLocation& input) {
        const auto clamp = [](std::size_t value) {
            return static_cast<std::uint32_t>(std::min<std::size_t>(value,
                std::numeric_limits<std::uint32_t>::max()));
        };
        return diagnostic::SourcePosition { clamp(input.line), clamp(input.column),
            static_cast<std::uint64_t>(input.offset) };
    };
    return { source.source_name.str(),
        position(source.begin), position(source.end) };
}

/// A lookup result, never a reconstructed syntax type. Source types are owned
/// by this request and imported types remain owned by the compiled design.
struct ClassTypeView {
    const frontend::Type* source { };
    const sv::TypeReference* compiled { };
    std::string identity;
    // The value's type is a type parameter of a class, so each
    // specialization decides it (IEEE 1800-2023 8.25): a member selected
    // from it is bound there.
    bool dependent { };
};

// Turns `expression` into a synthesized call node of kind `marker`; the text
// stays empty and the payload travels in the marker argument.
void mark_expression(frontend::Expression& expression,
    const support::ExpressionMarker marker, std::string argument = { },
    std::string owner = { })
{
    expression.text.clear();
    expression.marker = marker;
    expression.marker_argument = std::move(argument);
    expression.marker_owner = std::move(owner);
}

// The same for the callee of a statement.
void mark_task(frontend::Statement& statement,
    const support::ExpressionMarker marker, std::string argument = { })
{
    statement.task_name.clear();
    statement.task_marker = marker;
    statement.task_marker_argument = std::move(argument);
}

/// The selection a class scope through a specialization makes (IEEE 1800-2023
/// 8.25.1): the frontend's own owner record of a source expression, built by
/// the frontend from a compiled HIR description.
using ClassOwnerSelection = decltype(frontend::Expression::systemverilog_class_owner);

// The first specialization of a `C#(...)` scope chain as the parser read
// it (IEEE 1800-2023 8.25.1); none for a name written without actuals.
[[nodiscard]] const frontend::Type* chain_first_specialization(
    const ClassOwnerSelection& selection) noexcept
{
    const frontend::Type* first = selection.get();
    while (first != nullptr && first->systemverilog_class_enclosing_selection)
        first = first->systemverilog_class_enclosing_selection.get();
    return first;
}

// Whether a member selected in the specialization `selection` writes is one
// of a typedef or nested class of it (`C#(8)::t::m`), not its own member
// (`C#(8)::m`). `written` is the whole name, `C::t::m`.
[[nodiscard]] bool selects_through_specialization(
    const support::ScopedName& written, const ClassOwnerSelection& selection,
    const frontend::Type* const specialization)
{
    return specialization != nullptr && specialization == selection.get()
        && frontend::named_type_name(*specialization).size() + 1U
        < written.size();
}

struct SourceScope {
    const frontend::DesignUnit* unit { };
    // The package imports of a compilation-unit ($unit) class.
    const std::vector<frontend::SystemVerilogImport>* imports { };
    // Block imports are searched from the innermost lexical scope outwards,
    // before the enclosing design-unit or compilation-unit imports.
    std::vector<const support::RareVector<frontend::SystemVerilogImport>*>
        block_imports;
    std::string library { "work" };
    // The enclosing class's canonical identity and its identifiers
    // (gate BE R5); set together.
    std::string class_identity;
    support::ScopedName class_path;
    std::map<std::string, ClassTypeView, std::less<>> objects;
    std::map<std::string, const frontend::Type*, std::less<>> aliases;
    std::set<std::string, std::less<>> local_classes;
    // The typedefs the enclosing classes inherit, each with the name of the
    // class that inherits it: they hide the items of the same name outside
    // the class (IEEE 1800-2023 8.13, 23.9).
    std::map<std::string, std::string, std::less<>> inherited_types;
};

// The positions of the SystemVerilog packages named `name`, in table order:
// the units of that name that are packages (the old loops visited every
// unit).
std::vector<std::uint32_t> package_candidate_positions(
    const semantic::CompiledDesign& design, const std::string_view name)
{
    const auto& units = design.systemverilog_units();
    return semantic::checked_find(
        "application_compiled_environment_sv.cpp: compiled package "
        "candidates by name",
        [&] {
            std::vector<std::uint32_t> positions;
            for (const auto position : design.systemverilog_units_named(name)) {
                if (units[position].kind == sv::UnitKind::package) {
                    positions.push_back(position);
                }
            }
            return positions;
        },
        [&] {
            std::vector<std::uint32_t> positions;
            for (std::size_t position = 0; position < units.size(); ++position) {
                if (units[position].kind == sv::UnitKind::package
                    && units[position].name == name) {
                    positions.push_back(static_cast<std::uint32_t>(position));
                }
            }
            return positions;
        });
}

// The part of a task call's name written with `::` (`p::C::t`), as
// identifiers; the name alone when none is scoped (gate BE R5).
[[nodiscard]] support::ScopedName task_name_path(const frontend::Statement& statement)
{
    const auto& components = statement.task_name_components;
    std::size_t end = 0U;
    for (std::size_t position = 1U; position < components.size(); ++position) {
        if (components[position].scoped)
            end = position + 1U;
    }
    if (end == 0U)
        return statement.task_name.empty() ? support::ScopedName { }
                                           : support::scoped_name(statement.task_name);
    support::ScopedName path;
    for (std::size_t position = 0U; position < end; ++position)
        path.components.push_back(components[position].name);
    return path;
}

class SourceEnvironment final {
public:
    SourceEnvironment(const semantic::CompiledDesign& imported,
        diagnostic::Engine& diagnostics)
        : imported_(imported)
        , diagnostics_(diagnostics)
        , resolver_(imported, { })
    {
    }

    bool prepare(frontend::ParsedDesign& parsed)
    {
        for (auto& unit : parsed.units) {
            if (unit.language != frontend::Language::SystemVerilog2017)
                continue;
            const support::ScopedName prefix { {
                std::string { effective_library(unit.library) }, unit.name } };
            for (auto& declaration : unit.systemverilog_classes)
                collect_class(declaration, prefix);
        }
        for (auto& declaration : parsed.systemverilog_classes) {
            // `library::$unit` (`$unit@cu`: one identifier).
            support::ScopedName prefix { {
                std::string { effective_library(declaration.library) }, "$unit" } };
            if (!declaration.compilation_unit_identity.empty())
                prefix.components.back()
                    += "@" + declaration.compilation_unit_identity;
            collect_class(declaration, prefix);
        }
        // BD2 E1 R2: the compilation-unit classes by (library, compilation
        // unit) and the SystemVerilog units by compilation unit, built once
        // (the parsed tables do not change size or keys in this pass).
        std::map<std::pair<std::string, std::string>,
            std::vector<const frontend::SystemVerilogClassDeclaration*>>
            unit_classes;
        for (const auto& declaration : parsed.systemverilog_classes) {
            unit_classes[{ std::string { effective_library(declaration.library) },
                              declaration.compilation_unit_identity }]
                .push_back(&declaration);
        }
        std::map<std::string, std::vector<const frontend::DesignUnit*>>
            units_of_compilation_unit;
        for (const auto& unit : parsed.units) {
            if (unit.language == frontend::Language::SystemVerilog2017)
                units_of_compilation_unit[unit.compilation_unit_identity]
                    .push_back(&unit);
        }
        // The packages of the source set by (library, name), built once.
        std::map<std::pair<std::string, std::string>, const frontend::DesignUnit*>
            source_packages;
        for (const auto& unit : parsed.units) {
            if (unit.language == frontend::Language::SystemVerilog2017
                && unit.kind == frontend::UnitKind::SystemVerilogPackage)
                source_packages.try_emplace(
                    { std::string { effective_library(unit.library) }, unit.name }, &unit);
        }
        for (const auto& [key, unit] : source_packages) {
            const auto add = [&](const auto& declarations) {
                for (const auto& declaration : declarations)
                    source_package_objects_.try_emplace(
                        key.first + "\n" + key.second + "\n" + declaration.name,
                        &declaration.type);
            };
            add(unit->parameters);
            add(unit->signals);
            add(unit->variables);
        }
        const auto unit_scope = [&](frontend::DesignUnit& unit) {
            SourceScope scope;
            scope.unit = &unit;
            scope.library = effective_library(unit.library);
            // The typedefs of the compilation-unit scope are visible in the
            // units of that compilation unit (IEEE 1800-2023 3.12.1, 6.18);
            // the unit's own typedefs, added after, hide them (F-K-SV40).
            for (const auto& import : unit.systemverilog_imports) {
                if (!import.compilation_unit_package)
                    continue;
                if (const auto found = source_packages.find({ scope.library, import.package });
                    found != source_packages.end()) {
                    for (const auto& alias : found->second->type_aliases)
                        scope.aliases.insert_or_assign(alias.name, &alias.type);
                }
            }
            for (const auto& declaration : unit.systemverilog_classes)
                scope.local_classes.insert(declaration.name);
            if (const auto found = unit_classes.find(
                    { scope.library, unit.compilation_unit_identity });
                found != unit_classes.end()) {
                for (const auto* declaration : found->second)
                    scope.local_classes.insert(declaration->name);
            }
            return scope;
        };
        const auto compilation_unit_scope
            = [&](const frontend::SystemVerilogClassDeclaration& declaration) {
            SourceScope scope;
            scope.library = effective_library(declaration.library);
            scope.imports = &declaration.compilation_unit_imports;
            // The typedefs of the compilation unit the class is declared in
            // (IEEE 1800-2023 3.12.1, 6.18).
            if (const auto found = units_of_compilation_unit.find(
                    declaration.compilation_unit_identity);
                found != units_of_compilation_unit.end()) {
                for (const auto* unit : found->second) {
                    for (const auto& alias : unit->type_aliases)
                        scope.aliases.insert_or_assign(alias.name, &alias.type);
                }
            }
            return scope;
        };
        // Every class's base and interface classes first: a statement of
        // any unit that calls through a handle of a class finds what the
        // class inherits from a compiled class (IEEE 1800-2023 8.13, 8.26).
        for (auto& unit : parsed.units) {
            if (unit.language != frontend::Language::SystemVerilog2017)
                continue;
            const auto scope = unit_scope(unit);
            for (auto& declaration : unit.systemverilog_classes)
                relate_class(declaration, scope);
        }
        for (auto& declaration : parsed.systemverilog_classes)
            relate_class(declaration, compilation_unit_scope(declaration));
        // Packages first, then the compilation-unit classes, then the other
        // units: a package refers to no compilation-unit item (IEEE
        // 1800-2023 26.3), and a unit uses the typedefs of a
        // compilation-unit class as typed (`mine::type_id::create`,
        // 3.12.1, 6.18, 8.23; F-K-SV40).
        const auto prepare_unit = [&](frontend::DesignUnit& unit) {
            SourceScope scope = unit_scope(unit);
            check_profiles(unit);
            declarations(unit.parameters, scope);
            aliases(unit.type_aliases, scope);
            declarations(unit.ports, scope);
            declarations(unit.signals, scope);
            declarations(unit.variables, scope);
            for (auto& declaration : unit.systemverilog_classes)
                prepare_class(declaration, scope);
            for (auto& function : unit.functions)
                callable(function, scope);
            for (auto& task : unit.tasks)
                callable(task, scope);
            for (auto& process : unit.processes)
                prepare_process(process, scope);
            statements(unit.concurrent_statements, scope);
            for (auto& region : unit.generate_regions)
                generate(region, scope);
        };
        const auto systemverilog_package = [](const frontend::DesignUnit& unit) {
            return unit.kind == frontend::UnitKind::SystemVerilogPackage;
        };
        for (auto& unit : parsed.units) {
            if (unit.language == frontend::Language::SystemVerilog2017
                && systemverilog_package(unit))
                prepare_unit(unit);
        }
        for (auto& declaration : parsed.systemverilog_classes)
            prepare_class(declaration, compilation_unit_scope(declaration));
        for (auto& unit : parsed.units) {
            if (unit.language == frontend::Language::SystemVerilog2017
                && !systemverilog_package(unit))
                prepare_unit(unit);
        }
        return !diagnostics_.has_error();
    }

private:
    void error(std::string code, std::string message,
        const frontend::SourceSpan& source,
        const std::source_location where = std::source_location::current())
    {
        diagnostics_.error(std::move(code), std::move(message),
            source_span(source), where);
    }

    const sv::Unit* package(std::string_view library,
        std::string_view name, const frontend::SourceSpan& source)
    {
        if (const auto selected = resolver_.find_systemverilog_package(
                library, name))
            return selected->systemverilog;
        const sv::Unit* selected { };
        for (const auto position : package_candidate_positions(imported_, name)) {
            const auto& candidate = imported_.systemverilog_units()[position];
            if (selected != nullptr) {
                error("FSIM-SV-PACKAGE-001", "compiled package '"
                    + std::string { name } + "' is ambiguous between libraries '"
                    + selected->library + "' and '" + candidate.library + "'",
                    source);
                return nullptr;
            }
            selected = &candidate;
        }
        return selected;
    }

    void check_profile(const sv::Unit& provider,
        const frontend::DesignUnit& consumer,
        const frontend::SourceSpan& source)
    {
        // Units of different standard revisions mix; package members keep
        // the revision the package was analyzed under.  Only differing
        // compatibility profiles (keyword/implicit-net/... switches) are refused.
        if (provider.compatibility_profile != consumer.verilog_compatibility_profile) {
            error("FSIM-FE-STANDARD-003", "compiled SystemVerilog package '"
                + support::member_identity(provider.library, provider.name)
                + "' was analyzed with compatibility profile '"
                + provider.compatibility_profile + "' but the importing unit uses '"
                + consumer.verilog_compatibility_profile + "'", source);
        }
    }

    void check_profiles(const frontend::DesignUnit& unit)
    {
        for (const auto& import : unit.systemverilog_imports) {
            const auto* provider = package(effective_library(unit.library),
                import.package, import.span);
            if (provider == nullptr)
                continue;
            check_profile(*provider, unit, import.span);
        }
    }

    // `written` (`m`, `p::m`) by its identifiers (gate BE R5).
    template<typename Lookup>
    auto visible(const support::ScopedName& written, const SourceScope& scope,
        const frontend::SourceSpan& source, Lookup&& lookup,
        const std::uint64_t source_order = 0U)
    {
        using Result = decltype(lookup(std::string_view { },
            std::string_view { }, std::string_view { }));
        Result result;
        const auto append = [&](Result& destination,
                                std::string_view package_name,
                                std::string_view member) {
            const auto* selected = package(scope.library, package_name, source);
            if (selected == nullptr)
                return;
            if (scope.unit != nullptr)
                check_profile(*selected, *scope.unit, source);
            auto found = lookup(selected->library, selected->name, member);
            for (const auto candidate : found) {
                if (std::ranges::find(destination, candidate)
                    == destination.end()) {
                    destination.push_back(candidate);
                }
            }
        };
        if (written.empty())
            return result;
        if (written.scoped()) {
            // `p::m`: the package is one identifier; a longer qualifier
            // (`p::C::m`) names no package member.
            if (written.size() == 2U)
                append(result, written.first(), written.last());
            return result;
        }
        const std::string_view spelling { written.last() };
        const auto candidates_from = [&](const auto& imports)
            -> std::optional<Result> {
            Result candidates;
            bool explicit_import { };
            const auto visible_at_use = [&](
                const frontend::SystemVerilogImport& import) {
                return source_order == 0U
                    || import.systemverilog_source_order == 0U
                    || import.systemverilog_source_order < source_order;
            };
            for (const auto& import : imports) {
                if (!visible_at_use(import)) {
                    continue;
                }
                if (import.name == spelling) {
                    explicit_import = true;
                    append(candidates, import.package, spelling);
                }
            }
            if (explicit_import)
                return candidates;
            for (const auto& import : imports) {
                if (visible_at_use(import) && import.name.empty())
                    append(candidates, import.package, spelling);
            }
            return candidates.empty()
                ? std::nullopt
                : std::optional<Result> { std::move(candidates) };
        };
        for (auto imports = scope.block_imports.rbegin();
             imports != scope.block_imports.rend(); ++imports) {
            if (const auto imported = candidates_from(**imports))
                return *imported;
        }
        const auto* imports = scope.unit != nullptr
            ? &scope.unit->systemverilog_imports
            : scope.imports;
        if (imports != nullptr) {
            if (const auto imported = candidates_from(*imports))
                return *imported;
        }
        return result;
    }

    // A compiled class's identifiers: identity_components, else its
    // identity as one opaque identifier (a library compiled before them).
    static support::ScopedName compiled_class_path(const sv::ClassDeclaration& declaration)
    {
        return declaration.identity_components.empty()
            ? support::scoped_name(declaration.canonical_identity)
            : support::ScopedName { declaration.identity_components };
    }

    // The first imported class (table order) with this canonical identity.
    const sv::ClassDeclaration* imported_class(
        const std::string_view identity) const
    {
        const auto positions
            = imported_.systemverilog_classes_with_identity(identity);
        const auto* const result = positions.empty()
            ? nullptr
            : &imported_.systemverilog_hir.classes()[positions.front()];
        return result;
    }

    // The compiled class `written` (`C`, `p::C`) names from `scope`.
    const sv::ClassDeclaration* named_class(const support::ScopedName& written,
        const SourceScope& scope, const frontend::SourceSpan& source,
        const std::uint64_t source_order = 0U)
    {
        // A forward declaration that a typedef completes (`typedef class T;
        // typedef C#(4) T;`, IEEE 1800-2023 6.18) is no class: the typedef
        // is what the name denotes.
        const auto spelling = support::spelled(written);
        if (const auto* const found = imported_class(spelling);
            found != nullptr && !found->forward_declaration)
            return found;
        if (scope.local_classes.contains(spelling))
            return nullptr;
        auto found = visible(written, scope, source,
            [&](auto library, auto package_name, auto member) {
                return resolver_.resolve_systemverilog_package_class(
                    library, package_name, member).candidates;
            }, source_order);
        std::erase_if(found, [](const auto* declaration) {
            return declaration->forward_declaration;
        });
        if (found.size() > 1U) {
            error("FSIM-SV-CLASS-004", "compiled class '"
                + spelling + "' is ambiguous in import scope", source);
            return nullptr;
        }
        return found.empty() ? nullptr : found.front();
    }

    // A class of the imported library with the actuals of its specialization,
    // read from compiled HIR by identity: a typedef of a specialization
    // (`typedef C#(8) T`) selects C#(8) as `C#(8)` does (IEEE 1800-2023 6.18,
    // 8.25). The frontend builds the selection type from this description.
    // None when an actual is not a class type or a literal. The recursion
    // follows the finite actual tree of one compiled type reference.
    std::optional<frontend::SystemVerilogClassSelection> library_class_specialization(
        const sv::TypeReference& type, const SourceScope& scope,
        const frontend::SourceSpan& source)
    {
        const auto view = compiled_type(type);
        if (view.identity.empty() || view.compiled == nullptr)
            return std::nullopt;
        const auto* owner = imported_class(view.identity);
        if (owner == nullptr)
            return std::nullopt;
        frontend::SystemVerilogClassSelection result;
        result.name = owner->name;
        result.declaration_identity = compiled_class_path(*owner);
        const auto& actuals = view.compiled->interface_parameter_actuals;
        for (std::size_t index { }; index < actuals.size(); ++index) {
            const auto& actual = actuals[index];
            frontend::SystemVerilogClassSelection::Actual converted;
            converted.formal = actual.formal;
            const sv::Expression* value = nullptr;
            if (actual.expression) {
                if (const auto found = imported_.find_expression(*actual.expression))
                    value = found->systemverilog;
            }
            // A class named as the actual of a type parameter (`C#(2, item)`)
            // is that class type (8.25), named in the scope of the typedef.
            const auto formal = actual.formal
                ? std::ranges::find(owner->parameters, *actual.formal,
                      &sv::ClassParameter::name)
                : index < owner->parameters.size()
                ? owner->parameters.begin() + static_cast<std::ptrdiff_t>(index)
                : owner->parameters.end();
            if (actual.kind == sv::ActualKind::expression && value != nullptr
                && value->kind == sv::ExpressionKind::name
                && formal != owner->parameters.end() && formal->type_parameter) {
                // The class of that name beside the owner (its package).
                const auto owner_path = compiled_class_path(*owner);
                const auto* named = !owner_path.scoped() ? nullptr
                    : imported_class(support::spelled(
                          owner_path.qualifier().child(value->text)));
                if (named == nullptr || !named->parameters.empty())
                    return std::nullopt;
                auto nested = std::make_shared<frontend::SystemVerilogClassSelection>();
                nested->name = named->name;
                nested->declaration_identity = compiled_class_path(*named);
                converted.type = std::move(nested);
            } else if (actual.kind == sv::ActualKind::type && actual.type) {
                auto nested = library_class_specialization(*actual.type, scope, source);
                if (!nested)
                    return std::nullopt;
                converted.type = std::make_shared<frontend::SystemVerilogClassSelection>(
                    std::move(*nested));
            } else if (actual.kind == sv::ActualKind::expression && value != nullptr
                && (value->kind == sv::ExpressionKind::integer_literal
                    || value->kind == sv::ExpressionKind::logic_literal
                    || value->kind == sv::ExpressionKind::boolean_literal
                    || value->kind == sv::ExpressionKind::string_literal)) {
                converted.literal_kind = value->kind == sv::ExpressionKind::integer_literal
                    ? frontend::ExpressionKind::IntegerLiteral
                    : value->kind == sv::ExpressionKind::logic_literal
                    ? frontend::ExpressionKind::LogicLiteral
                    : value->kind == sv::ExpressionKind::boolean_literal
                    ? frontend::ExpressionKind::BooleanLiteral
                    : frontend::ExpressionKind::StringLiteral;
                converted.literal_text = value->text;
                converted.decoded_string = value->decoded_string;
            } else {
                return std::nullopt;
            }
            result.actuals.push_back(std::move(converted));
        }
        return result;
    }

    // Whether `canonical` is the library's object or component registry.
    bool library_registry(const std::string_view canonical) const
    {
        const auto role = class_role(canonical);
        return role == support::UvmRole::object_registry
            || role == support::UvmRole::component_registry;
    }

    // `R#(C)::get()`, or `T::get()` with T a typedef of R#(C), R the
    // library's registry: the registry's one object, the type wrapper of C
    // (IEEE 1800.2-2020 8.2.4.2.1). The call names R and keeps the registry
    // specialization, whose type parameter selects C.
    bool registry_get(frontend::Expression& input, const sv::ClassDeclaration& owner,
        const std::string_view member, ClassOwnerSelection selection)
    {
        if (!input.operands.empty() || !library_registry(owner.canonical_identity)
            || method_role(owner.canonical_identity, member) != support::UvmRole::registry_get
            || !selection)
            return false;
        mark_expression(input, support::ExpressionMarker::sv_static_method,
            "@uvm-registry-get:" + owner.canonical_identity);
        input.systemverilog_class_owner = std::move(selection);
        input.call_result_width = 64U;
        input.call_result_signed = false;
        input.call_result_domain = frontend::ValueDomain::Bit2;
        return true;
    }

    // The registry class a member typedef `alias_name` of the class
    // denotes, when it is the library's object or component registry (IEEE
    // 1800.2-2020 8.2.4); empty otherwise.
    std::string declared_registry(const sv::ClassDeclaration* compiled,
        const frontend::SystemVerilogClassDeclaration* local,
        const std::string_view alias_name,
        const SourceScope& scope, const frontend::SourceSpan& source)
    {
        if (local != nullptr) {
            for (const auto& alias : local->type_aliases) {
                if (alias.name == alias_name
                    && library_registry(alias.type.systemverilog_class_declaration))
                    return alias.type.systemverilog_class_declaration;
            }
            return { };
        }
        if (compiled == nullptr)
            return { };
        for (const auto id : compiled->type_aliases) {
            const auto view = imported_.find_declaration(id);
            const auto* declaration = view ? view->systemverilog : nullptr;
            if (declaration == nullptr || declaration->name != alias_name
                || !declaration->declared_type)
                continue;
            const auto definition = imported_.find_type(*declaration->declared_type);
            if (!definition || definition->systemverilog == nullptr)
                continue;
            const auto specialization = library_class_specialization(
                definition->systemverilog->base, scope, source);
            if (const auto identity = specialization
                        ? support::spelled(specialization->declaration_identity)
                        : std::string { };
                specialization && library_registry(identity))
                return identity;
        }
        return { };
    }

    // The recorded role of the method `name` the class `identity` (or a
    // class of its chain) declares.
    support::UvmRole method_role(std::string_view identity,
        std::string_view name) const
    {
        auto role = support::UvmRole::none;
        class_chain(std::string { identity }, [&](const auto& owner) {
            for (const auto& item : owner.methods) {
                if (item.name == name) {
                    role = item.uvm_role;
                    return false;
                }
            }
            return true;
        });
        return role;
    }

    // The specialization `C#(8)` a scope chain writes first, with the class
    // C names from `scope`: a compiled one or one of the source set.
    ClassOwnerSelection written_specialization(const frontend::Type& type,
        const SourceScope& scope, const frontend::SourceSpan& source)
    {
        const auto name = frontend::named_type_name(type);
        if (const auto* compiled = named_class(name, scope, source))
            return frontend::systemverilog_class_scope_owner(
                type, compiled_class_path(*compiled));
        if (const auto* local = source_class(name, scope))
            return frontend::systemverilog_class_scope_owner(
                type, local->identity_path);
        return { };
    }

    struct RegistryCall {
        std::string canonical;
        ClassOwnerSelection owner;
        // The registry class and the role of the method the call names.
        std::string registry;
        support::UvmRole role { };
    };

    // `X::T::m` with X a class, a specialization `C#(3)` or a typedef of
    // either, T a member typedef of X denoting the library's registry and m
    // the registry's create or get method (`X::type_id::create`,
    // `X::type_id::get`, IEEE 1800-2023 6.18, 8.23, 8.25; IEEE 1800.2-2020
    // 8.2.4.2).
    std::optional<RegistryCall> registry_call(const support::ScopedName& written,
        const ClassOwnerSelection& selection,
        const SourceScope& scope, const frontend::SourceSpan& source)
    {
        // `X::T::m`: at least three identifiers.
        if (written.size() < 3U)
            return std::nullopt;
        const auto& member = written.last();
        const auto& alias_name = written.components[written.size() - 2U];
        const auto class_name = written.qualifier().qualifier();
        const auto* const specialization = chain_first_specialization(selection);
        const auto name = specialization != nullptr
            ? frontend::named_type_name(*specialization) : class_name;
        RegistryCall result;
        const sv::ClassDeclaration* compiled { };
        const frontend::SystemVerilogClassDeclaration* local { };
        if ((compiled = named_class(name, scope, source)) != nullptr) {
            result.canonical = compiled->canonical_identity;
        } else if ((local = source_class(name, scope)) != nullptr) {
            result.canonical = local->canonical_identity;
        } else if (specialization == nullptr) {
            ClassOwnerSelection typedef_selection;
            if (const auto alias = name.scoped() ? scope.aliases.end()
                                                 : scope.aliases.find(name.last());
                alias != scope.aliases.end()
                && !alias->second->systemverilog_class_declaration.empty()) {
                result.canonical = alias->second->systemverilog_class_declaration;
                // The alias's type is carried without a copy; the parsed
                // design that owns it outlives the call.
                result.owner = ClassOwnerSelection { std::shared_ptr<void> { }, alias->second };
                compiled = imported_class(result.canonical);
                if (compiled == nullptr)
                    local = source_class_identity(result.canonical);
            } else if ((compiled = typedef_class(name, scope, source, &typedef_selection))
                       != nullptr) {
                result.canonical = compiled->canonical_identity;
                result.owner = std::move(typedef_selection);
            }
        }
        if (result.canonical.empty())
            return std::nullopt;
        result.registry = declared_registry(compiled, local, alias_name, scope, source);
        result.role = result.registry.empty() ? support::UvmRole::none
                                              : method_role(result.registry, member);
        if (result.role != support::UvmRole::registry_create
            && result.role != support::UvmRole::registry_get)
            return std::nullopt;
        if (!result.owner && specialization != nullptr)
            result.owner = frontend::systemverilog_class_scope_owner(
                *selection, compiled != nullptr ? compiled_class_path(*compiled)
                    : local != nullptr ? local->identity_path
                    : support::scoped_name(result.canonical));
        return result;
    }

    // The class a typedef visible in `scope` names (IEEE 1800-2023 6.18),
    // with the selection a class scope through it makes: `typedef C#(4) T;
    // T::m()` selects C#(4) as `C#(4)::m()` does (8.23, 8.25.1).
    const sv::ClassDeclaration* typedef_class(const support::ScopedName& written,
        const SourceScope& scope, const frontend::SourceSpan& source,
        ClassOwnerSelection* selection = nullptr)
    {
        // One identifier: the typedef's own name.
        if (written.empty() || written.scoped())
            return nullptr;
        const auto* named = named_declaration(written, scope, source);
        if (named == nullptr || !named->declared_type)
            return nullptr;
        const auto definition = imported_.find_type(*named->declared_type);
        if (!definition || definition->systemverilog == nullptr)
            return nullptr;
        const auto specialization
            = library_class_specialization(definition->systemverilog->base, scope, source);
        if (!specialization)
            return nullptr;
        const auto* owner
            = imported_class(support::spelled(specialization->declaration_identity));
        if (owner != nullptr && selection != nullptr)
            *selection = frontend::systemverilog_class_specialization_owner(
                *specialization, source);
        return owner;
    }

    // The typedef of the source set a class scope qualifier names, when it
    // denotes a class of the compiled libraries: `T` a typedef visible in
    // `scope`, or `X::T` with T a typedef member of the source class X
    // (IEEE 1800-2023 6.18, 8.23). `T::m` then selects m in the
    // specialization the typedef denotes, as `C#(4)::m` does (8.25.1;
    // F-K-SV40); the typedef's type is that selection.
    std::pair<const sv::ClassDeclaration*, const frontend::Type*> source_typedef_class(
        const support::ScopedName& written, const SourceScope& scope,
        const frontend::SourceSpan& source)
    {
        (void)source;
        if (written.empty())
            return { };
        const frontend::Type* type { };
        if (!written.scoped()) {
            if (const auto alias = scope.aliases.find(written.last());
                alias != scope.aliases.end())
                type = alias->second;
        } else {
            if (const auto* owner = source_class(written.qualifier(), scope)) {
                const auto& name = written.last();
                for (const auto& alias : owner->type_aliases) {
                    if (alias.name == name) {
                        type = &alias.type;
                        break;
                    }
                }
            }
        }
        if (type == nullptr || type->systemverilog_class_declaration.empty())
            return { };
        const auto* compiled = imported_class(type->systemverilog_class_declaration);
        return compiled != nullptr ? std::pair { compiled, type }
                                   : std::pair<const sv::ClassDeclaration*, const frontend::Type*> { };
    }

    const sv::Declaration* named_declaration(const support::ScopedName& written,
        const SourceScope& scope, const frontend::SourceSpan& source,
        const std::uint64_t source_order = 0U)
    {
        const auto found = visible(written, scope, source,
            [&](auto library, auto package_name, auto member) {
                return resolver_.resolve_systemverilog_package_member(
                    library, package_name, member).candidates;
            }, source_order);
        if (found.size() != 1U)
            return nullptr;
        const auto declaration = imported_.find_declaration(found.front());
        return declaration ? declaration->systemverilog : nullptr;
    }

    // The source class with this canonical identity.
    const frontend::SystemVerilogClassDeclaration* source_class_identity(
        const std::string_view identity) const
    {
        const auto selected = source_classes_.find(identity);
        return selected == source_classes_.end() ? nullptr : selected->second;
    }

    // The source class `written` (`C`, `p::C`, `C::D`) names from `scope`,
    // by identifiers (gate BE R5).
    const frontend::SystemVerilogClassDeclaration* source_class(
        const support::ScopedName& written, const SourceScope& scope) const
    {
        if (written.empty())
            return nullptr;
        const auto find = [&](const support::ScopedName& identity) {
            return source_class_identity(support::spelled(identity));
        };
        const auto spelling = support::spelled(written);
        if (const auto* exact = find(written))
            return exact;
        const support::ScopedName library { { scope.library } };
        if (written.scoped())
            return find(library.joined(written));
        for (auto lexical = scope.class_path; !lexical.empty();
             lexical = lexical.qualifier()) {
            if (const auto* selected = find(lexical.joined(written)))
                return selected;
        }
        if (scope.unit != nullptr) {
            if (const auto* selected = find(
                    library.child(scope.unit->name).joined(written)))
                return selected;
            std::string unit_scope = "$unit";
            if (!scope.unit->compilation_unit_identity.empty())
                unit_scope += "@" + scope.unit->compilation_unit_identity;
            if (const auto* selected = find(library.child(unit_scope).joined(written)))
                return selected;
        }
        // A class of a package of the source set an import makes visible
        // (IEEE 1800-2023 26.3): block imports from the innermost scope
        // outwards, then the design unit's or compilation unit's; an
        // explicit import before the wildcard ones, and two wildcard
        // candidates are none (the name is ambiguous).
        const auto imported = [&](const auto& imports)
            -> std::optional<const frontend::SystemVerilogClassDeclaration*> {
            for (const auto& import : imports) {
                if (import.name == spelling)
                    return find(library.child(import.package).joined(written));
            }
            const frontend::SystemVerilogClassDeclaration* selected { };
            for (const auto& import : imports) {
                if (!import.name.empty())
                    continue;
                const auto* candidate
                    = find(library.child(import.package).joined(written));
                if (candidate == nullptr)
                    continue;
                if (selected != nullptr && selected != candidate)
                    return nullptr;
                selected = candidate;
            }
            return selected == nullptr
                ? std::nullopt
                : std::optional<const frontend::SystemVerilogClassDeclaration*> { selected };
        };
        for (auto imports = scope.block_imports.rbegin();
             imports != scope.block_imports.rend(); ++imports) {
            if (const auto selected = imported(**imports))
                return *selected;
        }
        const auto* imports = scope.unit != nullptr
            ? &scope.unit->systemverilog_imports
            : scope.imports;
        if (imports != nullptr) {
            if (const auto selected = imported(*imports))
                return *selected;
        }
        return nullptr;
    }

    // A parameter or variable of a package of the source set that a
    // package-qualified name or an import makes visible (IEEE 1800-2023
    // 26.3), with the precedence source_class applies: block imports from
    // the innermost scope outwards, then the design unit's or compilation
    // unit's; an explicit import before the wildcard ones, and two wildcard
    // candidates are none (the name is ambiguous).
    const frontend::Type* source_package_object(const support::ScopedName& written,
        const SourceScope& scope) const
    {
        if (written.empty())
            return nullptr;
        const auto find = [&](std::string_view package_name,
                              std::string_view name) -> const frontend::Type* {
            const auto found = source_package_objects_.find(scope.library + "\n"
                + std::string { package_name } + "\n" + std::string { name });
            return found == source_package_objects_.end() ? nullptr : found->second;
        };
        if (written.scoped())
            return find(support::spelled(written.qualifier()), written.last());
        const std::string_view spelling { written.last() };
        const auto imported = [&](const auto& imports)
            -> std::optional<const frontend::Type*> {
            for (const auto& import : imports) {
                if (import.name == spelling)
                    return find(import.package, spelling);
            }
            const frontend::Type* selected { };
            for (const auto& import : imports) {
                if (!import.name.empty())
                    continue;
                const auto* candidate = find(import.package, spelling);
                if (candidate == nullptr)
                    continue;
                if (selected != nullptr && selected != candidate)
                    return nullptr;
                selected = candidate;
            }
            return selected == nullptr
                ? std::nullopt
                : std::optional<const frontend::Type*> { selected };
        };
        for (auto imports = scope.block_imports.rbegin();
             imports != scope.block_imports.rend(); ++imports) {
            if (const auto selected = imported(**imports))
                return *selected;
        }
        const auto* imports = scope.unit != nullptr
            ? &scope.unit->systemverilog_imports
            : scope.imports;
        if (imports != nullptr) {
            if (const auto selected = imported(*imports))
                return *selected;
        }
        return nullptr;
    }

    ClassTypeView compiled_type(const sv::TypeReference& type) const
    {
        std::set<std::uint32_t> active;
        const auto* current = &type;
        while (current->class_identity.empty() && current->target.target.valid()
            && active.insert(current->target.target.value()).second) {
            const auto definition = imported_.find_type(current->target.target);
            if (!definition || definition->systemverilog == nullptr)
                break;
            current = &definition->systemverilog->base;
        }
        return { nullptr, current, current->class_identity };
    }

    // A typedef or type parameter the enclosing class D inherits, written by
    // its own name `t`, is the member `D::t` (IEEE 1800-2023 8.13, 8.23): the
    // class scope
    // selects it through the base classes, with the specialization each
    // extends clause names (8.25).
    void qualify_inherited_type(frontend::Type& type, const SourceScope& scope) const
    {
        const auto written = frontend::named_type_name(type);
        if (written.scoped() || scope.aliases.contains(written.last()))
            return;
        const auto found = scope.inherited_types.find(written.last());
        if (found == scope.inherited_types.end())
            return;
        frontend::set_named_type(type,
            support::ScopedName { { found->second, written.last() } });
    }

    // Visits every class `declaration` inherits types from: its base classes
    // and, for an interface class, all it extends (IEEE 1800-2023 8.13,
    // 8.26.3). A class that implements an interface class inherits none.
    template<typename Visitor>
    void type_scopes(const frontend::SystemVerilogClassDeclaration& declaration,
        Visitor&& visitor) const
    {
        std::vector<std::string> pending;
        const auto extend = [&](const auto& owner) {
            for (const auto& relation : owner.extended_interfaces)
                pending.push_back(relation.declaration_identity);
            if constexpr (requires { owner.base_declaration_identity; })
                pending.push_back(owner.base_declaration_identity);
            else if (owner.base)
                pending.push_back(owner.base->declaration_identity);
        };
        extend(declaration);
        std::set<std::string> visited;
        while (!pending.empty()) {
            const auto identity = std::move(pending.back());
            pending.pop_back();
            if (identity.empty() || !visited.insert(identity).second)
                continue;
            if (const auto source = source_classes_.find(identity);
                source != source_classes_.end()) {
                visitor(*source->second);
                extend(*source->second);
            } else if (const auto* const found = imported_class(identity)) {
                visitor(*found);
                extend(*found);
            }
        }
    }

    // Enters the typedefs and type parameters `declaration` inherits into its
    // scope.
    void inherit_types(const frontend::SystemVerilogClassDeclaration& declaration,
        SourceScope& scope) const
    {
        if (!declaration.base)
            return;
        type_scopes(declaration, [&](const auto& owner) {
            const auto inherit = [&](const std::string& name) {
                scope.aliases.erase(name);
                scope.inherited_types.insert_or_assign(name, declaration.name);
            };
            for (const auto& parameter : owner.parameters) {
                if constexpr (requires { parameter.type_parameter; }) {
                    if (parameter.type_parameter)
                        inherit(parameter.name);
                } else if (parameter.kind == frontend::ParameterKind::Type) {
                    inherit(parameter.name);
                }
            }
            for (const auto& alias : owner.type_aliases) {
                if constexpr (requires { alias.name; }) {
                    inherit(alias.name);
                } else if (const auto view = imported_.find_declaration(alias);
                    view && view->systemverilog != nullptr) {
                    inherit(view->systemverilog->name);
                }
            }
        });
        for (const auto& nested : declaration.nested_classes)
            scope.inherited_types.erase(nested.name);
    }

    ClassTypeView source_type(frontend::Type& type, const SourceScope& scope)
    {
        for (auto& member : type.packed_members) {
            for (auto& nested : member.nested_types)
                source_type(nested, scope);
        }
        if (type.systemverilog_container) {
            for (auto& element : type.systemverilog_container->element_types)
                source_type(element, scope);
            if (type.systemverilog_container->associative_index_type)
                source_type(*type.systemverilog_container->associative_index_type, scope);
        }
        for (auto& actual : type.systemverilog_class_parameter_actuals) {
            if (actual.type_actual)
                source_type(*actual.type_actual, scope);
            expression(actual.value, scope);
        }
        if (type.packed_range_expression) {
            expression(type.packed_range_expression->left, scope);
            expression(type.packed_range_expression->right, scope);
        }
        // The operand of a type operator (`type(e)`, IEEE 1800-2023 6.23),
        // a foreach loop variable's included (`type` of its position's
        // element, 12.7.3): its names bind as any expression's, so a
        // property of a compiled class (`st.by_enum`) is marked as one
        // (F-K-SV79). The operand is shared and immutable: a bound copy
        // replaces it.
        if (type.systemverilog_type_of) {
            auto operand = std::make_shared<frontend::Expression>(
                *type.systemverilog_type_of);
            expression(*operand, scope);
            type.systemverilog_type_of = std::move(operand);
        }
        if (type.named_type.empty() || type.systemverilog_virtual_interface)
            return { &type, nullptr, type.systemverilog_class_declaration };
        qualify_inherited_type(type, scope);
        const auto written = frontend::named_type_name(type);
        if (const auto alias = written.scoped() ? scope.aliases.end()
                                                : scope.aliases.find(written.last());
            alias != scope.aliases.end()) {
            // The typedef's declaration holds the class's actuals (6.18).
            if (alias->second != &type) {
                frontend::set_class_declaration(type,
                    frontend::class_declaration_path(*alias->second));
                type.systemverilog_through_typedef
                    = !type.systemverilog_class_declaration.empty();
            }
        } else if (const auto* source_declaration = source_class(written, scope)) {
            type.systemverilog_class_name = type.named_type;
            frontend::set_class_declaration(type, source_declaration->identity_path);
        } else if (const auto* class_declaration = named_class(written, scope,
                       type.named_type_span, type.systemverilog_source_order)) {
            type.systemverilog_class_name = type.named_type;
            frontend::set_class_declaration(type, compiled_class_path(*class_declaration));
        } else if (const auto* named = named_declaration(written,
                       scope, type.named_type_span,
                       type.systemverilog_source_order)) {
            if (named->type)
                type.systemverilog_class_declaration = compiled_type(*named->type).identity;
            if (named->declared_type) {
                const auto definition = imported_.find_type(*named->declared_type);
                if (definition && definition->systemverilog != nullptr) {
                    type.systemverilog_class_declaration
                        = compiled_type(definition->systemverilog->base).identity;
                    type.systemverilog_through_typedef
                        = !type.systemverilog_class_declaration.empty();
                }
            }
        }
        return { &type, nullptr, type.systemverilog_class_declaration };
    }

    template<typename Declarations>
    void declarations(Declarations& input, SourceScope& scope)
    {
        for (auto& declaration : input) {
            // A type parameter hides an outer type of its name from here on,
            // its default excepted (IEEE 1800-2023 6.20.3, 23.9).
            if constexpr (requires { declaration.default_type; }) {
                if (declaration.default_type)
                    source_type(*declaration.default_type, scope);
                if (declaration.kind == frontend::ParameterKind::Type)
                    scope.aliases.insert_or_assign(declaration.name, &declaration.type);
            }
            const auto type = source_type(declaration.type, scope);
            scope.objects.insert_or_assign(declaration.name, type);
            if constexpr (requires { declaration.initializer; }) {
                if (declaration.initializer)
                    expression(*declaration.initializer, scope, type);
            }
            if constexpr (requires { declaration.default_value; }) {
                if constexpr (requires { *declaration.default_value; }) {
                    if (declaration.default_value)
                        expression(*declaration.default_value, scope, type);
                } else {
                    expression(declaration.default_value, scope, type);
                }
            }
        }
    }

    template<typename Aliases>
    void aliases(Aliases& input, SourceScope& scope)
    {
        for (auto& alias : input) {
            source_type(alias.type, scope);
            scope.aliases.insert_or_assign(alias.name, &alias.type);
        }
    }

    void collect_class(frontend::SystemVerilogClassDeclaration& declaration,
        const support::ScopedName& prefix)
    {
        declaration.identity_path = prefix.child(declaration.name);
        declaration.canonical_identity = support::spelled(declaration.identity_path);
        source_classes_.emplace(declaration.canonical_identity, &declaration);
        for (auto& nested : declaration.nested_classes)
            collect_class(nested, declaration.identity_path);
    }

    // The classes a source class extends or implements (IEEE 1800-2023
    // 8.13, 8.26): a compiled class, else a source class that leads the
    // chain on to a library class.
    void relate_class(frontend::SystemVerilogClassDeclaration& declaration,
        SourceScope scope)
    {
        scope.class_identity = declaration.canonical_identity;
        scope.class_path = declaration.identity_path;
        const auto relation = [&](frontend::SystemVerilogClassBase& base) {
            const auto written = frontend::class_base_name(base);
            if (const auto* selected = named_class(written, scope, base.span))
                frontend::set_class_base_declaration(
                    base, compiled_class_path(*selected));
            else if (const auto* local = source_class(written, scope);
                local != nullptr && base.declaration_identity.empty())
                frontend::set_class_base_declaration(base, local->identity_path);
        };
        if (declaration.base)
            relation(*declaration.base);
        for (auto& base : declaration.extended_interfaces)
            relation(base);
        for (auto& base : declaration.implemented_interfaces)
            relation(base);
        for (auto& nested : declaration.nested_classes)
            relate_class(nested, scope);
    }

    void prepare_class(frontend::SystemVerilogClassDeclaration& declaration,
        SourceScope scope)
    {
        scope.class_identity = declaration.canonical_identity;
        scope.class_path = declaration.identity_path;
        const auto relation = [&](frontend::SystemVerilogClassBase& base) {
            for (auto& actual : base.parameter_actuals) {
                if (actual.type_actual)
                    source_type(*actual.type_actual, scope);
                expression(actual.value, scope);
            }
        };
        if (declaration.base)
            relation(*declaration.base);
        for (auto& base : declaration.extended_interfaces)
            relation(base);
        for (auto& base : declaration.implemented_interfaces)
            relation(base);
        inherit_types(declaration, scope);
        declarations(declaration.parameters, scope);
        aliases(declaration.type_aliases, scope);
        for (auto& property : declaration.properties) {
            auto& input = property.declaration;
            const auto type = source_type(input.type, scope);
            scope.objects.insert_or_assign(input.name, type);
            if (input.initializer)
                expression(*input.initializer, scope, type);
        }
        for (auto& method : declaration.methods)
            callable(method, scope);
        for (auto& inner : declaration.nested_classes)
            prepare_class(inner, scope);
    }

    template<typename Callable>
    void callable(Callable& input, SourceScope scope)
    {
        ClassTypeView result;
        if constexpr (requires { input.return_type; })
            result = source_type(input.return_type, scope);
        declarations(input.arguments, scope);
        if constexpr (requires { input.constants; })
            declarations(input.constants, scope);
        aliases(input.type_aliases, scope);
        declarations(input.variables, scope);
        if constexpr (requires { input.functions; }) {
            for (auto& function : input.functions)
                callable(function, scope);
        }
        statements(input.statements, scope, result);
    }

    void prepare_process(frontend::Process& process, SourceScope scope)
    {
        declarations(process.constants, scope);
        aliases(process.type_aliases, scope);
        declarations(process.variables, scope);
        for (auto& function : process.functions)
            callable(function, scope);
        for (auto& event : process.sensitivities)
            sensitivity(event, scope);
        statements(process.statements, scope);
    }

    void generate(frontend::GenerateRegion& region, const SourceScope& scope)
    {
        expression(region.initial, scope);
        expression(region.condition, scope);
        expression(region.iteration, scope);
        generate_body(region.then_body, scope);
        generate_body(region.else_body, scope);
        for (auto& alternative : region.alternatives) {
            for (auto& choice : alternative.choices) {
                expression(choice.left, scope);
                if (choice.right)
                    expression(*choice.right, scope);
            }
            generate_body(alternative.body, scope);
        }
    }

    void generate_body(frontend::GenerateBody& body, SourceScope scope)
    {
        declarations(body.constants, scope);
        aliases(body.type_aliases, scope);
        declarations(body.signals, scope);
        declarations(body.variables, scope);
        for (auto& function : body.functions)
            callable(function, scope);
        for (auto& task : body.tasks)
            callable(task, scope);
        for (auto& declaration : body.systemverilog_classes)
            prepare_class(declaration, scope);
        for (auto& process : body.processes)
            prepare_process(process, scope);
        statements(body.concurrent_statements, scope);
        for (auto& region : body.generate_regions)
            generate(region, scope);
    }

    template<typename Visitor>
    void class_chain(std::string identity, Visitor&& visitor) const
    {
        std::set<std::string> visited;
        while (!identity.empty() && visited.insert(identity).second) {
            const auto source = source_classes_.find(identity);
            if (source != source_classes_.end()) {
                if (!visitor(*source->second))
                    return;
                identity = source->second->base
                    ? source->second->base->declaration_identity : std::string { };
                continue;
            }
            const auto* const found = imported_class(identity);
            if (found == nullptr || !visitor(*found))
                return;
            identity = found->base_declaration_identity;
        }
    }

    // The recorded role (support::UvmRole) of the class `identity` names,
    // a class of this source or of the imported design.
    support::UvmRole class_role(std::string_view identity) const
    {
        auto role = support::UvmRole::none;
        class_chain(std::string { identity }, [&](const auto& owner) {
            role = owner.uvm_role;
            return false;
        });
        return role;
    }

    const sv::ClassProperty* property(std::string_view identity,
        std::string_view name) const
    {
        const sv::ClassProperty* result { };
        class_chain(std::string { identity }, [&](const auto& owner) {
            for (const auto& item : owner.properties) {
                if constexpr (requires { item.canonical_identity; }) {
                    if (item.name == name) {
                        result = &item;
                        return false;
                    }
                } else if (item.declaration.name == name) {
                    return false;
                }
            }
            return true;
        });
        return result;
    }

    // The declared class type of a property of a class being compiled; its
    // access stays for the frontend to bind, but a library class it names
    // binds the members selected through it (`m.ap.connect(...)`).
    ClassTypeView source_property(std::string_view identity, std::string_view name,
        const SourceScope& scope)
    {
        const frontend::Type* type { };
        class_chain(std::string { identity }, [&](const auto& owner) {
            for (const auto& item : owner.properties) {
                if constexpr (requires { item.canonical_identity; }) {
                    if (item.name == name)
                        return false;
                } else if (item.declaration.name == name) {
                    type = &item.declaration.type;
                    return false;
                }
            }
            return true;
        });
        if (type == nullptr)
            return { };
        auto declaration = type->systemverilog_class_declaration;
        if (declaration.empty() && !type->named_type.empty()) {
            const auto written = frontend::named_type_name(*type);
            if (const auto* local = source_class(written, scope))
                declaration = local->canonical_identity;
            else if (const auto* compiled = named_class(written, scope, type->named_type_span))
                declaration = compiled->canonical_identity;
        }
        return { type, nullptr, std::move(declaration) };
    }

    // Whether `h.name` without parentheses calls the method `name` of a
    // compiled class (IEEE 1800-2023 13.5.5): the nearest member of that
    // name is a method.
    bool calls_without_arguments(
        const std::string_view identity, const std::string_view name) const
    {
        bool called { };
        class_chain(std::string { identity }, [&](const auto& owner) {
            for (const auto& item : owner.properties) {
                if constexpr (requires { item.canonical_identity; }) {
                    if (item.name == name)
                        return false;
                } else if (item.declaration.name == name) {
                    return false;
                }
            }
            for (const auto& item : owner.methods) {
                if (item.name == name) {
                    if constexpr (requires { item.declaration; })
                        called = true;
                    return false;
                }
            }
            return true;
        });
        return called;
    }

    const sv::ClassMethod* method(std::string_view identity,
        std::string_view name) const
    {
        const sv::ClassMethod* result { };
        class_chain(std::string { identity }, [&](const auto& owner) {
            for (const auto& item : owner.methods) {
                if (item.name != name)
                    continue;
                if constexpr (requires { item.declaration; })
                    result = &item;
                return false;
            }
            return true;
        });
        return result;
    }

    bool accessible(sv::ClassVisibility visibility, std::string_view owner,
        const SourceScope& scope, const frontend::SourceSpan& source)
    {
        if (visibility == sv::ClassVisibility::public_access
            || scope.class_identity == owner)
            return true;
        bool derived { };
        if (visibility == sv::ClassVisibility::protected_access) {
            class_chain(scope.class_identity, [&](const auto& declaration) {
                derived = declaration.canonical_identity == owner;
                return !derived;
            });
        }
        if (!derived)
            error("FSIM-SV-CLASS-021", "compiled class member is not visible in this scope", source);
        return derived;
    }

    static void annotate(frontend::Expression& output, const ClassTypeView& type)
    {
        if (!type.identity.empty())
            output.nominal_type = type.identity;
        if (type.compiled != nullptr) {
            output.call_result_width = type.compiled->executable_width.value_or(0U);
            output.call_result_signed = type.compiled->signed_value;
            output.call_result_domain = type.compiled->value_form == sv::TypeForm::string
                ? frontend::ValueDomain::String
                : type.compiled->four_state ? frontend::ValueDomain::Logic4
                                           : frontend::ValueDomain::Bit2;
        }
    }

    bool validate_call(const sv::ClassMethod& method, std::size_t count,
        const frontend::SourceSpan& source)
    {
        const auto declaration = imported_.find_declaration(method.declaration);
        if (!declaration || declaration->systemverilog == nullptr
            || !declaration->systemverilog->callable)
            return false;
        const auto& profile = *declaration->systemverilog->callable;
        std::size_t required { };
        for (const auto formal : profile.formals) {
            const auto parameter = imported_.find_declaration(formal);
            if (parameter && parameter->systemverilog != nullptr
                && !parameter->systemverilog->initializer)
                ++required;
        }
        if (count >= required && count <= profile.formals.size())
            return true;
        error("FSIM-SV-CLASS-013", "compiled method '" + method.canonical_identity
            + "' has no matching argument profile", source);
        return false;
    }

    // A uvm_config_db or uvm_resource_db method of the UVM library runs on
    // the native UVM database, keyed by the selection's value type.
    // The package-level report functions (`uvm_info` outside a component)
    // report through the native report server for the root (IEEE
    // 1800.2-2020 F.3.2.3).
    std::string uvm_report_intrinsic(const support::ScopedName& name,
        const SourceScope& scope, const frontend::SourceSpan& source)
    {
        if (name.empty())
            return { };
        // A method of the enclosing class of that name is the one called.
        if (!name.scoped()
            && !scope.class_identity.empty()
            && method(scope.class_identity, name.last()) != nullptr)
            return { };
        const auto* declaration = named_declaration(name, scope, source);
        if (declaration == nullptr || !declaration->callable)
            return { };
        switch (declaration->uvm_role) {
        case support::UvmRole::report_enabled:
            return "@uvm-report-enabled";
        case support::UvmRole::report_info:
            return "@uvm-report-info";
        case support::UvmRole::report_warning:
            return "@uvm-report-warning";
        case support::UvmRole::report_error:
            return "@uvm-report-error";
        case support::UvmRole::report_fatal:
            return "@uvm-report-fatal";
        case support::UvmRole::get_report_object:
            return "@uvm-report-object";
        default:
            return { };
        }
    }

    // `uvm_root::get()` and the other getters of the library's singletons
    // answer the native services' one object of the class.
    static std::string uvm_singleton_intrinsic(
        const sv::ClassDeclaration& owner, const std::string_view member)
    {
        const auto found = std::ranges::find(
            owner.methods, member, &sv::ClassMethod::name);
        if (found == owner.methods.end()
            || found->uvm_role != support::UvmRole::singleton_get)
            return { };
        return "@uvm-singleton:" + owner.canonical_identity;
    }

    std::string uvm_database_intrinsic(const sv::ClassDeclaration& owner,
        std::string_view member, const frontend::Type* selection,
        const SourceScope& scope, const frontend::SourceSpan& source)
    {
        if (selection == nullptr
            || selection->systemverilog_class_parameter_actuals.empty())
            return { };
        std::string_view family;
        if (owner.uvm_role == support::UvmRole::config_db)
            family = "config";
        else if (owner.uvm_role == support::UvmRole::resource_db)
            family = "resource";
        else
            return { };
        // The database method by its recorded role; the service names it.
        const auto found = std::ranges::find(
            owner.methods, member, &sv::ClassMethod::name);
        if (found == owner.methods.end())
            return { };
        switch (found->uvm_role) {
        case support::UvmRole::database_set:
            member = "set";
            break;
        case support::UvmRole::database_get:
            member = "get";
            break;
        case support::UvmRole::database_exists:
            member = "exists";
            break;
        case support::UvmRole::database_read_by_name:
            member = "read_by_name";
            break;
        case support::UvmRole::database_write_by_name:
            member = "write_by_name";
            break;
        default:
            return { };
        }
        const auto& actual = selection->systemverilog_class_parameter_actuals.front();
        const auto named = [&](const support::ScopedName& written) {
            if (const auto* compiled = named_class(written, scope, source))
                return "class:" + compiled->canonical_identity;
            if (const auto* local = source_class(written, scope))
                return "class:" + local->canonical_identity;
            return "packed:" + support::spelled(written);
        };
        std::string type;
        if (actual.type_actual) {
            const auto& selected = *actual.type_actual;
            const auto spelling = selected.named_type.empty()
                ? selected.spelling : selected.named_type;
            if (selected.systemverilog_virtual_interface)
                type = "vif:" + spelling + ":64";
            else if (selected.named_type.empty()
                && selected.systemverilog_builtin
                    == support::SystemVerilogBuiltinType::string)
                type = "string";
            else
                type = named(selected.named_type.empty()
                        ? support::scoped_name(selected.spelling)
                        : frontend::named_type_name(selected));
        } else if (actual.value.kind == frontend::ExpressionKind::Identifier) {
            type = named(frontend::expression_scope_path(actual.value));
        } else {
            return { };
        }
        return "@uvm-" + std::string { family } + "-db-" + std::string { member }
            + ":" + type;
    }

    ClassTypeView method_result(const sv::ClassMethod& method) const
    {
        const auto declaration = imported_.find_declaration(method.declaration);
        if (!declaration || declaration->systemverilog == nullptr
            || !declaration->systemverilog->callable)
            return { };
        return compiled_type(declaration->systemverilog->callable->return_type);
    }

    // Whether `type`, declared by a member of class `owner_identity`, is a
    // type parameter of that class, or a name selected through one.
    bool names_type_parameter(const ClassTypeView& type,
        const std::string_view owner_identity) const
    {
        if (type.compiled == nullptr || !type.identity.empty()
            || type.compiled->container_form || !type.compiled->names_type())
            return false;
        if (type.compiled->qualifier.type_parameter)
            return true;
        const auto written = sv::type_target_path(*type.compiled);
        const auto* owner = imported_class(std::string { owner_identity });
        return owner != nullptr && !written.empty() && !written.scoped()
            && std::ranges::any_of(owner->parameters,
                [&](const sv::ClassParameter& parameter) {
                    return parameter.type_parameter
                        && parameter.name == written.last();
                });
    }

    // Selects `member` of a value only a specialization types, as the
    // source resolver marks one (8.25).
    static ClassTypeView bind_dependent_member(frontend::Expression& output,
        frontend::Expression receiver, std::string member)
    {
        output.kind = frontend::ExpressionKind::Call;
        mark_expression(output, support::ExpressionMarker::sv_dependent_select,
            std::move(member));
        output.operands.clear();
        output.operands.push_back(std::move(receiver));
        ClassTypeView result;
        result.dependent = true;
        return result;
    }

    ClassTypeView bind_property(frontend::Expression& output,
        frontend::Expression receiver, const ClassTypeView& receiver_type,
        std::string_view name, const SourceScope& scope, bool static_access)
    {
        const auto* selected = property(receiver_type.identity, name);
        if (selected == nullptr)
            return { };
        if (!accessible(selected->visibility, selected->owner_identity, scope, output.span))
            return { };
        if (static_access && !selected->static_storage) {
            error("FSIM-SV-CLASS-012", "instance property requires a class receiver", output.span);
            return { };
        }
        output.kind = frontend::ExpressionKind::Call;
        // A property of an array, queue or associative array type is a
        // container property, marked as the source resolver marks one of a
        // class of the source set (IEEE 1800-2023 7.4, 7.8, 7.10, 8.9;
        // F-K-SV45).
        const bool container = selected->type.container_form.has_value();
        mark_expression(output,
            selected->static_storage
                ? container
                    ? support::ExpressionMarker::sv_static_container_property
                    : support::ExpressionMarker::sv_static_property
                : container ? support::ExpressionMarker::sv_container_property
                            : support::ExpressionMarker::sv_property,
            selected->canonical_identity,
            selected->owner_identity);
        output.operands.clear();
        if (!selected->static_storage || !static_access) {
            output.operands.push_back(std::move(receiver));
            if (selected->static_storage)
                frontend::keep_systemverilog_static_receiver(output);
        }
        auto result = compiled_type(selected->type);
        result.dependent = names_type_parameter(result, selected->owner_identity);
        annotate(output, result);
        return result;
    }

    ClassTypeView bind_method(frontend::Expression& output,
        const ClassTypeView& receiver, std::string_view name,
        const SourceScope& scope, bool static_access)
    {
        const auto* selected = method(receiver.identity, name);
        if (selected == nullptr)
            return { };
        if (!accessible(selected->visibility, selected->owner_identity, scope, output.span))
            return { };
        if (static_access && !selected->static_method) {
            error("FSIM-SV-CLASS-013", "instance method requires a class receiver", output.span);
            return { };
        }
        const auto receiver_count = static_access ? 0U : 1U;
        if (!validate_call(*selected, output.operands.size() - receiver_count, output.span))
            return { };
        // `super.m()` names the base class method itself and is not a
        // virtual call (IEEE 1800-2023 8.15); the source-level resolver marks
        // it the same way when the base class is in the same source.
        const bool base_call = !static_access && !selected->static_method
            && !output.operands.empty()
            && output.operands.front().kind
                == frontend::ExpressionKind::Identifier
            && output.operands.front().text == "super";
        mark_expression(output,
            selected->static_method
                ? support::ExpressionMarker::sv_static_method
                : base_call ? support::ExpressionMarker::sv_base_method
                            : support::ExpressionMarker::sv_method,
            selected->canonical_identity,
            selected->owner_identity);
        if (selected->static_method && !static_access)
            frontend::keep_systemverilog_static_receiver(output);
        auto result = method_result(*selected);
        result.dependent = names_type_parameter(result, selected->owner_identity);
        annotate(output, result);
        return result;
    }

    // An event control on a property of an object of a compiled class, or on
    // a static property of one, is an event expression, as the source
    // resolver makes one of a class of the source set (IEEE 1800-2023
    // 9.4.2); an event property and a virtual interface member stay direct
    // controls.
    void sensitivity(frontend::Sensitivity& input, const SourceScope& scope)
    {
        if (!input.expression.valid() && !input.signal.empty()
            && input.signal != "*" && input.signal.front() != '\\') {
            frontend::Expression member { frontend::ExpressionKind::Identifier,
                input.signal, { }, input.span };
            member.systemverilog_source_order = input.systemverilog_source_order;
            member.name_components = input.signal_components;
            auto bound = member;
            const auto type = expression(bound, scope);
            if ((bound.marker == support::ExpressionMarker::sv_property
                    || bound.marker
                        == support::ExpressionMarker::sv_static_property)
                && type.compiled != nullptr
                && type.compiled->builtin
                    != support::SystemVerilogBuiltinType::event
                && !type.compiled->virtual_interface) {
                input.expression = std::move(member);
                input.signal.clear();
                input.signal_components = { };
            }
        }
        expression(input.expression, scope);
        if (input.guard)
            expression(*input.guard, scope);
    }

    ClassTypeView expression(frontend::Expression& input, const SourceScope& scope,
        const ClassTypeView& expected = { })
    {
        if (!input.valid())
            return { };
        if (input.marker == support::ExpressionMarker::sv_new
            && !expected.identity.empty()) {
            if (const auto* owner = imported_class(expected.identity)) {
                if (owner->virtual_class || owner->interface_class)
                    error("FSIM-SV-CLASS-014", "cannot construct a virtual or interface class", input.span);
                if (const auto* selected = method(owner->canonical_identity, "new")) {
                    (void)accessible(selected->visibility, selected->owner_identity,
                        scope, input.span);
                    (void)validate_call(*selected, input.operands.size(), input.span);
                } else if (!input.operands.empty()) {
                    error("FSIM-SV-CLASS-013", "implicit class constructor takes no arguments", input.span);
                }
                mark_expression(input,
                    support::ExpressionMarker::sv_new_constructor,
                    owner->canonical_identity,
                    owner->canonical_identity);
                input.nominal_type = owner->canonical_identity;
                for (auto& operand : input.operands)
                    expression(operand, scope);
                return expected;
            }
        }
        if (input.kind == frontend::ExpressionKind::Identifier) {
            if (const auto object = scope.objects.find(input.text);
                object != scope.objects.end()) {
                annotate(input, object->second);
                return object->second;
            }
            if (input.text == "this")
                return { nullptr, nullptr, scope.class_identity };
            if (input.text == "super") {
                if (const auto owner = source_classes_.find(scope.class_identity);
                    owner != source_classes_.end() && owner->second->base)
                    return { nullptr, nullptr, owner->second->base->declaration_identity };
            }
            const auto dot = input.text.rfind('.');
            if (dot != std::string::npos) {
                // Split the locally parsed selected name, preserving its source
                // span. No syntax is manufactured from a compiled declaration.
                frontend::Expression receiver { frontend::ExpressionKind::Identifier,
                    input.text.substr(0, dot), { }, input.span };
                // Its identifiers are the name's but the last member.
                if (const auto& components = input.name_components;
                    components.size() >= 3U && !components.back().scoped)
                    receiver.name_components.assign(
                        components.begin(), std::prev(components.end()));
                const auto type = expression(receiver, scope);
                if (!type.identity.empty()) {
                    const auto member = input.text.substr(dot + 1U);
                    if (property(type.identity, member) == nullptr) {
                        if (calls_without_arguments(type.identity, member)) {
                            input.kind = frontend::ExpressionKind::Call;
                            input.text = "." + member;
                            input.name_components.clear();
                            input.operands = { std::move(receiver) };
                            return bind_method(input, type, member, scope, false);
                        }
                        return source_property(type.identity, member, scope);
                    }
                    return bind_property(input, std::move(receiver), type, member, scope, false);
                }
                if (type.dependent)
                    return bind_dependent_member(
                        input, std::move(receiver), input.text.substr(dot + 1U));
            }
            if (const auto written = frontend::expression_scope_path(input);
                written.scoped()
                && input.name_components.size() == written.size()) {
                // `C#(8)::p` is the static property of that specialization,
                // and `typedef C#(8) T; T::p` the same one (IEEE 1800-2023
                // 6.18, 8.23, 8.25.1).
                const auto owner_name = written.qualifier();
                const auto* const specialization
                    = chain_first_specialization(input.systemverilog_class_selection);
                if (selects_through_specialization(written,
                        input.systemverilog_class_selection, specialization)) {
                    input.systemverilog_class_owner = written_specialization(
                        *specialization, scope, input.span);
                    return { };
                }
                ClassOwnerSelection owner_selection;
                const auto* owner = named_class(specialization != nullptr
                        ? frontend::named_type_name(*specialization) : owner_name,
                    scope, input.span);
                if (owner != nullptr && specialization != nullptr) {
                    owner_selection = frontend::systemverilog_class_scope_owner(
                        *input.systemverilog_class_selection, compiled_class_path(*owner));
                } else if (owner == nullptr && specialization == nullptr) {
                    owner = typedef_class(owner_name, scope, input.span, &owner_selection);
                    if (owner == nullptr) {
                        const auto [aliased, type] = source_typedef_class(owner_name, scope, input.span);
                        owner = aliased;
                        if (owner != nullptr)
                            owner_selection = ClassOwnerSelection { std::shared_ptr<void> { }, type };
                    }
                }
                if (owner != nullptr) {
                    const auto member = written.last();
                    auto result = bind_property(input, { },
                        { nullptr, nullptr, owner->canonical_identity }, member, scope, true);
                    if (result.compiled != nullptr && owner_selection)
                        input.systemverilog_class_owner = std::move(owner_selection);
                    return result;
                }
            }
            if (!scope.class_identity.empty()) {
                frontend::Expression receiver { frontend::ExpressionKind::Identifier,
                    "this", { }, input.span };
                const auto member = input.text;
                auto result = bind_property(input, std::move(receiver),
                    { nullptr, nullptr, scope.class_identity }, member, scope, false);
                if (result.compiled != nullptr)
                    return result;
            }
            // A package of the source set replaces a compiled one of its name.
            // A name with members selected after it (`p::o.m`) is not
            // one package object.
            if (input.name_components.size() <= 1U
                || input.name_components.size()
                    == frontend::expression_scope_path(input).size()) {
                const auto written = frontend::expression_scope_path(input);
                if (const auto* type = source_package_object(written, scope))
                    return { type, nullptr, type->systemverilog_class_declaration };
                if (const auto* declaration = named_declaration(written, scope, input.span)) {
                    if (declaration->type)
                        return compiled_type(*declaration->type);
                }
            }
            return { };
        }
        std::vector<ClassTypeView> operands;
        for (auto& operand : input.operands)
            operands.push_back(expression(operand, scope));
        // An element of an array, queue or associative array of class handles
        // (`q[i]`, IEEE 1800-2023 7.4, 7.10, 7.8) is an object of the class
        // the container declares, so a method selected through it binds like
        // one selected through a handle (`q[i].get_full_name()`).
        if (input.kind == frontend::ExpressionKind::Index
            && operands.size() == 2U) {
            const auto& base = operands.front();
            // An element of an instance container property of a compiled
            // class (`obj.v[i]`) is the indexed property, as the source
            // resolver marks one (IEEE 1800-2023 7.4, 8.9; F-K-SV45).
            if (auto& property = input.operands.front();
                property.kind == frontend::ExpressionKind::Call
                && property.marker == support::ExpressionMarker::sv_container_property
                && property.operands.size() == 1U && input.text == "index"
                && base.compiled != nullptr) {
                auto element = base.compiled->container_element_types.size() == 1U
                    ? compiled_type(base.compiled->container_element_types.front())
                    : ClassTypeView { nullptr, nullptr, base.compiled->class_identity };
                element.dependent
                    = names_type_parameter(element, property.marker_owner);
                auto argument = property.marker_argument;
                auto receiver = std::move(property.operands.front());
                auto index = std::move(input.operands[1]);
                input.kind = frontend::ExpressionKind::Call;
                mark_expression(input, support::ExpressionMarker::sv_container_index,
                    std::move(argument));
                input.operands.clear();
                input.operands.push_back(std::move(receiver));
                input.operands.push_back(std::move(index));
                annotate(input, element);
                return element;
            }
            if (!base.identity.empty() && base.source != nullptr
                && base.source->systemverilog_container)
                return { nullptr, nullptr, base.identity };
            const auto& container = input.operands.front();
            if (container.kind == frontend::ExpressionKind::Identifier
                && !scope.class_identity.empty()
                && !scope.objects.contains(container.text)) {
                const auto declared = source_property(
                    scope.class_identity, container.text, scope);
                if (!declared.identity.empty() && declared.source != nullptr
                    && declared.source->systemverilog_container)
                    return { nullptr, nullptr, declared.identity };
            }
            return { };
        }
        if (input.kind != frontend::ExpressionKind::Call)
            return { };
        // A built-in method of an instance container property of a compiled
        // class (`obj.q.size()`) is the property's container method, as the
        // source resolver marks one (IEEE 1800-2023 7.5.1, 7.10.2, 7.12;
        // F-K-SV45).
        if (input.text.starts_with('.') && !input.operands.empty()
            && input.operands.front().kind == frontend::ExpressionKind::Call
            && input.operands.front().marker
                == support::ExpressionMarker::sv_container_property
            && input.operands.front().operands.size() == 1U
            && operands.front().compiled != nullptr) {
            const std::string method = input.text.substr(1U);
            const auto builtin = support::builtin_method_named(method);
            const auto marker = frontend::systemverilog_container_method_marker(builtin);
            const auto* compiled = operands.front().compiled;
            auto argument = input.operands.front().marker_argument;
            auto receiver = std::move(input.operands.front().operands.front());
            input.operands.front() = std::move(receiver);
            mark_expression(input, marker, std::move(argument));
            if (marker == support::ExpressionMarker::sv_container_push_back
                || marker == support::ExpressionMarker::sv_container_method)
                input.text = method;
            input.builtin_method = builtin;
            if (marker == support::ExpressionMarker::sv_container_pop_front
                || marker == support::ExpressionMarker::sv_container_pop_back) {
                const auto element = compiled->container_element_types.size() == 1U
                    ? compiled_type(compiled->container_element_types.front())
                    : ClassTypeView { nullptr, nullptr, compiled->class_identity };
                annotate(input, element);
                return element;
            }
            return { };
        }
        if (input.text.starts_with('.') && !operands.empty()
            && !operands.front().identity.empty()) {
            const auto member = input.text.substr(1U);
            return bind_method(input, operands.front(), member, scope, false);
        }
        if (input.marker == support::ExpressionMarker::sv_select
            && operands.size() == 1U && operands.front().dependent)
            return bind_dependent_member(
                input, std::move(input.operands.front()), input.marker_argument);
        if (input.marker == support::ExpressionMarker::sv_select
            && operands.size() == 1U && !operands.front().identity.empty()) {
            const auto member = input.marker_argument;
            if (property(operands.front().identity, member) == nullptr) {
                if (calls_without_arguments(operands.front().identity, member))
                    return bind_method(input, operands.front(), member, scope, false);
                return source_property(operands.front().identity, member, scope);
            }
            auto receiver = input.operands.front();
            return bind_property(input, std::move(receiver), operands.front(), member, scope, false);
        }
        const auto written = frontend::expression_scope_path(input);
        // `X::type_id::create(name, parent)` creates an X through the factory
        // registry the UVM utility macros declare (IEEE 1800.2-2020 8.2.4):
        // X is a class, a specialization or a typedef of either, whose
        // `type_id` typedef denotes a registry class of the verified UVM
        // library. Any other `type_id` is an ordinary class member.
        if (const auto registered = registry_call(
                written, input.systemverilog_class_selection, scope, input.span)) {
            // The registry's `get` answers its one registry object, the
            // class's type wrapper (IEEE 1800.2-2020 8.2.4.2.1).
            const bool get = registered->role == support::UvmRole::registry_get;
            if (get && !input.operands.empty())
                return { };
            mark_expression(input, support::ExpressionMarker::sv_static_method,
                (get ? "@uvm-registry-get:" : "@uvm-registry-create:")
                    + registered->canonical);
            input.systemverilog_class_owner = registered->owner;
            input.call_result_width = 64U;
            input.call_result_signed = false;
            input.call_result_domain = frontend::ValueDomain::Bit2;
            return { nullptr, nullptr, get ? registered->registry : registered->canonical };
        }
        if (written.scoped()) {
            // `C#(...)::m(...)` selects a specialization of class C (8.25.1).
            const auto owner_name = written.qualifier();
            const auto& member = written.last();
            const auto* const specialization
                = chain_first_specialization(input.systemverilog_class_selection);
            if (selects_through_specialization(written,
                    input.systemverilog_class_selection, specialization)) {
                // The lowering selects the typedef's class and its method in
                // the specialization written here (8.23, 8.25.1).
                input.systemverilog_class_owner = written_specialization(
                    *specialization, scope, input.span);
                return { };
            }
            if (const auto* owner = named_class(specialization != nullptr
                        ? frontend::named_type_name(*specialization) : owner_name,
                    scope, input.span)) {
                if (specialization != nullptr) {
                    if (auto intrinsic = uvm_database_intrinsic(*owner, member,
                            input.systemverilog_class_selection.get(), scope, input.span);
                        !intrinsic.empty()) {
                        mark_expression(input,
                            support::ExpressionMarker::sv_static_method,
                            std::move(intrinsic));
                        input.call_result_width = member == "set" ? 0U : 1U;
                        input.call_result_signed = false;
                        input.call_result_domain = frontend::ValueDomain::Bit2;
                        return { };
                    }
                }
                if (specialization == nullptr && input.operands.empty()) {
                    if (auto singleton = uvm_singleton_intrinsic(*owner, member);
                        !singleton.empty()) {
                        const auto* selected = method(owner->canonical_identity, member);
                        mark_expression(input,
                            support::ExpressionMarker::sv_static_method,
                            std::move(singleton));
                        input.call_result_width = 64U;
                        input.call_result_signed = false;
                        input.call_result_domain = frontend::ValueDomain::Bit2;
                        return selected != nullptr ? method_result(*selected)
                                                   : ClassTypeView { };
                    }
                }
                if (specialization != nullptr
                    && registry_get(input, *owner, member,
                        frontend::systemverilog_class_scope_owner(
                            *input.systemverilog_class_selection,
                            compiled_class_path(*owner))))
                    return { nullptr, nullptr, owner->canonical_identity };
                auto result = bind_method(input, { nullptr, nullptr, owner->canonical_identity },
                    member, scope, true);
                if (specialization != nullptr) {
                    input.systemverilog_class_owner = frontend::systemverilog_class_scope_owner(
                        *input.systemverilog_class_selection, compiled_class_path(*owner));
                }
                return result;
            }
            // `typedef C#(4) T; T::f()` selects C#(4) (8.23, 8.25.1).
            if (ClassOwnerSelection aliased_selection;
                const auto* aliased = specialization != nullptr ? nullptr
                    : typedef_class(owner_name, scope, input.span, &aliased_selection)) {
                if (registry_get(input, *aliased, member, aliased_selection))
                    return { nullptr, nullptr, aliased->canonical_identity };
                auto result = bind_method(input, { nullptr, nullptr, aliased->canonical_identity },
                    member, scope, true);
                input.systemverilog_class_owner = std::move(aliased_selection);
                return result;
            }
            // A typedef of the source naming a library class (F-K-SV40).
            if (const auto [aliased, type] = specialization != nullptr
                    ? std::pair<const sv::ClassDeclaration*, const frontend::Type*> { }
                    : source_typedef_class(owner_name, scope, input.span);
                aliased != nullptr) {
                ClassOwnerSelection aliased_selection { std::shared_ptr<void> { }, type };
                if (registry_get(input, *aliased, member, aliased_selection))
                    return { nullptr, nullptr, aliased->canonical_identity };
                auto result = bind_method(input, { nullptr, nullptr, aliased->canonical_identity },
                    member, scope, true);
                input.systemverilog_class_owner = std::move(aliased_selection);
                return result;
            }
            // `type_id::get()` in a class whose typedef `type_id` names a
            // registry specialization of the library (IEEE 1800.2-2020
            // 8.2.4.2.1, B.2.1); the alias's type is carried without a copy,
            // the parsed design that owns it outliving the call.
            if (const auto alias = owner_name.scoped() ? scope.aliases.end()
                                                       : scope.aliases.find(owner_name.last());
                alias != scope.aliases.end()
                && library_registry(alias->second->systemverilog_class_declaration)) {
                if (const auto* registry = imported_class(
                        alias->second->systemverilog_class_declaration);
                    registry != nullptr
                    && registry_get(input, *registry, member,
                        ClassOwnerSelection { std::shared_ptr<void> { }, alias->second }))
                    return { nullptr, nullptr, registry->canonical_identity };
            }
        }
        if (!scope.class_identity.empty()
            && input.marker == support::ExpressionMarker::none) {
            if (const auto* selected = method(scope.class_identity, input.text)) {
                const auto member = input.text;
                if (!selected->static_method) {
                    frontend::Expression receiver { frontend::ExpressionKind::Identifier,
                        "this", { }, input.span };
                    receiver.nominal_type = scope.class_identity;
                    input.operands.insert(input.operands.begin(), std::move(receiver));
                    input.call_argument_names.insert(input.call_argument_names.begin(), std::string { });
                }
                return bind_method(input, { nullptr, nullptr, scope.class_identity },
                    member, scope, selected->static_method);
            }
        }
        if (auto intrinsic = uvm_report_intrinsic(written, scope, input.span);
            !intrinsic.empty()) {
            const bool query = intrinsic == "@uvm-report-enabled";
            const bool object = intrinsic == "@uvm-report-object";
            // The root's report object keeps its library type, so the
            // report macros call its methods.
            ClassTypeView result;
            if (object) {
                if (const auto* declaration = named_declaration(written, scope, input.span))
                    result = compiled_type(declaration->callable->return_type);
            }
            mark_expression(input, support::ExpressionMarker::sv_static_method,
                std::move(intrinsic));
            input.call_result_width = query ? 32U : object ? 64U : 0U;
            input.call_result_signed = query;
            input.call_result_domain = frontend::ValueDomain::Bit2;
            return result;
        }
        if (const auto* declaration = named_declaration(written, scope, input.span)) {
            if (declaration->callable)
                return compiled_type(declaration->callable->return_type);
        }
        return { };
    }

    void task(frontend::Statement& input, const SourceScope& scope)
    {
        const auto dot = input.task_name.rfind('.');
        const auto written = task_name_path(input);
        const sv::ClassMethod* selected { };
        frontend::Expression receiver;
        bool static_access = dot == std::string::npos;
        if (!static_access) {
            receiver = { frontend::ExpressionKind::Identifier,
                input.task_name.substr(0, dot), { }, input.span };
            // Its identifiers are the name's but the last member.
            if (const auto& components = input.task_name_components;
                components.size() >= 3U && !components.back().scoped)
                receiver.name_components.assign(
                    components.begin(), std::prev(components.end()));
            const auto type = expression(receiver, scope);
            if (!type.identity.empty())
                selected = method(type.identity, std::string_view { input.task_name }.substr(dot + 1U));
            else if (type.dependent) {
                // Each specialization binds the method (8.25), as the source
                // resolver marks such a call.
                mark_task(input, support::ExpressionMarker::sv_dependent_method,
                    input.task_name.substr(dot + 1U));
                for (auto& argument : input.task_arguments)
                    expression(argument, scope);
                input.task_arguments.insert(
                    input.task_arguments.begin(), std::move(receiver));
                input.task_argument_names.insert(
                    input.task_argument_names.begin(), std::string { });
                return;
            }
        } else if (const auto registered = registry_call(written,
                       input.systemverilog_task_class_selection, scope, input.span);
                   registered && registered->role == support::UvmRole::registry_create) {
            // `C#(3)::type_id::create(...);` discards the created handle
            // and lowers as the expression form does, keeping the
            // specialization the type expression denotes (IEEE 1800-2023
            // 8.25, 6.22.1; IEEE 1800.2-2020 8.2.4.2).
            frontend::Expression call { frontend::ExpressionKind::Call,
                input.task_name, { }, input.span };
            call.name_components.assign(input.task_name_components.begin(),
                input.task_name_components.end());
            for (const auto& argument : input.task_arguments)
                call.operands.push_back(argument);
            for (const auto& name : input.task_argument_names)
                call.call_argument_names.push_back(name);
            call.systemverilog_source_order = input.systemverilog_source_order;
            call.systemverilog_class_selection
                = input.systemverilog_task_class_selection;
            (void)expression(call, scope);
            if (call.marker == support::ExpressionMarker::sv_static_method
                && call.marker_argument.starts_with("@uvm-registry-create:")) {
                input.kind = frontend::StatementKind::ContainerMethod;
                input.value = std::move(call);
                input.task_name.clear();
                input.task_arguments.clear();
                input.task_argument_names.clear();
                input.systemverilog_task_class_selection.reset();
                return;
            }
        } else if (written.scoped()) {
            // `C#(...)::m` selects a specialization of class C (8.25.1).
            const auto owner_name = written.qualifier();
            const auto* const specialization
                = chain_first_specialization(input.systemverilog_task_class_selection);
            const auto& member = written.last();
            if (selects_through_specialization(written,
                    input.systemverilog_task_class_selection, specialization)) {
                // The statement keeps the specialization written here as its
                // value; the lowering selects the method (8.23, 8.25.1).
                frontend::Expression selection { frontend::ExpressionKind::Call,
                    "", { }, input.span };
                selection.marker
                    = support::ExpressionMarker::sv_static_call_selection;
                selection.systemverilog_source_order = input.systemverilog_source_order;
                selection.systemverilog_class_owner = written_specialization(
                    *specialization, scope, input.span);
                if (selection.systemverilog_class_owner)
                    input.value = std::move(selection);
                return;
            }
            if (const auto* owner = named_class(specialization != nullptr
                        ? frontend::named_type_name(*specialization) : owner_name,
                    scope, input.span)) {
                if (specialization != nullptr) {
                    if (auto intrinsic = uvm_database_intrinsic(*owner, member,
                            input.systemverilog_task_class_selection.get(), scope, input.span);
                        !intrinsic.empty()) {
                        mark_task(input,
                            support::ExpressionMarker::sv_static_task,
                            std::move(intrinsic));
                        return;
                    }
                }
                selected = method(owner->canonical_identity, member);
                // `C#(4)::t();` runs the method in that specialization
                // (8.25.1); the statement keeps the selection as its value,
                // as the expression form of the call keeps it.
                if (selected != nullptr && selected->static_method
                    && specialization != nullptr
                    && !support::uvm_library(owner->uvm_role)) {
                    frontend::Expression selection { frontend::ExpressionKind::Call,
                        "", { }, input.span };
                    selection.marker
                        = support::ExpressionMarker::sv_static_call_selection;
                    selection.systemverilog_source_order = input.systemverilog_source_order;
                    selection.systemverilog_class_owner = frontend::systemverilog_class_scope_owner(
                        *input.systemverilog_task_class_selection,
                        compiled_class_path(*owner));
                    if (selection.systemverilog_class_owner)
                        input.value = std::move(selection);
                }
            } else if (ClassOwnerSelection aliased_selection;
                       const auto* aliased = specialization != nullptr ? nullptr
                           : typedef_class(owner_name, scope, input.span,
                               &aliased_selection)) {
                selected = method(aliased->canonical_identity, member);
                // `typedef C#(4) T; T::t();` runs the method in C#(4)
                // (8.23, 8.25.1), as `C#(4)::t();` does above.
                if (selected != nullptr && selected->static_method
                    && !support::uvm_library(aliased->uvm_role)) {
                    frontend::Expression selection { frontend::ExpressionKind::Call,
                        "", { }, input.span };
                    selection.marker
                        = support::ExpressionMarker::sv_static_call_selection;
                    selection.systemverilog_source_order = input.systemverilog_source_order;
                    selection.systemverilog_class_owner = std::move(aliased_selection);
                    input.value = std::move(selection);
                }
            }
        } else if (!scope.class_identity.empty()) {
            selected = method(scope.class_identity, input.task_name);
            if (selected != nullptr && !selected->static_method) {
                static_access = false;
                receiver = { frontend::ExpressionKind::Identifier,
                    "this", { }, input.span };
                receiver.nominal_type = scope.class_identity;
            }
        }
        if (selected == nullptr) {
            if (static_access && !written.scoped()) {
                if (auto intrinsic = uvm_report_intrinsic(written, scope, input.span);
                    !intrinsic.empty())
                    mark_task(input, support::ExpressionMarker::sv_static_task,
                        std::move(intrinsic));
            }
            return;
        }
        if (!accessible(selected->visibility, selected->owner_identity, scope, input.span)
            || !validate_call(*selected, input.task_arguments.size(), input.span))
            return;
        if (static_access && !selected->static_method) {
            error("FSIM-SV-CLASS-013", "instance task requires a class receiver", input.span);
            return;
        }
        // A static function called as a statement discards its result
        // (IEEE 1800-2023 13.4.1) and runs as an expression statement, as
        // the source-level resolver makes it for a class of the same source;
        // the UVM library's native methods keep their task form.
        if (static_access && selected->static_method
            && selected->kind == sv::ClassMethodKind::function
            && !support::uvm_library(selected->uvm_role)) {
            frontend::Expression call { frontend::ExpressionKind::Call,
                "", { }, input.span };
            call.marker = support::ExpressionMarker::sv_static_method;
            call.marker_argument = selected->canonical_identity;
            for (auto& argument : input.task_arguments)
                call.operands.push_back(std::move(argument));
            for (auto& name : input.task_argument_names)
                call.call_argument_names.push_back(std::move(name));
            call.systemverilog_source_order = input.systemverilog_source_order;
            // `C#(4)::f();` keeps the specialization it selects (8.25.1).
            if (input.value.marker
                == support::ExpressionMarker::sv_static_call_selection)
                call.systemverilog_class_owner = input.value.systemverilog_class_owner;
            annotate(call, method_result(*selected));
            input.kind = frontend::StatementKind::ContainerMethod;
            input.value = std::move(call);
            input.task_name.clear();
            input.task_arguments.clear();
            input.task_argument_names.clear();
            input.systemverilog_task_class_selection.reset();
            return;
        }
        // `super.new(...)` calls the base class constructor (IEEE
        // 1800-2017 8.15), which runs as part of the object's construction.
        const bool base_receiver = !static_access
            && receiver.text == "super"
            && dot != std::string::npos;
        const bool base_constructor = base_receiver
            && std::string_view { input.task_name }.substr(dot + 1U) == "new";
        // `super.t(...);` calls the base class's method itself, never an
        // override (8.15); analysis marks it once from the keyword.
        mark_task(input,
            base_constructor ? support::ExpressionMarker::sv_base_constructor
                : selected->static_method
                ? support::ExpressionMarker::sv_static_task
                : base_receiver ? support::ExpressionMarker::sv_base_method
                : support::ExpressionMarker::sv_task,
            selected->canonical_identity);
        if (selected->static_method && !static_access) {
            frontend::Expression selection { frontend::ExpressionKind::Call,
                "", { }, input.span };
            selection.marker
                = support::ExpressionMarker::sv_static_call_selection;
            selection.systemverilog_source_order = input.systemverilog_source_order;
            selection.operands.push_back(std::move(receiver));
            frontend::keep_systemverilog_static_receiver(selection);
            if (selection.systemverilog_static_receiver)
                input.value = std::move(selection);
        }
        if (!selected->static_method) {
            input.task_arguments.insert(input.task_arguments.begin(), std::move(receiver));
            input.task_argument_names.insert(input.task_argument_names.begin(), std::string { });
        }
    }

    template<typename Statements>
    void statements(Statements& input, const SourceScope& scope,
        const ClassTypeView& returned = { })
    {
        for (auto& statement : input)
            prepare_statement(statement, scope, returned);
    }

    // `run_test(name)` of the UVM library runs on the native UVM services
    // (IEEE 1800.2-2020 F.3.1.2); the frontend builds its statement.
    void expand_uvm_run_test(frontend::Statement& input, const SourceScope& scope)
    {
        if (input.kind != frontend::StatementKind::TaskCall
            || input.task_arguments.size() > 1U)
            return;
        const auto* declaration
            = named_declaration(task_name_path(input), scope, input.span);
        if (declaration == nullptr || !declaration->callable
            || declaration->callable->function
            || declaration->uvm_role != support::UvmRole::run_test)
            return;
        // The library's uvm_phase and uvm_component and the component's
        // phase methods, by their recorded roles, named as the package of
        // run_test declares them.
        const auto& hir = imported_.systemverilog_hir;
        // BD2 E1 R2: the unit whose scope is the class's scope (a scope's
        // unit owns it), and the first non-forward class of a role.
        const sv::Unit* const unit = semantic::checked_find(
            "application_compiled_environment_sv.cpp:run_test: unit by scope",
            [&]() -> const sv::Unit* {
                if (const auto* const unit_scope
                    = imported_.find_scope(declaration->scope)) {
                    if (const auto owner = imported_.find_unit(unit_scope->unit);
                        owner && owner->systemverilog != nullptr
                        && owner->systemverilog->scope == declaration->scope)
                        return owner->systemverilog;
                }
                return nullptr;
            },
            [&]() -> const sv::Unit* {
                const auto old_unit = std::ranges::find(
                    hir.units(), declaration->scope, &sv::Unit::scope);
                return old_unit == hir.units().end() ? nullptr : &*old_unit;
            });
        const auto role_class = [&](const support::UvmRole role)
            -> const sv::ClassDeclaration* {
            return semantic::checked_find(
                "application_compiled_environment_sv.cpp:run_test: first "
                "class of a role",
                [&]() -> const sv::ClassDeclaration* {
                    for (const auto position :
                        imported_.systemverilog_classes_with_role(role)) {
                        if (!hir.classes()[position].forward_declaration) {
                            return &hir.classes()[position];
                        }
                    }
                    return nullptr;
                },
                [&]() -> const sv::ClassDeclaration* {
                    const auto found = std::ranges::find_if(hir.classes(),
                        [&](const sv::ClassDeclaration& item) {
                            return !item.forward_declaration
                                && item.uvm_role == role;
                        });
                    return found == hir.classes().end() ? nullptr : &*found;
                });
        };
        const auto* phase = role_class(support::UvmRole::phase);
        const auto* component = role_class(support::UvmRole::component);
        if (unit == nullptr || phase == nullptr || component == nullptr) {
            error("FSIM-SV-CLASS-013", "UVM run_test could not be prepared: "
                "the library declares no uvm_phase or uvm_component", input.span);
            return;
        }
        frontend::UvmRunTestNames names;
        names.phase_class = support::member_identity(unit->name, phase->name);
        names.component_class
            = support::member_identity(unit->name, component->name);
        constexpr std::array phase_roles {
            support::UvmRole::build_phase, support::UvmRole::connect_phase,
            support::UvmRole::end_of_elaboration_phase,
            support::UvmRole::start_of_simulation_phase,
            support::UvmRole::run_phase, support::UvmRole::extract_phase,
            support::UvmRole::check_phase, support::UvmRole::report_phase,
            support::UvmRole::final_phase,
        };
        for (std::size_t index = 0; index < phase_roles.size(); ++index) {
            const auto method = std::ranges::find(component->methods,
                phase_roles[index], &sv::ClassMethod::uvm_role);
            if (method == component->methods.end()) {
                error("FSIM-SV-CLASS-013", "UVM run_test could not be prepared: "
                    "the library's uvm_component declares no phase method",
                    input.span);
                return;
            }
            names.phase_methods[index] = method->name;
        }
        std::optional<frontend::Expression> name;
        if (!input.task_arguments.empty() && input.task_arguments.front().valid())
            name = std::move(input.task_arguments.front());
        std::string diagnostic;
        auto statement = frontend::uvm_run_test_statement(input.span, std::move(name),
            names, scope.unit != nullptr ? scope.unit->standard_revision
                                  : frontend::StandardRevision::SystemVerilog2017,
            diagnostic);
        if (!statement) {
            error("FSIM-SV-CLASS-013", "UVM run_test could not be prepared"
                + (diagnostic.empty() ? std::string { } : ": " + diagnostic),
                input.span);
            return;
        }
        input = std::move(*statement);
    }

    void prepare_statement(frontend::Statement& input, SourceScope scope,
        const ClassTypeView& returned)
    {
        if (!support::stack_growth_detail::has_room()) {
            support::with_stack(
                [&] { prepare_statement(input, std::move(scope), returned); });
            return;
        }
        expand_uvm_run_test(input, scope);
        if (!input.systemverilog_imports.empty()) {
            scope.block_imports.push_back(&input.systemverilog_imports);
            for (const auto& import : input.systemverilog_imports) {
                const auto* provider = package(
                    scope.library, import.package, import.span);
                // This pass runs before the current source units are linked.
                // Defer an unresolved package here: the final linked-design
                // pass validates ownership after both local and imported
                // packages are present.
                if (provider != nullptr && scope.unit != nullptr) {
                    check_profile(*provider, *scope.unit, import.span);
                }
            }
        }
        declarations(input.constants, scope);
        aliases(input.type_aliases, scope);
        declarations(input.declarations, scope);
        const auto target = expression(input.target, scope);
        expression(input.value, scope,
            input.kind == frontend::StatementKind::Return ? returned : target);
        expression(input.condition, scope);
        if (input.loop_initial.set()) {
            expression(input.loop_initial.mut(), scope);
        }
        if (input.loop_limit.set()) {
            expression(input.loop_limit.mut(), scope);
        }
        // (Unset rare expressions are invalid: expression() skips them.)
        if (input.loop_update_target.set())
            expression(input.loop_update_target.mut(), scope);
        if (input.file_handle.set())
            expression(input.file_handle.mut(), scope);
        for (auto& argument : input.task_arguments)
            expression(argument, scope);
        for (auto& output : input.output_values)
            expression(output.value, scope);
        // The source form of each display argument, which the frontend
        // resolves as the same expression as its output value.
        for (auto& argument : input.output_arguments)
            expression(argument, scope);
        for (auto& event : input.sensitivities)
            sensitivity(event, scope);
        if (input.kind == frontend::StatementKind::TaskCall)
            task(input, scope);
        statements(input.loop_initializations, scope, returned);
        statements(input.loop_updates, scope, returned);
        statements(input.statements, scope, returned);
        statements(input.else_statements, scope, returned);
        for (auto& alternative : input.case_alternatives) {
            for (auto& choice : alternative.choices)
                expression(choice, scope);
            statements(alternative.statements, scope, returned);
        }
        for (auto& function : input.functions)
            callable(function, scope);
    }

    const semantic::CompiledDesign& imported_;
    diagnostic::Engine& diagnostics_;
    semantic::CompiledDesignResolver resolver_;
    std::map<std::string, const frontend::SystemVerilogClassDeclaration*, std::less<>> source_classes_;
    // The parameters and variables of the packages of the source set by
    // library, package and name, built once (the parsed tables do not change
    // size or keys in this pass).
    std::unordered_map<std::string, const frontend::Type*> source_package_objects_;
};

class LinkedEnvironment final {
public:
    LinkedEnvironment(semantic::CompiledDesign& design,
        diagnostic::Engine& diagnostics)
        : design_(design)
        , diagnostics_(diagnostics)
    {
    }

    bool resolve()
    {
        auto& hir = design_.mutable_systemverilog();
        auto& units = hir.mutable_units();
        auto& declarations = hir.mutable_declarations();
        auto& types = hir.mutable_types();
        auto& classes = hir.mutable_classes();
        auto& expressions = hir.mutable_expressions();
        auto& statements = hir.mutable_statements();
        auto& instances = hir.mutable_instances();
        // No owning collection is resized during this pass. Indexed identities
        // remain valid while we annotate names and type references in place.
        design_.refresh_lookup_indexes();
        for (auto& unit : units) {
            for (auto& import : unit.imports)
                bind_package(import.package, unit, import.source, true);
            for (auto& item : unit.exports) {
                if (item.package.spelling != "*")
                    bind_package(item.package, unit, item.source, true);
            }
        }
        for (auto& statement : statements) {
            if (statement.imports.empty()) {
                continue;
            }
            const auto* owner = scope_unit(statement.scope);
            if (owner == nullptr) {
                continue;
            }
            for (auto& import : statement.imports) {
                bind_package(import.package, *owner, import.source, true);
            }
        }
        for (auto& declaration : declarations) {
            if (declaration.type)
                bind_type(*declaration.type, declaration.scope);
            if (declaration.default_type)
                bind_type(*declaration.default_type, declaration.scope);
            if (declaration.callable)
                bind_type(declaration.callable->return_type, declaration.scope);
        }
        for (auto& type : types) {
            const auto found = type_scope(type);
            if (!found)
                continue;
            const auto scope = *found;
            bind_type(type.base, scope);
            for (auto& member : type.members)
                bind_type(member.type, scope);
            if (type.container && type.container->associative_index)
                bind_type(*type.container->associative_index, scope);
        }
        const auto add_regions = [&](const auto& self,
                                     const std::vector<sv::GenerateRegion>& regions)
            -> void {
            for (const auto& region : regions) {
                item_scopes_.insert(region.scope.value());
                self(self, region.nested);
            }
        };
        for (const auto& unit : units) {
            item_scopes_.insert(unit.scope.value());
            add_regions(add_regions, unit.generates);
        }
        for (const auto& declaration : classes)
            item_scopes_.insert(declaration.scope.value());
        for (auto& declaration : declarations)
            settle_constant_form(declaration, hir);
        for (auto& declaration : classes) {
            for (auto& parameter : declaration.parameters) {
                if (parameter.type)
                    bind_type(*parameter.type, declaration.scope);
                if (parameter.default_type)
                    bind_type(*parameter.default_type, declaration.scope);
            }
            for (auto& property : declaration.properties)
                bind_type(property.type, declaration.scope);
            const auto relation = [&](sv::ClassRelation& base) {
                if (base.named_type)
                    bind_type(*base.named_type, declaration.scope);
                for (auto& actual : base.actuals) {
                    if (actual.type)
                        bind_type(*actual.type, declaration.scope);
                }
            };
            if (declaration.base)
                relation(*declaration.base);
            for (auto& base : declaration.extended_interfaces)
                relation(base);
            for (auto& base : declaration.implemented_interfaces)
                relation(base);
        }
        // The named type of each typed property or sequence formal and local
        // variable (IEEE 1800-2023 16.8, 16.10), bound where the
        // declaration is (26.3), as a declaration's type (gate BD2 K3): a
        // reader (the VPI typespec, 37.51) reads the stored result.
        for (auto& unit : units) {
            bind_assertion_types(unit.assertion_declarations, unit.scope);
            for (auto& region : unit.generates)
                bind_assertion_types(region.assertion_declarations, region.scope);
        }
        // A type actual of an instance is a data type of the instantiating
        // scope (IEEE 1800-2023 23.10, 6.20.3): analysis binds it there as a
        // declaration's type, so a class actual carries its class and a
        // typedef actual its type (gate BD2 K3); one with packed dimensions
        // over a package type (`m #(t [1:0])`) composes as a declaration
        // does.
        for (auto& instance : instances) {
            for (auto& actual : instance.parameters) {
                if (actual.type)
                    bind_type(*actual.type, instance.scope);
            }
        }
        // The type references of expressions: a `type(data_type)` operand
        // and the class of a static selection (`C#(T)::f()`, 8.25.1).
        for (auto& expression : expressions) {
            for (auto& type : expression.type_operand)
                bind_qualifiers(type, expression.scope);
            for (auto& type : expression.class_owner)
                bind_qualifiers(type, expression.scope);
        }
        census_ = support::trace_enabled(support::TraceChannel::sv_names)
            ? std::make_unique<NameCensus>()
            : nullptr;
        for (auto& expression : expressions) {
            if (expression.referenced_name) {
                const auto retained = expression.referenced_name->selected
                    || !expression.referenced_name->overloads.empty();
                const auto outcome = names_no_declaration(
                        *expression.referenced_name, expression.call_kind)
                    ? keep_form(*expression.referenced_name, expression.scope)
                    : bind_name(*expression.referenced_name, expression.scope);
                if (census_ != nullptr) {
                    census_->note(name_form(&expression),
                        *expression.referenced_name, retained, outcome);
                }
            }
            bind_pattern_type(expression);
            bind_allocation_type(expression);
        }
        for (auto& statement : statements) {
            const auto retained = statement.task.selected
                || !statement.task.overloads.empty();
            const auto outcome
                = names_no_declaration(statement.task, statement.task_call_kind)
                ? keep_form(statement.task, statement.scope)
                : bind_name(statement.task, statement.scope);
            if (census_ != nullptr && !statement.task.spelling.empty()) {
                census_->note(
                    name_form(nullptr), statement.task, retained, outcome);
            }
        }
        if (census_ != nullptr) {
            census_->write();
            census_.reset();
        }
        // `type(expression)` in an expression (a cast, a comparison of
        // type references, 6.23): its operand, like a type's.
        for (const auto& expression : expressions) {
            if (expression.marker == support::ExpressionMarker::sv_type
                && expression.type_operand.empty()
                && expression.operands.size() == 1U)
                type_operators_.push_back(expression.operands.front());
        }
        check_type_operators();
        check_foreach_positions(expressions);
        check_this_contexts(classes, declarations, expressions);
        design_.refresh_lookup_indexes();
        return !diagnostics_.has_error();
    }

private:
    diagnostic::SourceSpan source_span(semantic::SourceSpanId id) const
    {
        return compiled_source_span(design_.semantics, id);
    }

    // The scope a type definition is written in: its typedef's scope, or,
    // for an anonymous aggregate (a structure or union type written in a
    // declaration, IEEE 1800-2023 7.2, 7.3), which has no declaration, the
    // scope the HIR builder recorded on its semantic type. Analysis binds
    // the members' names there (gate BD2 K3).
    std::optional<semantic::ScopeId> type_scope(const sv::TypeDefinition& type)
    {
        if (const auto declaration = design_.find_declaration(type.declaration);
            declaration && declaration->systemverilog != nullptr)
            return declaration->systemverilog->scope;
        const auto& semantic_types = design_.semantics.types();
        const auto id = type.id;
        if (!id.valid())
            return std::nullopt;
        if (id.value() < semantic_types.size()
            && semantic_types[id.value()].id == id)
            return semantic_types[id.value()].scope;
        // Ids in a linked design need not be dense: an index built once
        // per pass.
        if (semantic_type_scopes_.empty()) {
            for (const auto& record : semantic_types)
                semantic_type_scopes_.emplace(record.id.value(), record.scope);
        }
        const auto indexed = semantic_type_scopes_.find(id.value());
        if (indexed == semantic_type_scopes_.end())
            return std::nullopt;
        return indexed->second;
    }

    const sv::Unit* scope_unit(semantic::ScopeId scope) const
    {
        if (!scope.valid() || scope.value() >= design_.semantics.scopes().size())
            return nullptr;
        const auto unit = design_.find_unit(design_.semantics.scopes()[scope.value()].unit);
        return unit ? unit->systemverilog : nullptr;
    }

    // The package `written` names (`p`, or `lib::p` as analysis bound it;
    // gate BE R5: by identifiers).
    const sv::Unit* package(const sv::Unit& owner, const support::ScopedName& written,
        semantic::SourceSpanId source, bool required)
    {
        if (written.empty())
            return nullptr;
        const auto spelling = support::spelled(written);
        semantic::CompiledDesignResolver resolver { design_, owner.id };
        if (const auto provider = resolver.find_systemverilog_package(owner.library, written))
            return provider->systemverilog;
        if (written.scoped()) {
            if (required)
                diagnostics_.error("FSIM-SV-PACKAGE-002", "compiled package '"
                    + spelling + "' was not found", source_span(source));
            return nullptr;
        }
        const sv::Unit* selected { };
        for (const auto position : package_candidate_positions(design_, written.last())) {
            const auto& candidate = design_.systemverilog_units()[position];
            if (selected != nullptr) {
                diagnostics_.error("FSIM-SV-PACKAGE-001", "compiled package '"
                    + spelling + "' is ambiguous between libraries '"
                    + selected->library + "' and '" + candidate.library + "'",
                    source_span(source));
                return nullptr;
            }
            selected = &candidate;
        }
        if (selected == nullptr && required)
            diagnostics_.error("FSIM-SV-PACKAGE-002", "compiled package '"
                + spelling + "' was not found", source_span(source));
        return selected;
    }

    // The package `written` names as analysis binds it: `lib::p`, the
    // provider's effective library and name; none when no package.
    std::optional<support::ScopedName> bound_package(
        const support::ScopedName& written, const sv::Unit& owner,
        semantic::SourceSpanId source, bool required)
    {
        const auto* provider = package(owner, written, source, required);
        if (provider == nullptr)
            return std::nullopt;
        if (provider->compatibility_profile != owner.compatibility_profile) {
            diagnostics_.error("FSIM-FE-STANDARD-003", "compiled SystemVerilog package '"
                + support::member_identity(provider->library, provider->name)
                + "' was analyzed with compatibility profile '"
                + provider->compatibility_profile + "' but the referencing unit uses '"
                + owner.compatibility_profile + "'", source_span(source));
        }
        return support::ScopedName { {
            std::string { effective_library(provider->library) }, provider->name } };
    }

    // An import's or export's package: `lib::p` (its symbol stays the
    // written name's, as before).
    void bind_package(sv::Name& name, const sv::Unit& owner,
        semantic::SourceSpanId source, bool required)
    {
        if (const auto bound = bound_package(sv::name_path(name), owner, source, required)) {
            const auto symbol = name.symbol;
            sv::set_name_path(name, *bound);
            name.symbol = symbol;
        }
    }

    // A package-qualified name `p::m` (`p::o.m`) as analysis binds it,
    // `lib::p::m`; none when its qualifier names no package (a class scope,
    // `p::C::m`) or it is already bound.
    std::optional<support::ScopedName> qualified_path(
        const support::ScopedName& path, const sv::Unit& owner,
        semantic::SourceSpanId source)
    {
        if (!path.scoped())
            return std::nullopt;
        const auto qualifier = path.qualifier();
        if (package(owner, qualifier, source, false) == nullptr)
            return std::nullopt;
        const auto bound = bound_package(qualifier, owner, source, false);
        if (!bound || *bound == qualifier)
            return std::nullopt;
        return bound->child(path.last());
    }

    // A name's `::`-written part bound as qualified_path does; the members
    // selected after it (`.m`) stay (gate BE R5: the library joins the
    // front of the spelling, no text is split).
    void qualify_member(sv::Name& name, const sv::Unit& owner,
        semantic::SourceSpanId source)
    {
        const auto path = sv::scope_path(name);
        const auto qualified = qualified_path(path, owner, source);
        if (!qualified)
            return;
        // A written qualifier is one package identifier, so the bound path
        // adds the library before it.
        if (qualified->size() != path.size() + 1U)
            return;
        name.spelling = support::member_identity(qualified->first(), name.spelling);
        name.components.insert(name.components.begin(),
            { qualified->first(), support::systemverilog_symbol(qualified->first()) });
        name.library_qualified = true;
    }

    void qualify_member(sv::TypeReference& type, const sv::Unit& owner)
    {
        if (const auto qualified = qualified_path(
                sv::type_target_path(type), owner, type.target.source))
            sv::set_type_target_path(type, *qualified);
    }

    // What bind_name decided for one name (the sv-names census).
    enum class NameOutcome : std::uint8_t {
        skipped,
        dependent,
        genvar_hidden,
        ambiguous,
        unique,
        not_found,
        class_name,
        form,
    };

    // A system_tf_identifier (IEEE 1800-2023 5.6.3): `$` and one or more
    // letters, digits, `_` and `$`.
    static bool system_tf_identifier(const std::string_view spelling)
    {
        return spelling.size() > 1U && spelling.front() == '$'
            && std::ranges::all_of(spelling.substr(1U), [](const char c) {
                   return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
                       || (c >= '0' && c <= '9') || c == '_' || c == '$';
               });
    }

    // Whether the form of a name decides that it denotes no declaration,
    // so analysis looks nothing up (gate BD2 K3): a system task or
    // function (a system_tf_identifier the HIR made a system call, 5.6.3,
    // 20.1), the handles `this` and `super` (keywords, 5.6.2, 8.11, 8.15),
    // or a spelling no identifier, hierarchical or scoped name can begin
    // (5.6): a method selected on an operand (`.m`) or an operator (`?:`).
    static bool names_no_declaration(
        const sv::Name& name, const sv::CallKind call_kind)
    {
        const std::string_view spelling { name.spelling };
        if (spelling.empty()) {
            return false;
        }
        if (call_kind == sv::CallKind::system) {
            return system_tf_identifier(spelling);
        }
        if (support::systemverilog_running_object(spelling)) {
            return true;
        }
        const char first = spelling.front();
        return !((first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z')
            || first == '_' || first == '\\' || first == '$');
    }

    // A name its form decides (names_no_declaration) denotes no
    // declaration (IEEE 1800-2023 8.11, 8.15, 20, 23.3.2: `this`, `super`,
    // system names and literals): a declaration the HIR builder found by
    // the name's symbol is dropped. The keyword `super` has the symbol of
    // an escaped identifier `\super` (5.6.1, 5.6.2), which the HIR builder
    // finds when such a variable is visible.
    NameOutcome keep_form(sv::Name& name, const semantic::ScopeId)
    {
        name.selected.reset();
        name.overloads.clear();
        return NameOutcome::form;
    }

    // The sv-names census (docs/trace-channels.md): the names one analysis
    // pass binds, by the form of the name and the outcome, and the most
    // frequent spellings found to denote nothing.
    struct NameCensus {
        std::map<std::string, std::uint64_t> forms;
        std::map<std::string, std::uint64_t> not_found;
        std::uint64_t names { };

        void note(const std::string& form, const sv::Name& name,
            const bool retained, const NameOutcome outcome)
        {
            static constexpr std::array outcome_names {
                "skipped", "dependent", "genvar-hidden", "ambiguous",
                "unique", "not-found", "class", "form" };
            ++names;
            ++forms[form + " " + outcome_names[static_cast<std::size_t>(outcome)]
                + (retained ? " retained" : " bare")];
            if (outcome == NameOutcome::not_found) {
                ++not_found[form + " '" + name.spelling + "'"];
            }
        }

        void write() const
        {
            std::string message = "analysis census: "
                + std::to_string(names) + " names;";
            for (const auto& [form, count] : forms) {
                message += " [" + form + "] " + std::to_string(count) + ";";
            }
            std::vector<std::pair<std::uint64_t, std::string_view>> ranked;
            ranked.reserve(not_found.size());
            for (const auto& [spelling, count] : not_found) {
                ranked.emplace_back(count, spelling);
            }
            std::ranges::sort(ranked, std::greater { });
            message += " not found (" + std::to_string(not_found.size())
                + " distinct):";
            for (std::size_t index { };
                 index < ranked.size() && index < 40U; ++index) {
                message += " " + std::string { ranked[index].second } + " x"
                    + std::to_string(ranked[index].first) + ";";
            }
            support::trace(support::TraceChannel::sv_names, message);
        }
    };

    // The form of a bound name for the census: the node it is the name of
    // and the shape of its spelling.
    static std::string name_form(const sv::Expression* expression)
    {
        if (expression == nullptr) {
            return "task-statement";
        }
        std::string form;
        switch (expression->kind) {
        case sv::ExpressionKind::name:
            form = "name";
            break;
        case sv::ExpressionKind::call:
            form = expression->call_kind == sv::CallKind::system
                ? "system-call"
                : "call";
            break;
        case sv::ExpressionKind::pattern:
            form = "pattern";
            break;
        default:
            form = "kind" + std::to_string(
                static_cast<unsigned>(expression->kind));
            break;
        }
        if (expression->marker != support::ExpressionMarker::none) {
            form += "/marker"
                + std::to_string(static_cast<unsigned>(expression->marker));
        }
        if (expression->builtin_method != support::BuiltinMethod::none) {
            form += "/builtin";
        }
        const auto& spelling = expression->referenced_name->spelling;
        if (spelling.starts_with('$')) {
            form += "/$";
        } else if (spelling.starts_with('.')) {
            form += "/.member";
        } else if (spelling.find('.') != std::string::npos) {
            form += "/dotted";
        } else if (!expression->referenced_name->components.empty()) {
            form += "/scoped";
        } else {
            form += "/simple";
        }
        return form;
    }

    NameOutcome bind_name(sv::Name& name, semantic::ScopeId scope,
        const bool report = true)
    {
        const auto* unit = scope_unit(scope);
        if (unit == nullptr || name.spelling.empty() || name.spelling.starts_with('@'))
            return NameOutcome::skipped;
        // Verify mode: a name written with `::` reaches analysis with the
        // parser's identifiers (gate BE R5); its spelling is never split, so
        // one without them is looked up as a single identifier. Only an
        // escaped identifier (5.6.1) holds `::` as one.
        if (semantic::lookup_verify_enabled() && name.components.empty()
            && !name.spelling.starts_with('\\')
            && name.spelling.find("::") != std::string::npos) {
            std::fprintf(stderr, "bind_name: '%s' written with '::' has no "
                "identifiers\n", name.spelling.c_str());
            semantic::lookup_mismatch("scoped name without identifiers");
        }
        qualify_member(name, *unit, name.source);
        semantic::CompiledDesignResolver resolver { design_, unit->id };
        if (!name.selected) {
            if (const auto formal = qualifier_type_parameter(
                    sv::scope_path(name), scope, name.source_order, resolver)) {
                name.class_scoped = true;
                name.qualifier.analyzed = true;
                name.qualifier.type_parameter = *formal;
                return NameOutcome::dependent;
            }
        }
        if (resolver.systemverilog_selection_hidden_by_genvar(name, scope)) {
            name.selected.reset();
            name.overloads.clear();
            return NameOutcome::genvar_hidden;
        }
        const auto resolved = resolver.analyze_systemverilog_name(
            name, scope, { });
        if (resolved.status == semantic::CompiledResolutionStatus::ambiguous) {
            // One report per written name: the HIR can hold several
            // expressions of one source name (a $display argument).
            if (report && reported_ambiguous_.insert(name.source.value()).second) {
                diagnostics_.error("FSIM-SV-PACKAGE-003", "name '" + name.spelling
                    + "' is ambiguous in package import scope", source_span(name.source));
            }
            return NameOutcome::ambiguous;
        }
        if (resolved.status == semantic::CompiledResolutionStatus::unique) {
            name.selected = resolved.unique();
            name.overloads = resolved.candidates;
            if (const auto around = declared_around(name, *unit, resolver)) {
                name.selected = around;
                name.overloads = { *around };
            }
            return NameOutcome::unique;
        } else if (!name.selected
            && resolved.status == semantic::CompiledResolutionStatus::not_found) {
            // A class name (`P #(C)`, IEEE 1800-2023 8.25) has no
            // declaration record: analysis stores the class's identity.
            if (const auto* selected = resolver
                    .resolve_systemverilog_class(sv::name_path(name), scope,
                        name.source_order)
                    .unique()) {
                name.selected_class = sv::class_declaration_identity(*selected);
                return NameOutcome::class_name;
            }
        }
        return NameOutcome::not_found;
    }

    // A declaration of a block or subprogram hides one of its name around
    // it from its own place on (IEEE 1800-2023 6.21, 23.9): `int x [P];
    // localparam int P = 2;` reads the outer P for x. The declaration that
    // `name`, written before the selected one, denotes; none when the name
    // is written after it or nothing around it has the name.
    std::optional<semantic::DeclarationId> declared_around(const sv::Name& name,
        const sv::Unit& unit,
        const semantic::CompiledDesignResolver& resolver) const
    {
        std::optional<semantic::DeclarationId> around;
        if (name.source_order == 0U || !name.components.empty())
            return around;
        for (auto current = name.selected; current;) {
            const auto declaration = design_.find_declaration(*current);
            if (!declaration || declaration->systemverilog == nullptr
                || name.source_order >= declaration->systemverilog->declared_order
                || item_scopes_.contains(
                    declaration->systemverilog->scope.value()))
                break;
            const auto* const scope
                = design_.find_scope(declaration->systemverilog->scope);
            if (scope == nullptr || !scope->parent || scope->unit != unit.id)
                break;
            current = resolver.resolve_systemverilog(sv::name_path(name),
                *scope->parent, { }, std::nullopt, name.source_order).unique();
            if (const auto inherited
                = inherited_member(name, *scope->parent, current))
                return inherited;
            if (current)
                around = current;
        }
        return around;
    }

    // The member of its base classes that a class around `inner` gives `name`
    // before a scope outside the class does (8.13, 23.9). `found` is what the
    // scopes around `inner` declare, none for nothing.
    std::optional<semantic::DeclarationId> inherited_member(const sv::Name& name,
        const semantic::ScopeId inner,
        const std::optional<semantic::DeclarationId> found) const
    {
        const auto path = sv::name_path(name);
        // What the scope `scope` itself declares, never what it imports or
        // what is around it.
        const auto declared_in = [&](const semantic::ScopeId scope)
            -> std::optional<semantic::DeclarationId> {
            const auto declared
                = design_.systemverilog_declarations_named_in_scope(
                    scope, path.last());
            return declared && !declared->empty()
                ? std::optional { declared->front() } : std::nullopt;
        };
        const auto declaration = found
            ? design_.find_declaration(*found) : std::nullopt;
        for (auto current = std::optional { inner }; current;) {
            const auto* const scope = design_.find_scope(*current);
            if (scope == nullptr || (declaration && declaration->systemverilog
                    && declaration->systemverilog->scope == *current))
                break;
            const auto* base = design_.systemverilog_class_of_body_scope(*current);
            if (base != nullptr) {
                if (const auto own = declared_in(*current))
                    return own;
            }
            std::unordered_set<const sv::ClassDeclaration*> visited;
            while (base != nullptr && base->base && visited.insert(base).second) {
                base = design_.systemverilog_class_with_declaration_identity(
                    base->base->declaration_identity);
                if (base == nullptr)
                    break;
                if (const auto member = declared_in(base->scope))
                    return member;
            }
            current = scope->parent;
        }
        return std::nullopt;
    }

    // A name selected through a type parameter (`V::t`) denotes a member
    // of the class the parameter's actual binds (IEEE 1800-2023 8.25.1,
    // 6.20.3): which declaration is known only where the unit is
    // specialized, never from the parameter's default, so analysis records
    // none, marks a name class-scoped and stores the type parameter V as
    // its qualifier (gate BD2 K3). The type parameter the first identifier
    // of a scoped spelling denotes; none for any other qualifier.
    std::optional<semantic::DeclarationId> qualifier_type_parameter(
        const support::ScopedName& path, const semantic::ScopeId scope,
        const std::uint64_t source_order,
        const semantic::CompiledDesignResolver& resolver) const
    {
        if (!path.scoped())
            return std::nullopt;
        const auto qualifier = resolver
            .resolve_systemverilog_named_type(
                std::string_view { path.first() }, scope, source_order)
            .unique();
        if (!qualifier)
            return std::nullopt;
        const auto declaration = design_.find_declaration(*qualifier);
        if (!declaration || declaration->systemverilog == nullptr
            || declaration->systemverilog->form
                != sv::DeclarationForm::type_parameter)
            return std::nullopt;
        return qualifier;
    }

    // The qualifier of a scoped type name (`X::t`, `X::Y::t`; IEEE
    // 1800-2023 8.23, 8.25.1), stored on the reference for the readers
    // after analysis (gate BD2 K3): the type parameter the first
    // identifier denotes, and the class the name is selected from (the
    // prefix before the last `::`, as the reference's class_scope names
    // it). A reference composed over a named type (7.4.1) keeps that
    // name in composed_over. Analysis looks at every scoped reference
    // once; a reference that is not scoped stays unmarked.
    void bind_qualifier(sv::TypeReference& type, semantic::ScopeId scope,
        const semantic::CompiledDesignResolver& resolver)
    {
        if (type.qualifier.analyzed)
            return;
        const auto target = sv::type_target_path(type);
        const auto path = target.scoped() ? target : sv::composed_over_path(type);
        if (!path.scoped()) {
            bind_type_parameter(type, scope, resolver);
            return;
        }
        type.qualifier.analyzed = true;
        // The class the qualifier, itself a nested class, is selected from
        // (`O#(5)::I::t`, 8.23).
        std::vector<sv::TypeReference> enclosing;
        if (type.class_identity.empty()) {
            enclosing.assign(std::make_move_iterator(type.class_owner.begin()),
                std::make_move_iterator(type.class_owner.end()));
            type.class_owner.clear();
        }
        type.qualifier.type_parameter = qualifier_type_parameter(
            path, scope, type.source_order, resolver);
        // Through a type parameter, the class is the one its actual binds
        // (8.25.1): a class of the same name is hidden.
        if (type.qualifier.type_parameter)
            return;
        const auto prefix = path.qualifier();
        // The type the qualifier denotes, as it is written (8.23, 8.25.1):
        // the actuals written on the name are the qualifier's (`C#(A)::t`,
        // `Q#(A)::c_t::t`); its own qualifier and owner are bound with it.
        // A class named through its enclosing class (`Outer::Inner #(3)`)
        // has its own actuals and no owner.
        sv::TypeReference unowned;
        const auto owner = [&]() -> sv::TypeReference& {
            if (!type.class_identity.empty())
                return unowned;
            auto& written = type.class_owner.emplace_back();
            written.target.source = type.target.source;
            written.target.spelling = support::spelled(prefix);
            if (prefix.scoped())
                written.target_components = prefix.components;
            written.named = true;
            written.source_order = type.source_order;
            for (auto& outer : enclosing)
                written.class_owner.push_back(std::move(outer));
            written.interface_parameter_actuals
                = std::move(type.interface_parameter_actuals);
            type.interface_parameter_actuals.clear();
            written.default_specialization
                = std::exchange(type.default_specialization, false);
            return written;
        };
        if (const auto* selected = resolver
                .resolve_systemverilog_class(
                    prefix, scope, type.source_order)
                .unique()) {
            type.qualifier.class_identity
                = sv::class_declaration_identity(*selected);
            auto& written = owner();
            written.class_identity = type.qualifier.class_identity;
            written.value_form = sv::TypeForm::class_handle;
        } else if (const auto id = resolver
                       .resolve_systemverilog_named_type(
                           prefix, scope, type.source_order)
                       .unique()) {
            // A typedef of a class type as the qualifier (`typedef C #(8)
            // c8_t; c8_t::t`, IEEE 1800-2023 6.18, 8.25.1): its class, and
            // the type it declares, so the readers take the class and its
            // actuals from that declaration, analysed where it is written.
            const auto declaration = design_.find_declaration(*id);
            if (declaration && declaration->systemverilog != nullptr
                && declaration->systemverilog->form
                    == sv::DeclarationForm::typedef_declaration
                && declaration->systemverilog->type
                && declaration->systemverilog->type->value_form
                    == sv::TypeForm::class_handle
                && declaration->systemverilog->declared_type) {
                type.qualifier.class_identity
                    = declaration->systemverilog->type->class_identity;
                owner().target.target
                    = *declaration->systemverilog->declared_type;
            }
        }
    }

    // A type name with no `::` that denotes a type parameter (IEEE
    // 1800-2023 6.20.3): analysis stores that parameter as the
    // reference's qualifier (gate BD2 K3), so the readers after analysis
    // take the actual the specialization binds to it, never looking the
    // name up again. A name that denotes anything else stays unmarked
    // (its target is the stored result).
    void bind_type_parameter(sv::TypeReference& type,
        semantic::ScopeId scope,
        const semantic::CompiledDesignResolver& resolver)
    {
        if (type.qualifier.analyzed || type.target.target.valid()
            || type.target.spelling.empty() || !type.class_identity.empty()
            || type.implicit || sv::names_builtin_type(type))
            return;
        const auto path = sv::type_target_path(type);
        const auto selected = resolver
            .resolve_systemverilog_named_type(
                path, scope, type.source_order)
            .unique();
        const auto declaration = selected
            ? design_.find_declaration(*selected)
            : std::nullopt;
        if (!declaration || declaration->systemverilog == nullptr
            || declaration->systemverilog->form
                != sv::DeclarationForm::type_parameter) {
            // In a class that extends its type parameter (`class C #(type
            // B) extends B`), a name no enclosing scope declares is B's
            // member `B::t` (IEEE 1800-2023 8.13), which each
            // specialization resolves with its actual (8.25) - not the
            // typedef B's default declares (gate BE R5 F-BE-06).
            if (!path.scoped()) {
                if (const auto base = dependent_base_parameter(scope,
                        declaration && declaration->systemverilog != nullptr
                            ? std::optional { declaration->systemverilog->scope }
                            : std::nullopt)) {
                    sv::set_type_target_path(
                        type, support::scoped_name(*base).child(path.last()));
                    bind_qualifier(type, scope, resolver);
                }
            }
            return;
        }
        type.qualifier.analyzed = true;
        type.qualifier.type_parameter = *selected;
    }

    // The type parameter the class around `scope` extends (`class C #(type
    // B) extends B`, IEEE 1800-2023 8.25) when a name found in `found` (a
    // declaration's scope; none when the name is found nowhere) can only
    // come from that base: no scope around `scope` declares it, and it is
    // a member of no class around `scope` (a class member is never
    // imported).
    std::optional<std::string> dependent_base_parameter(
        const semantic::ScopeId scope,
        const std::optional<semantic::ScopeId> found) const
    {
        const auto& scopes = design_.semantics.scopes();
        const sv::ClassDeclaration* owner { };
        for (std::optional<semantic::ScopeId> current { scope };
             current && current->valid() && current->value() < scopes.size();
             current = scopes[current->value()].parent) {
            if (found && *found == *current)
                return std::nullopt;
            if (owner == nullptr)
                owner = design_.systemverilog_class_of_body_scope(*current);
        }
        if (owner == nullptr || !owner->base
            || !owner->base->name_components.empty())
            return std::nullopt;
        if (found && design_.systemverilog_class_of_body_scope(*found) == nullptr)
            return std::nullopt;
        const auto parameter = std::ranges::find_if(owner->parameters,
            [&](const sv::ClassParameter& candidate) {
                return candidate.type_parameter
                    && candidate.name == owner->base->name;
            });
        if (parameter == owner->parameters.end())
            return std::nullopt;
        return parameter->name;
    }

    // A class the front end named through a typedef takes the typedef's class
    // and actuals; without the typedef it would take the class's default
    // specialization, a wrong value.
    void report_unfound_class_typedef(const sv::TypeReference& type)
    {
        if (type.through_typedef
            && (!type.target.target.valid()
                || design_.systemverilog_hir.find_type(type.target.target)
                    == nullptr)) {
            diagnostics_.error("FSIM-SV-CLASS-035", "class scope '"
                    + support::spelled(sv::type_target_path(type))
                    + "' names a typedef that analysis does not find here "
                      "(IEEE 1800-2023 6.18, 8.25.1)",
                source_span(type.target.source));
        }
    }

    // The qualifiers of a type reference analysis does not otherwise bind
    // (a `type(data_type)` operand, the class of a static selection
    // `C#(int)::f()`, a type actual of an instance): only what its scoped
    // names' qualifiers denote, which the readers after analysis need
    // (gate BD2 K3); its target stays as the HIR builder made it.
    void bind_qualifiers(sv::TypeReference& type, semantic::ScopeId scope)
    {
        const auto* unit = scope_unit(scope);
        if (unit == nullptr)
            return;
        semantic::CompiledDesignResolver resolver { design_, unit->id };
        bind_qualifier(type, scope, resolver);
        // A class named through a typedef (IEEE 1800-2023 6.18, 8.25.1): the
        // typedef the name selects. Through a typedef of a class
        // (`C#(A)::t::f()`) the specializer reads the class it denotes in
        // C#(A); a typedef of another unit (`c_t::f()`, `p::c_t::f()`) of
        // the owner's class gives its class and actuals
        // (sv::owner_class_type).
        const bool through_class = type.class_identity.empty()
            && !type.qualifier.class_identity.empty();
        const bool typedef_owner = type.through_typedef;
        if (!type.target.target.valid() && !type.qualifier.type_parameter
            && (through_class || typedef_owner)) {
            if (const auto id = resolver
                    .resolve_systemverilog_named_type(
                        sv::type_target_path(type), scope, type.source_order)
                    .unique()) {
                const auto declaration = design_.find_declaration(*id);
                if (declaration && declaration->systemverilog != nullptr
                    && declaration->systemverilog->declared_type
                    && (through_class
                        || (declaration->systemverilog->form
                                == sv::DeclarationForm::typedef_declaration
                            && declaration->systemverilog->type
                            && declaration->systemverilog->type->class_identity
                                == type.class_identity)))
                    type.target.target = *declaration->systemverilog->declared_type;
            }
            report_unfound_class_typedef(type);
        }
        for (auto& nested : type.container_element_types)
            bind_qualifiers(nested, scope);
        for (auto& actual : type.interface_parameter_actuals) {
            if (actual.type)
                bind_qualifiers(*actual.type, scope);
        }
        for (auto& owner : type.class_owner)
            bind_qualifiers(owner, scope);
    }

    // An assignment pattern with a type prefix (`T'{...}`) has the type its
    // name selects from the pattern's scope (IEEE 1800-2023 10.9), looked
    // up like any type name: a local, module or package typedef, an
    // imported one or a package-qualified one. Left unresolved when no type
    // is found, which the pattern's lowering reports.
    // A cast to a named type (`T'(x)`, IEEE 1800-2023 6.24.1) has the type
    // its name selects from the cast's scope, stored like a typed pattern's
    // (gate BD2 K3: no reader looks the cast's name up again).
    void bind_pattern_type(sv::Expression& expression)
    {
        const bool named_cast = expression.kind == sv::ExpressionKind::call
            && expression.marker == support::ExpressionMarker::sv_cast
            && expression.cast_target
                == support::SystemVerilogCastTarget::named
            && !expression.marker_argument.empty();
        const auto& nominal = named_cast ? expression.marker_argument
                                         : expression.nominal_type;
        if ((!named_cast
                && expression.kind != sv::ExpressionKind::assignment_pattern)
            || nominal.empty() || expression.nominal_type_target)
            return;
        const auto* unit = scope_unit(expression.scope);
        if (unit == nullptr)
            return;
        auto path = sv::nominal_path(expression, nominal);
        if (auto qualified = qualified_path(path, *unit, expression.source))
            path = std::move(*qualified);
        semantic::CompiledDesignResolver resolver { design_, unit->id };
        // A type selected through a type parameter (`X::t'{...}`) has no
        // target until a specialization binds X (8.25.1).
        if (qualifier_type_parameter(path, expression.scope, 0U, resolver))
            return;
        if (const auto id = resolver
                .resolve_systemverilog_named_type(
                    path, expression.scope, 0U)
                .unique()) {
            const auto declaration = design_.find_declaration(*id);
            if (declaration && declaration->systemverilog != nullptr
                && declaration->systemverilog->declared_type)
                expression.nominal_type_target
                    = *declaration->systemverilog->declared_type;
        }
    }

    // `new` of a handle whose class a type name gives (IEEE 1800-2023 8.7,
    // 8.25): a type parameter (`T h = new;`, the class its specialization
    // binds, 6.20.3) or a typedef of a class type (6.18). The declaration
    // the name selects from the allocation's scope is stored as the node's
    // referenced name (gate BD2 K3: no reader looks the class name up
    // again). A class's own identity selects no named type.
    // The named type a property or sequence formal or local variable is
    // declared with (`t`, `p::t`: one identifier, or a package or class
    // scope and one): bound as a declaration's type is.
    void bind_assertion_types(
        std::vector<sv::AssertionDeclaration>& declarations,
        const semantic::ScopeId scope)
    {
        const auto bind_tokens = [&](const std::vector<sv::SourceToken>& tokens,
                                     std::optional<sv::TypeReference>& type) {
            const bool named = !tokens.empty()
                && (tokens.size() == 1U
                    || (tokens.size() == 3U
                        && tokens[1].kind
                            == static_cast<std::uint16_t>(
                                frontend::TokenKind::Scope)))
                && !tokens.back().text.empty()
                && tokens.back().builtin
                    == support::SystemVerilogBuiltinType::none
                && tokens.back().type_word
                    == support::SystemVerilogTypeWord::none;
            if (!named)
                return;
            sv::TypeReference reference;
            // `t`, or `p::t` (the `::` token between two identifiers).
            sv::set_type_target_path(reference, tokens.size() == 1U
                    ? support::scoped_name(tokens.front().text)
                    : support::ScopedName { { tokens.front().text, tokens.back().text } });
            reference.target.source = tokens.front().source;
            bind_type(reference, scope);
            type = std::move(reference);
        };
        for (auto& declaration : declarations) {
            for (auto& formal : declaration.formals) {
                if (formal.kind == sv::AssertionFormalKind::value)
                    bind_tokens(formal.type_tokens, formal.type);
            }
            for (auto& local : declaration.local_variables)
                bind_tokens(local.type_tokens, local.type);
            bind_assertion_types(declaration.checker_declarations, scope);
        }
    }

    void bind_allocation_type(sv::Expression& expression)
    {
        if (expression.kind != sv::ExpressionKind::class_allocation
            || expression.class_identity.empty()
            || expression.referenced_name)
            return;
        const auto* unit = scope_unit(expression.scope);
        if (unit == nullptr)
            return;
        semantic::CompiledDesignResolver resolver { design_, unit->id };
        const auto id = resolver
                            .resolve_systemverilog_named_type(
                                expression.class_identity, expression.scope, 0U)
                            .unique();
        const auto declaration = id ? design_.find_declaration(*id)
                                    : std::nullopt;
        if (!declaration || declaration->systemverilog == nullptr
            || (declaration->systemverilog->form
                    != sv::DeclarationForm::type_parameter
                && declaration->systemverilog->form
                    != sv::DeclarationForm::typedef_declaration))
            return;
        sv::Name name;
        name.spelling = expression.class_identity;
        name.source = expression.source;
        name.symbol = support::systemverilog_symbol(name.spelling);
        name.overloads.push_back(*id);
        name.selected = *id;
        expression.referenced_name = std::move(name);
    }

    // The type the typedef names whose name `definition` gives on; invalid
    // when that is no typedef (a class, or a name not known here).
    [[nodiscard]] semantic::TypeId named_typedef(
        const sv::TypeDefinition& definition) const
    {
        const auto own = design_.find_declaration(definition.declaration);
        const auto* unit = own && own->systemverilog != nullptr
            ? scope_unit(own->systemverilog->scope) : nullptr;
        if (unit == nullptr) {
            return { };
        }
        const semantic::CompiledDesignResolver resolver { design_, unit->id };
        const auto named = resolver.resolve_systemverilog_named_type(
            sv::type_target_path(definition.base), own->systemverilog->scope, definition.base.source_order).unique();
        const auto declaration = named ? design_.find_declaration(*named)
                                       : std::nullopt;
        return declaration && declaration->systemverilog != nullptr
                && declaration->systemverilog->declared_type
            ? *declaration->systemverilog->declared_type
            : semantic::TypeId { };
    }

    // Whether the typedef `id` can complete `typedef class t;`: an actual type
    // definition of another basic data type is an error (IEEE 1800-2017
    // 6.18). A name the typedef gives on is followed to its definition; one
    // not known here may be a class.
    [[nodiscard]] bool may_name_class(const semantic::DeclarationId id) const
    {
        const auto declaration = design_.find_declaration(id);
        if (!declaration || declaration->systemverilog == nullptr
            || !declaration->systemverilog->declared_type) {
            return true;
        }
        auto type = *declaration->systemverilog->declared_type;
        for (std::size_t depth { }; depth < 64U; ++depth) {
            const auto definition = design_.find_type(type);
            if (!definition || definition->systemverilog == nullptr) {
                return true;
            }
            const auto& own = *definition->systemverilog;
            if (own.base.container_form
                || !own.base.unpacked_dimensions.empty()) {
                return false;
            }
            if (own.form == sv::TypeForm::class_handle
                || own.form == sv::TypeForm::type_parameter
                || own.form == sv::TypeForm::unresolved) {
                return true;
            }
            // The typedef named is followed first: its own reference can
            // carry the class of its elements (`typedef C a[2]; typedef a t;`).
            auto target = own.base.target.target;
            if (!target.valid() && own.base.names_type()) {
                // A typedef whose own name is not bound yet.
                target = named_typedef(own);
            }
            if (target.valid() && target != type) {
                type = target;
                continue;
            }
            // A class, or a specialization of one (`C#(T)`).
            if (!own.base.class_identity.empty()) {
                return true;
            }
            if (own.form != sv::TypeForm::alias
                || sv::names_builtin_type(own.base)) {
                return false;
            }
            return own.base.names_type();
        }
        return true;
    }

    // The type a scoped name's qualifier denotes (TypeReference::
    // class_owner): bind_qualifier decided what it names; its own qualifier
    // and owner are bound, and the actuals written on the name typed.
    void bind_owner(sv::TypeReference& owner, semantic::ScopeId scope)
    {
        const auto* unit = scope_unit(scope);
        if (unit == nullptr)
            return;
        bind_qualifier(owner, scope,
            semantic::CompiledDesignResolver { design_, unit->id });
        for (auto& actual : owner.interface_parameter_actuals) {
            if (actual.type)
                bind_type(*actual.type, scope);
        }
        for (auto& nested : owner.class_owner)
            bind_owner(nested, scope);
    }

    // A constant of an unpacked array type, or in a block or subprogram one
    // of a structure with a member of no fixed size, is an object read by
    // its elements and members (IEEE 1800-2023 6.20.2, 7.2, 7.4.2); any
    // other structure is one value. A type written by its typedef's name
    // (`localparam arr_t K = '{...}`) is known once the name is bound.
    void settle_constant_form(
        sv::Declaration& declaration, const sv::Hir& hir) const
    {
        if (declaration.form != sv::DeclarationForm::local_parameter
            || !declaration.initializer || !declaration.type
            || !sv::unpacked_type(hir, *declaration.type)) {
            return;
        }
        const bool structure
            = sv::systemverilog_structure_definition(hir, *declaration.type)
            != nullptr;
        if (!structure
            || (!item_scopes_.contains(declaration.scope.value())
                && sv::systemverilog_boxed_aggregate(hir, *declaration.type))) {
            declaration.form = sv::DeclarationForm::variable;
            declaration.array_local_parameter = !structure;
            if (!structure) {
                declaration.type = sv::systemverilog_array_alias_type(
                    hir, *declaration.type);
            }
        }
    }

    // `[N]` with a constant N is an array size (IEEE 1800-2023 7.4.2). The
    // parser reads a name it knows no constant for as an index type: a
    // constant only the compiled design declares (a base class of another
    // library) is refused, never made an associative array.
    void refuse_constant_index_type(const sv::TypeReference& index,
        const semantic::ScopeId scope,
        const semantic::CompiledDesignResolver& resolver)
    {
        if (index.target.target.valid() || !index.class_identity.empty()
            || !index.names_type() || sv::names_builtin_type(index)
            || index.qualifier.type_parameter) {
            return;
        }
        const auto written = sv::type_target_path(index);
        if (!resolver.resolve_systemverilog_named_type(
                         written, scope, index.source_order).candidates.empty()
            || resolver.resolve_systemverilog_constant(
                           written, scope, index.source_order).candidates.empty()) {
            return;
        }
        diagnostics_.error("FSIM-SV-SEM-487", "array size '"
                + index.target.spelling
                + "' names a constant that analysis reads too late; write "
                  "the range as [0:" + index.target.spelling + "-1]",
            source_span(index.target.source));
    }

    void bind_type(sv::TypeReference& type, semantic::ScopeId scope)
    {
        if (type.type_of)
            type_operators_.push_back(*type.type_of);
        const auto* unit = scope_unit(scope);
        if (unit == nullptr)
            return;
        qualify_member(type, *unit);
        semantic::CompiledDesignResolver resolver { design_, unit->id };
        bind_qualifier(type, scope, resolver);
        // A type parameter (`T`), or a name selected through one (`X::t`),
        // has no target until a specialization binds the parameter (IEEE
        // 1800-2023 6.20.3, 8.25.1): its stored qualifier is the result,
        // never the default's typedef.
        // A type name two imports make visible (explicit imports of one
        // identifier from two packages, or wildcard imports a use makes
        // ambiguous, IEEE 1800-2023 26.3, 26.5; a typedef and a class of one
        // name): checked even when the HIR builder already chose a target.
        if (type.names_type() && !sv::names_builtin_type(type)
            && !type.qualifier.type_parameter) {
            const auto written = sv::type_target_path(type);
            const auto resolved = resolver.resolve_systemverilog_named_type(
                written, scope, type.source_order);
            auto classes = resolver.resolve_systemverilog_class(
                written, scope, type.source_order);
            // `typedef class t; ... typedef C#(T) t;`: the typedef completes
            // the forward declaration of its name (6.18).
            if (const auto completing = resolved.unique();
                completing && may_name_class(*completing)) {
                std::erase_if(classes.candidates,
                    [](const sv::ClassDeclaration* candidate) {
                        return candidate->forward_declaration;
                    });
            }
            if (resolved.status == semantic::CompiledResolutionStatus::ambiguous
                || classes.status == semantic::CompiledResolutionStatus::ambiguous
                || (!resolved.candidates.empty() && !classes.candidates.empty())) {
                if (reported_ambiguous_.insert(type.target.source.value()).second) {
                    diagnostics_.error("FSIM-SV-PACKAGE-003", "type '"
                            + type.target.spelling
                            + "' is ambiguous in package import scope",
                        source_span(type.target.source));
                }
            }
        }
        if (!type.target.target.valid() && type.names_type()
            && !sv::names_builtin_type(type)
            && !type.qualifier.type_parameter) {
            const auto resolved = resolver.resolve_systemverilog_named_type(
                sv::type_target_path(type), scope, type.source_order);
            if (resolved.status == semantic::CompiledResolutionStatus::ambiguous) {
                // Reported above.
            } else if (const auto id = resolved.unique()) {
                const auto declaration = design_.find_declaration(*id);
                if (declaration && declaration->systemverilog != nullptr
                    && declaration->systemverilog->declared_type)
                    type.target.target = *declaration->systemverilog->declared_type;
            }
        }
        // The typedef the parser composed packed dimensions over (7.4.1),
        // looked up like any type name; left unresolved when it is not found.
        if (!type.composed_over.target.valid()
            && !type.composed_over.spelling.empty()
            && !type.qualifier.type_parameter) {
            if (const auto qualified = qualified_path(sv::composed_over_path(type),
                    *unit, type.composed_over.source)) {
                type.composed_over.spelling = support::spelled(*qualified);
                type.composed_over_components = qualified->components;
            }
            if (const auto id = resolver
                    .resolve_systemverilog_named_type(
                        sv::composed_over_path(type), scope,
                        type.source_order)
                    .unique()) {
                const auto declaration = design_.find_declaration(*id);
                if (declaration && declaration->systemverilog != nullptr
                    && declaration->systemverilog->declared_type) {
                    type.composed_over.target
                        = *declaration->systemverilog->declared_type;
                }
            }
        }
        if (type.class_identity.empty()) {
            const auto resolved = resolver.resolve_systemverilog_class(
                sv::type_target_path(type), scope, type.source_order);
            if (const auto* declaration = resolved.unique();
                declaration != nullptr
                && !(declaration->forward_declaration
                    && type.target.target.valid())) {
                type.class_identity = declaration->canonical_identity;
                type.value_form = sv::TypeForm::class_handle;
                type.executable_width = 64U;
                type.four_state = false;
            }
        }
        if (type.packed_over_named_type
            && (!type.class_identity.empty()
                || (type.target.target.valid()
                    && sv::compose_named_packed_dimensions(
                           type, design_.mutable_systemverilog())
                        == sv::NamedPackedDimensions::not_packed))) {
            diagnostics_.error("FSIM-SV-SEM-424", "packed dimensions over '"
                + type.target.spelling + "', which is not a packed type "
                + "(IEEE 1800-2023 7.4.1)", source_span(type.target.source));
            type.packed_over_named_type = false;
        }
        report_unfound_class_typedef(type);
        for (auto& nested : type.container_element_types)
            bind_type(nested, scope);
        for (auto& actual : type.interface_parameter_actuals) {
            if (actual.type)
                bind_type(*actual.type, scope);
        }
        for (auto& owner : type.class_owner)
            bind_owner(owner, scope);
        if (type.associative_index_metadata) {
            auto index = sv::type_reference_from_associative_index_metadata(
                *type.associative_index_metadata);
            bind_type(index, scope);
            refuse_constant_index_type(index, scope, resolver);
            type.associative_index = index.target;
            type.associative_index_metadata
                = sv::make_associative_index_metadata(index);
        } else if (type.associative_index) {
            sv::TypeReference index;
            index.target = *type.associative_index;
            bind_type(index, scope);
            type.associative_index = index.target;
        }
    }

    // "The this keyword shall only be used within non-static class methods,
    // constraints, inlined constraint methods, or covergroups embedded
    // within classes" (IEEE 1800-2023 8.11): FSIM-SV-SEM-483 at each other
    // `this` (`this`, `this.m`), the operand of `type(this)` included (owner
    // Q-m45-26). `this` is a keyword, so its spelling is lexical. Class
    // constraints and covergroups keep records of their own; the operands of
    // an inline constraint are exempt. A `this` is checked against the
    // nearest callable body or class scope it is in: a static method's body,
    // or the class itself (a property's type or initializer), is an error.
    void check_this_contexts(const std::vector<sv::ClassDeclaration>& classes,
        const std::vector<sv::Declaration>& declarations,
        const std::vector<sv::Expression>& expressions)
    {
        std::unordered_set<std::uint32_t> class_scopes;
        std::unordered_set<std::uint32_t> static_methods;
        for (const auto& declaration : classes) {
            class_scopes.insert(declaration.scope.value());
            for (const auto& method : declaration.methods) {
                if (method.static_method) {
                    static_methods.insert(method.declaration.value());
                }
            }
        }
        // The body scope of each callable -> whether it is a static method.
        std::unordered_map<std::uint32_t, bool> callable_scopes;
        for (const auto& declaration : declarations) {
            if (declaration.callable && declaration.nested_scope) {
                callable_scopes.emplace(declaration.nested_scope->value(),
                    static_methods.contains(declaration.id.value()));
            }
        }
        std::unordered_set<std::uint32_t> inline_constraint;
        for (const auto& expression : expressions) {
            if (expression.marker
                != support::ExpressionMarker::sv_inline_constraint)
                continue;
            std::vector<semantic::ExpressionId> pending {
                expression.operands.begin(), expression.operands.end()
            };
            while (!pending.empty()) {
                const auto id = pending.back();
                pending.pop_back();
                if (!inline_constraint.insert(id.value()).second)
                    continue;
                const auto view = design_.find_expression(id);
                if (view && view->systemverilog != nullptr)
                    pending.insert(pending.end(),
                        view->systemverilog->operands.begin(),
                        view->systemverilog->operands.end());
            }
        }
        const auto& scopes = design_.semantics.scopes();
        for (const auto& expression : expressions) {
            // Only a `this` the source writes: the class resolver's own
            // receivers of implicit member references (a property
            // initializer reading another property, 8.8) have no source
            // token (Name::source_order zero).
            if (expression.kind != sv::ExpressionKind::name
                || !expression.referenced_name
                || expression.referenced_name->source_order == 0U
                || inline_constraint.contains(expression.id.value()))
                continue;
            const auto segments
                = semantic::systemverilog_dotted_segments(expression.text);
            if (segments.empty() || segments.front() != "this")
                continue;
            std::optional<bool> static_method;
            bool in_class = false;
            for (std::optional<semantic::ScopeId> scope { expression.scope };
                 scope && scope->valid() && scope->value() < scopes.size();
                 scope = scopes[scope->value()].parent) {
                if (const auto callable = callable_scopes.find(scope->value());
                    callable != callable_scopes.end()) {
                    static_method = callable->second;
                    break;
                }
                if (class_scopes.contains(scope->value())) {
                    in_class = true;
                    break;
                }
            }
            if (static_method ? !*static_method : !in_class)
                continue;
            diagnostics_.error("FSIM-SV-SEM-483",
                static_method
                    ? "'this' is used in a static class method (IEEE "
                      "1800-2023 8.11)"
                    : "'this' is used in a class outside a non-static method, "
                      "constraint or covergroup (IEEE 1800-2023 8.11)",
                source_span(expression.source));
        }
    }

    // "The expression shall not be evaluated and shall not contain any
    // hierarchical references or references to elements of dynamic
    // objects" (IEEE 1800-2023 6.23): FSIM-SV-SEM-482 at the first such
    // reference of each type operator's operand, once names are bound.
    void check_type_operators()
    {
        std::unordered_set<std::uint32_t> checked;
        for (const auto operand : type_operators_) {
            if (!checked.insert(operand.value()).second)
                continue;
            // A foreach loop variable's type (12.7.3) is no type operator
            // written in the source: its element may be one of a dynamic
            // object.
            if (const auto view = design_.find_expression(operand);
                view && view->systemverilog != nullptr
                && view->systemverilog->marker
                    == support::ExpressionMarker::sv_foreach_index)
                continue;
            std::vector<semantic::ExpressionId> pending { operand };
            while (!pending.empty()) {
                const auto id = pending.back();
                pending.pop_back();
                const auto view = design_.find_expression(id);
                if (!view || view->systemverilog == nullptr)
                    continue;
                const auto& node = *view->systemverilog;
                if (const auto reason = type_operator_reference(node)) {
                    diagnostics_.error("FSIM-SV-SEM-482",
                        "the type operator's expression contains " + *reason
                            + " (IEEE 1800-2023 6.23)",
                        source_span(node.source));
                    break;
                }
                // The operand of an element select is classified with it.
                if (node.kind == sv::ExpressionKind::index
                    && node.operands.size() == 2U) {
                    pending.push_back(node.operands.back());
                    continue;
                }
                pending.insert(
                    pending.end(), node.operands.begin(), node.operands.end());
            }
        }
        type_operators_.clear();
    }

    // "The number of loop variables shall not be greater than the number of
    // dimensions of the array variable" (IEEE 1800-2023 12.7.3): every
    // foreach statement, called or not, by the foreach plan once names are
    // bound (FSIM-SV-SEM-420), a property through a class handle as the
    // property is declared. A type parameter is not followed to its
    // default: a collection whose dimensions it decides is checked by each
    // specialization's plan where it is elaborated, and only there.
    void check_foreach_positions(std::span<const sv::Expression> expressions)
    {
        const auto synthesized = [&](const semantic::DeclarationId id) {
            const auto declaration = design_.find_declaration(id);
            return declaration && declaration->systemverilog != nullptr
                && declaration->systemverilog->synthesized;
        };
        for (const auto& condition : expressions) {
            if (condition.kind != sv::ExpressionKind::call
                || condition.marker != support::ExpressionMarker::sv_foreach)
                continue;
            const auto* unit = scope_unit(condition.scope);
            if (unit == nullptr)
                continue;
            const semantic::CompiledDesignResolver resolver { design_, unit->id };
            const auto effective = [&](const sv::TypeReference& type,
                                       const semantic::ScopeId scope) {
                if (type.qualifier.type_parameter)
                    return type;
                return resolver.effective_systemverilog_type(type, scope)
                    .value_or(type);
            };
            semantic::SystemVerilogExpressionTypeContext context;
            context.expression = [&](const semantic::ExpressionId id)
                -> const sv::Expression* {
                const auto view = design_.find_expression(id);
                return view ? view->systemverilog : nullptr;
            };
            context.declared_type = [&](const semantic::DeclarationId id)
                -> std::optional<sv::TypeReference> {
                const auto declaration = design_.find_declaration(id);
                if (!declaration || declaration->systemverilog == nullptr
                    || !declaration->systemverilog->type
                    || declaration->systemverilog->form
                        == sv::DeclarationForm::typedef_declaration
                    || declaration->systemverilog->form
                        == sv::DeclarationForm::type_parameter)
                    return std::nullopt;
                return effective(*declaration->systemverilog->type,
                    declaration->systemverilog->scope);
            };
            context.effective = effective;
            context.class_property = [&resolver](const sv::Expression& record) {
                return semantic::systemverilog_class_property_type(
                    resolver, record);
            };
            const auto plan = semantic::systemverilog_foreach_plan(
                context, condition, synthesized);
            const auto positions
                = semantic::systemverilog_foreach_positions(condition);
            if (plan && plan->rank && positions > *plan->rank)
                diagnostics_.error("FSIM-SV-SEM-420",
                    "a foreach loop has " + std::to_string(positions)
                        + " loop-variable positions, but its array has "
                        + std::to_string(*plan->rank) + " dimensions",
                    source_span(condition.source));
        }
    }

    // The declared type of the data object a bound name or a chain of
    // element selects over one denotes, and how many selects there are.
    std::optional<sv::TypeReference> selected_object_type(
        const sv::Expression& node, std::size_t& selects) const
    {
        const sv::Expression* current = &node;
        selects = 0U;
        while (current->kind == sv::ExpressionKind::index
            && current->operands.size() == 2U) {
            const auto prefix = design_.find_expression(current->operands.front());
            if (!prefix || prefix->systemverilog == nullptr)
                return std::nullopt;
            current = prefix->systemverilog;
            ++selects;
        }
        if (current->kind != sv::ExpressionKind::name || !current->referenced_name
            || !current->referenced_name->selected)
            return std::nullopt;
        const auto declaration
            = design_.find_declaration(*current->referenced_name->selected);
        if (!declaration || declaration->systemverilog == nullptr
            || !declaration->systemverilog->type)
            return std::nullopt;
        return *declaration->systemverilog->type;
    }

    std::optional<std::string> type_operator_reference(
        const sv::Expression& node) const
    {
        if (node.kind == sv::ExpressionKind::class_property)
            return "a reference to a property of a class object";
        if (node.kind == sv::ExpressionKind::index) {
            std::size_t selects { };
            auto type = selected_object_type(node, selects);
            for (; type && selects > 0U; --selects) {
                if (type->container_form
                    && (*type->container_form == sv::TypeForm::dynamic_array
                        || *type->container_form == sv::TypeForm::queue
                        || *type->container_form
                            == sv::TypeForm::associative_array)
                    && type->unpacked_dimensions.empty())
                    return "a reference to an element of a dynamic array, "
                           "queue or associative array";
                type = semantic::systemverilog_element_type(*type);
            }
            return std::nullopt;
        }
        if (node.kind != sv::ExpressionKind::name
            || (node.referenced_name && node.referenced_name->selected)
            || (node.referenced_name && !node.referenced_name->components.empty()))
            return std::nullopt;
        const auto segments = semantic::systemverilog_dotted_segments(node.text);
        if (segments.size() < 2U)
            return std::nullopt;
        // `s.m`: a member of a structure, union or interface object is
        // neither; any other first segment (an instance, a generate block,
        // a class handle, `this`) makes a hierarchical reference or a
        // reference into a dynamic object.
        if (support::systemverilog_running_object(segments.front()))
            return "a reference to a property of a class object";
        const auto* unit = scope_unit(node.scope);
        if (unit == nullptr)
            return std::nullopt;
        {
            const semantic::CompiledDesignResolver resolver { design_, unit->id };
            const auto id = resolver
                                .resolve_systemverilog(segments.front(),
                                    node.scope,
                                    [](const semantic::CompiledDeclarationView& candidate) {
                                        return candidate.systemverilog != nullptr
                                            && candidate.systemverilog->type
                                                   .has_value();
                                    })
                                .unique();
            const auto declaration = id ? design_.find_declaration(*id) : std::nullopt;
            if (declaration && declaration->systemverilog != nullptr) {
                const auto& type = *declaration->systemverilog->type;
                if (type.class_identity.empty()
                    && type.value_form != sv::TypeForm::class_handle)
                    return std::nullopt;
                return "a reference to a property of a class object";
            }
        }
        return "a hierarchical reference";
    }

    semantic::CompiledDesign& design_;
    diagnostic::Engine& diagnostics_;
    std::unique_ptr<NameCensus> census_;
    // The sources of the ambiguous names and types already reported.
    std::unordered_set<std::uint32_t> reported_ambiguous_;
    std::vector<semantic::ExpressionId> type_operators_;
    std::unordered_map<std::uint32_t, semantic::ScopeId> semantic_type_scopes_;
    // The scopes of the units, generate blocks and classes.
    std::unordered_set<std::uint32_t> item_scopes_;
};

} // namespace

bool prepare_compiled_systemverilog_environment(frontend::ParsedDesign& parsed,
    const semantic::CompiledDesign& imported, diagnostic::Engine& diagnostics)
{
    return SourceEnvironment { imported, diagnostics }.prepare(parsed);
}

bool resolve_compiled_systemverilog_environment(semantic::CompiledDesign& design,
    diagnostic::Engine& diagnostics)
{
    return LinkedEnvironment { design, diagnostics }.resolve();
}

} // namespace fsim::app::application_detail
