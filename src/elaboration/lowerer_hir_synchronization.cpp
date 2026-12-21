// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"

#include <fsim/semantic/systemverilog_class_specialization.hpp>
#include <fsim/semantic/systemverilog_type_descriptor.hpp>
#include <fsim/support/payload_checksum.hpp>
#include <fsim/support/trace.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>

namespace fsim::elaboration {
namespace {

using StandardClass = support::SystemVerilogStandardClass;

[[nodiscard]] bool synchronization_type(
    const semantic::sv::TypeReference* type,
    const support::SystemVerilogStandardClass standard_class)
{
    return type != nullptr && type->standard_class == standard_class;
}

[[nodiscard]] const semantic::sv::TypeReference* mailbox_element_type(
    const semantic::sv::TypeReference* type)
{
    if (!synchronization_type(type, StandardClass::mailbox)
        || type->interface_parameter_actuals.size() != 1U) {
        return nullptr;
    }
    const auto& actual = type->interface_parameter_actuals.front();
    return actual.kind == semantic::sv::ActualKind::type && actual.type
        ? &*actual.type
        : nullptr;
}

[[nodiscard]] bool mailbox_string_element(
    const semantic::sv::TypeReference& type)
{
    // An unpacked array of strings is an array (7.4).
    if (type.container_form || !type.unpacked_dimensions.empty()) {
        return false;
    }
    if (type.value_form == semantic::sv::TypeForm::string) {
        return true;
    }
    return type.builtin == support::SystemVerilogBuiltinType::string;
}

} // namespace


// The bit-stream width of a message of an unpacked type carried as its bit
// stream: a structure whose every member is a packed or scalar leaf (not a
// union, 7.3), which a static or an automatic variable converts to and
// from in one layout (first member most significant). Any other unpacked
// type, arrays among them, is carried as a container value.
std::optional<std::uint32_t> Lowerer::hir_mailbox_stream_width(
    const std::optional<runtime::simir::ContainerType>& container) const
{
    const auto leaves = container && container->aggregate_value
        ? hir_aggregate_packed_leaves(*container)
        : std::nullopt;
    if (!leaves) {
        return std::nullopt;
    }
    std::uint64_t width { };
    for (const auto& leaf : *leaves) {
        width += leaf.width;
    }
    return width != 0U && width <= std::numeric_limits<std::uint32_t>::max()
        ? std::optional { static_cast<std::uint32_t>(width) }
        : std::nullopt;
}

// Store a message carried as its bit stream into `target`. A target of an
// unpacked structure type held as a container value (an automatic
// variable or formal) takes the stream's leaves, first member most
// significant, as a static variable of that type holds them.
bool Lowerer::lower_hir_mailbox_copy_out(
    const semantic::ExpressionId target, const RegisterId value)
{
    if (const auto binding = hir_container_object_binding(target);
        binding && binding->local && binding->type != nullptr
        && binding->type->aggregate_value) {
        const auto unpacked = unpack_hir_aggregate_value(value, *binding->type);
        if (!unpacked) {
            return false;
        }
        process_.operations.emplace_back(
            CopyContainerRegister { *binding->local, *unpacked });
        return true;
    }
    return lower_hir_packed_copy_out(target, value);
}

std::optional<Lowerer::HirMailboxElement> Lowerer::hir_mailbox_element(
    const semantic::sv::TypeReference* mailbox_type,
    const std::string_view message, const frontend::SourceSpan& span)
{
    // `mailbox` with no parameter is typeless (15.4.9).
    if (synchronization_type(mailbox_type, StandardClass::mailbox)
        && mailbox_type->interface_parameter_actuals.empty()) {
        return HirMailboxElement { false, 0U, true };
    }
    const auto* element = mailbox_element_type(mailbox_type);
    std::optional<semantic::sv::TypeReference> named_element;
    // The typedef an element type names, as a variable declared with that
    // name refers to it: its equivalence class is the typedef's type
    // (6.18, 6.22.2), an enumeration or class by itself.
    std::optional<semantic::sv::TypeReference> identity_type;
    const auto resolver = hir_resolver();
    // A typedef's bounds use the names visible where it is declared (a
    // class's local parameters).
    auto element_scope = hir_process_scope_;
    // A typedef name actual (`mailbox #(my_t)`) parses as an expression;
    // it denotes the type the typedef names (IEEE 1800-2017 15.4, 6.18).
    if (element == nullptr && synchronization_type(mailbox_type, StandardClass::mailbox)
        && mailbox_type->interface_parameter_actuals.size() == 1U) {
        const auto& actual = mailbox_type->interface_parameter_actuals.front();
        const auto expression = actual.kind == semantic::sv::ActualKind::expression
                && actual.expression
            ? specialized_hir_unit_->find_expression(*actual.expression)
            : std::nullopt;
        const auto alias = expression && expression->systemverilog != nullptr
                && expression->systemverilog->kind
                    == semantic::sv::ExpressionKind::name
            ? resolver.resolve_systemverilog_named_type(
                  semantic::sv::expression_path(*expression->systemverilog),
                  expression->systemverilog->scope).unique()
            : std::nullopt;
        const auto declaration = alias
            ? specialized_hir_unit_->find_declaration(*alias)
            : std::nullopt;
        if (declaration && declaration->systemverilog != nullptr
            && !declaration->systemverilog->type
            && declaration->systemverilog->declared_type) {
            // A class name (`mailbox #(C)`, 8.3, 15.4): the class type, as
            // a variable declared with that name has it.
            semantic::sv::TypeReference named;
            named.target.target = *declaration->systemverilog->declared_type;
            semantic::sv::set_type_target_identifier(named, declaration->systemverilog->name);
            named.named = true;
            named_element = named;
            element = &*named_element;
            element_scope = declaration->systemverilog->scope;
            identity_type = named;
        } else if (declaration && declaration->systemverilog != nullptr
            && declaration->systemverilog->type) {
            element = &*declaration->systemverilog->type;
            element_scope = declaration->systemverilog->scope;
            // The typedef's own type, as a variable declared with the
            // typedef name has it (6.18): an unpacked structure or union
            // is the type the typedef declares, not its body's.
            if (declaration->systemverilog->declared_type) {
                named_element = *element;
                named_element->target.target
                    = *declaration->systemverilog->declared_type;
                semantic::sv::set_type_target_identifier(*named_element, declaration->systemverilog->name);
                element = &*named_element;
                semantic::sv::TypeReference named;
                named.target.target = *declaration->systemverilog->declared_type;
                semantic::sv::set_type_target_identifier(named, declaration->systemverilog->name);
                named.named = true;
                identity_type = named;
            }
        }
        if (element == nullptr && !alias && expression
            && expression->systemverilog != nullptr
            && expression->systemverilog->kind
                == semantic::sv::ExpressionKind::name) {
            // A class name (`mailbox #(C)`, `mailbox #(p::D)`, 8.3, 15.4)
            // denotes the class type, as a variable declared with that
            // name has it: the class handle of its canonical identity.
            if (const auto* const named_class
                = resolver
                      .resolve_systemverilog_class(
                          semantic::sv::expression_path(*expression->systemverilog),
                          expression->systemverilog->scope)
                      .unique()) {
                semantic::sv::TypeReference named;
                semantic::sv::set_type_target_path(
                    named, semantic::sv::expression_path(*expression->systemverilog));
                named.named = true;
                named.value_form = semantic::sv::TypeForm::class_handle;
                named.class_identity = named_class->canonical_identity;
                named_element = named;
                element = &*named_element;
                element_scope = expression->systemverilog->scope;
                identity_type = named;
            }
        }
    } else if (element != nullptr) {
        // A typedef type actual (`mailbox #(C::t)`).
        const auto definition = element->target.target.valid()
            ? specialized_hir_unit_->find_type(element->target.target)
            : std::nullopt;
        const auto alias = definition && definition->systemverilog != nullptr
            ? std::optional { definition->systemverilog->declaration }
            : element->names_type()
                && !semantic::sv::names_builtin_type(*element)
            ? resolver.resolve_systemverilog_named_type(
                  semantic::sv::type_target_path(*element), hir_process_scope_).unique()
            : std::nullopt;
        const auto declaration = alias
            ? specialized_hir_unit_->find_declaration(*alias)
            : std::nullopt;
        if (declaration && declaration->systemverilog != nullptr) {
            element_scope = declaration->systemverilog->scope;
        }
    }
    const auto effective_element = element
        ? std::optional { fully_effective_systemverilog_type(
              resolver, *element, element_scope) }
        : std::nullopt;
    // The element type's equivalence class, which the arguments of put,
    // get and peek must have (15.4.9, 6.22.2).
    std::uint64_t element_type { };
    HirMailboxTypeClass element_type_class;
    if (element) {
        if (const auto identity = hir_mailbox_message_of_type(std::nullopt,
                identity_type ? identity_type : std::optional { *element },
                element_scope, std::nullopt, nullptr)) {
            element_type = identity->type;
            element_type_class = identity->type_class;
        }
    }
    if (effective_element && mailbox_string_element(*effective_element)) {
        HirMailboxElement result { true, 0U };
        result.type = element_type;
        result.type_class = element_type_class;
        return result;
    }
    // An unpacked array, structure or union element (IEEE 1800-2023 15.4:
    // a mailbox holds data of any type): a fixed-size one of known width
    // is carried as its bit stream (11.4.14), any other as one container
    // value per message.
    if (element) {
        using Kind = semantic::SystemVerilogTypeDescriptor::Kind;
        // The type a class type parameter stands for in this
        // specialization (8.25).
        const auto described = semantic::describe_systemverilog_type(
            *specialized_hir_unit_,
            effective_element ? *effective_element : *element, element_scope);
        if (described
            && (!described->unpacked.empty()
                || ((described->kind == Kind::structure
                        || described->kind == Kind::union_type)
                    && !described->packed_aggregate))) {
            // The element type as written, as a variable declared with it
            // has it.
            auto container = hir_systemverilog_container_type(*element);
            if (!container && effective_element) {
                container = hir_systemverilog_container_type(*effective_element);
            }
            if (const auto bits = hir_mailbox_stream_width(container)) {
                HirMailboxElement result { false, *bits };
                result.type = element_type;
        result.type_class = element_type_class;
                return result;
            }
            if (!container) {
                report("FSIM-ELAB-SVSYNC-002", std::string { message }, span);
                return std::nullopt;
            }
            HirMailboxElement result { false, 0U, false };
            result.container = *container;
            result.type = element_type;
        result.type_class = element_type_class;
            return result;
        }
    }
    // A typedef element (`mailbox #(my_t)`) has its aliased type's width.
    auto width = element
        ? hir_systemverilog_type_width(*element, element_scope)
        : std::nullopt;
    if (!width && effective_element) {
        width = hir_systemverilog_type_width(
            *effective_element, element_scope);
    }
    if (!effective_element || !width || *width == 0U
        || *width > std::numeric_limits<std::uint32_t>::max()) {
        report("FSIM-ELAB-SVSYNC-002", std::string { message }, span);
        return std::nullopt;
    }
    HirMailboxElement result { false, static_cast<std::uint32_t>(*width) };
    result.type = element_type;
        result.type_class = element_type_class;
    return result;
}

std::optional<Lowerer::HirMailboxMessage>
Lowerer::hir_typeless_mailbox_message(const semantic::ExpressionId value,
    const frontend::SourceSpan& span, const bool report_unknown)
{
    // A sampled value function's value has its expression's type (IEEE
    // 1800-2023 16.9.3, 16.15); $signed and $unsigned keep their operand's
    // width and states with the signedness they name (11.7).
    auto message = value;
    std::optional<bool> sign_override;
    for (;;) {
        const auto expression = specialized_hir_unit_->find_expression(message);
        if (!expression || expression->systemverilog == nullptr
            || expression->systemverilog->call_kind != semantic::sv::CallKind::system
            || expression->systemverilog->operands.empty()) {
            break;
        }
        const auto& call = *expression->systemverilog;
        using Routine = support::SystemTf;
        if (call.system_tf == Routine::sampled || call.system_tf == Routine::past
            || call.system_tf == Routine::past_gclk
            || call.system_tf == Routine::future_gclk) {
            message = call.operands.front();
        } else if (call.system_tf == Routine::signed_conversion
            || call.system_tf == Routine::unsigned_conversion) {
            sign_override = call.system_tf == Routine::signed_conversion;
            message = call.operands.front();
        } else {
            break;
        }
    }
    // The message's static type: a cast's target type (`T'(x)`, `T'{...}`,
    // 6.24.1, 10.9), the declared type of a variable, member, element or
    // class property, else the type of the expression's form.
    // An enumeration literal has its enumeration's type (6.19.3), and a
    // cast to a named type has that type, not the type it is based on.
    std::optional<semantic::sv::TypeReference> declared;
    // The scope the declared type's names resolve in: a function's return
    // type is written in its declaration's scope.
    auto declared_scope = hir_process_scope_;
    if (const auto expression = specialized_hir_unit_->find_expression(message);
        expression && expression->systemverilog != nullptr) {
        const auto& source = *expression->systemverilog;
        // A function call's value has the function's return type (IEEE
        // 1800-2023 13.4.1), a method's as its class declares it (8.10).
        std::optional<semantic::DeclarationId> callee;
        const auto builtin = semantic::sv::member_builtin_method(source);
        const auto builtin_result = [&](const support::SystemVerilogBuiltinType kind) {
            // The keyword type as a declaration writes it: its signedness
            // and state count are the type's own (6.11).
            semantic::sv::TypeReference type;
            semantic::sv::set_builtin_type(type, kind);
            type.signed_value = support::systemverilog_builtin_default_signed(kind);
            type.four_state = support::systemverilog_four_state(kind);
            declared = type;
        };
        using Method = support::BuiltinMethod;
        using Builtin = support::SystemVerilogBuiltinType;
        if (builtin != Method::none) {
            const auto enumeration = hir_systemverilog_enumeration_method(message);
            const auto receiver = enumeration
                ? specialized_hir_unit_->find_declaration(
                      enumeration->receiver_declaration)
                : std::nullopt;
            // The methods whose value has one keyword type
            // (support::builtin_method_result_type); an enumeration's first,
            // last, next and prev are of its type (6.19.5), an associative
            // array's traversal functions int (7.9.4 to 7.9.7).
            if (const auto kind = support::builtin_method_result_type(builtin);
                kind != Builtin::none) {
                builtin_result(kind);
            }
            switch (builtin) {
            case Method::first:
            case Method::last:
            case Method::next:
            case Method::prev:
                if (enumeration) {
                    if (receiver && receiver->systemverilog != nullptr
                        && receiver->systemverilog->type) {
                        declared = receiver->systemverilog->type;
                        declared_scope = receiver->systemverilog->scope;
                    }
                } else {
                    builtin_result(Builtin::int_type);
                }
                break;
            default:
                break;
            }
        } else if (source.kind == semantic::sv::ExpressionKind::call
            && source.marker == support::ExpressionMarker::sv_dollar_cast) {
            // $cast called as a function returns int (6.24.2).
            builtin_result(Builtin::int_type);
        } else if (source.call_kind == semantic::sv::CallKind::system) {
            // A system function's value has the type its clause gives it
            // (20.3 to 20.17, 21.3, 21.6, 18.13), as the call records it: a
            // real or time result its scalar type, a string, else an
            // integral value of its width, signedness and states, which is
            // equivalent to the keyword type of that width, signedness and
            // states (6.22.2).
            using Scalar = semantic::sv::ScalarKind;
            using Values = semantic::sv::CallResultValues;
            const bool four = source.call_result_values == Values::four_state;
            if (source.scalar_kind == Scalar::real) {
                builtin_result(Builtin::real);
            } else if (source.scalar_kind == Scalar::realtime) {
                builtin_result(Builtin::realtime);
            } else if (source.scalar_kind == Scalar::short_real) {
                builtin_result(Builtin::shortreal);
            } else if (source.scalar_kind == Scalar::time) {
                builtin_result(Builtin::time);
            } else if (source.call_result_values == Values::string) {
                builtin_result(Builtin::string);
            } else if (source.call_result_values != Values::none) {
                const auto keyword = [&]() -> Builtin {
                    switch (source.call_result_width) {
                    case 1U:
                        return four ? Builtin::logic : Builtin::bit;
                    case 8U:
                        return four ? Builtin::none : Builtin::byte;
                    case 16U:
                        return four ? Builtin::none : Builtin::shortint;
                    case 32U:
                        return four ? Builtin::integer : Builtin::int_type;
                    case 64U:
                        return four ? Builtin::time : Builtin::longint;
                    default:
                        return Builtin::none;
                    }
                }();
                if (keyword != Builtin::none) {
                    builtin_result(keyword);
                    declared->signed_value = source.signed_value;
                }
            }
        } else if (hir_is_class_method_call(source)) {
            if (const auto profile
                = hir_class_method_profile(message, hir_process_scope_);
                profile
                && profile->builtin == runtime::simir::ClassMethodHook::none) {
                callee = profile->declaration;
            }
        } else if (source.kind == semantic::sv::ExpressionKind::call
            && source.marker == support::ExpressionMarker::none) {
            callee = hir_referenced_declaration(message);
        }
        const auto function = callee && callee->valid()
            ? specialized_hir_unit_->find_declaration(*callee)
            : std::nullopt;
        if (declared) {
            // A built-in method's result type, above.
        } else if (function && function->systemverilog != nullptr
            && function->systemverilog->callable
            && function->systemverilog->callable->function
            && function->systemverilog->type) {
            declared = function->systemverilog->type;
            declared_scope = function->systemverilog->scope;
        } else if (source.kind == semantic::sv::ExpressionKind::name
            && source.referenced_name && source.referenced_name->selected) {
            const auto literal = specialized_hir_unit_->find_declaration(
                *source.referenced_name->selected);
            if (literal && literal->systemverilog != nullptr
                && literal->systemverilog->form
                    == semantic::sv::DeclarationForm::enumeration_literal
                && literal->systemverilog->type) {
                declared = literal->systemverilog->type;
            }
        } else if (source.kind == semantic::sv::ExpressionKind::call
            && source.marker == support::ExpressionMarker::sv_cast
            && source.cast_target
                == support::SystemVerilogCastTarget::named) {
            const auto selected = hir_systemverilog_named_type_declaration(
                semantic::sv::nominal_path(source, source.marker_argument),
                source.scope);
            const auto target = selected
                ? specialized_hir_unit_->find_declaration(*selected)
                : std::nullopt;
            if (target && target->systemverilog != nullptr
                && target->systemverilog->declared_type) {
                semantic::sv::TypeReference type;
                type.target.target = *target->systemverilog->declared_type;
                semantic::sv::set_type_target_identifier(type, target->systemverilog->name);
                type.named = true;
                declared = type;
            }
        }
    }
    if (!declared) {
        declared = hir_systemverilog_cast_type(message);
    }
    if (!declared) {
        declared = hir_systemverilog_value_type(message);
    }
    return hir_mailbox_message_of_type(message, declared, declared_scope,
        sign_override, report_unknown ? &span : nullptr);
}

// A message's equivalence class (IEEE 1800-2023 6.22.2) from its declared
// type, or from `message`'s form when no type is declared: the identity a
// typeless mailbox compares at run time and a parameterized one at compile
// time (15.4.9). `refusal_span`, when given, reports a type of unknown
// equivalence.
std::optional<Lowerer::HirMailboxMessage> Lowerer::hir_mailbox_message_of_type(
    const std::optional<semantic::ExpressionId> message,
    const std::optional<semantic::sv::TypeReference>& declared,
    const semantic::ScopeId declared_scope,
    const std::optional<bool> sign_override,
    const frontend::SourceSpan* const refusal_span)
{
    using Kind = semantic::SystemVerilogTypeDescriptor::Kind;
    if (!declared && !message) {
        return std::nullopt;
    }
    const auto described = declared
        ? semantic::describe_systemverilog_type(
              *specialized_hir_unit_, *declared, declared_scope)
        : semantic::describe_systemverilog_expression_type(
              *specialized_hir_unit_, *message);
    // The equivalence class of a message's element type (6.22.2): a
    // string; a packed integral type by its total width, signedness and 2-
    // or 4-state values; an enumeration, a class and an unpacked structure
    // or union only by itself; realtime is real. `element_type` is the
    // element's type reference where known (a class specialization).
    using Category = HirMailboxTypeClass::Category;
    const auto element_identity = [&](const semantic::SystemVerilogTypeDescriptor& element,
                                      const std::optional<semantic::sv::TypeReference>& element_type,
                                      HirMailboxTypeClass* const type_class = nullptr)
        -> std::optional<std::string> {
        HirMailboxTypeClass ignored;
        auto& formed = type_class != nullptr ? *type_class : ignored;
        if (element.kind == Kind::string) {
            formed.category = Category::string;
            return std::string { "string" };
        }
        if ((element.kind == Kind::structure || element.kind == Kind::union_type)
            && !element.packed_aggregate) {
            if (!element.nominal) {
                return std::nullopt;
            }
            return "aggregate:" + std::to_string(element.nominal->value());
        }
        std::string identity;
        switch (element.kind) {

        case Kind::integer_atom:
        case Kind::integer_vector:
            break;
        case Kind::structure:
        case Kind::union_type:
            if (!element.packed_aggregate) {
                return std::nullopt;
            }
            break;
        case Kind::real:
        case Kind::realtime:
            identity = "real";
            formed.category = Category::real;
            break;
        case Kind::shortreal:
            identity = "shortreal";
            formed.category = Category::real;
            formed.short_real = true;
            break;
        case Kind::chandle:
            identity = "chandle";
            break;
        case Kind::enumeration:
        case Kind::class_handle: {
            // An enumeration is its enumeration type, however a typedef names
            // it; a class type is its class and, for a parameterized class, the
            // specialization its parameter values select (6.22.1, 8.25).
            const auto wanted = element.kind == Kind::enumeration
                ? semantic::sv::TypeForm::enumeration
                : semantic::sv::TypeForm::class_handle;
            std::optional<semantic::TypeId> nominal;
            std::vector<semantic::TypeId> visited;
            for (auto current = element.nominal.value_or(semantic::TypeId { });
                current.valid()
                && std::ranges::find(visited, current) == visited.end();) {
                visited.push_back(current);
                const auto type = specialized_hir_unit_->find_type(current);
                if (!type || type->systemverilog == nullptr) {
                    break;
                }
                if (type->systemverilog->form == wanted) {
                    nominal = current;
                    break;
                }
                if (type->systemverilog->form != semantic::sv::TypeForm::alias) {
                    break;
                }
                current = type->systemverilog->base.target.target;
            }
            std::optional<std::uint32_t> specialization;
            if (element.kind == Kind::class_handle && element_type) {
                const auto expression = message
                    ? specialized_hir_unit_->find_expression(*message)
                    : std::nullopt;
                const auto source = expression && expression->systemverilog
                    ? expression->systemverilog->source
                    : semantic::SourceSpanId { };
                specialization
                    = hir_instance_class_specialization(*element_type, source);
                if (!specialization) {
                    const auto effective
                        = hir_resolver().effective_systemverilog_type(
                            *element_type, hir_process_scope_);
                    if (effective && !effective->class_identity.empty()) {
                        specialization = class_specializations().specialize(
                            *effective, hir_running_class_specialization(),
                            source);
                    }
                }
            }
            if (specialization) {
                identity = "class:" + std::to_string(*specialization);
                formed.category = Category::class_handle;
                formed.class_specialization = specialization;
            } else if (nominal) {
                identity = (element.kind == Kind::enumeration ? "enum:"
                                                                 : "class-type:")
                    + std::to_string(nominal->value());
                if (element.kind == Kind::enumeration) {
                    formed.category = Category::enumeration;
                }
            } else {
                return std::nullopt;
            }
            break;
        }
        case Kind::string:
        case Kind::event:
        case Kind::interface:
        case Kind::other:
            return std::nullopt;
        }
        // A class or chandle value is the 64-bit handle.
        const auto width = element.kind == Kind::class_handle
                || element.kind == Kind::chandle
            ? std::optional<std::uint64_t> { 64U }
            : element.total_bits();
        if (!width || *width == 0U
            || *width > std::numeric_limits<std::uint32_t>::max()) {
            return std::nullopt;
        }
        if (identity.empty()) {
            identity = "packed:" + std::to_string(*width)
                + (element.is_signed ? ":signed" : ":unsigned")
                + (element.four_state ? ":4" : ":2");
            formed.category = Category::packed;
        }
        return identity;
    };
    const auto refuse = [&]() -> std::optional<HirMailboxMessage> {
        if (refusal_span != nullptr) {
            report("FSIM-ELAB-SVSYNC-002",
                "a typeless mailbox message must have a type of known "
                "equivalence (IEEE 1800-2023 6.22.2, 15.4.9)",
                *refusal_span);
        }
        return std::nullopt;
    };
    if (!described) {
        return refuse();
    }
    // An unpacked array, structure or union is one container message
    // (15.4): a fixed-size array is equivalent to another of equivalent
    // elements and equal size, a dynamic array, queue or associative array
    // to one of the same kind with equivalent index and element types
    // (6.22.2 d, e).
    const bool unpacked_message = !described->unpacked.empty()
        || ((described->kind == Kind::structure
                || described->kind == Kind::union_type)
            && !described->packed_aggregate);
    if (unpacked_message) {
        const auto message_type = declared
            ? declared
            : semantic::systemverilog_type_reference(*described);
        const auto container = message_type
            ? hir_systemverilog_container_type(*message_type)
            : std::nullopt;
        // The element's type reference: the message type without its
        // unpacked dimensions.
        std::optional<semantic::sv::TypeReference> element_type;
        if (message_type) {
            auto current = hir_resolver()
                               .effective_systemverilog_type(
                                   *message_type, hir_process_scope_)
                               .value_or(*message_type);
            for (std::size_t depth { }; depth < 16U; ++depth) {
                if (current.container_form
                    && current.container_element_types.size() == 1U) {
                    current = current.container_element_types.front();
                } else if (!current.unpacked_dimensions.empty()) {
                    current.unpacked_dimensions.clear();
                    break;
                } else {
                    break;
                }
                current = hir_resolver()
                              .effective_systemverilog_type(
                                  current, hir_process_scope_)
                              .value_or(current);
            }
            element_type = current;
        }
        std::string identity { "unpacked" };
        using Form = semantic::sv::TypeForm;
        for (const auto& dimension : described->unpacked) {
            if (!dimension.form) {
                if (!dimension.left || !dimension.right) {
                    return refuse();
                }
                identity += ":fixed:"
                    + std::to_string(std::llabs(*dimension.left - *dimension.right) + 1);
            } else if (*dimension.form == Form::dynamic_array) {
                identity += ":dynamic";
            } else if (*dimension.form == Form::queue) {
                identity += ":queue";
            } else if (*dimension.form != Form::associative_array) {
                return refuse();
            } else if (dimension.wildcard_index) {
                identity += ":associative[*]";
            } else if (!dimension.index.empty()) {
                const auto index
                    = element_identity(dimension.index.front(), std::nullopt);
                if (!index) {
                    return refuse();
                }
                identity += ":associative[" + *index + "]";
            } else {
                return refuse();
            }
        }
        auto element = *described;
        element.unpacked.clear();
        const auto leaf = element_identity(element, element_type);
        if (!leaf) {
            return refuse();
        }
        identity += ":" + *leaf;
        HirMailboxTypeClass type_class;
        if (!described->unpacked.empty()) {
            const auto& first = described->unpacked.front();
            type_class.category = Category::unpacked;
            type_class.single_dimension = described->unpacked.size() == 1U;
            type_class.resizable = first.form
                && (*first.form == Form::dynamic_array
                    || *first.form == Form::queue);
            type_class.listed = !first.form || type_class.resizable;
            type_class.element = support::Xxh64::digest(*leaf);
        }
        if (const auto bits = hir_mailbox_stream_width(container)) {
            HirMailboxMessage result { false, *bits,
                support::Xxh64::digest(identity) | 1U };
            result.identity = std::move(identity);
            result.type_class = type_class;
            return result;
        }
        if (!container) {
            return refuse();
        }
        HirMailboxMessage result { false, 0U,
            support::Xxh64::digest(identity) | 1U };
        result.container = *container;
        result.identity = std::move(identity);
        result.type_class = type_class;
        return result;
    }
    if (described->kind == Kind::string) {
        HirMailboxMessage result { true, 0U,
            support::Xxh64::digest("string") | 1U };
        result.identity = "string";
        result.type_class.category = Category::string;
        return result;
    }
    std::optional<std::string> identity;
    HirMailboxTypeClass type_class;
    if (sign_override) {
        // $signed and $unsigned of an integral value (11.7).
        const bool integral = described->kind == Kind::integer_atom
            || described->kind == Kind::integer_vector
            || described->kind == Kind::enumeration
            || ((described->kind == Kind::structure
                    || described->kind == Kind::union_type)
                && described->packed_aggregate);
        const auto bits = described->total_bits();
        if (integral && bits && *bits != 0U
            && *bits <= std::numeric_limits<std::uint32_t>::max()) {
            identity = "packed:" + std::to_string(*bits)
                + (*sign_override ? ":signed" : ":unsigned")
                + (described->four_state ? ":4" : ":2");
            type_class.category = Category::packed;
        }
    } else {
        identity = element_identity(*described, declared, &type_class);
    }
    if (!identity) {
        return refuse();
    }
    const auto width = described->kind == Kind::class_handle
            || described->kind == Kind::chandle
        ? std::optional<std::uint64_t> { 64U }
        : described->total_bits();
    HirMailboxMessage result { false, static_cast<std::uint32_t>(*width),
        support::Xxh64::digest(*identity) | 1U };
    result.identity = std::move(*identity);
    result.type_class = type_class;
    return result;
}

// Whether a value of the type `argument` identifies (6.22.2 classes, as
// hir_mailbox_message_of_type writes them) is assignment compatible with
// the type `element` identifies (6.22.3) without being equivalent: an
// integral, real or enumeration value converts to an integral or real type
// (6.24.1; an enumeration only from itself, 6.19.3), a derived class handle
// to its base (8.15), and a one-dimensional unpacked array to a dynamic
// array or queue of an equivalent element type (7.6). An integral value
// needs a cast to become a string (6.16).
bool Lowerer::hir_mailbox_put_compatible(
    const HirMailboxTypeClass& element,
    const HirMailboxTypeClass& argument) const
{
    using Category = HirMailboxTypeClass::Category;
    const auto numeric = [](const HirMailboxTypeClass& type) {
        return type.category == Category::packed
            || type.category == Category::real;
    };
    if (numeric(element)
        && (numeric(argument) || argument.category == Category::enumeration)) {
        return true;
    }
    if (element.category == Category::class_handle
        && argument.category == Category::class_handle) {
        const auto wanted = element.class_specialization;
        auto current = argument.class_specialization;
        // A class's base chain ends at a class with no base; its length
        // bounds the walk.
        for (std::size_t depth { }; wanted && current && depth < 4096U;
             ++depth) {
            current = class_specializations().base(*current);
            if (current == wanted) {
                return true;
            }
        }
        return false;
    }
    // A one-dimensional fixed-size array, dynamic array or queue to a
    // dynamic array or queue of an equivalent element type (7.6).
    return element.category == Category::unpacked
        && argument.category == Category::unpacked
        && element.single_dimension && argument.single_dimension
        && element.resizable && argument.listed
        && element.element == argument.element;
}

const semantic::sv::TypeReference* Lowerer::hir_synchronization_reference(
    const semantic::sv::TypeReference* const type,
    std::optional<semantic::sv::TypeReference>& resolved,
    const semantic::ScopeId scope) const
{
    if (type == nullptr || type->standard_class != StandardClass::none
        || !type->names_type() || specialized_hir_unit_ == nullptr) {
        return type;
    }
    auto effective = hir_resolver().effective_systemverilog_type(*type, scope);
    if (!effective || effective->standard_class == StandardClass::none) {
        return type;
    }
    resolved = std::move(*effective);
    return &*resolved;
}

Lowerer::HirSynchronizationAttempt
Lowerer::lower_hir_synchronization_expression(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width,
    const semantic::sv::TypeReference* expected_type)
{
    using namespace runtime::simir;
    if (language_ != frontend::Language::SystemVerilog2017
        || specialized_hir_unit_ == nullptr) {
        return { };
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->systemverilog == nullptr) {
        return { };
    }
    const auto& source = *expression->systemverilog;
    if (source.kind != semantic::sv::ExpressionKind::call) {
        return { };
    }

    std::optional<semantic::sv::TypeReference> resolved_expected;
    expected_type = hir_synchronization_reference(
        expected_type, resolved_expected, hir_process_scope_);
    if (source.marker == support::ExpressionMarker::sv_sync_new) {
        const bool mailbox
            = synchronization_type(expected_type, StandardClass::mailbox);
        const bool semaphore
            = synchronization_type(expected_type, StandardClass::semaphore);
        if ((!mailbox && !semaphore) || expected_width != 64U
            || source.operands.size() > 1U) {
            report(
                "FSIM-ELAB-SVSYNC-001",
                "mailbox/semaphore construction requires a compatible "
                "64-bit destination and zero or one count argument",
                hir_source_span(source.source));
            return { true, false, std::nullopt };
        }
        const auto count = source.operands.empty()
            ? std::optional { allocate_register(
                  32U, frontend::ValueDomain::Integer) }
            : lower_hir_expression(source.operands.front(), 32U);
        if (!count) {
            return { true, false, std::nullopt };
        }
        if (source.operands.empty()) {
            process_.operations.emplace_back(LoadConstant {
                *count, PackedLogic4::from_aval_bval(32U, 0U, 0U) });
        }
        const auto destination = allocate_register(
            64U, frontend::ValueDomain::Bit2);
        if (mailbox) {
            const auto mailbox_element = hir_mailbox_element(
                expected_type,
                "typed mailbox construction requires exactly one finite "
                "positive packed element type",
                hir_source_span(source.source));
            if (!mailbox_element) {
                return { true, false, std::nullopt };
            }
            const bool string_element = mailbox_element->string;
            const auto width = mailbox_element->width;
            process_.operations.emplace_back(MailboxCreate {
                destination, convert_to_two_state(*count),
                width,
                mailbox_element->dynamic      ? MailboxElementKind::dynamic
                    : mailbox_element->container ? MailboxElementKind::container
                    : string_element          ? MailboxElementKind::string
                                              : MailboxElementKind::packed });
        } else {
            process_.operations.emplace_back(
                SemaphoreCreate { destination, convert_to_two_state(*count) });
        }
        return { true, true, destination };
    }

    // A member call of a semaphore or mailbox method, its receiver first.
    if (semantic::sv::member_builtin_method(source)
            == support::BuiltinMethod::none
        || source.operands.empty()) {
        return { };
    }
    const auto receiver_declaration = hir_target_declaration(
        source.operands.front());
    const auto declaration = receiver_declaration
        ? specialized_hir_unit_->find_declaration(*receiver_declaration)
        : std::nullopt;
    const auto* receiver_type = declaration
            && declaration->systemverilog != nullptr
            && declaration->systemverilog->type
        ? &*declaration->systemverilog->type
        : nullptr;
    // A class property receiver (`m.try_get(t)` in a method, `c.m.num()`)
    // has the property's type in the accessed specialization (IEEE
    // 1800-2023 8.4, 15.4), as the statement form's receiver does.
    std::optional<HirClassPropertyProfile> property_receiver;
    if (receiver_type == nullptr) {
        property_receiver = hir_class_property_profile(
            source.operands.front());
        if (property_receiver) {
            receiver_type = &property_receiver->type;
        }
    }
    // A handle another scope declares (`u.sm.try_get(1)`, 23.6): its
    // declaration and storage by occurrence (gate BE H3; F70).
    std::optional<HirHierarchicalSynchronizationReceiver> hierarchical;
    if (receiver_type == nullptr) {
        if (const auto operand = specialized_hir_unit_->find_expression(
                source.operands.front());
            operand && operand->systemverilog != nullptr
            && operand->systemverilog->hierarchical) {
            const auto& recorded = *operand->systemverilog->hierarchical;
            hierarchical = hir_hierarchical_synchronization_receiver(
                recorded, recorded.components.size());
            if (hierarchical) {
                receiver_type = hierarchical->reference();
            }
        }
    }
    std::optional<semantic::sv::TypeReference> resolved_receiver;
    if (!hierarchical) {
        receiver_type = hir_synchronization_reference(receiver_type,
            resolved_receiver,
            declaration && declaration->systemverilog != nullptr
                ? declaration->systemverilog->scope
                : hir_process_scope_);
    }
    const bool mailbox = synchronization_type(receiver_type, StandardClass::mailbox);
    const bool semaphore = synchronization_type(receiver_type, StandardClass::semaphore);
    if (!mailbox && !semaphore) {
        return { };
    }
    if (hierarchical && !hierarchical->storage) {
        report("FSIM-ELAB-HIR-001",
            "the mailbox or semaphore a hierarchical name selects has no "
            "storage",
            hir_source_span(source.source));
        return { true, false, std::nullopt };
    }
    const auto receiver = hierarchical
        ? std::optional { [&] {
              const auto handle
                  = allocate_register(64U, frontend::ValueDomain::Bit2);
              process_.operations.emplace_back(
                  ReadSignal { handle, SignalRef::direct(*hierarchical->storage) });
              return handle;
          }() }
        : lower_hir_expression(source.operands.front(), 64U,
              frontend::SystemVerilogScalarKind::Chandle);
    if (!receiver) {
        return { true, false, std::nullopt };
    }
    // The methods' single formals are bound by position (13.5.3).
    if (std::ranges::any_of(source.argument_names,
            [](const std::string& name) { return !name.empty(); })) {
        report(mailbox ? "FSIM-ELAB-SVSYNC-003" : "FSIM-ELAB-SVSYNC-004",
            "mailbox/semaphore methods require positional value arguments",
            hir_source_span(source.source));
        return { true, false, std::nullopt };
    }
    const std::span<const semantic::ExpressionId> arguments {
        source.operands.begin() + 1, source.operands.end() };
    return lower_hir_synchronization_method(receiver_type, *receiver,
        semantic::sv::member_builtin_method(source), arguments,
        hir_source_span(source.source), expected_width,
        hierarchical ? hierarchical->type_unit : nullptr,
        hierarchical ? std::optional { hierarchical->type_scope }
                     : std::nullopt);
}

Lowerer::HirSynchronizationAttempt Lowerer::lower_hir_synchronization_method(
    const semantic::sv::TypeReference* const receiver_type,
    const RegisterId receiver, const support::BuiltinMethod method,
    const std::span<const semantic::ExpressionId> arguments,
    const frontend::SourceSpan& span, const std::size_t expected_width,
    const semantic::SpecializedHirUnit* const type_unit,
    const std::optional<semantic::ScopeId> type_scope)
{
    using namespace runtime::simir;
    using Method = support::BuiltinMethod;
    const bool mailbox
        = synchronization_type(receiver_type, StandardClass::mailbox);
    const auto argument_count = arguments.size();
    const auto result = [&] {
        return allocate_register(32U, frontend::ValueDomain::Integer);
    };
    const auto resize_result = [&](const RegisterId value) {
        return expected_width != 0U && expected_width != 32U
            ? resize_register(value, expected_width, false)
            : value;
    };
    const auto mailbox_result_truth = [&](const RegisterId result) {
        // try_get/try_peek expose an int result, while their copyout guard is
        // a SimIR scalar branch condition: a positive result took a message
        // (a negative one is a typeless mailbox's message of another type,
        // IEEE 1800-2023 15.4.6, 15.4.8).
        const auto zero = allocate_register(
            32U, frontend::ValueDomain::Integer);
        process_.operations.emplace_back(LoadConstant {
            zero, PackedLogic4::from_aval_bval(32U, 0U, 0U) });
        const auto succeeded = allocate_register(
            1U, frontend::ValueDomain::Logic4);
        process_.operations.emplace_back(Binary {
            BinaryOperator::greater_signed, succeeded, result, zero });
        return succeeded;
    };

    if (mailbox) {
        // The element type is the declaring instance's (its parameters, its
        // typedefs' scope) for a receiver named hierarchically (23.6).
        const auto mailbox_element = [&] {
            const auto saved_scope = hir_process_scope_;
            const HirUnitSwap type_swap { *this, type_unit };
            if (type_scope) {
                hir_process_scope_ = *type_scope;
            }
            auto element = hir_mailbox_element(receiver_type,
                "mailbox operations require exactly one finite positive "
                "packed element type",
                span);
            hir_process_scope_ = saved_scope;
            return element;
        }();
        if (!mailbox_element) {
            return { true, false, std::nullopt };
        }
        // A parameterized mailbox's methods take arguments of the mailbox
        // type, checked at compile time (IEEE 1800-2023 15.4.9): a message
        // put is assigned to it, so put and try_put take a value
        // assignment compatible with it (6.22.3, 13.5); get, try_get, peek
        // and try_peek take a variable of an equivalent type (6.22.2). A
        // string literal is a string message (15.4.9's `sm.put("hello")`).
        const bool put_method
            = method == Method::put || method == Method::try_put;
        const bool message_method = put_method || method == Method::get
            || method == Method::try_get || method == Method::peek
            || method == Method::try_peek;
        if (!mailbox_element->dynamic && message_method
            && argument_count == 1U) {
            const auto argument
                = specialized_hir_unit_->find_expression(arguments[0]);
            const bool string_literal = mailbox_element->string && put_method
                && argument && argument->systemverilog != nullptr
                && argument->systemverilog->kind
                    == semantic::sv::ExpressionKind::string_literal;
            const auto message = string_literal
                ? std::nullopt
                : hir_typeless_mailbox_message(arguments[0], span, false);
            const bool known = mailbox_element->type != 0U && message;
            const bool accepted = string_literal || !known
                || message->type == mailbox_element->type
                || (put_method
                    && hir_mailbox_put_compatible(
                        mailbox_element->type_class, message->type_class));
            if (!string_literal && !known
                && support::trace_enabled(
                    support::TraceChannel::hir_lower_failures)) {
                support::trace(support::TraceChannel::hir_lower_failures,
                    std::string { "mailbox argument type unknown: " }
                        + (mailbox_element->type == 0U ? "element"
                                                       : "argument")
                        + " at " + span.source_name.str() + ":"
                        + std::to_string(span.begin.line));
            }
            if (!accepted) {
                report("FSIM-ELAB-SVSYNC-005",
                    put_method
                        ? "the argument of a parameterized mailbox's put or "
                          "try_put must be assignment compatible with the "
                          "mailbox type (IEEE 1800-2023 15.4.9, 6.22.3)"
                        : "the argument of a parameterized mailbox's get, "
                          "try_get, peek or try_peek must have a type "
                          "equivalent to the mailbox type (IEEE 1800-2023 "
                          "15.4.9, 6.22.2)",
                    span);
                return { true, false, std::nullopt };
            }
        }
        bool string_element = mailbox_element->string;
        auto element_width = mailbox_element->width;
        auto container = mailbox_element->container;
        // A typeless mailbox's message has the argument's own type.
        std::uint64_t message_type { };
        if (mailbox_element->dynamic && argument_count == 1U) {
            const auto message = hir_typeless_mailbox_message(
                arguments[0], span);
            if (!message) {
                return { true, false, std::nullopt };
            }
            string_element = message->string;
            element_width = message->width;
            message_type = message->type;
            container = message->container;
        }
        if (method == Method::num && argument_count == 0U) {
            const auto destination = result();
            process_.operations.emplace_back(
                MailboxNum { destination, receiver });
            return { true, true, resize_result(destination) };
        }
        if ((method == Method::put || method == Method::try_put)
            && argument_count == 1U && container) {
            const auto value = lower_hir_static_container_actual(
                arguments[0], *container);
            if (!value) {
                return { true, false, std::nullopt };
            }
            std::optional<RegisterId> destination;
            if (method == Method::try_put) {
                destination = result();
            }
            MailboxPut put {
                receiver, 0U, 0U, destination,
                MailboxElementKind::container, { }, message_type,
            };
            put.container_source = *value;
            process_.operations.emplace_back(std::move(put));
            return { true, true,
                destination ? std::optional { resize_result(*destination) }
                            : std::nullopt };
        }
        if ((method == Method::put || method == Method::try_put)
            && argument_count == 1U) {
            if (string_element) {
                const auto value = lower_hir_string_expression(
                    arguments[0]);
                if (!value) {
                    return { true, false, std::nullopt };
                }
                std::optional<RegisterId> destination;
                if (method == Method::try_put) {
                    destination = result();
                }
                process_.operations.emplace_back(MailboxPut {
                    receiver, 0U, 0U, destination,
                    MailboxElementKind::string, *value, message_type,
                });
                return { true, true,
                    destination ? std::optional { resize_result(*destination) }
                                : std::nullopt };
            }
            // The message is assigned to the mailbox type (15.4.9, 13.5):
            // a real value converts to an integral element and an integral
            // value to a real one (6.12.2, 6.24.1).
            using Scalar = frontend::SystemVerilogScalarKind;
            const auto& element_class = mailbox_element->type_class;
            const auto element_scalar
                = element_class.category != HirMailboxTypeClass::Category::real
                ? Scalar::None
                : element_class.short_real ? Scalar::ShortReal
                                           : Scalar::Real;
            const auto value_scalar = hir_systemverilog_scalar_kind(arguments[0]);
            const bool element_real = frontend::is_real_scalar_kind(element_scalar);
            const bool value_real = !mailbox_element->dynamic
                && frontend::is_real_scalar_kind(value_scalar);
            auto value = element_real && !value_real
                ? lower_hir_expression(arguments[0],
                      hir_expression_width(arguments[0], hir_process_scope_)
                          .value_or(element_width))
                : value_real && !element_real
                ? lower_hir_expression(arguments[0], 64U, value_scalar)
                : lower_hir_expression(arguments[0], element_width,
                      element_real ? element_scalar : Scalar::None);
            if (!value) {
                return { true, false, std::nullopt };
            }
            if (element_real && !value_real) {
                value = convert_hir_integral_to_real(*value,
                    hir_expression_signed(arguments[0]), element_scalar);
            } else if (value_real && !element_real) {
                value = convert_hir_real_to_integral(
                    *value, value_scalar, element_width);
            }
            if (register_width(*value) != element_width) {
                value = resize_register(
                    *value, element_width,
                    hir_expression_signed(arguments[0]));
            }
            if (method == Method::put) {
                process_.operations.emplace_back(MailboxPut {
                    receiver, *value, element_width, std::nullopt,
                    MailboxElementKind::packed, { }, message_type });
                return { true, true, std::nullopt };
            }
            const auto destination = result();
            process_.operations.emplace_back(MailboxPut {
                receiver, *value, element_width, destination,
                MailboxElementKind::packed, { }, message_type });
            return { true, true, resize_result(destination) };
        }
        const bool get = method == Method::get || method == Method::try_get;
        const bool peek = method == Method::peek || method == Method::try_peek;
        if ((get || peek) && argument_count == 1U && container) {
            const auto value = allocate_container_register(*container);
            std::optional<RegisterId> success;
            if ((method == Method::try_get || method == Method::try_peek)) {
                success = result();
            }
            MailboxGet operation {
                receiver, 0U, 0U, success, peek,
                MailboxElementKind::container, { }, message_type,
            };
            operation.container_destination = value;
            process_.operations.emplace_back(std::move(operation));
            if (success) {
                const auto condition = mailbox_result_truth(*success);
                const auto branch = process_.operations.size();
                process_.operations.emplace_back(Branch {
                    condition, 0U, 0U, UnknownBranchPolicy::error });
                const auto copy_out = static_cast<InstructionIndex>(
                    process_.operations.size());
                if (!lower_hir_container_copy_out(arguments[0], value)) {
                    return { true, false, std::nullopt };
                }
                const auto end = static_cast<InstructionIndex>(
                    process_.operations.size());
                process_.operations[branch] = Branch {
                    condition, copy_out, end, UnknownBranchPolicy::error };
                return { true, true, resize_result(*success) };
            }
            if (!lower_hir_container_copy_out(arguments[0], value)) {
                return { true, false, std::nullopt };
            }
            return { true, true, std::nullopt };
        }
        if ((get || peek) && argument_count == 1U) {
            if (string_element) {
                const auto value = allocate_string_register();
                std::optional<RegisterId> success;
                if ((method == Method::try_get || method == Method::try_peek)) {
                    success = result();
                }
                process_.operations.emplace_back(MailboxGet {
                    receiver, 0U, 0U, success, peek,
                    MailboxElementKind::string, value, message_type,
                });
                if (success) {
                    const auto condition
                        = mailbox_result_truth(*success);
                    const auto branch = process_.operations.size();
                    process_.operations.emplace_back(Branch {
                        condition, 0U, 0U, UnknownBranchPolicy::error });
                    const auto copy_out = static_cast<InstructionIndex>(
                        process_.operations.size());
                    if (!lower_hir_string_copy_out(
                            arguments[0], value)) {
                        return { true, false, std::nullopt };
                    }
                    const auto end = static_cast<InstructionIndex>(
                        process_.operations.size());
                    process_.operations[branch] = Branch {
                        condition, copy_out, end,
                        UnknownBranchPolicy::error };
                } else if (!lower_hir_string_copy_out(
                               arguments[0], value)) {
                    return { true, false, std::nullopt };
                }
                return success
                    ? HirSynchronizationAttempt {
                          true, true, resize_result(*success) }
                    : HirSynchronizationAttempt { true, true, std::nullopt };
            }
            const auto domain = hir_expression_domain(
                arguments[0], hir_process_scope_)
                                    .value_or(frontend::ValueDomain::Logic4);
            const auto value = allocate_register(element_width, domain);
            std::optional<RegisterId> success;
            if ((method == Method::try_get || method == Method::try_peek)) {
                success = result();
            }
            process_.operations.emplace_back(MailboxGet {
                receiver, value, element_width, success, peek,
                MailboxElementKind::packed, { }, message_type });
            if (success) {
                const auto condition
                    = mailbox_result_truth(*success);
                const auto branch = process_.operations.size();
                process_.operations.emplace_back(Branch {
                    condition, 0U, 0U, UnknownBranchPolicy::error });
                const auto copy_out = static_cast<InstructionIndex>(
                    process_.operations.size());
                if (!lower_hir_mailbox_copy_out(
                        arguments[0], value)) {
                    return { true, false, std::nullopt };
                }
                const auto end = static_cast<InstructionIndex>(
                    process_.operations.size());
                process_.operations[branch] = Branch {
                    condition, copy_out, end, UnknownBranchPolicy::error };
            } else if (!lower_hir_mailbox_copy_out(
                           arguments[0], value)) {
                return { true, false, std::nullopt };
            }
            return success
                ? HirSynchronizationAttempt {
                      true, true, resize_result(*success) }
                : HirSynchronizationAttempt { true, true, std::nullopt };
        }
        report(
            "FSIM-ELAB-SVSYNC-003",
            "mailbox method requires the standard num, put/try_put, "
            "get/try_get, or peek/try_peek arity",
            span);
        return { true, false, std::nullopt };
    }

    if ((method == Method::get || method == Method::try_get || method == Method::put)
        && argument_count <= 1U) {
        auto keys = argument_count == 0U
            ? std::optional { allocate_register(
                  32U, frontend::ValueDomain::Integer) }
            : lower_hir_expression(arguments[0], 32U);
        if (!keys) {
            return { true, false, std::nullopt };
        }
        if (argument_count == 0U) {
            process_.operations.emplace_back(LoadConstant {
                *keys, PackedLogic4::from_aval_bval(32U, 1U, 0U) });
        }
        // The count is an int (15.3): x and z bits are 0.
        keys = convert_to_two_state(*keys);
        if (method == Method::put) {
            process_.operations.emplace_back(SemaphorePut {
                receiver, *keys });
            return { true, true, std::nullopt };
        }
        if (method == Method::get) {
            process_.operations.emplace_back(SemaphoreGet {
                receiver, *keys, std::nullopt });
            return { true, true, std::nullopt };
        }
        const auto destination = result();
        process_.operations.emplace_back(SemaphoreGet {
            receiver, *keys, destination });
        return { true, true, resize_result(destination) };
    }
    report(
        "FSIM-ELAB-SVSYNC-004",
        "semaphore method requires get/try_get/put with zero or one key-count "
        "argument",
        span);
    return { true, false, std::nullopt };
}

std::optional<Lowerer::HirHierarchicalSynchronizationReceiver>
Lowerer::hir_hierarchical_synchronization_receiver(
    const semantic::sv::HierarchicalName& recorded,
    const std::size_t count) const
{
    if (specialized_hir_unit_ == nullptr || count < 2U
        || count > recorded.components.size()
        || !recorded.components[count - 1U].indices.empty()) {
        return std::nullopt;
    }
    // The object the first `count` components name, by the occurrence walk
    // (gate BE H3); with members, as the components after it select one of
    // its methods.
    std::optional<OccurrenceId> holder;
    std::optional<semantic::DeclarationId> object;
    std::optional<SignalId> storage;
    const auto walked = hir_walk_occurrence_hierarchical_name(recorded,
        [&](const OccurrenceId occurrence,
            const std::optional<semantic::DeclarationId> declaration,
            const std::string&, const std::size_t position,
            const std::vector<std::int64_t>& indices,
            const std::optional<SignalId> direct) {
            if (position + 1U != count || !declaration || !indices.empty()) {
                return false;
            }
            holder = occurrence;
            object = declaration;
            storage = hir_walk_object_signal(occurrence, *declaration, direct);
            return true;
        },
        count < recorded.components.size());
    if (!walked || !*walked || !object) {
        return std::nullopt;
    }
    const auto* const declaration
        = specialized_hir_unit_->design().systemverilog_hir.find_declaration(
            *object);
    const auto* const declared = declaration != nullptr && declaration->type
        ? &*declaration->type
        : nullptr;
    std::optional<semantic::sv::TypeReference> resolved;
    const auto* const type = hir_synchronization_reference(
        declared, resolved, declaration != nullptr ? declaration->scope
                                                   : hir_process_scope_);
    if (type == nullptr || type->container_form
        || (!synchronization_type(type, StandardClass::mailbox)
            && !synchronization_type(type, StandardClass::semaphore))) {
        return std::nullopt;
    }
    HirHierarchicalSynchronizationReceiver result { declared, storage,
        nullptr, declaration->scope, std::move(resolved) };
    // Its type is read where it is declared: that occurrence's unit.
    if (occurrence_interface_tables_ != nullptr && holder) {
        const auto& instances = occurrence_interface_tables_->specializations;
        const auto& blocks = occurrence_interface_tables_->generate_units;
        if (const auto found = instances.find(holder->value());
            found != instances.end()) {
            result.type_unit = found->second.get();
        } else if (const auto block = blocks.find(holder->value());
                   block != blocks.end()) {
            result.type_unit = block->second.get();
        }
    }
    return result;
}

std::optional<bool> Lowerer::lower_hir_hierarchical_synchronization_task(
    const semantic::sv::Statement& input, const frontend::SourceSpan& span)
{
    if (!input.task_callee || specialized_hir_unit_ == nullptr
        || input.task_marker != support::ExpressionMarker::none) {
        return std::nullopt;
    }
    const auto callee = specialized_hir_unit_->find_expression(
        *input.task_callee);
    if (!callee || callee->systemverilog == nullptr
        || !callee->systemverilog->hierarchical) {
        return std::nullopt;
    }
    const auto& recorded = *callee->systemverilog->hierarchical;
    const auto count = recorded.components.size();
    if (count < 2U || !recorded.components.back().indices.empty()) {
        return std::nullopt;
    }
    const auto method = support::builtin_method_named(
        recorded.components.back().name.spelling);
    if (method == support::BuiltinMethod::none) {
        return std::nullopt;
    }
    const auto object = hir_hierarchical_synchronization_receiver(
        recorded, count - 1U);
    if (!object) {
        return std::nullopt;
    }
    const auto* const type = object->reference();
    if (!object->storage) {
        report("FSIM-ELAB-HIR-001",
            "the mailbox or semaphore '" + callee->systemverilog->text
                + "' names has no storage",
            span);
        return false;
    }
    // The methods' single formals are bound by position (13.5.3).
    std::vector<semantic::ExpressionId> arguments;
    for (const auto& argument : input.task_arguments) {
        if (argument.formal || !argument.actual) {
            report(synchronization_type(type, StandardClass::mailbox)
                    ? "FSIM-ELAB-SVSYNC-003"
                    : "FSIM-ELAB-SVSYNC-004",
                "mailbox/semaphore methods require positional value "
                "arguments",
                span);
            return false;
        }
        arguments.push_back(*argument.actual);
    }
    // The handle the declaring instance's variable holds.
    const auto receiver = allocate_register(64U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(
        runtime::simir::ReadSignal { receiver, SignalRef::direct(*object->storage) });
    const auto attempt = lower_hir_synchronization_method(type, receiver,
        method, arguments, span, 0U, object->type_unit, object->type_scope);
    return attempt.handled ? std::optional { attempt.succeeded }
                           : std::nullopt;
}

} // namespace fsim::elaboration
