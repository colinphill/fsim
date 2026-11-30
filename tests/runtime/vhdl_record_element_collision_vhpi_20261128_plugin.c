// SPDX-License-Identifier: Apache-2.0
// VHPI plug-in for the selected names of a record object whose elements f
// and \F\ differ only as basic and extended identifiers (IEEE 1076-2019
// 19.4.3, 19.8, 15.4.3): each selected name's CaseName property and value.
// Lines starting with "#c " form the checked trace.
#include "fsim/runtime/vhpi_abi.h"
#include "vhpi_user.h"

#include <stdio.h>
#include <string.h>

static void show(const char* label, const char* path)
{
    vhpiHandleT object = vhpi_handle_by_name(path, NULL);
    vhpiHandleT iterator = object != NULL ? vhpi_iterator(vhpiSelectedNames, object) : NULL;
    vhpiHandleT element;
    int count = 0;
    while (iterator != NULL && (element = vhpi_scan(iterator)) != NULL) {
        const vhpiCharT* name = vhpi_get_str(vhpiCaseNameP, element);
        vhpiValueT value;
        char bits[64];
        ++count;
        memset(&value, 0, sizeof value);
        value.format = vhpiIntVal;
        // A scalar element (f) has one subelement, the array (\F\) five
        // scalar subelements (vhpiSizeP).
        if (vhpi_get(vhpiSizeP, element) == 1 && vhpi_get_value(element, &value) == 0) {
            printf("#c %s element case=%s int=%d\n", label,
                name != NULL ? (const char*)name : "error", (int)value.value.intg);
            continue;
        }
        memset(&value, 0, sizeof value);
        memset(bits, 0, sizeof bits);
        value.format = vhpiBinStrVal;
        value.bufSize = sizeof bits;
        value.value.str = (vhpiCharT*)bits;
        printf("#c %s element case=%s bin=%s\n", label,
            name != NULL ? (const char*)name : "error",
            vhpi_get_value(element, &value) == 0 ? bits : "error");
    }
    printf("#c %s elements=%d\n", label, count);
}

static void start(const vhpiCbDataT* data)
{
    (void)data;
    show("s", "top.s");
    show("c", "top.c");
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
