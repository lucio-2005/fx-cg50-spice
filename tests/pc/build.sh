#!/usr/bin/env bash
# Builds a test program for a 32-bit big-endian processor, like the
# calculator's: build.sh program.c output
# It needs gcc-powerpc-linux-gnu, and qemu-user to run the result.
set -euo pipefail
cd "$(dirname "$0")/../.."
cross=powerpc-linux-gnu-
out=build/pc
mkdir -p $out/core
flags="-O2 -w -std=gnu89 -U_FORTIFY_SOURCE -fno-strict-aliasing -fno-common -msdata=none -DJMP_SIZE=160
    -Dlinux -include src/shim.h -isystem src/compat -Isrc -Isrc/core/include
    -Isrc/core/dev -Isrc/core"
export cross out flags

compile() {
    o=$out/core/$(echo "$1" | tr / _).o
    [ "$o" -nt "$1" ] || ${cross}gcc $flags -I"$(dirname "$1")" -c "$1" -o "$o"
}
export -f compile
find src/core -mindepth 2 -name '*.c' -print0 | sort -z |
    xargs -0 -P "$(nproc)" -I{} bash -c 'compile {}'
${cross}gcc $flags -c src/conf_core.c -o $out/core/conf_core.o
${cross}ld -r $out/core/*.o -o $out/core.o
for f in front sync; do
    ${cross}gcc $flags -c src/$f.c -o $out/$f.o
done
${cross}gcc -O2 -w -c src/pool.c -o $out/pool.o
# Names have one less underscore than on SH, and .data.rel.ro is read-only here
sed 's/___/__/g; s/^    .data.rel.ro/    .data/' src/link.ld > $out/link.ld
${cross}ld -r -T $out/link.ld $out/front.o $out/sync.o $out/pool.o \
    $out/core.o -o $out/simulator.o
${cross}gcc -O2 -Wall -Wno-unused-parameter -std=gnu11 -static -I$out "$1" \
    $out/simulator.o -lm -o "$2"
