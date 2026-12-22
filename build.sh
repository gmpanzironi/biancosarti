#!/bin/sh
# SPDX-License-Identifier: MPL-2.0
# Builds the firmware with fm1-base, fetched into base/ at the commit in base.lock. Arguments go to its tools/build.py:
#   ./build.sh                 app/build/biancosarti.fwsc (needs JIELI_TOOLCHAIN and AC79_SDK: see fm1-base's README)
#   ./build.sh --release X.Y   a release package
#   ./build.sh --host          the simulator, for tests/run_tests.sh
#   ./build.sh --web           app/build/emu/app.wasm, which web/ plays (needs Emscripten)
set -e
cd "$(dirname "$0")"
want=$(cat base.lock)
if [ ! -d base/.git ]; then
    git init -q base
    git -C base remote add origin https://github.com/charlesvestal/fm1-base
fi
if [ "$(git -C base rev-parse -q --verify HEAD || true)" != "$want" ]; then
    git -C base fetch -q --depth 1 origin "$want"
    git -C base checkout -q FETCH_HEAD
fi
git -C base submodule update -q --init --recursive
exec "${PYTHON:-python3}" base/tools/build.py app "$@"
