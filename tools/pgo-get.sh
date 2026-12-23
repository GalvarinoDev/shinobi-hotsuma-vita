#!/bin/bash
# merge a counting build's branch counts into build/pgo (mk.sh PGEN / PGO): tools/pgo-get.sh <pgo.bin> ...   Run after each Vita run with
# the file it wrote (ux0:data/shinobi/pgo.bin, copied to the PC). Start over: remove build/pgo and build/vitapgen/*.gcda
cd "$(dirname "$0")/.."; . ./local.env 2>/dev/null; B=${VITASDK:-$HOME/vitasdk}/bin; mkdir -p build/pgo
for f in "$@"; do $B/arm-vita-eabi-gcov-tool merge-stream "$f" || exit 1; done      # adds to the .gcda files at the paths the build recorded
for g in build/vitapgen/*.gcda; do b=$(basename $g .gcda); cp $g build/pgo/$b.gcda; done; ls build/pgo | wc -l; ls build/pgo | head -80 | tr '\n' ' '
