// SPDX-License-Identifier: Apache-2.0
#include "hierarchy_builder_internal.hpp"
#include "fsim/support/stack_growth.hpp"
#include "fsim/support/trace.hpp"
#include "../runtime/simir_operation_list_sharing.hpp"
#include "specialization_cache.hpp"
#include "lowerer_internal.hpp"
#include "../diagnostic/thread_cpu_clock.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/vhdl_native_intrinsics.hpp"

#include <boost/pfr.hpp>

#include <cxxabi.h>
#include <typeinfo>
#include <iostream>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace fsim::elaboration {

namespace {

template <typename Range>
bool same_optional_range(
    const std::optional<Range>& left,
    const std::optional<Range>& right)
{
    return left.has_value() == right.has_value()
        && (!left || std::tie(left->left, left->right, left->descending)
            == std::tie(right->left, right->right, right->descending));
}

/// A plain Verilog variable or net: reading one is the same operation as
/// reading the other once width, range, signedness and kind agree.
[[nodiscard]] bool plain_verilog_value(const SignalInfo& signal)
{
    return (signal.systemverilog_builtin
                == support::SystemVerilogBuiltinType::reg
               && signal.systemverilog_net_type.empty())
        || signal.systemverilog_net_kind
            == support::SystemVerilogNetKind::wire;
}

bool same_vhdl_array_metadata(
    const VhdlArrayMetadata& a, const VhdlArrayMetadata& b);

// Element and member type layouts compare field by field; source spans are
// provenance. Access and physical element types are not compared.
bool same_packed_type_metadata(
    const PackedTypeMetadata& left, const PackedTypeMetadata& right)
{
    if (left.domain != right.domain || left.spelling != right.spelling
        || left.systemverilog_scalar != right.systemverilog_scalar
        || left.systemverilog_net_type_kind
            != right.systemverilog_net_type_kind
        || (left.systemverilog_net_type_kind
                == support::SystemVerilogNetKind::none
            && left.systemverilog_net_type != right.systemverilog_net_type)
        || left.systemverilog_resolution_function
            != right.systemverilog_resolution_function
        || !same_optional_range(left.packed_range, right.packed_range)
        || left.is_signed != right.is_signed
        || left.named_type != right.named_type
        || !same_optional_range(left.integer_range, right.integer_range)
        || !same_optional_range(
            left.integer_base_range, right.integer_base_range)
        || left.vhdl_integer_storage_width
            != right.vhdl_integer_storage_width
        || left.nominal_type != right.nominal_type
        || left.builtin_nominal != right.builtin_nominal
        || left.hir_type != right.hir_type
        || left.vhdl_type_declaration != right.vhdl_type_declaration
        || left.builtin_declaration != right.builtin_declaration
        || left.vhdl_resolution_function != right.vhdl_resolution_function
        || left.enumeration_literals != right.enumeration_literals
        || !same_optional_range(
            left.enumeration_range, right.enumeration_range)
        || !same_optional_range(
            left.enumeration_base_range, right.enumeration_base_range)
        || static_cast<bool>(left.vhdl_array)
            != static_cast<bool>(right.vhdl_array)
        || left.vhdl_access || right.vhdl_access
        || left.vhdl_physical || right.vhdl_physical
        || left.packed_aggregate != right.packed_aggregate
        // STD_LOGIC by native identity resolves its sources (IEEE
        // 1076-2008 16.7), and a SystemVerilog packed struct or union is one
        // packed value (IEEE 1800-2023 7.2.1): both decide how the program
        // treats the object.
        || left.vhdl_std_logic_resolved != right.vhdl_std_logic_resolved
        || left.systemverilog_packed_aggregate
            != right.systemverilog_packed_aggregate
        // The STD.STANDARD row decides an object's default value (REAL'LEFT,
        // IEEE 1076-2019 6.4.2.3).
        || left.vhdl_standard_row != right.vhdl_standard_row
        || left.packed_members.size() != right.packed_members.size()) {
        return false;
    }
    if (left.vhdl_array
        && !same_vhdl_array_metadata(*left.vhdl_array, *right.vhdl_array)) {
        return false;
    }
    for (std::size_t index = 0; index < left.packed_members.size(); ++index) {
        const auto& x = left.packed_members[index];
        const auto& y = right.packed_members[index];
        if (x.name != y.name || x.domain != y.domain
            || x.spelling != y.spelling
            || !same_optional_range(x.packed_range, y.packed_range)
            || x.is_signed != y.is_signed || x.lsb_offset != y.lsb_offset
            || x.vhdl_std_logic_resolved != y.vhdl_std_logic_resolved
            || !std::ranges::equal(x.nested_types, y.nested_types,
                same_packed_type_metadata)) {
            return false;
        }
    }
    return true;
}

bool same_vhdl_array_metadata(
    const VhdlArrayMetadata& a, const VhdlArrayMetadata& b)
{
    if (!std::ranges::equal(a.element_types, b.element_types,
            same_packed_type_metadata)
        || a.index_subtype != b.index_subtype
        || a.element_spelling != b.element_spelling
        || a.element_named_type != b.element_named_type
        || a.element_domain != b.element_domain
        || a.unconstrained != b.unconstrained
        || a.flat_width != b.flat_width
        || !same_optional_range(
            a.index_base_range, b.index_base_range)
        || a.dimensions.size() != b.dimensions.size()) {
        return false;
    }
    for (std::size_t index = 0; index < a.dimensions.size(); ++index) {
        const auto& x = a.dimensions[index];
        const auto& y = b.dimensions[index];
        if (x.index_subtype != y.index_subtype
            || !same_optional_range(x.index_base_range, y.index_base_range)
            || !same_optional_range(x.range, y.range)
            || x.null != y.null || x.stride != y.stride
            || x.unconstrained != y.unconstrained) {
            return false;
        }
    }
    return true;
}

bool same_concurrent_signal_layout(
    const SignalInfo& left,
    const SignalInfo& right,
    const Signal& left_runtime,
    const Signal& right_runtime,
    const bool read_only = false)
{
    // A role the program only reads lowers identically for a `reg` and a
    // `wire`, whatever the net type of a plain wire.
    const bool interchangeable = read_only && plain_verilog_value(left)
        && plain_verilog_value(right);
    if (left.width != right.width
        || (!interchangeable && left.type_name != right.type_name)
        || left.vhdl_standard_mark != right.vhdl_standard_mark
        || left.vhdl_std_logic_resolved != right.vhdl_std_logic_resolved
        || left.nominal_type != right.nominal_type
        || left.builtin_nominal != right.builtin_nominal
        || left.hir_type != right.hir_type
        || left.source_domain != right.source_domain
        || left.resolution != right.resolution
        || left.is_signed != right.is_signed
        || left.systemverilog_scalar != right.systemverilog_scalar
        || (!interchangeable
            && (left.systemverilog_net_kind != right.systemverilog_net_kind
                // User-defined nettypes (kind none) compare by name
                // (IEEE 1800-2023 6.6.7).
                || (left.systemverilog_net_kind
                        == support::SystemVerilogNetKind::none
                    && left.systemverilog_net_type
                        != right.systemverilog_net_type)))
        || !same_optional_range(left.packed_range, right.packed_range)
        || !same_optional_range(left.integer_range, right.integer_range)
        || !same_optional_range(
            left.enumeration_range, right.enumeration_range)
        || left.enumeration_literals != right.enumeration_literals
        || static_cast<bool>(left.vhdl_array)
            != static_cast<bool>(right.vhdl_array)
        || left.vhdl_access || right.vhdl_access
        || left.vhdl_physical || right.vhdl_physical
        || !left.packed_members.empty() || !right.packed_members.empty()
        || !left.vhdl_mode_view_bindings.empty()
        || !right.vhdl_mode_view_bindings.empty()
        || left_runtime.value_kind != right_runtime.value_kind
        || left_runtime.resolution != right_runtime.resolution
        || left_runtime.initial_value.width()
            != right_runtime.initial_value.width()) {
        return false;
    }
    return !left.vhdl_array
        || same_vhdl_array_metadata(*left.vhdl_array, *right.vhdl_array);
}

// Scalar vhdlconst-v1 identities encode the effective subtype and value.
// Source spans and actual expression IDs are instance provenance, so compare
// the canonical identity and exact binding declaration instead. An
// iteration-invariant statement ignores the generate parameters' values.
bool same_concurrent_scalar_actuals(
    const semantic::SpecializedHirOverlay& first,
    const semantic::SpecializedHirOverlay& second,
    const bool iteration_invariant)
{
    if (first.unit != second.unit || first.scope != second.scope
        || first.language != second.language
        || (!iteration_invariant
            && first.hierarchy_identities != second.hierarchy_identities)
        || first.residual_expressions != second.residual_expressions
        || first.dependent_generates != second.dependent_generates
        || first.actual_identities.size()
            != second.actual_identities.size()) {
        return false;
    }
    for (std::size_t index = 0; index < first.actual_identities.size();
         ++index) {
        const auto& left = first.actual_identities[index];
        const auto& right = second.actual_identities[index];
        if (left.declaration != right.declaration
            || left.identity != right.identity
            || left.actual_declaration != right.actual_declaration) {
            return false;
        }
    }
    return true;
}

// What an actual's identity encodes, as its producer recorded it (owner
// 12-06: never read back from the identity's text). Verify mode checks the
// record against the identity's encoding (the text oracle stays there): the
// recorded form must be what the identity encodes, or `unclassified` (a
// producer that records none: the actual shares no template entry).
semantic::SpecializedHirActualForm template_actual_form(
    const semantic::SpecializedHirActualIdentity& actual)
{
    using Form = semantic::SpecializedHirActualForm;
    return semantic::checked_find("template actual form",
        [&] { return actual.form; },
        [&] {
            const std::string_view identity { actual.identity };
            if (identity.starts_with("sv-type-v3;")) {
                return Form::type;
            }
            return identity.starts_with("vhdlconst-v1;")
                    || identity.starts_with("vhdlcomposite-v1;")
                    || identity.starts_with("vhdl-real-v1;")
                    || identity.starts_with("vhdl-boolean-array-v2;")
                    || identity.starts_with("svconst-v3:")
                    || identity.starts_with("svscalar-v1:")
                    || identity.starts_with("svstring-v1;bytes=")
                ? Form::value
                : Form::other;
        },
        [](const Form recorded, const Form encoded) {
            return recorded == Form::unclassified || recorded == encoded;
        });
}

// A VHDL actual whose canonical identity is its resolved value
// (SpecializedHirActualForm::value: a scalar, real, composite, Boolean-array
// or string constant), evaluated once where the parent was elaborated
// (IEEE 1076-2008 14.4.2.1). Its source span and expression id
// say only where the association was written. A type, subtype, callable or
// expression actual, and a composite held in an elaborated read-only signal
// (vhdl_elaborated_bits), keep that provenance in the comparison.
bool vhdl_value_template_actual(
    const semantic::SpecializedHirActualIdentity& actual)
{
    return !actual.vhdl_type && !actual.systemverilog_type
        && !actual.vhdl_elaborated_subtype && !actual.vhdl_elaborated_bits
        && !actual.type_context && !actual.parameter_value
        && template_actual_form(actual) == semantic::SpecializedHirActualForm::value;
}

// Two actuals the same exact template entry serves: equal, or equal value
// actuals written at different associations (same_systemverilog_template_
// overlay does the same for SystemVerilog actuals).
bool same_vhdl_template_actual(
    const semantic::SpecializedHirActualIdentity& first,
    const semantic::SpecializedHirActualIdentity& second)
{
    if (first == second) {
        return true;
    }
    if (!vhdl_value_template_actual(first)
        || !vhdl_value_template_actual(second)) {
        return false;
    }
    auto provenance_free = first;
    provenance_free.actual_expression = second.actual_expression;
    provenance_free.source = second.source;
    return provenance_free == second;
}

// Two occurrences' overlays an exact template entry serves alike: equal but
// for value actuals' association provenance and, for an iteration-invariant
// statement, the generate parameters' values (REPLAN R1: identical instances
// written at different associations shared no entry).
// `context`: a class entry's deferred generics (sorted, REPLAN R5 S3),
// whose actuals need only be values on both sides.
bool same_vhdl_template_overlay(
    const semantic::SpecializedHirOverlay& first,
    const semantic::SpecializedHirOverlay& second,
    const bool ignore_hierarchy,
    const std::span<const semantic::DeclarationId> context = { })
{
    if (first.unit != second.unit || first.scope != second.scope
        || first.language != second.language
        || (!ignore_hierarchy
            && first.hierarchy_identities != second.hierarchy_identities)
        || first.residual_expressions != second.residual_expressions
        || first.dependent_generates != second.dependent_generates
        || first.actual_identities.size()
            != second.actual_identities.size()) {
        return false;
    }
    for (std::size_t index = 0; index < first.actual_identities.size();
         ++index) {
        const auto& left = first.actual_identities[index];
        const auto& right = second.actual_identities[index];
        if (!context.empty() && left.declaration == right.declaration
            && std::ranges::binary_search(context, left.declaration)) {
            if (!vhdl_value_template_actual(left)
                || !vhdl_value_template_actual(right)) {
                return false;
            }
            continue;
        }
        if (!same_vhdl_template_actual(left, right)) {
            return false;
        }
    }
    return true;
}

// A generate-relative path with every generate index written as `(*)`.
std::string iteration_erased_discriminator(const std::string_view path)
{
    std::string erased { "iteration-invariant:" };
    erased.reserve(erased.size() + path.size());
    std::size_t depth { };
    for (const char character : path) {
        if (character == '(') {
            if (depth++ == 0U) {
                erased += "(*)";
            }
        } else if (character == ')' && depth != 0U) {
            --depth;
        } else if (depth == 0U) {
            erased.push_back(character);
        }
    }
    return erased;
}

// FSIM_VHDL_ITERATION_TEMPLATES=0 lowers every iteration of a generate body
// separately (to compare snapshots).
// The elab-templates trace channel records why a statement is not
// iteration-invariant.
bool vhdl_iteration_trace_enabled() noexcept
{
    return support::trace_enabled(support::TraceChannel::elab_templates);
}

const bool vhdl_iteration_templates_enabled = [] {
    const char* setting = std::getenv("FSIM_VHDL_ITERATION_TEMPLATES");
    return setting == nullptr || std::string_view { setting } != "0";
}();

// REPLAN R5 S3: process templates shared across instances whose scalar
// generics differ (class lowering); FSIM_VHDL_CONTEXT_GENERICS=0 disables.
const bool vhdl_context_generics_enabled = [] {
    const char* setting = std::getenv("FSIM_VHDL_CONTEXT_GENERICS");
    return setting == nullptr || std::string_view { setting } != "0";
}();

// The formal positions of a compiler-served subprogram (vhdl native
// intrinsic) that it reads only as values: its result's length is not
// theirs (IEEE 1076-2008 numeric_std/numeric_bit, 16.8.5.3: TO_UNSIGNED
// and TO_SIGNED take their length from SIZE, the shifts and rotations
// from ARG). Any other intrinsic: none (every argument may shape).
std::uint32_t vhdl_native_value_formals(
    const semantic::VhdlNativeName name) noexcept
{
    using Name = semantic::VhdlNativeName;
    switch (name) {
    case Name::to_unsigned:
    case Name::to_signed:
        return 1U << 0U;
    case Name::shift_left:
    case Name::shift_right:
    case Name::rotate_left:
    case Name::rotate_right:
        return 1U << 1U;
    default:
        return 0U;
    }
}

template <typename T>
struct ContextScanVector : std::false_type { };
template <typename T, typename Allocator>
struct ContextScanVector<std::vector<T, Allocator>> : std::true_type { };
template <typename T>
struct ContextScanOptional : std::false_type { };
template <typename T>
struct ContextScanOptional<std::optional<T>> : std::true_type { };
template <typename T>
struct ContextScanPair : std::false_type { };
template <typename A, typename B>
struct ContextScanPair<std::pair<A, B>> : std::true_type { };
template <typename T>
struct ContextScanShared : std::false_type { };
template <typename T>
struct ContextScanShared<std::shared_ptr<T>> : std::true_type { };

// Which generic constants of a unit (`candidates`) a statement's lowering
// reads in other than a value role (REPLAN R5 S3). Every field of every
// record reachable from the statement is followed (boost::pfr), so a field
// added to a HIR record is scanned without a change here. A candidate is
// read as a value where it is an expression of the statement tree; it is
// `shaped` where it appears inside a subtype indication, as a slice or
// range bound or aggregate choice, or anywhere in a declaration or type of
// the unit the statement reaches (their elaboration is not the template's:
// a subtype, an initial value, a constant's value).
class VhdlContextGenericScan {
public:
    // By callee declaration: whether each formal (by position) is read in
    // a shape role of the callee (an empty entry while its scan runs).
    using CalleeShapes = std::unordered_map<std::uint32_t, std::vector<bool>>;

    VhdlContextGenericScan(const semantic::SpecializedHirUnit& unit,
        const semantic::Model& semantics,
        std::unordered_set<std::uint32_t> units,
        std::unordered_set<std::uint32_t> candidates,
        CalleeShapes& callee_shapes)
        : unit_ { unit }
        , semantics_ { semantics }
        , units_ { std::move(units) }
        , candidates_ { std::move(candidates) }
        , callee_shapes_ { callee_shapes }
    {
    }

    template <typename Value>
    void root(const Value& value)
    {
        visit(value, Role::value);
    }

    [[nodiscard]] const std::unordered_set<std::uint32_t>& shaped()
        const noexcept
    {
        return shaped_;
    }

private:
    enum class Role : std::uint8_t { value, shape };

    [[nodiscard]] std::optional<std::uint32_t> unit_of(
        const semantic::ScopeId scope) const
    {
        const auto& scopes = semantics_.scopes();
        if (!scope.valid() || scope.value() >= scopes.size()) {
            return std::nullopt;
        }
        return scopes[scope.value()].unit.value();
    }

    [[nodiscard]] bool in_units(const semantic::ScopeId scope) const
    {
        const auto unit = unit_of(scope);
        return unit && units_.contains(*unit);
    }

    // Which formals of `callee` (by position) its body reads in a shape
    // role: its return subtype, a local declaration, a loop range, an
    // aggregate choice, an argument a callee of its own shapes. None when
    // no body says (a foreign, implicit or STANDARD subprogram), or while
    // the callee's own scan runs (recursion).
    [[nodiscard]] std::optional<std::vector<bool>> callee_formal_shapes(
        const semantic::DeclarationId callee)
    {
        if (const auto found = callee_shapes_.find(callee.value());
            found != callee_shapes_.end()) {
            return found->second.empty() ? std::nullopt
                                         : std::optional { found->second };
        }
        const auto declaration = unit_.find_declaration(callee);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->callable
            || declaration->vhdl->callable->formals.empty()) {
            return std::nullopt;
        }
        const auto& specification = *declaration->vhdl;
        if (specification.native_intrinsic != 0U) {
            const auto* const intrinsic
                = semantic::vhdl_native_intrinsic(specification.native_intrinsic);
            const auto values = intrinsic != nullptr
                    && intrinsic->kind == semantic::VhdlNativeKind::function
                ? vhdl_native_value_formals(intrinsic->name) : 0U;
            std::vector<bool> shaped(specification.callable->formals.size());
            for (std::size_t index { }; index < shaped.size(); ++index) {
                shaped[index] = index >= 32U || (values & (1U << index)) == 0U;
            }
            callee_shapes_.emplace(callee.value(), shaped);
            return shaped;
        }
        // The executable body (a package subprogram's is in the package
        // body, which the specification does not name).
        const auto resolved = semantic::CompiledDesignResolver { unit_ }
                                  .resolve_vhdl_callable(callee)
                                  .unique();
        const auto body_id = resolved
            ? resolved->body : specification.completion.value_or(callee);
        const auto body = unit_.find_declaration(body_id);
        // No statements: no body this scan can read (a specification, an
        // implicit or foreign subprogram), so every argument shapes.
        if (!body || body->vhdl == nullptr || !body->vhdl->callable
            || body->vhdl->callable->foreign
            || body->vhdl->callable->formals.size()
                != specification.callable->formals.size()
            || body->vhdl->statements.empty()) {
            return std::nullopt;
        }
        callee_shapes_.emplace(callee.value(), std::vector<bool> { });
        std::unordered_set<std::uint32_t> units;
        for (const auto scope : { specification.scope, body->vhdl->scope }) {
            if (const auto unit = unit_of(scope)) {
                units.insert(*unit);
            }
        }
        std::unordered_set<std::uint32_t> formals;
        for (const auto* const profile :
            { &*specification.callable, &*body->vhdl->callable }) {
            for (const auto formal : profile->formals) {
                formals.insert(formal.value());
            }
        }
        VhdlContextGenericScan scan { unit_, semantics_, std::move(units),
            formals, callee_shapes_ };
        scan.subprogram_body_ = true;
        support::with_stack([&] {
            if (body->vhdl->callable->return_type) {
                scan.visit(*body->vhdl->callable->return_type, Role::shape);
            }
            for (const auto child : body->vhdl->children) {
                if (!formals.contains(child.value())) {
                    scan.declaration(child, Role::value);
                }
            }
            for (const auto statement : body->vhdl->statements) {
                scan.statement(statement);
            }
        });
        std::vector<bool> shaped(specification.callable->formals.size());
        for (std::size_t index { }; index < shaped.size(); ++index) {
            shaped[index] = scan.shaped().contains(
                    specification.callable->formals[index].value())
                || scan.shaped().contains(
                    body->vhdl->callable->formals[index].value());
        }
        callee_shapes_[callee.value()] = shaped;
        return shaped;
    }

    // The role of the argument at `index` of a call of `callee` whose
    // arguments name formals `formals` (no_formal or empty: by position).
    [[nodiscard]] Role argument_role(
        const std::optional<std::vector<bool>>& shapes,
        const std::vector<std::uint32_t>& formals, const std::size_t index,
        const Role role) const
    {
        if (!shapes) {
            return Role::shape;
        }
        const auto position = index < formals.size()
                && formals[index] != semantic::vhdl::no_formal
            ? std::size_t { formals[index] } : index;
        return position < shapes->size() && !(*shapes)[position] ? role
                                                                  : Role::shape;
    }

    // Once per record and role (a shape visit finds what a value visit
    // does, and more).
    [[nodiscard]] bool first(const std::uint32_t table,
        const std::uint32_t id, const Role role)
    {
        return visited_
            .insert((std::uint64_t { table } << 34U)
                | (std::uint64_t { static_cast<std::uint8_t>(role) } << 32U)
                | id)
            .second;
    }

    void declaration(const semantic::DeclarationId id, const Role role)
    {
        if (!id.valid()) {
            return;
        }
        if (candidates_.contains(id.value())) {
            if (role == Role::shape) {
                shaped_.insert(id.value());
            }
            return;
        }
        // A declaration is elaborated, not run by the template: whatever
        // reads a candidate there shapes it (a constant's value folds; a
        // process variable's initial value is checked at elaboration where
        // certain, owner V69). A subprogram's variable is elaborated at
        // each call (IEEE 1076-2008 14.6), so its initial value takes the
        // role the variable is read in; its subtype is a shape.
        const auto record = unit_.find_declaration(id);
        if (!record || record->vhdl == nullptr
            || !in_units(record->vhdl->scope)) {
            return;
        }
        const auto effective = subprogram_body_
                && record->vhdl->form
                    == semantic::vhdl::DeclarationForm::variable
                && !record->vhdl->shared
            ? role : Role::shape;
        if (!first(0U, id.value(), effective)) {
            return;
        }
        support::with_stack([&] {
            boost::pfr::for_each_field(*record->vhdl,
                [&](const auto& field) { visit(field, effective); });
        });
    }

    void type(const semantic::TypeId id)
    {
        if (!id.valid()) {
            return;
        }
        const auto record = unit_.find_type(id);
        if (!record || record->vhdl == nullptr) {
            return;
        }
        const auto declared = unit_.find_declaration(record->vhdl->declaration);
        if (!declared || declared->vhdl == nullptr
            || !in_units(declared->vhdl->scope)
            || !first(1U, id.value(), Role::shape)) {
            return;
        }
        support::with_stack([&] {
            boost::pfr::for_each_field(*record->vhdl,
                [&](const auto& field) { visit(field, Role::shape); });
        });
    }

    void expression(const semantic::ExpressionId id, const Role role)
    {
        if (!id.valid() || !first(2U, id.value(), role)) {
            return;
        }
        const auto record = unit_.find_expression(id);
        if (!record || record->vhdl == nullptr) {
            return;
        }
        const auto& node = *record->vhdl;
        using Kind = semantic::vhdl::ExpressionKind;
        // A range's bounds, a slice's bounds and an aggregate's choices
        // decide shapes; a slice's prefix and an element's value do not.
        const bool range = node.kind == Kind::binary
            && node.range_direction
                != semantic::vhdl::WrittenRangeDirection::none;
        // A subprogram call's argument takes the role its formal has in
        // the callee (an argument may give a result its length). A
        // predefined operator (no body) keeps its operands' role: on
        // scalars it yields a scalar.
        // A compiler-served operator (predefined, or of a standard
        // package) takes its result's length from its array operands
        // (IEEE 1076-2008 9.2, numeric_std 16.8.5.3), never from a scalar.
        std::optional<std::optional<std::vector<bool>>> call_shapes;
        if (node.resolved_declaration && !range) {
            const auto callee = unit_.find_declaration(*node.resolved_declaration);
            const bool served_operator
                = (node.kind == Kind::binary || node.kind == Kind::unary)
                && callee && callee->vhdl != nullptr
                && callee->vhdl->native_intrinsic != 0U;
            if (callee && callee->vhdl != nullptr && callee->vhdl->callable
                && !served_operator) {
                auto shapes = callee_formal_shapes(*node.resolved_declaration);
                if (shapes || (node.kind != Kind::binary
                        && node.kind != Kind::unary)) {
                    call_shapes.emplace(std::move(shapes));
                }
            }
        }
        support::with_stack([&] {
            boost::pfr::for_each_field(node, [&](const auto& field) {
                const void* const address = &field;
                if (address == &node.operands && call_shapes) {
                    for (std::size_t index { }; index < node.operands.size();
                         ++index) {
                        expression(node.operands[index],
                            argument_role(*call_shapes, node.resolved_formals,
                                index, role));
                    }
                    return;
                }
                if (address == &node.operands
                    && (range || node.kind == Kind::slice)) {
                    for (std::size_t index { }; index < node.operands.size();
                         ++index) {
                        expression(node.operands[index],
                            node.kind == Kind::slice && index == 0U
                                ? role : Role::shape);
                    }
                    return;
                }
                if (address == &node.associations) {
                    for (const auto& association : node.associations) {
                        visit(association.choices, Role::shape);
                        expression(association.value, role);
                    }
                    return;
                }
                visit(field, role);
            });
        });
    }

    void statement(const semantic::StatementId id)
    {
        if (!id.valid() || !first(3U, id.value(), Role::value)) {
            return;
        }
        const auto record = unit_.find_statement(id);
        if (!record || record->vhdl == nullptr) {
            return;
        }
        const auto& node = *record->vhdl;
        // A loop's range decides its iterations (its bounds and the
        // parameter's subtype, IEEE 1076-2008 10.10), which the lowering
        // may unroll or index statically.
        std::optional<std::optional<std::vector<bool>>> call_shapes;
        if (node.kind == semantic::vhdl::StatementKind::procedure_call) {
            call_shapes.emplace(node.resolved_procedure
                    ? callee_formal_shapes(*node.resolved_procedure)
                    : std::nullopt);
        }
        support::with_stack([&] {
            boost::pfr::for_each_field(node, [&](const auto& field) {
                const void* const address = &field;
                if (address == &node.procedure_arguments && call_shapes) {
                    for (std::size_t index { };
                         index < node.procedure_arguments.size(); ++index) {
                        const auto& argument = node.procedure_arguments[index];
                        visit(argument.formal, Role::shape);
                        visit(argument.conversion, Role::shape);
                        expression(argument.actual,
                            argument_role(*call_shapes, node.resolved_formals,
                                index, Role::value));
                    }
                    return;
                }
                visit(field,
                    address == &node.loop_initial
                            || address == &node.loop_limit
                            || address == &node.loop_range_type
                        ? Role::shape : Role::value);
            });
        });
    }

    template <typename Value>
    void visit(const Value& value, const Role role)
    {
        using Type = std::remove_cvref_t<Value>;
        if constexpr (std::is_same_v<Type, semantic::ExpressionId>) {
            expression(value, role);
        } else if constexpr (std::is_same_v<Type, semantic::StatementId>) {
            statement(value);
        } else if constexpr (std::is_same_v<Type, semantic::DeclarationId>) {
            declaration(value, role);
        } else if constexpr (std::is_same_v<Type, semantic::TypeId>) {
            type(value);
        } else if constexpr (std::is_arithmetic_v<Type> || std::is_enum_v<Type>
            || std::is_same_v<Type, std::string>) {
        } else if constexpr (std::is_same_v<Type,
                                 semantic::vhdl::SubtypeIndication>
            || std::is_same_v<Type, semantic::vhdl::RangeConstraint>) {
            boost::pfr::for_each_field(value,
                [&](const auto& field) { visit(field, Role::shape); });
        } else if constexpr (std::is_same_v<Type,
                                 semantic::vhdl::CaseAlternative>) {
            // Case choices are locally static (10.9).
            visit(value.choices, Role::shape);
            visit(value.statements, role);
        } else if constexpr (ContextScanVector<Type>::value) {
            for (const auto& item : value) {
                visit(item, role);
            }
        } else if constexpr (ContextScanOptional<Type>::value
            || ContextScanShared<Type>::value) {
            if (value) {
                visit(*value, role);
            }
        } else if constexpr (ContextScanPair<Type>::value) {
            visit(value.first, role);
            visit(value.second, role);
        } else if constexpr (std::is_aggregate_v<Type>
            && !std::is_array_v<Type>) {
            boost::pfr::for_each_field(value,
                [&](const auto& field) { visit(field, role); });
        }
        // Other ids (scopes, spans, origins, symbols) and classes name no
        // declaration of the unit's values.
    }

    const semantic::SpecializedHirUnit& unit_;
    const semantic::Model& semantics_;
    std::unordered_set<std::uint32_t> units_;
    std::unordered_set<std::uint32_t> candidates_;
    std::unordered_set<std::uint32_t> shaped_;
    std::unordered_set<std::uint64_t> visited_;
    CalleeShapes& callee_shapes_;
    // Scanning a subprogram body (callee_formal_shapes).
    bool subprogram_body_ { };
};

bool complete_systemverilog_template_actual(
    const semantic::SpecializedHirActualIdentity& actual)
{
    if (actual.vhdl_type || actual.vhdl_packed_value) {
        return false;
    }
    const auto form = template_actual_form(actual);
    return actual.systemverilog_type
        ? form == semantic::SpecializedHirActualForm::type
        : form == semantic::SpecializedHirActualForm::value;
}

bool same_systemverilog_template_type_actual(
    const std::optional<semantic::sv::TypeReference>& first,
    const std::optional<semantic::sv::TypeReference>& second)
{
    if (first.has_value() != second.has_value()) {
        return false;
    }
    if (!first) {
        return true;
    }

    auto left = *first;
    auto right = *second;
    left.target.source = { };
    right.target.source = { };
    if (left.packed_range) {
        left.packed_range->source = { };
    }
    if (right.packed_range) {
        right.packed_range->source = { };
    }
    return left == right;
}

// HIR actual source spans and expression IDs identify where an association
// came from. They do not affect a fully resolved specialization value. Keep
// every semantic identity, exact generated index, residual dependency and
// selected generate dependency in the key; ignore only that provenance after
// the actual has a complete canonical value or type identity.
bool same_systemverilog_template_overlay(
    const semantic::SpecializedHirOverlay& first,
    const semantic::SpecializedHirOverlay& second)
{
    if (first.unit != second.unit || first.scope != second.scope
        || first.language != second.language
        || first.hierarchy_identities != second.hierarchy_identities
        || first.residual_expressions != second.residual_expressions
        || first.dependent_generates != second.dependent_generates
        || first.actual_identities.size()
            != second.actual_identities.size()) {
        return false;
    }
    for (std::size_t index = 0; index < first.actual_identities.size();
         ++index) {
        const auto& left = first.actual_identities[index];
        const auto& right = second.actual_identities[index];
        if (left.declaration != right.declaration
            || !complete_systemverilog_template_actual(left)
            || !complete_systemverilog_template_actual(right)
            || left.identity != right.identity
            || left.actual_declaration != right.actual_declaration
            || !same_systemverilog_template_type_actual(
                left.systemverilog_type, right.systemverilog_type)) {
            return false;
        }
    }
    return true;
}

// A specialization without replacement records is a pure function of its
// overlay, so its generate occurrences are too.
bool overlay_determines_specialization(
    const semantic::SpecializedHirUnit& specialized)
{
    return specialized.systemverilog_declarations().empty()
        && specialized.vhdl_declarations().empty()
        && specialized.systemverilog_types().empty()
        && specialized.vhdl_types().empty()
        && specialized.systemverilog_expressions().empty()
        && specialized.vhdl_expressions().empty()
        && specialized.systemverilog_statements().empty()
        && specialized.vhdl_statements().empty()
        && specialized.systemverilog_processes().empty()
        && specialized.vhdl_processes().empty()
        && specialized.systemverilog_instances().empty()
        && specialized.vhdl_instances().empty();
}

bool same_systemverilog_process_source(
    const semantic::sv::Process& first,
    const semantic::sv::Process& second)
{
    return first.id == second.id
        && first.scope == second.scope
        && first.kind == second.kind
        && first.name == second.name
        && first.source == second.source
        && first.origin == second.origin
        && first.declarations == second.declarations
        && std::ranges::equal(first.sensitivities,
            second.sensitivities, [](const auto& left,
                                      const auto& right) {
                return left.edge == right.edge
                    && left.signal == right.signal
                    && left.expression == right.expression
                    && left.guard == right.guard
                    && left.source == right.source;
            })
        && first.statements == second.statements
        && first.concurrent_assertion == second.concurrent_assertion;
}

} // namespace

namespace {

/// Verify mode's comparison of a replayed VHDL occurrence with its own
/// lowering (REPLAN R5): `verified` when it could compare every operation,
/// `difference` the first differing position (or the shorter size).
struct VhdlReplayVerdict {
    bool verified { };
    std::optional<std::size_t> difference;
    const char* what { "" };
};

} // namespace

bool remap_operation_signals(
    Operation& operation,
    const std::function<bool(SignalId&)>& rename,
    const std::optional<std::pair<std::string_view, std::string_view>>
        hierarchy,
    bool* const operation_changed)
{
    bool changed { };
    const auto map_signal = runtime::simir::signal_field_rewrite([&](SignalId& signal) {
        const auto previous = signal;
        if (!rename(signal)) {
            return false;
        }
        changed = changed || signal != previous;
        return true;
    });
    bool accepted { };
    visit_operation([&](auto& value) {
        using Type = std::decay_t<decltype(value)>;
        if constexpr (std::is_same_v<Type, DebugPoint>) {
            if (hierarchy && !value.scope.empty()) {
                const auto [from_hierarchy, to_hierarchy] = *hierarchy;
                const auto scope = std::string_view { value.scope };
                if (!scope.starts_with(from_hierarchy)
                    || (scope.size() > from_hierarchy.size()
                        && scope[from_hierarchy.size()] != '.')) {
                    return;
                }
                const auto remapped = std::string { to_hierarchy }
                    + std::string { scope.substr(from_hierarchy.size()) };
                changed = changed || value.scope != remapped;
                value.scope = remapped;
            }
            accepted = true;
        } else if constexpr (std::is_same_v<Type, ReadSignal>) {
            accepted = map_signal(value.signal)
                && (!value.clock || map_signal(*value.clock))
                && (!value.gate || map_signal(*value.gate));
        } else if constexpr (std::is_same_v<Type, SignalEvent>
            || std::is_same_v<Type, SignalLastValue>
            || std::is_same_v<Type, SignalLastEvent>
            || std::is_same_v<Type, SignalActive>
            || std::is_same_v<Type, SignalLastActive>
            || std::is_same_v<Type, SignalDriving>
            || std::is_same_v<Type, SignalDrivingValue>) {
            accepted = map_signal(value.signal);
        } else if constexpr (std::is_same_v<Type, WriteBlocking>
            || std::is_same_v<Type, WriteUpdate>
            || std::is_same_v<Type, WriteBlockingSlice>
            || std::is_same_v<Type, WriteUpdateSlice>
            || std::is_same_v<Type, WriteUpdateDynamicPartSlice>
            || std::is_same_v<Type, WriteProjected>
            || std::is_same_v<Type, WriteProjectedSlice>
            || std::is_same_v<Type, WriteProjectedDynamicSlice>
            || std::is_same_v<Type, WriteProjectedWaveformSlice>
            || std::is_same_v<Type, WriteProjectedWaveformDynamicSlice>
            || std::is_same_v<Type, WriteBlockingDynamicSlice>
            || std::is_same_v<Type, WriteUpdateDynamicSlice>) {
            accepted = map_signal(value.signal);
        } else if constexpr (std::is_same_v<Type, WriteAfter>
            || std::is_same_v<Type, WriteInertial>
            || std::is_same_v<Type, WriteProjectedWaveform>
            || std::is_same_v<Type, WriteAfterSlice>
            || std::is_same_v<Type, WriteInertialSlice>
            || std::is_same_v<Type, WriteNetDelay>
            || std::is_same_v<Type, WriteAfterDynamicSlice>
            || std::is_same_v<Type, WriteBlockingDynamicPartSlice>
            || std::is_same_v<Type, WriteAfterDynamicPartSlice>
            || std::is_same_v<Type, WriteInertialDynamicSlice>
            || std::is_same_v<Type, WriteInertialDynamicPartSlice>
            || std::is_same_v<Type, WriteDelayed>
            || std::is_same_v<Type, ForceSignalSlice>
            || std::is_same_v<Type, ReleaseSignalSlice>
            || std::is_same_v<Type, VitalTimingCheck>
            || std::is_same_v<Type, VitalDelay>
            || std::is_same_v<Type, SignalStrengthText>
            || std::is_same_v<Type, WriteContainerObject>
            || std::is_same_v<Type, WriteContainerObjectElement>
            || std::is_same_v<Type, WriteContainerObjectString>
            || std::is_same_v<Type, WaitOn>
            || std::is_same_v<Type, WaitPla>
            || std::is_same_v<Type, WaitOrder>
            || std::is_same_v<Type, EventTriggered>
            || std::is_same_v<Type, EventAlias>
            || std::is_same_v<Type, EventArrayElement>) {
            // Names signals in ways this renaming does not cover.
            accepted = false;
        } else if constexpr (std::is_same_v<Type, InvokeSubprogram>) {
            // The signals the call binds the program's slots to (REPLAN R3);
            // the program names no instance's objects (its sharing key).
            accepted = std::ranges::all_of(value.signals,
                [&](auto& signal) { return map_signal(signal); });
        } else {
            // In place (no hierarchy), an operation that names no signal
            // keeps its meaning; a template moved to another hierarchy
            // takes only these.
            accepted = !hierarchy
                || std::is_same_v<Type, WaitSensitivity>
                || std::is_same_v<Type, CopyRegister>
                || std::is_same_v<Type, IntegerCheck>
                // A source location, a message and a condition register.
                || std::is_same_v<Type, Assert>
                // Output text and registers: text the lowering formats
                // from this instance's path (%m, 21.2.1.6) counts in
                // Lowerer::hir_instance_path_uses, which every template
                // store checks, so the text of a stored template names no
                // instance (REPLAN R5 S7).
                || std::is_same_v<Type, Display>
                || std::is_same_v<Type, FormatDisplay>
                || std::is_same_v<Type, StringDisplay>
                || std::is_same_v<Type, TimeDisplay>
                // $finish/$stop (20.2): an optional status register.
                || std::is_same_v<Type, Stop>
                || std::is_same_v<Type, LoadConstant>
                || std::is_same_v<Type, DynamicInsert>
                || std::is_same_v<Type, DynamicPartInsert>
                || std::is_same_v<Type, DynamicPartSelect>
                || std::is_same_v<Type, IntegerBinary>
                || std::is_same_v<Type, DynamicExtract>
                || std::is_same_v<Type, CallableFramePop>
                || std::is_same_v<Type, CallableFramePush>
                || std::is_same_v<Type, Call>
                || std::is_same_v<Type, Jump>
                // Constant drivers end in Halt (no signal or path).
                || std::is_same_v<Type, Halt>
                || std::is_same_v<Type, Binary>
                || std::is_same_v<Type, UnaryNot>
                || std::is_same_v<Type, LogicalNot>
                || std::is_same_v<Type, LogicalBinary>
                || std::is_same_v<Type, Reduction>
                || std::is_same_v<Type, Shift>
                || std::is_same_v<Type, Concatenate>
                || std::is_same_v<Type, ConditionalSelect>
                || std::is_same_v<Type, Branch>
                || std::is_same_v<Type, Insert>
                || std::is_same_v<Type, Return>
                || std::is_same_v<Type, Extract>;
        }
    }, operation);
    if (operation_changed != nullptr) {
        *operation_changed = changed;
    }
    return accepted;
}

namespace {

/// The comparison VhdlReplayVerdict reports: lists ShareAccess compares are
/// compared whole (signals by identity); any other list per position by
/// operation kind and by the signals it names, in remap_operation_signals'
/// order and in visit_operation_signal_operands' (so an operation the
/// renaming does not cover is still compared by its signal operands); a
/// list holding an operation the renaming refuses is not verified. The
/// static sensitivity and drivers are compared as sets.
template <typename Fresh>
VhdlReplayVerdict vhdl_replay_difference(
    const ProcessInstanceProgram& replayed, const Fresh& fresh)
{
    using runtime::simir::operation_list_detail::ShareAccess;
    VhdlReplayVerdict verdict;
    const auto& left = replayed.operations;
    const auto& right = fresh.operations;
    if (left.size() != right.size()) {
        verdict.verified = true;
        verdict.difference = std::min(left.size(), right.size());
        verdict.what = "operation count";
        return verdict;
    }
    if (!std::ranges::is_permutation(replayed.static_sensitivity, fresh.static_sensitivity)) {
        verdict.verified = true;
        verdict.difference = 0U;
        verdict.what = "static sensitivity";
        return verdict;
    }
    if (!std::ranges::is_permutation(replayed.driver_regions, fresh.driver_regions)) {
        verdict.verified = true;
        verdict.difference = 0U;
        verdict.what = "driver regions";
        return verdict;
    }
    if (ShareAccess::comparable(left) && ShareAccess::comparable(right)) {
        verdict.verified = true;
        if (!ShareAccess::same_operations(left, right)) {
            std::size_t at = 0U;
            for (; at < left.size(); ++at) {
                runtime::simir::OperationList one;
                runtime::simir::OperationList other;
                one.push_back(left.expanded(at));
                other.push_back(right.expanded(at));
                if (!ShareAccess::same_operations(one, other)) {
                    break;
                }
            }
            verdict.difference = at;
            verdict.what = "operation";
        }
        return verdict;
    }
    std::vector<SignalId> left_signals;
    std::vector<SignalId> right_signals;
    for (std::size_t at = 0U; at < left.size(); ++at) {
        auto one = left.expanded(at);
        auto other = right.expanded(at);
        bool same_kind = false;
        runtime::simir::visit_operation([&](const auto& value) {
            same_kind = runtime::simir::operation_holds<std::decay_t<decltype(value)>>(other);
        }, one);
        if (!same_kind) {
            verdict.verified = true;
            verdict.difference = at;
            verdict.what = "operation kind";
            return verdict;
        }
        left_signals.clear();
        right_signals.clear();
        const auto collect = [](std::vector<SignalId>& into) {
            return [&into](SignalId& signal) {
                into.push_back(signal);
                return true;
            };
        };
        if (!remap_operation_signals(one, collect(left_signals), std::nullopt)
            || !remap_operation_signals(other, collect(right_signals), std::nullopt)) {
            return verdict;
        }
        runtime::simir::visit_operation_signal_operands(one,
            [&](const SignalId signal) { left_signals.push_back(signal); });
        runtime::simir::visit_operation_signal_operands(other,
            [&](const SignalId signal) { right_signals.push_back(signal); });
        if (left_signals != right_signals) {
            verdict.verified = true;
            verdict.difference = at;
            verdict.what = "signal operands";
            return verdict;
        }
    }
    verdict.verified = true;
    return verdict;
}

} // namespace

namespace {

// The path of interface member role `role` (an interface port and a member
// of the interface it connects, 25.5) in instance `instance`: the path a
// read through that port names (`top.u.b.clk`), built from the two
// declarations (REPLAN R5 S7); none for another role.
std::optional<std::string> systemverilog_interface_member_path(
    const semantic::CompiledDesign& design,
    const SystemVerilogTemplateSignalRole& role,
    const std::string_view instance)
{
    if (!role.interface_member) {
        return std::nullopt;
    }
    const auto port = design.find_declaration(role.declaration);
    const auto member = design.find_declaration(*role.interface_member);
    if (!port || port->systemverilog == nullptr || !member
        || member->systemverilog == nullptr) {
        return std::nullopt;
    }
    return std::string { instance } + "." + port->systemverilog->name + "."
        + member->systemverilog->name;
}

bool remap_concurrent_operation(
    Operation& operation,
    const std::map<SignalId, SignalId>& signals,
    const std::string_view from_hierarchy,
    const std::string_view to_hierarchy,
    bool* const operation_changed = nullptr)
{
    return remap_operation_signals(operation,
        [&](SignalId& signal) {
            const auto found = signals.find(signal);
            if (found == signals.end()) {
                return false;
            }
            signal = found->second;
            return true;
        },
        std::pair { from_hierarchy, to_hierarchy }, operation_changed);
}

std::optional<std::vector<SystemVerilogTemplateSignalRole>>
resolve_systemverilog_template_roles(
    const Lowerer& lowerer,
    const std::span<const SystemVerilogTemplateSignalRole> source_roles)
{
    std::map<semantic::DeclarationId,
        std::vector<Lowerer::HirConcurrentContainerElementSignal>>
        element_bindings;
    std::vector<SystemVerilogTemplateSignalRole> target_roles;
    target_roles.reserve(source_roles.size());
    bool compatible = true;
    for (std::size_t index = 0;
         compatible && index < source_roles.size(); ++index) {
        const auto& role = source_roles[index];
        if (role.interface_member) {
            const auto actual = lowerer.hir_interface_port_member_signal(
                role.declaration, *role.interface_member);
            if (!actual) {
                compatible = false;
                break;
            }
            const auto read_only
                = lowerer.hir_concurrent_signal_read_only(*actual);
            auto target = role;
            target.signal = *actual;
            target.read_only = read_only;
            target.readable = true;
            target.writable = !read_only;
            target_roles.push_back(std::move(target));
            continue;
        }
        if (role.container_element_ordinal) {
            auto [found, inserted] = element_bindings.try_emplace(
                role.declaration);
            if (inserted) {
                found->second =
                    lowerer.hir_concurrent_container_element_signals(
                        role.declaration);
            }
            const auto ordinal
                = *role.container_element_ordinal;
            if (ordinal < found->second.size()
                && found->second[ordinal].ordinal == ordinal) {
                const auto& element = found->second[ordinal];
                target_roles.push_back({
                    role.declaration,
                    element.signal,
                    ordinal,
                    element.container_type,
                    element.read_only,
                    element.readable,
                    element.writable,
                });
            } else {
                compatible = false;
            }
        } else {
            if (role.container_type) {
                compatible = false;
                break;
            }
            const auto actual = lowerer.hir_concurrent_port_signal(
                role.declaration);
            if (!actual) {
                compatible = false;
                break;
            }
            const auto read_only
                = lowerer.hir_concurrent_signal_read_only(*actual);
            target_roles.push_back({
                role.declaration,
                *actual,
                std::nullopt,
                std::nullopt,
                read_only,
                true,
                !read_only,
            });
        }
    }
    if (!compatible) {
        return std::nullopt;
    }
    return target_roles;
}

} // namespace

std::optional<std::map<SignalId, SignalId>>
make_systemverilog_template_signal_remap(
    const std::span<const SystemVerilogTemplateSignalRole> source_roles,
    const std::span<const SystemVerilogTemplateSignalRole> target_roles,
    const SignalInfoView signal_info,
    const std::span<const Signal> signals)
{
    // The declaration, the container element, the interface member.
    using RoleKey = std::tuple<std::uint32_t, std::optional<std::uint32_t>,
        std::optional<std::uint32_t>>;
    const auto member_of = [](const SystemVerilogTemplateSignalRole& role) {
        return role.interface_member
            ? std::optional<std::uint32_t> { role.interface_member->value() }
            : std::nullopt;
    };
    if (source_roles.empty() || source_roles.size() != target_roles.size()) {
        return std::nullopt;
    }

    std::map<RoleKey, const SystemVerilogTemplateSignalRole*> targets;
    for (const auto& target : target_roles) {
        if (target.container_element_ordinal.has_value()
                != target.container_type.has_value()
            || !targets.emplace(
                    RoleKey { target.declaration.value(),
                        target.container_element_ordinal, member_of(target) },
                    &target).second) {
            return std::nullopt;
        }
    }

    std::map<SignalId, SignalId> remap;
    std::set<SignalId> source_signals;
    std::set<SignalId> target_signals;
    std::set<RoleKey> source_keys;
    for (const auto& source : source_roles) {
        const RoleKey key {
            source.declaration.value(),
            source.container_element_ordinal,
            member_of(source),
        };
        const auto target = targets.find(key);
        if (!source_keys.insert(key).second
            || target == targets.end()
            || source.container_element_ordinal.has_value()
                != source.container_type.has_value()
            || source.container_element_ordinal
                != target->second->container_element_ordinal
            || source.container_type != target->second->container_type
            || source.read_only != target->second->read_only
            || source.readable != target->second->readable
            || source.writable != target->second->writable
            || source.signal >= signal_info.size()
            || source.signal >= signals.size()
            || target->second->signal >= signal_info.size()
            || target->second->signal >= signals.size()
            || !same_concurrent_signal_layout(
                signal_info[source.signal],
                signal_info[target->second->signal],
                signals[source.signal],
                signals[target->second->signal],
                !source.written
                    || (source.read_only && !source.writable
                        && target->second->read_only
                        && !target->second->writable))
            || !source_signals.insert(source.signal).second
            || !target_signals.insert(target->second->signal).second) {
            return std::nullopt;
        }
        remap.emplace(source.signal, target->second->signal);
    }
    if (source_keys.size() != targets.size()) {
        return std::nullopt;
    }
    return remap;
}

template<class Remaps>
bool remap_template_operations(
    OperationList& operations,
    const std::map<SignalId, SignalId>& signal_remap,
    const std::string_view from_hierarchy,
    const std::string_view to_hierarchy,
    const Remaps& remaps)
{
    for (std::size_t index = 0; index < operations.size(); ++index) {
        // A template's operations all passed remap_concurrent_operation when
        // it was cached; only signal operands and debug scopes change.
        const auto& stored = std::as_const(operations)[index];
        if (!visit_operation(remaps, stored)) {
            continue;
        }
        // A debug point without an instruction override is remapped from
        // its canonical (body) scope: an earlier point of the same scope may
        // already have remapped it, which expanded() would apply.
        const bool canonical_point = operation_holds<DebugPoint>(stored)
            && !runtime::simir::operation_list_detail::ShareAccess::
                has_instruction_override(operations, index);
        auto operation = canonical_point ? Operation { stored }
                                         : operations.expanded(index);
        bool changed { };
        if (!remap_concurrent_operation(
                operation, signal_remap, from_hierarchy, to_hierarchy,
                &changed)) {
            return false;
        }
        if (!changed) {
            continue;
        }
        const auto* const point = operation_get_if<DebugPoint>(&operation);
        const auto* const canonical = operation_get_if<DebugPoint>(&stored);
        if (canonical_point && point != nullptr
            && point->kind == canonical->kind
            && point->source == canonical->source) {
            // Only the scope differs: remap the body's scope instead of
            // overriding the operation.
            runtime::simir::operation_list_detail::ShareAccess::
                remap_debug_scope(operations, canonical->scope,
                    point->scope);
            continue;
        }
        operations.replace(index, std::move(operation));
    }
    return true;
}

// The SystemVerilog processes an instance replays from a template (REPLAN
// R5 S7): always procedures, and initial procedures, a variable
// declaration's initializer among them (IEEE 1800-2023 6.8, 9.2.1), which
// run once and are no more instance specific than an always procedure the
// template's guards admit.
namespace {

bool systemverilog_template_process_kind(const semantic::sv::ProcessKind kind)
{
    switch (kind) {
    case semantic::sv::ProcessKind::always:
    case semantic::sv::ProcessKind::always_ff:
    case semantic::sv::ProcessKind::always_comb:
    case semantic::sv::ProcessKind::initial:
        return true;
    case semantic::sv::ProcessKind::always_latch:
    case semantic::sv::ProcessKind::final:
        return false;
    }
    return false;
}

} // namespace

template<class ProcessInstance>
bool remap_systemverilog_template_process(
    ProcessInstance& process,
    const std::map<SignalId, SignalId>& signal_remap,
    const std::string_view from_hierarchy,
    const std::string_view to_hierarchy,
    const SignalInfoView signal_info)
{
    if (process.switch_source || process.switch_target
        || process.switch_control) {
        return false;
    }

    if (!remap_template_operations(process.operations, signal_remap,
            from_hierarchy, to_hierarchy,
            [](const auto& value) {
                using Type = std::decay_t<decltype(value)>;
                return std::is_same_v<Type, DebugPoint>
                    || std::is_same_v<Type, ReadSignal>
                    || std::is_same_v<Type, WriteBlocking>
                    || std::is_same_v<Type, WriteUpdate>
                    || std::is_same_v<Type, WriteBlockingSlice>
                    || std::is_same_v<Type, WriteUpdateSlice>
                    || std::is_same_v<Type, WriteUpdateDynamicPartSlice>
                    || std::is_same_v<Type, WriteProjected>
                    || std::is_same_v<Type, WriteProjectedSlice>;
            })) {
        return false;
    }

    auto sensitivities = process.static_sensitivity;
    for (auto& sensitivity : sensitivities) {
        const auto found = signal_remap.find(sensitivity.signal);
        if (found == signal_remap.end()
            || found->second >= signal_info.size()) {
            return false;
        }
        sensitivity.signal = found->second;
    }
    normalize_sensitivities(sensitivities);
    std::ranges::sort(sensitivities, {},
        [&](const Sensitivity& sensitivity) {
            return std::tuple {
                std::string_view {
                    signal_info[sensitivity.signal].name },
                static_cast<std::uint8_t>(sensitivity.edge),
                sensitivity.offset,
                sensitivity.width,
            };
        });
    if (std::ranges::adjacent_find(sensitivities)
        != sensitivities.end()) {
        return false;
    }

    auto drivers = process.driver_regions;
    for (auto& driver : drivers) {
        const auto found = signal_remap.find(driver.signal);
        if (found == signal_remap.end()) {
            return false;
        }
        driver.signal = found->second;
    }

    process.static_sensitivity = std::move(sensitivities);
    process.driver_regions = std::move(drivers);
    return true;
}

bool remap_systemverilog_template_process(
    Process& process,
    const std::map<SignalId, SignalId>& signal_remap,
    const std::string_view from_hierarchy,
    const std::string_view to_hierarchy,
    const SignalInfoView signal_info)
{
    return remap_systemverilog_template_process<Process>(
        process, signal_remap, from_hierarchy, to_hierarchy, signal_info);
}

std::uint32_t HierarchyBuilder::overlay_class(
    const semantic::SpecializedHirUnit& specialized)
{
    auto& cache = specialization_cache(specialized);
    if (cache.overlay_class != SpecializationCache::unassigned) {
        return cache.overlay_class;
    }
    const auto& overlay = specialized.specialization();
    // An overlay with an incomplete actual matches nothing, itself included.
    if (!same_systemverilog_template_overlay(overlay, overlay)) {
        cache.overlay_class = no_overlay_class;
        return no_overlay_class;
    }
    // A specialization its overlay determines evaluates every constant as
    // the rest of its class does, so the class shares one result set.
    const bool determined = overlay_determines_specialization(specialized);
    auto& unit_classes = overlay_classes_of_unit_[overlay.unit.value()];
    for (const auto index : unit_classes) {
        if (same_systemverilog_template_overlay(overlay_classes_[index], overlay)) {
            cache.overlay_class = index;
            cache.overlay_determined = determined;
            if (determined && overlay_class_constants_[index] != nullptr) {
                cache.constants = overlay_class_constants_[index];
            }
            return index;
        }
    }
    cache.overlay_class = static_cast<std::uint32_t>(overlay_classes_.size());
    cache.overlay_determined = determined;
    unit_classes.push_back(cache.overlay_class);
    overlay_classes_.push_back(overlay);
    overlay_class_constants_.push_back(determined ? cache.constants : nullptr);
    return cache.overlay_class;
}

hierarchy_sv_generate_detail::CollectionResult
HierarchyBuilder::collect_generate_occurrences(const semantic::sv::Unit& unit,
    const std::string& path,
    const semantic::SpecializedHirUnit& specialized)
{
    if (unit.generates.empty()
        || !overlay_determines_specialization(specialized)) {
        return hierarchy_sv_generate_detail::collect_occurrences(
            unit, path, specialized);
    }
    const auto relocate = [&](std::vector<
                                  hierarchy_sv_generate_detail::Occurrence>
                                  occurrences) {
        for (auto& occurrence : occurrences) {
            if (occurrence.path.empty()) {
                occurrence.path = path;
            } else if (!path.empty()) {
                occurrence.path = path + "." + occurrence.path;
            }
            // The scope that holds the generate moves with the path.
            if (occurrence.parent_path.empty()) {
                occurrence.parent_path = path;
            } else if (!path.empty()) {
                occurrence.parent_path = path + "." + occurrence.parent_path;
            }
        }
        return occurrences;
    };
    const auto overlay = overlay_class(specialized);
    auto& templates = generate_occurrence_templates_[unit.id];
    for (const auto& cached : templates) {
        if (overlay != no_overlay_class && cached.overlay_class == overlay) {
            return { relocate(cached.occurrences), std::nullopt };
        }
    }
    auto collected = hierarchy_sv_generate_detail::collect_occurrences(
        unit, {}, specialized);
    if (collected.diagnostic) {
        return hierarchy_sv_generate_detail::collect_occurrences(
            unit, path, specialized);
    }
    templates.push_back({ overlay, collected.occurrences });
    collected.occurrences = relocate(std::move(collected.occurrences));
    return collected;
}

// A statement inside iterative generate bodies sees each iteration through
// the generate parameters and the declarations of those bodies, which the
// iteration elaborates afresh (IEEE 1076-2008 11.8, 14.5.3). Lowering the
// statement is the same in every iteration, up to the signals it names and
// its hierarchy names, when it names no generate parameter, nothing that
// depends on the hierarchy, and of those bodies' declarations only signals
// whose subtypes are themselves iteration-independent: replay rebinds such
// signals and renames the process. The check is syntactic and conservative:
// any identifier token spelled like a generate parameter or like another
// declaration of those bodies disqualifies the statement, which also covers
// names that are resolved only by their spelling.
std::vector<semantic::DeclarationId> HierarchyBuilder::vhdl_context_generics(
    const semantic::vhdl::Unit& entity, const semantic::vhdl::Unit& owner,
    const semantic::SpecializedHirUnit& specialized,
    const semantic::StatementId statement,
    const std::optional<semantic::ProcessId> process_source)
{
    // The unit's scalar generic constants with a value actual here
    // (integer or Boolean, as the scalar entries take them).
    std::vector<semantic::DeclarationId> candidates;
    for (const auto& actual : specialized.specialization().actual_identities) {
        const auto formal = specialized.find_declaration(actual.declaration);
        if (formal && formal->vhdl != nullptr
            && formal->vhdl->form
                == semantic::vhdl::DeclarationForm::generic_constant
            && formal->vhdl->subtype
            && (formal->vhdl->subtype->domain
                    == semantic::vhdl::ValueDomain::integer
                || formal->vhdl->subtype->domain
                    == semantic::vhdl::ValueDomain::boolean)
            && vhdl_value_template_actual(actual)) {
            candidates.push_back(actual.declaration);
        }
    }
    if (candidates.empty()) {
        return candidates;
    }
    const auto key = std::tuple { owner.id.value(), statement.value(),
        process_source ? process_source->value() + 1U : 0U };
    auto found = vhdl_context_generic_statements_.find(key);
    if (found == vhdl_context_generic_statements_.end()) {
        // The generics of the unit that the statement reads only as values
        // (a property of the unit's HIR, the same for every instance).
        std::unordered_set<std::uint32_t> generics;
        for (const auto declaration : entity.declarations) {
            const auto formal = specialized.find_declaration(declaration);
            if (formal && formal->vhdl != nullptr
                && formal->vhdl->form
                    == semantic::vhdl::DeclarationForm::generic_constant) {
                generics.insert(declaration.value());
            }
        }
        VhdlContextGenericScan scan { specialized, compiled_->semantics,
            { entity.id.value(), owner.id.value() }, generics,
            vhdl_callee_formal_shapes_ };
        if (process_source) {
            if (const auto process = specialized.find_process(*process_source);
                process && process->vhdl != nullptr) {
                scan.root(*process->vhdl);
            } else {
                generics.clear();
            }
        } else if (const auto source = specialized.find_statement(statement);
                   source && source->vhdl != nullptr) {
            scan.root(*source->vhdl);
        } else {
            generics.clear();
        }
        std::vector<semantic::DeclarationId> value_only;
        for (const auto declaration : entity.declarations) {
            if (generics.contains(declaration.value())
                && !scan.shaped().contains(declaration.value())) {
                value_only.push_back(declaration);
            }
        }
        std::ranges::sort(value_only);
        found = vhdl_context_generic_statements_.emplace(key,
            std::move(value_only)).first;
    }
    std::vector<semantic::DeclarationId> context;
    std::ranges::sort(candidates);
    std::ranges::set_intersection(candidates, found->second,
        std::back_inserter(context));
    return context;
}

const semantic::SpecializedHirUnit& HierarchyBuilder::vhdl_class_specialization(
    const semantic::SpecializedHirUnit& specialized,
    const std::span<const semantic::DeclarationId> context)
{
    if (!vhdl_class_base_ || *vhdl_class_base_ != specialized.specialization()
        || !std::ranges::equal(vhdl_class_base_generates_,
            specialized.selected_generates())) {
        vhdl_class_specializations_.clear();
        vhdl_class_base_ = specialized.specialization();
        vhdl_class_base_generates_.assign(
            specialized.selected_generates().begin(),
            specialized.selected_generates().end());
    }
    auto& unit = vhdl_class_specializations_[
        std::vector<semantic::DeclarationId>(context.begin(), context.end())];
    if (!unit) {
        std::vector<semantic::SpecializedHirActualIdentity> deferred;
        deferred.reserve(context.size());
        for (const auto declaration : context) {
            semantic::SpecializedHirActualIdentity actual;
            actual.declaration = declaration;
            actual.form = semantic::SpecializedHirActualForm::run_time;
            deferred.push_back(std::move(actual));
        }
        unit = std::make_unique<semantic::SpecializedHirUnit>(
            specialized.with_local_actual_identities(deferred));
    }
    return *unit;
}

bool HierarchyBuilder::vhdl_statement_iteration_invariant(
    const semantic::vhdl::Unit& owner,
    const semantic::SpecializedHirUnit& specialized,
    const semantic::StatementId statement_id)
{
    if (const auto cached = vhdl_iteration_invariant_statements_.find(
            statement_id.value());
        cached != vhdl_iteration_invariant_statements_.end()) {
        return cached->second;
    }
    const auto statement = specialized.find_statement(statement_id);
    if (!statement || statement->vhdl == nullptr) {
        return false;
    }
    const auto& scopes = compiled_->semantics.scopes();
    // Whether `inner` is `outer` or nested in it.
    const auto within = [&](const semantic::ScopeId outer,
                            semantic::ScopeId inner) {
        for (std::size_t steps { }; steps < scopes.size(); ++steps) {
            if (inner == outer) {
                return true;
            }
            if (!inner.valid() || inner.value() >= scopes.size()
                || scopes[inner.value()].id != inner
                || !scopes[inner.value()].parent) {
                return false;
            }
            inner = *scopes[inner.value()].parent;
        }
        return false;
    };
    std::vector<const semantic::vhdl::GenerateRegion*> regions;
    const auto collect = [&](const auto& self,
                             const std::vector<semantic::vhdl::GenerateRegion>&
                                 candidates) -> void {
        for (const auto& region : candidates) {
            if (region.kind == semantic::vhdl::GenerateKind::iterative
                && within(region.scope, statement->vhdl->scope)) {
                regions.push_back(&region);
            }
            self(self, region.nested);
        }
    };
    collect(collect, owner.generates);
    const auto local = [&](const semantic::ScopeId scope) {
        return std::ranges::any_of(regions,
            [&](const semantic::vhdl::GenerateRegion* region) {
                return within(region->scope, scope);
            });
    };

    // Spellings that refer to the iteration: generate parameters, then the
    // bodies' declarations other than iteration-independent signals.
    std::vector<std::string_view> variant_names;
    const auto names_variant = [&](const std::string_view text) {
        if (text.find('\\') != std::string_view::npos) {
            return true;
        }
        std::size_t index { };
        while (index < text.size()) {
            const auto character = static_cast<unsigned char>(text[index]);
            if (!std::isalpha(character) && character != '_') {
                ++index;
                continue;
            }
            const auto begin = index;
            while (index < text.size()
                && (std::isalnum(static_cast<unsigned char>(text[index]))
                    || text[index] == '_')) {
                ++index;
            }
            const auto token = text.substr(begin, index - begin);
            if (std::ranges::any_of(variant_names,
                    [&](const std::string_view name) {
                        return support::equal_ignoring_ascii_case(
                            name, token);
                    })) {
                if (vhdl_iteration_trace_enabled()) {
                    support::trace(support::TraceChannel::elab_templates,
                        "iteration-variant: token " + std::string(token)
                            + " in " + std::string(text));
                }
                return true;
            }
        }
        return false;
    };
    const auto& types = compiled_->semantics.types();
    const auto type_invariant = [&](const semantic::TypeId type) {
        if (!type.valid()) {
            return true;
        }
        return type.value() < types.size()
            && types[type.value()].id == type
            && !local(types[type.value()].scope);
    };
    // Whether a referenced declaration is the same in every iteration, or
    // a signal of the bodies with an iteration-independent subtype.
    const auto declaration_invariant = [&](const semantic::DeclarationId id) {
        const auto declaration = specialized.find_declaration(id);
        if (!declaration) {
            return false;
        }
        if (declaration->vhdl == nullptr) {
            return true;
        }
        if (!local(declaration->vhdl->scope)) {
            return true;
        }
        const bool invariant = declaration->vhdl->form
                == semantic::vhdl::DeclarationForm::signal
            && !names_variant(declaration->vhdl->name);
        if (!invariant && vhdl_iteration_trace_enabled()) {
            support::trace(support::TraceChannel::elab_templates,
                "iteration-variant: declaration "
                    + std::string(declaration->vhdl->name));
        }
        return invariant;
    };
    const auto name_invariant = [&](const semantic::vhdl::Name& name) {
        return !names_variant(name.spelling)
            && !names_variant(name.canonical)
            && (!name.selected || declaration_invariant(*name.selected))
            && std::ranges::all_of(name.overloads, declaration_invariant);
    };
    const auto expression = [&](const auto& self,
                                const semantic::ExpressionId id,
                                const std::size_t depth) -> bool {
        const auto found = specialized.find_expression(id);
        if (!found || found->vhdl == nullptr) {
            return false;
        }
        const auto& value = *found->vhdl;
        // An unresolved name (dependencies.hierarchy) is resolved by its
        // spelling, which names_variant checks.
        const auto& dependencies = value.dependencies;
        return !names_variant(value.text)
            && (!value.referenced_name
                || name_invariant(*value.referenced_name))
            && (!value.resolved_declaration
                || declaration_invariant(*value.resolved_declaration))
            && (value.type.kind != semantic::vhdl::TypeIdentity::Kind::declared
                || type_invariant(value.type.declared))
            && std::ranges::all_of(
                dependencies.parameters, declaration_invariant)
            && std::ranges::all_of(
                dependencies.generics, declaration_invariant)
            && std::ranges::all_of(dependencies.types, type_invariant)
            && std::ranges::all_of(value.operands,
                [&](const semantic::ExpressionId operand) {
                    return support::with_stack([&] { return self(self, operand, depth + 1U); });
                })
            && std::ranges::all_of(value.associations,
                [&](const semantic::vhdl::AggregateAssociation& association) {
                    return !names_variant(association.choice_spelling)
                        && std::ranges::all_of(association.choices,
                            [&](const semantic::ExpressionId choice) {
                                return support::with_stack([&] { return self(self, choice, depth + 1U); });
                            })
                        && support::with_stack([&] { return self(self, association.value, depth + 1U); });
                });
    };
    const auto optional_expression
        = [&](const std::optional<semantic::ExpressionId>& id,
              const std::size_t depth) {
        return !id || expression(expression, *id, depth);
    };
    const auto range_invariant
        = [&](const semantic::vhdl::RangeConstraint& range) {
        return optional_expression(range.left_expression, 0U)
            && optional_expression(range.right_expression, 0U);
    };
    const auto subtype_invariant
        = [&](const semantic::vhdl::SubtypeIndication& subtype) {
        return type_invariant(subtype.type_mark.target)
            && !names_variant(subtype.type_mark.spelling)
            && name_invariant(subtype.resolution_function)
            && optional_expression(subtype.predefined_attribute_dimension, 0U)
            && std::ranges::all_of(subtype.constraints, range_invariant)
            && std::ranges::all_of(subtype.element_constraints,
                [&](const semantic::vhdl::ElementConstraint& element) {
                    return std::ranges::all_of(
                        element.constraints, range_invariant);
                });
    };

    for (const auto* const region : regions) {
        variant_names.push_back(region->iterator);
    }
    // The bodies' declarations, signals last: a signal is iteration-
    // independent when its subtype names nothing else of the bodies.
    std::vector<const semantic::vhdl::Declaration*> local_signals;
    const auto declare = [&](const auto& self,
                             const semantic::vhdl::GenerateRegion& region)
        -> void {
        for (const auto id : region.declarations) {
            const auto declaration = specialized.find_declaration(id);
            if (!declaration || declaration->vhdl == nullptr) {
                continue;
            }
            if (declaration->vhdl->form
                    == semantic::vhdl::DeclarationForm::signal
                && declaration->vhdl->subtype) {
                local_signals.push_back(declaration->vhdl);
            } else {
                variant_names.push_back(declaration->vhdl->name);
            }
        }
        for (const auto& nested : region.nested) {
            self(self, nested);
        }
    };
    for (const auto* const region : regions) {
        declare(declare, *region);
    }
    // A subtype may name another signal of the bodies ('range), so repeat
    // until no further signal turns out to vary.
    for (bool added = true; added;) {
        added = false;
        for (auto& signal : local_signals) {
            if (signal != nullptr && !subtype_invariant(*signal->subtype)) {
                variant_names.push_back(signal->name);
                signal = nullptr;
                added = true;
            }
        }
    }

    const auto delay_value_invariant
        = [&](const semantic::vhdl::DelayValue& value) {
        return optional_expression(value.expression, 0U);
    };
    const auto delay_invariant = [&](const auto& self,
                                     const semantic::vhdl::Delay& delay)
        -> bool {
        return delay_value_invariant(delay.primary)
            && (!delay.minimum || delay_value_invariant(*delay.minimum))
            && (!delay.typical || delay_value_invariant(*delay.typical))
            && (!delay.maximum || delay_value_invariant(*delay.maximum))
            && std::ranges::all_of(delay.additional,
                [&](const semantic::vhdl::Delay& additional) {
                    return self(self, additional);
                });
    };
    const auto optional_delay
        = [&](const std::optional<semantic::vhdl::Delay>& delay) {
        return !delay || delay_invariant(delay_invariant, *delay);
    };
    const auto statement_invariant
        = [&](const auto& self, const semantic::StatementId id,
              const std::size_t depth) -> bool {
        const auto found = specialized.find_statement(id);
        if (!found || found->vhdl == nullptr) {
            return false;
        }
        const auto& value = *found->vhdl;
        const auto statements = [&](const std::vector<semantic::StatementId>&
                                        ids) {
            return std::ranges::all_of(ids,
                [&](const semantic::StatementId nested) {
                    return support::with_stack([&] { return self(self, nested, depth + 1U); });
                });
        };
        return value.declarations.empty()
            && !names_variant(value.loop_variable)
            && optional_expression(value.target, 0U)
            && optional_expression(value.value, 0U)
            && optional_expression(value.condition, 0U)
            && optional_expression(value.guard, 0U)
            && optional_expression(value.report, 0U)
            && optional_expression(value.severity, 0U)
            && optional_expression(value.loop_initial, 0U)
            && optional_expression(value.loop_limit, 0U)
            && optional_delay(value.delay)
            && optional_delay(value.rejection_limit)
            && optional_delay(value.disconnection_delay)
            && std::ranges::all_of(value.sensitivities,
                [&](const semantic::vhdl::Sensitivity& sensitivity) {
                    return !names_variant(sensitivity.signal)
                        && optional_expression(sensitivity.expression, 0U);
                })
            && name_invariant(value.procedure)
            && (!value.resolved_procedure
                || declaration_invariant(*value.resolved_procedure))
            && std::ranges::all_of(value.procedure_arguments,
                [&](const semantic::vhdl::ProcedureAssociation& argument) {
                    return (!argument.formal
                               || name_invariant(*argument.formal))
                        && expression(expression, argument.actual, 0U);
                })
            && std::ranges::all_of(value.waveform,
                [&](const semantic::vhdl::WaveformElement& element) {
                    return expression(expression, element.value, 0U)
                        && optional_delay(element.delay);
                })
            && statements(value.statements)
            && statements(value.else_statements)
            && std::ranges::all_of(value.alternatives,
                [&](const semantic::vhdl::CaseAlternative& alternative) {
                    return std::ranges::all_of(alternative.choices,
                               [&](const semantic::ExpressionId choice) {
                                   return expression(
                                       expression, choice, 0U);
                               })
                        && statements(alternative.statements);
                });
    };
    const bool invariant = !regions.empty()
        && statement_invariant(statement_invariant, statement_id, 0U);
    if (vhdl_iteration_trace_enabled()) {
        support::trace(support::TraceChannel::elab_templates,
            "iteration-statement: " + std::to_string(statement_id.value())
                + " regions=" + std::to_string(regions.size())
                + " invariant=" + (invariant ? "1" : "0"));
    }
    vhdl_iteration_invariant_statements_.emplace(
        statement_id.value(), invariant);
    return invariant;
}

std::optional<HierarchyBuilder::VhdlProcessOccurrence>
HierarchyBuilder::lower_cached_vhdl_occurrence(
    const semantic::vhdl::Unit& entity,
    const semantic::vhdl::Unit& owner,
    const semantic::SpecializedHirUnit& specialized,
    Lowerer& lowerer,
    const semantic::StatementId statement,
    const std::string_view path,
    const std::size_t order,
    const std::optional<semantic::ProcessId> process_source,
    const std::string_view generate_relative_discriminator,
    const std::span<const semantic::DeclarationId> additional_declarations,
    const std::span<const semantic::DeclarationId> more_declarations)
{
    record_lowering_census(process_source
        ? vhdl_process_template_occurrences_
        : vhdl_concurrent_template_occurrences_);
    // Verify mode: a class replay to compare with this instance's own class
    // lowering, and the entry's deferred generics (REPLAN R5 S3). The census
    // counts it as the hit it is outside verify mode.
    std::optional<ProcessInstanceProgram> verify_class_replay;
    std::vector<semantic::DeclarationId> verify_class_context;
    std::shared_ptr<const ProcessProgramTemplate> verify_replay_common;
    std::uint32_t verify_replay_invocation_after { };
    const auto lower_occurrence = [&] {
        if (process_source) {
            if (!verify_class_replay) {
                record_lowering_census(vhdl_process_lower_requests_);
            }
            return lowerer.lower_hir_process(
                *process_source, frontend::Language::Vhdl2008, path);
        }
        return lowerer.lower_hir_concurrent_statement(
            statement, frontend::Language::Vhdl2008, path, order);
    };
    const auto invocation_before =
        lowerer.next_hir_callable_invocation_identity();
    const auto lower_ordinary = [&] {
        record_lowering_census(process_source
            ? vhdl_process_template_rejections_
            : concurrent_template_rejections_);
        return lower_occurrence();
    };
    // Code coverage counts each instance's statements, so covered
    // processes and concurrent assignments are lowered per occurrence
    // instead of replayed.
    if (!process_source
        && covered_concurrent_assignment(specialized, statement)) {
        lowerer.set_hir_code_coverage_context(
            coverage_, true, &coverage_fsm_drafts_);
        lowerer.set_hir_code_coverage_active(true);
        auto lowered = lower_ordinary();
        lowerer.set_hir_code_coverage_active(false);
        if (lowered) {
            coverage_concurrent_statements_.emplace(lowered->id, statement);
        }
        return lowered;
    }
    if (coverage_ != nullptr && process_source) {
        const auto covered = specialized.find_process(*process_source);
        const auto& origins = compiled_->semantics.origins();
        lowerer.set_hir_code_coverage_context(
            coverage_, true, &coverage_fsm_drafts_);
        lowerer.set_hir_code_coverage_active(covered
            && covered->vhdl != nullptr && covered->vhdl->origin.valid()
            && covered->vhdl->origin.value() < origins.size()
            && origins[covered->vhdl->origin.value()].kind
                == semantic::OriginKind::parsed);
        auto lowered = lower_ordinary();
        lowerer.set_hir_code_coverage_active(false);
        return lowered;
    }
    const auto source = process_source
        ? std::nullopt : specialized.find_statement(statement);
    const bool concurrent_source_supported = !(
        !source || source->vhdl == nullptr
        || source->vhdl->kind
            != semantic::vhdl::StatementKind::signal_assignment
        || !source->vhdl->target || source->vhdl->guarded_assignment
        || source->vhdl->guard || source->vhdl->disconnection_delay
        || source->vhdl->conditional_assignment
        || source->vhdl->delay || source->vhdl->rejection_limit
        || source->vhdl->unaffected
        || source->vhdl->waveform.size() > 1U
        || (!source->vhdl->waveform.empty()
            && (source->vhdl->waveform.front().delay
                || source->vhdl->waveform.front().disconnect)));
    const auto process = process_source
        ? specialized.find_process(*process_source) : std::nullopt;
    const auto selected_generates = specialized.selected_generates();
    const bool has_source = process_source
        ? process && process->vhdl != nullptr
        : source && source->vhdl != nullptr;
    if (!has_source) {
        return lower_ordinary();
    }
    // Scalar entries also match other instances whose scalar generics have
    // equal values; exact entries need an equal overlay, which determines
    // the lowering completely, so they admit any occurrence.
    bool scalar = true;
    if ((!process_source && !concurrent_source_supported)
        || !specialized.vhdl_declarations().empty()
        || !specialized.vhdl_types().empty()
        || !specialized.vhdl_expressions().empty()
        || !specialized.vhdl_statements().empty()
        || !specialized.vhdl_processes().empty()
        || !specialized.vhdl_instances().empty()
        || !specialized.systemverilog_declarations().empty()
        || !specialized.systemverilog_types().empty()
        || !specialized.systemverilog_expressions().empty()
        || !specialized.systemverilog_statements().empty()
        || !specialized.systemverilog_processes().empty()
        || !specialized.systemverilog_instances().empty()) {
        scalar = false;
    }
    if (scalar && !process_source) {
        const auto target = specialized.find_expression(
            *source->vhdl->target);
        const auto value_id = source->vhdl->waveform.empty()
            ? source->vhdl->value
            : std::optional {
                source->vhdl->waveform.front().value
            };
        const auto value = value_id
            ? specialized.find_expression(*value_id) : std::nullopt;
        if (!target || target->vhdl == nullptr
            || target->vhdl->kind != semantic::vhdl::ExpressionKind::name
            || !target->vhdl->referenced_name
            || !target->vhdl->referenced_name->selected
            || !value || value->vhdl == nullptr
            || value->vhdl->kind != semantic::vhdl::ExpressionKind::call
            || !value->vhdl->referenced_name) {
            scalar = false;
        } else {
            const auto& call_name = *value->vhdl->referenced_name;
            const auto call_id = call_name.selected
                ? call_name.selected
                : call_name.overloads.size() == 1U
                    ? std::optional { call_name.overloads.front() }
                    : std::nullopt;
            const auto callable = call_id
                ? specialized.find_declaration(*call_id) : std::nullopt;
            scalar = callable && callable->vhdl != nullptr
                && callable->vhdl->callable
                && callable->vhdl->callable->function
                && callable->vhdl->callable->pure;
        }
    }
    for (const auto& actual :
        specialized.specialization().actual_identities) {
        if (!scalar) {
            break;
        }
        const auto formal = specialized.find_declaration(
            actual.declaration);
        scalar = !(!formal || formal->vhdl == nullptr
            || formal->vhdl->form
                != semantic::vhdl::DeclarationForm::generic_constant
            || !formal->vhdl->subtype
            || (formal->vhdl->subtype->domain
                    != semantic::vhdl::ValueDomain::integer
                && formal->vhdl->subtype->domain
                    != semantic::vhdl::ValueDomain::boolean)
            || template_actual_form(actual)
                != semantic::SpecializedHirActualForm::value
            || actual.vhdl_type || actual.systemverilog_type
            || actual.vhdl_packed_value);
    }
    // Scalar entries are shared across overlays, so a generated occurrence
    // needs its generate position; an exact overlay already fixes the
    // selected generate branches.
    if (!selected_generates.empty() && generate_relative_discriminator.empty()) {
        scalar = false;
    }

    const auto profile = [&](const SignalId signal) {
        return signal < design_.signals_.size()
            && signal < design_.signal_info_.size();
    };
    const auto equivalent_binding = [&](const SignalId first,
                                        const SignalId second) {
        return profile(first) && profile(second)
            && same_concurrent_signal_layout(
                design_.signal_info_[first], design_.signal_info_[second],
                design_.signals_[first], design_.signals_[second]);
    };
    // The owner unit's port and signal declarations of this occurrence and
    // their signals (OwnerSignalDeclarations), built once per occurrence.
    const auto owner_signals = [&]() -> OwnerSignalDeclarations& {
        auto& owned = owner_signal_declarations_;
        const auto occurrence = lowerer.occurrence();
        if (occurrence && owned.occurrence == occurrence
            && owned.unit == owner.id.value()) {
            return owned;
        }
        owned.occurrence = occurrence;
        owned.unit = owner.id.value();
        owned.declarations.clear();
        owned.shared.clear();
        owned.ordered.clear();
        owned.layouts_match.clear();
        for (const auto declaration_id : owner.declarations) {
            const auto declaration
                = specialized.find_declaration(declaration_id);
            if (!declaration || declaration->vhdl == nullptr
                || (declaration->vhdl->form
                        != semantic::vhdl::DeclarationForm::port
                    && declaration->vhdl->form
                        != semantic::vhdl::DeclarationForm::signal)) {
                continue;
            }
            const auto signal
                = lowerer.hir_concurrent_port_signal(declaration_id);
            if (!signal) {
                continue;
            }
            owned.ordered.emplace_back(declaration_id, *signal);
            if (!owned.declarations.try_emplace(*signal, declaration_id)
                     .second) {
                owned.shared.insert(*signal);
            }
        }
        if (!occurrence) {
            // No identity to keep it under: this statement only.
            owned.occurrence.reset();
            owned.unit = std::numeric_limits<std::uint32_t>::max();
        }
        return owned;
    };
    // Whether this occurrence's owner signals have the layouts of those of
    // the occurrence an entry was lowered in (owner_occurrence).
    const auto owner_layouts_match
        = [&](const std::optional<OccurrenceId> stored) {
              const auto occurrence = lowerer.occurrence();
              if (!stored || !occurrence) {
                  return false;
              }
              if (*stored == *occurrence) {
                  return true;
              }
              auto& owned = owner_signals();
              const auto known = owned.layouts_match.find(stored->value());
              if (known != owned.layouts_match.end()) {
                  return known->second;
              }
              const auto found = owner_signal_layouts_.find(stored->value());
              const bool match = found != owner_signal_layouts_.end()
                  && std::ranges::equal(found->second, owned.ordered,
                      [&](const auto& left, const auto& right) {
                          return left.first == right.first
                              && equivalent_binding(left.second, right.second);
                      });
              owned.layouts_match.emplace(stored->value(), match);
              return match;
          };
    // A statement that every iteration of its generate bodies lowers alike
    // shares one entry across the iterations.
    const bool iteration_invariant = vhdl_iteration_templates_enabled
        && !process_source && !generate_relative_discriminator.empty()
        && vhdl_statement_iteration_invariant(owner, specialized, statement);
    const auto discriminator = iteration_invariant
        ? iteration_erased_discriminator(generate_relative_discriminator)
        : std::string { generate_relative_discriminator };
    const auto template_key = std::tuple {
        owner.id.value(), statement.value(),
        process_source ? process_source->value() + 1U : 0U,
        discriminator
    };
    const auto indexed = concurrent_process_template_index_.find(template_key);
    const auto candidates = indexed == concurrent_process_template_index_.end()
        ? std::span<const std::size_t> { }
        : std::span<const std::size_t> { indexed->second };
    // The census reason of the last candidate that did not replay.
    using Reason = TemplateCensusReason;
    Reason lookup_reason = candidates.empty()
        ? Reason::lookup_no_entry : Reason::lookup_none;
    for (const auto candidate : candidates) {
        const auto& cached = concurrent_process_templates_[candidate];
        if (lowering_census_enabled_) {
            lookup_reason = cached.callable_invocation_before
                    != invocation_before
                ? Reason::lookup_invocation_identity
                : (cached.exact
                        ? !same_vhdl_template_overlay(cached.overlay,
                            specialized.specialization(), iteration_invariant)
                        : !scalar
                            || !same_concurrent_scalar_actuals(
                                cached.overlay, specialized.specialization(),
                                iteration_invariant))
                ? (cached.exact ? Reason::lookup_exact_overlay
                                : Reason::lookup_scalar_actuals)
                : Reason::lookup_key_other;
            if (lookup_reason == Reason::lookup_exact_overlay
                && !iteration_invariant) {
                ++template_overlay_differences_[process_source ? 1U : 0U]
                    [static_cast<std::size_t>(first_overlay_difference(
                        cached.overlay, specialized.specialization()))];
            }
        }
        if (cached.unit != owner.id || cached.statement != statement
            || cached.process_source != process_source
            || cached.generate_relative_discriminator != discriminator
            || cached.iteration_invariant != iteration_invariant
            || !std::ranges::equal(
                cached.selected_generates, selected_generates)
            || (cached.exact
                    ? !same_vhdl_template_overlay(cached.overlay,
                        specialized.specialization(), iteration_invariant,
                        cached.context)
                    : !scalar
                        || !same_concurrent_scalar_actuals(
                            cached.overlay, specialized.specialization(),
                            iteration_invariant))
            || cached.language_standard != owner.standard
            || cached.compatibility_profile
                != owner.compatibility_profile
            || cached.common == nullptr
            || cached.callable_invocation_before
                != invocation_before) {
            continue;
        }
        if (!owner_layouts_match(cached.owner_occurrence)) {
            lookup_reason = Reason::lookup_formals;
            continue;
        }
        std::map<SignalId, SignalId> signal_remap;
        std::set<SignalId> distinct_targets;
        bool compatible = true;
        for (std::size_t index = 0; index < cached.formals.size(); ++index) {
            const auto [formal, original] = cached.formals[index];
            const auto actual = lowerer.hir_concurrent_port_signal(formal);
            if (!actual || !equivalent_binding(original, *actual)
                || lowerer.hir_concurrent_signal_read_only(*actual)
                    != cached.read_only_roles[index]
                || !distinct_targets.insert(*actual).second) {
                compatible = false;
                break;
            }
            signal_remap.emplace(original, *actual);
        }
        if (!compatible) {
            lookup_reason = Reason::lookup_formals;
            continue;
        }
        lookup_reason = Reason::lookup_replay;
        const auto remap_replay = [&]<typename ProcessRecord>(
                                      ProcessRecord replay,
                                      const std::string& cached_name)
            -> std::optional<ProcessRecord> {
            replay.id = static_cast<ProcessId>(design_.process_count());
            const auto old_name_prefix = cached.hierarchy + ".";
            const bool unnamed_process = process_source
                && cached_name == cached.hierarchy;
            if (!unnamed_process
                && !replay.name.starts_with(old_name_prefix)) {
                return std::nullopt;
            }
            if (unnamed_process) {
                replay.name = std::string { path };
            } else {
                const auto suffix = process_source
                    ? cached_name.substr(old_name_prefix.size())
                    : source->vhdl->label.empty()
                    ? "concurrent_" + std::to_string(order)
                    : source->vhdl->label;
                replay.name = std::string { path } + "." + suffix;
            }
            // The cached template's operations all passed
            // remap_concurrent_operation (same hierarchy and formals) when
            // it was stored, or are the instance-independent ones
            // collect_formals admits (shaped values, VHDL check reports,
            // package subprogram invocations); only signal operands and
            // debug scopes change.
            if (!remap_template_operations(replay.operations, signal_remap,
                    cached_name, replay.name,
                    [](const auto& value) {
                        using Type = std::decay_t<decltype(value)>;
                        return std::is_same_v<Type, DebugPoint>
                            || std::is_same_v<Type, ReadSignal>
                            || std::is_same_v<Type, SignalEvent>
                            || std::is_same_v<Type, SignalLastValue>
                            || std::is_same_v<Type, SignalLastEvent>
                            || std::is_same_v<Type, SignalActive>
                            || std::is_same_v<Type, SignalLastActive>
                            || std::is_same_v<Type, SignalDriving>
                            || std::is_same_v<Type, SignalDrivingValue>
                            || std::is_same_v<Type, WriteBlocking>
                            || std::is_same_v<Type, WriteUpdate>
                            || std::is_same_v<Type, WriteBlockingSlice>
                            || std::is_same_v<Type, WriteUpdateSlice>
                            || std::is_same_v<Type,
                                WriteUpdateDynamicPartSlice>
                            || std::is_same_v<Type, WriteProjected>
                            || std::is_same_v<Type, WriteProjectedSlice>
                            || std::is_same_v<Type,
                                WriteProjectedDynamicSlice>
                            || std::is_same_v<Type,
                                WriteProjectedWaveformSlice>
                            || std::is_same_v<Type,
                                WriteProjectedWaveformDynamicSlice>
                            || std::is_same_v<Type,
                                WriteBlockingDynamicSlice>
                            || std::is_same_v<Type,
                                WriteUpdateDynamicSlice>;
                    })) {
                return std::nullopt;
            }
            for (auto& sensitivity : replay.static_sensitivity) {
                const auto found = signal_remap.find(sensitivity.signal);
                if (found == signal_remap.end()) {
                    return std::nullopt;
                }
                sensitivity.signal = found->second;
            }
            std::ranges::sort(replay.static_sensitivity, {},
                [&](const Sensitivity& sensitivity) {
                    return std::pair {
                        std::string_view {
                            design_.signal_info_[sensitivity.signal].name },
                        static_cast<std::uint8_t>(sensitivity.edge)
                    };
                });
            if (std::ranges::adjacent_find(replay.static_sensitivity)
                != replay.static_sensitivity.end()) {
                return std::nullopt;
            }
            for (auto& driver : replay.driver_regions) {
                const auto found = signal_remap.find(driver.signal);
                if (found == signal_remap.end()) {
                    return std::nullopt;
                }
                driver.signal = found->second;
            }
            return replay;
        };
        auto replay_instance = remap_replay(
            cached.instance, cached.instance.name);
        if (!replay_instance) {
            continue;
        }
        // A class entry's context loads take this instance's values, as
        // its own lowering evaluates the same names (REPLAN R5 S3).
        bool context_loaded = true;
        for (const auto& [at, name] : cached.context_loads) {
            const auto value = specialized.evaluate_integral_expression(name);
            const auto* const load = at < replay_instance->operations.size()
                ? operation_get_if<LoadConstant>(
                      &std::as_const(replay_instance->operations)[at])
                : nullptr;
            if (!value || load == nullptr) {
                context_loaded = false;
                break;
            }
            auto replacement = *load;
            replacement.value = unsigned_value(
                static_cast<std::uint64_t>(*value), load->value.width());
            replay_instance->operations.replace(at, std::move(replacement));
        }
        if (!context_loaded) {
            continue;
        }
        if (!lowerer.advance_hir_callable_invocation_identity(
                invocation_before,
                cached.callable_invocation_after)) {
            lookup_reason = Reason::lookup_advance_invocation;
            continue;
        }
        record_lowering_census(process_source
            ? vhdl_process_template_hits_ : concurrent_template_hits_);
        if (iteration_invariant) {
            record_lowering_census(concurrent_template_iteration_hits_);
        }
        if (semantic::lookup_verify_enabled()) {
            // The oracle: this instance's own lowering (its class lowering
            // for a class entry). Any other difference is a deferred
            // generic's value that reached the entry's lowering past its
            // context loads, or a signal the replay rebound wrongly.
            lowerer.reset_hir_callable_invocation_identity(invocation_before);
            verify_class_replay.emplace(std::move(*replay_instance));
            verify_class_context = cached.context;
            verify_replay_common = cached.common;
            verify_replay_invocation_after = cached.callable_invocation_after;
            break;
        }
        if (!cached.context.empty()) {
            ++vhdl_class_replays_;
        }
        return VhdlProcessOccurrence {
            cached.common, std::move(*replay_instance)
        };
    }

    if (!verify_class_replay) {
        record_lowering_census(process_source
            ? vhdl_process_template_misses_ : concurrent_template_misses_);
        record_template_reason(process_source.has_value(), lookup_reason);
    }
    const auto diagnostics_before = diagnostics_.size();
    const bool measure = lowering_census_enabled_;
    const auto started = measure
        ? diagnostic::thread_cpu_now() : std::nullopt;
    auto instance_path_uses_before = lowerer.hir_instance_path_uses();
    const auto verify_signals_before = design_.signals_.size();
    const auto verify_generated_before = lowerer.generated_process_count();
    // REPLAN R5 S3: the generics this statement reads only as values are
    // deferred (class lowering), so the entry serves every instance that
    // differs from this one only in them.
    const auto class_key = std::tuple { owner.id.value(), statement.value(),
        process_source ? process_source->value() + 1U : 0U };
    std::vector<semantic::DeclarationId> context;
    if (verify_class_replay) {
        context = verify_class_context;
    } else if (vhdl_context_generics_enabled && !candidates.empty()
        && !vhdl_class_lowering_refused_.contains(class_key)) {
        // Only a statement an earlier instance lowered: a unit's first
        // instance keeps the exact lowering, as one never shared.
        context = vhdl_context_generics(
            entity, owner, specialized, statement, process_source);
    }
    std::vector<Lowerer::HirContextGenericLoad> context_registers;
    decltype(lower_occurrence()) lowered;
    if (!context.empty()) {
        const auto generated_before = lowerer.generated_process_count();
        const auto signals_before = design_.signals_.size();
        lowerer.set_hir_class_lowering(
            &vhdl_class_specialization(specialized, context), &specialized);
        lowered = lower_occurrence();
        context_registers = lowerer.take_hir_context_generic_loads();
        lowerer.set_hir_class_lowering(&specialized, nullptr);
        if (!lowered || diagnostics_.size() != diagnostics_before) {
            // No lowering of this occurrence: the exact one replaces it.
            // An eligible statement's lowering made no signal (its
            // deferred generics are values, never a signal's subtype).
            if (design_.signals_.size() != signals_before
                && semantic::lookup_verify_enabled()) {
                semantic::lookup_mismatch(
                    "vhdl class lowering made signals before failing");
            }
            if (verify_class_replay) {
                semantic::lookup_mismatch(
                    "vhdl class replay whose class lowering failed");
            }
            diagnostics_.erase(diagnostics_.begin()
                    + static_cast<std::ptrdiff_t>(diagnostics_before),
                diagnostics_.end());
            lowerer.discard_generated_processes_from(generated_before);
            lowerer.reset_hir_callable_invocation_identity(invocation_before);
            instance_path_uses_before = lowerer.hir_instance_path_uses();
            vhdl_class_lowering_refused_.insert(class_key);
            ++vhdl_class_refusals_;
            context.clear();
            context_registers.clear();
            lowered.reset();
        } else if (!verify_class_replay) {
            ++vhdl_class_lowerings_;
        }
    }
    if (context.empty()) {
        lowered = lower_occurrence();
    }
    if (verify_class_replay && lowered) {
        // The replay equals this instance's own lowering (its class lowering
        // for a class entry), signals included (the identity map), or a
        // deferred value leaked or a signal was rebound that the occurrence
        // names otherwise (an absolute name, F-BF-R5-01).
        const bool class_entry = !verify_class_context.empty();
        const auto verdict = vhdl_replay_difference(*verify_class_replay, *lowered);
        if (verdict.difference) {
            std::fprintf(stderr,
                "vhdl %s template replay of '%s': %zu operations, fresh %zu; "
                "first difference at %zu (%s)\n",
                class_entry ? "class" : "process", lowered->name.c_str(),
                verify_class_replay->operations.size(), lowered->operations.size(),
                *verdict.difference, verdict.what);
            semantic::lookup_mismatch(class_entry
                    ? "vhdl class template replay" : "vhdl process template replay");
        }
        if (class_entry) {
            ++(verdict.verified ? vhdl_class_replays_ : vhdl_class_unverified_);
        } else {
            ++(verdict.verified ? vhdl_replay_verified_ : vhdl_replay_unverified_);
        }
        // Verify mode runs what a default run runs, the replay: the fresh
        // lowering only checks it. What that lowering made that a replay
        // does not (signals, generated processes) is a difference and is
        // dropped, and the invocation identity continues where the replay
        // leaves it.
        if (design_.signals_.size() != verify_signals_before
            || lowerer.generated_process_count() != verify_generated_before
            || lowerer.next_hir_callable_invocation_identity()
                != verify_replay_invocation_after) {
            std::fprintf(stderr,
                "vhdl template replay of '%s': the fresh lowering made %zu "
                "signals and %zu generated processes, invocation %u (replay "
                "%u)\n",
                lowered->name.c_str(),
                design_.signals_.size() - verify_signals_before,
                lowerer.generated_process_count() - verify_generated_before,
                lowerer.next_hir_callable_invocation_identity(),
                verify_replay_invocation_after);
            semantic::lookup_mismatch("vhdl template replay side effects");
        }
        lowerer.discard_generated_processes_from(verify_generated_before);
        lowerer.reset_hir_callable_invocation_identity(
            verify_replay_invocation_after);
        return VhdlProcessOccurrence { std::move(verify_replay_common),
            std::move(*verify_class_replay) };
    }
    const auto invocation_after =
        lowerer.next_hir_callable_invocation_identity();
    if (const auto elapsed = diagnostic::thread_cpu_elapsed(
            started, measure ? diagnostic::thread_cpu_now() : std::nullopt)) {
        auto& lower_cpu_ns = process_source
            ? vhdl_process_template_lower_cpu_ns_
            : concurrent_template_lower_cpu_ns_;
        lower_cpu_ns += static_cast<std::uint64_t>(elapsed->count());
    }
    if (lowering_census_enabled_) {
        const auto reason = !lowered ? std::optional { Reason::store_not_lowered }
            : diagnostics_.size() != diagnostics_before
            ? std::optional { Reason::store_diagnostics }
            : lowerer.has_generated_processes()
            ? std::optional { Reason::store_generated_processes }
            : lowerer.hir_instance_path_uses() != instance_path_uses_before
            ? std::optional { Reason::store_instance_path }
            : lowered->string_register_count != 0U
            ? std::optional { Reason::store_string_registers }
            : !lowered->startup_writable_container_object_ids.empty()
            ? std::optional { Reason::store_startup_container_objects }
            : !lowered->static_trigger_regions.empty()
            ? std::optional { Reason::store_trigger_regions }
            : invocation_after < invocation_before
            ? std::optional { Reason::store_invocation_identity }
            : (process_source
                  && (lowered->static_sensitivity.empty()
                      || !lowered->debug_string_locals.empty()
                      || !lowered->debug_container_locals.empty()
                      || lowered->switch_source || lowered->switch_target
                      || lowered->switch_control))
            ? std::optional { Reason::store_process_shape }
            : std::nullopt;
        if (reason) {
            record_template_reason(process_source.has_value(), *reason);
        }
    }
    if (!lowered || diagnostics_.size() != diagnostics_before
        || lowerer.has_generated_processes()
        || lowerer.hir_instance_path_uses() != instance_path_uses_before
        || lowered->string_register_count != 0U
        // Container registers are the process's own (their types travel in
        // the record); an operation that names a container object or
        // anything else per instance fails collect_formals below.
        || !lowered->startup_writable_container_object_ids.empty()
        || !lowered->static_trigger_regions.empty()
        || invocation_after < invocation_before
        || (process_source
            && (lowered->static_sensitivity.empty()
                || !lowered->debug_string_locals.empty()
                || !lowered->debug_container_locals.empty()
                || lowered->switch_source || lowered->switch_target
                || lowered->switch_control))) {
        return lowered;
    }
    // Scalar entries keep the original restrictions; an occurrence they
    // exclude is stored as an exact entry instead.
    const auto scalar_admissible = [&] {
        if (process_source && !lowered->debug_locals.empty()) {
            return false;
        }
        if (lowered->driver_regions.empty()) {
            return false;
        }
        if (!process_source) {
            return lowered->driver_regions.size() == 1U
                && lowered->driver_regions.front().whole;
        }
        const auto signal = lowered->driver_regions.front().signal;
        return std::ranges::all_of(
                   lowered->driver_regions,
                   [&](const Process::DriverRegion& region) {
                       return region.signal == signal;
                   })
            && std::ranges::any_of(
                lowered->driver_regions,
                [](const Process::DriverRegion& region) {
                    return region.whole;
                });
    };
    std::map<SignalId, SignalId> formal_signals;
    // FSIM_PROFILE_PHASES census: why an exact entry refused an operation.
    std::optional<Reason> refused_reason;
    std::optional<Operation> refused_operation;
    std::vector<std::pair<semantic::DeclarationId, SignalId>> formals;
    std::vector<bool> read_only_roles;
    // The signals an entry rebinds, and whether every operation, sensitivity
    // and driver of the lowered process refers only to them.
    const auto collect_formals = [&](const bool exact) {
        formal_signals.clear();
        formals.clear();
        read_only_roles.clear();
        std::set<semantic::DeclarationId> appended_declarations;
        const auto append_signal_binding = [&](
            const semantic::DeclarationId declaration_id) {
            const auto declaration = specialized.find_declaration(
                declaration_id);
            if (!declaration || declaration->vhdl == nullptr) {
                return false;
            }
            const auto form = declaration->vhdl->form;
            if (form != semantic::vhdl::DeclarationForm::port
                && ((!exact && generate_relative_discriminator.empty())
                    || form != semantic::vhdl::DeclarationForm::signal)) {
                return true;
            }
            const auto signal = lowerer.hir_concurrent_port_signal(
                declaration_id);
            if (!signal || !profile(*signal)
                || !formal_signals.emplace(*signal, *signal).second) {
                return false;
            }
            formals.emplace_back(declaration_id, *signal);
            read_only_roles.push_back(
                lowerer.hir_concurrent_signal_read_only(*signal));
            return true;
        };
        for (const auto declaration_id : entity.declarations) {
            const auto declaration = specialized.find_declaration(
                declaration_id);
            if (declaration && declaration->vhdl != nullptr
                && declaration->vhdl->form
                    == semantic::vhdl::DeclarationForm::port
                && appended_declarations.insert(declaration_id).second
                && !append_signal_binding(declaration_id)) {
                return false;
            }
        }
        for (const auto declarations : { additional_declarations,
                 more_declarations }) {
            for (const auto declaration_id : declarations) {
                if (appended_declarations.insert(declaration_id).second
                    && !append_signal_binding(declaration_id)) {
                    return false;
                }
            }
        }
        // An exact replay also rebinds the owning unit's own signals that
        // the statement names (its operands, sensitivity and drivers); the
        // check below refuses an entry naming any other signal.
        if (exact) {
            auto& owned = owner_signals();
            std::set<SignalId> named;
            const auto name = [&](SignalId& signal) {
                named.insert(signal);
                return true;
            };
            for (std::size_t index = 0; index < lowered->operations.size();
                 ++index) {
                auto operation = lowered->operations.expanded(index);
                static_cast<void>(
                    remap_operation_signals(operation, name, std::nullopt));
            }
            for (const auto& sensitivity : lowered->static_sensitivity) {
                named.insert(sensitivity.signal);
            }
            for (const auto& driver : lowered->driver_regions) {
                named.insert(driver.signal);
            }
            for (const auto signal : named) {
                if (formal_signals.contains(signal)) {
                    continue;
                }
                if (owned.shared.contains(signal)) {
                    return false;
                }
                const auto found = owned.declarations.find(signal);
                if (found != owned.declarations.end()
                    && appended_declarations.insert(found->second).second
                    && !append_signal_binding(found->second)) {
                    return false;
                }
            }
        }
        if (formals.empty()) {
            return false;
        }
        for (std::size_t index = 0; index < lowered->operations.size();
             ++index) {
            auto operation = lowered->operations.expanded(index);
            if (process_source && !exact
                && (operation_holds<Call>(operation)
                    || operation_holds<CallableFramePush>(operation)
                    || operation_holds<CallableFramePop>(operation))) {
                return false;
            }
            if (operation_holds<VhdlShaped>(operation)
                || operation_holds<CopyContainerRegister>(operation)) {
                // Shaped values and copies between the process's own
                // container registers: registers and a ContainerType
                // value, no signal, object or path (gate BF budget 0).
                continue;
            }
            if (operation_holds<Report>(operation)) {
                // A VHDL run-time check's report: a source location, a
                // check kind and a message the lowering composes from fixed
                // text and declaration names, never an instance path.
                continue;
            }
            if (const auto* const invoke
                = operation_get_if<InvokeSubprogram>(&operation)) {
                // A package subprogram's program names no instance's
                // objects (IEEE 1076-2008 4.7, 12.1), so another instance
                // invoking it means the same body; the invocation's copies
                // are the process's registers. A program whose key names
                // an occurrence is that instance's alone. A scalar process
                // entry takes no calls, as above.
                // The objects a protected method program's slots bind
                // (REPLAN R4) are the instance's own objects, which the
                // replay does not rename.
                if ((process_source && !exact)
                    || invoke->callee >= design_.subprogram_records_.size()
                    || !design_.subprogram_records_[invoke->callee]
                            .instance_independent
                    || !invoke->containers.empty()) {
                    if (exact && lowering_census_enabled_) {
                        refused_reason
                            = Reason::store_instance_subprogram_invocation;
                    }
                    return false;
                }
                // The signals it binds are this instance's: renamed below.
                if (invoke->signals.empty()) {
                    continue;
                }
            }
            if (!remap_concurrent_operation(
                    operation, formal_signals,
                    lowered->name, lowered->name)) {
                if (exact && lowering_census_enabled_) {
                    refused_reason = Reason::store_formals_operation;
                    refused_operation = operation;
                }
                return false;
            }
        }
        return std::ranges::all_of(lowered->static_sensitivity,
                   [&](const Sensitivity& sensitivity) {
                       return formal_signals.contains(sensitivity.signal);
                   })
            && std::ranges::all_of(lowered->driver_regions,
                [&](const Process::DriverRegion& driver) {
                    return formal_signals.contains(driver.signal);
                });
    };
    // A class lowering's context loads, by instruction: each register a
    // load defined is written by that one instruction (REPLAN R5 S3).
    std::vector<std::pair<InstructionIndex, semantic::ExpressionId>>
        context_loads;
    if (!context_registers.empty()) {
        std::unordered_map<RegisterId, semantic::ExpressionId> names;
        for (const auto& load : context_registers) {
            names.emplace(load.destination, load.expression);
        }
        std::unordered_set<RegisterId> seen;
        bool single = true;
        for (std::size_t index { }; index < lowered->operations.size();
             ++index) {
            const auto* const load = operation_get_if<LoadConstant>(
                &std::as_const(lowered->operations)[index]);
            if (load == nullptr) {
                continue;
            }
            const auto name = names.find(load->destination);
            if (name == names.end()) {
                continue;
            }
            if (!seen.insert(load->destination).second
                || index > std::numeric_limits<InstructionIndex>::max()) {
                single = false;
                break;
            }
            context_loads.emplace_back(
                static_cast<InstructionIndex>(index), name->second);
        }
        if (!single || seen.size() != names.size()) {
            return lowered;
        }
    }
    bool exact = false;
    if (!context.empty()
        || !(scalar && scalar_admissible() && collect_formals(false))) {
        if (!collect_formals(true)) {
            record_template_reason(process_source.has_value(),
                refused_reason.value_or(Reason::store_formals));
            if (refused_operation) {
                auto& entry = template_refused_operations_[std::tuple {
                    process_source.has_value(),
                    operation_group_index(*refused_operation),
                    operation_alternative_index(*refused_operation) }];
                if (entry.first.empty()) {
                    entry.first = visit_operation(
                        [](const auto& value) {
                            int status = 0;
                            char* name = abi::__cxa_demangle(
                                typeid(value).name(), nullptr, nullptr,
                                &status);
                            // The demangled type name whole (gate BE R5).
                            std::string result = status == 0 && name != nullptr
                                ? std::string { name }
                                : std::string { typeid(value).name() };
                            std::free(name);
                            return result;
                        }, *refused_operation);
                }
                ++entry.second;
            }
            return lowered;
        }
        exact = true;
    }
    lowered->language_standard = owner.standard;
    lowered->compatibility_profile = owner.compatibility_profile;
    auto common = design_.intern_process_template(
        ProcessProgramView { *lowered });
    ProcessInstanceProgram instance {
        ProcessProgramView { *lowered }
    };
    concurrent_process_template_index_[template_key].push_back(
        concurrent_process_templates_.size());
    concurrent_process_templates_.push_back(ConcurrentProcessTemplate {
        owner.id, statement, specialized.specialization(),
        owner.standard, owner.compatibility_profile,
        std::string { path }, common, instance,
        invocation_before, invocation_after,
        std::move(formals),
        std::move(read_only_roles), process_source,
        discriminator,
        std::vector<semantic::DeclarationId>(
            selected_generates.begin(), selected_generates.end()),
        exact, iteration_invariant, lowerer.occurrence(),
        std::move(context), std::move(context_loads)
    });
    if (lowerer.occurrence()) {
        const auto occurrence = lowerer.occurrence()->value();
        if (!owner_signal_layouts_.contains(occurrence)) {
            owner_signal_layouts_.emplace(occurrence, owner_signals().ordered);
        }
    }
    return VhdlProcessOccurrence {
        std::move(common), std::move(instance)
    };
}

std::optional<HierarchyBuilder::SystemVerilogConcurrentProcessOccurrence>
HierarchyBuilder::lower_cached_systemverilog_concurrent_statement(
    const semantic::sv::Unit& unit,
    const semantic::SpecializedHirUnit& specialized,
    Lowerer& lowerer,
    const semantic::StatementId statement,
    const frontend::Language source_language,
    const std::span<const semantic::DeclarationId> signal_declarations,
    const std::string_view path,
    const std::size_t order,
    const std::optional<std::uint32_t> program_owner)
{
    record_lowering_census(systemverilog_concurrent_occurrences_);
    // A component of an interface instance reached through a virtual
    // interface is used only in procedural statements, never in a
    // continuous assignment (IEEE 1800-2023 25.9).
    if (const auto span
        = lowerer.hir_continuous_virtual_interface_component(statement)) {
        report("FSIM-ELAB-SVIFACE-013",
            "a component reached through a virtual interface cannot be used "
            "in a continuous assignment (IEEE 1800-2023 25.9)",
            *span);
        return std::nullopt;
    }
    const auto retain_full_process = [](
                                         std::optional<Process> process)
        -> std::optional<SystemVerilogConcurrentProcessOccurrence> {
        if (!process) {
            return std::nullopt;
        }
        return SystemVerilogConcurrentProcessOccurrence {
            std::move(*process)
        };
    };
    const auto why = [&](const char* reason) {
        if (support::trace_enabled(support::TraceChannel::elab_templates)) {
            support::trace(support::TraceChannel::elab_templates,
                std::string("lowering-reject: ") + reason + ' '
                    + std::string(path));
        }
    };
    const auto lower_ordinary = [&] {
        record_lowering_census(
            systemverilog_concurrent_template_rejections_);
        return retain_full_process(
            lowerer.lower_hir_concurrent_statement(
                statement, source_language, path, order));
    };
    // A covered continuous assignment counts per instance.
    if (lowerer.hir_code_coverage_enabled()
        && source_language == frontend::Language::SystemVerilog2017
        && covered_concurrent_assignment(specialized, statement)) {
        record_lowering_census(systemverilog_concurrent_template_rejections_);
        lowerer.set_hir_code_coverage_active(true);
        auto lowered = lowerer.lower_hir_concurrent_statement(
            statement, source_language, path, order);
        lowerer.set_hir_code_coverage_active(false);
        if (lowered) {
            coverage_concurrent_statements_.emplace(lowered->id, statement);
        }
        return retain_full_process(std::move(lowered));
    }
    const auto source = specialized.find_statement(statement);
    if (!source || source->systemverilog == nullptr) {
        why("no_source");
        return lower_ordinary();
    }
    const auto& assignment = *source->systemverilog;
    if (assignment.kind != semantic::sv::StatementKind::assignment
        || assignment.assignment_kind
            != semantic::sv::AssignmentKind::continuous
        || !assignment.target || !assignment.value || assignment.delay
        || assignment.drive_zero || assignment.drive_one
        || assignment.verilog_switch_driver
        || assignment.verilog_switch_bidirectional
        || assignment.verilog_switch_resistive
        || assignment.verilog_switch_source
        || assignment.verilog_switch_control
        || assignment.assignment_control
            != semantic::sv::AssignmentControl::none
        || assignment.assignment_control_repeated
        || assignment.update_kind != semantic::sv::UpdateKind::none
        || !assignment.update_operator.empty()
        || assignment.clocking_cycle_delay
        || assignment.clocking_cycle_count
        || !assignment.statements.empty()
        || !assignment.else_statements.empty()) {
        why(assignment.kind != semantic::sv::StatementKind::assignment ? "not_assignment"
            : assignment.assignment_kind != semantic::sv::AssignmentKind::continuous ? "not_continuous"
            : "shape");
        return lower_ordinary();
    }

    using TemplateKey = SystemVerilogConcurrentProcessTemplateKey;
    const auto overlay = overlay_class(specialized);
    const TemplateKey key { unit.id, statement, source_language, overlay };
    const auto cached_templates = overlay == no_overlay_class
        ? systemverilog_concurrent_process_templates_.end()
        : systemverilog_concurrent_process_templates_.find(key);
    bool matching_overlay { };
    if (cached_templates
        != systemverilog_concurrent_process_templates_.end()) {
        for (const auto& cached : cached_templates->second) {
            if (overlay == no_overlay_class || cached.overlay_class != overlay
                || cached.language_standard != unit.standard
                || cached.compatibility_profile
                    != unit.compatibility_profile) {
                why(overlay == no_overlay_class ? "no_overlay" : "overlay_differs");
                continue;
            }
            matching_overlay = true;
            const auto target_roles = resolve_systemverilog_template_roles(
                lowerer, cached.signal_roles);
            if (!target_roles) {
                why("roles");
                continue;
            }
            auto signal_remap = make_systemverilog_template_signal_remap(
                cached.signal_roles,
                *target_roles,
                design_.signal_info_,
                design_.signals_);
            if (!signal_remap) {
                why("remap");
                continue;
            }

            const auto old_name_prefix = cached.hierarchy + ".";
            const auto suffix = assignment.label.empty()
                ? "concurrent_" + std::to_string(order)
                : assignment.label;
            const auto replay_name = std::string { path } + "." + suffix;
            if (!cached.common) {
                continue;
            }
            ProcessInstanceProgram replay = cached.instance;
            replay.id = static_cast<ProcessId>(design_.process_count());
            if (!replay.name.starts_with(old_name_prefix)) {
                continue;
            }
            replay.name = replay_name;
            if (!replay.gate_driver_instance.empty()) {
                replay.gate_driver_instance = std::string { path } + "."
                    + assignment.gate_driver_instance;
            }
            if (!remap_systemverilog_template_process(
                    replay, *signal_remap, cached.instance.name,
                    replay.name, design_.signal_info_)) {
                continue;
            }
            replay.reactive = program_owner.has_value();
            replay.program_owner = program_owner;
            record_lowering_census(
                systemverilog_concurrent_template_hits_);
            record_lowering_census(
                systemverilog_concurrent_templates_replayed_);
            return SystemVerilogConcurrentProcessOccurrence {
                cached.common, std::move(replay)
            };
        }
    }
    if (!matching_overlay) {
        record_lowering_census(systemverilog_concurrent_template_misses_);
    } else {
        why("no_replayable_template");
        record_lowering_census(
            systemverilog_concurrent_template_rejections_);
    }

    const auto diagnostics_before = diagnostics_.size();
    const auto invocation_before
        = lowerer.next_hir_callable_invocation_identity();
    const bool measure = lowering_census_enabled_;
    const auto started = measure
        ? diagnostic::thread_cpu_now() : std::nullopt;
    const auto instance_path_uses_before = lowerer.hir_instance_path_uses();
    const auto hierarchical_reads_before = lowerer.hierarchical_read_count();
    auto lowered = lowerer.lower_hir_concurrent_statement(
        statement, source_language, path, order);
    const auto invocation_after
        = lowerer.next_hir_callable_invocation_identity();
    if (const auto elapsed = diagnostic::thread_cpu_elapsed(
            started, measure ? diagnostic::thread_cpu_now() : std::nullopt)) {
        concurrent_template_lower_cpu_ns_ += static_cast<std::uint64_t>(
            elapsed->count());
    }
    if (!lowered) {
        why("not_lowered");
        record_lowering_census(systemverilog_concurrent_template_rejections_);
        return retain_full_process(std::move(lowered));
    }

    const auto expected_domain
        = (source_language == frontend::Language::SystemVerilog2017
            || source_language == frontend::Language::Verilog2005)
        ? ProcessSchedulingDomain::systemverilog
        : ProcessSchedulingDomain::generic;
    if (diagnostics_.size() != diagnostics_before
        || invocation_after != invocation_before
        || lowerer.has_generated_processes()
        || lowerer.hir_instance_path_uses() != instance_path_uses_before
        || lowerer.hierarchical_read_count() != hierarchical_reads_before
        || lowered->scheduling_domain != expected_domain
        || lowered->string_register_count != 0U
        || lowered->container_register_count != 0U
        || !lowered->debug_locals.empty()
        || runtime::simir::has_function_results(lowered->call_results)
        || !lowered->debug_string_locals.empty()
        || !lowered->debug_container_locals.empty()
        || !lowered->static_trigger_regions.empty()
        || lowered->driver_regions.size() != 1U
        || (!lowered->driver_regions.front().whole
            && lowered->driver_regions.front().width == 0U)
        || lowered->switch_source || lowered->switch_target
        || lowered->switch_control) {
        why(diagnostics_.size() != diagnostics_before ? "diagnostics"
            : invocation_after != invocation_before ? "callable_invocation"
            : lowerer.has_generated_processes() ? "generated_processes"
            : lowerer.hir_instance_path_uses() != instance_path_uses_before
            ? "instance_path"
            : lowerer.hierarchical_read_count() != hierarchical_reads_before
            ? "hierarchical_read"
            : lowered->driver_regions.size() != 1U ? "driver_regions"
            : "program_shape");
        record_lowering_census(systemverilog_concurrent_template_rejections_);
        return retain_full_process(std::move(lowered));
    }

    const auto profile = [&](const SignalId signal) {
        return signal < design_.signals_.size()
            && signal < design_.signal_info_.size();
    };
    std::set<SignalId> used_signals;
    std::set<SignalId> written_signals;
    const auto collect_operation_signals = [&](const Operation& operation) {
        visit_operation([&](const auto& value) {
            using Type = std::decay_t<decltype(value)>;
            if constexpr (std::is_same_v<Type, ReadSignal>) {
                used_signals.insert(value.signal.id());
            } else if constexpr (std::is_same_v<Type, WriteBlocking>
                || std::is_same_v<Type, WriteUpdate>
                || std::is_same_v<Type, WriteBlockingSlice>
                || std::is_same_v<Type, WriteUpdateSlice>
                || std::is_same_v<Type, WriteUpdateDynamicPartSlice>
                || std::is_same_v<Type, WriteProjected>
                || std::is_same_v<Type, WriteProjectedSlice>) {
                used_signals.insert(value.signal.id());
                written_signals.insert(value.signal.id());
            }
        }, operation);
    };
    for (std::size_t index = 0; index < lowered->operations.size(); ++index) {
        auto operation = lowered->operations.expanded(index);
        collect_operation_signals(operation);
    }
    for (const auto& sensitivity : lowered->static_sensitivity) {
        used_signals.insert(sensitivity.signal);
    }
    for (const auto& driver : lowered->driver_regions) {
        used_signals.insert(driver.signal);
        written_signals.insert(driver.signal);
    }
    std::map<SignalId, SignalId> formal_signals;
    std::vector<SystemVerilogTemplateSignalRole> signal_roles;
    for (const auto declaration_id : signal_declarations) {
        const auto declaration = specialized.find_declaration(
            declaration_id);
        if (!declaration || declaration->systemverilog == nullptr) {
            continue;
        }
        const auto signal = lowerer.hir_concurrent_port_signal(
            declaration_id);
        if (signal) {
            if (!used_signals.contains(*signal)) {
                continue;
            }
            if (!profile(*signal)
                || !formal_signals.emplace(*signal, *signal).second) {
                why("port_signal");
                record_lowering_census(
                    systemverilog_concurrent_template_rejections_);
                return retain_full_process(std::move(lowered));
            }
            const auto read_only
                = lowerer.hir_concurrent_signal_read_only(*signal);
            signal_roles.push_back({
                declaration_id,
                *signal,
                std::nullopt,
                std::nullopt,
                read_only,
                true,
                !read_only,
            });
            continue;
        }
        for (const auto& element :
            lowerer.hir_concurrent_container_element_signals(
                declaration_id)) {
            if (!used_signals.contains(element.signal)) {
                continue;
            }
            if (!profile(element.signal)
                || !formal_signals.emplace(
                        element.signal, element.signal).second) {
                why("element_signal");
                record_lowering_census(
                    systemverilog_concurrent_template_rejections_);
                return retain_full_process(std::move(lowered));
            }
            signal_roles.push_back({
                declaration_id,
                element.signal,
                element.ordinal,
                element.container_type,
                element.read_only,
                element.readable,
                element.writable,
            });
        }
    }
    for (auto& role : signal_roles) {
        role.written = written_signals.contains(role.signal);
    }
    if (signal_roles.empty()) {
        why("no_signal_roles");
        record_lowering_census(systemverilog_concurrent_template_rejections_);
        return retain_full_process(std::move(lowered));
    }
    for (std::size_t index = 0; index < lowered->operations.size();
         ++index) {
        auto operation = lowered->operations.expanded(index);
        if (operation_holds<Call>(operation)
            || operation_holds<CallableFramePush>(operation)
            || operation_holds<CallableFramePop>(operation)
            || !remap_concurrent_operation(
                operation, formal_signals,
                lowered->name, lowered->name)) {
            why("operation_remap");
            record_lowering_census(
                systemverilog_concurrent_template_rejections_);
            return retain_full_process(std::move(lowered));
        }
    }
    for (const auto& sensitivity : lowered->static_sensitivity) {
        if (!formal_signals.contains(sensitivity.signal)) {
            why("sensitivity_signal");
            record_lowering_census(
                systemverilog_concurrent_template_rejections_);
            return retain_full_process(std::move(lowered));
        }
    }
    for (const auto& driver : lowered->driver_regions) {
        if (!formal_signals.contains(driver.signal)) {
            why("driver_signal");
            record_lowering_census(
                systemverilog_concurrent_template_rejections_);
            return retain_full_process(std::move(lowered));
        }
    }

    lowered->language_standard = unit.standard;
    lowered->compatibility_profile = unit.compatibility_profile;
    record_lowering_census(systemverilog_concurrent_templates_lowered_);
    auto common = design_.intern_process_template(
        ProcessProgramView { *lowered });
    ProcessInstanceProgram instance {
        ProcessProgramView { *lowered }
    };
    systemverilog_concurrent_process_templates_[key].push_back(
        SystemVerilogConcurrentProcessTemplate {
            unit.standard,
            unit.compatibility_profile, std::string { path },
            common, instance, std::move(signal_roles)
        });
    systemverilog_concurrent_process_templates_[key].back().overlay_class
        = overlay;
    return SystemVerilogConcurrentProcessOccurrence {
        std::move(common), std::move(instance)
    };
}

std::optional<std::vector<SystemVerilogTemplateSignalRole>>
HierarchyBuilder::systemverilog_process_signal_roles(
    const Process& process,
    const Lowerer& lowerer,
    const semantic::SpecializedHirUnit& specialized,
    const std::span<const semantic::DeclarationId> signal_declarations) const
{
    std::set<SignalId> used_signals;
    const auto collect_operation_signals =
        [&](const Operation& operation) {
            visit_operation([&](const auto& value) {
                using Type = std::decay_t<decltype(value)>;
                if constexpr (std::is_same_v<Type, ReadSignal>
                    || std::is_same_v<Type, WriteBlocking>
                    || std::is_same_v<Type, WriteUpdate>
                    || std::is_same_v<Type, WriteBlockingSlice>
                    || std::is_same_v<Type, WriteUpdateSlice>
                    || std::is_same_v<Type,
                        WriteUpdateDynamicPartSlice>
                    || std::is_same_v<Type, WriteProjected>
                    || std::is_same_v<Type, WriteProjectedSlice>) {
                    used_signals.insert(value.signal.id());
                }
            }, operation);
        };
    for (std::size_t index = 0; index < process.operations.size(); ++index) {
        const auto operation = process.operations.expanded(index);
        collect_operation_signals(operation);
    }
    for (const auto& sensitivity : process.static_sensitivity) {
        used_signals.insert(sensitivity.signal);
    }
    for (const auto& driver : process.driver_regions) {
        used_signals.insert(driver.signal);
    }
    if (used_signals.empty()) {
        return std::nullopt;
    }

    std::set<SignalId> bound_signals;
    std::vector<SystemVerilogTemplateSignalRole> roles;
    for (const auto declaration_id : signal_declarations) {
        const auto declaration
            = specialized.find_declaration(declaration_id);
        if (!declaration || declaration->systemverilog == nullptr) {
            continue;
        }
        const auto signal
            = lowerer.hir_concurrent_port_signal(declaration_id);
        if (!signal) {
            for (const auto& element :
                lowerer.hir_concurrent_container_element_signals(
                    declaration_id)) {
                if (!used_signals.contains(element.signal)) {
                    continue;
                }
                if (element.signal >= design_.signals_.size()
                    || element.signal >= design_.signal_info_.size()
                    || !bound_signals.insert(element.signal).second) {
                    return std::nullopt;
                }
                roles.push_back({
                    declaration_id,
                    element.signal,
                    element.ordinal,
                    element.container_type,
                    element.read_only,
                    element.readable,
                    element.writable,
                });
            }
            continue;
        }
        if (!used_signals.contains(*signal)) {
            continue;
        }
        if (*signal >= design_.signals_.size()
            || *signal >= design_.signal_info_.size()
            || !bound_signals.insert(*signal).second) {
            return std::nullopt;
        }
        const auto read_only
            = lowerer.hir_concurrent_signal_read_only(*signal);
        roles.push_back({
            declaration_id,
            *signal,
            std::nullopt,
            std::nullopt,
            read_only,
            true,
            !read_only,
        });
    }
    // The members of the interfaces the instance's interface ports connect
    // (25.5), each a role of the port and the member's declaration.
    if (bound_signals.size() != used_signals.size()) {
        for (const auto declaration_id : signal_declarations) {
            for (const auto& [member, signal] :
                lowerer.hir_interface_port_member_signals(declaration_id)) {
                if (!used_signals.contains(signal)) {
                    continue;
                }
                if (signal >= design_.signals_.size()
                    || signal >= design_.signal_info_.size()
                    || !bound_signals.insert(signal).second) {
                    return std::nullopt;
                }
                const auto read_only
                    = lowerer.hir_concurrent_signal_read_only(signal);
                SystemVerilogTemplateSignalRole role {
                    declaration_id, signal, std::nullopt, std::nullopt,
                    read_only, true, !read_only,
                };
                role.interface_member = member;
                roles.push_back(std::move(role));
            }
        }
    }
    if (roles.empty() || bound_signals.size() != used_signals.size()) {
        return std::nullopt;
    }
    return roles;
}

std::optional<HierarchyBuilder::SystemVerilogGeneratedProcessIdentity>
HierarchyBuilder::systemverilog_generated_process_identity(
    const semantic::SpecializedHirOverlay& overlay,
    const std::string_view module_hierarchy,
    const std::string_view occurrence_path) const
{
    std::string_view relative_path = occurrence_path;
    if (!module_hierarchy.empty()) {
        if (!occurrence_path.starts_with(module_hierarchy)
            || occurrence_path.size() <= module_hierarchy.size()
            || occurrence_path[module_hierarchy.size()] != '.') {
            return std::nullopt;
        }
        relative_path.remove_prefix(module_hierarchy.size() + 1U);
    }
    if (relative_path.empty()) {
        return std::nullopt;
    }

    SystemVerilogGeneratedProcessIdentity identity;
    identity.relative_path = relative_path;
    identity.constant_bindings.reserve(
        overlay.hierarchy_identities.size());
    for (const auto& binding : overlay.hierarchy_identities) {
        if (binding.name.empty() || binding.identity.empty()) {
            return std::nullopt;
        }
        identity.constant_bindings.emplace_back(
            binding.name, binding.identity);
    }
    return identity;
}

// Verify mode: a replayed SystemVerilog process against the instance's own
// lowering (REPLAN R5 S7): the same operations, signals mapped onto
// themselves, and the same static sensitivity. The lowering leaves no trace:
// its generated processes are dropped and the invocation identity is the
// replay's.
void HierarchyBuilder::verify_systemverilog_process_replay(
    const semantic::sv::Process& source, Lowerer& lowerer,
    const frontend::Language source_language, const std::string_view path,
    const std::uint32_t invocation_before,
    const ProcessInstanceProgram& replay,
    const std::span<const HierarchicalSignalRead> replay_reads)
{
    using runtime::simir::OperationList;
    using ShareAccess = runtime::simir::operation_list_detail::ShareAccess;
    const auto invocation_replayed
        = lowerer.next_hir_callable_invocation_identity();
    const auto generated_before = lowerer.generated_process_count();
    const auto diagnostics_before = diagnostics_.size();
    const auto reads_before = design_.hierarchical_reads_.size();
    lowerer.reset_hir_callable_invocation_identity(invocation_before);
    lowerer.reset_hierarchical_reference_state();
    auto fresh = lowerer.lower_hir_process(source.id, source_language, path);
    const bool same_invocations
        = lowerer.next_hir_callable_invocation_identity()
        == invocation_replayed;
    lowerer.discard_generated_processes_from(generated_before);
    diagnostics_.resize(diagnostics_before);
    // The reads through hierarchical names it published: the replay's.
    const auto same_read = [](const HierarchicalSignalRead& left,
                               const HierarchicalSignalRead& right) {
        return left.reg == right.reg && left.signal == right.signal
            && left.implicit == right.implicit && left.path == right.path
            && left.sensitivity == right.sensitivity;
    };
    const bool same_reads = std::ranges::equal(
        std::span { design_.hierarchical_reads_ }.subspan(reads_before),
        replay_reads, same_read);
    design_.hierarchical_reads_.resize(reads_before);
    lowerer.reset_hir_callable_invocation_identity(invocation_replayed);
    const auto expanded = [](const OperationList& list) {
        OperationList result;
        for (std::size_t index = 0U; index < list.size(); ++index) {
            result.push_back(list.expanded(index));
        }
        return result;
    };
    const auto sensitivities = [](std::vector<Sensitivity> list) {
        normalize_sensitivities(list);
        std::ranges::sort(list, {}, [](const Sensitivity& sensitivity) {
            return std::tuple { sensitivity.signal,
                static_cast<std::uint8_t>(sensitivity.edge),
                sensitivity.offset, sensitivity.width };
        });
        return list;
    };
    const char* difference = nullptr;
    if (!fresh) {
        difference = "the instance's own lowering failed";
    } else if (!same_invocations) {
        difference = "callable invocation identities";
    } else if (!same_reads) {
        difference = "reads through hierarchical names";
    } else if (sensitivities(fresh->static_sensitivity)
        != sensitivities(replay.static_sensitivity)) {
        difference = "static sensitivity";
    } else {
        const auto replayed = expanded(replay.operations);
        const auto lowered = expanded(fresh->operations);
        if (ShareAccess::comparable(replayed)
            && ShareAccess::comparable(lowered)
            && !ShareAccess::same_operations(replayed, lowered)) {
            difference = "operations";
        }
    }
    if (difference != nullptr) {
        std::fprintf(stderr,
            "FSIM_VERIFY_LOOKUP_INDEXES: systemverilog process template "
            "replay of '%s' differs from its own lowering: %s\n",
            replay.name.c_str(), difference);
        semantic::lookup_mismatch("systemverilog process template replay");
    }
}

std::optional<HierarchyBuilder::SystemVerilogProcessReplay>
HierarchyBuilder::replay_systemverilog_process_template(
    const semantic::sv::Unit& unit,
    const semantic::SpecializedHirUnit& specialized,
    const semantic::sv::Process& source,
    Lowerer& lowerer,
    const std::span<const semantic::DeclarationId>,
    const frontend::Language source_language,
    const bool generated_occurrence,
    const std::string_view module_hierarchy,
    const std::string_view path,
    const std::optional<std::uint32_t> program_owner)
{
    if (source_language != frontend::Language::SystemVerilog2017
        || unit.kind != semantic::sv::UnitKind::module
        || coverage_ != nullptr
        || program_owner.has_value()
        || !systemverilog_template_process_kind(source.kind)
        || source.concurrent_assertion) {
        return std::nullopt;
    }

    SystemVerilogGeneratedProcessIdentity generated_identity;
    if (generated_occurrence) {
        const auto identity = systemverilog_generated_process_identity(
            specialized.specialization(), module_hierarchy, path);
        if (!identity) {
            return std::nullopt;
        }
        generated_identity = *identity;
    }
    const SystemVerilogProcessTemplateKey key {
        unit.id, source.id, source_language, generated_occurrence,
        std::move(generated_identity)
    };
    const auto found = systemverilog_process_templates_.find(key);
    if (found == systemverilog_process_templates_.end()) {
        return std::nullopt;
    }

    bool matching_overlay { };
    const auto callable_invocation_before
        = lowerer.next_hir_callable_invocation_identity();
    const auto overlay = overlay_class(specialized);
    for (const auto& cached : found->second) {
        if (overlay == no_overlay_class || cached.overlay_class != overlay) {
            continue;
        }
        matching_overlay = true;
        if (!same_systemverilog_process_source(cached.source, source)
            || cached.language_standard != unit.standard
            || cached.compatibility_profile
                != unit.compatibility_profile
            || !cached.common
            || (source.kind == semantic::sv::ProcessKind::always
                && cached.program.static_sensitivity.empty())) {
            continue;
        }
        const bool has_callable_invocations
            = cached.callable_invocation_after
                != cached.callable_invocation_before;
        if (has_callable_invocations
            && callable_invocation_before
                != cached.callable_invocation_before) {
            continue;
        }

        const auto target_roles = resolve_systemverilog_template_roles(
            lowerer, cached.signal_roles);
        if (!target_roles) {
            continue;
        }
        const auto signal_remap = make_systemverilog_template_signal_remap(
            cached.signal_roles,
            *target_roles,
            design_.signal_info_,
            design_.signals_);
        if (!signal_remap) {
            continue;
        }

        ProcessInstanceProgram replay = cached.program;
        replay.id = static_cast<ProcessId>(design_.process_count());
        const auto cached_name = std::string_view { cached.program.name };
        if (!cached_name.starts_with(cached.hierarchy)
            || (cached_name.size() > cached.hierarchy.size()
                && cached_name[cached.hierarchy.size()] != '.')) {
            continue;
        }
        if (!generated_occurrence
            && (source.name.empty()
                || unnamed_process_scope(*compiled_, source.scope))) {
            // The lowerer derives anonymous names from the new runtime
            // ProcessId; copying the cached suffix would retain the
            // prototype's stale `.process_<id>` suffix.
            replay.name = std::string { path } + ".process_"
                + std::to_string(replay.id);
        } else {
            replay.name = std::string { path }
                + std::string {
                    cached_name.substr(cached.hierarchy.size()) };
        }
        if (!remap_systemverilog_template_process(
                replay, *signal_remap, cached.hierarchy, path,
                design_.signal_info_)) {
            continue;
        }
        std::vector<HierarchicalSignalRead> reads;
        reads.reserve(cached.hierarchical_reads.size());
        for (std::size_t index = 0;
             index < cached.hierarchical_reads.size(); ++index) {
            const auto& cached_read = cached.hierarchical_reads[index];
            const auto mapped = signal_remap->find(cached_read.signal);
            auto member_path = systemverilog_interface_member_path(
                specialized.design(),
                cached.signal_roles[cached.hierarchical_read_roles[index]],
                path);
            if (mapped == signal_remap->end() || !member_path) {
                break;
            }
            auto read = cached_read;
            read.process = replay.id;
            read.signal = mapped->second;
            read.path = std::move(*member_path);
            reads.push_back(std::move(read));
        }
        if (reads.size() != cached.hierarchical_reads.size()) {
            continue;
        }
        replay.observed = source.concurrent_assertion;
        replay.reactive = !source.concurrent_assertion
            && program_owner.has_value();
        replay.program_owner = program_owner;
        if (has_callable_invocations
            && !lowerer.advance_hir_callable_invocation_identity(
                cached.callable_invocation_before,
                cached.callable_invocation_after)) {
            continue;
        }
        record_lowering_census(generated_occurrence
                ? systemverilog_generated_process_template_replays_
                : systemverilog_ordinary_process_template_replays_);
        if (semantic::lookup_verify_enabled()) {
            verify_systemverilog_process_replay(source, lowerer,
                source_language, path, callable_invocation_before, replay,
                reads);
        }
        for (auto& read : reads) {
            design_.hierarchical_reads_.push_back(std::move(read));
        }
        return SystemVerilogProcessReplay {
            cached.common, std::move(replay)
        };
    }
    if (matching_overlay) {
        record_lowering_census(generated_occurrence
                ? systemverilog_generated_process_template_rejections_
                : systemverilog_ordinary_process_template_rejections_);
    }
    return std::nullopt;
}

bool HierarchyBuilder::remember_systemverilog_process_template(
    const semantic::sv::Unit& unit,
    const semantic::SpecializedHirUnit& specialized,
    const semantic::sv::Process& source,
    const Lowerer& lowerer,
    const std::span<const semantic::DeclarationId> signal_declarations,
    const frontend::Language source_language,
    const bool generated_occurrence,
    const std::string_view module_hierarchy,
    const std::string_view hierarchy,
    const std::uint32_t callable_invocation_before,
    const std::uint32_t callable_invocation_after,
    const Process& process)
{
    // Plain `always` is cacheable only when lowering proves a static
    // sensitivity. Timed empty-sensitivity loops remain per occurrence.
    if (source_language != frontend::Language::SystemVerilog2017
        || unit.kind != semantic::sv::UnitKind::module
        || coverage_ != nullptr
        || process.program_owner.has_value()
        || !systemverilog_template_process_kind(source.kind)
        || source.concurrent_assertion
        || (source.kind == semantic::sv::ProcessKind::always
            && process.static_sensitivity.empty())
        || process.scheduling_domain
            != ProcessSchedulingDomain::systemverilog
        || process.string_register_count != 0U
        || process.container_register_count != 0U
        || ((!process.debug_locals.empty()
             || runtime::simir::has_function_results(process.call_results))
            && callable_invocation_after == callable_invocation_before)
        || !process.debug_string_locals.empty()
        || !process.debug_container_locals.empty()
        || process.switch_source || process.switch_target
        || process.switch_control
        || !process.operations.signal_remap().empty()
        || !process.operations.instance_operation_overrides().empty()
        || callable_invocation_after < callable_invocation_before) {
        return false;
    }

    SystemVerilogGeneratedProcessIdentity generated_identity;
    if (generated_occurrence) {
        const auto identity = systemverilog_generated_process_identity(
            specialized.specialization(), module_hierarchy, hierarchy);
        if (!identity) {
            return false;
        }
        generated_identity = *identity;
    }

    auto signal_roles = systemverilog_process_signal_roles(
        process, lowerer, specialized, signal_declarations);
    if (!signal_roles) {
        return false;
    }
    std::map<SignalId, SignalId> identity_signals;
    for (const auto& role : *signal_roles) {
        if (!identity_signals.emplace(role.signal, role.signal).second) {
            return false;
        }
    }
    Process identity_check = process;
    if (!remap_systemverilog_template_process(
            identity_check, identity_signals, hierarchy, hierarchy,
            design_.signal_info_)) {
        return false;
    }
    // Replay remaps only signal operands and debug scopes
    // (remap_template_operations), so every operation must be one a move
    // to another hierarchy keeps: an operation that names a design
    // container object (a memory element write) or other per-instance
    // storage would still name this instance's.
    for (std::size_t index = 0; index < process.operations.size(); ++index) {
        auto operation = process.operations.expanded(index);
        if (!remap_concurrent_operation(
                operation, identity_signals, hierarchy, hierarchy)) {
            return false;
        }
    }

    // The reads through hierarchical names the lowering published for SDF
    // net delays (the last rows, the process's id being new). Each must read
    // a member of an interface an interface port connects (its role), by
    // the path that port and member give in this instance: a replay
    // publishes it with the path they give in its own (REPLAN R5 S7).
    std::vector<HierarchicalSignalRead> hierarchical_reads;
    std::vector<std::uint32_t> hierarchical_read_roles;
    std::unordered_map<SignalId, std::uint32_t> role_of_signal;
    for (std::size_t index = 0; index < signal_roles->size(); ++index) {
        role_of_signal.emplace((*signal_roles)[index].signal,
            static_cast<std::uint32_t>(index));
    }
    const auto& reads = design_.hierarchical_reads_;
    for (auto index = reads.size();
         index-- > 0U && reads[index].process == process.id;) {
        const auto& read = reads[index];
        const auto role = role_of_signal.find(read.signal);
        if (role == role_of_signal.end()) {
            return false;
        }
        const auto expected = systemverilog_interface_member_path(
            specialized.design(), (*signal_roles)[role->second], hierarchy);
        if (!expected || *expected != read.path) {
            return false;
        }
        hierarchical_reads.push_back(read);
        hierarchical_read_roles.push_back(role->second);
    }
    std::ranges::reverse(hierarchical_reads);
    std::ranges::reverse(hierarchical_read_roles);

    const SystemVerilogProcessTemplateKey key {
        unit.id, source.id, source_language, generated_occurrence,
        std::move(generated_identity)
    };
    auto& templates = systemverilog_process_templates_[key];
    const auto overlay = overlay_class(specialized);
    if (overlay != no_overlay_class
        && std::ranges::any_of(templates, [&](const auto& cached) {
               return cached.overlay_class == overlay;
           })) {
        return false;
    }
    auto common = design_.intern_process_template(
        ProcessProgramView { process });
    ProcessInstanceProgram instance { ProcessProgramView { process } };
    templates.push_back(SystemVerilogProcessTemplate {
        source,
        unit.standard,
        unit.compatibility_profile,
        std::string { hierarchy },
        std::move(common),
        std::move(instance),
        std::move(*signal_roles),
        callable_invocation_before,
        callable_invocation_after,
    });
    templates.back().overlay_class = overlay;
    templates.back().hierarchical_reads = std::move(hierarchical_reads);
    templates.back().hierarchical_read_roles
        = std::move(hierarchical_read_roles);
    record_lowering_census(generated_occurrence
            ? systemverilog_generated_process_templates_lowered_
            : systemverilog_ordinary_process_templates_lowered_);
    return true;
}

namespace {

// A hash of fields ProcessProgramTemplate::matches compares: templates it
// finds equal hash alike.
[[nodiscard]] std::size_t process_template_match_hash(
    const ProcessProgramView& process)
{
    std::size_t hash = std::hash<std::string> { }(process.language_standard());
    const auto mix = [&hash](const std::size_t value) {
        hash ^= value + 0x9e3779b97f4a7c15ULL + (hash << 6U) + (hash >> 2U);
    };
    mix(std::hash<std::string> { }(process.compatibility_profile()));
    mix(process.register_count());
    mix(process.string_register_count());
    mix(process.container_register_count());
    mix(static_cast<std::size_t>(process.scheduling_domain()));
    for (const auto& local : process.debug_locals()) {
        mix(std::hash<std::string> { }(local.name));
        mix(local.register_id);
        mix(local.width);
    }
    for (const auto& profile : process.expression_profiles()) {
        mix(profile.source.line);
        mix(profile.source.column);
        mix(profile.width);
        mix(static_cast<std::size_t>(profile.sizing));
        mix(static_cast<std::size_t>(profile.domain));
        mix(profile.is_signed ? 1U : 0U);
    }
    return hash;
}

} // namespace

void HierarchyBuilder::canonicalize_process_operations(Process& process)
{
    if (coverage_ != nullptr) {
        return;
    }
    if (!process_operations_shareable(process)) {
        return;
    }

    ProcessOperationGroupingKey key;
    key.operation_count = process.operations.size();
    key.register_count = process.register_count;
    key.string_register_count = process.string_register_count;
    key.container_register_count = process.container_register_count;
    const auto register_value_kinds
        = runtime::simir::process_layout_detail::ProcessLayoutAccess::view(
            process.register_value_kinds);
    key.register_value_kinds.assign(
        register_value_kinds.begin(), register_value_kinds.end());
    key.operation_kinds.reserve(process.operations.size());
    for (const auto& operation : std::as_const(process.operations)) {
        key.operation_kinds.emplace_back(
            operation_group_index(operation),
            operation_alternative_index(operation));
    }
    key.sensitivity_edges.reserve(process.static_sensitivity.size());
    for (const auto& sensitivity : process.static_sensitivity) {
        key.sensitivity_edges.push_back(sensitivity.edge);
    }
    const auto trigger_regions
        = runtime::simir::process_layout_detail::ProcessLayoutAccess::view(
            process.static_trigger_regions);
    key.trigger_regions.reserve(trigger_regions.size());
    for (const auto& region : trigger_regions) {
        key.trigger_regions.emplace_back(
            region.begin, region.end, region.mask);
    }
    key.language_standard = process.language_standard;
    key.compatibility_profile = process.compatibility_profile;

    auto& group = process_operation_representatives_[key];
    auto& representatives = group.all;
    std::erase_if(
        representatives,
        [&](const ProcessId representative) {
            return representative >= design_.process_count();
        });
    for (const auto representative : representatives) {
        const auto representative_process
            = design_.process_view(representative);
        // Representatives passed the same shareability check.
        if (process_program_detail::share_operations(
                representative_process,
                process,
                design_.signals_,
                &operation_scratch_, true)) {
            return;
        }
    }
    representatives.push_back(process.id);
    group.by_template[process_template_match_hash(
                          ProcessProgramView { process })]
        .push_back(process.id);
}

void HierarchyBuilder::canonicalize_process_operations(
    const std::shared_ptr<const ProcessProgramTemplate>& common,
    ProcessInstanceProgram& instance)
{
    if (coverage_ != nullptr || common == nullptr
        || !process_program_detail::operation_list_shareable(
            instance.operations)) {
        return;
    }

    const auto share = [&](const ProcessId representative) {
        // Representatives passed the same shareability check.
        return process_program_detail::share_operations(
            design_.process_view(representative), *common, instance,
            design_.signals_, &operation_scratch_, true);
    };
    // An instance of a template usually shares with the template's last
    // representative; try it before building the grouping key.
    const auto remembered = representative_of_template_.find(common.get());
    if (remembered != representative_of_template_.end()
        && remembered->second < design_.process_count()) {
        // A replay of the template already holds the representative's body
        // (remap_template_operations overrides operands, never the body):
        // sharing it again would only unshare, compare and re-share it.
        if (instance.operations.body_identity() != nullptr
            && instance.operations.body_identity()
                == design_.process_view(remembered->second)
                       .operations()
                       .body_identity()) {
            return;
        }
        if (share(remembered->second)) {
            return;
        }
    }

    const ProcessProgramView process { *common, instance };
    ProcessOperationGroupingKey key;
    key.operation_count = process.operations().size();
    key.register_count = process.register_count();
    key.string_register_count = process.string_register_count();
    key.container_register_count = process.container_register_count();
    const auto register_value_kinds
        = runtime::simir::process_layout_detail::ProcessLayoutAccess::view(
            process.register_value_kinds());
    key.register_value_kinds.assign(
        register_value_kinds.begin(), register_value_kinds.end());
    key.operation_kinds.reserve(process.operations().size());
    for (const auto& operation : process.operations()) {
        key.operation_kinds.emplace_back(
            operation_group_index(operation),
            operation_alternative_index(operation));
    }
    key.sensitivity_edges.reserve(process.static_sensitivity().size());
    for (const auto& sensitivity : process.static_sensitivity()) {
        key.sensitivity_edges.push_back(sensitivity.edge);
    }
    const auto trigger_regions
        = runtime::simir::process_layout_detail::ProcessLayoutAccess::view(
            process.static_trigger_regions());
    key.trigger_regions.reserve(trigger_regions.size());
    for (const auto& region : trigger_regions) {
        key.trigger_regions.emplace_back(
            region.begin, region.end, region.mask);
    }
    key.language_standard = process.language_standard();
    key.compatibility_profile = process.compatibility_profile();

    auto& group = process_operation_representatives_[key];
    const auto stale = [&](const ProcessId representative) {
        return representative >= design_.process_count();
    };
    std::erase_if(group.all, stale);
    // Only a representative whose template matches this one can share.
    auto& representatives
        = group.by_template[process_template_match_hash(process)];
    std::erase_if(representatives, stale);
    for (const auto representative : representatives) {
        if (remembered != representative_of_template_.end()
            && representative == remembered->second) {
            continue;
        }
        if (share(representative)) {
            representative_of_template_[common.get()] = representative;
            return;
        }
    }
    group.all.push_back(instance.id);
    representatives.push_back(instance.id);
    representative_of_template_[common.get()] = instance.id;
}

HierarchyBuilder::HierarchyBuilder(
    const semantic::ValidatedCompiledDesign compiled,
    ElaboratedDesign& design,
    std::vector<Diagnostic>& diagnostics,
    const std::span<const Binding> bindings,
    const std::span<const SystemCInstanceDescription> systemc_instances,
    SystemCFactoryProvider* systemc_provider,
    const std::span<const std::string> search_libraries,
    const CoverageHirContext* coverage)
    : validated_compiled_(compiled),
      compiled_(&compiled.design()),
      design_(design),
      coverage_(coverage),
      diagnostics_(diagnostics),
      systemc_provider_(systemc_provider),
      systemc_candidates_(
          systemc_provider != nullptr
              ? systemc_provider->candidates()
              : std::vector<SystemCFactoryCandidate>{}),
      systemc_libraries_(
          systemc_provider != nullptr
              ? systemc_provider->libraries()
              : std::vector<std::string>{}),
      search_libraries_(
          search_libraries.begin(), search_libraries.end()) {
    // FSIM_PROFILE_LOWERING=0 keeps phase profiles free of census timing.
    const char* lowering_profile = std::getenv("FSIM_PROFILE_LOWERING");
    lowering_census_enabled_ = lowering_profile != nullptr
        ? std::string_view { lowering_profile } != "0"
        : std::getenv("FSIM_PROFILE_PHASES") != nullptr;
    const char* merge_setting = std::getenv("FSIM_MERGE_CONSTANT_DRIVERS");
    merge_constant_drivers_ = merge_setting == nullptr
        || std::string_view { merge_setting } != "0";
    // The bindings by folded path key (support::binding_path_key), each
    // key's case variants together; which of them names an elaborated
    // instance is decided per instance by the language of each part
    // (binding_for). Two bindings of one exact path name the same
    // instances: the second is a duplicate however the path is elaborated.
    std::unordered_set<std::string_view> exact_paths;
    for (const auto& binding : bindings) {
        if (!exact_paths.insert(binding.instance).second) {
            report(
                "FSIM-ELAB-BIND-010",
                "duplicate binding for instance '" + binding.instance + "'",
                {});
            continue;
        }
        auto key = support::binding_path_key(binding.instance);
        for (const auto part : support::split_binding_path(key)) {
            const auto end = static_cast<std::size_t>(
                part.data() + part.size() - key.data());
            binding_key_prefixes_.insert(key.substr(0U, end));
        }
        bindings_[std::move(key)].push_back(&binding);
        binding_order_.push_back(&binding);
    }
    for (const auto& instance : systemc_instances) {
        if (!systemc_instances_.emplace(instance.path, &instance).second) {
            report(
                "FSIM-ELAB-BIND-032",
                "duplicate constructed SystemC instance path '"
                    + instance.path + "'",
                {});
        }
    }
    std::set<std::pair<std::string, std::string>> factories;
    for (const auto& candidate : systemc_candidates_) {
        if (!factories.emplace(candidate.library, candidate.name).second) {
            report(
                "FSIM-ELAB-BIND-018",
                "duplicate SystemC factory '" + candidate.name
                    + "' in logical library '" + candidate.library + "'",
                {});
        }
    }
    for (const auto& unit : compiled_->systemverilog_units()) {
        if (unit.kind == semantic::sv::UnitKind::package) {
            register_systemverilog_resolution_functions(unit);
        }
    }
    validate_systemverilog_extern_declarations();
}

// The first part of two overlays that differs (census, REPLAN R1).
HierarchyBuilder::OverlayDifference HierarchyBuilder::first_overlay_difference(
    const semantic::SpecializedHirOverlay& first,
    const semantic::SpecializedHirOverlay& second)
{
    using D = HierarchyBuilder::OverlayDifference;
    if (first.unit != second.unit) { return D::unit; }
    if (first.scope != second.scope) { return D::scope; }
    if (first.language != second.language) { return D::language; }
    if (first.hierarchy_identities != second.hierarchy_identities) {
        return D::hierarchy_identities;
    }
    if (first.residual_expressions != second.residual_expressions) {
        return D::residual_expressions;
    }
    if (first.dependent_generates != second.dependent_generates) {
        return D::dependent_generates;
    }
    const auto& left = first.actual_identities;
    const auto& right = second.actual_identities;
    if (left.size() != right.size()) { return D::actual_count; }
    for (std::size_t index = 0U; index < left.size(); ++index) {
        const auto& a = left[index];
        const auto& b = right[index];
        if (a == b) { continue; }
        if (a.declaration != b.declaration) { return D::actual_declaration; }
        if (a.identity != b.identity) { return D::actual_identity; }
        if (a.actual_declaration != b.actual_declaration) {
            return D::actual_binding;
        }
        if (a.actual_expression != b.actual_expression) {
            return D::actual_expression;
        }
        if (a.source != b.source) { return D::actual_source; }
        if (a.vhdl_packed_value != b.vhdl_packed_value
            || a.vhdl_boolean_array_value != b.vhdl_boolean_array_value
            || a.vhdl_record_value != b.vhdl_record_value
            || a.vhdl_elaborated_bits != b.vhdl_elaborated_bits) {
            return D::actual_value;
        }
        if (a.vhdl_type != b.vhdl_type || a.systemverilog_type != b.systemverilog_type
            || a.vhdl_elaborated_subtype != b.vhdl_elaborated_subtype) {
            return D::actual_type;
        }
        return D::actual_other;
    }
    return D::none;
}

} // namespace fsim::elaboration
