// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/systemverilog_hir.hpp"
#include "fsim/frontend/design_core.hpp"
#include "fsim/frontend/systemverilog_scalars.hpp"
#include "fsim/semantic/model.hpp"
#include "fsim/support/dpi_identity.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fsim::elaboration {

struct DpiCMember;

// The C side of a DPI-C formal or result type spelled with SystemVerilog
// built-in type keywords and constant packed ranges.
struct DpiCType {
    std::size_t width { };
    frontend::ValueDomain domain { frontend::ValueDomain::Unknown };
    bool signed_value { };
    bool string { };
    // The C type of the value (IEEE 1800-2023 Annex H.7.4): the integer
    // atoms, svBit, svLogic, double, float, chandle, string, an
    // svBitVecVal or svLogicVecVal vector, or an unpacked structure
    // (H.7.8).
    support::DpiCTypeCode code { support::DpiCTypeCode::none };
    frontend::SystemVerilogScalarKind scalar {
        frontend::SystemVerilogScalarKind::None
    };
    // `bit []` or `logic []`: the packed dimension is open and `width` is
    // 0 until an actual gives it (IEEE 1800-2023 35.5.6.1, H.12).
    bool open_packed { };
    // An unpacked structure: `width` is the bits of all its members as
    // one stream, the first member first.
    std::vector<DpiCMember> members;
    // An unpacked structure: the name of its C typedef in a generated
    // header, from DpiTypeContext::struct_tag; empty when there is none.
    std::string tag;
};

// One member of an unpacked structure; its unpacked dimensions, as (left,
// right) pairs outermost first, are those of the member declaration.
struct DpiCMember {
    std::string name;
    DpiCType type;
    std::vector<std::pair<std::int64_t, std::int64_t>> dimensions;
};

[[nodiscard]] std::optional<DpiCType> dpi_c_type(
    std::span<const semantic::sv::SourceToken> tokens);

// What mapping a resolved type needs beyond built-in keywords: a type's
// definition and a packed bound's constant value. The types themselves are
// the ones analysis stored on the declaration (DpiDeclaration::
// resolved_profile, IEEE 1800-2023 35.5.4, 35.5.6); no name is looked up.
struct DpiTypeContext {
    std::function<const semantic::sv::TypeDefinition*(semantic::TypeId)>
        definition;
    std::function<std::optional<std::int64_t>(semantic::ExpressionId)>
        evaluate;
    // The value of a named constant (a parameter or local parameter) of
    // the declaration's scope, for an unpacked dimension spelled in tokens:
    // `W`, or `p::W` by its identifiers (gate BE R5).
    std::function<std::optional<std::int64_t>(const support::ScopedName&)> constant;
    // The C typedef name of an unpacked structure type, unique per
    // SystemVerilog typedef: typedefs of equal layout share one structure
    // type but keep their own C names. `naming` is the typedef the
    // reference reached the structure through (invalid when none did).
    std::function<std::string(semantic::TypeId, semantic::DeclarationId naming)>
        struct_tag;
};

// The value of a constant integral expression spelled in tokens: decimal
// and based literals, named constants, parentheses, unary + - ~, the
// binary operators + - * / % << >> & | ^ ** and $clog2.
[[nodiscard]] std::optional<std::int64_t> dpi_constant_expression(
    std::span<const semantic::sv::SourceToken> tokens,
    const DpiTypeContext& context);

// One unpacked dimension of a formal: `[]` is open, `[N]` is [0:N-1].
struct DpiDimension {
    std::int64_t left { };
    std::int64_t right { };
    bool open { };
};

// The unpacked dimensions a formal declares after its name, outermost first;
// nullopt when one is not a constant range or `[]`.
[[nodiscard]] std::optional<std::vector<DpiDimension>> dpi_unpacked_dimensions(
    std::span<const semantic::sv::SourceToken> tokens,
    const DpiTypeContext& context);

// A type the DPI forbids (IEEE 1800-2023 35.5.5, 35.5.6).
enum class DpiTypeIssue : std::uint8_t {
    class_handle,
    unpacked_union,
    dynamic_array,
    not_small_value,
};

// Why a formal or result type that maps to no C type is illegal, when the
// type is one of the forbidden kinds.
[[nodiscard]] std::optional<DpiTypeIssue> dpi_type_issue(
    const semantic::sv::TypeReference& type, const DpiTypeContext& context);

// The type's bit width as one stream: a vector's or atom's bits, or a
// structure's members' (each times its elements).
[[nodiscard]] std::uint64_t dpi_c_type_stream_bits(const DpiCType& type);

// A formal or result type that may name a typedef: one that resolves to a
// built-in type maps like it, and a packed structure, union or array maps
// to a bit or logic vector (IEEE 1800-2023 35.5.6, H.7.6).
[[nodiscard]] std::optional<DpiCType> dpi_c_type(
    const semantic::sv::TypeReference& type, const DpiTypeContext& context);
// An import formal's stored type with the data type tokens it was written
// with: an open packed dimension `bit []` / `logic []` (IEEE 1800-2023
// 35.5.6.1, H.12) is the empty bracket pair of the written syntax, which the
// stored element type does not carry.
[[nodiscard]] std::optional<DpiCType> dpi_formal_c_type(
    const semantic::sv::TypeReference& type,
    std::span<const semantic::sv::SourceToken> type_tokens,
    const DpiTypeContext& context);

// The type context of a whole design's HIR.
[[nodiscard]] DpiTypeContext dpi_hir_type_context(
    const semantic::sv::Hir& hir);

// A C header declaring every validated DPI-C import and export with its
// Annex H C prototype, like other simulators' DPI header generation. Each
// unpacked structure a formal uses, directly or nested, has a C typedef
// with its members in declaration order (IEEE 1800-2023 H.7.8). A
// declaration whose types this mapping cannot spell is listed in a comment.
[[nodiscard]] std::string systemverilog_dpi_header(
    const semantic::sv::Hir& hir);

}  // namespace fsim::elaboration
