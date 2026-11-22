// SPDX-License-Identifier: Apache-2.0
#include "fsim/semantic/vhdl_native_intrinsics.hpp"

#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/vhdl_hir.hpp"
#include "fsim/support/design_library.hpp"
#include "fsim/support/vhdl_identifier.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

// Native intrinsic stamp (gate BD build D2). The declarations of a covered
// package are the items of its declarative part (IEEE 1076-2019 4.7), which
// vhdl::Unit::declarations lists in source order: the HIR builder merges the
// parser's per-category vectors by source offset
// (VhdlHirBuilder::add_unit_declarations), and lists only the declarations
// the package itself makes (enumeration literals, record elements and
// formal parameters are children, not entries). The generated table lists
// the same items in the same source order (scripts/
// generate_vhdl_native_intrinsics.py), so the i-th declaration takes
// the i-th id of the package's list (0: an item that stays ordinary VHDL);
// the count and the designators are checked.
//
// A generic package (IEEE.FIXED_GENERIC_PKG, IEEE.FLOAT_GENERIC_PKG) lists
// its generic interface declarations before its items; they are not table
// items. An instance of a covered template (IEEE 1076-2019 4.9; the parser's
// expansion records the template in vhdl::Unit::package_instance_template,
// gate BD2 E2) is a package of its own library whose declarations are the
// instance's generic constants followed by the template's items: the leading
// declarations beyond the template's item count are the generic constants,
// and the items take the template's ids (a designator mismatch is an error).
namespace fsim::semantic {
namespace {

[[nodiscard]] std::string_view unquoted(const std::string_view text) noexcept
{
    if (text.size() >= 2U && text.front() == '"' && text.back() == '"') {
        return text.substr(1U, text.size() - 2U);
    }
    return text;
}

// The designator of a table key: the text after the kind up to the first
// '(' (subprogram), '=' (alias) or '#' (duplicate suffix); an operator
// symbol is read to its closing quotation mark.
[[nodiscard]] std::string_view key_designator(const std::string_view key)
{
    const auto bar = key.find('|');
    if (bar == std::string_view::npos) {
        throw std::logic_error { "VHDL native intrinsics: malformed key "
            + std::string { key } };
    }
    const auto rest = key.substr(bar + 1U);
    if (!rest.empty() && rest.front() == '"') {
        const auto close = rest.find('"', 1U);
        if (close == std::string_view::npos) {
            throw std::logic_error { "VHDL native intrinsics: malformed key "
                + std::string { key } };
        }
        return rest.substr(0U, close + 1U);
    }
    return rest.substr(0U, rest.find_first_of("(=#"));
}

[[nodiscard]] bool same_designator(
    const std::string_view declared, const std::string_view keyed)
{
    return support::ascii_lower(unquoted(declared))
        == support::ascii_lower(unquoted(keyed));
}

[[nodiscard]] bool generic_interface(const vhdl::DeclarationForm form) noexcept
{
    using vhdl::DeclarationForm;
    return form == DeclarationForm::generic_constant
        || form == DeclarationForm::generic_type
        || form == DeclarationForm::generic_function
        || form == DeclarationForm::generic_procedure
        || form == DeclarationForm::generic_package;
}

// "library.name" (lower case) of a package instance's template.
[[nodiscard]] std::pair<std::string_view, std::string_view> template_parts(
    const std::string_view text) noexcept
{
    const auto dot = text.find('.');
    if (dot == std::string_view::npos) {
        return { };
    }
    return { text.substr(0U, dot), text.substr(dot + 1U) };
}

// Stamps one package declaration: a covered package of `standard`, or an
// instance of a covered template. Returns whether a declaration changed;
// `instances_only` leaves every unit that is not such an instance alone.
bool stamp_unit(CompiledDesign& design, const vhdl::Unit& unit,
    const frontend::VhdlStandard standard, const bool instances_only)
{
    const auto table = vhdl_native_intrinsics();
    bool changed = false;
    do {
        // A package declaration (not a package body) of library IEEE or STD.
        if (unit.kind != vhdl::UnitKind::package
            || !unit.primary_name.empty() || unit.extended_name) {
            continue;
        }
        auto library = support::ascii_lower(
            support::normalized_library(unit.library));
        auto package = support::ascii_lower(unit.name);
        const std::string package_name = library + "." + package;
        auto items = instances_only
            ? std::span<const std::uint32_t> { }
            : vhdl_native_package_items(standard, library, package);
        // An instance of a covered template takes the template's ids.
        std::size_t generic_constants { };
        bool instance { };
        if (items.empty() && !unit.package_instance_template.empty()) {
            const auto [template_library, template_package]
                = template_parts(unit.package_instance_template);
            items = vhdl_native_package_items(
                standard, template_library, template_package);
            if (!items.empty()) {
                library = std::string { template_library };
                package = std::string { template_package };
                instance = true;
                if (unit.declarations.size() < items.size()) {
                    throw std::logic_error { "VHDL native intrinsics: package "
                        + package_name + " (an instance of " + library + "."
                        + package + ") declares " + std::to_string(unit.declarations.size())
                        + " items but its template has "
                        + std::to_string(items.size()) };
                }
                generic_constants = unit.declarations.size() - items.size();
            }
        }
        if (items.empty()) {
            continue;
        }
        std::size_t next { };
        std::size_t skipped { };
        for (const auto id : unit.declarations) {
            const auto* declaration = design.vhdl_hir.find_declaration(id);
            if (declaration == nullptr) {
                throw std::logic_error { "VHDL native intrinsics: package "
                    + package_name + " lists a missing declaration" };
            }
            if (skipped < generic_constants
                || (!instance && next == 0U
                    && generic_interface(declaration->form))) {
                // The generic constants of an instance; the generic
                // interface of a template (neither is a table item).
                ++skipped;
                continue;
            }
            if (next >= items.size()) {
                throw std::logic_error { "VHDL native intrinsics: package "
                    + package_name + " declares more items than the table ("
                    + std::to_string(items.size()) + "); item "
                    + declaration->name };
            }
            const auto intrinsic = items[next];
            if (intrinsic == 0U) {
                // An item that stays ordinary VHDL (X01, CopyRightNotice).
                ++next;
                continue;
            }
            if (intrinsic > table.size()) {
                throw std::logic_error { "VHDL native intrinsics: package "
                    + package_name + " item " + declaration->name
                    + " has an invalid table id" };
            }
            const auto& row = table[intrinsic - 1U];
            if (row.library != library || row.package != package
                || !same_designator(
                    declaration->name, key_designator(row.key))) {
                throw std::logic_error { "VHDL native intrinsics: package "
                    + package_name + " item " + std::to_string(next + 1U)
                    + " is " + declaration->name + " but the table has "
                    + std::string { row.key } };
            }
            design.vhdl_hir.mutable_declarations()[id.value()]
                .native_intrinsic
                = intrinsic;
            changed = true;
            ++next;
        }
        if (next != items.size()) {
            throw std::logic_error { "VHDL native intrinsics: package "
                + package_name + " declares " + std::to_string(next)
                + " items but the table has " + std::to_string(items.size()) };
        }
    } while (false);
    return changed;
}

} // namespace

void stamp_vhdl_native_intrinsics(
    CompiledDesign& design, const frontend::VhdlStandard standard)
{
    bool changed = false;
    for (const auto& unit : design.vhdl_hir.units()) {
        changed = stamp_unit(design, unit, standard, false) || changed;
    }
    if (changed) {
        // The stamp changes no field the lookup indexes read.
        design.refresh_lookup_indexes();
    }
}

void stamp_vhdl_native_instance(CompiledDesign& design,
    const std::size_t unit_index, const frontend::VhdlStandard standard)
{
    const auto& units = design.vhdl_hir.units();
    if (unit_index >= units.size()) {
        throw std::logic_error {
            "VHDL native intrinsics: an instance unit is missing" };
    }
    if (stamp_unit(design, units[unit_index], standard, true)) {
        // The stamp changes no field the lookup indexes read.
        design.refresh_lookup_indexes();
    }
}

} // namespace fsim::semantic
