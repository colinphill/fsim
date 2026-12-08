// SPDX-License-Identifier: Apache-2.0
// VPI over module instances whose processes share one body (REPLAN R5 S6):
// each instance's processes (iterated from it) belong to it (vpiModule, 37.63)
// and have statements naming its own
// objects (IEEE 1800-2023 37.10, 37.13), a value change callback on one
// instance's variable sees that variable only (38.36.1), and each instance's
// variables read their own values (38.15). Lines starting with "#c " form the
// checked trace.
#include "fsim/runtime/vpi_abi.h"
#include "vpi_user.h"

#include <stdio.h>
#include <string.h>

static const char* full_name(vpiHandle object)
{
    const char* name = object != NULL ? vpi_get_str(vpiFullName, object) : NULL;
    return name != NULL ? name : "-";
}

static const char* bits(const char* name)
{
    static char buffer[80];
    s_vpi_value value;
    vpiHandle object = vpi_handle_by_name((PLI_BYTE8*)name, NULL);
    if (object == NULL) {
        return "?";
    }
    memset(&value, 0, sizeof value);
    value.format = vpiBinStrVal;
    vpi_get_value(object, &value);
    snprintf(buffer, sizeof buffer, "%s", value.value.str != NULL ? value.value.str : "?");
    return buffer;
}

static long integer(const char* name)
{
    s_vpi_value value;
    vpiHandle object = vpi_handle_by_name((PLI_BYTE8*)name, NULL);
    if (object == NULL) {
        return -1;
    }
    memset(&value, 0, sizeof value);
    value.format = vpiIntVal;
    vpi_get_value(object, &value);
    return (long)value.value.integer;
}

// The target of the first assignment under a process's event control.
static const char* assigned(vpiHandle process)
{
    vpiHandle control = vpi_handle(vpiStmt, process);
    vpiHandle statement = control != NULL ? vpi_handle(vpiStmt, control) : NULL;
    return full_name(statement != NULL ? vpi_handle(vpiLhs, statement) : NULL);
}

static PLI_INT32 on_change(p_cb_data data)
{
    s_vpi_time now;
    (void)data;
    memset(&now, 0, sizeof now);
    now.type = vpiSimTime;
    vpi_get_time(NULL, &now);
    printf("#c %u change top.g[2].u.acc=%s\n", (unsigned)now.low,
        bits("top.g[2].u.acc"));
    fflush(stdout);
    return 0;
}

static PLI_INT32 finish(p_cb_data data)
{
    static const char* const generates[] = { "g", "h" };
    char name[64];
    size_t generate;
    int index;
    (void)data;
    for (generate = 0U; generate < 2U; ++generate) {
        for (index = 0; index < 4; ++index) {
            snprintf(name, sizeof name, "top.%s[%d].u.acc", generates[generate],
                index);
            printf("#c end %s=%s", name, bits(name));
            snprintf(name, sizeof name, "top.%s[%d].u.events",
                generates[generate], index);
            printf(" events=%ld\n", integer(name));
        }
    }
    fflush(stdout);
    return 0;
}

static PLI_INT32 start(p_cb_data data)
{
    static const char* const generates[] = { "g", "h" };
    static s_vpi_time time = { vpiSuppressTime, 0, 0, 0.0 };
    static s_vpi_value value = { vpiBinStrVal, { 0 } };
    s_cb_data callback;
    char name[64];
    size_t generate;
    int index;
    (void)data;
    for (generate = 0U; generate < 2U; ++generate) {
        for (index = 0; index < 4; ++index) {
            vpiHandle instance;
            vpiHandle processes;
            vpiHandle process;
            snprintf(name, sizeof name, "top.%s[%d].u", generates[generate],
                index);
            instance = vpi_handle_by_name(name, NULL);
            printf("#c %s %s\n", name, full_name(instance));
            processes = instance != NULL ? vpi_iterate(vpiProcess, instance) : NULL;
            while (processes != NULL && (process = vpi_scan(processes)) != NULL) {
                printf("#c   type=%d line=%d module=%s assigns=%s\n",
                    (int)vpi_get(vpiType, process), (int)vpi_get(vpiLineNo, process),
                    full_name(vpi_handle(vpiModule, process)), assigned(process));
            }
        }
    }
    memset(&callback, 0, sizeof callback);
    callback.reason = cbValueChange;
    callback.cb_rtn = on_change;
    callback.obj = vpi_handle_by_name((PLI_BYTE8*)"top.g[2].u.acc", NULL);
    callback.time = &time;
    callback.value = &value;
    (void)vpi_register_cb(&callback);
    memset(&callback, 0, sizeof callback);
    callback.reason = cbEndOfSimulation;
    callback.cb_rtn = finish;
    (void)vpi_register_cb(&callback);
    fflush(stdout);
    return 0;
}

static void startup(void)
{
    s_cb_data callback;
    memset(&callback, 0, sizeof callback);
    callback.reason = cbStartOfSimulation;
    callback.cb_rtn = start;
    (void)vpi_register_cb(&callback);
}

FSIM_VPI_EXPORT void (*vlog_startup_routines[])(void) = { startup, 0 };
