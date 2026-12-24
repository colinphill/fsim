// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/runtime/class_heap.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/support/uvm_role.hpp"

#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>

namespace fsim::app::application_detail {

/// Which method of an object's class, or of a named specialization, a call
/// runs (IEEE 1800-2023 8.20, 8.25.1, 8.26). It selects methods; generated
/// code runs them.
class ClassMethodLookup {
public:
    // The specialization an identity names, a class of a generated scope
    // included; null when the design has none.
    using FindSpecialization = std::function<
        const semantic::sv::ClassSpecialization*(std::string_view)>;

    ClassMethodLookup(FindSpecialization find,
        const semantic::sv::Hir& design,
        const runtime::SystemVerilogClassHeap& heap);

    // The method a call of `canonical_identity` on the object runs. Null
    // when its class has none, or only a pure prototype.
    [[nodiscard]] const semantic::sv::SpecializedClassMethod* method(
        runtime::SystemVerilogClassHandle handle,
        std::string_view canonical_identity, bool virtual_dispatch) const;
    // The method of that name the object's class has, its overrides
    // considered.
    [[nodiscard]] const semantic::sv::SpecializedClassMethod* method_named(
        runtime::SystemVerilogClassHandle handle,
        std::string_view name) const;
    // The method a component's class runs for a virtual method of the
    // library's uvm_component (IEEE 1800.2-2020 13.1): the method of the
    // library class declares the virtual slot, and the object's most derived
    // method of that slot is returned (IEEE 1800-2023 8.20). Null when the
    // object's class has none.
    [[nodiscard]] const semantic::sv::SpecializedClassMethod*
    uvm_component_method(runtime::SystemVerilogClassHandle handle,
        support::UvmRole library_method) const;
    // The method `canonical_identity` as the specialization sees it: the
    // entry of the specialization in its base chain that declares it.
    [[nodiscard]] const semantic::sv::SpecializedClassMethod*
    specialization_method(std::string_view specialization,
        std::string_view canonical_identity) const;

private:
    // The first specialization of a base chain, from the named one on, that
    // `accept` takes; null when none does. A chain that returns to a class
    // already followed ends.
    [[nodiscard]] const semantic::sv::ClassSpecialization* ancestor(
        std::string_view specialization,
        const std::function<bool(const semantic::sv::ClassSpecialization&)>&
            accept) const;
    // The method's own identifier, of the class that declares it.
    [[nodiscard]] std::string_view method_name(
        std::string_view canonical_identity) const;

    FindSpecialization find_;
    const semantic::sv::Hir& design_;
    const runtime::SystemVerilogClassHeap& heap_;
    mutable std::unordered_map<std::string_view, std::string_view> names_;
};

} // namespace fsim::app::application_detail
