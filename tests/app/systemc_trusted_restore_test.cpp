// SPDX-License-Identifier: Apache-2.0
// A design restored from a trusted artifact against its canonical path table
// (the simulate load: DeferredProgramValidation + TrustedArtifactLoad +
// CanonicalHierarchyPaths) finds a SystemC object's signal by the object's
// name, as an untrusted restore and the elaborated design do
// (ElaboratedDesign::find_signal's SystemC fallback, gate BD2 E1 R1b).
#include "runtime_direct_artifact_rows_test_support.hpp"
#include "fsim/semantic/hierarchy_path.hpp"

#include <cassert>
#include <optional>
#include <utility>

namespace {

using namespace fsim::app::direct_artifact_rows_test;
namespace elaboration = fsim::elaboration;

void test_trusted_restore_finds_systemc_signal_names()
{
    auto state = make_state();
    const auto signal = state.signal_names.front().second;
    state.systemc_objects.push_back({ elaboration::SystemCNamedObjectKind::module,
        1U, "top.sc_probe", "top", "probe", std::nullopt, std::nullopt, { } });
    state.systemc_objects.push_back({ elaboration::SystemCNamedObjectKind::port,
        2U, "top.sc_probe.in", "top.sc_probe", "sc_in", signal, std::nullopt,
        { } });

    fsim::semantic::HierarchyPathTable::Builder builder;
    for (const auto& [name, id] : state.signal_names) {
        static_cast<void>(builder.intern(name));
    }
    const auto table = std::move(builder).freeze();

    for (const bool trusted : { false, true }) {
        auto copy = state;
        std::optional<ElaboratedDesign> design;
        if (trusted) {
            const elaboration::detail::CanonicalHierarchyPaths canonical { table };
            const elaboration::detail::DeferredProgramValidation deferred;
            const elaboration::detail::TrustedArtifactLoad trusted_load;
            design = ElaboratedDesign::from_state(std::move(copy));
            assert(canonical.adopted());
        } else {
            design = ElaboratedDesign::from_state(std::move(copy));
        }
        assert(design.has_value());
        assert(design->find_signal(state.signal_names.front().first) == signal);
        assert(design->find_signal("top.sc_probe.in") == signal);
        assert(!design->find_signal("top.sc_probe"));
    }
}

} // namespace

int main()
{
    test_trusted_restore_finds_systemc_signal_names();
}
