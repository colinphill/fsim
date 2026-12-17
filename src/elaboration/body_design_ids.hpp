// SPDX-License-Identifier: Apache-2.0
#pragma once

// The design ids a lowered body holds (REPLAN R8a): every field of an
// operation, a Process or a SubprogramRecord that names an object of one
// design (a signal, container object, string object, subprogram program or
// HIR declaration/type), so a body lowered for one design can be relocated
// into another (the persisted lowered-body cache).
//
// Ids are plain uint32 typedefs (simir_ids.hpp), so they are found two ways:
// typed operands (SignalRef, ContainerRef, alone or in optional, vector,
// RareVector, RareOptionalId, variant and nested records) by a generic walk
// of every field (boost::pfr, or the record's archive_fields list, as the
// design artifact codec reaches them), and plain-integer ids by an explicit
// list per operation (plain_design_ids below). A body slot (SignalRef /
// ContainerRef slot) is the activation's, never a design id.
//
// An operation whose ids are not listed here as relocatable (coverage
// counters, assertion-control sites, PSL groups, SystemVerilog constraint
// templates) refuses: visit_operation_design_ids returns false and the body
// is not cached. Such bodies are refused as shared programs today
// (lowerer_hir_shared_subprogram.cpp), so this costs no hit.

#include "fsim/elaboration/elaborator.hpp"
#include "fsim/runtime/simir.hpp"

#include <boost/pfr.hpp>

#include <cstdint>
#include <optional>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace fsim::elaboration::body_ids {

enum class DesignIdKind : std::uint8_t {
    signal,
    container,
    string_object,
    subprogram,
    // A HIR DeclarationId's index plus one (0: none; DebugPoint).
    hir_declaration_plus_one,
    // A SystemVerilog nominal type index (semantic::sv::nominal_type_index).
    hir_nominal_type,
    // A HIR DeclarationId's index (FrameLocalBinding::declaration).
    hir_declaration,
    // A HIR ExpressionId's or StatementId's index (CallSiteFrame::site).
    hir_expression,
    hir_statement,
};

namespace detail {

    template <typename T>
    struct IsStdVector : std::false_type { };
    template <typename T, typename A>
    struct IsStdVector<std::vector<T, A>> : std::true_type { };
    template <typename T>
    struct IsRareVector : std::false_type { };
    template <typename T, bool R>
    struct IsRareVector<support::RareVector<T, R>> : std::true_type { };
    template <typename T>
    struct IsStdOptional : std::false_type { };
    template <typename T>
    struct IsStdOptional<std::optional<T>> : std::true_type { };
    template <typename T>
    struct IsVariant : std::false_type { };
    template <typename... T>
    struct IsVariant<std::variant<T...>> : std::true_type { };
    template <typename T>
    struct IsPair : std::false_type { };
    template <typename A, typename B>
    struct IsPair<std::pair<A, B>> : std::true_type { };

    // Walks one field; `ok` turns false when visit refuses an id.
    template <typename Visit>
    struct Walker {
        Visit& visit;
        bool ok { true };

        void id(const DesignIdKind kind, std::uint32_t& value)
        {
            if (ok && !visit(kind, value)) {
                ok = false;
            }
        }

        template <typename Value>
        void operator()(Value& value)
        {
            using V = std::remove_cv_t<Value>;
            if (!ok) {
                return;
            }
            if constexpr (std::is_same_v<V, runtime::simir::SignalRef>) {
                if (!value.is_slot()) {
                    std::uint32_t signal = value.id();
                    id(DesignIdKind::signal, signal);
                    value = runtime::simir::SignalRef::direct(signal);
                }
            } else if constexpr (std::is_same_v<V, runtime::simir::ContainerRef>) {
                if (!value.is_slot()) {
                    std::uint32_t object = value.id();
                    id(DesignIdKind::container, object);
                    value = runtime::simir::ContainerRef::direct(object);
                }
            } else if constexpr (std::is_same_v<V, runtime::simir::ContainerType>) {
                if (value.element_nominal_type_id) {
                    id(DesignIdKind::hir_nominal_type, *value.element_nominal_type_id);
                }
                for (auto& element : value.element_types) {
                    (*this)(element);
                }
            } else if constexpr (std::is_same_v<V, runtime::simir::Sensitivity>) {
                id(DesignIdKind::signal, value.signal);
            } else if constexpr (std::is_same_v<V,
                                     runtime::simir::Process::DriverRegion>) {
                id(DesignIdKind::signal, value.signal);
            } else if constexpr (std::is_same_v<V, runtime::simir::DebugFrameLocal>) {
                if (value.callable_declaration != 0U) {
                    id(DesignIdKind::hir_declaration_plus_one,
                        value.callable_declaration);
                }
            } else if constexpr (std::is_same_v<V, runtime::simir::CallSiteFrame>) {
                id(value.expression ? DesignIdKind::hir_expression
                                    : DesignIdKind::hir_statement,
                    value.site);
            } else if constexpr (std::is_same_v<V,
                                     runtime::simir::FrameLocalBinding>) {
                id(DesignIdKind::hir_declaration, value.declaration);
            } else if constexpr (std::is_same_v<V,
                                     runtime::simir::DebugStaticLocal>) {
                if (value.signal) {
                    id(DesignIdKind::signal, *value.signal);
                }
                if (value.string) {
                    id(DesignIdKind::string_object, *value.string);
                }
                if (value.container) {
                    id(DesignIdKind::container, *value.container);
                }
            } else if constexpr (std::is_same_v<V,
                                     ElaboratedDesign::CachedProtectedSlotSource>) {
                id(DesignIdKind::container, value.representative);
                // A heap slot's access type: a HIR type index of this design
                // (audit r19 F1: relocated as the other type ids are).
                if (value.heap_type) {
                    id(DesignIdKind::hir_nominal_type, *value.heap_type);
                }
            } else if constexpr (std::is_same_v<V, runtime::simir::MonitorValue>) {
                // Its signal is an operand only for a signal value.
                if (value.kind == runtime::simir::MonitorValueKind::signal) {
                    (*this)(value.signal);
                }
            } else if constexpr (requires { typename V::rare_optional_value_type; }) {
                if constexpr (std::is_same_v<typename V::rare_optional_value_type,
                                  runtime::simir::SignalRef>) {
                    if (value && !(*value).is_slot()) {
                        auto signal = *value;
                        (*this)(signal);
                        value = signal;
                    }
                } else if constexpr (!std::is_integral_v<
                                         typename V::rare_optional_value_type>) {
                    if (value) {
                        (*this)(*value);
                    }
                }
            } else if constexpr (IsStdVector<V>::value || IsRareVector<V>::value) {
                if constexpr (!std::is_arithmetic_v<typename V::value_type>
                    && !std::is_enum_v<typename V::value_type>) {
                    for (auto& element : value) {
                        (*this)(element);
                    }
                }
            } else if constexpr (IsStdOptional<V>::value) {
                if (value) {
                    (*this)(*value);
                }
            } else if constexpr (IsVariant<V>::value) {
                std::visit([&](auto& alternative) { (*this)(alternative); }, value);
            } else if constexpr (IsPair<V>::value) {
                (*this)(value.first);
                (*this)(value.second);
            } else if constexpr (std::is_same_v<V, runtime::simir::VitalWireCallBox>) {
                if (value.has_value()) {
                    // The box gives const access only; the call it owns is
                    // not const (the box is this body's).
                    (*this)(const_cast<runtime::simir::VitalWireCall&>(*value));
                }
            } else if constexpr (std::is_same_v<V, runtime::simir::WaitOn>) {
                // Not an aggregate (constructors); its other fields are
                // registers and timing (codec archive_fields).
                (*this)(value.signals);
            } else if constexpr (std::is_same_v<V, runtime::simir::WaitFor>
                || std::is_same_v<V, runtime::simir::FileOpen>
                || std::is_same_v<V, runtime::simir::FileClose>
                || std::is_same_v<V, runtime::simir::FileEndOfFile>
                || std::is_same_v<V, runtime::simir::FileScan>
                || std::is_same_v<V, runtime::simir::DebugPoint>) {
                // Not aggregates: no typed id (registers, handles, text);
                // FileScan's targets and DebugPoint's callee declaration are
                // plain ids (plain_design_ids).
            } else if constexpr (std::is_arithmetic_v<V> || std::is_enum_v<V>
                || std::is_same_v<V, std::string>
                || std::is_same_v<V, runtime::simir::InternedString>
                || std::is_same_v<V, runtime::PackedLogic4>) {
                // Data, or a plain-integer id listed in plain_design_ids.
            } else if constexpr (requires { archive_fields(value); }) {
                std::apply([&](auto&... fields) { ((*this)(fields), ...); },
                    archive_fields(value));
            } else if constexpr (std::is_aggregate_v<V>) {
                boost::pfr::for_each_field(value, [&](auto& field) { (*this)(field); });
            } else {
                static_assert(sizeof(V) == 0U,
                    "body_design_ids: a field type the walk cannot reach");
            }
        }
    };

} // namespace detail

// Operations whose ids this walk cannot relocate (REPLAN R8a): the body is
// not cached.
template <typename Op>
inline constexpr bool refused_operation_v
    = std::is_same_v<Op, runtime::simir::CodeCoverageHit>
    || std::is_same_v<Op, runtime::simir::CodeCoverageToggle>
    || std::is_same_v<Op, runtime::simir::SvaOperation>
    || std::is_same_v<Op, runtime::simir::HostRequest>
    || std::is_same_v<Op, runtime::simir::VhdlPslSample>
    || std::is_same_v<Op, runtime::simir::ScopeRandomize>;

// The plain-integer ids of an operation (the typed ones are found by the
// generic walk).
template <typename Op, typename Walker>
void plain_design_ids(Op& op, Walker& walk)
{
    namespace s = runtime::simir;
    if constexpr (std::is_same_v<Op, s::WriteContainerObjectElement>
        || std::is_same_v<Op, s::WriteContainerObjectString>) {
        walk.id(DesignIdKind::container, op.object);
    } else if constexpr (std::is_same_v<Op, s::WaitPla>
        || std::is_same_v<Op, s::PlaEvaluate>) {
        walk.id(DesignIdKind::container, op.memory);
    } else if constexpr (std::is_same_v<Op, s::ReadStringObject>
        || std::is_same_v<Op, s::WriteStringObject>) {
        walk.id(DesignIdKind::string_object, op.object);
    } else if constexpr (std::is_same_v<Op, s::InvokeSubprogram>) {
        walk.id(DesignIdKind::subprogram, op.callee);
    } else if constexpr (std::is_same_v<Op, s::DebugPoint>) {
        if (op.callee_declaration != 0U) {
            walk.id(DesignIdKind::hir_declaration_plus_one, op.callee_declaration);
        }
    } else if constexpr (std::is_same_v<Op, s::FileReadLine>
        || std::is_same_v<Op, s::FileErrorStatus>) {
        if (op.target_kind == s::FileTextTargetKind::packed_signal) {
            walk.id(DesignIdKind::signal, op.target);
        }
    } else if constexpr (std::is_same_v<Op, s::FileBinaryRead>) {
        if (op.target_kind == s::FileBinaryTargetKind::packed_signal) {
            walk.id(DesignIdKind::signal, op.target);
        } else if (op.target_kind == s::FileBinaryTargetKind::container_object) {
            walk.id(DesignIdKind::container, op.target);
        }
    } else if constexpr (std::is_same_v<Op, s::FileScan>) {
        for (auto& conversion : op.conversions) {
            if (conversion.target.kind == s::InputScanTargetKind::packed_signal) {
                walk.id(DesignIdKind::signal, conversion.target.id);
            } else if (conversion.target.kind
                == s::InputScanTargetKind::string_object) {
                walk.id(DesignIdKind::string_object, conversion.target.id);
            }
        }
    } else if constexpr (std::is_same_v<Op, s::ClassMethodCall>) {
        if (!op.inline_constraints.empty()) {
            walk.ok = false;
        }
    }
}

/// Calls visit(kind, id&) for each design id an operation holds; visit may
/// rewrite the id, and returns false to refuse it. False when the
/// operation's ids cannot be relocated or visit refused one.
template <typename Visit>
[[nodiscard]] bool visit_operation_design_ids(
    runtime::simir::Operation& operation, Visit&& visit)
{
    detail::Walker<std::remove_reference_t<Visit>> walk { visit };
    runtime::simir::visit_operation(
        [&](auto& op) {
            using Op = std::remove_cvref_t<decltype(op)>;
            if constexpr (refused_operation_v<Op>) {
                walk.ok = false;
            } else {
                walk(op);
                plain_design_ids(op, walk);
            }
        },
        operation);
    return walk.ok;
}

/// Calls visit(kind, id&) for each design id a lowered program holds: its
/// operations, its debug and frame tables, its drivers and reads. False when
/// one cannot be relocated: a program that is a switch, a primitive's
/// driver, a package initializer or an SV program's process is no shared
/// subprogram program and refuses.
template <typename Visit>
[[nodiscard]] bool visit_process_design_ids(
    runtime::simir::Process& process, Visit&& visit)
{
    namespace s = runtime::simir;
    // Every member is named: one added to Process and not classified here
    // fails the build.
    [[maybe_unused]] auto& [id, name, language_standard, compatibility_profile,
        register_count, string_register_count, container_register_count,
        debug_locals, call_results, frame_locals, call_frames,
        debug_string_locals, debug_container_locals, debug_static_locals,
        container_register_types, windows, static_sensitivity,
        static_trigger_regions, operations, driver_regions, drive_strength,
        switch_source, switch_target, switch_control, switch_source_offset,
        switch_target_offset, switch_width, switch_active_high,
        switch_bidirectional, switch_resistive, register_value_kinds,
        initialize, observed, reactive, program_owner, postponed, final,
        expression_profiles, scheduling_domain, startup_phase, origin,
        gate_driver_slot, gate_driver_output, gate_driver_instance,
        startup_order, startup_package_owner_id,
        startup_writable_package_owner_ids,
        startup_writable_string_object_ids,
        startup_writable_container_object_ids]
        = process;
    if (switch_source || switch_target || switch_control || program_owner
        || gate_driver_slot != support::GateDriverSlot::none
        || startup_package_owner_id != 0U
        || !startup_writable_package_owner_ids.empty()
        || !startup_writable_string_object_ids.empty()
        || !startup_writable_container_object_ids.empty()) {
        return false;
    }
    detail::Walker<std::remove_reference_t<Visit>> walk { visit };
    walk(debug_locals);
    walk(call_results);
    walk(frame_locals);
    walk(call_frames.sites);
    walk(call_frames.locals);
    walk(debug_string_locals);
    walk(debug_container_locals);
    for (auto& type : container_register_types) {
        walk(type);
    }
    walk(static_sensitivity);
    walk(driver_regions);
    walk(debug_static_locals);
    if (!walk.ok) {
        return false;
    }
    for (auto& operation : operations) {
        if (!visit_operation_design_ids(operation, visit)) {
            return false;
        }
    }
    return true;
}

/// The same for a program's elaboration record.
template <typename Visit>
[[nodiscard]] bool visit_record_design_ids(
    ElaboratedDesign::CachedSubprogramRecord& record, Visit&& visit)
{
    [[maybe_unused]] auto& [interface, reads, instance_independent, signal_slots, slot_reads,
        slot_drivers, container_slots, caller_heaps] = record;
    detail::Walker<std::remove_reference_t<Visit>> walk { visit };
    walk(reads);
    for (auto& read : slot_reads) {
        walk(read.second);
    }
    walk(slot_drivers);
    walk(container_slots);
    // The access types whose heap each invocation passes (HIR type indexes,
    // emit_hir_shared_invocation): relocated like any type id (audit r19 F1).
    for (auto& type : caller_heaps) {
        walk.id(DesignIdKind::hir_nominal_type, type);
    }
    return walk.ok;
}

} // namespace fsim::elaboration::body_ids
