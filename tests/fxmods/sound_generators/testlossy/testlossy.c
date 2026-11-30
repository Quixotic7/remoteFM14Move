/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument whose own state does not bring all of its sound back (found with the owner's Hera: its volume is
 * always 80 % again), though it has every value in it. And one that has an error from the moment it is made (the
 * owner's SF2 Player with no SoundFont), which says nothing of its stored sound; a state with "torn" in it is another
 * error. tone comes back, volume does not */
#include "../guard.h"
typedef struct { int busy, ph, on, volume, tone, torn; } s_t;
static void *create(const char *d, const char *j)
{
    s_t *s = calloc(1, sizeof *s);
    (void)d, (void)j;
    s->volume = 80, s->tone = 10;
    return s;
}
static void destroy(void *i) { free(i); }
static void midi(void *i, const uint8_t *m, int n, int src) { s_t *s = i; (void)src; if (n == 3) s->on = (m[0] & 0xF0) == 0x90 && m[2]; }
static void set(void *i, const char *k, const char *v)
{
    s_t *s = i;
    int a, b;
    if (!strcmp(k, "volume")) s->volume = atoi(v);
    else if (!strcmp(k, "tone")) s->tone = atoi(v);
    else if (!strcmp(k, "state") && strstr(v, "torn")) s->torn = 1;
    else if (!strcmp(k, "state") && sscanf(v, "volume %d tone %d", &a, &b) == 2) s->tone = b, s->volume = 80;
}
static int get(void *i, const char *k, char *b, int n)
{
    s_t *s = i;
    if (!strcmp(k, "volume")) return snprintf(b, (size_t)n, "%d", s->volume);
    if (!strcmp(k, "tone")) return snprintf(b, (size_t)n, "%d", s->tone);
    if (!strcmp(k, "state")) return snprintf(b, (size_t)n, "volume %d tone %d", s->volume, s->tone);
    return -1;
}
static int error_(void *i, char *b, int n) { return snprintf(b, (size_t)n, ((s_t *)i)->torn ? "its file is torn" : "no samples here"); }
static void render(void *i, int16_t *o, int n)
{
    s_t *s = i;
    int f;
    g_in(&s->busy, "render_block");
    for (f = 0; f < n; f++, s->ph++)
        o[2 * f] = o[2 * f + 1] = (int16_t)(s->on ? ((s->ph >> 6 & 1) ? 60 : -60) * s->volume : 0);
    g_out(&s->busy);
}
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, set, get, error_, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { (void)h; return &API; }
