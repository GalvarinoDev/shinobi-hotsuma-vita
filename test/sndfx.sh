#!/bin/bash
[ -f "$(dirname "$0")/../local.env" ] && . "$(dirname "$0")/../local.env"
# SNDFX check (PC): renders lv2 a2 audio with integer mixing and with NOSNDFX (float) and prints the largest sample difference per second.
# Expected: 0 where only music plays (step exact for 48/24 kHz); up to ~700 while effects play (their pitch step rounded to 1/65536, a
# phase drift; with the float path's step rounded the same way the whole run differed by at most 3).
cd "$(dirname "$0")/.."; T=$(mktemp -d); P="$(cat build/PAD_stand.txt)"
for sw in fx nofx; do E=""; [ $sw = nofx ] && E="NOSNDFX=1"
  env $E BOT=1 GOD=2 SNDDET=1 STAGE="2 2 0" PAD="$P" FROM=2100 FRAMES=3000 NOGFX=1 SNDWAV=$T/$sw.wav timeout 300 ./build/shinobi-host "${SHINOBI_ISO:?set SHINOBI_ISO in local.env}" disc/SLUS_204.59 > /dev/null 2>&1; done
python3 - $T <<'PY'
import sys, array
d = sys.argv[1]; a = array.array('h', open(d + '/fx.wav', 'rb').read()[44:]); b = array.array('h', open(d + '/nofx.wav', 'rb').read()[44:])
W = 96000
for w in range(0, min(len(a), len(b)), W):
    if max(abs(x) for x in a[w:w + W]): print('sec %3d: max diff %4d' % (w // W, max(abs(a[i] - b[i]) for i in range(w, min(w + W, len(a))))))
PY
rm -r $T
