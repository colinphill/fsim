// SPDX-License-Identifier: Apache-2.0
#include "vhdl_component_binding.hpp"

#include "compiled_design_vhdl_analysis_internal.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <algorithm>
#include <numeric>
#include <string_view>
#include <unordered_map>

namespace fsim::semantic {
namespace {

    [[nodiscard]] support::SymbolId designator(const vhdl::Declaration& formal)
    {
        return support::vhdl_symbol(!formal.spelling.empty()
                    && support::is_extended_vhdl_identifier(formal.spelling)
                ? std::string_view { formal.spelling }
                : std::string_view { formal.name });
    }

} // namespace

bool vhdl_same_base_type(const CompiledDesign& design,
    const vhdl::SubtypeIndication& left, const vhdl::SubtypeIndication& right)
{
    const auto left_type = vhdl_names::vhdl_base_type_of(design, left);
    const auto right_type = vhdl_names::vhdl_base_type_of(design, right);
    if (!left_type || !right_type) {
        return false;
    }
    if (left_type == right_type) {
        return true;
    }
    using Kind = vhdl::TypeIdentity::Kind;
    return left_type.kind == Kind::declared && right_type.kind == Kind::declared
        && design.vhdl_same_root_across_editions(left_type.declared,
            right_type.declared,
            [&](const TypeId type) -> std::optional<TypeId> {
                const auto* const base = vhdl_base_type_definition(design, type);
                return base == nullptr ? std::nullopt : std::optional { base->id };
            });
}

std::optional<std::vector<std::size_t>> vhdl_default_binding_pairing(
    const CompiledDesign& design, const std::span<const DeclarationId> locals,
    const std::span<const DeclarationId> formals)
{
    std::unordered_map<std::uint32_t, std::size_t> by_designator;
    by_designator.reserve(formals.size());
    for (std::size_t index { }; index < formals.size(); ++index) {
        const auto formal = design.find_declaration(formals[index]);
        if (formal && formal->vhdl != nullptr) {
            by_designator.try_emplace(designator(*formal->vhdl).index(), index);
        }
    }
    const auto has_formal = [&](const DeclarationId id) {
        const auto local = design.find_declaration(id);
        return local && local->vhdl != nullptr
            && by_designator.contains(designator(*local->vhdl).index());
    };
    std::vector<std::size_t> pairing;
    pairing.reserve(locals.size());
    for (const auto id : locals) {
        const auto local = design.find_declaration(id);
        const auto named = local && local->vhdl != nullptr
            ? by_designator.find(designator(*local->vhdl).index())
            : by_designator.end();
        if (named == by_designator.end()) {
            // Not 7.3.3, which makes this an error: interfaces of one size
            // without a common name still pair by position, because existing
            // tests expect it; removing this waits for their edits.
            if (locals.size() != formals.size()
                || std::ranges::any_of(locals, has_formal)) {
                return std::nullopt;
            }
            pairing.resize(locals.size());
            std::iota(pairing.begin(), pairing.end(), std::size_t { });
            return pairing;
        }
        pairing.push_back(named->second);
    }
    return pairing;
}

} // namespace fsim::semantic
