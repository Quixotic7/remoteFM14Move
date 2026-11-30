/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument that looks for a note-off's voice at the pitch it would have NOW (found with the owner's Braids):
 * an octave_transpose or a slow_transpose (12 ms a set) changed while a note sounds leaves it on for good, and CC 123
 * ends nothing. With hold on (found with HUSH ONE), a note-off does nothing. Its state has not its octave_transpose.
 * It tells the probe nothing of all that: their values come back. threshold is the control: "hold" is a word, not a part of one */
#include "../guard.h"
static int SAID;
int testshift_midi(void) { return SAID; }
typedef struct { int busy, ph, v[6]; unsigned char on[256]; } s_t;
static const char *const KEY[6] = { "octave_transpose", "slow_transpose", "hold", "tone", "threshold", "rhythm_3" };
static int idx(const char *k) { int i; for (i = 0; i < 6 && strcmp(k, KEY[i]); i++) ; return i < 6 ? i : -1; }
static void *create(const char *d, const char *j) { (void)d, (void)j; return calloc(1, sizeof(s_t)); }
static void destroy(void *i) { free(i); }
static int at(s_t *s, int n) { return (n + 12 * (s->v[0] + s->v[1])) & 255; }
static void midi(void *i, const uint8_t *m, int n, int src)
{
    s_t *s = i;
    (void)src;
    g_in(&s->busy, "on_midi");
    SAID++;
    if (n == 3 && (m[0] & 0xF0) == 0x90 && m[2])
        s->on[at(s, m[1])] = 1;
    else if (n == 3 && ((m[0] & 0xF0) == 0x80 || (m[0] & 0xF0) == 0x90) && !s->v[2])
        s->on[at(s, m[1])] = 0;
    g_out(&s->busy);
}
static void set(void *i, const char *k, const char *v)
{
    s_t *s = i;
    int a, b, c, d, e;
    g_in(&s->busy, "set_param");
    if (idx(k) == 1)
        g_nap(12);
    if (idx(k) >= 0)
        s->v[idx(k)] = atoi(v);
    else if (!strcmp(k, "state") && sscanf(v, "%d %d %d %d %d", &a, &b, &c, &d, &e) == 5)
        s->v[0] = 0, s->v[1] = a, s->v[2] = b, s->v[3] = c, s->v[4] = d, s->v[5] = e;
    g_out(&s->busy);
}
static int get(void *i, const char *k, char *b, int n)
{
    s_t *s = i;
    if (idx(k) >= 0) return snprintf(b, (size_t)n, "%d", s->v[idx(k)]);
    if (!strcmp(k, "state")) return snprintf(b, (size_t)n, "%d %d %d %d %d", s->v[1], s->v[2], s->v[3], s->v[4], s->v[5]);
    return -1;
}
static void render(void *i, int16_t *o, int n)
{
    s_t *s = i;
    int f, k, any = 0;
    g_in(&s->busy, "render_block");
    g_rin();
    for (k = 0; k < 256; k++)
        any += s->on[k];
    for (f = 0; f < n; f++, s->ph++)
        o[2 * f] = o[2 * f + 1] = (int16_t)(any ? ((s->ph >> 6 & 1) ? 6000 : -6000) : 0);
    g_rout();
    g_out(&s->busy);
}
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, set, get, NULL, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { (void)h; return &API; }
