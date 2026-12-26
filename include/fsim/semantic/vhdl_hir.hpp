// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/model.hpp"
#include "fsim/support/vhdl_entity_class.hpp"
#include "fsim/support/expression_marker.hpp"
#include "fsim/support/rare_vector.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_standard_package_form.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_operator.hpp"
#include "fsim/support/vhdl_reflection_declarations.hpp"
#include "fsim/support/vhdl_standard_declaration.hpp"

#include <array>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fsim::semantic::vhdl {

enum class UnitKind : std::uint8_t {
    entity,
    architecture,
    configuration,
    package,
    context,
    psl_verification_unit,
};

enum class Direction : std::uint8_t {
    unknown,
    input,
    output,
    inout,
    buffer,
};

enum class ObjectClass : std::uint8_t {
    constant,
    signal,
    variable,
    file,
};

enum class ValueDomain : std::uint8_t {
    unknown,
    bit2,
    logic4,
    logic9,
    boolean,
    integer,
    string,
};

enum class DeclarationForm : std::uint8_t {
    type,
    subtype,
    generic_constant,
    generic_type,
    generic_function,
    generic_procedure,
    generic_package,
    port,
    signal,
    constant,
    variable,
    file,
    alias,
    function,
    procedure,
    generic_function_template,
    generic_procedure_template,
    generic_function_instance,
    generic_procedure_instance,
    package_instance,
    component,
    enumeration_literal,
    generated,
    attribute_declaration,
    attribute_specification,
    group_template,
    group_instance,
    mode_view,
    /// The constant a generate parameter specification declares (IEEE
    /// 1076-2019 11.8); its value is the elaborated iteration's
    /// (GenerateRegion::parameter).
    generate_parameter,
    /// An anonymous part of a classified interface type (IEEE 1076-2019
    /// 6.5.3: `type is private` written as an index, element or designated
    /// type of an array, access or file generic type, 5.8.8-5.8.10): an
    /// interface type of the generic clause's region without a name (not
    /// visible, 12.3), bound by the corresponding part of the generic
    /// type's actual (6.5.7.2). Never a formal of the generic clause.
    interface_type_part,
    /// A package declaration that is a declarative item (IEEE 1076-2019
    /// 4.7: of a package, package body, block or generate statement, 11.2,
    /// 11.8): a declaration of the enclosing region; `nested_scope` is its
    /// own declarative region, `children` its generics and declarations.
    /// A generic one is an uninstantiated package (4.9 template).
    package_declaration,
    /// The package body of such a package (4.8), in the region of the
    /// enclosing package body; `nested_scope` and `children` as above.
    package_body,
};

/// Whether a declaration of `form` declares a type or subtype (IEEE
/// 1076-2019 6.2, 6.3), a formal generic type included (6.5.3).
[[nodiscard]] constexpr bool type_declaration_form(
    const DeclarationForm form) noexcept
{
    return form == DeclarationForm::type || form == DeclarationForm::subtype
        || form == DeclarationForm::generic_type;
}

enum class TypeForm : std::uint8_t {
    unresolved,
    scalar,
    enumeration,
    array,
    record,
    access,
    file,
    protected_type,
    protected_body,
    physical,
    subtype,
    alias,
};

enum class UnspecifiedTypeClass : std::uint8_t {
    none,
    private_type,
    scalar,
    discrete,
    integer,
    physical,
    floating,
    array,
    access,
    file,
};

enum class RangeKind : std::uint8_t {
    integer,
    enumeration,
    discrete,
    array_index,
};

enum class ContextKind : std::uint8_t {
    library_clause,
    use_clause,
    context_reference,
};

enum class PslVerificationUnitKind : std::uint8_t {
    unit,
    property,
    mode,
};

enum class PslDeclarationKind : std::uint8_t {
    default_clock,
    boolean,
    sequence,
    property,
    endpoint,
};

enum class PslDirectiveKind : std::uint8_t {
    assert_directive,
    assume,
    restrict,
    cover,
};

enum class PslExpressionClass : std::uint8_t {
    invalid,
    boolean,
    sequence,
    property,
    endpoint,
    static_integer,
};

enum class PslTemporalOperatorKind : std::uint8_t {
    sequence_concatenation,
    sequence_fusion,
    consecutive_repetition,
    nonconsecutive_repetition,
    goto_repetition,
    overlapped_suffix_implication,
    nonoverlapped_suffix_implication,
    next,
    previous,
    eventually,
    always,
    until,
    before,
    within,
};

enum class PslUnknownPolicy : std::uint8_t {
    false_value,
};

enum class AssociationKind : std::uint8_t {
    expression,
    type,
    open,
    default_box,
    /// Made by analysis for a formal generic subprogram the generic map of
    /// a component or entity instantiation leaves unassociated (or
    /// associates with `<>`): its expression denotes the subprogram the
    /// formal's default denotes at the instantiation (6.5.6.2), with the
    /// stored result of an explicit actual (gate BD2 K4 C4b).
    implied,
};

enum class BindingKind : std::uint8_t {
    entity,
    configuration,
    open,
};

enum class InstanceSelection : std::uint8_t {
    labels,
    all,
    others,
};

enum class DisconnectionSelection : std::uint8_t {
    explicit_names,
    all,
    others,
};

enum class GenerateKind : std::uint8_t {
    block,
    conditional,
    iterative,
    selection,
};

enum class PredefinedAttribute : std::uint8_t {
    left,
    right,
    high,
    low,
    range,
    reverse_range,
    length,
    ascending,
    pos,
    val,
    succ,
    pred,
    leftof,
    rightof,
    image,
    value,
    // Appended for VHDL-2019 so every retained v3 numeric identity above is
    // stable across object/design serialization.
    index,
    designated_subtype,
    reflect,
    element,
    // Appended for gate BD D4 (12.5 typing of every attribute name, 16.2):
    // signal attributes (16.2.4), named-entity attributes (16.2.5), the
    // 1987 BEHAVIOR/STRUCTURE (1076-1987 14.1), 2019 SUBTYPE/CONVERSE/BASE.
    base,
    subtype,
    converse,
    event,
    active,
    last_event,
    last_active,
    last_value,
    driving,
    driving_value,
    stable,
    quiet,
    transaction,
    delayed,
    simple_name,
    instance_name,
    path_name,
    behavior,
    structure,
};

/// The direction a range or slice node was written with: `L to R` or
/// `L downto R` (IEEE 1076-2019 5.2.1, 8.5); none for every other node.
enum class WrittenRangeDirection : std::uint8_t { none, to, downto };

/// The direction the parser's lowered reserved word of a range or slice node
/// denotes; none for any other word. Called only by the HIR builders, which
/// store the result (Expression::range_direction).
[[nodiscard]] constexpr WrittenRangeDirection range_direction_of_reserved_word(
    const std::string_view word) noexcept
{
    return word == "downto" ? WrittenRangeDirection::downto
        : word == "to"      ? WrittenRangeDirection::to
                            : WrittenRangeDirection::none;
}

enum class ExpressionKind : std::uint8_t {
    invalid,
    name,
    integer_literal,
    real_literal,
    boolean_literal,
    logic_literal,
    string_literal,
    unary,
    update,
    binary,
    call,
    index,
    slice,
    aggregate,
    concatenation,
    replication,
    default_choice,
    conditional,
};

enum class StatementKind : std::uint8_t {
    signal_assignment,
    variable_assignment,
    conditional,
    selection,
    loop,
    exit_loop,
    next_loop,
    return_statement,
    procedure_call,
    assertion,
    report,
    wait_statement,
    block,
    force,
    release,
    /// The sampling statement of a PSL sampling process (Statement::
    /// psl_sample; gate BD2 F-K-V123).
    psl_sample,
    null_statement,
};

enum class DelayMechanism : std::uint8_t {
    implicit_inertial,
    inertial,
    transport,
};

/// A source-level name plus the semantic declarations visible for it.
/// `canonical` is lower-case for ordinary VHDL identifiers and preserves
/// extended/character-literal spelling.
/// The named entity name analysis resolved a name to when it is no
/// declaration a Name holds in `selected` / `overloads` / `standard` (IEEE
/// 1076-2019 12.3, 13.1, 13.2; gate BD2 K1). Set with `analyzed` false.
enum class NameEntity : std::uint8_t {
    /// A declaration result (`analyzed`), or the name is not analyzed.
    none,
    /// A logical library (13.2): `entity_library`.
    library,
    /// A library unit (13.1): `entity_library`.`entity_unit`; also a
    /// primary unit of another VHDL edition the design has no HIR of.
    library_unit,
    /// The compiler-served package STD.STANDARD itself (16.3).
    standard_package,
    /// A compiler-served package of STD other than STANDARD, or one of its
    /// members (16.6 STD.REFLECTION): `entity_unit` is the package.
    served,
    /// An entity implicitly declared without a HIR declaration: a
    /// statement label (11.1) or generate parameter (11.8).
    undeclared,
    /// The simple name of an enclosing named construct (8.3): `construct`.
    construct,
    last = construct,
};

/// The kind of named construct a label or enclosing-construct name denotes
/// (IEEE 1076-2019 8.3 expanded names, 10.11/10.12 loop labels, 16.2.5
/// 'PATH_NAME prefixes; gate BD2 E1).
enum class ConstructKind : std::uint8_t {
    none,
    entity,
    architecture,
    package,
    process,
    block,
    generate,
    loop,
    statement,
    instance,
    subprogram,
    last = subprogram,
};

/// A named construct of the name's own unit: its declarative region and
/// the HIR item that carries the label (one of statement/process/instance,
/// none for a library unit or subprogram). Labels are local to a unit, so
/// the ids need no anchor.
struct ConstructDenotation {
    ConstructKind kind { ConstructKind::none };
    std::optional<ScopeId> scope;
    std::optional<StatementId> statement;
    std::optional<ProcessId> process;
    std::optional<InstanceId> instance;
    bool operator==(const ConstructDenotation&) const = default;
};

/// A predefined operation that a type declaration implicitly declares (IEEE
/// 1076-2019 5.2.6, 5.3.2.4, 5.4.3, 5.5.2, 5.6, 5.7, 9.2): the operation
/// alone; its operand and result types are those of the expression and its
/// operands (Expression::type), e.g. `concatenate` covers the array-array,
/// array-element, element-array and element-element forms, a logical
/// operator with one operand is the reduction (9.2.2, 2008).
enum class PredefinedOperation : std::uint8_t {
    none,
    eq, ne, lt, le, gt, ge,
    match_eq, match_ne, match_lt, match_le, match_gt, match_ge,
    logical_and, logical_or, logical_nand, logical_nor, logical_xor,
    logical_xnor, logical_not,
    add, subtract, multiply, divide, modulus, remainder, power, absolute,
    identity, negation,
    concatenate,
    shift_sll, shift_srl, shift_sla, shift_sra, shift_rol, shift_ror,
    condition,
    minimum, maximum, to_string,
    deallocate,
    file_open, file_close, read, write, endfile, flush, file_rewind,
    file_seek, file_truncate, file_state, file_mode, file_position,
    file_size, file_canseek,
    /// FILE_OPEN(STATUS, F, EXTERNAL_NAME, OPEN_KIND) (5.5.2), the
    /// procedure whose first formal is the status (gate BD2 E1).
    file_open_status,
    last = file_open_status,
};

struct Name {
    std::string spelling;
    std::string canonical;
    SourceSpanId source;
    std::optional<DeclarationId> selected;
    std::vector<DeclarationId> overloads;
    /// The interned canonical identifier (owner 11-19; support/symbol.hpp),
    /// set when the HIR is built (intern_names): symbol == the symbol of
    /// text(). Lookup compares symbols, never text. Left out of equality:
    /// a Name built by the compiler may not carry one yet.
    support::SymbolId symbol { };
    /// The compiler-served STD.STANDARD declaration (16.3) the name denotes
    /// when visibility gives exactly one non-overloadable one (a type,
    /// subtype or attribute; gate BD D3/D4); none otherwise.
    support::StandardDeclaration standard { support::StandardDeclaration::none };
    /// Compile-time name analysis resolved the name by visibility (12.3,
    /// 12.4; gate BD D3/D6'): `selected`, `overloads` and `standard` are then
    /// the complete result, empty when only STANDARD overloads or implicit
    /// operations (which have no declaration) are visible; an alias target
    /// that denotes one implicit operation holds it in `predefined_operation`
    /// (6.6.3). The name an expression writes is analyzed too once typing
    /// interprets it (12.5): `selected` is then the declaration its
    /// interpretation chose, the one element of `overloads`.
    bool analyzed { };
    /// The entity a name analysis resolved to when it is no declaration
    /// (a library, library unit, served package, label); none otherwise.
    NameEntity entity { NameEntity::none };
    /// entity library / library_unit: the logical library; library_unit
    /// and served: the unit's simple name.
    support::SymbolId entity_library { };
    support::SymbolId entity_unit { };
    /// The number of leading parts of a selected name the stored result
    /// denotes when it is an object prefix and the rest selects elements or
    /// members by its type (8.3, 8.4: `r.f`, `pt.method`), or when it is the
    /// prefix of a use clause `L.P.all` whose suffix selects every
    /// declaration of it (12.4: the stored library unit, STD.STANDARD,
    /// served package or package instance declaration `L.P` denotes); 0
    /// when the stored result denotes the whole name.
    std::uint8_t selected_parts { };
    /// The labeled or enclosing named construct the leading
    /// `construct_parts` parts of the name denote (8.3: the prefix `L` of
    /// `L.x`; the whole name of an `exit L` or a `L'PATH_NAME` prefix), set
    /// by name analysis; construct_parts 0 = the name denotes none.
    ConstructDenotation construct { };
    std::uint8_t construct_parts { };
    /// The implicitly declared operation (5.2.6, 5.3.2.4, 5.4.3, 5.5.2, 5.6,
    /// 5.7, 9.2) an analyzed subprogram alias target denotes, which has no
    /// declaration (gate BD2 K4): the one operation the alias's signature
    /// selects (6.6.3), or the predefined operation that is the actual of a
    /// formal generic subprogram the 4.9 copy aliases (6.5.6.2). Its operand
    /// and result types are the alias signature's. Set with `analyzed`, no
    /// `selected` or `overloads`; none for any other name (a call's operation
    /// is Expression::predefined_operation, a STANDARD function `standard`).
    PredefinedOperation predefined_operation { PredefinedOperation::none };
    /// entity served: the declaration of the compiler-served package the
    /// name denotes (2019 16.12: a STD.REFLECTION type, subtype, alias or
    /// TYPE_CLASS literal), which has no HIR declaration; none when the
    /// name denotes the package itself or visibility gives several.
    support::VhdlReflectionMember served_member { support::VhdlReflectionMember::none };
    /// A selected name whose leading `selected_parts` parts denote an
    /// object (8.3): for each later suffix other than `all`, in order, the
    /// position of the element it selects among the elements of the record
    /// type of the value the parts before it denote (after an implicit
    /// dereference, 8.3), as typing found it by the element's lexical
    /// identity (RecordElement::symbol). An element-name choice of a record
    /// aggregate (9.3.3.2): the one position it names. Set by typing only
    /// when every such suffix selects an element; empty otherwise. Left
    /// out of equality, like `symbol`.
    std::vector<std::uint32_t> element_positions { };
    /// With element_positions: bit i set when the i-th suffix after the
    /// object's leading parts is the reserved word `all` (8.3: the object an
    /// access value designates), so the suffixes are walked in order as an
    /// `all` or the next stored element position, never by the name's text
    /// (VHDL HIR schema 38; gate BE H6). Left out of equality.
    std::uint64_t all_suffixes { };
    /// A selected name typing read as an object (8.3): its number of parts,
    /// and how many leading parts denote the object (the rest are the
    /// suffixes above); 0 parts when typing read it otherwise. Elaboration
    /// tells a selected name from a simple one, and an expanded name of the
    /// object from an element selection, by these, never by the text
    /// (schema 38). Left out of equality.
    std::uint8_t part_count { };
    std::uint8_t object_parts { };

    /// The canonical text, or the source spelling when there is none.
    [[nodiscard]] std::string_view text() const noexcept
    {
        return canonical.empty() ? std::string_view { spelling }
                                 : std::string_view { canonical };
    }

    [[nodiscard]] bool operator==(const Name& other) const
    {
        return spelling == other.spelling && canonical == other.canonical
            && source == other.source && selected == other.selected
            && overloads == other.overloads && standard == other.standard
            && analyzed == other.analyzed && entity == other.entity
            && entity_library == other.entity_library
            && entity_unit == other.entity_unit
            && selected_parts == other.selected_parts
            && construct == other.construct
            && construct_parts == other.construct_parts
            && predefined_operation == other.predefined_operation
            && served_member == other.served_member;
    }
};

/// Compiler-owned predefined vector identities whose package declarations
/// may be absent from a compiled-HIR bundle.
enum class BuiltinTypeIdentity : std::uint8_t {
    none,
    ieee_std_logic_1164_std_logic_vector,
    ieee_std_logic_1164_std_ulogic_vector,
    std_standard_string,
    std_standard_bit_vector,
    std_standard_boolean_vector,
    std_standard_integer_vector,
    std_standard_real_vector,
    std_standard_time_vector,
};

/// The simple name of a predefined array type, or empty for none.
[[nodiscard]] constexpr std::string_view builtin_type_name(
    const BuiltinTypeIdentity identity) noexcept
{
    switch (identity) {
    case BuiltinTypeIdentity::ieee_std_logic_1164_std_logic_vector:
        return "std_logic_vector";
    case BuiltinTypeIdentity::ieee_std_logic_1164_std_ulogic_vector:
        return "std_ulogic_vector";
    case BuiltinTypeIdentity::std_standard_string: return "string";
    case BuiltinTypeIdentity::std_standard_bit_vector: return "bit_vector";
    case BuiltinTypeIdentity::std_standard_boolean_vector:
        return "boolean_vector";
    case BuiltinTypeIdentity::std_standard_integer_vector:
        return "integer_vector";
    case BuiltinTypeIdentity::std_standard_real_vector: return "real_vector";
    case BuiltinTypeIdentity::std_standard_time_vector: return "time_vector";
    case BuiltinTypeIdentity::none: break;
    }
    return { };
}

/// Whether a predefined array type is declared in STD.STANDARD.
[[nodiscard]] constexpr bool is_standard_array_builtin(
    const BuiltinTypeIdentity identity) noexcept
{
    return identity >= BuiltinTypeIdentity::std_standard_string
        && identity <= BuiltinTypeIdentity::std_standard_time_vector;
}

/// The STD.STANDARD scalar element type of an integer, boolean, time, or
/// real vector, or empty for other types.
[[nodiscard]] constexpr std::string_view builtin_vector_element_name(
    const BuiltinTypeIdentity identity) noexcept
{
    switch (identity) {
    case BuiltinTypeIdentity::std_standard_integer_vector: return "integer";
    case BuiltinTypeIdentity::std_standard_boolean_vector: return "boolean";
    case BuiltinTypeIdentity::std_standard_time_vector: return "time";
    case BuiltinTypeIdentity::std_standard_real_vector: return "real";
    default: return { };
    }
}

/// The `library.package` declaring a predefined array type, or empty.
[[nodiscard]] constexpr std::string_view builtin_type_package(
    const BuiltinTypeIdentity identity) noexcept
{
    if (is_standard_array_builtin(identity)) {
        return "std.standard";
    }
    return identity == BuiltinTypeIdentity::none ? std::string_view { }
                                                 : "ieee.std_logic_1164";
}

/// Operator overload families with compiler-owned IEEE std_logic_1164
/// provenance. User declarations continue to use Name::selected/overloads.
enum class BuiltinOperatorIdentity : std::uint8_t {
    none,
    ieee_std_logic_1164_not,
    ieee_std_logic_1164_and,
    ieee_std_logic_1164_or,
    ieee_std_logic_1164_nand,
    ieee_std_logic_1164_nor,
    ieee_std_logic_1164_xor,
    ieee_std_logic_1164_xnor,
};

/// The type (IEEE 1076-2019 5.1: a base type, never a subtype) the
/// compile-time typing of 12.5 gives an expression (gate BD D4).
/// No formal (Expression/Statement::resolved_formals).
inline constexpr std::uint32_t no_formal = 0xffffffffU;

struct TypeIdentity {
    enum class Kind : std::uint8_t {
        none,
        /// A type a design declaration declares: `declared` is the
        /// TypeDefinition of the base type (subtypes and aliases followed).
        declared,
        /// A type of the compiler-served STD.STANDARD (16.3): `standard` is
        /// its type row (BOOLEAN, INTEGER, STRING, ..., never a subtype).
        standard,
        /// The anonymous universal types (5.2.3.1, 5.2.5.1, 9.3.6).
        universal_integer,
        universal_real,
        /// A type of the compiler-served STD.REFLECTION (2019 16.12):
        /// `served` is its row (INDEX, INDEX_VECTOR, TYPE_CLASS, a mirror
        /// access or protected type; never a subtype or the alias).
        served,
        /// The anonymous formal generic type an interface object written
        /// with an unspecified type indication of a private or scalar class
        /// implies (2019 6.5.2, 5.8.2-5.8.7): `interface_object` is that
        /// port or formal parameter; each object has its own (6.4.2.1).
        /// Typing's alone: the template is typed against it, never stored
        /// on a node (elaboration types the actual).
        anonymous,
        last = anonymous,
    };
    Kind kind { Kind::none };
    TypeId declared;
    support::StandardDeclaration standard { support::StandardDeclaration::none };
    support::VhdlReflectionMember served { support::VhdlReflectionMember::none };
    DeclarationId interface_object;

    [[nodiscard]] explicit operator bool() const noexcept
    {
        return kind != Kind::none;
    }
    bool operator==(const TypeIdentity&) const = default;
};

/// What a typed expression node is (12.5, 8.x, 9.3): a `call` node of the
/// HIR is a function call, a type conversion, an indexed or sliced name or
/// an attribute name; the typing records which.
enum class Interpretation : std::uint8_t {
    none,
    object,
    function_call,
    enumeration_literal,
    operation,
    conversion,
    qualified,
    index,
    slice,
    member,
    dereference,
    attribute,
    literal,
    aggregate,
    allocator,
    null_value,
    physical_literal,
    type_mark,
    /// A PSL built-in function call (IEEE 1850-2010 5.2.3; the node's
    /// marker names it).
    psl_builtin,
    last = psl_builtin,
};

/// A type or subtype whose declaration the compiler provides (IEEE
/// 1076-2019 16.3 STD.STANDARD, 16.4 STD.TEXTIO, 16.7 IEEE.STD_LOGIC_1164,
/// 16.8.5 IEEE.NUMERIC_STD and IEEE.NUMERIC_BIT, G IEEE fixed and floating
/// point), which a type mark denotes where it is written: identified by the
/// declaration the visibility rules select (12.3, 12.4), never by the mark's
/// spelling. A package's unresolved and resolved forms of one vector type
/// share an identity. The resolution pass stamps it on each subtype
/// indication (SubtypeIndication::provided_type) where the mark is written.
enum class ProvidedType : std::uint8_t {
    none,
    boolean,
    bit,
    character,
    severity_level,
    integer,
    natural,
    positive,
    real,
    time,
    delay_length,
    file_open_kind,
    file_open_status,
    range_direction,
    string,
    bit_vector,
    boolean_vector,
    integer_vector,
    real_vector,
    time_vector,
    std_ulogic,
    std_logic,
    std_ulogic_vector,
    std_logic_vector,
    numeric_std_unsigned,
    numeric_std_signed,
    numeric_bit_unsigned,
    numeric_bit_signed,
    sfixed,
    ufixed,
    ieee_float,
    textio_line,
    textio_text,
    textio_side,
    textio_width,
    textio_line_vector,
    // Synopsys IEEE.STD_LOGIC_ARITH's UNSIGNED and SIGNED: types distinct
    // from NUMERIC_STD's of the same names.
    std_logic_arith_unsigned,
    std_logic_arith_signed,
};

/// Whether `type` is a SIGNED (or UNRESOLVED_SIGNED) of NUMERIC_STD,
/// NUMERIC_BIT or STD_LOGIC_ARITH: a two's-complement array (IEEE 1076-2019
/// 16.8.5.1).
[[nodiscard]] constexpr bool is_signed_array(const ProvidedType type) noexcept
{
    return type == ProvidedType::numeric_std_signed
        || type == ProvidedType::numeric_bit_signed
        || type == ProvidedType::std_logic_arith_signed;
}

struct RangeConstraint {
    RangeKind kind { RangeKind::discrete };
    std::optional<std::int64_t> left;
    std::optional<std::int64_t> right;
    std::optional<ExpressionId> left_expression;
    std::optional<ExpressionId> right_expression;
    bool descending { };
    bool null { };
    SourceSpanId source;
    // Direction is inherited from the referenced range (a range attribute
    // or subtype name used as a constraint). Endpoint order alone cannot
    // recover it, especially for singleton or null ranges.
    bool direction_from_bounds { };

    bool operator==(const RangeConstraint&) const = default;
};

struct AggregateAssociation {
    std::vector<ExpressionId> choices;
    std::string choice_spelling;
    ExpressionId value;
    SourceSpanId source;
    // A synthesized choice; the spelling is empty then.
    support::ExpressionMarker choice_marker { support::ExpressionMarker::none };
    /// In a group of the individual associations of a block's record port
    /// (marker vhdl_formal_subelements, IEEE 1076-2019 6.5.7.1), the
    /// position among the record type's elements of the element the
    /// formal part `f.e` selects: the choice's simple name resolved by the
    /// formal's record type at analysis (8.3, 15.4), never by visibility;
    /// a nested group's choices by its element's record type. Unset
    /// elsewhere and when the choice selects no element (gate BD2 K3).
    std::optional<std::uint32_t> record_element;

    /// A positional element association has no choices.
    [[nodiscard]] bool positional() const noexcept
    {
        return choices.empty() && choice_spelling.empty()
            && choice_marker == support::ExpressionMarker::none;
    }
};

struct AliasSignature;

/// One pathname element of an external name (IEEE 1076-2008 8.7): the
/// canonical identifier of a design entity instance, block or generate
/// statement label, or of the object; a for-generate label's index is an
/// integer literal or an operand of the path node (a globally static
/// expression, evaluated at elaboration).
struct ExternalPathElement {
    std::string name;
    std::optional<std::int64_t> literal_index;
    std::optional<std::uint32_t> operand_index;
};

/// The pathname of an external name, recorded by analysis on the path node
/// of a vhdl_external call (gate BE H6): absolute (from the root) or
/// relative (from the innermost enclosing design entity or block), the
/// number of `^.` levels it goes up, and its elements, the object last.
/// Elaboration walks the occurrences by these and never reads the text.
struct ExternalPathname {
    bool absolute { };
    std::uint32_t up_levels { };
    std::vector<ExternalPathElement> elements;
};

struct Expression {
    ExpressionId id;
    ScopeId scope;
    ExpressionKind kind { ExpressionKind::invalid };
    std::string text;
    SourceSpanId source;
    OriginId origin;
    std::optional<Name> referenced_name;
    std::vector<ExpressionId> operands;
    std::vector<std::string> argument_names;
    /// The interned formal designator of each argument_names entry (an
    /// invalid symbol for a positional argument), set with the other
    /// symbols by intern_names (gate BD2 E1: named associations are matched
    /// by symbol, 15.4, never by text).
    std::vector<support::SymbolId> argument_symbols;
    std::vector<AggregateAssociation> associations;
    // A range (kind binary) or slice node: the direction it was written
    // with, decided once from the reserved word when the HIR is built
    // (gate BD F121c). `text` keeps the word for display only.
    WrittenRangeDirection range_direction { WrittenRangeDirection::none };
    // An operator node (kind unary or binary, not a range): the operator
    // symbol it was written with (IEEE 1076-2019 9.2), assigned once by the
    // parser and copied by the HIR builders like range_direction (gate BD2
    // E7.0); none on every other node. It is the lexical identity: the
    // designator overload resolution looks up (12.3, 12.5). What applies,
    // a predefined operation or a declared function, is typing's result
    // (applied_operator). `text` keeps the symbol for display only.
    support::VhdlOperator operator_symbol { support::VhdlOperator::none };
    std::string nominal_type;
    // `nominal_type` names a predefined type the tool supplies (frontend
    // Type::builtin_nominal).
    bool builtin_nominal { };
    std::optional<std::string> decoded_string;
    // An operator symbol written as a function call (`"not"(s)`).
    bool operator_symbol_call { };
    // The kind of a synthesized node (a dereference, a record member, a
    // physical literal's unit) and its payload (frontend
    // Expression::marker); `none` and empty on a source node.
    support::ExpressionMarker marker { support::ExpressionMarker::none };
    std::string marker_argument;
    // An external name (marker vhdl_external, IEEE 1076-2008 8.7): the
    // static width and value domain (frontend::ValueDomain) of its declared
    // subtype; width 0 when the subtype has no static width.
    std::uint32_t external_width { };
    std::uint8_t external_domain { };
    // The path node of an external name (8.7): its pathname as components.
    std::optional<ExternalPathname> external_pathname;
    // VHDL-2019 unspecified interface types are inferred from associated
    // typed actuals. These identities are populated only when exactly one
    // callable profile yields one consistent type per implicit formal.
    std::vector<std::string> inferred_type_identities;
    bool unspecified_type_inference_unique { };
    // A user-defined attribute name `x'a` (IEEE 1076-2019 8.6, 7.2) whose
    // value typing gave it: the node is the qualified expression of the
    // attribute declaration's type mark (6.7, 9.3.5), as analysis resolved
    // it where the attribute is declared, whose operand is a copy of the
    // value of the attribute specification that decorates the named entity
    // the prefix denotes (7.2).
    bool user_attribute_value { };
    // The signature after the prefix of an attribute name (8.6), on the
    // attribute name node `x [t return r]'a`: it selects one of the
    // overloaded subprograms or enumeration literals the prefix names.
    support::RareOptional<AliasSignature> attribute_signature;
    ResidualDependencies dependencies;
    bool folded { };
    BuiltinOperatorIdentity builtin_operator {
        BuiltinOperatorIdentity::none
    };
    // The declaration the design's context-typed resolution pass selected
    // for a function call, enumeration literal or parameterless call (IEEE
    // 1076-2008 12.5); unset when the pass could not decide.
    std::optional<DeclarationId> resolved_declaration;
    // The pass found a character literal that fits more than one overload
    // (12.5); no type is recorded for it.
    bool ambiguous_literal { };
    // The function call this literal replaced when normalization folded a
    // static call (IEEE 1076-2019 9.4); the folded literal stays the value
    // that simulation uses, and only the VHPI static model reads the call
    // (19.8, funcCall). The node is shared by every copy of the expression and
    // its operand ids index the same expression table.
    std::shared_ptr<const Expression> unfolded_call;
    // The declaration a name or call denoted when normalization folded it
    // into this literal (its Name::selected, else resolved_declaration):
    // the unit still depends on the unit declaring it (IEEE 1076-2019
    // 13.5), and the linker derives that reference from it (a folded
    // `work.i.k` keeps its dependency on package instance `i`). Unset on
    // every node normalization did not fold from such a name.
    std::optional<DeclarationId> folded_from;
    // The type mark of a qualified expression `T'(...)` (IEEE 1076-2019
    // 9.3.5) or of the subtype indication of an external name (8.7), as
    // written, with `selected` the type or subtype declaration it denotes
    // where the design retains one; set when analysis resolves it (12.3,
    // 12.4). A subtype declaration keeps its own constraint.
    support::RareOptional<Name> qualified_type_mark;
    // The provided type (STANDARD, TEXTIO, STD_LOGIC_1164, NUMERIC_*, ...)
    // a name expression denotes when the design keeps no declaration for it,
    // e.g. the prefix TIME of TIME'VALUE; set by analysis through
    // visibility (12.3, 12.4), never from the spelling.
    std::optional<ProvidedType> denoted_provided_type;
    // Compile-time typing (gate BD D4, IEEE 1076-2019 9.3, 12.5): the
    // expression's type, what the node is, the STANDARD function, literal or
    // unit it denotes (no vhdl::Declaration exists for one), the implicitly
    // declared operation it applies, its predefined attribute, and for a
    // call the formal each operand is associated with: its position in the
    // callee's formal list (CallableProfile::formals, or the STANDARD
    // function's parameters), parallel to `operands`, no_formal for an
    // operand associated with none; empty for an operation.
    TypeIdentity type;
    Interpretation interpretation { Interpretation::none };
    support::StandardDeclaration resolved_standard {
        support::StandardDeclaration::none
    };
    /// A boolean_literal node: the literal of STD.STANDARD's BOOLEAN it
    /// denotes (5.2.2.1, 16.3: FALSE, TRUE), decided by typing from the
    /// identifier's identity (12.3, 12.4; an identifier that denotes a
    /// declaration makes the node a name of it instead), or by the pass
    /// that made the node (a folded constant, the condition the parser
    /// supplies, marker vhdl_implicit_true). Readers take the value from
    /// here, never from `text` (display only). Unset on any other node.
    std::optional<bool> boolean_value;
    PredefinedOperation predefined_operation { PredefinedOperation::none };
    std::optional<PredefinedAttribute> predefined_attribute;
    std::vector<std::uint32_t> resolved_formals;
    /// The method of a compiler-served STD.REFLECTION protected type (2019
    /// 16.12, 5.6.2) a function call or name interprets as (typing, 12.5):
    /// its row of support::vhdl_reflection_methods, which has no
    /// declaration. The receiver is referenced_name->selected (the mirror
    /// object, selected_parts > 0). Unset for any other node.
    std::optional<std::uint16_t> served_method;
    /// With served_method: the methods called without actuals between the
    /// receiver and it (`m.get_subtype_mirror.get_type_class`, 8.3, 9.3.4),
    /// the first in bits 0 to 15, each as its row + 1; 0 for none.
    std::uint64_t served_receiver_methods { };
    /// The implicit dereferences typing decided for this node (IEEE
    /// 1076-2019 8.1: a prefix of an access type is appropriate for the
    /// designated type; 8.3, 8.4, 8.5, 16.2): bit 0, the prefix of this
    /// indexed name, slice name, selected element (marker vhdl_member),
    /// attribute name or method call, its operand 0 or the object its own
    /// name denotes, is an access value whose designated object is used;
    /// bit i (1 to 63), in the node's own selected name, the value denoted
    /// by its parts before part i is. Explicit `.all` sets none. 0 for
    /// any other node.
    std::uint64_t implicit_dereferences { };
};

/// Whether an expression names a part of an object (`r.f`): its name's
/// `selected` is then the object, not what the name denotes (8.3).
[[nodiscard]] inline bool names_part_of_object(const Expression& expression)
{
    return expression.referenced_name
        && expression.referenced_name->selected_parts != 0U;
}
/// The declaration an expression that is a name denotes as a whole.
[[nodiscard]] inline std::optional<DeclarationId> whole_declaration_named(
    const Expression& expression)
{
    return expression.kind == ExpressionKind::name && expression.referenced_name
            && !names_part_of_object(expression)
        ? expression.referenced_name->selected
        : std::nullopt;
}

// Whether the node is a slice (8.5): one written with a range, or the indexed
// form `a(b'range)` that typing read as one.
[[nodiscard]] inline bool is_slice(const Expression& expression) noexcept
{
    return expression.kind == ExpressionKind::slice
        || (expression.kind == ExpressionKind::index
            && expression.interpretation == Interpretation::slice
            && expression.operands.size() == 2U);
}

struct DelayValue {
    std::uint64_t magnitude { };
    std::uint64_t divisor { 1 };
    std::string unit;
    std::optional<ExpressionId> expression;
    SourceSpanId source;
};

struct Delay {
    DelayValue primary;
    std::optional<DelayValue> minimum;
    std::optional<DelayValue> typical;
    std::optional<DelayValue> maximum;
    std::vector<Delay> additional;
};

struct DisconnectionSpecification {
    DisconnectionSelection selection {
        DisconnectionSelection::explicit_names
    };
    std::vector<Name> signals;
    Name type_mark;
    Delay delay;
    SourceSpanId source;
    OriginId origin;
};

struct WaveformElement {
    ExpressionId value;
    std::optional<Delay> delay;
    bool disconnect { };
    SourceSpanId source;
};

struct Sensitivity {
    std::string signal;
    std::optional<ExpressionId> expression;
    SourceSpanId source;
    /// A direct signal entry without an expression: its simple name as name
    /// analysis resolves it (10.2, 11.3; gate BD D6').
    std::optional<Name> name;
};

struct ProcedureAssociation {
    std::optional<Name> formal;
    ExpressionId actual;
    SourceSpanId source;
    /// The function name or type mark F of a formal part
    /// `F(formal_designator)` (6.5.7.1), decided by the typing of the call:
    /// an analyzed Name whose `selected` is the conversion function or type
    /// (or `standard`, a STANDARD type mark). Absent for a plain formal.
    std::optional<Name> conversion;
};

struct CaseAlternative {
    std::vector<ExpressionId> choices;
    std::vector<StatementId> statements;
    bool is_default { };
    SourceSpanId source;
};

/// The control of a PSL sampling statement (StatementKind::psl_sample, gate
/// BD2 F-K-V123; IEEE 1850-2010 5.3, 6.1.1.1, 6.2.1.5.1): the statement
/// runs its one child statement, `wait until clock;` (or the condition of an
/// asynchronous abort), forever, and each time it returns evaluates its
/// procedure_arguments, `leaf_count` leaves (the maximal HDL Booleans of the
/// group's directives, conditions, 1076-2019 9.2.9) then the group's report
/// Strings (1850 5.1.5), and hands them to the monitors of sampling group
/// `group` of its unit, the first leaf at position `leaf_base`. A
/// `check_only` statement (Unit::psl_checks) is analyzed and typed, never
/// lowered: `leaf_count` conditions, then names each of which denotes
/// something, of the PSL declarations no directive uses (1076-2019 12, 13).
struct PslSampleControl {
    std::uint32_t group { };
    std::uint32_t leaf_base { };
    std::uint32_t leaf_count { };
    bool asynchronous { };
    bool check_only { };
};

struct Statement {
    StatementId id;
    ScopeId scope;
    StatementKind kind { StatementKind::null_statement };
    std::string label;
    SourceSpanId source;
    OriginId origin;
    std::optional<ExpressionId> target;
    std::optional<ExpressionId> value;
    std::optional<ExpressionId> condition;
    std::vector<Sensitivity> sensitivities;
    Name procedure;
    std::vector<ProcedureAssociation> procedure_arguments;
    std::string loop_variable;
    std::string loop_label;
    std::string loop_control_label;
    std::optional<ExpressionId> loop_initial;
    std::optional<ExpressionId> loop_limit;
    /// The type mark of a for loop's discrete range written as a subtype
    /// indication `T range L to R` (10.10, 5.3.2.2): a name typing reads as
    /// the type mark the loop parameter's type is; none for a range
    /// `L to R` and an attribute range (gate BD2 K3, schema 30).
    std::optional<ExpressionId> loop_range_type;
    bool loop_descending { };
    std::optional<Delay> delay;
    std::optional<DelayMechanism> delay_mechanism;
    support::RareOptional<Delay> rejection_limit;
    bool force_driving_value { };
    bool postponed { };
    bool conditional_assignment { };
    // The if statement of an `elsif` branch, nested in the else part of the
    // statement it continues; an `else if` does not have it.
    bool elsif_branch { };
    bool selected_assignment { };
    bool matching_case { };
    bool guarded_assignment { };
    std::optional<ExpressionId> guard;
    support::RareOptional<Delay> disconnection_delay;
    std::vector<WaveformElement> waveform;
    bool unaffected { };
    std::optional<ExpressionId> report;
    std::optional<ExpressionId> severity;
    std::vector<StatementId> statements;
    std::vector<StatementId> else_statements;
    std::vector<CaseAlternative> alternatives;
    std::vector<DeclarationId> declarations;
    std::optional<ScopeId> nested_scope;
    // The procedure the design's context-typed resolution pass selected for
    // a procedure call (IEEE 1076-2008 12.5); unset when it could not.
    std::optional<DeclarationId> resolved_procedure;
    // The formal of resolved_procedure each procedure_arguments element is
    // associated with: its position in the procedure's formal list
    // (gate BD D4, 4.2.2.1, 6.5.7.1; no_formal for none). Positions, not
    // declarations, so a callee in another library unit needs no anchor.
    std::vector<std::uint32_t> resolved_formals;
    /// The implicitly declared operation a procedure call names when the
    /// 12.5 pick has no declaration (5.5.2 file operations, 5.4.3
    /// DEALLOCATE; gate BD2 E1), with the base type of its first operand
    /// (the file or access type); none when resolved_procedure is set.
    PredefinedOperation predefined_operation { PredefinedOperation::none };
    TypeIdentity predefined_operation_type;
    /// The loop statement an exit or next statement completes or continues
    /// (10.11, 10.12: the loop its label names, else the innermost
    /// enclosing loop), set by name analysis.
    std::optional<StatementId> loop_target;
    /// StatementKind::psl_sample (schema 35).
    std::optional<PslSampleControl> psl_sample;
};

struct Process {
    ProcessId id;
    ScopeId scope;
    std::string name;
    bool postponed { };
    SourceSpanId source;
    OriginId origin;
    std::vector<DeclarationId> declarations;
    std::vector<Sensitivity> sensitivities;
    std::vector<StatementId> statements;
    /// A process PSL analysis made (a sampling process, gate BD2
    /// F-K-V123): no process of the source, so no VHPI object (schema 35).
    bool synthesized { };
};

// An element constraint (IEEE 1076-2008 5.3.2.1, 5.3.3.1): the path walks
// array elements ("") and record elements (simple names) from the subtype.
struct ElementConstraint {
    /// One step per selection (5.3.2.2, 5.3.3): "" the element subtype of
    /// an array, otherwise a record element's identifier in its lexical
    /// form (15.4.3: a basic identifier folded, an extended one exactly as
    /// written), compared by step_names_element / same_element_step.
    std::vector<std::string> path;
    std::vector<RangeConstraint> constraints;

    bool operator==(const ElementConstraint&) const = default;
};

struct SubtypeIndication {
    TypeReference type_mark;
    /// The type mark as written (6.3: a simple or expanded name; for
    /// T'BASE / O'SUBTYPE the prefix), resolved by visibility at analysis
    /// (12.3, 12.4); absent for an unspecified interface type and for a
    /// subtype the front end made up.
    std::optional<Name> written_type_mark;
    ValueDomain domain { ValueDomain::unknown };
    std::optional<std::uint64_t> executable_width;
    Name resolution_function;
    /// The element level the resolution function resolves (6.3): 0 for
    /// `f T`, 1 for an element resolution `(f) T`, 2 for `((f)) T`; the
    /// name's spelling keeps the parentheses for display only (VHDL HIR
    /// schema 38; gate BE H6).
    std::uint8_t resolution_depth { };
    std::optional<PredefinedAttribute> predefined_attribute;
    std::optional<ExpressionId> predefined_attribute_dimension;
    /// The object O of an `O'SUBTYPE` whose subtype is a formal generic type
    /// (IEEE 1076-2019 16.2.2: the fully constrained subtype of O): a 4.4 /
    /// 4.9 copy maps the type to the actual's subtype, whose open index
    /// ranges are then O'RANGE(d) of the copy's O. Analysis clears it once
    /// it added them (VHDL HIR schema 39; gate BE R5).
    support::RareOptional<Name> object_subtype_prefix;
    std::vector<RangeConstraint> constraints;
    bool signed_value { };
    bool unconstrained { };
    std::uint8_t integer_storage_width { };
    UnspecifiedTypeClass unspecified_class {
        UnspecifiedTypeClass::none
    };
    /// The parts of an array, access or file interface type (IEEE
    /// 1076-2019 6.5.3, 5.8.8-5.8.10), in order: the index subtypes of an
    /// array, then its element subtype; the designated subtype of an
    /// access type; the element subtype of a file type. A named part has
    /// its written type mark (analyzed like any, 12.3); an anonymous part
    /// (`type is private`) has its class and, in a generic clause, a mark
    /// selecting its interface_type_part declaration.
    std::vector<SubtypeIndication> unspecified_components;
    std::size_t unspecified_array_index_count { };
    std::string unspecified_inference_identity;
    BuiltinTypeIdentity builtin_type { BuiltinTypeIdentity::none };
    std::vector<ElementConstraint> element_constraints;
    /// The compiler-provided type the type mark denotes where the
    /// indication is written, stamped by the resolution pass.
    ProvidedType provided_type { ProvidedType::none };

    bool operator==(const SubtypeIndication&) const = default;

    /// Whether any part of the subtype is still an unspecified generic
    /// (anonymous type) placeholder.
    [[nodiscard]] bool has_unspecified_parts() const noexcept
    {
        return unspecified_class != UnspecifiedTypeClass::none
            || !unspecified_components.empty()
            || unspecified_array_index_count != 0U
            || !unspecified_inference_identity.empty();
    }
};

// The signature of a subprogram alias (IEEE 1076-2008 4.5.3, 6.6.3): the
// type marks that select the aliased overloads.
struct AliasSignature {
    std::vector<SubtypeIndication> parameters;
    std::optional<SubtypeIndication> result;
};

/// The index ranges among `constraints`, by dimension.
[[nodiscard]] std::vector<const RangeConstraint*> index_ranges(
    std::span<const RangeConstraint> constraints);

/// `array` with its index range left open.
[[nodiscard]] SubtypeIndication without_index_range(SubtypeIndication array);

/// `array` with `rank` index ranges that are not known.
[[nodiscard]] SubtypeIndication with_unknown_index_ranges(
    SubtypeIndication array, std::size_t rank);

// Applies `owner`'s element constraints addressed to `step` ("" for its
// array element, a record element's identifier in its lexical form
// otherwise: record_element_identifier, 15.4.3) to `element`, the element's
// declared subtype.  Deeper constraints move onto the element. Steps are
// compared by lexical identity (same_element_step).
[[nodiscard]] SubtypeIndication constrained_element_subtype(
    const SubtypeIndication& owner,
    std::string_view step,
    SubtypeIndication element);

struct RecordElement;
// The subtype of record element `element` of an object of subtype `owner`:
// constrained_element_subtype(owner, record_element_identifier(element),
// element.subtype).
[[nodiscard]] SubtypeIndication constrained_element_subtype(
    const SubtypeIndication& owner,
    const RecordElement& element);

// Whether a subprogram designator is an operator symbol (IEEE 1076-2008
// 4.2.1, 9.2), with or without its string-literal quotes.
[[nodiscard]] bool operator_designator(std::string_view name);

// Whether `expression` is an attribute name (IEEE 1076-2019 16.2) in the
// front end's form: a call node whose text, and name, is the attribute
// designator written with its tick (`'designator`; operand 0 the prefix).
// The designator is no name resolved by visibility (12.3): no declaration
// has it, so it is never looked up (gate BD2 K3).
[[nodiscard]] inline bool attribute_name_node(const Expression& expression) noexcept
{
    return expression.kind == ExpressionKind::call && !expression.text.empty()
        && expression.text.front() == '\'';
}

/// Whether a node is the reserved word OPEN written as an actual (6.5.7.1)
/// in a subprogram call's parameter association list or in the
/// subelement associations of one formal: the parser makes it a name node
/// that is not a name (frontend Expression::vhdl_not_a_name), so it carries
/// no referenced name and no marker. A port or generic map's OPEN is
/// AssociationKind::open instead.
[[nodiscard]] inline bool open_actual(const Expression& expression) noexcept
{
    return expression.kind == ExpressionKind::name
        && !expression.referenced_name
        && expression.marker == support::ExpressionMarker::none;
}

struct RecordElement {
    std::string name;
    SubtypeIndication subtype;
    SourceSpanId source;
    /// The lexical identity of the element's identifier (15.4: a basic
    /// identifier case-folded, an extended one exact), set by the front
    /// end. Every reader finds an element by it (RecordElementIndex,
    /// step_names_element) or by the position typing stored
    /// (Name::element_positions); `name` is the decoded identifier, for
    /// display only: element f and element \F\ decode alike.
    support::SymbolId symbol { };
};

struct ArrayDimension {
    Name index_subtype;
    std::optional<RangeConstraint> constraint;
    bool unconstrained { };
    // A discrete range without an index subtype name (5.3.2.2): the index
    // type is the type of the range; index_subtype is the front end's
    // INTEGER placeholder.
    bool implied_index_subtype { };
    SourceSpanId source;
};

struct EnumerationLiteral {
    DeclarationId declaration;
    std::string spelling;
    std::uint32_t ordinal { };
    SourceSpanId source;
};

struct PhysicalUnit {
    DeclarationId declaration;
    std::string name;
    std::optional<ExpressionId> scale;
    std::optional<std::int64_t> scale_factor;
    SourceSpanId source;
};

struct TypeDefinition {
    TypeId id;
    DeclarationId declaration;
    TypeForm form { TypeForm::unresolved };
    std::string name;
    SubtypeIndication base;
    std::vector<EnumerationLiteral> enumeration_literals;
    std::vector<ArrayDimension> array_dimensions;
    std::optional<SubtypeIndication> element_subtype;
    std::vector<RecordElement> record_elements;
    std::optional<SubtypeIndication> designated_subtype;
    std::uint32_t maximum_objects {
        std::numeric_limits<std::uint32_t>::max()
    };
    bool deallocate_releases_storage { true };
    bool reclaim_when_unreachable { };
    // `type T is range L to R`: an integer or floating type declaration kept
    // as a subtype of its predefined base (IEEE 1076-2019 5.2.3.1, 5.2.5.1).
    bool scalar_type { };
    // With scalar_type: a floating type definition (5.2.5.1; else an
    // integer type definition, 5.2.3.1). The class of the declared type.
    bool floating_type { };
    // The implicit range record type of a scalar type or subtype (IEEE
    // 1076-2019 5.3.3.2), which the front end declares for `R'RECORD`: an
    // object of it is a range expression (5.2.1) where a discrete range
    // names it (VHDL HIR schema 39; gate BE R5).
    bool range_record { };
    std::vector<DeclarationId> protected_members;
    std::vector<PhysicalUnit> physical_units;
    std::vector<PredefinedAttribute> attributes;
    std::optional<RangeConstraint> scalar_range;
    SourceSpanId source;
    OriginId origin;
};

// ---- record elements by lexical identity (IEEE 1076-2019 15.4.3) ---------
// A record element, a record-constraint path step (ElementConstraint::path,
// 5.3.3) and a mode view element name (6.5.2) are identified by the
// lexical identity of their identifier: a basic identifier folded, an
// extended one exactly as written, backslashes included (support::
// vhdl_symbol). Path steps and mode view element names are stored in that
// lexical form; element f and element \F\ are different elements.

/// The lexical form of `element`'s identifier (a basic identifier folded,
/// an extended one exactly as written): the step text a compiler-made
/// element-constraint path or member expression uses for it, never the
/// decoded RecordElement::name.
[[nodiscard]] std::string_view record_element_identifier(const RecordElement& element);

/// Whether the stored path step or element name `step` (lexical form)
/// names `element` (15.4.3).
[[nodiscard]] bool step_names_element(std::string_view step, const RecordElement& element);

/// Whether two stored path steps (lexical form) name the same element;
/// "" (an array element step, 5.3.2.2) only names "".
[[nodiscard]] bool same_element_step(std::string_view left, std::string_view right);

/// The positions of the elements of record types by lexical identity
/// (RecordElement::symbol): one table per record type, built on its first
/// use, so a lookup is O(1). Keyed by TypeDefinition::id within one design;
/// not thread-safe.
class RecordElementIndex {
public:
    /// The position of the element `element` among `record`'s elements;
    /// none when `record` is no record type or has no such element.
    [[nodiscard]] std::optional<std::uint32_t> position(
        const TypeDefinition& record, support::SymbolId element) const;
    /// The element `element` of `record`, or nullptr.
    [[nodiscard]] const RecordElement* find(
        const TypeDefinition& record, support::SymbolId element) const;
    /// The element a stored path step or written element simple name
    /// (lexical form, 15.4) names, or nullptr.
    [[nodiscard]] const RecordElement* find(
        const TypeDefinition& record, std::string_view step) const;

private:
    mutable std::unordered_map<std::uint32_t,
        std::unordered_map<std::uint32_t, std::uint32_t>> positions_;
};

struct Association {
    std::optional<Name> formal;
    AssociationKind kind { AssociationKind::expression };
    std::optional<ExpressionId> expression;
    std::optional<SubtypeIndication> type;
    SourceSpanId source;
    /// In the port map of an instance, a block or a binding indication, a
    /// formal part `f(s)` whose `f` is not a port of the target converts the
    /// port `s` (IEEE 1076-2019 6.5.7.1): the parser kept the association
    /// as the individual-association group of a formal `f` (`expression`,
    /// with the ports in its choices and the actuals in its elements), and
    /// name analysis, which knows the target's ports, marks it and binds
    /// the choices to the ports. The port keeps its own signal, and
    /// elaboration drives each actual with the conversion (VHDL HIR schema
    /// 40: instances and blocks too; no implicit signal or statement).
    bool formal_conversion { };
    /// One call `f(s)` per element of such a group, built with the group so
    /// the conversion has an expression to lower; empty when the group's
    /// choices are not simple names.
    std::vector<ExpressionId> formal_conversion_calls;
    /// The function name or type mark F of a formal part
    /// `F(formal_designator)` (6.5.7.1) as decided by analysis: an analyzed
    /// Name (selected = the function or type declaration, or `standard`).
    std::optional<Name> conversion { };
};

struct Instance {
    InstanceId id;
    ScopeId scope;
    Name target;
    std::string name;
    // The label as written when it is not `name`, else empty (15.4): the
    // path element of 'PATH_NAME / 'INSTANCE_NAME (16.2.5; gate BE H6).
    std::string spelling {};
    std::vector<Association> generic_map;
    std::vector<Association> port_map;
    bool component { };
    bool configuration { };
    SourceSpanId source;
    OriginId origin;
    /// The entity declaration a direct `entity lib.name[(arch)]`
    /// instantiation names (IEEE 1076-2019 11.7.1): the unit the linker's
    /// entity reference of this instance resolved to. Elaboration and the
    /// VHPI library model use it as the one binding instead of resolving the
    /// name again. Empty for a component or configuration instantiation and
    /// where the entity is not part of the design.
    std::optional<UnitId> linked_entity;
};

struct CallableProfile {
    bool function { };
    bool pure { };
    bool defined { };
    // Decorated with the FOREIGN attribute of STD.STANDARD (IEEE 1076-2019
    // 7.2, 16.3, 20.2.4), as typing decided at analysis: a declaration an
    // attribute specification of FOREIGN decorates, and the body completing
    // such a declaration (4.10). Its body is never executed (14.4.1,
    // 20.4.2).
    bool foreign { };
    // The value of that specification when it is a string literal (the
    // binding of 20.2.4: "VHPI library model" or "VHPIDIRECT ...").
    support::RareOptional<std::string> foreign_value;
    std::optional<Name> default_callable;
    bool default_box { };
    std::optional<SubtypeIndication> return_type;
    std::optional<DeclarationId> return_identifier;
    std::vector<DeclarationId> formals;
    // The lexical elements of the specification (IEEE 1076-2019 4.10; a
    // generic subprogram's generic clause first), separated by '\x1f',
    // basic identifiers folded (15.4); empty when unknown.
    std::string specification_lexemes;
};

struct ComponentProfile {
    std::vector<DeclarationId> generics;
    std::vector<DeclarationId> ports;
    std::optional<std::string> end_name;
    std::string owner_library;
    std::string owner_name;
    std::string scope_path;
};

struct PackageProfile {
    Name template_name;
    std::vector<Association> generic_map;
    bool generic_map_box { };
};

struct AttributeProfile {
    bool specification { };
    /// A specification's attribute designator, denoting the attribute
    /// declaration visible at the specification (7.2; gate BD D6').
    std::optional<Name> designator;
    std::optional<SubtypeIndication> subtype;
    // The entity designators of a specification; empty for `all` and
    // `others`, which name_list records (IEEE 1076-2019 7.2).
    std::vector<Name> entity_names;
    // The signature of each entity designator (7.2, 4.5.3), parallel to
    // entity_names; none for a designator written without one.
    std::vector<std::optional<AliasSignature>> entity_signatures;
    std::string entity_class;
    std::optional<ExpressionId> value;
    support::VhdlEntityClass entity_class_kind { support::VhdlEntityClass::none };
    support::VhdlEntityNameList name_list {
        support::VhdlEntityNameList::designators };
};

struct GroupProfile {
    bool template_declaration { };
    std::optional<Name> template_name;
    std::vector<Name> entries;
};

enum class ModeViewElementForm : std::uint8_t {
    direction,
    record_view,
    array_view,
};

enum class ModeViewCompositionState : std::uint8_t {
    uncomposed,
    complete,
    invalid,
    recursive,
};

struct ModeViewElement {
    // The record element designator (IEEE 1076-2019 6.5.2): a simple name
    // of an element of the view's record subtype, resolved by that type,
    // not by visibility. Its spelling is the identifier's lexical form
    // (15.4.3: a basic identifier folded, an extended one as written), so
    // its symbol is the element's lexical identity (RecordElement::symbol).
    Name element;
    // The position in TypeDefinition::record_elements of the view's record
    // type of the element the designator denotes, decided by name analysis
    // (resolve_mode_view_designators; gate BD2 K3); none when it denotes
    // no element of that type. Readers index by it, never by the
    // designator's spelling; a packed record layout keeps the same order.
    std::optional<std::uint32_t> record_element;
    ModeViewElementForm form { ModeViewElementForm::direction };
    Direction direction { Direction::unknown };
    std::optional<Name> referenced_view;
    std::optional<SubtypeIndication> subtype;
    std::vector<ModeViewElement> elements;
};

struct ModeViewProfile {
    SubtypeIndication record_subtype;
    std::vector<ModeViewElement> elements;
    std::optional<Name> converse_of;
    ModeViewCompositionState composition {
        ModeViewCompositionState::uncomposed
    };
};

struct ModeViewInterfaceProfile {
    ModeViewElementForm form { ModeViewElementForm::record_view };
    Name view;
    bool explicit_subtype { };
    std::vector<ModeViewElement> elements;
    ModeViewCompositionState composition {
        ModeViewCompositionState::uncomposed
    };
    // The indication names V'CONVERSE (IEEE 1076-2019 6.5.2, 16.2.6).
    bool converse { };
};

struct Declaration {
    DeclarationId id;
    ScopeId scope;
    DeclarationForm form { DeclarationForm::constant };
    std::string name;
    SourceSpanId source;
    OriginId origin;
    std::optional<TypeId> declared_type;
    std::optional<ValueId> declared_value;
    std::optional<SubtypeIndication> subtype;
    support::RareOptional<SubtypeIndication> default_type;
    std::optional<ExpressionId> initializer;
    std::optional<ExpressionId> file_open_kind;
    ObjectClass object_class { ObjectClass::constant };
    Direction direction { Direction::unknown };
    // A port of mode linkage (its direction is inout).
    bool linkage { };
    bool shared { };
    bool local { };
    // Present for an alias declaration. Protected method aliases are untyped,
    // so the target is retained independently from the optional subtype.
    support::RareOptional<Name> alias_target;
    // Present for an alias of a subprogram.
    // Only subprogram aliases carry one (IEEE 1076-2008 6.6.3); out of
    // line, it keeps every other declaration small.
    support::RareOptional<AliasSignature> alias_signature;
    std::optional<ScopeId> nested_scope;
    // The kind-specific profiles are boxed (support::RareOptional, one
    // pointer when absent): each kind of declaration has at most one, and
    // inline they made every declaration record 6.7 KB (REPLAN R6 S5).
    support::RareOptional<CallableProfile> callable;
    support::RareOptional<ComponentProfile> component;
    support::RareOptional<PackageProfile> package;
    support::RareOptional<AttributeProfile> attribute;
    support::RareOptional<GroupProfile> group;
    support::RareOptional<ModeViewProfile> mode_view;
    support::RareOptional<ModeViewInterfaceProfile> interface_view;
    bool deferred { };
    // A package constant (deferred or full): the lexical elements of its
    // subtype indication, compared with the other declaration's by the
    // conformance rules (IEEE 1076-2019 4.8, 4.10). Absent elsewhere.
    support::RareOptional<std::string> subtype_lexemes;
    std::optional<DeclarationId> completion;
    std::optional<SourceSpanId> completion_source;
    // A full type declaration that completes an incomplete type declaration
    // (IEEE 1076-2019 5.4.2): the incomplete declaration's source, from which
    // the type is visible (12.3).
    std::optional<SourceSpanId> incomplete_source;
    // A declaration of a generic-mapped package copy (4.9): the declaration
    // of the uninstantiated package (or of its body) it was copied from; its
    // meaning is that of this template declaration (gate BD2 E3).
    std::optional<DeclarationId> instance_origin;
    std::vector<DeclarationId> children;
    std::vector<StatementId> statements;
    // A guarded signal's kind: 1 for bus, 2 for register (6.4.2.3).
    std::uint8_t guarded_kind { };
    // The identifier as written at the declaration (IEEE 1076-2019 15.4,
    // 19.4.3 vhpiCaseNameP): an extended identifier with its backslashes,
    // or a basic identifier in its declared letter case. Empty when the
    // source spelling is already `name`.
    std::string spelling;
    /// The native implementation of a declaration of a compiler-served
    /// standard package (vhdl_native_intrinsics(): id - 1 indexes the
    /// table), stamped when the standard library artifact is built; 0 for
    /// every other declaration.
    std::uint32_t native_intrinsic { };
};

struct OverloadSet {
    ScopeId scope;
    std::string canonical_name;
    std::vector<DeclarationId> declarations;
};

struct ContextItem {
    ContextKind kind { ContextKind::library_clause };
    std::vector<Name> selected_names;
    SourceSpanId source;
};

struct BindingIndication {
    BindingKind kind { BindingKind::entity };
    Name entity;
    std::string architecture;
    Name configuration;
    std::vector<Association> generic_map;
    std::vector<Association> port_map;
    SourceSpanId source;
};

struct ComponentConfiguration;

struct BlockConfiguration {
    Name block;
    std::optional<ExpressionId> generate_index;
    std::vector<ComponentConfiguration> components;
    std::vector<BlockConfiguration> blocks;
    SourceSpanId source;
};

struct ComponentConfiguration {
    InstanceSelection selection { InstanceSelection::labels };
    std::vector<std::string> labels;
    Name component;
    BindingIndication binding;
    // A nested block configuration applies to the entity aspect selected by
    // this component configuration (IEEE 1076-2008 3.4.3).
    std::optional<BlockConfiguration> block_configuration;
    SourceSpanId source;
};

struct GenerateRegion {
    DeclarationId declaration;
    ScopeId scope;
    GenerateKind kind { GenerateKind::conditional };
    std::string label;
    /// The alternative label written for this region's alternative of an
    /// if or case generate statement (the then part of an if or elsif
    /// region, an else part, a case alternative; IEEE 1076-2008 11.8),
    /// decoded; empty when none is written. A block configuration's
    /// generate specification names it (3.4.2).
    std::string alternative_label;
    std::string iterator;
    /// The generate parameter's declaration (11.8) of an iterative region.
    std::optional<DeclarationId> parameter;
    std::optional<ExpressionId> initial;
    std::optional<ExpressionId> condition;
    std::optional<ExpressionId> iteration;
    std::vector<Association> generic_map;
    std::vector<Association> port_map;
    std::vector<DeclarationId> declarations;
    std::vector<DisconnectionSpecification> disconnection_specifications;
    std::vector<InstanceId> instances;
    std::vector<ProcessId> processes;
    std::vector<StatementId> concurrent_statements;
    std::vector<GenerateRegion> nested;
    /// The region of a conditional generate's else part (11.8), nested in
    /// the region it continues (gate BD2 E1: found by this mark, not by the
    /// `label.else` / alternative label spelling).
    bool else_branch { };
    struct Choice {
        ExpressionId left;
        std::optional<ExpressionId> right;
        bool descending { };
        SourceSpanId source;
    };
    struct Alternative {
        ScopeId scope;
        std::string label;
        std::vector<Choice> choices;
        bool is_default { };
        SourceSpanId source;
    };
    std::vector<Alternative> alternatives;
    SourceSpanId source;
    OriginId origin;
    ResidualDependencies dependencies;
};

struct PslFormal {
    std::string name;
    std::vector<std::string> profile_tokens;
    PslExpressionClass expression_class { PslExpressionClass::invalid };
    SourceSpanId source;
};

struct PslStaticRange {
    std::optional<std::uint64_t> minimum;
    std::optional<std::uint64_t> maximum;
    std::string minimum_formal;
    std::string maximum_formal;
    bool unbounded { };
    SourceSpanId source;
};

struct PslClock {
    std::vector<std::string> expression_tokens;
    std::string canonical_identity;
    bool explicit_override { };
    bool unknown_is_no_edge { true };
    SourceSpanId source;
};

struct PslTemporalOperator {
    PslTemporalOperatorKind kind {
        PslTemporalOperatorKind::sequence_concatenation
    };
    std::vector<std::string> left_tokens;
    std::vector<std::string> right_tokens;
    std::optional<PslStaticRange> range;
    SourceSpanId source;
};

struct PslReference {
    std::string name;
    PslExpressionClass expression_class { PslExpressionClass::invalid };
    SourceSpanId source;
};

struct PslAnalyzedExpression {
    PslExpressionClass expression_class { PslExpressionClass::invalid };
    std::vector<std::string> expression_tokens;
    std::vector<PslTemporalOperator> temporal_operators;
    std::vector<PslReference> references;
    std::optional<PslClock> clock;
    PslUnknownPolicy unknown_policy { PslUnknownPolicy::false_value };
    SourceSpanId source;
};

struct PslDeclaration {
    PslDeclarationKind kind { PslDeclarationKind::boolean };
    std::string name;
    std::vector<PslFormal> formals;
    std::vector<std::string> body_tokens;
    std::optional<PslAnalyzedExpression> analyzed_expression;
    bool comment_embedded { };
    SourceSpanId source;
};

/// One token of a directive's executable property (gate BD2 F-K-V123): a
/// PSL operator or delimiter (`text`), or a leaf, a maximal HDL Boolean
/// (IEEE 1850-2010 5.1.2) its sampling statement evaluates: `leaf` is the
/// position among the leaves of the directive's sampling group.
struct PslStructureToken {
    std::string text;
    std::optional<std::uint32_t> leaf;
};

struct PslDirective {
    PslDirectiveKind kind { PslDirectiveKind::assert_directive };
    std::string label;
    std::vector<std::string> property_tokens;
    std::optional<PslAnalyzedExpression> analyzed_property;
    bool comment_embedded { };
    SourceSpanId source;
    /// The executable form (schema 35): the property as operators and
    /// leaves, the unit's sampling group whose psl_sample statements
    /// evaluate them (none: the directive does not execute), and the
    /// position of its report String (IEEE 1850-2010 7.1.1) among the
    /// group's Strings.
    std::vector<PslStructureToken> structure;
    std::optional<std::uint32_t> group;
    std::optional<std::uint32_t> report;
};

struct PslVerificationUnit {
    PslVerificationUnitKind kind { PslVerificationUnitKind::unit };
    std::vector<std::string> target_tokens;
    bool comment_embedded { };
};

/// The unit a verification unit is bound to (IEEE 1850-2010 7.2): an entity
/// (`vunit v (e)`, architecture empty) or an entity and architecture
/// (`vunit v (e(a))`) of the verification unit's library, as written.
struct PslBindingTarget {
    std::string entity;
    std::string architecture;
};

/// The binding of `unit` from its target tokens; none for a target of any
/// other form (a design module instance, which the parser reports).
[[nodiscard]] inline std::optional<PslBindingTarget> psl_binding_target(
    const PslVerificationUnit& unit)
{
    const auto& tokens = unit.target_tokens;
    if (tokens.size() == 1U && !tokens[0].empty() && tokens[0] != "(") {
        return PslBindingTarget { tokens[0], { } };
    }
    if (tokens.size() == 4U && tokens[1] == "(" && tokens[3] == ")") {
        return PslBindingTarget { tokens[0], tokens[2] };
    }
    return std::nullopt;
}

struct PredefinedEnvironment {
    std::string identity;
    std::string working_library;
    std::vector<std::string> implicit_libraries;
    std::vector<std::string> implicit_packages;
    std::vector<std::string> declarations;
    std::vector<std::string> operator_profiles;
    std::vector<std::string> time_units;
    std::string default_time_unit;
    std::vector<std::string> attributes;
};

/// Return the compiler-owned STD.STANDARD identity for an exact visible name
/// when the selected language profile exposes that declaration. Unqualified
/// names require implicit STD.STANDARD visibility; qualified names accept
/// only the exact STANDARD or STD.STANDARD package path. Callers must first
/// rule out a visible source declaration or an ambiguous lookup.
[[nodiscard]] inline BuiltinTypeIdentity
standard_array_builtin_type_identity(
    const std::string_view spelling,
    const PredefinedEnvironment& environment) noexcept
{
    constexpr auto standard_profile =
        std::string_view { "ieee-1076-standard:" };
    if (!environment.identity.starts_with(standard_profile)
        || spelling.empty() || spelling.find('@') != std::string_view::npos) {
        return BuiltinTypeIdentity::none;
    }
    const auto same_identifier = [](const std::string_view left,
                                    const std::string_view right) {
        return support::equal_ignoring_ascii_case(left, right);
    };
    const auto listed = [&](const std::span<const std::string> names,
                            const std::string_view name) {
        for (const auto& candidate : names) {
            if (same_identifier(candidate, name)) {
                return true;
            }
        }
        return false;
    };
    auto simple = spelling;
    const auto separator = spelling.find_last_of(".:");
    if (separator != std::string_view::npos) {
        const auto qualifier = spelling.substr(0U, separator);
        if (!same_identifier(qualifier, "standard")
            && !same_identifier(qualifier, "std.standard")
            && !same_identifier(qualifier, "std:standard")) {
            return BuiltinTypeIdentity::none;
        }
        simple = spelling.substr(separator + 1U);
    } else if (!listed(environment.implicit_packages, "std.standard.all")) {
        return BuiltinTypeIdentity::none;
    }
    if (same_identifier(simple, "string")
        && listed(environment.declarations, "string")) {
        return BuiltinTypeIdentity::std_standard_string;
    }
    if (same_identifier(simple, "bit_vector")
        && listed(environment.declarations, "bit_vector")) {
        return BuiltinTypeIdentity::std_standard_bit_vector;
    }
    if (same_identifier(simple, "boolean_vector")
        && listed(environment.declarations, "boolean_vector")) {
        return BuiltinTypeIdentity::std_standard_boolean_vector;
    }
    if (same_identifier(simple, "integer_vector")
        && listed(environment.declarations, "integer_vector")) {
        return BuiltinTypeIdentity::std_standard_integer_vector;
    }
    if (same_identifier(simple, "real_vector")
        && listed(environment.declarations, "real_vector")) {
        return BuiltinTypeIdentity::std_standard_real_vector;
    }
    if (same_identifier(simple, "time_vector")
        && listed(environment.declarations, "time_vector")) {
        return BuiltinTypeIdentity::std_standard_time_vector;
    }
    return BuiltinTypeIdentity::none;
}

/// Which table of the target unit's items an anchor indexes; `scopes` is
/// the unit's scopes in preorder from the unit's own scope (children in
/// table order, CompiledDesign::scope_children).
enum class AnchorSpace : std::uint8_t { declarations, types, scopes };

/// A reference from an analyzed unit into another library unit (owner
/// 11-19): the unit named as 13.1/13.2 name it (logical library, primary
/// unit, secondary unit for an architecture or package body), checked by
/// the digest of the unit it was analyzed against, and the ordinal of the
/// target in that unit's items (CompiledVhdlUnitItems). Links rebind it by
/// position; nothing inside the unit is found by name.
struct DeclarationAnchor {
    std::string library;
    std::string primary;
    bool extended_primary { };
    std::string secondary;
    bool extended_secondary { };
    UnitKind kind { UnitKind::entity };
    AnchorSpace space { AnchorSpace::declarations };
    std::uint32_t ordinal { };
    std::string target_digest;
    bool operator==(const DeclarationAnchor&) const = default;
};

/// The field of an item of the owning unit an anchor fills.
enum class AnchoredSlot : std::uint8_t {
    expression_resolved_declaration,
    expression_qualified_mark_selected,
    statement_resolved_procedure,
    /// The written type mark's selected declaration of a subtype indication
    /// of a declaration (6.3); item = the declaration's ordinal, part =
    /// which one (subtype_part, return_part, alias_result_part, then alias
    /// signature parameter i at alias_parameter_part + i; attribute_part;
    /// entity_signature_indication_part).
    declaration_subtype_mark_selected,
    /// The written type mark's selected declaration of a subtype indication
    /// of a type definition; item = the type's ordinal, part = which one
    /// (vhdl::type_indication_part).
    type_subtype_mark_selected,
    /// The index subtype name of an array type's dimension `part` (5.3.2.1);
    /// item = the type's ordinal.
    type_index_subtype_selected,
    /// Expression::type.declared (the 12.5 typing, gate BD D4).
    expression_type_declared,
    /// The selected declaration of an analyzed Expression::referenced_name
    /// (12.3, gate BD D6'); part 0.
    expression_name_selected,
    /// Overload `part` (its position in Name::overloads) of an analyzed
    /// Expression::referenced_name.
    expression_name_overload,
    /// The selected declaration of an analyzed Statement::procedure.
    statement_procedure_selected,
    /// Overload `part` of an analyzed Statement::procedure.
    statement_procedure_overload,
    /// The selected signal of analyzed Sensitivity::name `part` of a
    /// statement's sensitivity list (10.2).
    statement_sensitivity_selected,
    /// The same of a process's sensitivity list (11.3); item = the
    /// process's ordinal.
    process_sensitivity_selected,
    /// The attribute declaration an analyzed attribute specification's
    /// AttributeProfile::designator selects (7.2).
    declaration_attribute_designator_selected,
    /// The interface declaration the analyzed formal of generic map
    /// association `part` of an instance selects (6.5.7); item = the
    /// instance's ordinal.
    instance_generic_formal_selected,
    /// The same of port map association `part`.
    instance_port_formal_selected,
    /// The selected declaration of an analyzed alias target
    /// (Declaration::alias_target, 6.6); item = the declaration's ordinal,
    /// part 0 (gate BD2 E1).
    declaration_alias_target_selected,
    /// Overload `part` (its position in Name::overloads) of an analyzed
    /// alias target.
    declaration_alias_target_overload,
    /// The conversion function or type of the formal part of procedure
    /// call association `part` (ProcedureAssociation::conversion).
    statement_procedure_conversion_selected,
    /// The same of generic map association `part` of an instance
    /// (Association::conversion).
    instance_generic_conversion_selected,
    /// The same of port map association `part`.
    instance_port_conversion_selected,
    /// The template declaration a generic-mapped package copy declaration
    /// was made from (Declaration::instance_origin, 4.9; gate BD2 E3).
    declaration_instance_origin,
    /// The selected function of the analyzed resolution function name
    /// (SubtypeIndication::resolution_function, 6.3) of a declaration's
    /// subtype indication (subtype_part); part 0.
    declaration_resolution_selected,
    /// Overload `part` (its position in Name::overloads) of that name.
    declaration_resolution_overload,
    /// The same of a type definition's subtype indication; part = which one
    /// (vhdl::type_indication_part).
    type_resolution_selected,
    /// Overload of that name; part = resolution_overload_part(indication
    /// part, overload position).
    type_resolution_overload,
    /// A declaration's nested region in another unit (AnchorSpace::scopes):
    /// the actual instance's region a formal package copy denotes (6.5.5).
    declaration_nested_scope,
    /// A declaration's model type in another unit (a formal package copy's
    /// generic type keeps its template's interface type, 6.5.5/6.5.3).
    declaration_declared_type,
    /// The model type a declaration's subtype indication part denotes
    /// (SubtypeIndication::type_mark.target, 6.3) in another unit; part as
    /// declaration_subtype_mark_selected. Stored as decided, never inferred
    /// from the written mark (a loop parameter's representation mark is not
    /// its written type, 10.10).
    declaration_subtype_mark_target,
    /// The same of a type definition's subtype indication; part as
    /// type_subtype_mark_selected.
    type_subtype_mark_target,
    /// The formal generic of the bound entity the analyzed formal of
    /// generic map association `entry` of the binding indication of the
    /// unit's component configuration `ordinal` selects (7.3.2.2, 12.3 m);
    /// item 0 (the unit itself), part = binding_part(ordinal, entry), the
    /// component configurations numbered as
    /// for_each_component_configuration visits them.
    binding_generic_formal_selected,
    /// The same of port map association `entry` (12.3 n).
    binding_port_formal_selected,
    /// The conversion function of the formal part `f(s)` of port map
    /// association `entry` (Association::conversion, 6.5.7.1); part as
    /// binding_port_formal_selected.
    binding_port_conversion_selected,
    /// The component declaration the analyzed component name of the unit's
    /// component configuration `part` selects (3.4.3, 7.3.1); item 0.
    configuration_component_selected,
    /// The selected declaration of an analyzed use clause name of the
    /// unit's context (Unit::context; IEEE 1076-2019 12.4): the declaration
    /// a clause `L.P.X` names, or the package instance declaration the
    /// prefix of a clause `L.P.all` denotes; item 0, part =
    /// context_part(item position, name position).
    context_name_selected,
    /// Overload `o` of that name; part = context_part(item, name, o).
    context_name_overload,
    /// The component declaration the analyzed component name of an
    /// instantiation selects (Instance::target; IEEE 1076-2019 11.7.1,
    /// 12.3, 12.4); item = the instance's ordinal, part 0.
    instance_target_selected,
    /// Overload `part` (its position in Name::overloads) of that name.
    instance_target_overload,
    /// Expression::folded_from: the declaration a name or call denoted
    /// before normalization folded it into a literal; the unit still depends
    /// on its package (IEEE 1076-2019 13.5), so a reloaded object keeps it
    /// (step A0: it was dropped at projection and never restored).
    expression_folded_from,
    last = expression_folded_from,
};

/// The part of a context_name_* slot: the context item's position in
/// Unit::context (high 12 bits), the name's position in its selected_names
/// (10 bits) and, for an overload, its position in Name::overloads (low 10
/// bits). A name past these limits is not anchored (it stays unanalyzed
/// once projected).
inline constexpr std::uint32_t context_item_limit = 0xFFFU;
inline constexpr std::uint32_t context_name_limit = 0x3FFU;
inline constexpr std::uint32_t context_overload_limit = 0x3FFU;
[[nodiscard]] constexpr std::uint32_t context_part(const std::uint32_t item,
    const std::uint32_t name, const std::uint32_t overload = 0U) noexcept
{
    return (item << 20U) | (name << 10U) | overload;
}
[[nodiscard]] constexpr std::uint32_t context_part_item(const std::uint32_t part) noexcept
{
    return part >> 20U;
}
[[nodiscard]] constexpr std::uint32_t context_part_name(const std::uint32_t part) noexcept
{
    return (part >> 10U) & context_name_limit;
}
[[nodiscard]] constexpr std::uint32_t context_part_overload(const std::uint32_t part) noexcept
{
    return part & context_overload_limit;
}

/// The part of a binding_*_selected slot: the component configuration's
/// ordinal (high 16 bits) and the association's position in its map.
inline constexpr std::uint32_t binding_part_limit = 0xFFFFU;
[[nodiscard]] constexpr std::uint32_t binding_part(
    const std::uint32_t ordinal, const std::uint32_t entry) noexcept
{
    return (ordinal << 16U) | entry;
}
[[nodiscard]] constexpr std::uint32_t binding_part_ordinal(const std::uint32_t part) noexcept
{
    return part >> 16U;
}
[[nodiscard]] constexpr std::uint32_t binding_part_entry(const std::uint32_t part) noexcept
{
    return part & 0xFFFFU;
}

/// The subtype indications of a type definition an anchored
/// type_subtype_mark_selected names: base (a subtype or alias), element,
/// designated, then record element i at record_element_part + i.
inline constexpr std::uint32_t base_indication_part = 0U;
inline constexpr std::uint32_t element_indication_part = 1U;
inline constexpr std::uint32_t designated_indication_part = 2U;
inline constexpr std::uint32_t record_element_part = 3U;
/// The part of a type_resolution_overload slot: the type definition's
/// subtype indication (low 16 bits: overload position).
[[nodiscard]] constexpr std::uint32_t resolution_overload_part(
    const std::uint32_t indication, const std::uint32_t overload) noexcept
{
    return (indication << 16U) | overload;
}
[[nodiscard]] constexpr std::uint32_t resolution_overload_indication(
    const std::uint32_t part) noexcept
{
    return part >> 16U;
}
[[nodiscard]] constexpr std::uint32_t resolution_overload_position(
    const std::uint32_t part) noexcept
{
    return part & 0xFFFFU;
}
inline constexpr std::uint32_t subtype_part = 0U;
inline constexpr std::uint32_t return_part = 1U;
inline constexpr std::uint32_t alias_result_part = 2U;
inline constexpr std::uint32_t alias_parameter_part = 3U;
/// The subtype indication of an attribute declaration (7.2); above every
/// alias signature parameter part.
inline constexpr std::uint32_t attribute_part = 0xFFFFFFFFU;
/// Part i (preorder, interface_part) of the declaration's subtype
/// indication's interface type parts (6.5.3), at subtype_component_part +
/// i; above every alias signature parameter part, below attribute_part.
inline constexpr std::uint32_t subtype_component_part = 0x40000000U;
/// The type mark of entry `entry` of the signature of entity designator
/// `designator` of an attribute specification (7.2,
/// AttributeProfile::entity_signatures): parameter i at entry i, the
/// result at entity_signature_result; above every interface type part,
/// below attribute_part. A designator at or past the limit is not anchored.
inline constexpr std::uint32_t entity_signature_part = 0x80000000U;
inline constexpr std::uint32_t entity_signature_result = 0xFFFU;
inline constexpr std::uint32_t entity_signature_designator_limit = 0x7FFFFU;
[[nodiscard]] constexpr std::uint32_t entity_signature_indication_part(
    const std::uint32_t designator, const std::uint32_t entry) noexcept
{
    return entity_signature_part | (designator << 12U) | entry;
}

/// The interface type part (IEEE 1076-2019 6.5.3) of `owner` at preorder
/// position `index` (a part, then its own parts); null past the last.
[[nodiscard]] inline const SubtypeIndication* interface_part(
    const SubtypeIndication& owner, std::uint32_t index) noexcept
{
    const auto walk = [](const auto& self, const SubtypeIndication& from,
                          std::uint32_t& remaining) -> const SubtypeIndication* {
        for (const auto& part : from.unspecified_components) {
            if (remaining == 0U) {
                return &part;
            }
            --remaining;
            if (const auto* const found = self(self, part, remaining)) {
                return found;
            }
        }
        return nullptr;
    };
    return walk(walk, owner, index);
}
[[nodiscard]] inline SubtypeIndication* interface_part(
    SubtypeIndication& owner, const std::uint32_t index) noexcept
{
    return const_cast<SubtypeIndication*>(
        interface_part(std::as_const(owner), index));
}

/// Slot `slot` of the owning unit's item `item` (its ordinal in the unit's
/// items), resolved again at every link instead of kept: its target is in
/// a compiler-served standard package or in no library unit.
struct RecomputedSlot {
    AnchoredSlot slot { AnchoredSlot::expression_resolved_declaration };
    std::uint32_t item { };
    /// The slot's part (a sensitivity entry), as AnchoredReference::part.
    std::uint32_t part { };
    bool operator==(const RecomputedSlot&) const = default;
};

/// Slot `slot` of the owning unit's item `item` (its ordinal in the unit's
/// items) takes the declaration anchors[anchor] denotes.
struct AnchoredReference {
    AnchoredSlot slot { AnchoredSlot::expression_resolved_declaration };
    std::uint32_t item { };
    std::uint32_t anchor { };
    /// Which field of the item (type_subtype_mark_selected,
    /// type_index_subtype_selected); 0 otherwise.
    std::uint32_t part { };
    bool operator==(const AnchoredReference&) const = default;
};

struct Unit {
    UnitId id;
    ScopeId scope;
    UnitKind kind { UnitKind::entity };
    std::string library;
    std::string name;
    bool extended_name { };
    std::string primary_name;
    bool extended_primary_name { };
    SourceSpanId source;
    OriginId origin;
    std::vector<ContextItem> context;
    std::optional<PslVerificationUnit> psl_verification_unit;
    std::vector<PslDeclaration> psl_declarations;
    std::vector<PslDirective> psl_directives;
    /// The check-only PSL sampling statements of the unit (PslSampleControl
    /// ::check_only): analyzed and typed in the unit's scope, never lowered.
    std::vector<StatementId> psl_checks;
    std::vector<DeclarationId> declarations;
    std::vector<DisconnectionSpecification> disconnection_specifications;
    std::vector<ProcessId> processes;
    std::vector<InstanceId> instances;
    std::vector<StatementId> concurrent_statements;
    std::vector<GenerateRegion> generates;
    std::vector<ComponentConfiguration> component_configurations;
    std::optional<BlockConfiguration> configuration;
    std::vector<std::string> source_dependencies;
    std::string compilation_unit_identity;
    std::string standard;
    std::string compatibility_profile;
    PredefinedEnvironment predefined_environment;
    std::string standard_package_revision;
    /// The value of the FOREIGN attribute (STD.STANDARD, 16.3) an attribute
    /// specification in an architecture's declarative part decorates the
    /// architecture with (7.2, 20.2.4), as typing decided at analysis; none
    /// when no specification decorates it or its value is no string
    /// literal.
    support::RareOptional<std::string> foreign_value;
    /// How a compiler-served unit was made (none for user units).
    support::VhdlStandardPackageForm standard_package_form { };
    std::vector<std::string> standard_package_declarations;
    std::vector<std::string> standard_package_operator_profiles;
    // A design-unit package instantiation `package X is new G generic map
    // (...)` (4.9): the uninstantiated package and the generic map; the
    // unit's scope holds the generic-mapped copy compile-time analysis makes
    // (gate BD2 E3).
    std::optional<PackageProfile> package_instance;
    // False when parsing retained a recovery node for syntax unavailable in
    // this unit's selected VHDL revision. Such HIR is inspectable and
    // serializable, but elaboration must not make it executable.
    bool profile_compatible { true };
    // Set when compile-time analysis resolved this unit
    // (stamp_vhdl_analysis): its stored references are authoritative, and
    // links keep them instead of resolving the unit again.
    bool analyzed { };
    // This unit's references into other library units, rebound at link.
    std::vector<DeclarationAnchor> anchors;
    std::vector<AnchoredReference> anchored;
    // Its slots that every link resolves again (RecomputedSlot).
    std::vector<RecomputedSlot> recomputed;
};

/// Visits the component configurations of `unit` in preorder with their
/// ordinal: its configuration specifications, then those of its
/// configuration declaration's block configuration (a component
/// configuration before the items of its own block configuration, 3.4.3;
/// a block configuration's components before its nested blocks, 3.4.2).
/// The numbering of the anchored binding slots.
template <typename UnitType, typename Visit>
void for_each_component_configuration(UnitType& unit, const Visit& visit)
{
    std::uint32_t ordinal { };
    const auto block = [&](const auto& self, auto& configuration) -> void {
        for (auto& item : configuration.components) {
            visit(ordinal++, item);
            if (item.block_configuration) {
                self(self, *item.block_configuration);
            }
        }
        for (auto& nested : configuration.blocks) {
            self(self, nested);
        }
    };
    for (auto& item : unit.component_configurations) {
        visit(ordinal++, item);
        if (item.block_configuration) {
            block(block, *item.block_configuration);
        }
    }
    if (unit.configuration) {
        block(block, *unit.configuration);
    }
}

/// Whether an aggregate has element associations that are all positional.
// A constant-class `in` interface object, whose value a call cannot
// change (IEEE 1076-2008 6.5.2).
[[nodiscard]] constexpr bool is_constant_input(
    const Declaration& declaration) noexcept
{
    return declaration.object_class == ObjectClass::constant
        && declaration.direction == Direction::input;
}

// A subprogram formal declared as a constant-class `in` port.
[[nodiscard]] constexpr bool is_constant_input_port(
    const Declaration& declaration) noexcept
{
    return declaration.form == DeclarationForm::port
        && is_constant_input(declaration);
}

// A signal, variable, constant, generic constant or port: a value object
// named directly by a simple name (IEEE 1076-2008 6.4.2).
[[nodiscard]] constexpr bool is_value_object_form(
    const DeclarationForm form) noexcept
{
    return form == DeclarationForm::signal
        || form == DeclarationForm::variable
        || form == DeclarationForm::constant
        || form == DeclarationForm::generic_constant
        || form == DeclarationForm::port;
}

// An interface type: a generic type or an anonymous part of a classified
// one (IEEE 1076-2019 6.5.3).
[[nodiscard]] constexpr bool is_interface_type(
    const DeclarationForm form) noexcept
{
    return form == DeclarationForm::generic_type
        || form == DeclarationForm::interface_type_part;
}

// A generic constant, type, function, procedure or package: an interface
// declaration of a generic clause (IEEE 1076-2008 6.5.6.2).
[[nodiscard]] constexpr bool is_generic_formal(
    const DeclarationForm form) noexcept
{
    return form == DeclarationForm::generic_constant
        || form == DeclarationForm::generic_type
        || form == DeclarationForm::generic_function
        || form == DeclarationForm::generic_procedure
        || form == DeclarationForm::generic_package;
}

/// Whether the port `formal` of a block statement, associated by an
/// association of kind `association` with an actual of kind `actual`,
/// denotes the part of a signal its actual names (IEEE 1076-2008 6.5.6.3,
/// 6.5.7.1, 11.2): an output or buffer port associated with an element
/// (index name) or a slice of a signal drives that part through its own
/// drivers, as an alias of the part would (6.6.2). Analysis rewrites the
/// names of such a port to its actual (complete_part_alias_names) and
/// elaboration declares the port as an alias of it; both decide by this
/// one rule.
[[nodiscard]] constexpr bool block_port_denotes_actual_part(
    const Declaration& formal, const AssociationKind association,
    const ExpressionKind actual) noexcept
{
    return formal.form == DeclarationForm::port
        && (formal.direction == Direction::output
            || formal.direction == Direction::buffer)
        && association == AssociationKind::expression
        && (actual == ExpressionKind::slice
            || actual == ExpressionKind::index);
}

[[nodiscard]] inline bool positional_aggregate(
    const Expression& aggregate) noexcept
{
    return !aggregate.associations.empty()
        && std::ranges::all_of(aggregate.associations,
            &AggregateAssociation::positional);
}

/// Whether `expression` has the predefined nominal type `name` the tool
/// supplies (a plain lower-case name such as "time" or "integer").
[[nodiscard]] inline bool is_builtin_nominal(
    const Expression& expression, const std::string_view name) noexcept
{
    return expression.builtin_nominal && expression.nominal_type == name;
}

/// Whether `unit` is a unit of the VHDL package `library.name` (basic
/// identifiers): the declaration or its body.
/// Whether an attribute designator is 'LEFT, 'RIGHT, 'LOW or 'HIGH.
[[nodiscard]] constexpr bool is_scalar_bound_attribute(
    const std::string_view attribute) noexcept
{
    return attribute == "'left" || attribute == "'right"
        || attribute == "'low" || attribute == "'high";
}

[[nodiscard]] inline bool is_package(const Unit* unit,
    const std::string_view library, const std::string_view name) noexcept
{
    return unit != nullptr && unit->kind == UnitKind::package
        && support::equal_ignoring_ascii_case(unit->library, library)
        && support::equal_ignoring_ascii_case(unit->name, name);
}

/// Whether a use-clause selected name of `part_count` parts starts with a
/// library: a three-part name always does; the first of two parts does when
/// it is WORK, STD, or a library named by one of the unit's library clauses
/// (IEEE 1076-2019 12.4).
[[nodiscard]] inline bool use_name_has_library_prefix(const Unit& unit,
    const std::size_t part_count, const std::string_view first)
{
    if (part_count >= 3U) {
        return true;
    }
    if (part_count != 2U) {
        return false;
    }
    if (support::same_vhdl_identifier(first, "work")
        || support::same_vhdl_identifier(first, "std")) {
        return true;
    }
    for (const auto& item : unit.context) {
        if (item.kind != ContextKind::library_clause) {
            continue;
        }
        for (const auto& name : item.selected_names) {
            if (support::same_vhdl_identifier(
                    name.canonical.empty() ? name.spelling : name.canonical,
                    first)) {
                return true;
            }
        }
    }
    return false;
}

/// Whether `spelling` (possibly an \extended\ identifier) names this unit.
[[nodiscard]] inline bool unit_name_matches(
    const Unit& unit, const std::string_view spelling)
{
    return support::vhdl_name_matches_spelling(
        unit.name, unit.extended_name, spelling);
}

/// Owning VHDL semantic HIR. It contains no frontend nodes, pointers, or
/// string views; every cross-record relationship uses a shared semantic ID.
/// The owning collections of a VHDL HIR, for per-collection revisions.
enum class HirTable : std::uint8_t {
    units,
    declarations,
    types,
    overload_sets,
    expressions,
    statements,
    processes,
    instances,
    count_,
};

class Hir final {
public:
    /// The revision at which mutable access to collection `table` was last
    /// requested (0 = never): lookup acceleration derived from some
    /// collections only stays valid while those are untouched (gate BD2 E1,
    /// V8: an analysis writing expressions keeps the declaration indexes).
    [[nodiscard]] std::uint64_t revision(const HirTable table) const noexcept
    {
        return table_revisions_[static_cast<std::size_t>(table)];
    }

    /// Changes whenever mutable access to an owning collection is requested.
    /// Consumers may use this to invalidate non-owning lookup acceleration;
    /// the revision is intentionally not part of the serialized HIR schema.
    [[nodiscard]] std::uint64_t revision() const noexcept
    {
        return revision_;
    }

    /// Advanced by a writer that changes, in place, a field the lookup
    /// indexes are keyed by: a record id, name, scope, form/kind, a unit's
    /// library/context/generate regions, or the order of a table
    /// (relocation, a test forging a duplicate id). The indexes are then
    /// built again (gate BD2 E1: they stay current across other in-place
    /// writes and never search). Appending records, replacing a table, or
    /// writing other fields (analysis results) needs no call. Also keyed
    /// (CompiledDesign H6-H11): a declaration's children, initializer,
    /// nested_scope, declared_type, native_intrinsic; a unit's primary_name/standard; a type's
    /// declaration, designated subtype mark selection; a loop statement's
    /// bounds; an instance's generic_map expressions; an external-name
    /// call's kind/marker/operands.
    /// FSIM_VERIFY_LOOKUP_INDEXES=1 aborts on a missing call.
    [[nodiscard]] std::uint64_t structure_generation() const noexcept
    {
        return structure_generation_;
    }
    void note_structure_changed() noexcept { ++structure_generation_; }

    /// Continue the revision of `source` (the HIR this one is projected
    /// from), so a projection never repeats a revision `source` had.
    void continue_revision_of(const Hir& source) noexcept
    {
        revision_ = source.revision_;
    }

    [[nodiscard]] const std::vector<Unit>& units() const noexcept { return units_; }
    [[nodiscard]] const std::vector<Declaration>& declarations() const noexcept { return declarations_; }
    [[nodiscard]] const std::vector<TypeDefinition>& types() const noexcept { return types_; }
    /// The declaration or type with `id`, or nullptr.
    [[nodiscard]] const Declaration* find_declaration(
        DeclarationId id) const noexcept;
    [[nodiscard]] const TypeDefinition* find_type(TypeId id) const noexcept;
    /// The expression, statement, process or instance with `id`, or nullptr
    /// (indexed; gate BD2 E1 H8).
    [[nodiscard]] const Expression* find_expression(
        ExpressionId id) const noexcept;
    [[nodiscard]] const Statement* find_statement(
        StatementId id) const noexcept;
    [[nodiscard]] const Process* find_process(ProcessId id) const noexcept;
    [[nodiscard]] const Instance* find_instance(InstanceId id) const noexcept;
    [[nodiscard]] const std::vector<OverloadSet>& overload_sets() const noexcept { return overload_sets_; }
    [[nodiscard]] const std::vector<Expression>& expressions() const noexcept { return expressions_; }
    [[nodiscard]] const std::vector<Statement>& statements() const noexcept { return statements_; }
    [[nodiscard]] const std::vector<Process>& processes() const noexcept { return processes_; }
    [[nodiscard]] const std::vector<Instance>& instances() const noexcept { return instances_; }

    std::vector<Unit>& mutable_units() noexcept;
    std::vector<Declaration>& mutable_declarations() noexcept;
    std::vector<TypeDefinition>& mutable_types() noexcept;
    std::vector<OverloadSet>& mutable_overload_sets() noexcept;
    std::vector<Expression>& mutable_expressions() noexcept;
    std::vector<Statement>& mutable_statements() noexcept;
    std::vector<Process>& mutable_processes() noexcept;
    std::vector<Instance>& mutable_instances() noexcept;

private:
    void note_mutation(HirTable table) noexcept;

    std::vector<Unit> units_;
    std::vector<Declaration> declarations_;
    std::vector<TypeDefinition> types_;
    std::vector<OverloadSet> overload_sets_;
    std::vector<Expression> expressions_;
    std::vector<Statement> statements_;
    std::vector<Process> processes_;
    std::vector<Instance> instances_;
    std::uint64_t revision_ { };
    std::uint64_t structure_generation_ { };
    std::array<std::uint64_t, static_cast<std::size_t>(HirTable::count_)>
        table_revisions_ { };
    // Id positions of the declaration and type tables (no lookup scans).
    RecordIdIndex<Declaration> declaration_ids_;
    RecordIdIndex<TypeDefinition> type_ids_;
    RecordIdIndex<Expression> expression_ids_;
    RecordIdIndex<Statement> statement_ids_;
    RecordIdIndex<Process> process_ids_;
    RecordIdIndex<Instance> instance_ids_;
};

/// The fields of a standard direct binding (IEEE 1076-2019 20.2.4.3).
struct ForeignDirectBinding {
    /// The object library path with its escapes resolved, or "null" when
    /// the object library specifier is null (the tool finds the library).
    std::string library;
    /// The elaboration function of an architecture binding; empty when the
    /// elaboration specifier is null, and for a subprogram binding.
    std::string elaboration;
    /// The execution function name as written; "null" for a subprogram
    /// binding names the subprogram designator instead, which the caller
    /// resolves.
    std::string execution;
};

/// Parse the value of a 'FOREIGN attribute as a standard direct binding:
/// `VHPIDIRECT library elaboration execution` for an architecture, or
/// `VHPIDIRECT library execution` for a subprogram (IEEE 1076-2019
/// 20.2.4.3). The fields are separated by SPACE or NBSP characters; in the
/// object library path "\ " is a space and "\\" a backslash. Returns
/// nullopt for any other value.
[[nodiscard]] std::optional<ForeignDirectBinding> foreign_direct_binding(
    std::string_view value, bool architecture);

/// How an architecture's 'FOREIGN attribute binds it to a VHPI program
/// (IEEE 1076-2019 20.2.4).
struct ForeignArchitectureBinding {
    /// The attribute value, as written.
    std::string value;
    /// A standard indirect binding names the registered model
    /// ("VHPI library model", 20.2.4.2); a standard direct binding names
    /// entry points instead ("VHPIDIRECT ...", 20.2.4.3): its library is
    /// the object library path ("null" for a null specifier), its model the
    /// simple name of the architecture body, and `elaboration` and
    /// `execution` the entry points (`elaboration` is empty for none).
    bool direct { };
    std::string library;
    std::string model;
    std::string elaboration;
    std::string execution;
};

/// Make the VHDL units of a design that mixes standards of one package
/// family share one STD/IEEE environment. The compiler-supplied packages
/// (units with a standard package revision) are restamped with
/// `newest_standard` and the predefined environment of the units analyzed
/// as that standard; they come from one source text, so only the stamp
/// differs. When `newest_standard` is "2019" every 32-bit INTEGER-family
/// subtype of the design becomes 64 bits wide, so the design has the one
/// INTEGER of IEEE 1076-2019 5.2.3.1; a user subtype that spells exactly
/// the 32-bit range of INTEGER, NATURAL or POSITIVE as its base is widened
/// with it. User units keep their own standard stamp.
void unify_mixed_standards(Hir& hir, std::string_view newest_standard);

/// The 'FOREIGN binding of an architecture in one of the forms 20.2.4
/// allows, or nullopt when the architecture is not decorated with it.
[[nodiscard]] std::optional<ForeignArchitectureBinding>
foreign_architecture_binding(const Unit& architecture);

/// The independently serialized top-level collections whose relationships
/// cannot be validated by checking individual ID ranges alone.
struct TopLevelHirView {
    std::span<const Declaration> declarations;
    std::span<const OverloadSet> overload_sets;
    std::span<const Instance> instances;
};

/// Sets the symbol of every Name in `hir` that has none (support::vhdl_symbol
/// of its text()). Run when the HIR is built and before analysis.
void intern_names(Hir& hir);

/// Validate instance occurrence IDs and overload-set identities and members.
/// This is shared by CompiledDesign and the standalone HIR codec.
[[nodiscard]] bool top_level_hir_collections_well_formed(
    const Model& semantics, TopLevelHirView view);

/// The direction of a range or slice node (IEEE 1076-2019 5.2.1, 8.5),
/// stored as Expression::range_direction.
/// The identifier a declaration declares as one interned symbol (IEEE
/// 1076-2019 15.4): an extended identifier's written spelling, a basic one's
/// decoded name, so `c` and `\c\` differ; invalid for an anonymous
/// declaration (gate BD2 m45, F-K-V162).
[[nodiscard]] inline support::SymbolId declared_identifier_symbol(
    const Declaration& declaration)
{
    if (declaration.name.empty()) {
        return { };
    }
    if (!declaration.spelling.empty()
        && support::is_extended_vhdl_identifier(declaration.spelling)) {
        return support::vhdl_symbol(declaration.spelling);
    }
    return support::vhdl_symbol(declaration.name);
}

[[nodiscard]] inline WrittenRangeDirection written_range_direction(
    const Expression& expression) noexcept
{
    return expression.range_direction;
}

// ---- operators (gate BD2 E7.0) -------------------------------------------

/// The predefined operation (9.2) an operator symbol denotes when applied
/// to `arity` operands, by the operator alone: + and - are identity and
/// negation with one operand (9.2.6), a logical operator with one is the
/// reduction (9.2.2), and ?? exists only unary (9.2.9). none when the
/// symbol has no form of that arity. It is a mapping of symbols, not a
/// decision: which operation applies is typing's (applied_operator).
[[nodiscard]] constexpr PredefinedOperation predefined_operation_of(
    const support::VhdlOperator op, const std::size_t arity) noexcept
{
    using Op = support::VhdlOperator;
    using P = PredefinedOperation;
    if (arity == 1U ? !support::has_unary_form(op)
            : arity == 2U ? !support::has_binary_form(op)
                          : true) {
        return P::none;
    }
    switch (op) {
    case Op::none: return P::none;
    case Op::condition: return P::condition;
    case Op::and_: return P::logical_and;
    case Op::or_: return P::logical_or;
    case Op::nand: return P::logical_nand;
    case Op::nor: return P::logical_nor;
    case Op::xor_: return P::logical_xor;
    case Op::xnor: return P::logical_xnor;
    case Op::eq: return P::eq;
    case Op::ne: return P::ne;
    case Op::lt: return P::lt;
    case Op::le: return P::le;
    case Op::gt: return P::gt;
    case Op::ge: return P::ge;
    case Op::match_eq: return P::match_eq;
    case Op::match_ne: return P::match_ne;
    case Op::match_lt: return P::match_lt;
    case Op::match_le: return P::match_le;
    case Op::match_gt: return P::match_gt;
    case Op::match_ge: return P::match_ge;
    case Op::sll: return P::shift_sll;
    case Op::srl: return P::shift_srl;
    case Op::sla: return P::shift_sla;
    case Op::sra: return P::shift_sra;
    case Op::rol: return P::shift_rol;
    case Op::ror: return P::shift_ror;
    case Op::plus: return arity == 1U ? P::identity : P::add;
    case Op::minus: return arity == 1U ? P::negation : P::subtract;
    case Op::concat: return P::concatenate;
    case Op::times: return P::multiply;
    case Op::divide: return P::divide;
    case Op::mod: return P::modulus;
    case Op::rem: return P::remainder;
    case Op::power: return P::power;
    case Op::abs: return P::absolute;
    case Op::not_: return P::logical_not;
    }
    return P::none;
}

/// The operator symbol of a predefined operation applied to `arity`
/// operands (the inverse of predefined_operation_of); none for an
/// operation that is no operator (MINIMUM, TO_STRING, the file
/// operations) or has no form of that arity.
[[nodiscard]] constexpr support::VhdlOperator operator_of_predefined(
    const PredefinedOperation operation, const std::size_t arity) noexcept
{
    using Op = support::VhdlOperator;
    using P = PredefinedOperation;
    Op op = Op::none;
    switch (operation) {
    case P::eq: op = Op::eq; break;
    case P::ne: op = Op::ne; break;
    case P::lt: op = Op::lt; break;
    case P::le: op = Op::le; break;
    case P::gt: op = Op::gt; break;
    case P::ge: op = Op::ge; break;
    case P::match_eq: op = Op::match_eq; break;
    case P::match_ne: op = Op::match_ne; break;
    case P::match_lt: op = Op::match_lt; break;
    case P::match_le: op = Op::match_le; break;
    case P::match_gt: op = Op::match_gt; break;
    case P::match_ge: op = Op::match_ge; break;
    case P::logical_and: op = Op::and_; break;
    case P::logical_or: op = Op::or_; break;
    case P::logical_nand: op = Op::nand; break;
    case P::logical_nor: op = Op::nor; break;
    case P::logical_xor: op = Op::xor_; break;
    case P::logical_xnor: op = Op::xnor; break;
    case P::logical_not: op = Op::not_; break;
    case P::add: op = Op::plus; break;
    case P::subtract: op = Op::minus; break;
    case P::multiply: op = Op::times; break;
    case P::divide: op = Op::divide; break;
    case P::modulus: op = Op::mod; break;
    case P::remainder: op = Op::rem; break;
    case P::power: op = Op::power; break;
    case P::absolute: op = Op::abs; break;
    case P::identity: op = arity == 1U ? Op::plus : Op::none; break;
    case P::negation: op = arity == 1U ? Op::minus : Op::none; break;
    case P::concatenate: op = Op::concat; break;
    case P::shift_sll: op = Op::sll; break;
    case P::shift_srl: op = Op::srl; break;
    case P::shift_sla: op = Op::sla; break;
    case P::shift_sra: op = Op::sra; break;
    case P::shift_rol: op = Op::rol; break;
    case P::shift_ror: op = Op::ror; break;
    case P::condition: op = Op::condition; break;
    default: break;
    }
    return predefined_operation_of(op, arity) == operation ? op : Op::none;
}

/// What typing decided an operator node applies (12.5).
enum class OperatorApplication : std::uint8_t {
    /// A predefined operation (9.2; an implicitly declared operation of a
    /// type, 5.x, or a STANDARD operator, 16.3): AppliedOperator::operation.
    predefined,
    /// An explicitly declared function of the operator's designator
    /// (4.5.2): Expression::resolved_declaration.
    declared,
    /// Typing left the node without either: the node is not typed (an
    /// unmodeled operand, a classified interface type, an operator a
    /// package without declarations supplies) or it is no operator node.
    /// A reader never folds it, never counts it static and never takes a
    /// predefined path for it by its symbol.
    undecided,
};

struct AppliedOperator {
    OperatorApplication application { OperatorApplication::undecided };
    PredefinedOperation operation { PredefinedOperation::none };
};

/// The operator a declaration of STD.STANDARD (16.3) designates when its
/// designator is an operator symbol (4.2): the implicitly declared
/// operations of the STANDARD types, which typing records as the row
/// (Expression::resolved_standard) rather than as a PredefinedOperation;
/// none for any other row. Read from the catalog's designator once
/// (src/semantic/vhdl_standard_declaration.cpp), then an O(1) table.
[[nodiscard]] support::VhdlOperator standard_operator_symbol(
    support::StandardDeclaration declaration) noexcept;

/// The operation an operator node (or any node typing typed as an
/// operation) applies, from typing's stored results only (12.5;
/// Typing::store): resolved_declaration -> declared;
/// predefined_operation -> predefined; a STANDARD row whose designator is
/// an operator symbol (16.3: a predefined operator of a STANDARD type) ->
/// predefined, the operation that operator denotes with the node's number
/// of operands; otherwise undecided. Never reads the node's operator
/// symbol or text.
[[nodiscard]] inline AppliedOperator applied_operator(
    const Expression& expression) noexcept
{
    if (expression.resolved_declaration) {
        return { OperatorApplication::declared, PredefinedOperation::none };
    }
    if (expression.predefined_operation != PredefinedOperation::none) {
        return { OperatorApplication::predefined, expression.predefined_operation };
    }
    if (expression.resolved_standard != support::StandardDeclaration::none) {
        const auto operation = predefined_operation_of(
            standard_operator_symbol(expression.resolved_standard),
            expression.operands.size());
        if (operation != PredefinedOperation::none) {
            return { OperatorApplication::predefined, operation };
        }
    }
    return { };
}

/// The verify-mode invariant of the operator identity (gate BD2 E7.0,
/// checked by the HIR builders under FSIM_VERIFY_LOOKUP_INDEXES=1): the
/// stored operator_symbol is the operator the node's text spells on a
/// unary or binary node (none on a range node), and none on any other.
[[nodiscard]] inline bool operator_symbol_agrees_with_text(
    const Expression& expression) noexcept
{
    if (expression.kind != ExpressionKind::unary
        && expression.kind != ExpressionKind::binary) {
        return expression.operator_symbol == support::VhdlOperator::none;
    }
    return expression.operator_symbol
        == support::vhdl_operator_of_symbol(expression.text);
}

} // namespace fsim::semantic::vhdl
