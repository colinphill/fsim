// SPDX-License-Identifier: Apache-2.0
// VHPI plug-in for an instance whose port map converts in the formal part
// (IEEE 1076-2019 6.5.7.1, 19.12.2.2): the association elements of the
// instance (the conversion stands for the formal part as vhpiFormal, the
// actual part's signal is vhpiActual), the signals and statements the
// architecture declares (19.4.3, 19.5: no object or statement of the
// tool's own), then the values the conversions produce (14.5.4, 14.7.3.3:
// sd is inv of the entity's s and sq the entity's i). Lines starting with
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

// The value of the object `name` names in `format`, or "?".
static const char* text(const char* name, vhpiFormatT format)
{
    static char buffers[4][80];
    static int next;
    char* buffer = buffers[next];
    vhpiValueT value;
    vhpiHandleT object = vhpi_handle_by_name(name, NULL);
    next = (next + 1) % 4;
    memset(&value, 0, sizeof value);
    value.format = format;
    if (format == vhpiIntVal) {
        if (object == NULL || vhpi_get_value(object, &value) != 0) {
            return "?";
        }
        snprintf(buffer, sizeof buffers[0], "%d", (int)value.value.intg);
        return buffer;
    }
    value.bufSize = sizeof buffers[0];
    value.value.str = (vhpiCharT*)buffer;
    if (object == NULL || vhpi_get_value(object, &value) != 0) {
        return "?";
    }
    return buffer;
}

static unsigned long long now(void)
{
    vhpiTimeT time;
    vhpi_get_time(&time, NULL);
    return ((unsigned long long)time.high << 32U) | time.low;
}

static void show(const vhpiCbDataT* data)
{
    (void)data;
    printf("#c %llu ns sc=%s sd=%s sq=%s\n", now() / NS,
        text("top.sc", vhpiBinStrVal), text("top.sd", vhpiBinStrVal),
        text("top.sq", vhpiIntVal));
    fflush(stdout);
}

static void register_after(unsigned long long delay)
{
    vhpiCbDataT data;
    vhpiTimeT time;
    memset(&data, 0, sizeof data);
    time.high = (int32_t)(delay >> 32U);
    time.low = (uint32_t)delay;
    data.reason = vhpiCbAfterDelay;
    data.cb_rtn = show;
    data.time = &time;
    (void)vhpi_register_cb(&data, vhpiReturnCb);
}

static void list(vhpiHandleT region, vhpiOneToManyT relation, const char* what)
{
    vhpiHandleT iterator = vhpi_iterator(relation, region);
    vhpiHandleT item;
    while (iterator != NULL && (item = vhpi_scan(iterator)) != NULL) {
        printf("#c %s %s %s\n", what, text_property(item, vhpiKindStrP),
            text_property(item, vhpiNameP));
    }
}

static void start(const vhpiCbDataT* data)
{
    vhpiHandleT top = vhpi_handle_by_name("top", NULL);
    vhpiHandleT instance = vhpi_handle_by_name("top.u", NULL);
    vhpiHandleT associations = vhpi_iterator(vhpiPortAssocs, instance);
    vhpiHandleT association;
    (void)data;
    while (associations != NULL
        && (association = vhpi_scan(associations)) != NULL) {
        vhpiHandleT formal = vhpi_handle(vhpiFormal, association);
        vhpiHandleT actual = vhpi_handle(vhpiActual, association);
        printf("#c formal %s %s actual %s %s\n",
            text_property(formal, vhpiKindStrP), text_property(formal, vhpiNameP),
            text_property(actual, vhpiKindStrP), text_property(actual, vhpiNameP));
    }
    list(top, vhpiSigDecls, "signal");
    list(top, vhpiStmts, "statement");
    register_after(5U * NS);
    register_after(15U * NS);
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
