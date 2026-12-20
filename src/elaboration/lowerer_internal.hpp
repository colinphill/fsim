// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "elaborator_internal.hpp"
#include "hierarchy_sv_constant_evaluator.hpp"
#include "scoped_bindings.hpp"
#include "virtual_interface_definition.hpp"
#include "systemverilog_template_bindings.hpp"
#include "vhdl_lowering_index.hpp"
#include "fsim/support/builtin_method.hpp"
#include "fsim/support/coverage_option.hpp"
#include "fsim/support/process_method.hpp"
#include "fsim/support/dpi_identity.hpp"
#include "fsim/support/active_set.hpp"
#include "fsim/elaboration/callable_key.hpp"
#include "fsim/elaboration/coverage_hir_points.hpp"
#include "fsim/frontend/parser.hpp"
#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/support/vhdl_standard_declaration.hpp"
#include "fsim/support/vhdl_standard_enumeration.hpp"

#include <source_location>
#include <stdexcept>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <tuple>
#include <memory>
#include <set>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

namespace fsim::semantic::sv {
class ClassSpecializationIndex;
struct SpecializedClassProperty;
}

namespace fsim::elaboration {

class KeyContainerSink;

// NGF 36: a VHDL call's meaning is its typing record (marker, predefined
// attribute, resolved declaration), never its text; no VHDL call text starts
// with '@' (the intrinsic tags were removed, item 46). Always true; under
// FSIM_VERIFY_LOOKUP_INDEXES=1 a text starting with '@' is reported.
[[nodiscard]] bool hir_vhdl_call_text_unmarked(std::string_view text);

// A callable frame key reserved before its frame exists, so recursive calls
// in the body find the frame; the reservation is dropped when the frame is not
// created, so the key never names the index a later frame takes.
class CallableKeyReservation {
public:
    CallableKeyReservation() = default;
    CallableKeyReservation(const CallableKeyReservation&) = delete;
    CallableKeyReservation& operator=(const CallableKeyReservation&) = delete;
    ~CallableKeyReservation()
    {
        if (indices_ != nullptr) {
            indices_->erase(key_);
        }
    }
    void reserve(
        std::unordered_map<CallableKey, std::size_t, CallableKeyHash>& indices,
        CallableKey key)
    {
        indices_ = &indices;
        key_ = std::move(key);
    }
    void commit() noexcept { indices_ = nullptr; }

private:
    std::unordered_map<CallableKey, std::size_t, CallableKeyHash>* indices_ { };
    CallableKey key_;
};

// The value a function's result variable holds before its body assigns it:
// x for a 4-state type, 0 for a 2-state one, 'U' for a VHDL logic value.
[[nodiscard]] inline runtime::PackedLogic4 callable_default_value(
    const std::size_t width, const frontend::ValueDomain domain)
{
    if (domain == frontend::ValueDomain::Logic9) {
        return runtime::PackedLogic4::from_logic9_msb_string(
            std::string(width, 'U'));
    }
    return runtime::PackedLogic4(width,
        domain == frontend::ValueDomain::Bit2
                || domain == frontend::ValueDomain::Boolean
                || domain == frontend::ValueDomain::Integer
            ? runtime::Logic4::zero
            : runtime::Logic4::x);
}

// Restores a container to its size at construction.
template <typename Container>
class SizeRestoreGuard final {
public:
    explicit SizeRestoreGuard(Container& container)
        : container_ { container }
        , size_ { container.size() }
    {
    }

    SizeRestoreGuard(const SizeRestoreGuard&) = delete;
    SizeRestoreGuard& operator=(const SizeRestoreGuard&) = delete;

    ~SizeRestoreGuard() { container_.resize(size_); }

private:
    Container& container_;
    std::size_t size_;
};

template <typename Container>
SizeRestoreGuard(Container&) -> SizeRestoreGuard<Container>;

// Restores a variable to its value at construction.
template <typename Value>
class ValueRestoreGuard final {
public:
    explicit ValueRestoreGuard(Value& value)
        : value_ { value }
        , saved_ { value }
    {
    }

    ValueRestoreGuard(const ValueRestoreGuard&) = delete;
    ValueRestoreGuard& operator=(const ValueRestoreGuard&) = delete;

    ~ValueRestoreGuard() { value_ = std::move(saved_); }

private:
    Value& value_;
    Value saved_;
};

template <typename Value>
ValueRestoreGuard(Value&) -> ValueRestoreGuard<Value>;

// A `timescale or timeunit spelling such as "10ns" in femtoseconds.
[[nodiscard]] std::optional<std::uint64_t>
systemverilog_unit_time_scale_femtoseconds(std::string_view spelling) noexcept;

using frontend::ProcessKind;
using runtime::Logic4;
using runtime::PackedLogic4;
using namespace runtime::simir;
using namespace elaboration_detail;

// Whether `operation` may change the container register `container`
// (elaborated_design_static_kernel.cpp).
[[nodiscard]] bool hir_operation_writes_container(
    const Operation& operation, ContainerRegisterId container);

// The runtime report location of a source span: its file and first line
// and column.
// A SystemVerilog type after following typedefs and parameter bindings to
// a fixed point (a repeated type ends the walk).
[[nodiscard]] inline semantic::sv::TypeReference
fully_effective_systemverilog_type(
    const semantic::CompiledDesignResolver& resolver,
    semantic::sv::TypeReference type, const semantic::ScopeId scope)
{
    std::vector<semantic::sv::TypeReference> visited;
    for (;;) {
        auto effective = resolver.effective_systemverilog_type(type, scope);
        if (!effective || *effective == type
            || std::ranges::find(visited, *effective) != visited.end()) {
            break;
        }
        visited.push_back(type);
        type = std::move(*effective);
    }
    return type;
}

/// The scope path of a debug local of a call frame: the callable's
/// displayed name, when the frame has one.
[[nodiscard]] inline std::vector<std::string> callee_debug_scope_path(
    const std::string& callee)
{
    return callee.empty() ? std::vector<std::string> { }
                          : std::vector<std::string> { callee };
}

[[nodiscard]] inline SourceLocation runtime_source_location(
    const frontend::SourceSpan& span)
{
    // Consecutive statements come from one file. The cache holds its own
    // SourceName copy, so the compared address names a live string and
    // cannot alias a freed buffer.
    thread_local frontend::SourceName cached_name;
    thread_local InternedString cached_path;
    if (&cached_name.str() != &span.source_name.str()) {
        cached_name = span.source_name;
        cached_path = InternedString { span.source_name.str() };
    }
    return SourceLocation {
        cached_path,
        static_cast<std::uint32_t>(span.begin.line),
        static_cast<std::uint32_t>(span.begin.column),
    };
}

[[nodiscard]] std::optional<double>
systemverilog_real_literal(std::string_view spelling) noexcept;
[[nodiscard]] std::optional<runtime::simir::RandomDistributionKind>
systemverilog_random_distribution_kind(support::SystemTf routine) noexcept;
[[nodiscard]] bool systemverilog_sampled_value_call(
    support::SystemTf routine) noexcept;
[[nodiscard]] bool systemverilog_sampled_value_preserves_signal(
    support::SystemTf routine) noexcept;
// A call of the STD.STANDARD TO_STRING, TO_OSTRING or TO_HSTRING (IEEE
// 1076-2019 16.3, their aliases included) or of the implicit TO_STRING of a
// type (5.7), as typing stored it (12.5): a STRING (never by its spelling).
[[nodiscard]] bool vhdl_standard_string_call(
    const semantic::vhdl::Expression& call) noexcept;
// The static range constraint of an integer subtype, if it has one.
[[nodiscard]] std::optional<frontend::IntegerRange> vhdl_integer_range(
    const semantic::vhdl::SubtypeIndication& subtype);
// STD.ENV's TIME_RECORD (vhdl_environment_types.cpp): the type `owner`
// denotes through a subtype chain, invalid when it is another type.
[[nodiscard]] semantic::TypeId vhdl_environment_time_record_type(
    const semantic::SpecializedHirUnit& specialization,
    const semantic::vhdl::SubtypeIndication& owner);
[[nodiscard]] bool vhdl_environment_time_record_subtype(
    const semantic::SpecializedHirUnit&,
    const semantic::vhdl::SubtypeIndication&,
    semantic::ScopeId use_scope);
// An access type of the precompiled standard library: STD.TEXTIO.LINE
// (native) or one STD.ENV declares (DIRECTORY_ITEMS, CALL_PATH_VECTOR_PTR,
// IEEE 1076-2019 16.5), whose values fsim's native operations build.
[[nodiscard]] bool vhdl_standard_library_access_type(
    const semantic::SpecializedHirUnit&,
    const semantic::vhdl::TypeDefinition&);
[[nodiscard]] bool hir_vhdl_unshadowed_integer_vector(
    const semantic::vhdl::SubtypeIndication&,
    semantic::ScopeId use_scope,
    const semantic::CompiledDesignResolver& resolver);
[[nodiscard]] semantic::vhdl::BuiltinTypeIdentity
hir_vhdl_standard_array_builtin_type(
    const semantic::vhdl::SubtypeIndication&,
    semantic::ScopeId use_scope,
    const semantic::CompiledDesignResolver& resolver);
// The access value whose designated object the name `node` (an indexed,
// slice or selected-element name and its prefixes) selects a part of: the
// prefix at the nearest dereference typing stored on the name or a prefix
// of it, or the operand of an explicit `.all` (IEEE 1076-2019 8.1, 8.3);
// none when no prefix is dereferenced (lowerer_hir_vhdl_access.cpp).
[[nodiscard]] std::optional<semantic::ExpressionId>
hir_dereferenced_access_value(const semantic::SpecializedHirUnit&,
    const semantic::vhdl::Expression& node);

[[nodiscard]] constexpr bool use_systemverilog_timeformat_width(
    const std::uint32_t minimum_width,
    const bool suppress_leading_zero) noexcept
{
    return minimum_width == 0U && !suppress_leading_zero;
}

struct VhdlVitalNamedConstant {
    std::string canonical_name;
    std::size_t default_width { };
    frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
    bool exact_width { };
    std::optional<PackedLogic4> value;
};

/// Resolve a compiler-owned VITAL named constant. User declarations continue
/// to shadow the governed package surface; a missing value means the supplied
/// contextual width does not satisfy the constant's VITAL type.
[[nodiscard]] std::optional<VhdlVitalNamedConstant>
resolve_vhdl_vital_named_constant(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression,
    std::size_t contextual_width,
    const semantic::CompiledDesignResolver& resolver);
/// The same over a resolver of the specialization alone.
[[nodiscard]] std::optional<VhdlVitalNamedConstant>
resolve_vhdl_vital_named_constant(
    const semantic::SpecializedHirUnit& specialization,
    semantic::ExpressionId expression,
    std::size_t contextual_width);

/// An internal container-method call (`sv_container_size`,
/// `sv_container_pop_front` ...; payload: the container property): `size()`
/// (a 32-bit int) or `pop_front()` (a 64-bit two-state element handle) of
/// a container held by an object (IEEE 1800-2017 7.5.1, 7.10.2).
struct SvContainerMethodCall {
    bool pop_front { };
    std::string_view container;
    // `sum`, `product`, `and`, `or` or `xor` for an array reduction (7.12.3),
    // lowered as the same method of an array named directly.
    std::optional<support::BuiltinMethod> reduction;
    // `pop_back()` rather than `pop_front()` (7.10.2.7).
    bool pop_back { };

    [[nodiscard]] std::size_t result_width() const noexcept
    {
        return pop_front ? 64U : 32U;
    }
    [[nodiscard]] frontend::ValueDomain result_domain() const noexcept
    {
        return pop_front ? frontend::ValueDomain::Bit2
                         : frontend::ValueDomain::Integer;
    }
};

[[nodiscard]] inline std::optional<SvContainerMethodCall>
sv_container_method_call(const support::ExpressionMarker marker,
    const std::string_view container) noexcept
{
    using Marker = support::ExpressionMarker;
    switch (marker) {
    case Marker::sv_container_pop_front:
        return SvContainerMethodCall { true, container, { } };
    case Marker::sv_container_pop_back:
        return SvContainerMethodCall { true, container, { }, true };
    case Marker::sv_container_size:
        return SvContainerMethodCall { false, container, { } };
    case Marker::sv_container_sum:
        return SvContainerMethodCall { false, container,
            support::BuiltinMethod::sum };
    case Marker::sv_container_product:
        return SvContainerMethodCall { false, container,
            support::BuiltinMethod::product };
    case Marker::sv_container_and:
        return SvContainerMethodCall { false, container,
            support::BuiltinMethod::reduce_and };
    case Marker::sv_container_or:
        return SvContainerMethodCall { false, container,
            support::BuiltinMethod::reduce_or };
    case Marker::sv_container_xor:
        return SvContainerMethodCall { false, container,
            support::BuiltinMethod::reduce_xor };
    default:
        return std::nullopt;
    }
}

// The width of an unsized decimal literal whose value needs more than 64
// bits: its significant bits plus a sign bit, as an unsized decimal number
// is signed and at least 32 bits (IEEE 1800-2017 5.7.1). Empty for other
// text.
[[nodiscard]] std::optional<std::size_t> wide_unsized_decimal_width(
    std::string_view text);

// HIR kind names for lowering diagnostics.
[[nodiscard]] std::string_view hir_statement_kind_name(
    semantic::sv::StatementKind kind) noexcept;
[[nodiscard]] std::string_view hir_statement_kind_name(
    semantic::vhdl::StatementKind kind) noexcept;
[[nodiscard]] std::string_view hir_expression_kind_name(
    semantic::sv::ExpressionKind kind) noexcept;
[[nodiscard]] std::string_view hir_expression_kind_name(
    semantic::vhdl::ExpressionKind kind) noexcept;

// The names of an assertion below the scope of its process (IEEE 1800-2023
// 20.11): the task or function and named blocks around it, outermost first,
// and its label (empty when it has none).
struct HirAssertionControlName {
    std::vector<std::string> blocks;
    std::string label;
};

// One lowered body of a package-level VHDL function, numbered as in the
// process that lowered it: the operations from the body's entry, the
// registers they allocated, and the frame registers they read, so a later
// process with a frame of the same key renumbers it instead of lowering the
// body again (Lowerer::replay_hir_callable_body).
struct HirCallableBodyRecording {
    using RegisterId = runtime::simir::RegisterId;
    struct Register {
        std::size_t width { };
        frontend::ValueDomain domain { };
        friend bool operator==(const Register&, const Register&) = default;
    };
    // A captured scalar range of the body (HirVhdlCapturedScalarRange):
    // every field, so a replayed body keeps a run-time direction and REAL
    // bounds.
    struct ScalarRange {
        semantic::SourceSpanId source;
        RegisterId left { };
        RegisterId right { };
        bool descending { };
        std::optional<RegisterId> ascending { };
        bool real { };
    };
    runtime::simir::InstructionIndex target { };
    RegisterId register_begin { };
    // The first register of the body's declarative part; it and those
    // after it are saved across a recursive invocation.
    RegisterId invocation_begin { };
    std::vector<Register> registers;
    // The frame's result, then its arguments.
    std::vector<RegisterId> frame_registers;
    std::vector<Register> frame_register_shapes;
    std::vector<runtime::simir::Operation> operations;
    // The body's local registers beyond the enclosing process's, which a
    // subprogram declared in the body reads.
    std::vector<std::pair<std::uint32_t, RegisterId>> body_registers;
    std::vector<ScalarRange> scalar_ranges;
    // Each debug local name the body took, in order: the declaration, its
    // simple name and the name it got, which depends on the names the
    // process already holds (Lowerer::hir_callable_debug_local_name).
    struct DebugName {
        semantic::DeclarationId declaration;
        std::string name;
        std::string result;
        // A formal's debug name takes the frame's invocation identity on a
        // collision (lower_hir_callable_body) rather than
        // hir_callable_debug_local_name's suffix.
        bool formal { };
    };
    std::vector<DebugName> debug_names;
    // The debug locals the body added, each with the index of its name.
    std::vector<std::pair<std::size_t, runtime::simir::DebugLocal>>
        debug_locals;
    // The frame-local table entries the body added, each with the simple
    // name its `<subprogram>.<name>` is made from
    // (Lowerer::hir_frame_local_name).
    std::vector<std::pair<std::string, runtime::simir::DebugLocal>>
        frame_locals;
    // The declaration each local the body added belongs to, by its index in
    // `debug_locals` or `frame_locals` (Process::call_frames).
    struct LocalBinding {
        semantic::DeclarationId declaration;
        bool frame_table { };
        std::size_t index { };
    };
    std::vector<LocalBinding> local_bindings;
    // The slots of the values the body's system function calls with state
    // returned (probe-only; named by the call's position, so a replay keeps
    // the names).
    std::vector<runtime::simir::DebugLocal> call_values;
    std::vector<runtime::simir::ExpressionProfile> expression_profiles;
};

// Whether two recordings in one numbering hold the same body.
[[nodiscard]] bool same_hir_callable_body(
    const HirCallableBodyRecording& left,
    const HirCallableBodyRecording& right);

// The predefined ordering or concatenation of a one-dimensional array type
// (IEEE 1076-2019 9.2.3, 9.2.5) an operator expression applies, as typing
// stored it; none for any other operation and for an overload
// (lowerer_hir_vhdl_shaped.cpp).
[[nodiscard]] semantic::vhdl::PredefinedOperation predefined_array_operation(
    const semantic::vhdl::Expression& expression);
// The STD.ENV simulator API a native STD.ENV declaration is (IEEE 1076-2019
// 16.5), by its native identity; none for any other entry
// (lowerer_hir_callable.cpp).
[[nodiscard]] frontend::VhdlSimulatorApi std_env_native_api(
    const semantic::VhdlNativeIntrinsic& entry) noexcept;
// The one STD.ENV simulator API every candidate is (the overloads of one
// designator share it, 16.5); none when a candidate is not a native STD.ENV
// declaration or the candidates differ.
[[nodiscard]] frontend::VhdlSimulatorApi std_env_candidates_api(
    const semantic::SpecializedHirUnit& unit,
    std::span<const semantic::DeclarationId> candidates);

// Shareable bodies lower as the design's subprogram programs (gate BF P1;
// lowerer_hir_shared_subprogram.cpp); always, since REPLAN C1.
[[nodiscard]] bool shared_subprograms_enabled() noexcept;

class Lowerer;

// The instance a call of an interface or module-instance callable runs on:
// a port or handle name written in the calling scope, or the absolute path
// of an instance already resolved.
struct InterfaceReceiver {
    enum class Kind : std::uint8_t { none, name, instance_path };

    Kind kind { };
    std::string text;
    // The instance's occurrence, when the path was resolved to one (gate BE
    // H3); the walk of a hierarchical name in the callee starts there.
    std::optional<OccurrenceId> occurrence { };
    // A receiver through a virtual interface handle (`vif.t()`,
    // `vif.sub.f()`, IEEE 1800-2023 25.9): the handle's declaration and the
    // nested interface instances after it, from the call's analysis record
    // (gate BE R5); the text above only verifies them.
    std::optional<semantic::DeclarationId> virtual_handle { };
    // The class object whose property the handle is (`obj.vif.t()`, 8.4);
    // none for a variable or the method's own object's property.
    std::optional<semantic::DeclarationId> virtual_object { };
    std::vector<std::string> virtual_steps { };
    // The call's analysis record starts at an interface port of the
    // calling unit (HierarchicalStart::interface_port, 25.5): the members
    // its body names are the ones that port connects in every instance of
    // the unit, roles a process template binds (REPLAN R5 S7).
    bool through_interface_port { };

    [[nodiscard]] static InterfaceReceiver named(std::string_view name)
    {
        return name.empty()
            ? InterfaceReceiver { }
            : InterfaceReceiver { Kind::name, std::string { name } };
    }
    [[nodiscard]] static InterfaceReceiver instance(std::string path)
    {
        return path.empty()
            ? InterfaceReceiver { }
            : InterfaceReceiver { Kind::instance_path, std::move(path) };
    }
    [[nodiscard]] bool empty() const noexcept { return kind == Kind::none; }
    [[nodiscard]] bool is_instance_path() const noexcept
    {
        return kind == Kind::instance_path;
    }
    // The instance path the receiver designates when it is written in the
    // scope `hierarchy`.
    [[nodiscard]] std::string path_from(std::string_view hierarchy) const
    {
        return kind == Kind::instance_path
            ? text
            : std::string { hierarchy } + "." + text;
    }
    // Adds the parts that tell receivers apart in frame keys: the
    // instance's occurrence (gate BE 46-BE), else the receiver's path.
    void add_key(CallableKey& key) const
    {
        if (occurrence) {
            key.add(CallableKey::Part::receiver_occurrence,
                static_cast<unsigned>(kind), occurrence->value());
            return;
        }
        key.add(CallableKey::Part::receiver_path, static_cast<unsigned>(kind));
        key.add_identifier(CallableKey::Part::receiver_path, text);
    }
    // The occurrence is the path's: receivers compare by path.
    [[nodiscard]] friend bool operator==(
        const InterfaceReceiver& left, const InterfaceReceiver& right) noexcept
    {
        return left.kind == right.kind && left.text == right.text;
    }
};

// Thrown where lowering on a thread of the parallel lowering stage would
// write the shared design (objects, generated processes, in-place records,
// the builder's package object memos): the work item is discarded and
// lowered again, serially, at its merge point. Not a std::exception, so no
// `catch (const std::exception&)` on the lowering path takes it.
struct DesignWriteRefused final { };

// Refuses design writes on this thread for its scope.
class DesignWriteRefusalScope final {
public:
    DesignWriteRefusalScope() noexcept;
    ~DesignWriteRefusalScope();
    DesignWriteRefusalScope(const DesignWriteRefusalScope&) = delete;
    DesignWriteRefusalScope& operator=(const DesignWriteRefusalScope&)
        = delete;

private:
    bool previous_;
};

// Called before every design write lowering makes: counts it on this
// thread (ScopedLoweringEntryProfile) and throws DesignWriteRefused inside a
// DesignWriteRefusalScope.
void note_design_write();
[[nodiscard]] std::size_t design_writes_noted() noexcept;

// A fresh number for each Lowerer (ScopedLoweringEntryProfile).
[[nodiscard]] std::uint64_t next_lowerer_profile_serial() noexcept;

// FSIM_PROFILE_PHASES: wall time inside the hierarchy builder's lowering
// entry points, outermost calls only, by kind (processes and concurrent
// statements, port actuals), so the hierarchy walk splits into lowering and
// the rest; how many outermost entries add design signals, containers,
// strings or generated processes, ask for package objects, or reach a
// design write (note_design_write); and the process time per Lowerer, whose
// lowerings run in order (its callable invocation counter), as the
// makespan of 8 workers given whole Lowerers longest first.
class ScopedLoweringEntryProfile final {
public:
    enum class Kind : unsigned { process, actual };

    ScopedLoweringEntryProfile(Kind kind, const Lowerer& lowerer) noexcept;
    ~ScopedLoweringEntryProfile();
    ScopedLoweringEntryProfile(const ScopedLoweringEntryProfile&) = delete;
    ScopedLoweringEntryProfile& operator=(const ScopedLoweringEntryProfile&) = delete;

    // Prints `fsim-profile: hierarchy-lowering` and resets the totals.
    static void report_and_reset();

private:
    Kind kind_;
    const Lowerer& lowerer_;
    bool outermost_ { };
    std::chrono::steady_clock::time_point start_;
    std::array<std::size_t, 6> allocations_ { };
};

// A lowering table keyed by hierarchy path text (gate BE H3/H6): reads it
// as the map it views, and each lookup that finds a key prints the call
// site on the hir-hierarchical trace channel. The occurrence keys replace
// every site it prints; H6 deletes the tables when it prints nothing.
template <typename Map>
class PathKeyedTableView {
public:
    PathKeyedTableView() = default;
    PathKeyedTableView(const Map* map) noexcept : map_ { map } { }
    PathKeyedTableView& operator=(const Map* map) noexcept
    {
        map_ = map;
        return *this;
    }
    [[nodiscard]] bool operator==(std::nullptr_t) const noexcept
    {
        return map_ == nullptr;
    }
    [[nodiscard]] explicit operator bool() const noexcept
    {
        return map_ != nullptr;
    }
    [[nodiscard]] const PathKeyedTableView* operator->() const noexcept
    {
        return this;
    }
    [[nodiscard]] const Map& operator*() const noexcept { return *map_; }
    [[nodiscard]] const Map* get() const noexcept { return map_; }
    [[nodiscard]] typename Map::const_iterator find(const std::string& key,
        const std::source_location where
        = std::source_location::current()) const
    {
        const auto found = map_->find(key);
        if (found != map_->end()) {
            note(key, where);
        }
        return found;
    }
    [[nodiscard]] bool contains(const std::string& key,
        const std::source_location where
        = std::source_location::current()) const
    {
        const auto found = map_->contains(key);
        if (found) {
            note(key, where);
        }
        return found;
    }
    [[nodiscard]] typename Map::const_iterator begin() const noexcept
    {
        return map_->begin();
    }
    [[nodiscard]] typename Map::const_iterator end() const noexcept
    {
        return map_->end();
    }
    // A scan of the whole table (no key): the site, once per call.
    void note_scan(const std::source_location where
        = std::source_location::current()) const
    {
        note("<scan>", where);
    }

private:
    static void note(const std::string& key, const std::source_location& where)
    {
        if (support::trace_enabled(support::TraceChannel::hir_hierarchical)) {
            support::trace(support::TraceChannel::hir_hierarchical,
                "path table: " + std::string { where.file_name() } + ":"
                    + std::to_string(where.line()) + " '" + key + "'");
        }
    }

    const Map* map_ { };
};

class Lowerer final {
public:
    Lowerer(
        ElaboratedDesign& design,
        const SignalBindings& signals,
        const ReadOnlySignalBindings& read_only_signals,
        const StringObjectBindings& string_objects,
        const ReadOnlyStringBindings& read_only_string_objects,
        const ContainerObjectBindings& container_objects,
        const ReadOnlyContainerBindings& read_only_container_objects,
        std::vector<Diagnostic>& diagnostics);

    /// Select the parser-independent working HIR for subsequent ID-based
    /// lowering. The caller retains ownership for the lifetime of this
    /// Lowerer.
    void set_specialized_hir_unit(
        const semantic::SpecializedHirUnit* unit) noexcept;
    // The module instance whose module-level SystemVerilog function bodies
    // this Lowerer may record and replay (unit_callable_body_scope_); set
    // after the specialization, which every lowering of the instance shares
    // apart from generate identities.
    void set_unit_callable_body_scope(std::string_view instance);
    void set_ancestor_systemverilog_specializations(
        const std::vector<const semantic::SpecializedHirUnit*>* contexts)
        noexcept;
    void set_hir_container_declaration_bindings(
        const ContainerDeclarationBindings* bindings) noexcept;
    // The elaborated occurrence whose processes this Lowerer lowers (gate
    // BE, Block H1); its path is the `hierarchy` they are lowered with.
    void set_occurrence(const std::optional<OccurrenceId> occurrence) noexcept
    {
        occurrence_ = occurrence;
    }
    // The occurrence the processes it lowers belong to (gate BE H5).
    [[nodiscard]] std::optional<OccurrenceId> occurrence() const noexcept
    {
        return occurrence_;
    }
    // The signals that local ports of a component bound with a port map
    // denote while the binding map's conversions are lowered (IEEE
    // 1076-2019 14.5.4, 7.3.2.1): the instance's actual of each local port,
    // and the bound entity's port a formal conversion reads. Keyed by
    // declaration; the caller keeps the map alive.
    using VhdlDeclarationSignals
        = std::unordered_map<std::uint32_t, SignalId>;
    void set_hir_vhdl_declaration_signals(
        const VhdlDeclarationSignals* signals) noexcept
    {
        hir_vhdl_declaration_signals_ = signals;
    }
    // Under code coverage, the state machines that lowered case statements
    // infer are recorded in `fsm_drafts` by process.
    void set_hir_code_coverage_context(const CoverageHirContext* coverage,
        bool module, CoverageFsmDrafts* fsm_drafts) noexcept;
    void set_hir_code_coverage_active(bool active) noexcept;
    [[nodiscard]] bool hir_code_coverage_enabled() const noexcept
    {
        return coverage_hir_context_ != nullptr;
    }
    using HirInstanceUnits = std::unordered_map<std::string,
        std::shared_ptr<const semantic::SpecializedHirUnit>>;
    // BD2 E1 R2d: the interface-handle table is always the builder's
    // SystemVerilogInterfaceHandleMap, whose reverse index (handle -> paths)
    // the lowering lookups use; no plain-map overload exists.
    void set_systemverilog_interface_handles(
        const SystemVerilogInterfaceHandleMap* const handles,
        const std::unordered_map<std::string,
            SystemVerilogInterfaceInstanceType>* const types = nullptr,
        const HirInstanceUnits* const instance_units = nullptr,
        const InterfaceExportMap* const exports = nullptr,
        const std::unordered_set<std::string>* const design_element_instances
        = nullptr) noexcept
    {
        systemverilog_interface_handle_index_ = handles;
        set_systemverilog_interface_tables(
            static_cast<const std::unordered_map<std::string, std::uint64_t>*>(
                handles),
            types, instance_units, exports, design_element_instances);
    }
    // The builder's occurrence-keyed interface tables (gate BE H2/H3).
    void set_occurrence_interface_tables(
        const OccurrenceInterfaceTables* const tables) noexcept
    {
        occurrence_interface_tables_ = tables;
    }
    // The reverse index of the interface-handle table: a table without its
    // index is a setup error (every setter caller passes the builder's map).
    [[nodiscard]] const SystemVerilogInterfaceHandleMap&
    hir_interface_handle_index() const
    {
        if (systemverilog_interface_handle_index_ == nullptr) {
            throw std::logic_error {
                "interface handles without their reverse index"
            };
        }
        return *systemverilog_interface_handle_index_;
    }
    // The design's VHDL lowering index, which the caller owns and this
    // lowerer fills on first use.
    void set_vhdl_lowering_index(VhdlLoweringIndex* index) noexcept
    {
        shared_vhdl_lowering_index_ = index;
    }
    // Design-wide disable target labels (named blocks and tasks that a
    // disable statement may name from another process) and the labels a
    // disable may legally name.
    void set_disable_labels(
        const std::unordered_set<std::string>* targets,
        const std::unordered_set<std::string>* declared) noexcept;
    // The interface type bound to a generic `interface` port of this
    // instance, or empty.
    // `occurrence`: the interface instance the receiver names, by its
    // analysis record (gate BE R3 port half); the path text verifies it.
    [[nodiscard]] std::string hir_generic_interface_type(
        std::string_view receiver,
        std::optional<OccurrenceId> occurrence = std::nullopt) const;
    void diagnose_hir_systemverilog_file_process(
        semantic::ProcessId process, std::string_view hierarchy = { });
    [[nodiscard]] std::optional<semantic::SourceSpanId>
    hir_vhdl_unspecified_inference_failure(
        semantic::ProcessId process) const;
    [[nodiscard]] std::optional<Process> lower_hir_process(
        semantic::ProcessId process,
        frontend::Language language,
        std::string_view hierarchy);
    // The dormant UVM dispatch process of the design (see
    // lower_uvm_api_dispatch); nullopt when it cannot be lowered.
    [[nodiscard]] std::optional<Process> lower_uvm_api_process(
        frontend::Language language, std::string_view hierarchy);
    [[nodiscard]] bool design_has_uvm_component() const
    {
        return hir_design_uses_uvm_library();
    }
    // Whether a specialized unit (and so the compiled design) is set:
    // design_has_uvm_component answers for the design only then.
    [[nodiscard]] bool has_specialized_hir_unit() const noexcept
    {
        return specialized_hir_unit_ != nullptr;
    }
    [[nodiscard]] bool diagnose_hir_vhdl_block_guard(
        semantic::ExpressionId expression);
    [[nodiscard]] std::optional<semantic::SourceSpanId>
    hir_vhdl_unspecified_inference_failure(
        semantic::StatementId statement) const;
    [[nodiscard]] std::optional<Process>
    lower_hir_concurrent_statement(
        semantic::StatementId statement,
        frontend::Language language,
        std::string_view hierarchy,
        std::size_t order,
        std::optional<semantic::ExpressionId> enclosing_vhdl_guard
        = std::nullopt);
    [[nodiscard]] std::optional<SignalId>
    hir_concurrent_port_signal(semantic::DeclarationId declaration) const;
    // The interface instance occurrence this instance's interface port
    // `formal` connects (IEEE 1800-2023 25.5), by the port binding table;
    // none for another declaration or outside an instance's own lowering.
    [[nodiscard]] std::optional<OccurrenceId> hir_interface_port_occurrence(
        semantic::DeclarationId formal) const;
    // The signal of member `member` of the interface `formal` connects, and
    // every member signal of it with its declaration, in the interface's
    // declaration order (process template roles, REPLAN R5 S7).
    [[nodiscard]] std::optional<SignalId> hir_interface_port_member_signal(
        semantic::DeclarationId formal, semantic::DeclarationId member) const;
    [[nodiscard]] std::vector<std::pair<semantic::DeclarationId, SignalId>>
    hir_interface_port_member_signals(semantic::DeclarationId formal) const;
    using HirConcurrentContainerElementSignal
        = SystemVerilogTemplateElementSignalBinding;
    /// Return a complete, validated per-element signal map for one exact
    /// SystemVerilog container declaration. An empty result keeps the cache
    /// on ordinary lowering when the declaration has no eligible alias.
    [[nodiscard]] std::vector<HirConcurrentContainerElementSignal>
    hir_concurrent_container_element_signals(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] bool hir_concurrent_signal_read_only(
        SignalId signal) const noexcept;
    [[nodiscard]] bool has_generated_processes() const noexcept;
    // The processes generated so far, and dropping those generated after a
    // count (a class lowering discarded for an exact one, REPLAN R5 S3).
    [[nodiscard]] std::size_t generated_process_count() const noexcept
    {
        return generated_processes_.size();
    }
    void discard_generated_processes_from(std::size_t count);
    // A process template's class lowering (REPLAN R5 S3): `unit` replaces
    // the instance's specialization (caches of either never serve the
    // other); its run-time generics load the value `instance` gives them.
    // `instance` null ends the class lowering.
    void set_hir_class_lowering(const semantic::SpecializedHirUnit* unit,
        const semantic::SpecializedHirUnit* instance);
    // Each context-generic load of the last class lowering: the register
    // it loads and the name expression whose value it is.
    struct HirContextGenericLoad {
        RegisterId destination { };
        semantic::ExpressionId expression;
    };
    [[nodiscard]] std::vector<HirContextGenericLoad>
    take_hir_context_generic_loads() noexcept
    {
        return std::exchange(hir_context_generic_loads_, { });
    }
    void reset_hir_callable_invocation_identity(
        const std::uint32_t value) noexcept
    {
        next_callable_invocation_identity_ = value;
    }
    /// Design signals, containers and strings, generated processes, package
    /// object requests and this thread's design writes, so far
    /// (ScopedLoweringEntryProfile).
    [[nodiscard]] std::array<std::size_t, 6> profile_allocation_counts()
        const noexcept;
    [[nodiscard]] std::uint64_t profile_serial() const noexcept
    {
        return profile_serial_;
    }
    // SystemVerilog hierarchical references (IEEE 1800-2017 23.6-23.8)
    // resolved, or missed, since the last reset. A process that missed one
    // may be lowered again once more of the hierarchy exists; a process
    // that used one must not become a shared process template.
    void reset_hierarchical_reference_state() noexcept
    {
        hierarchical_reference_used_ = false;
        hierarchical_signal_reference_used_ = false;
        hierarchical_reference_missed_ = false;
        hir_class_dispatch_deferred_ = false;
    }
    [[nodiscard]] bool hierarchical_reference_used() const noexcept
    {
        return hierarchical_reference_used_;
    }
    // A signal found through a hierarchical name (23.6-23.8) since the last
    // reset: a process template takes it only as a role its instances bind
    // (their own declarations, or members of the interfaces their interface
    // ports connect: REPLAN R5 S7); hierarchical_reference_used() counts
    // every other kind of hierarchical reference.
    [[nodiscard]] bool hierarchical_signal_reference_used() const noexcept
    {
        return hierarchical_signal_reference_used_;
    }
    // The source of the first component of an interface instance a
    // continuous assignment reaches through a virtual interface (`vif.d`,
    // `vifs[0].d`, `obj.vif.d`, `vif.f()`): IEEE 1800-2023 25.9 allows such
    // components only in procedural statements. Decided by the records
    // (gate BE R5).
    [[nodiscard]] std::optional<frontend::SourceSpan>
    hir_continuous_virtual_interface_component(
        semantic::StatementId statement) const;
    // Whether `vif.m` starts at a virtual interface handle, its type
    // written or named by a typedef (IEEE 1800-2023 6.18, 25.9).
    [[nodiscard]] bool hir_starts_at_virtual_interface(
        const semantic::sv::HierarchicalName& name) const;
    // Whether the expression reaches a component of an interface instance
    // through a virtual interface handle (IEEE 1800-2023 25.9).
    [[nodiscard]] bool hir_through_virtual_interface(
        const semantic::sv::Expression& source) const;
    // The first expression under `pending` that reaches a component through
    // a virtual interface handle.
    [[nodiscard]] std::optional<frontend::SourceSpan>
    hir_virtual_interface_component_in(
        std::vector<semantic::ExpressionId> pending) const;
    [[nodiscard]] bool hierarchical_reference_missed() const noexcept
    {
        return hierarchical_reference_missed_;
    }
    // The construct or lowering step that last rejected the process being
    // lowered, for the caller's FSIM-ELAB-HIR-001 report.
    [[nodiscard]] const std::optional<std::string>&
    hir_lowering_rejection() const noexcept
    {
        return hir_lowering_rejection_;
    }
    // Whether the caller retries a process that misses a hierarchical
    // reference once the unit's instances exist.
    void set_hierarchical_reference_retry(const bool retry) noexcept
    {
        hierarchical_reference_retry_ = retry;
    }
    // Whether calls may invoke the design's subprogram programs
    // (hir_shared_subprogram); off for a program that runs elsewhere than
    // in the design's interpreter.
    void set_shared_subprograms_allowed(const bool allowed) noexcept
    {
        hir_shared_subprograms_allowed_ = allowed;
    }
    [[nodiscard]] std::uint32_t next_hir_callable_invocation_identity()
        const noexcept;
    [[nodiscard]] bool advance_hir_callable_invocation_identity(
        std::uint32_t expected_before,
        std::uint32_t after) noexcept;
    // Lowerings that wrote this instance's path into the program (%m,
    // 'path_name, context DPI identities). A process whose lowering did
    // names one instance and must not become a shared template.
    /// The reads through hierarchical names published so far. A cached
    /// continuous-assignment template replays no lowering, so it would lose
    /// the marks the lowering recorded for SDF net delays
    /// (HierarchicalSignalRead); a lowering that adds one is not cached.
    [[nodiscard]] std::size_t hierarchical_read_count() const noexcept
    {
        return design_.hierarchical_reads_.size();
    }
    [[nodiscard]] std::uint64_t hir_instance_path_uses() const noexcept
    {
        return hir_instance_path_uses_;
    }
    [[nodiscard]] std::optional<Process> lower_hir_input_actual(
        semantic::ExpressionId expression,
        SignalId destination,
        frontend::Language language,
        std::string_view hierarchy,
        std::size_t order,
        std::optional<semantic::vhdl::SubtypeIndication>
            vhdl_context = std::nullopt,
        std::optional<std::pair<std::uint32_t, std::uint32_t>>
            actual_slice = std::nullopt);
    /// Lower a one-shot program that writes the value of the call
    /// `expression`, whose result has the bounds of the value its body
    /// returns (IEEE 1076-2008 4.2.1), to `object`, a container object that
    /// takes the value's type, for evaluation when its region is elaborated.
    [[nodiscard]] std::optional<Process> lower_hir_vhdl_result_object(
        semantic::ExpressionId expression,
        ContainerObjectId object,
        std::string_view hierarchy);
    /// Lower a STRING expression into a one-shot program that writes its
    /// value to `object`, for evaluation when its region is elaborated.
    [[nodiscard]] std::optional<Process> lower_hir_elaboration_string(
        semantic::ExpressionId expression,
        StringObjectId object,
        std::string_view hierarchy);
    /// Lower one exact package variable declaration initializer as a
    /// synchronous, one-shot SystemVerilog initial process. The declaration
    /// supplies both the retained initializer expression and its lexical
    /// scope; destination must be the runtime binding for that declaration.
    [[nodiscard]] std::optional<Process>
    lower_hir_package_initializer(
        semantic::DeclarationId declaration,
        SignalId destination,
        frontend::Language language,
        std::string_view hierarchy);
    /// As lower_hir_package_initializer, for a string or container package
    /// variable: the initializer's value is written to `string_object` or
    /// `container_object` (IEEE 1800-2023 6.8, 6.21, 10.5).
    [[nodiscard]] std::optional<Process>
    lower_hir_package_object_initializer(
        semantic::DeclarationId declaration,
        std::optional<StringObjectId> string_object,
        std::optional<ContainerObjectId> container_object,
        std::string_view hierarchy);
    /// Lower the initializer of a static block or callable variable that
    /// has static storage in this instance (a signal, string or container
    /// object) as a declaration-initializer process: it writes the value
    /// once, before any procedure starts (IEEE 1800-2023 6.8, 6.21, 10.5).
    [[nodiscard]] std::optional<Process>
    lower_hir_declaration_initializer(
        semantic::DeclarationId declaration,
        frontend::Language language,
        std::string_view hierarchy);
    /// Lower the initializer of static property `property` of class
    /// specialization `specialization_identity` as a one-shot startup
    /// process that writes the property (IEEE 1800-2017 8.9, 8.25).
    [[nodiscard]] std::optional<Process>
    lower_hir_class_static_initializer(
        std::string_view specialization_identity,
        semantic::DeclarationId property,
        std::string_view hierarchy);
    // The nets and constant bit ranges that an inout port actual selects
    // (`bus[0]`, `bus[3:2]`, `{a, b[1]}`), each with its offset in the
    // formal, for bidirectional switch connections.
    struct HirInoutActual {
        SignalId signal { };
        std::size_t offset { };
        std::size_t width { };
        std::size_t formal_offset { };
    };
    [[nodiscard]] std::optional<std::vector<HirInoutActual>>
    hir_inout_actual(semantic::ExpressionId expression) const;
    // The self-determined width of a port actual.
    [[nodiscard]] std::optional<std::size_t> hir_actual_width(
        const semantic::ExpressionId expression) const
    {
        return hir_expression_width(expression, semantic::ScopeId { });
    }
    [[nodiscard]] std::optional<Process> lower_hir_output_actual(
        SignalId source,
        semantic::ExpressionId expression,
        frontend::Language language,
        std::string_view hierarchy,
        std::size_t order,
        std::optional<std::pair<std::uint32_t, std::uint32_t>>
            actual_slice = std::nullopt,
        const semantic::vhdl::ModeViewInterfaceProfile* view = nullptr);

    // A VHDL resolver program (IEEE 1076-2008 14.7.3.2): the runtime writes
    // the driving values of `signal`'s `driver_count` drivers, leftmost
    // first, to `input` and reads the resolved value from `output` after one
    // pass of the program. With `dynamic_count` the program serves any
    // number of drivers: the runtime also writes the count to register
    // `input + 1` and `input` holds exactly count * width bits.
    struct HirVhdlResolverProgram {
        Process process;
        RegisterId input { };
        RegisterId output { };
    };
    [[nodiscard]] std::optional<HirVhdlResolverProgram>
    lower_hir_vhdl_resolver_process(SignalId signal,
        semantic::DeclarationId function, std::size_t driver_count,
        std::string_view hierarchy,
        std::vector<VhdlResolverSegment> segments = { },
        std::vector<VhdlDriverRegions> driver_regions = { },
        bool dynamic_count = false);
    // The resolver program of a net of a user-defined nettype (IEEE
    // 1800-2023 6.6.7), in the same form: `input` holds the values of the
    // net's `driver_count` drivers, the first in the most significant
    // position, and `output` the value function `function` returns for them.
    [[nodiscard]] std::optional<HirVhdlResolverProgram>
    lower_hir_systemverilog_resolver_process(SignalId signal,
        semantic::DeclarationId function, std::size_t driver_count,
        std::string_view hierarchy,
        std::vector<std::vector<std::size_t>> elements = { });
    // A VHDL conversion of a port association (IEEE 1076-2008 6.5.7.1,
    // 14.7.3): the program computes `destination`'s effective value from
    // the signals it reads, in the same simulation cycle they change.
    struct HirVhdlConversionProgram {
        HirVhdlResolverProgram program;
        std::vector<SignalId> sources;
    };
    // A conversion program for a subelement of its destination (`r.inner`)
    // produces that subelement's value.
    struct HirInputActualMember {
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        std::optional<frontend::IntegerRange> integer_range;
    };
    [[nodiscard]] std::optional<HirVhdlConversionProgram>
    lower_hir_vhdl_conversion_program(semantic::ExpressionId expression,
        SignalId destination, std::string_view hierarchy,
        std::optional<semantic::vhdl::SubtypeIndication> vhdl_context,
        std::optional<HirInputActualMember> member = std::nullopt,
        std::optional<SignalId> converted = std::nullopt);
    // The concurrent assignment the parser derives from an output port's
    // formal conversion `f(formal) => actual`, as a conversion program of
    // the actual signal.
    struct HirVhdlFormalConversion {
        SignalId destination { };
        HirVhdlConversionProgram conversion;
        // The effective value of an inout formal, converted from its actual
        // (IEEE 1076-2008 14.7.3.3); otherwise the formal's value reaching
        // its actual.
        bool effective { };
        // The bit offset and width of the subelement of the destination the
        // conversion drives (`r.inner`); the whole destination when absent.
        std::optional<std::pair<std::uint32_t, std::uint32_t>> slice;
    };
    // A port map's formal conversion `f(s) => d` (IEEE 1076-2019 6.5.7.1)
    // as a program: `value` (the call `f(s)`) drives the actual `target` (a
    // signal name, or a static element or slice of one); with `effective`,
    // `value` (the actual `d`, or its actual-part conversion `g(d)`) is the
    // effective value of the inout port `target` names (14.7.3.3). Ports
    // are bound by set_hir_vhdl_declaration_signals.
    [[nodiscard]] std::optional<HirVhdlFormalConversion>
    lower_hir_vhdl_formal_conversion(semantic::ExpressionId target,
        semantic::ExpressionId value, bool effective,
        std::string_view hierarchy);
    // The assignment the HIR gives a guarded block for its implicit signal
    // GUARD (`guard` the block's GUARD declaration), as the program the
    // kernel process evaluates in the update phase of each cycle in which a
    // signal of the guard condition is active (IEEE 1076-2019 14.7.4);
    // nothing when `statement` is another statement. A condition that
    // reads no signal gives its constant value instead: GUARD keeps the
    // initial value it gives (14.7.5.2).
    struct HirVhdlBlockGuard {
        SignalId signal { };
        std::optional<HirVhdlConversionProgram> program;
        std::optional<bool> constant;
    };
    [[nodiscard]] std::optional<HirVhdlBlockGuard>
    lower_hir_vhdl_block_guard(semantic::StatementId statement,
        semantic::DeclarationId guard, std::string_view hierarchy);

    // A process lowering made on the side (an implicit signal's driver, a
    // procedural continuous assignment's): with the occurrence it belongs
    // to (gate BE H5).
    struct GeneratedProcess {
        Process process;
        std::optional<OccurrenceId> owner;
    };
    [[nodiscard]] std::vector<GeneratedProcess> take_generated_processes();
    // Notes the callable a user task or function call of this instance is
    // bound to, for the VPI (IEEE 1800-2023 37.42, 37.38); `receiver` names
    // the instance that owns it as the call profiles do (empty for this
    // instance's own callable or a package's).
    void record_vpi_callee(bool statement, std::uint32_t id,
        semantic::DeclarationId declaration, const InterfaceReceiver& receiver,
        semantic::OriginId dpi = { });

    // The subtype of an object whose declared subtype leaves index ranges
    // open, completed from the shape of its initial value (IEEE 1076-2008
    // 5.3.2.2, 6.4.2.2); nullopt when that shape is not known.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_initialized_object_subtype(semantic::ExpressionId initializer,
        const semantic::vhdl::SubtypeIndication& declared,
        semantic::ScopeId scope) const;

    void set_systemverilog_program_owner(
        std::optional<std::uint32_t> owner) noexcept;

    // Materializes a composite VHDL package constant as a read-only design
    // signal on its first use and returns it; nullopt keeps constant folding.
    using PackageConstantSignal
        = std::function<std::optional<SignalId>(semantic::DeclarationId)>;
    void set_package_constant_signal(PackageConstantSignal materialize)
    {
        package_constant_signal_ = std::move(materialize);
    }
    // The package storage `other` materializes: a generate block's processes
    // name the same package objects as their instance's (IEEE 1800-2017
    // 26.3).
    void share_package_storage(const Lowerer& other)
    {
        package_constant_signal_ = other.package_constant_signal_;
        package_container_object_ = other.package_container_object_;
        package_string_object_ = other.package_string_object_;
        package_protected_object_ = other.package_protected_object_;
    }
    // Materializes a SystemVerilog package unpacked-array variable as a
    // design-global container object on its first use.
    using PackageContainerObject = std::function<
        std::optional<ContainerObjectId>(semantic::DeclarationId)>;
    void set_package_container_object(PackageContainerObject materialize)
    {
        package_container_object_ = std::move(materialize);
    }
    using PackageStringObject = std::function<
        std::optional<StringObjectId>(semantic::DeclarationId)>;
    void set_package_string_object(PackageStringObject materialize)
    {
        package_string_object_ = std::move(materialize);
    }
    // The object (its protected anchor) of a VHDL package's shared variable
    // of a protected type, materialized on its first use (IEEE 1076-2008
    // 14.2): an elaboration-time evaluation may call a method of an object
    // of a package elaborated after the region that names it.
    void set_package_protected_object(PackageContainerObject materialize)
    {
        package_protected_object_ = std::move(materialize);
    }

private:
    enum class HirSystemVerilogScanValueKind : std::uint8_t {
        unsupported,
        packed_integral,
        string,
        real,
    };
    [[nodiscard]] HirSystemVerilogScanValueKind
    hir_systemverilog_scan_value_kind(
        semantic::ExpressionId expression) const;

    struct HirEffectiveVhdlSubtypeCacheEntry {
        semantic::vhdl::SubtypeIndication subtype;
        semantic::ScopeId scope;
        std::shared_ptr<const semantic::vhdl::SubtypeIndication> result;
    };

    // The visible callables a VHDL name denotes from a scope, for the
    // current specialized unit.
    struct HirVhdlCallableCacheEntry {
        semantic::vhdl::Name name;
        semantic::ScopeId scope;
        std::vector<semantic::CompiledVhdlCallableResolution> candidates;
    };

    struct HirExpressionResolutionCacheEntry {
        semantic::CompiledDeclarationResolution resolution;
    };

    class HirEffectiveVhdlSubtypeCacheScope final {
    public:
        explicit HirEffectiveVhdlSubtypeCacheScope(
            const Lowerer& lowerer) noexcept
            : lowerer_ { &lowerer }
        {
            lowerer_->begin_hir_effective_vhdl_subtype_cache_scope();
        }

        HirEffectiveVhdlSubtypeCacheScope(
            const HirEffectiveVhdlSubtypeCacheScope&) = delete;
        HirEffectiveVhdlSubtypeCacheScope& operator=(
            const HirEffectiveVhdlSubtypeCacheScope&) = delete;

        ~HirEffectiveVhdlSubtypeCacheScope()
        {
            lowerer_->end_hir_effective_vhdl_subtype_cache_scope();
        }

    private:
        const Lowerer* lowerer_;
    };

    void begin_hir_effective_vhdl_subtype_cache_scope() const noexcept;
    void end_hir_effective_vhdl_subtype_cache_scope() const noexcept;
    void clear_hir_effective_vhdl_subtype_cache() const noexcept;
    [[nodiscard]] const semantic::CompiledDeclarationResolution*
    find_hir_expression_resolution_cache(
        semantic::ExpressionId expression) const noexcept;
    void cache_hir_expression_resolution(
        semantic::ExpressionId expression,
        const semantic::CompiledDeclarationResolution& resolution) const noexcept;
    void clear_hir_expression_resolution_cache() const noexcept;
    void clear_hir_vhdl_callable_cache() const noexcept;
    [[nodiscard]] const std::optional<semantic::TypeId>*
    find_hir_vhdl_subtype_name_cache(
        semantic::ScopeId scope,
        std::string_view spelling) const noexcept;
    void cache_hir_vhdl_subtype_name(
        semantic::ScopeId scope,
        std::string_view spelling,
        std::optional<semantic::TypeId> result) const noexcept;
    void clear_hir_vhdl_subtype_name_cache() const noexcept;
    [[nodiscard]] std::optional<std::int64_t>
    hir_pure_integral_attempt(semantic::ExpressionId expression) const;
    void clear_hir_pure_integral_attempt_cache() const noexcept;

    mutable std::size_t hir_effective_vhdl_subtype_cache_depth_ { };
    // hir_resolver's fold of call-dependent bounds, and the number of
    // bounds it folded, so results that used it are not cached.
    mutable semantic::CompiledDesignResolver::BoundaryFallback
        hir_boundary_fallback_;
    mutable bool hir_boundary_fallback_active_ { };
    mutable std::size_t hir_boundary_fallback_folds_ { };
    // Calls of the fold above, folded or not: a result computed without one
    // does not depend on the active callable's actuals.
    mutable std::size_t hir_boundary_fallback_calls_ { };
    // (class specialization << 32 | method symbol) -> the specialization's
    // first non-static method of that name (hir_type_parameter_class_method,
    // gate BE H6); each specialization indexed once.
    mutable std::unordered_map<std::uint64_t, std::size_t>
        class_instance_method_by_symbol_;
    mutable std::unordered_set<std::uint32_t> class_instance_methods_indexed_;
    mutable std::size_t hir_effective_vhdl_subtype_cache_bytes_ { };
    // Keyed by a hash of the subtype's identifying fields and scope; the
    // bucket's entries are compared in full.
    mutable std::unordered_map<std::size_t,
        std::vector<HirEffectiveVhdlSubtypeCacheEntry>>
        hir_effective_vhdl_subtype_cache_;
    mutable std::size_t hir_effective_vhdl_subtype_cache_entries_ { };
    mutable std::size_t hir_effective_vhdl_subtype_cache_hits_ { };
    mutable std::size_t hir_effective_vhdl_subtype_cache_misses_ { };
    mutable std::size_t hir_expression_resolution_cache_bytes_ { };
    mutable std::size_t hir_expression_resolution_cache_entries_ { };
    mutable std::size_t hir_expression_resolution_cache_hits_ { };
    mutable std::size_t hir_expression_resolution_cache_misses_ { };
    mutable std::size_t hir_expression_resolution_cache_cap_drops_ { };
    mutable std::map<semantic::ExpressionId,
        std::vector<HirExpressionResolutionCacheEntry>>
        hir_expression_resolution_cache_;
    mutable std::unordered_map<std::string,
        std::vector<HirVhdlCallableCacheEntry>>
        hir_vhdl_callable_cache_;
    mutable std::size_t hir_vhdl_callable_cache_entries_ { };
    mutable std::size_t hir_vhdl_callable_cache_bytes_ { };
    mutable std::size_t hir_vhdl_subtype_name_cache_bytes_ { };
    mutable std::size_t hir_vhdl_subtype_name_cache_entries_ { };
    mutable std::size_t hir_vhdl_subtype_name_cache_hits_ { };
    mutable std::size_t hir_vhdl_subtype_name_cache_misses_ { };
    mutable std::size_t hir_vhdl_subtype_name_cache_cap_drops_ { };
    mutable std::map<std::uint32_t,
        std::map<std::string, std::optional<semantic::TypeId>, std::less<>>>
        hir_vhdl_subtype_name_cache_;
    mutable std::map<semantic::ExpressionId, std::optional<std::int64_t>>
        hir_pure_integral_attempt_cache_;
    // hir_vhdl_expression_subtype results, by expression; entries are told
    // apart by process scope and active callable frame (the unit's own
    // caches hold them, HirUnitSwap). Frames are not changed once their
    // body is lowered, and the process state reset clears these caches
    // with the frames.
    struct HirVhdlExpressionSubtypeCacheEntry {
        semantic::ScopeId scope;
        std::optional<std::size_t> callable;
        // hir_vhdl_shaped_generation_ when the subtype was computed.
        std::uint64_t shaped_generation { };
        // Null when the expression has no subtype.
        std::shared_ptr<const semantic::vhdl::SubtypeIndication> result;
    };
    mutable std::unordered_map<std::uint32_t,
        std::vector<HirVhdlExpressionSubtypeCacheEntry>>
        hir_vhdl_expression_subtype_cache_;
    mutable std::size_t hir_vhdl_expression_subtype_cache_entries_ { };
    // FSIM_PROFILE_LOWERING counts of those lookups; uncached ones by the
    // first condition that kept them out of the cache.
    mutable std::size_t hir_vhdl_expression_subtype_cache_hits_ { };
    mutable std::size_t hir_vhdl_expression_subtype_cache_misses_ { };
    mutable std::size_t hir_vhdl_expression_subtype_uncached_scope_ { };
    mutable std::size_t hir_vhdl_expression_subtype_uncached_frames_ { };
    mutable std::size_t hir_vhdl_expression_subtype_uncached_shaped_ { };
    // hir_expression_width and hir_vhdl_shape results of VHDL expressions,
    // kept under the conditions of hir_vhdl_expression_subtype_cacheable
    // and told apart like its entries, and by the values of the unrolled
    // loops around them. Only results that were found are kept.
    struct HirVhdlQueryKey {
        std::uint32_t expression { };
        semantic::ScopeId scope;
        semantic::ScopeId process_scope;
        std::optional<std::size_t> callable;
        // The specialized unit the result was computed in: derived
        // parameter units are memoized for the lowerer's life, so the
        // address names one unit (K4 B3).
        const semantic::SpecializedHirUnit* unit { };
        std::vector<std::pair<semantic::DeclarationId, std::int64_t>>
            loop_values;
        friend bool operator==(
            const HirVhdlQueryKey&, const HirVhdlQueryKey&) = default;
    };
    struct HirVhdlQueryKeyHash {
        [[nodiscard]] std::size_t operator()(
            const HirVhdlQueryKey& key) const noexcept;
    };
    [[nodiscard]] std::optional<HirVhdlQueryKey> hir_vhdl_query_key(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // Advanced by clear_hir_vhdl_query_caches (see hir_unit_cache_epoch).
    mutable std::uint64_t hir_unit_cache_epoch_ { next_hir_unit_cache_epoch() };
    // A value no lowerer has used: a derived parameter unit is entered by the
    // lowerer that made it and by those of the shared programs lowered from
    // it, whose callable frames have the same indices.
    [[nodiscard]] static std::uint64_t next_hir_unit_cache_epoch() noexcept;
    // A query's width, or that it has none (a value whose bounds are known
    // only at run time), for the cache scope.
    mutable std::unordered_map<HirVhdlQueryKey, std::optional<std::size_t>,
        HirVhdlQueryKeyHash>
        hir_vhdl_width_cache_;
    // FSIM_PROFILE_LOWERING: width queries by outcome; the keys of the
    // queries without a static width, by how often each was asked.
    mutable std::size_t hir_vhdl_width_cache_hits_ { };
    mutable std::size_t hir_vhdl_width_valued_misses_ { };
    mutable std::size_t hir_vhdl_width_unkeyed_ { };
    mutable std::unordered_map<HirVhdlQueryKey, std::size_t,
        HirVhdlQueryKeyHash>
        hir_vhdl_width_null_keys_;
    mutable std::size_t hir_pure_integral_attempt_hits_ { };
    mutable std::size_t hir_pure_integral_attempt_misses_ { };
    mutable std::size_t hir_pure_integral_attempt_cap_drops_ { };

    struct HirProcessDescription {
        semantic::SourceSpanId source;
        semantic::ScopeId scope;
        std::string name;
        std::span<const semantic::DeclarationId> declarations;
        std::span<const semantic::StatementId> statements;
        std::vector<runtime::simir::Sensitivity> sensitivities;
        // The event controls that name a signal hierarchically, with the
        // path the name resolved to (HierarchicalSignalRead::sensitivity).
        std::vector<std::pair<SignalId, std::string>> hierarchical_sensitivities;
        std::optional<semantic::ExpressionId> event_expression;
        runtime::simir::EdgeKind event_edge {
            runtime::simir::EdgeKind::any
        };
        bool event_expression_scalar_edge { };
        std::optional<semantic::ExpressionId> input_actual;
        std::optional<SignalId> input_actual_destination;
        // A STRING input actual written to this object instead.
        std::optional<StringObjectId> input_actual_string_object;
        // A container-valued SystemVerilog input actual written to this
        // object instead, typed by `input_actual_assignment_type`; or a VHDL
        // call whose result bounds are known only when it runs (4.2.1),
        // which gives the object its type.
        std::optional<ContainerObjectId> input_actual_container_object;
        // The declaration whose initializer the input actual is, for
        // contextual typing (a package variable's initializer).
        std::optional<semantic::DeclarationId> input_actual_declaration;
        bool input_actual_assignment_context { };
        // The input actual is a conversion program: its value goes to the
        // resolver output register instead of an update of the destination.
        bool input_actual_program { };
        std::optional<semantic::sv::TypeReference>
            input_actual_assignment_type;
        std::optional<semantic::vhdl::SubtypeIndication>
            input_actual_vhdl_context;
        std::optional<HirInputActualMember> input_actual_member;
        std::optional<SignalId> output_actual_source;
        std::optional<semantic::ExpressionId> output_actual;
        // The composed mode view of a formal associated part by part: only
        // the parts of its out, inout and buffer elements drive their
        // actuals (IEEE 1076-2019 6.5.2, 6.5.7.1).
        const semantic::vhdl::ModeViewInterfaceProfile* output_actual_view { };
        // The bit offset and width within the actual that one instance of
        // an instance array connects to (IEEE 1800-2017 23.3.3.5).
        std::optional<std::pair<std::uint32_t, std::uint32_t>> actual_slice;
        std::optional<SignalId> procedural_assignment_active;
        std::uint32_t procedural_assignment_owner { };
        // The force owner of a procedural assign's target: a force
        // overrides the assignment while it is active (IEEE 1800-2017
        // 10.6.2).
        std::optional<SignalId> procedural_assignment_force_owner;
        std::optional<semantic::ExpressionId> procedural_assignment_target;
        std::optional<semantic::ExpressionId> procedural_assignment_value;
        std::optional<semantic::ExpressionId> vhdl_guard;
        std::optional<semantic::vhdl::Delay> vhdl_disconnection_delay;
        frontend::ProcessKind kind { frontend::ProcessKind::VerilogAlways };
        bool wildcard_sensitivity { };
        bool require_wildcard_dependency { true };
        bool postponed { };
        bool initial { };
        bool final { };
        bool body_timed_always { };
        // An event control whose terms have no static signals (`always
        // @(vif.d)`): the body begins by waiting on them (IEEE 1800-2017
        // 9.2.2.1, 9.4.2).
        std::vector<semantic::sv::Sensitivity> leading_wait;
        // A static event control with `iff` guards on its events (IEEE
        // 1800-2023 9.4.2.3): the sensitivity stays static, and the body
        // begins by testing the guard of the event that fired
        // (lower_hir_wake_guard). Parallel to `sensitivities`.
        std::vector<semantic::sv::Sensitivity> wake_guards;
        // Sensitivities to S'STABLE(T) or S'QUIET(T): their value signals
        // are created with the process (IEEE 1076-2019 16.2.4).
        std::vector<std::pair<semantic::ExpressionId, frontend::SourceSpan>>
            implicit_state_sensitivities;
        bool always_comb_or_latch { };
        // A source always_comb or always_latch: its implicit sensitivity
        // list holds what it reads (IEEE 1800-2023 9.2.2.2.1), which a
        // component reached through a virtual interface may not be (25.9).
        bool implicit_sensitivity_list { };
        // A source always_comb or always_latch first runs after every
        // initial and always procedure has started (IEEE 1800-2017
        // 9.2.2.2.2).
        bool start_after_procedures { };
        // A static variable's declaration initializer: it starts before
        // every initial or always procedure (IEEE 1800-2023 6.8, 10.5).
        bool declaration_initializer { };
        // A source always_comb or always_latch is not sensitive to what it
        // writes, or what a function it calls writes (IEEE 1800-2023
        // 9.2.2.2.1 a), 9.2.2.3).
        bool excludes_written_dependencies { };
        bool wait_before_first_execution { };
        bool concurrent_assertion { };
        bool vhdl_guarded_assignment { };
        // The equivalent process of a VHDL concurrent statement or port map
        // expression: the sensitivity set of 10.2 (IEEE 1076-2008), without
        // what the bodies of called subprograms read (11.3 adds that for
        // process (all) only).
        bool excludes_body_dependencies { };
        // The process the simulation's UVM phase services call components
        // through: waits for a request and dispatches it (lower_uvm_api_dispatch).
        bool uvm_api_dispatch { };
        struct VhdlResolver {
            SignalId signal { };
            semantic::DeclarationId function;
            std::size_t driver_count { };
            std::vector<VhdlResolverSegment> segments;
            std::vector<VhdlDriverRegions> driver_regions;
            bool dynamic_count { };
        };
        std::optional<VhdlResolver> vhdl_resolver;
        // The resolver program of a net of a user-defined nettype.
        struct SystemVerilogResolver {
            SignalId signal { };
            semantic::DeclarationId function;
            std::size_t driver_count { };
            // An array of nets of the nettype (IEEE 1800-2023 6.6.7): for
            // each element, leftmost first, the indexes of the drivers that
            // drive it; each element resolves from those alone. Empty for
            // one net, which all the drivers drive.
            std::vector<std::vector<std::size_t>> elements { };
        };
        std::optional<SystemVerilogResolver> systemverilog_resolver;
        // A class static property initializer: the specialization and the
        // property it initializes.
        struct ClassStaticInitializer {
            std::uint32_t specialization { };
            const semantic::sv::SpecializedClassProperty* property { };
        };
        std::optional<ClassStaticInitializer> class_static_initializer;
    };

    [[nodiscard]] std::optional<Process> lower_hir_process_body(
        const HirProcessDescription& description,
        frontend::Language language,
        std::string_view hierarchy);

    [[nodiscard]] std::vector<SignalId> hir_signal_dependencies(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // A member of the sensitivity set an expression implies (IEEE 1076-2008
    // 10.2): the signal denoted by the longest static prefix of a signal
    // name, as its root (a design signal or a contextual program's slot)
    // and, for a part (a record element, an element or a slice), the bits
    // of the root it covers.
    struct HirSignalDependency {
        runtime::simir::SignalRef signal;
        std::optional<runtime::simir::SignalSelection> part;
    };
    // hir_signal_dependencies with parts and slots kept (no identity use
    // for a slot): what a wait's sensitivity filter tests.
    [[nodiscard]] std::vector<HirSignalDependency>
    hir_signal_dependency_detail(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // The part of a signal a static name denotes, or nullopt (a whole
    // signal or a name that is not static).
    [[nodiscard]] std::optional<HirSignalDependency> hir_dependency_part(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // Where hir_signal_dependencies adds the detail (set only for the call
    // that hir_signal_dependency_detail makes).
    mutable std::vector<HirSignalDependency>* hir_dependency_detail_ { };
    [[nodiscard]] std::vector<SignalId> hir_statement_signal_dependencies(
        std::span<const semantic::StatementId> statements,
        semantic::ScopeId process_scope) const;

    [[nodiscard]] frontend::SourceSpan hir_source_span(
        semantic::SourceSpanId source) const;
    // Whether a SystemVerilog expression calls a user task or function or a
    // class method: such a call runs where its expression is evaluated in
    // procedural code (IEEE 1800-2023 13.4.3, 9.4.1), so the expression is
    // not folded to a constant there. With `effects_only`, a function call
    // counts only when its body does more than compute its value (a task
    // call, a display, a timing control...): folding a call whose body only
    // assigns its locals and returns gives the value the call returns.
    [[nodiscard]] bool hir_calls_user_function(
        semantic::ExpressionId expression, bool effects_only = false) const;
    [[nodiscard]] std::optional<std::int64_t> hir_constant_integer(
        semantic::ExpressionId expression) const;
    // The enumeration type a VHDL subtype belongs to, through subtypes and
    // aliases.
    [[nodiscard]] std::optional<semantic::TypeId> hir_vhdl_enumeration_root(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // Whether a VHDL subtype is of an enumeration type: a declared one, or
    // STANDARD's BOOLEAN, BIT, CHARACTER, SEVERITY_LEVEL, FILE_OPEN_KIND,
    // FILE_OPEN_STATUS or RANGE_DIRECTION, directly or through subtypes.
    [[nodiscard]] bool hir_vhdl_enumeration_subtype(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The STD_ULOGIC position (16.7) of a bound of a STD_ULOGIC subtype: a
    // literal, or a constant or generic naming one ('1' is 3; R62-1:
    // hir_constant_integer gives such a name's BIT encoding, 1).
    [[nodiscard]] std::optional<std::int64_t> hir_vhdl_logic9_position(
        semantic::ExpressionId expression) const;
    // Whether a value of a VHDL type has a scalar part of STD_ULOGIC or a
    // subtype of it (16.7): through subtypes, array and record elements.
    [[nodiscard]] bool hir_vhdl_type_holds_logic9(semantic::TypeId type) const;
    // One arm of a case statement, as FSM coverage reads it.
    struct HirCoverageFsmArm {
        std::span<const semantic::ExpressionId> choices;
        std::span<const semantic::StatementId> statements;
        bool is_default { };
    };
    // Records the state machine a covered case statement over an
    // enumeration-typed signal infers: its states are the enumeration's
    // literals, and S -> T is legal when the arm for S assigns literal T to
    // the signal or to another object of its type.
    void record_hir_coverage_fsm(semantic::ExpressionId selector,
        std::span<const HirCoverageFsmArm> arms);
    // The FSM coverage hints for the instance being lowered; empty after
    // an invalid hint, which is reported once.
    const std::optional<std::vector<CoverageFsmHint>>& coverage_fsm_hints();
    // The time unit of the unit being lowered, for %t of integral values;
    // the maximum value when it counts in the project resolution.
    [[nodiscard]] std::uint64_t hir_time_unit_femtoseconds() const;
    // Whether an expression, in the parameterized class unit being lowered
    // in, reads a parameter of that class specialization unit: a class
    // parameter or localparam the unit binds (8.25), whose value the
    // frontend's folded bounds do not see, or something with an actual
    // expression hir_generic_actual gives; false in any other unit.
    [[nodiscard]] bool hir_class_unit_parameter_expression(
        semantic::ExpressionId expression) const;
    // A VHDL range bound as a position where its integral fold gives
    // something else: a character literal at its position in the BOOLEAN,
    // BIT, CHARACTER or STD_ULOGIC type its context gave it (IEEE 1076-2019
    // 9.3.2, 12.5), a STD_ULOGIC-valued attribute (`X01Z'LEFT`) at its
    // position. None for any other expression.
    [[nodiscard]] std::optional<std::int64_t> hir_vhdl_bound_position(
        semantic::ExpressionId expression) const;
    // A range bound (a VHDL range constraint or a SystemVerilog packed
    // range), folding a bound that is still an expression. A bound folded
    // before specialization yields to its expression when that reads a
    // parameter of the class specialization unit.
    [[nodiscard]] std::optional<std::int64_t> hir_range_bound(
        const std::optional<std::int64_t>& folded,
        const std::optional<semantic::ExpressionId>& expression) const
    {
        // A typed character literal bound is its position, whatever a fold
        // of its spelling alone took ('1' is STD_ULOGIC's position 3).
        if (expression) {
            if (const auto position = hir_vhdl_bound_position(*expression)) {
                return position;
            }
        }
        if (expression && hir_class_unit_parameter_expression(*expression)) {
            if (const auto value = hir_constant_integer(*expression)) {
                return value;
            }
        }
        // A STD_ULOGIC bound named (`range g to 'H'`) is its position, not
        // the BIT encoding hir_constant_integer gives '0' and '1' (R62-1).
        if (!folded && expression) {
            if (const auto position = hir_vhdl_logic9_position(*expression)) {
                return position;
            }
        }
        return folded ? folded
            : expression ? hir_constant_integer(*expression)
            : std::nullopt;
    }
    template <typename Range>
    [[nodiscard]] std::optional<std::int64_t> hir_range_left(
        const Range& range) const
    {
        return hir_range_bound(range.left, range.left_expression);
    }
    template <typename Range>
    [[nodiscard]] std::optional<std::int64_t> hir_range_right(
        const Range& range) const
    {
        return hir_range_bound(range.right, range.right_expression);
    }
    // Add a callable key's parts for an actual's VHDL element constraints:
    // each constraint's path, folded bounds and direction.
    void append_vhdl_element_constraint_key(CallableKey& key,
        const std::vector<semantic::vhdl::ElementConstraint>& constraints)
        const;
    // The value of a STRING generic whose actual was evaluated when the
    // parent region was elaborated (IEEE 1076-2008 14.4.2.1).
    [[nodiscard]] std::optional<std::string>
    hir_vhdl_elaborated_string_generic(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_constant_initializer(
        semantic::DeclarationId declaration) const;
    struct HirPackedRange {
        std::int64_t left { };
        std::int64_t right { };
        bool descending { };
        // A range with no value (IEEE 1076-2008 5.2.1).
        [[nodiscard]] bool null_range() const noexcept
        {
            return descending ? left < right : left > right;
        }
    };
    struct HirVhdlFunctionResultShape {
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        HirPackedRange range;
        std::size_t element_width { };
        std::vector<semantic::vhdl::ElementConstraint>
            element_constraints { };
        bool null_range { };
        // A record result: `element_constraints` is its whole shape.
        bool record { };
        // Every index range of a multidimensional result, `range` first
        // (empty for a one-dimensional result); `element_width` is then
        // the width of one `range` position.
        std::vector<HirPackedRange> ranges { };
    };
    struct HirVhdlArrayIndex {
        semantic::ExpressionId expression;
        std::int64_t left { };
        std::int64_t right { };
        std::size_t stride { };
        bool descending { };
        // The slice name the index is applied to (`v(3 downto 0)(i)`): the
        // index must also lie in the slice's index range (IEEE 1076-2008
        // 8.4, 8.5); `left`/`right` stay the object's, which place it.
        std::optional<semantic::ExpressionId> slice;
    };
    struct HirVhdlArraySelection {
        semantic::DeclarationId declaration;
        semantic::vhdl::SubtypeIndication subtype;
        std::size_t root_width { };
        std::size_t offset { };
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        std::vector<HirVhdlArrayIndex> dynamic_indices;
        std::optional<semantic::ExpressionId> root_expression;
        bool access_object_root { };
    };
    struct HirVhdlConstantArrayShape {
        std::size_t root_width { };
        std::size_t element_width { };
        semantic::vhdl::RangeConstraint element_range;
        std::vector<semantic::SpecializedHirVhdlPackedValue> elements;
    };
    [[nodiscard]] std::optional<HirVhdlConstantArrayShape>
    hir_vhdl_constant_array_shape(
        semantic::DeclarationId declaration) const;
    // The bits of a positional array aggregate of `context`'s type whose
    // element count its associations fix (IEEE 1076-2008 9.3.3.3).
    [[nodiscard]] std::optional<std::size_t> hir_vhdl_positional_aggregate_bits(
        semantic::ExpressionId aggregate,
        const semantic::vhdl::SubtypeIndication& context,
        semantic::ScopeId scope) const;
    // Whether `expression` is a value with a known null index range: a
    // null array or "" (IEEE 1076-2008 5.3.2.2).
    [[nodiscard]] bool hir_vhdl_null_value(
        semantic::ExpressionId expression) const;
    // The unconstrained array subtype the predefined "&" of two array
    // operands of one type yields (IEEE 1076-2008 9.2.5), or nullopt.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_concatenation_subtype(semantic::ExpressionId expression) const;
    // The subtype of an operand of "&": its own, or for an operand that is
    // a predefined concatenation itself, that one's.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_concatenation_operand_subtype(
        semantic::ExpressionId operand) const;
    // The index range of a one-dimensional value of the unconstrained array
    // `subtype` with `literal_length` elements, or `range_width` bits: from
    // the index subtype's 'LEFT in its direction (IEEE 1076-2008 9.3.3.3,
    // 9.2.5), with the array type and element width.
    struct HirVhdlOpenArrayRange {
        HirPackedRange range;
        const semantic::vhdl::TypeDefinition* array { };
        std::size_t element_width { };
        std::size_t count { };
    };
    [[nodiscard]] std::optional<HirVhdlOpenArrayRange>
    hir_vhdl_open_array_range(const semantic::vhdl::SubtypeIndication& subtype,
        semantic::ScopeId type_scope, semantic::ScopeId process_scope,
        std::optional<std::size_t> literal_length,
        std::size_t range_width) const;
    [[nodiscard]] std::optional<HirPackedRange>
    hir_vhdl_unconstrained_constant_range(
        const semantic::vhdl::Declaration& declaration, std::size_t width,
        semantic::ScopeId process_scope,
        std::size_t* proven_width = nullptr) const;
    [[nodiscard]] std::optional<HirPackedRange> hir_expression_range(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<HirPackedRange> hir_expression_direct_range(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // The smallest and largest choices of a named array aggregate without
    // `others` (IEEE 1076-2008 9.3.3.3), as an ascending range; `index`
    // evaluates one index choice (integer constants by default).
    // An aggregate whose only choice is one non-static range (IEEE
    // 1076-2008 9.3.3.3): `(l to r => e)` or `(a'range => e)`.
    struct HirVhdlShapedProfile;
    struct HirVhdlCapturedScalarRange;
    // One element of a shaped record: a packed value of static layout, or a
    // nested shaped array or record.
    struct HirVhdlShapedMember {
        std::string name;
        // The element's identifier in lexical form (IEEE 1076-2019 15.4.3,
        // semantic::vhdl::record_element_identifier): the step its
        // element constraints are found by.
        std::string step;
        semantic::vhdl::SubtypeIndication subtype;
        std::shared_ptr<const HirVhdlShapedProfile> shaped;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        PackedLogic4 initial;
    };
    // A VHDL array object whose index ranges are known only when it is
    // elaborated at run time (IEEE 1076-2008 5.3.2.2, 14.4.2.5).
    struct HirVhdlShapedProfile {
        // The array subtype the objects are declared with.
        semantic::vhdl::SubtypeIndication subtype;
        std::vector<semantic::vhdl::RangeConstraint> constraints;
        semantic::vhdl::SubtypeIndication element_subtype;
        std::size_t element_width { };
        frontend::ValueDomain element_domain { frontend::ValueDomain::Unknown };
        bool element_signed { };
        PackedLogic4 element_default;
        // The element's own statically shaped index ranges, when it is an
        // array, and its leaf elements.
        std::vector<VhdlShapeRange> inner;
        std::size_t leaf_width { };
        frontend::ValueDomain leaf_domain { frontend::ValueDomain::Unknown };
        bool leaf_signed { };
        // An array of unconstrained arrays designated by an access type:
        // the element's index ranges follow the `outer_rank` ranges of the
        // array itself in `constraints`, and the leaves are the elements.
        std::size_t outer_rank { };
        ContainerType type;
        // A record with run-time shaped elements (IEEE 1076-2008 5.3.3):
        // its value is the aggregate container `type` with one member per
        // element in declaration order, and `heap_type` holds such values
        // by access handle.
        std::vector<HirVhdlShapedMember> members;
        ContainerType heap_type;
    };

    // The array index constraint `subtype` indicates: its own, else that of
    // the subtype its mark names (6.3, 14.4.2.3); null for an unconstrained
    // array.
    [[nodiscard]] const semantic::vhdl::RangeConstraint*
    hir_vhdl_indicated_index_constraint(
        const semantic::vhdl::SubtypeIndication& subtype) const;

    struct HirVhdlShapedLocal {
        ContainerRegisterId container { };
        HirVhdlShapedProfile profile;
        // An object designated by an access value (`p.all`, or `p` as a
        // prefix, IEEE 1076-2008 8.1): the handle expression and its access
        // type. Its container is valid only once bound.
        std::optional<semantic::ExpressionId> heap_handle;
        // The handle held by an object named in an expanded name
        // (`p.e`), when no expression denotes it alone.
        std::optional<semantic::DeclarationId> heap_handle_declaration;
        const semantic::vhdl::TypeDefinition* access_type { };
        // The element of a designated record (`p.e.f`), by member index.
        std::vector<std::uint32_t> heap_members;
        // The element `heap_members` of a shaped record object held in this
        // container (a variable, constant or formal, IEEE 1076-2008 5.3.3)
        // instead of a heap object.
        std::optional<ContainerRegisterId> record_container;
        // An alias of a variable through a subtype indication (IEEE
        // 1076-2008 6.6.2): the alias's own bounds over the elements of the
        // object held in this container, matched by position. Binding
        // refreshes the elements from the object; a store writes them back.
        std::optional<ContainerRegisterId> view_of;
        // A row of an array of open arrays (`v(i)` of `v(i)(1 to 2)`, 8.4,
        // 8.5): the row's name. Binding reads the row into a container of
        // the row's own ranges; a store writes its elements back.
        std::optional<semantic::ExpressionId> row_of;
    };
    // An element of a shaped record designated by an access value: its
    // object's handle, its member path, and its own shaped profile or
    // static layout.
    struct HirVhdlShapedRecordPath {
        std::optional<semantic::ExpressionId> handle;
        std::optional<semantic::DeclarationId> handle_declaration;
        const semantic::vhdl::TypeDefinition* access_type { };
        std::vector<std::uint32_t> members;
        // The selected element's own profile, when it is shaped; `member`
        // is the selected element of the record `owner`.
        std::shared_ptr<const HirVhdlShapedProfile> shaped;
        std::shared_ptr<const HirVhdlShapedProfile> owner;
        const HirVhdlShapedMember* member { };
        // The container of the shaped record object the path starts from
        // (a variable, constant or formal), when it is not a heap object.
        std::optional<ContainerRegisterId> record;
    };
    struct HirVhdlAccessHeap;
    // A shaped object ready for operations: a heap object is read into a
    // fresh container and written back after an update.
    struct HirVhdlShapedBound {
        HirVhdlShapedLocal local;
        std::optional<RegisterId> handle;
        ContainerRegisterId heap_objects { };
        // A row (HirVhdlShapedLocal::row_of): the bound object holding it
        // and the read of the row, its index evaluated once.
        std::shared_ptr<const HirVhdlShapedBound> row_base;
        std::optional<runtime::simir::VhdlShaped> row_read;
    };
    // An element (`v(i)`) or a leaf of an array element (`v(i)(j)`) of a
    // shaped object; with `row`, an element of an array of open arrays,
    // itself an array of run-time length (`v(i)`, 8.4).
    struct HirVhdlShapedAccess {
        const HirVhdlShapedLocal* local { };
        std::vector<semantic::ExpressionId> selectors;
        bool leaf { };
        bool row { };
        // `v(a to b)(i)`: the slice name whose element the one selector
        // names (IEEE 1076-2008 8.4, 8.5); the index is checked against the
        // slice's range and the slice's bounds against the object's.
        std::optional<semantic::ExpressionId> slice { };
    };
    struct HirVhdlShapedAttributeUse {
        const HirVhdlShapedLocal* local { };
        VhdlShapedAttribute attribute { VhdlShapedAttribute::length };
        std::uint32_t dimension { };
    };
    // The register domain and width of a 'LEFT/'RIGHT/'LOW/'HIGH of a
    // shaped object whose index type is an enumeration type (16.2.3); none
    // for an integer index or another attribute.
    [[nodiscard]] std::optional<std::pair<frontend::ValueDomain, std::size_t>>
    hir_vhdl_shaped_enumeration_bound(
        semantic::ExpressionId expression_id, const HirVhdlShapedAttributeUse& use) const;
    // The register domain and width of a 'LEFT/'RIGHT/'LOW/'HIGH of a call
    // result (`f(x)'left`) whose array type's index type, at `dimension`
    // (0-based), is an enumeration type: a value of that type (16.2.3).
    [[nodiscard]] std::optional<std::pair<frontend::ValueDomain, std::size_t>>
    hir_vhdl_call_result_enumeration_bound(
        semantic::ExpressionId call, std::size_t dimension) const;
    // The index subtype at `dimension` (0-based) of the array type of
    // `prefix` (an object's or a call result's), when it is an enumeration
    // subtype: the type of the prefix's bounds (16.2.3).
    // The effective index subtype at `dimension` (0-based) of the base
    // type of array type `type` (5.3.2.1).
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_array_type_index_subtype(semantic::TypeId type, std::size_t dimension) const;
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_array_index_enumeration_subtype(
        semantic::ExpressionId prefix, std::size_t dimension) const;
    // `element` constrained by the element constraints along `owner`'s
    // subtype chain (`t(open)(7 downto 0)`, IEEE 1076-2008 5.3.2.2), the
    // outermost taking precedence.
    [[nodiscard]] semantic::vhdl::SubtypeIndication
    hir_vhdl_chain_element_subtype(
        const semantic::vhdl::SubtypeIndication& owner,
        semantic::vhdl::SubtypeIndication element,
        std::string_view step = { }) const;
    // The length of a VHDL slice whose bounds differ by a constant
    // (`v(i*8+7 downto i*8)`), or nullopt.
    [[nodiscard]] std::optional<std::size_t> hir_vhdl_symbolic_slice_length(
        semantic::ExpressionId slice) const;
    // The positions, counted from the left end of the prefix, of the bounds
    // of a VHDL slice `p(l to r)` or `p(l downto r)`. The bounds may be
    // run-time values; the prefix's left bound must be static (IEEE
    // 1076-2019 8.5). A null slice has last < first.
    struct HirVhdlSlicePositions {
        RegisterId first;
        RegisterId last;
    };
    [[nodiscard]] std::optional<HirVhdlSlicePositions>
    lower_hir_vhdl_slice_positions(semantic::ExpressionId slice_id);
    // The positions of a slice's bounds counted from the left end of the
    // object its chain of slice prefixes names (`v(2 to 5)(2 to 3)`: 2, 3).
    [[nodiscard]] std::optional<HirVhdlSlicePositions>
    lower_hir_vhdl_slice_root_positions(semantic::ExpressionId slice_id,
        std::size_t depth = 0U);
    // A written slice or a range-attribute slice (`s(r'range)`, 8.5).
    [[nodiscard]] bool hir_vhdl_slice_form(semantic::ExpressionId expression) const;
    // `whole` with the characters at `positions` (a slice's, possibly
    // null) replaced by `part` (IEEE 1076-2008 8.5).
    void emit_hir_vhdl_string_splice(StringRegisterId whole, StringRegisterId part,
        const HirVhdlSlicePositions& positions);
    // Whether `slice` is a slice of a name whose range is written as
    // `l to r` / `l downto r` (lower_hir_vhdl_slice_positions' positions
    // are its own).
    [[nodiscard]] bool hir_vhdl_written_name_slice(semantic::ExpressionId slice) const;
    // The binary characters of a run-time slice of a BIT_VECTOR, for TextIO
    // WRITE (IEEE 1076-2019 16.4).
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_bit_slice_text(semantic::ExpressionId slice_id);
    // The element width of a one-dimensional array subtype, or nullopt.
    [[nodiscard]] std::optional<std::size_t> hir_vhdl_vector_element_width(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // `open_array`: the profile of an unconstrained array type, whose
    // bounds every object supplies. STRING objects otherwise keep their
    // lengths in string storage; `string_elements` shapes them too.
    // `static_bounds`: a subtype whose bounds fold is shaped too (an alias
    // of a shaped object through a constrained subtype, 6.6.2).
    [[nodiscard]] std::optional<HirVhdlShapedProfile> hir_vhdl_shaped_profile(
        const semantic::vhdl::SubtypeIndication& subtype,
        bool open_array = false, bool string_elements = false,
        bool static_bounds = false) const;
    // The profile of the objects of an access type that designates an
    // unconstrained array (IEEE 1076-2008 5.4.1), or nullopt.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_heap_profile(
        const semantic::vhdl::TypeDefinition& access_type) const;
    // A local constant computed when its declaration is elaborated: one with
    // run-time bounds, or an integer whose initializer does not fold.
    [[nodiscard]] bool hir_vhdl_elaborated_constant(
        const semantic::vhdl::Declaration& declaration) const;
    // The profile of an array value with run-time bounds: a shaped object,
    // a qualified one, or a concatenation with one (9.2.5).
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_value_profile(semantic::ExpressionId expression) const;
    // An operand of a predefined relation whose length only run time gives:
    // hir_vhdl_shaped_value_profile, or the call of a function whose
    // unconstrained one-dimensional result (not STRING, which compares as
    // text) has the bounds of the value it returns (4.2.1;
    // hir_vhdl_shaped_call_profile) and no static width (KF-1219-3: such a
    // call took a guessed width, a false length error).
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_relation_profile(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    compute_hir_vhdl_shaped_value_profile(semantic::ExpressionId expression) const;
    // hir_vhdl_shaped_value_profile and hir_vhdl_shaped_runtime_value of the
    // expressions one outermost query asked about: those of a chain of
    // logical operators ask each other of every operand, twice per level
    // (audit r39 P1: elaboration doubled per operand). Within one query the
    // lowerer's state does not change; cleared when it returns.
    struct HirVhdlShapedQueryMemo {
        // (unit, process scope, active callable, expression)
        using Key = std::tuple<const void*, std::uint32_t, std::size_t, std::uint32_t>;
        std::size_t depth { };
        std::map<Key, std::optional<HirVhdlShapedProfile>> profiles;
        std::map<Key, bool> runtime_values;
    };
    mutable HirVhdlShapedQueryMemo hir_vhdl_shaped_query_memo_;
    [[nodiscard]] HirVhdlShapedQueryMemo::Key hir_vhdl_shaped_query_memo_key(
        semantic::ExpressionId expression) const noexcept
    {
        return { specialized_hir_unit_, hir_process_scope_.value(),
            active_hir_callable_.value_or(static_cast<std::size_t>(-1)),
            expression.value() };
    }
    struct HirVhdlShapedQueryScope {
        HirVhdlShapedQueryMemo& memo;
        explicit HirVhdlShapedQueryScope(HirVhdlShapedQueryMemo& owner) noexcept
            : memo(owner)
        {
            ++memo.depth;
        }
        HirVhdlShapedQueryScope(const HirVhdlShapedQueryScope&) = delete;
        HirVhdlShapedQueryScope& operator=(const HirVhdlShapedQueryScope&) = delete;
        ~HirVhdlShapedQueryScope()
        {
            if (--memo.depth == 0U) {
                memo.profiles.clear();
                memo.runtime_values.clear();
            }
        }
    };
    // Such a value in a container register of its own shape.
    [[nodiscard]] std::optional<
        std::pair<ContainerRegisterId, HirVhdlShapedProfile>>
    lower_hir_vhdl_shaped_container(
        semantic::ExpressionId expression, const frontend::SourceSpan& span);
    // The index range of a packed array value of `profile`'s type whose own
    // bounds the context does not give (9.3.3.3, 9.3.2).
    [[nodiscard]] HirPackedRange hir_vhdl_shaped_packed_range(
        const HirVhdlShapedProfile& profile, semantic::ExpressionId value,
        std::size_t width) const;
    // `value` in the element representation `domain` of a shaped payload.
    [[nodiscard]] RegisterId conform_hir_vhdl_shaped_domain(
        RegisterId value, frontend::ValueDomain domain);
    // The run-time-shaped profile of the unconstrained array type of
    // `subtype`, or nullopt.
    // With `string_elements`, a STRING too (5.3.2.2).
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_open_profile(
        const semantic::vhdl::SubtypeIndication& subtype,
        bool string_elements = false) const;
    // The shaped profile an `in` unconstrained array formal takes when its
    // actual's index range is known only at run time (a slice with
    // non-static bounds, or a shaped value; IEEE 1076-2008 4.2.2.2), or
    // nullopt when the actual has a static width. With `runtime_shape`
    // (a call past the derived-unit budget, hir_vhdl_call_parameter_unit)
    // an actual of static shape is passed so too: the formal's index range
    // is a value of the activation (5.3.2.2 e) 3), 9.4.3).
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_formal_profile(semantic::DeclarationId formal,
        semantic::ExpressionId actual, bool runtime_shape = false,
        std::optional<semantic::DeclarationId> callable = std::nullopt) const;
    // Whether this unit has any shaped object or shaped access type.
    [[nodiscard]] bool hir_vhdl_shaped_active() const;
    // The heap object denoted by `p.all`, or by `p` when `prefix`.
    [[nodiscard]] const HirVhdlShapedLocal* hir_vhdl_shaped_heap_view(
        semantic::ExpressionId expression, bool prefix) const;
    // A shaped name used as the prefix of an index, slice or attribute.
    [[nodiscard]] const HirVhdlShapedLocal* hir_vhdl_shaped_prefix(
        semantic::ExpressionId expression) const;
    // Without `load`, the bound container holds nothing until
    // load_hir_vhdl_shaped reads the object into it: an assignment to a
    // part loads the object after its value is evaluated, which may itself
    // have changed other elements (10.6.2.1).
    [[nodiscard]] std::optional<HirVhdlShapedBound> bind_hir_vhdl_shaped(
        const HirVhdlShapedLocal& local, const frontend::SourceSpan& span,
        bool load = true);
    void load_hir_vhdl_shaped(const HirVhdlShapedBound& bound);
    void store_hir_vhdl_shaped(const HirVhdlShapedBound& bound);
    // The row a name denotes, as the prefix of a slice (8.5).
    [[nodiscard]] const HirVhdlShapedLocal* hir_vhdl_shaped_row_view(
        semantic::ExpressionId expression) const;
    // A shaped object or a row of one: the prefix of a slice, or of the
    // attribute that gives a slice its range.
    [[nodiscard]] const HirVhdlShapedLocal* hir_vhdl_shaped_slice_prefix(
        semantic::ExpressionId expression) const;
    // `new T(r)` or `new T'(v)` for a shaped heap (IEEE 1076-2008 9.3.7);
    // `allocated` is the allocator's subtype mark.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_shaped_allocator(
        const HirVhdlAccessHeap& heap,
        std::span<const semantic::vhdl::RangeConstraint> constraints,
        std::optional<semantic::ExpressionId> initializer,
        const std::optional<semantic::vhdl::SubtypeIndication>& allocated,
        const frontend::SourceSpan& span);
    // The profile of a record subtype with an element whose index ranges
    // each object supplies (IEEE 1076-2008 5.3.3), or nullopt.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_record_profile(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // `p.all`, `p.e` or `p.e.f` for a heap of shaped records.
    [[nodiscard]] std::optional<HirVhdlShapedRecordPath>
    hir_vhdl_shaped_record_path(semantic::ExpressionId expression) const;
    // Selects the element at `position` of the record `path` denotes (8.3).
    [[nodiscard]] static bool select_hir_vhdl_shaped_record_element(
        HirVhdlShapedRecordPath& path, std::optional<std::size_t> position);
    // The path an expanded name `p.e.f` with handle object `p` denotes.
    [[nodiscard]] std::optional<HirVhdlShapedRecordPath>
    hir_vhdl_shaped_record_name_path(semantic::ExpressionId expression,
        std::string_view text) const;
    // The shaped array element a record path selects, as a heap view.
    [[nodiscard]] const HirVhdlShapedLocal* hir_vhdl_shaped_member_view(
        semantic::ExpressionId expression,
        const HirVhdlShapedRecordPath& path) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_shaped_handle(
        const HirVhdlShapedRecordPath& path,
        const HirVhdlAccessHeap& heap, const frontend::SourceSpan& span);
    // A static element, or a whole record, read through a record path.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_shaped_record_read(
        semantic::ExpressionId expression,
        const HirVhdlShapedRecordPath& path, std::size_t expected_width,
        const frontend::SourceSpan& span);
    [[nodiscard]] bool lower_hir_vhdl_shaped_record_write(
        const HirVhdlShapedRecordPath& path, semantic::ExpressionId value,
        const frontend::SourceSpan& span);
    // Shaped record objects (IEEE 1076-2008 5.3.3, 6.4.2.3, 4.2.2.2): a
    // variable, constant or subprogram formal of a record type with an
    // element whose index ranges each object supplies, held as the
    // aggregate container of its base type's profile when those ranges are
    // known only at run time. See lowerer_hir_vhdl_shaped_record.cpp.
    // The profile of the objects of `subtype`'s base record type, every
    // element of open index ranges shaped, or nullopt.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_record_base_profile(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The container and (ignored) index register holding the record a path
    // starts from: a heap object by its handle, or a record object.
    [[nodiscard]] std::optional<std::pair<ContainerRegisterId, RegisterId>>
    lower_hir_vhdl_shaped_record_root(const HirVhdlShapedRecordPath& path,
        const frontend::SourceSpan& span);
    // The shaped profile a record formal with open elements takes when its
    // actual is a shaped record object or a record aggregate (whose element
    // ranges are its values', 9.3.3.2), or with `runtime_shape` (a call
    // past the derived-unit budget) for any actual of such a formal.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_record_formal_profile(semantic::DeclarationId formal,
        semantic::ExpressionId actual, bool runtime_shape) const;
    // The profile of a variable or constant of a record subtype that gives
    // every open element's index ranges, not all of whose bounds fold
    // (`variable x : rec(f(1 to n))`), or nullopt.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_record_object_profile(
        const semantic::vhdl::Declaration& declaration) const;
    // The value of each element of `profile` a record aggregate gives, by
    // position, name or `others` (9.3.3.2), or nullopt.
    [[nodiscard]] std::optional<
        std::vector<std::optional<semantic::ExpressionId>>>
    hir_vhdl_shaped_record_aggregate_values(
        const HirVhdlShapedProfile& profile,
        const semantic::vhdl::Expression& aggregate) const;
    // Assigns `value` to the shaped record `target` of `profile`: each
    // shaped element keeps its index ranges (10.6.2.1, 14.4.2.5).
    [[nodiscard]] bool lower_hir_vhdl_shaped_record_assign(
        ContainerRegisterId target, const HirVhdlShapedProfile& profile,
        semantic::ExpressionId value, const frontend::SourceSpan& span);
    // A variable or constant of a record subtype whose element index ranges
    // do not all fold: nullopt when it is not one, else whether it was
    // elaborated as a shaped record object (14.4.2.5).
    [[nodiscard]] std::optional<bool> lower_hir_vhdl_shaped_record_declaration(
        semantic::DeclarationId declaration);
    // Copies a shaped record formal of mode out or inout back to its
    // actual (4.2.2.2).
    [[nodiscard]] bool lower_hir_vhdl_shaped_record_copy_out(
        semantic::ExpressionId actual, ContainerRegisterId value,
        const HirVhdlShapedProfile& profile, const frontend::SourceSpan& span);
    // A new value of `profile` with the index ranges `shape` gives each
    // open array, every element at its default (IEEE 1076-2008 6.4.2.3).
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_create(const HirVhdlShapedProfile& profile,
        const semantic::vhdl::SubtypeIndication& shape);
    // `value` as a value of `profile`, its open ranges taken from itself
    // (IEEE 1076-2008 9.3.7, 9.3.3.2).
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_materialize(const HirVhdlShapedProfile& profile,
        semantic::ExpressionId value, const frontend::SourceSpan& span);
    // `<`, `<=`, `>` or `>=` of one-dimensional arrays one of which is a
    // shaped value (IEEE 1076-2008 9.2.3): nullopt when this lowering does
    // not apply, an empty register when it applies and failed.
    // `(l to r => e)` of an array of unconstrained arrays whose row e is a
    // value of run-time index range (9.3.3.3, 5.3.2.2): a value of the
    // nested `profile` (outer_rank 1) with the choice's range and the row's.
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_open_rows(const HirVhdlShapedProfile& profile,
        const semantic::vhdl::Expression& aggregate,
        const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<std::optional<RegisterId>>
    lower_hir_vhdl_shaped_ordering(const semantic::vhdl::Expression& comparison,
        const frontend::SourceSpan& span);
    // NUMERIC_STD / NUMERIC_BIT TO_INTEGER of an UNSIGNED or SIGNED value
    // whose length is known only when it is evaluated (a shaped value,
    // F-K-V120): the elements are read in turn from the left (IEEE
    // 1076-2008 16.8.5). None when `operand` is not such a value; an inner
    // none when it is and could not be lowered.
    [[nodiscard]] std::optional<std::optional<RegisterId>>
    lower_hir_vhdl_shaped_to_integer(semantic::ExpressionId operand,
        bool signed_operand, std::size_t width,
        const frontend::SourceSpan& span);
    // Whether `operand` is a one-dimensional array value of scalar BIT,
    // BOOLEAN or STD_ULOGIC elements whose length is known only when it is
    // evaluated (a shaped value): the operand of a reduction folded at run
    // time (lower_hir_vhdl_shaped_reduction).
    // `l op r` (AND, OR, NAND, NOR, XOR, XNOR) or `not v` of
    // one-dimensional arrays of BIT, BOOLEAN or STD_ULOGIC elements, an
    // operand of which has a length known only at run time (IEEE 1076-2008
    // 9.2.2): the result's profile, with the left operand's index range.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_logical_profile(semantic::ExpressionId expression) const;
    // Such an operation into a container of the left operand's shape, the
    // lengths checked when it is evaluated.
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_logical(semantic::ExpressionId expression,
        const HirVhdlShapedProfile& profile, const frontend::SourceSpan& span);
    // Whether `aggregate` is `(c => e, ..., others => f)` with one-value
    // choices or `(e, ..., others => f)` (IEEE 1076-2008 9.3.3.1).
    [[nodiscard]] bool hir_vhdl_shaped_choices_aggregate(
        const semantic::vhdl::Expression& aggregate) const;
    // `(a to b => e)` or `(a downto b => e)` of a one-dimensional array
    // type, its one choice a range known only at run time: the profile of a
    // value whose index range is that range (IEEE 1076-2008 9.3.3.3).
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_range_aggregate_profile(
        semantic::ExpressionId expression) const;
    // Whether `expression` is such an aggregate, whatever its context gives
    // its type; and the aggregate as a value of `profile`'s type.
    [[nodiscard]] bool hir_vhdl_shaped_range_aggregate(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_range_aggregate(semantic::ExpressionId expression,
        const HirVhdlShapedProfile& profile);
    // The prefix x of a choice `x'RANGE` (or 'REVERSE_RANGE) of a
    // one-dimensional x whose bounds are known only at run time (16.2.3):
    // such an aggregate's index range is x's, read when it is evaluated
    // (9.3.3.3; R58-P1). nullopt for any other choice.
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_vhdl_shaped_range_choice_prefix(const semantic::vhdl::Expression& choice) const;
    [[nodiscard]] bool hir_vhdl_shaped_reducible(
        semantic::ExpressionId operand) const;
    // The unary logical operators (reductions, IEEE 1076-2008 9.2.2) of such
    // a value: RESULT from the operator's identity, each element combined
    // with it by `operation` (the STD_LOGIC_1164 and STANDARD bodies' loop),
    // complemented for NAND, NOR and XNOR. None when `operand` is not such a
    // value; an inner none when it is and could not be lowered.
    [[nodiscard]] std::optional<std::optional<RegisterId>>
    lower_hir_vhdl_shaped_reduction(semantic::ExpressionId operand,
        runtime::simir::BinaryOperator operation, bool inverted,
        const frontend::SourceSpan& span);
    // An IEEE.STD_LOGIC_1164 vector conversion or mapping (TO_BITVECTOR,
    // TO_STDULOGICVECTOR, TO_STDLOGICVECTOR, TO_X01, TO_X01Z, TO_UX01; the
    // native callee typing stored) of a value whose length is known only
    // when it is evaluated: its result has the argument's length, indexed
    // LENGTH-1 downto 0, or 1 to LENGTH for the mappings, and each element
    // is the package body's conversion of the element at the same position
    // (IEEE 1076-2008 16.7).
    // The value `v` of `new T'(v)` (inside its qualifications) when its
    // length is known only when it is evaluated and its elements are held
    // as `profile`'s (IEEE 1076-2008 9.3.5, 9.3.7).
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_vhdl_shaped_qualified_value(semantic::ExpressionId initializer,
        const HirVhdlShapedProfile& profile,
        const semantic::vhdl::SubtypeIndication& designated) const;
    struct HirVhdlShapedLogicConversion {
        semantic::ExpressionId operand;
        std::optional<semantic::ExpressionId> xmap;
        semantic::VhdlNativeName name { };
        bool ascending { };
        frontend::ValueDomain operand_domain { frontend::ValueDomain::Unknown };
        HirVhdlShapedProfile profile;
    };
    [[nodiscard]] std::optional<HirVhdlShapedLogicConversion>
    hir_vhdl_shaped_logic_conversion(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_logic_conversion(
        const HirVhdlShapedLogicConversion& conversion,
        const frontend::SourceSpan& span);
    // An IEEE.NUMERIC_STD or IEEE.NUMERIC_BIT function (the native callee
    // typing stored, never its spelling) whose result length, or for a
    // relation an operand's length, is known only at run time: computed by
    // VhdlShapedOperation::numeric / numeric_relation as the package body
    // computes it (IEEE 1076-2008 16.8.5, G.2). `classes` holds, by
    // operand, a vector, an INTEGER or NATURAL, or an element.
    enum class HirVhdlNumericClass : std::uint8_t { vector, integer, element };
    struct HirVhdlShapedNumeric {
        VhdlShapedNumeric function { VhdlShapedNumeric::none };
        bool relation { };
        bool signed_vector { };
        const semantic::VhdlNativeIntrinsic* native { };
        // The operands in the formals' order.
        std::vector<semantic::ExpressionId> operands;
        std::vector<HirVhdlNumericClass> classes;
        // The result (for a function whose result is an array).
        HirVhdlShapedProfile profile;
    };
    // With `static_operands`, such a function of operands of static length
    // too (the zero divisor of the static "/", "rem" and "mod").
    [[nodiscard]] std::optional<HirVhdlShapedNumeric> hir_vhdl_shaped_numeric(
        semantic::ExpressionId expression, bool static_operands = false) const;
    // The array result of such a function, or for a relation its BOOLEAN
    // value (`relation_value`).
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_numeric(semantic::ExpressionId expression,
        const HirVhdlShapedNumeric& numeric, const frontend::SourceSpan& span,
        RegisterId* relation_value);
    // The operation of such a function with its operands evaluated, or with
    // the values `lowered` (by operand) its caller evaluated.
    [[nodiscard]] std::optional<VhdlShaped>
    lower_hir_vhdl_shaped_numeric_operands(const HirVhdlShapedNumeric& numeric,
        const frontend::SourceSpan& span, const std::vector<RegisterId>* lowered);
    // Whether the status bits `bits` of a numeric operation are all clear.
    [[nodiscard]] RegisterId lower_hir_vhdl_numeric_status_clear(
        RegisterId status, std::uint64_t bits);
    // DIVMOD's "internal error" reports, as many as the status counts.
    void lower_hir_vhdl_numeric_division_errors(RegisterId status,
        const std::string& package, const SourceLocation& location);
    // The static "/", "rem" or "mod" of NUMERIC_STD / NUMERIC_BIT whose
    // divisor is zero when it is evaluated: DIVMOD's report, then its index
    // failure or its result (G.2); `destination` holds the static result.
    void lower_hir_vhdl_numeric_zero_divisor(semantic::ExpressionId expression,
        RegisterId lhs, RegisterId rhs, RegisterId destination);
    // A vector operand of a numeric function or a concatenation as a shaped
    // value: a shaped value itself, a slice of an object of static length
    // with bounds known only at run time, or a value of static length (the
    // value `lowered` when its caller evaluated it).
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_operand(semantic::ExpressionId operand,
        const HirVhdlShapedProfile& profile, const frontend::SourceSpan& span,
        std::optional<RegisterId> lowered = std::nullopt);
    // A slice whose bounds are known only at run time of a one-dimensional
    // object of static length (8.5), as a concatenation operand: the
    // prefix's profile (F-K-V142 R4d). With `range_selectors`, also
    // `c(x'RANGE)` whose range only run time gives (KF-1217-61), which only
    // lower_hir_vhdl_shaped_dynamic_slice lowers.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_dynamic_slice(semantic::ExpressionId expression,
        bool range_selectors = false) const;
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_dynamic_slice(semantic::ExpressionId expression,
        const frontend::SourceSpan& span);
    // `slice` a slice whose range only run time gives, compared with
    // `other` of static, nonzero length and no shaped value (audit r37 O3):
    // the slice's profile.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_dynamic_slice_relation_operand(
        semantic::ExpressionId slice, semantic::ExpressionId other) const;
    // A predefined relation or logical operation (`not` included) that
    // hir_vhdl_shaped_runtime_value takes: shaped wherever it is evaluated.
    [[nodiscard]] bool hir_vhdl_shaped_runtime_operation(
        semantic::ExpressionId expression) const;
    // A name of an object alias whose subtype indication is absent or has
    // no constraint: it has the aliased object's index range (6.6.2), which
    // the static range queries do not give for the name (placeholders).
    [[nodiscard]] bool hir_vhdl_unconstrained_alias_name(
        semantic::ExpressionId expression) const;
    // A STD_ULOGIC value's element positions (U X 0 1 Z W L H -) from the
    // left, 4 bits each: an unsigned integer in the value's predefined
    // order (IEEE 1076-2008 9.2.3). At most 16 elements.
    [[nodiscard]] RegisterId lower_hir_vhdl_logic9_positions(RegisterId value);
    // Whether a logical operator's operand of static width is an array
    // (wider than one element, a string literal or aggregate, or of an
    // array subtype), not a scalar of the one-bit element type (9.2.2).
    [[nodiscard]] bool hir_vhdl_static_array_operand(
        semantic::ExpressionId operand) const;
    // Whether `expression` is shaped although no shaped object is active:
    // a numeric function of run-time length or a concatenation with such a
    // dynamic slice.
    [[nodiscard]] bool hir_vhdl_shaped_runtime_value(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool compute_hir_vhdl_shaped_runtime_value(
        semantic::ExpressionId expression) const;
    // `static_bounds`: as hir_vhdl_shaped_profile's.
    [[nodiscard]] bool lower_hir_vhdl_shaped_declaration(
        semantic::DeclarationId declaration, bool static_bounds = false);
    // An object alias of a shaped object (IEEE 1076-2008 6.6.2): without a
    // subtype indication (or with an unconstrained one) it names the same
    // shaped object; with one it views the object's elements through that
    // subtype's bounds, which for an object never written (a constant, a
    // formal of mode in) is a shaped copy made when the alias declaration
    // is elaborated. Nullopt when the alias is not of a shaped object (or
    // of a shaped variable through a subtype), false when lowering failed.
    // The matching-element check of an alias of a whole array object
    // whose range the call gives (6.6.2, 14.4.2.6); false when its
    // subtype's length cannot be lowered.
    [[nodiscard]] bool lower_hir_vhdl_alias_element_check(
        semantic::DeclarationId alias);
    // The index range an object alias's own subtype indication gives its
    // view (6.6.2 c) 2)), or the one of a declared subtype (6.3): its only
    // array index constraint, with a written direction; null for any other
    // declaration.
    [[nodiscard]] const semantic::vhdl::RangeConstraint*
    hir_vhdl_alias_view_constraint(semantic::DeclarationId alias) const;
    // 'LEFT, 'RIGHT, 'LOW, 'HIGH, 'LENGTH or 'ASCENDING of an alias whose
    // view bounds do not fold (6.6.2 d), 16.2.3): the bounds captured when
    // the alias was elaborated, or its bound expressions when they are
    // activation invariant. Nullopt for any other expression; a nullopt
    // value when the bounds cannot be read.
    // Whether `expression` is such an attribute of an alias whose view
    // bounds do not fold (lower_hir_vhdl_alias_view_attribute lowers it):
    // true for 'ASCENDING (BOOLEAN), false for an integer bound or 'LENGTH;
    // nullopt for any other expression.
    [[nodiscard]] std::optional<bool> hir_vhdl_alias_view_attribute_ascending(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<std::optional<RegisterId>>
    lower_hir_vhdl_alias_view_attribute(
        semantic::ExpressionId expression, std::size_t expected_width);
    [[nodiscard]] std::optional<bool> lower_hir_vhdl_shaped_alias(
        semantic::DeclarationId declaration);
    // The shaped object that a name of an alias of all of it denotes, for a
    // whole read or assignment (6.6.2); null otherwise.
    [[nodiscard]] const HirVhdlShapedLocal* hir_vhdl_shaped_whole_alias(
        semantic::ExpressionId expression) const;
    // Whether `range`, `X'left to|downto X'right` written as X'RANGE (or
    // X'REVERSE_RANGE) of an X whose bounds are known only at run time,
    // ascends: a one-bit register read from X now (16.2.3). nullopt when
    // the range is not of that form; an empty register when X cannot be
    // read.
    [[nodiscard]] std::optional<std::optional<RegisterId>>
    lower_hir_vhdl_shaped_range_ascending(
        const semantic::vhdl::RangeConstraint& range,
        const frontend::SourceSpan& span);
    // The same for X a STRING held as a runtime string whose direction only
    // run time gives (its descending register, hir_vhdl_runtime_string_bounds).
    [[nodiscard]] std::optional<std::optional<RegisterId>>
    lower_hir_vhdl_string_range_ascending(const semantic::vhdl::RangeConstraint& range);
    [[nodiscard]] const HirVhdlShapedLocal* hir_vhdl_shaped_name(
        semantic::ExpressionId expression) const;
    [[nodiscard]] const HirVhdlShapedLocal* hir_vhdl_shaped_element(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::pair<const HirVhdlShapedLocal*,
        std::span<const semantic::ExpressionId>>
    hir_vhdl_shaped_element_selectors(semantic::ExpressionId expression) const;
    // The range of the shaped object, row or element the prefix of an array
    // attribute names, with the dimension the attribute selects.
    [[nodiscard]] std::optional<HirVhdlShapedAttributeUse>
    hir_vhdl_shaped_attribute_range(
        const semantic::vhdl::Expression& attribute) const;
    [[nodiscard]] std::optional<HirVhdlShapedAttributeUse>
    hir_vhdl_shaped_attribute(semantic::ExpressionId expression) const;
    struct HirVhdlShapedSlice {
        const HirVhdlShapedLocal* local { };
        semantic::ExpressionId first;
        semantic::ExpressionId last;
        bool descending { };
        // `x(r'RANGE)` or `x(r'REVERSE_RANGE)` (8.5): the attribute name
        // whose range the slice has (first and last are not bounds then).
        std::optional<semantic::ExpressionId> range;
        // The slice name itself, when the slice is one (not an element's).
        std::optional<semantic::ExpressionId> expression;
    };
    [[nodiscard]] std::optional<HirVhdlShapedSlice> hir_vhdl_shaped_slice(
        semantic::ExpressionId expression) const;
    // A slice by a static 'RANGE or 'REVERSE_RANGE whose range lies outside
    // its prefix's static index range, or runs the other way (8.5): the
    // slice's width and whether the direction is what differs.
    struct HirVhdlStaticSliceOutside {
        std::size_t width { };
        bool direction { };
    };
    [[nodiscard]] std::optional<HirVhdlStaticSliceOutside>
    hir_vhdl_static_range_slice_outside(
        semantic::ExpressionId expression, std::size_t expected_width) const;
    // A slice whose range runs the other way from its prefix's index range,
    // both directions known at elaboration, that is null or whose bounds
    // only run time gives: an error when it is evaluated, null or not (IEEE
    // 1076-2008 8.5; owner Q-R31-1). A non-null one of static bounds is
    // reported by the bounds checks.
    /// The direction of the index range a named object or alias is declared
    /// with (an alias's own subtype, IEEE 1076-2008 6.6.2; an alias viewing
    /// a whole object, that object's): none for a name of no such
    /// declaration (its range decides), unknown for an alias whose direction
    /// is not told statically.
    enum class HirDeclaredDirection : std::uint8_t { none, ascending, descending, unknown };
    /// Whether a name's alias views a whole alias declared with its own
    /// subtype (`alias b : t is x; alias c is b`, 6.6.2). The checks of a
    /// slice's static bounds follow c to x, not to b's range.
    [[nodiscard]] bool hir_vhdl_views_alias(
        semantic::ExpressionId expression) const;
    [[nodiscard]] HirDeclaredDirection hir_vhdl_declared_index_direction(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_vhdl_static_slice_direction_mismatch(
        semantic::ExpressionId expression) const;
    void lower_hir_vhdl_slice_direction_failure(semantic::ExpressionId expression);
    // A written slice of a function's result whose index range only its
    // value gives (4.2.1, 8.5): the result's profile.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_call_result_slice(semantic::ExpressionId expression) const;
    // The slice operation, its bounds in operands[0..1]. A slice whose
    // direction is known only at run time (the range of a shaped r) holds
    // the one-bit descending register in operands[2]: it is emitted by
    // emplace_hir_vhdl_shaped_slice only (the runtime rejects three
    // operands).
    [[nodiscard]] std::optional<VhdlShaped> lower_hir_vhdl_shaped_slice(
        const HirVhdlShapedSlice& slice, VhdlShapedOperation operation);
    void emplace_hir_vhdl_shaped_slice(VhdlShaped operation);
    // The condition operator "??" of a one-bit BIT, STD_ULOGIC or
    // four-state value (IEEE 1076-2008 9.2.9, 16.7), a BOOLEAN.
    [[nodiscard]] RegisterId lower_hir_vhdl_condition_operator(RegisterId operand);
    // An aggregate without a length of its own (`(others => e)`) assigned
    // to a slice takes the slice's index range (9.3.3.3): a value of that
    // range, whose bounds `slice` holds.
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_shaped_slice_aggregate(const VhdlShaped& slice,
        const HirVhdlShapedProfile& profile, semantic::ExpressionId value);
    // Assigns an aggregate of rows to `target`, an array whose element index
    // range is known only at run time (IEEE 1076-2008 9.3.3.3); none when the
    // aggregate has another form.
    std::optional<bool> lower_hir_vhdl_shaped_rows_aggregate(
        ContainerRegisterId target, const HirVhdlShapedProfile& profile,
        const semantic::vhdl::Expression& aggregate);
    // Whether `rows` is an array of open one-dimensional arrays and `packed`
    // the same array type with a static element index range, whose elements
    // hold a whole row each.
    [[nodiscard]] static bool hir_vhdl_shaped_packed_rows(
        const HirVhdlShapedProfile& rows, const HirVhdlShapedProfile& packed);
    // Assigns `source` to `target` row by row, by position, one of them an
    // array of open rows (`rows`), the other of packed rows of `packed`: the
    // lengths are checked first (IEEE 1076-2008 10.6.2.1).
    void lower_hir_vhdl_shaped_packed_rows_copy(ContainerRegisterId target,
        ContainerRegisterId source, ContainerRegisterId rows,
        const HirVhdlShapedProfile& packed, const frontend::SourceSpan& span);
    // The value of `source`, an array of packed rows, as an array of open
    // rows of `profile`, with the same index ranges.
    [[nodiscard]] ContainerRegisterId lower_hir_vhdl_shaped_open_packed_rows(
        const HirVhdlShapedProfile& profile, ContainerRegisterId source,
        const HirVhdlShapedProfile& packed, const frontend::SourceSpan& span);
    // `v(i) := s`, a one-dimensional row of run-time length of a shaped
    // array (an array of open arrays, or of elements whose index range is
    // known only at run time) from a shaped one-dimensional value: the
    // lengths are checked, then the elements are assigned by position
    // (10.6.2.1). `row` is the row's element_write, its operands the row's
    // indexes.
    void lower_hir_vhdl_shaped_row_copy(const VhdlShaped& row,
        const HirVhdlShapedProfile& profile, ContainerRegisterId source,
        const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<HirVhdlShapedAccess> hir_vhdl_shaped_access(
        semantic::ExpressionId expression) const;
    // `v(i)` of an array of open arrays: a row of run-time length.
    // `p(i).m` (`p(i).a.b`): a record element (nested) of an element of a
    // shaped array, as the bits it occupies in that element (8.3, 5.3.3).
    struct HirVhdlShapedElementMember {
        HirVhdlShapedAccess element;
        std::size_t offset { };
        std::size_t width { };
        bool signed_value { };
    };
    [[nodiscard]] std::optional<HirVhdlShapedElementMember>
    hir_vhdl_shaped_element_member(semantic::ExpressionId expression) const;
    // An out or inout array formal `source` back into its actual, a slice of
    // a whole variable whose length is known only at run time: element by
    // element after a length check (IEEE 1076-2008 4.2.2.2, 10.6.2.1).
    [[nodiscard]] bool lower_hir_vhdl_shaped_runtime_slice_copy_out(
        semantic::ExpressionId actual,
        runtime::simir::ContainerRegisterId source,
        const HirVhdlShapedProfile& profile,
        const frontend::SourceSpan& span);
    // Whether `expression` is a part (a selected element, an indexed name or
    // a slice, at any depth, IEEE 1076-2008 8.3-8.5) of an element of an
    // array with run-time bounds (`p(i).m(j).f`).
    [[nodiscard]] bool hir_vhdl_shaped_element_part(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirVhdlShapedAccess> hir_vhdl_shaped_row(
        semantic::ExpressionId expression) const;
    // The profile of the elements of an array of open arrays.
    [[nodiscard]] HirVhdlShapedProfile hir_vhdl_shaped_row_profile(
        const HirVhdlShapedProfile& profile) const;
    // TO_STRING of a one-dimensional shaped value of bit, logic or (with
    // `characters`, only) CHARACTER elements (IEEE 1076-2008 5.7).
    // Whether a TO_STRING image of a standard-logic vector holds an element
    // other than '0', '1', 'L' or 'H' (IS_X, IEEE 1076-2008 16.7).
    [[nodiscard]] RegisterId lower_hir_vhdl_text_has_metavalue(
        StringRegisterId pattern);
    // The octal (group 3) or hexadecimal (group 4) digits of a bit
    // pattern of run-time length, as TO_OSTRING / TO_HSTRING give them
    // (IEEE 1076-2008 16.7, 16.8.1).
    [[nodiscard]] StringRegisterId lower_hir_vhdl_radix_text(
        StringRegisterId pattern, unsigned group, bool sign_extend);
    // The characters of a shaped STRING (`characters`), or the string
    // representation of any shaped one-dimensional value, as 'IMAGE gives it
    // with `image_quotes` (IEEE 1076-2019 5.7, 16.2.2).
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_vhdl_shaped_image(
        semantic::ExpressionId expression, bool characters,
        bool image_quotes = false);
    // `(e1,e2,...)` of a one-dimensional shaped value's elements.
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_shaped_elements_image(const HirVhdlShapedProfile& profile,
        ContainerRegisterId value, bool image_quotes,
        const frontend::SourceSpan& span);
    // A call of a function whose result is a one-dimensional array of
    // an unconstrained type and whose bounds no static proof gives: the
    // result has the bounds of the returned value (IEEE 1076-2008 4.2.1),
    // so the call returns a shaped value.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_call_profile(
        semantic::ExpressionId expression, bool open_rows = false) const;
    // A type conversion to an unconstrained array type of a value whose
    // bounds are known only at run time (IEEE 1076-2008 9.3.6): its operand
    // and that operand's profile.
    [[nodiscard]] std::optional<
        std::pair<semantic::ExpressionId, HirVhdlShapedProfile>>
    hir_vhdl_shaped_conversion(semantic::ExpressionId expression) const;
    // An argument of a package subprogram call whose length is known only
    // when it is evaluated: a shaped call result or a conversion of one.
    [[nodiscard]] bool hir_vhdl_runtime_shaped_argument(
        semantic::ExpressionId argument) const;
    [[nodiscard]] std::optional<ContainerRegisterId> lower_hir_vhdl_shaped_call(
        semantic::ExpressionId expression, const HirVhdlShapedProfile& profile);
    // `return v` from a frame whose result is shaped.
    [[nodiscard]] bool lower_hir_vhdl_shaped_return(
        std::size_t frame, semantic::ExpressionId value);
    // An attribute of such a call (`f(x)'left`), or a slice of a packed
    // array by the range of a shaped value (`a(f(x)'range)`, 8.5); nullopt
    // when `expression` is neither.
    [[nodiscard]] std::optional<std::optional<RegisterId>>
    lower_hir_vhdl_shaped_range_use(
        semantic::ExpressionId expression, std::size_t expected_width);
    [[nodiscard]] std::optional<VhdlShaped> lower_hir_vhdl_shaped_access(
        const HirVhdlShapedAccess& access, VhdlShapedOperation operation);
    // target(first to/downto last) := source, a one-dimensional value whose
    // length and bounds are known only at run time (10.6.2.1, 8.5).
    void lower_hir_vhdl_shaped_slice_copy(
        const runtime::simir::VhdlShaped& slice,
        const HirVhdlShapedProfile& profile, ContainerRegisterId source,
        const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<std::size_t> hir_vhdl_shaped_width(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<frontend::ValueDomain> hir_vhdl_shaped_domain(
        semantic::ExpressionId expression) const;
    // Lowers an element, attribute or whole-object read of a shaped object;
    // nullopt when `expression` is none of these.
    [[nodiscard]] std::optional<std::optional<RegisterId>>
    lower_hir_vhdl_shaped_expression(
        semantic::ExpressionId expression, std::size_t expected_width);
    // A value assigned to (part of) a shaped object: `width` bits when
    // known, an aggregate in the object's type.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_shaped_value(
        semantic::ExpressionId value, const HirVhdlShapedProfile& profile,
        std::optional<std::size_t> width);
    // Whether a value's length is known without evaluating it: a string
    // literal, a positional aggregate, or a static width (9.3.2, 9.3.3.3).
    [[nodiscard]] bool hir_vhdl_shaped_sized_value(
        semantic::ExpressionId value) const;
    // A shaped STRING of the characters of `text`, left to
    // left + length - 1, ascending (9.2.5, 16.3).
    [[nodiscard]] ContainerRegisterId lower_hir_vhdl_shaped_text(
        const HirVhdlShapedProfile& profile, StringRegisterId text,
        std::int64_t left);
    // The same from the run-time bound `left`, ascending or descending
    // (8.5): left to left + length - 1, or left downto left - length + 1.
    [[nodiscard]] ContainerRegisterId lower_hir_vhdl_shaped_text(
        const HirVhdlShapedProfile& profile, StringRegisterId text,
        RegisterId left, bool descending);
    // Fails the run unless a non-null STRING index range lies in POSITIVE
    // (5.3.2.2, 16.3).
    void check_hir_vhdl_shaped_string_bounds(
        ContainerRegisterId value, const frontend::SourceSpan& span);
    // Fails the run unless a non-null index range of a one-dimensional
    // array of `designated`'s type lies in that type's index subtype
    // (5.3.2.2): NATURAL for the STD.STANDARD vectors but STRING (16.3).
    void check_hir_vhdl_shaped_index_subtype(ContainerRegisterId value,
        const semantic::vhdl::SubtypeIndication& designated,
        semantic::ScopeId scope, const frontend::SourceSpan& span);
    // The range of the index subtype of a one-dimensional array type.
    [[nodiscard]] std::optional<HirPackedRange> hir_vhdl_array_index_subtype_range(
        const semantic::vhdl::SubtypeIndication& designated,
        semantic::ScopeId scope) const;
    // Emits a failing check when a known index range of a local object's
    // subtype, or of an element of it, is outside its index subtype
    // (5.3.2.2): a declaration elaborated with the bounds one call gives.
    // The bounds a type conversion to an array type without an index range
    // takes from `operand` belong to the target's index subtype (9.3.6).
    void check_hir_vhdl_conversion_index_range(
        const semantic::vhdl::SubtypeIndication& target,
        const semantic::vhdl::SubtypeIndication& operand_subtype,
        semantic::ExpressionId operand, semantic::ScopeId scope,
        const frontend::SourceSpan& span);
    void check_hir_vhdl_declared_index_range(
        const semantic::vhdl::SubtypeIndication& written,
        semantic::ScopeId scope, const frontend::SourceSpan& span,
        std::size_t depth = 0U);
    // A STRING value whose bounds no static subtype gives (a named
    // aggregate, a call, a value held as text), as a shaped value; nullopt
    // when `profile` is not a STRING (with `converted`, another array of
    // CHARACTER: the STRING operand of a conversion to it, 9.3.6) or the
    // value has a static shape, an empty value when lowering failed.
    [[nodiscard]] std::optional<std::optional<ContainerRegisterId>>
    lower_hir_vhdl_shaped_string_value(const HirVhdlShapedProfile& profile,
        semantic::ExpressionId value, const frontend::SourceSpan& span,
        bool converted = false);
    [[nodiscard]] bool lower_hir_vhdl_shaped_whole_assignment(
        ContainerRegisterId target, const HirVhdlShapedProfile& profile,
        semantic::ExpressionId value);
    // Lowers a variable assignment to a shaped object or one of its
    // elements; nullopt when the target is neither.
    [[nodiscard]] std::optional<bool> lower_hir_vhdl_shaped_assignment(
        semantic::ExpressionId target, semantic::ExpressionId value);
    // The prefix of `x(x'range)`, a slice whose discrete range is its own
    // prefix's index range and so denotes the whole object (IEEE 1076-2008
    // 8.5).
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_vhdl_whole_range_slice(semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_vhdl_single_dynamic_range_aggregate(
        const semantic::vhdl::Expression& aggregate) const;
    [[nodiscard]] std::optional<HirPackedRange>
    hir_vhdl_named_aggregate_bounds(
        const semantic::vhdl::Expression& aggregate,
        const std::function<std::optional<std::int64_t>(
            semantic::ExpressionId)>& index = { }) const;
    [[nodiscard]] std::optional<HirVhdlFunctionResultShape>
    hir_vhdl_function_result_shape(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::optional<semantic::DeclarationId> selected_body = std::nullopt) const;
    // The body patterns hir_vhdl_function_result_shape proves first.
    // An integer element of a constant elaborated into a read-only signal.
    [[nodiscard]] std::optional<std::int64_t>
    hir_vhdl_elaborated_constant_element(
        semantic::ExpressionId expression) const;
    // `c(l to r)(i)`: the element of a static slice of such a constant.
    [[nodiscard]] std::optional<std::int64_t>
    hir_vhdl_elaborated_slice_constant_element(
        semantic::ExpressionId expression) const;
    // A shape proof of a call's result. Its body is read in the derived
    // parameter unit of the call's actuals (K4 B3: the formals have their
    // actuals' static values and index ranges, IEEE 1076-2008 5.3.2.2 e),
    // 14.6 b)), which hir_vhdl_parameter_proof enters.
    [[nodiscard]] std::optional<HirVhdlFunctionResultShape>
    hir_vhdl_function_result_proof(semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::optional<semantic::DeclarationId> selected_body) const;
    [[nodiscard]] std::optional<HirVhdlFunctionResultShape>
    compute_hir_vhdl_function_result_proof(semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::optional<semantic::DeclarationId> selected_body) const;
    // The one static shape every return value of the called function has.
    // A partially constrained record result is shaped only for
    // `record_result`; it has no index range.
    [[nodiscard]] std::optional<HirVhdlFunctionResultShape>
    hir_vhdl_returned_result_shape(semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::optional<semantic::DeclarationId> selected_body,
        bool record_result = false) const;
    [[nodiscard]] std::optional<HirVhdlFunctionResultShape>
    compute_hir_vhdl_returned_result_shape(semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::optional<semantic::DeclarationId> selected_body,
        bool record_result) const;
    // Runs `compute` (one of the two proofs above) in the derived parameter
    // unit of the call `expression` makes, memoized in that unit; in the
    // current unit when the call fixes no formal or the unit's budget is
    // spent (a proof there proves less, never another shape: 9.4.3).
    [[nodiscard]] std::optional<HirVhdlFunctionResultShape>
    hir_vhdl_parameter_proof(semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::optional<semantic::DeclarationId> selected_body,
        bool returned, bool record_result,
        const std::function<std::optional<HirVhdlFunctionResultShape>()>&
            compute) const;
    // Whether `expression` (an indexed name, slice or field, walked down to
    // its object) has a run-time index below a record field: 0 no; 1 yes;
    // 2 with an array element of the dynamic element's record between them
    // (`v(i).r(2).f`), which no path places (audit r20b T2-T4).
    [[nodiscard]] int hir_vhdl_dynamic_below_member(semantic::ExpressionId expression) const;
    // `X'range` / `X'reverse_range` (`range` is X'left to X'right or the
    // reverse) of a run-time STRING X whose direction is static though its
    // bounds are not: that direction (descending), reversed for
    // 'REVERSE_RANGE; nullopt otherwise (audit r20 R9).
    [[nodiscard]] std::optional<bool> hir_vhdl_string_prefix_range_direction(
        const semantic::vhdl::RangeConstraint& range) const;
    [[nodiscard]] std::optional<bool> hir_vhdl_range_direction(
        const semantic::vhdl::RangeConstraint& range,
        semantic::ScopeId process_scope) const;
    // A constraint's direction: its own, or its bounds' for a range written
    // with a range attribute (direction_from_bounds); nullopt if unknown.
    [[nodiscard]] std::optional<bool> hir_vhdl_constraint_descending(
        const semantic::vhdl::RangeConstraint& range) const
    {
        return range.direction_from_bounds
            ? hir_vhdl_range_direction(range, hir_process_scope_)
            : std::optional<bool> { range.descending };
    }
    // The value and subtype of element `element` (LEFT, RIGHT or DIRECTION)
    // of the constant range record `object` names, the operand of a range
    // expression (IEEE 1076-2019 5.3.3.2).
    struct HirVhdlRangeRecordElement {
        semantic::ExpressionId value;
        semantic::vhdl::SubtypeIndication subtype;
    };
    [[nodiscard]] std::optional<HirVhdlRangeRecordElement>
    hir_vhdl_range_record_element(semantic::ExpressionId object,
        std::string_view element) const;
    // `range` with folded bounds, a resolved direction and its null flag.
    [[nodiscard]] std::optional<semantic::vhdl::RangeConstraint>
    hir_vhdl_concrete_range(const semantic::vhdl::RangeConstraint& range,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<std::optional<HirPackedRange>>
    hir_vhdl_callable_formal_range(
        semantic::DeclarationId declaration,
        std::size_t dimension = 0U) const;
    [[nodiscard]] const std::vector<semantic::vhdl::ElementConstraint>*
    hir_vhdl_callable_formal_element_constraints(
        semantic::DeclarationId declaration) const;
    // The shape of a VHDL composite value (IEEE 1076-2008 5.3.2.2, 5.3.3):
    // the index range of each dimension, outermost first (empty for a
    // scalar or record; an unknown range is empty), and the static
    // constraints of the elements and record elements below.
    struct HirVhdlShape {
        std::vector<std::optional<HirPackedRange>> ranges;
        std::vector<semantic::vhdl::ElementConstraint> element_constraints;
        [[nodiscard]] bool complete() const noexcept;
        // A known null range in some dimension: the value has no elements
        // (IEEE 1076-2008 5.3.2.2).
        [[nodiscard]] bool null() const noexcept;
    };
    // hir_vhdl_shape results (see hir_vhdl_width_cache_).
    mutable std::unordered_map<HirVhdlQueryKey, HirVhdlShape,
        HirVhdlQueryKeyHash>
        hir_vhdl_shape_cache_;
    [[nodiscard]] std::optional<HirVhdlShape> compute_hir_vhdl_shape(
        semantic::ExpressionId expression) const;
    // The shape a subtype gives its objects.
    [[nodiscard]] std::optional<HirVhdlShape> hir_vhdl_subtype_shape(
        const semantic::vhdl::SubtypeIndication& subtype,
        semantic::ScopeId scope) const;
    // What an object supplies beyond its declared subtype: a formal's
    // actual, a signal's elaborated layout. A formal whose call fixes its
    // index ranges has them in its declared subtype, in the derived
    // parameter unit its body or shape proof is read in (K4 B3).
    [[nodiscard]] std::optional<HirVhdlShape> hir_vhdl_object_facts(
        semantic::DeclarationId declaration, std::size_t dimensions) const;
    // The shape of an object: its declared subtype completed by its facts.
    // The shape of `expression` where `context` is its expected type: a
    // literal or aggregate with an open range takes its bounds from itself
    // (IEEE 1076-2008 9.3.2, 9.3.3.3).
    // The subtype a fully constrained target gives a call of a `return
    // <identifier> of <type>` function as its value (IEEE 1076-2019 4.2.1
    // a, c, d).
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_return_identifier_context(semantic::ExpressionId value,
        const semantic::vhdl::SubtypeIndication& target) const;
    // A local of a `return <identifier> of <type>` function declared with
    // the return identifier's subtype (IEEE 1076-2019 4.2.1).
    [[nodiscard]] bool hir_vhdl_contextual_result_local(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] std::optional<HirVhdlShape> hir_vhdl_contextual_shape(
        semantic::ExpressionId expression,
        const semantic::vhdl::SubtypeIndication& context,
        semantic::ScopeId scope) const;
    // Whether an array expression's subtype is locally static, as a case
    // expression's decides when its length is checked (IEEE 1076-2008 10.9):
    // a name of an object declared unconstrained, or with bounds that name a
    // generic, is not; another expression is taken as it is.
    [[nodiscard]] bool hir_vhdl_locally_sized(
        semantic::ExpressionId expression_id) const;
    [[nodiscard]] std::optional<HirVhdlShape> hir_vhdl_object_shape(
        semantic::DeclarationId declaration, semantic::ScopeId scope) const;
    // Two composite operands whose static shapes have a level of different
    // lengths (never equal, 9.2.3).
    [[nodiscard]] bool hir_vhdl_shapes_differ(semantic::ExpressionId left,
        semantic::ExpressionId right) const;
    // Whether the static index ranges of a value and of the subtype it is
    // converted to have other lengths in some dimension, or in some
    // dimension of their elements: an error, also when both have the same
    // number of scalar elements (IEEE 1076-2008 9.3.6, 10.6.2.1). An
    // aggregate or a literal takes its shape from the subtype and is checked
    // where it is built.
    [[nodiscard]] bool hir_vhdl_value_misshaped(semantic::ExpressionId value,
        const HirVhdlShape& expected) const;
    [[nodiscard]] bool hir_vhdl_value_misshaped(semantic::ExpressionId value,
        const semantic::vhdl::SubtypeIndication& expected,
        semantic::ScopeId scope) const;
    // A record subtype with an element whose bounds are still open
    // (IEEE 1076-2008 5.3.3).
    [[nodiscard]] bool hir_vhdl_partially_constrained_record(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // Whether a function result takes its subtype from the call's context:
    // an unconstrained array or a partially constrained record (IEEE
    // 1076-2019 4.2.1).
    [[nodiscard]] bool hir_vhdl_context_sized(
        const semantic::vhdl::SubtypeIndication& result) const;
    // The subtype an aggregate target gives the value assigned to it (IEEE
    // 1076-2008 10.5.2.1, 10.6.2.1): `type` with each open record element
    // taken from the target element associated with it; nullopt while a
    // level stays open.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_aggregate_target_subtype(semantic::ExpressionId target,
        const semantic::vhdl::SubtypeIndication& type,
        semantic::ScopeId scope) const;
    // The shape a value of record subtype `record` has: an aggregate's open
    // elements take their bounds from the values (or, for `targets`, the
    // objects) they associate; any other value has its own shape (IEEE
    // 1076-2008 9.3.3.2, 1076-2019 6.4.2.2).
    [[nodiscard]] std::optional<HirVhdlShape> hir_vhdl_record_value_shape(
        semantic::ExpressionId value,
        const semantic::vhdl::SubtypeIndication& record,
        semantic::ScopeId scope, bool targets = false) const;
    // Fill the open ranges and element constraints of `subtype` from
    // `shape`.
    void apply_hir_vhdl_shape(semantic::vhdl::SubtypeIndication& subtype,
        const HirVhdlShape& shape, semantic::ScopeId scope) const;
    // The shape of the value an expression denotes: its subtype's, completed
    // from the object it names (the actual of a formal or port, an alias's
    // object) through its index, slice and member selections.
    [[nodiscard]] std::optional<HirVhdlShape> hir_vhdl_shape(
        semantic::ExpressionId expression) const;
    // The expressions and element types whose shape is being taken.
    mutable support::ActiveSet<std::uint32_t> hir_vhdl_shape_active_;
    mutable support::ActiveSet<std::uint32_t> hir_vhdl_subtype_shape_active_;
    // Expressions whose range is being taken from the shape service.
    mutable std::unordered_set<std::uint32_t> hir_vhdl_range_shapes_;
    struct HirConstantSelection {
        std::size_t offset { };
        std::size_t width { };
    };
    // A static slice of a prefix value whose position is not static, as
    // bits of that value.
    [[nodiscard]] std::optional<HirConstantSelection> hir_vhdl_value_slice(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirConstantSelection>
    hir_constant_selection(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<HirConstantSelection>
    hir_constant_element_selection(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<HirConstantSelection>
    hir_root_constant_selection(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // The bits a static VHDL name selects in the object it starts from,
    // through indices, slices and record elements in any order (`r.a(3)`,
    // `v(1).f(2 downto 1)`): hir_root_constant_selection stops at the
    // innermost record element. Any other expression as that function.
    [[nodiscard]] std::optional<HirConstantSelection>
    hir_object_constant_selection(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] bool hir_vhdl_static_index_outside(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_expression_signed(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_dynamic_index_supported(
        semantic::ExpressionId source,
        semantic::ExpressionId index,
        semantic::ScopeId process_scope) const;
    // A VHDL index expression of an enumeration type (IEEE 1076-2008 5.3.2.1):
    // its runtime value is the ordinal, widened before indexing.
    [[nodiscard]] bool hir_vhdl_enumeration_index(
        semantic::ExpressionId index,
        semantic::ScopeId process_scope) const;
    // A VHDL index expression that selects by its position in the index
    // type (5.3.2.1): one of an enumeration type as above, or a STD_ULOGIC
    // value (IEEE 1076-2019 16.7), whose nine-value element
    // widen_enumeration_ordinal turns into its position.
    [[nodiscard]] bool hir_vhdl_position_index(
        semantic::ExpressionId index,
        semantic::ScopeId process_scope) const;
    // The element subtype of a STD.STANDARD array type (BIT_VECTOR,
    // STRING, BOOLEAN_VECTOR, INTEGER_VECTOR, TIME_VECTOR, REAL_VECTOR;
    // IEEE 1076-2008 16.3) by its provided-type identity; none for others.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_predefined_array_element(semantic::vhdl::ProvidedType array) const;
    // The array type family an array subtype belongs to, for overload
    // resolution: STD_LOGIC_VECTOR and STD_ULOGIC_VECTOR, UNSIGNED, SIGNED
    // and BIT_VECTOR are distinct (IEEE 1076-2008 4.5.2). The family is the
    // provided-type identity of its base type (STD_LOGIC_VECTOR's is
    // STD_ULOGIC_VECTOR's); ProvidedType::none for a declared array type of
    // no provided family. Nullopt when the subtype is no known array.
    [[nodiscard]] std::optional<semantic::vhdl::ProvidedType>
    hir_vhdl_array_type_family(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    [[nodiscard]] bool hir_vhdl_same_nominal_array_type(
        const semantic::vhdl::SubtypeIndication& left,
        const semantic::vhdl::SubtypeIndication& right,
        semantic::ScopeId scope) const;
    // The enumeration type a VHDL for-loop parameter iterates over, when the
    // value names one; the parameter's runtime value is the ordinal.
    [[nodiscard]] bool hir_vhdl_boolean_loop_parameter(
        semantic::ExpressionId expression) const;
    [[nodiscard]] const semantic::vhdl::Statement* hir_vhdl_parameter_loop(
        semantic::ExpressionId expression) const;
    // The BOOLEAN, BIT, CHARACTER or STD_ULOGIC type of a VHDL for-loop
    // parameter; its loop counter holds the position in that type.
    [[nodiscard]] std::optional<support::VhdlIntrinsicEnumeration>
    hir_vhdl_intrinsic_loop_parameter(
        semantic::ExpressionId expression) const;
    // A for-loop parameter of BOOLEAN, BIT or STD_ULOGIC, whose loop
    // counter holds a position while its value is the literal at that
    // position (IEEE 1076-2019 10.10): its type, and the subtype every use
    // of its name sees.
    [[nodiscard]] std::optional<support::VhdlIntrinsicEnumeration>
    hir_vhdl_scalar_loop_parameter(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_scalar_loop_parameter_subtype(
        semantic::ExpressionId expression) const;
    // The subtype of the name of a for-loop parameter over an enumeration
    // type (IEEE 1076-2019 10.10): BOOLEAN, BIT, STD_ULOGIC, CHARACTER or a
    // declared enumeration type. None for an integer loop parameter or any
    // other name.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_loop_parameter_subtype(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<semantic::TypeId>
    hir_vhdl_loop_parameter_enumeration(
        semantic::ExpressionId value) const;
    // The width of a VHDL slice whose bounds differ by a constant.
    [[nodiscard]] std::optional<std::size_t> hir_vhdl_static_slice_width(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<std::size_t> hir_dynamic_part_width(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_systemverilog_indexed_member_offset(
        semantic::ExpressionId expression, std::size_t source_width);
    [[nodiscard]] std::optional<runtime::simir::DynamicIndex>
    lower_hir_dynamic_index(
        semantic::ExpressionId source,
        semantic::ExpressionId index,
        std::size_t source_width,
        std::uint32_t base_offset = 0U);
    /// The runtime base of an indexed part-select `v[b +: n]`/`v[b -: n]`
    /// as a bit index of `v`; a multidimensional packed `v` selects whole
    /// elements of its first dimension (IEEE 1800-2017 7.4.6, 11.5.1).
    [[nodiscard]] std::optional<runtime::simir::DynamicIndex>
    lower_hir_dynamic_part_index(
        semantic::ExpressionId slice,
        std::size_t source_width,
        std::uint32_t base_offset = 0U);
    [[nodiscard]] std::optional<runtime::simir::DynamicPartIndex>
    lower_hir_vhdl_dynamic_slice(
        semantic::ExpressionId expression,
        std::size_t source_width,
        std::size_t selected_width,
        std::uint32_t base_offset = 0U);
    // The part of a packed array of index range `range` from bound `left`
    // to bound `right`, both in the range's direction, checked to lie in
    // it and to span `selected_width` bits (IEEE 1076-2008 8.5).
    [[nodiscard]] std::optional<runtime::simir::DynamicPartIndex>
    lower_hir_vhdl_dynamic_part(const HirPackedRange& range, RegisterId left,
        RegisterId right, std::size_t source_width, std::size_t selected_width,
        std::uint32_t base_offset = 0U,
        const frontend::SourceSpan* length_check_span = nullptr);
    /// A one-dimensional slice whose length is known only at run time: the
    /// bit offset of its right element and its element count, zero for a
    /// null slice (IEEE 1076-2008 8.5).
    struct HirVhdlRuntimeSlice {
        RegisterId base { };
        RegisterId length { };
        std::size_t element_width { };
        // The slice's bounds as evaluated (signed integers, or enumeration
        // positions), at least 32 bits wide.
        RegisterId left { };
        RegisterId right { };
    };
    [[nodiscard]] std::optional<HirVhdlRuntimeSlice>
    lower_hir_vhdl_runtime_slice(
        semantic::ExpressionId expression,
        std::size_t source_width);
    // The elements of the one-dimensional array value `source`, by
    // position, into `target`, a slice of run-time bounds of the packed
    // value `destination` (`destination_width` bits), after the lengths
    // are checked (IEEE 1076-2008 10.6.2.1, 8.5).
    [[nodiscard]] bool lower_hir_vhdl_shaped_elements_into_runtime_slice(
        RegisterId destination, std::size_t destination_width,
        const HirVhdlRuntimeSlice& target, ContainerRegisterId source,
        frontend::ValueDomain element_domain,
        const frontend::SourceSpan& span);
    /// `target_slice := value_slice` of two run-time-length slices, one
    /// element at a time after a length check (10.6.2.1). `write` stores
    /// one element given its bit offset within the target object.
    [[nodiscard]] bool lower_hir_vhdl_runtime_slice_copy(
        const HirVhdlRuntimeSlice& target,
        const HirVhdlRuntimeSlice& value,
        RegisterId value_source,
        std::size_t value_source_width,
        const frontend::SourceSpan& span,
        const std::function<void(RegisterId offset, RegisterId element)>&
            write);
    /// Predefined `=` of two one-dimensional run-time-length slices
    /// (9.2.3); the result is one bit. With `match_span`, NUMERIC_STD
    /// STD_MATCH of two STD_ULOGIC_VECTOR slices instead (16.8.5: a null
    /// argument or unequal lengths warn and give FALSE; elements match by
    /// MATCH_TABLE).
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_runtime_slice_equality(
        semantic::ExpressionId left,
        semantic::ExpressionId right,
        const frontend::SourceSpan* match_span = nullptr);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_array_offset(
        const HirVhdlArraySelection& selection);
    // Checks that `index` (an integer register `arithmetic_width` bits
    // wide) lies in the index range of the slice name `slice` and, given
    // the prefix's index range (its LOW and HIGH as registers of that
    // width), that the slice's bounds lie in it (IEEE 1076-2008 8.4, 8.5).
    [[nodiscard]] bool lower_hir_vhdl_slice_index_check(
        semantic::ExpressionId slice, RegisterId index,
        std::size_t arithmetic_width,
        std::optional<std::pair<RegisterId, RegisterId>> prefix_range
        = std::nullopt);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_dynamic_element_offset(
        semantic::ExpressionId source,
        semantic::ExpressionId index,
        std::size_t element_width,
        std::uint32_t member_offset = 0U);
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_target_declaration(semantic::ExpressionId expression) const;
    // The source of the first assignment to `declaration` among `children`
    // and the statements they hold, if one assigns it.
    [[nodiscard]] std::optional<semantic::SourceSpanId> hir_statements_assign(
        semantic::DeclarationId declaration,
        std::span<const semantic::StatementId> children) const;
    // A local the process or callable being lowered holds with automatic
    // lifetime: declared `automatic`, or a local or formal of an automatic
    // task, function or method not declared `static` (IEEE 1800-2023 6.21,
    // 13.3.1, 13.4.2, 8.6).
    [[nodiscard]] bool hir_automatic_local(
        semantic::DeclarationId declaration) const;
    // A member selected through a virtual interface handle (`vif.data`):
    // the handle's declaration and, for every elaborated instance of the
    // interface type, its handle and member signal.
    struct HirVirtualInterfaceMember {
        semantic::DeclarationId receiver;
        // A class object whose property `receiver` holds the handle
        // (`obj.vif.m`).
        std::optional<semantic::DeclarationId> object;
        // A handle variable named hierarchically (`t.vif.m`): its signal.
        std::optional<SignalId> handle_signal;
        // An element of an array of handles (`vifs[i].m`): the selection,
        // whose element binding holds the handle.
        std::optional<semantic::ExpressionId> element;
        // A class property access whose value is the handle
        // (`C#(virtual I)::vif.m`).
        std::optional<semantic::ExpressionId> handle_expression;
        std::vector<std::pair<std::uint64_t, SignalId>> candidates;
        // A parameter of the interface (`vif.P`): each instance's value.
        std::vector<std::pair<std::uint64_t, PackedLogic4>> parameters;
        // A packed structure field of the member (`vif.data.x`): its
        // offset in each candidate signal; `width` is the field's.
        std::optional<std::uint32_t> select_offset;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Logic4 };
    };
    // `vif.m` through the analysis record: each interface instance's member
    // by occurrence (gate BE H3); none for the forms it does not take.
    // `settled` is set when the record names an object that is neither a
    // virtual interface nor a class handle: no virtual interface member.
    [[nodiscard]] std::optional<HirVirtualInterfaceMember>
    hir_virtual_interface_member_keyed(
        const semantic::sv::HierarchicalName& reference,
        bool& settled) const;
    // The property the class of the method being lowered declares or
    // inherits by this identifier (`this.vif`, 8.11, 8.13), by the
    // resolver's class chain; none outside a method.
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_this_class_property(std::string_view identifier) const;
    // The handle a method call through a virtual interface goes through
    // (`vif.t()`, `vif.sub.f()`, `this.vif.t()`, `obj.vif.f()`; 25.9, 8.4):
    // from the receiver's (or task callee's) analysis record, with the
    // nested interface instances after it and, for a task callee, the
    // method's identifier (`trailing` components left out). Gate BE R5.
    struct HirVirtualInterfaceCallee {
        semantic::DeclarationId handle;
        std::optional<semantic::DeclarationId> object;
        std::vector<std::string> steps;
        std::string member;
        // A property's identifier, to name the receiver when its
        // expression has no text (`this.vif.f()`).
        std::string property_name;
    };
    [[nodiscard]] std::optional<HirVirtualInterfaceCallee>
    hir_virtual_interface_callee(
        semantic::ExpressionId expression, std::size_t trailing) const;
    // The handle a dispatch over the instances of a virtual interface tests:
    // the handle `declaration` holds, read through the receiver's class
    // object when it has one (25.9, 8.4).
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_virtual_interface_receiver_handle(
        const InterfaceReceiver& receiver,
        semantic::DeclarationId declaration);
    // The virtual interface type of a declaration, through type aliases
    // (IEEE 1800-2017 25.9, 6.18).
    [[nodiscard]] std::optional<semantic::sv::TypeReference>
    hir_systemverilog_virtual_interface_type(
        const semantic::sv::Declaration& declaration) const;
    struct HirHierarchicalVirtualInterface {
        semantic::DeclarationId declaration;
        SignalId signal { };
        semantic::sv::TypeReference type;
    };
    // A virtual interface variable named by a hierarchical path (`t.vif`).
    [[nodiscard]] std::optional<HirHierarchicalVirtualInterface>
    hir_hierarchical_virtual_interface(std::string_view path) const;
    [[nodiscard]] std::optional<HirVirtualInterfaceMember>
    hir_virtual_interface_member(semantic::ExpressionId expression_id) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_class_virtual_interface_element(semantic::ExpressionId selection);
    // The virtual interface member an event names (`@(vif.m)`,
    // `@(vif.cb)`), by its name's record (gate BE R5); an event without
    // one (a simple name, a flag the lowering made) names none.
    [[nodiscard]] std::optional<HirVirtualInterfaceMember>
    hir_sensitivity_virtual_interface_member(
        const semantic::sv::Sensitivity& sensitivity) const;
    // The handle a member access goes through; a null handle is a fatal
    // run-time error (IEEE 1800-2023 25.9).
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_virtual_interface_member_handle(
        const HirVirtualInterfaceMember& member);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_virtual_interface_member_handle_value(
        const HirVirtualInterfaceMember& member);
    [[nodiscard]] std::optional<HirVirtualInterfaceMember>
    // `written`: the name's analysis record, whose `::`-written part is the
    // handle's path (`p::vif.m`; gate BE R5); none for a simple name.
    hir_virtual_interface_member(
        std::string_view name, semantic::ScopeId scope,
        const semantic::sv::Name* written = nullptr) const;
    // The instances of `virtual_type`'s interface whose `member` (its
    // identifiers: `m`, `sub.m`, `m.field`, a clocking block) the handle
    // `result` names may designate (gate BE R5: no member text).
    [[nodiscard]] std::optional<HirVirtualInterfaceMember>
    hir_virtual_interface_candidates(HirVirtualInterfaceMember result,
        const semantic::sv::TypeReference& virtual_type,
        std::span<const std::string_view> member) const;
    // The same by path text: the verify oracle of the occurrence route (gate
    // BE H4).
    [[nodiscard]] std::optional<HirVirtualInterfaceMember>
    hir_virtual_interface_candidates_by_text(HirVirtualInterfaceMember result,
        const semantic::sv::TypeReference& virtual_type,
        const std::string& member) const;
    // An elaborated instance of an interface: its handle, occurrence and
    // display path (gate BE H4).
    struct HirInterfaceInstance {
        std::uint64_t handle { };
        OccurrenceId occurrence;
        std::string_view path;
    };
    // The instances of interface `definition` a virtual interface of
    // `virtual_type` may designate (IEEE 1800-2023 25.9): those of the
    // specialization its parameters name (every instance when none of those
    // is elaborated), in display path order.
    [[nodiscard]] std::vector<HirInterfaceInstance> hir_interface_instances_of(
        const semantic::sv::Unit& definition,
        const semantic::sv::TypeReference& virtual_type) const;
    // The storage `member` (`m`, `sub.m`, `m.field`, a clocking block `cb`
    // or clockvar `cb.x`, by its identifiers) names inside interface
    // instance `occurrence` of `definition`: its signal, and the packed
    // field's offset and width.
    [[nodiscard]] std::optional<std::tuple<SignalId, std::uint64_t,
        std::uint64_t>>
    hir_interface_member_place(OccurrenceId occurrence,
        const semantic::sv::Unit& definition,
        std::span<const std::string_view> member) const;
    // The interface instance (handle and occurrence) `member` names inside
    // interface instance `occurrence`: a nested instance or an interface
    // port's actual (25.3, 25.5).
    [[nodiscard]] std::optional<std::pair<std::uint64_t, OccurrenceId>>
    hir_interface_member_instance(OccurrenceId occurrence,
        const semantic::sv::Unit& definition,
        std::span<const std::string_view> member) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_virtual_interface_read(
        const HirVirtualInterfaceMember& member);
    [[nodiscard]] std::optional<RegisterId> lower_hir_virtual_interface_handle(
        semantic::DeclarationId receiver);
    // Whether `name` is a STRING part of a variable held as packed
    // characters: a record element, or an element of an array of STRINGs
    // (8.3, 8.4); and the write of `text` to it, the lengths checked.
    [[nodiscard]] bool hir_vhdl_packed_string_part(semantic::ExpressionId name) const;
    [[nodiscard]] bool write_hir_vhdl_packed_string_part(
        semantic::ExpressionId name, StringRegisterId text);
    // The characters of a STRING value held as text (an attribute's image,
    // `l.all`, a concatenation with one, a function result of run-time
    // length) as an element of `width` bits of the subtype `element`, the
    // lengths checked (IEEE 1076-2008 9.3.3.1, 10.6.2.1); nothing for any
    // other value.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_text_element(
        semantic::ExpressionId value, std::size_t width,
        const semantic::vhdl::SubtypeIndication& element);
    [[nodiscard]] std::optional<RegisterId> lower_hir_string_to_packed(
        semantic::ExpressionId operand, std::size_t width,
        const semantic::vhdl::SubtypeIndication* contextual_subtype = nullptr);
    // The last `bytes` characters of `text` (of length `length`) as a value
    // of `bytes * 8` bits, the last character in the least significant byte.
    [[nodiscard]] RegisterId lower_hir_text_to_packed(
        StringRegisterId text, RegisterId length, std::size_t bytes);
    // `s(r) := (others => c)` and `s(r) := (x'RANGE => c)`: the element and
    // the STRING whose length gives the count (9.3.3.3); none for another
    // assignment.
    struct HirVhdlStringFill {
        semantic::ExpressionId element;
        semantic::ExpressionId length_of;
    };
    [[nodiscard]] std::optional<HirVhdlStringFill> hir_vhdl_string_slice_fill(
        semantic::ExpressionId target, semantic::ExpressionId value) const;
    // Its value; `text` is `length_of` when the caller evaluated it.
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_vhdl_string_fill(
        const HirVhdlStringFill& fill,
        std::optional<StringRegisterId> text = std::nullopt);
    // Its character, as a 32-bit code, and `length` copies of one.
    [[nodiscard]] std::optional<runtime::simir::RegisterId>
    lower_hir_vhdl_fill_character(semantic::ExpressionId element);
    [[nodiscard]] runtime::simir::StringRegisterId emit_hir_vhdl_string_fill(
        runtime::simir::RegisterId length, runtime::simir::RegisterId character);
    // Whether evaluating the expression calls a user-defined function.
    [[nodiscard]] bool hir_vhdl_calls_user_function(
        semantic::ExpressionId expression) const;
    // `p(r) := v` for a predefined STRING slice (written, or `p(x'RANGE)`,
    // 8.5) whose length is known only at run time, of a packed part `p` of
    // an object (`v(i).s`, 8.3) that is not held as text: p's characters
    // with the slice's positions replaced by v's (10.6.2.1), written back to
    // p. Nullopt when the assignment is not of that form; false when it is
    // but cannot be lowered.
    [[nodiscard]] std::optional<bool> lower_hir_vhdl_packed_string_slice_assignment(
        semantic::ExpressionId target, semantic::ExpressionId value,
        const frontend::SourceSpan& span);
    // The same for a one-dimensional array of any other element type
    // (`m(i)(w - 1 downto 0) := t(i)(w - 1 downto 0)`, a dynamic slice,
    // hir_vhdl_shaped_dynamic_slice): p as a shaped value of its own index
    // range, the slice assigned in it, p written back.
    [[nodiscard]] std::optional<bool> lower_hir_vhdl_packed_dynamic_slice_assignment(
        semantic::ExpressionId target, semantic::ExpressionId value,
        const frontend::SourceSpan& span);
    // A VHDL function call whose result has a static shape assigned to a
    // target of another length fails (IEEE 1076-2008 10.6.2.1, 14.7.3.4):
    // emits the run-time failure and returns true.
    bool emit_hir_vhdl_call_length_check(semantic::ExpressionId value,
        std::size_t target_width, const frontend::SourceSpan& span);
    // The same check for each array-valued element of an initializer that
    // is not otherwise lowered (an unread constant): only the checks are
    // emitted, no value.
    void emit_hir_vhdl_initializer_length_checks(semantic::ExpressionId value,
        const semantic::vhdl::SubtypeIndication& subtype,
        const frontend::SourceSpan& span, std::size_t depth = 0U);
    void emit_hir_vhdl_string_length_check(
        StringRegisterId target, StringRegisterId value,
        const frontend::SourceSpan& span);
    // The check that `value`, a STRING whose length only run time gives
    // (`expression` has no static width), has the length of `subtype` when
    // that is a constrained STRING subtype with static bounds (IEEE
    // 1076-2008 9.3.5, 4.2.2.1, 14.6): `what` names the value in the
    // failure. False when the bounds' length is not representable.
    // The length of a STRING value when it is known before run time: a
    // slice with static bounds, a concatenation of such, a static value, an
    // object of a subtype with static bounds.
    [[nodiscard]] std::optional<std::uint64_t> hir_vhdl_static_string_length(
        semantic::ExpressionId expression, std::size_t depth = 0U) const;
    [[nodiscard]] bool emit_hir_vhdl_string_subtype_length_check(
        StringRegisterId value, semantic::ExpressionId expression,
        const semantic::vhdl::SubtypeIndication& subtype,
        const frontend::SourceSpan& span, std::string_view what);
    // The process class method (IEEE 1800-2023 9.7) a method call on a
    // process handle selects, looked up in the class's scope; none for any
    // other call.
    [[nodiscard]] std::optional<support::ProcessMethod> hir_process_method_call(
        const semantic::sv::Expression& call) const;
    [[nodiscard]] bool hir_process_handle_expression(
        semantic::ExpressionId expression) const;
    // Whether `name` resolves to a variable of the built-in process class.
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_process_handle_receiver(
        const std::optional<semantic::sv::HierarchicalName>& reference,
        std::string_view receiver_text) const;
    // A queue's pop_front() or pop_back() call.
    [[nodiscard]] bool hir_queue_pop(
        const semantic::sv::Expression& call) const;
    // Whether the expression is `p.status()` of a process handle.
    [[nodiscard]] bool hir_process_status_query(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<std::int64_t> hir_vhdl_subtype_name_bound(
        semantic::ExpressionId expression, std::size_t depth) const;
    // The ascending (low, high) bounds of a discrete subtype name used as a
    // choice; low exceeds high for a null range.
    [[nodiscard]] std::optional<std::pair<std::int64_t, std::int64_t>>
    hir_vhdl_discrete_subtype_choice(semantic::ExpressionId expression) const;
    // The pattern item or default a member of a structure parameter
    // selects (`S.a`, `S.sub.c`; IEEE 1800-2023 7.2, 6.20), by the
    // parameter and member symbols analysis recorded (Expression::
    // item_member; gate BE H6). The old text walk only verifies it.
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_systemverilog_parameter_member(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_systemverilog_parameter_member_by_text(
        semantic::ExpressionId expression) const;
    // The position among the members of `type` of the member `symbol`
    // names (IEEE 1800-2023 7.2, 7.3), from a table built once per type
    // (gate BE H6: no scan, no text); none when it has no such member.
    [[nodiscard]] std::optional<std::size_t> hir_systemverilog_member_position(
        const semantic::sv::TypeDefinition& type, support::SymbolId symbol) const;
    mutable std::unordered_map<std::uint32_t,
        std::unordered_map<std::uint32_t, std::size_t>>
        hir_systemverilog_member_positions_;
    // One instance a virtual interface dispatch tests: the designated
    // instance's handle, and the instance the call runs on (its path and
    // occurrence; inside the designated one for `vif.sub.f()`).
    struct HirInterfaceDispatchInstance {
        std::uint64_t handle { };
        std::string path;
        std::optional<OccurrenceId> occurrence;
    };
    [[nodiscard]] std::optional<std::pair<semantic::DeclarationId,
        std::vector<HirInterfaceDispatchInstance>>>
    hir_virtual_interface_instances(const InterfaceReceiver& receiver,
        semantic::ScopeId scope = { }) const;
    // Tests a virtual interface `handle` against each instance of its
    // interface type (IEEE 1800-2017 25.9) and emits the matching
    // instance's call through `emit(path)`.
    // `emit` lowers the call on one instance: its receiver, which carries
    // the occurrence the instance's handle names (gate BE H3).
    [[nodiscard]] bool lower_hir_virtual_interface_dispatch(RegisterId handle,
        const std::vector<HirInterfaceDispatchInstance>& instances,
        const std::function<bool(InterfaceReceiver)>& emit);
    // The specialization whose property initializers an implicit constructor
    // is lowering, and the callable that was active when they began.
    struct HirInitializerContext {
        std::optional<std::size_t> active_callable;
        std::uint32_t specialization { };
    };
    std::optional<HirInitializerContext> hir_initializer_context_;
    // The instance an interface function call runs on, while a call through
    // a virtual interface handle is lowered once per instance.
    InterfaceReceiver hir_interface_receiver_override_;
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_parameter_type_expression(semantic::DeclarationId declaration) const;
    [[nodiscard]] std::optional<HirSystemVerilogConstant>
    hir_parameter_actual_constant(semantic::DeclarationId declaration) const;
    // An unpacked array concatenation built as a queue or dynamic array
    // value (IEEE 1800-2017 10.10).
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_container_concatenation(const ContainerType& type,
        std::span<const semantic::ExpressionId> operands);
    [[nodiscard]] bool lower_hir_virtual_interface_select_write(
        semantic::ExpressionId target, semantic::ExpressionId value,
        bool nonblocking, SignalUpdateDomain update_domain,
        const std::function<bool(std::optional<runtime::simir::RegisterId>&)>& after_value);
    // An element of a one-dimensional unpacked array member reached through
    // a virtual interface handle (`v.x[i]`, IEEE 1800-2017 7.4, 25.9): its
    // bit offset in the member, or a register holding that offset for a
    // run-time index (unknown or out of range when the index is), and its
    // width. Neither for a constant index outside the declared range.
    struct HirVirtualInterfaceElement {
        std::optional<std::uint32_t> offset;
        std::optional<RegisterId> dynamic_offset;
        std::size_t width { };
    };
    [[nodiscard]] std::optional<HirVirtualInterfaceElement>
    lower_hir_virtual_interface_element(
        const HirVirtualInterfaceMember& member, semantic::ExpressionId index);
    // Marks a clockvar's synchronous drive request pending (IEEE
    // 1800-2017 14.16); a signal without a pending flag is not a clockvar.
    void emit_clocking_drive_pending(SignalId request);
    // Writes `value` to the member in the instance the handle names.
    [[nodiscard]] bool lower_hir_virtual_interface_write(
        const HirVirtualInterfaceMember& member, RegisterId value,
        bool nonblocking, runtime::simir::SignalUpdateDomain update_domain);
    [[nodiscard]] std::optional<SignalId> hir_direct_signal(
        semantic::ExpressionId expression) const;
    // The name forms of hir_direct_signal and the path-text verification
    // of its selections (gate BE H6).
    [[nodiscard]] std::optional<SignalId> hir_direct_signal_by_text(
        semantic::ExpressionId expression) const;
    // The whole object a selection through an instance or generate array
    // element names (`bus[2].data`, `loop[0].r`): `decided` when the
    // element's analysis record places it, `reached` when its occurrence
    // holds the named object, `signal` when that is a whole signal.
    // `occurrence` and `declaration` place the named object (whatever its
    // storage); `whole` when no member select follows it.
    struct HirSelectionObject {
        bool decided { };
        bool reached { };
        std::optional<SignalId> signal;
        std::optional<OccurrenceId> occurrence;
        std::optional<semantic::DeclarationId> declaration;
        bool whole { };
    };
    [[nodiscard]] HirSelectionObject hir_selection_object_signal(
        const semantic::sv::Expression& element,
        std::optional<std::string_view> member) const;
    // The signal of SystemVerilog declaration `declaration` in this
    // occurrence or an enclosing generate block of the same instance, by
    // its key (gate BE H6); the binding of its name `name` verifies it.
    [[nodiscard]] std::optional<SignalId> hir_sv_declaration_signal(
        semantic::DeclarationId declaration, const std::string& name,
        std::source_location where = std::source_location::current()) const;
    [[nodiscard]] std::optional<SignalId>
    hir_systemverilog_event_signal(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // Its name-map route: event array elements, and the verification of
    // the declaration and record answers (gate BE H6).
    [[nodiscard]] std::optional<SignalId>
    hir_systemverilog_event_signal_by_text(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    struct HirSystemVerilogEventArraySelection {
        semantic::ExpressionId index_expression;
        std::vector<std::pair<std::int32_t, SignalId>> elements;
    };
    [[nodiscard]] std::optional<HirSystemVerilogEventArraySelection>
    hir_systemverilog_event_array_selection(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // Selects one element of an event array, `@(e[i])`, `-> e[i]` or
    // `e[i].triggered`: a constant index applies `emit` to the element, a
    // run-time index lowers `element` (its operation, destination and delay
    // set by the caller), which selects the element when it runs.
    [[nodiscard]] bool lower_hir_systemverilog_event_array_dispatch(
        const HirSystemVerilogEventArraySelection& event_array,
        const frontend::SourceSpan& span,
        const std::function<bool(SignalId)>& emit,
        EventArrayElement element);
    [[nodiscard]] std::optional<std::uint64_t>
    hir_systemverilog_interface_handle(
        semantic::ExpressionId expression) const;
    // The interface instance an element select (`pair[1]`, `grid[1][2]`)
    // names, by its analysis record (gate BE H3): an inner nullopt when it
    // names an occurrence that is no interface instance; nullopt when the
    // record decides nothing.
    [[nodiscard]] std::optional<std::optional<OccurrenceId>>
    hir_interface_element_occurrence(
        const semantic::sv::Expression& element) const;
    // The same by the expression's path text (gate BE H3: what the
    // occurrence route above does not take, and its verify oracle).
    [[nodiscard]] std::optional<std::uint64_t>
    hir_systemverilog_interface_handle_text(
        semantic::ExpressionId expression) const;
    // The elements of an interface instance array, or of a slice of one,
    // an expression names (`bus_array`, `bus_array[1:2]`): each element's
    // handle, instance path and indices, from the array's left bound;
    // nothing when it names no such array.
    struct HirInterfaceArrayElement {
        std::uint64_t handle { };
        std::string path;
        std::vector<std::int64_t> indices;
    };
    [[nodiscard]] std::optional<std::vector<HirInterfaceArrayElement>>
    hir_systemverilog_interface_array_handles(
        semantic::ExpressionId expression) const;
    // Whether the interface instance at `instance_path` is of the
    // specialization a virtual interface type designates: a virtual
    // interface of a parameterized interface holds only instances with
    // those parameter values (IEEE 1800-2023 25.9).
    [[nodiscard]] bool hir_virtual_interface_instance_matches(
        const semantic::sv::TypeReference& virtual_type,
        std::string_view instance_path) const;
    [[nodiscard]] bool hir_virtual_interface_specialization_matches(
        const semantic::sv::TypeReference& virtual_type,
        const SpecializationInfo* specialization) const;
    [[nodiscard]] std::optional<std::vector<semantic::sv::Sensitivity>>
    hir_default_clocking_event() const;
    [[nodiscard]] std::optional<std::size_t> hir_loop_iteration_count(
        semantic::StatementId statement) const;
    [[nodiscard]] std::optional<std::size_t> hir_expression_width(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        const semantic::vhdl::SubtypeIndication* vhdl_array_context = nullptr) const;
    [[nodiscard]] std::optional<std::size_t> compute_hir_expression_width(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        const semantic::vhdl::SubtypeIndication* vhdl_array_context) const;
    // The target expression of a name that denotes an object alias of an
    // element or slice (`alias a : t is s(1 to 4)`).
    [[nodiscard]] std::optional<semantic::ExpressionId> hir_vhdl_alias_target_expression(
        semantic::ExpressionId expression) const;
    // Whether an indexed name's prefix is a STRING lowered as a runtime
    // string (a variable, a constant, or an alias of a slice).
    // `s'length`, `s'left`, `s'right`, `s'low` or `s'high` of a STRING
    // held as a runtime string: a signed 32-bit integer.
    [[nodiscard]] bool hir_vhdl_runtime_string_bound(
        semantic::ExpressionId expression) const;
    // A predefined LEFT, RIGHT, LOW, HIGH, LENGTH or ASCENDING attribute
    // (IEEE 1076-2008 16.2.3) of a slice name (8.5) with an integer bound
    // known only at run time: the slice; its value is computed from the
    // slice's bounds and written direction when evaluated. The width and
    // domain of such an attribute: `width` 1 and BOOLEAN for ASCENDING.
    struct HirVhdlDynamicSliceAttribute {
        semantic::ExpressionId slice;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Integer };
        // A slice of an object (or a row of one) whose own bounds only run
        // time gives: the slice is evaluated as a shaped value.
        bool shaped { };
    };
    [[nodiscard]] std::optional<HirVhdlDynamicSliceAttribute>
    hir_vhdl_dynamic_slice_attribute(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_dynamic_slice_attribute(
        semantic::ExpressionId expression, std::size_t expected_width);
    // The left bound and direction of a STRING held as a runtime string
    // (hir_vhdl_runtime_string_prefix): the one model every reader of its
    // index range uses ('LEFT, 'RIGHT, 'LOW, 'HIGH, 'ASCENDING, 'RANGE
    // iteration, an element's offset).
    struct HirVhdlRuntimeStringBounds {
        // The static left bound; none when only run time gives it
        // (`left_expression`, `string(s'range)` of a runtime string `s`).
        std::optional<std::int64_t> left;
        std::optional<semantic::ExpressionId> left_expression;
        bool descending { };
        // The prefix's subtype has an index constraint (else 1, ascending).
        bool constrained { };
        // An unconstrained STRING formal whose actual's index range the
        // call gives only at run time (IEEE 1076-2008 4.2.2.2): the left
        // bound (signed 32-bit) and direction (1 bit, 1 when descending)
        // the call stores in the frame (HirVhdlStringFormalBounds).
        std::optional<RegisterId> left_register;
        std::optional<RegisterId> descending_register;
        // The LINE whose designated object these bounds are (a LINE name or
        // its `.all`): reading them dereferences it, so a null or
        // deallocated LINE is a run-time error (IEEE 1076-2008 5.4.1, 8.3).
        std::optional<semantic::ExpressionId> line_prefix;
        // `string(X'range)` (or 'REVERSE_RANGE) of an X whose direction only
        // run time gives, with no captured direction (an alias's subtype,
        // 6.6.2): the range, whose direction is read from X when the bounds
        // are lowered (lower_hir_vhdl_string_index_base, 16.2.3).
        std::optional<semantic::vhdl::RangeConstraint> runtime_direction;
    };
    // The frame registers that hold such a formal's left bound and
    // direction for the running activation (HirCallableFrame). For a LINE
    // object (hir_vhdl_line_bounds_), `handle` holds its access value: 0 for
    // null, else the key of its designated object in the process's LINE heap
    // (hir_vhdl_line_heap).
    struct HirVhdlStringFormalBounds {
        RegisterId left { };
        RegisterId descending { };
        std::optional<RegisterId> handle;
    };
    // The run-time left bound and direction of a runtime string's index
    // range, ready for arithmetic: `left` a signed 32-bit register;
    // `descending_register` (1 bit, 1 = descending) when only run time
    // gives the direction, else `descending`.
    struct HirVhdlStringIndexBase {
        RegisterId left { };
        std::optional<RegisterId> descending_register;
        bool descending { };
    };
    // Lowers `bounds` (hir_vhdl_runtime_string_bounds) to registers; none
    // when its left bound is an expression that may change during the
    // activation (hir_vhdl_activation_invariant).
    [[nodiscard]] std::optional<HirVhdlStringIndexBase>
    lower_hir_vhdl_string_index_base(const HirVhdlRuntimeStringBounds& bounds);
    // The zero-based position, counted from the left end, of `index` (a
    // signed 32-bit register) in a range with this left bound and
    // direction; and the index at such a position.
    /// The position from the left of the array that an element of a view
    /// of the whole array reads (support::ExpressionMarker::vhdl_view_index_to,
    /// _downto on its index): i - view'LEFT or view'LEFT - i; none for any other
    /// index.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_view_position(
        semantic::ExpressionId index);
    [[nodiscard]] RegisterId lower_hir_vhdl_string_position(
        const HirVhdlStringIndexBase& base, RegisterId index);
    [[nodiscard]] RegisterId lower_hir_vhdl_string_index_at(
        const HirVhdlStringIndexBase& base, RegisterId position);
    // A slice of a STRING (IEEE 1076-2008 8.5) lowered once: its characters
    // and the slice's own index range, the left bound (a signed 32-bit
    // register) and the direction written. A slice that is not null has
    // bounds in the prefix's index range, checked at run time.
    struct HirVhdlStringSlice {
        StringRegisterId text { };
        RegisterId left { };
        bool descending { };
        // The direction known only at run time (1 when descending): that of
        // a range-attribute selector's prefix whose index range its actual
        // gives (`s(f'RANGE)`, 4.2.2.2, 8.5).
        std::optional<RegisterId> descending_register;
    };
    [[nodiscard]] std::optional<HirVhdlStringSlice> lower_hir_vhdl_string_slice(
        semantic::ExpressionId slice);
    // A VHDL slice's bounds as signed 32-bit registers and its direction: a
    // written slice's, or those of the range a range-attribute selector
    // denotes (`s(r'RANGE)`, 8.5), static or of a run-time STRING prefix.
    struct HirVhdlSliceBounds {
        RegisterId left { };
        RegisterId right { };
        bool descending { };
        // The direction known only at run time (1 when descending).
        std::optional<RegisterId> descending_register;
    };
    [[nodiscard]] std::optional<HirVhdlSliceBounds> lower_hir_vhdl_slice_bounds(
        semantic::ExpressionId slice);
    // The left bound and direction of the index range of a STRING actual
    // (IEEE 1076-2008 4.2.2.2): a slice's own, a runtime string's
    // (hir_vhdl_runtime_string_bounds), a static range, else 1 ascending
    // (a concatenation, 9.2.5; 'IMAGE and the other values whose range the
    // standard leaves to the implementation, held from 1).
    [[nodiscard]] std::optional<HirVhdlStringIndexBase>
    lower_hir_vhdl_string_actual_base(semantic::ExpressionId actual);
    // A shaped object's left bound and direction, queried from its
    // container's shape at run time.
    [[nodiscard]] std::optional<HirVhdlStringIndexBase> lower_hir_vhdl_shaped_string_base(
        const HirVhdlShapedLocal& local, const frontend::SourceSpan& span);
    // Whether `expression` has one value for the whole activation: built
    // from literals, constants, generics and constant formals, their
    // predefined attributes and predefined operators (IEEE 1076-2008
    // 6.5.2, 9.4): such an index bound may be evaluated where it is read.
    [[nodiscard]] bool hir_vhdl_activation_invariant(
        semantic::ExpressionId expression) const;
    // The run-time bounds registers of an unconstrained STRING formal of
    // the active frame (or of an enclosing one, 12.1), or nullptr.
    [[nodiscard]] const HirVhdlStringFormalBounds* hir_vhdl_string_formal_bounds(
        semantic::DeclarationId formal) const;
    // Gives each unconstrained STRING formal of mode in held in a dynamic
    // string register, whose index range the frame does not prove
    // statically, its bounds registers (one per activation, 4.2.2.2).
    struct HirCallableFrame;
    void allocate_hir_vhdl_string_formal_bounds(HirCallableFrame& frame);
    // A call's actual bounds for those registers: evaluated before the
    // frame is pushed, stored after (store_hir_vhdl_string_formal_bounds).
    struct HirVhdlStringFormalBoundsCopy {
        HirVhdlStringFormalBounds target;
        RegisterId left { };
        RegisterId descending { };
        std::optional<RegisterId> handle;
    };
    [[nodiscard]] std::optional<std::vector<HirVhdlStringFormalBoundsCopy>>
    lower_hir_vhdl_string_formal_bounds(std::size_t frame_index,
        std::span<const semantic::ExpressionId> actuals);
    void store_hir_vhdl_string_formal_bounds(
        std::span<const HirVhdlStringFormalBoundsCopy> copies);
    // A STD.TEXTIO.LINE is held as the STRING it designates (16.4); the
    // designated object keeps its own index range (IEEE 1076-2008 9.3.7,
    // 5.3.2.2: an allocator's object has the bounds of its qualified
    // expression or subtype indication), which these registers hold: the
    // left bound (signed 32-bit) and the direction (1 bit, 1 when
    // descending), by the string register of the LINE object (a process or
    // subprogram variable, a formal) or of a call's LINE result.
    std::unordered_map<StringRegisterId, HirVhdlStringFormalBounds>
        hir_vhdl_line_bounds_;
    // The bounds a LINE value expression of the statement being lowered
    // gave its designated object (an allocator, a call of a function
    // returning LINE), by expression; read by the store of that value.
    std::unordered_map<std::uint32_t, HirVhdlStringFormalBounds>
        hir_vhdl_line_value_bounds_;
    // The bounds a call of a function returning an unconstrained STRING gave
    // its result, by the call's expression (KF-1217-3), for the process
    // being lowered: read by an actual's bounds and by a constant it
    // initializes.
    std::unordered_map<std::uint32_t, HirVhdlStringFormalBounds>
        hir_vhdl_string_value_bounds_;
    // The bounds a constant of the unconstrained STRING got from the
    // function call initializing it, by declaration, with the activation
    // whose declarative part initialized it (active_hir_callable_; none: the
    // process's): read only in that activation, where its initialization
    // precedes every read (audit r22 R22-1: an architecture constant's
    // call is lowered where its value is used, not before its bounds).
    struct HirVhdlStringConstantBounds {
        std::optional<std::size_t> activation;
        HirVhdlStringFormalBounds bounds;
    };
    std::unordered_map<std::uint32_t, HirVhdlStringConstantBounds>
        hir_vhdl_string_constant_bounds_;
    void note_hir_vhdl_string_constant_bounds(semantic::DeclarationId declaration,
        std::uint64_t slices_before);
    // Each run-time string slice's bounds as lower_hir_vhdl_string_slice
    // evaluated them, with the record's serial: a
    // constant takes only those its own initialization made (a slice
    // expression lowered again elsewhere, at another call site, keeps
    // another activation's registers).
    std::uint64_t hir_vhdl_string_slice_serial_ { };
    // Declarations whose initial value is being lowered: slices record
    // their bounds only then.
    std::uint32_t hir_vhdl_declarations_initializing_ { };
    // Records a slice's bounds as just evaluated (copies: `left` a signed
    // 32-bit register, the direction `descending_register` when only run
    // time gives it) for a constant the slice initializes.
    void record_hir_vhdl_string_slice_bounds(semantic::ExpressionId slice,
        RegisterId left, bool descending,
        std::optional<RegisterId> descending_register);
    struct HirVhdlStringSliceBounds {
        HirVhdlStringFormalBounds bounds;
        std::uint64_t serial { };
    };
    std::unordered_map<std::uint32_t, HirVhdlStringSliceBounds> hir_vhdl_string_slice_bounds_;
    // Whether a function returning the unconstrained STRING may return a
    // value whose index range is not 1 to its length, ascending: then its
    // frame carries the result's bounds (KF-1217-3); a function whose every
    // return is a literal, concatenation, positional aggregate, image or name
    // attribute, or an object of a STRING subtype written 1 to N, does not
    // (census 12-17: every STRING function carried them).
    [[nodiscard]] bool hir_vhdl_string_result_needs_bounds(
        const semantic::vhdl::Declaration& callable) const;
    // The bounds registers of the LINE object `prefix` (a name, or its
    // `.all`) denotes, or null.
    [[nodiscard]] const HirVhdlStringFormalBounds* hir_vhdl_line_bounds(
        semantic::ExpressionId prefix) const;
    // Allocates the bounds and handle registers of a LINE held in `line`
    // (a view of its designated object), owned by the activation of frame
    // `owner`, or by the process.
    HirVhdlStringFormalBounds allocate_hir_vhdl_line_bounds(
        StringRegisterId line, std::optional<std::size_t> owner);
    // Writes `target` (the LINE whose designated object `text` holds) from
    // the LINE value `value`: its access value and bounds, an allocator's or
    // call's (hir_vhdl_line_value_bounds_) or a LINE object's; null (no
    // value, `null`) is handle 0, 1, ascending.
    void store_hir_vhdl_line_bounds(const HirVhdlStringFormalBounds& target,
        std::optional<semantic::ExpressionId> value, StringRegisterId text);
    // A STD.TEXTIO.LINE has true access semantics (IEEE 1076-2008 5.4.1,
    // 16.4; owner 12-03): LINE objects copy access values, and every LINE
    // designating one object sees its changes. The designated objects live
    // in the process's LINE heap, keyed by handle (never reused, 0 = null):
    // texts, left bounds (signed 32-bit) and directions (1 = descending).
    // A LINE object's string register is a view of heap[handle] that is
    // reloaded whenever another path may have changed that object.
    struct HirVhdlLineHeap {
        ContainerRegisterId texts { };
        ContainerRegisterId lefts { };
        ContainerRegisterId descendings { };
        ContainerRegisterId issued { };
    };
    std::optional<HirVhdlLineHeap> hir_vhdl_line_heap_;
    [[nodiscard]] const HirVhdlLineHeap& hir_vhdl_line_heap();
    [[nodiscard]] bool hir_vhdl_line_heap_container(
        ContainerRegisterId container) const;
    // The owner of each LINE view (allocate_hir_vhdl_line_bounds).
    std::unordered_map<StringRegisterId, std::optional<std::size_t>>
        hir_vhdl_line_view_owners_;
    // A new designated object holding `text` with the given bounds
    // (an allocator, 9.3.7; a TEXTIO procedure's new line, 16.4): its
    // handle.
    [[nodiscard]] RegisterId issue_hir_vhdl_line_object(StringRegisterId text,
        RegisterId left, RegisterId descending);
    // The designated object of `handle` ceases to exist (5.4.3); nothing
    // for null.
    void erase_hir_vhdl_line_object(RegisterId handle);
    // The view `line` was changed in place (an element, slice or `.all`
    // assignment): its designated object takes the change, and every other
    // view of the same object sees it.
    void publish_hir_vhdl_line_view(StringRegisterId line);
    // Reloads every LINE view the running code can name (the process's, its
    // frame's and its lexically enclosing frames') from the heap, except
    // `except`; a view of null or of a deallocated object keeps its value.
    void reload_hir_vhdl_line_views(std::optional<StringRegisterId> except);
    // After a call of `callee` returned: reloads the views when the callee
    // could reach a designated object they name (a LINE formal, or a
    // callable declared inside the running process or frame).
    void reload_hir_vhdl_line_views_after_call(const HirCallableFrame& callee);
    // The LINE actuals of the TEXTIO procedure call being lowered: each is
    // given a new designated object after the call (16.4).
    std::vector<semantic::ExpressionId> hir_vhdl_line_native_actuals_;
    // The access value of a LINE operand of `=`/`/=` (a LINE name, null, an
    // allocator or a call returning LINE), or nullopt.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_line_handle(
        semantic::ExpressionId expression);
    // Run-time check that the LINE `prefix` designates an object (5.4.1).
    void emit_hir_vhdl_line_null_check(semantic::ExpressionId prefix);
    // Gives the LINE formals and a LINE result of a frame their bounds
    // registers (one per activation).
    void allocate_hir_vhdl_line_frame_bounds(
        HirCallableFrame& frame, std::size_t frame_index);
    // After a statement: a variable assignment to a LINE takes its value's
    // access value and bounds; one into its designated object (`l(i)`,
    // `l.all`, a slice) is published to the heap; a TEXTIO procedure's LINE
    // actuals designate new objects (16.4).
    void finish_hir_vhdl_line_bounds(semantic::StatementId statement);
    [[nodiscard]] HirVhdlRuntimeStringBounds hir_vhdl_runtime_string_bounds(
        semantic::ExpressionId prefix) const;
    // A type conversion to STD.STANDARD's STRING, or a subtype of it, of a
    // one-dimensional array of CHARACTER that is not held as a STRING (IEEE
    // 1076-2008 9.3.6, F-K-V180): the operand's characters, in order, are
    // the result's elements. `width` is the operand's static packed width;
    // without one the operand is a shaped value. `length` is the element
    // count a constrained STRING subtype gives the result (the operand's
    // is checked against it when the conversion is evaluated).
    struct HirVhdlStringCharacterConversion {
        semantic::ExpressionId operand;
        std::optional<std::size_t> width;
        std::optional<std::uint64_t> length;
    };
    [[nodiscard]] std::optional<HirVhdlStringCharacterConversion>
    hir_vhdl_string_character_conversion(
        semantic::ExpressionId expression) const;
    // Whether a shaped profile is a one-dimensional array of CHARACTER:
    // STRING, or a declared array whose element's mark denotes STANDARD's
    // CHARACTER as analysis stored it (12.3, 16.3).
    [[nodiscard]] bool hir_vhdl_shaped_character_array(
        const HirVhdlShapedProfile& profile) const;
    // Whether `source` (the node of `expression`) is a type conversion to
    // STD.STANDARD's unconstrained STRING (IEEE 1076-2008 9.3.6), which
    // denotes its STRING operand's value.
    [[nodiscard]] bool hir_vhdl_string_identity_conversion(
        const semantic::vhdl::Expression& source,
        semantic::ExpressionId expression) const;
    // Whether `prefix` is a STRING held as a runtime string whose index
    // range its declaration does not give statically (its attributes read
    // hir_vhdl_runtime_string_bounds and its length).
    [[nodiscard]] bool hir_vhdl_runtime_string_range(
        semantic::ExpressionId prefix) const;
    // `s'ascending` of such a STRING whose range no call proved: a BOOLEAN
    // read from hir_vhdl_runtime_string_bounds.
    [[nodiscard]] bool hir_vhdl_runtime_string_ascending(
        semantic::ExpressionId expression) const;
    [[nodiscard]] HirVhdlRuntimeStringBounds hir_vhdl_runtime_string_bounds(
        const std::optional<semantic::vhdl::SubtypeIndication>& subtype) const;
    // Whether a VHDL STRING subtype resolves through aliases/subtypes to the
    // predefined STD.STANDARD.STRING declaration (or an unshadowed builtin).
    // The 1 to N range a predefined STRING gives a string literal.
    [[nodiscard]] std::optional<HirPackedRange> hir_vhdl_string_literal_range(
        std::string_view value);
    // The range of an array index subtype named by `name`: its declared
    // constraint, its type's range, or a predefined INTEGER subtype.
    [[nodiscard]] std::optional<HirPackedRange> hir_vhdl_index_subtype_range(
        const semantic::vhdl::Name& name) const;
    // The index subtype S of a one-dimensional array subtype's base type
    // (IEEE 1076-2008 5.3.2.2): a declared array type's, or a STD.STANDARD
    // vector's by its row (POSITIVE for STRING, NATURAL for the others).
    [[nodiscard]] std::optional<HirPackedRange> hir_vhdl_array_index_subtype(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The range a string literal actual gives an unconstrained one-dimensional
    // array formal: from the index subtype's left bound in its direction.
    [[nodiscard]] std::optional<HirPackedRange>
    hir_vhdl_literal_actual_range(semantic::ExpressionId actual,
        const semantic::vhdl::SubtypeIndication& formal) const;
    // The TO_UNSIGNED/TO_SIGNED truncation warning of NUMERIC_STD
    // arithmetic between a vector and an integer.
    void warn_hir_vhdl_numeric_integer_truncation(
        semantic::ExpressionId expression_id, RegisterId lhs, RegisterId rhs);
    // The "Quotient Truncated" / "Modulus Truncated" warnings of NUMERIC_STD
    // "/" and "mod" between a vector and an integer.
    void warn_hir_vhdl_numeric_result_truncation(
        semantic::ExpressionId expression_id, RegisterId result,
        RegisterId integer_value, std::size_t size, bool signed_vector);
    // The upper-case package name of a NUMERIC_STD/NUMERIC_BIT vector's type.
    [[nodiscard]] std::string hir_vhdl_numeric_package_name(
        semantic::ExpressionId vector) const;
    // The operands of a NUMERIC_STD or NUMERIC_BIT arithmetic operator
    // ("+", "-", "*", "/", "rem", "mod") of a vector and a NATURAL or
    // INTEGER (IEEE 1076-2008 16.8.5.3): which side is the vector, whether
    // it is SIGNED, and its length.
    struct HirVhdlNumericIntegerOperands {
        std::size_t vector_side { };
        bool signed_vector { };
        std::size_t size { };
    };
    [[nodiscard]] std::optional<HirVhdlNumericIntegerOperands>
    hir_vhdl_numeric_integer_operands(
        semantic::ExpressionId expression_id) const;
    // The range of a subtype with exactly one array index constraint.
    [[nodiscard]] std::optional<HirPackedRange> hir_vhdl_single_index_range(
        const semantic::vhdl::SubtypeIndication& subtype,
        semantic::ScopeId use_scope);
    // A constant with an unconstrained predefined STRING subtype takes the
    // exact bounds of a direct string-literal initializer; shape is not
    // inferred through concatenations or function results.
    [[nodiscard]] std::optional<HirPackedRange>
    hir_vhdl_constant_string_literal_range(semantic::ExpressionId actual);
    // A concatenation operand that is a call of a non-STRING result of
    // run-time length: its result profile.
    [[nodiscard]] std::optional<HirVhdlShapedProfile>
    hir_vhdl_shaped_concatenation_call(semantic::ExpressionId operand) const;
    [[nodiscard]] bool hir_vhdl_predefined_string_type(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // Whether an expression is T'VALUE(X) of STD.STANDARD STRING or a
    // subtype of it (IEEE 1076-2019 16.2.2), whose result is a string.
    [[nodiscard]] bool hir_vhdl_string_value_attribute(
        semantic::ExpressionId expression_id) const;
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_vhdl_qualified_operand_value(semantic::ExpressionId expression_id) const;
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_qualified_integer_vector_subtype(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_vhdl_runtime_string_prefix(
        semantic::ExpressionId prefix) const;
    // A slice, with its direction written, of such a STRING (`s(2 to 4)`,
    // IEEE 1076-2008 8.5): its element is a CHARACTER read from the text.
    [[nodiscard]] bool hir_vhdl_runtime_string_slice(
        semantic::ExpressionId prefix) const;
    // Whether a VHDL subprogram formal is of a STRING subtype.
    [[nodiscard]] bool vhdl_string_formal(semantic::DeclarationId formal) const;
    // The object a whole-object alias declaration denotes.
    [[nodiscard]] std::optional<semantic::DeclarationId> hir_vhdl_alias_object(
        semantic::DeclarationId alias) const;
    // The end of a VHDL subtype's chain of named subtypes and aliases: the
    // last base spelling followed, the last predefined array identity a
    // base names, the first type that is not a subtype or alias (or the
    // unresolved base it stopped at), and the scope of the last
    // declaration reached, in which each base was resolved.
    struct HirVhdlSubtypeChain {
        std::string_view spelling;
        // The indication whose mark ends the chain (the input or a
        // subtype's base), for the mark's stored identity.
        const semantic::vhdl::SubtypeIndication* terminal { };
        semantic::vhdl::BuiltinTypeIdentity builtin {
            semantic::vhdl::BuiltinTypeIdentity::none
        };
        bool followed { };
        semantic::TypeId type;
        const semantic::vhdl::TypeDefinition* definition { };
        semantic::ScopeId scope;
    };
    [[nodiscard]] HirVhdlSubtypeChain hir_vhdl_subtype_chain(
        const semantic::vhdl::SubtypeIndication& subtype,
        semantic::ScopeId scope) const;
    // The native entry (IEEE.VITAL_Timing, VITAL_Primitives, VITAL_Memory
    // declarations stamped at library build, gate BD2 E2) of the function call
    // or name `expression` denotes, or of the procedure `statement` calls;
    // null for a user declaration, which keeps its own meaning, and for every
    // other package's.
    [[nodiscard]] const semantic::VhdlNativeIntrinsic* hir_vhdl_vital_native(
        semantic::ExpressionId expression) const;
    [[nodiscard]] const semantic::VhdlNativeIntrinsic* hir_vhdl_vital_native(
        semantic::StatementId statement) const;
    // The native type a subtype indication denotes through its subtype chain.
    [[nodiscard]] const semantic::VhdlNativeIntrinsic*
    hir_vhdl_vital_type_native(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The same for a subtype indication written in `scope`'s unit when its
    // type mark carries only the stored name-analysis result
    // (written_type_mark.selected, anchored for a loaded unit) and no
    // resolved target: the native type of the declaration the mark selects.
    [[nodiscard]] const semantic::VhdlNativeIntrinsic*
    hir_vhdl_vital_stored_type_native(
        const semantic::vhdl::SubtypeIndication& subtype,
        semantic::ScopeId scope) const;
    // The index range of the value a VITAL_Primitives decoder call returns
    // (IEEE 1076.4-2000 13.4 body), for a call whose element count is
    // `width`; none for another call or an element count the body cannot
    // return.
    [[nodiscard]] std::optional<HirPackedRange> hir_vhdl_vital_result_range(
        const semantic::vhdl::Expression& call, std::size_t width) const;
    // The named (lower-case formal) and positional actuals of a VITAL
    // intrinsic procedure call.
    struct HirVitalActuals {
        std::vector<semantic::ExpressionId> positional;
        std::map<std::string, semantic::ExpressionId, std::less<>> named;
        [[nodiscard]] std::optional<semantic::ExpressionId> find(
            std::string_view formal, std::size_t position) const;
    };
    // Reports a duplicate named actual, or a positional actual after a
    // named one, as `code` for the `label` procedure family.
    [[nodiscard]] HirVitalActuals collect_hir_vital_actuals(
        std::span<const semantic::vhdl::ProcedureAssociation> arguments,
        std::string_view code, std::string_view label, bool& valid);
    // An expression's source span, or `fallback` when it has none.
    [[nodiscard]] frontend::SourceSpan hir_expression_span(
        semantic::ExpressionId id, const frontend::SourceSpan& fallback) const;
    // A static Boolean or string-literal VITAL actual, or `fallback` when
    // the formal has no actual.
    [[nodiscard]] bool hir_vital_static_bool(
        std::optional<semantic::ExpressionId> expression,
        std::string_view formal, bool fallback, std::string_view code,
        std::string_view label, bool& valid);
    [[nodiscard]] std::string hir_vital_static_string(
        std::optional<semantic::ExpressionId> expression,
        std::string_view formal, std::string_view fallback,
        std::string_view code, std::string_view label, bool& valid);
    // Protected objects (IEEE 1076-2008 5.6, lowerer_hir_vhdl_special.cpp):
    // a method runs as an ordinary callable frame specialized per object.
    // The object's private variables are global storage, loaded into the
    // frame's locals on entry and stored on exit and around nested calls.
    struct HirVhdlProtectedMember {
        semantic::DeclarationId declaration;
        ContainerObjectId storage { };
    };
    struct HirVhdlProtectedCache {
        semantic::DeclarationId declaration;
        ContainerObjectId storage { };
        ContainerRegisterId container { };
        RegisterId value { };
        // The object's key in its storage: zero for a declared object, the
        // access value for one in a protected pool.
        RegisterId index { };
        // A STRING private variable: its string local (string storage, as
        // a STRING variable has); `value` is unused.
        std::optional<StringRegisterId> text;
    };
    // The protected type of the object a method call is selected from.
    [[nodiscard]] const semantic::vhdl::TypeDefinition*
    hir_vhdl_protected_type(
        semantic::ScopeId scope, std::string_view object,
        const semantic::vhdl::Name* stored = nullptr) const;
    // The defined methods of the protected body that `name`
    // (`object.method`) selects when its prefix denotes a protected object.
    [[nodiscard]] std::optional<semantic::CompiledVhdlPackageMember>
    hir_vhdl_protected_instance(
        semantic::ScopeId scope, std::string_view object,
        const semantic::vhdl::Name* stored = nullptr) const;
    [[nodiscard]] std::vector<semantic::CompiledVhdlCallableResolution>
    hir_vhdl_protected_method_resolutions(const semantic::vhdl::Name& name,
        semantic::ScopeId scope, bool function) const;
    // The stored callee of an operator node of an analyzed unit (9.2,
    // 12.5) as an analyzed Name; nullopt for other nodes.
    [[nodiscard]] std::optional<semantic::vhdl::Name>
    hir_vhdl_operator_call_name(const semantic::vhdl::Expression& call) const;
    // The private-variable storage of the object a call of `method` named
    // `call_name` runs on: the selected object, or the active method's own
    // object for an unprefixed call of a sibling method.
    [[nodiscard]] std::optional<std::vector<HirVhdlProtectedMember>>
    hir_vhdl_protected_call_members(std::string_view call_name,
        semantic::ScopeId scope, semantic::DeclarationId method,
        const semantic::vhdl::Name* stored = nullptr) const;
    // The file object a name denotes (IEEE 1076-2008 6.4.2.5, 6.5.2): a
    // file declaration or a formal of class file, through object aliases
    // of it (6.6.2); none for any other name.
    [[nodiscard]] std::optional<semantic::DeclarationId> hir_vhdl_file_object(
        semantic::ExpressionId expression) const;
    // Whether that file object is the host standard output: STD.TEXTIO's
    // OUTPUT, or a file opened on its logical name STD_OUTPUT (16.4).
    [[nodiscard]] bool hir_vhdl_standard_output_file(
        semantic::ExpressionId expression) const;
    // Whether a file logical name expression is STD_OUTPUT, the host
    // standard output's (16.4): no host file of that name is opened.
    [[nodiscard]] bool hir_vhdl_standard_output_logical_name(
        semantic::ExpressionId logical_name) const;
    // Whether a file logical name expression is STD_INPUT, the host
    // standard input's (16.4): a file opened for reading on it reads the
    // runtime's standard input descriptor, and no host file is opened.
    [[nodiscard]] bool hir_vhdl_standard_input_logical_name(
        semantic::ExpressionId logical_name) const;
    // A constant of an architecture, block or package whose composite value
    // the elaborator cannot fold is computed once at run time: its first
    // reader runs the initializer (IEEE 1076-2008 14.4.2.2) into global
    // storage that later readers load.
    struct HirVhdlGlobalFile {
        semantic::DeclarationId declaration;
        ContainerObjectId storage { };
        RegisterId handle { };
    };
    [[nodiscard]] bool hir_vhdl_design_level_declaration(
        const semantic::vhdl::Declaration& declaration) const;
    [[nodiscard]] std::vector<HirVhdlGlobalFile> bind_hir_vhdl_global_files(
        std::span<const semantic::ExpressionId> actuals);
    void release_hir_vhdl_global_files(
        std::span<const HirVhdlGlobalFile> files);
    // A design-level constant read through a name; a member of a package
    // instance carries that instance's generic actuals (IEEE 1076-2008 4.9).
    struct HirLazyGlobalConstant {
        semantic::DeclarationId declaration;
        std::optional<semantic::CompiledVhdlPackageMember> instance;
    };
    [[nodiscard]] std::optional<HirLazyGlobalConstant>
    hir_vhdl_lazy_global_constant(semantic::ExpressionId expression) const;
    [[nodiscard]] bool materialize_hir_vhdl_global_constant(
        const HirLazyGlobalConstant& constant);
    bool materializing_hir_vhdl_global_constant_ { };
    // std::randomize lvalue arguments and their solver identities; a
    // with-clause expression structurally equal to one names that target.
    std::vector<std::pair<semantic::ExpressionId, std::string>>
        hir_scope_randomize_arguments_;
    // The width of an instance property sized by class value parameters in
    // the specialization the receiver's declared type names.
    [[nodiscard]] std::optional<std::size_t>
    hir_class_property_specialized_width(
        const semantic::sv::ClassProperty& property,
        semantic::ExpressionId receiver) const;
    // Creates a protected object's anchor and registry entry.
    ContainerObjectId create_hir_vhdl_protected_anchor(const std::string& name,
        const std::string& type_name, const frontend::SourceSpan& source,
        // The occurrence that owns the anchor (gate BE H5).
        std::optional<OccurrenceId> owner);
    // The anchor of the protected object `object` names in `scope`.
    [[nodiscard]] std::optional<ContainerObjectId> hir_vhdl_protected_anchor(
        std::string_view object, semantic::ScopeId scope,
        const semantic::vhdl::Name* stored = nullptr) const;
    // The protected type a subtype denotes, if any.
    [[nodiscard]] const semantic::vhdl::TypeDefinition*
    hir_vhdl_subtype_protected_type(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // Reports a protected method that suspends (VHPROTECTED-020) and a pure
    // function calling an impure method (VHPROTECTED-022); true when legal.
    [[nodiscard]] bool check_hir_vhdl_protected_call(
        semantic::DeclarationId method, std::string_view call_name,
        semantic::SourceSpanId source);
    // A function call selected from a protected object (`p.get`).
    [[nodiscard]] bool is_hir_vhdl_protected_expression(
        semantic::ExpressionId expression) const;
    // Object members for the frame being created by the call in progress.
    std::optional<std::vector<HirVhdlProtectedMember>>
        pending_hir_vhdl_protected_members_;
    std::vector<HirVhdlProtectedCache> hir_vhdl_protected_caches_;
    // Storage of protected objects declared in processes and subprograms,
    // keyed by hierarchy path and declaration.
    std::unordered_map<std::string, ContainerObjectId>
        hir_vhdl_local_protected_anchors_;
    // The path and instance names of protected objects, by anchor, for
    // 'PATH_NAME of items in their bodies (IEEE 1076-2019 16.2.5).
    std::unordered_map<ContainerObjectId, std::pair<std::string, std::string>>
        hir_vhdl_protected_paths_;
    // The anchor first, then the private variables' storage, created on
    // first use.
    [[nodiscard]] std::optional<std::vector<HirVhdlProtectedMember>>
    hir_vhdl_protected_object_storage(ContainerObjectId anchor,
        const semantic::vhdl::TypeDefinition& body);
    // A private variable's storage as its object's first use decides it:
    // the container's type and shape, or, for a variable of protected type,
    // that type's name (an object of its own). What the lowered-body cache
    // keeps, and a replay makes again (REPLAN R8).
    struct HirVhdlProtectedMemberSpec {
        semantic::DeclarationId declaration;
        std::string name;
        std::optional<std::string> nested_type;
        ContainerType type;
        std::vector<runtime::simir::ContainerDimension> dimensions;
        bool signed_value { };
        std::uint32_t width { };
        frontend::SourceSpan source;
    };
    // Makes the storage of the private variables of the object of `anchor`
    // (which has none yet); the containers made, in member order.
    std::vector<ContainerObjectId> make_hir_vhdl_protected_member_storage(
        ContainerObjectId anchor, std::span<const HirVhdlProtectedMemberSpec> members);
    // Creates the object a variable of protected type declares and
    // initializes its private variables; nullopt when not protected.
    [[nodiscard]] std::optional<bool> initialize_hir_vhdl_protected_object(
        semantic::DeclarationId declaration,
        const semantic::vhdl::Declaration& variable);
    [[nodiscard]] std::string hir_vhdl_local_protected_key(
        semantic::DeclarationId declaration) const;
    // The design storage key of the protected object a process or
    // subprogram variable declares in this Lowerer's occurrence (gate BE
    // H-PO); none without an occurrence. Verify mode checks the
    // occurrence is the one `hierarchy_` displays.
    [[nodiscard]] std::optional<DeclarationStorageKey>
    hir_vhdl_local_protected_storage_key(
        semantic::DeclarationId declaration) const;
    void load_hir_vhdl_protected_caches(
        std::span<const HirVhdlProtectedMember> members,
        std::optional<RegisterId> receiver = std::nullopt);
    // The protected type an access variable (`p`, `p.all`) designates
    // (IEEE 1076-2019 5.4.1).
    [[nodiscard]] const semantic::vhdl::TypeDefinition*
    hir_vhdl_access_protected_type(semantic::ScopeId scope,
        std::string_view object,
        const semantic::vhdl::Name* stored = nullptr) const;
    // The protected type an access type designates, if any.
    [[nodiscard]] const semantic::vhdl::TypeDefinition*
    hir_vhdl_designated_protected_type(
        const semantic::vhdl::TypeDefinition& access_type) const;
    // The pool holding every object allocated for a protected type: an
    // associative anchor keyed by access value, one associative store per
    // private variable, and the last access value issued.
    ContainerObjectId hir_vhdl_protected_pool(
        const semantic::vhdl::TypeDefinition& protected_type,
        const frontend::SourceSpan& source);
    [[nodiscard]] std::optional<ContainerObjectId>
    find_hir_vhdl_protected_pool(
        const semantic::vhdl::TypeDefinition& protected_type) const;
    [[nodiscard]] bool hir_vhdl_protected_pool_anchor(
        ContainerObjectId anchor) const;
    // The access value a method call on a pool object runs on: the
    // prefix's access variable, or the calling method's own object.
    [[nodiscard]] std::optional<RegisterId> hir_vhdl_protected_call_receiver(
        std::string_view call_name, semantic::ScopeId scope,
        const semantic::vhdl::Name* stored = nullptr) const;
    // `new T` for a protected T: a fresh access value into T's pool.
    [[nodiscard]] RegisterId lower_hir_vhdl_protected_allocator(
        const semantic::vhdl::TypeDefinition& protected_type,
        const frontend::SourceSpan& source);
    void flush_hir_vhdl_protected_caches();
    [[nodiscard]] RegisterId hir_vhdl_protected_storage_value(
        RegisterId value, const ContainerType& storage);
    // `invoked`: the frame just invoked; a heap its program took from this
    // frame (SubprogramRecord::caller_heaps) came back with the call and is
    // not reloaded from the object's storage.
    void reload_hir_vhdl_protected_caches(
        const HirCallableFrame* invoked = nullptr);
    // Clears the register, local and control state of one lowered process.
    void reset_hir_process_state();
    // A resolver over the specialized unit being lowered in, whose actual
    // identities bind the instance's generics, a derived parameter unit's
    // formals and a class specialization unit's parameters.
    [[nodiscard]] semantic::CompiledDesignResolver hir_resolver() const
    {
        semantic::CompiledDesignResolver resolver { *specialized_hir_unit_ };
        // In a callable body a bound may depend on its formals' actuals
        // (IEEE 1076-2008 5.3.2.2), which the lowerer's frame knows.
        if (active_hir_callable_ && !hir_boundary_fallback_active_) {
            if (!hir_boundary_fallback_) {
                hir_boundary_fallback_
                    = [this](const semantic::ExpressionId expression) {
                          struct ActiveGuard {
                              bool& active;
                              ~ActiveGuard() { active = false; }
                          } guard { hir_boundary_fallback_active_ };
                          hir_boundary_fallback_active_ = true;
                          ++hir_boundary_fallback_calls_;
                          // A STD_ULOGIC bound is its position, not the BIT
                          // encoding of '0' and '1' (R62-1: a function's
                          // local of `std_ulogic range g to '-'`).
                          auto value = hir_vhdl_logic9_position(expression);
                          if (!value) {
                              value = hir_constant_integer(expression);
                          }
                          if (value) {
                              ++hir_boundary_fallback_folds_;
                          }
                          return value;
                      };
            }
            resolver.set_boundary_fallback(&hir_boundary_fallback_);
        }
        return resolver;
    }
    // The CHARACTER code of a VHDL character literal lowered self-determined
    // or in an 8-bit context: a non-logic character, a CHARACTER control
    // name (NUL), or a logic character ('0') whose context is CHARACTER.
    [[nodiscard]] std::optional<std::uint64_t>
    hir_vhdl_character_literal_code(
        semantic::ExpressionId expression, std::size_t expected_width) const;
    // The S'STABLE, S'QUIET or S'TRANSACTION prefix of an index expression:
    // those attributes are scalar signals, so the index is a misuse.
    [[nodiscard]] const semantic::vhdl::Expression*
    hir_vhdl_indexed_scalar_signal_attribute(
        semantic::ExpressionId expression) const;
    // The field width of a SystemVerilog decimal conversion: without an
    // explicit width or %0d, a value is padded to the width of its largest
    // magnitude (IEEE 1800-2017 21.2.1.3).
    [[nodiscard]] std::uint32_t hir_systemverilog_decimal_width(
        semantic::ExpressionId expression,
        runtime::simir::OutputFormat format,
        bool suppress_leading_zero,
        std::uint32_t minimum_width) const;
    // The declared type of a SystemVerilog parameter that has an explicit
    // type or range, which its value converts to.
    [[nodiscard]] std::optional<semantic::sv::TypeReference>
    hir_systemverilog_parameter_type(semantic::ExpressionId expression) const;
    // The packed dimensions of a SystemVerilog multidimensional packed array
    // expression, outermost first: a name's declared dimensions, or those
    // left after an element select. Empty for an ordinary vector.
    [[nodiscard]] std::vector<HirPackedRange>
    hir_systemverilog_packed_shape(
        semantic::ExpressionId expression,
        bool element_shape = false) const;
    // Whether a call actual sign-extends to its formal's width: a
    // SystemVerilog value extends by its own signedness (IEEE 1800-2017
    // 11.8.2, 13.5), other languages by the formal's.
    [[nodiscard]] bool hir_actual_extension_signed(
        semantic::ExpressionId actual, bool formal_signed) const;
    // The width an index target writes: an element of a multidimensional
    // packed array, otherwise one bit.
    [[nodiscard]] std::optional<std::size_t> hir_index_target_width(
        semantic::ExpressionId target) const;
    // The bit offset, in a flattened multidimensional packed array, of the
    // element an index selects in its outermost dimension: a signed 32-bit
    // register that is X for an unknown index, and with `checked` also for
    // one outside the dimension: an offset within a larger value must not
    // reach the bits next to the dimension (IEEE 1800-2017 11.5.1).
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_systemverilog_element_offset(semantic::ExpressionId index,
        const HirPackedRange& dimension, std::size_t element_width,
        bool checked = false);
    // Where an element of a multidimensional packed array (`t[1][j]`) lies
    // in the `source_width` bits of the array that holds it.
    struct HirSvPackedPrefix {
        // The element's low bit: constant, or `offset` (X when an index is
        // unknown or outside its dimension).
        std::size_t constant_offset { };
        std::optional<RegisterId> offset;
        std::size_t width { };
    };
    [[nodiscard]] std::optional<HirSvPackedPrefix> lower_hir_sv_packed_prefix(
        semantic::ExpressionId source, std::size_t source_width);
    // Whether a VHDL expression has the predefined CHARACTER type.
    [[nodiscard]] bool hir_vhdl_character_typed(
        semantic::ExpressionId expression) const;
    // Whether a VHDL subtype resolves to predefined CHARACTER.
    // Whether the string literal `literal` is, by the type typing gave it
    // from its context (IEEE 1076-2008 9.3.2, 12.5), a value of an array
    // of CHARACTER (true: one 8-bit position per element) or of another
    // array type (false: BIT, STD_ULOGIC or enumeration elements); none
    // when typing recorded no type.
    [[nodiscard]] std::optional<bool> hir_vhdl_string_literal_characters(
        const semantic::vhdl::Expression& literal) const;
    [[nodiscard]] bool hir_vhdl_predefined_character_subtype(
        const semantic::vhdl::SubtypeIndication& subtype,
        semantic::ScopeId use_scope) const;
    // Classifies a logic character literal by the items naming it: whether
    // its context (assignment target, initialized object, comparison
    // operand, case selector, or attribute prefix) is CHARACTER, and whether
    // that context excludes a visible user enumeration literal.
    void classify_hir_vhdl_character_literal(
        semantic::ExpressionId literal) const;
    // Whether a scope is a class body: its declarations are object or class
    // storage, never storage of the instance that names them (8.5, 8.9).
    [[nodiscard]] bool hir_class_body_scope(semantic::ScopeId scope) const;
    // The classification so far, for one HIR revision: the evaluated items
    // (kind and position) and the literals they marked.
    struct HirVhdlCharacterContexts {
        const semantic::vhdl::Hir* hir { };
        std::uint64_t revision { };
        std::unordered_set<std::uint64_t> evaluated;
        std::unordered_set<std::uint32_t> character;
        // Character literals with a visible user enumeration literal whose
        // known context type (target, other operand, selector) is a
        // different type: they denote the predefined type's literal (IEEE
        // 1076-2008 9.3.2).
        std::unordered_set<std::uint32_t> foreign;
    };
    mutable HirVhdlCharacterContexts hir_vhdl_character_contexts_;
    // The lowering index for the design's VHDL HIR as of its revision.
    [[nodiscard]] VhdlLoweringIndex& vhdl_lowering_index() const;
    [[nodiscard]] const std::vector<VhdlLoweringIndex::CharacterLiteralItem>&
    vhdl_character_literal_items() const;
    // Whether the design declares a protected type (IEEE 1076-2008 5.6.2).
    [[nodiscard]] bool hir_vhdl_design_has_protected_types() const;
    [[nodiscard]] bool hir_vhdl_design_has_record_types() const;
    // The VHDL callables whose nested scope is `scope`.
    [[nodiscard]] std::span<const semantic::DeclarationId>
    hir_vhdl_callables_by_nested_scope(semantic::ScopeId scope) const;
    // Whether `scope` is a generic subprogram template's or a subprogram
    // instance's own region, enclosing the subprogram's region.
    [[nodiscard]] bool hir_vhdl_generic_subprogram_region(
        semantic::ScopeId scope) const;
    VhdlLoweringIndex* shared_vhdl_lowering_index_ { };
    mutable VhdlLoweringIndex local_vhdl_lowering_index_;
    [[nodiscard]] std::optional<std::size_t>
    hir_vhdl_null_concatenation_operand(
        std::span<const semantic::ExpressionId> operands) const;
    [[nodiscard]] std::optional<std::size_t>
    hir_vhdl_expression_runtime_width(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<std::size_t>
    hir_systemverilog_type_width(
        const semantic::sv::TypeReference& type,
        std::optional<semantic::ScopeId> use_scope = std::nullopt) const;
    [[nodiscard]] bool hir_systemverilog_type_four_state(
        const semantic::sv::TypeReference& type) const;
    [[nodiscard]] std::optional<semantic::sv::TypeReference>
    hir_systemverilog_type_parameter_binding(
        semantic::TypeId type) const;
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_systemverilog_named_type_declaration(
        std::string_view spelling,
        semantic::ScopeId use_scope) const;
    // `written` by its identifiers (`t`, `p::t`; gate BE R5).
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_systemverilog_named_type_declaration(
        const support::ScopedName& written,
        semantic::ScopeId use_scope) const;
    struct HirSystemVerilogCastProfile {
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        std::optional<semantic::TypeId> nominal_type;
    };
    [[nodiscard]] std::optional<HirSystemVerilogCastProfile>
    hir_systemverilog_cast_profile(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_systemverilog_size_cast_operand_is_integral(
        semantic::ExpressionId expression) const;
    // The underlying type of the type name `name` visible in `scope`.
    [[nodiscard]] std::optional<semantic::sv::TypeReference>
    hir_systemverilog_named_type(
        std::string_view name, semantic::ScopeId scope) const;
    [[nodiscard]] std::optional<semantic::sv::TypeReference>
    hir_systemverilog_named_type(
        const support::ScopedName& written, semantic::ScopeId scope) const;
    // The type of `T'(x)`; with `containers`, also an unpacked array or
    // queue type (a bit-stream cast, 6.24.3).
    [[nodiscard]] std::optional<semantic::sv::TypeReference>
    hir_systemverilog_cast_type(
        semantic::ExpressionId expression, bool containers = false) const;
    // The packed type of an assignment pattern: the one it names
    // (`T'{...}`), or the one noted for the place it is written in (IEEE
    // 1800-2023 10.9).
    struct HirPatternType {
        semantic::sv::TypeReference type;
        std::size_t width { };
    };
    [[nodiscard]] std::optional<HirPatternType>
    hir_systemverilog_pattern_type(semantic::ExpressionId expression) const;
    // Notes the type a value takes from its place (an assignment's target, a
    // formal, a function result) for the assignment patterns a conditional
    // expression selects among, or the value itself.
    void note_hir_pattern_context(semantic::ExpressionId value,
        const semantic::sv::TypeReference& type) const;
    void note_hir_target_pattern(semantic::ExpressionId target,
        semantic::ExpressionId value) const;
    void note_hir_formal_pattern(semantic::DeclarationId formal,
        semantic::ExpressionId actual) const;
    mutable std::map<std::uint32_t, semantic::sv::TypeReference>
        hir_pattern_contexts_;
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_systemverilog_packed_pattern_operand(
        semantic::ExpressionId expression,
        const semantic::sv::TypeReference& target_type) const;
    struct HirVhdlConversionProfile {
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        std::optional<frontend::IntegerRange> integer_range;
        // The mark of a STD.STANDARD array target, which has no declaration.
        std::optional<semantic::vhdl::SubtypeIndication> standard_array { };
    };
    [[nodiscard]] std::optional<HirVhdlConversionProfile>
    hir_vhdl_conversion_profile(
        semantic::ExpressionId expression,
        std::optional<std::size_t> contextual_width = std::nullopt) const;
    enum class HirVhdlStandardFunctionKind : std::uint8_t {
        bit_conversion,
        logic_conversion,
        logic_mapping,
        logic_unknown_predicate,
        logic_resolved,
        logic_match,
        numeric_find,
        reduction,
        numeric_to_integer,
        numeric_resize,
        numeric_shift,
        numeric_extremum,
        psl_query,
    };
    struct HirVhdlStandardFunctionProfile {
        HirVhdlStandardFunctionKind kind;
        semantic::VhdlNativeName name;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        bool invalid_numeric_size { };
        // The native declaration `name` identifies.
        const semantic::VhdlNativeIntrinsic* native { };

        // The designator for diagnostics and generated names (never for
        // identity).
        [[nodiscard]] std::string_view designator() const noexcept
        {
            return native != nullptr ? semantic::vhdl_native_designator(*native)
                                     : std::string_view { };
        }
    };
    [[nodiscard]] std::optional<HirVhdlStandardFunctionProfile>
    hir_vhdl_standard_function_profile(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_standard_function(
        semantic::ExpressionId expression,
        const HirVhdlStandardFunctionProfile& profile);
    struct HirVhdlIntrinsicProfile {
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
    };
    struct HirVhdlIntrinsicAttempt {
        bool handled { };
        std::optional<RegisterId> value;
    };
    [[nodiscard]] bool is_hir_vhdl_fixed_function(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirVhdlIntrinsicProfile>
    hir_vhdl_fixed_function_profile(
        semantic::ExpressionId expression) const;
    [[nodiscard]] HirVhdlIntrinsicAttempt
    lower_hir_vhdl_fixed_function(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] bool validate_hir_vhdl_fixed_context(
        semantic::ExpressionId expression,
        const semantic::vhdl::SubtypeIndication& context);
    // The index range of an IEEE ufixed or sfixed value: a constrained
    // object, a conversion with static bounds, or a fixed_generic_pkg
    // arithmetic operator result (IEEE 1076-2019 G.4).
    // The rounding and overflow styles of a fixed_generic_pkg instance
    // (fixed_round_style, fixed_overflow_style).
    struct HirVhdlFixedStyle {
        bool round { true };
        bool saturate { true };
        bool defaults() const noexcept { return round && saturate; }
    };
    struct HirVhdlFixedRange {
        std::int64_t left { };
        std::int64_t right { };
        bool signed_value { };
    };
    [[nodiscard]] std::optional<HirVhdlFixedRange> hir_vhdl_fixed_range(
        semantic::ExpressionId expression, std::size_t depth = 0U) const;
    // An IEEE ufixed or sfixed subtype (resolved or not).
    [[nodiscard]] static bool hir_vhdl_fixed_subtype(
        const semantic::vhdl::SubtypeIndication& subtype);
    // An IEEE float subtype (FLOAT, FLOAT32 and their unresolved forms, and
    // every subtype of them), by the native type identity of its type mark.
    [[nodiscard]] bool hir_vhdl_float_subtype(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The result range of a fixed_generic_pkg call: its static
    // (left, right) bounds, its size_res argument's range, or its
    // operand's for a shift.
    [[nodiscard]] std::optional<HirVhdlFixedRange> hir_vhdl_fixed_call_range(
        semantic::ExpressionId expression, std::size_t depth) const;
    // The range of a fixed operator's operand. A REAL operand takes the
    // other operand's range and an INTEGER one its integer part, as the
    // mixed fixed_generic_pkg operators convert them.
    [[nodiscard]] std::optional<HirVhdlFixedRange>
    hir_vhdl_fixed_operand_range(semantic::ExpressionId operand,
        semantic::ExpressionId other, std::size_t depth = 0U) const;
    // The operand at `range`, converting a REAL or INTEGER operand.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_fixed_operand(
        semantic::ExpressionId operand, const HirVhdlFixedRange& range);
    // RESIZE with the rounding and overflow styles of the instance.
    [[nodiscard]] RegisterId lower_hir_vhdl_fixed_resize(RegisterId value,
        const HirVhdlFixedRange& from, std::int64_t left, std::int64_t right,
        HirVhdlFixedStyle style);
    // A run-time REAL rounded to the nearest value of `range`, saturated.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_real_to_fixed(
        RegisterId real, const HirVhdlFixedRange& range);
    // A fixed_generic_pkg arithmetic or relational operator on two fixed
    // operands, which aligns their binary points.
    [[nodiscard]] bool is_hir_vhdl_fixed_operator(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_fixed_operator(
        semantic::ExpressionId expression);
    // TO_STRING of a fixed value with a fraction: the binary image with a
    // '.' between indices 0 and -1.
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_fixed_to_string(semantic::ExpressionId operand);
    // fixed_generic_pkg operations implemented to the package body (gate BD2
    // E2 fix round F, F1): the unary - and abs of SFIXED, "/" and DIVIDE
    // (guard bits, round_fixed), RECIPROCAL, "rem"/REMAINDER, "mod"/MODULO,
    // SCALB, SATURATE, TO_UNSIGNED/TO_SIGNED of a fixed value and the
    // conversions to and from UNSIGNED, SIGNED, STD_ULOGIC_VECTOR and the
    // other fixed type.
    struct HirVhdlFixedValue {
        RegisterId value { };
        HirVhdlFixedRange range;
    };
    // The generics of the fixed_generic_pkg instance behind a call.
    struct HirVhdlFixedInstance {
        HirVhdlFixedStyle style;
        std::int64_t guard_bits { 3 };
        // The instance's no_warning is FALSE: the body's `assert
        // no_warning` warnings are reported (G.4).
        bool warn { true };
    };
    [[nodiscard]] bool is_hir_vhdl_fixed_unary(
        semantic::ExpressionId expression) const;
    // The SIZE of TO_UNSIGNED/TO_SIGNED: an integer, or the length of the
    // UNSIGNED/SIGNED size_res argument.
    [[nodiscard]] std::optional<std::int64_t> hir_vhdl_fixed_size_argument(
        semantic::ExpressionId operand) const;
    [[nodiscard]] std::optional<HirVhdlFixedInstance>
    hir_vhdl_fixed_instance(semantic::ExpressionId expression,
        const frontend::SourceSpan& span);
    // The overflow and round styles written as arguments `overflow_index`
    // and `round_index` of the call, else the instance's.
    [[nodiscard]] std::optional<HirVhdlFixedStyle>
    hir_vhdl_fixed_call_style(semantic::ExpressionId expression,
        std::size_t overflow_index, std::size_t round_index,
        const frontend::SourceSpan& span);
    [[nodiscard]] HirVhdlIntrinsicAttempt lower_hir_vhdl_fixed_call_extra(
        semantic::ExpressionId expression, std::size_t expected_width);
    [[nodiscard]] HirVhdlIntrinsicAttempt lower_hir_vhdl_fixed_conversion(
        semantic::ExpressionId expression, std::size_t expected_width);
    [[nodiscard]] RegisterId lower_hir_vhdl_fixed_logic(RegisterId value);
    [[nodiscard]] RegisterId lower_hir_vhdl_fixed_binary(
        runtime::simir::BinaryOperator operation, RegisterId lhs,
        RegisterId rhs, std::size_t width);
    [[nodiscard]] RegisterId lower_hir_vhdl_fixed_shift(
        runtime::simir::ShiftOperator operation, RegisterId value,
        std::size_t amount);
    [[nodiscard]] RegisterId lower_hir_vhdl_fixed_pick(RegisterId condition,
        RegisterId when_true, RegisterId when_false);
    [[nodiscard]] RegisterId lower_hir_vhdl_fixed_bits(RegisterId value,
        std::size_t offset, std::size_t width);
    // A one-bit known condition: `value` is exactly the bit pattern `bits`.
    [[nodiscard]] RegisterId lower_hir_vhdl_fixed_is(
        RegisterId value, std::uint64_t bits);
    // The constant SATURATE (left, right) of a ufixed or sfixed range; the
    // sfixed one is the positive bound or, `negative`, its complement.
    [[nodiscard]] RegisterId lower_hir_vhdl_fixed_saturated(
        const HirVhdlFixedRange& range, bool negative);
    // A report of severity error when `condition` (known) is false; the
    // message is prefixed with the package instance path, as the body's
    // `fixed_generic_pkg'instance_name & ...` reports are.
    void emit_hir_vhdl_fixed_assertion(RegisterId condition,
        std::string_view message, const frontend::SourceSpan& span);
    [[nodiscard]] HirVhdlFixedValue lower_hir_vhdl_fixed_negate(
        const HirVhdlFixedValue& value, bool absolute);
    [[nodiscard]] HirVhdlFixedValue lower_hir_vhdl_fixed_sum(
        const HirVhdlFixedValue& lhs, const HirVhdlFixedValue& rhs,
        bool subtract);
    [[nodiscard]] HirVhdlFixedValue lower_hir_vhdl_fixed_abs_to_ufixed(
        const HirVhdlFixedValue& value);
    [[nodiscard]] std::optional<HirVhdlFixedValue> lower_hir_vhdl_fixed_divide(
        const HirVhdlFixedValue& lhs, const HirVhdlFixedValue& rhs,
        bool round, std::int64_t guard_bits, const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<HirVhdlFixedValue>
    lower_hir_vhdl_fixed_remainder(
        const HirVhdlFixedValue& lhs, const HirVhdlFixedValue& rhs,
        bool round, std::int64_t guard_bits, const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<HirVhdlFixedValue>
    lower_hir_vhdl_fixed_modulo(
        const HirVhdlFixedValue& lhs, const HirVhdlFixedValue& rhs,
        HirVhdlFixedStyle style, std::int64_t guard_bits,
        const frontend::SourceSpan& span);
    // A REAL rounded to `range` by the package body: the value truncated to
    // `guard_bits` extra bits, then round_fixed (G.4); beyond the range it
    // saturates (`saturate`, fixed_saturate) or wraps modulo the range
    // (fixed_wrap). `truncation_report`, when not empty: the warning of a
    // value beyond the range ("TO_UFIXED(REAL): vector truncated", body
    // :2589-2592).
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_real_to_fixed_guarded(
        RegisterId real, const HirVhdlFixedRange& range,
        std::int64_t guard_bits, bool round, const frontend::SourceSpan& span,
        bool negative_report = true,
        std::string_view truncation_report = { }, bool saturate = true);
    [[nodiscard]] bool is_hir_vhdl_float_function(
        semantic::ExpressionId expression) const;
    // The result range of TO_UFIXED / TO_SFIXED (FLOAT): (left_index,
    // right_index) or size_res'range, locally static; nullopt otherwise.
    [[nodiscard]] std::optional<HirVhdlFixedRange>
    hir_vhdl_float_to_fixed_bounds(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirVhdlIntrinsicProfile>
    hir_vhdl_float_function_profile(
        semantic::ExpressionId expression) const;
    [[nodiscard]] HirVhdlIntrinsicAttempt
    lower_hir_vhdl_float_function(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] bool validate_hir_vhdl_float_context(
        semantic::ExpressionId expression,
        const semantic::vhdl::SubtypeIndication& context);
    // The native entry of the call or operator `expression` resolved to when
    // it is a declaration of the template package `package` (fixed_generic_pkg
    // or float_generic_pkg, stamped into every instance of it, gate BD2 E2
    // D-d); null for any other callee, a user declaration included.
    [[nodiscard]] const semantic::VhdlNativeIntrinsic*
    hir_vhdl_template_native(semantic::ExpressionId expression,
        semantic::VhdlNativePackage package) const;
    // The lower-case designator of that native entry ("to_ufixed", "add");
    // empty for another callee. Derived from the identity, never matched.
    // 'INSTANCE_NAME of the package instance that declares the native
    // callee of `expression` (IEEE 1076-2019 16.2.5; inside an instance the
    // template's name denotes the instance, 4.9): a library-level instance's
    // package-based path `:library:package:`, a local instance's full path
    // to the instance (`:entity(arch):instance:`); empty when the callee is
    // not a native declaration of a package instance.
    [[nodiscard]] std::string hir_vhdl_template_instance_path(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::string hir_vhdl_template_name(
        semantic::ExpressionId expression,
        semantic::VhdlNativePackage package) const;
    // A generic of the IEEE fixed_generic_pkg or float_generic_pkg template
    // (IEEE 1076-2019 G.4.1, G.5.1), by its position in that template's
    // generic list: the fixed_ generics first (0 to 3), then the float_ ones
    // (0 to 6), never by a spelling.
    enum class HirVhdlTemplateGeneric : std::uint8_t {
        fixed_round_style,
        fixed_overflow_style,
        fixed_guard_bits,
        fixed_no_warning,
        float_exponent_width,
        float_fraction_width,
        float_round_style,
        float_denormalize,
        float_check_error,
        float_guard_bits,
        float_no_warning,
    };
    // The value of the generic constant `generic` of the package instance
    // that declares the callee of `expression` (D-d): the integer position of
    // an enumeration or Boolean value; nullopt when the callee's template is
    // not the generic's, the instance has no such constant or its value is
    // not locally static.
    [[nodiscard]] std::optional<std::int64_t> hir_vhdl_template_generic(
        semantic::ExpressionId expression, HirVhdlTemplateGeneric generic) const;
    // The fixed_round_style / fixed_overflow_style (and guard bits) of the
    // instance behind `expression`; an elaboration error (and nullopt) for a
    // generic value the native lowering does not implement.
    [[nodiscard]] std::optional<HirVhdlFixedStyle> hir_vhdl_fixed_instance_style(
        semantic::ExpressionId expression, bool defaults_only,
        const frontend::SourceSpan& span);
    // A value of an IEEE float_generic_pkg FLOAT subtype, of any format.
    [[nodiscard]] bool hir_vhdl_float_valued(
        semantic::ExpressionId expression) const;
    // A float_generic_pkg arithmetic or relational operator with a FLOAT
    // operand, its other operand FLOAT, REAL or INTEGER (IEEE 1076-2019
    // G.5).
    [[nodiscard]] bool is_hir_vhdl_float_operator(
        semantic::ExpressionId expression) const;
    // A FLOAT, REAL or INTEGER operand as a REAL payload. A FLOAT holding a
    // metavalue is a 0.0 payload; `unknown`, when given, receives a one-bit
    // register that is 1 exactly then (and stays unset for other operands).
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_float_as_real(
        semantic::ExpressionId expression,
        std::optional<RegisterId>* unknown = nullptr);
    // A REAL payload rounded to the nearest binary32 FLOAT.
    [[nodiscard]] RegisterId hir_vhdl_real_to_float_bits(RegisterId real);
    struct HirPackedMemberSelection {
        struct TaggedMember {
            std::size_t offset { };
            std::size_t width { };
            std::size_t payload_width { };
            std::size_t tag_width { };
            std::size_t tag_value { };
        };
        semantic::DeclarationId declaration;
        std::size_t offset { };
        std::size_t width { };
        std::optional<HirPackedRange> range;
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        std::optional<TaggedMember> tagged;
        /// The dimensions of a multidimensional packed member.
        std::vector<HirPackedRange> shape;
        /// The member's declared type, where a type path selected it.
        std::optional<semantic::sv::TypeReference> member_type;
    };
    // `aggregate` is the type reference that named `type`: its members are
    // typed in the unit it carries (semantic::SystemVerilogMemberType).
    [[nodiscard]] std::optional<std::size_t>
    hir_systemverilog_member_offset(
        const semantic::sv::TypeReference& aggregate,
        const semantic::sv::TypeDefinition& type,
        std::size_t member_index, bool unpacked_structures = false) const;
    [[nodiscard]] std::optional<HirPackedMemberSelection>
    hir_systemverilog_member_selection(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirPackedMemberSelection>
    hir_systemverilog_indexed_member(
        semantic::ExpressionId expression,
        bool element_relative = false) const;
    // Adds a packed member's offset to a constant selection (or makes the
    // member the selection of an unselected target); false on overflow.
    [[nodiscard]] static bool add_hir_member_selection(
        const std::optional<HirPackedMemberSelection>& member,
        std::optional<HirConstantSelection>& selection, bool selected);
    [[nodiscard]] std::optional<HirPackedMemberSelection>
    hir_systemverilog_member_path(
        semantic::DeclarationId declaration, std::string_view path) const;
    [[nodiscard]] std::optional<HirPackedMemberSelection>
    hir_systemverilog_member_path(semantic::DeclarationId declaration,
        std::span<const semantic::sv::HierarchicalComponent> path) const;
    // A member path through a packed structure type, as a declaration's
    // members (`declaration` is recorded in the result). With
    // `unpacked_structures`, unpacked structures are laid out as packed ones
    // (class properties store them so).
    [[nodiscard]] std::optional<HirPackedMemberSelection>
    hir_systemverilog_type_member_path(const semantic::sv::TypeReference& type,
        semantic::ScopeId scope, semantic::DeclarationId declaration,
        std::string_view path, bool unpacked_structures = false) const;
    // The same path as the members analysis recorded, each found by its
    // symbol (gate BE H6).
    [[nodiscard]] std::optional<HirPackedMemberSelection>
    hir_systemverilog_type_member_path(const semantic::sv::TypeReference& type,
        semantic::ScopeId scope, semantic::DeclarationId declaration,
        std::span<const semantic::sv::HierarchicalComponent> path,
        bool unpacked_structures = false) const;
    // The members a packed member path walks: the components analysis
    // recorded (by symbol), or a dotted text the path verifies against.
    struct HirMemberCursor {
        std::string_view text;
        std::span<const semantic::sv::HierarchicalComponent> parts;
        bool by_symbol { };
        [[nodiscard]] bool empty() const noexcept
        {
            return by_symbol ? parts.empty() : text.empty();
        }
        [[nodiscard]] bool last() const noexcept
        {
            return by_symbol ? parts.size() == 1U
                             : text.find('.') == std::string_view::npos;
        }
        void advance() noexcept
        {
            if (by_symbol) {
                parts = parts.subspan(1U);
                return;
            }
            const auto separator = text.find('.');
            text = separator == std::string_view::npos
                ? std::string_view { }
                : text.substr(separator + 1U);
        }
    };
    [[nodiscard]] std::optional<HirPackedMemberSelection>
    hir_systemverilog_type_member_walk(const semantic::sv::TypeReference& type,
        semantic::ScopeId scope, semantic::DeclarationId declaration,
        HirMemberCursor path, bool unpacked_structures) const;
    // An enumeration method (IEEE 1800-2017 6.19.5): `e.first()`, or the
    // parenthesis-free `e.next` that the frontend keeps as a dotted name.
    struct HirEnumerationMethod {
        // The enumeration method (6.19.5): first, last, next, prev, num or
        // name.
        support::BuiltinMethod method { support::BuiltinMethod::none };
        std::optional<semantic::ExpressionId> receiver;
        semantic::DeclarationId receiver_declaration;
        std::optional<semantic::ExpressionId> count;
        /// A packed structure member receiver (`s.m.name`).
        std::optional<HirPackedMemberSelection> member;
        std::vector<std::uint64_t> values;
        std::vector<std::string> names;
        // Each literal's value at the type's width, of any width; filled
        // only when the profile is asked for wide values.
        std::vector<PackedLogic4> wide_values;
        std::size_t width { };
        bool four_state { };
        bool signed_value { };
    };
    [[nodiscard]] std::optional<HirEnumerationMethod>
    hir_systemverilog_enumeration_method(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirEnumerationMethod>
    hir_systemverilog_enumeration_type_profile(HirEnumerationMethod result,
        semantic::sv::TypeReference type, semantic::ScopeId scope,
        bool wide = false) const;
    [[nodiscard]] std::optional<semantic::sv::TypeReference>
    hir_systemverilog_value_type(semantic::ExpressionId expression,
        std::size_t trailing_segments = 0U) const;
    // `s.a.b` naming an unpacked structure variable or net and its members
    // (IEEE 1800-2023 6.7.1, 6.7.2), or the members of the implicit result
    // variable of the function being lowered (13.4.1): the object analysis
    // found the first component to be and the member names after it (gate
    // BE H6). The text only verifies it.
    struct HirDataObjectPath {
        semantic::DeclarationId declaration;
        std::vector<std::string_view> members;
        // The record's components: the object first, then `members`.
        std::span<const semantic::sv::HierarchicalComponent> components;
    };
    [[nodiscard]] std::optional<HirDataObjectPath> hir_data_object_path(
        const semantic::sv::Expression& source) const;
    // Whether `declaration` is the function being lowered, whose name
    // denotes its implicit result variable (IEEE 1800-2023 13.4.1).
    [[nodiscard]] bool hir_function_result_declaration(
        semantic::DeclarationId declaration) const;
    // The function being lowered, when `name` in `scope` denotes it and so
    // its implicit container result variable (IEEE 1800-2023 13.4.1).
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_function_result_variable(
        std::string_view name, semantic::ScopeId scope) const;
    [[nodiscard]] std::optional<HirEnumerationMethod>
    hir_systemverilog_enumeration_profile(HirEnumerationMethod method,
        semantic::DeclarationId declaration, bool wide = false) const;
    // The text `%p` writes for a value (IEEE 1800-2017 21.2.1.7) when it is
    // not formatted like `%0d` or `%g`: an unpacked value as an assignment
    // pattern, a string (to be quoted) or an enumeration value's name.
    struct HirPatternText {
        bool failed { };
        std::optional<StringRegisterId> text;
        bool quoted { };
    };
    [[nodiscard]] HirPatternText lower_hir_pattern_text(
        semantic::ExpressionId value);
    // The literal name of an enumeration variable's value, or "" (6.19.5.6).
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_systemverilog_enumeration_value_name(
        semantic::ExpressionId expression);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_systemverilog_enumeration_name(
        const HirEnumerationMethod& method);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_systemverilog_enumeration_receiver(
        const HirEnumerationMethod& method);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_systemverilog_enumeration_method(
        semantic::ExpressionId expression, std::size_t expected_width);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_systemverilog_enumeration_name(
        semantic::ExpressionId expression);
    // An integral value converted to a real or shortreal payload; x and z
    // bits convert as zero (IEEE 1800-2017 6.12.2).
    [[nodiscard]] RegisterId convert_hir_integral_to_real(RegisterId value,
        bool signed_value, frontend::SystemVerilogScalarKind target);
    // A real or shortreal payload rounded to a 64-bit signed integral value
    // (IEEE 1800-2017 6.12.2: to nearest, ties away from zero).
    [[nodiscard]] RegisterId convert_hir_real_to_integral(RegisterId value,
        frontend::SystemVerilogScalarKind source, std::size_t width = 64U);
    // A value lowered for an element or member of `target` kind (None for
    // integral), converted between real and integral (IEEE 1800-2017
    // 10.9: each pattern item is assigned as if by an assignment).
    [[nodiscard]] std::optional<RegisterId> lower_hir_scalar_converted_value(
        semantic::ExpressionId value, std::size_t width,
        frontend::SystemVerilogScalarKind target);
    [[nodiscard]] std::optional<HirVhdlArraySelection>
    hir_vhdl_array_selection(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirVhdlArraySelection>
    compute_hir_vhdl_array_selection(
        semantic::ExpressionId expression) const;
    // hir_vhdl_array_selection results, absent ones included (see
    // hir_vhdl_width_cache_).
    mutable std::unordered_map<HirVhdlQueryKey,
        std::optional<HirVhdlArraySelection>, HirVhdlQueryKeyHash>
        hir_vhdl_array_selection_cache_;
    struct HirVhdlMemberSelection {
        semantic::DeclarationId declaration;
        semantic::ExpressionId root;
        semantic::vhdl::SubtypeIndication subtype;
        std::size_t offset { };
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        std::optional<semantic::ExpressionId> index;
        std::size_t element_width { };
        bool access_object_root { };
    };
    struct HirVhdlAggregateTargetSegments {
        std::vector<semantic::ExpressionId> targets;
        std::vector<std::size_t> widths;
        std::vector<semantic::vhdl::SubtypeIndication> subtypes;
    };
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_expression_subtype(
        semantic::ExpressionId expression) const;
    // The same result without a copy of a cached one; null when there is
    // none. A held result stays valid whatever the caches do.
    [[nodiscard]] std::shared_ptr<const semantic::vhdl::SubtypeIndication>
    hir_vhdl_expression_subtype_ref(
        semantic::ExpressionId expression) const;
    // The cached result, or null with an uncached result in `fresh`; a
    // cached absence is null with an empty `fresh`.
    [[nodiscard]] std::shared_ptr<const semantic::vhdl::SubtypeIndication>
    lookup_hir_vhdl_expression_subtype(
        semantic::ExpressionId expression,
        std::optional<semantic::vhdl::SubtypeIndication>& fresh) const;
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    compute_hir_vhdl_expression_subtype(
        semantic::ExpressionId expression) const;
    // Whether hir_vhdl_expression_subtype may keep its result: inside a
    // subtype cache scope, outside let frames, recursion guards, unrolled
    // loop shapes and shaped or access-dependent lowering.
    [[nodiscard]] bool hir_vhdl_expression_subtype_cacheable() const;
    void clear_hir_vhdl_query_caches() const noexcept;
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_original_integer_generic_subtype(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<std::int64_t>
    hir_vhdl_generate_iterator_value(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // The iterative generate region whose generate parameter (11.8) the
    // name `expression` selects by its stored result; null for any other
    // expression.
    [[nodiscard]] const semantic::vhdl::GenerateRegion*
    hir_vhdl_stored_generate_region(
        const semantic::vhdl::Expression& expression) const;
    // The literal lower bound of the character or enumeration range a
    // VHDL generate parameter named by `expression` iterates.
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_vhdl_generate_iterator_literal_bound(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<std::pair<semantic::vhdl::TypeForm,
        semantic::TypeId>>
    hir_vhdl_composite_root_type(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_constant_record_object_subtype(
        semantic::DeclarationId declaration, semantic::ScopeId use_scope) const;
    [[nodiscard]] std::optional<HirVhdlMemberSelection>
    hir_vhdl_member_selection(
        semantic::ExpressionId expression) const;
    // The bit offset within its object of a name that denotes a static
    // part of the object (IEEE 1076-2008 8.1): the object, a record element,
    // an element at a static index, or such a part of one. None for a part
    // selected at a run-time index or through an access value.
    [[nodiscard]] std::optional<std::size_t> hir_vhdl_static_part_offset(
        semantic::ExpressionId expression) const;
    struct HirCasePatternBinding {
        // The pattern variable the identifier declares (IEEE 1800-2023
        // 12.6); its uses resolve to it.
        semantic::DeclarationId declaration;
        std::optional<runtime::simir::RegisterId> value;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        // The matched member's type, which a later pattern on the
        // identifier matches against (IEEE 1800-2023 12.6.3).
        std::optional<semantic::sv::TypeReference> type;
        // A string or unpacked member of an unpacked tagged union binds its
        // value in a string or container register instead.
        std::optional<runtime::simir::StringRegisterId> string { };
        std::optional<runtime::simir::ContainerRegisterId> container { };
        std::shared_ptr<const runtime::simir::ContainerType> container_type { };
    };
    [[nodiscard]] std::optional<HirCasePatternBinding>
    hir_case_pattern_binding(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<frontend::ValueDomain>
    hir_expression_domain(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // The scalar kind a declared type names, following a typedef or type
    // parameter to its built-in base (IEEE 1800-2023 6.18, 6.20.3).
    // Whether a declared type is the built-in `event`, following typedefs
    // and type parameters (IEEE 1800-2023 6.18, 15.5); an array of such a
    // type is an array of events (6.17, 7.4).
    [[nodiscard]] bool hir_type_is_event(
        const semantic::sv::TypeReference& type,
        semantic::ScopeId scope) const;
    // The same for a class property, whose type is resolved in the scope of
    // the class that declares it (IEEE 1800-2023 8.18, 6.18).
    [[nodiscard]] bool hir_class_property_is_event(
        const semantic::sv::ClassProperty& property) const;
    [[nodiscard]] frontend::SystemVerilogScalarKind
    hir_declared_type_scalar_kind(
        const semantic::sv::TypeReference& type,
        semantic::ScopeId scope) const;
    [[nodiscard]] frontend::SystemVerilogScalarKind
    hir_systemverilog_scalar_kind(
        semantic::ExpressionId expression,
        frontend::SystemVerilogScalarKind contextual_kind
        = frontend::SystemVerilogScalarKind::None) const;
    // VHDL REAL and floating types share the IEEE double representation and
    // runtime scalar operations of SystemVerilog real.
    // A VHDL name that denotes a function called without an actual
    // parameter part (IEEE 1076-2008 9.3.4).
    [[nodiscard]] bool hir_vhdl_function_name(
        semantic::ExpressionId expression) const;
    // The predefined function STD.STANDARD.NOW (IEEE 1076-2008 16.3),
    // unless a user declaration named NOW hides it.
    [[nodiscard]] bool hir_vhdl_now_expression(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_vhdl_subtype_is_real(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    [[nodiscard]] bool hir_vhdl_expression_is_real(
        semantic::ExpressionId expression) const;
    // The predefined MINIMUM and MAXIMUM of scalar values, and the array
    // reduction forms (IEEE 1076-2008 5.2.6, 5.3.2.4).
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_vhdl_real_to_string(
        semantic::ExpressionId expression);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_static_string_concatenation(
        semantic::ExpressionId expression, std::size_t expected_width);
    [[nodiscard]] std::optional<std::size_t> hir_vhdl_string_element_width(
        semantic::ExpressionId expression) const;
    struct HirVhdlCharacterElements {
        std::vector<std::string> images;
        std::size_t element_width { };
    };
    [[nodiscard]] std::optional<HirVhdlCharacterElements>
    hir_vhdl_character_enumeration_elements(
        const semantic::vhdl::TypeDefinition& array) const;
    [[nodiscard]] std::optional<std::size_t>
    hir_vhdl_qualified_enumeration_string_width(
        semantic::ExpressionId expression) const;
    // The width of T'("...") of an unconstrained one-dimensional array T
    // of CHARACTER other than STRING (IEEE 1076-2008 9.3.2, 9.3.5).
    [[nodiscard]] std::optional<std::size_t>
    hir_vhdl_qualified_character_array_literal_width(
        semantic::ExpressionId expression) const;
    // `context`: the array subtype the enclosing construct gives the literal
    // (a row of a multidimensional aggregate, 9.3.3.3), when typing stored
    // none on the literal itself.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_enumeration_string(
        semantic::ExpressionId expression, std::size_t expected_width,
        const semantic::vhdl::SubtypeIndication* context = nullptr);
    // MINIMUM(L, R) or MAXIMUM(L, R) of two STRING values (IEEE 1076-2008
    // 5.3.2.4): whether it is the maximum. The result is the chosen operand,
    // with its length and index range.
    [[nodiscard]] std::optional<bool> hir_vhdl_string_extremum(
        semantic::ExpressionId expression_id) const;
    [[nodiscard]] bool hir_vhdl_string_operands(
        const semantic::vhdl::Expression& source) const;
    struct HirVhdlMinMaxShape {
        bool maximum { };
        bool real { };
        bool array { };
        std::size_t element_width { };
        std::size_t array_width { };
        std::optional<std::int64_t> null_value;
    };
    [[nodiscard]] std::optional<HirVhdlMinMaxShape> hir_vhdl_min_max_shape(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_min_max(
        semantic::ExpressionId expression, std::size_t expected_width);
    // A call of an interface function whose actual is a predefined
    // operation: a relational operator (`cmp_fn => "="`, IEEE 1076-2019
    // 6.5.7.1, 9.2.3) or STD_LOGIC_1164 RISING_EDGE/FALLING_EDGE.
    [[nodiscard]] std::optional<std::string>
    hir_vhdl_predefined_interface_operation(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_predefined_interface_call(semantic::ExpressionId expression);
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_edge_predicate(
        semantic::ExpressionId operand, bool rising,
        const frontend::SourceSpan& span);
    enum class HirVhdlAttributeKind : std::uint8_t {
        length,
        position,
        value,
        successor,
        predecessor,
    };
    enum class HirVhdlAttributeFailure : std::uint8_t {
        none,
        array_prefix,
        array_dimension,
        array_result,
        scalar_profile,
        scalar_value,
        enumeration_profile,
        enumeration_value,
    };
    struct HirVhdlAttributeProfile {
        HirVhdlAttributeKind kind { HirVhdlAttributeKind::length };
        std::optional<semantic::ExpressionId> value;
        std::optional<std::int64_t> constant;
        std::optional<PackedLogic4> packed_constant { };
        std::optional<semantic::vhdl::SubtypeIndication> scalar_subtype { };
        std::optional<HirPackedRange> discrete_range;
        std::size_t width { };
        std::size_t value_width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        std::optional<std::int64_t> lower_bound;
        std::optional<std::int64_t> upper_bound;
        bool array_prefix { };
    };
    [[nodiscard]] std::optional<HirVhdlAttributeProfile>
    hir_vhdl_attribute_profile(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        HirVhdlAttributeFailure* failure = nullptr) const;
    enum class HirVhdlSignalAttributeKind : std::uint8_t {
        event,
        last_value,
        last_event,
        last_active,
        driving,
        driving_value,
        stable,
        quiet,
        active,
        transaction,
        delayed,
    };
    struct HirVhdlSignalAttributeProfile {
        HirVhdlSignalAttributeKind kind {
            HirVhdlSignalAttributeKind::event
        };
        // The signal S: a design signal, or a contextual program's slot
        // (REPLAN R3); a use that needs a design signal takes its identity
        // (hir_identity_signal), the attribute operations take it as is.
        runtime::simir::SignalRef signal { };
        runtime::SimulationTick duration { };
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        std::size_t storage_width { };
        frontend::ValueDomain storage_domain {
            frontend::ValueDomain::Unknown
        };
        std::optional<HirConstantSelection> selection;
        // The declaration is the resolved actual behind any signal-formal
        // alias; the process scope is inherited by deferred callable bodies.
        std::optional<semantic::DeclarationId> signal_declaration;
        std::optional<semantic::ScopeId> driving_process_scope;
        // 'EVENT of an indexed element of the signal: the element read.
        std::optional<semantic::ExpressionId> element;
        // S'STABLE(T)'EVENT/'ACTIVE or S'QUIET(T)'EVENT/'ACTIVE: the kind of
        // the implicit signal prefix whose changes are tested.
        std::optional<HirVhdlSignalAttributeKind> implicit_prefix;
        // An attribute of S'DELAYED(T): T; the attribute reads the implicit
        // signal, which has S's layout.
        std::optional<runtime::SimulationTick> delayed_prefix;
    };
    [[nodiscard]] std::optional<HirVhdlSignalAttributeProfile>
    hir_vhdl_signal_attribute_profile(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<semantic::vhdl::Direction>
    hir_vhdl_signal_formal_direction(
        semantic::ExpressionId attribute_expression) const;
    [[nodiscard]] bool is_hir_vhdl_vital_mux2(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirVhdlIntrinsicProfile>
    hir_vhdl_vital_expression_profile(
        semantic::ExpressionId expression) const;
    [[nodiscard]] HirVhdlIntrinsicAttempt
    lower_hir_vhdl_vital_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    // VitalTruthTable (TruthTable, DataIn), IEEE 1076.4-2000 :24047-24190.
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_vital_truth_table_value(
        std::optional<semantic::ExpressionId> table,
        std::optional<semantic::ExpressionId> data, bool scalar_overload,
        std::size_t expected_width, const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<SignalId>
    vhdl_implicit_signal_attribute(
        SignalId source,
        std::string_view attribute,
        runtime::SimulationTick duration,
        frontend::SourceSpan span,
        std::optional<HirConstantSelection> selection = std::nullopt);
    // The implicit signal S'DELAYED(T) (IEEE 1076-2008 16.2.3) when the
    // lowering already made it; nullopt before.
    // The storage object elaboration made for `signal` in `role` (Block
    // H2). Under FSIM_VERIFY_LOOKUP_INDEXES=1 it also finds the object by
    // `signal`'s name plus `verify_suffix`, the lookup it replaces, and
    // aborts when the two differ.
    // The record of container object `id`: the table is dense by id (no
    // search; verify mode checks the last record with that id, the search
    // it replaces).
    // A callable run on another instance (`u.t()`, `ifc.f()`, IEEE
    // 1800-2023 23.8, 25.7) is active: names denote that instance's objects.
    [[nodiscard]] bool hir_receiver_frame() const noexcept
    {
        return active_hir_callable_
            && *active_hir_callable_ < hir_callable_frames_.size()
            && !hir_callable_frames_[*active_hir_callable_]
                    .interface_receiver.empty();
    }
    [[nodiscard]] const ContainerObjectInfo* container_object_info(
        ContainerObjectId id) const;
    [[nodiscard]] std::optional<SignalId> signal_companion(SignalId signal,
        CompanionRole role, std::uint64_t parameter,
        std::uint64_t element, std::string_view verify_suffix) const;
    [[nodiscard]] std::optional<SignalId> existing_vhdl_delayed_signal(
        SignalId source, runtime::SimulationTick duration) const;
    // The implicit signal S'DELAYED(T) a name in a sensitivity set denotes
    // (IEEE 1076-2008 10.2, 11.3): S'DELAYED(T) itself, or a prefix of an
    // attribute of it (S'DELAYED(T)'EVENT); the attribute profile then.
    [[nodiscard]] std::optional<HirVhdlSignalAttributeProfile>
    hir_vhdl_delayed_sensitivity(semantic::ExpressionId expression,
        semantic::ScopeId scope) const;
    // S'STABLE(T) or S'QUIET(T) of a whole signal S as a sensitivity: the
    // attribute when `expression` is one, and the value signal a wait on it
    // waits on (created on first use; nullopt when that failed, reported).
    [[nodiscard]] std::optional<HirVhdlSignalAttributeProfile>
    hir_vhdl_implicit_state_attribute(semantic::ExpressionId expression,
        semantic::ScopeId scope) const;
    [[nodiscard]] std::optional<SignalId> vhdl_implicit_state_signal(
        const HirVhdlSignalAttributeProfile& attribute,
        frontend::SourceSpan span);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_signal_attribute(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_vital_mux2(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_attribute(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    // The STD_ULOGIC value at a position held in an integer register (U, X,
    // 0, 1, Z, W, L, H, -; IEEE 1076-2019 16.7), chosen among the nine
    // literals.
    [[nodiscard]] RegisterId lower_hir_vhdl_logic9_at_position(
        RegisterId position);
    // The value of the name of a loop parameter of an enumeration type: the
    // literal at the position its loop counter holds; none for any other
    // name.
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_loop_parameter(semantic::ExpressionId expression);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_aggregate(
        semantic::ExpressionId expression,
        std::size_t expected_width,
        const semantic::vhdl::SubtypeIndication* contextual_subtype = nullptr,
        std::size_t array_dimension_offset = 0U);
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_concat_aggregate_context(
        const semantic::vhdl::SubtypeIndication& result_context,
        semantic::ExpressionId aggregate,
        std::size_t expected_width) const;
    [[nodiscard]] std::optional<std::size_t>
    hir_vhdl_positional_aggregate_width(
        semantic::ExpressionId aggregate,
        const semantic::vhdl::SubtypeIndication& contextual_subtype,
        const semantic::vhdl::TypeDefinition* contextual_definition = nullptr) const;
    // Copies a composite value back through an aggregate of writable names,
    // the actual of individually associated out or inout subelements (IEEE
    // 1076-2008 6.5.7.1).
    [[nodiscard]] bool lower_hir_vhdl_aggregate_copy_out(
        semantic::ExpressionId aggregate,
        RegisterId source,
        const semantic::vhdl::SubtypeIndication& subtype);
    [[nodiscard]] std::optional<HirVhdlAggregateTargetSegments>
    hir_vhdl_mixed_aggregate_target_segments(
        semantic::ExpressionId aggregate,
        const semantic::vhdl::SubtypeIndication& source_subtype,
        std::size_t source_width) const;
    [[nodiscard]] bool hir_vhdl_aggregate_is_writable(
        semantic::ExpressionId aggregate) const;
    [[nodiscard]] bool can_lower_hir_expression(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::unordered_set<std::uint32_t>& visiting) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width,
        frontend::SystemVerilogScalarKind scalar_context
        = frontend::SystemVerilogScalarKind::None,
        const semantic::vhdl::SubtypeIndication* vhdl_array_context = nullptr);
    [[nodiscard]] std::optional<RegisterId> lower_hir_expression_untraced(
        semantic::ExpressionId expression,
        std::size_t expected_width,
        frontend::SystemVerilogScalarKind scalar_context,
        const semantic::vhdl::SubtypeIndication* vhdl_array_context);
    [[nodiscard]] std::optional<RegisterId> lower_hir_expression_impl(
        semantic::ExpressionId expression,
        std::size_t expected_width,
        frontend::SystemVerilogScalarKind scalar_context,
        const semantic::vhdl::SubtypeIndication* vhdl_array_context);
    // The innermost expression that failed to lower without its own
    // diagnostic while the current statement was lowered; named in the
    // statement's FSIM-ELAB-HIR-001 report.
    std::optional<std::string> hir_unlowered_expression_;
    // The `$name` of that expression when it is a system function call.
    std::optional<std::string> hir_unresolved_system_call_;
    // The first construct or step that rejected the current statement or
    // process without a diagnostic of its own; named in FSIM-ELAB-HIR-001.
    std::optional<std::string> hir_lowering_rejection_;
    // Records why lowering failed (the first reason wins) and returns false.
    bool reject_hir_lowering(std::string reason);
    // "<kind> expression '<text>' at <line>:<column>" for diagnostics.
    [[nodiscard]] std::optional<std::string> hir_expression_summary(
        semantic::ExpressionId expression) const;
    // An unsigned SystemVerilog operation zero-extends its signed
    // context-determined operands (IEEE 1800-2017 11.8.2): the next lowered
    // operand extends without sign, and an operator propagates that to its
    // own operands.
    bool hir_unsigned_extension_ = false;
    // Set while lowering an aggregate whose context is not one that fixes
    // its direction (a relational operand): a named aggregate then takes
    // its direction from the index subtype (IEEE 1076-2008 9.3.3.3).
    bool hir_vhdl_aggregate_free_direction_ { };
    bool hir_unsigned_operation_ = false;
    struct HirSynchronizationAttempt {
        bool handled { };
        bool succeeded { };
        std::optional<RegisterId> value;
    };
    struct HirNamedClassProperty {
        std::string identity;
        std::optional<semantic::DeclarationId> object;
        bool static_storage { };
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Logic4 };
        // An `event` property: it holds its event object's handle.
        bool event { };
        // The property's declared type.
        const semantic::sv::TypeReference* type { };
    };
    // What hir_mailbox_put_compatible compares of a message type's
    // equivalence class (6.22.2, 6.22.3): recorded where the class is
    // formed, never read back from its identity text.
    struct HirMailboxTypeClass {
        enum class Category : std::uint8_t {
            other,
            packed,
            real,
            enumeration,
            class_handle,
            unpacked,
            string,
        };
        Category category { Category::other };
        // A real type: shortreal rather than real or realtime.
        bool short_real { };
        // A class handle: its class specialization.
        std::optional<std::uint32_t> class_specialization { };
        // An unpacked array: whether it has one dimension, whether that is
        // a fixed-size, dynamic array or queue (no associative array) and
        // a dynamic array or queue, and its element's class digest.
        bool single_dimension { };
        bool listed { };
        bool resizable { };
        std::uint64_t element { };
    };
    // A typed mailbox's element: a string, or a packed type of `width`
    // bits (IEEE 1800-2017 15.4.9). Reports FSIM-ELAB-SVSYNC-002 with
    // `message` when the element has neither form.
    struct HirMailboxElement {
        bool string { };
        std::uint32_t width { };
        // A typeless mailbox (IEEE 1800-2023 15.4.9): each message has its
        // own type (hir_typeless_mailbox_message).
        bool dynamic { };
        // An unpacked array, structure or union element: one container
        // value per message (15.4).
        std::optional<runtime::simir::ContainerType> container { };
        // A parameterized mailbox: its element type's equivalence class
        // (6.22.2, hir_mailbox_message_of_type), 0 where unknown.
        std::uint64_t type { };
        // What put compatibility compares of that class.
        HirMailboxTypeClass type_class { };
    };
    // A message put into or taken from a typeless mailbox: its kind, width
    // and the identity of its type's equivalence class (6.22.2).
    struct HirMailboxMessage {
        bool string { };
        std::uint32_t width { };
        std::uint64_t type { };
        std::optional<runtime::simir::ContainerType> container { };
        // The equivalence class `type` digests (6.22.2), and what put
        // compatibility compares of it.
        std::string identity { };
        HirMailboxTypeClass type_class { };
    };
    [[nodiscard]] bool hir_mailbox_put_compatible(
        const HirMailboxTypeClass& element,
        const HirMailboxTypeClass& argument) const;
    [[nodiscard]] std::optional<HirMailboxMessage>
    hir_typeless_mailbox_message(semantic::ExpressionId message,
        const frontend::SourceSpan& span, bool report_unknown = true);
    [[nodiscard]] std::optional<HirMailboxMessage> hir_mailbox_message_of_type(
        std::optional<semantic::ExpressionId> message,
        const std::optional<semantic::sv::TypeReference>& declared,
        semantic::ScopeId declared_scope, std::optional<bool> sign_override,
        const frontend::SourceSpan* refusal_span);
    [[nodiscard]] bool lower_hir_mailbox_copy_out(
        semantic::ExpressionId target, RegisterId value);
    [[nodiscard]] std::optional<std::uint32_t> hir_mailbox_stream_width(
        const std::optional<runtime::simir::ContainerType>& container) const;
    [[nodiscard]] std::optional<HirMailboxElement> hir_mailbox_element(
        const semantic::sv::TypeReference* mailbox_type,
        std::string_view message, const frontend::SourceSpan& span);
    // A semaphore or mailbox method `method` of the handle in `receiver`,
    // whose declared type is `receiver_type` (IEEE 1800-2023 15.3, 15.4).
    // `type_unit` / `type_scope`: where that type is read when another
    // instance declares the handle (23.6).
    [[nodiscard]] HirSynchronizationAttempt lower_hir_synchronization_method(
        const semantic::sv::TypeReference* receiver_type, RegisterId receiver,
        support::BuiltinMethod method,
        std::span<const semantic::ExpressionId> arguments,
        const frontend::SourceSpan& span, std::size_t expected_width,
        const semantic::SpecializedHirUnit* type_unit = nullptr,
        std::optional<semantic::ScopeId> type_scope = std::nullopt);
    // The mailbox or semaphore variable the first `count` components of a
    // hierarchical name denote (23.6): its declared type, storage, and the
    // unit and scope that type is read in. None for any other object.
    struct HirHierarchicalSynchronizationReceiver {
        const semantic::sv::TypeReference* type { };
        std::optional<SignalId> storage;
        const semantic::SpecializedHirUnit* type_unit { };
        semantic::ScopeId type_scope;
        // The mailbox or semaphore type a typedef `type` names (6.18).
        std::optional<semantic::sv::TypeReference> resolved { };
        [[nodiscard]] const semantic::sv::TypeReference* reference() const
        {
            return resolved ? &*resolved : type;
        }
    };
    // The built-in mailbox or semaphore type a typedef names (`typedef
    // mailbox #(string) s_mbox;`, 6.18, 15.4.9), held in `resolved`; else
    // `type` itself.
    [[nodiscard]] const semantic::sv::TypeReference* hir_synchronization_reference(
        const semantic::sv::TypeReference* type,
        std::optional<semantic::sv::TypeReference>& resolved,
        semantic::ScopeId scope) const;
    [[nodiscard]] std::optional<HirHierarchicalSynchronizationReceiver>
    hir_hierarchical_synchronization_receiver(
        const semantic::sv::HierarchicalName& recorded,
        std::size_t count) const;
    // A task call `u.mb.put(x);` of a mailbox or semaphore method through
    // a hierarchical name (15.3, 15.4, 23.6): none when the call is not
    // one; else whether it lowered.
    [[nodiscard]] std::optional<bool>
    lower_hir_hierarchical_synchronization_task(
        const semantic::sv::Statement& input,
        const frontend::SourceSpan& span);
    [[nodiscard]] HirSynchronizationAttempt
    lower_hir_synchronization_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width,
        const semantic::sv::TypeReference* expected_type = nullptr);
    [[nodiscard]] std::optional<runtime::SystemVerilogMathFunction>
    hir_systemverilog_math_function(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_systemverilog_math_call(
        semantic::ExpressionId expression);
    // The native name of the IEEE.MATH_REAL function (IEEE 1076.2) a VHDL
    // call's selected callee is, when its operand count fits that function.
    [[nodiscard]] std::optional<semantic::VhdlNativeName>
    hir_vhdl_math_real_function(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_math_real_call(
        semantic::ExpressionId expression);
    // A floating value converted to an integer type of `width` bits.
    [[nodiscard]] RegisterId lower_hir_vhdl_real_to_integer(RegisterId value,
        std::size_t width,
        const std::optional<semantic::vhdl::SubtypeIndication>& target);
    // The elements of an array of an integer or a floating type, declared
    // or STANDARD's INTEGER_VECTOR and REAL_VECTOR; the subtype is a
    // declared array's.
    struct HirVhdlNumericElement {
        bool real { };
        std::size_t width { };
        std::optional<semantic::vhdl::SubtypeIndication> subtype;
        std::size_t rank { 1U };
    };
    [[nodiscard]] std::optional<HirVhdlNumericElement>
    hir_vhdl_numeric_array_element(
        const semantic::vhdl::SubtypeIndication& array,
        semantic::ScopeId scope) const;
    // The subtype of a conversion's operand; a nested conversion to an array
    // type of STANDARD has that type's mark (9.3.6).
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_conversion_operand_subtype(semantic::ExpressionId operand) const;
    // The width of an operand converted to `target`: elements of an integer
    // and a floating type differ in size, and the result has the operand's
    // element count (9.3.6).
    [[nodiscard]] std::size_t hir_vhdl_converted_array_width(
        std::size_t operand_width, semantic::ExpressionId operand,
        const semantic::vhdl::SubtypeIndication& target,
        semantic::ScopeId scope) const;
    // `T(x)` for array types whose elements are integer and floating: each
    // element converts in place (IEEE 1076-2008 9.3.6).
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_numeric_array_conversion(semantic::ExpressionId operand,
        const HirVhdlNumericElement& target_element,
        const HirVhdlNumericElement& operand_element,
        std::size_t target_width);
    // A value of a closely related type in the target type: record
    // elements match by name and convert one by one, recursively (IEEE
    // 1076-2019 9.3.6).
    [[nodiscard]] std::optional<RegisterId>
    convert_hir_vhdl_closely_related_value(RegisterId value,
        const semantic::vhdl::SubtypeIndication& operand,
        const semantic::vhdl::SubtypeIndication& target);
    // IEEE.MATH_REAL.UNIFORM (IEEE 1076.2-1996): the procedure call's
    // outcome when it names that procedure, nullopt otherwise.
    [[nodiscard]] std::optional<bool> lower_hir_vhdl_math_real_uniform(
        semantic::StatementId statement);
    // The unit whose timescale governs a SystemVerilog scope: a package or
    // $unit subroutine keeps its declaring unit's time unit (IEEE 1800-2017
    // 3.14.2), anything else uses the unit being lowered.
    [[nodiscard]] const semantic::sv::Unit* hir_time_scope_unit(
        semantic::ScopeId scope) const;
    [[nodiscard]] bool is_hir_systemverilog_file_call(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_systemverilog_file_call(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] bool is_hir_systemverilog_coverage_call(
        semantic::ExpressionId expression) const;
    // A covergroup instance option read or assignment (IEEE 1800-2023
    // 19.7): the instance's runtime identity (the marker payload), the item
    // and the option (its two literal operands).
    struct HirCoverageOption {
        std::string identity;
        std::uint32_t item { };
        support::CoverageOption option { support::CoverageOption::weight };
    };
    [[nodiscard]] std::optional<HirCoverageOption> hir_coverage_option(
        const std::string& identity,
        std::optional<semantic::DeclarationId> variable,
        std::span<const semantic::ExpressionId> operands) const;
    // The option an sv_coverage_option read `expression` is of.
    [[nodiscard]] std::optional<HirCoverageOption> hir_coverage_option_read(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_systemverilog_coverage_call(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] bool hir_systemverilog_own_element_member(
        semantic::ExpressionId expression_id) const;
    [[nodiscard]] std::optional<bool> hir_systemverilog_packed_element_signed(
        semantic::ExpressionId expression_id) const;
    [[nodiscard]] bool hir_systemverilog_type_signed(
        const semantic::sv::TypeReference& type,
        std::optional<semantic::ScopeId> use_scope = std::nullopt) const;
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>>
    hir_systemverilog_parameter_member_slice(
        semantic::ExpressionId parameter, std::string_view path) const;
    // The same by the member components analysis recorded (Expression::
    // item_member; gate BE H6), each member found by its symbol.
    [[nodiscard]] std::optional<std::pair<std::size_t, std::size_t>>
    hir_systemverilog_parameter_member_slice(semantic::ExpressionId parameter,
        std::span<const semantic::sv::HierarchicalComponent> members) const;
    // The members the name `expression` selects of the item `item` it
    // names (`P.m.n`: m, n; IEEE 1800-2023 7.2): empty for the item itself,
    // none for a name that selects from another item or is hierarchical
    // (Expression::item_member, by symbol; gate BE H6).
    [[nodiscard]] std::optional<
        std::span<const semantic::sv::HierarchicalComponent>>
    hir_systemverilog_item_members(semantic::ExpressionId expression,
        const semantic::sv::Declaration& item) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_systemverilog_parameter_pattern(
        semantic::ExpressionId parameter, semantic::ExpressionId value);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_systemverilog_packed_array_pattern(
        semantic::ExpressionId expression,
        const semantic::sv::TypeReference& type, std::size_t expected_width);
    [[nodiscard]] std::optional<RegisterId>
    // `unpacked_image` lays an unpacked structure out as packed, as a
    // tagged union's payload is (IEEE 1800-2023 7.3.2). A pattern that names
    // its type has that type's layout, converted to `type`; `own_type` says
    // `type` is that type.
    lower_hir_systemverilog_packed_pattern(
        semantic::ExpressionId expression,
        const semantic::sv::TypeReference& type,
        std::size_t expected_width, bool unpacked_image = false,
        bool own_type = false);
    [[nodiscard]] bool lower_hir_systemverilog_file_statement(
        semantic::StatementId statement);
    [[nodiscard]] bool is_hir_vhdl_file_call(
        semantic::ExpressionId expression) const;
    // The width and domain of a file call's result: BOOLEAN for ENDFILE
    // and FILE_CANSEEK, an enumeration for FILE_OPEN, FILE_STATE and
    // FILE_MODE, INTEGER otherwise (IEEE 1076-2019 5.5.2).
    [[nodiscard]] std::pair<std::size_t, frontend::ValueDomain>
    hir_vhdl_file_call_type(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<std::uint64_t>
    hir_vhdl_standard_enumeration_literal(
        semantic::ExpressionId expression) const;
    // The position of a STD.REFLECTION TYPE_CLASS literal (CLASS_ARRAY and
    // so on) that names no user declaration (IEEE 1076-2019 16.12.2).
    [[nodiscard]] std::optional<std::uint64_t>
    hir_vhdl_reflection_class_literal(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_file_call(
        semantic::ExpressionId expression);
    // The mode string register FILE_OPEN opens with for open kind `kind`
    // (READ_MODE when absent; IEEE 1076-2019 5.5.2, 16.3): a static kind
    // loads its mode; any other kind (a formal of a body lowered without
    // its actuals' values, 9.4.3) selects it by the kind's position when the
    // call executes. Nullopt (diagnosed by the caller) for a static kind
    // that is no FILE_OPEN_KIND position or an expression that fails to
    // lower.
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_vhdl_file_open_mode(
        std::optional<semantic::ExpressionId> kind);
    // A FILE_SEEK, FILE_TRUNCATE, FILE_POSITION or other VHDL-2019 file
    // operation on the file object held in `file`, as a 32-bit result; a
    // missing amount is 0 and a missing origin FILE_ORIGIN_BEGIN (IEEE
    // 1076-2019 5.5.2).
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_file_position(
        runtime::simir::FilePositionKind kind, RegisterId file,
        semantic::ExpressionId file_expression,
        std::optional<semantic::ExpressionId> amount,
        std::optional<semantic::ExpressionId> origin);
    [[nodiscard]] bool is_hir_vhdl_file_statement(
        semantic::StatementId statement) const;
    [[nodiscard]] bool lower_hir_vhdl_file_statement(
        semantic::StatementId statement);
    [[nodiscard]] bool is_hir_vhdl_vital_delay_call(
        semantic::StatementId statement) const;
    [[nodiscard]] bool lower_hir_vhdl_vital_delay_call(
        semantic::StatementId statement);
    [[nodiscard]] bool is_hir_vhdl_vital_state_table_call(
        semantic::StatementId statement) const;
    [[nodiscard]] bool lower_hir_vhdl_vital_state_table_call(
        semantic::StatementId statement);
    [[nodiscard]] bool is_hir_vhdl_vital_timing_call(
        semantic::StatementId statement) const;
    [[nodiscard]] bool lower_hir_vhdl_vital_timing_call(
        semantic::StatementId statement);
    [[nodiscard]] bool is_hir_vhdl_vital_memory_expression(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_vital_memory_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] bool is_hir_vhdl_environment_expression(
        semantic::ExpressionId expression) const;
    // A STD.ENV status literal compared with a status-returning STD.ENV
    // function call (`dir_createdir(p) = STATUS_ITEM_EXISTS`).
    [[nodiscard]] std::optional<std::uint64_t>
    hir_vhdl_environment_call_status_literal(
        semantic::ExpressionId literal,
        semantic::ExpressionId call) const;
    [[nodiscard]] bool is_hir_vhdl_environment_status_literal(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<std::uint64_t>
    hir_vhdl_environment_status_literal(
        semantic::ExpressionId expression,
        const semantic::vhdl::SubtypeIndication& context) const;
    [[nodiscard]] bool is_hir_vhdl_environment_directory(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] runtime::simir::ContainerType
    hir_vhdl_environment_directory_container_type() const;
    [[nodiscard]] bool is_hir_vhdl_environment_call_path(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] runtime::simir::ContainerType
    hir_vhdl_environment_call_path_container_type() const;
    [[nodiscard]] std::optional<ContainerRegisterId>
    lower_hir_vhdl_environment_call_path_container_expression(
        semantic::ExpressionId expression);
    struct HirVhdlCallPathMemberSelection {
        semantic::DeclarationId call_path;
        semantic::ExpressionId index;
        std::uint32_t member { };
    };
    [[nodiscard]] std::optional<HirVhdlCallPathMemberSelection>
    hir_vhdl_environment_call_path_member_selection(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_environment_call_path_string_selection(
        semantic::ExpressionId expression);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_environment_call_path_scalar_selection(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] bool is_hir_vhdl_environment_call_path_assignment(
        semantic::StatementId statement) const;
    [[nodiscard]] bool lower_hir_vhdl_environment_call_path_assignment(
        semantic::StatementId statement);
    struct HirVhdlDirectoryStringSelection {
        semantic::DeclarationId directory;
        std::optional<semantic::ExpressionId> index;
    };
    [[nodiscard]] std::optional<HirVhdlDirectoryStringSelection>
    hir_vhdl_environment_directory_string_selection(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_vhdl_environment_directory_member(
        semantic::ExpressionId name, std::string_view suffix) const;
    // A STD.ENV array value indexed upwards from 0: its container and the
    // number of container elements stored before index 0.
    struct HirVhdlEnvironmentVector {
        ContainerRegisterId container;
        std::uint32_t skipped { };
    };
    [[nodiscard]] std::optional<HirVhdlEnvironmentVector>
    lower_hir_vhdl_environment_vector(semantic::ExpressionId expression);
    [[nodiscard]] RegisterId lower_hir_vhdl_environment_vector_attribute(
        const HirVhdlEnvironmentVector& vector, std::string_view attribute,
        std::size_t width);
    [[nodiscard]] bool is_hir_vhdl_environment_directory_statement(
        semantic::StatementId statement) const;
    [[nodiscard]] bool lower_hir_vhdl_environment_directory_statement(
        semantic::StatementId statement);
    [[nodiscard]] std::optional<frontend::VhdlSimulatorApi>
    hir_vhdl_assert_expression_api(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool is_hir_vhdl_assert_statement(
        semantic::StatementId statement) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_assert_level(semantic::ExpressionId expression);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_assert_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_assert_string_expression(
        semantic::ExpressionId expression);
    [[nodiscard]] bool lower_hir_vhdl_assert_statement(
        semantic::StatementId statement);
    [[nodiscard]] bool hir_vhdl_time_record_expression(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_environment_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_environment_string_expression(
        semantic::ExpressionId expression);
    // The mirror a reflection method call applies to: `object`, or what the
    // methods its name calls on the way return (served_receiver_methods).
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_reflection_receiver(
        const semantic::vhdl::Expression& source, RegisterId object);
    [[nodiscard]] bool is_hir_vhdl_reflection_expression(
        semantic::ExpressionId expression) const;
    // A mirror's method whose result is of type TYPE_CLASS (IEEE 1076-2019
    // 16.12), held as its position.
    [[nodiscard]] bool is_hir_vhdl_reflection_class_expression(
        semantic::ExpressionId expression) const;
    // A mirror method returning BOOLEAN (ASCENDING, IS_NULL).
    [[nodiscard]] bool is_hir_vhdl_reflection_boolean_expression(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool is_hir_vhdl_reflection_string_expression(
        semantic::ExpressionId expression) const;
    // `rs.simple_name(1)` that typing read as the element of the STRING a
    // parameterless mirror method returns (8.4, 4.2.2.1; 2019 16.12): a
    // CHARACTER.
    [[nodiscard]] bool is_hir_vhdl_reflection_string_element(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_reflection_string_element(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    // A mirror method returning INTEGER, INDEX, NATURAL or DIMENSION
    // (false) or REAL (true).
    [[nodiscard]] std::optional<bool> hir_vhdl_reflection_numeric_result(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_reflection_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_reflection_string_expression(
        semantic::ExpressionId expression);
    // The image (16.2.2, 5.7) of a value whose stored type is an
    // enumeration type of STD.REFLECTION (TYPE_CLASS; 2019 16.12): its
    // literal; none for a value of any other type.
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_reflection_image(
        semantic::ExpressionId value, bool image_quotes);
    [[nodiscard]] bool is_hir_vhdl_access_expression(
        semantic::ExpressionId expression) const;
    // The predefined "=" / "/=" of STD.TEXTIO.LINE on two access values
    // (IEEE 1076-2008 9.2.3): compared as handles, not as strings.
    [[nodiscard]] bool hir_vhdl_line_access_equality(
        const semantic::vhdl::Expression& source) const;
    // Loads the heaps of the access types of the shared variables this
    // process sees; stores and reloads them around a suspension.
    void load_hir_vhdl_shared_access_heaps();
    void store_hir_vhdl_shared_access_heaps();
    void reload_hir_vhdl_shared_access_heaps();
    // The heap of an access type whose values the private variables of a
    // protected object hold, directly, as elements or through designated
    // objects (IEEE 1076-2008 5.6.2): its design storage, one per access
    // type and owner of the object, is loaded where a method of the
    // object starts and stored where the method ends or calls another
    // subprogram, as the private variables are; every process running a
    // method designates the same objects.
    struct HirVhdlProtectedHeap {
        std::uint32_t type { };
        ContainerObjectId objects { };
        ContainerObjectId handles { };
    };
    std::vector<HirVhdlProtectedHeap> hir_vhdl_protected_heaps_;
    void load_hir_vhdl_protected_heaps(
        std::span<const HirVhdlProtectedMember> members);
    // The access types whose heaps the private variables of the object
    // `members` names reach (load_hir_vhdl_protected_heaps).
    [[nodiscard]] std::vector<std::pair<const semantic::vhdl::TypeDefinition*,
        frontend::SourceSpan>>
    hir_vhdl_protected_heap_types(
        std::span<const HirVhdlProtectedMember> members);
    // The design storage of the heap of access type `type` (its objects, or
    // its issued handles) of the protected objects the owner of `anchor`
    // holds, created with `container_type` when absent; find_ only finds.
    ContainerObjectId hir_vhdl_protected_heap_storage(ContainerObjectId anchor,
        std::uint32_t type, bool handles, const ContainerType& container_type,
        const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<ContainerObjectId>
    find_hir_vhdl_protected_heap_storage(ContainerObjectId anchor,
        std::uint32_t type, bool handles) const;
    void flush_hir_vhdl_protected_heaps();
    void reload_hir_vhdl_protected_heaps(
        std::span<const std::uint32_t> returned = { });
    [[nodiscard]] bool hir_vhdl_shared_access_heaps_active() const;
    [[nodiscard]] HirVhdlAccessHeap* hir_vhdl_access_heap(
        const semantic::vhdl::TypeDefinition& type,
        const frontend::SourceSpan& span,
        const semantic::vhdl::SubtypeIndication* access_subtype = nullptr,
        std::optional<semantic::ExpressionId> initializer = std::nullopt,
        std::span<const semantic::vhdl::RangeConstraint>
            allocator_constraints = {});
    // Issues a fresh handle of `heap` within its live-object limit and
    // stores the new object's value through `store(handle)`.
    [[nodiscard]] RegisterId issue_hir_vhdl_access_handle(
        const HirVhdlAccessHeap& heap, const frontend::SourceSpan& span,
        const std::function<void(RegisterId)>& store);
    // Fails at run time unless `handle` names a live object of `heap`
    // (IEEE 1076-2008 8.3: a dereference of null is an error).
    void emit_hir_vhdl_access_live_check(const HirVhdlAccessHeap& heap,
        RegisterId handle, const frontend::SourceSpan& span);
    // Fails at run time unless the access value `handle`, assigned to or
    // initializing an object of `access_subtype`, belongs to that subtype:
    // it is null or its designated object has the subtype's index range in
    // each constrained dimension (IEEE 1076-2008 5.4.1, 5.3.2.2).
    void emit_hir_vhdl_access_subtype_check(
        const semantic::vhdl::SubtypeIndication& access_subtype,
        RegisterId handle, const frontend::SourceSpan& span);
    [[nodiscard]] const semantic::vhdl::TypeDefinition*
    hir_vhdl_access_type_definition(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // A whole-range slice `p(p'range)` of an access-to-STRING value `p`:
    // the access value, whose designated string the slice denotes.
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_vhdl_access_string_whole_slice(
        semantic::ExpressionId expression) const;
    // The effective subtype an access subtype designates.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_designated_subtype(
        const semantic::vhdl::SubtypeIndication& access_subtype) const;
    // An access type's designated subtype with its heap's object shape.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_access_shape_subtype(
        const semantic::vhdl::TypeDefinition& type) const;
    // The STRING object an access value designates.
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_access_string_handle(
        semantic::ExpressionId prefix, const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_access_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width,
        const semantic::vhdl::SubtypeIndication* expected_access_subtype
        = nullptr,
        bool implicit_dereference = false);
    // The default value (IEEE 1076-2019 6.4.2.3) of a designated subtype
    // with std_ulogic subelements, as nine values: 'U' for each std_ulogic
    // subelement without a range of its own, each other subelement's
    // leftmost value.
    [[nodiscard]] std::optional<PackedLogic4> hir_vhdl_logic9_default_value(
        const semantic::vhdl::SubtypeIndication& subtype, std::size_t width,
        std::size_t depth = 0U) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_access_object(
        RegisterId handle,
        const semantic::vhdl::SubtypeIndication& access_subtype,
        const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_access_string_object(
        semantic::ExpressionId dereference);
    [[nodiscard]] bool is_hir_vhdl_access_deallocation(
        semantic::StatementId statement) const;
    [[nodiscard]] bool lower_hir_vhdl_access_deallocation(
        semantic::StatementId statement);
    [[nodiscard]] bool is_hir_vhdl_access_assignment(
        semantic::StatementId statement) const;
    // The value of an object written through an access value, or of a part
    // of one, read for an update: `commit` stores an updated value back
    // (into the heap object, or into the enclosing part).
    struct HirVhdlAccessWriteBase {
        RegisterId value { };
        std::size_t width { };
        semantic::vhdl::SubtypeIndication subtype;
        // Empty for a variable held in the register `value` itself.
        std::function<bool(RegisterId)> commit;
    };
    // Stores the object's updated value.
    [[nodiscard]] bool commit_hir_vhdl_access_base(
        const HirVhdlAccessWriteBase& base, RegisterId updated);
    // A part of such a value: `width` bits at `offset`, or at `dynamic`
    // when an index or slice bound is a run-time value.
    struct HirVhdlAccessWritePart {
        HirVhdlAccessWriteBase base;
        std::size_t offset { };
        std::optional<runtime::simir::DynamicPartIndex> dynamic;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        semantic::vhdl::SubtypeIndication subtype;
    };
    // The object the access value `handle` of `access_subtype` designates,
    // read for an update (IEEE 1076-2008 8.3).
    [[nodiscard]] std::optional<HirVhdlAccessWriteBase>
    open_hir_vhdl_access_write_object(
        const semantic::vhdl::SubtypeIndication& access_subtype,
        RegisterId handle, const frontend::SourceSpan& span);
    // The value of the name `prefix`: the object a dereference denotes, or
    // a part of one read for an update.
    [[nodiscard]] std::optional<HirVhdlAccessWriteBase>
    open_hir_vhdl_access_write_base(semantic::ExpressionId prefix,
        const frontend::SourceSpan& span, std::size_t depth);
    // An element of an array with run-time bounds (`p(i)`, 8.4) read for an
    // update, written back into its element by the commit; nullopt when
    // `prefix` is no such element.
    [[nodiscard]] std::optional<HirVhdlAccessWriteBase>
    open_hir_vhdl_shaped_element_write_base(semantic::ExpressionId prefix,
        const frontend::SourceSpan& span);
    // `p(l to r) := v`, a slice of run-time length of a part of an element
    // of an array with run-time bounds or of a designated object (8.5):
    // the prefix is read for an update, the lengths checked, and the
    // elements replaced by position (10.6.2.1).
    // `part(slice) := value` through a shaped copy of the part: a slice by
    // another object's range, or a value that takes the slice's range.
    [[nodiscard]] bool lower_hir_vhdl_part_slice_assignment(
        semantic::ExpressionId target, semantic::ExpressionId value,
        const frontend::SourceSpan& span);
    [[nodiscard]] bool lower_hir_vhdl_access_runtime_slice_assignment(
        semantic::ExpressionId target, semantic::ExpressionId value,
        const frontend::SourceSpan& span);
    // The characters of the STRING held as `text`, by position, into
    // `target`, a slice of run-time bounds of the packed STRING value
    // `destination`, after the lengths are checked (10.6.2.1).
    [[nodiscard]] bool lower_hir_vhdl_text_into_runtime_slice(
        RegisterId destination, std::size_t destination_width,
        const HirVhdlRuntimeSlice& target, StringRegisterId text,
        const frontend::SourceSpan& span);
    // The part of a designated object the name `target` (an indexed name,
    // a slice name or a selected element, at any depth, IEEE 1076-2008 8.4,
    // 8.5, 8.3) denotes, by the selection model of reads.
    [[nodiscard]] std::optional<HirVhdlAccessWritePart>
    locate_hir_vhdl_access_write_part(semantic::ExpressionId target,
        const frontend::SourceSpan& span, std::size_t depth);
    [[nodiscard]] bool write_hir_vhdl_access_part(
        const HirVhdlAccessWritePart& part, RegisterId value);
    // `value` written to `target`, a part of an object an access value
    // designates (`p.next`, `p.a(i)`, an element of a shaped record, IEEE
    // 1076-2008 8.3, 8.4, 5.3.3): the copy-out of an out or inout actual
    // (6.5.7.1). nullopt when the target is no such part.
    [[nodiscard]] std::optional<bool> write_hir_vhdl_designated_part(
        semantic::ExpressionId target, RegisterId value);
    // `value`, in the width and domain of the part, written to `located`.
    [[nodiscard]] bool write_hir_vhdl_located_part(semantic::ExpressionId target,
        const HirVhdlAccessWritePart& located, RegisterId value);
    // Whether `target` is an element, a row, a slice, or a part of an
    // element at any depth, of an array whose bounds only run time gives
    // (8.3-8.5), and `value` written to it: the copy-out of an out or inout
    // actual (6.5.7.1), the value a TEXTIO READ leaves (16.4). nullopt when
    // it is no such part.
    // `p[i]`, an element of a multidimensional packed array (IEEE 1800-2017
    // 7.4.5).
    [[nodiscard]] bool hir_sv_packed_array_element(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_vhdl_shaped_part(semantic::ExpressionId target) const;
    // Whether `target` names a part of a local variable below a record
    // element of an array element (`v(i).r(j).f`, `v(1).b(2 downto 1)`).
    [[nodiscard]] bool hir_vhdl_nested_local_part(semantic::ExpressionId target) const;
    // The variable `declaration` itself, held in a register of its frame.
    [[nodiscard]] std::optional<HirVhdlAccessWriteBase>
    open_hir_vhdl_local_object(semantic::DeclarationId declaration) const;
    [[nodiscard]] std::optional<bool> write_hir_vhdl_shaped_part(
        semantic::ExpressionId target, RegisterId value);
    // A variable assignment to a part of an object an access value
    // designates (`p(i) := v`, `p(1 to 2) := a`, `q.a(1) := b`,
    // `q(0).f := c`, 10.6.2.1): nullopt when the target is not such a part.
    [[nodiscard]] std::optional<bool> lower_hir_vhdl_access_part_assignment(
        semantic::ExpressionId target, semantic::ExpressionId value);
    [[nodiscard]] bool lower_hir_vhdl_access_assignment(
        semantic::StatementId statement);
    [[nodiscard]] bool reject_hir_vhdl_access_signal_escape(
        semantic::StatementId statement);
    void emit_hir_vhdl_access_reclamation(
        const semantic::vhdl::TypeDefinition& type,
        const HirVhdlAccessHeap& heap,
        RegisterId candidate);
    [[nodiscard]] bool is_hir_vhdl_physical_expression(
        semantic::ExpressionId expression) const;
    struct HirVhdlPhysicalUnit {
        std::size_t width { };
        std::int64_t scale { };
    };
    // The unit `unit_name` of the physical literal `literal` (or unit name
    // used as a value) by what typing stored on it (5.2.4, 12.5): its type
    // and declared unit, or the STANDARD TIME row. None when nothing fits.
    [[nodiscard]] std::optional<HirVhdlPhysicalUnit> hir_vhdl_stored_physical_unit(
        const semantic::vhdl::Expression& literal,
        std::string_view unit_name,
        std::size_t expected_width) const;
    [[nodiscard]] std::optional<std::string> hir_vhdl_physical_unit_name(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_physical_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    struct HirLetBinding {
        std::string name;
        semantic::ExpressionId actual;
    };
    // A let expansion with its formals' actuals; or, with no declaration,
    // the context an actual is lowered in: the actual belongs to the let
    // expression's own context (IEEE 1800-2023 11.12), so the frames from
    // `resume` on (the expansion that bound it and those above) are hidden
    // while it is lowered.
    struct HirLetFrame {
        const semantic::sv::LetDeclaration* declaration { };
        std::vector<HirLetBinding> bindings;
        std::size_t resume { };
    };
    // The actual bound to a formal name, with its context: while the object
    // lives, the frames of the expansion that bound it are hidden.
    class HirLetActual {
    public:
        HirLetActual() = default;
        HirLetActual(std::vector<HirLetFrame>& frames,
            const semantic::ExpressionId actual, const std::size_t resume)
            : frames_(&frames), actual_(actual)
        {
            frames.push_back(HirLetFrame { nullptr, { }, resume });
        }
        HirLetActual(const HirLetActual&) = delete;
        HirLetActual& operator=(const HirLetActual&) = delete;
        HirLetActual(HirLetActual&&) = delete;
        HirLetActual& operator=(HirLetActual&&) = delete;
        ~HirLetActual()
        {
            if (frames_ != nullptr) {
                frames_->pop_back();
            }
        }
        explicit operator bool() const noexcept { return frames_ != nullptr; }
        [[nodiscard]] semantic::ExpressionId operator*() const noexcept
        {
            return actual_;
        }

    private:
        std::vector<HirLetFrame>* frames_ { };
        semantic::ExpressionId actual_;
    };
    [[nodiscard]] HirLetActual hir_let_actual(
        semantic::ExpressionId expression) const;
    [[nodiscard]] const semantic::sv::LetDeclaration*
    hir_let_declaration(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<std::vector<HirLetBinding>>
    bind_hir_let_actuals(
        semantic::ExpressionId expression,
        const semantic::sv::LetDeclaration& declaration) const;
    [[nodiscard]] bool push_hir_let_frame(
        semantic::ExpressionId expression,
        const semantic::sv::LetDeclaration& declaration) const;
    [[nodiscard]] bool hir_expression_is_string(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // A string, or an integral value read as one: a plusarg string or a
    // run-time format (IEEE 1800-2017 21.3.3, 21.6).
    [[nodiscard]] bool hir_text_operand(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<std::size_t>
    hir_vhdl_predefined_string_concat_length(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        bool* predefined_operator = nullptr,
        bool compute_length = true) const;
    /// Check operator eligibility without deriving a static result length.
    [[nodiscard]] bool hir_vhdl_is_predefined_string_concat(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // Reports FSIM-ELAB-VHENUM-004 for the first literal within the
    // expression that resolution found to fit more than one overload of
    // its call (IEEE 1076-2019 12.5); false when there is none.
    [[nodiscard]] bool report_hir_vhdl_ambiguous_literal_within(
        semantic::ExpressionId expression);
    [[nodiscard]] bool can_lower_hir_string_expression(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        const semantic::vhdl::SubtypeIndication* contextual_subtype
            = nullptr) const;
    enum class HirStringFormatStatus : std::uint8_t {
        not_applicable,
        valid,
        invalid,
    };
    [[nodiscard]] HirStringFormatStatus
    hir_string_format_expression_status(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] HirStringFormatStatus hir_string_format_task_status(
        semantic::StatementId statement,
        semantic::ScopeId process_scope) const;
    // A format operand known only at run time and its value arguments
    // (IEEE 1800-2017 21.3.3).
    [[nodiscard]] HirStringFormatStatus hir_runtime_format_status(
        std::span<const semantic::ExpressionId> arguments,
        semantic::ScopeId process_scope) const;
    // The `width`-bit `selection` of `value`; fails when the selection is
    // not `width` bits or leaves the register.
    [[nodiscard]] std::optional<RegisterId> lower_hir_selection_extract(
        RegisterId value, const HirConstantSelection& selection,
        std::size_t width, frontend::ValueDomain domain);
    // Whether `value` is a slice of a named array whose constant bounds are
    // a null range inside the prefix's index range, in its direction; only
    // such bounds, never a missing width, prove a zero-element segment.
    // `prefix_matches` checks the prefix's type.
    [[nodiscard]] bool hir_vhdl_proven_null_slice(semantic::ExpressionId value,
        semantic::ScopeId fallback_scope,
        const std::function<bool(semantic::ExpressionId)>& prefix_matches)
        const;
    // A string holding the `width / 8` CHARACTER bytes of `packed`, most
    // significant first, with no display-format NUL substitution.
    [[nodiscard]] StringRegisterId lower_hir_packed_characters_to_string(
        RegisterId packed, std::size_t width);
    // The text of one element of a predefined STRING concatenation or
    // positional aggregate: a STRING operand, or one CHARACTER (IEEE
    // 1076-2008 9.2.5, 9.3.3.3).
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_string_piece(semantic::ExpressionId operand,
        const semantic::vhdl::SubtypeIndication* string_context);
    // Unpacks a bit queue into the operands of a stream target, reversing
    // `<<` slices first (IEEE 1800-2017 11.4.14.3).
    [[nodiscard]] bool lower_hir_sv_stream_target_bits(
        semantic::ExpressionId target, ContainerRegisterId bits);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_string_expression(
        semantic::ExpressionId expression,
        const semantic::vhdl::SubtypeIndication* contextual_subtype = nullptr);
    // Whether `subtype` is STD.TEXTIO.LINE, held as its STRING (16.4).
    [[nodiscard]] bool hir_vhdl_textio_line_subtype(
        const semantic::vhdl::SubtypeIndication& subtype,
        semantic::ScopeId use_scope) const;
    // The STRING a LINE value `null`, `new string'(s)` or `new string(l to
    // r)` designates (IEEE 1076-2008 9.3.7); nullopt for another value.
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_vhdl_line_value(
        semantic::ExpressionId expression);
    // The STRING subtype the type mark of a qualified allocator `new T'(v)`
    // denotes, the context of its operand v (IEEE 1076-2019 9.3.5, 9.3.7);
    // none for another allocator.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_qualified_allocator_string_subtype(
        semantic::ExpressionId expression) const;
    // The index range of `new string(l to r)`: its bounds when they are
    // static, their expressions otherwise (IEEE 1076-2019 9.3.7).
    [[nodiscard]] std::optional<semantic::vhdl::RangeConstraint>
    hir_vhdl_line_allocator_range(semantic::ExpressionId expression) const;
    // A STRING aggregate of named CHARACTER associations whose choices are
    // static values or ranges, or of one range choice with run-time bounds
    // (IEEE 1076-2019 9.3.3.3): lower_hir_string_expression builds it in an
    // unconstrained STRING context.
    [[nodiscard]] bool hir_vhdl_named_character_string_aggregate(
        const semantic::vhdl::Expression& aggregate) const;
    // A discrete range choice or index constraint `l to r` / `l downto r`:
    // its bounds when they are static, their expressions otherwise.
    [[nodiscard]] std::optional<semantic::vhdl::RangeConstraint>
    hir_vhdl_range_choice(semantic::ExpressionId choice) const;
    // The length of an index range whose bounds are known only at run time
    // (IEEE 1076-2019 5.3.2.2), a 32-bit integer (the STRING fill's count
    // operand): zero for a null range, and -1, which the fill refuses,
    // beyond a 32-bit count. With
    // `minimum_bound`, a run-time bound of a non-null range below it fails
    // the run at `span`: STRING is indexed by POSITIVE (16.3, 5.3.2.2).
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_range_length(
        const semantic::vhdl::RangeConstraint& range,
        std::optional<std::int64_t> minimum_bound = std::nullopt,
        const frontend::SourceSpan* span = nullptr);
    // A string operand, or a packed one's bytes with zero bytes dropped
    // (IEEE 1800-2017 6.16, 6.24.1).
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_text_value(
        semantic::ExpressionId operand);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_string_format_expression(
        semantic::ExpressionId expression);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_formatted_string(
        std::span<const semantic::ExpressionId> arguments,
        std::optional<frontend::OutputFormat> default_format);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_runtime_formatted_string(
        std::span<const semantic::ExpressionId> arguments);
    [[nodiscard]] bool lower_hir_string_format_task(
        semantic::StatementId statement);
    [[nodiscard]] bool lower_hir_statements(
        std::span<const semantic::StatementId> statements);
    [[nodiscard]] bool lower_hir_statement(
        semantic::StatementId statement);
    // The PSL sampling statement of a synthesized sampling process and the
    // PSL built-in function calls of its leaves (gate BD2 F-K-V123, IEEE
    // 1850-2010 5.2.3, 5.3; lowerer_hir_process.cpp). The queries answer
    // nothing (outer nullopt) for any other node.
    [[nodiscard]] bool lower_hir_vhdl_psl_sample(semantic::StatementId statement,
        const std::function<std::optional<RegisterId>(semantic::ExpressionId)>&
            lower_condition);
    [[nodiscard]] std::optional<support::ExpressionMarker>
    hir_vhdl_psl_builtin_marker(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_psl_builtin(
        semantic::ExpressionId expression, std::size_t expected_width);
    [[nodiscard]] std::optional<std::optional<frontend::ValueDomain>>
    hir_vhdl_psl_builtin_domain(semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<std::optional<std::size_t>>
    hir_vhdl_psl_builtin_width(semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] std::optional<bool> hir_vhdl_psl_builtin_signed(
        semantic::ExpressionId expression) const;
    void emit_deferred_assertion_action_handoff();
    /// Emits `operation`, an effect of a deferred assertion action (a
    /// display, a report, a file write).  While the action's handoff to
    /// its region is still open, the operation is held back and placed
    /// after the handoff by finish_deferred_assertion_action_handoff, so
    /// that every by-value argument of the action has been evaluated by
    /// the process before the handoff (IEEE 1800-2023 16.4).
    void emit_deferred_assertion_action_effect(
        runtime::simir::Operation operation);
    /// A deferred assertion flush point (IEEE 1800-2023 16.4.2) right after
    /// a wait of the process: ends its pending reports.  Only a process
    /// that holds a deferred assertion, directly or in a callable it calls
    /// (hir_process_flushes_deferred_), gets the operation.
    void emit_deferred_flush_point();
    [[nodiscard]] bool hir_contains_deferred_assertion(
        std::span<const semantic::StatementId> statements,
        std::set<std::uint32_t>& visited_callables);
    bool hir_process_flushes_deferred_ { };
    [[nodiscard]] std::optional<InstructionIndex>
    finish_deferred_assertion_action_handoff();
    [[nodiscard]] bool initialize_hir_declarations(
        std::span<const semantic::DeclarationId> declarations);
    [[nodiscard]] std::optional<std::string> hir_name(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_referenced_declaration(
        semantic::ExpressionId expression) const;
    // The native entry of the declaration `expression` resolved to (a call
    // or operator of a precompiled standard package, IEEE 1076-2019 16);
    // null for an ordinary declaration or none.
    [[nodiscard]] const semantic::VhdlNativeIntrinsic*
    hir_vhdl_native_callee(semantic::ExpressionId expression) const;
    // RISING_EDGE, FALLING_EDGE or IS_X (IEEE 1076-2019 16.7) when the call
    // denotes IEEE.STD_LOGIC_1164's native function, or the predefined
    // 2008 STD.STANDARD RISING_EDGE/FALLING_EDGE of a BIT or BOOLEAN
    // operand (no declaration, 5.2.6); nullopt otherwise.
    [[nodiscard]] std::optional<semantic::VhdlNativeName>
    hir_vhdl_edge_function(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_vhdl_type_declaration(
        semantic::ExpressionId expression) const;
    using HirCallableResolution =
        semantic::CompiledVhdlCallableResolution;
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_actual_declaration(semantic::DeclarationId formal) const;
    [[nodiscard]] std::vector<semantic::DeclarationId>
    hir_vhdl_callable_candidates(
        const semantic::vhdl::Name& name,
        semantic::ScopeId use_scope) const;

    [[nodiscard]] std::vector<HirCallableResolution>
    hir_vhdl_callable_resolutions(
        const semantic::vhdl::Name& name,
        semantic::ScopeId use_scope) const;
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_generic_actual(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<std::optional<semantic::ExpressionId>>
    hir_class_array_parameter_item(semantic::ExpressionId expression) const;
    // An element of an unpacked array value parameter the class
    // specialization unit binds (a class parameter, IEEE 1800-2017 8.25)
    // selected by a run-time index: the
    // pattern's items (10.9.1), left to right, the parameter's range and the
    // index. Nothing when the expression is no such element.
    struct HirClassArrayParameterElement {
        std::vector<semantic::ExpressionId> items;
        std::int64_t left { };
        std::int64_t right { };
        semantic::ExpressionId index;
    };
    [[nodiscard]] std::optional<HirClassArrayParameterElement>
    hir_class_array_parameter_element(semantic::ExpressionId expression) const;
    // That element read at run time; an index outside the range, or with an
    // unknown bit, reads the element type's default (7.4.6).
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_class_array_parameter_element(
        const HirClassArrayParameterElement& element,
        std::size_t element_width);
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_effective_vhdl_subtype(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The same result without a copy of a cached one; null when there is
    // none. A held result stays valid whatever the caches do.
    [[nodiscard]] std::shared_ptr<const semantic::vhdl::SubtypeIndication>
    hir_effective_vhdl_subtype_ref(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The cached result, or null with an uncached result in `fresh`.
    [[nodiscard]] std::shared_ptr<const semantic::vhdl::SubtypeIndication>
    lookup_hir_effective_vhdl_subtype(
        const semantic::vhdl::SubtypeIndication& subtype,
        std::optional<semantic::vhdl::SubtypeIndication>& fresh) const;
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_type_actual(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirCallableResolution>
    hir_callable_resolution(semantic::DeclarationId declaration) const;
    enum class HirRuntimeBindingKind : std::uint8_t {
        local,
        signal,
    };
    struct HirRuntimeBinding {
        semantic::DeclarationId declaration;
        HirRuntimeBindingKind kind { HirRuntimeBindingKind::signal };
        std::string name;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        std::optional<frontend::IntegerRange> integer_range;
        // The positions of a nine-value scalar subtype narrower than
        // STD_ULOGIC (X01, UX01, ...): its values are checked on assignment
        // (IEEE 1076-2008 10.5.2.1, 10.6.2.1).
        std::optional<frontend::IntegerRange> logic9_range;
        std::optional<RegisterId> local;
        // The signal operand: a design signal, or a slot of the contextual
        // body being lowered (a shared program's signal formal, REPLAN R3).
        // Its declaration's facts come from hir_signal_info_id.
        std::optional<runtime::simir::SignalRef> signal;
        // A selected signal formal reads one subrange of the root signal.
        // Keep the formal view separate from the root signal storage.
        std::optional<HirConstantSelection> signal_selection;
        std::optional<semantic::ExpressionId> signal_selection_expression;
        std::optional<std::size_t> signal_storage_width;
        std::optional<frontend::ValueDomain> signal_storage_domain;
        bool vhdl_port { };
        semantic::vhdl::Direction vhdl_direction {
            semantic::vhdl::Direction::unknown
        };
        // A signal formal associated in parts (`r.x => a, r.y => b`, IEEE
        // 1076-2008 6.5.7.1): each part's signal binding and its offset in
        // the formal. `signal` is then empty.
        std::vector<HirRuntimeBinding> signal_parts;
        std::vector<std::size_t> signal_part_offsets;
    };
    struct HirVhdlRecordField {
        std::size_t offset { };
        std::size_t width { };
        semantic::vhdl::SubtypeIndication subtype;
    };
    // The element of a record subtype a formal-subelement association
    // names (its stored element position, F-K-V111e): its offset from the
    // least significant bit and its width.
    [[nodiscard]] std::optional<HirVhdlRecordField> hir_vhdl_record_field(
        const semantic::vhdl::SubtypeIndication& owner,
        const semantic::vhdl::AggregateAssociation& association) const;
    // The element at `position` of the record type `definition` of `owner`.
    [[nodiscard]] std::optional<HirVhdlRecordField> hir_vhdl_record_field_at(
        const semantic::vhdl::SubtypeIndication& owner,
        const semantic::vhdl::TypeDefinition& definition,
        std::size_t position) const;
    // The index range of a one-dimensional VHDL array value: its range, or
    // its shape's where the range service gives none (a null range).
    [[nodiscard]] std::optional<HirPackedRange> hir_vhdl_index_range(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // The position of the element a vhdl_member node's stored element
    // simple name (marker_argument, lexical form) names in `record`, by
    // lexical identity (IEEE 1076-2019 15.4.3; F-K-V111e).
    [[nodiscard]] std::optional<std::size_t> hir_vhdl_member_element(
        const semantic::vhdl::TypeDefinition& record,
        std::string_view step) const;
    mutable semantic::vhdl::RecordElementIndex hir_vhdl_record_element_index_;
    // Whether `formal` is a formal of the callable frame being lowered whose
    // ranges that frame's actual gave (a recursive call names its caller's
    // own formals).
    [[nodiscard]] bool hir_active_callable_formal(
        semantic::DeclarationId formal) const;
    // A static null slice (IEEE 1076-2019 8.5): constant bounds whose
    // written direction makes the discrete range null, of the prefix's
    // direction. It has no elements, and its bounds need not belong to
    // the prefix's index range.
    [[nodiscard]] bool hir_vhdl_static_null_slice(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // A record signal formal whose elements are associated individually.
    [[nodiscard]] std::optional<HirRuntimeBinding>
    hir_vhdl_signal_part_binding(semantic::DeclarationId formal,
        const semantic::vhdl::SubtypeIndication& subtype,
        const semantic::vhdl::Expression& aggregate,
        const std::function<std::optional<HirRuntimeBinding>(
            semantic::ExpressionId)>& bind_part);
    // The value of a signal formal associated in parts.
    [[nodiscard]] std::optional<RegisterId> lower_hir_signal_parts_read(
        const HirRuntimeBinding& binding);
    [[nodiscard]] bool signal_binding_can_emit_write(
        const HirRuntimeBinding& binding) const noexcept;
    [[nodiscard]] bool signal_binding_is_writable(
        const HirRuntimeBinding& binding) const noexcept;
    // Permits the writes of read-only signals from operation `begin` on.
    void authorize_readonly_signal_writes(std::size_t begin);
    void record_readonly_signal_write(SignalId signal);
    void record_readonly_vhdl_output_write(
        const HirRuntimeBinding& binding);
    [[nodiscard]] std::optional<HirRuntimeBinding>
    hir_direct_signal_binding(semantic::ExpressionId expression) const;
    // The value domain a reader sees `signal` in: a SystemVerilog output
    // port may share a std_logic signal with VHDL, whose nine values
    // SystemVerilog code reads as four.
    [[nodiscard]] frontend::ValueDomain hir_signal_reader_domain(
        SignalId signal, bool systemverilog_reader) const;
    [[nodiscard]] std::optional<HirRuntimeBinding> hir_runtime_binding(
        semantic::DeclarationId declaration,
        semantic::ScopeId process_scope,
        bool require_storage) const;
    [[nodiscard]] std::optional<semantic::ScopeId>
    hir_vhdl_current_process_scope() const;
    struct HirPackedUpdateTarget {
        HirRuntimeBinding binding;
        std::optional<HirConstantSelection> constant_selection;
        std::optional<runtime::simir::DynamicIndex> dynamic_selection;
        std::optional<std::size_t> dynamic_part_width;
        std::string selection_operation;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        bool index { };
        bool slice { };
        RegisterId captured { };
    };
    [[nodiscard]] std::optional<HirPackedUpdateTarget>
    capture_hir_packed_update_target(
        semantic::ExpressionId target);
    // The captured value read again at the place already evaluated: the
    // value assigned may have changed the rest of the object (a function's
    // side effects, IEEE 1076-2008 4.3).
    void refresh_hir_packed_update_target(HirPackedUpdateTarget& target);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_packed_update_value(
        const HirPackedUpdateTarget& target,
        std::string_view operation,
        std::optional<semantic::ExpressionId> rhs);
    [[nodiscard]] bool write_hir_packed_update_target(
        const HirPackedUpdateTarget& target,
        RegisterId source);
    struct HirContainerObjectBinding {
        semantic::DeclarationId declaration;
        std::string name;
        runtime::simir::ContainerObjectId object { };
        std::optional<runtime::simir::ContainerRegisterId> local;
        const runtime::simir::ContainerType* type { };
        bool read_only { };
    };
    [[nodiscard]] std::optional<HirContainerObjectBinding>
    hir_container_object_binding(
        semantic::ExpressionId expression) const;
    // The container object a system task's target expression names and
    // whether it is read-only, by its binding (gate BE H6); none for a
    // local container register.
    struct HirFileContainerTarget {
        runtime::simir::ContainerObjectId object { };
        bool read_only { };
    };
    [[nodiscard]] std::optional<HirFileContainerTarget>
    hir_file_container_target(semantic::ExpressionId expression) const;
    // push_back, push_front or insert of `value` into the queue `load`
    // reads (IEEE 1800-2017 7.10.2); false when the value cannot be
    // lowered. The queue is read after the arguments are evaluated: a
    // function they call may change it (13.4.1).
    using HirContainerLoad = std::function<
        std::optional<runtime::simir::ContainerRegisterId>()>;
    [[nodiscard]] bool lower_hir_queue_push(
        const HirContainerLoad& load,
        const runtime::simir::ContainerType& type,
        semantic::DeclarationId declaration,
        semantic::ExpressionId value,
        bool front,
        std::optional<semantic::ExpressionId> insertion_index);
    // A static value-container class property
    // (`@sv-static-container-property:`) is one container object per
    // specialization (IEEE 1800-2017 8.9, 8.25), created at its first use
    // and holding its constant initializer's value.
    [[nodiscard]] std::optional<HirContainerObjectBinding>
    hir_class_static_container_binding(semantic::ExpressionId access) const;
    [[nodiscard]] std::optional<HirContainerObjectBinding>
    hir_container_object_binding_for_declaration(
        semantic::DeclarationId declaration) const;
    struct HirContainerElementBinding {
        semantic::DeclarationId declaration;
        std::string name;
        runtime::simir::ContainerObjectId object { };
        std::optional<runtime::simir::ContainerRegisterId> local;
        const runtime::simir::ContainerType* type { };
        const runtime::simir::ContainerType* selected_type { };
        std::vector<semantic::ExpressionId> indices;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        bool read_only { };
        struct RuntimeReadProfile {
            frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
            bool default_x { };
        };
        std::optional<RuntimeReadProfile> runtime_read_profile;
    };
    [[nodiscard]] std::optional<
        HirContainerElementBinding::RuntimeReadProfile>
    hir_sv_runtime_container_read_profile(
        const HirContainerElementBinding& element) const;
    struct HirStaticContainerIndex {
        std::uint32_t ordinal { };
        std::uint32_t count { };
        std::string suffix;
    };
    [[nodiscard]] std::optional<HirStaticContainerIndex>
    hir_static_container_index(
        const HirContainerElementBinding& element) const;
    struct HirStaticContainerSignalExtract {
        runtime::simir::SignalId signal { };
        std::uint32_t source_width { };
        std::uint32_t offset { };
        std::uint32_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
    };
    [[nodiscard]] std::optional<HirContainerElementBinding>
    hir_container_element_binding(
        semantic::ExpressionId expression,
        bool packed_member = false) const;
    // A member of a packed element of a container (`d[1].header`): the
    // element and the member's bits within it (IEEE 1800-2017 7.2.1).
    struct HirContainerElementMember {
        HirContainerElementBinding element;
        std::size_t offset { };
        std::size_t width { };
        bool signed_value { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
    };
    [[nodiscard]] std::optional<HirContainerElementMember>
    hir_container_element_member(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirPackedRange>
    hir_container_element_member_range(semantic::ExpressionId expression) const;
    // The packed type of the elements a container element binding selects.
    [[nodiscard]] std::optional<semantic::sv::TypeReference>
    hir_container_element_packed_type(
        const HirContainerElementBinding& element) const;
    [[nodiscard]] std::optional<HirStaticContainerSignalExtract>
    hir_static_element_signal_extract(
        const HirContainerElementBinding& element) const;
    [[nodiscard]] std::optional<HirStaticContainerSignalExtract>
    hir_static_container_signal_extract(
        const HirContainerElementBinding& element) const;
    struct HirContainerAggregateSelection {
        HirContainerElementBinding element;
        std::vector<std::uint32_t> members;
        runtime::simir::ContainerType leaf;
    };
    // `allow_string` also admits a string member leaf.
    [[nodiscard]] std::optional<HirContainerAggregateSelection>
    hir_container_aggregate_selection(
        semantic::ExpressionId expression, bool allow_string = false) const;
    [[nodiscard]] bool hir_sv_dynamic_aggregate_member_read_supported(
        const HirContainerAggregateSelection& selection) const;
    struct HirPackedContainerAggregateProfile {
        std::size_t width { };
        frontend::ValueDomain domain {
            frontend::ValueDomain::Unknown
        };
    };
    [[nodiscard]] std::optional<HirPackedContainerAggregateProfile>
    hir_packed_container_aggregate_profile(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<runtime::simir::RegisterId>
    lower_hir_packed_container_aggregate(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] std::optional<runtime::simir::ContainerType>
    hir_static_container_expression_type(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_static_array_function_call(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<std::uint64_t>
    hir_systemverilog_container_bit_width(
        const runtime::simir::ContainerType& type) const;
    struct HirArrayQueryShape {
        std::vector<HirPackedRange> dimensions;
        // Keep variable-sized unpacked dimensions in the same slowest-first
        // vector as fixed and packed dimensions. A parallel marker preserves
        // the distinction needed by IEEE 1800-2017 20.7.1.
        std::vector<bool> variable_dimensions;
        std::size_t unpacked_dimensions { };
    };
    [[nodiscard]] std::optional<HirArrayQueryShape>
    hir_systemverilog_array_query_shape(
        semantic::ExpressionId expression,
        bool count_associative = false) const;
    [[nodiscard]] std::optional<std::int64_t>
    hir_systemverilog_container_query(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<runtime::simir::RegisterId>
    lower_hir_container_element_index(
        const HirContainerElementBinding& element);
    [[nodiscard]] bool hir_sv_runtime_container_read_supported(
        const HirContainerElementBinding& element) const;
    [[nodiscard]] std::optional<runtime::simir::RegisterId>
    lower_hir_sv_runtime_container_read_index(
        const HirContainerElementBinding& element);
    void lower_hir_sv_runtime_container_read(
        const HirContainerElementBinding& element,
        runtime::simir::ContainerRegisterId container,
        runtime::simir::RegisterId index,
        runtime::simir::RegisterId destination);
    [[nodiscard]] bool hir_checked_fixed_array_index(
        const HirContainerElementBinding& element) const;
    // A rank-one dynamic index is the index as written (read as signed; an
    // unsigned one gains a zero bit). Other invalid fixed-array coordinates
    // produce a disjoint sentinel. Reads return the element default; writes
    // guard publication after evaluation.
    [[nodiscard]] std::optional<runtime::simir::RegisterId>
    lower_hir_fixed_array_index(const HirContainerElementBinding& element);
    [[nodiscard]] std::optional<runtime::simir::InstructionIndex>
    begin_hir_fixed_array_write(
        const HirContainerElementBinding& element,
        runtime::simir::RegisterId index);
    void end_hir_fixed_array_write(
        std::optional<runtime::simir::InstructionIndex> branch);
    struct HirLoweredContainerElement {
        struct Parent {
            runtime::simir::ContainerRegisterId container { };
            runtime::simir::RegisterId index { };
            bool signed_index { };
            // `index` is a string register (a string-keyed level).
            bool string_index { };
        };
        runtime::simir::ContainerRegisterId root { };
        runtime::simir::ContainerRegisterId container { };
        const runtime::simir::ContainerType* type { };
        std::vector<semantic::ExpressionId> indices;
        std::vector<Parent> parents;
    };
    [[nodiscard]] std::optional<HirLoweredContainerElement>
    lower_hir_container_element_path(
        const HirContainerElementBinding& element);
    void publish_hir_container_element_path(
        const HirContainerElementBinding& element,
        const HirLoweredContainerElement& path);
    // Reads the containers of a lowered path again, at the index values it
    // has: something between may have written them.
    void reload_hir_container_element_path(
        const HirContainerElementBinding& element,
        const HirLoweredContainerElement& path);
    struct HirAggregateElementTarget {
        runtime::simir::ContainerRegisterId output { };
        RegisterId index { };
        bool signed_index { };
        // `index` is the linear ordinal of an element of an array of more
        // than one dimension (IEEE 1800-2023 7.4.5).
        bool linear_index { };
    };
    // The member ordinal `tagged M (e)` selects in an unpacked tagged union
    // laid out as its tag and members (IEEE 1800-2023 7.3.2).
    [[nodiscard]] static std::optional<std::size_t>
    hir_tagged_union_aggregate_member(
        const semantic::sv::Expression& expression,
        const runtime::simir::ContainerType& type);
    [[nodiscard]] static bool hir_tagged_union_aggregate(
        const runtime::simir::ContainerType& type);
    [[nodiscard]] std::optional<runtime::simir::ContainerRegisterId>
    lower_hir_container_assignment_pattern(
        semantic::ExpressionId expression,
        const HirContainerObjectBinding& target,
        const std::optional<HirAggregateElementTarget>& element_target
        = std::nullopt);
    [[nodiscard]] std::optional<runtime::simir::ContainerType>
    hir_systemverilog_container_type(
        const semantic::sv::TypeReference& type) const;
    // The container type T of a typed assignment pattern `T'{...}` with
    // scalar or packed elements (IEEE 1800-2017 10.9).
    [[nodiscard]] std::optional<runtime::simir::ContainerType>
    hir_typed_pattern_container_type(
        const semantic::sv::Expression& source) const;
    struct HirStaticContainerValue {
        runtime::simir::ContainerRegisterId value { };
        runtime::simir::ContainerType type;
    };
    // A SystemVerilog unpacked value path (IEEE 1800-2017 7.2, 7.4): a
    // container object, then index and member steps. `type` is the selected
    // value's profile; a leaf is a packed or scalar element or member.
    struct HirSvValuePath {
        struct Step {
            std::optional<std::uint32_t> member;
            std::string member_name;
            std::vector<semantic::ExpressionId> indices;
            // The container an index step selects from.
            runtime::simir::ContainerType container;
        };
        // The expression the path names, when it has one.
        semantic::ExpressionId expression;
        HirContainerObjectBinding root;
        // A value-container property of an object (`obj.v[i].m`): the root
        // is read from, and written back to, the object (IEEE 1800-2017
        // 8.4). `root.type` then points at `class_root_type`.
        struct ClassRoot {
            // None: a property of `this` named by its simple name.
            std::optional<semantic::ExpressionId> receiver;
            std::string identity;
            // The access the root is (`obj.v`, `obj.v[i]`).
            semantic::ExpressionId access;
        };
        std::optional<ClassRoot> class_root;
        std::shared_ptr<const runtime::simir::ContainerType> class_root_type;
        std::vector<Step> steps;
        runtime::simir::ContainerType type;
        bool leaf { };
        bool string_leaf { };
        bool string_element { };
        // A constant slice of the selected one-dimensional fixed array
        // (`s.arr[3:1]`, `a[1:0]`, IEEE 1800-2017 7.4.6) ends the path:
        // `type` is the slice and `base` the array it selects from.
        struct Slice {
            std::int64_t left { };
            std::int64_t right { };
            runtime::simir::ContainerType base;
        };
        std::optional<Slice> slice;
        // A select within a packed leaf whose position is known only at run
        // time (`m[i][j]`, `m[i][b +: 4]`, IEEE 1800-2017 7.4.5, 11.5.1).
        struct PackedSelect {
            enum class Kind : std::uint8_t { index, up, down };
            Kind kind { Kind::index };
            // The index, or the base of an indexed part-select.
            semantic::ExpressionId index;
            HirPackedRange dimension;
            // Bits per element of the selected dimension.
            std::size_t stride { };
            // Elements an indexed part-select spans.
            std::size_t count { 1U };
        };
        // Bits of the leaf value: a member of a packed leaf (`s.pt.b`), or
        // a bit-, part- or element-select of it. The selected bits start at
        // `offset` plus the run-time offsets of `selects`.
        struct PackedTail {
            std::size_t offset { };
            std::size_t width { };
            bool signed_value { };
            std::vector<PackedSelect> selects;
        };
        std::optional<PackedTail> packed_tail;
    };
    struct HirSvValuePathCursor {
        struct Level {
            runtime::simir::ContainerRegisterId container { };
            RegisterId index { };
            bool signed_index { true };
            // A position in a multidimensional fixed array.
            bool linear_index { };
            std::vector<std::uint32_t> members;
            runtime::simir::ContainerType type;
            // `index` is a string register (a string-keyed level).
            bool string_index { };
        };
        runtime::simir::ContainerRegisterId root { };
        runtime::simir::ContainerRegisterId container { };
        std::vector<Level> levels;
        // The object a class-property root is written back to.
        std::optional<RegisterId> class_receiver;
    };
    // A packed element of an object's multidimensional array reached by
    // indexing a subarray (`obj.m[1][2]`, IEEE 1800-2017 7.4.5).
    [[nodiscard]] std::optional<HirSvValuePath> hir_class_subarray_element(
        semantic::ExpressionId expression) const;
    // With `allow_string_element`, the last index step may select one
    // element of a string container (`s.q[i]`): `string_element` is then set
    // and `type` is the string container.
    [[nodiscard]] std::optional<HirSvValuePath> hir_sv_value_path(
        semantic::ExpressionId expression,
        bool allow_string_element = false) const;
    // A selection from a function's result (`f().m`, `h.get().m.n`,
    // `f().q[i]`, IEEE 1800-2023 13.4.1, 7.2, 7.4): the call the steps
    // start at, with the call's unpacked result type (a value container)
    // or, for a packed result, its packed member.
    struct HirCallResultSelection {
        semantic::ExpressionId call;
        std::optional<runtime::simir::ContainerType> container;
        // The selected member's type when it is itself an unpacked
        // structure or array (`f().in`), its steps all members.
        std::optional<runtime::simir::ContainerType> selected;
        // The selected member's type when it is a packed, scalar or string
        // value (`f().in.y`): its width and signedness are the member's
        // (7.2, 11.8.1).
        std::optional<runtime::simir::ContainerType> leaf;
        std::optional<HirPackedMemberSelection> packed;
        std::size_t packed_width { };
    };
    [[nodiscard]] std::optional<HirCallResultSelection>
    hir_call_result_selection(semantic::ExpressionId expression) const;
    // The call's result is lowered once and captured: the selection's
    // value path is rooted at it, read only (13.4.1).
    [[nodiscard]] std::optional<RegisterId> lower_hir_call_result_selection(
        semantic::ExpressionId expression,
        const HirCallResultSelection& selection, std::size_t expected_width);
    [[nodiscard]] std::optional<HirStaticContainerValue>
    lower_hir_call_result_container_selection(
        semantic::ExpressionId expression,
        const HirCallResultSelection& selection);
    // The bits of a fixed container's packed signal bridge that a place with
    // constant selects occupies, leftmost element and first member most
    // significant (IEEE 1800-2017 10.6.2: force targets on that image).
    struct HirPlaceSignalImage {
        SignalId signal { };
        HirConstantSelection selection;
        // The variable the place belongs to.
        semantic::DeclarationId declaration;
    };
    [[nodiscard]] std::optional<HirPlaceSignalImage> hir_place_signal_image(
        semantic::ExpressionId expression) const;
    // The packed dimensions of a value path's packed leaf, outermost first;
    // empty when they are not known.
    [[nodiscard]] std::vector<HirPackedRange> hir_sv_value_path_leaf_shape(
        const HirSvValuePath& path, semantic::ScopeId scope) const;
    // The bits of the leaf a packed tail with run-time selects denotes.
    // A part-select is limited to the dimension it selects from (IEEE
    // 1800-2017 11.5.1): when that dimension is itself placed at run time,
    // it is `outer` in the leaf and `part` is relative to it.
    struct HirSvTailPart {
        runtime::simir::DynamicPartIndex part;
        std::optional<runtime::simir::DynamicPartIndex> outer;
        // The part's elements: their number and width.
        std::size_t count { 1U };
        std::size_t stride { };
    };
    [[nodiscard]] std::optional<HirSvTailPart>
    lower_hir_sv_value_path_tail_part(const HirSvValuePath& path);
    // The same for a tail of any value of `leaf_width` bits.
    [[nodiscard]] std::optional<HirSvTailPart> lower_hir_sv_packed_tail_part(
        const HirSvValuePath::PackedTail& tail, std::size_t leaf_width);
    // Where each element of a part with an `outer` dimension is written.
    [[nodiscard]] std::vector<
        std::pair<RegisterId, runtime::simir::DynamicPartIndex>>
    lower_hir_sv_nested_part_elements(
        const HirSvTailPart& nested_part, RegisterId source);
    // Adds one bit-, element- or part-select (`part_select`: `selector` is
    // the slice expression, otherwise the index) of the first of
    // `dimensions` to `tail`; false when it has no meaning there.
    [[nodiscard]] bool append_hir_sv_packed_select(
        HirSvValuePath::PackedTail& tail,
        std::vector<HirPackedRange>& dimensions,
        semantic::ExpressionId selector, bool part_select) const;
    // The bits a select of a packed variable or member of `root_width` bits
    // denotes (`p[j][i+:4]`, IEEE 1800-2017 7.4.5, 11.5.1).
    [[nodiscard]] std::optional<HirSvValuePath::PackedTail>
    hir_sv_packed_target_tail(
        semantic::ExpressionId target, std::size_t root_width) const;
    [[nodiscard]] RegisterId select_dynamic_part(RegisterId source,
        const runtime::simir::DynamicPartIndex& part, bool two_state);
    // `container` holds the value the step selects from (for `$`).
    [[nodiscard]] std::optional<RegisterId> lower_hir_sv_value_path_index(
        const HirSvValuePath& path, const HirSvValuePath::Step& step,
        std::optional<runtime::simir::ContainerRegisterId> container);
    [[nodiscard]] std::optional<HirSvValuePathCursor>
    lower_hir_sv_value_path_descend(const HirSvValuePath& path);
    // A nonblocking write of one string element of a path
    // (HirSvValuePath::string_element): the indices and the value are
    // captured now, the element is written in the NBA region.
    // The string element a path (HirSvValuePath::string_element) selects
    // (`s.q[i]`, `obj.q[i]`, IEEE 1800-2023 7.2, 7.10, 8.4).
    [[nodiscard]] std::optional<runtime::simir::StringRegisterId>
    lower_hir_sv_value_path_string_element_read(const HirSvValuePath& path);
    [[nodiscard]] bool lower_hir_sv_value_path_string_nonblocking_write(
        const HirSvValuePath& path, runtime::simir::StringRegisterId value,
        const std::function<bool()>& before_write);
    void publish_hir_sv_value_path(
        const HirSvValuePath& path, const HirSvValuePathCursor& cursor);
    [[nodiscard]] std::optional<RegisterId> lower_hir_sv_value_path_read(
        const HirSvValuePath& path);
    // The string member a string-leaf path selects (`o.q[i].name`).
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_sv_value_path_string_read(const HirSvValuePath& path);
    // The selected value, including a packed member tail.
    [[nodiscard]] std::optional<RegisterId> lower_hir_sv_value_path_value(
        const HirSvValuePath& path);
    [[nodiscard]] std::optional<HirStaticContainerValue>
    lower_hir_sv_value_path_container_read(const HirSvValuePath& path);
    // Copy elements `left`..`right` (declared indices) into a fixed array
    // that has those indices, from the same indices of `source` or, with
    // `source_positional`, from its elements in order.
    [[nodiscard]] bool lower_hir_container_element_copy(
        runtime::simir::ContainerRegisterId source,
        runtime::simir::ContainerRegisterId target,
        const runtime::simir::ContainerType& type, std::int64_t left,
        std::int64_t right, bool source_positional = false);
    struct HirAggregateLeaf {
        std::vector<std::uint32_t> members;
        std::size_t width { };
        bool two_state { };
    };
    [[nodiscard]] std::optional<std::vector<HirAggregateLeaf>>
    hir_aggregate_packed_leaves(
        const runtime::simir::ContainerType& type) const;
    [[nodiscard]] std::optional<RegisterId> pack_hir_aggregate_value(
        runtime::simir::ContainerRegisterId value,
        const runtime::simir::ContainerType& type);
    [[nodiscard]] std::optional<runtime::simir::ContainerRegisterId>
    unpack_hir_aggregate_value(
        RegisterId packed, const runtime::simir::ContainerType& type);
    // A whole unpacked structure from a value that is its packed image (a
    // class property holds one so, IEEE 1800-2023 7.2, 8.4): the value's
    // width must be the structure's packed leaves' (none when it is not).
    [[nodiscard]] std::optional<runtime::simir::ContainerRegisterId>
    lower_hir_aggregate_from_packed_image(semantic::ExpressionId value,
        const runtime::simir::ContainerType& type);
    [[nodiscard]] bool lower_hir_sv_value_path_write(
        const HirSvValuePath& path,
        std::optional<RegisterId> packed_value,
        std::optional<runtime::simir::ContainerRegisterId> container_value);
    [[nodiscard]] bool hir_sv_container_stream(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<runtime::simir::ContainerRegisterId>
    lower_hir_sv_bitstream(semantic::ExpressionId expression);
    [[nodiscard]] std::optional<RegisterId> lower_hir_sv_bitstream_value(
        semantic::ExpressionId expression, std::size_t width,
        frontend::ValueDomain domain);
    [[nodiscard]] std::optional<runtime::simir::ContainerRegisterId>
    lower_hir_sv_bitstream_container(semantic::ExpressionId expression,
        const runtime::simir::ContainerType& type, bool widen = false);
    // `before_write` runs once the indices and value are captured, just
    // before the update is scheduled (an intra-assignment control).
    [[nodiscard]] bool lower_hir_sv_value_path_nonblocking_write(
        const HirSvValuePath& path, RegisterId value,
        const std::function<bool()>& before_write = { });
    struct HirStaticContainerSelection {
        HirContainerObjectBinding base;
        runtime::simir::ContainerType selected_type;
        std::vector<semantic::ExpressionId> prefix_indices;
        std::optional<std::int32_t> selected_left;
    };
    enum class HirStaticContainerSelectionFailure : std::uint8_t {
        none,
        invalid_base,
        unsupported_element_profile,
        nonconstant_bound,
        nonpositive_width,
        direction_or_range,
    };
    [[nodiscard]] std::optional<HirStaticContainerSelection>
    hir_static_container_selection_profile(
        semantic::ExpressionId expression,
        HirStaticContainerSelectionFailure* failure = nullptr) const;
    [[nodiscard]] std::optional<HirStaticContainerSelection>
    hir_static_container_selection(semantic::ExpressionId expression);
    [[nodiscard]] std::optional<runtime::simir::RegisterId>
    lower_hir_static_container_selection_offset(
        const HirStaticContainerSelection& selection,
        std::vector<runtime::simir::InstructionIndex>* skip_branches
        = nullptr);
    [[nodiscard]] std::optional<runtime::simir::RegisterId>
    lower_hir_class_handle_array_index(
        std::string_view identity,
        const std::vector<semantic::ExpressionId>& indices,
        runtime::simir::RegisterId& validity,
        bool& applies);
    [[nodiscard]] std::optional<HirStaticContainerValue>
    lower_hir_static_container_value(semantic::ExpressionId expression);
    [[nodiscard]] std::optional<HirStaticContainerValue>
    lower_hir_randomize_array(semantic::ExpressionId operand,
        std::optional<HirSvValuePath>& path,
        std::optional<runtime::simir::ContainerObjectId>& object);
    enum class HirContainerExpressionPurpose : std::uint8_t {
        reduction_transformation,
        locator_predicate,
        locator_transformation,
    };
    [[nodiscard]] std::optional<std::vector<
        runtime::simir::ContainerPredicateNode>>
    lower_hir_container_expression_graph(
        semantic::ExpressionId expression,
        std::string_view iterator_name,
        const runtime::simir::ContainerType& source_type,
        HirContainerExpressionPurpose purpose);
    [[nodiscard]] std::optional<runtime::simir::RegisterId>
    lower_hir_systemverilog_container_expression(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    // With `declared_target`, the result initializes that container (a
    // local's declaration initializer) instead of the target expression.
    [[nodiscard]] bool lower_hir_container_locator_assignment(
        semantic::ExpressionId target,
        semantic::ExpressionId value,
        const HirContainerObjectBinding* declared_target = nullptr);
    [[nodiscard]] std::optional<runtime::simir::ContainerRegisterId>
    lower_hir_static_container_actual(
        semantic::ExpressionId expression,
        const runtime::simir::ContainerType& formal_type,
        semantic::DeclarationId contextual_declaration = { });
    // With `nonblocking`, a selection of a module array publishes each
    // selected element in the NBA region (IEEE 1800-2017 10.4.2).
    [[nodiscard]] bool lower_hir_container_copy_out(
        semantic::ExpressionId target,
        runtime::simir::ContainerRegisterId source,
        bool nonblocking = false);
    void copy_hir_static_container_ordinals(
        runtime::simir::ContainerRegisterId destination,
        const runtime::simir::ContainerType& destination_range,
        runtime::simir::ContainerRegisterId source,
        const runtime::simir::ContainerType& source_range,
        std::optional<runtime::simir::RegisterId> destination_offset = { },
        std::optional<runtime::simir::RegisterId> source_offset = { });
    [[nodiscard]] std::optional<HirRuntimeBinding>
    hir_callable_formal_binding(
        semantic::DeclarationId formal,
        semantic::ScopeId callable_scope,
        semantic::ExpressionId actual,
        semantic::ScopeId actual_scope) const;
    // Emit the scalar subtype check that belongs to an input/inout VHDL
    // callable formal. Dynamic bounds are lowered in the callable body after
    // all formal registers have been bound.
    [[nodiscard]] std::optional<std::uint32_t>
    hir_vhdl_lexical_enclosing_callable(
        semantic::ScopeId declaration_scope) const;
    // The package instance a VHDL subprogram call runs in: the one the
    // call names, or, for a subprogram of the same package called from
    // within an instance's subprogram, the caller's.
    [[nodiscard]] std::vector<semantic::DeclarationId>
    hir_vhdl_callable_package_instance(
        const semantic::CompiledVhdlCallableResolution& resolution) const;
    // The package instances an object or constant named through `member`
    // belongs to, outermost first: an instance declared in a generic
    // package template is, within a subprogram of an instance of that
    // template, the enclosing instance's own (IEEE 1076-2008 4.9).
    [[nodiscard]] std::vector<semantic::DeclarationId>
    hir_vhdl_package_member_path(
        const semantic::CompiledVhdlPackageMember& member) const;
    // The active subprogram's package instance path when `declaration`
    // belongs to the same generic package template as that subprogram.
    [[nodiscard]] const std::vector<semantic::DeclarationId>*
    hir_vhdl_owning_frame_package_path(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] bool emit_hir_callable_scalar_range_check(
        semantic::DeclarationId formal,
        semantic::ScopeId callable_scope,
        RegisterId value);
    // The positions (STD_ULOGIC'POS) of the nine-value scalar subtype
    // `effective` when it is narrower than STD_ULOGIC; nullopt otherwise.
    [[nodiscard]] std::optional<frontend::IntegerRange> hir_vhdl_logic9_range(
        const semantic::vhdl::SubtypeIndication& effective) const;
    // The subtype of the array or record element a VHDL name denotes; null
    // for an aggregate, an array value and, unless `whole`, a whole object.
    [[nodiscard]] std::shared_ptr<const semantic::vhdl::SubtypeIndication>
    hir_vhdl_element_name_subtype(
        semantic::ExpressionId name, bool whole = false) const;
    // Checks `value` against the subtype of the scalar variable or element
    // `name` denotes, which an out formal's value or an element of an
    // aggregate target's value is written to (4.2.2.2, 10.6.2.1).
    void emit_hir_vhdl_written_value_check(
        semantic::ExpressionId name, RegisterId value);
    // The check that a scalar value belongs to the subtype of the array or
    // record element it is assigned to (IEEE 1076-2008 10.6.2.1, 10.5.2.1);
    // none when the subtype of `written`, the value's expression, shows it.
    void emit_hir_vhdl_element_subtype_check(RegisterId value,
        const semantic::vhdl::SubtypeIndication& declared,
        std::optional<semantic::ExpressionId> written,
        const SourceLocation& location);
    // The static bounds a scalar of `width` bits is checked against for the
    // element subtype `declared`; none when it has none, or when the
    // subtype `given` of the value shows that it belongs to it.
    struct HirVhdlElementBounds {
        semantic::vhdl::ValueDomain domain { };
        std::optional<frontend::IntegerRange> logic9;
        std::optional<std::pair<double, double>> real;
        std::pair<std::int64_t, std::int64_t> integer { };
    };
    [[nodiscard]] std::optional<HirVhdlElementBounds> hir_vhdl_element_bounds(
        const semantic::vhdl::SubtypeIndication& declared,
        const semantic::vhdl::SubtypeIndication* given, std::size_t width) const;
    void emit_hir_vhdl_element_bounds_check(RegisterId value,
        const HirVhdlElementBounds& bounds, const SourceLocation& location);
    // The same check for each element of the packed array `value`, whose
    // elements had the subtype `given` before a conversion (9.3.6).
    void emit_hir_vhdl_array_elements_check(RegisterId value,
        const semantic::vhdl::SubtypeIndication& declared,
        const semantic::vhdl::SubtypeIndication& given,
        const SourceLocation& location);
    // The same check for each element of `value`, the array of run-time
    // length that `conversion` makes of an operand of `profile`.
    void emit_hir_vhdl_shaped_conversion_check(
        semantic::ExpressionId conversion, ContainerRegisterId value,
        const HirVhdlShapedProfile& profile, const frontend::SourceSpan& span);
    // A run-time check that nine-value scalar `value` is one of the values
    // at positions `range` (5.2.2.1; failure is the subtype check failure,
    // reported at `location`).
    void emit_hir_vhdl_logic9_check(RegisterId value, const frontend::IntegerRange& range,
        const SourceLocation& location);
    enum class HirStringBindingKind : std::uint8_t {
        local,
        object,
    };
    struct HirStringBinding {
        semantic::DeclarationId declaration;
        HirStringBindingKind kind { HirStringBindingKind::object };
        std::string name;
        std::optional<StringRegisterId> local;
        std::optional<StringObjectId> object;
    };
    // Points a scan target at a writable string or packed binding; false
    // when the binding is read-only.
    [[nodiscard]] bool set_hir_string_scan_target(
        InputScanTarget& target, const HirStringBinding& binding) const;
    [[nodiscard]] bool set_hir_packed_scan_target(
        InputScanTarget& target, const HirRuntimeBinding& binding) const;
    [[nodiscard]] std::optional<HirStringBinding> hir_string_binding(
        semantic::DeclarationId declaration,
        semantic::ScopeId process_scope,
        bool require_storage) const;
    [[nodiscard]] std::optional<HirStringBinding> hir_hierarchical_string_binding(
        semantic::ExpressionId expression) const;
    // The path-text route of hir_hierarchical_string_binding: its
    // verification, and package-qualified names until the R5 rework.
    [[nodiscard]] std::optional<HirStringBinding>
    hir_hierarchical_string_binding_by_text(
        semantic::ExpressionId expression) const;
    // Continuous SV concatenation copyout accepts static packed signal leaves
    // and stages them in source order; other callers retain blocking copyout.
    enum class HirPackedCopyOutMode : std::uint8_t {
        blocking,
        systemverilog_active_update,
        // A nonblocking assignment to a concatenation (10.4.2).
        systemverilog_nonblocking_update,
    };
    [[nodiscard]] bool lower_hir_packed_copy_out(
        semantic::ExpressionId target,
        RegisterId source,
        HirPackedCopyOutMode mode = HirPackedCopyOutMode::blocking,
        // Rise, fall and turn-off delays of a continuous assignment to a
        // concatenation: every part is written with its own inertial delay
        // (IEEE 1800-2023 10.3.3).
        std::optional<TransitionDelays> delays = std::nullopt);
    [[nodiscard]] bool lower_hir_output_actual_write(
        semantic::ExpressionId target,
        RegisterId source);
    // Writes one character to an element of a STRING variable held as a
    // runtime string; nullopt when the target is no such element.
    [[nodiscard]] std::optional<bool> lower_hir_vhdl_string_element_write(
        semantic::ExpressionId target, RegisterId byte);
    [[nodiscard]] bool lower_hir_string_copy_out(
        semantic::ExpressionId target,
        StringRegisterId source);
    [[nodiscard]] bool hir_expression_is_residual(
        semantic::ExpressionId expression) const;
    struct HirClassPropertyProfile {
        std::string identity;
        // The property; the identity of one whose specialization has its
        // own static storage names that storage (8.25, 6.22).
        semantic::DeclarationId declaration;
        std::optional<semantic::ExpressionId> receiver;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        bool static_storage { };
        bool writable { };
        bool event { };
        // The property's type in the accessed specialization.
        semantic::sv::TypeReference type;
        // A class parameter of a parameterized specialization (a localparam
        // or enum literal) folds from its initializer there (8.25).
        std::optional<semantic::ExpressionId> constant;
        std::optional<std::uint32_t> constant_specialization;
    };
    [[nodiscard]] std::optional<HirClassPropertyProfile>
    hir_class_property_profile(
        semantic::ExpressionId expression,
        bool string_property = false) const;
    // An object's property whose sampled value an assertion or a sampled
    // value function reads (IEEE 1800-2023 16.5.1): its profile and the
    // generated signal that samples it (none: the chain starts at an
    // automatic handle or `this`); `failed` when one was reported.
    struct HirSampledProperty {
        HirClassPropertyProfile property;
        std::optional<SignalId> signal;
        bool failed { };
    };
    [[nodiscard]] std::optional<HirSampledProperty> hir_sampled_class_property(
        semantic::ExpressionId expression);
    void emit_sampled_property_presence_check(
        const HirSampledProperty& sampled, RegisterId sample);
    [[nodiscard]] bool report_assertion_class_property(
        const HirClassPropertyProfile& property,
        semantic::ExpressionId expression);
    [[nodiscard]] RegisterId lower_hir_sampled_class_property_read(
        const HirSampledProperty& sampled, std::size_t expected_width);
    // The generated signal of each sampled chain: receiver (max: a static
    // property), properties, value width, 2-state.
    using SampledPropertyKey = std::tuple<SignalId, std::vector<std::string>,
        std::uint32_t, bool>;
    std::map<SampledPropertyKey, SignalId> sampled_property_signals_;
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_declaration_initializer_value(semantic::DeclarationId declaration);
    // By unit: declaration -> the value its initializer process assigns.
    std::unordered_map<std::uint32_t,
        std::unordered_map<std::uint32_t, semantic::ExpressionId>>
        declaration_initializer_values_;
    // A member of a packed structure class property (`c.p.a`, IEEE
    // 1800-2017 7.2, 8.5): the property access and the member's position.
    struct HirClassPropertyMember {
        semantic::ExpressionId property;
        HirClassPropertyProfile profile;
        HirPackedMemberSelection member;
    };
    [[nodiscard]] std::optional<HirClassPropertyMember>
    hir_class_property_member(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_class_property_member(
        const HirClassPropertyMember& member);
    [[nodiscard]] bool lower_hir_class_property_member_write(
        const HirClassPropertyMember& member, RegisterId value);
    // Selects of a packed class property or member (`h.p[i][m:l]`).
    struct HirClassPropertySelectPath {
        semantic::ExpressionId root;
        std::optional<HirClassPropertyProfile> property;
        std::optional<HirClassPropertyMember> member;
        std::vector<semantic::ExpressionId> selects;
    };
    struct HirClassPropertySelectLevel {
        RegisterId offset { };
        std::size_t width { };
    };
    [[nodiscard]] std::optional<HirClassPropertySelectPath>
    hir_class_property_select_path(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirClassPropertySelectLevel>
    lower_hir_class_property_select_level(semantic::ExpressionId select,
        std::size_t enclosing_width, std::vector<HirPackedRange>& shape);
    [[nodiscard]] std::vector<HirPackedRange> hir_class_property_select_shape(
        const HirClassPropertySelectPath& path) const;
    [[nodiscard]] std::optional<std::size_t> hir_class_property_select_width(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_class_property_select_read(semantic::ExpressionId expression);
    [[nodiscard]] bool lower_hir_class_property_select_write(
        semantic::ExpressionId target, semantic::ExpressionId value);
    // A string class property read into a string register, or written from
    // one, through the class method boundary.
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_class_string_property_read(semantic::ExpressionId expression);
    // The signal a plain event-control name denotes: a local signal, or an
    // imported package variable.
    // An event control's name by its identifiers (`s`, `pkg::s`): its
    // simple-name record's, else its spelling as one identifier (gate BE
    // R5).
    [[nodiscard]] support::ScopedName hir_sensitivity_path(
        const semantic::sv::Sensitivity& sensitivity) const;
    // `written`: the name's analysis record, whose identifiers name it
    // (`pkg::e`; gate BE R5); none for a simple or dotted name.
    [[nodiscard]] std::optional<SignalId> hir_named_signal(
        const std::string& name, semantic::ScopeId scope,
        std::uint64_t source_order = 0U,
        const semantic::sv::Name* written = nullptr);
    // The same for an event control's direct identifier: a selected name
    // (`dif.clk`) through its analysis record first (gate BE H3).
    [[nodiscard]] std::optional<SignalId> hir_sensitivity_signal(
        const semantic::sv::Sensitivity& sensitivity, semantic::ScopeId scope,
        std::uint64_t source_order = 0U);
    [[nodiscard]] bool lower_hir_class_string_property_write(
        semantic::ExpressionId target, StringRegisterId value);
    struct HirClassMethodActual {
        semantic::DeclarationId formal;
        semantic::ExpressionId expression;
        frontend::PortDirection direction { frontend::PortDirection::Unknown };
        std::string name;
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool string { };
        bool container { };
        bool signed_value { };
        // The formal's default (IEEE 1800-2023 13.5.3): the expression is
        // the declaration's, evaluated in the method's scope, so `this` in
        // it is the call's receiver.
        bool defaulted { };
    };
    struct HirClassMethodProfile {
        semantic::DeclarationId declaration;
        std::string identity;
        // The built-in method of a class object the call is (IEEE 1800-2023
        // 18.6, 18.8, 18.9, 18.13.4); its identity is then empty, or the
        // target of a mode call.
        runtime::simir::ClassMethodHook builtin {
            runtime::simir::ClassMethodHook::none };
        std::optional<semantic::ExpressionId> receiver;
        std::vector<HirClassMethodActual> actuals;
        std::size_t result_width { };
        frontend::ValueDomain result_domain { frontend::ValueDomain::Unknown };
        bool result_signed { };
        bool static_method { };
        bool virtual_dispatch { true };
        // The method returns a string, carried in a hidden string actual.
        bool string_result { };
        // The method returns an unpacked array or queue (IEEE 1800-2017
        // 13.4.1); only a lowered subroutine carries it.
        bool container_result { };
        // The parameterized class specialization the call runs in.
        std::optional<std::uint32_t> specialization;
        // A `@uvm-registry-create:` or `@uvm-registry-get:` call: the
        // specialization identity of the class its type expression denotes
        // (IEEE 1800-2023 8.25, 6.22.1).
        std::string registry_specialization { };
    };
    [[nodiscard]] std::optional<std::vector<
        runtime::SystemVerilogConstraintTemplate>>
    // `runtime_values`, when given, receives each calling-scope name read
    // at the call; its template carries a placeholder constant operand
    // that the runtime fills from the matching inline-value actual (IEEE
    // 1800-2017 18.7).
    hir_inline_constraints(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::vector<semantic::ExpressionId>* runtime_values
        = nullptr,
        std::vector<semantic::ExpressionId>* runtime_containers
        = nullptr) const;
    [[nodiscard]] std::optional<HirClassMethodProfile>
    hir_class_method_profile(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] bool can_lower_hir_class_method_call(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::unordered_set<std::uint32_t>& visiting) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_class_method_call(
        semantic::ExpressionId expression,
        std::size_t expected_width,
        std::optional<StringRegisterId>* string_result = nullptr);
    // The bodies of a call of an `extern forkjoin task` (IEEE 1800-2023
    // 25.7.3): one (declaration, instance path) per exporting module.
    struct HirForkjoinBodies {
        bool forkjoin { };
        std::vector<std::pair<semantic::DeclarationId, InterfaceReceiver>>
            bodies;
        // The interface instance the call goes through and the task name:
        // the scopes a disable of the task names (25.7.4).
        std::uint64_t handle { };
        std::string name;
    };
    struct HirClassTaskProfile {
        semantic::DeclarationId declaration;
        std::string identity;
        std::optional<semantic::ExpressionId> receiver;
        InterfaceReceiver interface_receiver;
        std::vector<HirClassMethodActual> actuals;
        bool static_method { };
        bool automatic { true };
        // The parameterized class specialization the call runs in.
        std::optional<std::uint32_t> specialization;
        // Set for a call of an `extern forkjoin task`.
        HirForkjoinBodies forkjoin { };
        // `super.t(...);`: the base class's method itself, never an
        // override (IEEE 1800-2023 8.15); analysis marks the statement
        // with ExpressionMarker::sv_base_method.
        bool base_method { };
    };
    // The actuals of a native UVM database call (`@uvm-config-db-get:T`,
    // `@uvm-resource-db-read_by_name:T`), each of its own type; a read
    // copies its value actual out.
    [[nodiscard]] std::optional<std::vector<HirClassMethodActual>>
    hir_uvm_database_actuals(std::string_view identity,
        std::span<const std::optional<semantic::ExpressionId>> expressions,
        semantic::ScopeId process_scope) const;
    // Call actuals bound to a class method's formals by position or name,
    // with each unbound formal's default (13.5.3). The formals' types and
    // defaults are read in `callee_unit` (the callee's class unit), the
    // actual expressions in the current (caller) unit.
    [[nodiscard]] std::optional<std::vector<HirClassMethodActual>>
    bind_hir_class_actuals(semantic::DeclarationId callable,
        std::span<const semantic::sv::TaskAssociation> associations,
        semantic::ScopeId process_scope,
        const semantic::SpecializedHirUnit* callee_unit) const;
    [[nodiscard]] std::optional<HirClassTaskProfile>
    hir_class_task_profile(
        semantic::StatementId statement,
        semantic::ScopeId process_scope) const;
    [[nodiscard]] bool lower_hir_class_task_call(
        semantic::StatementId statement);
    [[nodiscard]] bool lower_hir_class_task_invocation(
        semantic::StatementId statement,
        const HirClassTaskProfile& profile,
        std::optional<RegisterId> receiver);
    // The value of a lowered class function call (none for a task).
    struct HirClassCallResult {
        std::optional<RegisterId> packed;
        std::optional<StringRegisterId> string;
        std::optional<HirStaticContainerValue> container;
    };
    // A class function call whose result is a container value.
    [[nodiscard]] std::optional<HirStaticContainerValue>
    lower_hir_class_container_call(semantic::ExpressionId expression);
    // Invoke a class task or function body as a deferred SimIR subroutine
    // with `receiver` as `this`.
    [[nodiscard]] std::optional<HirClassCallResult>
    lower_hir_class_callable_invocation(
        semantic::SourceSpanId source,
        const HirClassTaskProfile& profile,
        std::optional<RegisterId> receiver,
        bool function);
    // The overrides of a virtual method in classes derived from its owner,
    // most derived first (IEEE 1800-2017 8.20); empty for a non-virtual
    // method.
    struct HirClassOverride {
        std::string owner_identity;
        semantic::DeclarationId declaration;
        std::string identity;
        // The generated scope's class specialization the override belongs
        // to, when its class is declared in a loop generate (IEEE 1800-2017
        // 27.4); `owner_identity` then names that specialization.
        std::optional<std::uint32_t> specialization;
    };
    [[nodiscard]] std::vector<HirClassOverride> hir_class_method_overrides(
        semantic::DeclarationId declaration) const;
    // randomize() with pre_randomize and post_randomize as generated code
    // (IEEE 1800-2023 18.6.1).
    [[nodiscard]] std::vector<HirClassOverride>
    hir_randomize_callback_classes(support::SymbolId name) const;
    [[nodiscard]] bool lower_hir_randomize_callback(
        semantic::SourceSpanId source, RegisterId object,
        const std::vector<HirClassOverride>& classes, std::string_view name);
    [[nodiscard]] bool lower_hir_randomize_member_callbacks(
        semantic::SourceSpanId source, RegisterId receiver, RegisterId count,
        const std::vector<HirClassOverride>& classes, std::string_view name);
    // `p.kill()` (IEEE 1800-2023 9.7), with the runtime told when the
    // killing process goes on after it.
    void lower_hir_process_kill(RegisterId receiver);
    [[nodiscard]] bool lower_hir_randomize_with_callbacks(
        semantic::ExpressionId expression, RegisterId receiver,
        ClassMethodCall solve);
    // The classes of the design element instances whose objects a call of
    // method `declaration` reaches when the call site does not know the
    // instance (`top.u.h.f()`): each instance has a class of its own (IEEE
    // 1800-2023 6.22), so the call tests the object against each. Empty
    // when `specialization` already is one instance's class.
    // The class of the instance whose variable a hierarchical receiver
    // (`top.u.h`) names, when method `declaration` belongs to a class of a
    // design element instance (IEEE 1800-2023 6.22, 23.6): such a handle
    // holds objects of that instance's classes only.
    [[nodiscard]] std::optional<std::uint32_t>
    hir_class_receiver_instance_specialization(
        semantic::DeclarationId declaration,
        std::optional<std::uint32_t> specialization,
        std::optional<semantic::ExpressionId> receiver) const;
    [[nodiscard]] std::vector<HirClassOverride> hir_class_instance_candidates(
        semantic::DeclarationId declaration,
        std::optional<std::uint32_t> specialization,
        const std::string& identity) const;
    // A non-static class function call lowered as a subroutine, dispatched
    // on the receiver's class; none when the call needs the runtime path.
    [[nodiscard]] std::optional<HirClassCallResult>
    lower_hir_class_function_call(
        semantic::ExpressionId expression,
        const HirClassMethodProfile& profile,
        std::optional<RegisterId> receiver);
    // Undo a partly lowered call: drop its operations and the call and
    // frame-push sites recorded past `mark`, and unqueue frames created
    // since `frames`.
    void rollback_hir_lowering(std::size_t mark, std::size_t frames);
    // A class outside the UVM library whose construction can be lowered
    // (8.7): its bases are too, and a parameterized class or base is
    // constructed in `specialization` (8.25).
    [[nodiscard]] const semantic::sv::ClassDeclaration*
    hir_lowerable_constructor_class(std::string_view identity,
        std::optional<std::uint32_t> specialization = std::nullopt) const;
    [[nodiscard]] bool hir_class_derives_from_uvm(
        std::string_view identity) const;
    // Whether `identity` names a declaration of the governed UVM library
    // (a class, a specialization of one or a member of one whose recorded
    // role is not none), or a native UVM service (`@uvm-...`) of a design
    // that declares the library.
    [[nodiscard]] bool hir_uvm_library_identity(
        std::string_view identity) const;
    mutable std::optional<bool> hir_uvm_library_declared_;
    // The recorded role (support::UvmRole) of the class, specialization or
    // class member `identity` names; none outside the governed library.
    [[nodiscard]] support::UvmRole hir_uvm_role(
        std::string_view identity) const;
    // The class `identity` names by its canonical or declaration identity,
    // or through a specialization of it.
    [[nodiscard]] const semantic::sv::ClassDeclaration* hir_uvm_role_class(
        std::string_view identity) const;
    // Whether the class `identity` names, or a class of its base chain, has
    // the role `role`.
    [[nodiscard]] bool hir_class_chain_has_uvm_role(
        std::string_view identity, support::UvmRole role) const;
    // Whether a method of a class deriving from the UVM library is run by
    // the simulation's UVM services rather than lowered, by declaration.
    [[nodiscard]] bool hir_uvm_method_runs_in_host(
        semantic::DeclarationId declaration,
        std::string_view owner_identity) const;
    mutable std::unordered_map<std::uint32_t, bool> hir_uvm_host_methods_;
    // The specialization identity a runtime call of the class static method
    // `identity` carries (ClassStaticMethodCall::class_specialization): the
    // specialization the call runs in, whose static properties and static
    // methods it uses (IEEE 1800-2023 8.25.1), the default one of the
    // declaring class when the call names none; empty for a runtime service.
    [[nodiscard]] std::string hir_static_call_specialization(
        std::string_view identity, semantic::DeclarationId declaration,
        std::optional<std::uint32_t> specialization) const;
    // The class type `$cast` checks its destination `target` against: the
    // specialization the destination's type names when that specialization
    // is a type of its own (a parameterized class, or the class of one
    // generated scope; IEEE 1800-2023 8.16, 8.25), else `declared`.
    [[nodiscard]] std::string hir_cast_target_identity(
        semantic::ExpressionId target, std::string declared) const;
    // Run the constructor of `declaration` on `receiver` with the call
    // actuals: the explicit constructor body, or the implicit base
    // construction and property initializers.
    [[nodiscard]] bool lower_hir_class_construction(
        const semantic::sv::ClassDeclaration& declaration,
        RegisterId receiver,
        std::span<const semantic::sv::TaskAssociation> actuals,
        semantic::SourceSpanId source,
        std::optional<std::uint32_t> specialization = std::nullopt);
    // The specialization of the base of the class whose constructor the
    // active frame runs.
    [[nodiscard]] std::optional<std::uint32_t>
    hir_constructor_base_specialization() const;
    // The property initializers of `declaration` other than literals, which
    // the object's descriptor holds (8.7).
    [[nodiscard]] bool lower_hir_class_property_initializers(
        const semantic::sv::ClassDeclaration& declaration,
        RegisterId receiver);
    // The initializer of static property `property` of `specialization`,
    // written to that specialization's property (8.9, 8.25).
    [[nodiscard]] bool lower_hir_class_static_property_initializer(
        std::uint32_t specialization,
        const semantic::sv::SpecializedClassProperty& property);
    // Before a constructor body without `super.new(...)`: the base class's
    // implicit construction and this class's property initializers.
    [[nodiscard]] bool lower_hir_constructor_prologue(
        semantic::DeclarationId callable,
        std::span<const semantic::StatementId> statements);
    // `super.new(...)` in a lowered constructor body.
    [[nodiscard]] bool lower_hir_base_constructor_call(
        semantic::StatementId statement);
    // The class whose construction `identity` starts in a lowered
    // constructor chain: a class of the UVM library is the chain's last
    // step, else the lowerable class (hir_lowerable_constructor_class).
    [[nodiscard]] const semantic::sv::ClassDeclaration*
    hir_construction_step_class(std::string_view identity,
        std::optional<std::uint32_t> specialization) const;
    // The constructor of UVM library class `library` on `receiver`, reached
    // from a lowered constructor chain: its actuals go to the simulation's
    // UVM services, which make the library's base state (IEEE 1800.2-2020
    // 5.3.2, 13.1.2).
    [[nodiscard]] bool lower_hir_uvm_library_construction(
        const semantic::sv::ClassDeclaration& library, RegisterId receiver,
        std::span<const semantic::sv::TaskAssociation> actuals,
        std::optional<std::uint32_t> specialization);
    // A factory create (`T::type_id::create`) or the run's test creation
    // whose object's constructor chain the process runs itself: the runtime
    // allocates the object, then the chain of the class it chose runs on it
    // with the create's name and parent (IEEE 1800.2-2020 8.2.4.2, F.3.1.2).
    [[nodiscard]] std::optional<RegisterId> lower_hir_uvm_lowered_create(
        semantic::ExpressionId expression,
        const HirClassMethodProfile& profile, std::size_t expected_width);
    // Whether the base chain of class `identity` reaches the library's
    // uvm_component.
    [[nodiscard]] bool hir_class_is_uvm_component(
        std::string_view identity) const;
    // Whether the simulation's UVM services build an object of class
    // `identity` instead of its constructor chain: a native service, or a
    // UVM library class that is, or derives from, the library's uvm_object.
    // Another library class runs its own constructors (IEEE 1800-2023 8.7).
    [[nodiscard]] bool hir_uvm_native_class(std::string_view identity) const;
    // Value-container properties of `this` cached in container registers
    // while a class function or constructor body is lowered (none for a
    // task, which may suspend).
    struct HirClassContainerCache {
        ContainerRegisterId value { };
        std::string identity;
        semantic::DeclarationId declaration;
    };
    std::vector<HirClassContainerCache> hir_class_container_caches_;
    // Cache the container properties of the class owning `callable` for a
    // body that runs on `receiver`.
    void cache_hir_class_container_properties(
        semantic::DeclarationId callable, RegisterId receiver);
    // A value-container property (`obj.v`) materialized in a container
    // register: the cache of `this`, or a copy read from `receiver` that
    // store_hir_class_value_container writes back after a change.
    struct HirClassContainerAccess {
        HirStaticContainerValue container;
        std::optional<RegisterId> receiver;
        std::string identity;
        semantic::DeclarationId declaration;
    };
    // Writes back each cached `this` array the operations from `mark` on
    // change, while a callback watches (IEEE 1800-2023 38.36.1).
    void write_back_changed_hir_class_caches(std::size_t mark);
    // Records the container type of each array property of a class and
    // its bases (ElaboratedDesign::class_container_types).
    void record_class_container_types(std::string_view specialization) const;
    // The kernel's container type of value-container property `identity`
    // as access `access` reaches it through `receiver` (none: `this` or the
    // running method's object): the type the specialization of its
    // declaring class gives it (IEEE 1800-2023 8.25).
    [[nodiscard]] std::optional<ContainerType> hir_class_value_container_type(
        std::string_view identity, semantic::ExpressionId access,
        std::optional<semantic::ExpressionId> receiver) const;
    // The same in declaring specialization `specialization` (none: the
    // class's default specialization).
    [[nodiscard]] std::optional<ContainerType>
    hir_class_specialized_container_type(std::string_view identity,
        std::optional<std::uint32_t> specialization) const;
    // The property `declaration` (of a class) as the specialization of its
    // declaring class `specialization` (none: the class's default) holds
    // it; null when there is none.
    [[nodiscard]] const semantic::sv::SpecializedClassProperty*
    hir_class_specialized_property(semantic::DeclarationId declaration,
        std::optional<std::uint32_t> specialization) const;
    // Its type as access `access` reaches it through `receiver` (none:
    // `this`, the running method's object or a static selection), or
    // `declared` when no specialization holds it (IEEE 1800-2023 8.25).
    [[nodiscard]] const semantic::sv::TypeReference& hir_class_property_type(
        const semantic::sv::TypeReference& declared,
        semantic::DeclarationId declaration, semantic::ExpressionId access,
        std::optional<semantic::ExpressionId> receiver) const;
    // A value-container property of an object: `@sv-container-property:<id>`
    // of a handle, or a structure property held as a value container
    // (`obj.s`, IEEE 1800-2017 7.2, 8.4), reached by `access`.
    struct HirClassContainerPlace {
        semantic::ExpressionId receiver;
        std::string identity;
        semantic::ExpressionId access;
    };
    [[nodiscard]] std::optional<HirClassContainerPlace>
    hir_class_container_place(semantic::ExpressionId expression) const;
    struct HirClassThisValueProperty {
        std::string identity;
        semantic::DeclarationId declaration;
        runtime::simir::ContainerType type;
    };
    [[nodiscard]] std::optional<HirClassThisValueProperty>
    hir_class_this_value_property(semantic::ExpressionId expression) const;
    // Property `identity` of the object `receiver` names, read by access
    // `access`, in the type its specialization gives it.
    [[nodiscard]] std::optional<HirClassContainerAccess>
    lower_hir_class_value_container(semantic::ExpressionId receiver,
        std::string_view identity, semantic::ExpressionId access,
        bool load = true);
    // The value-container type of an instance property that is a queue,
    // dynamic, associative or one-dimensional fixed array of class handles;
    // its handles stay in the class heap and each access copies them.
    [[nodiscard]] std::optional<ContainerType> hir_class_handle_container_type(
        std::string_view identity) const;
    [[nodiscard]] std::optional<HirClassContainerAccess>
    lower_hir_class_handle_container(
        semantic::ExpressionId receiver, std::string_view identity,
        bool load = true);
    // Read the property into the access's register: for an access lowered
    // with `load` false, once the operands used with it are evaluated (a
    // function they call may change the property).
    void load_hir_class_value_container(const HirClassContainerAccess& access);
    // `pop_front()` or `pop_back()` of a queue of strings (IEEE 1800-2023
    // 7.10.2.4, 7.10.2.5): the queue is an object or variable, a property
    // of an object, or an element or member of another value.
    struct HirStringQueuePop {
        bool back { };
        semantic::ExpressionId receiver;
        std::optional<HirContainerObjectBinding> object;
        std::string class_identity;
        std::optional<HirSvValuePath> path;
    };
    [[nodiscard]] std::optional<HirStringQueuePop> hir_string_queue_pop(
        semantic::ExpressionId expression) const;
    void store_hir_class_value_container(const HirClassContainerAccess& access);
    // lower_hir_statement without the cache store and reload around a
    // statement that can suspend.
    [[nodiscard]] bool lower_hir_statement_unsuspended(
        semantic::StatementId statement);
    // Store the cached properties back to the object, and reload them.
    void flush_hir_class_container_caches();
    void reload_hir_class_container_caches();
    // Class function calls are lowered as subroutines unless a retry of the
    // process turned this off; the flag below records that one was.
    bool lower_class_functions_ { true };
    bool class_functions_lowered_ { };
    // Class functions whose bodies failed to lower in this process; a
    // retry leaves only calls to them (or to a dispatch reaching them) to
    // the runtime.
    std::unordered_set<std::uint32_t> hir_failed_class_functions_;
    std::unordered_set<std::uint32_t> hir_interpreted_class_functions_;
    [[nodiscard]] bool hir_class_function_interpreted(
        semantic::DeclarationId declaration) const;
    // Whether `declaration` is a class function other than a constructor.
    [[nodiscard]] bool hir_class_function_declaration(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] std::optional<Process> lower_hir_process_body_attempts(
        const HirProcessDescription& description,
        frontend::Language language,
        std::string_view hierarchy);
    [[nodiscard]] std::optional<Process> lower_hir_process_body_once(
        const HirProcessDescription& description,
        frontend::Language language,
        std::string_view hierarchy);
    struct HirInterfaceFunctionProfile {
        semantic::DeclarationId declaration;
        InterfaceReceiver receiver;
        // The lexical scope the receiver name is written in.
        semantic::ScopeId scope;
    };
    [[nodiscard]] std::optional<HirInterfaceFunctionProfile>
    hir_interface_function_profile(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // The resolution by the receiver's text that the one above verifies
    // and falls back to (gate BE H3: deleted at H6).
    [[nodiscard]] std::optional<HirInterfaceFunctionProfile>
    hir_interface_function_profile_by_text(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    struct HirCallableType {
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        bool automatic { true };
        bool string { };
        std::optional<ContainerType> container;
    };
    // The implicit initial value of a VHDL object declared without an
    // initial value, or of an out variable formal (IEEE 1076-2008 6.4.2.3,
    // 14.6 b) 5)): its subtype's leftmost value, each subelement's for a
    // composite. `captured`: an INTEGER or REAL subtype's left bound its
    // declaration's elaboration captured, read at run time; else `value`.
    struct HirVhdlImplicitDefault {
        std::optional<RegisterId> captured;
        PackedLogic4 value;
    };
    // Loads the initial value of a callable formal its call passes no value
    // in (`destination`, the frame register): a VHDL out variable formal's
    // implicit initial value (14.6 b) 5)); the result variable's default
    // otherwise. Read in the formal's own unit.
    void load_hir_formal_default(semantic::DeclarationId formal,
        const HirRuntimeBinding& binding, RegisterId destination);
    // `literals`: the enumeration literals of the subtype's type, if any.
    [[nodiscard]] HirVhdlImplicitDefault hir_vhdl_implicit_default(
        const semantic::CompiledDeclarationView& declaration,
        const HirRuntimeBinding& binding,
        std::vector<std::string>* literals = nullptr);
    // The left bound of a captured enumeration range as a value of the
    // type: `width` bits of `domain` (6.4.2.3).
    [[nodiscard]] RegisterId hir_vhdl_captured_enumeration_left(
        const HirVhdlCapturedScalarRange& captured, std::size_t width,
        frontend::ValueDomain domain);
    // The value each element of a shaped array starts at (6.4.2.3): its
    // static default, or one with the bounds its element subtype's
    // elaboration captured.
    [[nodiscard]] RegisterId load_hir_vhdl_shaped_element_default(
        const HirVhdlShapedProfile& profile);
    // The check of an enumeration `value` against a captured range of its
    // subtype (10.6.2.1, 4.2.2.1); `object` names the target.
    void emit_hir_vhdl_captured_enumeration_check(
        const HirVhdlCapturedScalarRange& captured, RegisterId value,
        std::string_view object, const frontend::SourceSpan& span);
    // The default of a composite `subtype` (`width` bits, `domain`) some of
    // whose scalar subelements have an INTEGER or REAL range captured at
    // run time: `static_default` (or, without one, each element's own
    // static default) with each such subelement at its captured left bound
    // (6.4.2.3, R57-P4); nullopt when no subelement has one.
    [[nodiscard]] std::optional<RegisterId> hir_vhdl_captured_composite_default(
        const semantic::vhdl::SubtypeIndication& subtype, std::size_t width,
        frontend::ValueDomain domain,
        const std::optional<PackedLogic4>& static_default,
        std::size_t depth = 0U);
    // The default value of a VHDL record, array or REAL subtype (IEEE
    // 1076-2008 6.4.2.3); other scalars return nullopt unless `scalar`.
    [[nodiscard]] std::optional<PackedLogic4> hir_vhdl_default_value(
        const semantic::vhdl::SubtypeIndication& subtype, std::size_t width,
        std::size_t depth = 0U, bool scalar = false) const;
    // The bounds of a REAL subtype (IEEE 1076-2008 5.2.5), lowest first:
    // its range constraint when the bounds fold, otherwise REAL's range.
    // Not a REAL subtype or unfoldable bounds return nullopt.
    [[nodiscard]] std::optional<std::pair<double, double>>
    hir_vhdl_real_range(const semantic::vhdl::SubtypeIndication& subtype) const;
    [[nodiscard]] std::optional<double> hir_vhdl_constant_real(
        semantic::ExpressionId expression, std::size_t depth = 0U) const;
    // VHDL ordering of one-dimensional discrete arrays of equal length
    // (IEEE 1076-2008 9.2.3), lexicographic from the left element. `values`
    // receives the lowered operands, in their written order.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_array_ordering(
        const semantic::vhdl::Expression& source,
        std::array<RegisterId, 2U>* values = nullptr);
    [[nodiscard]] std::optional<HirCallableType> hir_callable_type(
        semantic::DeclarationId declaration,
        std::size_t contextual_width = 0U,
        bool allow_null_vhdl_array = false) const;
    [[nodiscard]] std::optional<HirCallableResolution>
    resolve_hir_vhdl_function_call(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::size_t contextual_width) const;
    // The operation the operator lowering applies to a VHDL operator node
    // (gate BD2 E7.1): typing's stored predefined operation (12.5,
    // applied_operator); for a native operator of a precompiled standard
    // package (a declared one of the design is lowered as a call), the
    // operation its symbol denotes within the package's family; for a node
    // typing left undecided, the one transitional decision (traced on
    // vhdl-operator-undecided, deleted at E7.2): the symbol's predefined
    // operation when analysis stored no explicitly declared function of the
    // designator on the operator name, else none (no lookup by spelling).
    // none for any node that is no operator.
    [[nodiscard]] semantic::vhdl::PredefinedOperation vhdl_operator_operation(
        const semantic::vhdl::Expression& node) const;
    // The operator symbol of vhdl_operator_operation's operation (none when
    // it is none): the identity every VHDL operator decision of the
    // lowering reads.
    [[nodiscard]] support::VhdlOperator hir_vhdl_operator(
        const semantic::vhdl::Expression& node) const;
    // The callee the typing of the call's analyzed unit stored (IEEE
    // 1076-2019 12.5); the context width does not enter it. With
    // `check_lengths`, none when an actual's length differs from its
    // constrained formal's (the call is reported, not lowered).
    [[nodiscard]] std::optional<HirCallableResolution>
    compute_hir_vhdl_function_call(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        bool check_lengths = true) const;
    // Whether a VHDL function call is not lowered only because an actual's
    // length differs from that of its constrained formal (IEEE 1076-2008
    // 4.2.2.1, 14.6): the stored callee is still the call's subprogram, and
    // the call is a length mismatch (FSIM-ELAB-VHARRAY-006), never a call
    // that matches no overload.
    [[nodiscard]] bool hir_vhdl_function_call_length_misfit(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // Whether the length of one of a call's actuals, a slice or an object,
    // is not locally static (it depends on a generic, 9.4.2). A mismatch of
    // such a length with the formal's fails when the call executes (14.6);
    // only locally static lengths are compared at elaboration.
    [[nodiscard]] bool hir_vhdl_actual_length_deferred(
        std::span<const semantic::ExpressionId> actuals) const;
    // compute_hir_vhdl_function_call, less a native callee (no body).
    [[nodiscard]] std::optional<HirCallableResolution>
    native_filtered_hir_vhdl_function_call(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope) const;
    // resolve_hir_vhdl_function_call results, kept with
    // hir_vhdl_expression_subtype's and under its conditions. The cache
    // travels with its unit (HirUnitCaches); `unit` also names the unit
    // an entry was computed in, so an entry never answers for another
    // (a derived parameter unit's formals differ, K4 B3).
    struct HirVhdlFunctionCallCacheEntry {
        semantic::ScopeId scope;
        semantic::ScopeId process_scope;
        std::size_t contextual_width { };
        std::optional<std::size_t> callable;
        const semantic::SpecializedHirUnit* unit { };
        std::optional<HirCallableResolution> result;
    };
    mutable std::unordered_map<std::uint32_t,
        std::vector<HirVhdlFunctionCallCacheEntry>>
        hir_vhdl_function_call_cache_;
    mutable std::size_t hir_vhdl_function_call_cache_entries_ { };
    // The procedure the typing of the call stored (12.5); with
    // `check_lengths`, none when an actual's length differs from its
    // constrained formal's.
    [[nodiscard]] std::optional<HirCallableResolution>
    resolve_hir_vhdl_procedure_call(
        semantic::StatementId statement,
        semantic::ScopeId process_scope,
        bool check_lengths = true) const;
    // The resolution among `candidates` that denotes the callee the typing
    // of a call stored (IEEE 1076-2019 12.5): that subprogram, a 4.9 copy
    // of it, or, with `protected_methods`, the protected type body's
    // subprogram that completes the stored method declaration (5.6.3).
    [[nodiscard]] std::optional<HirCallableResolution>
    hir_vhdl_stored_candidate(
        std::span<const HirCallableResolution> candidates,
        semantic::DeclarationId stored,
        bool protected_methods) const;
    [[nodiscard]] std::optional<std::vector<semantic::ExpressionId>>
    bind_hir_function_actuals(
        semantic::ExpressionId expression,
        semantic::DeclarationId declaration) const;
    [[nodiscard]] bool can_lower_hir_function_call(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::unordered_set<std::uint32_t>& visiting,
        bool string_result = false) const;
    struct HirDpiFunctionActual {
        semantic::ExpressionId expression;
        std::string name;
        frontend::PortDirection direction {
            frontend::PortDirection::Unknown
        };
        std::size_t width { };
        frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
        bool signed_value { };
        frontend::SystemVerilogScalarKind scalar {
            frontend::SystemVerilogScalarKind::None
        };
        // An unpacked array or structure formal, open or sized (IEEE
        // 1800-2023 35.5.6, 35.5.6.1, H.7.8): the actual's container type;
        // `width` is all its elements' bits, leftmost element most
        // significant.
        std::optional<runtime::simir::ContainerType> open_array;
        // A dynamic array or queue actual of an open-array formal of any
        // direction: its first dimension has its run-time size, and its
        // bits pass as a bit stream (`width` is 0).
        bool runtime_extent { };
        // An array of strings (IEEE 1800-2023 35.5.6, H.7.4): the number
        // of elements, each passed as one string actual, leftmost first;
        // `open_array` is the actual's container type. 0 for any other
        // formal.
        std::size_t string_elements { };
    };
    // Why a DPI import has no profile, when its types are illegal (IEEE
    // 1800-2023 35.5.5, 35.5.6): the diagnostic code and message.
    struct HirDpiIssue {
        std::string code;
        std::string message;
    };
    struct HirDpiFunctionProfile {
        std::string linkage_name;
        // The import's origin, its identity for the VPI (37.40).
        semantic::OriginId origin;
        // The scope of the import's declaration.
        semantic::ScopeId owner_scope;
        std::vector<HirDpiFunctionActual> actuals;
        std::size_t result_width { };
        frontend::ValueDomain result_domain {
            frontend::ValueDomain::Unknown
        };
        bool result_signed { };
        frontend::SystemVerilogScalarKind result_scalar {
            frontend::SystemVerilogScalarKind::None
        };
        // A string result (`result_domain` String): it returns in a
        // string register, and the destination is a placeholder.
        bool result_string { };
        // A task or void function: the destination is a placeholder.
        bool result_void { };
        bool task { };
        // The C signature the foreign service calls through: the types of
        // the formals, the type of the result, and whether the import is a
        // context import.
        std::vector<runtime::simir::DpiArgumentType> arguments;
        support::DpiCTypeCode result_code { support::DpiCTypeCode::none };
        bool context { };
        // The role of a hidden import of a unit's export service, and, for
        // its argument and result imports, the export's result and the flow
        // of each formal.
        support::DpiHiddenImportRole hidden_role {
            support::DpiHiddenImportRole::none };
        bool export_result { };
        std::vector<support::DpiExportFlow> export_flows;
    };
    // The DPI import a call names, in the unit or its compilation unit.
    [[nodiscard]] const semantic::sv::DpiDeclaration* hir_dpi_import(
        std::string_view name,
        std::optional<semantic::ScopeId> scope = std::nullopt) const;
    [[nodiscard]] std::optional<HirDpiFunctionProfile> hir_dpi_profile(
        const semantic::sv::DpiDeclaration& declaration,
        std::span<const semantic::ExpressionId> actuals,
        HirDpiIssue* issue = nullptr) const;
    [[nodiscard]] std::optional<HirDpiFunctionProfile>
    hir_dpi_function_profile(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        HirDpiIssue* issue = nullptr) const;
    // Emit the call boundary of a DPI import; the destination register.
    // A string result is written to `string_result`.
    // The hidden task that serves a context import's DPI export calls in
    // this unit, if it has exports.
    [[nodiscard]] const semantic::sv::Declaration* hir_dpi_export_hook(
        semantic::ScopeId scope) const;
    bool lowering_dpi_export_hook_ { };
    // The hidden task that serves the pending export call when the call
    // chain's scope is this unit's (a package's, or an instance's), if the
    // unit has exports.
    [[nodiscard]] const semantic::sv::Declaration* hir_dpi_export_step_hook(
        semantic::UnitId unit) const;
    // The foreign arm of a service loop: serves an export call in another
    // scope by running the step task of every other scope that declares
    // exports (IEEE 1800-2023 35.5.3).
    [[nodiscard]] bool lower_hir_dpi_export_foreign();
    // The foreign arm's steps of the generate blocks that declare exports.
    [[nodiscard]] bool lower_hir_dpi_block_exports_foreign();
    // Whether some generate block of the design declares DPI exports, so
    // that its service hook exists (IEEE 1800-2023 35.7).
    [[nodiscard]] bool hir_dpi_block_hooks_exist() const;
    mutable std::optional<bool> dpi_block_hooks_exist_;
    // Whether some unit of the design declares a DPI export step hook
    // (decided once per lowerer, like dpi_block_hooks_exist_).
    [[nodiscard]] bool hir_dpi_step_hooks_exist() const;
    mutable std::optional<bool> dpi_step_hooks_exist_;
    // The instance the first task-call statement lowered next runs in.
    InterfaceReceiver hir_task_receiver_override_;
    [[nodiscard]] std::optional<RegisterId> emit_hir_dpi_call(
        const HirDpiFunctionProfile& profile,
        const frontend::SourceSpan& span,
        std::optional<StringRegisterId> string_result = std::nullopt);
    // A call of a DPI import whose result is a string (IEEE 1800-2023
    // 35.5.5, H.7.4).
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_dpi_string_call(
        semantic::ExpressionId expression);
    // A task-call statement naming a DPI task or function; nullopt when
    // the statement names no DPI import.
    [[nodiscard]] std::optional<bool> lower_hir_dpi_call_statement(
        semantic::StatementId statement_id, std::string_view name,
        std::span<const semantic::sv::TaskAssociation> arguments,
        const frontend::SourceSpan& span,
        semantic::ScopeId scope);
    [[nodiscard]] bool can_lower_hir_dpi_function_call(
        semantic::ExpressionId expression,
        semantic::ScopeId process_scope,
        std::unordered_set<std::uint32_t>& visiting) const;
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_dpi_function_call(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    // A call of a system task or function registered by a foreign (VPI)
    // library. The call boundary names its site and arguments; a task's
    // result bit requests that the simulation finish.
    [[nodiscard]] const UserSystemTask* hir_user_system_task(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_user_system_call(
        const UserSystemTask& task,
        std::span<const std::optional<semantic::ExpressionId>> arguments,
        const frontend::SourceSpan& span);
    // The generated concurrent-property monitor calls of an assertion
    // process (runtime::simir::SvaOperation).
    [[nodiscard]] std::optional<RegisterId> lower_hir_sva_call(
        const semantic::sv::Expression& call, std::size_t expected_width);
    // The assertion control call (type, directive, "name"): the assertion
    // control word of the concurrent assertion or expect statement the
    // frontend generated the call for.
    [[nodiscard]] std::optional<RegisterId> lower_hir_assertion_control_call(
        const semantic::sv::Expression& call);
    // The assertion control word (IEEE 1800-2023 20.11, sva::control_on and
    // the bits after it) of the assertion this process names by assertion
    // type, directive type and its names (see hir_assertion_control_name),
    // read into a 32-bit register. Each distinct assertion of a process is
    // one control site of it, recorded as data in the process's
    // ProcessAssertionControls (gate BE R5).
    [[nodiscard]] RegisterId lower_assertion_control_read(
        std::uint32_t type, std::uint32_t directive,
        const HirAssertionControlName& name);
    // The names of an assertion labelled `label` below the scope of this
    // process: the enclosing task or function and named blocks, outermost
    // first, and the label (empty for an unlabelled assertion). They name no
    // instance, so instances of one module share the lowered process.
    [[nodiscard]] HirAssertionControlName hir_assertion_control_name(
        std::string_view label) const;
    // The assertion controls this process records (gate BE R5).
    [[nodiscard]] ProcessAssertionControls& hir_process_assertion_controls();
    // The list items of an assertion control task call (20.11), resolved
    // to occurrences: false (reported) when an item names no scope or
    // assertion the hierarchy can hold.
    [[nodiscard]] bool hir_assertion_control_list_items(
        std::span<const semantic::sv::TaskAssociation> arguments,
        std::string_view task, std::vector<ProcessAssertionControls::Item>& items);
    // Skip what follows unless bit `bit` of the control word `word` is set:
    // the branch whose false target patch_assertion_control_gate sets.
    [[nodiscard]] InstructionIndex emit_assertion_control_gate(
        RegisterId word, std::uint32_t bit);
    void patch_assertion_control_gate(
        InstructionIndex gate, InstructionIndex target);
    // A violation report of a unique, unique0 or priority if or case
    // (assertion type `type`: 32, 64 or 128, Table 20-6): unless the
    // assertion controls switched its reports off, a pending violation
    // report on the process's report queue, which matures and reports
    // `message` as a warning in the Observed region unless a flush point or
    // a Kill clears it first (IEEE 1800-2023 12.4.2.1, 12.5.3.1, 20.11).
    void emit_violation_report(std::uint32_t type, std::string message,
        const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<RegisterId> lower_hir_function_call(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    struct HirFunctionCallValue {
        std::optional<RegisterId> packed;
        std::optional<HirStaticContainerValue> container;
    };
    // The parameter facts a function call's actuals give its formals, by
    // formal position: the call's frame key and its derived parameter unit
    // (K4 B3) come from them, and so does a shape proof's.
    struct HirVhdlFunctionActualShapes {
        std::vector<std::pair<std::size_t, std::int64_t>>
            static_integer_actuals;
        std::vector<std::pair<std::size_t,
            std::vector<std::optional<HirPackedRange>>>>
            ranges;
        std::vector<std::pair<std::size_t,
            std::vector<semantic::vhdl::ElementConstraint>>>
            element_constraints;
    };
    [[nodiscard]] HirVhdlFunctionActualShapes hir_vhdl_function_actual_shapes(
        semantic::DeclarationId body,
        const std::vector<semantic::DeclarationId>& formals,
        const std::vector<semantic::ExpressionId>& actuals) const;
    // The static index range a STRING formal of unconstrained subtype
    // `formal_subtype` takes from `actual` (IEEE 1076-2008 4.2.2.2): the
    // actual's constraint, a function result's, or 1 to the length of a
    // predefined concatenation or static value.
    [[nodiscard]] std::optional<HirPackedRange> hir_vhdl_string_actual_range(
        const semantic::vhdl::SubtypeIndication& formal_subtype,
        semantic::ScopeId formal_scope, semantic::ExpressionId actual) const;
    [[nodiscard]] std::optional<HirFunctionCallValue>
    lower_hir_function_call_value(
        semantic::ExpressionId expression,
        std::size_t expected_width);
    [[nodiscard]] std::optional<HirStaticContainerValue>
    lower_hir_container_function_call(semantic::ExpressionId expression);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_callable_actual(
        semantic::ExpressionId actual,
        semantic::DeclarationId formal,
        std::size_t expected_width);
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_string_function_call(semantic::ExpressionId expression);
    // Evaluates, for their effects, the function calls of a VHDL expression
    // whose value a lowering knows without evaluating it (a null array
    // value, F-K-V125): each call runs (IEEE 1076-2008 9.1, 9.3.4,
    // 10.6.2.1) and its value is not used. Lowers nothing for an
    // expression that calls no function; false when a call is not lowered.
    [[nodiscard]] bool lower_hir_vhdl_discarded_value(
        semantic::ExpressionId expression);
    // Whether a VHDL expression is a call of a declared function: a call,
    // a parameterless call written as a name, or an operator typing
    // resolved to a function (9.3.4, 12.5); not a predefined attribute.
    [[nodiscard]] bool hir_vhdl_declared_function_call(
        semantic::ExpressionId expression) const;
    // Runtime VHDL T'IMAGE(X) (quoted character literals) and TO_STRING,
    // TO_HSTRING and TO_OSTRING of a runtime value (IEEE 1076-2008 5.7,
    // 16.2). `type_prefix` names T for 'IMAGE; vector_format selects the
    // digit grouping for an array value.
    // 'EVENT of a statically indexed element of `signal`, given the
    // signal's own 'EVENT register.
    // Typed VHDL file READ/WRITE of one element through its text image.
    enum class HirVhdlFileImageResult : std::uint8_t {
        lowered,
        unsupported,
        failed,
    };
    [[nodiscard]] HirVhdlFileImageResult lower_hir_vhdl_file_image(
        bool write, RegisterId handle,
        const semantic::vhdl::SubtypeIndication& element,
        semantic::ExpressionId value,
        std::optional<semantic::ExpressionId> length,
        const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_element_event(
        semantic::ExpressionId element, SignalId signal,
        RegisterId signal_event, const frontend::SourceSpan& span,
        bool report_failure = true);
    // A local VHDL constant of a multi-bit logic vector subtype, held in
    // process-local storage like a variable so it can be indexed.
    [[nodiscard]] bool hir_vhdl_local_vector_constant(
        const semantic::vhdl::Declaration& declaration) const;
    // The static text of E'SIMPLE_NAME, E'PATH_NAME or E'INSTANCE_NAME for
    // a named entity E in the current instance (IEEE 1076-2008 16.2.5).
    [[nodiscard]] std::optional<std::string> hir_vhdl_path_attribute(
        semantic::ExpressionId expression) const;
    // The 'PATH_NAME (or, with `instance`, 'INSTANCE_NAME) text of `name`
    // declared by `declaration`, or of a block, process or package that
    // `prefix_text` names in `prefix_scope`.
    // `prefix_name`: what analysis stored the prefix denotes (construct,
    // library unit); the text is only verified (gate BE H6).
    [[nodiscard]] std::optional<std::string> hir_vhdl_path_text(
        const std::string& name, bool instance,
        std::optional<semantic::DeclarationId> declaration,
        std::optional<std::string_view> prefix_text,
        semantic::ScopeId prefix_scope,
        const semantic::vhdl::Name* prefix_name = nullptr) const;
    [[nodiscard]] std::optional<std::string> hir_vhdl_path_text_keyed(
        const std::string& name, bool instance,
        std::optional<semantic::DeclarationId> declaration,
        std::optional<std::string_view> prefix_text,
        semantic::ScopeId prefix_scope,
        const semantic::vhdl::Name* prefix_name) const;
    // Verify mode only: the old walk over the hierarchy text.
    [[nodiscard]] std::optional<std::string> hir_vhdl_path_text_by_text(
        const std::string& name, bool instance,
        std::optional<semantic::DeclarationId> declaration,
        std::optional<std::string_view> prefix_text,
        semantic::ScopeId prefix_scope) const;
    // Whether a VHDL expression is a CHARACTER value (a character literal or
    // an object of type CHARACTER).
    [[nodiscard]] bool hir_vhdl_character_expression(
        semantic::ExpressionId value) const;
    // A non-empty aggregate of positional CHARACTER elements.
    [[nodiscard]] bool hir_vhdl_positional_character_aggregate(
        const semantic::vhdl::Expression& aggregate) const;
    // Whether a VHDL expression is of type TIME (or DELAY_LENGTH), including
    // folded time literals and NOW.
    [[nodiscard]] bool hir_vhdl_time_expression(
        semantic::ExpressionId value) const;
    // Append the runtime text of a TIME value written in the unit whose
    // index in fs..hr is unit_index (fs for 'IMAGE) to `target`.
    // The index in support::vhdl_time_units of the TIME unit whose value a
    // static UNIT expression has (IEEE 1076-2008 5.2.6: UNIT shall equal one
    // of the units of TIME); nullopt when it is not static or no unit.
    [[nodiscard]] std::optional<std::uint32_t> hir_vhdl_time_unit_index(
        semantic::ExpressionId unit) const;
    [[nodiscard]] bool append_hir_vhdl_time_text(StringRegisterId target,
        semantic::ExpressionId value, std::uint32_t unit_index);
    // The same with a UNIT known only at run time (`get_time_unit(v)`,
    // 5.2.6, 16.4): the unit of TIME whose value UNIT has is selected when
    // the text is made; a value that is no unit of TIME is a failure.
    [[nodiscard]] bool append_hir_vhdl_time_text_runtime_unit(
        StringRegisterId target, semantic::ExpressionId value,
        semantic::ExpressionId unit, const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_vhdl_runtime_image(
        semantic::ExpressionId value,
        std::optional<semantic::ExpressionId> type_prefix,
        runtime::simir::OutputFormat vector_format,
        bool image_quotes);
    // The image of a lowered scalar or bit/character vector value.
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_vhdl_scalar_image(
        RegisterId value, std::size_t width,
        const semantic::vhdl::TypeDefinition* definition, bool builtin_array,
        support::StandardDeclaration standard, bool real_value,
        runtime::simir::OutputFormat vector_format, bool image_quotes,
        const frontend::SourceSpan& span);
    // The STD.STANDARD base type (IEEE 1076-2019 16.3: INTEGER for NATURAL,
    // TIME for DELAY_LENGTH) a subtype indication denotes through its subtype
    // chain, by the row the terminal mark stores; none for a declared type.
    // With `base_type` false, the row the terminal mark stores itself
    // (NATURAL, DELAY_LENGTH).
    [[nodiscard]] support::StandardDeclaration hir_vhdl_standard_type(
        const semantic::vhdl::SubtypeIndication& subtype,
        bool base_type = true) const;
    // Whether a type definition is STD.STANDARD CHARACTER (IEEE 1076-2019
    // 16.3), by the shared identity classifier, never by its name.
    [[nodiscard]] bool hir_vhdl_character_type_definition(
        const semantic::vhdl::TypeDefinition& definition) const;
    // Whether a VHDL expression is a value of STD.STANDARD TIME by the type
    // compile-time typing stored (12.5); the time normalization stamps that
    // type on every literal it folds (5.2.4.1).
    [[nodiscard]] static bool hir_vhdl_standard_time_typed(
        const semantic::vhdl::Expression& expression) noexcept
    {
        return expression.type.kind
                == semantic::vhdl::TypeIdentity::Kind::standard
            && expression.type.standard == support::StandardDeclaration::time;
    }
    // Whether the family hir_vhdl_array_type_family gave is that of the
    // provided type `type` (identity, never a spelling).
    [[nodiscard]] static bool hir_vhdl_family_is(
        const std::optional<semantic::vhdl::ProvidedType>& family,
        const semantic::vhdl::ProvidedType type)
    {
        return family && type != semantic::vhdl::ProvidedType::none
            && *family == type;
    }
    // The predefined array type of STD.STANDARD (16.3) a subtype indication
    // denotes, and the subtype of its elements; none for another type.
    struct HirVhdlStandardArray {
        support::StandardDeclaration row { support::StandardDeclaration::none };
        semantic::vhdl::SubtypeIndication element;
    };
    [[nodiscard]] std::optional<HirVhdlStandardArray> hir_vhdl_standard_array(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The image of a STRING: itself, or in double quotes for 'IMAGE (IEEE
    // 1076-2019 5.7, 16.2.2).
    [[nodiscard]] StringRegisterId lower_hir_vhdl_string_image(
        StringRegisterId text, bool image_quotes);
    // The string representation of a lowered value of `subtype`, including
    // a composite one: `(e1,e2,...)` (IEEE 1076-2019 5.7).
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_vhdl_value_image(
        RegisterId value, const semantic::vhdl::SubtypeIndication& subtype,
        runtime::simir::OutputFormat vector_format, bool image_quotes,
        const frontend::SourceSpan& span);
    // T'VALUE (IEEE 1076-2019 16.2.2): the prefix of a `T'VALUE(string)`
    // call, the representation form of a composite T, and the value of T
    // whose string representation is in `text`, `width` bits wide (zero:
    // the natural width of a scalar or constrained composite).
    struct HirVhdlCompositeValueForm {
        semantic::vhdl::SubtypeIndication effective;
        // The record or array type; null for a predefined array type.
        const semantic::vhdl::TypeDefinition* definition { };
        bool record { };
        std::size_t dimensions { };
        std::optional<semantic::vhdl::SubtypeIndication> element;
        bool character_string { };
    };
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_value_attribute_prefix(semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<HirVhdlCompositeValueForm>
    hir_vhdl_composite_value_form(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The newline-separated literals of an enumeration T for T'VALUE.
    [[nodiscard]] std::optional<std::string>
    hir_vhdl_value_enumeration_literals(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    // The width of a value of a scalar or constrained representable
    // composite subtype.
    [[nodiscard]] std::optional<std::size_t> hir_vhdl_value_natural_width(
        const semantic::vhdl::SubtypeIndication& subtype) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_string_value(
        StringRegisterId text, const semantic::vhdl::SubtypeIndication& subtype,
        std::size_t width, const frontend::SourceSpan& span);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_composite_string_value(StringRegisterId text,
        const HirVhdlCompositeValueForm& form, std::size_t width,
        const frontend::SourceSpan& span);
    // The image of a composite value that has no scalar subelements.
    [[nodiscard]] std::optional<std::string> hir_vhdl_null_composite_image(
        const semantic::vhdl::SubtypeIndication& subtype, bool image_quotes,
        std::size_t depth = 0U) const;
    // Whether values of the type have the parenthesized composite string
    // representation rather than a character string (IEEE 1076-2019 5.7).
    [[nodiscard]] bool hir_vhdl_parenthesized_image_type(
        const semantic::vhdl::TypeDefinition& definition) const;
    // A formal part conversion `f(formal) => actual` of a procedure call
    // (IEEE 1076-2008 6.5.7.1).
    struct HirVhdlFormalPartConversion {
        std::size_t formal { };
        semantic::DeclarationId function;
        semantic::ExpressionId actual;
    };
    [[nodiscard]] std::optional<HirVhdlFormalPartConversion>
    hir_vhdl_formal_part_conversion(
        const semantic::vhdl::ProcedureAssociation& association,
        std::span<const semantic::DeclarationId> formals,
        semantic::ScopeId scope) const;
    // The actual of each formal of a procedure call. An association
    // `f(formal) => actual` (IEEE 1076-2008 6.5.7.1) binds the formal to
    // `actual` and records function f in `formal_conversions`; without that
    // vector such a call does not bind.
    [[nodiscard]] std::optional<std::vector<semantic::ExpressionId>>
    bind_hir_vhdl_procedure_actuals(
        semantic::StatementId statement,
        semantic::DeclarationId declaration,
        std::vector<std::optional<semantic::DeclarationId>>* formal_conversions
        = nullptr) const;
    // Whether no actual of known width differs from the width of its
    // constrained array formal (IEEE 1076-2008 4.2.2.1, 14.6). A formal
    // with a conversion in `conversions` (6.5.7.1) is not checked.
    [[nodiscard]] bool hir_vhdl_actual_lengths_fit(
        semantic::DeclarationId callable,
        std::span<const semantic::ExpressionId> actuals,
        semantic::ScopeId process_scope,
        std::span<const std::optional<semantic::DeclarationId>> conversions
        = { }) const;
    /// The STD.ENV spelling (`std.env.stop`) of a simple procedure name
    /// that a use clause imports from STD.ENV and no declaration overloads.
    // The STD.ENV operation an expression names, including a simple name
    // made visible by `use std.env.all` (IEEE 1076-2019 16.5).
    // Both operands of a VHDL `=` or `/=` are STRING; FILE_LINE takes its
    // STRING overload beside a STRING operand (IEEE 1076-2019 16.5).
    [[nodiscard]] bool hir_vhdl_string_comparison_operands(
        semantic::ExpressionId left, semantic::ExpressionId right) const;
    [[nodiscard]] frontend::VhdlSimulatorApi hir_vhdl_simulator_api(
        const semantic::vhdl::Expression& source) const;
    [[nodiscard]] bool lower_hir_vhdl_procedure_call(
        semantic::StatementId statement);
    // One analysis and lowering of a procedure call statement; it may stop,
    // having emitted nothing, with hir_vhdl_runtime_shape_statement_ set.
    [[nodiscard]] bool lower_hir_vhdl_procedure_call_pass(
        semantic::StatementId statement);
    // A procedure call statement past the derived-unit budget to be lowered
    // again with its formals' shapes passed at run time
    // (hir_vhdl_call_parameter_unit): its analysis, which emits nothing,
    // runs once more with these formals (by position) shaped.
    std::optional<std::pair<std::uint32_t, std::vector<bool>>>
        hir_vhdl_runtime_shape_statement_;
    [[nodiscard]] bool lower_pending_hir_callables();
    [[nodiscard]] bool lower_hir_callable_body(std::size_t callable);
    // The `VHPI <library> <model>` binding of a foreign VHDL subprogram's
    // FOREIGN attribute, as "<library>\t<model>" (IEEE 1076-2019 20.2.4).
    [[nodiscard]] std::optional<std::string> hir_vhdl_foreign_model(
        const semantic::vhdl::Declaration& callable) const;
    // The call of a foreign subprogram's VHPI execution function that
    // replaces its body (IEEE 1076-2019 14.6, 20.4.2).
    [[nodiscard]] bool lower_hir_vhdl_foreign_body(
        std::size_t callable, std::string_view model);
    [[nodiscard]] bool lower_hir_callable_return(
        std::optional<semantic::ExpressionId> value);

    struct InsideIntegralOperand {
        RegisterId value { };
        std::size_t width { };
        bool signed_value { };
    };
    struct SizedIntegralComparison {
        RegisterId lhs { };
        RegisterId rhs { };
        bool signed_value { };
    };
    [[nodiscard]] SizedIntegralComparison size_integral_comparison(
        InsideIntegralOperand lhs,
        InsideIntegralOperand rhs);
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_membership_expression(semantic::ExpressionId expression);

    void prepare_hir_procedural_continuous_assignments(
        std::span<const semantic::StatementId> statements);
    [[nodiscard]] std::string hir_procedural_target_key(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_procedural_target_is_visible(
        semantic::ExpressionId expression,
        bool allow_array_elements = false) const;
    [[nodiscard]] bool lower_hir_procedural_continuous_assignment(
        semantic::StatementId statement);
    [[nodiscard]] bool lower_hir_procedural_force(
        semantic::StatementId statement);
    // Whether an assignment update (`a[i] += v`, `a[i]++`), whose value
    // already reads its target, would evaluate a side effect of the target
    // twice (IEEE 1800-2017 11.4.1).
    [[nodiscard]] bool hir_update_reevaluates_target(
        const semantic::sv::Statement& statement) const;
    // hir_update_reevaluates_target's last answer: assignment lowering
    // asks it repeatedly for one statement.
    struct HirReevaluationCache {
        const semantic::sv::Statement* statement { };
        const semantic::SpecializedHirUnit* unit { };
        bool reevaluates { };
    };
    mutable HirReevaluationCache hir_reevaluation_cache_;
    // Index expressions of an update target with side effects
    // (`a[i++] += 2`), evaluated once before the update; lowering reads
    // these registers instead of evaluating them again (IEEE 1800-2017
    // 11.4.1).
    std::unordered_map<std::uint32_t, RegisterId> hir_captured_update_indices_;
    // Whether evaluating `expression` has an effect, or can give another
    // value the second time: a user function or method call, `i++`, a queue
    // pop, a random number.
    [[nodiscard]] bool hir_expression_has_effect(
        semantic::ExpressionId expression) const;
    // Evaluate the indices of the selected place `target` that have an
    // effect, once and before the container that holds it is read: a
    // function called in an index may change that container (IEEE 1800-2023
    // 11.4.2, 13.4.1). False when an index cannot be lowered.
    [[nodiscard]] bool capture_hir_place_indices(semantic::ExpressionId target);
    // Restores the captured indices when a place is done with.
    struct HirCapturedIndicesRestore;
    // With-clause iterators given a width while a reduction's result width
    // is computed (IEEE 1800-2023 7.12.3): the element's, or int for
    // `item.index`.
    mutable std::unordered_map<std::uint32_t, std::size_t>
        hir_probed_iterator_widths_;
    mutable std::unordered_set<std::uint32_t> hir_probed_iterator_signed_;
    // A with clause's iterator references that are rows of a
    // multidimensional array (IEEE 1800-2023 7.12.3), while its
    // signedness is probed: the row's container type.
    mutable std::unordered_map<std::uint32_t, runtime::simir::ContainerType>
        hir_probed_iterator_rows_;
    // Bound `with`-clause iterators over signed elements: such an iterator
    // has its element's signedness (IEEE 1800-2017 7.12).
    std::unordered_set<std::uint32_t> hir_captured_signed_;
    // Bound `with`-clause iterators over real elements: such an iterator
    // has its element's real type (IEEE 1800-2023 7.12).
    std::unordered_map<std::uint32_t, frontend::SystemVerilogScalarKind>
        hir_captured_scalar_kinds_;
    // Bound `with`-clause iterators over string elements (IEEE 1800-2017
    // 7.12.1).
    std::unordered_map<std::uint32_t, StringRegisterId> hir_captured_strings_;
    struct HirCapturedIndicesRestore {
        explicit HirCapturedIndicesRestore(Lowerer& owner)
            : lowerer { owner }
            , indices { owner.hir_captured_update_indices_ }
            , strings { owner.hir_captured_strings_ }
            , update_captured { owner.hir_update_indices_captured_ }
        {
            // A statement of a function called while another statement's
            // indices are captured has none of its own.
            owner.hir_update_indices_captured_ = false;
        }
        HirCapturedIndicesRestore(const HirCapturedIndicesRestore&) = delete;
        HirCapturedIndicesRestore& operator=(
            const HirCapturedIndicesRestore&) = delete;
        ~HirCapturedIndicesRestore()
        {
            lowerer.hir_captured_update_indices_ = std::move(indices);
            lowerer.hir_captured_strings_ = std::move(strings);
            lowerer.hir_update_indices_captured_ = update_captured;
            lowerer.hir_reevaluation_cache_ = { };
        }
        Lowerer& lowerer;
        std::unordered_map<std::uint32_t, RegisterId> indices;
        std::unordered_map<std::uint32_t, StringRegisterId> strings;
        bool update_captured;
    };
    // Bound `with`-clause iterators over the rows of a multidimensional
    // array: each iterator is a row (IEEE 1800-2023 7.12.3).
    std::unordered_map<std::uint32_t, HirStaticContainerValue>
        hir_captured_containers_;
    // Whether every side effect of the current update target is captured.
    bool hir_update_indices_captured_ { };
    // The declaration an assignment or initializer writes, so that `new`
    // allocates that declaration's class specialization (IEEE 1800-2017
    // 8.25, 8.7).
    std::optional<semantic::DeclarationId> hir_allocation_target_;
    // A class property target's type in the receiver's specialization
    // (`c.sc = new` with `Cls #(int) c`, IEEE 1800-2017 8.23, 8.25).
    std::optional<semantic::sv::TypeReference> hir_allocation_target_type_;
    // The expression an assignment writes, and the callable whose return
    // statement is lowered: an untyped `new` whose class the frontend left
    // to the specialization constructs the class of its target's type
    // (IEEE 1800-2023 8.7, 8.25, 13.4.1).
    std::optional<semantic::ExpressionId> hir_allocation_target_expression_;
    std::optional<semantic::DeclarationId> hir_allocation_return_;
    // The type of that target in this unit: the assignment target's, else
    // the initialized declaration's, else the return type.
    [[nodiscard]] std::optional<semantic::sv::TypeReference>
    hir_allocation_target_class_type() const;
    [[nodiscard]] std::optional<std::string>
    hir_allocation_target_specialization(
        std::string_view class_identity);
    // The design's class specializations, computed on first use.
    [[nodiscard]] semantic::sv::ClassSpecializationIndex&
    class_specializations() const;
    // The specialization of class `owner_identity` that code lowered in
    // the active callable sees: the frame's own specialization or one of
    // its bases (IEEE 1800-2017 8.25.1).
    [[nodiscard]] std::optional<std::uint32_t>
    hir_context_class_specialization(
        std::string_view owner_identity) const;
    // The parameterized specialization a method call runs in: the class a
    // static selection names, the receiver's declared class type, or the
    // calling method's own specialization; none when no class parameter
    // is bound along the owner's chain.
    // The parameterized class specialization the code being lowered runs
    // in: the active method's, or a static initializer's.
    [[nodiscard]] std::optional<std::uint32_t>
    hir_running_class_specialization() const;
    // The class-scope unit of that specialization: this unit with the
    // class's parameters bound to the specialization's actuals (IEEE
    // 1800-2023 8.25, SpecializedHirUnit::with_class_scope_actuals), where a
    // dependent selection of the class body binds. Null outside a
    // parameterized class's code.
    [[nodiscard]] const semantic::SpecializedHirUnit*
    hir_running_class_scope_unit() const;
    // The outermost dependent selection or method call in `expression`,
    // itself included, as analysis recorded it; none when it holds none.
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_first_dependent_member(semantic::ExpressionId expression) const;
    mutable std::unordered_map<std::uint32_t,
        std::optional<semantic::ExpressionId>>
        hir_first_dependent_members_;
    // The class-scope unit the statement's own expressions are lowered in
    // (hir_dependent_select_unit of the first that has one); null when none
    // holds a dependent selection this unit leaves unbound.
    [[nodiscard]] const semantic::SpecializedHirUnit*
    hir_dependent_statement_unit(
        const semantic::sv::Statement& statement) const;
    // The class-scope unit `expression` is lowered in: it is or holds a
    // dependent selection (sv_dependent_select) this unit leaves unbound,
    // which the running class scope unit binds; null otherwise.
    [[nodiscard]] const semantic::SpecializedHirUnit*
    hir_dependent_select_unit(semantic::ExpressionId expression) const;
    // Reports FSIM-ELAB-SVSELECT-002 when `expression` is a dependent
    // selection no unit of the code being lowered binds (its member is
    // none of its receiver's type there, 7.2, 8.4, 8.25), with the
    // binder's reason; true when it reported.
    bool report_unbound_dependent_select(semantic::ExpressionId expression);
    // `h.e.triggered` (IEEE 1800-2023 15.5.3) analysis left as a dependent
    // selection: the receiver, when it is an event property of a class
    // object.
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_dependent_triggered_receiver(semantic::ExpressionId expression) const;
    // The statement forms: the class-scope unit a dependent method call
    // statement (task_marker sv_dependent_method) this unit leaves unbound
    // is lowered in; and its report when no unit binds it.
    [[nodiscard]] const semantic::SpecializedHirUnit*
    hir_dependent_task_unit(semantic::StatementId statement) const;
    bool report_unbound_dependent_task(semantic::StatementId statement);
    // The class specialization a declaration's class-handle type selects:
    // its constant actuals, or actuals bound in the active specialization.
    [[nodiscard]] std::optional<std::uint32_t>
    hir_declaration_class_specialization(
        semantic::DeclarationId declaration) const;
    // The specialization a class-handle type selects in the design element
    // instance being lowered, when its actuals read the instance's
    // parameters (`C #(N) c;` in a module with parameter `N`, IEEE 1800-2023
    // 8.25, 23.2.2); none when they read none.
    [[nodiscard]] std::optional<std::uint32_t>
    hir_instance_class_specialization(
        const semantic::sv::TypeReference& type,
        semantic::SourceSpanId source) const;
    // The specialization of a class declared in a loop generate or in a
    // module, interface or program that the scope being lowered selects:
    // each iteration's and instance's class is a distinct type whose members
    // see that iteration's genvars and that instance's parameters (IEEE
    // 1800-2023 6.22, 27.4). None for any other class.
    [[nodiscard]] std::optional<std::uint32_t>
    hir_generate_class_specialization(std::uint32_t specialization) const;
    // The path of the module, interface or program instance whose class
    // `declaration_identity` the scope being lowered names; none when that
    // scope is not within an instance declaring it.
    [[nodiscard]] std::optional<std::string> hir_class_instance_path(
        std::string_view declaration_identity) const;
    // The innermost instance occurrence around the scope being lowered, by
    // the occurrence tables (gate BE H3): its path when its unit is `unit`,
    // none when it is another's; nullopt when the tables cannot tell.
    [[nodiscard]] std::optional<std::optional<std::string>>
    hir_class_instance_occurrence_path(semantic::UnitId unit) const;
    // The unit the members of class specialization `specialization` are
    // lowered in (gate BD2 K4). Its base is the root unit
    // (the current one, or the root a class unit was derived from: class
    // units never stack), or, for a design element instance's class, that
    // instance's, with the scope's genvars and instance path (IEEE
    // 1800-2023 6.22, 27.4); a parameterized specialization adds its
    // actuals, hir_class_actual_identities (8.25, 8.13). One unit per
    // (base, specialization), built once; null without a current unit.
    [[nodiscard]] const semantic::SpecializedHirUnit*
    hir_class_specialization_unit(std::uint32_t specialization) const;
    // The actual identities of the class unit of `specialization`
    // (ClassSpecializationIndex::unit_actual_identities, value parameters
    // encoded as module parameter actuals of that value).
    [[nodiscard]] std::vector<semantic::SpecializedHirActualIdentity>
    hir_class_actual_identities(std::uint32_t specialization) const;
    mutable std::map<
        std::pair<const semantic::SpecializedHirUnit*, std::uint32_t>,
        std::unique_ptr<semantic::SpecializedHirUnit>>
        hir_class_units_;
    // Each parameterized class unit: the root unit it was derived from, and
    // the declarations whose values it gives that the root does not: the
    // parameters and context formals its actuals bind, and the class
    // localparams of its base chain, which read them (8.25).
    struct HirClassUnit {
        const semantic::SpecializedHirUnit* root { };
        std::unordered_set<std::uint32_t> bound;
    };
    mutable std::unordered_map<const semantic::SpecializedHirUnit*,
        HirClassUnit>
        hir_class_unit_roots_;
    // The parameterized class unit being lowered in; null in any other.
    [[nodiscard]] const HirClassUnit* hir_active_class_unit() const
    {
        const auto found = hir_class_unit_roots_.find(specialized_hir_unit_);
        return found != hir_class_unit_roots_.end() ? &found->second
                                                    : nullptr;
    }
    // Position of the last '.' separating scopes in a hierarchical name
    // (outside escaped identifiers and indices); npos when none.
    [[nodiscard]] static std::size_t hierarchical_last_separator(
        std::string_view path) noexcept;
    // Calls `visit` with each full path a hierarchical name can denote, in
    // lookup order (callee instance, enclosing scopes outward, top; only the
    // top for `$root.`), until it returns true; whether it did.
    // `callee_base`, when given, is the instance a body run on a receiver
    // runs in (an interface port's connected instance, 25.3), searched
    // first; only the verify oracles give it.
    bool hir_walk_hierarchical_name(std::string_view name,
        const std::function<bool(const std::string&)>& visit,
        std::string_view callee_base = { }) const;
    // The occurrence walk of a hierarchical name analysis recorded (gate BE
    // H3, IEEE 1800-2023 23.6-23.8): calls `visit` with each (occurrence,
    // declaration) the name can denote, in the order hir_walk_hierarchical_name
    // offers paths, and the full path it stands for (display), until `visit`
    // returns true. None when the name has a form the walk does not take yet
    // (then the caller uses the text walk); else whether `visit` accepted one.
    // With `members`, the object may be followed by member selects and
    // carry element indices: `visit` also gets the position of the object's
    // component and its evaluated indices. An object with no declaration
    // (a clockvar, 14.3) comes with its signal and no declaration.
    [[nodiscard]] std::optional<bool> hir_walk_occurrence_hierarchical_name(
        const semantic::sv::HierarchicalName& reference,
        const std::function<bool(OccurrenceId, semantic::DeclarationId,
            const std::string&, std::size_t,
            const std::vector<std::int64_t>&, std::optional<SignalId>)>&
            visit,
        bool members = false) const;
    // The value storage of the object a walk reached.
    [[nodiscard]] std::optional<SignalId> hir_walk_object_signal(
        OccurrenceId occurrence, semantic::DeclarationId declaration,
        std::optional<SignalId> direct) const;
    // The specialization of the class a handle named hierarchically
    // (`s2.m`, or an element `s2.arr[1]` of an array or queue of handles)
    // holds, from the type its instance declares it with (IEEE 1800-2023
    // 8.25, 23.6); none when the receiver is not such a name.
    [[nodiscard]] std::optional<std::uint32_t> hir_hierarchical_handle_class(
        semantic::ExpressionId receiver) const;
    // The declaration of that handle variable in the instance that declares
    // it; `element_of` tells whether the name was indexed.
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_hierarchical_handle_declaration(semantic::ExpressionId receiver,
        bool* element_of = nullptr) const;
    // The same for an access to class member `member`. `selected`, when
    // given, receives the specialization the access selects before the
    // member's declaring class is sought in its base chain.
    [[nodiscard]] std::optional<std::uint32_t>
    hir_class_member_specialization(semantic::ExpressionId access,
        semantic::DeclarationId member,
        std::optional<semantic::ExpressionId> receiver,
        std::optional<std::uint32_t>* selected = nullptr) const;
    [[nodiscard]] std::optional<std::uint32_t>
    hir_class_call_specialization(semantic::ExpressionId call,
        const semantic::sv::ClassMethod& method,
        std::optional<semantic::ExpressionId> receiver) const;
    // `T::f(...)` and `T::Alias::f(...)`: a static method selected through
    // a class type parameter or typedef (IEEE 1800-2017 8.25.1, 8.23).
    struct HirScopedClassMethod {
        const semantic::sv::ClassMethod* method { };
        std::optional<std::uint32_t> specialization;
    };
    [[nodiscard]] std::optional<HirScopedClassMethod>
    hir_scoped_class_method(const semantic::sv::Expression& call) const;
    // `h.f(...)` with `h` of a class type parameter (`T inner;`): the method
    // of the class the active specialization binds the parameter to, found
    // by name through its base chain (IEEE 1800-2023 8.25, 8.15).
    [[nodiscard]] std::optional<HirScopedClassMethod>
    hir_type_parameter_class_method(
        const semantic::sv::Expression& call) const;
    // Whether `source` calls a class's method: bound at analysis, or a call
    // analysis leaves to elaboration (`T::f()`, `h.f()` with `h` of a class
    // type parameter; IEEE 1800-2023 8.25).
    [[nodiscard]] bool hir_is_class_method_call(
        const semantic::sv::Expression& source) const;
    // The class specialization `T::...::m` selects member `m` of, with the
    // leading name a class type parameter or typedef; `leaf` is `m`, a
    // view of `path`'s last identifier (gate BE R5: by identifiers). The
    // leading name may also be a class, with the actuals `access` wrote
    // (`C#(8)::t::m`) or its defaults; a type parameter analysis stored as
    // the qualifier of `access` is that one.
    [[nodiscard]] std::optional<std::uint32_t> hir_scoped_class_owner(
        const support::ScopedName& path,
        const semantic::sv::Expression& access, std::string_view& leaf) const;
    [[nodiscard]] bool hir_update_expression_pure(
        semantic::ExpressionId expression, std::size_t depth = 0U) const;
    // Evaluate the impure indices of an update target once; false when a
    // side effect is outside an index.
    [[nodiscard]] bool capture_hir_update_target_indices(
        const semantic::sv::Statement& statement);
    // `%v` (IEEE 1800-2017 21.2.1.5): the strength text of a named net or
    // variable.
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_strength_text(
        semantic::ExpressionId expression);
    // Whether a SystemVerilog force, release, assign or deassign target is a
    // bit-select or part-select of a variable or of a net of a user-defined
    // nettype (IEEE 1800-2023 10.6.1, 10.6.2), by the target's declaration
    // and type records: an index past the unpacked dimensions selects bits,
    // a slice of a packed value is a part-select. An element of an unpacked
    // array or a packed structure member is neither.
    [[nodiscard]] bool hir_force_selects_variable_bits(
        semantic::ExpressionId target) const;
    [[nodiscard]] bool lower_hir_force_release(
        semantic::ExpressionId target,
        std::optional<semantic::ExpressionId> value,
        std::optional<RegisterId> lowered_value,
        bool force,
        semantic::SourceSpanId source,
        bool vhdl_driving_value = false);
    void materialize_hir_procedural_continuous_assignments();
    // $monitor and $strobe arguments other than plain signals are evaluated
    // into hidden signals by generated always_comb drivers.
    void materialize_hir_monitor_drivers();
    // A hierarchical reference to an instance parameter, such as `u1.WIDTH`
    // (IEEE 1800-2017 23.6), as its elaborated value.
    struct HirHierarchicalParameter {
        runtime::PackedLogic4 value;
        bool signed_value { };
        frontend::SystemVerilogScalarKind scalar_kind {
            frontend::SystemVerilogScalarKind::None
        };
    };
    // The packed member `path` of a structure parameter value (7.2.1).
    // A parameter `name` of the generate block `occurrence` (a loop
    // iteration's, its genvar bound; IEEE 1800-2023 27.4, 23.6), evaluated in
    // the block's own unit.
    [[nodiscard]] std::optional<HirHierarchicalParameter>
    hir_generate_block_parameter_value(
        OccurrenceId occurrence, std::string_view name) const;
    // The parameter `name` declared in `scope` of `unit`, evaluated there.
    [[nodiscard]] std::optional<HirHierarchicalParameter>
    hir_scope_parameter_value(const semantic::SpecializedHirUnit& unit,
        semantic::ScopeId scope, std::string_view name) const;
    [[nodiscard]] std::optional<HirHierarchicalParameter>
    hir_parameter_member_slice(const HirHierarchicalParameter& whole,
        std::optional<OccurrenceId> owner_occurrence,
        std::string_view owner_instance, semantic::UnitId unit,
        std::string_view formal, std::string_view path) const;
    // The signal an external name denotes (IEEE 1076-2008 8.7), checked
    // against the name's subtype; a mismatch is reported.
    [[nodiscard]] std::optional<SignalId> hir_vhdl_external_signal(
        semantic::ExpressionId expression);
    // The signal an external name's path reaches, unchecked.
    [[nodiscard]] std::optional<SignalId> hir_vhdl_external_signal_lookup(
        semantic::ExpressionId expression) const;
    // The subtype of the object an external name denotes: its declared
    // subtype, completed from the object (IEEE 1076-2008 8.7).
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_external_subtype(semantic::ExpressionId expression) const;
    // A member of a packed structure signal named hierarchically.
    struct HirHierarchicalSignalMember {
        SignalId signal { };
        std::uint64_t offset { };
        std::uint64_t width { };
        bool signed_value { };
        // The path the name's object resolved to (`top.u1.p` of
        // `top.u1.p.hi`), which a read through the name records for SDF
        // net delays (IEEE 1364-2005 16.2.4); empty for a data object of
        // the reference's own scopes and for the verify text walk.
        std::string path;
    };
    [[nodiscard]] bool hir_is_interface_hierarchical_path(
        std::string_view name) const;
    // The same for the name expression `expression` written as `name`: from
    // the occurrence tables (gate BE H3), else the text answer (traced),
    // cross-checked in verify mode.
    [[nodiscard]] bool hir_is_interface_hierarchical_path(
        std::string_view name, semantic::ExpressionId expression) const;
    // Whether the name passes through an interface instance or port, from
    // the occurrences; nullopt when they cannot tell.
    [[nodiscard]] std::optional<bool> hir_occurrence_names_through_interface(
        std::string_view name, semantic::ExpressionId expression) const;
    // The occurrence the first `count` components of a hierarchical name
    // name (gate BE H3): looked up from the scope being lowered outward
    // (23.8), an interface port naming the interface instance bound to it
    // (25.5); nullopt when they name no occurrence. `indices` holds each
    // component's evaluated indices.
    [[nodiscard]] std::optional<OccurrenceId> hir_hierarchical_prefix_occurrence(
        const semantic::sv::HierarchicalName& reference, std::size_t count,
        const std::vector<std::vector<std::int64_t>>& indices) const;
    // The evaluated indices of each component; nullopt when one is not
    // constant.
    [[nodiscard]] std::optional<std::vector<std::vector<std::int64_t>>>
    hir_hierarchical_component_indices(
        const semantic::sv::HierarchicalName& reference) const;
    [[nodiscard]] bool hir_interface_path_has_lexical_root_binding(
        semantic::ExpressionId expression) const;
    [[nodiscard]] bool hir_interface_path_has_lexical_root_binding_by_text(
        semantic::ExpressionId expression) const;
    // Whether the first segment of `name` names a virtual interface handle
    // visible from `scope`; such a handle hides a same-named instance.
    [[nodiscard]] bool hir_virtual_interface_root(
        std::string_view name, semantic::ScopeId scope) const;
    // Whether the name `source` starts with a virtual interface handle: a
    // dotted name analysis found rooted at a virtual interface variable, or
    // a simple name selecting one (gate BE H6); the text only verifies it.
    [[nodiscard]] bool hir_expression_virtual_interface_root(
        const semantic::sv::Expression& source) const;
    [[nodiscard]] std::optional<HirHierarchicalSignalMember>
    hir_hierarchical_signal_member(semantic::ExpressionId expression) const;
    // The text walk the member resolution above falls back to (gate BE H3:
    // deleted at H6).
    [[nodiscard]] std::optional<HirHierarchicalSignalMember>
    hir_hierarchical_signal_member_by_text(
        semantic::ExpressionId expression) const;
    // The member `member_names` select of element `element_indices` of
    // `signal` (IEEE 1800-2023 7.2, 7.4).
    [[nodiscard]] std::optional<HirHierarchicalSignalMember>
    hir_hierarchical_member_of(SignalId signal,
        std::vector<std::int64_t> element_indices,
        std::span<const std::string_view> member_names) const;
    // A parameter or local parameter of a selected, non-loop generate block
    // of this unit named by its block labels (`blk.P`, IEEE 1800-2017 27.6).
    [[nodiscard]] std::optional<HirHierarchicalParameter>
    hir_generate_block_parameter(std::string_view name) const;
    [[nodiscard]] std::optional<HirHierarchicalParameter>
    hir_hierarchical_parameter(semantic::ExpressionId expression,
        std::string_view published_prefix = { }) const;
    [[nodiscard]] std::optional<SignalId> hir_monitor_expression_signal(
        semantic::ExpressionId expression);
    // Automatic variables, strings and containers that an event control or
    // wait statement waits on (IEEE 1800-2017 9.4.2, 9.4.3) are not
    // signals, so each such object has a notification signal that every
    // change toggles and every such wait includes.
    [[nodiscard]] bool hir_local_event_waited(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] bool hir_change_notified_storage(
        semantic::DeclarationId declaration) const;
    [[nodiscard]] std::optional<std::pair<semantic::DeclarationId,
        StringRegisterId>>
    hir_local_string_event(const semantic::sv::Sensitivity& sensitivity,
        semantic::ScopeId scope) const;
    [[nodiscard]] std::optional<SignalId> hir_change_notifier(
        const semantic::sv::Sensitivity& sensitivity, semantic::ScopeId scope);
    /// The variable or port an event control names without an expression
    /// of its own (`@(s)`): the declaration analysis selected for its
    /// simple-name record (gate BE H6); the spelling only verifies it. A
    /// scoped name (`pkg::e`) has no record until the scoped-name rework
    /// (R5).
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_sensitivity_variable(const semantic::sv::Sensitivity& sensitivity,
        semantic::ScopeId scope) const;
    struct HirChangeWatch {
        SignalId notifier { };
        semantic::DeclarationId declaration;
        std::optional<RegisterId> old_packed;
        std::optional<StringRegisterId> old_string;
    };
    [[nodiscard]] std::optional<HirChangeWatch>
    prepare_hir_change_notification(semantic::ExpressionId target);
    void finish_hir_change_notification(const HirChangeWatch& watch);
    // The clocking event a lone `@cb` or `@vif.cb` names (IEEE 1800-2017
    // 14.3, 25.9), or nullopt: the events to wait on and, for a clocking
    // block of an elaborated occurrence, the flag the block toggles at its
    // clocking event (14.10, 14.13), which stands for its one event (gate
    // BE H6: by occurrence and the block's name, never a generated name).
    struct HirClockingEvent {
        std::vector<semantic::sv::Sensitivity> events;
        std::optional<SignalId> flag;
    };
    [[nodiscard]] std::optional<HirClockingEvent> hir_named_clocking_event(
        std::span<const semantic::sv::Sensitivity> sensitivities,
        semantic::ScopeId scope) const;
    // The path-text route: an event through a virtual interface handle
    // (`@(vif.cb)`, a member of whichever instance the handle holds), and
    // the verification of the keyed route.
    [[nodiscard]] std::optional<std::vector<semantic::sv::Sensitivity>>
    hir_named_clocking_event_by_text(
        std::span<const semantic::sv::Sensitivity> sensitivities,
        semantic::ScopeId scope) const;
    // While a consumer lowers a clocking event with a flag: the event and
    // its flag, which hir_sensitivity_signal answers for that event.
    struct HirClockingFlagScope {
        HirClockingFlagScope(Lowerer& lowerer,
            const std::optional<HirClockingEvent>& event) noexcept
            : lowerer_ { lowerer }
            , saved_event_ { lowerer.clocking_flag_event_ }
            , saved_signal_ { lowerer.clocking_flag_signal_ }
        {
            if (event && event->flag && !event->events.empty()) {
                lowerer.clocking_flag_event_ = &event->events.front();
                lowerer.clocking_flag_signal_ = *event->flag;
            }
        }
        ~HirClockingFlagScope()
        {
            lowerer_.clocking_flag_event_ = saved_event_;
            lowerer_.clocking_flag_signal_ = saved_signal_;
        }
        HirClockingFlagScope(const HirClockingFlagScope&) = delete;
        HirClockingFlagScope& operator=(const HirClockingFlagScope&) = delete;

    private:
        Lowerer& lowerer_;
        const semantic::sv::Sensitivity* saved_event_;
        SignalId saved_signal_;
    };
    const semantic::sv::Sensitivity* clocking_flag_event_ { };
    SignalId clocking_flag_signal_ { };
    // The prologue of a process whose static event control guards events with
    // `iff` (IEEE 1800-2023 9.4.2.3): finds the events of `terms` that fired in
    // this wake (SignalEvent, SignalLastValue) and tests each one's guard. Emits
    // a Branch that skips the body when no event with a true guard fired; returns
    // its index and condition register.
    [[nodiscard]] std::optional<std::pair<InstructionIndex, RegisterId>>
    lower_hir_wake_guard(
        std::span<const semantic::sv::Sensitivity> guards,
        std::span<const runtime::simir::Sensitivity> terms);
    // Suspends until one of `sensitivities` occurs (IEEE 1800-2017 9.4.2):
    // the lowering of an event control.
    [[nodiscard]] bool lower_hir_sensitivity_wait(
        std::span<const semantic::sv::Sensitivity> sensitivities,
        std::optional<semantic::ExpressionId> wildcard_expression,
        std::span<const semantic::StatementId> wildcard_statements,
        const frontend::SourceSpan& span);
    // The handle register of an automatic or callable event named `name`
    // (or by `expression`), whose event object is created per activation
    // (IEEE 1800-2017 15.5).
    // `name_expression`: the record naming the event when there is no
    // object expression; with `triggered` it names `ev.triggered` (15.5.3)
    // and the event is its receiver.
    [[nodiscard]] std::optional<RegisterId> hir_systemverilog_event_handle(
        std::string_view name, semantic::ScopeId scope,
        std::optional<semantic::ExpressionId> expression = std::nullopt,
        std::optional<semantic::ExpressionId> name_expression = std::nullopt,
        bool triggered = false);
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_triggered_receiver_declaration(semantic::ExpressionId expression) const;
    // Whether `expression` names an event property of a class object or an
    // element of one's event array; it is waited on through its handle.
    [[nodiscard]] bool hir_class_event_expression(
        semantic::ExpressionId expression) const;
    // The signal each change of a string variable toggles, made on first use.
    [[nodiscard]] std::optional<SignalId> string_object_change_signal(
        runtime::simir::StringObjectId string);
    // The signal a change of an array, or of a string's storage (its own or
    // an array's element), toggles.
    [[nodiscard]] std::optional<SignalId> container_change_signal(
        runtime::simir::ContainerObjectId object);
    [[nodiscard]] std::optional<SignalId> string_storage_change_signal(
        runtime::simir::StringObjectId string);
    [[nodiscard]] static bool fixed_string_array_object(
        const HirContainerObjectBinding& binding);
    // The string port an event names that is an element of an array.
    [[nodiscard]] std::optional<runtime::simir::StringObjectId>
    hir_string_alias_event(const semantic::sv::Sensitivity& sensitivity,
        semantic::ScopeId scope) const;
    // The string variables this process reads, itself or in a subprogram it
    // invokes, join its implicit event list (IEEE 1800-2023 9.2.2.2.1,
    // 10.3.2).
    void record_string_object_dependencies(bool excludes_written,
        std::size_t first_operation = 0U);
    [[nodiscard]] std::optional<SignalId> hir_local_event_notifier(
        semantic::DeclarationId declaration);
    [[nodiscard]] std::optional<std::pair<semantic::DeclarationId, RegisterId>>
    hir_local_event_variable(const semantic::sv::Sensitivity& sensitivity,
        semantic::ScopeId scope) const;
    // Whether an event expression reads a class object or a static class
    // property, which the class notifier reports.
    [[nodiscard]] bool hir_reads_class_state(
        semantic::ExpressionId expression) const;
    // Adds what the operations from first_operation on, and the functions
    // they call, read: the signals recorded from first_read on, string
    // objects and class state. Returns whether they call a body of this
    // process, whose reads aren't included.
    bool hir_condition_reads(std::size_t first_operation,
        std::size_t first_read, std::vector<SignalId>& dependencies);
    // Adds what the bodies lowered from first_operation on read to the waits
    // of hir_call_waits_: each may call any of them, and a change that
    // doesn't concern its condition leaves it waiting.
    void resolve_hir_call_waits(std::size_t first_operation);
    void hir_local_event_notifiers(semantic::ExpressionId expression,
        std::vector<SignalId>& dependencies);
    // The design-wide signal the runtime toggles whenever a class property
    // changes; waits on expressions that read class properties include it.
    [[nodiscard]] std::optional<SignalId> hir_class_heap_notifier();
    // Whether the expression names an event (an array's element included)
    // that is no class property.
    [[nodiscard]] bool hir_names_event(semantic::ExpressionId expression) const;
    // The 64-bit handle of the event object that stands for a named event
    // (IEEE 1800-2023 15.5.5), and for an element of a static event array;
    // none when the expression selects no such element.
    [[nodiscard]] RegisterId emit_hir_named_event_object(
        runtime::simir::SignalRef event);
    [[nodiscard]] std::optional<RegisterId> lower_hir_event_array_object(
        semantic::ExpressionId expression);
    // The value of an event-typed expression: an event object's handle.
    [[nodiscard]] std::optional<RegisterId> lower_hir_event_value(
        semantic::ExpressionId expression);
    // `triggered` of an event object (15.5.3). Where a wait statement may
    // evaluate it, its later triggers resume the wait.
    void read_hir_event_triggered(RegisterId destination, RegisterId handle);
    // Whether the design declares a class of the verified UVM library: the
    // simulation's UVM services then reach the design through the dispatch
    // process.
    [[nodiscard]] bool hir_design_uses_uvm_library() const;
    // The dormant process that runs a component's library virtual functions
    // for the simulation's UVM phase services (IEEE 1800.2-2020 13.1): it
    // waits on the class heap notifier, takes the request from the host and
    // dispatches it by virtual override (IEEE 1800-2023 8.20).
    [[nodiscard]] bool lower_uvm_api_dispatch();
    // The dispatch process's arm that runs the constructor chain of a
    // component the host allocated without constructing it
    // (support::uvm_api_construct_kind), bound by the class's constructor.
    [[nodiscard]] bool lower_uvm_api_construct_arm(
        runtime::simir::RegisterId kind, runtime::simir::RegisterId receiver);
    // The constructor chains, as generated code, of the object `handle` that
    // waits in the host's pending constructions (bound by the class's
    // specialization, never a spelling), with the name and parent the host
    // recorded for it. An object whose chain does not lower is reported by
    // the host when it is reached. `announce` runs the class-constructed
    // point after each chain (a chain in a design process).
    [[nodiscard]] bool lower_uvm_pending_chains(
        runtime::simir::RegisterId handle, bool announce);
    // After a host service of a design process that may allocate objects
    // without constructing them: runs the chains of every object waiting.
    [[nodiscard]] bool lower_uvm_construct_drain();
    // `object.clone()` of a uvm_object as generated code: allocate the copy
    // without constructing it, run its class's chain, copy the fields, then
    // the virtual do_copy (IEEE 1800.2-2020 5.3.8, 5.3.7).
    [[nodiscard]] std::optional<RegisterId> lower_uvm_clone(
        runtime::simir::RegisterId receiver);
    // The user overrides, most derived first, of the library virtual
    // method `method` called on `receiver` with `actual` as its one
    // argument (IEEE 1800-2023 8.20).
    [[nodiscard]] bool lower_uvm_override_arms(
        const semantic::sv::ClassMethod& method,
        runtime::simir::RegisterId receiver,
        runtime::simir::RegisterId actual, bool function);
    [[nodiscard]] bool lower_uvm_api_constructor(
        const semantic::sv::ClassDeclaration& lowerable,
        std::optional<std::uint32_t> specialization,
        runtime::simir::RegisterId receiver,
        runtime::simir::StringRegisterId name,
        runtime::simir::RegisterId parent);
    // `f(i)` read as `f()(i)` when every formal of `f` has a default and the
    // context takes one element of its array result (IEEE 1076-2008 8.4).
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_defaulted_call_index(
        semantic::ExpressionId expression, std::size_t expected_width);
    // Calls lowered with only their default actuals.
    std::unordered_set<std::uint32_t> hir_vhdl_defaulted_calls_;
    // A predicate locator (`find... with (p)`) evaluated element by element
    // in SimIR, the iterator bound to each element and its index (IEEE
    // 1800-2017 7.12.1); used when the bounded predicate graph cannot
    // express the predicate.
    [[nodiscard]] bool lower_hir_container_locator_loop(
        support::BuiltinMethod method, runtime::simir::ContainerRegisterId source,
        const runtime::simir::ContainerType& source_type,
        runtime::simir::ContainerRegisterId destination,
        std::string_view iterator_name, semantic::ExpressionId predicate);
    // `sort`/`rsort` with a key expression (IEEE 1800-2023 7.12.2) beyond
    // the bounded key graph: a bottom-up merge sort in SimIR over the
    // elements and their keys, each key evaluated once per element.
    [[nodiscard]] bool lower_hir_container_keyed_order_loop(
        runtime::simir::ContainerRegisterId target,
        const runtime::simir::ContainerType& type, bool descending,
        std::string_view iterator_name,
        std::optional<semantic::ExpressionId> key);
    // The key a container ordering or locator compares: the elements
    // themselves, or the values of a with expression of the iterator
    // (IEEE 1800-2023 7.12.1, 7.12.2).
    struct HirContainerKey {
        enum class Kind : std::uint8_t { integral, real, text };
        Kind kind { Kind::integral };
        frontend::SystemVerilogScalarKind scalar_kind {
            frontend::SystemVerilogScalarKind::None };
        std::size_t width { };
        bool is_signed { };
        std::optional<semantic::ExpressionId> expression;
        std::vector<std::pair<std::uint32_t, bool>> references;
        // The expression reads `iterator.index` (7.12.4).
        bool uses_index { };
    };
    struct HirContainerKeyValue {
        std::optional<RegisterId> value;
        std::optional<StringRegisterId> text;
    };
    struct HirContainerKeyedElement {
        std::optional<RegisterId> value;
        std::optional<StringRegisterId> text;
        HirContainerKeyValue key;
    };
    void hir_bind_container_iterator(
        const std::vector<std::pair<std::uint32_t, bool>>& references,
        const runtime::simir::ContainerType& type,
        std::optional<RegisterId> element,
        std::optional<StringRegisterId> text, bool bind,
        std::optional<RegisterId> index = std::nullopt);
    /// `allow_index`: the caller evaluates the key once per element in
    /// element order and supplies `iterator.index` (7.12.2, 7.12.4).
    [[nodiscard]] std::optional<HirContainerKey> hir_container_key(
        const runtime::simir::ContainerType& type,
        std::string_view iterator_name,
        std::optional<semantic::ExpressionId> expression,
        bool allow_index = false);
    [[nodiscard]] std::optional<HirContainerKeyValue>
    lower_hir_container_key_value(const HirContainerKey& key,
        const runtime::simir::ContainerType& type,
        std::optional<RegisterId> element,
        std::optional<StringRegisterId> text,
        std::optional<RegisterId> index = std::nullopt);
    [[nodiscard]] RegisterId lower_hir_container_key_compare(
        const HirContainerKey& key, bool equal,
        const HirContainerKeyValue& lhs, const HirContainerKeyValue& rhs);
    [[nodiscard]] std::optional<HirContainerKeyedElement>
    lower_hir_container_keyed_element(const HirContainerKey& key,
        const runtime::simir::ContainerType& type,
        runtime::simir::ContainerRegisterId source, RegisterId ordinal);
    // min, max, unique and unique_index over elements compared by `key`
    // (7.12.1), as an element loop in SimIR.
    [[nodiscard]] bool lower_hir_container_ordered_locator_loop(
        support::BuiltinMethod method,
        runtime::simir::ContainerRegisterId source,
        const runtime::simir::ContainerType& source_type,
        runtime::simir::ContainerRegisterId destination,
        std::string_view iterator_name,
        std::optional<semantic::ExpressionId> expression);
    // A locator call as a value: a queue of the receiver's elements, or of
    // int for an index locator (7.12.1).
    [[nodiscard]] std::optional<HirStaticContainerValue>
    lower_hir_container_locator_value(semantic::ExpressionId expression);
    // A reduction (`sum with (e)`) accumulated element by element; the
    // result has the with expression's width (IEEE 1800-2017 7.12.3).
    [[nodiscard]] std::optional<RegisterId> lower_hir_container_reduction_loop(
        support::BuiltinMethod method, runtime::simir::ContainerRegisterId source,
        const runtime::simir::ContainerType& source_type,
        std::string_view iterator_name, semantic::ExpressionId transformation);
    // The width and signedness of a reduction's with expression, with the
    // iterator an element (a row of a multidimensional array) and
    // `iterator.index` of the receiver's index type (IEEE 1800-2023 7.12.3,
    // 7.12.4); nullopt when it has no integral width.
    struct HirContainerTransformationType {
        std::uint32_t width { };
        bool is_signed { };
    };
    [[nodiscard]] std::optional<HirContainerTransformationType>
    hir_container_transformation_type(
        const runtime::simir::ContainerType& source_type,
        std::string_view iterator_name, semantic::ExpressionId transformation);
    // The with-clause expressions naming the iterator (`true` for
    // `iterator.index`).
    /// A name in a with expression that reads `.index` of something other
    /// than the scoped iterator's direct `.index` leaf (`item.index.m`,
    /// `unknown.index`; IEEE 1800-2023 7.12.4), outside nested array-method
    /// with clauses; null when there is none.
    [[nodiscard]] const semantic::sv::Expression*
    hir_container_invalid_index_reference(semantic::ExpressionId expression,
        std::string_view iterator_name) const;
    [[nodiscard]] std::vector<std::pair<std::uint32_t, bool>>
    hir_container_iterator_references(semantic::ExpressionId expression,
        std::string_view iterator_name) const;
    // Whether a VHDL expression has an array subtype.
    [[nodiscard]] bool hir_vhdl_array_valued(
        semantic::ExpressionId expression) const;
    // Whether a VHDL value is signed: SIGNED, a slice or concatenation of
    // SIGNED values, or an integer (IEEE 1076-2008 8.5, 9.2.5).
    [[nodiscard]] bool hir_vhdl_signed_array(
        semantic::ExpressionId expression, std::size_t depth = 0U) const;
    // The units of a physical type with their scales in primary units, in
    // declaration order; nullopt when a scale is not static.
    [[nodiscard]] std::optional<std::vector<std::pair<std::string, std::int64_t>>>
    hir_vhdl_physical_unit_scales(
        const semantic::vhdl::TypeDefinition& type) const;
    // A class property named in an event control: `p` in a method of its
    // class, or `obj.p` through a class handle variable (IEEE 1800-2017
    // 9.4.2, 8.4).
    [[nodiscard]] std::optional<HirNamedClassProperty>
    hir_named_class_property(std::optional<semantic::DeclarationId> selected,
        const semantic::sv::HierarchicalName* reference,
        std::size_t reference_components, std::string_view name,
        semantic::ScopeId scope, std::uint64_t source_order,
        const semantic::sv::Name* written = nullptr) const;
    [[nodiscard]] std::optional<HirNamedClassProperty>
    hir_named_class_property_describe(
        const semantic::sv::ClassProperty& property,
        std::optional<semantic::DeclarationId> object) const;
    [[nodiscard]] std::optional<HirNamedClassProperty>
    // `written`: the name's analysis record, whose identifiers name a
    // scoped name (`C::e`; gate BE R5).
    hir_named_class_property_by_text(std::string_view name,
        semantic::ScopeId scope, std::uint64_t source_order,
        const semantic::sv::Name* written = nullptr) const;
    [[nodiscard]] std::optional<HirNamedClassProperty>
    hir_sensitivity_class_property(
        const semantic::sv::Sensitivity& sensitivity,
        semantic::ScopeId scope) const;
    [[nodiscard]] std::optional<RegisterId> lower_hir_named_class_property(
        const HirNamedClassProperty& property);
    [[nodiscard]] bool lower_hir_named_class_property_write(
        const HirNamedClassProperty& property, RegisterId value);
    // The handle an event property holds, made on first use (IEEE
    // 1800-2017 15.5).
    [[nodiscard]] std::optional<RegisterId> lower_hir_class_event_handle(
        std::optional<RegisterId> receiver, const std::string& identity,
        bool static_storage);

    void validate_read_only_signal_writes(
        const frontend::SourceSpan& source);
    void emit_debug_point(
        DebugPointKind kind,
        const frontend::SourceSpan& span,
        std::string_view callee = { },
        semantic::DeclarationId callee_declaration = { },
        const InterfaceReceiver& callee_receiver = { },
        std::uint32_t callee_lowering = 0U);
    [[nodiscard]] std::string debug_scope_name() const;
    /// debug_scope_name() interned; the last result is reused when the
    /// recomputed text is unchanged, which skips the intern table.
    [[nodiscard]] InternedString debug_scope();
    RegisterId allocate_register(
        std::size_t width,
        frontend::ValueDomain domain);
    // A format_packed string method appending `value`, `width` bits wide,
    // to `target` in `format`; the caller sets any other options.
    // A file name operand: a string, or an integral value holding its
    // characters (IEEE 1800-2017 21.3.1, 21.4).
    [[nodiscard]] bool hir_filename_operand(
        semantic::ExpressionId expression, semantic::ScopeId scope) const;
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_filename(
        semantic::ExpressionId expression);
    [[nodiscard]] StringMethod hir_format_packed(StringRegisterId target,
        RegisterId value, std::size_t width,
        runtime::simir::OutputFormat format);
    // A fresh register loaded with a constant.
    RegisterId load_constant(PackedLogic4 value, frontend::ValueDomain domain);
    RegisterId load_integer(std::int64_t value, std::size_t width,
        frontend::ValueDomain domain);
    StringRegisterId allocate_string_register();
    ContainerRegisterId allocate_container_register(
        const ContainerType& type);
    [[nodiscard]] std::size_t register_width(RegisterId id) const;
    [[nodiscard]] frontend::ValueDomain register_domain(
        RegisterId id) const;
    [[nodiscard]] RegisterId resize_register(
        RegisterId source,
        std::size_t width,
        bool sign_extend);
    // The position of a discrete scalar value (16.2.2 'POS) as a 32-bit
    // INTEGER register: an integer value sign-extended, an enumeration
    // value (held as its unsigned position) zero-extended; none for another
    // domain.
    [[nodiscard]] std::optional<RegisterId> discrete_position_register(RegisterId value);
    [[nodiscard]] RegisterId convert_to_two_state(RegisterId source);
    /// `source` in a register of `domain`: the register itself when it has
    /// the domain. A SystemVerilog four-state value given a two-state domain
    /// takes 0 for its x and z bits (IEEE 1800-2023 6.3.1).
    [[nodiscard]] RegisterId convert_register_domain(
        RegisterId source, frontend::ValueDomain domain);
    /// The value kind of a register of `domain`. A SystemVerilog process sees
    /// the Logic4 value of a std_logic signal it is connected to, so none of
    /// its registers holds a nine-valued one.
    [[nodiscard]] runtime::simir::ValueKind program_register_kind(
        frontend::ValueDomain domain) const;
    /// The same conversion into the register `destination`.
    void emit_register_conversion(RegisterId destination, RegisterId source);
    /// The element of `source` that a run-time index selects. SystemVerilog
    /// reads 0 from a two-state vector where the index is unknown or out of
    /// range (IEEE 1800-2023 11.5.1).
    void emit_dynamic_extract(RegisterId destination, RegisterId source,
        const runtime::simir::DynamicIndex& selection);
    /// `source` as a packed element of a container of `type`, or of the
    /// member of its aggregate elements that `members` selects.
    [[nodiscard]] RegisterId container_element_value(RegisterId source,
        const ContainerType& type, std::span<const std::uint32_t> members = { });
    /// Self-check (FSIM_VERIFY_LOOKUP_INDEXES): no SystemVerilog operation of
    /// the process copies a four-state register to a two-state one or stores
    /// one in a two-state container element.
    void verify_two_state_writes() const;
    // The `width` bits of `whole` at `offset` as a value of `domain`: a
    // 2-state member of 4-state storage (a packed structure with any 4-state
    // member, IEEE 1800-2023 7.2.1) reads its x and z bits as 0.
    [[nodiscard]] RegisterId extract_member_value(RegisterId whole,
        std::uint32_t offset, std::uint32_t width,
        frontend::ValueDomain domain);
    void initialize_delayed_net_driver(SignalId signal, std::size_t offset,
        std::size_t width, bool continuous_assignment);
    [[nodiscard]] RegisterId widen_enumeration_ordinal(RegisterId source);
    // `value`, the lowered index or bound `expression` of a shaped
    // operation, as the position the run time reads as a signed integer:
    // an enumeration, CHARACTER, BOOLEAN or STD_ULOGIC value's ordinal
    // widened (5.3.2.1; KF-1217-79: E2 of a four-literal type, held in two
    // bits, was read as -2).
    [[nodiscard]] RegisterId hir_vhdl_shaped_position(
        semantic::ExpressionId expression, RegisterId value);
    void report(
        std::string code,
        std::string message,
        frontend::SourceSpan span,
        std::source_location where = std::source_location::current());
    // report() unless a diagnostic with this code already names this span:
    // a lowering step that skips a construct its checker refused reports
    // the refusal itself, never a silently skipped statement.
    void report_once(
        std::string code,
        std::string message,
        frontend::SourceSpan span,
        std::source_location where = std::source_location::current());

    ElaboratedDesign& design_;
    // Writes of the current process through virtual interface handles.
    std::unordered_map<SignalId, std::size_t> hir_virtual_interface_writes_;
    // VHDL objects with run-time index ranges, by declaration.
    std::unordered_map<std::uint32_t, HirVhdlShapedLocal> hir_vhdl_shaped_locals_;
    // Changes whenever hir_vhdl_shaped_locals_ or
    // hir_vhdl_shaped_context_profile_ changes (never back to an earlier
    // value): an expression's subtype computed under one generation holds
    // for that generation (lookup_hir_vhdl_expression_subtype).
    mutable std::uint64_t hir_vhdl_shaped_generation_ { };
    // Verify mode: a cache hit's fresh computation is running
    // (lookup_hir_vhdl_expression_subtype).
    mutable bool hir_vhdl_expression_subtype_verifying_ { };
    // A VHDL object of an unconstrained STRING subtype held as text whose
    // initial value's index range is known only when it is evaluated (a
    // shaped call result): that value, by declaration. The object keeps
    // the value's index range (IEEE 1076-2019 6.4.2.4, 5.3.2.2), which a
    // shaped use of the object reads from it.
    std::unordered_map<std::uint32_t, ContainerRegisterId> hir_vhdl_text_bounds_;
    // The value of each VHDL loop parameter while an unrolled iteration of
    // its loop is lowered (IEEE 1076-2008 10.10). hir_constant_integer sees
    // them only while a call captures its actuals' shapes.
    std::vector<std::pair<semantic::DeclarationId, std::int64_t>>
        hir_static_loop_values_;
    // The product of the iteration counts of the unrolled loops around the
    // statement being lowered: the copies of its body the program holds.
    std::size_t hir_unrolled_copies_ = 1U;
    bool hir_static_loop_shapes_ { };
    mutable std::unordered_map<std::uint32_t, HirVhdlShapedLocal>
        hir_vhdl_shaped_heap_views_;
    mutable std::unordered_map<std::uint32_t, HirVhdlShapedLocal>
        hir_vhdl_shaped_row_views_;
    // Shaped array elements of designated records, by selecting expression.
    mutable std::unordered_map<std::uint32_t, HirVhdlShapedLocal>
        hir_vhdl_shaped_member_views_;
    // The array type an aggregate with a sole non-static range choice takes
    // from its context while a concatenation is lowered (9.3.3.3).
    std::optional<HirVhdlShapedProfile> hir_vhdl_shaped_context_profile_;
    // The call lower_hir_vhdl_shaped_call is lowering, by expression id,
    // and its result profile.
    std::optional<std::pair<std::uint32_t, HirVhdlShapedProfile>>
        hir_vhdl_shaped_call_request_;
    mutable std::unordered_map<std::uint32_t,
        std::optional<HirVhdlShapedProfile>> hir_vhdl_shaped_heap_profiles_;
    // hir_vhdl_shaped_active's scan of the design's access types: valid
    // while hir_vhdl_shaped_active_unit_ is set (the process reset clears
    // it). A unit that replaces no VHDL type sees the design's types, so
    // the scan holds for every such unit of the design; a unit that
    // replaces types is scanned for itself.
    mutable const semantic::SpecializedHirUnit* hir_vhdl_shaped_active_unit_ { };
    mutable const semantic::CompiledDesign* hir_vhdl_shaped_active_design_ { };
    mutable bool hir_vhdl_shaped_active_replaces_ { };
    mutable bool hir_vhdl_shaped_active_types_ { };
    // The subtype a VHDL function call takes from its context while it is
    // lowered, by call expression: a target that completes an open result
    // type (IEEE 1076-2019 4.2.1). An aggregate target never gives a return
    // identifier its subtype (4.2.1 b).
    struct HirVhdlCallContext {
        semantic::vhdl::SubtypeIndication subtype;
        bool aggregate_target { };
    };
    mutable std::unordered_map<std::uint32_t, HirVhdlCallContext>
        hir_vhdl_call_contexts_;
    class HirVhdlCallContextScope final {
    public:
        HirVhdlCallContextScope(const Lowerer& lowerer,
            const semantic::ExpressionId call,
            semantic::vhdl::SubtypeIndication subtype,
            const bool aggregate_target = false)
            : lowerer_ { &lowerer }
            , call_ { call.value() }
        {
            auto& contexts = lowerer_->hir_vhdl_call_contexts_;
            if (const auto found = contexts.find(call_);
                found != contexts.end()) {
                previous_ = std::move(found->second);
            }
            contexts.insert_or_assign(call_,
                HirVhdlCallContext { std::move(subtype), aggregate_target });
        }

        HirVhdlCallContextScope(const HirVhdlCallContextScope&) = delete;
        HirVhdlCallContextScope& operator=(
            const HirVhdlCallContextScope&) = delete;

        ~HirVhdlCallContextScope()
        {
            auto& contexts = lowerer_->hir_vhdl_call_contexts_;
            if (previous_) {
                contexts.insert_or_assign(call_, std::move(*previous_));
            } else {
                contexts.erase(call_);
            }
        }

    private:
        const Lowerer* lowerer_;
        std::uint32_t call_;
        std::optional<HirVhdlCallContext> previous_;
    };
    // When set, a single dynamic-range aggregate records whether its length
    // matches its context here instead of asserting it.
    std::optional<RegisterId>* hir_vhdl_aggregate_length_sink_ { };
    const SignalBindings& signals_;
    const ReadOnlySignalBindings& read_only_signals_;
    PackageConstantSignal package_constant_signal_;
    PackageContainerObject package_container_object_;
    PackageStringObject package_string_object_;
    PackageContainerObject package_protected_object_;
    mutable std::size_t package_object_requests_ { };
    std::uint64_t profile_serial_ { next_lowerer_profile_serial() };

    static void guard_design_write() { note_design_write(); }
    // The design's class tables, noting the write when the entry is new
    // (a lowering that finds it writes nothing).
    std::string record_class_static_storage(const std::uint32_t specialization,
        const std::uint32_t property, const std::string_view specialization_identity,
        const std::string_view name) const
    {
        if (!design_.class_static_storage_rows_.contains(
                std::pair { specialization, property })) {
            guard_design_write();
        }
        return design_.record_class_static_storage(
            specialization, property, specialization_identity, name);
    }
    void record_class_container_type(
        std::string identity, runtime::simir::ContainerType type) const
    {
        if (!design_.class_container_types_.contains(identity)) {
            guard_design_write();
        }
        design_.record_class_container_type(std::move(identity), std::move(type));
    }
    // The package object callbacks. A first request for a declaration can
    // materialize a design object; the builder notes that write.
    // The design objects a package object request makes: materialized once
    // per declaration, so a lowering made again finds them (counted in
    // hir_cached_design_objects_, lower_hir_shared_keyed).
    // The objects and writes of the outermost request alone are counted in
    // hir_request_design_objects_/_writes_: a replay makes the requests
    // again, but not what a body made once by itself (body_cache_fill).
    template <typename Request>
    [[nodiscard]] auto cached_design_objects(const Request& request) const
    {
        struct Depth {
            bool outermost { Lowerer::hir_request_depth_++ == 0U };
            Depth() = default;
            Depth(const Depth&) = delete;
            Depth& operator=(const Depth&) = delete;
            ~Depth() { --Lowerer::hir_request_depth_; }
        } depth;
        const auto objects = design_object_count();
        const auto writes = design_writes_noted();
        const CachedDesignObjectScope scope { *this };
        auto result = request();
        if (depth.outermost) {
            hir_request_design_objects_ += design_object_count() - objects;
            hir_request_design_writes_ += design_writes_noted() - writes;
        }
        return result;
    }
    // Counts the design objects made while it lives (the outermost scope
    // alone) in hir_cached_design_objects_: objects made once, which a
    // lowering made again finds.
    class CachedDesignObjectScope {
    public:
        explicit CachedDesignObjectScope(const Lowerer& lowerer) noexcept
            : lowerer_ { lowerer }
            , before_ { lowerer.design_object_count() }
            , containers_ { lowerer.design_.container_objects_.size() }
            , writes_ { design_writes_noted() }
            , outermost_ { hir_cached_design_object_depth_++ == 0U }
        {
        }
        CachedDesignObjectScope(const CachedDesignObjectScope&) = delete;
        CachedDesignObjectScope& operator=(const CachedDesignObjectScope&)
            = delete;
        ~CachedDesignObjectScope()
        {
            --hir_cached_design_object_depth_;
            if (outermost_) {
                hir_cached_design_objects_
                    += lowerer_.design_object_count() - before_;
                hir_cached_design_writes_ += design_writes_noted() - writes_;
                if (lowerer_.design_.container_objects_.size() != containers_
                    && support::trace_enabled(
                        support::TraceChannel::hir_frames)) {
                    hir_cached_container_ranges_.emplace_back(containers_,
                        lowerer_.design_.container_objects_.size());
                }
            }
        }

    private:
        const Lowerer& lowerer_;
        std::size_t before_ { };
        std::size_t containers_ { };
        std::size_t writes_ { };
        bool outermost_ { };
    };
    [[nodiscard]] std::size_t design_object_count() const noexcept
    {
        return design_.signals_.size() + design_.container_objects_.size()
            + design_.string_objects_.size();
    }
    [[nodiscard]] std::optional<SignalId> request_package_constant_signal(
        const semantic::DeclarationId declaration) const
    {
        ++package_object_requests_;
        return body_cache_note_request(0U, declaration,
            cached_design_objects([&] { return package_constant_signal_(declaration); }));
    }
    [[nodiscard]] std::optional<ContainerObjectId>
    request_package_container_object(
        const semantic::DeclarationId declaration) const
    {
        ++package_object_requests_;
        return body_cache_note_request(1U, declaration,
            cached_design_objects([&] { return package_container_object_(declaration); }));
    }
    [[nodiscard]] std::optional<StringObjectId> request_package_string_object(
        const semantic::DeclarationId declaration) const
    {
        ++package_object_requests_;
        return body_cache_note_request(2U, declaration,
            cached_design_objects([&] { return package_string_object_(declaration); }));
    }
    [[nodiscard]] std::optional<ContainerObjectId>
    request_package_protected_object(
        const semantic::DeclarationId declaration) const
    {
        ++package_object_requests_;
        return body_cache_note_request(3U, declaration,
            cached_design_objects([&] { return package_protected_object_(declaration); }));
    }
    const StringObjectBindings& string_objects_;
    const ReadOnlyStringBindings& read_only_string_objects_;
    const ContainerObjectBindings& container_objects_;
    const ReadOnlyContainerBindings& read_only_container_objects_;
    std::vector<Diagnostic>& diagnostics_;
    // Mutable so that a const shape proof can lower in a derived parameter
    // unit (HirUnitSwap restores it).
    mutable const semantic::SpecializedHirUnit* specialized_hir_unit_ { };
    const VhdlDeclarationSignals* hir_vhdl_declaration_signals_ { };
    const std::vector<const semantic::SpecializedHirUnit*>*
        ancestor_systemverilog_specializations_ { };
    const CoverageHirContext* coverage_hir_context_ { };
    CoverageFsmDrafts* coverage_fsm_drafts_ { };
    std::map<std::pair<std::uint32_t, std::string>,
        std::optional<std::vector<CoverageFsmHint>>>
        coverage_fsm_hints_;
    bool coverage_hir_process_active_ { };
    // Inside a VHDL sequential conditional assignment: its generated
    // assignments and nested conditionals are not separate statements.
    bool coverage_hir_conditional_assignment_chain_ { };
    // Set for one function call lowered as a call statement, whose result is
    // discarded and which may name a void function.
    bool discarding_call_result_ { };
    void set_systemverilog_interface_tables(
        const std::unordered_map<std::string, std::uint64_t>* handles,
        const std::unordered_map<std::string,
            SystemVerilogInterfaceInstanceType>* types,
        const HirInstanceUnits* instance_units,
        const InterfaceExportMap* exports,
        const std::unordered_set<std::string>* design_element_instances)
        noexcept;
    PathKeyedTableView<std::unordered_map<std::string, std::uint64_t>>
        systemverilog_interface_handles_ { };
    // The reverse index of the same table when the builder's own table was
    // given (null otherwise: lookups then scan).
    const SystemVerilogInterfaceHandleMap* systemverilog_interface_handle_index_ {
    };
    PathKeyedTableView<
        std::unordered_map<std::string, SystemVerilogInterfaceInstanceType>>
        systemverilog_interface_types_ { };
    // Each interface instance's specialization, by instance path: a
    // function or task called through the instance has its types
    // (IEEE 1800-2017 25.7).
    PathKeyedTableView<HirInstanceUnits> systemverilog_instance_units_ { };
    // The same tables by occurrence (gate BE H2/H3).
    const OccurrenceInterfaceTables* occurrence_interface_tables_ { };
    // The paths of the module, interface and program instances among them.
    const std::unordered_set<std::string>*
        systemverilog_design_element_instances_ { };
    // The instance defining each subroutine a modport exports, keyed
    // "<interface handle>:<name>" (IEEE 1800-2017 25.7.3).
    const InterfaceExportMap* systemverilog_interface_exports_ { };
    [[nodiscard]] const semantic::SpecializedHirUnit* hir_callee_unit(
        const InterfaceReceiver& receiver) const;
    // The interface instance a receiver path designates: a path through an
    // interface port denotes the instance connected to it, which shares its
    // handle (IEEE 1800-2023 25.3).
    [[nodiscard]] std::string hir_interface_instance_path(
        const std::string& path) const;
    // Records the read of `signal` into `destination` by the body of a
    // callable that another instance defines (`u1.peek()`, run in the
    // calling process) as a hierarchical read of that instance, so that SDF
    // annotation gives it the delayed copy of a load port (IEEE 1364-2005
    // 16.2.4: a reference to the port provides the delayed value wherever it
    // occurs). The body is lowered once for the instance it belongs to, but
    // the process that calls it is outside that instance.
    void mark_callee_instance_read(RegisterId destination, SignalId signal);
    // The lowering caches whose entries hold for one specialized unit: what
    // set_specialized_hir_unit and a clearing HirUnitSwap drop
    // (clear_hir_unit_caches), the VHDL query caches that
    // clear_hir_pure_integral_attempt_cache drops with them included. Each
    // container travels with the counts that bound it; the profile counts
    // (hits, misses, cap drops) stay with the lowerer. A cache member added
    // to the lowerer that the unit determines belongs here and in
    // exchange_hir_unit_caches.
    struct HirUnitCaches {
        std::unordered_map<std::size_t,
            std::vector<HirEffectiveVhdlSubtypeCacheEntry>>
            effective_vhdl_subtype;
        std::size_t effective_vhdl_subtype_entries { };
        std::size_t effective_vhdl_subtype_bytes { };
        std::map<semantic::ExpressionId,
            std::vector<HirExpressionResolutionCacheEntry>>
            expression_resolution;
        std::size_t expression_resolution_entries { };
        std::size_t expression_resolution_bytes { };
        std::map<std::uint32_t,
            std::map<std::string, std::optional<semantic::TypeId>,
                std::less<>>>
            vhdl_subtype_name;
        std::size_t vhdl_subtype_name_entries { };
        std::size_t vhdl_subtype_name_bytes { };
        std::map<semantic::ExpressionId, std::optional<std::int64_t>>
            pure_integral_attempt;
        std::unordered_map<std::uint32_t,
            std::vector<HirVhdlExpressionSubtypeCacheEntry>>
            vhdl_expression_subtype;
        std::size_t vhdl_expression_subtype_entries { };
        std::unordered_map<HirVhdlQueryKey, std::optional<std::size_t>,
            HirVhdlQueryKeyHash>
            vhdl_width;
        std::unordered_map<HirVhdlQueryKey, HirVhdlShape, HirVhdlQueryKeyHash>
            vhdl_shape;
        std::unordered_map<HirVhdlQueryKey,
            std::optional<HirVhdlArraySelection>, HirVhdlQueryKeyHash>
            vhdl_array_selection;
        std::unordered_map<std::uint32_t,
            std::vector<HirVhdlFunctionCallCacheEntry>>
            vhdl_function_call;
        std::size_t vhdl_function_call_entries { };
        std::unordered_map<std::string,
            std::vector<HirVhdlCallableCacheEntry>>
            vhdl_callable;
        std::size_t vhdl_callable_entries { };
        std::size_t vhdl_callable_bytes { };
        std::unordered_map<std::uint64_t,
            const semantic::VhdlNativeIntrinsic*>
            vital_native;
        const semantic::SpecializedHirUnit* vital_native_unit { };
        // hir_unit_cache_epoch() when these entries were last valid: a
        // bundle of another epoch is dropped before it is used again.
        std::uint64_t epoch { };
        void clear() noexcept;
    };
    // Exchanges the lowerer's unit caches with `stored`: O(1), each
    // container's storage changes hands.
    void exchange_hir_unit_caches(HirUnitCaches& stored) const noexcept;
    // Drops the lowerer's unit caches (the clear on a unit change).
    void clear_hir_unit_caches() const noexcept;
    // Advances whenever the lowerer drops its VHDL query caches (a process
    // reset, the outermost subtype cache scope, a clearing unit change):
    // the callable frame indices cached entries are keyed by may then name
    // other frames. clear_hir_vhdl_query_caches advances it.
    [[nodiscard]] std::uint64_t hir_unit_cache_epoch() const noexcept
    {
        return hir_unit_cache_epoch_;
    }
    // K4 B3 derived parameter specializations (IEEE 1076-2008 5.3.2.2 e),
    // 14.6 b)): the identity of the unit a VHDL subprogram body is lowered
    // in when its call fixes a formal's value or index ranges.
    struct HirVhdlParameterUnitKey {
        // The root (instance) unit, or the lexical parent's derived unit
        // for a nested subprogram; never the caller's derived unit.
        const semantic::SpecializedHirUnit* base { };
        semantic::DeclarationId body;
        // Static values by formal, the body formal and its profile formal
        // alike; sorted, one entry per formal.
        std::vector<std::pair<semantic::DeclarationId, std::int64_t>> values;
        // The constrained shape by formal (index ranges, element
        // constraints); sorted, one entry per formal.
        std::vector<std::pair<semantic::DeclarationId, CallableKey>> shapes;
        friend bool operator==(const HirVhdlParameterUnitKey&,
            const HirVhdlParameterUnitKey&) = default;
    };
    struct HirVhdlParameterUnitKeyLess {
        [[nodiscard]] bool operator()(const HirVhdlParameterUnitKey& left,
            const HirVhdlParameterUnitKey& right) const noexcept
        {
            if (left.base != right.base) {
                return std::less<const semantic::SpecializedHirUnit*> { }(
                    left.base, right.base);
            }
            if (left.body != right.body) {
                return left.body < right.body;
            }
            if (left.values != right.values) {
                return left.values < right.values;
            }
            return left.shapes < right.shapes;
        }
    };
    // A shape proof of a call lowered in a derived parameter unit
    // (hir_vhdl_function_result_proof, hir_vhdl_returned_result_shape).
    // Some proofs also read the call's actuals (a STRING actual's bounds, a
    // returned formal's actual), and a constrained formal's actual is not
    // in the unit's key: an entry is one call expression's, in one scope
    // being lowered and process scope (as the function-call cache keys
    // them), caller frame and unrolled loop iteration, and lasts one cache
    // epoch (proof_epoch).
    struct HirVhdlParameterProofKey {
        semantic::DeclarationId callee;
        bool returned { };
        bool record_result { };
        std::uint32_t expression { };
        semantic::ScopeId scope;
        semantic::ScopeId process_scope;
        std::optional<std::size_t> callable;
        std::vector<std::pair<semantic::DeclarationId, std::int64_t>>
            loop_values;
        friend auto operator<=>(const HirVhdlParameterProofKey&,
            const HirVhdlParameterProofKey&) = default;
    };
    // The unit caches of a derived unit the lowerer lowers in for a while,
    // exchanged in by HirUnitSwap so that neither its nor the caller's are
    // cleared.
    struct HirUnitCacheSlot {
        HirUnitCaches caches;
        // While a swap into the unit is active, `caches` holds the
        // caller's caches; a nested swap into the unit then clears instead.
        bool caches_lent { };
    };
    struct HirVhdlParameterUnit : HirUnitCacheSlot {
        // Null when the derivation was refused; the call then lowers
        // without one.
        std::unique_ptr<semantic::SpecializedHirUnit> unit;
        // Proof results under this unit (see HirVhdlParameterProofKey).
        std::map<HirVhdlParameterProofKey,
            std::optional<HirVhdlFunctionResultShape>>
            proof_results;
        // hir_unit_cache_epoch() of proof_results.
        std::uint64_t proof_epoch { };
        // The unit of the instance being lowered that the derivation chain
        // starts from (the key's base, or its base's root).
        const semantic::SpecializedHirUnit* root { };
        // The lexical parent's derived unit this one was derived from, if
        // any (the key's base when it is not `root`).
        HirVhdlParameterUnit* parent { };
        // The callee body's own scope: a subprogram declared within it is
        // derived from this unit (hir_vhdl_parameter_base).
        semantic::ScopeId body_scope;
    };
    // How a call past the budget lowers (hir_vhdl_call_parameter_unit):
    // `generic` when without its static values; `fixed`, by formal
    // position, the formals whose facts a native operation needs, which
    // its unit still fixes (they stay facts of the frame's key).
    struct HirVhdlGenericCall {
        bool generic { };
        std::vector<bool> fixed;
        [[nodiscard]] bool fixes(const std::size_t index) const noexcept
        {
            return index < fixed.size() && fixed[index];
        }
        explicit operator bool() const noexcept { return generic; }
    };
    // A call's parameter facts by formal, the body formal and its profile
    // formal alike: what a derived parameter unit replaces.
    struct HirVhdlParameterFacts {
        std::vector<std::pair<semantic::DeclarationId, std::int64_t>> values;
        std::vector<std::pair<semantic::DeclarationId,
            std::vector<std::optional<HirPackedRange>>>>
            ranges;
        std::vector<std::pair<semantic::DeclarationId,
            std::vector<semantic::vhdl::ElementConstraint>>>
            element_constraints;
    };
    // The derived parameter unit (K4 B3) `facts` give `body`, derived from
    // `parent` (a lexical parent's derived unit) or else from `root`; null
    // when the facts fix no formal (a partly known shape fixes nothing),
    // the derivation is refused, or the budget is spent.
    // `native_exempt`: the facts are those a native operation needs, which
    // are derived past the budget (hir_vhdl_native_parameter_unit).
    [[nodiscard]] HirVhdlParameterUnit* hir_vhdl_parameter_unit_for(
        HirVhdlParameterUnit* parent,
        const semantic::SpecializedHirUnit* root,
        semantic::DeclarationId body,
        const HirVhdlParameterFacts& facts,
        bool native_exempt = false) const;
    // The unit a call's formals are fixed against: the instance unit, not
    // the derived unit of a body being lowered (HirVhdlParameterUnitKey).
    [[nodiscard]] const semantic::SpecializedHirUnit*
    hir_vhdl_parameter_root_unit() const noexcept;
    // Whether an expression of the specialization being lowered is
    // evaluated before the run: the type validator's set
    // (vhdl_expressions_evaluated_before_run), which owns the rule. A
    // static length or waveform-order error of a statement outside it is
    // reported when (and if) the statement executes (owner 12-03, V69;
    // IEEE 1076-2008 14.7.5.2, 10.5.2.2, 10.6.2.1). Derived only when a
    // statement has such an error; true when the unit is not an
    // architecture or package.
    [[nodiscard]] bool hir_vhdl_evaluated_before_run(
        semantic::ExpressionId expression) const;
    // Assigns `value` to a null slice, which has no elements: the value is
    // evaluated, and one with elements is a length error (IEEE 1076-2008
    // 10.5.2.1, 10.6.2.1). None when the value's length is not known here
    // and no container or string holds it; else whether it was lowered.
    std::optional<bool> lower_hir_vhdl_null_slice_assignment(
        semantic::ExpressionId value, const frontend::SourceSpan& span);
    // `Report` + `Halt` of a check that fails whenever the statement
    // executes, as the run-time length check reports it.
    void lower_hir_vhdl_statement_failure(std::string message,
        const frontend::SourceSpan& span,
        runtime::simir::RunTimeCheck check);
    mutable const semantic::SpecializedHirUnit*
        hir_vhdl_evaluated_owner_ { };
    mutable std::optional<std::unordered_set<std::uint32_t>>
        hir_vhdl_evaluated_before_run_;
    // The derived unit of the subprogram, being lowered or proven, that
    // lexically encloses a subprogram declared in `declaration_scope`; null
    // for one declared outside every subprogram whose unit is derived.
    [[nodiscard]] HirVhdlParameterUnit* hir_vhdl_parameter_base(
        semantic::ScopeId declaration_scope) const;
    // A formal of `callable` as the callable declares it (IEEE 1076-2008
    // 4.2.2.2, 5.3.2.2 e)): read in the unit the callable is declared in
    // (hir_vhdl_parameter_base, else the instance unit), never in a derived
    // unit that fixed it for the activation being lowered. A call of a
    // body from within its own activation (a recursive call) binds its
    // actuals to the open formal, not to the caller's constrained copy.
    [[nodiscard]] std::optional<semantic::CompiledDeclarationView>
    hir_vhdl_declared_formal(semantic::DeclarationId callable,
        semantic::DeclarationId formal) const;
    // The unit the body of frame `callable_index` lowers in: its own
    // derived unit (set when the call created the frame,
    // hir_vhdl_call_parameter_unit), else its lexical parent's.
    [[nodiscard]] HirVhdlParameterUnit* hir_vhdl_frame_parameter_unit(
        std::size_t callable_index) const;
    // By actual index, as a call site keys its frame.
    using HirVhdlIndexedValues
        = std::vector<std::pair<std::size_t, std::int64_t>>;
    using HirVhdlIndexedRanges = std::vector<std::pair<std::size_t,
        std::vector<std::optional<HirPackedRange>>>>;
    using HirVhdlIndexedElements = std::vector<std::pair<std::size_t,
        std::vector<semantic::vhdl::ElementConstraint>>>;
    // A call's facts by formal: each actual index's body formal of `body`
    // (`formals`) and, for a subprogram declared apart from its body, the
    // profile formal of `profile_key` alike.
    [[nodiscard]] HirVhdlParameterFacts hir_vhdl_call_parameter_facts(
        semantic::DeclarationId body,
        std::optional<semantic::DeclarationId> profile_key,
        std::span<const semantic::DeclarationId> formals,
        const HirVhdlIndexedValues& values,
        const HirVhdlIndexedRanges& ranges,
        const HirVhdlIndexedElements& elements) const;
    // The derived parameter unit of a call whose new frame a call site
    // keys by these facts, decided before the key is made: the (base,
    // body) budget is counted by hir_vhdl_parameter_unit alone, so a frame
    // keyed by facts always has its unit. Past the budget (a key not built
    // yet) the call's static values are dropped from `values` and
    // `generic` is set: the frame is keyed and lowered without them, its
    // formals' values known at run time as for a call of non-static
    // actuals (9.4.3). Nothing is derived for its index ranges or element
    // constraints either: the caller passes each formal it can as a shaped
    // value whose range is the actual's at run time
    // (hir_vhdl_shaped_formal_profile with runtime_shape); any other
    // formal's shape stays a fact of the frame alone.
    [[nodiscard]] HirVhdlParameterUnit* hir_vhdl_call_parameter_unit(
        semantic::DeclarationId body,
        std::optional<semantic::DeclarationId> profile_key,
        std::span<const semantic::DeclarationId> formals,
        HirVhdlIndexedValues& values,
        const HirVhdlIndexedRanges& ranges,
        const HirVhdlIndexedElements& elements,
        HirVhdlGenericCall& generic,
        std::optional<semantic::ExpressionId> call = std::nullopt) const;
    // Calls past the budget lowered without their static values.
    mutable std::size_t hir_vhdl_parameter_generic_calls_ { };
    // What a native operation needs of a formal or an expression: its shape
    // (index ranges), or, as a size operand, its value; a call whose result
    // is a native operation's operand needs every fact of its own
    // (hir_vhdl_native_call).
    static constexpr std::uint8_t hir_vhdl_native_shape { 1U };
    static constexpr std::uint8_t hir_vhdl_native_value { 2U };
    static constexpr std::uint8_t hir_vhdl_native_call { 4U };
    // Past the budget, the derived unit of the facts of a call that a
    // native operation needs (owner decision 11-24, native shapes exempt):
    // natively lowered IEEE and Synopsys subprograms take operands of
    // static shape, so those shapes are still derived; values and all
    // other shapes stay budgeted. Null when none is needed. `fixed` gets,
    // by position, the formals whose facts the unit fixes. Decided by the
    // callee's native identity (hir_vhdl_native_callee), never by spelling;
    // counted by hir_vhdl_parameter_unit.
    [[nodiscard]] HirVhdlParameterUnit* hir_vhdl_native_parameter_unit(
        HirVhdlParameterUnit* parent,
        const semantic::SpecializedHirUnit* root,
        semantic::DeclarationId body,
        std::optional<semantic::DeclarationId> profile_key,
        std::span<const semantic::DeclarationId> formals,
        const HirVhdlIndexedValues& values,
        const HirVhdlIndexedRanges& ranges,
        const HirVhdlIndexedElements& elements,
        std::optional<semantic::ExpressionId> call,
        std::vector<bool>* fixed) const;
    // By formal position, what native operations need of a call's facts:
    // every fact when the call's result is a native operation's operand
    // (`call`, its scope marked), else its body's formal needs.
    [[nodiscard]] std::vector<std::uint8_t> hir_vhdl_native_call_needs(
        semantic::DeclarationId body,
        std::optional<semantic::ExpressionId> call,
        std::size_t formals) const;
    // By formal position, what native operations in `body` need of its
    // formals: those its expressions name in a native operation's operand,
    // or in an actual whose callee formal is needed (memoized; a body
    // being analysed answers none).
    [[nodiscard]] const std::vector<std::uint8_t>&
    hir_vhdl_native_formal_needs(semantic::DeclarationId body) const;
    // Marks what native operations need of the expressions of `scope`
    // (once per scope) in hir_vhdl_native_contexts_.
    void mark_hir_vhdl_native_scope(semantic::ScopeId scope) const;
    void mark_hir_vhdl_native_context(semantic::ExpressionId expression,
        std::uint8_t needs) const;
    // Expression id -> hir_vhdl_native_* needs; scopes marked; body needs.
    mutable std::unordered_map<std::uint32_t, std::uint8_t>
        hir_vhdl_native_contexts_;
    mutable std::unordered_set<std::uint32_t> hir_vhdl_native_scopes_;
    mutable std::unordered_map<std::uint32_t, std::vector<std::uint8_t>>
        hir_vhdl_native_needs_;
    // Units derived past the budget for native operations.
    mutable std::size_t hir_vhdl_parameter_native_units_ { };
    // Builds the derived unit of a key from its base
    // (SpecializedHirUnit::with_parameter_bindings); null when refused.
    using HirVhdlParameterUnitBuilder
        = std::function<std::unique_ptr<semantic::SpecializedHirUnit>(
            const semantic::SpecializedHirUnit& base)>;
    // The derived unit of `key`, built by `build` on first use and kept for
    // the lowerer's life; null when the key replaces nothing, the derivation
    // was refused, or the (base, body) pair has used its budget. Past the
    // budget a call lowers unspecialized (run-time shapes, values passed by
    // copy), which computes the same values (9.4.3: formals are never
    // static). The budget is counted here alone. Keys are canonicalized
    // (sorted); a formal named twice is a logic error.
    // A `native_exempt` key is derived past the budget, counted apart.
    [[nodiscard]] HirVhdlParameterUnit* hir_vhdl_parameter_unit(
        HirVhdlParameterUnitKey key,
        const HirVhdlParameterUnitBuilder& build,
        bool native_exempt = false) const;
    // The derived parameter units one (base unit, callee body) pair may
    // build before its calls lower unspecialized: none (REPLAN C1: calls
    // invoke the shared program; FSIM_HIR_VHDL_PARAMETER_UNIT_BUDGET was
    // deleted).
    static constexpr std::size_t default_hir_vhdl_parameter_unit_budget {
        0U
    };
    [[nodiscard]] static std::size_t hir_vhdl_parameter_unit_budget() noexcept;
    // Lowerer-owned like hir_class_units_: entries are built once
    // and never dropped, so frames may hold their addresses.
    mutable std::map<HirVhdlParameterUnitKey,
        std::unique_ptr<HirVhdlParameterUnit>, HirVhdlParameterUnitKeyLess>
        hir_vhdl_parameter_units_;
    // Units built per (base unit, callee body), against the budget.
    mutable std::map<
        std::pair<const semantic::SpecializedHirUnit*, semantic::DeclarationId>,
        std::size_t>
        hir_vhdl_parameter_unit_counts_;
    // Keys the budget turned away.
    mutable std::size_t hir_vhdl_parameter_unit_budget_refusals_ { };
    // Lowers in another specialization for its lifetime; a null unit keeps
    // the current one. The lowerer's unit caches are cleared on entry and on
    // exit, except for a derived parameter unit, whose own caches are
    // exchanged with the caller's on entry and back on exit, so both
    // survive.
    class HirUnitSwap {
    public:
        HirUnitSwap(
            const Lowerer& lowerer, const semantic::SpecializedHirUnit* unit);
        HirUnitSwap(const Lowerer& lowerer, HirVhdlParameterUnit& unit);
        // Exchange mode into `unit`, whose caches `slot` keeps.
        HirUnitSwap(const Lowerer& lowerer,
            const semantic::SpecializedHirUnit* unit, HirUnitCacheSlot& slot);
        ~HirUnitSwap();
        HirUnitSwap(const HirUnitSwap&) = delete;
        HirUnitSwap& operator=(const HirUnitSwap&) = delete;

    private:
        const Lowerer& lowerer_;
        const semantic::SpecializedHirUnit* saved_ { };
        bool active_ { };
        // Exchange mode: the derived unit whose slot holds the caller's
        // caches meanwhile, and the cache epoch they were parked in.
        HirUnitCacheSlot* parked_ { };
        std::uint64_t parked_epoch_ { };
    };
    // The cache slots of the class-scope units lowered in, by unit: a
    // slot's caches carry the epoch they were valid under, so a slot is
    // never read for another unit's entries (HirUnitSwap clears a stale
    // one).
    [[nodiscard]] HirUnitCacheSlot& hir_class_scope_cache_slot(
        const semantic::SpecializedHirUnit* unit) const;
    mutable std::unordered_map<const semantic::SpecializedHirUnit*,
        std::unique_ptr<HirUnitCacheSlot>>
        hir_class_scope_cache_slots_;
    // The derived parameter unit a body or shape proof is being read in
    // (HirVhdlParameterScope); null outside one.
    mutable HirVhdlParameterUnit* hir_active_vhdl_parameter_unit_ { };
    // Reads a body or shape proof in a derived parameter unit for its
    // lifetime (an exchanging HirUnitSwap), and marks it active so the
    // calls inside fix their formals against its root, not against it.
    class HirVhdlParameterScope {
    public:
        HirVhdlParameterScope(const Lowerer& lowerer,
            HirVhdlParameterUnit& unit);
        ~HirVhdlParameterScope();
        HirVhdlParameterScope(const HirVhdlParameterScope&) = delete;
        HirVhdlParameterScope& operator=(const HirVhdlParameterScope&)
            = delete;

    private:
        const Lowerer& lowerer_;
        HirVhdlParameterUnit* saved_ { };
        HirUnitSwap swap_;
    };
    // Runs a package, $unit or other cross-unit body under the revision of
    // the unit that declares it, not of the unit being lowered: units of
    // different SystemVerilog standards mix (IEEE 1800-2023 Annex C keeps
    // each compilation under its own revision).
    class HirStandardScope {
    public:
        HirStandardScope(Lowerer& lowerer, semantic::ScopeId scope);
        ~HirStandardScope();
        HirStandardScope(const HirStandardScope&) = delete;
        HirStandardScope& operator=(const HirStandardScope&) = delete;

    private:
        Lowerer& lowerer_;
        frontend::StandardRevision saved_;
    };
    [[nodiscard]] frontend::StandardRevision hir_scope_systemverilog_standard(
        semantic::ScopeId scope) const;
    const ContainerDeclarationBindings*
        container_declaration_bindings_ { };
    semantic::ScopeId hir_process_scope_;
    // The generated scope name a process body's own static storage is
    // published under, when it is; empty otherwise.
    std::string hir_process_static_scope_;
    // The scope of the process being lowered, where the scope paths of its
    // debug locals start.
    semantic::ScopeId hir_debug_root_scope_ { };
    // The expression that re-reads an update statement's own target (the
    // first operand of its normalized binary value) while the update is
    // lowered; its container read is an allocating read (7.8.7).
    std::optional<semantic::ExpressionId> hir_update_target_read_;
    // The debugger name ordinal of each unnamed scope that declares
    // something, computed on first use.
    mutable std::optional<std::unordered_map<std::uint32_t, std::uint32_t>>
        debug_unnamed_scope_ordinals_;
    std::map<std::size_t, SignalId>
        readonly_signal_write_operations_;
    std::unordered_map<std::uint32_t, RegisterId> hir_local_registers_;
    // The registers of each prev() node of a PSL sampling statement, by
    // expression id: slot k holds the operand's value k + 1 ticks ago.
    std::unordered_map<std::uint32_t, std::vector<RegisterId>>
        hir_vhdl_psl_prev_slots_;
    std::unordered_map<std::uint32_t, StringRegisterId>
        hir_local_string_registers_;
    std::unordered_map<std::uint32_t, ContainerRegisterId>
        hir_local_container_registers_;
    std::unordered_map<std::uint32_t, ContainerType>
        hir_local_container_types_;
    // Process-level locals while deferred callable bodies are lowered. A
    // subprogram declared in a process shares the process register file and
    // may name the process's variables (IEEE 1076-2008 4.3 and 10.6.2.1).
    std::unordered_map<std::uint32_t, RegisterId>
        hir_enclosing_local_registers_;
    std::unordered_map<std::uint32_t, StringRegisterId>
        hir_enclosing_local_string_registers_;
    struct HirVhdlCapturedScalarRange {
        semantic::SourceSpanId source;
        RegisterId left;
        RegisterId right;
        bool descending { };
        // The direction when only the elaboration of the declaration gives
        // it (`range a'range` of an array whose bounds are known only at
        // run time, 16.2.3): a one-bit register, 1 when ascending;
        // `descending` is then unused.
        std::optional<RegisterId> ascending;
        // With `ascending`, its negation (1 when descending), for the run-time
        // bounds of a STRING whose index range is such a named range
        // (`string(s'range)` of an `s` whose direction only run time gives,
        // hir_vhdl_runtime_string_bounds).
        std::optional<RegisterId> descending_register;
        // A REAL range (5.2.5): the bounds are 64-bit REAL values.
        bool real { };
        // An enumeration range (5.2.2): the bounds are 32-bit positions.
        bool enumeration { };
    };
    // The captures of the activations being lowered, innermost last (a
    // stack: an activation appends its captures and is cut back to its
    // entry size on exit), indexed by source range so the innermost
    // capture of a range is found in O(1).
    class HirVhdlCapturedScalarRanges {
    public:
        using value_type = HirVhdlCapturedScalarRange;
        using const_iterator = std::vector<value_type>::const_iterator;
        using const_reverse_iterator
            = std::vector<value_type>::const_reverse_iterator;
        [[nodiscard]] std::size_t size() const noexcept
        {
            return items_.size();
        }
        [[nodiscard]] const_iterator begin() const noexcept
        {
            return items_.begin();
        }
        [[nodiscard]] const_iterator end() const noexcept
        {
            return items_.end();
        }
        [[nodiscard]] const_reverse_iterator rbegin() const noexcept
        {
            return items_.rbegin();
        }
        [[nodiscard]] const_reverse_iterator rend() const noexcept
        {
            return items_.rend();
        }
        void push_back(const value_type& range)
        {
            items_.push_back(range);
            if (range.source.valid()) {
                try {
                    positions_[range.source.value()].push_back(
                        items_.size() - 1U);
                } catch (...) {
                    items_.pop_back();
                    throw;
                }
            }
        }
        // Appends [first, last); `position` is always end() (a stack).
        template <typename Iterator>
        void insert(const const_iterator position, Iterator first,
            const Iterator last)
        {
            static_cast<void>(position);
            for (; first != last; ++first) {
                push_back(*first);
            }
        }
        // Cuts the stack back to `count` captures (never grows it).
        void resize(const std::size_t count)
        {
            while (items_.size() > count) {
                const auto& last = items_.back();
                if (last.source.valid()) {
                    const auto found = positions_.find(last.source.value());
                    if (found != positions_.end()) {
                        found->second.pop_back();
                        if (found->second.empty()) {
                            positions_.erase(found);
                        }
                    }
                }
                items_.pop_back();
            }
        }
        void clear() noexcept
        {
            items_.clear();
            positions_.clear();
        }
        // The innermost capture of the range written at `source`, or null.
        [[nodiscard]] const value_type* innermost(
            const semantic::SourceSpanId source) const
        {
            if (!source.valid()) {
                return nullptr;
            }
            const auto found = positions_.find(source.value());
            return found == positions_.end() || found->second.empty()
                ? nullptr
                : &items_[found->second.back()];
        }

    private:
        std::vector<value_type> items_;
        std::unordered_map<std::uint32_t, std::vector<std::size_t>>
            positions_;
    };
    // `when_ascending` where the captured range ascends, else
    // `when_descending`.
    [[nodiscard]] RegisterId hir_vhdl_captured_direction_select(
        const HirVhdlCapturedScalarRange& captured, RegisterId when_ascending,
        RegisterId when_descending);
    // The innermost capture of the dynamic scalar range written at
    // `source` (a per-activation list of a few subtypes), or null.
    [[nodiscard]] const HirVhdlCapturedScalarRange*
    hir_vhdl_captured_scalar_range(semantic::SourceSpanId source) const;
    // 'LEFT, 'RIGHT, 'LOW or 'HIGH of a scalar subtype whose range was
    // captured when its declaration was elaborated (a bound computed from a
    // formal, which is never static, IEEE 1076-2008 9.4.3, 14.4.2.5,
    // 16.2.2); nullopt for any other attribute or prefix.
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_captured_scalar_attribute(
        semantic::ExpressionId expression, std::size_t expected_width);
    // T'POS, T'VAL, T'SUCC, T'PRED, T'LEFTOF or T'RIGHTOF of such a subtype
    // (IEEE 1076-2008 16.2.2), checked against its captured bounds.
    [[nodiscard]] std::optional<RegisterId>
    lower_hir_vhdl_captured_scalar_function(
        const semantic::vhdl::Expression& attribute,
        const HirVhdlCapturedScalarRange& captured,
        std::size_t expected_width);
    struct HirCallableFrame {
        semantic::DeclarationId declaration;
        semantic::ScopeId scope;
        // The specialization of the interface instance whose function or
        // task this frame runs, or the class specialization unit a class
        // method body runs in (hir_class_specialization_unit), when it is
        // not the caller's.
        const semantic::SpecializedHirUnit* callee_unit { };
        // The derived parameter unit (hir_vhdl_parameter_unit) this VHDL
        // frame's body lowers in, when its actuals fix a formal's value or
        // index ranges; set lazily, after the body memo is consulted. Kept
        // apart from callee_unit, which refuses the design-wide body memo.
        // A frame whose call fixes no formal of its own lowers in its
        // lexical parent's unit (vhdl_parameter_parent).
        HirVhdlParameterUnit* vhdl_parameter_unit { };
        // The unit the lexical parent's body lowers in, when that is a
        // derived unit: the base of this frame's own derivation (up-level
        // names of the parent's formals see its facts, IEEE 1076-2008 4.2,
        // 12.1); set by inherit_enclosing_hir_frame_facts.
        HirVhdlParameterUnit* vhdl_parameter_parent { };
        // A function or procedure called from a process evaluates
        // 'DRIVING_VALUE in that caller process, even while its deferred body
        // is lowered in the callable's nested scope.
        std::optional<semantic::ScopeId> vhdl_driver_process_scope;
        // The generic package instance whose subprogram this frame runs,
        // after the instances enclosing it (`g1.nb`): its body's package
        // objects are that instance's (IEEE 1076-2008 4.9); part of the
        // frame key.
        std::vector<semantic::DeclarationId> vhdl_package_instance_path;
        HirCallableType type;
        RegisterId result { };
        StringRegisterId string_result { };
        std::optional<ContainerRegisterId> container_result;
        std::optional<ContainerRegisterId> container_result_default;
        std::optional<RegisterId> class_receiver;
        // The class specialization a class method body runs in; the body
        // is lowered in its class specialization unit (callee_unit), whose
        // actual identities bind its parameters (8.25).
        std::optional<std::uint32_t> class_specialization;
        InterfaceReceiver interface_receiver;
        // The private variables of the protected object a method frame
        // runs on; part of the frame key.
        std::vector<HirVhdlProtectedMember> vhdl_protected_members;
        // Protected-type formals and the anchors of their actual objects.
        std::unordered_map<std::uint32_t, ContainerObjectId>
            vhdl_protected_formals;
        // A method on a pool object: the access value each call site
        // passes, and the body's own copy of it.
        std::optional<RegisterId> vhdl_protected_receiver;
        std::optional<RegisterId> vhdl_protected_index;
        std::vector<semantic::DeclarationId> formals;
        std::vector<semantic::DeclarationId> profile_formals;
        std::vector<RegisterId> arguments;
        std::vector<StringRegisterId> string_arguments;
        std::vector<ContainerRegisterId> container_arguments;
        std::vector<std::optional<ContainerRegisterId>>
            container_output_defaults;
        std::vector<bool> argument_is_string;
        std::vector<bool> argument_is_container;
        std::vector<frontend::PortDirection> directions;
        // The static values the call fixes, by body and profile formal
        // (DeclarationId value).
        std::unordered_map<std::uint32_t, std::int64_t>
            static_integer_bindings;
        // Type parameters this frame binds to class handles (8.25), by
        // name.
        std::vector<std::string> handle_type_parameters;
        // Per-dimension shape facts: a present empty range means the caller
        // did not prove that dimension and it must not use type-level bounds.
        std::unordered_map<std::uint32_t,
            std::vector<std::optional<HirPackedRange>>> vhdl_formal_ranges;
        // Element constraints an unconstrained array formal takes from its
        // actual (IEEE 1076-2008 4.2.2.2), keyed like vhdl_formal_ranges.
        std::unordered_map<std::uint32_t,
            std::vector<semantic::vhdl::ElementConstraint>>
            vhdl_formal_element_constraints;
        // The bounds registers of unconstrained STRING formals whose
        // actuals' index ranges each call gives at run time
        // (allocate_hir_vhdl_string_formal_bounds), keyed like
        // vhdl_formal_ranges.
        std::unordered_map<std::uint32_t, HirVhdlStringFormalBounds>
            vhdl_string_formal_bounds;
        // The bounds registers of a LINE result (allocate_hir_vhdl_line_
        // frame_bounds); a LINE formal's are keyed by its string register.
        std::optional<HirVhdlStringFormalBounds> vhdl_line_result_bounds;
        // The left bound and direction of an unconstrained STRING result
        // (IEEE 1076-2008 6.4.2.2, 16.2: the returned value's, not 1 to its
        // length; KF-1217-3), which each return stores and a shared
        // program's invocation copies out (hir_shared_frame_interface).
        std::optional<HirVhdlStringFormalBounds> vhdl_string_result_bounds;
        // The result subtype an open VHDL result type takes from the call's
        // context; part of the frame key.
        std::optional<semantic::vhdl::SubtypeIndication> vhdl_result_subtype;
        // A result whose bounds the returned value gives at run time, held
        // in container_result; part of the frame key.
        std::optional<HirVhdlShapedProfile> vhdl_shaped_result;
        // Unconstrained array formals whose actuals' index ranges are known
        // only at run time (hir_vhdl_shaped_formal_profile): each holds its
        // actual as a shaped value, keyed like vhdl_formal_ranges; part of
        // the frame key.
        std::unordered_map<std::uint32_t, HirVhdlShapedLocal>
            vhdl_shaped_formals;
        std::string debug_name;
        // The frame key of a function call, from which
        // hir_callable_body_memo_key derives the body key.
        CallableKey memo_key;
        // Signal-class procedure formals denote their actual signal for the
        // whole call. Frames are specialized per actual signal set.
        std::unordered_map<std::uint32_t, HirRuntimeBinding> signal_formals;
        std::unordered_map<std::uint32_t, RegisterId> static_variables;
        // The registers of the body's formals and locals once lowered,
        // visible to subprograms declared inside it.
        std::unordered_map<std::uint32_t, RegisterId> body_registers;
        std::unordered_map<std::uint32_t, StringRegisterId>
            body_string_registers;
        // Scalar subtype bounds evaluated while this callable activation's
        // declarative part is elaborated, keyed by the source range.
        std::vector<HirVhdlCapturedScalarRange> body_vhdl_scalar_ranges;
        // The lexical callable frame whose locals and captured subtype ranges
        // this frame closes over. This identity is also part of the frame key.
        std::optional<std::uint32_t>
            enclosing_callable_invocation_identity;
        std::unordered_map<std::uint32_t, StringRegisterId>
            static_string_variables;
        std::unordered_map<std::uint32_t, ContainerRegisterId>
            static_container_variables;
        std::unordered_map<std::uint32_t, ContainerType>
            static_container_types;
        std::uint32_t invocation_identity { };
        std::vector<RegisterId> invocation_registers;
        std::vector<StringRegisterId> invocation_strings;
        std::vector<ContainerRegisterId> invocation_containers;
        std::vector<InstructionIndex> invocation_push_sites;
        std::optional<InstructionIndex> target;
        std::vector<InstructionIndex> call_sites;
        std::vector<InstructionIndex> return_jumps;
        bool allocated { };
        bool queued { };
        bool lowered { };
        bool snapshot_complete { };
        // The design's subprogram program this frame's calls invoke instead
        // of a body of the process's own (gate BF P1), once
        // hir_shared_subprogram has decided.
        std::optional<runtime::simir::SubprogramId> shared_subprogram;
        bool shared_decided { };
        // The objects its invocation binds to the program's container slots
        // (REPLAN R4, ElaboratedDesign::SubprogramRecord::container_slots).
        std::vector<runtime::simir::ContainerRef> shared_container_operands;
        bool function { true };
        // The design-level name prefix of this class method's static
        // locals; empty for any other callable (IEEE 1800-2017 6.21, 8.25).
        std::string class_static_scope;
        // The class or specialization identity holding them: with the
        // declaration, their key (gate BE H6).
        std::string class_static_identity;
    };
    void inherit_enclosing_hir_frame_facts(HirCallableFrame& frame) const;
    // The design's subprogram program for frame `callable`'s body (gate BF
    // P1): one lowered body every process with a frame of the same key
    // invokes, instead of a body of its own. Nullopt when the body is
    // lowered in the process: a frame whose interface is more than its
    // result and its packed, string and container formals, a body outside a
    // package, or a body whose program does more than compute (it suspends,
    // writes or reads a signal that is no constant, starts a process, or
    // reports a diagnostic while it lowers).
    [[nodiscard]] std::optional<runtime::simir::SubprogramId>
    hir_shared_subprogram(std::size_t callable);
    // The sharing key of frame `callable`, or nullopt when its frame cannot
    // be shared. A signal formal's actual enters it by shape (a contextual
    // program, REPLAN R3), never by identity.
    // A method frame on a declared protected object names the object by
    // its private variables' declarations when `protected_slots` (its
    // program reaches the object through container slots, REPLAN R4), else
    // by their storages.
    // A function at the top of the SystemVerilog module instance being
    // lowered is keyed by its specialization's overlay class when
    // `specialization_body` (owner 12-10, C2), else by the occurrence.
    [[nodiscard]] std::optional<CallableKey> hir_shared_subprogram_key(
        const HirCallableFrame& frame, bool protected_slots,
        bool specialization_body);
    // Whether frame's program can reach its protected objects through
    // container slots (REPLAN R4): a method frame on a declared object (a
    // pool object's method takes the access value, its storages are its
    // type's), or a frame with protected-type formals (their actuals are
    // declared objects, VHPROC-022).
    [[nodiscard]] static bool hir_protected_slot_frame(
        const HirCallableFrame& frame) noexcept;
    // The declared protected objects a frame's program reaches directly: the
    // object a method runs on (no formal), then each protected-type formal's
    // actual object in formal order, each by its members (anchor first).
    // Nullopt when one has no storage.
    struct HirProtectedRoot {
        std::optional<std::uint32_t> formal;
        std::vector<HirVhdlProtectedMember> members;
    };
    [[nodiscard]] std::optional<std::vector<HirProtectedRoot>>
    hir_vhdl_protected_roots(const HirCallableFrame& frame);
    // The protected type body of a protected-type formal (by formal
    // position), or null.
    [[nodiscard]] const semantic::vhdl::TypeDefinition*
    hir_vhdl_protected_formal_body(const HirCallableFrame& frame,
        std::size_t index);
    // The design objects a program reaches through the frame's protected
    // roots, in slot order, with where each comes from: each root's private
    // variables, those of its private protected objects (recursively), and
    // the heaps of each that exist (IEEE 1076-2008 5.6.2). Nullopt when a
    // nested object has no storage.
    struct HirProtectedSlot {
        ElaboratedDesign::ProtectedSlotSource source;
        ContainerObjectId storage { };
    };
    [[nodiscard]] std::optional<std::vector<HirProtectedSlot>>
    hir_vhdl_protected_slots(const HirCallableFrame& frame);
    // The objects an invocation of `frame` binds to the slots `sources`
    // describe; nullopt when one has another container type than the
    // program's (its frame is then lowered in the process).
    [[nodiscard]] std::optional<std::vector<ContainerObjectId>>
    hir_vhdl_protected_slot_objects(const HirCallableFrame& frame,
        std::span<const ElaboratedDesign::ProtectedSlotSource> sources);
    // The protected type body of a private variable of protected type, or
    // null for any other member.
    [[nodiscard]] const semantic::vhdl::TypeDefinition*
    hir_vhdl_protected_member_body(semantic::DeclarationId member);
    // The protected objects (anchors) whose identity a lowering used beyond
    // their storage: a protected object found by its name, not through the
    // active frame (hir_vhdl_protected_anchor), or whose path an item's
    // 'PATH_NAME names. A program reaching an object through slots refuses
    // them (its body would name the representative object).
    mutable std::unordered_set<ContainerObjectId> hir_protected_object_identities_;
    // The index of a signal's shape in ElaboratedDesign::signal_shapes_, or
    // the declaration fact that has no typed form yet (a spelling: the
    // signal is no contextual actual, REPLAN R3, owner 12-06).
    [[nodiscard]] std::variant<std::uint32_t, std::string_view>
    hir_signal_shape(SignalId signal);
    // The operands a frame's signal formals bind, in slot order (formal
    // position; a contextual program's slot k is the k-th). Nullopt when a
    // signal formal's actual is not a whole signal (a selection or a
    // part association), which a contextual program does not take yet.
    [[nodiscard]] std::optional<std::vector<runtime::simir::SignalRef>>
    hir_frame_signal_operands(const HirCallableFrame& frame) const;
    // Whether a VHDL entity or architecture subprogram's body names a
    // declaration of an entity or architecture outside its own region, by
    // declaration (REPLAN R5 S5: else its program is instance independent).
    [[nodiscard]] bool hir_vhdl_body_names_unit_object(
        const HirCallableFrame& frame);
    std::unordered_map<std::uint32_t, bool> hir_vhdl_unit_object_bodies_;
    // Why hir_frame_signal_operands last gave nullopt (hir-frames trace).
    mutable std::string_view hir_signal_operand_refusal_;
    // A frame's interface registers in frame order: its result, then each
    // formal's register; `callee` holds the register, `out` whether the
    // body's value comes back. Nullopt when a formal has no such register.
    [[nodiscard]] std::optional<std::vector<runtime::simir::SubprogramCopy>>
    hir_shared_frame_interface(const HirCallableFrame& frame) const;
    // For the shared invocation being lowered: an `in` formal's frame
    // register whose actual's register the invocation copies in directly
    // (no copy into the frame register first; the invocation's in copy is
    // the parameter's copy: IEEE 1076-2008 4.2.2.1; closure audit 12-17 item
    // 1: a 450,000-bit array was copied twice per call). Read and cleared by
    // emit_hir_shared_invocation.
    std::unordered_map<RegisterId, RegisterId> hir_shared_argument_sources_;
    // A call's in actuals that are the called frame's own argument
    // registers at another position (a recursive `f(b, a)` inside f): each
    // copied to a temporary first, as the frame copies would overwrite it
    // before it is read (IEEE 1076-2008 4.2.2.1, 14.6: every actual is
    // evaluated before the call). Audit r23 P1.
    void stage_hir_frame_actuals(std::size_t frame_index,
        std::vector<std::optional<RegisterId>>& actuals);
    // Whether `actual` can stand for in-mode frame register `argument` of
    // a shared invocation (a wide register of its width and domain).
    [[nodiscard]] bool hir_shared_argument_source(RegisterId argument,
        RegisterId actual) const;
    // The static link of a nested frame's program (REPLAN R4): the frames
    // lexically enclosing it, nearest first (`ancestors`, indices of this
    // lowerer's frames), and per ancestor the registers it makes visible
    // to the nested body (its formals and locals, the bounds and containers
    // of its shaped and string formals: IEEE 1076-2008 4.3, 12.1) in a
    // fixed order, keyed by declaration. `windows` lists each distinct
    // register once (kind and this lowerer's register): the program's
    // window registers in order, what an invocation binds them to.
    struct HirWindowPlan {
        struct Level {
            std::vector<std::pair<std::uint32_t, RegisterId>> packed;
            std::vector<std::pair<std::uint32_t, StringRegisterId>> strings;
            std::vector<std::pair<std::uint32_t, ContainerRegisterId>> shaped;
            std::vector<std::pair<std::uint32_t, HirVhdlStringFormalBounds>>
                string_bounds;
            // A LINE variable's designated object's bounds and access
            // value (hir_vhdl_line_bounds_), by its string register.
            std::vector<std::pair<StringRegisterId, HirVhdlStringFormalBounds>>
                line_bounds;
        };
        std::vector<std::size_t> ancestors;
        std::vector<Level> levels;
        std::vector<runtime::simir::SubprogramWindow> windows;
        // The window index of a register (kind in the top bits).
        std::unordered_map<std::uint64_t, std::uint32_t> window_of;
        [[nodiscard]] static std::uint64_t slot(
            const runtime::simir::SubprogramRegisterKind kind,
            const std::uint32_t reg) noexcept
        {
            return (static_cast<std::uint64_t>(kind) << 32U) | reg;
        }
    };
    // The plan of `frame`, nullopt when what encloses it is no plain
    // activation (hir_shared_window_refusal_ says why).
    [[nodiscard]] std::optional<HirWindowPlan> hir_shared_window_plan(
        const HirCallableFrame& frame) const;
    mutable std::string hir_shared_window_refusal_;
    struct HirSharedSubprogram {
        runtime::simir::Process program;
        std::vector<runtime::simir::SubprogramCopy> interface;
        std::vector<runtime::simir::Sensitivity> reads;
        std::uint32_t signal_slots { };
        std::vector<std::pair<std::uint32_t, runtime::simir::Sensitivity>>
            slot_reads;
        std::vector<SlotDriverRegion> slot_drivers;
        std::vector<ElaboratedDesign::ProtectedSlotSource> container_slots;
        std::vector<std::uint32_t> caller_heaps;
    };
    // Lower frame `frame`'s body as a subprogram program of its own, in a
    // lowerer with this one's context; nullopt when its program does more
    // than compute.
    [[nodiscard]] std::optional<HirSharedSubprogram>
    lower_hir_shared_subprogram(const HirCallableFrame& frame,
        const CallableKey& key, bool protected_slots);
    // Lower frame `callable`'s program under `key` (entered, with no
    // program) and record it; nullopt when it is refused. A program a call
    // inside its own lowering reached (a recursive call) is lowered again,
    // its id reserved first, so that call invokes it.
    [[nodiscard]] std::optional<runtime::simir::SubprogramId>
    lower_hir_shared_keyed(std::size_t callable, const CallableKey& key,
        bool protected_slots);
    // The persisted lowered-body cache (REPLAN R8, lowerer_body_cache.cpp).
    struct HirSharedNesting;
    // A design container a lowering makes once, at first use (REPLAN R8):
    // a package's VHDL support storage (`id` its declaration, `part` the
    // role), a heap's storage (`id` the access type, `part` 1 for the
    // issued handles, `owner` the owner occurrence or all ones) or the
    // anchor of a protected object a subprogram's variable declares in an
    // occurrence (`id` the variable, `owner` the occurrence). A replay makes
    // it again when `replayable` (a package's own object; a heap; an
    // anchor, in the replaying lowerer's occurrence).
    struct HirMadeContainer {
        enum Kind : std::uint8_t { support, heap, protected_anchor };
        Kind kind { };
        bool replayable { };
        std::uint32_t id { };
        std::uint32_t part { };
        std::uint32_t owner { 0xffff'ffffU };
    };
    // Makes it (name, type, span, owner occurrence; VHDL support storage
    // origin when not a heap) and notes it for the lowered-body cache; the
    // caller enters it in its table.
    ContainerObjectId make_hir_design_container(const HirMadeContainer& made,
        const std::string& name, const ContainerType& type,
        const frontend::SourceSpan& span, std::optional<OccurrenceId> owner);
    // Their names, by which the design finds them (container_by_name_): a
    // file's (role 0 its open flag, 1 its handle) or constant's (2 its
    // initialized flag, 3 its value) support storage in `scope` (a
    // hierarchy path or "package") under the package instance path
    // `instances`; a heap's of an owner path (or the protected pool).
    [[nodiscard]] static std::string hir_vhdl_support_storage_name(
        std::string_view scope, std::string_view instances,
        semantic::DeclarationId declaration, std::string_view name,
        std::uint32_t role);
    [[nodiscard]] static std::string hir_vhdl_heap_storage_name(
        std::string_view owner, std::uint32_t type, bool handles);
    // The package object requests of an outermost program lowering, in
    // order, with what each returned.
    struct BodyCacheRecording {
        // The disable labels the lowering asked about, with the answers.
        struct DisableLabel {
            bool declared { };
            std::string label;
            bool found { };
        };
        std::vector<DisableLabel> disable_labels;
        // A program of it named an object or the instance by a hierarchy
        // path (an external or hierarchical name, %m): what that resolves
        // to depends on units no key or validity unit names (audit C2).
        bool resolved_by_path { };
        std::vector<std::pair<std::uint8_t, std::uint32_t>> requests;
        std::vector<std::optional<std::uint32_t>> results;
        // The calls it recorded for VPI (record_vpi_callee), all for the
        // instance it lowers in (a child lowerer copies hierarchy_).
        std::vector<VpiCalleeInfo> vpi_callees;
        // The design writes (note_design_write) a replay makes again
        // without lowering: a key entered, a signal shape met.
        std::size_t replayable_writes { };
        // The member storage the lowering made (request object 4): the
        // anchor, what it made and the containers it made.
        struct ProtectedStorage {
            ContainerObjectId anchor { };
            std::vector<HirVhdlProtectedMemberSpec> members;
            std::vector<ContainerObjectId> made;
        };
        std::vector<ProtectedStorage> protected_storage;
        // The containers it made once by itself (request object 5).
        struct MadeContainer {
            HirMadeContainer made;
            ContainerObjectId container { };
        };
        std::vector<MadeContainer> made_containers;
    };
    // The design as an outermost program lowering began.
    struct BodyCacheMark {
        std::size_t first_program { };
        std::size_t signals { };
        std::size_t containers { };
        std::size_t strings { };
        std::uint64_t cached { };
        std::size_t published { };
        std::size_t diagnostics { };
        std::size_t writes { };
        std::uint64_t cached_writes { };
        std::uint64_t request_objects { };
        std::uint64_t request_writes { };
    };
    // The cache's state, or null when this elaboration has no store.
    [[nodiscard]] detail::LoweredBodyCacheState* body_cache_state() const;
    // The program `key` (entered, with no program) maps to, published from
    // the store; nullopt when the store has no usable entry.
    [[nodiscard]] std::optional<runtime::simir::SubprogramId>
    body_cache_replay(const CallableKey& key);
    // Records the group an outermost lowering of `key` made, when it can be
    // relocated.
    void body_cache_fill(const BodyCacheMark& mark,
        const BodyCacheRecording& recording, const HirSharedNesting& nesting);
    // What a key a replayed group entered maps to.
    [[nodiscard]] std::optional<ElaboratedDesign::SubprogramKey>
    body_cache_replayed_key(const CallableKey& key) const;
    // Program `program` was published under `key`.
    void body_cache_note_program(
        runtime::simir::SubprogramId program, const CallableKey& key) const;
    // Member storage made by a body outside any package object request,
    // with the design objects and writes counted from `objects`/`writes`:
    // recorded as a request the replay makes again (body_cache_fill counts
    // them as a request's).
    void body_cache_note_protected_storage(ContainerObjectId anchor,
        std::vector<HirVhdlProtectedMemberSpec> members,
        std::vector<ContainerObjectId> made, std::size_t objects,
        std::size_t writes) const
    {
        if (hir_request_depth_ != 0U || hir_shared_nesting_ == nullptr
            || hir_shared_nesting_->recording == nullptr) {
            return;
        }
        auto& recording = *hir_shared_nesting_->recording;
        recording.requests.emplace_back(std::uint8_t { 4U },
            static_cast<std::uint32_t>(recording.protected_storage.size()));
        recording.results.push_back(std::nullopt);
        recording.protected_storage.push_back({ anchor, std::move(members), std::move(made) });
        hir_request_design_objects_ += design_object_count() - objects;
        hir_request_design_writes_ += design_writes_noted() - writes;
    }
    // Spells `container`, a design object a shared-program key names, into
    // `sink` (REPLAN R8): false when it has no spelling.
    // What a program's lowering reads from the lowerer that lowers it
    // first, beyond its key (REPLAN R8, audit F1): the standards, the
    // calling process's kind, domain and name, the hierarchy and its
    // occurrence and scopes, spelled; their units go to `units`. None when
    // one has no spelling.
    [[nodiscard]] std::optional<std::string> body_cache_context(
        detail::LoweredBodyCacheState& state, std::vector<std::string>& units) const;
    [[nodiscard]] bool body_cache_spell_container(detail::LoweredBodyCacheState& state,
        std::uint32_t container, KeyContainerSink& sink, unsigned depth = 0U) const;
    // A container made once outside any package object request, with the
    // design objects and writes counted from `objects`/`writes`: recorded
    // as a request the replay makes again when replayable.
    void body_cache_note_made_container(const HirMadeContainer& made,
        ContainerObjectId container, std::size_t objects, std::size_t writes) const;
    // The name it has (make_hir_design_container), held by `owner`; none
    // without its declaration.
    [[nodiscard]] std::optional<std::string> body_cache_made_name(
        const HirMadeContainer& made, std::optional<OccurrenceId> owner) const;
    // The overlay of an overlay class a shared-program key names, for the
    // key's persisted spelling (REPLAN R8).
    void body_cache_note_overlay(std::uint32_t overlay_class,
        const semantic::SpecializedHirOverlay& overlay) const;
    // A design write a replay of the group being recorded makes again.
    void body_cache_note_replayable_write() const noexcept
    {
        if (hir_shared_nesting_ != nullptr
            && hir_shared_nesting_->recording != nullptr) {
            ++hir_shared_nesting_->recording->replayable_writes;
        }
    }
    template <typename Id>
    std::optional<Id> body_cache_note_request(const std::uint8_t object,
        const semantic::DeclarationId declaration,
        std::optional<Id> result) const
    {
        if (hir_shared_nesting_ != nullptr
            && hir_shared_nesting_->recording != nullptr) {
            auto& recording = *hir_shared_nesting_->recording;
            recording.requests.emplace_back(object, declaration.value());
            recording.results.push_back(result
                    ? std::optional { static_cast<std::uint32_t>(*result) }
                    : std::nullopt);
        }
        return result;
    }
    // The call of a shared frame: its interface copied into the program and
    // its result and out formals back.
    void emit_hir_shared_invocation(const HirCallableFrame& frame);
    // Records what the program `frame` runs reads, as a call of it does.
    void record_hir_shared_reads(const HirCallableFrame& frame);
    // Whether a call of `body` here is a recursive call (IEEE 1076-2008
    // 4.2.1): from the frame of `body` being lowered, or inside the lowering
    // of a program of `body` (a call through other programs).
    [[nodiscard]] bool hir_recursive_call(semantic::DeclarationId body) const;
    // Why a program lowered in `child` for `frame` cannot allocate in
    // `heaps` (access types, the invoking process's heaps) as heaps of its
    // own activation; nullopt when it can.
    // Whether access type `type`'s heap in frame `frame`'s program is the
    // activation's own (the type is declared in the subprogram or in its
    // protected type body) rather than the invoker's.
    [[nodiscard]] bool hir_activation_heap_local(
        const HirCallableFrame& frame, std::uint32_t type) const;
    [[nodiscard]] std::optional<std::string_view> hir_activation_heap_refusal(
        const HirCallableFrame& frame, const Lowerer& child,
        const std::unordered_set<std::uint32_t>& heaps) const;
    // The design-wide key under which the body of `frame` may be recorded
    // and replayed: a package-level VHDL function, or a SystemVerilog
    // function declared at the top of the module being lowered, within
    // unit_callable_body_scope_; its frame reads no process state
    // (signals, protected objects, generics bound from an instance,
    // enclosing callables) and holds no string or container.
    [[nodiscard]] std::optional<CallableKey> hir_callable_body_memo_key(
        const HirCallableFrame& frame) const;
    // The module instance whose processes, its generate blocks' included,
    // share the recorded bodies of its module-level functions; empty when
    // none is set. Changing the specialization clears it.
    std::string unit_callable_body_scope_;
    // Counts of the lowering state a recordable body leaves unchanged.
    [[nodiscard]] std::vector<std::size_t>
    hir_callable_body_side_state() const;
    struct HirCallableBodyStart {
        InstructionIndex target { };
        RegisterId register_begin { };
        std::size_t scalar_ranges { };
        std::size_t debug_locals { };
        std::size_t expression_profiles { };
        std::vector<std::size_t> side_state;
        std::size_t call_results { };
        std::size_t frame_locals { };
        std::size_t local_bindings { };
    };
    // The recording of the body just lowered for `callable` from `start`,
    // which took `debug_names`, when every operation is one a replay can
    // renumber.
    [[nodiscard]] std::optional<HirCallableBodyRecording>
    record_hir_callable_body(std::size_t callable,
        const HirCallableBodyStart& start, RegisterId invocation_begin,
        std::vector<HirCallableBodyRecording::DebugName> debug_names) const;
    // A process-unique debug local name for the local `declaration` called
    // `name` of the callable `callable`; logged while a body is recorded.
    // `renamed` tells whether the plain name was taken, so the name got a
    // suffix that only makes the displayed text unique.
    [[nodiscard]] std::string hir_callable_debug_local_name(
        std::size_t callable, semantic::DeclarationId declaration,
        std::string_view name, bool& renamed);
    // The debug name of a formal of `callable`'s body: the frame's name and
    // the formal's, with the invocation identity on a collision.
    [[nodiscard]] std::string hir_callable_formal_debug_name(
        std::size_t callable, semantic::DeclarationId formal,
        std::string_view name, bool& renamed);
    // The frame a debug local of `callable`'s body belongs to: the
    // callable's lowering and declaration, the declared simple name of the
    // local, what it is for the frame, and whether its displayed name got
    // the uniquifying suffix.
    [[nodiscard]] runtime::simir::DebugFrameLocal hir_callable_frame_local(
        std::size_t callable, std::string_view variable,
        runtime::simir::DebugFrameRole role, bool renamed) const;
    // Records a formal, local or loop parameter of `callable`'s body in the
    // process's frame-local table (`Process::frame_locals`), named
    // `<subprogram>.<name>` with the invocation identity on a collision, for
    // a VHPI program that reads a running call (IEEE 1076-2019 14.6): the
    // table is no debug local, so no optimizer gate sees it.
    void add_hir_frame_local(std::size_t callable,
        semantic::DeclarationId declaration, std::string_view name,
        std::string type_name, RegisterId storage,
        semantic::SourceSpanId source);
    // The name of the frame-local table entry `name` of `callable`'s body,
    // unique among the process's.
    [[nodiscard]] std::string hir_frame_local_name(
        std::size_t callable, std::string_view name);
    // The process-local number of a frame (1 and up, in the order the
    // process's lowering first names the frames; 0 is the process itself),
    // so that processes of the same shape hold the same call-frame map
    // whatever the invocation identities of their frames.
    [[nodiscard]] std::uint32_t hir_call_frame_number(
        std::size_t callable);
    // Records that the local `index` of the debug locals or of the
    // frame-local table belongs to `declaration` of `callable`'s frame
    // (Process::call_frames).
    void bind_hir_frame_local(std::size_t callable,
        semantic::DeclarationId declaration, bool frame_table,
        std::size_t index,
        runtime::simir::FrameLocalStorage storage
        = runtime::simir::FrameLocalStorage::packed,
        bool receiver = false);
    // The same for the parameter of a `for` loop of the process itself, which
    // no call elaborates (IEEE 1076-2019 10.10, 14.6 a): frame 0.
    void add_hir_process_loop_parameter(semantic::DeclarationId declaration,
        std::string_view name, std::string type_name, RegisterId storage,
        semantic::SourceSpanId source);
    // Records that the call at `site` (an expression of a function call, or
    // a procedure call statement), in the body being lowered (the process
    // itself when no callable is active), runs the frame `callable`
    // (IEEE 1076-2019 14.6 b).
    void record_hir_call_site(
        bool expression, std::uint32_t site, std::size_t callable);
    std::vector<HirCallableBodyRecording::DebugName>*
        hir_callable_debug_name_log_ { };
    // `recording` renumbered for `callable` with its body at `target` and
    // its registers from `register_begin`; nullopt when the frame's
    // registers differ in shape.
    [[nodiscard]] std::optional<HirCallableBodyRecording>
    renumber_hir_callable_body(const HirCallableBodyRecording& recording,
        std::size_t callable, InstructionIndex target,
        RegisterId register_begin) const;
    // Emits the renumbered body for `callable` and completes its frame as
    // lower_hir_callable_body does.
    void replay_hir_callable_body(std::size_t callable,
        HirCallableBodyRecording body);
    [[nodiscard]] bool allocate_hir_static_callable_declarations(
        std::size_t frame_index);
    // The name prefix shared by the static locals of one class method in
    // one class specialization: each specialization of a parameterized
    // class has its own (IEEE 1800-2017 8.25). Empty for a callable that
    // is not a class method.
    // An unpacked structure whose value has no packed image: a class
    // property of this type is a value container (IEEE 1800-2017 7.2).
    [[nodiscard]] bool hir_systemverilog_boxed_aggregate(
        const semantic::sv::TypeReference& type) const;
    // The name prefix and the identity of a class method's static locals.
    [[nodiscard]] std::pair<std::string, std::string> hir_class_static_scope(
        const HirCallableFrame& frame) const;
    // Creates, once per design, the signal, string or container object
    // holding the static local `declaration` of the class method running
    // in `frame_index`, so every call, loop iteration, process and
    // nonblocking assignment sees one object (IEEE 1800-2017 6.21, 13.3.2).
    // False when the local's type or initializer needs the register path.
    [[nodiscard]] bool ensure_hir_class_static_local(
        std::size_t frame_index, semantic::DeclarationId declaration);
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_resolution_call(
        semantic::DeclarationId function, RegisterId driving_values,
        std::size_t driver_count, std::size_t element_width);
    // A call of VHDL function `function` on one register argument, whose
    // formal takes `formal_range` when it is an unconstrained array.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_register_call(
        semantic::DeclarationId function, RegisterId argument,
        std::size_t contextual_width,
        std::optional<HirPackedRange> formal_range, CallableKey callable_key,
        const std::pair<ContainerRegisterId, HirVhdlShapedProfile>* shaped
            = nullptr);
    // The body of a resolver program whose driver count is a run-time value
    // (lower_hir_vhdl_resolver_process with `dynamic_count`): the driving
    // values become a shaped array indexed from 0 that the resolution
    // function takes as its unconstrained formal (IEEE 1076-2008 4.2.2.2).
    [[nodiscard]] bool lower_hir_vhdl_dynamic_resolver(
        const HirProcessDescription::VhdlResolver& resolver);
    // The parts of a composite signal a resolver program resolves on their
    // own (IEEE 1076-2008 14.7.3.2): each element of an array of a resolved
    // element subtype, or each resolved element (or element of an element) of
    // a record. Empty when the whole signal is resolved by one call; nullopt
    // when a part cannot be lowered.
    [[nodiscard]] std::optional<std::vector<VhdlResolverSegment>>
    hir_vhdl_resolver_pieces(
        const HirProcessDescription::VhdlResolver& resolver);
    // The body of a nettype resolver program
    // (lower_hir_systemverilog_resolver_process).
    [[nodiscard]] bool lower_hir_systemverilog_resolver(
        const HirProcessDescription::SystemVerilogResolver& resolver);
    // A call of SystemVerilog resolution function `function` with the
    // dynamic array `drivers` as its one argument (IEEE 1800-2023 6.6.7).
    [[nodiscard]] std::optional<HirFunctionCallValue>
    lower_hir_systemverilog_resolution_call(
        semantic::DeclarationId function,
        const HirStaticContainerValue& drivers);
    std::optional<std::pair<RegisterId, RegisterId>> hir_vhdl_resolver_registers_;
    // Set while a port conversion program is lowered: an inertial part of
    // the actual reads its signal through the implicit signal S'DELAYED(0),
    // which follows the signal a delta later (IEEE 1076-2008 6.5.7.1,
    // 14.7.3.3), while the other parts follow their signals in the same
    // cycle.
    bool hir_delay_inertial_actual_parts_ { };
    std::vector<HirCallableFrame> hir_callable_frames_;
    // While the value a VHDL function returns into the result its call's
    // context gave it is lowered (lower_hir_callable_return). Its result
    // expressions are the value and, through each predefined operation
    // whose result has the length of an operand (9.2.2 logical, 9.2.4
    // shift: the left operand; a 2019 conditional expression: each value,
    // 9.2.10), that operand, which the operation lowers into the result
    // itself. Each result expression's lower_hir_expression is a frame;
    // the ranges of the operations of its other operands lie inside it, in
    // order. A frame's own operations are those outside them, and its last
    // own length check (a call: its Call) converts into the result
    // (F-K-V178).
    struct HirResultFrame {
        semantic::ExpressionId expression;
        std::size_t begin { };
        std::size_t end { };
        std::vector<std::pair<std::size_t, std::size_t>> operands;
    };
    struct HirResultConversion {
        // Ascending by value.
        std::vector<semantic::ExpressionId> results;
        std::vector<HirResultFrame> open;
        std::vector<HirResultFrame> done;
        // The lower_hir_expression nesting of other expressions inside the
        // innermost open frame.
        std::size_t depth { };
    };
    std::optional<HirResultConversion> hir_result_conversion_;
    // The index and slice-bound expressions of a VHDL out or inout actual's
    // name, evaluated once when the call associates it (IEEE 1076-2008
    // 4.2.2.2, 14.6): copy-in and copy-out lower them from these registers.
    // Keyed by ExpressionId value; entries live for one call.
    std::unordered_map<std::uint64_t, RegisterId> hir_vhdl_actual_operands_;
    // The values the assignment being lowered gives an array or record
    // element: lower_hir_expression checks each against the element's
    // subtype, whichever path lowers it.
    struct HirVhdlElementValue {
        semantic::ExpressionId value;
        std::shared_ptr<const semantic::vhdl::SubtypeIndication> subtype;
        SourceLocation location;
        bool active { };
    };
    std::vector<HirVhdlElementValue> hir_vhdl_element_values_;
    // Evaluates the index and slice-bound expressions of `name` (a name, an
    // indexed name or a slice name) into hir_vhdl_actual_operands_ and
    // appends their keys to `frozen`.
    void freeze_hir_vhdl_actual_name_operands(semantic::ExpressionId name,
        std::vector<std::uint64_t>& frozen);
    // The part of an actual name (index, slice, prefix chain) whose
    // evaluation always fails: an index of a null array, a non-null slice
    // of static length longer than its prefix (8.4, 8.5).
    [[nodiscard]] std::optional<semantic::ExpressionId>
    hir_vhdl_actual_name_fails(semantic::ExpressionId name) const;
    // Whether `expression` indexes a prefix whose index range is null.
    [[nodiscard]] bool hir_vhdl_null_array_index(
        semantic::ExpressionId expression) const;
    /// The result expressions of a returned VHDL value (HirResultConversion),
    /// ascending by value.
    [[nodiscard]] std::vector<semantic::ExpressionId>
    hir_vhdl_result_expressions(semantic::ExpressionId returned) const;
    /// Marks the conversion of a result frame (Report or Assert
    /// result_conversion, VhdlShapedOperation::to_result or slice_result,
    /// Call::result_conversion for a call or name).
    void mark_hir_result_conversion(const HirResultFrame& frame);
    HirVhdlCapturedScalarRanges hir_vhdl_captured_scalar_ranges_;
    struct HirStaticStorage {
        std::optional<SignalId> signal;
        std::optional<StringObjectId> string;
        std::optional<ContainerObjectId> container;
    };
    // The index of the frame of the callable lexically enclosing `frame`.
    // Each frame's index by its invocation identity (frames are only ever
    // appended, push_hir_callable_frame, or all cleared together).
    std::unordered_map<std::uint32_t, std::size_t>
        hir_callable_frame_by_identity_;
    std::size_t push_hir_callable_frame(HirCallableFrame frame);
    [[nodiscard]] std::optional<std::size_t> hir_enclosing_callable_frame(
        const HirCallableFrame& frame) const;
    // A static local of a static callable keeps its value between calls;
    // only its first activation runs the initializer (IEEE 1800-2017 6.21).
    [[nodiscard]] bool hir_retained_static_local(
        const semantic::CompiledDeclarationView& declaration,
        bool first_initialization) const;
    [[nodiscard]] std::optional<HirStaticStorage> hir_static_storage(
        semantic::DeclarationId declaration,
        const HirCallableFrame* frame = nullptr) const;
    [[nodiscard]] std::optional<SignalId> hir_static_variable_signal(
        semantic::DeclarationId declaration,
        const HirCallableFrame* frame = nullptr) const;
    void transfer_hir_static_formals(const HirCallableFrame& frame, bool copy_in);
    // A callable of another module instance (`u.f()`) reads that
    // instance's parameter values.
    void bind_hir_instance_parameters(HirCallableFrame& frame) const;
    std::unordered_map<CallableKey, std::size_t, CallableKeyHash>
        hir_callable_indices_;
    // Distinct frames per callable body; bounds a specialization that never
    // repeats (a recursion whose actuals keep changing).
    std::unordered_map<std::uint32_t, std::size_t> hir_callable_body_frames_;
    std::unordered_map<CallableKey, std::size_t, CallableKeyHash>
        hir_interface_callable_indices_;
    std::deque<std::size_t> pending_hir_callables_;
    std::optional<std::size_t> active_hir_callable_;
    // The source span of the always_comb or always_latch being lowered
    // (HirProcessDescription::implicit_sensitivity_list), whose reads
    // through a virtual interface are errors (IEEE 1800-2023 25.9); once
    // reported, not again on a later attempt at the same process.
    std::optional<frontend::SourceSpan> implicit_sensitivity_process_;
    bool implicit_virtual_interface_reported_ { };
    // Reads through a virtual interface lowered so far: a callable body
    // that makes one is not recorded for replay, so each process that
    // calls it lowers the read (and is checked) itself.
    std::size_t virtual_interface_reads_ { };
    // The class specialization a method's static variable initializers run
    // in while no callable frame is active (IEEE 1800-2023 6.21, 8.25).
    std::optional<std::uint32_t> hir_static_initializer_specialization_;
    struct HirVhdlAccessHeap {
        ContainerRegisterId objects { };
        ContainerRegisterId issued_handles { };
        std::uint64_t maximum_live_objects { };
        semantic::vhdl::SubtypeIndication designated_subtype;
        // Objects of an unconstrained array type each keep their own
        // bounds (IEEE 1076-2008 5.4.1, 9.3.7).
        std::optional<HirVhdlShapedProfile> shaped;
        // The design storage of a heap whose values shared variables hold
        // (IEEE 1076-2008 6.4.2.4): every process designates the same
        // objects, so the process loads it when it resumes and stores it
        // before it suspends.
        std::optional<ContainerObjectId> shared_objects;
        std::optional<ContainerObjectId> shared_handles;
    };
    std::unordered_map<std::uint32_t, HirVhdlAccessHeap>
        hir_vhdl_access_heaps_;
    std::optional<RegisterId> hir_class_receiver_register_;
    mutable std::vector<HirLetFrame> hir_let_frames_;
    mutable std::unordered_set<std::uint32_t>
        hir_vhdl_generate_iterator_profile_frames_;
    mutable std::vector<std::vector<HirCasePatternBinding>>
        hir_case_pattern_binding_stack_;
    // Index of the actual package instances' copies by origin (W4), built on
    // first use.
    // The instance path the fixed/float native reports of the call being
    // lowered are prefixed with (hir_vhdl_template_instance_path), set for
    // the duration of that call.
    std::string hir_vhdl_native_report_prefix_;
    mutable std::unordered_set<std::uint32_t>
        hir_vhdl_function_shape_frames_;
    // Expressions whose width hir_expression_width is taking from a record
    // function result.
    // Whether a call or operator can have a record result, by its resolved
    // function's return type.
    [[nodiscard]] bool hir_vhdl_record_result_possible(
        const semantic::vhdl::Expression& source) const;
    mutable std::unordered_set<std::uint32_t>
        hir_vhdl_record_result_width_frames_;
    Process process_;
    bool sample_concurrent_assertion_reads_ { };
    struct DeferredAssertionActionHandoff {
        InstructionIndex fork { };
        InstructionIndex continuation_jump { };
        InstructionIndex branch { };
        // The maturity check of the queued report: the branch that skips
        // the action when a Kill flushed the report (20.11) meanwhile.
        std::optional<InstructionIndex> maturity_gate;
    };
    // The control site of the deferred assertion whose action is being
    // lowered, and the control word it read when it queued the report.
    struct DeferredAssertionControl {
        std::uint32_t type { };
        std::uint32_t directive { };
        HirAssertionControlName name;
        RegisterId queued { };
    };
    std::optional<DeferredAssertionControl> deferred_assertion_control_;
    // The qualifier and the head of the unique, unique0 or priority if whose
    // series of conditions (IEEE 1800-2023 12.4.2) the else-if lowered next
    // continues; reset as that else-if starts.
    std::optional<std::pair<semantic::sv::CaseQualifier, frontend::SourceSpan>>
        hir_qualified_if_link_;
    // The number of each assertion control site of this process, by its
    // types and names (the sites themselves are the process's
    // ProcessAssertionControls).
    std::map<ProcessAssertionControls::Site, std::uint32_t>
        assertion_control_site_numbers_;
    // The assertion controls of the attempt being lowered, published with
    // the process (lower_hir_process_body).
    ProcessAssertionControls hir_assertion_controls_;
    // The widths of the local variables (IEEE 1800-2023 16.10) of each
    // monitor site of this process, from its tick's witness operands: a
    // local read of the site has the local's width.
    std::map<std::uint32_t, std::vector<std::uint32_t>> sva_local_widths_;
    // The scalar kinds of those locals: a real local's words hold its
    // value's bits, which a local read gives back as a value of its kind.
    std::map<std::uint32_t, std::vector<frontend::SystemVerilogScalarKind>>
        sva_local_kinds_;
    // The string locals of each monitor site: their words hold the number
    // of their value in the site's string table, which `numbers` maps each
    // value to and `values` maps back (16.10). A value keeps its number
    // for the run, so equal values have equal words.
    struct SvaStringTable {
        ContainerRegisterId numbers { };
        ContainerRegisterId values { };
    };
    std::map<std::uint32_t, SvaStringTable> sva_string_tables_;
    std::set<std::pair<std::uint32_t, std::uint32_t>> sva_string_locals_;
    // The site's string table, made at its first use.
    const SvaStringTable& sva_string_table(std::uint32_t site);
    // A string local's read (the local call in a string context).
    [[nodiscard]] std::optional<StringRegisterId> lower_hir_sva_string_local(
        const semantic::sv::Expression& call);
    std::optional<runtime::SchedulerPhase>
        deferred_assertion_action_phase_;
    std::optional<DeferredAssertionActionHandoff>
        deferred_assertion_action_handoff_;
    std::vector<runtime::simir::Operation>
        deferred_assertion_action_effects_;
    std::optional<std::uint32_t> systemverilog_program_owner_;
    std::vector<GeneratedProcess> generated_processes_;
    // A class lowering's instance specialization and its context loads
    // (set_hir_class_lowering).
    const semantic::SpecializedHirUnit* hir_context_value_unit_ { };
    std::vector<HirContextGenericLoad> hir_context_generic_loads_;
    std::unordered_set<RegisterId> hir_context_generic_registers_;
    void record_implicit_signal_dependency(SignalId signal,
        std::uint32_t offset = 0U, std::uint32_t width = 0U);
    // A read of an operand: a slot's is the contextual body's slot read
    // (each invocation reads the signal its binding gives).
    void record_implicit_signal_dependency(runtime::simir::SignalRef operand,
        std::uint32_t offset = 0U, std::uint32_t width = 0U);
    // The design signal whose declaration describes an operand (its width,
    // type, ranges): the operand's own, or for a slot of the contextual body
    // being lowered the signal its first call bound (all calls sharing the
    // body bind signals of that shape: hir_signal_shape). Never an identity.
    [[nodiscard]] SignalId hir_signal_info_id(
        runtime::simir::SignalRef operand) const;
    // Whether an operand is a read-only design signal (its value may fold):
    // never a slot (the formal is not known constant).
    [[nodiscard]] bool hir_read_only_signal(
        runtime::simir::SignalRef operand) const;
    // The design signal a lowering that needs the operand's identity (an
    // implicit signal of it, its event identity, ...) uses: a slot refuses
    // the contextual body (hir_contextual_refusal_: it lowers in each
    // process) and gives its first-call signal so the lowering completes.
    [[nodiscard]] std::optional<SignalId> hir_identity_signal(
        const std::optional<runtime::simir::SignalRef>& operand,
        std::string_view use) const;
    mutable std::optional<std::string> hir_contextual_refusal_;
    // The contextual body being lowered (REPLAN R3): its slots' first-call
    // signals, and the reads of its slots (Sensitivity::signal unused).
    std::vector<SignalId> hir_signal_slot_representatives_;
    std::vector<std::pair<std::uint32_t, runtime::simir::Sensitivity>>
        hir_slot_reads_;
    // What the contextual programs it invokes drive through its slots.
    std::vector<SlotDriverRegion> hir_slot_driver_regions_;
    void record_container_object_dependency(ContainerObjectId object);
    [[nodiscard]] std::optional<runtime::simir::Sensitivity>
    hir_static_signal_sensitivity(semantic::ExpressionId expression,
        semantic::ScopeId process_scope);
    std::vector<runtime::simir::Sensitivity> implicit_signal_dependencies_;
    // The positions in implicit_signal_dependencies_ of what a called
    // subprogram's body reads, ascending (append_implicit_signal_dependency).
    // A VHDL concurrent statement does not wait on them: a call gives it its
    // actual designators only (IEEE 1076-2008 10.2).
    std::vector<std::size_t> hir_body_dependencies_;
    // A wait statement's condition is being lowered: each call in it records
    // what the body it runs reads, also a body lowered before (9.4.3).
    bool hir_wait_condition_ { };
    // The wait statements (their WaitOn) whose condition calls a body of this
    // process: what the bodies read is known once they are lowered
    // (resolve_hir_call_waits).
    std::vector<InstructionIndex> hir_call_waits_;
    void append_implicit_signal_dependency(
        const runtime::simir::Sensitivity& dependency, bool body);
    // The signals a VHDL expression names although its value is constant
    // (`f(s)`, f returning a literal): they stay in the sensitivity set
    // (IEEE 1076-2008 10.2).
    void record_folded_hir_dependencies(semantic::ExpressionId expression_id);
    // The signal a call associates with a signal formal of mode in or inout.
    void record_hir_signal_actual(const HirRuntimeBinding& actual);
    // Static storage of called tasks and functions. Their bodies' reads of
    // it are not operands of the calling expression, so they add no
    // implicit sensitivity (IEEE 1800-2017 9.4.2.2, 10.3).
    mutable std::unordered_set<SignalId> hir_static_storage_signals_;
    // hir_static_storage outside a callable frame, by declaration; the
    // builder registers static storage before lowering the instance.
    mutable std::unordered_map<std::uint32_t, std::optional<HirStaticStorage>>
        hir_scope_static_storage_;
    // hir_interface_instance_path's resolved port paths.
    mutable std::unordered_map<std::string, std::string>
        hir_interface_instance_paths_;
    RegisterId next_register_ { };
    StringRegisterId next_string_register_ { };
    ContainerRegisterId next_container_register_ { };
    std::vector<std::size_t> register_widths_;
    std::vector<frontend::ValueDomain> register_domains_;
    std::unordered_map<std::string, RegisterId> locals_;
    struct ProceduralContinuousAssignment {
        semantic::StatementId statement;
        semantic::ExpressionId target;
        semantic::ExpressionId value;
        semantic::SourceSpanId source;
        std::string statement_key;
        SignalId active { };
        std::string active_name;
        std::string target_key;
        bool valid { };
        // The owner value that selects this assignment's driver.
        std::uint32_t owner { };
        // A procedural force, whose value is also continuously evaluated
        // (IEEE 1800-2017 10.6.2) under its own owner signal.
        bool force { };
    };
    // The shared owner signal of a procedural continuous assignment target:
    // zero, or the owner value of the assignment that currently drives it
    // (IEEE 1800-2017 10.6.1). Every process finds it by the target's name.
    [[nodiscard]] std::optional<SignalId> hir_procedural_assign_owner(
        semantic::ExpressionId target, bool force = false);
    std::vector<ProceduralContinuousAssignment>
        procedural_continuous_assignments_;
    struct PendingMonitorDriver {
        semantic::ExpressionId expression;
        SignalId signal { };
        semantic::ScopeId scope;
    };
    std::vector<PendingMonitorDriver> pending_monitor_drivers_;
    mutable std::optional<std::unordered_set<std::uint32_t>>
        waited_local_declarations_;
    std::unordered_map<std::string, std::size_t>
        procedural_continuous_assignment_by_statement_;
    std::unordered_map<std::string, std::vector<std::size_t>>
        procedural_continuous_assignments_by_target_;
    std::unordered_map<std::string, StringRegisterId> string_locals_;
    std::unordered_set<std::string> debug_local_names_;
    // The process locals that have a debug local: a declaration in the
    // named scopes enclosing it.
    std::set<std::pair<std::uint32_t, std::vector<std::string>>>
        debug_local_occurrences_;
    std::unordered_set<std::string> frame_local_names_;
    // Set while the path of `ea[i].triggered` is built for the element
    // `ea[i]`: the suffix names the event's `triggered` property, not a
    // member of the element.
    bool hir_value_path_event_element_ { };
    std::unordered_map<std::uint32_t, std::uint32_t> hir_call_frame_numbers_;
    // The simple name of each entry of the frame-local table, in its order.
    std::vector<std::string> frame_local_simple_names_;
    std::vector<std::string> local_scope_;
    // The names of the unnamed block scopes that were pushed on local_scope_
    // (`$block_<id>`, the VHDL `$loop_...`/`$when_...` debug levels):
    // recorded when pushed; hir_named_scope_path leaves them out.
    std::unordered_set<std::string> unnamed_local_scopes_;
    // The scopes enclosing a process local below its process, outermost
    // first, as the debugger names them: a named scope by its name, an
    // unnamed one that declares something by a debugger-only `$unnamed_<n>`.
    [[nodiscard]] std::vector<std::string> hir_debug_scope_path(
        semantic::DeclarationId declaration) const;
    /// The SystemVerilog tasks and functions whose bodies are lowering,
    /// innermost last: the name and the local_scope_ depth the body's own
    /// blocks start at, so a block in a task is named task.block in its
    /// instance (IEEE 1800-2023 9.6.2, hir_named_scope_path).
    struct HirCallableScope {
        std::string name;
        std::size_t local_base { };
    };
    std::vector<HirCallableScope> hir_callable_scopes_;
    InternedString debug_scope_cache_;
    struct LoopControlContext {
        std::optional<InstructionIndex> continue_target;
        std::vector<InstructionIndex> continue_jumps;
        std::vector<InstructionIndex> break_jumps;
        std::string label;
        // The VHDL loop statement of this context, matched against
        // Statement::loop_target by exit/next (10.11, 10.12; gate BD2 E1).
        std::optional<semantic::StatementId> statement;
    };
    std::vector<LoopControlContext> loop_controls_;
    // Lowers a loop body in a new loop-control context; the caller patches
    // its continue and break jumps.
    [[nodiscard]] std::optional<LoopControlContext> lower_hir_loop_body(
        std::string_view label,
        std::span<const semantic::StatementId> statements,
        std::optional<semantic::StatementId> statement);
    // A kept foreach statement (IEEE 1800-2023 12.7.3): each position
    // iterated as the foreach plan decides, the body once; a break ends the
    // statement, a continue goes to the innermost position's next index.
    [[nodiscard]] bool lower_hir_foreach(
        const semantic::sv::Statement& loop,
        const semantic::sv::Expression& condition,
        std::span<const semantic::DeclarationId> declarations,
        std::span<const semantic::StatementId> body,
        std::string_view label,
        std::optional<semantic::StatementId> statement,
        const frontend::SourceSpan& span,
        const std::function<std::optional<RegisterId>(semantic::ExpressionId)>&
            lower_truth,
        const std::function<void(bool)>& pass_point);
    // Points pending jump instructions at `target`.
    void patch_hir_jumps(
        std::span<const InstructionIndex> jumps, InstructionIndex target);
    struct BlockControlContext {
        std::string label;
        std::vector<InstructionIndex> disable_jumps;
        std::optional<InstructionIndex> fork_site;
        InstructionIndex begin { };
    };
    std::vector<BlockControlContext> block_controls_;
    struct NamedBlockControl {
        std::string label;
        std::vector<std::string> scope;
        InstructionIndex begin { };
        std::optional<InstructionIndex> end;
        std::vector<InstructionIndex> disable_operations;
    };
    std::vector<NamedBlockControl> named_block_controls_;
    const std::unordered_set<std::string>* disable_target_labels_ { };
    // Whether the design declares (`declared`) or disables (else) a block
    // or task named `label` (systemverilog_disable_labels), noted for the
    // lowered-body cache entry being recorded.
    [[nodiscard]] bool hir_disable_label(bool declared, std::string_view label) const;
    // The register holding a queue's last index while one of its element
    // indices is lowered; `$` reads it (IEEE 1800-2017 7.10.1).
    std::optional<runtime::simir::RegisterId> hir_queue_last_index_;
    [[nodiscard]] bool hir_index_mentions_last(
        semantic::ExpressionId expression) const;
    // Set hir_queue_last_index_ for an element index of a queue that uses
    // `$`; the caller restores the previous value.
    void bind_hir_queue_last_index(
        const HirContainerElementBinding& element);
    struct HirQueueLastIndexRestore {
        std::optional<runtime::simir::RegisterId>& slot;
        std::optional<runtime::simir::RegisterId> saved;
        ~HirQueueLastIndexRestore() { slot = saved; }
    };
    const std::unordered_set<std::string>* disable_declared_labels_ { };
    // The hierarchical name of the current lexical scope: the instance path
    // followed by the enclosing named blocks.
    [[nodiscard]] std::vector<std::string> hir_named_scope_path() const;
    // A task is named in its instance; a block within its enclosing scopes.
    void emit_disable_scope_marker(
        runtime::simir::DebugPointKind kind, std::string_view label,
        const frontend::SourceSpan& span, bool task = false);
    struct NamedForkControl {
        std::string label;
        std::vector<std::string> scope;
        InstructionIndex site { };
    };
    std::vector<NamedForkControl> named_fork_controls_;
    std::uint32_t next_callable_invocation_identity_ { 1 };
    frontend::ProcessKind process_kind_ {
        frontend::ProcessKind::VhdlProcess
    };
    frontend::Language language_ { frontend::Language::Vhdl2008 };
    frontend::VhdlStandard vhdl_standard_ {
        frontend::VhdlStandard::Vhdl2008
    };
    // The design has a VHDL-2019 unit, so STD.STANDARD.INTEGER is 64 bits
    // for every unit in it (IEEE 1076-2019 5.2.3.1). Set with
    // vhdl_standard_ from the specialized unit's design.
    bool vhdl_wide_integer_ { };
    // The standard whose predefined INTEGER this design uses; vhdl_standard_
    // keeps deciding every other standard-dependent rule of the unit.
    [[nodiscard]] frontend::VhdlStandard vhdl_integer_standard() const noexcept
    {
        return vhdl_wide_integer_ ? frontend::VhdlStandard::Vhdl2019
                                  : vhdl_standard_;
    }
    frontend::StandardRevision systemverilog_standard_ {
        frontend::StandardRevision::SystemVerilog2017
    };
    std::string hierarchy_;
    std::optional<OccurrenceId> occurrence_;
    // Labels of the named blocks enclosing the statement being lowered.
    std::vector<std::string> hir_named_blocks_;
    // `library.cell` of the unit being lowered, for %l (IEEE 1800-2017
    // 21.2.1.1).
    [[nodiscard]] std::string hir_library_cell() const;
    // `%m` (IEEE 1800-2017 21.2.1.6): the instance and its enclosing named
    // blocks.
    [[nodiscard]] std::string hir_scope_hierarchy() const;
    // The instance whose code is being lowered: the callee's instance while
    // a task or function of another instance (`a.t()`) is lowered inline.
    [[nodiscard]] std::string hir_instance_path() const;
    // The covergroup instance a coverage operation of this occurrence
    // names: a covergroup variable of a module, interface or program is one
    // instance per occurrence (IEEE 1800-2023 19.4), `<instance path>.var@
    // spec` (HierarchyBuilder records the same); any other identity (a
    // covergroup type, a class member's, a package's) is unchanged.
    [[nodiscard]] std::string hir_covergroup_instance_identity(
        const std::string& identity,
        std::optional<semantic::DeclarationId> variable) const;
    mutable bool hierarchical_reference_used_ { };
    mutable bool hierarchical_signal_reference_used_ { };
    // The state a template store decides by (hierarchical references used
    // or missed, instance paths written): a verify oracle's text route
    // (hierarchical_verifying_) leaves it as it found it, so verify mode
    // takes the same template decisions as a default run and the replay
    // oracle sees every replay a default run makes (REPLAN R5 S7).
    // What a verify-mode text walk may change and a default run never
    // does, restored after it: the reference flags, the instance-path
    // count, and the last name found (a member read after an oracle walk
    // must not see the walk's path: be_sv_packed_struct_member_element).
    struct HierarchicalOracleState {
        bool used { };
        bool signal_used { };
        bool missed { };
        std::uint64_t instance_path_uses { };
        bool last_found { };
        SignalId last_signal { };
        std::string last_path;
    };
    [[nodiscard]] HierarchicalOracleState save_hierarchical_oracle_state()
        const
    {
        return { hierarchical_reference_used_,
            hierarchical_signal_reference_used_,
            hierarchical_reference_missed_, hir_instance_path_uses_,
            hierarchical_last_found_, hierarchical_last_signal_,
            hierarchical_last_path_ };
    }
    void restore_hierarchical_oracle_state(
        const HierarchicalOracleState& state) const
    {
        hierarchical_reference_used_ = state.used;
        hierarchical_signal_reference_used_ = state.signal_used;
        hierarchical_reference_missed_ = state.missed;
        hir_instance_path_uses_ = state.instance_path_uses;
        hierarchical_last_found_ = state.last_found;
        hierarchical_last_signal_ = state.last_signal;
        hierarchical_last_path_ = state.last_path;
    }
    // Records the use of a signal a hierarchical name `name` found: a name
    // whose analysis record starts at an interface port of the unit or is
    // a data object's member select names, in every instance, the object
    // a template role binds (hierarchical_signal_reference_used); any other
    // start (upward, $root, an instance, a generate block, ...) names one
    // instance's object (hierarchical_reference_used).
    void mark_hierarchical_signal(
        std::optional<semantic::ExpressionId> name) const;
    // The signal and full path of the last name that resolved
    // hierarchically (hir_hierarchical_signal), for the read it leads to.
    mutable bool hierarchical_last_found_ { };
    mutable SignalId hierarchical_last_signal_ { };
    mutable std::string hierarchical_last_path_;
    // Set while verify mode re-runs a text walk to compare it with the
    // occurrence walk (gate BE H3): its own lookups are not traced.
    mutable bool hierarchical_verifying_ { };
    // The reads of the process being lowered that went through a
    // hierarchical name; the finished process takes them into the design's
    // table (ElaboratedDesign::hierarchical_reads), where SDF net delays find
    // the reads of a delayed load port.
    std::vector<HierarchicalSignalRead> hierarchical_marks_;
    mutable std::uint64_t hir_instance_path_uses_ { };
    // External names this lowerer resolved through the occurrences (never
    // rolled back): the lowered-body cache keeps no program that resolved
    // one (REPLAN R8, audit C2); a path that only spells the hierarchy
    // (%m, 'PATH_NAME) is the context's.
    mutable std::uint64_t hir_external_name_uses_ { };
    mutable bool hierarchical_reference_missed_ { };
    // A virtual call whose overrides include classes of design element
    // instances not yet elaborated was lowered: the process is retried once
    // every instance exists.
    mutable bool hir_class_dispatch_deferred_ { };
    bool hierarchical_reference_retry_ { };
    bool hir_shared_subprograms_allowed_ { true };
    // This Lowerer lowers a shared subprogram program
    // (lower_hir_shared_subprogram); `poisoned` once its body calls one
    // whose content was refused: the program is refused without lowering
    // the rest of what it calls.
    bool hir_shared_child_ { };
    bool hir_shared_child_poisoned_ { };
    // The programs an outermost program lowering and the program lowerings
    // inside it have in progress (lower_hir_shared_keyed): `stack` in
    // nesting order (`depth` each one's place in it), `recursive` those a
    // call inside their own lowering reached (a recursive call, IEEE
    // 1076-2008 4.2.1, 4.3; IEEE 1800-2023 13.4.2), `doomed` (by depth) those
    // lowered while a program below them was reached so (their lowering is
    // discarded with that program's first), and `log` every key entered in
    // the nesting, in order, and `published` the programs it recorded (less
    // those it discarded). The keys are the design's (node-stable).
    struct HirSharedNesting {
        std::vector<const CallableKey*> stack;
        std::vector<std::uint8_t> doomed;
        std::unordered_map<const CallableKey*, std::size_t> depth;
        std::unordered_set<const CallableKey*> recursive;
        std::vector<const CallableKey*> log;
        std::size_t published { };
        // The declarations of the programs in progress (counted).
        std::unordered_map<std::uint32_t, std::uint32_t> declarations;
        // The outermost lowering's record for the lowered-body cache.
        BodyCacheRecording* recording { };
    };
    HirSharedNesting* hir_shared_nesting_ { };
    // Callable bodies lowered by every lowerer (hir-frames: the bodies a
    // discarded first lowering of a recursive program held).
    static inline std::uint64_t hir_bodies_lowered_ { };
    // Design objects package object requests made (cached_design_objects).
    static inline std::uint64_t hir_cached_design_objects_ { };
    // The design writes those requests made (note_design_write).
    static inline std::uint64_t hir_cached_design_writes_ { };
    static inline std::uint32_t hir_cached_design_object_depth_ { };
    // Of those, the objects and writes package object requests made
    // (cached_design_objects), and the requests in progress.
    static inline std::uint64_t hir_request_design_objects_ { };
    static inline std::uint64_t hir_request_design_writes_ { };
    static inline std::uint32_t hir_request_depth_ { };
    // (hir-frames: the container objects outermost scopes counted, as
    // [first, end) ranges.)
    static inline std::vector<std::pair<std::size_t, std::size_t>>
        hir_cached_container_ranges_ { };
    // An access reclamation was lowered (emit_hir_vhdl_access_reclamation).
    bool hir_vhdl_access_reclaimed_ { };
    // The driver regions of the subprogram programs this lowering's process
    // (or program) invokes: its own, as if it ran their writes in line
    // (emit_hir_shared_invocation; gate BF P1).
    std::vector<runtime::simir::Process::DriverRegion> hir_invoked_driver_regions_;
    // The programs whose regions are in it (once each).
    std::unordered_set<runtime::simir::SubprogramId> hir_invoked_programs_;
    // The support storage of package file objects and package constants
    // (vhdl_support_storage_ under the all-ones owner) this lowering names:
    // design-wide state, the same for every process (IEEE 1076-2008
    // 6.4.2.5, 14.4.2.1), which a shared subprogram program may write.
    std::unordered_set<runtime::simir::ContainerObjectId>
        hir_vhdl_package_support_objects_;
    // `g[1].h[2].x` as a hierarchical name when every index is constant.
    // A task or function of a module instance named by a hierarchical
    // receiver (`u.t`): its declaration and the instance path.
    [[nodiscard]] std::optional<
        std::pair<semantic::DeclarationId, InterfaceReceiver>>
    hir_instance_callable(std::string_view receiver, std::string_view member,
        bool function,
        // The instance occurrence the receiver names, when known (gate BE
        // H3): taken instead of the upward search by path.
        std::optional<OccurrenceId> receiver_occurrence = std::nullopt) const;
    // The search of hir_instance_callable, which marks a callable found
    // outside this instance a hierarchical reference.
    [[nodiscard]] std::optional<
        std::pair<semantic::DeclarationId, InterfaceReceiver>>
    hir_instance_callable_search(std::string_view receiver,
        std::string_view member, bool function,
        std::optional<OccurrenceId> receiver_occurrence) const;
    // Whether `occurrence` is this lowering's occurrence or a generate
    // block of it (no instance between): what it elaborates is the
    // instance's own specialization.
    [[nodiscard]] bool hir_occurrence_within_instance(
        std::optional<OccurrenceId> occurrence) const;
    // The occurrence the receiver of a task call written with a selected
    // name (`u.t;`) names, by its analysis record (gate BE H3).
    [[nodiscard]] std::optional<OccurrenceId> hir_task_receiver_occurrence(
        const semantic::sv::Statement& call) const;
    // Where the receiver of task call `call` (spelled `identity`) ends: the
    // length before its last component's `.`, by the callee's analysis
    // record (gate BE H6); npos for a simple or scoped name.
    // The analysis record of task call `call`'s selected-name callee, with
    // at least two components; none for a simple or scoped name.
    [[nodiscard]] const semantic::sv::HierarchicalName* hir_task_callee_record(
        const semantic::sv::Statement& call) const;
    [[nodiscard]] std::size_t hir_task_callee_separator(
        const semantic::sv::Statement& call, std::string_view identity) const;
    // The task or function a simple name `name` names by the upward search
    // (IEEE 1800-2023 23.8): that of the nearest enclosing instance whose
    // module declares it, with that instance as its receiver. None in a
    // class method, which is outside the instance hierarchy.
    [[nodiscard]] std::optional<
        std::pair<semantic::DeclarationId, InterfaceReceiver>>
    hir_upward_callable(std::string_view name, bool function) const;
    // An interface subroutine prototype called through `receiver` whose
    // body a module connected through an exporting modport defines (IEEE
    // 1800-2017 25.7.3): that instance's task or function, or an invalid
    // declaration while the exporting instance is not yet elaborated.
    // For an `extern forkjoin task` (25.7.3) `forkjoin` is set when given:
    // it receives every exporting module instance's body, and the result is
    // the prototype itself (no exporter is a run-time error of the call).
    [[nodiscard]] std::optional<
        std::pair<semantic::DeclarationId, InterfaceReceiver>>
    hir_exported_interface_callable(std::string_view receiver,
        semantic::DeclarationId declaration, bool function,
        HirForkjoinBodies* forkjoin = nullptr,
        std::optional<OccurrenceId> receiver_occurrence = std::nullopt) const;
    // `bif.consumer` names interface instance `bif` through its modport
    // `consumer` (IEEE 1800-2017 25.5): the instance's name.
    [[nodiscard]] std::optional<std::string_view>
    hir_interface_instance_through_modport(std::string_view receiver,
        std::string_view modport,
        std::optional<OccurrenceId> instance_occurrence = std::nullopt) const;
    // `m1.a.t` names subroutine prototype `t` of the interface that module
    // instance `m1`'s interface port `a` connects to (IEEE 1800-2023
    // 25.7.4): the prototype, found through the elaborated port.
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_interface_port_prototype(std::string_view receiver,
        std::string_view member, bool function,
        std::optional<OccurrenceId> receiver_occurrence = std::nullopt) const;
    [[nodiscard]] std::optional<semantic::DeclarationId>
    hir_interface_port_prototype_by_text(std::string_view receiver,
        std::string_view member, bool function) const;
    // The occurrence the first `components - drop` components of the
    // analysis record of name `expression` (a callee or receiver) reach
    // (gate BE H3); none without a record or when nothing is elaborated.
    [[nodiscard]] std::optional<OccurrenceId> hir_name_record_occurrence(
        semantic::ExpressionId expression, std::size_t drop) const;
    // The interface instance occurrence `occurrence` is, else none.
    [[nodiscard]] std::optional<OccurrenceId> hir_interface_occurrence(
        std::optional<OccurrenceId> occurrence) const;
    // `dotted_scopes`: a name written with `::` (`pkg::s.m`) by its
    // identifiers joined with `.` (`pkg.s.m`), the form elaborated object
    // names take (gate BE R5: its components, never its split text).
    [[nodiscard]] std::optional<std::string> hir_systemverilog_constant_path(
        semantic::ExpressionId expression, bool dotted_scopes = false) const;
    // `reference`: the expression whose own name `name` is, when the
    // caller has it; its analysis record resolves it through occurrences.
    // The object a hierarchical name selects members or elements of, through
    // the analysis record (gate BE H3); none when the walk does not reach it.
    [[nodiscard]] std::optional<SignalId> hir_hierarchical_object_signal(
        semantic::ExpressionId expression) const;
    [[nodiscard]] std::optional<SignalId> hir_hierarchical_signal(
        std::string_view name,
        std::optional<semantic::ExpressionId> reference = std::nullopt,
        std::source_location where = std::source_location::current()) const;
    // Resolves a hierarchical name (IEEE 1800-2023 23.8): offers `lookup`
    // each full path the name may denote, innermost scope first, until it
    // accepts one; whether one was accepted.
    bool hir_resolve_hierarchical_path(std::string_view name,
        const std::function<bool(const std::string&)>& lookup,
        std::string_view callee_base = { }) const;
    [[nodiscard]] bool hir_genvar_hides_signal(
        std::string_view name, semantic::ScopeId scope) const;

    // E2 F4: the Synopsys STD_LOGIC_MISC functions strength_map(_z), Drive,
    // Sense, STD_ULOGICtoBIT, the *toBIT_VECTOR conversions and the gate
    // functions fun_BUF3S, fun_BUF3SL, fun_MUX2x1, fun_MAJ23, fun_WiredX
    // (lowerer_hir_vhdl_synopsys_misc.cpp), recognised by native identity.
    [[nodiscard]] bool is_hir_vhdl_synopsys_misc_function(
        semantic::ExpressionId expression) const;
    // The actuals of such a call by formal position (named associations
    // resolved); an absent defaulted actual is nullopt.
    [[nodiscard]] std::optional<std::vector<std::optional<semantic::ExpressionId>>>
    hir_vhdl_synopsys_misc_actuals(semantic::ExpressionId expression) const;
    // The result's width and domain (a vector result has its argument's
    // length).
    [[nodiscard]] std::optional<HirVhdlIntrinsicProfile>
    hir_vhdl_synopsys_misc_profile(semantic::ExpressionId expression) const;
    // The constrained subtype (V'length-1 downto 0) of a vector result.
    [[nodiscard]] std::optional<semantic::vhdl::SubtypeIndication>
    hir_vhdl_synopsys_misc_result_subtype(
        semantic::ExpressionId expression) const;
    [[nodiscard]] HirVhdlIntrinsicAttempt
    lower_hir_vhdl_synopsys_misc_function(
        semantic::ExpressionId expression, std::size_t expected_width);

    // E2 F3: the operators of STD_LOGIC_ARITH, STD_LOGIC_SIGNED and
    // STD_LOGIC_UNSIGNED, as their bodies define them (std_logic_arith
    // :2093-2260 CONV_UNSIGNED / CONV_SIGNED to the overload's length, then
    // plus, minus, mult, is_less, bitwise_eql).
    struct HirVhdlSynopsysShape {
        enum class Operation : std::uint8_t {
            add, subtract, multiply, less, less_equal, greater,
            greater_equal, equal, not_equal
        };
        enum class Operand : std::uint8_t {
            unknown, unsigned_vector, signed_vector, integer, logic_scalar
        };
        Operation operation { Operation::add };
        Operand left { Operand::unknown };
        Operand right { Operand::unknown };
        // The elements of each vector (STD_ULOGIC) operand; 0 for others.
        std::size_t left_width { };
        std::size_t right_width { };
        // The length both operands convert to: the result length of
        // "+", "-" and "*", the compared length of a relation.
        std::size_t width { };
        // A relation compares SIGNED values unless both are UNSIGNED.
        bool signed_compare { };
        bool relation { };
    };
    // The length both operands of the operator convert to (the `length`
    // constant of each overload): the longer operand, one more for an
    // UNSIGNED against a SIGNED, the sum of those for "*"; an INTEGER or
    // STD_ULOGIC partner takes the vector's length, one more for an UNSIGNED
    // against an INTEGER in a relation; 0 when a vector's length is unknown.
    [[nodiscard]] static std::size_t hir_vhdl_synopsys_length(
        const HirVhdlSynopsysShape& shape, std::size_t left_width,
        std::size_t right_width) noexcept;
    // The shape of a binary operator the Synopsys packages declare, by the
    // native identity of its callee; none for any other expression or when
    // an operand's class or length is not known statically.
    [[nodiscard]] std::optional<HirVhdlSynopsysShape>
    hir_vhdl_synopsys_binary_shape(
        semantic::ExpressionId expression, semantic::ScopeId scope) const;
    // The operator's value; the outer optional is empty when the operator
    // is not one of the Synopsys operators (nothing was lowered).
    [[nodiscard]] std::optional<std::optional<RegisterId>>
    lower_hir_vhdl_synopsys_binary(
        semantic::ExpressionId expression, std::size_t expected_width);
    // SHL and SHR of the Synopsys packages (std_logic_arith :1879-1999) of
    // the lowered ARG and COUNT.
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_synopsys_shift(
        semantic::ExpressionId expression, RegisterId argument,
        RegisterId count, bool right, bool signed_argument);
    // E2 F6: the concurrent logic-primitive procedures of VITAL_Primitives
    // (VitalAND .. VitalXNOR, VitalBUF, VitalINV, VitalResolve), reached from
    // lower_hir_vhdl_vital_delay_call (lowerer_hir_vhdl_vital_delay.cpp).
    [[nodiscard]] bool lower_hir_vhdl_vital_primitive_call(
        semantic::StatementId statement);
    // E2 F6b: the native VITAL entry each call or name expression denotes,
    // found once per (specialized unit, expression, binding-frame state)
    // instead of building a resolver for every expression whose analysis
    // stored no declaration (hir_vhdl_vital_native). The entries are the
    // static native table's. Cleared when the specialized unit changes:
    // set_specialized_hir_unit and a clearing HirUnitSwap call
    // clear_hir_vital_native_cache (through clear_hir_unit_caches); an
    // exchanging HirUnitSwap carries it in HirUnitCaches with its unit. The
    // cache also drops itself when the unit pointer differs.
    void clear_hir_vital_native_cache() const noexcept;
    mutable std::unordered_map<std::uint64_t,
        const semantic::VhdlNativeIntrinsic*> hir_vital_native_cache_;
    mutable const semantic::SpecializedHirUnit* hir_vital_native_cache_unit_ { };
    // E2 F1b: the fixed_generic_pkg operations of the second part of fix
    // round F (lowerer_hir_vhdl_fixed.cpp), recognised by native identity:
    // the shift and rotate operators, the logical operators and reductions,
    // the matching operators, find_leftmost/find_rightmost, Is_Negative,
    // STD_MATCH, Is_X, TO_01/TO_X01/TO_X01Z/TO_UX01 and the FROM_STRING
    // family of ufixed/sfixed.
    friend struct HirVhdlFixedKit;
    enum class HirVhdlFixedMisc : std::uint8_t {
        none, shift, logical, logical_not, reduction, match, find, negative,
        std_match, is_x, map, from_string, to_vector
    };
    [[nodiscard]] HirVhdlFixedMisc hir_vhdl_fixed_misc_kind(
        semantic::ExpressionId expression) const;
    // The fixed result range of a vector-valued operation of the family.
    [[nodiscard]] std::optional<HirVhdlFixedRange> hir_vhdl_fixed_misc_range(
        semantic::ExpressionId expression, std::size_t depth) const;
    // The profile of a scalar-valued operation of the family.
    [[nodiscard]] std::optional<HirVhdlIntrinsicProfile>
    hir_vhdl_fixed_misc_profile(semantic::ExpressionId expression) const;
    [[nodiscard]] HirVhdlIntrinsicAttempt lower_hir_vhdl_fixed_misc(
        semantic::ExpressionId expression, std::size_t expected_width);
    // The range of an operand of a fixed operator; `comparison` selects the
    // conversion of an INTEGER or REAL operand of the relational and
    // matching operators (to_ufixed (r, l'high, l'low), body :4100-5002).
    [[nodiscard]] std::optional<HirVhdlFixedRange>
    hir_vhdl_fixed_operand_range_for(semantic::ExpressionId operand,
        semantic::ExpressionId other, bool comparison,
        std::size_t depth = 0U) const;
    // The range of an operand of a matching operator of the family: as
    // hir_vhdl_fixed_operand_range_for, or the null range (left < right)
    // of a UFIXED or SFIXED object with a static null index constraint,
    // which hir_vhdl_fixed_range never gives (its users need a nonempty
    // vector).
    [[nodiscard]] std::optional<HirVhdlFixedRange>
    hir_vhdl_fixed_match_operand_range(semantic::ExpressionId operand,
        semantic::ExpressionId other) const;
    // The null range (left < right) of a UFIXED or SFIXED object with a
    // static null index constraint (`ufixed(-1 downto 0)`, 5.3.2.2), for
    // the operations whose body defines a null argument's result.
    [[nodiscard]] std::optional<HirVhdlFixedRange>
    hir_vhdl_fixed_null_range(semantic::ExpressionId operand) const;
    // The operand of `operator_expression` at `range`: a fixed value, or an
    // INTEGER or REAL converted with the instance's guard bits, round style
    // and saturation (body :2473-2694).
    [[nodiscard]] std::optional<RegisterId> lower_hir_vhdl_fixed_operand_in(
        semantic::ExpressionId operator_expression,
        semantic::ExpressionId operand, const HirVhdlFixedRange& range);
    // TO_HSTRING (group 4) and TO_OSTRING (group 3) of a fixed value; null
    // for another operand.
    [[nodiscard]] std::optional<StringRegisterId>
    lower_hir_vhdl_fixed_to_radix_string(
        semantic::ExpressionId operand, std::size_t group);
    // A report of `severity` when `condition` (a known Boolean) is false.
    // `instance_message`: the body reports it as `<generic package>'
    // instance_name & message` (prefixed with the instance path); false for
    // the reports of the packages the body calls (NUMERIC_STD).
    void emit_hir_vhdl_fixed_report(RegisterId condition,
        std::string_view message, runtime::simir::AssertionSeverity severity,
        const frontend::SourceSpan& span, bool instance_message = true);
    // NUMERIC_STD "?<", "?<=", "?>", "?>=" of two vectors of `width`
    // elements (IEEE 1076-2019 16.8.5; body C.55-C.66): a '-' in either is
    // an error report and 'X', a metavalue gives 'X', else the signed or
    // unsigned order. `less`: "?<" or "?<="; `strict`: "?<" or "?>".
    [[nodiscard]] RegisterId lower_hir_vhdl_numeric_match_order(
        RegisterId lhs, RegisterId rhs, std::size_t width, bool is_signed,
        bool less, bool strict, const frontend::SourceSpan& span);
};

// F-K-V111e (IEEE 1076-2019 8.3, 9.3.3.2, 15.4): the record element a
// selected name's suffix or a record aggregate's element-name choice denotes
// is the position typing stored by the element's lexical identity
// (vhdl::Name::element_positions, AggregateAssociation::record_element), and
// two record types' elements match by RecordElement::symbol; no reader
// compares element spellings. In verify mode (FSIM_VERIFY_LOOKUP_INDEXES=1)
// each answer is checked against the old spelling binding where that found
// exactly one element; `site` names the reader.

/// Verify mode: `result`, the position of an element among `items`
/// (`name_of(item)` its spelled name), must be the one the old spelling
/// binding of `spelled` found when it found exactly one, and none when it
/// found none for a basic identifier (an extended one, 15.4.3, the old
/// binding never found). Else aborts naming `site`.
template <typename Items, typename NameOf>
void verify_hir_vhdl_element_position(const Items& items,
    const NameOf& name_of, const std::string_view spelled,
    const std::optional<std::size_t> result, const char* site)
{
    if (!semantic::lookup_verify_enabled()) {
        return;
    }
    std::size_t matches { };
    std::optional<std::size_t> old;
    std::size_t index { };
    for (const auto& item : items) {
        if (same_hir_identifier(name_of(item), spelled, true)) {
            ++matches;
            old = index;
        }
        ++index;
    }
    if ((matches == 1U && result != old)
        || (matches == 0U && result
            && !support::is_extended_vhdl_identifier(spelled))) {
        semantic::lookup_mismatch(site);
    }
}

/// The stored position (Name::element_positions) of the element the first
/// suffix of `suffixes` selects, `suffixes` being the trailing suffixes of
/// the selected name `source` writes (the current one first, `all`
/// included); none when typing stored none.
[[nodiscard]] std::optional<std::uint32_t> hir_vhdl_stored_suffix_position(
    const semantic::vhdl::Expression& source, std::string_view suffixes);

/// One suffix after the object of a selected name analysis typed (IEEE
/// 1076-2008 8.3): the reserved word `all`, or the position of the element
/// it selects (vhdl::Name::all_suffixes, element_positions).
struct HirVhdlStoredSuffix {
    bool all { };
    std::uint32_t position { };
};

/// The suffixes after the object of the selected name `source`, in order,
/// as analysis stored them (VHDL HIR schema 38; gate BE H6): empty when the
/// name selects no element and dereferences nothing.
[[nodiscard]] std::vector<HirVhdlStoredSuffix> hir_vhdl_stored_suffixes(
    const semantic::vhdl::Expression& source);

/// Verify mode: the selected-name shape analysis stored on `source`
/// (part_count, object_parts, the stored suffixes) against the name's text;
/// a difference aborts naming `site`.
void verify_hir_vhdl_stored_suffixes(
    const semantic::vhdl::Expression& source, const char* site);

/// The position among `elements` of the element the first suffix of
/// `suffixes` selects, `suffixes` being the trailing suffixes of the
/// selected name `source` writes (the current one first, `all` included).
/// None when typing stored no position for it.
[[nodiscard]] std::optional<std::size_t> hir_vhdl_suffix_element(
    const semantic::vhdl::Expression& source, std::string_view suffixes,
    const std::vector<semantic::vhdl::RecordElement>& elements,
    const char* site);

/// The position among `elements` of the element the element-name choice
/// `choice` of a record aggregate names; none when typing stored none.
[[nodiscard]] std::optional<std::size_t> hir_vhdl_choice_element(
    const semantic::vhdl::Expression& choice,
    const std::vector<semantic::vhdl::RecordElement>& elements,
    const char* site);

/// The position among `elements` of the element a record aggregate's
/// association names: its one element-name choice, or the element a
/// synthesized formal-subelement association stores; none otherwise.
[[nodiscard]] std::optional<std::size_t> hir_vhdl_association_element(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::AggregateAssociation& association,
    const std::vector<semantic::vhdl::RecordElement>& elements,
    const char* site);

/// `stored` (a position typing stored) when it is one of `elements`; in
/// verify mode checked against the old binding of the spelling `spelled`.
[[nodiscard]] std::optional<std::size_t> hir_vhdl_stored_element(
    std::optional<std::uint32_t> stored,
    const std::vector<semantic::vhdl::RecordElement>& elements,
    std::string_view spelled, const char* site);

/// The positions of `elements` by lexical identity (RecordElement::symbol).
[[nodiscard]] std::unordered_map<std::uint32_t, std::size_t>
hir_vhdl_element_symbols(
    const std::vector<semantic::vhdl::RecordElement>& elements);

/// The position among the elements `symbols` indexes (`elements`) of the
/// element with the lexical identity of `element` (9.3.6: a record type
/// conversion matches elements by their identifiers); none when absent.
[[nodiscard]] std::optional<std::size_t> hir_vhdl_matching_element(
    const std::unordered_map<std::uint32_t, std::size_t>& symbols,
    const std::vector<semantic::vhdl::RecordElement>& elements,
    const semantic::vhdl::RecordElement& element, const char* site);

// "; rejected <construct>" when the lowerer recorded why its last process
// failed without a diagnostic of its own.
[[nodiscard]] inline std::string hir_lowering_rejection_detail(
    const Lowerer& lowerer)
{
    const auto& rejection = lowerer.hir_lowering_rejection();
    return rejection ? "; rejected " + *rejection : std::string { };
}

} // namespace fsim::elaboration
