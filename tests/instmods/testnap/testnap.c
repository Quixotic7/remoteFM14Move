/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument for tests/inst_e2e.sh (compiled by it): a sine a held note, as testsine (only its own note-off ends
 * one), and nap 0..200: 3 ms a set (always slow), and from 101 on (v - 100) * 20 ms more: how long its worker has it.
 * Its state is its two values as text; with nap 50 it takes 18 ms to say it */
#include "../../fxmods/sound_generators/guard.h"
typedef struct { int busy, on[128], nap; float level, ph[128]; } s_t;
static const host_api_v1_t *H;
static void *create(const char *d, const char *j)
{
    s_t *s = calloc(1, sizeof *s);
    (void)d, (void)j;
    s->level = 0.5f;
    return s;
}
static void destroy(void *i) { s_t *s = i; g_in(&s->busy, "destroy"); free(s); }
static void midi(void *i, const uint8_t *m, int n, int src)
{
    s_t *s = i;
    (void)src;
    g_in(&s->busy, "on_midi");
    if (n == 3 && (m[0] & 0xF0) == 0x90 && m[2])
        s->on[m[1] & 127] = m[2];
    else if (n == 3 && ((m[0] & 0xF0) == 0x80 || (m[0] & 0xF0) == 0x90))
        s->on[m[1] & 127] = 0;
    g_out(&s->busy);
}
static void set(void *i, const char *k, const char *v)
{
    s_t *s = i;
    g_in(&s->busy, "set_param");
    if (!strcmp(k, "level")) s->level = (float)atof(v);
    else if (!strcmp(k, "nap")) {
        s->nap = atoi(v);
        g_nap(3 + (s->nap > 100 && s->nap < 200 ? (s->nap - 100) * 20 : 0));
    } else if (!strcmp(k, "state")) {
        float l = 0;
        int p = 0;
        if (sscanf(v, "level %f nap %d", &l, &p) == 2)
            s->level = l, s->nap = p;
    }
    g_out(&s->busy);
}
static int get(void *i, const char *k, char *b, int n)
{
    s_t *s = i;
    int r = -1;
    g_in(&s->busy, "get_param");
    if (!strcmp(k, "level")) r = snprintf(b, (size_t)n, "%.5f", s->level);
    else if (!strcmp(k, "nap")) r = snprintf(b, (size_t)n, "%d", s->nap);
    else if (!strcmp(k, "state") && (s->nap != 50 || (g_nap(18), 1))) r = snprintf(b, (size_t)n, "level %.5f nap %d", s->level, s->nap);
    g_out(&s->busy);
    return r;
}
static void render(void *i, int16_t *o, int n)
{
    s_t *s = i;
    int f, c;
    g_in(&s->busy, "render_block");
    for (f = 0; f < n; f++) {
        float v = 0;
        for (c = 0; c < 128; c++)
            if (s->on[c]) {
                v += sinf(s->ph[c]) * s->level * 0.5f;
                s->ph[c] += 6.2831853f * 440.0f * powf(2.0f, (float)(c - 69) / 12.0f) / 44100.0f;
                if (s->ph[c] > 6.2831853f) s->ph[c] -= 6.2831853f;
            }
        v = v > 1 ? 1 : v < -1 ? -1 : v;
        o[2 * f] = o[2 * f + 1] = (int16_t)(v * 32000.0f);
    }
    g_out(&s->busy);
}
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, set, get, NULL, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { H = h; return &API; }
