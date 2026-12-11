// SPDX-License-Identifier: Apache-2.0
// A context import called from a module function shared by the instances of
// one specialization (owner Q-C2-3; Fable C3 audit S6) sees the calling
// instance as its scope (IEEE 1800-2023 35.5.3). Lines starting with "#c "
// form the checked trace.
#include "fsim/runtime/dpi_plugin_abi.h"
#include "svdpi.h"

#include <stdio.h>

FSIM_DPI_PLUGIN_EXPORT int FSIM_DPI_PLUGIN_CALL dpi_who(const int id)
{
    printf("#c who id=%d scope=%s\n", id, svGetNameFromScope(svGetScope()));
    fflush(stdout);
    return id;
}
