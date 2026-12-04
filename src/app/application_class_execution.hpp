// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "fsim/runtime/class_heap.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/runtime/simir.hpp"
#include "fsim/runtime/uvm_component.hpp"
#include "fsim/runtime/uvm_phase.hpp"
#include <cstddef>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <utility>


namespace fsim::app::application_detail {

class SystemVerilogClassExecution {
public:
    SystemVerilogClassExecution(
        runtime::SystemVerilogClassHeap& heap,
        runtime::SystemVerilogUvmComponentService& components,
        runtime::SystemVerilogUvmPhaseService& phases,
        std::map<std::string, runtime::SystemVerilogUvmRootHandle,
            std::less<>>& roots_by_scope);

    [[nodiscard]] runtime::SystemVerilogUvmRootHandle component_root(
        std::string_view allocation_scope);
    [[nodiscard]] runtime::PackedLogic4 invoke_source_randomization_mode(
        runtime::SystemVerilogClassHandle handle,
        bool random_mode,
        std::string_view target,
        std::span<const runtime::PackedLogic4> actuals);
    [[nodiscard]] static runtime::PackedLogic4 resize_packed(
        const runtime::PackedLogic4& value,
        std::size_t width);
    [[nodiscard]] static runtime::PackedLogic4 packed_property_value(
        const runtime::SystemVerilogClassPropertyValue& value);
    // A handle-container access: `hook` names the operation, `property` the
    // class property that holds the container.
    [[nodiscard]] runtime::PackedLogic4 invoke_class_container(
        runtime::SystemVerilogClassHandle receiver,
        std::string_view property,
        runtime::simir::ClassMethodHook hook,
        std::span<const runtime::PackedLogic4> actuals);
    [[nodiscard]] runtime::PackedLogic4 invoke_checked_class_cast(
        runtime::SystemVerilogClassHandle handle,
        std::string_view owner_identity) const;
    [[nodiscard]] static std::pair<std::string_view, std::string_view>
    static_property_parts_oracle(std::string_view identity);

private:
    runtime::SystemVerilogClassHeap& heap_;
    runtime::SystemVerilogUvmComponentService& components_;
    runtime::SystemVerilogUvmPhaseService& phases_;
    std::map<std::string, runtime::SystemVerilogUvmRootHandle, std::less<>>&
        roots_by_scope_;
};

} // namespace fsim::app::application_detail
