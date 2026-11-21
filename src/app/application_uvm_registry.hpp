// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/packed_value.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_map>

namespace fsim::runtime {
class SystemVerilogClassHeap;
class SystemVerilogUvmFactoryService;
class SystemVerilogUvmObjectService;
class SystemVerilogUvmRegistryService;
}

namespace fsim::app::application_detail {

// The class specializations with the maps the UVM helpers read (gate BD2 E1):
// the first specialization of each specialization identity, and the first
// method of each canonical identity in specialization order.
struct UvmSpecializationIndex {
    std::span<const semantic::sv::ClassSpecialization> specializations;
    std::unordered_map<std::string_view,
        const semantic::sv::ClassSpecialization*> by_identity;
    std::unordered_map<std::string_view,
        const semantic::sv::SpecializedClassMethod*> first_method;
};

[[nodiscard]] UvmSpecializationIndex make_uvm_specialization_index(
    std::span<const semantic::sv::ClassSpecialization> specializations);

// Whether `specialization`, or a class of its base chain, is the library
// class with role `role` (support::UvmRole).
[[nodiscard]] bool is_systemverilog_uvm_type(
    const UvmSpecializationIndex& specializations,
    const semantic::sv::ClassSpecialization& specialization,
    support::UvmRole role);

void register_systemverilog_uvm_object_types(
    const UvmSpecializationIndex& specializations,
    runtime::SystemVerilogUvmObjectService& objects);

void ensure_systemverilog_uvm_object_type(
    const UvmSpecializationIndex& specializations,
    const semantic::sv::ClassSpecialization& specialization,
    runtime::SystemVerilogUvmObjectService& objects);

void register_systemverilog_uvm_registry_types(
    const UvmSpecializationIndex& specializations,
    runtime::SystemVerilogUvmRegistryService& registry);

[[nodiscard]] std::optional<runtime::PackedLogic4>
invoke_systemverilog_uvm_factory_method(
    const UvmSpecializationIndex& specializations,
    const runtime::SystemVerilogClassHeap& heap,
    runtime::SystemVerilogUvmFactoryService& factory,
    std::uint64_t receiver,
    std::string_view canonical_identity,
    std::span<const runtime::PackedLogic4> actuals);

}
