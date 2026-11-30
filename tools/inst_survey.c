/* SPDX-License-Identifier: MPL-2.0 */
/* Installed Schwung instruments through src/inst.c, as the host runs them, and what each one does (a report, one block
 * of lines a module). For real modules, which are untrusted: ONLY in an offline, throwaway container
 * (tools/inst_survey.sh). Each module is surveyed in a process of its own, so one that crashes is reported too.
 *   inst_survey MODULES             (MODULES/sound_generators/<id>/) all of them
 *   inst_survey --one MODULES ID    one
 * Per module: its pages and parameters and who lists them; which may be locked (every name; those beside a list_param
 * apart); a chord; every parameter over its range; its sound out, into a second instance, the same chord compared by
 * its spectrum (with two controls: two instances of the same sound, and a new one, which should differ); the notes let
 * go one by one, the time until silence, an all off if it still sounds; two instances at once on two threads. */
#define _GNU_SOURCE
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "inst.h"

long fw_mem_free_mb(void) { return -1; }                  /* (fwrt.c's: no limit here) */
#define CHORD 4
static const int NOTE[CHORD] = { 48, 55, 60, 64 };
static void nap(int us) { usleep((useconds_t)us); }
static double ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1e3 + t.tv_nsec / 1e6; }
static void note(inst_t *x, int n, int v) { const uint8_t m[3] = { (uint8_t)(v ? 0x90 : 0x80), (uint8_t)n, (uint8_t)v }; inst_midi(x, m, 3, 0); }
static void settle(inst_t *x)                             /* until the worker is done */
{
    int16_t b[2 * INST_BLOCK];
    int i;
    for (i = 0; i < 20000; i++) {
        inst_render(x, b);
        if (!inst_busy(x))
            return;
        nap(500);
    }
    printf("ODD the worker was busy for over 10 s\n");
}
/* n blocks: the peak; into rec (mono, at most cap frames) when given */
static int play(inst_t *x, int n, float *rec, int cap)
{
    int16_t b[2 * INST_BLOCK];
    int p = 0, i, o = 0;
    while (n--) {
        inst_render(x, b);
        for (i = 0; i < INST_BLOCK; i++) {
            const int l = abs(b[2 * i]), r = abs(b[2 * i + 1]);
            p = l > p ? l : p, p = r > p ? r : p;
            if (rec && o < cap)
                rec[o++] = (float)(b[2 * i] + b[2 * i + 1]) / 2;
        }
    }
    return p;
}
/* its text and every value as the module says them */
static void values(inst_t *x, uint16_t v[FX_MAX_PARAMS])
{
    uint32_t ver;
    int i;
    for (i = 0; i < 180; i++)                              /* (they are read again, one a block) */
        play(x, 1, NULL, 0);
    memcpy(v, inst_vals(x, &ver), sizeof(uint16_t) * FX_MAX_PARAMS);
}
/* 48 bands, 40 Hz .. 12 kHz: the magnitudes (Goertzel, a window) over the recording */
#define NB 48
static void spectrum(const float *v, int n, double out[NB])
{
    int k, i;
    for (k = 0; k < NB; k++) {
        const double f = 40 * pow(300, k / (double)(NB - 1)), w = 6.283185307179586 * f / 44100, c = 2 * cos(w);
        double s0, s1, s2, e = 0;
        int seg, L = 4096, segs = n / L;
        for (seg = 0; seg < segs; seg++) {
            s1 = s2 = 0;
            for (i = 0; i < L; i++) {
                s0 = v[seg * L + i] * (0.5 - 0.5 * cos(6.283185307179586 * i / L)) + c * s1 - s2;
                s2 = s1, s1 = s0;
            }
            e += s1 * s1 + s2 * s2 - c * s1 * s2;
        }
        out[k] = sqrt(e / (segs ? segs : 1));
    }
}
static double alike(const double a[NB], const double b[NB])   /* 1: the same shape and level .. 0 */
{
    double ab = 0, aa = 0, bb = 0;
    int k;
    for (k = 0; k < NB; k++)
        ab += a[k] * b[k], aa += a[k] * a[k], bb += b[k] * b[k];
    if (aa < 1 && bb < 1)
        return 1;
    return aa + bb > 0 ? 2 * ab / (aa + bb) : 1;
}
#define SEC 1
#define BLOCKS (SEC * 44100 / INST_BLOCK)
static int chord_of(inst_t *x, double sp[NB])              /* the chord from silence */
{
    static float rec[SEC * 44100];
    int i, p;
    memset(rec, 0, sizeof rec);
    for (i = 0; i < CHORD; i++)
        note(x, NOTE[i], 100);
    p = play(x, BLOCKS, rec, SEC * 44100);
    spectrum(rec, SEC * 44100, sp);
    return p;
}
static double let_go(inst_t *x, int *end)                  /* note by note: seconds to silence, -1 still sounds at 20 s */
{
    const int lim = 20 * 44100 / INST_BLOCK;
    int i, quiet = 0, p = 0;
    for (i = 0; i < CHORD; i++)
        note(x, NOTE[i], 0);
    for (i = 0; i < lim && quiet < 86; i++) {              /* (a quarter of a second of it) */
        p = play(x, 1, NULL, 0);
        quiet = p <= 8 ? quiet + 1 : 0;
    }
    *end = p;
    return quiet >= 86 ? (i - 86) * (double)INST_BLOCK / 44100 : -1;
}
static char *text_of(inst_t *x, uint8_t **img, long *n, int *kind)
{
    const uint8_t *b;
    char why[160];
    int i;
    for (i = 0; i < 20000 && (*n = inst_turn(x, &b)) == 0; i++)
        settle(x), nap(500);
    if (*n <= 0)
        return NULL;
    *img = malloc((size_t)*n);
    memcpy(*img, b, (size_t)*n);
    return inst_img_text(*img, (size_t)*n, inst_mod(x)->id, kind, why, sizeof why);
}
static inst_t *again(inst_mod_t *m, const uint8_t *img, long n, int *bad)
{
    char err[300] = "";
    inst_t *x = inst_open(m, img, img ? (size_t)n : 0, 0, bad, err, sizeof err);
    if (!x)
        printf("ODD it does not open again: %s\n", err);
    return x;
}

typedef struct { inst_t *x; int peak, seed; } two_t;
static void *two_main(void *a)
{
    two_t *t = a;
    const inst_mod_t *m = inst_mod(t->x);
    unsigned r = (unsigned)t->seed;
    int i, n = 60, k = 0;
    for (i = 0; i < 700; i++) {                           /* 2 s */
        int p;
        /* (as a step is: its locks before its note, let go before the next one. Dexed's note is silent when a value is
         * set after its note-on in the same block, so not that way round) */
        if (m->fx.np && i % 50 == 0) {
            inst_free(t->x, k, 0);
            k = (int)(rand_r(&r) % (unsigned)m->fx.np);
            if (i % 100 == 0 && m->imax[k])
                inst_lock(t->x, k, (int)(rand_r(&r) % (unsigned)(m->imax[k] + 1)), 0);   /* (one it may not: nothing) */
        }
        if (i % 50 == 0)
            note(t->x, n, i % 100 ? 0 : 100);
        if (i % 100 == 50)
            n = 40 + (int)(rand_r(&r) % 40);
        if (i % 100 == 60) {
            const uint8_t *b;
            inst_turn(t->x, &b);
        }
        p = play(t->x, 1, NULL, 0);
        t->peak = p > t->peak ? p : t->peak;
        if (inst_busy(t->x))
            nap(500);
    }
    inst_all_off(t->x);
    play(t->x, 2, NULL, 0);
    return NULL;
}

static int one(const char *dir, const char *id)
{
    inst_lib_t *L = inst_scan(dir);
    inst_mod_t *m = inst_find(L, id);
    inst_t *x, *y, *z, *f;
    uint8_t *img = NULL, *img2 = NULL;
    char err[300] = "", *t, *t2;
    int bad = 0, k, i, n = 0, listed, idle, p1, p2, end = 0, kind = 0, kind2 = 0, nset = 0, held;
    long len = 0, len2 = 0;
    double s1[NB], s2[NB], s3[NB], s4[NB], t0, rel;
    inst_stats_t st;
    setvbuf(stdout, NULL, _IOLBF, 0);
    if (!m)
        return printf("REFUSED not listed\n"), 1;
    printf("NAME %s | %s | version %s\n", m->name, m->abbrev[0] ? m->abbrev : "(no abbrev)", m->version);
    listed = m->fx.np;
    t0 = ms();
    x = inst_open(m, NULL, 0, 0, &bad, err, sizeof err);
    if (!x) {
        printf("REFUSED %s (after %.0f ms)\n", err, ms() - t0);
        return 1;
    }
    inst_stats(x, &st);
    printf("OPEN ok, probe and all %.0f ms; create %.1f ms; %ld KB in the probe\n", ms() - t0, st.create_us / 1000.0, m->need_kb);
    printf("PAGES %d, parameters %d, from %s\n", m->fx.npg, m->fx.np, listed ? "module.json" : m->fx.np ? "the module itself" : "nowhere");
    for (k = 0; k < m->fx.npg; k++) {
        printf("PAGE %s:", m->fx.pg[k].name);
        for (i = 0; i < RFM_MOVE_FX_KNOBS; i++)
            if (m->fx.pg[k].knob[i] >= 0)
                printf(" %s", m->fx.p[m->fx.pg[k].knob[i]].key);
        putchar('\n');
    }
    for (k = 0; k < m->fx.np; k++)
        n += m->lock_ok[k] && k < RFM_MOVE_INST_LOCKS && m->imax[k] <= 254;
    printf("LOCKABLE %d of %d (the core's limits too)\n", n, m->fx.np);
    for (i = 0; i < 2; i++) {
        printf(i ? "LOCK-BESIDE-LIST" : "LOCK");
        for (k = 0; k < m->fx.np; k++)
            if (m->lock_ok[k] && k < RFM_MOVE_INST_LOCKS && m->imax[k] <= 254 && !!m->fx.p[k].beside == i)
                printf(" | %s (\"%s\", 0..%d%s)", m->fx.p[k].key, m->fx.p[k].name, m->imax[k], m->fx.p[k].type == FXP_ENUM ? ", list" : "");
        putchar('\n');
    }
    printf("NOLOCK-CHOOSER");
    for (k = 0; k < m->fx.np; k++)
        if (inst_chooser(&m->fx.p[k]))
            printf(" | %s (\"%s\")%s", m->fx.p[k].key, m->fx.p[k].name, m->back_ok[k] ? " [the probe alone passes it]" : "");
    printf("\nNOLOCK-PROBE");
    for (k = 0; k < m->fx.np; k++)
        if (!inst_chooser(&m->fx.p[k]) && !m->lock_ok[k])
            printf(" | %s%s", m->fx.p[k].key, m->slow[k] ? " (slow)" : "");
    printf("\nSTATE-KIND %s\n", m->state_ok ? "its own state" : m->fx.np ? "its parameters" : "none");
    settle(x);
    idle = play(x, 344, NULL, 0);
    p1 = chord_of(x, s1);
    printf("SOUND idle peak %d, chord peak %d: %s\n", idle, p1, p1 > 8 && idle <= 8 ? "sounds" : p1 > 8 ? "sounds, and without notes too" : "SILENT");
    rel = let_go(x, &end);
    held = inst_held(x);
    if (rel < 0) {
        printf("NOTEOFF still sounds 20 s after its note-offs (peak %d, host holds %d)\n", end, held);
        inst_all_off(x);
        play(x, 1, NULL, 0);
        for (i = 0; i < 1723 && (end = play(x, 2, NULL, 0)) > 8; i++) {}
        printf("ALLOFF %s\n", end <= 8 ? "silent" : "STILL SOUNDS after another 10 s");
    } else
        printf("NOTEOFF silent after %.2f s (host holds %d)\n", rel, held);
    /* every parameter over its range: the ends, a few between (all of a short one), then back to where it was */
    {
        uint32_t ver;
        uint16_t was[FX_MAX_PARAMS];
        memcpy(was, inst_vals(x, &ver), sizeof was);
        for (k = 0; k < m->fx.np; k++) {
            const int top = m->imax[k], s = top <= 24 ? 1 : top / 24;
            for (i = 0; i <= top; i += s, nset++) {
                inst_set(x, k, i);
                settle(x);
            }
            inst_set(x, k, top), settle(x), inst_set(x, k, was[k]), settle(x);
        }
        inst_stats(x, &st);
        printf("SWEEP %d sets; the longest %.2f ms (%s); longest block %.2f ms\n", nset, st.worst_set_us / 1000.0,
               m->fx.np ? m->fx.p[st.worst_set_k].key : "-", st.worst_us / 1000.0);
        printf("SLOW");
        for (k = 0; k < m->fx.np; k++)
            if (m->slow[k])
                printf(" | %s", m->fx.p[k].key);
        putchar('\n');
    }
    inst_close(x, NULL);
    /* its sound: a new one, some of its parameters moved (nothing that chooses a sound), out and into another */
    if (!(x = again(m, NULL, 0, &bad)))
        return 1;
    settle(x);
    for (k = i = 0; k < m->fx.np && i < 6; k++)
        if (m->lock_ok[k] && m->imax[k] >= 3) {
            uint32_t ver;
            const int v = inst_vals(x, &ver)[k], d = m->imax[k] / 4;
            inst_set(x, k, v + d <= m->imax[k] ? v + d : v - d);
            i++;
        }
    settle(x);
    play(x, 60, NULL, 0);
    t = text_of(x, &img, &len, &kind);
    inst_stats(x, &st);
    printf("STATE %ld bytes, kind %d, read in %.2f ms%s%s\n", t ? len - INST_HDR : -1, kind, st.worst_turn_us / 1000.0,
           t ? "" : ": ", t ? "" : inst_why(x));
    if (t) {
        y = again(m, img, len, &bad);
        printf("RESTORE %s\n", !y ? "REFUSED" : bad == INST_UNSURE ? "opens; does NOT say the same text (unsure: the stored one is kept at its first save)" : "says the very same text");
        z = y ? again(m, img, len, &i) : NULL;
        f = z ? again(m, NULL, 0, &i) : NULL;
        if (f) {
            settle(y), settle(z), settle(f);
            play(y, 60, NULL, 0), play(z, 120, NULL, 0), play(f, 60, NULL, 0);
            t2 = text_of(y, &img2, &len2, &kind2);
            if (t2 && strcmp(t, t2)) {
                size_t o = 0;
                while (t[o] && t[o] == t2[o])
                    o++;
                printf("STATE-DIFF %zu and %zu bytes; from %zu: was \"%.60s\" now \"%.60s\"\n", strlen(t), strlen(t2), o,
                       t + (o > 20 ? o - 20 : 0), t2 + (o > 20 ? o - 20 : 0));
            }
            free(t2);
            p1 = chord_of(x, s1), p2 = chord_of(y, s2), chord_of(z, s3), chord_of(f, s4);
            printf("COMPARE restored %.4f (peaks %d, %d); control, two restored: %.4f; control, a new one: %.4f\n",
                   alike(s1, s2), p1, p2, alike(s2, s3), alike(s1, s4));
            inst_close(f, NULL);
        }
        if (z)
            inst_close(z, NULL);
        if (y)
            inst_close(y, NULL);
    }
    inst_close(x, NULL);
    /* locks: each that may be, on, notes on other pads, then free; after all of them its text, its values and its
     * sound must be what they are in one that was played the same notes and never locked (and that one again: the
     * control of what is the module's own chance) */
    {
        static uint16_t v1[FX_MAX_PARAMS], v2[FX_MAX_PARAMS];
        inst_t *w[3];
        uint8_t *im[3] = { NULL, NULL, NULL };
        char *tx[3] = { NULL, NULL, NULL };
        long ln;
        int c, kd, nl = 0, dv = 0, hush = 0, worst = 0;
        for (c = 0; c < 3; c++) {
            if (!(w[c] = again(m, NULL, 0, &bad)))
                return 1;
            settle(w[c]);
            for (k = 0; k < m->fx.np; k++) {
                if (!m->lock_ok[k] || k >= RFM_MOVE_INST_LOCKS || m->imax[k] > 254)
                    continue;
                for (i = 0; i < 2; i++) {                  /* (far ends, over blocks; and inside one block) */
                    const int a = 36 + (k * 5 + i) % 12, b = 48 + (k * 7 + i) % 24;
                    note(w[c], a, 100), play(w[c], 1, NULL, 0);
                    if (c == 0)
                        inst_lock(w[c], k, i ? m->imax[k] : 0, 5), nl++;
                    if (c == 0 && i)
                        inst_free(w[c], k, 100);
                    note(w[c], a, 0), note(w[c], b, 100), play(w[c], 2, NULL, 0);
                    note(w[c], b, 0), play(w[c], 1, NULL, 0);
                    if (c == 0)
                        inst_free(w[c], k, 0);
                    play(w[c], 1, NULL, 0);
                    if (c == 0 && inst_locked(w[c]))
                        hush++;
                    settle(w[c]);
                }
            }
            inst_all_off(w[c]);
            play(w[c], 3 * BLOCKS, NULL, 0);
            tx[c] = text_of(w[c], &im[c], &ln, &kd);
        }
        values(w[0], v1), values(w[1], v2);
        for (k = 0; k < m->fx.np; k++)
            if (v1[k] != v2[k]) {
                if (!dv++)
                    worst = k;
            }
        chord_of(w[0], s1), chord_of(w[1], s2), chord_of(w[2], s3);
        printf("LOCKS %d locked and freed (%d left locked); its text %s (two never locked: %s); %d values differ%s%s; its sound %.4f (two never locked: %.4f; levels %.0f, %.0f)\n",
               nl, hush, !tx[0] || !tx[1] ? "none" : strcmp(tx[0], tx[1]) ? "DIFFERS" : "the same",
               !tx[1] || !tx[2] ? "none" : strcmp(tx[1], tx[2]) ? "differ" : "the same", dv, dv ? ": " : "", dv ? m->fx.p[worst].key : "",
               alike(s1, s2), alike(s2, s3), sqrt(s1[12]), sqrt(s2[12]));
        if (tx[0] && tx[1] && strcmp(tx[0], tx[1])) {
            size_t o = 0;
            while (tx[0][o] && tx[0][o] == tx[1][o])
                o++;
            printf("LOCKS-DIFF from %zu: locked \"%.70s\" never \"%.70s\"\n", o, tx[0] + (o > 24 ? o - 24 : 0), tx[1] + (o > 24 ? o - 24 : 0));
        }
        for (c = 0; c < 3; c++)
            inst_close(w[c], NULL), free(tx[c]), free(im[c]);
    }
    /* a lock while a note sounds (one step of the value, so what is heard after is not its level): a module may end its
     * notes at any set, and a step's end is one */
    if ((x = again(m, NULL, 0, &bad))) {
        int cuts = 0, tried = 0;
        settle(x);
        printf("LOCK-CUTS-NOTES");
        for (k = 0; k < m->fx.np; k++) {
            uint32_t ver;
            int v, before, after;
            if (!m->lock_ok[k] || k >= RFM_MOVE_INST_LOCKS || m->imax[k] > 254)
                continue;
            for (i = 0; i < CHORD; i++)
                note(x, NOTE[i], 100);
            play(x, 10, NULL, 0);
            before = play(x, 10, NULL, 0);
            v = inst_vals(x, &ver)[k];
            inst_lock(x, k, v < m->imax[k] ? v + 1 : v - 1, 0);
            play(x, 2, NULL, 0);
            after = play(x, 6, NULL, 0);
            inst_free(x, k, 0);
            inst_all_off(x);
            play(x, 200, NULL, 0);
            if (before > 100) {
                tried++;
                if (after * 20 < before)
                    printf(" | %s (%d to %d)", m->fx.p[k].key, before, after), cuts++;
            }
        }
        printf(" = %d of %d tried\n", cuts, tried);
        inst_close(x, NULL);
    }
    /* two at once, each on its thread */
    {
        pthread_t th[2];
        two_t w[2] = { { again(m, NULL, 0, &bad), 0, 11 }, { again(m, NULL, 0, &bad), 0, 22 } };
        if (w[0].x && w[1].x) {
            pthread_create(&th[0], NULL, two_main, &w[0]), pthread_create(&th[1], NULL, two_main, &w[1]);
            pthread_join(th[0], NULL), pthread_join(th[1], NULL);
            printf("TWO at once, 2 s each: ok (peaks %d, %d; held %d, %d)\n", w[0].peak, w[1].peak, inst_held(w[0].x), inst_held(w[1].x));
        }
        inst_close(w[0].x, NULL), inst_close(w[1].x, NULL);
    }
    inst_log_flush();
    printf("DONE\n");
    fflush(stdout);
    _exit(0);                                              /* (as the host: no module is unloaded) */
}
int main(int argc, char **argv)
{
    inst_lib_t *L;
    int i;
    if (argc == 4 && !strcmp(argv[1], "--inst-probe"))
        return inst_probe_main(argv[2], argv[3]);
    if (argc == 4 && !strcmp(argv[1], "--one"))
        return one(argv[2], argv[3]);
    if (argc != 2)
        return 2;
    L = inst_scan(argv[1]);
    printf("LISTED %d\n", L->n);
    for (i = 0; i < L->n; i++) {
        pid_t pid;
        int st, s;
        printf("\n=== %s\n", L->mod[i].id);
        fflush(stdout);
        if ((pid = fork()) == 0) {
            execl("/proc/self/exe", argv[0], "--one", argv[1], L->mod[i].id, (char *)NULL);
            _exit(99);
        }
        for (s = 0; s < 2400 && waitpid(pid, &st, WNOHANG) == 0; s++)
            nap(100000);
        if (s == 2400) {
            kill(pid, SIGKILL), waitpid(pid, &st, 0);
            printf("ENDED by the survey after 240 s\n");
        } else if (WIFSIGNALED(st))
            printf("CRASHED signal %d\n", WTERMSIG(st));
        else
            printf("EXIT %d\n", WEXITSTATUS(st));
    }
    return 0;
}
