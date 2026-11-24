// SPDX-License-Identifier: Apache-2.0
#include "application_compiled_environment.hpp"

#include "application_internal.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis_stamp.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace fsim::app::application_detail {
namespace {

std::string_view library_name(const std::string_view library)
{
    return library.empty() ? std::string_view { "work" } : library;
}

// BD2 E1 R2: the VHDL identifier forms and the external flag of every unit,
// built once per pass (the first HIR record with an id answers, as the
// former linear searches did); never kept across a change of the design.
class UnitFacts {
public:
    explicit UnitFacts(const semantic::CompiledDesign& design)
        : design_ { &design }
    {
        vhdl_.reserve(design.vhdl_hir.units().size());
        for (const auto& unit : design.vhdl_hir.units()) {
            vhdl_.emplace(unit.id.value(),
                VhdlUnitIdentifierForms { true, unit.extended_name,
                    unit.extended_primary_name });
        }
        external_.reserve(design.systemverilog_hir.units().size());
        for (const auto& unit : design.systemverilog_hir.units()) {
            external_.emplace(unit.id.value(), unit.external);
        }
    }

    // The table answers without the verify-mode shadow (what the shadows of
    // the callers' old loops use, so one shadow is not nested in another).
    [[nodiscard]] VhdlUnitIdentifierForms forms_unchecked(
        const semantic::UnitId id) const
    {
        const auto found = vhdl_.find(id.value());
        return found == vhdl_.end() ? VhdlUnitIdentifierForms { }
                                    : found->second;
    }

    [[nodiscard]] bool external_unchecked(const semantic::UnitId id) const
    {
        const auto found = external_.find(id.value());
        return found != external_.end() && found->second;
    }

    [[nodiscard]] VhdlUnitIdentifierForms forms(
        const semantic::UnitId id) const
    {
        const auto result = forms_unchecked(id);
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8
            // vhdl_unit_identifier_forms (a find over every VHDL HIR unit).
            const auto& units = design_->vhdl_hir.units();
            const auto unit = std::ranges::find(
                units, id, &semantic::vhdl::Unit::id);
            const auto old_result = unit == units.end()
                ? VhdlUnitIdentifierForms { }
                : VhdlUnitIdentifierForms { true, unit->extended_name,
                      unit->extended_primary_name };
            if (old_result.available != result.available
                || old_result.name_extended != result.name_extended
                || old_result.primary_name_extended
                    != result.primary_name_extended) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_compiled_environment.cpp:UnitFacts::forms: "
                    "VHDL unit identifier forms");
            }
        }
        return result;
    }

    [[nodiscard]] bool external(const semantic::UnitId id) const
    {
        const bool result = external_unchecked(id);
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 external_unit.
            const auto& units = design_->systemverilog_hir.units();
            const auto unit = std::ranges::find(
                units, id, &semantic::sv::Unit::id);
            if ((unit != units.end() && unit->external) != result) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_compiled_environment.cpp:UnitFacts::"
                    "external: SystemVerilog unit external flag");
            }
        }
        return result;
    }

private:
    const semantic::CompiledDesign* design_;
    std::unordered_map<std::uint32_t, VhdlUnitIdentifierForms> vhdl_;
    std::unordered_map<std::uint32_t, bool> external_;
};

using UnitIdentityKey = std::tuple<semantic::Language, semantic::UnitKind,
    std::string, std::string, std::string, bool, bool, bool>;

// The key under which same_unit_identity (plus, when `with_external`, the
// external flag) holds; disengaged for a VHDL unit without forms, which
// same_unit_identity never matches.
std::optional<UnitIdentityKey> unit_identity_key(const semantic::Unit& unit,
    const VhdlUnitIdentifierForms& forms, const bool external)
{
    const bool vhdl = unit.language == semantic::Language::vhdl;
    if (vhdl && !forms.available) {
        return std::nullopt;
    }
    return UnitIdentityKey { unit.language, unit.kind,
        std::string { library_name(unit.library) }, unit.name,
        unit.secondary_name, vhdl && forms.name_extended,
        vhdl && forms.primary_name_extended, external };
}

// The first unit (table order) of each identity key.
std::map<UnitIdentityKey, const semantic::Unit*> unit_identity_map(
    const semantic::CompiledDesign& design, const UnitFacts& facts,
    const bool with_external)
{
    std::map<UnitIdentityKey, const semantic::Unit*> result;
    for (const auto& unit : design.semantics.units()) {
        if (const auto key = unit_identity_key(unit, facts.forms(unit.id),
                with_external && facts.external(unit.id))) {
            result.emplace(*key, &unit);
        }
    }
    return result;
}

// BD2 E2 shadow (verify only): the 2ca63ec8 same_unit_identity.
bool shadow_same_unit_identity(
    const semantic::Unit& left, const semantic::Unit& right,
    const VhdlUnitIdentifierForms& left_vhdl_forms,
    const VhdlUnitIdentifierForms& right_vhdl_forms)
{
    const bool common_identity_matches
        = left.language == right.language && left.kind == right.kind
        && library_name(left.library) == library_name(right.library)
        && left.name == right.name
        && left.secondary_name == right.secondary_name;
    if (!common_identity_matches) {
        return false;
    }
    return left.language != semantic::Language::vhdl
        || (left_vhdl_forms.available && right_vhdl_forms.available
            && left_vhdl_forms.name_extended
                == right_vhdl_forms.name_extended
            && left_vhdl_forms.primary_name_extended
                == right_vhdl_forms.primary_name_extended);
}

// BD2 E2 shadow (verify only): the 2ca63ec8 shared_compiler_package.
bool shadow_shared_compiler_package(const semantic::vhdl::Unit& left,
    const semantic::vhdl::Unit& right)
{
    return !left.standard_package_revision.empty()
        && !right.standard_package_revision.empty()
        && left.kind == right.kind && left.library == right.library
        && left.name == right.name
        && left.primary_name == right.primary_name
        && left.extended_name == right.extended_name
        && left.extended_primary_name == right.extended_primary_name
        && left.standard == right.standard;
}

// BD2 E2 shadow (verify only): the 2ca63ec8 loops over every SystemVerilog
// unit selected the packages named `package` in table order; the indexed
// loops visit the named units and apply the kind test.
void shadow_package_providers(
    const semantic::CompiledDesign& design, const std::string_view package)
{
    if (!semantic::detail::verify_lookup_shadow()) {
        return;
    }
    std::vector<std::uint32_t> old_positions;
    const auto& units = design.systemverilog_units();
    for (std::size_t position = 0; position < units.size(); ++position) {
        if (units[position].kind == semantic::sv::UnitKind::package
            && units[position].name == package) {
            old_positions.push_back(static_cast<std::uint32_t>(position));
        }
    }
    std::vector<std::uint32_t> positions;
    for (const auto position : design.systemverilog_units_named(package)) {
        if (units[position].kind == semantic::sv::UnitKind::package) {
            positions.push_back(position);
        }
    }
    if (old_positions != positions) {
        semantic::detail::lookup_shadow_mismatch(
            "application_compiled_environment.cpp: SystemVerilog package "
            "providers by name");
    }
}

// BD2 E1 R2: the parsed source-unit owners by offset (table order; a
// superset of the owners same_source_path can match), built once per pass.
using OwnersByOffset = std::unordered_map<std::size_t,
    std::vector<const ParsedSourceUnitOwner*>>;

OwnersByOffset owners_by_offset(
    const std::span<const ParsedSourceUnitOwner> owners)
{
    OwnersByOffset result;
    result.reserve(owners.size());
    for (const auto& owner : owners) {
        result[owner.offset].push_back(&owner);
    }
    return result;
}

std::filesystem::path unit_source_owner(const semantic::CompiledDesign& design,
    const semantic::SourceSpanId source_span, const OwnersByOffset& owners,
    const std::span<const ParsedSourceUnitOwner> all_owners,
    const std::filesystem::path& base_directory)
{
    if (!source_span.valid()
        || source_span.value() >= design.semantics.source_spans().size()) {
        return { };
    }
    const auto& span = design.semantics.source_spans()[source_span.value()];
    if (!span.file.valid()
        || span.file.value() >= design.semantics.source_files().size()) {
        return { };
    }
    const auto& file = design.semantics.source_files()[span.file.value()];
    const auto path = support::path_from_utf8(file.physical_name);
    const ParsedSourceUnitOwner* owner = nullptr;
    if (const auto candidates = owners.find(span.begin.offset);
        candidates != owners.end()) {
        for (const auto* candidate : candidates->second) {
            if (same_source_path(
                    support::path_from_utf8(candidate->physical_name), path)) {
                owner = candidate;
                break;
            }
        }
    }
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over every owner.
        const auto old_owner = std::ranges::find_if(
            all_owners, [&](const auto& candidate) {
                return candidate.offset == span.begin.offset
                    && same_source_path(
                        support::path_from_utf8(candidate.physical_name), path);
            });
        const ParsedSourceUnitOwner* const old_pointer
            = old_owner == all_owners.end() ? nullptr : &*old_owner;
        if (old_pointer != owner) {
            semantic::detail::lookup_shadow_mismatch(
                "application_compiled_environment.cpp:unit_source_owner: "
                "source-unit owner by offset and path");
        }
    }
    const auto source = owner == nullptr ? path : owner->source;
    return (source.is_absolute() ? source : base_directory / source)
        .lexically_normal();
}

} // namespace

std::vector<semantic::UnitId> local_units_not_supplied(
    const semantic::CompiledDesign& local,
    const std::span<const std::string> libraries,
    const std::span<const semantic::CompiledDesign> mapped)
{
    std::set<UnitIdentityKey> supplied;
    for (const auto& design : mapped) {
        const UnitFacts facts { design };
        for (const auto& unit : design.semantics.units()) {
            if (const auto key = unit_identity_key(unit, facts.forms(unit.id),
                    facts.external(unit.id))) {
                supplied.insert(*key);
            }
        }
    }
    std::set<std::string> named;
    for (const auto& library : libraries) {
        named.insert(std::string { library_name(library) });
    }
    const UnitFacts facts { local };
    std::vector<semantic::UnitId> result;
    for (const auto& unit : local.semantics.units()) {
        if (!named.contains(std::string { library_name(unit.library) })) {
            continue;
        }
        const auto key = unit_identity_key(unit, facts.forms(unit.id),
            facts.external(unit.id));
        if (key && !supplied.contains(*key)) {
            result.push_back(unit.id);
        }
    }
    return result;
}

frontend::SystemVerilogPackageMember compiled_package_member(
    const semantic::CompiledDesign& design, const std::string_view library,
    const std::string_view package, const std::string_view member)
{
    using Member = frontend::SystemVerilogPackageMember;
    const semantic::CompiledDesignResolver resolver { design, { } };
    const auto kind = [&](const semantic::sv::Unit& provider) {
        if (!resolver.resolve_systemverilog_package_class(
                provider.library, provider.name, member).candidates.empty()) {
            return Member::class_type;
        }
        auto result = Member::none;
        for (const auto id : resolver.resolve_systemverilog_package_member(
                 provider.library, provider.name, member).candidates) {
            const auto declaration = design.find_declaration(id);
            if (!declaration || declaration->systemverilog == nullptr) {
                continue;
            }
            const auto& record = *declaration->systemverilog;
            if (record.form == semantic::sv::DeclarationForm::type_parameter) {
                return Member::type;
            }
            if (record.form
                != semantic::sv::DeclarationForm::typedef_declaration) {
                result = Member::value;
                continue;
            }
            const auto* type = record.declared_type
                ? design.systemverilog_hir.find_type(*record.declared_type)
                : nullptr;
            return type != nullptr
                    && (type->base.container_form
                        || !type->base.unpacked_dimensions.empty())
                ? Member::unpacked_type
                : Member::type;
        }
        if (result == Member::none
            && !resolver.resolve_systemverilog_package_let(
                provider.library, provider.name, member).candidates.empty()) {
            result = Member::value;
        }
        return result;
    };
    if (const auto provider = resolver.find_systemverilog_package(
            library_name(library), package)) {
        return provider->systemverilog ? kind(*provider->systemverilog)
                                       : Member::none;
    }
    if (package.find("::") != std::string_view::npos) {
        return Member::none;
    }
    // Provider ambiguity is diagnosed during analysis. Avoid manufacturing a
    // local net that would hide the imported name before that check can run.
    shadow_package_providers(design, package);
    for (const auto position : design.systemverilog_units_named(package)) {
        const auto& provider = design.systemverilog_units()[position];
        if (provider.kind == semantic::sv::UnitKind::package) {
            if (const auto found = kind(provider); found != Member::none) {
                return found;
            }
        }
    }
    return Member::none;
}

std::optional<frontend::SystemVerilogPackageAssertions>
compiled_package_assertions(const semantic::CompiledDesign& design,
    const std::string_view library, const std::string_view package,
    std::vector<semantic::SourceFile>& files)
{
    // BD2 E1 R2: the physical names already in `files`, kept current here.
    std::unordered_set<std::string> known_files;
    for (const auto& known : files) {
        known_files.insert(known.physical_name);
    }
    const auto record_file = [&](const semantic::SourceSpanId id) {
        const auto& spans = design.semantics.source_spans();
        const auto& sources = design.semantics.source_files();
        if (!id.valid() || id.value() >= spans.size()) {
            return;
        }
        const auto file = spans[id.value()].file;
        if (semantic::detail::verify_lookup_shadow() && file.valid()
            && file.value() < sources.size()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 any_of over `files`.
            const bool old_known = std::ranges::any_of(
                files, [&](const semantic::SourceFile& known) {
                    return known.physical_name
                        == sources[file.value()].physical_name;
                });
            if (old_known
                != known_files.contains(sources[file.value()].physical_name)) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_compiled_environment.cpp:"
                    "compiled_package_assertions: source file already "
                    "recorded");
            }
        }
        if (!file.valid() || file.value() >= sources.size()
            || !known_files.insert(sources[file.value()].physical_name)
                    .second) {
            return;
        }
        files.push_back(sources[file.value()]);
    };
    const auto tokens = [&](const semantic::sv::Unit& provider) {
        frontend::SystemVerilogPackageAssertions result;
        for (const auto& declaration : provider.assertion_declarations) {
            if (declaration.kind
                == semantic::sv::AssertionDeclarationKind::checker) {
                continue;
            }
            const bool sequence = declaration.kind
                == semantic::sv::AssertionDeclarationKind::sequence;
            const auto name_span
                = frontend_source_span(design.semantics, declaration.name_source);
            const auto word = [&](const std::string_view text,
                                  const frontend::TokenKind kind
                                  = frontend::TokenKind::Identifier) {
                frontend::Token token;
                token.kind = kind;
                token.text = std::string { text };
                token.span = name_span;
                return token;
            };
            record_file(declaration.name_source);
            for (const auto& token : declaration.header_tokens) {
                record_file(token.source);
            }
            for (const auto& token : declaration.body_tokens) {
                record_file(token.source);
            }
            std::vector<frontend::Token> source;
            source.reserve(declaration.header_tokens.size()
                + declaration.body_tokens.size() + 4U);
            source.push_back(word(sequence ? "sequence" : "property"));
            source.push_back(word(declaration.name));
            for (const auto& token : declaration.header_tokens) {
                source.push_back(frontend_source_token(design.semantics, token));
            }
            source.push_back(word(";", frontend::TokenKind::Semicolon));
            for (const auto& token : declaration.body_tokens) {
                source.push_back(frontend_source_token(design.semantics, token));
            }
            source.push_back(word(sequence ? "endsequence" : "endproperty"));
            result.sources.push_back(std::move(source));
        }
        return result;
    };
    const semantic::CompiledDesignResolver resolver { design, { } };
    if (const auto provider = resolver.find_systemverilog_package(
            library_name(library), package)) {
        if (provider->systemverilog == nullptr) {
            return std::nullopt;
        }
        return tokens(*provider->systemverilog);
    }
    if (package.find("::") != std::string_view::npos) {
        return std::nullopt;
    }
    // Provider ambiguity is diagnosed during analysis, as for the members.
    shadow_package_providers(design, package);
    for (const auto position : design.systemverilog_units_named(package)) {
        const auto& provider = design.systemverilog_units()[position];
        if (provider.kind == semantic::sv::UnitKind::package) {
            return tokens(provider);
        }
    }
    return std::nullopt;
}

frontend::SourceSpan frontend_source_span(
    const semantic::Model& semantics, const semantic::SourceSpanId id)
{
    frontend::SourceSpan output;
    if (!id.valid() || id.value() >= semantics.source_spans().size()) {
        return output;
    }
    const auto& input = semantics.source_spans()[id.value()];
    if (!input.file.valid()
        || input.file.value() >= semantics.source_files().size()) {
        return output;
    }
    const auto& file = semantics.source_files()[input.file.value()];
    output.source_name
        = input.logical_name.empty() ? file.physical_name : input.logical_name;
    output.physical_source_name = file.physical_name;
    output.begin = { static_cast<std::size_t>(input.begin.offset),
        static_cast<std::size_t>(input.begin.line),
        static_cast<std::size_t>(input.begin.column) };
    output.end = { static_cast<std::size_t>(input.end.offset),
        static_cast<std::size_t>(input.end.line),
        static_cast<std::size_t>(input.end.column) };
    std::vector<std::string> expansion_stack;
    auto expansion = input.expansion;
    while (expansion && expansion->valid()
        && expansion->value() < semantics.expansions().size()) {
        const auto& record = semantics.expansions()[expansion->value()];
        expansion_stack.push_back(record.description);
        expansion = record.parent;
    }
    for (auto iterator = expansion_stack.rbegin();
         iterator != expansion_stack.rend(); ++iterator) {
        output.expansion_stack.push_back(*iterator);
    }
    return output;
}

frontend::Token frontend_source_token(
    const semantic::Model& semantics, const semantic::sv::SourceToken& input)
{
    auto kind = frontend::TokenKind::EndOfFile;
    if (input.kind
        <= static_cast<std::uint16_t>(frontend::TokenKind::EndOfFile)) {
        kind = static_cast<frontend::TokenKind>(input.kind);
    }
    auto source_span = frontend_source_span(semantics, input.source);
    auto expansion_stack = source_span.expansion_stack;
    auto output = frontend::Token { kind, input.text, std::move(source_span),
        std::move(expansion_stack) };
    output.generated_text
        = static_cast<frontend::GeneratedTextKind>(input.generated_text);
    return output;
}

std::vector<CompiledSourceUnitIdentity> compiled_source_unit_identities(
    CompilationWorkspace& checked, const project::Config& config,
    const std::span<const ParsedSourceUnitOwner> owners)
{
    std::set<std::string> libraries;
    for (const auto& source_set : config.source_sets) {
        if (source_set.language != project::Language::systemc)
            libraries.emplace(library_name(source_set.library));
    }
    const UnitFacts facts { checked };
    const auto owner_index = owners_by_offset(owners);
    std::vector<CompiledSourceUnitIdentity> result;
    for (const auto& unit : checked.semantics.units()) {
        if (libraries.contains(std::string { library_name(unit.library) })) {
            result.push_back({ unit, facts.external(unit.id),
                unit_source_owner(checked, unit.source, owner_index, owners,
                    config.base_directory),
                facts.forms(unit.id) });
        }
    }
    checked.source_class_identities.clear();
    checked.source_class_paths.clear();
    for (const auto& declaration : checked.systemverilog_hir.classes()) {
        const auto* owner = compiled_class_owner(checked, declaration);
        if (owner == nullptr
            || !libraries.contains(std::string { library_name(owner->library) })) {
            continue;
        }
        checked.source_class_identities.push_back(
            semantic::sv::class_declaration_identity(declaration));
        checked.source_class_paths.push_back(unit_source_owner(checked,
            declaration.source, owner_index, owners, config.base_directory));
    }
    checked.source_udp_identities.clear();
    checked.source_udp_paths.clear();
    for (const auto& declaration : checked.systemverilog_hir.udps()) {
        const auto library = std::string { library_name(declaration.library) };
        if (!libraries.contains(library))
            continue;
        checked.source_udp_identities.push_back({ library, declaration.name });
        checked.source_udp_paths.push_back(unit_source_owner(checked,
            declaration.source, owner_index, owners, config.base_directory));
    }
    return result;
}

bool install_compiled_environment(CompilationWorkspace& checked,
    const semantic::CompiledDesign& imported, diagnostic::Engine& diagnostics)
{
    std::vector<semantic::UnitId> selected;
    selected.reserve(imported.semantics.units().size());
    for (const auto& unit : imported.semantics.units())
        selected.push_back(unit.id);

    // Each object carries its compiler-owned VHDL package environment, one
    // copy per edition (every edition mixes, owner 11-23). The request's copy
    // of an edition supplies that edition's packages, while imported packages
    // that this request did not need -- another edition's among them --
    // remain available to its existing consumers.
    // BD2 E1 R2: the first request unit of each compiler package identity
    // (both with a standard package revision), built once.
    std::map<std::tuple<semantic::vhdl::UnitKind, std::string, std::string,
                 std::string, bool, bool, std::string>,
        const semantic::vhdl::Unit*>
        compiler_packages;
    for (const auto& candidate : checked.vhdl_hir.units()) {
        if (!candidate.standard_package_revision.empty()) {
            compiler_packages.emplace(
                std::tuple { candidate.kind, candidate.library, candidate.name,
                    candidate.primary_name, candidate.extended_name,
                    candidate.extended_primary_name, candidate.standard },
                &candidate);
        }
    }
    for (const auto& unit : imported.vhdl_hir.units()) {
        if (unit.standard_package_revision.empty())
            continue;
        const auto shared = compiler_packages.find(
            std::tuple { unit.kind, unit.library, unit.name,
                unit.primary_name, unit.extended_name,
                unit.extended_primary_name, unit.standard });
        if (semantic::detail::verify_lookup_shadow()
            && shared == compiler_packages.end()
            && std::ranges::any_of(checked.vhdl_hir.units(),
                [&](const auto& candidate) {
                    return shadow_shared_compiler_package(unit, candidate);
                })) {
            semantic::detail::lookup_shadow_mismatch(
                "application_compiled_environment.cpp:"
                "install_compiled_environment: shared compiler package "
                "missed");
        }
        if (shared == compiler_packages.end())
            continue;
        const auto* const local = shared->second;
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over the
            // request's units.
            const auto old_local = std::ranges::find_if(
                checked.vhdl_hir.units(), [&](const auto& candidate) {
                    return shadow_shared_compiler_package(unit, candidate);
                });
            if (old_local == checked.vhdl_hir.units().end()
                || &*old_local != local) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_compiled_environment.cpp:"
                    "install_compiled_environment: shared compiler package");
            }
        }
        // The request's copy and the imported one are of one edition: the
        // same revision, profile and predefined environment.
        if (unit.compatibility_profile != local->compatibility_profile
            || unit.standard_package_revision != local->standard_package_revision
            || unit.predefined_environment.identity
                != local->predefined_environment.identity) {
            diagnostics.error("FSIM-ART-VHDEP-001",
                "compiled library selects a different compiler-supplied VHDL "
                "package environment for '" + unit.library + "." + unit.name
                    + "'; recompile the library with this source standard "
                      "and fsim build");
            return false;
        }
        // A copy of the same edition and revision has the same declarations
        // (and digest): the link rebinds the anchors into it (13.5).
        std::erase(selected, unit.id);
    }

    // Re-analysis replaces a library unit (IEEE 1076-2008 13.5): imported
    // VHDL units this compilation defines again are left out, together with
    // the secondary units of replaced primary units, which are obsolete.
    const auto secondary_unit = [](const semantic::vhdl::Unit& unit) {
        return unit.kind == semantic::vhdl::UnitKind::architecture
            || (unit.kind == semantic::vhdl::UnitKind::package
                && !unit.primary_name.empty());
    };
    const auto library_key = [](const std::string_view library) {
        std::string key { library_name(library) };
        std::ranges::transform(key, key.begin(), [](const char character) {
            return static_cast<char>(
                std::tolower(static_cast<unsigned char>(character)));
        });
        return key;
    };
    using VhdlUnitIdentity = std::tuple<semantic::vhdl::UnitKind,
        std::string, std::string, std::string, bool, bool>;
    std::set<VhdlUnitIdentity> redefined;
    std::set<std::tuple<std::string, std::string, bool>> replaced_primaries;
    for (const auto& unit : checked.vhdl_hir.units()) {
        if (!unit.standard_package_revision.empty())
            continue;
        const auto library = library_key(unit.library);
        redefined.emplace(unit.kind, library, unit.name, unit.primary_name,
            unit.extended_name, unit.extended_primary_name);
        if (!secondary_unit(unit))
            replaced_primaries.emplace(library, unit.name, unit.extended_name);
    }
    for (const auto& unit : imported.vhdl_hir.units()) {
        if (!unit.standard_package_revision.empty())
            continue;
        const auto library = library_key(unit.library);
        if (redefined.contains(
                { unit.kind, library, unit.name, unit.primary_name,
                    unit.extended_name, unit.extended_primary_name })
            || (secondary_unit(unit)
                && replaced_primaries.contains(
                    { library, unit.primary_name,
                        unit.extended_primary_name }))) {
            std::erase(selected, unit.id);
        }
    }

    std::vector<std::string> classes;
    for (const auto& declaration : imported.systemverilog_hir.classes())
        classes.push_back(semantic::sv::class_declaration_identity(declaration));
    std::vector<semantic::CompiledUdpIdentity> udps;
    for (const auto& declaration : imported.systemverilog_hir.udps()) {
        udps.push_back({ std::string { library_name(declaration.library) },
            declaration.name });
    }
    auto environment = semantic::extract_compiled_objects(
        imported, selected, classes, udps);
    if (!environment.ok()) {
        diagnostics.error("FSIM-SEM-0003",
            "cannot project compiled library environment: " + environment.error);
        return false;
    }
    // An environment with no unit adds nothing: the request's design is
    // already linked (link_mapped_compiled_designs).
    if (environment.design->semantics.units().empty()
        && environment.design->vhdl_hir.units().empty()
        && environment.design->systemverilog_hir.units().empty()) {
        return true;
    }
    std::vector<semantic::CompiledDesign> inputs;
    inputs.push_back(std::move(*environment.design));
    inputs.push_back(std::move(static_cast<semantic::CompiledDesign&>(checked)));
    // Before analysis (check_project_pass): the units it analyzes next keep
    // their names for it (gate BD2 K3).
    auto linked = install_linked_compiled_design(checked, std::move(inputs));
    if (!linked.ok()) {
        diagnostics.error(linked.diagnostic_code.empty()
                ? "FSIM-SEM-0003" : linked.diagnostic_code,
            "cannot link compiled library environment: " + linked.error);
        return false;
    }
    return true;
}

bool identify_compiled_source_units(CompilationWorkspace& checked,
    const std::span<const CompiledSourceUnitIdentity> identities,
    diagnostic::Engine& diagnostics)
{
    checked.source_units.clear();
    checked.source_units.reserve(identities.size());
    checked.source_unit_paths.clear();
    checked.source_unit_paths.reserve(identities.size());
    // BD2 E1 R2: one key map for the whole pass (`checked` units do not
    // change while the identities are matched).
    const UnitFacts facts { checked };
    const auto by_identity = unit_identity_map(checked, facts, true);
    for (const auto& identity : identities) {
        const auto key = unit_identity_key(
            identity.unit, identity.vhdl_forms, identity.external);
        const auto match
            = key ? by_identity.find(*key) : by_identity.end();
        const auto* const found
            = match == by_identity.end() ? nullptr : match->second;
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over every
            // unit (the unit facts are shadowed on their own).
            const auto old_found = std::ranges::find_if(
                checked.semantics.units(), [&](const auto& unit) {
                    return shadow_same_unit_identity(unit, identity.unit,
                               facts.forms_unchecked(unit.id),
                               identity.vhdl_forms)
                        && facts.external_unchecked(unit.id) == identity.external;
                });
            const auto* const old_pointer
                = old_found == checked.semantics.units().end() ? nullptr
                                                               : &*old_found;
            if (old_pointer != found) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_compiled_environment.cpp:"
                    "identify_compiled_source_units: unit by identity");
            }
        }
        if (found == nullptr) {
            diagnostics.error("FSIM-SEM-0003",
                "source definition disappeared while linking compiled libraries: '"
                    + std::string { library_name(identity.unit.library) } + "."
                    + identity.unit.name + "'");
            return false;
        }
        checked.source_units.push_back(found->id);
        checked.source_unit_paths.push_back(identity.source);
    }
    return true;
}

void remember_compiled_references(const semantic::CompiledDesign& design,
    std::vector<CompiledReferenceIdentity>& identities)
{
    const UnitFacts facts { design };
    for (const auto& reference : design.references()) {
        if (!reference.owner.valid() || !reference.target
            || !reference.target->valid()
            || reference.owner.value() >= design.semantics.units().size()
            || reference.target->value() >= design.semantics.units().size()) {
            continue;
        }
        identities.push_back({
            design.semantics.units()[reference.owner.value()],
            design.semantics.units()[reference.target->value()], reference,
            facts.forms(reference.owner), facts.forms(*reference.target) });
    }
}

void restore_compiled_references(semantic::CompiledDesign& design,
    const std::span<const CompiledReferenceIdentity> identities)
{
    const auto key = [](const semantic::CompiledReference& reference) {
        return std::tuple { reference.owner, reference.kind, reference.library,
            reference.name, reference.secondary_name };
    };
    std::set<decltype(key(semantic::CompiledReference { }))> present;
    for (const auto& reference : design.references())
        present.insert(key(reference));
    // BD2 E1 R2: one key map per call (the units table is not written here;
    // only references are).
    const UnitFacts facts { design };
    const auto by_identity = unit_identity_map(design, facts, false);
    const auto find = [&](const semantic::Unit& identity,
                          const VhdlUnitIdentifierForms& identity_forms)
        -> const semantic::Unit* {
        const auto key = unit_identity_key(identity, identity_forms, false);
        const auto found = key ? by_identity.find(*key) : by_identity.end();
        const auto* const answer
            = found == by_identity.end() ? nullptr : found->second;
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over every
            // unit (the unit facts are shadowed on their own).
            const auto old_found = std::ranges::find_if(
                design.semantics.units(), [&](const auto& unit) {
                    return shadow_same_unit_identity(unit, identity,
                        facts.forms_unchecked(unit.id), identity_forms);
                });
            const auto* const old_pointer
                = old_found == design.semantics.units().end() ? nullptr
                                                              : &*old_found;
            if (old_pointer != answer) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_compiled_environment.cpp:"
                    "restore_compiled_references: unit by identity");
            }
        }
        return answer;
    };
    for (const auto& identity : identities) {
        const auto* const owner
            = find(identity.owner, identity.owner_vhdl_forms);
        const auto* const target
            = find(identity.target, identity.target_vhdl_forms);
        if (owner == nullptr || target == nullptr) {
            continue;
        }
        auto reference = identity.reference;
        reference.owner = owner->id;
        reference.target = target->id;
        // The original expression may have been folded away and its source ID
        // relocated. Its owning unit supplies stable valid provenance.
        reference.source = owner->source;
        if (present.insert(key(reference)).second)
            design.mutable_references().push_back(std::move(reference));
    }
    std::ranges::stable_sort(design.mutable_references(),
        [&](const auto& left, const auto& right) { return key(left) < key(right); });
}

} // namespace fsim::app::application_detail
