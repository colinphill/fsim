// SPDX-License-Identifier: Apache-2.0
#include "application_systemverilog_hir_internal.hpp"
#include "fsim/frontend/class_specialization.hpp"
#include "fsim/frontend/design.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/source.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/frontend/token.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/semantic/systemverilog_class_specialization.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <sstream>
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {
namespace systemverilog_hir_detail {

namespace sv = semantic::sv;

namespace {

// The width of a value in the packed image a class property holds an
// unpacked structure as: its members concatenated, first most significant.
[[nodiscard]] std::optional<std::uint64_t> structure_image_width(
    const frontend::Type& type)
{
    if (type.packed_aggregate != frontend::PackedAggregateKind::UnpackedStruct
        || type.systemverilog_container) {
        return type.width();
    }
    std::uint64_t total { };
    for (const auto& member : type.packed_members) {
        const auto width = member.nested_types.empty()
            ? member.width()
            : structure_image_width(member.nested_types.front());
        if (!width) return std::nullopt;
        total += *width;
    }
    return total;
}

// A cast of `operand` to `type`'s width and signedness (6.24.1); nothing
// for a type that is not a bounded integral.
[[nodiscard]] std::optional<frontend::Expression> integral_cast(
    const frontend::Type& type, frontend::Expression operand,
    frontend::SourceSpan span)
{
    const auto width = type.width();
    if (!width || *width == 0U || *width > 4096U
        || type.domain == frontend::ValueDomain::String
        || type.systemverilog_container
        || type.systemverilog_scalar != frontend::SystemVerilogScalarKind::None
        || !type.systemverilog_class_declaration.empty()) {
        return std::nullopt;
    }
    auto cast = frontend::marked_expression(support::ExpressionMarker::sv_cast,
        std::to_string(*width), { std::move(operand) }, std::move(span));
    cast.systemverilog_cast_target = type.is_signed
        ? support::SystemVerilogCastTarget::signed_type
        : support::SystemVerilogCastTarget::unsigned_type;
    return cast;
}

// The value a function returns when its body is one `return e;` or
// `F = e;` and it declares no variables of its own.
[[nodiscard]] const frontend::Expression* single_returned_value(
    const frontend::SystemVerilogClassMethod& method)
{
    if (method.kind != frontend::SystemVerilogClassMethodKind::Function
        || !method.variables.empty() || !method.type_aliases.empty()
        || method.is_virtual || method.is_pure || !method.defined) {
        return nullptr;
    }
    if (method.statements.size() != 1U) return nullptr;
    const auto* body = &method.statements.front();
    while (body->kind == frontend::StatementKind::Block
        && body->statements.size() == 1U) {
        body = &body->statements.front();
    }
    const auto& statement = *body;
    if (statement.kind == frontend::StatementKind::Return) {
        return statement.value.kind == frontend::ExpressionKind::Invalid
            ? nullptr : &statement.value;
    }
    if (statement.kind == frontend::StatementKind::Assignment
        && statement.assignment_kind == frontend::AssignmentKind::Blocking
        && statement.target.kind == frontend::ExpressionKind::Identifier
        && statement.target.text == method.name) {
        return &statement.value;
    }
    return nullptr;
}

[[nodiscard]] bool names_identifier(
    const frontend::Expression& expression, const std::string_view name)
{
    if (expression.kind == frontend::ExpressionKind::Identifier
        && expression.text == name) {
        return true;
    }
    return std::ranges::any_of(expression.operands,
        [&](const frontend::Expression& operand) {
            return names_identifier(operand, name);
        });
}

void substitute_formals(frontend::Expression& expression,
    const std::map<std::string, frontend::Expression, std::less<>>& actuals)
{
    if (expression.kind == frontend::ExpressionKind::Identifier) {
        if (const auto found = actuals.find(expression.text);
            found != actuals.end()) {
            expression = found->second;
            return;
        }
    }
    for (auto& operand : expression.operands) {
        substitute_formals(operand, actuals);
    }
}

// A call in a constraint of a function whose body is one returned
// expression is that expression of its actual arguments, cast to the
// function's type (IEEE 1800-2017 18.5.12): the function sees its
// arguments' solved values, so its result is the expression of them.
void inline_constraint_functions(frontend::Expression& expression,
    const std::vector<frontend::SystemVerilogClassMethod>& methods,
    const std::vector<const frontend::SystemVerilogClassMethod*>& inlining = { })
{
    for (auto& operand : expression.operands) {
        inline_constraint_functions(operand, methods, inlining);
    }
    if (expression.kind != frontend::ExpressionKind::Call) {
        return;
    }
    const auto method = std::ranges::find(
        methods, expression.text, &frontend::SystemVerilogClassMethod::name);
    if (method == methods.end()) return;
    // A function already being inlined is recursive; its call stays.
    if (std::ranges::find(inlining, &*method) != inlining.end()) return;
    const auto* value = single_returned_value(*method);
    const auto result_cast
        = integral_cast(method->return_type, { }, expression.span);
    if (value == nullptr || !result_cast
        || method->arguments.size() < expression.operands.size()
        || names_identifier(*value, method->name)) {
        return;
    }
    std::map<std::string, frontend::Expression, std::less<>> actuals;
    for (std::size_t index = 0; index < method->arguments.size(); ++index) {
        const auto& formal = method->arguments[index];
        if (formal.direction != frontend::PortDirection::Input
            || formal.reference || !integral_cast(formal.type, { }, { })) {
            return;
        }
        const auto* actual = index < expression.operands.size()
                && expression.operands[index].kind
                    != frontend::ExpressionKind::Invalid
            ? &expression.operands[index]
            : formal.default_value ? &*formal.default_value : nullptr;
        if (actual == nullptr) return;
        actuals.emplace(formal.name,
            *integral_cast(formal.type, *actual, actual->span));
    }
    auto body = *value;
    substitute_formals(body, actuals);
    auto inlined_path = inlining;
    inlined_path.push_back(&*method);
    inline_constraint_functions(body, methods, inlined_path);
    auto result = *result_cast;
    result.operands = { std::move(body) };
    expression = std::move(result);
}

[[nodiscard]] bool is_structure(const frontend::Type& type)
{
    return !type.packed_members.empty()
        && (type.packed_aggregate == frontend::PackedAggregateKind::Struct
            || type.packed_aggregate
                == frontend::PackedAggregateKind::UnpackedStruct);
}

sv::ClassLifetime class_lifetime(
    const frontend::SystemVerilogClassLifetime lifetime) noexcept
{
    switch (lifetime) {
    case frontend::SystemVerilogClassLifetime::Static:
        return sv::ClassLifetime::static_lifetime;
    case frontend::SystemVerilogClassLifetime::Automatic:
        return sv::ClassLifetime::automatic;
    case frontend::SystemVerilogClassLifetime::Inherited:
        return sv::ClassLifetime::inherited;
    }
    return sv::ClassLifetime::inherited;
}

sv::ClassMethodKind class_method_kind(
    const frontend::SystemVerilogClassMethodKind kind) noexcept
{
    switch (kind) {
    case frontend::SystemVerilogClassMethodKind::Constructor:
        return sv::ClassMethodKind::constructor;
    case frontend::SystemVerilogClassMethodKind::Task:
        return sv::ClassMethodKind::task;
    case frontend::SystemVerilogClassMethodKind::Function:
        return sv::ClassMethodKind::function;
    }
    return sv::ClassMethodKind::function;
}

std::string type_signature(const frontend::Type& type)
{
    if (!type.systemverilog_class_declaration.empty()) {
        return type.systemverilog_class_declaration;
    }
    if (!type.named_type.empty()) {
        return type.named_type;
    }
    if (!type.spelling.empty()) {
        return type.spelling;
    }
    if (const auto width = type.width()) {
        return std::to_string(*width);
    }
    return "?";
}

std::string method_profile_identity(
    const frontend::SystemVerilogClassMethod& method)
{
    std::ostringstream output;
    output << static_cast<unsigned>(method.kind) << ':' << method.name << '(';
    for (const auto& argument : method.arguments) {
        output << static_cast<unsigned>(argument.direction) << ':'
               << type_signature(argument.type) << ';';
    }
    output << ")->" << type_signature(method.return_type);
    return output.str();
}

frontend::TaskArgument task_argument(
    const frontend::FunctionArgument& input)
{
    return { input.name, input.type, input.direction, input.span,
        input.reference, input.default_value, input.const_reference,
        input.static_reference };
}

// The value of a class constant initializer made of decimal or based
// integer literals joined by `+` (class enum literals, IEEE 1800-2017 6.19).
std::optional<std::uint64_t> class_constant_value(
    const frontend::Expression& expression)
{
    if (expression.kind == frontend::ExpressionKind::Binary
        && expression.text == "+" && expression.operands.size() == 2U) {
        const auto left = class_constant_value(expression.operands[0]);
        const auto right = class_constant_value(expression.operands[1]);
        if (!left || !right) {
            return std::nullopt;
        }
        return *left + *right;
    }
    // A sized literal (`2'd1`) may be a logic literal; x and z digits
    // still fail below.
    if (expression.kind != frontend::ExpressionKind::IntegerLiteral
        && expression.kind != frontend::ExpressionKind::LogicLiteral) {
        return std::nullopt;
    }
    std::string digits;
    unsigned base = 10U;
    const auto quote = expression.text.find('\'');
    auto text = std::string_view { expression.text };
    if (quote != std::string_view::npos) {
        text.remove_prefix(quote + 1U);
        if (!text.empty() && (text.front() == 's' || text.front() == 'S')) {
            text.remove_prefix(1U);
        }
        if (text.empty()) {
            return std::nullopt;
        }
        switch (text.front()) {
        case 'd': case 'D': base = 10U; break;
        case 'h': case 'H': base = 16U; break;
        case 'b': case 'B': base = 2U; break;
        case 'o': case 'O': base = 8U; break;
        default: return std::nullopt;
        }
        text.remove_prefix(1U);
    }
    std::uint64_t value { };
    bool any { };
    for (const auto character : text) {
        if (character == '_') {
            continue;
        }
        unsigned digit { };
        if (character >= '0' && character <= '9') {
            digit = static_cast<unsigned>(character - '0');
        } else if (character >= 'a' && character <= 'f') {
            digit = static_cast<unsigned>(character - 'a') + 10U;
        } else if (character >= 'A' && character <= 'F') {
            digit = static_cast<unsigned>(character - 'A') + 10U;
        } else {
            return std::nullopt;
        }
        if (digit >= base
            || value > (std::numeric_limits<std::uint64_t>::max() - digit)
                / base) {
            return std::nullopt;
        }
        value = value * base + digit;
        any = true;
    }
    if (!any) {
        return std::nullopt;
    }
    return value;
}


// The values of an enumeration type's literals in declaration order; an
// implicit value follows the previous one (IEEE 1800-2017 6.19). Empty
// when the type is not an enumeration or a value is not a literal sum.
std::vector<std::uint64_t> enumeration_values(const frontend::Type& type)
{
    std::vector<std::uint64_t> result;
    std::uint64_t next { };
    std::map<std::string, std::uint64_t, std::less<>> earlier;
    const auto evaluate = [&](const auto& self,
                              const frontend::Expression& expression)
        -> std::optional<std::uint64_t> {
        if (expression.kind == frontend::ExpressionKind::Identifier) {
            const auto found = earlier.find(expression.text);
            return found == earlier.end()
                ? std::nullopt
                : std::optional { found->second };
        }
        if (expression.kind == frontend::ExpressionKind::Binary
            && expression.text == "+" && expression.operands.size() == 2U) {
            const auto left = self(self, expression.operands[0]);
            const auto right = self(self, expression.operands[1]);
            return left && right
                ? std::optional { *left + *right }
                : std::nullopt;
        }
        return class_constant_value(expression);
    };
    for (std::size_t index = 0; index < type.enumeration_literals.size();
         ++index) {
        std::optional<std::uint64_t> value = next;
        if (index < type.systemverilog_enumeration_values.size()) {
            value = evaluate(evaluate,
                type.systemverilog_enumeration_values[index]);
        }
        if (!value) {
            return { };
        }
        earlier.insert_or_assign(type.enumeration_literals[index], *value);
        result.push_back(*value);
        next = *value + 1U;
    }
    return result;
}

} // namespace

frontend::FunctionDeclaration class_function(
    const frontend::SystemVerilogClassMethod& input)
{
    frontend::FunctionDeclaration output;
    output.name = input.name;
    output.return_type = input.return_type;
    output.arguments = input.arguments;
    output.type_aliases = input.type_aliases;
    output.variables = input.variables;
    output.statements = input.statements;
    output.automatic = true;
    output.lifetime_explicit = true;
    output.pure = input.is_pure;
    output.defined = input.defined;
    output.span = input.span;
    return output;
}

frontend::TaskDeclaration class_task(
    const frontend::SystemVerilogClassMethod& input)
{
    frontend::TaskDeclaration output;
    output.name = input.name;
    output.type_aliases = input.type_aliases;
    output.variables = input.variables;
    output.statements = input.statements;
    output.automatic = true;
    output.lifetime_explicit = true;
    output.span = input.span;
    for (const auto& argument : input.arguments) {
        output.arguments.push_back(task_argument(argument));
    }
    return output;
}

sv::ClassVisibility SystemVerilogHirBuilder::class_visibility(
    const frontend::SystemVerilogClassVisibility visibility) noexcept
{
    switch (visibility) {
    case frontend::SystemVerilogClassVisibility::Public:
        return sv::ClassVisibility::public_access;
    case frontend::SystemVerilogClassVisibility::Protected:
        return sv::ClassVisibility::protected_access;
    case frontend::SystemVerilogClassVisibility::Local:
        return sv::ClassVisibility::local_access;
    }
    return sv::ClassVisibility::public_access;
}

sv::ConstraintExpressionKind SystemVerilogHirBuilder::constraint_kind(
    const frontend::Expression& input) noexcept
{
    using FrontendKind = frontend::ExpressionKind;
    using HirKind = sv::ConstraintExpressionKind;
    switch (input.kind) {
    case FrontendKind::Invalid:
    // A pattern (12.6) is no constraint expression (18.5).
    case FrontendKind::Pattern:
        return HirKind::invalid;
    case FrontendKind::Identifier:
        return HirKind::name;
    case FrontendKind::IntegerLiteral:
        return HirKind::integer_literal;
    case FrontendKind::BooleanLiteral:
        return HirKind::boolean_literal;
    case FrontendKind::LogicLiteral:
        return HirKind::logic_literal;
    case FrontendKind::StringLiteral:
        return HirKind::string_literal;
    case FrontendKind::Unary:
    case FrontendKind::Update:
        return HirKind::unary;
    case FrontendKind::Binary:
        return HirKind::binary;
    case FrontendKind::Index:
        return HirKind::index;
    case FrontendKind::Slice:
        return HirKind::slice;
    case FrontendKind::Aggregate:
    case FrontendKind::DefaultChoice:
        return HirKind::assignment_pattern;
    case FrontendKind::Concatenation:
        return HirKind::concatenation;
    case FrontendKind::Replication:
        return HirKind::replication;
    case FrontendKind::Conditional:
        return HirKind::conditional;
    case FrontendKind::Call:
        switch (input.marker) {
        case support::ExpressionMarker::inside_range:
            return HirKind::inside_range;
        case support::ExpressionMarker::constraint_dist_equal:
        case support::ExpressionMarker::constraint_dist_divide:
            return HirKind::distribution_item;
        case support::ExpressionMarker::constraint_block:
            return HirKind::constraint_block;
        case support::ExpressionMarker::constraint_implies:
            return HirKind::implication;
        case support::ExpressionMarker::constraint_if:
            return HirKind::conditional_constraint;
        case support::ExpressionMarker::constraint_foreach:
            return HirKind::foreach_constraint;
        case support::ExpressionMarker::constraint_solve_before:
            return HirKind::solve_before;
        case support::ExpressionMarker::constraint_solve_list:
            return HirKind::solve_list;
        case support::ExpressionMarker::constraint_unique:
            return HirKind::unique_constraint;
        default:
            break;
        }
        if (input.text == "?:")
            return HirKind::conditional;
        if (input.text == "inside")
            return HirKind::inside_set;
        if (input.text == "dist")
            return HirKind::distribution;
        if (input.text == "soft")
            return HirKind::soft;
        return HirKind::call;
    }
    return HirKind::invalid;
}

sv::ConstraintExpression SystemVerilogHirBuilder::constraint_expression(
    const frontend::Expression& input)
{
    sv::ConstraintExpression output;
    output.kind = constraint_kind(input);
    output.text = input.text;
    output.marker = input.marker;
    output.marker_argument = input.marker_argument;
    output.builtin_method = input.builtin_method;
    // A selected name `a.m` keeps the built-in method its member names (the
    // call `a.m` without parentheses, IEEE 1800-2023 13.4.5, 7.5.2).
    if (output.kind == sv::ConstraintExpressionKind::name
        && input.name_components.size() > 1U
        && !input.name_components.back().scoped) {
        output.builtin_method
            = support::builtin_method_named(input.name_components.back().name);
    }
    output.call_kind = systemverilog_call_kind(input);
    output.system_tf = systemverilog_hir_detail::systemverilog_system_tf(input);
    output.cast_target = input.systemverilog_cast_target;
    output.cast_builtin = input.systemverilog_cast_builtin;
    output.source = source(input.span);
    for (const auto& operand : input.operands) {
        output.operands.push_back(constraint_expression(operand));
    }
    return output;
}

sv::TypeReference SystemVerilogHirBuilder::class_property_type(
    const frontend::Type& input,
    const semantic::SourceSpanId type_source)
{
    sv::TypeReference output;
    const auto spelling = input.named_type.empty()
        ? input.spelling
        : input.named_type;
    output.target = { { }, type_source, spelling };
    // A std package class is a named type (IEEE 1800-2023 9.7, 15.3,
    // 15.4, 8.30); its kind travels whether or not the name is kept. A
    // type or class of that name visible here hides the std package's
    // wildcard import (26.7).
    output.standard_class = output.target.target.valid()
            || !input.systemverilog_class_declaration.empty()
        ? support::SystemVerilogStandardClass::none
        : input.systemverilog_standard_class;
    if (input.named_type.empty()) {
        output.builtin = input.systemverilog_builtin;
        output.net_kind = input.systemverilog_net_kind;
    }
    output.class_scope = input.systemverilog_type_scope;
    output.signed_value = input.is_signed;
    output.executable_width = input.width();
    output.four_state = input.domain == frontend::ValueDomain::Logic4
        || input.domain == frontend::ValueDomain::Integer;
    if (!input.systemverilog_class_declaration.empty()) {
        output.value_form = sv::TypeForm::class_handle;
        output.class_identity = input.systemverilog_class_declaration;
    } else if (input.domain == frontend::ValueDomain::String) {
        output.value_form = sv::TypeForm::string;
    } else if (input.systemverilog_container) {
        switch (input.systemverilog_container->kind) {
        case frontend::SystemVerilogContainerKind::DynamicArray:
            output.container_form = sv::TypeForm::dynamic_array;
            break;
        case frontend::SystemVerilogContainerKind::Queue:
            output.container_form = sv::TypeForm::queue;
            break;
        case frontend::SystemVerilogContainerKind::AssociativeArray:
            output.container_form = sv::TypeForm::associative_array;
            if (input.systemverilog_container->associative_index_type) {
                const auto index_type = class_property_type(
                    *input.systemverilog_container->associative_index_type,
                    type_source);
                output.associative_index = index_type.target;
                output.associative_index_metadata
                    = sv::make_associative_index_metadata(index_type);
            }
            break;
        case frontend::SystemVerilogContainerKind::StaticArray:
            output.container_form = sv::TypeForm::static_array;
            break;
        }
    } else if (!input.enumeration_literals.empty()) {
        output.value_form = sv::TypeForm::enumeration;
    } else {
        output.value_form = sv::TypeForm::packed_integral;
    }
    if (input.packed_range) {
        output.packed_range = packed_range(*input.packed_range, type_source);
    }
    return output;
}

bool SystemVerilogHirBuilder::owner_matches(
    const std::string_view owner,
    const std::string_view selected) noexcept
{
    return owner == selected
        || (owner.size() > selected.size() + 2U
            && owner.ends_with(selected)
            && owner[owner.size() - selected.size() - 1U] == ':');
}

namespace {

// BD2 E2 shadow helpers (verify only): the 2ca63ec8 specialization walks.
[[nodiscard]] const frontend::SystemVerilogClassSpecialization*
old_base_specialization(
    const std::span<const frontend::SystemVerilogClassSpecialization> all,
    const std::string_view base_identity)
{
    const auto base = std::ranges::find(all, base_identity,
        &frontend::SystemVerilogClassSpecialization::specialization_identity);
    return base == all.end() ? nullptr : &*base;
}

[[nodiscard]] bool old_specializes_or_derives(
    const std::span<const frontend::SystemVerilogClassSpecialization> all,
    const frontend::SystemVerilogClassSpecialization& specialization,
    const std::string_view declaration_identity)
{
    const auto* current = &specialization;
    while (current != nullptr) {
        if (current->declaration_identity == declaration_identity)
            return true;
        if (current->base_specialization_identity.empty())
            return false;
        current = old_base_specialization(
            all, current->base_specialization_identity);
    }
    return false;
}

// The specializations (positions, in order) deriving from the declaration,
// compared with the list the index answered (null = no entry).
void shadow_check_deriving(
    const std::span<const frontend::SystemVerilogClassSpecialization> all,
    const std::string_view declaration_identity,
    const std::vector<std::size_t>* indexed, const char* site)
{
    // The index is fixed once built, so each (specializations, identity) is
    // checked once.
    static thread_local std::set<
        std::tuple<const void*, std::size_t, std::string>> checked;
    if (!checked.emplace(all.data(), all.size(),
                 std::string { declaration_identity }).second) {
        return;
    }
    std::vector<std::size_t> old_positions;
    for (std::size_t position = 0; position < all.size(); ++position) {
        if (old_specializes_or_derives(
                all, all[position], declaration_identity)) {
            old_positions.push_back(position);
        }
    }
    static const std::vector<std::size_t> none;
    if (old_positions != (indexed == nullptr ? none : *indexed)) {
        semantic::detail::lookup_shadow_mismatch(site);
    }
}

} // namespace

void SystemVerilogHirBuilder::build_specialization_index() const
{
    auto& index = specializations_;
    if (index.built) {
        return;
    }
    index.built = true;
    for (std::size_t position = 0; position < class_specializations_.size();
        ++position) {
        const auto& specialization = class_specializations_[position];
        index.by_identity.try_emplace(
            specialization.specialization_identity, position);
        auto& declared
            = index.by_declaration[specialization.declaration_identity];
        if (declared.first++ == 0U) {
            declared.second = position;
        }
    }
    // Each specialization joins the list of every declaration identity on
    // its base chain (the first-match walk specializes_or_derives made), once.
    std::unordered_set<std::string_view> joined;
    for (std::size_t position = 0; position < class_specializations_.size();
        ++position) {
        joined.clear();
        const auto* current = &class_specializations_[position];
        for (std::size_t steps = 0;
            current != nullptr && steps <= class_specializations_.size();
            ++steps) {
            if (joined.insert(current->declaration_identity).second) {
                index.deriving[current->declaration_identity].push_back(
                    position);
            }
            if (current->base_specialization_identity.empty()) {
                break;
            }
            const auto base
                = index.by_identity.find(current->base_specialization_identity);
            current = base == index.by_identity.end()
                ? nullptr
                : &class_specializations_[base->second];
        }
        std::unordered_set<std::string> seen;
        for (std::size_t property = 0;
            property < class_specializations_[position].properties.size();
            ++property) {
            const auto& layout
                = class_specializations_[position].properties[property];
            if (seen.insert(layout.owner_identity + '\0' + layout.name).second) {
                index.layouts[layout.owner_identity + '\0' + layout.name]
                    .emplace_back(position, property);
            }
        }
    }
}

bool SystemVerilogHirBuilder::specializes_or_derives(
    const frontend::SystemVerilogClassSpecialization& specialization,
    const std::string_view declaration_identity) const
{
    const auto indexed = [&]() -> bool {
        const auto* current = &specialization;
        build_specialization_index();
        // BD2 E1 R2: the first specialization of an identity, from the index.
        while (current != nullptr) {
            if (current->declaration_identity == declaration_identity)
                return true;
            if (current->base_specialization_identity.empty())
                return false;
            const auto base = specializations_.by_identity.find(
                current->base_specialization_identity);
            current = base == specializations_.by_identity.end()
                ? nullptr
                : &class_specializations_[base->second];
        }
        return false;
    };
    const bool result = indexed();
    if (semantic::detail::verify_lookup_shadow()
        && old_specializes_or_derives(
               class_specializations_, specialization, declaration_identity)
            != result) {
        semantic::detail::lookup_shadow_mismatch(
            "application_systemverilog_class_hir.cpp:specializes_or_derives: "
            "base specialization walk");
    }
    return result;
}

std::vector<std::string_view> SystemVerilogHirBuilder::visible_property_owners(
    const frontend::SystemVerilogClassSpecialization& specialization,
    const std::string_view declaration_identity,
    const bool from_base) const
{
    std::vector<std::string_view> owners;
    bool reached = false;
    const auto* current = &specialization;
    for (std::size_t steps = 0; current != nullptr
         && steps <= class_specializations_.size(); ++steps) {
        if (current->declaration_identity == declaration_identity) {
            reached = true;
            if (!from_base) {
                owners.push_back(current->declaration_identity);
            }
        } else if (reached) {
            owners.push_back(current->declaration_identity);
        }
        if (current->base_specialization_identity.empty()) {
            break;
        }
        build_specialization_index();
        const auto* const stepped_from = current;
        const auto base = specializations_.by_identity.find(
            current->base_specialization_identity);
        current = base == specializations_.by_identity.end()
            ? nullptr
            : &class_specializations_[base->second];
        if (semantic::detail::verify_lookup_shadow()
            && current
                != old_base_specialization(class_specializations_,
                    stepped_from->base_specialization_identity)) {
            semantic::detail::lookup_shadow_mismatch(
                "application_systemverilog_class_hir.cpp:"
                "visible_property_owners: base specialization by identity");
        }
    }
    return owners;
}

std::optional<sv::ConstraintBinding> SystemVerilogHirBuilder::property_binding(
    const frontend::SystemVerilogClassDeclaration& declaration,
    const frontend::SystemVerilogClassSpecialization& specialization,
    std::string spelling,
    const semantic::SourceSpanId binding_source)
{
    enum class Selection {
        ordinary,
        this_object,
        super_object,
        qualified,
    };
    auto selection = Selection::ordinary;
    std::string owner;
    if (spelling.starts_with("this.")) {
        spelling.erase(0, 5U);
        selection = Selection::this_object;
    } else if (spelling.starts_with("super.")) {
        spelling.erase(0, 6U);
        selection = Selection::super_object;
    } else if (const auto separator = spelling.rfind("::");
        separator != std::string::npos) {
        owner = spelling.substr(0, separator);
        spelling.erase(0, separator + 2U);
        selection = Selection::qualified;
    }
    // A constraint's names are those of the class that declares it: its
    // own properties and its base classes', never those of a class derived
    // from it, which only hide them in the derived class's own code (IEEE
    // 1800-2023 8.14, 18.5). `super.` starts at the base class (8.15).
    const auto visible = visible_property_owners(
        specialization, declaration.canonical_identity,
        selection == Selection::super_object);
    const auto found = std::ranges::find_if(
        specialization.properties.rbegin(),
        specialization.properties.rend(),
        [&](const frontend::SystemVerilogClassPropertyLayout& property) {
            if (property.name != spelling)
                return false;
            if (selection == Selection::qualified)
                return owner_matches(property.owner_identity, owner);
            return std::ranges::find(visible, property.owner_identity)
                != visible.end();
        });
    if (found == specialization.properties.rend())
        return std::nullopt;
    sv::ConstraintBinding binding;
    binding.kind = sv::ConstraintReferenceKind::property;
    binding.specialization_identity = std::string {
        sv::generated_specialization_source(
            specialization.specialization_identity) };
    binding.canonical_identity = found->owner_identity + "::" + found->name;
    binding.type = class_property_type(found->type, binding_source);
    // An unpacked structure is held as its packed image.
    if (!binding.type.executable_width
        && found->type.packed_aggregate
            == frontend::PackedAggregateKind::UnpackedStruct) {
        binding.type.executable_width = structure_image_width(found->type);
    }
    // The elements of an array of an enumeration are enumerated values.
    if (found->type.systemverilog_container
        && (!found->type.enumeration_literals.empty()
            || (found->type.systemverilog_container->element_types.size() == 1U
                && !found->type.systemverilog_container->element_types.front()
                        .enumeration_literals.empty()))) {
        binding.type.value_form = sv::TypeForm::enumeration;
    }
    // A property of this class keeps its declared type, as its runtime
    // descriptor does, so an enumeration keeps its nominal type.
    if (found->owner_identity == declaration.canonical_identity) {
        const auto declared = std::ranges::find_if(declaration.properties,
            [&](const frontend::SystemVerilogClassProperty& property) {
                return property.declaration.name == found->name;
            });
        if (declared != declaration.properties.end()
            && !declared->declaration.type.enumeration_literals.empty()) {
            const auto declared_type = class_property_type(
                declared->declaration.type, binding_source);
            binding.type.target = declared_type.target;
            binding.type.value_form = declared_type.value_form;
        }
    }
    // A class constant, such as a class enum literal, is a constant of
    // the constraint (IEEE 1800-2017 18.5.1).
    if (found->is_static && found->is_const && found->initializer) {
        if (const auto value = class_constant_value(*found->initializer)) {
            binding.constant_value = std::to_string(*value);
        }
    }
    return binding;
}

// `h.m` through a class-handle property names property m of the object h
// refers to; a constraint may name the members of a random handle's object
// (IEEE 1800-2017 18.5.9). Its identity joins each property's canonical
// identity with '.', the key the randomizer gives that object's variable.
std::optional<sv::ConstraintBinding>
SystemVerilogHirBuilder::dotted_property_binding(
    const frontend::SystemVerilogClassSpecialization& specialization,
    std::string_view spelling,
    const semantic::SourceSpanId binding_source)
{
    if (spelling.starts_with("this.")) {
        spelling.remove_prefix(5U);
    }
    if (spelling.find('.') == std::string_view::npos
        || spelling.find("::") != std::string_view::npos) {
        return std::nullopt;
    }
    const auto* current = &specialization;
    std::string identity;
    while (true) {
        const auto dot = spelling.find('.');
        const auto segment = spelling.substr(0U, dot);
        const auto found = std::ranges::find_if(
            current->properties.rbegin(), current->properties.rend(),
            [&](const frontend::SystemVerilogClassPropertyLayout& property) {
                return property.name == segment;
            });
        if (found == current->properties.rend() || found->is_static) {
            return std::nullopt;
        }
        if (!identity.empty()) {
            identity += '.';
        }
        identity += found->owner_identity + "::" + found->name;
        if (dot == std::string_view::npos) {
            sv::ConstraintBinding binding;
            binding.kind = sv::ConstraintReferenceKind::property;
            binding.specialization_identity = std::string {
                sv::generated_specialization_source(
                    specialization.specialization_identity) };
            binding.canonical_identity = std::move(identity);
            binding.type = class_property_type(found->type, binding_source);
            return binding;
        }
        const auto& type = found->type;
        // `s.m.n` through a structure property names its member variable
        // `s.m.n`, which the randomizer gives each member (IEEE 1800-2017
        // 7.2, 18.4).
        if (!type.systemverilog_container && is_structure(type)) {
            const frontend::Type* aggregate = &type;
            auto rest = spelling.substr(dot + 1U);
            while (true) {
                const auto next = rest.find('.');
                const auto member_name = rest.substr(0U, next);
                const auto member = std::ranges::find(
                    aggregate->packed_members, member_name,
                    &frontend::PackedMember::name);
                if (member == aggregate->packed_members.end()) {
                    return std::nullopt;
                }
                identity += '.';
                identity += member_name;
                frontend::Type member_type;
                if (member->nested_types.empty()) {
                    member_type.domain = member->domain;
                    member_type.spelling = member->spelling;
                    member_type.systemverilog_builtin
                        = member->systemverilog_builtin;
                    member_type.packed_range = member->packed_range;
                    member_type.is_signed = member->is_signed;
                } else {
                    member_type = member->nested_types.front();
                }
                if (next == std::string_view::npos) {
                    sv::ConstraintBinding binding;
                    binding.kind = sv::ConstraintReferenceKind::property;
                    binding.specialization_identity = std::string {
                        sv::generated_specialization_source(
                            specialization.specialization_identity) };
                    binding.canonical_identity = std::move(identity);
                    binding.type
                        = class_property_type(member_type, binding_source);
                    if (!binding.type.executable_width) {
                        binding.type.executable_width
                            = structure_image_width(member_type);
                    }
                    return binding;
                }
                if (member->nested_types.empty()
                    || member_type.systemverilog_container
                    || !is_structure(member->nested_types.front())) {
                    return std::nullopt;
                }
                aggregate = &member->nested_types.front();
                rest.remove_prefix(next + 1U);
            }
        }
        if (type.systemverilog_class_declaration.empty()
            || type.systemverilog_container) {
            return std::nullopt;
        }
        // BD2 E1 R2: the first specialization named like the class wins;
        // else the only specialization of the declaration.
        build_specialization_index();
        const frontend::SystemVerilogClassSpecialization* next = nullptr;
        if (const auto named = specializations_.by_identity.find(
                type.systemverilog_class_name);
            named != specializations_.by_identity.end()) {
            next = &class_specializations_[named->second];
        } else if (const auto declared = specializations_.by_declaration.find(
                       type.systemverilog_class_declaration);
                   declared != specializations_.by_declaration.end()
            && declared->second.first == 1U) {
            next = &class_specializations_[declared->second.second];
        }
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 loop.
            const frontend::SystemVerilogClassSpecialization* old_next
                = nullptr;
            std::size_t old_matches { };
            for (const auto& candidate : class_specializations_) {
                if (candidate.specialization_identity
                    == type.systemverilog_class_name) {
                    old_next = &candidate;
                    old_matches = 1U;
                    break;
                }
                if (candidate.declaration_identity
                    == type.systemverilog_class_declaration) {
                    old_next = &candidate;
                    ++old_matches;
                }
            }
            if (old_next == nullptr || old_matches != 1U) {
                old_next = nullptr;
            }
            if (old_next != next) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_systemverilog_class_hir.cpp:"
                    "dotted_property_binding: specialization of the class "
                    "type");
            }
        }
        if (next == nullptr) {
            return std::nullopt;
        }
        current = next;
        spelling.remove_prefix(dot + 1U);
    }
}

std::optional<sv::ConstraintBinding> SystemVerilogHirBuilder::parameter_binding(
    const frontend::SystemVerilogClassDeclaration& declaration,
    const frontend::SystemVerilogClassSpecialization& specialization,
    const std::string_view spelling,
    const semantic::SourceSpanId binding_source)
{
    const auto value = std::ranges::find(
        specialization.parameter_values,
        spelling,
        &std::pair<std::string, std::string>::first);
    if (value == specialization.parameter_values.end())
        return std::nullopt;
    const auto formal = std::ranges::find(
        declaration.parameters,
        spelling,
        &frontend::ParameterDeclaration::name);
    if (formal == declaration.parameters.end())
        return std::nullopt;
    sv::ConstraintBinding binding;
    binding.kind = sv::ConstraintReferenceKind::parameter;
    binding.specialization_identity = std::string {
        sv::generated_specialization_source(
            specialization.specialization_identity) };
    binding.canonical_identity = declaration.canonical_identity
        + "::" + std::string { spelling };
    binding.type = class_property_type(formal->type, binding_source);
    binding.constant_value = value->second;
    return binding;
}

void SystemVerilogHirBuilder::collect_unit_parameters(
    const frontend::ParsedDesign& parsed)
{
    unit_parameters_.clear();
    for (const auto& unit : parsed.units) {
        if (unit.language == frontend::Language::Vhdl2008) {
            continue;
        }
        for (const auto& parameter : unit.parameters) {
            if (parameter.kind == frontend::ParameterKind::Type
                || parameter.type.domain == frontend::ValueDomain::String) {
                continue;
            }
            unit_parameters_.emplace(parameter.name,
                UnitParameter { unit.name, parameter.type,
                    class_constant_value(parameter.default_value) });
        }
    }
}

std::optional<sv::ConstraintBinding>
SystemVerilogHirBuilder::unit_parameter_binding(
    const frontend::SystemVerilogClassDeclaration& declaration,
    const frontend::SystemVerilogClassSpecialization& specialization,
    const std::string_view spelling,
    const semantic::SourceSpanId binding_source)
{
    // The class's own unit first; otherwise a name only one unit declares.
    const auto [first, last] = unit_parameters_.equal_range(spelling);
    const UnitParameter* selected = nullptr;
    std::size_t candidates { };
    for (auto entry = first; entry != last; ++entry) {
        const auto& unit = entry->second.unit;
        if (!unit.empty()
            && declaration.canonical_identity.find("::" + unit + "::")
                != std::string::npos) {
            selected = &entry->second;
            candidates = 1U;
            break;
        }
        // Only a class of the unit reads a value its instance computes.
        if (!entry->second.value) {
            continue;
        }
        ++candidates;
        selected = &entry->second;
    }
    if (selected == nullptr || candidates != 1U) {
        return std::nullopt;
    }
    sv::ConstraintBinding binding;
    binding.kind = sv::ConstraintReferenceKind::parameter;
    binding.specialization_identity = std::string {
        sv::generated_specialization_source(
            specialization.specialization_identity) };
    binding.canonical_identity = selected->unit + "::" + std::string { spelling };
    binding.type = class_property_type(selected->type, binding_source);
    if (!binding.type.executable_width) {
        binding.type.executable_width = 32U;
        binding.type.signed_value = true;
    }
    if (selected->value) {
        binding.constant_value = std::to_string(*selected->value);
    }
    return binding;
}

std::optional<sv::ConstraintBinding>
SystemVerilogHirBuilder::state_variable_binding(
    const frontend::SystemVerilogClassDeclaration& declaration,
    const frontend::SystemVerilogClassSpecialization& specialization,
    const std::string_view spelling)
{
    // Only a simple name; a hierarchical or scoped name is not a variable
    // of the declaring unit.
    if (spelling.empty()
        || spelling.find_first_of(".:") != std::string_view::npos) {
        return std::nullopt;
    }
    const sv::Declaration* selected = nullptr;
    std::string owner;
    std::size_t candidates { };
    // BD2 E1 R2: the units whose name sits between two `::` of the class
    // identity (`::name::` is a substring exactly then), from the unit name
    // index; each once, in table order.
    std::vector<std::size_t> owner_units;
    {
        const std::string_view identity { declaration.canonical_identity };
        std::vector<std::size_t> separators;
        for (std::size_t at = identity.find("::"); at != std::string_view::npos;
            at = identity.find("::", at + 1U)) {
            separators.push_back(at);
        }
        std::unordered_set<std::string_view> tried;
        for (std::size_t first = 0; first < separators.size(); ++first) {
            for (std::size_t second = first + 1U; second < separators.size();
                ++second) {
                if (separators[second] < separators[first] + 2U) {
                    continue;
                }
                const auto candidate_name = identity.substr(
                    separators[first] + 2U,
                    separators[second] - separators[first] - 2U);
                if (!tried.insert(candidate_name).second) {
                    continue;
                }
                for (const auto position :
                    model_symbols_.hir_units_named(candidate_name)) {
                    owner_units.push_back(position);
                }
            }
        }
        std::ranges::sort(owner_units);
        owner_units.erase(std::unique(owner_units.begin(), owner_units.end()),
            owner_units.end());
    }
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 scan of every unit.
        std::vector<std::size_t> old_units;
        for (std::size_t position = 0; position < hir_.units().size();
            ++position) {
            if (declaration.canonical_identity.find(
                    "::" + hir_.units()[position].name + "::")
                != std::string::npos) {
                old_units.push_back(position);
            }
        }
        if (old_units != owner_units) {
            semantic::detail::lookup_shadow_mismatch(
                "application_systemverilog_class_hir.cpp:"
                "state_variable_binding: units named in the class identity");
        }
    }
    for (const auto unit_position : owner_units) {
        const auto& unit = hir_.units()[unit_position];
        for (const auto id : unit.declarations) {
            const auto* candidate = hir_.find_declaration(id);
            if (candidate == nullptr || candidate->scope != unit.scope
                || candidate->name != spelling
                || (candidate->form != sv::DeclarationForm::variable
                    && candidate->form != sv::DeclarationForm::net)
                || !candidate->declared_value || !candidate->type) {
                continue;
            }
            selected = candidate;
            owner = unit.name;
            ++candidates;
        }
    }
    if (selected == nullptr || candidates != 1U) {
        return std::nullopt;
    }
    sv::ConstraintBinding binding;
    binding.kind = sv::ConstraintReferenceKind::state;
    binding.specialization_identity = std::string {
        sv::generated_specialization_source(
            specialization.specialization_identity) };
    binding.canonical_identity
        = "$state::" + owner + "::" + std::string { spelling };
    binding.type = *selected->type;
    binding.declaration = selected->id;
    return binding;
}

std::optional<sv::ConstraintBinding> SystemVerilogHirBuilder::method_binding(
    const frontend::SystemVerilogClassSpecialization& specialization,
    std::string spelling,
    const semantic::SourceSpanId binding_source)
{
    if (spelling.starts_with('.'))
        spelling.erase(0, 1U);
    if (const auto separator = spelling.rfind("::");
        separator != std::string::npos) {
        spelling.erase(0, separator + 2U);
    }
    const auto found = std::ranges::find(
        specialization.methods,
        spelling,
        &frontend::SystemVerilogClassMethodProfile::name);
    if (found == specialization.methods.end())
        return std::nullopt;
    sv::ConstraintBinding binding;
    binding.kind = sv::ConstraintReferenceKind::method;
    binding.specialization_identity = std::string {
        sv::generated_specialization_source(
            specialization.specialization_identity) };
    binding.canonical_identity = found->canonical_identity;
    binding.type = class_property_type(found->return_type, binding_source);
    return binding;
}

void SystemVerilogHirBuilder::resolve_constraint_expression(
    sv::ConstraintExpression& expression,
    const frontend::SystemVerilogClassDeclaration& declaration,
    const std::optional<std::string_view> enclosing_foreach)
{
    // `a.size` without parentheses calls the size method of array `a`
    // (IEEE 1800-2017 13.4.5).
    // The parser resolved the member of the selected name `array.size`
    // against the built-in method lists (constraint_expression).
    if (expression.kind == sv::ConstraintExpressionKind::name
        && expression.builtin_method == support::BuiltinMethod::size) {
        const auto array = expression.text.substr(
            0, expression.text.size() - 5U);
        // BD2 E1 R2: only the specializations deriving from the class.
        build_specialization_index();
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 filter of every
            // specialization by specializes_or_derives.
            const auto shadow_found = specializations_.deriving.find(
                declaration.canonical_identity);
            shadow_check_deriving(class_specializations_,
                declaration.canonical_identity,
                shadow_found == specializations_.deriving.end()
                    ? nullptr
                    : &shadow_found->second,
                "application_systemverilog_class_hir.cpp:resolve_constraint_expression: specializations deriving from the class (container size)");
        }
        bool container = false;
        if (const auto deriving = specializations_.deriving.find(
                declaration.canonical_identity);
            deriving != specializations_.deriving.end()) {
            container = std::ranges::any_of(deriving->second,
                [&](const std::size_t position) {
                    return std::ranges::any_of(
                        class_specializations_[position].properties,
                        [&](const frontend::SystemVerilogClassPropertyLayout&
                                property) {
                            return property.name == array
                                && property.type.systemverilog_container;
                        });
                });
        }
        if (container) {
            sv::ConstraintExpression receiver;
            receiver.kind = sv::ConstraintExpressionKind::name;
            receiver.text = array;
            receiver.source = expression.source;
            expression.kind = sv::ConstraintExpressionKind::call;
            expression.text = ".size";
            expression.builtin_method = support::BuiltinMethod::size;
            expression.operands = { std::move(receiver) };
        }
    }
    // `T'(x)` with a typedef of a packed integral type casts to its width
    // and signedness (IEEE 1800-2017 6.24.1).
    if (expression.kind == sv::ConstraintExpressionKind::call
        && expression.marker == support::ExpressionMarker::sv_cast
        && expression.cast_target == support::SystemVerilogCastTarget::named) {
        const auto& target = expression.marker_argument;
        // T is the typedef visible from the class (IEEE 1800-2023 23.9): a
        // declaration of the class's scope or an enclosing one, else one a
        // package import of the enclosing design element makes visible
        // (26.3).
        const sv::Declaration* found = nullptr;
        if (const auto class_scope
            = class_scopes_.find(declaration.canonical_identity);
            class_scope != class_scopes_.end()) {
            if (const auto lexical
                = name(target, { }, class_scope->second).selected) {
                found = hir_.find_declaration(*lexical);
            }
            const auto unit_id = scope_unit(class_scope->second);
            // BD2 E1 R2: the first HIR unit with the id, indexed.
            const auto unit_position = model_symbols_.hir_unit_position(unit_id);
            const auto unit = unit_position == SystemVerilogModelSymbols::npos
                ? hir_.units().end()
                : hir_.units().begin()
                    + static_cast<std::ptrdiff_t>(unit_position);
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 find.
                if (std::ranges::find(hir_.units(), unit_id, &sv::Unit::id)
                    != unit) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_systemverilog_class_hir.cpp:"
                        "resolve_constraint_expression: HIR unit by id");
                }
            }
            const auto target_symbol = support::systemverilog_symbol(target);
            if (found == nullptr && unit != hir_.units().end()) {
                for (const auto& imported : unit->imports) {
                    if (!imported.wildcard
                        && (!imported.member
                            || imported.member->symbol != target_symbol)) {
                        continue;
                    }
                    // The first package whose interned name is the import's.
                    const auto packages = model_symbols_.hir_packages_named(
                        imported.package.symbol);
                    if (semantic::detail::verify_lookup_shadow()) {
                        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
                        const auto old_package = std::ranges::find_if(
                            hir_.units(), [&](const sv::Unit& candidate) {
                                return candidate.kind == sv::UnitKind::package
                                    && scope_symbols_.unit_symbol(candidate)
                                    == imported.package.symbol;
                            });
                        if ((old_package == hir_.units().end())
                                != packages.empty()
                            || (!packages.empty()
                                && static_cast<std::size_t>(std::distance(
                                       hir_.units().begin(), old_package))
                                    != packages.front())) {
                            semantic::detail::lookup_shadow_mismatch(
                                "application_systemverilog_class_hir.cpp:"
                                "resolve_constraint_expression: package by "
                                "name");
                        }
                    }
                    if (packages.empty()) {
                        continue;
                    }
                    const auto package = hir_.units().begin()
                        + static_cast<std::ptrdiff_t>(packages.front());
                    for (const auto id : package->declarations) {
                        const auto* candidate = hir_.find_declaration(id);
                        if (candidate != nullptr
                            && candidate->scope == package->scope
                            && candidate->symbol == target_symbol) {
                            found = candidate;
                            break;
                        }
                    }
                    if (found != nullptr) {
                        break;
                    }
                }
            }
        }
        if (found != nullptr
            && found->form == sv::DeclarationForm::typedef_declaration
            && found->type && found->type->packed_dimensions.size() <= 1U) {
            const auto& type = *found->type;
            std::optional<std::uint64_t> width;
            if (type.packed_range && type.packed_range->left
                && type.packed_range->right
                && support::systemverilog_integer_vector(type.builtin)) {
                const auto left = *type.packed_range->left;
                const auto right = *type.packed_range->right;
                width = static_cast<std::uint64_t>(
                    (left > right ? left - right : right - left) + 1);
            } else if (!type.packed_range
                && support::systemverilog_integral(type.builtin)) {
                // Every integral atom, `time` (64 bits, 6.11) among them.
                width = support::systemverilog_builtin_width(type.builtin);
            }
            if (width && *width != 0U && *width <= 4096U) {
                expression.cast_target = type.signed_value
                    ? support::SystemVerilogCastTarget::signed_type
                    : support::SystemVerilogCastTarget::unsigned_type;
                expression.marker_argument = std::to_string(*width);
            }
        }
    }
    // A member of a packed union property (`u.a`) is a constant
    // part-select of the property's bits (IEEE 1800-2017 7.3.1, 18.3).
    // A structure's members are variables of their own (see
    // dotted_property_binding). `s.size` names a member; the size method
    // of an array was rewritten above.
    if (expression.kind == sv::ConstraintExpressionKind::name
        && expression.text.find('.') != std::string::npos) {
        std::string_view path { expression.text };
        if (path.starts_with("this.")) path.remove_prefix(5U);
        const auto dot = path.find('.');
        const auto root = path.substr(0U, dot);
        const frontend::Type* root_type = nullptr;
        build_specialization_index();
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 filter of every
            // specialization by specializes_or_derives.
            const auto shadow_found = specializations_.deriving.find(
                declaration.canonical_identity);
            shadow_check_deriving(class_specializations_,
                declaration.canonical_identity,
                shadow_found == specializations_.deriving.end()
                    ? nullptr
                    : &shadow_found->second,
                "application_systemverilog_class_hir.cpp:resolve_constraint_expression: specializations deriving from the class (root property)");
        }
        if (const auto deriving = specializations_.deriving.find(
                declaration.canonical_identity);
            deriving != specializations_.deriving.end()) {
            for (const auto position : deriving->second) {
                const auto& candidate = class_specializations_[position];
                for (const auto& property : candidate.properties) {
                    if (property.name == root) {
                        root_type = &property.type;
                        break;
                    }
                }
                if (root_type != nullptr) break;
            }
        }
        if (dot != std::string_view::npos && root_type != nullptr
            && !root_type->packed_members.empty()
            && (root_type->packed_aggregate
                    == frontend::PackedAggregateKind::Union
                || root_type->packed_aggregate
                    == frontend::PackedAggregateKind::TaggedUnion)
            && !root_type->systemverilog_container) {
            const frontend::Type* current = root_type;
            std::uint64_t offset { };
            std::optional<std::uint64_t> width;
            auto remaining = path.substr(dot + 1U);
            while (current != nullptr && !remaining.empty()) {
                const auto next = remaining.find('.');
                const auto segment = remaining.substr(0U, next);
                const auto member = std::ranges::find(
                    current->packed_members, segment,
                    &frontend::PackedMember::name);
                if (member == current->packed_members.end()) {
                    width.reset();
                    break;
                }
                if (current->packed_aggregate
                    == frontend::PackedAggregateKind::UnpackedStruct) {
                    // The members after this one fill the lower bits.
                    std::optional<std::uint64_t> below { 0U };
                    for (auto later = std::next(member);
                         below && later != current->packed_members.end();
                         ++later) {
                        const auto later_width = later->nested_types.empty()
                            ? later->width()
                            : structure_image_width(
                                  later->nested_types.front());
                        below = later_width
                            ? std::optional { *below + *later_width }
                            : std::nullopt;
                    }
                    width = member->nested_types.empty() ? member->width()
                        : structure_image_width(
                              member->nested_types.front());
                    if (!below || !width) {
                        width.reset();
                        break;
                    }
                    offset += *below;
                } else {
                    if (!member->width()) {
                        width.reset();
                        break;
                    }
                    offset += member->lsb_offset;
                    width = member->width();
                }
                remaining = next == std::string_view::npos
                    ? std::string_view { }
                    : remaining.substr(next + 1U);
                current = !remaining.empty() && !member->nested_types.empty()
                    ? &member->nested_types.front()
                    : nullptr;
                if (!remaining.empty() && current == nullptr) {
                    width.reset();
                    break;
                }
            }
            if (width && *width != 0U && remaining.empty()) {
                const auto literal = [&](const std::uint64_t value) {
                    sv::ConstraintExpression result;
                    result.kind = sv::ConstraintExpressionKind::integer_literal;
                    result.text = std::to_string(value);
                    result.source = expression.source;
                    return result;
                };
                sv::ConstraintExpression receiver;
                receiver.kind = sv::ConstraintExpressionKind::name;
                receiver.text = std::string { root };
                receiver.source = expression.source;
                expression.kind = sv::ConstraintExpressionKind::slice;
                expression.text = ":";
                expression.operands = { std::move(receiver),
                    literal(offset + *width - 1U), literal(offset) };
            }
        }
    }
    auto foreach_iterator = enclosing_foreach;
    if (expression.kind == sv::ConstraintExpressionKind::foreach_constraint
        && expression.operands.size() == 2U
        && expression.operands[0].kind
            == sv::ConstraintExpressionKind::index
        && expression.operands[0].operands.size() == 2U
        && expression.operands[0].operands[1].kind
            == sv::ConstraintExpressionKind::name) {
        foreach_iterator = expression.operands[0].operands[1].text;
    }
    for (auto& operand : expression.operands) {
        resolve_constraint_expression(operand, declaration, foreach_iterator);
    }
    build_specialization_index();
    const auto deriving_found
        = specializations_.deriving.find(declaration.canonical_identity);
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 filter of every
        // specialization by specializes_or_derives.
        shadow_check_deriving(class_specializations_,
            declaration.canonical_identity,
            deriving_found == specializations_.deriving.end()
                ? nullptr
                : &deriving_found->second,
            "application_systemverilog_class_hir.cpp:"
            "resolve_constraint_expression: specializations deriving from "
            "the class (bindings)");
    }
    static const std::vector<std::size_t> no_specializations;
    for (const auto specialization_position :
        deriving_found == specializations_.deriving.end()
            ? no_specializations
            : deriving_found->second) {
        const auto& specialization
            = class_specializations_[specialization_position];
        std::optional<sv::ConstraintBinding> binding;
        if (expression.kind == sv::ConstraintExpressionKind::name) {
            if (foreach_iterator && expression.text == *foreach_iterator) {
                sv::ConstraintBinding local;
                local.kind = sv::ConstraintReferenceKind::local_variable;
                local.specialization_identity
                    = specialization.specialization_identity;
                local.canonical_identity = declaration.canonical_identity
                    + "::$foreach::" + expression.text;
                local.type.target = { { }, expression.source, { } };
                sv::set_builtin_type(local.type, support::SystemVerilogBuiltinType::int_type);
                local.type.value_form = sv::TypeForm::packed_integral;
                local.type.signed_value = true;
                local.type.executable_width = 32;
                local.type.four_state = true;
                binding = std::move(local);
            } else {
                binding = property_binding(
                    declaration, specialization, expression.text,
                    expression.source);
                if (!binding) {
                    binding = dotted_property_binding(
                        specialization, expression.text, expression.source);
                }
                if (!binding) {
                    binding = parameter_binding(
                        declaration, specialization, expression.text,
                        expression.source);
                }
                if (!binding) {
                    binding = unit_parameter_binding(
                        declaration, specialization, expression.text,
                        expression.source);
                }
                // A literal of an enumerated property's type is a constant
                // (IEEE 1800-2017 18.5, 6.19).
                if (!binding) {
                    for (const auto& property : declaration.properties) {
                        const auto& type = property.declaration.type;
                        const auto literal = std::ranges::find(
                            type.enumeration_literals, expression.text);
                        if (literal == type.enumeration_literals.end()) {
                            continue;
                        }
                        const auto values = enumeration_values(type);
                        const auto index = static_cast<std::size_t>(
                            literal - type.enumeration_literals.begin());
                        if (index >= values.size()) {
                            continue;
                        }
                        sv::ConstraintBinding constant;
                        constant.kind = sv::ConstraintReferenceKind::parameter;
                        constant.specialization_identity
                            = specialization.specialization_identity;
                        constant.canonical_identity
                            = declaration.canonical_identity + "::"
                            + expression.text;
                        // The layout gives the width; the declaration the
                        // enumeration's nominal type.
                        const auto layout = std::ranges::find_if(
                            specialization.properties,
                            [&](const frontend::SystemVerilogClassPropertyLayout&
                                    candidate) {
                                return candidate.name
                                        == property.declaration.name
                                    && candidate.owner_identity
                                        == declaration.canonical_identity;
                            });
                        if (layout == specialization.properties.end()) {
                            continue;
                        }
                        constant.type = class_property_type(
                            layout->type, expression.source);
                        const auto declared_type = class_property_type(
                            type, expression.source);
                        constant.type.target = declared_type.target;
                        constant.type.value_form = declared_type.value_form;
                        constant.constant_value
                            = std::to_string(values[index]);
                        binding = std::move(constant);
                        break;
                    }
                }
                // Likewise a literal of the element type of an array, or of
                // an inherited property's type.
                // Structure members count too (`items[i].kind == WRITE`).
                if (!binding) {
                    const auto enumeration = [&](const auto& self,
                                                 const frontend::Type& type,
                                                 const std::size_t depth)
                        -> const frontend::Type* {
                        if (std::ranges::find(type.enumeration_literals,
                                expression.text)
                            != type.enumeration_literals.end()) {
                            return &type;
                        }
                        if (depth == 8U) {
                            return nullptr;
                        }
                        if (type.systemverilog_container) {
                            for (const auto& element :
                                type.systemverilog_container->element_types) {
                                if (const auto* found
                                    = self(self, element, depth + 1U)) {
                                    return found;
                                }
                            }
                        }
                        for (const auto& member : type.packed_members) {
                            for (const auto& nested : member.nested_types) {
                                if (const auto* found
                                    = self(self, nested, depth + 1U)) {
                                    return found;
                                }
                            }
                        }
                        return nullptr;
                    };
                    for (const auto& layout : specialization.properties) {
                        const frontend::Type* type
                            = enumeration(enumeration, layout.type, 0U);
                        if (type == nullptr) {
                            continue;
                        }
                        const auto literal = std::ranges::find(
                            type->enumeration_literals, expression.text);
                        const auto values = enumeration_values(*type);
                        const auto index = static_cast<std::size_t>(
                            literal - type->enumeration_literals.begin());
                        if (index >= values.size()) {
                            continue;
                        }
                        sv::ConstraintBinding constant;
                        constant.kind = sv::ConstraintReferenceKind::parameter;
                        constant.specialization_identity
                            = specialization.specialization_identity;
                        constant.canonical_identity
                            = layout.owner_identity + "::" + expression.text;
                        constant.type = class_property_type(
                            *type, expression.source);
                        constant.type.container_form.reset();
                        constant.type.value_form = sv::TypeForm::enumeration;
                        constant.constant_value
                            = std::to_string(values[index]);
                        binding = std::move(constant);
                        break;
                    }
                }
                // A variable of the enclosing unit is a state variable of
                // the solve (IEEE 1800-2017 18.5); every class-scope
                // meaning of the name takes precedence.
                if (!binding) {
                    binding = state_variable_binding(
                        declaration, specialization, expression.text);
                }
            }
        } else if (expression.kind == sv::ConstraintExpressionKind::call) {
            binding = method_binding(
                specialization, expression.text, expression.source);
        }
        if (binding)
            expression.bindings.push_back(std::move(*binding));
    }
}

semantic::ScopeId SystemVerilogHirBuilder::ensure_compilation_unit(
    const frontend::SourceSpan& span,
    const std::string_view source_library,
    const std::string_view compilation_unit_identity,
    const frontend::StandardRevision standard_revision,
    const std::string_view compatibility_profile,
    const std::string_view canonical_parent)
{
    const auto separator = canonical_parent.find("::");
    const auto library = separator == std::string_view::npos
        ? source_library
        : canonical_parent.substr(0, separator);
    const auto name = separator == std::string_view::npos
        ? canonical_parent
        : canonical_parent.substr(separator + 2U);
    // BD2 E1 R2: the first compilation unit of (library, name), indexed.
    const auto existing
        = model_symbols_.hir_compilation_unit_position(library, name);
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_existing = std::ranges::find_if(
            hir_.units(), [&](const sv::Unit& unit) {
                const auto unit_library = unit.library.empty()
                    ? std::string_view { "work" }
                    : std::string_view { unit.library };
                return unit.kind == sv::UnitKind::compilation_unit
                    && unit_library == library && unit.name == name;
            });
        const auto old_position = old_existing == hir_.units().end()
            ? SystemVerilogModelSymbols::npos
            : static_cast<std::size_t>(
                std::distance(hir_.units().begin(), old_existing));
        if (old_position != existing) {
            semantic::detail::lookup_shadow_mismatch(
                "application_systemverilog_class_hir.cpp:"
                "ensure_compilation_unit: compilation unit by library and "
                "name");
        }
    }
    if (existing != SystemVerilogModelSymbols::npos)
        return hir_.units()[existing].scope;
    if (!name.starts_with("$unit")) {
        throw std::logic_error {
            "SystemVerilog declaration has no semantic owner scope"
        };
    }
    const auto unit_source = source(span);
    const auto unit_origin = model_.add_origin(
        semantic::OriginKind::parsed,
        unit_source,
        std::nullopt,
        std::string { canonical_parent });
    const auto unit_id = model_.add_unit(
        semantic::Language::system_verilog,
        semantic::UnitKind::systemverilog_compilation_unit,
        std::string { library },
        std::string { name },
        { },
        unit_source,
        unit_origin);
    const auto& common = model_.units()[unit_id.value()];
    sv::Unit output;
    output.id = unit_id;
    output.scope = common.scope;
    output.kind = sv::UnitKind::compilation_unit;
    output.library = common.library;
    output.name = common.name;
    output.source = common.source;
    output.origin = common.origin;
    output.compilation_unit_identity = compilation_unit_identity;
    output.standard = std::string {
        frontend::revision_string(standard_revision)
    };
    output.compatibility_profile = compatibility_profile;
    hir_.mutable_units().push_back(std::move(output));
    return common.scope;
}

semantic::ScopeId SystemVerilogHirBuilder::class_parent_scope(
    const frontend::SystemVerilogClassDeclaration& input)
{
    const auto separator = input.canonical_identity.rfind("::");
    if (separator == std::string::npos) {
        throw std::logic_error {
            "SystemVerilog class has no canonical owner identity"
        };
    }
    const auto parent = std::string_view { input.canonical_identity }
                            .substr(0, separator);
    if (const auto enclosing_class = class_scopes_.find(parent);
        enclosing_class != class_scopes_.end()) {
        return enclosing_class->second;
    }
    // BD2 E1 R2: the first unit whose `library::name` is the parent identity.
    const auto enclosing_position
        = model_symbols_.hir_unit_by_qualified_name(parent);
    const auto enclosing_unit = enclosing_position
            == SystemVerilogModelSymbols::npos
        ? hir_.units().end()
        : hir_.units().begin()
            + static_cast<std::ptrdiff_t>(enclosing_position);
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_unit = std::ranges::find_if(
            hir_.units(), [&](const sv::Unit& unit) {
                const auto library = unit.library.empty()
                    ? std::string_view { "work" }
                    : std::string_view { unit.library };
                return parent == std::string { library } + "::" + unit.name;
            });
        if (old_unit != enclosing_unit) {
            semantic::detail::lookup_shadow_mismatch(
                "application_systemverilog_class_hir.cpp:"
                "class_parent_scope: unit by qualified name");
        }
    }
    // A $unit class sees the packages imported where it is declared,
    // among them the one holding the compilation unit's own declarations
    // (IEEE 1800-2023 3.12.1, 26.3), so the names its members use select
    // their declarations here.
    const auto add_compilation_unit_imports = [&](sv::Unit& unit) {
        for (const auto& input_import : input.compilation_unit_imports) {
            const bool known = std::ranges::any_of(unit.imports,
                [&](const sv::Import& existing) {
                    return existing.package.symbol
                            == support::systemverilog_symbol(input_import.package)
                        && (existing.member ? existing.member->symbol
                                            : support::SymbolId { })
                        == (input_import.name.empty()
                                ? support::SymbolId { }
                                : support::systemverilog_symbol(input_import.name));
                });
            if (known) {
                continue;
            }
            sv::Import imported {
                name(input_import.package, input_import.span, unit.scope),
                input_import.name.empty()
                    ? std::nullopt
                    : std::optional<sv::Name> { name(
                          input_import.name, input_import.span, unit.scope) },
                input_import.name.empty(),
                source(input_import.span) };
            imported.source_order = input_import.systemverilog_source_order;
            imported.compilation_unit_package
                = input_import.compilation_unit_package;
            unit.imports.push_back(std::move(imported));
        }
    };
    if (enclosing_unit != hir_.units().end()) {
        if (enclosing_unit->kind == sv::UnitKind::compilation_unit) {
            // The first unit with the id (unit ids are unique: the unit
            // itself).
            const auto same
                = model_symbols_.hir_unit_position(enclosing_unit->id);
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop.
                std::size_t old_same = SystemVerilogModelSymbols::npos;
                for (std::size_t position = 0;
                    position < hir_.units().size(); ++position) {
                    if (hir_.units()[position].id == enclosing_unit->id) {
                        old_same = position;
                        break;
                    }
                }
                if (old_same != same) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_systemverilog_class_hir.cpp:"
                        "class_parent_scope: compilation unit by id");
                }
            }
            if (same != SystemVerilogModelSymbols::npos) {
                auto& unit = hir_.mutable_units()[same];
                add_compilation_unit_imports(unit);
                return unit.scope;
            }
        }
        return enclosing_unit->scope;
    }
    const auto scope = ensure_compilation_unit(
        input.span,
        input.library,
        input.compilation_unit_identity,
        input.standard_revision,
        input.verilog_compatibility_profile,
        parent);
    // A $unit class keeps the time unit of its compilation unit (IEEE
    // 1800-2023 3.14.2.3).
    // The compilation units of this scope, in table order (indexed). The
    // positions are copied: adding imports interns names but appends no
    // unit.
    const std::vector<std::size_t> scope_units {
        model_symbols_.hir_units_of_scope(scope).begin(),
        model_symbols_.hir_units_of_scope(scope).end()
    };
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every unit
        // (the compilation units of this scope, in table order).
        std::vector<std::size_t> old_positions;
        for (std::size_t position = 0; position < hir_.units().size();
            ++position) {
            if (hir_.units()[position].scope == scope
                && hir_.units()[position].kind
                    == sv::UnitKind::compilation_unit) {
                old_positions.push_back(position);
            }
        }
        std::vector<std::size_t> new_positions;
        for (const auto position : scope_units) {
            if (hir_.units()[position].kind
                == sv::UnitKind::compilation_unit) {
                new_positions.push_back(position);
            }
        }
        if (old_positions != new_positions) {
            semantic::detail::lookup_shadow_mismatch(
                "application_systemverilog_class_hir.cpp:"
                "class_parent_scope: compilation units of the scope");
        }
    }
    for (const auto position : scope_units) {
        auto& unit = hir_.mutable_units()[position];
        if (unit.kind == sv::UnitKind::compilation_unit) {
            if (unit.compilation.time_unit.empty()
                && unit.compilation.time_precision.empty()) {
                unit.compilation.time_unit = input.time_unit;
                unit.compilation.time_precision = input.time_precision;
            }
            add_compilation_unit_imports(unit);
        }
    }
    return scope;
}

std::string SystemVerilogHirBuilder::class_identity(
    const frontend::SystemVerilogClassDeclaration& input,
    const semantic::ScopeId parent_scope) const
{
    // Class resolution assigns library-qualified identities to ordinary
    // unit and compilation-unit declarations. Generate-local declarations
    // do not pass through that inventory, so derive their identity from the
    // semantic owner scope rather than retaining the parser-local label.
    if (!input.canonical_identity.empty() && !input.library.empty())
        return input.canonical_identity;
    // BD2 E1 R2: the first class_scopes_ entry (in key order) whose scope
    // is the parent: the smallest identity recorded for it.
    const auto enclosing_class
        = class_identity_by_scope_.find(parent_scope.value());
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
        const auto old_class = std::ranges::find_if(
            class_scopes_, [&](const auto& item) {
                return item.second == parent_scope;
            });
        if ((old_class == class_scopes_.end())
                != (enclosing_class == class_identity_by_scope_.end())
            || (old_class != class_scopes_.end()
                && old_class->first != enclosing_class->second)) {
            semantic::detail::lookup_shadow_mismatch(
                "application_systemverilog_class_hir.cpp:class_identity: "
                "enclosing class of the scope");
        }
    }
    if (enclosing_class != class_identity_by_scope_.end()) {
        return enclosing_class->second + "::" + input.name;
    }
    const auto unit_id = scope_unit(parent_scope);
    const auto& unit = model_.units().at(unit_id.value());
    std::vector<std::string_view> scopes;
    auto scope = std::optional<semantic::ScopeId> { parent_scope };
    while (scope && *scope != unit.scope) {
        const auto& current = model_.scopes().at(scope->value());
        if (!current.name.empty())
            scopes.push_back(current.name);
        scope = current.parent;
    }
    std::string identity = unit.library.empty() ? "work" : unit.library;
    identity += "::" + unit.name + "::";
    for (auto item = scopes.rbegin(); item != scopes.rend(); ++item) {
        identity += std::string { *item } + '.';
    }
    identity += input.name;
    return identity;
}

sv::ClassRelation SystemVerilogHirBuilder::class_relation(
    const frontend::SystemVerilogClassBase& input,
    const semantic::ScopeId scope,
    const semantic::OriginId parent)
{
    sv::ClassRelation output;
    output.name = input.name;
    output.declaration_identity = input.declaration_identity;
    output.source = source(input.span);
    output.origin = origin(output.source, parent, input.name);
    for (const auto& input_actual : input.parameter_actuals) {
        sv::ActualAssociation actual;
        if (!input_actual.name.empty())
            actual.formal = input_actual.name;
        actual.source = source(input_actual.span);
        if (input_actual.type_actual) {
            actual.kind = sv::ActualKind::type;
            actual.type = type_reference(
                *input_actual.type_actual, input_actual.span,
                scope, output.origin);
        } else if (input_actual.value.kind
            == frontend::ExpressionKind::Invalid) {
            actual.kind = sv::ActualKind::default_value;
        } else {
            actual.expression = expression(
                input_actual.value, scope, output.origin);
        }
        output.actuals.push_back(std::move(actual));
    }
    for (std::size_t index = 0U; index < input.constructor_arguments.size();
         ++index) {
        if (const auto id = expression(
                input.constructor_arguments[index], scope, output.origin)) {
            output.constructor_arguments.push_back(*id);
            output.constructor_argument_names.push_back(
                index < input.constructor_argument_names.size()
                    ? input.constructor_argument_names[index]
                    : std::string { });
        }
    }
    return output;
}

void SystemVerilogHirBuilder::add_class(
    const frontend::SystemVerilogClassDeclaration& input,
    const std::optional<semantic::ScopeId> explicit_parent_scope,
    const std::optional<semantic::DeclarationId> generate_owner,
    const std::string_view alternative_discriminator)
{
    const auto parent_scope = explicit_parent_scope
        ? *explicit_parent_scope
        : class_parent_scope(input);
    sv::ClassDeclaration output;
    const auto generate_separator = input.name.rfind('.');
    output.name = generate_separator == std::string::npos
        ? input.name
        : input.name.substr(generate_separator + 1U);
    output.symbol = support::systemverilog_symbol(output.name);
    output.canonical_identity = class_identity(input, parent_scope);
    output.alternative_discriminator = alternative_discriminator;
    // BD2 E1 R2: the first class declared in the parent scope, indexed.
    const auto enclosing_class_position
        = model_symbols_.hir_class_by_scope(parent_scope);
    if (semantic::detail::verify_lookup_shadow()) {
        // BD2 E2 shadow (verify only): the 2ca63ec8 find.
        const auto old_class = std::ranges::find(
            hir_.classes(), parent_scope, &sv::ClassDeclaration::scope);
        const auto old_position = old_class == hir_.classes().end()
            ? SystemVerilogModelSymbols::npos
            : static_cast<std::size_t>(
                std::distance(hir_.classes().begin(), old_class));
        if (old_position != enclosing_class_position) {
            semantic::detail::lookup_shadow_mismatch(
                "application_systemverilog_class_hir.cpp:add_class: "
                "enclosing class by scope");
        }
    }
    if (enclosing_class_position != SystemVerilogModelSymbols::npos) {
        output.enclosing_identity = sv::class_declaration_identity(
            hir_.classes()[enclosing_class_position]);
    } else if (generate_owner) {
        // A class of a generate block is identified under the block's scope
        // path; its enclosing declaration is the unit (IEEE 1800-2017 27.3).
        const auto& unit = model_.units().at(
            scope_unit(parent_scope).value());
        output.enclosing_identity = (unit.library.empty() ? "work"
                                                          : unit.library)
            + "::" + unit.name;
    } else if (const auto separator
        = output.canonical_identity.rfind("::");
        separator != std::string::npos) {
        output.enclosing_identity = output.canonical_identity.substr(
            0, separator);
    }
    const auto owner_identity = sv::class_declaration_identity(output);
    output.generate_owner = generate_owner;
    output.lifetime = class_lifetime(input.lifetime);
    output.virtual_class = input.is_virtual;
    output.interface_class = input.is_interface;
    output.forward_declaration = input.is_forward_declaration;
    output.end_name = input.end_name;
    output.uvm_role = input.uvm_role;
    output.source = source(input.span);
    const auto parent_origin = model_.scopes()[parent_scope.value()].origin;
    output.origin = origin(
        output.source, parent_origin, owner_identity);
    output.scope = nested_scope(
        parent_scope, output.name, output.source, output.origin);
    class_scopes_.emplace(output.canonical_identity, output.scope);
    if (const auto [recorded, inserted] = class_identity_by_scope_.try_emplace(
            output.scope.value(), output.canonical_identity);
        !inserted && output.canonical_identity < recorded->second) {
        recorded->second = output.canonical_identity;
    }
    class_body_symbols_.insert_or_assign(output.scope.value(), output.symbol);

    for (const auto& parameter : input.parameters) {
        const auto id = add_parameter(parameter, output.scope, output.origin);
        const auto& retained_declaration = declaration(id);
        sv::ClassParameter retained;
        retained.declaration = id;
        retained.name = parameter.name;
        retained.symbol = support::systemverilog_symbol(retained.name);
        retained.type_parameter
            = parameter.kind == frontend::ParameterKind::Type;
        retained.type = retained_declaration.type;
        retained.default_type = retained_declaration.default_type;
        retained.default_value = retained_declaration.initializer;
        retained.source = retained_declaration.source;
        retained.origin = retained_declaration.origin;
        output.parameters.push_back(std::move(retained));
        output.member_declarations.push_back(id);
    }
    if (input.base) {
        if (input.is_interface) {
            output.extended_interfaces.push_back(class_relation(
                *input.base, output.scope, output.origin));
        } else {
            output.base = class_relation(
                *input.base, output.scope, output.origin);
            output.base_declaration_identity
                = input.base->declaration_identity;
        }
    }
    for (const auto& relation : input.extended_interfaces) {
        output.extended_interfaces.push_back(class_relation(
            relation, output.scope, output.origin));
    }
    for (const auto& relation : input.implemented_interfaces) {
        output.implemented_interfaces.push_back(class_relation(
            relation, output.scope, output.origin));
    }
    for (const auto& alias : input.type_aliases) {
        const auto id = add_type_declaration(
            alias, output.scope, output.origin);
        output.type_aliases.push_back(id);
        output.member_declarations.push_back(id);
    }
    for (const auto& property : input.properties) {
        const auto id = add_variable(
            property.declaration, output.scope, output.origin);
        // A class local parameter is a constant of the class scope (IEEE
        // 1800-2017 8.25), which ranges there evaluate.
        if (property.is_parameter && property.declaration.initializer) {
            declaration(id).array_local_parameter = true;
        }
        const auto& retained_declaration = declaration(id);
        sv::ClassProperty retained;
        retained.declaration = id;
        retained.name = property.declaration.name;
        retained.symbol = support::systemverilog_symbol(retained.name);
        retained.owner_identity = owner_identity;
        retained.canonical_identity = owner_identity + "::"
            + property.declaration.name;
        retained.type = *retained_declaration.type;
        retained.initializer = retained_declaration.initializer;
        retained.visibility = class_visibility(property.visibility);
        retained.random_kind = property.is_rand
            ? sv::ClassRandomKind::rand
            : property.is_randc
            ? sv::ClassRandomKind::randc
            : sv::ClassRandomKind::none;
        retained.static_storage = property.is_static;
        retained.constant = property.is_const;
        retained.uvm_role = property.uvm_role;
        retained.parameter = property.is_parameter;
        // An enumeration's literal values; an implicit value follows the
        // previous one (IEEE 1800-2017 6.19).
        retained.enumeration_domain = enumeration_values(
            property.declaration.type);
        // An array of an enumeration: its elements' values, from the
        // layout's alias-expanded element type.
        if (retained.enumeration_domain.empty()
            && property.declaration.type.systemverilog_container) {
            // BD2 E1 R2: the specializations whose first property of this
            // (owner, name) exists, in specialization order, from the
            // layout index; the first whose layout is a one-element
            // container wins.
            build_specialization_index();
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 loop's pick, the
                // (specialization, property) of the first one-element
                // container layout.
                std::optional<std::pair<std::size_t, std::size_t>> old_pick;
                for (std::size_t position = 0;
                    position < class_specializations_.size(); ++position) {
                    const auto& specialization = class_specializations_[position];
                    const auto layout = std::ranges::find_if(
                        specialization.properties,
                        [&](const frontend::SystemVerilogClassPropertyLayout&
                                candidate) {
                            return candidate.name == property.declaration.name
                                && candidate.owner_identity == owner_identity;
                        });
                    if (layout == specialization.properties.end()
                        || !layout->type.systemverilog_container
                        || layout->type.systemverilog_container
                               ->element_types.size() != 1U) {
                        continue;
                    }
                    old_pick = std::pair { position,
                        static_cast<std::size_t>(std::distance(
                            specialization.properties.begin(), layout)) };
                    break;
                }
                std::optional<std::pair<std::size_t, std::size_t>> new_pick;
                if (const auto layouts = specializations_.layouts.find(
                        owner_identity + '\0' + property.declaration.name);
                    layouts != specializations_.layouts.end()) {
                    for (const auto& [specialization_position,
                             property_position] : layouts->second) {
                        const auto& layout
                            = class_specializations_[specialization_position]
                                  .properties[property_position];
                        if (!layout.type.systemverilog_container
                            || layout.type.systemverilog_container
                                   ->element_types.size() != 1U) {
                            continue;
                        }
                        new_pick = std::pair { specialization_position,
                            property_position };
                        break;
                    }
                }
                if (old_pick != new_pick) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_systemverilog_class_hir.cpp:add_class: "
                        "property layout of the container");
                }
            }
            if (const auto layouts = specializations_.layouts.find(
                    owner_identity + '\0' + property.declaration.name);
                layouts != specializations_.layouts.end()) {
                for (const auto& [specialization_position, property_position] :
                    layouts->second) {
                    const auto& layout
                        = class_specializations_[specialization_position]
                              .properties[property_position];
                    if (!layout.type.systemverilog_container
                        || layout.type.systemverilog_container
                               ->element_types.size() != 1U) {
                        continue;
                    }
                    retained.enumeration_domain = enumeration_values(
                        layout.type.systemverilog_container
                            ->element_types.front());
                    if (retained.enumeration_domain.empty()) {
                        retained.enumeration_domain = enumeration_values(
                            layout.type);
                    }
                    break;
                }
            }
        }
        retained.source = retained_declaration.source;
        retained.origin = retained_declaration.origin;
        output.properties.push_back(std::move(retained));
        output.member_declarations.push_back(id);
    }
    for (const auto& method : input.methods) {
        const auto id = method.kind
                == frontend::SystemVerilogClassMethodKind::Task
            ? add_task(class_task(method), output.scope, output.origin)
            : add_function(class_function(method), output.scope, output.origin);
        const auto& retained_declaration = declaration(id);
        sv::ClassMethod retained;
        retained.declaration = id;
        retained.name = method.name;
        retained.symbol = support::systemverilog_symbol(retained.name);
        retained.canonical_identity = method.canonical_identity.empty()
                || !output.alternative_discriminator.empty()
            ? owner_identity + "::" + method.name
            : method.canonical_identity;
        retained.owner_identity = owner_identity;
        retained.profile_identity = method_profile_identity(method);
        retained.kind = class_method_kind(method.kind);
        retained.visibility = class_visibility(method.visibility);
        retained.lifetime = class_lifetime(method.lifetime);
        retained.static_method = method.is_static;
        retained.virtual_method = method.is_virtual;
        retained.pure = method.is_pure;
        retained.final_method = method.is_final;
        retained.external = method.is_extern;
        retained.out_of_block_definition = method.out_of_block_definition;
        retained.defined = method.defined;
        retained.uvm_role = method.uvm_role;
        retained.source = retained_declaration.source;
        retained.origin = retained_declaration.origin;
        output.methods.push_back(std::move(retained));
        output.member_declarations.push_back(id);
    }
    for (const auto& constraint : input.constraints) {
        sv::ClassConstraint retained;
        retained.name = constraint.name;
        retained.canonical_identity = owner_identity + "::"
            + constraint.name;
        retained.owner_identity = owner_identity;
        retained.visibility = class_visibility(constraint.visibility);
        retained.static_constraint = constraint.is_static;
        retained.pure = constraint.is_pure;
        retained.external = constraint.is_extern;
        retained.defined = constraint.defined;
        retained.source = source(constraint.span);
        retained.origin = origin(
            retained.source, output.origin, retained.canonical_identity);
        for (const auto& input_expression : constraint.expressions) {
            auto inlined = input_expression;
            inline_constraint_functions(inlined, input.methods);
            retained.expressions.push_back(constraint_expression(inlined));
        }
        for (auto& retained_expression : retained.expressions) {
            resolve_constraint_expression(retained_expression, input);
        }
        output.constraints.push_back(std::move(retained));
    }
    for (const auto& input_covergroup : input.covergroups) {
        output.covergroups.push_back(covergroup_declaration(
            input_covergroup, output.scope, output.origin));
    }
    for (const auto& nested : input.nested_classes) {
        output.nested_class_identities.push_back(
            sv::class_declaration_identity(
                nested.canonical_identity.empty()
                    ? output.canonical_identity + "::" + nested.name
                    : nested.canonical_identity,
                output.alternative_discriminator));
    }
    const auto class_scope = output.scope;
    hir_.mutable_classes().push_back(std::move(output));
    add_classes(input.nested_classes, class_scope, generate_owner,
        alternative_discriminator);
}

void SystemVerilogHirBuilder::add_classes(
    const std::vector<frontend::SystemVerilogClassDeclaration>& inputs,
    const std::optional<semantic::ScopeId> parent_scope,
    const std::optional<semantic::DeclarationId> generate_owner,
    const std::string_view alternative_discriminator)
{
    for (const auto& input : inputs)
        add_class(input, parent_scope, generate_owner,
            alternative_discriminator);
}

void SystemVerilogHirBuilder::synchronize_generate_class_ownership()
{
    // BD2 E1 R2: the classes of each generate owner, in table order, once
    // (the classes are complete here).
    std::unordered_map<std::uint32_t, std::vector<std::size_t>>
        classes_by_owner;
    for (std::size_t position = 0; position < hir_.classes().size();
        ++position) {
        if (const auto& owner = hir_.classes()[position].generate_owner) {
            classes_by_owner[owner->value()].push_back(position);
        }
    }
    const auto synchronize = [&](const auto& self,
                                 sv::GenerateRegion& region) -> void {
        for (auto& nested : region.nested) {
            self(self, nested);
        }
        region.class_declarations.clear();
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 loop over every class.
            std::vector<std::size_t> old_positions;
            for (std::size_t position = 0; position < hir_.classes().size();
                ++position) {
                if (hir_.classes()[position].generate_owner
                    == region.declaration) {
                    old_positions.push_back(position);
                }
            }
            static const std::vector<std::size_t> no_classes;
            const auto shadow_owned
                = classes_by_owner.find(region.declaration.value());
            if (old_positions
                != (shadow_owned == classes_by_owner.end()
                        ? no_classes
                        : shadow_owned->second)) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_systemverilog_class_hir.cpp:"
                    "synchronize_generate_class_ownership: classes of a "
                    "generate owner");
            }
        }
        if (const auto owned = classes_by_owner.find(region.declaration.value());
            owned != classes_by_owner.end()) {
            for (const auto position : owned->second) {
                region.class_declarations.push_back(
                    sv::class_declaration_identity(hir_.classes()[position]));
            }
        }
        for (auto& alternative : region.alternatives) {
            const auto nested = std::ranges::find_if(
                region.nested, [&](const sv::GenerateRegion& candidate) {
                    return candidate.scope == alternative.scope
                        && candidate.alternative_discriminator
                            == alternative.alternative_discriminator;
                });
            alternative.class_declarations = nested == region.nested.end()
                ? std::vector<std::string> { }
                : nested->class_declarations;
        }
    };
    for (auto& unit : hir_.mutable_units()) {
        for (auto& generate : unit.generates) {
            synchronize(synchronize, generate);
        }
    }
}

void SystemVerilogHirBuilder::compose_constraints()
{
    // BD2 E1 R2: the first class of each (canonical identity, discriminator)
    // and of each identity with an empty discriminator, and the first class
    // holding each constraint block identity, once (the constraint blocks
    // and identities are fixed while composing).
    std::map<std::pair<std::string_view, std::string_view>, std::size_t>
        class_by_identity_discriminator;
    std::unordered_map<std::string_view, std::size_t> class_holding_constraint;
    for (std::size_t position = 0; position < hir_.classes().size();
        ++position) {
        const auto& candidate = hir_.classes()[position];
        class_by_identity_discriminator.try_emplace(
            { candidate.canonical_identity,
                candidate.alternative_discriminator },
            position);
        for (const auto& block : candidate.constraints) {
            class_holding_constraint.try_emplace(
                block.canonical_identity, position);
        }
    }
    std::set<std::string> complete;
    std::set<std::string> active;
    std::function<void(sv::ClassDeclaration&)> compose;
    compose = [&](sv::ClassDeclaration& declaration) {
        const auto declaration_identity
            = sv::class_declaration_identity(declaration);
        if (complete.contains(declaration_identity))
            return;
        if (!active.insert(declaration_identity).second)
            return;
        if (!declaration.base_declaration_identity.empty()) {
            auto base_found = class_by_identity_discriminator.find(
                { declaration.base_declaration_identity,
                    declaration.alternative_discriminator });
            if (base_found == class_by_identity_discriminator.end()) {
                base_found = class_by_identity_discriminator.find(
                    { declaration.base_declaration_identity,
                        std::string_view { } });
            }
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 find_if pair.
                const auto same_base_identity = [&](const auto& candidate) {
                    return candidate.canonical_identity
                        == declaration.base_declaration_identity;
                };
                auto old_base = std::ranges::find_if(
                    hir_.mutable_classes(), [&](const auto& candidate) {
                        return same_base_identity(candidate)
                            && candidate.alternative_discriminator
                                == declaration.alternative_discriminator;
                    });
                if (old_base == hir_.mutable_classes().end()) {
                    old_base = std::ranges::find_if(
                        hir_.mutable_classes(), [&](const auto& candidate) {
                            return same_base_identity(candidate)
                                && candidate.alternative_discriminator
                                       .empty();
                        });
                }
                const auto old_position = old_base
                        == hir_.mutable_classes().end()
                    ? hir_.classes().size()
                    : static_cast<std::size_t>(std::distance(
                        hir_.mutable_classes().begin(), old_base));
                const auto new_position
                    = base_found == class_by_identity_discriminator.end()
                    ? hir_.classes().size()
                    : base_found->second;
                if (old_position != new_position) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_systemverilog_class_hir.cpp:"
                        "compose_constraints: base class by identity and "
                        "discriminator");
                }
            }
            if (base_found != class_by_identity_discriminator.end()) {
                auto& base = hir_.mutable_classes()[base_found->second];
                compose(base);
                declaration.composed_constraints = base.composed_constraints;
            }
        }
        for (const auto& constraint : declaration.constraints) {
            sv::ComposedClassConstraint selected;
            selected.name = constraint.name;
            selected.selected_identity = constraint.canonical_identity;
            selected.mode_enabled = constraint.defined
                && !constraint.pure && !constraint.external;
            const auto inherited = std::ranges::find(
                declaration.composed_constraints,
                constraint.name,
                &sv::ComposedClassConstraint::name);
            if (inherited == declaration.composed_constraints.end()) {
                declaration.composed_constraints.push_back(
                    std::move(selected));
                continue;
            }
            const auto holder = class_holding_constraint.find(
                inherited->selected_identity);
            const auto inherited_owner = holder == class_holding_constraint.end()
                ? hir_.classes().end()
                : hir_.classes().begin()
                    + static_cast<std::ptrdiff_t>(holder->second);
            if (semantic::detail::verify_lookup_shadow()) {
                // BD2 E2 shadow (verify only): the 2ca63ec8 find_if.
                const auto old_owner = std::ranges::find_if(
                    hir_.classes(), [&](const sv::ClassDeclaration& candidate) {
                        return std::ranges::any_of(
                            candidate.constraints,
                            [&](const sv::ClassConstraint& block) {
                                return block.canonical_identity
                                    == inherited->selected_identity;
                            });
                    });
                if (old_owner != inherited_owner) {
                    semantic::detail::lookup_shadow_mismatch(
                        "application_systemverilog_class_hir.cpp:"
                        "compose_constraints: class holding the inherited "
                        "constraint");
                }
            }
            const sv::ClassConstraint* inherited_block = nullptr;
            if (inherited_owner != hir_.classes().end()) {
                const auto block = std::ranges::find(
                    inherited_owner->constraints,
                    inherited->selected_identity,
                    &sv::ClassConstraint::canonical_identity);
                if (block != inherited_owner->constraints.end())
                    inherited_block = &*block;
            }
            selected.overrides = true;
            selected.overridden_identity = inherited->selected_identity;
            selected.override_legal = inherited_block == nullptr
                || inherited_block->static_constraint
                    == constraint.static_constraint;
            *inherited = std::move(selected);
        }
        active.erase(declaration_identity);
        complete.insert(declaration_identity);
    };
    for (auto& declaration : hir_.mutable_classes())
        compose(declaration);
}

} // namespace systemverilog_hir_detail
} // namespace fsim::app::application_detail
