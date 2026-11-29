#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Runs ON the Move: the checksum of every real file a QA run must leave alone, to stdout (README here: once before the
# copies are made, once at the end; the two must be the same). Read-only.
cd /data/UserData || exit 1
find RemoteFM1 UserLibrary schwung/modules schwung/config -type f 2>/dev/null | sort | while IFS= read -r f; do
    md5sum "$f" 2>/dev/null || echo "unreadable  $f"
done
find RemoteFM1 UserLibrary schwung/modules schwung/config -type l 2>/dev/null | sort | while IFS= read -r f; do
    echo "link  $f -> $(readlink "$f")"
done
