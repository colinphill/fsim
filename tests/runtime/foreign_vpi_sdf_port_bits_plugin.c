// SPDX-License-Identifier: Apache-2.0
// VPI plug-in that reads, 1 ps into the run, the module input port delays of
// top.u1.a and of each of its bits (IEEE 1800-2023 38.32 vpi_get_delays),
// which SDF PORT records of the port and of some of its bits annotated
// (foreign_vpi_sdf_port_bits.sv derives the values).
#include "fsim/runtime/vpi_abi.h"
#include "vpi_user.h"

#include <string.h>

static void show(const char* label, vpiHandle object)
{
    s_vpi_time delays[3];
    s_vpi_delay request;
    memset(delays, 0, sizeof delays);
    memset(&request, 0, sizeof request);
    request.da = delays;
    request.no_of_delays = 3;
    request.time_type = vpiSimTime;
    vpi_get_delays(object, &request);
    vpi_printf("#c %s rise=%u fall=%u off=%u\n", label,
        (unsigned)delays[0].low, (unsigned)delays[1].low,
        (unsigned)delays[2].low);
}

static PLI_INT32 read_delays(p_cb_data data)
{
    vpiHandle ports = vpi_iterate(vpiPort,
        vpi_handle_by_name((PLI_BYTE8*)"top.u1", NULL));
    vpiHandle port;
    (void)data;
    while (ports != NULL && (port = vpi_scan(ports)) != NULL) {
        if (strcmp(vpi_get_str(vpiName, port), "a") != 0) {
            continue;
        }
        show("port a", port);
        {
            vpiHandle bits = vpi_iterate(vpiBit, port);
            vpiHandle bit;
            char label[] = "bit 0";
            while (bits != NULL && (bit = vpi_scan(bits)) != NULL) {
                show(label, bit);
                ++label[4];
            }
        }
    }
    return 0;
}

static PLI_INT32 start(p_cb_data data)
{
    s_cb_data callback;
    s_vpi_time time = { vpiSimTime, 0, 1, 0.0 };
    (void)data;
    memset(&callback, 0, sizeof callback);
    callback.reason = cbAfterDelay;
    callback.cb_rtn = read_delays;
    callback.time = &time;
    vpi_register_cb(&callback);
    return 0;
}

static void register_start(void)
{
    s_cb_data callback;
    memset(&callback, 0, sizeof callback);
    callback.reason = cbStartOfSimulation;
    callback.cb_rtn = start;
    vpi_register_cb(&callback);
}

FSIM_VPI_EXPORT void (*vlog_startup_routines[])(void) = { register_start, 0 };
