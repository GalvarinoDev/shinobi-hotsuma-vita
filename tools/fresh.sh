#!/bin/bash
# From a fresh checkout to a PC build, and with "vita" the Vita package, all from your own disc (nothing made here may be shared):
#   tools/fresh.sh [vita]      needs disc/SLUS_204.59, local.env (VITASDK, SHINOBI_ISO), third_party/ffmpeg (tools/ffmpeg.sh), python3, gcc
# 1. gen/: the game code as C (tools/recomp.py); host/kftrs.h from it.
# 2. the VU1 microcode: the PC build runs every area's start and the menus with the interpreter (no VU code yet), VUDUMP=1 writes the code
#    images it meets, tools/vumerge.py collects them in vu/, tools/vurec.py turns them into C (host/vurec.c, host/vurec_neon.c) and
#    tools/mkvugen.py makes host/kco_gen.h and host/kpk_gen.h from that.
#    (VUMODE=0: always the interpreter, only it notes the entry points). Every 10th frame is drawn (the interpreter is slow). Microcode never met there runs in the interpreter (slower, same picture). REDUMP=1: dump again. J: runs at a time (default 4).
# 3. ./mk.sh host; with "vita": RELEASE=1 ./mk.sh vita -> build/shinobi.vpk
set -e; cd "$(dirname "$0")/.."; R=$PWD; J=${J:-4}
[ -f local.env ] && . ./local.env; [ -n "$SHINOBI_ISO" ] && [ -f disc/SLUS_204.59 ] || { echo "needs disc/SLUS_204.59 and SHINOBI_ISO in local.env (README)"; exit 1; }
say() { echo "== $* ($(date +%H:%M:%S))"; }
if [ ! -f gen/table.c ]; then say "recompiling the game code into gen/"; mkdir -p gen; python3 -I tools/recomp.py disc/SLUS_204.59 gen | tail -1; fi
python3 -I tools/mkkftrs.py > host/kftrs.h
[ -f host/vurec.c ] || { python3 -I tools/vurec.py host/vurec.c; python3 -I tools/vurec.py host/vurec_neon.c --neon; }      # no images: everything interpreted
python3 -I tools/mkvugen.py
say "PC build"; ./mk.sh host 2>&1 | grep -E "error|FAIL|undefined" && exit 1; [ -f build/shinobi-host ]
if [ -n "$REDUMP" ] || ! ls vu/vuimg_*.bin >/dev/null 2>&1; then say "VU microcode: every area's start and the menus, $J at a time"
  D=build/vudump; mkdir -p $D vu
  PAD=$(for i in $(seq 100 80 2260); do printf '%d:8,%d:4000,' $i $((i + 40)); done; for i in $(seq 2400 80 4000); do printf '%d:8000,%d:4000,' $i $((i + 40)); done); export PAD=${PAD%,}      # START and X through the menus (the level starts at ~2230), then attack and jump
  dump() { d=$D/$1; mkdir -p $d; rm -f $d/vuimg_*.bin; ( cd $d; [ "$1" != menu ] && export STAGE="${1:0:1} ${1:1:1} 0"; env GOD=2 SNDDET=1 FTZ=1 NOMOVIE=1 VUMODE=0 VUDUMP=1 BOT=1 EVERY=10 DRAWFROM=$2 SHOT=$3 FRAMES=$(($3 + 5)) \
    timeout 900 "$R/build/shinobi-host" "$SHINOBI_ISO" "$R/disc/SLUS_204.59" > log.txt 2>&1 || true ); echo "  $1: $(ls $d/vuimg_*.bin 2>/dev/null | wc -l) images"; }
  export -f dump; export D R SHINOBI_ISO
  { echo "menu 1 2200"; for x in 10 11 12 13 20 21 22 23 30 31 32 33 40 41 42 43 50 51 53 60 61 63 70 71 73 80 82 83; do echo "$x 2150 3000"; done; } | xargs -P $J -L1 bash -c 'dump "$@"' _
  python3 -I tools/vumerge.py vu $(ls $D/*/vuimg_*.bin)
fi
say "VU code"; python3 -I tools/vurec.py host/vurec.c vu/vuimg_*.bin; python3 -I tools/vurec.py host/vurec_neon.c --neon vu/vuimg_*.bin; python3 -I tools/mkvugen.py
say "PC build with VU code"; ./mk.sh host 2>&1 | grep -E "error|FAIL|undefined" && exit 1
if [ "$1" = vita ]; then say "Vita package"; RELEASE=1 ./mk.sh vita; fi; say done
