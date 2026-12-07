// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_standard_declaration.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace fsim::semantic::vhdl {

/// A hash of what tells two subtype indications apart, consistent with
/// SubtypeIndication::operator== (it reads only fields that compares): the
/// key of memos that then compare whole indications, so a bucket holds
/// equal-hash entries only, not every indication of one type mark
/// (CompiledDesignResolver::effective_vhdl_subtype, the elaboration type
/// validator).
[[nodiscard]] std::size_t subtype_indication_hash(
    const SubtypeIndication& subtype);

// Subtype indications and type marks the compiler builds itself (a result
// subtype, an element or index subtype, the subtype of a synthesized
// object), written as the analysis stores a written mark (IEEE 1076-2019
// 12.3, 12.4): an analyzed Name that selects the declaration or carries the
// STD.STANDARD row (16.3) it denotes, so no reader resolves its spelling.
// The one producer of such marks for the semantic and elaboration layers
// (gate BD2 K1).

/// A mark spelled `spelling` that denotes the STD.STANDARD type or subtype
/// `row` (16.3).
[[nodiscard]] inline Name standard_type_mark(
    const support::StandardDeclaration row, const std::string_view spelling)
{
    Name mark;
    mark.spelling = std::string { spelling };
    mark.canonical = support::canonical_vhdl_spelling(mark.spelling);
    mark.symbol = support::vhdl_symbol(mark.text());
    mark.standard = row;
    mark.analyzed = true;
    return mark;
}

/// A mark spelled `spelling` that denotes the type or subtype declaration
/// `declaration` (12.3).
[[nodiscard]] inline Name declared_type_mark(
    const DeclarationId declaration, const std::string_view spelling)
{
    Name mark;
    mark.spelling = std::string { spelling };
    mark.canonical = support::canonical_vhdl_spelling(mark.spelling);
    mark.symbol = support::vhdl_symbol(mark.text());
    mark.selected = declaration;
    mark.analyzed = true;
    return mark;
}

/// The model type a subtype indication with the written type mark `mark`
/// names (type_mark.target; 6.2, 6.3), derived from the mark: the type its
/// selected type or subtype declaration declares; none for a STANDARD mark,
/// an object prefix (O'SUBTYPE), an alias, or a 4.9 copy of a formal generic
/// type (a declaration that declares no type of its own).
[[nodiscard]] inline TypeId mark_target(const Hir& hir, const Name& mark)
{
    if (!mark.selected || mark.selected_parts != 0U) {
        return { };
    }
    const auto* const declaration = hir.find_declaration(*mark.selected);
    return declaration != nullptr && declaration->declared_type ? *declaration->declared_type
                                                                : TypeId { };
}

/// `subtype`'s written mark denotes the STANDARD row `row`, spelled as its
/// type mark; no row (none) writes no mark.
inline void set_standard_mark(SubtypeIndication& subtype,
    const support::StandardDeclaration row)
{
    if (row == support::StandardDeclaration::none) {
        return;
    }
    subtype.written_type_mark = standard_type_mark(row, subtype.type_mark.spelling);
}

/// `subtype`'s written mark denotes the declaration `declaration`, spelled
/// as its type mark.
inline void set_declared_mark(SubtypeIndication& subtype, const DeclarationId declaration)
{
    subtype.written_type_mark = declared_type_mark(declaration, subtype.type_mark.spelling);
}

inline void set_declared_mark(SubtypeIndication& subtype, const Declaration& declaration)
{
    set_declared_mark(subtype, declaration.id);
}

/// The STD.STANDARD subtype `row` (16.3) named by its own designator.
[[nodiscard]] inline SubtypeIndication standard_subtype(const support::StandardDeclaration row)
{
    SubtypeIndication subtype;
    subtype.type_mark.spelling = std::string { support::name(row) };
    set_standard_mark(subtype, row);
    return subtype;
}

/// The element type of the STD.STANDARD array type `row` (16.3: CHARACTER
/// of STRING, BIT of BIT_VECTOR, ...); none for any other row.
[[nodiscard]] constexpr support::StandardDeclaration standard_array_element(
    const support::StandardDeclaration row) noexcept
{
    using SD = support::StandardDeclaration;
    switch (row) {
    case SD::string: return SD::character;
    case SD::bit_vector: return SD::bit;
    case SD::boolean_vector: return SD::boolean;
    case SD::integer_vector: return SD::integer;
    case SD::real_vector: return SD::real;
    case SD::time_vector: return SD::time;
    default: return SD::none;
    }
}

/// The base type of the STD.STANDARD type or subtype `row` (16.3: INTEGER of
/// NATURAL and POSITIVE, TIME of DELAY_LENGTH, the row itself for a type);
/// none for none.
[[nodiscard]] constexpr support::StandardDeclaration standard_base_type(
    const support::StandardDeclaration row) noexcept
{
    using SD = support::StandardDeclaration;
    switch (row) {
    case SD::natural:
    case SD::positive:
        return SD::integer;
    case SD::delay_length:
        return SD::time;
    default:
        return row;
    }
}

/// The index subtype of the STD.STANDARD array type `row` (16.3: POSITIVE of
/// STRING, NATURAL of BIT_VECTOR, BOOLEAN_VECTOR, INTEGER_VECTOR,
/// REAL_VECTOR and TIME_VECTOR); none for any other row.
[[nodiscard]] constexpr support::StandardDeclaration standard_array_index(
    const support::StandardDeclaration row) noexcept
{
    using SD = support::StandardDeclaration;
    switch (row) {
    case SD::string: return SD::positive;
    case SD::bit_vector:
    case SD::boolean_vector:
    case SD::integer_vector:
    case SD::real_vector:
    case SD::time_vector:
        return SD::natural;
    default: return SD::none;
    }
}

/// The subtype a type or subtype declaration denotes (6.2, 6.3): its mark
/// selects the declaration, the type mark's target is its declared type;
/// none for a declaration that declares no type.
[[nodiscard]] inline std::optional<SubtypeIndication> declared_subtype(
    const Declaration& declaration)
{
    if (!declaration.declared_type) {
        return std::nullopt;
    }
    SubtypeIndication subtype;
    subtype.type_mark.target = *declaration.declared_type;
    subtype.type_mark.spelling = declaration.name;
    subtype.type_mark.source = declaration.source;
    set_declared_mark(subtype, declaration.id);
    return subtype;
}

} // namespace fsim::semantic::vhdl
