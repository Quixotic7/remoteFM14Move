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
