// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"

#include "fsim/support/stack_growth.hpp"

#include <limits>
#include <stdexcept>

namespace fsim::elaboration {

void Lowerer::record_implicit_signal_dependency(SignalId signal,
    std::uint32_t offset, std::uint32_t width)
{
    if (hir_static_storage_signals_.contains(signal)) {
        return;
    }
    if (signal < design_.signal_info_.size()
        && offset == 0U && width == design_.signal_info_[signal].width) {
        width = 0U;
    }
    append_implicit_signal_dependency(
        { signal, runtime::simir::EdgeKind::any, offset, width },
        active_hir_callable_.has_value());
}

void Lowerer::append_implicit_signal_dependency(
    const runtime::simir::Sensitivity& dependency, const bool body)
{
    // A caller may have cut the list short since.
    while (!hir_body_dependencies_.empty()
        && hir_body_dependencies_.back() >= implicit_signal_dependencies_.size()) {
        hir_body_dependencies_.pop_back();
    }
    if (body) {
        hir_body_dependencies_.push_back(implicit_signal_dependencies_.size());
    }
    implicit_signal_dependencies_.push_back(dependency);
}

void Lowerer::record_hir_signal_actual(const HirRuntimeBinding& actual)
{
    if (actual.signal) {
        record_implicit_signal_dependency(*actual.signal,
            actual.signal_selection
                ? static_cast<std::uint32_t>(actual.signal_selection->offset) : 0U,
            actual.signal_selection
                ? static_cast<std::uint32_t>(actual.signal_selection->width) : 0U);
    }
    for (const auto& part : actual.signal_parts) {
        record_hir_signal_actual(part);
    }
}

void Lowerer::record_folded_hir_dependencies(
    const semantic::ExpressionId expression_id)
{
    using Attribute = semantic::vhdl::PredefinedAttribute;
    using Kind = semantic::vhdl::ExpressionKind;
    const auto visit = [&](const auto& self, const semantic::ExpressionId id,
                           const bool whole) -> void {
        const auto expression = specialized_hir_unit_->find_expression(id);
        if (!expression || expression->vhdl == nullptr) {
            return;
        }
        const auto& source = *expression->vhdl;
        // The prefix of an attribute of its type or bounds (`s'length`) is
        // not read: no event on it can change the value.
        const bool bounds = source.predefined_attribute
            && (*source.predefined_attribute <= Attribute::ascending
                || *source.predefined_attribute == Attribute::element
                || *source.predefined_attribute == Attribute::subtype);
        const bool compound = source.kind == Kind::binary
            || source.kind == Kind::unary || source.kind == Kind::aggregate
            || (source.kind == Kind::call && !source.predefined_attribute);
        if (!bounds && !compound) {
            // A folded name is a constant's; a name within a folded
            // expression can be a signal's.
            if (!whole) {
                for (const auto& entry :
                    hir_signal_dependency_detail(id, hir_process_scope_)) {
                    record_implicit_signal_dependency(entry.signal,
                        entry.part ? entry.part->offset : 0U,
                        entry.part ? entry.part->width : 0U);
                }
            }
            return;
        }
        for (std::size_t index = bounds ? 1U : 0U;
            index < source.operands.size(); ++index) {
            support::with_stack([&] { self(self, source.operands[index], false); });
        }
        for (const auto& association : source.associations) {
            support::with_stack([&] { self(self, association.value, false); });
        }
    };
    visit(visit, expression_id, true);
}

void Lowerer::record_implicit_signal_dependency(
    const runtime::simir::SignalRef operand,
    const std::uint32_t offset, std::uint32_t width)
{
    if (!operand.is_slot()) {
        record_implicit_signal_dependency(operand.id(), offset, width);
        return;
    }
    const auto slot = operand.slot_index().index;
    const auto info = hir_signal_info_id(operand);
    if (info < design_.signal_info_.size()
        && offset == 0U && width == design_.signal_info_[info].width) {
        width = 0U;
    }
    hir_slot_reads_.push_back(
        { slot, { SignalId { }, runtime::simir::EdgeKind::any, offset, width } });
}

SignalId Lowerer::hir_signal_info_id(
    const runtime::simir::SignalRef operand) const
{
    if (!operand.is_slot()) {
        return operand.id();
    }
    const auto slot = operand.slot_index().index;
    if (slot >= hir_signal_slot_representatives_.size()) {
        throw std::logic_error(
            "signal slot outside the contextual body being lowered");
    }
    return hir_signal_slot_representatives_[slot];
}

bool Lowerer::hir_read_only_signal(
    const runtime::simir::SignalRef operand) const
{
    return !operand.is_slot() && read_only_signals_.contains(operand.id());
}

std::optional<SignalId> Lowerer::hir_identity_signal(
    const std::optional<runtime::simir::SignalRef>& operand,
    const std::string_view use) const
{
    if (!operand) {
        return std::nullopt;
    }
    if (operand->is_slot() && !hir_contextual_refusal_) {
        hir_contextual_refusal_ = std::string { use };
    }
    return hir_signal_info_id(*operand);
}

void Lowerer::record_container_object_dependency(
    const runtime::simir::ContainerObjectId object)
{
    bool found_element_alias = false;
    for (const auto position :
        design_.container_element_alias_positions(object)) {
        const auto& alias = design_.container_element_signal_aliases_[position];
        if (alias.readable) {
            record_implicit_signal_dependency(alias.signal);
            found_element_alias = true;
        }
    }
    if (found_element_alias) {
        return;
    }
    const auto positions = design_.container_alias_positions(object);
    const auto alias = std::ranges::find_if(positions.rbegin(), positions.rend(),
        [&](const std::uint32_t position) {
            return design_.container_signal_aliases_[position].readable;
        });
    if (alias != positions.rend()) {
        record_implicit_signal_dependency(
            design_.container_signal_aliases_[*alias].signal);
        return;
    }
    // Without a signal holding its value, an implicit event list waits on
    // the object's change signal (IEEE 1800-2023 9.2.2.2.1, 10.3.2).
    if (object >= design_.container_objects_.size()
        || object >= design_.container_object_info_.size()) {
        return;
    }
    auto& container = design_.container_objects_[object];
    if (container.slice_alias) {
        record_container_object_dependency(container.slice_alias->object);
        return;
    }
    if (!container.change_signal) {
        if (design_.signals_.size()
            >= std::numeric_limits<SignalId>::max()) {
            return;
        }
        guard_design_write();
        const auto id = static_cast<SignalId>(design_.signals_.size());
        const auto name
            = design_.container_object_info_[object].name + "$changed";
        SignalInfo info;
        info.id = id;
        info.name = name;
        info.width = 1U;
        info.type_name = "bit";
        info.systemverilog_builtin = support::SystemVerilogBuiltinType::bit;
        info.source_domain = frontend::ValueDomain::Bit2;
        // The change notifier of class storage stands for no declaration
        // and, like the storage, has no hierarchy scope (gate BE H5).
        if (const auto base = design_.container_object_info_[object].origin;
            base == support::GeneratedObjectOrigin::class_static
            || base == support::GeneratedObjectOrigin::class_static_local) {
            info.origin = support::GeneratedObjectOrigin::local_event;
        }
        ElaboratedDesign::record_owner(design_.signal_owners_,
            design_.signal_info_.size(), ElaboratedDesign::owner_of(design_.container_owners_, object)); // gate BE H5
        design_.signal_info_.push_back(std::move(info));
        design_.signals_.push_back(Signal {
            name,
            PackedLogic4 { 1U, Logic4::zero },
            ResolutionKind::none,
            value_kind(frontend::ValueDomain::Bit2),
        });
        design_.signal_by_name_.emplace(name, id);
        design_.set_container_change_signal(object, id);
    }
    record_implicit_signal_dependency(*container.change_signal);
}

std::optional<runtime::simir::Sensitivity>
Lowerer::hir_static_signal_sensitivity(semantic::ExpressionId expression_id,
    semantic::ScopeId process_scope)
{
    using runtime::simir::EdgeKind;
    using runtime::simir::Sensitivity;
    // Explicit sensitivity is inspected before lower_hir_process_body installs
    // its scope. Container binding helpers use that member scope internally.
    struct ScopeRestore {
        semantic::ScopeId& current;
        semantic::ScopeId previous;
        ~ScopeRestore() { current = previous; }
    } restore { hir_process_scope_, hir_process_scope_ };
    hir_process_scope_ = process_scope;
    if (specialized_hir_unit_ == nullptr)
        return std::nullopt;
    const auto expression = specialized_hir_unit_->find_expression(expression_id);
    if (!expression || expression->systemverilog == nullptr)
        return std::nullopt;

    // This path retains the logical array but selects its exact flattened net
    // interval. Element-net lowering can supply the same contract with offset 0.
    if (const auto element = hir_container_element_binding(expression_id)) {
        if (const auto selected = hir_static_container_signal_extract(*element)) {
            return Sensitivity { selected->signal, EdgeKind::any,
                selected->offset, selected->width };
        }
        // A dynamic unpacked index depends conservatively on the entire array.
        return std::nullopt;
    }

    const auto& source = *expression->systemverilog;
    if (source.kind == semantic::sv::ExpressionKind::index
        || source.kind == semantic::sv::ExpressionKind::slice) {
        const auto selection = hir_constant_selection(expression_id, process_scope);
        if (!selection || source.operands.empty())
            return std::nullopt;
        auto parent = hir_static_signal_sensitivity(
            source.operands.front(), process_scope);
        if (!parent || parent->signal >= design_.signal_info_.size())
            return std::nullopt;
        const auto parent_width = parent->width != 0U
            ? parent->width : design_.signal_info_[parent->signal].width;
        if (selection->offset >= parent_width
            || selection->width == 0U
            || selection->width > parent_width - selection->offset
            || selection->offset
                > std::numeric_limits<std::uint32_t>::max() - parent->offset
            || selection->width > std::numeric_limits<std::uint32_t>::max()) {
            return std::nullopt;
        }
        parent->offset += static_cast<std::uint32_t>(selection->offset);
        parent->width = static_cast<std::uint32_t>(selection->width);
        return parent;
    }

    // A declaration reference embedded in arithmetic/calls is insufficient:
    // carries and side effects can depend on bits outside the selected result.
    if (source.kind != semantic::sv::ExpressionKind::name)
        return std::nullopt;
    if (const auto signal = hir_direct_signal(expression_id))
        return Sensitivity { *signal, EdgeKind::any };
    const auto declaration = hir_referenced_declaration(expression_id);
    const auto binding = declaration
        ? hir_runtime_binding(*declaration, process_scope, false)
        : std::nullopt;
    if (binding && binding->signal)
        return Sensitivity { *hir_identity_signal(binding->signal, "sensitivity"), EdgeKind::any };
    return std::nullopt;
}

} // namespace fsim::elaboration
