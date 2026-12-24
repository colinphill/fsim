// SPDX-License-Identifier: Apache-2.0

#include "application_class_method_lookup.hpp"

#include <algorithm>
#include <optional>
#include <ranges>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace fsim::app::application_detail {
namespace {

    using Method = semantic::sv::SpecializedClassMethod;
    using Specialization = semantic::sv::ClassSpecialization;

    template <typename Accept>
    [[nodiscard]] const Method* method_of(
        const Specialization* const specialization, Accept&& accept)
    {
        if (specialization == nullptr)
            return nullptr;
        const auto found
            = std::ranges::find_if(specialization->methods, accept);
        return found == specialization->methods.end() ? nullptr : &*found;
    }

} // namespace

ClassMethodLookup::ClassMethodLookup(FindSpecialization find,
    const semantic::sv::Hir& design,
    const runtime::SystemVerilogClassHeap& heap)
    : find_(std::move(find))
    , design_(design)
    , heap_(heap)
{
}

const semantic::sv::ClassSpecialization* ClassMethodLookup::ancestor(
    const std::string_view specialization,
    const std::function<bool(const Specialization&)>& accept) const
{
    std::unordered_set<const Specialization*> followed;
    for (const auto* current = find_(specialization);
        current != nullptr && followed.insert(current).second;
        current = current->base
            ? find_(current->base->specialization_identity)
            : nullptr) {
        if (accept(*current))
            return current;
    }
    return nullptr;
}

std::string_view ClassMethodLookup::method_name(
    const std::string_view canonical_identity) const
{
    if (names_.empty()) {
        for (const auto& declaration : design_.classes()) {
            for (const auto& method : declaration.methods)
                names_.try_emplace(method.canonical_identity, method.name);
        }
    }
    const auto found = names_.find(canonical_identity);
    return found == names_.end() ? canonical_identity : found->second;
}

const semantic::sv::SpecializedClassMethod* ClassMethodLookup::method(
    const runtime::SystemVerilogClassHandle handle,
    const std::string_view canonical_identity,
    const bool virtual_dispatch) const
{
    const auto& identity = heap_.object(handle).specialization_identity;
    // The first method of the object's class and its bases that `accept`
    // takes.
    const auto inherited = [&](const auto& accept) -> const Method* {
        return method_of(ancestor(identity,
                             [&](const Specialization& candidate) {
                                 return method_of(&candidate, accept)
                                     != nullptr;
                             }),
            accept);
    };
    const auto* const requested = inherited([&](const Method& candidate) {
        return candidate.canonical_identity == canonical_identity;
    });
    if (requested == nullptr) {
        if (!virtual_dispatch)
            return nullptr;
        // A method of an implemented interface class (IEEE 1800-2023 8.26)
        // is not inherited through the base chain; the object's class
        // provides it under the same name.
        const auto name = method_name(canonical_identity);
        return inherited([&](const Method& candidate) {
            return candidate.name == name && !candidate.pure
                && !candidate.static_method;
        });
    }
    const auto* selected = requested;
    if (virtual_dispatch && requested->virtual_slot) {
        selected = inherited([&](const Method& candidate) {
            return candidate.virtual_slot == requested->virtual_slot;
        });
        if (selected->declared_profile_identity
            != requested->declared_profile_identity) {
            throw std::invalid_argument {
                "virtual HIR class method profile does not match its slot"
            };
        }
    }
    // A pure virtual prototype is reached only through its override.
    return selected->pure ? nullptr : selected;
}

const semantic::sv::SpecializedClassMethod* ClassMethodLookup::method_named(
    const runtime::SystemVerilogClassHandle handle,
    const std::string_view name) const
{
    const auto named = [&](const Method& candidate) {
        return candidate.name == name;
    };
    const auto* const selected
        = method_of(ancestor(heap_.object(handle).specialization_identity,
                        [&](const Specialization& candidate) {
                            return method_of(&candidate, named) != nullptr;
                        }),
            named);
    return selected == nullptr
        ? nullptr
        : method(handle, selected->canonical_identity, true);
}

const semantic::sv::SpecializedClassMethod*
ClassMethodLookup::uvm_component_method(
    const runtime::SystemVerilogClassHandle handle,
    const support::UvmRole library_method) const
{
    const auto* const declared = method_of(
        ancestor(heap_.object(handle).specialization_identity,
            [](const Specialization& candidate) {
                return candidate.uvm_role == support::UvmRole::component;
            }),
        [&](const Method& candidate) {
            return candidate.uvm_role == library_method;
        });
    return declared == nullptr || !declared->virtual_slot
        ? nullptr
        : method(handle, declared->canonical_identity, true);
}

const semantic::sv::SpecializedClassMethod*
ClassMethodLookup::specialization_method(
    const std::string_view specialization,
    const std::string_view canonical_identity) const
{
    // Inherited entries are listed too; the declaring class's own entry
    // carries the method as that specialization sees it.
    const Method* selected { };
    (void)ancestor(specialization, [&](const Specialization& candidate) {
        selected = method_of(&candidate, [&](const Method& item) {
            return item.canonical_identity == canonical_identity
                && item.owner_identity == candidate.declaration_identity;
        });
        return selected != nullptr;
    });
    return selected;
}

} // namespace fsim::app::application_detail
