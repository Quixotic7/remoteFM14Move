#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# tools/inst_survey.c on real Schwung instruments. They are untrusted: built here without them, then run in a second
# container with no network, no capabilities, its file system read-only (but /tmp in memory), bounded memory and
# processes, and the modules' folder mounted read-only. Nothing of them is copied here.
#   tools/inst_survey.sh FOLDER [ID]     FOLDER: the modules' (sound_generators' contents)
set -eu
cd "$(dirname "$0")/.."
IMAGE=${IMAGE:-rfm14move-build}
MODS=$(cd "$1" && pwd)
CS=third_party/rfm1cs-abletonmove
mkdir -p build/inst-survey
docker run --rm --network none -v "$(pwd)":/w -w /w "$IMAGE" gcc -std=gnu11 -O2 -g -rdynamic -Wall -Wextra -Wno-format-truncation \
    -Isrc -Ithird_party/schwung-api -I$CS/include -I$CS/third_party/moveremote/include \
    -o build/inst-survey/inst_survey tools/inst_survey.c src/inst.c src/fx.c src/minijson.c -ldl -lm -lpthread
run() {
    docker run --rm --network none --cap-drop ALL --security-opt no-new-privileges --read-only --tmpfs /tmp:rw,size=256m \
        --memory 4g --pids-limit 512 -v "$(pwd)/build/inst-survey":/t:ro -v "$MODS":/m/sound_generators:ro \
        -w /tmp "$IMAGE" "$@"
}
if [ $# -gt 1 ]; then run /t/inst_survey --one /m "$2"; else run /t/inst_survey /m; fi
