// SPDX-License-Identifier: Apache-2.0
// VHPI plug-in for component instances bound by the default binding and by
// configuration specifications whose port maps rename or swap the
// component's locals (IEEE 1076-2019 7.3.2.1, 7.3.3, 6.5.7.1): for each
// instance, whether its binding is the default one (vhpiIsDefaultP), and
// the formal and actual of each association element of its port map
// (19.12); then the values the entity drives (14.7.3). Lines starting with
// "#c " form the checked trace.
#include "fsim/runtime/vhpi_abi.h"
#include "vhpi_user.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define NS 1000000ULL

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

static void port_maps(const char* name)
{
    vhpiHandleT instance = vhpi_handle_by_name(name, NULL);
    vhpiHandleT associations
        = instance != NULL ? vhpi_iterator(vhpiPortAssocs, instance) : NULL;
    vhpiHandleT association;
    printf("#c %s default=%d\n", name,
        instance != NULL ? (int)vhpi_get(vhpiIsDefaultP, instance) : -1);
    while (associations != NULL
        && (association = vhpi_scan(associations)) != NULL) {
        vhpiHandleT formal = vhpi_handle(vhpiFormal, association);
        vhpiHandleT actual = vhpi_handle(vhpiActual, association);
        printf("#c   formal %s %s actual %s %s\n",
            text_property(formal, vhpiKindStrP),
            text_property(formal, vhpiFullNameP),
            text_property(actual, vhpiKindStrP),
            text_property(actual, vhpiFullNameP));
    }
}

static const char* bit_value(const char* name)
{
    static char buffers[5][8];
    static int next;
    char* buffer = buffers[next];
    vhpiValueT value;
    vhpiHandleT object = vhpi_handle_by_name(name, NULL);
    next = (next + 1) % 5;
    memset(&value, 0, sizeof value);
    value.format = vhpiBinStrVal;
    value.bufSize = sizeof buffers[0];
    value.value.str = (vhpiCharT*)buffer;
    if (object == NULL || vhpi_get_value(object, &value) != 0) {
        return "?";
    }
    return buffer;
}

static void show(const vhpiCbDataT* data)
{
    (void)data;
    printf("#c o1=%s o2=%s o3=%s o4=%s o5=%s\n", bit_value("top.o1"),
        bit_value("top.o2"), bit_value("top.o3"), bit_value("top.o4"),
        bit_value("top.o5"));
    fflush(stdout);
}

static void start(const vhpiCbDataT* data)
{
    vhpiCbDataT after;
    vhpiTimeT time;
    (void)data;
    port_maps("top.u1");
    port_maps("top.u2");
    port_maps("top.u3");
    port_maps("top.u4");
    port_maps("top.u5");
    memset(&after, 0, sizeof after);
    time.high = 0;
    time.low = (uint32_t)NS;
    after.reason = vhpiCbAfterDelay;
    after.cb_rtn = show;
    after.time = &time;
    (void)vhpi_register_cb(&after, vhpiReturnCb);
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
