// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "fsim/semantic/compiled_design.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fsim::semantic {

struct CompiledLinkResult {
    std::optional<CompiledDesign> design;
    std::string error;
    std::string diagnostic_code { };

    [[nodiscard]] bool ok() const noexcept
    {
        return design.has_value() && error.empty();
    }
};

/// While alive on this thread, compiled-HIR bundles loaded from checksummed
/// objects and libraries are trusted: linking, projection and decoding skip
/// the structural re-validation their producer ran before serializing them.
/// FSIM_VERIFY_ARTIFACT=1 keeps every check.
class TrustedCompiledHirLoad {
public:
    TrustedCompiledHirLoad() noexcept;
    ~TrustedCompiledHirLoad();
    TrustedCompiledHirLoad(const TrustedCompiledHirLoad&) = delete;
    TrustedCompiledHirLoad& operator=(const TrustedCompiledHirLoad&) = delete;

    [[nodiscard]] static bool active() noexcept;

private:
    bool previous_ { };
};

/// Rebuild deterministic source-dependency and external-reference records from
/// the owning semantic model and both HIRs. Existing records are replaced.
void refresh_compiled_design_metadata(CompiledDesign& design);

/// Merge independently decoded compiled-HIR bundles. Every dense ID in later
/// bundles is relocated by the preceding record counts before external names
/// are resolved against the combined unit table. VHDL names keep what
/// compile-time analysis stored (gate BD2 K3); a link resolves none by its
/// spelling.
[[nodiscard]] CompiledLinkResult link_compiled_designs(
    std::vector<CompiledDesign> inputs);

/// Project one logical library into a self-contained bundle. Semantic and HIR
/// IDs are made dense again; references to declarations outside the selected
/// library remain name-based unresolved edges for the linker.
[[nodiscard]] CompiledLinkResult extract_compiled_library(
    const CompiledDesign& design,
    std::string_view library);

/// Consume a bundle when the selected library covers every owning and
/// auxiliary record. Partial selections retain the ordinary projection
/// behavior.
[[nodiscard]] CompiledLinkResult extract_compiled_library(
    CompiledDesign&& design,
    std::string_view library);

/// Project a deterministic set of logical libraries into one self-contained
/// bundle. This is used by persistent artifacts that must carry the
/// compiler-owned package HIR needed to link their primary library without
/// reparsing syntax at load time.
[[nodiscard]] CompiledLinkResult extract_compiled_libraries(
    const CompiledDesign& design,
    std::span<const std::string> libraries);

/// Consume a bundle when the selected libraries cover every owning and
/// auxiliary record. Partial selections retain the ordinary projection
/// behavior.
[[nodiscard]] CompiledLinkResult extract_compiled_libraries(
    CompiledDesign&& design,
    std::span<const std::string> libraries);

/// Project selected semantic units and the named supporting libraries into a
/// self-contained bundle. Records owned by omitted units become unresolved
/// name-based edges and are resolved when independently published bundles are
/// linked.
[[nodiscard]] CompiledLinkResult extract_compiled_units(
    const CompiledDesign& design,
    std::span<const UnitId> units,
    std::span<const std::string> supporting_libraries);

struct CompiledUdpIdentity {
    std::string library;
    std::string name;
};

/// Project an explicit catalog selection, including declarations which do not
/// have a semantic unit identity. Classes omitted from the selection are
/// removed even when their enclosing compilation unit remains selected.
[[nodiscard]] CompiledLinkResult extract_compiled_objects(
    const CompiledDesign& design,
    std::span<const UnitId> units,
    std::span<const std::string> class_identities,
    std::span<const CompiledUdpIdentity> udp_identities,
    std::span<const std::string> supporting_libraries = {});

/// The same selection of a design the caller gives up: when it selects every
/// unit, class and primitive, the design itself is returned, not normalized
/// (a caller that links the result, whose link finalizes it); otherwise as
/// above.
[[nodiscard]] CompiledLinkResult extract_compiled_objects(
    CompiledDesign&& design,
    std::span<const UnitId> units,
    std::span<const std::string> class_identities,
    std::span<const CompiledUdpIdentity> udp_identities,
    std::span<const std::string> supporting_libraries = {});

/// One object's selection for extract_compiled_object_set().
struct CompiledObjectSelection {
    std::span<const UnitId> units;
    std::span<const std::string> class_identities;
    std::span<const CompiledUdpIdentity> udp_identities;
};

/// Receives the projection of selection `index`; returns false to stop.
using CompiledObjectConsumer
    = std::function<bool(std::size_t index, CompiledLinkResult projection)>;

/// extract_compiled_objects() for several objects of one design. The input
/// design's structure is checked once rather than once per object, and each
/// projection is handed to `consume` before the next is built, so only one
/// is alive at a time. Returns false when `consume` stopped the walk.
bool extract_compiled_object_set(const CompiledDesign& design,
    std::span<const CompiledObjectSelection> selections,
    std::span<const std::string> supporting_libraries,
    const CompiledObjectConsumer& consume);

/// Project every logical library except the named libraries into a
/// self-contained bundle. This is used when decoded compiled libraries must
/// replace compatibility-only syntax sidecars in a combined workspace.
[[nodiscard]] CompiledLinkResult exclude_compiled_libraries(
    const CompiledDesign& design,
    std::span<const std::string> libraries);

/// As above, keeping the named units of the excluded libraries.
[[nodiscard]] CompiledLinkResult exclude_compiled_libraries(
    const CompiledDesign& design,
    std::span<const std::string> libraries,
    std::span<const UnitId> kept_units);

} // namespace fsim::semantic
