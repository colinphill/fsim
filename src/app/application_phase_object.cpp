// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "application_standard_library_artifact.hpp"

#include "fsim/app/design_artifact.hpp"
#include "fsim/artifact/object.hpp"
#include "fsim/library/source_mapping.hpp"
#include "fsim/support/native_filesystem.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/semantic/compiled_design_vhdl_analysis_stamp.hpp"
#include "fsim/support/path.hpp"
#include "fsim/support/sha256.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace fsim::app {
namespace {

std::filesystem::path object_source_root(
    const artifact::ObjectMetadata& metadata) {
  return std::filesystem::path{"objects"} / metadata.compilation_digest;
}

// An object records its sources and include roots relative to the source
// root it was compiled in. An object in a workspace library
// (<root>/.fsim/libraries/<library>/) has that workspace as its root, so a
// mapped library finds its own sources; any other object has the consumer's
// base directory (the current directory when none is given). Sources are
// named relative to the consumer's base directory, or absolutely where no
// relative path exists, so objects of different workspaces name one file
// alike.
struct SourceRoot {
  std::filesystem::path path;
  bool workspace { };
};

SourceRoot source_root(
    const std::filesystem::path& object, const std::filesystem::path& base) {
  const auto library = std::filesystem::absolute(object).lexically_normal().parent_path();
  const auto libraries = library.parent_path();
  if (libraries.filename() == "libraries"
      && libraries.parent_path().filename() == ".fsim") {
    return { libraries.parent_path().parent_path(), true };
  }
  std::error_code error;
  auto root = base.empty() ? std::filesystem::current_path(error)
                           : std::filesystem::absolute(base, error);
  return { error ? std::filesystem::path { } : root.lexically_normal(), false };
}

// A consumer-supplied root names the compile directory only by agreement.
// A source found there with other contents than were compiled shows the
// root is wrong (or the file was edited); a missing source is normal.
bool source_differs(const std::filesystem::path& path, const std::string_view digest) {
  std::error_code error;
  if (!support::native_fs::is_regular_file(path, error) || error) {
    return false;
  }
  auto input = support::native_fs::open_ifstream(path, std::ios::binary);
  if (!input) {
    return false;
  }
  std::ostringstream contents;
  contents << input.rdbuf();
  return (input.good() || input.eof())
      && support::Sha256::hex(support::Sha256::digest(contents.str())) != digest;
}

// A design names a source the way an object does (source_reference):
// relative to the consumer's directory, by its logical name when it lies
// outside that directory in fsim's standard library directory (the
// precompiled UVM library's sources, a UVM include file), so the design's
// bytes depend on neither the consumer's depth nor fsim's install location.
// A recorded logical name stays as it is.
std::filesystem::path consumer_path(const std::filesystem::path& root,
    const std::filesystem::path& recorded, const std::filesystem::path& base) {
  if (is_standard_library_source_name(recorded)) {
    return recorded;
  }
  const auto absolute = (root / recorded).lexically_normal();
  std::error_code error;
  const auto consumer = base.empty() ? std::filesystem::current_path(error)
                                     : std::filesystem::absolute(base, error);
  std::filesystem::path relative;
  if (!error) {
    relative = application_detail::relative_source_path(
        absolute, consumer.lexically_normal());
  }
  if (!relative.empty() && *relative.begin() != std::filesystem::path { ".." }) {
    return is_standard_library_source_name(relative) ? absolute : relative;
  }
  if (auto standard = standard_library_source_name(absolute)) {
    return std::move(*standard);
  }
  return relative.empty() ? absolute : relative;
}

// The file a recorded source name denotes for the consumer.
std::filesystem::path recorded_source_file(const std::filesystem::path& root,
    const std::filesystem::path& recorded) {
  if (auto standard = standard_library_source_file(recorded)) {
    return std::move(*standard);
  }
  return (root / recorded).lexically_normal();
}

}  // namespace

std::optional<application_detail::CompilationWorkspace>
application_detail::load_object_workspace(
    const std::span<const std::filesystem::path> objects,
    diagnostic::Engine& diagnostics,
    const bool validate_uvm_surface,
    const std::filesystem::path& base_directory,
    const bool finalize_alone) {
  if (objects.empty()) {
    diagnostics.error(
        "FSIM-ART-0005", "elaboration requires at least one .fsimobj input");
    return std::nullopt;
  }

  CompilationWorkspace checked;
  std::set<std::string> known_units;
  std::map<std::string, std::string> known_sources;
  auto selected_release = project::SystemVerilogUvmRelease::none;
  compiler::CacheKeyBuilder uvm_identity;
  std::vector<semantic::CompiledDesign> compiled_bundles;
  std::map<std::string, std::size_t> compiled_bundle_indexes;
  std::vector<library::VhdlPackageDependency> vhdl_dependency_identity;
  std::vector<std::string> vhdl_dependency_libraries;
  std::optional<std::size_t> vhdl_dependency_source;
  std::optional<std::string> vhdl_dependency_bundle_bytes;
  std::optional<std::string> vhdl_object_standard;
  // VHDL objects of several standards of one package family share one
  // package set (the newest standard's); objects of different families are
  // refused here.
  std::optional<application_detail::VhdlMixedEnvironmentPlan> mixed_plan;
  if (objects.size() > 1U) {
    std::vector<application_detail::VhdlObjectEnvironment> environments;
    bool metadata_complete { true };
    for (const auto& object : objects) {
      diagnostic::Engine quiet;
      const auto metadata = artifact::load_object_metadata(object, quiet);
      if (!metadata.has_value()) {
        metadata_complete = false;
        break;
      }
      environments.push_back({
          metadata->language == "vhdl" ? metadata->standard : std::string { },
          metadata->vhdl_package_dependencies,
          metadata->compatibility_profile });
    }
    if (metadata_complete) {
      auto plan = application_detail::plan_vhdl_mixed_environment(
          environments, diagnostics);
      if (!plan) {
        return std::nullopt;
      }
      if (plan->mixed) {
        mixed_plan = std::move(*plan);
      }
    }
  }
  std::size_t decoded_bundle_count { };
  uvm_identity.add("uvm-provenance-schema", "fsim-uvm-object-v1");
  for (const auto& object : objects) {
    const auto root = source_root(object, base_directory);
    const auto& recorded_root = root.path;
    bool warned_root = root.workspace;
    auto metadata = artifact::load_object_metadata(object, diagnostics);
    if (!metadata.has_value()) {
      return std::nullopt;
    }
    // load_object_metadata verified a well-formed digest against the
    // object's inputs and units (validate_metadata); only a malformed one is
    // left to reject here (it was recomputed per load: deep dive F14).
    const auto& digest = metadata->compilation_digest;
    if (digest.size() != 64U
        || !std::ranges::all_of(digest, [](const unsigned char character) {
               return (character >= '0' && character <= '9')
                   || (character >= 'a' && character <= 'f');
           })) {
      diagnostics.error(
          "FSIM-ART-0005",
          ".fsimobj compilation digest mismatch: "
              + support::path_to_utf8(object));
      return std::nullopt;
    }
    if (!metadata->trace_archive.empty()) {
      const auto archive = trace_archive_from_hex(metadata->trace_archive);
      auto decoded = decode_trace_archive(
          archive, TraceArchiveKind::Object);
      if (archive.empty() || !decoded.ok()) {
        for (const auto& diagnostic : decoded.diagnostics)
          application_detail::import_diagnostic(diagnostics, diagnostic);
        if (!diagnostics.has_error()) {
          diagnostics.error("FSIM-TRACE-ARCHIVE-002",
              ".fsimobj trace profile transport is malformed");
        }
        return std::nullopt;
      }
      if (checked.trace_archive
          && !trace_archive_profiles_compatible(
              *checked.trace_archive, decoded.snapshot)) {
        diagnostics.error("FSIM-TRACE-ARCHIVE-003",
            ".fsimobj inputs contain incompatible trace formats or profiles");
        return std::nullopt;
      }
      checked.trace_archive = std::make_shared<const TraceArchiveSnapshot>(
          std::move(decoded.snapshot));
    }
    const auto object_release =
        project::parse_systemverilog_uvm_release(metadata->uvm_release);
    if (!object_release) {
      diagnostics.error(
          "FSIM-UVM-VERSION-001",
          ".fsimobj names an unsupported governed UVM release");
      return std::nullopt;
    }
    if (*object_release != project::SystemVerilogUvmRelease::none) {
      if (selected_release != project::SystemVerilogUvmRelease::none
          && selected_release != *object_release) {
        diagnostics.error(
            "FSIM-UVM-VERSION-001",
            "mixed governed UVM 1.2 and UVM 2020.3.1 objects are not "
            "transactionally compatible");
        return std::nullopt;
      }
      selected_release = *object_release;
    }
    uvm_identity.add("object-release", metadata->uvm_release);
    uvm_identity.add("object-compilation", metadata->compilation_digest);

    CheckedProject::ObjectProvenance provenance;
    provenance.directory = object;
    provenance.metadata_digest = support::Sha256::hex(
        support::Sha256::digest(
            artifact::serialize_object_metadata(*metadata)));
    provenance.compilation_digest = metadata->compilation_digest;
    provenance.language = metadata->language;
    provenance.standard = metadata->standard;
    provenance.compatibility_profile = metadata->compatibility_profile;
    provenance.library = metadata->library;
    provenance.code_coverage = metadata->code_coverage;
    provenance.vhdl_package_dependencies =
        metadata->vhdl_package_dependencies;
    const auto source_language = project::parse_language(metadata->language);
    if (!source_language.has_value()
        || *source_language == project::Language::systemc) {
      diagnostics.error(
          "FSIM-ART-0005",
          ".fsimobj metadata names an unsupported source language");
      return std::nullopt;
    }
    if (*source_language == project::Language::vhdl) {
      const auto source_profile =
          application_detail::vhdl_source_compatibility_from_profile(
              metadata->compatibility_profile);
      if (!source_profile) {
        diagnostics.error(
            "FSIM-ART-0005",
            ".fsimobj metadata names an unsupported VHDL compatibility profile");
        return std::nullopt;
      }
      provenance.source_settings.vhdl_compatibility = *source_profile;
      if (!mixed_plan && vhdl_object_standard
          && *vhdl_object_standard != metadata->standard) {
        diagnostics.error(
            "FSIM-ART-VHDEP-001",
            ".fsimobj inputs select incompatible compiler-supplied VHDL "
            "package environments; recompile every object with one VHDL "
            "standard and this fsim build");
        return std::nullopt;
      }
      vhdl_object_standard = metadata->standard;
    }
    provenance.source_settings.language = *source_language;
    provenance.source_settings.standard = metadata->standard;
    if ((*source_language == project::Language::verilog
            || *source_language == project::Language::system_verilog)
        && metadata->compatibility_profile != "none") {
      std::size_t begin = 0;
      while (begin <= metadata->compatibility_profile.size()) {
        const auto end = metadata->compatibility_profile.find(',', begin);
        const auto item = metadata->compatibility_profile.substr(
            begin, end == std::string::npos
                ? std::string::npos : end - begin);
        if (!item.empty()) {
          provenance.source_settings.compatibility_switches.push_back(item);
        }
        if (end == std::string::npos) break;
        begin = end + 1;
      }
    }
    provenance.source_settings.library = metadata->library;
    provenance.source_settings.compilation_unit = metadata->compilation_unit;
    provenance.source_settings.uvm_release = *object_release;
    provenance.source_settings.defines = metadata->defines;
    provenance.source_settings.default_timescale =
        metadata->default_timescale;

    // Sources keep the workspace-relative path they were compiled from. Two
    // objects compiled from different contents of one path (a file edited
    // between compilations) keep apart under their compilation digests.
    std::vector<library::SourceNameMapping> source_mappings;
    source_mappings.reserve(metadata->sources.size());
    for (std::size_t index = 0; index < metadata->sources.size(); ++index) {
      const auto& indexed = metadata->sources[index];
      const auto recorded = support::path_from_utf8(indexed.logical_name);
      if (!warned_root
          && source_differs(recorded_source_file(recorded_root, recorded),
              indexed.checksum)) {
        warned_root = true;
        diagnostics.warning("FSIM-ART-0006",
            "source '" + support::path_to_utf8(recorded_source_file(recorded_root, recorded))
                + "' differs from the one compiled into "
                + support::path_to_utf8(object)
                + "; the object names its sources relative to the directory it was"
                  " compiled in: elaborate there, or pass --base-directory");
      }
      auto logical = consumer_path(recorded_root, recorded, base_directory);
      auto [existing, inserted] = known_sources.emplace(
          support::path_to_utf8(logical), indexed.checksum);
      if (!inserted && existing->second != indexed.checksum) {
        logical = (object_source_root(*metadata) / logical).lexically_normal();
        std::tie(existing, inserted) = known_sources.emplace(
            support::path_to_utf8(logical), indexed.checksum);
      }
      const auto logical_name = support::path_to_utf8(logical);
      source_mappings.push_back({indexed.logical_name, logical_name});
      provenance.source_settings.files.push_back(logical);
      if (inserted) {
          CheckedSource source { logical, metadata->language, metadata->standard,
              indexed.checksum, { }, metadata->compilation_digest, { },
              metadata->source_coverage[index] };
          source.compiled = true;
          checked.hdl_sources.push_back(std::move(source));
      }
    }
    for (const auto& include : metadata->include_roots) {
      provenance.source_settings.include_directories.push_back(
          consumer_path(recorded_root, include, base_directory));
    }

    auto compiled_bytes = artifact::read_object_payload(
        object, metadata->compiled_hir_artifact,
        metadata->compiled_hir_checksum, kCompiledHirDecodeBudgetBytes,
        diagnostics);
    if (!compiled_bytes) {
      return std::nullopt;
    }
    auto compiled_bundle = deserialize_compiled_hir_bundle(
        *compiled_bytes,
        support::path_to_utf8(object),
        diagnostics);
    if (!compiled_bundle
        || !application_detail::relocate_compiled_design_sources(
            *compiled_bundle, source_mappings, diagnostics)) {
      return std::nullopt;
    }
    ++decoded_bundle_count;

    auto remaining_compiled_units = compiled_unit_metadata_entries(
        *compiled_bundle, metadata->library);
    std::set<std::string> indexed_udp_keys;
    std::set<std::string> indexed_class_identities;
    for (const auto& indexed : metadata->units) {
      if (indexed.kind == "primitive") {
        const auto* declaration = find_compiled_udp(
            *compiled_bundle, metadata->library, indexed.name);
        if (declaration == nullptr
            || !compiled_udp_metadata_matches(
                indexed, *declaration, metadata->library)) {
          diagnostics.error(
              "FSIM-ART-0005",
              ".fsimobj UDP identity does not match its metadata index: "
                  + support::path_to_utf8(object));
          return std::nullopt;
        }
        const auto key = compiled_udp_key(*declaration);
        indexed_udp_keys.insert(key);
        if (!known_units.insert(key).second) {
          diagnostics.error(
              "FSIM-ART-0005",
              "object UDP declaration collides with an earlier input: '"
                  + key + "'");
          return std::nullopt;
        }
        provenance.unit_checksums.push_back(
            metadata->compiled_hir_checksum);
        continue;
      }
      if (indexed.kind == "class") {
        const auto* declaration = find_compiled_class(
            *compiled_bundle, metadata->library, indexed.name);
        if (declaration == nullptr
            || !compiled_class_metadata_matches(
                indexed, *compiled_bundle, *declaration,
                metadata->library)) {
          diagnostics.error(
              "FSIM-ART-0005",
              ".fsimobj class identity does not match its compiled-HIR index");
          return std::nullopt;
        }
        if (!indexed_class_identities.insert(indexed.name).second
            || !known_units.insert("class:" + indexed.name).second) {
          diagnostics.error(
              "FSIM-ART-0005",
              "object class declaration collides with an earlier input: '"
                  + indexed.name + "'");
          return std::nullopt;
        }
        provenance.unit_checksums.push_back(
            metadata->compiled_hir_checksum);
        continue;
      }
      const auto expected = std::ranges::find(
          remaining_compiled_units, indexed);
      if (expected == remaining_compiled_units.end()) {
        diagnostics.error(
            "FSIM-ART-0005",
            ".fsimobj unit identity does not match its compiled-HIR index");
        return std::nullopt;
      }
      const auto key = compiled_unit_metadata_key(
          indexed, metadata->library);
      if (!known_units.insert(key).second) {
        diagnostics.error(
            "FSIM-ART-0005",
            "object design unit collides with an earlier input: '"
                + key + "'");
        return std::nullopt;
      }
      remaining_compiled_units.erase(expected);
      provenance.unit_checksums.push_back(metadata->compiled_hir_checksum);
    }
    if (!remaining_compiled_units.empty()) {
      diagnostics.error(
          "FSIM-ART-0005",
          ".fsimobj compiled-HIR unit is missing from its metadata index");
      return std::nullopt;
    }
    for (const auto& declaration
        : compiled_bundle->systemverilog_hir.udps()) {
      const auto library = declaration.library.empty()
          ? std::string_view { "work" }
          : std::string_view { declaration.library };
      if (library == metadata->library
          && !indexed_udp_keys.contains(compiled_udp_key(declaration))) {
        diagnostics.error(
            "FSIM-ART-0005",
            ".fsimobj UDP identity does not match its metadata index: "
                + support::path_to_utf8(object));
        return std::nullopt;
      }
    }
    for (const auto& declaration
        : compiled_bundle->systemverilog_hir.classes()) {
      const auto* owner = compiled_class_owner(
          *compiled_bundle, declaration);
      const auto library = owner == nullptr || owner->library.empty()
          ? std::string_view { "work" }
          : std::string_view { owner->library };
      if (library == metadata->library
          && !indexed_class_identities.contains(
              semantic::sv::class_declaration_identity(declaration))) {
        diagnostics.error(
            "FSIM-ART-0005",
            ".fsimobj class identity is missing from its compiled-HIR index");
        return std::nullopt;
      }
    }
    std::vector<std::string> selected_libraries { metadata->library };
    std::vector<std::string> omitted_packages;
    bool first_vhdl_dependency_environment { false };
    if (!metadata->vhdl_package_dependencies.empty()) {
      if (!application_detail::validate_vhdl_package_dependencies(
              metadata->vhdl_package_dependencies,
              ".fsimobj", diagnostics)
          || !application_detail::compiled_vhdl_package_dependencies_match(
              *compiled_bundle, metadata->vhdl_package_dependencies,
              ".fsimobj", diagnostics)) {
        return std::nullopt;
      }
      std::vector<std::string> dependency_libraries;
      for (const auto& dependency
          : metadata->vhdl_package_dependencies) {
        const auto separator = dependency.package.find('.');
        const auto library = dependency.package.substr(0, separator);
        if (library != metadata->library
            && std::ranges::find(dependency_libraries, library)
                == dependency_libraries.end()) {
          dependency_libraries.push_back(library);
        }
      }
      if (mixed_plan) {
        // Every object carries its own edition's compiler libraries; the
        // link keeps one copy per edition (owner 11-23).
        selected_libraries.insert(selected_libraries.end(),
            dependency_libraries.begin(), dependency_libraries.end());
      } else {
      first_vhdl_dependency_environment
          = vhdl_dependency_identity.empty();
      if (!first_vhdl_dependency_environment
          && metadata->vhdl_package_dependencies
              != vhdl_dependency_identity) {
        diagnostics.error(
            "FSIM-ART-VHDEP-001",
            ".fsimobj inputs select incompatible compiler-supplied VHDL "
            "package environments; recompile every object with one VHDL "
            "standard and this fsim build");
        return std::nullopt;
      }
      if (first_vhdl_dependency_environment) {
        vhdl_dependency_identity = metadata->vhdl_package_dependencies;
        vhdl_dependency_libraries = dependency_libraries;
        selected_libraries.insert(selected_libraries.end(),
            dependency_libraries.begin(), dependency_libraries.end());
      } else {
        if (!vhdl_dependency_bundle_bytes) {
          auto baseline_dependencies
              = semantic::extract_compiled_libraries(
                  compiled_bundles[*vhdl_dependency_source],
                  vhdl_dependency_libraries);
          if (!baseline_dependencies.ok()) {
            diagnostics.error(
                "FSIM-ART-0005",
                "cannot project .fsimobj compiler dependency HIR: "
                    + baseline_dependencies.error);
            return std::nullopt;
          }
          vhdl_dependency_bundle_bytes = serialize_compiled_hir_bundle(
              *baseline_dependencies.design, diagnostics);
          if (!vhdl_dependency_bundle_bytes) {
            return std::nullopt;
          }
        }
        auto dependencies = semantic::extract_compiled_libraries(
            *compiled_bundle, dependency_libraries);
        if (!dependencies.ok()) {
          diagnostics.error(
              "FSIM-ART-0005",
              "cannot project .fsimobj compiler dependency HIR: "
                  + dependencies.error);
          return std::nullopt;
        }
        auto dependency_bytes = serialize_compiled_hir_bundle(
            *dependencies.design, diagnostics);
        if (!dependency_bytes) {
          return std::nullopt;
        }
        if (*dependency_bytes != *vhdl_dependency_bundle_bytes) {
          diagnostics.error(
              "FSIM-ART-VHDEP-001",
              ".fsimobj inputs select incompatible compiler-supplied VHDL "
              "package environments; recompile every object with one VHDL "
              "standard and this fsim build");
          return std::nullopt;
        }
      }
      }
    }
    auto selected_bundle = semantic::extract_compiled_libraries(
        std::move(*compiled_bundle), selected_libraries);
    if (!selected_bundle.ok()) {
      diagnostics.error(
          "FSIM-ART-0005",
          "cannot project .fsimobj primary library HIR: "
              + selected_bundle.error);
      return std::nullopt;
    }
    record_unit_content_checksums(checked, *selected_bundle.design,
        metadata->compiled_hir_checksum);
    const auto [bundle, inserted] = compiled_bundle_indexes.try_emplace(
        metadata->compiled_hir_checksum, compiled_bundles.size());
    if (inserted) {
      compiled_bundles.push_back(std::move(*selected_bundle.design));
    }
    if (first_vhdl_dependency_environment) {
      vhdl_dependency_source = bundle->second;
    }
    checked.objects.push_back(std::move(provenance));
  }

  checked.source_count = checked.hdl_sources.size();
  if (decoded_bundle_count != objects.size()) {
    diagnostics.error(
        "FSIM-ART-0005",
        "each .fsimobj input must contain exactly one compiled-HIR bundle");
    return std::nullopt;
  }
  if (!finalize_alone && compiled_bundles.size() == 1U) {
    // The caller links this object with the others and finalizes the whole
    // design once (anchors, metadata, annotations): finalizing it alone
    // here was recomputed there (A2 groundwork: 661 of 736 finalizes of the
    // UVVM sequence).
    auto& decoded = compiled_bundles.front();
    decoded.set_vhdl_analysis_order(checked.vhdl_analysis_order());
    static_cast<semantic::CompiledDesign&>(checked) = std::move(decoded);
  } else {
    const auto linked = install_linked_compiled_design(
        checked, std::move(compiled_bundles));
    if (!linked.ok()) {
      diagnostics.error(
          linked.diagnostic_code.empty()
              ? "FSIM-ART-0005"
              : linked.diagnostic_code,
          "cannot link .fsimobj compiled-HIR bundles: " + linked.error);
      return std::nullopt;
    }
  }
  if (!checked.semantics.valid()) {
    diagnostics.error(
        "FSIM-ART-0005",
        "loaded objects produced an invalid owning semantic projection");
    return std::nullopt;
  }
  if (mixed_plan) {
    // One STD/IEEE environment, of the newest standard present, for the
    // whole design; with a VHDL-2019 unit INTEGER is 64 bits for all (IEEE
    // 1076-2019 5.2.3.1).
    semantic::vhdl::unify_mixed_standards(
        checked.mutable_vhdl(), mixed_plan->newest);
    checked.refresh_lookup_indexes();
  }
  // A single object loaded for its references has the libraries its
  // classes extend still unlinked: only the final design reports drops.
  application_detail::install_compiled_class_specializations(
      checked, diagnostics, validate_uvm_surface);
  if (selected_release != project::SystemVerilogUvmRelease::none) {
    const auto has_class = [&](const support::UvmRole role) {
      return std::ranges::any_of(
          checked.compiled_systemverilog_class_specializations,
          [&](const auto& specialization) {
            return specialization.uvm_role == role;
          });
    };
    const bool has_uvm_object = has_class(support::UvmRole::object);
    const bool has_ieee_policy = has_class(support::UvmRole::policy);
    const auto compatibility
        = project::systemverilog_uvm_compatibility(selected_release);
      if (validate_uvm_surface && (!has_uvm_object
          || has_ieee_policy != compatibility.ieee_policy_classes)) {
      diagnostics.error(
          "FSIM-UVM-VERSION-002",
          "governed UVM object release does not match its compiled-HIR "
          "uvm_pkg API surface");
      return std::nullopt;
    }
    checked.systemverilog_uvm_provenance.release = selected_release;
    checked.systemverilog_uvm_provenance.source_identity
        = uvm_identity.finish();
  }
  return checked;
}

std::optional<CheckedProject> load_objects(
    const std::span<const std::filesystem::path> objects,
    diagnostic::Engine& diagnostics)
{
  auto workspace = application_detail::load_object_workspace(
      objects, diagnostics);
  if (!workspace) {
    return std::nullopt;
  }
  return application_detail::release_compiled_project(
      std::move(*workspace));
}

}  // namespace fsim::app
