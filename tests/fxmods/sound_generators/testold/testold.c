/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument whose module.json names parameters its DSP no longer has (as Surge XT's and Sample Slicer's): what
 * it says itself is right */
#include "../guard.h"
typedef struct { int busy, on, ph, v[3]; } s_t;
static const char *const K[3] = { "level", "filter1_cutoff", "env1_attack" };
static void *create(const char *d, const char *j)
{
    s_t *s = calloc(1, sizeof *s);
    (void)d, (void)j;
    return s;
}
static void destroy(void *i) { free(i); }
static void midi(void *i, const uint8_t *m, int n, int src) { s_t *s = i; (void)src; if (n == 3) s->on = (m[0] & 0xF0) == 0x90 && m[2]; }
static void set(void *i, const char *k, const char *v)
{
    s_t *s = i;
    int n;
    for (n = 0; n < 3; n++)
        if (!strcmp(k, K[n]))
            s->v[n] = atoi(v);
}
static int get(void *i, const char *k, char *b, int n)
{
    s_t *s = i;
    int j;
    if (!strcmp(k, "ui_hierarchy"))   /* (its pages behind the preset browser's "children", whose first level is the
                                       * browser's knobs again) */
        return snprintf(b, (size_t)n, "{\"levels\":{\"root\":{\"name\":\"Old\",\"children\":\"main\",\"knobs\":[\"level\"],\"params\":[]},"
                        "\"main\":{\"children\":null,\"knobs\":[\"level\"],\"params\":[{\"level\":\"tone\",\"label\":\"Tone\"},{\"level\":\"amp\",\"label\":\"Amp\"}]},"
                        "\"tone\":{\"knobs\":[\"filter1_cutoff\",\"env1_attack\"],\"params\":[]},"
                        "\"amp\":{\"knobs\":[\"level\"],\"params\":[]}}}");
    if (!strcmp(k, "chain_params"))
        return snprintf(b, (size_t)n, "[{\"key\":\"level\",\"name\":\"Level\",\"type\":\"int\",\"min\":0,\"max\":100},"
                        "{\"key\":\"filter1_cutoff\",\"name\":\"Cutoff\",\"type\":\"int\",\"min\":0,\"max\":100},"
                        "{\"key\":\"env1_attack\",\"name\":\"Attack\",\"type\":\"int\",\"min\":0,\"max\":100}]");
    for (j = 0; j < 3; j++)
        if (!strcmp(k, K[j]))
            return snprintf(b, (size_t)n, "%d", s->v[j]);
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
