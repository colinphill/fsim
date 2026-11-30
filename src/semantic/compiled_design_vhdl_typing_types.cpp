// SPDX-License-Identifier: Apache-2.0
#include "compiled_design_vhdl_typing_internal.hpp"

#include "fsim/project/project.hpp"
#include "fsim/semantic/vhdl_standard_catalog.hpp"
#include "fsim/semantic/vhdl_standard_declaration.hpp"
#include "fsim/support/vhdl_standard_enumeration.hpp"

#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

// The structure of the types of a design (gate BD build D4, IEEE 1076-2019
// 5.1-5.7, 9.3.2, 9.3.6, 16.3). A declared type is the TypeDefinition of its
// base type (subtypes and type aliases followed); a type of the compiler-
// served STD.STANDARD is its support::StandardDeclaration row. No type is
// looked up by spelling: names are interned symbols, STANDARD rows are
// enumerators, declared types are TypeIds.

namespace fsim::semantic::vhdl_names {

namespace {

using SD = support::StandardDeclaration;

// A chain of subtypes, aliases and names that is longer than this is a cycle
// (a subtype of itself, 6.3): the analysis has already refused such a design.
constexpr int chain_limit = 256;

// 16.3: the class, base type, element and index subtype of a STANDARD type or
// subtype row, keyed by enumerator. The element and index texts of
// vhdl_standard_catalog() are the same facts (STRING: CHARACTER / POSITIVE,
// BIT_VECTOR: BIT / NATURAL, BOOLEAN_VECTOR: BOOLEAN / NATURAL, INTEGER_VECTOR:
// INTEGER / NATURAL, REAL_VECTOR: REAL / NATURAL, TIME_VECTOR: TIME / NATURAL);
// they are not read at run time.
struct StandardRow {
    TypeClass type_class { TypeClass::none };
    // The base type: the row itself for a type; INTEGER for the subtypes
    // NATURAL and POSITIVE, TIME for DELAY_LENGTH (16.3).
    SD base { SD::none };
    SD element { SD::none };
    SD index { SD::none };
};

[[nodiscard]] StandardRow standard_row(const SD row) noexcept
{
    constexpr auto enumeration = TypeClass::enumeration;
    switch (row) {
    case SD::boolean:
    case SD::bit:
    case SD::character:
    case SD::severity_level:
    case SD::file_open_kind:
    case SD::file_open_status:
    case SD::file_open_state:
    case SD::file_origin_kind:
    case SD::range_direction:
        return { enumeration, row, SD::none, SD::none };
    case SD::integer:
        return { TypeClass::integer, SD::integer, SD::none, SD::none };
    case SD::natural:
    case SD::positive:
        return { TypeClass::integer, SD::integer, SD::none, SD::none };
    case SD::real:
        return { TypeClass::floating, SD::real, SD::none, SD::none };
    case SD::time:
        return { TypeClass::physical, SD::time, SD::none, SD::none };
    case SD::delay_length:
        return { TypeClass::physical, SD::time, SD::none, SD::none };
    case SD::string:
        return { TypeClass::array, SD::string, SD::character, SD::positive };
    case SD::bit_vector:
        return { TypeClass::array, SD::bit_vector, SD::bit, SD::natural };
    case SD::boolean_vector:
        return { TypeClass::array, SD::boolean_vector, SD::boolean, SD::natural };
    case SD::integer_vector:
        return { TypeClass::array, SD::integer_vector, SD::integer, SD::natural };
    case SD::real_vector:
        return { TypeClass::array, SD::real_vector, SD::real, SD::natural };
    case SD::time_vector:
        return { TypeClass::array, SD::time_vector, SD::time, SD::natural };
    default:
        return { };
    }
}

[[nodiscard]] bool valid_year(const std::uint16_t year) noexcept
{
    return year == 1987U || year == 1993U || year == 2000U || year == 2002U
        || year == 2008U || year == 2019U;
}

// The literal symbols of the enumeration types of STANDARD (16.3), interned
// once. CHARACTER (16.3): 1987 has the 128 characters of ISO 646 (control
// characters as identifiers NUL..USP and DEL, graphic characters as character
// literals); 1993 and later the 256 characters of ISO 8859-1, adding the
// identifiers C128..C159 and the graphic characters 160..255. A character
// literal's symbol is its quoted text (support::vhdl_symbol keeps the case),
// one byte for the character, as the lexer produces it.
struct StandardLiterals {
    std::unordered_map<std::uint16_t, std::unordered_set<std::uint32_t>> by_type;
    std::unordered_set<std::uint32_t> character_1987;
    std::unordered_set<std::uint32_t> character_1993;
    std::uint32_t file_open_kind_2019 { };
    // BOOLEAN's literals in the order 16.3 declares them (FALSE, TRUE):
    // the symbol of the literal at each position.
    std::array<std::uint32_t, 2U> boolean_positions { };
};

[[nodiscard]] StandardLiterals build_standard_literals()
{
    namespace detail = support::vhdl_standard_enumeration_detail;
    StandardLiterals result;
    const auto add_all = [&](const SD row, const auto& literals) {
        auto& set = result.by_type[static_cast<std::uint16_t>(row)];
        for (const auto literal : literals) {
            set.insert(support::vhdl_symbol(literal).index());
        }
    };
    constexpr std::array<std::string_view, 2U> boolean_literals { "false", "true" };
    add_all(SD::boolean, boolean_literals);
    for (std::size_t position { }; position < boolean_literals.size(); ++position) {
        result.boolean_positions[position]
            = support::vhdl_symbol(boolean_literals[position]).index();
    }
    add_all(SD::bit, std::array<std::string_view, 2U> { "'0'", "'1'" });
    add_all(SD::severity_level, detail::severity_level);
    add_all(SD::file_open_kind, detail::file_open_kind);
    add_all(SD::file_open_status, detail::file_open_status);
    add_all(SD::range_direction, detail::range_direction);
    // 2019 16.3: FILE_ORIGIN_KIND and FILE_OPEN_STATE.
    add_all(SD::file_origin_kind,
        std::array<std::string_view, 3U> {
            "file_origin_begin", "file_origin_current", "file_origin_end" });
    add_all(SD::file_open_state,
        std::array<std::string_view, 2U> { "state_open", "state_closed" });
    // 2019 16.3: FILE_OPEN_KIND's fourth literal (position 3); the editions
    // before 2019 have three (standard_has_literal).
    result.file_open_kind_2019 = support::vhdl_symbol("read_write_mode").index();

    const auto add_character = [&](const unsigned code, const bool in_1987) {
        std::string text;
        if (code < detail::character_controls.size()) {
            text = std::string { detail::character_controls[code] };
        } else if (code == 127U) {
            text = "del";
        } else if (code >= 128U && code <= 159U) {
            text = "c" + std::to_string(code);
        } else {
            text = std::string { '\'', static_cast<char>(code), '\'' };
        }
        const auto symbol = support::vhdl_symbol(text).index();
        result.character_1993.insert(symbol);
        if (in_1987) {
            result.character_1987.insert(symbol);
        }
    };
    for (unsigned code = 0U; code < 256U; ++code) {
        add_character(code, code < 128U);
    }
    return result;
}

[[nodiscard]] const StandardLiterals& standard_literals()
{
    static const StandardLiterals literals = build_standard_literals();
    return literals;
}

[[nodiscard]] bool standard_has_literal(const SD type,
    const support::SymbolId literal, const std::uint16_t year)
{
    if (!support::available(type, year)) {
        return false;
    }
    const auto& tables = standard_literals();
    if (type == SD::character) {
        const auto& set = year == 1987U ? tables.character_1987
                                        : tables.character_1993;
        return set.contains(literal.index());
    }
    if (type == SD::file_open_kind && year >= 2019U
        && literal.index() == tables.file_open_kind_2019) {
        return true;
    }
    const auto found = tables.by_type.find(static_cast<std::uint16_t>(type));
    return found != tables.by_type.end() && found->second.contains(literal.index());
}

} // namespace

std::optional<bool> standard_boolean_literal(const support::SymbolId literal)
{
    const auto& positions = standard_literals().boolean_positions;
    if (literal.index() == positions[1]) {
        return true;
    }
    if (literal.index() == positions[0]) {
        return false;
    }
    return std::nullopt;
}

namespace {

[[nodiscard]] bool object_form(const vhdl::DeclarationForm form) noexcept
{
    switch (form) {
    case vhdl::DeclarationForm::constant:
    case vhdl::DeclarationForm::signal:
    case vhdl::DeclarationForm::variable:
    case vhdl::DeclarationForm::file:
    case vhdl::DeclarationForm::port:
    case vhdl::DeclarationForm::generic_constant:
        return true;
    default:
        return false;
    }
}

[[nodiscard]] bool numeric(const TypeClass type_class) noexcept
{
    return type_class == TypeClass::integer || type_class == TypeClass::floating
        || type_class == TypeClass::universal_integer
        || type_class == TypeClass::universal_real;
}

// The declarations and type definitions of the design, by id.
/// 6.5.3, 5.8: an interface type of a generic clause (of a package, 4.7;
/// a subprogram, 4.2.1; an entity, component or block, 6.5.6.1) that is
/// unclassified, private (5.8.2) or of a scalar class (scalar, discrete,
/// integer, physical, floating: 5.8.3-5.8.7), whose implicit operations
/// are those of its class: the template is typed against the formal, the
/// instance or specialization substitutes the actual. Array, access and
/// file interface types (5.8.8-5.8.10) have their index, element or
/// designated parts (SubtypeIndication::unspecified_components).

/// The class of the operations of a modeled interface type (5.8.2-5.8.7):
/// none for an unclassified or private one; a discrete or scalar one has
/// the operations of an enumeration type (relational, MINIMUM, MAXIMUM,
/// TO_STRING).
[[nodiscard]] TypeClass interface_class(const vhdl::Declaration& declaration) noexcept
{
    if (!declaration.subtype) {
        return TypeClass::none;
    }
    using Class = vhdl::UnspecifiedTypeClass;
    switch (declaration.subtype->unspecified_class) {
    case Class::scalar:
    case Class::discrete:
        return TypeClass::enumeration;
    case Class::integer:
        return TypeClass::integer;
    case Class::physical:
        return TypeClass::physical;
    case Class::floating:
        return TypeClass::floating;
    case Class::array:
        return TypeClass::array;
    case Class::access:
        return TypeClass::access;
    case Class::file:
        return TypeClass::file;
    default:
        return TypeClass::none;
    }
}

/// IEEE 1076-2019 6.5.2, 5.8.2-5.8.7: whether `declaration` is an interface
/// object (a port or formal parameter) written with an unspecified type
/// indication of the private or a scalar class (`L : type is range <>`):
/// it implies an anonymous formal generic type of its own (6.4.2.1: each
/// object of an identifier list is a single declaration). An array,
/// access or file class (5.8.8-5.8.10) is not modeled here.
[[nodiscard]] bool anonymous_interface_object(const vhdl::Declaration& declaration) noexcept
{
    if (declaration.form != vhdl::DeclarationForm::port || !declaration.subtype) {
        return false;
    }
    const auto& subtype = *declaration.subtype;
    if (subtype.written_type_mark || !subtype.unspecified_components.empty()
        || subtype.unspecified_array_index_count != 0U) {
        return false;
    }
    using Class = vhdl::UnspecifiedTypeClass;
    switch (subtype.unspecified_class) {
    case Class::private_type:
    case Class::scalar:
    case Class::discrete:
    case Class::integer:
    case Class::physical:
    case Class::floating:
        return true;
    default:
        return false;
    }
}

/// The type definition of a declared type, or nullptr for an interface type
/// (6.5.3), which has none.
[[nodiscard]] const vhdl::TypeDefinition* definition_if(const CompiledDesign& design, const TypeId id)
{
    const auto view = design.find_type(id);
    return view ? view->vhdl : nullptr;
}

[[nodiscard]] const vhdl::TypeDefinition& definition_of(
    const CompiledDesign& design, const TypeId id)
{
    const auto view = design.find_type(id);
    if (!view || view->vhdl == nullptr) {
        throw std::logic_error { "VHDL typing: type " + std::to_string(id.value())
            + " is not a VHDL type of the design" };
    }
    return *view->vhdl;
}

[[nodiscard]] const vhdl::Declaration& declaration_of(
    const CompiledDesign& design, const DeclarationId id)
{
    const auto view = design.find_declaration(id);
    if (!view || view->vhdl == nullptr) {
        throw std::logic_error { "VHDL typing: declaration "
            + std::to_string(id.value())
            + " is not a VHDL declaration of the design" };
    }
    return *view->vhdl;
}

// Following subtypes, aliases and names to base types (6.3, 6.6.3).
class Resolver {
public:
    // `target`: the edition the types are canonicalized to (Types).
    explicit Resolver(const CompiledDesign& design,
        const std::string_view target = { }) noexcept
        : design_ { design }
        , target_ { target }
    {
    }

    // 5.1: a type definition's base type: a subtype or alias (not the
    // declaration of an integer or floating type, `type T is range ...`, which
    // declares a distinct type kept as a subtype of its predefined base,
    // 5.2.3.1, 5.2.5.1) denotes the base type of its subtype indication.
    [[nodiscard]] Type from_definition(const vhdl::TypeDefinition& definition,
        const int depth) const
    {
        check(depth);
        const bool follows = (definition.form == vhdl::TypeForm::subtype
                                 || definition.form == vhdl::TypeForm::alias)
            && !definition.scalar_type;
        if (!follows) {
            return canonical(Types::declared(definition.id), depth);
        }
        return from_subtype(definition.base, depth + 1);
    }

    // 6.3: the type mark's target, else the STANDARD declaration its written
    // name denotes, else the declaration it selects; none when name analysis
    // left it undetermined.
    [[nodiscard]] Type from_subtype(const vhdl::SubtypeIndication& subtype,
        const int depth) const
    {
        check(depth);
        // `T'BASE`, `A'ELEMENT`, `A'INDEX(n)`, `P'DESIGNATED_SUBTYPE` (16.2.2,
        // 16.2.3): the mark (the prefix) gives a type, the attribute a type
        // of it. 'SUBTYPE takes the object prefix's subtype (from_object).
        if (subtype.predefined_attribute) {
            using Attribute = vhdl::PredefinedAttribute;
            const auto attribute = *subtype.predefined_attribute;
            if (attribute == Attribute::base || attribute == Attribute::element
                || attribute == Attribute::index
                || attribute == Attribute::designated_subtype) {
                auto prefix_subtype = subtype;
                prefix_subtype.predefined_attribute.reset();
                prefix_subtype.predefined_attribute_dimension.reset();
                const auto prefix = from_subtype(prefix_subtype, depth + 1);
                if (!prefix) {
                    return { };
                }
                const Types types { design_, std::string { target_ } };
                switch (attribute) {
                case Attribute::base:
                    return prefix; // a Type is a base type (5.1)
                case Attribute::element:
                    return types.class_of(prefix) == TypeClass::array ? types.element(prefix)
                                                                      : Type { };
                case Attribute::designated_subtype:
                    return types.class_of(prefix) == TypeClass::access ? types.designated(prefix)
                                                                       : Type { };
                default: {
                    std::size_t dimension { };
                    if (subtype.predefined_attribute_dimension) {
                        const auto* const written = design_.vhdl_hir.find_expression(
                            *subtype.predefined_attribute_dimension);
                        std::uint64_t value { };
                        if (written == nullptr
                            || written->kind != vhdl::ExpressionKind::integer_literal
                            || std::from_chars(written->text.data(),
                                   written->text.data() + written->text.size(), value)
                                    .ec != std::errc { }
                            || value == 0U) {
                            return { }; // not a literal: not modeled here
                        }
                        dimension = static_cast<std::size_t>(value - 1U);
                    }
                    if (types.class_of(prefix) != TypeClass::array
                        || dimension >= types.dimensions(prefix)) {
                        return { };
                    }
                    return types.index(prefix, dimension);
                }
                }
            }
        }
        // The indication's one answer is its written mark as analysis
        // resolved it (12.3, 12.4); the target is derived from it (the type
        // the selected declaration declares), so it names the definition
        // directly and a chain of subtypes is not walked one declaration at
        // a time (no fixed depth, 5.2.2). A STANDARD mark or an object
        // prefix (O'SUBTYPE) names no target.
        if (subtype.type_mark.target.valid()) {
            // A target outside the VHDL type definitions (an interface
            // type's placeholder, 6.5.3) is named by the written type mark.
            const auto view = design_.find_type(subtype.type_mark.target);
            if (view && view->vhdl != nullptr) {
                return from_definition(*view->vhdl, depth + 1);
            }
        }
        if (!subtype.written_type_mark) {
            return { };
        }
        const auto& mark = *subtype.written_type_mark;
        if (mark.selected && object_form(
                declaration_of(design_, *mark.selected).form)) {
            // O'SUBTYPE (16.2): the type mark is an object.
            return from_object(declaration_of(design_, *mark.selected), depth + 1);
        }
        return from_name(mark, depth + 1);
    }

    [[nodiscard]] Type from_name(const vhdl::Name& name, const int depth) const
    {
        check(depth);
        if (name.standard != SD::none) {
            return from_standard(name.standard);
        }
        // A type mark of the compiler-served STD.REFLECTION (2019 16.12),
        // which has no declaration: the type its row is or names.
        if (name.entity == vhdl::NameEntity::served
            && name.served_member != support::VhdlReflectionMember::none) {
            return Types::served(name.served_member);
        }
        if (name.selected) {
            return from_declaration(
                declaration_of(design_, *name.selected), depth + 1);
        }
        return { };
    }

    [[nodiscard]] static Type from_standard(const SD row) noexcept
    {
        const auto info = standard_row(row);
        return info.type_class == TypeClass::none ? Type { }
                                                  : Types::standard(info.base);
    }

    // A type or subtype declaration, or an alias of a type.
    [[nodiscard]] Type from_declaration(const vhdl::Declaration& declaration,
        const int depth) const
    {
        check(depth);
        switch (declaration.form) {
        case vhdl::DeclarationForm::type:
        case vhdl::DeclarationForm::subtype:
        case vhdl::DeclarationForm::generic_type:
        case vhdl::DeclarationForm::interface_type_part:
            if (!declaration.declared_type) {
                // A subtype declaration that names no model type (the copy
                // of a formal generic type in a generic-mapped package, 4.9:
                // a subtype of the actual): its type is its mark's (6.3).
                if (declaration.form == vhdl::DeclarationForm::subtype && declaration.subtype) {
                    return from_subtype(*declaration.subtype, depth + 1);
                }
                return { };
            }
            if (const auto view = design_.find_type(*declaration.declared_type);
                view && view->vhdl != nullptr) {
                return from_definition(*view->vhdl, depth + 1);
            }
            // An interface type (6.5.3) has no type definition: a type of
            // its own (the model type it declares) with the operations of
            // its class (5.8).
            if (vhdl::is_interface_type(declaration.form)) {
                return Types::declared(*declaration.declared_type);
            }
            return { };
        case vhdl::DeclarationForm::port:
            // 6.5.2: the anonymous formal generic type an interface object
            // written with an unspecified type indication implies.
            if (anonymous_interface_object(declaration)) {
                Type anonymous;
                anonymous.kind = Type::Kind::anonymous;
                anonymous.interface_object = declaration.id;
                return anonymous;
            }
            return { };
        case vhdl::DeclarationForm::alias:
            if (!declaration.alias_target) {
                return { };
            }
            return from_name(*declaration.alias_target, depth + 1);
        default:
            return { };
        }
    }

    // 6.4.2, 6.5: an object's base type; an object alias without a subtype
    // (6.6.2) has the type of the object it names.
    [[nodiscard]] Type from_object(const vhdl::Declaration& declaration,
        const int depth) const
    {
        check(depth);
        if (declaration.form == vhdl::DeclarationForm::alias) {
            if (declaration.subtype) {
                return from_subtype(*declaration.subtype, depth + 1);
            }
            if (declaration.alias_target && declaration.alias_target->selected) {
                const auto& target
                    = declaration_of(design_, *declaration.alias_target->selected);
                if (object_form(target.form)
                    || target.form == vhdl::DeclarationForm::alias) {
                    return from_object(target, depth + 1);
                }
            }
            return { };
        }
        if (!object_form(declaration.form)) {
            return { };
        }
        if (declaration.subtype) {
            return from_subtype(*declaration.subtype, depth + 1);
        }
        if (declaration.form == vhdl::DeclarationForm::constant) {
            return of_physical_unit(declaration);
        }
        return { };
    }

private:
    static void check(const int depth)
    {
        if (depth > chain_limit) {
            throw std::logic_error { "VHDL typing: a subtype, alias or type "
                                     "mark refers to itself" };
        }
    }

    // 5.2.4.1: a physical unit is declared as a constant of its physical
    // type, with no subtype of its own: the type whose definition lists it.
    [[nodiscard]] Type of_physical_unit(const vhdl::Declaration& unit) const
    {
        // BD2 E1 R1: the design's declaration -> listing-type index; its
        // entries are in table order, so the front is the first type.
        const auto& design = design_;
        const auto entries = design.vhdl_physical_units_declared_by(unit.id);
        if (entries && !entries->empty()
            && entries->front().type_position
                < design.vhdl_hir.types().size()) {
            return canonical(Types::declared(
                design.vhdl_hir.types()[entries->front().type_position].id), 0);
        }
        return { };
    }

    // Every edition mixes (owner 11-23): a type of a compiler-served package
    // of another edition is the type the target edition's copy declares
    // under its name (93 STD_LOGIC_VECTOR seen from 2008 is 2008
    // STD_ULOGIC_VECTOR, the base of 2008 STD_LOGIC_VECTOR), so the typing
    // of a unit compares one identity per type.
    [[nodiscard]] Type canonical(const Type& type, const int depth) const
    {
        if (target_.empty() || type.kind != Type::Kind::declared) {
            return type;
        }
        const auto counterpart = design_.vhdl_edition_type(type.declared, target_);
        if (!counterpart || *counterpart == type.declared) {
            return type;
        }
        const auto view = design_.find_type(*counterpart);
        if (!view || view->vhdl == nullptr) {
            return type;
        }
        return from_definition(*view->vhdl, depth + 1);
    }

    const CompiledDesign& design_;
    std::string_view target_;
};

// 5.2.2.1: whether an enumeration type has character literals.
[[nodiscard]] bool has_character_literals(const Types& types, const Type& type)
{
    switch (type.kind) {
    case Type::Kind::standard:
        return type.standard == SD::bit || type.standard == SD::character;
    case Type::Kind::declared:
        if (definition_if(types.design(), type.declared) == nullptr) {
            return false;
        }
        for (const auto& literal :
            definition_of(types.design(), type.declared).enumeration_literals) {
            if (!literal.spelling.empty() && literal.spelling.front() == '\'') {
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

constexpr int closely_related_limit = 64;

// 16.12: the class of a STD.REFLECTION type (its row's).
[[nodiscard]] TypeClass served_class(const support::VhdlReflectionMember member) noexcept
{
    if (member == support::VhdlReflectionMember::none) {
        return TypeClass::none;
    }
    switch (support::vhdl_reflection_declaration(member).type_class) {
    case support::VhdlReflectionClass::enumeration:
        return TypeClass::enumeration;
    case support::VhdlReflectionClass::integer:
        return TypeClass::integer;
    case support::VhdlReflectionClass::array:
        return TypeClass::array;
    case support::VhdlReflectionClass::access:
        return TypeClass::access;
    case support::VhdlReflectionClass::protected_type:
        return TypeClass::protected_type;
    case support::VhdlReflectionClass::none:
        break;
    }
    return TypeClass::none;
}

// Whether the STD.REFLECTION enumeration type `type` (TYPE_CLASS) declares
// the literal `literal` (5.2.2.1): the literal rows naming it as their type,
// by symbol (built once).
[[nodiscard]] bool served_literal(const support::VhdlReflectionMember type,
    const support::SymbolId literal)
{
    static const auto literals = [] {
        std::unordered_map<std::uint32_t, support::VhdlReflectionMember> table;
        for (const auto& row : support::vhdl_reflection_declarations) {
            if (row.kind == support::VhdlReflectionKind::literal) {
                table.emplace(support::vhdl_symbol(row.designator).index(), row.related);
            }
        }
        return table;
    }();
    const auto found = literals.find(literal.index());
    return found != literals.end() && found->second == type;
}

// 9.3.6.
[[nodiscard]] bool related(const Types& types, const Type& target,
    const Type& operand, const std::uint16_t year, const int depth)
{
    if (depth > closely_related_limit) {
        throw std::logic_error { "VHDL typing: closely related types nest "
                                 "without end" };
    }
    if (!target || !operand) {
        return false;
    }
    // A type is closely related to itself.
    if (target == operand) {
        return true;
    }
    const auto target_class = types.class_of(target);
    const auto operand_class = types.class_of(operand);
    // Abstract numeric types: any is closely related to any other.
    if (numeric(target_class) && numeric(operand_class)) {
        return true;
    }
    if (target_class == TypeClass::array && operand_class == TypeClass::array) {
        const auto dimensions = types.dimensions(target);
        if (dimensions == 0U || dimensions != types.dimensions(operand)) {
            return false;
        }
        const auto target_element = types.element(target);
        const auto operand_element = types.element(operand);
        if (year >= 2008U) {
            // 2008 and 2019 9.3.6: the element types are closely related.
            return related(types, target_element, operand_element, year, depth + 1);
        }
        // 1987-2002 (1993 7.3.5): the element types are the same and, for
        // each index position, the index types are the same or closely
        // related.
        if (!target_element || target_element != operand_element) {
            return false;
        }
        for (std::size_t dimension = 0U; dimension < dimensions; ++dimension) {
            const auto target_index = types.index(target, dimension);
            const auto operand_index = types.index(operand, dimension);
            // A dimension written as a discrete range (`array (1 to 5)`)
            // names no index type: it is the type of the range's bounds
            // (5.3.2.2), which only the expression typing core knows. An
            // index type that is not known here decides nothing (analysis
            // mode: unknown information reports nothing).
            if (!target_index || !operand_index) {
                continue;
            }
            if (!related(types, target_index, operand_index, year, depth + 1)) {
                return false;
            }
        }
        return true;
    }
    if (target_class == TypeClass::record && operand_class == TypeClass::record
        && year >= 2019U) {
        // 1076-2019 9.3.6 (record types are closely related only from 2019;
        // 1076-2008 9.3.6 relates abstract numeric and array types): each
        // element has a matching element (9.2.3: the same simple name, by
        // its lexical identity, 15.4.3) in the other type, with closely
        // related types.
        const auto matched = [&](const Type& from, const Type& in,
                                 const bool from_target) {
            for (const auto& element :
                definition_of(types.design(), from.declared).record_elements) {
                const auto other = types.record_element(in, element.symbol);
                const auto mine = types.of_subtype(element.subtype);
                if (!other
                    || !(from_target ? related(types, mine, other, year, depth + 1)
                                     : related(types, other, mine, year, depth + 1))) {
                    return false;
                }
            }
            return true;
        };
        return matched(target, operand, true) && matched(operand, target, false);
    }
    // No other types are closely related.
    return false;
}

} // namespace

vhdl::TypeIdentity vhdl_base_type_of(
    const CompiledDesign& design, const vhdl::SubtypeIndication& subtype)
{
    // Asked by name analysis (homographs, 12.3) while marks may still be
    // unresolved or erroneous: a mark that names no type, or a chain that
    // refers to itself, has no known base type here (its error is typing's).
    try {
        return Types { design }.of_subtype(subtype);
    } catch (const std::logic_error&) {
        return { };
    }
}

Types::Types(const CompiledDesign& design, std::string target)
    : design_ { design }
    , target_ { std::move(target) }
{
}

TypeClass Types::class_of(const Type& type) const
{
    switch (type.kind) {
    case Type::Kind::none:
        return TypeClass::none;
    case Type::Kind::universal_integer:
        return TypeClass::universal_integer;
    case Type::Kind::universal_real:
        return TypeClass::universal_real;
    case Type::Kind::standard:
        return standard_row(type.standard).type_class;
    case Type::Kind::served:
        return served_class(type.served);
    case Type::Kind::anonymous: {
        // 5.8.2-5.8.7: the class of the operations its indication names.
        const auto* const interface = interface_declaration(type);
        return interface == nullptr ? TypeClass::none : interface_class(*interface);
    }
    case Type::Kind::declared:
        break;
    }
    if (definition_if(design_, type.declared) == nullptr) {
        // An interface type (6.5.3): the class of its operations (5.8).
        const auto* const interface = interface_declaration(type);
        return interface == nullptr ? TypeClass::none : interface_class(*interface);
    }
    const auto& definition = definition_of(design_, type.declared);
    switch (definition.form) {
    case vhdl::TypeForm::enumeration:
        return TypeClass::enumeration;
    case vhdl::TypeForm::array:
        return TypeClass::array;
    case vhdl::TypeForm::record:
        return TypeClass::record;
    case vhdl::TypeForm::access:
        return TypeClass::access;
    case vhdl::TypeForm::file:
        return TypeClass::file;
    case vhdl::TypeForm::protected_type:
    case vhdl::TypeForm::protected_body:
        return TypeClass::protected_type;
    case vhdl::TypeForm::physical:
        return TypeClass::physical;
    case vhdl::TypeForm::scalar:
    case vhdl::TypeForm::subtype:
    case vhdl::TypeForm::alias: {
        // A declared integer or floating type is kept as a subtype of its
        // predefined base (5.2.3.1, 5.2.5.1): its class is the base's.
        if (!definition.scalar_type && definition.form != vhdl::TypeForm::scalar) {
            // A plain subtype or alias is never a base type: from_definition
            // followed it.
            throw std::logic_error { "VHDL typing: class of a subtype "
                                     "that is not a base type" };
        }
        if (definition.scalar_type) {
            // 5.2.3.1, 5.2.5.1: the class the type definition gives (its
            // base is an anonymous type of that class, not INTEGER or REAL).
            return definition.floating_type ? TypeClass::floating : TypeClass::integer;
        }
        const auto base = Resolver { design_, target_ }.from_subtype(definition.base, 0);
        if (base == type) {
            throw std::logic_error { "VHDL typing: a type is its own base" };
        }
        return class_of(base);
    }
    case vhdl::TypeForm::unresolved:
        return TypeClass::none;
    }
    return TypeClass::none;
}

Type Types::of_type_declaration(const vhdl::Declaration& declaration) const
{
    return Resolver { design_, target_ }.from_declaration(declaration, 0);
}

Type Types::of_subtype(const vhdl::SubtypeIndication& subtype) const
{
    return Resolver { design_, target_ }.from_subtype(subtype, 0);
}

Type Types::of_standard(const support::StandardDeclaration declaration) const
{
    return Resolver::from_standard(declaration);
}

Type Types::of_object(const vhdl::Declaration& declaration) const
{
    return Resolver { design_, target_ }.from_object(declaration, 0);
}

Type Types::result_of(const vhdl::Declaration& function) const
{
    if (function.form == vhdl::DeclarationForm::alias) {
        // 6.6.3: an alias of a function has the profile its signature gives.
        if (function.alias_signature && function.alias_signature->result) {
            return of_subtype(*function.alias_signature->result);
        }
        return { };
    }
    if (!function.callable || !function.callable->function
        || !function.callable->return_type) {
        return { };
    }
    return of_subtype(*function.callable->return_type);
}

Type Types::of_literal(const vhdl::Declaration& literal) const
{
    if (literal.form != vhdl::DeclarationForm::enumeration_literal) {
        throw std::logic_error { "VHDL typing: declaration "
            + std::to_string(literal.id.value())
            + " is not an enumeration literal" };
    }
    // The builder gives a literal the subtype indication of its enumeration
    // type, whose type mark targets the type definition that lists it.
    if (!literal.subtype) {
        return { };
    }
    return of_subtype(*literal.subtype);
}

std::size_t Types::dimensions(const Type& array) const
{
    switch (array.kind) {
    case Type::Kind::standard:
        return standard_row(array.standard).type_class == TypeClass::array ? 1U : 0U;
    case Type::Kind::served:
        // INDEX_VECTOR (16.12) is the one array type of STD.REFLECTION.
        return served_class(array.served) == TypeClass::array ? 1U : 0U;
    case Type::Kind::declared:
        if (class_of(array) != TypeClass::array) {
            return 0U;
        }
        if (const auto* const parts = interface_parts(array)) {
            return parts->size() - 1U; // the index parts (5.8.8)
        }
        return definition_of(design_, array.declared).array_dimensions.size();
    default:
        return 0U;
    }
}

Type Types::element(const Type& array) const
{
    switch (array.kind) {
    case Type::Kind::standard: {
        const auto row = standard_row(array.standard);
        return row.type_class == TypeClass::array ? Resolver::from_standard(row.element)
                                                  : Type { };
    }
    case Type::Kind::served:
        return served_class(array.served) == TypeClass::array
            ? served(support::vhdl_reflection_declaration(array.served).related)
            : Type { };
    case Type::Kind::declared: {
        if (class_of(array) != TypeClass::array) {
            return { };
        }
        if (const auto* const parts = interface_parts(array)) {
            return of_subtype(parts->back()); // 5.8.8
        }
        const auto& definition = definition_of(design_, array.declared);
        return definition.element_subtype ? of_subtype(*definition.element_subtype)
                                          : Type { };
    }
    default:
        return { };
    }
}

Type Types::index(const Type& array, const std::size_t dimension) const
{
    switch (array.kind) {
    case Type::Kind::standard: {
        const auto row = standard_row(array.standard);
        if (row.type_class != TypeClass::array || dimension != 0U) {
            return { };
        }
        return Resolver::from_standard(row.index);
    }
    case Type::Kind::served:
        return served_class(array.served) == TypeClass::array && dimension == 0U
            ? served(support::vhdl_reflection_declaration(array.served).index)
            : Type { };
    case Type::Kind::declared: {
        if (class_of(array) != TypeClass::array) {
            return { };
        }
        if (const auto* const parts = interface_parts(array)) {
            return dimension + 1U < parts->size() ? of_subtype((*parts)[dimension])
                                                  : Type { };
        }
        const auto& ranges = definition_of(design_, array.declared).array_dimensions;
        if (dimension >= ranges.size()) {
            return { };
        }
        // An index subtype name (`natural range <>`, a subtype or type name,
        // 5.3.2.1); a discrete range written in the array definition names
        // no type and is typed by its bounds (the typing core, 5.3.2.2).
        if (ranges[dimension].implied_index_subtype) {
            return { };
        }
        return Resolver { design_, target_ }.from_name(ranges[dimension].index_subtype, 0);
    }
    default:
        return { };
    }
}

Type Types::record_element(const Type& record, const support::SymbolId element) const
{
    // 8.3: the element whose identifier has the suffix's lexical identity
    // (RecordElement::symbol, 15.4.3).
    const auto position = record_element_position(record, element);
    if (!position) {
        return { };
    }
    return of_subtype(definition_of(design_, record.declared).record_elements[*position].subtype);
}

std::optional<std::uint32_t> Types::record_element_position(
    const Type& record, const support::SymbolId element) const
{
    if (record.kind != Type::Kind::declared || class_of(record) != TypeClass::record
        || definition_if(design_, record.declared) == nullptr) {
        return std::nullopt;
    }
    auto [entry, inserted] = element_positions_.try_emplace(record.declared.value());
    if (inserted) {
        const auto& elements = definition_of(design_, record.declared).record_elements;
        for (std::uint32_t position { }; position < elements.size(); ++position) {
            entry->second.try_emplace(elements[position].symbol.index(), position);
        }
    }
    const auto found = entry->second.find(element.index());
    return found == entry->second.end() ? std::nullopt : std::optional { found->second };
}

bool Types::lacks_record_element(const Type& record, const support::SymbolId element) const
{
    if (record.kind != Type::Kind::declared || class_of(record) != TypeClass::record
        || definition_if(design_, record.declared) == nullptr) {
        return false;
    }
    return !record_element_position(record, element);
}

Type Types::designated(const Type& type) const
{
    if (type.kind == Type::Kind::served) {
        // A mirror access type designates its protected type (16.12).
        return served_class(type.served) == TypeClass::access
            ? served(support::vhdl_reflection_declaration(type.served).related)
            : Type { };
    }
    if (type.kind != Type::Kind::declared) {
        return { };
    }
    // An access or file interface type: its designated or element part
    // (5.8.9, 5.8.10).
    if (const auto* const parts = interface_parts(type)) {
        const auto c = class_of(type);
        return (c == TypeClass::access || c == TypeClass::file) && parts->size() == 1U
            ? of_subtype(parts->front())
            : Type { };
    }
    if (definition_if(design_, type.declared) == nullptr) {
        return { };
    }
    const auto& definition = definition_of(design_, type.declared);
    switch (class_of(type)) {
    case TypeClass::access:
        return definition.designated_subtype
            ? of_subtype(*definition.designated_subtype)
            : Type { };
    case TypeClass::file:
        // The builder keeps a file type's subtype in element_subtype.
        return definition.element_subtype ? of_subtype(*definition.element_subtype)
                                          : Type { };
    default:
        return { };
    }
}

bool Types::has_literal(const Type& type, const support::SymbolId literal,
    const std::uint16_t year) const
{
    if (!valid_year(year)) {
        throw std::logic_error { "VHDL typing: unknown VHDL edition "
            + std::to_string(year) };
    }
    switch (type.kind) {
    case Type::Kind::standard:
        return standard_has_literal(type.standard, literal, year);
    case Type::Kind::served:
        return served_class(type.served) == TypeClass::enumeration
            && served_literal(type.served, literal);
    case Type::Kind::declared:
        if (class_of(type) != TypeClass::enumeration
            || definition_if(design_, type.declared) == nullptr) {
            return false;
        }
        for (const auto& candidate :
            definition_of(design_, type.declared).enumeration_literals) {
            if (support::vhdl_symbol(candidate.spelling) == literal) {
                return true;
            }
        }
        return false;
    default:
        return false;
    }
}

bool Types::closely_related(const Type& target, const Type& operand,
    const std::uint16_t year) const
{
    return related(*this, target, operand, year, 0);
}

bool Types::string_type(const Type& type) const
{
    if (dimensions(type) != 1U) {
        return false;
    }
    const auto component = element(type);
    return component && class_of(component) == TypeClass::enumeration
        && has_character_literals(*this, component);
}

std::string Types::describe(const Type& type) const
{
    switch (type.kind) {
    case Type::Kind::none:
        return "(no type)";
    case Type::Kind::universal_integer:
        return "universal_integer";
    case Type::Kind::universal_real:
        return "universal_real";
    case Type::Kind::standard:
        return vhdl_standard_catalog()[support::catalog_row(type.standard)].name;
    case Type::Kind::served:
        return std::string { support::vhdl_reflection_declaration(type.served).designator };
    case Type::Kind::declared:
        if (const auto* const interface = interface_declaration(type)) {
            return interface->name;
        }
        return definition_of(design_, type.declared).name;
    case Type::Kind::anonymous:
        if (const auto* const interface = interface_declaration(type)) {
            return "the anonymous type of '" + interface->name + "'";
        }
        return "(an anonymous type)";
    }
    return { };
}

const std::vector<vhdl::SubtypeIndication>* Types::interface_parts(const Type& type) const
{
    const auto* const interface = interface_declaration(type);
    if (interface == nullptr || !interface->subtype
        || interface->subtype->unspecified_components.empty()) {
        return nullptr;
    }
    return &interface->subtype->unspecified_components;
}

const vhdl::Declaration* Types::interface_declaration(const Type& type) const
{
    if (type.kind == Type::Kind::anonymous) {
        // 6.5.2: the interface object whose indication implies the type.
        const auto view = design_.find_declaration(type.interface_object);
        return view && view->vhdl != nullptr && anonymous_interface_object(*view->vhdl)
            ? view->vhdl
            : nullptr;
    }
    if (type.kind != Type::Kind::declared || !type.declared.valid()
        || definition_if(design_, type.declared) != nullptr) {
        return nullptr;
    }
    const auto& design = design_;
    for (const auto id : design.vhdl_declarations_of_type(type.declared)) {
        const auto view = design.find_declaration(id);
        if (view && view->vhdl != nullptr
            && vhdl::is_interface_type(view->vhdl->form)) {
            return view->vhdl;
        }
    }
    return nullptr;
}

std::optional<vhdl::SubtypeIndication> subtype_of(
    const CompiledDesign& design, const Types& types, const Type& type)
{
    vhdl::Name mark;
    vhdl::SubtypeIndication result;
    if (type.kind == Type::Kind::standard) {
        mark.standard = type.standard;
        mark.spelling = std::string { support::name(type.standard) };
    } else if (type.kind == Type::Kind::declared && type.declared.valid()) {
        if (const auto* const definition = design.vhdl_hir.find_type(type.declared);
            definition != nullptr && definition->declaration.valid()) {
            mark.selected = definition->declaration;
            mark.spelling = definition->name;
        } else if (const auto* const interface = types.interface_declaration(type)) {
            mark.selected = interface->id;
            mark.spelling = interface->name;
        } else {
            return std::nullopt;
        }
        result.type_mark.target = type.declared;
    } else {
        return std::nullopt;
    }
    mark.canonical = support::canonical_vhdl_spelling(mark.spelling);
    if (!mark.text().empty()) {
        mark.symbol = support::vhdl_symbol(mark.text());
    }
    mark.analyzed = true;
    result.type_mark.spelling = mark.spelling;
    result.written_type_mark = std::move(mark);
    return result;
}

std::vector<InterfacePartActual> interface_part_actuals(
    const CompiledDesign& design, const Types& types, const vhdl::Declaration& formal,
    const Type& actual)
{
    std::vector<InterfacePartActual> result;
    const auto walk = [&](const auto& self, const vhdl::SubtypeIndication& owner,
                          const Type& owner_actual) -> void {
        const auto& parts = owner.unspecified_components;
        const auto array = owner.unspecified_class == vhdl::UnspecifiedTypeClass::array;
        for (std::size_t index { }; index < parts.size(); ++index) {
            // 5.8.8: the index parts, then the element part; 5.8.9/5.8.10:
            // the designated or element part.
            const Type part_actual = !owner_actual ? Type { }
                : array ? (index + 1U < parts.size() ? types.index(owner_actual, index)
                                                     : types.element(owner_actual))
                        : types.designated(owner_actual);
            const auto& part = parts[index];
            if (part.written_type_mark && part.written_type_mark->selected) {
                const auto* const declaration
                    = design.vhdl_hir.find_declaration(*part.written_type_mark->selected);
                if (declaration != nullptr
                    && declaration->form == vhdl::DeclarationForm::interface_type_part
                    && part_actual) {
                    result.push_back({ declaration->id, part_actual });
                }
            }
            self(self, part, part_actual);
        }
    };
    if (formal.subtype) {
        walk(walk, *formal.subtype, actual);
    }
    return result;
}

std::unordered_map<std::uint8_t, DeclarationId> type_operations(
    const Types& types, const Type& type)
{
    std::unordered_map<std::uint8_t, DeclarationId> result;
    if (type.kind != Type::Kind::declared) {
        return result;
    }
    const auto& design = types.design();
    const auto* const definition = design.vhdl_hir.find_type(type.declared);
    const auto* const declared = definition == nullptr
        ? nullptr : design.vhdl_hir.find_declaration(definition->declaration);
    const auto members = declared == nullptr
        ? std::nullopt : design.vhdl_declarations_in_scope(declared->scope);
    if (!members) {
        return result;
    }
    // The predefined operation, its designator, arity, and result: the
    // type (T), BOOLEAN or STRING (5.8.2-5.8.7, 9.2).
    using Op = vhdl::PredefinedOperation;
    enum class Result : std::uint8_t { type, boolean, string };
    struct Operator {
        Op operation;
        std::string_view designator;
        std::size_t arity;
        Result result;
    };
    static constexpr Operator operators[] {
        { Op::eq, "=", 2U, Result::boolean }, { Op::ne, "/=", 2U, Result::boolean },
        { Op::lt, "<", 2U, Result::boolean }, { Op::le, "<=", 2U, Result::boolean },
        { Op::gt, ">", 2U, Result::boolean }, { Op::ge, ">=", 2U, Result::boolean },
        { Op::add, "+", 2U, Result::type }, { Op::subtract, "-", 2U, Result::type },
        { Op::multiply, "*", 2U, Result::type }, { Op::divide, "/", 2U, Result::type },
        { Op::modulus, "mod", 2U, Result::type }, { Op::remainder, "rem", 2U, Result::type },
        { Op::identity, "+", 1U, Result::type }, { Op::negation, "-", 1U, Result::type },
        { Op::absolute, "abs", 1U, Result::type },
        { Op::minimum, "minimum", 2U, Result::type }, { Op::maximum, "maximum", 2U, Result::type },
        { Op::to_string, "to_string", 1U, Result::string },
    };
    const auto boolean = Types::standard(support::StandardDeclaration::boolean);
    const auto string = Types::standard(support::StandardDeclaration::string);
    for (const auto id : *members) {
        const auto* const function = design.vhdl_hir.find_declaration(id);
        if (function == nullptr || !function->callable || !function->callable->function
            || !function->callable->return_type) {
            continue;
        }
        const auto symbol = support::vhdl_symbol(function->name);
        for (const auto& candidate : operators) {
            const auto key = static_cast<std::uint8_t>(candidate.operation);
            if (result.contains(key) || function->callable->formals.size() != candidate.arity
                || symbol != support::vhdl_symbol(candidate.designator)) {
                continue;
            }
            const auto& wanted = candidate.result == Result::boolean ? boolean
                : candidate.result == Result::string                 ? string
                                                                     : type;
            const bool operands = std::ranges::all_of(function->callable->formals,
                [&](const DeclarationId formal) {
                    const auto* const record = design.vhdl_hir.find_declaration(formal);
                    return record != nullptr && types.of_object(*record) == type;
                });
            if (operands && types.of_subtype(*function->callable->return_type) == wanted) {
                result.emplace(key, id);
            }
        }
    }
    return result;
}

std::uint16_t edition_of(const Regions& regions, const ScopeId scope)
{
    const auto* const unit = regions.unit_of(scope);
    if (unit == nullptr) {
        return 0U;
    }
    const auto standard = project::parse_vhdl_standard(unit->standard);
    return standard ? standard_year(*standard) : std::uint16_t { 0U };
}

} // namespace fsim::semantic::vhdl_names
