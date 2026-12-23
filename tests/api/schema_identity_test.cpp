// SPDX-License-Identifier: Apache-2.0

#include "fsim/app/artifact_schema.hpp"
#include "fsim/artifact/design.hpp"
#include "fsim/artifact/object.hpp"
#include "fsim/library/artifact.hpp"
#include "fsim/runtime/acc_handle_bridge.h"
#include "fsim/runtime/native_plugin_abi.h"
#include "fsim/runtime/svdpi_bridge.h"
#include "fsim/runtime/tf_plugin_abi.h"


static_assert(FSIM_NATIVE_PLUGIN_ABI_VERSION == 3U);
static_assert(FSIM_TF_INTERFACE_ABI_VERSION == 3U);
static_assert(FSIM_TF_REGISTRATION_TABLE_ABI_VERSION == 3U);
static_assert(FSIM_SVDPI_CONTEXT_ABI_VERSION == 3U);
static_assert(FSIM_ACC_STANDARD_QUERY_ABI_VERSION == 3U);
static_assert(fsim::artifact::kObjectFormatVersion == 11);
static_assert(fsim::library::kFormatVersion == 9);
static_assert(fsim::library::kPortableSchemaVersion == 16);
static_assert(fsim::library::kCompiledHirSchemaVersion == 16);
static_assert(fsim::artifact::kDesignFormatVersion == 18);
static_assert(fsim::app::kRuntimeStateSchema == 156);
static_assert(fsim::app::kSemanticStateSchema == 10);
static_assert(fsim::app::kDesignIrStateSchema == 31);
static_assert(fsim::app::kCompiledHirBundleSchema == 16);
static_assert(fsim::app::kSystemVerilogConstraintHirStateSchema == 68);
static_assert(fsim::app::kSystemVerilogCoverageStateSchema == 11);
static_assert(fsim::app::kSystemVerilogUvmStateSchema == 4);
static_assert(fsim::app::kVhdlHirStateSchema == 43);
static_assert(fsim::app::kSystemVerilogClassSpecializationStateSchema == 13);

int main()
{
    return 0;
}
