// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/systemverilog_structure_image.hpp"

#include "fsim/support/index_distance.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <limits>
#include <system_error>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::semantic::sv {
namespace {

    // The width of a predefined integer type (IEEE 1800-2017 6.11); a type
    // of no predefined width has none.
    [[nodiscard]] std::optional<std::size_t> integer_type_width(
        const support::SystemVerilogBuiltinType builtin)
    {
        const auto width = support::systemverilog_builtin_width(builtin);
        return width != 0U ? std::optional<std::size_t> { width }
                           : std::nullopt;
    }

    [[nodiscard]] const TypeDefinition* named_definition(
        const Hir& hir, const TypeReference& reference)
    {
        if (reference.target.target.valid()) {
            return hir.find_type(reference.target.target);
        }
        // The written name's own identifier (gate BE R5: its components,
        // never its split spelling).
        const auto path = type_target_path(reference);
        if (path.empty() || path.last().empty()) {
            return nullptr;
        }
        // The only type of this name (none when 0 or 2+), indexed by the
        // Hir (gate BD2 E1: no scan).
        return hir.unique_type_named(path.last());
    }

    // The bits of a packed value of `type` outside any structure.
    [[nodiscard]] std::optional<std::size_t> packed_width(
        const TypeReference& type)
    {
        if (type.executable_width) {
            return static_cast<std::size_t>(*type.executable_width);
        }
        if (type.packed_range && type.packed_range->left
            && type.packed_range->right) {
            return static_cast<std::size_t>(support::index_distance(
                       *type.packed_range->left, *type.packed_range->right))
                + 1U;
        }
        return integer_type_width(type.builtin);
    }

// The pattern of a decimal literal; analysis stores a negated one with its
// sign.
std::optional<std::uint64_t> decimal_literal_bits(const std::string_view text)
{
    const auto parsed = [&](auto value) -> std::optional<std::uint64_t> {
        const auto* const last = text.data() + text.size();
        const auto [end, error] = std::from_chars(text.data(), last, value, 10);
        return error == std::errc { } && end == last
            ? std::optional { static_cast<std::uint64_t>(value) }
            : std::nullopt;
    };
    const auto negated = parsed(std::int64_t { });
    return negated ? negated : parsed(std::uint64_t { });
}

// The operators an enumeration literal's value folds from (IEEE 1800-2023
// 6.19), on 64-bit patterns; none for any other operator.
std::optional<std::int64_t> enumeration_unary(
    const std::string_view operation, const std::int64_t operand)
{
    const auto bits = static_cast<std::uint64_t>(operand);
    if (operation == "+") {
        return operand;
    }
    if (operation == "-") {
        return static_cast<std::int64_t>(std::uint64_t { } - bits);
    }
    if (operation == "~") {
        return static_cast<std::int64_t>(~bits);
    }
    return std::nullopt;
}

std::optional<std::int64_t> enumeration_binary(
    const std::string_view operation, const std::int64_t left,
    const std::int64_t right)
{
    const auto lhs = static_cast<std::uint64_t>(left);
    const auto rhs = static_cast<std::uint64_t>(right);
    if (operation == "+") {
        return static_cast<std::int64_t>(lhs + rhs);
    }
    if (operation == "-") {
        return static_cast<std::int64_t>(lhs - rhs);
    }
    if (operation == "*") {
        return static_cast<std::int64_t>(lhs * rhs);
    }
    const bool divisible = right != 0
        && (right != -1 || left != std::numeric_limits<std::int64_t>::min());
    if (divisible && operation == "/") {
        return left / right;
    }
    if (divisible && operation == "%") {
        return left % right;
    }
    if (right >= 0 && right < 64 && operation == "<<") {
        return static_cast<std::int64_t>(lhs << rhs);
    }
    // The bits shifted into a negative value depend on its width (11.4.10).
    if (left >= 0 && right >= 0 && right < 64 && operation == ">>") {
        return left >> right;
    }
    return std::nullopt;
}

} // namespace

std::optional<std::uint64_t> systemverilog_based_literal_bits(
    std::string_view text)
{
    const auto tick = text.find('\'');
    if (tick == std::string_view::npos || tick + 2U > text.size()) {
        return std::nullopt;
    }
    auto position = tick + 1U;
    if (text[position] == 's' || text[position] == 'S') {
        ++position;
    }
    if (position >= text.size()) {
        return std::nullopt;
    }
    unsigned radix { };
    switch (text[position]) {
    case 'b': case 'B': radix = 2U; break;
    case 'o': case 'O': radix = 8U; break;
    case 'd': case 'D': radix = 10U; break;
    case 'h': case 'H': radix = 16U; break;
    default: return std::nullopt;
    }
    ++position;
    std::uint64_t value { };
    bool digits { };
    for (; position < text.size(); ++position) {
        const auto character = text[position];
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
        if (digit >= radix
            || value > (std::numeric_limits<std::uint64_t>::max() - digit)
                    / radix) {
            return std::nullopt;
        }
        value = value * radix + digit;
        digits = true;
    }
    return digits ? std::optional { value } : std::nullopt;
}

std::vector<std::uint64_t> systemverilog_enumeration_values(
    const Hir& hir, const TypeDefinition& definition)
{
    std::vector<std::uint64_t> result;
    if (definition.form != TypeForm::enumeration) {
        return result;
    }
    // The value of a literal's expression over literals and the enumeration's
    // earlier ones; analysis stores a literal with no written value as the
    // previous one plus one (6.19).
    const auto folded = [&](const auto& self, const ExpressionId id)
        -> std::optional<std::int64_t> {
        const auto* const expression = hir.find_expression(id);
        if (expression == nullptr) {
            return std::nullopt;
        }
        std::optional<std::uint64_t> bits;
        if (expression->kind == ExpressionKind::logic_literal) {
            bits = systemverilog_based_literal_bits(expression->text);
        } else if (expression->kind == ExpressionKind::integer_literal) {
            bits = decimal_literal_bits(expression->text);
        } else if (expression->kind == ExpressionKind::name
            && expression->referenced_name) {
            const auto& literals = definition.enumeration_literals;
            for (std::size_t position { }; position < result.size(); ++position) {
                if (expression->referenced_name->selected
                    == literals[position].declaration) {
                    return static_cast<std::int64_t>(result[position]);
                }
            }
        } else if (expression->kind == ExpressionKind::unary
            && expression->operands.size() == 1U) {
            const auto operand = self(self, expression->operands.front());
            return operand ? enumeration_unary(expression->text, *operand)
                           : std::nullopt;
        } else if (expression->kind == ExpressionKind::binary
            && expression->operands.size() == 2U) {
            const auto left = self(self, expression->operands.front());
            const auto right = self(self, expression->operands.back());
            return left && right
                ? enumeration_binary(expression->text, *left, *right)
                : std::nullopt;
        }
        return bits ? std::optional { static_cast<std::int64_t>(*bits) }
                    : std::nullopt;
    };
    std::uint64_t next { };
    for (const auto& literal : definition.enumeration_literals) {
        if (literal.value) {
            const auto value = folded(folded, *literal.value);
            if (!value) {
                return { };
            }
            next = static_cast<std::uint64_t>(*value);
        }
        result.push_back(next++);
    }
    return result;
}

SystemVerilogEnumerationMember systemverilog_enumeration_member(
    const Hir& hir, const Declaration& literal)
{
    const auto* const enumeration = literal.type
        ? hir.find_type(literal.type->target.target) : nullptr;
    if (enumeration == nullptr) {
        return { };
    }
    const auto& literals = enumeration->enumeration_literals;
    const auto found = std::ranges::find(
        literals, literal.id, &EnumerationLiteral::declaration);
    if (found == literals.end()) {
        return { };
    }
    const auto values = systemverilog_enumeration_values(hir, *enumeration);
    const auto position = static_cast<std::size_t>(found - literals.begin());
    return { &*found, position < values.size()
            ? std::optional { static_cast<std::int64_t>(values[position]) }
            : std::nullopt };
}

const TypeDefinition* systemverilog_type_definition(
    const Hir& hir, const TypeReference& type)
{
    const auto* definition = named_definition(hir, type);
    // An alias names the type it renames; an enumeration is its own type
    // even though its base names an integer type (6.19).
    std::vector<const TypeDefinition*> visited;
    while (definition != nullptr
         && definition->members.empty()
         && definition->form != TypeForm::enumeration
         && (definition->base.target.target.valid()
             || definition->base.names_type())) {
        // A typedef that names itself again ends the walk.
        visited.push_back(definition);
        const auto* next = named_definition(hir, definition->base);
        if (next == nullptr
            || std::ranges::find(visited, next) != visited.end()) {
            break;
        }
        definition = next;
    }
    return definition;
}

const TypeReference& systemverilog_array_alias_type(
    const Hir& hir, const TypeReference& type)
{
    const auto* current = &type;
    std::vector<const TypeDefinition*> visited;
    for (;;) {
        if (current->container_form || !current->unpacked_dimensions.empty()) {
            return *current;
        }
        const auto* definition = named_definition(hir, *current);
        if (definition == nullptr || !definition->members.empty()
            || definition->form == TypeForm::enumeration
            || &definition->base == current
            || std::ranges::find(visited, definition) != visited.end()) {
            break;
        }
        visited.push_back(definition);
        current = &definition->base;
    }
    return type;
}

const TypeDefinition* systemverilog_structure_definition(
    const Hir& hir, const TypeReference& type)
{
    if (type.container_form) {
        return nullptr;
    }
    const auto* definition = systemverilog_type_definition(hir, type);
    return definition != nullptr && !definition->members.empty()
            && (definition->form == TypeForm::packed_structure
                || definition->form == TypeForm::unpacked_structure)
        ? definition
        : nullptr;
}

std::optional<std::size_t> systemverilog_structure_image_width(
    const Hir& hir, const TypeReference& type)
{
    const auto& shape = systemverilog_array_alias_type(hir, type);
    if (shape.container_form || !shape.unpacked_dimensions.empty()
        || !type.class_identity.empty() || type.virtual_interface) {
        return std::nullopt;
    }
    if (const auto* definition = systemverilog_structure_definition(hir, type)) {
        std::size_t total { };
        for (const auto& member : definition->members) {
            const auto width
                = systemverilog_structure_image_width(hir, member.type);
            if (!width) {
                return std::nullopt;
            }
            total += *width;
        }
        return total;
    }
    if (const auto width = packed_width(type)) {
        return width;
    }
    const auto* definition = systemverilog_type_definition(hir, type);
    if (definition == nullptr || !definition->members.empty()) {
        return std::nullopt;
    }
    if (definition->form == TypeForm::enumeration) {
        // An enumeration's values have its base type's width; the default
        // base is int (6.19).
        return !definition->base.names_type()
                && !definition->base.executable_width
                && !definition->base.packed_range
            ? std::optional<std::size_t> { 32U }
            : packed_width(definition->base);
    }
    if (definition->form == TypeForm::packed_integral
        || definition->form == TypeForm::alias) {
        return packed_width(definition->base);
    }
    return std::nullopt;
}

bool systemverilog_boxed_aggregate(const Hir& hir, const TypeReference& type)
{
    const auto* definition = systemverilog_structure_definition(hir, type);
    return definition != nullptr
        && definition->form == TypeForm::unpacked_structure
        && !systemverilog_structure_image_width(hir, type);
}

} // namespace fsim::semantic::sv
