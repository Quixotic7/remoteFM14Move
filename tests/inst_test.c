/* SPDX-License-Identifier: MPL-2.0 */
/* src/inst.c on the test instruments (tests/fxmods/sound_generators, built into build/fxmods): the scan, the probe and
 * every refusal, notes, values, step locks, the sound saved and restored (and never mistaken or overwritten), a slow
 * parameter on its worker, floods, two instances on two threads. The audio and the module's own values are compared,
 * each with a control. tests/inst_test.sh runs it plain, with ASan + UBSan and with TSan. The modules' own guard ends
 * the process when an instance is entered twice at once (guard.h). */
#define _GNU_SOURCE
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "inst.h"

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
static int crossings(slot_t *s, int blocks)              /* upward zero crossings of the next blocks (its pitch) */
{
    int n = 0, i, last = 0;
    while (blocks--) {
        block(s);
        for (i = 0; i < INST_BLOCK; i++) {
            const int v = s->blk[2 * i];
            n += last < 0 && v >= 0;
            last = v ? v : last;
        }
    }
    return n;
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
    L = inst_scan("build/fxmods");
    CHECK(L->n == 7, "%d instruments listed", L->n);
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
             "for x in linein fm1-spike good badid dup; do cp build/fxmods/sound_generators/testbare/dsp.so %s/$x/dsp.so; done",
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
    CHECK(!x && !bad && strstr(err, "crashed") && strstr(err, "create"), "a crash is refused, this process lives: %s", err);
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
    /* a sound the module does not take: refused, its file to be kept; the control is taken */
    n = inst_img_make(img, "sw-testsine", INST_K_STATE, BAD, (uint32_t)strlen(BAD));
    bad = 0;
    x = open_("sw-testsine", img, n, &bad, err);
    CHECK(!x && bad == 1 && strstr(err, "did not take"), "a sound it does not take: refused, to be kept: %s", err);
    n = inst_img_make(img, "sw-testsine", INST_K_STATE, T, (uint32_t)strlen(T));
    x = open_("sw-testsine", img, n, &bad, err);
    CHECK(x && !bad, "the control: one it takes");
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

int main(int argc, char **argv)
{
    char tmp[] = "/tmp/insttestXXXXXX";
    if (argc == 4 && !strcmp(argv[1], "--inst-probe"))   /* (inst.c's probe runs this program) */
        return inst_probe_main(argv[2], argv[3]);
    if (!mkdtemp(tmp))
        return 2;
    printf("inst_test\n");
    scan(tmp);
    refusals();
    playing();
    saved();
    slow();
    pairs();
    races();
    inst_log_flush();
    inst_lib_free(L);
    printf("inst_test: %d checks, %d failed\n", g_n, g_fail);
    if (!g_fail)
        printf("ALL INSTRUMENT TESTS PASSED\n");
    return g_fail ? 1 : 0;
}
