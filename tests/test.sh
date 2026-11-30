#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Every test (make test runs this after make): Move Remote's own on its branch (on the Mac: its simulator, mrctl,
# the page), then the rest in the build image (tests/in_image.sh), then the Move's page in headless Chromium
# (tests/page_e2e.mjs: the host in the image, the browser on the Mac; docs/move-page.png).
set -u
cd "$(dirname "$0")/.."
fail=0
echo "==== Move Remote (third_party/abletonmoveremote, branch $(git -C third_party/abletonmoveremote rev-parse --abbrev-ref HEAD 2>/dev/null || echo '?'))"
make -C third_party/abletonmoveremote test >build/moveremote-test.log 2>&1 && tail -1 build/moveremote-test.log \
    || { cat build/moveremote-test.log; fail=1; }
echo "==== the page's Update, natively (tests/update_test.sh: also the fixtures tests/update_e2e.sh uses)"
tests/update_test.sh >build/update-test.log 2>&1 && tail -1 build/update-test.log || { cat build/update-test.log; fail=1; }
echo "==== the looper, natively (tests/looper_test.sh: plain, ASan + UBSan, TSan; no allocation on the engine's thread)"
tests/looper_test.sh >build/looper-test.log 2>&1 && tail -1 build/looper-test.log || { cat build/looper-test.log; fail=1; }
echo "==== the instruments' module host under ThreadSanitizer, natively (tests/inst_tsan_mac.sh: our own test modules)"
tests/inst_tsan_mac.sh >build/inst-tsan.log 2>&1 && grep "checks," build/inst-tsan.log || { cat build/inst-tsan.log; fail=1; }
echo "==== in the image"
docker run --rm -v "$(pwd)":/w -w /w "${IMAGE:-rfm14move-build}" tests/in_image.sh || fail=1
echo "==== the page in headless Chromium (on the Mac; the host in the image)"
node tests/page_e2e.mjs || fail=1
echo
[ $fail = 0 ] && echo "ALL TESTS PASSED" || echo "TESTS FAILED"
exit $fail
