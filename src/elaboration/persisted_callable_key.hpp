// SPDX-License-Identifier: Apache-2.0
#pragma once

// A shared-program key spelled for another link (REPLAN R8c, the persisted
// lowered-body cache): the key Lowerer::hir_shared_subprogram_key makes,
// with every HIR id spelled by unit (HirIdSpelling) and every signal shape
// by its numbers. A key holding an object of this design (an occurrence, an
// overlay class, a class specialization, a container object, a shape that
// names a signal) has no persisted spelling: its body is not cached.

#include "fsim/elaboration/callable_key.hpp"
#include "fsim/elaboration/elaborator.hpp"
#include "fsim/semantic/compiled_design_specialization.hpp"
#include "hir_id_spelling.hpp"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace fsim::elaboration {

struct PersistedCallableKey {
    // The spelled key: equal bytes name the same program in any link whose
    // units (below) hold the same content.
    std::string bytes;
    // The units its HIR ids are spelled by (logical keys, first use first).
    std::vector<std::string> units;

    friend bool operator==(const PersistedCallableKey&, const PersistedCallableKey&)
        = default;
};

// The overlay of each SystemVerilog overlay class a key names
// (module_specialization_body; HierarchyBuilder::overlay_class), as the
// lowering met it.
using KeyOverlays = std::unordered_map<std::uint64_t, semantic::SpecializedHirOverlay>;

// What a design object a key names is spelled by: words and spelled HIR
// ids (their units become the key's).
class KeyContainerSink {
public:
    virtual void word(std::uint64_t value) = 0;
    virtual void spelled(SpelledHirId id) = 0;

protected:
    ~KeyContainerSink() = default;
};
// Spells a container a key names (a protected object's member storage in a
// method frame's key), false when it has no spelling (REPLAN R8).
using KeyContainers = std::function<bool(std::uint32_t container, KeyContainerSink&)>;

[[nodiscard]] std::optional<PersistedCallableKey> persisted_shared_key(
    const CallableKey& key, const HirIdSpelling& spelling,
    std::span<const SignalShapeIds> shapes, std::string* refusal = nullptr,
    const KeyOverlays* overlays = nullptr, const KeyContainers* containers = nullptr);

} // namespace fsim::elaboration
