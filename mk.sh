#!/bin/sh
[ -f "$(dirname "$0")/local.env" ] && . "$(dirname "$0")/local.env"     # untracked: VITASDK, SHINOBI_ISO (see README)
# usage: mk.sh host|vita    compiles what changed in gen/ into build/<which>
cd "$(dirname "$0")"; W=$1
# VPK=build/shinobi-<name>.vpk: write the package there (build/shinobi.vpk newer than build/.installed gets reinstalled by a timing run in progress)
# RELEASE=1 ./mk.sh vita: test tools (bot, tour, GOD, pad scripts, PADREC, SYSFLAGS, TELE) compiled out of host.c (#ifndef RELEASE)
# vita = LTO build (objects in build/vitalto; a little faster). NOLTO=1: plain -O2 in build/vita (faster rebuilds for tests)
[ "$W" = vita ] && [ -z "$NOLTO" ] && { W=vitalto; XF="-flto=12 $XF"; }
mkdir -p build/$W
if [ $W != host ]; then CC="${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-gcc -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard -mthumb -O2 $XF"; [ $W = vitaprof ] && CC="$CC -DPROF"; [ -n "$RELEASE" ] && CC="$CC -DRELEASE"; else CC="/usr/bin/gcc -rdynamic -g1 ${OPT:--O1}"; fi
F="-std=gnu11 -fno-strict-aliasing -fwrapv -fno-math-errno -ffp-contract=off -w -Iruntime -Igen"
for f in gen/*.c; do o=build/$W/$(basename $f .c).o; [ $o -nt $f ] && [ $o -nt runtime/cpu.h ] || echo $f; done | xargs -P 12 -I{} sh -c "$CC $F -c {} -o build/$W/\$(basename {} .c).o || echo FAIL {}"
VR=host/vurec.c; [ $W != host ] && VR=host/vurec_neon.c
[ build/$W/vurec.o -nt $VR ] && [ build/$W/vurec.o -nt host/vu.h ] && [ -z "$VRF" ] || $CC $F $VRF -c $VR -o build/$W/vurec.o || echo FAIL vurec
# the movie decoder at -O3 (host/plm.c)
[ build/$W/plm.o -nt host/plm.c ] || $CC -O3 -std=gnu11 -w -c host/plm.c -o build/$W/plm.o || echo FAIL plm
# Vita: the same VU1 code again for the second VIF1/VU1 instance (host/vu1_b.h), with its own globals
RB="-Dv1=v1_b -Dvm=vm_b -Dvtop=vtop_b -Dvitop=vitop_b -Dvu_curmac=vu_curmac_b -Dxgkick=xgkick_b -Dtr_put=tr_put_b -Dvr_fallback=vr_fallback_b -Dvr_tab=vr_tab_b -Dvr_ntab=vr_ntab_b -Dg_cur2=g_cur4 -Dw_hook=w_hook_b -Ds_hook=s_hook_b"
[ $W = host ] || { [ build/$W/vurec_b.o -nt $VR ] && [ build/$W/vurec_b.o -nt host/vu.h ] && [ -z "$VRF" ] || $CC $F $VRF $RB -c $VR -o build/$W/vurec_b.o || echo FAIL vurec_b; }
[ $W != host ] || $CC $F host/host.c build/$W/*.o -o build/shinobi-host -lm
if [ $W != host ]; then B=${VITASDK:-$HOME/vitasdk}/bin; set -e
  $CC $F -Wl,-q host/host.c build/$W/*.o $PAD -o build/shinobi.elf -Ithird_party/ffmpeg/include -Lthird_party/ffmpeg/lib -lavcodec -lavutil -lpthread -lvitaGL -lvitashark -lSceShaccCgExt -lmathneon -ltaihen_stub -lSceShaccCg_stub -lkubridge_stub -lSceKernelDmacMgr_stub -lSceGxm_stub -lSceDisplay_stub -lSceAppMgr_stub -lSceCommonDialog_stub -lSceCtrl_stub -lSceTouch_stub -lSceAudio_stub -lSceIme_stub -lSceAppUtil_stub -lSceFiber_stub -lSceSysmodule_stub -lScePower_stub -lstdc++ -lm -lc
  # vita-elf-create puts ~3.3-3.7 KB after the text segment: if the data segment starts less than a page after it, pad the text and link again
  G=$(${VITASDK:-$HOME/vitasdk}/bin/arm-vita-eabi-readelf -lW build/shinobi.elf | awk '$1=="LOAD"{print $3, $5}' | python3 -c 'import sys; (a,n),(b,_)=[[int(x,16) for x in l.split()] for l in sys.stdin]; print(b-(a+n))')
  if [ "$G" -lt 4096 ]; then echo "const char vita_pad[$((G + 256))] __attribute__((used)) = {1};" > build/$W/pad.c; $CC -c build/$W/pad.c -o build/$W/pad.x; PAD=build/$W/pad.x
      $CC $F -Wl,-q host/host.c build/$W/*.o $PAD -o build/shinobi.elf -Ithird_party/ffmpeg/include -Lthird_party/ffmpeg/lib -lavcodec -lavutil -lpthread -lvitaGL -lvitashark -lSceShaccCgExt -lmathneon -ltaihen_stub -lSceShaccCg_stub -lkubridge_stub -lSceKernelDmacMgr_stub -lSceGxm_stub -lSceDisplay_stub -lSceAppMgr_stub -lSceCommonDialog_stub -lSceCtrl_stub -lSceTouch_stub -lSceAudio_stub -lSceIme_stub -lSceAppUtil_stub -lSceFiber_stub -lSceSysmodule_stub -lScePower_stub -lstdc++ -lm -lc; fi
  $B/vita-elf-create build/shinobi.elf build/shinobi.velf >/dev/null
  $B/vita-make-fself -s build/shinobi.velf build/eboot.bin
  $B/vita-mksfoex -s TITLE_ID=SHNB00001 -s APP_VER=00.01 "Shinobi" build/param.sfo
  Y=sce_sys; [ -d sce_sys_local ] && Y=sce_sys_local     # sce_sys_local: your own art (tools/art.py), personal builds only
  MAN=""; [ -d sce_sys_local/manual ] && for f in sce_sys_local/manual/*.png; do MAN="$MAN -a $f=sce_sys/manual/$(basename $f)"; done     # your own booklet scan (tools/manual.py), personal builds only
  $B/vita-pack-vpk -s build/param.sfo -b build/eboot.bin $MAN -a $Y/icon0.png=sce_sys/icon0.png -a $Y/livearea/contents/bg.png=sce_sys/livearea/contents/bg.png -a $Y/livearea/contents/startup.png=sce_sys/livearea/contents/startup.png -a sce_sys/livearea/contents/template.xml=sce_sys/livearea/contents/template.xml ${VPK:-build/shinobi.vpk} >/dev/null; ls -l ${VPK:-build/shinobi.vpk}; fi
