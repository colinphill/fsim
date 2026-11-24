// SPDX-License-Identifier: Apache-2.0
#include "application_internal.hpp"
#include "fsim/semantic/vhdl_subtype_marks.hpp"

#include <algorithm>
#include <span>
#include <utility>
#include <vector>

namespace fsim::app::application_detail {
namespace {

namespace vh = semantic::vhdl;

class ModeViewComposer final {
public:
    ModeViewComposer(vh::Hir& hir, std::vector<std::uint32_t> positions)
        : hir_(hir)
        , states_(hir.declarations().size(), 0)
        , positions_(std::move(positions))
    {
    }

    void compose_all()
    {
        for (const auto index : positions_) {
            if (hir_.declarations()[index].mode_view) {
                (void)compose(index);
            }
        }
        bind_interfaces();
    }

private:
    [[nodiscard]] const vh::TypeDefinition* type_definition(
        const semantic::TypeId id) const
    {
        const auto* const result = hir_.find_type(id);
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over the
            // type table by id.
            const auto found = std::ranges::find_if(
                hir_.types(),
                [&](const vh::TypeDefinition& type) {
                    return type.id == id;
                });
            const auto* const old_result
                = found == hir_.types().end() ? nullptr : &*found;
            if (result != old_result) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_vhdl_mode_view.cpp:type_definition: type by "
                    "id");
            }
        }
        return result;
    }

    [[nodiscard]] const vh::TypeDefinition* terminal_type(
        const vh::SubtypeIndication& subtype) const
    {
        auto id = subtype.type_mark.target;
        std::vector<semantic::TypeId> visited;
        while (id.valid()
               && std::ranges::find(visited, id) == visited.end()) {
            visited.push_back(id);
            const auto* definition = type_definition(id);
            if (definition == nullptr) {
                return nullptr;
            }
            if (definition->form != vh::TypeForm::subtype
                && definition->form != vh::TypeForm::alias) {
                return definition;
            }
            id = definition->base.type_mark.target;
        }
        return nullptr;
    }

    [[nodiscard]] bool compatible(
        const vh::SubtypeIndication& left,
        const vh::SubtypeIndication& right) const
    {
        const auto* left_type = denoted_type(left);
        const auto* right_type = denoted_type(right);
        return left_type != nullptr && right_type != nullptr
            && left_type->id == right_type->id;
    }

    [[nodiscard]] bool resolved_subtype(
        const vh::SubtypeIndication& subtype) const
    {
        auto current = &subtype;
        std::vector<semantic::TypeId> visited;
        while (current != nullptr) {
            if (!current->resolution_function.spelling.empty()
                || !current->resolution_function.canonical.empty()) {
                return true;
            }
            const auto id = current->type_mark.target;
            if (!id.valid()
                || std::ranges::find(visited, id) != visited.end()) {
                return false;
            }
            visited.push_back(id);
            const auto* definition = type_definition(id);
            if (definition == nullptr
                || (definition->form != vh::TypeForm::subtype
                    && definition->form != vh::TypeForm::alias)) {
                return false;
            }
            current = &definition->base;
        }
        return false;
    }

    [[nodiscard]] std::optional<std::size_t> declaration_index(
        const semantic::DeclarationId id) const
    {
        const auto* found = hir_.find_declaration(id);
        if (semantic::detail::verify_lookup_shadow()) {
            // BD2 E2 shadow (verify only): the 2ca63ec8 find_if over the
            // declaration table by id.
            const auto old_found = std::ranges::find_if(
                hir_.declarations(),
                [&](const vh::Declaration& declaration) {
                    return declaration.id == id;
                });
            const auto* const old_result
                = old_found == hir_.declarations().end() ? nullptr
                                                         : &*old_found;
            if (old_result != found) {
                semantic::detail::lookup_shadow_mismatch(
                    "application_vhdl_mode_view.cpp:declaration_index: "
                    "declaration by id");
            }
        }
        if (found == nullptr) {
            return std::nullopt;
        }
        return static_cast<std::size_t>(found - hir_.declarations().data());
    }

    // The mode view a view name denotes, as name analysis stored it (IEEE
    // 1076-2019 6.5.2, 12.3; gate BD2 K3: the views are composed after
    // analysis, on the stored names); nullptr when it denotes none.
    [[nodiscard]] const vh::Declaration* denoted_view(
        const vh::Name& reference) const
    {
        if (!reference.analyzed || !reference.selected) {
            return nullptr;
        }
        const auto index = declaration_index(*reference.selected);
        return index && hir_.declarations()[*index].mode_view
            ? &hir_.declarations()[*index]
            : nullptr;
    }

    // The type a subtype indication denotes: its type mark's target, else
    // the type its analyzed written mark's declaration declares (6.3,
    // 12.3).
    [[nodiscard]] const vh::TypeDefinition* denoted_type(
        const vh::SubtypeIndication& subtype) const
    {
        if (const auto* const type = terminal_type(subtype)) {
            return type;
        }
        if (!subtype.written_type_mark || !subtype.written_type_mark->analyzed) {
            return nullptr;
        }
        vh::SubtypeIndication marked;
        marked.type_mark.target = vh::mark_target(hir_, *subtype.written_type_mark);
        return terminal_type(marked);
    }

    void bind_interfaces()
    {
        for (const auto position : positions_) {
            auto& interface = hir_.mutable_declarations()[position];
            if (!interface.interface_view) {
                continue;
            }
            auto& profile = *interface.interface_view;
            const auto* view = denoted_view(profile.view);
            if (view == nullptr) {
                profile.composition = vh::ModeViewCompositionState::invalid;
                continue;
            }
            profile.view.selected = view->id;
            profile.view.overloads = { view->id };
            profile.composition = view->mode_view->composition;
            if (profile.composition
                != vh::ModeViewCompositionState::complete) {
                continue;
            }
            profile.elements = view->mode_view->elements;
            if (profile.converse) {
                apply_converse(profile.elements);
            }
            // A record view interface without a subtype indication of its
            // own has the view's record subtype (6.5.2): name analysis gave
            // it (complete_view_interfaces) before typing.
            if (!interface.subtype) {
                profile.composition = vh::ModeViewCompositionState::invalid;
                profile.elements.clear();
                continue;
            }
            bool compatible_subtype = false;
            const auto* interface_type = denoted_type(*interface.subtype);
            if (profile.form == vh::ModeViewElementForm::record_view) {
                const auto* view_type = denoted_type(
                    view->mode_view->record_subtype);
                compatible_subtype = interface_type != nullptr
                    && view_type != nullptr
                    && interface_type->id == view_type->id;
            } else if (interface_type != nullptr
                       && interface_type->form == vh::TypeForm::array
                       && interface_type->element_subtype) {
                compatible_subtype = compatible(
                    *interface_type->element_subtype,
                    view->mode_view->record_subtype);
            }
            if (!compatible_subtype) {
                profile.composition = vh::ModeViewCompositionState::invalid;
                profile.elements.clear();
            }
        }
    }

    [[nodiscard]] bool structurally_applicable(
        const vh::ModeViewElement& element,
        const vh::SubtypeIndication& subtype) const
    {
        const auto* type = denoted_type(subtype);
        if (type == nullptr) {
            return false;
        }
        const auto* const referenced = element.referenced_view
            ? denoted_view(*element.referenced_view)
            : nullptr;
        if (referenced == nullptr) {
            return false;
        }
        const auto& view_subtype = referenced->mode_view->record_subtype;
        if (element.form == vh::ModeViewElementForm::record_view) {
            return type->form == vh::TypeForm::record
                && compatible(subtype, view_subtype);
        }
        return element.form == vh::ModeViewElementForm::array_view
            && type->form == vh::TypeForm::array
            && type->element_subtype
            && compatible(*type->element_subtype, view_subtype);
    }

    [[nodiscard]] static vh::Direction converse_direction(
        const vh::Direction direction) noexcept
    {
        switch (direction) {
        case vh::Direction::input:
            return vh::Direction::output;
        case vh::Direction::output:
            return vh::Direction::input;
        case vh::Direction::inout:
            return vh::Direction::inout;
        case vh::Direction::buffer:
            return vh::Direction::input;
        default:
            return vh::Direction::unknown;
        }
    }

    static void apply_converse(std::vector<vh::ModeViewElement>& elements)
    {
        for (auto& element : elements) {
            if (element.form == vh::ModeViewElementForm::direction) {
                element.direction = converse_direction(element.direction);
            }
            apply_converse(element.elements);
        }
    }

    [[nodiscard]] vh::ModeViewCompositionState compose(
        const std::size_t index)
    {
        auto& declarations = hir_.mutable_declarations();
        auto& declaration = declarations[index];
        if (!declaration.mode_view) {
            return vh::ModeViewCompositionState::invalid;
        }
        auto& profile = *declaration.mode_view;
        if (states_[index] == 2) {
            return profile.composition;
        }
        if (states_[index] == 1) {
            profile.composition = vh::ModeViewCompositionState::recursive;
            return profile.composition;
        }

        states_[index] = 1;
        if (profile.converse_of) {
            const auto* referenced = denoted_view(*profile.converse_of);
            const auto referenced_index = referenced == nullptr
                ? std::optional<std::size_t>{}
                : declaration_index(referenced->id);
            if (!referenced_index || *referenced_index == index
                || !declarations[*referenced_index].mode_view) {
                states_[index] = 2;
                profile.composition =
                    vh::ModeViewCompositionState::invalid;
                return profile.composition;
            }
            const auto nested = compose(*referenced_index);
            if (nested != vh::ModeViewCompositionState::complete) {
                states_[index] = 2;
                profile.composition = nested;
                return profile.composition;
            }
            const auto& source =
                *declarations[*referenced_index].mode_view;
            profile.record_subtype = source.record_subtype;
            profile.elements = source.elements;
            apply_converse(profile.elements);
            states_[index] = 2;
            profile.composition = vh::ModeViewCompositionState::complete;
            return profile.composition;
        }
        auto result = vh::ModeViewCompositionState::complete;
        const auto* record = denoted_type(profile.record_subtype);
        if (record == nullptr || record->form != vh::TypeForm::record
            || resolved_subtype(profile.record_subtype)
            || record->record_elements.size() != profile.elements.size()) {
            result = vh::ModeViewCompositionState::invalid;
        } else {
            // Each element of the record type exactly once (6.5.2), by the
            // element name analysis resolved each designator to
            // (ModeViewElement::record_element; gate BD2 K3).
            std::vector<bool> covered(record->record_elements.size());
            for (auto& element : profile.elements) {
                if (!element.record_element
                    || *element.record_element >= record->record_elements.size()
                    || covered[*element.record_element]) {
                    result = vh::ModeViewCompositionState::invalid;
                    continue;
                }
                covered[*element.record_element] = true;
                const auto* const member
                    = &record->record_elements[*element.record_element];
                element.subtype = member->subtype;
                element.elements.clear();
                if (element.form == vh::ModeViewElementForm::direction) {
                    continue;
                }
                const auto* const referenced_view = element.referenced_view
                    ? denoted_view(*element.referenced_view)
                    : nullptr;
                if (!structurally_applicable(element, member->subtype)
                    || referenced_view == nullptr) {
                    result = vh::ModeViewCompositionState::invalid;
                    continue;
                }
                const auto referenced = declaration_index(referenced_view->id);
                if (!referenced) {
                    result = vh::ModeViewCompositionState::invalid;
                    continue;
                }
                const auto nested = compose(*referenced);
                if (nested == vh::ModeViewCompositionState::complete) {
                    element.elements =
                        declarations[*referenced].mode_view->elements;
                } else if (nested
                           == vh::ModeViewCompositionState::recursive) {
                    result = vh::ModeViewCompositionState::recursive;
                } else if (result
                           != vh::ModeViewCompositionState::recursive) {
                    result = vh::ModeViewCompositionState::invalid;
                }
            }
        }
        states_[index] = 2;
        profile.composition = result;
        return result;
    }

    vh::Hir& hir_;
    std::vector<unsigned char> states_;
    // The declarations of the analyzed units, in table order.
    std::vector<std::uint32_t> positions_;
};

} // namespace

void compose_vhdl_mode_views(semantic::CompiledDesign& design,
    const std::span<const semantic::UnitId> units)
{
    std::vector<std::uint32_t> positions;
    for (const auto unit : units) {
        if (const auto* const items = design.vhdl_unit_items(unit)) {
            positions.insert(
                positions.end(), items->declarations.begin(), items->declarations.end());
        }
    }
    std::ranges::sort(positions);
    positions.erase(std::ranges::unique(positions).begin(), positions.end());
    ModeViewComposer composer { design.vhdl_hir, std::move(positions) };
    composer.compose_all();
}

bool validate_vhdl_mode_view_hir(
    const vh::Hir& hir,
    diagnostic::Engine& diagnostics)
{
    bool valid = true;
    for (const auto& declaration : hir.declarations()) {
        if (declaration.mode_view
            && declaration.mode_view->composition
                != vh::ModeViewCompositionState::complete) {
            diagnostics.error(
                "FSIM-VHDL-SEM-110",
                "mode view '" + declaration.name
                    + "' must cover one unresolved record type with "
                      "compatible nested record or array element views");
            valid = false;
        }
        if (declaration.interface_view
            && declaration.interface_view->composition
                != vh::ModeViewCompositionState::complete) {
            diagnostics.error(
                "FSIM-VHDL-SEM-111",
                "view-based interface '" + declaration.name
                    + "' requires a record subtype compatible with its "
                      "view, or an array subtype with a compatible element");
            valid = false;
        }
    }
    return valid;
}

} // namespace fsim::app::application_detail
