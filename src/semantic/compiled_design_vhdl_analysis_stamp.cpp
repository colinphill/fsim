// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/compiled_design_vhdl_analysis_stamp.hpp"

#include "fsim/semantic/compiled_design_resolver.hpp"
#include "fsim/support/design_library.hpp"
#include "fsim/support/payload_checksum.hpp"
#include "fsim/support/vhdl_identifier.hpp"
#include "fsim/support/vhdl_standard_declaration.hpp"
#include "fsim/support/vhdl_standard_package_form.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <map>
#include <set>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Compile-time analysis results that links keep (gate BD, owner 11-19).
//
// A stamped unit's resolution results are authoritative: the resolution pass
// neither resets nor writes them (compiled_design_vhdl_resolution.cpp). A
// result that names a declaration of another library unit does not survive
// the projection of the unit into its own library object (the target's ID
// is not retained), so the stamp records it as an anchor: the target library
// unit as IEEE 1076-2019 13.1 and 13.2 name it (logical library, primary
// unit, secondary unit), the ordinal of the target in that unit's items, and
// a digest of those items. A link rebinds every anchor by position before
// the resolution pass runs; nothing inside the target is found by name.
//
// The compiler-served packages that precompiled standard library artifacts
// carry (standard_package_form artifact; gate BD D2) are analyzed from the
// standard's sources like user units: results that name their declarations
// are anchored, and the artifact units are stamped. A result that names a
// declaration of a package the compiler still projects (standard_package_form
// projection) or of no VHDL library unit gets no anchor: the stamp lists the
// slot in vhdl::Unit::recomputed and every resolution pass computes it
// again, as it did before the stamp existed.
namespace fsim::semantic {
namespace {

// Live VhdlObsoleteUnitsLeftUnstamped scopes on this thread.
thread_local std::size_t obsolete_units_left_unstamped { };

using vhdl::AnchoredSlot;
using vhdl::AnchorSpace;

[[nodiscard]] UnitId scope_unit(
    const CompiledDesign& design, const ScopeId scope) noexcept
{
    const auto* record = design.find_scope(scope);
    return record == nullptr ? UnitId { } : record->unit;
}

[[nodiscard]] const vhdl::Unit* vhdl_unit(
    const CompiledDesign& design, const UnitId id) noexcept
{
    if (!id.valid()) {
        return nullptr;
    }
    const auto view = design.find_unit(id);
    return view ? view->vhdl : nullptr;
}

// An architecture or a package body (13.1): named by its primary unit and
// its own name.
[[nodiscard]] bool secondary_unit(const vhdl::Unit& unit) noexcept
{
    return unit.kind == vhdl::UnitKind::architecture
        || (unit.kind == vhdl::UnitKind::package
            && !unit.primary_name.empty());
}

[[nodiscard]] vhdl::DeclarationAnchor unit_identity(const vhdl::Unit& unit)
{
    vhdl::DeclarationAnchor anchor;
    anchor.library = std::string { support::normalized_library(unit.library) };
    anchor.kind = unit.kind;
    if (secondary_unit(unit)) {
        anchor.primary = unit.primary_name;
        anchor.extended_primary = unit.extended_primary_name;
        anchor.secondary = unit.name;
        anchor.extended_secondary = unit.extended_name;
    } else {
        anchor.primary = unit.name;
        anchor.extended_primary = unit.extended_name;
    }
    return anchor;
}

// The lookup key of a library unit's identity: logical library names and
// basic identifiers are case-insensitive, extended identifiers are compared
// as written (15.4, 13.2).
[[nodiscard]] std::string identity_key(const vhdl::DeclarationAnchor& anchor)
{
    const auto identifier = [](const std::string_view name,
                                const bool extended) {
        return extended ? "\\" + std::string { name }
                        : support::ascii_lower(name);
    };
    std::string key;
    key.push_back(static_cast<char>('0' + static_cast<int>(anchor.kind)));
    key.push_back('\0');
    key += support::ascii_lower(anchor.library);
    key.push_back('\0');
    key += identifier(anchor.primary, anchor.extended_primary);
    key.push_back('\0');
    key += identifier(anchor.secondary, anchor.extended_secondary);
    return key;
}

[[nodiscard]] std::string describe(const vhdl::DeclarationAnchor& anchor)
{
    auto text = anchor.library + "." + anchor.primary;
    if (!anchor.secondary.empty()) {
        text += "(" + anchor.secondary + ")";
    }
    return text;
}

[[nodiscard]] std::string describe(const vhdl::Unit& unit)
{
    return describe(unit_identity(unit));
}

// The design's own lookup indexes are made current before a stamp reads
// them, so the stamp does not work on a retired stale copy.
void ensure_lookup_indexes(CompiledDesign& design)
{
    if (!design.lookup_indexes_current()) {
        design.refresh_lookup_indexes();
    }
}

[[nodiscard]] const CompiledVhdlUnitItems& unit_items(
    const CompiledDesign& design, const vhdl::Unit& unit)
{
    return *design.vhdl_unit_items(unit.id);
}

// The digest of the items an anchor indexes: the number and order of the
// unit's declarations and types, each declaration's form, name and source
// position, and each type's name. A unit reanalyzed with its declarations
// reordered, added or removed has another digest.
[[nodiscard]] std::string items_digest(const CompiledDesign& design,
    const vhdl::Unit& unit, const CompiledVhdlUnitItems& items)
{
    support::Xxh64 state;
    const auto number = [&](const std::uint64_t value) {
        std::array<std::byte, 8U> bytes { };
        for (std::size_t index { }; index < bytes.size(); ++index) {
            bytes[index] = static_cast<std::byte>(
                (value >> (8U * index)) & 0xffU);
        }
        state.update(bytes);
    };
    const auto text = [&](const std::string_view value) {
        number(value.size());
        state.update(value);
    };
    const auto& spans = design.semantics.source_spans();
    const auto& declarations = design.vhdl_hir.declarations();
    const auto& types = design.vhdl_hir.types();
    number(static_cast<std::uint64_t>(unit.kind));
    number(items.declarations.size());
    number(items.types.size());
    for (const auto position : items.declarations) {
        const auto& declaration = declarations.at(position);
        number(static_cast<std::uint64_t>(declaration.form));
        text(declaration.name);
        if (declaration.source.valid()
            && declaration.source.value() < spans.size()) {
            const auto& span = spans[declaration.source.value()];
            number(span.begin.offset);
            number(span.end.offset);
        } else {
            number(~std::uint64_t { });
            number(~std::uint64_t { });
        }
    }
    for (const auto position : items.types) {
        text(types.at(position).name);
    }
    return support::payload_checksum(state);
}

// The scopes of `unit` in preorder from its own scope, children in table
// order (AnchorSpace::scopes ordinals).
[[nodiscard]] std::vector<ScopeId> unit_scope_order(
    const CompiledDesign& design, const vhdl::Unit& unit)
{
    std::vector<ScopeId> order;
    if (!unit.scope.valid()) {
        return order;
    }
    std::vector<ScopeId> pending { unit.scope };
    while (!pending.empty()) {
        const auto scope = pending.back();
        pending.pop_back();
        order.push_back(scope);
        const auto children = design.scope_children(scope);
        for (auto child = children.rbegin(); child != children.rend(); ++child) {
            pending.push_back(*child);
        }
    }
    return order;
}

// Where a stored reference points, as the stamp records it.
struct Target {
    enum class Kind : std::uint8_t { same_unit, anchored, recomputed };
    Kind kind { Kind::same_unit };
    const vhdl::Unit* unit { };
    AnchorSpace space { AnchorSpace::declarations };
    std::uint32_t ordinal { };
};

class AnchorTargets final {
public:
    explicit AnchorTargets(const CompiledDesign& design) : design_ { design }
    {
    }

    [[nodiscard]] Target declaration(
        const DeclarationId id, const UnitId owner) const
    {
        const auto view = design_.find_declaration(id);
        if (!view || view->vhdl == nullptr) {
            throw std::logic_error {
                "VHDL analysis stamp: a resolved reference names declaration "
                + std::to_string(id.value()) + ", which the design lacks"
            };
        }
        const auto& declarations = design_.vhdl_hir.declarations();
        const auto position = static_cast<std::uint32_t>(
            view->vhdl - declarations.data());
        return classify(scope_unit(design_, view->vhdl->scope), owner,
            AnchorSpace::declarations, position);
    }

    [[nodiscard]] Target type(const TypeId id, const UnitId owner) const
    {
        const auto view = design_.find_type(id);
        if (!view || view->vhdl == nullptr) {
            // An unclassified or private interface type (6.5.3, 5.8.2) is
            // the model type its generic type declaration declares; it has
            // no type definition to anchor: kept within its own unit, and
            // anchored elsewhere (a package body's expressions of its
            // package's generic type) by that generic type declaration.
            for (const auto declaration : design_.vhdl_declarations_of_type(id)) {
                const auto generic = design_.find_declaration(declaration);
                if (generic && generic->vhdl != nullptr
                    && vhdl::is_interface_type(generic->vhdl->form)) {
                    const auto unit = scope_unit(design_, generic->vhdl->scope);
                    if (unit.valid() && unit == owner) {
                        return { };
                    }
                    return this->declaration(declaration, owner);
                }
            }
        }
        if (!view || view->vhdl == nullptr) {
            throw std::logic_error {
                "VHDL analysis stamp: a resolved reference names type "
                + std::to_string(id.value()) + ", which the design lacks"
            };
        }
        // A type belongs to the unit of its declaration
        // (CompiledVhdlUnitItems); an anonymous type to none.
        const auto declared
            = design_.find_declaration(view->vhdl->declaration);
        const auto unit = declared && declared->vhdl != nullptr
            ? scope_unit(design_, declared->vhdl->scope)
            : UnitId { };
        const auto& types = design_.vhdl_hir.types();
        const auto position
            = static_cast<std::uint32_t>(view->vhdl - types.data());
        return classify(unit, owner, AnchorSpace::types, position);
    }

    /// A region of another unit (Declaration::nested_scope).
    [[nodiscard]] Target scope(const ScopeId id, const UnitId owner) const
    {
        const auto* const record = design_.find_scope(id);
        if (record == nullptr) {
            throw std::logic_error {
                "VHDL analysis stamp: a stored region names scope "
                + std::to_string(id.value()) + ", which the design lacks"
            };
        }
        const auto unit = record->unit;
        if (unit.valid() && unit == owner) {
            return { };
        }
        const auto* const target = vhdl_unit(design_, unit);
        if (target == nullptr
            || target->standard_package_form == support::VhdlStandardPackageForm::projection) {
            return { Target::Kind::recomputed };
        }
        const auto order = unit_scope_order(design_, *target);
        const auto found = std::ranges::find(order, id);
        if (found == order.end()) {
            throw std::logic_error {
                "VHDL analysis stamp: a stored region is not a scope of its unit "
                + describe(*target)
            };
        }
        return { Target::Kind::anchored, target, AnchorSpace::scopes,
            static_cast<std::uint32_t>(found - order.begin()) };
    }

    [[nodiscard]] vhdl::DeclarationAnchor anchor(const Target& target)
    {
        auto result = unit_identity(*target.unit);
        result.space = target.space;
        result.ordinal = target.ordinal;
        auto [digest, inserted]
            = digests_.try_emplace(target.unit->id.value());
        if (inserted) {
            digest->second = items_digest(
                design_, *target.unit, unit_items(design_, *target.unit));
        }
        result.target_digest = digest->second;
        return result;
    }

private:
    [[nodiscard]] Target classify(const UnitId unit, const UnitId owner,
        const AnchorSpace space, const std::uint32_t position) const
    {
        if (unit.valid() && unit == owner) {
            return { };
        }
        const auto* target = vhdl_unit(design_, unit);
        if (target == nullptr) {
            return { Target::Kind::recomputed };
        }
        if (target->standard_package_form
            == support::VhdlStandardPackageForm::projection) {
            return { Target::Kind::recomputed };
        }
        const auto& items = unit_items(design_, *target);
        const auto& positions = space == AnchorSpace::declarations
            ? items.declarations
            : items.types;
        const auto found
            = std::ranges::lower_bound(positions, position);
        if (found == positions.end() || *found != position) {
            throw std::logic_error {
                "VHDL analysis stamp: a resolved target is not an item of "
                "its unit " + describe(*target)
            };
        }
        return { Target::Kind::anchored, target, space,
            static_cast<std::uint32_t>(found - positions.begin()) };
    }

    const CompiledDesign& design_;
    std::unordered_map<std::uint32_t, std::string> digests_;
};

struct UnitStamp {
    std::size_t position { };
    std::vector<vhdl::DeclarationAnchor> anchors;
    std::vector<vhdl::AnchoredReference> anchored;
    std::vector<vhdl::RecomputedSlot> recomputed;
};

// A slot of the unit itself (item 0): the names of its configuration items
// (vhdl::for_each_component_configuration, part = binding_part) and of its
// context items (Unit::context, part = context_part).
[[nodiscard]] constexpr bool context_slot(const AnchoredSlot slot) noexcept
{
    return slot == AnchoredSlot::context_name_selected
        || slot == AnchoredSlot::context_name_overload;
}

[[nodiscard]] constexpr bool unit_slot(const AnchoredSlot slot) noexcept
{
    return slot == AnchoredSlot::binding_generic_formal_selected
        || slot == AnchoredSlot::binding_port_formal_selected
        || slot == AnchoredSlot::binding_port_conversion_selected
        || slot == AnchoredSlot::configuration_component_selected
        || context_slot(slot);
}

[[nodiscard]] constexpr bool name_slot(const AnchoredSlot slot) noexcept
{
    return slot == AnchoredSlot::expression_name_selected
        || slot == AnchoredSlot::expression_name_overload
        || slot == AnchoredSlot::statement_procedure_selected
        || slot == AnchoredSlot::statement_procedure_overload
        || slot == AnchoredSlot::statement_sensitivity_selected
        || slot == AnchoredSlot::process_sensitivity_selected
        || slot == AnchoredSlot::declaration_attribute_designator_selected
        || slot == AnchoredSlot::instance_generic_formal_selected
        || slot == AnchoredSlot::instance_port_formal_selected
        || slot == AnchoredSlot::declaration_alias_target_selected
        || slot == AnchoredSlot::declaration_alias_target_overload
        || slot == AnchoredSlot::statement_procedure_conversion_selected
        || slot == AnchoredSlot::instance_generic_conversion_selected
        || slot == AnchoredSlot::instance_port_conversion_selected
        || slot == AnchoredSlot::declaration_resolution_selected
        || slot == AnchoredSlot::declaration_resolution_overload
        || slot == AnchoredSlot::type_resolution_selected
        || slot == AnchoredSlot::type_resolution_overload
        || slot == AnchoredSlot::instance_target_selected
        || slot == AnchoredSlot::instance_target_overload
        || unit_slot(slot);
}

// The unit items (by ordinal) an anchored slot's item indexes.
[[nodiscard]] const std::vector<std::uint32_t>& slot_items(
    const CompiledVhdlUnitItems& items, const AnchoredSlot slot)
{
    switch (slot) {
    case AnchoredSlot::statement_resolved_procedure:
    case AnchoredSlot::statement_procedure_selected:
    case AnchoredSlot::statement_procedure_overload:
    case AnchoredSlot::statement_sensitivity_selected:
    case AnchoredSlot::statement_procedure_conversion_selected:
        return items.statements;
    case AnchoredSlot::process_sensitivity_selected:
        return items.processes;
    case AnchoredSlot::instance_generic_formal_selected:
    case AnchoredSlot::instance_port_formal_selected:
    case AnchoredSlot::instance_generic_conversion_selected:
    case AnchoredSlot::instance_port_conversion_selected:
    case AnchoredSlot::instance_target_selected:
    case AnchoredSlot::instance_target_overload:
        return items.instances;
    case AnchoredSlot::declaration_subtype_mark_selected:
    case AnchoredSlot::declaration_attribute_designator_selected:
    case AnchoredSlot::declaration_alias_target_selected:
    case AnchoredSlot::declaration_alias_target_overload:
    case AnchoredSlot::declaration_instance_origin:
    case AnchoredSlot::declaration_resolution_selected:
    case AnchoredSlot::declaration_resolution_overload:
    case AnchoredSlot::declaration_nested_scope:
    case AnchoredSlot::declaration_declared_type:
    case AnchoredSlot::declaration_subtype_mark_target:
        return items.declarations;
    case AnchoredSlot::type_subtype_mark_target:
    case AnchoredSlot::type_subtype_mark_selected:
    case AnchoredSlot::type_index_subtype_selected:
    case AnchoredSlot::type_resolution_selected:
    case AnchoredSlot::type_resolution_overload:
        return items.types;
    case AnchoredSlot::expression_resolved_declaration:
    case AnchoredSlot::expression_qualified_mark_selected:
    case AnchoredSlot::expression_type_declared:
    case AnchoredSlot::expression_name_selected:
    case AnchoredSlot::expression_name_overload:
        return items.expressions;
    case AnchoredSlot::binding_generic_formal_selected:
    case AnchoredSlot::binding_port_formal_selected:
    case AnchoredSlot::binding_port_conversion_selected:
    case AnchoredSlot::configuration_component_selected:
    case AnchoredSlot::context_name_selected:
    case AnchoredSlot::context_name_overload:
        break; // the unit itself (unit_slot)
    }
    throw std::logic_error { "VHDL analysis anchors: unknown slot" };
}

// Which analyzed Name a name slot rebinds: the slot's Name kind, the item's
// position and, for sensitivity lists, the entry (`part`).
using NameKey = std::tuple<std::uint8_t, std::uint32_t, std::uint32_t>;

[[nodiscard]] NameKey name_key(const AnchoredSlot slot,
    const std::uint32_t position, const std::uint32_t part)
{
    switch (slot) {
    case AnchoredSlot::expression_name_selected:
    case AnchoredSlot::expression_name_overload:
        return { 0U, position, 0U };
    case AnchoredSlot::statement_procedure_selected:
    case AnchoredSlot::statement_procedure_overload:
        return { 1U, position, 0U };
    case AnchoredSlot::statement_sensitivity_selected:
        return { 2U, position, part };
    case AnchoredSlot::process_sensitivity_selected:
        return { 3U, position, part };
    case AnchoredSlot::instance_generic_formal_selected:
        return { 5U, position, part };
    case AnchoredSlot::instance_port_formal_selected:
        return { 6U, position, part };
    case AnchoredSlot::declaration_alias_target_selected:
    case AnchoredSlot::declaration_alias_target_overload:
        return { 7U, position, 0U };
    case AnchoredSlot::statement_procedure_conversion_selected:
        return { 8U, position, part };
    case AnchoredSlot::instance_generic_conversion_selected:
        return { 9U, position, part };
    case AnchoredSlot::instance_port_conversion_selected:
        return { 10U, position, part };
    case AnchoredSlot::declaration_resolution_selected:
    case AnchoredSlot::declaration_resolution_overload:
        return { 11U, position, 0U };
    case AnchoredSlot::type_resolution_selected:
        return { 12U, position, part };
    case AnchoredSlot::type_resolution_overload:
        return { 12U, position, vhdl::resolution_overload_indication(part) };
    case AnchoredSlot::binding_generic_formal_selected:
        return { 13U, position, part };
    case AnchoredSlot::binding_port_formal_selected:
        return { 14U, position, part };
    case AnchoredSlot::binding_port_conversion_selected:
        return { 15U, position, part };
    case AnchoredSlot::configuration_component_selected:
        return { 16U, position, part };
    case AnchoredSlot::context_name_selected:
    case AnchoredSlot::context_name_overload:
        return { 17U, position,
            vhdl::context_part(vhdl::context_part_item(part), vhdl::context_part_name(part)) };
    case AnchoredSlot::instance_target_selected:
    case AnchoredSlot::instance_target_overload:
        return { 18U, position, 0U };
    default:
        return { 4U, position, 0U };
    }
}

[[nodiscard]] UnitStamp stamp_unit(const CompiledDesign& design,
    const std::size_t position, AnchorTargets& targets)
{
    const auto& unit = design.vhdl_hir.units()[position];
    const auto& items = unit_items(design, unit);
    UnitStamp stamp;
    stamp.position = position;
    std::map<std::tuple<std::uint32_t, AnchorSpace, std::uint32_t>,
        std::uint32_t>
        anchors;
    const auto add = [&](const AnchoredSlot slot, const std::uint32_t item,
                         const Target& target, const std::uint32_t part = 0U) {
        if (target.kind == Target::Kind::same_unit) {
            return;
        }
        if (target.kind == Target::Kind::recomputed) {
            // A written type mark into a compiler-served package is not
            // recomputed: the typing of a loaded unit leaves it open.
            if (slot == AnchoredSlot::expression_resolved_declaration
                || slot == AnchoredSlot::expression_type_declared
                || slot == AnchoredSlot::expression_qualified_mark_selected
                || slot == AnchoredSlot::statement_resolved_procedure
                || name_slot(slot)) {
                stamp.recomputed.push_back({ slot, item, part });
            }
            return;
        }
        const auto key = std::tuple { target.unit->id.value(), target.space,
            target.ordinal };
        auto [found, inserted] = anchors.try_emplace(
            key, static_cast<std::uint32_t>(stamp.anchors.size()));
        if (inserted) {
            stamp.anchors.push_back(targets.anchor(target));
        }
        stamp.anchored.push_back({ slot, item, found->second, part });
    };
    // The written type marks of subtype indications (6.3) and index subtype
    // names (5.3.2.1): a loaded unit's declarations keep their types.
    const auto mark = [&](const AnchoredSlot slot, const std::uint32_t item,
                          const std::optional<vhdl::Name>& written,
                          const std::uint32_t part) {
        if (written && written->selected) {
            add(slot, item, targets.declaration(*written->selected, unit.id), part);
        }
    };
    // The model type of a subtype indication (type_mark.target, 6.3):
    // anchored as stored; object projection drops a cross-unit TypeId.
    const auto mark_target = [&](const AnchoredSlot slot, const std::uint32_t item,
                                 const vhdl::SubtypeIndication& subtype,
                                 const std::uint32_t part) {
        if (subtype.type_mark.target.valid()) {
            add(slot, item, targets.type(subtype.type_mark.target, unit.id), part);
        }
    };
    const auto& declarations = design.vhdl_hir.declarations();
    for (std::uint32_t item { }; item < items.declarations.size(); ++item) {
        const auto& declaration = declarations.at(items.declarations[item]);
        using vhdl::AnchoredSlot::declaration_subtype_mark_selected;
        using vhdl::AnchoredSlot::declaration_subtype_mark_target;
        const auto both = [&](const vhdl::SubtypeIndication& subtype,
                              const std::uint32_t part) {
            mark(declaration_subtype_mark_selected, item, subtype.written_type_mark, part);
            mark_target(declaration_subtype_mark_target, item, subtype, part);
        };
        if (declaration.subtype) {
            both(*declaration.subtype, vhdl::subtype_part);
            // The parts of an interface type (6.5.3), in preorder.
            for (std::uint32_t index { };; ++index) {
                const auto* const part = vhdl::interface_part(*declaration.subtype, index);
                if (part == nullptr) {
                    break;
                }
                both(*part, vhdl::subtype_component_part + index);
            }
        }
        if (declaration.callable && declaration.callable->return_type) {
            both(*declaration.callable->return_type, vhdl::return_part);
        }
        if (declaration.attribute && declaration.attribute->subtype) {
            both(*declaration.attribute->subtype, vhdl::attribute_part);
        }
        // The signatures of an attribute specification's entity
        // designators (7.2, 4.5.3).
        if (declaration.attribute) {
            const auto& signatures = declaration.attribute->entity_signatures;
            for (std::uint32_t designator { };
                designator < signatures.size()
                && designator < vhdl::entity_signature_designator_limit;
                ++designator) {
                if (!signatures[designator]) {
                    continue;
                }
                const auto& signature = *signatures[designator];
                for (std::uint32_t parameter { };
                    parameter < signature.parameters.size()
                    && parameter < vhdl::entity_signature_result;
                    ++parameter) {
                    both(signature.parameters[parameter],
                        vhdl::entity_signature_indication_part(designator, parameter));
                }
                if (signature.result) {
                    both(*signature.result,
                        vhdl::entity_signature_indication_part(
                            designator, vhdl::entity_signature_result));
                }
            }
        }
        if (declaration.alias_signature) {
            const auto& signature = *declaration.alias_signature;
            if (signature.result) {
                both(*signature.result, vhdl::alias_result_part);
            }
            for (std::uint32_t parameter { };
                parameter < signature.parameters.size(); ++parameter) {
                both(signature.parameters[parameter],
                    vhdl::alias_parameter_part + parameter);
            }
        }
    }
    const auto& types = design.vhdl_hir.types();
    for (std::uint32_t item { }; item < items.types.size(); ++item) {
        const auto& type = types.at(items.types[item]);
        using vhdl::AnchoredSlot::type_subtype_mark_selected;
        using vhdl::AnchoredSlot::type_subtype_mark_target;
        const auto both = [&](const vhdl::SubtypeIndication& subtype,
                              const std::uint32_t part) {
            mark(type_subtype_mark_selected, item, subtype.written_type_mark, part);
            mark_target(type_subtype_mark_target, item, subtype, part);
        };
        both(type.base, vhdl::base_indication_part);
        if (type.element_subtype) {
            both(*type.element_subtype, vhdl::element_indication_part);
        }
        if (type.designated_subtype) {
            both(*type.designated_subtype, vhdl::designated_indication_part);
        }
        for (std::uint32_t element { }; element < type.record_elements.size();
            ++element) {
            both(type.record_elements[element].subtype,
                vhdl::record_element_part + element);
        }
        for (std::uint32_t dimension { };
            dimension < type.array_dimensions.size(); ++dimension) {
            const auto& index = type.array_dimensions[dimension].index_subtype;
            if (index.selected) {
                add(AnchoredSlot::type_index_subtype_selected, item,
                    targets.declaration(*index.selected, unit.id), dimension);
            }
        }
    }
    // An analyzed name's selection and overload set (12.3, gate BD D6'):
    // object projection drops their cross-unit ids, the link rebinds them.
    const auto names = [&](const vhdl::Name& name, const std::uint32_t item,
                           const AnchoredSlot selected_slot,
                           const AnchoredSlot overload_slot) {
        if (!name.analyzed) {
            return;
        }
        if (name.selected) {
            add(selected_slot, item, targets.declaration(*name.selected, unit.id));
        }
        for (std::uint32_t index { }; index < name.overloads.size(); ++index) {
            add(overload_slot, item,
                targets.declaration(name.overloads[index], unit.id), index);
        }
    };
    const auto& expressions = design.vhdl_hir.expressions();
    for (std::uint32_t item { }; item < items.expressions.size(); ++item) {
        const auto& expression = expressions.at(items.expressions[item]);
        if (expression.resolved_declaration) {
            add(AnchoredSlot::expression_resolved_declaration, item,
                targets.declaration(*expression.resolved_declaration, unit.id));
        }
        if (expression.qualified_type_mark
            && expression.qualified_type_mark->selected) {
            add(AnchoredSlot::expression_qualified_mark_selected, item,
                targets.declaration(
                    *expression.qualified_type_mark->selected, unit.id));
        }
        if (expression.type.kind == vhdl::TypeIdentity::Kind::declared) {
            add(AnchoredSlot::expression_type_declared, item,
                targets.type(expression.type.declared, unit.id));
        }
        if (expression.referenced_name) {
            names(*expression.referenced_name, item,
                AnchoredSlot::expression_name_selected,
                AnchoredSlot::expression_name_overload);
        }
    }
    const auto& statements = design.vhdl_hir.statements();
    for (std::uint32_t item { }; item < items.statements.size(); ++item) {
        const auto& statement = statements.at(items.statements[item]);
        if (statement.resolved_procedure) {
            add(AnchoredSlot::statement_resolved_procedure, item,
                targets.declaration(*statement.resolved_procedure, unit.id));
        }
        names(statement.procedure, item,
            AnchoredSlot::statement_procedure_selected,
            AnchoredSlot::statement_procedure_overload);
        for (std::uint32_t entry { }; entry < statement.procedure_arguments.size();
            ++entry) {
            const auto& conversion = statement.procedure_arguments[entry].conversion;
            if (conversion && conversion->analyzed && conversion->selected) {
                add(AnchoredSlot::statement_procedure_conversion_selected, item,
                    targets.declaration(*conversion->selected, unit.id), entry);
            }
        }
        for (std::uint32_t entry { }; entry < statement.sensitivities.size();
            ++entry) {
            const auto& name = statement.sensitivities[entry].name;
            if (name && name->analyzed && name->selected) {
                add(AnchoredSlot::statement_sensitivity_selected, item,
                    targets.declaration(*name->selected, unit.id), entry);
            }
        }
    }
    const auto& processes = design.vhdl_hir.processes();
    for (std::uint32_t item { }; item < items.processes.size(); ++item) {
        const auto& process = processes.at(items.processes[item]);
        for (std::uint32_t entry { }; entry < process.sensitivities.size();
            ++entry) {
            const auto& name = process.sensitivities[entry].name;
            if (name && name->analyzed && name->selected) {
                add(AnchoredSlot::process_sensitivity_selected, item,
                    targets.declaration(*name->selected, unit.id), entry);
            }
        }
    }
    const auto& instances = design.vhdl_hir.instances();
    for (std::uint32_t item { }; item < items.instances.size(); ++item) {
        const auto& instance = instances.at(items.instances[item]);
        const auto formals = [&](const std::vector<vhdl::Association>& map,
                                 const AnchoredSlot slot) {
            for (std::uint32_t entry { }; entry < map.size(); ++entry) {
                const auto& formal = map[entry].formal;
                if (formal && formal->analyzed && formal->selected) {
                    add(slot, item, targets.declaration(*formal->selected, unit.id),
                        entry);
                }
            }
        };
        formals(instance.generic_map, AnchoredSlot::instance_generic_formal_selected);
        formals(instance.port_map, AnchoredSlot::instance_port_formal_selected);
        // The component an instantiation names (11.7.1): a component
        // declaration of a package (12.4) is in another unit.
        names(instance.target, item, AnchoredSlot::instance_target_selected,
            AnchoredSlot::instance_target_overload);
        const auto conversions = [&](const std::vector<vhdl::Association>& map,
                                     const AnchoredSlot slot) {
            for (std::uint32_t entry { }; entry < map.size(); ++entry) {
                const auto& conversion = map[entry].conversion;
                if (conversion && conversion->analyzed && conversion->selected) {
                    add(slot, item,
                        targets.declaration(*conversion->selected, unit.id), entry);
                }
            }
        };
        conversions(instance.generic_map, AnchoredSlot::instance_generic_conversion_selected);
        conversions(instance.port_map, AnchoredSlot::instance_port_conversion_selected);
    }
    // The component name and the binding indication's formals of each
    // configuration item (3.4.3, 7.3.1, 7.3.2.2, 12.3 m, n; 6.5.7.1).
    vhdl::for_each_component_configuration(unit,
        [&](const std::uint32_t ordinal, const vhdl::ComponentConfiguration& configuration) {
            if (ordinal > vhdl::binding_part_limit) {
                return;
            }
            if (configuration.component.analyzed && configuration.component.selected) {
                add(AnchoredSlot::configuration_component_selected, 0U,
                    targets.declaration(*configuration.component.selected, unit.id), ordinal);
            }
            const auto formals = [&](const std::vector<vhdl::Association>& map,
                                     const AnchoredSlot slot) {
                for (std::uint32_t entry { };
                     entry < map.size() && entry <= vhdl::binding_part_limit; ++entry) {
                    const auto& formal = map[entry].formal;
                    if (formal && formal->analyzed && formal->selected) {
                        add(slot, 0U, targets.declaration(*formal->selected, unit.id),
                            vhdl::binding_part(ordinal, entry));
                    }
                    const auto& conversion = map[entry].conversion;
                    if (slot == AnchoredSlot::binding_port_formal_selected && conversion
                        && conversion->analyzed && conversion->selected) {
                        add(AnchoredSlot::binding_port_conversion_selected, 0U,
                            targets.declaration(*conversion->selected, unit.id),
                            vhdl::binding_part(ordinal, entry));
                    }
                }
            };
            formals(configuration.binding.generic_map,
                AnchoredSlot::binding_generic_formal_selected);
            formals(configuration.binding.port_map, AnchoredSlot::binding_port_formal_selected);
        });
    // The selection and overload set of each analyzed name of the unit's
    // context items (12.4: what a use clause names); a name past the
    // context_part limits is left to object projection.
    for (std::uint32_t item { };
         item < unit.context.size() && item <= vhdl::context_item_limit; ++item) {
        const auto& clause_names = unit.context[item].selected_names;
        for (std::uint32_t entry { };
             entry < clause_names.size() && entry <= vhdl::context_name_limit; ++entry) {
            const auto& name = clause_names[entry];
            if (!name.analyzed || name.overloads.size() > vhdl::context_overload_limit + 1U) {
                continue;
            }
            if (name.selected) {
                add(AnchoredSlot::context_name_selected, 0U,
                    targets.declaration(*name.selected, unit.id),
                    vhdl::context_part(item, entry));
            }
            for (std::uint32_t index { }; index < name.overloads.size(); ++index) {
                add(AnchoredSlot::context_name_overload, 0U,
                    targets.declaration(name.overloads[index], unit.id),
                    vhdl::context_part(item, entry, index));
            }
        }
    }
    for (std::uint32_t item { }; item < items.declarations.size(); ++item) {
        const auto& declaration = declarations.at(items.declarations[item]);
        if (declaration.attribute && declaration.attribute->designator
            && declaration.attribute->designator->analyzed
            && declaration.attribute->designator->selected) {
            add(AnchoredSlot::declaration_attribute_designator_selected, item,
                targets.declaration(
                    *declaration.attribute->designator->selected, unit.id));
        }
        // An alias's target (6.6): object and subprogram aliases alike.
        if (declaration.alias_target) {
            names(*declaration.alias_target, item,
                AnchoredSlot::declaration_alias_target_selected,
                AnchoredSlot::declaration_alias_target_overload);
        }
        // A package copy declaration's template declaration (4.9).
        if (declaration.instance_origin) {
            add(AnchoredSlot::declaration_instance_origin, item,
                targets.declaration(*declaration.instance_origin, unit.id));
        }
        // A region of another unit the declaration denotes (a formal package
        // copy: its actual instance's region, 6.5.5).
        if (declaration.nested_scope) {
            add(AnchoredSlot::declaration_nested_scope, item,
                targets.scope(*declaration.nested_scope, unit.id));
        }
        // The model type of another unit the declaration declares (6.5.3).
        if (declaration.declared_type) {
            add(AnchoredSlot::declaration_declared_type, item,
                targets.type(*declaration.declared_type, unit.id));
        }
        // The resolution function name of the subtype indication (6.3).
        if (declaration.subtype) {
            names(declaration.subtype->resolution_function, item,
                AnchoredSlot::declaration_resolution_selected,
                AnchoredSlot::declaration_resolution_overload);
        }
    }
    // The resolution function names of a type definition's subtype
    // indications (array element, designated, record elements; 6.3).
    for (std::uint32_t item { }; item < items.types.size(); ++item) {
        const auto& type = types.at(items.types[item]);
        const auto resolution = [&](const vhdl::SubtypeIndication& subtype,
                                    const std::uint32_t part) {
            const auto& name = subtype.resolution_function;
            if (!name.analyzed) {
                return;
            }
            if (name.selected) {
                add(AnchoredSlot::type_resolution_selected, item,
                    targets.declaration(*name.selected, unit.id), part);
            }
            if (part > 0xFFFFU || name.overloads.size() > 0x10000U) {
                throw std::logic_error { "VHDL analysis anchors: a resolution "
                                         "function overload set past the "
                                         "anchor part range" };
            }
            for (std::uint32_t index { }; index < name.overloads.size(); ++index) {
                add(AnchoredSlot::type_resolution_overload, item,
                    targets.declaration(name.overloads[index], unit.id),
                    vhdl::resolution_overload_part(part, index));
            }
        };
        resolution(type.base, vhdl::base_indication_part);
        if (type.element_subtype) {
            resolution(*type.element_subtype, vhdl::element_indication_part);
        }
        if (type.designated_subtype) {
            resolution(*type.designated_subtype, vhdl::designated_indication_part);
        }
        for (std::uint32_t element { }; element < type.record_elements.size();
            ++element) {
            resolution(type.record_elements[element].subtype,
                vhdl::record_element_part + element);
        }
    }
    return stamp;
}

// The library units of a design by identity (13.1, 13.2).
class UnitDirectory final {
public:
    explicit UnitDirectory(const CompiledDesign& design)
    {
        for (const auto& unit : design.vhdl_hir.units()) {
            units_[identity_key(unit_identity(unit))].push_back(&unit);
        }
    }

    [[nodiscard]] std::span<const vhdl::Unit* const> find(
        const vhdl::DeclarationAnchor& anchor) const
    {
        const auto found = units_.find(identity_key(anchor));
        if (found == units_.end()) {
            return { };
        }
        return found->second;
    }

private:
    std::unordered_map<std::string, std::vector<const vhdl::Unit*>> units_;
};

// The written type mark's selected slot of an anchored subtype indication.
[[nodiscard]] std::optional<DeclarationId>& written_mark(
    vhdl::SubtypeIndication& subtype)
{
    if (!subtype.written_type_mark) {
        throw std::logic_error { "VHDL analysis anchors: an anchored written "
                                 "type mark is missing" };
    }
    // A written mark's one selection bound again is its analysis result
    // once more (object projection cleared `analyzed` when it dropped it).
    subtype.written_type_mark->analyzed = true;
    return subtype.written_type_mark->selected;
}

// The subtype indication `part` of a type definition
// (vhdl::base_indication_part ...).
[[nodiscard]] vhdl::SubtypeIndication& indication(
    vhdl::TypeDefinition& type, const std::uint32_t part)
{
    const auto present = [](std::optional<vhdl::SubtypeIndication>& value)
        -> vhdl::SubtypeIndication& {
        if (!value) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "subtype indication is missing" };
        }
        return *value;
    };
    if (part == vhdl::base_indication_part) {
        return type.base;
    }
    if (part == vhdl::element_indication_part) {
        return present(type.element_subtype);
    }
    if (part == vhdl::designated_indication_part) {
        return present(type.designated_subtype);
    }
    const auto element = part - vhdl::record_element_part;
    if (element >= type.record_elements.size()) {
        throw std::logic_error { "VHDL analysis anchors: an anchored record "
                                 "element is missing" };
    }
    return type.record_elements[element].subtype;
}

// The subtype indication `part` of a declaration (vhdl::subtype_part ...).
[[nodiscard]] vhdl::SubtypeIndication& indication(
    vhdl::Declaration& declaration, const std::uint32_t part)
{
    const auto present = [](std::optional<vhdl::SubtypeIndication>& value)
        -> vhdl::SubtypeIndication& {
        if (!value) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "subtype indication is missing" };
        }
        return *value;
    };
    if (part == vhdl::subtype_part) {
        return present(declaration.subtype);
    }
    if (part == vhdl::attribute_part) {
        if (!declaration.attribute) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "attribute declaration is missing" };
        }
        return present(declaration.attribute->subtype);
    }
    if (part >= vhdl::entity_signature_part) {
        const auto designator = (part - vhdl::entity_signature_part) >> 12U;
        const auto entry = part & vhdl::entity_signature_result;
        if (!declaration.attribute
            || designator >= declaration.attribute->entity_signatures.size()
            || !declaration.attribute->entity_signatures[designator]) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "entity designator signature is missing" };
        }
        auto& signature = *declaration.attribute->entity_signatures[designator];
        if (entry == vhdl::entity_signature_result) {
            return present(signature.result);
        }
        if (entry >= signature.parameters.size()) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "entity designator signature parameter is missing" };
        }
        return signature.parameters[entry];
    }
    if (part >= vhdl::subtype_component_part) {
        auto* const component = vhdl::interface_part(
            present(declaration.subtype), part - vhdl::subtype_component_part);
        if (component == nullptr) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "interface type part is missing" };
        }
        return *component;
    }
    if (part == vhdl::return_part) {
        if (!declaration.callable) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "return type is missing" };
        }
        return present(declaration.callable->return_type);
    }
    if (!declaration.alias_signature) {
        throw std::logic_error { "VHDL analysis anchors: an anchored alias "
                                 "signature is missing" };
    }
    auto& signature = *declaration.alias_signature;
    if (part == vhdl::alias_result_part) {
        return present(signature.result);
    }
    const auto parameter = part - vhdl::alias_parameter_part;
    if (parameter >= signature.parameters.size()) {
        throw std::logic_error { "VHDL analysis anchors: an anchored alias "
                                 "signature parameter is missing" };
    }
    return signature.parameters[parameter];
}

struct AnchorWrite {
    AnchoredSlot slot { AnchoredSlot::expression_resolved_declaration };
    std::uint32_t position { };
    std::uint32_t target { };
    std::uint32_t part { };
    /// The target is a declaration (the anchor's space), for a slot that
    /// may name either space (expression_type_declared).
    bool declaration_target { };
};

// Writes an anchored selection or overload into `name`: an overload the
// projection dropped returns to its position (Name::overloads keeps the
// analysis order); one already present is kept (links rebind repeatedly).
void rebind_name(vhdl::Name& name, const AnchorWrite& write)
{
    const auto id = DeclarationId::from_index(write.target);
    if (write.slot == AnchoredSlot::expression_name_selected
        || write.slot == AnchoredSlot::statement_procedure_selected
        || write.slot == AnchoredSlot::declaration_alias_target_selected
        || write.slot == AnchoredSlot::declaration_resolution_selected
        || write.slot == AnchoredSlot::type_resolution_selected
        || write.slot == AnchoredSlot::context_name_selected
        || write.slot == AnchoredSlot::instance_target_selected) {
        name.selected = id;
        return;
    }
    if (std::ranges::find(name.overloads, id) != name.overloads.end()) {
        return;
    }
    const auto overload = write.slot == AnchoredSlot::type_resolution_overload
        ? vhdl::resolution_overload_position(write.part)
        : write.slot == AnchoredSlot::context_name_overload
        ? vhdl::context_part_overload(write.part)
        : write.part;
    const auto position = std::min<std::size_t>(overload, name.overloads.size());
    name.overloads.insert(name.overloads.begin()
            + static_cast<std::ptrdiff_t>(position),
        id);
}

[[nodiscard]] std::string slot_name(const AnchoredSlot slot)
{
    switch (slot) {
    case AnchoredSlot::expression_resolved_declaration:
        return "resolved_declaration";
    case AnchoredSlot::expression_qualified_mark_selected:
        return "qualified_type_mark.selected";
    case AnchoredSlot::statement_resolved_procedure:
        return "resolved_procedure";
    case AnchoredSlot::declaration_subtype_mark_selected:
        return "subtype.written_type_mark.selected";
    case AnchoredSlot::type_subtype_mark_selected:
        return "type indication written_type_mark.selected";
    case AnchoredSlot::type_index_subtype_selected:
        return "index_subtype.selected";
    case AnchoredSlot::expression_type_declared:
        return "type.declared";
    case AnchoredSlot::expression_name_selected:
        return "referenced_name.selected";
    case AnchoredSlot::expression_name_overload:
        return "referenced_name.overloads";
    case AnchoredSlot::statement_procedure_selected:
        return "procedure.selected";
    case AnchoredSlot::statement_procedure_overload:
        return "procedure.overloads";
    case AnchoredSlot::statement_sensitivity_selected:
        return "statement sensitivity name.selected";
    case AnchoredSlot::process_sensitivity_selected:
        return "process sensitivity name.selected";
    case AnchoredSlot::declaration_attribute_designator_selected:
        return "attribute.designator.selected";
    case AnchoredSlot::instance_generic_formal_selected:
        return "generic map formal.selected";
    case AnchoredSlot::instance_port_formal_selected:
        return "port map formal.selected";
    case AnchoredSlot::declaration_alias_target_selected:
        return "alias_target.selected";
    case AnchoredSlot::declaration_alias_target_overload:
        return "alias_target.overloads";
    case AnchoredSlot::statement_procedure_conversion_selected:
        return "procedure association conversion.selected";
    case AnchoredSlot::instance_generic_conversion_selected:
        return "generic map conversion.selected";
    case AnchoredSlot::instance_port_conversion_selected:
        return "port map conversion.selected";
    case AnchoredSlot::declaration_instance_origin:
        return "instance_origin";
    case AnchoredSlot::declaration_resolution_selected:
        return "subtype.resolution_function.selected";
    case AnchoredSlot::declaration_resolution_overload:
        return "subtype.resolution_function.overloads";
    case AnchoredSlot::type_resolution_selected:
        return "type indication resolution_function.selected";
    case AnchoredSlot::type_resolution_overload:
        return "type indication resolution_function.overloads";
    case AnchoredSlot::declaration_nested_scope:
        return "nested_scope";
    case AnchoredSlot::declaration_declared_type:
        return "declared_type";
    case AnchoredSlot::declaration_subtype_mark_target:
        return "subtype.type_mark.target";
    case AnchoredSlot::type_subtype_mark_target:
        return "type indication type_mark.target";
    case AnchoredSlot::binding_generic_formal_selected:
        return "binding generic map formal.selected";
    case AnchoredSlot::binding_port_formal_selected:
        return "binding port map formal.selected";
    case AnchoredSlot::binding_port_conversion_selected:
        return "binding port map conversion.selected";
    case AnchoredSlot::configuration_component_selected:
        return "component configuration component.selected";
    case AnchoredSlot::context_name_selected:
        return "context item name.selected";
    case AnchoredSlot::context_name_overload:
        return "context item name.overloads";
    case AnchoredSlot::instance_target_selected:
        return "instance target.selected";
    case AnchoredSlot::instance_target_overload:
        return "instance target.overloads";
    }
    return "?";
}

// ---- Verifier ---------------------------------------------------------------

[[nodiscard]] std::string type_identity_text(const vhdl::TypeIdentity& type)
{
    using Kind = vhdl::TypeIdentity::Kind;
    switch (type.kind) {
    case Kind::none: return "none";
    case Kind::declared: return "type " + std::to_string(type.declared.value());
    case Kind::standard: return "STANDARD." + std::string { support::name(type.standard) };
    case Kind::universal_integer: return "universal_integer";
    case Kind::universal_real: return "universal_real";
    case Kind::served:
        return "REFLECTION."
            + std::string { support::vhdl_reflection_declaration(type.served).designator };
    }
    return "?";
}

[[nodiscard]] std::string declaration_text(const CompiledDesign& design,
    const std::optional<DeclarationId>& id)
{
    if (!id) {
        return "-";
    }
    auto text = std::to_string(id->value());
    if (const auto view = design.find_declaration(*id);
        view && view->vhdl != nullptr) {
        text += " (" + view->vhdl->name + ")";
    }
    return text;
}

[[nodiscard]] std::string provided_name(const vhdl::ProvidedType type)
{
    const auto name = vhdl_provided_type_name(type);
    return name.empty() ? std::string { "none" } : std::string { name };
}

[[nodiscard]] std::string provided_text(
    const std::optional<vhdl::ProvidedType>& type)
{
    return type ? provided_name(*type) : std::string { "-" };
}

[[nodiscard]] std::string qualified_text(
    const CompiledDesign& design, const std::optional<vhdl::Name>& name)
{
    if (!name) {
        return "-";
    }
    return "'" + std::string { name->text() } + "' "
        + declaration_text(design, name->selected) + " overloads="
        + std::to_string(name->overloads.size()) + " standard="
        + std::to_string(static_cast<unsigned>(name->standard)) + " analyzed="
        + (name->analyzed ? "1" : "0") + " entity="
        + std::to_string(static_cast<unsigned>(name->entity)) + " symbol="
        + std::to_string(name->symbol.index()) + " source="
        + std::to_string(name->source.value());
}

// The provided-type stamps of every subtype indication the resolution pass
// stamps on a declaration, a type or an instance, in its order.
void collect(const std::optional<vhdl::SubtypeIndication>& subtype,
    std::vector<vhdl::ProvidedType>& into)
{
    if (subtype) {
        into.push_back(subtype->provided_type);
    }
}

[[nodiscard]] std::vector<vhdl::ProvidedType> provided_types(
    const vhdl::Declaration& declaration)
{
    std::vector<vhdl::ProvidedType> result;
    collect(declaration.subtype, result);
    collect(declaration.default_type, result);
    if (declaration.callable) {
        collect(declaration.callable->return_type, result);
    }
    if (declaration.attribute) {
        collect(declaration.attribute->subtype, result);
    }
    if (declaration.package) {
        for (const auto& association : declaration.package->generic_map) {
            collect(association.type, result);
        }
    }
    if (declaration.alias_signature) {
        for (const auto& parameter : declaration.alias_signature->parameters) {
            result.push_back(parameter.provided_type);
        }
        collect(declaration.alias_signature->result, result);
    }
    return result;
}

[[nodiscard]] std::vector<vhdl::ProvidedType> provided_types(
    const vhdl::TypeDefinition& type)
{
    std::vector<vhdl::ProvidedType> result;
    result.push_back(type.base.provided_type);
    collect(type.element_subtype, result);
    collect(type.designated_subtype, result);
    for (const auto& element : type.record_elements) {
        result.push_back(element.subtype.provided_type);
    }
    return result;
}

[[nodiscard]] std::vector<vhdl::ProvidedType> provided_types(
    const vhdl::Instance& instance)
{
    std::vector<vhdl::ProvidedType> result;
    for (const auto& association : instance.generic_map) {
        collect(association.type, result);
    }
    return result;
}

// Whether a stored list of provided types differs from a fresh one where
// the fresh resolution decided a type (none: undecided, not compared).
[[nodiscard]] bool decided_differences(
    const std::vector<vhdl::ProvidedType>& stored,
    const std::vector<vhdl::ProvidedType>& fresh)
{
    if (stored.size() != fresh.size()) {
        return true;
    }
    for (std::size_t index { }; index < fresh.size(); ++index) {
        if (fresh[index] != vhdl::ProvidedType::none
            && stored[index] != fresh[index]) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::string provided_list(
    const std::vector<vhdl::ProvidedType>& types)
{
    std::string text { "[" };
    for (const auto type : types) {
        if (text.size() > 1U) {
            text += ", ";
        }
        text += provided_name(type);
    }
    return text + "]";
}

class Differences final {
public:
    void add(const vhdl::Unit& unit, const std::string& item,
        const std::string_view slot, const std::string& stored,
        const std::string& recomputed)
    {
        ++count_;
        if (count_ > limit) {
            return;
        }
        if (!text_.empty()) {
            text_ += "; ";
        }
        text_ += "unit " + describe(unit) + " " + item + " "
            + std::string { slot } + ": stored " + stored + ", recomputed "
            + recomputed;
    }

    [[nodiscard]] std::string finish() &&
    {
        if (count_ > limit) {
            text_ += "; and " + std::to_string(count_ - limit)
                + " more differences";
        }
        return std::move(text_);
    }

private:
    static constexpr std::size_t limit = 40U;
    std::string text_;
    std::size_t count_ { };
};

// The primary units of a design by library and name (13.1), as
// analysis_context_present looks them up.
[[nodiscard]] std::unordered_set<std::string> primary_unit_keys(
    const CompiledDesign& design)
{
    std::unordered_set<std::string> keys;
    for (const auto& unit : design.vhdl_hir.units()) {
        if (!secondary_unit(unit)) {
            keys.insert(
                support::ascii_lower(support::normalized_library(unit.library))
                + '\0'
                + (unit.extended_name ? "\\" + unit.name
                                      : support::ascii_lower(unit.name)));
        }
    }
    return keys;
}

// Whether a design holds every library unit a unit's analysis depends on
// (13.1, 13.5): its primary unit and the units that its own and its primary
// unit's use clauses and context references name by library. A unit
// compiled without them is not analyzed completely, and one object linked
// alone lacks them.
[[nodiscard]] bool analysis_context_present(const CompiledDesign& design,
    const vhdl::Unit& unit,
    const std::unordered_set<std::string>& primary_units)
{
    // As identity_key: extended identifiers as written, marked (15.4).
    const auto identifier = [](const std::string_view spelling) {
        return support::is_extended_vhdl_identifier(spelling)
            ? "\\" + support::decode_vhdl_identifier(spelling)
            : support::ascii_lower(spelling);
    };
    const auto* primary = &unit;
    if (secondary_unit(unit)) {
        const auto found = design.vhdl_primary_unit(unit);
        if (!found) {
            return false;
        }
        primary = *found;
    }
    for (const auto* owner : { &unit, primary }) {
        std::unordered_set<std::string> libraries;
        for (const auto& item : owner->context) {
            if (item.kind == vhdl::ContextKind::library_clause) {
                for (const auto& name : item.selected_names) {
                    libraries.insert(identifier(name.spelling));
                }
                continue;
            }
            for (const auto& name : item.selected_names) {
                const auto parts
                    = support::split_vhdl_selected_name(name.spelling);
                // `use L.all` names no particular unit of library L (12.4).
                if (parts.size() < 2U
                    || support::same_vhdl_identifier(parts[1], "all")) {
                    continue;
                }
                // WORK denotes the unit's own working library (13.2); a
                // prefix that is no library named by a library clause
                // selects inside a visible package instead.
                auto library = identifier(parts[0]);
                if (support::same_vhdl_identifier(parts[0], "work")) {
                    library = support::ascii_lower(
                        support::normalized_library(owner->library));
                } else if (!libraries.contains(library)) {
                    continue;
                }
                const auto key = library + '\0' + identifier(parts[1]);
                // STD.STANDARD (16.3) and STD.REFLECTION (16.6) are served
                // by the compiler when the design holds no unit of them;
                // analysis resolves their names as served, so they are
                // present.
                if (!primary_units.contains(key) && key != std::string_view { "std\0standard", 12 }
                    && key != std::string_view { "std\0reflection", 14 }) {
                    return false;
                }
            }
        }
    }
    return true;
}


} // namespace

void stamp_vhdl_analysis(
    CompiledDesign& design, const std::span<const UnitId> source_units)
{
    if (source_units.empty() || design.vhdl_hir.units().empty()) {
        return;
    }
    std::unordered_set<std::uint32_t> sources;
    for (const auto unit : source_units) {
        if (unit.valid()) {
            sources.insert(unit.value());
        }
    }
    std::vector<std::size_t> positions;
    const auto& units = design.vhdl_hir.units();
    // A unit compiled without its primary unit or a unit it uses is not
    // analyzed completely: it stays unstamped, and links resolve it.
    // BD2 E1 R1: analysis_context_present asks the design's primary-unit
    // index; it is made current once, before the loop, not retired per call.
    ensure_lookup_indexes(design);
    // BD2 E1 R1: one pass over the units per stamp (the source filter needs
    // find_unit's identity check to agree with this table, which it does not
    // always do), not a lookup per unit.
    const auto primary_units = primary_unit_keys(design);
    for (std::size_t position { }; position < units.size(); ++position) {
        const auto& unit = units[position];
        if (!unit.analyzed
            && unit.standard_package_form
                != support::VhdlStandardPackageForm::projection
            && unit.id.valid() && sources.contains(unit.id.value())
            && analysis_context_present(design, unit, primary_units)) {
            positions.push_back(position);
        }
    }
    if (positions.empty()) {
        return;
    }
    ensure_lookup_indexes(design);
    std::vector<UnitStamp> stamps;
    stamps.reserve(positions.size());
    {
        AnchorTargets targets { design };
        for (const auto position : positions) {
            stamps.push_back(stamp_unit(design, position, targets));
        }
    }
    auto& stamped = design.vhdl_hir.mutable_units();
    for (auto& stamp : stamps) {
        auto& unit = stamped[stamp.position];
        unit.analyzed = true;
        unit.anchors = std::move(stamp.anchors);
        unit.anchored = std::move(stamp.anchored);
        unit.recomputed = std::move(stamp.recomputed);
    }
    // The stamp changes no field the lookup indexes read.
    design.refresh_lookup_indexes();
}

VhdlObsoleteUnitsLeftUnstamped::VhdlObsoleteUnitsLeftUnstamped() noexcept
{
    ++obsolete_units_left_unstamped;
}

VhdlObsoleteUnitsLeftUnstamped::~VhdlObsoleteUnitsLeftUnstamped()
{
    --obsolete_units_left_unstamped;
}

std::string rebind_vhdl_declaration_anchors(
    CompiledDesign& design, [[maybe_unused]] const AnchorRebind mode)
{
    const auto& units = design.vhdl_hir.units();
    const auto anchored = std::ranges::find_if(units,
        [](const vhdl::Unit& unit) {
            return unit.analyzed && !unit.anchors.empty();
        });
    if (anchored == units.end()) {
        return { };
    }
    ensure_lookup_indexes(design);
    const UnitDirectory directory { design };
    std::unordered_map<std::uint32_t, std::string> digests;
    std::vector<AnchorWrite> writes;
    // The expression and statement positions of analyzed names with an
    // anchored selection, and those of which a target is not in this link
    // or is compiler-served (the name stays not analyzed).
    std::set<NameKey> named;
    std::set<NameKey> incomplete;
    // A stale or missing target is reachable from the objects a user links:
    // a diagnostic, not an internal error.
    std::string error;
    // Units analyzed against a library unit that was analyzed again since:
    // obsolete (13.5). A library may hold them; only their use is an error,
    // which the dependency checks of 13.5 report (FSIM-WS-002). Their stamp
    // is dropped here, so nothing reads the outdated anchors.
    std::vector<std::size_t> obsolete;
    for (std::size_t unit_index { }; unit_index < units.size(); ++unit_index) {
        const auto& unit = units[unit_index];
        if (!unit.analyzed || unit.anchors.empty()) {
            continue;
        }
        const auto unit_writes = writes.size();
        bool stale { };
        const auto& owner = unit_items(design, unit);
        // The table position of a slot's item: the unit itself for a unit
        // slot (item 0).
        const auto position_of = [&](const AnchoredSlot slot, const std::uint32_t item)
            -> std::optional<std::uint32_t> {
            if (unit_slot(slot)) {
                return item == 0U ? std::optional { static_cast<std::uint32_t>(unit_index) }
                                  : std::nullopt;
            }
            const auto& positions = slot_items(owner, slot);
            return item < positions.size() ? std::optional { positions[item] } : std::nullopt;
        };
        for (const auto& reference : unit.recomputed) {
            if (!name_slot(reference.slot)) {
                continue;
            }
            if (const auto position = position_of(reference.slot, reference.item)) {
                incomplete.insert(name_key(reference.slot, *position, reference.part));
            }
        }
        // By anchor: the target's ID, or none while the target unit is not
        // part of a projection.
        std::vector<std::optional<std::uint32_t>> resolved(unit.anchors.size());
        std::vector<bool> done(unit.anchors.size());
        const auto target_of = [&](const std::uint32_t index)
            -> std::optional<std::uint32_t> {
            if (done[index]) {
                return resolved[index];
            }
            done[index] = true;
            const auto& anchor = unit.anchors[index];
            const auto matches = directory.find(anchor);
            if (matches.empty()) {
                // Designs are linked in parts (one object, then the whole
                // design): a target unit outside this part leaves the slot
                // to the link that holds it; the anchor stays on the unit.
                // A design that lacks the unit altogether is rejected by
                // the dependency checks of 13.5 (FSIM-WS-002) and by the
                // elaborator's own library unit lookup.
                return std::nullopt;
            }
            const auto digest_of = [&](const vhdl::Unit& candidate) -> const std::string& {
                auto [digest, inserted] = digests.try_emplace(candidate.id.value());
                if (inserted) {
                    digest->second = items_digest(design, candidate, unit_items(design, candidate));
                }
                return digest->second;
            };
            const vhdl::Unit* chosen = matches.size() == 1U ? matches.front() : nullptr;
            if (chosen == nullptr) {
                // Compiler-served packages are one per edition in a design
                // that mixes editions (owner 11-23): the copy the unit was
                // analyzed against is the one with its content (its
                // edition's, for copies whose items are alike).
                for (const auto* const candidate : matches) {
                    if (candidate->standard_package_revision.empty()
                        || digest_of(*candidate) != anchor.target_digest) {
                        continue;
                    }
                    if (chosen == nullptr || candidate->standard == unit.standard) {
                        chosen = candidate;
                    }
                }
            }
            if (chosen == nullptr) {
                error = "VHDL unit " + describe(unit)
                    + " was analyzed against library unit " + describe(anchor)
                    + ", of which the linked design holds "
                    + std::to_string(matches.size()) + " units";
                return std::nullopt;
            }
            const auto& target = *chosen;
            const auto& items = unit_items(design, target);
            if (digest_of(target) != anchor.target_digest) {
                if (obsolete_units_left_unstamped == 0U) {
                    error = "VHDL unit " + describe(unit)
                        + " is obsolete (IEEE 1076-2019 13.5): library unit "
                        + describe(anchor)
                        + " was analyzed again since; analyze "
                        + describe(unit) + " again";
                    return std::nullopt;
                }
                stale = true;
                return std::nullopt;
            }
            if (anchor.space == AnchorSpace::scopes) {
                const auto order = unit_scope_order(design, target);
                if (anchor.ordinal >= order.size()) {
                    throw std::logic_error {
                        "VHDL analysis anchors: scope ordinal "
                        + std::to_string(anchor.ordinal) + " is past the scopes of "
                        + describe(anchor)
                    };
                }
                resolved[index] = order[anchor.ordinal].value();
                return resolved[index];
            }
            const auto& positions = anchor.space == AnchorSpace::declarations
                ? items.declarations
                : items.types;
            if (anchor.ordinal >= positions.size()) {
                throw std::logic_error {
                    "VHDL analysis anchors: ordinal "
                    + std::to_string(anchor.ordinal) + " is past the items of "
                    + describe(anchor)
                };
            }
            const auto position = positions[anchor.ordinal];
            resolved[index] = anchor.space == AnchorSpace::declarations
                ? design.vhdl_hir.declarations().at(position).id.value()
                : design.vhdl_hir.types().at(position).id.value();
            return resolved[index];
        };
        for (const auto& reference : unit.anchored) {
            if (reference.anchor >= unit.anchors.size()) {
                throw std::logic_error {
                    "VHDL analysis anchors: unit " + describe(unit)
                    + " names anchor " + std::to_string(reference.anchor)
                    + " of " + std::to_string(unit.anchors.size())
                };
            }
            const auto target = target_of(reference.anchor);
            if (!error.empty()) {
                return error;
            }
            if (stale) {
                break;
            }
            if (!target) {
                if (name_slot(reference.slot)) {
                    if (const auto position = position_of(reference.slot, reference.item)) {
                        incomplete.insert(name_key(reference.slot, *position, reference.part));
                    }
                }
                continue;
            }
            const auto position = position_of(reference.slot, reference.item);
            if (!position) {
                throw std::logic_error {
                    "VHDL analysis anchors: unit " + describe(unit)
                    + " has no item " + std::to_string(reference.item)
                    + " for its " + slot_name(reference.slot)
                };
            }
            writes.push_back({ reference.slot, *position,
                *target, reference.part,
                unit.anchors[reference.anchor].space == AnchorSpace::declarations });
        }
        if (stale) {
            writes.resize(unit_writes);
            obsolete.push_back(unit_index);
        }
    }
    if (!obsolete.empty()) {
        auto& mutable_units = design.vhdl_hir.mutable_units();
        for (const auto index : obsolete) {
            auto& unit = mutable_units[index];
            unit.analyzed = false;
            unit.anchors.clear();
            unit.anchored.clear();
            unit.recomputed.clear();
        }
        design.refresh_lookup_indexes();
    }
    if (writes.empty()) {
        return { };
    }
    auto& expressions = design.vhdl_hir.mutable_expressions();
    auto& statements = design.vhdl_hir.mutable_statements();
    auto& declarations = design.vhdl_hir.mutable_declarations();
    auto& types = design.vhdl_hir.mutable_types();
    auto& processes = design.vhdl_hir.mutable_processes();
    auto& instances = design.vhdl_hir.mutable_instances();
    // The component configurations of a unit with unit slots, by the
    // unit's position, numbered as for_each_component_configuration.
    std::unordered_map<std::uint32_t, std::vector<vhdl::ComponentConfiguration*>>
        configurations;
    const auto configuration_at = [&](const std::uint32_t position,
                                      const std::uint32_t ordinal) -> vhdl::ComponentConfiguration& {
        auto [found, inserted] = configurations.try_emplace(position);
        if (inserted) {
            vhdl::for_each_component_configuration(
                design.vhdl_hir.mutable_units().at(position),
                [&](const std::uint32_t, vhdl::ComponentConfiguration& item) {
                    found->second.push_back(&item);
                });
        }
        if (ordinal >= found->second.size()) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "component configuration is missing" };
        }
        return *found->second[ordinal];
    };
    // The Name a sensitivity or attribute designator slot names.
    const auto anchored_name = [&](const AnchorWrite& write) -> vhdl::Name& {
        std::optional<vhdl::Name>* name { };
        if (write.slot == AnchoredSlot::configuration_component_selected) {
            return configuration_at(write.position, write.part).component;
        }
        if (unit_slot(write.slot)) {
            auto& binding = configuration_at(write.position,
                vhdl::binding_part_ordinal(write.part)).binding;
            auto& map = write.slot == AnchoredSlot::binding_generic_formal_selected
                ? binding.generic_map
                : binding.port_map;
            const auto entry = vhdl::binding_part_entry(write.part);
            if (entry < map.size()) {
                name = write.slot == AnchoredSlot::binding_port_conversion_selected
                    ? &map[entry].conversion
                    : &map[entry].formal;
            }
        } else if (write.slot == AnchoredSlot::statement_sensitivity_selected) {
            auto& entries = statements.at(write.position).sensitivities;
            if (write.part < entries.size()) {
                name = &entries[write.part].name;
            }
        } else if (write.slot == AnchoredSlot::process_sensitivity_selected) {
            auto& entries = processes.at(write.position).sensitivities;
            if (write.part < entries.size()) {
                name = &entries[write.part].name;
            }
        } else if (write.slot == AnchoredSlot::instance_generic_formal_selected
            || write.slot == AnchoredSlot::instance_port_formal_selected) {
            auto& map = write.slot == AnchoredSlot::instance_port_formal_selected
                ? instances.at(write.position).port_map
                : instances.at(write.position).generic_map;
            if (write.part < map.size()) {
                name = &map[write.part].formal;
            }
        } else if (write.slot == AnchoredSlot::instance_generic_conversion_selected
            || write.slot == AnchoredSlot::instance_port_conversion_selected) {
            auto& map = write.slot == AnchoredSlot::instance_port_conversion_selected
                ? instances.at(write.position).port_map
                : instances.at(write.position).generic_map;
            if (write.part < map.size()) {
                name = &map[write.part].conversion;
            }
        } else if (write.slot == AnchoredSlot::statement_procedure_conversion_selected) {
            auto& arguments = statements.at(write.position).procedure_arguments;
            if (write.part < arguments.size()) {
                name = &arguments[write.part].conversion;
            }
        } else if (write.slot == AnchoredSlot::declaration_alias_target_selected
            || write.slot == AnchoredSlot::declaration_alias_target_overload) {
            name = &declarations.at(write.position).alias_target;
        } else if (auto& attribute = declarations.at(write.position).attribute) {
            name = &attribute->designator;
        }
        if (name == nullptr || !*name) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "name is missing" };
        }
        return **name;
    };
    // The context item name a context slot names (Unit::context, 12.4).
    const auto context_name = [&](const std::uint32_t position,
                                  const std::uint32_t part) -> vhdl::Name& {
        auto& context = design.vhdl_hir.mutable_units().at(position).context;
        const auto item = vhdl::context_part_item(part);
        const auto entry = vhdl::context_part_name(part);
        if (item >= context.size() || entry >= context[item].selected_names.size()) {
            throw std::logic_error { "VHDL analysis anchors: an anchored "
                                     "context item name is missing" };
        }
        return context[item].selected_names[entry];
    };
    // The resolution function Name a resolution slot names (6.3).
    const auto resolution_name = [&](const AnchoredSlot slot,
                                     const std::uint32_t position,
                                     const std::uint32_t part) -> vhdl::Name& {
        if (slot == AnchoredSlot::declaration_resolution_selected
            || slot == AnchoredSlot::declaration_resolution_overload) {
            return indication(declarations.at(position), vhdl::subtype_part)
                .resolution_function;
        }
        return indication(types.at(position), part).resolution_function;
    };
    // A written type mark bound again (its model type has its own anchor,
    // *_subtype_mark_target).
    const auto rebind_mark = [&](vhdl::SubtypeIndication& subtype, const DeclarationId selected) {
        written_mark(subtype) = selected;
    };
    // The model type a subtype indication denotes (6.3), as stored; an
    // interface type is the model type its generic type declaration
    // declares (6.5.3).
    const auto rebind_target = [&](vhdl::SubtypeIndication& subtype, const AnchorWrite& write) {
        if (write.declaration_target) {
            const auto* const generic = design.vhdl_hir.find_declaration(
                DeclarationId::from_index(write.target));
            if (generic == nullptr || !generic->declared_type) {
                throw std::logic_error { "VHDL analysis anchors: an anchored "
                                         "generic type declares no type" };
            }
            subtype.type_mark.target = *generic->declared_type;
            return;
        }
        subtype.type_mark.target = TypeId::from_index(write.target);
    };
    for (const auto& write : writes) {
        switch (write.slot) {
        case AnchoredSlot::declaration_resolution_selected:
        case AnchoredSlot::declaration_resolution_overload:
        case AnchoredSlot::type_resolution_selected:
        case AnchoredSlot::type_resolution_overload: {
            const auto key = name_key(write.slot, write.position, write.part);
            rebind_name(resolution_name(write.slot, write.position, std::get<2>(key)),
                write);
            named.insert(key);
            break;
        }
        case AnchoredSlot::expression_resolved_declaration:
            expressions.at(write.position).resolved_declaration
                = DeclarationId::from_index(write.target);
            break;
        case AnchoredSlot::expression_qualified_mark_selected: {
            auto& mark = expressions.at(write.position).qualified_type_mark;
            if (!mark) {
                throw std::logic_error {
                    "VHDL analysis anchors: an anchored qualified type mark "
                    "is missing"
                };
            }
            mark->selected = DeclarationId::from_index(write.target);
            // The rebound mark is again the result analysis stored.
            mark->analyzed = true;
            break;
        }
        case AnchoredSlot::statement_resolved_procedure:
            statements.at(write.position).resolved_procedure
                = DeclarationId::from_index(write.target);
            break;
        case AnchoredSlot::declaration_instance_origin:
            declarations.at(write.position).instance_origin
                = DeclarationId::from_index(write.target);
            break;
        case AnchoredSlot::declaration_nested_scope:
            declarations.at(write.position).nested_scope
                = ScopeId::from_index(write.target);
            break;
        case AnchoredSlot::declaration_declared_type:
            if (write.declaration_target) {
                // An interface type: the model type its generic type
                // declaration declares (6.5.3).
                const auto* const generic = design.vhdl_hir.find_declaration(
                    DeclarationId::from_index(write.target));
                if (generic == nullptr || !generic->declared_type) {
                    throw std::logic_error { "VHDL analysis anchors: an anchored "
                                             "generic type declares no type" };
                }
                declarations.at(write.position).declared_type = *generic->declared_type;
                break;
            }
            declarations.at(write.position).declared_type
                = TypeId::from_index(write.target);
            break;
        case AnchoredSlot::declaration_subtype_mark_selected:
            rebind_mark(indication(declarations.at(write.position), write.part),
                DeclarationId::from_index(write.target));
            break;
        case AnchoredSlot::type_subtype_mark_selected:
            rebind_mark(indication(types.at(write.position), write.part),
                DeclarationId::from_index(write.target));
            break;
        case AnchoredSlot::declaration_subtype_mark_target:
            rebind_target(indication(declarations.at(write.position), write.part), write);
            break;
        case AnchoredSlot::type_subtype_mark_target:
            rebind_target(indication(types.at(write.position), write.part), write);
            break;
        case AnchoredSlot::expression_type_declared:
            if (write.declaration_target) {
                // An interface type: the model type its generic type
                // declaration declares (6.5.3).
                const auto* const generic = design.vhdl_hir.find_declaration(
                    DeclarationId::from_index(write.target));
                if (generic == nullptr || !generic->declared_type) {
                    throw std::logic_error { "VHDL analysis anchors: an anchored "
                                             "generic type declares no type" };
                }
                expressions.at(write.position).type.declared = *generic->declared_type;
                break;
            }
            expressions.at(write.position).type.declared
                = TypeId::from_index(write.target);
            break;
        case AnchoredSlot::type_index_subtype_selected: {
            auto& dimensions = types.at(write.position).array_dimensions;
            if (write.part >= dimensions.size()) {
                throw std::logic_error { "VHDL analysis anchors: an anchored "
                                         "index subtype is missing" };
            }
            dimensions[write.part].index_subtype.selected
                = DeclarationId::from_index(write.target);
            dimensions[write.part].index_subtype.analyzed = true;
            break;
        }
        case AnchoredSlot::expression_name_selected:
        case AnchoredSlot::expression_name_overload: {
            auto& name = expressions.at(write.position).referenced_name;
            if (!name) {
                throw std::logic_error { "VHDL analysis anchors: an anchored "
                                         "name is missing" };
            }
            rebind_name(*name, write);
            named.insert(name_key(write.slot, write.position, write.part));
            break;
        }
        case AnchoredSlot::statement_procedure_selected:
        case AnchoredSlot::statement_procedure_overload:
            rebind_name(statements.at(write.position).procedure, write);
            named.insert(name_key(write.slot, write.position, write.part));
            break;
        case AnchoredSlot::statement_sensitivity_selected:
        case AnchoredSlot::process_sensitivity_selected:
        case AnchoredSlot::declaration_attribute_designator_selected:
        case AnchoredSlot::instance_generic_formal_selected:
        case AnchoredSlot::instance_port_formal_selected:
        case AnchoredSlot::statement_procedure_conversion_selected:
        case AnchoredSlot::instance_generic_conversion_selected:
        case AnchoredSlot::instance_port_conversion_selected:
            anchored_name(write).selected
                = DeclarationId::from_index(write.target);
            named.insert(name_key(write.slot, write.position, write.part));
            break;
        case AnchoredSlot::declaration_alias_target_selected:
        case AnchoredSlot::declaration_alias_target_overload:
            rebind_name(anchored_name(write), write);
            named.insert(name_key(write.slot, write.position, write.part));
            break;
        case AnchoredSlot::binding_generic_formal_selected:
        case AnchoredSlot::binding_port_formal_selected:
        case AnchoredSlot::binding_port_conversion_selected:
        case AnchoredSlot::configuration_component_selected:
            anchored_name(write).selected = DeclarationId::from_index(write.target);
            named.insert(name_key(write.slot, write.position, write.part));
            break;
        case AnchoredSlot::context_name_selected:
        case AnchoredSlot::context_name_overload:
            rebind_name(context_name(write.position, write.part), write);
            named.insert(name_key(write.slot, write.position, write.part));
            break;
        case AnchoredSlot::instance_target_selected:
        case AnchoredSlot::instance_target_overload:
            rebind_name(instances.at(write.position).target, write);
            named.insert(name_key(write.slot, write.position, write.part));
            break;
        }
    }
    // A name whose every cross-unit selection is bound again is the
    // analysis result once more (object projection cleared `analyzed`).
    for (const auto& key : named) {
        if (incomplete.contains(key)) {
            continue;
        }
        const auto [kind, position, part] = key;
        if (kind == 0U) {
            expressions.at(position).referenced_name->analyzed = true;
        } else if (kind == 11U) {
            resolution_name(AnchoredSlot::declaration_resolution_selected,
                position, 0U).analyzed = true;
        } else if (kind == 12U) {
            resolution_name(AnchoredSlot::type_resolution_selected, position,
                part).analyzed = true;
        } else if (kind == 1U) {
            statements.at(position).procedure.analyzed = true;
        } else if (kind == 17U) {
            context_name(position, part).analyzed = true;
        } else if (kind == 18U) {
            instances.at(position).target.analyzed = true;
        } else {
            const auto slot = kind == 2U
                ? AnchoredSlot::statement_sensitivity_selected
                : kind == 3U ? AnchoredSlot::process_sensitivity_selected
                : kind == 5U ? AnchoredSlot::instance_generic_formal_selected
                : kind == 6U ? AnchoredSlot::instance_port_formal_selected
                : kind == 7U ? AnchoredSlot::declaration_alias_target_selected
                : kind == 8U ? AnchoredSlot::statement_procedure_conversion_selected
                : kind == 9U ? AnchoredSlot::instance_generic_conversion_selected
                : kind == 10U ? AnchoredSlot::instance_port_conversion_selected
                : kind == 13U ? AnchoredSlot::binding_generic_formal_selected
                : kind == 14U ? AnchoredSlot::binding_port_formal_selected
                : kind == 15U ? AnchoredSlot::binding_port_conversion_selected
                : kind == 16U ? AnchoredSlot::configuration_component_selected
                             : AnchoredSlot::declaration_attribute_designator_selected;
            anchored_name({ slot, position, 0U, part }).analyzed = true;
        }
    }
    // The rebound slots are resolution results, which no index reads.
    design.refresh_lookup_indexes();
    return { };
}

std::string unbound_vhdl_anchor_error(const CompiledDesign& design)
{
    const auto& units = design.vhdl_hir.units();
    if (std::ranges::none_of(units, [](const vhdl::Unit& unit) {
            return unit.analyzed && !unit.anchors.empty();
        })) {
        return { };
    }
    const UnitDirectory directory { design };
    for (const auto& unit : units) {
        if (!unit.analyzed) {
            continue;
        }
        for (const auto& anchor : unit.anchors) {
            if (directory.find(anchor).empty()) {
                return "VHDL unit " + describe(unit)
                    + " was analyzed against library unit "
                    + describe(anchor)
                    + ", which the elaborated design lacks (IEEE 1076-2019 "
                      "13.5): compile it into the design's libraries, or "
                      "analyze "
                    + describe(unit) + " again";
            }
        }
    }
    return { };
}

} // namespace fsim::semantic
