#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The instruments' host (src/inst.c, with fx.c's planner), in the build image (it needs Linux, and build/fxmods' test
# instruments: make): tests/inst_test.c built into build/inst-test/ and run plain, then with AddressSanitizer +
# UndefinedBehaviorSanitizer. ThreadSanitizer cannot start in the image (Docker refuses the personality() call it needs,
# and the container is not relaxed for it): tests/inst_tsan_mac.sh runs it natively; "tsan" here only tries it. The test
# instruments end the process when one is entered by two threads at once (tests/fxmods/sound_generators/guard.h).
#   tests/inst_test.sh [plain|asan-ubsan|tsan]
set -u
cd "$(dirname "$0")/.."
CS=third_party/rfm1cs-abletonmove
mkdir -p build/inst-test
SRC="tests/inst_test.c src/inst.c src/fx.c src/minijson.c"
INC="-Isrc -Ithird_party/schwung-api -I$CS/include -I$CS/third_party/moveremote/include"
fail=0
run() {   # name, extra flags
    echo "== $1"
    if ! gcc -std=gnu11 -Wall -Wextra -Wno-format-truncation -O1 -g -rdynamic $INC $2 -o "build/inst-test/inst_test-$1" $SRC \
            -ldl -lm -lpthread; then
        echo "FAIL  $1: does not build"; fail=1; return
    fi
    if ! ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 \
            TSAN_OPTIONS=halt_on_error=1:second_deadlock_stack=1 "build/inst-test/inst_test-$1"; then
        echo "FAIL  $1"; fail=1
    fi
}
for v in ${1:-plain asan-ubsan}; do
    case $v in
        plain) run plain "" ;;
        asan-ubsan) run asan-ubsan "-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=undefined" ;;
        tsan) run tsan "-fsanitize=thread" ;;
    esac
done
if [ $fail -ne 0 ]; then echo "inst_test: FAILED"; exit 1; fi
echo "inst_test: ${1:-plain, ASan + UBSan}: ALL INSTRUMENT TESTS PASSED"
