# Schwung instruments on Tracks 1-3: the build spec

2026-11-29. The owner asked to load a Schwung instrument on a track in place of an FM-1 firmware, gave the browser's
design (the jog's click switches the two lists; the one used last is remembered) and approved the mock-ups:
`ChoralRootFM1/AbletonMove/instruments-design-r1/instruments-v2-sheet.png` (`make_instruments_v2.py` draws them).
**The mock-ups are the design. Where this file and they differ, the mock-ups win for what is on the screen and pads,
this file for how it works.**

## 1. What the player gets

1. **The browser** (a Track 1-3 double click) opens on the list used last: Firmwares or Instruments. With **nothing
   selected** a jog click switches to the other list: the pads change at once, its name shows for 1 s (with two marks:
   which of the two). With one selected a jog click, or a double tap on its pad, loads it, as today. Back: nothing
   selected, then out, as today. The choice is in the settings (kept when RemoteFM1 closes; older files: Firmwares; the
   settings' size stays compatible both ways, as earlier additions did it).
2. **Instruments' list:** its own banks of 32 pads, A-Z by name, each in its own colour, its module.json `abbrev` (two
   letters) in the grid. Favourites (step 1), All (step 2), Sample (favourite), knob 1 (colour), knob 2 (its place in
   Favourites) and Random (step 13, instruments only) work. Favourites are per list: a firmware's never shows among the
   instruments. The categories, tags and step 16 (Fantasy) are the firmwares': dark and dead here, and so is the catalog
   (Mute). A click with the catalog, its info, States or Capture showing keeps its job. The other list's selection and
   bank are kept while the browser is open. No instruments installed, or a host without the capability: the click does
   nothing new, and the list is always Firmwares.
3. **The selected one's screen:** its name, the framed wave, its description, "Instrument 0.5.1" (the mock-up's 4).
4. **Loaded:** the slot plays it. It has no FM-1 panel: it opens in a note layout (the slot's own if it is one, else
   Scale). In the held Track's menu pads 1 and 2 (FM-1, the takeover) are dark and dead; Scale, Chroma, Drum, Octave,
   States and Latch stay. The slot's remembered layout must not be lost: a firmware loaded there again gets its own
   layout back. Nothing may reach the FM-1 layout, its knob page or a takeover for an instrument's slot (the settings
   and a project as they load, a slot switched to, a page's command): those fall back to the note layout.
5. **Its knobs:** the knob pages of a track whose target is an instrument are TRIG, then the instrument's own pages,
   then CC banks 1-4 (no FM-1 page, no ENGINE page; the strip has that many cells). An instrument that lists no controls
   has TRIG and the CC banks only. The resting screen on an instrument's page is the mock-up's 5: a title bar (its name,
   "1/2"), the eight knobs' short names and values, the page marks; a touch or a turn shows the parameter as an FX
   parameter's does (one fixed text size while it changes, as the looper's values: never a size that follows the text).
   The jog turns the pages. Long value words are cut to fit their cell, never drawn over the next.
6. **Step locks:** a held step + a knob on an instrument's page sets that parameter **on that step only**; the next step
   without one goes back to the knob's own value (so does Stop). While a step is held the page shows the step's values,
   the locked ones marked as today's CC locks are; Delete held + the knob (as the CC locks' own gesture) clears one;
   undo, copy, cut, paste, duplicate, double and clip copy carry them, as CC locks. **This is new: ENGINE (ep1) locks
   were never built.** Do not build those.
7. **Everything else as for a firmware:** live pads with velocity, aftertouch and pitch bend where the track sends them,
   the sequencer, arp, latch, MIDI FX, the slot's level, pan and sends, the Mixer and its meters, Routing (the track
   filter; another firmware's MIDI out may be routed **to** it; its own MIDI out goes nowhere), the sampler (its slot as
   a source, its name in the take's file name), stems, the looper (its slot, Played, Pads), Listen, the status. MIDI
   start, stop and clock reach it as they reach a firmware. Two slots may hold the same instrument.
8. **Projects and States:** a project keeps each slot's instrument (its id) and its sound; loading one brings both back;
   duplicate, delete, clear and the page's download / upload / import carry them. States work as for a firmware: pad 1
   the project's own sound, 2-32 the library shared by all projects, New (a fresh instance), Undo, Copy, Delete, reset.
9. **A missing or refused instrument** (removed, crashed in its probe, too busy, no memory): what a missing firmware
   does. The project **keeps** its id and sound untouched, so it comes back when the module does. Never overwrite a
   stored sound with that of an instance which did not restore.

## 2. What is listed

`<modules>/sound_generators/<id>/module.json` with its `dsp.so` (module.json's "dsp" when named). Left out: `linein`
(it is the line input) and `fm1-spike` (it needs its own firmware). Both are named in one place in the code with the
reason. Only modules with `move_plugin_init_v2`. A module whose files are incomplete is not listed. At most 64. The
text is untrusted: lengths bounded, non-ASCII skipped, sizes checked.

**Ids:** `sw-<module id>` everywhere an id goes (the core's list, the slots, projects, States' folders, the library's
favourites and colours, the page). Check that no catalog firmware id can start with `sw-` (and refuse one that does); a
module id that does not fit `RFM_MOVE_FW_ID_MAX` with the prefix, or has a character a firmware id may not, is not
listed. The firmware catalog, its updates and downloads never see them.

## 3. The core (rfm1cs-abletonmove, branch `instruments`)

- A capability, off unless the host asks (`rfm_move_fw_caps`; `caps` is a `uint8_t` whose values are 1 .. 64 today: use
  128 and check nothing truncates or sign-extends it). **Without it every screen, light, action, byte of a project and
  of the settings is as before;** the existing tests pass unchanged, and no stored reference picture changes.
- The instruments are entries of the same `rfm_move_fw_list` with a new flag, so `FW_LOAD`, the slots' ids, the
  library, projects and States work by id. Check every reader of the list for an assumption that an entry is a firmware.
- A slot's parameters: use the FX's own types (`rfm_move_fx_module_t`, its params and pages: names, words, ranges,
  units) and the FX's drawing and turning where they fit. The host gives a slot's (NULL: none) and its values; the core
  sends a new action when one is turned (merged to one a parameter per `rfm_move_seq_advance`), and another, or the same
  with a flag, for a lock's temporary value and its release. A lock never changes the knob's stored value. The values
  are part of the host's saved sound, not of the core's project.
- Every value of a list or whole-number parameter must be reachable (a preset number past 127 too). Where the FX's
  0..127 cannot hold it, carry a wider value for instruments; do not change the FX's behaviour. A parameter whose value
  does not fit a lock's byte has no locks (a held step shows it dim; the knob does nothing there).
- **Locks' storage:** `rfm_move_lock_t` (clip, step, cc, val) as it is; **no new project version.** cc 0..127 are CC
  locks, 128..134 TRIG, 136..251 the kit's on the kit's tracks. An instrument's parameter k uses 136 + k on a clip of a
  track that does not play the kit, k <= 115; past that no locks. The rules that must hold: a kit track's locks are
  never read as an instrument's, or the other way round; a lock is sent only while the track's target is an instrument
  whose parameter k exists; a lock past the instrument's parameters is kept, unsent; a track routed elsewhere and back
  keeps them. Say how the same clip is kept safe when its track moves between the kit and an instrument (find out what
  the kit does today; if they can be confused, choose the safest rule, and document and test it). An **older** build
  that loads such a project must not crash or send anything odd: check its handling and say what it does.
- A lock's time is sample-accurate where the host can do it: it goes with its step's notes, before them, with their
  frame. Micro-offsets, ratchets, swing, live recording and a loop of one step must not leave a value stuck. Stop, a
  clip change, mute, a slot switch, unload, a project load, a routing change: the base value is restored.
- Speech (the screen reader) says the lists, the names, the parameters and their values, as it does for FX and firmwares.
- The browser build (`web/`): it compiles (its sizes constants too), its smoke test passes; no instruments there.
- README (a section), CHANGES, and tests for every rule above in a new `tests/move_inst.c`.

## 4. The host (remoteFM14Move, branch `instruments`)

- **`src/inst.c`, `src/inst.h`:** scan, probe, open, close, MIDI, render, parameters, state; `third_party/schwung-api`'s
  headers (read `plugin_api_v1.h`'s threading contract and `fx.c` first). Share fx.c's parsing and planning (refactor it
  to be shared, with its behaviour and tests unchanged). `host_api_v1` must be whole and safe: zeroed past what is
  filled, no NULL call a module is allowed to make unguarded, `mapped_memory` never the real mailbox (say what modules
  that read audio input get: silence in a buffer of ours), the clock and tempo as the FX get them. `log` is rate-limited
  and bounded; it does no I/O on an audio thread.
- **Probe first:** in a child process with a time limit, as the FX's: dlopen, init, two instances, a note, some blocks,
  its state and back, destroy. It must catch a crash, a hang, a NaN-like or endless blow-up (int16, so: a timeout). A
  failed one is refused with its reason and not retried in this run. The child must not touch the Move's hardware, the
  network port or the data folder.
- **Threads.** dlopen, create, the state's restore and destroy: the storage thread (with the memory check a firmware's
  load has: `fw_mem_free_mb`). Everything live (MIDI, render, parameters) on **the slot's render thread, in the block's
  order** (`rthr_*`, `slot_render`), never two calls into one instance at once, never with the engine's locks held. The
  serial mode (`--threads 0`) works. A module's own threads inherit our scheduling: create it from a thread that is
  SCHED_OTHER on cores 0-2 and check they are not left real-time.
- **Slow calls.** A live set_param may read files. Time each one. A parameter that took over 1 ms once is slow from then
  on, for that module in this run, and its later sets run on a worker while that slot alone is silent (faded out and in,
  not clicked), in order, merged to the latest value; notes meanwhile are held back or let go safely (**no stuck note**).
  Its locks are ignored (too slow for a step). The other slots, the kit and the loops never wait for it.
- **Busy.** An instrument over the budget (the same rule as the FX's; choose and document its number for a whole slot)
  for long enough is refused as "Too busy", as an FX is. Count its cost in the slot's CPU figures.
- **The sound saved** is the module's own "state" text (up to 256 KB; say what happens past that: refused, the stored
  one kept, logged). Read it on the render thread's turn only (never while it renders), at the moments a firmware's
  memory is saved and after its parameters change (debounced as today). Files are written as today: a temporary file,
  fsync, rename, on the storage thread. They keep the stores' names where they can, with the instrument's id and a
  format tag inside, so that a firmware's image is **never** given to an instrument or the other way round, even if a
  file is renamed or an older build wrote it. Say what an older build does with such a project. If the module has no
  state, or it is refused: its parameters' values are saved and set again.
- **`fw_t` is everywhere** (`SL[s].fw`). Go through **every** use in engine.c (and web.c, files.c, storage.c, fm1link.c,
  fmreader.c, takeover, readouts, ep1, ain1, States, snapshots, the page's mini screen, Listen, the test API) and give
  each a defined answer for an instrument's slot: no NULL or stale `fw_t` is ever read. List them in your report. The FM-1
  over USB-A or Wi-Fi with an instrument active: the plug screen it shows with nothing loaded, no keys sent through.
- **The page** (web): the slot's name in the chips, Mix & FX, States and projects. No FM-1 panel for it: say so in a few
  words in its place, no broken panel, no console error. No picker for instruments on the page in this build (say so in
  CHANGES). A page's load of an id that is not installed is refused as today.
- **Tests:** small generators of our own in the same way as `build/fxmods` (a sine with a few pages, an enum, a preset
  number past 127, a state; one that crashes in create; one that hangs; one slow in set_param; a CPU hog; one with no
  parameters and no state), unit tests and a new `tests/inst_e2e.sh` in the suite: the browser's click and its memory
  over a restart, a load, notes heard, knobs, locks heard and gone on the next step, the Mixer's meter, a sampler take
  and a loop of it, States, a project saved / switched / restarted / duplicated, a module removed and put back, a
  firmware and an instrument swapped in one slot, every refusal. Use a sanitizer build for the new host code where the
  image can run it. Thread problems are the real risk here: argue them in the report.
- help.json (a short Instruments page: the screen's width and the other pages' style), CHANGES, README, LICENSES if
  needed. `VERSION` stays 0.7.0-dev.

## 5. Rules

- Work only in `remoteFM14Move-instruments` and `rfm1cs-abletonmove/.claude/worktrees/instruments` (branches
  `instruments`). Never touch another worktree. **The looper branches may get small fixes meanwhile: do not merge them.**
- No ssh, no Move, no install, no push, no tag, no release, no publish, no network beyond what `make` already does.
- The owner's module copies (untrusted data, in the session's scratchpad under `schwung-sg/`) are for an **offline**
  container only (`--network none`, mounted read-only), never run natively, never committed or copied into the repos.
- No GPL code in (Elasticat's, or a module's). Schwung's API headers are MIT and are here already.
- The UI shows; it does not explain: few words, large shapes. Nothing jumps between modes by itself.
- Follow the code's own style. Never weaken or delete a test to make it pass; a changed expectation needs a reason.
- dcg (a command hook) blocks `rm -rf`, `git reset --hard`, `git restore`, `git checkout <ref> -- <path>`, redirects
  into variable paths and more. Never work around a block: use another, plainly safe way, or say what it stopped.
- Kill only by exact PID. No windows in front. Simulator processes use their own ports and folders.
- Commits: small and often, on the two branches; the message's last line
  `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`. Never stage `docs/move-page-*.png` or `.DS_Store`.
- The host's core submodule: fetch from the core worktree's path, then `checkout --detach FETCH_HEAD`.

## 6. Decisions (the implementer's, 2026-11-29)

**What says "an instrument".** The id's `sw-` prefix, with the capability on (`rfmv_inst`, the host's `inst_id`). Not the
list: a module that is missing, or a list not given yet, must not make its slot a firmware's. `rfm_move_fw_t.inst` only
says which list an entry is in. The engine keeps the catalog's entries first (their indexes stay `rfm_move_fw_installed`'s)
and the instruments after them, A-Z.

**In the engine** a slot's `on` stays "a firmware runs here: `fw` is valid", and an instrument is a separate pointer
`SL[s].in` with `on` 0. So every line that reads `fw` behind `on` gives its empty slot's answer for an instrument by
construction, and what an instrument does have (MIDI, sound, level, states, names) is added line by line.

**The list last used** is `settings.fw_inst`, saved in bit 3 of Popup size's byte (as Low Octave's bit 2): no new size, an
older core masks it off. The view keeps one bank a scope for each list. The scope (Favorites / All) is one setting; a list
with no favourites of its own shows All, as today.

**The layout.** `slot[].lay` (settings, project) is always the firmware's and is never written while an instrument is
there. An instrument's slot has its own, `m->il[s]`, always a note layout: the slot's own when that is one, else Scale, as
it is loaded. Its changes are kept in `il` and, across a restart, in the saved layout of the slot's track (`tr[].layout`,
which a note layout has always written): a project's load starts from there. `set_slot_lay` refuses FM-1 and the takeover
for such a slot, and every reader goes through one function (`rfmv_lay`).

**Knob pages** keep their numbers (TRIG 0, FM-1 1, ENGINE 2, banks 3..6); an instrument's page p is 16 + p, after TRIG. A
track's remembered page that is not there now falls back when shown: FM-1 or ENGINE to the instrument's first page (none:
TRIG), an instrument's page to FM-1. A track's **target** is the slot played if the track reaches it and something is
loaded there, else the lowest loaded slot it reaches; a track the kit plays has none.

**Parameters.** `rfm_move_fx_param_t` gains `imax` (an instrument's values are 0..imax; 0: 127, a list's its words) and
`nolock`. The host gives a slot's with `rfm_move_inst_module(m, slot, module, values, n)` (a new instance: it holds no
lock; NULL: none), changed values with `rfm_move_inst_values` (a knob turned in the last 500 ms keeps its own) and a
parameter that became slow with `rfm_move_inst_nolock`. The core sends one action, `RFM_MOVE_ACT_INST`, with `op` SET
(the knob's own value; merged, the latest, at `rfm_move_seq_advance`'s start), LOCK (a step's value from its frame on) and
FREE (back to the knob's own). A whole number's values are its own steps (hi - lo, up to 32767); a float's 0..127, as an
FX's. The knob's own value is the host's and the module's text of it, not the 0..127 of it: FREE puts back exactly what
was there.

**Locks** are cc 136 + k, k 0..115, value 0..254 (so `imax` <= 254), on **tracks 1..12 only**. The kit's locks use the
same numbers on tracks 13..16 and stay there when such a track is routed elsewhere (nothing converts or clears them
today), so nothing in a lock says which it is; the track is the one thing that cannot change under a clip. So a clip on
tracks 13..16 never has an instrument's locks, whoever plays it (its held step shows the values dim, its knobs do
nothing), and the kit never reads tracks 1..12. Copies can carry one into the other's place: a paste, a duplicate or a
track's copy across that border leaves 136..251 out. A project of a build before this one may hold a kit clip's locks on
tracks 1..12 (copied there by hand; nothing read them). A project saved here says so in bit 1 of its flags byte (byte 5,
whose other bits no reader checks); a project without it gets its 136..251 locks on tracks 1..12 removed as it loads, with
the capability on. So a project that an older build edits and saves loses its instrument locks at its next load here,
and only them: a stray value on a sound is the worse of the two. A core without the capability keeps the bit it loaded.
An **older build** loads such a project (136..251 are valid lock numbers in any clip since version 14): it sends
nothing for them (a clip sends cc < 128 only, the kit reads its own tracks), keeps and copies them, and the slot is a
missing firmware whose id and sound it keeps.

**When a lock is sounded.** A step is *entered* before its first note that sounds (with that note's frame: early micro
notes, swing and late notes included), before each later hit of it when another step has been entered since, and at its
own time (its first note's, else the swung grid) when it has none. Entering a step makes the locks in effect exactly
that step's: new or changed ones are LOCKed, the rest FREEd. A step that does not play (its condition, chance, a muted
or not soloed track, a dead step), no step at all, a stop, another clip, another target or the track routed away all
enter "nothing". Two tracks holding the same parameter: the one let go gives way to the other's value.
**Schwung renders whole 128-frame blocks** (its header), so a block's messages are given in frame order at that block's
start: a lock is exact to the block (2.9 ms) and always before its note.

**Which parameters have locks.** Not those past 116 or 255 values; not slow ones; and not one that does not come back:
the probe sets each parameter elsewhere and back and compares the module's "state" (or, when that changes by itself or
is not there, every other parameter's value). A preset number that overwrites the rest has no locks, so a lock can never
change the knob's own sound. A probe cut short leaves the rest of its parameters without locks.

**Threads.** One instance has one owner at a time. *Loading* (dlopen, the init, once a module; create; the restore) and
*closing* are the storage thread's, before the engine has the pointer and after it has given it away. Between them it is
the slot's render thread's: the engine only appends to the slot's queue between two blocks (the go / done handshake
orders it), and the state is read by a turn of that same thread (`rthr_turn`), not by the engine. A slow set hands the
instance to its worker (a thread made in `inst_open`, so it is SCHED_OTHER as the storage thread is) by one atomic
owner word; while the worker has it the render thread writes silence and does not enter. Two instances of one module do
not render at the same time (a priority-inheriting mutex a module, taken only on render threads): Schwung has one audio
thread, so a module's static scratch is safe there.
Notes while the worker has it: new notes are dropped, note-offs and everything else are kept and given before the next
block; if they do not fit, every note it holds is let go, the pedal up.

**Beside the looper branch's boot thread** (host 61c7f51, merged later by the coordinator): a slot's `fw_t` may be in
use on `rfm1-boot` while its `on` is 0, so nothing here reads `SL[s].fw` with `on` 0 (an instrument's slot always has
`on` 0); an instrument's MIDI branches off before `slot_midi`'s own check. What a slot holds changes only in
`do_deferred` or `do_results` (a "Too busy" found in `housekeeping` is queued as a deferred action). `render_block` may
run inside `slot_boot`: `slot_unload` clears `SL[s].in` before any block can be rendered.

**The sound on disk** keeps the stores' file names and their .json (its `id`). The `.bin` is `RFM1INST`, a version,
a kind (1 the module's state text, 2 its parameters as `key=value` lines), the id (32 bytes), the length, an FNV-1a, the
text. A firmware is never given bytes that start with that, an instrument never bytes that do not, or another id's.
At most 256 KB; more is refused (logged), the stored one kept. It is written at a firmware's moments and 2 s after its
last change (30 s while it is only played), when it differs. Locks are let go around the read and set again.
A stored sound that cannot be read or that the module does not take (it answers with the sound of a new instance
though the stored one is another) is **not** overwritten: a project's slot fails and keeps its id and file; a load by
hand starts fresh and moves the old `flash.bin` to `flash-kept.bin`.

**Busy.** The FX's rule (over the budget two seconds running), with a whole slot's number: 60 % of a core
(`--inst-budget`), the time of every call into it on its render thread. The project keeps its id and its sound, saved
as it goes.

**Pages from the module itself.** Several modules list no parameters in module.json and answer `get_param`
"ui_hierarchy" / "chain_params" instead. The probe's child asks; the host plans from the answer (checked as any other
text) only when module.json gave none. A `max_param` (a SoundFont's preset count) and a preset list (`list_param`,
`count_param`) are asked for there too, so every preset can be reached.

## 7. Where it stands, and the coordinator's decisions (2026-11-29, after the first builder)

**These decisions win over sections 1-6 where they differ.**

1. **Tracks 13-16 never have instrument locks:** accepted (the kit's numbers).
2. **An older build that saves a project loses its instrument locks:** accepted (a stray kit value on a sound is worse).
   Say so in the README and CHANGES.
3. **The held Track's menu:** the mock-up's caption is "The layout menu, **as now**", so its drawing is a simplification.
   Keep today's menu: the scales lit, and the screen with the key and the 16 tracks (the steps select and route them).
   Only pads 1 and 2 are dark, and the title names the instrument. **The core now draws the mock-up's simpler screen
   instead: put today's back,** with a test that the 16 tracks are drawn.
4. **A stored sound and its restore.** Empty the slot (id and file kept) only when it is certain: no such module, a
   refused probe, create failed, a damaged or foreign file, or the module's own `get_error` after the restore. A
   different answer from `get_param("state")` is **not** proof (text formats differ, a default is a valid sound): the
   instrument then plays, and before this run's **first** write over that file the stored bytes and their .json are kept
   beside it under a new name that never replaces an earlier one (`.kept-1`, `-2`, ..; at most 8, then nothing is
   overwritten: refused, logged).
5. **No image is ever lost** (the first builder's list): a firmware whose slot finds an instrument's image, or the other
   way round, or another id's, gets the same protection as 4 **before** its first autosave, on every path that loads or
   writes one (a project's copy, flash.bin, States, undo, import, paste). `J_PFW_OPEN` checks the header's id, not only
   the .json's; a missing or wrong .json with a valid header is used, not started fresh over. An image and its .json are
   always kept together. Each has a test that fails without it.
6. **Which parameters may be locked: be strict.** The probe's "set it elsewhere and back" passed for a preset. It may
   stay as a second check, but a parameter is first left out when it looks like a chooser: its key or name has preset,
   patch, program, bank, sample, file, soundfont, instrument, kit, model or rom as a word or part of one (case does not
   matter); it is named as a `list_param` by the module or by any of its pages; it is the `count_param` or `max_param` of
   one, if that can be set; or its number of values comes from a `count_param` or `max_param`. The other parameters on
   a page with a `list_param` follow the normal rules: the whole page is **not** left out (the coordinator, 2026-11-29). Anything doubtful has no locks. The module's own "engine" or "algorithm" list (Plaits' Engine) may be
   locked if the probe passes it. Test with a module that fools the probe.
7. **A lock is exact to the block** (2.9 ms), before its note: accepted.
8. **Stuck notes: zero tolerance.** Failures 5 and 6 of the first builder's last run are treated as real until their
   cause is known. Never fix one by moving its test's timing.
9. The looper branch (host 61c7f51, core 84d6f9c) is **merged** here. Do not merge again.

**Built and checked:** the core's side, by `tests/move_inst.c` (rerun it after item 3). **Written, not working:**
`src/inst.c` (its unit test had 6 failures, and it was changed after that run without being built). **Written, never
built:** the storage and catalog changes. **Not started:** `main.c` (wire `--inst-probe` first: the probe starts this same
program with it; without it a probe would start a second host), the engine, the page, `inst_e2e.sh`, the suite, the docs,
the real modules, the screens. `unit.c` has not been run since fx.c's planner was shared: run it first.

### The three stages (one builder each, in order; each ends tested and committed)

- **A. The module host and the sounds on disk.** Core item 3 above. Build; `unit` (the FX tests) first; `--inst-probe` in
  main.c; `inst.c` right, every failure explained; storage with decisions 4-6; plain, ASan + UBSan and TSan runs of the
  inst and storage unit tests; the protections taken out one by one. Then the 25 real modules, offline: it is the best
  test of `inst.c`, so it comes here, before the engine.
- **B. The engine.** Every `fw_t` use classified; load, unload, MIDI, render turns, parameters and locks, level and
  sends, "Too busy", projects, States, undo, the merged browser list, speech, the status; the looper, sampler and kit
  beside it; `tests/inst_e2e.sh`. The existing suite passes.
- **C. The page, the docs, the screens,** the whole suites, the mutation checks of the engine's protections.

## 8. Stage A, as built (2026-11-29). Where it differs from section 6, this is how it is

`src/inst.h`, `src/keep.h` and `src/storage.h` have the contracts; this is only what changed.

**The order of what is queued.** By frame, the same frame as it came; but one note's messages, and a channel's notes,
pedal and all offs, keep the order they were asked in whatever their frames (a live note-off has frame 0, a step's
note-on 64). `inst_all_off` is after every note-on asked before it and before every one asked after. A lock's, a free's
and a set's order is their frames; a free that must be after all that is queued (a Stop, a mute) has the frame
`INST_AFTER`. Each note-on is counted, and an all off gives as many note-offs. A full queue gives up the knob or lock
that a later one replaces anyway, then a message that lets nothing go; a lost message lets every note go. The test is
random play against a model (`inst_test` "stress": its seed is printed, `INST_SEED=` runs it again; the seeds that found
something are kept).

**Which parameters may be locked.** Not a chooser (decision 6); not one whose words say it does something or works on
all at once ("rnd" anywhere; the words init, reset, copy, swap, save, all ..); and only what the probe has seen come back
exactly: it says the value it was given (a button does not), no other parameter says anything else meanwhile (a pad's
picker), another pad's note is played before it is set back (a value of the last played pad would be set on the wrong
one), and then every parameter's value **and** the state are what they were. Once at its two ends in an instance as it is
made (Granny's quality holds its density to a limit that only the default is past), then with the others moved, twice.

**The probe** refuses every end but its success line, its last line and an exit of 0 (a signal, another exit, an exit
of 0 from inside the module, a hang; in its parameters too), and the reason names the parameter and value it was at. It
starts `/proc/self/exe` itself, so it still works when an update has replaced the host's file. The child ends with the
host, and is the one to go when memory runs out.

**The stored sound** has a third kind (3): the module's state **and** the values of the parameters that may be locked,
for a module whose state does not bring them all back (the probe finds out: Hera's volume). The state is set first, then
only the values that differ. "The module's own error" of decision 4 is one it did not have before its stored sound (an
SF2 Player without its SoundFont always has one).

**The images on disk** (`src/keep.c`, a firmware's and an instrument's, on every path): kept copies are hard links
`<bin>.kept-N` with `.kept-N.json` and `.kept-N.mem` (N 1..8), not `flash-kept.bin`. A write makes every file first,
then renames them; a project's change is all or none (`.undo-NN.*`, put back at the next start: `keep_recover` in
`st_init`). The engine opens a project's slot without flash.bin (path2 empty), so a copy that could not be used starts
fresh and then both are written: both are kept.

**Each module has its own mailbox**: two modules render at once, and one for all of them was a race.

**Notes over a change of pitch, and a hold (the coordinator's review of stage A).** Braids looks for a note-off's voice at
the pitch it would have *now*: its Octave changed while a note sounded (by a lock's start or end, or the knob) left the
note on for good, and an all off did not end it, while the host held none. HUSH ONE's Hold, locked over a short step,
left its note on. The survey had not looked: it only compared what the host holds. So:
- `inst_risky`: transpose, octave, hold, latch, voices, polyphony, mono, legato, rhythm, pattern, midi and a pad's own are
  never locked. `save_ok` is what `lock_ok` was: their values are still saved beside a state that loses them (kind 3).
- A knob of transpose or octave lets the notes that are held go first (a slow one: just before its hand-over, with the
  module's mutex held). Nothing held: nothing is sent. Other knobs leave notes alone.
- Tests: `inst_test` "shifted" with `testshift`; each part taken out fails it. All 22 real modules, a new instance a case:
  every lock at both ends in three orders (lock, note, free, off; lock, note, off, free; note, lock, off, free), and
  every knob at both ends under a note: silent within 20 s, except sounds that also ring when set before the note. Ten
  of them made no sound, or next to none, with that note (Forge, Granny, KrautDrums, MrDrums, MrSample, Multisampler,
  Radio Garden, Sample Slicer, SF2 Player, TinySID): for those only the words protect. Surge XT and Weird Dreams have
  no locks.

**The coordinator's answers:** MrHyde stays refused. Both readings of decision 4 (only a new error counts; an unusable
flash.bin is kept and it starts fresh) are accepted. Surge XT's change of HOME is accepted (the host reads neither).

## 9. Stage B: the engine, as built (2026-11-30)

`src/engine.c`, "instruments" (and "an instrument made by the storage thread"); tests: `tests/inst_e2e.sh`.

**Every use of `fw_t` / `SL[s].fw` / `SL[s].on`.** An instrument is `SL[s].in` and its `on` is 0 (also while a firmware
starts on `rfm1-boot`). `slot_has / slot_id / slot_name / slot_ver / slot_is` say what is there, of either kind.

| Use | An instrument's slot |
|---|---|
| KEY, PRESS, BTN, TURN, the takeover's and ep1's actions, EV_RELEASED, `engine_fm1_in` (the page's panel, the FM-1's keys), `frames_policy`, `publish` (screen, LEDs, labels, readouts), `tk_poll`, `ep_poll`, ain1, MIDI out (the page, the routes **from** it, Out, its clock, `tempo_req`), `fmr_*` (a firmware's own words), `page_midi` (editors), `fw_log_flush`, the halt and power-on, `slot_snap` (working memory), the raw captures, `cat_take`'s index, `keep_list`, `g_sweep`, the test API's peek, core 1, `boot_apart` | behind `on`: an empty slot's answer (nothing) |
| `fm1link_tick` | gets NULL and that it is an instrument: the plug screen (an empty slot: dark, as before); no key goes through. The FM-1's MIDI jack plays it, as pads do |
| `active_changed` | no keymap, names, labels or readouts; a dark panel; the page's copy of the screen, the LEDs and its small screen cleared |
| `slot_midi`, `chain_midi`, `route_out` (**to** it), `route_midi` (clock, start, stop), `notes_off_all`, ROUTE, MIDI FX | `inst_midi`, before `slot_midi`'s look at `on`; see "Who gets a note's end" |
| MASTER | the host's: its block times the volume knob's taper, ramped over the block (`inst_master`), before everything, as a firmware's own |
| `slot_render`, `render_slots`, the mix, level, pan, sends, meters (`mt_peak`), the recorder's, looper's and sampler's streams | as a firmware's, from `inst_render` |
| `slots_tell`, `rec_labels` (takes, stems), `say_slot`, `run_ids_sync` (files in use, States' and project files), `view_info` (`"inst":1`, no panel fields), `mix_json`, `view_live`'s meters, `store_watch`, `store_synced`, the status | its id, name, version, figures |
| `slot_write` / `slot_save`, `slot_unload`, `undo_keep`, `state_fresh`, the STATE_* actions, `proj_switch`, `proj_adopt`, `pfw_want`, `store_run`, the start, the end, BYE | its own: `inst_save`, `inst_out`, `inst_undo_keep`, `inst_state`, `inst_leave`, `inst_job` .. |
| web.c, files.c | ids only (`engine_running_ids`): right as they are. `fm1link.c`, `fmreader.c`: given NULL / 0 |

**The hand-over.** `SL[s].in` is the engine thread's alone. `render_slots` and `slot_turn` copy it to `RT[s].in` before
each go word; the engine does nothing else with the slot until the done word. It is set (`inst_put`) and cleared
(`inst_out`) only between two blocks, so no render thread has it when its close is posted. The storage thread makes it
before and closes it after. `--threads 0`: the engine's thread is the render thread.

**Late results.** Every job that makes one has `gen`: a load's is `pfw_gen` (counts up with each load, unload and
project's wish of that slot), a state's `in_gen` (with each thing that comes into or leaves the slot and as its project
is left). One that differs, or another id there, is closed without being saved (`inst_close_job`). A project's also needs
its project still open. The ring is filled ahead **before** these checks: filling runs blocks, which run actions.

**What needs its sound while its worker has it** waits, in order, with what comes after it for that slot (3 s at most,
then "Busy"); other slots and the slot switch do not wait. One asked of an instrument that is gone by then (its id is
in the action) is dropped: never another one's sound. A project left meanwhile: its copy is written as soon as it
can be (`in_owe`), and before any copy of that slot is read again (it is closed first).

**Its image** (`inst_put_image`) is taken once right after it comes in, so a project's copy of another one never stays
(one that has no sound to store: `J_IMAGE_GONE`), then when something moved: 2 s after a knob, 30 s of playing, and at a
firmware's moments. It is written only where it differs from the last one written there; flash.bin is not touched before
the first change. A load by hand over or by an instrument also saves the project itself at once.

**Who gets a note's end** (`slots_midi`). An instrument has, for each source (the pads, the sequencer, each MIDI FX, each
slot's MIDI out), the notes and the pedal that source has on there; their end is given wherever that source plays now.
A track routed away, a route taken away and its firmware unloaded let go what is on (`gave_off`). Firmwares are as they
were.

**Locks** (`inst_act`). One parameter's locks and frees in a block never come out of the order they were asked in (two
tracks are advanced one after the other, so frames alone could leave one on); a free from outside the sequencer's
advance is `INST_AFTER`.

**Too busy:** `inst_ns` and the turns' own time; found in `housekeeping`, taken out by `do_deferred` (only that very
instance). `--inst-budget`.

**Tests only:** `/api/load` takes an instrument's id with `--test-api`; `/api/test/poke` sets its parameter;
`RFM14_TEST_INST_MS` names a file with the ms a start waits (the simulator's build).

**After the review of stage B (2026-11-30):**

- **Whose list of parameters.** The probe asks for the value of everything module.json lists (file choosers aside). When
  over half gives none (Surge XT 7 of 8, Sample Slicer 5 of 9: names their DSP no longer has, knobs that did nothing), or
  nothing is listed, the module's own "ui_hierarchy" / "chain_params" is used, if more of it answers. `testold`.
- **`"children"`** (an instrument's level: the editor behind its preset browser) is followed, before its other links;
  that level has no page when all on it is on one already. Up to 32 links a level. Moog: 39 parameters (9 before), Surge
  XT: 128 on 16 pages (the most there can be: its later levels have none). An FX's plan is as it was.
- **A lock's way back, compared** (`inst_same_sound`): numbers with decimals in the module's state may be 0.0005 apart
  (Moog's state has 4 decimals, its values 3). A whole number, or a value that goes elsewhere, is still refused.
- **No locks either:** "mpe", "polymode", "playthrough", and a switch (an enum) whose key says "loop".
- `proj_adopt`: an instrument's copy is written at its next turn, not at its next change. No test of its own.

### The real instruments and stuck notes (2026-11-30, ec9211d's `inst.c` and `fx.c`)

Offline, in the container, the 22 that load: each setting changed while a note is held, by a lock (released as the
engine releases it) and by a knob, then the note's end; what is still heard 20 s later. Judged by the sound, with the
same setting made before the note as the control. **3,898 cases, the note heard in 2,649, none stuck.**

- Surge XT: 426 lock and 256 knob cases, all heard (71 of its 72 lockable settings: the test takes none with more than
  255 values). Moog: 174 (170 heard) and 78 (all heard).
- Long by themselves (as long with the setting made before the note): Essaim `mode` and `dly_feedback`, HUSH ONE
  `release` and `hold` (not lockable), KrautDrums `filter_reso`, Plaits `decay`, Surge `env1_release`.
- **Not shown by sound:** Forge, Granny, MrDrums, MrSample, Multisampler, Radio Garden, Sample Slicer, SF2 Player and
  TinySID were never heard there, KrautDrums in 3 of 202 cases. For these the names (`inst_risky`) are the guard.
- Weird Dreams has no lockable setting; its 100 knob cases were all heard.

### Stage C (2026-11-30)

The page, README, CHANGES and Help; the screens beside the approved sheet are the owner's design folder's `built/`.

- The page has no picker for instruments and sends them nothing of the panel, the keys or an editor. A key held on the
  page as the playing slot changes is let go by the host (`FWI_RELEASE` at `RFM_MOVE_ACT_FW_ACTIVE`), not by the page:
  by then the page drops what it would send.
- **Opening the page loads nothing** (`movehost.js` `load`, before the Move's first info). It used to ask for the
  firmware it had read a moment before, over what the Move had changed to since: page_e2e opens it on old news (without
  the fix: Felucca loaded over the instrument).
- `slot_color` (engine.c) repeats the core's `color()` (fw.c, `ICOL`): the two must stay the same.
