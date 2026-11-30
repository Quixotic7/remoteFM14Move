/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument that takes 2.4 ms a block (83 % of a core) */
#include "../guard.h"
typedef struct { int busy, on, ph; } s_t;
static void *create(const char *d, const char *j)
{
    s_t *s = calloc(1, sizeof *s);
    (void)d, (void)j;
    return s;
}
static void destroy(void *i) { free(i); }
static void midi(void *i, const uint8_t *m, int n, int src) { s_t *s = i; (void)src; if (n == 3) s->on = (m[0] & 0xF0) == 0x90 && m[2]; }

static void render(void *i, int16_t *o, int n)
{
    s_t *s = i;
    int f;
    g_in(&s->busy, "render_block");
    {
        struct timespec a, b;
        clock_gettime(CLOCK_MONOTONIC, &a);
        do
            clock_gettime(CLOCK_MONOTONIC, &b);
        while ((b.tv_sec - a.tv_sec) * 1000000000L + b.tv_nsec - a.tv_nsec < 2400000L);
    }
    for (f = 0; f < n; f++, s->ph++)
        o[2 * f] = o[2 * f + 1] = (int16_t)(s->on ? ((s->ph >> 6 & 1) ? 6000 : -6000) : 0);
    g_out(&s->busy);
}
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, NULL, NULL, NULL, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { (void)h; return &API; }
