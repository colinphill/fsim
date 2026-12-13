// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"
#include "fsim/artifact/design.hpp"
#include "fsim/artifact/object.hpp"
#include "fsim/cli/driver.hpp"
#include "fsim/library/source_mapping.hpp"

#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <utility>

namespace fsim::app {

[[nodiscard]] std::optional<BuiltProject> load_workspace_snapshot(
    const cli::Invocation&, const project::Config&, diagnostic::Engine&);

// The metadata of a workspace snapshot: what it was elaborated with.
[[nodiscard]] std::optional<artifact::DesignMetadata> read_snapshot_metadata(
    const project::Config&, std::string_view snapshot, diagnostic::Engine&);

// Warns (FSIM-TCL-CFG-003) when the configuration's elaboration settings
// differ from those `snapshot` was elaborated with. Null: no scripts ran.
void warn_changed_snapshot_settings(const project::Configuration*,
    std::string_view snapshot, const artifact::DesignMetadata&,
    diagnostic::Engine&);

namespace application_detail {

int handle_workspace_compile(const cli::Invocation&, const project::Config&,
    diagnostic::Engine&, std::ostream&, std::ostream&);
// The build-time compile of one library of an edition's precompiled
// standard libraries STD and IEEE (check_project_for_object's bootstrap).
int compile_standard_library(const cli::Invocation&, const project::Config&,
    diagnostic::Engine&, std::ostream&, std::ostream&,
    frontend::VhdlStandard standard);
// The build-time compile of a release's precompiled UVM library (library
// uvm): no UVM library is mapped, and the reserved library name is written.
int compile_uvm_library(const cli::Invocation&, const project::Config&,
    diagnostic::Engine&, std::ostream&, std::ostream&);
int handle_workspace_elaborate(const cli::Invocation&, const project::Config&,
    diagnostic::Engine&, std::ostream&, std::ostream&);
int handle_workspace_simulate(const cli::Invocation&, const project::Config&,
    diagnostic::Engine&, std::ostream&, std::ostream&);
int handle_workspace_simulate_stdio(const cli::Invocation&,
    const project::Config&, diagnostic::Engine&, std::ostream&, std::ostream&);
int handle_workspace_library(const cli::Invocation&, const project::Config&,
    diagnostic::Engine&, std::ostream&, std::ostream&);
int handle_workspace_snapshot_info(const cli::Invocation&,
    const project::Config&, diagnostic::Engine&, std::ostream&, std::ostream&);

// The source facts publish_workspace_object finds once per compile and
// reuses for each of its objects (deep dive F8: an SV compile re-read and
// SHA-256'd every source for every object, 19 times per file): a source's
// logical reference, and the coverage facts of its text once that text was
// read again and matched the digest it was compiled with.
struct PublishSourceMemo {
    std::map<std::filesystem::path, std::filesystem::path> references;
    std::map<std::pair<std::filesystem::path, std::string>,
        artifact::ObjectSourceCoverage> coverage;
};

// Publish a single selected compiled object using the checked source receipts.
// With `roots`, the object records only those checked sources (and their
// includes): the compilation unit its design units were parsed in.
bool publish_workspace_object(const project::Config&, const CheckedProject&,
    semantic::CompiledDesign, const std::filesystem::path&,
    diagnostic::Engine&,
    const std::vector<std::filesystem::path>* roots = nullptr,
    // The checked project's cache source mappings
    // (compiled_cache_source_mappings), when the caller publishes several
    // objects of one compile: computed once (R9).
    const std::vector<library::SourceNameMapping>* provenance_mappings = nullptr,
    PublishSourceMemo* source_memo = nullptr);

} // namespace application_detail
} // namespace fsim::app
