// SPDX-License-Identifier: Apache-2.0
#include "application_phase_profile.hpp"
#include "application_internal.hpp"
#include "application_systemc_bridge.hpp"
#include "application_standard_library_artifact.hpp"
#include "fsim/library/artifact.hpp"
#include "fsim/app/design_artifact.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis.hpp"
#include "application_compiled_environment.hpp"
#include "application_compiled_environment_sv.hpp"
#include "application_compiled_environment_vhdl.hpp"
#include "fsim/frontend/uvm_roles.hpp"
#include "fsim/frontend/coverage_resolution.hpp"
#include "fsim/frontend/class_resolution.hpp"
#include "fsim/frontend/class_inheritance.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis_stamp.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/semantic/compiled_design_normalization.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/support/teardown.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "application_compiled_source.hpp"
#include "application_standard_library_artifact_internal.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"
#include "fsim/support/vhdl_standard_package_form.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/compiler/object_cache.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/diagnostic.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/project/project.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/sha256.hpp"
#include "fsim/systemc/plugin_compiler.hpp"

#include <unordered_map>
#include <unordered_set>
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <future>
#include <ios>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace fsim::app {
using namespace application_detail;

namespace {

std::optional<project::SystemVerilogUvmRelease> selected_uvm_release(
    const project::Config& config,
    diagnostic::Engine& diagnostics) {
  auto selected = project::SystemVerilogUvmRelease::none;
  for (const auto& source_set : config.source_sets) {
    if (source_set.uvm_release == project::SystemVerilogUvmRelease::none) {
      continue;
    }
    if (source_set.language != project::Language::system_verilog) {
      diagnostics.error(
          "FSIM-UVM-VERSION-001",
          "a governed UVM release may be selected only for SystemVerilog");
      return std::nullopt;
    }
    if (selected != project::SystemVerilogUvmRelease::none
        && selected != source_set.uvm_release) {
      diagnostics.error(
          "FSIM-UVM-VERSION-001",
          "mixed governed UVM 1.2 and UVM 2020.3.1 source sets are not "
          "transactionally compatible");
      return std::nullopt;
    }
    selected = source_set.uvm_release;
  }
  return selected;
}

std::string uvm_source_identity(
    const project::SystemVerilogUvmRelease release,
    const std::span<const CheckedSource> sources,
    const std::string& library_identity) {
  if (release == project::SystemVerilogUvmRelease::none) {
    return {};
  }
  compiler::CacheKeyBuilder key;
  key.add("uvm-provenance-schema", "fsim-uvm-source-v1");
  key.add("uvm-release", project::to_string(release));
  // The precompiled library's kit (its key's sources digest).
  if (!library_identity.empty()) {
    key.add("uvm-library", library_identity);
  }
  for (const auto& source : sources) {
    key.add("source-content", source.content_digest);
    key.add("source-compilation-unit", source.compilation_unit_digest);
    for (const auto& dependency : source.dependencies) {
      key.add("dependency-content", dependency.content_digest);
    }
  }
  return key.finish();
}

bool validate_uvm_api_release(
    const project::SystemVerilogUvmRelease release,
    const frontend::ParsedDesign& parsed,
    diagnostic::Engine& diagnostics) {
  if (release == project::SystemVerilogUvmRelease::none) {
    return true;
  }
  // The library classes the release's API surface is told apart by, found
  // by their recorded roles (support::UvmRole).
  const auto has_class = [&](const support::UvmRole role) {
    return std::ranges::any_of(parsed.units, [&](const auto& unit) {
      return std::ranges::any_of(unit.systemverilog_classes,
          [&](const auto& declaration) {
            return declaration.uvm_role == role;
          });
    });
  };
  const bool has_uvm_object = has_class(support::UvmRole::object);
  const bool has_ieee_policy = has_class(support::UvmRole::policy);
  const auto compatibility =
      project::systemverilog_uvm_compatibility(release);
  const bool matches = has_uvm_object
      && has_ieee_policy == compatibility.ieee_policy_classes;
  if (!matches) {
    diagnostics.error(
        "FSIM-UVM-VERSION-002",
        "selected governed UVM release does not match the parsed uvm_pkg API "
        "surface");
  }
  return matches;
}

bool link_mapped_compiled_designs(
    CompilationWorkspace& checked,
    diagnostic::Engine& diagnostics)
{
  std::vector<std::string> mapped_libraries;
  mapped_libraries.reserve(checked.mapped_libraries.size());
  const auto append_mapped_library = [&](std::string library) {
    if (!library.empty()
        && std::ranges::find(mapped_libraries, library)
            == mapped_libraries.end()) {
      mapped_libraries.push_back(std::move(library));
    }
  };
  for (const auto& mapped : checked.mapped_libraries) {
    append_mapped_library(mapped.library);
    for (const auto& dependency : mapped.vhdl_package_dependencies) {
      const auto separator = dependency.package.find('.');
      append_mapped_library(
          dependency.package.substr(0, separator));
    }
  }
  std::vector<semantic::CompiledDesign> inputs;
  inputs.reserve(1U + checked.mapped_compiled_designs.size());
  for (auto& mapped : checked.mapped_compiled_designs) {
    inputs.push_back(std::move(mapped));
  }
  if (mapped_libraries.empty()) {
    inputs.push_back(std::move(
        static_cast<semantic::CompiledDesign&>(checked)));
  } else {
    // The compile's own units in a mapped library stay: only the local
    // records the mapped designs supply give way to them.
    const auto kept = local_units_not_supplied(
        checked, mapped_libraries, inputs);
    auto local = semantic::exclude_compiled_libraries(
        checked, mapped_libraries, kept);
    if (!local.ok()) {
      diagnostics.error("FSIM-SEM-0003", local.error);
      return false;
    }
    inputs.push_back(std::move(*local.design));
  }
  // Before analysis: the units it analyzes next keep their names for it
  // (gate BD2 K3; resolved by visibility there, 12.3, 12.4).
  const auto linked = install_linked_compiled_design(
      checked, std::move(inputs));
  if (!linked.ok()) {
    diagnostics.error(
        linked.diagnostic_code.empty()
            ? "FSIM-SEM-0003"
            : linked.diagnostic_code,
        linked.error);
    return false;
  }
  return true;
}

bool simple_vhdl_type_mark(const std::string_view spelling) {
  return !spelling.empty()
      && spelling.find_first_of(".:") == std::string_view::npos;
}

bool vhdl_type_declaration_form(
    const semantic::vhdl::DeclarationForm form) {
  using Form = semantic::vhdl::DeclarationForm;
  return form == Form::type || form == Form::subtype
      || form == Form::generic_type;
}

bool vhdl_declaration_directly_visible(
    const CompilationWorkspace& checked,
    const semantic::UnitId use_unit,
    const semantic::ScopeId use_scope,
    const semantic::DeclarationId candidate_id) {
  // BD2 E1 R2: scopes are a dense table; find_scope answers in O(1).
  const auto find_scope = [&](const semantic::ScopeId id)
      -> const semantic::Scope* {
    const auto* const answer = checked.find_scope(id);
    return answer;
  };
  const auto candidate = checked.find_declaration(candidate_id);
  if (!candidate || candidate->vhdl == nullptr) {
    return false;
  }
  const auto* candidate_scope = find_scope(candidate->vhdl->scope);
  if (candidate_scope == nullptr) {
    return false;
  }
  auto active = use_scope;
  for (std::size_t depth { };
       active.valid() && depth <= checked.semantics.scopes().size();
       ++depth) {
    if (active == candidate_scope->id) {
      return true;
    }
    const auto* scope = find_scope(active);
    if (scope == nullptr || !scope->parent) {
      break;
    }
    active = *scope->parent;
  }

  const auto owner = checked.find_unit(use_unit);
  if (!owner || owner->vhdl == nullptr) {
    return false;
  }
  const auto primary = checked.vhdl_primary_unit(*owner->vhdl);
  return primary && candidate_scope->unit == (**primary).id;
}

// IEEE 1076-1993 10.3, 10.4 (2008 12.3, 12.4): a directly visible library
// logical name (13.2) hides a declaration of its designator that is only
// potentially visible through a use clause. Analysis notes the declarations
// whose own type mark is a simple name with a visible library name of that
// designator (`library_named`); the declaration the mark's stored result
// selects (12.3, 12.4) decides here whether the library name hides it.
bool validate_vhdl_type_mark_visibility(
    const CompilationWorkspace& checked,
    const std::span<const semantic::DeclarationId> library_named,
    diagnostic::Engine& diagnostics) {
  if (library_named.empty()) {
    return true;
  }
  // BD2 E1 R2: scopes are a dense table; find_scope answers in O(1).
  const auto find_scope = [&](const semantic::ScopeId id)
      -> const semantic::Scope* {
    const auto* const answer = checked.find_scope(id);
    return answer;
  };
  std::unordered_set<std::uint32_t> noted;
  for (const auto id : library_named) {
    noted.insert(id.value());
  }
  std::unordered_set<std::uint32_t> source_units;
  for (const auto unit : checked.source_units) {
    source_units.insert(unit.value());
  }
  // The diagnostics keep the order of the source units, then of the
  // declarations.
  std::unordered_map<std::uint32_t,
      std::vector<const semantic::vhdl::Declaration*>>
      declarations_by_unit;
  for (const auto& declaration : checked.vhdl_hir.declarations()) {
    if (!declaration.subtype || !noted.contains(declaration.id.value())) {
      continue;
    }
    const auto* owner_scope = find_scope(declaration.scope);
    if (owner_scope != nullptr
        && source_units.contains(owner_scope->unit.value())) {
      declarations_by_unit[owner_scope->unit.value()].push_back(
          &declaration);
    }
  }

  bool valid = true;
  for (const auto unit_id : checked.source_units) {
    const auto declarations = declarations_by_unit.find(unit_id.value());
    if (declarations == declarations_by_unit.end()) {
      continue;
    }
    const auto unit = checked.find_unit(unit_id);
    if (!unit || unit->vhdl == nullptr) {
      continue;
    }
    for (const auto* declaration : declarations->second) {
      const auto& subtype = *declaration->subtype;
      const std::string_view spelling { subtype.type_mark.spelling };
      if (!simple_vhdl_type_mark(spelling) || !subtype.written_type_mark
          || !subtype.written_type_mark->analyzed
          || !subtype.written_type_mark->selected) {
        continue;
      }
      // The one declaration analysis selected (a type mark denotes one
      // non-overloadable declaration, 12.4): hidden only when it is a type
      // that is not directly visible, i.e. made visible by a use clause.
      const auto candidate = *subtype.written_type_mark->selected;
      const auto view = checked.find_declaration(candidate);
      if (!view || view->vhdl == nullptr
          || !vhdl_type_declaration_form(view->vhdl->form)
          || vhdl_declaration_directly_visible(
              checked, unit_id, declaration->scope, candidate)) {
        continue;
      }
      auto source_id = subtype.type_mark.source;
      if (!source_id.valid()) {
        source_id = declaration->source;
      }
      auto source = compiled_source_span(checked.semantics, source_id);
      diagnostics.error("FSIM-ELAB-VHTYPE-006",
          "VHDL type mark '" + std::string { spelling }
              + "' is hidden by a directly visible library name",
          std::move(source));
      valid = false;
    }
  }
  return valid;
}

}  // namespace

static std::optional<CompilationWorkspace> check_project_pass(
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    const bool complete_vhdl_environment = false,
    const bool allow_external_vhdl_architecture_primary = false,
    semantic::CompiledDesign* imported = nullptr,
    const std::span<const CompiledUnitAvailability> available_units = { },
    // Building a standard library artifact (IEEE 1076-2019 16): the sources
    // are the standard libraries' own packages of this edition, so they are
    // neither injected nor checked against redeclaration, and the native
    // intrinsics are stamped as soon as the HIR exists.
    const std::optional<frontend::VhdlStandard> bootstrap_standard
        = std::nullopt,
    // The precompiled UVM library the SystemVerilog sources map (see
    // check_project_for_object); null: none is mapped (the library's own
    // build, or no source set selects a UVM release).
    UvmLibraryRequest* uvm_library = nullptr) {
  // FSIM_PROFILE_PHASES: one interval per stage of the check (R9 step 0).
  std::optional<application_detail::ScopedPhaseProfile> stage;
  const auto uvm_release = selected_uvm_release(config, diagnostics);
  if (!uvm_release) {
    return std::nullopt;
  }
  std::vector<ParseGroup> groups;
  std::map<std::string, std::size_t> combined_groups;
  std::size_t systemc_source_count = 0;
  std::size_t hdl_source_count = 0;
  // The sources of the source sets compiled with a governed UVM release,
  // whose package `uvm_pkg` is the library the native services serve.
  std::set<std::size_t> governed_uvm_sources;
  for (const auto& source_set : config.source_sets) {
    const auto parsed_vhdl_compatibility =
        project::parse_vhdl_compatibility(source_set.vhdl_compatibility);
    if (!parsed_vhdl_compatibility
        || *parsed_vhdl_compatibility != source_set.vhdl_compatibility) {
      diagnostics.error(
          "FSIM-FE-VHDL-COMPAT-001",
          "unsupported VHDL compatibility profile '"
              + source_set.vhdl_compatibility + "'",
          { });
    }
    if (!source_set.vhdl_compatibility.empty()
        && source_set.language != project::Language::vhdl) {
      diagnostics.error(
          "FSIM-FE-VHDL-COMPAT-001",
          "VHDL compatibility profiles are valid only for VHDL source sets",
          { });
    }
    if (source_set.language == project::Language::vhdl
        && source_set.compilation_unit != "file") {
      diagnostics.warning(
          "FSIM-FE-CU-0001",
          "VHDL files are independent analysis units; compilation_unit "
          "grouping applies to Verilog/SystemVerilog");
    }
    // A VHDL definition sets a conditional analysis identifier (IEEE
    // 1076-2019 24.2).
    if (source_set.language == project::Language::vhdl
        && !source_set.include_directories.empty()) {
      diagnostics.error(
          "FSIM-FE-PP-0001",
          "include directories are only valid for Verilog/SystemVerilog and "
          "SystemC source sets");
    }
    if (source_set.language == project::Language::systemc) {
      systemc_source_count += source_set.files.size();
      continue;
    }
    const auto language = frontend_language(source_set.language);
    const auto standard_revision = frontend_standard_revision(
        source_set.language, source_set.standard);
    const auto compatibility_profile =
        source_set.language == project::Language::vhdl
        ? vhdl_compatibility_profile(source_set.vhdl_compatibility)
        : project::compatibility_profile(source_set.compatibility_switches);
    auto vhdl_standard = frontend::VhdlStandard::Vhdl2008;
    if (source_set.language == project::Language::vhdl) {
        if (const auto selected = project::parse_vhdl_standard(source_set.standard)) {
            vhdl_standard = frontend_vhdl_standard(*selected);
        }
    }
    // The mapped UVM library's sources are the include root of its macros
    // (`uvm_macros.svh`), searched after the source set's own directories.
    auto include_directories = source_set.include_directories;
    if (uvm_library != nullptr && !uvm_library->root.empty()
        && source_set.language == project::Language::system_verilog
        && source_set.uvm_release != project::SystemVerilogUvmRelease::none) {
      include_directories.push_back(
          uvm_library_include_directory(uvm_library->root));
    }
    const auto append_files = [&](ParseGroup& group) {
        group.include_directories.insert(
            group.include_directories.end(),
            include_directories.begin(),
            include_directories.end());
        group.defines.insert(
            group.defines.end(),
            source_set.defines.begin(),
            source_set.defines.end());
        group.default_timescale = source_set.default_timescale;
        for (const auto& file : source_set.files) {
            if (source_set.uvm_release
                != project::SystemVerilogUvmRelease::none)
                governed_uvm_sources.insert(hdl_source_count);
            group.inputs.push_back(
                { file, language, vhdl_standard, standard_revision,
                    source_set.standard,
                    source_set.library, hdl_source_count++ });
        }
    };
    if (source_set.compilation_unit == "file"
        || source_set.language == project::Language::vhdl) {
        for (const auto& file : source_set.files) {
            ParseGroup group;
            group.language = language;
            group.standard_revision = standard_revision;
            group.standard = source_set.standard;
            group.compatibility_profile = compatibility_profile;
            group.base_directory = config.base_directory;
            group.include_directories = include_directories;
            group.defines = source_set.defines;
            group.default_timescale = source_set.default_timescale;
            if (source_set.uvm_release
                != project::SystemVerilogUvmRelease::none)
                governed_uvm_sources.insert(hdl_source_count);
            group.inputs.push_back(
                { file, language, vhdl_standard, standard_revision,
                    source_set.standard, source_set.library, hdl_source_count++ });
            groups.push_back(std::move(group));
        }
    } else if (source_set.compilation_unit == "source-set") {
        ParseGroup group;
        group.language = language;
        group.standard_revision = standard_revision;
        group.standard = source_set.standard;
        group.compatibility_profile = compatibility_profile;
        group.base_directory = config.base_directory;
        append_files(group);
        groups.push_back(std::move(group));
    } else {
        const auto key = std::to_string(static_cast<unsigned>(language))
            + '\n' + source_set.standard + '\n' + compatibility_profile
            + '\n' + source_set.default_timescale;
        auto found = combined_groups.find(key);
        if (found == combined_groups.end()) {
            const auto index = groups.size();
            ParseGroup group;
            group.language = language;
            group.standard_revision = standard_revision;
            group.standard = source_set.standard;
            group.compatibility_profile = compatibility_profile;
            group.base_directory = config.base_directory;
            groups.push_back(std::move(group));
            found = combined_groups.emplace(key, index).first;
        }
        append_files(groups[found->second]);
    }
  }
  if (hdl_source_count == 0 && systemc_source_count == 0
      && config.library_mappings.empty()
      && !diagnostics.has_error()) {
    diagnostics.error("FSIM-FE-0001", "the project contains no HDL source files");
  }
  for (const auto& entry : systemc_requests(config)) {
    (void)systemc_bridge().plan_plugin_compile(entry.request, diagnostics);
  }
  if (diagnostics.has_error()) {
    return std::nullopt;
  }
  if (bootstrap_standard) {
    for (auto& group : groups) {
      group.vhdl_psl_comments = false;
    }
  }

  // The files of compiled sequences and properties the groups parse again.
  struct CompiledAssertionSources {
    std::mutex mutex;
    std::vector<semantic::SourceFile> files;
  };
  const auto compiled_assertion_sources
      = std::make_shared<CompiledAssertionSources>();
  if (imported) {
    for (auto& group : groups) {
      if (group.language != frontend::Language::SystemVerilog2017
          || group.inputs.empty()) {
        continue;
      }
      group.package_member_lookup =
          [imported, library = group.inputs.front().library](
              const std::string_view package, const std::string_view member) {
            return compiled_package_member(*imported, library, package, member);
          };
      group.package_assertion_lookup =
          [imported, library = group.inputs.front().library,
              compiled_assertion_sources](const std::string_view package) {
            std::vector<semantic::SourceFile> files;
            auto result = compiled_package_assertions(
                *imported, library, package, files);
            const std::scoped_lock lock { compiled_assertion_sources->mutex };
            for (auto& file : files) {
              if (std::ranges::none_of(compiled_assertion_sources->files,
                      [&](const semantic::SourceFile& known) {
                        return known.physical_name == file.physical_name;
                      })) {
                compiled_assertion_sources->files.push_back(std::move(file));
              }
            }
            return result;
          };
    }
  }

  stage.reset();
  stage.emplace("check_parse");
  std::vector<std::optional<ParsedSnapshot>> parsed_inputs(
      groups.size());
  std::vector<std::exception_ptr> parse_failures(groups.size());
  // A SystemVerilog group sees the packages of the groups before it as it
  // would see them compiled (IEEE 1800-2023 26.3), whatever standard,
  // profile or compilation-unit split separates them; those groups parse in
  // order, before the others parse in parallel.
  std::vector<bool> chained(groups.size());
  {
    std::vector<std::size_t> ordered;
    for (std::size_t index = 0; index < groups.size(); ++index) {
      if (groups[index].language == frontend::Language::SystemVerilog2017
          && !groups[index].inputs.empty()) {
        ordered.push_back(index);
      }
    }
    if (ordered.size() > 1U) {
      const auto earlier
          = std::make_shared<frontend::SystemVerilogPackageMembers>();
      for (const auto index : ordered) {
        chained[index] = true;
        auto& group = groups[index];
        group.package_member_lookup = [earlier,
            fallback = std::move(group.package_member_lookup)](
            const std::string_view package, const std::string_view member) {
          return earlier->find(package, member, fallback);
        };
        group.package_assertion_lookup = [earlier,
            fallback = std::move(group.package_assertion_lookup)](
            const std::string_view package) {
          return earlier->assertions(package, fallback);
        };
        try {
          parsed_inputs[index] = parse_group_snapshot(group);
          for (const auto& unit : parsed_inputs[index]->result.design.units) {
            if (unit.kind == frontend::UnitKind::SystemVerilogPackage) {
              earlier->add(unit);
            }
          }
        } catch (...) {
          parse_failures[index] = std::current_exception();
        }
      }
    }
  }
  std::atomic_size_t next_input{0};
  auto job_count = config.build.jobs == 0
      ? static_cast<std::size_t>(std::thread::hardware_concurrency())
      : static_cast<std::size_t>(config.build.jobs);
  job_count = std::max<std::size_t>(1, job_count);
  job_count = std::min(job_count, groups.size());
  // One parse job per parse_bytes_per_job of source: a thread parses about
  // 40 MB/s, and each keeps its own heap, so a smaller input (a UVVM
  // library: 0.2-1.5 MB) parses as fast on one thread with 20-30 MB less
  // peak RSS (measured 12-16).
  {
    constexpr std::uintmax_t parse_bytes_per_job = std::uintmax_t { 2 } << 20U;
    std::uintmax_t source_bytes = 0;
    for (const auto& group : groups) {
      for (const auto& input : group.inputs) {
        std::error_code size_error;
        const auto size = support::native_fs::file_size(input.path, size_error);
        source_bytes += size_error ? parse_bytes_per_job : size;
      }
    }
    const auto by_size = static_cast<std::size_t>(std::max<std::uintmax_t>(1,
        source_bytes / parse_bytes_per_job));
    job_count = std::min(job_count, by_size);
  }
  std::vector<std::future<void>> workers;
  workers.reserve(job_count);
  for (std::size_t worker = 0; worker < job_count; ++worker) {
    workers.push_back(std::async(std::launch::async, [&] {
      while (true) {
        const auto index =
            next_input.fetch_add(1, std::memory_order_relaxed);
        if (index >= groups.size()) {
          return;
        }
        if (chained[index]) {
          continue;
        }
        try {
          parsed_inputs[index] =
              parse_group_snapshot(groups[index]);
        } catch (...) {
          parse_failures[index] = std::current_exception();
        }
      }
    }));
  }
  for (auto& worker : workers) {
    worker.get();
  }

  stage.reset();
  stage.emplace("check_units");
  // The mapped UVM library (owner D2-Q9): a source's unit of one of its
  // packages duplicates it (FSIM-UVM-LIBRARY-001); a source naming one of
  // its packages (`uvm_pkg::`, IEEE 1800-2017 26.3) while the environment
  // lacks the library ends this pass, for the caller to load it.
  if (uvm_library != nullptr) {
    std::set<std::string> named;
    for (const auto& input : parsed_inputs) {
      if (!input) {
        continue;
      }
      const auto& design = input->result.design;
      for (const auto& unit : design.units) {
        if (unit.kind == frontend::UnitKind::SystemVerilogPackage
            && std::ranges::binary_search(
                uvm_library_packages(*uvm_library), unit.name)) {
          diagnostics.error("FSIM-UVM-LIBRARY-001",
              "package '" + unit.name + "' is declared by fsim's precompiled "
                  "UVM " + std::string { project::to_string(uvm_library->release) }
                  + " library (library uvm), which a source set compiled with "
                    "a UVM release maps; a source compiles its own only with "
                    "UVM release none",
              span(unit.span));
        }
      }
      named.insert(design.systemverilog_scope_prefixes.begin(),
          design.systemverilog_scope_prefixes.end());
    }
    if (diagnostics.has_error()) {
      return std::nullopt;
    }
    const bool names_library = !named.empty()
        && std::ranges::any_of(uvm_library_packages(*uvm_library),
            [&](const std::string& package) { return named.contains(package); });
    if (names_library && !uvm_library->loaded) {
      if (uvm_library->root.empty()) {
        for (const auto& diagnostic : uvm_library->unavailable) {
          diagnostics.report(diagnostic);
        }
        return std::nullopt;
      }
      uvm_library->needed = true;
      return std::nullopt;
    }
  }
  // The release governs the design when it uses the release's library (the
  // environment holds it) or, with no library mapped, declares its own
  // governed uvm_pkg (the library's build); otherwise none does.
  // A loaded library governs with its own release: a design of mapped
  // libraries alone has no source set naming it.
  const auto governed_release = uvm_library == nullptr ? *uvm_release
      : uvm_library->loaded ? uvm_library->release
                            : project::SystemVerilogUvmRelease::none;

  CompilationWorkspace checked;
  checked.source_count = hdl_source_count + systemc_source_count;
  if (const auto request = systemc_request(config)) {
    checked.systemc_sources.reserve(request->sources.size());
    for (const auto& requested_path : request->sources) {
      CheckedSource source;
      source.path = requested_path.is_absolute()
          ? requested_path
          : config.base_directory / requested_path;
      source.path = source.path.lexically_normal();
      auto input = support::native_fs::open_ifstream(source.path, std::ios::binary);
      if (!input) {
        diagnostics.error(
            "FSIM-FE-IO-001",
            "unable to open SystemC source file",
            {fsim::support::path_to_utf8(source.path), {}, {}});
        continue;
      }
      const std::string contents{
          std::istreambuf_iterator<char>(input),
          std::istreambuf_iterator<char>()};
      if (!input.good() && !input.eof()) {
        diagnostics.error(
            "FSIM-FE-IO-002",
            "failed while reading SystemC source file",
            {fsim::support::path_to_utf8(source.path), {}, {}});
        continue;
      }
      source.content_digest = support::Sha256::hex(
          support::Sha256::digest(contents));
      compiler::CacheKeyBuilder key;
      key.add(
          "compilation-unit-snapshot-schema",
          "fsim-systemc-compilation-unit-v2-relocatable");
      key.add(
          "input-path",
          stable_cache_source_name(source.path, config.base_directory));
      key.add("input-content", source.content_digest);
      source.compilation_unit_digest = key.finish();
      checked.systemc_sources.push_back(std::move(source));
    }
  }
  if (diagnostics.has_error()) {
    return std::nullopt;
  }
  std::vector<std::pair<std::size_t, CheckedSource>> checked_sources;
  struct OrderedUnit {
    std::size_t source_order{};
    std::size_t unit_order{};
    frontend::DesignUnit unit;
  };
  struct OrderedUdp {
    std::size_t source_order{};
    std::size_t declaration_order{};
    frontend::VerilogUdpDeclaration declaration;
  };
  struct OrderedClass {
    std::size_t source_order{};
    std::size_t declaration_order{};
    frontend::SystemVerilogClassDeclaration declaration;
  };
  struct OrderedClassMethod {
    std::size_t source_order{};
    std::size_t declaration_order{};
    frontend::SystemVerilogClassMethod method;
  };
  std::vector<OrderedUnit> ordered_units;
  std::vector<OrderedUdp> ordered_udps;
  std::vector<OrderedClass> ordered_classes;
  std::vector<OrderedClassMethod> ordered_class_methods;
  std::vector<std::filesystem::path> root_source_paths(hdl_source_count);
  for (const auto& group : groups) {
    for (const auto& input : group.inputs)
      root_source_paths[input.source_order] = input.path;
  }
  std::vector<ParsedSourceUnitOwner> source_owners;
  const auto record_source_owner = [&](const frontend::SourceSpan& source,
                                       const std::size_t order) {
    if (order >= root_source_paths.size())
      return;
    source_owners.push_back({ source.physical_source_name.empty()
            ? source.source_name.str() : source.physical_source_name.str(),
        source.begin.offset, root_source_paths[order] });
  };
  const auto record_class_source_owners = [&](const auto& self,
                                             const frontend::SystemVerilogClassDeclaration& declaration,
                                             const std::size_t order) -> void {
    record_source_owner(declaration.span, order);
    for (const auto& nested : declaration.nested_classes)
      self(self, nested, order);
  };
  for (std::size_t input_index = 0;
       input_index < parsed_inputs.size(); ++input_index) {
    if (parse_failures[input_index]) {
      const auto path =
          groups[input_index].inputs.empty()
              ? std::filesystem::path{}
              : groups[input_index].inputs.front().path;
      try {
        std::rethrow_exception(parse_failures[input_index]);
      } catch (const std::exception& error) {
        diagnostics.error(
            "FSIM-FE-0003",
            "source analysis failed: " + std::string{error.what()},
            {fsim::support::path_to_utf8(path), {}, {}});
      } catch (...) {
        diagnostics.error(
            "FSIM-FE-0003",
            "source analysis failed with an unknown exception",
            {fsim::support::path_to_utf8(path), {}, {}});
      }
      continue;
    }
    if (!parsed_inputs[input_index]) {
      const auto path =
          groups[input_index].inputs.empty()
              ? std::filesystem::path{}
              : groups[input_index].inputs.front().path;
      diagnostics.error(
          "FSIM-FE-0003",
          "source analysis produced no result",
          {fsim::support::path_to_utf8(path), {}, {}});
      continue;
    }
    auto snapshot = std::move(*parsed_inputs[input_index]);
    // BD2 E1 R2b: the group's input paths indexed once (superset index,
    // same_source_path applied to the candidates in input order).
    SourcePathIndex input_paths;
    for (const auto& input : groups[input_index].inputs) {
      input_paths.add(input.path);
    }
    for (auto& source : snapshot.sources) {
      const auto found = input_paths.find(source.path);
      if (found != SourcePathIndex::npos
          && !source.content_digest.empty()) {
        checked_sources.emplace_back(
            groups[input_index].inputs[found].source_order, std::move(source));
      }
    }
    auto result = std::move(snapshot.result);
    checked.parsed.vhdl_profile_compatible =
        checked.parsed.vhdl_profile_compatible
        && result.design.vhdl_profile_compatible;
    checked.parsed.vhdl_token_count += result.design.vhdl_token_count;
    checked.parsed.systemverilog_token_count
        += result.design.systemverilog_token_count;
    for (const auto& frontend_diagnostic : result.diagnostics) {
      import_diagnostic(diagnostics, frontend_diagnostic);
    }
    for (auto& declaration :
        result.design.systemverilog_dpi_declarations) {
      checked.parsed.systemverilog_dpi_declarations.push_back(
          std::move(declaration));
    }
    for (auto& instance :
        result.design.systemverilog_covergroup_instances) {
      checked.parsed.systemverilog_covergroup_instances.push_back(
          std::move(instance));
    }
    for (auto& syntax :
        result.design.systemverilog_covergroup_instance_syntax) {
      checked.parsed.systemverilog_covergroup_instance_syntax.push_back(
          std::move(syntax));
    }
    for (std::size_t unit_index = 0;
         unit_index < result.design.units.size(); ++unit_index) {
      ordered_units.push_back({
          unit_index < snapshot.unit_source_orders.size()
              ? snapshot.unit_source_orders[unit_index]
              : std::size_t{},
          unit_index,
          std::move(result.design.units[unit_index])});
    }
    for (std::size_t udp_index = 0;
         udp_index < result.design.udp_declarations.size(); ++udp_index) {
      ordered_udps.push_back({
          udp_index < snapshot.udp_source_orders.size()
              ? snapshot.udp_source_orders[udp_index]
              : std::size_t{},
          udp_index,
          std::move(result.design.udp_declarations[udp_index])});
    }
    for (std::size_t class_index = 0;
         class_index < result.design.systemverilog_classes.size();
         ++class_index) {
      ordered_classes.push_back({
          class_index < snapshot.class_source_orders.size()
              ? snapshot.class_source_orders[class_index]
              : std::size_t{},
          class_index,
          std::move(result.design.systemverilog_classes[class_index])});
    }
    for (std::size_t method_index = 0;
         method_index
             < result.design.systemverilog_class_method_definitions.size();
         ++method_index) {
      ordered_class_methods.push_back({
          method_index < snapshot.class_method_source_orders.size()
              ? snapshot.class_method_source_orders[method_index]
              : std::size_t{},
          method_index,
          std::move(
              result.design.systemverilog_class_method_definitions[
                  method_index])});
    }
  }
  std::sort(
      checked_sources.begin(),
      checked_sources.end(),
      [](const auto& left, const auto& right) {
        return left.first < right.first;
      });
  checked.hdl_sources.reserve(checked_sources.size());
  for (auto& [order, source] : checked_sources) {
    (void)order;
    checked.hdl_sources.push_back(std::move(source));
  }
  struct StandardUse {
      std::filesystem::path path;
      frontend::StandardRevision standard_revision;
      bool root { };
  };
  std::vector<StandardUse> standard_uses;
  SourcePathIndex standard_use_paths;
  const auto register_standard_use = [&](const std::filesystem::path& path,
                                         const frontend::StandardRevision standard,
                                         const bool root) {
      // BD2 E1 R2b: indexed by path, kept current where standard_uses grows.
      const auto position = standard_use_paths.find(path);
      if (position == SourcePathIndex::npos) {
          standard_uses.push_back({ path, standard, root });
          standard_use_paths.add(path);
          return;
      }
      const auto found = standard_uses.begin()
          + static_cast<std::ptrdiff_t>(position);
      if (found->standard_revision == standard) {
          found->root = found->root || root;
          return;
      }
      diagnostics.error(
          "FSIM-FE-STANDARD-001",
          std::string { found->root || root ? "source" : "include dependency" }
              + " '" + support::path_to_utf8(path)
              + "' was already consumed as "
              + std::string { frontend::to_string(found->standard_revision) }
              + " and cannot be consumed as "
              + std::string { frontend::to_string(standard) },
          { support::path_to_utf8(path), { }, { } });
  };
  for (const auto& source : checked.hdl_sources) {
      register_standard_use(
          source.path, source.standard_revision, true);
      for (const auto& dependency : source.dependencies) {
          register_standard_use(
              dependency.path, dependency.standard_revision, false);
      }
  }
  std::stable_sort(
      ordered_units.begin(),
      ordered_units.end(),
      [](const OrderedUnit& left, const OrderedUnit& right) {
          return std::tie(left.source_order, left.unit_order)
              < std::tie(right.source_order, right.unit_order);
      });
  std::stable_sort(
      ordered_udps.begin(),
      ordered_udps.end(),
      [](const OrderedUdp& left, const OrderedUdp& right) {
          return std::tie(left.source_order, left.declaration_order)
              < std::tie(right.source_order, right.declaration_order);
      });
  std::stable_sort(
      ordered_classes.begin(),
      ordered_classes.end(),
      [](const OrderedClass& left, const OrderedClass& right) {
          return std::tie(left.source_order, left.declaration_order)
              < std::tie(right.source_order, right.declaration_order);
      });
  std::stable_sort(
      ordered_class_methods.begin(),
      ordered_class_methods.end(),
      [](const OrderedClassMethod& left,
          const OrderedClassMethod& right) {
          return std::tie(left.source_order, left.declaration_order)
              < std::tie(right.source_order, right.declaration_order);
      });
  struct UnitProfile {
      frontend::StandardRevision standard;
      std::string compatibility_profile;
  };
  // Analyzing a VHDL library unit again replaces it (IEEE 1076-2008 13.5).
  // Within one source file, a later entity, package, configuration or
  // context of the same name replaces an earlier one, together with the
  // secondary units analyzed against the earlier one in between.
  {
    const auto vhdl_primary = [](const frontend::DesignUnit& unit) {
      return unit.language == frontend::Language::Vhdl2008
          && (unit.kind == frontend::UnitKind::VhdlEntity
              || unit.kind == frontend::UnitKind::VhdlConfiguration
              || unit.kind == frontend::UnitKind::VhdlContext
              || (unit.kind == frontend::UnitKind::VhdlPackage
                  && unit.primary_name.empty()));
    };
    std::vector<bool> replaced(ordered_units.size());
    // BD2 E1 R2: the next primary unit of the same source file and key after
    // each primary unit (one backward pass), the first `later` the former
    // forward search found.
    constexpr auto no_later = std::numeric_limits<std::size_t>::max();
    std::vector<std::size_t> next_primary(ordered_units.size(), no_later);
    {
      std::map<std::pair<std::size_t, std::string>, std::size_t> latest;
      for (auto index = ordered_units.size(); index-- > 0U;) {
        const auto& unit = ordered_units[index].unit;
        if (!vhdl_primary(unit)) {
          continue;
        }
        const auto slot = latest.try_emplace(
            std::pair { ordered_units[index].source_order, unit_key(unit) },
            index);
        if (!slot.second) {
          next_primary[index] = slot.first->second;
          slot.first->second = index;
        }
      }
    }
    for (std::size_t earlier = 0; earlier < ordered_units.size(); ++earlier) {
      const auto& unit = ordered_units[earlier].unit;
      if (!vhdl_primary(unit)) {
        continue;
      }
      if (const auto later = next_primary[earlier]; later != no_later) {
        replaced[earlier] = true;
        for (auto between = earlier + 1U; between < later; ++between) {
          const auto& secondary = ordered_units[between].unit;
          if (secondary.language == frontend::Language::Vhdl2008
              && secondary.kind == frontend::UnitKind::VhdlArchitecture
              && secondary.primary_name == unit.name) {
            replaced[between] = true;
          }
        }
      }
    }
    std::size_t index = 0;
    std::erase_if(ordered_units, [&](const OrderedUnit&) {
      return replaced[index++];
    });
  }
  std::map<std::string, UnitProfile> known_units;
  checked.parsed.units.reserve(ordered_units.size());
  for (auto& ordered : ordered_units) {
      const auto key = unit_key(ordered.unit);
      const auto [known, inserted] = known_units.emplace(
          key,
          UnitProfile { ordered.unit.standard_revision,
              ordered.unit.language == frontend::Language::Vhdl2008
                  ? ordered.unit.vhdl_compatibility_profile
                  : ordered.unit.verilog_compatibility_profile });
      if (!inserted) {
          const auto& compatibility_profile =
              ordered.unit.language == frontend::Language::Vhdl2008
              ? ordered.unit.vhdl_compatibility_profile
              : ordered.unit.verilog_compatibility_profile;
          if (known->second.standard != ordered.unit.standard_revision
              && ordered.unit.language == frontend::Language::Vhdl2008) {
              diagnostics.error(
                  "FSIM-FE-VHORDER-011",
                  "VHDL design unit '" + key + "' was already analyzed as "
                      + std::string { frontend::revision_string(
                          known->second.standard) }
                      + " and cannot be reanalyzed as "
                      + std::string { frontend::revision_string(
                          ordered.unit.standard_revision) },
                  span(ordered.unit.span));
          } else if (known->second.standard
                         != ordered.unit.standard_revision
                     || known->second.compatibility_profile
                         != compatibility_profile) {
              diagnostics.error(
                  "FSIM-FE-STANDARD-002",
                  "design unit '" + key + "' was already analyzed as "
                      + std::string { frontend::to_string(
                          known->second.standard) }
                      + " with compatibility profile '"
                      + known->second.compatibility_profile
                      + "' and cannot be reanalyzed as "
                      + std::string { frontend::to_string(
                          ordered.unit.standard_revision) }
                      + " with compatibility profile '"
                      + compatibility_profile + "'",
                  span(ordered.unit.span));
          }
          report_vhdl_duplicate_design_unit(ordered.unit, diagnostics);
          diagnostics.error(
              "FSIM-FE-0002",
              "duplicate design unit '" + key + "'",
              span(ordered.unit.span));
      } else {
          record_source_owner(ordered.unit.span, ordered.source_order);
          // The governed library package: its declarations get their roles
          // once, by their declared names (support::UvmRole).
          if (ordered.unit.kind == frontend::UnitKind::SystemVerilogPackage
              && ordered.unit.name == "uvm_pkg"
              && governed_uvm_sources.contains(ordered.source_order))
              frontend::record_uvm_library_roles(ordered.unit);
          for (const auto& declaration : ordered.unit.systemverilog_classes) {
            record_class_source_owners(record_class_source_owners, declaration,
                ordered.source_order);
          }
          checked.parsed.units.push_back(std::move(ordered.unit));
      }
  }
  std::set<std::string> known_udps;
  checked.parsed.udp_declarations.reserve(ordered_udps.size());
  for (auto& ordered : ordered_udps) {
      const auto library = ordered.declaration.library.empty()
          ? std::string { "work" }
          : ordered.declaration.library;
      const auto key = "verilog:" + library + ":udp:"
          + ordered.declaration.name;
      if (!known_udps.insert(key).second) {
          diagnostics.error(
              "FSIM-FE-0002",
              "duplicate design unit '" + key + "'",
              span(ordered.declaration.span));
      } else {
          record_source_owner(ordered.declaration.span, ordered.source_order);
          checked.parsed.udp_declarations.push_back(
              std::move(ordered.declaration));
      }
  }
  checked.parsed.systemverilog_classes.reserve(ordered_classes.size());
  for (auto& ordered : ordered_classes) {
      record_class_source_owners(record_class_source_owners,
          ordered.declaration, ordered.source_order);
      checked.parsed.systemverilog_classes.push_back(
          std::move(ordered.declaration));
  }
  checked.parsed.systemverilog_class_method_definitions.reserve(
      ordered_class_methods.size());
  for (auto& ordered : ordered_class_methods) {
      checked.parsed.systemverilog_class_method_definitions.push_back(
          std::move(ordered.method));
  }
  if (!load_required_mapped_libraries(config, checked, diagnostics)) {
      return std::nullopt;
  }
  std::map<std::string, UnitProfile> package_standards;
  for (const auto& unit : checked.parsed.units) {
      if (unit.kind == frontend::UnitKind::SystemVerilogPackage) {
          package_standards.insert_or_assign(
              unit.name,
              UnitProfile { unit.standard_revision,
                  unit.verilog_compatibility_profile });
      }
  }
  for (const auto& unit : checked.parsed.units) {
      for (const auto& import : unit.systemverilog_imports) {
          const auto package = package_standards.find(import.package);
          if (package != package_standards.end()
              && package->second.compatibility_profile
                  != unit.verilog_compatibility_profile) {
              diagnostics.error(
                  "FSIM-FE-STANDARD-003",
                  "SystemVerilog package '" + import.package
                      + "' was analyzed with compatibility profile '"
                      + package->second.compatibility_profile + "'"
                      + " but consuming unit '" + unit.name + "' uses "
                      + "compatibility profile '"
                      + unit.verilog_compatibility_profile + "'",
                  span(import.span));
          }
      }
  }
  if (checked.parsed.units.empty()
      && checked.parsed.udp_declarations.empty()
      && checked.parsed.systemverilog_classes.empty()
      && checked.systemc_sources.empty()
      && checked.mapped_libraries.empty() && imported == nullptr
      && !diagnostics.has_error()) {
      diagnostics.error(
          "FSIM-FE-0001",
          "the project contains no local or selected mapped design units");
      return std::nullopt;
  }
  for (auto& unit : checked.parsed.units) {
      if (unit.language == frontend::Language::Vhdl2008
          && unit.vhdl_compatibility_profile.empty()) {
          unit.vhdl_compatibility_profile = vhdl_compatibility_profile();
      }
  }
  stage.reset();
  stage.emplace("check_validate_syntax");
  (void)validate_vhdl_profile_compatibility(
      checked.parsed, diagnostics);
  if (bootstrap_standard) {
    stamp_vhdl_predefined_context(checked.parsed);
    const auto revision
        = standard_library_package_revision(*bootstrap_standard);
    for (auto& unit : checked.parsed.units) {
      if (unit.language != frontend::Language::Vhdl2008) {
        continue;
      }
      unit.standard_package_form = support::VhdlStandardPackageForm::artifact;
      unit.standard_package_revision = revision;
    }
  } else {
    const StandardLibraryClosure closure { precompiled_standard_library_packages };
    inject_vhdl_standard_libraries(checked, diagnostics,
        load_precompiled_standard_libraries, complete_vhdl_environment,
        imported, &closure);
  }
  for (const auto& mapped : checked.mapped_libraries) {
    if (!validate_vhdl_package_dependencies(
            mapped.vhdl_package_dependencies,
            ".fsimlib '" + mapped.library + "'", diagnostics)) {
      return std::nullopt;
    }
  }
  // The order check's environment: the caller's units and those of the
  // mapped libraries loaded for this compile.
  std::vector<CompiledUnitAvailability> order_environment;
  if (!checked.mapped_unit_availability.empty()) {
    order_environment.reserve(
        available_units.size() + checked.mapped_unit_availability.size());
    order_environment.insert(order_environment.end(),
        available_units.begin(), available_units.end());
    order_environment.insert(order_environment.end(),
        checked.mapped_unit_availability.begin(),
        checked.mapped_unit_availability.end());
  }
  validate_vhdl_analysis_order(
      checked.parsed.units, diagnostics,
      // An architecture is analyzed with its entity in the compile or its
      // environment (IEEE 1076-2019 13.5; owner 11-23): never left for the
      // link to analyze.
      false,
      imported,
      order_environment.empty()
          ? available_units
          : std::span<const CompiledUnitAvailability> { order_environment });
  // A STD.ENV declaration used in the wrong category or with no matching
  // association profile is an overload resolution error of the analysis
  // (IEEE 1076-2019 12.5, FSIM-VHDL-TYPE-001): its subprograms are real
  // declarations of the precompiled package (16.5).
  // The mode view name of a view-based interface (IEEE 1076-2019 6.5.2) is
  // resolved by name analysis, which reports one that is not visible or
  // denotes no mode view (FSIM-VHDL-SEM-109; analyze_vhdl_names below).
  validate_vhdl_port_association_modes(checked.parsed.units, diagnostics);
  // A standard library artifact's packages have no bodies: fsim implements
  // them (IEEE 1076-2019 16; the package bodies of STD and IEEE are the
  // tool's), so their deferred constants complete natively.
  validate_vhdl_package_declarations(checked.parsed.units, diagnostics,
      allow_external_vhdl_architecture_primary || bootstrap_standard.has_value());
  // Sources compiled without a library bind their names as they do against
  // an empty one, so every flow gives a declaration the same type: a
  // typedef of a class names that class wherever it is used, and
  // `this_type q[$]` is a queue of class handles (IEEE 1800-2023 6.18,
  // 7.10, 8.25).
  const semantic::CompiledDesign no_compiled_environment;
  const auto& environment
      = imported != nullptr ? *imported : no_compiled_environment;
  if (!prepare_compiled_systemverilog_environment(checked.parsed,
          environment, diagnostics)) {
    return std::nullopt;
  }
  std::vector<frontend::Diagnostic> class_diagnostics;
  (void)frontend::resolve_systemverilog_classes(
      checked.parsed, class_diagnostics);
  for (const auto& diagnostic : class_diagnostics) {
    import_diagnostic(diagnostics, diagnostic);
  }
  class_diagnostics.clear();
  (void)frontend::resolve_systemverilog_covergroups(
      checked.parsed, class_diagnostics);
  for (const auto& diagnostic : class_diagnostics) {
    import_diagnostic(diagnostics, diagnostic);
  }
  std::vector<frontend::Diagnostic> inheritance_diagnostics;
  (void)frontend::validate_systemverilog_class_inheritance(
      checked.parsed, inheritance_diagnostics);
  for (const auto& diagnostic : inheritance_diagnostics) {
    import_diagnostic(diagnostics, diagnostic);
  }
  // A mapped library's API surface was validated when it was built.
  if (uvm_library == nullptr
      && !validate_uvm_api_release(*uvm_release, checked.parsed, diagnostics)) {
    return std::nullopt;
  }
  if (diagnostics.has_error()) {
    return std::nullopt;
  }
  stage.reset();
  stage.emplace("check_build_hir");
  checked.semantics = build_semantic_model(
      checked.parsed,
      checked.hdl_sources,
      checked.systemc_sources,
      checked.standard_sources,
      compiled_assertion_sources->files);
  // The parse workers' freed scratch is returned before the HIR is built
  // beside the syntax trees, the compile's peak (C4: 29-34 MB of the
  // uvvm_util compile's RSS here was freed memory).
  support::release_freed_heap();
  checked.vhdl_hir = build_vhdl_hir_releasing_syntax(
      checked.parsed, checked.semantics);
  // The new VHDL units stay unfolded through the links below until their
  // names are resolved by visibility (analyze_vhdl_names).
  std::optional<semantic::VhdlFoldingDeferral> vhdl_folding_deferral;
  vhdl_folding_deferral.emplace();
  if (bootstrap_standard) {
    // Before link and resolution: the packages' own formals resolve against
    // the hidden natives exactly as user code will see them.
    semantic::stamp_vhdl_native_intrinsics(checked, *bootstrap_standard);
  }
  // A design-unit instance of a covered generic package (IEEE 1076-2019
  // 4.9) needs no stamp pass: semantic analysis copies the template's
  // declarations with their native stamps (stamp_vhdl_native_intrinsics).
  checked.systemverilog_hir = build_systemverilog_hir(
      checked.parsed,
      checked.semantics);
  // The HIR builders above read the syntax trees last (no semantic record
  // points into them): released here, so the link and analysis below reuse
  // their memory (C4: the uvvm_util compile parses 1.5 MB of source into
  // ~230 MB of trees, held to the end before). Each VHDL unit's tree went
  // already, as its HIR was completed (analysis plan C1).
  std::vector<frontend::DesignUnit> { }.swap(checked.parsed.units);
  std::vector<frontend::VerilogUdpDeclaration> { }.swap(
      checked.parsed.udp_declarations);
  std::vector<frontend::SystemVerilogClassDeclaration> { }.swap(
      checked.parsed.systemverilog_classes);
  std::vector<frontend::SystemVerilogClassMethod> { }.swap(
      checked.parsed.systemverilog_class_method_definitions);
  std::vector<frontend::SystemVerilogCovergroupInstanceSyntax> { }.swap(
      checked.parsed.systemverilog_covergroup_instance_syntax);
  // The parser threads' pages stay resident to the compile's peak unless
  // given back now (the allocator's purge delay outlasts a compile; C4:
  // ~150 MB of the uvvm_util compile's 560 MB).
  support::release_freed_heap();
  if (diagnostics.has_error()) {
    return std::nullopt;
  }
  stage.reset();
  stage.emplace("check_link");
  const auto source_identities = compiled_source_unit_identities(
      checked, config, source_owners);
  semantic::refresh_compiled_design_metadata(checked);
  std::vector<CompiledReferenceIdentity> source_references;
  remember_compiled_references(checked, source_references);
  if (!link_mapped_compiled_designs(checked, diagnostics)) {
    return std::nullopt;
  }
  remember_compiled_references(checked, source_references);
  if (imported && !install_compiled_environment(
          checked, *imported, diagnostics)) {
    return std::nullopt;
  }
  // The links above freed their inputs: return that memory before name
  // analysis grows the design (C4: the uvvm_util compile's RSS otherwise
  // keeps every freed page to the end, 458 MB against 265 MB live).
  support::release_freed_heap();
  remember_compiled_references(checked, source_references);
  if (!identify_compiled_source_units(checked, source_identities, diagnostics)
      || !link_vhdl_package_completions(checked, diagnostics,
          allow_external_vhdl_architecture_primary)
      || !resolve_compiled_systemverilog_environment(checked, diagnostics)) {
    return std::nullopt;
  }
  if (diagnostics.has_error()) {
    return std::nullopt;
  }
  if (!checked.semantics.valid()) {
    diagnostics.error(
        "FSIM-SEM-0001",
        "source analysis produced an invalid owning semantic projection");
    return std::nullopt;
  }
  semantic::refresh_compiled_design_metadata(checked);
  remember_compiled_references(checked, source_references);
  // Every name of the analyzed VHDL units is resolved by visibility once,
  // here (IEEE 1076-2019 12.3, 12.4, 8.3; gate BD build D3).
  // VHDL primary units of the environment's libraries compiled in another
  // edition: known by metadata only, still denoted by expanded names (13.1).
  std::vector<semantic::VhdlAvailablePrimary> available_primaries;
  for (const auto& available : available_units) {
    const auto& unit = available.unit;
    const bool primary = unit.kind == "entity" || unit.kind == "configuration"
        || unit.kind == "context"
        || (unit.kind == "package" && unit.primary_name.empty());
    if (unit.language != "vhdl" || !primary
        || unit.name_form == library::VhdlIdentifierForm::unknown) {
      continue;
    }
    available_primaries.push_back({
        support::vhdl_symbol(available.library.empty()
                ? std::string { "work" }
                : support::canonical_vhdl_spelling(available.library)),
        support::vhdl_symbol(support::encode_vhdl_identifier(unit.name,
            unit.name_form == library::VhdlIdentifierForm::extended)),
    });
  }
  // The instances project bindings retarget (fsim::bind): each binding's
  // last instance label and its target unit, by symbols.
  std::vector<semantic::VhdlInstanceBinding> instance_bindings;
  instance_bindings.reserve(config.bindings.size());
  for (const auto& binding : config.bindings) {
    instance_bindings.push_back(semantic::vhdl_instance_binding(
        binding.instance,
        binding.target ? std::optional<std::string_view> { *binding.target }
                       : std::nullopt));
  }
  stage.reset();
  stage.emplace("check_names");
  std::vector<semantic::DeclarationId> library_named_type_marks;
  if (!semantic::analyze_vhdl_names(checked, checked.source_units,
          diagnostics, available_primaries, instance_bindings,
          &library_named_type_marks)) {
    return std::nullopt;
  }
  // The mode views and view-based interfaces (IEEE 1076-2019 6.5.2), on
  // the view names analysis stored (gate BD2 K3).
  compose_vhdl_mode_views(checked, checked.source_units);
  stage.reset();
  stage.emplace("check_validate_hir");
  (void)validate_vhdl_mode_view_hir(
      checked.vhdl_hir, diagnostics);
  if (diagnostics.has_error()) {
    return std::nullopt;
  }
  // A read through an access-typed formal of mode out before VHDL-2008
  // (IEEE 1076-1993 6.1): the prefix as name analysis resolved it.
  validate_vhdl_access_prefix_reads(checked, diagnostics);
  if (diagnostics.has_error()) {
    return std::nullopt;
  }
  // The conformance of the separately compiled package bodies (IEEE
  // 1076-2019 4.8, 4.10), on the names analysis and typing stored.
  if (!validate_vhdl_package_conformance(checked, diagnostics,
          allow_external_vhdl_architecture_primary, checked.source_units)) {
    return std::nullopt;
  }
  vhdl_folding_deferral.reset();
  std::optional<semantic::VhdlTypingAuthority> vhdl_typing_authority;
  vhdl_typing_authority.emplace();
  stage.reset();
  stage.emplace("check_normalize");
  // The VHDL units of an environment linked whole keep the annotations its
  // links computed (analysis plan A2b): no unit of it was defined again by
  // this compile, and a unit the link left unstamped (obsolete, 13.5: it
  // names a unit this compile analyzes again; vhdl::Unit::analyzed false)
  // is normalized again. SystemVerilog units are always normalized again:
  // the environment's SV names are bound again after the link
  // (resolve_compiled_systemverilog_environment). Verify mode normalizes a
  // copy whole and compares.
  std::vector<bool> final_units;
  if (!checked.environment_unit_keys.empty()) {
    const auto& units = checked.semantics.units();
    final_units.resize(units.size());
    for (const auto& unit : checked.vhdl_hir.units()) {
      if (unit.analyzed && unit.id.valid() && unit.id.value() < units.size()) {
        final_units[unit.id.value()] = checked.environment_unit_keys.contains(
            semantic::logical_unit_key(units[unit.id.value()]));
      }
    }
  }
  std::optional<semantic::CompiledDesign> whole_normalized;
  if (!final_units.empty() && semantic::lookup_verify_enabled()) {
    whole_normalized.emplace(static_cast<const semantic::CompiledDesign&>(checked));
    if (!semantic::normalize_compiled_design(*whole_normalized)) {
      whole_normalized.reset();
    }
  }
  if (!(final_units.empty()
              ? semantic::normalize_compiled_design(checked)
              : semantic::normalize_compiled_design(checked, final_units))) {
    diagnostics.error(
        "FSIM-SEM-0002",
        "source analysis produced invalid compiled-HIR dependencies");
    return std::nullopt;
  }
  if (!final_units.empty() && semantic::lookup_verify_enabled()) {
    // Both designs as an object holds them (source names relocated), so
    // the serializer accepts them; a design it refuses is a mismatch too.
    diagnostic::Engine oracle_diagnostics;
    const auto mappings = application_detail::compiled_cache_source_mappings(
        checked, config.base_directory, oracle_diagnostics);
    const auto bytes = [&](semantic::CompiledDesign design)
        -> std::optional<std::string> {
      if (!mappings
          || !application_detail::relocate_compiled_design_sources(
              design, *mappings, oracle_diagnostics)) {
        return std::nullopt;
      }
      return serialize_compiled_hir_bundle(design, oracle_diagnostics);
    };
    const auto whole = whole_normalized
        ? bytes(std::move(*whole_normalized)) : std::nullopt;
    const auto partial
        = bytes(static_cast<const semantic::CompiledDesign&>(checked));
    if (!whole || !partial || *whole != *partial) {
      semantic::lookup_mismatch(
          "check_normalize: environment units' annotations (A2b)");
    }
  }
  if (!validate_vhdl_type_mark_visibility(
          checked, library_named_type_marks, diagnostics)) {
    return std::nullopt;
  }
  semantic::stamp_vhdl_analysis(checked, checked.source_units);
  vhdl_typing_authority.reset();
  // The references of the analyzed and normalized units (IEEE 1076-2019
  // 13.5): an expanded name of a package instance's member is resolved only
  // by the analysis above, and one normalization folded keeps its
  // declaration (vhdl::Expression::folded_from).
  semantic::refresh_compiled_design_metadata(checked);
  install_compiled_class_specializations(checked, diagnostics);
  checked.systemverilog_uvm_provenance.release = governed_release;
  checked.systemverilog_uvm_provenance.source_identity =
      uvm_source_identity(governed_release, checked.hdl_sources,
          uvm_library != nullptr ? uvm_library->identity : std::string { });
  if (!application_detail::normalize_compiled_design_source_paths(
          checked, config.base_directory, diagnostics)) {
    return std::nullopt;
  }
  restore_compiled_references(checked, source_references);
  // Name analysis and normalization freed their working state.
  support::release_freed_heap();
  return checked;
}

// The UVM release the mapped libraries were compiled against (their
// format-9 metadata): none when they name none; libraries naming different
// releases cannot be combined (FSIM-UVM-VERSION-001).
static std::optional<project::SystemVerilogUvmRelease> mapped_uvm_release(
    const project::Config& config, diagnostic::Engine& diagnostics) {
  auto selected = project::SystemVerilogUvmRelease::none;
  for (const auto& mapping : config.library_mappings) {
    // The mapped-library loader reports a library it cannot read.
    diagnostic::Engine ignored;
    const auto metadata
        = library::load_metadata(mapping.path, mapping.library, ignored);
    if (!metadata) {
      continue;
    }
    const auto release
        = project::parse_systemverilog_uvm_release(metadata->uvm_release);
    if (!release) {
      diagnostics.error("FSIM-LIB-0008",
          "mapped library '" + mapping.library
              + "' metadata names unsupported UVM release '"
              + metadata->uvm_release + "'");
      return std::nullopt;
    }
    if (*release == project::SystemVerilogUvmRelease::none) {
      continue;
    }
    if (selected != project::SystemVerilogUvmRelease::none
        && selected != *release) {
      diagnostics.error("FSIM-UVM-VERSION-001",
          "mapped libraries compiled against UVM "
              + std::string { project::to_string(selected) } + " and "
              + std::string { project::to_string(*release) }
              + " are not transactionally compatible");
      return std::nullopt;
    }
    selected = *release;
  }
  return selected;
}

// A check with no compiled environment of its own: a source naming a
// package of the mapped UVM library loads the library as the environment
// and checks again (owner D2-Q9). A mapped library compiled against a UVM
// release loads that release's library with it.
static std::optional<CompilationWorkspace> check_project_impl(
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    const bool complete_vhdl_environment = false,
    const bool allow_external_vhdl_architecture_primary = false) {
  auto request = uvm_library_request(config);
  const auto mapped_release = mapped_uvm_release(config, diagnostics);
  if (!mapped_release) {
    return std::nullopt;
  }
  if (*mapped_release != project::SystemVerilogUvmRelease::none) {
    if (request && request->release != *mapped_release) {
      diagnostics.error("FSIM-UVM-VERSION-001",
          "a mapped library compiled against UVM "
              + std::string { project::to_string(*mapped_release) }
              + " cannot be combined with source sets selecting UVM "
              + std::string { project::to_string(request->release) });
      return std::nullopt;
    }
    if (!request) {
      request = uvm_library_request(*mapped_release);
    }
    request->needed = true;
  }
  if (!request) {
    return check_project_pass(config, diagnostics, complete_vhdl_environment,
        allow_external_vhdl_architecture_primary);
  }
  if (!request->needed) {
    diagnostic::Engine attempt;
    auto checked = check_project_pass(config, attempt,
        complete_vhdl_environment, allow_external_vhdl_architecture_primary,
        nullptr, { }, std::nullopt, &*request);
    if (!request->needed) {
      for (const auto& diagnostic : attempt.diagnostics()) {
        diagnostics.report(diagnostic);
      }
      return checked;
    }
  }
  if (request->root.empty()) {
    for (const auto& diagnostic : request->unavailable) {
      diagnostics.report(diagnostic);
    }
    return std::nullopt;
  }
  auto library = load_uvm_library(*request, diagnostics);
  if (!library) {
    return std::nullopt;
  }
  request->loaded = true;
  request->needed = false;
  return check_project_pass(config, diagnostics, complete_vhdl_environment,
      allow_external_vhdl_architecture_primary, &*library, { }, std::nullopt,
      &*request);
}

std::optional<CheckedProject> check_project(
    const project::Config& config,
    diagnostic::Engine& diagnostics)
{
  auto workspace = check_project_impl(config, diagnostics);
  if (!workspace) {
    return std::nullopt;
  }
  return release_compiled_project(std::move(*workspace));
}

std::optional<application_detail::CompilationWorkspace>
application_detail::check_project_for_object(
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    const semantic::CompiledDesign* imported,
    const std::span<const CompiledUnitAvailability> available_units,
    const std::optional<frontend::VhdlStandard> bootstrap_standard,
    UvmLibraryRequest* uvm_library)
{
  std::optional<semantic::CompiledDesign> copy;
  if (imported != nullptr) {
    copy.emplace(*imported);
  }
  return check_project_for_object(config, diagnostics,
      copy ? &*copy : static_cast<semantic::CompiledDesign*>(nullptr),
      available_units, bootstrap_standard, uvm_library);
}

std::optional<application_detail::CompilationWorkspace>
application_detail::check_project_for_object(
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    semantic::CompiledDesign* imported,
    const std::span<const CompiledUnitAvailability> available_units,
    const std::optional<frontend::VhdlStandard> bootstrap_standard,
    UvmLibraryRequest* uvm_library)
{
  // With no environment of the caller's, the check maps the UVM library
  // itself, as check_project does.
  if (uvm_library == nullptr && imported == nullptr && available_units.empty()
      && !bootstrap_standard) {
    return check_project_impl(config, diagnostics, false, true);
  }
  return check_project_pass(config, diagnostics, false, true, imported,
      available_units, bootstrap_standard, uvm_library);
}

std::optional<application_detail::CompilationWorkspace>
application_detail::check_project_workspace(
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    const bool complete_vhdl_environment)
{
  return check_project_impl(
      config, diagnostics, complete_vhdl_environment);
}


CheckedProject application_detail::release_compiled_project(
    CompilationWorkspace&& workspace)
{
  return std::move(static_cast<CheckedProject&>(workspace));
}


} // namespace fsim::app
