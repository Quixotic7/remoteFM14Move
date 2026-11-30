/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument that fools the probe: every chooser keeps its own edit buffer, so choosing another and coming back
 * brings everything back exactly, though the whole sound is another one meanwhile. "Set it elsewhere and back" passes
 * for all of them: only their names and where they are listed say what they are. cutoff and engine are honest */
#include "../guard.h"
static const char *const KEYS[] = { "cutoff", "engine", "PROGRAM", "userBank2", "soundFontIdx", "chrome", "which", "pick",
                                    "howmany", "vari", "n_which",
                                    "all_decay", "copy_a_b", "ui_page", "cv_init", "rndpan", "btn", "flavor" };
#define NK ((int)(sizeof KEYS / sizeof KEYS[0]))
typedef struct { int busy, ph, on, v[24]; } s_t;
static void *create(const char *d, const char *j) { (void)d, (void)j; return calloc(1, sizeof(s_t)); }
static void destroy(void *i) { free(i); }
static void midi(void *i, const uint8_t *m, int n, int src) { s_t *s = i; (void)src; if (n == 3) s->on = (m[0] & 0xF0) == 0x90 && m[2]; }
static int idx(const char *k) { int i; for (i = 0; i < NK; i++) if (!strcmp(k, KEYS[i])) return i; return -1; }
static void set(void *i, const char *k, const char *v)
{
    s_t *s = i;
    int j = 0, n = 0, x;
    if (!strcmp(k, "n_which"))
        return;                                          /* (how many: it takes none) */
    if (idx(k) >= 0)
        s->v[idx(k)] = atoi(v);
    else if (!strcmp(k, "state"))
        for (; j < NK && sscanf(v + n, "%d%n", &s->v[j], &x) == 1; j++)
            n += x;
}
static int get(void *i, const char *k, char *b, int n)
{
    s_t *s = i;
    int j, r = 0;
    if (!strcmp(k, "state")) {
        for (j = 0; j < NK; j++)
            r += snprintf(b + r, (size_t)(n - r), "%d ", s->v[j]);
        return r;
    }
    if (!strcmp(k, "n_which") || !strcmp(k, "n_vari"))
        return snprintf(b, (size_t)n, "20");
    return idx(k) >= 0 ? snprintf(b, (size_t)n, "%d", s->v[idx(k)]) : -1;
}
static void render(void *i, int16_t *o, int n)
{
    s_t *s = i;
    int f;
    for (f = 0; f < n; f++, s->ph++)                     /* (its choosers change the pitch: another sound) */
        o[2 * f] = o[2 * f + 1] = (int16_t)(s->on ? ((s->ph / (64 - s->v[2] % 32) & 1) ? 6000 : -6000) : 0);
}
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, set, get, NULL, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { (void)h; return &API; }
