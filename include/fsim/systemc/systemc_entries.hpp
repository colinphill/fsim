// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/diagnostic/diagnostic.hpp"
#include "fsim/project/project.hpp"
#include "fsim/systemc/hierarchy.hpp"
#include "fsim/systemc/incremental.hpp"
#include "fsim/systemc/plugin_compiler.hpp"
#include "fsim/systemc/scv_artifact.hpp"

#include <filesystem>
#include <optional>
#include <string>

namespace fsim::systemc {

/// The SystemC bridge's entries (fsim_systemc), version 1 of the boundary
/// fsim's application libraries load the bridge through when a command first
/// touches SystemC: a command whose design has no SystemC never loads the
/// bridge, SCV or the Accellera runtime (whose static initialization alone
/// costs every process megabytes). Loaded registries are then used through
/// HierarchyRegistry's virtual functions.
struct SystemCEntriesV1 {
    decltype(&HierarchyRegistry::load) load_hierarchy;
    decltype(&plan_plugin_compile) plan_plugin_compile;
    decltype(&compile_plugin) compile_plugin;
    decltype(&default_plugin_compiler) default_plugin_compiler;
    decltype(&plugin_host_fingerprint) plugin_host_fingerprint;
    std::optional<std::string> (*plugin_producer_fingerprint)(
        const project::SystemCSection& settings,
        const std::filesystem::path& working_directory,
        diagnostic::Engine& diagnostics);
    decltype(&private_native_directory) private_native_directory;
    decltype(&compile_incremental_object) compile_incremental_object;
    decltype(&compile_incremental_object_cached) compile_incremental_object_cached;
    decltype(&link_incremental_plugin) link_incremental_plugin;
    decltype(&link_incremental_plugin_cached) link_incremental_plugin_cached;
    decltype(&load_incremental_plugin) load_incremental_plugin;
    decltype(&load_incremental_plugin_native) load_incremental_plugin_native;
    decltype(&publish_incremental_plugin) publish_incremental_plugin;
    decltype(&load_incremental_object_metadata) load_incremental_object_metadata;
    decltype(&load_incremental_plugin_metadata) load_incremental_plugin_metadata;
    decltype(&serialize_incremental_plugin_metadata)
        serialize_incremental_plugin_metadata;
    decltype(&deserialize_incremental_plugin_metadata)
        deserialize_incremental_plugin_metadata;
    decltype(&validate_scv_artifact_compatibility)
        validate_scv_artifact_compatibility;
    /// fsim_scv_compatibility_identity of the SCV library the bridge links.
    const char* (*scv_compatibility_identity)() noexcept;
};

} // namespace fsim::systemc

extern "C" const fsim::systemc::SystemCEntriesV1* fsim_systemc_entries_v1();
