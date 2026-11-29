#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# ChoralRoot on RemoteFM1's clock with its takeover HIDDEN (0.46.1; the owner, 2026-11-29: loops recorded with the
# takeover hidden were off time), in the build image, with that build among the development ones (skipped without it).
# As cr_tk_sync_e2e.sh: its loop and metronome started in the takeover, the takeover then hidden, RemoteFM1's tempo
# changed (Track 4 held + step 5, knob 1); every click it plays stays at the same place on RemoteFM1's song position (tests/tksync.c).
#   tests/cr_hid_sync_e2e.sh
set -u
cd "$(dirname "$0")/.."
fail=0; checks=0
ok() { checks=$((checks + 1)); echo "  ok    $*"; }
bad() { checks=$((checks + 1)); fail=$((fail + 1)); echo "  FAIL  $*"; }
echo "cr_hid_sync_e2e"
CR=$(ls build/fw-dev/choralroot-*.rfm1m 2>/dev/null | sort -V | tail -1)
if [ -z "$CR" ] || ! nm -D "$CR" | grep -q rfm1m_tk1; then
    echo "  skip  no tk1 build of ChoralRoot in build/fw-dev (make DEV_FIRMWARES=.../choralroot-<v>.rfm1)"; exit 0
fi
case "${CR##*/}" in choralroot-0.4[0-5].*|choralroot-0.46.rfm1m)
    echo "  skip  ${CR##*/} follows the Move's clock only while its takeover is shown"; exit 0;; esac
[ -x build/tools/tksync ] || { echo "  FAIL  build/tools/tksync missing (make)"; exit 1; }
T=$(mktemp -d /tmp/rfm14crhid.XXXXXX)
FWS=$T/fws; DEV=$T/dev; CAP=$T/cap; mkdir -p "$FWS" "$DEV" "$CAP"
cp "${CR%.rfm1m}".* "$DEV/"
cp build/fw/felucca-1.8.2.* "$FWS/"
SIM=$T/sim; R=$T/root; CFG=$T/cfg; SAID=$T/said.log; PAIRS=$T/pairs; mkdir -p "$SIM" "$R" "$CFG"
echo "http://127.0.0.1:1" > "$R/catalog-url"
echo '{ "debounce_ms": 0 }' > "$CFG/tts.json"
PORT=17798; U="http://127.0.0.1:$PORT"
status() { curl -s "$U/api/status"; }
of() { printf '%s' "$1" | tr ',{}' '\n\n\n' | sed -n "s/^\"$2\":\"*\([^\"]*\)\"*$/\1/p" | head -1; }
field() { of "$(status)" "$1"; }
wait_for() { _n=$(( $1 * 10 )); shift; while [ $_n -gt 0 ]; do eval "$1" && return 0; sleep 0.1; _n=$((_n - 1)); done; return 1; }
cmd() { printf '%s\n' "$@" > "$SIM/mr-cmd"; sleep 0.06; }
tk() { cmd "cc $1 127"; cmd "note 93 100"; cmd "note 93 0"; cmd "cc $1 0"; }   # Track n held + pad 2: slot n's takeover
mode() { field move_mode; }
mark() { M=$(wc -l < "$SAID" 2>/dev/null || echo 0); }
said() { tail -n +$((M + 1)) "$SAID" 2>/dev/null | grep -E -q "$1"; }
last() { tail -n +$((M + 1)) "$SAID" 2>/dev/null | tr '\n' '|' | cut -c1-200; }
M=0
FAKE_TTS_SHM=/rfm14-crhid-$$ FAKE_TTS_LOG=$SAID build/sim/remotefm1-host --root "$R" --port $PORT --sim-dir "$SIM" \
    --firmwares "$FWS" --site build/site --dev-firmwares "$DEV" --fw choralroot --test-api --no-fm1 \
    --capture "$CAP" --capture-seconds 60 \
    --screen-reader on --tts-sidecar build/tools/fake-tts --tts-shm /rfm14-crhid-$$ --tts-config "$CFG" >"$T/host.log" 2>&1 &
HOST=$!
wait_for 10 '[ -p "$SIM/mr-cmd" ] && grep -q "host=RemoteFM1 on Move" "$SIM/mr-state" 2>/dev/null' \
    && wait_for 15 '[ "$(field session)" = 2 ] && grep -q "drew=1" "$SIM/mr-state"' || { bad "the host did not start"; tail -20 "$T/host.log"; exit 1; }
# the status every 0.2 s (it is made once a second, between blocks): its block count, song position and tempo
( while kill -0 $HOST 2>/dev/null; do s=$(status); b=$(of "$s" blocks); p=$(of "$s" seq_pos); t=$(of "$s" seq_bpm10)
      [ -n "$b" ] && [ -n "$p" ] && echo "$b $p $t" >> "$PAIRS"; sleep 0.2; done ) &
POLL=$!
wait_for 10 '[ "$(field seq_set10)" = 1200 ]' && sleep 2.5 || bad "no seq_set10 in the status"
tk 43
wait_for 4 '[ "$(mode)" = 4 ] && [ "$(field tk_shown)" = 0 ]' && ok "Track 1 held + pad 2: ChoralRoot's takeover" \
    || bad "the takeover: mode '$(mode)' shown '$(field tk_shown)'"
sleep 1.6
cmd "note 93 100" "note 85 100"; cmd "note 69 100"; sleep 0.4    # MIN + m7 + D: Dm7
cmd "note 16 100" "note 16 0"; sleep 0.3                          # step 1: Dm7 in it (the loop)
cmd "note 69 0" "note 85 0" "note 93 0"; sleep 0.3
cmd "cc 49 127"; cmd "note 21 127" "note 21 0"; cmd "cc 49 0"     # Shift + step 6: its metronome
sleep 1
cmd "cc 85 127" "cc 85 0"                                         # its Play: both play
wait_for 3 '[ "$(field seq_playing)" = 1 ]' && ok "Play in the takeover: RemoteFM1's transport plays" || bad "Play: '$(field seq_playing)'"
sleep 1.5
cmd "cc 43 127"; cmd "note 92 100"; cmd "note 92 0"; cmd "cc 43 0"   # Track 1 held + pad 1: another layout, it hidden
wait_for 4 '[ "$(mode)" != 4 ] && [ "$(field tk_shown)" = -1 ]' && ok "the takeover hidden while both play (mode $(mode))" \
    || bad "not hidden: mode '$(mode)' shown '$(field tk_shown)'"
sleep 5
cmd "cc 40 127"; sleep 0.4; cmd "note 20 127" "note 20 0"; cmd "cc 40 0"; sleep 0.4   # Track 4 held + step 5: Tempo
i=0; while [ $i -lt 38 ]; do cmd "cc 71 127"; i=$((i + 1)); done                       # knob 1 down
cmd "cc 51 127" "cc 51 0"                                                              # Back: the menu closed
sleep 1.3
T2=$(field seq_set10)
[ -n "$T2" ] && [ "$T2" -lt 1180 ] && [ "$(field seq_bpm10)" = "$T2" ] && [ "$(field tk_shown)" = -1 ] \
    && ok "hidden: RemoteFM1's tempo changed to $((T2 / 10)) BPM on the Move" || bad "tempo: set '$T2' in use '$(field seq_bpm10)'"
sleep 12
printf 'quit\n' > "$SIM/mr-cmd"; wait $HOST
kill $POLL 2>/dev/null; wait $POLL 2>/dev/null
rm -f "/dev/shm/rfm14-crhid-$$"
from=$(awk '$2 >= 0 { if (++n == 12) { print $1 * 128; exit } }' "$PAIRS")   # (hidden by then)
to=$(awk '$2 >= 0 { b = $1 } END { print b * 128 }' "$PAIRS")
if [ -n "$from" ] && [ -n "$to" ] && [ -s "$CAP/mix.raw" ]; then
    build/tools/tksync "$CAP/mix.raw" "$PAIRS" "$from" "$to" > "$T/tksync.log"
    r=$(tail -1 "$T/tksync.log")
    sp=$(echo "$r" | sed -n 's/.*(spread \([0-9.]*\) ticks.*/\1/p')
    lo=$(grep -c "120.0 BPM" "$T/tksync.log"); hi=$(grep -c "$((T2 / 10)).$((T2 % 10)) BPM" "$T/tksync.log")
    [ "$lo" -ge 5 ] && [ "$hi" -ge 8 ] && awk -v s="${sp:-999}" 'BEGIN { exit !(s <= 4.0) }' \
        && ok "hidden, its beats on RemoteFM1's song position: ${r#tksync: } ($lo at 120 BPM, $hi at $((T2 / 10)))" \
        || { bad "hidden, its beats against RemoteFM1's song position: $r ($lo at 120, $hi at $((T2 / 10)))"
             grep -v "^tksync" "$T/tksync.log" | tail -24; }
else
    bad "nothing to measure: frames '$from'..'$to'"
fi
grep -q "trap" "$T/host.log" && bad "the host's log: $(grep -m1 'trap' "$T/host.log")"
echo "cr_hid_sync_e2e: $checks checks, $fail failed (the run: $T)"
exit $fail
