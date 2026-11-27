// SPDX-License-Identifier: Apache-2.0
// DPI formals typed through package and class typedefs (IEEE 1800-2023
// 35.5.6, 26.3, 8.23, H.7.8): two packages' structures of one typedef name,
// a class's structure typedef, the typedef of a package's class of the same
// name, a structure through a $unit wildcard import, an int unsigned output and a shortint result.
// Lines starting with "#c " form the checked trace.
#include "fsim/runtime/dpi_plugin_abi.h"
#include "svdpi.h"

#include <stdio.h>

typedef struct {
    int a;
    int b;
} p1_t;

typedef struct {
    char c;
} p2_t;

typedef struct {
    short s;
    int i;
} holder_t;

typedef struct {
    char b;
    int n;
} p3_holder_t;

typedef struct {
    int k;
    short m;
} p4_s_t;

FSIM_DPI_PLUGIN_EXPORT int FSIM_DPI_PLUGIN_CALL dpi_pt_first(const p1_t* x)
{
    printf("#c c first a=%d b=%d\n", x->a, x->b);
    fflush(stdout);
    return x->a * 10 + x->b;
}

FSIM_DPI_PLUGIN_EXPORT short FSIM_DPI_PLUGIN_CALL dpi_pt_second(
    const p2_t* x, unsigned int* y)
{
    printf("#c c second c=%d\n", x->c);
    fflush(stdout);
    *y = 4000000000u;
    return (short)(x->c - 20);
}

FSIM_DPI_PLUGIN_EXPORT int FSIM_DPI_PLUGIN_CALL dpi_pt_class(
    const holder_t* x)
{
    printf("#c c class s=%d i=%d\n", x->s, x->i);
    fflush(stdout);
    return x->s + x->i;
}

FSIM_DPI_PLUGIN_EXPORT int FSIM_DPI_PLUGIN_CALL dpi_pt_wild(const p4_s_t* x)
{
    printf("#c c wild k=%d m=%d\n", x->k, x->m);
    fflush(stdout);
    return x->k * 100 + x->m;
}

FSIM_DPI_PLUGIN_EXPORT int FSIM_DPI_PLUGIN_CALL dpi_pt_nested(
    const p3_holder_t* x)
{
    printf("#c c nested b=%d n=%d\n", x->b, x->n);
    fflush(stdout);
    return x->n - x->b;
}
