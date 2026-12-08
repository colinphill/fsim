// SPDX-License-Identifier: Apache-2.0
#include "fsim/systemc/systemc_entries.hpp"

#include "fsim/systemc/scv.hpp"
#include "producer_fingerprint.hpp"

const fsim::systemc::SystemCEntriesV1* fsim_systemc_entries_v1()
{
    using namespace fsim::systemc;
    // Not constexpr: on Windows fsim_scv_compatibility_identity is
    // __declspec(dllimport) (FSIM_SCV_API), and the address of an imported
    // function is read from the import table at load, not a constant.
    static const SystemCEntriesV1 entries {
        &HierarchyRegistry::load,
        &plan_plugin_compile,
        &compile_plugin,
        &default_plugin_compiler,
        &plugin_host_fingerprint,
        &plugin_producer_fingerprint,
        &private_native_directory,
        &compile_incremental_object,
        &compile_incremental_object_cached,
        &link_incremental_plugin,
        &link_incremental_plugin_cached,
        &load_incremental_plugin,
        &load_incremental_plugin_native,
        &publish_incremental_plugin,
        &load_incremental_object_metadata,
        &load_incremental_plugin_metadata,
        &serialize_incremental_plugin_metadata,
        &deserialize_incremental_plugin_metadata,
        &validate_scv_artifact_compatibility,
        &fsim_scv_compatibility_identity,
    };
    return &entries;
}
