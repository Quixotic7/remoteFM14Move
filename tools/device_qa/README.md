# On-device QA

Runs the host that is installed **on the Move**, silent and on copies of the owner's folders, and tests it through Move
Remote's test hook. It tests the real aarch64 build with its real threads, audio thread and firmware loads; the
simulator's end-to-end tests (`tests/*.sh`) do not. Reports: `docs/DEVICE-QA-*.md`.

## What it can and cannot see

- **Sees:** the 128x64 screen, `/api/status` (with `--test-api`: the pads' colours too), the files the host writes
  (takes and loops can be measured), the log, late blocks and transfers.
- **Does not see:** the step, button, Track and knob lights; the sound by ear; how the pads feel. Those need the owner.

## The owner's data is never used: two folders, not one

Projects, states and settings are in `/data/UserData/RemoteFM1` (`--root`). **Takes, kits and the projects' loops are in
the sample library, `/data/UserData/UserLibrary/Samples/RemoteFM1`, and the host deletes the loop files an open project
does not use.** A copy of `--root` alone (this tool before 2026-11-29) puts the owner's loops at risk. So:

- `standalone-qa` runs on copies of both, in `/data/UserData/remotefm1-qa2`, with no FM-1, USB-A or network MIDI and no
  speech. It refuses to start unless the output is silent, the copies are real folders, and no link leaves them
  (`RemoteFM1/audio/rec` is one: make it again, pointing into the copy).
- `qalib.py`'s `guard()` checks the running host's `--root`, its takes folder and the volume before each suite.
- `sums.sh` checksums every real file before and after. Compare them.

## A run (ask the owner first; nobody should touch the Move meanwhile)

Do not run this while RemoteFM1 is open: close it normally first (check that nothing plays or records).

1. Make `/data/UserData/remotefm1-qa2` (a new one; move an old one aside) and `out/` in it. Put `standalone-qa` there as
   `standalone` (755), with `qalib.py`, `suites.py`, `suites2.py`, `run.py` and `sums.sh`.
2. `sh ./sums.sh > sums.before`. Then `cp -a` RemoteFM1 to `remotefm1-qa2/RemoteFM1` and `UserLibrary/Samples` to
   `remotefm1-qa2/Samples`; replace `RemoteFM1/audio/rec` with a link to `remotefm1-qa2/Samples/RemoteFM1`; put
   `http://127.0.0.1:1` in `RemoteFM1/catalog-url` (no downloads).
3. Put `0` in `/dev/shm/mr-test` (a new file). Start Schwung's `launch-standalone.sh` with `remotefm1-qa2/standalone`.
   The log is `remotefm1-qa2/host.log`.
4. On the Move: `python3 suites.py start owner_play octaves mixer ..` (the `s_*` functions of both files; run the long
   ones in the background; `after` needs `before` and a restart; `exit` is last). Several use the project the suite
   before them left open: start with that order. On the Mac: `python3 fetch.py mixer ..` copies the results to
   `build/device-qa` with a sheet of each suite's screens. **Look at the sheets:** they found what the checks missed.
5. Close the host (`exit`, or SIGTERM to its exact PID), remove `/dev/shm/mr-test`, run `sums.sh` again and compare.
   Leave RemoteFM1 as it was found (open or closed).

## Writing a check

- The status is rebuilt about once a second: use `wait()`, never one read straight after a press.
- **Prove it can fail.** Compare real sound, files or a firmware's own screen, with a control: for example silence when
  the thing under test is gone. `/api/test/poke` writes a firmware's flash and `peek` reads its working memory, so one
  does not check the other.
- Step 13's new project has random firmwares and some play by themselves: unload them before measuring sound.
- `/api/test/midi`'s track is 1..16; 0 is the pads, played live. Many firmwares answer only on some channels.
- `dq.py` runs fixed programs from the Mac (through `run.py`), on the same copies. It has no `guard()`: check the
  running host first. `/data/UserData/remotefm1-qa` is the old, unsafe launcher: never start it.
