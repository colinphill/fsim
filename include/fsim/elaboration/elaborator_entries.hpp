// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/elaboration/elaborator.hpp"
#include "fsim/elaboration/vital_wire_sources.hpp"

#include <span>
#include <string>

namespace fsim::elaboration {

/// The elaborator's entries (fsim_elaborator), version 1 of the boundary an
/// application loads the elaborator through when it first elaborates: a
/// command that does not elaborate never loads the hierarchy builder or the
/// lowerer.
struct ElaboratorEntriesV1 {
    ElaborationResult (*elaborate)(const semantic::CompiledDesign& compiled,
        std::span<const Root> roots, std::span<const Binding> bindings,
        std::span<const SystemCInstanceDescription> systemc_instances,
        SystemCFactoryProvider* systemc_provider,
        std::span<const std::string> search_libraries,
        const CoverageHirContext* coverage,
        std::span<const UserSystemTask> user_system_tasks);
    VitalWireSourcesResult (*apply_vital_wire_sources)(
        ElaboratedDesignState& state,
        std::span<const VitalWireLocations> locations);
};

} // namespace fsim::elaboration

extern "C" const fsim::elaboration::ElaboratorEntriesV1*
fsim_elaborator_entries_v1();
