/* SPDX-License-Identifier: MPL-2.0 */
/* src/inst.c on the test instruments (tests/fxmods/sound_generators, built into build/fxmods): the scan, the probe and
 * every refusal, notes, values, step locks, the sound saved and restored (and never mistaken or overwritten), a slow
 * parameter on its worker, floods, two instances on two threads. The audio and the module's own values are compared,
 * each with a control. tests/inst_test.sh runs it plain, with ASan + UBSan and with TSan. The modules' own guard ends
 * the process when an instance is entered twice at once (guard.h). */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "inst.h"

#ifndef MODS
#define MODS "build/fxmods"
#endif

static int g_n, g_fail;
#define CHECK(c, ...)                                                                                               \
    do {                                                                                                            \
        const int c_ = !!(c);                                                                                       \
        g_n++;                                                                                                      \
        printf(c_ ? "  ok    " : "  FAIL  ");                                                                       \
        g_fail += !c_;                                                                                              \
        printf(__VA_ARGS__);                                                                                        \
        putchar('\n');                                                                                              \
        fflush(stdout);                                                                                             \
    } while (0)

static long g_free_mb = 1000;
long fw_mem_free_mb(void) { return g_free_mb; }          /* (fwrt.c's) */

static void nap(int ms) { usleep((useconds_t)ms * 1000u); }
static uint64_t ns(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000u + (uint64_t)t.tv_nsec;
}

/* ---- a slot as the engine has it: its render thread, a block at a time, the queue filled between two */
typedef struct {
    inst_t *x;
    pthread_t thr;
    int go, done, job, quit;                             /* (atomic) job 0 a block, 1 a turn */
    int16_t blk[2 * INST_BLOCK];
    const uint8_t *img;
    long img_n;
} slot_t;
static void *slot_main(void *arg)
{
    slot_t *s = arg;
    int seen = 0, g;
    for (;;) {
        while ((g = __atomic_load_n(&s->go, __ATOMIC_ACQUIRE)) == seen)
            if (__atomic_load_n(&s->quit, __ATOMIC_ACQUIRE))
                return NULL;
            else
                usleep(20);
        seen = g;
        if (s->job)
            s->img_n = inst_turn(s->x, &s->img);
        else
            inst_render(s->x, s->blk);
        __atomic_store_n(&s->done, seen, __ATOMIC_RELEASE);
    }
}
static void slot_start(slot_t *s, inst_t *x)
{
    memset(s, 0, sizeof *s);
    s->x = x;
    if (pthread_create(&s->thr, NULL, slot_main, s) != 0)
        abort();
}
static void slot_go(slot_t *s, int job) { s->job = job, __atomic_store_n(&s->go, s->go + 1, __ATOMIC_RELEASE); }
static void slot_wait(slot_t *s)
{
    while (__atomic_load_n(&s->done, __ATOMIC_ACQUIRE) != s->go)
        usleep(10);
}
static void block(slot_t *s) { slot_go(s, 0), slot_wait(s); }
static void slot_stop(slot_t *s)
{
    __atomic_store_n(&s->quit, 1, __ATOMIC_RELEASE);
    pthread_join(s->thr, NULL);
}
static int peak(slot_t *s, int blocks)                   /* the peak of the next blocks */
{
    int p = 0, i;
    while (blocks--) {
        block(s);
        for (i = 0; i < 2 * INST_BLOCK; i++) {
            const int v = abs(s->blk[i]);
            p = v > p ? v : p;
        }
    }
    return p;
}
/* upward zero crossings: from below 0 to above it, however many samples of exactly 0 are between (each crossing once:
 * counting "v >= 0" counted a 0 and the sample after it, 53 for 51). *last: the last sample that was not 0 */
static int cross(const int16_t *v, int step, int n, int *last)
{
    int c = 0;
    for (; n-- > 0; v += step)
        if (*v) {
            c += *last < 0 && *v > 0;
            *last = *v;
        }
    return c;
}
static int crossings(slot_t *s, int blocks)              /* .. of the next blocks (its pitch) */
{
    int n = 0, last = 0;
    while (blocks--) {
        block(s);
        n += cross(s->blk, 2, INST_BLOCK, &last);
    }
    return n;
}
static void counter(void)                                /* the counter itself, on signals whose crossings are known */
{
    static const int16_t Z1[] = { -3, 0, 5, 2, -1, 0, 0, 0, 4, -2, 3, 0, 3, 0, -1, 0, -1, 0, 1 };   /* 4 */
    static const int16_t Z0[] = { 0, 0, 5, 0, 5, -1, 0, -1, 0, 0 };                                 /* 0 */
    int16_t v[4410];
    int last = 0, i, n, f;
    n = cross(Z1, 1, (int)(sizeof Z1 / sizeof Z1[0]), &last);
    CHECK(n == 4, "the crossing counter: 4 with zeros in and between them (%d)", n);
    last = 0;
    n = cross(Z0, 1, (int)(sizeof Z0 / sizeof Z0[0]), &last);
    CHECK(n == 0, ".. 0 where it never goes from below to above (%d)", n);
    for (f = 50; f <= 1000; f *= 2) {                    /* (its zeros are exactly 0) */
        const int per = 4410 / (f / 10), want = (4410 - 2) / per;   /* (one at each whole period past 0) */
        int zeros = 0, l2 = 0, a, b;
        for (i = 0; i < 4410; i++) {
            v[i] = (int16_t)lrint(6000 * sin(6.283185307179586 * (i % per) / per));
            zeros += !v[i];
        }
        a = cross(v, 1, 1000, &l2), b = cross(v + 1000, 1, 3410, &l2);   /* (in two parts: what is between counts) */
        CHECK(zeros >= want && a + b == want, ".. a sine of %d samples a period, %d of them exactly 0: %d rises (%d)",
              per, zeros, want, a + b);
    }
}
static void on(inst_t *x, int n, int v) { const uint8_t m[3] = { (uint8_t)(v ? 0x90 : 0x80), (uint8_t)n, (uint8_t)v }; inst_midi(x, m, 3, 0); }
static char *sound(slot_t *s)                            /* its sound's text by a turn (malloc'd), NULL none */
{
    char why[160];
    int kind;
    slot_go(s, 1), slot_wait(s);
    return s->img_n > 0 ? inst_img_text(s->img, (size_t)s->img_n, inst_mod(s->x)->id, &kind, why, sizeof why) : NULL;
}

static inst_lib_t *L;
static inst_mod_t *mod(const char *id) { return inst_find(L, id); }
static inst_t *open_(const char *id, const uint8_t *img, size_t n, int *bad, char err[300])
{
    err[0] = 0;
    return inst_open(mod(id), img, n, 0, bad, err, 300);
}
static inst_t *must(inst_t *x, const char *err)          /* (nothing after it would mean anything) */
{
    if (!x) {
        printf("  FAIL  it does not open: %s\ninst_test: stopped\n", err);
        exit(1);
    }
    return x;
}
static int par(const inst_mod_t *m, const char *key)
{
    int k;
    for (k = 0; k < m->fx.np; k++)
        if (!strcmp(m->fx.p[k].key, key))
            return k;
    return -1;
}

/* ================================================================ the scan */
static void put(const char *p, const char *t)
{
    FILE *f = fopen(p, "w");
    if (f)
        fputs(t, f), fclose(f);
}
static void scan(const char *tmp)
{
    char d[512], c[1200];
    inst_lib_t *t;
    inst_mod_t *m;
    int i, sorted = 1;
    L = inst_scan(MODS);
    CHECK(L->n == 14, "%d instruments listed", L->n);
    for (i = 1; i < L->n; i++)
        sorted &= strcasecmp(L->mod[i - 1].name, L->mod[i].name) <= 0;
    CHECK(sorted, "A-Z by name");
    m = mod("sw-testsine");
    CHECK(m && !strcmp(m->name, "Sine Test") && !strcmp(m->abbrev, "SI") && !strcmp(m->version, "1.2.3") &&
          !strcmp(m->desc, "A test sine: caf without its accent."), "its names (non-ASCII skipped): %s", m ? m->desc : "?");
    CHECK(m->fx.np == 5 && m->fx.npg == 2 && m->core.nparams == 5 && m->core.npages == 2 && m->core.pages[0].knob[3] == -1 &&
          m->core.pages[0].knob[4] == par(m, "preset"), "its pages, a gap kept");
    CHECK(m->imax[par(m, "preset")] == 200 && m->core.params[par(m, "preset")].imax == 200, "a preset number past 127: 0..200");
    CHECK(inst_id("sw-plaits") && !inst_id("felucca") && !inst_id("s") && !inst_id(NULL), "what an instrument's id is");
    /* what is left out, each with a good one beside it */
    snprintf(d, sizeof d, "%s/mods/sound_generators", tmp);
    snprintf(c, sizeof c, "mkdir -p %s/linein %s/fm1-spike %s/nodsp %s/v1 %s/good %s/badid %s/dup && "
             "for x in linein fm1-spike good badid dup; do cp " MODS "/sound_generators/testbare/dsp.so %s/$x/dsp.so; done",
             d, d, d, d, d, d, d, d);
    CHECK(system(c) == 0, "the folders made");
#define MJ(x, t) (snprintf(c, sizeof c, "%s/%s/module.json", d, x), put(c, t))
    MJ("linein", "{\"id\":\"linein\",\"name\":\"Line In\"}");
    MJ("fm1-spike", "{\"id\":\"fm1-spike\",\"name\":\"FM-1\"}");
    MJ("nodsp", "{\"id\":\"nodsp\",\"name\":\"No dsp\"}");
    MJ("v1", "{\"id\":\"v1\",\"name\":\"V1\"}");
    snprintf(c, sizeof c, "%s/v1/dsp.so", d);
    {   /* (a file without the v2 entry's name, long enough) */
        char big[4096];
        memset(big, 'x', sizeof big - 1), big[sizeof big - 1] = 0;
        memcpy(big + 100, "move_plugin_init_v1", 20);
        put(c, big);
    }
    MJ("good", "{\"name\":\"Good\",\"dsp\":\"../good/dsp.so\"}");   /* (no id: the folder's; a path as dsp: dsp.so) */
    MJ("badid", "{\"id\":\"a/../b\",\"name\":\"Bad\"}");
    MJ("dup", "{\"id\":\"good\",\"name\":\"Good again\"}");
    t = inst_scan((snprintf(c, sizeof c, "%s/mods", tmp), c));
    CHECK(t->n == 1 && !strcmp(t->mod[0].id, "sw-good") && strstr(t->mod[0].fx.so, "/dsp.so") && !strstr(t->mod[0].fx.so, ".."),
          "only the complete v2 module with an id of its own: %d (%s)", t->n, t->n ? t->mod[0].id : "");
    inst_lib_free(t);
    MJ("good", "{\"id\":\"a-module-id-that-is-too-long-to-fit\",\"name\":\"Long\"}");
    MJ("dup", "{\"id\":\"twenty-eight-characters-id-x\",\"name\":\"Fits\"}");
    t = inst_scan((snprintf(c, sizeof c, "%s/mods", tmp), c));
    CHECK(t->n == 1 && !strcmp(t->mod[0].id, "sw-twenty-eight-characters-id-x") && strlen(t->mod[0].id) == 31,
          "an id that does not fit is not listed, one that just does is");
    inst_lib_free(t);
    t = inst_scan("/nowhere");
    CHECK(t && t->n == 0, "no modules: an empty list");
    inst_lib_free(t);
}

/* ================================================================ the probe and the refusals */
static void refusals(void)
{
    char err[300], first[300];
    inst_t *x;
    inst_mod_t *m;
    uint64_t t0;
    int bad = 0;
    x = open_("sw-testcrash", NULL, 0, &bad, err);
    /* (a sanitizer ends the child with an exit of its own, not the signal: both are refused, and both say where) */
    CHECK(!x && !bad && (strstr(err, "crashed") || strstr(err, "stopped")) && strstr(err, "create"),
          "a crash is refused, this process lives: %s", err);
    snprintf(first, sizeof first, "%s", err);
    t0 = ns();
    x = open_("sw-testcrash", NULL, 0, &bad, err);
    CHECK(!x && !strcmp(err, first) && ns() - t0 < 5000000u, "refused again at once, for the same reason");
    t0 = ns();
    x = open_("sw-testhang", NULL, 0, &bad, err);
    CHECK(!x && strstr(err, "hung") && ns() - t0 < 20000000000u, "a hang is refused after %d s: %s", (int)((ns() - t0) / 1000000000u), err);
    x = open_("sw-nothere", NULL, 0, &bad, err);
    CHECK(!x && err[0], "one that is not installed: %s", err);
    /* the memory check: refused, not marked (the control: with memory it loads) */
    g_free_mb = -2000;
    g_free_mb = 0;
    m = mod("sw-testbare");
    x = open_("sw-testbare", NULL, 0, &bad, err);
    if (x)
        inst_close(x, NULL);
    m->need_kb = 50 * 1024;
    x = open_("sw-testbare", NULL, 0, &bad, err);
    CHECK(!x && strstr(err, "memory") && m->probed == 1, "no memory: refused, its probe still passed: %s", err);
    g_free_mb = 1000;
    x = open_("sw-testbare", NULL, 0, &bad, err);
    CHECK(x != NULL, "with memory it loads");
    if (x) {   /* no parameters, no state, NULL set_param and get_param */
        slot_t s;
        char *t;
        slot_start(&s, x);
        on(x, 60, 100);
        CHECK(peak(&s, 4) > 1000, "a module with no parameters and no state plays");
        inst_set(x, 0, 5), inst_lock(x, 3, 1, 0), inst_free(x, 200, 0);
        t = sound(&s);
        CHECK(!t && inst_why(x)[0], "its sound: none (%s)", inst_why(x));
        free(t);
        slot_stop(&s);
        inst_close(x, NULL);
    }
    /* what a module says itself: its pages, a preset list as long as it says; nothing in that text is the probe's */
    x = open_("sw-testdyn", NULL, 0, &bad, err);
    m = mod("sw-testdyn");
    CHECK(x && m->fx.np == 2 && m->core.nparams == 2 && m->fx.npg == 1, "pages it lists itself: %d parameters %s", m->fx.np, err);
    if (x) {
        CHECK(par(m, "preset") >= 0 && m->imax[par(m, "preset")] == 299 && m->core.params[par(m, "preset")].imax == 299,
              "its preset list: 0..299");
        CHECK(!m->state_ok, "it has no state");
        inst_close(x, NULL);
    }
    CHECK(inst_same_sound("{\"a\":0.2677,\"b\":1}", "{\"a\":0.2680,\"b\":1}") && inst_same_sound("-0.5000", "-0.500"),
          "a state written out with more decimals than the value says is the same sound");
    CHECK(!inst_same_sound("{\"a\":0.3780}", "{\"a\":0.0000}") && !inst_same_sound("{\"a\":0.268}", "{\"a\":0.270}") &&
              !inst_same_sound("a1", "a2") && !inst_same_sound("1", "1.0000") && !inst_same_sound("12", "1") &&
              !inst_same_sound("0.5", "0.5,") && !inst_same_sound("", "0") && !inst_same_sound("QUJ9", "QUJ8"),
          "another value, another whole number, another length is another sound");
    x = open_("sw-testold", NULL, 0, &bad, err);   /* (module.json's list is not its DSP's: Surge XT, Sample Slicer) */
    m = mod("sw-testold");
    CHECK(x && m->fx.np == 3 && par(m, "filter1_cutoff") >= 0 && par(m, "cutoff") < 0 && m->core.nparams == 3 &&
              m->core.params == m->cpar, "a list its DSP does not know: its own instead, %d parameters %s", m->fx.np, err);
    if (x) {
        CHECK(m->fx.npg == 3 && !strcmp(m->fx.pg[0].name, "Old") && !strcmp(m->fx.pg[1].name, "tone") &&
                  !strcmp(m->fx.pg[2].name, "amp"), "the levels behind its \"children\" have pages, the copy of the first "
              "one none (%d pages)", m->fx.npg);
        CHECK(par(m, "filter1_cutoff") >= 0 && m->lock_ok[par(m, "filter1_cutoff")], "what is on that one has its locks");
        inst_close(x, NULL);
    }
    x = open_("sw-testsine", NULL, 0, &bad, err);
    m = mod("sw-testsine");
    CHECK(x && m->state_ok, "the sine loads, its state can be saved: %s", err);
    CHECK(m->lock_ok[par(m, "level")] && m->lock_ok[par(m, "wave")] && m->lock_ok[par(m, "tone")],
          "a parameter that changes only itself has locks");
    CHECK(!m->lock_ok[par(m, "preset")] && m->core.params[par(m, "preset")].nolock, "a preset that changes others has none");
    CHECK(m->slow[par(m, "slowp")] && !m->lock_ok[par(m, "slowp")] && !m->slow[par(m, "level")],
          "a slow parameter is found by the probe, has none");
    if (x)
        inst_close(x, NULL);
    x = open_("sw-testpars", NULL, 0, &bad, err);
    CHECK(x && !mod("sw-testpars")->state_ok, "a module without a state: its parameters are saved instead");
    if (x)
        inst_close(x, NULL);
}

/* ================================================================ notes, values, locks */
static void playing(void)
{
    char err[300], *t, *t2;
    int bad, i, j, a, b, c, lv, tn, wv, pr;
    uint32_t ver, ver0;
    inst_t *x = must(open_("sw-testsine", NULL, 0, &bad, err), err);
    inst_mod_t *m = mod("sw-testsine");
    slot_t s;
    lv = par(m, "level"), tn = par(m, "tone"), wv = par(m, "wave"), pr = par(m, "preset");
    slot_start(&s, x);
    CHECK(peak(&s, 8) == 0, "nothing played: silence");
    on(x, 69, 100);
    a = peak(&s, 20);
    CHECK(a > 4000 && inst_held(x) == 1, "a note sounds (%d)", a);
    on(x, 69, 0);
    block(&s);
    CHECK(peak(&s, 8) == 0 && inst_held(x) == 0, "and stops");
    on(x, 69, 30);
    b = peak(&s, 20);
    CHECK(b > 0 && b < a / 2, "its velocity (%d, %d)", b, a);
    on(x, 69, 0);
    /* all notes off: this module does not know CC 123, every held note ends by its own note-off */
    on(x, 60, 100), on(x, 64, 100), on(x, 67, 100);
    block(&s);
    i = inst_held(x);
    inst_all_off(x);
    block(&s);
    CHECK(i == 3 && inst_held(x) == 0 && peak(&s, 8) == 0, "all notes off ends every note of a module that ignores CC 123");
    /* the knob's own value: every value of a number past 127 */
    on(x, 69, 100);
    inst_set(x, pr, 200);
    a = peak(&s, 20);
    inst_set(x, pr, 20);
    b = peak(&s, 20);
    CHECK(a > 5 * b && b > 0, "preset 200 is louder than 20 (%d, %d)", a, b);
    inst_vals(x, &ver0);
    inst_set(x, pr, 130);
    for (i = 0; i < 80; i++)
        block(&s);
    CHECK(inst_vals(x, &ver)[pr] == 130 && ver != ver0, "preset 130 is 130, the values it changed are read again");
    CHECK(inst_vals(x, &ver)[lv] == (int)lrint(130.0 / 200.0 * 127), "its level is the preset's now (%d)", inst_vals(x, &ver)[lv]);
    inst_set(x, lv, 64), inst_set(x, tn, 64);
    for (i = 0; i < 8; i++)
        block(&s);
    /* a lock: the audio changes, the knob's own value and the saved sound do not; a free brings the exact sound back */
    t = sound(&s);
    a = peak(&s, 30), c = crossings(&s, 40);
    inst_lock(x, lv, 10, 0);
    block(&s);
    b = peak(&s, 30);
    CHECK(b > 0 && b < a / 3, "a lock on its level is heard (%d, %d)", b, a);
    CHECK(inst_vals(x, &ver)[lv] == 64 && inst_locked(x) == 1, "the knob's own value is not the lock's");
    t2 = sound(&s);
    CHECK(t && t2 && !strcmp(t, t2), "the sound saved while the lock sounds is the knob's own: %s", t2 ? t2 : "none");
    free(t2);
    CHECK(peak(&s, 30) == b, "and the lock still sounds after that");
    inst_free(x, lv, 0);
    block(&s);
    CHECK(peak(&s, 30) == a && inst_locked(x) == 0, "freed: exactly as loud as before");
    t2 = sound(&s);
    CHECK(t && t2 && !strcmp(t, t2), "freed: the very same sound");
    free(t2);
    inst_lock(x, wv, 3, 0);
    block(&s);
    i = crossings(&s, 40);
    inst_free(x, wv, 0);
    block(&s);
    j = crossings(&s, 40);
    CHECK(abs(i - 2 * c) <= 3 && abs(j - c) <= 2, "a lock on a word: an octave up, and back (%d, %d, then %d)", c, i, j);
    /* the knob turned while its lock sounds: the lock stays, the free is the new value */
    inst_lock(x, lv, 10, 0), block(&s);
    inst_set(x, lv, 127), block(&s);
    i = peak(&s, 30);
    inst_free(x, lv, 0), block(&s);
    CHECK(i == b && peak(&s, 30) > a * 3 / 2, "turned under its lock: the lock stays, then the new value (%d %d)", i, b);
    inst_set(x, lv, 64), block(&s);
    /* no locks: one that changes others, one that is slow; a lock past its parameters is nothing */
    inst_lock(x, pr, 5, 0), inst_lock(x, par(m, "slowp"), 5, 0), inst_lock(x, 99, 5, 0), inst_lock(x, -1, 5, 0);
    block(&s);
    CHECK(inst_locked(x) == 0 && peak(&s, 30) == a, "the ones without locks are not locked");
    /* in a block by frame: the lock before its note, the free after the note's end, whatever order they came in */
    on(x, 69, 0), block(&s);
    inst_free(x, lv, 100);
    inst_lock(x, lv, 10, 20);
    block(&s);
    CHECK(inst_locked(x) == 0, "lock at 20, free at 100, queued the other way round: free is last");
    /* a free that comes back to a value a project restored exactly, not a knob's step */
    free(t);
    slot_stop(&s);
    inst_close(x, NULL);
    {
        static const char T[] = "{\"level\":0.43217,\"tone\":0.12345,\"wave\":1,\"preset\":7,\"slowp\":3}";
        uint8_t *img = malloc(INST_HDR + sizeof T + 1);
        const uint32_t n = inst_img_make(img, "sw-testsine", INST_K_STATE, T, (uint32_t)strlen(T));
        x = open_("sw-testsine", img, n, &bad, err);
        CHECK(x && !bad, "a stored sound restored: %s", err);
        if (x) {
            slot_start(&s, x);
            block(&s);
            t = sound(&s);
            inst_lock(x, lv, 3, 0), inst_lock(x, tn, 3, 0), block(&s);
            inst_free(x, lv, 0), inst_free(x, tn, 0), block(&s);
            t2 = sound(&s);
            CHECK(t && t2 && !strcmp(t, T) && !strcmp(t2, T), "locked and freed: to the last digit (%s)", t2 ? t2 : "none");
            CHECK(inst_vals(x, &ver)[lv] == 55 && inst_vals(x, &ver)[wv] == 1 && inst_vals(x, &ver)[pr] == 7, "its knobs show it");
            free(t), free(t2);
            slot_stop(&s);
            inst_close(x, NULL);
        }
        free(img);
    }
}

/* ================================================================ the sound on disk */
static void saved(void)
{
    static const char T[] = "{\"level\":0.25000,\"tone\":0.00000,\"wave\":2,\"preset\":0,\"slowp\":0}";
    static const char BAD[] = "{\"level\":0.25000,\"bad\":1}";
    char err[300], why[160], *t = NULL;
    uint8_t img[1024], c[1024], *out = NULL, fw[4096];
    uint32_t n, i;
    int kind = 0, bad, refused = 0;
    inst_t *x;
    long k;
    n = inst_img_make(img, "sw-testsine", INST_K_STATE, T, (uint32_t)strlen(T));
    CHECK(inst_img_is(img, n) && (t = inst_img_text(img, n, "sw-testsine", &kind, why, sizeof why)) && !strcmp(t, T) &&
          kind == INST_K_STATE, "an image made and read back");
    free(t);
    t = inst_img_text(img, n, "sw-testpars", &kind, why, sizeof why);
    CHECK(!t && strstr(why, "another"), "another instrument's is refused: %s", why);
    memset(fw, 0xFF, sizeof fw);
    CHECK(!inst_img_is(fw, sizeof fw) && !inst_img_text(fw, sizeof fw, "sw-testsine", &kind, why, sizeof why),
          "a firmware's image is refused: %s", why);
    for (i = 0; i < n; i++) {   /* one byte changed anywhere, or cut anywhere: never read */
        memcpy(c, img, n);
        c[i] ^= 0x20;
        t = inst_img_text(c, n, "sw-testsine", &kind, why, sizeof why);
        refused += !t;
        free(t);
        {   /* (the exact bytes, so a sanitizer sees a read past them) */
            uint8_t *cut = malloc(i ? i : 1);
            memcpy(cut, img, i);
            t = inst_img_text(cut, i, "sw-testsine", &kind, why, sizeof why);
            refused += !t;
            free(t), free(cut);
        }
    }
    CHECK(refused == (int)n * 2, "any byte changed, any length cut: refused (%d of %d)", refused, (int)n * 2);
    for (i = 0; i < 3; i++) {
        const uint8_t *b = i == 0 ? fw : i == 1 ? img : NULL;
        bad = 0;
        x = i < 2 ? open_(i ? "sw-testpars" : "sw-testsine", b, i ? n : sizeof fw, &bad, err) : NULL;
        if (i < 2)
            CHECK(!x && bad == 1, "opened with %s: refused, its file to be kept: %s", i ? "another one's" : "a firmware's", err);
    }
    /* a sound the module does not take: what it says then is no proof (the coordinator's decision 4: it was refused
     * before): it plays, and its file is to be kept; its own error is proof: refused; the control is taken */
    n = inst_img_make(img, "sw-testsine", INST_K_STATE, BAD, (uint32_t)strlen(BAD));
    bad = 0;
    x = open_("sw-testsine", img, n, &bad, err);
    CHECK(x && bad == INST_UNSURE, "a sound it does not say it took: it plays, the stored one to be kept (%d %s)", bad, err);
    inst_close(x, NULL);
    {
        static const char E[] = "{\"broken\":1}";
        n = inst_img_make(img, "sw-testsine", INST_K_STATE, E, (uint32_t)strlen(E));
        x = open_("sw-testsine", img, n, &bad, err);
        CHECK(!x && bad == INST_BAD && strstr(err, "no such wave"), "its own error after its stored sound: refused, never written over: %s", err);
    }
    {   /* the same sound written another way: taken, and not known: it plays with it */
        static const char W[] = "{\"level\":0.25,\"tone\":0,\"wave\":2,\"preset\":0,\"slowp\":0}";
        uint32_t ver;
        n = inst_img_make(img, "sw-testsine", INST_K_STATE, W, (uint32_t)strlen(W));
        x = open_("sw-testsine", img, n, &bad, err);
        CHECK(x && bad == INST_UNSURE && inst_vals(x, &ver)[par(mod("sw-testsine"), "wave")] == 2,
              "one it writes another way: it plays with it, the stored one to be kept (%d)", bad);
        inst_close(x, NULL);
    }
    n = inst_img_make(img, "sw-testsine", INST_K_STATE, T, (uint32_t)strlen(T));
    x = open_("sw-testsine", img, n, &bad, err);
    CHECK(x && !bad, "the control: one it takes and says again: nothing to keep (%d)", bad);
    /* closed with a lock held and a knob's turn still queued: the last save has the turn, not the lock */
    if (x) {
        int16_t blk[2 * INST_BLOCK];
        inst_mod_t *m = mod("sw-testsine");
        inst_render(x, blk);                             /* (serial mode: the engine's thread renders) */
        inst_lock(x, par(m, "tone"), 127, 0);
        on(x, 60, 100);
        inst_render(x, blk);
        inst_set(x, par(m, "level"), 127);
        k = inst_close(x, &out);
        t = k > 0 ? inst_img_text(out, (size_t)k, "sw-testsine", &kind, why, sizeof why) : NULL;
        CHECK(t && strstr(t, "\"level\":1.00000") && strstr(t, "\"tone\":0.00000") && strstr(t, "\"wave\":2"),
              "closed: the last turn saved, not the lock: %s", t ? t : "none");
        free(t);
        x = open_("sw-testsine", out, (size_t)k, &bad, err);
        CHECK(x != NULL, "and it opens again with it");
        inst_close(x, NULL);
        free(out);
    }
    /* parameters in place of a state, past 127; a line for a key it does not have is not set */
    x = open_("sw-testpars", NULL, 0, &bad, err);
    if (x) {
        static const char PT[] = "v0=7\nv1=900\nstate=x\nv9=5\nv2=\nbroken\n";
        int16_t blk[2 * INST_BLOCK];
        uint32_t ver;
        inst_set(x, 1, 777), inst_set(x, 0, 5);
        inst_render(x, blk);
        k = inst_close(x, &out);
        t = k > 0 ? inst_img_text(out, (size_t)k, "sw-testpars", &kind, why, sizeof why) : NULL;
        CHECK(t && kind == INST_K_PARAMS && strstr(t, "v1=777\n") && strstr(t, "v0=5\n"), "its parameters saved: %s", t ? t : "none");
        free(t), free(out);
        n = inst_img_make(img, "sw-testpars", INST_K_PARAMS, PT, (uint32_t)strlen(PT));
        x = open_("sw-testpars", img, n, &bad, err);
        CHECK(x && inst_vals(x, &ver)[1] == 900 && inst_vals(x, &ver)[0] == 7, "and set again");
        inst_close(x, NULL);
    }
}

/* ================================================================ a slow parameter on its worker */
static void slow(void)
{
    char err[300], *t;
    int bad, i, p, big, down = 0, up = 0, quiet = 0, others = 0, last;
    uint64_t t0, worst = 0;
    inst_stats_t st;
    inst_t *x = must(open_("sw-testsine", NULL, 0, &bad, err), err), *y = must(open_("sw-testbare", NULL, 0, &bad, err), err);
    inst_mod_t *m = mod("sw-testsine");
    slot_t s, o;
    p = par(m, "slowp");
    slot_start(&s, x), slot_start(&o, y);
    on(x, 69, 100), on(x, 72, 100), on(y, 60, 100);
    big = peak(&s, 40);
    last = s.blk[2 * INST_BLOCK - 2];
    inst_set(x, p, 1);
    for (i = 0; i < 60; i++) {                           /* ~175 ms of blocks in time, both slots */
        int j, step = 0, pk = 0;
        t0 = ns();
        slot_go(&s, 0), slot_go(&o, 0);
        slot_wait(&s), slot_wait(&o);
        if (ns() - t0 > worst)
            worst = ns() - t0;
        for (j = 0; j < INST_BLOCK; j++) {
            const int v = s.blk[2 * j];
            if (abs(v - last) > step)
                step = abs(v - last);
            last = v;
            pk = abs(v) > pk ? abs(v) : pk;
            others = abs(o.blk[2 * j]) > others ? abs(o.blk[2 * j]) : others;
        }
        if (step > big / 4)
            down++;                                      /* (a click: far past what the sine itself moves in a frame) */
        quiet += pk == 0;
        if (i == 2) {                                    /* while the worker has it (60 ms; well inside): one let go, a new one, a lock and its
                                                          * free, the same knob three times, another knob */
            CHECK(inst_busy(x), "the worker has it");
            on(x, 72, 0), on(x, 50, 100);
            inst_lock(x, par(m, "tone"), 127, 0), inst_free(x, par(m, "tone"), 5);
            inst_set(x, p, 2), inst_set(x, p, 3), inst_set(x, p, 4);
            inst_set(x, par(m, "wave"), 1);
            t = sound(&s);
            CHECK(!t && s.img_n == 0, "its sound meanwhile: not now (never read beside the worker)");
            free(t);
        }
        nap(3);
    }
    for (i = 0; i < 100 && inst_busy(x); i++)
        block(&s), nap(3);
    for (i = 0; i < 4; i++)
        block(&s);
    inst_stats(x, &st);
    CHECK(quiet > 15 && worst < 40000000u, "silent %d blocks, no block waited for it (the longest %d us)", quiet, (int)(worst / 1000u));
    CHECK(down == 0 && up == 0, "faded, not clicked (%d clicks)", down);
    CHECK(others > 1000, "the other slot played on");
    CHECK(inst_held(x) == 1 && st.dropped == 1, "the note let go meanwhile is gone, the new one dropped, the held one kept (%d, %u)",
          inst_held(x), st.dropped);
    CHECK(st.slow_sets == 2, "three turns meanwhile: one set more, the latest (%u)", st.slow_sets);
    CHECK(inst_locked(x) == 0, "the lock freed meanwhile does not hold");
    t = sound(&s);
    CHECK(t && strstr(t, "\"slowp\":4") && strstr(t, "\"wave\":1") && strstr(t, "\"tone\":0.00000"), "its sound has them: %s", t ? t : "none");
    free(t);
    CHECK(peak(&s, 20) > 1000, "and it sounds again");
    on(x, 69, 0), block(&s);
    CHECK(peak(&s, 8) == 0, "nothing stuck");
    /* more messages than it can keep: every note let go, the pedal too */
    on(x, 69, 100), on(x, 70, 100), block(&s);
    inst_set(x, p, 5), block(&s), block(&s);
    CHECK(inst_busy(x), "the worker has it again");
    for (i = 0; i < 400; i++) {
        const uint8_t bend[3] = { 0xE0, 0, (uint8_t)(i & 127) };
        inst_midi(x, bend, 3, 0);
        if (i % 100 == 99)
            block(&s);
    }
    on(x, 69, 0);                                        /* (this one does not fit any more) */
    for (i = 0; i < 100 && inst_busy(x); i++)
        block(&s), nap(3);
    block(&s);
    CHECK(inst_held(x) == 0 && peak(&s, 8) == 0, "too many messages to keep: every note let go");
    /* a flood into one block: a message lost is every note let go, a lock's free is never lost */
    on(x, 69, 100), inst_lock(x, par(m, "level"), 100, 0), block(&s);
    for (i = 0; i < 3000; i++) {
        const uint8_t bend[3] = { 0xE0, 0, (uint8_t)(i & 127) };
        inst_midi(x, bend, 3, (uint32_t)(i & 127));
    }
    on(x, 69, 0);
    inst_free(x, par(m, "level"), 127);
    block(&s);
    CHECK(inst_held(x) == 0 && inst_locked(x) == 0 && peak(&s, 8) == 0, "a flood in one block: no note stuck, no lock stuck");
    /* closed while the worker has it: it finishes first, the sound has the set */
    inst_set(x, p, 9), block(&s), block(&s);
    CHECK(inst_busy(x), "closed while the worker has it");
    slot_stop(&s), slot_stop(&o);
    {
        uint8_t *img = NULL;
        char why[160];
        int kind;
        const long n = inst_close(x, &img);
        t = n > 0 ? inst_img_text(img, (size_t)n, "sw-testsine", &kind, why, sizeof why) : NULL;
        CHECK(t && strstr(t, "\"slowp\":9"), "its last sound has the slow set: %s", t ? t : "none");
        free(t), free(img);
    }
    inst_close(y, NULL);
    /* one the probe did not find slow: after its first slow call it is the worker's too */
    x = open_("sw-testsine", NULL, 0, &bad, err);
    __atomic_store_n(&m->slow[p], 0, __ATOMIC_RELAXED);
    slot_start(&s, x);
    inst_set(x, p, 1), block(&s);
    inst_stats(x, &st);
    CHECK(st.worst_set_us > 50000 && st.slow_sets == 0 && m->slow[p], "its first slow call marks it (%u us)", st.worst_set_us);
    t0 = ns();
    inst_set(x, p, 2), block(&s), block(&s);
    CHECK(ns() - t0 < 30000000u && inst_busy(x), "the next one is the worker's");
    for (i = 0; i < 100 && inst_busy(x); i++)
        block(&s), nap(3);
    slot_stop(&s);
    inst_close(x, NULL);
}

/* ================================================================ two of one module, opened and closed while one plays */
static void *opener(void *arg)
{
    char err[300];
    int i, bad;
    for (i = 0; i < 12; i++) {
        inst_t *z = inst_open(arg, NULL, 0, 0, &bad, err, sizeof err);
        uint8_t *img = NULL;
        if (!z)
            return (void *)1;
        inst_close(z, &img);
        free(img);
    }
    return NULL;
}
static void pairs(void)
{
    char err[300];
    int bad, i, pa = 0, pb = 0;
    void *r = NULL;
    pthread_t th;
    inst_mod_t *m = mod("sw-testsine");
    inst_t *a = must(open_("sw-testsine", NULL, 0, &bad, err), err), *b = must(open_("sw-testsine", NULL, 0, &bad, err), err);
    {
        slot_t s, o;
        unsigned seed = 1;
        uint8_t *img = NULL;
        long n;
        char why[160], *t;
        int kind;
        slot_start(&s, a), slot_start(&o, b);
        on(a, 60, 100), on(b, 72, 100);
        inst_set(b, par(m, "level"), 127);
        if (pthread_create(&th, NULL, opener, m) != 0)
            abort();
        for (i = 0; i < 1500; i++) {
            int j;
            if (rand_r(&seed) % 5 == 0)
                inst_lock(a, par(m, "tone"), rand_r(&seed) % 128, (uint32_t)(rand_r(&seed) % 128));
            if (rand_r(&seed) % 5 == 0)
                inst_free(a, par(m, "tone"), (uint32_t)(rand_r(&seed) % 128));
            if (rand_r(&seed) % 40 == 0)
                inst_set(a, par(m, "slowp"), rand_r(&seed) % 10);
            if (rand_r(&seed) % 3 == 0)
                on(b, 40 + rand_r(&seed) % 40, rand_r(&seed) % 2 ? 90 : 0);
            slot_go(&s, 0), slot_go(&o, 0);
            slot_wait(&s), slot_wait(&o);
            for (j = 0; j < 2 * INST_BLOCK; j++) {
                pa = abs(s.blk[j]) > pa ? abs(s.blk[j]) : pa;
                pb = abs(o.blk[j]) > pb ? abs(o.blk[j]) : pb;
            }
            if (i % 50 == 0) {
                t = sound(&s);
                free(t);
            }
        }
        pthread_join(th, &r);
        CHECK(!r && pa > 1000 && pb > 1000, "two of one module on two threads, a third opened and closed 12 times beside them");
        inst_free(a, par(m, "tone"), 0), inst_all_off(a), inst_all_off(b);
        for (i = 0; i < 200 && (i < 3 || inst_busy(a)); i++) {
            slot_go(&s, 0), slot_go(&o, 0);
            slot_wait(&s), slot_wait(&o);
            nap(2);
        }
        CHECK(!inst_held(a) && !inst_held(b) && !inst_locked(a) && peak(&s, 4) == 0 && peak(&o, 4) == 0, "nothing left on");
        slot_stop(&s), slot_stop(&o);
        n = inst_close(a, &img);
        t = n > 0 ? inst_img_text(img, (size_t)n, "sw-testsine", &kind, why, sizeof why) : NULL;
        CHECK(t && strstr(t, "\"level\":0.50000"), "each kept its own sound (a): %s", t ? t : "none");
        free(t), free(img), img = NULL;
        n = inst_close(b, &img);
        t = n > 0 ? inst_img_text(img, (size_t)n, "sw-testsine", &kind, why, sizeof why) : NULL;
        CHECK(t && strstr(t, "\"level\":1.00000"), "each kept its own sound (b): %s", t ? t : "none");
        free(t), free(img);
    }
    inst_log_flush();
}
/* the two never rendered at once (the module counts it): asked through an instance of our own */
static void races(void)
{
    typedef int (*get_fn)(void *, const char *, char *, int);
    inst_mod_t *m = mod("sw-testsine");
    struct { uint32_t v; void *(*create)(const char *, const char *); void (*destroy)(void *); void *midi, *set; get_fn get; } *api = m->api;
    char b[32] = "";
    void *p = api->create(m->fx.dir, NULL);
    api->get(p, "races", b, sizeof b);
    api->destroy(p);
    CHECK(!strcmp(b, "0"), "two instances of one module never rendered at the same time (%s times)", b);
}

/* ================================================================ the probe: choosers, every way a child can end */
static void choosers(void)
{
    static const char *const YES[] = { "cutoff", "engine" }, *const NO[] = { "PROGRAM", "userBank2", "soundFontIdx", "chrome",
                                                                             "howmany", "vari", "which", "pick", "n_which",
                                                                             "all_decay", "copy_a_b", "ui_page", "cv_init", "rndpan", "btn", "flavor" };
    char err[300];
    int bad, i, k, fooled = 0, refused = 0, n = 0;
    inst_t *x = open_("sw-testfool", NULL, 0, &bad, err);
    inst_mod_t *m = mod("sw-testfool");
    CHECK(x != NULL, "the module that fools the probe opens: %s", err);
    for (i = 0; i < 2; i++) {
        k = par(m, YES[i]);
        CHECK(k >= 0 && m->lock_ok[k] && !m->core.params[k].nolock, "the control: %s is honest, and may be locked", YES[i]);
    }
    for (i = 0; i < (int)(sizeof NO / sizeof NO[0]); i++) {
        if ((k = par(m, NO[i])) < 0) {
            printf("        %s is no parameter\n", NO[i]);
            continue;
        }
        n++;
        fooled += m->back_ok[k];
        refused += !m->lock_ok[k] && m->core.params[k].nolock;
        if (m->lock_ok[k])
            printf("        %s may be locked\n", NO[i]);
    }
    /* (n_which is the one it does not pass any more: it takes no value) */
    CHECK(n == 16 && fooled == 15, "the probe alone passes every chooser and button but one (%d of %d)", fooled, n);
    CHECK(refused == 16, "none of them may be locked (%d of %d)", refused, n);
    if (x) {
        slot_t s;
        slot_start(&s, x);
        inst_lock(x, par(m, "cutoff"), 5, 0), inst_lock(x, par(m, "which"), 5, 0), inst_lock(x, par(m, "PROGRAM"), 5, 0);
        block(&s);
        CHECK(inst_locked(x) == 1, "a lock asked for on one is nothing, the control's is there (%d)", inst_locked(x));
        slot_stop(&s), inst_close(x, NULL);
    }
}
/* the last played pad's values, its pad's picker and a button, in a state that shows none of them (testpads), and what
 * a lock on one of them would do */
static void pads(void)
{
    char err[300];
    int bad, k, ok = 1;
    inst_t *x = open_("sw-testpads", NULL, 0, &bad, err);
    inst_mod_t *m = mod("sw-testpads");
    static const char *const NO[6] = { "level", "shade", "lane", "zap", "grade", "wear" };
    CHECK(x && m->lock_ok[par(m, "master")] && m->lock_ok[par(m, "dense")], "the control: a pad machine's honest master may be locked %s", err);
    for (k = 0; k < 6; k++) {
        ok &= !m->lock_ok[par(m, NO[k])] && !inst_chooser(&m->fx.p[par(m, NO[k])]);
        if (m->lock_ok[par(m, NO[k])])
            printf("        %s may be locked\n", NO[k]);
    }
    CHECK(ok, "the last played pad's values, the pad's picker, a button, one that holds another to a limit only at its default, one only its state shows: none may be locked, by the probe alone (not their names)");
    if (x)
        inst_close(x, NULL);
}
/* a state that does not bring its volume back (testlossy), and an error the module always has */
static void lossy(void)
{
    char err[300], why[160], *t = NULL;
    int bad, kind = 0;
    uint32_t ver;
    uint8_t *img = NULL, old[200];
    int16_t blk[2 * INST_BLOCK];
    long n;
    static const char *const OTHER[3] = { "sw-testpads", "sw-testpoly", "sw-testsine" };
    inst_t *x;
    inst_mod_t *m = mod("sw-testlossy");
    for (kind = 0; kind < 3; kind++)                     /* (probed: only then does it say anything) */
        inst_close(must(open_(OTHER[kind], NULL, 0, &bad, err), err), NULL);
    x = must(open_("sw-testlossy", NULL, 0, &bad, err), err);
    /* (testpads' state has only its master: its dense, which may be locked, is lost too) */
    CHECK(mod("sw-testpoly")->probed == 1 && mod("sw-testsine")->probed == 1 && m->lossy && mod("sw-testpads")->lossy && !mod("sw-testpoly")->lossy && !mod("sw-testsine")->lossy,
          "a state that loses a value is found; others' do not");
    inst_set(x, par(m, "volume"), 56), inst_set(x, par(m, "tone"), 33);
    inst_render(x, blk);
    n = inst_close(x, &img);
    t = n > 0 ? inst_img_text(img, (size_t)n, "sw-testlossy", &kind, why, sizeof why) : NULL;
    CHECK(t && kind == INST_K_BOTH && strstr(t, "volume 56 tone 33") && strstr(t, "volume=56\n"), "its sound has both: %s", t ? t : "none");
    free(t);
    x = open_("sw-testlossy", img, (size_t)n, &bad, err);
    CHECK(x && bad == 0 && inst_vals(x, &ver)[par(m, "volume")] == 56 && inst_vals(x, &ver)[par(m, "tone")] == 33,
          "its volume is back, and it is known to be (an error it always has is nothing of it): %d %s", bad, err);
    inst_close(x, NULL);
    {   /* the control: its state alone (a sound saved before this) loses the volume, and that is known */
        static const char S[] = "volume 56 tone 33", T[] = "torn";
        n = inst_img_make(old, "sw-testlossy", INST_K_STATE, S, (uint32_t)strlen(S));
        x = open_("sw-testlossy", old, (size_t)n, &bad, err);
        CHECK(x && bad == INST_UNSURE && inst_vals(x, &ver)[par(m, "volume")] == 80, "its state alone: the volume is lost, the stored one to be kept (%d)", bad);
        inst_close(x, NULL);
        n = inst_img_make(old, "sw-testlossy", INST_K_STATE, T, (uint32_t)strlen(T));
        x = open_("sw-testlossy", old, (size_t)n, &bad, err);
        CHECK(!x && bad == INST_BAD && strstr(err, "torn"), "another error than it always has: refused: %s", err);
    }
    {   /* the length in it must fit the rest */
        static const char W[] = "0000000999\nvolume 1 tone 2", V[] = "00x0000017\nvolume 56 tone 33";
        n = inst_img_make(old, "sw-testlossy", INST_K_BOTH, W, (uint32_t)strlen(W));
        x = open_("sw-testlossy", old, (size_t)n, &bad, err);
        n = inst_img_make(old, "sw-testlossy", INST_K_BOTH, V, (uint32_t)strlen(V));
        CHECK(!x && bad == INST_BAD, "a length that is not its: damaged: %s", err);
        x = open_("sw-testlossy", old, (size_t)n, &bad, err);
        CHECK(!x && bad == INST_BAD, "no length: damaged");
    }
    free(img);
}
static void ends(const char *tmp)                        /* testend under each name: how its process ends there */
{
    static const char *const HOW[] = { "now-segv", "now-abrt", "now-kill", "now-exit3", "now-exit0", "now-hang",
                                       "late-segv", "late-abrt", "late-kill", "late-exit3", "late-exit0", "late-hang",
                                       "drop-segv", "drop-exit0", "drop-hang", "good-one" };
    const int N = (int)(sizeof HOW / sizeof HOW[0]), ms = inst_probe_ms, sw = inst_sweep_ms, gr = inst_grace_ms;
    char c[1200], id[64], err[300], d[512];
    inst_lib_t *t;
    int i, bad;
    snprintf(d, sizeof d, "%s/ends/sound_generators", tmp);
    for (i = 0; i < N; i++) {
        snprintf(c, sizeof c, "mkdir -p %s/%s && cp " MODS "/sound_generators/testend/dsp.so %s/%s/ && "
                 "sed 's/\"testend\"/\"%s\"/' " MODS "/sound_generators/testend/module.json > %s/%s/module.json",
                 d, HOW[i], d, HOW[i], HOW[i], d, HOW[i]);
        if (system(c) != 0)
            printf("  FAIL  %s\n", c), exit(1);
    }
    t = inst_scan((snprintf(c, sizeof c, "%s/ends", tmp), c));
    CHECK(t->n == N, "%d modules that end in their own ways", t->n);
    inst_probe_ms = 2000, inst_sweep_ms = 1500, inst_grace_ms = 1500;
    for (i = 0; i < N; i++) {
        inst_mod_t *m;
        inst_t *x;
        snprintf(id, sizeof id, "sw-%s", HOW[i]);
        err[0] = 0;
        m = inst_find(t, id);
        x = inst_open(m, NULL, 0, 0, &bad, err, sizeof err);
        if (i < N - 1)
            CHECK(!x && m->probed == -1 && err[0] && !m->dl, "%s: refused, never loaded here: %s", HOW[i], err);
        else
            CHECK(x && m->probed == 1, "the control: the same module, a good one, opens %s", err);
        if (x)
            inst_close(x, NULL);
    }
    inst_probe_ms = ms, inst_sweep_ms = sw, inst_grace_ms = gr;
    inst_lib_free(t);
}
static int replaced(const char *self)                    /* (this program's own file is gone: an update replaced it) */
{
    char err[300], exe[600];
    int bad;
    ssize_t n;
    inst_t *x;
    L = inst_scan(MODS);
    if (unlink(self) != 0)
        return 3;
    n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    exe[n > 0 ? n : 0] = 0;
    x = open_("sw-testsine", NULL, 0, &bad, err);
    printf("%s: %s\n", exe, x ? "opened" : err);
    if (x)
        inst_close(x, NULL);
    return x ? 0 : 4;
}

/* ================================================================ the order of what is queued, and every note let go */
/* ================================================================ notes over a change of pitch (testshift: its source) */
static void shifted(void)
{
    static const char *const NO[] = { "octave_transpose", "slow_transpose", "hold", "rhythm_3" }, *const YES[] = { "tone", "threshold" };
    static const char *const MOVE[] = { "octave_transpose", "slow_transpose" };
    char err[300], why[160], *t;
    int (*P_said)(void);
    void *dl;
    int bad, i, k, c, kind = 0, said[2];
    uint32_t ver;
    uint8_t *img = NULL;
    long n;
    slot_t s;
    inst_t *x = must(open_("sw-testshift", NULL, 0, &bad, err), err);
    inst_mod_t *m = mod("sw-testshift");
    dl = dlopen(m->fx.so, RTLD_NOW | RTLD_NOLOAD);
    if (!dl || (*(void **)&P_said = dlsym(dl, "testshift_midi"), !P_said))
        printf("  FAIL  testshift's own answers\n"), exit(1);
    for (i = 0; i < 4; i++) {
        k = par(m, NO[i]);
        CHECK(!m->lock_ok[k] && m->core.params[k].nolock && m->back_ok[k], "%s passes the probe and still may not be locked", NO[i]);
    }
    for (i = 0; i < 2; i++)
        CHECK(m->lock_ok[par(m, YES[i])], "the control: %s may be locked", YES[i]);
    slot_start(&s, x);
    on(x, 60, 100);
    CHECK(peak(&s, 3) > 1000, "the control: its note sounds");
    inst_set(x, par(m, "tone"), 50);
    CHECK(peak(&s, 3) > 1000 && inst_held(x) == 1, "the control: another knob leaves a held note alone");
    on(x, 60, 0);
    peak(&s, 2);
    CHECK(peak(&s, 3) == 0, "the control: its note-off ends it");
    for (i = 0; i < 2; i++)                              /* (each of the two, quick and slow; back again too) */
        for (c = 0; c < 4; c++) {
            k = par(m, MOVE[i]);
            on(x, 60, 100), on(x, 67, 100);
            if (c < 2)
                block(&s);
            inst_set(x, k, i ? c & 1 ? 0 : 2 : c & 1 ? 3 : 5);   /* (c 2, 3: in the notes' own block) */
            if (c == 1)
                on(x, 72, 100);                          /* (after the knob, before a slow one is set) */
            block(&s);
            for (n = 0; n < 200 && inst_busy(x); n++)
                nap(1), block(&s);
            on(x, 60, 0), on(x, 67, 0), on(x, 72, 0);
            peak(&s, 3);
            CHECK(peak(&s, 5) == 0 && inst_held(x) == 0, "%s moved under notes (%d): none stays on", MOVE[i], c);
            on(x, 50, 100);
            CHECK(peak(&s, 3) > 1000, ".. and the next note sounds");
            on(x, 50, 0), peak(&s, 3);
        }
    said[0] = P_said();                                  /* (nothing held: not a word to it) */
    inst_set(x, par(m, "octave_transpose"), 6), peak(&s, 2);
    said[1] = P_said();
    CHECK(said[0] > 0 && said[0] == said[1], "no note held: the knob sends it no note-offs (%d, %d)", said[0], said[1]);
    slot_stop(&s);
    /* its octave may not be locked, and is still saved (its state has it not) */
    n = inst_close(x, &img);
    t = n > 0 ? inst_img_text(img, (size_t)n, "sw-testshift", &kind, why, sizeof why) : NULL;
    CHECK(t && m->lossy && kind == INST_K_BOTH && strstr(t, "octave_transpose=3\n"), "a value that may not be locked is saved beside the state: %s", t ? t : "none");
    free(t);
    x = open_("sw-testshift", img, (size_t)n, &bad, err);
    CHECK(x && bad == 0 && inst_vals(x, &ver)[par(m, "octave_transpose")] == 6, ".. and comes back (%d %s)", bad, err);
    inst_close(x, NULL);
    free(img);
}

/* testpoly's truth (its source): a voice a note-on, so one off too few, or one out of order, shows */
static int (*P_last)(void), (*P_voices)(int, int, int), (*P_pedal)(int, int), (*P_val)(int, int);
static inst_t *poly(int *no)
{
    char err[300];
    int bad;
    inst_t *x = must(open_("sw-testpoly", NULL, 0, &bad, err), err);
    void *dl = inst_mod(x)->dl;
    *(void **)&P_last = dlsym(dl, "testpoly_last"), *(void **)&P_voices = dlsym(dl, "testpoly_voices");
    *(void **)&P_pedal = dlsym(dl, "testpoly_pedal"), *(void **)&P_val = dlsym(dl, "testpoly_val");
    if (!P_last || !P_voices || !P_pedal || !P_val)
        printf("  FAIL  testpoly's own answers\n"), exit(1);
    *no = P_last();
    return x;
}
static int voices(int no)
{
    int c, k, n = 0;
    for (c = 0; c < 16; c++)
        for (k = 0; k < 128; k++)
            n += P_voices(no, c, k);
    return n;
}
static void ev3(inst_t *x, int a, int b, int c, uint32_t f)
{
    const uint8_t m[3] = { (uint8_t)a, (uint8_t)b, (uint8_t)c };
    inst_midi(x, m, 3, f);
}
static void order(void)
{
    char err[300];
    int no, bad, i, k, n, p0, p1;
    inst_t *x = poly(&no);
    slot_t s;
    slot_start(&s, x);
    p0 = par(inst_mod(x), "p0"), p1 = par(inst_mod(x), "p1");
    CHECK(inst_mod(x)->lock_ok[p0] && inst_mod(x)->lock_ok[p1], "the poly test's values have locks");
#define CLEAN() (inst_all_off(x), block(&s), inst_all_off(x), block(&s))
#define V(c, n) P_voices(no, c, n)
    ev3(x, 0x90, 60, 100, 0), block(&s);
    CHECK(V(0, 60) == 1 && peak(&s, 1) > 1000, "the control: a note with no note-off still sounds, and is seen");
    CLEAN();
    CHECK(voices(no) == 0, "all off, one note");
    ev3(x, 0x90, 60, 100, 64), inst_all_off(x), block(&s);
    CHECK(voices(no) == 0 && !inst_held(x), "a note-on at frame 64, then all off: silent (%d)", voices(no));
    CLEAN();
    ev3(x, 0x90, 60, 100, 64), inst_all_off(x), ev3(x, 0x90, 62, 100, 5), block(&s);
    CHECK(V(0, 60) == 0 && V(0, 62) == 1 && inst_held(x) == 1, "a note-on after the all off is kept (%d, %d)", V(0, 60), V(0, 62));
    CLEAN();
    ev3(x, 0x90, 60, 100, 64), inst_all_off(x), ev3(x, 0x90, 60, 100, 5), block(&s);
    CHECK(V(0, 60) == 1, ".. the same note too (%d)", V(0, 60));
    CLEAN();
    ev3(x, 0x90, 60, 100, 64), ev3(x, 0x80, 60, 0, 0), block(&s);
    CHECK(voices(no) == 0 && !inst_held(x), "on at 64, its off at 0 after it: silent (%d)", voices(no));
    CLEAN();
    ev3(x, 0x90, 60, 100, 30), ev3(x, 0x80, 60, 0, 30), block(&s);
    i = voices(no);
    CLEAN();
    ev3(x, 0x80, 60, 0, 30), ev3(x, 0x90, 60, 100, 30), block(&s);
    CHECK(i == 0 && voices(no) == 1, "one frame: on, off: silent; off, on: it sounds (%d, %d)", i, voices(no));
    CLEAN();
    ev3(x, 0x90, 60, 100, 0), block(&s);
    ev3(x, 0x80, 60, 0, 64), ev3(x, 0x90, 60, 100, 0), ev3(x, 0x80, 60, 0, 0), ev3(x, 0x90, 60, 100, 1), block(&s);
    CHECK(voices(no) == 1 && inst_held(x) == 1, "off at 64, on, off, on at 0..1: the last on sounds, once (%d)", voices(no));
    CLEAN();
    ev3(x, 0xB0, 64, 127, 64), ev3(x, 0x90, 60, 100, 50), ev3(x, 0x80, 60, 0, 40), block(&s);
    i = V(0, 60), k = P_pedal(no, 0);
    ev3(x, 0x90, 61, 100, 64), ev3(x, 0x80, 61, 0, 10), ev3(x, 0xB0, 64, 0, 0), block(&s);
    CHECK(i == 1 && k && voices(no) == 0 && !P_pedal(no, 0), "the pedal: down before its notes holds them, up after them ends them (%d %d)", i, voices(no));
    CLEAN();
    ev3(x, 0xB0, 64, 127, 0), ev3(x, 0x90, 60, 100, 64), inst_all_off(x), ev3(x, 0xB0, 64, 0, 0), block(&s);
    CHECK(voices(no) == 0 && !P_pedal(no, 0), "on, all off, the pedal up: silent (%d)", voices(no));
    CLEAN();
    ev3(x, 0xB0, 64, 127, 0), ev3(x, 0x90, 60, 100, 64), ev3(x, 0x80, 60, 0, 64), ev3(x, 0xB0, 64, 0, 0), inst_all_off(x), block(&s);
    CHECK(voices(no) == 0, "on, off, the pedal up, all off: silent (%d)", voices(no));
    CLEAN();
    ev3(x, 0x90, 60, 100, 0), ev3(x, 0x90, 60, 100, 0), ev3(x, 0x90, 60, 100, 0), ev3(x, 0x80, 60, 0, 0), block(&s);
    i = voices(no);
    inst_all_off(x), block(&s);
    CHECK(i == 2 && voices(no) == 0, "three ons and one off of one note, then all off: every voice ends (%d, %d)", i, voices(no));
    CLEAN();
    ev3(x, 0x91, 60, 100, 64), ev3(x, 0xB0, 123, 0, 0), ev3(x, 0xB1, 120, 0, 0), block(&s);
    CHECK(voices(no) == 0, "a channel's own CC 120 after its note (%d)", voices(no));
    CLEAN();
    ev3(x, 0x92, 60, 100, 64), ev3(x, 0xB1, 123, 0, 0), ev3(x, 0x80, 60, 0, 0), block(&s);
    CHECK(V(2, 60) == 1, "another channel's all off and note-off leave it on");
    CLEAN();
    /* a full queue: the off is never what is lost */
    ev3(x, 0x90, 60, 100, 0), block(&s);
    for (i = 0; i < 1100; i++)
        inst_set(x, p0, i % 100);
    ev3(x, 0x80, 60, 0, 0), block(&s);
    CHECK(voices(no) == 0, "the queue full of knobs, then a note-off: silent (%d)", voices(no));
    CLEAN();
    ev3(x, 0x90, 60, 100, 0), block(&s);
    for (i = 0; i < 1024; i++)
        ev3(x, 0xE0, 0, i & 127, (uint32_t)(i & 127));
    ev3(x, 0xB0, 123, 0, 0);
    for (i = 0; i < 50; i++)
        ev3(x, 0xE0, 0, i & 127, 127);
    block(&s);
    CHECK(voices(no) == 0 && !inst_held(x), "the queue full of bends, then all off (%d)", voices(no));
    CLEAN();
    ev3(x, 0x90, 60, 100, 0), ev3(x, 0x80, 60, 0, 0);
    for (i = 0; i < 30; i++)
        ev3(x, 0x90, 70 + i, 100, 10);
    for (i = 0; i < 2000; i++)
        inst_set(x, p0, i % 100), inst_lock(x, p1, i % 100, 5);
    inst_free(x, p1, 127);
    block(&s);
    CHECK(voices(no) == 30 && !V(0, 60) && !inst_locked(x) && P_val(no, 0) == 1999 % 100,
          "a flood of knobs and locks takes their own places: no note lost, its off kept, free, the last turn (%d)", voices(no));
    CLEAN();
    for (i = 0; i < 1024; i++)                           /* (a queue of notes only: nothing else to lose) */
        ev3(x, 0x90, i % 128, 100, 10);
    ev3(x, 0x80, 5, 0, 0), inst_lock(x, p1, 50, 0), inst_free(x, p1, 0);
    block(&s);
    CHECK(voices(no) == 0 && !inst_locked(x), "a queue full of notes only: every note let go, no lock left (%d)", voices(no));
    CLEAN();
    inst_lock(x, p1, 50, 0), block(&s);
    k = inst_locked(x);
    for (i = 0; i < 1100; i++)
        inst_set(x, p0, i % 100);
    inst_free(x, p1, 0), block(&s);
    CHECK(k == 1 && inst_locked(x) == 0 && P_val(no, 1) == 0, "the queue full of another knob's turns, then a lock's free: it is free (%d)", inst_locked(x));
    inst_set(x, p0, 0), block(&s);
    for (i = 0; i < 1023; i++)                           /* (full: what is given up is the one applied first) */
        ev3(x, 0xE0, 0, i & 127, 0);
    inst_lock(x, p1, 70, 100), inst_lock(x, p1, 30, 5), block(&s);
    i = P_val(no, 1);
    inst_free(x, p1, 0), block(&s);
    CHECK(i == 70, "a full queue, a lock at 100, then one at 5: the one at 100 sounds (%d)", i);
    /* a lock, a free and a set of one parameter: one frame in the order they came; else by frame */
    inst_lock(x, p0, 10, 9), inst_free(x, p0, 9), block(&s);
    i = P_val(no, 0), k = inst_locked(x);
    inst_free(x, p0, 9), inst_lock(x, p0, 11, 9), block(&s);
    CHECK(i == 0 && k == 0 && P_val(no, 0) == 11 && inst_locked(x) == 1, "one frame: lock, free: free; free, lock: locked (%d, %d)", i, P_val(no, 0));
    inst_free(x, p0, 0), inst_lock(x, p0, 12, 0), inst_set(x, p0, 44), block(&s);
    i = P_val(no, 0);
    inst_free(x, p0, 0), block(&s);
    CHECK(i == 12 && P_val(no, 0) == 44, "one frame: free, lock, set: the lock sounds, free is the set (%d, %d)", i, P_val(no, 0));
    inst_lock(x, p0, 13, 0), block(&s), inst_set(x, p0, 45), inst_free(x, p0, 0), block(&s);
    CHECK(P_val(no, 0) == 45 && !inst_locked(x), "one frame: set, free: the set (%d)", P_val(no, 0));
    inst_lock(x, p0, 20, 90), inst_free(x, p0, INST_AFTER), block(&s);
    i = inst_locked(x);
    inst_lock(x, p0, 20, 90), inst_free(x, p0, INST_AFTER), inst_lock(x, p0, 21, 3), block(&s);
    CHECK(i == 0 && inst_locked(x) == 1 && P_val(no, 0) == 21, "a free after all that is queued: after a lock at 90, before one queued later (%d, %d)", i, P_val(no, 0));
    inst_free(x, p0, 0), block(&s);
    /* a module with one voice a note (the sine): off then on of a held note, whatever the frames, is heard */
    {
        inst_t *y = must(open_("sw-testsine", NULL, 0, &bad, err), err);
        slot_t o;
        slot_start(&o, y);
        on(y, 69, 100), block(&o);
        ev3(y, 0x80, 69, 0, 100), ev3(y, 0x90, 69, 100, 0), block(&o);
        n = peak(&o, 8);
        CHECK(n > 1000, "off at 100, on at 0 after it: the new note is not cut (%d)", n);
        on(y, 69, 0), block(&o);
        CHECK(peak(&o, 8) == 0, ".. and its off ends it");
        slot_stop(&o), inst_close(y, NULL);
    }
    slot_stop(&s);
    inst_close(x, NULL);
}

/* ================================================================ a note at every block across the worker's hand-over */
/* (the first builder's check put its note at block 10, once after the hand-back: note 50 was then a note like any
 * other, which that check never let go, (2, 0) and "stuck". Here: every block; what is dropped, what is accepted; a
 * note never let go must be heard, the rest never) */
static void sweep(void)
{
    static const int LEN[5] = { 0, 1, 2, 5, 12 };        /* (note 40 + k lasts LEN[k] blocks; 0: on and off in one) */
    char err[300];
    int T, bad, dropped = 0, taken = 0, wrong = 0, stuck = 0, unheard = 0, first = -1;
    for (T = 0; T < 40; T++) {
        inst_t *x = must(open_("sw-testsine", NULL, 0, &bad, err), err);
        inst_mod_t *m = mod("sw-testsine");
        const int p = par(m, "slowp");
        inst_stats_t st;
        int i, k, held, d50 = 0, pk;
        slot_t s;
        char *t;
        slot_start(&s, x);
        on(x, 69, 100), on(x, 72, 100);
        peak(&s, 5);
        inst_set(x, p, 1);
        for (i = 0; i < 62; i++) {
            block(&s);
            if (i == T) {
                inst_stats(x, &st);
                d50 = (int)st.dropped;
                on(x, 72, 0), on(x, 50, 100);
                for (k = 0; k < 5; k++)
                    ev3(x, 0x90, 40 + k, 100, 64);
                inst_lock(x, par(m, "tone"), 127, 0), inst_free(x, par(m, "tone"), 5);
                inst_set(x, p, 2), inst_set(x, p, 3), inst_set(x, p, 4);
                inst_set(x, par(m, "wave"), 1);
            }
            for (k = 0; k < 5; k++)
                if (i == T + LEN[k])
                    ev3(x, 0x80, 40 + k, 0, 0);
            nap(3);
        }
        for (i = 0; i < 100 && inst_busy(x); i++)
            block(&s), nap(3);
        for (i = 0; i < 4; i++)
            block(&s);
        inst_stats(x, &st);
        held = inst_held(x);
        d50 = (int)st.dropped - d50;                     /* all six of one block: 6 dropped, or none */
        wrong += !(d50 == 6 && held == 1) && !(d50 == 0 && held == 2);
        if (wrong && first < 0)
            first = T, printf("        block %d: %d dropped, %d held\n", T, d50, held);
        dropped += d50 == 6, taken += d50 == 0;
        on(x, 69, 0), block(&s);
        pk = peak(&s, 8);
        unheard += d50 == 0 ? pk < 1000 : 0;             /* (the control: note 50 was never let go) */
        stuck += d50 ? pk != 0 : 0;
        on(x, 50, 0), block(&s);
        stuck += peak(&s, 8) != 0 || inst_held(x) != 0 || inst_locked(x) != 0;
        t = sound(&s);
        wrong += !t || !strstr(t, "\"slowp\":4") || !strstr(t, "\"wave\":1") || !strstr(t, "\"tone\":0.00000");
        free(t);
        slot_stop(&s);
        inst_close(x, NULL);
    }
    CHECK(dropped > 2 && taken > 2 && dropped + taken == 40, "the sweep met both sides of the hand-over (%d dropped, %d accepted)", dropped, taken);
    CHECK(wrong == 0, "at every block: the new notes dropped together or accepted together, the rest as it should be (%d wrong)", wrong);
    CHECK(unheard == 0, "the control: wherever note 50 was accepted and never let go, it is still heard (%d not)", unheard);
    CHECK(stuck == 0, "let go, nothing sounds, at any block (%d stuck)", stuck);
}

#ifndef OLD_INST
/* ================================================================ anything, against a simple model */
/* Random messages at random frames, all offs, pedals, knobs, locks, slow sets, floods, turns, pauses: after every block
 * in which the module was entered, what it sounds (testpoly's own truth) and its values are the model's, which applies
 * everything in the order it was asked (values: by frame, then so). The seeds that found something once are kept */
static const unsigned SEEDS[] = { 1, 2, 3, 1662173076, 1662173077, 1662173078, 3246538240, 3246538241, 3246538242, 1049697311,
                                  1049697312, 1049697313 };   /* (all of them: a full queue gave up a lock or a free
                                  * at a later frame for a new one at an earlier frame) */
typedef struct { int kind, a, b, c; uint32_t f; } rec_t;   /* kind 0 MIDI, 1 set, 2 lock, 3 free, 4 all off */
typedef struct { unsigned short on[16][128], sus[16][128]; unsigned char ped[16]; int base[5], lock[5], lv[5]; } model_t;
static void m_clear(model_t *m, int c)
{
    memset(m->on[c], 0, sizeof m->on[c]), memset(m->sus[c], 0, sizeof m->sus[c]);
    m->ped[c] = 0;
}
static void m_midi(model_t *m, const rec_t *r)
{
    int c = r->a & 15, k;
    if (r->kind == 4)
        for (c = 0; c < 16; c++)
            m_clear(m, c);
    else if ((r->a & 0xF0) == 0x90 && r->c)
        m->on[c][r->b]++;
    else if ((r->a & 0xF0) == 0x90 || (r->a & 0xF0) == 0x80) {
        if (m->on[c][r->b])
            m->on[c][r->b]--, m->sus[c][r->b] += m->ped[c];
    } else if ((r->a & 0xF0) == 0xB0 && (r->b == 123 || r->b == 120))
        m_clear(m, c);
    else if ((r->a & 0xF0) == 0xB0 && r->b == 64) {
        m->ped[c] = r->c >= 64;
        for (k = 0; k < 128 && !m->ped[c]; k++)
            m->sus[c][k] = 0;
    }
}
static void m_val(model_t *m, const rec_t *r)
{
    if (r->kind == 1)
        m->base[r->a] = r->b;
    else if (r->kind == 2)
        m->lock[r->a] = 1, m->lv[r->a] = r->b;
    else if (r->kind == 3)
        m->lock[r->a] = 0;
}
static int by_frame(const void *a, const void *b)
{
    const rec_t *x = a, *y = b;
    return x->f != y->f ? (x->f < y->f ? -1 : 1) : x->c - y->c;   /* (c: its number) */
}
static int stress(unsigned seed, int blocks, int *kept_, int *entered, int *over, int *most)
{
    static rec_t q[4096], v[4096], hold[65536];
    static model_t M;
    int no, i, k, nh = 0, wrong = 0, nk = 0, hold_over = 0, hn = 0;   /* (hn: what is kept, as messages: an all off is 16) */
    unsigned r = seed;
    inst_t *x = poly(&no);
    inst_stats_t st, was;
    slot_t s;
    memset(&M, 0, sizeof M);
    slot_start(&s, x);
    inst_stats(x, &was);
    for (i = 0; i < blocks && !wrong; i++) {
        int n = 0, nv = 0, all = (int)(rand_r(&r) % 8), j, flood = rand_r(&r) % 150 == 0;
        for (j = 0; j < all + (flood ? 1300 : 0); j++) {
            const int w = (int)(rand_r(&r) % 100), ch = (int)(rand_r(&r) % 3);
            rec_t e;
            memset(&e, 0, sizeof e);
            e.f = (uint32_t)(rand_r(&r) % 128);
            if (w < 30)
                e.a = 0x90 | ch, e.b = 60 + (int)(rand_r(&r) % 5), e.c = 100;
            else if (w < 60)
                e.a = (w & 1 ? 0x80 : 0x90) | ch, e.b = 60 + (int)(rand_r(&r) % 5);
            else if (w < 68)
                e.a = 0xB0 | ch, e.b = 64, e.c = rand_r(&r) % 2 ? 127 : 0;
            else if (w < 72)
                e.a = 0xB0 | ch, e.b = rand_r(&r) % 2 ? 123 : 120;
            else if (w < 74)
                e.kind = 4;
            else if (w < 78)
                e.a = 0xE0 | ch, e.c = 64;
            else if (w < 90 || flood)
                e.kind = 1 + (int)(rand_r(&r) % 3), e.a = (int)(rand_r(&r) % 4), e.b = (int)(rand_r(&r) % 100);
            else if (w < 92 && !flood)
                e.kind = 1, e.a = 4, e.b = (int)(rand_r(&r) % 100);
            else
                continue;
            if (e.kind == 0)
                ev3(x, e.a, e.b, e.c, e.f), q[n++] = e;
            else if (e.kind == 4)
                inst_all_off(x), q[n++] = e;
            else {
                if (e.kind == 1)
                    e.f = 0, inst_set(x, e.a, e.b);
                else if (e.kind == 2)
                    inst_lock(x, e.a, e.b, e.f);
                else
                    inst_free(x, e.a, e.f);
                e.c = nv, v[nv++] = e;
            }
        }
        for (j = 0, k = nv; j < n; j++)                  /* (all off is 16 messages in the queue) */
            k += q[j].kind == 4 ? 16 : 1;
        block(&s);
        inst_stats(x, &st);
        qsort(v, (size_t)nv, sizeof v[0], by_frame);
        if (st.kept != was.kept) {                       /* the worker had it: new notes dropped, the rest later */
            nk++;
            for (j = 0; j < n; j++) {
                const int on_ = q[j].kind == 0 && (q[j].a & 0xF0) == 0x90 && q[j].c;
                if (!on_ && nh < 60000)
                    hold[nh++] = q[j], hn += q[j].kind == 4 ? 16 : 1;
            }
            hold_over |= k > 1024 || hn > 256;           /* (inst.c's EVQ, HOLDQ: then every note is let go) */
        } else {
            const int more = (int)(st.over - was.over);
            if (more != hold_over + (k > 1024)) {        /* (as often as it must, and never when it need not) */
                printf("        seed %u, block %d: every note let go %d times, not %d\n", seed, i, more, hold_over + (k > 1024));
                wrong = 1;
            }
            for (j = 0; j < nh; j++)
                m_midi(&M, &hold[j]);
            for (j = 0; hold_over && j < 16; j++)
                m_clear(&M, j);
            nh = hn = hold_over = 0;
            for (j = 0; j < n; j++)
                m_midi(&M, &q[j]);
            for (j = 0; k > 1024 && j < 16; j++)         /* more than the queue holds: every note let go */
                m_clear(&M, j);
            *over += more;
            (*entered)++;
        }
        for (j = 0; j < nv; j++)
            m_val(&M, &v[j]);
        if (st.kept == was.kept && k <= 1024) {
            int c, b = 0, h = 0, tot = 0;
            for (c = 0; c < 16; c++) {
                for (j = 0; j < 128; j++) {
                    const int want = M.on[c][j] + M.sus[c][j];
                    b += P_voices(no, c, j) != want;
                    h += M.on[c][j] > 0;
                    tot += want;
                }
                b += (P_pedal(no, c) != 0) != (M.ped[c] != 0);
            }
            *most = tot > *most ? tot : *most;
            if (b || h != inst_held(x)) {
                printf("        seed %u, block %d: %d notes or pedals differ, held %d, the model %d\n", seed, i, b, inst_held(x), h);
                wrong = 1;
            }
        }
        if (st.kept == was.kept && !inst_busy(x))
            for (k = 0; k < 4 && !wrong; k++)
                if (P_val(no, k) != (M.lock[k] ? M.lv[k] : M.base[k])) {
                    printf("        seed %u, block %d: value %d is %d, the model %d (locked %d)\n", seed, i, k, P_val(no, k),
                           M.lock[k] ? M.lv[k] : M.base[k], M.lock[k]);
                    wrong = 1;
                }
        was = st;
        if (rand_r(&r) % 30 == 0) {                      /* a save: it changes nothing (what it drained is none) */
            slot_go(&s, 1), slot_wait(&s);
            inst_stats(x, &was);
        }
        if (rand_r(&r) % 10 == 0)
            usleep(rand_r(&r) % 4000);
    }
    inst_all_off(x);
    for (i = 0; i < 4000 && (i < 4 || inst_busy(x)); i++)
        block(&s), usleep(500);
    if (voices(no) || inst_held(x)) {
        printf("        seed %u: %d voices left after the last all off (%d held)\n", seed, voices(no), inst_held(x));
        wrong = 1;
    }
    *kept_ += nk;
    slot_stop(&s);
    inst_close(x, NULL);
    return wrong;
}
static void stresses(void)
{
    const char *e = getenv("INST_SEED");
    unsigned seed = e ? (unsigned)strtoul(e, NULL, 10) : (unsigned)ns();
    int i, wrong = 0, kept = 0, entered = 0, over = 0, most = 0;
    for (i = 0; !e && i < (int)(sizeof SEEDS / sizeof SEEDS[0]); i++)
        wrong += stress(SEEDS[i], 1500, &kept, &entered, &over, &most);
    for (i = 0; i < (e ? 1 : 3); i++) {
        printf("        seed %u (INST_SEED=%u runs it again)\n", seed + (unsigned)i, seed + (unsigned)i);
        wrong += stress(seed + (unsigned)i, 1500, &kept, &entered, &over, &most);
    }
    CHECK(wrong == 0, "random play against the model: %d runs differ", wrong);
    CHECK(e || (kept > 50 && entered > 1000 && over > 0 && most > 3),
          ".. which met the worker (%d blocks), entered it (%d), overflowed (%d), held up to %d voices", kept, entered, over, most);
}
#endif

/* (the checks of the protections taken out, one at a time, run only their own parts: INST_ONLY="order,slow". The suite
 * never sets it) */
#define RUN(n) if (!only || strstr(only, n))
int main(int argc, char **argv)
{
    const char *only = getenv("INST_ONLY");
    char tmp[] = "/tmp/insttestXXXXXX";
    if (argc == 4 && !strcmp(argv[1], "--inst-probe"))   /* (inst.c's probe runs this program) */
        return inst_probe_main(argv[2], argv[3]);
    if (argc == 3 && !strcmp(argv[1], "--replaced"))
        return replaced(argv[2]);
    if (!mkdtemp(tmp))
        return 2;
    printf("inst_test%s%s\n", only ? ", only: " : "", only ? only : "");
    counter();
    scan(tmp);
    RUN("refusals") refusals();
    RUN("choosers") choosers();
    RUN("pads") pads();
    RUN("ends") ends(tmp);
#ifdef __linux__
    RUN("ends") {
        char c[1400];
        /* (copied from the process: its path may already say " (deleted)", right after it was linked on a shared
         * folder, which is the very case) */
        snprintf(c, sizeof c, "cp /proc/%d/exe %s/gone && %s/gone --replaced %s/gone 2>/dev/null | grep -q 'deleted.*: opened'",
                 (int)getpid(), tmp, tmp, tmp);
        CHECK(system(c) == 0, "a probe still runs when this program's own file was replaced (an update)");
    }
#endif
    RUN("playing") playing();
    RUN("saved") saved();
    RUN("order") order();
    RUN("lossy") lossy();
    RUN("shifted") shifted();
    RUN("slow") slow();
    RUN("sweep") sweep();
#ifndef OLD_INST
    RUN("stress") stresses();
#endif
    RUN("pairs") pairs();
    RUN("races") races();
    inst_log_flush();
    inst_lib_free(L);
    printf("inst_test: %d checks, %d failed\n", g_n, g_fail);
    if (!g_fail)
        printf("ALL INSTRUMENT TESTS PASSED\n");
    return g_fail ? 1 : 0;
}
