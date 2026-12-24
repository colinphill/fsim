// SPDX-License-Identifier: Apache-2.0
//
// The subtype of an object prefix (IEEE 1076-2019 16.2.2, 16.2.3): a
// subtype indication written `O'SUBTYPE`, `O'ELEMENT`, `O'INDEX`, ...,
// whose type mark name analysis resolved to an object (or a record element
// of one, 8.3), denotes that object's subtype. The HIR builder writes such
// an indication with its prefix as the written type mark only; this
// producer gives it the object's subtype once the mark is analyzed. The
// result names the object's type mark, so a 4.4/4.9 copy maps it like any
// written mark (an object of a formal generic type: the actual's subtype).

#include "fsim/semantic/vhdl_subtype_marks.hpp"
#include "compiled_design_vhdl_analysis_internal.hpp"

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/expression_marker.hpp"
#include "fsim/support/symbol.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_standard_declaration.hpp"

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace fsim::semantic::vhdl_names {
namespace {

using SD = support::StandardDeclaration;
using vhdl::ElementConstraint;
using vhdl::RangeConstraint;
using vhdl::SubtypeIndication;

[[nodiscard]] bool has_index_constraint(const std::vector<RangeConstraint>& constraints)
{
    return std::ranges::any_of(constraints, [](const RangeConstraint& range) {
        return range.kind == vhdl::RangeKind::array_index;
    });
}

[[nodiscard]] bool compiler_owned_standard_array(const vhdl::BuiltinTypeIdentity type) noexcept
{
    using B = vhdl::BuiltinTypeIdentity;
    return type == B::std_standard_string || type == B::std_standard_bit_vector
        || type == B::std_standard_boolean_vector || type == B::std_standard_integer_vector
        || type == B::std_standard_real_vector || type == B::std_standard_time_vector;
}

class ObjectSubtypes {
public:
    explicit ObjectSubtypes(CompiledDesign& design)
        : design_(design)
    {
    }

    /// Gives `indication` the subtype of the object its written type mark
    /// denotes; false when the mark denotes no object.
    bool complete(SubtypeIndication& indication, const ScopeId scope, const OriginId origin,
        const int depth = 0)
    {
        // O'SUBTYPE is the subtype of O itself (16.2.2): its marker only
        // told analysis that the written mark is the attribute's prefix
        // (6.3); no later reader applies it.
        if (indication.predefined_attribute == vhdl::PredefinedAttribute::subtype) {
            indication.predefined_attribute.reset();
        }
        if (depth > 64 || !indication.written_type_mark) {
            return false;
        }
        const auto& mark = *indication.written_type_mark;
        const auto* const object = object_of(mark);
        if (object == nullptr) {
            return false;
        }
        // The object's own subtype may be an object prefix too
        // (`variable b : a'subtype; variable c : b'subtype`).
        complete_declaration(*object, depth + 1);
        const auto* const completed = design_.vhdl_hir.find_declaration(object->id);
        SubtypeIndication base;
        if (!subtype_of(*completed, base, depth + 1)
            || !select_elements(base, mark, *completed)) {
            return false;
        }
        // The indication is then written as the object's subtype is: its
        // type mark is the object's (a copy maps it like any mark, 4.4/4.9);
        // a subtype without a written mark keeps the prefix.
        SubtypeIndication result = std::move(base);
        if (!result.written_type_mark) {
            result.written_type_mark = indication.written_type_mark;
        }
        result.predefined_attribute = indication.predefined_attribute;
        result.predefined_attribute_dimension = indication.predefined_attribute_dimension;
        // An index range the object's subtype leaves open is the object's
        // own range (16.2.2: O'SUBTYPE is fully constrained): O'RANGE(d),
        // made once; a copy keeps its copied ranges.
        if (!has_index_constraint(result.constraints)) {
            if (has_index_constraint(indication.constraints)) {
                for (const auto& range : indication.constraints) {
                    if (range.kind == vhdl::RangeKind::array_index) {
                        result.constraints.push_back(range);
                    }
                }
                result.unconstrained = false;
                result.executable_width.reset();
            } else if (const auto count = open_dimensions(result); count != 0U) {
                const auto prefix = [&] { return name_expression(mark, scope, origin); };
                append_ranges(result.constraints, prefix, count, scope, origin, mark.source);
                result.unconstrained = false;
                result.executable_width.reset();
            } else if (formal_generic_type(result)) {
                // A formal generic type has no index ranges to leave open
                // until a copy (4.4, 4.9) maps it to its actual's subtype
                // (6.5.3): the copy's O then constrains them.
                result.object_subtype_prefix = mark;
            }
        }
        for (const auto& constraint : indication.element_constraints) {
            if (std::ranges::find(result.element_constraints, constraint)
                == result.element_constraints.end()) {
                result.element_constraints.push_back(constraint);
            }
        }
        element_ranges(result, mark, scope, origin);
        // O'ELEMENT, O'INDEX(d), O'DESIGNATED_SUBTYPE (16.2.3) is the
        // subtype the attribute selects from the object's subtype, written
        // as that subtype's own indication: no reader applies the attribute.
        if (result.predefined_attribute) {
            if (auto selected = select(result)) {
                indication = std::move(*selected);
                return true;
            }
        }
        indication = std::move(result);
        return true;
    }

    /// Completes the subtype indication of a declaration in place.
    void complete_declaration(const vhdl::Declaration& declaration, const int depth)
    {
        if (!declaration.subtype || !declaration.subtype->written_type_mark
            || object_of(*declaration.subtype->written_type_mark) == nullptr) {
            return;
        }
        const auto* const found = design_.vhdl_hir.find_declaration(declaration.id);
        if (found == nullptr) {
            return;
        }
        auto& stored = design_.vhdl_hir.mutable_declarations()[static_cast<std::size_t>(
            found - design_.vhdl_hir.declarations().data())];
        if (!active_.insert(stored.id.value()).second) {
            return;
        }
        auto subtype = *stored.subtype;
        if (complete(subtype, stored.scope, stored.origin, depth)) {
            design_.vhdl_hir.mutable_declarations()[static_cast<std::size_t>(
                found - design_.vhdl_hir.declarations().data())]
                .subtype = std::move(subtype);
        }
        active_.erase(stored.id.value());
    }

    /// Whether the subtype's written mark denotes a formal generic type
    /// (6.5.3).
    [[nodiscard]] bool formal_generic_type(const SubtypeIndication& subtype) const
    {
        if (!subtype.written_type_mark || !subtype.written_type_mark->selected) {
            return false;
        }
        const auto* const declaration
            = design_.vhdl_hir.find_declaration(*subtype.written_type_mark->selected);
        return declaration != nullptr
            && declaration->form == vhdl::DeclarationForm::generic_type;
    }

    /// Appends the expressions made by complete() to the HIR.
    void publish()
    {
        if (created_.empty()) {
            return;
        }
        auto& expressions = design_.vhdl_hir.mutable_expressions();
        for (auto& expression : created_) {
            expressions.push_back(std::move(expression));
        }
        created_.clear();
        design_.vhdl_hir.note_structure_changed();
    }

private:
    /// The object (or alias of an object) a written mark denotes.
    [[nodiscard]] const vhdl::Declaration* object_of(const vhdl::Name& mark) const
    {
        if (!mark.analyzed || !mark.selected) {
            return nullptr;
        }
        const auto* const found = design_.vhdl_hir.find_declaration(*mark.selected);
        if (found == nullptr) {
            return nullptr;
        }
        if (found->subtype
            && (vhdl::is_value_object_form(found->form)
                || found->form == vhdl::DeclarationForm::file)) {
            return found;
        }
        // An object alias, with a subtype indication or without one (6.6.2:
        // its subtype is then the subtype of the object its name denotes).
        if (found->form == vhdl::DeclarationForm::alias && !found->alias_signature
            && !found->declared_type
            && (found->subtype || aliased_object(*found) != nullptr)) {
            return found;
        }
        return nullptr;
    }

    /// The object (or object alias) an object alias without a subtype
    /// indication names (6.6.2) when its name denotes that whole object or
    /// a record element of it (8.3); none for an indexed name or a slice,
    /// whose subtype is not decided here.
    [[nodiscard]] const vhdl::Declaration* aliased_object(const vhdl::Declaration& alias) const
    {
        if (alias.subtype || !alias.alias_target || !alias.alias_target->analyzed
            || !alias.alias_target->selected) {
            return nullptr;
        }
        if (alias.initializer) {
            const auto* const named = design_.vhdl_hir.find_expression(*alias.initializer);
            if (named == nullptr || named->kind != vhdl::ExpressionKind::name) {
                return nullptr;
            }
        }
        const auto* const target = design_.vhdl_hir.find_declaration(*alias.alias_target->selected);
        if (target == nullptr || target->id == alias.id) {
            return nullptr;
        }
        if (vhdl::is_value_object_form(target->form) || target->form == vhdl::DeclarationForm::file
            || (target->form == vhdl::DeclarationForm::alias && !target->alias_signature
                && !target->declared_type)) {
            return target;
        }
        return nullptr;
    }

    /// The subtype of `object` (16.2.2 O'SUBTYPE): its own subtype
    /// indication, or, for an object alias without one, the subtype of the
    /// object (or record element of it) the alias name denotes (6.6.2).
    bool subtype_of(const vhdl::Declaration& object, SubtypeIndication& result, const int depth)
    {
        if (object.subtype) {
            result = *object.subtype;
            return true;
        }
        const auto* const target = depth > 64 ? nullptr : aliased_object(object);
        if (target == nullptr) {
            return false;
        }
        complete_declaration(*target, depth + 1);
        const auto* const completed = design_.vhdl_hir.find_declaration(target->id);
        return subtype_of(*completed, result, depth + 1)
            && select_elements(result, *object.alias_target, *completed);
    }

    /// The type an indication's mark denotes: the declared type of the
    /// declaration its analyzed written mark selects (6.3), else the
    /// builder's target.
    [[nodiscard]] TypeId target_of(const SubtypeIndication& subtype) const
    {
        if (subtype.written_type_mark && subtype.written_type_mark->analyzed
            && subtype.written_type_mark->selected
            && subtype.written_type_mark->selected_parts == 0U) {
            if (const auto* const declaration
                = design_.vhdl_hir.find_declaration(*subtype.written_type_mark->selected);
                declaration != nullptr && declaration->declared_type
                && !vhdl::is_value_object_form(declaration->form)) {
                return *declaration->declared_type;
            }
        }
        return subtype.type_mark.target;
    }

    [[nodiscard]] const vhdl::TypeDefinition* definition_of(
        const SubtypeIndication& subtype, const vhdl::TypeForm form) const
    {
        std::unordered_set<std::uint32_t> visited;
        for (auto id = target_of(subtype); id.valid() && visited.insert(id.value()).second;) {
            const auto* const definition = design_.vhdl_hir.find_type(id);
            if (definition == nullptr) {
                return nullptr;
            }
            if (definition->form == form) {
                return definition;
            }
            id = definition->base.type_mark.target;
        }
        return nullptr;
    }

    /// The subtype the attribute of `full` (the object's fully constrained
    /// subtype) selects; none when it is not decided here (a dimension
    /// that is no literal, an index of a discrete-range dimension): the
    /// attribute then stays on the indication.
    [[nodiscard]] std::optional<SubtypeIndication> select(const SubtypeIndication& full) const
    {
        std::size_t dimension = 1U;
        if (full.predefined_attribute_dimension) {
            const auto* const value
                = design_.vhdl_hir.find_expression(*full.predefined_attribute_dimension);
            if (value == nullptr || value->kind != vhdl::ExpressionKind::integer_literal
                || value->text.empty()
                || !std::ranges::all_of(value->text, [](const char c) { return c >= '0' && c <= '9'; })) {
                return std::nullopt;
            }
            dimension = static_cast<std::size_t>(std::stoull(value->text));
            if (dimension == 0U) {
                return std::nullopt;
            }
        }
        const auto* const interface = interface_array(full);
        const auto standard = full.written_type_mark && full.written_type_mark->analyzed
                && !full.written_type_mark->selected
            ? standard_array_parts(full.written_type_mark->standard)
            : std::pair { SD::none, SD::none };
        switch (*full.predefined_attribute) {
        case vhdl::PredefinedAttribute::element:
            if (const auto* const array = definition_of(full, vhdl::TypeForm::array);
                array != nullptr && array->element_subtype) {
                return vhdl::constrained_element_subtype(full, "", *array->element_subtype);
            }
            if (interface != nullptr && !interface->subtype->unspecified_components.empty()) {
                return interface->subtype->unspecified_components.back();
            }
            if (standard.first != SD::none) {
                return standard_subtype(standard.first);
            }
            return std::nullopt;
        case vhdl::PredefinedAttribute::index: {
            std::optional<SubtypeIndication> selected;
            if (const auto* const array = definition_of(full, vhdl::TypeForm::array)) {
                if (dimension > array->array_dimensions.size()) {
                    return std::nullopt;
                }
                const auto& index = array->array_dimensions[dimension - 1U];
                if (index.implied_index_subtype || !index.index_subtype.analyzed) {
                    return std::nullopt;
                }
                selected = named_subtype(index.index_subtype);
            } else if (interface != nullptr) {
                const auto& parts = interface->subtype->unspecified_components;
                if (dimension >= parts.size()) {
                    return std::nullopt;
                }
                selected = parts[dimension - 1U];
            } else if (standard.second != SD::none && dimension == 1U) {
                selected = standard_subtype(standard.second);
            } else {
                return std::nullopt;
            }
            // Constrained by the object's range of that dimension.
            std::size_t position { };
            for (const auto& range : full.constraints) {
                if (range.kind != vhdl::RangeKind::array_index) {
                    continue;
                }
                if (++position == dimension) {
                    auto discrete = range;
                    discrete.kind = vhdl::RangeKind::discrete;
                    selected->constraints = { discrete };
                    selected->unconstrained = false;
                }
            }
            return selected;
        }
        case vhdl::PredefinedAttribute::designated_subtype:
            if (const auto* const access = definition_of(full, vhdl::TypeForm::access);
                access != nullptr && access->designated_subtype) {
                return *access->designated_subtype;
            }
            return std::nullopt;
        default:
            return std::nullopt;
        }
    }

    /// The indication of a subtype a name denotes (the index subtype name of
    /// an array type definition, analyzed).
    [[nodiscard]] SubtypeIndication named_subtype(const vhdl::Name& name) const
    {
        SubtypeIndication result;
        result.type_mark.spelling = name.spelling;
        result.type_mark.source = name.source;
        if (name.selected) {
            if (const auto* const declaration = design_.vhdl_hir.find_declaration(*name.selected);
                declaration != nullptr && declaration->declared_type) {
                result.type_mark.target = *declaration->declared_type;
            }
        }
        result.written_type_mark = name;
        return result;
    }

    /// A STD.STANDARD subtype (16.3) as analysis names it: a stored row.
    [[nodiscard]] static SubtypeIndication standard_subtype(const SD row)
    {
        return vhdl::standard_subtype(row);
    }

    /// The element type and index subtype of a STD.STANDARD array (16.3).
    [[nodiscard]] static std::pair<SD, SD> standard_array_parts(const SD row) noexcept
    {
        switch (row) {
        case SD::string: return { SD::character, SD::positive };
        case SD::bit_vector: return { SD::bit, SD::natural };
        case SD::boolean_vector: return { SD::boolean, SD::natural };
        case SD::integer_vector: return { SD::integer, SD::natural };
        case SD::real_vector: return { SD::real, SD::natural };
        case SD::time_vector: return { SD::time, SD::natural };
        default: return { SD::none, SD::none };
        }
    }

    /// The parts after the object's designator select record elements of
    /// it (8.3: `r.f'SUBTYPE`), with the element constraints written for
    /// them on the way.
    bool select_elements(SubtypeIndication& current, const vhdl::Name& mark,
        const vhdl::Declaration& object) const
    {
        const auto parts = selected_parts(mark);
        const auto designator = support::vhdl_symbol(
            !object.spelling.empty() && support::is_extended_vhdl_identifier(object.spelling)
                ? std::string_view { object.spelling }
                : std::string_view { object.name });
        std::size_t consumed = parts.size();
        for (std::size_t index { }; index < parts.size(); ++index) {
            if (parts[index] == designator) {
                consumed = index + 1U;
                break;
            }
        }
        for (auto index = consumed; index < parts.size(); ++index) {
            const auto* const record = definition_of(current, vhdl::TypeForm::record);
            if (record == nullptr) {
                return false;
            }
            // 8.3: the element whose identifier has the suffix's lexical
            // identity (15.4.3); a constraint step names it the same way.
            const auto* const element = elements_.find(*record, parts[index]);
            if (element == nullptr) {
                return false;
            }
            auto element_subtype = element->subtype;
            for (const auto& constraint : current.element_constraints) {
                if (constraint.path.empty()
                    || !vhdl::step_names_element(constraint.path.front(), *element)) {
                    continue;
                }
                if (constraint.path.size() == 1U) {
                    element_subtype.constraints = constraint.constraints;
                    element_subtype.unconstrained = false;
                } else {
                    auto nested = constraint;
                    nested.path.erase(nested.path.begin());
                    element_subtype.element_constraints.push_back(std::move(nested));
                }
            }
            current = std::move(element_subtype);
        }
        return true;
    }

    /// The index ranges an array subtype leaves open: all dimensions of an
    /// unconstrained array type (5.3.2.2), none of a constrained one.
    [[nodiscard]] std::size_t open_dimensions(const SubtypeIndication& subtype) const
    {
        if (has_index_constraint(subtype.constraints)) {
            return 0U;
        }
        std::unordered_set<std::uint32_t> visited;
        for (auto id = target_of(subtype); id.valid() && visited.insert(id.value()).second;) {
            const auto* const definition = design_.vhdl_hir.find_type(id);
            if (definition == nullptr) {
                break;
            }
            if (definition->form == vhdl::TypeForm::array) {
                return std::ranges::all_of(definition->array_dimensions,
                           [](const vhdl::ArrayDimension& dimension) {
                               return !dimension.constraint;
                           })
                    ? definition->array_dimensions.size()
                    : 0U;
            }
            if (has_index_constraint(definition->base.constraints)) {
                return 0U;
            }
            id = definition->base.type_mark.target;
        }
        // An array interface type (5.8.8) is unconstrained in every index.
        if (const auto* const interface = interface_array(subtype)) {
            return interface->subtype->unspecified_array_index_count;
        }
        if (!target_of(subtype).valid()
            && (subtype.unconstrained || compiler_owned_standard_array(subtype.builtin_type)
                || standard_array_parts(subtype.written_type_mark ? subtype.written_type_mark->standard
                                                                  : SD::none)
                        .first
                    != SD::none)) {
            return 1U;
        }
        return 0U;
    }

    [[nodiscard]] const vhdl::Declaration* interface_array(const SubtypeIndication& subtype) const
    {
        const auto is_array = [](const vhdl::Declaration* declaration) {
            return declaration != nullptr && vhdl::is_interface_type(declaration->form)
                && declaration->subtype
                && declaration->subtype->unspecified_class == vhdl::UnspecifiedTypeClass::array;
        };
        if (subtype.written_type_mark && subtype.written_type_mark->selected) {
            const auto* const found
                = design_.vhdl_hir.find_declaration(*subtype.written_type_mark->selected);
            if (is_array(found)) {
                return found;
            }
        }
        if (const auto target = target_of(subtype); target.valid()) {
            for (const auto id : design_.vhdl_declarations_of_type(target)) {
                const auto* const found = design_.vhdl_hir.find_declaration(id);
                if (is_array(found)) {
                    return found;
                }
            }
        }
        return nullptr;
    }

    /// The ranges left open in the element subtype of an array object
    /// (O'ELEMENT'RANGE) and in the record elements of the object or of its
    /// array element (O.e'RANGE, O'ELEMENT.e'RANGE).
    void element_ranges(SubtypeIndication& result, const vhdl::Name& mark, const ScopeId scope,
        const OriginId origin)
    {
        const auto source = mark.source;
        if (const auto* const array = definition_of(result, vhdl::TypeForm::array);
            array != nullptr && array->element_subtype) {
            const auto& element = *array->element_subtype;
            if (std::ranges::none_of(result.element_constraints, [](const ElementConstraint& existing) {
                    return existing.path.size() == 1U && existing.path.front().empty();
                })) {
                if (const auto count = open_dimensions(element); count != 0U) {
                    ElementConstraint constraint;
                    constraint.path.emplace_back();
                    append_ranges(constraint.constraints,
                        [&] { return element_expression(mark, scope, origin); }, count, scope,
                        origin, source);
                    result.element_constraints.push_back(std::move(constraint));
                }
            }
            if (const auto* const record = definition_of(element, vhdl::TypeForm::record)) {
                for (const auto& member : record->record_elements) {
                    // A path step names the element by its lexical identity
                    // (15.4.3); a made step is the element's lexical form.
                    const auto identifier = std::string { vhdl::record_element_identifier(member) };
                    const auto constrained = [&](const std::vector<ElementConstraint>& constraints,
                                                 const std::size_t offset) {
                        return std::ranges::any_of(constraints, [&](const ElementConstraint& existing) {
                            return existing.path.size() > offset
                                && (offset == 0U || existing.path.front().empty())
                                && vhdl::step_names_element(existing.path[offset], member);
                        });
                    };
                    if (constrained(result.element_constraints, 1U)
                        || constrained(element.element_constraints, 0U)) {
                        continue;
                    }
                    if (const auto count = open_dimensions(member.subtype); count != 0U) {
                        ElementConstraint constraint;
                        constraint.path = { std::string { }, identifier };
                        append_ranges(constraint.constraints,
                            [&] {
                                return member_expression(identifier,
                                    element_expression(mark, scope, origin), scope, origin, source);
                            },
                            count, scope, origin, source);
                        result.element_constraints.push_back(std::move(constraint));
                    }
                }
            }
        }
        if (const auto* const record = definition_of(result, vhdl::TypeForm::record)) {
            for (const auto& member : record->record_elements) {
                const auto identifier = std::string { vhdl::record_element_identifier(member) };
                if (has_index_constraint(member.subtype.constraints)
                    || std::ranges::any_of(result.element_constraints,
                        [&](const ElementConstraint& existing) {
                            return !existing.path.empty()
                                && vhdl::step_names_element(existing.path.front(), member);
                        })) {
                    continue;
                }
                if (const auto count = open_dimensions(member.subtype); count != 0U) {
                    ElementConstraint constraint;
                    constraint.path.push_back(identifier);
                    append_ranges(constraint.constraints,
                        [&] {
                            return member_expression(identifier,
                                name_expression(mark, scope, origin), scope, origin, source);
                        },
                        count, scope, origin, source);
                    result.element_constraints.push_back(std::move(constraint));
                }
            }
        }
    }

    /// `prefix'LEFT(d) to/downto prefix'RIGHT(d)` for each dimension, the
    /// direction that of the prefix's range (16.2.3).
    template <typename Prefix>
    void append_ranges(std::vector<RangeConstraint>& ranges, const Prefix& prefix,
        const std::size_t count, const ScopeId scope, const OriginId origin,
        const SourceSpanId source)
    {
        for (std::size_t dimension = 1U; dimension <= count; ++dimension) {
            const auto bound = [&](const vhdl::PredefinedAttribute identity,
                                   const char* attribute) {
                std::vector<ExpressionId> operands { prefix() };
                if (count > 1U) {
                    operands.push_back(literal(dimension, scope, origin, source));
                }
                return call(identity, attribute, std::move(operands), scope, origin, source);
            };
            RangeConstraint range;
            range.kind = vhdl::RangeKind::array_index;
            range.left_expression = bound(vhdl::PredefinedAttribute::left, "'left");
            range.right_expression = bound(vhdl::PredefinedAttribute::right, "'right");
            range.descending = true;
            range.source = source;
            range.direction_from_bounds = true;
            ranges.push_back(range);
        }
    }

    [[nodiscard]] vhdl::Expression made(const vhdl::ExpressionKind kind, std::string text,
        const ScopeId scope, const OriginId origin, const SourceSpanId source)
    {
        vhdl::Expression expression;
        expression.id = design_.semantics.add_expression_identity(scope, source, origin);
        expression.scope = scope;
        expression.kind = kind;
        expression.text = std::move(text);
        expression.source = source;
        expression.origin = origin;
        return expression;
    }

    ExpressionId add(vhdl::Expression expression)
    {
        const auto id = expression.id;
        created_.push_back(std::move(expression));
        return id;
    }

    /// The prefix as written: the analyzed name (a selected name keeps its
    /// object prefix and element suffixes, 8.3).
    ExpressionId name_expression(const vhdl::Name& mark, const ScopeId scope, const OriginId origin)
    {
        auto expression = made(vhdl::ExpressionKind::name, mark.spelling, scope, origin, mark.source);
        expression.referenced_name = mark;
        return add(std::move(expression));
    }

    ExpressionId element_expression(const vhdl::Name& mark, const ScopeId scope, const OriginId origin)
    {
        return call(vhdl::PredefinedAttribute::element, "'element", { name_expression(mark, scope, origin) }, scope, origin, mark.source);
    }

    ExpressionId member_expression(const std::string& member, const ExpressionId prefix,
        const ScopeId scope, const OriginId origin, const SourceSpanId source)
    {
        auto expression = made(vhdl::ExpressionKind::call, { }, scope, origin, source);
        expression.marker = support::ExpressionMarker::vhdl_member;
        expression.marker_argument = member;
        expression.operands.push_back(prefix);
        return add(std::move(expression));
    }

    ExpressionId call(const vhdl::PredefinedAttribute identity, const char* attribute,
        std::vector<ExpressionId> operands,
        const ScopeId scope, const OriginId origin, const SourceSpanId source)
    {
        auto expression = made(vhdl::ExpressionKind::call, attribute, scope, origin, source);
        vhdl::Name designator;
        designator.spelling = attribute;
        designator.canonical = attribute;
        designator.source = source;
        expression.referenced_name = std::move(designator);
        expression.predefined_attribute = identity;
        expression.operands = std::move(operands);
        return add(std::move(expression));
    }

    ExpressionId literal(const std::size_t value, const ScopeId scope, const OriginId origin,
        const SourceSpanId source)
    {
        return add(made(vhdl::ExpressionKind::integer_literal, std::to_string(value), scope,
            origin, source));
    }

    CompiledDesign& design_;
    /// The elements of record types by lexical identity (15.4.3).
    vhdl::RecordElementIndex elements_;
    std::vector<vhdl::Expression> created_;
    std::unordered_set<std::uint32_t> active_;
};

} // namespace

namespace {

struct Site {
    vhdl::SubtypeIndication* indication;
    ScopeId scope;
};

[[nodiscard]] std::function<void(const NameSite&)> collect(std::vector<Site>& sites)
{
    return [&sites](const NameSite& site) {
        if (site.indication != nullptr && site.indication->written_type_mark
            && site.name == &*site.indication->written_type_mark) {
            sites.push_back({ site.indication, site.scope });
        }
    };
}

// Sites are collected first: the walk holds HIR records; completion only
// appends expressions (no subtype indication lives in the expression table).
void complete_sites(CompiledDesign& design, const std::vector<Site>& sites)
{
    ObjectSubtypes subtypes(design);
    for (const auto& site : sites) {
        const auto& scopes = design.semantics.scopes();
        const auto origin = site.scope.valid() && site.scope.value() < scopes.size()
            ? scopes[site.scope.value()].origin
            : OriginId { };
        subtypes.complete(*site.indication, site.scope, origin);
    }
    subtypes.publish();
}

} // namespace

void complete_vhdl_object_subtypes(CompiledDesign& design, const UnitId unit_id)
{
    const auto unit = design.find_unit(unit_id);
    if (!unit || unit->vhdl == nullptr) {
        return;
    }
    std::vector<Site> sites;
    visit_names(design.vhdl_hir, *unit->vhdl, collect(sites));
    complete_sites(design, sites);
}

} // namespace fsim::semantic::vhdl_names
