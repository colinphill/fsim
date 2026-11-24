// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/support/vhdl_standard_declaration.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace fsim::support {

/// A declaration of the compiler-served package STD.REFLECTION (IEEE
/// 1076-2019 16.12, the vendored third_party/ieee-1076-2019/std/
/// reflection.vhdl): its types, subtypes, alias and protected types, and
/// TYPE_CLASS's enumeration literals, as a typed identity. Each enumerator
/// is the row of vhdl_reflection_declarations plus one. The methods of the
/// protected types are not package members (5.6.2); they are listed in
/// vhdl_reflection_methods.
enum class VhdlReflectionMember : std::uint8_t {
    none,
    access_subtype_mirror,
    access_subtype_mirror_pt,
    access_value_mirror,
    access_value_mirror_pt,
    array_subtype_mirror,
    array_subtype_mirror_pt,
    array_value_mirror,
    array_value_mirror_pt,
    dimension,
    enumeration_subtype_mirror,
    enumeration_subtype_mirror_pt,
    enumeration_value_mirror,
    enumeration_value_mirror_pt,
    file_subtype_mirror,
    file_subtype_mirror_pt,
    file_value_mirror,
    file_value_mirror_pt,
    floating_subtype_mirror,
    floating_subtype_mirror_pt,
    floating_value_mirror,
    floating_value_mirror_pt,
    index,
    index_vector,
    integer_subtype_mirror,
    integer_subtype_mirror_pt,
    integer_value_mirror,
    integer_value_mirror_pt,
    natural_index,
    physical_subtype_mirror,
    physical_subtype_mirror_pt,
    physical_value_mirror,
    physical_value_mirror_pt,
    positive_index,
    protected_subtype_mirror,
    protected_subtype_mirror_pt,
    protected_value_mirror,
    protected_value_mirror_pt,
    record_subtype_mirror,
    record_subtype_mirror_pt,
    record_value_mirror,
    record_value_mirror_pt,
    subtype_mirror,
    subtype_mirror_pt,
    type_class,
    value_class,
    value_mirror,
    value_mirror_pt,
    class_enumeration,
    class_integer,
    class_floating,
    class_physical,
    class_record,
    class_array,
    class_access,
    class_file,
    class_protected,
    last = class_protected,
};

/// What a STD.REFLECTION declaration declares.
enum class VhdlReflectionKind : std::uint8_t {
    /// A type declaration (5.1): a base type of its own.
    type,
    /// A subtype declaration (6.3): `related` is its type mark.
    subtype,
    /// An alias of a type (6.6.3: VALUE_CLASS is TYPE_CLASS): `related`.
    alias,
    /// An enumeration literal (5.2.2.1) of the type `related`.
    literal,
};

/// The class of a STD.REFLECTION type (5.2-5.6).
enum class VhdlReflectionClass : std::uint8_t {
    none,
    enumeration,
    integer,
    array,
    access,
    protected_type,
};

/// One declaration of STD.REFLECTION: its designator (case-folded), whether
/// it is overloadable (an enumeration literal), what it declares and its
/// structure: for an access type `related` is the designated protected
/// type; for an array type `related` is the element type and `index` the
/// index subtype; for a subtype or alias `related` is its type mark; for a
/// literal its enumeration type (and `position` its position number).
struct VhdlReflectionDeclaration {
    std::string_view designator;
    bool overloadable { };
    VhdlReflectionMember member { VhdlReflectionMember::none };
    VhdlReflectionKind kind { VhdlReflectionKind::type };
    VhdlReflectionClass type_class { VhdlReflectionClass::none };
    VhdlReflectionMember related { VhdlReflectionMember::none };
    VhdlReflectionMember index { VhdlReflectionMember::none };
    std::uint8_t position { };
};

namespace vhdl_reflection_detail {

using M = VhdlReflectionMember;
using K = VhdlReflectionKind;
using C = VhdlReflectionClass;

[[nodiscard]] constexpr VhdlReflectionDeclaration access(
    const std::string_view designator, const M member, const M designated) noexcept
{
    return { designator, false, member, K::type, C::access, designated, M::none, 0U };
}

[[nodiscard]] constexpr VhdlReflectionDeclaration protected_type(
    const std::string_view designator, const M member) noexcept
{
    return { designator, false, member, K::type, C::protected_type, M::none, M::none, 0U };
}

[[nodiscard]] constexpr VhdlReflectionDeclaration subtype(
    const std::string_view designator, const M member, const M mark) noexcept
{
    return { designator, false, member, K::subtype, C::none, mark, M::none, 0U };
}

[[nodiscard]] constexpr VhdlReflectionDeclaration literal(
    const std::string_view designator, const M member, const std::uint8_t position) noexcept
{
    return { designator, true, member, K::literal, C::none, M::type_class, M::none, position };
}

} // namespace vhdl_reflection_detail

inline constexpr std::array vhdl_reflection_declarations {
    vhdl_reflection_detail::access("access_subtype_mirror",
        VhdlReflectionMember::access_subtype_mirror,
        VhdlReflectionMember::access_subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("access_subtype_mirror_pt",
        VhdlReflectionMember::access_subtype_mirror_pt),
    vhdl_reflection_detail::access("access_value_mirror",
        VhdlReflectionMember::access_value_mirror,
        VhdlReflectionMember::access_value_mirror_pt),
    vhdl_reflection_detail::protected_type("access_value_mirror_pt",
        VhdlReflectionMember::access_value_mirror_pt),
    vhdl_reflection_detail::access("array_subtype_mirror",
        VhdlReflectionMember::array_subtype_mirror,
        VhdlReflectionMember::array_subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("array_subtype_mirror_pt",
        VhdlReflectionMember::array_subtype_mirror_pt),
    vhdl_reflection_detail::access("array_value_mirror",
        VhdlReflectionMember::array_value_mirror,
        VhdlReflectionMember::array_value_mirror_pt),
    vhdl_reflection_detail::protected_type("array_value_mirror_pt",
        VhdlReflectionMember::array_value_mirror_pt),
    vhdl_reflection_detail::subtype("dimension", VhdlReflectionMember::dimension,
        VhdlReflectionMember::index),
    vhdl_reflection_detail::access("enumeration_subtype_mirror",
        VhdlReflectionMember::enumeration_subtype_mirror,
        VhdlReflectionMember::enumeration_subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("enumeration_subtype_mirror_pt",
        VhdlReflectionMember::enumeration_subtype_mirror_pt),
    vhdl_reflection_detail::access("enumeration_value_mirror",
        VhdlReflectionMember::enumeration_value_mirror,
        VhdlReflectionMember::enumeration_value_mirror_pt),
    vhdl_reflection_detail::protected_type("enumeration_value_mirror_pt",
        VhdlReflectionMember::enumeration_value_mirror_pt),
    vhdl_reflection_detail::access("file_subtype_mirror",
        VhdlReflectionMember::file_subtype_mirror,
        VhdlReflectionMember::file_subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("file_subtype_mirror_pt",
        VhdlReflectionMember::file_subtype_mirror_pt),
    vhdl_reflection_detail::access("file_value_mirror",
        VhdlReflectionMember::file_value_mirror,
        VhdlReflectionMember::file_value_mirror_pt),
    vhdl_reflection_detail::protected_type("file_value_mirror_pt",
        VhdlReflectionMember::file_value_mirror_pt),
    vhdl_reflection_detail::access("floating_subtype_mirror",
        VhdlReflectionMember::floating_subtype_mirror,
        VhdlReflectionMember::floating_subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("floating_subtype_mirror_pt",
        VhdlReflectionMember::floating_subtype_mirror_pt),
    vhdl_reflection_detail::access("floating_value_mirror",
        VhdlReflectionMember::floating_value_mirror,
        VhdlReflectionMember::floating_value_mirror_pt),
    vhdl_reflection_detail::protected_type("floating_value_mirror_pt",
        VhdlReflectionMember::floating_value_mirror_pt),
    // type INDEX is range INTEGER'low to INTEGER'high (an integer type of
    // its own, 5.2.3.1).
    VhdlReflectionDeclaration { "index", false, VhdlReflectionMember::index,
        VhdlReflectionKind::type, VhdlReflectionClass::integer,
        VhdlReflectionMember::none, VhdlReflectionMember::none, 0U },
    // type INDEX_VECTOR is array (DIMENSION range <>) of INDEX.
    VhdlReflectionDeclaration { "index_vector", false,
        VhdlReflectionMember::index_vector, VhdlReflectionKind::type,
        VhdlReflectionClass::array, VhdlReflectionMember::index,
        VhdlReflectionMember::dimension, 0U },
    vhdl_reflection_detail::access("integer_subtype_mirror",
        VhdlReflectionMember::integer_subtype_mirror,
        VhdlReflectionMember::integer_subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("integer_subtype_mirror_pt",
        VhdlReflectionMember::integer_subtype_mirror_pt),
    vhdl_reflection_detail::access("integer_value_mirror",
        VhdlReflectionMember::integer_value_mirror,
        VhdlReflectionMember::integer_value_mirror_pt),
    vhdl_reflection_detail::protected_type("integer_value_mirror_pt",
        VhdlReflectionMember::integer_value_mirror_pt),
    vhdl_reflection_detail::subtype("natural_index",
        VhdlReflectionMember::natural_index, VhdlReflectionMember::index),
    vhdl_reflection_detail::access("physical_subtype_mirror",
        VhdlReflectionMember::physical_subtype_mirror,
        VhdlReflectionMember::physical_subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("physical_subtype_mirror_pt",
        VhdlReflectionMember::physical_subtype_mirror_pt),
    vhdl_reflection_detail::access("physical_value_mirror",
        VhdlReflectionMember::physical_value_mirror,
        VhdlReflectionMember::physical_value_mirror_pt),
    vhdl_reflection_detail::protected_type("physical_value_mirror_pt",
        VhdlReflectionMember::physical_value_mirror_pt),
    vhdl_reflection_detail::subtype("positive_index",
        VhdlReflectionMember::positive_index, VhdlReflectionMember::index),
    vhdl_reflection_detail::access("protected_subtype_mirror",
        VhdlReflectionMember::protected_subtype_mirror,
        VhdlReflectionMember::protected_subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("protected_subtype_mirror_pt",
        VhdlReflectionMember::protected_subtype_mirror_pt),
    vhdl_reflection_detail::access("protected_value_mirror",
        VhdlReflectionMember::protected_value_mirror,
        VhdlReflectionMember::protected_value_mirror_pt),
    vhdl_reflection_detail::protected_type("protected_value_mirror_pt",
        VhdlReflectionMember::protected_value_mirror_pt),
    vhdl_reflection_detail::access("record_subtype_mirror",
        VhdlReflectionMember::record_subtype_mirror,
        VhdlReflectionMember::record_subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("record_subtype_mirror_pt",
        VhdlReflectionMember::record_subtype_mirror_pt),
    vhdl_reflection_detail::access("record_value_mirror",
        VhdlReflectionMember::record_value_mirror,
        VhdlReflectionMember::record_value_mirror_pt),
    vhdl_reflection_detail::protected_type("record_value_mirror_pt",
        VhdlReflectionMember::record_value_mirror_pt),
    vhdl_reflection_detail::access("subtype_mirror",
        VhdlReflectionMember::subtype_mirror, VhdlReflectionMember::subtype_mirror_pt),
    vhdl_reflection_detail::protected_type("subtype_mirror_pt",
        VhdlReflectionMember::subtype_mirror_pt),
    VhdlReflectionDeclaration { "type_class", false, VhdlReflectionMember::type_class,
        VhdlReflectionKind::type, VhdlReflectionClass::enumeration,
        VhdlReflectionMember::none, VhdlReflectionMember::none, 0U },
    // alias VALUE_CLASS is TYPE_CLASS.
    VhdlReflectionDeclaration { "value_class", false, VhdlReflectionMember::value_class,
        VhdlReflectionKind::alias, VhdlReflectionClass::none,
        VhdlReflectionMember::type_class, VhdlReflectionMember::none, 0U },
    vhdl_reflection_detail::access("value_mirror", VhdlReflectionMember::value_mirror,
        VhdlReflectionMember::value_mirror_pt),
    vhdl_reflection_detail::protected_type("value_mirror_pt",
        VhdlReflectionMember::value_mirror_pt),
    vhdl_reflection_detail::literal("class_enumeration",
        VhdlReflectionMember::class_enumeration, 0U),
    vhdl_reflection_detail::literal("class_integer", VhdlReflectionMember::class_integer, 1U),
    vhdl_reflection_detail::literal("class_floating", VhdlReflectionMember::class_floating, 2U),
    vhdl_reflection_detail::literal("class_physical", VhdlReflectionMember::class_physical, 3U),
    vhdl_reflection_detail::literal("class_record", VhdlReflectionMember::class_record, 4U),
    vhdl_reflection_detail::literal("class_array", VhdlReflectionMember::class_array, 5U),
    vhdl_reflection_detail::literal("class_access", VhdlReflectionMember::class_access, 6U),
    vhdl_reflection_detail::literal("class_file", VhdlReflectionMember::class_file, 7U),
    vhdl_reflection_detail::literal("class_protected",
        VhdlReflectionMember::class_protected, 8U),
};

namespace vhdl_reflection_detail {

[[nodiscard]] constexpr bool rows_in_order() noexcept
{
    for (std::size_t row { }; row < vhdl_reflection_declarations.size(); ++row) {
        if (static_cast<std::size_t>(vhdl_reflection_declarations[row].member) != row + 1U) {
            return false;
        }
    }
    return vhdl_reflection_declarations.size()
        == static_cast<std::size_t>(VhdlReflectionMember::last);
}

static_assert(rows_in_order(),
    "vhdl_reflection_declarations rows follow the VhdlReflectionMember enumerators");

} // namespace vhdl_reflection_detail

/// The row of a STD.REFLECTION declaration (`member` is not none).
[[nodiscard]] constexpr const VhdlReflectionDeclaration& vhdl_reflection_declaration(
    const VhdlReflectionMember member) noexcept
{
    return vhdl_reflection_declarations[static_cast<std::size_t>(member) - 1U];
}

/// The base type (5.1) a STD.REFLECTION type mark denotes: a type
/// declaration itself, a subtype's or the alias's type mark (DIMENSION,
/// NATURAL_INDEX, POSITIVE_INDEX denote INDEX; VALUE_CLASS denotes
/// TYPE_CLASS, 6.6.3); none for a literal or `none`.
[[nodiscard]] constexpr VhdlReflectionMember vhdl_reflection_base_type(
    const VhdlReflectionMember member) noexcept
{
    if (member == VhdlReflectionMember::none) {
        return member;
    }
    const auto& row = vhdl_reflection_declaration(member);
    switch (row.kind) {
    case VhdlReflectionKind::type:
        return member;
    case VhdlReflectionKind::subtype:
    case VhdlReflectionKind::alias:
        // Every subtype and the alias of the package name a type
        // declaration directly.
        return row.related;
    case VhdlReflectionKind::literal:
        break;
    }
    return VhdlReflectionMember::none;
}

/// The type a parameter or result of a STD.REFLECTION method is written
/// with: a STD.REFLECTION type or subtype, or a STD.STANDARD one.
struct VhdlReflectionTypeMark {
    VhdlReflectionMember served { VhdlReflectionMember::none };
    StandardDeclaration standard { StandardDeclaration::none };
};

/// A formal parameter of a STD.REFLECTION method (5.6.2, 4.2.2.1).
struct VhdlReflectionParameter {
    std::string_view name;
    VhdlReflectionTypeMark type;
    /// The formal has a default value (`idx : DIMENSION := 1`).
    bool has_default { };
};

/// Which method of a STD.REFLECTION protected type a row of
/// vhdl_reflection_methods is (16.12), by its designator: the identity a
/// typed call stores (vhdl::Expression::served_method names the row) and
/// later phases decide by, never the designator's spelling. A designator
/// several protected types declare (LEFT, GET, ELEMENT_SUBTYPE, ...) is
/// one operation; the row's owner tells the protected types apart.
enum class VhdlReflectionOperation : std::uint8_t {
    none,
    get_subtype_mirror,
    to_value_mirror,
    pos,
    image,
    to_subtype_mirror,
    enumeration_literal,
    simple_name,
    left,
    right,
    low,
    high,
    length,
    ascending,
    value,
    unit_index,
    units_length,
    unit_name,
    scale,
    get,
    element_name,
    element_index,
    element_subtype,
    dimensions,
    index_subtype,
    is_null,
    designated_subtype,
    get_file_logical_name,
    get_file_open_kind,
    get_type_class,
    to_enumeration,
    to_integer,
    to_floating,
    to_physical,
    to_record,
    to_array,
    to_access,
    to_file,
    to_protected,
    get_value_class,
    last = get_value_class,
};

/// An impure function a STD.REFLECTION protected type declares (16.12):
/// the protected type, its designator (case-folded) and operation, its
/// formals and its result type.
struct VhdlReflectionMethod {
    VhdlReflectionMember owner { VhdlReflectionMember::none };
    std::string_view designator;
    VhdlReflectionOperation operation { VhdlReflectionOperation::none };
    std::array<VhdlReflectionParameter, 3> parameters { };
    std::uint8_t parameter_count { };
    VhdlReflectionTypeMark result;
};

namespace vhdl_reflection_detail {

[[nodiscard]] constexpr VhdlReflectionTypeMark served(const M member) noexcept
{
    return { member, StandardDeclaration::none };
}

[[nodiscard]] constexpr VhdlReflectionTypeMark standard(const StandardDeclaration row) noexcept
{
    return { M::none, row };
}

[[nodiscard]] constexpr VhdlReflectionMethod method(const M owner,
    const std::string_view designator, const VhdlReflectionOperation operation,
    const VhdlReflectionTypeMark result) noexcept
{
    return { owner, designator, operation, { }, 0U, result };
}

[[nodiscard]] constexpr VhdlReflectionMethod method(const M owner,
    const std::string_view designator, const VhdlReflectionOperation operation,
    const VhdlReflectionParameter first, const VhdlReflectionTypeMark result) noexcept
{
    return { owner, designator, operation,
        { first, VhdlReflectionParameter { }, VhdlReflectionParameter { } }, 1U, result };
}

[[nodiscard]] constexpr VhdlReflectionMethod method(const M owner,
    const std::string_view designator, const VhdlReflectionOperation operation,
    const VhdlReflectionParameter first, const VhdlReflectionParameter second,
    const VhdlReflectionTypeMark result) noexcept
{
    return { owner, designator, operation, { first, second, VhdlReflectionParameter { } }, 2U,
        result };
}

[[nodiscard]] constexpr VhdlReflectionMethod method(const M owner,
    const std::string_view designator, const VhdlReflectionOperation operation,
    const VhdlReflectionParameter first, const VhdlReflectionParameter second,
    const VhdlReflectionParameter third, const VhdlReflectionTypeMark result) noexcept
{
    return { owner, designator, operation, { first, second, third }, 3U, result };
}

inline constexpr VhdlReflectionTypeMark string_type { M::none, StandardDeclaration::string };
inline constexpr VhdlReflectionTypeMark boolean_type { M::none, StandardDeclaration::boolean };
inline constexpr VhdlReflectionTypeMark integer_type { M::none, StandardDeclaration::integer };
inline constexpr VhdlReflectionTypeMark index_type { M::index, StandardDeclaration::none };
inline constexpr VhdlReflectionParameter dimension_default { "idx",
    VhdlReflectionTypeMark { M::dimension, StandardDeclaration::none }, true };

} // namespace vhdl_reflection_detail

/// The methods of the STD.REFLECTION protected types, in the order of the
/// package declaration (16.12).
inline constexpr std::array vhdl_reflection_methods {
    // ENUMERATION_VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::enumeration_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_value_mirror_pt,
        "to_value_mirror", VhdlReflectionOperation::to_value_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_value_mirror_pt, "pos",
        VhdlReflectionOperation::pos,
        vhdl_reflection_detail::integer_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_value_mirror_pt, "image",
        VhdlReflectionOperation::image,
        vhdl_reflection_detail::string_type),
    // ENUMERATION_SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt,
        "to_subtype_mirror", VhdlReflectionOperation::to_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt,
        "enumeration_literal", VhdlReflectionOperation::enumeration_literal,
        VhdlReflectionParameter { "literal_idx",
            vhdl_reflection_detail::served(VhdlReflectionMember::natural_index), false },
        vhdl_reflection_detail::served(VhdlReflectionMember::enumeration_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt,
        "enumeration_literal", VhdlReflectionOperation::enumeration_literal,
        VhdlReflectionParameter { "literal_name", vhdl_reflection_detail::string_type, false },
        vhdl_reflection_detail::served(VhdlReflectionMember::enumeration_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt,
        "simple_name", VhdlReflectionOperation::simple_name, vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt, "left",
        VhdlReflectionOperation::left,
        vhdl_reflection_detail::served(VhdlReflectionMember::enumeration_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt, "right",
        VhdlReflectionOperation::right,
        vhdl_reflection_detail::served(VhdlReflectionMember::enumeration_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt, "low",
        VhdlReflectionOperation::low,
        vhdl_reflection_detail::served(VhdlReflectionMember::enumeration_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt, "high",
        VhdlReflectionOperation::high,
        vhdl_reflection_detail::served(VhdlReflectionMember::enumeration_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt,
        "length", VhdlReflectionOperation::length,
        vhdl_reflection_detail::served(VhdlReflectionMember::positive_index)),
    vhdl_reflection_detail::method(VhdlReflectionMember::enumeration_subtype_mirror_pt,
        "ascending", VhdlReflectionOperation::ascending, vhdl_reflection_detail::boolean_type),
    // INTEGER_VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::integer_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_value_mirror_pt,
        "to_value_mirror", VhdlReflectionOperation::to_value_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_value_mirror_pt, "value",
        VhdlReflectionOperation::value,
        vhdl_reflection_detail::integer_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_value_mirror_pt, "image",
        VhdlReflectionOperation::image,
        vhdl_reflection_detail::string_type),
    // INTEGER_SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_subtype_mirror_pt,
        "to_subtype_mirror", VhdlReflectionOperation::to_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_subtype_mirror_pt,
        "simple_name", VhdlReflectionOperation::simple_name, vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_subtype_mirror_pt, "left",
        VhdlReflectionOperation::left,
        vhdl_reflection_detail::served(VhdlReflectionMember::integer_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_subtype_mirror_pt, "right",
        VhdlReflectionOperation::right,
        vhdl_reflection_detail::served(VhdlReflectionMember::integer_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_subtype_mirror_pt, "low",
        VhdlReflectionOperation::low,
        vhdl_reflection_detail::served(VhdlReflectionMember::integer_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_subtype_mirror_pt, "high",
        VhdlReflectionOperation::high,
        vhdl_reflection_detail::served(VhdlReflectionMember::integer_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_subtype_mirror_pt, "length",
        VhdlReflectionOperation::length,
        vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::integer_subtype_mirror_pt,
        "ascending", VhdlReflectionOperation::ascending, vhdl_reflection_detail::boolean_type),
    // FLOATING_VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::floating_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_value_mirror_pt,
        "to_value_mirror", VhdlReflectionOperation::to_value_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_value_mirror_pt, "value",
        VhdlReflectionOperation::value,
        vhdl_reflection_detail::standard(StandardDeclaration::real)),
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_value_mirror_pt, "image",
        VhdlReflectionOperation::image,
        vhdl_reflection_detail::string_type),
    // FLOATING_SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_subtype_mirror_pt,
        "to_subtype_mirror", VhdlReflectionOperation::to_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_subtype_mirror_pt,
        "simple_name", VhdlReflectionOperation::simple_name, vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_subtype_mirror_pt, "left",
        VhdlReflectionOperation::left,
        vhdl_reflection_detail::served(VhdlReflectionMember::floating_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_subtype_mirror_pt, "right",
        VhdlReflectionOperation::right,
        vhdl_reflection_detail::served(VhdlReflectionMember::floating_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_subtype_mirror_pt, "low",
        VhdlReflectionOperation::low,
        vhdl_reflection_detail::served(VhdlReflectionMember::floating_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_subtype_mirror_pt, "high",
        VhdlReflectionOperation::high,
        vhdl_reflection_detail::served(VhdlReflectionMember::floating_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::floating_subtype_mirror_pt,
        "ascending", VhdlReflectionOperation::ascending, vhdl_reflection_detail::boolean_type),
    // PHYSICAL_VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::physical_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_value_mirror_pt,
        "to_value_mirror", VhdlReflectionOperation::to_value_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_value_mirror_pt,
        "unit_index", VhdlReflectionOperation::unit_index, vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_value_mirror_pt, "value",
        VhdlReflectionOperation::value,
        vhdl_reflection_detail::integer_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_value_mirror_pt, "image",
        VhdlReflectionOperation::image,
        vhdl_reflection_detail::string_type),
    // PHYSICAL_SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt,
        "to_subtype_mirror", VhdlReflectionOperation::to_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt,
        "units_length", VhdlReflectionOperation::units_length, vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt,
        "unit_name", VhdlReflectionOperation::unit_name,
        VhdlReflectionParameter { "unit_idx", vhdl_reflection_detail::index_type, false },
        vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt,
        "unit_index", VhdlReflectionOperation::unit_index,
        VhdlReflectionParameter { "unit_name", vhdl_reflection_detail::string_type, false },
        vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt, "scale",
        VhdlReflectionOperation::scale,
        VhdlReflectionParameter { "unit_idx", vhdl_reflection_detail::index_type, false },
        vhdl_reflection_detail::standard(StandardDeclaration::natural)),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt, "scale",
        VhdlReflectionOperation::scale,
        VhdlReflectionParameter { "unit_name", vhdl_reflection_detail::string_type, false },
        vhdl_reflection_detail::standard(StandardDeclaration::natural)),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt,
        "simple_name", VhdlReflectionOperation::simple_name, vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt, "left",
        VhdlReflectionOperation::left,
        vhdl_reflection_detail::served(VhdlReflectionMember::physical_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt, "right",
        VhdlReflectionOperation::right,
        vhdl_reflection_detail::served(VhdlReflectionMember::physical_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt, "low",
        VhdlReflectionOperation::low,
        vhdl_reflection_detail::served(VhdlReflectionMember::physical_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt, "high",
        VhdlReflectionOperation::high,
        vhdl_reflection_detail::served(VhdlReflectionMember::physical_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt, "length",
        VhdlReflectionOperation::length,
        vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::physical_subtype_mirror_pt,
        "ascending", VhdlReflectionOperation::ascending, vhdl_reflection_detail::boolean_type),
    // RECORD_VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::record_value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::record_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::record_value_mirror_pt,
        "to_value_mirror", VhdlReflectionOperation::to_value_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::record_value_mirror_pt, "get",
        VhdlReflectionOperation::get,
        VhdlReflectionParameter { "element_idx", vhdl_reflection_detail::index_type, false },
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::record_value_mirror_pt, "get",
        VhdlReflectionOperation::get,
        VhdlReflectionParameter { "element_name", vhdl_reflection_detail::string_type, false },
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    // RECORD_SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::record_subtype_mirror_pt,
        "to_subtype_mirror", VhdlReflectionOperation::to_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::record_subtype_mirror_pt, "length",
        VhdlReflectionOperation::length,
        vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::record_subtype_mirror_pt,
        "element_name", VhdlReflectionOperation::element_name,
        VhdlReflectionParameter { "element_idx", vhdl_reflection_detail::index_type, false },
        vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::record_subtype_mirror_pt,
        "element_index", VhdlReflectionOperation::element_index,
        VhdlReflectionParameter { "element_name", vhdl_reflection_detail::string_type, false },
        vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::record_subtype_mirror_pt,
        "element_subtype", VhdlReflectionOperation::element_subtype,
        VhdlReflectionParameter { "element_idx", vhdl_reflection_detail::index_type, false },
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::record_subtype_mirror_pt,
        "element_subtype", VhdlReflectionOperation::element_subtype,
        VhdlReflectionParameter { "element_name", vhdl_reflection_detail::string_type, false },
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::record_subtype_mirror_pt,
        "simple_name", VhdlReflectionOperation::simple_name, vhdl_reflection_detail::string_type),
    // ARRAY_VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::array_value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::array_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_value_mirror_pt,
        "to_value_mirror", VhdlReflectionOperation::to_value_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_value_mirror_pt, "get",
        VhdlReflectionOperation::get,
        VhdlReflectionParameter { "idx", vhdl_reflection_detail::index_type, false },
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_value_mirror_pt, "get",
        VhdlReflectionOperation::get,
        VhdlReflectionParameter { "idx1", vhdl_reflection_detail::index_type, false },
        VhdlReflectionParameter { "idx2", vhdl_reflection_detail::index_type, false },
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_value_mirror_pt, "get",
        VhdlReflectionOperation::get,
        VhdlReflectionParameter { "idx1", vhdl_reflection_detail::index_type, false },
        VhdlReflectionParameter { "idx2", vhdl_reflection_detail::index_type, false },
        VhdlReflectionParameter { "idx3", vhdl_reflection_detail::index_type, false },
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_value_mirror_pt, "get",
        VhdlReflectionOperation::get,
        VhdlReflectionParameter { "idx",
            vhdl_reflection_detail::served(VhdlReflectionMember::index_vector), false },
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    // ARRAY_SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt,
        "to_subtype_mirror", VhdlReflectionOperation::to_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt,
        "dimensions", VhdlReflectionOperation::dimensions,
        vhdl_reflection_detail::served(VhdlReflectionMember::dimension)),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt,
        "index_subtype", VhdlReflectionOperation::index_subtype,
        vhdl_reflection_detail::dimension_default,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt,
        "element_subtype", VhdlReflectionOperation::element_subtype,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt,
        "simple_name", VhdlReflectionOperation::simple_name, vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt, "left",
        VhdlReflectionOperation::left,
        vhdl_reflection_detail::dimension_default, vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt, "right",
        VhdlReflectionOperation::right,
        vhdl_reflection_detail::dimension_default, vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt, "low",
        VhdlReflectionOperation::low,
        vhdl_reflection_detail::dimension_default, vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt, "high",
        VhdlReflectionOperation::high,
        vhdl_reflection_detail::dimension_default, vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt, "length",
        VhdlReflectionOperation::length,
        vhdl_reflection_detail::dimension_default, vhdl_reflection_detail::index_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::array_subtype_mirror_pt,
        "ascending", VhdlReflectionOperation::ascending, vhdl_reflection_detail::dimension_default,
        vhdl_reflection_detail::boolean_type),
    // ACCESS_VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::access_value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::access_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::access_value_mirror_pt,
        "to_value_mirror", VhdlReflectionOperation::to_value_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::access_value_mirror_pt, "get",
        VhdlReflectionOperation::get,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::access_value_mirror_pt, "is_null",
        VhdlReflectionOperation::is_null,
        vhdl_reflection_detail::boolean_type),
    // ACCESS_SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::access_subtype_mirror_pt,
        "to_subtype_mirror", VhdlReflectionOperation::to_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::access_subtype_mirror_pt,
        "simple_name", VhdlReflectionOperation::simple_name, vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::access_subtype_mirror_pt,
        "designated_subtype", VhdlReflectionOperation::designated_subtype,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    // FILE_VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::file_value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::file_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::file_value_mirror_pt,
        "to_value_mirror", VhdlReflectionOperation::to_value_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::file_value_mirror_pt,
        "get_file_logical_name", VhdlReflectionOperation::get_file_logical_name,
        vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::file_value_mirror_pt,
        "get_file_open_kind", VhdlReflectionOperation::get_file_open_kind,
        vhdl_reflection_detail::standard(StandardDeclaration::file_open_kind)),
    // FILE_SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::file_subtype_mirror_pt,
        "to_subtype_mirror", VhdlReflectionOperation::to_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::file_subtype_mirror_pt,
        "simple_name", VhdlReflectionOperation::simple_name, vhdl_reflection_detail::string_type),
    vhdl_reflection_detail::method(VhdlReflectionMember::file_subtype_mirror_pt,
        "designated_subtype", VhdlReflectionOperation::designated_subtype,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    // PROTECTED_VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::protected_value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::protected_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::protected_value_mirror_pt,
        "to_value_mirror", VhdlReflectionOperation::to_value_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_mirror)),
    // PROTECTED_SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::protected_subtype_mirror_pt,
        "to_subtype_mirror", VhdlReflectionOperation::to_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::protected_subtype_mirror_pt,
        "simple_name", VhdlReflectionOperation::simple_name, vhdl_reflection_detail::string_type),
    // SUBTYPE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "get_type_class",
        VhdlReflectionOperation::get_type_class,
        vhdl_reflection_detail::served(VhdlReflectionMember::type_class)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "to_enumeration",
        VhdlReflectionOperation::to_enumeration,
        vhdl_reflection_detail::served(VhdlReflectionMember::enumeration_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "to_integer",
        VhdlReflectionOperation::to_integer,
        vhdl_reflection_detail::served(VhdlReflectionMember::integer_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "to_floating",
        VhdlReflectionOperation::to_floating,
        vhdl_reflection_detail::served(VhdlReflectionMember::floating_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "to_physical",
        VhdlReflectionOperation::to_physical,
        vhdl_reflection_detail::served(VhdlReflectionMember::physical_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "to_record",
        VhdlReflectionOperation::to_record,
        vhdl_reflection_detail::served(VhdlReflectionMember::record_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "to_array",
        VhdlReflectionOperation::to_array,
        vhdl_reflection_detail::served(VhdlReflectionMember::array_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "to_access",
        VhdlReflectionOperation::to_access,
        vhdl_reflection_detail::served(VhdlReflectionMember::access_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "to_file",
        VhdlReflectionOperation::to_file,
        vhdl_reflection_detail::served(VhdlReflectionMember::file_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "to_protected",
        VhdlReflectionOperation::to_protected,
        vhdl_reflection_detail::served(VhdlReflectionMember::protected_subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::subtype_mirror_pt, "simple_name",
        VhdlReflectionOperation::simple_name,
        vhdl_reflection_detail::string_type),
    // VALUE_MIRROR_PT
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "get_value_class",
        VhdlReflectionOperation::get_value_class,
        vhdl_reflection_detail::served(VhdlReflectionMember::value_class)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt,
        "get_subtype_mirror", VhdlReflectionOperation::get_subtype_mirror,
        vhdl_reflection_detail::served(VhdlReflectionMember::subtype_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "to_enumeration",
        VhdlReflectionOperation::to_enumeration,
        vhdl_reflection_detail::served(VhdlReflectionMember::enumeration_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "to_integer",
        VhdlReflectionOperation::to_integer,
        vhdl_reflection_detail::served(VhdlReflectionMember::integer_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "to_floating",
        VhdlReflectionOperation::to_floating,
        vhdl_reflection_detail::served(VhdlReflectionMember::floating_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "to_physical",
        VhdlReflectionOperation::to_physical,
        vhdl_reflection_detail::served(VhdlReflectionMember::physical_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "to_record",
        VhdlReflectionOperation::to_record,
        vhdl_reflection_detail::served(VhdlReflectionMember::record_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "to_array",
        VhdlReflectionOperation::to_array,
        vhdl_reflection_detail::served(VhdlReflectionMember::array_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "to_access",
        VhdlReflectionOperation::to_access,
        vhdl_reflection_detail::served(VhdlReflectionMember::access_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "to_file",
        VhdlReflectionOperation::to_file,
        vhdl_reflection_detail::served(VhdlReflectionMember::file_value_mirror)),
    vhdl_reflection_detail::method(VhdlReflectionMember::value_mirror_pt, "to_protected",
        VhdlReflectionOperation::to_protected,
        vhdl_reflection_detail::served(VhdlReflectionMember::protected_value_mirror)),
};

/// The row of vhdl_reflection_methods typing stored for a method call
/// (vhdl::Expression::served_method), or null when `row` is none or out of
/// range.
[[nodiscard]] constexpr const VhdlReflectionMethod* vhdl_reflection_method(
    const std::size_t row) noexcept
{
    return row < vhdl_reflection_methods.size() ? &vhdl_reflection_methods[row] : nullptr;
}

static_assert([] {
    for (const auto& method : vhdl_reflection_methods) {
        if (method.operation == VhdlReflectionOperation::none) {
            return false;
        }
    }
    return vhdl_reflection_methods.size() <= 0xffffU;
}(), "every STD.REFLECTION method row names its operation");

namespace vhdl_reflection_detail {

// INDEX (an integer type): relational, arithmetic, MINIMUM, MAXIMUM,
// TO_STRING (5.2.6, 9.2.3-9.2.8).
inline constexpr std::array<std::string_view, 17> integer_designators { "=", "/=", "<", "<=",
    ">", ">=", "+", "-", "*", "/", "mod", "rem", "**", "abs", "minimum", "maximum",
    "to_string" };
// TYPE_CLASS (an enumeration type): relational, MINIMUM, MAXIMUM, TO_STRING.
inline constexpr std::array<std::string_view, 9> enumeration_designators { "=", "/=", "<",
    "<=", ">", ">=", "minimum", "maximum", "to_string" };
// INDEX_VECTOR (a one-dimensional array of a scalar type, 5.3.2.4, 9.2.3,
// 9.2.5): equality and ordering, concatenation, MINIMUM, MAXIMUM, TO_STRING.
inline constexpr std::array<std::string_view, 10> array_designators { "=", "/=", "<", "<=",
    ">", ">=", "&", "minimum", "maximum", "to_string" };
// The mirror access types (5.4.3): equality and DEALLOCATE.
inline constexpr std::array<std::string_view, 3> access_designators { "=", "/=",
    "deallocate" };

} // namespace vhdl_reflection_detail

/// The designators of the operations each class of STD.REFLECTION type
/// implicitly declares in VHDL-2019 (5.2.6, 5.3.2.4, 5.4.3, 9.2): what a use
/// clause of the package makes potentially visible beside its declarations
/// (12.4). The profiles themselves are the typing's implicit operations of
/// the type; a protected type declares none (5.6.1).
[[nodiscard]] constexpr std::span<const std::string_view> vhdl_reflection_implicit_designators(
    const VhdlReflectionClass type_class) noexcept
{
    switch (type_class) {
    case VhdlReflectionClass::integer:
        return vhdl_reflection_detail::integer_designators;
    case VhdlReflectionClass::enumeration:
        return vhdl_reflection_detail::enumeration_designators;
    case VhdlReflectionClass::array:
        return vhdl_reflection_detail::array_designators;
    case VhdlReflectionClass::access:
        return vhdl_reflection_detail::access_designators;
    case VhdlReflectionClass::protected_type:
    case VhdlReflectionClass::none:
        break;
    }
    return { };
}

} // namespace fsim::support
