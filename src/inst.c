/* SPDX-License-Identifier: MPL-2.0 */
/* Schwung instruments: see inst.h (who may call an instance, and when, is there). */
#define _GNU_SOURCE
#include "inst.h"

#include <ctype.h>
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <semaphore.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif
#include <sys/resource.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "fwrt.h"
#include "host/plugin_api_v1.h"
#include "minijson.h"

extern char **environ;
#define NP FX_MAX_PARAMS
#define VTEXT 64                                         /* a parameter's value as text */
#define PREFIX "sw-"
#define BIT(a, k) ((a)[(k) >> 3] >> ((k) & 7) & 1)

/* never listed: "linein" is the Move's line input, not an instrument (and a v1 module); "fm1-spike" needs a firmware
 * of its own to run */
static const char *const NOT_LISTED[] = { "linein", "fm1-spike" };

static uint64_t now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000u + (uint64_t)ts.tv_nsec;
}
static void ms_sleep(int ms)
{
    struct timespec t = { ms / 1000, (long)(ms % 1000) * 1000000L };
    nanosleep(&t, NULL);
}

/* ------------------------------------------------------------------ the host API --- */
/* A log line is copied into a ring and written by inst_log_flush: no I/O on an audio thread, at most LOGN lines
 * between two flushes (the rest are counted). A line's `ready` is set last, so a flush never reads half of one */
#define LOGN 16
static struct { int ready; char t[160]; } g_log[LOGN];
static uint32_t g_log_in, g_log_lost;
static void h_log(const char *msg)
{
    uint32_t i = __atomic_load_n(&g_log_in, __ATOMIC_RELAXED);
    size_t k;
    do
        if (i >= LOGN) {
            __atomic_add_fetch(&g_log_lost, 1, __ATOMIC_RELAXED);
            return;
        }
    while (!__atomic_compare_exchange_n(&g_log_in, &i, i + 1, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED));
    for (k = 0; msg && msg[k] && k < sizeof g_log[0].t - 1; k++)
        g_log[i].t[k] = msg[k] >= 32 && msg[k] < 127 ? msg[k] : ' ';
    g_log[i].t[k] = 0;
    __atomic_store_n(&g_log[i].ready, 1, __ATOMIC_RELEASE);
}
void inst_log_flush(void)                                /* (one thread) */
{
    uint32_t n = __atomic_load_n(&g_log_in, __ATOMIC_ACQUIRE), i;
    const uint32_t lost = __atomic_exchange_n(&g_log_lost, 0, __ATOMIC_RELAXED);
    int all = 1;
    for (i = 0; i < n && i < LOGN; i++) {                /* ready: 0 being written (the next flush), 1 new, 2 written */
        const int r = __atomic_load_n(&g_log[i].ready, __ATOMIC_ACQUIRE);
        if (r == 1) {
            fprintf(stderr, "inst: %s\n", g_log[i].t);
            __atomic_store_n(&g_log[i].ready, 2, __ATOMIC_RELAXED);
        } else if (!r)
            all = 0;
    }
    if (lost)
        fprintf(stderr, "inst: (%u more lines from the modules not kept)\n", lost);
    /* all of them written: closed to new lines first (full: they are counted), then empty. One that came meanwhile:
     * left as it is, so it is written the next time */
    if (n && all && __atomic_compare_exchange_n(&g_log_in, &n, LOGN, 0, __ATOMIC_ACQ_REL, __ATOMIC_RELAXED)) {
        for (i = 0; i < LOGN; i++)
            __atomic_store_n(&g_log[i].ready, 0, __ATOMIC_RELAXED);
        __atomic_store_n(&g_log_in, 0, __ATOMIC_RELEASE);
    }
}
/* a module's MIDI out goes nowhere: taken (0 would mean "full, try again") */
static int h_send(const uint8_t *msg, int len) { (void)msg; return len; }
/* what a module gets (its own: it may keep it, so it is never freed), with the mailbox it may look at: never the
 * Move's, and no other module's (two modules render at once; this one's mutex guards this one). A module that reads the
 * audio input (MOVE_AUDIO_IN_OFFSET) gets silence; what one writes there goes nowhere (its input part is silence again
 * at every block) */
typedef struct {
    host_api_v1_t api;
    void *tail[16];                                      /* (as fx.c's: a newer module's extra fields read NULL) */
    uint8_t mail[8192];
} host_t;
static host_t *host_new(void)
{
    host_t *h = calloc(1, sizeof *h);
    if (!h)
        return NULL;
    h->api.mapped_memory = h->mail;
    h->api.audio_out_offset = MOVE_AUDIO_OUT_OFFSET;
    h->api.audio_in_offset = MOVE_AUDIO_IN_OFFSET;
    h->api.log = h_log;
    h->api.midi_send_internal = h_send;
    h->api.midi_send_external = h_send;
    fx_host_clock(&h->api);
    return h;
}
/* (mod_emit_value, midi_inject_to_move, slot_recv_channel: NULL, "unsupported" by Schwung's header, which says to
 * guard them) */

/* ------------------------------------------------------------------ the scan --- */
int inst_id(const char *id) { return id && !strncmp(id, PREFIX, sizeof PREFIX - 1); }

/* printable ASCII, spaces for line breaks, at most cap - 1 */
static void ascii(char *d, size_t cap, const char *s)
{
    size_t n = 0;
    for (; *s && n + 1 < cap; s++)
        if (*s == '\n' || *s == '\t')
            d[n++] = ' ';
        else if ((unsigned char)*s >= 32 && (unsigned char)*s < 127)
            d[n++] = *s;
    d[n] = 0;
}
/* the characters a firmware's id has (RFM1Manager's, a file name's) */
static int mid_ok(const char *s)
{
    size_t i;
    if (!s[0] || s[0] == '.' || strlen(s) + sizeof PREFIX > RFM_MOVE_FW_ID_MAX)
        return 0;
    for (i = 0; s[i]; i++)
        if (!(isalnum((unsigned char)s[i]) || s[i] == '-' || s[i] == '_' || s[i] == '.') || (s[i] == '.' && s[i + 1] == '.'))
            return 0;
    return 1;
}
static int by_name(const void *a, const void *b)
{
    const inst_mod_t *x = a, *y = b;
    const int r = strcasecmp(x->name, y->name);
    return r ? r : strcmp(x->id, y->id);
}
/* the core's view from the plan (again once the probe has said more) */
static void core_view(inst_mod_t *m)
{
    int k;
    free(m->cpar);
    if (!(m->cpar = calloc((size_t)(m->fx.np ? m->fx.np : 1), sizeof *m->cpar)))
        abort();
    memset(m->imax, 0, sizeof m->imax);
    for (k = 0; k < m->fx.np; k++) {
        const fx_param_t *p = &m->fx.p[k];
        rfm_move_fx_param_t *c = &m->cpar[k];
        double d = p->type == FXP_ENUM ? p->nopt - 1 : p->type == FXP_INT ? floor(p->max) - ceil(p->min) : 127;
        m->imax[k] = d < 0 ? 0 : d > 32767 ? 32767 : (int)d;
        c->name = p->name, c->short_name = p->sname[0] ? p->sname : NULL;
        c->nwords = p->type == FXP_ENUM ? p->nopt : 0;
        c->words = p->type == FXP_ENUM ? (const char *const *)p->opt : NULL;
        c->imax = (uint16_t)m->imax[k];
        c->lo = p->lo, c->hi = p->hi, c->decimals = (uint8_t)p->dec, c->unit = p->unit[0] ? p->unit : NULL;
        c->nolock = !m->lock_ok[k];
        if (!m->imax[k] && p->type != FXP_ENUM)          /* (a range of one value: a word that says it, no 0..127) */
            c->nwords = 1, c->words = NULL;
    }
    for (k = 0; k < m->fx.npg; k++) {
        m->cpg[k].name = m->fx.pg[k].name;
        memcpy(m->cpg[k].knob, m->fx.pg[k].knob, sizeof m->cpg[k].knob);
    }
    m->core.name = m->name, m->core.nparams = m->fx.np, m->core.params = m->cpar;
    m->core.npages = m->fx.npg, m->core.pages = m->cpg;
}
/* text in a parameter's names and units, printable only (a module's own words go through the core's filter too) */
static void clean_params(fx_mod_t *f)
{
    int k;
    for (k = 0; k < f->np; k++) {
        ascii(f->p[k].name, sizeof f->p[k].name, f->p[k].name);
        ascii(f->p[k].sname, sizeof f->p[k].sname, f->p[k].sname);
        ascii(f->p[k].unit, sizeof f->p[k].unit, f->p[k].unit);
    }
    for (k = 0; k < f->npg; k++)
        ascii(f->pg[k].name, sizeof f->pg[k].name, f->pg[k].name);
}
/* 1: its words say it does something (a button: what it did cannot be taken back), works on all of them at once, or
 * moves about the module's own screen: "rnd" anywhere, else a whole word */
static int does(const char *t)
{
    static const char *const W[] = { "randomize", "randomise", "init", "reset", "copy", "swap", "paste", "clear", "save",
                                     "load", "store", "delete", "undo", "redo", "panic", "all", "ui" };
    size_t i, n;
    if (strcasestr(t, "rnd"))
        return 1;
    while (*t) {
        for (n = 0; isalnum((unsigned char)t[n]); n++)
            ;
        for (i = 0; i < sizeof W / sizeof W[0]; i++)
            if (n == strlen(W[i]) && !strncasecmp(t, W[i], n))
                return 1;
        t += n ? n : 1;
    }
    return 0;
}
int inst_chooser(const fx_param_t *p)
{
    static const char *const W[] = { "preset", "patch", "program", "bank", "sample", "file", "soundfont", "instrument",
                                     "kit", "model", "rom" };
    size_t i;
    for (i = 0; i < sizeof W / sizeof W[0]; i++)
        if (strcasestr(p->key, W[i]) || strcasestr(p->name, W[i]) || strcasestr(p->sname, W[i]))
            return 1;
    return p->chooser || p->maxp[0] || does(p->key) || does(p->name);
}
/* a module's folder: 0 listed (m filled), -1 not (why, for the log, "" nothing to say) */
/* it moves the pitch notes are played at: a module may look for the new pitch at an older note's note-off (Braids: the
 * note stays on, and an all off does not end it), so what is held is let go before it is set */
static int shifts(const fx_param_t *p)
{
    return strcasestr(p->key, "transpose") || strcasestr(p->name, "transpose") || strcasestr(p->key, "octave") ||
           strcasestr(p->name, "octave");
}
static int word_of(const char *t, const char *const *w, size_t nw)
{
    size_t n, i;
    while (*t) {
        for (n = 0; isalnum((unsigned char)t[n]); n++)
            ;
        for (i = 0; i < nw; i++)
            if (n == strlen(w[i]) && !strncasecmp(t, w[i], n))
                return 1;
        t += n ? n : 1;
    }
    return 0;
}
int inst_risky(const fx_param_t *p)
{
    static const char *const W[] = { "hold", "latch", "voices", "polyphony", "poly", "mono", "legato", "rhythm",
                                     "pattern", "midi", "pad", "mpe", "polymode", "playthrough" };
    static const char *const ON[] = { "loop" };   /* (a switch: a loop point, a loop's length has its locks) */
    const size_t n = sizeof W / sizeof W[0];
    if (p->type == FXP_ENUM && word_of(p->key, ON, 1))
        return 1;
    return shifts(p) || word_of(p->key, W, n) || word_of(p->name, W, n);
}
static int scan_one(inst_mod_t *m, const char *dir, const char *folder, char *why, size_t cap)
{
    char p[1200], t[600], dsp[128] = "";
    char *json;
    struct stat st;
    size_t i;
    why[0] = 0;
    memset(m, 0, sizeof *m);
    if (snprintf(m->fx.dir, sizeof m->fx.dir, "%s/%s", dir, folder) >= (int)sizeof m->fx.dir) {
        snprintf(why, cap, "its path is too long");
        return -1;
    }
    snprintf(p, sizeof p, "%s/module.json", m->fx.dir);
    if (!(json = fx_read_file(p)))
        return -1;                                       /* (no module.json: no module) */
    if (mj_string(json, "id", t, sizeof t) || !t[0])
        snprintf(t, sizeof t, "%s", folder);
    if (!mid_ok(t)) {
        snprintf(why, cap, "its id does not fit RemoteFM1's ids");
        free(json);
        return -1;
    }
    snprintf(m->mid, sizeof m->mid, "%.*s", (int)sizeof m->mid - 1, t);
    snprintf(m->id, sizeof m->id, PREFIX "%.*s", (int)(sizeof m->id - sizeof PREFIX), t);
    for (i = 0; i < sizeof NOT_LISTED / sizeof NOT_LISTED[0]; i++)
        if (!strcmp(m->mid, NOT_LISTED[i])) {
            free(json);
            return -1;
        }
    if (mj_string(json, "name", t, sizeof t))
        t[0] = 0;
    ascii(m->name, sizeof m->name, t);
    if (!m->name[0])
        snprintf(m->name, sizeof m->name, "%s", m->mid);
    if (mj_string(json, "abbrev", t, sizeof t))
        t[0] = 0;
    ascii(m->abbrev, sizeof m->abbrev, t);
    m->abbrev[2] = 0;
    if (mj_string(json, "version", t, sizeof t))
        t[0] = 0;
    ascii(m->version, sizeof m->version, t);
    {
        char *d = malloc(4096);
        if (d && mj_string(json, "description", d, 4096) == 0)
            ascii(m->desc, sizeof m->desc, d);
        free(d);
    }
    if (mj_string(json, "dsp", dsp, sizeof dsp) || !dsp[0] || strchr(dsp, '/') || dsp[0] == '.')
        snprintf(dsp, sizeof dsp, "dsp.so");
    snprintf(p, sizeof p, "%s/%s", m->fx.dir, dsp);
    if (strlen(p) >= sizeof m->fx.so || stat(p, &st) != 0 || !S_ISREG(st.st_mode) || st.st_size < 64) {
        snprintf(why, cap, "no %.60s", dsp);
        free(json);
        return -1;
    }
    memcpy(m->fx.so, p, strlen(p) + 1);
    m->fx.kind = FX_INST;
    snprintf(m->fx.id, sizeof m->fx.id, "%s", m->mid);
    snprintf(m->fx.name, sizeof m->fx.name, "%.*s", (int)sizeof m->fx.name - 1, m->name);
    fx_plan(&m->fx, json, FX_INST);
    free(json);
    clean_params(&m->fx);
    return 0;
}
/* the file's own list of names has the v2 entry point (its symbol table's text): a module without it is not listed.
 * Not a dlopen: nothing of a module runs in this process before its probe */
static int has_v2(const char *so)
{
    static const char S[] = "move_plugin_init_v2";
    char buf[65536 + sizeof S];
    size_t have = 0, n;
    int found = 0;
    FILE *f = fopen(so, "rb");
    if (!f)
        return 0;
    while (!found && (n = fread(buf + have, 1, 65536, f)) > 0) {
        have += n;
        found = memmem(buf, have, S, sizeof S) != NULL;  /* (with its NUL) */
        if (have >= sizeof S) {
            memmove(buf, buf + have - (sizeof S - 1), sizeof S - 1);
            have = sizeof S - 1;
        }
    }
    fclose(f);
    return found;
}
inst_lib_t *inst_scan(const char *dir)
{
    inst_lib_t *L = calloc(1, sizeof *L);
    char d[600], why[160];
    DIR *dp;
    struct dirent *de;
    int i, k;
    if (!L)
        abort();
    if (!dir || !*dir)
        return L;
    snprintf(d, sizeof d, "%s/sound_generators", dir);
    {   /* (the whole path: the probe's child runs in /, and modules keep the one they are given) */
        char *r = realpath(d, NULL);
        if (!r || strlen(r) >= sizeof d) {
            free(r);
            return L;
        }
        memcpy(d, r, strlen(r) + 1);
        free(r);
    }
    if (!(dp = opendir(d)))
        return L;
    while ((de = readdir(dp))) {
        inst_mod_t *m = &L->mod[L->n];
        if (de->d_name[0] == '.')
            continue;
        if (L->n >= INST_MAX) {
            fprintf(stderr, "inst: more than %d instruments: the rest are not listed\n", INST_MAX);
            break;
        }
        if (scan_one(m, d, de->d_name, why, sizeof why) != 0) {
            if (why[0])
                fprintf(stderr, "inst: %.60s is not listed: %s\n", de->d_name, why);
            continue;
        }
        if (!has_v2(m->fx.so))
            snprintf(why, sizeof why, "no %s", MOVE_PLUGIN_INIT_V2_SYMBOL);
        for (i = 0; i < L->n; i++)
            if (!strcmp(L->mod[i].id, m->id))
                snprintf(why, sizeof why, "another module has its id");
        if (why[0]) {
            fprintf(stderr, "inst: %.60s is not listed: %s\n", de->d_name, why);
            fx_plan_free(&m->fx);
            continue;
        }
        L->n++;
    }
    closedir(dp);
    qsort(L->mod, (size_t)L->n, sizeof L->mod[0], by_name);
    for (k = 0; k < L->n; k++) {                         /* (after the sort: these point into the modules) */
        pthread_mutexattr_t a;
        pthread_mutex_t *mu = malloc(sizeof *mu);
        if (!mu)
            abort();
        pthread_mutexattr_init(&a);
#ifdef __linux__
        pthread_mutexattr_setprotocol(&a, PTHREAD_PRIO_INHERIT);
#endif
        pthread_mutex_init(mu, &a);
        pthread_mutexattr_destroy(&a);
        L->mod[k].mu = mu;
        core_view(&L->mod[k]);
    }
    fprintf(stderr, "inst: %d instrument(s) in %s\n", L->n, d);
    return L;
}
inst_mod_t *inst_find(inst_lib_t *L, const char *id)
{
    int i;
    for (i = 0; L && id && i < L->n; i++)
        if (!strcmp(L->mod[i].id, id))
            return &L->mod[i];
    return NULL;
}
void inst_lib_free(inst_lib_t *L)                        /* (no instance left; a loaded .so stays mapped) */
{
    int i;
    for (i = 0; L && i < L->n; i++) {
        fx_plan_free(&L->mod[i].fx);
        free(L->mod[i].cpar);
        pthread_mutex_destroy(L->mod[i].mu);
        free(L->mod[i].mu);
    }
    free(L);
}

/* ------------------------------------------------------------------ a saved sound --- */
#define BOTH_AT 11                                       /* INST_K_BOTH: its state's length, 10 digits and a line break */
static const char MAGIC[8] = { 'R', 'F', 'M', '1', 'I', 'N', 'S', 'T' };
static uint32_t fnv(const uint8_t *p, size_t n)
{
    uint32_t h = 2166136261u;
    size_t i;
    for (i = 0; i < n; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}
static void w32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }
static uint32_t r32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
uint64_t inst_img_hash(const uint8_t *b, size_t n)
{
    uint64_t h = 14695981039346656037ull;
    size_t i;
    for (i = 0; i < n; i++)
        h = (h ^ b[i]) * 1099511628211ull;
    return h ? h : 1;
}
int inst_img_is(const uint8_t *b, size_t n) { return b && n >= sizeof MAGIC && !memcmp(b, MAGIC, sizeof MAGIC); }
uint32_t inst_img_make(uint8_t *o, const char *id, int kind, const char *text, uint32_t n)
{
    memset(o, 0, INST_HDR);
    memcpy(o, MAGIC, 8);
    w32(o + 8, 1);
    w32(o + 12, (uint32_t)kind);
    memcpy(o + 16, id, strnlen(id, RFM_MOVE_FW_ID_MAX - 1));
    w32(o + 48, n);
    if ((const uint8_t *)text != o + INST_HDR)
        memcpy(o + INST_HDR, text, n);
    w32(o + 52, fnv(o + INST_HDR, n));
    o[INST_HDR + n] = 0;
    return INST_HDR + n;
}
char *inst_img_text(const uint8_t *b, size_t n, const char *id, int *kind, char *why, size_t cap)
{
    char *t, pad[RFM_MOVE_FW_ID_MAX];
    uint32_t len;
    if (!inst_img_is(b, n)) {
        snprintf(why, cap, "it is not an instrument's sound");
        return NULL;
    }
    if (n < INST_HDR || r32(b + 8) != 1 || (r32(b + 12) < INST_K_STATE || r32(b + 12) > INST_K_BOTH)) {
        snprintf(why, cap, "it is a newer or damaged file");
        return NULL;
    }
    memset(pad, 0, sizeof pad);
    memcpy(pad, id, strnlen(id, sizeof pad - 1));
    if (memcmp(b + 16, pad, sizeof pad)) {               /* (its padding too) */
        snprintf(why, cap, "it is another instrument's (%.31s)", b[47] ? "?" : (const char *)b + 16);
        return NULL;
    }
    len = r32(b + 48);
    if (len > INST_STATE_MAX || n != (size_t)INST_HDR + len || r32(b + 52) != fnv(b + INST_HDR, len) ||
        memchr(b + INST_HDR, 0, len)) {
        snprintf(why, cap, "it is damaged");
        return NULL;
    }
    if (!(t = malloc((size_t)len + 1))) {
        snprintf(why, cap, "no memory");
        return NULL;
    }
    memcpy(t, b + INST_HDR, len);
    t[len] = 0;
    *kind = (int)r32(b + 12);
    return t;
}

/* ------------------------------------------------------------------ a parameter's values and the module's text --- */
static int wire(const inst_mod_t *m, int k, int v, char *s, size_t cap)
{
    const fx_param_t *p = &m->fx.p[k];
    double d;
    v = v < 0 ? 0 : v > m->imax[k] ? m->imax[k] : v;
    if (p->type == FXP_ENUM)
        return v >= p->nopt ? -1 : p->opt_str ? snprintf(s, cap, "%s", p->opt[v]) : snprintf(s, cap, "%d", v);
    if (p->type == FXP_INT)
        return snprintf(s, cap, "%ld", (long)ceil(p->min) + v);
    d = p->min + (p->max - p->min) * v / 127.0;
    if (p->step > 0)
        d = p->min + floor((d - p->min) / p->step + 0.5) * p->step;
    d = d < p->min ? p->min : d > p->max ? p->max : d;
    return snprintf(s, cap, "%.4f", d);
}
static int unwire(const inst_mod_t *m, int k, const char *s) /* -1: not understood */
{
    const fx_param_t *p = &m->fx.p[k];
    char *e;
    double d;
    int i;
    if (p->type == FXP_ENUM)
        for (i = 0; i < p->nopt; i++)
            if (!strcmp(p->opt[i], s))
                return i;
    d = strtod(s, &e);
    if (e == s || !isfinite(d))
        return -1;
    if (p->type == FXP_FLOAT)
        d = p->max > p->min ? (d - p->min) / (p->max - p->min) * 127.0 : 0;
    else if (p->type == FXP_INT)
        d -= ceil(p->min);
    return (int)lrint(d < 0 ? 0 : d > m->imax[k] ? m->imax[k] : d);
}

/* ------------------------------------------------------------------ an instance --- */
enum { EV_MIDI, EV_SET, EV_LOCK, EV_FREE };
typedef struct {
    uint8_t kind, n, b[3];
    int16_t k;
    uint16_t v;
    uint32_t frame, era;                                 /* (era: an INST_AFTER starts one; all of it is after the last) */
} ev_t;
#define EVQ 1024
#define HOLDQ 256
typedef struct { int16_t k; char v[VTEXT]; } slow_t;
enum { OWN_RENDER = 0, OWN_WORKER = 1 };

struct inst {
    inst_mod_t *mod;
    plugin_api_v2_t *api;
    void *p;                                             /* the module's instance: its owner's only */
    /* engine -> render thread (filled between two blocks) */
    ev_t q[EVQ];
    int nq, q_over;                                      /* q_over: a message did not fit: every note let go */
    uint32_t era;
    uint32_t changes, inputs;
    /* the render thread's */
    uint8_t on[16][128];                                 /* each note's note-ons not let go yet (a module may have a
                                                          * voice for each: all off gives as many note-offs) */
    uint8_t pedal[16];
    int locked[NP], lockv[NP];                           /* a lock holds it, and its value */
    char base[NP][VTEXT];                                /* .. the module's own text of the knob's value meanwhile */
    uint16_t val[NP];                                    /* the knobs' own values */
    uint32_t val_ver, seen_changes;
    int val_k, val_wait;                                 /* re-read one a block after a set (a preset's changes) */
    slow_t *pend, *work;                                 /* slow sets waiting; the worker's (its while it owns) */
    int npend, nwork;
    uint32_t work_us;                                    /* the worker's (while it owns) longest set, and whose */
    int work_k;
    ev_t hold[HOLDQ];                                    /* messages that came while the worker had it */
    int nhold, hold_over, muted;
    int want[NP];                                        /* .. and what the locks and knobs are to be: 0 nothing, */
    uint16_t wantl[NP], wantv[NP];                       /* bit 0 a lock's value, 1 let go, 2 the knob's value */
    uint8_t *sbuf;                                       /* inst_turn's image */
    char why[160];
    uint64_t ns;
    inst_stats_t st;
    /* the hand-over */
    int owner;                                           /* (atomic) OWN_* */
    pthread_t thr;
    sem_t wake;                                          /* (a post never waits: the render thread takes no lock) */
    int started, quit;
};

inst_mod_t *inst_mod(const inst_t *x) { return x ? x->mod : NULL; }
const char *inst_why(const inst_t *x) { return x->why; }
int inst_busy(const inst_t *x) { return __atomic_load_n(&x->owner, __ATOMIC_ACQUIRE) == OWN_WORKER || x->muted; }
uint64_t inst_ns(const inst_t *x) { return x->ns; }
uint32_t inst_changes(const inst_t *x) { return x->changes; }
uint32_t inst_inputs(const inst_t *x) { return x->inputs; }
const uint16_t *inst_vals(inst_t *x, uint32_t *ver) { *ver = x->val_ver; return x->val; }
void inst_stats(const inst_t *x, inst_stats_t *st) { *st = x->st; }
int inst_held(const inst_t *x)
{
    int c, i, n = 0;
    for (c = 0; c < 16; c++)
        for (i = 0; i < 128; i++)
            n += x->on[c][i] != 0;
    return n;
}
int inst_locked(const inst_t *x)
{
    int k, n = 0;
    for (k = 0; k < x->mod->fx.np; k++)
        n += x->locked[k];
    return n;
}
static int is_slow(const inst_mod_t *m, int k) { return __atomic_load_n(&m->slow[k], __ATOMIC_RELAXED); }

/* ---- the engine's side: the queue */
/* what must keep the order it was asked in, whatever the frames say: one note's messages; a channel's pedal and all
 * offs, and its notes. (A live note-off or an all off has frame 0, beside a step's note-on at frame 64: by frame alone
 * the off would be first and the note stay on) */
static int ends_notes(const ev_t *e) { return (e->b[0] & 0xF0) == 0xB0 && (e->b[1] == 64 || e->b[1] == 120 || e->b[1] == 123); }
static int is_note(const ev_t *e) { return (e->b[0] & 0xF0) == 0x80 || (e->b[0] & 0xF0) == 0x90; }
static int bound(const ev_t *a, const ev_t *b)
{
    if (a->kind != EV_MIDI || b->kind != EV_MIDI || (a->b[0] & 15) != (b->b[0] & 15))
        return 0;
    return is_note(a) && is_note(b) ? a->b[1] == b->b[1] : (is_note(a) || ends_notes(a)) && (is_note(b) || ends_notes(b));
}
/* full (a flood: far past what a block can hold): room for e, or 0 (e is not kept). A knob's or a lock's one that a
 * later one (by frame, as they will be applied: e among them, or e itself) replaces anyway; else a message that lets nothing go (the last thing to be lost is what ends a note); else, for a
 * knob, a lock or an off, the oldest message. A message was lost: every note is let go after this block, so none can
 * stay on. There is always room for a lock's free: 1024 knobs and locks of 128 parameters have one to replace */
static int make_room(inst_t *x, const ev_t *e)
{
    uint8_t seen[2][(NP + 7) / 8];
    int i, gone = -1, placed = e->kind == EV_MIDI;
    memset(seen, 0, sizeof seen);
    for (i = x->nq - 1; i >= -1 && gone < 0; i--) {
        const ev_t *q = &x->q[i < 0 ? 0 : i];
        if (!placed && (i < 0 || q->era < e->era || (q->era == e->era && q->frame <= e->frame))) {
            uint8_t *s = &seen[e->kind == EV_SET][e->k >> 3];   /* (here is e's place) */
            if (*s >> (e->k & 7) & 1)
                return 0;                                /* (a later one is there: nothing of e would stay) */
            *s = (uint8_t)(*s | 1u << (e->k & 7));
            placed = 1;
        }
        if (i < 0)
            break;
        if (q->kind == EV_MIDI)
            continue;
        if (seen[q->kind == EV_SET][q->k >> 3] >> (q->k & 7) & 1)
            gone = i;
        seen[q->kind == EV_SET][q->k >> 3] |= (uint8_t)(1u << (q->k & 7));
    }
    if (gone < 0) {
        x->q_over = 1;
        if (e->kind == EV_MIDI && !((is_note(e) && ((e->b[0] & 0xF0) == 0x80 || !e->b[2])) || ends_notes(e)))
            return 0;
        for (i = 0; i < x->nq && gone < 0; i++)
            if (x->q[i].kind == EV_MIDI && !is_note(&x->q[i]) && !ends_notes(&x->q[i]))
                gone = i;
        for (i = 0; i < x->nq && gone < 0; i++)
            if (x->q[i].kind == EV_MIDI)
                gone = i;
        if (gone < 0)
            return 0;
    }
    memmove(&x->q[gone], &x->q[gone + 1], (size_t)(x->nq - gone - 1) * sizeof x->q[0]);
    x->nq--;
    return 1;
}
static void push(inst_t *x, const ev_t *e0)
{
    ev_t e = *e0;
    int i;
    if (e.frame == INST_AFTER)                           /* after all that is queued, before all that will be */
        x->era++, e.frame = 0;
    e.era = x->era;
    if (x->nq >= EVQ && !make_room(x, &e))
        return;
    for (i = 0; i < x->nq; i++)                          /* (never before one it is bound to: at its frame then) */
        if (x->q[i].era == e.era && x->q[i].frame > e.frame && bound(&x->q[i], &e))
            e.frame = x->q[i].frame;
    /* by frame; the same frame: as they came */
    for (i = x->nq; i > 0 && x->q[i - 1].era == e.era && x->q[i - 1].frame > e.frame; i--)
        x->q[i] = x->q[i - 1];
    x->q[i] = e;
    x->nq++;
}
void inst_midi(inst_t *x, const uint8_t *b, int n, uint32_t frame)
{
    ev_t e;
    if (n < 1 || n > 3 || b[0] < 0x80)
        return;
    memset(&e, 0, sizeof e);
    e.kind = EV_MIDI, e.n = (uint8_t)n, e.frame = frame;
    memcpy(e.b, b, (size_t)n);
    if (b[0] < 0xF0)
        x->inputs++;                                     /* (its clock is no change of its sound) */
    push(x, &e);
}
static void push_k(inst_t *x, int kind, int k, int v, uint32_t frame)
{
    ev_t e;
    if (k < 0 || k >= x->mod->fx.np)
        return;
    memset(&e, 0, sizeof e);
    e.kind = (uint8_t)kind, e.k = (int16_t)k, e.frame = frame;
    e.v = (uint16_t)(v < 0 ? 0 : v > x->mod->imax[k] ? x->mod->imax[k] : v);
    push(x, &e);
}
void inst_set(inst_t *x, int k, int v) { x->changes++, push_k(x, EV_SET, k, v, 0); }
void inst_lock(inst_t *x, int k, int v, uint32_t frame)
{
    if (k >= 0 && k < x->mod->fx.np && x->mod->lock_ok[k] && !is_slow(x->mod, k))   /* (too slow for a step, or one
                                                          * that changes others: no locks) */
        push_k(x, EV_LOCK, k, v, frame);
}
void inst_free(inst_t *x, int k, uint32_t frame) { push_k(x, EV_FREE, k, 0, frame); }
void inst_all_off(inst_t *x)
{
    int c;
    for (c = 0; c < 16; c++) {
        const uint8_t m[3] = { (uint8_t)(0xB0 | c), 123, 0 };
        inst_midi(x, m, 3, 0);                           /* (bound: after every note-on asked before it; the
                                                          * locks keep their frames) */
    }
}

/* ---- the owner's side: every call into the module is below */
static void call_midi(inst_t *x, const uint8_t *b, int n)
{
    if (x->api->on_midi)
        x->api->on_midi(x->p, b, n, b[0] >= 0xF8 ? MOVE_MIDI_SOURCE_HOST : MOVE_MIDI_SOURCE_INTERNAL);
}
static uint64_t call_set(inst_t *x, const char *key, const char *v)   /* the time it took (ns) */
{
    const uint64_t t0 = now_ns();
    if (x->api->set_param)
        x->api->set_param(x->p, key, v);
    return now_ns() - t0;
}
static int call_get(inst_t *x, const char *key, char *buf, int cap)   /* the text's length, -1 none, -2 too long */
{
    int n;
    buf[0] = 0;
    if (!x->api->get_param)
        return -1;
    n = x->api->get_param(x->p, key, buf, cap);
    if (n >= cap)
        return -2;
    if (n < 0)
        return -1;
    buf[n] = 0;
    return (int)strlen(buf);
}
static void note_track(inst_t *x, const uint8_t *b, int n)
{
    const int c = b[0] & 15, st = b[0] & 0xF0, d = n > 1 ? b[1] & 127 : 0, v = n > 2 ? b[2] : 0;
    if (st == 0x90 && v)
        x->on[c][d] = (uint8_t)(x->on[c][d] < 255 ? x->on[c][d] + 1 : 255);
    else if (st == 0x80 || st == 0x90)
        x->on[c][d] = (uint8_t)(x->on[c][d] ? x->on[c][d] - 1 : 0);
    else if (st == 0xB0 && (d == 123 || d == 120))
        memset(x->on[c], 0, sizeof x->on[c]);
    else if (st == 0xB0 && d == 64)
        x->pedal[c] = v >= 64;
}
/* a message to the module. "All notes off" is given as each held note's own note-offs too, one for each note-on, and
 * the pedal up: a module need not know CC 123 (several do not), and a note must never stay on */
static void give(inst_t *x, const uint8_t *b, int n)
{
    if ((b[0] & 0xF0) == 0xB0 && n == 3 && (b[1] == 123 || b[1] == 120)) {
        const int c = b[0] & 15;
        int d;
        for (d = 0; d < 128; d++)
            while (x->on[c][d]) {
                const uint8_t off[3] = { (uint8_t)(0x80 | c), (uint8_t)d, 0 };
                call_midi(x, off, 3);
                x->on[c][d]--;
            }
        if (x->pedal[c]) {
            const uint8_t up[3] = { (uint8_t)(0xB0 | c), 64, 0 };
            call_midi(x, up, 3);
            x->pedal[c] = 0;
        }
    }
    call_midi(x, b, n);
    note_track(x, b, n);
}
static void let_all_notes(inst_t *x)
{
    int c;
    for (c = 0; c < 16; c++) {
        const uint8_t m[3] = { (uint8_t)(0xB0 | c), 123, 0 };
        give(x, m, 3);
    }
}
/* .. when there are any (or the pedal is down): not a word to the module otherwise */
static void let_held(inst_t *x)
{
    int c, any = inst_held(x) > 0;
    for (c = 0; c < 16; c++)
        any |= x->pedal[c];
    if (any)
        let_all_notes(x);
}
/* a slow set waiting for the worker: the latest value of each, in the order they were first asked */
static void slow_add(inst_t *x, int k, const char *v)
{
    int i;
    for (i = 0; i < x->npend && x->pend[i].k != k; i++)
        ;
    if (i == x->npend)
        x->npend++;                                      /* (NP places: one a parameter) */
    x->pend[i].k = (int16_t)k;
    snprintf(x->pend[i].v, sizeof x->pend[i].v, "%s", v);
}
/* a live set: timed; slow once: slow from now on (its module, this run) */
static void live_set(inst_t *x, int k, const char *v)
{
    const uint32_t us = (uint32_t)(call_set(x, x->mod->fx.p[k].key, v) / 1000u);
    if (us > x->st.worst_set_us)
        x->st.worst_set_us = us, x->st.worst_set_k = k;
    if (us > INST_SLOW_US)
        __atomic_store_n(&x->mod->slow[k], 1, __ATOMIC_RELAXED);
}
static void do_set(inst_t *x, int k, int v)
{
    char t[VTEXT];
    if (wire(x->mod, k, v, t, sizeof t) < 0)
        return;
    x->val[k] = (uint16_t)v;
    x->val_wait = 40, x->val_k = 0;                      /* (~120 ms after the last one, all read again) */
    if (x->locked[k])
        snprintf(x->base[k], sizeof x->base[k], "%s", t);   /* (a lock holds it: this is what a free goes back to) */
    else if (is_slow(x->mod, k))
        slow_add(x, k, t);                               /* (let_shifted lets the notes go: more may come first) */
    else {
        if (shifts(&x->mod->fx.p[k]))
            let_held(x);
        live_set(x, k, t);
    }
}
static void do_free(inst_t *x, int k)
{
    if (!x->locked[k])
        return;
    x->locked[k] = 0;
    if (is_slow(x->mod, k))
        slow_add(x, k, x->base[k]);                      /* (it became slow meanwhile) */
    else
        live_set(x, k, x->base[k]);
}
static void do_lock(inst_t *x, int k, int v)
{
    char t[VTEXT];
    if (is_slow(x->mod, k) || !x->mod->lock_ok[k] || wire(x->mod, k, v, t, sizeof t) < 0) {
        do_free(x, k);
        return;
    }
    if (!x->locked[k]) {                                 /* the knob's own value, in the module's own text (exact) */
        char b[VTEXT];
        if (call_get(x, x->mod->fx.p[k].key, b, sizeof b) <= 0)
            return;                                      /* (it does not say it, though it did in the probe: no lock) */
        snprintf(x->base[k], sizeof x->base[k], "%s", b);
        x->locked[k] = 1;
    }
    x->lockv[k] = v;
    live_set(x, k, t);
    if (is_slow(x->mod, k))
        do_free(x, k);
}
static void apply(inst_t *x, const ev_t *e)
{
    switch (e->kind) {
    case EV_MIDI: give(x, e->b, e->n); break;
    case EV_SET: do_set(x, e->k, e->v); break;
    case EV_LOCK: do_lock(x, e->k, e->v); break;
    case EV_FREE: do_free(x, e->k); break;
    }
}
/* the worker has the instance: what comes meanwhile. A new note is dropped (late, it would be wrong); everything else
 * is kept and given before the next block; a knob's and a lock's latest value */
static void keep(inst_t *x, const ev_t *e)
{
    switch (e->kind) {
    case EV_MIDI:
        if ((e->b[0] & 0xF0) == 0x90 && e->n == 3 && e->b[2]) {
            x->st.dropped++;
            return;
        }
        if (e->b[0] >= 0xF0 && e->b[0] != 0xFC && e->b[0] != 0xFA && e->b[0] != 0xFB)
            return;                                      /* (a clock that passed: it has the tempo to ask for) */
        if (x->nhold < HOLDQ)
            x->hold[x->nhold++] = *e;
        else
            x->hold_over = 1;
        break;
    case EV_SET: x->want[e->k] |= 4, x->wantv[e->k] = e->v; break;
    case EV_LOCK: x->want[e->k] = (x->want[e->k] & ~2) | 1, x->wantl[e->k] = e->v; break;
    case EV_FREE: x->want[e->k] = (x->want[e->k] & ~1) | 2; break;
    }
}
static void take_back(inst_t *x)                         /* what was kept, the instance being ours again */
{
    int i, k;
    for (k = 0; k < x->mod->fx.np; k++) {
        const int w = x->want[k];
        x->want[k] = 0;
        if (w & 2)
            do_free(x, k);
        if (w & 4)
            do_set(x, k, x->wantv[k]);
        if (w & 1)
            do_lock(x, k, x->wantl[k]);
    }
    for (i = 0; i < x->nhold; i++)
        apply(x, &x->hold[i]);
    if (x->hold_over)
        let_all_notes(x), x->st.over++;
    x->nhold = x->hold_over = 0;
}
static void drain(inst_t *x)                             /* the queue into the instance */
{
    int i;
    for (i = 0; i < x->nq; i++)
        apply(x, &x->q[i]);
    x->nq = 0;
    if (x->q_over)
        let_all_notes(x), x->st.over++;
    x->q_over = 0;
}
static void *worker_main(void *arg)
{
    inst_t *x = arg;
    int i;
    for (;;) {
        while (sem_wait(&x->wake) != 0)
            ;                                            /* (a signal) */
        if (__atomic_load_n(&x->owner, __ATOMIC_ACQUIRE) == OWN_WORKER) {
            for (i = 0; i < x->nwork; i++) {
                const uint32_t us = (uint32_t)(call_set(x, x->mod->fx.p[x->work[i].k].key, x->work[i].v) / 1000u);
                if (us > x->work_us)                     /* (not in st: the engine may read that meanwhile) */
                    x->work_us = us, x->work_k = x->work[i].k;
            }
            x->nwork = 0;
            __atomic_store_n(&x->owner, OWN_RENDER, __ATOMIC_RELEASE);
        }
        if (__atomic_load_n(&x->quit, __ATOMIC_ACQUIRE))
            return NULL;                                 /* (after the sets it was given) */
    }
}
/* before a hand-over, still the only one in the module: one of the slow sets moves the pitch: the notes let go */
static void let_shifted(inst_t *x)
{
    int i, any = 0;
    for (i = 0; i < x->npend; i++)
        any |= shifts(&x->mod->fx.p[x->pend[i].k]);
    if (any)
        let_held(x);
}
/* the waiting slow sets to the worker, which owns the instance from here on */
static void hand_over(inst_t *x)
{
    slow_t *t = x->work;
    x->work = x->pend, x->nwork = x->npend;
    x->pend = t, x->npend = 0;
    x->st.slow_sets += (uint32_t)x->nwork;
    x->muted = 1;
    __atomic_store_n(&x->owner, OWN_WORKER, __ATOMIC_RELEASE);   /* (the lists above first, then the word, the wake) */
    sem_post(&x->wake);
}
static void ramp(int16_t *out, int up)
{
    int i;
    for (i = 0; i < INST_BLOCK; i++) {
        const int g = up ? i : INST_BLOCK - 1 - i;
        out[2 * i] = (int16_t)(out[2 * i] * g / INST_BLOCK);
        out[2 * i + 1] = (int16_t)(out[2 * i + 1] * g / INST_BLOCK);
    }
}
void inst_render(inst_t *x, int16_t *out)
{
    uint64_t t0, dt;
    int i, in = 0;
    memset(out, 0, sizeof(int16_t) * 2 * INST_BLOCK);
    x->st.blocks++;
    if (__atomic_load_n(&x->owner, __ATOMIC_ACQUIRE) != OWN_RENDER) {   /* (the worker's: silence) */
        for (i = 0; i < x->nq; i++)
            keep(x, &x->q[i]);
        x->nq = 0;
        if (x->q_over)
            x->hold_over = 1;
        x->q_over = 0;
        x->st.muted++, x->st.kept++;
        return;
    }
    pthread_mutex_lock(x->mod->mu);
    t0 = now_ns();
    memset(((host_t *)x->mod->host)->mail + MOVE_AUDIO_IN_OFFSET, 0, MOVE_AUDIO_BYTES_PER_BLOCK);
    if (x->muted) {
        if (x->work_us > x->st.worst_set_us)
            x->st.worst_set_us = x->work_us, x->st.worst_set_k = x->work_k;
        if (x->npend == 0)
            take_back(x);
        in = 1, x->muted = 0;
    }
    drain(x);
    if (in && x->npend) {                                /* (another slow set already: still silent) */
        let_shifted(x);
        pthread_mutex_unlock(x->mod->mu);
        x->st.muted++;
        hand_over(x);
        return;
    }
    x->api->render_block(x->p, out, INST_BLOCK);
    if (x->val_wait > 0)                                 /* the knobs' values after a set, one a block (a preset's) */
        x->val_wait--;
    else if (x->val_k < x->mod->fx.np) {
        char t[VTEXT];
        const int k = x->val_k++;
        const int v = !x->locked[k] && call_get(x, x->mod->fx.p[k].key, t, sizeof t) > 0 ? unwire(x->mod, k, t) : -1;
        if (v >= 0 && v != x->val[k])
            x->val[k] = (uint16_t)v, x->val_ver++;
    }
    let_shifted(x);
    dt = now_ns() - t0;
    pthread_mutex_unlock(x->mod->mu);
    x->ns += dt;
    if (dt / 1000u > x->st.worst_us)
        x->st.worst_us = (uint32_t)(dt / 1000u);
    if (in)
        ramp(out, 1);
    if (x->npend) {
        ramp(out, 0);
        hand_over(x);
    }
}

/* its sound into sbuf, every lock let go around the read (its owner's call) */
static long image(inst_t *x)
{
    char *text = (char *)x->sbuf + INST_HDR;
    long n = -1;
    int k, kind = INST_K_STATE;
    for (k = 0; k < x->mod->fx.np; k++)
        if (x->locked[k])
            call_set(x, x->mod->fx.p[k].key, x->base[k]);
    x->why[0] = 0;
    if (x->mod->state_ok) {
        const int at = x->mod->lossy ? BOTH_AT : 0;
        n = call_get(x, "state", text + at, INST_STATE_MAX + 1 - at);
        if (n > 0 && at) {                               /* (its length, it, then the values it does not bring back) */
            size_t o;
            kind = INST_K_BOTH;
            {
                char h[BOTH_AT + 1];
                snprintf(h, sizeof h, "%0*ld\n", at - 1, n);
                memcpy(text, h, (size_t)at);             /* (no NUL: the state is right after) */
            }
            for (o = (size_t)(at + n), k = 0; k < x->mod->fx.np && n > 0; k++) {
                char t[VTEXT];
                const size_t room = INST_STATE_MAX - o;
                int w;
                if (!x->mod->save_ok[k] || call_get(x, x->mod->fx.p[k].key, t, sizeof t) <= 0 || strchr(t, '\n'))
                    continue;
                w = snprintf(text + o, room, "%s=%s\n", x->mod->fx.p[k].key, t);
                if (w < 0 || (size_t)w >= room)
                    n = -2;
                else
                    o += (size_t)w;
            }
            if (n > 0)
                n = (long)o;
        }
        if (n == -2)
            snprintf(x->why, sizeof x->why, "its sound is over %d KB: not saved, the stored one kept", INST_STATE_MAX / 1024);
        else if (n <= 0)
            snprintf(x->why, sizeof x->why, "it gave no state: the stored one kept"), n = -1;
    } else if (x->mod->fx.np) {                          /* (no state of its own: its parameters) */
        size_t o = 0;
        kind = INST_K_PARAMS;
        for (k = 0; k < x->mod->fx.np; k++) {
            char t[VTEXT];
            if (call_get(x, x->mod->fx.p[k].key, t, sizeof t) <= 0 && wire(x->mod, k, x->val[k], t, sizeof t) < 0)
                continue;
            if (strchr(t, '\n'))
                continue;
            o += (size_t)snprintf(text + o, INST_STATE_MAX - o, "%s=%s\n", x->mod->fx.p[k].key, t);   /* (128 x ~115) */
        }
        n = (long)o;
    } else
        snprintf(x->why, sizeof x->why, "it has no state and no parameters");
    for (k = 0; k < x->mod->fx.np; k++)
        if (x->locked[k]) {
            char t[VTEXT];
            if (wire(x->mod, k, x->lockv[k], t, sizeof t) >= 0)
                call_set(x, x->mod->fx.p[k].key, t);
        }
    return n < 0 ? -1 : (long)inst_img_make(x->sbuf, x->mod->id, kind, text, (uint32_t)n);
}
long inst_turn(inst_t *x, const uint8_t **img)
{
    uint64_t t0;
    uint32_t us;
    long n;
    int k;
    *img = NULL;
    if (__atomic_load_n(&x->owner, __ATOMIC_ACQUIRE) != OWN_RENDER || x->muted || x->npend)
        return 0;
    pthread_mutex_lock(x->mod->mu);
    drain(x);                                            /* (what was asked before this moment is in it) */
    for (k = 0; k < x->mod->fx.np; k++)
        if (x->locked[k] && is_slow(x->mod, k))          /* (slow since, in another instance: the worker's to let go) */
            do_free(x, k);
    t0 = now_ns();
    n = x->npend ? 0 : image(x);                         /* (a slow one among them: it is not in it yet) */
    us = (uint32_t)((now_ns() - t0) / 1000u);
    if (us > x->st.worst_turn_us)
        x->st.worst_turn_us = us;
    pthread_mutex_unlock(x->mod->mu);
    if (n > 0)
        *img = x->sbuf;
    return n;
}

/* ------------------------------------------------------------------ open, close (the storage thread) --- */
static int probe(inst_mod_t *m, char *err, size_t cap);

#ifdef __linux__
/* this process's threads (at most max) */
static int tids(int *t, int max)
{
    DIR *d = opendir("/proc/self/task");
    struct dirent *e;
    int n = 0;
    while (d && (e = readdir(d)) && n < max)
        if (e->d_name[0] != '.')
            t[n++] = atoi(e->d_name);
    if (d)
        closedir(d);
    return n;
}
#endif
#ifdef __linux__
static int same_name(int tid)                            /* a thread has this one's name (what it starts inherits it) */
{
    char p[64], mine[32] = "", its[32] = "";
    FILE *f;
    snprintf(p, sizeof p, "/proc/self/task/%d/comm", tid);
    if ((f = fopen(p, "r"))) {
        if (!fgets(its, sizeof its, f))
            its[0] = 0;
        fclose(f);
    }
    if ((f = fopen("/proc/thread-self/comm", "r"))) {
        if (!fgets(mine, sizeof mine, f))
            mine[0] = 0;
        fclose(f);
    }
    return its[0] && !strcmp(its, mine);
}
#endif
/* the module's own word that something is wrong with it ("" nothing) */
static void said_error(inst_t *x, char e[160])
{
    memset(e, 0, 160);
    if (x->api->get_error && x->api->get_error(x->p, e, 160) <= 0)
        e[0] = 0;
    e[159] = 0;
    ascii(e, 160, e);
}
/* "key=value" lines set (only: those not so already, and of parameters that change nothing else): 1 all of them are so
 * now, 0 one is not (or is no parameter any more) */
static int lines_in(inst_t *x, const char *p, int only)
{
    int same = 1;
    while (*p) {
        const char *e = strchr(p, '\n'), *eq = memchr(p, '=', e ? (size_t)(e - p) : strlen(p));
        char key[VTEXT], v[VTEXT], now[VTEXT];
        int k, got = 0;
        if (!e)
            e = p + strlen(p);
        if (eq && eq < e && (size_t)(eq - p) < sizeof key && (size_t)(e - eq - 1) < sizeof v) {
            snprintf(key, sizeof key, "%.*s", (int)(eq - p), p);
            snprintf(v, sizeof v, "%.*s", (int)(e - eq - 1), eq + 1);
            for (k = 0; k < x->mod->fx.np; k++) {        /* (only its own parameters, never another key) */
                if (strcmp(x->mod->fx.p[k].key, key))
                    continue;
                got = call_get(x, key, now, sizeof now) > 0 && !strcmp(now, v);
                if (!only || (!got && x->mod->save_ok[k])) {
                    call_set(x, key, v);
                    got = call_get(x, key, now, sizeof now) > 0 && !strcmp(now, v);
                }
            }
        }
        same &= got;
        p = *e ? e + 1 : e;
    }
    return same;
}
/* its "state" set: 1 it says the very same, 0 something else, -1 no memory */
static int state_in(inst_t *x, const char *text)
{
    char *was = malloc(INST_STATE_MAX + 1), *now = malloc(INST_STATE_MAX + 1), *last = malloc(INST_STATE_MAX + 1);
    int16_t blk[2 * INST_BLOCK];
    int t, b, same = 0, still = 0;
    if (!was || !now || !last) {
        free(was), free(now), free(last);
        return -1;
    }
    if (call_get(x, "state", was, INST_STATE_MAX + 1) <= 0)
        was[0] = 0;
    call_set(x, "state", text);
    /* a module may load on a thread of its own: until it says what it was given, or something that is not a new
     * instance's and stays the same (60 ms), at most a second */
    for (t = 0, last[0] = 0; t < 50; t++) {
        if (call_get(x, "state", now, INST_STATE_MAX + 1) <= 0)
            now[0] = 0;
        if ((same = !strcmp(now, text)) || !text[0])
            break;
        still = now[0] && !strcmp(now, last) && strcmp(now, was) ? still + 1 : 0;
        if (still >= 3)
            break;
        memcpy(last, now, strlen(now) + 1);
        /* (one that loads as it renders; never beside another instance of it: skipped while one does, and a block at a
         * time, so that one never waits longer than a block, at its priority) */
        for (b = 0; b < 4; b++)
            if (pthread_mutex_trylock(x->mod->mu) == 0) {
                x->api->render_block(x->p, blk, INST_BLOCK);
                pthread_mutex_unlock(x->mod->mu);
            }
        ms_sleep(20);
    }
    free(was), free(now), free(last);
    return same;
}
/* the sound into a new instance: 0 taken (it says the very same); 1 not known (it says something else: another way to
 * write it, or it did not take it; that is no proof of either); -1 certainly not (why): an error of its own that it
 * did not have before (one it already had, no samples say, is nothing of this sound's) */
static int restore(inst_t *x, const char *text, int kind, char *why, size_t cap)
{
    char e0[160], e1[160];
    int same;
    said_error(x, e0);
    if (kind == INST_K_PARAMS)
        same = lines_in(x, text, 0);
    else if (kind == INST_K_STATE)
        same = state_in(x, text);
    else {                                               /* its state, then the values that did not come back with it */
        char *st, *e, *now;
        const long n = strtol(text, &e, 10);
        if (strlen(text) < BOTH_AT || e != text + BOTH_AT - 1 || *e != '\n' || n < 1 ||
            (size_t)n > strlen(text) - BOTH_AT || !(st = strndup(text + BOTH_AT, (size_t)n))) {
            snprintf(why, cap, "it is damaged");
            return -1;
        }
        same = state_in(x, st);
        if (same >= 0 && (now = malloc(INST_STATE_MAX + 1))) {
            const int lines = lines_in(x, text + BOTH_AT + n, 1);
            same = lines && call_get(x, "state", now, INST_STATE_MAX + 1) > 0 && !strcmp(now, st);
            free(now);
        } else
            same = -1;
        free(st);
    }
    if (same < 0) {
        snprintf(why, cap, "no memory");
        return -1;
    }
    said_error(x, e1);
    if (e1[0] && strcmp(e0, e1)) {
        snprintf(why, cap, "its own error after its stored sound: %.100s", e1);
        return -1;
    }
    return !same;
}
/* the module in this process: dlopen and its init, once (two instances share them) */
static int load(inst_mod_t *m, char *err, size_t cap)
{
    move_plugin_init_v2_fn init;
    plugin_api_v2_t *a;
    if (m->api)
        return 0;
    if (!m->host && !(m->host = host_new())) {
        snprintf(err, cap, "%s: no memory", m->mid);
        return -1;
    }
    if (!m->dl && !(m->dl = dlopen(m->fx.so, RTLD_NOW | RTLD_LOCAL))) {
        const char *e = dlerror();
        snprintf(err, cap, "%s: %.150s", m->mid, e ? e : "dlopen");
        return -1;
    }
    init = (move_plugin_init_v2_fn)dlsym(m->dl, MOVE_PLUGIN_INIT_V2_SYMBOL);
    a = init ? init(&((host_t *)m->host)->api) : NULL;
    if (!a || !a->create_instance || !a->render_block) {
        snprintf(err, cap, "%s: %s gave no instrument", m->mid, MOVE_PLUGIN_INIT_V2_SYMBOL);
        return -1;
    }
    m->api = a;
    return 0;
}
static void first_vals(inst_t *x)
{
    char t[VTEXT];
    int k;
    for (k = 0; k < x->mod->fx.np; k++) {
        int v = call_get(x, x->mod->fx.p[k].key, t, sizeof t) > 0 ? unwire(x->mod, k, t) : -1;
        if (v < 0) {
            snprintf(t, sizeof t, "%.6f", x->mod->fx.p[k].def);
            v = x->mod->fx.p[k].type == FXP_ENUM ? (int)x->mod->fx.p[k].def : unwire(x->mod, k, t);
        }
        x->val[k] = (uint16_t)(v < 0 ? 0 : v > x->mod->imax[k] ? x->mod->imax[k] : v);
    }
    x->val_k = NP, x->val_ver = 1;
}
static void shut(inst_t *x)                              /* the worker ended (its sets done), the instance destroyed */
{
    if (x->started) {
        __atomic_store_n(&x->quit, 1, __ATOMIC_RELEASE);
        sem_post(&x->wake);
        pthread_join(x->thr, NULL);
        x->started = 0;
    }
}
static void destroy(inst_t *x)
{
    shut(x);
    if (x->p && x->api->destroy_instance)
        x->api->destroy_instance(x->p);
    sem_destroy(&x->wake);
    free(x->pend), free(x->work), free(x->sbuf);
    free(x);
}
inst_t *inst_open(inst_mod_t *m, const uint8_t *img, size_t n, unsigned cpu_mask, int *bad, char *err, size_t cap)
{
    inst_t *x = NULL;
    char *text = NULL, why[160] = "";
    int kind = 0, rc;
    uint64_t t0;
    uint32_t load_us;
    *bad = 0;
    if (!m) {
        snprintf(err, cap, "no such instrument");
        return NULL;
    }
    if (img && !(text = inst_img_text(img, n, m->id, &kind, why, sizeof why))) {
        snprintf(err, cap, "its stored sound was not read: %s", why);
        *bad = INST_BAD;
        return NULL;
    }
    if (probe(m, err, cap) != 0) {
        free(text);
        return NULL;
    }
    {   /* (a firmware's check: refused, not killed for want of memory) */
        const long free_mb = fw_mem_free_mb(), need = (m->need_kb + 1023) / 1024;
        if (free_mb >= 0 && need > free_mb) {
            snprintf(err, cap, "%s needs %ld MB of memory, %ld MB free", m->mid, need, free_mb > 0 ? free_mb : 0);
            free(text);
            return NULL;
        }
    }
    t0 = now_ns();
    rc = load(m, err, cap);
    load_us = (uint32_t)((now_ns() - t0) / 1000u);
    if (rc != 0 || !(x = calloc(1, sizeof *x))) {
        free(text);
        return NULL;
    }
    x->mod = m, x->api = m->api;
    x->st.create_us = load_us;
    sem_init(&x->wake, 0, 0);
    x->pend = calloc(NP, sizeof *x->pend), x->work = calloc(NP, sizeof *x->work);
    x->sbuf = malloc(INST_HDR + INST_STATE_MAX + 2);
    if (!x->pend || !x->work || !x->sbuf) {
        snprintf(err, cap, "no memory");
        goto fail;
    }
#ifdef __linux__
    {   /* the module's own threads take this one's scheduling: an ordinary one, on the cores the host may use. Then
         * looked at: one that made itself real time is put back */
        int before[256], after[256], nb, na, i, j;
        cpu_set_t was, set;
        const int had = cpu_mask && sched_getaffinity(0, sizeof was, &was) == 0;
        CPU_ZERO(&set);
        for (i = 0; i < 8; i++)
            if (cpu_mask >> i & 1)
                CPU_SET(i, &set);
        if (had)
            sched_setaffinity(0, sizeof set, &set);
        nb = tids(before, 256);
        t0 = now_ns();
        x->p = x->api->create_instance(m->fx.dir, NULL);
        x->st.create_us += (uint32_t)((now_ns() - t0) / 1000u);
        na = tids(after, 256);
        for (i = 0; i < na; i++) {
            struct sched_param sp = { .sched_priority = 0 };
            for (j = 0; j < nb && before[j] != after[i]; j++)
                ;
            /* (a new thread has this one's name; the host's own, which another of its threads may start meanwhile, a
             * firmware's core 1 say, never: they are left alone) */
            if (j == nb && same_name(after[i]) &&
                (sched_getscheduler(after[i]) == SCHED_FIFO || sched_getscheduler(after[i]) == SCHED_RR)) {
                fprintf(stderr, "inst: %s: its thread %d was real time: put back (%s)\n", m->mid, after[i],
                        sched_setscheduler(after[i], SCHED_OTHER, &sp) == 0 ? "done" : strerror(errno));
            }
        }
        if (had)
            sched_setaffinity(0, sizeof was, &was);
    }
#else
    (void)cpu_mask;
    t0 = now_ns();
    x->p = x->api->create_instance(m->fx.dir, NULL);
    x->st.create_us += (uint32_t)((now_ns() - t0) / 1000u);
#endif
    if (!x->p) {
        snprintf(err, cap, "%s: create_instance failed", m->mid);
        goto fail;
    }
    if (text) {
        const int r = restore(x, text, kind, why, sizeof why);
        if (r < 0) {
            snprintf(err, cap, "%s: %s", m->mid, why);
            *bad = INST_BAD;
            goto fail;
        }
        *bad = r ? INST_UNSURE : 0;
    }
    first_vals(x);
    if (text)                                            /* (what loads on a thread of its own: read again in 1 s) */
        x->val_wait = 344, x->val_k = 0;
    if (pthread_create(&x->thr, NULL, worker_main, x) != 0) {   /* (as this thread: SCHED_OTHER) */
        snprintf(err, cap, "no thread for %s", m->mid);
        goto fail;
    }
    x->started = 1;
#ifdef __linux__
    pthread_setname_np(x->thr, "rfm1-inst");
#endif
    free(text);
    return x;
fail:
    free(text);
    destroy(x);
    return NULL;
}
long inst_close(inst_t *x, uint8_t **img)
{
    long n = -1;
    int i;
    if (img)
        *img = NULL;
    if (!x)
        return -1;
    shut(x);                                             /* (the worker's last sets are in; nothing else runs it now) */
    if (x->muted)
        take_back(x);
    drain(x);
    for (i = 0; i < x->npend; i++)                       /* (slow ones that still waited) */
        call_set(x, x->mod->fx.p[x->pend[i].k].key, x->pend[i].v);
    x->npend = 0;
    let_all_notes(x);
    if (img && (n = image(x)) > 0) {
        if ((*img = malloc((size_t)n)))
            memcpy(*img, x->sbuf, (size_t)n);
        else
            n = -1;
    }
    if (img && n < 0 && x->why[0])
        fprintf(stderr, "inst: %s: %s\n", x->mod->mid, x->why);
    destroy(x);
    return n;
}

/* ------------------------------------------------------------------ the probe --- */
/* The child: one line a thing found, to descriptor 3 ("stage create", "ok", "p <index> <lock 0|1> <us>" ..); the
 * module's two texts on one line each after their length ("hier <bytes>\n=<text>\n"; their line breaks as spaces), so
 * nothing in them can look like a line of ours ("ok"). The host reads it all and judges */
int inst_probe_ms = 15000;                               /* to "ok" (a module may read its sounds) */
int inst_sweep_ms = 8000;                                /* .. then the parameters, as many as fit: the child ends it */
int inst_grace_ms = 12000;                               /* .. and one call more than that is a hang: refused */
#define TEXT_MAX 60000
#define PROBE_OUT (1 << 18)

static FILE *g_po;
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_po, fmt, ap);
    va_end(ap);
    fflush(g_po);
}
static void apply_counts(inst_mod_t *m, int k, long n)   /* a "max_param" answered n: the values are 0..n - 1 */
{
    fx_param_t *p = &m->fx.p[k];
    if (p->type != FXP_INT || n < 1)
        return;
    p->min = 0, p->max = n > 32768 ? 32767 : n - 1;
    p->def = p->def > p->max ? p->max : p->def < 0 ? 0 : p->def;
    p->lo = 0, p->hi = (float)p->max, p->dec = 0;
}
static void probe_note(inst_t *x, int n)                 /* played and let go (a drum machine's last pad now) */
{
    const uint8_t on[3] = { 0x90, (uint8_t)n, 100 }, off[3] = { 0x80, (uint8_t)n, 0 };
    int16_t blk[2 * INST_BLOCK];
    call_midi(x, on, 3);
    x->api->render_block(x->p, blk, INST_BLOCK);
    call_midi(x, off, 3);
    x->api->render_block(x->p, blk, INST_BLOCK);
}
/* two texts of a sound, the same but for how far a number with decimals is written out (Moog's state has 4, its values
 * 3: one set back as it says it is at most half of the last digit off, far less than a knob's step) */
static const char *a_number(const char *t, int *dec)     /* [-]digits[.digits] at t: its end, NULL none */
{
    *dec = 0;
    t += *t == '-';
    if (!isdigit((unsigned char)*t))
        return NULL;
    while (isdigit((unsigned char)*t))
        t++;
    if (*t == '.' && isdigit((unsigned char)t[1]))
        for (*dec = 1, t++; isdigit((unsigned char)*t);)
            t++;
    return t;
}
int inst_same_sound(const char *a, const char *b)
{
    while (*a && *b) {
        int da, db;
        const char *ea = a_number(a, &da), *eb = a_number(b, &db);
        if (ea && eb && da && db) {
            if (fabs(strtod(a, NULL) - strtod(b, NULL)) > 0.00051)
                return 0;
            a = ea, b = eb;
        } else if (ea && eb) {                           /* (a whole one, all of it: never part of a longer one) */
            if (ea - a != eb - b || memcmp(a, b, (size_t)(ea - a)))
                return 0;
            a = ea, b = eb;
        } else if (*a++ != *b++)
            return 0;
    }
    return *a == *b;
}
static int unanswered(inst_t *x, const fx_mod_t *f)      /* how many of its parameters it says no value for */
{
    char t[VTEXT];
    int k, n = 0;
    for (k = 0; k < f->np; k++)
        n += !inst_chooser(&f->p[k]) && call_get(x, f->p[k].key, t, sizeof t) <= 0;   /* (a file's: none chosen yet) */
    return n;
}
int inst_probe_main(const char *dir, const char *so)
{
    static inst_mod_t m;
    inst_t a, b;
    char err[200], why[160], t[VTEXT], *hier = NULL, *chain = NULL, *s0, *s1, *s2;
    int16_t blk[2 * INST_BLOCK];
    struct rlimit rl = { 0, 0 };
    struct rusage r0, r1;
    const uint8_t on[3] = { 0x90, 60, 100 }, off[3] = { 0x80, 60, 0 };
    const char *slash = strrchr(dir, '/');
    char parent[600];
    int i, k, n0, stable = 0, state_ok = 0, n;
    if (!(g_po = fdopen(3, "w")))
        return 9;
    setrlimit(RLIMIT_CORE, &rl);
#ifdef __linux__
    prctl(PR_SET_PDEATHSIG, SIGKILL);                    /* (a hung one does not outlive the host) */
    {   /* out of memory: this process is the one to end, not the host */
        FILE *f = fopen("/proc/self/oom_score_adj", "w");
        if (f)
            fputs("1000", f), fclose(f);
    }
#endif
    if (!slash || chdir("/") != 0)
        return 9;
    snprintf(parent, sizeof parent, "%.*s", (int)(slash - dir), dir);
    s0 = malloc(INST_STATE_MAX + 1), s1 = malloc(INST_STATE_MAX + 1), s2 = malloc(INST_STATE_MAX + 1);
    hier = malloc(TEXT_MAX + 1), chain = malloc(TEXT_MAX + 1);
    if (!s0 || !s1 || !s2 || !hier || !chain || scan_one(&m, parent, slash + 1, why, sizeof why) != 0)
        return 9;
    snprintf(m.fx.so, sizeof m.fx.so, "%s", so);
    core_view(&m);
    memset(&a, 0, sizeof a), memset(&b, 0, sizeof b);
    getrusage(RUSAGE_SELF, &r0);
    say("stage load\n");
    if (load(&m, err, sizeof err) != 0) {
        say("fail %s\n", err);
        return 1;
    }
    a.mod = b.mod = &m, a.api = b.api = m.api;
    say("stage create\n");
    if (!(a.p = a.api->create_instance(dir, NULL))) {
        say("fail create_instance gave nothing\n");
        return 1;
    }
    getrusage(RUSAGE_SELF, &r1);
    say("mem %ld\n", r1.ru_maxrss - r0.ru_maxrss);
    say("stage second\n");
    if (!(b.p = b.api->create_instance(dir, NULL))) {
        say("fail a second instance could not be made\n");
        return 1;
    }
    say("stage play\n");
    call_midi(&a, on, 3), call_midi(&b, on, 3);
    for (i = 0; i < 64; i++) {
        a.api->render_block(a.p, blk, INST_BLOCK);
        b.api->render_block(b.p, blk, INST_BLOCK);
        if (i == 32)
            call_midi(&a, off, 3), call_midi(&b, off, 3);
    }
    /* module.json lists none, or a list that is not its DSP's (Surge XT, Sample Slicer: no value for over half of it,
     * and their knobs do nothing): what the module says itself, when it has more of it */
    k = unanswered(&a, &m.fx);
    if (2 * k > m.fx.np || !m.fx.np) {
        fx_mod_t own = m.fx;
        say("stage pages\n");
        n = call_get(&a, "ui_hierarchy", hier, TEXT_MAX);
        if (n <= 0)
            hier[0] = 0;
        n = call_get(&a, "chain_params", chain, TEXT_MAX);
        if (n <= 0)
            chain[0] = 0;
        own.p = NULL, own.np = own.npg = 0;
        fx_plan_text(&own, hier[0] ? hier : NULL, chain[0] ? chain : NULL, FX_INST);
        clean_params(&own);
        if (own.np - unanswered(&a, &own) > m.fx.np - k || !m.fx.np) {
            fx_plan_free(&m.fx);
            m.fx = own;
            for (i = 0; hier[i]; i++)
                if (hier[i] == '\n' || hier[i] == '\r')
                    hier[i] = ' ';
            for (i = 0; chain[i]; i++)
                if (chain[i] == '\n' || chain[i] == '\r')
                    chain[i] = ' ';
            say("hier %zu\n=%s\nchain %zu\n=%s\n", strlen(hier), hier, strlen(chain), chain);
        } else
            fx_plan_free(&own);
    }
    for (k = 0; k < m.fx.np; k++)
        if (m.fx.p[k].maxp[0] && call_get(&a, m.fx.p[k].maxp, t, sizeof t) > 0) {
            say("count %d %ld\n", k, atol(t));
            apply_counts(&m, k, atol(t));
        }
    core_view(&m);
    say("stage state\n");
    /* its sound read, changed (every parameter that is no chooser and no button: one alone may be the one its state
     * does not bring back, and then all of the state would be given up), put into the other instance, which must not
     * still say a new instance's */
    n0 = call_get(&b, "state", s0, INST_STATE_MAX + 1);
    if (n0 == -2)
        say("statebig\n"), state_ok = 1;                 /* (it has one: too long to save as it is now) */
    else if (n0 > 0) {
        const uint64_t tc = now_ns();
        int changed = 0;
        for (k = 0; k < m.fx.np && (!changed || now_ns() - tc < 2000000000u); k++) {
            if ((changed && inst_chooser(&m.fx.p[k])) || m.imax[k] < 1 || call_get(&a, m.fx.p[k].key, t, sizeof t) <= 0)
                continue;
            i = unwire(&m, k, t);
            if (wire(&m, k, i == 0 ? m.imax[k] : 0, t, sizeof t) < 0)
                continue;
            call_set(&a, m.fx.p[k].key, t);
            changed = changed || (call_get(&a, "state", s1, INST_STATE_MAX + 1) > 0 && strcmp(s1, s0) != 0);
        }
        if (changed)
            changed = call_get(&a, "state", s1, INST_STATE_MAX + 1) > 0 && strcmp(s1, s0) != 0;
        if (!changed)
            state_ok = call_get(&a, "state", s1, INST_STATE_MAX + 1) > 0;   /* (nothing to tell them apart by) */
        if (state_ok || changed) {
            call_set(&b, "state", s1);
            for (i = 0; changed && !state_ok && i < 25; i++) {
                int j;
                state_ok = call_get(&b, "state", s2, INST_STATE_MAX + 1) > 0 && strcmp(s2, s0) != 0;
                for (j = 0; j < 4 && !state_ok; j++)
                    b.api->render_block(b.p, blk, INST_BLOCK);
                if (!state_ok)
                    ms_sleep(20);
            }
        }
    }
    for (i = 0; i < 16; i++) {
        a.api->render_block(a.p, blk, INST_BLOCK);
        b.api->render_block(b.p, blk, INST_BLOCK);
    }
    say("state %d %d\n", state_ok, n0);
    say("stage destroy\n");
    if (b.api->destroy_instance)
        b.api->destroy_instance(b.p);
    say("ok\n");
    /* which parameters may be locked: those that a set, notes, and a set back leave exactly as if nothing had been
     * (a lock and its free do that, at any step). One at a time, in two ways (far off with the notes 36 and 37, half
     * way with 60 and 61: a drum machine's pads):
     *   - it says the value it was given (a button says its old one again: what it did cannot be taken back);
     *   - while it is elsewhere no other parameter says anything else (else it chooses what they are: a pad, a page);
     *   - another note is played before it is set back, then the first again: one that is the last played pad's would
     *     be set back on the other pad, and that shows here;
     *   - then its own value, every other parameter's, and its "state" are what they were (all of them: a state need
     *     not have everything in it; what changes by itself or with the notes is left out).
     * Each timed, the best of its sets: over 1 ms it is slow. First each one at both its ends in an instance as it is
     * made (one may hold another to a limit that only its own default is past, and that does not come back: Granny's
     * quality and its density); a new instance after each that is not good. Then right before each one all the others
     * are moved off where they are: a new instance IS its first preset, so a preset set elsewhere and back would bring everything back and
     * look harmless. A preset among the ones moved sets some of them again, so a second pass tries the good ones once
     * more without moving the bad ones the first found (two such parameters cannot hide each other). Only what passed
     * all is said: a sweep cut short says nothing of the rest, and they have no locks */
    say("stage made again\n");
    if (a.api->destroy_instance)
        a.api->destroy_instance(a.p);
    if (!(a.p = a.api->create_instance(dir, NULL))) {
        say("fail a third instance could not be made\n");
        return 1;
    }
    {
        static int good[NP], wild[NP], first[NP];
        static uint32_t took[NP];
        static char all[NP][VTEXT];
        const uint64_t t0 = now_ns(), lim = (uint64_t)inst_sweep_ms * 1000000u;
        int pass, w;
        for (w = 0; w < 2; w++) {                        /* what the notes alone change, or time */
            probe_note(&a, 36 + 24 * w);
            for (k = 0; k < m.fx.np; k++)
                if (call_get(&a, m.fx.p[k].key, all[k], VTEXT) <= 0)
                    all[k][0] = 0;
            n0 = state_ok ? call_get(&a, "state", s0, INST_STATE_MAX + 1) : -1;
            probe_note(&a, 37 + 24 * w), probe_note(&a, 36 + 24 * w);
            for (k = 0; k < m.fx.np; k++) {
                if (call_get(&a, m.fx.p[k].key, t, VTEXT) <= 0)
                    t[0] = 0;
                wild[k] |= strcmp(t, all[k]) != 0;
            }
            stable = (w ? stable : 1) && n0 > 0 && call_get(&a, "state", s1, INST_STATE_MAX + 1) > 0 && !strcmp(s0, s1);
        }
        for (pass = 0; pass < 3; pass++) {
            if (pass < 2)                                /* (the second tries them all again: one the first refused is
                                                          * moved there like the rest; left where it is, all a pad
                                                          * picker's pads would look the same) */
                for (k = 0; k < m.fx.np; k++)
                    first[k] = pass ? good[k] : 1, good[k] = !wild[k];
            for (k = 0; k < m.fx.np && now_ns() - t0 < lim; k++) {   /* (out of time: the rest have no locks) */
                char own[VTEXT], v[VTEXT];
                int j, v0, to, r, ok = good[k];
                if (ok && (m.imax[k] < 1 || call_get(&a, m.fx.p[k].key, own, sizeof own) <= 0))
                    ok = 0;                              /* (it does not say its value: what would a lock go back to) */
                for (j = 0; pass && ok && j < m.fx.np; j++) {
                    if (j == k || !good[j] || m.imax[j] < 1 || took[j] > INST_SLOW_US ||
                        call_get(&a, m.fx.p[j].key, v, sizeof v) <= 0)
                        continue;
                    v0 = unwire(&m, j, v);
                    v0 = v0 < 0 ? 0 : v0;
                    if (wire(&m, j, (v0 + 1 + m.imax[j] * 3 / 8) % (m.imax[j] + 1), v, sizeof v) >= 0)
                        call_set(&a, m.fx.p[j].key, v);
                }
                for (w = 0; w < 2 && ok; w++) {
                    uint64_t t1, t2;
                    probe_note(&a, 36 + 24 * w);
                    for (j = 0; j < m.fx.np; j++)
                        if (call_get(&a, m.fx.p[j].key, all[j], VTEXT) <= 0)
                            all[j][0] = 0;
                    if (stable && call_get(&a, "state", s0, INST_STATE_MAX + 1) <= 0)
                        s0[0] = 0;
                    snprintf(own, sizeof own, "%s", all[k]);
                    v0 = own[0] ? unwire(&m, k, own) : -1;
                    to = !pass ? (w == 0 ? (v0 == 0 ? m.imax[k] : 0) : v0 == m.imax[k] ? 0 : m.imax[k])
                       : w == 0 || m.imax[k] < 3 ? (2 * v0 > m.imax[k] ? 0 : m.imax[k]) : (v0 + m.imax[k] / 2) % (m.imax[k] + 1);
                    if (v0 < 0 || to == v0 || wire(&m, k, to, v, sizeof v) < 0) {
                        ok = 0;
                        break;
                    }
                    say("stage its parameters: %s %s\n", m.fx.p[k].key, v);   /* (a crash or a hang says where) */
                    t1 = call_set(&a, m.fx.p[k].key, v);
                    for (i = 0; i < 2; i++)
                        a.api->render_block(a.p, blk, INST_BLOCK);
                    r = call_get(&a, m.fx.p[k].key, t, sizeof t) > 0 ? unwire(&m, k, t) : -1;
                    ok = r >= 0 && 2 * abs(r - to) <= abs(v0 - to);
                    for (j = 0; j < m.fx.np && ok; j++) {
                        if (call_get(&a, m.fx.p[j].key, t, sizeof t) <= 0)
                            t[0] = 0;
                        ok = j == k || wild[j] || !strcmp(t, all[j]);
                    }
                    probe_note(&a, 37 + 24 * w);
                    t2 = call_set(&a, m.fx.p[k].key, own);
                    took[k] = (uint32_t)((t1 < t2 ? t1 : t2) / 1000u);
                    probe_note(&a, 36 + 24 * w);
                    for (j = 0; j < m.fx.np && ok; j++) {
                        if (call_get(&a, m.fx.p[j].key, t, sizeof t) <= 0)
                            t[0] = 0;
                        ok = wild[j] || !strcmp(t, all[j]);
                    }
                    if (stable && ok)
                        ok = call_get(&a, "state", s1, INST_STATE_MAX + 1) > 0 && inst_same_sound(s0, s1);
                }
                if (!pass && good[k] && !ok) {           /* (what it did is not the next one's) */
                    say("stage made again after %s\n", m.fx.p[k].key);
                    if (a.api->destroy_instance)
                        a.api->destroy_instance(a.p);
                    if (!(a.p = a.api->create_instance(dir, NULL))) {
                        say("fail another instance could not be made\n");
                        return 1;
                    }
                }
                good[k] = ok;
                if (pass == 2 || !ok)                    /* (refused at once; good only after all three) */
                    say("p %d %d %u\n", k, ok && first[k], took[k]);
            }
        }
        for (k = 0; k < m.fx.np; k++)
            good[k] &= first[k];
        /* does its state bring all of it back? Its good ones moved, its state into a new one, the values compared */
        if (pass == 3 && now_ns() - t0 < lim && state_ok) {
            for (k = 0; k < m.fx.np; k++)
                if (good[k] && !inst_chooser(&m.fx.p[k]) && took[k] <= INST_SLOW_US &&
                    call_get(&a, m.fx.p[k].key, t, sizeof t) > 0 && (i = unwire(&m, k, t)) >= 0 &&
                    wire(&m, k, (i + 1 + m.imax[k] / 4) % (m.imax[k] + 1), t, sizeof t) >= 0)
                    call_set(&a, m.fx.p[k].key, t);
            for (i = 0; i < 4; i++)
                a.api->render_block(a.p, blk, INST_BLOCK);
            if (call_get(&a, "state", s0, INST_STATE_MAX + 1) > 0 && (b.p = b.api->create_instance(dir, NULL)) != NULL) {
                int lost = 1, j;
                call_set(&b, "state", s0);
                for (j = 0; j < 15 && lost; j++) {       /* (up to 300 ms: it may load on a thread of its own) */
                    for (i = 0; i < 4; i++)
                        b.api->render_block(b.p, blk, INST_BLOCK);
                    for (k = lost = 0; k < m.fx.np && !lost; k++) {
                        char u[VTEXT];
                        lost = good[k] && !wild[k] && !inst_chooser(&m.fx.p[k]) && call_get(&a, m.fx.p[k].key, t, sizeof t) > 0 &&
                               call_get(&b, m.fx.p[k].key, u, sizeof u) > 0 && strcmp(t, u);
                    }
                    if (lost)
                        ms_sleep(20);
                }
                say("lossy %d\n", lost);
            }
        }
    }
    say("end\n");
    _exit(0);                                            /* (its threads may still run: no teardown in this process) */
}

/* the host's side: the child run, its answer read and judged */
#ifndef PROBE_EXE
#define PROBE_EXE "/proc/self/exe"
#endif
static char *probe_run(inst_mod_t *m, size_t *len, int *status, int *hung)
{
    char exe[600], *argv[5], *out = malloc(PROBE_OUT + 1);
    posix_spawn_file_actions_t fa;
    int fd[2], okd = 0, st = 0, done = 0;
    uint64_t t0 = now_ns(), limit = (uint64_t)inst_probe_ms * 1000000u;
    size_t n = 0;
    ssize_t k = readlink("/proc/self/exe", exe, sizeof exe - 1);
    pid_t pid;
    *hung = 0, *status = -1, *len = 0;
    if (out)
        out[0] = 0;
    if (!out || k <= 0 || pipe2(fd, O_CLOEXEC) != 0) {
        free(out);
        return NULL;
    }
    exe[k] = 0;                                          /* (its name only: an update may have replaced this file, then
                                                          * the link ends in " (deleted)"; the link itself still runs) */
    argv[0] = exe, argv[1] = "--inst-probe", argv[2] = m->fx.dir, argv[3] = m->fx.so, argv[4] = NULL;
    posix_spawn_file_actions_init(&fa);
    /* only the pipe, as 3: the sockets, files and SPI device this process has open are closed in the child */
    if (fd[1] == 3)
        fcntl(3, F_SETFD, 0);
    else
        posix_spawn_file_actions_adddup2(&fa, fd[1], 3);
#ifdef __GLIBC__
#if __GLIBC_PREREQ(2, 34)
    posix_spawn_file_actions_addclosefrom_np(&fa, 4);
#endif
#endif
    if ((k = posix_spawn(&pid, PROBE_EXE, &fa, NULL, argv, environ)) != 0) {
        fprintf(stderr, "inst: the probe cannot start: %s\n", strerror((int)k));
        posix_spawn_file_actions_destroy(&fa);
        close(fd[0]), close(fd[1]);
        free(out);
        return NULL;
    }
    posix_spawn_file_actions_destroy(&fa);
    close(fd[1]);
    while (!done) {
        struct pollfd pf = { fd[0], POLLIN, 0 };
        const uint64_t el = now_ns() - t0;
        ssize_t r;
        if (el >= limit) {
            *hung = 1;                                   /* (the sweep ends itself: past "ok" too one call hung) */
            kill(pid, SIGKILL);
            break;
        }
        if (poll(&pf, 1, 50) <= 0)
            continue;
        r = read(fd[0], out + n, PROBE_OUT - n);
        if (r <= 0 || n + (size_t)r >= PROBE_OUT)
            done = 1;
        if (r > 0)
            n += (size_t)r;
        out[n] = 0;
        if (!okd && (strstr(out, "\nok\n"))) {
            okd = 1;
            t0 = now_ns(), limit = (uint64_t)(inst_sweep_ms + inst_grace_ms) * 1000000u;
        }
    }
    close(fd[0]);
    if (done) {                                          /* (its end closed: it is gone, or has a second to go) */
        int i;
        for (i = 0; i < 100; i++) {
            if (waitpid(pid, &st, WNOHANG) != 0)
                break;
            ms_sleep(10);
        }
        if (i == 100)
            kill(pid, SIGKILL), waitpid(pid, &st, 0);
    } else
        waitpid(pid, &st, 0);
    *status = st, *len = n;
    return out;
}
static char *text_after(char *out, const char *tag, size_t len)   /* "tag <bytes>\n=<text>": the text, malloc'd */
{
    char *p = strstr(out, tag), *e, *t;
    unsigned long n;
    if (!p)
        return NULL;
    n = strtoul(p + strlen(tag), &e, 10);
    if (*e != '\n' || e[1] != '=' || n == 0 || n > TEXT_MAX || (size_t)(e + 2 - out) + n > len || !(t = malloc(n + 1)))
        return NULL;
    memcpy(t, e + 2, n);
    t[n] = 0;
    return t;
}
static int probe(inst_mod_t *m, char *err, size_t cap)
{
    char *out, *line, *save = NULL, *ok, *hier, *chain, stage[140] = "start";
    size_t len;
    int st, hung, k;
    if (m->probed) {
        snprintf(err, cap, "%s", m->why);
        return m->probed > 0 ? 0 : -1;
    }
    out = probe_run(m, &len, &st, &hung);
    if (!out) {                                          /* (no child can be made: never run untried) */
        snprintf(err, cap, "%s could not be tried: refused", m->mid);
        return -1;                                       /* (not marked: tried again when asked again) */
    }
    /* passed: its success line, its last line, an exit of 0 and nothing cut short; anything else is refused (a signal,
     * another exit, a hang, an exit of 0 from inside the module), in the sweep too */
    ok = strstr(out, "\nok\n");
    if (ok && (hung || !WIFEXITED(st) || WEXITSTATUS(st) != 0 || len < 5 || memcmp(out + len - 5, "\nend\n", 5))) {
        ok = NULL;
    }
    if (!ok) {
        char *p = out, *f = strstr(out, "\nfail ");
        if (!strncmp(out, "stage ", 6))
            snprintf(stage, sizeof stage, "%.*s", (int)strcspn(out + 6, "\n"), out + 6);
        while ((p = strstr(p, "\nstage ")) != NULL)      /* (a line of its own: never in the module's texts) */
            snprintf(stage, sizeof stage, "%.*s", (int)strcspn(p + 7, "\n"), p + 7), p += 7;
        if (hung)
            snprintf(m->why, sizeof m->why, "%s hung as it was tried (%s)", m->mid, stage);
        else if (f)
            snprintf(m->why, sizeof m->why, "%.*s", (int)strcspn(f + 6, "\n") > 150 ? 150 : (int)strcspn(f + 6, "\n"), f + 6);
        else if (WIFSIGNALED(st))
            snprintf(m->why, sizeof m->why, "%s crashed as it was tried (%s, signal %d)", m->mid, stage, WTERMSIG(st));
        else
            snprintf(m->why, sizeof m->why, "%s stopped as it was tried (%s, exit %d)", m->mid, stage,
                     WIFEXITED(st) ? WEXITSTATUS(st) : -1);
        m->probed = -1;
        snprintf(err, cap, "%s", m->why);
        free(out);
        return -1;
    }
    /* what it says of itself (module.json lists nothing, or not what its DSP has: the child sends it only then):
     * planned as any other, before its parameters' lines */
    hier = text_after(out, "\nhier ", len), chain = text_after(out, "\nchain ", len);
    if (hier || chain) {
        fx_plan_free(&m->fx);
        fx_plan_text(&m->fx, hier, chain, FX_INST);
        clean_params(&m->fx);
    }
    for (line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
        long v;
        int l;
        unsigned long long us;
        if (sscanf(line, "mem %ld", &v) == 1)
            m->need_kb = v < 0 ? 0 : v;
        else if (sscanf(line, "count %d %ld", &k, &v) == 2 && k >= 0 && k < m->fx.np)
            apply_counts(m, k, v);
        else if (sscanf(line, "state %d", &l) == 1)
            m->state_ok = l == 1;
        else if (sscanf(line, "lossy %d", &l) == 1)
            m->lossy = l == 1;
        else if (sscanf(line, "p %d %d %llu", &k, &l, &us) == 3 && k >= 0 && k < m->fx.np) {
            m->back_ok[k] = l == 1;
            m->save_ok[k] = l == 1 && us <= INST_SLOW_US && !is_slow(m, k) && !inst_chooser(&m->fx.p[k]);
            m->lock_ok[k] = m->save_ok[k] && !inst_risky(&m->fx.p[k]);
            if (us > INST_SLOW_US)
                __atomic_store_n(&m->slow[k], 1, __ATOMIC_RELAXED);
        }
    }
    free(hier), free(chain), free(out);
    core_view(m);
    m->probed = 1;
    m->why[0] = 0;
    return 0;
}
