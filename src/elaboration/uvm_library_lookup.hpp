// SPDX-License-Identifier: Apache-2.0
#pragma once

// What the UVM library of a design declares, by the roles analysis recorded
// (support::UvmRole): its classes, the methods elaboration calls itself, and
// the bodies the library wrote.

#include "fsim/runtime/simir.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/support/uvm_role.hpp"

#include <optional>
#include <string>

namespace fsim::elaboration {

// The first class (table order) with UVM role `role`; forward declarations
// are skipped unless `forward_too`.
[[nodiscard]] const semantic::sv::ClassDeclaration* hir_class_with_role(
    const semantic::CompiledDesign& design, support::UvmRole role,
    bool forward_too);

// The library's virtual `uvm_object::do_copy` (IEEE 1800.2-2020 5.3.8.2).
[[nodiscard]] const semantic::sv::ClassMethod* uvm_do_copy_method(
    const semantic::CompiledDesign& design);

// The end of a copy into `target` its field operations began.
[[nodiscard]] runtime::simir::ClassStaticMethodCall uvm_copy_done(
    runtime::simir::RegisterId result, runtime::simir::RegisterId target);

// The name of the body `declaration` has when the UVM library wrote it: a
// method of a class of the library, a function or task of its package, or
// the method its field macros declare in a user class.
[[nodiscard]] std::optional<std::string> uvm_library_body(
    const semantic::CompiledDesign& design,
    semantic::DeclarationId declaration);

} // namespace fsim::elaboration
