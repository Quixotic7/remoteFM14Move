/* SPDX-License-Identifier: MPL-2.0 */
/* The images on disk (src/keep.c under src/storage.c): the owner's sounds, a firmware's and an instrument's, are never
 * lost and never given to the wrong one. The real storage thread, its real jobs, real files compared byte for byte; the
 * test instruments are real, the firmware objects are stubs (nothing here runs one: what it is given is compared).
 *   1. every operation that changes images, stopped after EVERY file step (rename, unlink, link, write, a file made),
 *      then a start: all old or all new, every image beside its own .json, every other file as it was;
 *   2. the same with the disk full from every step on (writes; then every new file and link; then only fsync);
 *   3. every load of something that is not its own, not whole or not readable, then the save that follows it.
 * Every "run" is a process of its own (fork), as a host's. tests/inst_store_test.sh builds it: -Wl,--wrap puts the
 * file calls through here. An image says whose it is in its own bytes, so a wrong pair is always seen. */
#define _GNU_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#include "fsvc.h"
#include "catalog.h"
#include "fwrt.h"
#include "inst.h"
#include "keep.h"
#include "projmem.h"
#include "storage.h"
#include "rfm1cs/store.h"

/* ---- shared with every child */
static struct shared { int n, fail, steps, hit; } *G;
#define CHECK(c, ...)                                                                                               \
    do {                                                                                                            \
        const int c_ = !!(c);                                                                                       \
        G->n++;                                                                                                     \
        printf(c_ ? "  ok    " : "  FAIL  ");                                                                       \
        G->fail += !c_;                                                                                             \
        printf(__VA_ARGS__);                                                                                        \
        putchar('\n');                                                                                              \
        fflush(stdout);                                                                                             \
    } while (0)

/* ---- the file calls (--wrap) */
static volatile int T_on, T_cut, T_full, T_mode;          /* T_cut, T_full: -1 never */
static const char *T_rd = "";                             /* a path with this in it cannot be read */
#define CUT_EXIT 77
static int step(void)                                     /* before one: its number; stopped when it is the one */
{
    if (!T_on)
        return -1;
    if (T_cut >= 0 && G->steps >= T_cut)
        _exit(CUT_EXIT);
    return G->steps++;
}
static int full(int s, int mode)
{
    if (s < 0 || T_full < 0 || s < T_full || (T_mode & mode) == 0)
        return 0;
    G->hit++;
    errno = ENOSPC;
    return 1;
}
int __real_rename(const char *a, const char *b);
int __real_unlink(const char *a);
int __real_link(const char *a, const char *b);
ssize_t __real_write(int fd, const void *b, size_t n);
ssize_t __real_read(int fd, void *b, size_t n);
int __real_open(const char *p, int f, ...);
int __real_fsync(int fd);
FILE *__real_fopen(const char *p, const char *m);
int __wrap_rename(const char *a, const char *b) { step(); return __real_rename(a, b); }
int __wrap_unlink(const char *a) { step(); return __real_unlink(a); }
int __wrap_link(const char *a, const char *b) { return full(step(), 2) ? -1 : __real_link(a, b); }
ssize_t __wrap_write(int fd, const void *b, size_t n)
{
    const int s = fd > 2 ? step() : -1;
    if (full(s, 1)) {
        errno = ENOSPC;
        return n > 8 && s == T_full ? __real_write(fd, b, 8) : -1;   /* (a part of it first) */
    }
    return __real_write(fd, b, n);
}
int __wrap_open(const char *p, int f, ...)
{
    va_list ap;
    int m;
    va_start(ap, f);
    m = va_arg(ap, int);
    va_end(ap);
    if ((f & O_CREAT) && full(step(), 2))
        return -1;
    return __real_open(p, f, m);
}
int __wrap_fsync(int fd)
{
    struct stat st;
    if (T_on && T_full >= 0 && (T_mode & 4) && G->steps >= T_full && fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
        G->hit++;
        if (ftruncate(fd, (off_t)(st.st_size / 2)))      /* (what was not synced is not on the disk) */
            _exit(6);
        errno = ENOSPC;
        return -1;
    }
    return __real_fsync(fd);
}
ssize_t __wrap_read(int fd, void *b, size_t n)
{
    char l[64], p[1024];
    ssize_t k;
    if (T_rd[0]) {
        snprintf(l, sizeof l, "/proc/self/fd/%d", fd);
        if ((k = readlink(l, p, sizeof p - 1)) > 0 && (p[k] = 0, strstr(p, T_rd))) {
            G->hit++;
            errno = EIO;
            return -1;
        }
    }
    return __real_read(fd, b, n);
}
FILE *__wrap_fopen(const char *p, const char *m)
{
    if (T_rd[0] && strstr(p, T_rd)) {
        G->hit++;
        errno = EIO;
        return NULL;
    }
    return __real_fopen(p, m);
}

/* ---- what storage.c calls and this test does not have */
static rfm1m_t VT = { .sha256 = "0000" };
static fw_obj_t OBJ = { .vt = &VT };
static fw_inst_t PRE;
fw_obj_t *fw_obj_open(const char *p, char *e, size_t c) { (void)p, (void)e, (void)c; return &OBJ; }
void fw_obj_close(fw_obj_t *o) { (void)o; }
fw_inst_t *fw_instantiate(fw_obj_t *o) { (void)o; return &PRE; }
const char *fw_inst_why(void) { return ""; }
void fw_inst_free(fw_inst_t *p) { (void)p; }
long fw_mem_free_mb(void) { return 1000; }
void fsvc_set_root(const char *r) { (void)r; }
void fsvc_set_dispatch(void (*d)(void *)) { (void)d; }
void fsvc_serve(void *io) { (void)io; }
void cat_cancel(void) {}
cat_t *cat_build(const char *keep) { (void)keep; return NULL; }
int cat_fetch_index(uint32_t h, int *c, char *e, int n) { (void)h, (void)c, (void)e, (void)n; return -1; }
int cat_download(const char *id, const char *f, uint64_t t, void (*p)(void *, int), void *x, char *e, int n)
{
    (void)id, (void)f, (void)t, (void)p, (void)x, (void)e, (void)n;
    return -1;
}

/* ---- files and images */
static char R[256];                                       /* the root of this run */
static inst_lib_t *L;
typedef struct { uint8_t *b; size_t n; } img_t;
static img_t inst(const char *id, int level)              /* an instrument's (testsine's: its level says which) */
{
    char t[128];
    img_t o;
    if (strcmp(id, "sw-testsine"))
        snprintf(t, sizeof t, "v0=%d\nv1=0\nv2=0\n", level);
    else
        snprintf(t, sizeof t, "{\"level\":0.%05d,\"tone\":0.00000,\"wave\":1,\"preset\":0,\"slowp\":0}", level);
    o.b = malloc(INST_HDR + strlen(t) + 1);
    o.n = inst_img_make(o.b, id, strcmp(id, "sw-testsine") ? INST_K_PARAMS : INST_K_STATE, t, (uint32_t)strlen(t));
    return o;
}
static img_t fw(const char *id, int tag)                  /* a firmware's */
{
    img_t o;
    o.n = 4096, o.b = malloc(o.n);
    memset(o.b, 0xFF, o.n);
    snprintf((char *)o.b, 64, "FW:%s:%d", id, tag);
    return o;
}
static void whose(const uint8_t *b, size_t n, char id[40])
{
    const char *e;
    id[0] = 0;
    if (inst_img_is(b, n) && n > 48)
        snprintf(id, 40, "%.31s", (const char *)b + 16);
    else if (n > 8 && !memcmp(b, "FW:", 3) && (e = strchr((const char *)b + 3, ':')) && e - (const char *)b < 40)
        snprintf(id, 40, "%.*s", (int)(e - (const char *)b - 3), (const char *)b + 3);
}
static char *P(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static char *P(const char *fmt, ...)                      /* a path under the root (a ring of them) */
{
    static char ring[16][600];
    static int k;
    char *o = ring[k++ & 15];
    int n = snprintf(o, 600, "%s/", R);
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(o + n, 600 - (size_t)n, fmt, ap);
    va_end(ap);
    return o;
}
static void put(const char *p, const void *b, size_t n)
{
    char d[700], *s;
    FILE *f;
    snprintf(d, sizeof d, "%s", p);
    if ((s = strrchr(d, '/')))
        *s = 0, st_mkdirs(d);
    if (!(f = fopen(p, "wb")) || fwrite(b, 1, n, f) != n)
        printf("  FAIL  cannot make %s\n", p), exit(1);
    fclose(f);
}
static void puts_(const char *p, const char *t) { put(p, t, strlen(t)); }
static char *js(const char *id) { static char t[4][96]; static int k; char *o = t[k++ & 3]; snprintf(o, 96, "{\"id\":\"%s\",\"version\":\"1\"}\n", id); return o; }
static void put_img(const char *bin, img_t m, const char *id, const char *mem)   /* (id NULL: no .json) */
{
    char p[700];
    put(bin, m.b, m.n);
    pm_json_path(p, sizeof p, bin);
    if (id) {
        char *t = pm_json_hash(js(id), m.b, (uint32_t)m.n);
        puts_(p, t), free(t);
    }
    snprintf(p, sizeof p, "%.*s.mem", (int)strlen(bin) - 4, bin);
    if (mem)
        puts_(p, mem);
}
static uint8_t *get(const char *p, size_t *n)
{
    FILE *f = __real_fopen(p, "rb");
    uint8_t *b;
    long l;
    *n = 0;
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END), l = ftell(f), rewind(f);
    b = malloc((size_t)l + 1);
    *n = fread(b, 1, (size_t)l, f), b[*n] = 0;
    fclose(f);
    return b;
}
static int is(const char *p, img_t m)                     /* the file is exactly these bytes */
{
    size_t n;
    uint8_t *b = get(p, &n);
    const int r = b && n == m.n && !memcmp(b, m.b, n);
    free(b);
    return r;
}
static int exists(const char *p) { struct stat st; return lstat(p, &st) == 0; }
static int has(const char *p, const char *t) { size_t n; uint8_t *b = get(p, &n); const int r = b && memmem(b, n, t, strlen(t)); free(b); return r; }

/* ---- everything under the root, to compare (a project's file as its blob alone: it has the time it was saved) */
typedef struct { char name[200]; uint8_t *b; size_t n; } ent_t;
typedef struct { ent_t e[400]; int n; } dump_t;
static void dump_in(dump_t *d, const char *rel)
{
    char p[900];
    DIR *x;
    struct dirent *de;
    snprintf(p, sizeof p, "%s/%s", R, rel);
    if (!(x = opendir(p)))
        return;
    while ((de = readdir(x))) {
        char r2[500];
        struct stat st;
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        snprintf(r2, sizeof r2, "%s%s%s", rel, rel[0] ? "/" : "", de->d_name);
        snprintf(p, sizeof p, "%s/%s", R, r2);
        if (lstat(p, &st))
            continue;
        if (S_ISDIR(st.st_mode))
            dump_in(d, r2);
        else if (d->n < 400) {
            ent_t *e = &d->e[d->n++];
            snprintf(e->name, sizeof e->name, "%s", r2);
            e->b = get(p, &e->n);
            if (strstr(r2, ".rfmmove")) {
                rfm1cs_file_entry_t fe[RFM1CS_SLOTS];
                if (rfm1cs_file_unpack(e->b, (uint32_t)e->n, NULL, fe, NULL) >= 1) {
                    e->n = fe[0].len;
                    memmove(e->b, fe[0].bytes, e->n);
                }
            }
        }
    }
    closedir(x);
}
static dump_t *dump(void) { dump_t *d = calloc(1, sizeof *d); dump_in(d, ""); return d; }
static void dump_free(dump_t *d) { int i; for (i = 0; i < d->n; i++) free(d->e[i].b); free(d); }
static const ent_t *find(const dump_t *d, const char *name) { int i; for (i = 0; i < d->n; i++) if (!strcmp(d->e[i].name, name)) return &d->e[i]; return NULL; }
static int in(const char *name, const char *const *pre)   /* it starts with one of them */
{
    for (; pre && *pre; pre++)
        if (!strncmp(name, *pre, strlen(*pre)))
            return 1;
    return 0;
}
/* a and b have the same files with those names (pre NULL: all but `but`): else the first that differs */
static const char *differ(const dump_t *a, const dump_t *b, const char *const *pre, const char *const *but)
{
    int k, i;
    for (k = 0; k < 2; k++) {
        const dump_t *x = k ? b : a, *y = k ? a : b;
        for (i = 0; i < x->n; i++) {
            const ent_t *e = &x->e[i], *f;
            const size_t l = strlen(e->name);
            if ((pre && !in(e->name, pre)) || (but && in(e->name, but)) ||
                (l > 4 && !strcmp(e->name + l - 4, ".tmp")))   /* (a file being made: never read, made again by the next) */
                continue;
            f = find(y, e->name);
            if (!f || f->n != e->n || memcmp(f->b, e->b, e->n))
                return e->name;
        }
    }
    return NULL;
}
/* every image with a .json beside it is that .json's (a kept one's too): else its name */
static const char *mixed(const dump_t *d)
{
    int i;
    for (i = 0; i < d->n; i++) {
        const ent_t *e = &d->e[i], *j;
        char n[230], id[40], want[64];
        const char *k = strstr(e->name, ".bin");
        if (!k || (k[4] && (strncmp(k, ".bin.kept-", 10) || k[11])))
            continue;
        if (k[4])
            snprintf(n, sizeof n, "%s.json", e->name);
        else
            snprintf(n, sizeof n, "%.*s.json", (int)(k - e->name), e->name);
        whose(e->b, e->n, id);
        if (!(j = find(d, n)))
            continue;
        snprintf(want, sizeof want, "\"id\":\"%s\"", id);
        if (!id[0] || !strstr((const char *)j->b, want))
            return e->name;
    }
    return NULL;
}
static const char *left(const dump_t *d)                  /* something half done is still there after a start */
{
    int i;
    for (i = 0; i < d->n; i++)
        if (strstr(d->e[i].name, "/.undo-"))
            return d->e[i].name;
    return NULL;
}

/* ---- jobs */
static st_job_t *job(st_job_t *j)                         /* done; its result (NULL: it has none) */
{
    const int kind = j->kind;
    st_job_t *r, *mine = NULL;
    int end = 0;
    st_post(j);
    st_post(st_job_new(J_SYNC));
    while (!end) {
        if (!(r = st_take())) {
            usleep(100);
            continue;
        }
        end = r->kind == J_SYNC;
        if (r->kind == kind && !mine && !end)
            mine = r;
        else
            st_job_free(r);
    }
    return mine;
}
static void setb(st_job_t *j, img_t m) { j->data = malloc(m.n), memcpy(j->data, m.b, m.n), j->len = (uint32_t)m.n; }
static st_job_t *mk(int kind, const char *id, int index)
{
    st_job_t *j = st_job_new(kind);
    snprintf(j->id, sizeof j->id, "%s", id);
    j->index = index;
    if (inst_id(id) && kind != J_STATE_SAVE && kind != J_STATE_COPY && kind != J_STATE_DELETE)
        j->imod = inst_find(L, id);
    return j;
}
static void w(const char *to, const char *to2, img_t m, const char *id, int act)   /* the engine's save */
{
    st_job_t *j = st_job_new(J_WRITE);
    snprintf(j->path, sizeof j->path, "%s", to);
    snprintf(j->aux_path, sizeof j->aux_path, "%s", to2 ? to2 : "");
    setb(j, m), j->text = strdup(js(id)), j->act = act;
    job(j);
}
static void project(int act, int slot, const uint8_t *b, uint32_t n)
{
    st_job_t *j = st_job_new(J_PROJECT);
    j->act = act, j->index = slot;
    if (n)
        j->data = malloc(n), memcpy(j->data, b, n), j->len = n;
    job(j);
}

/* ---- what every run starts with */
#define PR(p, f) "move/projects/move-project-0" #p "." f
static uint8_t B1[RFM_MOVE_PROJECT_MAX], B2[RFM_MOVE_PROJECT_MAX], B3[RFM_MOVE_PROJECT_MAX];
static int N1, N2, N3;
static void act_(void *c, const rfm_move_act_t *a) { (void)c, (void)a; }
static int blob(uint8_t *b, const char *i1, const char *i2, const char *i3, int bpm)
{
    static rfm_move_t m;
    const char *ids[RFM_MOVE_FW_SLOTS];
    int n;
    ids[0] = i1, ids[1] = i2, ids[2] = i3;
    rfm_move_init(&m, NULL, act_, NULL);
    rfm_move_fw_caps(&m, RFM_MOVE_CAPS_ALL | RFM_MOVE_CAP_PROJFW | RFM_MOVE_CAP_INST);
    rfm_move_fw_slots(&m, ids);
    rfm_move_seq_set_bpm(&m, bpm * 10);
    n = rfm_move_project_save(&m, b, RFM_MOVE_PROJECT_MAX);
    if (n <= 0)
        printf("  FAIL  no project\n"), exit(1);
    return n;
}
static void put_blob(int p, const uint8_t *b, int n, const char *path)
{
    static uint8_t f[RFM1CS_FILE_HEAD + RFM1CS_FILE_ENTRY + RFM_MOVE_PROJECT_MAX];
    rfm1cs_file_entry_t e = { .slot = p, .saved = 1, .bytes = b, .len = (uint32_t)n };
    const uint32_t k = rfm1cs_file_pack(&e, 1, RFM1CS_FILE_ONE, f, sizeof f);
    put(path, f, k);
}
static void fixture(void)
{
    put_blob(0, B1, N1, P("move/projects/move-project-01.rfmmove"));
    put_img(P(PR(1, "fw1.bin")), inst("sw-testsine", 11000), "sw-testsine", NULL);
    put_img(P(PR(1, "fw2.bin")), fw("felucca", 12), "felucca", "mem of 12");
    puts_(P(PR(1, "fx.json")), "{\"fx\":1}");
    put_blob(1, B2, N2, P("move/projects/move-project-02.rfmmove"));
    put_img(P(PR(2, "fw1.bin")), inst("sw-testsine", 21000), "sw-testsine", NULL);
    put_img(P(PR(2, "fw3.bin")), fw("ripple", 23), "ripple", "mem of 23");
    puts_(P(PR(2, "fx.json")), "{\"fx\":2}");
    put_img(P("states/sw-testsine/flash.bin"), inst("sw-testsine", 90000), "sw-testsine", NULL);
    put_img(P("states/sw-testsine/state-03.bin"), inst("sw-testsine", 93000), "sw-testsine", NULL);
    put_img(P("states/sw-testsine/state-04.bin"), inst("sw-testsine", 94000), "sw-testsine", NULL);
    put_img(P("states/sw-testpars/flash.bin"), inst("sw-testpars", 70), "sw-testpars", NULL);
    put_img(P("states/felucca/flash.bin"), fw("felucca", 90), "felucca", NULL);
    put_img(P("states/felucca/state-03.bin"), fw("felucca", 93), "felucca", "mem of 93");
    put_img(P("states/felucca/state-04.bin"), fw("felucca", 94), "felucca", "mem of 94");
    put_img(P("states/ripple/flash.bin"), fw("ripple", 80), "ripple", NULL);
    /* what a page sent (web.c's hidden folders) */
    put_blob(1, B3, N3, P(".up/proj/p.rfmmove"));
    put_img(P(".up/proj/p.fw1.bin"), inst("sw-testpars", 71), "sw-testpars", NULL);
    put_img(P(".up/proj/p.fw2.bin"), fw("felucca", 72), "felucca", "mem of 72");
    puts_(P(".up/proj/p.fx.json"), "{\"fx\":7}");
    put_img(P(".up/fw/s.bin"), fw("felucca", 73), "felucca", "mem of 73");
    put_img(P(".up/inst/s.bin"), inst("sw-testsine", 74000), "sw-testsine", NULL);
}
static char BASE[200];
static int g_run;
static void fresh(void (*extra)(void))
{
    snprintf(R, sizeof R, "%s/r%d", BASE, g_run++);
    st_mkdirs(R);
    fixture();
    if (extra)
        extra();
}
static void drop_root(void)                               /* (only ever a folder this test made under its own) */
{
    dump_t *d = dump();
    int i;
    for (i = 0; i < d->n; i++)
        __real_unlink(P("%s", d->e[i].name));
    dump_free(d);
}
/* a run of the host's storage: what was before (setup), then the operation with its trouble. Returns its exit */
static int run(void (*setup)(void), void (*op)(void), int cut, int full_, int mode);
static int restart(int cut)                               /* a start (st_init's recovery) that is stopped too */
{
    int st;
    pid_t pid;
    fflush(stdout);
    G->steps = 0;
    if ((pid = fork()) == 0) {
        if (!freopen("/dev/null", "w", stderr))
            _exit(9);
        T_cut = cut, T_on = 1;
        _exit(st_init(R) == 0 ? 0 : 9);
    }
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1000 + WTERMSIG(st);
}
static int run(void (*setup)(void), void (*op)(void), int cut, int full_, int mode)
{
    int st;
    pid_t pid;
    fflush(stdout);
    G->steps = G->hit = 0;
    if ((pid = fork()) == 0) {
        uint8_t *b;
        uint32_t n, used;
        T_cut = T_full = -1;
        if (!freopen("/dev/null", "w", stderr) || st_init(R) != 0)
            _exit(9);
        used = st_projects_scan(-1, &b, &n);
        if (st_worker_start(used) != 0)
            _exit(9);
        if (setup)
            setup();
        T_cut = cut, T_full = full_, T_mode = mode, T_on = 1;
        if (op)
            op();
        T_on = 0;
        st_worker_stop();
        fflush(stdout);
        _exit(0);
    }
    waitpid(pid, &st, 0);
    return WIFEXITED(st) ? WEXITSTATUS(st) : 1000 + WTERMSIG(st);
}

/* ================================================================ 1 and 2: every step, every full disk */
static void s_copy1(void) { project(RFM_MOVE_ACT_PROJECT_COPY, 0, NULL, 0); }
static void s_copy2(void) { project(RFM_MOVE_ACT_PROJECT_COPY, 1, NULL, 0); }
static void o_delete(void) { project(RFM_MOVE_ACT_PROJECT_DELETE, 0, NULL, 0); }
static void o_cut(void) { project(RFM_MOVE_ACT_PROJECT_CUT, 0, NULL, 0); }
static void o_copy(void) { project(RFM_MOVE_ACT_PROJECT_COPY, 0, NULL, 0); }
static void o_paste2(void) { project(RFM_MOVE_ACT_PROJECT_PASTE, 1, NULL, 0); }
static void o_paste3(void) { project(RFM_MOVE_ACT_PROJECT_PASTE, 2, NULL, 0); }
static void o_save(void) { project(RFM_MOVE_ACT_PROJECT_SAVE, 0, B3 + 0, 0), project(RFM_MOVE_ACT_PROJECT_SAVE, 0, B2, (uint32_t)N2); }
static void o_dup(void) { st_job_t *j = st_job_new(J_PROJECT_DUP); j->index = 0, j->value = 2; st_job_free(job(j)); }
static void o_import(void) { st_job_t *j = st_job_new(J_PROJECT_IMPORT); j->index = 1; snprintf(j->path, sizeof j->path, "%s", P(".up/proj")); st_job_free(job(j)); }
static void o_ssave_i(void) { st_job_t *j = mk(J_STATE_SAVE, "sw-testsine", 3); setb(j, inst("sw-testsine", 33000)); j->text = strdup(js("sw-testsine")); st_job_free(job(j)); }
static void o_ssave_f(void) { st_job_t *j = mk(J_STATE_SAVE, "felucca", 3); setb(j, fw("felucca", 33)); j->text = strdup(js("felucca")); st_job_free(job(j)); }
static void s_scopy_i(void) { st_job_free(job(mk(J_STATE_COPY, "sw-testsine", 4))); }
static void s_scopy_f(void) { st_job_free(job(mk(J_STATE_COPY, "felucca", 4))); }
static void o_spaste_i(void) { st_job_t *j = mk(J_STATE_PASTE, "sw-testsine", 3); j->text = strdup(js("sw-testsine")); st_job_free(job(j)); }
static void o_spaste_f(void) { st_job_t *j = mk(J_STATE_PASTE, "felucca", 3); j->text = strdup(js("felucca")); st_job_free(job(j)); }
static void imp(const char *id, const char *from, int k) { st_job_t *j = mk(J_STATE_IMPORT, id, k); snprintf(j->path, sizeof j->path, "%s", P("%s", from)); st_job_free(job(j)); }
static void o_simp_i(void) { imp("sw-testsine", ".up/inst", 3); }
static void o_simp_f(void) { imp("felucca", ".up/fw", 3); }
static void o_simp_new(void) { imp("felucca", ".up/fw", 9); }
static void o_sdel_i(void) { st_job_free(job(mk(J_STATE_DELETE, "sw-testsine", 3))); }
static void o_sdel_f(void) { st_job_free(job(mk(J_STATE_DELETE, "felucca", 3))); }
static void o_w_same(void) { w(P("states/sw-testsine/flash.bin"), P(PR(1, "fw1.bin")), inst("sw-testsine", 55000), "sw-testsine", 2); }
static void o_w_i2f(void) { w(P(PR(1, "fw1.bin")), NULL, fw("ripple", 56), "ripple", 1); }
static void o_w_f2i(void) { w(P(PR(1, "fw2.bin")), NULL, inst("sw-testpars", 57), "sw-testpars", 1); }
static void o_w_f2f(void) { w(P(PR(1, "fw2.bin")), NULL, fw("ripple", 58), "ripple", 1); }
/* something of another's where its own should be: a load that meets it, then the first save over it */
static void x_fwin(void) { put_img(P(PR(1, "fw1.bin")), fw("felucca", 66), "felucca", "mem of 66"); }
static void s_meet(void)
{
    st_job_t *j = mk(J_PFW_OPEN, "sw-testsine", 0), *r;
    snprintf(j->aux_path, sizeof j->aux_path, "%s", P(PR(1, "fw1.bin")));
    r = job(j);
    if (r && r->ptr)
        _exit(8);
    st_job_free(r);
}
static void o_after(void) { w(P(PR(1, "fw1.bin")), P("states/sw-testsine/flash.bin"), inst("sw-testsine", 59000), "sw-testsine", 1); }

typedef struct {
    const char *name;
    void (*extra)(void), (*setup)(void), (*op)(void);
    const char *pre[4];                                   /* the files it changes together: all old or all new */
    const char *also[4];                                  /* others it may change: each old or new by itself, a kept one
                                                           * beside them */
} op_t;
static const op_t OPS[] = {
    { "a project deleted", NULL, NULL, o_delete, { PR(1, "") }, { "move/projects/.clip" } },
    { "a project cut", NULL, s_copy2, o_cut, { PR(1, "") }, { "move/projects/.clip" } },
    { "a project copied", NULL, s_copy2, o_copy, { PR(1, "") }, { "move/projects/.clip" } },
    { "a project pasted over another", NULL, s_copy1, o_paste2, { PR(2, "") }, { "move/projects/.clip" } },
    { "a project pasted into an empty slot", NULL, s_copy1, o_paste3, { PR(3, "") }, { "move/projects/.clip" } },
    { "a project duplicated", NULL, NULL, o_dup, { PR(3, "") }, { NULL } },
    { "a project imported over another", NULL, NULL, o_import, { PR(2, "") }, { ".up/proj" } },
    { "a project saved without a slot it had", NULL, NULL, o_save, { PR(1, "rfmmove") }, { PR(1, "fw") } },
    { "an instrument's state saved over", NULL, NULL, o_ssave_i, { NULL }, { "states/sw-testsine/state-03" } },
    { "a firmware's state saved over", NULL, NULL, o_ssave_f, { NULL }, { "states/felucca/state-03" } },
    { "an instrument's state pasted over", NULL, s_scopy_i, o_spaste_i, { NULL }, { "states/sw-testsine/state-03" } },
    { "a firmware's state pasted over", NULL, s_scopy_f, o_spaste_f, { NULL }, { "states/felucca/state-03" } },
    { "an instrument's state imported over", NULL, NULL, o_simp_i, { NULL }, { "states/sw-testsine/state-03" } },
    { "a firmware's state imported over", NULL, NULL, o_simp_f, { NULL }, { "states/felucca/state-03", ".up/fw" } },
    { "a firmware's state imported, none there", NULL, NULL, o_simp_new, { NULL }, { "states/felucca/state-09", ".up/fw" } },
    { "an instrument's state deleted", NULL, NULL, o_sdel_i, { NULL }, { "states/sw-testsine/state-03" } },
    { "a firmware's state deleted", NULL, NULL, o_sdel_f, { NULL }, { "states/felucca/state-03" } },
    { "an instrument's save, two files", NULL, NULL, o_w_same, { NULL }, { "states/sw-testsine/flash", PR(1, "fw1") } },
    { "a slot's instrument to a firmware", NULL, NULL, o_w_i2f, { NULL }, { PR(1, "fw1") } },
    { "a slot's firmware to an instrument", NULL, NULL, o_w_f2i, { NULL }, { PR(1, "fw2") } },
    { "a slot's firmware to another", NULL, NULL, o_w_f2f, { NULL }, { PR(1, "fw2") } },
    { "a firmware's image where an instrument's should be, then its save", x_fwin, s_meet, o_after, { NULL },
      { PR(1, "fw1"), "states/sw-testsine/flash" } },
};
#define NOPS ((int)(sizeof OPS / sizeof OPS[0]))
/* after a run and a start: what is wrong, "" nothing */
static void judge(const op_t *o, const dump_t *was, const dump_t *want, char *why, size_t cap)
{
    const char *but[10], *d;
    dump_t *now;
    int i, nb = 0, all_new = 0;
    why[0] = 0;
    if ((i = run(NULL, NULL, -1, -1, 0)) != 0) {          /* (a start) */
        snprintf(why, cap, "the next start: %d", i);
        return;
    }
    now = dump();
    for (i = 0; i < 4 && o->pre[i]; i++)
        but[nb++] = o->pre[i];
    for (i = 0; i < 4 && o->also[i]; i++)
        but[nb++] = o->also[i];
    but[nb] = NULL;
    if ((d = differ(now, was, NULL, but)))
        snprintf(why, cap, "%s is not as it was", d);
    else if ((d = mixed(now)))
        snprintf(why, cap, "%s is beside another one's .json", d);
    else if ((d = left(now)))
        snprintf(why, cap, "%s is left", d);
    else if (o->pre[0]) {
        all_new = !differ(now, want, o->pre, NULL);
        if (!all_new && (d = differ(now, was, o->pre, NULL)))
            snprintf(why, cap, "neither the old project nor the new one (%s)", d);
    }
    for (i = 0; i < now->n && !why[0]; i++) {             /* the rest: an image that is there is the old or the new */
        const ent_t *e = &now->e[i], *a, *b;
        if (!in(e->name, o->also) || strstr(e->name, ".tmp") || !strstr(e->name, ".bin") || strstr(e->name, ".kept-"))
            continue;
        a = find(was, e->name), b = find(want, e->name);
        if (!(a && a->n == e->n && !memcmp(a->b, e->b, e->n)) && !(b && b->n == e->n && !memcmp(b->b, e->b, e->n)) &&
            !strstr(e->name, "/.clip"))
            snprintf(why, cap, "%s is neither the old image nor the new one", e->name);
    }
    for (i = 0; i < was->n && !why[0]; i++) {             /* .. and one that was there is not gone, if it should stay */
        const ent_t *e = &was->e[i];
        if (in(e->name, o->also) && !strncmp(e->name, "states/", 7) && strstr(e->name, ".bin") &&
            find(want, e->name) && !find(now, e->name))
            snprintf(why, cap, "%s is gone", e->name);
    }
    for (i = 0; i < want->n && !why[0]; i++) {            /* what the whole operation keeps: kept, or still in place */
        const ent_t *e = &want->e[i], *f;
        char n[200];
        const char *k = strstr(e->name, ".bin.kept-");
        if (!k || find(was, e->name) || strstr(k, ".json") || strstr(k, ".mem"))
            continue;
        snprintf(n, sizeof n, "%.*s.bin", (int)(k - e->name), e->name);
        f = find(now, n);
        if (find(now, e->name))
            continue;
        if (!f || f->n != e->n || memcmp(f->b, e->b, e->n))
            snprintf(why, cap, "%s is neither kept nor in place", n);
    }
    /* a save: the old project file still has the sounds it names */
    if (!why[0] && o->op == o_save && (d = differ(now, was, o->pre, NULL) ? NULL : differ(now, was, o->also, NULL)))
        snprintf(why, cap, "the old project is there without its %s", d);
    /* a cut that was done: the buffer is that project, whole (its three copies) */
    if (!why[0] && o->op == o_cut && all_new) {
        static const char *const F[] = { "fw1.bin", "fw1.json", "fw2.bin", "fw2.json", "fw2.mem" };
        for (i = 0; i < 5 && !why[0]; i++) {
            char a[200], b[200];
            const ent_t *x, *y;
            snprintf(a, sizeof a, "move/projects/move-project-01.%s", F[i]), snprintf(b, sizeof b, "move/projects/.clip.%s", F[i]);
            x = find(was, a), y = find(now, b);
            if (!x || !y || x->n != y->n || memcmp(x->b, y->b, x->n))
                snprintf(why, cap, "cut, and the buffer's %s is not its", F[i]);
        }
    }
    dump_free(now);
}
static void every_step(void)
{
    static const struct { const char *name; int mode; } FULL[] = { { "writes", 1 }, { "new files and links too", 7 }, { "fsync only", 4 } };
    int k, f;
    for (k = 0; k < NOPS; k++) {
        const op_t *o = &OPS[k];
        const char *which = getenv("INST_OP");
        if (which && !strstr(o->name, which))
            continue;
        dump_t *was, *want;
        char why[300] = "", first[400] = "";
        int steps, i, bad = 0, old = 0, r, hits = 0, fbad = 0, fulls = 0;
        fresh(o->extra);
        r = run(o->setup, NULL, -1, -1, 0);               /* (a setup's own files are "was") */
        was = dump();
        drop_root();
        fresh(o->extra);
        r |= run(o->setup, o->op, -1, -1, 0);
        steps = G->steps;
        want = dump();
        judge(o, was, want, why, sizeof why);
        drop_root();
        CHECK(!r && !why[0] && steps > 0 && differ(was, want, NULL, NULL), "%s: done, it changes its files (%d steps) %s",
              o->name, steps, why);
        for (i = 0; i < steps; i++) {
            fresh(o->extra);
            r = run(o->setup, o->op, i, -1, 0);
            if (r != CUT_EXIT)
                snprintf(why, sizeof why, "it was not stopped there (%d)", r);
            else
                judge(o, was, want, why, sizeof why);
            if (why[0] && !bad++)
                snprintf(first, sizeof first, "step %d: %s", i, why);
            drop_root();
            old++;
        }
        CHECK(!bad, "%s: stopped at each of its %d steps: whole, its own, nothing lost%s%s", o->name, old, bad ? ": " : "", first);
        if (o->op == o_paste2 || o->op == o_delete) {     /* stopped again, at each step of the next start's recovery */
            int twice = 0, tbad = 0, c;
            first[0] = 0;
            for (i = 2; i < steps; i += 5)
                for (c = 0, r = CUT_EXIT; r == CUT_EXIT && c < 200; c++) {
                    fresh(o->extra);
                    run(o->setup, o->op, i, -1, 0);
                    r = restart(c);
                    if (r == CUT_EXIT) {
                        judge(o, was, want, why, sizeof why);
                        if (why[0] && !tbad++)
                            snprintf(first, sizeof first, "steps %d, %d: %s", i, c, why);
                        twice++;
                    } else if (r)
                        tbad++;
                    drop_root();
                }
            CHECK(!tbad && twice > 100, "%s: stopped, and stopped again in the recovery (%d pairs)%s%s", o->name, twice, tbad ? ": " : "", first);
        }
        first[0] = 0;
        for (f = 0; f < 3; f++)
            for (i = 0; i < steps; i++) {
                fresh(o->extra);
                r = run(o->setup, o->op, -1, i, FULL[f].mode);
                hits += G->hit > 0;
                if (r)
                    snprintf(why, sizeof why, "exit %d", r);
                else
                    judge(o, was, want, why, sizeof why);
                if (why[0] && !fbad++)
                    snprintf(first, sizeof first, "%s from step %d: %s", FULL[f].name, i, why);
                drop_root();
                fulls++;
            }
        /* (a delete of one state, and a firmware's import, rename and delete only: they write nothing, so a full disk
         * cannot stop them) */
        CHECK(!fbad && (hits > 0 || o->op == o_sdel_i || o->op == o_sdel_f || o->op == o_simp_f || o->op == o_simp_new), "%s: the disk full from each step (%d runs, %d met it)%s%s",
              o->name, fulls, hits, fbad ? ": " : "", first);
        dump_free(was), dump_free(want);
    }
}

/* ================================================================ 3: not its own, not whole, not readable */
static void INST_CLOSE_NOW(st_job_t *r) { if (r && r->ptr && r->imod) inst_close(r->ptr, NULL); }
static st_job_t *pfw(const char *id, int fwslot, const char *p2)
{
    st_job_t *j = mk(J_PFW_OPEN, id, 0);
    snprintf(j->aux_path, sizeof j->aux_path, "%s", P("move/projects/move-project-01.fw%d.bin", fwslot));
    snprintf(j->path2, sizeof j->path2, "%s", p2 ? p2 : "");
    return job(j);
}
static st_job_t *hand(const char *id) { st_job_t *j = mk(J_FW_OPEN, id, 0); snprintf(j->aux_path, sizeof j->aux_path, "%s", P("states/%s/flash.bin", id)); return job(j); }
static int kept(const char *bin, int n, img_t m, const char *id, const char *mem)   /* kept as N, whole, beside its own */
{
    char p[700], want[64];
    size_t k;
    uint8_t *b;
    int ok;
    keep_path(p, sizeof p, bin, n, "");
    ok = is(p, m);
    keep_path(p, sizeof p, bin, n, ".json");
    snprintf(want, sizeof want, "\"id\":\"%s\"", id ? id : "");
    ok &= id ? has(p, want) : !exists(p);
    keep_path(p, sizeof p, bin, n, ".mem");
    b = get(p, &k);
    ok &= mem ? b && !strcmp((char *)b, mem) : !b;
    free(b);
    return ok;
}
static int kept_any(const char *bin) { char p[700]; keep_path(p, sizeof p, bin, 1, ""); return exists(p); }
static void sub(void (*t)(void), void (*extra)(void)) { int r; fresh(extra); r = run(NULL, t, -1, -1, 0); CHECK(r == 0, "(that run ended well: %d)", r); drop_root(); }

static void t_normal(void)                                /* the control of all of it: nothing is kept */
{
    const char *c = P(PR(1, "fw1.bin")), *f = P("states/sw-testsine/flash.bin");
    st_job_t *r = pfw("sw-testsine", 1, NULL);
    CHECK(r->ptr && r->ok == 2 && !r->memwhy[0] && r->len == inst("sw-testsine", 11000).n, "an instrument gets its project's sound %s", r->err);
    INST_CLOSE_NOW(r), st_job_free(r);
    w(c, f, inst("sw-testsine", 59000), "sw-testsine", 1);
    CHECK(is(c, inst("sw-testsine", 59000)) && is(f, inst("sw-testsine", 59000)) && !kept_any(c) && !kept_any(f), "its save: both files, nothing kept");
    r = pfw("felucca", 2, NULL);
    CHECK(r->ptr && r->ok == 2 && r->len == 4096 && !memcmp(r->data, fw("felucca", 12).b, 4096), "a firmware gets its project's memory");
    st_job_free(r);
    w(P(PR(1, "fw2.bin")), P("states/felucca/flash.bin"), fw("felucca", 60), "felucca", 1);
    CHECK(is(P(PR(1, "fw2.bin")), fw("felucca", 60)) && !kept_any(P(PR(1, "fw2.bin"))) && !kept_any(P("states/felucca/flash.bin")),
          "its save: nothing kept; a slot's firmware changed by its user: nothing kept");
    w(P(PR(1, "fw2.bin")), NULL, inst("sw-testpars", 61), "sw-testpars", 1);
    CHECK(is(P(PR(1, "fw2.bin")), inst("sw-testpars", 61)) && has(P(PR(1, "fw2.json")), "sw-testpars") && !exists(P(PR(1, "fw2.mem"))) &&
          !kept_any(P(PR(1, "fw2.bin"))), ".. to an instrument: its image, its .json, no .mem, nothing kept");
}
static void x_instcopy(void) { put_img(P(PR(1, "fw2.bin")), inst("sw-testsine", 67000), "felucca", NULL); }
static void t_fw_finds_inst(void)                         /* the .json says felucca, the bytes are an instrument's */
{
    const char *c = P(PR(1, "fw2.bin")), *f = P("states/felucca/flash.bin");
    st_job_t *r = pfw("felucca", 2, NULL);
    CHECK(r->ptr && !r->data && r->ok == 0, "a firmware's slot finds an instrument's image: not given to it");
    st_job_free(r);
    CHECK(is(c, inst("sw-testsine", 67000)), ".. the file as it was until a save");
    w(c, f, fw("felucca", 1), "felucca", 1);
    CHECK(is(c, fw("felucca", 1)) && kept(c, 1, inst("sw-testsine", 67000), "felucca", "mem of 12"), ".. the first save keeps it, with its .json and the .mem beside it");
    CHECK(is(f, fw("felucca", 1)) && kept(f, 1, fw("felucca", 90), "felucca", NULL), ".. and the last memory, which starts fresh too");
    w(c, f, fw("felucca", 2), "felucca", 1);
    CHECK(is(c, fw("felucca", 2)) && !exists(P(PR(1, "fw2.bin.kept-2"))), ".. the next ones keep no more");
}
static void x_flashes(void)
{
    put_img(P("states/felucca/flash.bin"), inst("sw-testsine", 68000), "felucca", NULL);
    put_img(P("states/sw-testsine/flash.bin"), fw("felucca", 68), "sw-testsine", NULL);
    put_img(P("states/sw-testpars/flash.bin"), inst("sw-testsine", 69000), "sw-testpars", NULL);
    put_img(P("states/felucca/state-05.bin"), inst("sw-testsine", 65000), "felucca", NULL);
    put_img(P("states/sw-testsine/state-05.bin"), fw("felucca", 65), "sw-testsine", NULL);
}
static void t_hand(void)                                  /* flash.bin, loaded by hand */
{
    st_job_t *r = hand("felucca");
    CHECK(r->ptr && !r->data, "by hand: a firmware's flash.bin is an instrument's: not given");
    st_job_free(r);
    w(P("states/felucca/flash.bin"), NULL, fw("felucca", 3), "felucca", 0);
    CHECK(kept(P("states/felucca/flash.bin"), 1, inst("sw-testsine", 68000), "felucca", NULL), ".. kept before its first save");
    r = hand("sw-testsine");
    CHECK(r->ptr && r->ok == 2 && !r->data && r->memwhy[0] && !r->err[0], "by hand: an instrument's is a firmware's: fresh (%s)", r->memwhy);
    CHECK(is(P("states/sw-testsine/flash.bin"), fw("felucca", 68)), ".. the file as it was");
    {
        st_job_t *j = st_job_new(J_INST_CLOSE);           /* (its last save) */
        j->ptr = r->ptr, j->text = strdup(js("sw-testsine"));
        snprintf(j->path, sizeof j->path, "%s", P("states/sw-testsine/flash.bin"));
        st_job_free(r);
        job(j);
    }
    {
        size_t n;
        uint8_t *b = get(P("states/sw-testsine/flash.bin"), &n);
        CHECK(inst_img_is(b, n) && kept(P("states/sw-testsine/flash.bin"), 1, fw("felucca", 68), "sw-testsine", NULL),
              ".. closed: its sound written, the firmware's image kept");
        free(b);
    }
    r = hand("sw-testpars");
    CHECK(r->ptr && r->ok == 2 && strstr(r->memwhy, "another"), "by hand: another instrument's: fresh (%s)", r->memwhy);
    INST_CLOSE_NOW(r), st_job_free(r);
    w(P("states/sw-testpars/flash.bin"), NULL, inst("sw-testpars", 4), "sw-testpars", 0);
    CHECK(kept(P("states/sw-testpars/flash.bin"), 1, inst("sw-testsine", 69000), "sw-testpars", NULL), ".. kept before its first save");
}
static void t_states(void)                                /* a state in the wrong folder: loaded, saved over, pasted, undone */
{
    st_job_t *j, *r;
    r = job(mk(J_STATE_LOAD, "felucca", 5));
    CHECK(!r->data && r->err[0], "a firmware's state that is an instrument's: no state (%s)", r->err);
    st_job_free(r);
    r = job(mk(J_STATE_LOAD, "sw-testsine", 5));
    CHECK(!r->ptr && strstr(r->err, "not an instrument"), "an instrument's state that is a firmware's: refused (%s)", r->err);
    st_job_free(r);
    j = mk(J_STATE_SAVE, "felucca", 5), setb(j, fw("felucca", 5)), j->text = strdup(js("felucca")), st_job_free(job(j));
    CHECK(is(P("states/felucca/state-05.bin"), fw("felucca", 5)) && kept(P("states/felucca/state-05.bin"), 1, inst("sw-testsine", 65000), "felucca", NULL),
          "a state saved over it: kept first (never loaded in this run)");
    put_img(P("states/felucca/state-07.bin"), inst("sw-testsine", 65000), "felucca", NULL);
    st_job_free(job(mk(J_STATE_COPY, "felucca", 7)));
    j = mk(J_STATE_PASTE, "felucca", 0), j->value = 1, j->obj = &OBJ, j->text = strdup(js("felucca")), r = job(j);
    CHECK(!r->ok && !r->data && !r->ptr, "an instrument's image copied from a firmware's states: not pasted into its project");
    st_job_free(r);
    st_job_free(job(mk(J_STATE_COPY, "felucca", 3)));
    j = mk(J_STATE_PASTE, "felucca", 0), j->value = 1, j->obj = &OBJ, j->text = strdup(js("felucca")), r = job(j);
    CHECK(r->ok && r->data && r->ptr, "the control: its own is");
    st_job_free(r);
    st_job_free(job(mk(J_STATE_DELETE, "sw-testsine", 5)));
    CHECK(!exists(P("states/sw-testsine/state-05.bin")) && kept(P("states/sw-testsine/state-05.bin"), 1, fw("felucca", 65), "sw-testsine", NULL),
          "one deleted: kept too");
    j = mk(J_STATE_PASTE, "sw-testsine", 6), j->text = strdup(js("sw-testsine")), r = job(j);
    CHECK(!r->ok && !exists(P("states/sw-testsine/state-06.bin")), "and what it put in the buffer is pasted nowhere");
    st_job_free(r);
    st_job_free(job(mk(J_STATE_COPY, "sw-testsine", 3)));
    j = mk(J_STATE_PASTE, "felucca", 6), j->text = strdup(js("felucca")), r = job(j);
    CHECK(!r->ok && !exists(P("states/felucca/state-06.bin")), "an instrument's state is not pasted as a firmware's");
    st_job_free(r);
    j = mk(J_STATE_PASTE, "sw-testpars", 6), j->text = strdup(js("sw-testpars")), r = job(j);
    CHECK(!r->ok && !exists(P("states/sw-testpars/state-06.bin")), ".. nor as another instrument's");
    st_job_free(r);
    j = mk(J_STATE_PASTE, "sw-testsine", 6), j->text = strdup(js("sw-testsine")), r = job(j);
    CHECK(r->ok && is(P("states/sw-testsine/state-06.bin"), inst("sw-testsine", 93000)) && has(P("states/sw-testsine/state-06.json"), "sw-testsine"),
          "the control: as its own");
    st_job_free(r);
    j = mk(J_STATE_LOAD, "felucca", -1), j->act = STA_UNDO, setb(j, inst("sw-testsine", 1000)), r = job(j);
    CHECK(!r->data && r->err[0], "an undo: a firmware is not given an instrument's");
    st_job_free(r);
    j = mk(J_STATE_LOAD, "sw-testsine", -1), j->act = STA_UNDO, setb(j, fw("felucca", 1)), r = job(j);
    CHECK(!r->ptr && r->data && r->len == 4096, ".. an instrument not a firmware's, and the undo's bytes come back");
    st_job_free(r);
    j = mk(J_STATE_LOAD, "sw-testsine", -1), j->act = STA_UNDO, setb(j, inst("sw-testsine", 12000)), r = job(j);
    CHECK(r->ptr && !r->err[0], "the control: its own");
    INST_CLOSE_NOW(r), st_job_free(r);
}
static void x_wrong(void) { put_img(P(".up/wrong/s.bin"), inst("sw-testpars", 75), "sw-testsine", NULL); }
static void t_writes(void)                                /* what must never be written, whoever asks */
{
    img_t none = { NULL, 0 }, hurt = inst("sw-testsine", 5);
    st_job_t *j;
    hurt.b[hurt.n - 1] ^= 1;
    CHECK(keep_write(P("states/felucca/flash.bin"), inst("sw-testsine", 1).b, inst("sw-testsine", 1).n, 0, NULL, 0, js("felucca"), NULL) == -1 &&
          keep_write(P("states/sw-testsine/flash.bin"), fw("felucca", 1).b, 4096, 0, NULL, 0, js("sw-testsine"), NULL) == -1 &&
          keep_write(P("states/sw-testsine/flash.bin"), inst("sw-testpars", 1).b, inst("sw-testpars", 1).n, 0, NULL, 0, NULL, NULL) == -1 &&
          keep_write(P("states/sw-testsine/flash.bin"), hurt.b, hurt.n, 0, NULL, 0, js("sw-testsine"), NULL) == -1 &&
          keep_write(P("states/felucca/flash.bin"), fw("felucca", 1).b, 4096, 0, NULL, 0, js("ripple"), NULL) == -1 &&
          keep_write(P(PR(1, "fw1.bin")), inst("sw-testsine", 1).b, inst("sw-testsine", 1).n, 0, NULL, 0, js("felucca"), NULL) == -1 &&
          keep_write(P(PR(1, "fw1.bin")), fw("ripple", 1).b, 4096, 0, NULL, 0, js("sw-testsine"), NULL) == -1,
          "another one's image, a damaged one, or one its .json does not name: never written");
    CHECK(keep_write(P("states/felucca/flash.bin"), none.b, 0, 0, NULL, 0, js("felucca"), NULL) == -1, "an empty one (no memory for it): never written");
    j = mk(J_STATE_SAVE, "felucca", 3), j->text = strdup(js("felucca")), st_job_free(job(j));
    CHECK(is(P("states/felucca/state-03.bin"), fw("felucca", 93)) && has(P("states/felucca/state-03.mem"), "mem of 93"), ".. nor by a state's save");
    CHECK(is(P("states/felucca/flash.bin"), fw("felucca", 90)) && is(P("states/sw-testsine/flash.bin"), inst("sw-testsine", 90000)) &&
          is(P(PR(1, "fw1.bin")), inst("sw-testsine", 11000)), "all of it as it was");
    CHECK(keep_write(P("states/felucca/flash.bin"), fw("felucca", 1).b, 4096, 0, NULL, 0, js("felucca"), NULL) == 0 &&
          is(P("states/felucca/flash.bin"), fw("felucca", 1)), "the control: its own is written");
    imp("sw-testsine", ".up/wrong", 3), imp("felucca", ".up/wrong", 3), imp("sw-testsine", ".up/fw", 4);
    CHECK(is(P("states/sw-testsine/state-03.bin"), inst("sw-testsine", 93000)) && is(P("states/felucca/state-03.bin"), fw("felucca", 93)) &&
          is(P("states/sw-testsine/state-04.bin"), inst("sw-testsine", 94000)), "an import of another one's: refused, the state as it was");
}
static void x_json(void)                                  /* the header is right, the .json missing or wrong */
{
    put_img(P(PR(1, "fw1.bin")), inst("sw-testsine", 31000), "felucca", NULL);
    put_img(P(PR(1, "fw3.bin")), inst("sw-testsine", 32000), NULL, NULL);
}
static void t_json(void)
{
    st_job_t *r = pfw("sw-testsine", 1, NULL);
    CHECK(r->ptr && r->ok == 2 && r->len && strstr((char *)r->data + INST_HDR, "0.31000"), "a wrong .json, a right header: its sound %s", r->err);
    INST_CLOSE_NOW(r), st_job_free(r);
    r = pfw("sw-testsine", 3, NULL);
    CHECK(r->ptr && r->ok == 2 && strstr((char *)r->data + INST_HDR, "0.32000"), "no .json, a right header: its sound %s", r->err);
    INST_CLOSE_NOW(r), st_job_free(r);
    /* .. and it goes with its project */
    project(RFM_MOVE_ACT_PROJECT_CUT, 0, NULL, 0);
    project(RFM_MOVE_ACT_PROJECT_PASTE, 2, NULL, 0);
    CHECK(is(P(PR(3, "fw3.bin")), inst("sw-testsine", 32000)) && is(P(PR(3, "fw1.bin")), inst("sw-testsine", 31000)) &&
          is(P(PR(3, "fw2.bin")), fw("felucca", 12)) && has(P(PR(3, "fw2.mem")), "mem of 12") && !exists(P(PR(1, "fw3.bin"))),
          "cut and pasted: every sound is there, the one with no .json too");
}
static void x_bad(void)                                   /* damaged, another's */
{
    img_t h = inst("sw-testsine", 41000);
    h.b[h.n - 3] ^= 4;
    put_img(P(PR(1, "fw1.bin")), h, "sw-testsine", NULL);
    put_img(P(PR(1, "fw3.bin")), inst("sw-testpars", 42), "sw-testsine", NULL);
}
static void t_bad(void)
{
    img_t h = inst("sw-testsine", 41000);
    const char *c = P(PR(1, "fw1.bin")), *f = P("states/sw-testsine/flash.bin");
    st_job_t *r = pfw("sw-testsine", 1, NULL);
    h.b[h.n - 3] ^= 4;
    CHECK(!r->ptr && strstr(r->err, "damaged") && is(c, h), "a damaged one: the slot is empty, the file stays (%s)", r->err);
    st_job_free(r);
    r = pfw("sw-testsine", 3, NULL);
    CHECK(!r->ptr && strstr(r->err, "another") && is(P(PR(1, "fw3.bin")), inst("sw-testpars", 42)), "another instrument's: the same (%s)", r->err);
    st_job_free(r);
    w(c, f, fw("felucca", 9), "felucca", 1);              /* (its path2 is another folder's: not written) */
    CHECK(is(c, fw("felucca", 9)) && kept(c, 1, h, "sw-testsine", NULL) && is(f, inst("sw-testsine", 90000)),
          "something else loaded and saved there: the damaged one is kept first");
}
static void x_unsure(void)                                /* a sound it does not say again (written another way) */
{
    static const char T[] = "{\"level\":0.25,\"tone\":0,\"wave\":2,\"preset\":0,\"slowp\":0}", E[] = "{\"broken\":1}";
    img_t m;
    m.b = malloc(400), m.n = inst_img_make(m.b, "sw-testsine", INST_K_STATE, T, (uint32_t)strlen(T));
    put_img(P(PR(1, "fw1.bin")), m, "sw-testsine", NULL);
    m.n = inst_img_make(m.b, "sw-testsine", INST_K_STATE, E, (uint32_t)strlen(E));
    put_img(P(PR(1, "fw3.bin")), m, "sw-testsine", NULL);
}
static void t_unsure(void)
{
    static const char T[] = "{\"level\":0.25,\"tone\":0,\"wave\":2,\"preset\":0,\"slowp\":0}";
    const char *c = P(PR(1, "fw1.bin")), *f = P("states/sw-testsine/flash.bin");
    img_t m;
    st_job_t *r = pfw("sw-testsine", 1, NULL), *j = st_job_new(J_INST_CLOSE);
    m.b = malloc(400), m.n = inst_img_make(m.b, "sw-testsine", INST_K_STATE, T, (uint32_t)strlen(T));
    CHECK(r->ptr && r->ok == 2 && r->memwhy[0], "a sound it says another way: it plays (%s)", r->memwhy);
    j->ptr = r->ptr, j->text = strdup(js("sw-testsine"));
    snprintf(j->path, sizeof j->path, "%s", c), snprintf(j->aux_path, sizeof j->aux_path, "%s", f);
    st_job_free(r);
    job(j);
    CHECK(has(c, "0.25000") && kept(c, 1, m, "sw-testsine", NULL) && has(f, "0.25000") && kept(f, 1, inst("sw-testsine", 90000), "sw-testsine", NULL),
          ".. its first save: the bytes that were there kept with their .json, in both places");
    r = pfw("sw-testsine", 3, NULL);
    CHECK(!r->ptr && strstr(r->err, "no such wave") && has(P(PR(1, "fw3.bin")), "broken"), "its own error after it: the slot is empty, the file stays (%s)", r->err);
    st_job_free(r);
}
static void t_unread(void)                                /* there, and not readable */
{
    const char *c1 = P(PR(1, "fw1.bin")), *c2 = P(PR(1, "fw2.bin")), *fs = P("states/sw-testsine/flash.bin"), *ff = P("states/felucca/flash.bin");
    st_job_t *r, *j;
    G->hit = 0;
    T_rd = "project-01.fw1.bin", r = pfw("sw-testsine", 1, NULL), T_rd = "";
    CHECK(G->hit > 0 && !r->ptr && strstr(r->err, "cannot be read"), "a read error, an instrument's copy: the slot is empty (%s)", r->err);
    st_job_free(r);
    G->hit = 0;
    T_rd = "project-01.fw2.bin", r = pfw("felucca", 2, NULL), T_rd = "";
    CHECK(G->hit > 0 && r->ptr && !r->data, ".. a firmware's: it starts fresh, as ever");
    st_job_free(r);
    w(c2, ff, fw("felucca", 7), "felucca", 1);
    CHECK(is(c2, fw("felucca", 7)) && kept(c2, 1, fw("felucca", 12), "felucca", "mem of 12") && kept(ff, 1, fw("felucca", 90), "felucca", NULL),
          ".. and its save keeps the copy, its .json and .mem, and the last memory");
    w(c1, NULL, inst("sw-testsine", 8), "sw-testsine", 1);   /* (readable again by now, and a sound of its own) */
    CHECK(is(c1, inst("sw-testsine", 8)) && kept(c1, 1, inst("sw-testsine", 11000), "sw-testsine", NULL),
          "the instrument's copy that could not be read for a moment is kept too");
    T_rd = "project-01.fw1.bin";                          /* (not readable as it is written over: a link reads nothing) */
    w(c1, NULL, inst("sw-testsine", 9), "sw-testsine", 1);
    T_rd = "";
    CHECK(is(c1, inst("sw-testsine", 9)) && kept(c1, 2, inst("sw-testsine", 8), "sw-testsine", NULL), "one that cannot be read even then is kept all the same");
    G->hit = 0;
    T_rd = "sw-testsine/flash.bin", r = hand("sw-testsine"), T_rd = "";
    CHECK(G->hit > 0 && r->ptr && r->ok == 2 && strstr(r->memwhy, "read"), "by hand, flash.bin not readable: fresh (%s)", r->memwhy);
    INST_CLOSE_NOW(r), st_job_free(r);
    w(fs, NULL, inst("sw-testsine", 9), "sw-testsine", 0);
    CHECK(is(fs, inst("sw-testsine", 9)) && kept(fs, 1, inst("sw-testsine", 90000), "sw-testsine", NULL), ".. its save keeps it");
    G->hit = 0;
    T_rd = "ripple/flash.bin", r = hand("ripple"), T_rd = "";
    st_job_free(r);
    w(P("states/ripple/flash.bin"), NULL, fw("ripple", 9), "ripple", 0);
    CHECK(G->hit > 0 && kept(P("states/ripple/flash.bin"), 1, fw("ripple", 80), "ripple", NULL), ".. a firmware's the same");
    G->hit = 0;
    T_rd = "state-03.bin", r = job(mk(J_STATE_DELETE, "felucca", 3)), T_rd = "";
    CHECK(G->hit > 0 && r->err[0] && is(P("states/felucca/state-03.bin"), fw("felucca", 93)), "a state that cannot be read into the buffer is not deleted (%s)", r->err);
    st_job_free(r);
    G->hit = 0;
    T_rd = "project-02.rfmmove", project(RFM_MOVE_ACT_PROJECT_CUT, 1, NULL, 0), T_rd = "";
    CHECK(G->hit > 0 && exists(P("move/projects/move-project-02.rfmmove")) && is(P(PR(2, "fw1.bin")), inst("sw-testsine", 21000)) &&
          is(P(PR(2, "fw3.bin")), fw("ripple", 23)), "a project whose file cannot be read is not cut");
    j = st_job_new(J_PROJECT_DUP), j->index = 1, j->value = 2;
    G->hit = 0;
    T_rd = "project-02.rfmmove", r = job(j), T_rd = "";
    CHECK(G->hit > 0 && r->err[0] && !exists(P("move/projects/move-project-03.rfmmove")) && !exists(P(PR(3, "fw1.bin"))), ".. nor duplicated (%s)", r->err);
    st_job_free(r);
}
/* by hand, in a run of its own (nothing else has marked its flash.bin): not readable for a moment; not sure */
static void t_hand_unread(void)
{
    const char *fs = P("states/sw-testsine/flash.bin");
    st_job_t *r;
    G->hit = 0;
    T_rd = "sw-testsine/flash.bin", r = hand("sw-testsine"), T_rd = "";
    CHECK(G->hit > 0 && r->ptr && r->ok == 2, "by hand, its flash.bin not readable for a moment: fresh");
    INST_CLOSE_NOW(r), st_job_free(r);
    w(fs, NULL, inst("sw-testsine", 9), "sw-testsine", 0);
    CHECK(is(fs, inst("sw-testsine", 9)) && kept(fs, 1, inst("sw-testsine", 90000), "sw-testsine", NULL), ".. its save keeps it");
}
static void x_hand_unsure(void)
{
    static const char T[] = "{\"level\":0.25,\"tone\":0,\"wave\":2,\"preset\":0,\"slowp\":0}";
    img_t m;
    m.b = malloc(400), m.n = inst_img_make(m.b, "sw-testsine", INST_K_STATE, T, (uint32_t)strlen(T));
    put_img(P("states/sw-testsine/flash.bin"), m, "sw-testsine", NULL);
}
static void t_hand_unsure(void)
{
    const char *fs = P("states/sw-testsine/flash.bin");
    size_t n;
    img_t m;
    st_job_t *r;
    m.b = get(fs, &n), m.n = n;
    r = hand("sw-testsine");
    CHECK(r->ptr && r->ok == 1 && r->memwhy[0], "by hand, a flash.bin it says another way: it plays (%s)", r->memwhy);
    INST_CLOSE_NOW(r), st_job_free(r);
    w(fs, NULL, inst("sw-testsine", 9), "sw-testsine", 0);
    CHECK(is(fs, inst("sw-testsine", 9)) && kept(fs, 1, m, "sw-testsine", NULL), ".. its save keeps it");
}
static void t_kept(void)                                  /* the kept ones themselves */
{
    const char *b = P("states/sw-testsine/flash.bin");
    char p[700];
    int i, k, ok = 1;
    keep_path(p, sizeof p, b, 2, ".json");
    puts_(p, "an earlier one's");                         /* (only its .json is left: its number is taken all the same) */
    for (i = 1; i <= 7; i++) {
        keep_mark(b);
        ok &= keep_write(b, inst("sw-testsine", i).b, inst("sw-testsine", i).n, 0, NULL, 0, js("sw-testsine"), NULL) == 0;
    }
    ok &= kept(b, 1, inst("sw-testsine", 90000), "sw-testsine", NULL);
    for (k = 3; k <= 8; k++)
        ok &= kept(b, k, inst("sw-testsine", k - 2), "sw-testsine", NULL);
    CHECK(ok && has(p, "an earlier one's") && !exists((keep_path(p, sizeof p, b, 2, ""), p)), "seven more kept, each whole, none over another");
    keep_mark(b);
    ok = keep_write(b, inst("sw-testsine", 99).b, inst("sw-testsine", 99).n, 0, NULL, 0, js("sw-testsine"), NULL);
    keep_path(p, sizeof p, b, 9, "");
    CHECK(ok == -1 && is(b, inst("sw-testsine", 7)) && !exists(p), "all eight used: it is not written over");
    CHECK(keep_drop(b) == -1 && is(b, inst("sw-testsine", 7)), ".. nor deleted");
    keep_path(p, sizeof p, b, 8, "");
    __real_unlink(p), keep_path(p, sizeof p, b, 8, ".json"), __real_unlink(p);   /* (the user took one away) */
    CHECK(keep_write(b, inst("sw-testsine", 99).b, inst("sw-testsine", 99).n, 0, NULL, 0, js("sw-testsine"), NULL) == 0 &&
          kept(b, 8, inst("sw-testsine", 7), "sw-testsine", NULL), "one of them free again: it is");
    b = P("states/felucca/state-04.bin");
    for (i = 0; i < 12; i++) {                            /* (the same bytes again and again: kept once) */
        keep_mark(b);
        ok = keep_write(b, fw("felucca", 1).b, 4096, 1, NULL, 0, js("felucca"), NULL);
        put_img(b, fw("felucca", 94), "felucca", "mem of 94");
    }
    keep_path(p, sizeof p, b, 2, "");
    CHECK(ok == 0 && kept(b, 1, fw("felucca", 94), "felucca", "mem of 94") && !exists(p), "the same one again, 12 times: kept once");
    b = P("states/felucca/state-03.bin");
    keep_mark(b);
    CHECK(keep_write(b, fw("felucca", 93).b, 4096, 0, NULL, 0, js("felucca"), NULL) == 0 && !kept_any(b), "the same bytes written again: nothing lost, nothing kept");
    CHECK(keep_write(b, fw("felucca", 1).b, 4096, 0, NULL, 0, js("felucca"), NULL) == 0 && kept(b, 1, fw("felucca", 93), "felucca", "mem of 93"),
          ".. still marked: the next ones that differ are");
}

/* (the checks of the protections taken out run only their own parts: INST_ONLY="t_bad,steps", INST_OP="cut" the
 * operations whose name has it. The suite sets neither) */
static int want(const char *t) { const char *o = getenv("INST_ONLY"); return !o || strstr(o, t); }
/* no firmware has an instrument's id: not listed, not installed (the control: the same one with another id) */
static void t_ids(void)
{
    static st_fw_t f[ST_FW_MAX];
    static const char *const ID[2] = { "sw-bad", "good" };
    char t[300];
    int i, n, bad = 0, good = 0;
    for (i = 0; i < 2; i++) {
        snprintf(t, sizeof t, "{\"manifest\":{\"id\":\"%s\",\"name\":\"%s\",\"version\":\"1\"}}", ID[i], ID[i]);
        puts_(P("firmwares/%s-1.json", ID[i]), t), puts_(P("firmwares/%s-1.rfm1m", ID[i]), "x");
        puts_(P(".in/%s-2.json", ID[i]), t), puts_(P(".in/%s-2.rfm1m", ID[i]), "x");
    }
    n = st_fw_scan(f, ST_FW_MAX);
    for (i = 0; i < n; i++)
        bad += !strcmp(f[i].id, "sw-bad"), good += !strcmp(f[i].id, "good");
    CHECK(good == 1 && bad == 0, "a firmware with an instrument's id is not listed, one without is (%d, %d)", good, bad);
    st_fw_install_bundled(P(".in"));
    CHECK(!exists(P("firmwares/sw-bad-2.json")) && exists(P("firmwares/good-2.json")), ".. nor installed");
}

int main(int argc, char **argv)
{
    char tmp[] = "/tmp/inststore.XXXXXX", err[300];
    int bad;
    const char *const ids[2] = { "sw-testsine", "sw-testpars" };
    if (argc == 4 && !strcmp(argv[1], "--inst-probe"))
        return inst_probe_main(argv[2], argv[3]);
    G = mmap(NULL, sizeof *G, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    if (G == MAP_FAILED || !mkdtemp(tmp))
        return 2;
    snprintf(BASE, sizeof BASE, "%s", tmp);
    T_cut = T_full = -1;
    printf("inst_store_test\n");
    L = inst_scan("build/fxmods");
    for (bad = 0; bad < 2; bad++) {                       /* (probed here, once: every run below has it) */
        int b;
        inst_t *x = inst_open(inst_find(L, ids[bad]), NULL, 0, 0, &b, err, sizeof err);
        if (!x)
            return printf("  FAIL  %s: %s\n", ids[bad], err), 1;
        inst_close(x, NULL);
    }
    N1 = blob(B1, "sw-testsine", "felucca", "", 101), N2 = blob(B2, "sw-testsine", "", "ripple", 102);
    N3 = blob(B3, "sw-testpars", "felucca", "", 103);
    if (want("t_normal"))
        sub(t_normal, NULL);
    if (want("t_fw_finds_inst"))
        sub(t_fw_finds_inst, x_instcopy);
    if (want("t_hand"))
        sub(t_hand, x_flashes);
    if (want("t_states"))
        sub(t_states, x_flashes);
    if (want("t_writes"))
        sub(t_writes, x_wrong);
    if (want("t_json"))
        sub(t_json, x_json);
    if (want("t_bad"))
        sub(t_bad, x_bad);
    if (want("t_unsure"))
        sub(t_unsure, x_unsure);
    if (want("t_unread"))
        sub(t_unread, NULL);
    if (want("t_hand_unread"))
        sub(t_hand_unread, NULL);
    if (want("t_hand_unsure"))
        sub(t_hand_unsure, x_hand_unsure);
    if (want("t_kept"))
        sub(t_kept, NULL);
    if (want("t_ids"))
        sub(t_ids, NULL);
    if (want("steps"))
        every_step();
    printf("inst_store_test: %d checks, %d failed\n", G->n, G->fail);
    return G->fail ? 1 : 0;
}
