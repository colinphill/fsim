// SPDX-License-Identifier: Apache-2.0
#include "uvm_library_lookup.hpp"

#include "fsim/frontend/design_core.hpp"
#include "fsim/semantic/lookup_verify.hpp"

#include <algorithm>
#include <cstdint>

namespace fsim::elaboration {

// BD2 E1 R1: the first class (table order) with UVM role `role`, from the
// design's role index; forward declarations are skipped unless `forward_too`.
const semantic::sv::ClassDeclaration* hir_class_with_role(
    const semantic::CompiledDesign& design, const support::UvmRole role,
    const bool forward_too)
{
    const auto& classes = design.systemverilog_hir.classes();
    return semantic::checked_find(
        "uvm_library_lookup.cpp:hir_class_with_role: first class with a UVM "
        "role",
        [&]() -> const semantic::sv::ClassDeclaration* {
            for (const auto position :
                design.systemverilog_classes_with_role(role)) {
                if (forward_too || !classes[position].forward_declaration) {
                    return &classes[position];
                }
            }
            return nullptr;
        },
        [&]() -> const semantic::sv::ClassDeclaration* {
            for (const auto& candidate : classes) {
                if ((forward_too || !candidate.forward_declaration)
                    && candidate.uvm_role == role) {
                    return &candidate;
                }
            }
            return nullptr;
        });
}

// The library's virtual `uvm_object::do_copy` (IEEE 1800.2-2020 5.3.8.2).
const semantic::sv::ClassMethod* uvm_do_copy_method(
    const semantic::CompiledDesign& design)
{
    const auto* const library
        = hir_class_with_role(design, support::UvmRole::object, false);
    if (library == nullptr) {
        return nullptr;
    }
    const auto method = std::ranges::find(library->methods,
        support::UvmRole::object_do_copy, &semantic::sv::ClassMethod::uvm_role);
    return method != library->methods.end() && method->virtual_method
            && method->kind == semantic::sv::ClassMethodKind::function
        ? &*method : nullptr;
}

// The end of a copy into `target` its field operations began.
runtime::simir::ClassStaticMethodCall uvm_copy_done(
    const runtime::simir::RegisterId result,
    const runtime::simir::RegisterId target)
{
    return { result, "@uvm-copy-done", { target }, { std::string { } },
        { static_cast<std::uint8_t>(frontend::PortDirection::Input) }, 1U,
        { 0U }, { } };
}

// The name of the body `declaration` has when the UVM library wrote it: a
// method of a class of the library, a function or task of its package, or
// the method its field macros declare in a user class, which overrides
// uvm_object's.
std::optional<std::string> uvm_library_body(
    const semantic::CompiledDesign& design,
    const semantic::DeclarationId declaration)
{
    const auto* const object
        = hir_class_with_role(design, support::UvmRole::object, false);
    if (object == nullptr) {
        return std::nullopt;
    }
    if (const auto member = design.systemverilog_class_member(declaration)) {
        const auto& owner
            = design.systemverilog_hir.classes()[member->class_position];
        const auto automation = std::ranges::find(object->methods,
            support::UvmRole::object_field_automation,
            &semantic::sv::ClassMethod::uvm_role);
        const bool macro = automation != object->methods.end()
            && member->member_position < owner.methods.size()
            && owner.methods[member->member_position].declaration == declaration
            && owner.methods[member->member_position].symbol
                == automation->symbol;
        return macro || support::uvm_library(owner.uvm_role)
            ? std::optional { semantic::sv::class_declaration_identity(owner) }
            : std::nullopt;
    }
    const auto record = design.find_declaration(declaration);
    const auto* const scope = record && record->systemverilog != nullptr
        ? design.find_scope(record->systemverilog->scope) : nullptr;
    const auto* const library = design.find_scope(object->scope);
    return scope != nullptr && library != nullptr
            && scope->unit == library->unit
        ? std::optional { record->systemverilog->name }
        : std::nullopt;
}

} // namespace fsim::elaboration
