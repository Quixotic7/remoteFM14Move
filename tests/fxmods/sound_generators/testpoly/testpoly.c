/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument that says the truth about its notes: a voice for EVERY note-on (the same note twice: two), a
 * note-off ends one of them, the pedal holds what is let go, a channel's notes are its own; CC 120 and 123 do nothing.
 * So one note-off too few, or a message out of order, is seen. p0..p3 0..100, slowp 0..100 (12 ms a set). Its notes and
 * values are read by the tests between two blocks (testpoly_*, by dlsym; instances numbered as they are made) */
#include "../guard.h"
typedef struct { int busy, ph, v[5]; unsigned short on[16][128], sus[16][128]; unsigned char pedal[16]; } s_t;
#define NI 512
static s_t *ALL[NI];
static int N;
int testpoly_last(void) { return __atomic_load_n(&N, __ATOMIC_ACQUIRE) - 1; }
int testpoly_voices(int i, int c, int n) { return ALL[i]->on[c][n] + ALL[i]->sus[c][n]; }
int testpoly_pedal(int i, int c) { return ALL[i]->pedal[c]; }
int testpoly_val(int i, int k) { return ALL[i]->v[k]; }
static void *create(const char *d, const char *j)
{
    s_t *s = calloc(1, sizeof *s);
    (void)d, (void)j;
    if (N < NI)
        ALL[N] = s, __atomic_store_n(&N, N + 1, __ATOMIC_RELEASE);
    return s;
}
static void destroy(void *i) { s_t *s = i; g_in(&s->busy, "destroy"); free(s); }
static void midi(void *i, const uint8_t *m, int n, int src)
{
    s_t *s = i;
    int c = m[0] & 15, k;
    (void)src;
    g_in(&s->busy, "on_midi");
    if (n == 3 && (m[0] & 0xF0) == 0x90 && m[2])
        s->on[c][m[1]]++;
    else if (n == 3 && ((m[0] & 0xF0) == 0x80 || (m[0] & 0xF0) == 0x90)) {
        if (s->on[c][m[1]]) {
            s->on[c][m[1]]--;
            s->sus[c][m[1]] += s->pedal[c];
        }
    } else if (n == 3 && (m[0] & 0xF0) == 0xB0 && m[1] == 64) {
        s->pedal[c] = m[2] >= 64;
        for (k = 0; k < 128 && !s->pedal[c]; k++)
            s->sus[c][k] = 0;
    }
    g_out(&s->busy);
}
static int idx(const char *k) { return k[0] == 'p' && k[1] >= '0' && k[1] <= '3' && !k[2] ? k[1] - '0' : !strcmp(k, "slowp") ? 4 : -1; }
static void set(void *i, const char *k, const char *v)
{
    s_t *s = i;
    g_in(&s->busy, "set_param");
    if (idx(k) == 4)
        g_nap(12);
    if (idx(k) >= 0)
        s->v[idx(k)] = atoi(v);
    else if (!strcmp(k, "state"))
        sscanf(v, "%d %d %d %d %d", &s->v[0], &s->v[1], &s->v[2], &s->v[3], &s->v[4]);
    g_out(&s->busy);
}
static int get(void *i, const char *k, char *b, int n)
{
    s_t *s = i;
    int r = -1;
    g_in(&s->busy, "get_param");
    if (idx(k) >= 0)
        r = snprintf(b, (size_t)n, "%d", s->v[idx(k)]);
    else if (!strcmp(k, "state"))
        r = snprintf(b, (size_t)n, "%d %d %d %d %d", s->v[0], s->v[1], s->v[2], s->v[3], s->v[4]);
    g_out(&s->busy);
    return r;
}
static void render(void *i, int16_t *o, int n)
{
    s_t *s = i;
    int f, c, k, any = 0;
    g_in(&s->busy, "render_block");
    for (c = 0; c < 16; c++)
        for (k = 0; k < 128; k++)
            any += s->on[c][k] + s->sus[c][k];
    for (f = 0; f < n; f++, s->ph++)
        o[2 * f] = o[2 * f + 1] = (int16_t)(any ? ((s->ph >> 6 & 1) ? 6000 : -6000) : 0);
    g_out(&s->busy);
}
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, set, get, NULL, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { (void)h; return &API; }
