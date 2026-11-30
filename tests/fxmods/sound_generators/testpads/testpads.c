/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument as the real drum machines are (found with the owner's: MrDrums, Forge, Weird Dreams): eight lanes
 * (its note & 7), the lane played last is the one its "level" and "shade" show and set. A lock on one, another lane's
 * note, then the free: the free would set THAT lane. "lane" picks the lane by itself. "zap" is a button: it says 0
 * again at once, and what it did (a lane's hidden seed, not in its state) cannot be undone. Its state has only
 * "master", so it cannot show any of this. "grade" 1 holds "dense" to 50, and only from its own default (98: no other value);
 * grade 0 does not bring it back; "wear" says what it was given and goes back, but its state counts its sets (as
 * the Multisampler's voices adds to its state); (Granny's quality and its density). master is honest: the control */
#include "../guard.h"
typedef struct { int busy, ph, on, lane, level[8], shade[8], seed[8], master, dense, grade, wear, worn; } s_t;
static void *create(const char *d, const char *j)
{
    s_t *s = calloc(1, sizeof *s);
    int i;
    (void)d, (void)j;
    for (i = 0; i < 8; i++)
        s->level[i] = s->shade[i] = 50;
    s->dense = 98;
    return s;
}
static void destroy(void *i) { free(i); }
static void midi(void *i, const uint8_t *m, int n, int src)
{
    s_t *s = i;
    (void)src;
    if (n == 3 && (m[0] & 0xF0) == 0x90 && m[2])
        s->on = 1, s->lane = m[1] & 7;
    else if (n == 3 && ((m[0] & 0xF0) == 0x80 || (m[0] & 0xF0) == 0x90))
        s->on = 0;
}
static void set(void *i, const char *k, const char *v)
{
    s_t *s = i;
    if (!strcmp(k, "level")) s->level[s->lane] = atoi(v);
    else if (!strcmp(k, "shade")) s->shade[s->lane] = atoi(v);
    else if (!strcmp(k, "lane")) s->lane = atoi(v) & 7;
    else if (!strcmp(k, "dense")) s->dense = atoi(v);
    else if (!strcmp(k, "grade")) { s->grade = atoi(v); if (s->grade && s->dense == 98) s->dense = 50; }
    else if (!strcmp(k, "zap") && atoi(v)) s->seed[s->lane] = s->seed[s->lane] * 1103515245 + 12345;
    else if (!strcmp(k, "wear")) s->wear = atoi(v), s->worn++;
    else if (!strcmp(k, "state")) sscanf(v, "%d %d", &s->master, &s->worn);
    else if (!strcmp(k, "master")) s->master = atoi(v);
}
static int get(void *i, const char *k, char *b, int n)
{
    s_t *s = i;
    if (!strcmp(k, "level")) return snprintf(b, (size_t)n, "%d", s->level[s->lane]);
    if (!strcmp(k, "shade")) return snprintf(b, (size_t)n, "%d", s->shade[s->lane]);
    if (!strcmp(k, "lane")) return snprintf(b, (size_t)n, "%d", s->lane);
    if (!strcmp(k, "dense")) return snprintf(b, (size_t)n, "%d", s->dense);
    if (!strcmp(k, "grade")) return snprintf(b, (size_t)n, "%d", s->grade);
    if (!strcmp(k, "zap")) return snprintf(b, (size_t)n, "0");
    if (!strcmp(k, "wear")) return snprintf(b, (size_t)n, "%d", s->wear);
    if (!strcmp(k, "state")) return snprintf(b, (size_t)n, "%d %d", s->master, s->worn);
    if (!strcmp(k, "master")) return snprintf(b, (size_t)n, "%d", s->master);
    return -1;
}
static void render(void *i, int16_t *o, int n)
{
    s_t *s = i;
    int f;
    g_in(&s->busy, "render_block");
    for (f = 0; f < n; f++, s->ph++)
        o[2 * f] = o[2 * f + 1] = (int16_t)(s->on ? ((s->ph >> 6 & 1) ? 60 : -60) * s->level[s->lane] : 0);
    g_out(&s->busy);
}
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, set, get, NULL, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { (void)h; return &API; }
