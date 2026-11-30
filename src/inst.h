/* SPDX-License-Identifier: MPL-2.0 */
/* Schwung instruments (its "sound generators") on the firmware slots: docs/design/INSTRUMENTS-SPEC.md (its section 6:
 * the decisions), README "Instruments".
 *
 *   <modules>/sound_generators/<id>/module.json + its dsp ("dsp", else dsp.so): move_plugin_init_v2 ->
 *   plugin_api_v2_t (on_midi, set_param, get_param, render_block: int16 stereo, always 128 frames)
 *
 * The headers are Schwung's own (third_party/schwung-api, MIT); the parameters and pages are planned as the FX's are
 * (fx.c fx_plan), plus an instrument's preset lists. An id is "sw-" and the module's.
 *
 * ONE OWNER AT A TIME. Every call into an instance is made by its owner, and there is one:
 *   - the storage thread (SCHED_OTHER) while it is made (inst_open: the probe, dlopen, the module's init once a module,
 *     create_instance, the restore) and after it was given up (inst_close: the last save, destroy_instance);
 *   - the slot's render thread in between (inst_render; inst_turn, the state read: a turn of that same thread);
 *   - the instance's worker while it makes a slow set_param: the render thread hands it over with one atomic word
 *     (inst_t owner) and does not enter until it is handed back; meanwhile the slot is silent.
 * The engine's thread never calls a module. It only fills the instance's queue (inst_midi, inst_set, inst_lock,
 * inst_free) and reads results, always between two blocks: the render threads' go / done words order that.
 * Two instances of one module never render at the same time (a mutex a module, taken on render threads only): Schwung
 * has one audio thread, so a module may keep scratch memory it shares.
 *
 * A module is tried first in a child process (remotefm1-host --inst-probe DIR SO): a crash, a hang or a failure there
 * refuses it for this run. A crash later still takes the host down, as any plug-in would. */
#ifndef RFM14_INST_H
#define RFM14_INST_H
#include <stddef.h>
#include <stdint.h>

#include "fx.h"
#include "rfm1cs/move.h"

#define INST_MAX 64                 /* instruments listed */
#define INST_BLOCK 128
#define INST_STATE_MAX (256 * 1024) /* a saved sound's text; a longer one is refused, the stored one kept */
#define INST_HDR 56                 /* the .bin's header (inst_img_*) */
#define INST_SLOW_US 1000           /* a set_param that took longer is slow from then on (this run) */
#define INST_BUDGET 600             /* a whole slot's budget, permille of a core (--inst-budget): over it two seconds
                                     * running it is refused, as an FX is ("Too busy"). 60 %: a slot has a render
                                     * thread of its own, but three share three cores with the mix, the kit, the loops
                                     * and the FX, and a block at 60 % has 1.1 ms left */

typedef struct inst_mod {
    char id[RFM_MOVE_FW_ID_MAX];    /* "sw-plaits" */
    char mid[RFM_MOVE_FW_ID_MAX], name[48], abbrev[4], version[24], desc[512];
    fx_mod_t fx;                    /* its dir, so, parameters and pages (FX_INST) */
    int imax[FX_MAX_PARAMS];        /* each parameter's values: 0..imax */
    /* the core's view (rfm_move_inst_module): complete and fixed once probed */
    rfm_move_fx_module_t core;
    rfm_move_fx_param_t *cpar;
    rfm_move_fx_page_t cpg[FX_MAX_PAGES];
    /* (the storage thread's) the probe: 0 not yet, 1 passed, -1 refused (why) */
    int probed;
    char why[200];
    int state_ok;                   /* its "state" can be read and set back; 0: its parameters are saved instead */
    int lossy;                      /* .. but does not bring all of its values back: they are saved beside it (kind 3) */
    long need_kb;                   /* the memory its first instance took in the probe */
    uint8_t back_ok[FX_MAX_PARAMS]; /* the probe: set elsewhere and back, nothing else changed (not enough by itself) */
    uint8_t save_ok[FX_MAX_PARAMS]; /* .. and not a chooser (inst_chooser): its value may be set beside a state (kind 3) */
    uint8_t lock_ok[FX_MAX_PARAMS]; /* .. and nothing a note could stay on by (inst_risky): it may be locked */
    uint8_t slow[FX_MAX_PARAMS];    /* slow (atomic bytes: render threads set them, every thread reads them) */
    void *dl, *api;                 /* loaded once, kept (a module may have threads and exit hooks) */
    void *host;                     /* what the module was given (inst.c host_t), its own mailbox in it */
    void *mu;                       /* (pthread_mutex_t) one render at a time */
} inst_mod_t;

typedef struct {
    inst_mod_t mod[INST_MAX];       /* A-Z by name */
    int n;
} inst_lib_t;

/* 1: the id is an instrument's ("sw-..."); a firmware's id never is (catalog.c, storage.c refuse one) */
int inst_id(const char *id);
/* the modules under dir/sound_generators, A-Z; never NULL */
inst_lib_t *inst_scan(const char *dir);
inst_mod_t *inst_find(inst_lib_t *lib, const char *id);
void inst_lib_free(inst_lib_t *lib);

/* ---- a saved sound: "RFM1INST", u32 version 1, u32 kind, the id (32, NUL padded), u32 length, u32 FNV-1a of the text,
 * the text (kind 1: the module's "state"; 2: its parameters, "key=value" lines; 3, for a module whose state does not
 * bring all its values back: the state's length (10 digits, a line break), the state, the lines of the parameters that
 * may be locked, set after it where they differ). A firmware's image never starts so */
enum { INST_K_STATE = 1, INST_K_PARAMS = 2, INST_K_BOTH = 3 };
int inst_same_sound(const char *a, const char *b);      /* two states, the same but for rounded decimals */
int inst_img_is(const uint8_t *b, size_t n);             /* 1: an instrument's (its first bytes), whatever else */
uint64_t inst_img_hash(const uint8_t *b, size_t n);      /* never 0: the same image as the last one written? */
/* the whole of it checked, for this id: its text (NUL-ended, malloc'd) and kind; NULL with why */
char *inst_img_text(const uint8_t *b, size_t n, const char *id, int *kind, char *why, size_t cap);
/* out: INST_HDR + n + 1 bytes; returns INST_HDR + n */
uint32_t inst_img_make(uint8_t *out, const char *id, int kind, const char *text, uint32_t n);

/* ---- an instance */
typedef struct inst inst_t;
/* (the storage thread) the probe (once a run), the memory check, dlopen, create_instance, img restored when there is
 * one (NULL: as the module starts). NULL with err: refused. *bad: 0; INST_BAD with NULL: the stored sound is why, for
 * certain (damaged, another's, or an error of the module's own that it did not have before it): never write over it as it is; INST_UNSURE with an
 * instance: it plays, but it does not say what it was given (another way to write it, or it did not take it): keep the
 * stored bytes before the first write over them. cpu_mask: the cores the module's own threads may use (0: any) */
enum { INST_BAD = 1, INST_UNSURE = 2 };
inst_t *inst_open(inst_mod_t *m, const uint8_t *img, size_t n, unsigned cpu_mask, int *bad, char *err, size_t cap);
/* (the storage thread, the engine having given it up) what is still queued applied, its locks let go; img (NULL: not
 * wanted) gets its sound (malloc'd), the length returned (-1 none); then destroyed */
long inst_close(inst_t *x, uint8_t **img);
inst_mod_t *inst_mod(const inst_t *x);

/* (the engine's thread, between two blocks) into the next block, by frame (a block's: 0..127), the same frame as they
 * came. One note's messages, and a channel's notes, pedal and all offs, keep the order they were asked in whatever
 * their frames, so a note-off or an all off is never before a note-on asked earlier and never ends one asked later.
 * INST_AFTER: after all that is queued by now and before all that comes later (a Stop's, a mute's free of a lock) */
#define INST_AFTER 0xFFFFFFFFu
void inst_midi(inst_t *x, const uint8_t *b, int n, uint32_t frame);
void inst_set(inst_t *x, int k, int v);                  /* the knob's own value */
void inst_lock(inst_t *x, int k, int v, uint32_t frame); /* a step's, until the next lock or a free */
void inst_free(inst_t *x, int k, uint32_t frame);
void inst_all_off(inst_t *x);                            /* every note it holds or was sent by now let go, the pedals up */
/* (the slot's render thread) the block: what is queued, then render_block */
void inst_render(inst_t *x, int16_t *out);
/* (the slot's render thread, a turn of its own) its sound as it is now, the locks let go around the read: the length
 * at *img (the instance's own buffer, valid until the next turn), 0 the worker has it (try again), -1 none or too
 * long (why in inst_why) */
long inst_turn(inst_t *x, const uint8_t **img);
const char *inst_why(const inst_t *x);
/* (the engine's thread, between two blocks) */
int inst_busy(const inst_t *x);                          /* the worker has it */
uint64_t inst_ns(const inst_t *x);                       /* the time in its calls on the render thread so far */
uint32_t inst_changes(const inst_t *x);                  /* counts up with every knob's set */
uint32_t inst_inputs(const inst_t *x);                   /* .. and every message */
const uint16_t *inst_vals(inst_t *x, uint32_t *ver);     /* its knobs' values as it says them; ver counts up */
int inst_held(const inst_t *x);                          /* notes it holds now (tests) */
int inst_locked(const inst_t *x);                        /* parameters a lock holds now (tests) */
typedef struct {
    uint32_t blocks, muted, kept;                        /* blocks; silent ones; .. in which the worker had it */
    uint32_t slow_sets, dropped, over;                   /* the worker's sets; notes dropped meanwhile; floods */
    uint32_t worst_us, worst_set_us;                     /* the longest block; set (the worker's too) */
    int worst_set_k;                                     /* .. whose */
    uint32_t create_us, worst_turn_us;                   /* create_instance (with the module's init when it was the first);
                                                          * the longest inst_turn that read its sound */
} inst_stats_t;
void inst_stats(const inst_t *x, inst_stats_t *st);

/* the modules' log lines (rate-limited, kept in memory: never written on an audio thread): written now; called about
 * once a second on an ordinary thread */
void inst_log_flush(void);

/* 1: the parameter may choose a whole sound (its key or a name of it has preset, patch, program, bank, sample, file,
 * soundfont, instrument, kit, model or rom anywhere in it; a level's list_param or the like; its number of values is
 * asked for), or does something that cannot be taken back ("rnd", or the word init, reset, copy, swap, save, all ..):
 * never locked, whatever the probe found */
int inst_chooser(const fx_param_t *p);
/* 1: a lock of it could leave a note on or plays something of its own, which neither its value nor its state shows: a
 * transpose or octave between a note-on and its note-off, a hold, a latch, voices; a pattern, MIDI out, a pad's own.
 * Never locked; its value is still saved */
int inst_risky(const fx_param_t *p);
/* the child's side of the probe (main.c: --inst-probe DIR SO): 0 ok; what it found goes to descriptor 3 */
int inst_probe_main(const char *dir, const char *so);
extern int inst_probe_ms, inst_sweep_ms, inst_grace_ms;   /* the probe's times (the tests shorten them) */

#endif
