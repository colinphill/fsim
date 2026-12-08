// SPDX-License-Identifier: Apache-2.0
// VHPI over instances whose processes share one body (REPLAN R5 S6): every
// instance lists its own process statements by its own full names (IEEE
// 1076-2019 19.4.2, 19.6), a value change callback on one instance's signal
// sees that signal only (21.3), and each instance's signals read its own
// values (19.7). Lines starting with "#c " form the checked trace.
#include "fsim/runtime/vhpi_abi.h"
#include "vhpi_user.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#define NS 1000000ULL

static unsigned long long now(void)
{
    vhpiTimeT time;
    vhpi_get_time(&time, NULL);
    return ((unsigned long long)time.high << 32U) | time.low;
}

// A string property lower-cased, or "-".
static const char* text_property(vhpiHandleT object, vhpiStrPropertyT property)
{
    static char buffers[2][128];
    static int next;
    const vhpiCharT* value = object != NULL ? vhpi_get_str(property, object) : NULL;
    char* buffer = buffers[next];
    size_t index;
    next = (next + 1) % 2;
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

static const char* bits(const char* name)
{
    static char buffer[80];
    vhpiValueT value;
    vhpiHandleT object = vhpi_handle_by_name(name, NULL);
    memset(&value, 0, sizeof value);
    value.format = vhpiBinStrVal;
    value.bufSize = sizeof buffer;
    value.value.str = (vhpiCharT*)buffer;
    if (object == NULL || vhpi_get_value(object, &value) != 0) {
        return "?";
    }
    return buffer;
}

static long integer(const char* name)
{
    vhpiValueT value;
    vhpiHandleT object = vhpi_handle_by_name(name, NULL);
    memset(&value, 0, sizeof value);
    value.format = vhpiIntVal;
    if (object == NULL || vhpi_get_value(object, &value) != 0) {
        return -1;
    }
    return (long)value.value.intg;
}

static void on_change(const vhpiCbDataT* data)
{
    (void)data;
    printf("#c %llu ns change top.g(2).u.acc=%s\n", now() / NS,
        bits("top.g(2).u.acc"));
    fflush(stdout);
}

static void finish(const vhpiCbDataT* data)
{
    static const char* const generates[] = { "g", "h" };
    char name[64];
    size_t generate;
    int index;
    (void)data;
    for (generate = 0U; generate < 2U; ++generate) {
        for (index = 0; index < 4; ++index) {
            snprintf(name, sizeof name, "top.%s(%d).u.acc",
                generates[generate], index);
            printf("#c end %s=%s", name, bits(name));
            snprintf(name, sizeof name, "top.%s(%d).u.events",
                generates[generate], index);
            printf(" events=%ld\n", integer(name));
        }
    }
    fflush(stdout);
}

static void start(const vhpiCbDataT* data)
{
    static const char* const generates[] = { "g", "h" };
    vhpiCbDataT change;
    vhpiCbDataT end;
    char name[64];
    size_t generate;
    int index;
    (void)data;
    for (generate = 0U; generate < 2U; ++generate) {
        for (index = 0; index < 4; ++index) {
            vhpiHandleT region;
            vhpiHandleT iterator;
            vhpiHandleT item;
            snprintf(name, sizeof name, "top.%s(%d).u", generates[generate],
                index);
            region = vhpi_handle_by_name(name, NULL);
            printf("#c %s %s\n", name,
                text_property(region, vhpiFullNameP));
            iterator = region != NULL ? vhpi_iterator(vhpiStmts, region) : NULL;
            while (iterator != NULL && (item = vhpi_scan(iterator)) != NULL) {
                printf("#c   %s %s\n", text_property(item, vhpiFullNameP),
                    text_property(item, vhpiKindStrP));
            }
        }
    }
    memset(&change, 0, sizeof change);
    change.reason = vhpiCbValueChange;
    change.cb_rtn = on_change;
    change.obj = vhpi_handle_by_name("top.g(2).u.acc", NULL);
    (void)vhpi_register_cb(&change, 0);
    memset(&end, 0, sizeof end);
    end.reason = vhpiCbEndOfSimulation;
    end.cb_rtn = finish;
    (void)vhpi_register_cb(&end, 0);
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
