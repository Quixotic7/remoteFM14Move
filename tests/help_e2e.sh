#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The page's Help panel's back end on the simulator, in the build image after make: rfm1cs's help key (move.h
# rfm_move_help_ctx) in the status's "help" as the simulated Move changes view, page and held button, and the module's
# help.json served read-only (GET /api/help):
#   - at the start: the FM-1 layout ("fm1"); Track 4 held: "track4";
#   - Track 4 held + pad 3: the Kit view ("kit/samplekit"), the jog to its Warp page ("kit/warp"), a step held
#     ("kit/step"), Shift held ("shift");
#   - Track 4 held + pad 4: the Looper view ("looper/grid"), the jog to its Warp page ("looper/warp");
#   - Track 1's tap: the FM-1 layout again ("fm1"); Track 4's taps (its round): the Mixer ("fx/mixer");
#   - GET /api/help: the module's help.json (its Kit and Shift Shortcuts pages); POST: refused.
#   tests/help_e2e.sh      (after make)
set -u
cd "$(dirname "$0")/.."
fail=0; checks=0
ok() { checks=$((checks + 1)); echo "  ok    $*"; }
bad() { checks=$((checks + 1)); fail=$((fail + 1)); echo "  FAIL  $*"; }
echo "help_e2e"
T=$(mktemp -d /tmp/rfm14help.XXXXXX)
FWS=$T/fws; mkdir -p "$FWS"
cp build/fw/felucca-1.8.2.* "$FWS/"
SIM=$T/sim; R=$T/root; SMP=$T/Samples; LIB=$SMP/RemoteFM1
mkdir -p "$SIM" "$R" "$SMP" "$LIB"
echo "http://127.0.0.1:1" > "$R/catalog-url"
PORT=17863; U="http://127.0.0.1:$PORT"; L=$T/host.log
mkdir -p build/test-out
status() { curl -s "$U/api/status"; }
field() { status | tr ',{}' '\n\n\n' | sed -n "s/^\"$1\":\"*\([^\"]*\)\"*$/\1/p" | head -1; }
wait_for() { _n=$(( $1 * 10 )); shift; while [ $_n -gt 0 ]; do eval "$1" && return 0; sleep 0.1; _n=$((_n - 1)); done; return 1; }
cmd() { printf '%s\n' "$@" > "$SIM/mr-cmd"; sleep 0.06; }
press() { cmd "cc $1 127"; cmd "cc $1 0"; }
hit() { cmd "note $1 100"; sleep 0.08; cmd "note $1 0"; }
# the status's help key is $1 within 3 s (the status is made once a second)
help_is() { wait_for 3 "[ \"\$(field help)\" = '$1' ]"; }
check() { if help_is "$1"; then ok "$2: help \"$1\""; else bad "$2: help '$(field help)', want '$1'"; fi; }

build/sim/remotefm1-host --root "$R" --port $PORT --sim-dir "$SIM" --firmwares "$FWS" --site build/site --fw felucca \
    --test-api --no-fm1 --takes-dir "$LIB" --samples-dir "$SMP" >>"$L" 2>&1 &
HOST=$!
wait_for 10 '[ -p "$SIM/mr-cmd" ] && grep -q "host=RemoteFM1 on Move" "$SIM/mr-state" 2>/dev/null' \
    && wait_for 15 '[ "$(field session)" = 2 ] && grep -q "drew=1" "$SIM/mr-state"' \
    || { bad "the host did not start"; tail -20 "$L"; exit 1; }
sleep 2.5

check fm1 "the FM-1 layout"
cmd "cc 40 127"; sleep 0.6
check track4 "Track 4 held"
hit 94; cmd "cc 40 0"; sleep 0.4                               # (+ pad 3: the Kit view)
check kit/samplekit "the Kit view (its first page)"
n=0; while [ $n -lt 8 ] && [ "$(field help)" != kit/warp ]; do cmd "cc 14 1"; sleep 1.2; n=$((n + 1)); done
check kit/warp "the jog to the kit's Warp page"
cmd "note 18 127"; sleep 0.2                                   # (step 3 held)
check kit/step "a step held"
cmd "note 18 0"; sleep 0.4
check kit/warp "the step let go"
cmd "cc 49 127"; sleep 0.2                                     # (Shift held)
check shift "Shift held"
cmd "cc 49 0"; sleep 0.4
cmd "cc 40 127"; sleep 0.4; hit 95; cmd "cc 40 0"; sleep 0.4   # (Track 4 held + pad 4: the Looper view)
check looper/grid "the Looper view (the Loops page: the grid)"
cmd "cc 14 1"; sleep 1.2; cmd "cc 14 1"; sleep 1.2
check looper/warp "the jog to the looper's Warp page"
press 43; sleep 0.5                                            # (Track 1's tap: its firmware, the FM-1 layout)
check fm1 "Track 1's tap: the FM-1 layout again"
n=0; while [ $n -lt 4 ] && [ "$(field help)" != fx/mixer ]; do press 40; sleep 1.2; n=$((n + 1)); done   # (Track 4's round)
check fx/mixer "Track 4's taps: the Mixer"

# ---------------------------------------------------------------- the help text, read-only
curl -s -o "$T/help.json" -w '%{http_code} %{content_type}' "$U/api/help" > "$T/help.code"
if [ "$(cut -d' ' -f1 "$T/help.code")" = 200 ] && cmp -s "$T/help.json" module/help.json \
    && grep -q '"Shift Shortcuts"' "$T/help.json" && grep -q '"Kit Mix: the kit'"'"'s."' "$T/help.json"; then
    ok "GET /api/help: the module's help.json ($(cat "$T/help.code"))"
else bad "GET /api/help: $(cat "$T/help.code")"; fi
code=$(curl -s -o /dev/null -w '%{http_code}' -X POST --data '{}' "$U/api/help")
[ "$code" -ge 400 ] && ok "POST /api/help refused ($code)" || bad "POST /api/help: $code"

cmd quit; wait $HOST
cp "$L" build/test-out/help_host.log
echo "help_e2e: $checks checks, $fail failed (the host's log: build/test-out/help_host.log)"
[ $fail = 0 ]
