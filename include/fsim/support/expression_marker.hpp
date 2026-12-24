// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cstddef>
#include <cstdint>

namespace fsim::support {

// The kind of a node the parser or a resolution pass synthesizes, where no
// source construct of the same shape exists: a class property read, a
// container method, a streaming slice, a VHDL dereference. The node's text
// never carries the kind; a payload (a member identity, a unit name, a
// width) travels in the node's marker argument.
enum class ExpressionMarker : std::uint8_t {
    none,
    // SystemVerilog expressions.
    sv_select,                    // payload: member identifier
    sv_cast,                      // payload: width, or a type name
    sv_size_cast,                 // operands: size expression, value
    sv_property,                  // payload: Owner::member
    sv_static_property,           // payload: Owner::member
    sv_method,                    // payload: Owner::member
    sv_static_method,             // payload: Owner::member
    sv_base_method,               // payload: Owner::member
    sv_new,                       // unresolved class new
    sv_new_constructor,           // payload: class identity
    sv_new_typed,                 // payload: class spelling
    sv_sync_new,                  // payload: built-in class spelling
    sv_shallow_copy,              // new C(obj)
    sv_dollar_cast,               // unresolved class $cast
    sv_dollar_cast_class,         // payload: class identity
    sv_null,
    sv_type,                      // operand is a data type
    sv_clocking_event,            // edge in call_result_width
    sv_foreach,                   // foreach loop condition
    sv_static_call_selection,
    sv_tagged,                    // payload: union member
    sv_dependent_property,        // payload: member name
    sv_container_property,        // payload: Owner::property
    sv_static_container_property, // payload: Owner::property
    sv_container_index,           // payload: Owner::property
    sv_container_pop_front,       // payload: Owner::property
    sv_container_pop_back,        // payload: Owner::property
    sv_container_size,            // payload: Owner::property
    sv_container_sum,             // payload: Owner::property
    sv_container_product,         // payload: Owner::property
    sv_container_and,             // payload: Owner::property
    sv_container_or,              // payload: Owner::property
    sv_container_xor,             // payload: Owner::property
    // Any other built-in array method (`exists`, `num`, `first`, `delete`,
    // ...; IEEE 1800-2023 7.5-7.12) of a container property: the node's
    // text is the method's name as written, the payload Owner::property.
    sv_container_method,
    // `get_inst_coverage()` and `get_coverage()` of a covergroup or of one
    // of its coverpoints or crosses (IEEE 1800-2023 19.8, 19.9); operand:
    // the item (0 is the covergroup, n its coverage declaration n - 1).
    sv_coverage_query_instance,   // payload: runtime identity
    sv_coverage_query_type,       // payload: declaration identity
    // A covergroup type option read (19.7.1); payload: declaration
    // identity, operands: the item and the option (coverage_options).
    sv_coverage_type_option,
    // A covergroup instance option read (IEEE 1800-2023 19.7); payload:
    // runtime identity, operands: the item and the option (coverage_options).
    sv_coverage_option,
    // A new object of a class's covergroup (19.4), its handle; payload:
    // declaration identity. A handle takes the place of the identity in
    // sv_coverage_query_instance (its last operand) and in
    // sv_coverage_sample_* (the first argument).
    sv_coverage_new,
    new_array,
    stream_left,
    stream_right,
    stream_with,
    stream_with_range,
    stream_with_plus,
    stream_with_minus,
    randomize_null,               // the null randomize() checker argument
    // SystemVerilog statement callees (Statement task marker).
    sv_task,                      // payload: Owner::method
    sv_static_task,               // payload: Owner::method
    sv_base_constructor,          // payload: Owner::new
    sv_object_srandom,
    sv_object_set_randstate,
    sv_container_push_back,       // payload: Owner::property
    sv_coverage_sample_procedural, // payload: covergroup identity
    sv_coverage_sample_explicit,  // payload: covergroup identity
    sv_coverage_sample_event,     // payload: covergroup identity
    sv_coverage_control_start,    // payload: covergroup identity
    sv_coverage_control_stop,     // payload: covergroup identity
    // A covergroup instance option assignment (19.7); payload: runtime
    // identity, arguments: the item, the option and the value. A
    // nonblocking assignment's statement is nonblocking (10.4.2).
    sv_coverage_option_assign,
    // A covergroup type option assignment (19.7.1); payload: declaration
    // identity, arguments as for sv_coverage_option_assign.
    sv_coverage_type_option_assign,
    // Assignment-pattern and aggregate choices (choice marker).
    key,
    sv_inline_constraint,
    sv_inline_constraint_names,
    sv_process_self,              // std::process::self() (9.7)
    sv_process_state,             // payload: process::state value (9.7)
    sv_std_randomize,             // [std::]randomize() (18.12)
    // VHDL expressions.
    vhdl_dereference,
    vhdl_external,
    vhdl_formal_subelements,
    vhdl_inertial,
    vhdl_null,
    vhdl_new,
    vhdl_new_qualified,
    vhdl_case_range_to,
    vhdl_case_range_downto,
    vhdl_member,                  // payload: record element
    vhdl_physical,                // payload: unit name
    vhdl_qualified,               // payload: type mark
    vhdl_subtype,                 // payload: subtype spelling
    // Generated concurrent-assertion monitor calls (IEEE 1800-2023 16.14,
    // 20.11) and the placeholder actions of their generated processes.
    sva_tick,
    sva_outcome,
    sva_request,
    sva_local,
    sva_answer,
    sva_call,
    sva_current,
    sva_assertion_control,
    sva_action_success,
    sva_action_failure,
    sva_action_vacuous,
    sva_action_abort,
    sva_action_success_off,
    sva_action_failure_off,
    sva_action_vacuous_off,
    sva_action_callregion,
    sva_action_sampled_on,
    sva_action_sampled_off,
    // Placeholders of a generated property evaluation, replaced after it is
    // parsed: the disable condition, and a guard (payload: its ordinal).
    sva_disable,
    sva_guard,

    // Constraints, randomization and constraint expressions.
    constraint_forms_begin_,
    // Inside ranges: `[low : high]`, `[low +/- amount]`, `[low +%- percent]`
    // (an operand of inside, of case inside, or the choice of a dist item).
    inside_range,
    inside_absolute_tolerance,
    inside_relative_tolerance,
    // Constraint items. A dist item carries its choice and its weight as
    // operands; the marker says whether the weight is `:=` or `:/`.
    constraint_dist_equal,
    constraint_dist_divide,
    constraint_disable_soft,
    constraint_implies,
    constraint_block,
    constraint_unique,
    constraint_solve_list,
    constraint_solve_before,
    constraint_if,
    constraint_foreach,
    // Built-in methods of a class object (IEEE 1800-2023 18.6, 18.8, 18.9,
    // 18.13.4): the call's first operand is the object.
    builtin_randomize,
    builtin_rand_mode,            // payload: the random variable, or the whole object
    builtin_constraint_mode,      // payload: the constraint block, or the whole object
    builtin_get_randstate,

    // Class, callable, built-in method and container forms.
    class_forms_begin_,
    vhdl_array_choice,            // an aggregate choice that is not a simple name
    sv_default_choice,            // the `default:` key of an assignment pattern (10.9)
    vhdl_others_choice,           // the `others` choice of an aggregate (9.3.3)
    sv_new_array,                 // the `new` of a dynamic array new[size] (7.5.1)
    // An inner level of a VHDL individual-association group of a
    // SUBPROGRAM CALL (the aggregate build_vhdl_individual_aggregate nests
    // in the vhdl_formal_subelements group for a further selector, 6.5.7.1;
    // gate BD2 E1). Port-map groups keep vhdl_formal_subelements on their
    // inner levels, which their readers rely on.
    vhdl_formal_subelements_nested,

    // VHDL, configuration and design-unit forms.
    vhdl_unit_forms_begin_,
    // The condition TRUE the VHDL parser supplies for a statement written
    // without one: a wait statement without a condition clause (IEEE
    // 1076-2019 10.2) and a loop statement without an iteration scheme
    // (10.10). The node (a boolean literal, text "true" for display) is
    // STD.STANDARD BOOLEAN's TRUE: no identifier was written, so no
    // declaration of the region can hide it (12.3).
    vhdl_implicit_true,
    // The PSL built-in functions of a PSL Boolean (IEEE 1850-2010 5.2.3),
    // which PSL analysis marks: a call of the PSL reserved word, whatever
    // declaration of the name is visible (1076-2019 12.3; 15.10 NOTE). One
    // operand, the argument. prev(e, n) (5.2.3.1): payload n, the cycle
    // count; the value of e at the n-th previous tick of the sampling
    // process that evaluates it.
    vhdl_psl_prev,
    vhdl_psl_countones,           // 5.2.3.8: the number of '1' elements
    vhdl_psl_onehot,              // 5.2.3.11: exactly one '1' element
    vhdl_psl_onehot0,             // 5.2.3.11: at most one '1' element
    vhdl_psl_isunknown,           // 5.2.3.7: an element neither '0' nor '1'
    // The name a PSL declaration's body applies to a part holding a formal
    // (`f(a)`, a a formal; IEEE 1850-2010 6.3.1), checked where the
    // declaration is written: it shall denote a declaration visible there
    // (1076-2019 12.3), which analysis resolves; typing gives it no context
    // (the part's type is known only where the declaration is instantiated).
    vhdl_psl_name_check,
    // The loop-variable type of a foreach position (IEEE 1800-2023 12.7.3):
    // `type(...)` of it; operand: the element the position iterates. An
    // associative position's variable has the index type, any other int.
    sv_foreach_index,
    // A member selected from a value whose type only a specialization
    // decides (IEEE 1800-2023 8.25, 7.2, 8.4): a property, static property
    // or method result typed by a class type parameter (`e.v.a`), or a
    // variable typed by a type operator (a foreach loop variable, 12.7.3).
    // marker_argument: the member; operand: the receiver. Each specialized
    // unit binds it where its receiver is typed (SpecializedHirUnit::
    // find_expression): to the property a class handle's class names, to
    // sv_select for a structure, union or interface member.
    sv_dependent_select,
    // A call of a method that only a specialization decides: one a class
    // inherits through a base named by a type parameter (`class C #(type T)
    // extends T`, IEEE 1800-2023 8.25, 8.13), called through a handle or in
    // the class's body. marker_argument: the method's name; operands: the
    // receiver (`this` in the body), then the arguments as written. Each
    // specialized unit binds it where its receiver is typed
    // (SpecializedHirUnit::find_expression): to the sv_method or
    // sv_static_method call of the method the receiver's class chain
    // declares, nearest first.
    sv_dependent_method,
    // The element constraint of an allocator's array subtype indication
    // (`new t_slv_array(0 to n-1)(w-1 downto 0)`, IEEE 1076-2019 5.3.2.2,
    // 9.3.7): an operand of the vhdl_subtype node after its index ranges;
    // its operands are the element's index ranges, each typed on its own.
    vhdl_element_constraint,
    // The index of an element of a view of a whole array (an alias with a
    // subtype indication, a block port viewing its actual; IEEE 1076-2019
    // 6.6.2, 6.5.7.1, 8.4) whose direction only run time gives: the
    // conditional on the directions that analysis writes in place of the
    // view's index i, marked by the view's direction. Either branch is
    // part'LEFT +/- (i - view'LEFT) (operands[1] is the + branch), so the
    // element's position from the array's left is i - view'LEFT (an
    // ascending view) or view'LEFT - i (a descending one), which a reader
    // of the array by position may take instead.
    vhdl_view_index_to,
    vhdl_view_index_downto,

    // One past the last marker.
    end_,
};

// The value of an unbased unsized literal (`'0`, `'1`, `'x`, `'z`; IEEE
// 1800-2023 5.7.1), which sets every bit of its context's width.
// The queries a kept foreach statement carries for each loop position
// (IEEE 1800-2023 12.7.3), in operand order after the collection and the
// loop variables of its sv_foreach condition: the bounds of the position's
// element's first dimension (20.7), the collection's bounds by dimension
// number, the associative traversal (7.9.4, 7.9.5), a string's length
// (6.16.1) and the element itself.
enum class ForeachQuery : std::uint8_t {
    size,
    left,
    right,
    increment,
    numbered_size,
    numbered_left,
    numbered_right,
    numbered_increment,
    first,
    next,
    length,
    element,
};
inline constexpr std::size_t kForeachPositionQueries = 12U;

enum class UnbasedUnsizedLiteral : std::uint8_t {
    none,
    zero,
    one,
    unknown,
    high_impedance,
};

[[nodiscard]] constexpr bool expression_marker_valid(
    const ExpressionMarker marker) noexcept
{
    return static_cast<std::uint8_t>(marker)
        < static_cast<std::uint8_t>(ExpressionMarker::end_);
}

// A member only a specialization decides (sv_dependent_select,
// sv_dependent_method; IEEE 1800-2023 8.25), which each specialized unit
// binds where its receiver is typed.
[[nodiscard]] constexpr bool sv_dependent_member(
    const ExpressionMarker marker) noexcept
{
    return marker == ExpressionMarker::sv_dependent_select
        || marker == ExpressionMarker::sv_dependent_method;
}

[[nodiscard]] constexpr bool sv_container_query(
    const ExpressionMarker marker) noexcept
{
    return marker >= ExpressionMarker::sv_container_pop_front
        && marker <= ExpressionMarker::sv_container_xor;
}

// Any built-in array method called on a class container property: the
// queries above, push_back, or another method whose name is the node's text.
[[nodiscard]] constexpr bool sv_container_method_family(
    const ExpressionMarker marker) noexcept
{
    return sv_container_query(marker)
        || marker == ExpressionMarker::sv_container_method
        || marker == ExpressionMarker::sv_container_push_back;
}

// The generated assertion monitor calls: system functions of the
// generated assertion processes.
[[nodiscard]] constexpr bool sva_monitor_call(
    const ExpressionMarker marker) noexcept
{
    return marker >= ExpressionMarker::sva_tick
        && marker <= ExpressionMarker::sva_assertion_control;
}

// The placeholder actions of a generated assertion process.
[[nodiscard]] constexpr bool sva_action(const ExpressionMarker marker) noexcept
{
    return marker >= ExpressionMarker::sva_action_success
        && marker <= ExpressionMarker::sva_action_sampled_off;
}

// A PSL built-in function call of a VHDL PSL Boolean (IEEE 1850-2010
// 5.2.3).
[[nodiscard]] constexpr bool vhdl_psl_builtin(
    const ExpressionMarker marker) noexcept
{
    return marker >= ExpressionMarker::vhdl_psl_prev
        && marker <= ExpressionMarker::vhdl_psl_isunknown;
}

[[nodiscard]] constexpr bool vhdl_case_range(
    const ExpressionMarker marker) noexcept
{
    return marker == ExpressionMarker::vhdl_case_range_to
        || marker == ExpressionMarker::vhdl_case_range_downto;
}

// SystemVerilog markers of class operations bound to a class member.
[[nodiscard]] constexpr bool sv_class_member_operation(
    const ExpressionMarker marker) noexcept
{
    switch (marker) {
    case ExpressionMarker::sv_new_constructor:
    case ExpressionMarker::sv_dollar_cast_class:
    case ExpressionMarker::sv_property:
    case ExpressionMarker::sv_static_property:
    case ExpressionMarker::sv_base_method:
    case ExpressionMarker::sv_method:
    case ExpressionMarker::sv_static_method:
        return true;
    default:
        return false;
    }
}

// SystemVerilog markers of expressions that read a class object or a static
// class property, directly or in a method: the value may change when one of
// them does (IEEE 1800-2023 9.4.2).
[[nodiscard]] constexpr bool sv_class_state_read(
    const ExpressionMarker marker) noexcept
{
    switch (marker) {
    case ExpressionMarker::sv_property:
    case ExpressionMarker::sv_static_property:
    case ExpressionMarker::sv_base_method:
    case ExpressionMarker::sv_method:
    case ExpressionMarker::sv_static_method:
    case ExpressionMarker::sv_dependent_property:
    case ExpressionMarker::sv_dependent_select:
    case ExpressionMarker::sv_dependent_method:
    case ExpressionMarker::sv_container_property:
    case ExpressionMarker::sv_static_container_property:
    case ExpressionMarker::sv_container_index:
    case ExpressionMarker::sv_container_pop_front:
    case ExpressionMarker::sv_container_pop_back:
    case ExpressionMarker::sv_container_size:
    case ExpressionMarker::sv_container_sum:
    case ExpressionMarker::sv_container_product:
    case ExpressionMarker::sv_container_and:
    case ExpressionMarker::sv_container_or:
    case ExpressionMarker::sv_container_xor:
    case ExpressionMarker::sv_container_method:
        return true;
    default:
        return false;
    }
}

} // namespace fsim::support
