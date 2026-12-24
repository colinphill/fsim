// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "fsim/app/application.hpp"
#include "fsim/app/built_project.hpp"


#include "fsim/compiler/object_cache.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/frontend/coverage_persistence.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/frontend/preprocessor.hpp"
#include "fsim/library/source_mapping.hpp"
#include "fsim/semantic/compiled_design_linker.hpp"
#include "fsim/runtime/class_randomize.hpp"
#include "fsim/runtime/constraint_solver.hpp"
#include "fsim/runtime/vcd_writer.hpp"
#include "fsim/systemc/hierarchy.hpp"
#include "fsim/systemc/plugin_compiler.hpp"

#include <new>
#include <stdexcept>
#include <functional>
#include <array>
#include <atomic>
#include <cctype>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <unordered_map>
#include <memory>
#include <optional>
#include <unordered_set>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::runtime {
class FstWriter;
}

namespace fsim::semantic {
struct CompiledLinkResult;
}

namespace fsim::app::application_detail {

namespace systemverilog_hir_detail {
class SystemVerilogHirBuilder;
}

enum class BinaryPayloadReadFailure {
    none,
    open,
    size,
    read,
};

struct BinaryPayloadReadResult {
    std::optional<std::string> bytes;
    BinaryPayloadReadFailure failure { BinaryPayloadReadFailure::none };
    bool budget_exceeded { };
};

[[nodiscard]] BinaryPayloadReadResult read_binary_payload(
    const std::filesystem::path& path,
    std::optional<std::uintmax_t> maximum_bytes = std::nullopt);

class VhdlPslExecution {
public:
    VhdlPslExecution(
        const semantic::vhdl::Hir& hir,
        const semantic::Model& semantics,
        const semantic::design::DesignIr& design_ir);
    ~VhdlPslExecution();
    VhdlPslExecution(const VhdlPslExecution&) = delete;
    VhdlPslExecution& operator=(const VhdlPslExecution&) = delete;

    /// A VhdlPslSample run by `process`, a synthesized PSL sampling process
    /// (gate BD2 F-K-V123): a tick of its sampling group (IEEE 1850-2010
    /// 5.3), or an async_abort condition (6.2.1.5.1).
    void sample(runtime::simir::ProcessId process,
        const runtime::simir::VhdlPslSample& operation,
        std::span<const bool> leaves, std::span<const std::string> reports,
        runtime::SimulationTick time, std::uint64_t delta);
    void finish(runtime::SimulationTick time, std::uint64_t delta);
    /// The design has PSL directives to evaluate.
    [[nodiscard]] bool active() const noexcept;
    [[nodiscard]] const std::vector<runtime::VhdlPslAttemptSnapshot>&
    attempts() const noexcept;
    /// The source span of the directive an attempt's stable source identity
    /// names.
    [[nodiscard]] std::optional<semantic::SourceSpanId> directive_source(
        std::uint32_t source_identity) const;
    [[nodiscard]] std::vector<ConcurrentAssertionCoverage> coverage() const;
    [[nodiscard]] bool apply_api(
        runtime::simir::VhdlPslApiKind kind,
        std::optional<bool> enable = std::nullopt);
    void set_completion_hook(runtime::VhdlPslCompletionHook hook);
    /// The run state (IEEE 1076-2019 20.7-20.9): the attempts, the report
    /// Strings of the latest tick of each group, the coverage counts and the
    /// directive controls (section app.vhdl_psl).
    void run_state_io(runtime::RunStateArchive& archive);
    /// Returns to the state before the first tick.
    void clear_run_state();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

[[nodiscard]] std::unique_ptr<runtime::VhdlVhpiObjectRegistry>
make_vhdl_debug_registry(const BuiltProject& project);

struct SystemVerilogVpiDriverBinding {
    fsim_vpi_handle_v1 handle { };
    runtime::simir::ProcessId process { };
    std::optional<runtime::SystemVerilogVpiDriveStrength> strength;
};

// A published unpacked array whose word count follows the live container: a
// dynamic array or a queue grows and shrinks at run time, and its words
// are created and released to match (IEEE 1800-2023 7.5, 7.10, 37.17).
struct SystemVerilogVpiLiveMemory {
    fsim_vpi_handle_v1 memory { };
    std::string path;
    runtime::SystemVerilogVpiTypeInfo word_type;
    std::vector<fsim_vpi_handle_v1> words;
    // The names of the words of an associative array, by position: its index
    // keys (IEEE 1800-2023 37.17); empty for other memories.
    std::vector<std::string> word_names;
};

// Objects created on first access beneath their parent (a lookup below it
// or an iteration of its children), not when the design is published; the
// registry counts them as live children of the parent meanwhile. They are
// the words of a fixed memory without element signals, the anonymous
// processes of a scope, the drivers of an object, and the generate scopes
// that hold no published object.
struct SystemVerilogVpiDeferredMemory {
    runtime::simir::ContainerObjectId container { };
    std::string path;
    runtime::simir::ContainerType type;
    runtime::SystemVerilogVpiTypeInfo word_type;
    bool net_array { };
    runtime::SystemVerilogScalarKind scalar_kind { };
    runtime::SystemVerilogVpiValueCategory category { };
    // The place reserved for the first word; word n takes the place after
    // n others, so the words keep index order whenever they are created.
    std::uint64_t first_ordinal { };
    std::size_t word_count { };
    // The words created on their own, by ordinal.
    std::unordered_set<std::size_t> created;
};

struct SystemVerilogVpiDeferredProcess {
    // Index into the design's process occurrences.
    std::uint32_t process { };
    std::string name;
    std::string path;
    // The name is the generated `$process_<index>`, not a source name.
    bool synthesized_name { };
};

// A generate block occurrence that holds no published object, created
// beneath its nearest published ancestor from the segment of its recorded
// path at `offset` on, with its processes, parameters, genvar and array.
struct SystemVerilogVpiDeferredGenerateScope {
    // Indices into the design's specializations and their recorded scopes.
    std::uint32_t specialization { };
    std::uint32_t scope { };
    std::uint32_t offset { };
    // The place reserved for the scope; its parameters follow it.
    std::uint64_t ordinal { };
    // Index into the SystemVerilog units, for the genvar; none when the
    // instance's unit has no generate regions.
    std::optional<std::uint32_t> unit;
    // The scope's processes, created with it.
    std::vector<SystemVerilogVpiDeferredProcess> processes;
    // The block scopes of its processes were published with the scope,
    // for the variables declared in them; only its clocking blocks wait.
    bool block_scopes_published { };
};

struct SystemVerilogVpiDeferredChildren {
    std::optional<SystemVerilogVpiDeferredMemory> memory;
    std::vector<SystemVerilogVpiDeferredProcess> processes;
    // Indices into the design's drivers.
    std::vector<std::uint32_t> drivers;
    std::vector<SystemVerilogVpiDeferredGenerateScope> generate_scopes;
};

struct SystemVerilogVpiMaterializedChildren {
    std::vector<std::pair<fsim_vpi_handle_v1, std::size_t>> words;
    std::vector<std::pair<runtime::simir::SignalId,
        SystemVerilogVpiDriverBinding>>
        drivers;
};

struct SystemVerilogVpiPublishedDesign {
    std::unique_ptr<runtime::SystemVerilogVpiObjectRegistry> registry;
    std::map<runtime::simir::SignalId, std::vector<fsim_vpi_handle_v1>>
        signals;
    std::map<fsim_vpi_handle_v1, runtime::simir::SignalId> handles;
    std::map<runtime::simir::SignalId,
        std::vector<SystemVerilogVpiDriverBinding>>
        drivers;
    std::map<runtime::simir::SignalId, std::vector<fsim_vpi_handle_v1>> events;
    // SystemVerilog string variables and string ports, by handle (IEEE
    // 1800-2023 37.17 vpiStringVar).
    std::map<fsim_vpi_handle_v1, runtime::simir::StringObjectId>
        string_handles;
    // The variable, net, array or string object published for a HIR
    // declaration in an instance (its path), so a name the elaborator
    // resolved reaches its object by identity (IEEE 1800-2023 38.3.3).
    std::map<std::pair<std::string, std::uint32_t>, fsim_vpi_handle_v1>
        declaration_objects;
    // The design process occurrence (its index) each concurrent assertion
    // object was published for (IEEE 1800-2023 37.49).
    std::map<fsim_vpi_handle_v1, std::uint32_t> assertion_occurrences;
    std::map<runtime::simir::SignalId, runtime::SystemVerilogScalarKind>
        scalar_kinds;
    std::map<runtime::simir::SignalId,
        runtime::SystemVerilogVpiValueCategory>
        categories;
    std::map<runtime::simir::ContainerObjectId,
        std::vector<std::pair<fsim_vpi_handle_v1, std::size_t>>>
        container_words;
    std::set<fsim_vpi_handle_v1> read_only_container_words;
    std::map<fsim_vpi_handle_v1,
        std::pair<runtime::simir::ContainerObjectId, std::size_t>>
        word_handles;
    std::map<runtime::simir::ContainerObjectId,
        runtime::SystemVerilogScalarKind>
        container_scalar_kinds;
    std::map<runtime::simir::ContainerObjectId,
        runtime::SystemVerilogVpiValueCategory>
        container_categories;
    std::map<runtime::simir::ContainerObjectId, SystemVerilogVpiLiveMemory>
        live_memories;
    std::unordered_map<fsim_vpi_handle_v1, SystemVerilogVpiDeferredChildren>
        deferred;
    std::vector<runtime::SystemVerilogVpiPort> ports;
};

// The word of a live memory at `ordinal`, created under its memory with the
// word name `[ordinal]`, or for an associative array the name its index key
// gives (`[5]`, `["k"]`).
[[nodiscard]] fsim_vpi_handle_v1 create_systemverilog_vpi_live_word(
    runtime::SystemVerilogVpiObjectRegistry& registry,
    const SystemVerilogVpiLiveMemory& memory, std::size_t ordinal);

// The word names of an associative array's entries in key order: the
// decimal index (`[5]`) or the quoted string key (`["k"]`), IEEE 1800-2023
// 37.17. Empty for any other container.
[[nodiscard]] std::vector<std::string> systemverilog_vpi_associative_word_names(
    const runtime::simir::ContainerValue& value);

// The ordinal of the word of a fixed memory that `name` begins with: its
// canonical selections (`[5]`, `[1][-2]`) and nothing, or a member or bit
// select after them; none when the name selects no word.
[[nodiscard]] std::optional<std::size_t> systemverilog_vpi_memory_word_ordinal(
    const runtime::simir::ContainerType& type, std::string_view name);

// The name of the word of a fixed memory at `ordinal`: its selections
// (`[5]`, `[1][-2]`).
[[nodiscard]] std::string systemverilog_vpi_memory_word_name(
    const runtime::simir::ContainerType& type, std::size_t ordinal);

// Create the word of a deferred memory at `ordinal`, bound to its live
// value.
[[nodiscard]] fsim_vpi_handle_v1 create_systemverilog_vpi_memory_word(
    runtime::SystemVerilogVpiObjectRegistry& registry,
    const SystemVerilogVpiDeferredMemory& memory, fsim_vpi_handle_v1 parent,
    std::size_t ordinal);

// The first Verilog or SystemVerilog semantic unit of each `library::name`
// (gate BD2 E1: made once per VPI design or simulation, passed to the
// provenance helpers).
struct VpiUnitIdentityIndex {
    std::unordered_map<std::string, const semantic::Unit*> by_identity;
};

[[nodiscard]] VpiUnitIdentityIndex make_vpi_unit_identity_index(
    const semantic::Model& semantics);

// Create the deferred children of `parent` with their current values: the
// words first, then the processes, then the drivers, the order the design
// publication would have created them in, then the generate scopes.
[[nodiscard]] SystemVerilogVpiMaterializedChildren
materialize_systemverilog_vpi_children(
    runtime::SystemVerilogVpiObjectRegistry& registry,
    const BuiltProject& project,
    const VpiUnitIdentityIndex& unit_identities,
    const runtime::simir::Interpreter& interpreter,
    fsim_vpi_handle_v1 parent,
    const SystemVerilogVpiDeferredChildren& deferred);

// The stored VPI value of one element of a container value: a string, or
// packed bits under the container's scalar profile.
[[nodiscard]] runtime::SystemVerilogVpiStoredValue
systemverilog_vpi_container_word_value(
    const runtime::simir::ContainerValue& value, std::size_t ordinal,
    runtime::SystemVerilogScalarKind scalar_kind,
    runtime::SystemVerilogVpiValueCategory category);

[[nodiscard]] SystemVerilogVpiPublishedDesign
make_systemverilog_vpi_design(
    const BuiltProject& project,
    const runtime::simir::Interpreter& interpreter);

// The value of a recorded class parameter (its canonical identity, as the
// elaborator recorded it in vpi_class_parameters) and whether it is signed;
// none when the identity does not decode (IEEE 1800-2023 37.28).
[[nodiscard]] std::optional<std::pair<runtime::SystemVerilogVpiStoredValue, bool>>
decode_recorded_vpi_class_parameter(const semantic::sv::Hir& hir,
    const std::string& name, const std::string& identity,
    semantic::DeclarationId declaration_id,
    const runtime::SystemVerilogVpiTypespec* typespec);

[[nodiscard]] std::unique_ptr<runtime::SystemVerilogVpiObjectRegistry>
make_empty_systemverilog_vpi_registry();

// The name an object of identifier `name` is published under: an escaped
// identifier keeps its backslash and closing space (IEEE 1800-2023 5.6.1),
// and a name holding a period or white space is written as one.
[[nodiscard]] std::string systemverilog_vpi_identifier(std::string_view name);

[[nodiscard]] runtime::SystemVerilogVpiTimeProfile
systemverilog_vpi_time_profile(std::string_view resolution);

[[nodiscard]] runtime::SystemVerilogVpiStoredValue
systemverilog_vpi_signal_value(
    runtime::PackedLogic4 value,
    runtime::SystemVerilogScalarKind scalar_kind,
    runtime::SystemVerilogVpiValueCategory category);

[[nodiscard]] runtime::PackedLogic4 systemverilog_vpi_packed_value(
    const runtime::SystemVerilogVpiStoredValue& value,
    runtime::SystemVerilogScalarKind scalar_kind,
    runtime::SystemVerilogVpiValueCategory category);

[[nodiscard]] std::string_view report_severity_name(
    const runtime::simir::AssertionSeverity severity) noexcept;

using runtime::PackedLogic4;
using runtime::SimulationTick;
using runtime::simir::SignalId;

[[nodiscard]] runtime::SystemVerilogClassPropertyDescriptor
class_property_descriptor(
    const semantic::sv::SpecializedClassProperty& property,
    const semantic::sv::Hir& hir,
    bool qualified_name = false,
    const std::unordered_map<std::string, runtime::simir::ContainerType>*
        container_types = nullptr);

[[nodiscard]] std::uint64_t entropy_seed();

// `compiled_sources` are the files of compiled library declarations the
// parse read again (a package's sequences and properties), recorded with the
// identities the library gives them.
[[nodiscard]] semantic::Model build_semantic_model(
    const frontend::ParsedDesign& parsed,
    std::span<const CheckedSource> hdl_sources,
    std::span<const CheckedSource> systemc_sources,
    std::span<const CheckedSource> standard_sources,
    std::span<const semantic::SourceFile> compiled_sources = {});

[[nodiscard]] semantic::SourceSpanId intern_semantic_span(
    semantic::Model& model,
    const frontend::SourceSpan& source);

// A table reserve that is a sizing hint (analysis plan C2): capacity never
// written to stays out of the working set on every platform, but a platform
// without overcommit (Windows, or Linux with strict overcommit or a ulimit)
// commits it, and may refuse it. A refused reserve leaves the table to grow
// as it did before (audit R12-2).
template <typename Table>
void reserve_hint(Table& table, const std::size_t count) noexcept
{
    try {
        table.reserve(count);
    } catch (const std::bad_alloc&) {
    } catch (const std::length_error&) {
    }
}

[[nodiscard]] semantic::vhdl::Hir build_vhdl_hir(
    const frontend::ParsedDesign& parsed,
    semantic::Model& semantics);

// The check pipeline's form (analysis plan step C1): each VHDL unit's syntax
// tree is released as soon as its executable HIR is complete, so the trees
// shrink while the HIR grows instead of both peaking together. Nothing reads
// a VHDL unit's syntax after that (the SystemVerilog builders skip it by its
// language, which the released unit keeps with its kind and names).
[[nodiscard]] semantic::vhdl::Hir build_vhdl_hir_releasing_syntax(
    frontend::ParsedDesign& parsed,
    semantic::Model& semantics);

// The mode views and view-based interfaces of `units` (IEEE 1076-2019
// 6.5.2), composed on the names analysis stored: run after
// semantic::analyze_vhdl_names (gate BD2 K3).
void compose_vhdl_mode_views(semantic::CompiledDesign& design,
    std::span<const semantic::UnitId> units);

bool validate_vhdl_mode_view_hir(
    const semantic::vhdl::Hir& hir,
    diagnostic::Engine& diagnostics);

// With `release`, the VHDL units of `parsed` (the same design) are released
// one by one as their executable HIR is complete.
void complete_vhdl_executable_hir(
    const frontend::ParsedDesign& parsed,
    semantic::Model& semantics,
    semantic::vhdl::Hir& hir,
    frontend::ParsedDesign* release = nullptr);

[[nodiscard]] semantic::sv::Hir build_systemverilog_hir(
    const frontend::ParsedDesign& parsed,
    semantic::Model& semantics);

/// Non-owning functional-coverage inventory over the compiled SystemVerilog
/// HIR. Declarations remain owned by their unit or class and mutable instance
/// state remains owned by Hir; the inventory only supplies deterministic
/// dispatch for application/runtime consumers.
struct SystemVerilogCoverageHirInventory {
    std::vector<const semantic::sv::CovergroupDeclaration*> declarations;
    std::span<const semantic::sv::CovergroupInstance> instances;
};

[[nodiscard]] SystemVerilogCoverageHirInventory
systemverilog_coverage_hir_inventory(
    const semantic::sv::Hir& hir);

[[nodiscard]] const semantic::sv::CovergroupDeclaration*
find_systemverilog_covergroup_declaration(
    const SystemVerilogCoverageHirInventory& inventory,
    std::string_view canonical_identity) noexcept;

[[nodiscard]] const semantic::sv::CovergroupInstance*
find_systemverilog_covergroup_instance(
    const SystemVerilogCoverageHirInventory& inventory,
    std::string_view runtime_identity) noexcept;

/// The coverage state a design starts with. A compiled covergroup instance
/// that `occurrences` copies is replaced by its copies, one per occurrence
/// of its module, interface or program (IEEE 1800-2023 19.4).
[[nodiscard]] runtime::SystemVerilogCoverageState
make_systemverilog_coverage_state(
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics,
    std::span<const elaboration::SystemVerilogCovergroupOccurrence>
        occurrences = { });

/// The instance options `state` holds for the covergroup instance whose
/// runtime identity is `identity`; none for an instance it does not have.
[[nodiscard]] frontend::SystemVerilogCovergroupInstanceOptions*
systemverilog_covergroup_option_state(
    runtime::SystemVerilogCoverageState& state, std::string_view identity);
[[nodiscard]] const frontend::SystemVerilogCovergroupInstanceOptions*
systemverilog_covergroup_option_state(
    const runtime::SystemVerilogCoverageState& state,
    std::string_view identity);

[[nodiscard]] frontend::SystemVerilogCovergroupDeclaration
project_systemverilog_covergroup_declaration(
    const semantic::sv::CovergroupDeclaration& declaration,
    const semantic::Model& semantics);

[[nodiscard]] frontend::SystemVerilogCovergroupInstance
project_systemverilog_covergroup_instance(
    const semantic::sv::CovergroupInstance& instance,
    const semantic::Model& semantics);

[[nodiscard]] frontend::SystemVerilogCoverageState
project_systemverilog_coverage_state(
    const runtime::SystemVerilogCoverageState& state,
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics);

/// The identity of the type a covergroup of a class is in one specialization
/// of the class (IEEE 1800-2023 8.25); the covergroup's own outside a
/// parameterized class.
[[nodiscard]] std::string systemverilog_covergroup_type_identity(
    const std::string& definition, const std::string& class_specialization);

/// Adds that type, with its definition's type options, to `state`; false when
/// the design has no covergroup `definition`.
[[nodiscard]] bool add_systemverilog_covergroup_type(
    runtime::SystemVerilogCoverageState& state,
    const std::string& definition, const std::string& class_specialization,
    const SystemVerilogCoverageHirInventory& inventory,
    const semantic::Model& semantics);

/// What `new` of a class's covergroup (IEEE 1800-2023 19.4) makes an object
/// from: the compiled instance and the options its definition gives.
struct SystemVerilogCovergroupObjectTemplate {
    const semantic::sv::CovergroupInstance* instance { };
    frontend::SystemVerilogCovergroupInstanceOptions options;
};
/// The templates of a design, by the covergroup's declaration.
using SystemVerilogCovergroupObjectTemplates
    = std::unordered_map<const semantic::sv::CovergroupDeclaration*,
        SystemVerilogCovergroupObjectTemplate>;
[[nodiscard]] SystemVerilogCovergroupObjectTemplates
systemverilog_covergroup_object_templates(
    const SystemVerilogCoverageHirInventory& inventory,
    const semantic::Model& semantics);
/// Adds the next object of `made_from` to `state`, as its last instance.
void add_systemverilog_covergroup_object(
    runtime::SystemVerilogCoverageState& state,
    const SystemVerilogCovergroupObjectTemplate& made_from,
    const std::string& type);

[[nodiscard]] bool restore_systemverilog_coverage_state(
    runtime::SystemVerilogCoverageState& destination,
    const runtime::SystemVerilogCoverageState& source,
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics,
    std::string& error);

void refresh_systemverilog_coverage_reports(
    runtime::SystemVerilogCoverageState& state,
    const semantic::sv::Hir& hir,
    const semantic::Model& semantics);

[[nodiscard]] bool merge_systemverilog_coverage_state(
    runtime::SystemVerilogCoverageState& destination,
    const runtime::SystemVerilogCoverageState& source,
    const semantic::sv::Hir& hir,
    semantic::Model& semantics,
    std::string& error);

[[nodiscard]] runtime::SystemVerilogConstraintVariableProfile
systemverilog_constraint_profile(
    const semantic::sv::ConstraintBinding& binding);

[[nodiscard]] std::optional<runtime::SystemVerilogConstraintExpression>
lower_systemverilog_constraint_expression(
    const semantic::sv::ConstraintExpression& expression,
    std::string_view specialization_identity,
    const std::map<std::string,
        runtime::SystemVerilogConstraintVariableId>& variables,
    std::vector<runtime::SystemVerilogConstraintVariableId>& dependencies,
    std::string& error,
    const std::map<std::string, std::vector<runtime::SystemVerilogConstraintVariableId>>& container_variables = { });

[[nodiscard]] std::optional<runtime::SystemVerilogConstraintDistribution>
lower_systemverilog_constraint_distribution(
    const semantic::sv::ConstraintExpression& expression,
    std::string_view specialization_identity,
    const std::map<std::string,
        runtime::SystemVerilogConstraintVariableId>& variables,
    std::span<const runtime::SystemVerilogConstraintVariable>
        solver_variables,
    std::string canonical_identity,
    std::string& error);

[[nodiscard]] std::optional<std::vector<std::pair<
    runtime::SystemVerilogConstraintVariableId,
    runtime::SystemVerilogConstraintVariableId>>>
lower_systemverilog_solve_before(
    const semantic::sv::ConstraintExpression& expression,
    std::string_view specialization_identity,
    const std::map<std::string,
        runtime::SystemVerilogConstraintVariableId>& variables,
    std::string& error);

void configure_systemverilog_class_constraints(
    runtime::SystemVerilogConstraintSolver& solver,
    const runtime::SystemVerilogClassRandomizeVariables& variables,
    const semantic::sv::Hir& hir,
    const semantic::sv::ClassSpecialization& specialization,
    const std::function<bool(std::string_view)>& constraint_enabled = { },
    std::string_view identity_prefix = { },
    const std::map<std::string, std::string, std::less<>>& string_state = { },
    const std::map<std::string, std::string, std::less<>>&
        instance_parameters = { });

void configure_systemverilog_randomize_selection(
    runtime::SystemVerilogClassRandomizeRequest& request,
    std::span<const std::string> selected_names, bool no_properties);


[[nodiscard]] runtime::PackedLogic4
invoke_systemverilog_randomization_mode(
    runtime::SystemVerilogClassHeap& heap,
    runtime::SystemVerilogClassHandle handle,
    bool random_mode,
    std::string_view target,
    std::span<const runtime::PackedLogic4> actuals);

void complete_systemverilog_executable_hir(
    const frontend::ParsedDesign& parsed,
    semantic::Model& semantics,
    semantic::sv::Hir& hir,
    systemverilog_hir_detail::SystemVerilogHirBuilder& type_builder);

/// Owned, sorted runtime path snapshots for one DesignIR build and validation
/// pass. Consumers borrow these views while the elaborated design is immutable.
struct RuntimePathViews {
    std::vector<std::pair<std::string, runtime::simir::SignalId>>
        signal_paths;
    std::vector<std::pair<std::string, runtime::simir::StringObjectId>>
        string_paths;
    std::vector<std::pair<
        std::string, runtime::simir::ContainerObjectId>>
        container_paths;
};

[[nodiscard]] RuntimePathViews make_runtime_path_views(
    const elaboration::ElaboratedDesign& elaborated);

[[nodiscard]] semantic::design::DesignIr build_design_ir(
    CheckedProject& checked,
    const elaboration::ElaboratedDesign& elaborated,
    const RuntimePathViews& runtime_paths);

[[nodiscard]] bool design_object_is_signal_bearing(
    const semantic::design::Object& object) noexcept;

// The declarations of an unnamed block that declares items, or of a block
// within one (IEEE 1800-2023 6.21, 9.3.5): they have no hierarchical name.
// The design IR marks their objects (Object::no_hierarchical_name) so no
// trace scope, debugger name table or name lookup lists them. A procedure
// whose statement is an unnamed begin-end declares into the process's
// scope (37.44).
class UnnamedScopeDeclarations final {
public:
    UnnamedScopeDeclarations(
        const semantic::sv::Hir& hir, const semantic::Model& model);
    [[nodiscard]] bool contains(
        std::optional<semantic::DeclarationId> declaration) const;

private:
    const semantic::sv::Hir* hir_ { };
    const semantic::Model* model_ { };
    std::unordered_set<std::uint32_t> scopes_;
};

[[nodiscard]] bool valid_runtime_projection(
    const semantic::design::DesignIr& design,
    const elaboration::ElaboratedDesign& runtime,
    const RuntimePathViews& runtime_paths);

[[nodiscard]] bool valid_runtime_projection(
    const semantic::design::DesignIr& design,
    const elaboration::ElaboratedDesign& runtime);

class SystemCProcessExecutor final
    : public runtime::simir::ProcessExecutor {
public:
    // `boundary_inputs`: the process's elaborated static sensitivity, which
    // a wait for boundary input or native activity waits on.
    SystemCProcessExecutor(
        std::shared_ptr<systemc::HierarchyRegistry> hierarchy,
        const std::uint64_t process,
        std::vector<runtime::simir::Sensitivity> boundary_inputs);

    [[nodiscard]] runtime::simir::ProcessResumeResult resume(
        runtime::simir::ProcessExecutionContext& context,
        runtime::simir::InstructionIndex) override;

private:
    std::shared_ptr<systemc::HierarchyRegistry> hierarchy_;
    std::uint64_t process_ { };
    std::vector<runtime::simir::Sensitivity> boundary_inputs_;
};

struct DebugCodeCoverageObservation {
    runtime::simir::InstructionIndex instruction { };
    runtime::CodeCoveragePointId point;
    runtime::CodeCoverageMetric metric {
        runtime::CodeCoverageMetric::Statement
    };
    runtime::CodeCoverageCounterId counter;
    std::uint64_t hits { };

    friend bool operator==(
        const DebugCodeCoverageObservation&,
        const DebugCodeCoverageObservation&)
        = default;
};

enum class DebugCodeCoverageSnapshotError : std::uint8_t {
    none,
    resource_limit,
    invalid_point,
    invalid_metric,
    duplicate_point,
    counter_out_of_range,
};

struct DebugCodeCoverageSnapshotResult {
    std::vector<DebugCodeCoverageObservation> observations;
    DebugCodeCoverageSnapshotError error {
        DebugCodeCoverageSnapshotError::none
    };
    runtime::simir::InstructionIndex instruction { };

    [[nodiscard]] bool ok() const noexcept
    {
        return error == DebugCodeCoverageSnapshotError::none;
    }
};

[[nodiscard]] DebugCodeCoverageSnapshotResult
debug_code_coverage_snapshot(
    const runtime::simir::Process& process,
    std::span<const std::uint64_t> counters,
    std::size_t maximum_points = 1U << 20U) noexcept;


extern std::atomic_bool interrupt_requested;
static_assert(
    std::atomic_bool::is_always_lock_free,
    "the supported Ctrl-C path requires a lock-free atomic flag");

extern "C" void handle_interrupt(int);

class InterruptSignalGuard final {
public:
    InterruptSignalGuard() noexcept;

    ~InterruptSignalGuard();

    InterruptSignalGuard(const InterruptSignalGuard&) = delete;
    InterruptSignalGuard& operator=(const InterruptSignalGuard&) = delete;

private:
    using Handler = void (*)(int);
    Handler previous_;
};

diagnostic::SourcePosition position(const frontend::SourceLocation& source);

diagnostic::SourceSpan span(const frontend::SourceSpan& source);

void import_diagnostic(
    diagnostic::Engine& output,
    const frontend::Diagnostic& input);

frontend::Language frontend_language(const project::Language language);
frontend::VhdlStandard frontend_vhdl_standard(
    project::VhdlStandard standard);
frontend::StandardRevision frontend_standard_revision(
    project::Language language,
    std::string_view standard);
void stamp_vhdl_predefined_context(frontend::ParsedDesign& parsed);
std::string_view vhdl_compatibility_profile() noexcept;
std::string vhdl_compatibility_profile(std::string_view source_profile);
std::optional<std::string_view> vhdl_source_compatibility_from_profile(
    std::string_view profile) noexcept;

struct ParseInput {
    std::filesystem::path path;
    frontend::Language language { frontend::Language::SystemVerilog2017 };
    frontend::VhdlStandard vhdl_standard {
        frontend::VhdlStandard::Vhdl2008
    };
    frontend::StandardRevision standard_revision {
        frontend::StandardRevision::SystemVerilog2017
    };
    std::string standard { "2017" };
    std::string library { "work" };
    std::size_t source_order { };
};

struct ParseGroup {
    frontend::Language language { frontend::Language::SystemVerilog2017 };
    frontend::StandardRevision standard_revision {
        frontend::StandardRevision::SystemVerilog2017
    };
    std::string standard;
    std::string compatibility_profile { "none" };
    // False for a standard library artifact's sources (SourceText).
    bool vhdl_psl_comments { true };
    std::vector<ParseInput> inputs;
    std::vector<std::filesystem::path> include_directories;
    std::vector<std::string> defines;
    std::string default_timescale;
    std::filesystem::path base_directory;
    frontend::SystemVerilogPackageMemberLookup package_member_lookup;
    frontend::SystemVerilogPackageAssertionLookup package_assertion_lookup;
};

struct ParsedSnapshot {
    frontend::ParseResult result;
    std::vector<CheckedSource> sources;
    std::vector<std::size_t> unit_source_orders;
    std::vector<std::size_t> udp_source_orders;
    std::vector<std::size_t> class_source_orders;
    std::vector<std::size_t> class_method_source_orders;
};

struct CompiledUnitAvailability {
    std::string library;
    fsim::library::UnitIndexEntry unit;
};

/// Compile-local parser storage. Public compilation results expose only the
/// CompiledDesign-owning CheckedProject base; moving that base out destroys
/// this syntax workspace before the compilation API returns.
struct CompilationWorkspace final : CheckedProject {
    frontend::ParsedDesign parsed;
    std::vector<semantic::CompiledDesign> mapped_compiled_designs;
    // The units of the mapped libraries loaded for this compile, by their
    // metadata index: the environment of the analysis-order check (13.5).
    std::vector<CompiledUnitAvailability> mapped_unit_availability;
    std::vector<semantic::UnitId> source_units;
    std::vector<std::filesystem::path> source_unit_paths;
    std::vector<std::string> source_class_identities;
    std::vector<std::filesystem::path> source_class_paths;
    std::vector<semantic::CompiledUdpIdentity> source_udp_identities;
    std::vector<std::filesystem::path> source_udp_paths;
    // The logical keys of the units of an environment
    // install_compiled_environment linked whole (every unit kept, so none
    // depends on a unit this compile defines) that this design does not
    // hold too: their annotations are final for the post-analysis
    // normalization (analysis plan A2b). Empty otherwise.
    std::unordered_set<std::string> environment_unit_keys;
};

[[nodiscard]] CheckedProject release_compiled_project(
    CompilationWorkspace&& workspace);

[[nodiscard]] bool relocate_compiled_design_sources(
    semantic::CompiledDesign& design,
    std::span<const library::SourceNameMapping> mappings,
    diagnostic::Engine& diagnostics);

[[nodiscard]] bool normalize_compiled_design_source_paths(
    CheckedProject& checked,
    const std::filesystem::path& base_directory,
    diagnostic::Engine& diagnostics);

// "project/<path relative to base_directory>" for a file in it; the
// logical name ("fsim-standard/...") for a file in fsim's standard library
// directory; else the normalized path.
[[nodiscard]] std::string stable_cache_source_name(
    const std::filesystem::path& path,
    const std::filesystem::path& base_directory);

// Diagnostics show a source in fsim's standard library directory, which
// objects and designs name logically ("fsim-standard/..."), by the file
// that name denotes for this fsim when that file exists; every other name
// is shown as recorded.
[[nodiscard]] std::string display_source_name(std::string name);

// The same for each source location embedded in a macro expansion
// description ("macro `X' defined at <path>:<line>:<column>, ...").
[[nodiscard]] std::string display_expansion_description(
    std::string description);

void add_compiled_hir_cache_key_identity(
    compiler::CacheKeyBuilder& key);

void add_compiled_hir_cache_key_identity(
    compiler::CacheKeyBuilder& key, std::uint32_t producer_revision);

[[nodiscard]] std::optional<std::vector<library::SourceNameMapping>>
compiled_cache_source_mappings(
    const CheckedProject& checked,
    const std::filesystem::path& base_directory,
    diagnostic::Engine& diagnostics);

[[nodiscard]] semantic::CompiledLinkResult install_linked_compiled_design(
    CheckedProject& checked,
    std::vector<semantic::CompiledDesign> inputs);

[[nodiscard]] std::optional<CompilationWorkspace> check_project_workspace(
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    bool complete_vhdl_environment = false);

// `finalize_alone` false: one object loaded for a caller that links it with
// others (load_workspace_objects), which finalizes the whole design once; the
// object is installed as decoded, without a link of its own.
[[nodiscard]] std::optional<CompilationWorkspace> load_object_workspace(
    std::span<const std::filesystem::path> objects,
    diagnostic::Engine& diagnostics,
    bool validate_uvm_surface = true,
    const std::filesystem::path& base_directory = { },
    bool finalize_alone = true);

bool same_source_path(
    const std::filesystem::path& left,
    const std::filesystem::path& right);

[[nodiscard]] std::string source_path_key(
    const std::filesystem::path& path);

/// An ordered list of paths answering "the first entry for which
/// same_source_path(entry, query) holds" without comparing the query with
/// every entry (gate BD2 E1). same_source_path is true iff the source path
/// keys are equal, or both paths exist and name one file, or their weakly
/// canonical forms are equal; the three keys are computed once per entry and
/// a lookup applies same_source_path itself to the entries sharing one of
/// the query's keys, in list order. Entries are only appended.
class SourcePathIndex {
public:
    static constexpr std::size_t npos = static_cast<std::size_t>(-1);

    /// Appends `path` as the next position.
    void add(const std::filesystem::path& path);
    [[nodiscard]] std::size_t size() const noexcept { return paths_.size(); }
    /// The first position equivalent to `query`, or npos.
    [[nodiscard]] std::size_t find(const std::filesystem::path& query) const;

private:
    std::vector<std::filesystem::path> paths_;
    std::unordered_map<std::string, std::vector<std::size_t>> by_key_;
    std::unordered_map<std::string, std::vector<std::size_t>> by_file_;
    std::unordered_map<std::string, std::vector<std::size_t>> by_canonical_;
};

// The coverage facts of one HDL source's text: its size and the exclusion
// pragmas it declares. Artifacts store them so coverage never rereads it.
[[nodiscard]] artifact::ObjectSourceCoverage source_coverage(
    std::string_view contents, std::string_view language);

// A fresh private directory for a SystemC plug-in carried inside an
// artifact; every such directory is removed when the process exits.
[[nodiscard]] std::optional<std::filesystem::path> embedded_plugin_directory(
    std::string& error);

// The path from absolute, normalized `root` to `path`, empty where none
// exists. Files are also named by canonical paths (included files, workspace
// libraries), which may spell a directory otherwise: a Windows 8.3 short
// name or substituted drive, a symbolic link. Where the lexical path leaves
// the root, or none exists, both are retried canonical.
[[nodiscard]] std::filesystem::path relative_source_path(
    const std::filesystem::path& path,
    const std::filesystem::path& root);

// The path an artifact records for a source: relative to `workspace`,
// reaching outside it with "..". Artifacts never hold the source text.
[[nodiscard]] std::optional<std::filesystem::path> source_reference(
    const std::filesystem::path& path,
    const std::filesystem::path& workspace,
    diagnostic::Engine& diagnostics);

std::string compilation_unit_digest(
    const std::vector<frontend::PreprocessedRoot>& roots,
    const std::vector<frontend::PreprocessedDependency>& inputs,
    std::string_view language,
    std::string_view standard,
    std::string_view compatibility_profile,
    const std::filesystem::path& base_directory);

ParsedSnapshot parse_group_snapshot(const ParseGroup& group);
/// The roots of an SV group parsed as units of their own up to the first one
/// that leaves state for later roots; none when no root is independent.
std::optional<ParsedSnapshot> parse_independent_roots(
    const ParseGroup& group,
    std::span<const frontend::PreprocessedRoot> roots);

// Imports the mapped .fsimlib libraries the design needs, or with
// `all_mappings` every mapped library (a workspace maps only what it uses).
bool load_required_mapped_libraries(
    const project::Config& config,
    CompilationWorkspace& checked,
    diagnostic::Engine& diagnostics,
    bool all_mappings = false);

std::optional<systemc::PluginCompileRequest> systemc_request(
    const project::Config& config);

struct SystemCLibraryCompileRequest {
    std::string library;
    systemc::PluginCompileRequest request;
};

std::vector<SystemCLibraryCompileRequest> systemc_requests(
    const project::Config& config);

std::shared_ptr<systemc::HierarchyRegistry> load_systemc_plugin(
    const std::filesystem::path& path,
    diagnostic::Engine& diagnostics);

struct SystemCLibraryRegistry {
    std::string library;
    std::shared_ptr<systemc::HierarchyRegistry> registry;
};

std::string unit_key(const frontend::DesignUnit& unit);

// `digests`, when given, receives each entry's unit content digest (zero:
// none).
[[nodiscard]] std::vector<library::UnitIndexEntry>
compiled_unit_metadata_entries(
    const semantic::CompiledDesign& design,
    std::string_view expected_library,
    std::vector<std::uint64_t>* digests = nullptr);

// The content digest of each unit and class of `library` that has one,
// by compiled_unit_metadata_key: equal digests are copies of one unit.
[[nodiscard]] std::map<std::string, std::uint64_t>
compiled_unit_content_digests(
    const semantic::CompiledDesign& design, std::string_view library);

[[nodiscard]] std::string compiled_unit_metadata_key(
    const library::UnitIndexEntry& entry,
    std::string_view library);

// Records `checksum`, the compiled-HIR checksum of the object or mapped
// library `design` was read from, for each of its units
// (CheckedProject::unit_content_checksums).
void record_unit_content_checksums(CheckedProject& checked,
    const semantic::CompiledDesign& design, std::string_view checksum);

std::string compiled_udp_key(
    const semantic::sv::UdpDeclaration& declaration);

std::string_view compiled_udp_standard(
    const semantic::sv::UdpDeclaration& declaration);

bool compiled_udp_metadata_matches(
    const library::UnitIndexEntry& entry,
    const semantic::sv::UdpDeclaration& declaration,
    std::string_view expected_library);

const semantic::sv::UdpDeclaration* find_compiled_udp(
    const semantic::CompiledDesign& design,
    std::string_view library,
    std::string_view name);

[[nodiscard]] const semantic::sv::Unit* compiled_class_owner(
    const semantic::CompiledDesign& design,
    const semantic::sv::ClassDeclaration& declaration);

[[nodiscard]] const semantic::sv::ClassDeclaration* find_compiled_class(
    const semantic::CompiledDesign& design,
    std::string_view library,
    std::string_view canonical_identity);

[[nodiscard]] std::optional<library::UnitIndexEntry>
compiled_class_metadata_entry(
    const semantic::CompiledDesign& design,
    const semantic::sv::ClassDeclaration& declaration,
    std::string_view expected_library);

[[nodiscard]] bool compiled_class_metadata_matches(
    const library::UnitIndexEntry& entry,
    const semantic::CompiledDesign& design,
    const semantic::sv::ClassDeclaration& declaration,
    std::string_view expected_library);

/// `report_dropped` is false for a design that is only part of the final one
/// (a single object loaded to read its references, or the imported
/// environment of a compile): a class relation to a class of a library not
/// linked yet is not a drop there.
void install_compiled_class_specializations(
    CheckedProject& checked, diagnostic::Engine& diagnostics,
    bool report_dropped = true);

void report_vhdl_duplicate_design_unit(
    const frontend::DesignUnit& unit,
    diagnostic::Engine& diagnostics);

void validate_vhdl_analysis_order(
    std::span<const frontend::DesignUnit> units,
    diagnostic::Engine& diagnostics,
    bool allow_external_architecture_primary = false,
    const semantic::CompiledDesign* imported = nullptr,
    std::span<const CompiledUnitAvailability> available_units = { });

/// FSIM-ELAB-VHACCESS-034: an implicitly dereferenced procedure formal of
/// mode out before VHDL-2008 (IEEE 1076-1993 6.1).
void validate_vhdl_access_prefix_reads(
    const semantic::CompiledDesign& design,
    diagnostic::Engine& diagnostics);

void validate_vhdl_package_declarations(
    std::span<const frontend::DesignUnit> units,
    diagnostic::Engine& diagnostics,
    bool allow_missing_package_bodies = false);

// IEEE 1076-1993 1.1.1.2: a port of the enclosing entity associated as the
// actual of a component or entity port must have a compatible mode.
void validate_vhdl_port_association_modes(
    std::span<const frontend::DesignUnit> units,
    diagnostic::Engine& diagnostics);

[[nodiscard]] bool validate_vhdl_profile_compatibility(
    const frontend::ParsedDesign& parsed,
    diagnostic::Engine& diagnostics);

// Loads the precompiled libraries STD and IEEE of an edition: the objects of
// `packages` ("library.package", lower case) and those they depend on.
using StandardLibraryLoader = std::function<std::optional<semantic::CompiledDesign>(
    frontend::VhdlStandard standard, std::span<const std::string> packages,
    diagnostic::Engine& diagnostics)>;

// The loader of the precompiled standard libraries (gate BD build D2):
// checked_standard_library_root's key check, then the selected objects of
// the edition's managed libraries.
[[nodiscard]] std::optional<semantic::CompiledDesign>
load_precompiled_standard_libraries(frontend::VhdlStandard standard,
    std::span<const std::string> packages, diagnostic::Engine& diagnostics);

// The precompiled UVM library (IEEE 1800.2) a SystemVerilog compile with a
// UVM release maps (owner D2-Q9, gate BD build D2b): loaded only when a
// source names one of its packages (ParsedDesign::systemverilog_scope_prefixes).
struct UvmLibraryRequest {
    project::SystemVerilogUvmRelease release {
        project::SystemVerilogUvmRelease::none };
    // The release's library root; empty when it is unavailable, with the
    // reason (FSIM-UVM-LIBRARY-002) in `unavailable`.
    std::filesystem::path root;
    std::vector<diagnostic::Diagnostic> unavailable;
    // The SystemVerilog packages the library declares (its catalog), read
    // on first use by uvm_library_packages: only a compile whose sources
    // declare a package or name a scope prefix needs them (gate BE V8).
    std::optional<std::vector<std::string>> packages;
    // The library's key sources digest: the object provenance of the kit.
    std::string identity;
    // The compile's environment holds the library.
    bool loaded { false };
    // Set by the check: a source names one of `packages` and the
    // environment does not hold the library.
    bool needed { false };
};

// The packages `request`'s library declares, read from its catalog on the
// first call. A catalog that cannot be read makes the library unavailable
// (FSIM-UVM-LIBRARY-002 in `unavailable`, `root` cleared) and leaves uvm_pkg.
[[nodiscard]] const std::vector<std::string>& uvm_library_packages(
    UvmLibraryRequest& request);

// The request of `config`'s SystemVerilog source sets: nullopt when none
// selects a UVM release.
[[nodiscard]] std::optional<UvmLibraryRequest> uvm_library_request(
    const project::Config& config);

// The request of the precompiled UVM library of `release` (not none).
[[nodiscard]] UvmLibraryRequest uvm_library_request(
    project::SystemVerilogUvmRelease release);

// The objects of the precompiled UVM library of `release` that objects
// compiled against it are loaded with; empty (with FSIM-UVM-LIBRARY-002)
// when the library is unavailable.
[[nodiscard]] std::vector<std::filesystem::path> uvm_library_object_paths(
    project::SystemVerilogUvmRelease release, diagnostic::Engine& diagnostics);

// The whole precompiled UVM library of `request` (its root must be set).
[[nodiscard]] std::optional<CompilationWorkspace> load_uvm_library(
    const UvmLibraryRequest& request, diagnostic::Engine& diagnostics);

// The library and name of every package an edition's precompiled STD and
// IEEE give for `packages` (precompiled_standard_library_packages).
using StandardLibraryClosure = std::function<
    std::optional<std::vector<std::pair<std::string, std::string>>>(
        frontend::VhdlStandard standard, std::span<const std::string> packages,
        diagnostic::Engine& diagnostics)>;

// With `environment` and `closure`, the packages the environment already
// holds for the edition (same revision) are not loaded again (A2).
void inject_vhdl_standard_libraries(
    CompilationWorkspace& checked,
    diagnostic::Engine& diagnostics,
    const StandardLibraryLoader& load_standard_libraries,
    bool complete_environment = false,
    const semantic::CompiledDesign* environment = nullptr,
    const StandardLibraryClosure* closure = nullptr);

// The library and name of every package of the precompiled STD and IEEE of
// an edition that `packages` ("library.package") need: the packages and,
// through the catalogs' recorded dependencies, those they depend on (the
// objects load_precompiled_standard_libraries would load).
[[nodiscard]] std::optional<std::vector<std::pair<std::string, std::string>>>
precompiled_standard_library_packages(frontend::VhdlStandard standard,
    std::span<const std::string> packages, diagnostic::Engine& diagnostics);

[[nodiscard]] std::vector<library::VhdlPackageDependency>
vhdl_package_dependencies(const CheckedProject& checked);

[[nodiscard]] bool validate_vhdl_package_dependencies(
    std::span<const library::VhdlPackageDependency> archived,
    std::string_view artifact,
    diagnostic::Engine& diagnostics);

/// How the VHDL objects of one design share compiler-supplied packages.
struct VhdlMixedEnvironmentPlan {
    /// The objects were analyzed under more than one standard. Each keeps
    /// its own edition's compiler packages (owner 11-23).
    bool mixed { };
    /// That newest standard ("2019", ...); empty when every object has the
    /// same standard.
    std::string newest;
};

struct VhdlObjectEnvironment {
    /// Empty for an object that has no VHDL units.
    std::string standard;
    std::vector<library::VhdlPackageDependency> dependencies;
    /// The compiler-owned compatibility profile; mixed objects must agree.
    std::string compatibility_profile;
};

/// Decide the shared package environment of the VHDL objects in order.
/// Objects of different families, or whose copies of one package differ in
/// revision or source digest, are refused with FSIM-ART-VHDEP-001.
[[nodiscard]] std::optional<VhdlMixedEnvironmentPlan>
plan_vhdl_mixed_environment(
    std::span<const VhdlObjectEnvironment> objects,
    diagnostic::Engine& diagnostics);

[[nodiscard]] bool compiled_vhdl_package_dependencies_match(
    const semantic::CompiledDesign& design,
    std::span<const library::VhdlPackageDependency> archived,
    std::string_view artifact,
    diagnostic::Engine& diagnostics);

std::vector<project::ProjectSection::TopLevel> selected_tops(
    const project::Config& config,
    const semantic::CompiledDesign& compiled,
    diagnostic::Engine& diagnostics);

struct BindingTarget {
    std::string language;
    std::string qualifier;
    std::string unit;
    bool unit_extended { };
    std::string architecture;
    bool architecture_extended { };
};

std::optional<BindingTarget> parse_binding_target(std::string_view target);

frontend::PortDirection systemc_direction(
    const fsim_sc_port_direction_v1 direction);

elaboration::PackedTypeMetadata systemc_type(
    const fsim_sc_value_encoding_v1 encoding,
    const std::uint32_t width);

PackedLogic4 systemc_value(
    const fsim_sc_value_encoding_v1 encoding,
    const std::uint32_t width,
    const std::span<const std::uint8_t> storage);

elaboration::SystemCInstanceDescription systemc_description(
    const std::string_view path,
    const std::string_view target,
    const systemc::ModuleDescription& module);

std::optional<std::vector<elaboration::SystemCInstanceDescription>>
construct_systemc_instances(
    std::span<const project::ProjectSection::TopLevel> tops,
    std::span<const SystemCLibraryRegistry> registries,
    diagnostic::Engine& diagnostics);

class ApplicationSystemCFactoryProvider final
    : public elaboration::SystemCFactoryProvider {
public:
    ApplicationSystemCFactoryProvider(
        std::span<const SystemCLibraryRegistry> registries,
        const std::span<
            const elaboration::SystemCInstanceDescription>
            eager_instances,
        std::vector<std::uint64_t>& lifecycle_roots);

    [[nodiscard]] std::shared_ptr<systemc::HierarchyRegistry>
    registry_for_handle(std::uint64_t handle) const;

    std::vector<elaboration::SystemCFactoryCandidate>
    candidates() const override;

    std::vector<std::string> libraries() const override;

    std::optional<std::vector<
        elaboration::SystemCConstructionParameter>>
    schema(
        const std::string_view target,
        std::string& error) override;

    std::optional<elaboration::SystemCInstanceDescription>
    instantiate(
        const std::string_view path,
        const std::string_view target,
        const std::span<
            const std::pair<std::string, std::int64_t>>
            construction_values,
        std::string& error) override;

private:
    void record_handles(
        const std::string& path,
        const elaboration::SystemCInstanceDescription& description,
        systemc::HierarchyRegistry* registry);

    void record_handles(
        const std::string& path,
        const systemc::ModuleDescription& description,
        systemc::HierarchyRegistry* registry);

    struct HandleOwner {
        fsim_sc_handle_v1 handle { };
        systemc::HierarchyRegistry* registry { };
    };

    std::vector<SystemCLibraryRegistry> registries_;
    std::vector<std::uint64_t>& lifecycle_roots_;
    std::map<std::string, HandleOwner> handles_;
};

void validate_bindings(
    const project::Config& config,
    const semantic::CompiledDesign& compiled,
    std::span<const SystemCLibraryRegistry> systemc_registries,
    diagnostic::Engine& diagnostics);

std::string target_name();

std::string make_cache_key(
    const project::Config& config,
    const CheckedProject& checked,
    std::span<const project::ProjectSection::TopLevel> tops,
    const std::string_view resolution,
    const std::string_view systemc_plugin_key,
    diagnostic::Engine& diagnostics);

void add_systemverilog_standard_package_identities(
    compiler::CacheKeyBuilder& key,
    const CheckedProject& checked);

std::optional<std::vector<std::string>>
make_specialization_cache_keys(
    const project::Config& config,
    const CheckedProject& checked,
    const semantic::design::DesignIr& design,
    std::string_view systemc_plugin_key,
    diagnostic::Engine& diagnostics);

bool wildcard_match(std::string_view pattern, std::string_view text);

bool trace_selected(
    const std::vector<std::string>& filters,
    const std::string_view name);

struct VcdScale {
    std::string timescale;
    SimulationTick tick_multiplier { 1 };
};

std::optional<VcdScale> vcd_scale(
    const std::string_view resolution,
    diagnostic::Engine& diagnostics);

class TraceObservationRecorder;
class TraceSelectionControl;

struct TraceState;

struct TraceCallbackLifetime {
    TraceState* state { };
};

enum class TraceTerminalStatus : std::uint8_t {
    open,
    complete,
    failed
};

struct TraceState {
    ~TraceState();

    std::ofstream stream;
    std::unique_ptr<runtime::VcdWriter> writer;
    std::unique_ptr<runtime::FstWriter> fst_writer;
    std::unique_ptr<runtime::TraceDeclarationModel> declarations;
    std::unique_ptr<TraceObservationRecorder> observations;
    std::unique_ptr<TraceSelectionControl> selection;
    std::shared_ptr<TraceCallbackLifetime> callback_lifetime;
    std::shared_ptr<const TraceControlApplication> control;
    std::vector<std::vector<runtime::VcdSignal>> handles;
    std::vector<runtime::VcdSignal> declaration_handles;
    std::vector<runtime::TraceSignalId> signal_trace_ids;
    std::vector<runtime::SystemVerilogScalarKind> scalar_kinds;
    Simulation* simulation { };
    diagnostic::Engine* diagnostics { };
    project::TraceFormat format { project::TraceFormat::vcd };
    std::filesystem::path output_path;
    std::filesystem::path lock_directory;
    std::filesystem::path staging_path;
    std::filesystem::path backup_path;
    std::uint64_t observation_writer_observer { };
    std::uint64_t signal_change_observer { };
    std::uint64_t initialization_observer { };
    SimulationTick tick_multiplier { 1 };
    TraceTerminalStatus terminal_status { TraceTerminalStatus::open };
    std::string terminal_diagnostic;
    bool collecting_fst_initial_values { true };
    bool terminal_diagnostic_reported { };
};

std::optional<project::TraceFormat> resolve_trace_format(
    const project::RunSection& run,
    diagnostic::Engine& diagnostics);

std::optional<std::int8_t> fst_timescale_exponent(
    std::string_view timescale,
    diagnostic::Engine& diagnostics);

bool prepare_trace_output(
    TraceState& state,
    const std::filesystem::path& output,
    diagnostic::Engine& diagnostics);

void fail_trace(
    TraceState& state,
    std::string_view message,
    diagnostic::Engine* diagnostics) noexcept;

bool flush_trace(TraceState& state, diagnostic::Engine& diagnostics);
bool finish_trace(TraceState& state, diagnostic::Engine& diagnostics);

struct HdlVcdState {
    ~HdlVcdState();
    std::ofstream stream;
    std::unique_ptr<runtime::VcdWriter> writer;
    std::filesystem::path file_root;
    std::filesystem::path path;
    Simulation* simulation { };
    std::function<void()> activate_observer;
    std::function<void(std::uint64_t)> remove_observer;
    std::function<SimulationTick()> current_time;
    std::vector<std::vector<runtime::VcdSignal>> handles;
    std::vector<bool> selected;
    std::vector<runtime::SystemVerilogScalarKind> scalar_kinds;
    std::vector<std::pair<std::string, runtime::simir::SignalId>> objects;
    // The VCD var_type of each of `objects` (IEEE 1800-2023 21.7.2.1).
    std::vector<runtime::TraceVarKind> object_var_kinds;
    std::vector<std::string> instances;
    std::uint64_t observer { };
    SimulationTick tick_multiplier { 1 };
    std::optional<SimulationTick> dumpvars_time;
    std::optional<std::uint64_t> byte_limit;
    bool inventory_initialized { };
    bool begun { };
    bool enabled { true };

    struct ExtendedPort {
        std::string scope;
        std::string reference;
        runtime::simir::SignalId signal { };
        semantic::design::Direction direction {
            semantic::design::Direction::unknown
        };
        std::optional<std::pair<std::int64_t, std::int64_t>> range;
    };

    struct ExtendedFile {
        std::filesystem::path path;
        std::ofstream stream;
        std::vector<std::size_t> ports;
        SimulationTick tick_multiplier { 1 };
        std::uint64_t bytes_written { };
        std::optional<std::uint64_t> byte_limit;
        std::optional<SimulationTick> last_time;
        bool begun { };
        bool enabled { true };
        bool limit_reached { };
        bool closed { };
    };

    std::vector<ExtendedPort> extended_ports;
    std::vector<std::unique_ptr<ExtendedFile>> extended_files;
    std::set<std::string, std::less<>> extended_scopes;
    std::set<std::filesystem::path> extended_paths;
    std::optional<SimulationTick> dumpports_time;
};

void attach_hdl_vcd_control(
    Simulation& simulation,
    HdlVcdState& state,
    const std::filesystem::path& file_root);

std::unique_ptr<TraceState> attach_trace(
    Simulation& simulation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    const bool dynamic_selection = false,
    std::shared_ptr<const TraceControlApplication> configured = { });

std::optional<SimulationTick> configured_duration(
    const project::Config& config,
    const std::string_view resolution,
    diagnostic::Engine& diagnostics);

void install_interrupt_hook(Simulation& simulation);

bool apply_uvm_command_line(
    Simulation& simulation,
    std::span<const std::string> plusargs,
    diagnostic::Engine& diagnostics);

int handle_check(
    const cli::Invocation&,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream&);

int handle_build(
    const cli::Invocation&,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream&);

int handle_run(
    const cli::Invocation&,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream&);

int handle_run_stdio(
    const cli::Invocation&,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream& error);

enum class SimulationOutputSink {
    callback,
    builtin_stdout
};

/// Engine v4 is asked for: `--engine v4`, or FSIM_STATIC_KERNEL=1 with any
/// engine. The kernel then runs whenever cone fusion is on.
[[nodiscard]] bool static_kernel_requested(SimulationEngine engine) noexcept;

/// The static-kernel access plan of a simulation that cone fusion does not
/// serve (docs/engine-v4-semantics.md S19, S21). Foreign libraries (VPI,
/// VHPI, DPI), traces and Tcl sessions use the default plan: they watch and
/// write kernel-owned signals at run time. The debugger, and a client given
/// `debug_points` (a foreign client's `--foreign-probes`: cbStmt, vhpiCbStmt
/// and the other execution-point callbacks), make every member a stoppable
/// thread. FSIM_STATIC_KERNEL_ACCESS_PLAN=0 restores the gates;
/// FSIM_DEBUG_KERNEL=0 runs the debugger on the reference interpreter.
void plan_kernel_access(
    BuiltProject& built, SimulationEngine engine, bool debug_points = false);

/// The foreign libraries (--sv-lib, --vpi, --vhpi, PLI tables) loaded into a
/// simulation and the services that run their startup routines, answer
/// their calls and deliver the end of simulation and of the tool (IEEE
/// 1800-2023 38.36.3, IEEE 1076-2019 20.10). The batch run and the Tcl and
/// debugger sessions share it. The libraries stay loaded until it is
/// destroyed, which must come before the simulation's.
class ForeignLibraries final {
public:
    explicit ForeignLibraries(Simulation& simulation);
    ~ForeignLibraries();

    ForeignLibraries(const ForeignLibraries&) = delete;
    ForeignLibraries& operator=(const ForeignLibraries&) = delete;

    /// Remember a run-time error that ended the run; `finish` reports it.
    void run_error(std::string message);
    /// The VHPI end of simulation and of the tool, once.
    void finish_vhpi();
    [[nodiscard]] bool vhpi_failed() const;
    /// End of simulation and of the tool for every interface, once; a
    /// failure in a callback is ignored.
    void finish() noexcept;

private:
    struct Impl;
    friend std::unique_ptr<ForeignLibraries> attach_foreign_libraries(
        Simulation&, const project::Config&, std::span<const std::string>,
        diagnostic::Engine&, std::ostream&, SimulationOutputSink,
        std::size_t);

    Simulation& simulation_;
    std::unique_ptr<Impl> impl_;
};

/// True when the configuration names a foreign library.
[[nodiscard]] bool foreign_libraries_requested(const project::Config& config);

/// Loads the configured libraries into `simulation` and starts their
/// services. Null after a diagnostic when a library does not load.
/// `design_process_count` is the design's process count before the
/// simulation took the design over.
[[nodiscard]] std::unique_ptr<ForeignLibraries> attach_foreign_libraries(
    Simulation& simulation,
    const project::Config& config,
    std::span<const std::string> plusargs,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    SimulationOutputSink sink,
    std::size_t design_process_count);

int run_built_project(
    BuiltProject project,
    SimulationEngine engine,
    const project::Config& config,
    std::span<const std::string> plusargs,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    SimulationOutputSink sink = SimulationOutputSink::callback,
    std::function<std::optional<BuiltProject>()> reload_design = { });

bool compile_object(
    const project::Config& config,
    const std::filesystem::path& destination,
    diagnostic::Engine& diagnostics);

// With `bootstrap_standard`, the sources are the standard libraries' own
// packages of that edition (the build-time compile of the precompiled
// libraries STD and IEEE): they are not checked against the precompiled
// libraries, and the native intrinsics are stamped.
// With `uvm_library`, the environment holds the precompiled UVM library when
// its `loaded` is set; otherwise a source naming one of its packages sets its
// `needed` and the check stops without diagnostics, so the caller loads the
// library into the environment and checks again.
// `imported` is the compile environment; the check moves it into the
// checked design when it installs it (the caller does not read it after).
std::optional<CompilationWorkspace> check_project_for_object(
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    semantic::CompiledDesign* imported = nullptr,
    std::span<const CompiledUnitAvailability> available_units = { },
    std::optional<frontend::VhdlStandard> bootstrap_standard = std::nullopt,
    UvmLibraryRequest* uvm_library = nullptr);
// The same check against a copy of a caller-kept environment (tests and
// callers that check several projects against one environment).
std::optional<CompilationWorkspace> check_project_for_object(
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    const semantic::CompiledDesign* imported,
    std::span<const CompiledUnitAvailability> available_units = { },
    std::optional<frontend::VhdlStandard> bootstrap_standard = std::nullopt,
    UvmLibraryRequest* uvm_library = nullptr);

int handle_compile(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream& error);

int handle_elaborate(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream& error);

int handle_simulate(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream& error);

int handle_simulate_stdio(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream& error);

int handle_systemc_compile(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream& error);

int handle_systemc_link(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream& error);

int handle_coverage_merge(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream& error);

int handle_coverage_report(
    const cli::Invocation& invocation,
    const project::Config& config,
    diagnostic::Engine& diagnostics,
    std::ostream& output,
    std::ostream& error);

enum class DebugBreakpointKind {
    time,
    signal,
    watch,
    source,
    phase,
    uvm,
};

struct DebugBreakpoint {
    std::uint64_t id { };
    DebugBreakpointKind kind { DebugBreakpointKind::time };
    SimulationTick time { };
    SignalId signal { };
    std::string path;
    std::uint32_t line { };
    std::optional<PackedLogic4> signal_condition;
    bool signal_condition_equal { true };
};

struct DebugBreakpointHit {
    std::uint64_t id { };
    std::string description;
};

class DebuggerSession final {
public:
    DebuggerSession(
        Simulation& simulation,
        std::ostream& output,
        std::ostream& error,
        TraceState* trace = nullptr);

    ~DebuggerSession();

    DebuggerSession(const DebuggerSession&) = delete;
    DebuggerSession& operator=(const DebuggerSession&) = delete;

    void execute(const std::vector<std::string>& command);

    [[nodiscard]] DebuggerStatus status() const;
    void step(std::string_view kind);
    void continue_run(std::optional<std::string_view> duration);
    [[nodiscard]] DebuggerBreakpointInfo add_breakpoint(
        std::string_view kind,
        std::string_view location,
        std::optional<std::string_view> comparison,
        std::optional<std::string_view> value);
    [[nodiscard]] DebuggerBreakpointInfo add_watch(
        std::string_view signal,
        std::optional<std::string_view> comparison,
        std::optional<std::string_view> value);
    [[nodiscard]] std::vector<DebuggerBreakpointInfo> breakpoints() const;
    [[nodiscard]] std::vector<DebuggerBreakpointInfo> watches() const;
    void delete_breakpoint(std::uint64_t id);
    void delete_watch(std::uint64_t id);
    void clear_breakpoints();
    [[nodiscard]] std::vector<DebuggerFrameInfo> frames() const;
    [[nodiscard]] DebuggerFrameInfo frame(std::size_t index) const;
    [[nodiscard]] DebuggerScopeInfo scope(
        std::optional<std::string_view> path);
    [[nodiscard]] DebuggerInspection inspect(std::string_view path) const;
    [[nodiscard]] std::vector<DebuggerSourceProvenance> provenance(
        std::optional<std::string_view> path) const;

private:
    struct ExecutionGuard {
        bool& executing;
        ~ExecutionGuard();
    };

    [[nodiscard]] static std::string format_value(
        const PackedLogic4& value,
        const std::vector<std::string>& enumeration_literals);

    [[nodiscard]] bool canonical_path(const std::string_view path) const;

    [[nodiscard]] std::vector<std::string> lexical_paths(
        std::string_view name) const;

    [[nodiscard]] std::optional<std::string> resolve_scope(
        const std::string_view requested) const;

    [[nodiscard]] std::optional<std::pair<std::string, SignalId>>
    resolve_signal(const std::string_view name, bool report_error = true);

    [[nodiscard]] std::optional<std::pair<
        std::string, runtime::simir::StringObjectId>>
    resolve_string_object(std::string_view name) const;
    [[nodiscard]] std::optional<std::pair<
        std::string, runtime::simir::ContainerObjectId>>
    resolve_container_object(std::string_view name) const;

    [[nodiscard]] std::optional<SimulationTick> command_time(
        const std::string_view text);

    void scope_command(const std::vector<std::string>& command);

    void scopes_command(const std::vector<std::string>& command);

    void signals_command(const std::vector<std::string>& command);

    void modify_signal(const std::vector<std::string>& command);

    void show_locals();

    void uvm_command(const std::vector<std::string>& command);

    void vhdl_command(const std::vector<std::string>& command);

    [[nodiscard]] std::vector<std::pair<
        std::string, runtime::SystemVerilogUvmPhaseState>>
    phase_states() const;

    void trace_command(const std::vector<std::string>& command);

    void set_trace_enabled(const SignalId signal, const bool enable);

    void add_breakpoint(const std::vector<std::string>& command);

    void list_breakpoints() const;

    void delete_breakpoint(const std::string_view id_text);

    [[nodiscard]] std::optional<DebugBreakpoint> earliest_time_breakpoint(
        const SimulationTick start,
        const std::optional<SimulationTick> requested_limit) const;

    [[nodiscard]] static bool source_path_matches(
        const std::string_view requested,
        const std::string_view actual);

    [[nodiscard]] static bool is_statement_point(
        const runtime::simir::ExecutionPointKind kind) noexcept;

    void install_execution_hook(
        const std::optional<DebugBreakpoint>& time_breakpoint,
        const std::function<bool(runtime::Scheduler&, runtime::SchedulerPhase)>&
            additional_stop = { },
        const std::function<bool(const runtime::simir::ExecutionPoint&)>&
            additional_execution_stop = { });

    void report_execution_point();

    void report_result(const runtime::RunResult& result);

    /// The foreign interfaces hear of the session entering and leaving
    /// interactive mode (Simulation::LifecycleEvent).
    void enter_prompt();
    void leave_prompt();
    /// A foreign library selected the interactive scope (IEEE 1800-2023
    /// 38.4 vpiSetInteractiveScope): the session's scope follows it.
    void adopt_scope(std::string_view path);

    [[nodiscard]] bool can_execute();

    void run(const std::optional<SimulationTick> requested_limit);

    void step(const bool delta_step);

    void step_phase();

    void step_execution(const bool process_step);

    [[nodiscard]] std::vector<std::string> child_scopes(
        std::string_view base) const;
    [[nodiscard]] DebuggerBreakpointInfo breakpoint_info(
        const DebugBreakpoint& breakpoint) const;
    void require_executable();

    Simulation& simulation_;
    std::ostream& output_;
    std::ostream& error_;
    TraceState* trace_ { };
    std::string scope_;
    std::vector<std::pair<std::string, SignalId>> signal_paths_;
    std::vector<std::pair<
        std::string, runtime::simir::ContainerObjectId>>
        container_paths_;
    std::vector<std::string> execution_scope_paths_;
    std::vector<DebugBreakpoint> breakpoints_;
    std::optional<DebugBreakpointHit> hit_;
    std::optional<runtime::simir::ExecutionPoint> current_execution_point_;
    std::optional<std::string> structured_execution_error_;
    std::vector<std::pair<
        std::string, runtime::SystemVerilogUvmPhaseState>>
        phase_states_;
    std::optional<std::string> phase_transition_;
    std::uint64_t next_breakpoint_ { 1 };
    std::uint64_t observer_ { };
    std::uint64_t uvm_observer_ { };
    bool executing_ { };
    bool stop_on_phase_transition_ { };
    /// The session is at its command prompt; it starts there.
    bool at_prompt_ { true };
    /// The lifecycle hook that carries a library's scope selection reaches
    /// the session through this; it dies with the session, which cannot
    /// remove the hook.
    std::shared_ptr<DebuggerSession*> scope_anchor_;
};

struct ParsedMagnitude {
    std::uint64_t magnitude { };
    std::string unit;
};

std::optional<ParsedMagnitude> magnitude_and_unit(std::string_view text);

std::optional<std::uint64_t> unit_femtoseconds(std::string_view unit);

template <typename Function>
void visit_delay(frontend::Delay& delay, Function& function);

template <typename Function>
void visit_delays(
    std::vector<frontend::Statement>& statements,
    Function&& function);

void validate_vhdl_rejection_limits(
    const std::vector<frontend::Statement>& statements,
    diagnostic::Engine& diagnostics,
    bool& valid);

std::string effective_resolution(
    const project::Config& config,
    const semantic::CompiledDesign& compiled);

bool normalize_delays(
    semantic::CompiledDesign& compiled,
    std::string_view resolution,
    diagnostic::Engine& diagnostics);

void select_delay_alternatives(
    frontend::ParsedDesign& parsed,
    const project::DelayMode mode);

void select_delay_alternatives(
    semantic::CompiledDesign& compiled,
    project::DelayMode mode);

bool validate_declared_time_precisions(
    const semantic::CompiledDesign& compiled,
    const std::string_view resolution,
    diagnostic::Engine& diagnostics);

} // namespace fsim::app::application_detail
