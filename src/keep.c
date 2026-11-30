/* SPDX-License-Identifier: MPL-2.0 */
/* The images on disk: see keep.h. */
#define _GNU_SOURCE
#include "keep.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "inst.h"
#include "memsnap.h"
#include "minijson.h"
#include "projmem.h"
#include "storage.h"

#define PATH_N (ST_PATH + 32)

/* ------------------------------------------------------------------ files --- */
int keep_read(const char *path, uint8_t **out, size_t *n)
{
    struct stat st;
    uint8_t *b;
    size_t o = 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    *out = NULL, *n = 0;
    if (fd < 0)
        return errno == ENOENT ? 0 : -1;
    if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode) || !(b = malloc((size_t)st.st_size + 1))) {
        close(fd);
        return -1;
    }
    while (o < (size_t)st.st_size) {
        const ssize_t k = read(fd, b + o, (size_t)st.st_size - o);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0) {                                    /* (an error, or shorter than it says) */
            close(fd);
            free(b);
            return -1;
        }
        o += (size_t)k;
    }
    close(fd);
    b[o] = 0;
    *out = b, *n = o;
    return 1;
}
static void sync_dir(const char *path)                   /* the folder of path: its renames and links are on the disk */
{
    char d[PATH_N], *s;
    int fd;
    snprintf(d, sizeof d, "%s", path);
    if (!(s = strrchr(d, '/')))
        return;
    *s = 0;
    if ((fd = open(d, O_RDONLY | O_DIRECTORY | O_CLOEXEC)) >= 0) {
        fsync(fd);
        close(fd);
    }
}
int keep_put(const char *path, const void *b, size_t n)
{
    char tmp[PATH_N];
    size_t w = 0;
    int fd, bad;
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        char dir[PATH_N], *slash;
        snprintf(dir, sizeof dir, "%s", path);
        if ((slash = strrchr(dir, '/'))) {
            *slash = 0;
            st_mkdirs(dir);
        }
        fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
        if (fd < 0)
            return -1;
    }
    while (w < n) {
        const ssize_t k = write(fd, (const uint8_t *)b + w, n - w);
        if (k < 0 && errno == EINTR)
            continue;
        if (k <= 0) {
            close(fd);
            unlink(tmp);
            return -1;
        }
        w += (size_t)k;
    }
    /* (a full disk may only say so here: never a name for a file that is not all there) */
    bad = fsync(fd) != 0 && errno != EINVAL && errno != ENOTSUP;
    bad |= close(fd) != 0;
    if (bad)
        unlink(tmp);
    return bad ? -1 : 0;
}
int keep_in_place(const char *path)
{
    char tmp[PATH_N];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (rename(tmp, path) == 0)
        return 0;
    unlink(tmp);
    return -1;
}
static void no_tmp(const char *path)
{
    char tmp[PATH_N];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    unlink(tmp);
}
static int there(const char *p)                          /* 1 there (or not known), 0 not */
{
    struct stat st;
    return lstat(p, &st) == 0 || errno != ENOENT;
}
/* to made the same file as from, never over one that is there: 0, -1. A file system without hard links: a copy */
static int link_new(const char *from, const char *to)
{
    uint8_t *b;
    size_t n, w = 0;
    int fd;
    if (link(from, to) == 0)
        return 0;
    if (errno != EPERM && errno != ENOTSUP && errno != ENOSYS && errno != EMLINK && errno != EXDEV)
        return -1;
    if (keep_read(from, &b, &n) != 1)
        return -1;
    if ((fd = open(to, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644)) < 0) {
        free(b);
        return -1;
    }
    while (w < n) {
        const ssize_t k = write(fd, b + w, n - w);
        if (k <= 0 && !(k < 0 && errno == EINTR))
            break;
        w += k > 0 ? (size_t)k : 0;
    }
    free(b);
    if (w < n || fsync(fd) != 0) {
        close(fd);
        unlink(to);
        return -1;
    }
    if (close(fd) != 0) {
        unlink(to);
        return -1;
    }
    return 0;
}
/* .. and over one that is there, in one step. (never as "to.tmp": a write truncates that name, and it would be a link
 * to the image itself) */
static int link_over(const char *from, const char *to)
{
    char l[PATH_N];
    int rc;
    snprintf(l, sizeof l, "%s.lnk", to);
    unlink(l);
    if (link_new(from, l) != 0)
        return -1;
    rc = rename(l, to);
    unlink(l);                                           /* (two names of one file: rename leaves both) */
    return rc == 0 ? 0 : -1;
}
static int same_file(const char *a, const char *b)       /* the same file or the same bytes, or neither is there */
{
    struct stat x, y;
    uint8_t *p, *q;
    size_t n, m;
    int r, i, j;
    i = stat(a, &x) == 0, j = stat(b, &y) == 0;
    if (i && j && x.st_dev == y.st_dev && x.st_ino == y.st_ino)
        return 1;
    if (i != j)
        return 0;
    if (!i)
        return !there(a) && !there(b);
    if (x.st_size != y.st_size)
        return 0;
    i = keep_read(a, &p, &n), j = keep_read(b, &q, &m);
    r = i == 1 && j == 1 && n == m && !memcmp(p, q, n);
    free(p), free(q);
    return r;
}

/* ------------------------------------------------------------------ whose it is --- */
static const char *const EXT[3] = { ".json", ".mem", "" };   /* (the order they are kept in: the image last) */
static void beside(char *out, size_t cap, const char *bin, int e)
{
    if (e == 0)
        pm_json_path(out, cap, bin);
    else if (e == 1)
        ms_path(out, cap, bin);
    else
        snprintf(out, cap, "%s", bin);
}
static int owner(const char *path, char id[RFM_MOVE_FW_ID_MAX])   /* 1: <root>/states/<id>/<file> */
{
    const char *f = strrchr(path, '/'), *d = f;
    id[0] = 0;
    while (d && d > path && *--d != '/')
        ;
    if (!d || d == path || d - path < 7 || strncmp(d - 7, "/states", 7) || f - d - 1 >= RFM_MOVE_FW_ID_MAX || f - d < 2)
        return 0;
    snprintf(id, RFM_MOVE_FW_ID_MAX, "%.*s", (int)(f - d - 1), d + 1);
    return 1;
}
int keep_is_image(const char *path)
{
    const size_t n = strlen(path);
    const char *f = strrchr(path, '/');
    char id[RFM_MOVE_FW_ID_MAX];
    if (n < 5 || strcmp(path + n - 4, ".bin") || !f)
        return 0;
    return owner(path, id) || ((!strncmp(f, "/move-project-", 14) || !strncmp(f, "/.clip.", 7)) && strstr(f, ".fw"));
}
static int img_id(const uint8_t *b, size_t n, char id[RFM_MOVE_FW_ID_MAX])   /* an instrument's image, whole: its id */
{
    char why[160], *t;
    int kind;
    id[0] = 0;
    if (n < INST_HDR || b[16 + RFM_MOVE_FW_ID_MAX - 1])
        return 0;
    memcpy(id, b + 16, RFM_MOVE_FW_ID_MAX);
    t = inst_img_text(b, n, id, &kind, why, sizeof why);
    if (!t)
        id[0] = 0;
    free(t);
    return id[0] != 0;
}

/* ------------------------------------------------------------------ kept copies --- */
#define MARKS 256
static char *g_mark[MARKS];
static int marked(const char *bin)
{
    int i;
    for (i = 0; i < MARKS; i++)
        if (g_mark[i] && !strcmp(g_mark[i], bin))
            return i + 1;
    return 0;
}
void keep_mark(const char *bin)
{
    int i;
    if (!bin || !bin[0] || marked(bin))
        return;
    for (i = 0; i < MARKS; i++)
        if (!g_mark[i]) {
            if ((g_mark[i] = strdup(bin)))
                return;
            break;
        }
    /* (not possible to remember: kept now, so it cannot be lost later) */
    if (keep_now(bin) != 0)
        fprintf(stderr, "storage: %s could not be marked or kept\n", bin);
}
static void unmark(const char *bin)
{
    const int i = marked(bin);
    if (i)
        free(g_mark[i - 1]), g_mark[i - 1] = NULL;
}
void keep_path(char *out, size_t cap, const char *bin, int n, const char *ext)
{
    snprintf(out, cap, "%s.kept-%d%s", bin, n, ext);
}
int keep_now(const char *bin)
{
    char from[PATH_N], to[PATH_N];
    int k, e, done;
    if (!there(bin)) {
        unmark(bin);
        return 0;
    }
    for (k = 1; k <= KEEP_MAX; k++) {                    /* (the same again: kept once) */
        keep_path(to, sizeof to, bin, k, "");
        if (!there(to))
            continue;
        for (e = 0; e < 3; e++) {
            beside(from, sizeof from, bin, e);
            keep_path(to, sizeof to, bin, k, EXT[e]);
            if (!same_file(from, to))
                break;
        }
        if (e == 3) {
            unmark(bin);
            return 0;
        }
    }
    for (k = 1; k <= KEEP_MAX; k++) {
        for (e = 0; e < 3; e++) {
            keep_path(to, sizeof to, bin, k, EXT[e]);
            if (there(to))
                break;
        }
        if (e < 3)
            continue;
        for (e = done = 0; e < 3; e++) {
            beside(from, sizeof from, bin, e);
            keep_path(to, sizeof to, bin, k, EXT[e]);
            if (!there(from))
                continue;
            if (link_new(from, to) != 0)
                break;
            done |= 1 << e;
        }
        if (e < 3) {
            fprintf(stderr, "storage: %s cannot be kept: %s: it is not written over\n", from, strerror(errno));
            while (e-- > 0)
                if (done >> e & 1) {
                    keep_path(to, sizeof to, bin, k, EXT[e]);
                    unlink(to);
                }
            return -1;
        }
        sync_dir(bin);
        fprintf(stderr, "storage: %s: what was there is kept as .kept-%d\n", bin, k);
        unmark(bin);
        return 0;
    }
    fprintf(stderr, "storage: %s: %d are kept already: it is not written over\n", bin, KEEP_MAX);
    return -1;
}
/* must the image there be kept before img (NULL: a delete, another one's copy) takes its place? */
static int must(const char *bin, const uint8_t *img, size_t n, const char *newid)
{
    char own[RFM_MOVE_FW_ID_MAX], jid[RFM_MOVE_FW_ID_MAX], id[RFM_MOVE_FW_ID_MAX], jp[PATH_N];
    uint8_t *b;
    size_t k;
    int r = keep_read(bin, &b, &k), yes;
    if (r == 0)
        return 0;
    if (r < 0)
        return 1;
    if (img && k == n && !memcmp(b, img, n)) {           /* (the same bytes again) */
        free(b);
        return 0;
    }
    owner(bin, own);
    pm_json_path(jp, sizeof jp, bin);
    pm_json_id(jp, jid, sizeof jid);
    if (inst_img_is(b, k))
        yes = !img_id(b, k, id) || (jid[0] && strcmp(jid, id)) || (own[0] && strcmp(own, id)) ||
              (!jid[0] && !own[0] && newid && strcmp(newid, id));
    else
        yes = inst_id(jid) || inst_id(own) || (jid[0] && own[0] && strcmp(jid, own)) || (!jid[0] && !own[0]);
    free(b);
    return yes || marked(bin);
}
int keep_check(const char *bin) { return must(bin, NULL, 0, NULL) ? keep_now(bin) : 0; }

/* ------------------------------------------------------------------ a write, a delete, a copy --- */
int keep_write(const char *bin, const uint8_t *img, size_t n, int mem, const uint8_t *enc, size_t en, const char *js,
               const char *jm)
{
    char own[RFM_MOVE_FW_ID_MAX], id[RFM_MOVE_FW_ID_MAX] = "", was[RFM_MOVE_FW_ID_MAX], h[RFM_MOVE_FW_ID_MAX];
    char mp[PATH_N], jp[PATH_N];
    int with = 0;
    beside(jp, sizeof jp, bin, 0), beside(mp, sizeof mp, bin, 1);
    if (js && mj_string(js, "id", id, sizeof id))
        id[0] = 0;
    if (!owner(bin, own))
        snprintf(own, sizeof own, "%s", id);
    if (!img || !n || (id[0] && strcmp(id, own)) ||
        (inst_img_is(img, n) ? !img_id(img, n, h) || strcmp(h, own) : inst_id(own))) {
        fprintf(stderr, "storage: %s: what was to be written is not %s's sound: not written\n", bin, own[0] ? own : "its");
        return -1;
    }
    if (must(bin, img, n, own) && keep_now(bin) != 0)
        return -1;
    if (mem && enc && keep_put(mp, enc, en) == 0)        /* (no room for it: saved without, as ever) */
        with = 1;
    if (keep_put(bin, img, n) != 0 || (js && keep_put(jp, with && jm ? jm : js, strlen(with && jm ? jm : js)) != 0)) {
        fprintf(stderr, "storage: cannot write %s: %s\n", bin, strerror(errno));
        if (with)
            no_tmp(mp);
        no_tmp(bin);
        return -1;
    }
    if (js && pm_json_id(jp, was, sizeof was) == 0 && strcmp(was, id)) {   /* (another's: never beside these bytes) */
        unlink(jp);
        sync_dir(bin);
    }
    if ((with && keep_in_place(mp) != 0) || keep_in_place(bin) != 0) {
        fprintf(stderr, "storage: cannot write %s: %s\n", bin, strerror(errno));
        no_tmp(bin);
        if (js)
            no_tmp(jp);
        return -1;
    }
    if (js && keep_in_place(jp) != 0)
        fprintf(stderr, "storage: cannot write %s: %s\n", jp, strerror(errno));
    if (mem && !with)
        unlink(mp);
    sync_dir(bin);
    return 0;
}
static void gone(const char *bin)
{
    char p[PATH_N];
    int e;
    for (e = 2; e >= 0; e--) {                           /* (the image first: what is left of it names nothing) */
        beside(p, sizeof p, bin, e);
        unlink(p);
    }
}
int keep_drop(const char *bin)
{
    if (keep_check(bin) != 0)
        return -1;
    gone(bin);
    return 0;
}
int keep_copy(const char *from, const char *to)
{
    char f[PATH_N], t[PATH_N], id[RFM_MOVE_FW_ID_MAX];
    uint8_t *b;
    size_t n;
    int e, r, inst;
    if (keep_check(to) != 0)
        return -1;
    r = keep_read(from, &b, &n);
    inst = r == 1 && inst_img_is(b, n);
    free(b);
    beside(f, sizeof f, from, 0);
    if (r == 0 || (r == 1 && !inst && pm_json_id(f, id, sizeof id) != 0 && !there(f))) {
        gone(to);
        return 0;
    }
    beside(t, sizeof t, to, 0);
    unlink(t);                                           /* (no .json beside another's bytes) */
    if (link_over(from, to) != 0)
        return -1;
    for (e = 1; e >= 0; e--) {
        beside(f, sizeof f, from, e), beside(t, sizeof t, to, e);
        if (!there(f))
            unlink(t);
        else if (link_over(f, t) != 0)
            return -1;
    }
    sync_dir(to);
    return 1;
}
int keep_rename(const char *from, const char *to)
{
    char f[PATH_N], t[PATH_N];
    int e, rc = 0;
    if (keep_check(to) != 0)
        return -1;
    beside(t, sizeof t, to, 0);
    unlink(t);
    for (e = 2; e >= 0; e--) {
        beside(f, sizeof f, from, e), beside(t, sizeof t, to, e);
        if (!there(f))
            unlink(t);
        else {
            if (rename(f, t) != 0)
                rc = -1;
            else
                unlink(f);                               /* (two names of one file: rename leaves both) */
        }
    }
    sync_dir(to);
    return rc;
}

/* ------------------------------------------------------------------ a project's change --- */
#define TX 10                                            /* three copies of three files each, the FX state */
static void tx_path(char *out, size_t cap, const char *root, int proj, int k, int undo)
{
    char p[PATH_N], q[PATH_N];
    const char *f;
    if (k < 9) {
        pm_copy_path(q, sizeof q, root, proj, k / 3);
        beside(p, sizeof p, q, k % 3);
    } else
        snprintf(p, sizeof p, "%s/move/projects/move-project-%02d.fx.json", root, proj + 1);
    if (!undo) {
        snprintf(out, cap, "%s", p);
        return;
    }
    f = strrchr(p, '.');                                 /* (".undo-NN.K.ext") */
    snprintf(out, cap, "%s/move/projects/.undo-%02d.%d%s", root, proj + 1, k, f ? f : "");
}
static void tx_marks(char old[PATH_N], char none[PATH_N], char blob[PATH_N], const char *root, int proj)
{
    snprintf(old, PATH_N, "%s/move/projects/.undo-%02d.old", root, proj + 1);
    snprintf(none, PATH_N, "%s/move/projects/.undo-%02d.none", root, proj + 1);
    snprintf(blob, PATH_N, "%s/move/projects/move-project-%02d.rfmmove", root, proj + 1);
}
static void tx_clear(const char *root, int proj)         /* the links (the marker gone first) */
{
    char u[PATH_N], l[PATH_N + 8];
    int k;
    for (k = 0; k < TX; k++) {
        tx_path(u, sizeof u, root, proj, k, 1);
        unlink(u);
        tx_path(u, sizeof u, root, proj, k, 0);
        snprintf(l, sizeof l, "%s.lnk", u);              /* (link_over's, a stop between its two steps) */
        unlink(l);
    }
}
static void tx_finish(const char *root, int proj, int back)
{
    char old[PATH_N], none[PATH_N], blob[PATH_N], p[PATH_N], u[PATH_N];
    int k, bad = 0;
    tx_marks(old, none, blob, root, proj);
    for (k = 0; back && k < TX; k++) {                   /* (links again, the .undo ones stay until the marker goes: a
                                                          * stop here does all of it again) */
        tx_path(p, sizeof p, root, proj, k, 0), tx_path(u, sizeof u, root, proj, k, 1);
        if (there(u))
            bad |= link_over(u, p) != 0;
        else if (unlink(p) != 0 && errno != ENOENT)
            bad = 1;
    }
    if (bad) {
        fprintf(stderr, "storage: project %d could not be put back yet (tried again at the next start)\n", proj + 1);
        return;
    }
    sync_dir(blob);
    unlink(old), unlink(none);
    sync_dir(blob);
    tx_clear(root, proj);
}
static int tx_open(const char *root, int proj)           /* a marker is there: 1 its project file is as it was, 2 not, 3
                                                          * not known (read errors: nothing is done) */
{
    char old[PATH_N], none[PATH_N], blob[PATH_N];
    struct stat a, b;
    tx_marks(old, none, blob, root, proj);
    if (there(none))
        return there(blob) ? 2 : 1;
    if (!there(old))
        return 0;
    if (stat(old, &a) != 0)
        return 3;
    if (stat(blob, &b) != 0)
        return errno == ENOENT ? 2 : 3;
    return (a.st_dev == b.st_dev && a.st_ino == b.st_ino) || same_file(old, blob) ? 1 : 2;
}
int keep_begin(const char *root, int proj)
{
    char old[PATH_N], none[PATH_N], blob[PATH_N], p[PATH_N], u[PATH_N];
    int k, fd, r = tx_open(root, proj);
    if (r) {                                             /* (one that could not be put back: first that) */
        if (r != 3)
            tx_finish(root, proj, r == 1);
        if (tx_open(root, proj))
            return -1;
    }
    tx_marks(old, none, blob, root, proj);
    tx_clear(root, proj);
    for (k = 0; k < TX; k++) {
        tx_path(p, sizeof p, root, proj, k, 0), tx_path(u, sizeof u, root, proj, k, 1);
        if (there(p) && link_new(p, u) != 0)
            break;
    }
    sync_dir(blob);
    if (k == TX) {
        if (there(blob)) {
            if (link_new(blob, old) == 0) {
                sync_dir(blob);
                return 0;
            }
        } else if ((fd = open(none, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644)) >= 0) {
            close(fd);
            sync_dir(blob);
            return 0;
        }
    }
    fprintf(stderr, "storage: project %d cannot be changed: %s\n", proj + 1, strerror(errno));
    tx_clear(root, proj);
    return -1;
}
void keep_end(const char *root, int proj, int ok) { tx_finish(root, proj, !ok); }
void keep_recover(const char *root)
{
    int i, r;
    for (i = 0; i < 32; i++) {
        if ((r = tx_open(root, i)) == 3)
            fprintf(stderr, "storage: project %d: a change was cut short, and cannot be read: left as it is\n", i + 1);
        else if (r) {
            fprintf(stderr, "storage: project %d: a change was cut short: %s\n", i + 1, r == 1 ? "put back as it was" : "finished");
            tx_finish(root, i, r == 1);
        } else
            tx_clear(root, i);
    }
}
