/* SPDX-License-Identifier: MPL-2.0 */
/* The RemoteFM1 root folder (default /data/UserData/RemoteFM1), and the storage thread.
 *
 *   firmwares/   <id>-<version>.rfm1m (the compiled firmware), .json (its manifest: the .rfm1's, with the SHA-256 of
 *                that file), .licenses.txt (the .rfm1's credits and licence sections)
 *   states/<id>/ flash.bin (the firmware's flash as it was left), state-NN.bin (the 32 state slots), each with a
 *                .json beside it (id, version, sha256, saved; "hash" the image's, "mem" the .mem's when there is one),
 *                and beside a state its working memory, state-NN.mem (memsnap.h: the firmware as it was, restored
 *                exactly; only for a module snapsafe.h knows, and only when its image is the .bin beside it)
 *   move/        settings.bin (rfm1cs's settings image), library.rmvl (its library blob), open-project (the slot),
 *                projects/move-project-NN.rfmmove (rfm1cs's project files, RMVP), and beside each
 *                move-project-NN.fx.json: its FX modules' own state (get_param "state"; R_PROJECT_LOADED's text),
 *                move-project-NN.fwK.bin / .json: its own copy of firmware slot K's memory (rfm1cs 0.13.0;
 *                projmem.h) and .fwK.mem its working memory (as a state's), .clip.fwK.*: the project buffer's
 *   audio/       a Fantasy CFW's shared samples (FM1VST docs/VIRTUAL-CARTS.md section 3: every cart reads them; the
 *                page puts WAVs here, web.c /api/files/audio)
 *   code/<id>/   a cart's own scripts and assets (read), data/<id>/ its own files (read and write): fsvc.c
 *
 * Writes go through a temporary file and a rename, so a power cut leaves the old file or the new one. */
#ifndef RFM14_STORAGE_H
#define RFM14_STORAGE_H
#include <stddef.h>
#include <stdint.h>

#include "rfm1cs/move.h"

#define ST_PATH 512
#define ST_FW_MAX 256

int st_init(const char *root);
const char *st_root(void);
/* root-relative path into out */
void st_path(char *out, size_t cap, const char *fmt, ...) __attribute__((format(printf, 3, 4)));
int st_mkdirs(const char *path);                         /* every directory on the way (the last one too) */
int st_write(const char *path, const void *b, size_t n);   /* atomic; 0 ok */
uint8_t *st_read(const char *path, size_t *n);           /* malloc'd (one spare 0 byte after), NULL: none */
int st_copy(const char *from, const char *to);

/* ---- the installed firmwares (firmwares/<id>-<version>.json) */
typedef struct {
    char id[RFM_MOVE_FW_ID_MAX], name[48], version[32], license[64];
    char source_url[256], sha256[65];
    char so[ST_PATH];                /* the .rfm1m */
    char json[ST_PATH];
} st_fw_t;
/* copy the bundled firmwares (a module's firmwares/ folder) that the root lacks; then list the root's. Sorted A-Z by
 * name. Returns how many (at most max) */
int st_fw_install_bundled(const char *bundled_dir);
/* a development build to try (the module's firmwares-dev/: make package DEV_FIRMWARES=..): each one installed as
 * st_fw_install_bundled does, and also over an installed <id>-<version> whose manifest names another .rfm1 (its
 * sha256): the same id and version, so the slots, states and projects that name it keep working. Returns how many */
int st_fw_install_dev(const char *dev_dir);
int st_fw_scan(st_fw_t *out, int max);
/* versions compared as dotted numbers: < 0, 0, > 0 */
int st_vercmp(const char *a, const char *b);

/* ---- the storage thread: jobs in, results out (the engine drains them on its own thread) */
enum {
    J_WRITE = 1,          /* path, data/len: written (no result); also to aux_path and path2 when set; text: the
                           * .json beside each (with the image's "hash" when text is set); act: bit k (0 path, 1
                           * aux_path, 2 path2) that target's .mem too: snap written there (its "mem" in the .json),
                           * or none: an older .mem there removed */
    J_FW_OPEN,            /* slot, id, path (the .rfm1m), aux_path (flash.bin): back with ptr (the instance made, its
                           * memory and data: fw_instantiate) + data (the flash, or none) */
    J_STATE_SAVE,         /* slot, index, id, data/len (the image), text (its .json), snap (its working memory, or
                           * none): back with used bits */
    J_STATE_LOAD,         /* slot, index, id, obj: back with data (the image; none: a failure), snap (its working
                           * memory, when the state has one for this very module and image; else none, why in memwhy)
                           * and ptr (an instance); act STA_NEW: no file (a fresh memory, data none), STA_UNDO: data and
                           * snap given (kept) */
    J_STATE_DELETE,       /* slot, index, id: back with used bits ((rfm1cs 0.13.0) the state moved into the state
                           * buffer first; value 1, the page's delete: not, the Move's buffer stays as it was) */
    J_STATE_SCAN,         /* slot, id: back with used bits */
    J_PROJECT,            /* kind (the act), index, value, data/len: rfm1cs_store_request */
    J_FW_FREE,            /* ptr: a stopped instance (fw_inst_t) freed (no result) */
    J_LOG_ROTATE,         /* value: the cap: the log (stderr's file) moved to <log>.1 when past it (no result) */
    R_PROJECT_LOADED,     /* (results) index, data/len */
    R_PROJECT_STORED,     /* index, data/len, value: used bits */
    /* the network thread's (catalog.h): one job at a time, in order */
    J_NET_INDEX,          /* used: the index hash in use, text: the keep list -> back as R_INDEX: ok (err), ptr: a new
                           * cat_t when the index changed */
    J_NET_DOWNLOAD,       /* id, text: the entry's files, total: bytes, data: the keep list -> R_DL_PROGRESS (id,
                           * value: 1..99) as it goes, then back as R_DL_DONE: ok (err), ptr: the new cat_t */
    J_NET_SCAN,           /* text: the keep list -> back as R_CATALOG, ptr: the new cat_t */
    R_INDEX, R_DL_PROGRESS, R_DL_DONE, R_CATALOG,
    /* (the storage thread's again) Schwung FX (fx.h) */
    J_FX_OPEN,            /* obj: the module (fx_mod_t), slot, index (kind), value (a generation): back with ptr (the
                           * fx_inst_t made, NULL with err) */
    J_FX_FREE,            /* ptr: an fx_inst_t closed (no result) */
    J_FX_STATE,           /* J_FX_OPEN's fields + data: a project's saved state (text) set on the opened instance here,
                           * off the engine thread (Schwung sets it on its loader thread too); back as the same job */
    J_FS_IO,              /* ptr: a Fantasy CFW's file request (fsvc.c), done on the file thread (no result: fsvc
                           * hands it back to its instance, which the engine reads between two calls) */
    /* (rfm1cs 0.13.0) the state buffer (one, the storage thread's, with its firmware id) and a project's firmwares */
    J_STATE_COPY,         /* slot, index, id: that state into the buffer: back with used bits */
    J_STATE_PASTE,        /* slot, index, id, text (the .json), value 1: also loaded (obj: an instance made, back with
                           * data, snap and ptr as J_STATE_LOAD's): the buffer (a state's image and .mem) stored as
                           * that state; back with used bits, ok 0 nothing pasted (no buffer, or another firmware's) */
    J_PFW_OPEN,           /* slot, index (the project), value (a generation), id, path (the .rfm1m) or obj (the same
                           * firmware's object: only its memory swapped), aux_path (the project's copy), path2
                           * (flash.bin): back with ptr (the instance; NULL with err), data (the copy when its json
                           * names id, else flash.bin, else none), snap (the copy's working memory, as a state's), ok (2
                           * the copy, 1 flash.bin, 0 a fresh memory) and match (the stored state equal to it, its
                           * working memory too, -1 none) */
    /* the page's States and projects (engine.c store_run, web.c /api/store): req set, the engine answers the page's
     * request when the job is back */
    J_SYNC,               /* nothing: back as it came (every job posted before it is done) */
    J_STATE_IMPORT,       /* slot, index, id, path (a folder: s.bin, s.json, s.mem: a state file the page sent), total
                           * (the firmware's flash size), value 1: also loaded (obj, as J_STATE_PASTE's): that state
                           * replaced (its image first, so one is always there; a new one's last: renames, one file
                           * system); back as J_STATE_PASTE's (err on a failure) */
    J_PROJECT_DUP,        /* index (a stored project), value (an empty slot): its FX state and firmware copies copied
                           * there, then its blob through the store (R_PROJECT_STORED); back with err on a failure */
    J_PROJECT_INFO,       /* index: that stored project's blob read (as the store reads it): back with data/len (none:
                           * nothing there), value -1 the file unreadable, -2 a newer project file than this host reads */
    /* (instruments, inst.h) with imod set J_FW_OPEN, J_STATE_LOAD, J_STATE_PASTE, J_STATE_IMPORT and J_PFW_OPEN make
     * an instrument instead (ptr: an inst_t), its data an image of its own (inst_img_*), no obj, no snap. A firmware
     * is never given an image that is an instrument's, nor the other way round: the bytes themselves say which (a
     * missing or wrong .json is no reason not to use an image whose header is this one's). ptr NULL with err: not
     * loaded; J_PFW_OPEN: the slot empty, its id and the files stay (what is there and cannot be used is kept before
     * anything is written over it: keep.h). A sound it does not say it took: it plays, memwhy says so, and the same.
     * J_FW_OPEN (by hand), and J_PFW_OPEN's path2: ok 1 the stored sound, 0 none there, 2 one there that could not be
     * used (memwhy why): it starts fresh. An instance back in ptr is the engine's: J_INST_CLOSE when it is not wanted */
    J_INST_CLOSE,         /* ptr: an inst_t the engine gave up: its last sound (locks let go) written to path, aux_path
                           * and path2 where set (not when it is the very image total says, inst_img_hash; 0: always), text the .json beside
     * each; then destroyed (no result). J_STATE_SAVE with imod set and no data: a new instance's sound */
    J_IMAGE_GONE,         /* path, id: the image there gone when it is not id's (id's instrument has no sound to write
                           * over it; no result) */
    J_PROJECT_IMPORT,     /* index, path (a folder: p.rfmmove, p.fx.json, p.fwK.bin / .json / .mem): the project
                           * there replaced (all of it or none: keep.h; the blob last, through the store); back with err */
};
enum { STA_LOAD = 0, STA_NEW = 1, STA_UNDO = 2 };   /* J_STATE_LOAD's act */
typedef struct st_job {
    int kind, slot, index, value, act;
    char id[RFM_MOVE_FW_ID_MAX];
    char path[ST_PATH], aux_path[ST_PATH], path2[ST_PATH];
    int match;                        /* J_PFW_OPEN: the stored state equal to the memory, -1 none */
    char *text;
    uint8_t *data;
    uint32_t len;
    uint32_t used;
    void *obj;                        /* J_STATE_LOAD: the running instance's fw_obj_t (a reference, given up by the job) */
    void *ptr;                        /* J_FW_OPEN, J_STATE_LOAD: back with the instance made (fw_inst_t; NULL with
                                       * err); J_FW_FREE's; R_*: the cat_t */
    void *imod;                       /* (inst.h) the instrument's module (inst_mod_t): this job is an instrument's */
    unsigned cpu_mask;                /* .. the cores its own threads may use */
    uint32_t gen;                     /* .. (the engine's) what the slot held or wanted when it was asked: a late one is
                                       * closed, never put in */
    void *snap;                       /* a working memory (memsnap.h ms_snap_t: the job holds a reference) */
    char memwhy[96];                  /* (a state or copy loaded without its working memory: why, "" none) */
    uint64_t total;
    int ok;
    char err[300];
    int req;                          /* a page's request (engine_store) this job answers, 0 none */
    struct st_job *next;
} st_job_t;

/* used: the project slots that hold a project (st_projects_scan) */
int st_worker_start(uint32_t project_used);
void st_worker_stop(void);            /* every job done first (a download under way is stopped) */
void st_post(st_job_t *j);            /* the worker owns it now (and its data / text); J_NET_* go to the network thread */
st_job_t *st_take(void);              /* a result, or NULL; free with st_job_free */
st_job_t *st_job_new(int kind);
void st_job_free(st_job_t *j);
/* the projects at start (the main thread, before the worker): the used slots; the open slot's blob into *blob */
uint32_t st_projects_scan(int open_slot, uint8_t **blob, uint32_t *n);
/* a project's FX state file (move/projects/move-project-NN.fx.json), slot 0..31 */
void st_fx_state_path(char *out, size_t cap, int slot);
/* (the kit, round C) the projects' own sound folders' home (Samples/RemoteFM1/Kits: kit.h kit_proj_dir): a project's
 * folder goes with it (deleted, cut, copied, pasted, duplicated; an imported one starts empty). "" none */
void st_set_kits_dir(const char *dir);
/* the states a firmware has stored (bit k: state-k), any thread */
uint32_t st_states_used(const char *id);

#endif
