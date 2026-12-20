// SPDX-License-Identifier: Apache-2.0
#include "lowerer_internal.hpp"

#include "fsim/semantic/lookup_verify.hpp"
#include "fsim/semantic/vhdl_native_identity.hpp"
#include "fsim/support/stack_growth.hpp"

#include <cstdio>
#include <utility>
#include <stdexcept>
#include <unordered_set>

namespace fsim::elaboration {
namespace {

// Whether the name `node` (an indexed name and the prefixes it is written
// on: indexed, slice and selected-element names, through their operand 0,
// to the name of the object) reaches an object an access value designates:
// a dereference typing decided and stored on one of them (Expression::
// implicit_dereferences, IEEE 1076-2019 8.1, 8.3, 8.4) or an explicit
// `.all`. The prefixes' types are never re-derived to decide it.
bool hir_dereferenced_name(const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::Expression& node)
{
    const auto* current = &node;
    // A name has at most as many prefixes as nodes; the bound only stops a
    // malformed cycle.
    for (std::size_t depth { }; depth < 4096U; ++depth) {
        if (current->implicit_dereferences != 0U
            || (current->kind == semantic::vhdl::ExpressionKind::call
                && current->marker
                    == support::ExpressionMarker::vhdl_dereference)) {
            return true;
        }
        const bool prefixed
            = current->kind == semantic::vhdl::ExpressionKind::index
            || current->kind == semantic::vhdl::ExpressionKind::slice
            || (current->kind == semantic::vhdl::ExpressionKind::call
                && (current->marker == support::ExpressionMarker::none
                    || current->marker
                        == support::ExpressionMarker::vhdl_member));
        if (!prefixed || current->operands.empty()) {
            return false;
        }
        const auto prefix = unit.find_expression(current->operands.front());
        if (!prefix || prefix->vhdl == nullptr) {
            return false;
        }
        current = prefix->vhdl;
    }
    return false;
}

} // namespace

// The access value whose designated object the name `node` selects a part
// of: the prefix at the nearest dereference typing stored on the name or a
// prefix of it (Expression::implicit_dereferences bit 0, IEEE 1076-2019
// 8.1) or the operand of an explicit `.all`; none when the parts of a
// selected name hold the dereference (its member selection reads them).
std::optional<semantic::ExpressionId> hir_dereferenced_access_value(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::Expression& node)
{
    const auto* current = &node;
    for (std::size_t depth { }; depth < 4096U; ++depth) {
        if (current->kind == semantic::vhdl::ExpressionKind::call
            && current->marker
                == support::ExpressionMarker::vhdl_dereference) {
            return current->operands.size() == 1U
                ? std::optional { current->operands.front() }
                : std::nullopt;
        }
        const bool prefixed
            = current->kind == semantic::vhdl::ExpressionKind::index
            || current->kind == semantic::vhdl::ExpressionKind::slice
            || (current->kind == semantic::vhdl::ExpressionKind::call
                && (current->marker == support::ExpressionMarker::none
                    || current->marker
                        == support::ExpressionMarker::vhdl_member));
        if (!prefixed || current->operands.empty()) {
            return std::nullopt;
        }
        if ((current->implicit_dereferences & 1U) != 0U) {
            return current->operands.front();
        }
        if (current->implicit_dereferences != 0U) {
            return std::nullopt;
        }
        const auto prefix = unit.find_expression(current->operands.front());
        if (!prefix || prefix->vhdl == nullptr) {
            return std::nullopt;
        }
        current = prefix->vhdl;
    }
    return std::nullopt;
}

namespace {

// STD.TEXTIO.LINE: a type whose subtype chain reaches the native LINE
// declaration (IEEE 1076-2019 16.4), however it is spelled.
bool compiler_owned_textio_line_type(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::SubtypeIndication& subtype,
    const semantic::ScopeId /*use_scope*/,
    const semantic::vhdl::TypeDefinition* type)
{
    const auto target = subtype.type_mark.target.valid()
        ? subtype.type_mark.target
        : type != nullptr ? type->id : semantic::TypeId { };
    const auto* entry = semantic::vhdl_native_type_of(unit, target);
    return entry != nullptr
        && entry->package_id == semantic::VhdlNativePackage::std_textio
        && entry->name == semantic::VhdlNativeName::line;
}
const semantic::vhdl::TypeDefinition* hir_vhdl_named_type(
    const semantic::SpecializedHirUnit& unit,
    const semantic::vhdl::SubtypeIndication& subtype,
    const semantic::vhdl::TypeForm required)
{
    // The type an indication's written mark selects, as analysis stored it
    // (IEEE 1076-2019 12.3, 12.4); none for a STANDARD row (16.3), which has
    // no model type, or an unresolved mark. Never the mark's spelling.
    const auto stored_type = [&](const semantic::vhdl::SubtypeIndication& indication) {
        const auto& mark = indication.written_type_mark;
        if (!mark || !mark->analyzed || !mark->selected || mark->selected_parts != 0U) {
            return semantic::TypeId { };
        }
        const auto declaration = unit.find_declaration(*mark->selected);
        return declaration && declaration->vhdl != nullptr
                && declaration->vhdl->declared_type
            ? *declaration->vhdl->declared_type
            : semantic::TypeId { };
    };

    const semantic::vhdl::SubtypeIndication* current = &subtype;
    auto type_id = subtype.type_mark.target;
    std::unordered_set<std::uint32_t> visited;
    while (true) {
        if (!type_id.valid()) {
            type_id = stored_type(*current);
            if (!type_id.valid()) {
                return nullptr;
            }
        }
        if (!visited.insert(type_id.value()).second) {
            return nullptr;
        }
        const auto type = unit.find_type(type_id);
        if (!type || type->vhdl == nullptr) {
            const auto stored = stored_type(*current);
            if (!stored.valid() || stored == type_id) {
                return nullptr;
            }
            type_id = stored;
            continue;
        }
        if (type->vhdl->form == required) {
            return type->vhdl;
        }
        if (type->vhdl->form != semantic::vhdl::TypeForm::subtype
            && type->vhdl->form != semantic::vhdl::TypeForm::alias) {
            return nullptr;
        }
        current = &type->vhdl->base;
        type_id = type->vhdl->base.type_mark.target;
    }
}

// Whether typing applied the predefined "=" or "/=" of an access type
// (IEEE 1076-2019 5.4.1, 9.2.3, 12.5; Expression::predefined_operation):
// an overload is a function call, and an undecided node takes no
// predefined path by its operator symbol (gate BD2 E7.1).
bool hir_vhdl_access_equality(const semantic::vhdl::Expression& expression)
{
    const auto applied = semantic::vhdl::applied_operator(expression);
    return applied.application
            == semantic::vhdl::OperatorApplication::predefined
        && (applied.operation == semantic::vhdl::PredefinedOperation::eq
            || applied.operation == semantic::vhdl::PredefinedOperation::ne);
}

const semantic::vhdl::TypeDefinition* hir_vhdl_array_type(
    const semantic::SpecializedHirUnit& unit,
    semantic::TypeId type_id)
{
    const auto* definition = semantic::vhdl_base_type_definition(unit, type_id);
    return definition != nullptr
            && definition->form == semantic::vhdl::TypeForm::array
        ? definition
        : nullptr;
}

// The type of an allocator's or qualified expression's subtype marker (marker
// vhdl_subtype): the type mark name analysis stored on the marker node (IEEE
// 1076-2019 12.3, 12.4), else the spelling lookup of a unit analysis did not
// resolve.
semantic::CompiledVhdlTypeIdentityResolution marker_type_identity(
    const semantic::CompiledDesignResolver& resolver,
    const semantic::vhdl::Expression& marker, const semantic::ScopeId scope)
{
    const std::string_view mark { marker.marker_argument };
    if (marker.qualified_type_mark) {
        if (auto stored = resolver.stored_vhdl_type_identity(
                *marker.qualified_type_mark, scope)) {
            return *stored;
        }
    }
    semantic::note_vhdl_unstored_reference(
        "marker_type_identity", mark, scope);
    return { };
}

// The width and scale in its primary unit of unit `unit_name` of physical
// type `stored_id` (IEEE 1076-2008 5.2.4, 5.2.4.1).
std::optional<std::pair<std::size_t, std::int64_t>> physical_unit_in_type(
    const semantic::SpecializedHirUnit& unit_hir,
    const semantic::TypeId stored_id, const std::string_view unit_name,
    const std::size_t expected_width,
    const std::optional<semantic::DeclarationId> unit_declaration = std::nullopt)
{
    const auto type = unit_hir.find_type(stored_id);
    if (!type || type->vhdl == nullptr
        || type->vhdl->form
            != semantic::vhdl::TypeForm::physical) {
        return std::nullopt;
    }
    const auto width = vhdl_subtype_width(type->vhdl->base);
    if (expected_width != 0U && width && *width != expected_width) {
        return std::nullopt;
    }
    const auto unit = std::ranges::find_if(
        type->vhdl->physical_units,
        [&](const semantic::vhdl::PhysicalUnit& candidate) {
            // The unit the literal's typing selected (5.2.4.1), else the
            // unit of that name among this type's units.
            return unit_declaration
                ? candidate.declaration == *unit_declaration
                : equal_ignoring_ascii_case(candidate.name, unit_name);
        });
    if (unit == type->vhdl->physical_units.end()) {
        return std::nullopt;
    }
    std::unordered_map<std::string, std::int64_t> scales;
    for (const auto& candidate : type->vhdl->physical_units) {
        std::optional<std::int64_t> candidate_scale
            = candidate.scale_factor;
        if (!candidate_scale && !candidate.scale) {
            candidate_scale = 1;
        }
        if (!candidate_scale && candidate.scale) {
            const auto scale_expression
                = unit_hir.find_expression(
                    *candidate.scale);
            if (scale_expression
                && scale_expression->vhdl != nullptr
                && scale_expression->vhdl->marker
                    == support::ExpressionMarker::vhdl_physical
                && scale_expression->vhdl->operands.size() == 1U) {
                const auto referenced
                    = scale_expression->vhdl->marker_argument;
                const auto prior = scales.find(referenced);
                const auto multiplier = unit_hir
                    .evaluate_integral_expression(
                        scale_expression->vhdl->operands.front());
                if (prior != scales.end() && multiplier
                    && *multiplier >= 0
                    && (*multiplier == 0
                        || prior->second
                            <= std::numeric_limits<std::int64_t>::max()
                                / *multiplier)) {
                    candidate_scale = prior->second * *multiplier;
                }
            }
        }
        if (!candidate_scale) {
            break;
        }
        scales.insert_or_assign(candidate.name, *candidate_scale);
    }
    const auto resolved_scale = scales.find(unit->name);
    if (resolved_scale == scales.end()) {
        return std::nullopt;
    }
    // Without a context width, a physical type is as wide as an
    // integer type with its range (IEEE 1076-2008 5.2.4.1).
    const auto range_width = [&]() -> std::size_t {
        auto constraints = type->vhdl->base.constraints;
        if (type->vhdl->scalar_range) {
            constraints.insert(constraints.begin(),
                *type->vhdl->scalar_range);
        }
        for (const auto& constraint : constraints) {
            const auto left = constraint.left ? constraint.left
                : constraint.left_expression
                ? unit_hir.evaluate_integral_expression(
                      *constraint.left_expression)
                : std::nullopt;
            const auto right = constraint.right ? constraint.right
                : constraint.right_expression
                ? unit_hir.evaluate_integral_expression(
                      *constraint.right_expression)
                : std::nullopt;
            if (left && right) {
                const auto fits = [](const std::int64_t value) {
                    return value >= std::numeric_limits<std::int32_t>::min()
                        && value <= std::numeric_limits<std::int32_t>::max();
                };
                return fits(*left) && fits(*right) ? 32U : 64U;
            }
        }
        return 0U;
    };
    const auto resolved_width = expected_width != 0U
        ? expected_width
        : width ? *width
                : range_width();
    return std::pair<std::size_t, std::int64_t> {
        resolved_width, resolved_scale->second };
}

} // namespace

const semantic::vhdl::TypeDefinition*
Lowerer::hir_vhdl_access_type_definition(
    const semantic::vhdl::SubtypeIndication& subtype) const
{
    if (specialized_hir_unit_ == nullptr) {
        return nullptr;
    }
    const auto* type = hir_vhdl_named_type(
        *specialized_hir_unit_, subtype, semantic::vhdl::TypeForm::access);
    // STD.TEXTIO.LINE (access STRING, IEEE 1076-2019 16.4) is held as a
    // string register, not as a handle into an access heap.
    if (type != nullptr
        && compiler_owned_textio_line_type(
            *specialized_hir_unit_, subtype, { }, type)) {
        return nullptr;
    }
    return type;
}

RegisterId Lowerer::issue_hir_vhdl_access_handle(
    const HirVhdlAccessHeap& heap, const frontend::SourceSpan& span,
    const std::function<void(RegisterId)>& store)
{
    const auto issued_size = allocate_register(
        32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(ContainerSize {
        issued_size, heap.issued_handles });
    const auto live_size = allocate_register(
        32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(ContainerSize {
        live_size, heap.objects });
    const auto maximum
        = load_constant(unsigned_value(heap.maximum_live_objects, 32U),
            frontend::ValueDomain::Bit2);
    const auto within_limit = allocate_register(
        1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(Binary {
        BinaryOperator::less_unsigned, within_limit, live_size, maximum });
    process_.operations.emplace_back(Assert {
        within_limit,
        "VHDL access allocation exceeded its owning-storage limit",
        AssertionSeverity::failure,
        runtime_source_location(span),
    });
    // Handles are never reused: the next one is one past every handle
    // issued so far, so a stale handle stays detectable.
    const auto one
        = load_constant(unsigned_value(1U, 32U), frontend::ValueDomain::Bit2);
    const auto handle = allocate_register(
        32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Binary {
        BinaryOperator::add_unsigned, handle, issued_size, one });
    store(handle);
    const auto token
        = load_constant(unsigned_value(1U, 1U), frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(PushContainer {
        heap.issued_handles, token, false, std::nullopt });
    return handle;
}

void Lowerer::emit_hir_vhdl_access_live_check(const HirVhdlAccessHeap& heap,
    const RegisterId handle, const frontend::SourceSpan& span)
{
    const auto live_result = allocate_register(
        32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(ContainerExists {
        live_result, heap.objects, handle, false });
    const auto live = resize_register(live_result, 1U, false);
    process_.operations.emplace_back(Assert {
        live,
        "VHDL access dereference used a null, stale, or foreign handle",
        AssertionSeverity::failure,
        runtime_source_location(span),
        runtime::simir::RunTimeCheck::null_access,
    });
}

void Lowerer::emit_hir_vhdl_access_subtype_check(
    const semantic::vhdl::SubtypeIndication& access_subtype,
    const RegisterId handle, const frontend::SourceSpan& span)
{
    const auto* type = hir_vhdl_named_type(*specialized_hir_unit_,
        access_subtype, semantic::vhdl::TypeForm::access);
    if (type == nullptr) {
        type = hir_vhdl_access_type_definition(access_subtype);
    }
    if (type == nullptr) {
        return;
    }
    const auto effective = hir_effective_vhdl_subtype(access_subtype);
    if (!effective) {
        return;
    }
    std::vector<const semantic::vhdl::RangeConstraint*> ranges;
    for (const auto& constraint : effective->constraints) {
        if (constraint.kind == semantic::vhdl::RangeKind::array_index) {
            ranges.push_back(&constraint);
        }
    }
    if (ranges.empty()) {
        return;
    }
    // Only an access type designating an unconstrained array has access
    // subtypes with an index constraint (5.3.2.2, 6.3); its objects keep
    // their own bounds (the shaped heap).
    const auto profile = hir_vhdl_shaped_heap_profile(*type);
    if (!profile || !profile->members.empty()
        || ranges.size() > profile->constraints.size()) {
        return;
    }
    auto* heap = hir_vhdl_access_heap(*type, span);
    if (heap == nullptr || !heap->shaped) {
        return;
    }
    // A null (or deallocated) value designates no object: it belongs to
    // every subtype of the access type.
    const auto live_result = allocate_register(
        32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(ContainerExists {
        live_result, heap->objects, handle, false });
    const auto live = resize_register(live_result, 1U, false);
    const auto branch = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations.emplace_back(Branch { });
    const auto check_arm = static_cast<InstructionIndex>(
        process_.operations.size());
    const auto object = allocate_container_register(heap->shaped->type);
    process_.operations.emplace_back(ContainerElementRead {
        object, heap->objects, handle, false, { } });
    std::optional<RegisterId> satisfied;
    const auto conjoin = [&](const RegisterId condition) {
        if (!satisfied) {
            satisfied = condition;
            return;
        }
        const auto both = allocate_register(1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::bit_and, both, *satisfied, condition });
        satisfied = both;
    };
    const auto query = [&](const std::uint32_t dimension,
                           const VhdlShapedAttribute attribute) {
        const bool boolean = attribute == VhdlShapedAttribute::ascending;
        const auto value = allocate_register(boolean ? 1U : 64U,
            boolean ? frontend::ValueDomain::Boolean
                    : frontend::ValueDomain::Integer);
        process_.operations.emplace_back(VhdlShaped {
            VhdlShapedOperation::query, { }, object, value, { }, { }, { },
            dimension, attribute, boolean ? 1U : 64U, { } });
        return value;
    };
    const auto bound = [&](const std::optional<std::int64_t> constant,
                           const std::optional<semantic::ExpressionId> source)
        -> std::optional<RegisterId> {
        if (constant) {
            return load_integer(*constant, 64U, frontend::ValueDomain::Integer);
        }
        if (!source) {
            return std::nullopt;
        }
        const auto width = hir_expression_width(
            *source, hir_process_scope_).value_or(32U);
        const auto value = lower_hir_expression(*source, width);
        return value ? std::optional { resize_register(*value, 64U, true) }
                     : std::nullopt;
    };
    const auto equal = [&](const RegisterId left, const RegisterId right) {
        const auto result = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::equal, result, left, right });
        conjoin(result);
    };
    for (std::size_t dimension { }; dimension < ranges.size(); ++dimension) {
        const auto& range = *ranges[dimension];
        const auto descending = range.direction_from_bounds
            ? hir_vhdl_range_direction(range, hir_process_scope_)
            : std::optional { range.descending };
        const auto left = bound(hir_range_left(range), range.left_expression);
        const auto right = bound(hir_range_right(range), range.right_expression);
        if (!descending || !left || !right) {
            continue;
        }
        const auto index = static_cast<std::uint32_t>(dimension);
        equal(query(index, VhdlShapedAttribute::left), *left);
        equal(query(index, VhdlShapedAttribute::right), *right);
        equal(query(index, VhdlShapedAttribute::ascending),
            load_integer(*descending ? 0 : 1, 1U,
                frontend::ValueDomain::Boolean));
    }
    if (satisfied) {
        process_.operations.emplace_back(Assert {
            *satisfied,
            "VHDL access value designates an object that does not satisfy "
            "its access subtype (IEEE 1076-2008 5.4.1, 5.3.2.2)",
            AssertionSeverity::failure,
            runtime_source_location(span),
            runtime::simir::RunTimeCheck::value_range,
        });
    }
    const auto end = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations[branch] = Branch {
        live, check_arm, end, UnknownBranchPolicy::when_false };
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_designated_subtype(
    const semantic::vhdl::SubtypeIndication& access_subtype) const
{
    const auto* type = hir_vhdl_access_type_definition(access_subtype);
    return type != nullptr ? hir_vhdl_access_shape_subtype(*type)
                           : std::nullopt;
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_access_shape_subtype(
    const semantic::vhdl::TypeDefinition& type) const
{
    // The heap fixes an open designated array's shape from its allocators
    // (IEEE 1076-2008 5.4.2); a STRING object keeps its own length.
    if (const auto heap = hir_vhdl_access_heaps_.find(type.id.value());
        heap != hir_vhdl_access_heaps_.end()
        && heap->second.designated_subtype.domain
            != semantic::vhdl::ValueDomain::string) {
        return heap->second.designated_subtype;
    }
    return type.designated_subtype
        ? hir_effective_vhdl_subtype(*type.designated_subtype)
        : std::nullopt;
}

bool Lowerer::is_hir_vhdl_access_expression(
    const semantic::ExpressionId expression_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return false;
    }
    const auto& source = *expression->vhdl;
    if (source.kind == semantic::vhdl::ExpressionKind::call) {
        return source.marker == support::ExpressionMarker::vhdl_null
            || source.marker == support::ExpressionMarker::vhdl_new
            || source.marker == support::ExpressionMarker::vhdl_new_qualified
            || source.marker == support::ExpressionMarker::vhdl_dereference;
    }
    if (source.kind != semantic::vhdl::ExpressionKind::binary
        || source.operands.size() != 2U
        || !hir_vhdl_access_equality(source)) {
        return false;
    }
    return std::ranges::any_of(
        source.operands, [&](const semantic::ExpressionId operand_id) {
            const auto operand = specialized_hir_unit_->find_expression(
                operand_id);
            if (operand && operand->vhdl != nullptr
                && operand->vhdl->kind
                    == semantic::vhdl::ExpressionKind::call
                && operand->vhdl->marker
                    == support::ExpressionMarker::vhdl_null) {
                return true;
            }
            const auto subtype = hir_vhdl_expression_subtype(operand_id);
            return subtype
                && hir_vhdl_named_type(
                    *specialized_hir_unit_, *subtype,
                    semantic::vhdl::TypeForm::access)
                    != nullptr;
        });
}

// Whether `source` is the predefined "=" or "/=" of STD.TEXTIO.LINE whose
// operands both have access values (IEEE 1076-2008 9.2.3, 16.4): two LINE
// values are equal when they designate the same object or are both null,
// never when their designated strings are equal. An operand has an access
// value when it is null, a LINE view, an allocator or a call (decided before
// either is evaluated); a LINE no view holds (a VHDL-93 shared variable,
// held as its string) has none.
bool Lowerer::hir_vhdl_line_access_equality(
    const semantic::vhdl::Expression& source) const
{
    if (source.kind != semantic::vhdl::ExpressionKind::binary
        || source.operands.size() != 2U
        || !hir_vhdl_access_equality(source)) {
        return false;
    }
    const auto null_literal = [&](const semantic::ExpressionId id) {
        const auto operand = specialized_hir_unit_->find_expression(id);
        return operand && operand->vhdl != nullptr
            && operand->vhdl->marker == support::ExpressionMarker::vhdl_null;
    };
    const auto textio_line = [&](const semantic::ExpressionId id) {
        const auto subtype = hir_vhdl_expression_subtype(id);
        return subtype
            && compiler_owned_textio_line_type(*specialized_hir_unit_,
                *subtype, hir_process_scope_,
                hir_vhdl_named_type(*specialized_hir_unit_, *subtype,
                    semantic::vhdl::TypeForm::access));
    };
    const auto has_access_value = [&](const semantic::ExpressionId id) {
        if (null_literal(id)) {
            return true;
        }
        const auto operand = specialized_hir_unit_->find_expression(id);
        if (!operand || operand->vhdl == nullptr) {
            return false;
        }
        if (operand->vhdl->kind == semantic::vhdl::ExpressionKind::name
            && !hir_vhdl_function_name(id)) {
            const auto* line = hir_vhdl_line_bounds(id);
            return line != nullptr && line->handle.has_value();
        }
        return operand->vhdl->kind == semantic::vhdl::ExpressionKind::call;
    };
    return (textio_line(source.operands[0]) || textio_line(source.operands[1]))
        && has_access_value(source.operands[0])
        && has_access_value(source.operands[1]);
}

void Lowerer::load_hir_vhdl_shared_access_heaps()
{
    if (specialized_hir_unit_ == nullptr) {
        return;
    }
    const auto consider = [&](const semantic::vhdl::Declaration& declaration) {
        if (declaration.form != semantic::vhdl::DeclarationForm::variable
            || !declaration.shared || !declaration.subtype) {
            return;
        }
        const auto* type = hir_vhdl_named_type(*specialized_hir_unit_,
            *declaration.subtype, semantic::vhdl::TypeForm::access);
        // A TEXTIO LINE is held as a string, not through a heap.
        if (type == nullptr
            || compiler_owned_textio_line_type(*specialized_hir_unit_,
                *declaration.subtype, declaration.scope, type)) {
            return;
        }
        if (const auto found = hir_vhdl_access_heaps_.find(type->id.value());
            found != hir_vhdl_access_heaps_.end()
            && found->second.shared_objects) {
            return;
        }
        const auto binding = hir_runtime_binding(
            declaration.id, hir_process_scope_, false);
        if (!binding || !binding->signal
            || hir_signal_info_id(*binding->signal) >= design_.signal_info_.size()) {
            return;
        }
        auto* heap = hir_vhdl_access_heap(
            *type, hir_source_span(declaration.source));
        if (heap == nullptr) {
            return;
        }
        // One heap per access type and declaring instance or package: the
        // occurrence owning the shared variable (gate BE H5).
        const auto owner_occurrence = ElaboratedDesign::owner_of(
            design_.signal_owners_, *hir_identity_signal(binding->signal, "owner"));
        if (!owner_occurrence) {
            throw std::logic_error {
                "a VHDL shared variable has no owning occurrence"
            };
        }
        const auto& owner = design_.occurrences_.at(*owner_occurrence).path;
        const auto storage = [&](const ContainerRegisterId value,
                                 const std::string_view part) {
            const auto key = std::tuple { owner_occurrence->value(),
                type->id.value(), part == "handles" };
            if (const auto found = design_.vhdl_shared_heap_storage_.find(key);
                found != design_.vhdl_shared_heap_storage_.end()) {
                return found->second;
            }
            // Made once per owner and type (vhdl_shared_heap_storage_).
            const CachedDesignObjectScope made_once { *this };
            const auto name = hir_vhdl_heap_storage_name(
                owner, type->id.value(), part == "handles");
            const auto& container_type = process_.container_register_types
                [static_cast<std::size_t>(value)];
            const auto object = make_hir_design_container(
                HirMadeContainer { HirMadeContainer::heap, true, type->id.value(),
                    part == "handles" ? 1U : 0U, owner_occurrence->value() },
                name, container_type, hir_source_span(declaration.source),
                owner_occurrence);
            design_.vhdl_shared_heap_storage_.emplace(key, object);
            return object;
        };
        heap->shared_objects = storage(heap->objects, "objects");
        heap->shared_handles = storage(heap->issued_handles, "handles");
        process_.operations.emplace_back(ReadContainerObject {
            heap->objects, ContainerRef::direct(*heap->shared_objects) });
        process_.operations.emplace_back(ReadContainerObject {
            heap->issued_handles, ContainerRef::direct(*heap->shared_handles) });
    };
    for (const auto& declaration :
        specialized_hir_unit_->vhdl_declarations()) {
        consider(declaration);
    }
    auto& index = vhdl_lowering_index();
    const auto& declarations = index.hir->declarations();
    if (!index.shared_variables) {
        auto& shared = index.shared_variables.emplace();
        for (std::size_t position = 0U; position < declarations.size();
             ++position) {
            const auto& declaration = declarations[position];
            if (declaration.form == semantic::vhdl::DeclarationForm::variable
                && declaration.shared && declaration.subtype) {
                shared.push_back(position);
            }
        }
    }
    for (const auto position : *index.shared_variables) {
        consider(declarations[position]);
    }
}

std::vector<std::pair<const semantic::vhdl::TypeDefinition*,
    frontend::SourceSpan>>
Lowerer::hir_vhdl_protected_heap_types(
    const std::span<const HirVhdlProtectedMember> members)
{
    if (members.empty() || specialized_hir_unit_ == nullptr) {
        return { };
    }
    // The access types the private variables reach: an access type's
    // designated subtype, an array's element subtype and a record's element
    // subtypes are followed; a private protected object and a protected
    // pool keep their own state.
    std::vector<std::pair<const semantic::vhdl::TypeDefinition*,
        frontend::SourceSpan>>
        types;
    std::unordered_set<std::uint32_t> seen;
    const auto walk = [&](const auto& self,
                          const semantic::vhdl::SubtypeIndication& subtype,
                          const frontend::SourceSpan& span,
                          const std::size_t depth) -> void {
        if (depth > 64U) {
            return;
        }
        if (const auto* access = hir_vhdl_named_type(*specialized_hir_unit_,
                subtype, semantic::vhdl::TypeForm::access)) {
            if (compiler_owned_textio_line_type(
                    *specialized_hir_unit_, subtype, { }, access)
                || hir_vhdl_designated_protected_type(*access) != nullptr
                || !seen.insert(access->id.value()).second) {
                return;
            }
            types.emplace_back(access, span);
            if (access->designated_subtype) {
                self(self, *access->designated_subtype, span, depth + 1U);
            }
            return;
        }
        if (const auto* array = hir_vhdl_named_type(*specialized_hir_unit_,
                subtype, semantic::vhdl::TypeForm::array)) {
            if (array->element_subtype) {
                self(self, *array->element_subtype, span, depth + 1U);
            }
            return;
        }
        if (const auto* record = hir_vhdl_named_type(*specialized_hir_unit_,
                subtype, semantic::vhdl::TypeForm::record)) {
            for (const auto& element : record->record_elements) {
                self(self, element.subtype, span, depth + 1U);
            }
        }
    };
    for (const auto& member : members.subspan(1U)) {
        const auto found
            = specialized_hir_unit_->find_declaration(member.declaration);
        const auto* declaration = found ? found->vhdl : nullptr;
        if (declaration == nullptr
            || declaration->form != semantic::vhdl::DeclarationForm::variable
            || !declaration->subtype
            || hir_vhdl_subtype_protected_type(*declaration->subtype)) {
            continue;
        }
        walk(walk, *declaration->subtype, hir_source_span(declaration->source),
            0U);
    }
    return types;
}

ContainerObjectId Lowerer::hir_vhdl_protected_heap_storage(
    const ContainerObjectId anchor, const std::uint32_t type,
    const bool handles, const ContainerType& container_type,
    const frontend::SourceSpan& span)
{
    if (const auto found
        = find_hir_vhdl_protected_heap_storage(anchor, type, handles)) {
        return *found;
    }
    const auto owner_occurrence
        = ElaboratedDesign::owner_of(design_.container_owners_, anchor);
    const auto owner_key = owner_occurrence
        ? owner_occurrence->value()
        : std::numeric_limits<std::uint32_t>::max();
    const auto owner_name = owner_occurrence
        ? design_.occurrences_.at(*owner_occurrence).path
        : std::string { "@vhdl-protected-pool" };
    const auto key = std::tuple { owner_key, type, handles };
    const auto name = hir_vhdl_heap_storage_name(owner_name, type, handles);
    // Made once per owner and type (vhdl_shared_heap_storage_).
    const CachedDesignObjectScope made_once { *this };
    const auto object = make_hir_design_container(
        HirMadeContainer { HirMadeContainer::heap, true, type, handles ? 1U : 0U,
            owner_key },
        name, container_type, span, owner_occurrence);
    design_.vhdl_shared_heap_storage_.emplace(key, object);
    return object;
}

std::optional<ContainerObjectId>
Lowerer::find_hir_vhdl_protected_heap_storage(const ContainerObjectId anchor,
    const std::uint32_t type, const bool handles) const
{
    const auto owner_occurrence
        = ElaboratedDesign::owner_of(design_.container_owners_, anchor);
    const auto owner_key = owner_occurrence
        ? owner_occurrence->value()
        : std::numeric_limits<std::uint32_t>::max();
    const auto found = design_.vhdl_shared_heap_storage_.find(
        std::tuple { owner_key, type, handles });
    if (found == design_.vhdl_shared_heap_storage_.end()) {
        return std::nullopt;
    }
    return found->second;
}

void Lowerer::load_hir_vhdl_protected_heaps(
    const std::span<const HirVhdlProtectedMember> members)
{
    const auto types = hir_vhdl_protected_heap_types(members);
    if (types.empty()) {
        return;
    }
    const auto anchor = members.front().storage;
    // Each frame loads once (hir_vhdl_protected_heaps_ is the frame's).
    for (const auto& [type, span] : types) {
        // A heap this method never uses may have a designated subtype no
        // access operation supports: it is then left to the operation
        // that uses it, which reports it.
        const auto reported = diagnostics_.size();
        auto* heap = hir_vhdl_access_heap(*type, span);
        if (heap == nullptr) {
            diagnostics_.erase(
                diagnostics_.begin()
                    + static_cast<std::ptrdiff_t>(reported),
                diagnostics_.end());
            continue;
        }
        const auto storage = [&](const ContainerRegisterId value,
                                 const bool handles) {
            return hir_vhdl_protected_heap_storage(anchor, type->id.value(),
                handles,
                process_.container_register_types
                    [static_cast<std::size_t>(value)],
                span);
        };
        // A heap shared variables hold is already the design's.
        const auto objects = heap->shared_objects
            ? *heap->shared_objects
            : storage(heap->objects, false);
        const auto handles = heap->shared_handles
            ? *heap->shared_handles
            : storage(heap->issued_handles, true);
        process_.operations.emplace_back(
            ReadContainerObject { heap->objects, ContainerRef::direct(objects) });
        process_.operations.emplace_back(
            ReadContainerObject { heap->issued_handles, ContainerRef::direct(handles) });
        hir_vhdl_protected_heaps_.push_back(
            { type->id.value(), objects, handles });
    }
}

void Lowerer::flush_hir_vhdl_protected_heaps()
{
    for (const auto& synced : hir_vhdl_protected_heaps_) {
        const auto found = hir_vhdl_access_heaps_.find(synced.type);
        if (found == hir_vhdl_access_heaps_.end()) {
            continue;
        }
        process_.operations.emplace_back(WriteContainerObject {
            ContainerRef::direct(synced.objects), found->second.objects, std::nullopt, false });
        process_.operations.emplace_back(WriteContainerObject {
            ContainerRef::direct(synced.handles), found->second.issued_handles, std::nullopt,
            false });
    }
}

void Lowerer::reload_hir_vhdl_protected_heaps(
    const std::span<const std::uint32_t> returned)
{
    for (const auto& synced : hir_vhdl_protected_heaps_) {
        // A heap the invoked program took and gave back holds what it
        // allocated (SubprogramRecord::caller_heaps); the storage has the
        // copy written before the call.
        if (std::ranges::find(returned, synced.type) != returned.end()) {
            continue;
        }
        const auto found = hir_vhdl_access_heaps_.find(synced.type);
        if (found == hir_vhdl_access_heaps_.end()) {
            continue;
        }
        process_.operations.emplace_back(ReadContainerObject {
            found->second.objects, ContainerRef::direct(synced.objects) });
        process_.operations.emplace_back(ReadContainerObject {
            found->second.issued_handles, ContainerRef::direct(synced.handles) });
    }
}

bool Lowerer::hir_vhdl_shared_access_heaps_active() const
{
    return std::ranges::any_of(hir_vhdl_access_heaps_,
        [](const auto& entry) { return entry.second.shared_objects.has_value(); });
}

void Lowerer::store_hir_vhdl_shared_access_heaps()
{
    for (const auto& [type, heap] : hir_vhdl_access_heaps_) {
        if (heap.shared_objects && heap.shared_handles) {
            process_.operations.emplace_back(WriteContainerObject {
                ContainerRef::direct(*heap.shared_objects), heap.objects, std::nullopt, false });
            process_.operations.emplace_back(WriteContainerObject {
                ContainerRef::direct(*heap.shared_handles), heap.issued_handles, std::nullopt,
                false });
        }
    }
}

void Lowerer::reload_hir_vhdl_shared_access_heaps()
{
    for (const auto& [type, heap] : hir_vhdl_access_heaps_) {
        if (heap.shared_objects && heap.shared_handles) {
            process_.operations.emplace_back(ReadContainerObject {
                heap.objects, ContainerRef::direct(*heap.shared_objects) });
            process_.operations.emplace_back(ReadContainerObject {
                heap.issued_handles, ContainerRef::direct(*heap.shared_handles) });
        }
    }
}

Lowerer::HirVhdlAccessHeap* Lowerer::hir_vhdl_access_heap(
    const semantic::vhdl::TypeDefinition& type,
    const frontend::SourceSpan& span,
    const semantic::vhdl::SubtypeIndication* const access_subtype,
    const std::optional<semantic::ExpressionId> initializer,
    const std::span<const semantic::vhdl::RangeConstraint>
        allocator_constraints)
{
    if (!type.designated_subtype) {
        report(
            "FSIM-ELAB-VHACCESS-005",
            "a VHDL access operation requires one resolved designated subtype",
            span);
        return nullptr;
    }

    auto designated = hir_effective_vhdl_subtype(
        *type.designated_subtype).value_or(*type.designated_subtype);
    const auto* array = hir_vhdl_array_type(
        *specialized_hir_unit_, designated.type_mark.target);

    const bool string_payload
        = designated.domain == semantic::vhdl::ValueDomain::string;
    if (string_payload && !hir_vhdl_predefined_string_type(designated)) {
        report(
            "FSIM-ELAB-VHACCESS-024",
            "only the predefined VHDL STRING designated subtype has string storage",
            span);
        return nullptr;
    }

    const auto insert_heap = [&](ContainerType objects_type,
                                 std::optional<HirVhdlShapedProfile> shaped)
        -> HirVhdlAccessHeap* {
        const auto maximum = std::min<std::uint64_t>(
            maximum_container_elements(objects_type),
            type.maximum_objects);
        const auto objects = allocate_container_register(objects_type);
        ContainerType ledger_type;
        ledger_type.element_width = 1U;
        ledger_type.two_state = true;
        ledger_type.queue = true;
        ledger_type.maximum_elements = std::min<std::uint64_t>(
            maximum_container_elements(ledger_type),
            std::numeric_limits<std::uint32_t>::max());
        const auto ledger = allocate_container_register(ledger_type);
        const auto [inserted, unused] = hir_vhdl_access_heaps_.emplace(
            type.id.value(), HirVhdlAccessHeap {
                objects, ledger, maximum, designated, std::move(shaped),
                std::nullopt, std::nullopt });
        (void)unused;
        // A dereference of this access type now has the heap's designated
        // subtype (hir_vhdl_expression_subtype, 9.3.7): drop the query
        // results computed without it.
        clear_hir_vhdl_query_caches();
        return &inserted->second;
    };
    // Objects of an unconstrained array type each keep their own bounds
    // (IEEE 1076-2008 5.4.1, 9.3.7), STRING objects included: the heap
    // holds one shaped value per object. STD.TEXTIO.LINE keeps string
    // storage (hir_vhdl_shaped_heap_profile).
    if (auto profile = hir_vhdl_shaped_heap_profile(type)) {
        if (const auto found = hir_vhdl_access_heaps_.find(
                type.id.value());
            found != hir_vhdl_access_heaps_.end()) {
            return &found->second;
        }
        ContainerType objects_type;
        objects_type.element_kind = ContainerElementKind::Container;
        objects_type.element_types = { profile->type };
        objects_type.associative = true;
        objects_type.index_width = 32U;
        objects_type.two_state_indices = true;
        objects_type.element_nominal_type = designated.type_mark.spelling;
        objects_type.element_builtin_nominal
            = designated.type_mark.builtin_declaration;
        if (!profile->members.empty()) {
            objects_type = profile->heap_type;
        }
        return insert_heap(std::move(objects_type), std::move(profile));
    }

    const auto normalize_range = [&](semantic::vhdl::RangeConstraint range)
        -> std::optional<semantic::vhdl::RangeConstraint> {
        if (range.kind != semantic::vhdl::RangeKind::array_index) {
            return std::nullopt;
        }
        const auto left = hir_range_left(range);
        const auto right = hir_range_right(range);
        const auto direction = range.direction_from_bounds
            ? hir_vhdl_range_direction(range, hir_process_scope_)
            : std::optional { range.descending };
        if (!left || !right || !direction) {
            return std::nullopt;
        }
        range.left = *left;
        range.right = *right;
        range.left_expression.reset();
        range.right_expression.reset();
        range.descending = *direction;
        range.direction_from_bounds = false;
        range.null = *direction ? *left < *right : *left > *right;
        return range;
    };
    const auto index_range = [&](const auto& constraints)
        -> std::optional<semantic::vhdl::RangeConstraint> {
        const auto found = std::ranges::find_if(
            constraints, [](const semantic::vhdl::RangeConstraint& range) {
                return range.kind
                    == semantic::vhdl::RangeKind::array_index;
            });
        return found == constraints.end()
            ? std::nullopt : normalize_range(*found);
    };
    const auto same_range = [](
        const semantic::vhdl::RangeConstraint& left,
        const semantic::vhdl::RangeConstraint& right) {
        return left.left == right.left && left.right == right.right
            && left.descending == right.descending
            && left.null == right.null;
    };

    // A fixed multidimensional array has one packed storage value only when
    // every declared dimension and its scalar leaf produce a complete layout.
    // Keep open/ragged array-of-array allocation on the existing rejection
    // path; it needs per-object recursive shape metadata.
    std::vector<semantic::vhdl::RangeConstraint>
        fixed_multidimensional_ranges;
    std::optional<std::uint64_t> fixed_multidimensional_element_count;
    if (array != nullptr && array->array_dimensions.size() > 1U) {
        const auto element = array->element_subtype
            ? hir_effective_vhdl_subtype(*array->element_subtype)
            : std::nullopt;
        const auto element_width = element
            ? vhdl_subtype_width(*element)
            : std::nullopt;
        const auto* nested_array = element
                && element->type_mark.target.valid()
            ? hir_vhdl_array_type(
                  *specialized_hir_unit_, element->type_mark.target)
            : nullptr;
        auto index_constraints = std::vector<
            semantic::vhdl::RangeConstraint> { };
        for (const auto& constraint : designated.constraints) {
            if (constraint.kind
                == semantic::vhdl::RangeKind::array_index) {
                index_constraints.push_back(constraint);
            }
        }
        bool fixed_shape = array->element_subtype.has_value()
            && element.has_value() && nested_array == nullptr && element_width
            && *element_width != 0U
            && element->domain != semantic::vhdl::ValueDomain::unknown
            && element->domain != semantic::vhdl::ValueDomain::string
            && element->domain != semantic::vhdl::ValueDomain::logic9
            && index_constraints.size()
                <= array->array_dimensions.size();
        std::uint64_t element_count { 1U };
        if (fixed_shape) {
            fixed_multidimensional_ranges.reserve(
                array->array_dimensions.size());
            for (std::size_t dimension { };
                 dimension < array->array_dimensions.size(); ++dimension) {
                const auto& array_dimension
                    = array->array_dimensions[dimension];
                if (array_dimension.unconstrained) {
                    fixed_shape = false;
                    break;
                }
                const auto* source_range
                    = dimension < index_constraints.size()
                    ? &index_constraints[dimension]
                    : array_dimension.constraint
                    ? &*array_dimension.constraint
                    : nullptr;
                const auto range = source_range != nullptr
                    ? normalize_range(*source_range)
                    : std::nullopt;
                if (!range || !range->left || !range->right
                    || range->null) {
                    fixed_shape = false;
                    break;
                }
                const auto distance = index_distance(
                    *range->left, *range->right);
                if (distance
                        == std::numeric_limits<std::uint64_t>::max()
                    || distance + 1U == 0U
                    || element_count
                        > std::numeric_limits<std::uint64_t>::max()
                            / (distance + 1U)) {
                    fixed_shape = false;
                    break;
                }
                element_count *= distance + 1U;
                fixed_multidimensional_ranges.push_back(*range);
            }
        }
        const auto designated_width = vhdl_subtype_width(designated);
        if (fixed_shape && designated_width
            && element_count
                <= std::numeric_limits<std::uint64_t>::max()
                    / *element_width
            && element_count * *element_width == *designated_width) {
            fixed_multidimensional_element_count = element_count;
        } else {
            fixed_multidimensional_ranges.clear();
            report(
                "FSIM-ELAB-VHACCESS-024",
                "a multidimensional VHDL access object requires one fully constrained packed layout",
                span);
            return nullptr;
        }
    }

    std::vector<semantic::vhdl::RangeConstraint>
        normalized_allocator_ranges;
    normalized_allocator_ranges.reserve(allocator_constraints.size());
    for (const auto& allocator_range : allocator_constraints) {
        const auto normalized = normalize_range(allocator_range);
        // A STRING object keeps its own length, so its allocator's range
        // may be evaluated when the allocator is (9.3.7).
        if (!normalized && string_payload) {
            continue;
        }
        if (!normalized) {
            report(
                "FSIM-ELAB-VHACCESS-006",
                "an explicit VHDL allocator range requires static array-index bounds",
                span);
            return nullptr;
        }
        normalized_allocator_ranges.push_back(*normalized);
    }

    const auto access_context = access_subtype != nullptr
        ? hir_effective_vhdl_subtype(*access_subtype)
        : std::nullopt;
    const semantic::vhdl::TypeDefinition* contextual_access_type
        = access_context
        ? hir_vhdl_named_type(
              *specialized_hir_unit_, *access_context,
              semantic::vhdl::TypeForm::access)
        : nullptr;
    if (access_context != std::nullopt
        && (contextual_access_type == nullptr
            || contextual_access_type->id != type.id)) {
        report(
            "FSIM-ELAB-VHACCESS-023",
            "the allocator's access subtype does not identify its resolved access type",
            span);
        return nullptr;
    }

    auto declared_range = index_range(designated.constraints);
    auto context_range = access_context
        ? index_range(access_context->constraints)
        : std::nullopt;
    if (!declared_range && array != nullptr
        && !array->array_dimensions.empty()
        && array->array_dimensions.front().constraint) {
        declared_range = normalize_range(
            *array->array_dimensions.front().constraint);
    }
    if (declared_range && context_range
        && !same_range(*declared_range, *context_range)) {
        report(
            "FSIM-ELAB-VHACCESS-023",
            "a single access type cannot use multiple fixed designated-object shapes in this representation",
            span);
        return nullptr;
    }
    auto object_range = declared_range ? declared_range : context_range;
    if (!fixed_multidimensional_ranges.empty() && !object_range) {
        object_range = fixed_multidimensional_ranges.front();
    }
    if (!normalized_allocator_ranges.empty()) {
        // Every array type of STD.STANDARD is one-dimensional (16.3).
        const bool predefined_array
            = !designated.type_mark.target.valid()
            && semantic::vhdl::is_standard_array_builtin(
                designated.builtin_type);
        const bool one_dimensional_array = predefined_array
            || string_payload
            || (array != nullptr && array->array_dimensions.size() == 1U);
        if (!one_dimensional_array
            || normalized_allocator_ranges.size() != 1U) {
            report(
                "FSIM-ELAB-VHACCESS-006",
                "explicit allocator bounds require one index range of a one-dimensional array",
                span);
            return nullptr;
        }
        const auto& allocator_range = normalized_allocator_ranges.front();
        const auto integer_index_base
            = frontend::vhdl_predefined_integer_range(
                vhdl_integer_standard(), "integer");
        const auto natural_index_subtype
            = frontend::vhdl_predefined_integer_range(
                vhdl_integer_standard(), "natural");
        const bool endpoints_in_integer_base
            = allocator_range.left && allocator_range.right
            && integer_index_base.contains(*allocator_range.left)
            && integer_index_base.contains(*allocator_range.right);
        const bool endpoints_in_natural
            = allocator_range.left && allocator_range.right
            && natural_index_subtype.contains(*allocator_range.left)
            && natural_index_subtype.contains(*allocator_range.right);
        const auto positive_index_subtype
            = frontend::vhdl_predefined_integer_range(
                vhdl_integer_standard(), "positive");
        const bool endpoints_in_positive
            = allocator_range.left && allocator_range.right
            && positive_index_subtype.contains(*allocator_range.left)
            && positive_index_subtype.contains(*allocator_range.right);
        // STRING is indexed by POSITIVE, the other array types of
        // STD.STANDARD by NATURAL (16.3).
        const bool positive_index = string_payload
            || (predefined_array
                && designated.builtin_type
                    == semantic::vhdl::BuiltinTypeIdentity::
                        std_standard_string);
        if ((predefined_array || string_payload)
            && (!endpoints_in_integer_base
                || (!allocator_range.null
                    && !(positive_index ? endpoints_in_positive
                                        : endpoints_in_natural)))) {
            report(
                "FSIM-ELAB-VHACCESS-023",
                "the allocator bounds are outside the predefined index subtype of the array type",
                span);
            return nullptr;
        }
        if (object_range && !same_range(*object_range, allocator_range)) {
            report(
                "FSIM-ELAB-VHACCESS-023",
                "explicit VHDL allocator bounds do not match the designated subtype",
                span);
            return nullptr;
        }
        object_range = allocator_range;
    }

    const bool open_array = designated.unconstrained
        || (array != nullptr
            && !array->array_dimensions.empty()
            && array->array_dimensions.front().unconstrained);
    std::optional<std::size_t> initializer_width;
    std::optional<semantic::vhdl::RangeConstraint> value_range;
    if (initializer) {
        const auto source = specialized_hir_unit_->find_expression(*initializer);
        initializer_width = hir_expression_width(
            *initializer, hir_process_scope_, &designated);
        // The value of `new T'(v)` with an unconstrained T has its own
        // bounds (9.3.5, 9.3.7), also when the designated subtype is
        // constrained: they must then be the designated ones (5.4.1,
        // 5.3.2.2; checked below). A constrained T converted v to T's
        // bounds (the allocator's constraint).
        if (normalized_allocator_ranges.empty() && source
            && source->vhdl != nullptr) {
            auto inference_expression = *initializer;
            auto inference_source = source;
            // The allocator operand is a qualified expression such as
            // BIT_VECTOR'("1111"). Its positional value supplies bounds
            // using the designated array's index subtype; do not ask the
            // constant folder to erase that aggregate/value shape first.
            for (;;) {
                if (!inference_source || inference_source->vhdl == nullptr
                    || inference_source->vhdl->kind
                        != semantic::vhdl::ExpressionKind::call
                    || inference_source->vhdl->marker
                        != support::ExpressionMarker::vhdl_qualified
                    || inference_source->vhdl->operands.size() != 1U) {
                    break;
                }
                const auto qualified_subtype
                    = hir_vhdl_expression_subtype(inference_expression);
                const auto* qualified_array = qualified_subtype
                    ? hir_vhdl_named_type(
                          *specialized_hir_unit_, *qualified_subtype,
                          semantic::vhdl::TypeForm::array)
                    : nullptr;
                const auto* designated_array = hir_vhdl_named_type(
                    *specialized_hir_unit_, designated,
                    semantic::vhdl::TypeForm::array);
                if (qualified_array == nullptr
                    || designated_array == nullptr
                    || qualified_array->id != designated_array->id) {
                    break;
                }
                inference_expression
                    = inference_source->vhdl->operands.front();
                inference_source = specialized_hir_unit_->find_expression(
                    inference_expression);
            }
            if (inference_source && inference_source->vhdl != nullptr) {
                // The value's bounds in the unconstrained array type itself
                // (the index subtype's, 5.3.2.2), not in a constrained
                // designated subtype.
                auto inference_subtype = *type.designated_subtype;
                if (array != nullptr) {
                    inference_subtype.type_mark.target = array->id;
                }
                inference_subtype.constraints.clear();
                inference_subtype.unconstrained = true;
                semantic::vhdl::Declaration inferred_value;
                inferred_value.scope = inference_source->vhdl->scope;
                inferred_value.form
                    = semantic::vhdl::DeclarationForm::constant;
                inferred_value.subtype = inference_subtype;
                inferred_value.initializer = inference_expression;
                std::size_t proven_width { };
                if (const auto inferred = hir_vhdl_unconstrained_constant_range(
                        inferred_value,
                        initializer_width.value_or(0U),
                        hir_process_scope_,
                        &proven_width)) {
                    if (proven_width != 0U) {
                        initializer_width = proven_width;
                    }
                    semantic::vhdl::RangeConstraint range;
                    range.kind = semantic::vhdl::RangeKind::array_index;
                    range.left = inferred->left;
                    range.right = inferred->right;
                    range.descending = inferred->descending;
                    range.source = inference_source->vhdl->source;
                    range.null = false;
                    value_range = std::move(range);
                }
            }
        }
    }

    // A STRING value's literal or constant initializer gives its range
    // (9.3.7, 5.3.2.2).
    if (string_payload && !object_range && !value_range && initializer) {
        auto value_id = *initializer;
        for (;;) {
            const auto qualified = specialized_hir_unit_->find_expression(
                value_id);
            if (!qualified || qualified->vhdl == nullptr
                || qualified->vhdl->kind
                    != semantic::vhdl::ExpressionKind::call
                || qualified->vhdl->marker
                    != support::ExpressionMarker::vhdl_qualified
                || qualified->vhdl->operands.size() != 1U) {
                break;
            }
            value_id = qualified->vhdl->operands.front();
        }
        const auto value = specialized_hir_unit_->find_expression(value_id);
        std::optional<HirPackedRange> literal_range;
        if (value && value->vhdl != nullptr
            && value->vhdl->kind
                == semantic::vhdl::ExpressionKind::string_literal
            && value->vhdl->decoded_string) {
            literal_range = hir_vhdl_string_literal_range(
                *value->vhdl->decoded_string);
        } else if (value && value->vhdl != nullptr
            && value->vhdl->kind == semantic::vhdl::ExpressionKind::name) {
            literal_range = hir_vhdl_constant_string_literal_range(value_id);
        }
        if (literal_range) {
            semantic::vhdl::RangeConstraint range;
            range.kind = semantic::vhdl::RangeKind::array_index;
            range.left = literal_range->left;
            range.right = literal_range->right;
            range.descending = literal_range->descending;
            range.null = literal_range->descending
                ? literal_range->left < literal_range->right
                : literal_range->left > literal_range->right;
            value_range = std::move(range);
        }
    }
    if (object_range && value_range
        && !same_range(*object_range, *value_range)) {
        report(
            "FSIM-ELAB-VHACCESS-023",
            "the qualified allocator value does not satisfy the fixed access-subtype bounds",
            span);
        return nullptr;
    }
    if (!object_range && value_range) {
        object_range = value_range;
    }
    // `new T'(a.all)` with `a` of this access type copies an object of the
    // heap's own shape.
    const bool same_heap_initializer = !object_range && initializer && [&] {
        auto value_id = *initializer;
        for (;;) {
            const auto qualified = specialized_hir_unit_->find_expression(
                value_id);
            if (!qualified || qualified->vhdl == nullptr
                || qualified->vhdl->kind
                    != semantic::vhdl::ExpressionKind::call
                || qualified->vhdl->marker
                    != support::ExpressionMarker::vhdl_qualified
                || qualified->vhdl->operands.size() != 1U) {
                break;
            }
            value_id = qualified->vhdl->operands.front();
        }
        const auto value = specialized_hir_unit_->find_expression(value_id);
        if (!value || value->vhdl == nullptr
            || value->vhdl->kind != semantic::vhdl::ExpressionKind::call
            || value->vhdl->marker
                != support::ExpressionMarker::vhdl_dereference
            || value->vhdl->operands.size() != 1U) {
            return false;
        }
        const auto prefix_subtype = hir_vhdl_expression_subtype(
            value->vhdl->operands.front());
        const auto* prefix_type = prefix_subtype
            ? hir_vhdl_access_type_definition(*prefix_subtype)
            : nullptr;
        return prefix_type != nullptr && prefix_type->id == type.id;
    }();
    if (!object_range && (!initializer || same_heap_initializer)) {
        if (const auto found = hir_vhdl_access_heaps_.find(type.id.value());
            found != hir_vhdl_access_heaps_.end()) {
            return &found->second;
        }
    }
    // STRING objects keep their own lengths in string storage.
    if (open_array && !object_range && !string_payload) {
        report(
            "FSIM-ELAB-VHACCESS-006",
            "an unconstrained VHDL access object requires one statically resolved rank-one index range",
            span);
        return nullptr;
    }
    if (object_range) {
        const auto current = index_range(designated.constraints);
        if (current) {
            const auto found = std::ranges::find_if(
                designated.constraints,
                [](const semantic::vhdl::RangeConstraint& range) {
                    return range.kind
                        == semantic::vhdl::RangeKind::array_index;
                });
            *found = *object_range;
        } else {
            designated.constraints.insert(
                designated.constraints.begin(), *object_range);
        }
        designated.unconstrained = false;
    }
    if (!fixed_multidimensional_ranges.empty()) {
        std::size_t dimension { };
        for (auto& constraint : designated.constraints) {
            if (constraint.kind
                != semantic::vhdl::RangeKind::array_index) {
                continue;
            }
            if (dimension >= fixed_multidimensional_ranges.size()) {
                break;
            }
            constraint = fixed_multidimensional_ranges[dimension++];
        }
        while (dimension < fixed_multidimensional_ranges.size()) {
            designated.constraints.push_back(
                fixed_multidimensional_ranges[dimension++]);
        }
        designated.unconstrained = false;
    }

    std::optional<std::size_t> width = vhdl_subtype_width(designated);
    const bool predefined_bit_vector
        = !designated.type_mark.target.valid()
        && designated.builtin_type
            == semantic::vhdl::BuiltinTypeIdentity::
                std_standard_bit_vector;
    // An open one-dimensional array object is as wide as its range's
    // elements (5.3.2.2).
    std::optional<std::size_t> open_element_width;
    if (predefined_bit_vector) {
        open_element_width = 1U;
    } else if (!string_payload && open_array && array != nullptr
        && array->array_dimensions.size() == 1U && array->element_subtype) {
        const auto element = hir_effective_vhdl_subtype(
            *array->element_subtype);
        open_element_width = element ? vhdl_subtype_width(*element)
                                     : std::nullopt;
    }
    if (open_element_width && *open_element_width != 0U && open_array
        && object_range && object_range->left && object_range->right) {
        const auto distance = index_distance(
            *object_range->left, *object_range->right);
        if (!object_range->null
            && distance == std::numeric_limits<std::uint64_t>::max()) {
            report(
                "FSIM-ELAB-VHACCESS-006",
                "the VHDL BIT_VECTOR access-object length exceeds the supported bound",
                span);
            return nullptr;
        }
        const auto extent = object_range->null
            ? std::uint64_t { } : distance + 1U;
        if (extent > std::numeric_limits<std::uint32_t>::max()) {
            report(
                "FSIM-ELAB-VHACCESS-006",
                "the VHDL BIT_VECTOR access-object length exceeds the supported bound",
                span);
            return nullptr;
        }
        if (extent > std::numeric_limits<std::uint32_t>::max()
                / *open_element_width) {
            report(
                "FSIM-ELAB-VHACCESS-006",
                "the VHDL access-object width exceeds the supported bound",
                span);
            return nullptr;
        }
        width = static_cast<std::size_t>(extent) * *open_element_width;
        designated.executable_width = *width;
    }
    if (!string_payload && (open_array || !width) && initializer_width) {
        width = initializer_width;
        designated.executable_width = *width;
    }
    if (!string_payload && (!width || *width == 0U
        || *width > std::numeric_limits<std::uint32_t>::max())) {
        report(
            "FSIM-ELAB-VHACCESS-006",
            "a bounded VHDL allocator requires a concrete nonempty packed designated subtype",
            span);
        return nullptr;
    }

    if (object_range && !object_range->null && !string_payload
        && array != nullptr && array->element_subtype) {
        const auto element = hir_effective_vhdl_subtype(
            *array->element_subtype);
        const auto element_width = element
            ? vhdl_subtype_width(*element)
            : std::nullopt;
        const auto distance = index_distance(
            *object_range->left, *object_range->right);
        if (distance == std::numeric_limits<std::uint64_t>::max()) {
            report(
                "FSIM-ELAB-VHACCESS-023",
                "the fixed VHDL access-object bounds exceed the supported extent",
                span);
            return nullptr;
        }
        const auto count = fixed_multidimensional_element_count
            ? *fixed_multidimensional_element_count
            : distance + 1U;
        if (element_width && *element_width != 0U
            && count <= std::numeric_limits<std::size_t>::max()
                    / *element_width
            && count * *element_width != *width) {
            report(
                "FSIM-ELAB-VHACCESS-023",
                "the fixed VHDL access-object bounds do not match its packed width",
                span);
            return nullptr;
        }
    }

    if (const auto found = hir_vhdl_access_heaps_.find(type.id.value());
        found != hir_vhdl_access_heaps_.end()) {
        const auto existing_range = index_range(
            found->second.designated_subtype.constraints);
        if (!string_payload && object_range && existing_range
            && !same_range(*object_range, *existing_range)) {
            report(
                "FSIM-ELAB-VHACCESS-023",
                "this access type is already represented with different fixed bounds",
                span);
            return nullptr;
        }
        if (!fixed_multidimensional_ranges.empty()) {
            std::vector<semantic::vhdl::RangeConstraint>
                existing_multidimensional_ranges;
            for (const auto& constraint :
                found->second.designated_subtype.constraints) {
                if (constraint.kind
                    != semantic::vhdl::RangeKind::array_index) {
                    continue;
                }
                const auto normalized = normalize_range(constraint);
                if (!normalized) {
                    existing_multidimensional_ranges.clear();
                    break;
                }
                existing_multidimensional_ranges.push_back(*normalized);
            }
            bool same_multidimensional_shape
                = existing_multidimensional_ranges.size()
                == fixed_multidimensional_ranges.size();
            for (std::size_t dimension { };
                 same_multidimensional_shape
                     && dimension < fixed_multidimensional_ranges.size();
                 ++dimension) {
                same_multidimensional_shape = same_range(
                    existing_multidimensional_ranges[dimension],
                    fixed_multidimensional_ranges[dimension]);
            }
            if (!same_multidimensional_shape) {
                report(
                    "FSIM-ELAB-VHACCESS-023",
                    "this access type is already represented with different multidimensional bounds",
                    span);
                return nullptr;
            }
        }
        const auto existing_width
            = vhdl_subtype_width(found->second.designated_subtype);
        if (!string_payload && width && existing_width
            && *width != *existing_width) {
            report(
                "FSIM-ELAB-VHACCESS-023",
                "this access type is already represented with a different packed width",
                span);
            return nullptr;
        }
        return &found->second;
    }

    ContainerType objects_type;
    objects_type.element_kind = string_payload
        ? ContainerElementKind::String : ContainerElementKind::Packed;
    objects_type.element_width = string_payload
        ? 1U : static_cast<std::uint32_t>(*width);
    objects_type.two_state = string_payload
        || is_two_state_domain(vhdl_value_domain(designated.domain));
    // An object with std_ulogic subelements keeps their nine values
    // (IEEE 1076-2019 16.7); a new object's default value gives each its
    // 'LEFT (9.3.7, 6.4.2.3).
    objects_type.logic9_elements = !string_payload
        && designated.domain == semantic::vhdl::ValueDomain::logic9;
    objects_type.signed_elements = designated.signed_value;
    objects_type.associative = true;
    objects_type.index_width = 32U;
    objects_type.two_state_indices = true;
    objects_type.element_nominal_type = designated.type_mark.spelling;
    objects_type.element_builtin_nominal
        = designated.type_mark.builtin_declaration;
    return insert_heap(std::move(objects_type), std::nullopt);
}

std::optional<PackedLogic4> Lowerer::hir_vhdl_logic9_default_value(
    const semantic::vhdl::SubtypeIndication& declared, const std::size_t width,
    const std::size_t depth) const
{
    if (specialized_hir_unit_ == nullptr || width == 0U || depth > 64U) {
        return std::nullopt;
    }
    const auto effective = hir_effective_vhdl_subtype(declared);
    const auto& subtype = effective ? *effective : declared;
    // A subelement of another kind keeps its own default (6.4.2.3), held
    // as nine values ('0' and '1').
    if (subtype.domain != semantic::vhdl::ValueDomain::logic9) {
        const auto value = hir_vhdl_default_value(declared, width, 0U, true);
        return value && value->width() == width
            ? std::optional { value->promoted_to_logic9() }
            : std::nullopt;
    }
    // The type definition at the end of the subtype chain.
    const semantic::vhdl::TypeDefinition* definition = nullptr;
    std::unordered_set<std::uint32_t> visiting;
    for (auto type_id = subtype.type_mark.target;
         type_id.valid() && visiting.insert(type_id.value()).second;) {
        const auto type = specialized_hir_unit_->find_type(type_id);
        if (!type || type->vhdl == nullptr) {
            break;
        }
        definition = type->vhdl;
        if (definition->form != semantic::vhdl::TypeForm::subtype
            && definition->form != semantic::vhdl::TypeForm::alias) {
            break;
        }
        type_id = definition->base.type_mark.target;
    }
    if (definition != nullptr
        && definition->form == semantic::vhdl::TypeForm::record) {
        // The first element in the most significant bits.
        PackedLogic4 result { width, Logic4::x };
        result.fill(runtime::Logic9::u);
        auto offset = width;
        for (const auto& element : definition->record_elements) {
            const auto element_subtype
                = semantic::vhdl::constrained_element_subtype(subtype, element);
            const auto resolved = hir_effective_vhdl_subtype(element_subtype);
            const auto element_width = vhdl_subtype_width(
                resolved ? *resolved : element_subtype);
            if (!element_width || *element_width > offset) {
                return std::nullopt;
            }
            offset -= *element_width;
            if (*element_width == 0U) {
                continue;
            }
            const auto value = support::with_stack([&] {
                return hir_vhdl_logic9_default_value(
                    element_subtype, *element_width, depth + 1U);
            });
            if (!value || value->width() != *element_width) {
                return std::nullopt;
            }
            result.insert_bits(*value, offset);
        }
        return offset == 0U ? std::optional { result } : std::nullopt;
    }
    if (definition != nullptr
        && definition->form == semantic::vhdl::TypeForm::array
        && definition->element_subtype) {
        const auto element_subtype = semantic::vhdl::constrained_element_subtype(
            subtype, "", *definition->element_subtype);
        const auto resolved = hir_effective_vhdl_subtype(element_subtype);
        const auto element_width = vhdl_subtype_width(
            resolved ? *resolved : element_subtype);
        if (!element_width || *element_width == 0U
            || width % *element_width != 0U) {
            return std::nullopt;
        }
        const auto value = support::with_stack([&] {
            return hir_vhdl_logic9_default_value(
                element_subtype, *element_width, depth + 1U);
        });
        if (!value || value->width() != *element_width) {
            return std::nullopt;
        }
        PackedLogic4 result { width, Logic4::x };
        result.fill(runtime::Logic9::u);
        for (std::size_t offset = 0U; offset < width;
             offset += *element_width) {
            result.insert_bits(*value, offset);
        }
        return result;
    }
    // A std_ulogic scalar: its range's left bound (X01 at 'X'), else 'U'.
    if (width == 1U) {
        if (const auto value = hir_vhdl_default_value(declared, 1U, 0U, true);
            value && value->is_logic9()) {
            return value;
        }
    }
    PackedLogic4 unknown { width, Logic4::x };
    unknown.fill(runtime::Logic9::u);
    return unknown;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_access_object(
    const RegisterId handle,
    const semantic::vhdl::SubtypeIndication& access_subtype,
    const frontend::SourceSpan& span)
{
    const auto* type = hir_vhdl_named_type(
        *specialized_hir_unit_, access_subtype,
        semantic::vhdl::TypeForm::access);
    if (type == nullptr || !type->designated_subtype) {
        return std::nullopt;
    }
    auto* heap = hir_vhdl_access_heap(
        *type, span, &access_subtype);
    if (heap == nullptr
        || heap->designated_subtype.domain
            == semantic::vhdl::ValueDomain::string) {
        return std::nullopt;
    }
    const auto width = vhdl_subtype_width(heap->designated_subtype);
    if (!width || *width == 0U) {
        return std::nullopt;
    }
    emit_hir_vhdl_access_live_check(
        *heap, handle, span);
    const auto result = allocate_register(
        *width, vhdl_value_domain(heap->designated_subtype.domain));
    process_.operations.emplace_back(ContainerRead {
        result, heap->objects, handle, false });
    return result;
}

std::optional<StringRegisterId>
Lowerer::lower_hir_vhdl_access_string_object(
    const semantic::ExpressionId dereference_id)
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(dereference_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind
            != semantic::vhdl::ExpressionKind::call
        || expression->vhdl->marker
            != support::ExpressionMarker::vhdl_dereference
        || expression->vhdl->operands.size() != 1U) {
        return std::nullopt;
    }
    return lower_hir_vhdl_access_string_handle(
        expression->vhdl->operands.front(),
        hir_source_span(expression->vhdl->source));
}

std::optional<StringRegisterId>
Lowerer::lower_hir_vhdl_access_string_handle(
    const semantic::ExpressionId prefix, const frontend::SourceSpan& span)
{
    const auto access_subtype = hir_vhdl_expression_subtype(prefix);
    const auto* type = access_subtype
        ? hir_vhdl_access_type_definition(*access_subtype)
        : nullptr;
    const auto designated = type != nullptr && type->designated_subtype
        ? hir_effective_vhdl_subtype(*type->designated_subtype)
        : std::nullopt;
    if (type == nullptr || !designated
        || designated->domain != semantic::vhdl::ValueDomain::string
        || !hir_vhdl_predefined_string_type(*designated)) {
        return std::nullopt;
    }
    auto* heap = hir_vhdl_access_heap(
        *type, span, &*access_subtype);
    // A STRING object of its own bounds (5.3.2.2): its characters.
    if (heap != nullptr && heap->shaped) {
        HirVhdlShapedLocal view;
        view.profile = *heap->shaped;
        view.heap_handle = prefix;
        view.access_type = type;
        const auto bound = bind_hir_vhdl_shaped(view, span);
        if (!bound) {
            return std::nullopt;
        }
        const auto result = allocate_string_register();
        process_.operations.emplace_back(FormatContainerPattern {
            result, bound->local.container });
        return result;
    }
    const auto handle = lower_hir_expression(prefix, 32U);
    if (heap == nullptr || !handle
        || heap->designated_subtype.domain
            != semantic::vhdl::ValueDomain::string) {
        return std::nullopt;
    }
    emit_hir_vhdl_access_live_check(
        *heap, *handle, span);
    const auto result = allocate_string_register();
    process_.operations.emplace_back(ContainerStringRead {
        result, heap->objects, *handle, false, false, false, { } });
    return result;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_access_expression(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width,
    const semantic::vhdl::SubtypeIndication* expected_access_subtype,
    const bool implicit_dereference)
{
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& source = *expression->vhdl;
    const auto span = hir_source_span(source.source);
    const auto access_type = [&](const semantic::ExpressionId value)
        -> const semantic::vhdl::TypeDefinition* {
        const auto subtype = hir_vhdl_expression_subtype(value);
        if (!subtype) {
            return nullptr;
        }
        // STD.TEXTIO.LINE is reached through its access definition.
        const auto* named = hir_vhdl_named_type(*specialized_hir_unit_,
            *subtype, semantic::vhdl::TypeForm::access);
        return named != nullptr ? named
                                : hir_vhdl_access_type_definition(*subtype);
    };
    const auto allocated_type = [&]()
        -> const semantic::vhdl::TypeDefinition* {
        if (source.operands.empty()) {
            return nullptr;
        }
        const auto subtype_expression
            = specialized_hir_unit_->find_expression(
                source.operands.front());
        if (!subtype_expression
            || subtype_expression->vhdl == nullptr
            || subtype_expression->vhdl->marker
                != support::ExpressionMarker::vhdl_subtype) {
            return nullptr;
        }
        // The type of an allocator is the access type typing determined
        // from its context (IEEE 1076-2008 9.3.7, 12.5; Typing::store).
        if (source.type.kind
            == semantic::vhdl::TypeIdentity::Kind::declared) {
            const auto stored = specialized_hir_unit_->find_type(
                source.type.declared);
            if (stored && stored->vhdl != nullptr
                && stored->vhdl->form == semantic::vhdl::TypeForm::access
                && stored->vhdl->designated_subtype) {
                return stored->vhdl;
            }
        }
        // Typing stores it for every allocator it accepts (gate BD2 K3,
        // F-K-V80: the contextual and designated-type searches that stood
        // here are deleted); none is an analysis gap, never a type found by
        // matching designated subtypes.
        if (semantic::lookup_verify_enabled()) {
            std::fprintf(stderr,
                "FSIM_VERIFY_LOOKUP_INDEXES: allocator '%s' has no stored "
                "access type\n",
                source.text.c_str());
            semantic::lookup_mismatch("Lowerer::lower_hir_vhdl_access allocated_type");
        }
        return nullptr;
    };
    if (source.kind == semantic::vhdl::ExpressionKind::binary
        && source.operands.size() == 2U
        && hir_vhdl_access_equality(source)) {
        // `null` takes the other operand's access type (IEEE 1076-2008
        // 9.3.2).
        const auto null_literal = [&](const semantic::ExpressionId id) {
            const auto operand = specialized_hir_unit_->find_expression(id);
            return operand && operand->vhdl != nullptr
                && operand->vhdl->marker
                    == support::ExpressionMarker::vhdl_null;
        };
        const auto textio_line = [&](const semantic::ExpressionId id) {
            const auto subtype = hir_vhdl_expression_subtype(id);
            return subtype
                && compiler_owned_textio_line_type(*specialized_hir_unit_,
                    *subtype, hir_process_scope_,
                    hir_vhdl_named_type(*specialized_hir_unit_, *subtype,
                        semantic::vhdl::TypeForm::access));
        };
        if (hir_vhdl_line_access_equality(source)) {
            const auto lhs = lower_hir_vhdl_line_handle(source.operands[0]);
            const auto rhs = lhs
                ? lower_hir_vhdl_line_handle(source.operands[1])
                : std::nullopt;
            if (!lhs || !rhs) {
                return std::nullopt;
            }
            {
                const auto equal = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::case_equal, equal, *lhs, *rhs });
                if (semantic::vhdl::applied_operator(source).operation
                    == semantic::vhdl::PredefinedOperation::eq) {
                    return equal;
                }
                const auto different = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(UnaryNot { different, equal });
                return different;
            }
        }
        // A LINE no view holds (a shared variable of VHDL-93, held as its
        // string): null is the empty value.
        for (std::size_t side { }; side < 2U; ++side) {
            if (!null_literal(source.operands[1U - side])
                || !textio_line(source.operands[side])) {
                continue;
            }
            const auto line = lower_hir_string_expression(
                source.operands[side]);
            if (!line) {
                return std::nullopt;
            }
            const auto length = allocate_register(
                32U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(StringLength { length, *line });
            const auto zero = load_constant(
                unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
            const auto empty = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::case_equal, empty, length, zero });
            if (semantic::vhdl::applied_operator(source).operation
                == semantic::vhdl::PredefinedOperation::eq) {
                return empty;
            }
            const auto present = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(UnaryNot { present, empty });
            return present;
        }
        const auto* lhs_type = null_literal(source.operands[0])
            ? nullptr : access_type(source.operands[0]);
        const auto* rhs_type = null_literal(source.operands[1])
            ? nullptr : access_type(source.operands[1]);
        const auto* type = lhs_type != nullptr ? lhs_type : rhs_type;
        // A mirror of STD.REFLECTION (2019 16.12): its access type has no
        // declaration, and typing found one type for both operands (12.5).
        const bool mirrors = type == nullptr
            && std::ranges::any_of(source.operands, [&](const semantic::ExpressionId id) {
                   const auto operand = specialized_hir_unit_->find_expression(id);
                   return operand && operand->vhdl != nullptr
                       && operand->vhdl->type.kind
                           == semantic::vhdl::TypeIdentity::Kind::served;
               });
        if ((type == nullptr && !mirrors) || (lhs_type != nullptr && rhs_type != nullptr
                && lhs_type->id != rhs_type->id)) {
            report(
                "FSIM-ELAB-VHACCESS-019",
                "VHDL access equality requires the same nominal access type",
                span);
            return std::nullopt;
        }
        const auto lhs = lower_hir_expression(source.operands[0], 32U);
        const auto rhs = lower_hir_expression(source.operands[1], 32U);
        if (!lhs || !rhs) {
            return std::nullopt;
        }
        const auto equal = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, equal, *lhs, *rhs });
        if (semantic::vhdl::applied_operator(source).operation
            == semantic::vhdl::PredefinedOperation::eq) {
            return equal;
        }
        const auto different = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(UnaryNot { different, equal });
        return different;
    }
    if (source.marker == support::ExpressionMarker::vhdl_null) {
        if (expected_width != 32U) {
            report(
                "FSIM-ELAB-VHACCESS-009",
                "the VHDL access context has an inconsistent handle width",
                span);
            return std::nullopt;
        }
        const auto result = load_constant(
            unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
        return result;
    }
    if (source.marker == support::ExpressionMarker::vhdl_new
        || source.marker == support::ExpressionMarker::vhdl_new_qualified) {
        const auto* type = allocated_type();
        if (type == nullptr || expected_width != 32U) {
            report(
                "FSIM-ELAB-VHACCESS-010",
                "a VHDL allocator requires a resolved access-type context",
                span);
            return std::nullopt;
        }
        if (const auto* designated
            = hir_vhdl_designated_protected_type(*type)) {
            return lower_hir_vhdl_protected_allocator(*designated, span);
        }
        std::vector<semantic::vhdl::RangeConstraint> allocator_constraints;
        const auto allocator_subtype = !source.operands.empty()
            ? specialized_hir_unit_->find_expression(
                  source.operands.front())
            : std::nullopt;
        const auto designated_subtype = type->designated_subtype
            ? hir_effective_vhdl_subtype(*type->designated_subtype)
            : std::nullopt;
        const bool predefined_bit_vector
            = designated_subtype
            && !designated_subtype->type_mark.target.valid()
            && designated_subtype->builtin_type
                == semantic::vhdl::BuiltinTypeIdentity::
                    std_standard_bit_vector;
        // An index constraint of a one-dimensional array allocator
        // (IEEE 1076-2008 9.3.7).
        const auto* allocated_array = designated_subtype
            ? hir_vhdl_named_type(*specialized_hir_unit_,
                  *designated_subtype, semantic::vhdl::TypeForm::array)
            : nullptr;
        // Every array type of STD.STANDARD is one-dimensional (16.3).
        const bool one_dimensional_array = predefined_bit_vector
            || (designated_subtype
                && !designated_subtype->type_mark.target.valid()
                && semantic::vhdl::is_standard_array_builtin(
                    designated_subtype->builtin_type))
            || (designated_subtype
                && designated_subtype->domain
                    == semantic::vhdl::ValueDomain::string)
            || (allocated_array != nullptr
                && allocated_array->array_dimensions.size() == 1U);
        // The element constraint of an array of unconstrained arrays
        // (`new t_slv_array(0 to n-1)(w-1 downto 0)`, 5.3.2.2): its ranges,
        // which a shaped heap of such arrays takes after the index ranges.
        std::vector<semantic::vhdl::RangeConstraint> allocator_element_constraints;
        const auto element_constraint_node = [&](const semantic::ExpressionId id) {
            const auto node = specialized_hir_unit_->find_expression(id);
            return node && node->vhdl != nullptr
                && node->vhdl->marker
                    == support::ExpressionMarker::vhdl_element_constraint;
        };
        if (allocator_subtype && allocator_subtype->vhdl != nullptr) {
            for (const auto operand_id : allocator_subtype->vhdl->operands) {
                if (!element_constraint_node(operand_id)) {
                    continue;
                }
                const auto node = specialized_hir_unit_->find_expression(operand_id);
                for (const auto range_id : node->vhdl->operands) {
                    const auto bound = specialized_hir_unit_->find_expression(range_id);
                    if (!bound || bound->vhdl == nullptr
                        || bound->vhdl->operands.size() != 2U
                        || bound->vhdl->range_direction
                            == semantic::vhdl::WrittenRangeDirection::none) {
                        report("FSIM-ELAB-VHACCESS-006",
                            "an allocator's element constraint requires to/downto ranges",
                            span);
                        return std::nullopt;
                    }
                    semantic::vhdl::RangeConstraint range;
                    range.kind = semantic::vhdl::RangeKind::array_index;
                    range.left_expression = bound->vhdl->operands[0];
                    range.right_expression = bound->vhdl->operands[1];
                    range.descending = bound->vhdl->range_direction
                        == semantic::vhdl::WrittenRangeDirection::downto;
                    range.source = bound->vhdl->source;
                    allocator_element_constraints.push_back(std::move(range));
                }
            }
        }
        if (one_dimensional_array && allocator_subtype
            && allocator_subtype->vhdl != nullptr) {
            for (const auto bound_id : allocator_subtype->vhdl->operands) {
                if (element_constraint_node(bound_id)) {
                    continue;
                }
                const auto bound = specialized_hir_unit_->find_expression(
                    bound_id);
                // A range attribute (`x'range`) or a discrete subtype name
                // also constrains the index (5.3.2.1).
                const bool explicit_range = bound && bound->vhdl != nullptr
                    && bound->vhdl->kind
                        == semantic::vhdl::ExpressionKind::binary
                    && (bound->vhdl->range_direction != semantic::vhdl::WrittenRangeDirection::none)
                    && bound->vhdl->operands.size() == 2U;
                if (!explicit_range && bound && bound->vhdl != nullptr) {
                    auto discrete = [&]() -> std::optional<HirPackedRange> {
                        if (const auto attribute = hir_vhdl_attribute_profile(
                                bound_id, hir_process_scope_);
                            attribute && attribute->discrete_range) {
                            return attribute->discrete_range;
                        }
                        return hir_expression_range(
                            bound_id, hir_process_scope_);
                    }();
                    if (discrete) {
                        semantic::vhdl::RangeConstraint range;
                        range.kind = semantic::vhdl::RangeKind::array_index;
                        range.left = discrete->left;
                        range.right = discrete->right;
                        range.descending = discrete->descending;
                        range.source = bound->vhdl->source;
                        allocator_constraints.push_back(std::move(range));
                        continue;
                    }
                }
                if (!explicit_range) {
                    report(
                        "FSIM-ELAB-VHACCESS-006",
                        "an explicit array allocator range requires one static to/downto constraint",
                        span);
                    return std::nullopt;
                }
                semantic::vhdl::RangeConstraint range;
                range.kind = semantic::vhdl::RangeKind::array_index;
                range.left_expression = bound->vhdl->operands[0];
                range.right_expression = bound->vhdl->operands[1];
                range.descending = bound->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::downto;
                // A range attribute or subtype name keeps its endpoints as
                // 'LEFT and 'RIGHT; their values give its direction. The
                // endpoints are the predefined attributes typing stored
                // (16.2), never their designators.
                using Attribute = semantic::vhdl::PredefinedAttribute;
                const auto bound_attribute = [&](
                    const semantic::ExpressionId id)
                    -> std::optional<Attribute> {
                    const auto endpoint
                        = specialized_hir_unit_->find_expression(id);
                    return endpoint && endpoint->vhdl != nullptr
                            && endpoint->vhdl->kind
                                == semantic::vhdl::ExpressionKind::call
                        ? endpoint->vhdl->predefined_attribute
                        : std::nullopt;
                };
                const auto left_attribute
                    = bound_attribute(bound->vhdl->operands[0]);
                const auto right_attribute
                    = bound_attribute(bound->vhdl->operands[1]);
                range.direction_from_bounds
                    = (left_attribute == Attribute::left
                          && right_attribute == Attribute::right)
                    || (left_attribute == Attribute::right
                        && right_attribute == Attribute::left);
                range.source = bound->vhdl->source;
                allocator_constraints.push_back(std::move(range));
            }
            if (!allocator_constraints.empty()
                && allocator_constraints.size() != 1U) {
                report(
                    "FSIM-ELAB-VHACCESS-006",
                    "a one-dimensional array allocator requires one index range",
                    span);
                return std::nullopt;
            }
        }
        // `new T'(v)` (IEEE 1076-2008 9.3.7): the qualified expression
        // converts v to the subtype T denotes (9.3.5), so a constrained
        // array subtype T gives the object its index range, as `new T`
        // would; an unconstrained T leaves the bounds to v's value. A
        // range whose bounds are known only when the allocator is
        // evaluated is checked then against a fixed designated subtype.
        // `new T` without a value (9.3.7) on a heap of objects of
        // differing shapes takes the index range of the constrained
        // subtype T denotes, as `new T'(v)` does.
        const bool qualified_allocator
            = source.marker == support::ExpressionMarker::vhdl_new_qualified
            && source.operands.size() == 2U;
        const bool shaped_uninitialized_allocator
            = source.marker != support::ExpressionMarker::vhdl_new_qualified
            && source.operands.size() == 1U
            && hir_vhdl_shaped_heap_profile(*type);
        std::optional<semantic::vhdl::RangeConstraint> dynamic_qualified_range;
        if (one_dimensional_array && allocator_constraints.empty()
            && (qualified_allocator || shaped_uninitialized_allocator)
            && allocator_subtype
            && allocator_subtype->vhdl != nullptr
            && allocator_subtype->vhdl->marker
                == support::ExpressionMarker::vhdl_subtype) {
            const auto resolved = marker_type_identity(
                hir_resolver(), *allocator_subtype->vhdl, source.scope);
            const auto mark = resolved.status
                    == semantic::CompiledResolutionStatus::unique
                    && resolved.type
                ? specialized_hir_unit_->find_type(*resolved.type)
                : std::nullopt;
            const auto effective = mark && mark->vhdl != nullptr
                    && (mark->vhdl->form == semantic::vhdl::TypeForm::subtype
                        || mark->vhdl->form
                            == semantic::vhdl::TypeForm::alias)
                ? hir_effective_vhdl_subtype(mark->vhdl->base)
                : std::nullopt;
            const semantic::vhdl::RangeConstraint* found { };
            if (effective) {
                for (const auto& range : effective->constraints) {
                    if (range.kind == semantic::vhdl::RangeKind::array_index) {
                        found = &range;
                        break;
                    }
                }
            }
            if (found != nullptr) {
                const bool static_bounds = hir_range_left(*found)
                    && hir_range_right(*found)
                    && (!found->direction_from_bounds
                        || hir_vhdl_range_direction(
                            *found, hir_process_scope_));
                const bool string_designated = designated_subtype
                    && designated_subtype->domain
                        == semantic::vhdl::ValueDomain::string;
                if (static_bounds || string_designated
                    || hir_vhdl_shaped_heap_profile(*type)) {
                    allocator_constraints.push_back(*found);
                } else {
                    dynamic_qualified_range = *found;
                }
            }
        }
        const auto allocator_initializer
            = source.marker == support::ExpressionMarker::vhdl_new_qualified
                    && source.operands.size() == 2U
            ? std::optional { source.operands[1] }
            : std::nullopt;
        // A value converted to a subtype whose bounds are evaluated with
        // the allocator has no bounds of its own to infer the shape from.
        auto* heap = hir_vhdl_access_heap(
            *type, span, expected_access_subtype,
            dynamic_qualified_range ? std::nullopt : allocator_initializer,
            allocator_constraints);
        if (heap == nullptr) {
            return std::nullopt;
        }
        // The qualified expression's subtype, evaluated now, must be the
        // fixed designated subtype's index range (5.4.1, 5.3.2.2, 9.3.7).
        if (dynamic_qualified_range && !heap->shaped) {
            const auto designated_range = std::ranges::find_if(
                heap->designated_subtype.constraints,
                [](const semantic::vhdl::RangeConstraint& range) {
                    return range.kind
                        == semantic::vhdl::RangeKind::array_index;
                });
            const auto fixed_left = designated_range
                    != heap->designated_subtype.constraints.end()
                ? hir_range_left(*designated_range) : std::nullopt;
            const auto fixed_right = designated_range
                    != heap->designated_subtype.constraints.end()
                ? hir_range_right(*designated_range) : std::nullopt;
            const auto run_time_bound
                = [&](const std::optional<std::int64_t> constant,
                      const std::optional<semantic::ExpressionId> bound)
                -> std::optional<RegisterId> {
                if (constant) {
                    return load_integer(
                        *constant, 64U, frontend::ValueDomain::Integer);
                }
                if (!bound) {
                    return std::nullopt;
                }
                const auto value = lower_hir_expression(*bound,
                    hir_expression_width(*bound, hir_process_scope_)
                        .value_or(32U));
                // An enumeration bound is its position, unsigned (audit r50
                // S2: `new arr(lo to hi)` with BIT bounds had length 0).
                // STD_ULOGIC bounds stay refused when used (audit r51 F1).
                const auto position = value
                        && (register_domain(*value) == frontend::ValueDomain::Bit2
                            || register_domain(*value) == frontend::ValueDomain::Boolean)
                    ? discrete_position_register(*value)
                    : value;
                return position
                    ? std::optional { resize_register(*position, 64U, true) }
                    : std::nullopt;
            };
            const auto& range = *dynamic_qualified_range;
            const auto left = run_time_bound(
                hir_range_left(range), range.left_expression);
            const auto right = run_time_bound(
                hir_range_right(range), range.right_expression);
            if (!fixed_left || !fixed_right || !left || !right
                || range.direction_from_bounds) {
                report(
                    "FSIM-ELAB-VHACCESS-006",
                    "an explicit VHDL allocator range requires static array-index bounds",
                    span);
                return std::nullopt;
            }
            const auto same = [&](const RegisterId value,
                                  const std::int64_t expected) {
                const auto result = allocate_register(
                    1U, frontend::ValueDomain::Boolean);
                process_.operations.emplace_back(Binary {
                    BinaryOperator::equal, result, value,
                    load_integer(expected, 64U,
                        frontend::ValueDomain::Integer) });
                return result;
            };
            const auto both = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::bit_and, both, same(*left, *fixed_left),
                same(*right, *fixed_right) });
            const auto satisfied = range.descending
                    == designated_range->descending
                ? both
                : load_integer(0, 1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Assert {
                satisfied,
                "VHDL access value designates an object that does not "
                "satisfy its access subtype (IEEE 1076-2008 5.4.1, 5.3.2.2, "
                "9.3.7)",
                AssertionSeverity::failure,
                runtime_source_location(span),
                runtime::simir::RunTimeCheck::value_range,
            });
        }
        if (heap->shaped) {
            // The allocator's subtype mark, whose element constraints shape
            // a record object (9.3.7).
            std::optional<semantic::vhdl::SubtypeIndication> allocated;
            if (allocator_subtype && allocator_subtype->vhdl != nullptr
                && allocator_subtype->vhdl->marker
                    == support::ExpressionMarker::vhdl_subtype) {
                const auto name = std::string_view {
                    allocator_subtype->vhdl->marker_argument
                };
                const auto resolved = marker_type_identity(
                    hir_resolver(), *allocator_subtype->vhdl, source.scope);
                if (resolved.status
                        == semantic::CompiledResolutionStatus::unique
                    && resolved.type) {
                    allocated.emplace();
                    allocated->type_mark.spelling = std::string { name };
                    allocated->type_mark.target = *resolved.type;
                    allocated->written_type_mark
                        = allocator_subtype->vhdl->qualified_type_mark;
                }
            }
            // An array of unconstrained arrays: the element's ranges follow
            // the array's own (HirVhdlShapedProfile::outer_rank).
            auto shaped_constraints = allocator_constraints;
            if (heap->shaped->outer_rank != 0U) {
                shaped_constraints.insert(shaped_constraints.end(),
                    allocator_element_constraints.begin(),
                    allocator_element_constraints.end());
            }
            return lower_hir_vhdl_shaped_allocator(*heap,
                shaped_constraints, allocator_initializer, allocated,
                span);
        }
        if (heap->designated_subtype.domain
            == semantic::vhdl::ValueDomain::string) {
            // Each STRING object has its own length. Its index range is
            // the allocator's constraint or the designated subtype's; an
            // unconstrained qualified value defines its own (9.3.7).
            const semantic::vhdl::RangeConstraint* object_range = nullptr;
            if (!allocator_constraints.empty()) {
                object_range = &allocator_constraints.front();
            } else if (designated_subtype) {
                const auto found = std::ranges::find_if(
                    designated_subtype->constraints,
                    [](const semantic::vhdl::RangeConstraint& constraint) {
                        return constraint.kind
                            == semantic::vhdl::RangeKind::array_index;
                    });
                if (found != designated_subtype->constraints.end()) {
                    object_range = &*found;
                }
            }
            std::optional<std::uint64_t> extent;
            // The length of a range whose bounds are evaluated when the
            // allocator is (9.3.7).
            std::optional<RegisterId> run_time_extent;
            if (object_range != nullptr) {
                const auto left = hir_range_left(*object_range);
                const auto right = hir_range_right(*object_range);
                if (!left || !right) {
                    run_time_extent = lower_hir_vhdl_range_length(
                        *object_range, 1, &span);
                    if (!run_time_extent) {
                        report(
                            "FSIM-ELAB-VHACCESS-006",
                            "a VHDL STRING allocator requires index bounds of an integer type",
                            span);
                        return std::nullopt;
                    }
                }
            }
            if (object_range != nullptr && !run_time_extent) {
                const auto left = hir_range_left(*object_range);
                const auto right = hir_range_right(*object_range);
                const bool descending = object_range->direction_from_bounds
                    ? *left > *right
                    : object_range->descending;
                const bool null_range = descending
                    ? *left < *right : *left > *right;
                extent = null_range
                    ? std::uint64_t { }
                    : index_distance(*left, *right) + 1U;
                if (*extent > std::numeric_limits<std::uint32_t>::max()) {
                    report(
                        "FSIM-ELAB-VHACCESS-006",
                        "the VHDL STRING access-object length exceeds the supported bound",
                        span);
                    return std::nullopt;
                }
            }
            const bool qualified = source.marker
                == support::ExpressionMarker::vhdl_new_qualified
                && source.operands.size() == 2U;
            if (!qualified && run_time_extent) {
                // The default value repeats CHARACTER'LEFT (6.4.2.3).
                StringMethod fill;
                fill.operation
                    = runtime::simir::StringMethodOperator::vhdl_string_fill;
                fill.string_destination = allocate_string_register();
                fill.source = fill.string_destination;
                fill.first = *run_time_extent;
                fill.second = load_integer(0, 32U, frontend::ValueDomain::Bit2);
                process_.operations.emplace_back(fill);
                return issue_hir_vhdl_access_handle(
                    *heap, span, [&](const RegisterId handle) {
                        process_.operations.emplace_back(ContainerStringWrite {
                            heap->objects, handle, fill.string_destination,
                            false, false, false, { } });
                    });
            }
            if (!qualified) {
                if (!extent) {
                    report(
                        "FSIM-ELAB-VHACCESS-006",
                        "a VHDL STRING allocator requires an index range or a qualified initial value",
                        span);
                    return std::nullopt;
                }
                // The default value repeats CHARACTER'LEFT (6.4.2.3).
                const auto initial = allocate_string_register();
                process_.operations.emplace_back(LoadStringConstant {
                    initial,
                    std::string(static_cast<std::size_t>(*extent), '\0') });
                return issue_hir_vhdl_access_handle(
                    *heap, span, [&](const RegisterId handle) {
                        process_.operations.emplace_back(ContainerStringWrite {
                            heap->objects, handle, initial, false, false,
                            false, { } });
                    });
            }
            const auto text = lower_hir_string_expression(
                source.operands[1],
                designated_subtype ? &*designated_subtype
                                   : &heap->designated_subtype);
            if (!text) {
                report(
                    "FSIM-ELAB-VHACCESS-012",
                    "a VHDL STRING allocator requires one executable STRING value",
                    span);
                return std::nullopt;
            }
            if (!extent && !run_time_extent) {
                return issue_hir_vhdl_access_handle(
                    *heap, span, [&](const RegisterId handle) {
                        process_.operations.emplace_back(ContainerStringWrite {
                            heap->objects, handle, *text, false, false,
                            false, { } });
                    });
            }
            const auto actual_length = allocate_register(
                32U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(
                StringLength { actual_length, *text });
            const auto required_length = run_time_extent
                ? *run_time_extent
                : load_constant(
                      unsigned_value(*extent, 32U), frontend::ValueDomain::Bit2);
            const auto correct_length = allocate_register(
                1U, frontend::ValueDomain::Boolean);
            process_.operations.emplace_back(Binary {
                BinaryOperator::equal,
                correct_length,
                actual_length,
                required_length,
            });
            process_.operations.emplace_back(Assert {
                correct_length,
                "VHDL STRING allocator value does not satisfy its designated range",
                AssertionSeverity::failure,
                runtime_source_location(span),
                runtime::simir::RunTimeCheck::length,
            });
            return issue_hir_vhdl_access_handle(
                *heap, span, [&](const RegisterId handle) {
                    process_.operations.emplace_back(ContainerStringWrite {
                        heap->objects, handle, *text, false, false, false,
                        { } });
                });
        }
        const auto width = vhdl_subtype_width(
            heap->designated_subtype);
        if (!width || *width == 0U) {
            return std::nullopt;
        }
        std::optional<RegisterId> value;
        if (source.marker == support::ExpressionMarker::vhdl_new_qualified
            && source.operands.size() == 2U) {
            const auto initial = specialized_hir_unit_->find_expression(
                source.operands[1]);
            value = initial && initial->vhdl != nullptr
                    && initial->vhdl->kind
                        == semantic::vhdl::ExpressionKind::aggregate
                ? lower_hir_vhdl_aggregate(
                      source.operands[1], *width,
                      &heap->designated_subtype)
                : lower_hir_expression(source.operands[1], *width);
        } else if (source.marker == support::ExpressionMarker::vhdl_new
            && source.operands.size() == 1U) {
            // An allocator without an initial value creates an object with
            // its subtype's default value (IEEE 1076-2008 9.3.7, 6.4.2.3).
            value = allocate_register(
                *width,
                vhdl_value_domain(heap->designated_subtype.domain));
            const auto initial = heap->designated_subtype.domain
                    == semantic::vhdl::ValueDomain::logic9
                ? hir_vhdl_logic9_default_value(
                      heap->designated_subtype, *width)
                : hir_vhdl_default_value(
                      heap->designated_subtype, *width, 0U, true);
            // A subelement's range its type's elaboration evaluated gives
            // its default then (14.4.2.1).
            if (const auto captured = hir_vhdl_captured_composite_default(
                    heap->designated_subtype, *width, register_domain(*value),
                    initial, 1U)) {
                value = captured;
            } else {
                process_.operations.emplace_back(LoadConstant {
                    *value, initial ? *initial : unsigned_value(0U, *width) });
            }
        }
        if (!value) {
            report(
                "FSIM-ELAB-VHACCESS-012",
                "a qualified VHDL allocator requires exactly one initial value",
                span);
            return std::nullopt;
        }
        // The object a qualified allocator creates has the bounds of its
        // initial value, converted to the subtype of the qualified
        // expression's type mark (9.3.5, 9.3.7): a value of another length
        // than the object makes an access value that belongs to no subtype
        // of the type (5.4.1, 5.3.2.2), or fails the conversion. The
        // lengths are static: an error of the design at elaboration, and
        // no such object is created (an array is never resized).
        const bool designated_array
            = std::ranges::any_of(heap->designated_subtype.constraints,
                  [](const semantic::vhdl::RangeConstraint& constraint) {
                      return constraint.kind
                          == semantic::vhdl::RangeKind::array_index;
                  })
            || hir_vhdl_array_type(*specialized_hir_unit_,
                   heap->designated_subtype.type_mark.target) != nullptr;
        if (source.marker == support::ExpressionMarker::vhdl_new_qualified
            && designated_array && register_width(*value) != *width) {
            report(
                "FSIM-ELAB-VHACCESS-023",
                "the qualified allocator value does not have the length of "
                "the designated object (IEEE 1076-2008 9.3.5, 9.3.7, 5.4.1)",
                span);
            return std::nullopt;
        }
        const auto designated_domain = vhdl_value_domain(
            heap->designated_subtype.domain);
        if (register_domain(*value) != designated_domain) {
            if (is_two_state_domain(designated_domain)
                && !is_two_state_domain(register_domain(*value))) {
                value = convert_to_two_state(*value);
            } else {
                const auto converted = allocate_register(
                    *width, designated_domain);
                process_.operations.emplace_back(CopyRegister {
                    converted, *value });
                value = converted;
            }
        }
        return issue_hir_vhdl_access_handle(
            *heap, span, [&](const RegisterId handle) {
                process_.operations.emplace_back(ContainerWrite {
                    heap->objects, handle, *value, false });
            });
    }
    if (implicit_dereference) {
        const auto subtype = expected_access_subtype != nullptr
            ? std::optional { *expected_access_subtype }
            : hir_vhdl_expression_subtype(expression_id);
        const auto handle = lower_hir_expression(expression_id, 32U);
        if (!subtype || !handle) {
            return std::nullopt;
        }
        return lower_hir_vhdl_access_object(
            *handle, *subtype, span);
    }
    if (source.marker != support::ExpressionMarker::vhdl_dereference
        || source.operands.size() != 1U) {
        return std::nullopt;
    }
    const auto* type = access_type(source.operands.front());
    const auto source_access_subtype = hir_vhdl_expression_subtype(
        source.operands.front());
    auto* heap = type != nullptr
        ? hir_vhdl_access_heap(
              *type, span,
              source_access_subtype ? &*source_access_subtype : nullptr)
        : nullptr;
    const auto handle = lower_hir_expression(
        source.operands.front(), 32U);
    if (heap == nullptr || !handle) {
        return std::nullopt;
    }
    emit_hir_vhdl_access_live_check(
        *heap, *handle, span);
    if (heap->designated_subtype.domain
        == semantic::vhdl::ValueDomain::string) {
        return std::nullopt;
    }
    const auto width = vhdl_subtype_width(heap->designated_subtype);
    if (!width || *width == 0U) {
        return std::nullopt;
    }
    const auto result = allocate_register(
        *width, vhdl_value_domain(heap->designated_subtype.domain));
    process_.operations.emplace_back(ContainerRead {
        result, heap->objects, *handle, false });
    return result;
}

void Lowerer::emit_hir_vhdl_access_reclamation(
    const semantic::vhdl::TypeDefinition& type,
    const HirVhdlAccessHeap& heap,
    const RegisterId candidate)
{
    // Other processes' variables may designate a shared heap's objects.
    if (!type.reclaim_when_unreachable || heap.shared_objects) {
        return;
    }
    // Its roots are this lowering's variables: a subprogram program has
    // none of its invoking process's (lower_hir_shared_subprogram).
    hir_vhdl_access_reclaimed_ = true;
    const auto zero
        = load_constant(unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
    auto reachable = allocate_register(
        1U, frontend::ValueDomain::Boolean);
    process_.operations.emplace_back(Binary {
        BinaryOperator::case_equal, reachable, candidate, zero });
    for (const auto& [declaration_value, root] : hir_local_registers_) {
        const auto declaration = specialized_hir_unit_->find_declaration(
            semantic::DeclarationId::from_index(declaration_value));
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->subtype) {
            continue;
        }
        const auto* root_type = hir_vhdl_named_type(
            *specialized_hir_unit_, *declaration->vhdl->subtype,
            semantic::vhdl::TypeForm::access);
        if (root_type == nullptr || root_type->id != type.id) {
            continue;
        }
        const auto equal = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::case_equal, equal, candidate, root });
        const auto combined = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::bit_or, combined, reachable, equal });
        reachable = combined;
    }
    const auto branch = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations.emplace_back(Branch {
        reachable, 0U, 0U, UnknownBranchPolicy::error });
    const auto reclaim = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations.emplace_back(DeleteContainer {
        heap.objects, candidate, false });
    const auto finish = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations[branch] = Branch {
        reachable, finish, reclaim, UnknownBranchPolicy::error };
}

bool Lowerer::is_hir_vhdl_access_deallocation(
    const semantic::StatementId statement_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || statement->vhdl->kind
            != semantic::vhdl::StatementKind::procedure_call
        || statement->vhdl->procedure_arguments.size() != 1U) {
        return false;
    }
    // The implicit DEALLOCATE of an access type (IEEE 1076-2019 5.4.3) is
    // stored on the call of an analyzed unit.
    if (statement->vhdl->predefined_operation
        != semantic::vhdl::PredefinedOperation::none) {
        return statement->vhdl->predefined_operation
            == semantic::vhdl::PredefinedOperation::deallocate;
    }
    if (statement->vhdl->resolved_procedure) {
        return false;
    }
    // A call the typing did not decide (a generic access type, BD2 E4) and
    // a unit analysis did not type (BD2 E6) read the spelling.
    return equal_ignoring_ascii_case(
        statement->vhdl->procedure.canonical.empty()
            ? statement->vhdl->procedure.spelling
            : statement->vhdl->procedure.canonical,
        "deallocate");
}

bool Lowerer::is_hir_vhdl_access_assignment(
    const semantic::StatementId statement_id) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || statement->vhdl->kind
            != semantic::vhdl::StatementKind::variable_assignment
        || !statement->vhdl->target || !statement->vhdl->value) {
        return false;
    }
    const auto target = specialized_hir_unit_->find_expression(
        *statement->vhdl->target);
    if (!target || target->vhdl == nullptr) {
        return false;
    }
    if (target->vhdl->kind
            == semantic::vhdl::ExpressionKind::call
        && target->vhdl->marker
            == support::ExpressionMarker::vhdl_dereference) {
        return true;
    }
    const auto member = hir_vhdl_member_selection(
        *statement->vhdl->target);
    if (member && member->access_object_root) {
        return true;
    }
    // An element of an object designated by an access value (`p(i)`,
    // IEEE 1076-2019 8.4, 8.1 implicit dereference, as typing stored it
    // on the name or a prefix of it); its shape is known once the heap
    // exists.
    if ((target->vhdl->kind == semantic::vhdl::ExpressionKind::index
            || target->vhdl->kind == semantic::vhdl::ExpressionKind::call)
        && target->vhdl->marker == support::ExpressionMarker::none
        && hir_vhdl_call_text_unmarked(target->vhdl->text)
        && hir_dereferenced_name(*specialized_hir_unit_, *target->vhdl)) {
        // The prefix's expression subtype is already the designated one;
        // its declaration names the access type.
        const auto prefix_declaration = hir_target_declaration(
            target->vhdl->operands.front());
        const auto declaration = prefix_declaration
            ? specialized_hir_unit_->find_declaration(*prefix_declaration)
            : std::nullopt;
        const auto* prefix_access = declaration
                && declaration->vhdl != nullptr
                && declaration->vhdl->subtype
            ? hir_vhdl_named_type(*specialized_hir_unit_,
                  *declaration->vhdl->subtype,
                  semantic::vhdl::TypeForm::access)
            : nullptr;
        // An element of the STRING a STD.TEXTIO.LINE designates is written
        // through the line's string storage (the string paths), not a heap.
        if (prefix_access != nullptr
            && !compiler_owned_textio_line_type(*specialized_hir_unit_,
                *declaration->vhdl->subtype, hir_process_scope_,
                prefix_access)) {
            return true;
        }
    }
    // A part, at any depth, of a designated object of a constrained
    // non-STRING subtype (`p(1 to 2)`, `p.arr(1)`, `q(0).f`, 8.3, 8.4, 8.5):
    // the part write path of the access assignment.
    if ((target->vhdl->kind == semantic::vhdl::ExpressionKind::index
            || target->vhdl->kind == semantic::vhdl::ExpressionKind::slice
            || (target->vhdl->kind == semantic::vhdl::ExpressionKind::call
                && (target->vhdl->marker
                        == support::ExpressionMarker::vhdl_member
                    || (target->vhdl->marker
                            == support::ExpressionMarker::none
                        && hir_vhdl_call_text_unmarked(target->vhdl->text)))))) {
        if (const auto access_value = hir_dereferenced_access_value(
                *specialized_hir_unit_, *target->vhdl)) {
            const auto access_subtype = hir_vhdl_expression_subtype(
                *access_value);
            const auto* access_type = access_subtype
                ? hir_vhdl_named_type(*specialized_hir_unit_,
                      *access_subtype, semantic::vhdl::TypeForm::access)
                : nullptr;
            const auto designated = access_type != nullptr
                    && !compiler_owned_textio_line_type(
                        *specialized_hir_unit_, *access_subtype,
                        hir_process_scope_, access_type)
                ? hir_vhdl_designated_subtype(*access_subtype)
                : std::nullopt;
            if (designated
                && designated->domain != semantic::vhdl::ValueDomain::string
                && vhdl_subtype_width(*designated)) {
                return true;
            }
        }
    }
    const auto member_root = member && member->root.valid()
        ? specialized_hir_unit_->find_expression(member->root)
        : std::nullopt;
    if (member_root && member_root->vhdl != nullptr
        && member_root->vhdl->kind
            == semantic::vhdl::ExpressionKind::call
        && member_root->vhdl->marker
            == support::ExpressionMarker::vhdl_dereference
        && member_root->vhdl->operands.size() == 1U) {
        return true;
    }
    const auto subtype = hir_vhdl_expression_subtype(
        *statement->vhdl->target);
    // An access-typed record element (`h.p := q`) is an ordinary element
    // write of the record's handle bits.
    if (target->vhdl->kind
            != semantic::vhdl::ExpressionKind::name
        || member || !subtype) {
        return false;
    }
    const auto* access_type = hir_vhdl_named_type(
        *specialized_hir_unit_, *subtype,
        semantic::vhdl::TypeForm::access);
    if (access_type != nullptr) {
        return true;
    }
    // The compiler-owned STD.TEXTIO.LINE access type has no retained HIR
    // type declaration. Select the string-specialized path only for its
    // allocator/null assignments, and only when that exact standard member
    // is visible in the current scope.
    const auto value = specialized_hir_unit_->find_expression(
        *statement->vhdl->value);
    // A call of a function returning LINE (a user function, GETENV; 16.4,
    // 16.5.6) is a LINE value too: the access assignment lowers it as the
    // string the line designates.
    // A function name without actuals (`l := mk;`) is a call too (IEEE
    // 1076-2008 9.3.4): the HIR holds it as a name node.
    const bool function_value = value && value->vhdl != nullptr
        && ((value->vhdl->kind == semantic::vhdl::ExpressionKind::call
                && value->vhdl->marker == support::ExpressionMarker::none)
            || hir_vhdl_function_name(*statement->vhdl->value));
    const auto value_subtype = function_value
        ? hir_vhdl_expression_subtype(*statement->vhdl->value)
        : std::nullopt;
    const bool supported_line_value = value && value->vhdl != nullptr
        && ((value->vhdl->kind == semantic::vhdl::ExpressionKind::call
                && (value->vhdl->marker
                        == support::ExpressionMarker::vhdl_new_qualified
                    || value->vhdl->marker
                        == support::ExpressionMarker::vhdl_null))
            || (value_subtype
                && compiler_owned_textio_line_type(
                    *specialized_hir_unit_, *value_subtype,
                    hir_process_scope_,
                    hir_vhdl_named_type(*specialized_hir_unit_,
                        *value_subtype,
                        semantic::vhdl::TypeForm::access))));
    return supported_line_value
        && compiler_owned_textio_line_type(
            *specialized_hir_unit_, *subtype,
            hir_process_scope_, access_type);
}

bool Lowerer::hir_vhdl_textio_line_subtype(
    const semantic::vhdl::SubtypeIndication& subtype,
    const semantic::ScopeId use_scope) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto* type = hir_vhdl_named_type(*specialized_hir_unit_, subtype,
        semantic::vhdl::TypeForm::access);
    return compiler_owned_textio_line_type(
        *specialized_hir_unit_, subtype, use_scope, type);
}

const Lowerer::HirVhdlStringFormalBounds* Lowerer::hir_vhdl_line_bounds(
    const semantic::ExpressionId prefix) const
{
    if (hir_vhdl_line_bounds_.empty() || specialized_hir_unit_ == nullptr) {
        return nullptr;
    }
    auto id = prefix;
    auto expression = specialized_hir_unit_->find_expression(id);
    // `l.all` denotes the object the LINE designates (8.3).
    while (expression && expression->vhdl != nullptr
        && expression->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && expression->vhdl->marker
            == support::ExpressionMarker::vhdl_dereference
        && expression->vhdl->operands.size() == 1U) {
        id = expression->vhdl->operands.front();
        expression = specialized_hir_unit_->find_expression(id);
    }
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->kind != semantic::vhdl::ExpressionKind::name) {
        return nullptr;
    }
    const auto declaration = hir_referenced_declaration(id);
    const auto binding = declaration
        ? hir_string_binding(*declaration, hir_process_scope_, true)
        : std::nullopt;
    if (!binding || binding->kind != HirStringBindingKind::local
        || !binding->local) {
        return nullptr;
    }
    const auto found = hir_vhdl_line_bounds_.find(*binding->local);
    return found != hir_vhdl_line_bounds_.end() ? &found->second : nullptr;
}

Lowerer::HirVhdlStringFormalBounds Lowerer::allocate_hir_vhdl_line_bounds(
    const StringRegisterId line, const std::optional<std::size_t> owner)
{
    if (const auto found = hir_vhdl_line_bounds_.find(line);
        found != hir_vhdl_line_bounds_.end()) {
        return found->second;
    }
    HirVhdlStringFormalBounds bounds;
    bounds.left = allocate_register(32U, frontend::ValueDomain::Integer);
    bounds.descending = allocate_register(1U, frontend::ValueDomain::Bit2);
    bounds.handle = allocate_register(32U, frontend::ValueDomain::Bit2);
    hir_vhdl_line_bounds_.emplace(line, bounds);
    hir_vhdl_line_view_owners_.insert_or_assign(line, owner);
    return bounds;
}

const Lowerer::HirVhdlLineHeap& Lowerer::hir_vhdl_line_heap()
{
    if (!hir_vhdl_line_heap_) {
        // Keyed by handle (32-bit, two-state), as the access heaps are.
        const auto keyed = [&](ContainerType type) {
            type.associative = true;
            type.index_width = 32U;
            type.two_state_indices = true;
            return allocate_container_register(std::move(type));
        };
        ContainerType texts;
        texts.element_kind = ContainerElementKind::String;
        texts.element_width = 1U;
        texts.two_state = true;
        ContainerType lefts;
        lefts.element_width = 32U;
        lefts.two_state = true;
        lefts.signed_elements = true;
        ContainerType descendings;
        descendings.element_width = 1U;
        descendings.two_state = true;
        HirVhdlLineHeap heap;
        heap.texts = keyed(std::move(texts));
        heap.lefts = keyed(std::move(lefts));
        heap.descendings = keyed(std::move(descendings));
        hir_vhdl_line_heap_ = heap;
    }
    return *hir_vhdl_line_heap_;
}

bool Lowerer::hir_vhdl_line_heap_container(
    const ContainerRegisterId container) const
{
    return hir_vhdl_line_heap_
        && (container == hir_vhdl_line_heap_->texts
            || container == hir_vhdl_line_heap_->lefts
            || container == hir_vhdl_line_heap_->descendings);
}

RegisterId Lowerer::issue_hir_vhdl_line_object(const StringRegisterId text,
    const RegisterId left, const RegisterId descending)
{
    const auto heap = hir_vhdl_line_heap();
    // One past the greatest live handle: a new object never takes the
    // handle of a live one; a handle whose object was deallocated may be
    // issued again (using it is erroneous, 5.4.3).
    // TraverseContainer writes its key operand: a register of its own.
    const auto last = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(
        LoadConstant { last, unsigned_value(0U, 32U) });
    const auto found = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(TraverseContainer {
        found, heap.texts, last, ContainerTraversal::last, false });
    const auto one
        = load_constant(unsigned_value(1U, 32U), frontend::ValueDomain::Bit2);
    const auto handle = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Binary {
        BinaryOperator::add_unsigned, handle, last, one });
    process_.operations.emplace_back(ContainerStringWrite {
        heap.texts, handle, text, false, false, false, { } });
    const auto signed32 = register_width(left) == 32U
        ? left : resize_register(left, 32U, true);
    process_.operations.emplace_back(ContainerWrite {
        heap.lefts, handle, signed32, false });
    process_.operations.emplace_back(ContainerWrite {
        heap.descendings, handle, descending, false });
    return handle;
}

void Lowerer::erase_hir_vhdl_line_object(const RegisterId handle)
{
    const auto heap = hir_vhdl_line_heap();
    // Deleting a key that is absent (null, or already deallocated) leaves
    // the heap unchanged.
    process_.operations.emplace_back(DeleteContainer {
        heap.texts, handle, false });
    process_.operations.emplace_back(DeleteContainer {
        heap.lefts, handle, false });
    process_.operations.emplace_back(DeleteContainer {
        heap.descendings, handle, false });
}

void Lowerer::publish_hir_vhdl_line_view(const StringRegisterId line)
{
    const auto found = hir_vhdl_line_bounds_.find(line);
    if (found == hir_vhdl_line_bounds_.end() || !found->second.handle) {
        return;
    }
    const auto handle = *found->second.handle;
    const auto heap = hir_vhdl_line_heap();
    // Only an existing object takes the change: a write through a null or
    // deallocated LINE never creates one.
    const auto exists = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(ContainerExists {
        exists, heap.texts, handle, false });
    const auto live = resize_register(exists, 1U, false);
    const auto branch = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations.emplace_back(Branch {
        live, 0U, 0U, UnknownBranchPolicy::error });
    const auto write = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations.emplace_back(ContainerStringWrite {
        heap.texts, handle, line, false, false, false, { } });
    const auto finish = static_cast<InstructionIndex>(
        process_.operations.size());
    process_.operations[branch] = Branch {
        live, write, finish, UnknownBranchPolicy::error };
    reload_hir_vhdl_line_views(line);
}

void Lowerer::reload_hir_vhdl_line_views(
    const std::optional<StringRegisterId> except)
{
    if (hir_vhdl_line_bounds_.empty()) {
        return;
    }
    // The frames whose views the running code names: the frame being
    // lowered and those lexically enclosing it; the process's views when
    // the code is the process's or a callable declared inside it.
    std::vector<std::size_t> frames;
    bool process_views = !active_hir_callable_.has_value();
    if (active_hir_callable_) {
        std::optional<std::size_t> frame = active_hir_callable_;
        while (frame && *frame < hir_callable_frames_.size()) {
            frames.push_back(*frame);
            frame = hir_enclosing_callable_frame(
                hir_callable_frames_[*frame]);
        }
        if (specialized_hir_unit_ != nullptr && hir_process_scope_.valid()) {
            const auto& scopes = specialized_hir_unit_->design().semantics
                                     .scopes();
            auto scope = std::optional { hir_callable_frames_
                    [*active_hir_callable_].scope };
            while (scope && scope->valid() && scope->value() < scopes.size()) {
                if (*scope == hir_process_scope_) {
                    process_views = true;
                    break;
                }
                scope = scopes[scope->value()].parent;
            }
        }
    }
    // A stable order: the map's iteration order is not.
    std::vector<std::pair<StringRegisterId, HirVhdlStringFormalBounds>> views;
    for (const auto& [view, bounds] : hir_vhdl_line_bounds_) {
        if (!bounds.handle || (except && view == *except)) {
            continue;
        }
        const auto owner = hir_vhdl_line_view_owners_.find(view);
        const auto frame = owner != hir_vhdl_line_view_owners_.end()
            ? owner->second : std::nullopt;
        if (frame ? std::ranges::find(frames, *frame) != frames.end()
                  : process_views) {
            views.emplace_back(view, bounds);
        }
    }
    if (views.empty()) {
        return;
    }
    std::ranges::sort(views, { },
        [](const auto& entry) { return entry.first; });
    const auto heap = hir_vhdl_line_heap();
    for (const auto& [view, bounds] : views) {
        const auto exists = allocate_register(32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(ContainerExists {
            exists, heap.texts, *bounds.handle, false });
        const auto live = resize_register(exists, 1U, false);
        const auto branch = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(Branch {
            live, 0U, 0U, UnknownBranchPolicy::error });
        const auto load = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations.emplace_back(ContainerStringRead {
            view, heap.texts, *bounds.handle, false, false, false, { } });
        process_.operations.emplace_back(ContainerRead {
            bounds.left, heap.lefts, *bounds.handle, false });
        process_.operations.emplace_back(ContainerRead {
            bounds.descending, heap.descendings, *bounds.handle, false });
        const auto finish = static_cast<InstructionIndex>(
            process_.operations.size());
        process_.operations[branch] = Branch {
            live, load, finish, UnknownBranchPolicy::error };
    }
}

void Lowerer::reload_hir_vhdl_line_views_after_call(
    const HirCallableFrame& callee)
{
    if (hir_vhdl_line_bounds_.empty() || specialized_hir_unit_ == nullptr) {
        return;
    }
    // A LINE formal hands the callee an access value (4.2.2.1).
    bool reaches = std::ranges::any_of(callee.string_arguments,
        [&](const StringRegisterId argument) {
            return hir_vhdl_line_bounds_.contains(argument);
        });
    // A callable declared inside the process or the running frame names
    // their LINE objects (12.1).
    const auto& all_scopes = specialized_hir_unit_->design().semantics
                                 .scopes();
    if (!reaches && callee.scope.valid()
        && callee.scope.value() < all_scopes.size()) {
        std::vector<semantic::ScopeId> enclosing;
        if (hir_process_scope_.valid()) {
            enclosing.push_back(hir_process_scope_);
        }
        for (auto frame = active_hir_callable_;
             frame && *frame < hir_callable_frames_.size();
             frame = hir_enclosing_callable_frame(
                 hir_callable_frames_[*frame])) {
            enclosing.push_back(hir_callable_frames_[*frame].scope);
        }
        const auto& scopes = all_scopes;
        for (auto scope = scopes[callee.scope.value()].parent;
             !reaches && scope && scope->valid()
             && scope->value() < scopes.size();
             scope = scopes[scope->value()].parent) {
            reaches = std::ranges::find(enclosing, *scope) != enclosing.end();
        }
    }
    if (reaches) {
        reload_hir_vhdl_line_views(std::nullopt);
    }
}

void Lowerer::emit_hir_vhdl_line_null_check(
    const semantic::ExpressionId prefix)
{
    const auto* line = hir_vhdl_line_bounds(prefix);
    if (line == nullptr || !line->handle) {
        return;
    }
    const auto handle = *line->handle;
    const auto expression = specialized_hir_unit_->find_expression(prefix);
    const auto span = expression && expression->vhdl != nullptr
        ? hir_source_span(expression->vhdl->source)
        : frontend::SourceSpan { };
    const auto exists = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(ContainerExists {
        exists, hir_vhdl_line_heap().texts, handle, false });
    process_.operations.emplace_back(Assert {
        resize_register(exists, 1U, false),
        "VHDL LINE dereference of a null or deallocated access value",
        AssertionSeverity::failure,
        runtime_source_location(span),
        runtime::simir::RunTimeCheck::null_access,
    });
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_line_handle(
    const semantic::ExpressionId expression_id)
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    if (expression->vhdl->marker == support::ExpressionMarker::vhdl_null) {
        return load_constant(
            unsigned_value(0U, 32U), frontend::ValueDomain::Bit2);
    }
    if (expression->vhdl->kind == semantic::vhdl::ExpressionKind::name) {
        const auto* line = hir_vhdl_line_bounds(expression_id);
        return line != nullptr ? line->handle : std::nullopt;
    }
    // An allocator or a call returning LINE: its value's access value.
    const auto text = expression->vhdl->marker
                == support::ExpressionMarker::vhdl_new_qualified
            || expression->vhdl->marker == support::ExpressionMarker::vhdl_new
        ? lower_hir_vhdl_line_value(expression_id)
        : lower_hir_string_expression(expression_id);
    if (!text) {
        return std::nullopt;
    }
    const auto found = hir_vhdl_line_value_bounds_.find(expression_id.value());
    if (found == hir_vhdl_line_value_bounds_.end() || !found->second.handle) {
        return std::nullopt;
    }
    const auto handle = *found->second.handle;
    hir_vhdl_line_value_bounds_.erase(found);
    return handle;
}

void Lowerer::store_hir_vhdl_line_bounds(
    const HirVhdlStringFormalBounds& target,
    const std::optional<semantic::ExpressionId> value,
    const StringRegisterId text)
{
    std::optional<HirVhdlStringFormalBounds> source;
    const auto null_value = [&] {
        const auto expression = value
            ? specialized_hir_unit_->find_expression(*value)
            : std::nullopt;
        return !value
            || (expression && expression->vhdl != nullptr
                && expression->vhdl->marker
                    == support::ExpressionMarker::vhdl_null);
    }();
    if (value) {
        if (const auto found = hir_vhdl_line_value_bounds_.find(value->value());
            found != hir_vhdl_line_value_bounds_.end()) {
            source = found->second;
            hir_vhdl_line_value_bounds_.erase(found);
        } else if (const auto* line = hir_vhdl_line_bounds(*value)) {
            source = *line;
        }
    }
    const auto left = source
        ? source->left
        : load_integer(1, 32U, frontend::ValueDomain::Integer);
    const auto descending = source
        ? source->descending
        : load_integer(0, 1U, frontend::ValueDomain::Bit2);
    if (left != target.left) {
        process_.operations.emplace_back(CopyRegister { target.left, left });
    }
    if (descending != target.descending) {
        process_.operations.emplace_back(
            CopyRegister { target.descending, descending });
    }
    if (!target.handle) {
        return;
    }
    // The access value (10.6.2.1): the value's, 0 for null. A LINE value
    // no LINE object or allocator gives (a call of a function whose result
    // is no LINE view) designates a new object holding the value.
    const auto handle = source && source->handle ? *source->handle
        : null_value
        ? load_constant(unsigned_value(0U, 32U), frontend::ValueDomain::Bit2)
        : issue_hir_vhdl_line_object(text, target.left, target.descending);
    if (handle != *target.handle) {
        process_.operations.emplace_back(
            CopyRegister { *target.handle, handle });
    }
}

void Lowerer::allocate_hir_vhdl_line_frame_bounds(
    HirCallableFrame& frame, const std::size_t frame_index)
{
    if (specialized_hir_unit_ == nullptr) {
        return;
    }
    for (std::size_t index { }; index < frame.formals.size()
         && index < frame.argument_is_string.size()
         && index < frame.string_arguments.size(); ++index) {
        if (!frame.argument_is_string[index]) {
            continue;
        }
        const auto declaration
            = specialized_hir_unit_->find_declaration(frame.formals[index]);
        if (!declaration || declaration->vhdl == nullptr
            || !declaration->vhdl->subtype
            || !hir_vhdl_textio_line_subtype(
                *declaration->vhdl->subtype, declaration->vhdl->scope)) {
            continue;
        }
        // The formal's view belongs to the frame's activation (the frame is
        // stored at `frame_index` once allocated).
        const auto bounds = allocate_hir_vhdl_line_bounds(
            frame.string_arguments[index], frame_index);
        frame.invocation_registers.push_back(bounds.left);
        frame.invocation_registers.push_back(bounds.descending);
        frame.invocation_registers.push_back(*bounds.handle);
    }
    const auto callable = specialized_hir_unit_->find_declaration(
        frame.declaration);
    if (!frame.vhdl_line_result_bounds && callable
        && callable->vhdl != nullptr && callable->vhdl->callable
        && callable->vhdl->callable->function
        && callable->vhdl->callable->return_type
        && hir_vhdl_textio_line_subtype(
            *callable->vhdl->callable->return_type, callable->vhdl->scope)) {
        HirVhdlStringFormalBounds bounds;
        bounds.left = allocate_register(32U, frontend::ValueDomain::Integer);
        bounds.descending
            = allocate_register(1U, frontend::ValueDomain::Bit2);
        bounds.handle = allocate_register(32U, frontend::ValueDomain::Bit2);
        frame.invocation_registers.push_back(bounds.left);
        frame.invocation_registers.push_back(bounds.descending);
        frame.invocation_registers.push_back(*bounds.handle);
        frame.vhdl_line_result_bounds = bounds;
    }
    // An unconstrained STRING result has the returned value's index range
    // (IEEE 1076-2008 6.4.2.2, 16.2; KF-1217-3).
    if (!frame.vhdl_line_result_bounds && !frame.vhdl_string_result_bounds && callable
        && callable->vhdl != nullptr && callable->vhdl->callable
        && callable->vhdl->callable->function
        && callable->vhdl->callable->return_type && frame.type.string) {
        const auto result = hir_effective_vhdl_subtype(*callable->vhdl->callable->return_type);
        if (result && hir_vhdl_predefined_string_type(*result)
            && std::ranges::none_of(result->constraints,
                [](const semantic::vhdl::RangeConstraint& constraint) {
                    return constraint.kind == semantic::vhdl::RangeKind::array_index;
                })
            && hir_vhdl_string_result_needs_bounds(*callable->vhdl)) {
            HirVhdlStringFormalBounds bounds;
            bounds.left = allocate_register(32U, frontend::ValueDomain::Integer);
            bounds.descending = allocate_register(1U, frontend::ValueDomain::Bit2);
            frame.invocation_registers.push_back(bounds.left);
            frame.invocation_registers.push_back(bounds.descending);
            frame.vhdl_string_result_bounds = bounds;
        }
    }
}

bool Lowerer::hir_vhdl_string_result_needs_bounds(
    const semantic::vhdl::Declaration& callable) const
{
    std::unordered_set<const semantic::vhdl::Declaration*> visiting;
    const auto needs_bounds = [&](const auto& self,
                                  const semantic::vhdl::Declaration& function) -> bool {
        if (!visiting.insert(&function).second || visiting.size() > 64U) {
            return true;
        }
        using Kind = semantic::vhdl::ExpressionKind;
        // A returned value whose range is statically 1 to its length,
        // ascending.
        const auto one_ascending = [&](const semantic::ExpressionId id) {
            const auto node = specialized_hir_unit_->find_expression(id);
            if (!node || node->vhdl == nullptr) {
                return false;
            }
            const auto& value = *node->vhdl;
            if (value.kind == Kind::string_literal || value.kind == Kind::concatenation
                || (value.kind == Kind::binary
                    && value.operator_symbol == support::VhdlOperator::concat)) {
                return true;
            }
            if (value.kind == Kind::aggregate && !value.associations.empty()
                && std::ranges::all_of(value.associations,
                    [](const semantic::vhdl::AggregateAssociation& association) {
                        return association.positional();
                    })) {
                return true;
            }
            // A slice written from 1 upward (8.5): `v(1 to n)`.
            if (value.kind == Kind::slice && value.operands.size() == 3U
                && value.range_direction == semantic::vhdl::WrittenRangeDirection::to
                && hir_constant_integer(value.operands[1]) == std::optional<std::int64_t> { 1 }) {
                return true;
            }
            if (value.kind == Kind::call && value.predefined_attribute) {
                using Attribute = semantic::vhdl::PredefinedAttribute;
                const auto attribute = *value.predefined_attribute;
                return attribute == Attribute::image || attribute == Attribute::simple_name
                    || attribute == Attribute::instance_name
                    || attribute == Attribute::path_name;
            }
            // Another such function's result (its returns, recursively).
            if (value.kind == Kind::call) {
                const auto resolution
                    = resolve_hir_vhdl_function_call(id, hir_process_scope_, 0U);
                const auto body = resolution
                    ? specialized_hir_unit_->find_declaration(resolution->body)
                    : std::nullopt;
                return body && body->vhdl != nullptr && body->vhdl->callable
                    && body->vhdl->callable->function
                    && !support::with_stack([&] { return self(self, *body->vhdl); });
            }
            if (value.kind != Kind::name || !value.operands.empty()) {
                return false;
            }
            const auto declaration_id = hir_referenced_declaration(id);
            const auto declaration = declaration_id
                ? specialized_hir_unit_->find_declaration(*declaration_id)
                : std::nullopt;
            if (!declaration || declaration->vhdl == nullptr || !declaration->vhdl->subtype
                || (declaration->vhdl->form != semantic::vhdl::DeclarationForm::variable
                    && declaration->vhdl->form != semantic::vhdl::DeclarationForm::constant)) {
                return false;
            }
            const auto& constraints = declaration->vhdl->subtype->constraints;
            return constraints.size() == 1U
                && constraints.front().kind == semantic::vhdl::RangeKind::array_index
                && !constraints.front().direction_from_bounds && !constraints.front().descending
                && !constraints.front().null
                && constraints.front().left == std::optional<std::int64_t> { 1 };
        };
        bool needs = false;
        bool returns = false;
        const auto walk = [&](const auto& walk_self,
                              const std::span<const semantic::StatementId> statements,
                              const std::size_t depth) -> void {
            for (const auto id : statements) {
                if (needs || depth > 256U) {
                    needs = true;
                    return;
                }
                const auto statement = specialized_hir_unit_->find_statement(id);
                if (!statement || statement->vhdl == nullptr) {
                    needs = true;
                    return;
                }
                const auto& input = *statement->vhdl;
                if (input.kind == semantic::vhdl::StatementKind::return_statement) {
                    returns = true;
                    if (!input.value || !one_ascending(*input.value)) {
                        needs = true;
                        return;
                    }
                }
                support::with_stack([&] {
                    walk_self(walk_self, input.statements, depth + 1U);
                    walk_self(walk_self, input.else_statements, depth + 1U);
                    for (const auto& alternative : input.alternatives) {
                        walk_self(walk_self, alternative.statements, depth + 1U);
                    }
                });
            }
        };
        walk(walk, function.statements, 0U);
        visiting.erase(&function);
        // (No return found: the body is elsewhere or not seen; keep them.)
        return needs || !returns;
    };
    return needs_bounds(needs_bounds, callable);
}

void Lowerer::finish_hir_vhdl_line_bounds(
    const semantic::StatementId statement_id)
{
    auto native_actuals = std::exchange(hir_vhdl_line_native_actuals_, { });
    if (specialized_hir_unit_ == nullptr) {
        hir_vhdl_line_value_bounds_.clear();
        return;
    }
    const auto statement = !hir_vhdl_line_bounds_.empty()
            && specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_statement(statement_id)
        : std::nullopt;
    // The view a LINE name holds, or none.
    const auto whole_line = [&](const semantic::ExpressionId id)
        -> std::optional<StringRegisterId> {
        const auto expression = specialized_hir_unit_->find_expression(id);
        if (!expression || expression->vhdl == nullptr
            || expression->vhdl->kind
                != semantic::vhdl::ExpressionKind::name
            || hir_vhdl_line_bounds(id) == nullptr) {
            return std::nullopt;
        }
        const auto declaration = hir_referenced_declaration(id);
        const auto binding = declaration
            ? hir_string_binding(*declaration, hir_process_scope_, true)
            : std::nullopt;
        return binding && binding->kind == HirStringBindingKind::local
            ? binding->local : std::nullopt;
    };
    if (statement && statement->vhdl != nullptr) {
        const auto& source = *statement->vhdl;
        if (source.kind == semantic::vhdl::StatementKind::variable_assignment
            && source.target && source.value) {
            if (const auto target = whole_line(*source.target)) {
                // The LINE takes the value's access value and designated
                // object's bounds (10.6.2.1).
                const auto copy = hir_vhdl_line_bounds_.at(*target);
                store_hir_vhdl_line_bounds(copy, *source.value, *target);
            } else {
                // An assignment into the designated object (`l(i)`, a
                // slice, `l.all`): its root prefix is the LINE (8.3-8.5).
                auto root = *source.target;
                for (auto expression = specialized_hir_unit_->find_expression(
                         root);
                     expression && expression->vhdl != nullptr
                     && expression->vhdl->kind
                         != semantic::vhdl::ExpressionKind::name
                     && !expression->vhdl->operands.empty();
                     expression = specialized_hir_unit_->find_expression(
                         root)) {
                    root = expression->vhdl->operands.front();
                }
                if (root != *source.target) {
                    if (const auto line = whole_line(root)) {
                        publish_hir_vhdl_line_view(*line);
                    }
                }
            }
        }
    }
    // A TEXTIO procedure gives its LINE a new designated object (16.4: the
    // line READ, WRITE, READLINE and WRITELINE leave), 1, ascending; the
    // old object is deallocated.
    for (const auto actual : native_actuals) {
        const auto line = whole_line(actual);
        if (!line) {
            continue;
        }
        const auto bounds = hir_vhdl_line_bounds_.at(*line);
        process_.operations.emplace_back(CopyRegister { bounds.left,
            load_integer(1, 32U, frontend::ValueDomain::Integer) });
        process_.operations.emplace_back(CopyRegister { bounds.descending,
            load_integer(0, 1U, frontend::ValueDomain::Bit2) });
        const auto renewed = issue_hir_vhdl_line_object(
            *line, bounds.left, bounds.descending);
        erase_hir_vhdl_line_object(*bounds.handle);
        process_.operations.emplace_back(
            CopyRegister { *bounds.handle, renewed });
    }
    hir_vhdl_line_value_bounds_.clear();
}

std::optional<StringRegisterId> Lowerer::lower_hir_vhdl_line_value(
    const semantic::ExpressionId expression_id)
{
    const auto value = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!value || value->vhdl == nullptr
        || value->vhdl->kind != semantic::vhdl::ExpressionKind::call) {
        return std::nullopt;
    }
    const auto& source = *value->vhdl;
    if (source.marker == support::ExpressionMarker::vhdl_null) {
        const auto destination = allocate_string_register();
        process_.operations.emplace_back(LoadStringConstant {
            destination, std::string { } });
        return destination;
    }
    if (source.marker
        == support::ExpressionMarker::vhdl_new_qualified && source.operands.size() == 2U) {
        const auto context = hir_vhdl_qualified_allocator_string_subtype(
            expression_id);
        // The designated object has the index range of the qualified
        // expression (IEEE 1076-2008 9.3.7, 9.3.5): the type mark's when it
        // is constrained, else the operand's own (a slice's, an object's, a
        // call result's, 1 for a literal or a concatenation, 9.2.5).
        const auto operand = source.operands[1];
        const bool constrained_context = context
            && std::ranges::any_of(context->constraints,
                [](const semantic::vhdl::RangeConstraint& constraint) {
                    return constraint.kind
                        == semantic::vhdl::RangeKind::array_index;
                });
        HirVhdlStringFormalBounds bounds;
        bounds.left = allocate_register(32U, frontend::ValueDomain::Integer);
        bounds.descending = allocate_register(1U, frontend::ValueDomain::Bit2);
        std::optional<StringRegisterId> text;
        // A call whose result's bounds only its evaluation gives (4.2.1)
        // is evaluated once, as a shaped value.
        if (const auto profile = constrained_context
                ? std::nullopt
                : hir_vhdl_shaped_call_profile(operand)) {
            const auto shaped = lower_hir_vhdl_shaped_call(operand, *profile);
            if (!shaped) {
                return std::nullopt;
            }
            text = allocate_string_register();
            process_.operations.emplace_back(
                FormatContainerPattern { *text, *shaped });
            const auto query = [&](const VhdlShapedAttribute attribute,
                                   const RegisterId destination) {
                process_.operations.emplace_back(VhdlShaped {
                    VhdlShapedOperation::query, { }, *shaped, destination,
                    { }, { }, { }, 0U, attribute,
                    static_cast<std::uint32_t>(register_width(destination)),
                    { } });
            };
            query(VhdlShapedAttribute::left, bounds.left);
            const auto ascending
                = allocate_register(1U, frontend::ValueDomain::Boolean);
            query(VhdlShapedAttribute::ascending, ascending);
            process_.operations.emplace_back(
                UnaryNot { bounds.descending, ascending });
        } else {
            const auto base = constrained_context
                ? lower_hir_vhdl_string_index_base(
                      hir_vhdl_runtime_string_bounds(context))
                : lower_hir_vhdl_string_actual_base(operand);
            if (!base) {
                return std::nullopt;
            }
            process_.operations.emplace_back(
                CopyRegister { bounds.left, base->left });
            process_.operations.emplace_back(CopyRegister { bounds.descending,
                base->descending_register
                    ? *base->descending_register
                    : load_integer(base->descending ? 1 : 0, 1U,
                          frontend::ValueDomain::Bit2) });
            text = lower_hir_string_expression(
                operand, context ? &*context : nullptr);
        }
        if (text) {
            // The allocator creates the designated object (9.3.7).
            bounds.handle = issue_hir_vhdl_line_object(
                *text, bounds.left, bounds.descending);
            hir_vhdl_line_value_bounds_.insert_or_assign(
                expression_id.value(), bounds);
        }
        return text;
    }
    // `new string(1 to n)`: a STRING of n CHARACTER'LEFT (NUL) elements
    // (IEEE 1076-2008 9.3.7, 6.4.2.3).
    if (source.marker
        != support::ExpressionMarker::vhdl_new || source.operands.size() != 1U) {
        return std::nullopt;
    }
    const auto range = hir_vhdl_line_allocator_range(expression_id);
    const auto span = hir_source_span(source.source);
    const auto count = range ? lower_hir_vhdl_range_length(*range, 1, &span)
                             : std::nullopt;
    if (!count) {
        return std::nullopt;
    }
    // The designated object has the subtype indication's index range
    // (9.3.7): its left bound and direction.
    auto left = range->left
        ? std::optional { load_integer(
              *range->left, 32U, frontend::ValueDomain::Integer) }
        : range->left_expression
        ? lower_hir_expression(*range->left_expression, 32U)
        : std::nullopt;
    if (!left) {
        return std::nullopt;
    }
    if (register_width(*left) != 32U) {
        left = resize_register(*left, 32U, true);
    }
    HirVhdlStringFormalBounds bounds;
    bounds.left = allocate_register(32U, frontend::ValueDomain::Integer);
    bounds.descending = allocate_register(1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(CopyRegister { bounds.left, *left });
    process_.operations.emplace_back(CopyRegister { bounds.descending,
        load_integer(range->descending ? 1 : 0, 1U,
            frontend::ValueDomain::Bit2) });
    StringMethod fill;
    fill.operation = runtime::simir::StringMethodOperator::vhdl_string_fill;
    fill.string_destination = allocate_string_register();
    fill.source = fill.string_destination;
    fill.first = *count;
    fill.second = load_integer(0, 32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(fill);
    bounds.handle = issue_hir_vhdl_line_object(
        fill.string_destination, bounds.left, bounds.descending);
    hir_vhdl_line_value_bounds_.insert_or_assign(
        expression_id.value(), bounds);
    return fill.string_destination;
}

std::optional<semantic::vhdl::SubtypeIndication>
Lowerer::hir_vhdl_qualified_allocator_string_subtype(
    const semantic::ExpressionId expression_id) const
{
    const auto value = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!value || value->vhdl == nullptr
        || value->vhdl->marker != support::ExpressionMarker::vhdl_new_qualified
        || value->vhdl->operands.size() != 2U) {
        return std::nullopt;
    }
    const auto qualifier = specialized_hir_unit_->find_expression(
        value->vhdl->operands.front());
    if (!qualifier || qualifier->vhdl == nullptr
        || qualifier->vhdl->marker != support::ExpressionMarker::vhdl_subtype) {
        return std::nullopt;
    }
    const auto name = std::string_view { qualifier->vhdl->marker_argument };
    semantic::vhdl::SubtypeIndication subtype;
    subtype.type_mark.spelling = std::string { name };
    subtype.written_type_mark = qualifier->vhdl->qualified_type_mark;
    const auto resolved = marker_type_identity(
        hir_resolver(), *qualifier->vhdl, value->vhdl->scope);
    if (resolved.status == semantic::CompiledResolutionStatus::unique
        && resolved.type) {
        subtype.type_mark.target = *resolved.type;
    } else if (hir_vhdl_standard_array_builtin_type(subtype, value->vhdl->scope, hir_resolver())
        == semantic::vhdl::BuiltinTypeIdentity::std_standard_string) {
        // STD.STANDARD's STRING, which the tool supplies (16.3).
        subtype.builtin_type
            = semantic::vhdl::BuiltinTypeIdentity::std_standard_string;
        subtype.domain = semantic::vhdl::ValueDomain::string;
        subtype.unconstrained = true;
        return subtype;
    } else {
        return std::nullopt;
    }
    auto effective = hir_effective_vhdl_subtype(subtype);
    if (!effective || !hir_vhdl_predefined_string_type(*effective)) {
        return std::nullopt;
    }
    return effective;
}

std::optional<semantic::vhdl::RangeConstraint>
Lowerer::hir_vhdl_line_allocator_range(
    const semantic::ExpressionId expression_id) const
{
    const auto value = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    if (!value || value->vhdl == nullptr || value->vhdl->marker
        != support::ExpressionMarker::vhdl_new
        || value->vhdl->operands.size() != 1U) {
        return std::nullopt;
    }
    const auto subtype = specialized_hir_unit_->find_expression(
        value->vhdl->operands.front());
    if (!subtype || subtype->vhdl == nullptr
        || subtype->vhdl->operands.size() != 1U) {
        return std::nullopt;
    }
    return hir_vhdl_range_choice(subtype->vhdl->operands.front());
}

std::optional<semantic::vhdl::RangeConstraint> Lowerer::hir_vhdl_range_choice(
    const semantic::ExpressionId choice) const
{
    const auto bound = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(choice)
        : std::nullopt;
    if (!bound || bound->vhdl == nullptr
        || bound->vhdl->kind != semantic::vhdl::ExpressionKind::binary
        || (bound->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::none)
        || bound->vhdl->operands.size() != 2U) {
        return std::nullopt;
    }
    semantic::vhdl::RangeConstraint range;
    range.kind = semantic::vhdl::RangeKind::array_index;
    range.left_expression = bound->vhdl->operands[0];
    range.right_expression = bound->vhdl->operands[1];
    range.left = hir_constant_integer(bound->vhdl->operands[0]);
    range.right = hir_constant_integer(bound->vhdl->operands[1]);
    range.descending = bound->vhdl->range_direction == semantic::vhdl::WrittenRangeDirection::downto;
    range.source = bound->vhdl->source;
    return range;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_range_length(
    const semantic::vhdl::RangeConstraint& range,
    const std::optional<std::int64_t> minimum_bound,
    const frontend::SourceSpan* const span)
{
    using frontend::ValueDomain;
    const auto static_left = range.left ? range.left : hir_range_left(range);
    const auto static_right
        = range.right ? range.right : hir_range_right(range);
    if (static_left && static_right
        && (!range.direction_from_bounds
            || hir_vhdl_range_direction(range, hir_process_scope_))) {
        const bool descending = range.direction_from_bounds
            ? *hir_vhdl_range_direction(range, hir_process_scope_)
            : range.descending;
        const bool null_range = descending ? *static_left < *static_right
                                           : *static_left > *static_right;
        const auto distance = null_range
            ? std::uint64_t { }
            : index_distance(*static_left, *static_right) + 1U;
        return load_integer(
            distance > static_cast<std::uint64_t>(
                std::numeric_limits<std::int32_t>::max())
                ? -1
                : static_cast<std::int64_t>(distance),
            32U, ValueDomain::Integer);
    }
    const auto bound = [&](const std::optional<std::int64_t> constant,
                           const std::optional<semantic::ExpressionId> source)
        -> std::optional<RegisterId> {
        if (constant) {
            return load_integer(*constant, 64U, ValueDomain::Integer);
        }
        if (!source) {
            return std::nullopt;
        }
        const auto width = hir_expression_width(
            *source, hir_process_scope_).value_or(32U);
        const auto value = lower_hir_expression(*source, width);
        return value ? std::optional { resize_register(*value, 64U, true) }
                     : std::nullopt;
    };
    const auto left = bound(static_left, range.left_expression);
    const auto right = bound(static_right, range.right_expression);
    if (!left || !right) {
        return std::nullopt;
    }
    bool descending = range.direction_from_bounds
        ? hir_vhdl_range_direction(range, hir_process_scope_)
              .value_or(range.descending)
        : range.descending;
    const auto integer = [&] {
        return allocate_register(64U, ValueDomain::Integer);
    };
    const auto binary = [&](const BinaryOperator operation,
                            const RegisterId destination, const RegisterId lhs,
                            const RegisterId rhs) {
        process_.operations.emplace_back(
            Binary { operation, destination, lhs, rhs });
        return destination;
    };
    const auto condition = [&] {
        return allocate_register(1U, ValueDomain::Boolean);
    };
    const auto select = [&](const RegisterId test, const RegisterId when_true,
                            const RegisterId when_false) {
        const auto destination = integer();
        process_.operations.emplace_back(
            ConditionalSelect { destination, test, when_true, when_false });
        return destination;
    };
    // The bounds' distance plus one, in the range's direction: for a named
    // range whose direction only run time gives (`s'range` of a run-time
    // STRING), the one read now (16.2.3; audit r19 P2b: taken ascending).
    std::optional<RegisterId> runtime_ascending;
    if (range.direction_from_bounds && !hir_vhdl_range_direction(range, hir_process_scope_)) {
        const auto runtime = lower_hir_vhdl_shaped_range_ascending(range,
            span != nullptr ? *span : hir_source_span(range.source));
        if (runtime && *runtime) {
            runtime_ascending = **runtime;
        } else if (const auto prefix_direction
                   = hir_vhdl_string_prefix_range_direction(range)) {
            // A STRING X whose bounds only run time gives but whose
            // direction is static: its direction (audit r20 R9: the
            // placeholder direction gave a negative length).
            descending = *prefix_direction;
        }
    }
    auto distance = binary(BinaryOperator::subtract_signed, integer(),
        descending ? *left : *right, descending ? *right : *left);
    if (runtime_ascending) {
        const auto down = binary(BinaryOperator::subtract_signed, integer(), *left, *right);
        distance = select(*runtime_ascending,
            descending ? binary(BinaryOperator::subtract_signed, integer(), *right, *left) : distance,
            down);
    }
    const auto counted = binary(BinaryOperator::add_signed, integer(),
        distance, load_integer(1, 64U, ValueDomain::Integer));
    const auto zero = load_integer(0, 64U, ValueDomain::Integer);
    const auto length = select(
        binary(BinaryOperator::less_signed, condition(), counted, zero), zero,
        counted);
    if (minimum_bound && span != nullptr) {
        const auto minimum
            = load_integer(*minimum_bound, 64U, ValueDomain::Integer);
        const auto in_subtype = binary(BinaryOperator::bit_and, condition(),
            binary(BinaryOperator::greater_equal_signed, condition(), *left,
                minimum),
            binary(BinaryOperator::greater_equal_signed, condition(), *right,
                minimum));
        const auto satisfied = binary(BinaryOperator::bit_or, condition(),
            binary(BinaryOperator::equal, condition(), length, zero),
            in_subtype);
        process_.operations.emplace_back(Assert {
            satisfied,
            "VHDL STRING index range is outside its POSITIVE index subtype",
            AssertionSeverity::failure,
            runtime_source_location(*span),
            runtime::simir::RunTimeCheck::index_range,
        });
    }
    const auto limit = load_integer(
        std::numeric_limits<std::int32_t>::max(), 64U, ValueDomain::Integer);
    // The low 32 bits of -1 or of a length that fits are the same value.
    return resize_register(
        select(binary(BinaryOperator::greater_signed, condition(), length,
                   limit),
            load_integer(-1, 64U, ValueDomain::Integer), length),
        32U, false);
}

bool Lowerer::reject_hir_vhdl_access_signal_escape(
    const semantic::StatementId statement_id)
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || statement->vhdl->kind
            != semantic::vhdl::StatementKind::signal_assignment
        || !statement->vhdl->target) {
        return false;
    }
    const auto& source = *statement->vhdl;
    const auto value = source.waveform.empty()
        ? source.value
        : std::optional { source.waveform.front().value };
    if (!value) {
        return false;
    }
    const auto target_subtype = hir_vhdl_expression_subtype(
        *source.target);
    if (!target_subtype
        || hir_vhdl_named_type(
               *specialized_hir_unit_, *target_subtype,
               semantic::vhdl::TypeForm::access)
            == nullptr) {
        return false;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        *value);
    if (expression && expression->vhdl != nullptr
        && expression->vhdl->kind
            == semantic::vhdl::ExpressionKind::call
        && expression->vhdl->marker == support::ExpressionMarker::vhdl_null) {
        return false;
    }
    report(
        "FSIM-ELAB-VHACCESS-021",
        "a nonnull process-local VHDL access handle cannot escape "
        "through a signal",
        expression && expression->vhdl != nullptr
            ? hir_source_span(expression->vhdl->source)
            : hir_source_span(source.source));
    return true;
}

std::optional<Lowerer::HirVhdlAccessWriteBase>
Lowerer::open_hir_vhdl_access_write_object(
    const semantic::vhdl::SubtypeIndication& access_subtype,
    const RegisterId handle, const frontend::SourceSpan& span)
{
    const auto* type = hir_vhdl_named_type(*specialized_hir_unit_,
        access_subtype, semantic::vhdl::TypeForm::access);
    if (type == nullptr) {
        type = hir_vhdl_access_type_definition(access_subtype);
    }
    if (type == nullptr || !type->designated_subtype
        || hir_vhdl_designated_protected_type(*type) != nullptr) {
        return std::nullopt;
    }
    auto* heap = hir_vhdl_access_heap(*type, span, &access_subtype);
    // An object of an unconstrained array type keeps its own bounds and a
    // STRING object its characters; their writes have their own paths.
    if (heap == nullptr || heap->shaped
        || heap->designated_subtype.domain
            == semantic::vhdl::ValueDomain::string) {
        return std::nullopt;
    }
    const auto width = vhdl_subtype_width(heap->designated_subtype);
    if (!width || *width == 0U) {
        return std::nullopt;
    }
    emit_hir_vhdl_access_live_check(*heap, handle, span);
    const auto current = allocate_register(
        *width, vhdl_value_domain(heap->designated_subtype.domain));
    process_.operations.emplace_back(ContainerRead {
        current, heap->objects, handle, false });
    const auto objects = heap->objects;
    return HirVhdlAccessWriteBase {
        current,
        *width,
        heap->designated_subtype,
        [this, objects, handle](const RegisterId updated) {
            process_.operations.emplace_back(ContainerWrite {
                objects, handle, updated, false });
            return true;
        },
    };
}

std::optional<Lowerer::HirVhdlAccessWriteBase>
Lowerer::open_hir_vhdl_local_object(
    const semantic::DeclarationId declaration) const
{
    const auto view = specialized_hir_unit_->find_declaration(declaration);
    if (!view || view->vhdl == nullptr || !view->vhdl->subtype
        || view->vhdl->shared
        || view->vhdl->object_class != semantic::vhdl::ObjectClass::variable
        || hir_vhdl_named_type(*specialized_hir_unit_, *view->vhdl->subtype,
               semantic::vhdl::TypeForm::access) != nullptr) {
        return std::nullopt;
    }
    const auto binding = hir_runtime_binding(declaration, hir_process_scope_, true);
    if (!binding || binding->kind != HirRuntimeBindingKind::local
        || !binding->local || binding->width == 0U
        || register_width(*binding->local) != binding->width) {
        return std::nullopt;
    }
    // The register itself: the part is replaced in the value the object has
    // when it is written (10.6.2.1).
    return HirVhdlAccessWriteBase {
        *binding->local,
        binding->width,
        *view->vhdl->subtype,
        { },
    };
}

bool Lowerer::hir_vhdl_nested_local_part(
    const semantic::ExpressionId target) const
{
    if (specialized_hir_unit_ == nullptr) {
        return false;
    }
    // From the name down to its object: an index or slice, a record element
    // below it, and an index or slice below that.
    unsigned steps { };
    auto node = target;
    for (std::size_t depth { }; depth < 4096U; ++depth) {
        const auto expression = specialized_hir_unit_->find_expression(node);
        if (!expression || expression->vhdl == nullptr) {
            return false;
        }
        const auto& source = *expression->vhdl;
        const bool selection
            = (source.kind == semantic::vhdl::ExpressionKind::index
                  && source.operands.size() >= 2U)
            || (source.kind == semantic::vhdl::ExpressionKind::slice
                && source.operands.size() == 3U);
        const bool member = !source.operands.empty()
            && ((source.kind == semantic::vhdl::ExpressionKind::call
                    && source.marker == support::ExpressionMarker::vhdl_member
                    && source.operands.size() == 1U)
                || (source.kind == semantic::vhdl::ExpressionKind::name
                    && hir_vhdl_member_selection(node)));
        if (!selection && !member) {
            const auto declaration
                = source.kind == semantic::vhdl::ExpressionKind::name
                    && source.operands.empty() && !hir_vhdl_member_selection(node)
                ? hir_referenced_declaration(node)
                : std::nullopt;
            return steps == 3U && declaration
                && open_hir_vhdl_local_object(*declaration).has_value();
        }
        if (source.implicit_dereferences != 0U) {
            return false;
        }
        if ((selection && (steps == 0U || steps == 2U))
            || (member && steps == 1U)) {
            ++steps;
        }
        node = source.operands.front();
    }
    return false;
}

std::optional<Lowerer::HirVhdlAccessWriteBase>
Lowerer::open_hir_vhdl_access_write_base(const semantic::ExpressionId prefix,
    const frontend::SourceSpan& span, const std::size_t depth)
{
    const auto expression = specialized_hir_unit_->find_expression(prefix);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& node = *expression->vhdl;
    if (node.kind == semantic::vhdl::ExpressionKind::name
        && node.operands.empty() && !hir_vhdl_member_selection(prefix)) {
        if (const auto declaration = hir_referenced_declaration(prefix)) {
            if (auto object = open_hir_vhdl_local_object(*declaration)) {
                return object;
            }
        }
    }
    // `x.all`: the whole object x designates (IEEE 1076-2008 8.3).
    if (node.kind == semantic::vhdl::ExpressionKind::call
        && node.marker == support::ExpressionMarker::vhdl_dereference) {
        if (node.operands.size() != 1U) {
            return std::nullopt;
        }
        const auto access_subtype = hir_vhdl_expression_subtype(
            node.operands.front());
        const auto handle = access_subtype
            ? lower_hir_expression(node.operands.front(), 32U)
            : std::nullopt;
        return handle ? open_hir_vhdl_access_write_object(
                            *access_subtype, *handle, span)
                      : std::nullopt;
    }
    // An element of an array with run-time bounds (`p(i)` of a designated
    // array whose bounds the allocator gave, 8.4).
    if (auto element = open_hir_vhdl_shaped_element_write_base(prefix, span)) {
        return element;
    }
    // A statically laid-out element of a record with run-time shaped
    // elements (IEEE 1076-2008 5.3.3), designated by an access value or
    // held in a shaped record object (`p.e.counters`): its value now, stored
    // back after the update.
    if (const auto path = hir_vhdl_shaped_record_path(prefix);
        path && !path->shaped && path->member != nullptr) {
        const auto root = lower_hir_vhdl_shaped_record_root(*path, span);
        if (!root) {
            return std::nullopt;
        }
        const auto [objects, handle] = *root;
        const auto& member = *path->member;
        const auto value = allocate_register(member.width, member.domain);
        process_.operations.emplace_back(ContainerAggregateRead {
            value, objects, handle, path->members, false });
        return HirVhdlAccessWriteBase {
            value,
            member.width,
            member.subtype,
            [this, objects, handle, members = path->members](
                const RegisterId updated) {
                process_.operations.emplace_back(ContainerAggregateWrite {
                    objects, handle, updated, members, false });
                return true;
            },
        };
    }
    // A part of such an object: its value now, stored back after the
    // update.
    const auto part = locate_hir_vhdl_access_write_part(
        prefix, span, depth + 1U);
    if (!part) {
        return std::nullopt;
    }
    const auto value = allocate_register(part->width, part->domain);
    if (part->dynamic) {
        const auto& selection = *part->dynamic;
        process_.operations.emplace_back(DynamicPartSelect {
            value,
            part->base.value,
            selection.base,
            selection.left,
            selection.right,
            selection.width,
            selection.increasing,
            selection.source_descending,
            is_two_state_domain(register_domain(part->base.value)),
            selection.base_offset,
        });
    } else {
        process_.operations.emplace_back(Extract {
            value,
            part->base.value,
            static_cast<std::uint32_t>(part->offset),
            static_cast<std::uint32_t>(part->width),
        });
    }
    return HirVhdlAccessWriteBase {
        value,
        part->width,
        part->subtype,
        [this, enclosing = *part](const RegisterId updated) {
            return write_hir_vhdl_access_part(enclosing, updated);
        },
    };
}

std::optional<Lowerer::HirVhdlAccessWritePart>
Lowerer::locate_hir_vhdl_access_write_part(
    const semantic::ExpressionId target_id, const frontend::SourceSpan& span,
    const std::size_t depth)
{
    // A name has at most as many prefixes as nodes; the bound only stops a
    // malformed cycle.
    if (depth > 4096U) {
        return std::nullopt;
    }
    const auto expression = specialized_hir_unit_->find_expression(
        target_id);
    if (!expression || expression->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& node = *expression->vhdl;
    const auto target_subtype = hir_vhdl_expression_subtype(target_id);
    const auto fits = [](const HirVhdlAccessWriteBase& base,
                          const std::size_t offset, const std::size_t width) {
        return width != 0U && offset <= base.width
            && width <= base.width - offset
            && offset <= std::numeric_limits<std::uint32_t>::max()
            && width <= std::numeric_limits<std::uint32_t>::max();
    };
    // The value of an access value's designated object, through its handle.
    const auto open_access_value = [&](const semantic::ExpressionId value)
        -> std::optional<HirVhdlAccessWriteBase> {
        const auto access_subtype = hir_vhdl_expression_subtype(value);
        const auto handle = access_subtype
            ? lower_hir_expression(value, 32U)
            : std::nullopt;
        return handle ? open_hir_vhdl_access_write_object(
                            *access_subtype, *handle, span)
                      : std::nullopt;
    };
    const bool indexed = node.kind == semantic::vhdl::ExpressionKind::index
        || (node.kind == semantic::vhdl::ExpressionKind::call
            && node.marker == support::ExpressionMarker::none
            && hir_vhdl_call_text_unmarked(node.text));
    // An element of an array the read selection model selects (8.4): its
    // offset and run-time indices within the value of its root, the object
    // an access value designates or a part of one.
    if (indexed) {
        if (const auto selection = hir_vhdl_array_selection(target_id);
            selection
            && (selection->root_expression || !selection->access_object_root)) {
            auto base = !selection->root_expression
                ? open_hir_vhdl_local_object(selection->declaration)
                : selection->access_object_root
                ? open_access_value(*selection->root_expression)
                : open_hir_vhdl_access_write_base(
                      *selection->root_expression, span, depth);
            if (!base || base->width != selection->root_width) {
                return std::nullopt;
            }
            HirVhdlAccessWritePart part {
                std::move(*base),
                selection->offset,
                std::nullopt,
                selection->width,
                selection->domain,
                selection->subtype,
            };
            if (selection->dynamic_indices.empty()) {
                return fits(part.base, part.offset, part.width)
                    ? std::optional { std::move(part) }
                    : std::nullopt;
            }
            // The index checks of 8.4 are part of the offset.
            const auto offset = lower_hir_vhdl_array_offset(*selection);
            if (!offset || part.width == 0U
                || part.width > std::numeric_limits<std::uint32_t>::max()
                || part.base.width - 1U
                    > static_cast<std::size_t>(
                        std::numeric_limits<std::int64_t>::max())) {
                return std::nullopt;
            }
            part.offset = 0U;
            part.dynamic = DynamicPartIndex {
                *offset,
                static_cast<std::int64_t>(part.base.width - 1U),
                0,
                0U,
                static_cast<std::uint32_t>(part.width),
                true,
                true,
            };
            return part;
        }
    }
    // A record element (8.3), or an element of an array element of one
    // selected by a constant index: its offset within its root.
    if (const auto member = hir_vhdl_member_selection(target_id);
        member) {
        std::optional<HirVhdlAccessWriteBase> base;
        if (member->access_object_root && member->root.valid()) {
            base = open_access_value(member->root);
        } else if (member->access_object_root) {
            // A selected name whose own parts dereference (`p.f`): the
            // object its declaration holds the handle of.
            const auto declaration = specialized_hir_unit_->find_declaration(
                member->declaration);
            const auto binding = hir_runtime_binding(
                member->declaration, hir_process_scope_, true);
            std::optional<RegisterId> handle = binding && binding->local
                ? binding->local
                : std::nullopt;
            if (!handle && binding && binding->signal) {
                handle = allocate_register(32U, frontend::ValueDomain::Bit2);
                process_.operations.emplace_back(ReadSignal {
                    *handle, *binding->signal });
            }
            if (handle && declaration && declaration->vhdl != nullptr
                && declaration->vhdl->subtype) {
                base = open_hir_vhdl_access_write_object(
                    *declaration->vhdl->subtype, *handle, span);
            }
        } else if (member->root.valid()) {
            base = open_hir_vhdl_access_write_base(member->root, span, depth);
        } else {
            base = open_hir_vhdl_local_object(member->declaration);
        }
        if (!base) {
            return std::nullopt;
        }
        HirVhdlAccessWritePart part {
            std::move(*base),
            member->offset,
            std::nullopt,
            member->width,
            member->domain,
            member->subtype,
        };
        if (member->index) {
            // The element of the array element a constant index selects,
            // checked against its index range (8.4).
            const auto* range = member->subtype.constraints.empty()
                ? nullptr
                : &member->subtype.constraints.front();
            const auto left = range != nullptr ? hir_range_left(*range)
                                               : std::nullopt;
            const auto right = range != nullptr ? hir_range_right(*range)
                                                : std::nullopt;
            const auto selected = hir_constant_integer(*member->index);
            if (!left || !right || !selected || range->null
                || *selected < std::min(*left, *right)
                || *selected > std::max(*left, *right)
                || member->element_width == 0U) {
                return std::nullopt;
            }
            const auto ordinal = index_distance(*selected, *right);
            if (ordinal > std::numeric_limits<std::size_t>::max()
                    / member->element_width) {
                return std::nullopt;
            }
            part.offset += static_cast<std::size_t>(ordinal)
                * member->element_width;
            part.width = member->element_width;
            if (target_subtype) {
                part.subtype = *target_subtype;
            }
        }
        return fits(part.base, part.offset, part.width)
            ? std::optional { std::move(part) }
            : std::nullopt;
    }
    // An element (one index) or a slice of a one-dimensional array value
    // (8.4, 8.5): the prefix is the object an access value designates when
    // typing stored that dereference, else a part of one.
    const bool sliced = node.kind == semantic::vhdl::ExpressionKind::slice
        && node.operands.size() == 3U
        && node.range_direction
            != semantic::vhdl::WrittenRangeDirection::none;
    if (!sliced
        && (node.kind != semantic::vhdl::ExpressionKind::index
            || node.operands.size() != 2U)) {
        return std::nullopt;
    }
    const auto prefix = node.operands.front();
    auto base = (node.implicit_dereferences & 1U) != 0U
        ? open_access_value(prefix)
        : open_hir_vhdl_access_write_base(prefix, span, depth);
    if (!base) {
        return std::nullopt;
    }
    auto array_subtype = base->subtype;
    if (!std::ranges::any_of(array_subtype.constraints,
            [](const semantic::vhdl::RangeConstraint& constraint) {
                return constraint.kind
                    == semantic::vhdl::RangeKind::array_index;
            })) {
        if (const auto effective = hir_effective_vhdl_subtype(array_subtype)) {
            array_subtype = *effective;
        }
    }
    const semantic::vhdl::RangeConstraint* range = nullptr;
    std::size_t dimensions { };
    for (const auto& constraint : array_subtype.constraints) {
        if (constraint.kind == semantic::vhdl::RangeKind::array_index) {
            range = range == nullptr ? &constraint : range;
            ++dimensions;
        }
    }
    const auto left = range != nullptr ? hir_range_left(*range)
                                       : std::nullopt;
    const auto right = range != nullptr ? hir_range_right(*range)
                                        : std::nullopt;
    if (dimensions != 1U || !left || !right || range->null
        || (*left != *right && !range->direction_from_bounds
            && range->descending != (*left > *right))) {
        return std::nullopt;
    }
    const HirPackedRange packed {
        *left,
        *right,
        *left != *right ? *left > *right : range->descending,
    };
    const auto count = index_distance(*left, *right) + 1U;
    if (count == 0U || base->width % count != 0U) {
        return std::nullopt;
    }
    const auto element_width = base->width / static_cast<std::size_t>(count);
    const auto lower = std::min(*left, *right);
    const auto upper = std::max(*left, *right);
    // A bound or index of an integer type, or an enumeration value by its
    // position (5.3.2.1).
    const auto lower_bound = [&](const semantic::ExpressionId bound)
        -> std::optional<RegisterId> {
        const auto width = hir_expression_width(bound, hir_process_scope_);
        const auto domain = hir_expression_domain(bound, hir_process_scope_);
        const bool position = hir_vhdl_position_index(
            bound, hir_process_scope_);
        if (!width
            || (!position
                && ((*width != 32U && *width != 64U)
                    || domain != frontend::ValueDomain::Integer))) {
            return std::nullopt;
        }
        auto value = lower_hir_expression(bound, *width);
        if (value && position) {
            value = widen_enumeration_ordinal(*value);
        }
        return value;
    };
    const auto base_domain = register_domain(base->value);
    HirVhdlAccessWritePart part {
        std::move(*base),
        0U,
        std::nullopt,
        element_width,
        base_domain,
        target_subtype.value_or(array_subtype),
    };
    if (!sliced) {
        const auto element_domain = target_subtype
            ? vhdl_value_domain(target_subtype->domain)
            : frontend::ValueDomain::Unknown;
        if (element_domain != frontend::ValueDomain::Unknown
            && element_domain != frontend::ValueDomain::String) {
            part.domain = element_domain;
        }
        const auto selector = node.operands[1];
        const auto constant = hir_constant_integer(selector);
        if (constant && *constant >= lower && *constant <= upper) {
            part.offset = static_cast<std::size_t>(
                              index_distance(*constant, packed.right))
                * element_width;
            return fits(part.base, part.offset, part.width)
                ? std::optional { std::move(part) }
                : std::nullopt;
        }
        // A run-time index, checked against the index range (8.4).
        const auto index = lower_bound(selector);
        part.dynamic = index
            ? lower_hir_vhdl_dynamic_part(
                  packed, *index, *index, part.base.width, element_width)
            : std::nullopt;
        return part.dynamic ? std::optional { std::move(part) }
                            : std::nullopt;
    }
    const bool descending = node.range_direction
        == semantic::vhdl::WrittenRangeDirection::downto;
    if (descending != packed.descending) {
        return std::nullopt;
    }
    const auto first = hir_constant_integer(node.operands[1]);
    const auto last = hir_constant_integer(node.operands[2]);
    if (first && last && (descending ? *first >= *last : *first <= *last)
        && *first >= lower && *first <= upper && *last >= lower
        && *last <= upper) {
        const auto elements = index_distance(*first, *last) + 1U;
        if (elements > std::numeric_limits<std::size_t>::max()
                / element_width) {
            return std::nullopt;
        }
        part.offset = static_cast<std::size_t>(
                          index_distance(*last, packed.right))
            * element_width;
        part.width = static_cast<std::size_t>(elements) * element_width;
        return fits(part.base, part.offset, part.width)
            ? std::optional { std::move(part) }
            : std::nullopt;
    }
    // Run-time bounds: each must belong to the index range and the slice
    // must have the length of its static subtype (8.5).
    const auto selected_width = hir_vhdl_static_slice_width(
        target_id, hir_process_scope_);
    const auto first_bound = selected_width && *selected_width != 0U
        ? lower_bound(node.operands[1])
        : std::nullopt;
    const auto last_bound = first_bound ? lower_bound(node.operands[2])
                                        : std::nullopt;
    if (!last_bound) {
        return std::nullopt;
    }
    part.width = *selected_width;
    part.dynamic = lower_hir_vhdl_dynamic_part(packed, *first_bound,
        *last_bound, part.base.width, *selected_width);
    return part.dynamic ? std::optional { std::move(part) } : std::nullopt;
}

bool Lowerer::commit_hir_vhdl_access_base(
    const HirVhdlAccessWriteBase& base, const RegisterId updated)
{
    if (base.commit) {
        return base.commit(updated);
    }
    if (updated != base.value) {
        process_.operations.emplace_back(CopyRegister { base.value, updated });
    }
    return true;
}

bool Lowerer::write_hir_vhdl_access_part(
    const HirVhdlAccessWritePart& part, const RegisterId value)
{
    if (register_width(value) != part.width) {
        return false;
    }
    // A variable's own register is updated in place.
    const auto updated = part.base.commit
        ? allocate_register(part.base.width, register_domain(part.base.value))
        : part.base.value;
    if (part.dynamic) {
        process_.operations.emplace_back(DynamicPartInsert {
            updated, part.base.value, value, *part.dynamic });
    } else {
        process_.operations.emplace_back(Insert {
            updated,
            part.base.value,
            value,
            static_cast<std::uint32_t>(part.offset),
        });
    }
    return commit_hir_vhdl_access_base(part.base, updated);
}

std::optional<bool> Lowerer::write_hir_vhdl_designated_part(
    const semantic::ExpressionId target_id, RegisterId value)
{
    const auto target = specialized_hir_unit_->find_expression(target_id);
    if (!target || target->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& node = *target->vhdl;
    const bool part = node.kind == semantic::vhdl::ExpressionKind::index
        || node.kind == semantic::vhdl::ExpressionKind::slice
        || (node.kind == semantic::vhdl::ExpressionKind::call
            && (node.marker == support::ExpressionMarker::vhdl_member
                || (node.marker == support::ExpressionMarker::none
                    && hir_vhdl_call_text_unmarked(node.text))));
    if (!part || !hir_dereferenced_name(*specialized_hir_unit_, node)) {
        return std::nullopt;
    }
    const auto span = hir_source_span(node.source);
    // A statically laid-out element of a designated record with run-time
    // shaped elements (5.3.3).
    if (const auto path = hir_vhdl_shaped_record_path(target_id);
        path && !path->shaped && path->member != nullptr) {
        const auto root = lower_hir_vhdl_shaped_record_root(*path, span);
        if (!root) {
            return false;
        }
        const auto& member = *path->member;
        if (register_width(value) != member.width) {
            value = resize_register(value, member.width, member.signed_value);
        }
        process_.operations.emplace_back(ContainerAggregateWrite {
            root->first, root->second, value, path->members, false });
        return true;
    }
    // An element of a designated record (`p.f`), or a part of a designated
    // object of a constrained subtype other than a STRING (the access part
    // assignment's targets; STD.TEXTIO.LINE's strings have string storage).
    const auto member = hir_vhdl_member_selection(target_id);
    bool designated_part = member && member->access_object_root;
    if (!designated_part) {
        if (const auto access_value = hir_dereferenced_access_value(
                *specialized_hir_unit_, node)) {
            const auto access_subtype = hir_vhdl_expression_subtype(
                *access_value);
            const auto* access_type = access_subtype
                ? hir_vhdl_named_type(*specialized_hir_unit_,
                      *access_subtype, semantic::vhdl::TypeForm::access)
                : nullptr;
            const auto designated = access_type != nullptr
                    && !compiler_owned_textio_line_type(
                        *specialized_hir_unit_, *access_subtype,
                        hir_process_scope_, access_type)
                ? hir_vhdl_designated_subtype(*access_subtype)
                : std::nullopt;
            designated_part = designated
                && designated->domain != semantic::vhdl::ValueDomain::string
                && vhdl_subtype_width(*designated).has_value();
        }
    }
    if (!designated_part) {
        return std::nullopt;
    }
    const auto located = locate_hir_vhdl_access_write_part(target_id, span, 0U);
    return located && write_hir_vhdl_located_part(target_id, *located, value);
}

bool Lowerer::write_hir_vhdl_located_part(const semantic::ExpressionId target_id,
    const HirVhdlAccessWritePart& located, RegisterId value)
{
    if (register_width(value) != located.width) {
        value = resize_register(value, located.width,
            hir_expression_domain(target_id, hir_process_scope_)
                == frontend::ValueDomain::Integer);
    }
    if (register_domain(value) != located.domain) {
        if (is_two_state_domain(located.domain)
            && !is_two_state_domain(register_domain(value))) {
            value = convert_to_two_state(value);
        } else {
            const auto converted = allocate_register(
                located.width, located.domain);
            process_.operations.emplace_back(CopyRegister { converted, value });
            value = converted;
        }
    }
    return write_hir_vhdl_access_part(located, value);
}

std::optional<bool> Lowerer::lower_hir_vhdl_access_part_assignment(
    const semantic::ExpressionId target_id,
    const semantic::ExpressionId value_id)
{
    const auto target = specialized_hir_unit_->find_expression(target_id);
    if (!target || target->vhdl == nullptr) {
        return std::nullopt;
    }
    const auto& node = *target->vhdl;
    const bool indexed = node.kind == semantic::vhdl::ExpressionKind::index
        || (node.kind == semantic::vhdl::ExpressionKind::call
            && node.marker == support::ExpressionMarker::none
            && hir_vhdl_call_text_unmarked(node.text));
    const bool sliced = node.kind == semantic::vhdl::ExpressionKind::slice;
    const bool selected = node.kind == semantic::vhdl::ExpressionKind::call
        && node.marker == support::ExpressionMarker::vhdl_member;
    // A part of a designated object, or of an element of an array with
    // run-time bounds at any depth (`p(i).m(j)`, 8.3-8.5).
    if ((!indexed && !sliced && !selected)
        || (!hir_dereferenced_name(*specialized_hir_unit_, node)
            && !hir_vhdl_shaped_element_part(target_id)
            && !hir_vhdl_nested_local_part(target_id))) {
        return std::nullopt;
    }
    // An element of a designated record itself (`p.f`, `p.all.f`) is
    // written with the whole-object assignments below, which also take an
    // allocator for an element of an access type.
    if (const auto member = hir_vhdl_member_selection(target_id);
        member && !member->index) {
        const auto root = member->root.valid()
            ? specialized_hir_unit_->find_expression(member->root)
            : std::nullopt;
        if (member->access_object_root
            || (root && root->vhdl != nullptr
                && root->vhdl->kind == semantic::vhdl::ExpressionKind::call
                && root->vhdl->marker
                    == support::ExpressionMarker::vhdl_dereference
                && root->vhdl->operands.size() == 1U)) {
            return std::nullopt;
        }
    }
    const auto span = hir_source_span(node.source);
    const auto target_subtype = hir_vhdl_expression_subtype(target_id);
    auto width = sliced
        ? hir_vhdl_static_slice_width(target_id, hir_process_scope_)
        : std::nullopt;
    // A slice whose length is known only at run time (8.5), also one by
    // another object's range (`h(0)(a'range)`).
    const bool range_sliced = node.kind == semantic::vhdl::ExpressionKind::index
        && node.operands.size() == 2U
        && node.interpretation == semantic::vhdl::Interpretation::slice;
    if ((node.implicit_dereferences & 1U) == 0U
        && ((sliced && !width && node.operands.size() == 3U)
            || (range_sliced
                && !hir_expression_width(target_id, hir_process_scope_)))) {
        return lower_hir_vhdl_access_runtime_slice_assignment(
            target_id, value_id, span);
    }
    if (!width && target_subtype) {
        width = vhdl_subtype_width(*target_subtype);
    }
    // The width reads of the same name take (an element of an element of a
    // designated record has no subtype of its own there).
    if (!width) {
        width = hir_expression_width(target_id, hir_process_scope_);
    }
    if (!width || *width == 0U) {
        return false;
    }
    // The value first: it may read the object it is written into.
    const auto input = specialized_hir_unit_->find_expression(value_id);
    const bool aggregate = input && input->vhdl != nullptr
        && input->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate;
    const auto* access_type = target_subtype
        ? hir_vhdl_named_type(*specialized_hir_unit_, *target_subtype,
              semantic::vhdl::TypeForm::access)
        : nullptr;
    const bool allocator = access_type != nullptr && input
        && input->vhdl != nullptr
        && input->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && (input->vhdl->marker == support::ExpressionMarker::vhdl_new
            || input->vhdl->marker
                == support::ExpressionMarker::vhdl_new_qualified);
    // An aggregate takes the slice's own index range as its context
    // (9.3.3.3), a static one when the bounds are.
    auto context = target_subtype;
    if (aggregate && sliced && context && node.operands.size() == 3U) {
        const auto first = hir_constant_integer(node.operands[1]);
        const auto last = hir_constant_integer(node.operands[2]);
        const auto constraint = std::ranges::find_if(context->constraints,
            [](const semantic::vhdl::RangeConstraint& candidate) {
                return candidate.kind
                    == semantic::vhdl::RangeKind::array_index;
            });
        if (first && last && constraint != context->constraints.end()) {
            constraint->left = *first;
            constraint->right = *last;
            constraint->left_expression.reset();
            constraint->right_expression.reset();
            constraint->descending = node.range_direction
                == semantic::vhdl::WrittenRangeDirection::downto;
            constraint->direction_from_bounds = false;
            constraint->null = false;
            context->executable_width = *width;
        }
    }
    auto value = aggregate
        ? lower_hir_vhdl_aggregate(
              value_id, *width, context ? &*context : nullptr)
        : allocator
        ? lower_hir_vhdl_access_expression(
              value_id, *width, &*target_subtype)
        : lower_hir_expression(value_id, *width);
    if (!value) {
        return false;
    }
    if (register_width(*value) != *width) {
        value = resize_register(*value, *width,
            target_subtype
                ? target_subtype->signed_value
                    || target_subtype->domain
                        == semantic::vhdl::ValueDomain::integer
                : hir_expression_domain(target_id, hir_process_scope_)
                    == frontend::ValueDomain::Integer);
    }
    const auto part = locate_hir_vhdl_access_write_part(target_id, span, 0U);
    if (!part || part->width != *width) {
        return false;
    }
    if (register_domain(*value) != part->domain) {
        if (is_two_state_domain(part->domain)
            && !is_two_state_domain(register_domain(*value))) {
            value = convert_to_two_state(*value);
        } else {
            const auto converted = allocate_register(*width, part->domain);
            process_.operations.emplace_back(CopyRegister {
                converted, *value });
            value = converted;
        }
    }
    return write_hir_vhdl_access_part(*part, *value);
}

bool Lowerer::lower_hir_vhdl_access_runtime_slice_assignment(
    const semantic::ExpressionId target_id,
    const semantic::ExpressionId value_id, const frontend::SourceSpan& span)
{
    using runtime::simir::BinaryOperator;
    const auto target = specialized_hir_unit_->find_expression(target_id);
    if (!target || target->vhdl == nullptr) {
        return false;
    }
    // A slice by another object's range, whose direction only run time may
    // know, and a value that takes its length from the slice.
    const auto assigned = specialized_hir_unit_->find_expression(value_id);
    // `v(i).s(1 to n) := (others => c)`: as many characters as the slice has
    // (9.3.3.3), or as many as the string whose range is the choice.
    const auto fill = target->vhdl->kind == semantic::vhdl::ExpressionKind::slice
        ? hir_vhdl_string_slice_fill(target_id, value_id)
        : std::nullopt;
    const bool others_fill = fill && fill->length_of == target_id;
    if (fill) {
        // (Lowered below.)
    } else if (target->vhdl->kind == semantic::vhdl::ExpressionKind::index
        || (assigned && assigned->vhdl != nullptr
            && assigned->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
            && !hir_expression_width(value_id, hir_process_scope_))) {
        return lower_hir_vhdl_part_slice_assignment(target_id, value_id, span);
    }
    if (target->vhdl->kind != semantic::vhdl::ExpressionKind::slice
        || target->vhdl->operands.size() != 3U) {
        return false;
    }
    // The value first: it may read the object it is written into
    // (10.6.2.1). One of static length is a packed value; another one is
    // held in a container of its own shape.
    std::optional<RegisterId> packed;
    std::optional<std::pair<ContainerRegisterId, HirVhdlShapedProfile>> shaped;
    std::optional<StringRegisterId> text;
    std::optional<RegisterId> character;
    const auto value_subtype = hir_vhdl_expression_subtype(value_id);
    if (others_fill) {
        character = lower_hir_vhdl_fill_character(fill->element);
        if (!character) {
            return false;
        }
    } else if (fill) {
        text = lower_hir_vhdl_string_fill(*fill);
        if (!text) {
            return false;
        }
    } else if (const auto value_width
        = hir_expression_width(value_id, hir_process_scope_)) {
        packed = lower_hir_expression(value_id, *value_width);
        if (!packed) {
            return false;
        }
    } else if (value_subtype && hir_vhdl_predefined_string_type(*value_subtype)
        && !hir_vhdl_shaped_value_profile(value_id)
        && can_lower_hir_string_expression(value_id, hir_process_scope_)) {
        // A STRING held as text (a formal whose actual's length is known
        // only at run time, 'INSTANCE_NAME, 16.2.5).
        text = lower_hir_string_expression(value_id);
        if (!text) {
            return false;
        }
    } else {
        shaped = lower_hir_vhdl_shaped_container(value_id, span);
        if (!shaped || !shaped->second.members.empty()
            || !shaped->second.inner.empty() || shaped->second.outer_rank != 0U
            || shaped->second.constraints.size() != 1U) {
            return false;
        }
    }
    auto base = open_hir_vhdl_access_write_base(
        target->vhdl->operands.front(), span, 0U);
    if (!base || base->width == 0U) {
        return false;
    }
    const auto slice = lower_hir_vhdl_runtime_slice(target_id, base->width);
    if (!slice || slice->element_width == 0U) {
        return false;
    }
    const auto updated = allocate_register(
        base->width, register_domain(base->value));
    process_.operations.emplace_back(CopyRegister { updated, base->value });
    if (character) {
        text = emit_hir_vhdl_string_fill(slice->length, *character);
    }
    if (text) {
        if (slice->element_width != 8U
            || !lower_hir_vhdl_text_into_runtime_slice(
                updated, base->width, *slice, *text, span)) {
            return false;
        }
        return commit_hir_vhdl_access_base(*base, updated);
    }
    if (shaped) {
        if (shaped->second.element_width != slice->element_width
            || !lower_hir_vhdl_shaped_elements_into_runtime_slice(updated,
                base->width, *slice, shaped->first,
                shaped->second.element_domain, span)) {
            return false;
        }
        return commit_hir_vhdl_access_base(*base, updated);
    }
    const auto value_width = register_width(*packed);
    if (value_width % slice->element_width != 0U
        || value_width > base->width) {
        return false;
    }
    auto value = *packed;
    if (register_domain(value) != register_domain(updated)) {
        if (is_two_state_domain(register_domain(updated))
            && !is_two_state_domain(register_domain(value))) {
            value = convert_to_two_state(value);
        } else {
            const auto converted
                = allocate_register(value_width, register_domain(updated));
            process_.operations.emplace_back(CopyRegister { converted, value });
            value = converted;
        }
    }
    const auto same = allocate_register(1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Binary {
        BinaryOperator::case_equal, same, slice->length,
        load_integer(static_cast<std::int64_t>(
                         value_width / slice->element_width),
            32U, frontend::ValueDomain::Integer) });
    const auto check
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        same, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto mismatch
        = static_cast<InstructionIndex>(process_.operations.size());
    lower_hir_vhdl_statement_failure(
        "VHDL array length does not match its target's length", span,
        runtime::simir::RunTimeCheck::length);
    const auto matched
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[check]
        = Branch { same, matched, mismatch, UnknownBranchPolicy::when_false };
    if (value_width != 0U) {
        process_.operations.emplace_back(DynamicPartInsert {
            updated,
            updated,
            value,
            DynamicPartIndex {
                slice->base,
                static_cast<std::int64_t>(base->width - 1U),
                0,
                0U,
                static_cast<std::uint32_t>(value_width),
                true,
                true,
            },
        });
    }
    return commit_hir_vhdl_access_base(*base, updated);
}

bool Lowerer::lower_hir_vhdl_part_slice_assignment(
    const semantic::ExpressionId target_id,
    const semantic::ExpressionId value_id, const frontend::SourceSpan& span)
{
    using runtime::simir::VhdlShaped;
    using runtime::simir::VhdlShapedAttribute;
    using runtime::simir::VhdlShapedOperation;
    const auto profile = hir_vhdl_shaped_dynamic_slice(target_id, true);
    const auto target = specialized_hir_unit_->find_expression(target_id);
    if (!profile || !target || target->vhdl == nullptr) {
        return false;
    }
    const auto prefix = target->vhdl->operands.front();
    const auto range = hir_expression_range(prefix, hir_process_scope_);
    const auto bounds = range ? lower_hir_vhdl_slice_bounds(target_id) : std::nullopt;
    if (!bounds) {
        return false;
    }
    VhdlShaped write;
    write.operation = VhdlShapedOperation::slice_write;
    write.operands = { bounds->left, bounds->right };
    if (bounds->descending_register) {
        write.operands.push_back(*bounds->descending_register);
    }
    write.directions = { static_cast<std::uint8_t>(bounds->descending ? 1U : 0U) };
    write.type = profile->type;
    // The value before the part is read: what it writes into the object
    // stays (10.6.2.1). An aggregate has the slice's range (9.3.3.3).
    const auto value = specialized_hir_unit_->find_expression(value_id);
    const bool aggregate = value && value->vhdl != nullptr
        && value->vhdl->kind == semantic::vhdl::ExpressionKind::aggregate
        && !hir_vhdl_shaped_sized_value(value_id);
    const auto source = hir_vhdl_shaped_range_aggregate(value_id)
        ? lower_hir_vhdl_shaped_range_aggregate(value_id, *profile)
        : aggregate ? lower_hir_vhdl_shaped_slice_aggregate(write, *profile, value_id)
                    : lower_hir_vhdl_shaped_operand(value_id, *profile, span);
    if (!source) {
        return false;
    }
    auto base = open_hir_vhdl_access_write_base(prefix, span, 0U);
    if (!base || base->width == 0U) {
        return false;
    }
    // The part as a shaped value of its own index range, so the slice's
    // bounds are checked against it (8.5).
    const auto container = allocate_container_register(profile->type);
    VhdlShaped create;
    create.operation = VhdlShapedOperation::create;
    create.target = container;
    create.value = load_hir_vhdl_shaped_element_default(*profile);
    create.operands = { load_integer(range->left, 64U, frontend::ValueDomain::Integer),
        load_integer(range->right, 64U, frontend::ValueDomain::Integer) };
    create.directions = { static_cast<std::uint8_t>(range->descending ? 1U : 0U) };
    create.type = profile->type;
    process_.operations.emplace_back(std::move(create));
    VhdlShaped fill;
    fill.operation = VhdlShapedOperation::from_packed;
    fill.target = container;
    fill.value = conform_hir_vhdl_shaped_domain(base->value, profile->element_domain);
    process_.operations.emplace_back(std::move(fill));
    write.target = container;
    lower_hir_vhdl_shaped_slice_copy(write, *profile, *source, span);
    const auto updated
        = allocate_register(base->width, register_domain(base->value));
    VhdlShaped packed;
    packed.operation = VhdlShapedOperation::to_packed;
    packed.source = container;
    packed.value = updated;
    packed.width = static_cast<std::uint32_t>(base->width);
    process_.operations.emplace_back(std::move(packed));
    return commit_hir_vhdl_access_base(*base, updated);
}

bool Lowerer::lower_hir_vhdl_text_into_runtime_slice(
    const RegisterId destination, const std::size_t destination_width,
    const HirVhdlRuntimeSlice& target, const StringRegisterId text,
    const frontend::SourceSpan& span)
{
    using runtime::simir::BinaryOperator;
    if (target.element_width != 8U || destination_width == 0U
        || destination_width - 1U
            > static_cast<std::size_t>(std::numeric_limits<std::int32_t>::max())) {
        return false;
    }
    // The lengths match (10.6.2.1).
    const auto length = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(StringLength { length, text });
    const auto same = allocate_register(1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Binary {
        BinaryOperator::case_equal, same, length, target.length });
    const auto check
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        same, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto mismatch
        = static_cast<InstructionIndex>(process_.operations.size());
    lower_hir_vhdl_statement_failure(
        "VHDL array length does not match its target's length", span,
        runtime::simir::RunTimeCheck::length);
    const auto matched
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[check]
        = Branch { same, matched, mismatch, UnknownBranchPolicy::when_false };
    // Character `counter` from the right of the text goes to the slice's
    // element `counter` left of its right element (target.base), by
    // position.
    const auto counter = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(CopyRegister {
        counter, load_integer(0, 32U, frontend::ValueDomain::Integer) });
    const auto one = load_integer(1, 32U, frontend::ValueDomain::Integer);
    const auto eight = load_integer(8, 32U, frontend::ValueDomain::Integer);
    const auto loop = static_cast<InstructionIndex>(process_.operations.size());
    const auto active = allocate_register(1U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(Binary {
        BinaryOperator::less_signed, active, counter, length });
    const auto loop_branch
        = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations.emplace_back(Branch {
        active, 0U, 0U, UnknownBranchPolicy::when_false });
    const auto body = static_cast<InstructionIndex>(process_.operations.size());
    const auto last = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary {
        IntegerBinaryOperator::subtract, last, length, one });
    const auto position = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary {
        IntegerBinaryOperator::subtract, position, last, counter });
    const auto code = allocate_register(32U, frontend::ValueDomain::Bit2);
    process_.operations.emplace_back(
        StringIndex { code, text, position, true });
    auto character = resize_register(code, 8U, false);
    if (register_domain(character) != register_domain(destination)) {
        const auto converted
            = allocate_register(8U, register_domain(destination));
        process_.operations.emplace_back(CopyRegister { converted, character });
        character = converted;
    }
    const auto step = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary {
        IntegerBinaryOperator::multiply, step, counter, eight });
    const auto offset = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary {
        IntegerBinaryOperator::add, offset, target.base, step });
    process_.operations.emplace_back(DynamicPartInsert {
        destination,
        destination,
        character,
        DynamicPartIndex {
            offset,
            static_cast<std::int64_t>(destination_width - 1U),
            0,
            0U,
            8U,
            true,
            true,
        },
    });
    const auto next = allocate_register(32U, frontend::ValueDomain::Integer);
    process_.operations.emplace_back(IntegerBinary {
        IntegerBinaryOperator::add, next, counter, one });
    process_.operations.emplace_back(CopyRegister { counter, next });
    process_.operations.emplace_back(Jump { loop });
    const auto done = static_cast<InstructionIndex>(process_.operations.size());
    process_.operations[loop_branch]
        = Branch { active, body, done, UnknownBranchPolicy::when_false };
    return true;
}

bool Lowerer::lower_hir_vhdl_access_assignment(
    const semantic::StatementId statement_id)
{
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || !statement->vhdl->target || !statement->vhdl->value) {
        return false;
    }
    const auto target = specialized_hir_unit_->find_expression(
        *statement->vhdl->target);
    if (!target || target->vhdl == nullptr) {
        return false;
    }
    // An object of an unconstrained array type keeps its own bounds.
    if (const auto shaped = lower_hir_vhdl_shaped_assignment(
            *statement->vhdl->target, *statement->vhdl->value)) {
        return *shaped;
    }
    if (const auto part = lower_hir_vhdl_access_part_assignment(
            *statement->vhdl->target, *statement->vhdl->value)) {
        return *part;
    }
    const auto line_declaration = hir_target_declaration(
        *statement->vhdl->target);
    const auto line_subtype = hir_vhdl_expression_subtype(
        *statement->vhdl->target);
    const auto* line_type = line_subtype
        ? hir_vhdl_named_type(
              *specialized_hir_unit_, *line_subtype,
              semantic::vhdl::TypeForm::access)
        : nullptr;
    const auto line_binding = line_declaration
        ? hir_string_binding(*line_declaration, hir_process_scope_, true)
        : std::nullopt;
    const auto assigned_line = specialized_hir_unit_->find_expression(
        *statement->vhdl->value);
    if (line_subtype
        && compiler_owned_textio_line_type(
            *specialized_hir_unit_, *line_subtype,
            hir_process_scope_, line_type)
        && line_binding && line_binding->kind == HirStringBindingKind::local
        && line_binding->local && assigned_line
        && assigned_line->vhdl != nullptr
        && (assigned_line->vhdl->kind
                == semantic::vhdl::ExpressionKind::call
            // A function name without actuals is a call (9.3.4).
            || hir_vhdl_function_name(*statement->vhdl->value))) {
        if (assigned_line->vhdl->marker
            == support::ExpressionMarker::vhdl_new_qualified
            || assigned_line->vhdl->marker
                == support::ExpressionMarker::vhdl_null
            || assigned_line->vhdl->marker
                == support::ExpressionMarker::vhdl_new) {
            const auto value
                = lower_hir_vhdl_line_value(*statement->vhdl->value);
            if (value) {
                process_.operations.emplace_back(CopyStringRegister {
                    *line_binding->local, *value });
                return true;
            }
            if (assigned_line->vhdl->marker
                != support::ExpressionMarker::vhdl_new) {
                return false;
            }
        } else if (const auto value_subtype = hir_vhdl_expression_subtype(
                       *statement->vhdl->value);
                   value_subtype
                   && compiler_owned_textio_line_type(*specialized_hir_unit_,
                       *value_subtype, hir_process_scope_,
                       hir_vhdl_named_type(*specialized_hir_unit_,
                           *value_subtype, semantic::vhdl::TypeForm::access))
                   && can_lower_hir_string_expression(
                       *statement->vhdl->value, hir_process_scope_)) {
            // A function returning LINE (GETENV, TO_STRING of STD.ENV, a
            // user function, IEEE 1076-2019 16.5.6): its value is the
            // string the line designates.
            const auto value
                = lower_hir_string_expression(*statement->vhdl->value);
            if (!value) {
                return false;
            }
            process_.operations.emplace_back(CopyStringRegister {
                *line_binding->local, *value });
            return true;
        }
    }
    // LINE := LINE copies the access value (10.6.2.1): the target's view
    // takes the source's designated object; finish_hir_vhdl_line_bounds
    // copies the handle and bounds.
    if (line_binding && line_binding->kind == HirStringBindingKind::local
        && line_binding->local && assigned_line
        && assigned_line->vhdl != nullptr
        && assigned_line->vhdl->kind == semantic::vhdl::ExpressionKind::name
        && hir_vhdl_line_bounds(*statement->vhdl->target) != nullptr
        && hir_vhdl_line_bounds(*statement->vhdl->value) != nullptr) {
        const auto value = lower_hir_string_expression(*statement->vhdl->value);
        if (!value) {
            return false;
        }
        if (*value != *line_binding->local) {
            process_.operations.emplace_back(CopyStringRegister {
                *line_binding->local, *value });
        }
        return true;
    }
    const auto member = hir_vhdl_member_selection(
        *statement->vhdl->target);
    if (target->vhdl->kind
            == semantic::vhdl::ExpressionKind::name
        && !(member && member->access_object_root)) {
        const auto declaration_id = hir_target_declaration(
            *statement->vhdl->target);
        const auto binding = declaration_id
            ? hir_runtime_binding(
                  *declaration_id, hir_process_scope_, true)
            : std::nullopt;
        const auto subtype = hir_vhdl_expression_subtype(
            *statement->vhdl->target);
        const auto* type = subtype
            ? hir_vhdl_named_type(
                  *specialized_hir_unit_, *subtype,
                  semantic::vhdl::TypeForm::access)
            : nullptr;
        const auto assigned_expression
            = specialized_hir_unit_->find_expression(
                *statement->vhdl->value);
        const auto contextual_access_value
            = assigned_expression
                && assigned_expression->vhdl != nullptr
                && assigned_expression->vhdl->kind
                    == semantic::vhdl::ExpressionKind::call;
        if (type != nullptr && !contextual_access_value) {
            const auto assigned_subtype = hir_vhdl_expression_subtype(
                *statement->vhdl->value);
            const auto* assigned_type = assigned_subtype
                ? hir_vhdl_named_type(
                      *specialized_hir_unit_, *assigned_subtype,
                      semantic::vhdl::TypeForm::access)
                : nullptr;
            if (assigned_type != nullptr
                && assigned_type->id != type->id) {
                report(
                    "FSIM-ELAB-VHACCESS-020",
                    "VHDL access assignment requires the same nominal "
                    "access type or null",
                    assigned_expression
                            && assigned_expression->vhdl != nullptr
                        ? hir_source_span(
                              assigned_expression->vhdl->source)
                        : hir_source_span(statement->vhdl->source));
                return true;
            }
        }
        const auto contextual_allocator
            = assigned_expression && assigned_expression->vhdl != nullptr
            && assigned_expression->vhdl->kind
                == semantic::vhdl::ExpressionKind::call
            && (assigned_expression->vhdl->marker
                == support::ExpressionMarker::vhdl_new
                || assigned_expression->vhdl->marker
                    == support::ExpressionMarker::vhdl_new_qualified);
        const auto assigned = contextual_allocator
            ? lower_hir_vhdl_access_expression(
                  *statement->vhdl->value, 32U,
                  subtype ? &*subtype : nullptr)
            : lower_hir_expression(*statement->vhdl->value, 32U);
        // An access value of a protected type keys that type's pool, which
        // keeps every object it allocates.
        if (type != nullptr
            && hir_vhdl_designated_protected_type(*type) != nullptr) {
            if (!binding || !binding->local || !assigned) {
                return false;
            }
            process_.operations.emplace_back(CopyRegister {
                *binding->local, *assigned });
            return true;
        }
        auto* heap = type != nullptr
            ? hir_vhdl_access_heap(
                  *type, hir_source_span(target->vhdl->source),
                  subtype ? &*subtype : nullptr)
            : nullptr;
        // A shared variable of the access type holds its value as a
        // design object (IEEE 1076-2008 6.4.2.4).
        if (binding && !binding->local && binding->signal && heap != nullptr
            && heap->shared_objects && assigned) {
            process_.operations.emplace_back(
                WriteBlocking { *binding->signal, *assigned });
            return true;
        }
        if (!binding || !binding->local || type == nullptr
            || heap == nullptr || !assigned) {
            return false;
        }
        if (subtype) {
            emit_hir_vhdl_access_subtype_check(*subtype, *assigned,
                hir_source_span(statement->vhdl->source));
        }
        const auto released = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(CopyRegister {
            released, *binding->local });
        process_.operations.emplace_back(CopyRegister {
            *binding->local, *assigned });
        emit_hir_vhdl_access_reclamation(
            *type, *heap, released);
        return true;
    }
    const bool implicit_access_member
        = member && member->access_object_root;
    const auto dereference_id = member && member->root.valid()
        ? member->root
        : *statement->vhdl->target;
    const auto dereference = specialized_hir_unit_->find_expression(
        dereference_id);
    if (!implicit_access_member
        && (!dereference || dereference->vhdl == nullptr
            || dereference->vhdl->kind
                != semantic::vhdl::ExpressionKind::call
            || dereference->vhdl->marker
                != support::ExpressionMarker::vhdl_dereference
            || dereference->vhdl->operands.size() != 1U)) {
        return false;
    }
    std::optional<semantic::vhdl::SubtypeIndication> subtype;
    std::optional<RegisterId> handle;
    if (implicit_access_member) {
        const auto declaration = specialized_hir_unit_->find_declaration(
            member->declaration);
        const auto binding = hir_runtime_binding(
            member->declaration, hir_process_scope_, true);
        const auto declaration_subtype
            = declaration && declaration->vhdl != nullptr
                    && declaration->vhdl->subtype
            ? declaration->vhdl->subtype
            : std::nullopt;
        subtype = member->root.valid()
            ? hir_vhdl_expression_subtype(member->root)
            : declaration_subtype;
        handle = member->root.valid()
            ? lower_hir_expression(member->root, 32U)
            : binding && binding->local
                ? binding->local
                : std::nullopt;
        if (!handle && !member->root.valid() && binding && binding->signal) {
            const auto value = allocate_register(
                32U, frontend::ValueDomain::Bit2);
            process_.operations.emplace_back(ReadSignal {
                value, *binding->signal });
            handle = value;
        }
    } else {
        const auto prefix = dereference->vhdl->operands.front();
        subtype = hir_vhdl_expression_subtype(prefix);
        // `l.all := "..."` on a STD.TEXTIO LINE held as a string replaces
        // the designated STRING (IEEE 1076-2008 10.6.2.1, 16.4).
        const auto textio_declaration = hir_target_declaration(prefix);
        const auto textio_binding = textio_declaration
            ? hir_string_binding(
                  *textio_declaration, hir_process_scope_, true)
            : std::nullopt;
        if (!member && subtype
            && compiler_owned_textio_line_type(*specialized_hir_unit_,
                *subtype, hir_process_scope_,
                hir_vhdl_named_type(*specialized_hir_unit_, *subtype,
                    semantic::vhdl::TypeForm::access))
            && textio_binding
            && textio_binding->kind == HirStringBindingKind::local
            && textio_binding->local) {
            const auto text = lower_hir_string_expression(
                *statement->vhdl->value);
            if (!text) {
                return false;
            }
            process_.operations.emplace_back(CopyStringRegister {
                *textio_binding->local, *text });
            return true;
        }
        handle = lower_hir_expression(prefix, 32U);
    }
    const auto* type = subtype
        ? hir_vhdl_named_type(
              *specialized_hir_unit_, *subtype,
              semantic::vhdl::TypeForm::access)
        : nullptr;
    if (type == nullptr || !type->designated_subtype) {
        report(
            "FSIM-ELAB-VHACCESS-014",
            "a VHDL dereference target requires an access-typed prefix",
            hir_source_span(target->vhdl->source));
        return true;
    }
    auto* heap = hir_vhdl_access_heap(
        *type, hir_source_span(target->vhdl->source),
        subtype ? &*subtype : nullptr);
    // A whole STRING object takes a value of its own length (10.6.2.1);
    // a shaped one took it above.
    if (heap != nullptr && !heap->shaped && !member && handle
        && heap->designated_subtype.domain
            == semantic::vhdl::ValueDomain::string) {
        const auto type_designated = hir_effective_vhdl_subtype(
            *type->designated_subtype);
        const auto text = lower_hir_string_expression(
            *statement->vhdl->value,
            type_designated ? &*type_designated : nullptr);
        if (!text) {
            return false;
        }
        const auto span = hir_source_span(target->vhdl->source);
        emit_hir_vhdl_access_live_check(*heap, *handle, span);
        const auto current = allocate_string_register();
        process_.operations.emplace_back(ContainerStringRead {
            current, heap->objects, *handle, false, false, false, { } });
        const auto current_length = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(
            StringLength { current_length, current });
        const auto value_length = allocate_register(
            32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(
            StringLength { value_length, *text });
        const auto same_length = allocate_register(
            1U, frontend::ValueDomain::Boolean);
        process_.operations.emplace_back(Binary {
            BinaryOperator::equal, same_length, current_length,
            value_length });
        process_.operations.emplace_back(Assert {
            same_length,
            "VHDL STRING object assignment value does not have the object's length",
            AssertionSeverity::failure,
            runtime_source_location(span),
            runtime::simir::RunTimeCheck::length,
        });
        process_.operations.emplace_back(ContainerStringWrite {
            heap->objects, *handle, *text, false, false, false, { } });
        return true;
    }
    // The object's shape is the heap's designated subtype (5.4.2).
    const auto designated = heap != nullptr
        ? heap->designated_subtype
        : hir_effective_vhdl_subtype(*type->designated_subtype)
              .value_or(*type->designated_subtype);
    const auto width = vhdl_subtype_width(designated);
    const auto assignment_width = member
        ? std::optional { member->width }
        : width;
    const auto* access_member_type = member
        ? hir_vhdl_named_type(
              *specialized_hir_unit_, member->subtype,
              semantic::vhdl::TypeForm::access)
        : nullptr;
    const auto input = specialized_hir_unit_->find_expression(
        *statement->vhdl->value);
    const bool contextual_allocator = access_member_type != nullptr
        && input && input->vhdl != nullptr
        && input->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && (input->vhdl->marker == support::ExpressionMarker::vhdl_new
            || input->vhdl->marker
                == support::ExpressionMarker::vhdl_new_qualified);
    const bool null_assignment = input && input->vhdl != nullptr
        && input->vhdl->kind == semantic::vhdl::ExpressionKind::call
        && input->vhdl->marker == support::ExpressionMarker::vhdl_null;
    if (access_member_type != nullptr
        && !contextual_allocator && !null_assignment) {
        const auto assigned_subtype = hir_vhdl_expression_subtype(
            *statement->vhdl->value);
        const auto* assigned_type = assigned_subtype
            ? hir_vhdl_named_type(
                  *specialized_hir_unit_, *assigned_subtype,
                  semantic::vhdl::TypeForm::access)
            : nullptr;
        if (assigned_type != nullptr
            && assigned_type->id != access_member_type->id) {
            report(
                "FSIM-ELAB-VHACCESS-020",
                "VHDL access assignment requires the same nominal "
                "access type or null",
                input && input->vhdl != nullptr
                    ? hir_source_span(input->vhdl->source)
                    : hir_source_span(statement->vhdl->source));
            return true;
        }
    }
    auto value = !assignment_width
        ? std::optional<RegisterId> { }
        : input && input->vhdl != nullptr
                && input->vhdl->kind
                    == semantic::vhdl::ExpressionKind::aggregate
                && !member
        ? lower_hir_vhdl_aggregate(
              *statement->vhdl->value, *width, &designated)
        : contextual_allocator
        ? lower_hir_vhdl_access_expression(
              *statement->vhdl->value, *assignment_width,
              &member->subtype)
        : lower_hir_expression(
              *statement->vhdl->value, *assignment_width);
    if (heap == nullptr || !width || !assignment_width
        || !handle || !value) {
        return false;
    }
    if (register_width(*value) != *assignment_width) {
        value = resize_register(
            *value, *assignment_width,
            member ? member->signed_value : designated.signed_value);
    }
    const auto assignment_domain = member
        ? member->domain
        : vhdl_value_domain(designated.domain);
    if (register_domain(*value) != assignment_domain) {
        if (is_two_state_domain(assignment_domain)
            && !is_two_state_domain(register_domain(*value))) {
            value = convert_to_two_state(*value);
        } else {
            const auto converted = allocate_register(
                *assignment_width, assignment_domain);
            process_.operations.emplace_back(CopyRegister {
                converted, *value });
            value = converted;
        }
    }
    emit_hir_vhdl_access_live_check(
        *heap, *handle, hir_source_span(target->vhdl->source));
    if (member) {
        if (member->offset > *width
            || member->width > *width - member->offset
            || member->offset
                > std::numeric_limits<std::uint32_t>::max()) {
            return false;
        }
        const auto current = allocate_register(
            *width, vhdl_value_domain(designated.domain));
        process_.operations.emplace_back(ContainerRead {
            current, heap->objects, *handle, false });
        const auto updated = allocate_register(
            *width, vhdl_value_domain(designated.domain));
        process_.operations.emplace_back(Insert {
            updated,
            current,
            *value,
            static_cast<std::uint32_t>(member->offset),
        });
        value = updated;
    }
    process_.operations.emplace_back(ContainerWrite {
        heap->objects, *handle, *value, false });
    return true;
}

bool Lowerer::lower_hir_vhdl_access_deallocation(
    const semantic::StatementId statement_id)
{
    const auto statement = specialized_hir_unit_->find_statement(
        statement_id);
    if (!statement || statement->vhdl == nullptr
        || statement->vhdl->procedure_arguments.size() != 1U) {
        return false;
    }
    const auto actual = statement->vhdl->procedure_arguments.front().actual;
    const auto declaration_id = hir_target_declaration(actual);
    if (const auto line = declaration_id
            ? hir_string_binding(*declaration_id, hir_process_scope_, true)
            : std::nullopt;
        line && line->local) {
        // DEALLOCATE of a std.textio LINE: its designated object ceases to
        // exist and the LINE becomes null (IEEE 1076-2008 5.4.3); the view of
        // null is empty, 1, ascending. Other LINEs designating the object
        // keep a deallocated access value.
        process_.operations.emplace_back(
            LoadStringConstant { *line->local, std::string { } });
        if (const auto bounds = hir_vhdl_line_bounds_.find(*line->local);
            bounds != hir_vhdl_line_bounds_.end() && bounds->second.handle) {
            const auto view = bounds->second;
            erase_hir_vhdl_line_object(*view.handle);
            process_.operations.emplace_back(LoadConstant {
                *view.handle, unsigned_value(0U, 32U) });
            process_.operations.emplace_back(CopyRegister { view.left,
                load_integer(1, 32U, frontend::ValueDomain::Integer) });
            process_.operations.emplace_back(CopyRegister { view.descending,
                load_integer(0, 1U, frontend::ValueDomain::Bit2) });
        }
        return true;
    }
    const auto binding = declaration_id
        ? hir_runtime_binding(*declaration_id, hir_process_scope_, true)
        : std::nullopt;
    const auto subtype = hir_vhdl_expression_subtype(actual);
    const auto* type = subtype
        ? hir_vhdl_named_type(
              *specialized_hir_unit_, *subtype,
              semantic::vhdl::TypeForm::access)
        : nullptr;
    // The actual may be a part of an object (a record element `c.p`, an
    // element `a(i)`, an element of a designated object `p.all.next`; 8.1,
    // 8.3, 8.4): the access value released is that part's, and only that
    // part becomes null (5.4.3).
    const auto actual_expression
        = specialized_hir_unit_->find_expression(actual);
    const bool part = !(actual_expression
        && actual_expression->vhdl != nullptr
        && actual_expression->vhdl->kind
            == semantic::vhdl::ExpressionKind::name
        && hir_vhdl_stored_suffixes(*actual_expression->vhdl).empty());
    if ((part
            ? hir_expression_width(actual, hir_process_scope_)
                != std::optional<std::size_t> { 32U }
            : !binding || !binding->local)
        || type == nullptr || !type->designated_subtype) {
        report(
            "FSIM-ELAB-VHACCESS-022",
            "VHDL access deallocation requires a writable access variable",
            hir_source_span(statement->vhdl->source));
        return true;
    }
    const auto write_null = [&]() -> bool {
        if (!part) {
            process_.operations.emplace_back(LoadConstant {
                *binding->local, unsigned_value(0U, 32U) });
            return true;
        }
        return lower_hir_packed_copy_out(actual,
            load_constant(unsigned_value(0U, 32U),
                frontend::ValueDomain::Bit2));
    };
    if (hir_vhdl_designated_protected_type(*type) != nullptr) {
        // The designated object ceases to exist and the variable becomes
        // null (IEEE 1076-2008 5.4.3); a stale access value is erroneous.
        return write_null();
    }
    // Deallocating a null handle is legal before any allocation has occurred
    // (and process declarations may allocate later in source order). Create
    // the empty heap here so the same runtime container is shared with those
    // later allocations.
    auto* heap = hir_vhdl_access_heap(
        *type, hir_source_span(statement->vhdl->source), &*subtype);
    if (heap == nullptr) {
        return false;
    }
    std::optional<RegisterId> released;
    if (part) {
        released = lower_hir_expression(actual, 32U);
        if (!released) {
            return false;
        }
    } else {
        released = allocate_register(32U, frontend::ValueDomain::Bit2);
        process_.operations.emplace_back(CopyRegister {
            *released, *binding->local });
    }
    if (type->deallocate_releases_storage) {
        process_.operations.emplace_back(DeleteContainer {
            heap->objects, *released, false });
    }
    if (!write_null()) {
        return false;
    }
    emit_hir_vhdl_access_reclamation(
        *type, *heap, *released);
    return true;
}

bool Lowerer::is_hir_vhdl_physical_expression(
    const semantic::ExpressionId expression_id) const
{
    const auto expression = specialized_hir_unit_ != nullptr
        ? specialized_hir_unit_->find_expression(expression_id)
        : std::nullopt;
    return expression && expression->vhdl != nullptr
        && expression->vhdl->kind
            == semantic::vhdl::ExpressionKind::call
        && expression->vhdl->marker == support::ExpressionMarker::vhdl_physical;
}

std::optional<Lowerer::HirVhdlPhysicalUnit>
Lowerer::hir_vhdl_stored_physical_unit(
    const semantic::vhdl::Expression& literal,
    const std::string_view unit_name,
    const std::size_t expected_width) const
{
    const auto& type = literal.type;
    if (type.kind == semantic::vhdl::TypeIdentity::Kind::declared) {
        if (const auto found = physical_unit_in_type(
                *specialized_hir_unit_, type.declared, unit_name,
                expected_width, literal.resolved_declaration)) {
            return HirVhdlPhysicalUnit { found->first, found->second };
        }
    } else if (((type.kind == semantic::vhdl::TypeIdentity::Kind::standard
                    && type.standard == support::StandardDeclaration::time)
                   || literal.resolved_standard
                       == support::StandardDeclaration::time)
        && (expected_width == 0U || expected_width == 64U)) {
        if (const auto femtoseconds
            = support::vhdl_time_unit_femtoseconds(unit_name)) {
            return HirVhdlPhysicalUnit {
                64U, static_cast<std::int64_t>(*femtoseconds) };
        }
    }
    return std::nullopt;
}

std::optional<RegisterId> Lowerer::lower_hir_vhdl_physical_expression(
    const semantic::ExpressionId expression_id,
    const std::size_t expected_width)
{
    const auto expression = specialized_hir_unit_->find_expression(
        expression_id);
    if (!expression || expression->vhdl == nullptr
        || expression->vhdl->operands.size() != 1U
        || (expected_width != 0U && expected_width != 32U
            && expected_width != 64U)) {
        return std::nullopt;
    }
    // A physical literal's unit is selected by the literal's type (IEEE
    // 1076-2019 5.2.4, 9.3.2, 12.5): an analyzed unit stores that type on
    // the literal, so the unit is read from it, never looked up by its
    // spelling. A STANDARD TIME literal (16.3) takes the unit's value from
    // the STD.STANDARD catalog row (declared units: the declaring type).
    const std::string_view unit_name { expression->vhdl->marker_argument };
    const auto stored_unit = hir_vhdl_stored_physical_unit(
        *expression->vhdl, unit_name, expected_width);
    // The stored type is the whole answer (a unit of another width does
    // not fit, 5.2.4).
    const auto& unit = stored_unit;
    std::optional<std::int64_t> value;
    const auto magnitude_expression = specialized_hir_unit_->find_expression(
        expression->vhdl->operands.front());
    if (unit && unit->scale > 0 && magnitude_expression
        && magnitude_expression->vhdl != nullptr
        && magnitude_expression->vhdl->kind
            == semantic::vhdl::ExpressionKind::real_literal) {
        const auto rounded = semantic::detail::decimal_physical_magnitude(
            magnitude_expression->vhdl->text,
            static_cast<std::uint64_t>(unit->scale));
        if (rounded
            && *rounded <= static_cast<std::uint64_t>(
                std::numeric_limits<std::int64_t>::max())) {
            // decimal_physical_magnitude already multiplies by the unit's
            // scale and rounds to the primary unit.
            value = static_cast<std::int64_t>(*rounded);
        }
    } else {
        const auto magnitude
            = specialized_hir_unit_->evaluate_integral_expression(
                expression->vhdl->operands.front());
        if (unit && magnitude) {
            const auto scale = unit->scale;
            if (scale > 0
                && !(*magnitude > 0
                    && *magnitude
                        > std::numeric_limits<std::int64_t>::max() / scale)
                && !(*magnitude < 0
                    && *magnitude
                        < std::numeric_limits<std::int64_t>::min() / scale)) {
                value = *magnitude * scale;
            }
        }
    }
    if (!unit || !value) {
        report(
            "FSIM-ELAB-VHPHYSICAL-006",
            "invalid physical literal unit or magnitude",
            hir_source_span(expression->vhdl->source));
        return std::nullopt;
    }
    const auto width = unit->width != 0U ? unit->width : std::size_t { 64U };
    if (width == 32U
        && (*value < std::numeric_limits<std::int32_t>::min()
            || *value > std::numeric_limits<std::int32_t>::max())) {
        report(
            "FSIM-ELAB-VHPHYSICAL-006",
            "physical literal exceeds its bounded runtime representation",
            hir_source_span(expression->vhdl->source));
        return std::nullopt;
    }
    const auto result = load_constant(
        unsigned_value(static_cast<std::uint64_t>(*value), width),
        frontend::ValueDomain::Integer);
    return result;
}

} // namespace fsim::elaboration
