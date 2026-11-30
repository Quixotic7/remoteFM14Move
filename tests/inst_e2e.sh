#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Schwung instruments on the firmware slots (docs/design/INSTRUMENTS-SPEC.md), the whole host on the simulator in the
# build image after make, with our own modules (build/fxmods/sound_generators, tests/instmods). What is heard is what
# is checked: each slot's peak of the last second (ipkN), the mix as it was rendered (--capture) and its pitches. Every
# "silent" has its control: the same note heard just before.
#   A  the browser: the jog's click and its memory over a restart, a load, its page, the knobs, a step's lock heard on
#      that step from its first sample and gone on the next, Stop, the volume knob, level, the Mixer's meter, a take and
#      a loop of it
#   B  no note stays on: the slot played switched (a pad, the pedal, an arp, latch), a track routed away, a firmware's
#      MIDI route gone, replaced by a firmware and back, a load that fails, a state, a project, its worker busy, Mute,
#      Stop; nothing of it is lost while a firmware starts on its own thread
#   C  its sounds: the project's copy, flash.bin, States (saved, loaded, New, Undo, reset, pasted, from the page's
#      file), projects saved, switched, duplicated, imported, restarted; two slots; its worker busy as a project is left
#   D  late results (RFM14_TEST_INST_MS: a slow start): another load, an unload, another project, a state for another
#   E  every refusal (a crash, a hang, too busy, one removed and put back), the other slots never late
#   F  --threads 0; the status and the page's data
#   G  an FM-1 on USB-A: the plug screen, no key goes through, its MIDI jack plays it
# Parts by name (A B ..): only those. HOSTBIN: another build of the host (an ASan one).
#   tests/inst_e2e.sh [parts]
set -u
cd "$(dirname "$0")/.."
PARTS=${*:-A B C D E F G}
fail=0; checks=0
ok() { checks=$((checks + 1)); echo "  ok    $*"; }
bad() { checks=$((checks + 1)); fail=$((fail + 1)); echo "  FAIL  $*"; }
part() { case " $PARTS " in *" $1 "*) echo "-- $1: $2"; return 0;; esac; return 1; }
echo "inst_e2e"
T=$(mktemp -d /tmp/rfm14inst.XXXXXX)
FWS=$T/fws; MODS=$T/mods; AWAY=$T/away; SG=$MODS/sound_generators; DLY=$T/delay
mkdir -p "$FWS" "$MODS" "$AWAY" "$T/Samples" build/test-out
cp build/fw/felucca-1.8.2.* build/fw/choralroot-0.43.* "$FWS/"
cp -r build/fxmods/. "$MODS/"
mkdir -p "$SG/testnap"
cp tests/instmods/testnap/module.json "$SG/testnap/"
cc -O2 -shared -fPIC -w -Ithird_party/schwung-api -o "$SG/testnap/dsp.so" tests/instmods/testnap/testnap.c -lm \
    || { echo "  FAIL  testnap does not build"; exit 1; }
PORT=17861; U="http://127.0.0.1:$PORT"; N=0
status() { curl -s "$U/api/status"; }
field() { status | tr ',{}' '\n\n\n' | sed -n "s/^\"$1\":\"*\([^\"]*\)\"*$/\1/p" | head -1; }
wait_for() { _n=$(( $1 * 10 )); shift; while [ $_n -gt 0 ]; do eval "$1" && return 0; sleep 0.1; _n=$((_n - 1)); done; return 1; }
cmd() { printf '%s\n' "$@" > "$SIM/mr-cmd"; sleep 0.06; }
press() { cmd "cc $1 127"; cmd "cc $1 0"; }
hit() { cmd "note $1 100"; sleep 0.08; cmd "note $1 0"; }
shot() { rm -f "$SIM/mr-screen.pbm"; cmd shot; wait_for 3 '[ -s "$SIM/mr-screen.pbm" ]'; sleep 0.1; cp "$SIM/mr-screen.pbm" "build/test-out/inst_$1.pbm"; }
post() { curl -s -o /dev/null -w '%{http_code}' -X POST -H 'Content-Type: application/json' --data "$2" "$U$1"; }
midi() { post /api/test/midi "{\"track\":$1,\"b0\":$2,\"b1\":$3,\"b2\":$4}" >/dev/null; }
load() { post /api/load "{\"slot\":$1,\"id\":\"$2\"}" >/dev/null; }
edit() { post /api/edit "{\"op\":$1,\"a\":$2,\"b\":$3}" >/dev/null; }
set_() { post /api/test/poke "{\"slot\":$1,\"off\":$2,\"val\":$3}" >/dev/null; }   # an instrument's parameter
store() { curl -s -X POST -H 'Content-Type: application/json' --data "$1" "$U/api/store"; }
put() { load "$1" "$2"; wait_for "${3:-25}" "[ \"\$(field id$1)\" = $2 ]" || bad "$2 into slot $(($1 + 1)): '$(field id$1)', $(tail -2 "$L")"; }
on() { midi "${2:-0}" "${3:-144}" "$1" 100; }
off() { midi "${2:-0}" "${3:-128}" "$1" 0; }
# the peaks are the last whole second's: what is heard now is known 2.2 s from now
heard() { sleep 2.3; _p=$(field "ipk$1"); if [ "${_p:-0}" -gt 500 ]; then ok "$2 (peak $_p)"; else bad "$2: not heard (peak '$_p')"; fi; }
silent() { sleep 2.3; _p=$(field "ipk$1"); if [ "$_p" = 0 ]; then ok "$2"; else bad "$2: still heard (peak '$_p', held $(field "iheld$1"))"; fi; }
lvl() { tail -c +57 "$1" 2>/dev/null | sed -n 's/.*"level":\([0-9.]*\).*/\1/p'; }   # testsine's level in a stored sound
# each step held and knob 3 turned up (Tone: an octave): a lock on each
lock_all() { for _s in 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31; do cmd "note $_s 127"; sleep 0.5; cmd "cc 73 63"; cmd "cc 73 63"; cmd "note $_s 0"; sleep 0.1; done; }
copy() { printf '%s/move/projects/move-project-%02d.fw%d.bin' "$R" "$1" "$2"; }
st() { printf '%s/states/%s/state-%02d.bin' "$R" "$1" "$2"; }
lvl_is() { wait_for "${3:-8}" "[ \"\$(lvl \"$1\")\" = $2 ]"; }   # (level 127: 1.00000, 100: 0.78740, 64: 0.50400, 32: 0.25200, 16: 0.12600)
new_root() { N=$((N + 1)); R=$T/root$N; SIM=$T/sim$N; mkdir -p "$R" "$SIM"; echo "http://127.0.0.1:1" > "$R/catalog-url"; L=$T/host$N.log; }
start() {
    ${HOSTBIN:-build/sim/remotefm1-host} --root "$R" --port $PORT --sim-dir "$SIM" --firmwares "$FWS" --site build/site --fw felucca \
        --test-api ${FM1:---no-fm1} --takes-dir "$T/Samples" --samples-dir "$T" --fx-dir "$MODS" "$@" >>"$L" 2>&1 &
    HOST=$!
    if wait_for 10 '[ -p "$SIM/mr-cmd" ] && grep -q "host=RemoteFM1 on Move" "$SIM/mr-state" 2>/dev/null' \
        && wait_for 15 '[ "$(field session)" = 2 ] && grep -q "drew=1" "$SIM/mr-state"'; then sleep 2.5; return 0; fi
    bad "the host did not start"; tail -20 "$L"; exit 1
}
stop() { cmd quit; wait $HOST; RC=$?; [ $RC = 0 ] || bad "the host ended with $RC: $(tail -3 "$L")"; rm -f "$SIM/mr-state"; }
late_ok() { _l=$(field late); [ "$_l" = 0 ] && ok "$1: no late block" || bad "$1: $_l late block(s)"; }
# the notes of a capture (stereo int16): for each "start-in-ms length-in-ms first-hz all-hz" (first: from its first cycle
# and a half, all: its whole length)
notes_of() { perl -e '
    local $/; binmode STDIN; my @s = unpack("s<*", <STDIN>); my ($n, $i, $on, $at, $last) = (scalar(@s) / 2, 0, 0, 0, 0);
    sub hz { my ($a, $b) = @_; my (@z, $k); for ($k = $a + 1; $k < $b; $k++) { push @z, $k - $s[2*$k] / ($s[2*$k] - $s[2*$k-2]) if $s[2*$k-2] < 0 && $s[2*$k] >= 0; } return (@z > 1 ? 44100 * $#z / ($z[-1] - $z[0]) : 0, scalar @z); }
    sub cross { my ($a, $b, $c) = @_; my ($k, @z); for ($k = $a + 1; $k < $b && @z < $c; $k++) { my ($x, $y) = ($s[2*$k-2], $s[2*$k]); push @z, $k if ($x <= 0 && $y > 0) || ($x >= 0 && $y < 0); } return @z > 1 ? 44100 * $#z / 2 / ($z[-1] - $z[0]) : 0; }
    for ($i = 0; $i < $n; $i++) {
        if (abs($s[2*$i]) > 40) { $at = $i, $on = 1 if !$on; $last = $i; }
        elsif ($on && $i - $last > 200) { my ($f) = hz($at, $last); printf "%.1f %.1f %.0f %.0f\n", $at / 44.1, ($last - $at) / 44.1, cross($at, $last, 4), $f; $on = 0; }
    }' < "$1"; }

# ======================================================================================================== A
if part A "the browser, a load, its knobs, a step's lock, the mix, a take, a loop"; then
new_root; start
press 43; press 43; sleep 1.3; shot list_fw
press 3; sleep 0.25; shot list_name; sleep 1.2; shot list_in
cmp -s build/test-out/inst_list_fw.pbm build/test-out/inst_list_in.pbm && bad "the jog's click: the list did not change" \
    || { cmp -s build/test-out/inst_list_name.pbm build/test-out/inst_list_in.pbm && bad "the list's name was not shown" \
        || ok "the jog's click with nothing selected: its name, then the other list"; }
press 3; sleep 1.5; shot list_back
cmp -s build/test-out/inst_list_fw.pbm build/test-out/inst_list_back.pbm && ok "again: the firmwares' list, as it was" || bad "the second click"
press 3; sleep 1.5; hit 88; sleep 0.5; shot selected   # (15 of them A-Z: Sine Test is the 14th, row 2's sixth: 89; 88 Shift; Stale List after it)
hit 89; sleep 0.5; shot selected2
press 118; sleep 0.6                                    # Sample: a favourite
press 3
wait_for 25 '[ "$(field id0)" = sw-testsine ]' && [ "$(field ver0)" = 1.2.3 ] && ok "a jog click with it selected: loaded into slot 1" \
    || bad "the load: '$(field id0)'"
wait_for 3 'curl -s "$U/api/catalog" | grep -q "\"favorites\":\[\"sw-testsine\"\]"' && ok "Sample on its pad: a favourite, by its id" \
    || bad "the favourite: $(curl -s "$U/api/catalog" | grep -o '"favorites":.*')"
sleep 1.5; press 51; sleep 0.3; press 51; sleep 1.5
[ "$(field move_mode)" = 3 ] && ok "it opens in a note layout (move_mode 3)" || bad "its layout: move_mode '$(field move_mode)'"
hit 68; sleep 0.1; cmd "note 68 100"; heard 0 "a pad: heard"
cmd "note 68 0"; silent 0 "the pad let go: silent"
cmd "cc 14 1"; sleep 1.5; shot page
on 69; sleep 2.3; p1=$(field ipk0); cmd "cc 71 63"; sleep 2.5; p2=$(field ipk0); off 69
[ "$(field ival0 | cut -d' ' -f1)" = 127 ] && [ "${p2:-0}" -gt $((p1 * 3 / 2)) ] \
    && ok "knob 1 on its page: level 127, and louder ($p1 -> $p2)" || bad "knob 1: '$(field ival0)', peak $p1 -> $p2"
# its strip: level, the volume knob, the meter
on 69; sleep 2.3; p1=$(field ipk0); edit 18 0 0; sleep 2.4; p2=$(field ipk0); edit 18 0 100; sleep 2.4; p3=$(field ipk0)
[ "${p1:-0}" -gt 500 ] && [ "$p2" = 0 ] && [ "$p3" = "$p1" ] && ok "its level: 0 silent, 100 as before ($p1, $p2, $p3)" || bad "its level: $p1 $p2 $p3"
m0=$(field master); cmd "cc 79 5"; cmd "cc 79 5"; sleep 2.4; p2=$(field ipk0); m1=$(field master)
w=$(awk -v a="$p1" -v b="$m1" 'BEGIN { printf "%d", a * b * b / 1023 / 1023 }'); d=$((p2 - w)); [ $d -lt 0 ] && d=$((-d))
[ "$m0" != "$m1" ] && [ $d -le $((w / 20 + 3)) ] && ok "the volume knob: $m0 -> $m1, the firmwares' taper ($p1 -> $p2)" \
    || bad "the volume knob: $m0 -> $m1, peak $p1 -> $p2, want $w"
for n in 1 2 3 4 5 6; do press 40; sleep 2.3; [ "$(field mt_on)" = 1 ] && break; done   # (Track 4's round: the Mixer)
[ "$(field mt0)" -gt -300 ] && [ "$(field mt1)" = -400 ] && ok "the Mixer's meter 1: $(field mt0) (x 0.1 dB), an empty slot's none" \
    || bad "the meters: on '$(field mt_on)' '$(field mt0)' '$(field mt1)'"
off 69; silent 0 "its note-off: silent"
wait_for 3 '[ "$(field mt0)" = -400 ]' && ok "the meter with it" || bad "the meter: '$(field mt0)'"
late_ok "so far"
stop
# the list used last, and the instrument, are back
[ "$(lvl "$R/states/sw-testsine/flash.bin")" = 1.00000 ] && [ "$(lvl "$(copy 1 1)")" = 1.00000 ] \
    && ok "stopped: its flash.bin and the project's copy hold its sound (level 1.0)" \
    || bad "its files: '$(lvl "$R/states/sw-testsine/flash.bin")' '$(lvl "$(copy 1 1)")'"
CAP=$T/cap; mkdir -p "$CAP"; start --capture "$CAP" --capture-seconds 80
wait_for 25 '[ "$(field id0)" = sw-testsine ]' && [ "$(field ival0 | cut -d' ' -f1)" = 127 ] \
    && ok "started again: the instrument with its sound" || bad "the restart: '$(field id0)' '$(field ival0)'"
press 43; press 43; sleep 1.5; shot list_again
cmp -s build/test-out/inst_list_again.pbm build/test-out/inst_list_in.pbm && bad "a favourite is in the list: not the same picture"
press 3; sleep 1.5; shot list_other
cmp -s build/test-out/inst_list_other.pbm build/test-out/inst_list_again.pbm && bad "the click after a restart" \
    || { press 3; sleep 1.5; shot list_third; cmp -s build/test-out/inst_list_third.pbm build/test-out/inst_list_again.pbm \
        && ok "the browser opened on the instruments (their favourites), as it was left" || bad "the list after the restart"; }
press 51; press 51; sleep 1.5
# steps 1, 5, 9, 13; step 5 (and 13 another way) an octave up: cc 73 is knob 3, Tone
cmd "cc 14 1"; sleep 1.4
for n in 16 20 24 28; do hit $n; sleep 0.3; done
cmd "note 20 127"; sleep 0.6; cmd "cc 73 63"; cmd "cc 73 63"; sleep 0.3; shot lock; cmd "note 20 0"; sleep 0.3
cmd "note 28 127"; sleep 0.6; cmd "cc 73 63"; cmd "cc 73 63"; sleep 0.3; cmd "note 28 0"; sleep 1.5
[ "$(field ival0 | cut -d' ' -f3)" = 64 ] && ok "a held step and a knob: the knob's own value is as it was (64)" || bad "the knob's own value: '$(field ival0)'"
press 85; sleep 8.2
[ "$(field ival0 | cut -d' ' -f3)" = 64 ] || bad "playing: the knob's own value '$(field ival0)'"
press 85; sleep 1.2
for n in 17 18 19 21 22 23 25 26 27 29 30 31; do hit $n; done; sleep 0.3   # (every step now)
lock_all
sleep 1.2; press 85; sleep 3.3; l1=$(field ilock0); press 85; sleep 2.3; l2=$(field ilock0)
[ "$l1$l2" = 10 ] && [ "$(field seq_playing)" = 0 ] && ok "every step locked, then Stop: the lock is let go" || bad "Stop: locks $l1, then $l2 (playing $(field seq_playing))"
on 69; sleep 0.7; off 69; sleep 0.5
late_ok "with the sequencer"
stop
notes_of "$CAP/mix.raw" > "$T/notes.txt"
awk 'NR == 1 { b = $4; lo = b * 0.97; hi = b * 1.03 }
     { f = $3; a = $4; up = f > 2 * lo && f < 2 * hi && a > 2 * lo && a < 2 * hi; dn = f > lo && f < hi && a > lo && a < hi;
       seq = seq (up ? "U" : dn ? "d" : "?") } END { print seq, NR }' "$T/notes.txt" > "$T/seq.txt"
read -r SQ NN < "$T/seq.txt"
# (the first ones are the steps' own sound as they were made)
BODY=$(echo "$SQ" | sed 's/^d*dU/dU/; s/^\(............\).*/\1/')
if [ "$BODY" = dUdUdUdUdUdU ]; then ok "steps 2 and 4 of 4 an octave up from their first cycle, the others not ($BODY; d: the knob's own, U: the lock)"
else bad "the locks heard: '$SQ' of $NN notes: $(head -12 "$T/notes.txt" | tr '\n' ';')"; fi
case "$SQ" in *U\?) ok "then every step";; *) bad "every step locked: $SQ";; esac
set -- $(tail -1 "$T/notes.txt")
[ "${4:-0}" -gt 430 ] && [ "${4:-0}" -lt 446 ] && ok "a pad after Stop: the knob's own pitch ($4 Hz)" || bad "a pad after Stop: '${4:-}' Hz, not 440: $(tail -4 "$T/notes.txt" | tr '\n' ';')"
# a take and a loop
start
wait_for 25 '[ "$(field id0)" = sw-testsine ]'
edit 26 0 1; edit 26 1 3; sleep 0.6   # (the sampler's Source Slot 1, Mode Manual)
on 69; sleep 0.5; edit 27 0 0; sleep 2; edit 27 0 0; off 69
wait_for 8 '[ "$(field rec_takes)" = 1 ]'
F=$(find "$T/Samples" -name '*.wav' | grep -v Kits | head -1)
case "$F" in *"Sine Test"*) ok "a take of slot 1: $(basename "$F")";; *) bad "the take's name: '$F'";; esac
if [ -n "$F" ]; then
    tail -c +45 "$F" > "$T/take.raw"; notes_of "$T/take.raw" > "$T/take.txt"
    p=$(perl -e 'local $/; my $m = 0; for (unpack("s<*", <STDIN>)) { $_ = -$_ if $_ < 0; $m = $_ if $_ > $m } print $m' < "$T/take.raw")
    [ "${p:-0}" -gt 500 ] && ok "it is its sound (peak $p)" || bad "the take is silent (peak '$p')"
fi
press 51; press 51; sleep 0.5; store '{"op":"project-new","k":1}' >/dev/null; sleep 1; put 0 sw-testsine
cmd "cc 40 127"; sleep 0.4; hit 95; cmd "cc 40 0"; sleep 0.6
wait_for 3 '[ "$(field loop_shown)" = 1 ]' || bad "the Looper view"
on 69; sleep 0.5
press 85; sleep 0.3; cmd "cc 14 1"; sleep 0.12; cmd "cc 14 1"; sleep 0.12; cmd "cc 14 1"; sleep 1.3; hit 92
wait_for 6 '[ "$(field loop_rec)" = 0 ]' && sleep 2.5; hit 92
wait_for 8 '[ "$(field loop_done)" -ge 1 ]'; off 69; sleep 2.4
[ "$(field ipk0)" = 0 ] && wait_for 4 '[ "$(field loop_peak)" -gt 500 ]' && ok "a loop of it (Played): it sounds with the instrument silent (peak $(field loop_peak))" \
    || bad "the loop: done '$(field loop_done)' peak '$(field loop_peak)', slot '$(field ipk0)'"
late_ok "the take and the loop"
stop
fi

# ======================================================================================================== B
if part B "no note stays on"; then
new_root; start
put 0 sw-testsine; put 1 sw-testsine; sleep 1
[ "$(field id0)$(field id1)" = sw-testsinesw-testsine ] && ok "one instrument in two slots" || bad "two slots: '$(field id0)' '$(field id1)'"
edit 16 0 0; sleep 0.3
on 60; heard 0 "a live note on slot 1"
edit 16 1 0; wait_for 3 '[ "$(field active)" = 1 ]'; heard 0 "slot 2 played now: slot 1's note goes on"
off 60; silent 0 "its note-off, slot 2 played: slot 1 is silent"
edit 16 0 0; sleep 0.3
midi 0 176 64 127; on 61; off 61; on 62; sleep 0.3; edit 16 1 0; sleep 0.4; midi 0 176 64 0; off 62
silent 0 "the pedal let go and a note-off, slot 2 played: slot 1 is silent"
edit 16 0 0; sleep 0.3
# the arp (MIDI FX 1, all tracks): its own note-offs go where its notes went
edit 20 0 0; wait_for 5 '[ "$(field mfx0)" = arp ]'; edit 19 3 65535; sleep 0.4
on 60; on 64; on 67; heard 0 "the arp on slot 1"
edit 16 1 0; sleep 0.2; on 72; sleep 1; off 72; off 60; off 64; off 67
silent 0 "the arp, slot 2 played meanwhile: slot 1 is silent"; silent 1 ".. and slot 2"
on 60; on 64; heard 1 "the arp again, on slot 2"
edit 20 0 -1; wait_for 5 '[ "$(field mfx0)" != arp ]'; off 60; off 64
silent 1 "the arp taken out under a held chord: silent"
edit 20 0 1; wait_for 5 '[ "$(field mfx0)" = chord ]'; sleep 0.3
on 60; heard 1 "the chord MIDI FX (it adds notes to one)"; h=$(field iheld1)
edit 20 0 -1; wait_for 5 '[ "$(field mfx0)" != chord ]'; off 60
[ "$h" -gt 1 ] && silent 1 "taken out under its notes ($h on): silent" || bad "the chord: $h note(s) on"
edit 16 0 0; sleep 0.3
# a track's note, then the track routed away
edit 19 0 65535; edit 19 1 65535; sleep 0.4
on 60 2 145; heard 0 "track 2's note on slot 1 .."
[ "$(field ipk1)" -gt 500 ] && ok ".. and on slot 2 (its filter has every track)" || bad "track 2 on slot 2: '$(field ipk1)'"
edit 19 0 65533                                              # (slot 1: every track but 2)
silent 0 "track 2 routed away from slot 1: silent at once"; heard 1 "slot 2's goes on (it still hears it)"
off 60 2 129; silent 1 "its note-off: slot 2 is silent"
on 60 2 145; sleep 0.3; off 60 2 129; edit 19 0 65535
# replaced while a note sounds
on 64; heard 0 "a note, then Felucca in its place"
put 0 felucca; sleep 0.5; off 64; put 0 sw-testsine; silent 0 "Felucca, then the instrument again: silent"
on 65; heard 0 "and it plays"
load 0 sw-testcrash; sleep 4
[ "$(field id0)" = sw-testsine ] && ok "an instrument that crashes in its probe: the one there stays" || bad "a load that fails: '$(field id0)'"
heard 0 "its note goes on"; off 65; silent 0 "its note-off: silent"
# a firmware that starts on its own thread (2 s): nothing of slot 1's is lost
stop; RFM14_TEST_BOOT_MS=2000 start
wait_for 25 '[ "$(field id0)" = sw-testsine ] && [ "$(field id1)" = sw-testsine ]'
on 66; heard 0 "a note, then Felucca starts in slot 3 for 2 s"
n0=$(field notes0); load 2 felucca; sleep 0.9
off 66; on 67; sleep 0.2; off 67
wait_for 8 '[ "$(field id2)" = felucca ]'; sleep 1.2
[ "$(field notes0)" = $((n0 + 1)) ] && ok "a note played meanwhile: given ($n0 -> $(field notes0))" || bad "its notes: $n0 -> '$(field notes0)'"
silent 0 "the note-offs while it started: silent"
press 51; cmd "cc 43 127"; sleep 0.4; hit 94; cmd "cc 43 0"; sleep 1.2   # (the sequencer goes on while one starts)
for n in 16 18 20 22 24 26 28 30; do hit $n; done
edit 17 2 0; press 85; sleep 2.3; b0=$(field blocks); n0=$(field notes0); load 2 felucca; sleep 0.5
wait_for 8 '[ "$(field id2)" = felucca ]'; sleep 1.2; b1=$(field blocks); n1=$(field notes0); press 85; sleep 0.3
w=$(awk -v b=$((b1 - b0)) 'BEGIN { printf "%d", b * 128 / 44100 * 4 }'); d=$((n1 - n0 - w)); [ $d -lt 0 ] && d=$((-d))
grep -q "felucca took 2[0-9]* ms to start (started off" "$L" && [ $w -ge 12 ] && [ $d -le 2 ] && ok "the sequencer's notes while Felucca starts for 2 s: all given ($((n1 - n0)) of $w)" \
    || bad "the sequencer's notes while one starts: $((n1 - n0)) of $w"
silent 0 "Stop: silent"
for n in 16 18 20 22 24 26 28 30; do hit $n; done; sleep 0.3
on 60; sleep 0.3; load 2 felucca; load 2 choralroot; sleep 0.8; edit 16 1 0; sleep 0.3; off 60
wait_for 12 '[ "$(field id2)" = choralroot ]'; silent 0 "the slot played switched while one starts: silent"; silent 1 ".. slot 2 too"
late_ok "with a firmware's start"
edit 16 0 0
# a firmware's MIDI out to an instrument, the route gone under a note, then the firmware gone
put 0 choralroot; sleep 1; cmd "cc 43 127"; sleep 0.4; hit 92; cmd "cc 43 0"; sleep 1.2
edit 25 0 2; sleep 0.5; n0=$(field notes1)
for p in 68 70 72; do cmd "note $p 100"; done; sleep 2.4
[ "$(field notes1)" -gt "$n0" ] && [ "$(field ipk1)" -gt 500 ] && ok "ChoralRoot's MIDI out plays slot 2's instrument ($(( $(field notes1) - n0 )) notes)" \
    || bad "routed: notes $n0 -> $(field notes1), peak '$(field ipk1)'"
edit 25 0 0; silent 1 "the route taken away under its notes: silent"
for p in 68 70 72; do cmd "note $p 0"; done; sleep 0.3; edit 25 0 2; sleep 0.3
for p in 68 70 72; do cmd "note $p 100"; done; heard 1 "routed again"
edit 17 0 0; wait_for 5 '[ -z "$(field id0)" ]'; silent 1 "ChoralRoot unloaded under its notes: silent"
for p in 68 70 72; do cmd "note $p 0"; done; edit 25 0 0
# latch, over a swap and a slot switch
put 0 sw-testsine; edit 16 0 0; sleep 1.2
cmd "cc 43 127"; sleep 0.4; hit 94; cmd "cc 43 0"; sleep 1.2
cmd "cc 43 127"; sleep 0.3; hit 99; cmd "cc 43 0"; sleep 0.6
cmd "note 70 100"; sleep 0.3; cmd "note 70 0"; heard 0 "latch: a pad let go goes on"
edit 16 1 0; sleep 0.4; heard 0 "slot 2 played: slot 1's latched note goes on"
cmd "cc 42 127"; sleep 0.3; hit 99; cmd "cc 42 0"; silent 0 "latch off: silent"
edit 16 0 0; sleep 0.4; cmd "cc 43 127"; sleep 0.3; hit 99; cmd "cc 43 0"; sleep 0.6
cmd "note 70 100"; sleep 0.3; cmd "note 70 0"; heard 0 "latched again"
put 0 sw-testpoly; silent 0 "another instrument in its place: silent"
cmd "cc 43 127"; sleep 0.3; hit 99; cmd "cc 43 0"; silent 0 "latch off after it: silent"
# its worker busy (nap: a slow knob): what came meanwhile
put 0 sw-testnap; sleep 1
on 60; heard 0 "Nap Test: a note"
set_ 0 1 160; sleep 0.4; off 60; on 62; sleep 0.1; off 62
silent 0 "its note-off while a slow knob is set (1.2 s): silent"
on 60; heard 0 "it plays again"; set_ 0 1 170; sleep 0.3; put 0 sw-testsine; off 60
silent 0 "replaced while its worker has it: silent"
grep -q "GUARD" "$L" && bad "$(grep GUARD "$L" | head -1)" || ok "no instance was entered by two threads"
# a step's note: Stop, Mute, the instrument replaced, a project
press 51; sleep 0.3; cmd "cc 43 127"; sleep 0.4; hit 94; cmd "cc 43 0"; sleep 1.2
for n in 16 17 18 19 20 21 22 23 24 25 26 27 28 29 30 31; do hit $n; done; sleep 0.5
cmd "cc 14 1"; sleep 0.3; lock_all
locks() { [ "$(field ilock0)$(field ilock1)" = "$1" ] && ok "$2: locks on slots 1 and 2: $1" || bad "$2: locks '$(field ilock0)$(field ilock1)', not $1"; }
press 85; heard 0 "every step a note and a lock: playing"; locks 10 "playing"
press 85; silent 0 "Stop: silent"; locks 00 "Stop"
press 85; heard 0 "playing"; locks 10 "playing"
cmd "cc 88 127"; sleep 0.4; hit 16; sleep 0.1; cmd "cc 88 0"; silent 0 "Mute + step 1, its track: silent"; locks 00 "muted"
cmd "cc 88 127"; sleep 0.4; hit 16; sleep 0.1; cmd "cc 88 0"; heard 0 "not muted"; locks 10 "not muted"
edit 19 0 65534; silent 0 "track 1 routed away from slot 1: silent"; heard 1 "slot 2 has it"; locks 01 "routed away"
edit 19 0 65535; heard 0 "routed back"; locks 10 "routed back"
edit 16 1 0; sleep 2.4; locks 01 "slot 2 played (track 1's target now)"; edit 16 0 0; sleep 2.4; locks 10 "slot 1 played again"
put 0 sw-testnap; sleep 2.4; p=$(field ipk0); [ "${p:-0}" -gt 500 ] && ok "another one in its place while it plays: heard (peak $p)" || bad "after the swap: '$p'"
locks 00 "another one (it has no such parameter)"
press 85; silent 0 "Stop after it: silent"; silent 1 ".. slot 2 too"
late_ok "the whole part"
stop
fi

# ======================================================================================================== C
if part C "its sounds"; then
new_root; start
put 0 sw-testsine
wait_for 4 '[ -s "$(copy 1 1)" ]' && [ ! -e "$R/states/sw-testsine/flash.bin" ] && grep -q '"id":"sw-testsine"' "$R/move/projects/move-project-01.fw1.json" \
    && ok "loaded over Felucca: the project's copy is its sound at once (Felucca's own flash.bin: $(ls "$R/states/felucca" | head -1))" \
    || bad "the copy after a load: $(ls -la "$R/move/projects")"
set_ 0 0 32; lvl_is "$(copy 1 1)" 0.25200 && lvl_is "$R/states/sw-testsine/flash.bin" 0.25200 && ok "a knob: 2 s later both files have it" \
    || bad "the autosave: '$(lvl "$(copy 1 1)")' '$(lvl "$R/states/sw-testsine/flash.bin")'"
S='"slot":0,"id":"sw-testsine"'
r=$(store "{\"op\":\"state-save\",$S,\"k\":3}"); lvl_is "$(st sw-testsine 3)" 0.25200 && ok "state 4 saved: $r" || bad "state-save: $r '$(lvl "$(st sw-testsine 3)")'"
set_ 0 0 127; r=$(store "{\"op\":\"state-save\",$S,\"k\":4}"); lvl_is "$(st sw-testsine 4)" 1.00000 \
    && ok "state 5 at once after a knob: the sound as it is now" || bad "state-save now: $r '$(lvl "$(st sw-testsine 4)")'"
on 60; heard 0 "a note"; p1=$(field ipk0); b0=$(field boot0)
r=$(store "{\"op\":\"state-load\",$S,\"k\":3}"); wait_for 5 '[ "$(field boot0)" -gt "$b0" ]'
[ "$(field ival0 | cut -d' ' -f1)" = 32 ] && lvl_is "$(copy 1 1)" 0.25200 3 && ok "state 4 loaded: the knob, the project's copy at once ($r)" || bad "state-load: $r '$(field ival0)' '$(lvl "$(copy 1 1)")'"
silent 0 "the note of the one before: silent"; off 60
on 60; sleep 2.3; p2=$(field ipk0); off 60
[ "${p2:-0}" -gt 100 ] && [ $((p2 * 3)) -lt "$p1" ] && ok "and it is heard ($p1 -> $p2)" || bad "the state heard: $p1 -> $p2"
[ "$(lvl "$(st sw-testsine 3)")" = 0.25200 ] && [ "$(lvl "$(st sw-testsine 4)")" = 1.00000 ] || bad "the states changed"
press 51; sleep 0.3; cmd "cc 43 127"; sleep 0.4; hit 98; cmd "cc 43 0"
wait_for 3 '[ "$(field states_open)" = 0 ]' && ok "Track 1 held + pad 7: its States" || bad "States: '$(field states_open)'"
sleep 1.2; shot states
press 56; wait_for 5 '[ "$(field ival0 | cut -d" " -f1)" = 127 ]' && lvl_is "$(copy 1 1)" 1.00000 3 && ok "Undo: the sound before it back" || bad "Undo: '$(field ival0)' '$(lvl "$(copy 1 1)")'"
hit 93; lvl_is "$(st sw-testsine 1)" 1.00000 5 && wait_for 3 '[ "$(( $(field states0) & 2 ))" = 2 ]' && ok "an empty pad: the sound stored as state 2" || bad "pad 2: '$(lvl "$(st sw-testsine 1)")' $(field states0)"
cmd "cc 60 127"; sleep 0.2; hit 95; sleep 0.3; hit 92; sleep 0.2; cmd "cc 60 0"   # Copy: state 4 (pad 4) onto pad 1
wait_for 5 '[ "$(field ival0 | cut -d" " -f1)" = 32 ]' && lvl_is "$(copy 1 1)" 0.25200 3 && ok "Copy + state 4, then pad 1: into the project" || bad "a paste onto pad 1: '$(field ival0)'"
press 56; wait_for 5 '[ "$(field ival0 | cut -d" " -f1)" = 127 ]' && ok "Undo" || bad "Undo of the paste: '$(field ival0)'"
cmd "cc 60 127"; sleep 0.2; hit 92; sleep 0.3; hit 97; sleep 0.2; cmd "cc 60 0"
lvl_is "$(st sw-testsine 5)" 1.00000 5 && ok "Copy + pad 1, then an empty pad: the sound now stored there" || bad "Copy + pad 1: '$(lvl "$(st sw-testsine 5)")'"
hit 29; wait_for 5 '[ "$(field ival0 | cut -d" " -f1)" = 64 ]' && lvl_is "$(copy 1 1)" 0.50000 3 && ok "step 14 New: a new instance" || bad "New: '$(field ival0)' '$(lvl "$(copy 1 1)")'"
press 56; wait_for 5 '[ "$(field ival0 | cut -d" " -f1)" = 127 ]' && ok "Undo after New" || bad "Undo of New: '$(field ival0)'"
cmd "note 95 100"; sleep 0.45; press 119; cmd "note 95 0"
lvl_is "$(st sw-testsine 3)" 0.50000 5 && [ "$(field ival0 | cut -d' ' -f1)" = 127 ] && ok "a library pad held + Delete: reset, what plays untouched" || bad "reset: '$(lvl "$(st sw-testsine 3)")'"
cmd "cc 119 127"; sleep 0.2; hit 93; sleep 0.2; cmd "cc 119 0"; wait_for 4 '[ ! -e "$(st sw-testsine 1)" ]' && ok "Delete + a pad: gone" || bad "Delete"
press 51; sleep 0.3
# the page's files
curl -s -o "$T/state5.zip" "$U/api/store/state?slot=0&k=4"; curl -s -o "$T/state1.zip" "$U/api/store/state?slot=0&k=0"
set_ 0 0 16; lvl_is "$(copy 1 1)" 0.12600
r=$(curl -s -X POST --data-binary "@$T/state5.zip" "$U/api/store/put?kind=state&slot=0&k=9"); lvl_is "$(st sw-testsine 9)" 1.00000 3 && ok "a state file from the page: $r" || bad "a state file: $r"
r=$(curl -s -X POST --data-binary "@$T/state1.zip" "$U/api/store/put?kind=state&slot=0&k=0&replace=1&load=1")
wait_for 5 '[ "$(field ival0 | cut -d" " -f1)" = 127 ]' && ok "a file of the project's sound onto pad 1: loaded ($r)" || bad "pad 1's file: $r '$(field ival0)'"
put 1 felucca; r=$(curl -s -X POST --data-binary "@$T/state5.zip" "$U/api/store/put?kind=state&slot=1&k=9")
echo "$r" | grep -q '"ok":false' && [ ! -e "$(st felucca 9)" ] && ok "the same file for Felucca: refused" || bad "an instrument's file for a firmware: $r"
edit 17 1 0; wait_for 4 '[ -z "$(field id1)" ]'
# projects
cmd "cc 43 127"; sleep 0.4; hit 94; cmd "cc 43 0"; sleep 1.2; hit 16; sleep 0.5
set_ 0 0 100
r=$(store '{"op":"project-save","k":0}'); lvl_is "$(copy 1 1)" 0.78740 3 && ok "project 1 saved by the page: its sound as it is now" || bad "project-save: $r '$(lvl "$(copy 1 1)")'"
set_ 0 0 127; on 60; heard 0 "a note in project 1, a knob just turned"
r=$(store '{"op":"project-new","k":1}'); wait_for 8 '[ "$(field proj_open)" = 1 ] && [ -z "$(field id0)" ]'
lvl_is "$(copy 1 1)" 1.00000 4 && ok "a new project: empty slots; project 1's copy has its last sound" || bad "project 1's copy: '$(lvl "$(copy 1 1)")' $r"
silent 0 "its note: silent"; off 60
put 0 sw-testsine; set_ 0 0 16; lvl_is "$(copy 2 1)" 0.12600 && [ "$(lvl "$(copy 1 1)")" = 1.00000 ] && ok "the same one in project 2, another sound: project 2's copy only" || bad "project 2: '$(lvl "$(copy 2 1)")', 1: '$(lvl "$(copy 1 1)")'"
r=$(store '{"op":"project-open","k":0}'); wait_for 10 '[ "$(field proj_open)" = 0 ] && [ "$(field ival0 | cut -d" " -f1)" = 127 ]' && ok "project 1 again: its sound" || bad "project 1: $r '$(field ival0)'"
r=$(store '{"op":"project-open","k":1}'); wait_for 10 '[ "$(field proj_open)" = 1 ] && [ "$(field ival0 | cut -d" " -f1)" = 16 ]' && ok "project 2 again: its own" || bad "project 2: $r '$(field ival0)'"
set_ 0 0 32; r=$(store '{"op":"project-dup","k":1,"to":4}'); lvl_is "$(copy 5 1)" 0.25200 5 && grep -q '"id":"sw-testsine"' "$R/move/projects/move-project-05.fw1.json" \
    && ok "project 2 duplicated with its sound as it is now" || bad "project-dup: $r '$(lvl "$(copy 5 1)")'"
curl -s -o "$T/proj2.zip" "$U/api/store/project?k=1"
r=$(curl -s -X POST --data-binary "@$T/proj2.zip" "$U/api/store/put?kind=project&k=6"); lvl_is "$(copy 7 1)" 0.25200 5 && ok "project 2's file from the page as project 7: $r" || bad "a project file: $r"
r=$(store '{"op":"project-open","k":6}'); wait_for 10 '[ "$(field proj_open)" = 6 ] && [ "$(field id0)" = sw-testsine ] && [ "$(field ival0 | cut -d" " -f1)" = 32 ]' \
    && ok "project 7 opens with it" || bad "project 7: $r '$(field id0)' '$(field ival0)'"
# its worker busy as its project is left: project 7's copy gets the last sound, whatever opens next
put 0 sw-testnap; sleep 1; nap() { tail -c +57 "$1" 2>/dev/null | sed -n 's/.*nap \([0-9]*\).*/\1/p'; }
wait_for 4 '[ "$(nap "$(copy 7 1)")" = 0 ]' || bad "Nap Test's copy: '$(nap "$(copy 7 1)")'"
store '{"op":"project-save","k":6}' >/dev/null
set_ 0 0 127; set_ 0 1 175; sleep 0.3
store '{"op":"project-open","k":0}' >/dev/null
wait_for 15 'store "{\"op\":\"project-open\",\"k\":6}" | grep -q "\"ok\":true"'; sleep 2.5
wait_for 15 '[ "$(field proj_open)" = 6 ] && [ "$(field pfw_loading)" = 0 ] && [ "$(field id0)" = sw-testnap ]'; sleep 1
[ "$(field ival0)" = "127 175" ] && [ "$(nap "$(copy 7 1)")" = 175 ] && ok "left while its worker had it (1.5 s), and back at once: its last sound is there" \
    || bad "left while busy: '$(field ival0)', copy '$(nap "$(copy 7 1)")', $(tail -c +57 "$(copy 1 1)" | head -c 60)"
[ "$(lvl "$(copy 1 1)")" = 1.00000 ] && ok "project 1's copy is its own still" || bad "project 1's copy: $(head -c 200 "$(copy 1 1)" | tr -c 'a-z0-9 .' '.')"
# States while its worker has it: after it, with it
press 51; cmd "cc 43 127"; sleep 0.4; hit 98; cmd "cc 43 0"; sleep 1.2
set_ 0 1 199; sleep 0.3; hit 94; sleep 0.3; [ ! -e "$(st sw-testnap 2)" ] || bad "a state was stored while its worker had it"
wait_for 6 '[ "$(nap "$(st sw-testnap 2)")" = 199 ]' && ok "a state saved while its worker has it: after it" || bad "the state: '$(nap "$(st sw-testnap 2)")'"
for n in 5 6 7 8 9 10; do set_ 0 1 $((140 + n)); sleep 0.25; hit $((92 + n - (n > 7 ? 16 : 0))); wait_for 4 "[ -s \"\$(st sw-testnap $n)\" ]" || bad "state $n, asked for while it was busy"; done
grep -q "Nap Test: Busy\|sw-testnap: Busy" "$L" && bad "$(grep Busy "$L" | head -1)" || ok "six times more: each was stored, none given up"
press 51
late_ok "the whole part"
put 0 sw-testsine; set_ 0 0 100; sleep 0.3
stop
[ "$(lvl "$(copy 7 1)")" = 0.78740 ] && [ "$(lvl "$R/states/sw-testsine/flash.bin")" = 0.78740 ] && ok "stopped 0.3 s after a knob: its files have it" \
    || bad "the exit: '$(lvl "$(copy 7 1)")' '$(lvl "$R/states/sw-testsine/flash.bin")'"
start
wait_for 25 '[ "$(field id0)" = sw-testsine ]' && [ "$(field ival0 | cut -d' ' -f1)" = 100 ] && [ "$(field proj_open)" = 6 ] && ok "started again: project 7, its sound" \
    || bad "the restart: '$(field id0)' '$(field ival0)' $(field proj_open)"
[ "$(( $(field states0) & 16 ))" = 16 ] && ok "its states are listed" || bad "its states: $(field states0)"
# one with no sound to store, where another's copy was: no copy of another one stays, and it comes back
put 0 sw-testbare; wait_for 5 '[ ! -e "$(copy 7 1)" ]' && ok "Bare Test (no state, no parameters): the copy of the one before is gone" || bad "its copy: $(ls -la "$(copy 7 1)")"
stop; start
wait_for 25 '[ "$(field id0)" = sw-testbare ]' && ok "and the project brings it back" || bad "Bare Test after a restart: '$(field id0)', $(grep testbare "$L" | tail -1)"
find "$R" -name '*.kept-*' | grep -q . && bad "kept copies: $(find "$R" -name '*.kept-*' | head -3)" || ok "nothing had to be kept"
stop
fi

# ======================================================================================================== D
if part D "late results"; then
new_root; echo 0 > "$DLY"
RFM14_TEST_INST_MS=$DLY start
put 0 sw-testsine; set_ 0 0 127; lvl_is "$(copy 1 1)" 1.00000; put 0 felucca; wait_for 5 'grep -q felucca "$R/move/projects/move-project-01.fw1.json"'
grep -q '"hash"' "$R/move/projects/move-project-01.fw1.json" && ok "Felucca in its place: the project's copy is Felucca's" || bad "the copy: $(cat "$R/move/projects/move-project-01.fw1.json")"
echo 1500 > "$DLY"
load 0 sw-testpoly; sleep 0.3; load 0 choralroot; wait_for 10 '[ "$(field id0)" = choralroot ]'; sleep 2.2
[ "$(field id0)" = choralroot ] && ok "an instrument asked for, then a firmware: the firmware stays" || bad "the late instrument came in: '$(field id0)'"
load 0 sw-testpoly; sleep 0.3; edit 17 0 0; sleep 3
[ -z "$(field id0)" ] && ok "asked for, then the slot emptied: it stays empty" || bad "a late load after an unload: '$(field id0)'"
load 0 sw-testpoly; sleep 0.2; load 0 sw-testsine; wait_for 10 '[ "$(field id0)" = sw-testsine ]'; sleep 2
[ "$(field id0)" = sw-testsine ] && [ "$(field ival0 | cut -d' ' -f1)" = 127 ] && ok "two asked for: the second, with its own last sound" || bad "two loads: '$(field id0)' '$(field ival0)'"
grep -c "sw-testpoly" "$L" >/dev/null && grep -q "slot 1: Poly" "$L" && bad "Poly Test was in slot 1" || ok "the first never came in"
# a project left while an instrument is on its way into it
cmd "cc 43 127"; sleep 0.4; hit 94; cmd "cc 43 0"; sleep 1.2; hit 16; sleep 1.5
store '{"op":"project-save","k":0}' >/dev/null
c0=$(cat "$(copy 1 1)" | cksum)
load 1 sw-testpoly; sleep 0.2; store '{"op":"project-new","k":1}' >/dev/null; sleep 4.5
[ -z "$(field id1)" ] && [ ! -e "$(copy 2 2)" ] && ok "a load, then a new project: its slots stay empty" || bad "the late load in project 2: '$(field id1)'"
# a state on its way as the project changes: never in the other project's sound
echo 0 > "$DLY"; store '{"op":"project-open","k":0}' >/dev/null; wait_for 10 '[ "$(field id0)" = sw-testsine ] && [ "$(field proj_open)" = 0 ]'
set_ 0 0 16; store '{"op":"state-save","slot":0,"id":"sw-testsine","k":2}' >/dev/null; set_ 0 0 100; lvl_is "$(copy 1 1)" 0.78740
store '{"op":"project-dup","k":0,"to":2}' >/dev/null; lvl_is "$(copy 3 1)" 0.78740
echo 1500 > "$DLY"
cmd "cc 43 127"; sleep 0.4; hit 98; cmd "cc 43 0"; sleep 1; hit 94; sleep 0.2
curl -s -o /dev/null -X POST -H 'Content-Type: application/json' --data '{"op":"project-open","k":2}' "$U/api/store" &
wait_for 15 '[ "$(field proj_open)" = 2 ] && [ "$(field pfw_loading)" = 0 ]'; sleep 4; echo 0 > "$DLY"
[ "$(field proj_open)" = 2 ] && [ "$(field ival0 | cut -d' ' -f1)" = 100 ] && [ "$(lvl "$(copy 3 1)")" = 0.78740 ] \
    && ok "a state asked for in project 1, project 3 opened meanwhile: project 3's sound is its own" \
    || bad "the late state: project $(field proj_open), '$(field ival0)', copy 3 '$(lvl "$(copy 3 1)")'"
[ "$(lvl "$(copy 1 1)")" = 0.12600 ] && [ "$(lvl "$(st sw-testsine 2)")" = 0.12600 ] && ok "(it came before project 3 was read: project 1 has it)" || bad "project 1 '$(lvl "$(copy 1 1)")', state '$(lvl "$(st sw-testsine 2)")'"
echo 1500 > "$DLY"; sleep 1.5; hit 94; sleep 0.2; store '{"op":"project-new","k":5}' >/dev/null; sleep 4; echo 0 > "$DLY"
[ "$(field proj_open)" = 5 ] && [ -z "$(field id0)" ] && [ ! -e "$(copy 6 1)" ] && [ "$(lvl "$(copy 3 1)")" = 0.78740 ] \
    && ok "a state asked for in project 3, then a new project: its slots stay empty, project 3's sound is as it was" \
    || bad "the late state in a new project: '$(field id0)', copy 3 '$(lvl "$(copy 3 1)")'"
store '{"op":"project-open","k":2}' >/dev/null; wait_for 10 '[ "$(field id0)" = sw-testsine ]'; sleep 1.2
# states of an instrument that has gone meanwhile
press 51; echo 1500 > "$DLY"
cmd "cc 43 127"; sleep 0.4; hit 98; cmd "cc 43 0"; sleep 1; hit 94; sleep 0.2; load 0 felucca
wait_for 10 '[ "$(field id0)" = felucca ]'; sleep 2.5; echo 0 > "$DLY"
[ "$(field id0)" = felucca ] && grep -q '"id":"felucca"' "$R/move/projects/move-project-03.fw1.json" && ok "a state asked for, Felucca loaded after it: Felucca, and its copy" \
    || bad "after it: '$(field id0)' $(cat "$R/move/projects/move-project-03.fw1.json")"
# a load by hand while a project's instrument is on its way: the project's does not come in
put 0 sw-testsine; sleep 1; store '{"op":"project-save","k":2}' >/dev/null; store '{"op":"project-new","k":7}' >/dev/null; sleep 1
n0=$(grep -c "slot 1: sw-testsine with" "$L"); echo 1500 > "$DLY"; store '{"op":"project-open","k":2}' >/dev/null; sleep 0.2
load 0 choralroot; wait_for 12 '[ "$(field id0)" = choralroot ]'; echo 0 > "$DLY"; sleep 2
[ "$(field id0)" = choralroot ] && [ "$(grep -c "slot 1: sw-testsine with" "$L")" = "$n0" ] && ok "a load by hand while a project's instrument is on its way: only that" \
    || bad "the project's late instrument came in too: '$(field id0)', $(grep "slot 1: " "$L" | tail -2 | tr '\n' ';')"
wait_for 25 '[ "$(field pfw_loading)" = 0 ]'
# a state asked for while its worker had it, another instrument in its place before it was free: nobody's
press 51; put 0 sw-testnap; sleep 1; cmd "cc 43 127"; sleep 0.4; hit 98; cmd "cc 43 0"; sleep 1.2
echo 1200 > "$DLY"; load 0 sw-testsine; sleep 0.1; set_ 0 1 199; sleep 0.4; hit 97
wait_for 10 '[ "$(field id0)" = sw-testsine ]'; sleep 3.2; echo 0 > "$DLY"
[ ! -e "$(st sw-testsine 5)" ] && [ ! -e "$(st sw-testnap 5)" ] && ok "a state asked of one that was busy and then replaced: not the other one's sound" \
    || bad "a state was stored: $(ls "$R/states/sw-testsine" "$R/states/sw-testnap" | tr '\n' ' ')"
for f in "$R"/states/felucca/*.bin; do head -c 8 "$f" | grep -q RFM1INST && bad "$f holds an instrument's sound"; done
for f in "$R"/states/sw-*/*.bin; do
    d=$(basename "$(dirname "$f")"); i=$(dd if="$f" bs=1 skip=16 count=32 2>/dev/null | tr -d '\000')
    [ "$(head -c 8 "$f")" = RFM1INST ] && [ "$i" = "$d" ] || bad "$f is '$i's"
done
ok "every stored sound is its folder's"
late_ok "the whole part"
stop
fi

# ======================================================================================================== E
if part E "refusals, one removed and put back"; then
new_root; start
put 0 sw-testsine; set_ 0 0 32; lvl_is "$(copy 1 1)" 0.25200
put 1 felucca
for id in sw-testcrash sw-testhang; do
    s0=$(curl -s "$U/api/status" | grep -c late)
    load 2 $id; wait_for 40 "grep -q \"engine: $id: \" \"$L\"" && [ -z "$(field id2)" ] && [ "$(field id0)" = sw-testsine ] \
        && ok "$id refused: $(grep "engine: $id: " "$L" | tail -1 | cut -c1-110)" || bad "$id: '$(field id2)'"
done
n=$(grep -c "engine: sw-testcrash: " "$L"); t0=$(date +%s%N); load 2 sw-testcrash; wait_for 5 "[ \$(grep -c 'engine: sw-testcrash: ' \"$L\") -gt $n ]" \
    && ok "again: refused at once, from what is known" || bad "the second time"
late_ok "with two probes, one hung"
# too busy: out after two seconds, the project keeps it
load 2 sw-testhog; wait_for 20 '[ "$(field id2)" = sw-testhog ]' && ok "Hog Test loads (2.4 ms a block)" || bad "Hog Test: '$(field id2)'"
wait_for 10 '[ -z "$(field id2)" ]' && grep -q "slot 3: Too busy: sw-testhog" "$L" && [ "$(field id0)" = sw-testsine ] \
    && ok "Too busy: out ($(grep "Too busy" "$L" | tail -1 | sed 's/.*busy: //'))" || bad "Hog Test stays: '$(field id2)'"
shot busy
[ "$(field want2)" = sw-testhog ] && ok "the project still wants it" || bad "wanted: '$(field want2)'"
cmd "cc 43 127"; sleep 0.4; hit 94; cmd "cc 43 0"; sleep 1.2; hit 16; sleep 1
store '{"op":"project-save","k":0}' >/dev/null; sleep 0.5
grep -aq "sw-testhog" "$R/move/projects/move-project-01.rfmmove" && ok "and its file says so" || bad "the project's file has no sw-testhog"
stop
# removed: its slot empty, its id and sound kept through a save; put back: it comes back as it was
mv "$SG/testsine" "$AWAY/testsine"
c0=$(cksum < "$(copy 1 1)"); start
wait_for 10 'grep -q "sw-testsine is not installed" "$L"' && [ -z "$(field id0)" ] && [ "$(field want0)" = sw-testsine ] && [ "$(field id1)" = felucca ] \
    && ok "removed: slot 1 empty, wanted still, the others there" || bad "removed: '$(field id0)' wanted '$(field want0)' '$(field id1)'"
sleep 1; press 51; cmd "cc 43 127"; sleep 0.4; hit 94; cmd "cc 43 0"; sleep 1.2; hit 20; sleep 0.5
store '{"op":"project-save","k":0}' >/dev/null
r=$(store '{"op":"project-dup","k":0,"to":3}'); sleep 0.5
grep -aq sw-testsine "$R/move/projects/move-project-01.rfmmove" && [ "$(cksum < "$(copy 1 1)")" = "$c0" ] && [ "$(cksum < "$(copy 4 1)")" = "$c0" ] \
    && ok "saved and duplicated without it: its id and its sound are kept, byte for byte" || bad "without it: $r $(ls "$R/move/projects")"
stop
mv "$AWAY/testsine" "$SG/testsine"; start
wait_for 25 '[ "$(field id0)" = sw-testsine ]' && [ "$(field ival0 | cut -d' ' -f1)" = 32 ] && ok "put back: it and its sound" || bad "put back: '$(field id0)' '$(field ival0)'"
# a damaged copy: the slot empty, the file as it is
stop
printf 'X' | dd of="$(copy 1 1)" bs=1 seek=60 conv=notrunc 2>/dev/null; c0=$(cksum < "$(copy 1 1)"); start
wait_for 25 'grep -q "sw-testsine did not load" "$L"' && [ -z "$(field id0)" ] && [ "$(field want0)" = sw-testsine ] && ok "a damaged copy: the slot empty, wanted still" || bad "damaged: '$(field id0)'"
store '{"op":"project-save","k":0}' >/dev/null; sleep 1
[ "$(cksum < "$(copy 1 1)")" = "$c0" ] && ok "and the file is as it was after a save" || bad "the damaged file was written over"
put 0 sw-testsine; set_ 0 0 127; lvl_is "$(copy 1 1)" 1.00000
K=$(ls "$(copy 1 1)".kept-* 2>/dev/null | grep -v json | head -1)
[ -n "$K" ] && [ "$(cksum < "$K")" = "$c0" ] && ok "loaded there by hand: what was damaged is kept beside it ($(basename "$K"))" || bad "nothing kept: $(ls "$R/move/projects")"
stop
fi

# ======================================================================================================== F
if part F "--threads 0, the page's data"; then
new_root; start --threads 0
put 0 sw-testsine; sleep 0.5
on 69; heard 0 "--threads 0: a note"; set_ 0 0 32; sleep 2.3; p=$(field ipk0)
[ "${p:-0}" -gt 100 ] && lvl_is "$(copy 1 1)" 0.25200 && ok "its knob, and its sound saved (peak $p)" || bad "serial: peak '$p' '$(lvl "$(copy 1 1)")'"
off 69; silent 0 "its note-off: silent"
put 1 sw-testnap; on 60; set_ 1 1 130; sleep 1; off 60; silent 0 "Nap Test's slow knob beside it: silent after"
late_ok "--threads 0"
stop; new_root; start
put 0 sw-testsine; put 1 sw-testnap; on 69; set_ 1 1 50; sleep 2.5
for n in 1 2 3; do set_ 1 0 $((n * 20)); sleep 2.4; done
wait_for 4 'tail -c +57 "$(copy 1 2)" | grep -q "level 0.47240 nap 50"' && [ "$(field late)" = 0 ] && [ "$(field ipk0)" -gt 500 ] \
    && ok "a sound that takes 18 ms to read, saved four times beside a slot that plays: no late block" \
    || bad "a slow read: $(field late) late, copy '$(tail -c +57 "$(copy 1 2)")', slot 1 '$(field ipk0)'"
off 69
S=$(status); echo "$S" | perl -e 'local $/; my $s = <STDIN>; my ($o, $c) = (0, 0); $s =~ s/"(\\.|[^"\\])*"//g; $o = () = $s =~ /[\[{]/g; $c = () = $s =~ /[\]}]/g; exit($o == $c && $s =~ /\}\s*$/ ? 0 : 1)' \
    && echo "$S" | grep -q '{"id":"sw-testsine","inst":1,"cpu":[0-9]' && ok "the status: whole, its slot's figures" || bad "the status: $(echo "$S" | tail -c 200)"
curl -s "$U/api/store" | grep -q '{"id":"sw-testsine","name":"Sine Test","version":"1.2.3","used":0,"cur":0,"proj":0' && ok "the page's States: its name, its version" || bad "/api/store: $(curl -s "$U/api/store" | grep -o '"slots":.*')"
[ "$(post /api/load '{"slot":2,"id":"sw-none"}')" != 202 ] && ok "a page's load of one that is not there: refused" || bad "/api/load sw-none"
stop
fi

# ======================================================================================================== G
if part G "an FM-1 on USB-A (a fake one)"; then
new_root; FM1="--fake-fm1 --no-fm1-wifi --fm1-usba-screen"; start
ff() { curl -s "$U/api/test/fm1" | tr ',{}' '\n\n\n' | sed -n "s/^\"$1\":\"*\([^\"]*\)\"*$/\1/p" | head -1; }
unit() { post /api/test/fm1 "{\"op\":\"$1\",\"a\":$2,\"b\":$3}" >/dev/null; }
wait_for 12 '[ "$(ff session)" = 1 ]' && wait_for 15 '[ "$(ff screen_exact)" = 1 ] && [ "$(ff plug)" = 0 ]' && ok "linked: it shows Felucca's screen" || bad "the FM-1: $(curl -s "$U/api/test/fm1" | cut -c1-200)"
unit key 10 110; heard 0 "its key plays Felucca"; unit key 10 0; sleep 2
put 0 sw-testsine
wait_for 10 '[ "$(ff plug)" = 1 ]' && ok "an instrument there: the plug screen" || bad "an instrument: plug '$(ff plug)'"
n0=$(field notes0); unit key 10 110; unit enc 0 1; silent 0 "its keys and encoders: nothing goes through"; unit key 10 0
[ "$(field notes0)" = "$n0" ] && [ "$(field iheld0)" = 0 ] || bad "a key went through: notes $n0 -> $(field notes0)"
unit trs 60 100; heard 0 "its MIDI jack plays it"; unit trs 60 0; silent 0 "let go: silent"
put 0 felucca; wait_for 15 '[ "$(ff plug)" = 0 ] && [ "$(ff screen_exact)" = 1 ]' && ok "Felucca again: its screen" || bad "Felucca again: plug '$(ff plug)' exact '$(ff screen_exact)'"
edit 17 0 0; sleep 3; [ "$(ff plug)" = 0 ] && ok "nothing there: dark, no plug" || bad "an empty slot: plug '$(ff plug)'"
stop; FM1=
fi

# (a sanitizer build says one line of testcrash, which crashes on purpose in its probe's process)
grep -hE "GUARD|SUMMARY: |runtime error" "$T"/host*.log | grep -v "SEGV .*testcrash.c:[0-9]* in create" && bad "see the line above"
echo "inst_e2e: $checks checks, $fail failed"
if [ $fail != 0 ]; then for f in "$T"/host*.log; do cp "$f" build/test-out/inst_e2e_"$(basename "$f")"; done; fi
[ $fail = 0 ]
