// SPDX-License-Identifier: Apache-2.0
//
// Compiled narrow tier of the engine v4 static kernel. A member whose SimIR
// registers have statically inferable widths of at most 64 bits, and whose
// signal and memory accesses are narrow, is translated one-to-one into a
// compact register-machine program over aval/bval word pairs. Operation
// semantics are the exact word functions in simir_kernel_word_ops.hpp, fuzzed
// against the reference value functions. Everything else stays on the
// generic evaluator.
//
// This unit translates members to KIR (compile_members, compile); the
// analyses, native units and execution live in the sibling
// simir_static_kernel_*.cpp units.
#include "simir_static_kernel_compiled_internal.hpp"

#include "fsim/runtime/simir_interpreter.hpp"
#include "fsim/runtime/sva_storage.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/support/parallel_for.hpp"
#include "fsim/support/trace.hpp"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cxxabi.h>
#include <iostream>
#include <iterator>
#include <limits>
#include <bit>
#include <cstdio>
#include <map>
#include <set>
#include <stdexcept>
#include <typeinfo>
#include <array>
#include <cstring>
#include <optional>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>

namespace fsim::runtime::simir {

void static_kernel_detail::KInstCode::decode() const
{
    // The bytes decoded once when they were read: a failure is a defect.
    static_kernel_compiled_detail::BodyReader reader { encoded_ };
    if (!reader.grouped(code_) || code_.size() != count_) {
        throw std::logic_error { "a kernel body's encoded instructions do not decode" };
    }
    std::string { }.swap(encoded_);
    count_ = 0U;
    held_ = true;
}


using namespace static_kernel_detail;
using namespace static_kernel_compiled_detail;
namespace kw = kernel_word;

namespace {

/// The state mask a count reduce selects (count_bits_value): `1` for
/// $countones, the call's mask for $countbits.
[[nodiscard]] std::uint8_t count_states(const CountOnes&) noexcept
{
    return 2U;
}

[[nodiscard]] std::uint8_t count_states(const CountBits& op) noexcept
{
    return static_cast<std::uint8_t>(op.state_mask & 0x0FU);
}

} // namespace

namespace {

// v19 (12-13): container ids kept by failed members (Q-C4-4).
// v21 (12-16): contextual bound fields and frame saves' wide ranges (a
// restored contextual program read its 'EVENT from the wrong history).
constexpr std::string_view bodies_magic { "fsim-static-kernel-bodies-v22" };

// The not-compiled reason of an operation kind the compiled tier has no form
// for: "operation:" and the kind's name. The text lives for the process.
template <typename Op>
const char* unsupported_operation_reason()
{
    static const std::string reason = [] {
        int status = 0;
        char* name = abi::__cxa_demangle(typeid(Op).name(), nullptr, nullptr,
            &status);
        std::string key = name != nullptr ? name : "?";
        std::free(name);
        return "operation:" + key.substr(key.rfind(':') + 1U);
    }();
    return reason.c_str();
}

// The dyn_layout_fixed bits of a dense fixed-size array's instructions
// (nothing for another container).
[[nodiscard]] std::uint64_t fixed_layout(const ContainerType& type) noexcept
{
    if (!type.fixed || type.sparse) {
        return 0U;
    }
    return static_kernel_detail::dyn_layout_fixed
        | (type.index_left >= type.index_right ? static_kernel_detail::dyn_layout_descending : 0U)
        | (std::uint64_t { static_cast<std::uint32_t>(type.index_left) } << 32U);
}

// The index layout of a whole-array operation of a sparse fixed array:
// dyn_layout_descending and the left bound in the high half, as
// fixed_layout gives a dense array's but without dyn_layout_fixed (a sparse
// array's element operations keep their range in imm_b). It gives an
// element's declared index (container_declared_index), which a with
// clause's `item.index` reads (IEEE 1800-2023 7.12.4).
[[nodiscard]] std::uint64_t sparse_index_layout(const ContainerType& type) noexcept
{
    if (!type.sparse) {
        return 0U;
    }
    return (type.index_left >= type.index_right ? static_kernel_detail::dyn_layout_descending
                                                : 0U)
        | (std::uint64_t { static_cast<std::uint32_t>(type.index_left) } << 32U);
}

// The not-compiled reason of a container operation the compiled tier has
// no native form for.
template <typename Op>
const char* dynamic_containers_operation_reason()
{
    static const std::string reason = [] {
        int status = 0;
        char* name = abi::__cxa_demangle(typeid(Op).name(), nullptr, nullptr,
            &status);
        std::string key = name != nullptr ? name : "?";
        std::free(name);
        return "dynamic_containers:operation:" + key.substr(key.rfind(':') + 1U);
    }();
    return reason.c_str();
}

// The not-compiled reason of an operation naming a reference-format
// container register (reference_format_container) that the generic bridge
// does not run.
template <typename Op>
const char* dynamic_containers_reference_operation_reason()
{
    static const std::string reason = [] {
        int status = 0;
        char* name = abi::__cxa_demangle(typeid(Op).name(), nullptr, nullptr,
            &status);
        std::string key = name != nullptr ? name : "?";
        std::free(name);
        return "dynamic_containers:reference_operation:" + key.substr(key.rfind(':') + 1U);
    }();
    return reason.c_str();
}

// The container operations the generic bridge runs on reference-format
// registers (KOp::generic): their reference operations on
// Member::dynamic_containers, with the numeric registers operation_registers_of
// and operation_written_registers_of list. A delayed or transaction write of
// an object stays the host's.
[[nodiscard]] bool reference_container_operation(const Operation& operation)
{
    return visit_operation([](const auto& op) {
        using T = std::decay_t<decltype(op)>;
        if constexpr (std::is_same_v<T, WriteContainerObject>) {
            return !op.nonblocking && !op.transaction_signal;
        } else {
            return std::is_same_v<T, VhdlShaped>
                // Its container copies share the values (invoke_subprogram).
                || std::is_same_v<T, InvokeSubprogram>
                || std::is_same_v<T, CopyContainerRegister>
                || std::is_same_v<T, ReadContainerObject>
                || std::is_same_v<T, ContainerRead>
                || std::is_same_v<T, ContainerWrite>
                || std::is_same_v<T, ContainerStringRead>
                || std::is_same_v<T, ContainerStringWrite>
                || std::is_same_v<T, ContainerExists>
                || std::is_same_v<T, DeleteContainer>
                || std::is_same_v<T, TraverseContainer>
                || std::is_same_v<T, ContainerSize>
                || std::is_same_v<T, PushContainer>
                || std::is_same_v<T, PopContainer>
                || std::is_same_v<T, ResizeContainer>
                || std::is_same_v<T, AppendContainer>
                || std::is_same_v<T, ContainerElementRead>
                || std::is_same_v<T, ContainerElementWrite>
                || std::is_same_v<T, ContainerAggregateRead>
                || std::is_same_v<T, ContainerAggregateWrite>
                || std::is_same_v<T, FormatContainerPattern>;
        }
    }, operation);
}

} // namespace

std::string static_kernel_compiler_identity()
{
    return std::string { bodies_magic } + ";" __DATE__ " " __TIME__ ";"
        + static_kernel_specializer_identity();
}

const char* Interpreter::Impl::StaticKernel::dynamic_containers_reason(
    const Member& member) const
{
    // An invocation's container copies move values between registers of
    // either format (invocation copies, store_container_result): a value
    // register or one the kernel holds in a dynamic header, never a static
    // array; a copy of a register of another type shares a reference-format
    // value (plan_reference_containers marks it).
    for (const auto& operation : member.operations()) {
        const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
        if (invoke == nullptr) {
            continue;
        }
        for (const auto& copy : invoke->copies) {
            if (copy.kind == SubprogramRegisterKind::container
                && (!member.dynamic_container(copy.caller)
                    || (shared_subprogram_container(invoke->callee, copy.callee)
                        && !member.reference_container(copy.caller)))) {
                return "invoked_subprogram:container_copy";
            }
        }
    }
    if (member.dynamic_containers.empty()
        && std::ranges::none_of(member.reference_containers,
            [](const std::uint8_t mark) { return mark != 0U; })) {
        return nullptr;
    }
    // A VHDL member's containers (the STD.TEXTIO.LINE heap: texts, left
    // bounds and directions keyed by handle, IEEE 1076-2008 5.4, 16.4) take
    // the same type and operation checks as any other member's. A register
    // of a type the kernel holds no native container for (a VHDL array with
    // run-time index ranges, 5.3.2.2, an array of records or of arrays)
    // stays a reference-format register (reference_format_container): only
    // the container operations below may name it, none naming a native
    // register too, and they run through the reference's operation
    // (KOp::generic) on Member::dynamic_containers.
    bool any_reference = false;
    for (std::size_t id = 0U; id < member.dynamic_containers.size(); ++id) {
        const auto& value = member.dynamic_containers[id];
        if (!value) {
            continue;
        }
        const auto* const reason
            = static_kernel_detail::native_shaped_type(value->type)
            ? nullptr
            : static_kernel_detail::native_dynamic_type_reason(value->type);
        // A verify replay re-runs the reference operations from the values
        // before the compiled run; a reference-format register both runs
        // change has no such copy.
        if (reason != nullptr && verify_) {
            return reason;
        }
        if (member.reference_container(static_cast<ContainerRegisterId>(id))) {
            if (verify_) {
                return "dynamic_containers:host_object";
            }
            any_reference = true;
        }
    }
    for (std::size_t id = 0U; id < member.reference_containers.size(); ++id) {
        if (member.reference_containers[id] == 2U) {
            if (verify_) {
                return "container_rebinding";
            }
            any_reference = true;
        }
    }
    // The generic bridge runs the behavioral member's operation step.
    if (any_reference && member.kind != StaticKernelMemberKind::behavioral) {
        return "dynamic_containers:reference_member_kind";
    }
    const auto is_reference = [&](const ContainerRegisterId id) {
        return member.generic_container(id);
    };
    const auto dynamic = [&](const ContainerRegisterId id) {
        return member.dynamic_container(id) && !is_reference(id);
    };
    for (const auto& operation : member.operations()) {
        // An invocation's container copies convert between the formats
        // (checked above, store_container_result).
        if (operation_holds<InvokeSubprogram>(operation)) {
            continue;
        }
        bool names = false;
        bool names_reference = false;
        // An automatic callable's frame push and pop only save and restore
        // its registers for a recursive call, which compile_member rejects
        // in SystemVerilog; an acyclic call chain keeps each callable's own
        // containers (native_isolated), so the frames name nothing the
        // kernel must move.
        static_kernel_for_each_container_register(operation, [&](const ContainerRegisterId id) {
            names = names || dynamic(id);
            names_reference = names_reference || is_reference(id);
        });
        if (names_reference) {
            if (!names && reference_container_operation(operation)) {
                continue;
            }
            return visit_operation([](const auto& op) {
                return dynamic_containers_reference_operation_reason<
                    std::decay_t<decltype(op)>>();
            }, operation);
        }
        if (!names) {
            continue;
        }
        // A binding of a kernel dynamic object (storage dynamic) and a
        // blocking write of one: a copy or nothing (dynamic_object_aliases).
        // Or an object the host bridges to a kernel slot, whose binding
        // into a kernel container unpacks the slot (DynOp::aggregate_unpack).
        const auto kernel_object = [&](const ContainerObjectId object) {
            if (object >= container_of_object_.size()
                || container_of_object_[object] == no_container) {
                return false;
            }
            const auto container = container_of_object_[object];
            return containers_[container].storage == StaticKernelContainerStorage::dynamic
                || bridged_object(container);
        };
        if (const auto* bind = operation_get_if<ReadContainerObject>(&operation)) {
            if (!kernel_object(member_object(member, bind->object))) {
                return "dynamic_containers:host_object";
            }
            continue;
        }
        if (const auto* write = operation_get_if<WriteContainerObject>(&operation)) {
            if (!kernel_object(member_object(member, write->object))) {
                return "dynamic_containers:host_object";
            }
            if (write->nonblocking) {
                return "dynamic_containers:nonblocking_object_write";
            }
            if (write->transaction_signal) {
                return "dynamic_containers:transaction_object_write";
            }
            continue;
        }
        const bool native = visit_operation([](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            return std::is_same_v<T, ContainerRead> || std::is_same_v<T, ContainerWrite>
                || std::is_same_v<T, ContainerAggregateRead>
                || std::is_same_v<T, ContainerAggregateWrite>
                || std::is_same_v<T, ContainerElementRead>
                || std::is_same_v<T, ContainerElementWrite>
                || std::is_same_v<T, ContainerStringRead>
                || std::is_same_v<T, ContainerStringWrite>
                || std::is_same_v<T, AppendContainer>
                || std::is_same_v<T, ContainerSize> || std::is_same_v<T, ResizeContainer>
                || std::is_same_v<T, DeleteContainer> || std::is_same_v<T, PushContainer>
                || std::is_same_v<T, PopContainer>
                || std::is_same_v<T, CopyContainerRegister>
                || std::is_same_v<T, ContainerExists>
                || std::is_same_v<T, TraverseContainer>
                || std::is_same_v<T, CompareContainers>
                || std::is_same_v<T, ConditionalContainerSelect>
                || std::is_same_v<T, ContainerReduction>
                || std::is_same_v<T, OrderContainer>
                || std::is_same_v<T, LocateContainer>
                || std::is_same_v<T, ContainerBitstream>
                // `%p` (IEEE 1800-2023 21.2.1.6): the display's host call,
                // which reads the kernel's container (execute_generic_kind).
                || std::is_same_v<T, FormatContainerPattern>
                // A VHDL array with run-time index ranges on its bit planes
                // (KOp::shaped; plan_reference_containers keeps the others
                // reference-format).
                || std::is_same_v<T, VhdlShaped>;
        }, operation);
        if (!native) {
            return visit_operation([](const auto& op) {
                return dynamic_containers_operation_reason<std::decay_t<decltype(op)>>();
            }, operation);
        }
    }
    return nullptr;
}

void Interpreter::Impl::StaticKernel::plan_reference_containers(Member& member) const
{
    // Seeds: a register of a type the kernel holds no native container for
    // (reference_format_container), and a binding of an object the kernel
    // does not hold (a host object). Then every register an operation
    // moves values between with a reference-format one (an element of an
    // array of arrays, a copy, an append): one operation never mixes the
    // two formats.
    auto& reference = member.reference_containers;
    reference.assign(member.container_registers.size(), 0U);
    if (reference.empty()) {
        return;
    }
    // A shared subprogram program's registers are its activation's: a
    // recursive or suspending program's stay reference-format all (an
    // activation set aside keeps reference values, capture_activation), and
    // so do those an invocation shares with a register of another type
    // (subprogram_shared_containers_). The others the kernel holds as a
    // process's, fresh at each activation; an invocation's copies convert
    // between formats (REPLAN R7 S3b).
    if (member.subprogram != no_slot) {
        if (member.subprogram >= subprogram_native_containers_.size()
            || subprogram_native_containers_[member.subprogram] == 0U) {
            reference.assign(reference.size(), 1U);
            return;
        }
        const auto& shared = subprogram_shared_containers_[member.subprogram];
        for (std::size_t id = 0U; id < shared.size() && id < reference.size(); ++id) {
            if (shared[id] != 0U) {
                reference[id] = 1U;
            }
        }
    }
    for (std::size_t id = 0U; id < reference.size(); ++id) {
        if (member.dynamic_container(static_cast<ContainerRegisterId>(id))
            && static_kernel_detail::reference_format_container(
                member.dynamic_containers[id]->type)) {
            reference[id] = 1U;
        }
    }
    const auto kernel_object = [&](const ContainerObjectId object) {
        if (object >= container_of_object_.size()
            || container_of_object_[object] == no_container) {
            return false;
        }
        const auto container = container_of_object_[object];
        return containers_[container].storage == StaticKernelContainerStorage::dynamic
            || bridged_object(container);
    };
    const auto& operations = std::as_const(member).operations();
    // FSIM_PROFILE_REFERENCE_SEEDS: each register's first mark, its rule
    // and the operation (which seed made a program's register
    // reference-format, "prop" in the generic census).
    static const bool report_seeds = std::getenv("FSIM_PROFILE_REFERENCE_SEEDS") != nullptr;
    const char* rule = "";
    const Operation* rule_operation = nullptr;
    const auto mark = [&](const ContainerRegisterId id) {
        if (id < reference.size() && member.dynamic_container(id) && reference[id] == 0U) {
            reference[id] = 1U;
            if (report_seeds) {
                std::string kind = "-";
                if (rule_operation != nullptr) {
                    kind = visit_operation([](const auto& op) {
                        int status = 0;
                        char* name = abi::__cxa_demangle(typeid(op).name(), nullptr, nullptr,
                            &status);
                        std::string text = name != nullptr ? name : "?";
                        std::free(name);
                        return text.substr(text.rfind(':') + 1U);
                    }, *rule_operation);
                }
                const auto& type = member.dynamic_containers[id]->type;
                std::cerr << "fsim-kernel: reference-seed member="
                          << impl_.processes.program_view(member.process).name()
                          << " program=" << member.subprogram << " reg=" << id
                          << " e" << type.element_width << (type.logic9_elements ? "l9" : "")
                          << (type.associative ? "a" : "") << " rule=" << rule
                          << " pc=" << (rule_operation != nullptr
                                 ? static_cast<long long>(rule_operation - operations.data()) : -1LL)
                          << " op=" << kind << '\n';
            }
            return true;
        }
        return false;
    };
    // A kernel array register's static container (its own, or the copy a
    // binding fills, copy_storage) or first bound one: one bound to another
    // as well is rebound at run time (2), as the reference's binding does
    // (StaticKernel::step_operation<ReadContainerObject>).
    std::vector<std::uint32_t> first_bound(
        member.container_registers.begin(), member.container_registers.end());
    for (std::size_t id = 0U; id < reference.size() && id < member.copy_storage.size(); ++id) {
        if (member.copy_storage[id] != no_container) {
            first_bound[id] = no_container;
        }
    }
    for (const auto& operation : operations) {
        rule_operation = &operation;
        rule = "";
        if (const auto* invoke = operation_get_if<InvokeSubprogram>(&operation)) {
            rule = "invoke_shared_type";
            // A container copy with a program register of another type
            // shares the value (subprogram_shared_containers_); the others
            // convert (invoke_subprogram).
            for (const auto& copy : invoke->copies) {
                if (copy.kind == SubprogramRegisterKind::container
                    && shared_subprogram_container(invoke->callee, copy.callee)) {
                    mark(copy.caller);
                }
            }
        } else if (const auto* bind = operation_get_if<ReadContainerObject>(&operation)) {
            rule = "bind_not_kernel_object";
            const auto id = bind->destination;
            if (member.dynamic_container(id)) {
                if (!kernel_object(member_object(member, bind->object))) {
                    mark(id);
                }
            } else if (id < reference.size()
                && member_object(member, bind->object) < container_of_object_.size()
                && container_of_object_[member_object(member, bind->object)] != no_container
                && containers_[container_of_object_[member_object(member, bind->object)]].storage
                    != StaticKernelContainerStorage::dynamic
                && !bridged_object(container_of_object_[member_object(member, bind->object)])) {
                // (A kernel dynamic object or a bridged slot binds natively,
                // KOp::dyn.)
                const auto container = container_of_object_[member_object(member, bind->object)];
                if (id < member.copy_storage.size()
                    && member.copy_storage[id] != no_container) {
                    // Each binding copies the object into the register's
                    // own storage.
                    reference[id] = 2U;
                } else if (first_bound[id] == no_container) {
                    first_bound[id] = container;
                } else if (first_bound[id] != container) {
                    reference[id] = 2U;
                }
            }
        } else if (const auto* write = operation_get_if<WriteContainerObject>(&operation)) {
            rule = "write_not_kernel_object";
            if (member.dynamic_container(write->source) && !kernel_object(member_object(member, write->object))) {
                mark(write->source);
            }
        }
    }
    // A rank-1 VHDL array with run-time index ranges (native_shaped_type)
    // stays the kernel's only when every operation naming it is one
    // KOp::shaped runs (REPLAN R7 S1, native_shaped_operation).
    const auto shaped_register = [&](const ContainerRegisterId id) {
        return id < reference.size() && member.dynamic_container(id)
            && static_kernel_detail::native_shaped_type(member.dynamic_containers[id]->type);
    };
    const bool recursive = std::ranges::any_of(operations, [](const Operation& operation) {
        return operation_holds<CallableFramePush>(operation);
    }) && static_kernel_callables_recurse(operations,
        static_cast<std::uint32_t>(operations.size()));
    for (const auto& operation : operations) {
        // (An invocation's copies convert between formats.)
        if (operation_holds<InvokeSubprogram>(operation)) {
            continue;
        }
        const bool native = static_kernel_native_shaped_operation(operation,
            [&](const ContainerRegisterId id) -> const ContainerType* {
                return shaped_register(id) ? &member.dynamic_containers[id]->type : nullptr;
            });
        if (native) {
            continue;
        }
        rule = "shaped_not_native";
        rule_operation = &operation;
        static_kernel_for_each_container_register(operation, [&](const ContainerRegisterId id) {
            if (shaped_register(id)) {
                mark(id);
            }
        });
        // A recursive callable's frame saves and restores its containers
        // as reference values (frame_storage, save_frame_storage): each
        // activation's own (IEEE 1076-2019 14.6 b)). Other frames compile
        // to nothing.
        if (!recursive) {
            continue;
        }
        rule = "recursive_frame";
        rule_operation = &operation;
        if (const auto* push = operation_get_if<CallableFramePush>(&operation)) {
            for (const auto id : push->containers) {
                if (shaped_register(id)) {
                    mark(id);
                }
            }
        } else if (const auto* pop = operation_get_if<CallableFramePop>(&operation)) {
            for (const auto id : pop->preserve_containers) {
                if (shaped_register(id)) {
                    mark(id);
                }
            }
        }
    }
    // An associative array of the wide layout (wide_dynamic_type) stays the
    // kernel's only when every operation naming it is one the layout runs
    // (execute_dyn_wide and the key operations): an element read or write
    // of a whole element through a wide register, exists, delete, size,
    // traversal, a binding or a copy of its own type. Any other keeps the
    // register reference-format, so only that register takes the
    // reference's operations (the member still compiles).
    const auto wide_register = [&](const ContainerRegisterId id) {
        return id < reference.size() && member.dynamic_container(id)
            && static_kernel_detail::wide_dynamic_type(member.dynamic_containers[id]->type);
    };
    for (const auto& operation : operations) {
        bool supported = true;
        bool other = false;
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            // (A register of another width than the element's is the
            // compiler's reject, which a typed operation never meets.)
            if constexpr (std::is_same_v<T, ContainerRead>) {
                supported = !wide_register(op.source)
                    || (!op.string_index && !op.linear_index);
            } else if constexpr (std::is_same_v<T, ContainerWrite>) {
                supported = !wide_register(op.target)
                    || (!op.string_index && !op.linear_index);
            } else if constexpr (std::is_same_v<T, CopyContainerRegister>) {
                supported = !(wide_register(op.destination) || wide_register(op.source))
                    || (wide_register(op.destination) && wide_register(op.source)
                        && member.dynamic_containers[op.destination]->type
                            == member.dynamic_containers[op.source]->type);
            } else if constexpr (std::is_same_v<T, ContainerExists>
                || std::is_same_v<T, DeleteContainer>
                || std::is_same_v<T, ContainerSize>
                || std::is_same_v<T, TraverseContainer>
                || std::is_same_v<T, ReadContainerObject>
                || std::is_same_v<T, WriteContainerObject>) {
                supported = true;
            } else {
                // Any other operation: decided on its registers below (one
                // walk, not a visit per operation type).
                other = true;
            }
        }, operation);
        if (other) {
            static_kernel_for_each_container_register(operation,
                [&](const ContainerRegisterId id) {
                    supported = supported && !wide_register(id);
                });
        }
        if (!supported) {
            rule = "wide_unsupported_operation";
            rule_operation = &operation;
            static_kernel_for_each_container_register(operation,
                [&](const ContainerRegisterId id) {
                    if (wide_register(id)) {
                        mark(id);
                    }
                });
        }
    }
    std::vector<ContainerRegisterId> named;
    for (bool grew = true; grew;) {
        grew = false;
        for (const auto& operation : operations) {
            if (operation_holds<InvokeSubprogram>(operation)) {
                continue;
            }
            named.clear();
            static_kernel_for_each_container_register(operation, [&](const ContainerRegisterId id) {
                named.push_back(id);
            });
            if (named.size() < 2U
                || std::ranges::none_of(named, [&](const ContainerRegisterId id) {
                       return id < reference.size() && reference[id] == 1U;
                   })) {
                continue;
            }
            rule = "propagated";
            rule_operation = &operation;
            for (const auto id : named) {
                grew = mark(id) || grew;
            }
        }
    }
}

std::uint32_t Interpreter::Impl::StaticKernel::dynamic_object_binding(
    const Member& member, const ContainerRegisterId id) const
{
    for (const auto& operation : member.operations()) {
        const auto* bind = operation_get_if<ReadContainerObject>(&operation);
        if (bind != nullptr && bind->destination == id
            && member_object(member, bind->object) < container_of_object_.size()
            && container_of_object_[member_object(member, bind->object)] != no_container
            && containers_[container_of_object_[member_object(member, bind->object)]].storage
                == StaticKernelContainerStorage::dynamic) {
            return container_of_object_[member_object(member, bind->object)];
        }
    }
    return no_container;
}

std::vector<std::uint8_t> Interpreter::Impl::StaticKernel::dynamic_object_aliases(
    const Member& member, const bool arena) const
{
    const auto& operations = member.operations();
    const auto count = operations.size();
    const auto registers = member.container_registers.size();
    std::vector<std::uint8_t> alias(registers, 0U);
    const auto kernel_object = [&](const ContainerObjectId object) {
        if (object >= container_of_object_.size()
            || container_of_object_[object] == no_container) {
            return no_container;
        }
        const auto storage = containers_[container_of_object_[object]].storage;
        return storage == StaticKernelContainerStorage::dynamic
                || (arena && storage == StaticKernelContainerStorage::elements)
            ? container_of_object_[object]
            : no_container;
    };
    constexpr auto none = std::numeric_limits<std::size_t>::max();
    std::vector<std::uint32_t> object(registers, no_container);
    std::vector<std::uint8_t> conflict(registers, 0U);
    std::vector<std::uint8_t> mutated(registers, 0U);
    std::vector<std::size_t> first(registers, none);
    std::vector<std::size_t> last(registers, 0U);
    std::vector<std::uint32_t> binds(registers, 0U);
    std::vector<std::uint32_t> write_backs(registers, 0U);
    // A register written whole to another object than the one it binds.
    std::vector<std::uint8_t> foreign_write(registers, 0U);
    std::vector<std::size_t> bind_pc(registers, none);
    std::vector<std::size_t> write_pc(registers, none);
    // Instructions control reaches other than from the one before.
    std::vector<std::uint8_t> leader(count + 1U, 0U);
    const auto lead = [&](const InstructionIndex target) {
        if (target <= count) {
            leader[target] = 1U;
        }
    };
    const auto note = [&](const ContainerRegisterId id, const std::size_t pc,
                          const bool changes) {
        if (id >= registers) {
            return;
        }
        first[id] = std::min(first[id], pc);
        last[id] = std::max(last[id], pc);
        if (changes) {
            mutated[id] = 1U;
        }
    };
    // Whether `operation` only reads container register `id`.
    const auto reads_only = [](const Operation& operation, const ContainerRegisterId id) {
        return visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, ContainerRead>
                || std::is_same_v<T, ContainerStringRead>
                || std::is_same_v<T, ContainerSize>
                || std::is_same_v<T, ContainerExists>
                || std::is_same_v<T, TraverseContainer>
                || std::is_same_v<T, ContainerReduction>
                || std::is_same_v<T, FormatContainerPattern>
                || std::is_same_v<T, ContainerAggregateRead>
                || std::is_same_v<T, CompareContainers>) {
                return true;
            } else if constexpr (std::is_same_v<T, CopyContainerRegister>
                || std::is_same_v<T, LocateContainer>
                || std::is_same_v<T, ContainerElementRead>
                || std::is_same_v<T, ConditionalContainerSelect>) {
                return op.destination != id;
            } else {
                return false;
            }
        }, operation);
    };
    for (std::size_t pc = 0U; pc < count; ++pc) {
        const auto& operation = operations[pc];
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, Jump>) {
                lead(op.target);
            } else if constexpr (std::is_same_v<T, Branch>) {
                lead(op.when_true);
                lead(op.when_false);
            } else if constexpr (std::is_same_v<T, Call>) {
                lead(op.target);
                lead(op.return_target);
            } else if constexpr (std::is_same_v<T, Fork>) {
                for (const auto branch : op.branches) {
                    lead(branch);
                }
            } else if constexpr (std::is_same_v<T, DisableBlock>) {
                lead(op.begin);
                lead(op.end);
            }
        }, operation);
        if (const auto* bind = operation_get_if<ReadContainerObject>(&operation)) {
            const auto id = bind->destination;
            const auto target = kernel_object(member_object(member, bind->object));
            if (id < registers && target != no_container) {
                if (object[id] != no_container && object[id] != target) {
                    conflict[id] = 1U;
                }
                object[id] = target;
                ++binds[id];
                bind_pc[id] = pc;
            } else if (id < registers) {
                conflict[id] = 1U;
            }
            note(id, pc, false);
            continue;
        }
        if (const auto* write = operation_get_if<WriteContainerObject>(&operation)) {
            const auto id = write->source;
            if (id < registers && object[id] != no_container
                && kernel_object(member_object(member, write->object)) == object[id]) {
                ++write_backs[id];
                write_pc[id] = pc;
            } else if (id < registers) {
                foreign_write[id] = 1U;
            }
            note(id, pc, false);
            continue;
        }
        static_kernel_container_operands(operation, [&](const ContainerRegisterId id) {
            note(id, pc, !reads_only(operation, id));
        });
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, WriteContainerObjectString>) {
                if (op.source_kind == ContainerElementSourceKind::container) {
                    note(op.container_source, pc, false);
                }
            } else if constexpr (std::is_same_v<T, LoadMemory>) {
                note(op.target, pc, true);
            } else if constexpr (std::is_same_v<T, FileBinaryRead>) {
                if (op.target_kind == FileBinaryTargetKind::container_register) {
                    note(op.target, pc, true);
                }
            }
        }, operation);
    }
    // Operations between a binding and its write-back that run no other
    // code, wait for nothing and touch no design state but registers.
    const auto straight = [](const Operation& operation) {
        return visit_operation([](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, ReadSignal>) {
                return op.kind == SignalReadKind::current && op.ticks == 1U
                    && !op.clock && !op.gate;
            } else {
                return std::is_same_v<T, LoadConstant>
                    || std::is_same_v<T, CopyRegister>
                    || std::is_same_v<T, Binary>
                    || std::is_same_v<T, Reduction>
                    || std::is_same_v<T, UnaryNot>
                    || std::is_same_v<T, LogicalNot>
                    || std::is_same_v<T, LogicalBinary>
                    || std::is_same_v<T, Shift>
                    || std::is_same_v<T, Extract>
                    || std::is_same_v<T, Insert>
                    || std::is_same_v<T, Concatenate>
                    || std::is_same_v<T, ConditionalSelect>
                    || std::is_same_v<T, ConvertToTwoState>
                    || std::is_same_v<T, DynamicExtract>
                    || std::is_same_v<T, DynamicPartSelect>
                    || std::is_same_v<T, DynamicInsert>
                    || std::is_same_v<T, DynamicPartInsert>
                    || std::is_same_v<T, SystemVerilogScalarBinary>
                    || std::is_same_v<T, LoadStringConstant>
                    || std::is_same_v<T, CopyStringRegister>
                    || std::is_same_v<T, ConcatenateStrings>
                    || std::is_same_v<T, StringLength>
                    || std::is_same_v<T, StringIndex>
                    || std::is_same_v<T, CompareStrings>
                    || std::is_same_v<T, ContainerRead>
                    || std::is_same_v<T, ContainerWrite>
                    || std::is_same_v<T, ContainerStringRead>
                    || std::is_same_v<T, ContainerStringWrite>
                    || std::is_same_v<T, ContainerAggregateRead>
                    || std::is_same_v<T, ContainerAggregateWrite>
                    || std::is_same_v<T, ContainerSize>
                    || std::is_same_v<T, ResizeContainer>
                    || std::is_same_v<T, DeleteContainer>
                    || std::is_same_v<T, PushContainer>
                    || std::is_same_v<T, PopContainer>
                    || std::is_same_v<T, ContainerExists>
                    || std::is_same_v<T, TraverseContainer>
                    || std::is_same_v<T, AppendContainer>
                    || std::is_same_v<T, CopyContainerRegister>;
            }
        }, operation);
    };
    for (std::size_t id = 0U; id < registers; ++id) {
        // A VHDL member's register bound to one kernel dynamic object and
        // written whole only back to it is that object (IEEE 1076-2008
        // 4.2.2.1, 5.6.2: a variable, a protected object's and a heap's
        // updates are the object's; owner 12-15, as Member::object_aliases
        // for arena objects): no copy at the binding or the write-back,
        // whatever runs between them.
        if (member.vhdl && object[id] != no_container && conflict[id] == 0U
            && foreign_write[id] == 0U && binds[id] != 0U && write_backs[id] != 0U) {
            alias[id] = 1U;
            continue;
        }
        if (object[id] == no_container || conflict[id] != 0U) {
            continue;
        }
        // No other register changes the object, and no write-back reaches
        // it, between the binding and the register's last use.
        const auto untouched = [&](const std::size_t begin, const std::size_t end) {
            for (auto pc = begin; pc < end && pc < count; ++pc) {
                bool touched = false;
                if (const auto* write
                    = operation_get_if<WriteContainerObject>(&operations[pc])) {
                    touched = write->source != id
                        && kernel_object(member_object(member, write->object)) == object[id];
                }
                static_kernel_container_operands(operations[pc],
                    [&](const ContainerRegisterId other) {
                        if (other != id && other < registers
                            && object[other] == object[id] && mutated[other] != 0U) {
                            touched = true;
                        }
                    });
                if (touched) {
                    return false;
                }
            }
            return true;
        };
        if (mutated[id] == 0U) {
            if (binds[id] == 1U && first[id] == bind_pc[id]
                && untouched(bind_pc[id] + 1U, last[id] + 1U)) {
                alias[id] = 1U;
            }
            continue;
        }
        if (binds[id] != 1U || write_backs[id] != 1U || bind_pc[id] >= write_pc[id]
            || first[id] != bind_pc[id] || last[id] != write_pc[id]) {
            continue;
        }
        bool ok = true;
        for (auto pc = bind_pc[id] + 1U; ok && pc < write_pc[id]; ++pc) {
            ok = leader[pc] == 0U && straight(operations[pc]);
            // No other register reaches the object in the run.
            static_kernel_container_operands(operations[pc],
                [&](const ContainerRegisterId other) {
                    if (other != id && other < registers && object[other] == object[id]) {
                        ok = false;
                    }
                });
        }
        if (ok && leader[write_pc[id]] == 0U) {
            alias[id] = 1U;
        }
    }
    return alias;
}

/// FSIM_PROFILE_KERNEL: the first member a reason keeps off the compiled
/// tier, with its operations.
void Interpreter::Impl::StaticKernel::profile_not_compiled_example(
    const std::size_t index, const std::string& reason) const
{
    if (index >= profile_names_.size()) {
        return;
    }
    std::size_t widest = 0U;
    for (const auto& operation : members_[index].operations()) {
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, LoadConstant>) {
                widest = std::max(widest, op.value.width());
            } else if constexpr (std::is_same_v<T, Concatenate>
                || std::is_same_v<T, Extract>) {
                widest = std::max<std::size_t>(widest, op.width);
            }
        }, operation);
    }
    std::cerr << "fsim-kernel: not compiled example reason="
              << reason << " member="
              << profile_names_[index] << " widest=" << widest
              << " ops=" << members_[index].operations().size()
              << ' ' << compile_failure_detail_ << '\n';
    for (std::size_t pc = 0U; pc < members_[index].operations().size(); ++pc) {
        std::cerr << "    " << pc << ": variant="
                  << members_[index].operations()[pc].storage.index();
        visit_operation([&](const auto& op) {
            if constexpr (requires { op.destination; }) {
                if constexpr (std::is_integral_v<
                                  std::decay_t<decltype(op.destination)>>) {
                    std::cerr << " dst=" << op.destination;
                }
            }
            int status = 0;
            char* name = abi::__cxa_demangle(
                typeid(op).name(), nullptr, nullptr, &status);
            std::cerr << ' ' << (name != nullptr ? name : "?");
            std::free(name);
            if constexpr (requires { op.source; }) {
                if constexpr (std::is_integral_v<
                                  std::decay_t<decltype(op.source)>>) {
                    std::cerr << " src=" << op.source;
                }
            }
        }, members_[index].operations()[pc]);
        std::cerr << '\n';
    }
}

void Interpreter::Impl::StaticKernel::hold_dynamic_containers(const std::uint32_t index)
{
    auto& member = members_[index];
    // A VHDL member's register that is the kernel dynamic object it binds
    // (dynamic_object_aliases) is that object's container, so every path
    // that reads the member's registers (a loan, a bridged operation, a
    // verify replay, a restored body) sees the object, not a private copy.
    const auto alias = member.vhdl ? dynamic_object_aliases(member)
                                   : std::vector<std::uint8_t> { };
    const auto aliased_object = [&](const std::size_t id) -> std::uint32_t {
        if (id >= alias.size() || alias[id] == 0U) {
            return no_container;
        }
        for (const auto& operation : std::as_const(member).operations()) {
            const auto* bind = operation_get_if<ReadContainerObject>(&operation);
            // (A slot binds per activation unless the member's are fixed.)
            if (bind == nullptr || bind->destination != id
                || (bind->object.is_slot() && !member.fixed_containers)) {
                continue;
            }
            const auto object = member_object(member, bind->object);
            return object < container_of_object_.size() ? container_of_object_[object]
                                                        : no_container;
        }
        return no_container;
    };
    for (std::size_t id = 0U; id < member.dynamic_containers.size(); ++id) {
        if (!member.dynamic_containers[id] || id >= member.container_registers.size()) {
            continue;
        }
        const auto& type = member.dynamic_containers[id]->type;
        if (member.reference_container(static_cast<ContainerRegisterId>(id))) {
            // Stays reference-format (plan_reference_containers).
            continue;
        }
        if (const auto object = aliased_object(id);
            object != no_container
            && containers_[object].storage == StaticKernelContainerStorage::dynamic
            && containers_[object].type == type) {
            member.container_registers[id] = object;
            continue;
        }
        Container container;
        container.object = no_container_object;
        container.type = type;
        container.storage = StaticKernelContainerStorage::dynamic;
        container.element_words = 1U;
        container.dynamic_header = dynamic_headers_.add(
            static_kernel_detail::make_dynamic_header(type));
        member.container_registers[id] = static_cast<std::uint32_t>(containers_.size());
        containers_.push_back(std::move(container));
    }
}

void Interpreter::Impl::StaticKernel::commit_dynamic_containers(const std::uint32_t index)
{
    auto& member = members_[index];
    bool kept = false;
    for (std::size_t id = 0U; id < member.dynamic_containers.size(); ++id) {
        auto& value = member.dynamic_containers[id];
        if (!value) {
            continue;
        }
        if (member.reference_container(static_cast<ContainerRegisterId>(id))) {
            // A reference-format register of the compiled member.
            kept = true;
            continue;
        }
        const auto& container = containers_[member.container_registers[id]];
        // A register aliasing a design object (hold_dynamic_containers) is
        // that object: it keeps its own value, with what a reference
        // operation changed in the lent one (loan_changes_). A program
        // member compiles lazily, after its object may already hold data (a
        // protected object's heap filled by an earlier method call): its
        // register's activation default must not replace it.
        if (container.object == no_container_object
            || take_loan_change(index, static_cast<ContainerRegisterId>(id))) {
            static_kernel_detail::assign_dynamic_value(
                dynamic_headers_[container.dynamic_header], *value);
        }
        member.holds_kernel_dynamic = true;
        value.reset();
    }
    if (!kept) {
        member.dynamic_containers.clear();
    }
    member.kernel_dynamic_lent = false;
}

void Interpreter::Impl::StaticKernel::note_loan_change(
    const std::uint32_t member, const ContainerRegisterId id)
{
    const auto& state = members_[member];
    if (!state.kernel_dynamic_lent || id >= state.container_registers.size()) {
        return;
    }
    const auto held = state.container_registers[id];
    if (held >= containers_.size()
        || containers_[held].storage != StaticKernelContainerStorage::dynamic
        || containers_[held].object == no_container_object
        || state.reference_container(id)) {
        return;
    }
    const std::pair entry { member, id };
    if (std::ranges::find(loan_changes_, entry) == loan_changes_.end()) {
        loan_changes_.push_back(entry);
    }
}

void Interpreter::Impl::StaticKernel::note_loan_synced(
    const std::uint32_t member, const ContainerRegisterId id)
{
    static_cast<void>(take_loan_change(member, id));
}

bool Interpreter::Impl::StaticKernel::take_loan_change(
    const std::uint32_t member, const ContainerRegisterId id)
{
    const auto found = std::ranges::find(loan_changes_, std::pair { member, id });
    if (found == loan_changes_.end()) {
        return false;
    }
    loan_changes_.erase(found);
    return true;
}

void Interpreter::Impl::StaticKernel::commit_dynamic_containers(const std::uint32_t index,
    const std::span<const ContainerRegisterId> registers)
{
    auto& member = members_[index];
    for (const auto id : registers) {
        if (id >= member.dynamic_containers.size() || !member.dynamic_containers[id]
            || member.reference_container(id)) {
            continue;
        }
        auto& value = member.dynamic_containers[id];
        const auto& container = containers_[member.container_registers[id]];
        if (container.object == no_container_object || take_loan_change(index, id)) {
            static_kernel_detail::assign_dynamic_value(
                dynamic_headers_[container.dynamic_header], *value);
        }
        member.holds_kernel_dynamic = true;
        value.reset();
    }
    member.kernel_dynamic_lent = false;
}

std::vector<std::pair<std::string, std::uint64_t>>
Interpreter::Impl::StaticKernel::native_helper_report() const
{
    std::vector<std::pair<std::string, std::uint64_t>> report;
    for (std::size_t helper = 0U; helper < native_helper_calls_.size(); ++helper) {
        if (native_helper_calls_[helper] == 0U) {
            continue;
        }
        const std::string name { native_helper_names[helper] };
        const auto family = helper - static_cast<std::size_t>(NativeHelper::evaluate);
        if (family < native_helper_ops_.size()) {
            for (std::size_t op = 0U; op < native_helper_ops_[family].size(); ++op) {
                if (native_helper_ops_[family][op] != 0U) {
                    report.emplace_back(name + ":"
                            + std::string { static_kernel_detail::kop_names[op] },
                        native_helper_ops_[family][op]);
                }
            }
        } else if (helper == static_cast<std::size_t>(NativeHelper::generic)) {
            for (auto& [kind, count] : operation_kind_names(native_generic_by_kind_)) {
                report.emplace_back(name + ":" + kind, count);
            }
        } else {
            report.emplace_back(name, native_helper_calls_[helper]);
        }
    }
    std::ranges::sort(report, [](const auto& left, const auto& right) {
        return left.second > right.second;
    });
    return report;
}

std::vector<std::pair<std::string, std::uint64_t>>
Interpreter::Impl::StaticKernel::operation_kind_names(const std::array<std::uint64_t,
    static_kernel_detail::operation_kind_count>& by_kind)
{
    std::vector<std::pair<std::string, std::uint64_t>> names;
    [&]<std::size_t... K>(std::index_sequence<K...>) {
        ((by_kind[K] != 0U
                 ? (void)names.emplace_back(
                       [] {
                           int status = 0;
                           char* name = abi::__cxa_demangle(
                               typeid(static_kernel_detail::OperationKindAt<K>).name(),
                               nullptr, nullptr, &status);
                           std::string key = name != nullptr ? name : "?";
                           std::free(name);
                           return key.substr(key.rfind(':') + 1U);
                       }(),
                       by_kind[K])
                 : (void)0),
            ...);
    }(std::make_index_sequence<static_kernel_detail::operation_kind_count>());
    return names;
}

Interpreter::Impl::StaticKernel::HeldContainerLoan::HeldContainerLoan(
    StaticKernel& owner, const std::uint32_t index)
    : kernel { owner }
    , member { index }
    , exceptions { std::uncaught_exceptions() }
{
    auto& state = kernel.members_[member];
    if (!state.holds_kernel_dynamic || state.kernel_dynamic_lent) {
        return;
    }
    active = true;
    state.kernel_dynamic_lent = true;
    if (state.dynamic_containers.size() < state.container_registers.size()) {
        state.dynamic_containers.resize(state.container_registers.size());
    }
    auto values = kernel.native_container_values(state);
    ++kernel.container_loans_;
    kernel.loaned_containers_ += values.size();
    if (kernel.profile_) {
        ++kernel.profile_container_loans_;
        kernel.profile_loaned_containers_ += values.size();
    }
    for (auto& [id, value] : values) {
        state.dynamic_containers[id] = std::make_shared<ContainerValue>(std::move(value));
    }
}

Interpreter::Impl::StaticKernel::HeldContainerLoan::HeldContainerLoan(
    StaticKernel& owner, const std::uint32_t index,
    const std::span<const ContainerRegisterId> registers)
    : kernel { owner }
    , member { index }
    , exceptions { std::uncaught_exceptions() }
{
    auto& state = kernel.members_[member];
    if (!state.holds_kernel_dynamic || state.kernel_dynamic_lent) {
        return;
    }
    active = true;
    partial = true;
    // (Every actual: one already in the reference's format goes back too,
    // as a whole loan's commit gives back every register it finds.)
    for (const auto id : registers) {
        this->lent.push_back(id);
    }
    state.kernel_dynamic_lent = true;
    if (state.dynamic_containers.size() < state.container_registers.size()) {
        state.dynamic_containers.resize(state.container_registers.size());
    }
    std::size_t count { };
    for (const auto id : registers) {
        if (id >= state.container_registers.size()
            || state.dynamic_containers[id]) {
            continue;
        }
        const auto container = state.container_registers[id];
        if (container >= kernel.containers_.size()
            || kernel.containers_[container].storage
                != StaticKernelContainerStorage::dynamic) {
            continue;
        }
        state.dynamic_containers[id] = std::make_shared<ContainerValue>(
            static_kernel_detail::dynamic_value(
                kernel.dynamic_headers_[kernel.containers_[container].dynamic_header],
                kernel.containers_[container].type));
        ++count;
    }
    ++kernel.container_loans_;
    kernel.loaned_containers_ += count;
    if (kernel.profile_) {
        ++kernel.profile_container_loans_;
        kernel.profile_loaned_containers_ += count;
    }
}

Interpreter::Impl::StaticKernel::HeldContainerLoan::~HeldContainerLoan()
{
    if (!active) {
        return;
    }
    if (std::uncaught_exceptions() > exceptions) {
        // The run failed (the simulation stops): the values stay unwritten.
        auto& state = kernel.members_[member];
        for (std::size_t id = 0U; id < state.dynamic_containers.size(); ++id) {
            if (!state.reference_container(static_cast<ContainerRegisterId>(id))) {
                kernel.note_loan_synced(member, static_cast<ContainerRegisterId>(id));
                state.dynamic_containers[id].reset();
            }
        }
        state.kernel_dynamic_lent = false;
        return;
    }
    if (partial) {
        kernel.commit_dynamic_containers(member,
            std::span<const ContainerRegisterId> { lent.data(), lent.size() });
        return;
    }
    kernel.commit_dynamic_containers(member);
}

bool Interpreter::Impl::StaticKernel::hold_string_file(const std::uint32_t index)
{
    auto& member = members_[index];
    if (member.strings.empty()) {
        return false;
    }
    if (member.string_scratch == no_slot) {
        member.string_scratch = static_cast<std::uint32_t>(member.strings.size());
        member.strings.emplace_back();
    }
    Container container;
    container.object = no_container_object;
    container.storage = StaticKernelContainerStorage::strings;
    container.string_member = index;
    member.string_file = static_cast<std::uint32_t>(containers_.size());
    containers_.push_back(std::move(container));
    return true;
}

void Interpreter::Impl::StaticKernel::release_dynamic_containers(const std::uint32_t index)
{
    // The containers stay, unused: every member's ids are the same whichever
    // members compile, so members compile in any order (Q-C4-4).
    auto& member = members_[index];
    member.string_file = no_slot;
    for (std::size_t id = 0U; id < member.dynamic_containers.size(); ++id) {
        if (member.dynamic_containers[id] && id < member.container_registers.size()) {
            member.container_registers[id] = no_container;
        }
    }
}

namespace {

/// The first field in which two compiled bodies differ, or "" (the restored
/// body check, FSIM_KERNEL_VERIFY_BODIES, and the shared body oracle of
/// compile_or_copy_body).
std::string compiled_body_difference(
    const static_kernel_detail::CompiledBody& a, const static_kernel_detail::CompiledBody& b)
{
    using static_kernel_detail::KInst;
    const auto same_inst = [](const KInst& x, const KInst& y) {
        return x.op == y.op && x.sub == y.sub && x.flags == y.flags
            && x.width == y.width && x.d == y.d && x.x == y.x && x.y == y.y
            && x.z == y.z && x.offset == y.offset && x.aux == y.aux
            && x.imm_a == y.imm_a && x.imm_b == y.imm_b;
    };
    const auto same_words = [](const auto& x, const auto& y) {
        return x.size() == y.size()
            && std::equal(x.begin(), x.end(), y.begin(),
                [](const auto& l, const auto& r) { return l.a == r.a && l.b == r.b; });
    };
    const auto same_concat = [](const auto& x, const auto& y) {
        return std::ranges::equal(x, y, [](const auto& l, const auto& r) {
            return l.reg == r.reg && l.width == r.width && l.unknown == r.unknown;
        });
    };
    if (!std::ranges::equal(a.code, b.code, same_inst)) {
        return "code";
    }
    if (!same_words(a.registers, b.registers)) {
        return "registers";
    }
    if (a.register_widths != b.register_widths) {
        return "register_widths";
    }
    if (a.indices != b.indices) {
        return "indices";
    }
    if (a.parts != b.parts) {
        return "parts";
    }
    if (!same_concat(a.concat, b.concat)) {
        return "concat";
    }
    if (a.containers != b.containers) {
        return "containers";
    }
    if (a.entry != b.entry) {
        return "entry";
    }
    if (a.wide_registers != b.wide_registers) {
        return "wide_registers";
    }
    if (a.wide_base != b.wide_base) {
        return "wide_base";
    }
    if (!same_words(a.wide_constants, b.wide_constants)) {
        return "wide_constants";
    }
    if (a.return_targets != b.return_targets) {
        return "return_targets";
    }
    if (a.string_operands != b.string_operands || a.string_bytes != b.string_bytes) {
        return "strings";
    }
    if (a.coverage_counters != b.coverage_counters) {
        return "coverage_counters";
    }
    if (a.string_formats != b.string_formats) {
        return "string_formats";
    }
    if (a.predicate_words != b.predicate_words) {
        return "predicate_words";
    }
    if (a.live_at_entry != b.live_at_entry) {
        return "live_at_entry";
    }
    if (a.variable_stores != b.variable_stores
        || a.container_publishes != b.container_publishes
        || a.statement_starts != b.statement_starts) {
        return "instruction_tables";
    }
    if (a.shadow_base != b.shadow_base || a.weak != b.weak) {
        return "shadow_base";
    }
    if (a.tracked != b.tracked) {
        return "tracked";
    }
    if (a.u_mode != b.u_mode) {
        return "u_mode";
    }
    if (a.u_operand_begin != b.u_operand_begin || a.u_operands != b.u_operands) {
        return "u_operands";
    }
    if (a.call_stack_base != b.call_stack_base || a.frame_stack_base != b.frame_stack_base
        || a.frame_wide != b.frame_wide || a.frame_registers != b.frame_registers) {
        return "call_stack_base";
    }
    if (a.resume_entries != b.resume_entries) {
        return "resume_entries";
    }
    if (a.bound_fields != b.bound_fields || a.bound_slot_count != b.bound_slot_count) {
        return "bound_fields";
    }
    if (a.frame_saves != b.frame_saves || a.frame_items != b.frame_items) {
        return "frame_saves";
    }
    if (a.elided_loads != b.elided_loads) {
        return "elided_loads";
    }
    if (a.alias_slots != b.alias_slots) {
        return "alias_slots";
    }
    if (a.sva_plans != b.sva_plans) {
        return "sva_plans";
    }
    return { };
}

} // namespace

void Interpreter::Impl::StaticKernel::note_program_copy_reads(const Member& member,
    CompiledBody& body)
{
    if (member.program_specialization >= program_specializations_.size()) {
        return;
    }
    auto& specialization = program_specializations_[member.program_specialization];
    // 1: read by an operation, 2: written by one (and not read).
    std::vector<std::uint8_t> use(body.registers.size(), 0U);
    std::vector<RegisterId> reads;
    std::optional<RegisterId> write;
    for (const auto& operation : member.operations()) {
        reads.clear();
        write.reset();
        operation_registers(operation, reads, write);
        for (const auto reg : reads) {
            if (reg < use.size()) {
                use[reg] = 1U;
            }
        }
        if (write && *write < use.size() && use[*write] == 0U) {
            use[*write] = 2U;
        }
    }
    body.live_at_entry.assign((body.registers.size() + 63U) / 64U, 0U);
    specialization.unread.clear();
    // A register the in copy wrote that no operation reads loses its X and
    // 'U' marks before a two-state run (which writes values, not marks)
    // only when every path to the program's return writes it whole: else
    // the out copy may take the in copy's value, marks and all, so it is
    // checked like one the body reads (audit r27 G1/G2: an inout formal
    // written on one path only, or never, and a constant 'U' argument,
    // came back '1').
    std::vector<RegisterId> candidates;
    for (const auto reg : specialization.copied_in) {
        if (reg < use.size() && use[reg] == 2U) {
            candidates.push_back(reg);
        }
    }
    const auto written = always_written_at_return(member, candidates);
    for (const auto reg : specialization.copied_in) {
        if (reg >= use.size() || reg >= body.registers.size()) {
            continue;
        }
        if (use[reg] == 2U && std::ranges::binary_search(written, reg)) {
            specialization.unread.push_back(reg);
        } else {
            body.live_at_entry[reg / 64U] |= std::uint64_t { 1 } << (reg % 64U);
        }
    }
}

std::vector<RegisterId> Interpreter::Impl::StaticKernel::always_written_at_return(
    const Member& member, std::vector<RegisterId> candidates)
{
    std::ranges::sort(candidates);
    candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
    const auto& operations = member.operations();
    const auto size = static_cast<std::uint32_t>(operations.size());
    if (candidates.empty() || size == 0U) {
        return { };
    }
    const auto count = candidates.size();
    const auto words = (count + 63U) / 64U;
    const auto bit_of = [&](const RegisterId reg) -> std::optional<std::size_t> {
        const auto found = std::ranges::lower_bound(candidates, reg);
        if (found == candidates.end() || *found != reg) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(found - candidates.begin());
    };
    std::vector<std::uint32_t> return_targets;
    for (const auto& operation : operations) {
        if (const auto* call = operation_get_if<Call>(&operation)) {
            return_targets.push_back(call->return_target);
        }
    }
    // Successors as prune_operations takes them; a program's run ends at
    // its ReturnSubprogram (the out copies), a Halt or a Stop.
    std::vector<std::vector<std::uint32_t>> successors(size);
    // The candidate an operation writes whole (it does not read it too: an
    // insert reads the register it updates).
    std::vector<std::optional<std::size_t>> defines(size);
    std::vector<std::uint8_t> exits(size, 0U);
    std::vector<RegisterId> reads;
    std::optional<RegisterId> write;
    for (std::uint32_t pc = 0U; pc < size; ++pc) {
        auto& next = successors[pc];
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, Jump>) {
                next.push_back(op.target);
            } else if constexpr (std::is_same_v<T, Branch>) {
                next.push_back(op.when_true);
                next.push_back(op.when_false);
            } else if constexpr (std::is_same_v<T, Call>) {
                next.push_back(op.target);
            } else if constexpr (std::is_same_v<T, Return>) {
                next.insert(next.end(), return_targets.begin(), return_targets.end());
            } else if constexpr (std::is_same_v<T, ReturnSubprogram>) {
                exits[pc] = 1U;
            } else if constexpr (std::is_same_v<T, Halt> || std::is_same_v<T, Stop>) {
            } else {
                next.push_back(pc + 1U);
            }
        }, operations[pc]);
        std::erase_if(next, [&](const std::uint32_t target) { return target >= size; });
        complete_operation_registers(operations[pc], reads, write);
        if (write && std::ranges::find(reads, *write) == reads.end()) {
            defines[pc] = bit_of(*write);
        }
    }
    // Forward must-analysis: the candidates written on every path from the
    // entry (operation 0) to the start of each operation.
    constexpr auto all = ~std::uint64_t { 0 };
    std::vector<std::uint64_t> in(static_cast<std::size_t>(size) * words, all);
    std::vector<std::uint8_t> reached(size, 0U);
    std::fill_n(in.begin(), words, 0U);
    reached[0] = 1U;
    std::vector<std::uint64_t> out(words);
    for (bool changed = true; changed;) {
        changed = false;
        for (std::uint32_t pc = 0U; pc < size; ++pc) {
            if (reached[pc] == 0U) {
                continue;
            }
            std::copy_n(in.begin() + static_cast<std::ptrdiff_t>(pc * words), words, out.begin());
            if (defines[pc]) {
                out[*defines[pc] / 64U] |= std::uint64_t { 1 } << (*defines[pc] % 64U);
            }
            for (const auto next : successors[pc]) {
                auto* target = in.data() + static_cast<std::size_t>(next) * words;
                for (std::size_t word = 0U; word < words; ++word) {
                    const auto merged = reached[next] != 0U ? target[word] & out[word] : out[word];
                    if (merged != target[word] || reached[next] == 0U) {
                        changed = changed || merged != target[word] || reached[next] == 0U;
                        target[word] = merged;
                    }
                }
                reached[next] = 1U;
            }
        }
    }
    std::vector<std::uint64_t> at_return(words, all);
    bool returns = false;
    for (std::uint32_t pc = 0U; pc < size; ++pc) {
        if (exits[pc] != 0U && reached[pc] != 0U) {
            returns = true;
            for (std::size_t word = 0U; word < words; ++word) {
                at_return[word] &= in[static_cast<std::size_t>(pc) * words + word];
            }
        }
    }
    std::vector<RegisterId> result;
    if (!returns) {
        return result;
    }
    for (std::size_t index = 0U; index < count; ++index) {
        if ((at_return[index / 64U] >> (index % 64U) & 1U) != 0U) {
            result.push_back(candidates[index]);
        }
    }
    return result;
}

void Interpreter::Impl::StaticKernel::note_program_in_copies()
{
    program_in_copies_.assign(impl_.subprograms.size(), { });
    for (const auto& caller : members_) {
        for (const auto& operation : caller.operations()) {
            const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
            if (invoke == nullptr || invoke->callee >= program_in_copies_.size()) {
                continue;
            }
            auto& registers = program_in_copies_[invoke->callee];
            for (const auto& copy : invoke->copies) {
                if (copy.kind == SubprogramRegisterKind::packed && !copy.out) {
                    registers.push_back(copy.callee);
                }
            }
        }
    }
    for (auto& registers : program_in_copies_) {
        std::ranges::sort(registers);
        registers.erase(std::unique(registers.begin(), registers.end()), registers.end());
    }
    program_in_copies_ready_ = true;
}

void Interpreter::Impl::StaticKernel::dump_compiled_member(const std::uint32_t index) const
{
    std::cerr << "fsim-kernel-dump: " << profile_names_[index]
              << " kind=" << static_cast<int>(members_[index].kind)
              << '\n';
    // Its operations, with the fields packed actuals read.
    const auto& listed = std::as_const(members_[index]).operations();
    for (std::size_t at = 0U; at < listed.size(); ++at) {
        std::cerr << "  simir " << at << ' ';
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            std::cerr << typeid(op).name();
            if constexpr (std::is_same_v<T, VhdlShaped>) {
                std::cerr << " shaped=" << static_cast<int>(op.operation)
                          << " target=" << op.target << " source=" << op.source
                          << " value=" << op.value << " width=" << op.width
                          << " operands=";
                for (const auto reg : op.operands) {
                    std::cerr << reg << ',';
                }
                std::cerr << " directions=";
                for (const auto direction : op.directions) {
                    std::cerr << int(direction) << ',';
                }
            } else if constexpr (std::is_same_v<T, LoadConstant>) {
                std::cerr << " destination=" << op.destination
                          << " value=" << op.value.to_msb_string();
            } else if constexpr (std::is_same_v<T, CopyRegister>) {
                std::cerr << " destination=" << op.destination
                          << " source=" << op.source;
            } else if constexpr (std::is_same_v<T, CopyContainerRegister>) {
                std::cerr << " destination=" << op.destination
                          << " source=" << op.source;
            } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                std::cerr << " callee=" << op.callee << " copies=";
                for (const auto& copy : op.copies) {
                    std::cerr << int(copy.kind) << (copy.out ? "o" : "i")
                              << copy.caller << ">" << copy.callee << "w"
                              << copy.width << ',';
                }
            }
            // Control flow and every operation's registers (the
            // operation order is not the execution order).
            if constexpr (std::is_same_v<T, Jump>) {
                std::cerr << " target=" << op.target;
            } else if constexpr (std::is_same_v<T, Branch>) {
                std::cerr << " cond=" << op.condition << " true=" << op.when_true
                          << " false=" << op.when_false;
            } else if constexpr (std::is_same_v<T, Call>) {
                std::cerr << " target=" << op.target << " return=" << op.return_target;
            }
        }, listed[at]);
        {
            std::vector<RegisterId> reads;
            std::optional<RegisterId> one;
            complete_operation_registers(listed[at], reads, one);
            std::vector<WrittenRegister> writes;
            operation_written_registers(listed[at], writes);
            std::cerr << " reads=";
            for (const auto reg : reads) {
                std::cerr << reg << ',';
            }
            std::cerr << " writes=";
            for (const auto& write : writes) {
                std::cerr << write.reg << ',';
            }
        }
        std::cerr << '\n';
    }
    for (const auto& inst : members_[index].compiled->code) {
        std::cerr << "  op=" << static_cast<int>(inst.op)
                  << " sub=" << static_cast<int>(inst.sub)
                  << " d=" << inst.d << " x=" << inst.x
                  << " y=" << inst.y << " z=" << inst.z
                  << " off=" << inst.offset << " w=" << inst.width
                  << " imm=" << inst.imm_a << '/' << inst.imm_b;
        // The operation it came from (mangled type name).
        if (inst.x < std::as_const(members_[index]).operations().size()) {
            std::cerr << " operation=" << visit_operation(
                [](const auto& op) { return typeid(op).name(); },
                std::as_const(members_[index]).operations()[inst.x]);
        }
        std::cerr << '\n';
    }
}

const std::vector<RegisterId>& Interpreter::Impl::StaticKernel::program_out_registers(
    const SubprogramId id) const
{
    // (add_subprogram_members lists them before any member compiles.)
    static const std::vector<RegisterId> none;
    return id < program_out_registers_.size() ? program_out_registers_[id] : none;
}

const std::optional<std::vector<std::uint32_t>>&
Interpreter::Impl::StaticKernel::member_touched_containers(const std::uint32_t index)
{
    // 0 unknown, 1 being computed (a cycle: any), 2 known.
    if (touched_state_.size() < members_.size()) {
        touched_state_.resize(members_.size(), 0U);
        touched_containers_.resize(members_.size());
    }
    if (touched_state_[index] == 2U) {
        return touched_containers_[index];
    }
    if (touched_state_[index] == 1U) {
        static const std::optional<std::vector<std::uint32_t>> any;
        return any;
    }
    touched_state_[index] = 1U;
    std::vector<std::uint32_t> touched;
    bool unknown = false;
    const auto note_object = [&](const ContainerObjectId object) {
        if (object == std::numeric_limits<ContainerObjectId>::max()) {
            unknown = true;
        } else if (object < container_of_object_.size()
            && container_of_object_[object] != no_container) {
            touched.push_back(container_of_object_[object]);
        }
    };
    const auto& operations = std::as_const(members_[index]).operations();
    const auto& registers = members_[index].container_registers;
    for (std::uint32_t pc = 0U; pc < operations.size() && !unknown; ++pc) {
        // A container register's kernel container (a slot or fixed member's
        // binding included).
        static_kernel_for_each_container_register(operations[pc],
            [&](const ContainerRegisterId id) {
                if (id >= registers.size()) {
                    unknown = true;
                } else if (registers[id] != no_container) {
                    touched.push_back(registers[id]);
                }
            });
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, ReadContainerObject>
                || std::is_same_v<T, WriteContainerObject>) {
                note_object(member_object(members_[index], op.object));
            } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>
                || std::is_same_v<T, WriteContainerObjectString>) {
                if constexpr (std::is_same_v<std::decay_t<decltype(op.object)>, ContainerRef>) {
                    note_object(member_object(members_[index], op.object));
                } else {
                    note_object(op.object);
                }
            } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                const auto callee = invocation_callee(index, pc, op);
                if (callee >= members_.size()) {
                    unknown = true;
                    return;
                }
                const auto& inner = member_touched_containers(callee);
                if (!inner) {
                    unknown = true;
                    return;
                }
                touched.insert(touched.end(), inner->begin(), inner->end());
            }
        }, operations[pc]);
    }
    std::ranges::sort(touched);
    touched.erase(std::unique(touched.begin(), touched.end()), touched.end());
    touched_state_[index] = 2U;
    if (unknown) {
        touched_containers_[index].reset();
    } else {
        touched_containers_[index] = std::move(touched);
    }
    return touched_containers_[index];
}

void Interpreter::Impl::StaticKernel::window_wide_reads(const std::uint32_t member_index,
    CompiledBody& body)
{
    const auto& member = members_[member_index];
    const auto& operations = std::as_const(member).operations();
    const auto size = static_cast<std::uint32_t>(body.code.size());
    if (operations.size() < size || debug_points_) {
        return;
    }
    // Candidates: a wide associative read (its register d) whose next
    // instruction extracts a field of d's chunks.
    std::unordered_map<std::uint32_t, std::uint32_t> read_of;
    for (std::uint32_t at = 0U; at + 1U < size; ++at) {
        const auto& inst = body.code[at];
        const auto& next = body.code[at + 1U];
        if (inst.op == KOp::dyn && static_cast<DynOp>(inst.sub) == DynOp::assoc_read
            && (inst.imm_a & dyn_layout_wide) != 0U
            && (inst.imm_b & dyn_wide_operand) != 0U
            && (inst.imm_b >> dyn_read_window_shift) == 0U && next.op == KOp::extract
            && next.sub == 3U && next.x == inst.d && next.width != 0U && next.width <= 64U) {
            read_of.emplace(inst.d, at);
        }
    }
    if (read_of.empty()) {
        return;
    }
    // (Members compile in parallel: the count is shared.)
    const std::scoped_lock lock { round_trip_mutex_ };
    // A register read anywhere else (or written back to an invoker), or
    // an extract reached other than from its read, keeps the whole copy.
    std::vector<std::uint32_t> use;
    std::optional<std::uint32_t> def;
    std::optional<std::uint32_t> also;
    std::vector<std::uint32_t> next;
    std::vector<RegisterId> complete_reads;
    std::vector<std::uint32_t> entered(size + 1U, 0U);
    for (const auto resume : body.resume_entries) {
        if (resume < size) {
            entered[resume] = 2U;
        }
    }
    for (const auto target : body.return_targets) {
        if (target < size) {
            entered[target] = 2U;
        }
    }
    if (body.entry < size) {
        entered[body.entry] = 2U;
    }
    std::unordered_set<std::uint32_t> refused;
    for (std::uint32_t at = 0U; at < size; ++at) {
        const auto& inst = body.code[at];
        kinst_flow(inst, at, body, operations, member.body_end, use, def, also, next);
        for (const auto target : next) {
            if (target <= size && target != at + 1U) {
                entered[target] = 2U;
            }
        }
        if (inst.op == KOp::call && inst.d < size) {
            entered[inst.d] = 2U;
        }
        for (const auto reg : use) {
            const auto found = read_of.find(reg);
            if (found != read_of.end() && at != found->second + 1U) {
                refused.insert(reg);
            }
        }
        const bool indexed = inst.op == KOp::generic || inst.op == KOp::file
            || inst.op == KOp::string_report || inst.op == KOp::vital_delay
            || inst.op == KOp::vital_check || inst.op == KOp::vital_memory
            || inst.op == KOp::host_attribute || inst.op == KOp::vhdl_assert
            || inst.op == KOp::shaped || inst.op == KOp::sva_tick || inst.op == KOp::suspend
            // (An operation-tier step reads its operation's registers.)
            || inst.op == KOp::step;
        if (indexed && inst.x < operations.size()) {
            complete_reads.clear();
            std::optional<RegisterId> one;
            complete_operation_registers(operations[inst.x], complete_reads, one);
            for (const auto reg : complete_reads) {
                const auto storage = inst.y + reg;
                if (read_of.contains(storage) || read_of.contains(reg)) {
                    refused.insert(read_of.contains(storage) ? storage : reg);
                }
            }
        }
    }
    const auto* outs = member.subprogram != no_slot
        ? &program_out_registers(member.subprogram) : nullptr;
    for (const auto& [reg, at] : read_of) {
        const auto& extract = body.code[at + 1U];
        if (refused.contains(reg) || entered[at + 1U] != 0U
            || (outs != nullptr && std::ranges::find(*outs, reg) != outs->end())) {
            continue;
        }
        const auto first = extract.offset / 64U;
        const auto last = (extract.offset + extract.width - 1U) / 64U;
        // The window's first chunk and count are 16-bit fields of imm_b: a
        // field further in (past 4 Mbit) or wider reads the whole element.
        if (first > 0xFFFFU || last - first + 1U > 0xFFFFU) {
            continue;
        }
        auto& read = body.code[at];
        read.imm_b |= (std::uint64_t { first } << dyn_read_window_shift)
            | (std::uint64_t { last - first + 1U } << (dyn_read_window_shift + 16U));
        ++windowed_reads_;
    }
}

void Interpreter::Impl::StaticKernel::elide_container_round_trips(
    const std::uint32_t member_index, CompiledBody& body)
{
    static const bool disabled = std::getenv("FSIM_STATIC_KERNEL_KEEP_ROUND_TRIPS") != nullptr;
    if (disabled || debug_points_) {
        return;
    }
    const std::scoped_lock lock { round_trip_mutex_ };
    const auto& member = members_[member_index];
    const auto& operations = std::as_const(member).operations();
    const auto size = static_cast<std::uint32_t>(body.code.size());
    // Behavioral VHDL code is one instruction per SimIR operation (origin
    // 0): a deopt resumes the reference evaluator at the same position.
    if (operations.size() < size) {
        return;
    }
    std::vector<std::uint32_t> use;
    std::optional<std::uint32_t> def;
    std::optional<std::uint32_t> also;
    std::vector<std::uint32_t> next;
    std::vector<WrittenRegister> written;
    // Containers a mem_bind rebinds hold no fixed storage.
    std::vector<std::uint8_t> rebound(containers_.size(), 0U);
    bool stepped = false;
    for (std::uint32_t at = 0U; at < size; ++at) {
        const auto& inst = body.code[at];
        if (inst.op == KOp::mem_bind && inst.d < rebound.size()) {
            rebound[inst.d] = 1U;
        }
        stepped = stepped || inst.op == KOp::step;
    }
    const auto plain_container = [&](const std::uint32_t container) {
        return container < containers_.size() && rebound[container] == 0U
            && containers_[container].count == 1U
            && containers_[container].element_planes != 4U
            && !containers_[container].type.associative;
    };
    // A single nine-valued element with its 'U' and weak masks (four
    // planes): a register equals it with its masks, so only a wide load
    // that gives the register the element's masks and a wide write-back
    // that stores the register's count.
    const auto four_plane_container = [&](const std::uint32_t container) {
        return container < containers_.size() && rebound[container] == 0U
            && containers_[container].count == 1U
            && containers_[container].element_planes == 4U
            && containers_[container].storage == StaticKernelContainerStorage::elements
            && !containers_[container].type.associative;
    };
    // A whole-element read of a single-element container into a register of
    // the element's width: afterwards the register equals the element.
    const auto element_read = [&](const std::uint32_t at) -> const ContainerRead* {
        const auto& inst = body.code[at];
        // (aux: the destination's masks, which a two-plane element clears.)
        if (inst.op != KOp::mem_read
            || (inst.imm_b & static_kernel_detail::mem_nine_valued) != 0U
            || !(plain_container(inst.x)
                || (four_plane_container(inst.x) && inst.sub == 1U && inst.aux != 0U))) {
            return nullptr;
        }
        const auto* read = operation_get_if<ContainerRead>(&operations[at]);
        if (read == nullptr || read->string_index
            || read->destination >= body.register_widths.size()
            || body.register_widths[read->destination]
                != containers_[inst.x].type.element_width) {
            return nullptr;
        }
        return read;
    };
    const auto element_write = [&](const std::uint32_t at) {
        const auto& inst = body.code[at];
        if (inst.op != KOp::mem_write || inst.aux != 0U || (inst.flags & flag_nba) != 0U
            || (inst.imm_b & static_kernel_detail::mem_nine_valued) != 0U
            || !(plain_container(inst.d)
                || (four_plane_container(inst.d) && inst.sub == 1U
                    && (inst.imm_b & 1U) != 0U))) {
            return false;
        }
        const auto* stored = operation_get_if<ContainerWrite>(&operations[at]);
        return stored != nullptr && !stored->string_index && !stored->associative_default
            && stored->source < body.register_widths.size()
            && body.register_widths[stored->source]
                == containers_[inst.d].type.element_width;
    };
    // The kernel containers instruction `inst` may read or write (listed);
    // false: any. (Not a call or return: their regions below.)
    std::vector<std::uint32_t> listed;
    const auto containers_of = [&](const KInst& inst) -> bool {
        listed.clear();
        switch (inst.op) {
        case KOp::mem_read:
            listed.push_back(inst.x);
            return true;
        case KOp::mem_write:
        case KOp::mem_bind:
            listed.push_back(inst.d);
            return true;
        case KOp::mem_copy:
            listed.push_back(inst.d);
            listed.push_back(inst.x);
            return true;
        case KOp::dyn:
        case KOp::shaped:
            listed.push_back(inst.aux);
            listed.push_back(inst.z);
            return true;
        case KOp::str:
            // The member's string file only (StrOp: no element operation).
            listed.push_back(inst.aux);
            return true;
        case KOp::generic: {
            if (inst.x >= operations.size()) {
                return false;
            }
            const auto& operation = operations[inst.x];
            if (const auto* invoke = operation_get_if<InvokeSubprogram>(&operation)) {
                const auto callee = invocation_callee(member_index, inst.x, *invoke);
                if (callee >= members_.size()) {
                    return false;
                }
                const auto& reach = member_touched_containers(callee);
                if (!reach) {
                    return false;
                }
                listed = *reach;
                return true;
            }
            bool known = true;
            static_kernel_for_each_container_register(operation,
                [&](const ContainerRegisterId id) {
                    if (id >= member.container_registers.size()) {
                        known = false;
                    } else {
                        listed.push_back(member.container_registers[id]);
                    }
                });
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, ReadContainerObject>
                    || std::is_same_v<T, WriteContainerObject>) {
                    const auto object = member_object(member, op.object);
                    if (object == std::numeric_limits<ContainerObjectId>::max()) {
                        known = false;
                    } else if (object < container_of_object_.size()) {
                        listed.push_back(container_of_object_[object]);
                    }
                }
            }, operation);
            return known;
        }
        // Register and signal instructions: no container.
        case KOp::nop: case KOp::constant: case KOp::copy: case KOp::load_slot:
        case KOp::load_host: case KOp::binary: case KOp::reduce: case KOp::unary_not:
        case KOp::logical_not: case KOp::logical_binary: case KOp::shift:
        case KOp::extract: case KOp::insert: case KOp::concat: case KOp::conditional:
        case KOp::two_state: case KOp::dynamic_extract: case KOp::dynamic_part_select:
        case KOp::dynamic_insert: case KOp::dynamic_part_insert: case KOp::jump:
        case KOp::branch: case KOp::store_slot: case KOp::store_slot_nba:
        case KOp::store_slot_dynamic: case KOp::store_slot_part: case KOp::store_host:
        case KOp::mark: case KOp::load_slot9: case KOp::store_vhdl:
        case KOp::integer_binary: case KOp::integer_unary: case KOp::integer_check:
        case KOp::assert_check: case KOp::wide_move: case KOp::wide_load:
        case KOp::wide_copy: case KOp::wide_const: case KOp::wide_concat:
        case KOp::wide_store: case KOp::wide_part_insert: case KOp::wide_alu:
        case KOp::scalar: case KOp::vhdl_assert: case KOp::frame_push:
        // A report's message and severity registers (its text goes out).
        case KOp::string_report:
            return true;
        default:
            return false;
        }
    };
    // Instructions that run their SimIR operation's registers (kinst_flow:
    // generic and the dedicated ones), whose generic bridge also reads and
    // writes reference container registers (complete_operation_registers).
    const auto operation_indexed = [](const KInst& inst) {
        switch (inst.op) {
        case KOp::generic: case KOp::file: case KOp::string_report:
        case KOp::vital_delay: case KOp::vital_check: case KOp::vital_memory:
        case KOp::host_attribute: case KOp::vhdl_assert: case KOp::shaped:
        case KOp::sva_tick:
            return true;
        default:
            return false;
        }
    };
    std::vector<RegisterId> complete_reads;
    // The registers instruction `inst` writes (storage indices).
    std::vector<std::uint32_t> defined;
    const auto named = [&](const std::uint32_t reg) {
        return reg < body.wide_base.size() && body.wide_base[reg] != 0U
            ? body.wide_base[reg] & ~wide_unknown_flag : reg;
    };
    const auto defines = [&](const KInst& inst, const std::uint32_t at) {
        defined.clear();
        kinst_flow(inst, at, body, operations, member.body_end, use, def, also, next);
        if (def) {
            defined.push_back(*def);
        }
        if (also) {
            defined.push_back(*also);
        }
        if (operation_indexed(inst) && inst.x < operations.size()) {
            written.clear();
            operation_written_registers(operations[inst.x], written);
            for (const auto& item : written) {
                defined.push_back(named(inst.y + item.reg));
            }
            visit_operation([&](const auto& op) {
                std::optional<RegisterId> one;
                generic_registers_of(op, complete_reads, one, written);
            }, operations[inst.x]);
            for (const auto& item : written) {
                defined.push_back(named(inst.y + item.reg));
            }
        }
    };
    // H5-E: the part inserts into a register that is its container's element
    // in place (below): by instruction, the register and the container. Such
    // an insert writes the element as well, so the register still equals it,
    // and no other register loaded from it does.
    std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> insert_keeps;
    // A body-internal callable from its entry to its returns (nested calls
    // included): the containers it reaches and the registers it writes.
    struct Region {
        bool known { true };
        std::vector<std::uint32_t> containers;
        std::vector<std::uint32_t> written;
    };
    std::unordered_map<std::uint32_t, Region> regions;
    std::unordered_set<std::uint32_t> walking;
    const auto region = [&](const auto& self, const std::uint32_t entry) -> const Region& {
        if (const auto found = regions.find(entry); found != regions.end()) {
            return found->second;
        }
        Region result;
        if (!walking.insert(entry).second) {
            result.known = false;
            return regions.emplace(entry, std::move(result)).first->second;
        }
        std::vector<std::uint32_t> pending { entry };
        std::unordered_set<std::uint32_t> seen;
        while (!pending.empty() && result.known) {
            const auto at = pending.back();
            pending.pop_back();
            if (at >= size || !seen.insert(at).second) {
                continue;
            }
            const auto& inst = body.code[at];
            if (inst.op == KOp::ret) {
                continue;
            }
            if (inst.op == KOp::call) {
                const auto& inner = self(self, std::min(inst.d, size));
                if (!inner.known) {
                    result.known = false;
                    break;
                }
                result.containers.insert(result.containers.end(),
                    inner.containers.begin(), inner.containers.end());
                result.written.insert(result.written.end(),
                    inner.written.begin(), inner.written.end());
                pending.push_back(static_cast<std::uint32_t>(inst.imm_a));
                continue;
            }
            if (!containers_of(inst)) {
                result.known = false;
                break;
            }
            result.containers.insert(result.containers.end(), listed.begin(), listed.end());
            // (An in-place part insert writes its register's container.)
            if (const auto keep = insert_keeps.find(at); keep != insert_keeps.end()) {
                result.containers.push_back(keep->second.second);
            }
            defines(inst, at);
            result.written.insert(result.written.end(), defined.begin(), defined.end());
            pending.insert(pending.end(), next.begin(), next.end());
        }
        walking.erase(entry);
        std::ranges::sort(result.containers);
        result.containers.erase(std::unique(result.containers.begin(), result.containers.end()),
            result.containers.end());
        std::ranges::sort(result.written);
        result.written.erase(std::unique(result.written.begin(), result.written.end()),
            result.written.end());
        return regions.insert_or_assign(entry, std::move(result)).first->second;
    };
    // Forward: the (container, register, index register) triples known
    // equal (the register holds the container's one element), met by
    // intersection. A triple comes only from a read: a write converts its
    // value (two-state storage, a register's 'U' marks), a read does not.
    struct Equal {
        std::uint32_t container;
        std::uint32_t value;
        std::uint32_t index;
        auto operator<=>(const Equal&) const = default;
    };
    using State = std::vector<Equal>;
    std::vector<std::optional<State>> in(size);
    std::vector<std::uint32_t> work;
    const auto seed = [&](const std::uint32_t at) {
        if (at < size && !in[at]) {
            in[at] = State { };
            work.push_back(at);
        }
    };
    const auto merge = [&](const std::uint32_t at, const State& state) {
        if (at >= size) {
            return;
        }
        if (!in[at]) {
            in[at] = state;
            work.push_back(at);
            return;
        }
        State meet;
        std::ranges::set_intersection(*in[at], state, std::back_inserter(meet));
        if (meet.size() != in[at]->size()) {
            in[at] = std::move(meet);
            work.push_back(at);
        }
    };
    const auto kill_registers = [](State& state, const std::vector<std::uint32_t>& regs) {
        std::erase_if(state, [&](const Equal& equal) {
            return std::ranges::find(regs, equal.value) != regs.end()
                || std::ranges::find(regs, equal.index) != regs.end();
        });
    };
    // The state after instruction `at` and its successors; `redundant` says
    // the instruction changes nothing under `state`.
    const auto transfer = [&](const std::uint32_t at, State state, bool& redundant) {
        redundant = false;
        const auto& inst = body.code[at];
        next.clear();
        if (inst.op == KOp::ret) {
            return state;
        }
        if (const auto keep = insert_keeps.find(at); keep != insert_keeps.end()) {
            const auto [reg, container] = keep->second;
            const auto held = std::ranges::find_if(state, [&](const Equal& equal) {
                return equal.value == reg && equal.container == container;
            });
            if (held != state.end()) {
                std::erase_if(state, [&](const Equal& equal) {
                    return equal.container == container && equal.value != reg;
                });
                kinst_flow(inst, at, body, operations, member.body_end, use, def, also, next);
                return state;
            }
        }
        if (inst.op == KOp::call) {
            const auto& inner = region(region, std::min(inst.d, size));
            if (!inner.known) {
                state.clear();
            } else {
                std::erase_if(state, [&](const Equal& equal) {
                    return std::ranges::binary_search(inner.containers, equal.container)
                        || std::ranges::binary_search(inner.written, equal.value)
                        || std::ranges::binary_search(inner.written, equal.index);
                });
            }
            next.assign(1U, static_cast<std::uint32_t>(inst.imm_a));
            return state;
        }
        if (element_read(at) != nullptr) {
            const Equal equal { inst.x, inst.d, inst.y };
            redundant = std::ranges::binary_search(state, equal);
            if (!redundant) {
                defines(inst, at);
                kill_registers(state, defined);
                state.insert(std::ranges::lower_bound(state, equal), equal);
            } else {
                kinst_flow(inst, at, body, operations, member.body_end, use, def, also, next);
            }
            return state;
        }
        if (element_write(at)) {
            redundant = std::ranges::binary_search(state, Equal { inst.d, inst.x, inst.y });
            if (!redundant) {
                std::erase_if(state, [&](const Equal& equal) { return equal.container == inst.d; });
            }
            kinst_flow(inst, at, body, operations, member.body_end, use, def, also, next);
            return state;
        }
        // A STOP or FINISH in a program (IEEE 1076-2008 16.5): reached, it
        // deoptimizes there (Q-H4-OWNER-3), and the reference evaluator
        // continues on registers the hand-over gave their elements; not
        // reached, nothing else ran. A run-time check's halt ends the
        // activation and its thread: nothing after it runs.
        const auto* halt = inst.op == KOp::suspend && inst.x < operations.size()
            ? operation_get_if<Halt>(&operations[inst.x]) : nullptr;
        if ((halt != nullptr && !halt->program_exit)
            || (inst.op == KOp::suspend && member.subprogram != no_slot
                && inst.x < operations.size()
                && (operation_holds<Pause>(operations[inst.x])
                    || operation_holds<Stop>(operations[inst.x])))) {
            defines(inst, at);
            kill_registers(state, defined);
            return state;
        }
        // In a program, an invocation that is a boundary only because the
        // program it runs may reach a STOP (it never waits): as any
        // invocation, the containers it touches; reached, the STOP
        // deoptimizes (above).
        if (const auto* invoke = inst.op == KOp::suspend && member.subprogram != no_slot
                    && inst.x < operations.size()
                ? operation_get_if<InvokeSubprogram>(&operations[inst.x]) : nullptr;
            invoke != nullptr && invoke->callee < subprogram_suspends_.size()
            && subprogram_suspends_[invoke->callee] == 0U) {
            const auto callee = invocation_callee(member_index, inst.x, *invoke);
            const auto* reach = callee < members_.size()
                ? &member_touched_containers(callee) : nullptr;
            if (reach == nullptr || !*reach) {
                state.clear();
            } else {
                std::erase_if(state, [&](const Equal& equal) {
                    return std::ranges::binary_search(**reach, equal.container);
                });
            }
            defines(inst, at);
            // (Its out copies write the invoker's registers.)
            for (const auto& copy : invoke->copies) {
                if (copy.out) {
                    defined.push_back(named(copy.caller));
                }
            }
            kill_registers(state, defined);
            return state;
        }
        if (inst.op == KOp::frame_pop || !containers_of(inst)) {
            state.clear();
        } else {
            std::erase_if(state, [&](const Equal& equal) {
                return std::ranges::find(listed, equal.container) != listed.end();
            });
        }
        defines(inst, at);
        kill_registers(state, defined);
        return state;
    };
    const auto solve = [&] {
        // (Region summaries depend on insert_keeps.)
        regions.clear();
        in.assign(size, std::nullopt);
        work.clear();
        seed(body.entry);
        for (const auto resume : body.resume_entries) {
            seed(resume);
        }
        for (std::uint32_t at = 0U; at < size; ++at) {
            if (body.code[at].op == KOp::call) {
                seed(std::min(body.code[at].d, size));
            }
        }
        while (!work.empty()) {
            const auto at = work.back();
            work.pop_back();
            bool redundant = false;
            auto out = transfer(at, *in[at], redundant);
            const auto successors = next;
            for (const auto target : successors) {
                merge(target, out);
            }
        }
    };
    solve();
    std::size_t elided = 0U;
    // H5-E: a wide register a protected method loads from its object's one
    // element and writes back to it (a private array of records), and that
    // otherwise only part selects read and part inserts into itself write
    // (or nothing else uses: a dead load, in a program too), is that element (IEEE 1076-2008 4.2.2.1, 5.6.2): where it equals the
    // element at each of them, the selects read the element in place
    // (mem_read sub 2), the inserts write it in place (mem_write sub 2), and
    // the loads and write-backs (whole copies of the element) go. A deopt
    // gives the register the element (elided_loads): wherever the reference
    // evaluator reads it, it equals the element.
    std::size_t placed_parts = 0U;
    // Of them, wide selects fused with the field extract after them.
    std::size_t fused_fields = 0U;
    // FSIM_STATIC_KERNEL_KEEP_ELEMENT_COPIES (diagnostic): no element in
    // place.
    static const bool keep_copies
        = std::getenv("FSIM_STATIC_KERNEL_KEEP_ELEMENT_COPIES") != nullptr;
    if (!keep_copies) {
        struct InPlace {
            std::uint32_t container { no_container };
            std::uint32_t index { no_slot };
            std::uint32_t index_width { };
            std::uint8_t index_flags { };
            std::vector<std::uint32_t> loads;
            std::vector<std::uint32_t> write_backs;
            std::vector<std::uint32_t> selects;
            std::vector<std::uint32_t> inserts;
        };
        std::unordered_map<std::uint32_t, InPlace> candidates;
        // By instruction: the register it references in its in-place role.
        std::unordered_map<std::uint32_t, std::uint32_t> role;
        bool frames = false;
        const auto wide_register = [&](const std::uint32_t reg) {
            return reg < body.register_widths.size() && body.register_widths[reg] > 64U;
        };
        // A part select's part: the field orientation (the source bits run
        // with the result's), whose generated read is one interval.
        const auto field_part = [&](const std::uint32_t part, const std::uint8_t flags,
                                    const std::uint32_t width) {
            if (part >= body.parts.size() || width == 0U
                || width > static_kernel_detail::mem_part_max_width) {
                return false;
            }
            const auto& selection = body.parts[part];
            const bool descending = (flags & flag_descending) != 0U;
            const auto lower = std::min(selection.left, selection.right);
            const auto upper = std::max(selection.left, selection.right);
            return (descending && selection.right == lower)
                || (!descending && selection.right == upper);
        };
        for (std::uint32_t at = 0U; at < size; ++at) {
            const auto& inst = body.code[at];
            frames = frames || inst.op == KOp::frame_push || inst.op == KOp::frame_pop;
            // (A register with 'U' and weak masks holds none while it equals
            // a two-plane element: a load clears them, and an in-place
            // insert of a value with masks deoptimizes.)
            if (element_read(at) != nullptr && inst.sub == 1U) {
                auto& entry = candidates[inst.d];
                entry.loads.push_back(at);
                role.emplace(at, inst.d);
            } else if (element_write(at) && inst.sub == 1U) {
                candidates[inst.x].write_backs.push_back(at);
                role.emplace(at, inst.x);
            } else if (inst.op == KOp::wide_alu
                && inst.offset == static_cast<std::uint32_t>(WideFamily::dynamic_part_select)
                && (inst.aux & (wide_alu_wide << 1U)) != 0U
                && field_part(static_cast<std::uint32_t>(inst.imm_b), inst.flags, inst.width)) {
                candidates[inst.x].selects.push_back(at);
                role.emplace(at, inst.x);
            } else if (inst.op == KOp::dynamic_part_select && inst.sub == 3U
                && field_part(inst.aux, inst.flags, inst.width)) {
                candidates[inst.x].selects.push_back(at);
                role.emplace(at, inst.x);
            } else if (inst.op == KOp::wide_part_insert && inst.d == inst.x
                && inst.y < body.register_widths.size()
                && body.register_widths[inst.y] != 0U
                && (inst.sub == 1U || body.register_widths[inst.y] <= 64U)
                && inst.aux < body.parts.size()) {
                candidates[inst.d].inserts.push_back(at);
                role.emplace(at, inst.d);
            }
        }
        // Any other reference (an operation's step included) keeps the
        // register's copies.
        // (By register: the first other instruction that references it.)
        std::unordered_map<std::uint32_t, std::uint32_t> refused;
        for (std::uint32_t at = 0U; at < size && !candidates.empty(); ++at) {
            const auto& inst = body.code[at];
            kinst_flow(inst, at, body, operations, member.body_end, use, def, also, next);
            const auto own = role.find(at);
            const auto check = [&](const std::uint32_t reg) {
                if (wide_register(reg) && candidates.contains(reg)
                    && (own == role.end() || own->second != reg)) {
                    refused.emplace(reg, at);
                }
            };
            for (const auto reg : use) {
                check(reg);
            }
            if (def) {
                check(*def);
            }
            if (also) {
                check(*also);
            }
            if ((operation_indexed(inst) || inst.op == KOp::suspend)
                && inst.x < operations.size()) {
                complete_reads.clear();
                std::optional<RegisterId> one;
                complete_operation_registers(operations[inst.x], complete_reads, one);
                for (const auto reg : complete_reads) {
                    check(named(inst.y + reg));
                }
                if (one) {
                    check(named(inst.y + *one));
                }
            }
        }
        // A program's out copies read its registers after it returns.
        const auto* outs = member.subprogram != no_slot
            ? &program_out_registers(member.subprogram) : nullptr;
        // The definitions of the loads' index registers (one pass).
        std::unordered_map<std::uint32_t, std::vector<std::uint32_t>> index_definitions;
        for (const auto& [reg, candidate] : candidates) {
            for (const auto at : candidate.loads) {
                index_definitions.try_emplace(body.code[at].y);
            }
        }
        for (std::uint32_t at = 0U; at < size && !index_definitions.empty(); ++at) {
            defines(body.code[at], at);
            for (const auto reg : defined) {
                if (const auto found = index_definitions.find(reg);
                    found != index_definitions.end()) {
                    found->second.push_back(at);
                }
            }
        }
        // Every definition of index register `reg` is the constant `valid`.
        const auto constant_index = [&](const std::uint32_t reg, const std::int64_t valid,
                                        const std::uint32_t width) {
            const auto found = index_definitions.find(reg);
            if (found == index_definitions.end() || found->second.empty()) {
                return false;
            }
            return std::ranges::all_of(found->second, [&](const std::uint32_t at) {
                const auto& inst = body.code[at];
                return inst.op == KOp::constant && inst.d == reg && inst.imm_b == 0U
                    && width != 0U && width <= 64U
                    && kw::sign_extend(inst.imm_a, width) == valid;
            });
        };
        // FSIM_PROFILE_KERNEL: each register with a part select or insert
        // that keeps its copies, and why.
        static const bool profile = std::getenv("FSIM_PROFILE_KERNEL") != nullptr;
        const auto refuse = [&](const std::uint32_t reg, const InPlace& candidate,
                                const char* why) {
            if (profile && candidate.selects.size() + candidate.inserts.size() != 0U) {
                const auto other = refused.find(reg);
                std::cerr << "fsim-kernel: in-place refused=" << why << " member="
                          << member_index << " register=" << reg
                          << " width=" << body.register_widths[reg]
                          << " other_op="
                          << (other != refused.end()
                                     ? static_cast<int>(body.code[other->second].op) : -1)
                          << " other_sub="
                          << (other != refused.end()
                                     ? static_cast<int>(body.code[other->second].sub) : -1)
                          << " loads=" << candidate.loads.size()
                          << " write_backs=" << candidate.write_backs.size()
                          << " selects=" << candidate.selects.size()
                          << " inserts=" << candidate.inserts.size() << '\n';
            }
        };
        for (auto entry = candidates.begin(); entry != candidates.end();) {
            const auto reg = entry->first;
            auto& candidate = entry->second;
            const char* why = stepped ? "stepped"
                : frames ? "frames"
                : refused.contains(reg) ? "other_use"
                : candidate.loads.empty() ? "no_load"
                : outs != nullptr && std::ranges::find(*outs, reg) != outs->end() ? "out_copy"
                : nullptr;
            bool keep = why == nullptr;
            for (const auto at : candidate.loads) {
                const auto& inst = body.code[at];
                if (candidate.container == no_container) {
                    candidate.container = inst.x;
                    candidate.index = inst.y;
                    candidate.index_width = inst.width;
                    candidate.index_flags = inst.flags;
                }
                keep = keep && inst.x == candidate.container && inst.y == candidate.index;
            }
            for (const auto at : candidate.write_backs) {
                const auto& inst = body.code[at];
                keep = keep && inst.d == candidate.container && inst.y == candidate.index;
            }
            if (keep) {
                const auto& container = containers_[candidate.container];
                if (container.storage != StaticKernelContainerStorage::elements
                    || (container.element_planes != 2U && container.element_planes != 4U)) {
                    why = "storage";
                } else if (container.type.two_state
                    && std::ranges::any_of(candidate.inserts, [&](const std::uint32_t at) {
                           return body.code[at].sub == 1U;
                       })) {
                    // A wide insert into a two-state array converts X and
                    // Z: the reference's (emit_mem_part_write_wide).
                    why = "two_state_wide";
                } else if (!constant_index(candidate.index,
                               (candidate.index_flags & flag_linear) != 0U
                                   ? 0 : container.type.index_left,
                               candidate.index_width)) {
                    why = "index";
                }
                keep = why == nullptr;
            } else if (why == nullptr) {
                why = "containers";
            }
            if (!keep) {
                refuse(reg, candidate, why);
            }
            entry = keep ? std::next(entry) : candidates.erase(entry);
        }
        // Each select, insert and write-back must see the register equal to
        // the element; the inserts that keep it so are assumed, so a
        // register refused here is taken out and the rest checked again.
        while (!candidates.empty()) {
            std::unordered_map<std::uint32_t, std::pair<std::uint32_t, std::uint32_t>> keeps;
            for (const auto& [reg, candidate] : candidates) {
                for (const auto at : candidate.inserts) {
                    keeps.emplace(at, std::pair { reg, candidate.container });
                }
            }
            // (The states solved without assumptions serve while none is
            // made.)
            if (keeps != insert_keeps) {
                insert_keeps = std::move(keeps);
                solve();
            }
            const auto equal_at = [&](const std::uint32_t at, const std::uint32_t reg,
                                      const InPlace& candidate) {
                return !in[at]
                    || std::ranges::binary_search(*in[at],
                        Equal { candidate.container, reg, candidate.index });
            };
            bool dropped = false;
            for (auto entry = candidates.begin(); entry != candidates.end();) {
                const auto reg = entry->first;
                const auto& candidate = entry->second;
                bool keep = true;
                for (const auto* list : { &candidate.selects, &candidate.inserts,
                         &candidate.write_backs }) {
                    for (const auto at : *list) {
                        keep = keep && equal_at(at, reg, candidate);
                    }
                }
                if (!keep) {
                    refuse(reg, candidate, "equality");
                    dropped = true;
                    entry = candidates.erase(entry);
                } else {
                    ++entry;
                }
            }
            if (!dropped) {
                break;
            }
        }
        if (candidates.empty() && !insert_keeps.empty()) {
            insert_keeps.clear();
            solve();
        }
        // Fused field reads (closure audit item 1(c)): a wide in-place
        // select whose result only the next instruction reads, a narrow
        // field extract, reads the field straight from the element. The
        // select's result register is then never written; nothing reads it
        // but the extract, and nothing enters at the extract (no jump,
        // resume or call return lands there), so a deopt at the select
        // resumes the reference evaluator at the select, which runs both.
        // (By instruction: 1, an instruction other than its predecessor's
        // fall-through enters it. By register: its references.)
        std::vector<std::uint8_t> entered;
        std::unordered_map<std::uint32_t, std::uint32_t> references;
        const bool fusing = !debug_points_ && !stepped && !frames
            && std::ranges::any_of(candidates, [&](const auto& entry) {
                   return std::ranges::any_of(entry.second.selects, [&](const auto at) {
                       return body.code[at].op == KOp::wide_alu;
                   });
               });
        if (fusing) {
            entered.assign(size + 1U, 0U);
            const auto enter = [&](const std::uint32_t at) {
                entered[std::min(at, size)] = 1U;
            };
            enter(body.entry);
            for (const auto resume : body.resume_entries) {
                enter(resume);
            }
            for (std::uint32_t at = 0U; at < size; ++at) {
                const auto& inst = body.code[at];
                if (inst.op == KOp::call) {
                    enter(inst.d);
                }
                kinst_flow(inst, at, body, operations, member.body_end, use, def, also, next);
                for (const auto target : next) {
                    if (target != at + 1U) {
                        enter(target);
                    }
                }
                const auto count = [&](const std::uint32_t reg) { ++references[reg]; };
                for (const auto reg : use) {
                    count(reg);
                }
                if (def) {
                    count(*def);
                }
                if (also) {
                    count(*also);
                }
                if ((operation_indexed(inst) || inst.op == KOp::suspend)
                    && inst.x < operations.size()) {
                    complete_reads.clear();
                    std::optional<RegisterId> one;
                    complete_operation_registers(operations[inst.x], complete_reads, one);
                    for (const auto reg : complete_reads) {
                        count(named(inst.y + reg));
                    }
                    if (one) {
                        count(named(inst.y + *one));
                    }
                }
            }
        }
        // The extract instruction `at + 1` fused into the wide select `at`
        // (KOp::extract sub 3 of the select's result, a field of at most 64
        // bits), or none.
        const auto fused_extract = [&](const std::uint32_t at) -> const KInst* {
            const auto& select = body.code[at];
            if (!fusing || select.op != KOp::wide_alu || at + 1U >= size
                || entered[at + 1U] != 0U) {
                return nullptr;
            }
            const auto& extract = body.code[at + 1U];
            if (extract.op != KOp::extract || extract.sub != 3U || extract.x != select.d
                || extract.d == select.d || extract.width == 0U || extract.width > 64U
                || extract.offset > select.width
                || extract.width > select.width - extract.offset
                // (imm_b: the source's chunks.)
                || static_cast<std::uint32_t>(extract.imm_b) != wide_chunks(select.width)
                || extract.d >= body.register_widths.size()
                || body.register_widths[extract.d] != extract.width) {
                return nullptr;
            }
            // Only the select writes its result and only the extract reads it.
            const auto found = references.find(select.d);
            if (found == references.end() || found->second != 2U
                || (outs != nullptr && std::ranges::find(*outs, select.d) != outs->end())) {
                return nullptr;
            }
            return &extract;
        };
        for (const auto& [reg, candidate] : candidates) {
            const auto element_width = static_cast<std::uint32_t>(
                containers_[candidate.container].type.element_width);
            const auto four_planes = containers_[candidate.container].element_planes == 4U
                ? static_kernel_detail::mem_part_four_planes : 0U;
            for (const auto at : candidate.loads) {
                const auto* load = element_read(at);
                body.elided_loads.emplace_back(load->destination, candidate.container);
                body.code[at].op = KOp::nop;
                ++placed_parts;
            }
            for (const auto at : candidate.selects) {
                auto& inst = body.code[at];
                KInst read;
                read.op = KOp::mem_read;
                read.sub = 2U;
                read.d = inst.d;
                read.x = candidate.container;
                read.y = candidate.index;
                read.width = candidate.index_width;
                read.flags = candidate.index_flags;
                read.imm_a = element_width;
                read.offset = inst.width;
                const auto flags = inst.flags;
                std::uint64_t bits = ((flags & flag_increasing) != 0U
                                             ? static_kernel_detail::mem_part_increasing : 0U)
                    | ((flags & flag_descending) != 0U ? static_kernel_detail::mem_part_descending
                                                       : 0U)
                    | ((flags & flag_two_state) != 0U ? static_kernel_detail::mem_part_two_state
                                                      : 0U);
                if (const auto* extract = fused_extract(at)) {
                    // The field alone: the part's index range moved so that
                    // result bit j is the select's bit F + j (F the field's
                    // offset). dynamic_part_select_value's result bit i
                    // names the index R + i (descending) or R - i, R the
                    // base plus c(width); with the bounds shifted by s, the
                    // field's bit j names the select's index for bit F + j:
                    // s = c(W) - c(P) - F (descending), c(W) - c(P) + F.
                    const bool increasing = (flags & flag_increasing) != 0U;
                    const bool descending = (flags & flag_descending) != 0U;
                    const auto corner = [&](const std::uint32_t width) -> std::int64_t {
                        const auto edge = static_cast<std::int64_t>(width) - 1;
                        return increasing ? (descending ? 0 : edge) : (descending ? -edge : 0);
                    };
                    const auto field = static_cast<std::int64_t>(extract->offset);
                    const auto shift = corner(extract->width) - corner(inst.width)
                        + (descending ? -field : field);
                    auto part = body.parts[static_cast<std::size_t>(inst.imm_b)];
                    part.left += shift;
                    part.right += shift;
                    part.width = extract->width;
                    read.d = extract->d;
                    read.offset = extract->width;
                    read.z = inst.y;
                    read.aux = static_cast<std::uint32_t>(body.parts.size()) + 1U;
                    body.parts.push_back(part);
                    body.code[at + 1U] = KInst { };
                    body.code[at + 1U].op = KOp::nop;
                    ++fused_fields;
                } else if (inst.op == KOp::wide_alu) {
                    // A wide result (d its chunks, with masks the read
                    // clears).
                    read.z = inst.y;
                    read.aux = static_cast<std::uint32_t>(inst.imm_b) + 1U;
                    bits |= static_kernel_detail::mem_part_wide_destination;
                    if ((inst.aux & wide_alu_masks) != 0U) {
                        bits |= static_kernel_detail::mem_part_destination_masks;
                    }
                } else {
                    read.z = inst.y;
                    read.aux = inst.aux + 1U;
                }
                read.imm_b = bits | four_planes;
                inst = read;
                ++placed_parts;
            }
            for (const auto at : candidate.inserts) {
                auto& inst = body.code[at];
                KInst write;
                write.op = KOp::mem_write;
                write.sub = 2U;
                write.d = candidate.container;
                write.x = inst.y;
                write.y = candidate.index;
                write.z = inst.z;
                write.aux = inst.aux + 1U;
                write.width = body.register_widths[inst.y];
                write.offset = candidate.index_width;
                write.flags = candidate.index_flags;
                write.imm_a = element_width;
                // A register with masks: a source with 'U' or weak elements
                // deoptimizes.
                // Bit 0: the source has masks (a narrow register's tracked
                // ones, a wide one's chunks).
                write.imm_b = ((inst.sub == 1U ? (inst.imm_b & 1U) != 0U : inst.imm_a != 0U)
                                      ? 1U : 0U)
                    | four_planes;
                inst = write;
                ++placed_parts;
            }
        }
    }
    in_place_parts_ += placed_parts;
    fused_field_reads_ += fused_fields;
    std::vector<std::uint32_t> elided_writes;
    for (std::uint32_t at = 0U; at < size; ++at) {
        if (!in[at]) {
            continue;
        }
        bool redundant = false;
        (void)transfer(at, *in[at], redundant);
        if (redundant) {
            if (body.code[at].op == KOp::mem_write) {
                elided_writes.push_back(at);
            }
            body.code[at].op = KOp::nop;
            ++elided;
        }
    }
    // A load no instruction reads any more: a deopt has the reference
    // evaluator, which still runs it and the write-backs, take the element
    // (handle_deopt, CompiledBody::elided_loads). (A body with operation-tier
    // steps reads registers apart from kinst_flow: kept.)
    // (A program's registers are also its caller's: results and out
    // formals the activation hands back, collect_activation_results.)
    if (!stepped && member.subprogram == no_slot) {
        std::vector<std::uint8_t> read(std::max<std::size_t>(body.register_widths.size(), body.registers.size()) + 1U, 0U);
        for (std::uint32_t at = 0U; at < size; ++at) {
            const auto& inst = body.code[at];
            kinst_flow(inst, at, body, operations, member.body_end, use, def, also, next);
            for (const auto reg : use) {
                if (reg < read.size()) {
                    read[reg] = 1U;
                }
            }
            // (A suspension's boundary reads its operation's registers too:
            // a wait's delay, a suspending program's actuals, a STOP's
            // status; behavioral_boundary_op, invoke_boundary.)
            if ((operation_indexed(inst) || inst.op == KOp::suspend)
                && inst.x < operations.size()) {
                complete_reads.clear();
                std::optional<RegisterId> one;
                complete_operation_registers(operations[inst.x], complete_reads, one);
                for (const auto reg : complete_reads) {
                    const auto storage = named(inst.y + reg);
                    if (storage < read.size()) {
                        read[storage] = 1U;
                    }
                }
            }
        }
        for (std::uint32_t at = 0U; at < size; ++at) {
            const auto* load = element_read(at);
            if (load == nullptr || !in[at]) {
                continue;
            }
            const auto& inst = body.code[at];
            if (inst.d < read.size() && read[inst.d] == 0U) {
                body.elided_loads.emplace_back(load->destination, inst.x);
                body.code[at].op = KOp::nop;
                ++elided;
            }
        }
    }
    // FSIM_STATIC_KERNEL_TEST_DEOPT (a test hook): where loads were
    // elided, each elided write-back deoptimizes the bytecode tier, so the
    // reference evaluator runs it on the registers the hand-over refreshed
    // (sync_behavioral_registers, handle_deopt).
    static const bool test_deopt = std::getenv("FSIM_STATIC_KERNEL_TEST_DEOPT") != nullptr;
    if (test_deopt && !body.elided_loads.empty()) {
        for (const auto at : elided_writes) {
            body.code[at].aux = static_kernel_detail::test_deopt_marker;
        }
    }
    elided_round_trips_ += elided;
}

void Interpreter::Impl::StaticKernel::compile_members()
{
    std::map<std::string, std::size_t> failures;
    not_compiled_reason_.assign(members_.size(), nullptr);
    // The block table of the concurrent assertion directives (KOp::sva_tick,
    // sva_outcome): laid out before any member compiles.
    plan_sva_table();
    // Decided before any member compiles (and before the commit reads it).
    (void)design_may_hold_weak();
    const char* dump = std::getenv("FSIM_KERNEL_DUMP");
    std::size_t dumped = 0U;
    // Whether shared subprogram program `id`, or one it invokes, writes a
    // signal's storage, a design object or a file (verify only). 1: being
    // visited, 2: no, 3: yes.
    std::vector<std::uint8_t> program_writes(impl_.subprograms.size(), 0U);
    const auto subprogram_writes_of = [&](const auto& self,
                                          const SubprogramId id) -> bool {
        if (id >= program_writes.size() || !impl_.subprograms[id]) {
            return false;
        }
        if (program_writes[id] != 0U) {
            return program_writes[id] == 3U;
        }
        program_writes[id] = 1U;
        const auto& operations = impl_.subprograms[id]->operations;
        bool writes = false;
        Operation scratch;
        for (std::size_t at = 0U; at < operations.size() && !writes; ++at) {
            const auto& operation = operations.expanded_ref(at, scratch);
            // (A file operation: its effect is the host's.)
            writes = static_kernel_file_operation(operation)
                || visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                    return self(self, op.callee);
                } else if constexpr (std::is_same_v<T, WriteContainerObject>
                    || std::is_same_v<T, WriteContainerObjectElement>
                    || std::is_same_v<T, WriteContainerObjectString>
                    || std::is_same_v<T, WriteStringObject>
                    || std::is_same_v<T, WaitFor>
                    || std::is_same_v<T, WaitForever>
                    || std::is_same_v<T, WaitOn>
                    || std::is_same_v<T, Pause>
                    || std::is_same_v<T, Stop>) {
                    // A design object the replay would not redo, or a
                    // suspension inside the activation.
                    return true;
                } else if constexpr (operation_group_contains_v<T, SignalOperationGroup>) {
                    return !std::is_same_v<T, ReadSignal>
                        && !std::is_same_v<T, SignalEvent>
                        && !std::is_same_v<T, SignalLastValue>
                        && !std::is_same_v<T, SignalLastEvent>
                        && !std::is_same_v<T, SignalActive>
                        && !std::is_same_v<T, SignalLastActive>
                        && !std::is_same_v<T, ReadSimulationTime>;
                } else {
                    return false;
                }
            }, operation);
        }
        program_writes[id] = writes ? 3U : 2U;
        return writes;
    };
    const auto subprogram_writes = [&](const SubprogramId id) {
        return subprogram_writes_of(subprogram_writes_of, id);
    };
    // Diagnostics: compile only members whose name contains
    // FSIM_KERNEL_COMPILE_ONLY, or skip those containing
    // FSIM_KERNEL_COMPILE_SKIP.
    const char* only = std::getenv("FSIM_KERNEL_COMPILE_ONLY");
    const char* skip = std::getenv("FSIM_KERNEL_COMPILE_SKIP");
    const char* specialize_text = std::getenv("FSIM_STATIC_KERNEL_SPECIALIZE");
    const bool specialize = specialize_text == nullptr
        || std::string_view { specialize_text } != "0";
    // Members that run once (constant drivers, mostly) are compiled like
    // the others: a compiled simulation runs no operation on the reference
    // evaluator. FSIM_STATIC_KERNEL_COMPILE_ONCE=0 runs them there instead.
    const char* compile_once_text = std::getenv("FSIM_STATIC_KERNEL_COMPILE_ONCE");
    const bool compile_once = compile_once_text == nullptr
        || std::string_view { compile_once_text } != "0";
    // Restored bodies, by member: (process, operation count, body).
    struct RestoredBody {
        bool present { };
        ProcessId process { };
        std::uint64_t operations { };
        std::optional<static_kernel_detail::CompiledBody> body;
    };
    std::vector<RestoredBody> restored_bodies;
    if (restored_bodies_ && restored_bodies_->starts_with(bodies_magic)) {
        BodyReader reader { restored_bodies_->substr(
            bodies_magic.size()) };
        std::vector<RestoredBody> entries(members_.size());
        std::uint64_t count { };
        bool valid = reader.get(count) && count <= members_.size();
        for (std::uint64_t entry = 0U; valid && entry < count; ++entry) {
            std::uint32_t index { };
            bool has_body { };
            RestoredBody scratch;
            valid = reader.get(index) && index < members_.size()
                && !entries[index].present && reader.get(scratch.process)
                && reader.get(scratch.operations) && reader.get(has_body);
            if (!valid) {
                break;
            }
            // Decoded in place; a corrupt stream discards every entry.
            auto& restored = entries[index];
            restored.process = scratch.process;
            restored.operations = scratch.operations;
            restored.present = true;
            if (has_body) {
                restored.body.emplace();
                valid = reader.body(*restored.body);
            }
        }
        if (valid && reader.done()) {
            restored_bodies = std::move(entries);
        }
    }
    std::uint64_t recorded_count = 0U;
    // compile_or_copy_body: the first compiled member of each stored body
    // (and specialization recipe).
    std::map<BodyShareKey, BodyTemplate> body_templates;
    std::unordered_map<ProcessId, StaticKernelSpecialization*> restored_by_process;
    if (restored_specializations_) {
        for (auto& entry : restored_specializations_->members) {
            restored_by_process.emplace(entry.process, &entry);
        }
    }
    // Program copies first: their packed in formals change their invoking
    // members' operations, specialized and compiled below (REPLAN R7 S5).
    std::vector<std::uint8_t> early_specialized;
    std::vector<std::uint32_t> early_size;
    if (specialize) {
        apply_packed_actuals(early_specialized, early_size);
    }
    // Each member's body record, joined in member order at the end.
    std::vector<std::string> recorded_entries;
    if (recorded_bodies_) {
        recorded_entries.resize(members_.size());
    }
    // FSIM_PROFILE_PHASES: the record's bytes by field.
    static const bool profile_record = std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    BodyWriter::FieldBytes recorded_fields;
    // A compiled member's bookkeeping, and a member that did not compile.
    const auto finish = [&](const std::uint32_t index, const bool holds_dynamic) {
        if (recorded_bodies_) {
            BodyWriter writer { recorded_entries[index] };
            if (profile_record) {
                writer.count_fields(&recorded_fields);
            }
            writer.put(index);
            writer.put(members_[index].process);
            writer.put(static_cast<std::uint64_t>(std::as_const(members_[index]).operations().size()));
            writer.put(members_[index].compiled.has_value());
            if (members_[index].compiled) {
                writer.body(*members_[index].compiled);
            }
            ++recorded_count;
        }
        if (holds_dynamic) {
            if (members_[index].compiled) {
                commit_dynamic_containers(index);
            } else {
                release_dynamic_containers(index);
            }
        }
        if (members_[index].compiled) {
            // compile() admits frames only when they are no-ops.
            members_[index].frames_elided = (members_[index].vhdl
                || members_[index].kind == StaticKernelMemberKind::behavioral)
                && members_[index].compiled->frame_stack_base == 0U;
            // Generic instructions read memories through the static
            // container-register bindings.
            for (std::size_t reg = 0U;
                 reg < members_[index].compiled->containers.size()
                 && reg < members_[index].container_registers.size(); ++reg) {
                members_[index].container_registers[reg]
                    = members_[index].compiled->containers[reg];
            }
            ++compiled_members_;
            if (dump != nullptr && dumped < 6U
                && index < profile_names_.size()
                && profile_names_[index].find(dump) != std::string::npos) {
                ++dumped;
                dump_compiled_member(index);
            }
        }
    };
    const auto fail = [&](const std::uint32_t index, const bool holds_dynamic,
                          const char* const reason) {
        if (holds_dynamic) {
            release_dynamic_containers(index);
        }
        not_compiled_reason_[index] = reason;
        if (failures[reason]++ == 0U && profile_) {
            profile_not_compiled_example(index, reason);
        }
    };
    // Parallel member compilation (Q-C4-4, review-1210/q-c4-4-parallel-
    // compile.md). The loop below decides, specializes and holds every
    // member in member order, as a serial build does, and compiles there
    // the members whose compile another member's reads depend on: the
    // drivers of programs (member_projects reads their operations),
    // resolvers, conversions and contextual programs. The other
    // members' compiles touch only their own member and kernel tables that
    // are fixed by then (or guarded, compile_shared_): they run after the
    // loop on the build's threads, then their results are committed in
    // member order. A shared stored body's template is still its first
    // member in member order whose compile qualifies; the bodies and
    // records are those a serial build makes.
    const bool parallel = dump == nullptr && support::ParallelJobsScope::jobs() > 1U;
    std::vector<std::uint8_t> drives;
    if (parallel) {
        drives.assign(members_.size(), 0U);
        for (const auto& member : members_) {
            if (member.driver != no_slot && member.driver < drives.size()) {
                drives[member.driver] = 1U;
            }
        }
    }
    struct Deferred {
        std::uint32_t index { };
        bool holds_dynamic { };
        bool shareable { };
        std::optional<BodyShareKey> key;
        bool follower { };
        bool template_ok { };
        bool done { };
        const char* failure { };
        std::string detail;
        BodyCopyTally tally;
    };
    std::vector<Deferred> deferred;
    // Deferred members by key, in member order (the first is the leader
    // unless the key's template was made before).
    std::map<BodyShareKey, std::vector<std::size_t>> deferred_groups;
    // (A program, added after the processes, compiles after its invoking
    // process, its driver, as in member order; its compile writes only its
    // own program_specializations_ entry besides its member.)
    const auto deferrable = [&](const std::uint32_t index) {
        const auto& member = members_[index];
        return member.contextual_representatives.empty()
            && (member.driver == no_slot || member.driver < index)
            && !member.resolver
            && !member.conversion && !member.binds_windows
            && drives[index] == 0U
            && (index >= member_pinned_.size() || member_pinned_[index] == 0U);
    };
    const auto compile_deferred = [&](Deferred& entry) {
        compile_failure_detail_.clear();
        try {
            entry.template_ok = compile_body(entry.index);
        } catch (const CompileFailure& failure) {
            entry.failure = failure.reason;
            entry.detail = compile_failure_detail_;
        }
    };
    const auto serial_deferred = [&](Deferred& entry) {
        compile_failure_detail_.clear();
        try {
            compile_or_copy_body(entry.index, entry.shareable, body_templates);
        } catch (const CompileFailure& failure) {
            entry.failure = failure.reason;
            entry.detail = compile_failure_detail_;
        }
    };
    // A member compiled in the loop whose key has deferred members: they
    // come first in member order, so they compile (or copy) now.
    const auto settle_group = [&](const BodyShareKey& key) {
        const auto found = deferred_groups.find(key);
        if (found == deferred_groups.end() || body_templates.contains(key)) {
            return;
        }
        for (const auto at : found->second) {
            auto& entry = deferred[at];
            serial_deferred(entry);
            entry.done = true;
            if (entry.failure != nullptr) {
                compile_failure_detail_ = entry.detail;
                fail(entry.index, entry.holds_dynamic, entry.failure);
            } else {
                finish(entry.index, entry.holds_dynamic);
            }
        }
        deferred_groups.erase(found);
    };
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        if (!compile_once && members_[index].kind == StaticKernelMemberKind::once) {
            not_compiled_reason_[index] = "once";
            continue;
        }
        // VHDL behavioral threads (IEEE 1076-2019 11.3) compile like
        // SystemVerilog ones; compile_once carries the design note that maps
        // each VHDL construct to the kernel's machinery. They are not
        // specialized (specialize_member leaves a behavioral member alone).
        // SystemVerilog members with nine-valued registers (a member reading
        // a VHDL-driven net) compile like VHDL ones: the words hold the
        // four-state value of each element and 'U' and weak masks follow
        // (track_unknowns below).
        // Per-thread callable contexts need the automatic frames the
        // compiled bodies elide: such a member runs on the operation tier.
        if (members_[index].thread_contexts) {
            not_compiled_reason_[index] = "thread_contexts";
            continue;
        }
        // So do per-thread register frames (Thread::isolated).
        if (members_[index].isolated_forks) {
            not_compiled_reason_[index] = "isolated_forks";
            continue;
        }
        // FSIM_STATIC_KERNEL_TEST_OPERATION_TIER (a test hook): VHDL
        // behavioral threads run on their operation tier, whose code a run
        // compiles after the kernel's templates (the warm manifest's late
        // entries: a later run links it without the generator).
        static const bool test_operation_tier
            = std::getenv("FSIM_STATIC_KERNEL_TEST_OPERATION_TIER") != nullptr;
        if (test_operation_tier && members_[index].vhdl
            && members_[index].kind == StaticKernelMemberKind::behavioral) {
            not_compiled_reason_[index] = "test_operation_tier";
            continue;
        }
        // A verify replay applies an invocation's recorded register results
        // (replay_generic_record), not the slot writes its program makes (a
        // VHDL shared variable's): such a member stays on the operation
        // tier under verify.
        if (verify_
            && std::ranges::any_of(std::as_const(members_[index]).operations(),
                [&](const Operation& operation) {
                    const auto* invoke = operation_get_if<InvokeSubprogram>(&operation);
                    return invoke != nullptr && subprogram_writes(invoke->callee);
                })) {
            not_compiled_reason_[index] = "verify:invoked_subprogram_writes";
            continue;
        }
        // Container registers the kernel holds run KOp::dyn; the others
        // stay reference-format and their operations run the reference's
        // (KOp::generic). A member whose container operations neither can
        // run stays on the operation tier.
        plan_reference_containers(members_[index]);
        if (const auto* const reason
            = dynamic_containers_reason(members_[index])) {
            not_compiled_reason_[index] = reason;
            if (failures[reason]++ == 0U && profile_) {
                compile_failure_detail_.clear();
                profile_not_compiled_example(index, reason);
            }
            continue;
        }
        // Assertion evaluators and region members compile like any other
        // behavioral member (IEEE 1800-2023 4.4.2, 16.14): a sampled value
        // read and a monitor step are effect calls into the assertion
        // services (KOp::generic of their kind; the monitor's state machine
        // and the sampled history are the host's), a move to a later region
        // is a suspension, and the surrounding body is native code.
        // A program's end (complete_program_member) runs on the operation
        // tier.
        if (members_[index].program_owner) {
            not_compiled_reason_[index] = "program";
            continue;
        }
        if (only != nullptr || skip != nullptr) {
            const auto name
                = impl_.processes.program_view(members_[index].process).name();
            if ((only != nullptr && name.find(only) == std::string::npos)
                || (skip != nullptr && name.find(skip) != std::string::npos)) {
                not_compiled_reason_[index] = "filtered";
                continue;
            }
        }
        bool specialized_here = false;
        if (specialize && members_[index].vhdl) {
            const auto specialize_start = std::chrono::steady_clock::now();
            auto& member = members_[index];
            const bool early = index < early_specialized.size()
                && early_specialized[index] != 0U;
            const auto original_size = early
                ? early_size[index]
                : static_cast<std::uint32_t>(std::as_const(member).operations().size());
            // (A specialized program's member shares its invoking
            // process's id and is specialized here every time.)
            const bool program_copy = member.program_specialization != no_slot;
            auto* restored = [&]() -> StaticKernelSpecialization* {
                if (program_copy) {
                    return nullptr;
                }
                const auto found = restored_by_process.find(member.process);
                return found != restored_by_process.end()
                        && found->second->original_size == original_size
                    ? found->second : nullptr;
            }();
            bool specialized = false;
            if (restored != nullptr) {
                // As specialize_member applies a recipe.
                specialized = restored->specialized;
                if (specialized) {
                    member.origin.resize(original_size);
                    for (std::uint32_t op = 0U; op < original_size; ++op) {
                        member.origin[op] = op;
                    }
                    // Each restored entry serves one member: move it.
                    member.origin.insert(member.origin.end(),
                        restored->origin.begin(), restored->origin.end());
                    member.edit_operations().insert(member.edit_operations().end(),
                        std::make_move_iterator(restored->operations.begin()),
                        std::make_move_iterator(restored->operations.end()));
                    restored->operations.clear();
                    member.body_begin = original_size;
                }
            } else {
                specialized = early ? early_specialized[index] == 2U
                                    : specialize_member(index);
            }
            specialized_here = specialized;
            if (specialized && program_copy) {
                pack_constant_locals(index);
            }
            if (specialized) {
                ++specialized_members_;
                specialized_size_.resize(members_.size(), 0U);
                specialized_size_[index] = original_size;
                member.body_identity = nullptr;
            }
            if (recorded_specializations_ && !program_copy) {
                auto& entry = recorded_specializations_->members.emplace_back();
                entry.process = member.process;
                entry.original_size = original_size;
                entry.specialized = specialized;
                if (specialized) {
                    entry.operations.assign(
                        member.operations().begin() + original_size,
                        member.operations().end());
                    entry.origin.assign(member.origin.begin() + original_size,
                        member.origin.end());
                }
            }
            specialize_seconds_ += std::chrono::duration<double>(
                std::chrono::steady_clock::now() - specialize_start).count();
        }
        // The member's queues and dynamic arrays become kernel containers
        // for the compile (in member order, so a restored body names the
        // same ones); a member that does not compile leaves them unused.
        bool holds_dynamic = !members_[index].dynamic_containers.empty();
        if (holds_dynamic) {
            hold_dynamic_containers(index);
        }
        holds_dynamic = hold_string_file(index) || holds_dynamic;
        try {
            // (A contextual program's body is compiled again: its recorded
            // instructions are already rewritten by bind_contextual_fields,
            // which a restored body would skip, and its derived entries
            // (Member::contextual_derived) are rebuilt with the compile.)
            if (index < restored_bodies.size() && restored_bodies[index].present
                && members_[index].contextual_representatives.empty()
                && restored_bodies[index].process == members_[index].process
                && restored_bodies[index].operations
                    == std::as_const(members_[index]).operations().size()) {
                spill_resident_stack(static_cast<std::uint32_t>(index));
                members_[index].compiled = std::move(restored_bodies[index].body);
                note_sva_code(index);
                static const bool verify_bodies
                    = std::getenv("FSIM_KERNEL_VERIFY_BODIES") != nullptr;
                if (verify_bodies) {
                    // Diagnostic: the restored body must be what compiling gives.
                    std::optional<CompiledBody> fresh;
                    try {
                        fresh = compile(index);
                    } catch (const CompileFailure&) {
                    }
                    const auto* a = fresh ? &*fresh : nullptr;
                    const auto* b = members_[index].compiled
                        ? &*members_[index].compiled : nullptr;
                    std::string differs;
                    if ((a == nullptr) != (b == nullptr)) {
                        differs = "presence";
                    } else if (a != nullptr) {
                        differs = compiled_body_difference(*a, *b);
                    }
                    if (!differs.empty()) {
                        std::cerr << "fsim-kernel: restored body differs member="
                                  << index << " field=" << differs << '\n';
                    }
                }
            } else {
                spill_resident_stack(static_cast<std::uint32_t>(index));
                // (A specialized member shares only a recipe the specializer
                // shares: one of its own names its own operations.)
                const bool shareable = !holds_dynamic
                    && (!specialized_here
                        || members_[index].specialize_recipe != nullptr);
                if (parallel && deferrable(index)) {
                    auto& entry = deferred.emplace_back();
                    entry.index = index;
                    entry.holds_dynamic = holds_dynamic;
                    entry.shareable = shareable;
                    entry.key = body_share_key(index, shareable);
                    // (Its operations materialize here, not on a worker.)
                    (void)std::as_const(members_[index]).operations().size();
                    if (entry.key) {
                        auto& group = deferred_groups[*entry.key];
                        entry.follower = !group.empty()
                            || body_templates.contains(*entry.key);
                        group.push_back(deferred.size() - 1U);
                    }
                    continue;
                }
                if (parallel) {
                    if (const auto key = body_share_key(index, shareable)) {
                        settle_group(*key);
                    }
                }
                compile_or_copy_body(index, shareable, body_templates);
            }
            finish(index, holds_dynamic);
        } catch (const CompileFailure& failure) {
            fail(index, holds_dynamic, failure.reason);
        }
    }
    // The deferred members: leaders and members of no key first, then the
    // members that copy (or compile, a copy refused) once their template
    // is fixed; a key whose leader made no template goes on in member
    // order as the loop would.
    {
        std::vector<std::size_t> round;
        for (std::size_t at = 0U; at < deferred.size(); ++at) {
            if (!deferred[at].done && !deferred[at].follower) {
                round.push_back(at);
            }
        }
        support::parallel_for(round.size(), [&](std::size_t, const std::size_t at) {
            compile_deferred(deferred[round[at]]);
        }, 4U);
        round.clear();
        for (auto& [key, positions] : deferred_groups) {
            auto& leader = deferred[positions.front()];
            if (!body_templates.contains(key) && leader.failure == nullptr
                && leader.template_ok) {
                body_templates.emplace(key, make_body_template(leader.index));
            }
            if (!body_templates.contains(key)) {
                // (Rare: in member order, the first that qualifies makes it.)
                for (std::size_t at = leader.follower ? 0U : 1U; at < positions.size(); ++at) {
                    serial_deferred(deferred[positions[at]]);
                }
                continue;
            }
            for (const auto at : positions) {
                if (deferred[at].follower) {
                    round.push_back(at);
                }
            }
        }
        std::ranges::sort(round);
        support::parallel_for(round.size(), [&](std::size_t, const std::size_t at) {
            auto& entry = deferred[round[at]];
            if (!copy_body(entry.index, body_templates.find(*entry.key)->second, entry.tally)) {
                compile_deferred(entry);
            }
        }, 4U);
        for (auto& entry : deferred) {
            if (entry.done) {
                continue;
            }
            apply_copy_tally(entry.tally);
            if (entry.failure != nullptr) {
                compile_failure_detail_ = entry.detail;
                fail(entry.index, entry.holds_dynamic, entry.failure);
            } else {
                finish(entry.index, entry.holds_dynamic);
            }
        }
    }
    if (recorded_bodies_) {
        recorded_bodies_->assign(bodies_magic);
        BodyWriter writer { *recorded_bodies_ };
        writer.put(recorded_count);
        for (const auto& entry : recorded_entries) {
            recorded_bodies_->append(entry);
        }
        if (profile_record) {
            std::cerr << "fsim-profile: static-kernel-record bodies bytes="
                      << recorded_bodies_->size() << ' ' << recorded_fields.line() << '\n';
        }
    }
    // A program copy's reads (compile_once) whatever gave it its body: a
    // restored or copied body did not compile here.
    for (auto& member : members_) {
        if (member.compiled && member.vhdl && !member.compiled->resume_entries.empty()) {
            note_program_copy_reads(member, *member.compiled);
        }
    }
    note_program_in_copies();
    // Program-call sites are planned at their first calls (REPLAN C1 B1).
    reset_program_sites();
    if (profile_) {
        std::cerr << "fsim-kernel: compile jobs=" << support::ParallelJobsScope::jobs()
                  << " deferred=" << deferred.size() << " of=" << members_.size()
                  << '\n';
        std::cerr << "fsim-kernel: wide members=" << wide_members_
                  << " wide_ops=" << wide_member_ops_
                  << " total_ops=" << wide_member_total_ops_ << '\n';
        for (const auto& [reason, count] : failures) {
            std::cerr << "fsim-kernel: not compiled reason=" << reason
                      << " count=" << count << '\n';
        }
        for (const auto& [reason, count] : body_copy_refusal_reasons_) {
            std::cerr << "fsim-kernel: body copy refused reason=" << reason
                      << " count=" << count << '\n';
        }
    }
}

thread_local bool Interpreter::Impl::StaticKernel::family_generic_ { };
thread_local std::vector<std::uint32_t> Interpreter::Impl::StaticKernel::family_widths_;
thread_local std::vector<std::uint8_t> Interpreter::Impl::StaticKernel::family_in_place_;
thread_local std::string Interpreter::Impl::StaticKernel::compile_failure_detail_;

void Interpreter::Impl::StaticKernel::mark_sva_table(const bool reports)
{
    const std::scoped_lock shared { compile_shared_ };
    sva_table_used_ = true;
    if (reports) {
        sva_reports_used_ = true;
        impl_.ensure_host_request_drain();
    }
}

std::optional<Interpreter::Impl::StaticKernel::BodyShareKey>
Interpreter::Impl::StaticKernel::body_share_key(const std::uint32_t index,
    const bool shareable) const
{
    const auto& member = members_[index];
    // Members whose body binds per activation, copies windows (operations
    // of its own), threads, containers or programs of their own compile it
    // themselves.
    const bool keyed = shareable && member.contextual_representatives.empty()
        && !member.binds_windows && !member.thread_contexts
        && !member.isolated_forks && !member.program_owner && !member.resolver
        && !member.conversion && member.driver == no_slot
        && member.subprogram == no_slot && member.string_file == no_slot
        && member.dynamic_containers.empty()
        && (index >= member_pinned_.size() || member_pinned_[index] == 0U);
    if (keyed) {
        const auto program = impl_.processes.program_view(member.process);
        const auto& list = program.operations();
        if (list.instance_values_shared()) {
            return BodyShareKey { list.body_identity(), member.specialize_recipe };
        }
    }
    return std::nullopt;
}

bool Interpreter::Impl::StaticKernel::copy_body(const std::uint32_t index,
    const BodyTemplate& source, BodyCopyTally& tally)
{
    auto& member = members_[index];
    const char* refused = nullptr;
    if (auto copy = copy_compiled_body(source, index, refused)) {
        if (semantic::lookup_verify_enabled()) {
            // The oracle: the member's own compile gives the copy.
            std::optional<CompiledBody> fresh;
            try {
                fresh = compile(index);
            } catch (const CompileFailure&) {
            }
            const auto differs = fresh
                ? compiled_body_difference(*fresh, *copy) : std::string { "presence" };
            if (!differs.empty()) {
                std::cerr << "fsim-kernel: copied body differs member=" << index
                          << " source=" << source.member << " field=" << differs
                          << '\n';
                semantic::lookup_mismatch("static kernel copied compiled body");
                member.compiled = std::move(fresh);
                return true;
            }
        }
        member.compiled = std::move(copy);
        ++tally.copies;
        return true;
    }
    ++tally.refusals;
    tally.refused = refused != nullptr ? refused : "none";
    return false;
}

void Interpreter::Impl::StaticKernel::apply_copy_tally(const BodyCopyTally& tally)
{
    body_copies_ += tally.copies;
    body_copy_refusals_ += tally.refusals;
    if (profile_ && tally.refusals != 0U) {
        ++body_copy_refusal_reasons_[tally.refused];
    }
}

bool Interpreter::Impl::StaticKernel::compile_body(const std::uint32_t index)
{
    auto& member = members_[index];
    const auto operations = std::as_const(member).operations().size();
    const auto registers = member.registers.size();
    const auto origin = member.origin.size();
    member.compiled = compile(index);
    // A template keeps the operations, registers and positions it compiled
    // from (no family expansion or call split) and names no per-member
    // table: containers, coverage counters, assertion plans.
    return member.compiled && !family_generic_
        && std::as_const(member).operations().size() == operations && member.registers.size() == registers
        && member.origin.size() == origin && member.compiled->bound_fields.empty()
        && member.compiled->containers.empty() && member.compiled->coverage_counters.empty()
        && member.compiled->sva_plans.empty()
        && std::ranges::none_of(member.compiled->code, [](const KInst& inst) {
               return inst.op == KOp::sva_tick || inst.op == KOp::sva_outcome;
           });
}

Interpreter::Impl::StaticKernel::BodyTemplate
Interpreter::Impl::StaticKernel::make_body_template(const std::uint32_t index) const
{
    BodyTemplate entry;
    entry.member = index;
    const auto program = impl_.processes.program_view(members_[index].process);
    const auto& list = program.operations();
    list.visit_operation_override_positions(
        [&](const OperationList::size_type at) { entry.overrides.push_back(at); });
    Operation scratch;
    auto next = entry.overrides.begin();
    for (OperationList::size_type at = 0U; at < list.size(); ++at) {
        if (next != entry.overrides.end() && *next == at) {
            ++next;
            continue;
        }
        visit_operation_signal_operands(list.expanded_ref(at, scratch), [&](const SignalId signal) {
            auto& at_positions = entry.shared_positions[signal];
            if (at_positions.empty() || at_positions.back() != at) {
                at_positions.push_back(at);
            }
        });
    }
    return entry;
}

void Interpreter::Impl::StaticKernel::compile_or_copy_body(const std::uint32_t index,
    const bool shareable, std::map<BodyShareKey, BodyTemplate>& templates)
{
    const auto key = body_share_key(index, shareable);
    if (key) {
        if (const auto found = templates.find(*key); found != templates.end()) {
            BodyCopyTally tally;
            const bool done = copy_body(index, found->second, tally);
            apply_copy_tally(tally);
            if (done) {
                return;
            }
        }
    }
    const bool template_ok = compile_body(index);
    if (key && template_ok && !templates.contains(*key)) {
        templates.emplace(*key, make_body_template(index));
    }
}

std::optional<Interpreter::Impl::StaticKernel::CompiledBody>
Interpreter::Impl::StaticKernel::copy_compiled_body(
    const BodyTemplate& source, const std::uint32_t index, const char*& refused) const
{
    const auto& from = members_[source.member];
    const auto& to = members_[index];
    const auto refuse = [&](const char* reason) {
        refused = reason;
        return std::nullopt;
    };
    if (!from.compiled) {
        return refuse("template_not_compiled");
    }
    // The planning state compile reads besides the operations.
    if (from.kind != to.kind || from.vhdl != to.vhdl || from.vhdl_2019 != to.vhdl_2019
        || from.run_at_start != to.run_at_start || from.start_late != to.start_late
        || from.prearmed != to.prearmed || from.root_thread != to.root_thread
        || from.start_waiting != to.start_waiting
        || from.after_procedures != to.after_procedures
        || from.final_block != to.final_block || from.package_startup != to.package_startup
        || from.phase != to.phase || from.assertion != to.assertion
        || from.lazy != to.lazy || from.collapse != to.collapse
        || from.first_delta != to.first_delta || from.inlined_calls != to.inlined_calls
        || from.generic_mode != to.generic_mode) {
        return refuse("member_flags");
    }
    if (from.body_begin != to.body_begin || from.body_end != to.body_end
        || from.family_expansion_begin != to.family_expansion_begin
        || from.piece_continuations != to.piece_continuations
        || from.exit_alt != to.exit_alt || from.prologue_end != to.prologue_end
        || from.origin != to.origin || from.stripped_origin != to.stripped_origin
        || from.operations().size() != to.operations().size()) {
        return refuse("member_positions");
    }
    if (!to.dpi_site_at.empty() || !from.dpi_site_at.empty()
        || from.register_kinds != to.register_kinds || from.registers != to.registers
        || from.container_registers != to.container_registers
        || from.copy_storage != to.copy_storage
        || from.reference_containers != to.reference_containers
        || from.private_frame_identities != to.private_frame_identities
        || from.wait_sensitivity.size() != to.wait_sensitivity.size()) {
        return refuse("member_registers");
    }
    // The signal operands of the two instance lists of one stored body: the
    // remaps, then each position either overrides (the same operation apart
    // from its signals).
    const auto from_program = impl_.processes.program_view(from.process);
    const auto to_program = impl_.processes.program_view(to.process);
    const auto& from_list = from_program.operations();
    const auto& to_list = to_program.operations();
    if (from_list.body_identity() != to_list.body_identity()
        || from_list.size() != to_list.size()) {
        return refuse("list");
    }
    std::unordered_map<SignalId, SignalId> forward;
    std::unordered_map<SignalId, SignalId> backward;
    const auto pair = [&](const SignalRef left, const SignalRef right) {
        if (left.is_slot() || right.is_slot()) {
            return left == right;
        }
        return forward.try_emplace(left.id(), right.id()).first->second == right.id()
            && backward.try_emplace(right.id(), left.id()).first->second == left.id();
    };
    {
        const auto& left = from_list.signal_remap();
        const auto& right = to_list.signal_remap();
        for (const auto& [canonical, signal] : left) {
            if (!pair(SignalRef::direct(signal), SignalRef::direct(to_list.signal(canonical)))) {
                return refuse("remap");
            }
        }
        for (const auto& [canonical, signal] : right) {
            if (!pair(SignalRef::direct(from_list.signal(canonical)), SignalRef::direct(signal))) {
                return refuse("remap");
            }
        }
    }
    std::vector<OperationList::size_type> to_positions;
    to_list.visit_operation_override_positions(
        [&](const OperationList::size_type at) { to_positions.push_back(at); });
    std::vector<OperationList::size_type> positions;
    positions.reserve(source.overrides.size() + to_positions.size());
    std::ranges::set_union(source.overrides, to_positions, std::back_inserter(positions));
    Operation from_scratch;
    Operation to_scratch;
    for (const auto at : positions) {
        const auto& left = from_list.expanded_ref(at, from_scratch);
        const auto& right = to_list.expanded_ref(at, to_scratch);
        bool same = false;
        visit_operation([&](const auto& l) {
            using T = std::decay_t<decltype(l)>;
            const auto* r = operation_get_if<T>(&right);
            if (r == nullptr) {
                return;
            }
            if constexpr (std::is_same_v<T, ReadSignal>) {
                same = l.destination == r->destination && l.kind == r->kind
                    && l.ticks == r->ticks && l.clock_edge == r->clock_edge
                    && l.clock.has_value() == r->clock.has_value()
                    && l.gate.has_value() == r->gate.has_value()
                    && pair(l.signal, r->signal) && (!l.clock || pair(*l.clock, *r->clock))
                    && (!l.gate || pair(*l.gate, *r->gate));
            } else if constexpr (std::is_same_v<T, WriteBlocking>) {
                same = l.source == r->source && pair(l.signal, r->signal);
            } else if constexpr (std::is_same_v<T, WriteUpdate>) {
                same = l.source == r->source && l.domain == r->domain
                    && pair(l.signal, r->signal);
            } else if constexpr (std::is_same_v<T, WriteProjected>) {
                same = l.source == r->source && l.delay == r->delay
                    && l.rejection == r->rejection && l.mode == r->mode
                    && pair(l.signal, r->signal);
            } else if constexpr (std::is_same_v<T, WriteBlockingSlice>) {
                same = l.source == r->source && l.offset == r->offset
                    && pair(l.signal, r->signal);
            } else if constexpr (std::is_same_v<T, WriteUpdateSlice>) {
                same = l.source == r->source && l.offset == r->offset
                    && l.domain == r->domain && pair(l.signal, r->signal);
            } else if constexpr (std::is_same_v<T, WriteProjectedSlice>) {
                same = l.source == r->source && l.offset == r->offset
                    && l.delay == r->delay && l.rejection == r->rejection
                    && l.mode == r->mode && pair(l.signal, r->signal);
            } else if constexpr (std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                same = l.source == r->source && l.selection == r->selection
                    && l.domain == r->domain && pair(l.signal, r->signal);
            }
        }, left);
        if (!same) {
            return refuse("override_operation");
        }
    }
    // Each paired signal is a kernel slot of its own on both sides with the
    // same layout; its slot index, arena offset and histories (records and
    // hidden last-value slots), and the slots it publishes to or is driven
    // through, map to the member's.
    std::unordered_map<std::uint32_t, std::uint32_t> slot_map;
    std::unordered_map<std::uint32_t, std::uint32_t> offset_map;
    std::unordered_map<std::uint32_t, std::uint32_t> history_map;
    std::unordered_set<std::uint32_t> mapped_to;
    constexpr auto no_driving = std::numeric_limits<std::uint32_t>::max();
    const auto same_layout = [&](const Slot& a, const Slot& b) {
        return a.width == b.width && a.words == b.words && a.planes == b.planes
            && a.chunk_shift == b.chunk_shift && a.chunk_begin.size() == b.chunk_begin.size()
            && a.ranged.size() == b.ranged.size() && a.output == b.output
            && a.publish_nba == b.publish_nba && a.vhdl_written == b.vhdl_written
            && a.disjoint_writers == b.disjoint_writers && a.silent == b.silent
            && a.deferred_write == b.deferred_write && a.tracks_writer == b.tracks_writer
            && a.mirror == b.mirror && a.resolved == b.resolved && a.user == b.user
            && a.split_mirror == b.split_mirror && a.writers.size() == b.writers.size()
            && a.lazy_writers.size() == b.lazy_writers.size()
            && a.edges.size() == b.edges.size()
            && a.net_processes.size() == b.net_processes.size()
            && (a.published == no_slot) == (b.published == no_slot)
            && (a.driving_slot == no_driving) == (b.driving_slot == no_driving);
    };
    const auto map_slot = [&](const auto& self, const std::uint32_t a,
                              const std::uint32_t b) -> bool {
        if (a >= slots_.size() || b >= slots_.size()) {
            return false;
        }
        // One slot each way (two signals of one slot pair with one slot).
        const auto [slot, inserted] = slot_map.emplace(a, b);
        if (!inserted) {
            return slot->second == b;
        }
        if (a == b) {
            return mapped_to.insert(b).second;
        }
        if (!same_layout(slots_[a], slots_[b])
            || !offset_map.emplace(slots_[a].offset, slots_[b].offset).second
            || !mapped_to.insert(b).second) {
            return false;
        }
        return (slots_[a].published == no_slot
                   || self(self, slots_[a].published, slots_[b].published))
            && (slots_[a].driving_slot == no_driving
                || self(self, slots_[a].driving_slot, slots_[b].driving_slot));
    };
    for (const auto& [left, right] : forward) {
        if (left == right) {
            continue;
        }
        // (An absolute name of the template's own signal stays the member's
        // read of that signal there: no slot of it may be rebound.)
        if (const auto found = source.shared_positions.find(left);
            found != source.shared_positions.end()
            && !std::ranges::all_of(found->second, [&](const auto at) {
                   return std::ranges::binary_search(to_positions, at);
               })) {
            return refuse("absolute_name");
        }
        if (left >= slot_of_signal_.size() || right >= slot_of_signal_.size()) {
            return refuse("signal_range");
        }
        const auto a = slot_of_signal_[left];
        const auto b = slot_of_signal_[right];
        if (a == no_slot || b == no_slot) {
            return refuse("host_signal");
        }
        if (family_of_signal_[left] != no_slot || family_of_signal_[right] != no_slot) {
            return refuse("family_signal");
        }
        if (!map_slot(map_slot, a, b)) {
            return refuse("slot_layout");
        }
        const bool a_history = a < slot_history_.size() && slot_history_[a] != no_slot;
        const bool b_history = b < slot_history_.size() && slot_history_[b] != no_slot;
        if (a_history != b_history) {
            return refuse("history");
        }
        if (!a_history || a == b) {
            continue;
        }
        if (slot_history_end_[a] - slot_history_[a] != slot_history_end_[b] - slot_history_[b]) {
            return refuse("history");
        }
        for (std::uint32_t at = 0U; at < slot_history_end_[a] - slot_history_[a]; ++at) {
            const auto ha = slot_history_[a] + at;
            const auto hb = slot_history_[b] + at;
            const auto& x = histories_[ha];
            const auto& y = histories_[hb];
            if (x.offset != y.offset || x.width != y.width || x.whole != y.whole
                || !map_slot(map_slot, x.last_value_slot, y.last_value_slot)) {
                return refuse("history");
            }
            history_map.emplace(2U + 8U * ha, 2U + 8U * hb);
        }
    }
    auto body = *from.compiled;
    for (auto& inst : body.code) {
        if (inst.op == KOp::sva_sampled_load && inst.aux == 16U) {
            if (const auto found = history_map.find(inst.x); found != history_map.end()) {
                inst.x = found->second;
            }
            continue;
        }
        visit_slot_operands(inst, [&](std::uint32_t& field, const bool offset) {
            const auto& map = offset ? offset_map : slot_map;
            if (const auto found = map.find(field); found != map.end()) {
                field = found->second;
            }
        });
    }
    return body;
}

void Interpreter::Impl::StaticKernel::report_interpreted_sites() const
{
    // Rows by reason: compiled members without native code (kernel
    // bytecode). Listed apart: instructions lowered to an operation's helper
    // (generic), which native code calls by kind, and members or first runs
    // that run operation-tier code (tier:), which calls one helper per
    // operation.
    std::map<std::string, std::pair<std::size_t, std::uint32_t>> sites;
    std::map<std::string, std::pair<std::size_t, std::uint32_t>> helpers;
    const auto note = [&](std::string reason, const std::uint32_t member) {
        auto& rows = reason.starts_with("generic") || reason.starts_with("tier:")
            ? helpers : sites;
        rows.try_emplace(std::move(reason), 0U, member).first->second.first++;
    };
    const auto note_generic = [&](const CompiledBody& code,
                                  const std::uint32_t member) {
        for (const auto& inst : code.code) {
            // aux 2: an attempt-start report, which calls its helper only
            // once a library has bound cbAssertionStart. (A program call
            // is listed: its helper, not the caller's code, runs the
            // invocation.)
            if (inst.op != KOp::generic || inst.aux == 2U
                || inst.x >= members_[member].operations().size()) {
                continue;
            }
            // A program call whose site is planned (REPLAN C1 B1): generated
            // code calls the callee's code directly (a two-state caller's
            // code always calls the helper). This listing is made before the
            // run; the calls that ran otherwise (helper or bytecode) are in
            // the kernel profile (program_calls_*, "program call not
            // direct" lines).
            if (inst.aux == generic_program_call && member < program_site_storage_.size()
                && inst.z < program_site_storage_[member].size()
                && program_site_storage_[member][inst.z].state == 1U
                && !members_[member].native.two_state) {
                continue;
            }
            visit_operation([&](const auto& op) {
                int status = 0;
                char* name = abi::__cxa_demangle(typeid(op).name(), nullptr,
                    nullptr, &status);
                std::string key = name != nullptr ? name : "?";
                std::free(name);
                note("generic:" + key.substr(key.rfind(':') + 1U), member);
            }, members_[member].operations()[inst.x]);
        }
    };
    for (std::uint32_t index = 0U; index < members_.size(); ++index) {
        const auto& member = members_[index];
        const char* reason = index < not_compiled_reason_.size()
            ? not_compiled_reason_[index] : nullptr;
        if (!member.compiled) {
            // Partition members run in their partition's program (below).
            if (reason == nullptr || std::string_view { reason } != "partitioned") {
                note(std::string { "tier:not_compiled:" }
                        + (reason != nullptr ? reason : "none"),
                    index);
            }
            continue;
        }
        if (member.native.entry == nullptr
            && member.native.lazy_template == static_kernel_detail::no_slot) {
            note("bytecode", index);
        }
        if (member.vhdl && member.kind != StaticKernelMemberKind::behavioral
            && !first_run_is_activation(member)
            && (member.native.entry == nullptr
                || !has_prologue_entry(*member.compiled, member.vhdl))) {
            note("tier:vhdl_prologue", index);
        }
        note_generic(*member.compiled, index);
    }
    for (const auto& partition : partitions_) {
        if (partition.members.empty()) {
            continue;
        }
        if (partition.native.entry == nullptr
            && partition.native.lazy_template == static_kernel_detail::no_slot) {
            note("bytecode_partition", partition.members.front());
        }
        // Generic instructions name their operation by the first member's
        // stream only when the partition has one member; count them by
        // instruction kind otherwise.
        for (const auto& inst : partition.program.code) {
            if (inst.op == KOp::generic) {
                note("generic_partition", partition.members.front());
            }
        }
    }
    const auto print = [&](const char* row, const auto& rows) {
        for (const auto& [reason, site] : rows) {
            auto example = impl_.processes.program_view(members_[site.second].process)
                               .name();
            std::ranges::replace(example, ' ', '_');
            std::cerr << "fsim-profile: static-kernel-" << row << " reason=" << reason
                      << " count=" << site.first << " example=" << example << '\n';
        }
    };
    print("interpreted", sites);
    print("helper", helpers);
}

std::optional<Interpreter::Impl::StaticKernel::CompiledBody>
Interpreter::Impl::StaticKernel::compile(const std::uint32_t member_index)
{
    if (const auto& member = members_[member_index];
        !member.contextual_representatives.empty()) {
        // A contextual program (REPLAN R3 step 4a): one body for every
        // binding, its slots' fields bound per activation. Its operations
        // keep their positions (read_slots, invoke_slots): no family
        // expansion or call split; a body that needs one, or names a
        // representative some other way, is not used (its activations run
        // generically).
        if (!member.contextual_compilable) {
            return std::nullopt;
        }
        family_generic_ = false;
        const auto positions = std::as_const(member).operations().size();
        auto body = compile_once(member_index);
        if (std::as_const(members_[member_index]).operations().size() != positions) {
            throw std::invalid_argument(
                "static kernel contextual program changed its operations");
        }
        if (body && (family_generic_
                || !bind_contextual_fields(members_[member_index], *body))) {
            return std::nullopt;
        }
        return body;
    }
    family_generic_ = false;
    auto first = compile_family(member_index);
    if (!family_generic_ || !first) {
        return first;
    }
    // A proxy access ran generically: compile its leaves' accesses instead,
    // and keep the first body if that does not compile.
    auto& member = members_[member_index];
    auto operations = member.operations();
    auto origin = member.origin;
    auto stripped_origin = member.stripped_origin;
    auto kinds = member.register_kinds;
    const auto registers = member.registers.size();
    const auto identity = member.body_identity;
    const auto expansion_begin = member.family_expansion_begin;
    auto continuations = member.piece_continuations;
    if (!expand_family_accesses(member_index)) {
        return first;
    }
    try {
        family_generic_ = false;
        auto second = compile_family(member_index);
        if (second) {
            return second;
        }
    } catch (const CompileFailure& failure) {
        if (profile_) {
            std::cerr << "fsim-kernel: expanded accesses not compiled reason="
                      << failure.reason << " member=" << member_index << '\n';
        }
    }
    member.replace_operations(std::move(operations));
    member.origin = std::move(origin);
    member.stripped_origin = std::move(stripped_origin);
    member.register_kinds = std::move(kinds);
    member.registers.resize(registers);
    member.body_identity = identity;
    member.family_expansion_begin = expansion_begin;
    member.piece_continuations = std::move(continuations);
    return first;
}

std::optional<Interpreter::Impl::StaticKernel::CompiledBody>
Interpreter::Impl::StaticKernel::compile_family(const std::uint32_t member_index)
{
    try {
        return compile_once(member_index);
    } catch (const CompileFailure& failure) {
        // A register several call sites give values of different widths has
        // no static width: each site gets its own copy of the callee and the
        // copies' registers are split (split_polymorphic_calls), then the
        // member compiles again; a member the split cannot help keeps its
        // reason.
        auto& member = members_[member_index];
        if (!member.vhdl || std::string_view { failure.reason } != "register_width") {
            throw;
        }
        auto operations = member.operations();
        auto origin = member.origin;
        auto stripped_origin = member.stripped_origin;
        auto kinds = member.register_kinds;
        const auto registers = member.registers.size();
        const auto identity = member.body_identity;
        if (!split_polymorphic_calls(member_index)) {
            throw;
        }
        try {
            return compile_once(member_index);
        } catch (...) {
            member.replace_operations(std::move(operations));
            member.origin = std::move(origin);
            member.stripped_origin = std::move(stripped_origin);
            member.register_kinds = std::move(kinds);
            member.registers.resize(registers);
            member.body_identity = identity;
            throw;
        }
    }
}

namespace {

/// The plan constants generated code specializes a directive's attempt
/// automaton on (KOp::sva_tick, task #186), or nullopt with the profile
/// reason the tick stays the host monitor's (Monitor::tick on the same attempt
/// block). Supported: a single clocked plan with literal bounds whose root
/// property is
///   - a sequence (`assert`, `cover`, `cover sequence`),
///   - `not` of a sequence, or
///   - `|->`, `|=>`, `#-#` or `#=#` with a sequence antecedent and a sequence
///     (or vacuous) consequent,
/// and whose sequences use only the delay, fork, jump, repetition counter and
/// match programs (no throughout, first_match, and, intersect or clock
/// switch: their threads carry joins and groups). Everything else keeps the
/// host call: `reason` names the first unsupported feature. (Since wave AF
/// the property trees, joins, throughout, first_match and multiclocked plans
/// of any root, 16.13, are covered too; only a malformed plan is refused.)
/// The local-variable constants of `plan` (IEEE 1800-2023 16.10;
/// sva::Monitor::build lays out the same): false when the plan's references
/// to its locals, expressions and local sets are out of range.
bool sva_native_locals(const semantic::sva::Plan& plan, SvaNativePlan& native)
{
    namespace sv = semantic::sva;
    for (const auto& local : plan.locals) {
        native.local_offset.push_back(native.locals_words);
        native.local_size.push_back(sv::local_words(local.width));
        native.local_width.push_back(local.width);
        native.locals_words += native.local_size.back();
    }
    std::uint32_t result_words = 0U;
    for (const auto& expression : plan.expressions) {
        if (expression.target > plan.locals.size()) {
            return false;
        }
        native.expression_target.push_back(expression.target);
        result_words = std::max(result_words,
            expression.target == 0U ? 1U : native.local_size[expression.target - 1U]);
    }
    for (const auto& set : plan.local_sets) {
        if (std::ranges::any_of(set,
                [&](const std::uint32_t local) { return local >= plan.locals.size(); })) {
            return false;
        }
    }
    native.local_sets = plan.local_sets;
    if (!plan.expressions.empty()) {
        native.memo_stride = static_cast<std::uint32_t>(runtime::sva::layout::memo_e_locals)
            + native.locals_words + result_words;
    }
    return true;
}

/// The local-variable constants of the plan of the tick of `site` among
/// `operations`, for the request operations of that site (KOp::sva_tick sub
/// 1 to 4): nullopt when there is no such tick or its plan is malformed.
std::optional<SvaNativePlan> sva_native_requests(
    const std::vector<Operation>& operations, const std::uint32_t site)
{
    for (const auto& item : operations) {
        const auto* op = operation_get_if<SvaOperation>(&item);
        if (op == nullptr || op->kind != SvaKind::tick || op->site != site) {
            continue;
        }
        const auto decoded = semantic::sva::decode(op->plan);
        SvaNativePlan native;
        if (!decoded || !sva_native_locals(*decoded, native)) {
            return std::nullopt;
        }
        return native;
    }
    return std::nullopt;
}

std::optional<SvaNativePlan> sva_native_plan(const SvaOperation& operation,
    std::string& reason)
{
    namespace sv = semantic::sva;
    const auto decoded = sv::decode(operation.plan);
    if (!decoded) {
        reason = "plan";
        return std::nullopt;
    }
    const auto& plan = *decoded;
    if (plan.root >= plan.properties.size()) {
        reason = "plan";
        return std::nullopt;
    }
    const auto kind_name = [](const sv::PropertyKind kind) {
        switch (kind) {
        case sv::PropertyKind::sequence:
            return "sequence";
        case sv::PropertyKind::negation:
            return "negation";
        case sv::PropertyKind::conjunction:
            return "conjunction";
        case sv::PropertyKind::disjunction:
            return "disjunction";
        case sv::PropertyKind::equivalence:
            return "equivalence";
        case sv::PropertyKind::implies:
            return "implies";
        case sv::PropertyKind::implication:
            return "implication";
        case sv::PropertyKind::followed_by:
            return "followed_by";
        case sv::PropertyKind::conditional:
            return "conditional";
        case sv::PropertyKind::nexttime:
            return "nexttime";
        case sv::PropertyKind::always:
            return "always";
        case sv::PropertyKind::eventually:
            return "eventually";
        case sv::PropertyKind::until:
            return "until";
        case sv::PropertyKind::accept:
            return "accept_on";
        case sv::PropertyKind::reject:
            return "reject_on";
        case sv::PropertyKind::vacuous:
            return "vacuous";
        }
        return "property";
    };
    const auto& root = plan.properties[plan.root];
    const auto child_kind = [&](const std::size_t index) -> std::optional<sv::PropertyKind> {
        if (index >= root.children.size()
            || root.children[index] >= plan.properties.size()) {
            return std::nullopt;
        }
        return plan.properties[root.children[index]].kind;
    };
    std::vector<std::uint32_t> used;
    // A property tree of fixed operands: sequences and vacuous leaves under
    // not, and, or, implies, iff, if/else, nexttime, accept_on and reject_on.
    // Each node is one instance in an attempt; the lists of started
    // instances (always, eventually, until, implication consequents that are
    // not sequences) are not part of it.
    // A recursive property (IEEE 1800-2023 16.12.17) reaches a node again
    // from inside it: the node is checked once, and the automaton steps its
    // instances through a dispatch on the record's node (no fixed tree).
    std::vector<bool> on_path(plan.properties.size());
    const auto tree_ok = [&](const auto& self, const std::uint32_t node) -> bool {
        if (node >= plan.properties.size()) {
            reason = "plan";
            return false;
        }
        if (on_path[node]) {
            return true;
        }
        const auto& property = plan.properties[node];
        std::size_t children = 0U;
        switch (property.kind) {
        case sv::PropertyKind::sequence:
            used.push_back(property.sequence);
            return true;
        case sv::PropertyKind::vacuous:
            return true;
        case sv::PropertyKind::negation:
        case sv::PropertyKind::nexttime:
        case sv::PropertyKind::accept:
        case sv::PropertyKind::reject:
        case sv::PropertyKind::always:
        case sv::PropertyKind::eventually:
            children = 1U;
            break;
        case sv::PropertyKind::implication:
        case sv::PropertyKind::followed_by:
            if (property.sequence >= plan.sequences.size()) {
                reason = "plan";
                return false;
            }
            used.push_back(property.sequence);
            children = 1U;
            break;
        case sv::PropertyKind::conjunction:
        case sv::PropertyKind::disjunction:
        case sv::PropertyKind::equivalence:
        case sv::PropertyKind::implies:
        case sv::PropertyKind::until:
            children = 2U;
            break;
        case sv::PropertyKind::conditional:
            children = property.children.size() == 1U ? 1U : 2U;
            break;
        default:
            reason = std::string { "property_" } + kind_name(property.kind);
            return false;
        }
        if (property.children.size() != children) {
            reason = "plan";
            return false;
        }
        if ((property.kind == sv::PropertyKind::conditional
                || property.kind == sv::PropertyKind::accept
                || property.kind == sv::PropertyKind::reject)
            && property.guard >= (property.guard_expression ? plan.expressions.size()
                                                            : std::size_t { plan.guards })) {
            reason = "plan";
            return false;
        }
        on_path[node] = true;
        for (const auto child : property.children) {
            if (!self(self, child)) {
                return false;
            }
        }
        on_path[node] = false;
        return true;
    };
    switch (root.kind) {
    case sv::PropertyKind::sequence:
        used.push_back(root.sequence);
        break;
    case sv::PropertyKind::negation:
        if (child_kind(0U) != sv::PropertyKind::sequence) {
            if (!tree_ok(tree_ok, plan.root)) {
                return std::nullopt;
            }
            break;
        }
        used.push_back(plan.properties[root.children[0]].sequence);
        break;
    case sv::PropertyKind::implication:
    case sv::PropertyKind::followed_by: {
        const auto consequent = child_kind(0U);
        if (!consequent) {
            reason = "plan";
            return std::nullopt;
        }
        if (*consequent != sv::PropertyKind::sequence
            && *consequent != sv::PropertyKind::vacuous) {
            if (!tree_ok(tree_ok, plan.root)) {
                return std::nullopt;
            }
            break;
        }
        used.push_back(root.sequence);
        if (*consequent == sv::PropertyKind::sequence) {
            used.push_back(plan.properties[root.children[0]].sequence);
        }
        break;
    }
    default:
        if (!tree_ok(tree_ok, plan.root)) {
            return std::nullopt;
        }
        break;
    }
    const auto resolved = [&](const sv::Bound& bound, std::int64_t& out,
                              std::int32_t& slot) {
        switch (bound.mode) {
        case sv::Bound::Mode::literal:
            out = bound.value + bound.offset;
            return true;
        case sv::Bound::Mode::unbounded:
            out = std::numeric_limits<std::int64_t>::max();
            return true;
        case sv::Bound::Mode::slot:
            // Read from the block's bounds region (per-instance constants).
            out = bound.offset;
            slot = static_cast<std::int32_t>(bound.value);
            return bound.value >= 0
                && static_cast<std::size_t>(bound.value) < operation.bounds.size();
        }
        return false;
    };
    SvaNativePlan native;
    if (!sva_native_locals(plan, native)) {
        reason = "plan";
        return std::nullopt;
    }
    const auto expressions = plan.expressions.size();
    std::uint32_t base = 0U;
    for (std::size_t index = 0U; index < plan.sequences.size(); ++index) {
        const auto& sequence = plan.sequences[index];
        SvaNativeSequence compiled;
        compiled.state_base = base;
        base += static_cast<std::uint32_t>(sequence.code.size());
        if (std::ranges::find(used, static_cast<std::uint32_t>(index)) == used.end()) {
            native.sequences.push_back(std::move(compiled));
            continue;
        }
        // A thread's local variables follow its repetition counters.
        compiled.counters = sequence.counters + native.locals_words;
        compiled.locals_base = sequence.counters;
        for (const auto& instruction : sequence.code) {
            switch (instruction.op) {
            case sv::Op::check:
            case sv::Op::delay:
            case sv::Op::fork:
            case sv::Op::jump:
            case sv::Op::counter_set:
            case sv::Op::counter_branch:
            case sv::Op::counter_increment:
            case sv::Op::match:
                break;
            case sv::Op::throughout_begin:
            case sv::Op::throughout_end:
                break;
            case sv::Op::first_match_begin:
            case sv::Op::first_match_end:
                break;
            case sv::Op::join_begin:
            case sv::Op::join_end:
                break;
            case sv::Op::check_expression:
                if (instruction.a >= expressions) {
                    reason = "plan";
                    return std::nullopt;
                }
                break;
            case sv::Op::assign:
                if (instruction.a >= plan.locals.size() || instruction.b >= expressions
                    || native.expression_target[instruction.b] != instruction.a + 1U) {
                    reason = "plan";
                    return std::nullopt;
                }
                break;
            case sv::Op::call:
                if (instruction.a >= plan.calls) {
                    reason = "plan";
                    return std::nullopt;
                }
                break;
            case sv::Op::clock:
                if (plan.clock_guards.empty() || instruction.a >= plan.clock_guards.size()) {
                    reason = "plan";
                    return std::nullopt;
                }
                break;
            case sv::Op::instance_begin:
            case sv::Op::instance_end:
                // The bounds of a sequence instance (39.4.2): `a` the plan's
                // instance, `b` the thread counter of its evaluation.
                if (instruction.a >= plan.instances.size()
                    || !plan.instances[instruction.a].sequence
                    || instruction.b >= sequence.counters) {
                    reason = "plan";
                    return std::nullopt;
                }
                break;
            }
            SvaNativeStep step { instruction.op, instruction.a, instruction.b,
                instruction.c, 0, 0, instruction.line, instruction.column };
            if (!resolved(instruction.lo, step.lo, step.lo_slot)
                || !resolved(instruction.hi, step.hi, step.hi_slot)) {
                reason = "plan";
                return std::nullopt;
            }
            if (instruction.op == sv::Op::join_end
                && (instruction.b > plan.local_sets.size()
                    || instruction.c > plan.local_sets.size())) {
                reason = "plan";
                return std::nullopt;
            }
            if (instruction.op == sv::Op::join_begin
                && (instruction.b > sequence.code.size() || instruction.c > sequence.code.size()
                    || instruction.a > 1U)) {
                reason = "plan";
                return std::nullopt;
            }
            if (instruction.op == sv::Op::throughout_begin
                && instruction.a >= (instruction.c == 1U ? expressions : plan.guards)) {
                reason = "plan";
                return std::nullopt;
            }
            if ((instruction.op == sv::Op::check && instruction.a >= plan.guards)
                || ((instruction.op == sv::Op::fork || instruction.op == sv::Op::jump)
                    && instruction.a > sequence.code.size())
                || (instruction.op == sv::Op::counter_branch
                    && (instruction.b > sequence.code.size()
                        || instruction.a >= sequence.counters))
                || ((instruction.op == sv::Op::counter_set
                        || instruction.op == sv::Op::counter_increment)
                    && instruction.a >= sequence.counters)) {
                reason = "plan";
                return std::nullopt;
            }
            compiled.code.push_back(step);
        }
        native.sequences.push_back(std::move(compiled));
    }
    for (const auto& property : plan.properties) {
        SvaNativeProperty compiled;
        compiled.kind = property.kind;
        compiled.overlapped = property.overlapped;
        compiled.synchronous = property.synchronous;
        compiled.strong = property.strong;
        // A multiclocked property's clock (16.13.3); 0 for a singly clocked
        // plan.
        if (property.clock != 0U && property.clock >= plan.clock_guards.size()) {
            reason = "plan";
            return std::nullopt;
        }
        compiled.clock = property.clock;
        compiled.sequence = property.sequence;
        compiled.child = property.children.empty()
            ? -1 : static_cast<std::int32_t>(property.children[0]);
        for (const auto child : property.children) {
            compiled.children.push_back(static_cast<std::int32_t>(child));
        }
        compiled.guard = property.guard;
        if ((property.kind == sv::PropertyKind::nexttime
                || property.kind == sv::PropertyKind::always
                || property.kind == sv::PropertyKind::eventually)
            && !resolved(property.lo, compiled.lo, compiled.lo_slot)) {
            reason = "plan";
            return std::nullopt;
        }
        if ((property.kind == sv::PropertyKind::always
                || property.kind == sv::PropertyKind::eventually)
            && !resolved(property.hi, compiled.hi, compiled.hi_slot)) {
            reason = "plan";
            return std::nullopt;
        }
        compiled.line = property.line;
        compiled.column = property.column;
        compiled.guard_expression = property.guard_expression;
        compiled.initializers = property.initializers;
        if (std::ranges::any_of(property.initializers, [&](const std::uint32_t expression) {
                return expression >= expressions || native.expression_target[expression] == 0U;
            })) {
            reason = "plan";
            return std::nullopt;
        }
        native.properties.push_back(compiled);
    }
    // The property instances each node is the evaluation of (39.4.2).
    for (std::size_t index = 0U; index < plan.instances.size(); ++index) {
        const auto& site = plan.instances[index];
        if (!site.sequence) {
            native.properties[site.node].instances.push_back(
                static_cast<std::uint32_t>(index));
        }
    }
    native.root = plan.root;
    native.every_match = plan.every_match && root.kind == sv::PropertyKind::sequence;
    if (!plan.clock_guards.empty()) {
        native.clock_guards = plan.clock_guards;
    }
    for (const auto& span : plan.guard_spans) {
        native.guard_positions.emplace_back(span.line, span.column);
    }
    return native;
}

} // namespace

std::optional<Interpreter::Impl::StaticKernel::CompiledBody>
Interpreter::Impl::StaticKernel::compile_once(const std::uint32_t member_index)
{
    const auto& member = members_[member_index];
    // A VHDL member compiles its whole operation stream (subprogram bodies
    // may follow the loop): it enters after its wait and leaves when it
    // reaches the wait (or the halt of a process without sensitivity). A
    // behavioral member also compiles its whole stream and enters at any
    // resume point (body.resume_entries).
    const bool behavioral = member.kind == StaticKernelMemberKind::behavioral;
    // A VHDL member (delta semantics); a mixed kernel holds both languages.
    const bool vhdl = member.vhdl;
    const bool whole = vhdl || behavioral;
    // Design note: VHDL behavioral processes (IEEE 1076-2019 11.3) on the
    // kernel's thread machinery. A process is one thread of a behavioral
    // member whose compiled body holds all of its operations; every wait is
    // a KOp::suspend that returns to the thread runner (run_thread), which
    // registers it in behavioral_boundary_op and resumes the body at the next
    // operation (body.resume_entries).
    //  - wait on S (10.2): WaitOn registers the signals' any-change
    //    sensitivity (wait_on); the wake lands in the next delta cycle
    //    (14.7.5.3) through vhdl_ready_threads_.
    //  - wait for T (10.2): WaitFor puts a deadline in vhdl_timers_, which
    //    expires in the update phase of its time (vhdl_timer_due); T = 0
    //    resumes in the next delta cycle.
    //  - wait until C / combined forms (10.2): WaitOn with a timeout
    //    (thread.deadline; timeout_origin keeps the first wait's deadline on
    //    a re-wait) and the loop back to the condition are ordinary branches
    //    in compiled code; a timeout's result register is written by
    //    run_thread when the thread resumes (set_thread_register).
    //  - zero-delay signal assignment (10.5.2.2): the store (KOp::store_vhdl,
    //    store_host) queues the transaction for the round's update phase
    //    (14.7.5.2, commit_round); a variable assignment is a register move.
    //  - delayed, transport, reject ... inertial and multi-element
    //    assignments (10.5.2.2, edit rules of the projected output waveform
    //    in 14.7.2): KOp::net_delay with sub 1 (execute_projected_write):
    //    the driver's waveform is kernel state (projected_sites_, a list of
    //    transactions per bit), edited by projected_edit; a transaction
    //    matures through a timer in vhdl_timers_ in the update phase of its
    //    time and writes the slot before the processes of that cycle run
    //    (collect_timers). A driver that has any such assignment sends all
    //    of its assignments of the signal through the waveform (a later one
    //    preempts the pending transactions); a host signal's assignment
    //    goes to the host's driver (write_host_projected).
    // Registers survive every suspension (one register file per member), so
    // no liveness is computed (live_at_entry stays empty), there is no
    // prologue entry and no specialization, and the first-run (fresh) path of
    // activation-style members does not apply.
    // A member that is not compiled whole runs [body_begin, body_end) and
    // the operations a family expansion appended (expand_family_accesses),
    // which the body reaches by jumps; the operations between are left out,
    // the exit operation at body_end ends the body.
    const bool expanded = !whole && member.family_expansion_begin != 0U
        && member.family_expansion_begin <= member.operations().size();
    const auto begin = whole ? 0U : member.body_begin;
    const auto end = whole || expanded
        ? static_cast<std::uint32_t>(member.operations().size())
        : member.body_end;
    const auto stop = member.body_end;
    const auto register_count = member.registers.size();
    const auto reject = [](const char* reason) -> CompileFailure {
        return CompileFailure { reason };
    };
    const auto kind_of = [&](const RegisterId reg) {
        return reg < member.register_kinds.size() ? member.register_kinds[reg]
                                                  : ValueKind::logic4;
    };
    // A recursive VHDL callable keeps real frames: its packed registers go
    // on the body's growable frame stack at each call (KOp::frame_push,
    // frame_pop); the lists are the pushes' (a pop names only what it keeps).
    // The callables whose frames also list strings, containers or private
    // arrays (storage_frames) save and restore those through the runtime,
    // which owns them (frame_storage).
    bool recursive_frames = false;
    std::map<std::uint32_t, std::vector<RegisterId>> frame_lists;
    std::set<std::uint32_t> storage_frames;
    if (whole) {
        // Automatic frames compile to nothing when each callable owns its
        // registers (native_isolated) and no call chain recurses.
        bool frames = false;
        for (std::uint32_t pc = 0U; pc < end; ++pc) {
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, CallableFramePush>) {
                    frames = true;
                    if (!op.native_isolated) {
                        throw reject("frame_not_isolated");
                    }
                    frame_lists.try_emplace(op.identity,
                        op.packed.begin(), op.packed.end());
                } else if constexpr (std::is_same_v<T, Call>) {
                    if (op.target >= end || op.return_target >= end) {
                        throw reject("call_target");
                    }
                }
            }, member.operations()[pc]);
        }
        if (frames) {
            recursive_frames = static_kernel_callables_recurse(member.operations(), end);
            if (recursive_frames) {
                // Any other language has no compiled frame yet. Strings,
                // containers and private arrays in a frame are a behavioral
                // member's (the static tiers take no string or container
                // registers): each activation gets its own (IEEE 1076-2019
                // 14.6 b), 4.3) through the push and pop (KOp::frame_push
                // and frame_pop sub 1).
                if (!vhdl) {
                    throw reject("recursive_call");
                }
                for (std::uint32_t pc = 0U; pc < end; ++pc) {
                    if (const auto* push = operation_get_if<CallableFramePush>(
                            &member.operations()[pc]);
                        push != nullptr
                        && (!push->strings.empty() || !push->containers.empty()
                            || member.private_frame(push->identity))) {
                        if (!behavioral) {
                            throw reject("recursive_frame_storage");
                        }
                        storage_frames.insert(push->identity);
                    }
                }
            }
        }
    }
    // 0. VHDL: operations the compiled entry never reaches (the process
    // prologue runs only in the first, reference-evaluated run) and constant
    // loads no later read can see are left out; they would otherwise give
    // registers conflicting widths.
    std::vector<std::uint8_t> skip(end, 0U);
    if (expanded) {
        for (auto pc = member.body_end; pc < member.family_expansion_begin; ++pc) {
            skip[pc] = 1U;
        }
    }
    std::vector<std::uint64_t> live_at_entry;
    // The creates that take their filler from the skipped constant load
    // before them (KOp::shaped shaped_fill_constant).
    std::vector<std::uint8_t> constant_fills;
    if (vhdl && !behavioral) {
        if (member.body_identity != nullptr) {
            const std::tuple key { member.body_identity, member.body_begin,
                member.body_end };
            // (A pure function of the key: concurrent compiles may both
            // compute it, and the first stored stays.)
            std::unique_lock shared { compile_shared_ };
            if (const auto found = prune_cache_.find(key);
                found != prune_cache_.end()) {
                skip = found->second.skip;
                live_at_entry = found->second.live_at_entry;
                constant_fills = found->second.constant_fills;
            } else {
                shared.unlock();
                prune_operations(member_index, skip, live_at_entry, &constant_fills);
                shared.lock();
                prune_cache_.emplace(key, PruneResult { skip, live_at_entry, constant_fills });
            }
        } else {
            prune_operations(member_index, skip, live_at_entry, &constant_fills);
        }
    }
    const auto constant_fill = [&](const std::uint32_t pc) {
        return pc < constant_fills.size() && constant_fills[pc] != 0U;
    };

    // 1. Flow-insensitive register widths.
    constexpr auto polymorphic = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> width(register_count, 0U);
    if (member.subprogram != no_slot) {
        // A shared subprogram program's interface registers take the
        // widths its invocations copy (SubprogramCopy::width); one the
        // lowering left unknown is a reference value (gate BF P1).
        for (const auto& [reg, value] : subprogram_interface_widths_[member.subprogram]) {
            if (reg < register_count) {
                width[reg] = value != 0U ? value : polymorphic;
            }
        }
    }
    const auto signal_width = [&](const SignalId signal) -> std::uint32_t {
        if (const auto slot = slot_of_signal_[signal]; slot != no_slot) {
            return slots_[slot].width;
        }
        if (const auto family = family_of_signal_[signal]; family != no_slot) {
            return families_[family].width;
        }
        return static_cast<std::uint32_t>(
            impl_.get_signal(signal).initial_value.width());
    };
    // The kernel ticks in one time unit of a $time or $stime query that is
    // computed inline (KOp::sva_sampled_load, aux 4; IEEE 1800-2023 20.3):
    // the unit and precision of the design unit, each the project resolution
    // when the unit has no timescale, as systemverilog_time_function takes
    // them ($realtime divides the time by them). Empty for a context the
    // library rejects, which keeps the library call.
    const auto time_query_ticks = [&](const SystemVerilogMath& op)
        -> std::optional<std::uint64_t> {
        // VHDL's NOW is $time without a timescale: the count of resolution
        // limits (IEEE 1076-2019 16.3).
        if (op.function != SystemVerilogMathFunction::Time
            && op.function != SystemVerilogMathFunction::Stime
            && op.function != SystemVerilogMathFunction::Realtime) {
            return std::nullopt;
        }
        const auto resolution = time_resolution_ != 0U
            ? time_resolution_ : impl_.time_format.resolution_femtoseconds;
        const auto unit = op.time_unit_femtoseconds != 0U
            ? op.time_unit_femtoseconds : resolution;
        const auto precision = op.time_precision_femtoseconds != 0U
            ? op.time_precision_femtoseconds : resolution;
        if (resolution == 0U || precision == 0U || unit % precision != 0U
            || precision % resolution != 0U) {
            return std::nullopt;
        }
        return unit / resolution;
    };
    // The ordinal of a directive among the member's SvaOperation sites: its
    // entry in the kernel's block table (sva_member_base_[member] + ordinal).
    const auto sva_site_ordinal = [&](const std::uint32_t site) {
        std::vector<std::uint32_t> sites;
        for (const auto& operation : member.operations()) {
            if (const auto* sva = operation_get_if<SvaOperation>(&operation);
                sva != nullptr && sva->kind != SvaKind::control
                && std::ranges::find(sites, sva->site) == sites.end()) {
                sites.push_back(sva->site);
            }
        }
        const auto found = std::ranges::find(sites, site);
        if (found == sites.end()) {
            throw reject("sva_site");
        }
        return static_cast<std::uint32_t>(found - sites.begin());
    };
    // The number of those directives (the blocks a KOp::sva_report scans).
    const auto sva_site_count = [&] {
        std::vector<std::uint32_t> sites;
        for (const auto& operation : member.operations()) {
            if (const auto* sva = operation_get_if<SvaOperation>(&operation);
                sva != nullptr && sva->kind != SvaKind::control
                && std::ranges::find(sites, sva->site) == sites.end()) {
                sites.push_back(sva->site);
            }
        }
        return static_cast<std::uint32_t>(sites.size());
    };
    // A concurrent assertion outcome or pending report is a kernel row
    // (KOp::sva_report); the registration and attempt-start reports, and
    // the other requests, run through the operation's helper.
    const auto sva_report_request = [](const HostRequest& request) {
        if (const auto* const outcome = std::get_if<SvaOutcomeRequest>(&request.request)) {
            return outcome->outcome != support::SvaOutcome::registration
                && outcome->outcome != support::SvaOutcome::start;
        }
        return std::holds_alternative<SvaPendingRequest>(request.request);
    };
    // A monitor's registration is static data the host reads before the run.
    const auto sva_registration = [](const HostRequest& request) {
        const auto* const outcome = std::get_if<SvaOutcomeRequest>(&request.request);
        return outcome != nullptr
            && outcome->outcome == support::SvaOutcome::registration;
    };
    const auto emit_sva_report = [&](KInst& inst, const std::uint32_t pc) {
        inst.op = KOp::sva_report;
        inst.x = pc;
        inst.y = 0U;
        inst.aux = sva_site_count();
        mark_sva_table(true);
    };
    // Private arrays are bound from the start; design memories bind at
    // ReadContainerObject.
    std::vector<std::uint32_t> container_of_register(
        member.container_registers.begin(), member.container_registers.end());
    // A rank-1 VHDL array the kernel holds as bit planes (KOp::shaped,
    // REPLAN R7 S1; plan_reference_containers left it the kernel's).
    const auto shaped_kernel_register = [&](const ContainerRegisterId id) {
        return id < container_of_register.size()
            && container_of_register[id] != no_container
            && containers_[container_of_register[id]].storage
                == StaticKernelContainerStorage::dynamic
            && (dynamic_headers_[containers_[container_of_register[id]].dynamic_header].flags
                   & dynamic_shaped_flag)
                != 0U;
    };
    const auto shaped_kernel_operation = [&](const Operation& operation) {
        bool all = true;
        bool any = false;
        static_kernel_container_operands(operation, [&](const ContainerRegisterId id) {
            const bool kernel = shaped_kernel_register(id);
            all = all && kernel;
            any = any || kernel;
        });
        if (any && !all) {
            // plan_reference_containers marks every register of an
            // operation it does not run natively.
            throw reject("shaped_mixed_formats");
        }
        return any;
    };
    // Registers that are the storage of the kernel dynamic object they bind.
    const auto dynamic_alias = dynamic_object_aliases(member);
    // The width of local variable `local` of the plan of the tick at `site`
    // (the lowering filled it in; 16.10).
    const auto sva_local_width = [&](const std::uint32_t site,
                                     const std::uint32_t local) -> std::uint32_t {
        for (const auto& operation : member.operations()) {
            const auto* sva = operation_get_if<SvaOperation>(&operation);
            if (sva == nullptr || sva->kind != SvaKind::tick || sva->site != site) {
                continue;
            }
            const auto plan = semantic::sva::decode(sva->plan);
            if (plan && local < plan->locals.size()) {
                return plan->locals[local].width;
            }
        }
        throw reject("operation");
    };
    // A resolution program's input register is set by the update commit
    // (run_resolver), never by the program: the values of its drivers, each
    // as wide as the signal, side by side (IEEE 1076-2019 4.6, 14.7.3.2).
    // A program resolves a fixed number of drivers (the declared drivers, or
    // a guarded signal's variant for k connected ones); the program that
    // takes the count at run time keeps an input of no static width.
    if (member.resolver) {
        if (!resolver_inputs_) {
            auto& inputs = resolver_inputs_.emplace();
            for (const auto& [signal, resolver] : impl_.vhdl_resolvers) {
                const auto element = static_cast<std::uint32_t>(
                    impl_.get_signal(signal).initial_value.width());
                if (!resolver.drivers.empty()) {
                    inputs.emplace(resolver.process,
                        std::pair { resolver.input,
                            element
                                * static_cast<std::uint32_t>(
                                    resolver.drivers.size()) });
                } else if (resolver.systemverilog_nettype) {
                    // A nettype's function over no drivers takes an empty
                    // array (IEEE 1800-2023 6.7.3); its input keeps one
                    // unused element.
                    inputs.emplace(resolver.process,
                        std::pair { resolver.input, element });
                }
                if (resolver.driving_resolver
                    && !resolver.driving_drivers.empty()) {
                    inputs.emplace(resolver.driving_resolver->process,
                        std::pair { resolver.driving_resolver->input,
                            element
                                * static_cast<std::uint32_t>(
                                    resolver.driving_drivers.size()) });
                }
                const auto* dynamic = resolver.dynamic_variant();
                for (std::size_t count = 1U; count < resolver.variants.size();
                     ++count) {
                    const auto& variant = resolver.variants[count];
                    if (&variant != dynamic
                        && variant.process
                            != std::numeric_limits<ProcessId>::max()) {
                        inputs.emplace(variant.process,
                            std::pair { variant.input,
                                element * static_cast<std::uint32_t>(count) });
                    }
                }
            }
        }
        if (const auto found = resolver_inputs_->find(member.process);
            found != resolver_inputs_->end()
            && found->second.first < register_count) {
            width[found->second.first] = found->second.second;
        }
    }
    // A reference-format container register (dynamic_containers_reason):
    // the generic bridge's results from it have their registers' own widths.
    const auto reference_register = [&](const ContainerRegisterId id) {
        return member.generic_container(id);
    };
    // Its type: the reference value's, the kernel array's, else the
    // program's declaration of the register.
    const auto& program_container_types
        = member.subprogram != no_slot
        ? ProcessProgramView { impl_.processes.program_view(member.process),
              *impl_.subprograms[member.subprogram] }
              .container_register_types()
        : impl_.processes.program_view(member.process).container_register_types();
    const auto register_type = [&](const ContainerRegisterId id) -> const ContainerType* {
        if (member.dynamic_container(id)) {
            return &member.dynamic_containers[id]->type;
        }
        if (id < member.container_registers.size()
            && member.container_registers[id] != no_container) {
            return &containers_[member.container_registers[id]].type;
        }
        return id < program_container_types.size() ? &program_container_types[id] : nullptr;
    };
    // An element's width (ContainerRead, PopContainer), or with `members`
    // the leaf's an aggregate member path selects (ContainerAggregateRead).
    const auto element_width = [&](const ContainerRegisterId id,
                                   const std::vector<std::uint32_t>& members) -> std::uint32_t {
        const auto* type = register_type(id);
        for (const auto index : members) {
            if (type == nullptr || index >= type->element_types.size()) {
                return 0U;
            }
            type = &type->element_types[index];
        }
        return type != nullptr ? type->element_width : 0U;
    };
    bool changed = true;
    std::uint32_t defining = 0U;
    // A register's width only moves from unknown to a width to polymorphic,
    // so the passes end.
    while (changed) {
        changed = false;
        const auto define = [&](const RegisterId reg, const std::uint32_t value) {
            if (reg >= register_count) {
                throw reject("register_range");
            }
            if (value == 0U || width[reg] == polymorphic) {
                return;
            }
            if (width[reg] == 0U) {
                width[reg] = value;
                changed = true;
            } else if (width[reg] != value) {
                // A register holding values of several widths (a shared
                // subprogram result, for example) is kept as a reference
                // value; every instruction touching it runs generically.
                if (!vhdl) {
                    throw reject("width_conflict");
                }
                if (profile_ && value != polymorphic) {
                    std::string name = impl_.processes.program_view(member.process).name();
                    std::erase_if(name, [](const char c) {
                        return std::isdigit(static_cast<unsigned char>(c)) != 0;
                    });
                    const std::scoped_lock shared { compile_shared_ };
                    ++profile_generic_ops_["polymorphic " + name + " r"
                        + std::to_string(reg) + " " + std::to_string(width[reg])
                        + "/" + std::to_string(value) + " at "
                        + std::to_string(defining)];
                }
                width[reg] = polymorphic;
                changed = true;
            }
        };
        const auto of = [&](const RegisterId reg) -> std::uint32_t {
            if (reg >= register_count) {
                throw reject("register_range");
            }
            return width[reg];
        };
        for (std::uint32_t pc = begin; pc < end; ++pc) {
            if (skip[pc] != 0U) {
                continue;
            }
            defining = pc;
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, LoadConstant>) {
                    define(op.destination,
                        static_cast<std::uint32_t>(op.value.width()));
                } else if constexpr (std::is_same_v<T, CopyRegister>
                    || std::is_same_v<T, UnaryNot>
                    || std::is_same_v<T, ConvertToTwoState>) {
                    define(op.destination, of(op.source));
                } else if constexpr (std::is_same_v<T, ReadSignal>) {
                    define(op.destination, sampled_read_width(op, signal_width(op.signal.id())));
                } else if constexpr (std::is_same_v<T, SignalEvent>
                    || std::is_same_v<T, SignalActive>) {
                    define(op.destination, 1U);
                } else if constexpr (std::is_same_v<T, SignalLastEvent>
                    || std::is_same_v<T, SignalLastActive>) {
                    // Elapsed ticks (IEEE 1076-2019 16.2.4).
                    define(op.destination, 64U);
                } else if constexpr (std::is_same_v<T, SignalLastValue>) {
                    define(op.destination, op.selection
                        ? op.selection->width : signal_width(op.signal.id()));
                } else if constexpr (std::is_same_v<T, VhdlShaped>) {
                    // The packed value a VHDL array operation writes (the
                    // generic bridge runs it, execute_container_operation):
                    // its context's width, a BOOLEAN for "=", or the
                    // register's own width for an attribute without one
                    // (64 when that is none) and a NUMERIC_STD relation.
                    using Shaped = VhdlShapedOperation;
                    const auto allocated = static_cast<std::uint32_t>(
                        op.value < member.registers.size()
                            ? member.registers[op.value].width() : 0U);
                    switch (op.operation) {
                    case Shaped::equal:
                    case Shaped::equal_packed:
                        define(op.value, 1U);
                        break;
                    case Shaped::query:
                        define(op.value, op.width != 0U ? op.width
                                : allocated != 0U       ? allocated
                                                        : 64U);
                        break;
                    case Shaped::numeric:
                    case Shaped::numeric_relation:
                        // The NUMERIC_STD status the bridge writes: the
                        // register's own width, 64 when it has none
                        // (execute_container_operation).
                        define(op.value, allocated != 0U ? allocated : 64U);
                        break;
                    case Shaped::element_read:
                    case Shaped::to_packed:
                    case Shaped::to_result:
                    case Shaped::slice_read:
                    case Shaped::slice_result:
                        // Without a context width the value's width is the
                        // array's at run time: a reference value every
                        // instruction touching it runs generically.
                        if (!vhdl_shaped_result_is_container(op)) {
                            define(op.value, op.width != 0U ? op.width : polymorphic);
                        }
                        break;
                    default:
                        break;
                    }
                } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                    // The results a shared subprogram program's invocation
                    // copies back, at their interface widths (gate BF P1).
                    for (const auto& copy : op.copies) {
                        if (copy.kind == SubprogramRegisterKind::packed && copy.out) {
                            define(copy.caller,
                                copy.width != 0U ? copy.width : polymorphic);
                        }
                    }
                } else if constexpr (std::is_same_v<T, VitalTimingCheck>) {
                    // E2 K1: the violation flag (KOp::vital_check).
                    define(op.destination, 1U);
                } else if constexpr (std::is_same_v<T, VitalMemoryDeclare>) {
                    // E2 K1: the memory handle (KOp::vital_memory).
                    define(op.destination, 32U);
                } else if constexpr (std::is_same_v<T, VhdlAssertApi>) {
                    // KOp::vhdl_assert: the BOOLEAN of IsVhdlAssertFailed,
                    // GetVhdlAssertEnable and SetVhdlAssertFormat's Valid,
                    // the INTEGER count of GetVhdlAssertCount and the
                    // SEVERITY_LEVEL of GetVhdlReadSeverity, as
                    // run_vhdl_assert_api writes them (IEEE 1076-2019
                    // 16.5.6).
                    if (op.destination) {
                        define(*op.destination,
                            op.kind == VhdlAssertApiKind::get_count ? 64U
                                : op.kind == VhdlAssertApiKind::get_read_severity
                                ? 2U
                                : 1U);
                    }
                    if (op.valid) {
                        define(*op.valid, 1U);
                    }
                } else if constexpr (std::is_same_v<T, VhdlPslApi>) {
                    // KOp::vhdl_assert: a std.env PSL query's BOOLEAN
                    // (IEEE 1076-2019 16.5.8), as run_vhdl_psl_api writes it.
                    if (op.destination) {
                        define(*op.destination, 1U);
                    }
                } else if constexpr (std::is_same_v<T, SvaOperation>) {
                    // The outcome count or outcome code (run_sva); a local
                    // variable's read has the local's width, which the
                    // tick's plan of the site holds (IEEE 1800-2023 16.10).
                    define(op.result, op.kind == SvaKind::local
                            ? sva_local_width(op.site, op.guard_count)
                            : 32U);
                } else if constexpr (std::is_same_v<T, WaitOn>) {
                    // A VHDL wait with a timeout (IEEE 1076-2019 10.2): the
                    // thread runner writes the one-bit timed-out flag when
                    // the thread resumes (run_thread).
                    if (op.timeout_result) {
                        define(*op.timeout_result, 1U);
                    }
                } else if constexpr (std::is_same_v<T, Binary>) {
                    define(op.destination,
                        comparison(op.operation) ? 1U : of(op.lhs));
                } else if constexpr (std::is_same_v<T, Reduction>
                    || std::is_same_v<T, LogicalNot>
                    || std::is_same_v<T, LogicalBinary>
                    || std::is_same_v<T, DynamicExtract>) {
                    define(op.destination, 1U);
                } else if constexpr (std::is_same_v<T, Shift>) {
                    define(op.destination, of(op.value));
                } else if constexpr (std::is_same_v<T, Extract>
                    || std::is_same_v<T, DynamicPartSelect>
                    || std::is_same_v<T, Concatenate>) {
                    define(op.destination, op.width);
                } else if constexpr (std::is_same_v<T, Insert>
                    || std::is_same_v<T, DynamicInsert>
                    || std::is_same_v<T, DynamicPartInsert>) {
                    define(op.destination, of(op.target));
                } else if constexpr (std::is_same_v<T, ConditionalSelect>) {
                    define(op.destination, of(op.when_true));
                    define(op.destination, of(op.when_false));
                } else if constexpr (std::is_same_v<T, IntegerBinary>) {
                    define(op.destination, of(op.lhs));
                } else if constexpr (std::is_same_v<T, IntegerUnary>) {
                    define(op.destination, of(op.source));
                } else if constexpr (std::is_same_v<T, PlusArgSelect>
                    || std::is_same_v<T, RandomValue>
                    || std::is_same_v<T, CountOnes>
                    || std::is_same_v<T, CountBits>) {
                    define(op.destination, 32U);
                } else if constexpr (std::is_same_v<T, SystemVerilogMath>) {
                    // The time queries (IEEE 1800-2023 20.3): $stime is 32
                    // bits, $time 64 and $realtime a 64-bit real payload.
                    // The others (20.8, 20.9): $rtoi an int, the
                    // shortreal results 32 bits, every other result a
                    // 64-bit real payload (systemverilog_math_payload).
                    define(op.destination,
                        op.function == SystemVerilogMathFunction::Stime
                                || op.function == SystemVerilogMathFunction::Rtoi
                                || op.function
                                    == SystemVerilogMathFunction::BitsToShortReal
                                || op.function
                                    == SystemVerilogMathFunction::ShortRealToBits
                            ? 32U
                            : 64U);
                } else if constexpr (std::is_same_v<T, SystemVerilogScalarBinary>) {
                    // systemverilog_scalar_binary_payload: a comparison is
                    // one bit, a conversion to an integral a 64-bit value;
                    // other results are the payload of their kind, which an
                    // arithmetic result without a declared kind only has at
                    // run time (the member then runs uncompiled).
                    const auto payload = [](const SystemVerilogScalarKind kind) {
                        return kind == SystemVerilogScalarKind::ShortReal ? 32U
                            : kind == SystemVerilogScalarKind::Real
                                || kind == SystemVerilogScalarKind::Realtime
                                || kind == SystemVerilogScalarKind::Time
                                || kind == SystemVerilogScalarKind::Chandle
                            ? 64U
                            : 0U;
                    };
                    if (op.operation >= SystemVerilogScalarBinaryOperator::Equal
                        && op.operation != SystemVerilogScalarBinaryOperator::Convert) {
                        define(op.destination, 1U);
                    } else if (op.operation == SystemVerilogScalarBinaryOperator::Convert
                        && op.result_kind == SystemVerilogScalarKind::None) {
                        define(op.destination, 64U);
                    } else {
                        define(op.destination, payload(op.result_kind));
                    }
                } else if constexpr (std::is_same_v<T, StringMethod>) {
                    // The integer results of the methods (execute_string_
                    // method): 32 bits, or the 64-bit payload of a real or a
                    // VHDL T'VALUE.
                    using M = StringMethodOperator;
                    const auto method = op.operation;
                    if (method == M::getc || method == M::compare
                        || method == M::icompare || method == M::atoi
                        || method == M::atohex || method == M::atooct
                        || method == M::atobin) {
                        define(op.destination, 32U);
                    } else if (method == M::atoreal
                        || method == M::vhdl_enumeration_value
                        || method == M::vhdl_physical_value
                        || method == M::vhdl_integer_value) {
                        define(op.destination, 64U);
                    }
                } else if constexpr (std::is_same_v<T, StringLength>
                    || std::is_same_v<T, StringIndex>) {
                    define(op.destination, 32U);
                } else if constexpr (std::is_same_v<T, CompareStrings>) {
                    define(op.destination, 1U);
                } else if constexpr (std::is_same_v<T, FileOpen>
                    || std::is_same_v<T, FileClose>
                    || std::is_same_v<T, FileEndOfFile>
                    || std::is_same_v<T, FileReadLine>
                    || std::is_same_v<T, FileErrorStatus>
                    || std::is_same_v<T, FileScan>
                    || std::is_same_v<T, FilePosition>
                    || std::is_same_v<T, FileBinaryRead>) {
                    // The count, status and target registers the reference's
                    // run_file stores, with the widths of their values.
                    std::vector<WrittenRegister> written;
                    operation_written_registers_of(op, written);
                    for (const auto& result : written) {
                        if (result.width != 0U) {
                            define(result.reg, result.width);
                        }
                    }
                } else if constexpr (std::is_same_v<T, Call>) {
                    if (op.stack.capacity != 0U) {
                        define(op.stack.pointer, 32U);
                        for (std::uint32_t entry = 0U; entry < op.stack.capacity;
                             ++entry) {
                            define(op.stack.entries + entry, 32U);
                        }
                    }
                } else if constexpr (std::is_same_v<T, ReadContainerObject>) {
                    if (reference_register(op.destination)) {
                        return;
                    }
                    if (op.destination >= container_of_register.size()
                        || member_object(member, op.object) >= container_of_object_.size()
                        || container_of_object_[member_object(member, op.object)] == no_container) {
                        throw reject("container_binding");
                    }
                    auto& bound = container_of_register[op.destination];
                    const auto container = container_of_object_[member_object(member, op.object)];
                    // A slot object (bridged_object) bound into a kernel
                    // container: the slot's fields unpacked into it.
                    const bool unpacked = bridged_object(container)
                        && (containers_[container].type.element_kind
                                == ContainerElementKind::Aggregate
                            || (bound != no_container
                                && containers_[bound].storage
                                    == StaticKernelContainerStorage::dynamic));
                    if (containers_[container].storage
                            == StaticKernelContainerStorage::dynamic
                        || unpacked) {
                        // The object's storage, or the register's own copy
                        // the binding fills (KOp::dyn copy).
                        if (bound == no_container
                            || !(containers_[bound].type == containers_[container].type)) {
                            throw reject("dyn_binding");
                        }
                        if (op.destination < dynamic_alias.size()
                            && dynamic_alias[op.destination] != 0U
                            && !unpacked) {
                            bound = container;
                        }
                        return;
                    }
                    if (bound != no_container && bound != container) {
                        throw reject("container_rebinding");
                    }
                    bound = container;
                } else if constexpr (std::is_same_v<T, ContainerRead>) {
                    if (reference_register(op.source)) {
                        define(op.destination, element_width(op.source, { }));
                        return;
                    }
                    if (op.source >= container_of_register.size()
                        || container_of_register[op.source] == no_container) {
                        return;
                    }
                    define(op.destination, static_cast<std::uint32_t>(
                        containers_[container_of_register[op.source]]
                            .type.element_width));
                } else if constexpr (std::is_same_v<T, ClassAllocate>
                    || std::is_same_v<T, MailboxCreate>
                    || std::is_same_v<T, SemaphoreCreate>
                    || std::is_same_v<T, ProcessSelf>) {
                    // A class, mailbox, semaphore or process handle is 64
                    // bits (run_class_operation, run_synchronization, 9.7).
                    define(op.destination, 64U);
                } else if constexpr (std::is_same_v<T, ProcessStatusQuery>) {
                    // A status ordinal (9.7) of a 64-bit handle.
                    define(op.destination, 32U);
                    define(op.source, 64U);
                } else if constexpr (std::is_same_v<T, CoverageQuery>) {
                    // A coverage percentage is a real (19.8).
                    define(op.destination, 64U);
                } else if constexpr (std::is_same_v<T, CoverageOption>) {
                    // An integral covergroup option is an int (19.10).
                    if (!support::coverage_option_string(op.option)) {
                        define(op.value, 32U);
                    }
                } else if constexpr (std::is_same_v<T, ProcessGetRandState>
                    || std::is_same_v<T, ProcessSetRandState>) {
                    define(op.source, 64U);
                } else if constexpr (std::is_same_v<T, ProcessSrandom>) {
                    define(op.source, 64U);
                    define(op.seed, 32U);
                } else if constexpr (std::is_same_v<T, MailboxGet>) {
                    // A packed message has the mailbox's element width; a
                    // try_get/try_peek result is an int (run_synchronization).
                    if (op.element_kind == MailboxElementKind::packed) {
                        define(op.destination, op.element_width);
                    }
                    if (op.result) {
                        define(*op.result, 32U);
                    }
                    define(op.receiver, 64U);
                } else if constexpr (std::is_same_v<T, MailboxPut>
                    || std::is_same_v<T, SemaphoreGet>) {
                    if (op.result) {
                        define(*op.result, 32U);
                    }
                    define(op.receiver, 64U);
                } else if constexpr (std::is_same_v<T, MailboxNum>) {
                    define(op.destination, 32U);
                    define(op.receiver, 64U);
                } else if constexpr (std::is_same_v<T, SemaphorePut>) {
                    define(op.receiver, 64U);
                } else if constexpr (std::is_same_v<T, DynamicEvent>) {
                    // An event handle is 64 bits; triggered is one bit.
                    if (op.operation == DynamicEventOperation::create) {
                        define(op.destination, 64U);
                    } else if (op.operation == DynamicEventOperation::triggered
                        || op.operation == DynamicEventOperation::count) {
                        define(op.destination,
                            op.operation == DynamicEventOperation::count
                                ? 64U : 1U);
                        define(op.receiver, 64U);
                    } else {
                        define(op.receiver, 64U);
                    }
                } else if constexpr (std::is_same_v<T, RandomDistribution>) {
                    // $dist_* returns an integer and writes the seed
                    // variable back (IEEE 1800-2023 20.14.2;
                    // execute_random_distribution).
                    define(op.destination, 32U);
                    define(op.seed, 32U);
                } else if constexpr (std::is_same_v<T, ClassPropertyRead>
                    || std::is_same_v<T, ClassStaticPropertyRead>) {
                    // The property's value at the read's width
                    // (resize_class_value), through a 64-bit handle.
                    define(op.destination, op.width);
                    if constexpr (std::is_same_v<T, ClassPropertyRead>) {
                        define(op.receiver, 64U);
                    }
                } else if constexpr (std::is_same_v<T, ClassPropertyWrite>) {
                    define(op.receiver, 64U);
                } else if constexpr (std::is_same_v<T, ContainerAggregateRead>) {
                    if (reference_register(op.source)) {
                        define(op.destination, element_width(op.source, op.members));
                        return;
                    }
                    // A flat aggregate's member: its leaf's width.
                    if (op.source < container_of_register.size()
                        && container_of_register[op.source] != no_container) {
                        const auto& type = containers_[container_of_register[op.source]].type;
                        if (static_kernel_detail::flat_aggregate_type(type)) {
                            if (const auto leaf = static_kernel_detail::aggregate_leaf(
                                    type, op.members)) {
                                define(op.destination, leaf->type->element_width);
                            }
                        }
                    }
                } else if constexpr (std::is_same_v<T, PopContainer>) {
                    if (reference_register(op.target)) {
                        define(op.destination, element_width(op.target, { }));
                        return;
                    }
                    // A kernel queue's element (KOp::dyn).
                    if (op.target < container_of_register.size()
                        && container_of_register[op.target] != no_container) {
                        define(op.destination, static_cast<std::uint32_t>(
                            containers_[container_of_register[op.target]]
                                .type.element_width));
                    }
                } else if constexpr (std::is_same_v<T, ContainerSize>
                    || std::is_same_v<T, ContainerExists>
                    || std::is_same_v<T, TraverseContainer>) {
                    // size(), num(), exists() and the traversals return an
                    // int (IEEE 1800-2023 7.5.2, 7.9.1 - 7.9.7, 7.10.2.1).
                    define(op.destination, 32U);
                    if constexpr (std::is_same_v<T, TraverseContainer>) {
                        // The key a traversal of a reference-format
                        // register writes (the generic bridge).
                        if (!op.string_index && reference_register(op.source)) {
                            if (const auto* type = register_type(op.source)) {
                                define(op.index, type->index_width);
                            }
                        }
                    }
                } else if constexpr (std::is_same_v<T, CompareContainers>) {
                    // Array equality is one bit (7.12.2, 11.4.5).
                    define(op.destination, 1U);
                } else if constexpr (std::is_same_v<T, ContainerBitstream>) {
                    // A bit stream's packed target takes `slice` bits.
                    if (op.operation == ContainerBitstreamOperation::to_value
                        || op.operation == ContainerBitstreamOperation::take_value) {
                        define(op.value, op.slice);
                    }
                } else if constexpr (std::is_same_v<T, ContainerReduction>) {
                    // A reduction is of the element type (7.12.3).
                    if (op.source < container_of_register.size()
                        && container_of_register[op.source] != no_container) {
                        define(op.destination, static_cast<std::uint32_t>(
                            containers_[container_of_register[op.source]]
                                .type.element_width));
                    }
                }
            }, member.operations()[pc]);
        }
    }

    static const char* const widths_dump = std::getenv("FSIM_KERNEL_WIDTHS");
    if (const char* dump = widths_dump) {
        const auto name = impl_.processes.program_view(member.process).name();
        if (name.find(dump) != std::string::npos) {
            std::cerr << "fsim-kernel-widths: " << name;
            for (std::size_t reg = 0U; reg < register_count; ++reg) {
                std::cerr << ' ' << reg << ':'
                          << (width[reg] == polymorphic ? std::string { "P" }
                                                       : std::to_string(width[reg]));
            }
            std::cerr << '\n';
        }
    }
    // Null-range registers (IEEE 1076-2019 5.3.2.2: an array with a null range
    // has no elements): registers without a width whose every definition
    // produces no bits (a constant, a signal read, a field or a
    // concatenation of width 0, or a copy of such a register). A register
    // without a width that anything else defines is an undefined one (the
    // member then runs uncompiled).
    std::vector<std::uint8_t> null_register(register_count, 0U);
    {
        std::vector<std::uint8_t> zero_defined(register_count, 0U);
        std::vector<RegisterId> reads;
        std::optional<RegisterId> written;
        for (RegisterId reg = 0U; reg < register_count; ++reg) {
            null_register[reg] = width[reg] == 0U ? 1U : 0U;
        }
        for (bool grew = true; grew;) {
            grew = false;
            std::ranges::fill(zero_defined, 0U);
            for (std::uint32_t pc = begin; pc < end; ++pc) {
                if (skip[pc] != 0U) {
                    continue;
                }
                complete_operation_registers(member.operations()[pc], reads, written);
                if (!written || *written >= register_count) {
                    continue;
                }
                const auto target = *written;
                bool zero = false;
                visit_operation([&](const auto& op) {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, LoadConstant>) {
                        zero = op.value.width() == 0U;
                    } else if constexpr (std::is_same_v<T, ReadSignal>) {
                        zero = op.kind == SignalReadKind::current && !op.clock
                            && !op.gate && signal_width(op.signal.id()) == 0U;
                    } else if constexpr (std::is_same_v<T, Extract>
                        || std::is_same_v<T, Concatenate>) {
                        zero = op.width == 0U;
                    } else if constexpr (std::is_same_v<T, CopyRegister>) {
                        zero = op.source < register_count
                            && null_register[op.source] != 0U;
                    }
                }, member.operations()[pc]);
                if (zero) {
                    zero_defined[target] = 1U;
                } else if (null_register[target] != 0U) {
                    null_register[target] = 0U;
                    grew = true;
                }
            }
        }
        for (RegisterId reg = 0U; reg < register_count; ++reg) {
            null_register[reg] = null_register[reg] != 0U && zero_defined[reg] != 0U
                ? 1U : 0U;
        }
    }
    {
        // A register no operation writes holds its initial value for the
        // whole run (a constant or a variable's default the body only
        // reads): its width is that value's. Unknown, it stopped the whole
        // member compiling (an invocation's operand without width: UVVM's
        // VVC command interpreters ran on the reference evaluator).
        std::vector<std::uint8_t> written_at_all(register_count, 0U);
        std::vector<WrittenRegister> writes;
        const auto& listed = std::as_const(member).operations();
        for (std::size_t at = 0U; at < listed.size(); ++at) {
            writes.clear();
            operation_written_registers(listed[at], writes);
            for (const auto& write : writes) {
                if (write.reg < register_count) {
                    written_at_all[write.reg] = 1U;
                }
            }
        }
        for (RegisterId reg = 0U; reg < register_count && reg < member.registers.size(); ++reg) {
            if (width[reg] == 0U && written_at_all[reg] == 0U) {
                const auto initial = static_cast<std::uint32_t>(member.registers[reg].width());
                if (initial != 0U) {
                    width[reg] = initial;
                }
            }
        }
        // A value of a type with one value (UVVM's t_void, an enumeration of
        // the one literal VOID: no bits) loads nothing: its register is
        // never written and has no initial value. Passed to a formal, it is
        // the formal's width of zeros (position 0, the one value).
        for (std::size_t at = 0U; at < listed.size(); ++at) {
            if (const auto* invoke = operation_get_if<InvokeSubprogram>(&listed[at])) {
                for (const auto& copy : invoke->copies) {
                    if (copy.kind == SubprogramRegisterKind::packed && !copy.out
                        && copy.caller < register_count && width[copy.caller] == 0U
                        && written_at_all[copy.caller] == 0U && copy.width != 0U
                        && (copy.caller >= member.registers.size()
                            || member.registers[copy.caller].width() == 0U)) {
                        width[copy.caller] = copy.width;
                    }
                }
            }
        }
    }
    if (profile_) {
        std::size_t wide_ops = 0U;
        std::size_t total_ops = 0U;
        for (std::uint32_t pc = begin; pc < end; ++pc) {
            bool wide = false;
            visit_operation([&](const auto& op) {
                if constexpr (requires { op.destination; }) {
                    if constexpr (std::is_integral_v<
                                      std::decay_t<decltype(op.destination)>>) {
                        wide = op.destination < register_count
                            && width[op.destination] > 64U;
                    }
                }
            }, member.operations()[pc]);
            wide_ops += wide ? 1U : 0U;
            ++total_ops;
        }
        if (wide_ops != 0U) {
            const std::scoped_lock shared { compile_shared_ };
            ++wide_members_;
            wide_member_ops_ += wide_ops;
            wide_member_total_ops_ += total_ops;
        }
    }
    // 2. Translate.
    CompiledBody body;
    // A body that loads a constant with weak elements carries weak masks
    // even where the design holds none: its own compares and logic read the
    // constant exactly (design_may_hold_weak counts only the constants that
    // leave such operations; a weak literal also keeps the body off two-state
    // code, unknown_constant).
    body.weak = design_may_hold_weak()
            || std::ranges::any_of(member.operations(), [](const Operation& operation) {
                   const auto* load = operation_get_if<LoadConstant>(&operation);
                   return load != nullptr && has_weak_codes(load->value);
               })
        ? 1U : 0U;
    // VHDL calls on the runtime-owned stack use a growable stack in the
    // body (NativeCallStack); the register file holds its depth word.
    if (whole && std::ranges::any_of(member.operations(), [](const Operation& op) {
            const auto* call = operation_get_if<Call>(&op);
            return call != nullptr && call->stack.capacity == 0U;
        })) {
        body.call_stack_base = static_cast<std::uint32_t>(width.size());
        width.resize(width.size() + 1U, 32U);
    }
    if (recursive_frames) {
        // A recursive callable's frame listing container registers saves
        // their bindings and reference-format values through the runtime
        // (storage_frames, frame_storage), reference-format and rebound
        // registers (Member::reference_containers) among them.
        body.frame_stack_base = static_cast<std::uint32_t>(width.size());
        width.resize(width.size() + 1U, 32U);
    }
    body.registers.assign(width.size(), { });
    body.register_widths.assign(width.begin(), width.end());
    body.containers = container_of_register;
    std::uint32_t translating = 0U;
    // Per instruction from begin: a STRING element read its index check
    // proves within the string (filled before the translation loop).
    std::vector<std::uint8_t> index_proven;
    const auto narrow = [&](const RegisterId reg) -> std::uint32_t {
        if (reg >= register_count || width[reg] == 0U || width[reg] > 64U) {
            if (profile_) {
                compile_failure_detail_ = "reg=" + std::to_string(reg) + " width="
                    + std::to_string(reg < register_count ? width[reg] : 0U)
                    + " op_index=" + std::to_string(
                        member.operations()[translating].storage.index())
                    + " pc=" + std::to_string(translating);
            }
            throw reject("register_width");
        }
        return reg;
    };
    const auto w = [&](const RegisterId reg) { return width[narrow(reg)]; };
    // KOp::dyn for an operation on a kernel queue or dynamic array (storage
    // dynamic, hold_dynamic_containers); false when the operation's
    // container is not one. The reference's static checks (element widths,
    // queue methods on a queue) reject here, so the reference reports them.
    const auto dyn_container = [&](const ContainerRegisterId id) {
        return id < container_of_register.size()
                && container_of_register[id] != no_container
                && containers_[container_of_register[id]].storage
                    == StaticKernelContainerStorage::dynamic
            ? container_of_register[id]
            : no_container;
    };
    const auto string_count = member.string_scratch != no_slot
        ? member.string_scratch : static_cast<std::uint32_t>(member.strings.size());
    const auto emit_dyn_operation = [&](KInst& inst, const auto& op) -> bool {
        using T = std::decay_t<decltype(op)>;
        const auto set = [&](const DynOp sub, const std::uint32_t container) {
            inst.op = KOp::dyn;
            inst.sub = static_cast<std::uint8_t>(sub);
            inst.aux = container;
            inst.z = no_container;
            inst.offset = static_cast<std::uint32_t>(
                containers_[container].type.element_width);
            // Generated code's layout choice (dyn_layout_*).
            const auto& type = containers_[container].type;
            inst.imm_a = (type.associative ? static_kernel_detail::dyn_layout_associative : 0U)
                | (type.associative && !type.string_indices && type.signed_indices
                        ? static_kernel_detail::dyn_layout_signed_keys : 0U)
                | (type.sparse ? static_kernel_detail::dyn_layout_sparse : 0U)
                | (type.element_kind == ContainerElementKind::String
                        ? static_kernel_detail::dyn_layout_text : 0U)
                | (type.associative && type.string_indices
                        ? static_kernel_detail::dyn_layout_text_keys : 0U)
                | (type.signed_elements ? static_kernel_detail::dyn_layout_signed_elements
                                        : 0U);
            inst.imm_a |= fixed_layout(type);
            if (static_kernel_detail::wide_dynamic_type(type)) {
                inst.imm_a |= static_kernel_detail::dyn_layout_wide
                    | (type.logic9_elements ? static_kernel_detail::dyn_layout_wide_masks : 0U);
            }
            if (type.element_kind == ContainerElementKind::Scalar) {
                inst.imm_a |= type.scalar_kind == SystemVerilogScalarKind::ShortReal
                    ? static_kernel_detail::dyn_layout_scalar_float
                    : type.scalar_kind == SystemVerilogScalarKind::Real
                        || type.scalar_kind == SystemVerilogScalarKind::Realtime
                    ? static_kernel_detail::dyn_layout_scalar_double
                    : static_kernel_detail::dyn_layout_scalar_bits;
            }
        };
        const auto sparse = [&](const std::uint32_t container) {
            return containers_[container].type.sparse;
        };
        // A dense fixed-size array (dyn_layout_fixed): indexed by its
        // declared range as a sparse array is.
        const auto fixed = [&](const std::uint32_t container) {
            return containers_[container].type.fixed && !containers_[container].type.sparse;
        };
        // A sparse array's index: a linear ordinal, or the declared range
        // (left in imm_b's low half).
        const auto sparse_index = [&](const std::uint32_t container,
                                      const RegisterId index, const bool linear) {
            const auto& type = containers_[container].type;
            inst.y = narrow(index);
            inst.width = w(index);
            if (linear) {
                inst.imm_a |= static_kernel_detail::dyn_layout_linear;
            }
            inst.imm_b = std::uint64_t { static_cast<std::uint32_t>(type.index_left) }
                | (std::uint64_t { static_cast<std::uint32_t>(type.index_right) } << 32U);
        };
        const auto element_width = [&](const std::uint32_t container) {
            return static_cast<std::uint32_t>(containers_[container].type.element_width);
        };
        const auto text = [&](const std::uint32_t container) {
            return containers_[container].type.element_kind == ContainerElementKind::String;
        };
        // A string register of the member's string file (hold_string_file).
        const auto string_register = [&](const StringRegisterId id) {
            if (member.string_file == no_slot || id >= string_count) {
                throw reject("dyn_string");
            }
            return id;
        };
        const auto queue = [&](const std::uint32_t container) {
            return containers_[container].type.queue;
        };
        const auto associative = [&](const std::uint32_t container) {
            return containers_[container].type.associative;
        };
        // The wide layout (dynamic_wide_flag), and a value register whose
        // words are its element image: a wide register of the element's
        // width with masks exactly when the elements are nine-valued (a
        // VHDL member's and a Logic9 register's wide registers have them).
        const auto wide = [&](const std::uint32_t container) {
            return static_kernel_detail::wide_dynamic_type(containers_[container].type);
        };
        const auto wide_value = [&](const std::uint32_t container, const RegisterId reg) {
            const auto& type = containers_[container].type;
            return reg < register_count && width[reg] == type.element_width
                && width[reg] > 64U && width[reg] != polymorphic;
        };
        const auto wide_register_masks = [&](const RegisterId reg) {
            return vhdl || kind_of(reg) == ValueKind::logic9
                ? static_kernel_detail::dyn_wide_register_masks : 0U;
        };
        // An associative array's key operand: an integral value of the
        // index type's width (associative_key's check).
        // A predicate graph into CompiledBody::predicate_words (dyn_graph);
        // its constants are of at most 64 bits.
        const auto graph = [&](const std::vector<ContainerPredicateNode>& nodes,
                               const char* reason) -> std::uint64_t {
            const auto begin = body.predicate_words.size()
                / static_kernel_detail::dyn_graph_node_words;
            for (const auto& node : nodes) {
                std::uint64_t a = 0U;
                std::uint64_t b = 0U;
                std::uint64_t constant_width = 0U;
                if (node.operation == ContainerPredicateOperator::constant) {
                    if (node.constant.width() == 0U || node.constant.width() > 64U
                        || node.constant.is_logic9()) {
                        throw reject(reason);
                    }
                    const auto low = node.constant.low_word();
                    a = low.aval;
                    b = low.bval;
                    constant_width = node.constant.width();
                }
                body.predicate_words.push_back(static_cast<std::uint64_t>(node.operation)
                    | static_cast<std::uint64_t>(node.value_kind) << 8U
                    | constant_width << 16U);
                body.predicate_words.push_back(
                    node.left | static_cast<std::uint64_t>(node.right) << 32U);
                body.predicate_words.push_back(node.third);
                body.predicate_words.push_back(a);
                body.predicate_words.push_back(b);
            }
            return static_kernel_detail::dyn_graph(begin, nodes.size());
        };
        // The key operand: a string register (z the string file) for string
        // keys, else a register of the index width.
        const auto key = [&](const std::uint32_t container, const RegisterId index,
                             const bool string_index, const bool linear_index,
                             const char* reason) {
            if (linear_index) {
                throw reject(reason);
            }
            if (containers_[container].type.string_indices) {
                if (!string_index) {
                    throw reject(reason);
                }
                inst.y = string_register(index);
                inst.z = member.string_file;
                inst.width = 0U;
                return;
            }
            if (string_index
                || w(index) != containers_[container].type.index_width) {
                throw reject(reason);
            }
            inst.y = narrow(index);
            inst.width = w(index);
        };
        if constexpr (std::is_same_v<T, ContainerStringRead>) {
            const auto container = dyn_container(op.source);
            if (container == no_container) {
                return false;
            }
            if (!text(container) || !op.members.empty()) {
                throw reject("dyn_text_read");
            }
            if (associative(container)) {
                set(DynOp::text_read, container);
                inst.offset = string_register(op.destination);
                inst.z = member.string_file;
                key(container, op.index, op.string_index, op.linear_index, "dyn_text_read");
                return true;
            }
            if (fixed(container)) {
                // A dense fixed-size array of strings (IEEE 1800-2023 7.4):
                // a declared index, as the reference's fixed_offset takes it.
                if (op.string_index || op.linear_index) {
                    throw reject("dyn_text_read");
                }
                set(DynOp::text_read, container);
                inst.offset = string_register(op.destination);
                inst.z = member.string_file;
                sparse_index(container, op.index, false);
                return true;
            }
            if (op.string_index || op.linear_index || w(op.index) == 0U || w(op.index) > 64U) {
                throw reject("dyn_text_read");
            }
            set(DynOp::text_read, container);
            inst.offset = string_register(op.destination);
            inst.z = member.string_file;
            inst.y = narrow(op.index);
            inst.width = w(op.index);
            inst.flags = op.signed_index ? flag_signed : 0U;
            return true;
        } else if constexpr (std::is_same_v<T, ContainerStringWrite>) {
            const auto container = dyn_container(op.target);
            if (container == no_container) {
                return false;
            }
            if (!text(container) || !op.members.empty()) {
                throw reject("dyn_text_write");
            }
            if (associative(container)) {
                if (op.associative_default) {
                    set(DynOp::text_default, container);
                    inst.offset = string_register(op.source);
                    inst.z = member.string_file;
                    return true;
                }
                set(DynOp::text_write, container);
                inst.offset = string_register(op.source);
                inst.z = member.string_file;
                key(container, op.index, op.string_index, op.linear_index, "dyn_text_write");
                return true;
            }
            if (fixed(container)) {
                if (op.string_index || op.linear_index || op.associative_default) {
                    throw reject("dyn_text_write");
                }
                set(DynOp::text_write, container);
                inst.offset = string_register(op.source);
                inst.z = member.string_file;
                sparse_index(container, op.index, false);
                return true;
            }
            if (op.string_index || op.linear_index || op.associative_default
                || w(op.index) == 0U || w(op.index) > 64U) {
                throw reject("dyn_text_write");
            }
            set(DynOp::text_write, container);
            inst.offset = string_register(op.source);
            inst.z = member.string_file;
            inst.y = narrow(op.index);
            inst.width = w(op.index);
            inst.flags = op.signed_index ? flag_signed : 0U;
            return true;
        } else if constexpr (std::is_same_v<T, AppendContainer>) {
            const auto container = dyn_container(op.target);
            if (container == no_container) {
                return false;
            }
            const auto& type = containers_[container].type;
            const auto parts = (op.container ? 1 : 0) + (op.value ? 1 : 0) + (op.text ? 1 : 0);
            if (type.associative || type.sparse || type.fixed || parts > 1) {
                throw reject("dyn_append");
            }
            if (op.container) {
                const auto source = dyn_container(*op.container);
                const auto& source_type = source == no_container
                    ? type : containers_[source].type;
                if (source == no_container || source_type.associative || source_type.sparse
                    || source_type.element_kind != type.element_kind
                    || source_type.element_width != type.element_width) {
                    throw reject("dyn_append");
                }
                set(DynOp::append_container, container);
                inst.z = source;
            } else if (op.value) {
                if (text(container) || w(*op.value) != element_width(container)) {
                    throw reject("dyn_append");
                }
                set(DynOp::append_value, container);
                inst.x = narrow(*op.value);
            } else if (op.text) {
                if (!text(container)) {
                    throw reject("dyn_append");
                }
                set(DynOp::append_text, container);
                inst.offset = string_register(*op.text);
                inst.z = member.string_file;
            } else {
                set(DynOp::append_clear, container);
            }
            inst.imm_b = op.clear ? 1U : 0U;
            return true;
        } else if constexpr (std::is_same_v<T, ContainerAggregateRead>
            || std::is_same_v<T, ContainerAggregateWrite>) {
            // A member of a flat aggregate (dyn_layout_aggregate): one leaf
            // of the element the index selects, or of the structure value.
            constexpr bool reading = std::is_same_v<T, ContainerAggregateRead>;
            RegisterId value { };
            std::uint32_t container = no_container;
            if constexpr (reading) {
                value = op.destination;
                container = dyn_container(op.source);
            } else {
                value = op.source;
                container = dyn_container(op.target);
            }
            if (container == no_container) {
                return false;
            }
            const auto& type = containers_[container].type;
            const auto leaf = static_kernel_detail::flat_aggregate_type(type)
                ? static_kernel_detail::aggregate_leaf(type, op.members)
                : std::nullopt;
            if (!leaf || op.linear_index || w(value) != leaf->type->element_width
                || w(op.index) == 0U || w(op.index) > 64U) {
                throw reject("dyn_aggregate");
            }
            set(reading ? DynOp::read : DynOp::write, container);
            if constexpr (reading) {
                inst.d = narrow(op.destination);
            } else {
                inst.x = narrow(op.source);
            }
            sparse_index(container, op.index, false);
            inst.offset = leaf->type->element_width;
            inst.imm_a = (inst.imm_a & 0xFFFF'FFFFU) | static_kernel_detail::dyn_layout_aggregate
                | (type.aggregate_value ? static_kernel_detail::dyn_layout_aggregate_box : 0U)
                | (leaf->type->two_state
                            || leaf->type->element_kind == ContainerElementKind::Scalar
                        ? static_kernel_detail::dyn_layout_leaf_zero : 0U)
                | (leaf->type->two_state ? static_kernel_detail::dyn_layout_leaf_two_state : 0U)
                | (std::uint64_t { leaf->offset } << 32U)
                | (std::uint64_t { static_kernel_detail::aggregate_leaf_count(type) } << 48U);
            return true;
        } else if constexpr (std::is_same_v<T, ContainerElementRead>
            || std::is_same_v<T, ContainerElementWrite>) {
            // A whole element or nested structure member of a flat aggregate
            // to or from a structure register of its type (7.2).
            constexpr bool reading = std::is_same_v<T, ContainerElementRead>;
            std::uint32_t array = no_container;
            std::uint32_t box = no_container;
            if constexpr (reading) {
                array = dyn_container(op.source);
                box = dyn_container(op.destination);
            } else {
                array = dyn_container(op.target);
                box = dyn_container(op.source);
            }
            if (array == no_container && box == no_container) {
                return false;
            }
            if (array == no_container || box == no_container || op.string_index
                || op.linear_index) {
                throw reject("dyn_aggregate");
            }
            const auto& type = containers_[array].type;
            const auto& box_type = containers_[box].type;
            const auto range = static_kernel_detail::flat_aggregate_type(type)
                ? static_kernel_detail::aggregate_range(type, op.members)
                : std::nullopt;
            if (!range || range->leaves > 256U || !box_type.aggregate_value
                || !static_kernel_detail::flat_aggregate_type(box_type)
                || !(box_type.element_types == range->type->element_types)
                || static_kernel_detail::aggregate_leaf_count(box_type) != range->leaves
                || w(op.index) == 0U || w(op.index) > 64U) {
                throw reject("dyn_aggregate");
            }
            set(reading ? DynOp::aggregate_element_read : DynOp::aggregate_element_write,
                reading ? box : array);
            inst.z = reading ? array : box;
            sparse_index(array, op.index, false);
            // The leaves' nodes: width | zero-initial << 32.
            const auto begin = body.predicate_words.size()
                / static_kernel_detail::dyn_graph_node_words;
            for (const auto* leaf : static_kernel_detail::aggregate_leaf_types(box_type)) {
                const bool zero = leaf->two_state
                    || leaf->element_kind == ContainerElementKind::Scalar;
                body.predicate_words.insert(body.predicate_words.end(),
                    { std::uint64_t { leaf->element_width }
                            | (zero ? std::uint64_t { 1 } << 32U : 0U),
                        0U, 0U, 0U, 0U });
            }
            inst.x = static_cast<std::uint32_t>(begin);
            inst.offset = range->leaves;
            inst.imm_a = (inst.imm_a & 0xFFFF'FFFFU) | static_kernel_detail::dyn_layout_aggregate
                | (type.aggregate_value ? static_kernel_detail::dyn_layout_aggregate_box : 0U)
                | (std::uint64_t { range->offset } << 32U)
                | (std::uint64_t { static_kernel_detail::aggregate_leaf_count(type) } << 48U);
            return true;
        } else if constexpr (std::is_same_v<T, ContainerRead>) {
            const auto container = dyn_container(op.source);
            if (container == no_container) {
                return false;
            }
            if (wide(container)) {
                // An element image into a wide register. A kernel-held
                // associative array has no other read (the bridge would
                // read it by ordinal): any other rejects the member.
                if (!associative(container) || op.string_index
                    || !wide_value(container, op.destination)) {
                    throw reject("dyn_wide_read");
                }
                set(DynOp::assoc_read, container);
                inst.d = op.destination;
                key(container, op.index, op.string_index, op.linear_index, "dyn_read");
                inst.imm_b = (op.allocating ? static_kernel_detail::dyn_read_allocating : 0U)
                    | static_kernel_detail::dyn_wide_operand
                    | wide_register_masks(op.destination);
                return true;
            }
            if (w(op.destination) != element_width(container)) {
                throw reject("dyn_read");
            }
            if (associative(container)) {
                set(DynOp::assoc_read, container);
                inst.d = narrow(op.destination);
                key(container, op.index, op.string_index, op.linear_index, "dyn_read");
                inst.imm_b = op.allocating ? static_kernel_detail::dyn_read_allocating : 0U;
                return true;
            }
            if (op.string_index) {
                throw reject("dyn_read");
            }
            if (sparse(container) || fixed(container)) {
                set(DynOp::read, container);
                inst.d = narrow(op.destination);
                sparse_index(container, op.index, op.linear_index);
                return true;
            }
            set(DynOp::read, container);
            inst.d = narrow(op.destination);
            inst.y = narrow(op.index);
            inst.width = w(op.index);
            inst.flags = op.signed_index ? flag_signed : 0U;
            return true;
        } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
            // A blocking element write of a kernel dynamic object (IEEE
            // 1800-2023 7.5-7.10), as ContainerWrite of its binding.
            if (op.object >= container_of_object_.size()
                || container_of_object_[op.object] == no_container
                || containers_[container_of_object_[op.object]].storage
                    != StaticKernelContainerStorage::dynamic) {
                return false;
            }
            const auto container = container_of_object_[op.object];
            if (wide(container)) {
                // A blocking whole-element write of a wide-layout object by
                // key: the element image from the wide register (the
                // elaborator keeps an object other writes reach on the host).
                if (op.nonblocking || op.transaction_signal || op.dynamic_part
                    || !op.members.empty() || !op.levels.empty() || op.linear_index
                    || !associative(container) || !wide_value(container, op.source)) {
                    throw reject("dyn_wide_object_write");
                }
                set(DynOp::assoc_write, container);
                inst.x = op.source;
                key(container, op.index, false, op.linear_index, "dyn_wide_object_write");
                inst.imm_b = static_kernel_detail::dyn_wide_operand
                    | wide_register_masks(op.source);
                return true;
            }
            if (op.nonblocking || op.transaction_signal || op.dynamic_part
                || !op.members.empty() || !op.levels.empty()
                || w(op.source) != element_width(container)) {
                throw reject("dyn_object_write");
            }
            set(associative(container) ? DynOp::assoc_write : DynOp::write, container);
            inst.x = narrow(op.source);
            if (associative(container)) {
                key(container, op.index, false, op.linear_index, "dyn_object_write");
            } else if (sparse(container) || fixed(container)) {
                sparse_index(container, op.index, op.linear_index);
            } else {
                inst.y = narrow(op.index);
                inst.width = w(op.index);
                inst.flags = op.signed_index ? flag_signed : 0U;
            }
            return true;
        } else if constexpr (std::is_same_v<T, ContainerWrite>) {
            const auto container = dyn_container(op.target);
            if (container == no_container) {
                return false;
            }
            if (wide(container)) {
                // A wide register's image into an element or the default
                // (any other write rejects the member, as a read).
                if (op.string_index || !wide_value(container, op.source)) {
                    throw reject("dyn_wide_write");
                }
                set(op.associative_default ? DynOp::assoc_default : DynOp::assoc_write,
                    container);
                inst.x = op.source;
                if (!op.associative_default) {
                    key(container, op.index, op.string_index, op.linear_index, "dyn_write");
                }
                inst.imm_b = static_kernel_detail::dyn_wide_operand
                    | wide_register_masks(op.source);
                return true;
            }
            if (w(op.source) != element_width(container)) {
                throw reject("dyn_write");
            }
            if (associative(container)) {
                if (op.associative_default) {
                    set(DynOp::assoc_default, container);
                    inst.x = narrow(op.source);
                    return true;
                }
                set(DynOp::assoc_write, container);
                inst.x = narrow(op.source);
                key(container, op.index, op.string_index, op.linear_index, "dyn_write");
                return true;
            }
            if (op.string_index) {
                throw reject("dyn_write");
            }
            if (op.associative_default) {
                throw reject("dyn_write");
            }
            if (sparse(container) || fixed(container)) {
                set(DynOp::write, container);
                inst.x = narrow(op.source);
                sparse_index(container, op.index, op.linear_index);
                return true;
            }
            set(DynOp::write, container);
            inst.x = narrow(op.source);
            inst.y = narrow(op.index);
            inst.width = w(op.index);
            inst.flags = op.signed_index ? flag_signed : 0U;
            return true;
        } else if constexpr (std::is_same_v<T, ContainerSize>) {
            const auto container = dyn_container(op.source);
            if (container == no_container) {
                return false;
            }
            if (sparse(container)) {
                // A sparse array is a fixed-size array: its size is its
                // declared element count (IEEE 1800-2023 7.4, 20.7).
                const auto count = sparse_container_element_count(
                    containers_[container].type);
                inst.op = KOp::constant;
                inst.d = narrow(op.destination);
                inst.imm_a = count & 0xFFFF'FFFFU;
                inst.imm_b = 0U;
                inst.offset = 0U;
                inst.aux = 0U;
                inst.x = 0U;
                inst.y = 0U;
                return true;
            }
            set(DynOp::size, container);
            inst.d = narrow(op.destination);
            return true;
        } else if constexpr (std::is_same_v<T, ResizeContainer>) {
            const auto container = dyn_container(op.target);
            if (container == no_container) {
                return false;
            }
            if ((queue(container) && !op.allow_queue) || associative(container)
                || sparse(container) || fixed(container)) {
                throw reject("dyn_resize");
            }
            set(DynOp::resize, container);
            inst.x = narrow(op.size);
            inst.width = w(op.size);
            if (op.initializer) {
                const auto source = dyn_container(*op.initializer);
                if (source == no_container
                    || element_width(source) != element_width(container)
                    || containers_[source].type.element_kind
                        != containers_[container].type.element_kind
                    || containers_[source].type.two_state
                        != containers_[container].type.two_state) {
                    throw reject("dyn_resize");
                }
                inst.z = source;
            }
            return true;
        } else if constexpr (std::is_same_v<T, DeleteContainer>) {
            const auto container = dyn_container(op.target);
            if (container == no_container) {
                return false;
            }
            if (sparse(container) || fixed(container)) {
                // delete() of a static array is the reference's error.
                throw reject("dyn_delete");
            }
            if (op.index && associative(container)) {
                set(DynOp::assoc_delete, container);
                key(container, *op.index, op.string_index, false, "dyn_delete");
                return true;
            }
            if (op.index) {
                // delete(index) of a dynamic array is the reference's error.
                if (!queue(container) || op.string_index) {
                    throw reject("dyn_delete");
                }
                set(DynOp::delete_at, container);
                inst.y = narrow(*op.index);
                inst.width = w(*op.index);
            } else {
                set(DynOp::delete_all, container);
            }
            return true;
        } else if constexpr (std::is_same_v<T, PushContainer>) {
            const auto container = dyn_container(op.target);
            if (container == no_container) {
                return false;
            }
            if (!queue(container) || associative(container)
                || w(op.source) != element_width(container)) {
                throw reject("dyn_push");
            }
            set(op.index ? DynOp::insert
                    : op.front ? DynOp::push_front : DynOp::push_back,
                container);
            inst.x = narrow(op.source);
            if (op.index) {
                inst.y = narrow(*op.index);
                inst.width = w(*op.index);
            }
            return true;
        } else if constexpr (std::is_same_v<T, PopContainer>) {
            const auto container = dyn_container(op.target);
            if (container == no_container) {
                return false;
            }
            if (!queue(container) || associative(container)
                || w(op.destination) != element_width(container)) {
                throw reject("dyn_pop");
            }
            set(op.front ? DynOp::pop_front : DynOp::pop_back, container);
            inst.d = narrow(op.destination);
            return true;
        } else if constexpr (std::is_same_v<T, ReadContainerObject>
            || std::is_same_v<T, WriteContainerObject>) {
            // A binding of a kernel dynamic object, or a blocking write of
            // one: nothing when the register is the object's storage, else
            // a whole copy (IEEE 1800-2023 7.6).
            if (member_object(member, op.object) >= container_of_object_.size()
                || container_of_object_[member_object(member, op.object)] == no_container
                || (containers_[container_of_object_[member_object(member, op.object)]].storage
                        != StaticKernelContainerStorage::dynamic
                    && !bridged_object(container_of_object_[member_object(member, op.object)]))) {
                return false;
            }
            const auto object = container_of_object_[member_object(member, op.object)];
            const bool slot_object = bridged_object(object);
            ContainerRegisterId bound_id { };
            if constexpr (std::is_same_v<T, ReadContainerObject>) {
                bound_id = op.destination;
            } else {
                bound_id = op.source;
            }
            if (slot_object
                && containers_[object].type.element_kind != ContainerElementKind::Aggregate
                && dyn_container(bound_id) == no_container) {
                // A packed memory bound as itself (mem_read, mem_write).
                return false;
            }
            ContainerRegisterId id { };
            if constexpr (std::is_same_v<T, ReadContainerObject>) {
                id = op.destination;
            } else {
                id = op.source;
                if (op.nonblocking || op.transaction_signal) {
                    throw reject("dyn_object_write");
                }
            }
            const auto container = dyn_container(id);
            if (container == no_container
                || !(containers_[container].type == containers_[object].type)) {
                throw reject("dyn_binding");
            }
            if (slot_object) {
                // The register's leaves from or to the object's slot fields;
                // the graph imm_b one node per leaf width of an element.
                set(std::is_same_v<T, ReadContainerObject> ? DynOp::aggregate_unpack
                                                           : DynOp::aggregate_pack,
                    container);
                inst.z = object;
                const auto begin = body.predicate_words.size()
                    / static_kernel_detail::dyn_graph_node_words;
                const auto widths
                    = static_kernel_detail::bridged_leaf_widths(containers_[object].type);
                for (const auto leaf_width : widths) {
                    body.predicate_words.insert(body.predicate_words.end(),
                        { std::uint64_t { leaf_width }, 0U, 0U, 0U, 0U });
                }
                inst.imm_b = static_kernel_detail::dyn_graph(begin, widths.size());
                return true;
            }
            if (container == object) {
                inst.op = KOp::nop;
                return true;
            }
            if constexpr (std::is_same_v<T, ReadContainerObject>) {
                set(DynOp::copy, container);
                inst.z = object;
            } else {
                set(DynOp::copy, object);
                inst.z = container;
            }
            return true;
        } else if constexpr (std::is_same_v<T, CopyContainerRegister>) {
            const auto container = dyn_container(op.destination);
            const auto source = dyn_container(op.source);
            if (container == no_container && source == no_container) {
                return false;
            }
            if (container == no_container || source == no_container
                || !(containers_[container].type == containers_[source].type)) {
                throw reject("dyn_copy");
            }
            set(DynOp::copy, container);
            inst.z = source;
            return true;
        } else if constexpr (std::is_same_v<T, ContainerExists>) {
            const auto container = dyn_container(op.source);
            if (container == no_container) {
                return false;
            }
            if (!associative(container) || w(op.destination) != 32U) {
                throw reject("dyn_exists");
            }
            set(DynOp::exists, container);
            inst.d = narrow(op.destination);
            key(container, op.index, op.string_index, false, "dyn_exists");
            return true;
        } else if constexpr (std::is_same_v<T, CompareContainers>) {
            const auto left = dyn_container(op.lhs);
            const auto right = dyn_container(op.rhs);
            if (left == no_container || right == no_container) {
                return false;
            }
            const auto& lt = containers_[left].type;
            const auto& rt = containers_[right].type;
            // Two sparse arrays of one element count compare element by
            // element (emit_dyn_sparse_pairs); a sparse array of strings
            // stays on the reference.
            if (lt.sparse != rt.sparse
                || (lt.sparse
                    && (text(left)
                        || sparse_container_element_count(lt)
                            != sparse_container_element_count(rt)))
                || lt.fixed != rt.fixed
                || lt.element_kind != rt.element_kind
                || lt.element_width != rt.element_width || lt.associative != rt.associative
                || lt.string_indices != rt.string_indices || lt.index_width != rt.index_width
                || lt.signed_indices != rt.signed_indices || lt.scalar_kind != rt.scalar_kind
                || w(op.destination) != 1U) {
                throw reject("dyn_compare");
            }
            set(DynOp::compare, left);
            inst.z = right;
            inst.d = narrow(op.destination);
            inst.imm_b = op.case_equal ? 1U : 0U;
            return true;
        } else if constexpr (std::is_same_v<T, ConditionalContainerSelect>) {
            const auto target = dyn_container(op.destination);
            const auto first = dyn_container(op.when_true);
            const auto second = dyn_container(op.when_false);
            if (target == no_container || first == no_container || second == no_container) {
                return false;
            }
            const auto& type = containers_[target].type;
            if (type.sparse || containers_[first].type != type
                || containers_[second].type != type || w(op.condition) != 1U) {
                throw reject("dyn_select");
            }
            set(DynOp::select, target);
            inst.x = narrow(op.condition);
            inst.z = first;
            inst.y = second;
            return true;
        } else if constexpr (std::is_same_v<T, ContainerReduction>) {
            const auto container = dyn_container(op.source);
            if (container == no_container) {
                return false;
            }
            const auto& type = containers_[container].type;
            if (text(container)
                || (type.associative && !op.transformation.empty())
                || w(op.destination) != element_width(container)) {
                throw reject("dyn_reduce");
            }
            set(DynOp::reduce, container);
            // A sparse array: its stored elements and background
            // (emit_dyn_sparse_reduce), indexed by its declared range.
            inst.imm_a |= sparse_index_layout(type);
            inst.d = narrow(op.destination);
            inst.x = static_cast<std::uint32_t>(op.operation);
            inst.imm_b = graph(op.transformation, "dyn_reduce");
            return true;
        } else if constexpr (std::is_same_v<T, OrderContainer>) {
            const auto container = dyn_container(op.target);
            if (container == no_container) {
                return false;
            }
            const auto& type = containers_[container].type;
            // Strings are reordered by reverse and shuffle (their slots
            // move); the sorts compare packed elements.
            if (type.sparse || type.associative
                || (text(container) && op.operation != ContainerOrderingOperator::reverse
                    && op.operation != ContainerOrderingOperator::shuffle)) {
                throw reject("dyn_order");
            }
            set(DynOp::order, container);
            inst.x = static_cast<std::uint32_t>(op.operation);
            inst.imm_b = graph(op.key, "dyn_order");
            return true;
        } else if constexpr (std::is_same_v<T, LocateContainer>) {
            const auto target = dyn_container(op.destination);
            const auto source = dyn_container(op.source);
            if (target == no_container || source == no_container) {
                return false;
            }
            const auto& tt = containers_[target].type;
            const auto& st = containers_[source].type;
            const bool index_result = op.operation == ContainerLocatorOperator::unique_index
                || op.operation == ContainerLocatorOperator::find_index
                || op.operation == ContainerLocatorOperator::find_first_index
                || op.operation == ContainerLocatorOperator::find_last_index;
            const bool predicate = op.operation >= ContainerLocatorOperator::find;
            if (st.sparse || st.associative || text(source) || !tt.queue || tt.associative
                || (predicate ? op.predicate.empty() || !op.transformation.empty()
                              : !op.predicate.empty())
                || (index_result
                        ? tt.element_width != 32U || !tt.two_state || !tt.signed_elements
                        : tt.element_width != st.element_width
                            || tt.two_state != st.two_state
                            || tt.signed_elements != st.signed_elements)) {
                throw reject("dyn_locate");
            }
            set(DynOp::locate, target);
            inst.z = source;
            inst.x = static_cast<std::uint32_t>(op.operation);
            inst.imm_b = graph(predicate ? op.predicate : op.transformation, "dyn_locate");
            // The source's layout (its signed elements) for the comparisons.
            inst.imm_a = (inst.imm_a & ~static_kernel_detail::dyn_layout_signed_elements
                             & ~fixed_layout(tt))
                | (st.signed_elements ? static_kernel_detail::dyn_layout_signed_elements : 0U)
                | fixed_layout(st);
            inst.offset = static_cast<std::uint32_t>(st.element_width);
            return true;
        } else if constexpr (std::is_same_v<T, ContainerBitstream>) {
            const auto stream = dyn_container(op.bits);
            if (stream == no_container) {
                return false;
            }
            const auto& st = containers_[stream].type;
            if (!st.queue || st.associative || st.sparse || text(stream)
                || st.element_width != 1U) {
                throw reject("dyn_stream");
            }
            using Stream = ContainerBitstreamOperation;
            const bool paired = op.operation == Stream::append_container
                || op.operation == Stream::to_container
                || op.operation == Stream::take_container;
            auto other = no_container;
            if (paired) {
                other = dyn_container(op.container);
                if (other == no_container) {
                    return false;
                }
                const auto& ot = containers_[other].type;
                // Elements of a stream target are packed or scalar; a source
                // may also hold strings.
                if (ot.sparse
                    || (ot.fixed && op.operation != Stream::append_container)
                    || (text(other) && op.operation != Stream::append_container)) {
                    throw reject("dyn_stream");
                }
            }
            switch (op.operation) {
            case Stream::clear:
                set(DynOp::stream_clear, stream);
                break;
            case Stream::append_value:
                if (w(op.value) == 0U || w(op.value) > 64U) {
                    throw reject("dyn_stream");
                }
                set(DynOp::stream_append_value, stream);
                inst.x = narrow(op.value);
                inst.offset = w(op.value);
                break;
            case Stream::append_container:
                set(DynOp::stream_append_container, stream);
                break;
            case Stream::reverse:
                set(DynOp::stream_reverse, stream);
                break;
            case Stream::to_value:
            case Stream::take_value:
                if (op.slice == 0U || op.slice > 64U || w(op.value) != op.slice) {
                    throw reject("dyn_stream");
                }
                set(op.operation == Stream::to_value ? DynOp::stream_to_value
                                                     : DynOp::stream_take_value,
                    stream);
                inst.d = narrow(op.value);
                break;
            case Stream::to_container:
                set(DynOp::stream_to_container, stream);
                break;
            case Stream::take_container:
                set(DynOp::stream_take_container, stream);
                break;
            }
            inst.imm_b = op.slice;
            if (paired) {
                inst.z = other;
                // The other container's element layout (width, kind) for
                // the generated loops.
                const auto& ot = containers_[other].type;
                inst.offset = text(other) ? 8U : static_cast<std::uint32_t>(ot.element_width);
                inst.imm_a |= (ot.two_state || ot.element_kind == ContainerElementKind::Scalar
                                      ? static_kernel_detail::dyn_stream_other_two_state
                                      : 0U)
                    | (text(other) ? static_kernel_detail::dyn_stream_other_text : 0U)
                    | (ot.associative ? static_kernel_detail::dyn_stream_other_associative
                                      : 0U);
            }
            return true;
        } else if constexpr (std::is_same_v<T, TraverseContainer>) {
            const auto container = dyn_container(op.source);
            if (container == no_container) {
                return false;
            }
            if (!associative(container) || w(op.destination) != 32U) {
                throw reject("dyn_traverse");
            }
            set(op.traversal == ContainerTraversal::first ? DynOp::first
                    : op.traversal == ContainerTraversal::last ? DynOp::last
                    : op.traversal == ContainerTraversal::next ? DynOp::next
                                                               : DynOp::prev,
                container);
            inst.d = narrow(op.destination);
            key(container, op.index, op.string_index, false, "dyn_traverse");
            if (!containers_[container].type.string_indices && inst.d == inst.y) {
                throw reject("dyn_traverse");
            }
            return true;
        } else {
            return false;
        }
    };
    // A flat aggregate's leaves are no elements: only its member reads and
    // writes and whole copies run as KOp::dyn.
    const auto emit_dyn = [&](KInst& inst, const auto& op) -> bool {
        // A declined operation leaves the instruction as it found it (as
        // emit_str).
        const auto before = inst;
        if (!emit_dyn_operation(inst, op)) {
            inst = before;
            return false;
        }
        {
            // The wide layout's operations (execute_dyn_wide and the key
            // operations); any other on such a container keeps the bridge.
            const auto wide_container = [&](const std::uint32_t container) {
                return container < containers_.size()
                    && static_kernel_detail::wide_dynamic_type(containers_[container].type);
            };
            const auto wide_sub = static_cast<DynOp>(inst.sub);
            // (A binding of the object's own storage is KOp::nop.)
            const bool wide_named = inst.op == KOp::dyn
                && (wide_container(inst.aux) || wide_container(inst.z)
                    || (static_kernel_detail::dyn_third_container(wide_sub)
                        && wide_container(inst.y)));
            if (wide_named
                && !(wide_sub == DynOp::assoc_read || wide_sub == DynOp::assoc_write
                    || wide_sub == DynOp::assoc_default || wide_sub == DynOp::exists
                    || wide_sub == DynOp::assoc_delete || wide_sub == DynOp::size
                    || wide_sub == DynOp::delete_all || wide_sub == DynOp::first
                    || wide_sub == DynOp::last || wide_sub == DynOp::next
                    || wide_sub == DynOp::prev
                    || (wide_sub == DynOp::copy && wide_container(inst.aux)
                        && wide_container(inst.z)
                        && containers_[inst.aux].type == containers_[inst.z].type))) {
                // The bridge would run it on the kernel array by ordinal.
                throw reject("dyn_wide_operation");
            }
        }
        const auto aggregate = [&](const std::uint32_t container) {
            return container < containers_.size()
                && containers_[container].type.element_kind == ContainerElementKind::Aggregate;
        };
        const auto sub = static_cast<DynOp>(inst.sub);
        const bool member = ((sub == DynOp::read || sub == DynOp::write)
                                && (inst.imm_a & static_kernel_detail::dyn_layout_aggregate) != 0U)
            || sub == DynOp::aggregate_unpack || sub == DynOp::aggregate_pack
            || sub == DynOp::aggregate_element_read || sub == DynOp::aggregate_element_write;
        if (!member && sub != DynOp::copy
            && (aggregate(inst.aux) || aggregate(inst.z)
                || (static_kernel_detail::dyn_third_container(sub) && aggregate(inst.y)))) {
            throw reject("dyn_aggregate");
        }
        return true;
    };
    // KOp::scalar for real, shortreal and time arithmetic, comparisons and
    // conversions and the math functions (IEEE 1800-2023 6.12, 20.5, 20.8)
    // whose operand and result registers the reference accepts; a kind or
    // width the reference rejects keeps the bridge (its message).
    const auto emit_scalar_fields = [&](KInst& inst, const Operation& operation) -> bool {
        using Kind = SystemVerilogScalarKind;
        const auto real = [](const Kind kind) { return frontend::is_real_scalar_kind(kind); };
        const auto payload_width = [](const Kind kind) -> std::uint32_t {
            return kind == Kind::ShortReal ? 32U
                : kind == Kind::Real || kind == Kind::Realtime || kind == Kind::Time
                    || kind == Kind::Chandle
                ? 64U
                : 0U;
        };
        const auto sized = [&](const RegisterId reg, const std::uint32_t bits) {
            return reg < register_count && width[reg] == bits && bits != 0U;
        };
        const auto integral = [&](const RegisterId reg) {
            return reg < register_count && width[reg] != 0U && width[reg] <= 64U
                && width[reg] != polymorphic;
        };
        ScalarFields fields;
        if (const auto* binary_op = operation_get_if<SystemVerilogScalarBinary>(&operation)) {
            const auto* op = binary_op;
            using Operator = SystemVerilogScalarBinaryOperator;
            const auto left = op->lhs_kind;
            const auto right = op->rhs_kind;
            const auto target = op->result_kind;
            const bool numeric_left = real(left) || left == Kind::Time;
            const bool numeric_right = real(right) || right == Kind::Time;
            if (!sized(op->lhs, payload_width(left))) {
                return false;
            }
            std::uint32_t result_width = 0U;
            if (op->operation == Operator::Convert) {
                if (!numeric_left || !(target == Kind::None || target == Kind::Time || real(target))) {
                    return false;
                }
                result_width = target == Kind::None ? 64U : payload_width(target);
            } else {
                if (!sized(op->rhs, payload_width(right))) {
                    return false;
                }
                if (op->operation >= Operator::Equal) {
                    const bool handles = left == Kind::Chandle && right == Kind::Chandle
                        && (op->operation == Operator::Equal
                            || op->operation == Operator::NotEqual);
                    if (!handles && !(numeric_left && numeric_right)) {
                        return false;
                    }
                    result_width = 1U;
                } else {
                    // The promoted kind (systemverilog_scalar_arithmetic).
                    const auto promoted = left == Kind::Real || right == Kind::Real ? Kind::Real
                        : left == Kind::Realtime || right == Kind::Realtime   ? Kind::Realtime
                        : left == Kind::ShortReal || right == Kind::ShortReal ? Kind::ShortReal
                        : left == Kind::Time && right == Kind::Time           ? Kind::Time
                                                                              : Kind::None;
                    if (promoted == Kind::None || !numeric_left || !numeric_right) {
                        return false;
                    }
                    const auto final_kind = target == Kind::None ? promoted : target;
                    if (!(final_kind == Kind::Time || real(final_kind))) {
                        return false;
                    }
                    result_width = payload_width(final_kind);
                }
                fields.has_second = true;
            }
            if (!sized(op->destination, result_width)) {
                return false;
            }
            fields.operation = static_cast<std::uint8_t>(op->operation);
            fields.first_kind = static_cast<std::uint8_t>(left);
            fields.second_kind = static_cast<std::uint8_t>(right);
            fields.result_kind = static_cast<std::uint8_t>(target);
            inst.sub = 0U;
            inst.x = narrow(op->lhs);
            inst.imm_b = width[op->lhs];
            if (fields.has_second) {
                inst.y = narrow(op->rhs);
                inst.imm_b |= std::uint64_t { width[op->rhs] } << 32U;
            }
            inst.d = narrow(op->destination);
            inst.width = result_width;
        } else if (const auto* math_op = operation_get_if<SystemVerilogMath>(&operation)) {
            const auto* op = math_op;
            using Function = SystemVerilogMathFunction;
            const auto function = op->function;
            if (function >= Function::Time) {
                return false;
            }
            const bool binary = function == Function::Pow || function == Function::Atan2
                || function == Function::Hypot;
            if (binary != (op->second_width != 0U)) {
                return false;
            }
            // math_number: an integral of 1 to 64 bits, or a real or time
            // payload.
            const auto number = [&](const RegisterId reg, const Kind kind) {
                return kind == Kind::None ? integral(reg)
                    : (real(kind) || kind == Kind::Time) && sized(reg, payload_width(kind));
            };
            std::uint32_t result_width = 64U;
            switch (function) {
            case Function::Rtoi:
                if (!real(op->first_kind) || !sized(op->first, payload_width(op->first_kind))) {
                    return false;
                }
                result_width = 32U;
                break;
            case Function::Itor:
                if (op->first_kind != Kind::None || !integral(op->first)) {
                    return false;
                }
                break;
            case Function::BitsToReal:
                if (!sized(op->first, 64U)) {
                    return false;
                }
                break;
            case Function::RealToBits:
                if ((op->first_kind != Kind::Real && op->first_kind != Kind::Realtime)
                    || !sized(op->first, 64U)) {
                    return false;
                }
                break;
            case Function::BitsToShortReal:
                if (!sized(op->first, 32U)) {
                    return false;
                }
                result_width = 32U;
                break;
            case Function::ShortRealToBits:
                if (op->first_kind != Kind::ShortReal || !sized(op->first, 32U)) {
                    return false;
                }
                result_width = 32U;
                break;
            default:
                if (!number(op->first, op->first_kind)
                    || (binary && !number(op->second, op->second_kind))) {
                    return false;
                }
                break;
            }
            if (!sized(op->destination, result_width)) {
                return false;
            }
            fields.operation = static_cast<std::uint8_t>(function);
            fields.first_kind = static_cast<std::uint8_t>(op->first_kind);
            fields.second_kind = static_cast<std::uint8_t>(op->second_kind);
            fields.first_signed = op->first_signed;
            fields.second_signed = op->second_signed;
            fields.has_second = binary;
            inst.sub = 1U;
            inst.x = narrow(op->first);
            inst.imm_b = width[op->first];
            if (binary) {
                inst.y = narrow(op->second);
                inst.imm_b |= std::uint64_t { width[op->second] } << 32U;
            }
            inst.d = narrow(op->destination);
            inst.width = result_width;
        } else {
            return false;
        }
        inst.op = KOp::scalar;
        inst.imm_a = scalar_pack(fields);
        return true;
    };
    // An emitter that declines leaves the instruction as it found it: the
    // fallback (the generic bridge) must not inherit the attempt's fields
    // (a string file in aux 2 reads as an inert attempt-start report).
    const auto emit_scalar = [&](KInst& inst, const Operation& operation) -> bool {
        const auto before = inst;
        if (emit_scalar_fields(inst, operation)) {
            return true;
        }
        inst = before;
        return false;
    };
    // KOp::str for a string operation on the member's string registers
    // (its string file, hold_string_file); false when the operation keeps
    // the generic bridge (a register of another width than the reference's
    // result, which that path converts).
    const auto emit_str_fields = [&](KInst& inst, const auto& op) -> bool {
        using T = std::decay_t<decltype(op)>;
        if constexpr (std::is_same_v<T, PlusArgSelect>) {
            if (op.host_value != 0U) {
                // $reset_count and $reset_value (IEEE 1800-2023 D.8): no
                // string is used.
                if (op.destination >= register_count || w(op.destination) != 32U) {
                    return false;
                }
                inst.op = KOp::str;
                inst.sub = static_cast<std::uint8_t>(StrOp::plusarg);
                inst.aux = member.string_file == no_slot ? 0U : member.string_file;
                inst.d = narrow(op.destination);
                inst.imm_a = 2U;
                inst.imm_b = op.host_value;
                return true;
            }
        }
        if (member.string_file == no_slot) {
            return false;
        }
        const auto string = [&](const StringRegisterId id) { return id < string_count; };
        const auto set = [&](const StrOp sub) {
            inst.op = KOp::str;
            inst.sub = static_cast<std::uint8_t>(sub);
            inst.aux = member.string_file;
        };
        const auto index = [&](const RegisterId reg, const bool signed_index) {
            // known_string_index: a nonempty index of at most 64 bits.
            if (reg >= register_count || w(reg) == 0U || w(reg) > 64U) {
                return false;
            }
            inst.y = narrow(reg);
            inst.width = w(reg);
            inst.flags = signed_index ? flag_signed : 0U;
            return true;
        };
        if constexpr (std::is_same_v<T, CopyStringRegister>) {
            if (!string(op.destination) || !string(op.source)) {
                return false;
            }
            set(StrOp::copy);
            inst.offset = op.destination;
            inst.z = op.source;
            return true;
        } else if constexpr (std::is_same_v<T, LoadStringConstant>) {
            if (!string(op.destination)) {
                return false;
            }
            set(StrOp::load_constant);
            inst.offset = op.destination;
            inst.imm_a = body.string_bytes.size();
            inst.imm_b = op.value.size();
            body.string_bytes += op.value;
            return true;
        } else if constexpr (std::is_same_v<T, ConcatenateStrings>) {
            if (!string(op.destination) || op.operands.empty()
                || !std::ranges::all_of(op.operands, string)) {
                return false;
            }
            set(StrOp::concat);
            inst.offset = op.destination;
            inst.imm_a = body.string_operands.size();
            inst.imm_b = op.operands.size();
            body.string_operands.insert(body.string_operands.end(), op.operands.begin(),
                op.operands.end());
            const auto later = std::find(op.operands.begin() + 1, op.operands.end(),
                op.destination);
            inst.width = op.operands.front() == op.destination ? 1U
                : later != op.operands.end()                   ? 2U
                                                               : 0U;
            inst.z = member.string_scratch;
            return true;
        } else if constexpr (std::is_same_v<T, CompareStrings>) {
            if (!string(op.lhs) || !string(op.rhs) || op.destination >= register_count
                || w(op.destination) != 1U) {
                return false;
            }
            set(StrOp::compare);
            inst.d = narrow(op.destination);
            inst.z = op.lhs;
            inst.imm_b = op.rhs;
            inst.imm_a = op.not_equal ? 1U : 0U;
            return true;
        } else if constexpr (std::is_same_v<T, ReadStringObject>
            || std::is_same_v<T, WriteStringObject>) {
            // A string variable (IEEE 1800-2023 6.16), read or written by
            // the kernel's helpers (fsim_sk_string_object_load and _store:
            // the variable is interpreter storage): a variable, or a valid
            // element alias of a fixed string array. A nonblocking write
            // joins the kernel's NBA queue.
            if (op.object >= impl_.string_objects.size()) {
                return false;
            }
            const auto& object = impl_.string_objects[op.object];
            if (object.element_alias
                && (object.element_alias->object >= impl_.container_objects.size()
                    || object.element_alias->ordinal
                        >= impl_.container_objects[object.element_alias->object]
                               .initial_value.string_elements.size())) {
                return false;
            }
            if constexpr (std::is_same_v<T, ReadStringObject>) {
                if (!string(op.destination)) {
                    return false;
                }
                set(StrOp::read_object);
                inst.offset = op.destination;
            } else {
                if (!string(op.source)) {
                    return false;
                }
                // A package initializer writes the variable itself, within
                // its closure (initialize_package_static_string_object).
                if (member.package_startup
                    && (op.nonblocking || object.element_alias
                        || !impl_.package_static_closure_allows(member.process,
                            object.package_owner_id, op.object, false))) {
                    return false;
                }
                set(op.nonblocking ? StrOp::write_object_nba : StrOp::write_object);
                inst.z = op.source;
            }
            inst.imm_a = op.object;
            return true;
        } else if constexpr (std::is_same_v<T, PlusArgSelect>) {
            // $test$plusargs (IEEE 1800-2023 21.6). A $value$plusargs query
            // (a format whose prefix the run parses) keeps the bridge.
            if (op.format_query || !string(op.query) || (op.selected && !string(*op.selected))
                || op.destination >= register_count || w(op.destination) != 32U) {
                return false;
            }
            set(StrOp::plusarg);
            inst.d = narrow(op.destination);
            inst.z = op.query;
            inst.imm_a = op.selected ? 1U : 0U;
            if (op.selected) {
                inst.offset = *op.selected;
            }
            return true;
        } else if constexpr (std::is_same_v<T, StringLength>) {
            if (!string(op.source) || op.destination >= register_count
                || w(op.destination) != 32U) {
                return false;
            }
            set(StrOp::length);
            inst.d = narrow(op.destination);
            inst.z = op.source;
            return true;
        } else if constexpr (std::is_same_v<T, StringIndex>) {
            if (!string(op.source) || op.destination >= register_count
                || w(op.destination) != 32U) {
                return false;
            }
            set(StrOp::index);
            if (!index(op.index, op.signed_index)) {
                return false;
            }
            inst.d = narrow(op.destination);
            inst.z = op.source;
            return true;
        } else if constexpr (std::is_same_v<T, StringReplaceByte>) {
            if (!string(op.target) || op.source >= register_count || w(op.source) == 0U
                || w(op.source) > 64U) {
                return false;
            }
            set(StrOp::replace_byte);
            if (!index(op.index, op.signed_index)) {
                return false;
            }
            inst.offset = op.target;
            inst.x = narrow(op.source);
            // The byte register's width (the reference reads its low word).
            inst.imm_a = w(op.source);
            return true;
        } else if constexpr (std::is_same_v<T, StringMethod>) {
            // The methods' integer arguments are the registers' 32-bit
            // values, none when unknown (execute_string): registers of at
            // most 32 bits, a 32-bit one signed.
            const auto integer = [&](const RegisterId reg) {
                return reg < register_count && w(reg) != 0U && w(reg) <= 32U;
            };
            const auto radix = [](const StringMethodOperator method) -> std::uint64_t {
                switch (method) {
                case StringMethodOperator::atoi:
                case StringMethodOperator::itoa:
                    return 10U;
                case StringMethodOperator::atohex:
                case StringMethodOperator::hextoa:
                    return 16U;
                case StringMethodOperator::atooct:
                case StringMethodOperator::octtoa:
                    return 8U;
                default:
                    return 2U;
                }
            };
            const auto integer_result = [&] {
                return op.destination < register_count && w(op.destination) == 32U;
            };
            switch (op.operation) {
            case StringMethodOperator::getc:
                if (!string(op.source) || !integer_result() || !integer(op.first)) {
                    return false;
                }
                set(StrOp::index);
                (void)index(op.first, w(op.first) == 32U);
                inst.d = narrow(op.destination);
                inst.z = op.source;
                inst.imm_a = translating >= begin && translating - begin < index_proven.size()
                    ? index_proven[translating - begin]
                    : 0U;
                return true;
            case StringMethodOperator::putc:
                if (!string(op.source) || !integer(op.first) || !integer(op.second)) {
                    return false;
                }
                set(StrOp::replace_byte);
                (void)index(op.first, w(op.first) == 32U);
                inst.offset = op.source;
                inst.x = narrow(op.second);
                inst.imm_a = w(op.second);
                inst.imm_b = 1U;
                return true;
            case StringMethodOperator::vhdl_logic9_hstring:
            case StringMethodOperator::vhdl_logic9_ostring:
            case StringMethodOperator::vhdl_logic9_hstring_signed:
            case StringMethodOperator::vhdl_logic9_ostring_signed:
                // TO_HSTRING and TO_OSTRING (IEEE 1076-2019 16.7).
                if (!string(op.source) || !string(op.string_destination)) {
                    return false;
                }
                set(StrOp::radix);
                inst.offset = op.string_destination;
                inst.z = op.source;
                inst.imm_a = (op.operation == StringMethodOperator::vhdl_logic9_hstring
                                     || op.operation
                                         == StringMethodOperator::vhdl_logic9_hstring_signed
                                 ? 1U
                                 : 0U)
                    | (op.operation == StringMethodOperator::vhdl_logic9_hstring_signed
                                || op.operation
                                    == StringMethodOperator::vhdl_logic9_ostring_signed
                            ? 2U
                            : 0U);
                return true;
            case StringMethodOperator::toupper:
            case StringMethodOperator::tolower:
                if (!string(op.source) || !string(op.string_destination)) {
                    return false;
                }
                set(StrOp::change_case);
                inst.offset = op.string_destination;
                inst.z = op.source;
                inst.imm_a = op.operation == StringMethodOperator::toupper ? 1U : 0U;
                return true;
            case StringMethodOperator::compare:
            case StringMethodOperator::icompare:
            case StringMethodOperator::vhdl_logic9_compare:
                if (!string(op.source) || !string(op.argument) || !integer_result()) {
                    return false;
                }
                set(StrOp::order);
                inst.d = narrow(op.destination);
                inst.z = op.source;
                inst.imm_b = op.argument;
                // (imm_a: 0 bytes, 1 ASCII case folded, 2 STD_ULOGIC positions.)
                inst.imm_a = op.operation == StringMethodOperator::icompare ? 1U
                    : op.operation == StringMethodOperator::vhdl_logic9_compare ? 2U
                                                                                : 0U;
                return true;
            case StringMethodOperator::substr:
                if (!string(op.source) || !string(op.string_destination)
                    || !integer(op.first) || !integer(op.second)) {
                    return false;
                }
                set(StrOp::substr);
                inst.offset = op.string_destination;
                inst.z = op.source;
                inst.y = narrow(op.first);
                inst.width = w(op.first);
                inst.x = narrow(op.second);
                inst.imm_a = w(op.second);
                return true;
            case StringMethodOperator::atoi:
            case StringMethodOperator::atohex:
            case StringMethodOperator::atooct:
            case StringMethodOperator::atobin:
                if (!string(op.source) || !integer_result()) {
                    return false;
                }
                set(StrOp::to_integer);
                inst.d = narrow(op.destination);
                inst.z = op.source;
                inst.imm_a = radix(op.operation);
                return true;
            case StringMethodOperator::itoa:
            case StringMethodOperator::hextoa:
            case StringMethodOperator::octtoa:
            case StringMethodOperator::bintoa:
                if (!string(op.source) || !integer(op.first)) {
                    return false;
                }
                set(StrOp::from_integer);
                inst.offset = op.source;
                inst.y = narrow(op.first);
                inst.width = w(op.first);
                inst.imm_a = radix(op.operation);
                return true;
            case StringMethodOperator::vhdl_integer_value:
            case StringMethodOperator::vhdl_enumeration_value:
            case StringMethodOperator::vhdl_physical_value:
            case StringMethodOperator::atoreal:
            case StringMethodOperator::vhdl_composite_element:
            case StringMethodOperator::vhdl_character_element:
            case StringMethodOperator::vhdl_string_fill:
            case StringMethodOperator::vhdl_string_value:
            case StringMethodOperator::vhdl_string_image: {
                // The reference's pure parse and split routines
                // (execute_string_method), with its operands: the argument
                // string of an enumeration's literals or a physical type's
                // units, the element index and count (or a fill's length
                // and character), a 64-bit result or a string.
                using M = StringMethodOperator;
                const bool element = op.operation == M::vhdl_composite_element
                    || op.operation == M::vhdl_character_element
                    || op.operation == M::vhdl_string_fill;
                const bool argument = op.operation == M::vhdl_enumeration_value
                    || op.operation == M::vhdl_physical_value;
                if (!string(op.source) || (argument && !string(op.argument))) {
                    return false;
                }
                set(StrOp::method);
                inst.z = op.source;
                inst.imm_a = static_cast<std::uint64_t>(op.operation);
                std::uint8_t flags = argument ? str_method_argument : 0U;
                if (op.operation == M::vhdl_physical_value
                    && op.time_unit_femtoseconds != 0U) {
                    flags |= str_method_ticks;
                }
                if (argument) {
                    inst.imm_b = op.argument;
                }
                if (element) {
                    if (!integer(op.first) || !integer(op.second)
                        || !string(op.string_destination)) {
                        return false;
                    }
                    inst.x = narrow(op.first);
                    inst.y = narrow(op.second);
                    inst.imm_a |= static_cast<std::uint64_t>(w(op.first)) << 8U
                        | static_cast<std::uint64_t>(w(op.second)) << 16U;
                    inst.offset = op.string_destination;
                    flags |= str_method_first | str_method_second | str_method_string;
                } else if (op.operation == M::vhdl_string_value
                    || op.operation == M::vhdl_string_image) {
                    // A string result of the source string alone.
                    if (!string(op.string_destination)) {
                        return false;
                    }
                    inst.offset = op.string_destination;
                    flags |= str_method_string;
                } else {
                    if (op.destination >= register_count || w(op.destination) != 64U) {
                        return false;
                    }
                    inst.d = narrow(op.destination);
                    flags |= str_method_scalar;
                }
                inst.flags = flags;
                return true;
            }
            default:
                return false;
            }
        } else {
            return false;
        }
    };
    // An emitter that declines leaves the instruction as it found it: the
    // fallback (the generic bridge) must not inherit the attempt's fields
    // (a string file in aux 2 reads as an inert attempt-start report).
    const auto emit_str = [&](KInst& inst, const auto& op) -> bool {
        const auto before = inst;
        if (emit_str_fields(inst, op)) {
            return true;
        }
        inst = before;
        return false;
    };
    // A frame operation of a recursive callable (body.frame_stack_base):
    // the registers its identity's pushes list, those a pop keeps marked.
    // The items (register-file indices) follow the wide storage's
    // assignment, at the end of the translation.
    // A frame whose callable lists strings, containers or private arrays
    // (storage_frames) has sub 1 and y its operation: the runtime saves or
    // restores those after the registers (frame_storage).
    const auto lower_frame = [&](KInst& inst, const std::uint32_t identity,
                                 const bool push,
                                 const std::vector<RegisterId>& preserve,
                                 const std::uint32_t pc) {
        const auto found = frame_lists.find(identity);
        if (found == frame_lists.end()) {
            throw reject("frame_identity");
        }
        CompiledBody::FrameSave save;
        save.identity = identity;
        save.register_begin = static_cast<std::uint32_t>(body.frame_registers.size());
        for (const auto id : found->second) {
            if (id >= register_count) {
                throw reject("register_width");
            }
            const bool keep = !push
                && std::ranges::find(preserve, id) != preserve.end();
            body.frame_registers.push_back(id | (keep ? 0x80000000U : 0U));
        }
        save.register_end = static_cast<std::uint32_t>(body.frame_registers.size());
        save.pc = pc;
        inst.op = push ? KOp::frame_push : KOp::frame_pop;
        inst.x = body.frame_stack_base;
        inst.aux = static_cast<std::uint32_t>(body.frame_saves.size());
        if (storage_frames.contains(identity)) {
            inst.sub = 1U;
            inst.y = pc;
        }
        body.frame_saves.push_back(save);
    };
    // A jump to an activation's exit operation (body_end) ends the body. A
    // behavioral thread has no such exit: its family accesses are expanded
    // from body_end on (expand_family_accesses), so a jump there enters them.
    const auto map_target = [&](const InstructionIndex target) -> std::uint32_t {
        if ((vhdl || expanded) && !behavioral && target == stop) {
            return end - begin;
        }
        return target >= begin && target < end ? target - begin : end - begin;
    };
    const auto owned_narrow_slot = [&](const SignalId signal)
        -> std::optional<std::uint32_t> {
        if (signal >= slot_of_signal_.size()) {
            throw reject("signal_range");
        }
        if (family_of_signal_[signal] != no_slot) {
            throw reject("proxy_access");
        }
        auto slot = slot_of_signal_[signal];
        if (slot == no_slot && mirror_of_signal_[signal] != no_slot
            && slots_[mirror_of_signal_[signal]].planes == 2U) {
            // A mirrored host signal reads like a slot.
            slot = mirror_of_signal_[signal];
        }
        if (slot == no_slot) {
            return std::nullopt;
        }
        if (slots_[slot].words != 1U) {
            throw reject("wide_slot");
        }
        return slot;
    };
    const auto owned_slot = [&](const SignalId signal)
        -> std::optional<std::uint32_t> {
        if (signal >= slot_of_signal_.size()) {
            throw reject("signal_range");
        }
        if (family_of_signal_[signal] != no_slot) {
            throw reject("proxy_access");
        }
        const auto slot = slot_of_signal_[signal];
        if (slot == no_slot) {
            return std::nullopt;
        }
        return slot;
    };
    body.code.reserve(end - begin);
    std::vector<RegisterId> operand_reads;
    std::optional<RegisterId> operand_write;
    bool has_wide = false;
    // A wide owned slot read whose register only feeds narrow selections,
    // in a member that never writes the slot, is read in place.
    std::vector<std::uint32_t> field_slot(register_count, no_slot);
    // Likewise a family proxy read whose narrow selections each lie in one
    // leaf, in a member that never writes the family: each selection loads
    // its leaf (family_leaf).
    std::vector<std::uint32_t> field_family(register_count, no_slot);
    // Wide registers of fixed width (threads included: their wide values are
    // read and written through thread_register/set_thread_register, which
    // know the chunks) live in chunks of the register file (CompiledBody::
    // wide_base); instructions name them by register until storage is
    // assigned after translation.
    // FSIM_KERNEL_WIDE_MASK (diagnostic): the wide lowerings to use (bit 0
    // ReadSignal, 1 CopyRegister, 2 LoadConstant, 3 Concatenate, 4
    // DynamicPartInsert, 5 writes, 6 arithmetic and logic); 0 keeps every
    // register in wide_registers.
    static const std::uint32_t wide_mask = [] {
        const char* text = std::getenv("FSIM_KERNEL_WIDE_MASK");
        return text == nullptr ? ~0U
                               : static_cast<std::uint32_t>(std::strtoul(text, nullptr, 0));
    }();
    const auto chunked = [&](const RegisterId reg) {
        return wide_mask != 0U && reg < register_count && width[reg] > 64U
            && width[reg] != polymorphic && field_slot[reg] == no_slot
            && field_family[reg] == no_slot;
    };
    // KOp::coverage for a code coverage hit and for a toggle (its counters
    // in the body's coverage_counters): narrow registers, or chunked wide
    // ones (placed with the wide storage). A Logic9 register's word reads
    // 'L' and 'H' as 0 and 1 and the others as unknown, which are the
    // reference's toggle bits (code_coverage_toggle_bit).
    const auto emit_coverage = [&](KInst& inst, const Operation& operation,
                                   const std::uint32_t pc) -> bool {
        if (const auto* hit = operation_get_if<CodeCoverageHit>(&operation)) {
            inst.op = KOp::coverage;
            inst.sub = 0U;
            inst.imm_a = hit->counter.value;
            inst.aux = pc;
            return true;
        }
        const auto* toggle = operation_get_if<CodeCoverageToggle>(&operation);
        if (toggle == nullptr) {
            return false;
        }
        const auto narrow_sample = [&](const RegisterId reg) {
            return reg < register_count && width[reg] != 0U && width[reg] <= 64U;
        };
        const bool wide = chunked(toggle->previous) && chunked(toggle->current);
        if (!wide && !(narrow_sample(toggle->previous) && narrow_sample(toggle->current))) {
            throw reject("toggle_registers");
        }
        // record_code_coverage_toggles' bit count.
        const auto bits = std::min<std::size_t>(
            { width[toggle->previous], width[toggle->current], toggle->counters.size() / 2U });
        inst.op = KOp::coverage;
        inst.sub = wide ? coverage_toggle | coverage_wide : coverage_toggle;
        inst.x = wide ? toggle->previous : narrow(toggle->previous);
        inst.y = wide ? toggle->current : narrow(toggle->current);
        inst.imm_a = body.coverage_counters.size();
        inst.imm_b = bits;
        for (std::size_t at = 0U; at < 2U * bits; ++at) {
            body.coverage_counters.push_back(toggle->counters[at].value);
        }
        inst.aux = pc;
        return true;
    };
    // A VHDL register may hold Logic9 values whatever its declared kind
    // (only ReadSignal, LoadConstant and CopyRegister coerce to it), so
    // every chunked VHDL register has 'U' masks.
    const auto has_unknowns = [&](const RegisterId reg) {
        return vhdl || kind_of(reg) == ValueKind::logic9;
    };
    // KOp::str format for an argument of $sformatf, $sformat or $swrite
    // (IEEE 1800-2023 21.3.3) or a VHDL TextIO WRITE (IEEE 1076-2019 16.4):
    // its record in the body's string_formats, a narrow or chunked value
    // register (with 'U' and weak masks when it has unknowns) and a narrow
    // field width register.
    const auto emit_str_format_fields = [&](KInst& inst, const StringMethod& op) -> bool {
        using M = StringMethodOperator;
        if (member.string_file == no_slot || op.source >= string_count
            || !string_format_operation(op.operation)) {
            return false;
        }
        const bool dynamic_string = op.operation == M::format_string_dynamic_field;
        const bool dynamic_packed = op.operation == M::format_packed_dynamic_field;
        const bool reads_value = op.operation == M::format_packed || dynamic_packed
            || op.operation == M::format_vhdl_time
            || (op.operation == M::format_time && op.time_unit_femtoseconds != 0U);
        const auto valid = [&](const RegisterId reg) {
            return reg < register_count && width[reg] != 0U && width[reg] != polymorphic;
        };
        inst = KInst { };
        inst.op = KOp::str;
        inst.sub = static_cast<std::uint8_t>(StrOp::format);
        inst.aux = member.string_file;
        inst.offset = op.source;
        if (op.operation == M::format_string || dynamic_string) {
            if (op.argument >= string_count) {
                return false;
            }
            inst.z = op.argument;
        }
        auto value_kind = ValueKind::logic4;
        if (reads_value) {
            if (!valid(op.first)) {
                return false;
            }
            if (chunked(op.first)) {
                inst.flags = static_cast<std::uint8_t>(str_format_wide
                    | (has_unknowns(op.first) ? str_format_masks : 0U));
                inst.x = op.first;
            } else if (width[op.first] <= 64U) {
                inst.x = narrow(op.first);
            } else {
                return false;
            }
            inst.width = static_cast<std::uint32_t>(width[op.first]);
            value_kind = kind_of(op.first);
        }
        auto width_kind = ValueKind::logic4;
        if (dynamic_string || dynamic_packed) {
            const auto field = dynamic_string ? op.first : op.second;
            if (!valid(field) || width[field] > 64U) {
                return false;
            }
            inst.y = narrow(field);
            inst.imm_b = width[field];
            width_kind = kind_of(field);
        }
        inst.imm_a = body.string_formats.size();
        const auto record = string_format_record(op, value_kind, width_kind);
        body.string_formats.insert(body.string_formats.end(), record.begin(), record.end());
        return true;
    };
    // An emitter that declines leaves the instruction as it found it: the
    // fallback (the generic bridge) must not inherit the attempt's fields
    // (a string file in aux 2 reads as an inert attempt-start report).
    const auto emit_str_format = [&](KInst& inst, const StringMethod& op) -> bool {
        const auto before = inst;
        if (emit_str_format_fields(inst, op)) {
            return true;
        }
        inst = before;
        return false;
    };
    // A sampled-value read the kernel loads inline (KOp::sva_sampled_load;
    // KOp::wide_load sub 4 and 5 for a wide result): $sampled of the Preponed
    // value (a signal the kernel's sampled state holds, plan_sampled_state),
    // or a clocked history read
    // ($rose, $fell, $stable, $changed, $past, $sampled with a clock) of a
    // signal whose ring the plan lays out, of any width and any value kind
    // (a Logic9 signal reads through the Logic9 to Logic4 mapping of the
    // host read, IEEE 1800-2023 21.2.1.3). The global-clocking forms are
    // inline only for $future_gclk, which is the signal's current value (a
    // plain read, 16.9.4); $rising_gclk, $falling_gclk, $steady_gclk and
    // $changing_gclk compare it with the sampled value and read the host.
    const auto inline_sampled_read = [&](const ReadSignal& op) {
        if (!sampled_read(op) || op.signal.id() >= impl_.signals.size()
            || signal_width(op.signal.id()) == 0U) {
            return false;
        }
        const bool wide_result = signal_width(op.signal.id()) > 64U
            && (op.kind == SignalReadKind::sampled
                || op.kind == SignalReadKind::past);
        // A Logic9 signal reads through the Logic4 mapping (21.2.1.3; 'H' is
        // 1, 'L' is 0, 'U', 'W' and '-' are x) into any register.
        if (wide_result
            && (!chunked(op.destination) || (wide_mask & 1U) == 0U
                || width[op.destination] != signal_width(op.signal.id()))) {
            return false;
        }
        switch (op.kind) {
        case SignalReadKind::sampled:
            if (!op.clock) {
                return sampled_words_offset(op.signal.id()).has_value();
            }
            [[fallthrough]];
        case SignalReadKind::rose:
        case SignalReadKind::fell:
        case SignalReadKind::stable:
        case SignalReadKind::changed:
        case SignalReadKind::past:
            if (!op.clock || op.ticks == 0U
                || !sampled_ring_offset(Impl::SampledHistoryKey {
                           op.signal.id(), runtime::simir::optional_signal_id(op.clock), op.clock_edge, runtime::simir::optional_signal_id(op.gate),
                           ProcessSchedulingDomain::systemverilog })
                        .has_value()) {
                return false;
            }
            if (op.kind == SignalReadKind::sampled || op.kind == SignalReadKind::past) {
                return true;
            }
            // A value change function also reads the Preponed value, which a
            // time step that is not a tick of its clock compares (16.9.3);
            // the kernel holds the Preponed words of every signal its
            // members sample (plan_sampled_state).
            return sampled_words_offset(op.signal.id()).has_value();
        default:
            return false;
        }
    };
    // The words of a signal's default (an empty history read, the signal's
    // value at the start of simulation) in the layout of a ring entry: its
    // planes of ceil(width / 64) words each (two for a Logic4 signal, four
    // for a Logic9 one), appended to the body's wide constants two to a
    // word pair. Returns the index of the first pair.
    const auto sampled_default_constants = [&](const SignalId signal) {
        const auto& value = impl_.get_signal(signal).initial_value;
        const auto chunks = wide_chunks(static_cast<std::uint32_t>(value.width()));
        std::vector<std::uint64_t> words;
        const auto plane = [&](const std::span<const std::uint64_t> source) {
            for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                words.push_back(chunk < source.size() ? source[chunk] : 0U);
            }
        };
        if (value.is_logic9()) {
            for (std::size_t index = 0U; index < 4U; ++index) {
                plane(value.logic9_plane_words(index));
            }
        } else {
            plane(value.aval_words());
            plane(value.bval_words());
        }
        const auto first = body.wide_constants.size();
        for (std::size_t at = 0U; at < words.size(); at += 2U) {
            body.wide_constants.push_back(
                { words[at], at + 1U < words.size() ? words[at + 1U] : 0U });
        }
        return first;
    };
    // A write through a dynamic index (IEEE 1800-2023 11.5.1: an unknown or
    // out-of-range one writes nothing; 1076-2019 8.4: a checked one) or a
    // dynamic part select (11.5.1) to a host signal, the host applying it as
    // it applies a static one: store_host (narrow source: x, index or part
    // base register y, aux the selection's position + 1 in indices, or in
    // parts when offset is 1) and wide_store sub 3 (chunked source: imm_a the
    // position + 1, from bit 32 for a part). The domain is the member's, the
    // flags flag_blocking and flag_strict.
    const auto host_dynamic_write = [&](KInst& inst, const SignalId signal,
                                        const RegisterId source, const RegisterId index,
                                        const SignalUpdateDomain domain, const bool blocking,
                                        const bool strict, const bool part,
                                        const DynamicIndex* selection,
                                        const DynamicPartIndex* part_selection) {
        inst.d = signal;
        inst.y = index;
        inst.width = width[source];
        inst.flags = static_cast<std::uint8_t>(
            (blocking ? flag_blocking : 0U) | (strict ? flag_strict : 0U));
        const auto position = static_cast<std::uint64_t>(
            (part ? body.parts.size() : body.indices.size()) + 1U);
        if (chunked(source)) {
            inst.op = KOp::wide_store;
            inst.sub = 3U;
            inst.x = source;
            inst.aux = has_unknowns(source) ? 1U : 0U;
            inst.imm_b = static_cast<std::uint64_t>(domain);
            inst.imm_a = part ? (std::uint64_t { 1 } << 32U) | position : position;
        } else {
            inst.op = KOp::store_host;
            inst.x = narrow(source);
            inst.sub = static_cast<std::uint8_t>(domain);
            inst.aux = static_cast<std::uint32_t>(position);
            inst.offset = part ? 1U : 0U;
        }
        if (part) {
            body.parts.push_back(*part_selection);
        } else {
            body.indices.push_back(*selection);
        }
    };
    // A VHDL register read only as the value of assignments to four-state
    // slots (a SystemVerilog net, as on a VHDL inout it alone drives): the
    // assignment maps 'H', 'L', 'W' and '-' to four states, so a constant
    // with those codes loads as its four-state value instead of leaving
    // compiled execution.
    // A behavioral member's registers persist across its suspensions and are
    // observable (a process variable read by the embedder or the debugger), so
    // none is a sink: a nine-value constant keeps its codes.
    std::vector<std::uint8_t> four_state_sink(
        vhdl ? register_count : 0U, behavioral ? 0U : 1U);
    // A VHDL register that only carries a constant into assignments to
    // resolved slots (a SystemVerilog net with several sources), each
    // directly after the constant's load: such an assignment takes the
    // constant's nine values from the load (store_vhdl sub 2 and 3), so 'H',
    // 'L', 'W' and '-' enter the net's resolution as they are.
    std::vector<std::uint8_t> net_constant(vhdl ? register_count : 0U, 1U);
    // The register an assignment to a resolved slot at `pc` stores, when the
    // operation before it loads that register with a constant.
    const auto constant_into_net = [&](const std::uint32_t pc)
        -> std::optional<RegisterId> {
        std::optional<RegisterId> source;
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, WriteBlocking>
                || std::is_same_v<T, WriteBlockingSlice>
                || std::is_same_v<T, WriteUpdate>
                || std::is_same_v<T, WriteUpdateSlice>
                || std::is_same_v<T, WriteProjected>
                || std::is_same_v<T, WriteProjectedSlice>
                || std::is_same_v<T, WriteBlockingDynamicSlice>
                || std::is_same_v<T, WriteUpdateDynamicSlice>
                || std::is_same_v<T, WriteProjectedDynamicSlice>) {
                const auto slot = owned_slot(op.signal.id());
                if (!slot || !slots_[*slot].resolved || pc == begin
                    || skip[pc - 1U] != 0U) {
                    return;
                }
                if constexpr (std::is_same_v<T, WriteProjected>
                    || std::is_same_v<T, WriteProjectedSlice>
                    || std::is_same_v<T, WriteProjectedDynamicSlice>) {
                    // A delayed, transport, reject or projecting driver's
                    // assignment is the projected-waveform instruction
                    // (KOp::net_delay sub 1), not a store: it reads the
                    // constant's register with its nine values.
                    if (op.delay != 0U || op.rejection != 0U
                        || op.mode != ProjectedDelayMode::inertial
                        || member_projects(member_index, op.signal.id())) {
                        return;
                    }
                }
                const auto* load = operation_get_if<LoadConstant>(
                    &member.operations()[pc - 1U]);
                if (load != nullptr && load->destination == op.source) {
                    source = op.source;
                }
            }
        }, member.operations()[pc]);
        return source;
    };
    if (vhdl) {
        for (std::uint32_t pc = begin; pc < end; ++pc) {
            if (skip[pc] != 0U) {
                continue;
            }
            const auto& operation = member.operations()[pc];
            complete_operation_registers(operation, operand_reads, operand_write);
            std::optional<RegisterId> stored;
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteUpdate>
                    || std::is_same_v<T, WriteUpdateSlice>
                    || std::is_same_v<T, WriteProjected>
                    || std::is_same_v<T, WriteProjectedSlice>) {
                    if (const auto slot = owned_slot(op.signal.id());
                        slot && slots_[*slot].planes == 2U
                        && !slots_[*slot].resolved) {
                        stored = op.source;
                    }
                }
            }, operation);
            const auto into_net = constant_into_net(pc);
            for (const auto reg : operand_reads) {
                if (reg < register_count && reg != stored) {
                    four_state_sink[reg] = 0U;
                }
                if (reg < register_count && reg != into_net) {
                    net_constant[reg] = 0U;
                }
            }
        }
    }
    // A constant with codes four-state values do not hold ('H', 'L', 'W',
    // '-').
    const auto weak_codes = [](const PackedLogic4& value) {
        return has_weak_codes(value);
    };
    const auto four_state_constant = [&](const LoadConstant& op) {
        return vhdl && op.destination < register_count && op.value.is_logic9()
            && (four_state_sink[op.destination] != 0U
                || (net_constant[op.destination] != 0U && weak_codes(op.value)));
    };
    // The assignment at `pc` stores a nine-value constant into a resolved
    // slot (net_constant): the position of the constant's load.
    const auto net_constant_load = [&](const std::uint32_t pc)
        -> std::optional<std::uint32_t> {
        const auto source = vhdl ? constant_into_net(pc) : std::nullopt;
        if (!source || *source >= register_count || net_constant[*source] == 0U
            || !weak_codes(operation_get<LoadConstant>(
                member.operations()[pc - 1U]).value)) {
            return std::nullopt;
        }
        return pc - 1U;
    };
    // The codes of the constant loaded at `load`, appended to the body's
    // constants as kind 3 writes read them (StaticKernelWrite): their index.
    const auto net_constant_codes = [&](const std::uint32_t load) {
        const auto& value = operation_get<LoadConstant>(member.operations()[load]).value;
        const auto index = body.wide_constants.size();
        const auto value_width = static_cast<std::uint32_t>(value.width());
        for (std::uint32_t done = 0U; done < value_width; done += 64U) {
            const auto chunk = [&](const std::uint32_t plane) {
                const auto words = value.logic9_plane_words(plane);
                return done / 64U < words.size()
                    ? words[done / 64U] & kernel_word::mask(std::min(64U, value_width - done))
                    : 0U;
            };
            body.wide_constants.push_back({ chunk(0U), chunk(1U) });
            body.wide_constants.push_back({ chunk(2U), chunk(3U) });
        }
        return index;
    };
    // A store to a resolved slot (store_slot sub 2 and 3) carries the
    // slot's shape for generated code: imm_b its source count and, from bit
    // 32, the member's source; aux its width.
    // The source count of a resolved slot as generated code takes it, with
    // net_nine_bit for a slot of nine states and net_user_bit for one a
    // resolution function of the design's own resolves (detail::NetShape).
    const auto net_source_count = [&](const std::uint32_t slot) {
        return std::uint64_t { slots_[slot].net_processes.size() }
            | (slots_[slot].nine() ? std::uint64_t { net_nine_bit } : 0U)
            | (slots_[slot].user ? std::uint64_t { net_user_bit } : 0U);
    };
    const auto net_store = [&](KInst& inst, const std::uint32_t slot) {
        if (slots_[slot].resolved) {
            inst.imm_b = net_source_count(slot)
                | std::uint64_t { net_source_index(slot, member.process) } << 32U;
            inst.aux = slots_[slot].width;
        }
    };
    const auto family_leaf = [&](const std::uint32_t family,
                                 const std::uint32_t offset,
                                 const std::uint32_t count) -> const FamilyLeaf* {
        for (const auto& leaf : families_[family].leaves) {
            if (leaf.offset <= offset && count <= leaf.width
                && offset - leaf.offset <= leaf.width - count) {
                return &leaf;
            }
        }
        return nullptr;
    };
    // The leaf a write of `count` bits at `offset` of a family proxy
    // replaces exactly.
    const auto proxy_leaf = [&](const SignalId signal, const std::uint32_t offset,
                                const std::uint32_t count) -> const FamilyLeaf* {
        if (signal >= family_of_signal_.size()
            || family_of_signal_[signal] == no_slot) {
            return nullptr;
        }
        const auto* leaf = family_leaf(family_of_signal_[signal], offset, count);
        return leaf != nullptr && leaf->offset == offset && leaf->width == count
            ? leaf : nullptr;
    };
    {
        // Families and slots this member writes, as sorted lists: a member
        // writes few of them, and dense flags over every slot cost more to
        // clear than the member takes to compile.
        std::vector<std::uint32_t> written_families;
        std::vector<std::uint32_t> definitions(register_count, 0U);
        std::vector<std::uint8_t> other_use(register_count, 0U);
        // An update-commit program's result is read after its pass
        // (run_resolver): the register keeps the whole value, though no
        // operation reads it (a 128-bit port's driving value, `r0 := port`).
        if (const auto result = member.resolver
                ? resolver_outputs_.find(member.process) : resolver_outputs_.end();
            result != resolver_outputs_.end() && result->second < register_count) {
            other_use[result->second] = 1U;
        }
        // Registers read by a wide static Extract (more than 64 bits): read
        // in place only from a two-plane slot (KOp::wide_load sub 0 of the
        // field, inst.offset its first bit).
        std::vector<std::uint8_t> wide_field_use(register_count, 0U);
        // A written slot may still be read in place when no write to it,
        // no backward jump and no call lies between the read and its last
        // selection (straight-line read-before-write, as in RAM models).
        std::vector<std::uint32_t> definition_pc(register_count, 0U);
        std::vector<std::uint32_t> last_use(register_count, 0U);
        std::vector<std::pair<std::uint32_t, std::uint32_t>> slot_writes;
        std::vector<std::uint32_t> barriers;
        for (std::uint32_t pc = begin; pc < end; ++pc) {
            if (skip[pc] != 0U) {
                continue;
            }
            const auto& operation = member.operations()[pc];
            complete_operation_registers(operation, operand_reads, operand_write);
            if (operand_write && *operand_write < register_count) {
                ++definitions[*operand_write];
                definition_pc[*operand_write] = pc;
            }
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, Jump>) {
                    if (op.target <= pc) {
                        barriers.push_back(pc);
                    }
                } else if constexpr (std::is_same_v<T, Branch>) {
                    if (op.when_true <= pc || op.when_false <= pc) {
                        barriers.push_back(pc);
                    }
                } else if constexpr (std::is_same_v<T, Call>
                    || std::is_same_v<T, Return> || std::is_same_v<T, Halt>
                    || std::is_same_v<T, ReturnSubprogram>
                    || std::is_same_v<T, WaitSensitivity>
                    || behavioral_suspension<T>) {
                    barriers.push_back(pc);
                } else if constexpr (std::is_same_v<T, DebugPoint>) {
                    // A stoppable point: the debugger may deposit a value
                    // while the thread is stopped there.
                    if (debug_points_ && debug_point_executable(op.kind)) {
                        barriers.push_back(pc);
                    }
                } else if constexpr (std::is_same_v<T, Extract>
                    || std::is_same_v<T, DynamicPartSelect>
                    || std::is_same_v<T, DynamicExtract>) {
                    if (op.source < register_count) {
                        last_use[op.source] = std::max(last_use[op.source], pc);
                    }
                }
            }, operation);
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, ReadSignal>) {
                    // A sampled value is the host's history, not the slot
                    // an in-place field read would see.
                    if (sampled_read(op)) {
                        for (const auto reg : operand_reads) {
                            other_use[reg] = 1U;
                        }
                        return;
                    }
                    if (op.signal.id() < family_of_signal_.size()
                        && family_of_signal_[op.signal.id()] != no_slot
                        && op.destination < register_count) {
                        field_family[op.destination]
                            = family_of_signal_[op.signal.id()];
                    }
                    auto slot = op.signal.id() < slot_of_signal_.size()
                        ? slot_of_signal_[op.signal.id()] : no_slot;
                    if (slot == no_slot && op.signal.id() < mirror_of_signal_.size()) {
                        slot = mirror_of_signal_[op.signal.id()];
                    }
                    if (slot != no_slot && slots_[slot].words != 1U
                        && op.destination < register_count) {
                        field_slot[op.destination] = slot;
                    }
                } else if constexpr (std::is_same_v<T, Extract>
                    || std::is_same_v<T, DynamicPartSelect>
                    || std::is_same_v<T, DynamicExtract>) {
                    for (const auto reg : operand_reads) {
                        if (reg != op.source && reg < register_count) {
                            other_use[reg] = 1U;
                        }
                    }
                    if constexpr (requires { op.width; }) {
                        if (op.width > 64U && op.source < register_count) {
                            // A wide static field of an in-place read is
                            // loaded from the slot's words into its wide
                            // destination (KOp::wide_load at inst.offset):
                            // an element of a large constant or generic
                            // (`tpd(k)` of 2304 pairs) without copying the
                            // whole value. VHDL members only: a
                            // SystemVerilog member writes such a value as
                            // native 64-bit pieces of the read register.
                            bool field = false;
                            if constexpr (std::is_same_v<T, Extract>) {
                                field = vhdl && (wide_mask & 1U) != 0U
                                    && op.destination < register_count
                                    && width[op.destination] == op.width
                                    && width[op.source] != polymorphic
                                    && op.offset <= width[op.source]
                                    && op.width <= width[op.source] - op.offset;
                            }
                            if (field) {
                                wide_field_use[op.source] = 1U;
                            } else {
                                other_use[op.source] = 1U;
                            }
                        }
                    }
                    if (op.source < register_count
                        && field_family[op.source] != no_slot) {
                        bool fits = false;
                        if constexpr (std::is_same_v<T, Extract>) {
                            fits = op.width != 0U && op.width <= 64U
                                && family_leaf(field_family[op.source],
                                       op.offset, op.width) != nullptr;
                        }
                        if (!fits) {
                            field_family[op.source] = no_slot;
                        }
                    }
                    return;
                }
                if constexpr (requires { op.signal; }) {
                    // VHDL signal assignments are deferred to the end of the
                    // round, so only immediate (shared-variable) writes can
                    // change a slot under an in-place read.
                    constexpr bool immediate = std::is_same_v<T, WriteBlocking>
                        || std::is_same_v<T, WriteBlockingSlice>
                        || std::is_same_v<T, WriteBlockingDynamicSlice>
                        || std::is_same_v<T, WriteBlockingDynamicPartSlice>;
                    if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(op.signal)>>
                        && !std::is_same_v<T, ReadSignal>) {
                        if (::fsim::runtime::simir::signal_field_id(op.signal) < family_of_signal_.size()
                            && family_of_signal_[::fsim::runtime::simir::signal_field_id(op.signal)] != no_slot) {
                            written_families.push_back(family_of_signal_[::fsim::runtime::simir::signal_field_id(op.signal)]);
                        }
                        if (::fsim::runtime::simir::signal_field_id(op.signal) < slot_of_signal_.size()
                            && slot_of_signal_[::fsim::runtime::simir::signal_field_id(op.signal)] != no_slot
                            && (!vhdl || immediate)) {
                            slot_writes.emplace_back(slot_of_signal_[::fsim::runtime::simir::signal_field_id(op.signal)], pc);
                        }
                    }
                }
                for (const auto reg : operand_reads) {
                    if (reg < register_count) {
                        other_use[reg] = 1U;
                    }
                }
            }, operation);
        }
        std::ranges::sort(written_families);
        std::vector<std::uint32_t> written_slots;
        written_slots.reserve(slot_writes.size());
        for (const auto& [slot, at] : slot_writes) {
            written_slots.push_back(slot);
        }
        std::ranges::sort(written_slots);
        const auto written_slot = [&](const std::uint32_t slot) {
            return std::ranges::binary_search(written_slots, slot);
        };
        const auto unwritten_between = [&](const std::uint32_t reg) {
            const auto from = definition_pc[reg];
            const auto to = last_use[reg];
            if (to <= from) {
                return false;
            }
            return std::ranges::none_of(slot_writes, [&](const auto& write) {
                       return write.first == field_slot[reg] && write.second > from
                           && write.second < to;
                   })
                && std::ranges::none_of(barriers, [&](const std::uint32_t pc) {
                       return pc >= from && pc <= to;
                   });
        };
        for (std::uint32_t reg = 0U; reg < register_count; ++reg) {
            if (field_slot[reg] != no_slot
                && (definitions[reg] != 1U || other_use[reg] != 0U
                    || (wide_field_use[reg] != 0U
                        && (slots_[field_slot[reg]].planes != 2U
                            || width[reg] != slots_[field_slot[reg]].width))
                    || (written_slot(field_slot[reg])
                        && !unwritten_between(reg)))) {
                field_slot[reg] = no_slot;
            }
        }
        // A leaf written by this member (directly or through the proxy)
        // or a barrier between the read and its last selection could
        // change what an in-place read sees.
        for (std::uint32_t reg = 0U; reg < register_count; ++reg) {
            if (field_family[reg] == no_slot) {
                continue;
            }
            const auto& family = families_[field_family[reg]];
            const bool leaf_written = std::ranges::any_of(family.leaves,
                [&](const FamilyLeaf& leaf) {
                    return written_slot(leaf.slot);
                });
            const auto from = definition_pc[reg];
            const auto to = last_use[reg];
            if (definitions[reg] != 1U || other_use[reg] != 0U || to <= from
                || std::ranges::binary_search(written_families, field_family[reg])
                || leaf_written
                || std::ranges::any_of(barriers, [&](const std::uint32_t pc) {
                       return pc >= from && pc <= to;
                   })) {
                field_family[reg] = no_slot;
            }
        }
        // A wide field read in place is loaded into its wide destination
        // (KOp::wide_load sub 0 writes the destination's chunks): one whose
        // destination is not a chunked register of its width keeps the
        // whole read.
        for (std::uint32_t pc = begin; pc < end; ++pc) {
            if (skip[pc] != 0U) {
                continue;
            }
            const auto* extract = operation_get_if<Extract>(
                &member.operations()[pc]);
            if (extract == nullptr || extract->width <= 64U
                || extract->source >= register_count
                || field_slot[extract->source] == no_slot) {
                continue;
            }
            if (!chunked(extract->destination)
                || width[extract->destination] != extract->width) {
                field_slot[extract->source] = no_slot;
            }
        }
    }
    // Wide moves (SystemVerilog): ReadSignal of a wide slot whose register
    // only feeds an optional DynamicPartSelect and then one write of a wide
    // slot, in straight-line code that does not write the source, run as
    // one word-level copy (KOp::wide_move).
    std::vector<std::uint8_t> fused_away(end - begin, 0U);
    std::vector<std::optional<KInst>> fused_move(end - begin);
    if (!vhdl) {
        std::vector<std::uint32_t> defs(register_count, 0U);
        std::vector<std::uint32_t> uses(register_count, 0U);
        std::vector<std::uint32_t> use_pc(register_count, 0U);
        for (std::uint32_t pc = begin; pc < end; ++pc) {
            if (skip[pc] != 0U) {
                continue;
            }
            operation_registers(member.operations()[pc], operand_reads,
                operand_write);
            if (operand_write && *operand_write < register_count) {
                ++defs[*operand_write];
            }
            for (const auto reg : operand_reads) {
                if (reg < register_count) {
                    ++uses[reg];
                    use_pc[reg] = pc;
                }
            }
        }
        const auto wide_slot = [&](const SignalId signal) -> std::uint32_t {
            if (signal >= slot_of_signal_.size()
                || family_of_signal_[signal] != no_slot
                || slot_of_signal_[signal] == no_slot) {
                return no_slot;
            }
            const auto slot = slot_of_signal_[signal];
            return slots_[slot].words > 1U && slots_[slot].planes == 2U
                ? slot : no_slot;
        };
        const auto single_use = [&](const RegisterId reg) {
            return reg < register_count && defs[reg] == 1U && uses[reg] == 1U
                && width[reg] > 64U && width[reg] != polymorphic;
        };
        // No control flow in (from, to) and no write there to `signal`.
        const auto straight = [&](const std::uint32_t from, const std::uint32_t to,
                                  const SignalId signal) {
            for (auto pc = from + 1U; pc < to; ++pc) {
                bool ok = true;
                visit_operation([&](const auto& op) {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, Branch> || std::is_same_v<T, Jump>
                        || std::is_same_v<T, Call> || std::is_same_v<T, Return>
                        || std::is_same_v<T, Halt>
                        || std::is_same_v<T, ReturnSubprogram>
                        || std::is_same_v<T, InvokeSubprogram>
                        || std::is_same_v<T, WaitSensitivity>
                        || behavioral_suspension<T>) {
                        ok = false;
                    } else if constexpr (requires { op.signal; }) {
                        if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(op.signal)>>
                            && !std::is_same_v<T, ReadSignal>) {
                            ok = ::fsim::runtime::simir::signal_field_id(op.signal) != signal;
                        }
                    }
                }, member.operations()[pc]);
                if (!ok) {
                    return false;
                }
            }
            return true;
        };
        for (std::uint32_t read_pc = begin; read_pc < end; ++read_pc) {
            if (skip[read_pc] != 0U) {
                continue;
            }
            const auto* read = operation_get_if<ReadSignal>(
                &member.operations()[read_pc]);
            if (read == nullptr || read->kind != SignalReadKind::current
                || read->ticks != 1U || read->clock || read->gate
                || !single_use(read->destination)) {
                continue;
            }
            const auto source = wide_slot(read->signal.id());
            if (source == no_slot
                || slots_[source].width != width[read->destination]) {
                continue;
            }
            KInst move;
            move.op = KOp::wide_move;
            move.x = source;
            auto value = read->destination;
            auto write_pc = use_pc[value];
            std::uint32_t select_pc = no_slot;
            std::optional<DynamicPartIndex> selection;
            if (const auto* select = operation_get_if<DynamicPartSelect>(
                    &member.operations()[write_pc])) {
                if (select->source != value || !single_use(select->destination)
                    || select->width != width[select->destination]
                    || select->base >= register_count
                    || width[select->base] != 32U) {
                    continue;
                }
                select_pc = write_pc;
                move.sub = 1U;
                move.y = select->base;
                move.flags = static_cast<std::uint8_t>(
                    (select->increasing ? flag_increasing : 0U)
                    | (select->source_descending ? flag_descending : 0U)
                    | (select->two_state ? flag_two_state : 0U));
                selection.emplace();
                selection->left = select->left;
                selection->right = select->right;
                selection->base_offset = select->base_offset;
                selection->width = select->width;
                selection->increasing = select->increasing;
                selection->source_descending = select->source_descending;
                value = select->destination;
                write_pc = use_pc[value];
            }
            if (write_pc <= read_pc || write_pc >= end || skip[write_pc] != 0U) {
                continue;
            }
            bool matched = false;
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                constexpr bool whole = std::is_same_v<T, WriteUpdate>
                    || std::is_same_v<T, WriteBlocking>;
                constexpr bool slice = std::is_same_v<T, WriteUpdateSlice>
                    || std::is_same_v<T, WriteBlockingSlice>;
                if constexpr (whole || slice) {
                    if (op.source != value) {
                        return;
                    }
                    const auto target = wide_slot(op.signal.id());
                    // A resolved target is written through wide_store, which
                    // resolves each chunk (emit_wide_net_store); the read,
                    // the selection and the write then stay separate
                    // instructions.
                    if (target == no_slot || slots_[target].resolved) {
                        return;
                    }
                    std::uint32_t offset = 0U;
                    if constexpr (slice) {
                        offset = op.offset;
                    }
                    if (offset > slots_[target].width
                        || width[value] > slots_[target].width - offset
                        || (whole && width[value] != slots_[target].width)) {
                        return;
                    }
                    bool deferred = false;
                    if constexpr (std::is_same_v<T, WriteUpdate>
                        || std::is_same_v<T, WriteUpdateSlice>) {
                        if (op.domain == SignalUpdateDomain::generic) {
                            return;
                        }
                        deferred = op.domain == SignalUpdateDomain::systemverilog_nba;
                    }
                    move.d = target;
                    move.offset = offset;
                    move.width = width[value];
                    // Generated code moves to an unresolved slot chunk by
                    // chunk (emit_wide_move): imm_a the source's words per
                    // plane, imm_b the target's and, from bit 32, the
                    // source's width.
                    move.imm_a = slots_[move.x].words;
                    move.imm_b = slots_[target].words
                        | std::uint64_t { slots_[move.x].width } << 32U;
                    move.flags = static_cast<std::uint8_t>(
                        move.flags | (deferred ? flag_nba : 0U));
                    matched = true;
                }
            }, member.operations()[write_pc]);
            if (!matched || !straight(read_pc, write_pc, read->signal.id())) {
                continue;
            }
            if (selection) {
                // The fused move copies one field of the source: result bit
                // i is source bit first + i, which holds when the declared
                // right bound is the low bound of a descending range or the
                // high bound of an ascending one. Any other selection
                // (a reversed one) stays a wide_alu dynamic_part_select.
                const bool descending = (move.flags & flag_descending) != 0U;
                const auto low = std::min(selection->left, selection->right);
                const auto high = std::max(selection->left, selection->right);
                if (descending ? selection->right != low : selection->right != high) {
                    continue;
                }
            }
            if (select_pc != no_slot) {
                // The base must still hold its value at the write.
                bool base_kept = true;
                for (auto pc = select_pc + 1U; pc < write_pc; ++pc) {
                    operation_registers(member.operations()[pc], operand_reads,
                        operand_write);
                    base_kept = base_kept
                        && (!operand_write || *operand_write != move.y);
                }
                if (!base_kept) {
                    continue;
                }
                fused_away[select_pc - begin] = 1U;
                move.aux = static_cast<std::uint32_t>(body.parts.size());
                body.parts.push_back(*selection);
            }
            fused_away[read_pc - begin] = 1U;
            fused_move[write_pc - begin] = move;
        }
    }
    // Program calls in order: each one's site (KInst::z, REPLAN C1 B1).
    std::uint32_t program_calls = 0U;
    index_proven.assign(end - begin, 0U);
    {
        // The element reads of a STRING the lowerer's index check guards
        // (IEEE 1076-2008 8.4; lower_hir_expression's STRING element read):
        //   at-5 StringLength L of S
        //   at-4 Binary outside = F >=u L
        //   at-3 Branch outside: to the failure report, else to at
        //   at-1 Halt (no fall through)
        //   at   StringMethod getc of S at F
        // entered only through that branch, with no other entry at at-4 or
        // at-3, so F < length(S) whenever F is known (an unknown F takes
        // the read's edge by the branch's policy). Such a read needs no
        // range test (KInst::imm_a, StrOp::index).
        const auto& operations = member.operations();
        const auto size = static_cast<std::uint32_t>(operations.size());
        // Entries other than by falling through, saturated at 2.
        std::vector<std::uint8_t> entries(size + 1U, 0U);
        const auto enter = [&](const InstructionIndex target) {
            if (target <= size && entries[target] < 2U) {
                ++entries[target];
            }
        };
        enter(member.body_begin);
        for (std::uint32_t pc = 0U; pc < size; ++pc) {
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, Jump>) {
                    enter(op.target);
                } else if constexpr (std::is_same_v<T, Branch>) {
                    enter(op.when_true);
                    enter(op.when_false);
                } else if constexpr (std::is_same_v<T, Call>) {
                    enter(op.target);
                    enter(op.return_target);
                } else if constexpr (std::is_same_v<T, Fork>) {
                    for (const auto branch : op.branches) {
                        enter(branch);
                    }
                } else if constexpr (std::is_same_v<T, DisableBlock>) {
                    enter(op.begin);
                    enter(op.end);
                }
            }, operations[pc]);
        }
        const auto kept = [&](const std::uint32_t pc) {
            return pc >= begin && pc < end && skip[pc] == 0U
                && fused_away[pc - begin] == 0U && !fused_move[pc - begin];
        };
        for (std::uint32_t at = begin + 5U; at < end; ++at) {
            const auto* read = operation_get_if<StringMethod>(&operations[at]);
            if (read == nullptr || read->operation != StringMethodOperator::getc) {
                continue;
            }
            const auto* length = operation_get_if<StringLength>(&operations[at - 5U]);
            const auto* outside = operation_get_if<Binary>(&operations[at - 4U]);
            const auto* branch = operation_get_if<Branch>(&operations[at - 3U]);
            const auto* halt = operation_get_if<Halt>(&operations[at - 1U]);
            if (length == nullptr || outside == nullptr || branch == nullptr
                || halt == nullptr || !kept(at - 5U) || !kept(at - 4U)
                || !kept(at - 3U) || !kept(at)) {
                continue;
            }
            const auto index = read->first;
            if (length->source != read->source || length->destination == index
                || outside->operation != BinaryOperator::greater_equal_unsigned
                || outside->lhs != index || outside->rhs != length->destination
                || outside->destination == index
                || outside->destination == length->destination
                || branch->condition != outside->destination
                || branch->when_false != at || branch->when_true == at
                || entries[at] != 1U || entries[at - 3U] != 0U
                || entries[at - 4U] != 0U || index >= register_count
                || length->destination >= register_count || w(index) != 32U
                || w(length->destination) != 32U) {
                continue;
            }
            index_proven[at - begin] = 1U;
        }
    }
    for (std::uint32_t pc = begin; pc < end; ++pc) {
        translating = pc;
        KInst inst;
        if (expanded && pc == stop) {
            // The body's end: the code before it falls through to here.
            inst.op = KOp::jump;
            inst.d = end - begin;
            body.code.push_back(inst);
            continue;
        }
        if (skip[pc] != 0U || fused_away[pc - begin] != 0U) {
            body.code.push_back(inst);
            continue;
        }
        if (fused_move[pc - begin]) {
            body.code.push_back(*fused_move[pc - begin]);
            continue;
        }
        {
            // Null-range values (IEEE 1076-2019 5.3.2.2: an array with a
            // null range has no elements): a register no operation gives a
            // width holds no bits, so an operation that only moves such
            // values around, or writes them to a signal without elements,
            // has no effect and compiles to nothing.
            const auto null = [&](const RegisterId reg) {
                return reg < register_count && null_register[reg] != 0U;
            };
            bool nothing = false;
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, LoadConstant>) {
                    nothing = null(op.destination) && op.value.width() == 0U;
                } else if constexpr (std::is_same_v<T, ReadSignal>) {
                    nothing = null(op.destination)
                        && op.kind == SignalReadKind::current && !op.clock
                        && !op.gate && signal_width(op.signal.id()) == 0U;
                } else if constexpr (std::is_same_v<T, CopyRegister>) {
                    nothing = null(op.destination) && null(op.source);
                } else if constexpr (std::is_same_v<T, Extract>) {
                    nothing = op.width == 0U && null(op.destination);
                } else if constexpr (std::is_same_v<T, Concatenate>) {
                    nothing = op.width == 0U && null(op.destination)
                        && std::ranges::all_of(op.operands, null);
                } else if constexpr (std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteUpdate>
                    || std::is_same_v<T, WriteProjected>) {
                    nothing = null(op.source) && op.signal.id() < slot_of_signal_.size()
                        && signal_width(op.signal.id()) == 0U;
                } else if constexpr (std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteUpdateSlice>
                    || std::is_same_v<T, WriteProjectedSlice>) {
                    nothing = null(op.source) && op.signal.id() < slot_of_signal_.size();
                }
            }, member.operations()[pc]);
            if (nothing) {
                body.code.push_back(inst);
                continue;
            }
        }
        if (vhdl) {
            // A projected assignment (IEEE 1076-2019 10.5.2.2): the kernel's
            // instruction, which reads its registers (sources, run-time
            // delays, a dynamic index) from the register file.
            std::vector<RegisterId> sources;
            bool projected = false;
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, WriteProjected>
                    || std::is_same_v<T, WriteProjectedSlice>
                    || std::is_same_v<T, WriteProjectedDynamicSlice>) {
                    if (op.delay != 0U || op.rejection != 0U
                        || op.mode != ProjectedDelayMode::inertial
                        || member_projects(member_index, op.signal.id())) {
                        projected = true;
                        sources.push_back(op.source);
                        if constexpr (std::is_same_v<T, WriteProjectedDynamicSlice>) {
                            sources.push_back(op.selection.index);
                        }
                    }
                } else if constexpr (std::is_same_v<T, WriteProjectedWaveform>
                    || std::is_same_v<T, WriteProjectedWaveformSlice>
                    || std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
                    projected = true;
                    for (const auto& element : op.elements) {
                        sources.push_back(element.source);
                        if (element.delay_source) {
                            sources.push_back(*element.delay_source);
                        }
                    }
                    if constexpr (std::is_same_v<T, WriteProjectedWaveformDynamicSlice>) {
                        sources.push_back(op.selection.index);
                    }
                }
            }, member.operations()[pc]);
            if (projected) {
                for (const auto source : sources) {
                    if (source >= register_count || width[source] == 0U
                        || width[source] == polymorphic) {
                        throw reject("projected_source");
                    }
                    has_wide = has_wide || width[source] > 64U;
                }
                inst.op = KOp::net_delay;
                inst.sub = 1U;
                inst.x = sources.front();
                inst.y = pc;
                inst.width = width[sources.front()];
                inst.aux = has_unknowns(sources.front()) ? 1U : 0U;
                body.code.push_back(inst);
                continue;
            }
        }
        if (emit_scalar(inst, member.operations()[pc])) {
            body.code.push_back(inst);
            continue;
        }
        if (emit_coverage(inst, member.operations()[pc], pc)) {
            body.code.push_back(inst);
            continue;
        }
        if (const auto* delayed = operation_get_if<WriteNetDelay>(
                &member.operations()[pc])) {
            // An interconnect delay (IEEE 1364-2005 16.2.4) is the kernel's
            // own instruction in every member kind: it reads its source
            // (any width) from the register file and holds its pending
            // changes as kernel timers (StaticKernel::net_delay_write).
            if (delayed->source >= register_count || width[delayed->source] == 0U
                || width[delayed->source] == polymorphic) {
                throw reject("net_delay_source");
            }
            inst.op = KOp::net_delay;
            inst.x = delayed->source;
            inst.y = pc;
            inst.width = width[delayed->source];
            inst.aux = has_unknowns(delayed->source) ? 1U : 0U;
            has_wide = has_wide || width[delayed->source] > 64U;
            body.code.push_back(inst);
            continue;
        }
        {
            // E2 K1: the VITAL operations (VitalDelay, VitalTimingCheck,
            // VitalMemoryDeclare) and the history attributes of a host
            // signal are dedicated instructions in every member kind
            // (KOp::vital_delay, vital_check, vital_memory, host_attribute):
            // their helper reads the operation's registers (any width) from
            // the register file, runs the operation's own routine and
            // writes its result back. x is the operation, y its register
            // base (relocated like a generic instruction's).
            const auto& operation = member.operations()[pc];
            std::optional<KOp> dedicated;
            if (operation_holds<VitalDelay>(operation)) {
                dedicated = KOp::vital_delay;
            } else if (operation_holds<VitalTimingCheck>(operation)) {
                dedicated = KOp::vital_check;
            } else if (operation_holds<VitalMemoryDeclare>(operation)) {
                dedicated = KOp::vital_memory;
            } else if (operation_holds<VhdlAssertApi>(operation)
                || operation_holds<VhdlPslApi>(operation)
                || operation_holds<VhdlPslSample>(operation)) {
                // The STD.ENV assertion controls and counts (IEEE 1076-2019
                // 16.5.6), its PSL API (16.5.8) and the PSL sampling (gate
                // BD2 F-K-V123): KOp::vhdl_assert, the reference's
                // run_vhdl_assert_api, run_vhdl_psl_api or
                // run_vhdl_psl_sample on the operation's registers.
                dedicated = KOp::vhdl_assert;
            } else {
                visit_operation([&](const auto& op) {
                    using T = std::decay_t<decltype(op)>;
                    if constexpr (std::is_same_v<T, SignalEvent>
                        || std::is_same_v<T, SignalActive>
                        || std::is_same_v<T, SignalLastValue>
                        || std::is_same_v<T, SignalLastEvent>
                        || std::is_same_v<T, SignalLastActive>) {
                        // A host signal's attribute without a kernel
                        // history record (the inline load below keeps the
                        // others): the host's history (IEEE 1076-2019
                        // 16.2.4).
                        if (op.signal.id() < slot_of_signal_.size() && !owned(op.signal.id())
                            && (std::is_same_v<T, SignalLastValue>
                                || history_index(op.signal.id(), op.selection) == no_slot)) {
                            dedicated = KOp::host_attribute;
                        }
                    }
                }, operation);
            }
            if (dedicated) {
                std::vector<RegisterId> registers_read;
                std::optional<RegisterId> register_written;
                operation_registers(operation, registers_read, register_written);
                if (register_written) {
                    registers_read.push_back(*register_written);
                }
                for (const auto reg : registers_read) {
                    if (reg >= register_count || width[reg] == 0U
                        || width[reg] == polymorphic) {
                        throw reject(*dedicated == KOp::host_attribute
                                ? "register_width" : "vital_operand");
                    }
                }
                // The operands load into, and the result stores from, the
                // reference registers (generic_load_operands), as for a
                // generic instruction.
                has_wide = true;
                inst.op = *dedicated;
                inst.x = pc;
                inst.y = 0U;
                body.code.push_back(inst);
                continue;
            }
        }
        // E2 K2: a file operation (IEEE 1800-2023 21.3; IEEE 1076-2019
        // 5.5.2, 16.4) or a report statement or message (10.8, 10.9; a
        // SystemVerilog severity message, IEEE 1800-2023 20.10), computed or
        // constant, is a kernel instruction of its own in every member kind
        // the planner admits it in (KOp::file, KOp::string_report): its
        // helper runs the
        // reference's operation on the registers its SimIR operation names,
        // which must have a known width (those a file operation writes
        // besides its result included).
        {
            bool emitted = false;
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (kernel_file_operation<T>
                    || std::is_same_v<T, StringReport> || std::is_same_v<T, Report>) {
                    std::vector<RegisterId> operands;
                    std::optional<RegisterId> result;
                    operation_registers_of(op, operands, result);
                    std::vector<WrittenRegister> written;
                    operation_written_registers_of(op, written);
                    for (const auto& output : written) {
                        operands.push_back(output.reg);
                    }
                    for (const auto operand : operands) {
                        if (operand >= register_count || width[operand] == 0U
                            || width[operand] == polymorphic) {
                            throw reject("file_operand");
                        }
                        has_wide = has_wide || width[operand] > 64U;
                    }
                    if constexpr (std::is_same_v<T, StringReport>) {
                        inst.op = KOp::string_report;
                        inst.sub = string_report_computed;
                    } else if constexpr (std::is_same_v<T, Report>) {
                        inst.op = KOp::string_report;
                        inst.sub = string_report_constant;
                    } else {
                        inst.op = KOp::file;
                        inst.sub = static_cast<std::uint8_t>(file_op_of<T>());
                    }
                    inst.x = pc;
                    inst.y = 0U;
                    emitted = true;
                }
            }, member.operations()[pc]);
            if (emitted) {
                body.code.push_back(inst);
                continue;
            }
        }
        // A delta-mode VHDL member's invocation of a program that returns
        // in the same step (the planner's delta_invocation, REPLAN R7 S6a)
        // takes the behavioral bridge (KOp::generic, invoke_compiled).
        if (behavioral
            || (vhdl && operation_holds<InvokeSubprogram>(member.operations()[pc]))) {
            // Suspensions return to the thread runner; runtime-library
            // operations run through the generic bridge; calls use the
            // synthetic stack; isolated nonrecursive frames compile away.
            bool translated = true;
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, ContainerStringRead>
                    || std::is_same_v<T, ContainerStringWrite>
                    || std::is_same_v<T, AppendContainer>) {
                    // A kernel container of strings, or an append to a kernel
                    // queue or dynamic array; otherwise the generic bridge.
                    if (emit_dyn(inst, op)) {
                        return;
                    }
                }
                if constexpr (std::is_same_v<T, LoadStringConstant>
                    || std::is_same_v<T, CopyStringRegister>
                    || std::is_same_v<T, ConcatenateStrings>
                    || std::is_same_v<T, CompareStrings>
                    || std::is_same_v<T, StringLength>
                    || std::is_same_v<T, StringIndex>
                    || std::is_same_v<T, StringReplaceByte>
                    || std::is_same_v<T, StringMethod>
                    || std::is_same_v<T, PlusArgSelect>
                    || std::is_same_v<T, ReadStringObject>
                    || std::is_same_v<T, WriteStringObject>) {
                    if (emit_str(inst, op)) {
                        return;
                    }
                }
                if constexpr (std::is_same_v<T, StringMethod>) {
                    if (emit_str_format(inst, op)) {
                        return;
                    }
                }
                if constexpr (std::is_same_v<T, RandomValue>) {
                    // $urandom, $urandom_range and $random (18.13, 20.15):
                    // KOp::random. A bound wider than 64 bits stays with the
                    // generic bridge.
                    const auto narrow_bound = [&](const std::optional<RegisterId>& bound) {
                        return !bound
                            || (*bound < register_count && width[*bound] != 0U
                                && width[*bound] <= 64U && width[*bound] != polymorphic);
                    };
                    if (op.destination < register_count && width[op.destination] == 32U
                        && narrow_bound(op.maximum) && narrow_bound(op.minimum)) {
                        inst.op = KOp::random;
                        inst.sub = static_cast<std::uint8_t>(op.kind);
                        inst.width = 32U;
                        inst.d = narrow(op.destination);
                        inst.imm_a = (op.maximum ? 1U : 0U) | (op.minimum ? 2U : 0U);
                        inst.imm_b = 0U;
                        if (op.maximum) {
                            inst.x = narrow(*op.maximum);
                            inst.imm_b |= width[*op.maximum];
                        }
                        if (op.minimum) {
                            inst.y = narrow(*op.minimum);
                            inst.imm_b |= std::uint64_t { width[*op.minimum] } << 32U;
                        }
                        return;
                    }
                }
                if constexpr (behavioral_suspension<T>
                    || std::is_same_v<T, WaitSensitivity>
                    || std::is_same_v<T, Halt>
                    // The end of a shared subprogram program's activation
                    // returns to the invoking thread (invoke_subprogram).
                    || std::is_same_v<T, ReturnSubprogram>) {
                    inst.op = KOp::suspend;
                    inst.x = pc;
                    inst.sub = static_cast<std::uint8_t>(operation_kind_of<T>);
                    inst.aux = 1U;
                    inst.imm_a = std::is_same_v<T, Halt>
                            || std::is_same_v<T, ReturnSubprogram>
                        ? 0U : 1U;
                } else if constexpr (std::is_same_v<T, Display>) {
                    // An attempt-start report (Display::inert) runs only
                    // once a library has bound cbAssertionStart: the
                    // instruction tests the kernel's flag (aux 2) and skips
                    // the call while it is clear, at any time in the run.
                    if (op.inert) {
                        inst.op = KOp::generic;
                        inst.x = pc;
                        inst.y = 0U;
                        inst.aux = 2U;
                    } else {
                        inst.op = KOp::generic;
                        inst.x = pc;
                        inst.y = 0U;
                    }
                } else if constexpr (std::is_same_v<T, FormatContainerPattern>) {
                    // `%p` of a container (IEEE 1800-2023 21.2.1.6) belongs
                    // to its display, a host call: the operation helper
                    // formats the elements of the kernel container the
                    // register names (execute_generic_kind).
                    // A reference-format register takes the reference's
                    // formatter (execute_generic_kind).
                    if ((dyn_container(op.source) == no_container
                            && !member.reference_container(op.source))
                        || op.destination >= member.strings.size()) {
                        throw reject("format_container_source");
                    }
                    inst.op = KOp::generic;
                    inst.x = pc;
                    inst.y = 0U;
                } else if constexpr (std::is_same_v<T, HostRequest>) {
                    // An outcome or pending report is a kernel row; an
                    // attempt-start report (HostRequest::inert) tests the
                    // kernel's bind flag as Display does (aux 2).
                    if (sva_report_request(op)) {
                        emit_sva_report(inst, pc);
                        return;
                    }
                    if (sva_registration(op)) {
                        inst.op = KOp::nop;
                        return;
                    }
                    inst.op = KOp::generic;
                    inst.x = pc;
                    inst.y = 0U;
                    if (op.inert) {
                        inst.aux = 2U;
                    }
                    for (const auto& argument : op.arguments) {
                        if (argument.source >= register_count
                            || width[argument.source] != 32U) {
                            throw reject("host_request_argument");
                        }
                    }
                } else if constexpr (std::is_same_v<T, FormatDisplay>
                    || std::is_same_v<T, StringDisplay>
                    || std::is_same_v<T, TimeDisplay>
                    || std::is_same_v<T, RandomValue>
                    || std::is_same_v<T, ConcatenateStrings>
                    || std::is_same_v<T, LoadStringConstant>
                    || std::is_same_v<T, CopyStringRegister>
                    || std::is_same_v<T, PlusArgSelect>
                    || std::is_same_v<T, CodeCoverageHit>
                    || std::is_same_v<T, CodeCoverageToggle>
                    || std::is_same_v<T, ClassAllocate>
                    || std::is_same_v<T, ClassPropertyRead>
                    || std::is_same_v<T, ClassPropertyWrite>
                    || std::is_same_v<T, ClassStaticPropertyRead>
                    || std::is_same_v<T, ClassStaticPropertyWrite>
                    // $timeformat (IEEE 1800-2023 20.4.2) sets the host's
                    // format; process::self (9.7) takes the running
                    // thread's handle (run_thread names it for generated
                    // code too).
                    || std::is_same_v<T, TimeFormatControl>
                    || std::is_same_v<T, ProcessSelf>
                    // A process handle's status and random state (9.7,
                    // 18.13.3 - 18.13.5): the process records, which name a
                    // running thread's live stream (thread_random_state).
                    || std::is_same_v<T, ProcessStatusQuery>
                    || std::is_same_v<T, ProcessGetRandState>
                    || std::is_same_v<T, ProcessSetRandState>
                    || std::is_same_v<T, ProcessSrandom>
                    // $dist_* (20.14.2): the result and the seed written
                    // back (operation_written_registers_of).
                    || std::is_same_v<T, RandomDistribution>
                    // $sformatf with a run-time format string (21.3.3):
                    // format_runtime_string on the member's string file.
                    || std::is_same_v<T, RuntimeStringFormat>
                    // Force and release of a host signal (IEEE 1800-2023
                    // 10.6.2, 1076-2019 10.5.2.1; the planner keeps the
                    // target on the host, static_kernel_host_signal): the
                    // host's force layers, then the input mirror refreshed.
                    || std::is_same_v<T, ForceSignalSlice>
                    || std::is_same_v<T, ReleaseSignalSlice>
                    // Delayed, gate-delay and inertial updates of a host
                    // signal (10.3.3, 28.16): the host schedules them for
                    // the member's driver (delayed_host_write).
                    || std::is_same_v<T, WriteAfter>
                    || std::is_same_v<T, WriteAfterSlice>
                    || std::is_same_v<T, WriteAfterDynamicSlice>
                    || std::is_same_v<T, WriteAfterDynamicPartSlice>
                    || std::is_same_v<T, WriteDelayed>
                    || std::is_same_v<T, WriteInertial>
                    || std::is_same_v<T, WriteInertialSlice>
                    // Covergroup coverage queries and instance options
                    // (IEEE 1800-2023 19.7, 19.8): the host's coverage
                    // state, on registers.
                    || std::is_same_v<T, CoverageQuery>
                    || std::is_same_v<T, CoverageOption>) {
                    inst.op = KOp::generic;
                    inst.x = pc;
                    inst.y = 0U;
                    if constexpr (std::is_same_v<T, ProcessStatusQuery>
                        || std::is_same_v<T, ProcessGetRandState>
                        || std::is_same_v<T, ProcessSetRandState>
                        || std::is_same_v<T, ProcessSrandom>) {
                        if (op.source >= register_count || width[op.source] != 64U) {
                            throw reject("process_handle");
                        }
                    }
                    if constexpr (std::is_same_v<T, ProcessSrandom>
                        || std::is_same_v<T, RandomDistribution>) {
                        if (op.seed >= register_count || width[op.seed] != 32U) {
                            throw reject("process_seed");
                        }
                    }
                    if constexpr (std::is_same_v<T, RandomDistribution>) {
                        if (op.first >= register_count || width[op.first] == 0U
                            || width[op.first] > 64U
                            || (op.second && (*op.second >= register_count
                                || width[*op.second] == 0U || width[*op.second] > 64U))) {
                            throw reject("distribution_operand");
                        }
                    }
                    if constexpr (std::is_same_v<T, TimeFormatControl>) {
                        for (const auto operand : { op.units, op.precision, op.minimum_width }) {
                            if (operand >= register_count || width[operand] == 0U
                                || width[operand] == polymorphic || width[operand] > 64U) {
                                throw reject("time_format_operand");
                            }
                        }
                    }
                    if constexpr (std::is_same_v<T, CodeCoverageToggle>) {
                        for (const auto sample : { op.previous, op.current }) {
                            if (sample >= register_count || width[sample] == 0U
                                || width[sample] == polymorphic) {
                                throw reject("toggle_sample");
                            }
                            has_wide = has_wide || width[sample] > 64U;
                        }
                    }
                    if constexpr (std::is_same_v<T, FormatDisplay>) {
                        if (op.source >= register_count || width[op.source] == 0U
                            || width[op.source] == polymorphic) {
                            throw reject("display_source");
                        }
                        has_wide = has_wide || width[op.source] > 64U;
                    }
                    if constexpr (std::is_same_v<T, ForceSignalSlice>
                        || std::is_same_v<T, ReleaseSignalSlice>) {
                        if constexpr (std::is_same_v<T, ForceSignalSlice>) {
                            if (op.source >= register_count || width[op.source] == 0U
                                || width[op.source] == polymorphic) {
                                throw reject("force_source");
                            }
                            has_wide = has_wide || width[op.source] > 64U;
                        }
                        if (op.selection && (op.selection->index >= register_count
                                || width[op.selection->index] == 0U
                                || width[op.selection->index] > 64U)) {
                            throw reject("force_selection");
                        }
                    }
                    if constexpr (std::is_same_v<T, WriteAfter>
                        || std::is_same_v<T, WriteAfterSlice>
                        || std::is_same_v<T, WriteAfterDynamicSlice>
                        || std::is_same_v<T, WriteAfterDynamicPartSlice>
                        || std::is_same_v<T, WriteDelayed>
                        || std::is_same_v<T, WriteInertial>
                        || std::is_same_v<T, WriteInertialSlice>) {
                        std::vector<RegisterId> operands;
                        std::optional<RegisterId> unused;
                        static_kernel_compiled_detail::operation_registers_of(
                            op, operands, unused);
                        for (const auto operand : operands) {
                            if (operand >= register_count || width[operand] == 0U
                                || width[operand] == polymorphic) {
                                throw reject("delayed_write_operand");
                            }
                            has_wide = has_wide || width[operand] > 64U;
                        }
                    }
                    if constexpr (std::is_same_v<T, RuntimeStringFormat>) {
                        for (const auto& argument : op.arguments) {
                            if (argument.string) {
                                continue;
                            }
                            if (argument.value >= register_count
                                || width[argument.value] == 0U
                                || width[argument.value] == polymorphic) {
                                throw reject("format_argument");
                            }
                            has_wide = has_wide || width[argument.value] > 64U;
                        }
                    }
                    if constexpr (std::is_same_v<T, ClassAllocate>) {
                        for (std::size_t index = 0U; index < op.constructor_actuals.size();
                             ++index) {
                            if (!op.constructor_actual_kinds.empty()
                                && op.constructor_actual_kinds[index] == 1U) {
                                continue;
                            }
                            const auto actual = op.constructor_actuals[index];
                            if (actual >= register_count || width[actual] == 0U
                                || width[actual] == polymorphic) {
                                throw reject("class_constructor_actual");
                            }
                            has_wide = has_wide || width[actual] > 64U;
                        }
                    } else if constexpr (std::is_same_v<T, ClassPropertyRead>
                        || std::is_same_v<T, ClassStaticPropertyRead>) {
                        has_wide = has_wide || op.width > 64U;
                    } else if constexpr (std::is_same_v<T, ClassPropertyWrite>
                        || std::is_same_v<T, ClassStaticPropertyWrite>) {
                        if (op.source >= register_count || width[op.source] == 0U
                            || width[op.source] == polymorphic) {
                            throw reject("class_property_source");
                        }
                        has_wide = has_wide || width[op.source] > 64U;
                    }
                } else if constexpr (std::is_same_v<T, StringMethod>
                    || std::is_same_v<T, StringLength>
                    || std::is_same_v<T, StringIndex>
                    || std::is_same_v<T, CompareStrings>
                    || std::is_same_v<T, StringReplaceByte>
                    || std::is_same_v<T, ReadStringObject>
                    || std::is_same_v<T, WriteStringObject>) {
                    // String operations emit_str does not carry run through
                    // the generic bridge on the thread's reference state:
                    // their numeric registers must have a known width (file
                    // operations and computed reports are KOp::file and
                    // KOp::string_report, above; E2 K2).
                    std::vector<RegisterId> operands;
                    std::optional<RegisterId> result;
                    operation_registers_of(op, operands, result);
                    std::vector<WrittenRegister> written;
                    operation_written_registers_of(op, written);
                    for (const auto& output : written) {
                        operands.push_back(output.reg);
                    }
                    for (const auto operand : operands) {
                        if (operand >= register_count || width[operand] == 0U
                            || width[operand] == polymorphic) {
                            throw reject("generic_operand");
                        }
                        has_wide = has_wide || width[operand] > 64U;
                    }
                    inst.op = KOp::generic;
                    inst.x = pc;
                    inst.y = 0U;
                } else if constexpr (std::is_same_v<T, DebugPoint>) {
                    // Debugger plan: a statement, call, wait, assertion or
                    // entry point returns to the thread runner like a
                    // suspension, which raises the execution-point hook
                    // there and may stop the run (a block exit only tells
                    // the foreign observers). Block entry markers and every
                    // point of a normal plan compile to nothing.
                    if (debug_points_ && debug_point_executable(op.kind)) {
                        inst.op = KOp::suspend;
                        inst.x = pc;
                        inst.sub = static_cast<std::uint8_t>(operation_kind_of<T>);
                        inst.aux = 1U;
                        inst.imm_a = 1U;
                    } else {
                        inst.op = KOp::nop;
                    }
                } else if constexpr (std::is_same_v<T, CallableFramePush>
                    || std::is_same_v<T, CallableFramePop>) {
                    // Isolated; a recursive callable's frames are real
                    // (frame_push, frame_pop; with the runtime's part when
                    // they list strings, containers or private arrays), and
                    // other frames that save private arrays run through the
                    // generic bridge.
                    if (body.frame_stack_base != 0U) {
                        if constexpr (std::is_same_v<T, CallableFramePush>) {
                            lower_frame(inst, op.identity, true, { }, pc);
                        } else {
                            lower_frame(inst, op.identity, false,
                                std::vector<RegisterId>(op.preserve_packed.begin(),
                                    op.preserve_packed.end()),
                                pc);
                        }
                    } else if (member.private_frame(op.identity)) {
                        inst.op = KOp::generic;
                        inst.x = pc;
                        inst.y = 0U;
                    } else {
                        inst.op = KOp::nop;
                    }
                } else if constexpr (std::is_same_v<T, Call>) {
                    inst.op = KOp::call;
                    inst.d = map_target(op.target);
                    if (op.stack.capacity == 0U) {
                        // The body's growable stack: x is the depth word.
                        inst.x = body.call_stack_base;
                        inst.y = body.call_stack_base;
                        inst.z = 1U;
                        inst.flags = flag_linear;
                    } else {
                        inst.x = narrow(op.stack.pointer);
                        inst.y = op.stack.entries;
                        inst.z = op.stack.capacity;
                    }
                    inst.imm_a = op.return_target;
                    body.return_targets.push_back(op.return_target);
                } else if constexpr (std::is_same_v<T, Return>) {
                    inst.op = KOp::ret;
                    if (op.stack.capacity == 0U) {
                        inst.x = body.call_stack_base;
                        inst.y = body.call_stack_base;
                        inst.z = 1U;
                        inst.flags = flag_linear;
                    } else {
                        inst.x = narrow(op.stack.pointer);
                        inst.y = op.stack.entries;
                        inst.z = op.stack.capacity;
                    }
                } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                    // A shared subprogram program's activation (gate BF
                    // P1): the kernel's invoke_subprogram on the thread's
                    // reference registers, which the bridge moves.
                    std::vector<RegisterId> operands;
                    std::optional<RegisterId> result;
                    operation_registers_of(op, operands, result);
                    std::vector<WrittenRegister> written;
                    operation_written_registers_of(op, written);
                    for (const auto& output : written) {
                        operands.push_back(output.reg);
                    }
                    for (const auto operand : operands) {
                        if (operand >= register_count || width[operand] == 0U) {
                            if (profile_) {
                                // Which copy has no width (FSIM_PROFILE_KERNEL).
                                std::cerr << "fsim-kernel: invocation operand without "
                                             "width member=" << member_index
                                          << " pc=" << pc << " register=" << operand;
                                for (const auto& copy : op.copies) {
                                    if (copy.caller == operand) {
                                        std::cerr << " copy kind="
                                                  << static_cast<int>(copy.kind)
                                                  << " out=" << copy.out
                                                  << " callee=" << copy.callee
                                                  << " width=" << copy.width;
                                    }
                                }
                                // The operations writing the register (none:
                                // only read, or written by what the width pass
                                // does not model).
                                const auto& listed = std::as_const(member).operations();
                                std::vector<WrittenRegister> writes;
                                for (std::uint32_t at = 0U; at < listed.size(); ++at) {
                                    writes.clear();
                                    operation_written_registers(listed[at], writes);
                                    if (std::ranges::any_of(writes, [&](const WrittenRegister& w) {
                                            return w.reg == operand;
                                        })) {
                                        std::cerr << " writer@" << at << "="
                                                  << visit_operation([](const auto& written_op) {
                                                         int status = 0;
                                                         char* name = abi::__cxa_demangle(
                                                             typeid(written_op).name(), nullptr,
                                                             nullptr, &status);
                                                         std::string text
                                                             = name != nullptr ? name : "?";
                                                         std::free(name);
                                                         return text.substr(text.rfind(':') + 1U);
                                                     }, listed[at])
                                                  << (skip[at] != 0U ? "(pruned)" : "");
                                    }
                                }
                                std::cerr << " initial_width="
                                          << (operand < member.registers.size()
                                                     ? static_cast<long long>(member.registers[operand].width())
                                                     : -1LL)
                                          << " registers=" << member.registers.size()
                                          << " register_count=" << register_count;
                                {
                                    std::vector<RegisterId> reads;
                                    std::optional<RegisterId> one;
                                    for (std::uint32_t at = 0U; at < listed.size(); ++at) {
                                        reads.clear();
                                        one.reset();
                                        complete_operation_registers(listed[at], reads, one);
                                        if (std::ranges::find(reads, operand) != reads.end()
                                            && at != pc) {
                                            std::cerr << " reader@" << at;
                                        }
                                    }
                                }
                                std::cerr << " member_name="
                                          << impl_.processes.program_view(member.process).name();
                                std::cerr << '\n';
                            }
                            throw reject("generic_operand");
                        }
                        has_wide = has_wide || width[operand] > 64U;
                    }
                    if (subprogram_suspends(op.callee)) {
                        // A program that may suspend the thread: a thread
                        // boundary (invoke_boundary), which takes the
                        // actuals from and stores the results into the
                        // register file.
                        inst.op = KOp::suspend;
                        inst.x = pc;
                        inst.sub = static_cast<std::uint8_t>(operation_kind_of<T>);
                        inst.aux = 1U;
                        inst.imm_a = 1U;
                    } else {
                        // A call of the program's compiled code
                        // (program_call, REPLAN R7 S5).
                        inst.op = KOp::generic;
                        inst.x = pc;
                        inst.y = 0U;
                        inst.z = program_calls++;
                        inst.aux = generic_program_call;
                    }
                } else {
                    translated = false;
                }
            }, member.operations()[pc]);
            if (translated) {
                body.code.push_back(inst);
                continue;
            }
        }
        // Whole-value operations on chunked wide registers (KOp::wide_load
        // .. wide_part_insert, wide_alu); anything else on them runs
        // generically. A thread lowers them as a member does: its registers
        // are the compiled body's (thread_register reads the chunks) and its
        // signal accesses bind slots like a member's.
        {
            bool lowered = false;
            const auto enabled = [&](const std::uint32_t bit) {
                return ((wide_mask >> bit) & 1U) != 0U;
            };
            const auto narrow_operand = [&](const RegisterId reg) {
                return reg < register_count && width[reg] != 0U
                    && width[reg] <= 64U;
            };
            // Operand slot `slot` (0 d, 1 x, 2 y, 3 z) of the wide_alu
            // instruction `alu` names `reg`.
            const auto place_alu = [&](KInst& alu, const std::uint32_t slot,
                                       const RegisterId reg) {
                const bool wide = chunked(reg);
                alu.aux |= (wide ? wide_alu_wide : 0U) << slot;
                if (wide && has_unknowns(reg)) {
                    alu.aux |= wide_alu_masks << slot;
                }
                if (kind_of(reg) == ValueKind::logic9) {
                    alu.aux |= wide_alu_logic9 << slot;
                }
                (slot == 0U ? alu.d : slot == 1U ? alu.x
                        : slot == 2U ? alu.y : alu.z)
                    = reg;
            };
            // An owned plain slot of `count` bits at `offset`.
            // A read may also take the mirror of a host signal (mirror_of_
            // signal_: a slot the kernel refreshes between activations, as
            // the narrow reads of a mirrored signal take); a write never.
            const auto plain_slot = [&](const SignalId signal,
                                        const std::uint32_t offset,
                                        const std::uint32_t count,
                                        const bool whole,
                                        const bool mirrored = false) -> std::uint32_t {
                if (signal >= slot_of_signal_.size()
                    || family_of_signal_[signal] != no_slot) {
                    return no_slot;
                }
                auto slot = slot_of_signal_[signal];
                if (slot == no_slot && mirrored
                    && mirror_of_signal_[signal] != no_slot) {
                    slot = mirror_of_signal_[signal];
                }
                if (slot == no_slot) {
                    return no_slot;
                }
                const auto& state = slots_[slot];
                if (offset > state.width || count > state.width - offset
                    || (whole && count != state.width)) {
                    return no_slot;
                }
                return slot;
            };
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, ReadSignal>) {
                    if (enabled(0U) && chunked(op.destination)
                        && sampled_read(op) && inline_sampled_read(op)) {
                        // A wide $sampled or $past (IEEE 1800-2023 16.5.1,
                        // 16.9.3): the chunks of the Preponed value (sub 4,
                        // x its words in the kernel's arena) or of a
                        // history ring entry (sub 5, x the ring's start,
                        // offset the read kind, z the $past depth, imm_a the
                        // chunks and, from bit 32, 1 for a Logic9 ring,
                        // imm_b the default's constants), coerced to Logic4.
                        mark_sva_table(false);
                        inst.op = KOp::wide_load;
                        inst.d = op.destination;
                        inst.width = width[op.destination];
                        inst.aux = has_unknowns(op.destination) ? 1U : 0U;
                        inst.imm_a = wide_chunks(inst.width);
                        if (op.kind == SignalReadKind::sampled && !op.clock) {
                            inst.sub = 4U;
                            inst.x = *sampled_words_offset(op.signal.id());
                            lowered = true;
                            return;
                        }
                        const auto ring = sampled_ring_offset(
                            Impl::SampledHistoryKey { op.signal.id(), runtime::simir::optional_signal_id(op.clock),
                                op.clock_edge, runtime::simir::optional_signal_id(op.gate),
                                ProcessSchedulingDomain::systemverilog });
                        if (!ring) {
                            throw reject("sampled_ring");
                        }
                        inst.sub = 5U;
                        inst.x = static_cast<std::uint32_t>(*ring);
                        inst.offset = op.kind == SignalReadKind::past ? 1U : 0U;
                        inst.z = op.ticks;
                        if (impl_.get_signal(op.signal.id()).initial_value.is_logic9()) {
                            inst.imm_a |= std::uint64_t { 1 } << 32U;
                        }
                        inst.imm_b = sampled_default_constants(op.signal.id());
                        lowered = true;
                        return;
                    }
                    if (!enabled(0U) || !chunked(op.destination)
                        || sampled_read(op)) {
                        return;
                    }
                    const auto slot = plain_slot(op.signal.id(), 0U,
                        width[op.destination], true, true);
                    // A host signal without a mirror (one a member writes
                    // blockingly, so the host's value is current at every
                    // read): sub 3 copies its chunks into the register file
                    // (execute_wide), exact codes into a register with masks
                    // (as load_host sub 1).
                    if (slot == no_slot
                        && (op.signal.id() >= slot_of_signal_.size()
                            || family_of_signal_[op.signal.id()] != no_slot
                            || slot_of_signal_[op.signal.id()] != no_slot
                            || signal_width(op.signal.id()) != width[op.destination])) {
                        return;
                    }
                    inst.op = KOp::wide_load;
                    inst.d = op.destination;
                    inst.width = width[op.destination];
                    // The value read is coerced to the register's kind.
                    inst.aux = has_unknowns(op.destination) ? 1U : 0U;
                    if (slot == no_slot) {
                        inst.x = op.signal.id();
                        inst.sub = 3U;
                        lowered = true;
                        return;
                    }
                    inst.x = slot;
                    inst.imm_a = slots_[slot].words;
                    if (slots_[slot].planes != 2U) {
                        inst.sub = kind_of(op.destination) == ValueKind::logic9
                            ? 1U : 2U;
                    }
                    lowered = true;
                } else if constexpr (std::is_same_v<T, CopyRegister>) {
                    if (!enabled(1U)) {
                        return;
                    }
                    // The width fixpoint gives a copy's destination its
                    // source's width (a register of several widths is
                    // polymorphic and split by split_polymorphic_calls), so a
                    // chunked destination has a chunked source of its width;
                    // anything else would be a compiler error, reported
                    // rather than run on the reference.
                    if (op.destination >= register_count || op.source >= register_count
                        || (width[op.destination] <= 64U && width[op.source] <= 64U)) {
                        return;
                    }
                    if (!chunked(op.destination) || !chunked(op.source)
                        || width[op.destination] != width[op.source]) {
                        if (width[op.destination] == polymorphic
                            || width[op.source] == polymorphic) {
                            return;
                        }
                        throw reject("copy_shape");
                    }
                    // The copy is coerced to the destination's kind: the
                    // masks survive only into a Logic9 register ('U' reads
                    // as X, 'H' and 'L' as 1 and 0 without them).
                    const auto chunks = wide_chunks(width[op.destination]);
                    const bool to = has_unknowns(op.destination);
                    const bool keep = to && has_unknowns(op.source)
                        && kind_of(op.destination) == ValueKind::logic9;
                    inst.op = KOp::wide_copy;
                    inst.d = op.destination;
                    inst.x = op.source;
                    inst.width = width[op.destination];
                    inst.aux = keep ? 2U * chunks : chunks;
                    inst.imm_a = to && !keep ? chunks : 0U;
                    // sub 1: a Logic4 destination reads the source's weak
                    // elements through coerce_weak ('W' and '-' as X).
                    inst.sub = !keep && has_unknowns(op.source) ? 1U : 0U;
                    lowered = true;
                } else if constexpr (std::is_same_v<T, LoadConstant>) {
                    if (!enabled(2U) || !chunked(op.destination)
                        || op.value.width() != width[op.destination]) {
                        return;
                    }
                    const auto chunks = wide_chunks(width[op.destination]);
                    const bool masks = has_unknowns(op.destination);
                    const auto value = Impl::coerce_value_kind(op.value,
                        four_state_constant(op) ? ValueKind::logic4
                                                : kind_of(op.destination));
                    std::vector<Word> words(masks ? 2U * chunks : chunks);
                    for (std::uint32_t chunk = 0U; chunk < chunks; ++chunk) {
                        const auto field_width
                            = std::min(64U, width[op.destination] - 64U * chunk);
                        const auto field = value.extract_bits(64U * chunk, field_width);
                        const auto word = exact_uword(field);
                        words[chunk] = word->value;
                        if (masks) {
                            words[chunks + chunk] = { word->unknown, word->weak };
                        }
                    }
                    inst.op = KOp::wide_const;
                    inst.d = op.destination;
                    inst.width = width[op.destination];
                    inst.aux = static_cast<std::uint32_t>(words.size());
                    inst.imm_a = body.wide_constants.size();
                    body.wide_constants.insert(body.wide_constants.end(),
                        words.begin(), words.end());
                    lowered = true;
                } else if constexpr (std::is_same_v<T, Concatenate>) {
                    if (!enabled(3U) || !chunked(op.destination)
                        || op.width != width[op.destination]) {
                        return;
                    }
                    const bool masks = has_unknowns(op.destination);
                    std::uint32_t total = 0U;
                    std::uint32_t kept = 0U;
                    for (const auto reg : op.operands) {
                        // A null-range operand contributes no bits.
                        if (reg < register_count && null_register[reg] != 0U) {
                            continue;
                        }
                        // A Logic9 operand of a Logic4 result is read
                        // through coerce_weak (emit_wide_concat).
                        if (!(narrow_operand(reg) || chunked(reg))) {
                            // An operand read in place is a field of its
                            // slot (field_slot, only Extract and the
                            // dynamic selections use one); a register of
                            // several widths is split before this point.
                            if (reg >= register_count || width[reg] == polymorphic
                                || width[reg] <= 64U) {
                                return;
                            }
                            throw reject("concat_operand");
                        }
                        total += width[reg];
                        ++kept;
                    }
                    if (total != op.width || kept == 0U) {
                        return;
                    }
                    inst.op = KOp::wide_concat;
                    inst.d = op.destination;
                    inst.x = kept;
                    inst.aux = static_cast<std::uint32_t>(body.concat.size());
                    inst.width = op.width;
                    inst.sub = masks ? 1U : 0U;
                    for (const auto reg : op.operands) {
                        if (reg < register_count && null_register[reg] != 0U) {
                            continue;
                        }
                        body.concat.push_back({ reg, width[reg],
                            width[reg] > 64U && has_unknowns(reg) ? 1U : 0U });
                    }
                    lowered = true;
                } else if constexpr (std::is_same_v<T, DynamicPartInsert>) {
                    // Sub 1: a wide (chunked) source, as a record element
                    // put into an array of records (closure audit item 1).
                    const bool wide_source = chunked(op.source);
                    if (!enabled(4U) || !chunked(op.destination) || !chunked(op.target)
                        || width[op.destination] != width[op.target]
                        || has_unknowns(op.destination) != has_unknowns(op.target)
                        || !(narrow_operand(op.source) || wide_source)
                        || width[op.source] != op.selection.width
                        || !narrow_operand(op.selection.base)
                        || width[op.selection.base] != 32U
                        || (!has_unknowns(op.destination) && has_unknowns(op.source))) {
                        return;
                    }
                    inst.op = KOp::wide_part_insert;
                    inst.sub = wide_source ? 1U : 0U;
                    inst.d = op.destination;
                    inst.x = op.target;
                    inst.y = op.source;
                    inst.z = op.selection.base;
                    inst.width = width[op.destination];
                    inst.imm_a = has_unknowns(op.destination) ? 1U : 0U;
                    // A wide source's mask chunks (after its value's).
                    inst.imm_b = wide_source && has_unknowns(op.source) ? 1U : 0U;
                    inst.aux = static_cast<std::uint32_t>(body.parts.size());
                    body.parts.push_back(op.selection);
                    lowered = true;
                } else if constexpr (std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteUpdate>
                    || std::is_same_v<T, WriteUpdateSlice>
                    || std::is_same_v<T, WriteProjected>
                    || std::is_same_v<T, WriteProjectedSlice>) {
                    constexpr bool blocking = std::is_same_v<T, WriteBlocking>
                        || std::is_same_v<T, WriteBlockingSlice>;
                    constexpr bool slice = std::is_same_v<T, WriteBlockingSlice>
                        || std::is_same_v<T, WriteUpdateSlice>
                        || std::is_same_v<T, WriteProjectedSlice>;
                    constexpr bool projected = std::is_same_v<T, WriteProjected>
                        || std::is_same_v<T, WriteProjectedSlice>;
                    if (!enabled(5U) || !chunked(op.source)) {
                        return;
                    }
                    std::uint32_t offset = 0U;
                    if constexpr (slice) {
                        offset = op.offset;
                    }
                    const auto slot = plain_slot(op.signal.id(), offset, width[op.source],
                        !slice);
                    if (slot == no_slot) {
                        // A host signal's write: the register file's chunks
                        // become the host's value (wide_store sub 3,
                        // execute_wide), a blocking one at once, the others
                        // staged in the member's domain, as store_host does
                        // for a narrow value.
                        if (op.signal.id() >= slot_of_signal_.size()
                            || slot_of_signal_[op.signal.id()] != no_slot
                            || family_of_signal_[op.signal.id()] != no_slot) {
                            return;
                        }
                        SignalUpdateDomain domain = blocking
                            ? SignalUpdateDomain::systemverilog_active
                            : SignalUpdateDomain::generic;
                        if constexpr (std::is_same_v<T, WriteUpdate>
                            || std::is_same_v<T, WriteUpdateSlice>) {
                            domain = op.domain;
                        }
                        inst.op = KOp::wide_store;
                        inst.sub = 3U;
                        inst.x = op.source;
                        inst.d = op.signal.id();
                        inst.offset = offset;
                        inst.width = width[op.source];
                        inst.aux = has_unknowns(op.source) ? 1U : 0U;
                        inst.flags = static_cast<std::uint8_t>(
                            (blocking ? flag_blocking : 0U)
                            | (slice ? flag_linear : 0U));
                        inst.imm_b = static_cast<std::uint64_t>(domain);
                        lowered = true;
                        return;
                    }
                    if (vhdl) {
                        inst.sub = 2U;
                        inst.flags = blocking ? flag_blocking : 0U;
                        if (const auto load = net_constant_load(pc)) {
                            // As the narrow assignment of such a constant.
                            inst.op = KOp::store_vhdl;
                            inst.x = op.source;
                            inst.d = slot;
                            inst.offset = offset;
                            inst.width = width[op.source];
                            inst.imm_a = net_constant_codes(*load);
                            net_store(inst, slot);
                            lowered = true;
                            return;
                        }
                    } else {
                        // As KOp::wide_move: Logic4 slots; an update in the
                        // generic domain stays generic.
                        // A register with masks (a nine-value operand read
                        // from a VHDL-driven net) stores its four-state value
                        // with 'W' and '-' read as X ('U' already is, in the
                        // word): the chunk store applies the weak mask
                        // (kernel_word::coerce_weak).
                        // An update in the generic domain stores at once, as
                        // the narrow store_slot of every domain but the NBA
                        // one does. A nine-value slot takes the codes of the
                        // value (sub 2 with the value's masks, as a shared
                        // variable or a queued VHDL assignment stores them:
                        // at once, flag_blocking, or deferred for the NBA
                        // domain); a resolved one is not done here.
                        if (projected) {
                            return;
                        }
                        bool deferred = false;
                        if constexpr (std::is_same_v<T, WriteUpdate>
                            || std::is_same_v<T, WriteUpdateSlice>) {
                            deferred = op.domain
                                == SignalUpdateDomain::systemverilog_nba;
                        }
                        if (slots_[slot].planes != 2U) {
                            if (slots_[slot].resolved) {
                                return;
                            }
                            inst.sub = 2U;
                            inst.flags = deferred ? 0U : flag_blocking;
                        } else {
                            inst.sub = deferred ? 1U : 0U;
                        }
                    }
                    inst.op = KOp::wide_store;
                    inst.x = op.source;
                    inst.d = slot;
                    inst.offset = offset;
                    inst.width = width[op.source];
                    inst.aux = has_unknowns(op.source) ? 1U : 0U;
                    // Generated code stores a SystemVerilog blocking write
                    // chunk by chunk (emit_wide_slot_store): imm_b the
                    // slot's words per plane.
                    inst.imm_b = !vhdl && inst.sub == 0U ? slots_[slot].words : 0U;
                    if ((vhdl || inst.sub == 2U) && (inst.flags & flag_blocking) != 0U) {
                        // A shared variable (emit_wide_shared_store): the
                        // slot's words per plane and, from bit 32, its
                        // planes.
                        inst.imm_b = slots_[slot].words
                            | std::uint64_t { slots_[slot].planes } << 32U;
                    }
                    if (slots_[slot].resolved && (inst.flags & flag_blocking) == 0U
                        && inst.sub != 1U) {
                        // Generated code stores each chunk of a resolved
                        // slot (emit_wide_net_store): imm_a the slot's words
                        // per plane and, from bit 32, its width; imm_b as
                        // for store_slot (net_store).
                        inst.imm_a = slots_[slot].words
                            | std::uint64_t { slots_[slot].width } << 32U;
                        net_store(inst, slot);
                        inst.aux = has_unknowns(op.source) ? 1U : 0U;
                    }
                    lowered = true;
                } else if constexpr (std::is_same_v<T, Extract>
                    || std::is_same_v<T, Insert>
                    || std::is_same_v<T, DynamicInsert>) {
                    // Fields of wide registers (KOp::wide_alu extract, insert
                    // and dynamic_insert): a wide destination; the
                    // narrow-destination Extract is KOp::extract sub 3.
                    if constexpr (std::is_same_v<T, Extract>) {
                        // A wide field of a register read in place from a
                        // two-plane slot (field_slot; its ReadSignal is a
                        // nop): KOp::wide_load sub 0 of bits offset ..
                        // offset + width - 1 of the slot.
                        if (op.width > 64U && op.source < register_count
                            && field_slot[op.source] != no_slot) {
                            const auto slot = field_slot[op.source];
                            if (!chunked(op.destination)
                                || slots_[slot].planes != 2U
                                || op.width != width[op.destination]
                                || op.offset > slots_[slot].width
                                || op.width > slots_[slot].width - op.offset) {
                                throw reject("wide_field_range");
                            }
                            inst.op = KOp::wide_load;
                            inst.sub = 0U;
                            inst.d = op.destination;
                            inst.x = slot;
                            inst.width = op.width;
                            inst.offset = op.offset;
                            inst.imm_a = slots_[slot].words;
                            inst.aux = has_unknowns(op.destination) ? 1U : 0U;
                            lowered = true;
                            return;
                        }
                    }
                    if (!enabled(6U) || !chunked(op.destination)) {
                        return;
                    }
                    KInst alu;
                    alu.op = KOp::wide_alu;
                    if constexpr (std::is_same_v<T, Extract>) {
                        if (!chunked(op.source) || op.width != width[op.destination]
                            || op.offset > width[op.source]
                            || op.width > width[op.source] - op.offset) {
                            return;
                        }
                        alu.offset = static_cast<std::uint32_t>(WideFamily::extract);
                        alu.width = op.width;
                        alu.imm_a = op.offset;
                        alu.imm_b = width[op.source];
                        place_alu(alu, 0U, op.destination);
                        place_alu(alu, 1U, op.source);
                    } else {
                        const auto target_width = width[op.destination];
                        if (!chunked(op.target) || width[op.target] != target_width
                            || !(narrow_operand(op.source) || chunked(op.source))
                            || width[op.source] > target_width) {
                            return;
                        }
                        alu.width = target_width;
                        alu.imm_a = width[op.source];
                        place_alu(alu, 0U, op.destination);
                        place_alu(alu, 1U, op.target);
                        place_alu(alu, 2U, op.source);
                        if constexpr (std::is_same_v<T, Insert>) {
                            if (op.offset > target_width
                                || width[op.source] > target_width - op.offset) {
                                return;
                            }
                            alu.offset = static_cast<std::uint32_t>(WideFamily::insert);
                            alu.imm_b = op.offset;
                        } else {
                            if (!narrow_operand(op.selection.index)
                                || width[op.selection.index] != 32U) {
                                return;
                            }
                            alu.offset = static_cast<std::uint32_t>(
                                WideFamily::dynamic_insert);
                            alu.flags = op.selection.strict ? flag_strict : 0U;
                            place_alu(alu, 3U, op.selection.index);
                            alu.imm_b = body.indices.size();
                            body.indices.push_back(op.selection);
                        }
                    }
                    inst = alu;
                    lowered = true;
                } else if constexpr (std::is_same_v<T, ContainerRead>
                    || std::is_same_v<T, ContainerWrite>
                    || std::is_same_v<T, WriteContainerObjectElement>) {
                    // An element of an associative array of the wide layout
                    // (dynamic_wide_flag): KOp::dyn on the element image
                    // (emit_dyn; any other form of it rejects the member,
                    // since the bridge would read the kernel array by
                    // ordinal).
                    {
                        std::uint32_t held = no_container;
                        RegisterId wide_value_register { };
                        if constexpr (std::is_same_v<T, ContainerRead>) {
                            held = dyn_container(op.source);
                            wide_value_register = op.destination;
                        } else if constexpr (std::is_same_v<T, ContainerWrite>) {
                            held = dyn_container(op.target);
                            wide_value_register = op.source;
                        } else if (op.object < container_of_object_.size()
                            && container_of_object_[op.object] != no_container
                            && containers_[container_of_object_[op.object]].storage
                                == StaticKernelContainerStorage::dynamic) {
                            held = container_of_object_[op.object];
                            wide_value_register = op.source;
                        }
                        if (held != no_container
                            && static_kernel_detail::wide_dynamic_type(containers_[held].type)) {
                            // The element image is a chunked register's
                            // words (placed with the wide storage).
                            if (!chunked(wide_value_register) || !emit_dyn(inst, op)) {
                                throw reject("dyn_wide");
                            }
                            lowered = true;
                            return;
                        }
                    }
                    // An element of more than 64 bits of a kernel-held array
                    // (IEEE 1800-2023 7.4, 7.9): KOp::mem_read and mem_write
                    // sub 1, whose chunks generated code loops over
                    // (emit_wide_mem_read, emit_wide_mem_write).
                    RegisterId value_register { };
                    if constexpr (std::is_same_v<T, ContainerRead>) {
                        value_register = op.destination;
                    } else {
                        value_register = op.source;
                    }
                    if (!enabled(6U) || !chunked(value_register)) {
                        return;
                    }
                    std::uint32_t container = no_container;
                    if constexpr (std::is_same_v<T, ContainerRead>) {
                        if (op.source >= container_of_register.size()
                            || op.string_index || !narrow_operand(op.index)) {
                            return;
                        }
                        container = container_of_register[op.source];
                    } else if constexpr (std::is_same_v<T, ContainerWrite>) {
                        if (op.target >= container_of_register.size() || op.string_index
                            || !narrow_operand(op.index)) {
                            return;
                        }
                        container = container_of_register[op.target];
                        if (container != no_container
                            && containers_[container].object != no_container_object
                            && !member.object_alias(op.target)) {
                            return;
                        }
                    } else {
                        if (op.object >= container_of_object_.size()
                            || op.transaction_signal || !op.levels.empty()
                            || !narrow_operand(op.index)
                            || (op.dynamic_part
                                && !(narrow_operand(op.dynamic_part->base)
                                    && width[op.dynamic_part->base] == 32U))) {
                            return;
                        }
                        container = container_of_object_[op.object];
                    }
                    if (container == no_container) {
                        return;
                    }
                    const auto& type = containers_[container].type;
                    if (type.associative || !type.fixed) {
                        return;
                    }
                    if constexpr (std::is_same_v<T, ContainerRead>) {
                        if (type.element_width != width[op.destination]) {
                            return;
                        }
                        inst.op = KOp::mem_read;
                        inst.sub = 1U;
                        inst.d = op.destination;
                        inst.x = container;
                        inst.y = op.index;
                        inst.width = width[op.index];
                        inst.offset = width[op.destination];
                        inst.aux = has_unknowns(op.destination) ? 1U : 0U;
                        inst.flags = op.linear_index ? flag_linear : 0U;
                    } else {
                        inst.op = KOp::mem_write;
                        inst.sub = 1U;
                        inst.d = container;
                        inst.x = op.source;
                        inst.y = op.index;
                        inst.width = width[op.source];
                        inst.offset = width[op.index];
                        inst.imm_b = has_unknowns(op.source) ? 1U : 0U;
                        inst.flags = static_cast<std::uint8_t>(
                            (op.linear_index ? flag_linear : 0U)
                            | (op.signed_index ? flag_signed : 0U));
                        if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
                            inst.flags = static_cast<std::uint8_t>(inst.flags
                                | (op.nonblocking ? flag_nba : 0U));
                            if (op.dynamic_part) {
                                inst.z = op.dynamic_part->base;
                                inst.aux = static_cast<std::uint32_t>(body.parts.size()) + 1U;
                                body.parts.push_back(*op.dynamic_part);
                            }
                        }
                    }
                    lowered = true;
                } else if constexpr (std::is_same_v<T, DynamicPartSelect>) {
                    // A part select with a wide result of a wide register
                    // (KOp::wide_alu dynamic_part_select; a result of at
                    // most 64 bits is KOp::dynamic_part_select).
                    if (!enabled(6U) || op.width <= 64U || !chunked(op.destination)
                        || !chunked(op.source) || width[op.destination] != op.width
                        || has_unknowns(op.destination) != has_unknowns(op.source)
                        || !narrow_operand(op.base) || width[op.base] != 32U) {
                        return;
                    }
                    KInst alu;
                    alu.op = KOp::wide_alu;
                    alu.offset = static_cast<std::uint32_t>(
                        WideFamily::dynamic_part_select);
                    alu.width = op.width;
                    alu.imm_a = width[op.source];
                    alu.imm_b = body.parts.size();
                    alu.flags = static_cast<std::uint8_t>(
                        (op.increasing ? flag_increasing : 0U)
                        | (op.source_descending ? flag_descending : 0U)
                        | (op.two_state ? flag_two_state : 0U));
                    place_alu(alu, 0U, op.destination);
                    place_alu(alu, 1U, op.source);
                    place_alu(alu, 2U, op.base);
                    DynamicPartIndex part;
                    part.left = op.left;
                    part.right = op.right;
                    part.base_offset = op.base_offset;
                    part.width = op.width;
                    part.increasing = op.increasing;
                    part.source_descending = op.source_descending;
                    body.parts.push_back(part);
                    inst = alu;
                    lowered = true;
                } else if constexpr (std::is_same_v<T, Binary>
                    || std::is_same_v<T, Shift>
                    || std::is_same_v<T, UnaryNot>
                    || std::is_same_v<T, Reduction>
                    || std::is_same_v<T, CountOnes>
                    || std::is_same_v<T, CountBits>
                    || std::is_same_v<T, ConditionalSelect>
                    || std::is_same_v<T, LogicalNot>
                    || std::is_same_v<T, LogicalBinary>
                    || std::is_same_v<T, ConvertToTwoState>) {
                    // Arithmetic and logic on chunked wide registers
                    // (KOp::wide_alu). Operands the lowering cannot take
                    // (an unfixed width, a width mismatch the reference
                    // reports) stay generic.
                    if (!enabled(6U)) {
                        return;
                    }
                    KInst alu;
                    // Operand slot `slot` (0 d, 1 x, 2 y, 3 z) names `reg`.
                    const auto place_operand = [&](const std::uint32_t slot,
                                                   const RegisterId reg) {
                        place_alu(alu, slot, reg);
                    };
                    const auto scalar = [&](const RegisterId reg) {
                        return narrow_operand(reg) && width[reg] == 1U;
                    };
                    alu.op = KOp::wide_alu;
                    if constexpr (std::is_same_v<T, Binary>) {
                        constexpr auto first = BinaryOperator::equal;
                        constexpr auto last = BinaryOperator::greater_equal_signed;
                        // The matching equality (IEEE 1076-2019 9.2.3) is a
                        // comparison too: a scalar, 'U' when an element pair
                        // of 'U' decides it (emit_wide_binary).
                        const bool comparison = (op.operation >= first
                            && op.operation <= last)
                            || op.operation == BinaryOperator::vhdl_match_equal;
                        if (!chunked(op.lhs) || !chunked(op.rhs)
                            || width[op.lhs] != width[op.rhs]
                            || (comparison ? !scalar(op.destination)
                                           : !chunked(op.destination)
                                    || width[op.destination] != width[op.lhs])) {
                            return;
                        }
                        alu.offset = static_cast<std::uint32_t>(WideFamily::binary);
                        alu.sub = static_cast<std::uint8_t>(op.operation);
                        alu.width = width[op.lhs];
                        place_operand(0U, op.destination);
                        place_operand(1U, op.lhs);
                        place_operand(2U, op.rhs);
                    } else if constexpr (std::is_same_v<T, Shift>) {
                        if (!chunked(op.value) || !chunked(op.destination)
                            || width[op.value] != width[op.destination]
                            || !(narrow_operand(op.amount) || chunked(op.amount))) {
                            return;
                        }
                        alu.offset = static_cast<std::uint32_t>(WideFamily::shift);
                        alu.sub = static_cast<std::uint8_t>(op.operation);
                        alu.width = width[op.value];
                        alu.imm_a = width[op.amount];
                        alu.flags = op.signed_amount ? flag_signed : 0U;
                        place_operand(0U, op.destination);
                        place_operand(1U, op.value);
                        place_operand(2U, op.amount);
                    } else if constexpr (std::is_same_v<T, UnaryNot>
                        || std::is_same_v<T, ConvertToTwoState>) {
                        if (!chunked(op.source) || !chunked(op.destination)
                            || width[op.source] != width[op.destination]) {
                            return;
                        }
                        alu.offset = static_cast<std::uint32_t>(
                            std::is_same_v<T, UnaryNot> ? WideFamily::unary_not
                                                        : WideFamily::two_state);
                        alu.width = width[op.source];
                        place_operand(0U, op.destination);
                        place_operand(1U, op.source);
                    } else if constexpr (std::is_same_v<T, Reduction>
                        || std::is_same_v<T, LogicalNot>) {
                        if (!chunked(op.source) || !scalar(op.destination)) {
                            return;
                        }
                        alu.offset = static_cast<std::uint32_t>(
                            std::is_same_v<T, Reduction> ? WideFamily::reduce
                                                         : WideFamily::logical_not);
                        if constexpr (std::is_same_v<T, Reduction>) {
                            alu.sub = static_cast<std::uint8_t>(op.operation);
                        }
                        alu.width = width[op.source];
                        place_operand(0U, op.destination);
                        place_operand(1U, op.source);
                    } else if constexpr (std::is_same_v<T, CountOnes>
                        || std::is_same_v<T, CountBits>) {
                        // $countones and $countbits (IEEE 1800-2023 20.9) of
                        // a wide value: a reduce counting the selected states.
                        if (!chunked(op.source) || !narrow_operand(op.destination)
                            || width[op.destination] != 32U) {
                            return;
                        }
                        alu.offset = static_cast<std::uint32_t>(WideFamily::reduce);
                        alu.sub = static_cast<std::uint8_t>(kernel_word::reduce_count
                            | count_states(op));
                        alu.width = width[op.source];
                        place_operand(0U, op.destination);
                        place_operand(1U, op.source);
                    } else if constexpr (std::is_same_v<T, ConditionalSelect>) {
                        if (!scalar(op.condition) || !chunked(op.when_true)
                            || !chunked(op.when_false) || !chunked(op.destination)
                            || width[op.when_true] != width[op.when_false]
                            || width[op.destination] != width[op.when_true]) {
                            return;
                        }
                        alu.offset = static_cast<std::uint32_t>(
                            WideFamily::conditional);
                        alu.width = width[op.when_true];
                        alu.imm_b = 1U;
                        place_operand(0U, op.destination);
                        place_operand(1U, op.condition);
                        place_operand(2U, op.when_true);
                        place_operand(3U, op.when_false);
                    } else {
                        // LogicalBinary: any widths, one operand at least wide.
                        if (!scalar(op.destination)
                            || !(narrow_operand(op.lhs) || chunked(op.lhs))
                            || !(narrow_operand(op.rhs) || chunked(op.rhs))
                            || !(chunked(op.lhs) || chunked(op.rhs))) {
                            return;
                        }
                        alu.offset = static_cast<std::uint32_t>(
                            WideFamily::logical_binary);
                        alu.sub = static_cast<std::uint8_t>(op.operation);
                        alu.width = width[op.lhs];
                        alu.imm_a = width[op.rhs];
                        place_operand(0U, op.destination);
                        place_operand(1U, op.lhs);
                        place_operand(2U, op.rhs);
                    }
                    if constexpr (std::is_same_v<T, Binary>
                        || std::is_same_v<T, Shift>
                        || std::is_same_v<T, UnaryNot>
                        || std::is_same_v<T, Reduction>
                        || std::is_same_v<T, CountOnes>
                        || std::is_same_v<T, CountBits>
                        || std::is_same_v<T, LogicalNot>
                        || std::is_same_v<T, ConvertToTwoState>) {
                        alu.imm_b = alu.width;
                    }
                    if constexpr (std::is_same_v<T, LogicalBinary>) {
                        alu.imm_b = width[op.lhs];
                    }
                    inst = alu;
                    lowered = true;
                }
            }, member.operations()[pc]);
            if (lowered) {
                body.code.push_back(inst);
                continue;
            }
        }
        // Operations on values wider than 64 bits, wide or proxy slots, and
        // dynamic host writes run through the reference value functions.
        {
            const auto& operation = member.operations()[pc];
            operation_registers(operation, operand_reads, operand_write);
            if (constant_fill(pc)) {
                // Its filler is the skipped load's constant (constant_fills).
                std::erase(operand_reads, operation_get<VhdlShaped>(operation).value);
            }
            bool generic = false;
            // Narrow selections may read a wide register directly.
            std::optional<RegisterId> wide_source;
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, Extract>
                    || std::is_same_v<T, DynamicPartSelect>
                    || std::is_same_v<T, DynamicExtract>) {
                    if (op.source < register_count && width[op.source] > 64U
                        && width[op.source] != polymorphic
                        && field_slot[op.source] == no_slot
                        && field_family[op.source] == no_slot
                        && op.destination < register_count
                        && width[op.destination] <= 64U) {
                        wide_source = op.source;
                    }
                } else if constexpr (std::is_same_v<T, WriteBlockingDynamicSlice>
                    || std::is_same_v<T, WriteUpdateDynamicSlice>
                    || std::is_same_v<T, WriteProjectedDynamicSlice>
                    || std::is_same_v<T, WriteBlockingDynamicPartSlice>
                    || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                    // A host signal takes a chunked wide value whole through
                    // the host (wide_store sub 3, host_dynamic_write).
                    if (op.signal.id() < family_of_signal_.size()
                        && family_of_signal_[op.signal.id()] == no_slot
                        && !owned(op.signal.id()) && chunked(op.source)) {
                        wide_source = op.source;
                    }
                } else if constexpr (std::is_same_v<T, SvaOperation>) {
                    // A tick reads more than 64 guards from the chunks of
                    // one wide register (KOp::sva_tick; IEEE 1800-2023
                    // 16.14).
                    if (op.kind == SvaKind::tick && op.guard_count > 64U
                        && chunked(op.guards)) {
                        wide_source = op.guards;
                    }
                    // A local variable wider than 64 bits (16.10) is read
                    // into, or answered from, the chunks of one register.
                    if (op.kind == SvaKind::local && chunked(op.result)) {
                        wide_source = op.result;
                    }
                    if (op.kind == SvaKind::answer && chunked(op.guards)) {
                        wide_source = op.guards;
                    }
                }
            }, operation);
            // A concatenation's null-range operands contribute no bits
            // (they are dropped where it lowers).
            // So does the null value a shaped one is made of (`f(b"")`,
            // IEEE 1076-2008 4.2.2.2; the helper writes no element).
            const auto* const shaped = operation_get_if<VhdlShaped>(&operation);
            const bool null_shaped = shaped != nullptr
                && shaped->operation == VhdlShapedOperation::from_packed;
            const bool null_operands = operation_holds<Concatenate>(operation);
            const auto check = [&](const RegisterId reg) {
                if ((null_operands || (null_shaped && reg == shaped->value)) && reg < register_count && null_register[reg] != 0U
                    && (!operand_write || *operand_write != reg)) {
                    return;
                }
                if (reg >= register_count || width[reg] == 0U) {
                    if (profile_) {
                        compile_failure_detail_ = "undefined reg="
                            + std::to_string(reg) + " op="
                            + visit_operation([](const auto& op) {
                                  int status = 0;
                                  char* name = abi::__cxa_demangle(
                                      typeid(op).name(), nullptr, nullptr, &status);
                                  std::string text = name != nullptr ? name : "?";
                                  std::free(name);
                                  text = text.substr(text.rfind(':') + 1U);
                                  if constexpr (std::is_same_v<std::decay_t<decltype(op)>,
                                                    VhdlShaped>) {
                                      text += "/" + std::to_string(
                                          static_cast<unsigned>(op.operation));
                                  }
                                  return text;
                              }, operation)
                            + " pc=" + std::to_string(pc);
                    }
                    throw reject("register_width");
                }
                generic = generic
                    || (width[reg] > 64U && field_slot[reg] == no_slot
                        && field_family[reg] == no_slot
                        && (!wide_source || reg != *wide_source));
            };
            // Control flow never runs generically (the bridge does not
            // transfer control); a wide condition is read in place.
            const bool control = operation_holds<Branch>(operation);
            for (const auto reg : operand_reads) {
                check(reg);
            }
            if (operand_write) {
                check(*operand_write);
            }
            if (control) {
                generic = false;
            }
            const auto wide_signal = [&](const SignalId signal) {
                if (signal >= slot_of_signal_.size()) {
                    throw reject("signal_range");
                }
                if (family_of_signal_[signal] != no_slot) {
                    return true;
                }
                const auto slot = slot_of_signal_[signal];
                return slot != no_slot ? slots_[slot].words != 1U
                                       : signal_width(signal) > 64U;
            };
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                const auto proxy = [&](const SignalId signal) {
                    return family_of_signal_[signal] != no_slot;
                };
                if constexpr (std::is_same_v<T, ReadSignal>) {
                    if (op.destination < register_count
                        && (field_slot[op.destination] != no_slot
                            || field_family[op.destination] != no_slot)) {
                        return;
                    }
                    family_generic_ = family_generic_ || proxy(op.signal.id());
                    // A sampled-value read of a narrow signal is an inline
                    // load of the kernel's sampled words (KOp::sva_sampled_load,
                    // task #186); the global-clocking future forms read the
                    // signal's current value through the host.
                    generic = generic
                        || (sampled_read(op) && !inline_sampled_read(op))
                        || (!sampled_read(op) && wide_signal(op.signal.id()));
                } else if constexpr (std::is_same_v<T, SvaOperation>) {
                    // The monitor's tick and outcome pop (IEEE 1800-2023
                    // 16.14) are kernel operations (KOp::sva_tick,
                    // sva_outcome, task #186) once every operand is a narrow
                    // register (checked above).
                } else if constexpr (std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteUpdate>
                    || std::is_same_v<T, WriteProjected>) {
                    if (op.signal.id() >= slot_of_signal_.size()) {
                        throw reject("signal_range");
                    }
                    family_generic_ = family_generic_
                        || (owned(op.signal.id()) && proxy(op.signal.id()));
                    generic = generic || (owned(op.signal.id()) && wide_signal(op.signal.id()));
                } else if constexpr (std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteUpdateSlice>
                    || std::is_same_v<T, WriteProjectedSlice>) {
                    // Narrow slices of wide owned slots are field stores; a
                    // SystemVerilog slice that is exactly one family leaf
                    // stores the leaf.
                    if (op.signal.id() >= slot_of_signal_.size()) {
                        throw reject("signal_range");
                    }
                    bool leaf = false;
                    if constexpr (!std::is_same_v<T, WriteProjectedSlice>) {
                        leaf = !vhdl && op.source < register_count
                            && proxy_leaf(op.signal.id(), op.offset, width[op.source])
                                != nullptr;
                    }
                    family_generic_ = family_generic_
                        || (owned(op.signal.id()) && proxy(op.signal.id()) && !leaf);
                    generic = generic
                        || (owned(op.signal.id()) && proxy(op.signal.id()) && !leaf);
                } else if constexpr (std::is_same_v<T, WriteBlockingDynamicSlice>
                    || std::is_same_v<T, WriteUpdateDynamicSlice>
                    || std::is_same_v<T, WriteProjectedDynamicSlice>
                    || std::is_same_v<T, WriteBlockingDynamicPartSlice>
                    || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                    if (op.signal.id() >= slot_of_signal_.size()) {
                        throw reject("signal_range");
                    }
                    // A host target takes store_host (host_dynamic_write); a
                    // family proxy's access is expanded into its leaves'
                    // (expand_family_accesses) before it gets here.
                    generic = generic || proxy(op.signal.id());
                    // A proxy's write, and a wide value's to an owned slot,
                    // are rewritten as narrow writes of the leaves and of
                    // 64-bit pieces (expand_family_accesses) and the member
                    // compiled again. A chunked wide value's to a host signal
                    // is one wide_store (sub 3): the host applies it as the
                    // one update event it is (IEEE 1800-2023 4.4).
                    family_generic_ = family_generic_ || proxy(op.signal.id())
                        || (op.source < register_count && width[op.source] > 64U
                            && width[op.source] != polymorphic
                            && (owned(op.signal.id()) || !chunked(op.source)));
                    // A VHDL part-select assignment (IEEE 1076-2019 10.5.2.1)
                    // of an unresolved owned slot, deferred to the update
                    // phase, queues its field like a SystemVerilog
                    // nonblocking one (store_slot_part); a resolved slot's
                    // is resolved into its next block with the other
                    // sources' values at the write (emit_deferred_store). A
                    // shared variable's blocking one stores in place
                    // (emit_store_slot_part).
                    if constexpr (std::is_same_v<T, WriteBlockingDynamicPartSlice>
                        || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                        generic = generic || (vhdl && proxy(op.signal.id()));
                    }
                } else if constexpr (std::is_same_v<T, ContainerRead>) {
                    // A string key of a kernel associative array is KOp::dyn.
                    generic = generic
                        || (op.string_index && dyn_container(op.source) == no_container);
                } else if constexpr (std::is_same_v<T, Display>) {
                    // An attempt-start report tests the bind flag
                    // (KOp::generic, aux 2); it is not a wide operation.
                    generic = generic || !op.inert;
                } else if constexpr (std::is_same_v<T, HostRequest>) {
                    // An outcome or pending report is a kernel row
                    // (KOp::sva_report, below).
                    generic = generic
                        || (!op.inert && !sva_report_request(op)
                            && !sva_registration(op));
                } else if constexpr (std::is_same_v<T, CodeCoverageHit>
                    || std::is_same_v<T, CodeCoverageToggle>
                    || std::is_same_v<T, TimeDisplay>
                    || std::is_same_v<T, SystemVerilogMath>
                    || std::is_same_v<T, SystemVerilogScalarBinary>) {
                    if constexpr (std::is_same_v<T, SystemVerilogMath>) {
                        // $time, $stime and $realtime are an inline load of
                        // the kernel's time (below).
                        if (time_query_ticks(op)) {
                            return;
                        }
                    }
                    // Immediate output emits (a report statement is
                    // KOp::string_report, above; E2 K2), a time
                    // query reads the kernel's time, a real-number operation
                    // runs the shared scalar library, and a coverage hit
                    // bumps its host counter, through the kernel's operation
                    // step.
                    generic = true;
                } else if constexpr (std::is_same_v<T, SignalEvent>
                    || std::is_same_v<T, SignalActive>
                    || std::is_same_v<T, SignalLastValue>
                    || std::is_same_v<T, SignalLastEvent>
                    || std::is_same_v<T, SignalLastActive>) {
                    // 'EVENT, 'ACTIVE, 'LAST_EVENT and 'LAST_ACTIVE of a
                    // kernel signal's history (IEEE 1076-2019 16.2.4) are an
                    // inline load of its record (KOp::sva_sampled_load, aux
                    // 16), and its 'LAST_VALUE a read of its hidden
                    // last-value signal (build_histories rewrote it); those
                    // of a host signal read the host's history through the
                    // kernel's operation step.
                    generic = generic
                        || std::is_same_v<T, SignalLastValue>
                        || history_index(op.signal.id(), op.selection) == no_slot;
                } else if constexpr (std::is_same_v<T, FormatDisplay>) {
                    if (op.source >= register_count || width[op.source] == 0U
                        || width[op.source] == polymorphic) {
                        throw reject("display_source");
                    }
                    generic = true;
                } else if constexpr (std::is_same_v<T, VhdlShaped>) {
                    // A VHDL array with run-time index ranges (IEEE
                    // 1076-2008 5.3.2.2): KOp::shaped on the kernel's bit
                    // planes (REPLAN R7 S1), else the reference's operation
                    // on its reference-format register
                    // (dynamic_containers_reason).
                    generic = !shaped_kernel_operation(operation);
                }
            }, operation);
            // A container operation on a reference-format register runs the
            // reference's operation (dynamic_containers_reason admitted it)
            // with the registers the bridge moves, which need widths.
            bool reference_operand = false;
            static_kernel_for_each_container_register(operation, [&](const ContainerRegisterId id) {
                reference_operand = reference_operand || member.generic_container(id);
            });
            if (reference_operand) {
                std::vector<RegisterId> reads;
                std::vector<WrittenRegister> writes;
                if (visit_operation([&](const auto& op) {
                        return reference_container_registers_of(op, reads, writes);
                    }, operation)) {
                    for (const auto reg : reads) {
                        check(reg);
                    }
                    for (const auto& written : writes) {
                        check(written.reg);
                    }
                }
                generic = true;
            }
            if (generic && operation_holds<VhdlShaped>(operation)
                && shaped_kernel_operation(operation)) {
                // A kernel array's operation has no generic form (its
                // registers are not the reference's).
                if (profile_) {
                    compile_failure_detail_ = "shaped generic pc=" + std::to_string(pc);
                }
                throw reject("shaped_width");
            }
            if (generic) {
                inst.op = KOp::generic;
                inst.x = pc;
                inst.y = 0U;
                has_wide = true;
                body.code.push_back(inst);
                continue;
            }
        }
        bool handled = false;
        if (vhdl) {
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                handled = true;
                if constexpr (std::is_same_v<T, VhdlShaped>) {
                    // KOp::shaped (the generic decision above kept the
                    // others): every register it reads or writes a narrow
                    // one.
                    // (A packed conversion's value may be a wide one.)
                    std::vector<RegisterId> reads;
                    std::optional<RegisterId> write;
                    operation_registers(member.operations()[pc], reads, write);
                    if (write) {
                        reads.push_back(*write);
                    }
                    // A create filled by the skipped constant load before it
                    // reads no register for its filler (constant_fills).
                    const bool fill = op.operation == VhdlShapedOperation::create
                        && constant_fill(pc);
                    if (fill) {
                        std::erase(reads, op.value);
                    }
                    const bool packed = op.operation == VhdlShapedOperation::to_packed
                        || op.operation == VhdlShapedOperation::to_result
                        || op.operation == VhdlShapedOperation::from_packed;
                    if (op.operation == VhdlShapedOperation::from_packed
                        && op.value < register_count && null_register[op.value] != 0U) {
                        std::erase(reads, op.value);
                    }
                    for (const auto reg : reads) {
                        if (reg >= register_count || width[reg] == 0U
                            || width[reg] == polymorphic
                            || (width[reg] > 64U && !(packed && reg == op.value))) {
                            if (profile_) {
                                compile_failure_detail_ = "shaped op="
                                    + std::to_string(static_cast<unsigned>(op.operation))
                                    + " reg=" + std::to_string(reg) + " width="
                                    + std::to_string(reg < register_count ? width[reg] : 0U)
                                    + " pc=" + std::to_string(pc);
                            }
                            throw reject("shaped_width");
                        }
                    }
                    has_wide = has_wide || (packed && width[op.value] > 64U);
                    inst.op = KOp::shaped;
                    inst.sub = static_cast<std::uint8_t>(op.operation);
                    inst.x = pc;
                    inst.y = 0U;
                    // Generated code's operands (shaped_inline) when the
                    // reference's static conditions hold; the helper (and
                    // its deoptimization) runs the others.
                    const bool writes_target = op.operation == VhdlShapedOperation::create
                        || op.operation == VhdlShapedOperation::element_write
                        || op.operation == VhdlShapedOperation::from_packed;
                    inst.aux = container_of_register[writes_target ? op.target : op.source];
                    inst.z = no_container;
                    const auto element = containers_[inst.aux].type.element_width;
                    const auto nine_valued_kind = [&](const RegisterId reg) {
                        return reg < member.register_kinds.size()
                            && member.register_kinds[reg] == ValueKind::logic9;
                    };
                    // known_index's operand: a narrow register that is not
                    // nine-valued by kind.
                    const auto index_register = [&](const RegisterId reg) {
                        return reg < register_count && width[reg] != 0U && width[reg] <= 64U
                            && !nine_valued_kind(reg);
                    };
                    const auto value_width = width[op.value];
                    bool fast = element != 0U && element <= 64U;
                    switch (op.operation) {
                    case VhdlShapedOperation::create:
                        if (op.operands.empty() && op.directions.empty()) {
                            inst.flags |= static_kernel_detail::shaped_refill;
                        } else if (op.operands.size() == 2U && op.directions.size() == 1U
                            && index_register(op.operands[0])
                            && index_register(op.operands[1])) {
                            inst.offset = narrow(op.operands[0]);
                            inst.imm_a = narrow(op.operands[1]);
                            inst.flags |= op.directions[0] != 0U
                                ? static_kernel_detail::shaped_down : 0U;
                        } else {
                            fast = false;
                        }
                        fast = fast && op.type.element_width == element
                            && (fill || value_width == element);
                        break;
                    case VhdlShapedOperation::query:
                        fast = fast && op.dimension == 0U && value_width <= 64U;
                        inst.imm_a = std::uint64_t { static_cast<std::uint8_t>(op.attribute) }
                            << 32U;
                        break;
                    case VhdlShapedOperation::element_read:
                    case VhdlShapedOperation::element_write:
                        fast = fast && op.operands.size() == 1U && op.inner.empty()
                            && (op.operation == VhdlShapedOperation::element_write
                                || op.target == op.source)
                            && value_width == element && index_register(op.operands.front());
                        if (fast) {
                            inst.offset = narrow(op.operands.front());
                        }
                        break;
                    case VhdlShapedOperation::to_packed:
                    case VhdlShapedOperation::to_result:
                        fast = fast && op.width == value_width && value_width != 0U
                            && value_width <= 64U && value_width % element == 0U;
                        break;
                    case VhdlShapedOperation::from_packed:
                        fast = fast && value_width != 0U && value_width <= 64U
                            && value_width % element == 0U;
                        break;
                    default:
                        fast = false;
                        break;
                    }
                    if (fast) {
                        // A constant filler names no register (its load is
                        // skipped; shaped_fill_constant).
                        inst.d = fill ? 0U : narrow(op.value);
                        inst.width = static_cast<std::uint32_t>(element);
                        inst.flags |= static_kernel_detail::shaped_inline
                            | (nine_valued_kind(op.value) ? static_kernel_detail::shaped_value_logic9
                                                          : 0U);
                    } else {
                        // The helper reads the operation (x, y).
                        inst.flags = 0U;
                        inst.offset = 0U;
                        inst.imm_a = 0U;
                        inst.aux = 0U;
                    }
                    if (fill) {
                        // The filler's planes (shaped_fill_plane); its load
                        // is the deoptimization's resumption (shaped_resume).
                        const auto& load = operation_get<LoadConstant>(
                            member.operations()[pc - 1U]);
                        const auto word = exact_uword(load.value);
                        if (!word) {
                            throw std::logic_error(
                                "static kernel constant filler is not exact");
                        }
                        inst.flags |= static_kernel_detail::shaped_fill_constant;
                        inst.imm_b = (word->value.a & 0xFFFFU)
                            | (word->value.b & 0xFFFFU) << 16U
                            | (word->unknown & 0xFFFFU) << 32U
                            | (word->weak & 0xFFFFU) << 48U;
                    }
                } else if constexpr (std::is_same_v<T, WaitSensitivity>
                    || std::is_same_v<T, Halt>) {
                    // A runtime check's halt never runs: its failure report
                    // ends the simulation (the planner checks no branch
                    // reaches it). In 2019 mode std.env may disable failures
                    // (IEEE 1076-2019 16.5.6), so the halt can run.
                    if (pc != stop
                        && !(pc > begin && !member.vhdl_2019
                            && static_kernel_halt_after_failure(
                                member.operations()[pc - 1U],
                                member.operations()[pc]))) {
                        throw reject("vhdl_suspension");
                    }
                    inst.op = KOp::jump;
                    inst.d = end - begin;
                } else if constexpr (std::is_same_v<T, LoadConstant>) {
                    if (kind_of(op.destination) != ValueKind::logic9
                        || !op.value.is_logic9()) {
                        handled = false;
                        return;
                    }
                    if (op.value.width() == 0U || op.value.width() > 64U) {
                        throw reject("wide_constant");
                    }
                    inst.d = narrow(op.destination);
                    // All nine values are representable (word, 'U' mask in
                    // offset and aux, weak mask in x and y).
                    const auto word = exact_uword(four_state_constant(op)
                            ? Impl::coerce_value_kind(op.value, ValueKind::logic4)
                            : op.value);
                    inst.op = KOp::constant;
                    inst.imm_a = word->value.a;
                    inst.imm_b = word->value.b;
                    inst.offset = static_cast<std::uint32_t>(word->unknown);
                    inst.aux = static_cast<std::uint32_t>(word->unknown >> 32U);
                    inst.x = static_cast<std::uint32_t>(word->weak);
                    inst.y = static_cast<std::uint32_t>(word->weak >> 32U);
                } else if constexpr (std::is_same_v<T, ReadSignal>) {
                    if (op.destination < register_count
                        && (field_slot[op.destination] != no_slot
                            || field_family[op.destination] != no_slot)) {
                        // Read in place by its selections (narrow, or a
                        // wide static field: wide_load sub 0 at its offset).
                        inst.op = KOp::nop;
                        return;
                    }
                    auto slot = owned_slot(op.signal.id());
                    if (!slot && mirror_of_signal_[op.signal.id()] != no_slot) {
                        slot = mirror_of_signal_[op.signal.id()];
                    }
                    if (slot && slots_[*slot].planes == 4U) {
                        if (slots_[*slot].words != 1U) {
                            throw reject("wide_logic9_slot");
                        }
                        inst.op = KOp::load_slot9;
                        inst.d = narrow(op.destination);
                        inst.x = *slot;
                        inst.width = slots_[*slot].width;
                        // sub 1: a Logic4 destination coerces Logic9 codes.
                        inst.sub = kind_of(op.destination) == ValueKind::logic9
                            ? 0U : 1U;
                    } else if (!slot) {
                        if (signal_width(op.signal.id()) > 64U) {
                            throw reject("wide_host_read");
                        }
                        inst.op = KOp::load_host;
                        inst.d = narrow(op.destination);
                        inst.x = op.signal.id();
                        // sub 1: a Logic9 destination keeps exact codes.
                        inst.sub = kind_of(op.destination) == ValueKind::logic9
                            ? 1U : 0U;
                    } else {
                        handled = false;
                    }
                } else if constexpr (std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteUpdate>
                    || std::is_same_v<T, WriteUpdateSlice>
                    || std::is_same_v<T, WriteProjected>
                    || std::is_same_v<T, WriteProjectedSlice>) {
                    constexpr bool blocking = std::is_same_v<T, WriteBlocking>
                        || std::is_same_v<T, WriteBlockingSlice>;
                    constexpr bool slice = std::is_same_v<T, WriteBlockingSlice>
                        || std::is_same_v<T, WriteUpdateSlice>
                        || std::is_same_v<T, WriteProjectedSlice>;
                    std::uint32_t offset = 0U;
                    if constexpr (slice) {
                        offset = op.offset;
                    }
                    const auto value_width = w(op.source);
                    inst.x = op.source;
                    inst.offset = offset;
                    inst.width = value_width;
                    if (const auto slot = owned_slot(op.signal.id())) {
                        if (offset > slots_[*slot].width
                            || value_width > slots_[*slot].width - offset
                            || (!slice && value_width != slots_[*slot].width)) {
                            throw reject("write_width");
                        }
                        inst.op = KOp::store_vhdl;
                        inst.d = *slot;
                        inst.flags = blocking ? flag_blocking : 0U;
                        // The target's shape, for generated code's check of
                        // an unchanged assignment (words per plane, planes).
                        // A resolved slot holds the resolution, not the
                        // assignment's value: no check.
                        inst.imm_a = slots_[*slot].words;
                        inst.imm_b = slots_[*slot].resolved ? 0U : slots_[*slot].planes;
                        // A resolved slot resolves the assignment into its
                        // next block in generated code (net_shape): imm_b
                        // its source count and the member's source, aux its
                        // width.
                        net_store(inst, *slot);
                        if (const auto load = net_constant_load(pc)) {
                            // Sub 2: the value is a nine-value constant,
                            // whose codes are at imm_a in the body's
                            // constants.
                            inst.sub = 2U;
                            inst.imm_a = net_constant_codes(*load);
                        }
                    } else {
                        SignalUpdateDomain domain = SignalUpdateDomain::generic;
                        if constexpr (std::is_same_v<T, WriteUpdate>
                            || std::is_same_v<T, WriteUpdateSlice>) {
                            domain = op.domain;
                        }
                        inst.op = KOp::store_host;
                        inst.d = op.signal.id();
                        inst.sub = static_cast<std::uint8_t>(domain);
                        inst.flags = static_cast<std::uint8_t>(
                            (blocking ? flag_blocking : 0U)
                            | (slice ? flag_linear : 0U));
                    }
                } else if constexpr (std::is_same_v<T, WriteBlockingDynamicSlice>
                    || std::is_same_v<T, WriteUpdateDynamicSlice>
                    || std::is_same_v<T, WriteProjectedDynamicSlice>) {
                    const auto slot = owned_slot(op.signal.id());
                    if (w(op.selection.index) != 32U) {
                        throw reject("dynamic_write");
                    }
                    if (!slot) {
                        host_dynamic_write(inst, op.signal.id(), op.source, op.selection.index,
                            SignalUpdateDomain::generic,
                            std::is_same_v<T, WriteBlockingDynamicSlice>,
                            op.selection.strict, false, &op.selection, nullptr);
                        return;
                    }
                    inst.op = KOp::store_vhdl;
                    inst.sub = 1U;
                    inst.d = *slot;
                    inst.x = op.source;
                    inst.y = op.selection.index;
                    inst.width = w(op.source);
                    // The target's width, for the generated range check.
                    inst.imm_a = slots_[*slot].width;
                    // A shared variable's immediate store (emit_vhdl_blocking_
                    // store) also needs the slot's planes, in z (imm_b is the
                    // shape of a resolved slot, net_shape).
                    if (std::is_same_v<T, WriteBlockingDynamicSlice>
                        && !slots_[*slot].resolved) {
                        inst.z = slots_[*slot].planes;
                    }
                    if (const auto load = net_constant_load(pc)) {
                        // Sub 3: sub 1 of a nine-value constant, whose codes
                        // are at imm_b in the body's constants (as sub 2).
                        inst.sub = 3U;
                        inst.imm_b = net_constant_codes(*load);
                    }
                    if (slots_[*slot].resolved) {
                        // The slot's shape (net_shape): sub 1 imm_b its
                        // source count and the member's source; sub 3 the
                        // source count above the codes' index in imm_b and
                        // the member's source above the width in imm_a.
                        const auto sources = net_source_count(*slot);
                        const auto own = std::uint64_t {
                            net_source_index(*slot, member.process) };
                        if (inst.sub == 3U) {
                            inst.imm_b |= sources << 32U;
                            inst.imm_a |= own << 32U;
                        } else {
                            inst.imm_b = sources | own << 32U;
                        }
                    }
                    inst.aux = static_cast<std::uint32_t>(body.indices.size());
                    body.indices.push_back(op.selection);
                    inst.flags = std::is_same_v<T, WriteBlockingDynamicSlice>
                        ? flag_blocking : 0U;
                } else if constexpr (std::is_same_v<T, IntegerBinary>) {
                    if (w(op.lhs) != w(op.rhs)) {
                        throw reject("integer_widths");
                    }
                    inst.op = KOp::integer_binary;
                    inst.sub = static_cast<std::uint8_t>(op.operation);
                    inst.d = narrow(op.destination);
                    inst.x = narrow(op.lhs);
                    inst.y = narrow(op.rhs);
                    inst.width = w(op.lhs);
                } else if constexpr (std::is_same_v<T, IntegerUnary>) {
                    inst.op = KOp::integer_unary;
                    inst.sub = static_cast<std::uint8_t>(op.operation);
                    inst.d = narrow(op.destination);
                    inst.x = narrow(op.source);
                    inst.width = w(op.source);
                } else if constexpr (std::is_same_v<T, IntegerCheck>) {
                    inst.op = KOp::integer_check;
                    inst.x = narrow(op.source);
                    inst.width = w(op.source);
                    inst.imm_a = static_cast<std::uint64_t>(op.lower);
                    inst.imm_b = static_cast<std::uint64_t>(op.upper);
                } else if constexpr (std::is_same_v<T, Call>) {
                    inst.op = KOp::call;
                    inst.d = map_target(op.target);
                    if (op.stack.capacity == 0U) {
                        // The body's growable stack: x is the depth word.
                        inst.x = body.call_stack_base;
                        inst.y = body.call_stack_base;
                        inst.z = 1U;
                        inst.flags = flag_linear;
                    } else {
                        inst.x = narrow(op.stack.pointer);
                        inst.y = op.stack.entries;
                        inst.z = op.stack.capacity;
                    }
                    inst.imm_a = op.return_target;
                    body.return_targets.push_back(op.return_target);
                } else if constexpr (std::is_same_v<T, Return>) {
                    inst.op = KOp::ret;
                    if (op.stack.capacity == 0U) {
                        inst.x = body.call_stack_base;
                        inst.y = body.call_stack_base;
                        inst.z = 1U;
                        inst.flags = flag_linear;
                    } else {
                        inst.x = narrow(op.stack.pointer);
                        inst.y = op.stack.entries;
                        inst.z = op.stack.capacity;
                    }
                } else if constexpr (std::is_same_v<T, CallableFramePush>
                    || std::is_same_v<T, CallableFramePop>) {
                    // Isolated (checked above); a recursive callable's frames
                    // are real.
                    if (body.frame_stack_base != 0U) {
                        if constexpr (std::is_same_v<T, CallableFramePush>) {
                            lower_frame(inst, op.identity, true, { }, pc);
                        } else {
                            lower_frame(inst, op.identity, false,
                                std::vector<RegisterId>(op.preserve_packed.begin(),
                                    op.preserve_packed.end()),
                                pc);
                        }
                    } else {
                        inst.op = KOp::nop;
                    }
                } else {
                    handled = false;
                }
            }, member.operations()[pc]);
        }
        if (handled) {
            body.code.push_back(inst);
            continue;
        }
        visit_operation([&](const auto& op) {
            using T = std::decay_t<decltype(op)>;
            if constexpr (std::is_same_v<T, DebugPoint>) {
                inst.op = KOp::nop;
            } else if constexpr (std::is_same_v<T, LoadConstant>) {
                const auto value
                    = Impl::coerce_value_kind(op.value, ValueKind::logic4);
                if (value.width() > 64U || value.width() == 0U) {
                    throw reject("wide_constant");
                }
                inst.op = KOp::constant;
                inst.d = narrow(op.destination);
                const auto aval = value.aval_words();
                const auto bval = value.bval_words();
                inst.imm_a = aval.empty() ? 0U : aval[0];
                inst.imm_b = bval.empty() ? 0U : bval[0];
            } else if constexpr (std::is_same_v<T, Assert>) {
                // An assertion of a condition's bit 0 (IEEE 1076-2019 10.3,
                // and SystemVerilog's lowering of a failing check): a true
                // condition does nothing, else the reference reports it.
                if (w(op.condition) == 0U) {
                    throw reject("assert_condition");
                }
                inst.op = KOp::assert_check;
                inst.x = narrow(op.condition);
            } else if constexpr (std::is_same_v<T, IntegerBinary>) {
                // The checked integer arithmetic SystemVerilog lowering uses
                // for index and ordinal computations (an element copy's
                // ordinals, a stream target's bits): the reference's one
                // form, as for VHDL members.
                if (w(op.lhs) != w(op.rhs)) {
                    throw reject("integer_widths");
                }
                inst.op = KOp::integer_binary;
                inst.sub = static_cast<std::uint8_t>(op.operation);
                inst.d = narrow(op.destination);
                inst.x = narrow(op.lhs);
                inst.y = narrow(op.rhs);
                inst.width = w(op.lhs);
            } else if constexpr (std::is_same_v<T, IntegerUnary>) {
                inst.op = KOp::integer_unary;
                inst.sub = static_cast<std::uint8_t>(op.operation);
                inst.d = narrow(op.destination);
                inst.x = narrow(op.source);
                inst.width = w(op.source);
            } else if constexpr (std::is_same_v<T, IntegerCheck>) {
                inst.op = KOp::integer_check;
                inst.x = narrow(op.source);
                inst.width = w(op.source);
                inst.imm_a = static_cast<std::uint64_t>(op.lower);
                inst.imm_b = static_cast<std::uint64_t>(op.upper);
            } else if constexpr (std::is_same_v<T, CopyRegister>) {
                inst.op = KOp::copy;
                inst.d = narrow(op.destination);
                inst.x = narrow(op.source);
            } else if constexpr (std::is_same_v<T, ReadSignal>) {
                if (sampled_read(op)) {
                    // A sampled value or sampled-value function (IEEE
                    // 1800-2023 16.5.1, 16.9.3): an inline load of the
                    // kernel's sampled words (the generic classification
                    // above kept the forms this cannot express).
                    inst.op = KOp::sva_sampled_load;
                    mark_sva_table(false);
                    inst.d = narrow(op.destination);
                    inst.width = w(op.destination);
                    inst.sub = static_cast<std::uint8_t>(op.kind);
                    inst.offset = signal_width(op.signal.id());
                    inst.z = op.ticks;
                    if (op.kind == SignalReadKind::sampled && !op.clock) {
                        inst.aux = 1U;
                        inst.x = *sampled_words_offset(op.signal.id());
                        return;
                    }
                    const auto ring = sampled_ring_offset(
                        Impl::SampledHistoryKey { op.signal.id(), runtime::simir::optional_signal_id(op.clock),
                            op.clock_edge, runtime::simir::optional_signal_id(op.gate),
                            ProcessSchedulingDomain::systemverilog });
                    if (!ring) {
                        throw reject("sampled_ring");
                    }
                    inst.x = *ring;
                    if (op.kind != SignalReadKind::sampled
                        && op.kind != SignalReadKind::past) {
                        // $rose, $fell, $stable, $changed: between two
                        // ticks the Preponed value is the current one
                        // (16.9.3), at y - 1 in the kernel's Preponed words.
                        const auto words = sampled_words_offset(op.signal.id());
                        if (!words) {
                            throw reject("sampled_words");
                        }
                        inst.y = *words + 1U;
                    }
                    if (const auto& initial = impl_.get_signal(op.signal.id()).initial_value;
                        signal_width(op.signal.id()) > 64U || initial.is_logic9()) {
                        // A wide or Logic9 signal's ring entries are several
                        // planes of several words (aux 2): imm_a the chunks
                        // and, from bit 32, 1 for a Logic9 ring, imm_b the
                        // default's constants.
                        inst.aux = 2U;
                        inst.imm_a = wide_chunks(signal_width(op.signal.id()))
                            | (initial.is_logic9() ? std::uint64_t { 1 } << 32U : 0U);
                        inst.imm_b = sampled_default_constants(op.signal.id());
                        return;
                    }
                    // An empty history reads the signal's default: its
                    // value at the start of simulation (sampled_defaults),
                    // which is the initial value after the startup writes.
                    const auto shape = Impl::coerce_value_kind(
                        impl_.get_signal(op.signal.id()).initial_value, ValueKind::logic4);
                    const auto aval = shape.aval_words();
                    const auto bval = shape.bval_words();
                    inst.imm_a = aval.empty() ? 0U : aval[0];
                    inst.imm_b = bval.empty() ? 0U : bval[0];
                    return;
                }
                if (op.destination < register_count
                    && (field_slot[op.destination] != no_slot
                        || field_family[op.destination] != no_slot)) {
                    inst.op = KOp::nop;
                    return;
                }
                inst.d = narrow(op.destination);
                if (const auto slot = owned_narrow_slot(op.signal.id());
                    slot && slots_[*slot].planes == 4U) {
                    // A VHDL std_logic slot read by SystemVerilog (a port of
                    // a VHDL parent): its Logic9 codes coerce to Logic4, U
                    // and W reading as x (IEEE 1800-2023 21.2.1.3), as on
                    // the VHDL side (sub 1).
                    inst.op = KOp::load_slot9;
                    inst.x = *slot;
                    inst.width = slots_[*slot].width;
                    inst.sub = kind_of(op.destination) == ValueKind::logic9
                        ? 0U : 1U;
                } else if (slot) {
                    inst.op = KOp::load_slot;
                    inst.x = slots_[*slot].offset;
                } else {
                    if (signal_width(op.signal.id()) > 64U) {
                        throw reject("wide_host_read");
                    }
                    inst.op = KOp::load_host;
                    inst.x = op.signal.id();
                }
            } else if constexpr (std::is_same_v<T, SignalEvent>
                || std::is_same_v<T, SignalActive>
                || std::is_same_v<T, SignalLastEvent>
                || std::is_same_v<T, SignalLastActive>) {
                // The history of a kernel signal (IEEE 1076-2019 16.2.4): an
                // inline load of its record (the classification above left
                // the other forms to the operation step).
                inst.op = KOp::sva_sampled_load;
                mark_sva_table(false);
                inst.d = narrow(op.destination);
                inst.aux = 16U;
                inst.sub = std::is_same_v<T, SignalEvent> ? 0U
                    : std::is_same_v<T, SignalActive>     ? 1U
                    : std::is_same_v<T, SignalLastEvent>  ? 2U
                                                          : 3U;
                inst.width = inst.sub < 2U ? 1U : 64U;
                inst.x = 2U + 8U * history_index(op.signal.id(), op.selection);
            } else if constexpr (std::is_same_v<T, Binary>) {
                if (w(op.lhs) != w(op.rhs)) {
                    throw reject("binary_widths");
                }
                inst.op = KOp::binary;
                inst.sub = static_cast<std::uint8_t>(op.operation);
                inst.d = narrow(op.destination);
                inst.x = op.lhs;
                inst.y = op.rhs;
                inst.width = w(op.lhs);
            } else if constexpr (std::is_same_v<T, Reduction>) {
                inst.op = KOp::reduce;
                inst.sub = static_cast<std::uint8_t>(op.operation);
                inst.d = narrow(op.destination);
                inst.x = narrow(op.source);
                inst.width = w(op.source);
                // E2 F7: the reduction of a std_logic value into a std_logic
                // result is the nine-valued one (std_logic_1164-body
                // :509-576), with a 'U' mask on its result.
                if (kernel_word::reduces_nine_valued(op.operation)
                    && kind_of(op.source) == ValueKind::logic9
                    && kind_of(op.destination) == ValueKind::logic9) {
                    inst.aux = reduce_nine_valued;
                }
            } else if constexpr (std::is_same_v<T, CountOnes>
                || std::is_same_v<T, CountBits>) {
                // $countones and $countbits (IEEE 1800-2023 20.9): a reduce
                // counting the selected states into 32 bits.
                inst.op = KOp::reduce;
                inst.sub = static_cast<std::uint8_t>(kernel_word::reduce_count | count_states(op));
                inst.d = narrow(op.destination);
                inst.x = narrow(op.source);
                inst.width = w(op.source);
            } else if constexpr (std::is_same_v<T, UnaryNot>) {
                inst.op = KOp::unary_not;
                inst.d = narrow(op.destination);
                inst.x = narrow(op.source);
                inst.width = w(op.source);
            } else if constexpr (std::is_same_v<T, LogicalNot>) {
                inst.op = KOp::logical_not;
                inst.d = narrow(op.destination);
                inst.x = narrow(op.source);
            } else if constexpr (std::is_same_v<T, LogicalBinary>) {
                inst.op = KOp::logical_binary;
                inst.sub = static_cast<std::uint8_t>(op.operation);
                inst.d = narrow(op.destination);
                inst.x = narrow(op.lhs);
                inst.y = narrow(op.rhs);
            } else if constexpr (std::is_same_v<T, Shift>) {
                inst.op = KOp::shift;
                inst.sub = static_cast<std::uint8_t>(op.operation);
                inst.d = narrow(op.destination);
                inst.x = narrow(op.value);
                inst.y = narrow(op.amount);
                inst.width = w(op.value);
                inst.offset = w(op.amount);
                inst.flags = op.signed_amount ? flag_signed : 0U;
            } else if constexpr (std::is_same_v<T, Extract>) {
                if (op.source < register_count
                    && field_family[op.source] != no_slot) {
                    const auto* leaf = family_leaf(field_family[op.source],
                        op.offset, op.width);
                    if (leaf == nullptr) {
                        throw reject("extract_range");
                    }
                    const auto slot = leaf->slot;
                    inst.d = narrow(op.destination);
                    inst.x = slot;
                    inst.offset = op.offset - leaf->offset;
                    inst.width = op.width;
                    inst.imm_a = slots_[slot].words;
                    if (slots_[slot].planes == 4U) {
                        inst.op = KOp::load_field9;
                        inst.sub = kind_of(op.source) == ValueKind::logic9 ? 0U : 1U;
                    } else {
                        inst.op = KOp::load_field;
                    }
                    return;
                }
                if (op.source < register_count && field_slot[op.source] != no_slot) {
                    const auto slot = field_slot[op.source];
                    if (op.width == 0U || op.width > 64U
                        || op.offset > slots_[slot].width
                        || op.width > slots_[slot].width - op.offset) {
                        throw reject("extract_range");
                    }
                    if (slots_[slot].planes == 4U) {
                        // The read register's kind decides exact or coerced.
                        inst.op = KOp::load_field9;
                        inst.sub = kind_of(op.source) == ValueKind::logic9 ? 0U : 1U;
                        inst.d = narrow(op.destination);
                        inst.x = slot;
                        inst.offset = op.offset;
                        inst.width = op.width;
                        inst.imm_a = slots_[slot].words;
                        return;
                    }
                    inst.op = KOp::load_field;
                    inst.d = narrow(op.destination);
                    inst.x = slot;
                    inst.offset = op.offset;
                    inst.width = op.width;
                    inst.imm_a = slots_[slot].words;
                    return;
                }
                if (op.source < register_count && width[op.source] > 64U) {
                    if (op.width == 0U || op.width > 64U
                        || op.offset > width[op.source]
                        || op.width > width[op.source] - op.offset) {
                        throw reject("extract_range");
                    }
                    inst.op = KOp::extract;
                    inst.sub = 2U;
                    inst.d = narrow(op.destination);
                    inst.x = op.source;
                    inst.offset = op.offset;
                    inst.width = op.width;
                    if (chunked(op.source)) {
                        inst.sub = 3U;
                        inst.imm_a = has_unknowns(op.source) ? 1U : 0U;
                        inst.imm_b = wide_chunks(width[op.source]);
                    }
                    return;
                }
                if (op.width == 0U || op.offset > w(op.source)
                    || op.width > w(op.source) - op.offset) {
                    throw reject("extract_range");
                }
                inst.op = KOp::extract;
                inst.d = narrow(op.destination);
                inst.x = narrow(op.source);
                inst.offset = op.offset;
                inst.width = op.width;
            } else if constexpr (std::is_same_v<T, Insert>) {
                if (op.offset > w(op.target)
                    || w(op.source) > w(op.target) - op.offset) {
                    throw reject("insert_range");
                }
                inst.op = KOp::insert;
                inst.d = narrow(op.destination);
                inst.x = narrow(op.target);
                inst.y = narrow(op.source);
                inst.offset = op.offset;
                inst.width = w(op.source);
            } else if constexpr (std::is_same_v<T, Concatenate>) {
                std::uint32_t total = 0U;
                std::uint32_t kept = 0U;
                inst.aux = static_cast<std::uint32_t>(body.concat.size());
                for (const auto operand : op.operands) {
                    // A null-range operand contributes no bits.
                    if (operand < register_count && null_register[operand] != 0U) {
                        continue;
                    }
                    total += w(operand);
                    body.concat.push_back({ operand, w(operand) });
                    ++kept;
                }
                if (total != op.width || kept == 0U) {
                    throw reject("concat_width");
                }
                inst.op = KOp::concat;
                inst.d = narrow(op.destination);
                inst.x = kept;
                inst.width = op.width;
            } else if constexpr (std::is_same_v<T, ConditionalSelect>) {
                if (w(op.condition) != 1U || w(op.when_true) != w(op.when_false)) {
                    throw reject("conditional_widths");
                }
                inst.op = KOp::conditional;
                inst.d = narrow(op.destination);
                inst.x = op.condition;
                inst.y = op.when_true;
                inst.z = op.when_false;
                inst.width = w(op.when_true);
            } else if constexpr (std::is_same_v<T, ConvertToTwoState>) {
                inst.op = KOp::two_state;
                inst.d = narrow(op.destination);
                inst.x = narrow(op.source);
            } else if constexpr (std::is_same_v<T, DynamicExtract>) {
                if (w(op.selection.index) != 32U) {
                    throw reject("dynamic_index_width");
                }
                inst.op = KOp::dynamic_extract;
                inst.d = narrow(op.destination);
                inst.y = op.selection.index;
                if (op.source < register_count && field_slot[op.source] != no_slot) {
                    inst.sub = 1U;
                    inst.x = field_slot[op.source];
                    inst.width = slots_[field_slot[op.source]].width;
                    // Logic9 slot read into a Logic4 register: coerce.
                    inst.imm_b = slots_[inst.x].planes == 4U
                            && kind_of(op.source) != ValueKind::logic9
                        ? 1U : 0U;
                    // The slot's plane count, for generated code.
                    inst.z = slots_[inst.x].planes;
                } else if (op.source < register_count && width[op.source] > 64U) {
                    inst.sub = 2U;
                    inst.x = op.source;
                    inst.width = width[op.source];
                    if (chunked(op.source)) {
                        inst.sub = 3U;
                        inst.imm_a = has_unknowns(op.source) ? 1U : 0U;
                        inst.imm_b = wide_chunks(width[op.source]);
                    }
                } else {
                    inst.x = narrow(op.source);
                    inst.width = w(op.source);
                }
                inst.aux = static_cast<std::uint32_t>(body.indices.size());
                inst.flags = op.selection.strict ? flag_strict : 0U;
                body.indices.push_back(op.selection);
            } else if constexpr (std::is_same_v<T, DynamicPartSelect>) {
                if (w(op.base) != 32U || op.width == 0U || op.width > 64U) {
                    throw reject("part_select");
                }
                inst.op = KOp::dynamic_part_select;
                inst.d = narrow(op.destination);
                inst.y = op.base;
                if (op.source < register_count && field_slot[op.source] != no_slot) {
                    inst.sub = 1U;
                    inst.x = field_slot[op.source];
                    inst.offset = slots_[field_slot[op.source]].width;
                    inst.imm_b = slots_[inst.x].planes == 4U
                            && kind_of(op.source) != ValueKind::logic9
                        ? 1U : 0U;
                    // The slot's plane count, for generated code.
                    inst.z = slots_[inst.x].planes;
                } else if (op.source < register_count && width[op.source] > 64U) {
                    inst.sub = 2U;
                    inst.x = op.source;
                    inst.offset = width[op.source];
                    if (chunked(op.source)) {
                        inst.sub = 3U;
                        inst.imm_a = has_unknowns(op.source) ? 1U : 0U;
                        inst.imm_b = wide_chunks(width[op.source]);
                    }
                } else {
                    inst.x = narrow(op.source);
                    inst.offset = w(op.source);
                }
                inst.width = op.width;
                inst.aux = static_cast<std::uint32_t>(body.parts.size());
                inst.flags = static_cast<std::uint8_t>(
                    (op.increasing ? flag_increasing : 0U)
                    | (op.source_descending ? flag_descending : 0U)
                    | (op.two_state ? flag_two_state : 0U));
                // Readers take the base offset from body.parts; sub 3 keeps
                // its mask flag in imm_a.
                if (inst.sub != 3U) {
                    inst.imm_a = op.base_offset;
                }
                DynamicPartIndex part;
                part.left = op.left;
                part.right = op.right;
                part.base_offset = op.base_offset;
                part.width = op.width;
                part.increasing = op.increasing;
                part.source_descending = op.source_descending;
                body.parts.push_back(part);
            } else if constexpr (std::is_same_v<T, DynamicInsert>) {
                if (w(op.selection.index) != 32U) {
                    throw reject("dynamic_index_width");
                }
                inst.op = KOp::dynamic_insert;
                inst.d = narrow(op.destination);
                inst.x = narrow(op.target);
                inst.y = narrow(op.source);
                inst.z = op.selection.index;
                inst.width = w(op.target);
                inst.offset = w(op.source);
                inst.aux = static_cast<std::uint32_t>(body.indices.size());
                inst.flags = op.selection.strict ? flag_strict : 0U;
                body.indices.push_back(op.selection);
            } else if constexpr (std::is_same_v<T, DynamicPartInsert>) {
                if (w(op.selection.base) != 32U || op.selection.width == 0U
                    || w(op.source) != op.selection.width) {
                    throw reject("part_insert");
                }
                inst.op = KOp::dynamic_part_insert;
                inst.d = narrow(op.destination);
                inst.x = narrow(op.target);
                inst.y = narrow(op.source);
                inst.z = op.selection.base;
                inst.width = w(op.target);
                inst.aux = static_cast<std::uint32_t>(body.parts.size());
                body.parts.push_back(op.selection);
            } else if constexpr (std::is_same_v<T, Jump>) {
                inst.op = KOp::jump;
                inst.d = map_target(op.target);
            } else if constexpr (std::is_same_v<T, Branch>) {
                inst.op = KOp::branch;
                if (op.condition < register_count && width[op.condition] > 64U) {
                    // sub 2: the condition is a wide or polymorphic register.
                    inst.sub = 2U;
                } else if (w(op.condition) != 1U) {
                    throw reject("branch_width");
                }
                inst.x = op.condition;
                inst.y = map_target(op.when_true);
                inst.z = map_target(op.when_false);
                inst.flags = op.unknown_policy == UnknownBranchPolicy::when_false
                    ? flag_linear : 0U;
            } else if constexpr (std::is_same_v<T, WriteBlocking>
                || std::is_same_v<T, WriteBlockingSlice>
                || std::is_same_v<T, WriteUpdate>
                || std::is_same_v<T, WriteUpdateSlice>) {
                constexpr bool blocking = std::is_same_v<T, WriteBlocking>
                    || std::is_same_v<T, WriteBlockingSlice>;
                constexpr bool slice = std::is_same_v<T, WriteBlockingSlice>
                    || std::is_same_v<T, WriteUpdateSlice>;
                SignalUpdateDomain domain = SignalUpdateDomain::systemverilog_active;
                if constexpr (!blocking) {
                    domain = op.domain;
                }
                std::uint32_t offset = 0U;
                if constexpr (slice) {
                    offset = op.offset;
                }
                const auto value_width = w(op.source);
                inst.x = op.source;
                inst.offset = offset;
                inst.width = value_width;
                if (const auto* leaf = proxy_leaf(op.signal.id(), offset, value_width)) {
                    // The whole leaf (see the generic decision).
                    inst.d = leaf->slot;
                    inst.offset = 0U;
                    // Sub 2 and 3: sub 0 and 1 of a resolved slot, whose
                    // stores resolve its sources (net_store).
                    inst.sub = static_cast<std::uint8_t>(
                        (slots_[leaf->slot].words != 1U ? 1U : 0U)
                        + (slots_[leaf->slot].resolved ? 2U : 0U));
                    inst.imm_a = slots_[leaf->slot].words;
                    net_store(inst, leaf->slot);
                    inst.op = !blocking
                            && domain == SignalUpdateDomain::systemverilog_nba
                        ? KOp::store_slot_nba : KOp::store_slot;
                    inst.flags = 0U;
                } else if (const auto slot = owned_slot(op.signal.id())) {
                    // Sub 1: a narrow slice of a wide slot; imm_a is the
                    // slot's word count.
                    inst.sub = static_cast<std::uint8_t>(
                        (slots_[*slot].words != 1U ? 1U : 0U)
                        + (slots_[*slot].resolved ? 2U : 0U));
                    inst.imm_a = slots_[*slot].words;
                    net_store(inst, *slot);
                    if (offset > slots_[*slot].width
                        || value_width > slots_[*slot].width - offset
                        || (!slice && value_width != slots_[*slot].width)) {
                        throw reject("write_width");
                    }
                    inst.d = *slot;
                    inst.op = !blocking
                            && domain == SignalUpdateDomain::systemverilog_nba
                        ? KOp::store_slot_nba : KOp::store_slot;
                    inst.flags = slice ? flag_linear : 0U;
                } else {
                    inst.op = KOp::store_host;
                    inst.d = op.signal.id();
                    inst.sub = static_cast<std::uint8_t>(domain);
                    inst.flags = static_cast<std::uint8_t>(
                        (blocking ? flag_blocking : 0U)
                        | (slice ? flag_linear : 0U));
                }
            } else if constexpr (std::is_same_v<T, WriteBlockingDynamicSlice>
                || std::is_same_v<T, WriteUpdateDynamicSlice>) {
                constexpr bool blocking
                    = std::is_same_v<T, WriteBlockingDynamicSlice>;
                const auto slot = owned_slot(op.signal.id());
                if (w(op.selection.index) != 32U) {
                    throw reject("dynamic_write");
                }
                if (!slot) {
                    SignalUpdateDomain domain = SignalUpdateDomain::systemverilog_active;
                    if constexpr (!blocking) {
                        domain = op.domain;
                    }
                    host_dynamic_write(inst, op.signal.id(), op.source, op.selection.index,
                        domain, blocking, op.selection.strict, false, &op.selection,
                        nullptr);
                    return;
                }
                inst.op = KOp::store_slot_dynamic;
                inst.d = *slot;
                inst.x = op.source;
                inst.y = op.selection.index;
                inst.width = w(op.source);
                // The slot's words per plane and width, for native stores
                // (Logic4 slots only).
                inst.imm_a = slots_[*slot].words;
                inst.imm_b = slots_[*slot].planes == 2U && !slots_[*slot].resolved
                    ? slots_[*slot].width : 0U;
                if (slots_[*slot].resolved) {
                    // sub 2: a resolved slot, whose member source takes the
                    // field's codes in generated code (net_store: imm_b the
                    // source count and the member's source); offset its width.
                    inst.sub = 2U;
                    inst.offset = slots_[*slot].width;
                    net_store(inst, *slot);
                } else if (slots_[*slot].planes == 4U) {
                    // A nine-value slot: a write that takes effect at once
                    // stores the codes of the four planes (sub 3, with the
                    // source's 'U' and weak masks), a nonblocking one queues
                    // the masks with the field (as store_slot_part).
                    bool immediate = true;
                    if constexpr (!blocking) {
                        immediate = op.domain != SignalUpdateDomain::systemverilog_nba;
                    }
                    inst.imm_b = slots_[*slot].width;
                    inst.sub = immediate ? 3U : 0U;
                }
                inst.aux = static_cast<std::uint32_t>(body.indices.size());
                body.indices.push_back(op.selection);
                // A strict (VHDL) index is checked; a SystemVerilog write
                // through an unknown or out-of-range index does nothing
                // (IEEE 1800-2023 11.5.1), as in the reference evaluator.
                inst.flags = op.selection.strict ? flag_strict : 0U;
                if constexpr (!blocking) {
                    inst.flags = static_cast<std::uint8_t>(inst.flags
                        | (op.domain == SignalUpdateDomain::systemverilog_nba
                            ? flag_nba : 0U));
                    if (op.domain == SignalUpdateDomain::systemverilog_nba
                        && std::ranges::binary_search(member.piece_continuations, pc)) {
                        inst.flags = static_cast<std::uint8_t>(inst.flags | flag_continues);
                    }
                }
            } else if constexpr (std::is_same_v<T, WriteBlockingDynamicPartSlice>
                || std::is_same_v<T, WriteUpdateDynamicPartSlice>) {
                constexpr bool blocking
                    = std::is_same_v<T, WriteBlockingDynamicPartSlice>;
                const auto slot = owned_slot(op.signal.id());
                if (w(op.selection.base) != 32U
                    || w(op.source) != op.selection.width) {
                    throw reject("dynamic_part_write");
                }
                if (!slot) {
                    SignalUpdateDomain domain = vhdl
                        ? SignalUpdateDomain::generic
                        : SignalUpdateDomain::systemverilog_active;
                    if constexpr (!blocking) {
                        if (!vhdl) {
                            domain = op.domain;
                        }
                    }
                    host_dynamic_write(inst, op.signal.id(), op.source, op.selection.base,
                        domain, blocking, false, true, nullptr, &op.selection);
                    return;
                }
                inst.op = KOp::store_slot_part;
                inst.d = *slot;
                inst.x = op.source;
                inst.y = op.selection.base;
                inst.width = w(op.source);
                // As for store_slot_dynamic: the slot's words per plane and
                // width, for native stores (Logic4 slots only).
                inst.imm_a = slots_[*slot].words;
                inst.imm_b = slots_[*slot].planes == 2U && !slots_[*slot].resolved
                    ? slots_[*slot].width : 0U;
                if (slots_[*slot].resolved) {
                    // sub 2: a resolved slot, whose member source takes the
                    // field's codes in generated code (net_store: imm_b the
                    // source count and the member's source); offset its width.
                    inst.sub = 2U;
                    inst.offset = slots_[*slot].width;
                    net_store(inst, *slot);
                } else if (slots_[*slot].planes == 4U) {
                    // A nine-value slot. A VHDL assignment is applied in the
                    // update phase, as is a nonblocking SystemVerilog one:
                    // the field's width is all the queue form needs. A
                    // shared variable (IEEE 1076-2019 6.4.2.4) and a
                    // SystemVerilog write that takes effect at once store
                    // the codes of the four planes (sub 3).
                    bool immediate = true;
                    if constexpr (!blocking) {
                        immediate = !vhdl
                            && op.domain != SignalUpdateDomain::systemverilog_nba;
                    }
                    inst.imm_b = slots_[*slot].width;
                    inst.sub = immediate ? 3U : 0U;
                }
                inst.aux = static_cast<std::uint32_t>(body.parts.size());
                body.parts.push_back(op.selection);
                if constexpr (!blocking) {
                    inst.flags = vhdl || op.domain == SignalUpdateDomain::systemverilog_nba
                        ? flag_nba : 0U;
                    if (!vhdl && op.domain == SignalUpdateDomain::systemverilog_nba
                        && std::ranges::binary_search(member.piece_continuations, pc)) {
                        inst.flags = static_cast<std::uint8_t>(inst.flags | flag_continues);
                    }
                }
            } else if constexpr (std::is_same_v<T, ReadContainerObject>) {
                if (!emit_dyn(inst, op)) {
                    inst.op = KOp::nop;
                }
            } else if constexpr (std::is_same_v<T, WriteContainerObject>) {
                // A blocking write of a kernel dynamic object
                // (dynamic_containers_reason admitted the member).
                if (emit_dyn(inst, op)) {
                    return;
                }
                // Or a write of a kernel array from a register bound to one
                // of its shape (a continuous or procedural assignment of a
                // whole unpacked array, IEEE 1800-2023 10.3, 10.4, 7.6): its
                // elements copied as CopyContainerRegister's are, a
                // nonblocking one queued (flag_nba).
                if (op.transaction_signal
                    || member_object(member, op.object) >= container_of_object_.size()
                    || container_of_object_[member_object(member, op.object)] == no_container
                    || op.source >= container_of_register.size()
                    || container_of_register[op.source] == no_container) {
                    throw reject(unsupported_operation_reason<T>());
                }
                const auto destination = container_of_object_[member_object(member, op.object)];
                const auto source = container_of_register[op.source];
                if (source == destination) {
                    // The write-back of the object's own binding.
                    inst.op = KOp::nop;
                    return;
                }
                if (!(containers_[destination].type == containers_[source].type)
                    || containers_[destination].count != containers_[source].count) {
                    throw reject("container_copy");
                }
                inst.op = KOp::mem_copy;
                inst.d = destination;
                inst.x = source;
                inst.sub = memory_copy_form(destination, source);
                inst.width = copy_form_width(inst.sub, destination);
                inst.imm_a = inst.sub == 3U
                    ? (bridged_object(destination) ? 1U : 0U) | (bridged_object(source) ? 2U : 0U)
                    : 0U;
                if (op.nonblocking) {
                    // Queue entries for a slot of up to eight words, else
                    // the helper's element pushes.
                    inst.flags = flag_nba;
                    if (!((inst.sub == 2U && inst.width <= 512U)
                            || (inst.sub == 3U && (inst.imm_a & 1U) != 0U))) {
                        inst.sub = 0U;
                        inst.width = 0U;
                        inst.imm_a = 0U;
                    }
                }
            } else if constexpr (std::is_same_v<T, ContainerSize>
                || std::is_same_v<T, ResizeContainer>
                || std::is_same_v<T, DeleteContainer>
                || std::is_same_v<T, PushContainer>
                || std::is_same_v<T, PopContainer>
                || std::is_same_v<T, ContainerExists>
                || std::is_same_v<T, TraverseContainer>
                || std::is_same_v<T, CompareContainers>
                || std::is_same_v<T, ConditionalContainerSelect>
                || std::is_same_v<T, ContainerReduction>
                || std::is_same_v<T, OrderContainer>
                || std::is_same_v<T, LocateContainer>
                || std::is_same_v<T, ContainerBitstream>
                || std::is_same_v<T, ContainerAggregateRead>
                || std::is_same_v<T, ContainerAggregateWrite>
                || std::is_same_v<T, ContainerElementRead>
                || std::is_same_v<T, ContainerElementWrite>) {
                // Only a kernel queue, dynamic array or associative array
                // (IEEE 1800-2023 7.5, 7.8 - 7.10), or a flat aggregate's
                // member (7.2; dynamic_containers_reason admitted the
                // member).
                if (!emit_dyn(inst, op)) {
                    throw reject(unsupported_operation_reason<T>());
                }
            } else if constexpr (std::is_same_v<T, ContainerRead>) {
                if (emit_dyn(inst, op)) {
                    return;
                }
                if (op.source >= container_of_register.size()
                    || container_of_register[op.source] == no_container
                    || op.string_index) {
                    throw reject("container_read");
                }
                const auto container = container_of_register[op.source];
                // Elements of more than 64 bits are the wide lowering's
                // (mem_read sub 1); the destination of this one is narrow.
                if (containers_[container].type.element_width > 64U
                    || containers_[container].type.associative
                    || !containers_[container].type.fixed) {
                    throw reject("container_shape");
                }
                inst.op = KOp::mem_read;
                inst.d = narrow(op.destination);
                inst.x = container;
                inst.y = narrow(op.index);
                inst.width = w(op.index);
                inst.flags = op.linear_index ? flag_linear : 0U;
                inst.imm_b = containers_[container].element_planes == 4U
                    ? static_kernel_detail::mem_nine_valued : 0U;
            } else if constexpr (std::is_same_v<T, ContainerWrite>) {
                if (emit_dyn(inst, op)) {
                    return;
                }
                // A blocking element write of a private array, or of the
                // arena object a register aliases (Member::object_aliases).
                if (op.target >= container_of_register.size()
                    || container_of_register[op.target] == no_container
                    || (containers_[container_of_register[op.target]].object
                            != no_container_object
                        && !member.object_alias(op.target))
                    || op.string_index) {
                    throw reject("container_write");
                }
                inst.op = KOp::mem_write;
                inst.d = container_of_register[op.target];
                inst.x = narrow(op.source);
                inst.y = narrow(op.index);
                inst.width = w(op.source);
                inst.offset = w(op.index);
                inst.flags = static_cast<std::uint8_t>(
                    (op.linear_index ? flag_linear : 0U)
                    | (op.signed_index ? flag_signed : 0U));
                inst.imm_b = containers_[inst.d].element_planes == 4U
                    ? static_kernel_detail::mem_nine_valued : 0U;
            } else if constexpr (std::is_same_v<T, CopyContainerRegister>) {
                if (shaped_kernel_register(op.destination)
                    || shaped_kernel_register(op.source)) {
                    // Both rank-1 VHDL arrays on bit planes (REPLAN R7 S1;
                    // plan_reference_containers keeps a copy between two
                    // formats reference-format).
                    if (!shaped_kernel_register(op.destination)
                        || !shaped_kernel_register(op.source)) {
                        throw reject("shaped_copy");
                    }
                    inst.op = KOp::shaped;
                    inst.sub = static_kernel_detail::shaped_copy;
                    inst.x = pc;
                    inst.y = 0U;
                    inst.aux = container_of_register[op.destination];
                    inst.z = container_of_register[op.source];
                    inst.flags = static_kernel_detail::shaped_inline;
                    return;
                }
                if (emit_dyn(inst, op)) {
                    return;
                }
                // Arrays of one shape (either may be a design memory, as the
                // planner admitted); the runtime copies the elements.
                if (op.destination >= container_of_register.size()
                    || op.source >= container_of_register.size()) {
                    throw reject("container_copy");
                }
                const auto destination = container_of_register[op.destination];
                const auto source = container_of_register[op.source];
                if (destination == no_container || source == no_container
                    || !(containers_[destination].type
                        == containers_[source].type)
                    || containers_[destination].count != containers_[source].count) {
                    throw reject("container_copy");
                }
                inst.op = KOp::mem_copy;
                inst.d = destination;
                inst.x = source;
                inst.sub = memory_copy_form(destination, source);
                inst.width = copy_form_width(inst.sub, destination);
                inst.imm_a = inst.sub == 3U
                    ? (bridged_object(destination) ? 1U : 0U) | (bridged_object(source) ? 2U : 0U)
                    : 0U;
            } else if constexpr (std::is_same_v<T, WriteContainerObjectElement>) {
                if (emit_dyn(inst, op)) {
                    return;
                }
                if (op.object >= container_of_object_.size()
                    || container_of_object_[op.object] == no_container
                    || op.transaction_signal || !op.levels.empty()) {
                    throw reject("container_write");
                }
                inst.op = KOp::mem_write;
                inst.d = container_of_object_[op.object];
                inst.x = narrow(op.source);
                inst.y = narrow(op.index);
                inst.width = w(op.source);
                inst.offset = w(op.index);
                inst.flags = static_cast<std::uint8_t>(
                    (op.nonblocking ? flag_nba : 0U)
                    | (op.linear_index ? flag_linear : 0U)
                    | (op.signed_index ? flag_signed : 0U));
                if (containers_[inst.d].element_planes == 4U) {
                    // A nine-valued element with its masks: a whole-element
                    // write (a part write's masks are not carried).
                    if (op.dynamic_part) {
                        throw reject("container_write_nine_part");
                    }
                    inst.imm_b = static_kernel_detail::mem_nine_valued;
                }
                if (op.dynamic_part) {
                    inst.z = narrow(op.dynamic_part->base);
                    inst.aux = static_cast<std::uint32_t>(body.parts.size())
                        + 1U;
                    body.parts.push_back(*op.dynamic_part);
                    // The element's width, for generated code's in-place
                    // part write (emit_mem_write_part).
                    inst.imm_a = containers_[inst.d].type.element_width;
                }
            } else if constexpr (std::is_same_v<T, SystemVerilogMath>) {
                // $time, $stime and $realtime (IEEE 1800-2023 20.3; the
                // classification above leaves no other form here): the
                // kernel's time in the unit's ticks, rounded to the nearest
                // unit, or as a real (sub 2), from the SVA table's time (aux 4;
                // sub 0 $time, 1 $stime).
                const auto ticks = time_query_ticks(op);
                if (!ticks) {
                    throw reject("operation");
                }
                inst.op = KOp::sva_sampled_load;
                mark_sva_table(false);
                inst.d = narrow(op.destination);
                inst.aux = 4U;
                inst.sub = op.function == SystemVerilogMathFunction::Stime ? 1U
                    : op.function == SystemVerilogMathFunction::Realtime   ? 2U
                                                                           : 0U;
                inst.width = op.function == SystemVerilogMathFunction::Stime ? 32U : 64U;
                inst.imm_a = *ticks;
            } else if constexpr (std::is_same_v<T, HostRequest>) {
                // Only an outcome or pending report reaches here (the
                // classification above sends the others to the helper).
                if (sva_registration(op)) {
                    inst.op = KOp::nop;
                } else if (!sva_report_request(op)) {
                    throw reject("operation");
                } else {
                    emit_sva_report(inst, pc);
                }
            } else if constexpr (std::is_same_v<T, SvaOperation>) {
                if (op.kind == SvaKind::control) {
                    // An assertion control read (IEEE 1800-2023 20.11): an
                    // inline load of the control word of site x of the
                    // member's process (StaticKernelSvaTable::controls).
                    inst.op = KOp::sva_sampled_load;
                    mark_sva_table(false);
                    inst.d = narrow(op.result);
                    inst.width = 32U;
                    inst.aux = 8U;
                    inst.x = op.site;
                    return;
                }
                // A concurrent assertion's clock tick or outcome pop (IEEE
                // 1800-2023 16.14; task #186): x the operation, y the
                // register base (fused bodies add theirs), aux the
                // directive's entry in the member's block table.
                if (op.kind == SvaKind::request || op.kind == SvaKind::local
                    || op.kind == SvaKind::answer || op.kind == SvaKind::call) {
                    // A local-variable request of the directive's last tick
                    // (IEEE 1800-2023 16.10): the tick's entry with sub 1
                    // (request), 2 (local) or 3 (answer) reads and writes
                    // the request's memo entry (StaticKernel::
                    // execute_sva_memo).
                    inst.op = KOp::sva_tick;
                    mark_sva_table(false);
                    inst.sub = op.kind == SvaKind::request ? 1U
                        : op.kind == SvaKind::local        ? 2U
                        : op.kind == SvaKind::answer       ? 3U
                                                           : 4U;
                    inst.d = op.result;
                    inst.width = op.kind == SvaKind::local ? width[op.result] : 32U;
                    inst.x = pc;
                    inst.y = 0U;
                    inst.aux = sva_site_ordinal(op.site);
                    if (op.kind != SvaKind::call) {
                        (void)narrow(op.start);
                    }
                    if (op.kind == SvaKind::answer && !chunked(op.guards)) {
                        (void)narrow(op.guards);
                    }
                    // The operations are generated code over the block's
                    // memo and calls regions with the plan's local
                    // constants (z the plan's index plus one; imm_a the
                    // request and answer registers, imm_b guard_count).
                    static const bool requests_native = [] {
                        const char* text = std::getenv("FSIM_KERNEL_SVA_NATIVE");
                        return text == nullptr || std::string_view { text } != "0";
                    }();
                    if (requests_native) {
                        if (auto locals = sva_native_requests(member.operations(), op.site)) {
                            const auto found = std::ranges::find(body.sva_plans, *locals);
                            if (found == body.sva_plans.end()) {
                                body.sva_plans.push_back(std::move(*locals));
                                inst.z = static_cast<std::uint32_t>(body.sva_plans.size());
                            } else {
                                inst.z = static_cast<std::uint32_t>(
                                    found - body.sva_plans.begin()) + 1U;
                            }
                            inst.imm_a = static_cast<std::uint64_t>(op.start)
                                | (static_cast<std::uint64_t>(op.guards) << 32U);
                            inst.imm_b = op.guard_count;
                        }
                    }
                    return;
                }
                inst.op = op.kind == SvaKind::tick ? KOp::sva_tick : KOp::sva_outcome;
                mark_sva_table(false);
                inst.d = narrow(op.result);
                inst.width = 32U;
                inst.x = pc;
                inst.y = 0U;
                inst.aux = sva_site_ordinal(op.site);
                if (op.kind == SvaKind::tick) {
                    (void)narrow(op.start);
                    (void)narrow(op.disabled);
                    if (op.guard_count != 0U && !chunked(op.guards)) {
                        (void)narrow(op.guards);
                    }
                    // A plan of a supported shape gets its attempt automaton
                    // as generated code (z the plan's index plus one; the
                    // operands' registers relative to y); the others call
                    // the host monitor (FSIM_KERNEL_SVA_NATIVE=0: all).
                    static const bool native_enabled = [] {
                        const char* text = std::getenv("FSIM_KERNEL_SVA_NATIVE");
                        return text == nullptr || std::string_view { text } != "0";
                    }();
                    std::string reason = "disabled";
                    std::optional<SvaNativePlan> native;
                    if (native_enabled) {
                        native = sva_native_plan(op, reason);
                    }
                    if (native) {
                        body.sva_plans.push_back(std::move(*native));
                        inst.z = static_cast<std::uint32_t>(body.sva_plans.size());
                        inst.imm_a = static_cast<std::uint64_t>(op.guards)
                            | (static_cast<std::uint64_t>(op.start) << 32U);
                        inst.imm_b = static_cast<std::uint64_t>(op.disabled)
                            | (static_cast<std::uint64_t>(op.guard_count) << 32U);
                    } else if (profile_) {
                        const std::scoped_lock shared { compile_shared_ };
                        ++profile_generic_ops_["sva_tick_host:" + reason];
                    }
                }
            } else {
                throw reject(unsupported_operation_reason<T>());
            }
        }, member.operations()[pc]);
        body.code.push_back(inst);
    }
    // Every register an instruction reads must have a known narrow width.
    for (const auto& inst : body.code) {
        const auto check = [&](const std::uint32_t reg) { (void)narrow(reg); };
        switch (inst.op) {
        case KOp::binary:
            check(inst.x);
            check(inst.y);
            break;
        case KOp::conditional:
            check(inst.x);
            check(inst.y);
            check(inst.z);
            break;
        case KOp::dynamic_extract:
        case KOp::dynamic_part_select:
            check(inst.y);
            break;
        case KOp::dynamic_insert:
        case KOp::dynamic_part_insert:
            check(inst.z);
            break;
        case KOp::wide_part_insert:
            if (inst.sub == 0U) {
                check(inst.y);
            }
            check(inst.z);
            break;
        case KOp::branch:
            if (inst.sub != 2U) {
                check(inst.x);
            }
            break;
        case KOp::store_slot:
        case KOp::store_slot_nba:
        case KOp::store_host:
            check(inst.x);
            break;
        case KOp::store_slot_dynamic:
        case KOp::store_slot_part:
            check(inst.x);
            check(inst.y);
            break;
        case KOp::store_vhdl:
            // A wide nine-value constant stored to a resolved slot (sub 2,
            // wide_constants) names its chunked register, which the store
            // does not read: the codes are at imm_a.
            if (inst.sub != 2U || inst.width <= 64U) {
                check(inst.x);
            }
            if (inst.sub == 1U || inst.sub == 3U) {
                check(inst.y);
            }
            break;
        case KOp::integer_binary:
            check(inst.x);
            check(inst.y);
            break;
        case KOp::integer_unary:
        case KOp::integer_check:
        case KOp::assert_check:
            check(inst.x);
            break;
        case KOp::call:
        case KOp::ret:
            if ((inst.flags & flag_linear) == 0U) {
                check(inst.x);
            }
            break;
        default:
            break;
        }
    }
    if (behavioral) {
        // A thread starts at operation 0, resumes after each suspension, and
        // fork children start at their branches.
        body.entry = 0U;
        body.resume_entries.push_back(0U);
        for (std::uint32_t pc = 0U; pc < end; ++pc) {
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, Fork>) {
                    body.resume_entries.insert(body.resume_entries.end(),
                        op.branches.begin(), op.branches.end());
                }
                if constexpr (std::is_same_v<T, DisableBlock>) {
                    // A disabled block's threads resume at its end (a block
                    // named by hierarchical name: its block_exit below).
                    if (op.scopes.empty()) {
                        body.resume_entries.push_back(op.end);
                    }
                }
                if constexpr (behavioral_suspension<T>
                    || std::is_same_v<T, WaitSensitivity>) {
                    body.resume_entries.push_back(pc + 1U);
                }
                if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                    // The thread goes on after a program that may suspend
                    // it (a boundary, invoke_boundary).
                    if (subprogram_suspends(op.callee)) {
                        body.resume_entries.push_back(pc + 1U);
                    }
                }
                if constexpr (std::is_same_v<T, DebugPoint>) {
                    if (debug_points_ && debug_point_executable(op.kind)) {
                        body.resume_entries.push_back(pc + 1U);
                    }
                    // A disable naming this block by hierarchical name, in
                    // any member, resumes its threads at the block's end
                    // (disable_named_scope).
                    if (named_disable_ && op.kind == DebugPointKind::block_exit) {
                        body.resume_entries.push_back(pc);
                    }
                }
            }, member.operations()[pc]);
        }
        // A VHDL process thread's loop headers (backward jump and branch
        // targets) are entries too: a run that started on bytecode goes on
        // in the native code that became ready meanwhile at the next one
        // (loop entry, execute_body). Not a program's: measured 12-16, the
        // entries cost nothing in the micro probes' processes but made the
        // UVVM scoreboard's method programs 0.8 s slower in every run (an
        // entry's registers cannot stay native locals).
        // Nor a process body over 4096 operations (the native chunk size,
        // FSIM_STATIC_KERNEL_LOOP_ENTRY_MAX): measured 12-16, the
        // scoreboard's main process (~104 K instructions) ran 0.5 s slower
        // in every run with entries at its loop headers, the same as without
        // them at this bound.
        static const std::uint32_t loop_entry_max = [] {
            const char* text = std::getenv("FSIM_STATIC_KERNEL_LOOP_ENTRY_MAX");
            return text != nullptr ? static_cast<std::uint32_t>(std::strtoul(text, nullptr, 10))
                                   : 4096U;
        }();
        if (vhdl && member.subprogram == no_slot && end <= loop_entry_max) {
            for (std::uint32_t pc = 0U; pc < end; ++pc) {
                if (const auto* jump = operation_get_if<Jump>(&member.operations()[pc])) {
                    if (jump->target <= pc) { body.resume_entries.push_back(jump->target); }
                } else if (const auto* branch = operation_get_if<Branch>(&member.operations()[pc])) {
                    if (branch->when_true <= pc) { body.resume_entries.push_back(branch->when_true); }
                    if (branch->when_false <= pc) { body.resume_entries.push_back(branch->when_false); }
                }
            }
        }
        std::ranges::sort(body.resume_entries);
        body.resume_entries.erase(std::unique(body.resume_entries.begin(),
                                      body.resume_entries.end()),
            body.resume_entries.end());
        std::erase_if(body.resume_entries,
            [&](const std::uint32_t entry) { return entry >= end; });
        std::ranges::sort(body.return_targets);
        body.return_targets.erase(std::unique(body.return_targets.begin(),
                                      body.return_targets.end()),
            body.return_targets.end());
    }
    if (!vhdl && !member.register_kinds.empty()) {
        track_unknowns(body, member_index);
    }
    if (vhdl && behavioral) {
        // A protected method's private variables written back and reloaded
        // around a call that cannot reach them (H2(c) part 2).
        elide_container_round_trips(member_index, body);
        window_wide_reads(member_index, body);
        // Entry and resume points are the thread's (above); the 'U' and weak
        // tracking is the VHDL member's.
        track_unknowns(body, member_index);
        // A program copy specialized on constant arguments (R7 S7) starts
        // with what its in copies wrote: those registers an operation reads
        // are checked before two-state code runs; the others' marks, and
        // those left from an earlier activation in registers no in copy
        // writes, are cleared (run_behavioral_code, registers_known).
        note_program_copy_reads(member, body);
        std::ranges::sort(body.return_targets);
        body.return_targets.erase(std::unique(body.return_targets.begin(),
                                      body.return_targets.end()),
            body.return_targets.end());
    } else if (vhdl) {
        if (native_prologue(member) && member.prologue_end != member.body_begin
            && member.prologue_end < body.code.size()) {
            // The first run leaves the prologue for the specialized body.
            KInst jump;
            jump.op = KOp::jump;
            jump.d = member.body_begin;
            body.code[member.prologue_end] = jump;
        }
        track_unknowns(body, member_index);
        body.entry = member.body_begin;
        body.live_at_entry = std::move(live_at_entry);
        std::ranges::sort(body.return_targets);
        body.return_targets.erase(std::unique(body.return_targets.begin(),
                                      body.return_targets.end()),
            body.return_targets.end());
    }
    if (vhdl && member.subprogram == no_slot) {
        // The instructions that store a variable (a debug local of the
        // program the debug interface names it by, debug_local_target):
        // they report the store while a hook names one of the member's
        // variables (IEEE 1076-2019 22.5.2, 21.3.2.2). A shared subprogram
        // program's member has no debug locals of its own.
        const auto* const original = debug_program(member.process);
        const auto program = original != nullptr
            ? ProcessProgramView { *original }
            : impl_.processes.program_view(member.process);
        std::vector<std::uint8_t> variable(register_count, 0U);
        bool any = false;
        for (const auto& local : program.debug_locals()) {
            if (local.register_id < register_count) {
                variable[local.register_id] = 1U;
                any = true;
            }
        }
        if (any) {
            std::vector<WrittenRegister> written;
            body.variable_stores.assign(body.code.size(), no_variable_store);
            const auto operations = member.operations().size();
            for (std::uint32_t at = 0U; at < body.code.size(); ++at) {
                const auto pc = begin + at;
                if (pc >= operations || body.code[at].op == KOp::nop) {
                    continue;
                }
                operation_written_registers(member.operations()[pc], written);
                for (const auto& write : written) {
                    if (write.reg < register_count && variable[write.reg] != 0U) {
                        body.variable_stores[at] = write.reg;
                        break;
                    }
                }
            }
        }
    }
    // The instructions that begin a statement: the program's debug points
    // (every statement has one; a kernel without the debug plan runs them as
    // no-ops). While an observer watches a signal the writes of the
    // statements before reach the host there (CompiledBody::statement_starts),
    // as at a debug point of a debugger plan (debug_point). Only a statement
    // that may follow a store needs it: one whose code-order predecessor
    // stores a signal or calls, or that control flow enters by a jump (the
    // jump's statement may have stored). A body without a store has none.
    if (!vhdl) {
        // The writes of kernel dynamic objects (container_publishes).
        const auto& operations = member.operations();
        const auto size = static_cast<std::uint32_t>(std::min<std::size_t>(
            body.code.size(),
            operations.size() > begin ? operations.size() - begin : 0U));
        for (std::uint32_t at = 0U; at < size; ++at) {
            std::optional<ContainerObjectId> object;
            if (const auto* write
                = operation_get_if<WriteContainerObject>(&operations[begin + at])) {
                object = member_object(member, write->object);
            } else if (const auto* element = operation_get_if<WriteContainerObjectElement>(
                           &operations[begin + at])) {
                object = element->object;
            }
            if (!object || *object >= container_of_object_.size()
                || container_of_object_[*object] == no_container
                || containers_[container_of_object_[*object]].storage
                    != StaticKernelContainerStorage::dynamic) {
                continue;
            }
            if (body.container_publishes.empty()) {
                body.container_publishes.assign(body.code.size(), no_variable_store);
            }
            body.container_publishes[at] = container_of_object_[*object];
        }
    }
    if (!vhdl) {
        const auto& operations = member.operations();
        const auto size = static_cast<std::uint32_t>(std::min<std::size_t>(
            body.code.size(),
            operations.size() > begin ? operations.size() - begin : 0U));
        std::vector<std::uint8_t> stores(size, 0U);
        std::vector<std::uint8_t> entered(size, 0U);
        const auto enter = [&](const InstructionIndex target) {
            if (target >= begin && target - begin < size) {
                entered[target - begin] = 1U;
            }
        };
        bool any_store = false;
        for (std::uint32_t at = 0U; at < size; ++at) {
            visit_operation([&](const auto& op) {
                using T = std::decay_t<decltype(op)>;
                if constexpr (std::is_same_v<T, Branch>) {
                    enter(op.when_true);
                    enter(op.when_false);
                } else if constexpr (std::is_same_v<T, Jump>) {
                    enter(op.target);
                } else if constexpr (std::is_same_v<T, Call>) {
                    enter(op.target);
                    enter(op.return_target);
                    stores[at] = 1U;
                } else if constexpr (std::is_same_v<T, Fork>) {
                    for (const auto branch : op.branches) {
                        enter(branch);
                    }
                } else if constexpr (requires { op.signal; }) {
                    if constexpr (::fsim::runtime::simir::is_signal_field_v<std::decay_t<decltype(op.signal)>>
                        && !std::is_same_v<T, ReadSignal>) {
                        stores[at] = 1U;
                    }
                }
            }, operations[begin + at]);
            any_store = any_store || stores[at] != 0U;
        }
        if (any_store) {
            std::vector<std::uint8_t> starts(body.code.size(), 0U);
            bool any = false;
            bool after_store = false;
            for (std::uint32_t at = 0U; at < size; ++at) {
                if (member.statement_start(begin + at)) {
                    if (after_store || entered[at] != 0U) {
                        starts[at] = 1U;
                        any = true;
                    }
                    after_store = false;
                }
                after_store = after_store || stores[at] != 0U
                    || entered[at] != 0U;
            }
            if (any) {
                body.statement_starts = std::move(starts);
            }
        }
    }
    // Storage of the chunked wide registers, after every other register
    // and the 'U' shadows: chunks, then a Logic9 register's 'U' masks.
    // Instructions named them by register until now.
    {
        std::vector<std::uint32_t> storage(register_count, 0U);
        bool any = false;
        for (RegisterId reg = 0U; reg < register_count; ++reg) {
            if (!chunked(reg)) {
                continue;
            }
            const auto chunks = wide_chunks(width[reg]);
            const auto base = static_cast<std::uint32_t>(body.registers.size());
            const auto count = has_unknowns(reg) ? 2U * chunks : chunks;
            storage[reg] = base;
            body.registers.resize(base + count, Word { });
            body.register_widths.resize(base + count, 0U);
            any = true;
        }
        if (any) {
            // A never-suspending VHDL program's wide formals of mode in and
            // inout: an alias slot each (CompiledBody::alias_slots).
            if (member.vhdl && member.subprogram != no_slot
                && member.subprogram < subprogram_suspends_.size()
                && subprogram_suspends_[member.subprogram] == 0U
                && member.subprogram < subprogram_interface_widths_.size()) {
                const auto& outs = program_out_registers(member.subprogram);
                std::vector<RegisterId> formals;
                for (const auto& [reg, formal_width] : subprogram_interface_widths_[member.subprogram]) {
                    if (reg < register_count && storage[reg] != 0U
                        && std::ranges::find(formals, reg) == formals.end()) {
                        formals.push_back(reg);
                    }
                }
                std::ranges::sort(formals);
                for (const auto reg : formals) {
                    const auto chunks = wide_chunks(width[reg]);
                    const auto slot = static_cast<std::uint32_t>(body.registers.size());
                    body.registers.resize(slot + 1U, Word { });
                    body.register_widths.resize(slot + 1U, 0U);
                    body.alias_slots.push_back({ storage[reg],
                        has_unknowns(reg) ? 2U * chunks : chunks, slot,
                        std::ranges::find(outs, reg) != outs.end() ? 1U : 0U });
                }
            }
            body.wide_base.assign(body.registers.size(), 0U);
            for (RegisterId reg = 0U; reg < register_count; ++reg) {
                if (storage[reg] != 0U) {
                    body.wide_base[reg] = storage[reg]
                        | (has_unknowns(reg) ? wide_unknown_flag : 0U);
                }
            }
            const auto place = [&](std::uint32_t& field) {
                if (field >= register_count || storage[field] == 0U) {
                    throw reject("wide_storage");
                }
                field = storage[field];
            };
            for (auto& inst : body.code) {
                switch (inst.op) {
                case KOp::wide_load:
                case KOp::wide_const:
                case KOp::wide_concat:
                    place(inst.d);
                    break;
                case KOp::wide_copy:
                    place(inst.d);
                    place(inst.x);
                    break;
                case KOp::wide_part_insert:
                    place(inst.d);
                    place(inst.x);
                    if (inst.sub == 1U) {
                        place(inst.y);
                    }
                    break;
                case KOp::wide_store:
                    place(inst.x);
                    break;
                case KOp::wide_alu:
                    // Only the wide operands name chunked registers.
                    if ((inst.aux & (wide_alu_wide << 0U)) != 0U) {
                        place(inst.d);
                    }
                    if ((inst.aux & (wide_alu_wide << 1U)) != 0U) {
                        place(inst.x);
                    }
                    if ((inst.aux & (wide_alu_wide << 2U)) != 0U) {
                        place(inst.y);
                    }
                    if ((inst.aux & (wide_alu_wide << 3U)) != 0U) {
                        place(inst.z);
                    }
                    break;
                case KOp::extract:
                case KOp::dynamic_extract:
                case KOp::dynamic_part_select:
                    if (inst.sub == 3U) {
                        place(inst.x);
                    }
                    break;
                case KOp::mem_read:
                    // An element of more than 64 bits is the chunks of d, as
                    // is a wide part read in place.
                    if (inst.sub == 1U
                        || (inst.sub == 2U
                            && (inst.imm_b & static_kernel_detail::mem_part_wide_destination)
                                != 0U)) {
                        place(inst.d);
                    }
                    break;
                case KOp::mem_write:
                    // (Sub 2 of a wide source: an in-place part write of a
                    // record, elide_container_round_trips.)
                    if (inst.sub == 1U || (inst.sub == 2U && inst.width > 64U)) {
                        place(inst.x);
                    }
                    break;
                case KOp::coverage:
                    if ((inst.sub & coverage_wide) != 0U) {
                        place(inst.x);
                        place(inst.y);
                    }
                    break;
                case KOp::str:
                    if (static_cast<StrOp>(inst.sub) == StrOp::format
                        && (inst.flags & str_format_wide) != 0U) {
                        place(inst.x);
                    }
                    break;
                case KOp::dyn:
                    // The wide layout's value operand (dyn_wide_operand; imm_b
                    // carries other data for the other layouts).
                    if ((inst.imm_a & static_kernel_detail::dyn_layout_wide) != 0U
                        && (inst.imm_b & static_kernel_detail::dyn_wide_operand) != 0U) {
                        if (static_cast<DynOp>(inst.sub) == DynOp::assoc_read) {
                            place(inst.d);
                        } else {
                            place(inst.x);
                        }
                    }
                    break;
                default:
                    break;
                }
            }
            for (auto& operand : body.concat) {
                if (operand.width > 64U) {
                    place(operand.reg);
                }
            }
        }
    }
    // The register-file items of each frame operation, now that the wide
    // storage and the 'U' shadows have their indices: a narrow register and
    // its shadow word, or a wide register's chunks and masks. A frame holds
    // a header pair (the identity) and the pairs of every listed register;
    // a pop lists the ones its call does not keep.
    // Identities whose frames hold a register as a reference value: their
    // runtime's part saves it (frame_storage).
    std::set<std::uint32_t> wide_frames;
    for (auto& save : body.frame_saves) {
        save.item_begin = static_cast<std::uint32_t>(body.frame_items.size());
        save.wide_begin = static_cast<std::uint32_t>(body.frame_wide.size());
        std::uint32_t offset = 0U;
        for (auto at = save.register_begin; at < save.register_end; ++at) {
            const auto id = body.frame_registers[at] & 0x7fffffffU;
            const bool keep = (body.frame_registers[at] & 0x80000000U) != 0U;
            if (width[id] == 0U) {
                continue;
            }
            const auto add = [&](const std::uint32_t index, const std::uint32_t count) {
                if (!keep) {
                    body.frame_items.push_back({ index, count, offset });
                }
                offset += count;
            };
            if (id < body.wide_base.size() && body.wide_base[id] != 0U) {
                const auto chunks = wide_chunks(width[id]);
                add(body.wide_base[id] & ~wide_unknown_flag,
                    (body.wide_base[id] & wide_unknown_flag) != 0U ? 2U * chunks
                                                                    : chunks);
            } else if (width[id] > 64U) {
                body.frame_wide.push_back(id | (keep ? 0x80000000U : 0U));
                wide_frames.insert(save.identity);
            } else {
                add(id, 1U);
                if (body.shadow_base != 0U && id < body.tracked.size()
                    && body.tracked[id] != 0U) {
                    add(body.shadow_base + id, 1U);
                }
            }
        }
        save.item_end = static_cast<std::uint32_t>(body.frame_items.size());
        save.wide_end = static_cast<std::uint32_t>(body.frame_wide.size());
        save.pairs = 1U + offset;
    }
    // Their pushes and pops (every one of an identity lists the same
    // registers) run the runtime's part (sub 1, y the operation).
    if (!wide_frames.empty()) {
        // The runtime's part is a behavioral thread's (storage_frames).
        if (!behavioral) {
            throw reject("recursive_frame_storage");
        }
        for (auto& inst : body.code) {
            if ((inst.op == KOp::frame_push || inst.op == KOp::frame_pop)
                && inst.aux < body.frame_saves.size()
                && wide_frames.contains(body.frame_saves[inst.aux].identity)) {
                inst.sub = 1U;
                inst.y = body.frame_saves[inst.aux].pc;
            }
        }
    }
    // A shared program's polymorphic interface register is a reference value
    // in wide_registers, which run_activation stores each invocation's copy
    // into even when no operation of the body reads it (only its shape, as
    // `"+"(l, r)'length`: gate BF P1).
    if (!has_wide) {
        has_wide = std::ranges::any_of(width,
            [&](const std::uint32_t value) { return value == polymorphic; });
    }
    if (has_wide) {
        body.wide_registers.assign(register_count, PackedLogic4 { });
    }
    // Generated code calls each generic instruction's operation helper by
    // the operation's ordinal.
    for (auto& inst : body.code) {
        if (inst.op == KOp::generic && inst.x < member.operations().size()) {
            inst.sub = static_cast<std::uint8_t>(
                operation_kind_ordinal(member.operations()[inst.x]));
        }
    }
    if (family_generic_) {
        family_widths_ = width;
        family_in_place_.assign(register_count, 0U);
        for (RegisterId reg = 0U; reg < register_count; ++reg) {
            family_in_place_[reg] = field_family[reg] != no_slot ? 1U : 0U;
        }
    }
    return body;
}

bool Interpreter::Impl::StaticKernel::design_may_hold_weak()
{
    if (weak_possible_) {
        return *weak_possible_;
    }
    // Every way a weak element ('H', 'L', 'W', '-') can arise in a design
    // (the owner's rule: found at plan time, never at run time; a false
    // positive costs speed, a false negative is a bug):
    //  - a client other than the design writes values: a foreign library
    //    (VPI, VHPI, PLI, DPI), a Tcl session, the debugger (weak_sources_);
    //  - a constant: a LoadConstant of any process of the design (host
    //    processes and compact constant drivers such as `sda <= 'H'`
    //    included), the initial value of any signal or container element,
    //    the value of any driver, a pull or weak driver strength (which a
    //    VHDL reader sees as 'H', 'L' or 'W'), a Logic9 slot of the kernel;
    //  - a value made from data at run time: 'VAL, 'VALUE (and every
    //    conversion of an integer, character or string to a std_ulogic
    //    value) reach SimIR as an Extract of a non-Logic9 register into a
    //    Logic9 one, or as an operation outside those that only derive their
    //    result from Logic9 inputs; any process with such an operation
    //    writing a Logic9 register, and any file read (TEXTIO read, READ of
    //    a file of std_ulogic) counts. 'SUCC, 'PRED, 'LEFTOF and 'RIGHTOF
    //    are IntegerUnary/IntegerBinary on the ordinal followed by that
    //    Extract.
    // Resolution, the logic operators, TO_X01 and TO_UX01 (outputs 0, 1, X,
    // U), copies, selects and shifts only derive weak elements from weak
    // inputs, which are one of these sources. So do the operations on VHDL
    // arrays with run-time index ranges (VhdlShaped): their elements come
    // from registers, container values and other arrays, and their
    // IEEE.NUMERIC_STD functions output 0, 1 or X from integer operands
    // (TO_01's XMAP is itself a Logic9 operand).
    bool weak = weak_sources_;
    // Kernel-plan trace: the first source found.
    std::string reason = weak ? "a foreign, Tcl or debugger client" : "";
    const auto noted = [&](const auto& describe) {
        if (weak && reason.empty()) {
            reason = describe();
        }
    };
    for (const auto& slot : slots_) {
        const auto rows = slot.planes == 4U ? 4U : 0U;
        for (std::uint32_t word = 0U; word < slot.words && !weak && rows != 0U;
             ++word) {
            const auto* planes = arena_.data() + slot.offset;
            const auto p0 = planes[word];
            const auto p1 = planes[slot.words + word];
            const auto p2 = planes[2U * slot.words + word];
            const auto p3 = planes[3U * slot.words + word];
            weak = (p3 | (p2 & (p1 | p0))) != 0U;
        }
        noted([&] { return std::string { "a Logic9 slot's value" }; });
    }
    const auto signal_count = impl_.signals.size();
    for (std::size_t id = 0U; id < signal_count && !weak; ++id) {
        const auto signal = static_cast<SignalId>(id);
        weak = has_weak_codes(impl_.get_signal(signal).initial_value);
        if (!weak && id < impl_.driver_values.size()) {
            impl_.driver_values[id].for_each_in_process_order(
                [&](const DriverRecord& record) {
                    weak = weak || has_weak_codes(record.value)
                        || record.strength.zero != StrengthRank::strong
                        || record.strength.one != StrengthRank::strong;
                });
        }
        noted([&] {
            return "signal " + std::to_string(id)
                + "'s initial value, a driver's value or strength";
        });
    }
    const auto container_weak = [](const auto& self, const ContainerValue& value) -> bool {
        return std::ranges::any_of(value.elements,
                   [](const PackedLogic4& element) { return has_weak_codes(element); })
            || std::ranges::any_of(value.nested_elements,
                [&](const ContainerValue& nested) { return self(self, nested); });
    };
    for (std::size_t id = 0U; id < impl_.container_objects.size() && !weak; ++id) {
        weak = container_weak(container_weak, impl_.container_objects[id].initial_value);
        noted([&] { return "container object " + std::to_string(id) + "'s initial value"; });
    }
    std::vector<RegisterId> reads;
    std::optional<RegisterId> written;
    // The registers a program loads constants with weak elements into, and
    // the first such constant (kernel-plan trace).
    std::vector<RegisterId> weak_constants;
    std::string weak_constant;
    // One operation of a program whose Logic9 registers are those `logic9`
    // names.
    const auto scan_operation = [&](const Operation& operation, const auto& logic9) {
        visit_operation([&](const auto& o) {
            using T = std::decay_t<decltype(o)>;
            if constexpr (std::is_same_v<T, LoadConstant>) {
                if (has_weak_codes(o.value)) {
                    if (weak_constants.empty()) {
                        weak_constant = "r" + std::to_string(o.destination) + " = \""
                            + o.value.to_msb_string().substr(0U, 64U) + "\"";
                    }
                    weak_constants.push_back(o.destination);
                }
            } else if constexpr (std::is_same_v<T, FileReadLine>
                || std::is_same_v<T, FileScan>
                || std::is_same_v<T, FileBinaryRead>) {
                weak = true;
            }
        }, operation);
        if (weak) {
            return;
        }
        written.reset();
        operation_registers(operation, reads, written);
        if (!written || !logic9(*written)) {
            return;
        }
        // A Logic9 result: derived from Logic9 data, or made from other
        // data.
        bool derived = false;
        visit_operation([&](const auto& o) {
            using T = std::decay_t<decltype(o)>;
            if constexpr (std::is_same_v<T, LoadConstant>
                || std::is_same_v<T, CopyRegister>
                || std::is_same_v<T, UnaryNot>
                || std::is_same_v<T, LogicalNot>
                || std::is_same_v<T, LogicalBinary>
                || std::is_same_v<T, Binary>
                || std::is_same_v<T, Reduction>
                || std::is_same_v<T, Shift>
                || std::is_same_v<T, Insert>
                || std::is_same_v<T, Concatenate>
                || std::is_same_v<T, ConditionalSelect>
                || std::is_same_v<T, ConvertToTwoState>
                || std::is_same_v<T, DynamicInsert>
                || std::is_same_v<T, DynamicPartInsert>
                || std::is_same_v<T, ReadSignal>
                // A value the signal held ('LAST_VALUE, as rising_edge
                // reads it): its sources are scanned.
                || std::is_same_v<T, SignalLastValue>
                || std::is_same_v<T, ReadContainerObject>
                || std::is_same_v<T, ContainerRead>
                || std::is_same_v<T, ContainerElementRead>
                || std::is_same_v<T, ContainerAggregateRead>
                || std::is_same_v<T, VhdlShaped>
                // Integer and status results of string and file operations
                // (a length, a character code, a comparison, an end-of-file
                // flag, a handle) hold no weak element.
                || std::is_same_v<T, StringMethod>
                || std::is_same_v<T, StringLength>
                || std::is_same_v<T, StringIndex>
                || std::is_same_v<T, CompareStrings>
                || std::is_same_v<T, FileOpen>
                || std::is_same_v<T, FileClose>
                || std::is_same_v<T, FileEndOfFile>
                || std::is_same_v<T, FileErrorStatus>
                || std::is_same_v<T, FilePosition>) {
                derived = true;
            } else if constexpr (std::is_same_v<T, Extract>
                || std::is_same_v<T, DynamicExtract>
                || std::is_same_v<T, DynamicPartSelect>) {
                derived = logic9(o.source);
            } else if constexpr (std::is_same_v<T, InvokeSubprogram>) {
                // A shared program's results (gate BF P1): its member's
                // operations are scanned below.
                derived = o.callee < subprogram_members_.size()
                    && subprogram_members_[o.callee] != no_slot;
            }
        }, operation);
        weak = weak || !derived;
    };
    // A constant's weak elements reach the design only through an operation
    // that can pass them on. A Binary's results (IEEE 1076-2008 16.7 tables:
    // logical operators yield 'U', 'X', '0' or '1'; relational ones a
    // boolean; arithmetic '0', '1' or 'X') and a UnaryNot's hold none, so a
    // constant only they read is no weak source (rising_edge's 'H' compare:
    // rs_thru_vh_tb.main). Any other reader of a register a weak constant
    // was loaded into, anywhere in the program, counts as a source.
    const auto constants_escape = [&](const std::size_t count, const auto& operation_at,
                                      const auto& describe) {
        if (weak_constants.empty() || weak) {
            weak_constants.clear();
            return;
        }
        std::ranges::sort(weak_constants);
        for (std::size_t at = 0U; at < count && !weak; ++at) {
            const auto& operation = operation_at(at);
            if (operation_holds<Binary>(operation) || operation_holds<UnaryNot>(operation)) {
                continue;
            }
            reads.clear();
            written.reset();
            operation_registers(operation, reads, written);
            for (const auto reg : reads) {
                if (std::ranges::binary_search(weak_constants, reg)) {
                    weak = true;
                    noted([&] {
                        return describe() + " constant " + weak_constant
                            + " read by operation " + std::to_string(at) + " ("
                            + visit_operation([](const auto& o) {
                                  return std::string { unsupported_operation_reason<
                                      std::decay_t<decltype(o)>>() };
                              }, operation)
                            + ")";
                    });
                    break;
                }
            }
        }
        weak_constants.clear();
    };
    // The processes still in the process table (the host's) ...
    const auto process_count = impl_.processes.size();
    for (std::size_t id = 0U; id < process_count && !weak; ++id) {
        const auto program = impl_.processes.program_view(static_cast<ProcessId>(id));
        const auto& operations = program.operations();
        const auto& kinds = program.register_value_kinds();
        const auto logic9 = [&](const RegisterId reg) {
            return reg < kinds.size() && kinds[reg] == ValueKind::logic9;
        };
        // The scans read kinds, constants and registers, never a signal
        // operand: a pending binding record stays pending (C4 run memory).
        Operation scratch;
        for (std::size_t op = 0U; op < operations.size() && !weak; ++op) {
            scan_operation(operations.expanded_unbound_ref(op, scratch), logic9);
            noted([&] {
                return "process " + std::string { program.name() } + " operation "
                    + std::to_string(op) + " ("
                    + visit_operation([](const auto& o) {
                          return std::string { unsupported_operation_reason<
                              std::decay_t<decltype(o)>>() };
                      }, operations.expanded_unbound_ref(op, scratch))
                    + ")";
            });
        }
        constants_escape(operations.size(),
            [&](const std::size_t at) -> const Operation& {
                return operations.expanded_unbound_ref(at, scratch);
            },
            [&] { return "process " + std::string { program.name() }; });
    }
    // ... and the kernel's members, whose programs the kernel took over
    // (the table holds a stub for them).
    for (const auto& member : members_) {
        const auto logic9 = [&](const RegisterId reg) {
            return reg < member.register_kinds.size()
                && member.register_kinds[reg] == ValueKind::logic9;
        };
        const auto describe = [&] {
            return "member " + std::to_string(&member - members_.data()) + " ("
                + std::string { impl_.processes.program_view(member.process).name() }
                + ")";
        };
        const auto scan_member = [&](const std::size_t count, const auto& operation_at) {
            for (std::size_t op = 0U; op < count && !weak; ++op) {
                scan_operation(operation_at(op), logic9);
                noted([&] {
                    return describe() + " operation " + std::to_string(op) + " ("
                        + visit_operation([](const auto& o) {
                              return std::string { unsupported_operation_reason<
                                  std::decay_t<decltype(o)>>() };
                          }, operation_at(op))
                        + ")";
                });
            }
            // (A member that loads a weak constant compiles with weak masks
            // itself: body_holds_weak_constant.)
            constants_escape(count, operation_at, describe);
        };
        if (member.operations_source != nullptr) {
            // A member restored from the kernel image reads its program's
            // stored operations in place: materializing them only to scan
            // them copied every member's operations (C4: 128 MB on the SV
            // rs_thru_tb run).
            // The stored operation (its binding-record overrides applied)
            // is exact for this scan: what an instance field adds (a debug
            // point's place and scope, an assertion's text, a container
            // object or coverage counter id) holds no register, constant or
            // kind it reads, and expanding copied every member's debug
            // points on each scan.
            const auto program
                = member.operations_source->processes.program_view(member.process);
            const auto& operations = program.operations();
            scan_member(operations.size(),
                [&](const std::size_t at) -> const Operation& { return operations.unbound(at); });
        } else {
            const auto& operations = member.operations();
            scan_member(operations.size(),
                [&](const std::size_t at) -> const Operation& { return operations[at]; });
        }
        if (weak) {
            break;
        }
    }
    if (support::trace_enabled(support::TraceChannel::kernel_plan)) {
        support::trace(support::TraceChannel::kernel_plan,
            weak ? "weak elements possible: " + reason : std::string { "weak elements: none" });
    }
    weak_possible_ = weak;
    return weak;
}

} // namespace fsim::runtime::simir
