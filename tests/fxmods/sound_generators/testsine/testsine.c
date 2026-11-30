/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument: a sine a held note, only its own note-off ends it (CC 123 does nothing here, as in several real
 * ones: a lost note-off is heard for ever). level (its loudness), wave (a word; 3 an octave up), tone (an octave of
 * pitch), preset 0..200 (it sets level and tone too: no locks), slowp (60 ms a set), state as text; a state with "bad"
 * in it is not taken, one with "broken" is its own error (get_error). "notes": how many it holds; "races": guard.h's */
#include "../guard.h"
typedef struct { int broken, busy, on[128], preset, wave, slowp, sets; float level, tone, ph[128]; } s_t;
static const host_api_v1_t *H;
static const char *const W[4] = { "Sine", "Soft", "Hard", "Octave Up Sine" };
static void *create(const char *d, const char *j)
{
    s_t *s = calloc(1, sizeof *s);
    (void)d, (void)j;
    s->level = 0.5f;
    H->log("testsine: created");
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
    int w;
    g_in(&s->busy, "set_param");
    s->sets++;
    if (!strcmp(k, "level")) s->level = (float)atof(v);
    else if (!strcmp(k, "tone")) s->tone = (float)atof(v);
    else if (!strcmp(k, "wave")) {
        s->wave = atoi(v);
        for (w = 0; w < 4; w++)
            if (!strcmp(v, W[w])) s->wave = w;
    } else if (!strcmp(k, "preset")) s->preset = atoi(v), s->level = (float)s->preset / 200.0f, s->tone = 0;
    else if (!strcmp(k, "slowp")) g_nap(60), s->slowp = atoi(v);
    else if (!strcmp(k, "state") && strstr(v, "broken")) s->broken = 1;
    else if (!strcmp(k, "state") && !strstr(v, "bad")) {
        float l = 0, t = 0;
        int p = 0, wv = 0, sp = 0;
        if (sscanf(v, "{\"level\":%f,\"tone\":%f,\"wave\":%d,\"preset\":%d,\"slowp\":%d}", &l, &t, &wv, &p, &sp) == 5)
            s->level = l, s->tone = t, s->wave = wv, s->preset = p, s->slowp = sp;
    }
    g_out(&s->busy);
}
static int get(void *i, const char *k, char *b, int n)
{
    s_t *s = i;
    int r = -1, c, q = 0;
    g_in(&s->busy, "get_param");
    if (!strcmp(k, "level")) r = snprintf(b, (size_t)n, "%.5f", s->level);
    else if (!strcmp(k, "tone")) r = snprintf(b, (size_t)n, "%.5f", s->tone);
    else if (!strcmp(k, "wave")) r = snprintf(b, (size_t)n, "%d", s->wave);
    else if (!strcmp(k, "preset")) r = snprintf(b, (size_t)n, "%d", s->preset);
    else if (!strcmp(k, "slowp")) r = snprintf(b, (size_t)n, "%d", s->slowp);
    else if (!strcmp(k, "sets")) r = snprintf(b, (size_t)n, "%d", s->sets);
    else if (!strcmp(k, "races")) r = snprintf(b, (size_t)n, "%d", g_races);
    else if (!strcmp(k, "notes")) {
        for (c = 0; c < 128; c++) q += s->on[c] != 0;
        r = snprintf(b, (size_t)n, "%d", q);
    } else if (!strcmp(k, "state"))
        r = snprintf(b, (size_t)n, "{\"level\":%.5f,\"tone\":%.5f,\"wave\":%d,\"preset\":%d,\"slowp\":%d}", s->level, s->tone, s->wave, s->preset, s->slowp);
    g_out(&s->busy);
    return r;
}
static int error_(void *i, char *b, int n) { return ((s_t *)i)->broken ? snprintf(b, (size_t)n, "no such\twave") : 0; }
static void render(void *i, int16_t *o, int n)
{
    s_t *s = i;
    int f, c;
    const int16_t *in = (const int16_t *)(H->mapped_memory + H->audio_in_offset);   /* (silence, always there) */
    g_in(&s->busy, "render_block");
    g_rin();
    for (f = 0; f < n; f++) {
        float v = in[2 * f] / 32768.0f;
        for (c = 0; c < 128; c++)
            if (s->on[c]) {
                v += sinf(s->ph[c]) * s->level * (float)s->on[c] / 127.0f * 0.5f;
                s->ph[c] += 6.2831853f * 440.0f * powf(2.0f, ((float)(c - 69) + s->tone * 12.0f + (s->wave == 3 ? 12 : 0)) / 12.0f) / 44100.0f;
                if (s->ph[c] > 6.2831853f) s->ph[c] -= 6.2831853f;
            }
        v = v > 1 ? 1 : v < -1 ? -1 : v;
        o[2 * f] = o[2 * f + 1] = (int16_t)(v * 32000.0f);
    }
    g_rout();
    g_out(&s->busy);
}
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, set, get, error_, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { H = h; return &API; }
