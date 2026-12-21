// SPDX-License-Identifier: Apache-2.0
#include "application_class_declared_type.hpp"

#include "fsim/frontend/class_resolution.hpp"
#include "fsim/semantic/systemverilog_type_descriptor.hpp"

#include <algorithm>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {

namespace {

    using semantic::sv::ClassSpecialization;
    using semantic::sv::Expression;
    using semantic::sv::ExpressionKind;

    // The entry of the member `matches` accepts in the class that declares
    // it: the specialization `identity` or one of its bases (8.13).
    template <typename Members, typename Matches>
    [[nodiscard]] auto declaring_entry(const ClassDeclaredTypeSource& source,
        const std::string_view identity, const Members members,
        const Matches& matches)
        -> std::pair<const ClassSpecialization*,
            decltype((std::declval<const ClassSpecialization&>().*members).data())>
    {
        std::vector<std::string_view> followed;
        for (const auto* current = source.specialization(identity);
             current != nullptr;) {
            if (std::ranges::find(followed, current->specialization_identity)
                != followed.end()) {
                break;
            }
            followed.push_back(current->specialization_identity);
            for (const auto& member : current->*members) {
                if (member.owner_identity == current->declaration_identity
                    && matches(member)) {
                    return { current, &member };
                }
            }
            current = current->base
                ? source.specialization(current->base->specialization_identity)
                : nullptr;
        }
        return { nullptr, nullptr };
    }

    [[nodiscard]] std::string_view member_identity(const Expression& access)
    {
        return !access.class_member_identity.empty()
            ? access.class_member_identity
            : access.marker_argument;
    }

    // The specialization the object operand of a member access is declared
    // with; the running one for `this` and an implicit receiver.
    [[nodiscard]] std::string object_specialization(
        const ClassDeclaredTypeSource& source, const Expression& access,
        const std::string_view running)
    {
        if (access.operands.empty())
            return std::string { running };
        const auto* object = source.expression(access.operands.front());
        if (object != nullptr && object->kind == ExpressionKind::name
            && frontend::systemverilog_running_object(object->text)) {
            return std::string { running };
        }
        const auto declared = class_declared_type(
            source, access.operands.front(), running);
        return declared
            ? source.type_specialization(
                  declared->type, declared->specialization)
            : std::string { };
    }

} // namespace

std::optional<ClassDeclaredType> class_declared_type(
    const ClassDeclaredTypeSource& source, const semantic::ExpressionId id,
    const std::string_view running)
{
    const auto* value = source.expression(id);
    if (value == nullptr)
        return std::nullopt;
    if (value->kind == ExpressionKind::class_static_property
        || value->marker == support::ExpressionMarker::sv_static_property
        || value->marker
            == support::ExpressionMarker::sv_static_container_property) {
        auto selected = source.static_property(*value);
        if (selected && selected->specialization.empty())
            selected->specialization = running;
        return selected;
    }
    if (value->kind == ExpressionKind::class_static_method_call)
        return source.static_result(*value);
    if (value->kind == ExpressionKind::class_property
        || value->marker == support::ExpressionMarker::sv_property
        || value->marker == support::ExpressionMarker::sv_container_property) {
        const auto [owner, property] = declaring_entry(source,
            object_specialization(source, *value, running),
            &ClassSpecialization::properties, [&](const auto& candidate) {
                return candidate.canonical_identity == member_identity(*value);
            });
        return property != nullptr
            ? std::optional { ClassDeclaredType {
                  property->type, owner->specialization_identity } }
            : std::nullopt;
    }
    if (value->kind == ExpressionKind::class_method_call) {
        const auto [owner, method] = declaring_entry(source,
            object_specialization(source, *value, running),
            &ClassSpecialization::methods, [&](const auto& candidate) {
                return candidate.canonical_identity == member_identity(*value);
            });
        return method != nullptr && method->return_type
            ? std::optional { ClassDeclaredType {
                  *method->return_type, owner->specialization_identity } }
            : std::nullopt;
    }
    // An element of an array, queue or associative array (7.4, 7.8, 7.10).
    if (semantic::systemverilog_element_select(*value)
        || (value->operands.size() == 2U
            && value->marker
                == support::ExpressionMarker::sv_container_index)) {
        auto container
            = class_declared_type(source, value->operands.front(), running);
        auto element = container
            ? semantic::systemverilog_element_type(container->type)
            : std::nullopt;
        return element
            ? std::optional { ClassDeclaredType { std::move(*element),
                  std::move(container->specialization) } }
            : std::nullopt;
    }
    if (value->kind != ExpressionKind::name || !value->referenced_name
        || !value->referenced_name->selected) {
        return std::nullopt;
    }
    // A property named in its class, or any other declaration.
    const auto selected = *value->referenced_name->selected;
    const auto [owner, property] = declaring_entry(source, running,
        &ClassSpecialization::properties, [&](const auto& candidate) {
            return candidate.declaration == selected;
        });
    if (property != nullptr) {
        return ClassDeclaredType { property->type,
            owner->specialization_identity };
    }
    const auto* declaration = source.declaration(selected);
    return declaration != nullptr && declaration->type
        ? std::optional { ClassDeclaredType {
              *declaration->type, std::string { running } } }
        : std::nullopt;
}

} // namespace fsim::app::application_detail
