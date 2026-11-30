/* SPDX-License-Identifier: MPL-2.0 */
/* The images on disk (a firmware's memory, an instrument's sound: flash.bin, a state, a project's copy), each with its
 * .json and .mem beside it: never lost, never another one's. docs/design/INSTRUMENTS-SPEC.md section 7, decisions 4 and
 * 5. The storage thread's only (and st_init's, before it), but for keep_read and the pure ones.
 *
 * KEPT COPIES. Before an image that must not be lost is written over or deleted, its files are hard-linked beside it
 * as <bin>.kept-N, <bin>.kept-N.json, <bin>.kept-N.mem (N 1..8, never one that is there): no space needed, nothing
 * read, and every writer makes a new file and renames it, so a link never changes. The same bytes are kept once. All
 * eight used, or it cannot be linked: -1, and the caller must not write. Which must be kept: one marked (keep_mark: a
 * load could not use it, or does not know it took it) until it is kept; one there but not readable; a damaged
 * instrument's; one whose bytes, .json or folder (states/<id>/) say different owners; a project's copy with no .json
 * to say whose it is. One that is only replaced by its user is not.
 *
 * A WRITE (keep_write) makes all the new files first, each synced (a full disk changes nothing), then renames .mem,
 * .bin, .json, and syncs the folder. Where the .json there names another id it goes first: at no moment does it name
 * one and the bytes be another's.
 *
 * A PROJECT'S CHANGE (keep_begin .. keep_end) is all of it or none: its copies and FX state hard-linked as
 * .undo-NN.*, last the marker: a link to its project file (.undo-NN.old), or an empty .undo-NN.none when it has none.
 * The project file is the commit point: keep_recover (at a start) finds a marker and puts the old files back when the
 * project file is still the very one marked, else leaves the new ones. */
#ifndef RFM14_KEEP_H
#define RFM14_KEEP_H
#include <stddef.h>
#include <stdint.h>

#define KEEP_MAX 8

int keep_read(const char *path, uint8_t **b, size_t *n);   /* 1 read (malloc'd, one spare 0 byte), 0 none there, -1
                                                            * there, or not known, and not read */
int keep_is_image(const char *path);                     /* a .bin of states/<id>/, or a project's or the buffer's copy */
void keep_path(char *out, size_t cap, const char *bin, int n, const char *ext);   /* "" , ".json", ".mem" */
void keep_mark(const char *bin);                         /* kept before the next write or delete of it (this run) */
int keep_now(const char *bin);                           /* 0 kept (or none there, or kept already), -1 not */
int keep_check(const char *bin);                         /* keep_now where it must be: before a delete or a copy over it */
/* img as bin with js (its .json, NULL: not written; jm in its place when the .mem was written); mem 0: the .mem is left
 * alone, 1: enc (NULL: none, an older one removed). 0; -1: not written, what was there is as it was (an image that is
 * not its .json's or its folder's, an empty one, no room, the one there could not be kept) */
int keep_write(const char *bin, const uint8_t *img, size_t n, int mem, const uint8_t *enc, size_t en, const char *js,
               const char *jm);
int keep_drop(const char *bin);                          /* an image and its files deleted (keep_check first); 0, -1 */
/* from's files as to's (hard links; a copy where there are none), to's own replaced (keep_check first): 1; 0 none
 * there, or a firmware's with no .json (nobody's): to's gone; -1 a failure */
int keep_copy(const char *from, const char *to);
int keep_rename(const char *from, const char *to);       /* from's files moved over to's (what from has not: gone) */

int keep_begin(const char *root, int proj);              /* 0, -1 (nothing changed) */
void keep_end(const char *root, int proj, int ok);       /* ok: the new ones stay; else the old ones back */
void keep_recover(const char *root);                     /* at a start: every change a stop cut short */

int keep_put(const char *path, const void *b, size_t n); /* path.tmp written and synced: 0, -1 (none left) */
int keep_in_place(const char *path);                     /* path.tmp renamed to path: 0, -1 (the .tmp gone) */
#endif
