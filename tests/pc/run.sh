#!/usr/bin/env bash
# Tests spice.run()'s sync on a computer: tests/pc/run.sh
# On Ubuntu, it needs gcc-powerpc-linux-gnu, qemu-user-static and Python.
set -euo pipefail
cd "$(dirname "$0")/../.."
mkdir -p build/pc
python3 tests/pc/loop.py > build/pc/loop.h
tests/pc/build.sh tests/pc/sync.c build/pc/sync
qemu-ppc-static build/pc/sync
