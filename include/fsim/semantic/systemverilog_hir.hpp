// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <atomic>
#include <mutex>
#include "fsim/semantic/model.hpp"
#include "fsim/support/dpi_identity.hpp"
#include "fsim/support/builtin_method.hpp"
#include "fsim/support/expression_marker.hpp"
#include "fsim/support/gate_driver.hpp"
#include "fsim/support/rare_vector.hpp"
#include "fsim/support/scoped_name.hpp"
#include "fsim/support/sva_marker.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/system_tf.hpp"
#include "fsim/support/systemverilog_builtin_type.hpp"
#include "fsim/support/uvm_role.hpp"

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <shared_mutex>
#include <string_view>
#include <tuple>
#include <utility>
#include <unordered_map>
#include <vector>

namespace fsim::semantic {
class SpecializedHirUnit;
} // namespace fsim::semantic

namespace fsim::semantic::sv {

enum class UnitKind : std::uint8_t {
    module,
    package,
    interface,
    program,
    configuration,
    bind,
    compilation_unit,
};

enum class DeclarationForm : std::uint8_t {
    parameter,
    local_parameter,
    type_parameter,
    typedef_declaration,
    port,
    net,
    variable,
    function,
    task,
    modport,
    enumeration_literal,
    generated,
    nettype_declaration,
};

/// The declarations that declare a type: a typedef, a nettype (IEEE 1800-2023
/// 6.6.7) and a type parameter (6.20.3).
[[nodiscard]] constexpr bool declares_type(const DeclarationForm form) noexcept
{
    return form == DeclarationForm::typedef_declaration
        || form == DeclarationForm::nettype_declaration
        || form == DeclarationForm::type_parameter;
}

/// The declarations of a package (or compilation-unit scope) a use in
/// another unit can lead to and the library objects keep by identity
/// (IEEE 1800-2023 26.3, 3.12.1): callables, the variables, nets and
/// parameters a name expression names, and a typedef or nettype a type name
/// selects (`E #(pkg::t)`, a net `pkg::wt n;`, 6.6.7), and a class's type
/// parameter a derived class names (8.13). CompiledDesign::valid checks the
/// linker's use of this table with a list of its own.
[[nodiscard]] constexpr bool package_member_kept_by_identity(
    const DeclarationForm form) noexcept
{
    switch (form) {
    case DeclarationForm::function:
    case DeclarationForm::task:
    case DeclarationForm::typedef_declaration:
    case DeclarationForm::nettype_declaration:
    case DeclarationForm::variable:
    case DeclarationForm::net:
    case DeclarationForm::parameter:
    case DeclarationForm::local_parameter:
    case DeclarationForm::type_parameter:
        return true;
    case DeclarationForm::port:
    case DeclarationForm::modport:
    case DeclarationForm::enumeration_literal:
    case DeclarationForm::generated:
        return false;
    }
    return false;
}

enum class Direction : std::uint8_t {
    unknown,
    input,
    output,
    inout,
    ref,
};

enum class Lifetime : std::uint8_t {
    implicit,
    static_lifetime,
    automatic,
};

enum class TypeForm : std::uint8_t {
    unresolved,
    packed_integral,
    enumeration,
    packed_structure,
    packed_union,
    unpacked_structure,
    dynamic_array,
    queue,
    associative_array,
    static_array,
    string,
    alias,
    type_parameter,
    class_handle,
    tagged_union,
    unpacked_union,
};

/// Container profiles name the nominal element type of an enumeration,
/// structure or union by its type index (the profile's
/// element_nominal_type_id).
[[nodiscard]] constexpr bool has_nominal_type_identity(
    const TypeForm form) noexcept
{
    return form == TypeForm::enumeration || form == TypeForm::packed_structure
        || form == TypeForm::packed_union
        || form == TypeForm::unpacked_structure
        || form == TypeForm::unpacked_union || form == TypeForm::tagged_union;
}

/// The profile index of nominal type `type`.
[[nodiscard]] inline std::uint32_t nominal_type_index(const TypeId type) noexcept
{
    return type.value();
}

/// The type a profile's nominal type index names, if it has one.
[[nodiscard]] inline std::optional<TypeId> nominal_index_type(
    const std::optional<std::uint32_t> index) noexcept
{
    return index ? std::optional { TypeId::from_index(*index) } : std::nullopt;
}

enum class ModportMemberKind : std::uint8_t {
    signal,
    function_import,
    function_export,
    task_import,
    task_export,
    clocking,
};

enum class GenerateKind : std::uint8_t {
    block,
    conditional,
    iterative,
    selection,
};

enum class ExpressionKind : std::uint8_t {
    invalid,
    name,
    integer_literal,
    boolean_literal,
    logic_literal,
    string_literal,
    unary,
    update,
    binary,
    call,
    index,
    slice,
    assignment_pattern,
    concatenation,
    replication,
    default_choice,
    class_null,
    class_allocation,
    class_cast,
    class_property,
    class_static_property,
    class_method_call,
    class_static_method_call,
    // A case pattern (12.6) of the form `pattern` names; a structure
    // pattern is an assignment_pattern with pattern == structure.
    pattern,
};

enum class ScalarKind : std::uint8_t {
    none,
    short_real,
    real,
    realtime,
    time,
    chandle,
};

enum class DecimalLiteralKind : std::uint8_t {
    real,
    time,
};

/// Exact source decimal metadata retained across the AST lifetime boundary.
/// The value is digits * 10^decimal_exponent. Time literals additionally
/// retain their source unit so specialization can scale them in the owning
/// compilation context without consulting parser storage.
struct DecimalLiteral {
    DecimalLiteralKind kind { DecimalLiteralKind::real };
    // The decimal digits; a value folded from a negative real has a
    // leading '-' (a source literal never does).
    std::string digits;
    std::int64_t decimal_exponent { };
    std::string time_unit;
};

enum class AssignmentKind : std::uint8_t {
    blocking,
    nonblocking,
    continuous,
};

enum class StatementKind : std::uint8_t {
    assignment,
    force,
    release,
    conditional,
    selection,
    loop,
    break_loop,
    continue_loop,
    return_statement,
    task_call,
    assertion,
    delay_control,
    event_control,
    wait_statement,
    event_trigger,
    fork,
    wait_fork,
    disable_fork,
    disable,
    display,
    file_close,
    file_flush,
    file_display,
    memory_transfer,
    container_method,
    monitor_control,
    pause,
    finish,
    exit_program,
    block,
    null_statement,
    procedural_assign,
    deassign,
    wait_order,
    report,
    // A point of a concurrent assertion's generated monitor
    // (Statement::sva_marker).
    sva_marker,
};

enum class ProcessKind : std::uint8_t {
    always,
    always_ff,
    always_comb,
    always_latch,
    initial,
    final,
};

enum class ForkJoinKind : std::uint8_t { all,
    any,
    none };
enum class AssignmentControl : std::uint8_t { none,
    delay,
    event };
enum class UpdateKind : std::uint8_t { none,
    compound,
    prefix,
    postfix };
enum class CaseMatchKind : std::uint8_t {
    exact,
    wildcard_z,
    wildcard_xz,
    inside,
    matches,
};
enum class CaseQualifier : std::uint8_t {
    none,
    unique,
    unique0,
    priority,
};
enum class AssertionSeverity : std::uint8_t {
    note,
    warning,
    error,
    failure,
};
enum class OutputFormat : std::uint8_t {
    binary,
    hexadecimal,
    octal,
    decimal,
    character,
    string,
    real_scientific,
    real_fixed,
    real_general,
    hierarchy,
    time,
    unformatted2,
    unformatted4,
    pattern,
    strength,
    library,
};

/// A pattern of a `case ... matches` item or `matches` operator (IEEE
/// 1800-2023 12.6): `.*`, `.v` (text v), `tagged m p` (text m, nested
/// pattern operand), `'{...}` (associations and operands), `p &&& guard`
/// (operands pattern and guard), or a malformed one.
enum class PatternKind : std::uint8_t {
    none,
    wildcard,
    bind,
    tagged,
    structure,
    guard,
    unsupported,
};

// Whether a call names a system task or function (a system_tf_identifier,
// IEEE 1800-2023 5.6.3, 20, 21) or a user one; read once where the HIR is
// built.
enum class CallKind : std::uint8_t {
    user,
    system,
};

// The values a system function's result holds (Expression::call_result_values).
enum class CallResultValues : std::uint8_t {
    none,
    two_state,
    four_state,
    string,
};

enum class GeneratedTextKind : std::uint8_t {
    none,
    systemverilog_file_macro,
    systemverilog_file_macro_derived,
};

[[nodiscard]] constexpr bool generated_text_kind_valid(
    const GeneratedTextKind kind) noexcept
{
    switch (kind) {
    case GeneratedTextKind::none:
    case GeneratedTextKind::systemverilog_file_macro:
    case GeneratedTextKind::systemverilog_file_macro_derived:
        return true;
    }
    return false;
}
enum class EdgeKind : std::uint8_t { any,
    positive,
    negative };

/// What analysis found the qualifier of a scoped name (`X::t`, IEEE
/// 1800-2023 8.23, 8.25.1) to denote, so that no later reader looks the
/// qualifier up by its spelling (gate BD2 K3).
struct ScopeQualifier {
    /// Analysis looked at the qualifier; a reader that finds a scoped name
    /// not analyzed has no stored result (sv-lookup) and selects nothing.
    bool analyzed { };
    /// The type parameter the first identifier X denotes: `X::t` is then a
    /// dependent name, whose declaration only the specialization binding X
    /// decides (8.25.1, 6.20.3). Unset when X is no type parameter. For a
    /// type name with no `::` that denotes a type parameter (`T`), that
    /// parameter, with `analyzed` set: the reference is the actual the
    /// specialization binds to it (6.20.3).
    std::optional<DeclarationId> type_parameter;
    /// The class the name is selected from (the identifier before the last
    /// `::`, 8.23), as its class_declaration_identity (8.25: a class has no
    /// declaration record). Empty when that names no class: a package, a
    /// type parameter, a class only a specialization decides.
    std::string class_identity;

    friend bool operator==(
        const ScopeQualifier&, const ScopeQualifier&) = default;
};

/// One identifier of a scoped name (`p::q::x`; IEEE 1800-2023 8.23, 26.3)
/// as the parser read it: its spelling (an escaped identifier as written,
/// 5.6.1, so it may itself contain `::`) and its interned symbol.
struct ScopeComponent {
    std::string spelling;
    support::SymbolId symbol { };
};

struct Name {
    std::string spelling;
    SourceSpanId source;
    std::optional<DeclarationId> selected;
    std::vector<DeclarationId> overloads;
    // One-based source-token ordinal; zero denotes legacy or generated data.
    std::uint64_t source_order { };
    /// The interned identifier (owner 11-19; support/symbol.hpp, IEEE
    /// 1800-2023 5.6), set where the name is made and by intern_names:
    /// symbol == systemverilog_symbol(spelling). Lookup compares symbols.
    support::SymbolId symbol { };
    /// `C::T` resolved through the scope of class C by the HIR builder
    /// (IEEE 1800-2023 8.23, 8.25.1): `selected` is final. Also set by
    /// analysis, with no `selected`, on `V::T` with V a type parameter: a
    /// dependent name, whose declaration only the specialization binding V
    /// decides (8.25.1, 6.20.3).
    bool class_scoped { };
    /// The class a name denotes (`P #(C)`; IEEE 1800-2023 8.25: a class has
    /// no declaration record), as its class_declaration_identity; set by
    /// analysis, with no `selected` (gate BD2 K3).
    std::string selected_class { };
    /// The qualifier of a dependent name (`V::T`, class_scoped with no
    /// `selected`): the type parameter V, set by analysis (gate BD2 K3).
    ScopeQualifier qualifier { };
    /// The identifiers of a name written with `::` (`p::q::x`), in source
    /// order, the name's own identifier last; empty for a name written
    /// without `::`. Readers take the qualifiers from here, never by
    /// splitting `spelling` (gate BE R5).
    std::vector<ScopeComponent> components { };
    /// Members are selected after the `::`-written part (`p::o.m`):
    /// components are then `p`, `o` (gate BE R5).
    bool selects_member { };
    /// Analysis bound the written package qualifier to its library: the
    /// first component is that library (`lib`, `p`, `m` for a written
    /// `p::m`), which no source wrote (gate BE R5).
    bool library_qualified { };
};

/// The `::`-written part of a name (`p::o` of `p::o.m`) as identifiers;
/// none for a name written without `::` (gate BE R5).
[[nodiscard]] inline support::ScopedName scope_path(const Name& name)
{
    support::ScopedName path;
    path.components.reserve(name.components.size());
    for (const auto& component : name.components) {
        path.components.push_back(component.spelling);
    }
    return path;
}

/// The `::`-written part of a name as the source wrote it: scope_path
/// without the library analysis bound the package to (gate BE R5).
[[nodiscard]] inline support::ScopedName written_scope_path(const Name& name)
{
    auto path = scope_path(name);
    return name.library_qualified ? path.after(1U) : path;
}

/// A name's identifiers: its components when it was written with `::`,
/// else its spelling as one identifier, never split (gate BE R5). A name
/// that selects members after its `::`-written part (`p::o.m`) is one
/// opaque identifier, which names no declaration: its root is scope_path.
[[nodiscard]] inline support::ScopedName name_path(const Name& name)
{
    if (name.components.empty() || name.selects_member) {
        return name.spelling.empty() ? support::ScopedName { }
                                     : support::scoped_name(name.spelling);
    }
    return scope_path(name);
}

/// Name `name` by the identifiers `path`: its components, its spelling
/// (joined for messages and identity) and its symbol together.
inline void set_name_path(Name& name, const support::ScopedName& path)
{
    name.spelling = support::spelled(path);
    name.symbol = support::systemverilog_symbol(name.spelling);
    name.components.clear();
    name.selects_member = false;
    name.library_qualified = false;
    if (path.scoped()) {
        name.components.reserve(path.size());
        for (const auto& component : path.components) {
            name.components.push_back(
                { component, support::systemverilog_symbol(component) });
        }
    }
}

/// One component of a hierarchical name as the parser read it (IEEE
/// 1800-2023 23.6): its identifier and, for an element of an array of
/// instances or an iteration of a loop generate (`u[1]`, `g[2]`), the
/// constant index expressions.
struct HierarchicalComponent {
    Name name;
    std::vector<ExpressionId> indices;
};

/// Where the first component of a hierarchical name is found (23.8),
/// decided by analysis from the lexical scope of the reference.
enum class HierarchicalStart : std::uint8_t {
    /// Not a name of the reference's scopes: searched upward through the
    /// elaborated instance tree, then from the top (23.8).
    upward,
    /// `$root.` (23.3.1): from the top only; `$root` is not a component.
    root,
    /// An instance statement of an enclosing scope: `instance`.
    instance,
    /// A generate block of an enclosing scope: `declaration` is its
    /// generated declaration.
    generate_block,
    /// A task, function or named block of an enclosing scope (13.3, 9.3.4):
    /// `scope` is the scope it opens.
    scope,
    /// An interface port of the enclosing unit (25.5): `declaration`.
    interface_port,
    /// A clocking block of an enclosing scope (14.3): `scope` is the scope
    /// that declares it; the next component is a clockvar.
    clocking_block,
    /// A virtual interface variable of an enclosing scope (25.9):
    /// `declaration`; the next component is a member of the interface its
    /// value designates, chosen at run time.
    virtual_interface,
    /// A data object of an enclosing scope (`s.f`, `a[1].m`, 7.2, 7.4,
    /// 8.4): `declaration`, the first component; the later components
    /// select its members, not hierarchy (23.7).
    data_object,
};

[[nodiscard]] constexpr bool hierarchical_start_valid(
    const HierarchicalStart start) noexcept
{
    return start <= HierarchicalStart::data_object;
}

/// A hierarchical name (23.6-23.8), recorded by analysis on the expression
/// that denotes the object it names: a dotted name (`u.x`), or the topmost
/// select of a chain of selects and indices over one (`g[1].e`). The
/// components that follow the object's own name are member selects of it.
struct HierarchicalName {
    HierarchicalStart start { HierarchicalStart::upward };
    std::vector<HierarchicalComponent> components;
    InstanceId instance;
    DeclarationId declaration;
    ScopeId scope;
};

struct Import {
    Name package;
    std::optional<Name> member;
    bool wildcard { };
    SourceSpanId source;
    std::uint64_t source_order { };
    // The import of the compilation-unit package of the design file.
    bool compilation_unit_package { };
    // An import of the compilation-unit scope, not the unit's own (IEEE
    // 1800-2023 26.3): frontend::SystemVerilogImport::compilation_unit_scope.
    bool compilation_unit_scope { };
};

struct AssignmentPatternAssociation {
    std::vector<ExpressionId> choices;
    std::string choice_spelling;
    ExpressionId value;
    SourceSpanId source;
    // A synthesized choice (`key`, the inline-constraint choices); the
    // spelling is empty then.
    support::ExpressionMarker choice_marker { support::ExpressionMarker::none };

    /// A positional pattern item has no key.
    [[nodiscard]] bool positional() const noexcept
    {
        return choices.empty() && choice_spelling.empty()
            && choice_marker == support::ExpressionMarker::none;
    }
};

struct CallAssociation {
    std::optional<std::string> formal;
    std::optional<ExpressionId> actual;
    SourceSpanId source;
};

struct TypeReference;

struct Expression {
    ExpressionId id;
    ScopeId scope;
    ExpressionKind kind { ExpressionKind::invalid };
    std::string text;
    SourceSpanId source;
    OriginId origin;
    std::optional<Name> referenced_name;
    /// A hierarchical name this expression denotes (gate BE H3).
    std::optional<HierarchicalName> hierarchical;
    /// A dotted name whose first component analysis found to be a type,
    /// parameter or other item of a scope, or `this`/`super` (IEEE
    /// 1800-2023 7.2, 8.11, 8.15): a member select, not a hierarchical
    /// name, so `hierarchical` is empty (SystemVerilog HIR schema 55; gate
    /// BE H6). Elaboration tells a dotted name from a simple one by these
    /// two fields, never by the text.
    bool member_select { };
    /// With member_select for an item of a scope or `this`/`super`: the
    /// name's components as the parser read them, the first the item
    /// (`declaration` the item analysis found lexically; none for
    /// `this`/`super`), the rest the members selected in turn, by symbol
    /// (SystemVerilog HIR schema 55; gate BE H6): elaboration walks them,
    /// never the text.
    std::optional<HierarchicalName> item_member;
    /// An index that also selects members of the element (`a[i].x.y`, the
    /// parser's `index.x.y` form; IEEE 1800-2023 7.2, 7.4): the members in
    /// turn, by symbol (SystemVerilog HIR schema 55; gate BE H6), whether or
    /// not the select ends a hierarchical name. Elaboration walks them,
    /// never the text.
    std::vector<HierarchicalComponent> index_members;
    /// A method call on a receiver (`obj.m()`, a method of the calling
    /// object; IEEE 1800-2023 8.4, 13.4): the method's name as written,
    /// interned, with the receiver as operand 0 (SystemVerilog HIR schema 55;
    /// gate BE H6). Elaboration tells a member call by this field and finds
    /// the method by its symbol, never by the call's text.
    support::RareOptional<Name> member_call;
    std::vector<ExpressionId> operands;
    std::vector<std::string> argument_names;
    std::vector<CallAssociation> call_arguments;
    std::vector<AssignmentPatternAssociation> associations;
    std::string nominal_type;
    /// The identifiers of a typed pattern's type or a named cast's target
    /// written with `::` (`p::t'{...}`, `p::t'(x)`); empty for one written
    /// without `::` (gate BE R5).
    std::vector<std::string> nominal_components { };
    std::string class_identity;
    std::string class_member_identity;
    bool class_checked { };
    bool signed_value { };
    EdgeKind clocking_edge { EdgeKind::any };
    std::optional<std::string> decoded_string;
    std::optional<DecimalLiteral> decimal_literal;
    ScalarKind scalar_kind { ScalarKind::none };
    ResidualDependencies dependencies;
    bool folded { };
    GeneratedTextKind generated_text { GeneratedTextKind::none };
    PatternKind pattern { PatternKind::none };
    // The target of a cast `target'(value)` (IEEE 1800-2023 6.24.1) and, for
    // a built-in data type target, its kind; `none` on every other node.
    support::SystemVerilogCastTarget cast_target {
        support::SystemVerilogCastTarget::none };
    support::SystemVerilogBuiltinType cast_builtin {
        support::SystemVerilogBuiltinType::none };
    // The kind of a synthesized node and its payload (frontend
    // Expression::marker); `none` and empty on a source node.
    support::ExpressionMarker marker { support::ExpressionMarker::none };
    std::string marker_argument;
    // The member's own identifier a class-member marker names (frontend
    // Expression::marker_member); readers never split marker_argument.
    std::string marker_member;
    // The built-in method a method call names (frontend
    // Expression::builtin_method); `none` otherwise. A marked call (a
    // method of a container held in a class property) keeps its method here
    // for that marker's lowering; member_builtin_method reads plain calls.
    support::BuiltinMethod builtin_method { support::BuiltinMethod::none };
    // A name that is a built-in data type keyword (frontend
    // Expression::systemverilog_keyword_type); `none` otherwise.
    support::SystemVerilogBuiltinType keyword_type {
        support::SystemVerilogBuiltinType::none };
    // `system` when the node names a system_tf_identifier: a system task or
    // function call, or a system function named without arguments (20.3).
    CallKind call_kind { CallKind::user };
    // The system task or function a `system` node names (IEEE 1800-2023
    // 20.1, 21.1), resolved once from its system_tf_identifier; none for a
    // user-defined system task or function (36.1) and on every other node.
    support::SystemTf system_tf { support::SystemTf::none };
    // The result of a system function call as its clause types it: the
    // width and the values it holds (with `signed_value` and, for a real or
    // time result, `scalar_kind`); 0 and none for a function whose result
    // takes its operand's type, and on every other node.
    std::uint32_t call_result_width { };
    CallResultValues call_result_values { CallResultValues::none };
    // The value of an unbased unsized literal (`'0`, `'1`, `'x`, `'z`,
    // IEEE 1800-2023 5.7.1); none on every other node.
    support::UnbasedUnsizedLiteral unbased_unsized {
        support::UnbasedUnsizedLiteral::none };
    // Exact semantic type selected for an explicitly typed assignment pattern,
    // and for a cast to a named type (`T'(x)`, cast_target named, the name in
    // marker_argument; IEEE 1800-2023 6.24.1), stored by analysis. Invalid or
    // unresolved names, and names through a type parameter, leave this
    // disengaged.
    std::optional<TypeId> nominal_type_target;
    // A get_inst_coverage marker's covergroup: the variable that declares
    // its instance (CovergroupInstance::variable, Q-R8-3b); unset for a
    // class member's covergroup.
    std::optional<DeclarationId> marker_covergroup_variable;
    // The data type of a `type(data_type)` operator (IEEE 1800-2017 6.23); at
    // most one element. `type(expression)` keeps the expression as operand.
    std::vector<TypeReference> type_operand;
    // The parameterized class a static member selection names
    // (`C#(int)::f()`, IEEE 1800-2017 8.25.1); at most one element.
    std::vector<TypeReference> class_owner;
    // The handle a static member is selected through (`h.s`, `h.f()`,
    // `h.t()`; IEEE 1800-2023 8.9, 8.10): not an operand and not evaluated;
    // the member is that of the class its type names (8.25). Set only where
    // class_owner is empty.
    std::optional<ExpressionId> class_receiver;
};

/// The identifiers of the name an expression refers to: its referenced
/// name's path, else its text as one identifier (gate BE R5).
[[nodiscard]] inline support::ScopedName expression_path(const Expression& expression)
{
    if (expression.referenced_name) {
        return name_path(*expression.referenced_name);
    }
    return expression.text.empty() ? support::ScopedName { }
                                   : support::scoped_name(expression.text);
}

/// The identifiers of a typed pattern's type or a named cast's target
/// (`spelling`: nominal_type or marker_argument): nominal_components when
/// written with `::`, else the spelling as one identifier.
[[nodiscard]] inline support::ScopedName nominal_path(
    const Expression& expression, const std::string_view spelling)
{
    if (!expression.nominal_components.empty()) {
        return support::ScopedName { expression.nominal_components };
    }
    return spelling.empty() ? support::ScopedName { }
                            : support::scoped_name(std::string { spelling });
}

/// The whole name an expression refers to by its identifiers: its
/// referenced name's name_path (members selected after a `::`-written
/// part make it one opaque identifier); none without a referenced name
/// (gate BE R5).
[[nodiscard]] inline support::ScopedName name_path_of(const Expression& expression)
{
    return expression.referenced_name ? name_path(*expression.referenced_name)
                                      : support::ScopedName { };
}

/// The source order of the name an expression references (Name::source_order);
/// zero, the unknown order, without a referenced name.
[[nodiscard]] inline std::uint64_t reference_order(const Expression& expression)
{
    return expression.referenced_name ? expression.referenced_name->source_order
                                      : 0U;
}

/// The identity of the class declaring a member, from the member's identity
/// (`owner::member`, spelled from the owner's identity and the member's
/// identifier) and its own identifier `member` (an Expression's
/// class_member_identity and marker_member): the identity without that
/// last component; empty when `identity` is not spelled over `member`.
/// The member's identifier is known, never found by splitting the identity
/// (gate BE R5: an escaped member may itself contain `::`).
[[nodiscard]] inline std::string_view member_owner_identity(
    const std::string_view identity, const std::string_view member) noexcept
{
    if (member.empty() || identity.size() <= member.size() + 2U
        || !identity.ends_with(member)) {
        return { };
    }
    const auto owner = identity.substr(0U, identity.size() - member.size());
    return owner.ends_with("::") ? owner.substr(0U, owner.size() - 2U)
                                 : std::string_view { };
}

/// The root of a dotted name (`P::o` of `P::o.m`, `a` of `a.b`): the
/// `::`-written part of `name` when it has one, else `root` (the text
/// before the first member) as one identifier (gate BE R5).
[[nodiscard]] inline support::ScopedName root_path(
    const Name* name, const std::string_view root)
{
    if (name != nullptr && !name->components.empty()) {
        return scope_path(*name);
    }
    return root.empty() ? support::ScopedName { }
                        : support::scoped_name(std::string { root });
}

[[nodiscard]] inline support::ScopedName root_path(
    const Expression& expression, const std::string_view root)
{
    return root_path(expression.referenced_name ? &*expression.referenced_name
                                                : nullptr,
        root);
}

/// The built-in method of a plain member call `receiver.m(...)` (IEEE
/// 1800-2023 6.16, 6.19.5, 7.5-7.12); `none` for any other node, including a
/// marked call, whose marker tells its lowering what it is.
[[nodiscard]] constexpr support::BuiltinMethod member_builtin_method(
    const Expression& expression) noexcept
{
    return expression.marker == support::ExpressionMarker::none
        ? expression.builtin_method
        : support::BuiltinMethod::none;
}

/// The built-in method of a container method call: a plain call's, or the
/// one a container-method marker carries when the container is a property
/// of an object reached through a handle (`h.q.find(...)`, IEEE 1800-2023
/// 7.12, 8.4).
[[nodiscard]] constexpr support::BuiltinMethod container_call_builtin_method(
    const Expression& expression) noexcept
{
    return expression.marker == support::ExpressionMarker::sv_container_method
        ? expression.builtin_method
        : member_builtin_method(expression);
}

/// The text of the name a member was selected on: `ev` for `ev.triggered`,
/// `index` for the indexed path text `index.triggered`.
[[nodiscard]] inline std::string_view selected_receiver_text(
    const Expression& expression) noexcept
{
    const std::string_view text { expression.text };
    return text.substr(0U, text.rfind('.'));
}

/// An element of an event array read through `.triggered` (IEEE 1800-2023
/// 7.4, 15.5.3): an index node whose single member is the typed
/// `triggered` method.
[[nodiscard]] inline bool is_triggered_event_element(
    const Expression& expression) noexcept
{
    return expression.kind == ExpressionKind::index
        && expression.builtin_method == support::BuiltinMethod::triggered
        && expression.operands.size() == 2U
        && expression.text.find('.') == expression.text.rfind('.');
}

/// Whether an index also selects members of its element (`a[i].x.y`, IEEE
/// 1800-2023 7.2, 7.4): Expression::index_members (gate BE H6). In verify
/// mode the parser's `index.x.y` text cross-checks the members.
[[nodiscard]] bool index_selects_members(const Expression& expression);

/// Verify mode: whether an index's members (Expression::index_members) are
/// those its `index.x.y` text spells; a mismatch is reported for `site`.
void verify_index_members(const Expression& expression, const char* site);

/// The member path an index selects after its element (`a[i].x.y`: `x.y`),
/// from Expression::index_members, for a consumer that takes a dotted path
/// (gate BE H6: never split from the index's text). Empty for none.
[[nodiscard]] std::string index_member_path(const Expression& expression);

/// The name `<iterator>.index` (IEEE 1800-2023 7.12.4), the index query of
/// an array method's iterator: the parser flags a selected name whose second
/// component is `index`. `exact` rejects a longer selection.
[[nodiscard]] inline bool is_iterator_index_name(
    const Expression& expression, const std::string_view iterator,
    const bool exact) noexcept
{
    if (expression.kind != ExpressionKind::name
        || expression.builtin_method != support::BuiltinMethod::index
        || expression.text.size() <= iterator.size()
        || !expression.text.starts_with(iterator)
        || expression.text[iterator.size()] != '.') {
        return false;
    }
    return !exact
        || expression.text.find('.', iterator.size() + 1U)
            == std::string::npos;
}

/// An integral value converted to `type` (IEEE 1800-2023 6.20.2, 10.7):
/// truncated to the type's width and extended by its signedness; a type
/// without a bounded width, or a real type, keeps the value.
[[nodiscard]] std::int64_t fit_integral_to_type(
    std::int64_t value, const TypeReference& type) noexcept;

/// The expression-sized cast introduced by the frontend stores its constant
/// size expression first and its value operand second. Keep that source shape
/// in one place so HIR consumers do not accidentally treat the size as the
/// value being cast.
[[nodiscard]] inline bool is_expression_size_cast(
    const Expression& expression) noexcept
{
    return expression.kind == ExpressionKind::call
        && expression.marker == support::ExpressionMarker::sv_size_cast
        && expression.operands.size() == 2U;
}

/// A conditional expression `c ? a : b` (IEEE 1800-2023 11.4.11): its
/// operands are the condition and the two values.
[[nodiscard]] inline bool is_conditional(
    const Expression& expression) noexcept
{
    return expression.kind == ExpressionKind::call
        && expression.text == "?:" && expression.operands.size() == 3U;
}

/// A unary reduction operator (IEEE 1800-2023 11.4.9).
[[nodiscard]] inline bool is_reduction_operator(
    const std::string_view operation) noexcept
{
    return operation == "&" || operation == "|" || operation == "^"
        || operation == "~&" || operation == "~|" || operation == "~^"
        || operation == "^~";
}

/// A relational or equality operator (IEEE 1800-2023 11.4.4 to 11.4.6).
[[nodiscard]] inline bool is_comparison_operator(
    const std::string_view operation) noexcept
{
    return operation == "==" || operation == "!=" || operation == "==="
        || operation == "!==" || operation == "==?" || operation == "!=?"
        || operation == "<" || operation == "<=" || operation == ">"
        || operation == ">=";
}

/// A shift operator (IEEE 1800-2023 11.4.10).
[[nodiscard]] inline bool is_shift_operator(
    const std::string_view operation) noexcept
{
    return operation == "<<" || operation == ">>" || operation == "<<<"
        || operation == ">>>";
}

/// The power operator (IEEE 1800-2023 11.4.3).
[[nodiscard]] inline bool is_power_operator(
    const std::string_view operation) noexcept
{
    return operation == "**";
}

/// Division or modulus, which a zero divisor makes x (IEEE 1800-2023
/// 11.4.3).
[[nodiscard]] inline bool is_division_operator(
    const std::string_view operation) noexcept
{
    return operation == "/" || operation == "%";
}

/// Whether an operator's result is one unsigned bit whatever its operands
/// are (IEEE 1800-2023 11.6.1 Table 11-21, 11.8.1): the reductions, the
/// logical operators and the comparisons.
[[nodiscard]] inline bool gives_one_bit(const Expression& expression) noexcept
{
    const std::string_view op { expression.text };
    if (expression.kind == ExpressionKind::unary) {
        return op == "!" || is_reduction_operator(op);
    }
    return expression.kind == ExpressionKind::binary
        && (is_comparison_operator(op) || op == "&&" || op == "||"
            || op == "->" || op == "<->");
}

/// A shift or power: its left operand alone decides the width and sign of
/// the result, its right operand is self-determined (IEEE 1800-2023 11.6.1
/// Table 11-21).
[[nodiscard]] inline bool left_operand_decides(
    const Expression& expression) noexcept
{
    return expression.kind == ExpressionKind::binary
        && (is_shift_operator(expression.text) || is_power_operator(expression.text));
}

[[nodiscard]] inline std::optional<ExpressionId>
systemverilog_cast_value_operand(const Expression& expression) noexcept
{
    if (expression.kind != ExpressionKind::call) {
        return std::nullopt;
    }
    if (is_expression_size_cast(expression)) {
        return expression.operands[1U];
    }
    if (expression.marker == support::ExpressionMarker::sv_cast
        && expression.operands.size() == 1U) {
        return expression.operands.front();
    }
    return std::nullopt;
}

[[nodiscard]] inline std::optional<ExpressionId>
systemverilog_cast_size_operand(const Expression& expression) noexcept
{
    if (!is_expression_size_cast(expression)) {
        return std::nullopt;
    }
    return expression.operands.front();
}

struct DelayValue {
    std::uint64_t magnitude { };
    std::uint64_t divisor { 1 };
    std::string unit;
    std::optional<ExpressionId> expression;
    SourceSpanId source;
    /// The time precision of the design element in simulation ticks: a real
    /// delay is rounded to a multiple of it (IEEE 1800-2023 3.14.1). Set with
    /// the conversion of `magnitude` to ticks.
    std::uint64_t quantum { 1 };
};

struct Delay {
    DelayValue primary;
    std::optional<DelayValue> minimum;
    std::optional<DelayValue> typical;
    std::optional<DelayValue> maximum;
    std::vector<Delay> additional;
};

struct Sensitivity {
    EdgeKind edge { EdgeKind::any };
    std::string signal;
    std::optional<ExpressionId> expression;
    SourceSpanId source;
    std::uint64_t source_order { };
    /// The `iff` guard of this event in a multi-event control (IEEE 1800-2023
    /// 9.4.2.3): the wake tests the guard of the event that fired.
    std::optional<ExpressionId> guard { };
    /// A direct identifier written as a selected name (`@(posedge dif.clk)`):
    /// `signal` as a name expression of the parser's components, so analysis
    /// records it as a hierarchical name (IEEE 1800-2023 23.6, gate BE H3).
    std::optional<ExpressionId> signal_name { };
    /// A simple name with no expression of its own (`@(s)`, `@e`): `signal`
    /// as a name expression, so analysis selects its declaration (gate BE
    /// H6). A scoped name (`pkg::e`) has one of its identifiers (gate BE
    /// R5); one selecting members after its `::`-written part has none.
    std::optional<ExpressionId> simple_name { };
};

struct TaskAssociation {
    std::optional<std::string> formal;
    std::optional<ExpressionId> actual;
    SourceSpanId source;
};

struct OutputValue {
    // Hierarchy (%m) and implicit simulation-time (%t) conversions do not
    // consume a source expression. Keep their exact position in the format
    // stream without manufacturing a placeholder expression identity.
    std::optional<ExpressionId> value;
    OutputFormat format { OutputFormat::decimal };
    std::string prefix;
    bool suppress_leading_zero { };
    std::uint32_t minimum_width { };
    bool left_justify { };
    bool zero_pad { };
    std::uint32_t precision { std::numeric_limits<std::uint32_t>::max() };
};

struct CaseAlternative {
    std::vector<ExpressionId> choices;
    std::vector<StatementId> statements;
    bool is_default { };
    SourceSpanId source;
};

/// A display or report action a concurrent assertion replays when the end
/// of simulation resolves one of its attempts (IEEE 1800-2023 16.12.2).
struct SvaReplayedAction {
    bool report { };
    AssertionSeverity severity { AssertionSeverity::error };
    bool newline { true };
    std::string text;
    SourceSpanId source;
    GeneratedTextKind generated_text { GeneratedTextKind::none };
};

/// A point of a concurrent assertion's generated monitor
/// (support::SvaMarkerKind).
struct SvaMarker {
    support::SvaMarkerKind kind { support::SvaMarkerKind::outcome };
    support::SvaOutcome outcome { support::SvaOutcome::pass };
    support::SvaDirective directive { support::SvaDirective::assertion };
    std::uint32_t slot { };
    std::string name;
    std::vector<SvaReplayedAction> actions;
};

// The inline property declaration that is an expect statement's property
// spec (IEEE 1800-2023 37.73): the unit or generate block whose assertion
// declarations hold it, by scope, and its index among them.
struct ExpectPropertyReference {
    ScopeId container;
    std::uint32_t declaration { };
};

struct Statement {
    StatementId id;
    ScopeId scope;
    StatementKind kind { StatementKind::null_statement };
    std::string label;
    SourceSpanId source;
    OriginId origin;
    // One-based source-token ordinal of the statement; a continuous
    // assignment's place in the declaration order of its design element
    // (IEEE 1800-2023 18.14.1). Zero for a generated statement.
    std::uint64_t source_order { };
    AssignmentKind assignment_kind { AssignmentKind::blocking };
    std::optional<ExpressionId> target;
    // For a task_call of a class's static method through a specialization
    // (`C#(4)::t();`, `typedef C#(4) T; T::t();`), the selection: a call
    // expression whose class_owner names the specialization the method runs
    // in (IEEE 1800-2023 8.25.1).
    std::optional<ExpressionId> value;
    // For a task_call of a static method through a handle (`h.t();`), the
    // handle, as Expression::class_receiver is for `h.f()`.
    std::optional<ExpressionId> class_receiver;
    std::optional<ExpressionId> condition;
    Name task;
    // A synthesized callee and its payload (frontend
    // Statement::task_marker); `task` is empty then.
    support::ExpressionMarker task_marker { support::ExpressionMarker::none };
    std::string task_marker_argument;
    // A covergroup sample, start or stop marker's covergroup: the variable
    // that declares its instance (CovergroupInstance::variable, Q-R8-3b);
    // unset for a class member's covergroup.
    std::optional<DeclarationId> task_covergroup_variable;
    // The kind of the task a task call names.
    CallKind task_call_kind { CallKind::user };
    // The system task a system task call names (IEEE 1800-2023 20.1, 21.1),
    // resolved once from its system_tf_identifier; none for any other
    // statement and for a user-defined system task (36.1).
    support::SystemTf task_system_tf { support::SystemTf::none };
    std::vector<TaskAssociation> task_arguments;
    std::string loop_variable;
    bool loop_variable_declared { };
    std::optional<ExpressionId> loop_initial;
    std::optional<ExpressionId> loop_limit;
    std::optional<ExpressionId> loop_update_target;
    std::vector<StatementId> loop_updates;
    // Further for-loop initializations, run after loop_initial once before
    // the first condition test (12.7.1).
    std::vector<StatementId> loop_initializations;
    bool loop_descending { };
    bool loop_limit_exclusive { };
    bool loop_repeat { };
    bool loop_runtime { };
    bool loop_post_test { };
    ForkJoinKind fork_join { ForkJoinKind::all };
    // A pending clocking drive, not a subprocess (9.6.1, 9.6.3, 14.16).
    bool fork_detached { };
    AssignmentControl assignment_control { AssignmentControl::none };
    bool assignment_control_repeated { };
    UpdateKind update_kind { UpdateKind::none };
    std::string update_operator;
    std::optional<Delay> delay;
    // A ## control counts occurrences of the enclosing/default clocking
    // event. Keep the count expression separate from ordinary repeated
    // event controls so specialization and lowering never need syntax.
    bool clocking_cycle_delay { };
    std::optional<ExpressionId> clocking_cycle_count;
    std::optional<std::uint8_t> drive_zero;
    std::optional<std::uint8_t> drive_one;
    bool verilog_switch_driver { };
    bool verilog_switch_bidirectional { };
    bool verilog_switch_resistive { };
    std::optional<ExpressionId> verilog_switch_source;
    std::optional<ExpressionId> verilog_switch_control;
    bool verilog_switch_active_high { true };
    // The gate type of a gate primitive instance's continuous assignment
    // (IEEE 1800-2023 28.3, 37.7); empty for every other statement.
    std::string gate_primitive;
    // The driver of a primitive instance this assignment is: the label of the
    // instance, which of its drivers, and the output index; `none` and empty
    // for every other statement and for an unnamed instance.
    support::GateDriverSlot gate_driver_slot { support::GateDriverSlot::none };
    std::uint32_t gate_driver_output { };
    std::string gate_driver_instance;
    std::vector<Sensitivity> sensitivities;
    std::string assertion_message;
    AssertionSeverity assertion_severity { AssertionSeverity::error };
    bool assertion_has_pass_action { };
    bool assertion_has_failure_action { };
    // An immediate assertion's directive, and whether it is deferred (`#0`)
    // or final (IEEE 1800-2023 16.3, 37.55).
    enum class ImmediateDirective : std::uint8_t {
        none,
        assertion,
        assumption,
        cover
    };
    ImmediateDirective immediate_directive { ImmediateDirective::none };
    bool immediate_deferred { };
    bool immediate_final { };
    // The label that names a labelled immediate assertion (IEEE 1800-2023
    // 16.3, 37.49 vpiName).
    std::string immediate_label;
    // A foreach statement (a loop whose condition is the sv_foreach node):
    // its collection, loop variables left to right (none for a skipped one)
    // and where its body's first token is (IEEE 1800-2023 12.7.3, 37.51).
    std::optional<ExpressionId> foreach_collection;
    std::vector<std::optional<ExpressionId>> foreach_variables;
    std::optional<SourceSpanId> foreach_body_source;
    std::string output_text;
    bool output_newline { true };
    bool output_postponed { };
    std::optional<OutputFormat> output_format;
    std::string output_prefix;
    std::string output_suffix;
    bool output_suppress_leading_zero { };
    std::uint32_t output_minimum_width { };
    std::uint32_t output_precision { std::numeric_limits<std::uint32_t>::max() };
    bool output_left_justify { };
    bool output_zero_pad { };
    bool output_monitor { };
    bool monitor_enabled { };
    std::optional<ExpressionId> file_handle;
    bool memory_hex { };
    bool memory_write { };
    std::vector<OutputValue> output_values;
    std::string output_trailing_text;
    // VPI-only: the output task as written ([0], with its radix suffix) and
    // its leading format string literal ([1]), when the call had one.
    std::vector<std::string> output_source;
    // Every argument of a Display task in source order (37.62 vpiArgument);
    // an empty argument has no expression (37.42 detail 8).
    std::vector<std::optional<ExpressionId>> output_arguments;
    std::vector<StatementId> statements;
    std::vector<StatementId> else_statements;
    CaseMatchKind case_match { CaseMatchKind::exact };
    CaseQualifier case_qualifier { CaseQualifier::none };
    std::vector<CaseAlternative> case_alternatives;
    std::vector<DeclarationId> declarations;
    std::optional<ScopeId> nested_scope;
    bool class_handle_transfer { };
    std::string class_handle_type;
    GeneratedTextKind output_generated_text { GeneratedTextKind::none };
    // StatementKind::sva_marker.
    support::RareOptional<SvaMarker> sva_marker;
    // A statement generated for an assertion construct (IEEE 1800-2023
    // 37.60, 37.73), and for an expect statement its property's inline
    // declaration (37.73 vpiPropertySpec).
    support::GeneratedStatementRole generated_role {
        support::GeneratedStatementRole::none
    };
    std::optional<ExpectPropertyReference> expect_property;
    // Imports are owned by a block statement and apply only within its
    // nested lexical scope.
    std::vector<Import> imports;
    // `casez`/`casex ... matches`: the comparison of constant patterns
    // (IEEE 1800-2017 12.6.1).
    CaseMatchKind matches_wildcard { CaseMatchKind::exact };
    // A user task call written with a selected name (`u.t;`, `ifc.t;`,
    // `m1.a.t;`; IEEE 1800-2023 23.8, 25.7): the name as an expression with
    // the components the parser read, so analysis records it as it records
    // a hierarchical name (gate BE H3). None for a simple or scoped name.
    std::optional<ExpressionId> task_callee;
};

struct Process {
    ProcessId id;
    ScopeId scope;
    ProcessKind kind { ProcessKind::always };
    std::string name;
    SourceSpanId source;
    OriginId origin;
    std::vector<DeclarationId> declarations;
    std::vector<Sensitivity> sensitivities;
    std::vector<StatementId> statements;
    bool concurrent_assertion { };
    // The origin of the concurrent assertion statement an assertion process
    // was built from (IEEE 1800-2023 37.49).
    std::optional<OriginId> assertion;
    // A process the frontend generated for an assertion construct (16.12,
    // 16.17): no VPI process (37.63).
    bool synthesized { };
    // A process generated to run the declaration initializer of the static
    // variable its one assignment targets (IEEE 1800-2023 6.8): it starts
    // before every procedure.
    bool declaration_initializer { };
    // One-based source-token ordinal of the procedure or declaration: its
    // place in the declaration order of its design element (IEEE 1800-2023
    // 18.14.1); zero for a generated process.
    std::uint64_t source_order { };
    // The unnamed begin-end the source gave as the procedure's statement,
    // which the process's declarations and statements came from (37.44).
    std::optional<SourceSpanId> body_block;
};

struct PackedRange {
    std::optional<std::int64_t> left;
    std::optional<std::int64_t> right;
    std::optional<ExpressionId> left_expression;
    std::optional<ExpressionId> right_expression;
    bool descending { };
    SourceSpanId source;
    // The elements this dimension selects are of a signed named type; a
    // select of one is signed (IEEE 1800-2023 7.4.1). It records how the
    // type was spelled, so it is not part of a range's identity.
    bool element_signed { };

    friend bool operator==(const PackedRange& lhs, const PackedRange& rhs)
    {
        return lhs.left == rhs.left && lhs.right == rhs.right
            && lhs.left_expression == rhs.left_expression
            && lhs.right_expression == rhs.right_expression
            && lhs.descending == rhs.descending
            && lhs.source == rhs.source;
    }
};

struct ActualAssociation;

// An associative index is represented on a TypeReference without embedding
// another complete TypeReference recursively. Keep the scalar shape that is
// needed to distinguish integral index types (for example `int unsigned` and
// `bit [7:0]`) while retaining enough form data to reject non-integral types.
struct AssociativeIndexTypeReference {
    semantic::TypeReference target;
    std::optional<TypeForm> value_form;
    std::string class_identity;
    bool virtual_interface { };
    std::string interface_type;
    std::string interface_modport;
    std::string systemverilog_net_type;
    // The built-in net type `systemverilog_net_type` names (IEEE 1800-2023 6.7);
    // `none` when it is empty or names a user-defined nettype (6.6.7).
    support::SystemVerilogNetKind net_type_kind { support::SystemVerilogNetKind::none };
    std::string systemverilog_resolution_function;
    std::optional<PackedRange> packed_range;
    std::vector<PackedRange> packed_dimensions;
    bool signed_value { };
    std::optional<TypeForm> container_form;
    std::vector<PackedRange> unpacked_dimensions;
    std::optional<std::uint64_t> executable_width;
    bool four_state { };
    std::uint64_t source_order { };
    // TypeReference::builtin of the index type.
    support::SystemVerilogBuiltinType builtin {
        support::SystemVerilogBuiltinType::none };
    // TypeReference::target_components of the index type (gate BE R5).
    std::vector<std::string> target_components { };

    friend bool operator==(
        const AssociativeIndexTypeReference&,
        const AssociativeIndexTypeReference&) = default;
};

/// The unit a type was resolved in when a class scope selected it (`V::t`
/// with type parameter V bound to a class specialization, IEEE 1800-2023
/// 8.25.1): the unit that class's actuals derive
/// (SpecializedHirUnit::with_class_scope_actuals, gate BD2 K4). The resolver
/// sets it on the type it resolves there and on every type resolved from it
/// (CompiledDesignResolver, SystemVerilogMemberType), so any reader resolves
/// and sizes the type, its members among it, in that unit. A type the
/// resolver gave is `resolved`: resolving it again selects through no class
/// scope again (its own is applied), so it resolves to itself; a member's
/// type as written (SystemVerilogMemberType) is not. Transient: never
/// in compiled HIR, and the artifact codecs write and read nothing for it
/// (archive_fields below; other HIR walkers skip a non-aggregate leaf).
class ClassScopeUnit {
public:
    ClassScopeUnit() noexcept = default;
    ClassScopeUnit(std::shared_ptr<const SpecializedHirUnit> unit,
        const bool resolved) noexcept
        : unit_ { std::move(unit) }
        , resolved_ { resolved }
    {
    }

    [[nodiscard]] const SpecializedHirUnit* unit() const noexcept
    {
        return unit_.get();
    }
    [[nodiscard]] const std::shared_ptr<const SpecializedHirUnit>&
    shared() const noexcept
    {
        return unit_;
    }
    [[nodiscard]] bool resolved() const noexcept { return resolved_; }
    /// The same unit, for a type the resolver gave (`resolved`) or one as
    /// written.
    [[nodiscard]] ClassScopeUnit with_resolved(
        const bool resolved) const noexcept
    {
        return { unit_, resolved };
    }
    explicit operator bool() const noexcept { return unit_ != nullptr; }

    friend bool operator==(
        const ClassScopeUnit&, const ClassScopeUnit&) = default;

private:
    std::shared_ptr<const SpecializedHirUnit> unit_;
    bool resolved_ { };
};

/// The archived fields of a ClassScopeUnit: none (it is never stored).
[[nodiscard]] inline std::tuple<> archive_fields(
    const ClassScopeUnit&) noexcept
{
    return { };
}

struct TypeReference {
    semantic::TypeReference target;
    /// The identifiers of a type name written with `::` (`p::t`,
    /// `C#(8)::t`; frontend named_type_name), the type's own identifier
    /// last; empty for a name written without `::` and for a keyword or
    /// inline type. Readers take the qualifiers from here, never by
    /// splitting target.spelling (gate BE R5).
    std::vector<std::string> target_components { };
    // No data type was written (the frontend's Type::implicit_type); the
    // target spelling is then a placeholder, not a type name.
    bool implicit { };
    // The data type was written as a type identifier (a typedef, class,
    // type parameter or package-scoped name, IEEE 1800-2023 6.18, 8.25,
    // 26.3), so the target spelling is a name a later scope can resolve;
    // a keyword or inline type (`void`, `logic [3:0]`) is not named.
    bool named { };
    // A class written through a typedef (`c_t::f()`, `p::c_t h`; IEEE
    // 1800-2023 6.18): the target is that typedef, whose type gives the
    // class and actuals (named_class_type, owner_class_type).
    bool through_typedef { };
    // A type selected from a class written with an empty actual list
    // (`C#()::t`), or that class as its owner: C's default specialization,
    // where `C::t` in C names the running one (IEEE 1800-2023 8.25.1).
    bool default_specialization { };
    std::optional<TypeForm> value_form;
    std::string class_identity;
    bool virtual_interface { };
    std::string interface_type;
    std::string interface_modport;
    std::vector<ActualAssociation> interface_parameter_actuals;
    std::string systemverilog_net_type;
    // The built-in net type `systemverilog_net_type` names (IEEE 1800-2023 6.7);
    // `none` when it is empty or names a user-defined nettype (6.6.7).
    support::SystemVerilogNetKind net_type_kind { support::SystemVerilogNetKind::none };
    // The built-in data type (IEEE 1800-2023 6.11-6.17) and net type (6.7)
    // a keyword target spelling names; `none` for a named or inline type.
    // A typedef chain is followed by the resolver, never by spelling.
    support::SystemVerilogBuiltinType builtin {
        support::SystemVerilogBuiltinType::none };
    support::SystemVerilogNetKind net_kind {
        support::SystemVerilogNetKind::none };
    // The std package class (IEEE 1800-2023 9.7, 15.3, 15.4, 8.30) the
    // type names, carried from the parser; `none` for every other type.
    support::SystemVerilogStandardClass standard_class {
        support::SystemVerilogStandardClass::none };
    // An `interconnect` net (IEEE 1800-2023 6.6.8); VPI publishes it as an
    // interconnect net or array (37.24).
    bool systemverilog_interconnect { };
    std::string systemverilog_resolution_function;
    std::optional<PackedRange> packed_range;
    // Every packed dimension, outermost first, when there is more than one
    // (`logic [3:0][7:0]`); packed_range is then their flattened range.
    std::vector<PackedRange> packed_dimensions;
    bool signed_value { };
    std::optional<TypeForm> container_form;
    std::optional<ExpressionId> queue_maximum;
    // Keep the identity reference for existing consumers and carry the full
    // scalar shape separately for queries that need index width/sign details.
    std::optional<semantic::TypeReference> associative_index;
    // Only associative arrays carry it; out of line, it keeps every other
    // type reference (declarations, members, profiles) small.
    support::RareOptional<AssociativeIndexTypeReference>
        associative_index_metadata;
    std::vector<PackedRange> unpacked_dimensions;
    std::vector<TypeReference> container_element_types;
    std::optional<std::uint64_t> executable_width;
    bool four_state { };
    std::uint64_t source_order { };
    // `type(expression)` used as a data type: the type of the expression
    // (IEEE 1800-2017 6.23), resolved in each specialization.
    std::optional<ExpressionId> type_of;
    // Whether the reference names a type: by a written name, or by the type
    // operator `type(...)` (which leaves the spelling empty).
    [[nodiscard]] bool names_type() const noexcept
    {
        return !target.spelling.empty() || type_of.has_value();
    }
    // Whether a parameter of this type takes the type of its value: neither a
    // data type nor a range was written (IEEE 1800-2023 6.20.2).
    [[nodiscard]] bool type_of_value() const noexcept
    {
        return implicit && !packed_range;
    }
    // The specialization a parameterized class-handle type denotes once its
    // actuals are bound (IEEE 1800-2017 8.25); set by class specialization,
    // empty in source HIR.
    std::string class_specialization;
    // packed_range (and packed_dimensions) are dimensions declared over the
    // named target whose shape is selected later, such as a type parameter's
    // (`T [1:0]`, IEEE 1800-2023 7.4.1): they come before the target's own.
    bool packed_over_named_type { };
    // The named type whose packed dimensions were composed into this
    // reference (`nib_t [1:0]`, IEEE 1800-2023 7.4.1); composing leaves a
    // bare `logic`/`bit` vector, and this keeps the name for VPI typespecs
    // (37.25). Unset when nothing was composed or the target stayed.
    semantic::TypeReference composed_over;
    /// The identifiers of composed_over's name when it was written with
    /// `::` (`p::nib_t [1:0]`); empty otherwise (gate BE R5).
    std::vector<std::string> composed_over_components { };
    // The identifier before the last `::` of a scoped type name (`A::q_t`,
    // IEEE 1800-2023 8.23, 8.25.1) as the parser read it: the class or
    // package the type is selected from; empty for a type that is not
    // scoped.
    std::string class_scope;
    // What the qualifier of a scoped type name denotes, set by analysis on
    // every scoped type name it binds (gate BD2 K3): the type parameter of
    // `V::t`, the class of `C::t`.
    ScopeQualifier qualifier;
    // For a scoped type name `X::t` whose qualifier X analysis found to be a
    // class, a class specialization or a typedef of a class type (`C::t`,
    // `C#(A)::t`, `c_t::t`, `q_t::c_t::t`; IEEE 1800-2023 6.18, 8.23,
    // 8.25.1): the type X denotes, as X is written, with its own qualifier
    // and owner and the actuals written on the name; the shape of a static
    // selection's owner (Expression::class_owner). The class specialization
    // t is selected from is the one this type denotes. Empty for any other
    // type; at most one element.
    std::vector<TypeReference> class_owner;
    // `signed` or `unsigned` was written without a type or range: a
    // parameter's value takes signed_value as its signing (6.20.2).
    bool signing_written { };
    // The class unit this type was resolved in (ClassScopeUnit above); empty
    // in compiled HIR and never stored.
    ClassScopeUnit class_scope_unit;

    friend bool operator==(
        const TypeReference&, const TypeReference&) = default;
};

/// Whether a type reference is a built-in data type written as its keyword
/// (IEEE 1800-2023 6.11), whose spelling no declaration names.
[[nodiscard]] inline bool names_builtin_type(const TypeReference& type) noexcept
{
    return type.builtin != support::SystemVerilogBuiltinType::none;
}

/// The written name of a type reference: target_components when it was
/// written with `::`, else its spelling as one identifier (gate BE R5).
[[nodiscard]] inline support::ScopedName type_target_path(const TypeReference& type)
{
    if (!type.target_components.empty()) {
        return support::ScopedName { type.target_components };
    }
    return type.target.spelling.empty()
        ? support::ScopedName { }
        : support::scoped_name(type.target.spelling);
}

/// The written name of the type a reference was composed over: its
/// components when written with `::`, else its spelling as one identifier.
[[nodiscard]] inline support::ScopedName composed_over_path(const TypeReference& type)
{
    if (!type.composed_over_components.empty()) {
        return support::ScopedName { type.composed_over_components };
    }
    return type.composed_over.spelling.empty()
        ? support::ScopedName { }
        : support::scoped_name(type.composed_over.spelling);
}

/// Name a type reference's target by one identifier (a declaration's own
/// name, a width): its spelling, no components (gate BE R5).
inline void set_type_target_identifier(TypeReference& type, std::string identifier)
{
    type.target.spelling = std::move(identifier);
    type.target_components.clear();
}

/// Name a type reference's target by the identifiers `path`.
inline void set_type_target_path(TypeReference& type, const support::ScopedName& path)
{
    type.target.spelling = support::spelled(path);
    type.target_components.clear();
    if (path.scoped()) {
        type.target_components = path.components;
    }
}

// Makes `reference` the built-in data type `kind` (IEEE 1800-2023
// 6.11-6.17): its keyword spelling and its kind together.
inline void set_builtin_type(
    TypeReference& reference, const support::SystemVerilogBuiltinType kind)
{
    reference.target.spelling
        = std::string { support::systemverilog_builtin_type_name(kind) };
    reference.target_components.clear();
    reference.builtin = kind;
}

/// A container of class handles whose elements are containers themselves
/// (`C q[int][bit]`, IEEE 1800-2017 7.4.5, 7.8): an object holds it as a
/// nested value container of 64-bit handles.
[[nodiscard]] inline bool nested_class_handle_container(
    const TypeReference& type) noexcept
{
    return !type.class_identity.empty() && type.container_form
        && type.container_element_types.size() == 1U
        && type.container_element_types.front().container_form;
}

enum class ActualKind : std::uint8_t {
    expression,
    type,
    default_value,
    open,
};

enum class UnconnectedDrive : std::uint8_t {
    none,
    pull_zero,
    pull_one,
};

struct ActualAssociation {
    std::optional<std::string> formal;
    ActualKind kind { ActualKind::expression };
    std::optional<ExpressionId> expression;
    std::optional<TypeReference> type;
    SourceSpanId source;

    friend bool operator==(
        const ActualAssociation&, const ActualAssociation&) = default;
};

/// The association of a parameter value assignment list that binds the
/// formal at `position` of its parameter port list, whose declaration is
/// named `name` (IEEE 1800-2023 23.10.2): a named association binds the
/// formal it names (23.10.2.2), an ordered one the formal at its position
/// (23.10.2.1). nullptr when the list leaves the formal at its default.
[[nodiscard]] inline const ActualAssociation* parameter_actual(
    const std::vector<ActualAssociation>& actuals, const std::size_t position,
    const std::string_view name) noexcept
{
    for (std::size_t index = 0U; index < actuals.size(); ++index) {
        const auto& actual = actuals[index];
        if (actual.formal && !actual.formal->empty() ? *actual.formal == name
                                                     : index == position) {
            return &actual;
        }
    }
    return nullptr;
}

inline AssociativeIndexTypeReference make_associative_index_metadata(
    const TypeReference& type)
{
    AssociativeIndexTypeReference output;
    output.target = type.target;
    output.value_form = type.value_form;
    output.class_identity = type.class_identity;
    output.virtual_interface = type.virtual_interface;
    output.interface_type = type.interface_type;
    output.interface_modport = type.interface_modport;
    output.systemverilog_net_type = type.systemverilog_net_type;
    output.net_type_kind = type.net_type_kind;
    output.systemverilog_resolution_function
        = type.systemverilog_resolution_function;
    output.packed_range = type.packed_range;
    output.packed_dimensions = type.packed_dimensions;
    output.signed_value = type.signed_value;
    output.container_form = type.container_form;
    output.unpacked_dimensions = type.unpacked_dimensions;
    output.executable_width = type.executable_width;
    output.four_state = type.four_state;
    output.source_order = type.source_order;
    output.builtin = type.builtin;
    output.target_components = type.target_components;
    return output;
}

inline TypeReference type_reference_from_associative_index_metadata(
    const AssociativeIndexTypeReference& type)
{
    TypeReference output;
    output.target = type.target;
    output.value_form = type.value_form;
    output.class_identity = type.class_identity;
    output.virtual_interface = type.virtual_interface;
    output.interface_type = type.interface_type;
    output.interface_modport = type.interface_modport;
    output.systemverilog_net_type = type.systemverilog_net_type;
    output.net_type_kind = type.net_type_kind;
    output.systemverilog_resolution_function
        = type.systemverilog_resolution_function;
    output.packed_range = type.packed_range;
    output.packed_dimensions = type.packed_dimensions;
    output.signed_value = type.signed_value;
    output.container_form = type.container_form;
    output.unpacked_dimensions = type.unpacked_dimensions;
    output.executable_width = type.executable_width;
    output.four_state = type.four_state;
    output.source_order = type.source_order;
    output.builtin = type.builtin;
    output.target_components = type.target_components;
    return output;
}

struct Instance {
    InstanceId id;
    ScopeId scope;
    Name target;
    std::string name;
    bool anonymous { };
    bool udp { };
    std::vector<std::int64_t> array_indices;
    std::vector<ActualAssociation> parameters;
    std::vector<ActualAssociation> ports;
    std::optional<Delay> udp_delay;
    // Instance-array bounds evaluated during elaboration when they are not
    // literals; array_indices is then empty.
    std::optional<ExpressionId> array_left;
    std::optional<ExpressionId> array_right;
    // The leading dimensions of a multidimensional instance array, outermost
    // first.
    std::vector<std::pair<ExpressionId, ExpressionId>> outer_array_ranges { };
    std::optional<std::uint8_t> drive_zero;
    std::optional<std::uint8_t> drive_one;
    UnconnectedDrive unconnected_drive { UnconnectedDrive::none };
    SourceSpanId source;
    OriginId origin;
};

enum class ClassVisibility : std::uint8_t {
    public_access,
    protected_access,
    local_access,
};

enum class ClassRandomKind : std::uint8_t {
    none,
    rand,
    randc,
};

enum class ClassLifetime : std::uint8_t {
    inherited,
    static_lifetime,
    automatic,
};

enum class ClassMethodKind : std::uint8_t {
    constructor,
    function,
    task,
};

/// Source-normalized expression forms admitted by the executable
/// SystemVerilog constraint subset. Name and type bindings remain empty
/// until specialization-aware constraint resolution.
enum class ConstraintExpressionKind : std::uint8_t {
    invalid,
    name,
    integer_literal,
    boolean_literal,
    logic_literal,
    string_literal,
    unary,
    binary,
    conditional,
    call,
    index,
    slice,
    concatenation,
    replication,
    assignment_pattern,
    inside_set,
    inside_range,
    distribution,
    distribution_item,
    soft,
    constraint_block,
    implication,
    conditional_constraint,
    foreach_constraint,
    solve_before,
    solve_list,
    unique_constraint,
};

enum class ConstraintReferenceKind : std::uint8_t {
    property,
    parameter,
    local_variable,
    method,
    // A variable declared in the enclosing module, interface, program,
    // package or compilation unit. A constraint reads it as a state variable
    // whose value at the randomize call is fixed during the solve (IEEE
    // 1800-2017 18.5, 18.4).
    state,
};

struct ConstraintBinding {
    ConstraintReferenceKind kind { ConstraintReferenceKind::property };
    std::string specialization_identity;
    std::string canonical_identity;
    TypeReference type;
    std::string constant_value;
    // The unit-scope declaration a `state` binding reads.
    std::optional<DeclarationId> declaration;
    // A property binding's path (`h.m`, 18.5.9): the canonical identity of
    // each class property it passes through, in order; structure members
    // after a property are not listed. Readers take them from here, never
    // by splitting canonical_identity (gate BE R5).
    std::vector<std::string> property_path { };
};

struct ConstraintExpression {
    ConstraintExpressionKind kind { ConstraintExpressionKind::invalid };
    std::string text;
    // The identifiers of a name written with `::` (`C::p`), as on
    // Name::components; empty otherwise. selects_member: members are
    // selected after them (`C::h.m`) (gate BE R5).
    std::vector<std::string> name_components { };
    bool selects_member { };
    // A synthesized call (a cast, a container method): its kind and payload,
    // with an empty text, as on Expression.
    support::ExpressionMarker marker { support::ExpressionMarker::none };
    std::string marker_argument;
    // As Expression::builtin_method.
    support::BuiltinMethod builtin_method { support::BuiltinMethod::none };
    // As Expression::call_kind.
    CallKind call_kind { CallKind::user };
    // As Expression::system_tf.
    support::SystemTf system_tf { support::SystemTf::none };
    // A cast `T'(e)` (6.24.1): what T is. A cast to a typedef of a packed
    // integral type is resolved to signed_type/unsigned_type with the width
    // in marker_argument.
    support::SystemVerilogCastTarget cast_target {
        support::SystemVerilogCastTarget::none
    };
    support::SystemVerilogBuiltinType cast_builtin {
        support::SystemVerilogBuiltinType::none
    };
    std::string resolved_identity;
    SourceSpanId source;
    std::vector<ConstraintExpression> operands;
    std::vector<ConstraintBinding> bindings;
};

struct ClassParameter {
    DeclarationId declaration;
    std::string name;
    bool type_parameter { };
    std::optional<TypeReference> type;
    std::optional<TypeReference> default_type;
    std::optional<ExpressionId> default_value;
    SourceSpanId source;
    OriginId origin;
    ResidualDependencies dependencies;
    /// The interned `name` (IEEE 1800-2023 5.6; owner 11-19).
    support::SymbolId symbol { };
};

struct ClassRelation {
    std::string name;
    // name's identifiers when written with `::` (`p::B`); empty otherwise
    // (gate BE R5).
    std::vector<std::string> name_components { };
    std::string declaration_identity;
    std::vector<ActualAssociation> actuals;
    // The arguments of `extends B(args)` (8.17), in source order, and the
    // formal each names ("" when positional).
    std::vector<ExpressionId> constructor_arguments;
    std::vector<std::string> constructor_argument_names;
    SourceSpanId source;
    OriginId origin;
    ResidualDependencies dependencies;
    // The typedef the clause names the class through (`extends c_t`, IEEE
    // 1800-2023 6.18, 8.13); its type gives the actuals
    // (relation_class_actuals).
    std::optional<TypeReference> named_type { };
};

struct ClassProperty {
    DeclarationId declaration;
    std::string name;
    std::string canonical_identity;
    std::string owner_identity;
    TypeReference type;
    std::optional<ExpressionId> initializer;
    ClassVisibility visibility { ClassVisibility::public_access };
    ClassRandomKind random_kind { ClassRandomKind::none };
    bool static_storage { };
    bool constant { };
    bool parameter { };
    SourceSpanId source;
    OriginId origin;
    ResidualDependencies dependencies;
    // The property's role in the governed UVM library (none outside it).
    support::UvmRole uvm_role { };
    /// The interned `name` (IEEE 1800-2023 5.6; owner 11-19).
    support::SymbolId symbol { };
};

struct ClassMethod {
    DeclarationId declaration;
    std::string name;
    std::string canonical_identity;
    std::string owner_identity;
    std::string profile_identity;
    ClassMethodKind kind { ClassMethodKind::function };
    ClassVisibility visibility { ClassVisibility::public_access };
    ClassLifetime lifetime { ClassLifetime::inherited };
    bool static_method { };
    bool virtual_method { };
    bool pure { };
    bool final_method { };
    bool external { };
    bool out_of_block_definition { };
    bool defined { true };
    SourceSpanId source;
    OriginId origin;
    ResidualDependencies dependencies;
    // The method's role in the governed UVM library (none outside it).
    support::UvmRole uvm_role { };
    /// The interned `name` (IEEE 1800-2023 5.6; owner 11-19).
    support::SymbolId symbol { };
};

struct ClassConstraint {
    std::string name;
    std::string canonical_identity;
    std::string owner_identity;
    ClassVisibility visibility { ClassVisibility::public_access };
    std::vector<ConstraintExpression> expressions;
    bool static_constraint { };
    bool pure { };
    bool external { };
    bool defined { true };
    SourceSpanId source;
    OriginId origin;
};

struct ComposedClassConstraint {
    std::string name;
    std::string selected_identity;
    std::string overridden_identity;
    // The owner_identity of the selected / overridden constraint: the class
    // declaring it, never split from its identity (gate BE R5).
    std::string selected_owner;
    std::string overridden_owner;
    bool overrides { };
    bool override_legal { true };
    bool mode_enabled { true };
};

struct CovergroupDeclaration;

/// One flattened class declaration. Declared members retain their exact
/// owner while base_declaration_identity records the inherited ownership edge;
/// later composition can therefore walk base-to-derived without copying or
/// renaming source declarations.
struct ClassDeclaration {
    ScopeId scope;
    std::string name;
    std::string canonical_identity;
    /// The identifiers canonical_identity spells (library, unit or package,
    /// enclosing classes, the class's own name) and those of
    /// enclosing_identity; readers take the parts from here, never by
    /// splitting the identities (gate BE R5).
    std::vector<std::string> identity_components { };
    std::vector<std::string> enclosing_components { };
    /// Stable structural discriminator for declarations in mutually exclusive
    /// generate alternatives which intentionally share one logical scope.
    std::string alternative_discriminator;
    std::string enclosing_identity;
    std::string base_declaration_identity;
    std::vector<ClassParameter> parameters;
    std::optional<ClassRelation> base;
    std::vector<ClassRelation> extended_interfaces;
    std::vector<ClassRelation> implemented_interfaces;
    std::vector<DeclarationId> type_aliases;
    std::vector<ClassProperty> properties;
    std::vector<ClassMethod> methods;
    std::vector<ClassConstraint> constraints;
    std::vector<ComposedClassConstraint> composed_constraints;
    std::vector<CovergroupDeclaration> covergroups;
    std::vector<DeclarationId> member_declarations;
    std::vector<std::string> nested_class_identities;
    std::optional<DeclarationId> generate_owner;
    ClassLifetime lifetime { ClassLifetime::inherited };
    bool virtual_class { };
    bool interface_class { };
    bool forward_declaration { };
    std::optional<std::string> end_name;
    SourceSpanId source;
    OriginId origin;
    ResidualDependencies dependencies;
    // The class's role in the governed UVM library (none outside it),
    // recorded on the frontend declaration (support::UvmRole).
    support::UvmRole uvm_role { };
    /// The interned `name` (IEEE 1800-2023 5.6; owner 11-19).
    support::SymbolId symbol { };
};

struct PackedMember {
    std::string name;
    /// The interned `name` (IEEE 1800-2023 5.6), set when the HIR is built
    /// (intern_names): elaboration finds a member by it (gate BE H6).
    support::SymbolId symbol { };
    TypeReference type;
    std::uint64_t lsb_offset { };
    SourceSpanId source;
    std::optional<ExpressionId> initializer;
    // Declared rand or randc in an unpacked structure (IEEE 1800-2017 18.4).
    bool random { };
};

struct ContainerType {
    TypeForm form { TypeForm::dynamic_array };
    std::optional<ExpressionId> queue_maximum;
    std::optional<TypeReference> associative_index;
    std::vector<PackedRange> static_dimensions;
    SourceSpanId source;
};

struct EnumerationLiteral {
    DeclarationId declaration;
    ValueId declared_value;
    std::string name;
    std::optional<ExpressionId> value;
    SourceSpanId source;
};

struct TypeDefinition {
    TypeId id;
    DeclarationId declaration;
    TypeForm form { TypeForm::unresolved };
    std::string name;
    TypeReference base;
    std::vector<PackedMember> members;
    std::vector<EnumerationLiteral> enumeration_literals;
    std::optional<ContainerType> container;
    std::string resolution_function;
    // The function a user-defined nettype names (`nettype T n with f;`,
    // IEEE 1800-2023 6.6.7) as a name expression of the nettype's scope, so
    // analysis selects it and the linker keeps a package function's
    // selection; none without `with`.
    std::optional<ExpressionId> resolution_function_name;
    SourceSpanId source;
    OriginId origin;
};

/// Whether `type` names packed dimensions over another named type
/// (`typedef s_t [1:0] t;`, IEEE 1800-2023 7.4.1): its form and members are
/// those of the element, and its shape is its base's.
[[nodiscard]] inline bool declares_named_packed_array(
    const TypeDefinition& type) noexcept
{
    return type.base.composed_over.target.valid();
}

struct CallableProfile {
    bool function { };
    TypeReference return_type;
    std::vector<DeclarationId> formals;
    Lifetime lifetime { Lifetime::implicit };
    // An `extern` prototype of an interface subroutine, whose body a module
    // exports through a modport, and the `extern forkjoin task` form that
    // several modules may export (IEEE 1800-2023 25.7.3).
    bool extern_prototype { };
    bool extern_forkjoin { };
    // The role of a callable the parser generates for a unit's DPI export
    // service.
    support::DpiExportCallableRole dpi_export_role {
        support::DpiExportCallableRole::none };
};

struct Declaration {
    DeclarationId id;
    ScopeId scope;
    DeclarationForm form { DeclarationForm::variable };
    std::string name;
    SourceSpanId source;
    OriginId origin;
    std::optional<TypeId> declared_type;
    std::optional<ValueId> declared_value;
    std::optional<TypeReference> type;
    support::RareOptional<TypeReference> default_type;
    std::optional<ExpressionId> initializer;
    support::RareOptional<Delay> delay;
    std::optional<std::uint8_t> drive_zero;
    std::optional<std::uint8_t> drive_one;
    std::optional<std::uint8_t> charge_strength;
    support::RareOptional<Delay> charge_decay;
    Direction direction { Direction::unknown };
    bool const_reference { };
    bool static_reference { };
    std::string interface_type;
    std::string modport;
    Lifetime lifetime { Lifetime::implicit };
    std::optional<ScopeId> nested_scope;
    support::RareOptional<CallableProfile> callable;
    std::vector<DeclarationId> children;
    std::vector<StatementId> statements;
    // An unpacked array value parameter, kept as a constant container
    // variable, that a parameter association may override (6.20.2).
    bool array_parameter { };
    // An unpacked array local parameter, kept the same way.
    bool array_local_parameter { };
    // A `localparam type`: not a formal of a parameter association list
    // (IEEE 1800-2017 23.10.1).
    bool local_type_parameter { };
    // A hidden parameter that carries a parameter of the interface connected
    // to an interface port: the port and the parameter's name in the
    // interface; empty on every other declaration.
    std::string interface_port;
    std::string interface_member;
    // The role in the governed UVM library of a declaration of its package
    // (none outside it).
    support::UvmRole uvm_role { };
    // A net or variable the frontend generated for an assertion construct
    // (IEEE 1800-2023 16): no VPI object.
    bool synthesized { };
    // The variable a pattern identifier (`.v`) declares implicitly for the
    // matched case item or if statement (IEEE 1800-2023 12.6): its type and
    // value are the matched member's, bound by the match; no storage.
    bool pattern_variable { };
    // The parser-token order from which on an object or function is declared
    // under its name (6.21, 23.9), comparable with Name::source_order in its
    // unit; zero is unknown.
    std::uint64_t declared_order { };
    /// The interned `name` (IEEE 1800-2023 5.6), set by the builders'
    /// declaration index and intern_names.
    support::SymbolId symbol { };
};

/// A type name for a type declaration a reader already holds (a typedef or
/// a type parameter, IEEE 1800-2023 6.18, 6.20.3), carrying what analysis
/// stores for such a name (gate BD2 K3): a typedef's type as the target, a
/// type parameter as the qualifier. The resolver then selects that
/// declaration and never looks the spelling up.
[[nodiscard]] inline TypeReference named_type_reference(
    const Declaration& declaration)
{
    TypeReference named;
    set_type_target_identifier(named, declaration.name);
    if (declaration.form == DeclarationForm::type_parameter) {
        named.qualifier.analyzed = true;
        named.qualifier.type_parameter = declaration.id;
    } else if (declaration.declared_type) {
        named.target.target = *declaration.declared_type;
    }
    return named;
}

// A named constant usable as a casting size: a parameter, a local
// parameter, or a class parameter kept as a constant property (IEEE
// 1800-2017 6.24.1, 8.25).
[[nodiscard]] inline bool is_size_constant_declaration(
    const Declaration& declaration) noexcept
{
    return declaration.form == DeclarationForm::parameter
        || declaration.form == DeclarationForm::local_parameter
        || (declaration.form == DeclarationForm::variable
            && declaration.array_local_parameter
            && declaration.initializer.has_value());
}

struct Export {
    Name package;
    std::optional<Name> member;
    bool wildcard { };
    SourceSpanId source;
};

struct Alias {
    std::vector<ExpressionId> terminals;
    SourceSpanId source;
    OriginId origin;
};

struct LetPort {
    std::string name;
    std::optional<TypeReference> type;
    std::optional<ExpressionId> default_value;
    SourceSpanId source;
};

struct LetDeclaration {
    std::string name;
    std::vector<LetPort> ports;
    ExpressionId expression;
    SourceSpanId source;
    OriginId origin;
};

struct ModportMember {
    ModportMemberKind kind { ModportMemberKind::signal };
    Name name;
    Direction direction { Direction::unknown };
    SourceSpanId source;
    // The port-visible name of a modport expression `.alias(name)`
    // (IEEE 1800-2017 25.5.4); empty for an ordinary member.
    std::string alias { };
    // A modport expression naming an object of a nested interface instance
    // (`.w(inner.val)`, 25.5.4): the name expression analysis records as a
    // hierarchical name (23.6).
    std::optional<ExpressionId> expression { };
};

struct Modport {
    DeclarationId declaration;
    std::string name;
    std::vector<ModportMember> members;
    SourceSpanId source;
    OriginId origin;
};

struct GenerateChoice {
    ExpressionId left;
    std::optional<ExpressionId> right;
    bool descending { };
    SourceSpanId source;
};

struct GenerateAlternative {
    ScopeId scope;
    std::string label;
    std::string alternative_discriminator;
    std::vector<GenerateChoice> choices;
    std::vector<std::string> class_declarations;
    bool is_default { };
    SourceSpanId source;
};

struct DefparamPathSegment {
    std::string name;
    std::vector<ExpressionId> indices;
    SourceSpanId source;
};

struct Defparam {
    std::vector<DefparamPathSegment> path;
    ExpressionId value;
    SourceSpanId source;
    OriginId origin;
    ResidualDependencies dependencies;
};

struct ClockingSkew {
    EdgeKind edge { EdgeKind::any };
    std::optional<Delay> delay;
    bool one_step { };
    SourceSpanId source;
};

struct ClockingSignal {
    Name name;
    Direction direction { Direction::unknown };
    std::optional<ClockingSkew> skew;
    std::optional<ClockingSkew> output_skew;
    std::optional<ExpressionId> expression;
    SourceSpanId source;
};

struct ClockingBlock {
    std::string name;
    std::vector<Sensitivity> event;
    std::optional<ClockingSkew> default_input_skew;
    std::optional<ClockingSkew> default_output_skew;
    std::vector<ClockingSignal> signals;
    SourceSpanId source;
    OriginId origin;
    // A `global clocking` declaration (IEEE 1800-2023 14.14).
    bool global { };
};

enum class PrimitiveKind : std::uint8_t {
    gate,
    switch_device,
    pull,
    udp,
};

enum class PrimitiveTerminalDirection : std::uint8_t {
    output,
    inout,
    input,
};

struct PrimitiveTerminal {
    PrimitiveTerminalDirection direction {
        PrimitiveTerminalDirection::input
    };
    std::optional<ExpressionId> expression;
};

/// One built-in primitive or UDP instance of a scope (IEEE 1800-2023 28, 29,
/// 37.35). A gate, switch or pull instance array has one record per element.
/// A UDP instance refers to its Instance record and leaves the terminals to
/// that record's port associations. Records of one scope are in source order
/// of `source`.
struct PrimitiveInstance {
    PrimitiveKind kind { PrimitiveKind::gate };
    // The primitive keyword, or the UDP name.
    std::string keyword;
    // Empty for an unnamed instance.
    std::string name;
    bool array_member { };
    std::int64_t array_index { };
    std::int64_t array_left { };
    std::int64_t array_right { };
    std::vector<PrimitiveTerminal> terminals;
    std::optional<Delay> delay;
    std::optional<std::uint8_t> drive_zero;
    std::optional<std::uint8_t> drive_one;
    std::optional<InstanceId> udp_instance;
    SourceSpanId source;
};

struct ConcurrentAssertion;
struct AssertionDeclaration;

struct GenerateRegion {
    DeclarationId declaration;
    ScopeId scope;
    GenerateKind kind { GenerateKind::conditional };
    std::string label;
    std::string alternative_label;
    std::string alternative_discriminator;
    std::string iterator;
    std::optional<ExpressionId> initial;
    std::optional<ExpressionId> condition;
    std::optional<ExpressionId> iteration;
    std::vector<Alias> aliases;
    std::vector<LetDeclaration> lets;
    std::vector<DeclarationId> declarations;
    std::vector<InstanceId> instances;
    std::vector<ProcessId> processes;
    std::vector<StatementId> concurrent_statements;
    std::vector<PrimitiveInstance> primitives;
    // The concurrent assertion statements of the block (IEEE 1800-2023
    // 27.3, 37.49).
    std::vector<ConcurrentAssertion> concurrent_assertions;
    // The property and sequence declarations of the block, among them the
    // ones its inline assertions name (IEEE 1800-2023 27.3).
    std::vector<AssertionDeclaration> assertion_declarations;
    std::vector<Defparam> defparams;
    std::vector<std::string> class_declarations;
    std::vector<GenerateAlternative> alternatives;
    std::vector<GenerateRegion> nested;
    // Clocking blocks of each generated scope (IEEE 1800-2023 14.3, 27.3).
    std::vector<ClockingBlock> clocking_blocks;
    // A gate instance array expanded by a loop generate (IEEE 1800-2023
    // 28.3.6): the block is no scope, its primitives are elements of the
    // array named `label`.
    bool gate_array { };
    // The declared range of that array (28.3.6), evaluated in the scope that
    // holds the array.
    std::optional<ExpressionId> gate_array_left;
    std::optional<ExpressionId> gate_array_right;
    SourceSpanId source;
    OriginId origin;
    ResidualDependencies dependencies;
};

struct BindDirective {
    Name target;
    std::vector<InstanceId> instances;
    SourceSpanId source;
    OriginId origin;
};

enum class ConfigurationRuleKind : std::uint8_t {
    instance,
    cell,
};

enum class ConfigurationSelectionKind : std::uint8_t {
    use,
    liblist,
};

struct ConfigurationDesign {
    std::string library;
    std::string cell;
    std::optional<UnitId> target;
    SourceSpanId source;
    OriginId origin;
};

struct ConfigurationRule {
    ConfigurationRuleKind kind { ConfigurationRuleKind::instance };
    ConfigurationSelectionKind selection {
        ConfigurationSelectionKind::use
    };
    std::string selector;
    std::string use_library;
    std::string use_cell;
    bool use_configuration { };
    std::vector<std::string> liblist;
    std::optional<UnitId> target;
    SourceSpanId source;
    OriginId origin;
};

struct ConfigurationDeclaration {
    std::vector<ConfigurationDesign> designs;
    std::vector<std::string> default_liblist;
    std::vector<ConfigurationRule> rules;
    SourceSpanId source;
    OriginId origin;
};

enum class SpecifyEdge : std::uint8_t {
    none,
    positive,
    negative,
    any,
};

enum class ModulePathKind : std::uint8_t {
    parallel,
    full,
};

enum class PathPolarity : std::uint8_t {
    none,
    positive,
    negative,
};

enum class PulseStyle : std::uint8_t {
    onevent,
    ondetect,
};

enum class TimingCheckKind : std::uint8_t {
    setup,
    hold,
    setup_hold,
    recovery,
    removal,
    recovery_removal,
    skew,
    time_skew,
    full_skew,
    period,
    width,
    no_change,
};

struct SpecparamDeclaration {
    std::string name;
    ExpressionId value;
    std::optional<ExpressionId> minimum;
    std::optional<ExpressionId> typical;
    std::optional<ExpressionId> maximum;
    bool path_pulse { };
    std::string path_pulse_input;
    std::string path_pulse_output;
    std::optional<ExpressionId> path_pulse_error_limit;
    std::optional<Delay> path_pulse_reject_delay;
    std::optional<Delay> path_pulse_error_delay;
    SourceSpanId source;
    OriginId origin;
};

struct ModulePathDeclaration {
    ModulePathKind kind { ModulePathKind::parallel };
    std::vector<ExpressionId> sources;
    std::vector<ExpressionId> destinations;
    SpecifyEdge source_edge { SpecifyEdge::none };
    PathPolarity polarity { PathPolarity::none };
    std::optional<ExpressionId> destination_data_source;
    std::optional<ExpressionId> condition;
    bool conditional { };
    bool ifnone { };
    std::vector<Delay> delays;
    SourceSpanId source;
    OriginId origin;
};

struct SpecifyPulseDeclaration {
    std::vector<ExpressionId> terminals;
    PulseStyle style { PulseStyle::onevent };
    bool controls_style { };
    bool show_cancelled { };
    SourceSpanId source;
    OriginId origin;
};

struct TimingCheckEvent {
    ExpressionId expression;
    SpecifyEdge edge { SpecifyEdge::none };
    std::vector<std::string> edge_descriptors;
    std::optional<ExpressionId> condition;
    SourceSpanId source;
    OriginId origin;
};

struct TimingCheckDeclaration {
    TimingCheckKind kind { TimingCheckKind::setup };
    TimingCheckEvent reference_event;
    std::optional<TimingCheckEvent> data_event;
    std::vector<ExpressionId> limits;
    std::vector<Delay> normalized_limits;
    std::optional<ExpressionId> threshold;
    std::optional<Delay> normalized_threshold;
    std::optional<ExpressionId> notifier;
    std::optional<ExpressionId> timestamp_condition;
    std::optional<ExpressionId> timecheck_condition;
    std::optional<ExpressionId> delayed_reference;
    std::optional<ExpressionId> delayed_data;
    std::optional<ExpressionId> event_based_flag;
    std::optional<ExpressionId> remain_active_flag;
    SourceSpanId source;
    OriginId origin;
};

struct TimingRecord {
    std::vector<SpecparamDeclaration> specparams;
    std::vector<ModulePathDeclaration> module_paths;
    std::vector<SpecifyPulseDeclaration> pulse_declarations;
    std::vector<TimingCheckDeclaration> timing_checks;
    SourceSpanId source;
    OriginId origin;
};

enum class UdpLevel : std::uint8_t {
    zero,
    one,
    unknown,
    dont_care,
    binary,
};

enum class UdpEdge : std::uint8_t {
    none,
    rising,
    falling,
    positive,
    negative,
    any,
    explicit_edge,
};

enum class UdpOutput : std::uint8_t {
    zero,
    one,
    unknown,
    no_change,
};

struct UdpInputPattern {
    UdpLevel level { UdpLevel::unknown };
    UdpEdge edge { UdpEdge::none };
    UdpLevel previous { UdpLevel::unknown };
    UdpLevel current { UdpLevel::unknown };
    SourceSpanId source;
};

struct UdpTableRow {
    std::vector<UdpInputPattern> inputs;
    std::optional<UdpLevel> current_state;
    UdpOutput output { UdpOutput::unknown };
    SourceSpanId source;
};

struct UdpDeclaration {
    Language language { Language::verilog };
    std::string standard;
    std::string compatibility_profile;
    std::string library;
    std::string name;
    std::string output;
    std::vector<std::string> inputs;
    bool sequential { };
    bool output_register { };
    std::optional<UdpOutput> initial_output;
    std::vector<UdpTableRow> rows;
    std::string time_unit;
    std::string time_precision;
    SourceSpanId source;
    OriginId origin;
};

/// Owning metadata budget for one compiled UDP table. This is a host resource
/// guard rather than an IEEE 1364 terminal- or row-count limit.
inline constexpr std::size_t maximum_udp_table_storage_bytes
    = 256U * 1024U * 1024U;

[[nodiscard]] bool udp_table_within_resource_budget(
    std::size_t input_count, std::size_t row_count) noexcept;

/// Validate a parser-independent UDP declaration before it crosses a
/// compiled-HIR serialization or linking boundary.
[[nodiscard]] bool udp_declaration_well_formed(
    const UdpDeclaration& declaration) noexcept;

struct SourceToken {
    std::uint16_t kind { };
    std::string text;
    SourceSpanId source;
    GeneratedTextKind generated_text { GeneratedTextKind::none };
    // The data-type keyword the parser read on this token (frontend::Token's
    // fields of the same names).
    support::SystemVerilogBuiltinType builtin {
        support::SystemVerilogBuiltinType::none };
    support::SystemVerilogTypeWord type_word {
        support::SystemVerilogTypeWord::none };
};

enum class CovergroupOwnerKind : std::uint8_t {
    design_unit,
    class_declaration,
};

enum class CovergroupSamplingKind : std::uint8_t {
    event,
    with_function_sample,
};

enum class CovergroupOptionScope : std::uint8_t {
    instance,
    type,
};

enum class CoverageItemKind : std::uint8_t {
    coverpoint,
    cross,
};

enum class CoverageReferenceKind : std::uint8_t {
    constructor_formal,
    sample_formal,
    owner_object,
    coverpoint,
    qualified,
};

enum class CoverageBinKind : std::uint8_t {
    regular,
    ignore,
    illegal,
};

enum class CoverageBinSelection : std::uint8_t {
    explicit_selection,
    automatic,
    default_selection,
    default_sequence,
};

enum class CoverageTransitionRepetitionKind : std::uint8_t {
    none,
    consecutive,
    goto_repetition,
    nonconsecutive,
};

enum class CoverageScalarKind : std::uint8_t {
    none,
    short_real,
    real,
    realtime,
    time,
    chandle,
};

struct CovergroupFormal {
    Direction direction { Direction::unknown };
    bool const_reference { };
    std::vector<SourceToken> type_tokens;
    std::string name;
    SourceSpanId name_source;
    std::vector<SourceToken> default_tokens;
    SourceSpanId source;
};

struct CovergroupSampling {
    CovergroupSamplingKind kind { CovergroupSamplingKind::event };
    std::vector<SourceToken> tokens;
    std::vector<CovergroupFormal> formals;
    SourceSpanId source;
};

struct CovergroupOptionAssignment {
    CovergroupOptionScope scope { CovergroupOptionScope::instance };
    std::string name;
    SourceSpanId name_source;
    std::vector<SourceToken> value_tokens;
    std::optional<std::uint64_t> evaluated_value;
    std::optional<std::uint64_t> evaluated_real_bits;
    std::optional<std::string> evaluated_text;
    bool inherited { };
    SourceSpanId source;
};

struct CoverageReference {
    CoverageReferenceKind kind { CoverageReferenceKind::owner_object };
    Name target;
    std::vector<SourceToken> tokens;
    SourceSpanId source;
};

struct CoverageCrossOperand {
    Name target;
    std::vector<SourceToken> tokens;
    std::optional<std::uint64_t> resolved_declaration_index;
    bool implicit_coverpoint { };
    SourceSpanId source;
};

struct CoverageBinValue {
    std::vector<SourceToken> tokens;
    std::optional<std::int64_t> exact_value;
    std::optional<std::int64_t> range_left;
    std::optional<std::int64_t> range_right;
    std::uint64_t wildcard_value { };
    std::uint64_t wildcard_mask { };
    std::uint32_t width { };
    bool wildcard { };
    std::string exact_bits;
    std::string exact_unknown_bits;
    std::string range_left_bits;
    std::string range_right_bits;
    std::string wildcard_value_bits;
    std::string wildcard_mask_bits;
    bool exact_signed { };
    bool range_left_signed { };
    bool range_right_signed { };
    std::optional<std::uint64_t> exact_real_bits;
    std::optional<std::uint64_t> range_left_real_bits;
    std::optional<std::uint64_t> range_right_real_bits;
    bool range_left_inclusive { true };
    bool range_right_inclusive { true };
    // A `$` bound is the coverpoint's minimum or maximum value (19.5.1);
    // the matching bound then holds the other end.
    bool range_left_open { };
    bool range_right_open { };
    SourceSpanId source;
};

struct CoverageTransitionRepetition {
    CoverageTransitionRepetitionKind kind {
        CoverageTransitionRepetitionKind::none
    };
    std::uint32_t minimum { 1 };
    std::optional<std::uint32_t> maximum { 1 };
    SourceSpanId source;
};

struct CoverageTransitionStep {
    std::vector<CoverageBinValue> values;
    CoverageTransitionRepetition repetition;
    SourceSpanId source;
};

struct CoverageTransitionDelay {
    std::uint32_t minimum { 1 };
    std::uint32_t maximum { 1 };
    SourceSpanId source;
};

struct CoverageTransitionSequence {
    std::vector<CoverageTransitionStep> steps;
    std::vector<CoverageTransitionDelay> delays;
    SourceSpanId source;
};

struct CoverageBin {
    CoverageBinKind kind { CoverageBinKind::regular };
    CoverageBinSelection selection {
        CoverageBinSelection::explicit_selection
    };
    std::string name;
    std::uint64_t declaration_index { };
    std::string source_name;
    std::optional<std::uint64_t> array_index;
    std::optional<std::uint64_t> declared_array_size;
    bool wildcard { };
    std::vector<CoverageBinValue> values;
    std::vector<CoverageTransitionSequence> transitions;
    std::vector<SourceToken> cross_selection_tokens;
    std::vector<SourceToken> with_tokens;
    SourceSpanId with_source;
    std::vector<SourceToken> iff_tokens;
    SourceSpanId iff_source;
    std::uint32_t weight { 1 };
    std::uint32_t goal { 100 };
    std::uint64_t at_least { 1 };
    SourceSpanId source;
    OriginId origin;
};

struct CoverageItem {
    CoverageItemKind kind { CoverageItemKind::coverpoint };
    std::string name;
    SourceSpanId name_source;
    bool explicit_name { };
    std::uint64_t declaration_index { };
    std::string origin_covergroup_identity;
    bool inherited { };
    CoverageScalarKind sampled_scalar_kind { CoverageScalarKind::none };
    std::optional<std::uint64_t> effective_real_interval_bits;
    std::vector<SourceToken> expression_tokens;
    SourceSpanId expression_source;
    std::vector<CoverageCrossOperand> cross_operands;
    std::vector<SourceToken> iff_tokens;
    SourceSpanId iff_source;
    std::vector<SourceToken> body_tokens;
    SourceSpanId body_source;
    std::vector<CovergroupOptionAssignment> option_assignments;
    std::uint32_t effective_weight { 1 };
    std::uint32_t effective_goal { 100 };
    std::uint64_t effective_at_least { 1 };
    std::vector<CoverageBin> bins;
    std::vector<CoverageReference> references;
    SourceSpanId source;
    OriginId origin;
};

struct CovergroupDeclaration {
    CovergroupOwnerKind owner_kind { CovergroupOwnerKind::design_unit };
    std::string standard;
    std::string name;
    bool extends_parent { };
    std::string resolved_base_identity;
    std::string owner_identity;
    std::string canonical_identity;
    std::string specialization_identity;
    std::string runtime_identity_prefix;
    SourceSpanId name_source;
    std::vector<SourceToken> header_tokens;
    SourceSpanId header_source;
    std::vector<CovergroupFormal> formals;
    std::optional<CovergroupSampling> sampling;
    std::vector<SourceToken> body_tokens;
    SourceSpanId body_source;
    std::vector<CovergroupOptionAssignment> option_assignments;
    std::uint32_t effective_instance_weight { 1 };
    std::uint32_t effective_instance_goal { 100 };
    std::uint32_t effective_type_weight { 1 };
    std::uint32_t effective_type_goal { 100 };
    bool effective_per_instance { };
    bool effective_merge_instances { };
    bool effective_cross_retain_auto_bins { true };
    std::optional<std::uint64_t> effective_real_interval_bits;
    std::vector<CoverageItem> items;
    std::optional<std::string> end_name;
    SourceSpanId end_name_source;
    SourceSpanId source;
    OriginId origin;
};

struct CovergroupSampleCall {
    std::string declaration_identity;
    std::string instance_identity;
    std::vector<ExpressionId> actuals;
    SourceSpanId source;
};

struct CoverageBinHit {
    std::uint64_t coverage_declaration_index { };
    std::uint64_t bin_declaration_index { };
    std::string identity;
    std::optional<std::int64_t> automatic_value;
    std::string automatic_value_bits;
    std::string automatic_unknown_bits;
    std::uint32_t automatic_width { 64 };
    bool automatic_signed { };
    std::uint64_t hit_count { };
    std::uint64_t at_least { 1 };
    bool covered { };
};

struct CoverageTransitionProgress {
    std::uint64_t coverage_declaration_index { };
    std::uint64_t bin_declaration_index { };
    std::uint64_t sequence_index { };
    std::uint64_t step_index { };
    std::uint32_t repetition_count { };
    std::uint32_t samples_since_step { };
};

struct CoveragePreviousSample {
    std::uint64_t coverage_declaration_index { };
    std::int64_t value { };
    std::uint64_t unknown_mask { };
    std::uint32_t width { 64 };
    std::string value_bits;
    std::string unknown_bits;
    bool signed_value { };
};

struct CoverageCrossBinState {
    std::uint64_t coverage_declaration_index { };
    std::optional<std::uint64_t> bin_declaration_index;
    std::string identity;
    std::vector<std::string> operand_bin_identities;
    std::uint64_t hit_count { };
    std::uint64_t exclusion_count { };
    std::uint32_t weight { 1 };
    std::uint32_t goal { 100 };
    std::uint64_t at_least { 1 };
    bool covered { };
    bool excluded { };
};

struct CoverageIllegalBinReport {
    std::string bin_identity;
    std::int64_t sampled_value { };
    std::uint64_t sampled_unknown_mask { };
    std::uint32_t sampled_width { 64 };
    std::string sampled_value_bits;
    std::string sampled_unknown_bits;
    bool sampled_signed { };
    CoverageScalarKind sampled_scalar_kind { CoverageScalarKind::none };
    std::uint64_t sampled_scalar_bits { };
    SourceSpanId source;
};

struct CovergroupInstance {
    std::string name;
    ScopeId owner_scope;
    std::string owner_identity;
    std::string declaration_identity;
    std::string specialization_identity;
    std::string runtime_identity;
    std::vector<ExpressionId> constructor_actuals;
    std::vector<CovergroupOptionAssignment> initial_option_state;
    std::vector<CovergroupSampleCall> sample_calls;
    std::vector<CoverageBinHit> bin_hits;
    std::vector<CoverageTransitionProgress> transition_progress;
    std::vector<CoveragePreviousSample> previous_samples;
    std::vector<CoverageCrossBinState> cross_bin_state;
    std::vector<CoverageIllegalBinReport> illegal_bin_reports;
    bool class_member_template { };
    bool cross_inventory_initialized { };
    SourceSpanId source;
    OriginId origin;
    /// The variable of a module, interface or program the instance is
    /// declared by (IEEE 1800-2023 19.4): elaboration names each
    /// occurrence's instance from it (Q-R8-3, audit F14), never by matching
    /// the owner's `library.name` text. Unset for a class member template
    /// and a procedural construction.
    std::optional<DeclarationId> variable;
};

struct CompilationContext {
    std::string time_unit;
    std::string time_precision;
    std::string default_nettype;
    // The built-in net type `default_nettype` names (IEEE 1800-2023 22.8).
    support::SystemVerilogNetKind default_net_kind {
        support::SystemVerilogNetKind::none
    };
    bool cell { };
};

enum class ConcurrentAssertionKind : std::uint8_t {
    assertion,
    assumption,
    cover,
    restriction,
};

enum class ConcurrentAssertionForm : std::uint8_t {
    property,
    sequence,
};

enum class AssertionRegion : std::uint8_t {
    preponed,
    observed,
    reactive,
};

struct AssertionObserverPolicy {
    bool callback_on_failure { true };
    bool debugger_visible { true };
    bool trace_visible { true };
    bool coverage_enabled { true };
};

/// The operator of a published property or sequence node (IEEE 1800-2023
/// 37.52, 37.54 vpiOpType); same order as the frontend's.
enum class AssertionOperator : std::uint8_t {
    not_operator,
    overlap_imply,
    nonoverlap_imply,
    overlap_followed_by,
    nonoverlap_followed_by,
    if_operator,
    if_else,
    iff,
    implies,
    until,
    until_with,
    nexttime,
    always,
    eventually,
    accept_on,
    reject_on,
    sync_accept_on,
    sync_reject_on,
    comp_and,
    comp_or,
    cycle_delay,
    unary_cycle_delay,
    repeat,
    consecutive_repeat,
    goto_repeat,
    intersect,
    first_match,
    throughout,
    within,
};

/// An operand of a published node: another node of the tree, or an
/// expression (a boolean, condition, bound or actual).
struct AssertionTreeOperand {
    std::int32_t node { -1 };
    std::optional<ExpressionId> expression;
    // The match items of a sequence operand `(s, item, ...)`, in order: each
    // an assignment, increment, decrement or subroutine call statement (IEEE
    // 1800-2023 16.10, 37.54 vpiMatchItem).
    std::vector<StatementId> match_items;
    // The strength `strong(b)` or `weak(b)` gives a boolean leaf (16.12.2,
    // 37.52 detail 3).
    std::optional<bool> strong;
};

/// An operation or an instance of a property or sequence expression (IEEE
/// 1800-2023 37.50-37.54); the operands are in the order the standard gives.
struct AssertionTreeNode {
    // The kinds after `instance` are those of IEEE 1800-2023 37.52 and
    // 37.56: a clocked property and the clocked sequences of a multiclocked
    // sequence expression carry their clocking event, a case property holds
    // its case expression and then its case items, and a case item holds its
    // expressions and then its property (a default item the property only).
    enum class Kind : std::uint8_t {
        operation,
        instance,
        clocked_property,
        clocked_sequence,
        multiclock_sequence,
        case_property,
        case_item,
    };
    Kind kind { Kind::operation };
    AssertionOperator op { AssertionOperator::not_operator };
    bool strong { };
    bool sequence { };
    std::vector<AssertionTreeOperand> operands;
    // The declaration an instance names.
    std::string instance;
    // The clocking event of a clocked property or clocked sequence.
    std::vector<Sensitivity> clock_events;
    // The default item of a case property: it has no expression.
    bool default_item { };
    SourceSpanId source;
};

struct AssertionTree {
    std::vector<AssertionTreeNode> nodes;
    AssertionTreeOperand root;
    // One per formal of the declaration: the default value.
    std::vector<std::optional<ExpressionId>> formal_defaults;
};

struct ConcurrentAssertion {
    ConcurrentAssertionKind kind { ConcurrentAssertionKind::assertion };
    ConcurrentAssertionForm form { ConcurrentAssertionForm::property };
    std::string name;
    bool explicit_label { };
    // A statement a checker instance expanded (IEEE 1800-2023 17.2): the
    // instance and the statement's name in the checker; `name` is then
    // `instance.name`.
    std::string checker_instance;
    std::string checker_name;
    std::vector<SourceToken> property_tokens;
    bool has_pass_action { };
    std::vector<SourceToken> pass_action_tokens;
    bool has_failure_action { };
    std::vector<SourceToken> failure_action_tokens;
    AssertionRegion sampling_region { AssertionRegion::preponed };
    AssertionRegion evaluation_region { AssertionRegion::observed };
    AssertionRegion action_region { AssertionRegion::reactive };
    AssertionObserverPolicy observers;
    std::uint32_t coverage_slot { };
    SourceSpanId source;
    std::optional<SourceSpanId> label_source;
    std::optional<SourceSpanId> pass_action_source;
    std::optional<SourceSpanId> failure_action_source;
    // The pass and fail action statements, each a statement of its own
    // (IEEE 1800-2023 16.14.1, 37.50 vpiStmt and vpiElseStmt); empty for an
    // omitted action, a null statement is kept as a null statement.
    std::vector<StatementId> pass_statements;
    std::vector<StatementId> failure_statements;
    // The clocking event of an assertion in an always procedure, inferred
    // from the procedure's event control (IEEE 1800-2023 16.14.6, 37.50
    // vpiClockingEvent); empty when the assertion names its own clock or
    // sits outside a procedure.
    std::vector<Sensitivity> inferred_clock_events;
    // The clocking event and the `disable iff` condition written in the
    // body of an inline `cover sequence`, which no property declaration
    // holds (IEEE 1800-2023 16.14.3, 37.50 vpiClockingEvent and
    // vpiDisableCondition).
    std::vector<Sensitivity> inline_clock_events;
    std::optional<ExpressionId> inline_disable_condition;
    // The sequence expression of an inline `cover sequence` (37.50
    // vpiProperty: a property spec of it, 37.52 vpiPropertyExpr).
    std::optional<AssertionTree> inline_tree;
    // The property instance the assertion names (37.50 vpiProperty); empty
    // for an inline property.
    std::optional<AssertionTree> property_instance;
    OriginId origin;
};

enum class DesignProcessRegion : std::uint8_t {
    active,
    reactive,
};

struct DesignSchedulingDeclaration {
    DesignProcessRegion process_region { DesignProcessRegion::active };
    bool prototype { };
    SourceSpanId source;
};

struct StandardPackageProvenance {
    std::string revision;
    std::string declaration_identity;
};

enum class DpiDirection : std::uint8_t {
    import,
    export_declaration,
};

enum class DpiOwnerKind : std::uint8_t {
    compilation_unit,
    design_unit,
};

enum class DpiQualifier : std::uint8_t {
    none,
    pure,
    context,
};

enum class DpiCallableKind : std::uint8_t {
    function,
    task,
};

struct DpiFormal {
    Direction direction { Direction::input };
    bool const_reference { };
    std::vector<SourceToken> type_tokens;
    std::string name;
    std::vector<SourceToken> dimension_tokens;
    std::vector<SourceToken> default_tokens;
    std::vector<SourceToken> tokens;
    SourceSpanId source;
};

struct DpiResolvedFormal {
    Direction direction { Direction::input };
    TypeReference type;
    std::string name;
    bool reference { };
    SourceSpanId source;
};

struct DpiResolvedProfile {
    std::optional<TypeReference> return_type;
    std::vector<DpiResolvedFormal> formals;
    SourceSpanId callable_source;
};

struct DpiDeclaration {
    std::string standard;
    DpiDirection direction { DpiDirection::import };
    DpiOwnerKind owner_kind { DpiOwnerKind::compilation_unit };
    ScopeId owner_scope;
    std::string owner_identity;
    std::string link_name;
    DpiQualifier qualifier { DpiQualifier::none };
    DpiCallableKind callable_kind { DpiCallableKind::function };
    std::string systemverilog_name;
    std::optional<std::string> c_identifier;
    std::vector<SourceToken> return_type_tokens;
    std::vector<SourceToken> formal_tokens;
    std::vector<DpiFormal> formals;
    std::vector<SourceToken> profile_tokens;
    SourceSpanId profile_source;
    std::string linkage_name;
    // The role of a hidden import of a unit's export service; for its
    // argument and result imports, whether the export has a result and how
    // each formal of the export flows.
    support::DpiHiddenImportRole hidden_role {
        support::DpiHiddenImportRole::none };
    bool export_result { };
    std::vector<support::DpiExportFlow> export_flows;
    bool validated { };
    std::optional<DpiResolvedProfile> resolved_profile;
    std::vector<SourceToken> tokens;
    SourceSpanId source;
    OriginId origin;
};

struct DefaultClockingReference {
    Name block;
    SourceSpanId source;
    OriginId origin;
};

enum class AssertionDeclarationKind : std::uint8_t {
    sequence,
    property,
    checker,
};

enum class AssertionFormalKind : std::uint8_t {
    value,
    sequence,
    property,
    untyped,
};

struct AssertionFormal {
    AssertionFormalKind kind { AssertionFormalKind::untyped };
    Direction direction { Direction::unknown };
    bool local { };
    std::vector<SourceToken> type_tokens;
    // The named type (`t`, `p::t`) a typed formal is declared with, as
    // analysis bound it where the declaration is (IEEE 1800-2023 16.8,
    // 26.3; gate BD2 K3): its stored target, qualifier or class. Empty for
    // an untyped formal or a type written with keywords or dimensions.
    std::optional<TypeReference> type;
    std::string name;
    SourceSpanId name_source;
    std::vector<SourceToken> default_tokens;
    SourceSpanId source;
};

struct AssertionLocalVariable {
    std::vector<SourceToken> type_tokens;
    // The named type of the variable as analysis bound it, as for a formal
    // (16.10).
    std::optional<TypeReference> type;
    std::string name;
    SourceSpanId name_source;
    std::vector<SourceToken> declarator_tokens;
    std::vector<SourceToken> initializer_tokens;
    SourceSpanId source;
};

struct AssertionClock {
    std::vector<SourceToken> event_tokens;
    SourceSpanId source;
    // The clocking event as sensitivities (IEEE 1800-2023 37.50
    // vpiClockingEvent); empty when the tokens are not an event list.
    std::vector<Sensitivity> events;
};

struct AssertionDisable {
    std::vector<SourceToken> condition_tokens;
    SourceSpanId source;
    // The disable condition (37.50 vpiDisableCondition), when it is an
    // ordinary expression.
    std::optional<ExpressionId> condition;
};

enum class AssertionReferenceKind : std::uint8_t {
    formal,
    local_variable,
    design_unit_object,
    assertion_declaration,
    hierarchical,
    package,
};

struct AssertionReference {
    AssertionReferenceKind kind { AssertionReferenceKind::design_unit_object };
    Name target;
    std::vector<std::string> path;
    std::vector<SourceToken> tokens;
    SourceSpanId source;
};

enum class SequenceRepetitionKind : std::uint8_t {
    none,
    consecutive,
    nonconsecutive,
    goto_repetition,
};

struct SequenceRange {
    std::vector<SourceToken> minimum_tokens;
    std::vector<SourceToken> maximum_tokens;
    SourceSpanId source;
};

struct SequenceElement {
    std::vector<SourceToken> expression_tokens;
    SequenceRepetitionKind repetition { SequenceRepetitionKind::none };
    std::optional<SequenceRange> repetition_range;
    SourceSpanId source;
};

struct SequenceDelay {
    SequenceRange range;
    bool fusion { };
    SourceSpanId source;
};

struct SequenceIntersectionOperand {
    std::vector<SourceToken> tokens;
    SourceSpanId source;
};

enum class SequenceBinaryKind : std::uint8_t {
    throughout,
    within,
};

struct SequenceBinaryOperation {
    SequenceBinaryKind kind { SequenceBinaryKind::throughout };
    std::vector<SourceToken> left_tokens;
    std::vector<SourceToken> right_tokens;
    SourceSpanId source;
};

struct SequenceFirstMatch {
    std::vector<SourceToken> sequence_tokens;
    std::vector<SourceToken> match_item_tokens;
    SourceSpanId source;
};

enum class SequenceEndpointKind : std::uint8_t {
    matched,
    triggered,
};

struct SequenceEndpoint {
    SequenceEndpointKind kind { SequenceEndpointKind::matched };
    Name receiver;
    std::vector<SourceToken> receiver_tokens;
    bool method_parentheses { };
    SourceSpanId source;
};

struct SequenceExpression {
    std::vector<SequenceElement> elements;
    std::vector<SequenceDelay> delays;
    std::vector<SequenceIntersectionOperand> intersection_operands;
    std::vector<SequenceBinaryOperation> binary_operations;
    std::vector<SequenceFirstMatch> first_matches;
    SourceSpanId source;
};

enum class PropertyImplicationKind : std::uint8_t {
    overlapped,
    nonoverlapped,
};

struct PropertyImplication {
    PropertyImplicationKind kind { PropertyImplicationKind::overlapped };
    std::vector<SourceToken> antecedent_tokens;
    std::vector<SourceToken> consequent_tokens;
    SourceSpanId source;
};

enum class PropertyUntilKind : std::uint8_t {
    until,
    strong_until,
    until_with,
    strong_until_with,
};

struct PropertyUntilOperation {
    PropertyUntilKind kind { PropertyUntilKind::until };
    std::vector<SourceToken> left_tokens;
    std::vector<SourceToken> right_tokens;
    SourceSpanId source;
};

enum class PropertyNexttimeKind : std::uint8_t {
    nexttime,
    strong_nexttime,
};

struct PropertyNexttime {
    PropertyNexttimeKind kind { PropertyNexttimeKind::nexttime };
    std::vector<SourceToken> count_tokens;
    std::vector<SourceToken> operand_tokens;
    SourceSpanId source;
};

enum class PropertyRecurrenceKind : std::uint8_t {
    always,
    strong_always,
    eventually,
    strong_eventually,
};

struct PropertyRecurrence {
    PropertyRecurrenceKind kind { PropertyRecurrenceKind::always };
    std::optional<SequenceRange> range;
    std::vector<SourceToken> operand_tokens;
    SourceSpanId source;
};

enum class PropertySequenceStrengthKind : std::uint8_t {
    strong,
    weak,
};

struct PropertySequenceStrength {
    PropertySequenceStrengthKind kind {
        PropertySequenceStrengthKind::strong
    };
    std::vector<SourceToken> sequence_tokens;
    SourceSpanId source;
};

enum class PropertyAbortOutcome : std::uint8_t {
    vacuous_success,
    failure,
};

struct PropertyAbort {
    PropertyAbortOutcome outcome { PropertyAbortOutcome::vacuous_success };
    bool synchronous { };
    std::vector<SourceToken> condition_tokens;
    std::vector<SourceToken> property_tokens;
    SourceSpanId source;
};

struct PropertyExpression {
    std::vector<PropertyImplication> implications;
    std::vector<SequenceDelay> delays;
    std::vector<PropertyUntilOperation> until_operations;
    std::vector<PropertyNexttime> nexttimes;
    std::vector<PropertyRecurrence> recurrences;
    std::vector<PropertySequenceStrength> sequence_strengths;
    std::vector<PropertyAbort> aborts;
    SourceSpanId source;
};

struct ConcurrentAssertion;

struct AssertionDeclaration {
    AssertionDeclarationKind kind { AssertionDeclarationKind::sequence };
    std::string name;
    SourceSpanId name_source;
    std::vector<SourceToken> header_tokens;
    SourceSpanId header_source;
    std::vector<AssertionFormal> formals;
    std::vector<SourceToken> body_tokens;
    SourceSpanId body_source;
    std::vector<AssertionLocalVariable> local_variables;
    std::optional<AssertionClock> clock;
    std::optional<AssertionDisable> disable;
    std::vector<SourceToken> expression_tokens;
    SourceSpanId expression_source;
    std::vector<AssertionReference> references;
    std::optional<SequenceExpression> sequence_expression;
    std::optional<PropertyExpression> property_expression;
    std::vector<SequenceEndpoint> sequence_endpoints;
    // The expression tree (37.52, 37.54) with its expressions resolved.
    std::optional<AssertionTree> tree;
    std::vector<AssertionDeclaration> checker_declarations;
    std::vector<ConcurrentAssertion> checker_assertions;
    // The checker instance this declaration was specialized for (17.3) and
    // its name as written in the checker; both empty for a declaration
    // written in its scope.
    std::string checker_instance;
    std::string checker_name;
    // A property the frontend made for an inline assertion (IEEE 1800-2023
    // 16.14): no declaration of the source, so no VPI object.
    bool synthesized { };
    SourceSpanId source;
    OriginId origin;
};

struct CheckerConnection {
    std::string formal_name;
    std::vector<SourceToken> actual_tokens;
    bool open { };
    SourceSpanId source;
};

struct CheckerInstance {
    Name declaration;
    std::string name;
    std::vector<CheckerConnection> connections;
    SourceSpanId source;
    OriginId origin;
};

/// One `(* fsm_current_state = "s", fsm_next_state = "n",
/// fsm_legal_states = "A,B" *)` attribute instance on a module, as written;
/// code coverage validates and applies it.
struct FsmPragma {
    std::optional<std::string> current_state;
    std::optional<std::string> next_state;
    std::optional<std::string> legal_states;
    // False when a specification repeats or its value is not a string.
    bool well_formed { true };
};

struct Unit {
    UnitId id;
    ScopeId scope;
    UnitKind kind { UnitKind::module };
    // `member` for the package of the governed UVM library (its
    // declarations carry their own roles); none otherwise.
    support::UvmRole uvm_role { };
    // True for an extern module, interface, or program prototype. This is
    // unit-selection metadata and must remain available after syntax storage
    // has been destroyed.
    bool external { };
    // The package that holds a design file's compilation-unit declarations
    // (IEEE 1800-2023 3.12.1); its kind is `package`.
    bool compilation_unit_package { };
    std::string library;
    std::string name;
    SourceSpanId source;
    OriginId origin;
    CompilationContext compilation;
    std::vector<Import> imports;
    std::vector<Export> exports;
    std::vector<Alias> aliases;
    std::vector<LetDeclaration> lets;
    std::vector<DeclarationId> declarations;
    std::vector<Modport> modports;
    std::vector<InstanceId> instances;
    std::vector<ProcessId> processes;
    std::vector<StatementId> concurrent_statements;
    std::vector<PrimitiveInstance> primitives;
    std::vector<ConcurrentAssertion> concurrent_assertions;
    std::vector<GenerateRegion> generates;
    std::vector<Defparam> defparams;
    std::vector<BindDirective> binds;
    std::optional<ConfigurationDeclaration> configuration;
    std::vector<TimingRecord> timing;
    std::vector<CovergroupDeclaration> coverage;
    std::vector<std::string> source_dependencies;
    std::string compilation_unit_identity;
    // The frontend's content digest: two compiled copies of one unit with
    // one digest are the same unit (a package in a shared header). Zero: no
    // digest; such a copy never merges.
    std::uint64_t content_digest { };
    std::string standard;
    std::string compatibility_profile;
    std::optional<DesignSchedulingDeclaration> scheduling_declaration;
    std::optional<StandardPackageProvenance> standard_package;
    std::vector<DpiDeclaration> dpi_declarations;
    std::vector<ClockingBlock> clocking_blocks;
    std::optional<DefaultClockingReference> default_clocking;
    std::vector<AssertionDeclaration> assertion_declarations;
    std::vector<CheckerInstance> checker_instances;
    // The `unconnected_drive in effect where the module is defined (22.9).
    UnconnectedDrive unconnected_drive { UnconnectedDrive::none };
    // The `default_decay_time argument in effect where the module is defined
    // (IEEE 1800-2023 E.2): its spelling, `infinite`, or empty when none.
    std::string default_decay_time;
    // The condition of the unit's `default disable iff` (16.15, 37.5
    // vpiDefaultDisableIff).
    std::optional<ExpressionId> default_disable_condition;
    // Ordered external port slots from the module header. A disengaged slot
    // denotes a legal empty port expression and has no internal declaration or
    // runtime connection. Absent metadata preserves legacy declaration order.
    std::optional<std::vector<std::optional<std::string>>> port_slots;
    // FSM coverage hints of a module.
    std::vector<FsmPragma> fsm_pragmas;
    // The generate blocks named by the implicit-name rule (IEEE 1800-2023
    // 27.6), as '.'-separated block paths from the unit.
    std::vector<std::string> implicit_generate_scopes;
    // The nets declared implicitly in the unit (IEEE 1800-2023 6.10).
    std::vector<std::string> implicit_nets;
};

/// The property or sequence declaration named `name` in the unit or in one of
/// its generate blocks; null when there is none.
[[nodiscard]] inline const AssertionDeclaration* find_assertion_declaration(
    const Unit& unit, const std::string_view name)
{
    for (const auto& declaration : unit.assertion_declarations) {
        if (declaration.name == name) {
            return &declaration;
        }
    }
    const auto search = [&](const auto& self,
                            const std::vector<GenerateRegion>& regions)
        -> const AssertionDeclaration* {
        for (const auto& region : regions) {
            for (const auto& declaration : region.assertion_declarations) {
                if (declaration.name == name) {
                    return &declaration;
                }
            }
            if (const auto* found = self(self, region.nested)) {
                return found;
            }
        }
        return nullptr;
    };
    return search(search, unit.generates);
}

/// The concurrent assertion statement of the unit, or of one of its generate
/// blocks, that satisfies `matches` (IEEE 1800-2023 27.3, 37.49); null when
/// there is none. Loop-generate copies of a block share one statement.
template <typename Predicate>
[[nodiscard]] inline const ConcurrentAssertion* find_concurrent_assertion_if(
    const Unit& unit, const Predicate& matches)
{
    for (const auto& assertion : unit.concurrent_assertions) {
        if (matches(assertion)) {
            return &assertion;
        }
    }
    const auto search = [&](const auto& self,
                            const std::vector<GenerateRegion>& regions)
        -> const ConcurrentAssertion* {
        for (const auto& region : regions) {
            for (const auto& assertion : region.concurrent_assertions) {
                if (matches(assertion)) {
                    return &assertion;
                }
            }
            if (const auto* found = self(self, region.nested)) {
                return found;
            }
        }
        return nullptr;
    };
    return search(search, unit.generates);
}

/// The concurrent assertion statement with origin `origin`.
[[nodiscard]] inline const ConcurrentAssertion* find_concurrent_assertion(
    const Unit& unit, const OriginId origin)
{
    return find_concurrent_assertion_if(unit,
        [&](const ConcurrentAssertion& assertion) {
            return assertion.origin == origin;
        });
}

/// Expression ids from this value on name literals interned in a Hir (see
/// Hir::intern_constant); the compiled design's own expressions never reach it.
inline constexpr std::uint32_t interned_constant_base { 0x40000000U };

/// Owning SystemVerilog semantic HIR, including opaque class-handle operations.
/// Type definitions by exact name (IEEE 1800 5.6: case-sensitive): the
/// first position and the count of each name, built once per table storage,
/// size and structure generation (gate BD2 E1: no lookup scans). Copying or
/// moving the owner starts empty; FSIM_VERIFY_LOOKUP_INDEXES=1 cross-checks
/// every answer against a walk.
class TypeNameIndex {
public:
    TypeNameIndex() = default;
    TypeNameIndex(const TypeNameIndex&) noexcept { }
    TypeNameIndex(TypeNameIndex&&) noexcept { }
    TypeNameIndex& operator=(const TypeNameIndex&) noexcept
    {
        reset();
        return *this;
    }
    TypeNameIndex& operator=(TypeNameIndex&&) noexcept
    {
        reset();
        return *this;
    }
    ~TypeNameIndex() = default;

    /// The only type named `name`, or nullptr when none or several are.
    [[nodiscard]] const TypeDefinition* unique(
        const std::vector<TypeDefinition>& types, std::string_view name,
        std::uint64_t structure_generation) const noexcept;

private:
    void reset() noexcept;

    mutable std::shared_mutex mutex_;
    mutable std::unordered_map<std::string, std::pair<std::uint32_t, std::uint32_t>>
        names_;
    mutable const void* data_ { };
    mutable std::size_t size_ { };
    mutable std::uint64_t generation_ { };
    mutable bool built_ { };
};

class Hir final {
public:
    /// A literal expression holding a constant a class value parameter was
    /// bound to (IEEE 1800-2023 8.25, 6.20.2): the same kind and text give the
    /// same id. It resolves through CompiledDesign::find_expression in every
    /// unit, so a binding never reads the expression of the unit that
    /// instantiated the class. Safe to call on a shared const Hir.
    [[nodiscard]] ExpressionId intern_constant(
        ExpressionKind kind, std::string text) const;
    /// The interned literal with `id`, or nullptr.
    [[nodiscard]] const Expression* find_interned_constant(
        ExpressionId id) const noexcept;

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
    /// (CompiledDesign H1-H10, Hir::unique_type_named): a type's name and
    /// declaration; a declaration's declared_type, type/default_type
    /// targets, callable/nested_scope; a class's canonical identity, base,
    /// interfaces, parameters, member declarations, methods/properties
    /// (declaration, name, canonical/profile identity), generate_owner, UVM
    /// role; a unit's compilation-unit identity and exports; enumeration
    /// literal declarations; deferred-assertion action statements;
    /// statement/declaration origins of copied task bodies; an instance's
    /// source.
    /// FSIM_VERIFY_LOOKUP_INDEXES=1 aborts on a missing call.
    [[nodiscard]] std::uint64_t structure_generation() const noexcept
    {
        return structure_generation_;
    }
    void note_structure_changed() noexcept { ++structure_generation_; }

    [[nodiscard]] const std::vector<Unit>& units() const noexcept { return units_; }
    [[nodiscard]] const std::vector<Declaration>& declarations() const noexcept { return declarations_; }
    [[nodiscard]] const std::vector<TypeDefinition>& types() const noexcept { return types_; }
    /// The declaration or type with `id`, or nullptr.
    [[nodiscard]] const Declaration* find_declaration(
        DeclarationId id) const noexcept;
    [[nodiscard]] const TypeDefinition* find_type(TypeId id) const noexcept;
    /// The first unit with `id`, or nullptr (indexed, gate BD2 E1).
    [[nodiscard]] const Unit* find_unit(UnitId id) const noexcept;
    /// The only type definition named `name` (exact), or nullptr (indexed).
    [[nodiscard]] const TypeDefinition* unique_type_named(
        std::string_view name) const noexcept;
    /// (Not noexcept: a deferred expression table is read on first use,
    /// and its loader may report that the design file changed.)
    [[nodiscard]] const Expression* find_expression(ExpressionId id) const;
    /// The statement, process or instance with `id`, or nullptr (indexed;
    /// gate BD2 E1 H8).
    [[nodiscard]] const Statement* find_statement(
        StatementId id) const noexcept;
    [[nodiscard]] const Process* find_process(ProcessId id) const noexcept;
    [[nodiscard]] const Instance* find_instance(InstanceId id) const noexcept;
    // (Inline: a table that is not deferred, or already read in, costs one
    // load per call; it is read per id lookup, deep dive F1.)
    [[nodiscard]] const std::vector<Expression>& expressions() const
    {
        if (!deferred_expressions_.ready()) {
            load_expressions();
        }
        return expressions_;
    }
    [[nodiscard]] const std::vector<Statement>& statements() const noexcept { return statements_; }
    [[nodiscard]] const std::vector<Process>& processes() const noexcept { return processes_; }
    [[nodiscard]] const std::vector<ClassDeclaration>& classes() const noexcept { return classes_; }
    [[nodiscard]] const std::vector<Instance>& instances() const noexcept { return instances_; }
    [[nodiscard]] const std::vector<UdpDeclaration>& udps() const noexcept { return udps_; }
    [[nodiscard]] const std::vector<DpiDeclaration>&
    dpi_declarations() const noexcept { return dpi_declarations_; }
    [[nodiscard]] const std::vector<CovergroupInstance>&
    covergroup_instances() const noexcept { return covergroup_instances_; }

    std::vector<Unit>& mutable_units() noexcept;
    std::vector<Declaration>& mutable_declarations() noexcept;
    std::vector<TypeDefinition>& mutable_types() noexcept;
    std::vector<Expression>& mutable_expressions();
    std::vector<Statement>& mutable_statements() noexcept;
    std::vector<Process>& mutable_processes() noexcept;
    std::vector<ClassDeclaration>& mutable_classes() noexcept;
    std::vector<Instance>& mutable_instances() noexcept;
    std::vector<UdpDeclaration>& mutable_udps() noexcept;
    std::vector<DpiDeclaration>& mutable_dpi_declarations() noexcept;
    std::vector<CovergroupInstance>& mutable_covergroup_instances() noexcept;

    /// Reads the expression table again, when first needed.
    using ExpressionLoader = std::function<std::vector<Expression>()>;
    /// Drops the expression table; the first access to an expression
    /// fills it from `loader` (a trusted design load, Q-C4-7 s2: a run
    /// without classes, randomization or VPI never reads one). A copy of a
    /// deferring HIR defers likewise.
    void defer_expressions(ExpressionLoader loader);

private:
    void note_mutation() noexcept;
    // Fills a deferred expression table (defer_expressions).
    void load_expressions() const;
    class DeferredExpressions {
    public:
        DeferredExpressions() = default;
        explicit DeferredExpressions(ExpressionLoader loader);
        DeferredExpressions(const DeferredExpressions& other);
        DeferredExpressions& operator=(const DeferredExpressions& other);
        DeferredExpressions(DeferredExpressions&&) noexcept = default;
        DeferredExpressions& operator=(DeferredExpressions&&) noexcept = default;
        ~DeferredExpressions() = default;
        // The loader while the table is not filled.
        [[nodiscard]] std::shared_ptr<const ExpressionLoader> pending() const;
        // Whether the table needs no load: none was deferred, or it was
        // read in.
        [[nodiscard]] bool ready() const noexcept
        {
            return !state_ || state_->done.load(std::memory_order_acquire);
        }
        // Runs `fill` once for this HIR, under the lock.
        template <typename Fill>
        void load(const Fill& fill) const;

    private:
        struct State {
            ExpressionLoader loader;
            std::mutex mutex;
            std::atomic<bool> done { };
        };
        std::shared_ptr<State> state_;
    };

    std::vector<Unit> units_;
    std::vector<Declaration> declarations_;
    std::vector<TypeDefinition> types_;
    std::vector<Expression> expressions_;
    // Id positions of the declaration, type and expression tables (no
    // lookup scans).
    RecordIdIndex<Declaration> declaration_ids_;
    RecordIdIndex<Unit> unit_ids_;
    RecordIdIndex<TypeDefinition> type_ids_;
    RecordIdIndex<Expression> expression_ids_;
    RecordIdIndex<Statement> statement_ids_;
    RecordIdIndex<Process> process_ids_;
    RecordIdIndex<Instance> instance_ids_;
    TypeNameIndex type_names_;
    std::vector<Statement> statements_;
    std::vector<Process> processes_;
    std::vector<ClassDeclaration> classes_;
    std::vector<Instance> instances_;
    std::vector<UdpDeclaration> udps_;
    std::vector<DpiDeclaration> dpi_declarations_;
    std::vector<CovergroupInstance> covergroup_instances_;
    std::uint64_t revision_ { };
    std::uint64_t structure_generation_ { };
    struct InternedConstants;
    mutable std::shared_ptr<InternedConstants> interned_;
    DeferredExpressions deferred_expressions_;
};

/// What applying packed dimensions declared over a named type did.
enum class NamedPackedDimensions : std::uint8_t {
    // The reference now spells the packed array.
    composed,
    // The name selects a type parameter, whose shape each specialization
    // selects, or a type not resolved yet.
    deferred,
    // The name selects a type that is not a packed element type.
    not_packed,
};

/// The bits that packed dimensions with known bounds hold together (IEEE
/// 1800-2023 7.4.1); none when a bound is open or the count exceeds a range.
[[nodiscard]] std::optional<std::uint64_t> packed_dimensions_width(
    const std::vector<PackedRange>& dimensions);

/// Whether `type` only names another type rather than spelling a shape.
[[nodiscard]] bool names_type_only(const TypeReference& type);

/// Applies the dimensions of a reference marked packed_over_named_type (its
/// packed_dimensions, with packed_range spanning them and the named type) to
/// the shape its target selects: the declared dimensions come first, then
/// the target's own (IEEE 1800-2023 7.4.1). Packed arrays hold single-bit
/// types, enumerations, and packed structures and unions.
[[nodiscard]] NamedPackedDimensions compose_named_packed_dimensions(
    TypeReference& reference, const Hir& hir);

/// The same for a reference whose named type is a type parameter bound to
/// `bound` (`U [1:0]` with U bound to `logic` or to a typedef): `types`
/// finds the type records a named bound selects through.
[[nodiscard]] NamedPackedDimensions compose_packed_dimensions_over(
    TypeReference& reference, const TypeReference& bound,
    const std::function<const TypeDefinition*(TypeId)>& types);

/// The independently serialized top-level collections whose logical
/// identities cannot be validated by checking ID ranges alone.
struct TopLevelHirView {
    std::span<const Instance> instances;
    std::span<const UdpDeclaration> udps;
    std::span<const DpiDeclaration> dpi_declarations;
    std::span<const CovergroupInstance> covergroup_instances;
};

/// Validate top-level occurrence IDs and parser-independent logical
/// identities. This is shared by CompiledDesign and the standalone HIR codec
/// so neither persistence boundary accepts a weaker collection model.
[[nodiscard]] bool top_level_hir_collections_well_formed(
    const Model& semantics, TopLevelHirView view);

[[nodiscard]] std::string class_declaration_identity(
    const ClassDeclaration& declaration);
[[nodiscard]] std::string class_declaration_identity(
    std::string_view canonical_identity,
    std::string_view alternative_discriminator);
/// A class's canonical identity as identifiers: identity_components, else
/// the identity as one opaque identifier (gate BE R5).
[[nodiscard]] support::ScopedName class_identity_path(
    const ClassDeclaration& declaration);
/// class_declaration_identity as identifiers: class_identity_path, a
/// generate alternative's discriminator marking the last one.
[[nodiscard]] support::ScopedName class_declaration_path(
    const ClassDeclaration& declaration);
/// A class relation's written name as identifiers (`B`, `p::B`).
[[nodiscard]] support::ScopedName relation_name_path(
    const ClassRelation& relation);
/// A constraint name's identifiers: name_components when written with
/// `::` (members selected after them make it one opaque identifier, as
/// name_path), else its text as one identifier (gate BE R5).
[[nodiscard]] support::ScopedName constraint_name_path(
    const ConstraintExpression& expression);

/// Whether class parameter `parameter` has a default (IEEE 1800-2023 8.25):
/// a default type for a type parameter, a default value otherwise.
[[nodiscard]] bool class_parameter_has_default(
    const ClassParameter& parameter) noexcept;

/// Whether the unadorned name of `declaration` is its default specialization
/// (IEEE 1800-2023 8.25): every parameter of the class and of the classes
/// enclosing it has a default. A class without parameters qualifies.
/// `class_for` answers the first class (table order) whose
/// class_declaration_identity is the given enclosing identity, or null.
[[nodiscard]] bool class_has_default_specialization(
    const std::function<const ClassDeclaration*(std::string_view)>& class_for,
    const ClassDeclaration& declaration);

/// Returns an empty string for a structurally consistent class graph. This is
/// shared by decoded-bundle validation and compiled-design linking so neither
/// boundary accepts a weaker class ownership model.
[[nodiscard]] std::string class_hir_error(const Model& semantics,
    std::span<const Unit> units,
    std::span<const Declaration> declarations,
    std::span<const Statement> statements,
    std::span<const ClassDeclaration> classes);

/// The class type `reference` names (IEEE 1800-2023 6.18, 8.25): the type
/// its typedef declares, followed through a typedef of a typedef, whose
/// actuals are read where that typedef is declared; a reference that names
/// no such typedef is its own. The actuals analysis copied beside a typedef's
/// name were read where the name is used: every reader of the class or the
/// actuals of a class type asks this. A typedef selected through a class
/// (`C#(A)::t`) reads that class's parameters and is left to its owner.
[[nodiscard]] const TypeReference& named_class_type(
    const Hir& hir, const TypeReference& reference);
/// The actuals of the class a class relation names: its typedef's (`extends
/// c_t`, 8.13), else those written there; and the class type with them.
[[nodiscard]] const std::vector<ActualAssociation>& relation_class_actuals(
    const Hir& hir, const ClassRelation& relation);
[[nodiscard]] TypeReference relation_class_type(
    const Hir& hir, const ClassRelation& relation);
/// The class type a static selection's class owner denotes (IEEE 1800-2023
/// 6.18, 8.25.1): an owner named through a typedef of a class type, with no
/// actuals of its own (`c_t::f()`, `p::c_t::f()`), denotes the typedef's
/// type, whose actuals were analysed where the typedef is written; any other
/// owner denotes itself. Every reader of a class owner asks this.
[[nodiscard]] const TypeReference& owner_class_type(
    const Hir& hir, const TypeReference& owner);
/// Whether an owner is a type a class declares (`E::c_t::f()`,
/// `C#(A)::t::f()`, `C::t::f()` in C, 8.23, 8.25.1): the class it denotes
/// depends on the specialization it is selected from or runs in, which the
/// class specializer (ClassSpecializationIndex::specialize) and the resolver
/// decide.
[[nodiscard]] bool selected_from_class(const TypeReference& owner);
/// Whether `qualifier` is a class's bare name (`C::t`, not `C#()::t`): in C
/// the running specialization, never C's default one (8.25.1).
[[nodiscard]] bool bare_class_name(const TypeReference& qualifier);
/// The class type `expression`'s class owner denotes (owner_class_type);
/// none when it has no class owner.
[[nodiscard]] const TypeReference* class_owner_type(
    const Hir& hir, const Expression& expression);

/// Sets Name::symbol and Declaration::symbol wherever one is missing
/// (owner 11-19: identifiers are interned once; lookup compares symbols).
void intern_names(Hir& hir);

/// Records the hierarchical names of `hir` (IEEE 1800-2023 23.6-23.8, gate
/// BE H3): the chains of selects and indices over a dotted name, and where
/// each name's first component is found from the reference's scope. A name
/// whose first component is a data object of those scopes is a member
/// select (7.2), not a hierarchical name, and keeps no record. Call after
/// intern_names.
void bind_hierarchical_names(Hir& hir, const Model& model);

} // namespace fsim::semantic::sv
