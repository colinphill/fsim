// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/elaboration/elaborator.hpp"
#include "../runtime/simir_process_program.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fsim::runtime::simir {
class RegionGraph;
}

namespace fsim::elaboration::detail {

struct RuntimeProcessProgramRow {
    std::uint32_t template_id { };
    runtime::simir::ProcessInstanceProgram instance;
};

struct RuntimeProcessProgramTable {
    std::vector<std::shared_ptr<const runtime::simir::ProcessProgramTemplate>>
        templates;
    std::vector<RuntimeProcessProgramRow> rows;
    /// Derived data, not part of the table's value: the design region graph
    /// last built over these rows and the signal-layout key it was built
    /// with (ElaboratedDesignProcessAccess::region_graph).
    mutable std::shared_ptr<const runtime::simir::RegionGraph> region_graph;
    mutable std::uint64_t region_graph_key { };
};

/// Mutable fresh-elaboration sink. It splits each incoming full process once
/// into the same immutable-template/instance-row representation used by
/// runtime artifacts, while the elaborator is still appending later IDs.
class RuntimeProcessProgramTableBuilder {
public:
    RuntimeProcessProgramTableBuilder();

    [[nodiscard]] std::size_t size() const noexcept;
    /// The returned view borrows a row and is invalidated by append, replace,
    /// or freeze. Callers must finish using it before mutating the builder.
    [[nodiscard]] runtime::simir::ProcessProgramView view(
        std::size_t process) const noexcept;
    [[nodiscard]] std::shared_ptr<const runtime::simir::ProcessProgramTemplate>
    intern_template(const runtime::simir::ProcessProgramView& process);
    void append(runtime::simir::Process process);
    void append(
        std::shared_ptr<const runtime::simir::ProcessProgramTemplate> common,
        runtime::simir::ProcessInstanceProgram instance);
    void replace(
        std::size_t process, runtime::simir::Process instance);
    // Replace a row with a program of a different shape, under its own
    // template.
    void rebuild(std::size_t process, runtime::simir::Process program);
    [[nodiscard]] std::shared_ptr<const RuntimeProcessProgramTable>
    freeze() && noexcept;

private:
    [[nodiscard]] std::uint32_t intern_table_template(
        std::shared_ptr<const runtime::simir::ProcessProgramTemplate> common);

    std::shared_ptr<RuntimeProcessProgramTable> table_;
    runtime::simir::ProcessProgramTemplatePool template_pool_;
    std::unordered_map<const runtime::simir::ProcessProgramTemplate*,
        std::uint32_t> template_ids_;
};

/// While alive on this thread, loading runtime state skips the trial
/// interpreter population that validates every process program. Only for a
/// caller that populates a real interpreter from the loaded design next,
/// which validates the same programs (simulation).
class DeferredProgramValidation {
public:
    DeferredProgramValidation() noexcept;
    ~DeferredProgramValidation();
    DeferredProgramValidation(const DeferredProgramValidation&) = delete;
    DeferredProgramValidation& operator=(const DeferredProgramValidation&) = delete;

    [[nodiscard]] static bool active() noexcept;

private:
    bool previous_ { };
};

/// Engine v4 static-kernel plan persistence: elaborate --aot stores the
/// plan beside the kernel's native code, and a later simulate of the same
/// artifact restores it instead of planning (which builds the region graph).
[[nodiscard]] std::string serialize_static_kernel_plan(
    const StaticKernelPlan& plan);
/// Null when `bytes` is not a plan for `design` (wrong format, or process,
/// signal or container references out of range).
[[nodiscard]] std::optional<StaticKernelPlan> restore_static_kernel_plan(
    const ElaboratedDesign& design, std::string_view bytes);
/// The planner's identity, for persisted plans' cache keys.
[[nodiscard]] std::string static_kernel_plan_identity();

/// While alive, an artifact restored on this thread is trusted: its
/// checksums and producing build already match, so derived state it carries
/// (the signal driver inventory) is adopted rather than re-derived and
/// cross-checked. FSIM_VERIFY_ARTIFACT=1 keeps the full checks.
class TrustedArtifactLoad {
public:
    TrustedArtifactLoad() noexcept;
    ~TrustedArtifactLoad();
    TrustedArtifactLoad(const TrustedArtifactLoad&) = delete;
    TrustedArtifactLoad& operator=(const TrustedArtifactLoad&) = delete;

    [[nodiscard]] static bool active() noexcept;
    /// True when FSIM_VERIFY_ARTIFACT=1 asks for every check, on any side.
    [[nodiscard]] static bool verify_requested() noexcept;

private:
    bool previous_ { };
};

/// While alive, a design restored on this thread resolves its hierarchy
/// paths against `table` (the artifact's canonical path table) instead of
/// building its own and remapping onto the canonical one afterwards.
/// adopted() reports whether that happened; when a path is absent from the
/// table the design builds its own, and the caller's remap reports it.
class CanonicalHierarchyPaths {
public:
    explicit CanonicalHierarchyPaths(
        const semantic::HierarchyPathTable& table) noexcept;
    ~CanonicalHierarchyPaths();
    CanonicalHierarchyPaths(const CanonicalHierarchyPaths&) = delete;
    CanonicalHierarchyPaths& operator=(const CanonicalHierarchyPaths&) = delete;

    [[nodiscard]] bool adopted() const noexcept { return adopted_; }

    [[nodiscard]] static CanonicalHierarchyPaths* active() noexcept;
    [[nodiscard]] const semantic::HierarchyPathTable& table() const noexcept
    {
        return table_;
    }
    void mark_adopted() noexcept { adopted_ = true; }

private:
    const semantic::HierarchyPathTable& table_;
    CanonicalHierarchyPaths* previous_ { };
    bool adopted_ { };
};

/// Private bridge between the artifact decoder and ElaboratedDesign's
/// row-backed runtime representation. This type is not part of the public
/// elaboration API.
class ElaboratedDesignProcessAccess {
public:
    [[nodiscard]] static std::optional<ElaboratedDesign> from_state(
        ElaboratedDesignState state,
        std::shared_ptr<const RuntimeProcessProgramTable> rows,
        bool require_driver_inventory = false);

    /// Copy non-process runtime metadata without materializing a row-backed
    /// design. Process rows are returned separately by process_table().
    [[nodiscard]] static ElaboratedDesignState artifact_state(
        const ElaboratedDesign& design);

    /// Consuming counterpart of artifact_state(): moves the runtime vectors
    /// out of `design` instead of copying them and releases the design's
    /// reference to its row table. Obtain process_table() first; the design
    /// must not be used afterwards except to destroy it.
    [[nodiscard]] static ElaboratedDesignState take_artifact_state(
        ElaboratedDesign&& design);

    /// Return the stable owner for published row views. Consumers retaining
    /// ProcessProgramViews must retain this owner too; the public processes()
    /// facade can detach the design's own row-table pointer.
    [[nodiscard]] static std::shared_ptr<const RuntimeProcessProgramTable>
    process_table(const ElaboratedDesign& design) noexcept;

    [[nodiscard]] static std::size_t process_count(
        const ElaboratedDesign& design) noexcept;

    /// Builder-backed views borrow row storage and must not cross an append,
    /// replacement, or finalize operation. Published table views are stable.
    [[nodiscard]] static runtime::simir::ProcessProgramView process_view(
        const ElaboratedDesign& design,
        std::size_t process) noexcept;

    [[nodiscard]] static bool row_backed(
        const ElaboratedDesign& design) noexcept;

    /// The occurrence table of a freshly elaborated design (gate BE H5:
    /// the design IR publishes its scopes); empty for a loaded design.
    [[nodiscard]] static const OccurrenceTable& occurrences(
        const ElaboratedDesign& design) noexcept
    {
        return design.occurrences_;
    }
    /// The signals of declarations by (occurrence, declaration, role).
    [[nodiscard]] static const auto& declaration_signals(
        const ElaboratedDesign& design) noexcept
    {
        return design.declaration_signals_;
    }
    /// The strings and containers of declarations, likewise.
    [[nodiscard]] static const auto& declaration_strings(
        const ElaboratedDesign& design) noexcept
    {
        return design.declaration_strings_;
    }
    [[nodiscard]] static const auto& declaration_containers(
        const ElaboratedDesign& design) noexcept
    {
        return design.declaration_containers_;
    }
    /// Move the occurrence table, the declaration-keyed storage, the owners
    /// and the alias name sets (none of them in the saved state) to a design
    /// rebuilt from
    /// `from`'s state, which keeps its object ids (gate BE H5).
    static void move_occurrence_tables(
        ElaboratedDesign& from, ElaboratedDesign& to) noexcept
    {
        to.occurrences_ = std::move(from.occurrences_);
        to.declaration_signals_ = std::move(from.declaration_signals_);
        to.declaration_strings_ = std::move(from.declaration_strings_);
        to.declaration_containers_ = std::move(from.declaration_containers_);
        to.signal_owners_ = std::move(from.signal_owners_);
        to.string_owners_ = std::move(from.string_owners_);
        to.container_owners_ = std::move(from.container_owners_);
        to.alias_owners_ = std::move(from.alias_owners_);
        to.specialization_occurrences_
            = std::move(from.specialization_occurrences_);
        to.systemc_instance_occurrences_
            = std::move(from.systemc_instance_occurrences_);
        to.process_owners_ = std::move(from.process_owners_);
        to.systemc_object_owners_ = std::move(from.systemc_object_owners_);
        to.param_assign_occurrences_
            = std::move(from.param_assign_occurrences_);
        to.process_assertion_controls_
            = std::move(from.process_assertion_controls_);
        to.vhdl_shared_heap_storage_
            = std::move(from.vhdl_shared_heap_storage_);
        // Which names are lookup or storage names, not hierarchical ones:
        // not in the saved state either.
        to.storage_alias_paths_ = std::move(from.storage_alias_paths_);
        to.root_relative_alias_paths_
            = std::move(from.root_relative_alias_paths_);
    }
    /// Release the occurrence table and the declaration-keyed storage once
    /// the design IR is built: no later phase reads them.
    static void release_occurrence_tables(ElaboratedDesign& design) noexcept
    {
        design.occurrences_ = OccurrenceTable { };
        design.declaration_signals_.clear();
        design.declaration_strings_.clear();
        design.declaration_containers_.clear();
        design.signal_owners_ = { };
        design.string_owners_ = { };
        design.container_owners_ = { };
        design.alias_owners_ = { };
        design.specialization_occurrences_ = { };
        design.systemc_instance_occurrences_ = { };
        design.process_owners_ = { };
        design.systemc_object_owners_ = { };
        design.param_assign_occurrences_ = { };
        design.process_assertion_controls_ = { };
        design.vhdl_shared_heap_storage_ = { };
    }
    /// The occurrence each object was made in (gate BE H5), by object id;
    /// shorter than the object table when the last objects have none.
    [[nodiscard]] static const std::vector<OccurrenceId>& signal_owners(
        const ElaboratedDesign& design) noexcept
    {
        return design.signal_owners_;
    }
    [[nodiscard]] static const std::vector<OccurrenceId>& string_owners(
        const ElaboratedDesign& design) noexcept
    {
        return design.string_owners_;
    }
    [[nodiscard]] static const std::vector<OccurrenceId>& container_owners(
        const ElaboratedDesign& design) noexcept
    {
        return design.container_owners_;
    }
    [[nodiscard]] static const std::unordered_map<std::string, OccurrenceId>&
    alias_owners(const ElaboratedDesign& design) noexcept
    {
        return design.alias_owners_;
    }
    /// The occurrence each process belongs to (gate BE H5), by process
    /// index; shorter than the process table when the last have none.
    [[nodiscard]] static const std::vector<OccurrenceId>& process_owners(
        const ElaboratedDesign& design) noexcept
    {
        return design.process_owners_;
    }
    /// The SystemC instance occurrence each named SystemC object was made
    /// in (a module: its own), by its index (gate BE H5).
    [[nodiscard]] static const std::vector<OccurrenceId>&
    systemc_object_owners(const ElaboratedDesign& design) noexcept
    {
        return design.systemc_object_owners_;
    }
    /// The occurrence of each SystemC instance (gate BE H5), by its
    /// position in systemc_instances().
    [[nodiscard]] static const std::vector<OccurrenceId>&
    systemc_instance_occurrences(const ElaboratedDesign& design) noexcept
    {
        return design.systemc_instance_occurrences_;
    }
    /// The scopes of each specialization's VPI parameter assignments, by
    /// specialization id (gate BE H5).
    [[nodiscard]] static const std::vector<std::vector<ParamAssignOccurrences>>&
    param_assign_occurrences(const ElaboratedDesign& design) noexcept
    {
        return design.param_assign_occurrences_;
    }
    /// The assertion controls of each process that has any, by process
    /// index (gate BE R5).
    [[nodiscard]] static const std::unordered_map<std::uint32_t,
        ProcessAssertionControls>&
    process_assertion_controls(const ElaboratedDesign& design) noexcept
    {
        return design.process_assertion_controls_;
    }
    [[nodiscard]] static const std::vector<OccurrenceId>&
    specialization_occurrences(const ElaboratedDesign& design) noexcept
    {
        return design.specialization_occurrences_;
    }
    [[nodiscard]] static std::optional<OccurrenceId> owner_of(
        const std::vector<OccurrenceId>& owners, const std::size_t object)
    {
        return ElaboratedDesign::owner_of(owners, object);
    }

    /// The region graph over every process with complete accesses, as the
    /// driver inventory and the static-kernel planner use it. A row-backed
    /// design caches it on its row table, keyed by the signal and container
    /// layout, so a loaded design builds it once.
    [[nodiscard]] static std::shared_ptr<const runtime::simir::RegionGraph>
    region_graph(const ElaboratedDesign& design);

    /// Releases the cached region graph once its last consumer is done; the
    /// next region_graph() call rebuilds the same graph.
    static void drop_region_graph(const ElaboratedDesign& design) noexcept;

    /// The signal and container layout key the cached region graph is
    /// stored under (everything besides the rows that the graph reads).
    [[nodiscard]] static std::uint64_t region_graph_key(
        const ElaboratedDesign& design);

    /// Caches `graph`, built for a design whose rows and layout `design`
    /// restores (elaborate --aot hands the elaborated design's graph to its
    /// reload), when `design` is row-backed and its layout key is `key`.
    static void adopt_region_graph(const ElaboratedDesign& design,
        std::shared_ptr<const runtime::simir::RegionGraph> graph,
        std::uint64_t key);
};

} // namespace fsim::elaboration::detail
