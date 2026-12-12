// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "application_internal.hpp"
#include "fsim/artifact/object.hpp"

#include <map>
#include <memory>

namespace fsim::app::application_detail {

struct WorkspaceObjectSelection {
    std::filesystem::path path;
    std::vector<library::UnitIndexEntry> active_units;
    // Present only for managed catalog selections. Manual object spans retain
    // their caller-specified order.
    std::optional<std::size_t> catalog_rank { };
    // The object's metadata as the selection read it (managed catalog
    // selections: workspace_object_selections checks its fingerprint), so
    // the load reads it once (C4); null: read at load.
    std::shared_ptr<const artifact::ObjectMetadata> metadata { };
    // The fingerprints of the units the catalog records the object depends
    // on (those whose change makes it out of date), one digest; empty for
    // selections without a catalog. Part of its units' content checksums,
    // so a unit is current only while what it was compiled against is.
    std::string dependency_digest { };
};

struct WorkspaceCompiledObject {
    std::string source;
    std::vector<semantic::UnitId> units;
    std::vector<std::string> classes;
    std::vector<semantic::CompiledUdpIdentity> primitives;
    std::vector<std::string> sources { };
    std::map<std::string, std::string> unit_sources { };
};

// Why an object was written by an incompatible fsim build (a format or
// schema identity other than this build's), checked on its metadata header
// and the headers of its compiled-HIR bundle; nullopt for a current,
// unreadable or corrupt object, which stay hard load errors.
[[nodiscard]] std::optional<std::string> outdated_object_reason(
    const std::filesystem::path& object);

[[nodiscard]] std::optional<std::vector<WorkspaceCompiledObject>>
partition_workspace_objects(const CompilationWorkspace&, const project::Config&,
    diagnostic::Engine&);

[[nodiscard]] std::vector<std::pair<semantic::UnitId, library::UnitIndexEntry>>
compiled_object_unit_entries(const semantic::CompiledDesign&,
    std::string_view library);

// With `mapped_libraries`, its .fsimlib mappings are imported and linked
// with the objects.
[[nodiscard]] std::optional<CompilationWorkspace> load_workspace_objects(
    std::span<const WorkspaceObjectSelection> objects,
    diagnostic::Engine& diagnostics,
    bool validate_uvm_surface = true,
    const std::filesystem::path& base_directory = { },
    const project::Config* mapped_libraries = nullptr);

[[nodiscard]] std::optional<BuiltProject> build_workspace_objects(
    const project::Config& config,
    std::span<const WorkspaceObjectSelection> objects,
    std::span<const std::filesystem::path> systemc_plugins,
    diagnostic::Engine& diagnostics);

} // namespace fsim::app::application_detail
