// SPDX-License-Identifier: Apache-2.0
#include "../../src/app/application_compiled_environment_vhdl.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "../../src/app/application_internal.hpp"
#include "../../src/app/application_workspace_internal.hpp"
#include "../../src/elaboration/elaboration_targets.hpp"

#include "fsim/app/design_artifact.hpp"
#include "fsim/cli/driver.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace {

namespace detail = fsim::app::application_detail;
namespace semantic = fsim::semantic;
namespace vh = semantic::vhdl;
namespace workspace = fsim::app::workspace;

struct TemporaryDirectory {
    std::filesystem::path path;

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::recursive_directory_iterator iterator { path, error };
        const std::filesystem::recursive_directory_iterator end;
        while (!error && iterator != end) {
            const auto status = iterator->symlink_status(error);
            if (!error && !std::filesystem::is_symlink(status)) {
                std::filesystem::permissions(iterator->path(),
                    std::filesystem::perms::owner_all,
                    std::filesystem::perm_options::add, error);
            }
            if (!error) {
                iterator.increment(error);
            }
        }
        error.clear();
        std::filesystem::remove_all(path, error);
    }
};

bool has_code(const fsim::diagnostic::Engine& diagnostics,
    const std::string_view code)
{
    return std::ranges::any_of(diagnostics.diagnostics(),
        [&](const auto& diagnostic) { return diagnostic.code == code; });
}

std::optional<semantic::CompiledDesign> compile(const std::filesystem::path& directory,
    const std::string_view name, const std::string_view source,
    fsim::diagnostic::Engine& diagnostics,
    const semantic::CompiledDesign* imported = nullptr,
    const std::string_view library = "support",
    const std::string_view standard = "2008")
{
    const auto path = directory / (std::string { name } + ".vhd");
    {
        std::ofstream output(path, std::ios::binary);
        output << source;
        assert(output.good());
    }
    fsim::project::Config config;
    config.base_directory = directory;
    config.project.name = "workspace-vhdl-packages";
    config.build.jobs = 8;
    fsim::project::SourceSet input;
    input.language = fsim::project::Language::vhdl;
    input.library = library;
    input.standard = standard;
    input.compilation_unit = "file";
    input.files.push_back(path);
    config.source_sets.push_back(std::move(input));
    auto checked = detail::check_project_for_object(config, diagnostics, imported);
    std::filesystem::remove(path);
    if (!checked) {
        return std::nullopt;
    }
    const auto mappings = detail::compiled_cache_source_mappings(
        *checked, config.base_directory, diagnostics);
    if (!mappings || !detail::relocate_compiled_design_sources(*checked, *mappings, diagnostics)) {
        return std::nullopt;
    }
    const auto bytes = fsim::app::serialize_compiled_hir_bundle(*checked, diagnostics);
    checked.reset();
    if (!bytes) {
        return std::nullopt;
    }
    auto decoded = fsim::app::deserialize_compiled_hir_bundle(*bytes,
        path.generic_string(), diagnostics);
    std::vector<fsim::library::SourceNameMapping> restored_sources;
    for (const auto& mapping : *mappings) {
        restored_sources.push_back({ mapping.logical_name, mapping.producer_name });
    }
    if (decoded && !detail::relocate_compiled_design_sources(*decoded, restored_sources, diagnostics)) {
        return std::nullopt;
    }
    return decoded;
}

semantic::CompiledDesign accepted(const std::filesystem::path& directory,
    const std::string_view name, const std::string_view source,
    const semantic::CompiledDesign* imported = nullptr,
    const std::string_view library = "support")
{
    fsim::diagnostic::Engine diagnostics;
    auto result = compile(directory, name, source, diagnostics, imported, library);
    if (!result) {
        fsim::diagnostic::print_text(std::cerr, diagnostics);
    }
    assert(result);
    assert(!diagnostics.has_error());
    return std::move(*result);
}

const vh::Declaration& named_declaration(const semantic::CompiledDesign& design,
    const vh::Unit& unit, const std::string_view name)
{
    for (const auto id : unit.declarations) {
        const auto declaration = design.find_declaration(id);
        if (declaration && declaration->vhdl != nullptr
            && declaration->vhdl->name == name) {
            return *declaration->vhdl;
        }
    }
    assert(false);
    std::abort();
}

bool has_reference(const semantic::CompiledDesign& design,
    const semantic::UnitId owner, const semantic::CompiledReferenceKind kind,
    const semantic::UnitId target)
{
    return std::ranges::any_of(design.references(), [&](const auto& reference) {
        return reference.owner == owner && reference.kind == kind
            && reference.target == target;
    });
}

constexpr std::string_view package_specification = R"(
package shared_values is
  subtype word is integer range 0 to 255;
  constant base : integer := 17;
  constant late : integer;
  constant pattern : bit_vector(3 downto 0);
  constant label_text : string(1 to 2);
  function plus_base(value : integer) return integer;
end package;
)";

constexpr std::string_view package_body = R"(
package body shared_values is
  constant late : integer := 25;
  constant pattern : bit_vector(3 downto 0) := "1010";
  constant label_text : string(1 to 2) := "OK";
  function plus_base(value : integer) return integer is
  begin
    return value + base;
  end function;
end package body;
)";

void test_context_dependency_fingerprints(const semantic::CompiledDesign& design,
    const semantic::UnitId context_id, const semantic::UnitId architecture_id)
{
    detail::WorkspaceCatalogs catalogs;
    for (const std::string_view library : { "support", "work" }) {
        workspace::LibraryCatalog catalog;
        catalog.location.name = library;
        for (auto& entry : detail::compiled_object_unit_entries(design, library)) {
            auto& unit = entry.second;
            workspace::ArtifactRecord artifact;
            const auto kind = unit.kind == "package" && !unit.primary_name.empty()
                ? "package_body"
                : unit.kind;
            artifact.id = kind + "-" + unit.name;
            artifact.fingerprint = artifact.id + "-v1";
            artifact.units.push_back({ std::move(unit), { } });
            catalog.artifacts.push_back(std::move(artifact));
        }
        catalogs.push_back(std::move(catalog));
    }
    const auto artifact_for = [&](const std::string_view library,
                                  const std::string_view kind) -> workspace::ArtifactRecord& {
        for (auto& catalog : catalogs) {
            if (catalog.location.name != library) {
                continue;
            }
            for (auto& artifact : catalog.artifacts) {
                const auto& unit = artifact.units.front().unit;
                const auto unit_kind = unit.kind == "package" && !unit.primary_name.empty()
                    ? "package_body"
                    : unit.kind;
                if (unit_kind == kind) {
                    return artifact;
                }
            }
        }
        assert(false);
        std::abort();
    };
    const auto has_dependency = [](const auto& dependencies, const auto& artifact,
                                    const std::string_view fingerprint) {
        return std::ranges::any_of(dependencies, [&](const auto& dependency) {
            return dependency.library == "support"
                && workspace::unit_identity(dependency.unit)
                == workspace::unit_identity(artifact.units.front().unit)
                && dependency.fingerprint == fingerprint;
        });
    };
    auto& specification = artifact_for("support", "package");
    auto& body = artifact_for("support", "package_body");
    auto& context = artifact_for("support", "context");
    auto& architecture = artifact_for("work", "architecture");
    const std::array context_owner { context_id };
    const std::array architecture_owner { architecture_id };
    context.dependencies = detail::workspace_dependencies(
        design, context_owner, catalogs);
    architecture.dependencies = detail::workspace_dependencies(
        design, architecture_owner, catalogs);
    assert(has_dependency(architecture.dependencies, context, context.fingerprint));
    assert(has_dependency(architecture.dependencies, specification, specification.fingerprint));
    // A package user depends on the package declaration only (IEEE
    // 1076-2019 13.5): the body is never one of its dependencies.
    assert(!has_dependency(architecture.dependencies, body, body.fingerprint));
    assert(!has_dependency(context.dependencies, body, body.fingerprint));
    fsim::diagnostic::Engine consistent;
    assert(detail::validate_workspace_dependencies(catalogs, consistent));
    assert(!consistent.has_error());

    // A new body leaves the context and the architecture current.
    const auto context_fingerprint = context.fingerprint;
    body.fingerprint = body.id + "-v2";
    context.dependencies = detail::workspace_dependencies(
        design, context_owner, catalogs);
    assert(context.fingerprint == context_fingerprint);
    assert(!has_dependency(context.dependencies, body, body.fingerprint));
    fsim::diagnostic::Engine replaced_body;
    assert(detail::validate_workspace_dependencies(catalogs, replaced_body));
    assert(!replaced_body.has_error());

    // A new package declaration makes them obsolete (13.5).
    const auto old_specification_fingerprint = specification.fingerprint;
    specification.fingerprint = specification.id + "-v2";
    context.dependencies = detail::workspace_dependencies(
        design, context_owner, catalogs);
    assert(has_dependency(context.dependencies, specification,
        specification.fingerprint));
    assert(has_dependency(architecture.dependencies, specification,
        old_specification_fingerprint));
    fsim::diagnostic::Engine stale;
    assert(!detail::validate_workspace_dependencies(catalogs, stale));
    assert(has_code(stale, "FSIM-WS-002"));
    // Reported by its unit, as a compile's obsolete record is (gate BE NGF
    // 74): the architecture of library work, through support's package.
    assert(std::ranges::any_of(stale.diagnostics(), [&](const auto& diagnostic) {
        return diagnostic.message.find("library 'work' architecture '")
                != std::string::npos
            && diagnostic.message.find(
                   "must be recompiled: dependency 'support.")
                != std::string::npos;
    }));
}

void test_separate_package_compilation(const std::filesystem::path& directory)
{
    auto specification = accepted(directory, "specification", package_specification);
    assert(!std::filesystem::exists(directory / "specification.vhd"));
    {
        auto incomplete = specification;
        fsim::diagnostic::Engine diagnostics;
        assert(!detail::validate_and_link_vhdl_compiled_environment(
            incomplete, diagnostics, false));
        assert(has_code(diagnostics, "FSIM-FE-VHDECL-001"));
    }
    auto body = accepted(directory, "body", package_body, &specification);
    assert(!std::filesystem::exists(directory / "body.vhd"));
    fsim::diagnostic::Engine body_diagnostics;
    assert(detail::validate_and_link_vhdl_compiled_environment(
        body, body_diagnostics, false));
    const auto package = body.find_unit(semantic::UnitKind::vhdl_package,
        "support", "shared_values");
    assert(package && package->vhdl != nullptr);
    const auto package_body_unit = std::ranges::find_if(body.vhdl_units(),
        [](const auto& unit) {
            return unit.library == "support" && unit.name == "shared_values"
                && unit.kind == vh::UnitKind::package && !unit.primary_name.empty();
        });
    assert(package_body_unit != body.vhdl_units().end());
    assert(has_reference(body, package_body_unit->id,
        semantic::CompiledReferenceKind::package, package->identity->id));
    const auto& late = named_declaration(body, *package->vhdl, "late");
    assert(late.deferred && late.completion);
    const auto completion = body.find_declaration(*late.completion);
    assert(completion && completion->vhdl != nullptr);
    assert(completion->vhdl->initializer);

    auto context = accepted(directory, "context", R"(
context shared_context is
  library support;
  use support.shared_values.all;
end context;
)",
        &body);
    auto entity = accepted(directory, "entity", R"(
library support;
context support.shared_context;
entity consumer is
end entity;
)",
        &context, "work");
    auto design = accepted(directory, "architecture", R"(
library support;
context support.shared_context;
architecture rtl of consumer is
  constant total : word := plus_base(base) + late;
begin
end architecture;
)",
        &entity, "work");
    assert(!std::filesystem::exists(directory / "context.vhd"));
    assert(!std::filesystem::exists(directory / "entity.vhd"));
    const auto architecture = design.find_unit(semantic::UnitKind::vhdl_architecture,
        "work", "consumer", "rtl");
    assert(architecture && architecture->vhdl != nullptr);
    const auto compiled_context = design.find_unit(semantic::UnitKind::vhdl_context,
        "support", "shared_context");
    const auto compiled_specification = design.find_unit(semantic::UnitKind::vhdl_package,
        "support", "shared_values");
    assert(compiled_context && compiled_specification);
    assert(has_reference(design, architecture->identity->id,
        semantic::CompiledReferenceKind::context, compiled_context->identity->id));
    assert(has_reference(design, compiled_context->identity->id,
        semantic::CompiledReferenceKind::package, compiled_specification->identity->id));
    const auto& total = named_declaration(design, *architecture->vhdl, "total");
    assert(total.subtype && total.initializer);
    const semantic::CompiledDesignResolver resolver { design, architecture->identity->id };
    const auto resolved = resolver.effective_vhdl_subtype(*total.subtype, total.scope);
    assert(resolved && resolved->domain == vh::ValueDomain::integer);
    const auto specialized = semantic::make_specialized_hir_unit(
        design, architecture->identity->id,
        std::span<const semantic::SpecializedHirActualIdentity> { });
    assert(specialized);
    assert(specialized->evaluate_integral_expression(*total.initializer) == 59);
    const auto compiled_package = design.find_unit(semantic::UnitKind::vhdl_package,
        "support", "shared_values");
    assert(compiled_package && compiled_package->vhdl != nullptr);
    const auto& pattern = named_declaration(design, *compiled_package->vhdl, "pattern");
    const auto packed = specialized->evaluate_vhdl_packed_value_declaration(pattern.id);
    assert(packed && packed->bits == "1010");
    const auto& label = named_declaration(design, *compiled_package->vhdl, "label_text");
    assert(specialized->evaluate_string_declaration(label.id) == "OK");
    test_context_dependency_fingerprints(design, compiled_context->identity->id,
        architecture->identity->id);

    // A VHDL-2019 consumer of a VHDL-2008 context: one package family.
    fsim::diagnostic::Engine family;
    const auto newer = compile(directory, "standard_family", R"(
library support;
context support.shared_context;
entity newer_consumer is end entity;
)",
        family, &context, "work", "2019");
    assert(newer);
    assert(!has_code(family, "FSIM-FE-VHORDER-011"));
}


void test_configuration_binding_dependencies(const std::filesystem::path& directory)
{
    auto design = accepted(directory, "configuration_binding_dependencies", R"(
entity bound_target is end entity;
architecture chosen of bound_target is begin end architecture;
entity bound_owner is end entity;
architecture owner_arch of bound_owner is
  component leaf is end component;
  for leaf_instance : leaf use entity WORK.bound_target(Chosen);
begin
  leaf_instance : leaf;
end architecture;
configuration target_configuration of bound_target is
  for chosen
  end for;
end configuration;
configuration owner_configuration of bound_owner is
  for owner_arch
    for leaf_instance : leaf use configuration WORK.target_configuration;
    end for;
  end for;
end configuration;
)", nullptr, "work");

    const auto bound_target = design.find_unit(
        semantic::UnitKind::vhdl_entity, "work", "bound_target");
    const auto chosen_architecture = design.find_unit(
        semantic::UnitKind::vhdl_architecture,
        "work", "bound_target", "chosen");
    const auto target_configuration = design.find_unit(
        semantic::UnitKind::vhdl_configuration,
        "work", "target_configuration", "bound_target");
    const auto owner_architecture = design.find_unit(
        semantic::UnitKind::vhdl_architecture,
        "work", "bound_owner", "owner_arch");
    const auto owner_configuration = design.find_unit(
        semantic::UnitKind::vhdl_configuration,
        "work", "owner_configuration", "bound_owner");
    assert(bound_target && chosen_architecture && target_configuration
        && owner_architecture && owner_configuration);
    assert(bound_target->identity && chosen_architecture->identity
        && target_configuration->identity && owner_architecture->identity
        && owner_configuration->identity);
    assert(has_reference(design, owner_architecture->identity->id,
        semantic::CompiledReferenceKind::entity, bound_target->identity->id));
    assert(has_reference(design, owner_architecture->identity->id,
        semantic::CompiledReferenceKind::architecture,
        chosen_architecture->identity->id));
    assert(has_reference(design, owner_configuration->identity->id,
        semantic::CompiledReferenceKind::configuration,
        target_configuration->identity->id));

    detail::WorkspaceCatalogs catalogs;
    workspace::LibraryCatalog work_catalog;
    work_catalog.location.name = "work";
    std::map<std::string, std::string> fingerprints;
    std::size_t artifact_index { };
    for (auto& [id, unit] : detail::compiled_object_unit_entries(
             design, "work")) {
        (void)id;
        workspace::ArtifactRecord artifact;
        artifact.id = "binding-unit-" + std::to_string(artifact_index++);
        artifact.fingerprint = artifact.id + "-fingerprint";
        fingerprints.emplace(workspace::unit_identity(unit), artifact.fingerprint);
        artifact.units.push_back({ std::move(unit), { } });
        work_catalog.artifacts.push_back(std::move(artifact));
    }
    catalogs.push_back(std::move(work_catalog));
    const auto has_dependency = [&](const auto& dependencies,
                                    const std::string_view kind,
                                    const std::string_view name,
                                    const std::string_view primary_name) {
        return std::ranges::any_of(dependencies, [&](const auto& dependency) {
            const auto fingerprint = fingerprints.find(
                workspace::unit_identity(dependency.unit));
            return dependency.library == "work"
                && dependency.unit.language == "vhdl"
                && dependency.unit.kind == kind
                && dependency.unit.name == name
                && dependency.unit.primary_name == primary_name
                && fingerprint != fingerprints.end()
                && dependency.fingerprint == fingerprint->second;
        });
    };
    const std::array architecture_owner { owner_architecture->identity->id };
    const std::array configuration_owner { owner_configuration->identity->id };
    const auto architecture_dependencies = detail::workspace_dependencies(
        design, architecture_owner, catalogs);
    const auto configuration_dependencies = detail::workspace_dependencies(
        design, configuration_owner, catalogs);
    assert(has_dependency(architecture_dependencies,
        "entity", "bound_target", ""));
    assert(has_dependency(architecture_dependencies,
        "architecture", "chosen", "bound_target"));
    assert(has_dependency(configuration_dependencies,
        "configuration", "target_configuration", "bound_target"));

    fsim::diagnostic::Engine missing_architecture;
    assert(!compile(directory, "missing_bound_architecture", R"(
entity unresolved_owner is end entity;
architecture top of unresolved_owner is
  component leaf is end component;
  for leaf_instance : leaf use entity WORK.bound_target(absent_architecture);
begin
  leaf_instance : leaf;
end architecture;
)", missing_architecture, &design, "work"));
    assert(has_code(missing_architecture, "FSIM-FE-VHORDER-006"));

    fsim::diagnostic::Engine missing_configuration;
    assert(!compile(directory, "missing_bound_configuration", R"(
configuration unresolved_configuration of bound_owner is
  for owner_arch
    for leaf_instance : leaf use configuration WORK.absent_configuration;
    end for;
  end for;
end configuration;
)", missing_configuration, &design, "work"));
    assert(has_code(missing_configuration, "FSIM-FE-VHORDER-008"));
}

void test_configuration_default_architecture_dependencies(
    const std::filesystem::path& directory)
{
    const auto design = accepted(directory, "configuration_default_architecture", R"(
entity default_target is end entity;
architecture arch_a of default_target is begin end architecture;
architecture arch_b of default_target is begin end architecture;
entity explicit_target is end entity;
architecture arch_a of explicit_target is begin end architecture;
architecture arch_b of explicit_target is begin end architecture;
entity default_owner is end entity;
architecture default_owner_arch of default_owner is
  component leaf is end component;
  for instance : leaf use entity work.default_target;
begin instance : leaf; end architecture;
entity explicit_owner is end entity;
architecture explicit_owner_arch of explicit_owner is
  component leaf is end component;
  for instance : leaf use entity work.explicit_target(arch_a);
begin instance : leaf; end architecture;
)", nullptr, "work");
    const auto unit_id = [&](const std::string_view name,
                             const std::string_view primary) {
        const auto found = std::ranges::find_if(
            design.vhdl_hir.units(), [&](const vh::Unit& unit) {
                return unit.kind == vh::UnitKind::architecture
                    && unit.name == name && unit.primary_name == primary;
            });
        assert(found != design.vhdl_hir.units().end());
        return found->id;
    };
    const auto default_owner = unit_id("default_owner_arch", "default_owner");
    const auto explicit_owner = unit_id("explicit_owner_arch", "explicit_owner");
    const auto default_a = unit_id("arch_a", "default_target");
    const auto default_b = unit_id("arch_b", "default_target");
    const auto explicit_a = unit_id("arch_a", "explicit_target");
    const auto explicit_b = unit_id("arch_b", "explicit_target");
    assert(has_reference(design, default_owner,
        semantic::CompiledReferenceKind::architecture, default_a));
    assert(has_reference(design, default_owner,
        semantic::CompiledReferenceKind::architecture, default_b));
    assert(has_reference(design, explicit_owner,
        semantic::CompiledReferenceKind::architecture, explicit_a));
    assert(!has_reference(design, explicit_owner,
        semantic::CompiledReferenceKind::architecture, explicit_b));

    detail::WorkspaceCatalogs catalogs;
    workspace::LibraryCatalog work;
    work.location.name = "work";
    workspace::ArtifactRecord artifact;
    artifact.id = "default-architecture-units";
    artifact.fingerprint = "default-architecture-fingerprint";
    for (auto& [id, unit] : detail::compiled_object_unit_entries(design, "work")) {
        (void)id;
        artifact.units.push_back({ std::move(unit), { } });
    }
    work.artifacts.push_back(std::move(artifact));
    catalogs.push_back(std::move(work));
    const auto has_architecture_dependency = [&](const semantic::UnitId owner,
                                                 const std::string_view name,
                                                 const std::string_view primary) {
        const std::array owners { owner };
        const auto dependencies = detail::workspace_dependencies(
            design, owners, catalogs);
        return std::ranges::any_of(dependencies, [&](const auto& dependency) {
            return dependency.fingerprint == "default-architecture-fingerprint"
                && dependency.unit.language == "vhdl"
                && dependency.unit.kind == "architecture"
                && dependency.unit.name == name
                && dependency.unit.primary_name == primary;
        });
    };
    assert(has_architecture_dependency(default_owner, "arch_a", "default_target"));
    assert(has_architecture_dependency(default_owner, "arch_b", "default_target"));
    assert(has_architecture_dependency(explicit_owner, "arch_a", "explicit_target"));
    assert(!has_architecture_dependency(explicit_owner, "arch_b", "explicit_target"));
}

void test_compiled_body_conformance(const std::filesystem::path& directory)
{
    auto specification = accepted(directory, "conformance_specification", R"(
package declarations is
  constant completed : integer := 1;
  constant deferred : integer;
end package;
)");
    fsim::diagnostic::Engine wrong_subtype;
    assert(!compile(directory, "wrong_subtype", R"(
package body declarations is
  constant deferred : boolean := true;
end package body;
)",
        wrong_subtype, &specification));
    assert(has_code(wrong_subtype, "FSIM-FE-VHDECL-002"));

    fsim::diagnostic::Engine missing_constant;
    assert(!compile(directory, "missing_constant", R"(
package body declarations is
end package body;
)",
        missing_constant, &specification));
    assert(has_code(missing_constant, "FSIM-FE-VHDECL-001"));

    fsim::diagnostic::Engine redeclaration;
    assert(!compile(directory, "redeclaration", R"(
package body declarations is
  constant completed : integer := 2;
  constant deferred : integer := 3;
end package body;
)",
        redeclaration, &specification));
    assert(has_code(redeclaration, "FSIM-FE-VHDECL-003"));

    auto constrained = accepted(directory, "constraint_specification", R"(
package constrained is
  constant value : integer range 0 to 3;
end package;
)");
    fsim::diagnostic::Engine wrong_constraint;
    assert(!compile(directory, "wrong_constraint", R"(
package body constrained is
  constant value : integer range 0 to 4 := 2;
end package body;
)",
        wrong_constraint, &constrained));
    assert(has_code(wrong_constraint, "FSIM-FE-VHDECL-002"));

    auto function_specification = accepted(directory, "function_specification", R"(
package subprograms is
  function value(argument : integer) return integer;
end package;
)");
    fsim::diagnostic::Engine wrong_formal;
    assert(!compile(directory, "wrong_formal", R"(
package body subprograms is
  function value(different : integer) return integer is
  begin
    return different;
  end function;
end package body;
)",
        wrong_formal, &function_specification));
    assert(has_code(wrong_formal, "FSIM-FE-VHDECL-004"));
}

void test_missing_workspace_entity(const std::filesystem::path& directory)
{
    const semantic::CompiledDesign empty_environment;
    fsim::diagnostic::Engine diagnostics;
    assert(!compile(directory, "missing_entity", R"(
architecture rtl of absent is
begin
end architecture;
)",
        diagnostics, &empty_environment, "work"));
    assert(has_code(diagnostics, "FSIM-FE-VHORDER-001"));
}

void test_workspace_compile_environment_isolation(const std::filesystem::path& directory)
{
    struct RestoreDirectory {
        std::filesystem::path previous { std::filesystem::current_path() };
        ~RestoreDirectory()
        {
            std::error_code error;
            std::filesystem::current_path(previous, error);
        }
    } restore;
    const auto root = directory / "environment-isolation";
    std::filesystem::create_directory(root);
    std::filesystem::current_path(root);
    const auto compile_source = [](const std::string& name, const std::string& language,
                                    const std::string& standard, const std::string_view source,
                                    const bool success = true,
                                    const std::string& library = "work") {
        {
            std::ofstream output(name);
            output << source;
            assert(output.good());
        }
        const std::vector<std::string> arguments { "fsim", "compile", "--quiet",
            "--lang", language, "--standard", standard, "--library", library,
            "--jobs", "8", name };
        std::vector<const char*> raw;
        for (const auto& argument : arguments) {
            raw.push_back(argument.c_str());
        }
        std::istringstream input;
        std::ostringstream output;
        std::ostringstream error;
        const auto status = fsim::cli::run(static_cast<int>(raw.size()), raw.data(),
            fsim::app::make_cli_services(input), output, error);
        if ((status == 0) != success) {
            std::cerr << name << ": " << output.str() << error.str();
        }
        assert((status == 0) == success);
        std::filesystem::remove(name);
        return error.str();
    };
    compile_source("legacy.vhd", "vhdl", "2008", R"(
package legacy_values is
  constant base : integer := 17;
end package;
entity legacy_entity is end entity;
)");
    // A VHDL-2008 context declaration names its library, never WORK (IEEE
    // 1076-2008 13.3): it and its package are in library LEGACY_CONTEXTS.
    compile_source("legacy_context.vhd", "vhdl", "2008", R"(
package legacy_context_values is
  constant base : integer := 17;
end package;
context legacy_context is
  library legacy_contexts;
  use legacy_contexts.legacy_context_values.all;
end context;
)",
        true, "legacy_contexts");
    compile_source("shared_values.sv", "systemverilog", "2017", R"(
package shared_values;
  parameter int base = 5;
endpackage
)");
    compile_source("modern.vhd", "vhdl", "2019", R"(
package modern_values is
  constant base : integer := 19;
end package;
)");
    compile_source("native.v", "verilog", "2005", R"(
module native_module;
endmodule
)");
    compile_source("consumer.sv", "systemverilog", "2017", R"(
module consumer;
  import shared_values::*;
  localparam int result = base;
  native_module implementation();
endmodule
)");
    compile_source("older_consumer.vhd", "vhdl", "2008", R"(
use work.legacy_values.all;
entity older_consumer is
  generic (value : integer := base);
end entity;
)");
    compile_source("newer_consumer.vhd", "vhdl", "2019", R"(
use work.modern_values.all;
entity newer_consumer is
  generic (value : integer := base);
end entity;
)");
    // VHDL-2019 units use VHDL-2008 ones: standards of one package family
    // mix.
    const auto family = compile_source("family.vhd", "vhdl", "2019", R"(
use work.legacy_values.all;
entity family_package is end entity;
library legacy_contexts;
context legacy_contexts.legacy_context;
entity family_context is end entity;
architecture family_architecture of legacy_entity is
begin
end architecture;
)");
    assert(family.find("FSIM-FE-VHORDER-011") == std::string::npos);
    // Every edition mixes (owner 11-23): a VHDL-2019 unit uses VHDL-1993
    // ones ...
    compile_source("ancient.vhd", "vhdl", "1993", R"(
package ancient_values is
  constant base : integer := 3;
end package;
entity ancient_entity is end entity;
)");
    const auto newer_of_ancient = compile_source("newer_of_ancient.vhd", "vhdl", "2019", R"(
use work.ancient_values.all;
entity newer_of_ancient_package is end entity;
architecture newer_of_ancient_architecture of ancient_entity is
begin
end architecture;
)");
    assert(newer_of_ancient.find("FSIM-FE-VHORDER-011") == std::string::npos);
    // ... but a unit never depends on a user unit of a newer edition.
    const auto incompatible = compile_source("incompatible.vhd", "vhdl", "1993", R"(
use work.modern_values.all;
entity incompatible_package is end entity;
)",
        false);
    assert(incompatible.find("FSIM-FE-VHORDER-011") != std::string::npos);
    assert(incompatible.find("VHDL package") != std::string::npos);
    assert(incompatible.find("newer edition") != std::string::npos);
    const auto replaced = compile_source("legacy.vhd", "vhdl", "2019", R"(
use work.legacy_values.all;
entity replacement is end entity;
)",
        false);
    assert(replaced.find("FSIM-FE-VHORDER-004") != std::string::npos);
    assert(replaced.find("FSIM-FE-VHORDER-011") == std::string::npos);

    std::string error;
    const workspace::Store store { root };
    const auto catalog = store.read_library("work", error);
    assert(catalog);
    for (const std::string_view name : { "legacy_values", "modern_values", "shared_values", "native_module" }) {
        assert(std::ranges::any_of(catalog->artifacts, [&](const auto& artifact) {
            return std::ranges::any_of(artifact.units, [&](const auto& owned) {
                return owned.unit.name == name;
            });
        }));
    }

    const auto check_context_identity = [&](const std::string_view case_name,
                                            const bool producer_extended,
                                            const bool consumer_extended) {
        const auto scenario = root / std::string { case_name };
        std::filesystem::create_directory(scenario);
        std::filesystem::current_path(scenario);
        const std::string producer = producer_extended ? R"(
context \ctx\ is
  library ieee;
  use ieee.std_logic_1164.all;
end context \ctx\;
)" : R"(
context ctx is
  library ieee;
  use ieee.std_logic_1164.all;
end context ctx;
)";
        compile_source("context.vhd", "vhdl", "2008", producer, true,
            "support");
        const std::string consumer = consumer_extended ? R"(
library support;
context support.\ctx\;
entity context_consumer is end entity;
)" : R"(
library support;
context support.ctx;
entity context_consumer is end entity;
)";
        // A VHDL-2019 consumer of a VHDL-2008 context (one package family)
        // finds it only under the same identifier.
        const bool exact = producer_extended == consumer_extended;
        const auto diagnostic = compile_source("consumer.vhd", "vhdl", "2019",
            consumer, exact);
        assert((diagnostic.find("FSIM-FE-VHORDER-003") != std::string::npos)
            == !exact);
        assert(diagnostic.find("FSIM-FE-VHORDER-011") == std::string::npos);
    };
    for (const auto& [case_name, producer_extended, consumer_extended] : {
             std::tuple { "basic-exact", false, false },
             std::tuple { "basic-to-extended", false, true },
             std::tuple { "extended-exact", true, true },
             std::tuple { "extended-to-basic", true, false } }) {
        const auto previous = std::filesystem::current_path();
        check_context_identity(case_name, producer_extended, consumer_extended);
        std::filesystem::current_path(previous);
    }
}

void test_vhdl_identifier_forms_survive_compiled_metadata_round_trip(
    const std::filesystem::path& directory)
{
    // Keep the top entity pair distinct from the same-named context pair:
    // primary design-unit names share the library identity namespace.
    const auto design = accepted(directory, "identifier-form-pair", R"(
context ctx is
  library ieee;
  use ieee.std_logic_1164.all;
end context ctx;

context \ctx\ is
  library ieee;
  use ieee.std_logic_1164.all;
end context \ctx\;

entity ctx_target is end entity;
architecture rtl of ctx_target is begin end architecture;
entity \ctx_target\ is end entity;
architecture rtl of \ctx_target\ is begin end architecture;
)", nullptr, "work");
    const auto entries = detail::compiled_unit_metadata_entries(design, "work");
    std::vector<fsim::library::UnitIndexEntry> contexts;
    for (const auto& entry : entries) {
        if (entry.language == "vhdl" && entry.kind == "context")
            contexts.push_back(entry);
    }
    assert(contexts.size() == 2U);
    assert(contexts[0].name == contexts[1].name);
    assert(contexts[0].name_form != contexts[1].name_form);
    assert(std::ranges::any_of(contexts, [](const auto& entry) {
        return entry.name_form == fsim::library::VhdlIdentifierForm::basic;
    }));
    assert(std::ranges::any_of(contexts, [](const auto& entry) {
        return entry.name_form == fsim::library::VhdlIdentifierForm::extended;
    }));
    assert(detail::compiled_unit_metadata_key(contexts[0], "work")
        != detail::compiled_unit_metadata_key(contexts[1], "work"));

    const auto basic_top = fsim::elaboration::elaboration_detail::choose_top_unit(
        design, "ctx_target");
    const auto extended_top
        = fsim::elaboration::elaboration_detail::choose_top_unit(
            design, "\\ctx_target\\");
    assert(basic_top && basic_top->vhdl != nullptr
        && !basic_top->vhdl->extended_primary_name);
    assert(extended_top && extended_top->vhdl != nullptr
        && extended_top->vhdl->extended_primary_name);
}

// Every edition mixes by canonical types (owner 11-23): a VHDL-2008 design
// uses a VHDL-1993 package (constant, function, record of STD_LOGIC_VECTOR
// and UNSIGNED) and instantiates a VHDL-1993 entity with such ports, from the
// same workspace and from the 1993 library mapped into another workspace.
void test_mixed_edition_canonical_types(const std::filesystem::path& directory)
{
    struct RestoreDirectory {
        std::filesystem::path previous { std::filesystem::current_path() };
        ~RestoreDirectory()
        {
            std::error_code error;
            std::filesystem::current_path(previous, error);
        }
    } restore;
    const auto run = [](const std::vector<std::string>& arguments) {
        std::vector<const char*> raw;
        for (const auto& argument : arguments) {
            raw.push_back(argument.c_str());
        }
        std::istringstream input;
        std::ostringstream output;
        std::ostringstream error;
        const auto status = fsim::cli::run(static_cast<int>(raw.size()), raw.data(),
            fsim::app::make_cli_services(input), output, error);
        return std::pair { status, output.str() + error.str() };
    };
    const auto write = [](const std::string& name, const std::string_view text) {
        std::ofstream output(name);
        output << text;
        assert(output.good());
    };
    const std::string_view older = R"(
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
package p93 is
  constant k : std_logic_vector(3 downto 0) := "1010";
  function inc(x : std_logic_vector) return std_logic_vector;
  type rec is record
    v : std_logic_vector(3 downto 0);
    n : unsigned(3 downto 0);
  end record;
end package;
package body p93 is
  function inc(x : std_logic_vector) return std_logic_vector is
  begin
    return std_logic_vector(unsigned(x) + 1);
  end function;
end package body;
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity leaf93 is
  port (a : in std_logic_vector(3 downto 0); u : in unsigned(3 downto 0);
        y : out std_logic_vector(3 downto 0); z : out unsigned(3 downto 0));
end entity;
architecture rtl of leaf93 is
begin
  y <= not a;
  z <= u + 1;
end architecture;
)";
    const auto newer = [](const std::string_view library) {
        return std::string { R"(
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
library )" } + std::string { library } + ";\nuse " + std::string { library } + R"(.p93.all;
entity top08 is end entity;
architecture a of top08 is
  signal s : std_ulogic_vector(3 downto 0);
  signal v : std_logic_vector(3 downto 0) := "0011";
  signal y : std_logic_vector(3 downto 0);
  signal u : unsigned(3 downto 0) := "0101";
  signal z : unsigned(3 downto 0);
  signal r : rec;
begin
  s <= inc(k);
  r.v <= k and v;
  r.n <= u;
  leaf : entity )" + std::string { library } + R"(.leaf93 port map (a => v, u => u, y => y, z => z);
  process begin
    wait for 1 ns;
    assert s = "1011" report "s " & to_string(s) severity failure;
    assert y = "1100" report "y " & to_string(y) severity failure;
    assert z = "0110" report "z " & to_string(z) severity failure;
    assert r.v = "0010" severity failure;
    assert r.n = "0101" severity failure;
    report "MIXED-EDITION-PASS";
    wait;
  end process;
end architecture;
)";
    };
    const auto simulate_top = [&](const std::string& library) {
        write("top08.vhd", newer(library));
        const auto compiled = run({ "fsim", "compile", "--quiet", "--standard", "2008", "top08.vhd" });
        if (compiled.first != 0) {
            std::cerr << compiled.second;
        }
        assert(compiled.first == 0);
        const auto elaborated = run({ "fsim", "elaborate", "--quiet", "--top", "top08" });
        if (elaborated.first != 0) {
            std::cerr << elaborated.second;
        }
        assert(elaborated.first == 0);
        const auto simulated = run({ "fsim", "simulate" });
        if (simulated.first != 0
            || simulated.second.find("MIXED-EDITION-PASS") == std::string::npos) {
            std::cerr << simulated.second;
        }
        assert(simulated.first == 0);
        assert(simulated.second.find("MIXED-EDITION-PASS") != std::string::npos);
    };

    // The same workspace.
    const auto same = directory / "mixed-edition-same";
    std::filesystem::create_directory(same);
    std::filesystem::current_path(same);
    write("p93.vhd", older);
    assert(run({ "fsim", "compile", "--quiet", "--standard", "1993", "--library", "lib93", "p93.vhd" }).first == 0);
    simulate_top("lib93");

    // The 1993 library mapped into another workspace.
    const auto mapped = directory / "mixed-edition-mapped";
    std::filesystem::create_directory(mapped);
    std::filesystem::current_path(mapped);
    const auto mapped_library = (same / ".fsim" / "libraries" / "lib93").string();
    assert(run({ "fsim", "library", "map", "lib93", mapped_library }).first == 0);
    simulate_top("lib93");

    // Types of one edition keep their own relations in a mixed design: a
    // VHDL-1993 component port of STD_ULOGIC_VECTOR bound to a VHDL-1993
    // entity port of STD_LOGIC_VECTOR (distinct types in 1993) is rejected
    // under a VHDL-2008 top too.
    const auto strict = directory / "mixed-edition-strict-1993";
    std::filesystem::create_directory(strict);
    std::filesystem::current_path(strict);
    write("l.vhd", R"(
library ieee; use ieee.std_logic_1164.all;
entity leaf is port (a : in std_logic_vector(1 downto 0)); end leaf;
architecture a of leaf is begin end a;
)");
    write("t.vhd", R"(
library ieee; use ieee.std_logic_1164.all;
entity t93 is end t93;
architecture a of t93 is
  component leaf port (a : in std_ulogic_vector(1 downto 0)); end component;
  signal s : std_ulogic_vector(1 downto 0);
begin
  u : leaf port map (a => s);
end a;
)");
    write("top.vhd", R"(
entity top08 is end entity;
architecture a of top08 is begin u : entity work.t93; end architecture;
)");
    assert(run({ "fsim", "compile", "--quiet", "--standard", "1993", "l.vhd", "t.vhd" }).first == 0);
    assert(run({ "fsim", "compile", "--quiet", "--standard", "2008", "top.vhd" }).first == 0);
    const auto late = run({ "fsim", "elaborate", "--quiet", "--top", "top08" });
    if (late.second.find("FSIM-ELAB-VHCOMP-007") == std::string::npos) {
        std::cerr << late.second;
    }
    assert(late.first != 0);
    assert(late.second.find("FSIM-ELAB-VHCOMP-007") != std::string::npos);

    // A VHDL-1987 file parameter (an interface object of a file type) cannot
    // cross editions (rule 6); the package's other subprograms can.
    const auto files = directory / "mixed-edition-1987-files";
    std::filesystem::create_directory(files);
    std::filesystem::current_path(files);
    write("f87.vhd", R"(
package f87 is
  type intfile is file of integer;
  procedure put(f : out intfile; v : integer);
  procedure plain(v : integer);
end f87;
package body f87 is
  procedure put(f : out intfile; v : integer) is begin write(f, v); end;
  procedure plain(v : integer) is begin end;
end f87;
)");
    assert(run({ "fsim", "compile", "--quiet", "--standard", "1987", "f87.vhd" }).first == 0);
    const auto caller = [](const bool file_call) {
        return std::string { R"(
use work.f87.all;
entity u93 is end entity;
architecture a of u93 is
begin
  process
    file f : intfile open write_mode is "x.bin";
  begin
)" } + (file_call ? "    put(f, 1);\n" : "") + R"(    plain(2);
    wait;
  end process;
end architecture;
)";
    };
    write("u93.vhd", caller(true));
    const auto rejected = run({ "fsim", "compile", "--quiet", "--standard", "1993", "u93.vhd" });
    assert(rejected.first != 0);
    assert(rejected.second.find("FSIM-FE-VHORDER-011") != std::string::npos);
    assert(rejected.second.find("VHDL-1987 file parameter") != std::string::npos);
    write("u93.vhd", caller(false));
    const auto accepted = run({ "fsim", "compile", "--quiet", "--standard", "1993", "u93.vhd" });
    if (accepted.first != 0) {
        std::cerr << accepted.second;
    }
    assert(accepted.first == 0);
}

// A value assigned to an object of an enumeration subtype belongs to the
// subtype (IEEE 1076-2008 10.5.2.1, 10.6.2.1, 4.2.2.1): a nine-value X01
// variable, signal and parameter reject 'Z' on both engines; a VHDL-1987
// CHARACTER (NUL to DEL, owner 11-23 rule 3) rejects CHARACTER'VAL(200)
// from a VHDL-1993 caller and accepts 'A'.
void test_enumeration_subtype_checks(const std::filesystem::path& directory)
{
    struct RestoreDirectory {
        std::filesystem::path previous { std::filesystem::current_path() };
        ~RestoreDirectory()
        {
            std::error_code error;
            std::filesystem::current_path(previous, error);
        }
    } restore;
    const auto run = [](const std::vector<std::string>& arguments) {
        std::vector<const char*> raw;
        for (const auto& argument : arguments) {
            raw.push_back(argument.c_str());
        }
        std::istringstream input;
        std::ostringstream output;
        std::ostringstream error;
        const auto status = fsim::cli::run(static_cast<int>(raw.size()), raw.data(),
            fsim::app::make_cli_services(input), output, error);
        return std::pair { status, output.str() + error.str() };
    };
    const auto write = [](const std::string& name, const std::string_view text) {
        std::ofstream output(name);
        output << text;
        assert(output.good());
    };
    const auto expect = [&](const std::string& top, const bool passes) {
        assert(run({ "fsim", "elaborate", "--quiet", "--top", top }).first == 0);
        for (const std::string engine : { "v4", "interpreter" }) {
            const auto simulated = run({ "fsim", "simulate", "--engine", engine });
            const bool reached = simulated.second.find("SUBTYPE-REACHED") != std::string::npos;
            // The subtype check's message (Q-BF-10): the range form of the
            // subtype's base type (STD_ULOGIC literals, CHARACTER positions).
            const bool failed = simulated.second.find("VHDL value outside of the") != std::string::npos;
            if (reached != passes || failed == passes) {
                std::cerr << top << ' ' << engine << ": " << simulated.second;
            }
            assert(reached == passes);
            assert(failed != passes);
        }
    };

    const auto x01 = directory / "enumeration-subtype-x01";
    std::filesystem::create_directory(x01);
    std::filesystem::current_path(x01);
    const std::vector<std::pair<std::string, std::string>> cases {
        { "x01_variable", R"(
  process
    variable x : X01;
    variable z : std_ulogic := 'Z';
  begin
    x := z;
    report "SUBTYPE-REACHED";
    wait;
  end process;
)" },
        { "x01_signal", R"(
  signal x : X01;
  signal z : std_ulogic := 'Z';
begin
  process begin
    wait for 1 ns;
    x <= z;
    wait for 1 ns;
    report "SUBTYPE-REACHED";
    wait;
  end process;
)" },
        { "x01_parameter", R"(
  procedure p(v : X01) is begin end;
begin
  process
    variable z : std_ulogic := 'Z';
  begin
    p(z);
    report "SUBTYPE-REACHED";
    wait;
  end process;
)" },
    };
    for (const auto& [name, body] : cases) {
        const bool declarations = body.find("\nbegin\n") != std::string::npos;
        write(name + ".vhd", "library ieee; use ieee.std_logic_1164.all;\nentity " + name
                + " is end entity;\narchitecture a of " + name + " is\n"
                + (declarations ? "" : "begin\n") + body + "end architecture;\n");
        assert(run({ "fsim", "compile", "--quiet", "--standard", "2008", name + ".vhd" }).first == 0);
        expect(name, false);
    }

    const auto character = directory / "enumeration-subtype-1987-character";
    std::filesystem::create_directory(character);
    std::filesystem::current_path(character);
    write("c87.vhd", R"(
package c87 is
  procedure take(c : character);
end c87;
package body c87 is
  procedure take(c : character) is
    variable v : character;
  begin
    v := c;
  end;
end c87;
)");
    assert(run({ "fsim", "compile", "--quiet", "--standard", "1987", "c87.vhd" }).first == 0);
    for (const auto& [name, value, passes] : {
             std::tuple { std::string { "high" }, std::string { "character'val(200)" }, false },
             std::tuple { std::string { "low" }, std::string { "'A'" }, true } }) {
        const auto top = "t93_" + name;
        write(top + ".vhd", "use work.c87.all;\nentity " + top + " is end " + top
                + ";\narchitecture a of " + top + " is\nbegin\n  process\n  begin\n    take("
                + value + ");\n    report \"SUBTYPE-REACHED\";\n    wait;\n  end process;\nend a;\n");
        assert(run({ "fsim", "compile", "--quiet", "--standard", "1993", top + ".vhd" }).first == 0);
        expect(top, passes);
    }

    // Ports (owner 11-23): a formal whose subtype is narrower than its
    // actual's is checked at run time in the direction values cross it
    // (14.7.3), never rejected at elaboration; the 1987 CHARACTER port the
    // same way from a 1993 design.
    write("leaf87.vhd", R"(
entity leaf87 is
  port (p : in character);
end leaf87;
architecture a of leaf87 is
begin
  process
  begin
    wait for 1 ns;
    assert false report "SUBTYPE-REACHED" severity note;
    wait;
  end process;
end a;
)");
    assert(run({ "fsim", "compile", "--quiet", "--standard", "1987", "leaf87.vhd" }).first == 0);
    for (const auto& [name, value, passes] : {
             std::tuple { std::string { "high" }, std::string { "character'val(200)" }, false },
             std::tuple { std::string { "low" }, std::string { "'A'" }, true } }) {
        const auto top = "p93_" + name;
        write(top + ".vhd", "entity " + top + " is end " + top + ";\narchitecture a of " + top
                + " is\n  signal s : character := " + value
                + ";\nbegin\n  l : entity work.leaf87 port map (s);\nend a;\n");
        assert(run({ "fsim", "compile", "--quiet", "--standard", "1993", top + ".vhd" }).first == 0);
        expect(top, passes);
    }

    const auto ports = directory / "enumeration-subtype-ports";
    std::filesystem::create_directory(ports);
    std::filesystem::current_path(ports);
    struct PortCase {
        std::string name;
        std::string formal;
        std::string actual;
        std::string leaf;
        bool passes;
    };
    const std::vector<PortCase> port_cases {
        { "x01_in_z", "p : in X01", "signal s : std_ulogic := 'Z'", "", false },
        { "x01_in_one", "p : in X01", "signal s : std_ulogic := '1'", "", true },
        { "x01_out_z", "p : out std_ulogic", "signal s : X01", "p <= 'Z' after 1 ns;", false },
        { "natural_in_negative", "p : in natural", "signal s : integer := -1", "", false },
        { "natural_in_five", "p : in natural", "signal s : integer := 5", "", true },
    };
    for (const auto& port : port_cases) {
        write(port.name + ".vhd", "library ieee; use ieee.std_logic_1164.all;\nentity "
                + port.name + "_leaf is port (" + port.formal + "); end entity;\narchitecture a of "
                + port.name + "_leaf is\nbegin\n  " + port.leaf
                + "\nend architecture;\nlibrary ieee; use ieee.std_logic_1164.all;\nentity "
                + port.name + " is end entity;\narchitecture a of " + port.name + " is\n  "
                + port.actual + ";\nbegin\n  l : entity work." + port.name
                + "_leaf port map (s);\n  process\n  begin\n    wait for 2 ns;\n"
                  "    report \"SUBTYPE-REACHED\";\n    wait;\n  end process;\nend architecture;\n");
        assert(run({ "fsim", "compile", "--quiet", "--standard", "2008", port.name + ".vhd" }).first == 0);
        expect(port.name, port.passes);
    }
    // A checked input port takes its actual's value in the same delta as a
    // port that aliases its actual (14.7.3.3).
    write("x01_delta.vhd", R"(library ieee; use ieee.std_logic_1164.all;
entity x01_delta_leaf is port (p : in X01; seen : out natural := 0); end entity;
architecture a of x01_delta_leaf is
begin
  process
  begin
    wait for 1 ns;
    for i in 1 to 5 loop
      wait for 0 ns;
      if p = '1' then
        seen <= i;
        exit;
      end if;
    end loop;
    wait;
  end process;
end architecture;
library ieee; use ieee.std_logic_1164.all;
entity x01_delta is end entity;
architecture a of x01_delta is
  signal s : std_ulogic := '0';
  signal seen : natural;
begin
  l : entity work.x01_delta_leaf port map (s, seen);
  process
  begin
    wait for 1 ns;
    s <= '1';
    wait for 2 ns;
    report "SEEN " & integer'image(seen);
    wait;
  end process;
end architecture;
)");
    assert(run({ "fsim", "compile", "--quiet", "--standard", "2008", "x01_delta.vhd" }).first == 0);
    assert(run({ "fsim", "elaborate", "--quiet", "--top", "x01_delta" }).first == 0);
    for (const std::string engine : { "v4", "interpreter" }) {
        const auto simulated = run({ "fsim", "simulate", "--engine", engine });
        if (simulated.second.find("SEEN 1") == std::string::npos) {
            std::cerr << "x01_delta " << engine << ": " << simulated.second;
        }
        assert(simulated.second.find("SEEN 1") != std::string::npos);
    }
}

} // namespace

int main()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    TemporaryDirectory directory { std::filesystem::temp_directory_path()
        / ("fsim-workspace-vhdl-packages-" + std::to_string(nonce)) };
    std::filesystem::create_directories(directory.path);
    test_separate_package_compilation(directory.path);
    test_configuration_binding_dependencies(directory.path);
    test_configuration_default_architecture_dependencies(directory.path);
    test_compiled_body_conformance(directory.path);
    test_missing_workspace_entity(directory.path);
    test_workspace_compile_environment_isolation(directory.path);
    test_mixed_edition_canonical_types(directory.path);
    test_enumeration_subtype_checks(directory.path);
    test_vhdl_identifier_forms_survive_compiled_metadata_round_trip(
        directory.path);
}
