/* SPDX-License-Identifier: MPL-2.0 */
/* A test instrument that ends its process in the way its folder's name says (the tests copy it under each name):
 * -segv, -abrt, -kill, -exit3, -exit0, -hang as it is made; late-* the same at its first set_param of "go" past the
 * probe's "ok"; drop-* as it is destroyed; threaded: from a thread of its own. Any other name: it is a good one */
#include "../guard.h"
#include <pthread.h>
#include <signal.h>
#include <unistd.h>
typedef struct { int v, destroyed; } s_t;
static char HOW[64];
static int GONE;
static void end(void)
{
    const char *h = strrchr(HOW, '-');
    h = h ? h + 1 : "";
    if (!strcmp(h, "segv")) raise(SIGSEGV);
    if (!strcmp(h, "abrt")) abort();
    if (!strcmp(h, "kill")) raise(SIGKILL);
    if (!strcmp(h, "exit3")) _exit(3);
    if (!strcmp(h, "exit0")) _exit(0);
    while (!strcmp(h, "hang")) g_nap(1000);
}
static void *create(const char *d, const char *j)
{
    const char *s = strrchr(d, '/');
    (void)j;
    snprintf(HOW, sizeof HOW, "%s", s ? s + 1 : d);
    if (!strncmp(HOW, "now-", 4))
        end();
    return calloc(1, sizeof(s_t));
}
static void destroy(void *i) { if (!strncmp(HOW, "drop-", 5)) end(); GONE = 1; free(i); }
static void midi(void *i, const uint8_t *m, int n, int src) { (void)i, (void)m, (void)n, (void)src; }
static void set(void *i, const char *k, const char *v)
{
    if (!strcmp(k, "go")) {
        if (GONE && !strncmp(HOW, "late-", 5))           /* (the probe destroys its second instance right before "ok") */
            end();
        ((s_t *)i)->v = atoi(v);
    }
}
static int get(void *i, const char *k, char *b, int n) { return !strcmp(k, "go") ? snprintf(b, (size_t)n, "%d", ((s_t *)i)->v) : -1; }
static void render(void *i, int16_t *o, int n) { (void)i; memset(o, 0, (size_t)n * 4); }
static plugin_api_v2_t API = { MOVE_PLUGIN_API_VERSION_2, create, destroy, midi, set, get, NULL, render };
plugin_api_v2_t *move_plugin_init_v2(const host_api_v1_t *h) { (void)h; return &API; }
