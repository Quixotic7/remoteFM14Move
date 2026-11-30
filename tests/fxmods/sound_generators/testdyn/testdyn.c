/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument that lists its pages itself (nothing in module.json), with a preset list of 300 */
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
static int g_p, g_c;
static void set(void *i, const char *k, const char *v) { (void)i; if (!strcmp(k, "preset")) g_p = atoi(v); if (!strcmp(k, "cut")) g_c = atoi(v); }
static int get(void *i, const char *k, char *b, int n)
{
    (void)i;
    if (!strcmp(k, "ui_hierarchy"))
        return snprintf(b, (size_t)n, "{\"levels\":{\"root\":{\"name\":\"Dyn\",\n\"list_param\":\"preset\",\"count_param\":\"preset_count\",\"knobs\":[\"cut\"],\"params\":[]}}}\nok\np 0 1 5\n");
    if (!strcmp(k, "chain_params"))
        return snprintf(b, (size_t)n, "[{\"key\":\"cut\",\"name\":\"Cutoff\",\"type\":\"int\",\"min\":0,\"max\":127}]");
    if (!strcmp(k, "preset_count"))
        return snprintf(b, (size_t)n, "300");
    if (!strcmp(k, "preset"))
        return snprintf(b, (size_t)n, "%d", g_p);
    if (!strcmp(k, "cut"))
        return snprintf(b, (size_t)n, "%d", g_c);
    return -1;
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
