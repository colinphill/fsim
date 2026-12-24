// SPDX-License-Identifier: Apache-2.0
#include "application_systemverilog_hir_internal.hpp"
#include "application_internal.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/support/systemverilog_literal.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {
namespace sv = semantic::sv;
namespace systemverilog_hir_detail {

    namespace sv = semantic::sv;

    [[nodiscard]] std::string nested_alternative_discriminator(
        const std::string_view parent, const std::string_view child)
    {
        if (parent.empty())
            return std::string { child };
        return std::string { parent } + "/" + std::string { child };
    }

    [[nodiscard]] sv::UnitKind unit_kind(
        const frontend::UnitKind kind) noexcept
    {
        switch (kind) {
        case frontend::UnitKind::SystemVerilogPackage:
            return sv::UnitKind::package;
        case frontend::UnitKind::SystemVerilogInterface:
            return sv::UnitKind::interface;
        case frontend::UnitKind::SystemVerilogProgram:
            return sv::UnitKind::program;
        case frontend::UnitKind::SystemVerilogConfiguration:
            return sv::UnitKind::configuration;
        case frontend::UnitKind::SystemVerilogBind:
            return sv::UnitKind::bind;
        default:
            return sv::UnitKind::module;
        }
    }

    [[nodiscard]] sv::Direction direction(
        const frontend::PortDirection value) noexcept
    {
        switch (value) {
        case frontend::PortDirection::Input:
            return sv::Direction::input;
        case frontend::PortDirection::Output:
            return sv::Direction::output;
        case frontend::PortDirection::Inout:
            return sv::Direction::inout;
        case frontend::PortDirection::Ref:
            return sv::Direction::ref;
        default:
            return sv::Direction::unknown;
        }
    }

    [[nodiscard]] sv::EdgeKind edge_kind(
        const frontend::EdgeKind value) noexcept
    {
        switch (value) {
        case frontend::EdgeKind::Positive:
            return sv::EdgeKind::positive;
        case frontend::EdgeKind::Negative:
            return sv::EdgeKind::negative;
        default:
            return sv::EdgeKind::any;
        }
    }

    [[nodiscard]] sv::ConcurrentAssertionKind concurrent_assertion_kind(
        const frontend::SystemVerilogConcurrentAssertionKind kind) noexcept
    {
        switch (kind) {
        case frontend::SystemVerilogConcurrentAssertionKind::Assume:
            return sv::ConcurrentAssertionKind::assumption;
        case frontend::SystemVerilogConcurrentAssertionKind::Cover:
            return sv::ConcurrentAssertionKind::cover;
        case frontend::SystemVerilogConcurrentAssertionKind::Restrict:
            return sv::ConcurrentAssertionKind::restriction;
        default:
            return sv::ConcurrentAssertionKind::assertion;
        }
    }

    [[nodiscard]] sv::AssertionRegion assertion_region(
        const frontend::SystemVerilogAssertionRegion region) noexcept
    {
        switch (region) {
        case frontend::SystemVerilogAssertionRegion::Observed:
            return sv::AssertionRegion::observed;
        case frontend::SystemVerilogAssertionRegion::Reactive:
            return sv::AssertionRegion::reactive;
        default:
            return sv::AssertionRegion::preponed;
        }
    }

    [[nodiscard]] sv::Lifetime lifetime(
        const bool automatic,
        const bool explicit_lifetime) noexcept
    {
        if (automatic) {
            return sv::Lifetime::automatic;
        }
        return explicit_lifetime
            ? sv::Lifetime::static_lifetime
            : sv::Lifetime::implicit;
    }

    namespace {
    // The types `simple` that package `package` provides (IEEE 1800-2023
    // 26.3, 26.6): its own declaration, else what it exports of the
    // packages it imports. Appends each distinct type once.
    void collect_systemverilog_package_types(
        const sv::Hir& hir, SystemVerilogModelSymbols& symbols,
        const support::SymbolId owner_library, const sv::Unit& package,
        const support::SymbolId simple,
        std::unordered_set<std::uint32_t>& visiting,
        std::vector<semantic::TypeId>& candidates)
    {
        if (!visiting.insert(package.id.value()).second) {
            return;
        }
        if (const auto direct = symbols.named(package.scope, simple);
            !direct.empty()) {
            candidates.push_back(direct.front());
            visiting.erase(package.id.value());
            return;
        }
        const auto all = support::systemverilog_symbol("*");
        for (const auto& exported : package.exports) {
            if ((exported.package.symbol == all && exported.member)
                || (exported.member && exported.member->symbol != simple)) {
                continue;
            }
            for (const auto& imported : package.imports) {
                if ((exported.package.symbol != all
                        && exported.package.symbol != imported.package.symbol)
                    || (imported.member && imported.member->symbol != simple)) {
                    continue;
                }
                if (const auto* source
                    = symbols.package(owner_library, imported.package.symbol)) {
                    collect_systemverilog_package_types(hir, symbols,
                        owner_library, *source, simple, visiting, candidates);
                }
            }
        }
        visiting.erase(package.id.value());
    }

    [[nodiscard]] semantic::TypeId unique_systemverilog_type(
        std::vector<semantic::TypeId>& candidates)
    {
        std::ranges::sort(candidates, { },
            [](const semantic::TypeId id) { return id.value(); });
        const auto unique = std::ranges::unique(candidates);
        candidates.erase(unique.begin(), unique.end());
        return candidates.size() == 1U ? candidates.front()
                                       : semantic::TypeId { };
    }

    [[nodiscard]] const semantic::Unit* systemverilog_scope_owner(
        const semantic::Model& model, const semantic::ScopeId scope)
    {
        if (!scope.valid() || scope.value() >= model.scopes().size()) {
            return nullptr;
        }
        const auto owner = model.scopes()[scope.value()].unit;
        return owner.value() < model.units().size()
            ? &model.units()[owner.value()]
            : nullptr;
    }
    } // namespace

    semantic::TypeId find_systemverilog_package_type(
        const semantic::Model& model,
        const sv::Hir& hir,
        SystemVerilogModelSymbols& symbols,
        const semantic::ScopeId scope,
        const support::SymbolId package,
        const support::SymbolId simple) noexcept
    {
        const auto* owner = systemverilog_scope_owner(model, scope);
        if (owner == nullptr || !package.valid() || !simple.valid()) {
            return { };
        }
        const auto library = symbols.library(*owner);
        const auto* unit = symbols.package(library, package);
        if (unit == nullptr) {
            return { };
        }
        std::vector<semantic::TypeId> candidates;
        std::unordered_set<std::uint32_t> visiting;
        collect_systemverilog_package_types(
            hir, symbols, library, *unit, simple, visiting, candidates);
        return unique_systemverilog_type(candidates);
    }

    semantic::TypeId find_enclosing_systemverilog_class_type(
        const semantic::Model& model,
        const sv::Hir& hir,
        SystemVerilogModelSymbols& symbols,
        const semantic::ScopeId scope,
        const support::ScopedName& written_name,
        const std::unordered_map<std::uint32_t, support::SymbolId>*
            class_bodies) noexcept
    {
        const auto written = systemverilog_type_name(written_name);
        if (!written.qualifier.valid()) {
            return { };
        }
        for (auto visible = std::optional { scope }; visible
             && visible->valid() && visible->value() < model.scopes().size();
             visible = model.scopes()[visible->value()].parent) {
            if (class_bodies != nullptr) {
                const auto body = class_bodies->find(visible->value());
                if (body == class_bodies->end()
                    || body->second != written.qualifier) {
                    continue;
                }
                const auto member = symbols.named(*visible, written.simple);
                return member.empty() ? semantic::TypeId { } : member.front();
            }
            const auto found = symbols.hir_class_by_scope(*visible);
            if (found == SystemVerilogModelSymbols::npos
                || hir.classes()[found].symbol != written.qualifier) {
                continue;
            }
            // A type parameter's type is its formal's declared type; a
            // typedef of the class is named in the class scope.
            for (const auto& parameter : hir.classes()[found].parameters) {
                if (!parameter.type_parameter
                    || parameter.symbol != written.simple) {
                    continue;
                }
                const auto* const formal
                    = hir.find_declaration(parameter.declaration);
                return formal != nullptr && formal->declared_type
                    ? *formal->declared_type
                    : semantic::TypeId { };
            }
            const auto member = symbols.named(*visible, written.simple);
            return member.empty() ? semantic::TypeId { } : member.front();
        }
        return { };
    }

    semantic::TypeId find_systemverilog_hir_type(
        const semantic::Model& model,
        const sv::Hir& hir,
        SystemVerilogModelSymbols& symbols,
        const semantic::ScopeId scope,
        const SystemVerilogTypeName& name,
        const std::uint64_t source_order) noexcept
    {
        // An anonymous type has no name; an empty spelling names nothing.
        if (!name.whole.valid()) {
            return { };
        }
        auto visible_scope = std::optional { scope };
        while (visible_scope) {
            if (const auto local = symbols.named(*visible_scope, name.whole);
                !local.empty()) {
                return local.front();
            }
            if (!visible_scope->valid()
                || visible_scope->value() >= model.scopes().size()) {
                break;
            }
            visible_scope = model.scopes()[visible_scope->value()].parent;
        }
        if (name.qualifier.valid()) {
            return name.names_package
                ? find_systemverilog_package_type(
                      model, hir, symbols, scope, name.qualifier, name.simple)
                : semantic::TypeId { };
        }
        const auto* semantic_owner = systemverilog_scope_owner(model, scope);
        if (semantic_owner == nullptr) {
            return { };
        }
        // BD2 E1 R2: the first HIR unit with the owner's id, indexed.
        const auto owner_position
            = symbols.hir_unit_position(semantic_owner->id);
        if (owner_position == SystemVerilogModelSymbols::npos) {
            return { };
        }
        const auto owner = hir.units().begin()
            + static_cast<std::ptrdiff_t>(owner_position);
        const auto library = symbols.library(*semantic_owner);
        std::vector<semantic::TypeId> candidates;
        const auto append_package = [&](const support::SymbolId package) {
            if (const auto* unit = symbols.package(library, package)) {
                std::unordered_set<std::uint32_t> visiting;
                collect_systemverilog_package_types(hir, symbols, library,
                    *unit, name.simple, visiting, candidates);
            }
        };
        const auto before_use = [&](const sv::Import& imported) {
            return source_order == 0U || imported.source_order == 0U
                || imported.source_order < source_order;
        };
        bool explicit_import { };
        for (const auto& imported : owner->imports) {
            if (!before_use(imported) || imported.wildcard || !imported.member
                || imported.member->symbol != name.simple) {
                continue;
            }
            explicit_import = true;
            append_package(imported.package.symbol);
        }
        if (!explicit_import) {
            for (const auto& imported : owner->imports) {
                if (before_use(imported) && imported.wildcard) {
                    append_package(imported.package.symbol);
                }
            }
        }
        return unique_systemverilog_type(candidates);
    }

    SystemVerilogHirBuilder::SystemVerilogHirBuilder(
        semantic::Model& model, sv::Hir& hir)
        : model_(model)
        , hir_(hir)
        , types_(SystemVerilogTypeProjectionContext {
              model_, hir_, model_symbols_, &class_body_symbols_,
              [this](const auto type_scope, const auto& type_name,
                  const auto order) {
                  return find_type(type_scope, type_name, std::nullopt, order);
              },
              [this](const auto& span) { return source(span); },
              [this](const auto span, const auto parent, const auto detail) {
                  return origin(span, parent, detail);
              },
              [this](const auto& input, const auto scope, const auto parent) {
                  return expression(input, scope, parent);
              },
              { } })
    {
    }

    void SystemVerilogHirBuilder::add_design(const frontend::ParsedDesign& parsed)
    {
        for (std::size_t index = 0; index < parsed.units.size(); ++index) {
            const auto& unit = parsed.units[index];
            if (unit.language != frontend::Language::Vhdl2008) {
                add_unit(unit, semantic::UnitId::from_index(static_cast<std::uint32_t>(index)));
            }
        }
        for (const auto& unit : parsed.units) {
            if (unit.language == frontend::Language::SystemVerilog2017) {
                add_classes(unit.systemverilog_classes);
            }
        }
        // The imports each $unit DPI declaration added to its compilation
        // unit, by (unit position, package, member).
        std::unordered_set<std::uint64_t> dpi_unit_imports;
        std::unordered_set<std::size_t> dpi_import_units;
        for (const auto& declaration :
            parsed.systemverilog_dpi_declarations) {
            const auto library = declaration.library.empty()
                ? std::string { "work" }
                : declaration.library;
            // `library::$unit` (`$unit@cu`: one identifier).
            support::ScopedName parent_identity { { library, "$unit" } };
            if (!declaration.compilation_unit_identity.empty()) {
                parent_identity.components.back() += "@"
                    + declaration.compilation_unit_identity;
            }
            const auto scope = ensure_compilation_unit(
                declaration.span,
                library,
                declaration.compilation_unit_identity,
                declaration.standard_revision,
                declaration.verilog_compatibility_profile,
                parent_identity);
            const auto parent = model_.scopes().at(scope.value()).unit;
            // A $unit DPI declaration sees the packages imported where it
            // is declared (IEEE 1800-2023 26.3), as a $unit class does
            // (class_parent_scope), so its formal and result types select
            // those packages' declarations.
            if (const auto position = model_symbols_.hir_unit_position(parent);
                position != SystemVerilogModelSymbols::npos
                && !declaration.compilation_unit_imports.empty()) {
                auto& unit = hir_.mutable_units()[position];
                if (dpi_import_units.insert(position).second) {
                    for (const auto& existing : unit.imports) {
                        dpi_unit_imports.insert(
                            (std::uint64_t { existing.package.symbol.index() } << 32U)
                            | (existing.member ? existing.member->symbol.index() : 0U));
                    }
                }
                for (const auto& input_import :
                    declaration.compilation_unit_imports) {
                    const auto package
                        = support::systemverilog_symbol(input_import.package);
                    const auto member = input_import.name.empty()
                        ? support::SymbolId { }
                        : support::systemverilog_symbol(input_import.name);
                    if (!dpi_unit_imports.insert(
                            (std::uint64_t { package.index() } << 32U)
                            | member.index()).second) {
                        continue;
                    }
                    sv::Import imported {
                        name(input_import.package, input_import.span,
                            unit.scope),
                        input_import.name.empty()
                            ? std::nullopt
                            : std::optional<sv::Name> { name(input_import.name,
                                  input_import.span, unit.scope) },
                        input_import.name.empty(),
                        source(input_import.span) };
                    copy_import_fields(imported, input_import);
                    unit.imports.push_back(std::move(imported));
                }
            }
            hir_.mutable_dpi_declarations().push_back(dpi_declaration(
                declaration,
                scope,
                model_.units().at(parent.value()).origin));
        }
        add_classes(parsed.systemverilog_classes);
        // A DPI import's formal or result type a class declares (`C::t`,
        // IEEE 1800-2023 8.23, 35.5.6) is the typedef of the class the
        // frontend recorded by identity; the class bodies exist only now.
        const auto class_typedef = [&](sv::TypeReference& type) {
            if (type.target.target.valid() || type.class_scope.empty()) {
                return;
            }
            const auto body = class_scopes_.find(type.class_scope);
            if (body == class_scopes_.end()) {
                return;
            }
            const auto written_name = systemverilog_type_reference_name(type);
            const auto simple = systemverilog_type_name(written_name).simple;
            if (const auto declared = model_symbols_.named(body->second, simple);
                !declared.empty()) {
                type.target.target = declared.front();
            } else {
                type.target.target
                    = find_inherited_class_type(body->second, simple);
            }
            // The qualifier keeps the class's written name (TypeReference::
            // class_scope), as for every other scoped type name.
            // The identifier before the type's own (`C` of `p::C::t`).
            type.class_scope = written_name.scoped()
                ? written_name.qualifier().last()
                : support::spelled(written_name);
        };
        const auto anchor_dpi_import = [&](sv::DpiDeclaration& declaration) {
            if (declaration.direction != sv::DpiDirection::import
                || !declaration.resolved_profile) {
                return;
            }
            auto& profile = *declaration.resolved_profile;
            if (profile.return_type) {
                class_typedef(*profile.return_type);
            }
            for (auto& formal : profile.formals) {
                class_typedef(formal.type);
            }
        };
        for (auto& declaration : hir_.mutable_dpi_declarations()) {
            anchor_dpi_import(declaration);
        }
        for (auto& unit : hir_.mutable_units()) {
            for (auto& declaration : unit.dpi_declarations) {
                anchor_dpi_import(declaration);
            }
        }
        for (const auto& input : parsed.udp_declarations) {
            const auto udp_source = source(input.span);
            const auto udp_origin = model_.add_origin(
                semantic::OriginKind::parsed, udp_source, std::nullopt, input.name);
            const auto level = [](const frontend::VerilogUdpLevelSymbol value) {
                using Input = frontend::VerilogUdpLevelSymbol;
                switch (value) {
                case Input::Zero:
                    return sv::UdpLevel::zero;
                case Input::One:
                    return sv::UdpLevel::one;
                case Input::Unknown:
                    return sv::UdpLevel::unknown;
                case Input::DontCare:
                    return sv::UdpLevel::dont_care;
                case Input::Binary:
                    return sv::UdpLevel::binary;
                }
                return sv::UdpLevel::unknown;
            };
            const auto edge = [](const frontend::VerilogUdpEdgeSymbol value) {
                using Input = frontend::VerilogUdpEdgeSymbol;
                switch (value) {
                case Input::None:
                    return sv::UdpEdge::none;
                case Input::Rising:
                    return sv::UdpEdge::rising;
                case Input::Falling:
                    return sv::UdpEdge::falling;
                case Input::Positive:
                    return sv::UdpEdge::positive;
                case Input::Negative:
                    return sv::UdpEdge::negative;
                case Input::Any:
                    return sv::UdpEdge::any;
                case Input::Explicit:
                    return sv::UdpEdge::explicit_edge;
                }
                return sv::UdpEdge::none;
            };
            const auto output = [](const frontend::VerilogUdpOutputSymbol value) {
                using Input = frontend::VerilogUdpOutputSymbol;
                switch (value) {
                case Input::Zero:
                    return sv::UdpOutput::zero;
                case Input::One:
                    return sv::UdpOutput::one;
                case Input::Unknown:
                    return sv::UdpOutput::unknown;
                case Input::NoChange:
                    return sv::UdpOutput::no_change;
                }
                return sv::UdpOutput::unknown;
            };
            sv::UdpDeclaration declaration;
            declaration.language = input.language == frontend::Language::Verilog2005
                ? semantic::Language::verilog
                : semantic::Language::system_verilog;
            declaration.standard = std::string {
                frontend::to_string(input.standard_revision)
            };
            declaration.compatibility_profile = input.verilog_compatibility_profile;
            declaration.library = input.library;
            declaration.name = input.name;
            declaration.output = input.output;
            declaration.inputs = input.inputs;
            declaration.sequential = input.sequential;
            declaration.output_register = input.output_reg;
            if (input.initial_output) {
                declaration.initial_output = output(*input.initial_output);
            }
            for (const auto& input_row : input.rows) {
                sv::UdpTableRow row;
                row.source = source(input_row.span);
                if (input_row.current_state) {
                    row.current_state = level(*input_row.current_state);
                }
                row.output = output(input_row.output);
                for (const auto& input_pattern : input_row.inputs) {
                    row.inputs.push_back({ level(input_pattern.level),
                        edge(input_pattern.edge), level(input_pattern.previous),
                        level(input_pattern.current), source(input_pattern.span) });
                }
                declaration.rows.push_back(std::move(row));
            }
            declaration.time_unit = input.time_unit;
            declaration.time_precision = input.time_precision;
            declaration.source = udp_source;
            declaration.origin = udp_origin;
            hir_.mutable_udps().push_back(std::move(declaration));
        }
        if (parsed.systemverilog_covergroup_instances.size()
            != parsed.systemverilog_covergroup_instance_syntax.size()) {
            throw std::logic_error {
                "covergroup instance and syntax inventories disagree"
            };
        }
        // BD2 E1 R2: the sidecar of each runtime identity -- its first
        // record and how many there are -- from one pass over the inventory.
        std::unordered_map<std::string_view,
            std::pair<std::size_t, std::size_t>>
            syntax_by_identity;
        for (std::size_t position = 0;
            position < parsed.systemverilog_covergroup_instance_syntax.size();
            ++position) {
            auto& entry = syntax_by_identity
                [parsed.systemverilog_covergroup_instance_syntax[position]
                        .runtime_identity];
            if (entry.second++ == 0U) {
                entry.first = position;
            }
        }
        for (const auto& input : parsed.systemverilog_covergroup_instances) {
            const auto indexed = syntax_by_identity.find(input.runtime_identity);
            const auto syntax = indexed == syntax_by_identity.end()
                ? parsed.systemverilog_covergroup_instance_syntax.end()
                : parsed.systemverilog_covergroup_instance_syntax.begin()
                    + static_cast<std::ptrdiff_t>(indexed->second.first);
            if (syntax
                    == parsed.systemverilog_covergroup_instance_syntax.end()
                || indexed->second.second != 1U) {
                throw std::logic_error {
                    "covergroup instance has no unique compile-local syntax "
                    "sidecar"
                };
            }
            hir_.mutable_covergroup_instances().push_back(
                covergroup_instance(input, *syntax));
        }
        synchronize_generate_class_ownership();
        compose_constraints();
    }

    [[nodiscard]] semantic::SourceSpanId SystemVerilogHirBuilder::source(
        const frontend::SourceSpan& span)
    {
        return intern_semantic_span(model_, span);
    }

    [[nodiscard]] semantic::OriginId SystemVerilogHirBuilder::origin(
        const semantic::SourceSpanId span,
        const semantic::OriginId parent,
        const std::string_view detail)
    {
        return model_.add_origin(
            semantic::OriginKind::parsed, span, parent, std::string { detail });
    }

    [[nodiscard]] semantic::UnitId SystemVerilogHirBuilder::scope_unit(
        const semantic::ScopeId scope) const
    {
        return model_.scopes()[scope.value()].unit;
    }

    [[nodiscard]] semantic::ScopeId SystemVerilogHirBuilder::nested_scope(
        const semantic::ScopeId parent_scope,
        const std::string_view name,
        const semantic::SourceSpanId span,
        const semantic::OriginId scope_origin,
        const semantic::ScopeRole role)
    {
        return model_.add_scope(
            scope_unit(parent_scope),
            parent_scope,
            std::string { name },
            span,
            scope_origin,
            role);
    }

    [[nodiscard]] sv::Name SystemVerilogHirBuilder::name(
        const std::string_view spelling,
        const frontend::SourceSpan& span,
        const semantic::ScopeId scope,
        const std::uint64_t source_order,
        std::vector<sv::ScopeComponent> components)
    {
        auto result = systemverilog_name(std::string { spelling }, source(span));
        result.source_order = source_order;
        result.components = std::move(components);
        const auto lookup_symbol = systemverilog_lookup_symbol(result);
        auto visible_scope = std::optional<semantic::ScopeId> { scope };
        while (visible_scope) {
            const auto named = scope_symbols_.named(*visible_scope, lookup_symbol);
            result.overloads.assign(named.begin(), named.end());
            if (!result.overloads.empty()) {
                break;
            }
            if (const auto genvar = genvar_scopes_.find(*visible_scope);
                genvar != genvar_scopes_.end() && genvar->second == lookup_symbol) {
                break;
            }
            // A class scope holds the parameters it inherits before the
            // enclosing scope is searched (IEEE 1800-2023 8.13, 8.15).
            if (const auto inherited = find_inherited_class_constant(
                    *visible_scope, lookup_symbol)) {
                result.overloads.assign(1U, *inherited);
                break;
            }
            visible_scope = model_.scopes()[visible_scope->value()].parent;
        }
        if (result.overloads.size() == 1) {
            result.selected = result.overloads.front();
        }
        return result;
    }

    // The scope a name in an expression written in `scope` is looked up from.
    [[nodiscard]] semantic::ScopeId SystemVerilogHirBuilder::relation_name_scope(
        const frontend::Expression& input, const semantic::ScopeId scope) const
    {
        return relation_scope_ && relation_scope_->first == scope
                && input.kind == frontend::ExpressionKind::Identifier
                && scope_symbols_.named(scope, support::systemverilog_symbol(input.text)).empty()
            ? relation_scope_->second
            : scope;
    }

    [[nodiscard]] std::optional<semantic::ExpressionId> SystemVerilogHirBuilder::expression(
        const frontend::Expression& input,
        const semantic::ScopeId written_scope,
        const semantic::OriginId parent)
    {
        if (input.kind == frontend::ExpressionKind::Invalid) {
            return std::nullopt;
        }
        const auto scope = relation_name_scope(input, written_scope);
        const auto span = source(input.span);
        if (const auto found = expressions_.find(&input);
            found != expressions_.end()) {
            const auto* retained = hir_.find_expression(found->second);
            if (retained != nullptr
                && retained->scope == scope
                && retained->source == span
                && retained->origin.valid()
                && retained->origin.value() < model_.origins().size()
                && model_.origins()[retained->origin.value()].parent
                    == parent) {
                return found->second;
            }
            // Class callable projections are compile-local values. Their
            // storage can be reused by a later projection even though it
            // denotes a different source expression. Do not let an obsolete
            // pointer alias the earlier HIR expression.
            expressions_.erase(found);
        }
        const auto expression_origin = origin(
            span, parent, "SystemVerilog expression");
        const auto id = model_.add_expression_identity(
            scope, span, expression_origin);
        expressions_.emplace(&input, id);
        sv::Expression output;
        output.id = id;
        output.scope = scope;
        output.kind = expression_kind(input);
        output.text = input.text;
        output.source = span;
        output.origin = expression_origin;
        output.nominal_type = input.nominal_type;
        if (input.kind == frontend::ExpressionKind::Aggregate
            && !input.nominal_type.empty()) {
            // A typed pattern `p::t'{...}` keeps its type's identifiers
            // (the parser's name_components).
            support::ScopedName nominal;
            for (const auto& component : input.name_components) {
                nominal.components.push_back(component.name);
            }
            if (nominal.empty()) {
                nominal = support::scoped_name(input.nominal_type);
            }
            const auto selected_type = find_type(
                scope, nominal, std::nullopt,
                input.systemverilog_source_order);
            if (selected_type.valid()) {
                output.nominal_type_target = selected_type;
            }
        }
        output.class_identity = input.nominal_type;
        // Keep class operation identity in the primary HIR. The executable
        // completion pass can reuse this expression by source and origin.
        bind_systemverilog_class_operation(output, input);
        output.signed_value = input.kind
                == frontend::ExpressionKind::IntegerLiteral
            || (input.kind == frontend::ExpressionKind::LogicLiteral
                && support::systemverilog_based_literal_signed(input.text))
            || (input.call_result_width != 0U
                && input.call_result_signed);
        if (input.kind == frontend::ExpressionKind::Call
            && input.marker == support::ExpressionMarker::sv_clocking_event) {
            output.clocking_edge = edge_kind(
                static_cast<frontend::EdgeKind>(input.call_result_width));
        }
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
        output.decimal_literal = systemverilog_decimal_literal(
            input.systemverilog_decimal_literal);
        output.unbased_unsized = input.unbased_unsized;
        output.scalar_kind = static_cast<sv::ScalarKind>(
            input.systemverilog_scalar_kind);
        output.generated_text
            = static_cast<sv::GeneratedTextKind>(input.generated_text);
        output.pattern = static_cast<sv::PatternKind>(input.systemverilog_pattern);
        output.cast_target = input.systemverilog_cast_target;
        output.cast_builtin = input.systemverilog_cast_builtin;
        output.keyword_type = input.systemverilog_keyword_type;
        output.call_kind = systemverilog_hir_detail::systemverilog_call_kind(input);
        output.system_tf = systemverilog_hir_detail::systemverilog_system_tf(input);
        systemverilog_hir_detail::set_systemverilog_call_result(output, input);
        output.marker = input.marker;
        output.marker_argument = input.marker_argument;
        output.marker_member = input.marker_member;
        output.nominal_components = systemverilog_hir_detail::
            systemverilog_nominal_components(input);
        output.builtin_method = input.builtin_method;
        output.member_call
            = systemverilog_hir_detail::systemverilog_member_call(input, span);
        if (input.kind == frontend::ExpressionKind::Index) {
            output.hierarchical = systemverilog_hir_detail::
                systemverilog_dotted_name(input, span);
        }
        if (input.kind == frontend::ExpressionKind::Identifier
            || (input.kind == frontend::ExpressionKind::Call
                && input.marker == support::ExpressionMarker::none)) {
            output.referenced_name = name(
                input.text, input.span, scope,
                input.systemverilog_source_order,
                systemverilog_hir_detail::systemverilog_scope_components(input));
            output.referenced_name->selects_member = systemverilog_hir_detail::
                systemverilog_scope_selects_member(input.name_components);
            output.hierarchical = systemverilog_hir_detail::
                systemverilog_dotted_name(input, span);
            output.item_member = systemverilog_hir_detail::
                systemverilog_scoped_item_member(input, span);
            output.member_select = output.item_member.has_value();
            // The item of `pkg::obj.m`: its name's selection, which the
            // linker keeps through library objects (gate BE H6).
            if (const auto item_spelling = output.item_member
                        && !output.item_member->components.empty()
                    ? systemverilog_hir_detail::
                          systemverilog_scoped_item_spelling(input)
                    : std::nullopt) {
                auto item = name(*item_spelling, input.span, scope,
                    input.systemverilog_source_order,
                    systemverilog_hir_detail::systemverilog_scope_components(
                        input));
                auto& target = output.item_member->components.front().name;
                target.selected = item.selected;
                target.overloads = std::move(item.overloads);
            }
            // `C::T` in C: T itself (IEEE 1800-2023 8.25.1).
            if (!output.referenced_name->selected) {
                if (const auto scoped = systemverilog_hir_detail::
                        systemverilog_unadorned_class_scoped_name(input);
                    const auto parameter = scoped
                        ? systemverilog_hir_detail::
                              systemverilog_enclosing_class_type_parameter(
                            scoped->first, scoped->second, scope, model_, hir_,
                            [&](const semantic::ScopeId candidate) {
                                // Recorded when the class's body opens,
                                // before its members are built.
                                const auto found
                                    = class_body_symbols_.find(candidate.value());
                                return found == class_body_symbols_.end()
                                    ? support::SymbolId { }
                                    : found->second;
                            },
                            [&](const semantic::ScopeId body,
                                const support::SymbolId symbol) {
                                return scope_symbols_.named(body, symbol);
                            })
                        : std::nullopt) {
                    output.referenced_name->overloads.assign(1U, *parameter);
                    output.referenced_name->selected = *parameter;
                    output.referenced_name->class_scoped = true;
                }
            }
        }
        // A cast to a named type or a constant (`T'(e)`, `W'(e)`, IEEE
        // 1800-2023 6.24.1) names it, as in procedural code
        // (application_systemverilog_executable_hir.cpp): a parameter
        // actual's size cast is a size cast too.
        if (input.kind == frontend::ExpressionKind::Call
            && input.marker == support::ExpressionMarker::sv_cast
            && input.systemverilog_cast_target
                == support::SystemVerilogCastTarget::named) {
            std::vector<sv::ScopeComponent> components;
            for (const auto& component : input.name_components) {
                components.push_back({ component.name,
                    support::systemverilog_symbol(component.name) });
            }
            output.referenced_name = name(input.marker_argument, input.span,
                scope, input.systemverilog_source_order, std::move(components));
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
        const auto omitted = omit_systemverilog_call_arguments(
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
            const auto operand_id = expression(
                operand, scope, expression_origin);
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
                    : span;
                output.call_arguments.push_back(std::move(association));
            }
        }
        if (input.kind == frontend::ExpressionKind::Aggregate) {
            for (std::size_t index = 0; index < output.operands.size(); ++index) {
                sv::AssignmentPatternAssociation association;
                association.value = output.operands[index];
                association.source = index < input.operands.size()
                    ? source(input.operands[index].span)
                    : span;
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
                association.source = span;
                for (const auto& constraint :
                    input.aggregate_choice_expressions[index]) {
                    if (const auto constraint_id = expression(
                            constraint, scope, expression_origin)) {
                        association.choices.push_back(*constraint_id);
                    }
                }
                if (!association.choices.empty()) {
                    association.value = association.choices.front();
                    output.associations.push_back(std::move(association));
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
                association.source = span;
                for (const auto& name :
                    input.aggregate_choice_expressions[index]) {
                    if (const auto name_id = expression(
                            name, scope, expression_origin)) {
                        association.choices.push_back(*name_id);
                    }
                }
                if (!association.choices.empty()) {
                    association.value = association.choices.front();
                    output.associations.push_back(std::move(association));
                }
            }
        }
        hir_.mutable_expressions().push_back(std::move(output));
        return id;
    }

    [[nodiscard]] sv::ExpressionKind SystemVerilogHirBuilder::expression_kind(
        const frontend::Expression& expression) noexcept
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
        using Input = frontend::ExpressionKind;
        switch (expression.kind) {
        case Input::Invalid:
            return sv::ExpressionKind::invalid;
        case Input::Identifier:
            return sv::ExpressionKind::name;
        case Input::IntegerLiteral:
            return sv::ExpressionKind::integer_literal;
        case Input::BooleanLiteral:
            return sv::ExpressionKind::boolean_literal;
        case Input::LogicLiteral:
            return sv::ExpressionKind::logic_literal;
        case Input::StringLiteral:
            return sv::ExpressionKind::string_literal;
        case Input::Unary:
            return sv::ExpressionKind::unary;
        case Input::Update:
            return sv::ExpressionKind::update;
        case Input::Binary:
            return sv::ExpressionKind::binary;
        case Input::Call:
            return sv::ExpressionKind::call;
        case Input::Index:
            return sv::ExpressionKind::index;
        case Input::Slice:
            return sv::ExpressionKind::slice;
        case Input::Aggregate:
            return sv::ExpressionKind::assignment_pattern;
        case Input::Concatenation:
            return sv::ExpressionKind::concatenation;
        case Input::Replication:
            return sv::ExpressionKind::replication;
        case Input::DefaultChoice:
            return sv::ExpressionKind::default_choice;
        case Input::Conditional:
            return sv::ExpressionKind::invalid;
        case Input::Pattern:
            return sv::ExpressionKind::pattern;
        }
        return sv::ExpressionKind::invalid;
    }

    [[nodiscard]] semantic::TypeId SystemVerilogHirBuilder::find_type(
        const semantic::ScopeId scope,
        const support::ScopedName& type_name,
        const std::optional<semantic::SourceSpanId> exact_source,
        const std::uint64_t source_order)
        const noexcept
    {
        // An anonymous type has no name; an empty name names nothing.
        if (type_name.empty()) {
            return { };
        }
        // The written name, split once and interned (IEEE 1800-2023 5.6).
        const auto written = systemverilog_type_name(type_name);
        const auto before_use = [&](const std::uint64_t import_order) {
            return source_order == 0U || import_order == 0U
                || import_order < source_order;
        };
        auto visible_scope = std::optional<semantic::ScopeId> { scope };
        while (visible_scope) {
            for (const auto id : model_symbols_.named(*visible_scope, written.whole)) {
                if (!exact_source || model_.types()[id.value()].source == *exact_source) {
                    return id;
                }
            }
            if (exact_source) {
                break;
            }
            // A class scope holds the members it inherits before the
            // enclosing scope is searched (IEEE 1800-2023 8.13, 8.15).
            if (!written.qualifier.valid()) {
                if (const auto inherited = find_inherited_class_type(
                        *visible_scope, written.whole);
                    inherited.valid()) {
                    return inherited;
                }
            }
            if (!written.qualifier.valid()) {
                std::vector<semantic::TypeId> candidates;
                bool explicit_import { };
                const auto append = [&](const sv::Import& imported) {
                    const auto selected = find_systemverilog_package_type(
                        model_, hir_, model_symbols_, *visible_scope,
                        imported.package.symbol, written.simple);
                    if (selected.valid()
                        && std::ranges::find(candidates, selected)
                            == candidates.end()) {
                        candidates.push_back(selected);
                    }
                };
                for (const auto& [import_scope, imported] : statement_imports_) {
                    if (import_scope != *visible_scope || !imported.member
                        || imported.member->symbol != written.simple
                        || !before_use(imported.source_order)) {
                        continue;
                    }
                    explicit_import = true;
                    append(imported);
                }
                if (!explicit_import) {
                    for (const auto& [import_scope, imported] : statement_imports_) {
                        if (import_scope == *visible_scope && imported.wildcard
                            && before_use(imported.source_order)) {
                            append(imported);
                        }
                    }
                }
                if (explicit_import || !candidates.empty()) {
                    return candidates.size() == 1U
                        ? candidates.front()
                        : semantic::TypeId { };
                }
            }
            if (!visible_scope->valid()
                || visible_scope->value() >= model_.scopes().size()) {
                break;
            }
            visible_scope = model_.scopes()[visible_scope->value()].parent;
        }
        if (exact_source) {
            const auto found = model_symbols_.from_source(*exact_source, written.simple);
            semantic::TypeId selected;
            for (const auto id : found) {
                if (selected.valid() && selected != id) {
                    return { };
                }
                selected = id;
            }
            return selected;
        }
        if (const auto selected = find_systemverilog_hir_type(
                model_, hir_, model_symbols_, scope, written, source_order);
            selected.valid()) {
            return selected;
        }
        // An import makes the type's own name visible, not one selected
        // from a class or package (26.3).
        if (written.qualifier.valid()) {
            return { };
        }
        // The imports of the unit being built, before its HIR unit exists.
        for (const auto& imported : current_imports_) {
            if (!before_use(imported.systemverilog_source_order)) {
                continue;
            }
            if (!imported.name.empty()
                && support::systemverilog_symbol(imported.name) != written.simple) {
                continue;
            }
            if (const auto selected = find_systemverilog_package_type(model_,
                    hir_, model_symbols_, scope,
                    support::systemverilog_symbol(imported.package),
                    written.simple);
                selected.valid()) {
                return selected;
            }
        }
        return { };
    }

    [[nodiscard]] semantic::TypeId
    SystemVerilogHirBuilder::find_inherited_class_type(
        const semantic::ScopeId scope, const support::SymbolId name) const
    {
        auto base = class_base_identity_by_scope_.find(scope.value());
        if (base == class_base_identity_by_scope_.end()) {
            return { };
        }
        std::unordered_set<std::uint32_t> visited { scope.value() };
        while (base != class_base_identity_by_scope_.end()) {
            // The base class's body; a class identity some generate scopes
            // repeat names no one body.
            const auto found = class_body_scope_by_identity_.find(base->second);
            if (found == class_body_scope_by_identity_.end() || !found->second
                || !visited.insert(found->second->value()).second) {
                return { };
            }
            const auto body = *found->second;
            if (const auto declared = model_symbols_.named(body, name);
                !declared.empty()) {
                return declared.front();
            }
            base = class_base_identity_by_scope_.find(body.value());
        }
        return { };
    }

    [[nodiscard]] std::optional<semantic::DeclarationId>
    SystemVerilogHirBuilder::find_inherited_class_constant(
        const semantic::ScopeId scope, const support::SymbolId name) const
    {
        auto base = class_base_identity_by_scope_.find(scope.value());
        if (base == class_base_identity_by_scope_.end()) {
            return std::nullopt;
        }
        std::unordered_set<std::uint32_t> visited { scope.value() };
        while (base != class_base_identity_by_scope_.end()) {
            const auto found = class_body_scope_by_identity_.find(base->second);
            if (found == class_body_scope_by_identity_.end() || !found->second
                || !visited.insert(found->second->value()).second) {
                return std::nullopt;
            }
            const auto body = *found->second;
            const auto declared = scope_symbols_.named(body, name);
            if (!declared.empty()) {
                // A property, method or other member of the name is found
                // as a class member when the body is elaborated.
                const auto* record = declared.size() == 1U
                    ? hir_.find_declaration(declared.front())
                    : nullptr;
                const bool constant = record != nullptr
                    && (record->form == sv::DeclarationForm::parameter
                        || record->form == sv::DeclarationForm::local_parameter
                        || record->form == sv::DeclarationForm::type_parameter
                        || (record->form == sv::DeclarationForm::variable
                            && (record->array_parameter
                                || record->array_local_parameter)));
                return constant ? std::optional { declared.front() }
                                : std::nullopt;
            }
            base = class_base_identity_by_scope_.find(body.value());
        }
        return std::nullopt;
    }

    [[nodiscard]] semantic::ValueId SystemVerilogHirBuilder::find_value(
        const semantic::ScopeId scope,
        const std::string_view value_name,
        const semantic::SourceSpanId exact_source) const noexcept
    {
        return model_symbols_.value(
            scope, exact_source, support::systemverilog_symbol(value_name));
    }

    [[nodiscard]] sv::PackedRange SystemVerilogHirBuilder::packed_range(
        const frontend::PackedRange& range,
        const semantic::SourceSpanId span) const
    {
        return {
            range.left,
            range.right,
            std::nullopt,
            std::nullopt,
            range.descending,
            span
        };
    }

    [[nodiscard]] semantic::InstanceId SystemVerilogHirBuilder::ensure_instance(
        const frontend::Instance& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent)
    {
        const auto instance_source = source(input.span);
        semantic::InstanceId id = model_symbols_.instance(
            scope, instance_source, support::systemverilog_symbol(input.name));
        const auto instance_origin = origin(instance_source, parent, input.name);
        if (!id.valid()) {
            id = model_.add_instance(scope, input.name, input.unit_name,
                instance_source, instance_origin);
        }
        if (hir_.find_instance(id) != nullptr) {
            return id;
        }
        sv::Instance output;
        output.id = id;
        output.scope = scope;
        output.target = name(input.unit_name, input.span, scope);
        output.name = input.name;
        output.anonymous = input.anonymous;
        output.udp = input.udp_instance;
        output.array_indices = input.array_indices;
        if (input.array_left && input.array_right) {
            output.array_left = expression(
                *input.array_left, scope, instance_origin);
            output.array_right = expression(
                *input.array_right, scope, instance_origin);
        }
        for (const auto& [left, right] : input.outer_array_ranges) {
            output.outer_array_ranges.emplace_back(
                *expression(left, scope, instance_origin),
                *expression(right, scope, instance_origin));
        }
        for (const auto& input_parameter : input.parameter_overrides) {
            sv::ActualAssociation parameter;
            parameter.formal = input_parameter.name;
            parameter.source = source(input_parameter.span);
            if (input_parameter.default_box) {
                parameter.kind = sv::ActualKind::default_value;
            } else if (input_parameter.type_value) {
                parameter.kind = sv::ActualKind::type;
                parameter.type = type_reference(*input_parameter.type_value,
                    input_parameter.span, scope, instance_origin);
            } else {
                parameter.expression = expression(
                    input_parameter.value, scope, instance_origin);
            }
            output.parameters.push_back(std::move(parameter));
        }
        for (const auto& input_port : input.connections) {
            sv::ActualAssociation port;
            port.formal = input_port.port;
            port.source = source(input_port.span);
            if (input_port.kind == frontend::PortActualKind::Open) {
                port.kind = sv::ActualKind::open;
            } else if (input_port.kind == frontend::PortActualKind::Default) {
                port.kind = sv::ActualKind::default_value;
            } else {
                port.expression = expression(
                    input_port.value, scope, instance_origin);
            }
            output.ports.push_back(std::move(port));
        }
        if (input.udp_delay) {
            output.udp_delay = instance_delay(
                *input.udp_delay, scope, instance_origin);
        }
        if (input.drive_strength) {
            output.drive_zero = static_cast<std::uint8_t>(
                input.drive_strength->zero);
            output.drive_one = static_cast<std::uint8_t>(
                input.drive_strength->one);
        }
        using Drive = frontend::VerilogUnconnectedDrive;
        output.unconnected_drive = input.unconnected_drive == Drive::Pull0
            ? sv::UnconnectedDrive::pull_zero
            : input.unconnected_drive == Drive::Pull1
            ? sv::UnconnectedDrive::pull_one
            : sv::UnconnectedDrive::none;
        output.source = instance_source;
        output.origin = instance_origin;
        hir_.mutable_instances().push_back(std::move(output));
        return id;
    }

    [[nodiscard]] semantic::ProcessId SystemVerilogHirBuilder::add_process_skeleton(
        const frontend::Process& input,
        const semantic::ScopeId parent_scope,
        const semantic::OriginId parent_origin)
    {
        const auto process_source = source(input.span);
        const auto process_name = input.name.empty()
            ? "<process>"
            : input.name;
        const auto process_origin = origin(
            process_source, parent_origin, process_name);
        const auto process_scope = nested_scope(
            parent_scope, process_name, process_source, process_origin,
            input.name.empty() ? semantic::ScopeRole::unnamed_process
                               : semantic::ScopeRole::named);
        const auto id = model_.add_process_identity(
            process_scope,
            process_name,
            process_source,
            process_origin);
        std::vector<semantic::DeclarationId> unused;
        add_children(
            input.constants,
            process_scope,
            process_origin,
            unused,
            &SystemVerilogHirBuilder::add_parameter);
        add_children(
            input.type_aliases,
            process_scope,
            process_origin,
            unused,
            &SystemVerilogHirBuilder::add_type_declaration);
        add_children(
            input.variables,
            process_scope,
            process_origin,
            unused,
            &SystemVerilogHirBuilder::add_variable);
        add_children(
            input.functions,
            process_scope,
            process_origin,
            unused,
            &SystemVerilogHirBuilder::add_function);
        return id;
    }

    [[nodiscard]] sv::Alias SystemVerilogHirBuilder::add_alias(
        const frontend::SystemVerilogAliasDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent,
        const std::size_t index)
    {
        sv::Alias output;
        output.source = source(input.span);
        output.origin = origin(
            output.source, parent,
            "$alias$" + std::to_string(index + 1U));
        for (const auto& terminal : input.terminals) {
            const auto terminal_expression = expression(
                terminal, scope, output.origin);
            if (terminal_expression) {
                output.terminals.push_back(*terminal_expression);
            }
        }
        return output;
    }

    [[nodiscard]] sv::LetDeclaration SystemVerilogHirBuilder::add_let(
        const frontend::SystemVerilogLetDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent)
    {
        sv::LetDeclaration output;
        output.name = input.name;
        output.source = source(input.span);
        output.origin = origin(output.source, parent, output.name);
        for (const auto& input_port : input.ports) {
            sv::LetPort port;
            port.name = input_port.name;
            port.source = source(input_port.span);
            if (input_port.type) {
                port.type = type_reference(
                    *input_port.type, input_port.span, scope, output.origin);
            }
            if (input_port.default_value) {
                port.default_value = expression(
                    *input_port.default_value, scope, output.origin);
            }
            output.ports.push_back(std::move(port));
        }
        const auto let_expression = expression(
            input.expression, scope, output.origin);
        if (let_expression) {
            output.expression = *let_expression;
        }
        return output;
    }

    [[nodiscard]] std::optional<sv::Defparam>
    SystemVerilogHirBuilder::add_defparam(
        const frontend::VerilogDefparamDeclaration& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent)
    {
        sv::Defparam output;
        output.source = source(input.span);
        output.origin = origin(output.source, parent, "defparam");
        const auto value = expression(input.value, scope, output.origin);
        if (!value) {
            return std::nullopt;
        }
        output.value = *value;
        for (const auto& input_segment : input.path) {
            sv::DefparamPathSegment segment;
            segment.name = input_segment.name;
            segment.source = source(input_segment.span);
            for (const auto& input_index : input_segment.indices) {
                if (const auto index = expression(
                        input_index, scope, output.origin)) {
                    segment.indices.push_back(*index);
                }
            }
            output.path.push_back(std::move(segment));
        }
        return output;
    }

    void SystemVerilogHirBuilder::add_generate_body(
        const frontend::GenerateBody& input,
        sv::GenerateRegion& output)
    {
        for (std::size_t index = 0;
            index < input.systemverilog_aliases.size(); ++index) {
            output.aliases.push_back(add_alias(
                input.systemverilog_aliases[index], output.scope,
                output.origin, index));
        }
        for (const auto& input_let : input.systemverilog_lets) {
            output.lets.push_back(add_let(
                input_let, output.scope, output.origin));
        }
        std::vector<Pending> pending;
        queue_declarations(input, output.scope, output.origin, pending);
        std::stable_sort(pending.begin(), pending.end(), pending_less);
        for (auto& item : pending) {
            output.declarations.push_back(item.build());
        }
        const auto first_class = hir_.classes().size();
        add_classes(
            input.systemverilog_classes, output.scope, output.declaration,
            output.alternative_discriminator);
        for (std::size_t index = first_class;
            index < hir_.classes().size(); ++index) {
            const auto& declaration = hir_.classes()[index];
            if (declaration.generate_owner == output.declaration) {
                output.class_declarations.push_back(
                    sv::class_declaration_identity(declaration));
            }
        }
        for (const auto& instance : input.instances) {
            output.instances.push_back(ensure_instance(
                instance, output.scope, output.origin));
        }
        for (const auto& process : input.processes) {
            output.processes.push_back(add_process_skeleton(
                process, output.scope, output.origin));
        }
        for (const auto& input_declaration :
            input.systemverilog_assertion_declarations) {
            output.assertion_declarations.push_back(assertion_declaration(
                input_declaration, output.scope, output.origin));
        }
        for (std::size_t index = 0;
            index < input.published_concurrent_assertions.size(); ++index) {
            output.concurrent_assertions.push_back(concurrent_assertion(
                input.published_concurrent_assertions[index], index,
                output.origin));
        }
        for (const auto& input_defparam : input.verilog_defparams) {
            if (auto defparam = add_defparam(
                    input_defparam, output.scope, output.origin)) {
                output.defparams.push_back(std::move(*defparam));
            }
        }
        for (const auto& input_clocking :
            input.systemverilog_clocking_blocks) {
            output.clocking_blocks.push_back(clocking_block(
                input_clocking, output.scope, output.origin));
        }
        for (const auto& nested : input.generate_regions) {
            output.nested.push_back(add_generate(
                nested, output.scope, output.origin,
                output.alternative_discriminator));
        }
    }

    [[nodiscard]] sv::GenerateRegion SystemVerilogHirBuilder::add_generate(
        const frontend::GenerateRegion& input,
        const semantic::ScopeId parent_scope,
        const semantic::OriginId parent_origin,
        std::string alternative_discriminator)
    {
        const bool owns_scope = !input.then_scope.empty();
        const auto label = owns_scope
            ? input.then_scope
            : "<generate>";
        const auto declaration_id = add_declaration_record(
            parent_scope,
            sv::DeclarationForm::generated,
            semantic::DeclarationKind::generate,
            label,
            input.span,
            parent_origin);
        const auto declaration_source = declaration(declaration_id).source;
        const auto declaration_origin = declaration(declaration_id).origin;
        sv::GenerateRegion output;
        output.declaration = declaration_id;
        output.scope = owns_scope
            ? nested_scope(
                  parent_scope, label, declaration_source, declaration_origin)
            : parent_scope;
        switch (input.kind) {
        case frontend::GenerateKind::StaticBlock:
            output.kind = sv::GenerateKind::block;
            break;
        case frontend::GenerateKind::Conditional:
            output.kind = sv::GenerateKind::conditional;
            break;
        case frontend::GenerateKind::Iterative:
            output.kind = sv::GenerateKind::iterative;
            break;
        case frontend::GenerateKind::Selection:
            output.kind = sv::GenerateKind::selection;
            break;
        }
        output.label = input.then_scope;
        output.gate_array = input.gate_array;
        if (input.gate_array) {
            output.gate_array_left = expression(
                input.gate_array_left, output.scope, declaration_origin);
            output.gate_array_right = expression(
                input.gate_array_right, output.scope, declaration_origin);
        }
        output.alternative_label = input.else_scope;
        output.alternative_discriminator
            = std::move(alternative_discriminator);
        output.iterator = input.variable;
        if (owns_scope && output.kind == sv::GenerateKind::iterative
            && !input.variable.empty()) {
            genvar_scopes_.insert_or_assign(
                output.scope, support::systemverilog_symbol(input.variable));
        }
        output.initial = expression(
            input.initial, output.scope, declaration_origin);
        output.condition = expression(
            input.condition, output.scope, declaration_origin);
        output.iteration = expression(
            input.iteration, output.scope, declaration_origin);
        output.source = declaration_source;
        output.origin = declaration_origin;
        if (owns_scope) {
            declaration(declaration_id).nested_scope = output.scope;
        }
        add_generate_body(input.then_body, output);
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
            || !input.else_body.concurrent_statements.empty()
            || !input.else_body.processes.empty()
            || !input.else_body.instances.empty()
            || !input.else_body.generate_regions.empty()
            || !input.else_body.verilog_defparams.empty()
            || !input.else_body.systemverilog_clocking_blocks.empty()) {
            frontend::GenerateRegion synthetic;
            synthetic.kind = frontend::GenerateKind::StaticBlock;
            const auto alternative_scope = input.else_scope.empty()
                ? label + ".else"
                : input.else_scope;
            const bool shares_scope = owns_scope
                && alternative_scope == input.then_scope;
            synthetic.then_scope = shares_scope
                ? std::string { }
                : alternative_scope;
            synthetic.then_body = input.else_body;
            synthetic.span = input.span;
            output.nested.push_back(add_generate(
                synthetic,
                shares_scope ? output.scope : parent_scope,
                declaration_origin,
                nested_alternative_discriminator(
                    output.alternative_discriminator, "else")));
        }
        for (std::size_t alternative_index = 0;
            alternative_index < input.alternatives.size();
            ++alternative_index) {
            const auto& alternative = input.alternatives[alternative_index];
            sv::GenerateAlternative converted;
            converted.source = source(alternative.span);
            converted.label = alternative.scope;
            converted.is_default = alternative.is_default;
            for (const auto& choice : alternative.choices) {
                const auto left = expression(
                    choice.left, output.scope, declaration_origin);
                if (!left) {
                    continue;
                }
                sv::GenerateChoice converted_choice;
                converted_choice.left = *left;
                converted_choice.descending = choice.descending;
                converted_choice.source = source(choice.span);
                if (choice.right) {
                    converted_choice.right = expression(
                        *choice.right, output.scope, declaration_origin);
                }
                converted.choices.push_back(
                    std::move(converted_choice));
            }
            frontend::GenerateRegion synthetic;
            synthetic.kind = frontend::GenerateKind::StaticBlock;
            const auto alternative_scope = alternative.scope.empty()
                ? label + ".alternative"
                : alternative.scope;
            const bool shares_scope = owns_scope
                && alternative_scope == input.then_scope;
            synthetic.then_scope = shares_scope
                ? std::string { }
                : alternative_scope;
            synthetic.then_body = alternative.body;
            synthetic.span = alternative.span;
            auto nested = add_generate(
                synthetic,
                shares_scope ? output.scope : parent_scope,
                declaration_origin,
                nested_alternative_discriminator(
                    output.alternative_discriminator,
                    "case-" + std::to_string(alternative_index)));
            converted.scope = nested.scope;
            converted.alternative_discriminator
                = nested.alternative_discriminator;
            converted.class_declarations
                = nested.class_declarations;
            output.nested.push_back(std::move(nested));
            output.alternatives.push_back(std::move(converted));
        }
        declaration(declaration_id).children = output.declarations;
        return output;
    }

    template <typename Input, typename Builder>
    void SystemVerilogHirBuilder::queue(
        const std::vector<Input>& inputs,
        const std::size_t category,
        const semantic::ScopeId scope,
        const semantic::OriginId parent,
        std::vector<Pending>& pending,
        Builder builder)
    {
        for (std::size_t index = 0; index < inputs.size(); ++index) {
            const auto& item = inputs[index];
            pending.push_back({ frontend::physical_source(item.span),
                item.span.begin.offset,
                category,
                index,
                [this, item_ptr = &item, builder, scope, parent] {
                    return (this->*builder)(*item_ptr, scope, parent);
                } });
        }
    }

    void SystemVerilogHirBuilder::queue_declarations(
        const frontend::GenerateBody& input,
        const semantic::ScopeId scope,
        const semantic::OriginId parent,
        std::vector<Pending>& pending)
    {
        queue(input.constants, 0, scope, parent, pending,
            &SystemVerilogHirBuilder::add_parameter);
        queue(input.type_aliases, 1, scope, parent, pending,
            &SystemVerilogHirBuilder::add_type_declaration);
        queue(input.signals, 2, scope, parent, pending,
            &SystemVerilogHirBuilder::add_signal);
        queue(input.variables, 3, scope, parent, pending,
            &SystemVerilogHirBuilder::add_variable);
        queue(input.functions, 4, scope, parent, pending,
            &SystemVerilogHirBuilder::add_function);
        queue(input.tasks, 5, scope, parent, pending,
            &SystemVerilogHirBuilder::add_task);
    }

    bool SystemVerilogHirBuilder::pending_less(
        const Pending& left,
        const Pending& right) noexcept
    {
        return std::tuple {
            left.physical_source, left.offset, left.category, left.index
        }
        < std::tuple {
              right.physical_source,
              right.offset,
              right.category,
              right.index
          };
    }

    void SystemVerilogHirBuilder::add_unit(
        const frontend::DesignUnit& input,
        const semantic::UnitId unit_id)
    {
        current_imports_ = std::span { input.systemverilog_imports };
        const auto& common = model_.units()[unit_id.value()];
        sv::Unit output;
        output.id = unit_id;
        output.scope = common.scope;
        output.kind = unit_kind(input.kind);
        output.external = input.systemverilog_extern;
        output.compilation_unit_package
            = input.systemverilog_compilation_unit_package;
        output.library = input.library;
        output.name = input.name;
        output.port_slots = input.systemverilog_port_slots;
        for (const auto& pragma : input.systemverilog_fsm_pragmas) {
            auto& item = output.fsm_pragmas.emplace_back();
            for (const auto& specification : pragma.specifications) {
                using Kind = frontend::SystemVerilogFsmPragmaKind;
                auto& field = specification.kind == Kind::CurrentState
                    ? item.current_state
                    : specification.kind == Kind::NextState
                    ? item.next_state
                    : item.legal_states;
                if (field || !specification.value
                    || !specification.value->decoded_string) {
                    item.well_formed = false;
                    continue;
                }
                field = *specification.value->decoded_string;
            }
        }
        output.source = common.source;
        output.origin = common.origin;
        output.compilation_unit_identity = input.compilation_unit_identity;
        output.content_digest = input.content_digest;
        output.standard = std::string {
            frontend::revision_string(input.standard_revision)
        };
        output.compatibility_profile = input.verilog_compatibility_profile;
        output.unconnected_drive
            = input.unconnected_drive == frontend::VerilogUnconnectedDrive::Pull0
            ? sv::UnconnectedDrive::pull_zero
            : input.unconnected_drive == frontend::VerilogUnconnectedDrive::Pull1
            ? sv::UnconnectedDrive::pull_one
            : sv::UnconnectedDrive::none;
        output.source_dependencies = input.source_dependencies;
        if (input.systemverilog_scheduling_declaration) {
            const auto& scheduling = *input.systemverilog_scheduling_declaration;
            output.scheduling_declaration = sv::DesignSchedulingDeclaration {
                scheduling.process_region
                        == frontend::SystemVerilogProcessRegion::Reactive
                    ? sv::DesignProcessRegion::reactive
                    : sv::DesignProcessRegion::active,
                scheduling.prototype,
                source(scheduling.span)
            };
        }
        if (input.systemverilog_standard_package) {
            output.standard_package = sv::StandardPackageProvenance {
                input.systemverilog_standard_package->revision,
                input.systemverilog_standard_package->declaration_identity
            };
        }
        output.compilation = {
            input.time_unit,
            input.time_precision,
            input.default_nettype,
            input.default_net_kind,
            input.is_cell
        };
        output.implicit_generate_scopes = input.implicit_generate_scopes;
        output.implicit_nets = input.implicit_nets;
        if (input.systemverilog_configuration) {
            const auto& input_configuration
                = *input.systemverilog_configuration;
            sv::ConfigurationDeclaration configuration;
            configuration.source = source(input_configuration.span);
            configuration.origin = origin(configuration.source,
                output.origin, "$configuration$" + input.name);
            configuration.default_liblist
                = input_configuration.default_liblist;
            for (const auto& input_design : input_configuration.designs) {
                const auto design_source = source(input_design.span);
                configuration.designs.push_back({
                    input_design.library,
                    input_design.cell,
                    std::nullopt,
                    design_source,
                    origin(design_source, configuration.origin,
                        "$design$" + input_design.cell),
                });
            }
            for (const auto& input_rule : input_configuration.rules) {
                const auto rule_source = source(input_rule.span);
                configuration.rules.push_back({
                    input_rule.kind
                            == frontend::SystemVerilogConfigurationRuleKind::Instance
                        ? sv::ConfigurationRuleKind::instance
                        : sv::ConfigurationRuleKind::cell,
                    input_rule.selection
                            == frontend::SystemVerilogConfigurationSelectionKind::Use
                        ? sv::ConfigurationSelectionKind::use
                        : sv::ConfigurationSelectionKind::liblist,
                    input_rule.selector,
                    input_rule.use_library,
                    input_rule.use_cell,
                    input_rule.use_configuration,
                    input_rule.liblist,
                    std::nullopt,
                    rule_source,
                    origin(rule_source, configuration.origin,
                        "$rule$" + input_rule.selector),
                });
            }
            output.configuration = std::move(configuration);
        }
        for (const auto& input_import : input.systemverilog_imports) {
            sv::Import imported {
                name(input_import.package, input_import.span, output.scope),
                input_import.name.empty()
                    ? std::nullopt
                    : std::optional<sv::Name> { name(
                          input_import.name, input_import.span, output.scope) },
                input_import.name.empty(),
                source(input_import.span) };
            copy_import_fields(imported, input_import);
            output.imports.push_back(std::move(imported));
        }
        for (const auto& input_export : input.systemverilog_exports) {
            output.exports.push_back({ name(input_export.package, input_export.span, output.scope),
                input_export.name.empty()
                    ? std::nullopt
                    : std::optional<sv::Name> { name(
                          input_export.name, input_export.span, output.scope) },
                input_export.name.empty(),
                source(input_export.span) });
        }
        for (std::size_t index = 0;
            index < input.systemverilog_aliases.size(); ++index) {
            output.aliases.push_back(add_alias(
                input.systemverilog_aliases[index], output.scope,
                output.origin, index));
        }
        for (const auto& input_let : input.systemverilog_lets) {
            output.lets.push_back(add_let(
                input_let, output.scope, output.origin));
        }

        std::vector<Pending> pending;
        queue(input.parameters, 0, output.scope, output.origin, pending,
            &SystemVerilogHirBuilder::add_parameter);
        queue(input.ports, 1, output.scope, output.origin, pending,
            &SystemVerilogHirBuilder::add_signal);
        queue(input.type_aliases, 2, output.scope, output.origin, pending,
            &SystemVerilogHirBuilder::add_type_declaration);
        queue(input.signals, 3, output.scope, output.origin, pending,
            &SystemVerilogHirBuilder::add_signal);
        queue(input.variables, 4, output.scope, output.origin, pending,
            &SystemVerilogHirBuilder::add_variable);
        queue(input.functions, 5, output.scope, output.origin, pending,
            &SystemVerilogHirBuilder::add_function);
        queue(input.tasks, 6, output.scope, output.origin, pending,
            &SystemVerilogHirBuilder::add_task);
        queue(input.systemverilog_modports, 7, output.scope, output.origin, pending,
            &SystemVerilogHirBuilder::add_modport);
        std::stable_sort(pending.begin(), pending.end(), pending_less);
        // Ports keep the module header's order, which positional
        // connections follow, even when non-ANSI body declarations list
        // them in another order (IEEE 1800-2017 23.3.2.1).
        {
            std::vector<std::size_t> port_slots;
            std::vector<Pending> ports;
            for (std::size_t slot = 0; slot < pending.size(); ++slot) {
                if (pending[slot].category == 1U) {
                    port_slots.push_back(slot);
                    ports.push_back(std::move(pending[slot]));
                }
            }
            std::ranges::stable_sort(ports, std::less<> { }, &Pending::index);
            for (std::size_t position = 0; position < ports.size();
                ++position) {
                pending[port_slots[position]] = std::move(ports[position]);
            }
        }
        for (auto& item : pending) {
            output.declarations.push_back(item.build());
        }
        // The governed UVM library package: its declarations take the roles
        // recorded on the frontend unit (support::UvmRole).
        if (support::uvm_library(input.uvm_role)) {
            output.uvm_role = input.uvm_role;
            for (const auto id : output.declarations) {
                auto& recorded = declaration(id);
                recorded.uvm_role = support::declared_uvm_role(
                    input.uvm_declaration_roles, recorded.name);
            }
        }
        for (const auto& input_modport : input.systemverilog_modports) {
            const auto modport_symbol
                = support::systemverilog_symbol(input_modport.name);
            // BD2 E1 R2: the declarations of this scope with this name, in
            // table order, from the scope index; then the old form and
            // source filter.
            const auto modport_source = source(input_modport.span);
            semantic::DeclarationId declaration_id;
            for (const auto candidate_id :
                scope_symbols_.named(output.scope, modport_symbol)) {
                const auto* candidate = hir_.find_declaration(candidate_id);
                if (candidate != nullptr && candidate->scope == output.scope
                    && candidate->form == sv::DeclarationForm::modport
                    && candidate->symbol == modport_symbol
                    && candidate->source == modport_source) {
                    declaration_id = candidate->id;
                    break;
                }
            }
            sv::Modport modport;
            modport.declaration = declaration_id;
            modport.name = input_modport.name;
            modport.source = source(input_modport.span);
            modport.origin = declaration(declaration_id).origin;
            for (const auto& input_member : input_modport.members) {
                sv::ModportMemberKind kind = sv::ModportMemberKind::signal;
                switch (input_member.kind) {
                case frontend::SystemVerilogModportMemberKind::Signal:
                    kind = sv::ModportMemberKind::signal;
                    break;
                case frontend::SystemVerilogModportMemberKind::FunctionImport:
                    kind = sv::ModportMemberKind::function_import;
                    break;
                case frontend::SystemVerilogModportMemberKind::FunctionExport:
                    kind = sv::ModportMemberKind::function_export;
                    break;
                case frontend::SystemVerilogModportMemberKind::TaskImport:
                    kind = sv::ModportMemberKind::task_import;
                    break;
                case frontend::SystemVerilogModportMemberKind::TaskExport:
                    kind = sv::ModportMemberKind::task_export;
                    break;
                case frontend::SystemVerilogModportMemberKind::Clocking:
                    kind = sv::ModportMemberKind::clocking;
                    break;
                }
                modport.members.push_back({ kind,
                    name(input_member.name, input_member.span, output.scope),
                    direction(input_member.direction),
                    source(input_member.span),
                    input_member.alias,
                    input_member.expression
                        ? expression(*input_member.expression, output.scope,
                              modport.origin)
                        : std::nullopt });
            }
            output.modports.push_back(std::move(modport));
        }
        for (const auto& instance : input.instances) {
            output.instances.push_back(ensure_instance(
                instance, output.scope, output.origin));
        }
        for (const auto& input_defparam : input.verilog_defparams) {
            if (auto defparam = add_defparam(
                    input_defparam, output.scope, output.origin)) {
                output.defparams.push_back(std::move(*defparam));
            }
        }
        for (const auto& input_bind : input.systemverilog_binds) {
            sv::BindDirective bind;
            bind.target = name(input_bind.target, input_bind.span, output.scope);
            bind.source = source(input_bind.span);
            bind.origin = origin(bind.source, output.origin, "bind");
            for (const auto& input_instance : input_bind.instances) {
                bind.instances.push_back(ensure_instance(
                    input_instance, output.scope, bind.origin));
            }
            output.binds.push_back(std::move(bind));
        }
        for (std::size_t index = 0;
            index < input.verilog_specify_blocks.size(); ++index) {
            output.timing.push_back(timing_record(
                input.verilog_specify_blocks[index],
                output.scope,
                output.origin,
                index));
        }
        for (const auto& input_coverage : input.systemverilog_covergroups) {
            output.coverage.push_back(covergroup_declaration(
                input_coverage, output.scope, output.origin));
        }
        for (const auto& input_dpi : input.systemverilog_dpi_declarations) {
            output.dpi_declarations.push_back(dpi_declaration(
                input_dpi, output.scope, output.origin));
        }
        for (const auto& input_clocking :
            input.systemverilog_clocking_blocks) {
            output.clocking_blocks.push_back(clocking_block(
                input_clocking, output.scope, output.origin));
        }
        output.default_decay_time = input.default_decay_time;
        if (input.systemverilog_default_disable_condition) {
            output.default_disable_condition = expression(
                *input.systemverilog_default_disable_condition, output.scope,
                output.origin);
        }
        if (input.systemverilog_default_clocking_block) {
            const auto default_source = source(
                input.systemverilog_default_clocking_span);
            output.default_clocking = sv::DefaultClockingReference {
                name(*input.systemverilog_default_clocking_block,
                    input.systemverilog_default_clocking_span,
                    output.scope),
                default_source,
                origin(default_source, output.origin, "default clocking")
            };
        }
        for (const auto& input_assertion :
            input.systemverilog_assertion_declarations) {
            output.assertion_declarations.push_back(assertion_declaration(
                input_assertion, output.scope, output.origin));
        }
        for (const auto& input_checker :
            input.systemverilog_checker_instances) {
            sv::CheckerInstance checker;
            checker.declaration = name(
                input_checker.declaration_name,
                input_checker.span,
                output.scope);
            checker.name = input_checker.name;
            checker.source = source(input_checker.span);
            checker.origin = origin(
                checker.source, output.origin, input_checker.name);
            for (const auto& input_connection : input_checker.connections) {
                checker.connections.push_back({ input_connection.formal_name,
                    source_tokens(input_connection.actual_tokens),
                    input_connection.open,
                    source(input_connection.span) });
            }
            output.checker_instances.push_back(std::move(checker));
        }
        for (const auto& process : input.processes) {
            output.processes.push_back(add_process_skeleton(
                process, output.scope, output.origin));
        }
        for (std::size_t index = 0;
            index < input.systemverilog_concurrent_assertions.size();
            ++index) {
            const auto& input_assertion = input.systemverilog_concurrent_assertions[index];
            output.concurrent_assertions.push_back(concurrent_assertion(
                input_assertion, index, output.origin));
        }
        for (const auto& generate : input.generate_regions) {
            output.generates.push_back(add_generate(
                generate, output.scope, output.origin));
        }
        hir_.mutable_units().push_back(std::move(output));
        current_imports_ = { };
    }

} // namespace systemverilog_hir_detail

namespace {

// The coverage markers name their covergroup by the instance identity the
// frontend gave both: each gets the declaring variable of that instance,
// which elaboration selects it by (Q-R8-3b). After the executable HIR is
// complete (its statements and expressions hold the markers).
void attach_covergroup_variables(semantic::sv::Hir& hir)
{
    std::unordered_map<std::string, semantic::DeclarationId> variables;
    for (const auto& instance : hir.covergroup_instances()) {
        if (instance.variable) {
            variables.emplace(instance.runtime_identity, *instance.variable);
        }
    }
    if (variables.empty()) {
        return;
    }
    const auto variable_of = [&](const std::string& identity)
        -> std::optional<semantic::DeclarationId> {
        const auto found = variables.find(identity);
        return found == variables.end() ? std::nullopt : std::optional { found->second };
    };
    for (auto& statement : hir.mutable_statements()) {
        using support::ExpressionMarker;
        switch (statement.task_marker) {
        case ExpressionMarker::sv_coverage_sample_procedural:
        case ExpressionMarker::sv_coverage_sample_explicit:
        case ExpressionMarker::sv_coverage_sample_event:
        case ExpressionMarker::sv_coverage_control_start:
        case ExpressionMarker::sv_coverage_control_stop:
        case ExpressionMarker::sv_coverage_option_assign:
            statement.task_covergroup_variable = variable_of(statement.task_marker_argument);
            break;
        default:
            break;
        }
    }
    for (auto& expression : hir.mutable_expressions()) {
        if (expression.marker == support::ExpressionMarker::sv_coverage_query_instance
            || expression.marker == support::ExpressionMarker::sv_coverage_option) {
            expression.marker_covergroup_variable = variable_of(expression.marker_argument);
        }
    }
}

} // namespace

semantic::sv::Hir build_systemverilog_hir(
    const frontend::ParsedDesign& parsed,
    semantic::Model& semantics)
{
    semantic::sv::Hir result;
    // Sized once from the tokens written, as the VHDL tables are
    // (build_vhdl_hir_releasing_syntax; analysis plan C2). SystemVerilog is
    // denser: rs_codex, reed_solomon, ldpc_codex and UVM 1.2 write 2.28 to
    // 2.4 tokens per expression, 13 to 19 per statement, 18 to 25 per
    // declaration, so the expression table is sized one per token. Capacity
    // never written to is never paged in, but a platform without overcommit
    // (Windows) commits it: the declaration reserve is tokens/8 (2.3-3x the
    // need), not tokens/6; tokens/12 cost the codex compile 20 MB of RSS
    // although its table never outgrew it (allocator size class).
    const auto tokens = parsed.systemverilog_token_count;
    reserve_hint(result.mutable_expressions(), tokens);
    reserve_hint(result.mutable_statements(), tokens / 8U);
    reserve_hint(result.mutable_declarations(), tokens / 8U);
    systemverilog_hir_detail::SystemVerilogHirBuilder builder {
        semantics, result
    };
    builder.add_design(parsed);
    sv::intern_names(result);
    complete_systemverilog_executable_hir(
        parsed, semantics, result, builder);
    attach_covergroup_variables(result);
    sv::intern_names(result);
    sv::bind_hierarchical_names(result, semantics);
    return result;
}

} // namespace fsim::app::application_detail
