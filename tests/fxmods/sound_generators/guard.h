/* SPDX-License-Identifier: MPL-2.0 */
/* The test instruments' guard: an instance entered by two threads at once ends the process (abort: no test can miss
 * it); two instances of one module rendering at once are counted (get_param "races") */
#ifndef GUARD_H
#define GUARD_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <math.h>
#include "host/plugin_api_v1.h"
static int g_rendering, g_races;
static void g_in(int *busy, const char *where)
{
    if (__atomic_exchange_n(busy, 1, __ATOMIC_ACQ_REL)) {
        fprintf(stderr, "GUARD: an instance was entered twice at once (%s)\n", where);
        abort();
    }
}
static void g_out(int *busy) { __atomic_store_n(busy, 0, __ATOMIC_RELEASE); }
static void g_rin(void) { if (__atomic_add_fetch(&g_rendering, 1, __ATOMIC_ACQ_REL) > 1) __atomic_add_fetch(&g_races, 1, __ATOMIC_RELAXED); }
static void g_rout(void) { __atomic_sub_fetch(&g_rendering, 1, __ATOMIC_ACQ_REL); }
static inline void g_nap(int ms) { struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L }; nanosleep(&t, NULL); }
#endif
