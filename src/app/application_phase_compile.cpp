// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "application_path_resolution.hpp"
#include "application_systemc_bridge.hpp"
#include "application_standard_library_artifact.hpp"
#include "application_phase_profile.hpp"
#include "application_workspace.hpp"

#include "fsim/app/artifact_phase.hpp"
#include "fsim/app/design_artifact.hpp"
#include "fsim/app/trace_archive.hpp"
#include "fsim/artifact/object.hpp"
#include "fsim/library/source_mapping.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/payload_checksum.hpp"
#include "fsim/support/sha256.hpp"
#include "fsim/systemc/incremental.hpp"
#include "fsim/version.hpp"

#include <fstream>
#include <map>
#include <set>
#include <sstream>

namespace fsim::app::application_detail {
namespace {

std::optional<std::string> read_checked_source(
    const std::filesystem::path& path,
    const std::string_view digest,
    diagnostic::Engine& diagnostics) {
  auto input = support::native_fs::open_ifstream(path, std::ios::binary);
  if (!input) {
    diagnostics.error(
        "FSIM-ART-0004",
        "cannot reopen checked compilation source: "
            + support::path_to_utf8(path));
    return std::nullopt;
  }
  std::ostringstream contents;
  contents << input.rdbuf();
  if (!input.good() && !input.eof()) {
    diagnostics.error(
        "FSIM-ART-0004",
        "cannot reread checked compilation source: "
            + support::path_to_utf8(path));
    return std::nullopt;
  }
  auto bytes = contents.str();
  if (support::Sha256::hex(support::Sha256::digest(bytes)) != digest) {
    diagnostics.error(
        "FSIM-ART-0004",
        "source changed while publishing compilation object: "
            + support::path_to_utf8(path));
    return std::nullopt;
  }
  return bytes;
}

}  // namespace

artifact::ObjectSourceCoverage source_coverage(
    const std::string_view contents, const std::string_view language) {
  auto controls = frontend::parse_coverage_source_controls(contents,
      language == "vhdl" ? frontend::Language::Vhdl2008
                         : frontend::Language::SystemVerilog2017);
  return { contents.size(), controls.error, std::move(controls.exclusions) };
}

std::filesystem::path relative_source_path(
    const std::filesystem::path& path,
    const std::filesystem::path& root) {
  const auto leaves_root = [](const std::filesystem::path& candidate) {
    return candidate.empty() || *candidate.begin() == "..";
  };
  auto relative = path.lexically_relative(root);
  if (leaves_root(relative)) {
    auto canonical = resolved_absolute_path(path)
        .lexically_relative(resolved_absolute_path(root));
    if (!canonical.empty() && (relative.empty() || !leaves_root(canonical))) {
      return canonical;
    }
  }
  return relative;
}

// Objects reference sources by their path relative to the source root (the
// compiling workspace or --base-directory); a source outside it is reached
// with "..". Where the object is saved does not change its bytes. A source
// outside the root that lies in fsim's standard library directory (a UVM
// include file) is referenced by its logical name ("fsim-standard/...",
// standard_library_source_name), so neither the root's depth nor fsim's
// install location changes the bytes. A source with no relative path (on
// Windows, on another drive or share than the root) is referenced by its
// absolute path, as is a project file whose relative path starts with the
// logical form's reserved component.
std::optional<std::filesystem::path> source_reference(
    const std::filesystem::path& path,
    const std::filesystem::path& base,
    diagnostic::Engine& diagnostics) {
  const auto root = std::filesystem::absolute(base).lexically_normal();
  const auto absolute = (path.is_absolute() ? path : root / path).lexically_normal();
  auto relative = relative_source_path(absolute, root);
  if (relative.empty() || *relative.begin() == std::filesystem::path { ".." }) {
    if (auto standard = standard_library_source_name(absolute)) {
      return standard;
    }
  } else if (is_standard_library_source_name(relative)) {
    return absolute;
  }
  if (relative.empty()) {
    return absolute;
  }
  if (relative == ".") {
    diagnostics.error(
        "FSIM-ART-0004",
        "compilation source has no path relative to the source root: "
            + support::path_to_utf8(path));
    return std::nullopt;
  }
  return relative;
}

bool publish_workspace_object(
    const project::Config& config,
    const CheckedProject& checked,
    semantic::CompiledDesign compiled_bundle,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics,
    const std::vector<std::filesystem::path>* roots,
    const std::vector<library::SourceNameMapping>* const provenance_mappings,
    PublishSourceMemo* const source_memo) {
  if (config.source_sets.size() != 1
      || config.source_sets.front().language == project::Language::systemc) {
    diagnostics.error(
        "FSIM-ART-0004",
        "one .fsimobj compile request must contain exactly one HDL source set");
    return false;
  }
  const auto& source_set = config.source_sets.front();
  artifact::ObjectMetadata metadata;
  metadata.producer = std::string{"fsim "} + std::string{version};
  metadata.language = std::string{project::to_string(source_set.language)};
  metadata.standard = source_set.standard;
  metadata.compatibility_profile = source_set.language == project::Language::vhdl
      ? application_detail::vhdl_compatibility_profile(
            source_set.vhdl_compatibility)
      : project::compatibility_profile(source_set.compatibility_switches);
  metadata.library = source_set.library;
  metadata.compilation_unit = source_set.compilation_unit;
  // The release that governs the compiled design: none unless it uses the
  // release's UVM library (check_project's provenance).
  metadata.uvm_release = std::string{
      project::to_string(checked.systemverilog_uvm_provenance.release)};
  const auto coverage_identity = artifact::make_code_coverage_artifact_identity(
      app::code_coverage_enabled(config));
  if (!coverage_identity.ok()) {
    diagnostics.error(
        std::string{artifact::kCodeCoverageArtifactDiagnostic},
        "could not construct the v3 object code-coverage identity");
    return false;
  }
  metadata.code_coverage = coverage_identity.identity;
  metadata.defines = source_set.defines;
  metadata.default_timescale = source_set.default_timescale;
  metadata.vhdl_package_dependencies =
      application_detail::vhdl_package_dependencies(checked);
  // The object's units depend on their own edition's compiler packages; the
  // compile environment's objects of older editions (every edition mixes,
  // owner 11-23) record theirs.
  std::erase_if(metadata.vhdl_package_dependencies,
      [&](const library::VhdlPackageDependency& dependency) {
        return dependency.standard != metadata.standard;
      });
  const auto object_reference = [&](const std::filesystem::path& path)
      -> std::optional<std::filesystem::path> {
    if (source_memo != nullptr) {
      if (const auto found = source_memo->references.find(path);
          found != source_memo->references.end()) {
        return found->second;
      }
    }
    auto reference = source_reference(path, config.base_directory, diagnostics);
    if (reference && source_memo != nullptr) {
      source_memo->references.emplace(path, *reference);
    }
    return reference;
  };
  for (const auto& include : source_set.include_directories) {
    auto reference = object_reference(include);
    if (!reference) {
      return false;
    }
    if (std::ranges::find(metadata.include_roots, *reference)
        == metadata.include_roots.end()) {
      metadata.include_roots.push_back(std::move(*reference));
    }
  }

  std::vector<library::PortablePayload> payloads;
  std::vector<library::SourceNameMapping> source_mappings;
  std::map<std::filesystem::path, std::string> expected_digests;
  std::vector<std::filesystem::path> ordered_paths;
  std::set<std::filesystem::path> recorded_paths;
  const auto add_source = [&](
      const std::filesystem::path& raw_path,
      const std::string& digest,
      const bool recorded) {
    const auto path = raw_path.lexically_normal();
    if (!expected_digests.contains(path)) {
      expected_digests.emplace(path, digest);
      ordered_paths.push_back(path);
    }
    if (recorded) {
      recorded_paths.insert(path);
    }
  };
  for (const auto& source : checked.hdl_sources) {
    const auto recorded = roots == nullptr
        || std::ranges::find(*roots, source.path) != roots->end();
    add_source(source.path, source.content_digest, recorded);
    for (const auto& dependency : source.dependencies) {
      add_source(dependency.path, dependency.content_digest, recorded);
    }
  }
  for (const auto& path : ordered_paths) {
    auto logical = object_reference(path);
    if (!logical) {
      return false;
    }
    // Sources of other compilation units of the same command are only named
    // for relocation; their objects record them.
    if (!recorded_paths.contains(path)) {
      source_mappings.push_back(
          {support::path_to_utf8(path), support::path_to_utf8(*logical)});
      continue;
    }
    // The text is read once per compile to confirm it is what was compiled
    // and to take its coverage facts; only its path and digest are stored.
    const auto memo_key = std::pair { path, expected_digests.at(path) };
    std::optional<artifact::ObjectSourceCoverage> coverage;
    if (source_memo != nullptr) {
      if (const auto found = source_memo->coverage.find(memo_key);
          found != source_memo->coverage.end()) {
        coverage = found->second;
      }
    }
    if (!coverage) {
      auto contents = read_checked_source(
          path, expected_digests.at(path), diagnostics);
      if (!contents.has_value()) {
        return false;
      }
      coverage = source_coverage(*contents, metadata.language);
      if (source_memo != nullptr) {
        source_memo->coverage.emplace(memo_key, *coverage);
      }
    }
    const auto logical_name = support::path_to_utf8(*logical);
    metadata.sources.push_back({
        logical_name, { }, expected_digests.at(path), metadata.language,
        metadata.standard, metadata.compatibility_profile});
    metadata.source_coverage.push_back(std::move(*coverage));
    source_mappings.push_back({support::path_to_utf8(path), logical_name});
  }
  std::optional<std::vector<library::SourceNameMapping>> computed_mappings;
  if (provenance_mappings == nullptr) {
    computed_mappings = compiled_cache_source_mappings(
        checked, config.base_directory, diagnostics);
    if (!computed_mappings) {
      return false;
    }
  }
  for (const auto& mapping : provenance_mappings != nullptr
           ? *provenance_mappings
           : *computed_mappings) {
    const auto existing = std::ranges::find(
        source_mappings, mapping.producer_name,
        &library::SourceNameMapping::producer_name);
    if (existing == source_mappings.end()) {
      source_mappings.push_back(mapping);
    }
  }

  if (!relocate_compiled_design_sources(
          compiled_bundle, source_mappings, diagnostics)) {
    return false;
  }
  auto compiled_units = compiled_unit_metadata_entries(
      compiled_bundle, source_set.library);
  for (auto& entry : compiled_units) {
    metadata.units.push_back(std::move(entry));
  }
  for (const auto& declaration : compiled_bundle.systemverilog_hir.udps()) {
    const auto library = declaration.library.empty()
        ? std::string_view { "work" }
        : std::string_view { declaration.library };
    if (library != source_set.library) {
      continue;
    }
    metadata.units.push_back({
        declaration.language == semantic::Language::verilog
            ? "verilog"
            : "systemverilog",
        "primitive", declaration.name, { }, { }, { }, { },
        std::string { compiled_udp_standard(declaration) },
        declaration.compatibility_profile });
  }
  for (const auto& declaration :
       compiled_bundle.systemverilog_hir.classes()) {
    auto entry = compiled_class_metadata_entry(
        compiled_bundle, declaration, source_set.library);
    if (!entry) {
      const auto* owner = compiled_class_owner(
          compiled_bundle, declaration);
      if (owner != nullptr) {
        const auto library = owner->library.empty()
            ? std::string_view { "work" }
            : std::string_view { owner->library };
        if (library != source_set.library) {
          continue;
        }
      }
      diagnostics.error(
          "FSIM-ART-0004",
          "compiled class declaration has no valid HIR owner: '"
              + semantic::sv::class_declaration_identity(declaration)
              + "'");
      return false;
    }
    metadata.units.push_back(std::move(*entry));
  }
  auto compiled_bytes = serialize_compiled_hir_bundle(
      compiled_bundle, diagnostics);
  if (!compiled_bytes) {
    return false;
  }
  const auto compiled_path
      = std::filesystem::path { "compiled/design.fsimhir" };
  const auto compiled_checksum = support::payload_checksum(*compiled_bytes);
  metadata.compiled_hir_schema = library::kCompiledHirSchemaVersion;
  metadata.compiled_hir_artifact = compiled_path;
  metadata.compiled_hir_checksum = compiled_checksum;
  payloads.push_back(
      { compiled_path, std::move(*compiled_bytes) });
  if (metadata.units.empty()) {
    diagnostics.error(
        "FSIM-ART-0004",
        "compilation produced no units for logical library '"
            + source_set.library + "'");
    return false;
  }

  if (config.run.trace_file && config.run.trace_enabled) {
    auto request = trace_control_request(config.run,
        TraceControlSurface::NonProjectCompile, TraceControlPhase::Compile);
    auto control = apply_trace_control(std::move(request));
    if (!control.ok()) {
      for (const auto& diagnostic : control.diagnostics)
        application_detail::import_diagnostic(diagnostics, diagnostic);
      return false;
    }
    const auto snapshot = make_trace_archive_snapshot(
        *control.application, config.base_directory);
    auto archive = encode_trace_archive(snapshot, TraceArchiveKind::Object);
    if (!archive.ok()) {
      for (const auto& diagnostic : archive.diagnostics)
        application_detail::import_diagnostic(diagnostics, diagnostic);
      return false;
    }
    metadata.trace_archive = trace_archive_hex(archive.archive);
  }

  metadata.compilation_digest =
      artifact::compute_object_compilation_digest(metadata);
  return artifact::publish_object(
      destination, metadata, payloads, diagnostics);
}

bool compile_object(const project::Config& config,
    const std::filesystem::path& destination, diagnostic::Engine& diagnostics)
{
    if (config.source_sets.size() != 1
        || config.source_sets.front().language == project::Language::systemc) {
        diagnostics.error("FSIM-ART-0004",
            "one .fsimobj compile request must contain exactly one HDL source set");
        return false;
    }
    ScopedPhaseProfile compile_phase { "object_compile" };
    auto workspace = [&] {
        ScopedPhaseProfile check_phase { "project_check" };
        return check_project_for_object(config, diagnostics);
    }();
    if (!workspace) {
        return false;
    }
    // The compile's own units, before the workspace is released.
    const auto source_units = workspace->source_units;
    auto checked = release_compiled_project(std::move(*workspace));
    // A compile into a mapped library (its other units served by the
    // mapping, IEEE 1076-2019 13.5): the object holds the compile's own units
    // of that library and records its own sources only.
    std::vector<std::string> mapped_targets;
    for (const auto& mapped : checked.mapped_libraries) {
        if (mapped.library == config.source_sets.front().library) {
            mapped_targets.push_back(mapped.library);
        }
    }
    std::optional<std::vector<std::filesystem::path>> own_roots;
    if (!mapped_targets.empty()) {
        auto own = semantic::exclude_compiled_libraries(
            checked, mapped_targets, source_units);
        if (!own.ok()) {
            diagnostics.error("FSIM-ART-0004", own.error);
            return false;
        }
        static_cast<semantic::CompiledDesign&>(checked) = std::move(*own.design);
        std::set<std::filesystem::path> files;
        for (const auto& file : config.source_sets.front().files) {
            files.insert((file.is_absolute() ? file : config.base_directory / file)
                    .lexically_normal());
        }
        own_roots.emplace();
        for (const auto& source : checked.hdl_sources) {
            const auto path = (source.path.is_absolute()
                    ? source.path : config.base_directory / source.path)
                .lexically_normal();
            if (files.contains(path)) {
                own_roots->push_back(source.path);
            }
        }
    }
    std::vector<std::string> libraries { config.source_sets.front().library };
    for (const auto& dependency : vhdl_package_dependencies(checked)) {
        const auto library = dependency.package.substr(0, dependency.package.find('.'));
        if (std::ranges::find(libraries, library) == libraries.end()) {
            libraries.push_back(library);
        }
    }
    auto projected = semantic::extract_compiled_libraries(checked, libraries);
    if (!projected.ok()) {
        diagnostics.error("FSIM-ART-0004", projected.error);
        return false;
    }
    return publish_workspace_object(config, checked, std::move(*projected.design),
        destination, diagnostics, own_roots ? &*own_roots : nullptr);
}

int handle_compile(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream&) {
  if (!invocation.artifact_output.has_value()
      || !compile_object(config, *invocation.artifact_output, diagnostics)) {
    return 1;
  }
  output << "compiled " << config.source_sets.front().files.size()
         << " source file(s) into "
         << support::path_to_utf8(*invocation.artifact_output) << '\n';
  return 0;
}

int handle_systemc_compile(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream&) {
  if (invocation.files.size() != 1 || !invocation.artifact_output) {
    return 1;
  }
  systemc::IncrementalCompileRequest request;
  request.source = invocation.files.front();
  request.output = *invocation.artifact_output;
  request.settings = config.systemc;
  request.working_directory = config.base_directory;
  if (!systemc_bridge().compile_incremental_object(request, diagnostics)) {
    return 1;
  }
  output << "compiled SystemC translation unit into "
         << support::path_to_utf8(request.output) << '\n';
  return 0;
}

int handle_systemc_link(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream&) {
  if (invocation.objects.empty() || !invocation.artifact_output) {
    return 1;
  }
  systemc::IncrementalLinkRequest request;
  request.objects = invocation.objects;
  request.output = *invocation.artifact_output;
  request.logical_library = invocation.library;
  request.settings = config.systemc;
  request.working_directory = config.base_directory;
  if (!systemc_bridge().link_incremental_plugin(request, diagnostics)) {
    return 1;
  }
  output << "linked " << request.objects.size()
         << " SystemC object(s) into "
         << support::path_to_utf8(request.output) << '\n';
  return 0;
}

}  // namespace fsim::app::application_detail

namespace fsim::app {

bool compile_artifact(
    const project::Config& config,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics) {
  return application_detail::compile_object(
      config, destination, diagnostics);
}

bool compile_systemc_artifact(
    const systemc::IncrementalCompileRequest& request,
    diagnostic::Engine& diagnostics) {
  return systemc_bridge().compile_incremental_object(request, diagnostics);
}

bool link_systemc_artifact(
    const systemc::IncrementalLinkRequest& request,
    diagnostic::Engine& diagnostics) {
  return systemc_bridge().link_incremental_plugin(request, diagnostics);
}

}  // namespace fsim::app
