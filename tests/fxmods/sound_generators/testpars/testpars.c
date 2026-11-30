/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument with parameters and no state: its values are saved one by one */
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
static int g_v[8];                                       /* (one instance in its tests) */
static void set(void *i, const char *k, const char *v) { (void)i; if (k[0] == 'v' && k[1] >= '0' && k[1] < '8') g_v[k[1] - '0'] = atoi(v); }
static int get(void *i, const char *k, char *b, int n)
{
    (void)i;
    return k[0] == 'v' && k[1] >= '0' && k[1] < '8' ? snprintf(b, (size_t)n, "%d", g_v[k[1] - '0']) : -1;
}
static void render(void *i, int16_t *o, int n)
{
    s_t *s = i;
    int f;
    g_in(&s->busy, "render_block");
    for (f = 0; f < n; f++, s->ph++)
        o[2 * f] = o[2 * f + 1] = (int16_t)(s->on ? ((s->ph >> 6 & 1) ? 6000 : -6000) : 0);
    g_out(&s->busy);
}
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, set, get, NULL, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { (void)h; return &API; }
