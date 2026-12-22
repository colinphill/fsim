// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/hierarchy_path.hpp"
#include "fsim/runtime/scheduler.hpp"
#include "fsim/runtime/systemverilog_scalar.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace fsim::runtime {

struct TraceScopeId {
    std::uint64_t value { };
    friend bool operator==(TraceScopeId, TraceScopeId) = default;
};

struct TraceSignalId {
    std::uint64_t value { };
    friend bool operator==(TraceSignalId, TraceSignalId) = default;
};

struct TraceTypeId {
    std::uint64_t value { };
    friend bool operator==(TraceTypeId, TraceTypeId) = default;
};

struct TraceSourceId {
    std::uint64_t value { };
    friend bool operator==(TraceSourceId, TraceSourceId) = default;
};

enum class TraceSourceKind : std::uint8_t {
    Hdl,
    SystemC,
    Uvm,
    Debugger,
    Callback,
    Internal
};

enum class TraceLanguage : std::uint8_t {
    Unknown,
    Verilog,
    SystemVerilog,
    Vhdl,
    SystemC
};

struct TraceSourceMetadata {
    TraceSourceKind kind { TraceSourceKind::Hdl };
    TraceLanguage language { TraceLanguage::Unknown };
    std::string root_identity;
    std::string library;
    std::string owner_identity;
};

/// A hierarchy path whose spelling remains available independently of the
/// declaration model that produced it.
///
/// The path table is immutable and shared by value; the ID is local to that
/// table. Use view() when a string view is needed without copying the path.
class TracePathName final {
public:
    TracePathName() = default;
    TracePathName(const TracePathName&) = default;
    TracePathName(TracePathName&& other) noexcept;
    TracePathName& operator=(const TracePathName&) = default;
    TracePathName& operator=(TracePathName&& other) noexcept;

    [[nodiscard]] std::string_view view() const;
    [[nodiscard]] std::size_t size() const;
    [[nodiscard]] bool empty() const;
    [[nodiscard]] const char* data() const;
    [[nodiscard]] std::size_t find(char value) const;
    [[nodiscard]] std::size_t find(std::string_view value) const;
    [[nodiscard]] bool starts_with(std::string_view value) const;
    [[nodiscard]] bool ends_with(std::string_view value) const;
    [[nodiscard]] char operator[](std::size_t index) const;

    [[nodiscard]] operator std::string_view() const;
    [[nodiscard]] operator std::string() const;

    friend bool operator==(
        const TracePathName& left, const TracePathName& right);
    friend bool operator==(
        const TracePathName& left, std::string_view right);
    friend bool operator==(
        const TracePathName& left, const std::string& right);
    friend bool operator==(
        const TracePathName& left, const char* right);

private:
    TracePathName(
        semantic::HierarchyPathTable paths,
        semantic::HierarchyPathId id);

    semantic::HierarchyPathTable paths_;
    semantic::HierarchyPathId id_;

    friend class TraceDeclarationBuilder;
};

enum class TraceTypeKind : std::uint8_t {
    Packed,
    SystemVerilogScalar,
    SystemVerilogString,
    Enumeration,
  VhdlPhysical,
  VhdlTime,
  VhdlLogic9,
  TypedLeaf
};

/// The VCD var_type keyword a variable is declared with (IEEE 1800-2023
/// 21.7.2.1). A variable takes `real` for a real-family scalar and `wire`
/// otherwise unless its producer sets the kind of its source object.
enum class TraceVarKind : std::uint8_t {
    Wire,
    Tri,
    Triand,
    Trior,
    Trireg,
    Tri0,
    Tri1,
    Wand,
    Wor,
    Supply0,
    Supply1,
    Reg,
    Integer,
    Real,
    Realtime,
    Time,
    Event
};

/// The VCD keyword of `kind`.
[[nodiscard]] std::string_view trace_var_keyword(TraceVarKind kind) noexcept;

enum class TraceDeclarationKind : std::uint8_t {
    Variable,
    Alias
};

enum class TraceRegion : std::uint8_t {
    Snapshot,
    Preponed,
    Active,
    Inactive,
    NonblockingAssign,
    Observed,
    Reactive,
    Postponed,
    Callback
};

/// An instance of a design unit, or a block inside one (a generate
/// block, a named block, a VHDL block or process).
enum class TraceScopeKind : std::uint8_t {
    Instance,
    Block
};

struct TraceScopeDeclaration {
    TraceScopeId id;
    TraceScopeId parent;
    TraceSourceId source;
    std::string name;
    TracePathName path;
    TraceScopeKind kind { TraceScopeKind::Instance };
};

struct TraceTypeDeclaration {
    TraceTypeId id;
    TraceTypeKind kind { TraceTypeKind::Packed };
    std::size_t width { };
    SystemVerilogScalarKind scalar_kind { SystemVerilogScalarKind::None };
    std::string canonical_metadata;
};

struct TraceSourceDeclaration {
    TraceSourceId id;
    TraceSourceKind kind { TraceSourceKind::Hdl };
    TraceLanguage language { TraceLanguage::Unknown };
    std::string root_identity;
    std::string library;
    std::string owner_identity;
    TracePathName canonical_name;
};

struct TraceVariableDeclaration {
    TraceSignalId id;
    TraceScopeId scope;
    TraceTypeId type;
    TraceSourceId source;
    TracePathName hierarchical_name;
    std::string reference;
    TraceVarKind var_kind { TraceVarKind::Wire };
};

struct TraceAliasDeclaration {
    TraceSignalId id;
    TraceScopeId scope;
    TraceSignalId target;
    TraceSourceId source;
    TracePathName hierarchical_name;
    std::string reference;
    // Its own object's, its target's unless set (an input port of a
    // variable is a net, IEEE 1800-2023 23.2.2.3).
    TraceVarKind var_kind { TraceVarKind::Wire };
};

struct TraceDeclarationEntry {
    TraceSignalId id;
    TraceDeclarationKind kind { TraceDeclarationKind::Variable };
};

class TraceDeclarationModel final {
public:
    TraceDeclarationModel(const TraceDeclarationModel&) = default;
    TraceDeclarationModel(TraceDeclarationModel&&) noexcept = default;
    TraceDeclarationModel& operator=(const TraceDeclarationModel&) = default;
    TraceDeclarationModel& operator=(TraceDeclarationModel&&) noexcept = default;
    ~TraceDeclarationModel();

    [[nodiscard]] std::span<const TraceScopeDeclaration> scopes() const noexcept;
    [[nodiscard]] std::span<const TraceTypeDeclaration> types() const noexcept;
    [[nodiscard]] std::span<const TraceSourceDeclaration> sources() const noexcept;
    [[nodiscard]] std::span<const TraceVariableDeclaration> variables() const noexcept;
    [[nodiscard]] std::span<const TraceAliasDeclaration> aliases() const noexcept;
    [[nodiscard]] std::span<const TraceDeclarationEntry> entries() const noexcept;
    [[nodiscard]] const TraceVariableDeclaration& variable(TraceSignalId id) const;
    [[nodiscard]] const TraceAliasDeclaration& alias(TraceSignalId id) const;
    [[nodiscard]] const TraceTypeDeclaration& type(TraceTypeId id) const;
    [[nodiscard]] const TraceSourceDeclaration& source(TraceSourceId id) const;

private:
    struct Impl;
    explicit TraceDeclarationModel(std::shared_ptr<const Impl> impl);
    std::shared_ptr<const Impl> impl_;
    friend class TraceDeclarationBuilder;
};

/// A hierarchical name given by its components (gate BE H5): the names of
/// its scopes, outermost first, and its own reference. `path` is the whole
/// name, each component after the first preceded by '.'; a component may
/// hold a '.' of its own (an escaped identifier, IEEE 1800-2023 5.6.1).
struct TraceHierarchicalName {
    std::string_view path;
    std::span<const std::string_view> scopes;
    std::string_view reference;
};

class TraceDeclarationBuilder final {
public:
    TraceDeclarationBuilder();
    explicit TraceDeclarationBuilder(semantic::HierarchyPathTable paths);
    ~TraceDeclarationBuilder();
    TraceDeclarationBuilder(TraceDeclarationBuilder&&) noexcept;
    TraceDeclarationBuilder& operator=(TraceDeclarationBuilder&&) noexcept;
    TraceDeclarationBuilder(const TraceDeclarationBuilder&) = delete;
    TraceDeclarationBuilder& operator=(const TraceDeclarationBuilder&) = delete;

    [[nodiscard]] TraceSignalId add_variable(
        std::string_view hierarchical_name,
        std::size_t width,
        SystemVerilogScalarKind scalar_kind = SystemVerilogScalarKind::None,
        TraceSourceKind source_kind = TraceSourceKind::Hdl);
    [[nodiscard]] TraceSignalId add_typed_variable(
        std::string_view hierarchical_name,
        TraceTypeKind type_kind,
        std::size_t width,
        SystemVerilogScalarKind scalar_kind,
        std::string_view canonical_metadata,
        TraceSourceKind source_kind = TraceSourceKind::Hdl);
    [[nodiscard]] TraceSignalId add_typed_variable(
        std::string_view hierarchical_name,
        TraceTypeKind type_kind,
        std::size_t width,
        SystemVerilogScalarKind scalar_kind,
        std::string_view canonical_metadata,
        const TraceSourceMetadata& source_metadata);
    [[nodiscard]] TraceSignalId add_alias(
        std::string_view hierarchical_name,
        TraceSignalId target,
        TraceSourceKind source_kind = TraceSourceKind::Hdl);
    [[nodiscard]] TraceSignalId add_alias(
        std::string_view hierarchical_name,
        TraceSignalId target,
        const TraceSourceMetadata& source_metadata);
    /// The declarations above for a name given by its components; the
    /// string forms split their name at each '.'.
    [[nodiscard]] TraceSignalId add_variable(
        const TraceHierarchicalName& name,
        std::size_t width,
        SystemVerilogScalarKind scalar_kind = SystemVerilogScalarKind::None,
        TraceSourceKind source_kind = TraceSourceKind::Hdl);
    [[nodiscard]] TraceSignalId add_typed_variable(
        const TraceHierarchicalName& name,
        TraceTypeKind type_kind,
        std::size_t width,
        SystemVerilogScalarKind scalar_kind,
        std::string_view canonical_metadata,
        const TraceSourceMetadata& source_metadata);
    [[nodiscard]] TraceSignalId add_alias(
        const TraceHierarchicalName& name,
        TraceSignalId target,
        TraceSourceKind source_kind = TraceSourceKind::Hdl);
    [[nodiscard]] TraceSignalId add_alias(
        const TraceHierarchicalName& name,
        TraceSignalId target,
        const TraceSourceMetadata& source_metadata);
    /// The design's instance paths, in the builder's path table: a scope at
    /// none of them is a block. A model built without them has instance
    /// scopes only.
    void set_instance_paths(std::span<const semantic::HierarchyPathId> paths);
    /// The VCD var_type of a variable or alias this builder added
    /// (21.7.2.1).
    void set_var_kind(TraceSignalId variable, TraceVarKind kind);
    [[nodiscard]] TraceDeclarationModel freeze() &&;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

struct TraceEvent {
    TraceSignalId signal;
    SimulationTick time { };
    std::uint64_t delta { };
    TraceRegion region { TraceRegion::Active };
    std::uint64_t sequence { };
};

[[nodiscard]] bool trace_event_precedes(
    const TraceEvent& left,
    const TraceEvent& right) noexcept;

} // namespace fsim::runtime
