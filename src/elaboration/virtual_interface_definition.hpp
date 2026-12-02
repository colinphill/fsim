// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/elaboration/occurrence.hpp"
#include "fsim/semantic/compiled_design.hpp"
#include "fsim/semantic/systemverilog_hir.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace fsim::elaboration {

/// The interface an elaborated interface instance is an instance of: the
/// definition's identity (compared wherever a virtual interface is matched to
/// instances) and its name (for diagnostics only).
struct SystemVerilogInterfaceInstanceType {
    std::string name;
    semantic::UnitId unit;
};

/// One element of an interface port array of a child occurrence (IEEE
/// 1800-2023 25.5): the port's key and the element's indices, leftmost first.
struct InterfacePortElementKey {
    InterfacePortKey port;
    std::vector<std::int64_t> indices;

    bool operator==(const InterfacePortElementKey&) const = default;
};

struct InterfacePortElementKeyHash {
    [[nodiscard]] std::size_t operator()(
        const InterfacePortElementKey& key) const noexcept
    {
        auto seed = InterfacePortKeyHash { }(key.port);
        for (const auto index : key.indices) {
            seed ^= std::hash<std::int64_t> { }(index) + 0x9e3779b97f4a7c15ULL
                + (seed << 6U) + (seed >> 2U);
        }
        return seed;
    }
};

/// By occurrence (OccurrenceId value, gate BE H2/H3): each interface
/// instance's handle and type, made when the handle is reserved, and each
/// instance's and loop-generate iteration's specialization.
// The module instance that defines a subroutine a modport exports (IEEE
// 1800-2023 25.7.3): its occurrence (gate BE H6) and its path, the name the
// call's frame is reported under.
struct InterfaceExport {
    std::string path;
    std::optional<OccurrenceId> occurrence;
};
// Keyed "<interface handle>:<subroutine name>[#n]".
using InterfaceExportMap = std::unordered_map<std::string, InterfaceExport>;

struct OccurrenceInterfaceTables {
    std::unordered_map<std::uint32_t, std::uint64_t> handles;
    std::unordered_map<std::uint32_t, SystemVerilogInterfaceInstanceType> types;
    std::unordered_map<std::uint32_t,
        std::shared_ptr<const semantic::SpecializedHirUnit>>
        specializations;
    // A SystemVerilog instance's published SpecializationInfo, by its
    // position in the design's table.
    std::unordered_map<std::uint32_t, std::uint32_t> specialization_positions;
    // The instance occurrence each class_instance_environment identity (the
    // design element instance whose classes it specializes, 6.22) was made
    // for: an identity, compared whole.
    std::unordered_map<std::string, std::uint32_t> environment_occurrences;
    // A SystemVerilog generate block's specialized unit (an iteration's binds
    // its genvar, IEEE 1800-2023 27.4), by the block's occurrence: what its
    // parameters evaluate in when another scope reads them (23.6).
    std::unordered_map<std::uint32_t,
        std::shared_ptr<const semantic::SpecializedHirUnit>>
        generate_units;
    // The declarations of each generate block occurrence's own region,
    // sorted: alternative arms labelled alike share one scope (IEEE
    // 1800-2023 27.5), and a name in it denotes the elaborated arm's
    // declaration (gate BE 46-BE).
    std::unordered_map<std::uint32_t, std::vector<semantic::DeclarationId>>
        generate_declarations;
    // The interface instance handle each element of an interface port array
    // is bound to (25.5; gate BE R3 port half).
    std::unordered_map<InterfacePortElementKey, std::uint64_t,
        InterfacePortElementKeyHash>
        port_element_handles;
};

/// The interface definition a virtual interface type written in unit `owner`
/// designates (IEEE 1800-2023 25.9, 3.13, 33): the interface of that name in
/// the library of the writing unit, the identity elaboration binds the
/// virtual interface variable to. Null when the type is not a virtual
/// interface or no such interface is defined.
[[nodiscard]] const semantic::sv::Unit* virtual_interface_definition(
    const semantic::CompiledDesign& design, semantic::UnitId owner,
    const semantic::sv::TypeReference& type);

/// The same for a type written in scope `scope` (the unit that owns the
/// scope is the writing unit).
[[nodiscard]] const semantic::sv::Unit* virtual_interface_definition(
    const semantic::CompiledDesign& design, semantic::ScopeId scope,
    const semantic::sv::TypeReference& type);

} // namespace fsim::elaboration
