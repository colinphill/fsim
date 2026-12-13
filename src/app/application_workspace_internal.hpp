// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "application_workspace_objects.hpp"
#include "application_workspace_store.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <source_location>
#include <span>
#include <string>
#include <unordered_set>

namespace fsim::app::application_detail {

using WorkspaceCatalogs = std::vector<workspace::LibraryCatalog>;

/// A unit name compares as a VHDL identifier in VHDL and exactly otherwise.
[[nodiscard]] inline bool workspace_name_equal(const std::string_view left,
    const std::string_view right, const std::string_view language)
{
    return language == "vhdl" ? support::same_vhdl_identifier(left, right)
                              : left == right;
}

[[nodiscard]] inline library::VhdlIdentifierForm vhdl_identifier_form(
    const bool extended) noexcept
{
    return extended ? library::VhdlIdentifierForm::extended
                    : library::VhdlIdentifierForm::basic;
}

/// Whether a decoded unit name in `unit_form` is `expected_name` in
/// `expected_form`.
[[nodiscard]] inline bool vhdl_identifier_matches(
    const std::string_view unit_name,
    const library::VhdlIdentifierForm unit_form,
    const std::string_view expected_name,
    const library::VhdlIdentifierForm expected_form)
{
    return expected_form != library::VhdlIdentifierForm::unknown
        && unit_form == expected_form
        && support::same_vhdl_identifier(unit_name,
            unit_form == library::VhdlIdentifierForm::extended, expected_name,
            expected_form == library::VhdlIdentifierForm::extended);
}

bool workspace_error(diagnostic::Engine&, std::string,
    std::source_location where = std::source_location::current());
// The library name of every release's precompiled UVM library.
inline constexpr std::string_view uvm_library_name = "uvm";

// The catalog of the precompiled UVM library at `root` (uvm_library_root).
[[nodiscard]] std::optional<workspace::LibraryCatalog> uvm_library_catalog(
    const std::filesystem::path& root, std::string& error);

// Adds the catalog of the precompiled UVM library the objects of `catalogs`
// were compiled against (the release whose objects their dependencies on
// library uvm name by fingerprint); nothing when none depends on uvm.
void append_dependent_uvm_library_catalog(WorkspaceCatalogs& catalogs);

// With `library_names` (a VHDL compile's references, lowercase), only the
// catalogs of the libraries it names, the target's, and the libraries their
// artifacts depend on, transitively: a VHDL unit of another library is
// visible only through its library's name (IEEE 1076-2019 13.2), so no
// other catalog can contribute (deep dive F11).
[[nodiscard]] std::optional<WorkspaceCatalogs> workspace_catalogs(
    const workspace::Store&, const workspace::LibraryCatalog* target,
    diagnostic::Engine&,
    const std::unordered_set<std::string>* library_names = nullptr);
[[nodiscard]] std::vector<WorkspaceObjectSelection> workspace_object_selections(
    const workspace::Store&, const WorkspaceCatalogs&,
    std::string_view replacement_library, std::span<const std::string> replaced_sources,
    diagnostic::Engine&);
// The library units a compile's sources can name (REPLAN R2): every
// identifier of their token streams (VHDL lexed; Verilog/SystemVerilog
// preprocessed), lowercased, and every library a VHDL `L.all` names. A
// library unit is identified by its library and name (IEEE 1076-2019 13.1;
// IEEE 1800-2023 3.12, 33), so a unit no identifier names is not one the
// sources can denote.
struct CompileReferences {
    std::unordered_set<std::string> names;
    std::unordered_set<std::string> whole_libraries;
    // VHDL: a unit of a library other than the working library is visible
    // only through that library's logical name (IEEE 1076-2019 13.2), so
    // only libraries `names` holds (and the working library and STD) are
    // searched. SystemVerilog searches every library.
    bool libraries_by_name { };
};

// Leaves in `catalogs` the Hdl objects that own a unit `references` names
// in its library, or a unit of a library it names whole, and every object
// they depend on (artifact dependency records, transitively).
void narrow_to_referenced_objects(WorkspaceCatalogs& catalogs,
    const CompileReferences& references, std::string_view work_library);

// A catalog object written by an incompatible fsim build. Compile leaves
// it out of its environment; its own sources rebuild it.
struct OutdatedObject {
    std::string library;
    std::string id;
    std::filesystem::path path;
    std::string reason;
    std::vector<std::string> sources;
    std::vector<std::string> units;
};

/// The catalogs' Hdl objects that are outdated (checked only on a failed
/// load, so the common case reads no payload twice).
[[nodiscard]] std::vector<OutdatedObject> find_outdated_objects(
    const workspace::Store&, const WorkspaceCatalogs&);
/// Names the object and the source files to recompile. `skipped` makes it
/// a note about an object compile left out of its environment, otherwise
/// an error.
void report_outdated_object(diagnostic::Engine&, const OutdatedObject&, bool skipped);
bool validate_workspace_dependencies(const WorkspaceCatalogs&, diagnostic::Engine&);
/// One digest of the units an object depends on as its catalog record lists
/// them (library, unit identity, fingerprint; order-free), empty for none:
/// WorkspaceObjectSelection::dependency_digest.
[[nodiscard]] std::string catalog_dependency_digest(
    const workspace::ArtifactRecord& artifact);
/// The digest of a set of project bindings (fsim::bind) as compile records
/// it with its objects (workspace::ArtifactRecord::bindings_digest): the
/// payload checksum ("xxh64:" and sixteen hex digits) of the canonical form,
/// each binding's instance path exactly as written (so any edit of its
/// spelling, the case of a letter included, changes the digest and the
/// objects must be compiled again, FSIM-WS-004), target and resolver in that
/// order, the bindings sorted by those three fields, every text
/// length-prefixed and an absent target or resolver distinct from an empty
/// one. The empty set has a digest of its own.
[[nodiscard]] std::string workspace_bindings_digest(
    std::span<const project::Binding> bindings);
/// Whether name analysis of `units` of `design` reads the project bindings:
/// one of them holds a VHDL direct entity instantiation (IEEE 1076-2019
/// 11.7.1), whose label a binding may name; its entity aspect and box
/// defaults (6.5.6.2) are then decided from the bindings
/// (semantic::analyze_vhdl_names). No other construct reads them.
[[nodiscard]] bool vhdl_units_read_bindings(const semantic::CompiledDesign& design,
    std::span<const semantic::UnitId> units);
/// FSIM-WS-004: every Hdl object of `catalogs` whose analysis read project
/// bindings (a nonempty bindings digest) was compiled under `bindings`
/// (their workspace_bindings_digest). Reports each object compiled under
/// other bindings, naming the sources to recompile.
bool validate_workspace_bindings(const WorkspaceCatalogs& catalogs,
    std::span<const project::Binding> bindings, diagnostic::Engine& diagnostics);
[[nodiscard]] std::vector<workspace::UnitDependency> workspace_dependencies(
    const semantic::CompiledDesign&, std::span<const semantic::UnitId>,
    const WorkspaceCatalogs&);
bool resolve_workspace_tops(project::Config&, const WorkspaceCatalogs&,
    diagnostic::Engine&);

// Shared phase implementation preserves the AOT receipt path after managed
// object selection and transactional snapshot publication.
int elaborate_built_workspace(const cli::Invocation&, const project::Config&,
    std::optional<BuiltProject>, diagnostic::Engine&, std::ostream&);

} // namespace fsim::app::application_detail
