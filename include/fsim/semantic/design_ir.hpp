// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/model.hpp"
#include "fsim/semantic/hierarchy_path.hpp"
#include "fsim/support/generated_object_origin.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::semantic::design {

struct SpecializationTag;
struct InstanceOccurrenceTag;
struct ObjectTag;
struct ProcessOccurrenceTag;
struct SensitivityTag;
struct TransactionTag;
struct ConversionTag;
struct BoundaryTag;
struct HierarchyScopeTag;

using SpecializationId = semantic::Id<SpecializationTag>;
using InstanceOccurrenceId = semantic::Id<InstanceOccurrenceTag>;
using ObjectId = semantic::Id<ObjectTag>;
using ProcessOccurrenceId = semantic::Id<ProcessOccurrenceTag>;
using SensitivityId = semantic::Id<SensitivityTag>;
using TransactionId = semantic::Id<TransactionTag>;
using ConversionId = semantic::Id<ConversionTag>;
using BoundaryId = semantic::Id<BoundaryTag>;
using HierarchyScopeId = semantic::Id<HierarchyScopeTag>;

/// What a scope of the elaborated hierarchy is (gate BE H5).
enum class HierarchyScopeKind : std::uint8_t {
    /// A top-level design element instance.
    root,
    /// A design element instance (an element of an instance array).
    instance,
    /// A generate block (IEEE 1800-2023 27; IEEE 1076-2019 11.8).
    generate_block,
    /// A package (or a generic package instance) at the top.
    package,
    /// A named block, a block that declares items, or a process body that
    /// holds static storage (IEEE 1800-2023 9.3.5, 6.21).
    block,
    /// The static variables of a task or function (IEEE 1800-2023 13.3.1).
    callable,
    /// A VHDL package instance declared in a region (IEEE 1076-2008 4.9).
    package_instance,
    /// An interface port of an instance, or a scope of the bound interface
    /// instance seen through it (IEEE 1800-2023 25.5).
    interface_port,
    /// An instance of a user-defined primitive (IEEE 1800-2023 29).
    primitive_instance,
    /// A clocking block (IEEE 1800-2023 14.3).
    clocking_block,
};

/// A scope of the elaborated hierarchy (gate BE H5): its parent scope and its
/// own name component as displayed (`g[1]`, an escaped identifier whole).
/// Its name is its path below its parent's path (a root's is its whole
/// path), so no path is stored: DesignIr::scope_path joins the names. A
/// design with many generate blocks would otherwise carry each block's
/// full path in the hierarchy path table.
struct HierarchyScope {
    HierarchyScopeId id;
    std::optional<HierarchyScopeId> parent;
    HierarchyScopeKind kind{HierarchyScopeKind::root};
    std::string name;
    /// The instance occurrence this scope is (instances, roots, packages
    /// and primitive instances).
    std::optional<InstanceOccurrenceId> instance;
    /// The design object this scope is (a SystemC module instance).
    std::optional<ObjectId> object;
};

enum class ObjectKind : std::uint8_t {
    signal,
    string,
    container,
    protected_object,
    protected_member,
    systemc_module,
    systemc_port,
    systemc_event,
    systemc_channel,
    systemc_signal,
    systemc_export,
};

enum class Direction : std::uint8_t {
    unknown,
    input,
    output,
    inout,
    ref,
    buffer,
};

enum class EdgeKind : std::uint8_t { any, positive, negative, transaction };

enum class TransactionKind : std::uint8_t {
    procedural,
    continuous,
    boundary_adapter,
    systemc_update,
};

enum class ConversionKind : std::uint8_t {
    ordinal_alias,
    width_adapter,
    signedness_adapter,
    width_signedness_adapter,
    boolean_adapter,
    integer_adapter,
    state_domain_alias,
};

enum class BoundaryKind : std::uint8_t {
    language_conversion,
    systemc_instance,
    systemc_port,
    systemc_event,
    systemc_channel,
    systemc_signal,
    systemc_export,
    systemc_process,
};

struct ParameterValue {
    std::string name;
    std::string value;
    std::string identity;
    std::optional<DeclarationId> declaration;
};

struct InstanceOccurrence {
    InstanceOccurrenceId id;
    std::optional<InstanceOccurrenceId> parent;
    std::optional<InstanceId> source_instance;
    SpecializationId specialization;
    std::string name;
    HierarchyPathId path;
    std::string target;
    std::optional<SourceSpanId> source;
    std::optional<OriginId> origin;
    // The scope this instance is (gate BE H5).
    std::optional<HierarchyScopeId> scope;
};

// The scopes of a parameter assignment's VPI object (IEEE 1800-2023 37.28;
// gate BE H5), parallel to the runtime record: the scope declaring the
// parameter it sets and the scope holding the statement.
struct ParamAssignScopes {
    std::optional<HierarchyScopeId> parameter;
    std::optional<HierarchyScopeId> holder;
    // The named blocks of `parameter` that declare the parameter (IEEE
    // 1800-2023 9.3.5), outermost first, by their names.
    std::vector<std::string> parameter_blocks;
};

struct Specialization {
    SpecializationId id;
    UnitId unit;
    ScopeId scope;
    InstanceOccurrenceId instance;
    Language language{Language::system_verilog};
    std::string library;
    std::string name;
    std::optional<SourceSpanId> source;
    std::vector<std::string> source_dependencies;
    std::vector<ParameterValue> parameters;
    std::vector<DeclarationId> callables;
    std::vector<ProcessOccurrenceId> processes;
    std::vector<ObjectId> objects;
    std::vector<ParamAssignScopes> param_assign_scopes;
};

struct Object {
    ObjectId id;
    SpecializationId specialization;
    ObjectKind kind{ObjectKind::signal};
    std::string name;
    HierarchyPathId path;
    std::optional<ValueId> declaration_value;
    TypeReference type;
    std::optional<SourceSpanId> source;
    std::optional<ObjectId> parent_object;
    std::uint64_t runtime_index{};
    std::uint64_t native_handle{};
    std::uint64_t width{};
    bool signed_value{};
    std::string external_type;
    // Declared in an unnamed block that declares items, or in a block within
    // one (IEEE 1800-2023 6.21, 9.3.5): the object has no hierarchical name,
    // so traces, debugger name tables and name lookups leave it out; `path`
    // is only its storage identity.
    bool no_hierarchical_name{};
    // `path` is the name relative to the root by which a single-root
    // design's object is also found: a lookup name, not a hierarchical name
    // (IEEE 1800-2023 21.7.2.3), so traces leave it out.
    bool root_relative_alias{};
    // The elaboration step that made the object for no declaration of the
    // source (a sampled value, an adapter, a delayed copy); `none` for a
    // declared object. VPI and traces list declared objects only (IEEE
    // 1800-2023 37.12, 21.7).
    support::GeneratedObjectOrigin origin{support::GeneratedObjectOrigin::none};
    // The scope that holds the object's name (gate BE H5); none for an
    // object with no hierarchical name (class storage, support storage).
    std::optional<HierarchyScopeId> scope;
};

struct Port {
    PortId id;
    InstanceOccurrenceId instance;
    ObjectId object;
    std::optional<DeclarationId> declaration;
    Direction direction{Direction::unknown};
    bool export_object{};
    bool writable{};
    std::optional<SourceSpanId> source;
};

struct Sensitivity {
    SensitivityId id;
    ProcessOccurrenceId process;
    ObjectId object;
    EdgeKind edge{EdgeKind::any};
};

struct Transaction {
    TransactionId id;
    ProcessOccurrenceId process;
    DriverId driver;
    ObjectId object;
    TransactionKind kind{TransactionKind::procedural};
    std::uint32_t offset{};
    std::uint32_t width{};
    bool whole{};
};

struct Driver {
    DriverId id;
    ProcessOccurrenceId process;
    ObjectId object;
    std::uint32_t offset{};
    std::uint32_t width{};
    bool whole{};
    std::vector<TransactionId> transactions;
};

struct ProcessOccurrence {
    ProcessOccurrenceId id;
    SpecializationId specialization;
    std::optional<ProcessId> source_process;
    // The concurrent assertion statement an assertion process was lowered
    // from (IEEE 1800-2023 37.49): the origin of its HIR statement.
    std::optional<OriginId> assertion;
    std::string name;
    std::optional<SourceSpanId> source;
    std::uint32_t runtime_index{};
    bool initialize{};
    bool observed { };
    bool reactive{};
    bool final{};
    std::vector<SensitivityId> sensitivities;
    std::vector<DriverId> drivers;
    std::vector<TransactionId> transactions;
    // A process the frontend generated for an assertion construct (IEEE
    // 1800-2023 16.12, 16.17): no VPI process (37.63).
    bool synthesized{};
    // A process VPI publishes under a name the tool made (the driver of a
    // procedural continuous assignment), hidden from iteration.
    bool generated_name{};
    // The scope that holds the process's name (gate BE H5): the occurrence
    // its maker named; none for a process of no scope.
    std::optional<HierarchyScopeId> scope;
};

/// The assertion controls of one design process (IEEE 1800-2023 20.11;
/// gate BE R5, F-BE-ASSERTSCOPE-DATA): the names of its control sites below
/// the process's scope, by the site number its control reads carry, and the
/// lists of its assertion control task calls, by the number their requests
/// carry, resolved to scopes.
/// What a run needs to know about the design's VHDL without decoding the
/// VHDL HIR, which a simulation from an artifact decodes only on demand
/// (REPLAN C2): recorded when the design is elaborated.
struct VhdlRunFacts {
    /// A synthesized PSL sampling process of a unit (VhdlPslExecution).
    std::uint8_t psl_sampling { };
    /// A subprogram declared FOREIGN (IEEE 1076-2019 20.2.4: VHPI).
    std::uint8_t foreign_subprograms { };
    /// The facts were recorded (a design elaborated before they existed
    /// has none: its run decodes the HIR to decide).
    std::uint8_t recorded { };
};

struct ProcessAssertionControls {
    struct Site {
        // Its assertion type (Table 20-6) and directive type (Table 20-7).
        std::uint32_t type{};
        std::uint32_t directive{};
        // The task or function and the named blocks between the process's
        // scope and the assertion, outermost first; the assertion's label
        // (empty for an unlabelled one).
        std::vector<std::string> blocks;
        std::string label;
    };
    struct Item {
        // The scopes the item is resolved from, nearest first (23.8).
        std::vector<HierarchyScopeId> bases;
        // The components below a base: named blocks, a task or function,
        // an assertion's label.
        std::vector<std::string> names;
        // The item as written, for messages.
        std::string text;
    };
    ProcessOccurrenceId process;
    // The process's own name in its scope (a concurrent assertion's label).
    std::string process_name;
    std::vector<Site> sites;
    std::vector<std::vector<Item>> lists;
};

struct Conversion {
    ConversionId id;
    ConversionKind kind{ConversionKind::ordinal_alias};
    HierarchyPathId path;
    ObjectId formal;
    ObjectId actual;
    std::optional<ProcessOccurrenceId> process;
    Direction direction{Direction::unknown};
    std::uint64_t formal_width{};
    std::uint64_t actual_width{};
    bool formal_signed{};
    bool actual_signed{};
    bool state_domain_changed{};
    std::optional<SourceSpanId> source;
};

struct Boundary {
    BoundaryId id;
    BoundaryKind kind{BoundaryKind::language_conversion};
    std::string name;
    HierarchyPathId path;
    std::optional<InstanceOccurrenceId> instance;
    std::optional<ObjectId> object;
    std::optional<PortId> port;
    std::optional<ProcessOccurrenceId> process;
    std::optional<ConversionId> conversion;
    std::uint64_t native_handle{};
    std::optional<SourceSpanId> source;
};

/// Parser-independent elaborated representation. Cross-record relationships
/// use stable semantic or DesignIR IDs; legacy runtime indices are retained
/// only as explicit adapter locators for the Task 8 consumer migration.
class DesignIr final {
public:
    [[nodiscard]] const HierarchyPathTable& hierarchy_paths() const noexcept;
    [[nodiscard]] std::string_view path(HierarchyPathId id) const;
    /// The hierarchical path of a scope: its ancestors' names and its own,
    /// joined by '.'.
    [[nodiscard]] std::string scope_path(HierarchyScopeId id) const;
    [[nodiscard]] HierarchyPathId top_path_id() const noexcept;
    [[nodiscard]] std::string_view top() const;
    [[nodiscard]] const std::vector<HierarchyPathId>& roots() const noexcept;
    [[nodiscard]] const std::vector<Specialization>&
    specializations() const noexcept;
    [[nodiscard]] const std::vector<InstanceOccurrence>&
    instances() const noexcept;
    [[nodiscard]] const std::vector<Object>& objects() const noexcept;
    [[nodiscard]] const std::vector<Port>& ports() const noexcept;
    [[nodiscard]] const std::vector<ProcessOccurrence>&
    processes() const noexcept;
    [[nodiscard]] const std::vector<Sensitivity>&
    sensitivities() const noexcept;
    [[nodiscard]] const std::vector<Driver>& drivers() const noexcept;
    [[nodiscard]] const std::vector<Transaction>&
    transactions() const noexcept;
    [[nodiscard]] const std::vector<Conversion>&
    conversions() const noexcept;
    [[nodiscard]] const std::vector<Boundary>& boundaries() const noexcept;
    [[nodiscard]] const std::vector<HierarchyScope>& scopes() const noexcept;
    [[nodiscard]] const std::vector<ProcessAssertionControls>&
    assertion_controls() const noexcept;
    [[nodiscard]] const VhdlRunFacts& vhdl_run_facts() const noexcept;

    HierarchyPathId& mutable_top() noexcept;
    std::vector<HierarchyPathId>& mutable_roots() noexcept;
    std::vector<Specialization>& mutable_specializations() noexcept;
    std::vector<InstanceOccurrence>& mutable_instances() noexcept;
    std::vector<Object>& mutable_objects() noexcept;
    std::vector<Port>& mutable_ports() noexcept;
    std::vector<ProcessOccurrence>& mutable_processes() noexcept;
    std::vector<Sensitivity>& mutable_sensitivities() noexcept;
    std::vector<Driver>& mutable_drivers() noexcept;
    std::vector<Transaction>& mutable_transactions() noexcept;
    std::vector<Conversion>& mutable_conversions() noexcept;
    std::vector<Boundary>& mutable_boundaries() noexcept;
    std::vector<HierarchyScope>& mutable_scopes() noexcept;
    std::vector<ProcessAssertionControls>& mutable_assertion_controls() noexcept;
    VhdlRunFacts& mutable_vhdl_run_facts() noexcept;

    /// Validate dense IDs and every internal DesignIR relationship.
    [[nodiscard]] bool valid() const noexcept;
    /// Also validate every relationship into the owning semantic model.
    [[nodiscard]] bool valid(const semantic::Model& model) const noexcept;
    /// Replace the local path owner after validating every stored handle.
    [[nodiscard]] bool rebind_path_table(HierarchyPathTable paths) noexcept;

private:
    HierarchyPathTable hierarchy_paths_;
    HierarchyPathId top_;
    std::vector<HierarchyPathId> roots_;
    std::vector<Specialization> specializations_;
    std::vector<InstanceOccurrence> instances_;
    std::vector<Object> objects_;
    std::vector<Port> ports_;
    std::vector<ProcessOccurrence> processes_;
    std::vector<Sensitivity> sensitivities_;
    std::vector<Driver> drivers_;
    std::vector<Transaction> transactions_;
    std::vector<Conversion> conversions_;
    std::vector<Boundary> boundaries_;
    std::vector<HierarchyScope> scopes_;
    std::vector<ProcessAssertionControls> assertion_controls_;
    VhdlRunFacts vhdl_run_facts_;
};

/// The paths of a design's scopes, each composed once from its parent's
/// (DesignIr::scope_path), for a reader that asks for many.
class ScopePaths final {
public:
    explicit ScopePaths(const DesignIr& design);
    [[nodiscard]] std::string_view operator()(HierarchyScopeId id);

private:
    const DesignIr& design_;
    std::vector<std::optional<std::string>> paths_;
};

} // namespace fsim::semantic::design
