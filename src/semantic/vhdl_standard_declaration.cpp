// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/semantic/vhdl_standard_catalog.hpp"

#include <array>
#include <string_view>

namespace fsim::semantic {

support::VhdlOperator vhdl::standard_operator_symbol(
    const support::StandardDeclaration declaration) noexcept
{
    // Each row's designator as 16.3 writes it; an operator symbol is a
    // string literal (4.2), read as the parser reads one (gate BD2 E7.0).
    static const auto operators = [] {
        std::array<support::VhdlOperator, support::standard_declaration_count() + 1U> table { };
        const auto catalog = vhdl_standard_catalog();
        for (std::size_t value = 1U; value < table.size(); ++value) {
            const auto row = support::catalog_row(static_cast<support::StandardDeclaration>(value));
            if (row >= catalog.size() || catalog[row].name == nullptr) {
                continue;
            }
            const std::string_view name { catalog[row].name };
            if (name.size() > 2U && name.front() == '"' && name.back() == '"') {
                table[value] = support::vhdl_operator_of_symbol(name.substr(1U, name.size() - 2U));
            }
        }
        return table;
    }();
    const auto value = static_cast<std::size_t>(declaration);
    return value < operators.size() ? operators[value] : support::VhdlOperator::none;
}

std::optional<support::StandardDeclaration> standard_declaration_of(
    const vhdl::ProvidedType type) noexcept
{
    using Type = vhdl::ProvidedType;
    using Declaration = support::StandardDeclaration;
    switch (type) {
    case Type::boolean:
        return Declaration::boolean;
    case Type::bit:
        return Declaration::bit;
    case Type::character:
        return Declaration::character;
    case Type::severity_level:
        return Declaration::severity_level;
    case Type::integer:
        return Declaration::integer;
    case Type::natural:
        return Declaration::natural;
    case Type::positive:
        return Declaration::positive;
    case Type::real:
        return Declaration::real;
    case Type::time:
        return Declaration::time;
    case Type::delay_length:
        return Declaration::delay_length;
    case Type::file_open_kind:
        return Declaration::file_open_kind;
    case Type::file_open_status:
        return Declaration::file_open_status;
    case Type::range_direction:
        return Declaration::range_direction;
    case Type::string:
        return Declaration::string;
    case Type::bit_vector:
        return Declaration::bit_vector;
    case Type::boolean_vector:
        return Declaration::boolean_vector;
    case Type::integer_vector:
        return Declaration::integer_vector;
    case Type::real_vector:
        return Declaration::real_vector;
    case Type::time_vector:
        return Declaration::time_vector;
    default:
        return std::nullopt;
    }
}

std::optional<vhdl::ProvidedType> provided_type_of(
    const support::StandardDeclaration declaration) noexcept
{
    using Type = vhdl::ProvidedType;
    using Declaration = support::StandardDeclaration;
    switch (declaration) {
    case Declaration::boolean:
        return Type::boolean;
    case Declaration::bit:
        return Type::bit;
    case Declaration::character:
        return Type::character;
    case Declaration::severity_level:
        return Type::severity_level;
    case Declaration::integer:
        return Type::integer;
    case Declaration::natural:
        return Type::natural;
    case Declaration::positive:
        return Type::positive;
    case Declaration::real:
        return Type::real;
    case Declaration::time:
        return Type::time;
    case Declaration::delay_length:
        return Type::delay_length;
    case Declaration::file_open_kind:
        return Type::file_open_kind;
    case Declaration::file_open_status:
        return Type::file_open_status;
    case Declaration::range_direction:
        return Type::range_direction;
    case Declaration::string:
        return Type::string;
    case Declaration::bit_vector:
        return Type::bit_vector;
    case Declaration::boolean_vector:
        return Type::boolean_vector;
    case Declaration::integer_vector:
        return Type::integer_vector;
    case Declaration::real_vector:
        return Type::real_vector;
    case Declaration::time_vector:
        return Type::time_vector;
    default:
        return std::nullopt;
    }
}

std::optional<bool> vhdl_predefined_extremum(const vhdl::Expression& expression)
{
    if (expression.kind != vhdl::ExpressionKind::call || expression.resolved_declaration) {
        return std::nullopt;
    }
    if (expression.predefined_operation == vhdl::PredefinedOperation::minimum) {
        return false;
    }
    if (expression.predefined_operation == vhdl::PredefinedOperation::maximum) {
        return true;
    }
    if (expression.resolved_standard == support::StandardDeclaration::none) {
        return std::nullopt;
    }
    // The rows' designators, interned once.
    static const auto minimum_symbol = support::vhdl_symbol("minimum");
    static const auto maximum_symbol = support::vhdl_symbol("maximum");
    const auto designator = support::vhdl_symbol(
        vhdl_standard_catalog()[support::catalog_row(expression.resolved_standard)].name);
    return designator == maximum_symbol ? std::optional { true }
        : designator == minimum_symbol  ? std::optional { false }
                                        : std::nullopt;
}

} // namespace fsim::semantic
