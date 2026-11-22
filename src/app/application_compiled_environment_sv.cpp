// SPDX-License-Identifier: Apache-2.0
#include "application_compiled_environment_sv.hpp"
#include "application_compiled_source.hpp"

#include "fsim/frontend/class_resolution.hpp"
#include "fsim/frontend/class_specialization_selection.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/support/stack_growth.hpp"

#include <algorithm>
#include <array>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <string_view>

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

struct SourceScope {
    const frontend::DesignUnit* unit { };
    // The package imports of a compilation-unit ($unit) class.
    const std::vector<frontend::SystemVerilogImport>* imports { };
    // Block imports are searched from the innermost lexical scope outwards,
    // before the enclosing design-unit or compilation-unit imports.
    std::vector<const support::RareVector<frontend::SystemVerilogImport>*>
        block_imports;
    std::string library { "work" };
    std::string class_identity;
    std::map<std::string, ClassTypeView, std::less<>> objects;
    std::map<std::string, const frontend::Type*, std::less<>> aliases;
    std::set<std::string, std::less<>> local_classes;
};

// BD2 E2 shadow (verify only): the 2ca63ec8 loops over every SystemVerilog
// unit visited the packages named `name` in table order; the indexed loops
// visit the named units and apply the kind test.
void shadow_package_candidates(
    const semantic::CompiledDesign& design, const std::string_view name)
{
    if (!semantic::detail::verify_lookup_shadow()) {
        return;
    }
    const auto& units = design.systemverilog_units();
    std::vector<std::uint32_t> old_positions;
    for (std::size_t position = 0; position < units.size(); ++position) {
        if (units[position].kind == sv::UnitKind::package
            && units[position].name == name) {
            old_positions.push_back(static_cast<std::uint32_t>(position));
        }
    }
    std::vector<std::uint32_t> positions;
    for (const auto position : design.systemverilog_units_named(name)) {
        if (units[position].kind == sv::UnitKind::package) {
            positions.push_back(position);
        }
    }
    if (old_positions != positions) {
        semantic::detail::lookup_shadow_mismatch(
            "application_compiled_environment_sv.cpp: compiled package "
            "candidates by name");
    }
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
            const auto prefix = std::string { effective_library(unit.library) }
                + "::" + unit.name;
            for (auto& declaration : unit.systemverilog_classes)
                collect_class(declaration, prefix);
        }
        for (auto& declaration : parsed.systemverilog_classes) {
            auto prefix = std::string { effective_library(declaration.library) }
                + "::$unit";
            if (!declaration.compilation_unit_identity.empty())
                prefix += "@" + declaration.compilation_unit_identity;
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
        const auto unit_scope = [&](frontend::DesignUnit& unit) {
            SourceScope scope;
            scope.unit = &unit;
            scope.library = effective_library(unit.library);
            for (const auto& declaration : unit.systemverilog_classes)
                scope.local_classes.insert(declaration.name);
            if (const auto found = unit_classes.find(
                    { scope.library, unit.compilation_unit_identity });
                found != unit_classes.end()) {
                for (const auto* declaration : found->second)
                    scope.local_classes.insert(declaration->name);
            }
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
                // compilation-unit class.
                std::set<std::string, std::less<>> old_classes;
                for (const auto& declaration : unit.systemverilog_classes)
                    old_classes.insert(declaration.name);
                for (const auto& declaration : parsed.systemverilog_classes) {
                    if (effective_library(declaration.library) == scope.library
                        && declaration.compilation_unit_identity
                            == unit.compilation_unit_identity)
                        old_classes.insert(declaration.name);
                }
                if (old_classes != scope.local_classes) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_compiled_environment_sv.cpp:prepare: "
                        "compilation-unit classes of a unit");
                }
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
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every
                // parsed unit.
                std::map<std::string, const frontend::Type*, std::less<>>
                    old_aliases;
                for (const auto& unit : parsed.units) {
                    if (unit.language != frontend::Language::SystemVerilog2017
                        || unit.compilation_unit_identity
                            != declaration.compilation_unit_identity)
                        continue;
                    for (const auto& alias : unit.type_aliases)
                        old_aliases.insert_or_assign(alias.name, &alias.type);
                }
                if (old_aliases != scope.aliases) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_compiled_environment_sv.cpp:prepare: "
                        "typedefs of a class's compilation unit");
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
        for (auto& unit : parsed.units) {
            if (unit.language != frontend::Language::SystemVerilog2017)
                continue;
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
        }
        for (auto& declaration : parsed.systemverilog_classes)
            prepare_class(declaration, compilation_unit_scope(declaration));
        return !diagnostics_.has_error();
    }

private:
    void error(std::string code, std::string message,
        const frontend::SourceSpan& source)
    {
        diagnostics_.error(std::move(code), std::move(message),
            source_span(source));
    }

    const sv::Unit* package(std::string_view library,
        std::string_view name, const frontend::SourceSpan& source)
    {
        if (const auto selected = resolver_.find_systemverilog_package(
                library, name))
            return selected->systemverilog;
        const sv::Unit* selected { };
        shadow_package_candidates(imported_, name);
        for (const auto position : imported_.systemverilog_units_named(name)) {
            const auto& candidate = imported_.systemverilog_units()[position];
            if (candidate.kind != sv::UnitKind::package)
                continue;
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
                + provider.library + "::" + provider.name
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

    template<typename Lookup>
    auto visible(std::string_view spelling, const SourceScope& scope,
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
        const auto separator = spelling.rfind("::");
        if (separator != std::string_view::npos) {
            append(result, spelling.substr(0, separator),
                spelling.substr(separator + 2U));
            return result;
        }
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

    // The first imported class (table order) with this canonical identity.
    const sv::ClassDeclaration* imported_class(
        const std::string_view identity) const
    {
        const auto positions
            = imported_.systemverilog_classes_with_identity(identity);
        const auto* const result = positions.empty()
            ? nullptr
            : &imported_.systemverilog_hir.classes()[positions.front()];
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find over every
            // imported class.
            const auto old_found
                = std::ranges::find(imported_.systemverilog_hir.classes(),
                    identity, &sv::ClassDeclaration::canonical_identity);
            const auto* const old_result
                = old_found == imported_.systemverilog_hir.classes().end()
                ? nullptr
                : &*old_found;
            if (old_result != result) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_compiled_environment_sv.cpp:imported_class: "
                    "class by canonical identity");
            }
        }
        return result;
    }

    const sv::ClassDeclaration* named_class(std::string_view spelling,
        const SourceScope& scope, const frontend::SourceSpan& source,
        const std::uint64_t source_order = 0U)
    {
        if (const auto* const found = imported_class(spelling))
            return found;
        if (scope.local_classes.contains(spelling))
            return nullptr;
        auto found = visible(spelling, scope, source,
            [&](auto library, auto package_name, auto member) {
                return resolver_.resolve_systemverilog_package_class(
                    library, package_name, member).candidates;
            }, source_order);
        if (found.size() > 1U) {
            error("FSIM-SV-CLASS-004", "compiled class '"
                + std::string { spelling } + "' is ambiguous in import scope", source);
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
        const auto* owner = named_class(view.identity, scope, source);
        if (owner == nullptr)
            return std::nullopt;
        frontend::SystemVerilogClassSelection result;
        result.name = owner->name;
        result.declaration_identity = owner->canonical_identity;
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
                const auto package_end = view.identity.rfind("::");
                const auto* named = package_end == std::string::npos ? nullptr
                    : named_class(view.identity.substr(0, package_end + 2U) + value->text,
                          scope, source);
                if (named == nullptr || !named->parameters.empty())
                    return std::nullopt;
                auto nested = std::make_shared<frontend::SystemVerilogClassSelection>();
                nested->name = named->name;
                nested->declaration_identity = named->canonical_identity;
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
            if (specialization && library_registry(specialization->declaration_identity))
                return specialization->declaration_identity;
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
    std::optional<RegistryCall> registry_call(std::string_view text,
        const ClassOwnerSelection& selection,
        const SourceScope& scope, const frontend::SourceSpan& source)
    {
        const auto member_separator = text.rfind("::");
        if (member_separator == std::string_view::npos || member_separator == 0U)
            return std::nullopt;
        const auto member = text.substr(member_separator + 2U);
        const auto alias_separator = text.rfind("::", member_separator - 1U);
        if (alias_separator == std::string_view::npos)
            return std::nullopt;
        const auto alias_name = text.substr(alias_separator + 2U,
            member_separator - alias_separator - 2U);
        const auto class_name = text.substr(0, alias_separator);
        const auto* const specialization = chain_first_specialization(selection);
        const auto name = specialization != nullptr
            ? specialization->named_type : std::string { class_name };
        RegistryCall result;
        const sv::ClassDeclaration* compiled { };
        const frontend::SystemVerilogClassDeclaration* local { };
        if ((compiled = named_class(name, scope, source)) != nullptr) {
            result.canonical = compiled->canonical_identity;
        } else if ((local = source_class(name, scope)) != nullptr) {
            result.canonical = local->canonical_identity;
        } else if (specialization == nullptr) {
            ClassOwnerSelection typedef_selection;
            if (const auto alias = scope.aliases.find(name);
                alias != scope.aliases.end()
                && !alias->second->systemverilog_class_declaration.empty()) {
                result.canonical = alias->second->systemverilog_class_declaration;
                // The alias's type is carried without a copy; the parsed
                // design that owns it outlives the call.
                result.owner = ClassOwnerSelection { std::shared_ptr<void> { }, alias->second };
                compiled = named_class(result.canonical, scope, source);
                if (compiled == nullptr)
                    local = source_class(result.canonical, scope);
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
                *selection, result.canonical);
        return result;
    }

    // The class a typedef visible in `scope` names (IEEE 1800-2023 6.18),
    // with the selection a class scope through it makes: `typedef C#(4) T;
    // T::m()` selects C#(4) as `C#(4)::m()` does (8.23, 8.25.1).
    const sv::ClassDeclaration* typedef_class(std::string_view spelling,
        const SourceScope& scope, const frontend::SourceSpan& source,
        ClassOwnerSelection* selection = nullptr)
    {
        if (spelling.find_first_of("#:") != std::string_view::npos)
            return nullptr;
        const auto* named = named_declaration(spelling, scope, source);
        if (named == nullptr || !named->declared_type)
            return nullptr;
        const auto definition = imported_.find_type(*named->declared_type);
        if (!definition || definition->systemverilog == nullptr)
            return nullptr;
        const auto specialization
            = library_class_specialization(definition->systemverilog->base, scope, source);
        if (!specialization)
            return nullptr;
        const auto* owner = named_class(specialization->declaration_identity, scope, source);
        if (owner != nullptr && selection != nullptr)
            *selection = frontend::systemverilog_class_specialization_owner(
                *specialization, source);
        return owner;
    }

    const sv::Declaration* named_declaration(std::string_view spelling,
        const SourceScope& scope, const frontend::SourceSpan& source,
        const std::uint64_t source_order = 0U)
    {
        const auto found = visible(spelling, scope, source,
            [&](auto library, auto package_name, auto member) {
                return resolver_.resolve_systemverilog_package_member(
                    library, package_name, member).candidates;
            }, source_order);
        if (found.size() != 1U)
            return nullptr;
        const auto declaration = imported_.find_declaration(found.front());
        return declaration ? declaration->systemverilog : nullptr;
    }

    const frontend::SystemVerilogClassDeclaration* source_class(
        std::string_view spelling, const SourceScope& scope) const
    {
        const auto find = [&](const std::string& identity) {
            const auto selected = source_classes_.find(identity);
            return selected == source_classes_.end() ? nullptr : selected->second;
        };
        if (const auto* exact = find(std::string { spelling }))
            return exact;
        if (spelling.find("::") != std::string_view::npos)
            return find(scope.library + "::" + std::string { spelling });
        auto lexical = scope.class_identity;
        while (!lexical.empty()) {
            if (const auto* selected = find(lexical + "::" + std::string { spelling }))
                return selected;
            const auto separator = lexical.rfind("::");
            if (separator == std::string::npos)
                break;
            lexical.resize(separator);
        }
        if (scope.unit != nullptr) {
            if (const auto* selected = find(scope.library + "::" + scope.unit->name
                    + "::" + std::string { spelling }))
                return selected;
            auto unit_scope = scope.library + "::$unit";
            if (!scope.unit->compilation_unit_identity.empty())
                unit_scope += "@" + scope.unit->compilation_unit_identity;
            if (const auto* selected = find(unit_scope + "::" + std::string { spelling }))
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
                    return find(scope.library + "::" + import.package + "::"
                        + std::string { spelling });
            }
            const frontend::SystemVerilogClassDeclaration* selected { };
            for (const auto& import : imports) {
                if (!import.name.empty())
                    continue;
                const auto* candidate = find(scope.library + "::" + import.package
                    + "::" + std::string { spelling });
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
        if (type.named_type.empty() || type.systemverilog_virtual_interface)
            return { &type, nullptr, type.systemverilog_class_declaration };
        if (const auto alias = scope.aliases.find(type.named_type);
            alias != scope.aliases.end()) {
            if (alias->second != &type) {
                type.systemverilog_class_declaration
                    = alias->second->systemverilog_class_declaration;
                // A typedef of a class specialization names that
                // specialization (IEEE 1800-2017 8.25, 6.18).
                if (type.systemverilog_class_parameter_actuals.empty()) {
                    type.systemverilog_class_parameter_actuals
                        = alias->second->systemverilog_class_parameter_actuals;
                }
            }
        } else if (const auto* source_declaration = source_class(type.named_type, scope)) {
            type.systemverilog_class_name = type.named_type;
            type.systemverilog_class_declaration = source_declaration->canonical_identity;
        } else if (const auto* class_declaration = named_class(type.named_type, scope,
                       type.named_type_span, type.systemverilog_source_order)) {
            type.systemverilog_class_name = type.named_type;
            type.systemverilog_class_declaration = class_declaration->canonical_identity;
        } else if (const auto* named = named_declaration(type.named_type,
                       scope, type.named_type_span,
                       type.systemverilog_source_order)) {
            if (named->type)
                type.systemverilog_class_declaration = compiled_type(*named->type).identity;
            if (named->declared_type) {
                const auto definition = imported_.find_type(*named->declared_type);
                if (definition && definition->systemverilog != nullptr) {
                    type.systemverilog_class_declaration
                        = compiled_type(definition->systemverilog->base).identity;
                    // A typedef of a specialization names it (6.18, 8.25).
                    if (type.systemverilog_class_parameter_actuals.empty()) {
                        if (const auto selected = library_class_specialization(
                                definition->systemverilog->base, scope, type.named_type_span))
                            type.systemverilog_class_parameter_actuals
                                = frontend::systemverilog_class_specialization_actuals(
                                    *selected, type.named_type_span);
                    }
                }
            }
        }
        return { &type, nullptr, type.systemverilog_class_declaration };
    }

    template<typename Declarations>
    void declarations(Declarations& input, SourceScope& scope)
    {
        for (auto& declaration : input) {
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
            if constexpr (requires { declaration.default_type; }) {
                if (declaration.default_type)
                    source_type(*declaration.default_type, scope);
                if (declaration.kind == frontend::ParameterKind::Type)
                    scope.aliases.insert_or_assign(declaration.name, &declaration.type);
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
        const std::string& prefix)
    {
        declaration.canonical_identity = prefix + "::" + declaration.name;
        source_classes_.emplace(declaration.canonical_identity, &declaration);
        for (auto& nested : declaration.nested_classes)
            collect_class(nested, declaration.canonical_identity);
    }

    // The classes a source class extends or implements (IEEE 1800-2023
    // 8.13, 8.26): a compiled class, else a source class that leads the
    // chain on to a library class.
    void relate_class(frontend::SystemVerilogClassDeclaration& declaration,
        SourceScope scope)
    {
        scope.class_identity = declaration.canonical_identity;
        const auto relation = [&](frontend::SystemVerilogClassBase& base) {
            if (const auto* selected = named_class(base.name, scope, base.span))
                base.declaration_identity = selected->canonical_identity;
            else if (const auto* local = source_class(base.name, scope);
                local != nullptr && base.declaration_identity.empty())
                base.declaration_identity = local->canonical_identity;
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
        for (auto& nested : declaration.nested_classes)
            prepare_class(nested, scope);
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
        for (auto& sensitivity : process.sensitivities) {
            expression(sensitivity.expression, scope);
            if (sensitivity.guard)
                expression(*sensitivity.guard, scope);
        }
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
            if (const auto* local = source_class(type->named_type, scope))
                declaration = local->canonical_identity;
            else if (const auto* compiled = named_class(type->named_type, scope, type->named_type_span))
                declaration = compiled->canonical_identity;
        }
        return { type, nullptr, std::move(declaration) };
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
    std::string uvm_report_intrinsic(std::string_view name, const SourceScope& scope,
        const frontend::SourceSpan& source)
    {
        // A method of the enclosing class of that name is the one called.
        if (name.find("::") == std::string_view::npos
            && !scope.class_identity.empty()
            && method(scope.class_identity, name) != nullptr)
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
        const auto named = [&](const std::string& spelling) {
            if (const auto* compiled = named_class(spelling, scope, source))
                return "class:" + compiled->canonical_identity;
            if (const auto* local = source_class(spelling, scope))
                return "class:" + local->canonical_identity;
            return "packed:" + spelling;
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
                type = named(spelling);
        } else if (actual.value.kind == frontend::ExpressionKind::Identifier) {
            type = named(actual.value.text);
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
        mark_expression(output,
            selected->static_storage
                ? support::ExpressionMarker::sv_static_property
                : support::ExpressionMarker::sv_property,
            selected->canonical_identity,
            selected->owner_identity);
        output.operands.clear();
        if (!selected->static_storage)
            output.operands.push_back(std::move(receiver));
        auto result = compiled_type(selected->type);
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
            output.operands.erase(output.operands.begin());
        auto result = method_result(*selected);
        annotate(output, result);
        return result;
    }

    ClassTypeView expression(frontend::Expression& input, const SourceScope& scope,
        const ClassTypeView& expected = { })
    {
        if (!input.valid())
            return { };
        if (input.marker == support::ExpressionMarker::sv_new
            && !expected.identity.empty()) {
            if (const auto* owner = named_class(expected.identity, scope, input.span)) {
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
                const auto type = expression(receiver, scope);
                if (!type.identity.empty()) {
                    const auto member = input.text.substr(dot + 1U);
                    if (property(type.identity, member) == nullptr)
                        return source_property(type.identity, member, scope);
                    return bind_property(input, std::move(receiver), type, member, scope, false);
                }
            }
            const auto separator = input.text.rfind("::");
            if (separator != std::string::npos) {
                // `C#(8)::p` is the static property of that specialization,
                // and `typedef C#(8) T; T::p` the same one (IEEE 1800-2023
                // 6.18, 8.23, 8.25.1).
                const auto owner_name = std::string_view { input.text }.substr(0, separator);
                const auto* const specialization
                    = chain_first_specialization(input.systemverilog_class_selection);
                ClassOwnerSelection owner_selection;
                const auto* owner = named_class(specialization != nullptr
                        ? std::string_view { specialization->named_type } : owner_name,
                    scope, input.span);
                if (owner != nullptr && specialization != nullptr) {
                    owner_selection = frontend::systemverilog_class_scope_owner(
                        *input.systemverilog_class_selection, owner->canonical_identity);
                } else if (owner == nullptr && specialization == nullptr) {
                    owner = typedef_class(owner_name, scope, input.span, &owner_selection);
                }
                if (owner != nullptr) {
                    const auto member = input.text.substr(separator + 2U);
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
            if (const auto* declaration = named_declaration(input.text, scope, input.span)) {
                if (declaration->type)
                    return compiled_type(*declaration->type);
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
        if (input.text.starts_with('.') && !operands.empty()
            && !operands.front().identity.empty()) {
            const auto member = input.text.substr(1U);
            return bind_method(input, operands.front(), member, scope, false);
        }
        if (input.marker == support::ExpressionMarker::sv_select
            && operands.size() == 1U && !operands.front().identity.empty()) {
            const auto member = input.marker_argument;
            if (property(operands.front().identity, member) == nullptr)
                return source_property(operands.front().identity, member, scope);
            auto receiver = input.operands.front();
            return bind_property(input, std::move(receiver), operands.front(), member, scope, false);
        }
        const auto separator = input.text.rfind("::");
        // `X::type_id::create(name, parent)` creates an X through the factory
        // registry the UVM utility macros declare (IEEE 1800.2-2020 8.2.4):
        // X is a class, a specialization or a typedef of either, whose
        // `type_id` typedef denotes a registry class of the verified UVM
        // library. Any other `type_id` is an ordinary class member.
        if (const auto registered = registry_call(
                input.text, input.systemverilog_class_selection, scope, input.span)) {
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
        if (separator != std::string::npos) {
            // `C#(...)::m(...)` selects a specialization of class C (8.25.1).
            const auto owner_name = std::string_view { input.text }.substr(0, separator);
            const auto* const specialization
                = chain_first_specialization(input.systemverilog_class_selection);
            if (const auto* owner = named_class(specialization != nullptr
                        ? std::string_view { specialization->named_type } : owner_name,
                    scope, input.span)) {
                const auto member = input.text.substr(separator + 2U);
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
                            *input.systemverilog_class_selection, owner->canonical_identity)))
                    return { nullptr, nullptr, owner->canonical_identity };
                auto result = bind_method(input, { nullptr, nullptr, owner->canonical_identity },
                    member, scope, true);
                if (specialization != nullptr) {
                    input.systemverilog_class_owner = frontend::systemverilog_class_scope_owner(
                        *input.systemverilog_class_selection, owner->canonical_identity);
                }
                return result;
            }
            // `typedef C#(4) T; T::f()` selects C#(4) (8.23, 8.25.1).
            if (ClassOwnerSelection aliased_selection;
                const auto* aliased = typedef_class(
                    owner_name, scope, input.span, &aliased_selection)) {
                const auto member = input.text.substr(separator + 2U);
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
            if (const auto alias = scope.aliases.find(owner_name);
                alias != scope.aliases.end()
                && library_registry(alias->second->systemverilog_class_declaration)) {
                const auto member = input.text.substr(separator + 2U);
                if (const auto* registry = named_class(
                        alias->second->systemverilog_class_declaration, scope, input.span);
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
        if (auto intrinsic = uvm_report_intrinsic(input.text, scope, input.span);
            !intrinsic.empty()) {
            const bool query = intrinsic == "@uvm-report-enabled";
            const bool object = intrinsic == "@uvm-report-object";
            // The root's report object keeps its library type, so the
            // report macros call its methods.
            ClassTypeView result;
            if (object) {
                if (const auto* declaration = named_declaration(input.text, scope, input.span))
                    result = compiled_type(declaration->callable->return_type);
            }
            mark_expression(input, support::ExpressionMarker::sv_static_method,
                std::move(intrinsic));
            input.call_result_width = query ? 32U : object ? 64U : 0U;
            input.call_result_signed = query;
            input.call_result_domain = frontend::ValueDomain::Bit2;
            return result;
        }
        if (const auto* declaration = named_declaration(input.text, scope, input.span)) {
            if (declaration->callable)
                return compiled_type(declaration->callable->return_type);
        }
        return { };
    }

    void task(frontend::Statement& input, const SourceScope& scope)
    {
        const auto dot = input.task_name.rfind('.');
        const auto separator = input.task_name.rfind("::");
        const sv::ClassMethod* selected { };
        frontend::Expression receiver;
        bool static_access = dot == std::string::npos;
        if (!static_access) {
            receiver = { frontend::ExpressionKind::Identifier,
                input.task_name.substr(0, dot), { }, input.span };
            const auto type = expression(receiver, scope);
            if (!type.identity.empty())
                selected = method(type.identity, std::string_view { input.task_name }.substr(dot + 1U));
        } else if (const auto registered = registry_call(input.task_name,
                       input.systemverilog_task_class_selection, scope, input.span);
                   registered && registered->role == support::UvmRole::registry_create) {
            // `C#(3)::type_id::create(...);` discards the created handle
            // and lowers as the expression form does, keeping the
            // specialization the type expression denotes (IEEE 1800-2023
            // 8.25, 6.22.1; IEEE 1800.2-2020 8.2.4.2).
            frontend::Expression call { frontend::ExpressionKind::Call,
                input.task_name, { }, input.span };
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
        } else if (separator != std::string::npos) {
            // `C#(...)::m` selects a specialization of class C (8.25.1).
            auto owner_name = std::string_view { input.task_name }.substr(0, separator);
            const auto* const specialization
                = chain_first_specialization(input.systemverilog_task_class_selection);
            const auto member = std::string_view { input.task_name }.substr(separator + 2U);
            if (const auto* owner = named_class(specialization != nullptr
                        ? std::string_view { specialization->named_type } : owner_name,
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
                        *input.systemverilog_task_class_selection, owner->canonical_identity);
                    if (selection.systemverilog_class_owner)
                        input.value = std::move(selection);
                }
            } else if (ClassOwnerSelection aliased_selection;
                       const auto* aliased = typedef_class(
                           owner_name, scope, input.span, &aliased_selection)) {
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
            if (static_access && separator == std::string::npos) {
                if (auto intrinsic = uvm_report_intrinsic(input.task_name, scope, input.span);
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
        const bool base_constructor = !static_access
            && receiver.text == "super"
            && dot != std::string::npos
            && std::string_view { input.task_name }.substr(dot + 1U) == "new";
        mark_task(input,
            base_constructor ? support::ExpressionMarker::sv_base_constructor
                : selected->static_method
                ? support::ExpressionMarker::sv_static_task
                : support::ExpressionMarker::sv_task,
            selected->canonical_identity);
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
        const auto* declaration = named_declaration(input.task_name, scope, input.span);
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
        const sv::Unit* unit { };
        if (const auto* const unit_scope = imported_.find_scope(declaration->scope)) {
            if (const auto owner = imported_.find_unit(unit_scope->unit);
                owner && owner->systemverilog != nullptr
                && owner->systemverilog->scope == declaration->scope)
                unit = owner->systemverilog;
        }
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find over every
            // unit.
            const auto old_unit = std::ranges::find(
                hir.units(), declaration->scope, &sv::Unit::scope);
            const sv::Unit* const old_pointer
                = old_unit == hir.units().end() ? nullptr : &*old_unit;
            if (old_pointer != unit) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_compiled_environment_sv.cpp:run_test: unit "
                    "by scope");
            }
        }
        const auto role_class = [&](const support::UvmRole role)
            -> const sv::ClassDeclaration* {
            const sv::ClassDeclaration* answer = nullptr;
            for (const auto position :
                imported_.systemverilog_classes_with_role(role)) {
                if (!hir.classes()[position].forward_declaration) {
                    answer = &hir.classes()[position];
                    break;
                }
            }
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over
                // every class.
                const auto found = std::ranges::find_if(hir.classes(),
                    [&](const sv::ClassDeclaration& item) {
                        return !item.forward_declaration
                            && item.uvm_role == role;
                    });
                const sv::ClassDeclaration* const old_answer
                    = found == hir.classes().end() ? nullptr : &*found;
                if (old_answer != answer) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_compiled_environment_sv.cpp:run_test: "
                        "first class of a role");
                }
            }
            return answer;
        };
        const auto* phase = role_class(support::UvmRole::phase);
        const auto* component = role_class(support::UvmRole::component);
        if (unit == nullptr || phase == nullptr || component == nullptr) {
            error("FSIM-SV-CLASS-013", "UVM run_test could not be prepared: "
                "the library declares no uvm_phase or uvm_component", input.span);
            return;
        }
        frontend::UvmRunTestNames names;
        names.phase_class = unit->name + "::" + phase->name;
        names.component_class = unit->name + "::" + component->name;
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
        expression(input.loop_initial, scope);
        expression(input.loop_limit, scope);
        expression(input.loop_update_target, scope);
        expression(input.file_handle, scope);
        for (auto& argument : input.task_arguments)
            expression(argument, scope);
        for (auto& output : input.output_values)
            expression(output.value, scope);
        // The source form of each display argument, which the frontend
        // resolves as the same expression as its output value.
        for (auto& argument : input.output_arguments)
            expression(argument, scope);
        for (auto& sensitivity : input.sensitivities) {
            expression(sensitivity.expression, scope);
            if (sensitivity.guard)
                expression(*sensitivity.guard, scope);
        }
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
                bind_package(import.package.spelling, unit, import.source, true);
            for (auto& item : unit.exports) {
                if (item.package.spelling != "*")
                    bind_package(item.package.spelling, unit, item.source, true);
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
                bind_package(
                    import.package.spelling, *owner, import.source, true);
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
            const auto declaration = design_.find_declaration(type.declaration);
            if (!declaration || declaration->systemverilog == nullptr)
                continue;
            const auto scope = declaration->systemverilog->scope;
            bind_type(type.base, scope);
            for (auto& member : type.members)
                bind_type(member.type, scope);
            if (type.container && type.container->associative_index)
                bind_type(*type.container->associative_index, scope);
        }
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
        // A type actual with packed dimensions over a package type
        // (`m #(t [1:0])`) composes as a declaration does.
        for (auto& instance : instances) {
            for (auto& actual : instance.parameters) {
                if (actual.type && actual.type->packed_over_named_type)
                    bind_type(*actual.type, instance.scope);
            }
        }
        for (auto& expression : expressions) {
            if (expression.referenced_name)
                bind_name(*expression.referenced_name, expression.scope);
            bind_pattern_type(expression);
        }
        for (auto& statement : statements)
            bind_name(statement.task, statement.scope);
        design_.refresh_lookup_indexes();
        return !diagnostics_.has_error();
    }

private:
    diagnostic::SourceSpan source_span(semantic::SourceSpanId id) const
    {
        return compiled_source_span(design_.semantics, id);
    }

    const sv::Unit* scope_unit(semantic::ScopeId scope) const
    {
        if (!scope.valid() || scope.value() >= design_.semantics.scopes().size())
            return nullptr;
        const auto unit = design_.find_unit(design_.semantics.scopes()[scope.value()].unit);
        return unit ? unit->systemverilog : nullptr;
    }

    const sv::Unit* package(const sv::Unit& owner, std::string_view spelling,
        semantic::SourceSpanId source, bool required)
    {
        semantic::CompiledDesignResolver resolver { design_, owner.id };
        if (const auto provider = resolver.find_systemverilog_package(owner.library, spelling))
            return provider->systemverilog;
        if (spelling.find("::") != std::string_view::npos) {
            if (required)
                diagnostics_.error("FSIM-SV-PACKAGE-002", "compiled package '"
                    + std::string { spelling } + "' was not found", source_span(source));
            return nullptr;
        }
        const sv::Unit* selected { };
        shadow_package_candidates(design_, spelling);
        for (const auto position : design_.systemverilog_units_named(spelling)) {
            const auto& candidate = design_.systemverilog_units()[position];
            if (candidate.kind != sv::UnitKind::package)
                continue;
            if (selected != nullptr) {
                diagnostics_.error("FSIM-SV-PACKAGE-001", "compiled package '"
                    + std::string { spelling } + "' is ambiguous between libraries '"
                    + selected->library + "' and '" + candidate.library + "'",
                    source_span(source));
                return nullptr;
            }
            selected = &candidate;
        }
        if (selected == nullptr && required)
            diagnostics_.error("FSIM-SV-PACKAGE-002", "compiled package '"
                + std::string { spelling } + "' was not found", source_span(source));
        return selected;
    }

    void bind_package(std::string& spelling, const sv::Unit& owner,
        semantic::SourceSpanId source, bool required)
    {
        const auto* provider = package(owner, spelling, source, required);
        if (provider == nullptr)
            return;
        if (provider->compatibility_profile != owner.compatibility_profile) {
            diagnostics_.error("FSIM-FE-STANDARD-003", "compiled SystemVerilog package '"
                + provider->library + "::" + provider->name
                + "' was analyzed with compatibility profile '"
                + provider->compatibility_profile + "' but the referencing unit uses '"
                + owner.compatibility_profile + "'", source_span(source));
        }
        spelling = std::string { effective_library(provider->library) }
            + "::" + provider->name;
    }

    void qualify_member(std::string& spelling, const sv::Unit& owner,
        semantic::SourceSpanId source)
    {
        const auto separator = spelling.rfind("::");
        if (separator == std::string::npos)
            return;
        auto qualifier = spelling.substr(0, separator);
        const auto* provider = package(owner, qualifier, source, false);
        if (provider == nullptr)
            return;
        bind_package(qualifier, owner, source, false);
        spelling = qualifier + spelling.substr(separator);
    }

    void bind_name(sv::Name& name, semantic::ScopeId scope)
    {
        const auto* unit = scope_unit(scope);
        if (unit == nullptr || name.spelling.empty() || name.spelling.starts_with('@'))
            return;
        qualify_member(name.spelling, *unit, name.source);
        semantic::CompiledDesignResolver resolver { design_, unit->id };
        const auto resolved = resolver.resolve_systemverilog_name(name, scope, { }, false);
        if (resolved.status == semantic::CompiledResolutionStatus::ambiguous) {
            diagnostics_.error("FSIM-SV-PACKAGE-003", "name '" + name.spelling
                + "' is ambiguous in package import scope", source_span(name.source));
            return;
        }
        if (resolved.status == semantic::CompiledResolutionStatus::unique) {
            name.selected = resolved.unique();
            name.overloads = resolved.candidates;
        }
    }

    // An assignment pattern with a type prefix (`T'{...}`) has the type its
    // name selects from the pattern's scope (IEEE 1800-2023 10.9), looked
    // up like any type name: a local, module or package typedef, an
    // imported one or a package-qualified one. Left unresolved when no type
    // is found, which the pattern's lowering reports.
    void bind_pattern_type(sv::Expression& expression)
    {
        if (expression.kind != sv::ExpressionKind::assignment_pattern
            || expression.nominal_type.empty()
            || expression.nominal_type_target)
            return;
        const auto* unit = scope_unit(expression.scope);
        if (unit == nullptr)
            return;
        auto spelling = expression.nominal_type;
        qualify_member(spelling, *unit, expression.source);
        semantic::CompiledDesignResolver resolver { design_, unit->id };
        if (const auto id = resolver
                .resolve_systemverilog_named_type(
                    spelling, expression.scope, false, 0U)
                .unique()) {
            const auto declaration = design_.find_declaration(*id);
            if (declaration && declaration->systemverilog != nullptr
                && declaration->systemverilog->declared_type)
                expression.nominal_type_target
                    = *declaration->systemverilog->declared_type;
        }
    }

    void bind_type(sv::TypeReference& type, semantic::ScopeId scope)
    {
        const auto* unit = scope_unit(scope);
        if (unit == nullptr)
            return;
        qualify_member(type.target.spelling, *unit, type.target.source);
        semantic::CompiledDesignResolver resolver { design_, unit->id };
        if (!type.target.target.valid() && type.names_type()
            && !sv::names_builtin_type(type)) {
            const auto resolved = resolver.resolve_systemverilog_named_type(type.target.spelling, scope, false,
                type.source_order);
            if (resolved.status == semantic::CompiledResolutionStatus::ambiguous) {
                diagnostics_.error("FSIM-SV-PACKAGE-003", "type '" + type.target.spelling
                    + "' is ambiguous in package import scope", source_span(type.target.source));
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
            && !type.composed_over.spelling.empty()) {
            qualify_member(type.composed_over.spelling, *unit,
                type.composed_over.source);
            if (const auto id = resolver
                    .resolve_systemverilog_named_type(
                        type.composed_over.spelling, scope, false,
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
            const auto resolved = resolver.resolve_systemverilog_class(type.target.spelling, scope, false,
                type.source_order);
            if (const auto* declaration = resolved.unique()) {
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
        for (auto& nested : type.container_element_types)
            bind_type(nested, scope);
        for (auto& actual : type.interface_parameter_actuals) {
            if (actual.type)
                bind_type(*actual.type, scope);
        }
        if (type.associative_index_metadata) {
            auto index = sv::type_reference_from_associative_index_metadata(
                *type.associative_index_metadata);
            bind_type(index, scope);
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

    semantic::CompiledDesign& design_;
    diagnostic::Engine& diagnostics_;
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
