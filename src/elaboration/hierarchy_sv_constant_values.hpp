// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "hierarchy_sv_constant_evaluator.hpp"
#include "fsim/support/index_distance.hpp"

#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/runtime/logic.hpp"
#include "fsim/runtime/packed_value.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <vector>
#include <utility>
#include <ranges>
#include <boost/multiprecision/cpp_int.hpp>

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

// The values of SystemVerilog constant expressions on their own: literals and
// identities read into values, widths and signs applied, and the operators
// that need no declaration (IEEE 1800-2023 5.7, 6.12, 11.4). The evaluator
// (hierarchy_sv_constant_evaluator.cpp) finds the operands and their types.

namespace fsim::elaboration::sv_constant_values {

using boost::multiprecision::cpp_int;
using runtime::Logic4;
using runtime::PackedLogic4;
using Value = HirSystemVerilogConstant;
using Scalar = frontend::SystemVerilogScalarConstant;
using ScalarKind = frontend::SystemVerilogScalarKind;

inline constexpr std::uint32_t maximum_constant_width
    = hir_systemverilog_maximum_constant_width;

inline constexpr std::uint64_t maximum_constant_work_units = 64U * 1024U * 1024U;

template <typename Integer>
[[nodiscard]] std::optional<Integer> parse_integer(
    const std::string_view text,
    const int base = 10)
{
    Integer value { };
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), value, base);
    if (parsed.ec != std::errc { }
        || parsed.ptr != text.data() + text.size()) {
        return std::nullopt;
    }
    return value;
}

[[nodiscard]] bool one(
    const PackedLogic4& value,
    const std::size_t bit) noexcept;

[[nodiscard]] Value make_value(
    PackedLogic4 packed,
    const bool signed_value,
    const bool unsized,
    const frontend::ValueDomain domain = frontend::ValueDomain::Logic4);

[[nodiscard]] Value make_known(
    const std::uint64_t input,
    const std::uint32_t width,
    const bool signed_value,
    const bool unsized,
    const frontend::ValueDomain domain = frontend::ValueDomain::Logic4);

[[nodiscard]] Value make_unknown(
    const std::uint32_t width,
    const bool signed_value);

[[nodiscard]] cpp_int unsigned_integer(const Value& value);

[[nodiscard]] cpp_int numeric_integer(const Value& value);

[[nodiscard]] PackedLogic4 packed_integer(
    cpp_int value,
    const std::uint32_t width);

[[nodiscard]] Value resized(Value value, const std::uint32_t width);

void convert_to_two_state(Value& value);

[[nodiscard]] std::optional<Value> parse_canonical(
    const std::string_view text);

[[nodiscard]] std::optional<Value> parse_literal(
    const std::string_view spelling,
    const bool integer_literal,
    std::string& error);

[[nodiscard]] inline std::uint64_t width_mask(const std::uint32_t width) noexcept
{
    return width >= 64U ? ~std::uint64_t { 0 }
                        : (std::uint64_t { 1 } << width) - 1U;
}

enum class Truth : std::uint8_t { false_value,
    true_value,
    unknown };

[[nodiscard]] Truth truth(const Value& value) noexcept;

[[nodiscard]] Value logical_result(const Truth value);

/// A Logic4 value of at most 64 bits as one word per plane (aval, bval).
struct SmallWords {
    std::uint64_t a { };
    std::uint64_t b { };
};

[[nodiscard]] std::optional<SmallWords> small_words(const Value& value);

/// resized()'s planes: extended by the value's own signedness, or truncated.
[[nodiscard]] inline SmallWords small_resized(SmallWords words,
    const std::uint32_t from, const std::uint32_t to, const bool signed_value)
{
    if (to > from && signed_value) {
        const auto fill = width_mask(to) & ~width_mask(from);
        if (((words.a >> (from - 1U)) & 1U) != 0U) {
            words.a |= fill;
        }
        if (((words.b >> (from - 1U)) & 1U) != 0U) {
            words.b |= fill;
        }
    }
    return { words.a & width_mask(to), words.b & width_mask(to) };
}

[[nodiscard]] std::int64_t small_signed(const std::uint64_t value,
    const std::uint32_t width) noexcept;

[[nodiscard]] Value common_operand(
    Value value,
    const std::uint32_t width,
    const bool signed_value);

[[nodiscard]] int compare_known(const Value& left, const Value& right);

[[nodiscard]] Value bitwise(
    const Value& left,
    const Value& right,
    const std::string_view operation);

[[nodiscard]] Truth wildcard_equal(
    const Value& left,
    const Value& right);

[[nodiscard]] std::optional<std::uint64_t> nonnegative_count(
    const Value& value,
    std::string& error);

void append_packed(Value& destination, const Value& operand);

[[nodiscard]] ScalarKind scalar_kind(
    const semantic::sv::ScalarKind kind) noexcept;

[[nodiscard]] ScalarKind scalar_kind(
    const semantic::sv::TypeReference& type) noexcept;

[[nodiscard]] ScalarKind promote_scalar_kind(
    const ScalarKind left, const ScalarKind right) noexcept;

[[nodiscard]] Scalar scalar_integer(
    const std::int64_t value,
    const ScalarKind kind = ScalarKind::None) noexcept;

/// The value of a real literal, or of a time literal rounded to the time
/// precision and expressed in the time unit of the `context` it is written
/// in, null outside every design unit (IEEE 1800-2023 5.8).
[[nodiscard]] std::optional<Value> decimal_value(
    const semantic::sv::DecimalLiteral& literal,
    const semantic::sv::CompilationContext* context, std::string& error);

[[nodiscard]] std::optional<Scalar> parse_scalar_identity(
    const std::string_view identity);

[[nodiscard]] bool real_family(const ScalarKind kind) noexcept;

/// A real-family value. Its packed form is the integer it converts to,
/// rounded away from zero at one half (IEEE 1800-2017 6.12.2).
[[nodiscard]] Value real_value(double input, const ScalarKind kind);

/// One element identity of an unpacked array parameter actual: a decimal
/// integer, a canonical packed constant, or a real-family scalar (6.20.2).
[[nodiscard]] std::optional<Value> array_element_value(
    const std::string_view text);

/// The real number a value converts to: x and z bits count as zero
/// (IEEE 1800-2017 6.12.2).
[[nodiscard]] std::optional<double> real_of(const Value& value);

/// Convert a value to a real-family or chandle kind; an integral kind keeps
/// the integral value (its scalar, if any, rounds as in 6.12.2).
[[nodiscard]] std::optional<Value> convert_value_kind(
    Value value, const ScalarKind kind, std::string& error);

[[nodiscard]] Value chandle_value(const std::uint64_t bits);

/// The scalar view of a constant: a real-family or chandle value as it is,
/// an integral value as a signed 64-bit integer (x and z bits as 0).
[[nodiscard]] std::optional<Scalar> scalar_of(const Value& value,
    const ScalarKind kind, std::string& error);

/// The bounds of a value's packed dimensions, outermost first.
using PackedShape = std::vector<std::pair<std::int64_t, std::int64_t>>;

/// The bits of an element of the outermost dimension (7.4.5).
[[nodiscard]] inline std::uint64_t packed_element_width(const PackedShape& shape)
{
    std::uint64_t width = 1U;
    for (const auto& [left, right] : shape | std::views::drop(1)) {
        width *= support::index_distance(left, right) + 1U;
    }
    return width;
}

/// The elements to the right of the one `index` selects, if any.
[[nodiscard]] inline std::optional<std::uint64_t> packed_element_offset(
    const PackedShape& shape, const HirSystemVerilogConstant& index)
{
    const auto integer = index.known() ? index.integer_value() : std::nullopt;
    return integer ? support::offset_from_right(
                         shape.front().first, shape.front().second, *integer)
                   : std::nullopt;
}

} // namespace fsim::elaboration::sv_constant_values
