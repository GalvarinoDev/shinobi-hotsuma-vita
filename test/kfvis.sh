#!/bin/bash
# kfvis.sh <kfcv.bin>: see kfvis.c
set -e; T=$(mktemp -d); R=$(cd "$(dirname "$0")/.." && pwd); cp "$1" $T/kfcv.bin
python3 - "$R/host/kfcv.h" $T/kfvis_body.h <<'PY'
import sys; s=open(sys.argv[1]).read(); a=s.index('static int kfvis('); open(sys.argv[2],'w').write(s[a:s.index('#endif',a)])
PY
(cd $T && ${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -marm -O2 -fno-builtin -nostdlib -static -I$T "$R/test/kfvis.c" -o kfvis -lgcc && qemu-arm ./kfvis); rm -r $T
