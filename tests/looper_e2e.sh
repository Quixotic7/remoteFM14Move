#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The looper (src/looper.c; rfm1cs-abletonmove's looper stage 1, docs/design/LOOPER-SPEC.md) on the simulator, in the
# build image after make, through the simulator's command pipe (the Move's pads, steps, knobs, buttons) and the status:
#   - Track 4 held + its pad 4: the Looper view; the round (Track 4's taps) reaches it from the Kit;
#   - Felucca played (a held note, the test API), Play, a tap on slot 1-1 (the top row's first pad): armed, recording
#     from the bar; the red pad tapped: it ends at the next bar and plays at once; its WAV in the project's own folder
#     (Kits/Projects/NN/Loops/1-1 <bpm>bpm <n>b.wav), whole bars long;
#   - the note let go: the loop still sounds (the mix's peak, the looper's lane);
#   - the loop keys in the Looper view: an overdub, undone and redone while it plays on; stop at the bar, now; play;
#     clear, undone; a take stopped with Stop kept and silent;
#   - Track 4 held + the volume knob in the Looper view: the Loops strip's level (the Mixer's fifth);
#   - the sampler offers its Loops tab (and the Looper source);
#   - the project saved and duplicated (Copy + project 1, an empty pad): the copy's folder holds Loops/ too;
#   - a second start: the project's loop back in slot 1-1 (loaded from its file).
#   tests/looper_e2e.sh      (after make)
set -u
cd "$(dirname "$0")/.."
fail=0; checks=0
ok() { checks=$((checks + 1)); echo "  ok    $*"; }
bad() { checks=$((checks + 1)); fail=$((fail + 1)); echo "  FAIL  $*"; }
echo "looper_e2e"
T=$(mktemp -d /tmp/rfm14loop.XXXXXX)
FWS=$T/fws; mkdir -p "$FWS"
cp build/fw/felucca-1.8.2.* build/fw/choralroot-0.43.* "$FWS/"
SIM=$T/sim; R=$T/root; SMP=$T/Samples; LIB=$SMP/RemoteFM1; CAP=$T/cap
mkdir -p "$SIM" "$R" "$SMP" "$LIB" "$CAP"
echo "http://127.0.0.1:1" > "$R/catalog-url"
PORT=17849; U="http://127.0.0.1:$PORT"; L=$T/host.log
mkdir -p build/test-out
status() { curl -s "$U/api/status"; }
field() { status | tr ',{}' '\n\n\n' | sed -n "s/^\"$1\":\"*\([^\"]*\)\"*$/\1/p" | head -1; }
arr() { status | sed -n "s/.*\"$1\":\[\([^]]*\)\].*/\1/p" | head -1; }   # a status array, as "a,b,c,d"
nth() { echo "$1" | cut -d, -f"$2"; }
wait_for() { _n=$(( $1 * 10 )); shift; while [ $_n -gt 0 ]; do eval "$1" && return 0; sleep 0.1; _n=$((_n - 1)); done; return 1; }
cmd() { printf '%s\n' "$@" > "$SIM/mr-cmd"; sleep 0.06; }
press() { cmd "cc $1 127"; cmd "cc $1 0"; }
hit() { cmd "note $1 100"; sleep 0.08; cmd "note $1 0"; }
shot() { rm -f "$SIM/mr-screen.pbm"; cmd shot; wait_for 3 '[ -s "$SIM/mr-screen.pbm" ]'; }
midi() { curl -s -o /dev/null -X POST --data "{\"track\":0,\"b0\":$1,\"b1\":$2,\"b2\":$3}" "$U/api/test/midi"; }
start() {
    build/sim/remotefm1-host --root "$R" --port $PORT --sim-dir "$SIM" --firmwares "$FWS" --site build/site --fw felucca \
        --test-api --no-fm1 --takes-dir "$LIB" --samples-dir "$SMP" --fx-dir build/fxmods "$@" >>"$L" 2>&1 &
    HOST=$!
    wait_for 10 '[ -p "$SIM/mr-cmd" ] && grep -q "host=RemoteFM1 on Move" "$SIM/mr-state" 2>/dev/null' \
        && wait_for 15 '[ "$(field session)" = 2 ] && grep -q "drew=1" "$SIM/mr-state" && [ -n "$(field loop_cur)" ]'
}
stop() { cmd quit; wait $HOST; RC=$?; }

# ---------------------------------------------------------------- the Looper view
start --capture "$CAP" --capture-seconds 120 || { bad "the host did not start"; tail -20 "$L"; exit 1; }
sleep 2.5
cmd "cc 40 127"; sleep 0.4; hit 95; cmd "cc 40 0"; sleep 0.3   # Track 4 held + its pad 4
wait_for 3 '[ "$(field loop_shown)" = 1 ]' && ok "Track 4 held + pad 4: the Looper view" \
    || bad "the Looper view: shown '$(field loop_shown)'"
shot; cp "$SIM/mr-screen.pbm" build/test-out/loop_rest.pbm
cmd "cc 40 127"; sleep 0.4; hit 94; cmd "cc 40 0"; sleep 0.3   # (the Kit view)
press 40; sleep 0.5                                            # (Track 4's tap from the Kit: the Looper)
wait_for 3 '[ "$(field loop_shown)" = 1 ]' && ok "Track 4's round: Kit, then Looper" \
    || bad "the round to the Looper: shown '$(field loop_shown)' kit '$(field kit_shown)'"
tabs=$(field smp_tabs)
[ -n "$tabs" ] && [ $((tabs & 8)) = 8 ] && ok "the sampler offers its Loops tab (tabs $tabs)" || bad "the Loops tab offered: tabs '$tabs'"

# ---------------------------------------------------------------- a recording at the bar, it plays at once
midi 144 60 110; midi 144 67 100; sleep 0.5                    # (Felucca sounding: the Played source)
press 85; sleep 0.3                                            # Play
wait_for 3 '[ "$(field seq_playing)" = 1 ]' || bad "Play: seq_playing '$(field seq_playing)'"
cmd "cc 14 1"; sleep 0.12; cmd "cc 14 1"; sleep 0.12; cmd "cc 14 1"; sleep 1.3   # (round 2: the Record page, where a tap records; batch 2: after Warp)
hit 92                                                         # (slot 1-1: the top row's first pad)
wait_for 4 '[ "$(field loop_rec)" = 0 ] && [ "$(field loop_rec_state)" = 2 ]' \
    && ok "a tap on slot 1-1: recording from the bar (state $(field loop_rec_state))" \
    || bad "the recording: rec '$(field loop_rec)' state '$(field loop_rec_state)' recs '$(field loop_recs)'"
shot; cp "$SIM/mr-screen.pbm" build/test-out/loop_recording.pbm
wait_for 6 '[ "$(field loop_rec_bar)" -ge 2 ]' || bad "the second bar: bar '$(field loop_rec_bar)'"
hit 92                                                         # (the red pad: it ends at the next bar)
wait_for 6 '[ "$(field loop_done)" -ge 1 ] && [ "$(nth "$(arr loop_play)" 1)" = 0 ]' \
    && ok "the red pad: it ended at the bar and plays at once (lane 1 plays scene 1)" \
    || bad "the end: done '$(field loop_done)' play '$(arr loop_play)' rec '$(field loop_rec)' slots '$(field loop_slots)'"
P1="$LIB/Kits/Projects/$(printf %02d $(($(field proj_cur) + 1)))"
F=$(ls "$P1/Loops/" 2>/dev/null | grep '^1-1 .*bpm .*b\.wav$' | head -1)
if [ -n "$F" ]; then
    bars=$(echo "$F" | sed -n 's/.* \([0-9]*\)b\.wav$/\1/p'); bpm=$(echo "$F" | sed -n 's/.* \([0-9]*\)bpm .*/\1/p')
    size=$(wc -c < "$P1/Loops/$F" | tr -d ' ')
    want=$(awk -v b="$bars" -v t="$bpm" 'BEGIN { printf "%d", 44 + 4 * int(b * 4 * 60 / t * 44100 + 0.5) }')
    d=$((size - want)); [ $d -lt 0 ] && d=$((-d))
    [ "$bars" -ge 2 ] && [ $d -le 8 ] && [ "$(field loop_file)" = "$F" ] \
        && ok "its WAV in the project's folder: Loops/$F ($bars bars, $size bytes: whole bars at $bpm BPM)" \
        || bad "the WAV: $F bars '$bars' size $size want $want file '$(field loop_file)'"
else
    bad "no WAV in $P1/Loops: $(ls -R "$LIB/Kits" 2>&1 | tr '\n' ' ')"
fi
midi 128 60 0; midi 128 67 0; sleep 1.5                        # (Felucca let go: the loop alone)
wait_for 4 '[ "$(field loop_peak)" -gt 500 ] && [ "$(field peak)" -gt 500 ]' \
    && ok "the note let go: the loop sounds through the mix (lane peak $(field loop_peak), the mix's $(field peak))" \
    || bad "the loop heard: lane peak '$(field loop_peak)' mix '$(field peak)'"
shot; cp "$SIM/mr-screen.pbm" build/test-out/loop_playing.pbm

# ---------------------------------------------------------------- the loop keys (an RC-505's), a scene, the strip
hold_key() { cmd "note $1 100"; sleep "$2"; cmd "note $1 0"; }
midi 144 72 110; hit 16; sleep 1.2; hit 16; midi 128 72 0       # (lane 1's key 1, playing: overdub on, off)
wait_for 8 '[ -n "$(field loop_file)" ] && [ "$(field loop_file)" != "$F" ]'
F2=$(field loop_file)
[ -n "$F2" ] && [ "$F2" != "$F" ] && [ "$(nth "$(arr loop_play)" 1)" = 0 ] \
    && ok "key 1 twice: an overdub, its own file ($F2), the loop plays on" || bad "the overdub: file '$F2' play '$(arr loop_play)'"
out=""; n=0; want="$F"
while [ $n -lt 3 ]; do                                         # (held 1 s: undo, redo, undo; it never stops)
    hold_key 16 1.3; k=0
    while [ $k -lt 10 ]; do [ "$(nth "$(arr loop_play)" 1)" = 0 ] || out="$out stopped"; sleep 0.05; k=$((k + 1)); done
    [ "$(field loop_file)" = "$want" ] || out="$out $n:$(field loop_file)"
    [ "$want" = "$F" ] && want="$F2" || want="$F"; n=$((n + 1))
done
[ -z "$out" ] && ok "key 1 held: undo, redo, undo, the loop playing on throughout" || bad "undo / redo:$out"
hit 17                                                         # (key 2: stop, at the bar)
wait_for 2 '[ "$(nth "$(arr loop_next)" 1)" = 8 ] || [ "$(nth "$(arr loop_play)" 1)" = -1 ]' \
    && ok "key 2: lane 1's stop waits for the bar (next '$(nth "$(arr loop_next)" 1)'; a bar line close by: already stopped)" \
    || bad "key 2: next '$(arr loop_next)' play '$(arr loop_play)'"
wait_for 6 '[ "$(nth "$(arr loop_play)" 1)" = -1 ]' && ok "at the bar: stopped" || bad "the stop: play '$(arr loop_play)'"
hit 99                                                         # (vertical lanes: scene 1's pad, column 8 on top, at the bar)
wait_for 6 '[ "$(nth "$(arr loop_play)" 1)" = 0 ]' && ok "scene 1's pad: scene 1 plays again" || bad "scene 1: play '$(arr loop_play)'"
hit 17; hit 17                                                 # (again while it waits: now)
wait_for 1 '[ "$(nth "$(arr loop_play)" 1)" = -1 ]' && ok "key 2 twice: stopped now" \
    || bad "key 2 twice: play '$(arr loop_play)' next '$(arr loop_next)'"
r0=$(field loop_recs)
hit 16; wait_for 6 '[ "$(nth "$(arr loop_play)" 1)" = 0 ]' && [ "$(field loop_recs)" = "$r0" ] \
    && ok "key 1, stopped: the loop plays, nothing recorded over it" || bad "key 1, stopped: play '$(arr loop_play)' recs $r0 -> '$(field loop_recs)'"
hold_key 17 2.4
wait_for 3 '[ "$(field loop_slots)" = 0 ] && [ "$(nth "$(arr loop_play)" 1)" = -1 ]' && ok "key 2 held 2 s: cleared" \
    || bad "the clear: slots '$(field loop_slots)' play '$(arr loop_play)'"
hold_key 16 1.3
wait_for 3 '[ "$(field loop_slots)" = 1 ] && [ "$(field loop_file)" = "$F" ]' && ok "key 1 held: it is back" \
    || bad "the clear undone: slots '$(field loop_slots)' file '$(field loop_file)'"
hit 16; wait_for 6 '[ "$(nth "$(arr loop_play)" 1)" = 0 ]' || bad "the loop again: play '$(arr loop_play)'"
r0=$(field loop_done)                                          # a take in lane 2 stopped with key 2: kept, not playing
hit 20; wait_for 8 '[ "$(field loop_rec)" = 8 ] && [ "$(field loop_rec_state)" = 2 ]' || bad "lane 2's take: rec '$(field loop_rec)'"
row0() { shot; sed -n 3p "$SIM/mr-screen.pbm" | tr -cd 1 | wc -c | tr -d ' '; }   # (the pixels lit on the screen's top row)
sleep 2.3; cmd "cc 40 127"; sleep 0.4; hit 94; cmd "cc 40 0"; sleep 1   # (Track 4 held + pad 3: the Kit view, it records on)
wait_for 3 '[ "$(field kit_shown)" = 1 ]' || bad "the Kit view: '$(field kit_shown)'"
p1=$(row0); sleep 3; p2=$(row0); cp "$SIM/mr-screen.pbm" build/test-out/loop_strip.pbm
[ "$(field loop_rec_state)" = 2 ] && [ "$p1" -gt 110 ] && [ "$p2" -gt 110 ] \
    && ok "recording, in the Kit view: the REC strip stays on top ($p1, $p2 of 128 lit)" \
    || bad "the strip: $p1, $p2 lit, rec state '$(field loop_rec_state)'"
cmd "cc 40 127"; sleep 0.4; hit 95; cmd "cc 40 0"; sleep 0.5   # (the Looper again)
hit 21
wait_for 8 '[ "$(field loop_done)" -gt "$r0" ]'; sleep 0.5
[ "$(field loop_slots)" = 257 ] && [ "$(arr loop_play | cut -d, -f1,2)" = "0,-1" ] \
    && ok "a take stopped with key 2: kept, not playing" || bad "the stopped take: slots '$(field loop_slots)' play '$(arr loop_play)'"
cmd "cc 40 127"; sleep 0.4; hit 94; cmd "cc 40 0"; sleep 2.5   # (the take over: no strip in the Kit view)
p1=$(row0); [ "$p1" -lt 60 ] && ok "the take over: the strip is gone ($p1 lit)" || bad "the strip after the take: $p1 lit"
cmd "cc 40 127"; sleep 0.4; hit 95; cmd "cc 40 0"; sleep 0.5
hold_key 20 1.3                                                # (and undone: its slot empty again)
wait_for 3 '[ "$(field loop_slots)" = 1 ]' && ok "undone: gone" || bad "the take undone: slots '$(field loop_slots)'"
m0=$(field loop_mix)
cmd "cc 40 127"; sleep 0.4; cmd "cc 79 120"; sleep 0.1; cmd "cc 79 120"; sleep 0.1; cmd "cc 40 0"; sleep 0.3
wait_for 3 '[ "$(field loop_mix)" -lt "$m0" ]' && ok "Track 4 held + the volume knob: the Loops strip ($m0 -> $(field loop_mix))" \
    || bad "the strip's level: $m0 -> '$(field loop_mix)'"
# ---------------------------------------------------------------- the Mixer's live meters (2026-11-29)
[ "$(field mt_on)" = 0 ] && ok "not the Mixer: no meters kept" || bad "meters elsewhere: '$(field mt_on)'"
cmd "cc 40 127"; cmd "cc 40 0"                                 # (Track 4: the Looper -> the Mixer; the loop plays on)
wait_for 3 '[ "$(field mt_on)" = 1 ]' || bad "the Mixer: mt_on '$(field mt_on)'"
top() {   # the loops' highest meter (dB x 10) over 5 s (more than its bar), the others' in $oth
    hi=-400; oth=-400; k=0
    while [ $k -lt 50 ]; do
        v=$(field mt4); [ "${v:--400}" -gt $hi ] && hi=$v
        for q in mt0 mt1 mt2 mt3; do v=$(field $q); [ "${v:--400}" -gt $oth ] && oth=$v; done
        sleep 0.1; k=$((k + 1))
    done
}
d0=$(field mt_draws); top; h1=$hi; o1=$oth
[ "$h1" -gt -400 ] && [ "$o1" = -400 ] && [ "$(field mt_draws)" -gt "$d0" ] \
    && ok "the loop plays: the Loops meter moves ($h1), the other four silent" || bad "the meters: loops $h1 others $o1 draws $d0 -> $(field mt_draws)"
shot; cp "$SIM/mr-screen.pbm" build/test-out/loop_meters.pbm
sleep 1.2; e1=$(field mt_hi)                                   # (every reading since the Mixer opened, 25 a second)
g0=$(field master); k=0
while [ $k -lt 8 ]; do cmd "cc 79 124"; k=$((k + 1)); done     # (the volume knob down, not to 0: silent there)
sleep 1.2; g1=$(field master); e2=$(field mt_hi); top; dd=$((hi - h1))
[ "$e1" -gt -400 ] && [ $((e2 - e1)) -le 15 ] \
    && ok "while it turns down: no reading jumps up (the highest $e1 before, $e2 after)" || bad "the meter jumps up as the volume goes down: $e1 -> $e2"
[ "${g0:-0}" != "${g1:-0}" ] && [ "${dd#-}" -le 15 ] \
    && ok "the volume knob ($g0 -> $g1): the meter stays ($h1, $hi)" || bad "the meter and the volume knob: $g0 -> $g1, $h1 -> $hi"
cmd "cc 40 127"; sleep 0.4; hit 95; cmd "cc 40 0"              # (Track 4 held + pad 4: the Looper again)
wait_for 3 '[ "$(field mt_on)" = 0 ] && [ "$(field loop_shown)" = 1 ]' && ok "back in the Looper: no meters kept" \
    || bad "left the Mixer: mt_on '$(field mt_on)' looper '$(field loop_shown)'"
press 85; sleep 0.5                                            # (stopped: the loop silent, kept)

# ---------------------------------------------------------------- the project: saved, duplicated, a second start
sleep 2.5                                                      # (the project's autosave)
cmd "cc 40 127"; sleep 0.4; hit 96; cmd "cc 40 0"; sleep 0.4   # (Track 4 held + pad 5: the projects)
wait_for 3 '[ "$(field projects)" = 1 ]' || bad "the projects view: '$(field projects)'"
cmd "cc 60 127"; sleep 0.2; hit 92; sleep 0.3; hit 94; sleep 0.2; cmd "cc 60 0"
P3="$LIB/Kits/Projects/03"
wait_for 8 '[ -n "$(ls "$P3/Loops/" 2>/dev/null)" ]' && cmp -s "$P1/Loops/$F" "$P3/Loops/$F" \
    && ok "Copy + project 1, then an empty pad: project 3's folder has Loops/$F too" \
    || bad "the duplicate's Loops: $(ls -R "$LIB/Kits/Projects" 2>&1 | tr '\n' ' ')"
press 51; sleep 0.3
stop
start || { bad "the host did not start (2)"; tail -20 "$L"; exit 1; }
wait_for 8 '[ "$(field loop_slots)" = 1 ] && [ "$(field loop_bytes)" -gt 0 ]' \
    && ok "a second start: the project's loop back in slot 1-1 (loaded: $(field loop_bytes) bytes)" \
    || bad "after a start: slots '$(field loop_slots)' bytes '$(field loop_bytes)' loads '$(field loop_loads)'"
stop
cp "$L" build/test-out/looper_host.log
echo "looper_e2e: $checks checks, $fail failed (the host's log: build/test-out/looper_host.log; screens build/test-out/loop_*.pbm)"
[ $fail = 0 ]
