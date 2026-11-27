// SPDX-License-Identifier: Apache-2.0
// VHPI plug-in for the subtypes that predefined and declared type marks
// denote (IEEE 1076-2019 16.3, 6.3, 19.4.3): for each signal of top, its
// type's class and name, its base type's name, and the kind and bounds of
// the type's constraints. Names are lower-cased (19.4.3 leaves the case of
// vhpiNameP unspecified). Lines starting with "#c " form the checked trace.
#include "fsim/runtime/vhpi_abi.h"
#include "vhpi_user.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

// A string property lower-cased into one of eight buffers, or "-".
static const char* text_property(vhpiHandleT object, vhpiStrPropertyT property)
{
    static char buffers[8][128];
    static int next;
    const vhpiCharT* value
        = object != NULL ? vhpi_get_str(property, object) : NULL;
    char* buffer = buffers[next];
    size_t index;
    next = (next + 1) % 8;
    if (value == NULL) {
        return "-";
    }
    for (index = 0U; value[index] != 0 && index + 1U < sizeof buffers[0];
         ++index) {
        buffer[index] = (char)tolower(value[index]);
    }
    buffer[index] = 0;
    return buffer;
}

static void show(const char* name)
{
    vhpiHandleT object = vhpi_handle_by_name(name, NULL);
    vhpiHandleT type = object != NULL ? vhpi_handle(vhpiType, object) : NULL;
    vhpiHandleT base = type != NULL ? vhpi_handle(vhpiBaseType, type) : NULL;
    vhpiHandleT constraints
        = type != NULL ? vhpi_iterator(vhpiConstraints, type) : NULL;
    vhpiHandleT constraint;
    printf("#c %s type=%s %s base=%s\n", name, text_property(type, vhpiKindStrP),
        text_property(type, vhpiNameP), text_property(base, vhpiNameP));
    while (constraints != NULL
        && (constraint = vhpi_scan(constraints)) != NULL) {
        const int kind = vhpi_get(vhpiKindP, constraint);
        if (kind == vhpiFloatRangeK) {
            printf("#c   %s %g to %g\n", text_property(constraint, vhpiKindStrP),
                vhpi_get_real(vhpiFloatLeftBoundP, constraint),
                vhpi_get_real(vhpiFloatRightBoundP, constraint));
        } else if (kind == vhpiIntRangeK) {
            printf("#c   %s %d to %d\n", text_property(constraint, vhpiKindStrP),
                (int)vhpi_get(vhpiLeftBoundP, constraint),
                (int)vhpi_get(vhpiRightBoundP, constraint));
        } else {
            printf("#c   %s\n", text_property(constraint, vhpiKindStrP));
        }
    }
}

static void start(const vhpiCbDataT* data)
{
    (void)data;
    show("top.s");
    show("top.r");
    show("top.d");
    show("top.n");
    fflush(stdout);
}

static void startup(void)
{
    vhpiCbDataT data;
    memset(&data, 0, sizeof data);
    data.reason = vhpiCbStartOfSimulation;
    data.cb_rtn = start;
    (void)vhpi_register_cb(&data, 0);
}

FSIM_VHPI_EXPORT void (*vhpi_startup_routines[])(void) = { startup, 0 };
