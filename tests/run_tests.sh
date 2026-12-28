#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# The checks, in fm1-base's simulator: the panel, the sound, 24 voices at once, every screen
set -e
cd "$(dirname "$0")/.."
./build.sh --host
mkdir -p app/build/out
for t in basic arp dreams stress demo screens; do
    echo "== $t"
    app/build/host/*_host "app/tests/$t.txt" app/build/out
done
