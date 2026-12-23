#!/usr/bin/env python3
"""Sort a game-core profile (PROF build, prof.txt) into kinds of work. profcat.py [-v] <prof.txt> [ms a picture, default 16.7]"""
import re, sys
CATS = [  # first match wins
 ('idle', r'idle loop'),
 ('packets: model bodies (kfbody)', r'^_kfmDrawModelBody|^KfPacket|StorePointer$|^KfSendVuCode|^KfBuffer'),
 ('packets: HUD/2D/particles (Kfp)', r'^_?[Kk]fp'),
 ('packets: GS state, textures', r'^KfSetGs|^KfClear|SendGlobalParameter|StoreBuffer|^_setup\w*Mode\w*__11HyAttr|^_setupControl|^_setupZBuf|sendVram|loadVram|loadToVram|^xpsSet|^set_ctx|TextureGet|^KfGetFrameBufferInfo|^_setup__(9HyTexture|14_hyTextureUnit)|SBOverRun|^KfSetModelTexture'),
 ('draw list walk (HyEnv: sort, attributes)', r'5HyEnv|11_hyEnvEntry|HyParcel|hySystemBuffer|HyMatrixStack|^_Hy|^_?hyTexture|^_settingToEnv|HyPolygon2D|^Draw2DPoly'),
 ('model tree loop (view checks + node reads)', r'^KfmDrawModelTreeLoop'),
 ('copies / scratchpad DMA', r'^IzMemCopy|^sceDma|^memcpy'),
 ('matrices, skeleton, math', r'Matrix|^KfGetPosture|^KfGetMotion|^nj|^Kf|Sin$|^atan|^__ieee|Vector|^Spline|HyObject3D'),
 ('collision', r'[cC]ollision|^_?scol|^_?col[A-Z]|ColStack|^_CheckPxz|ColLink'),
]
v = '-v' in sys.argv; a = [x for x in sys.argv[1:] if x != '-v']; ms = float(a[1]) if len(a) > 1 else 16.7
s = {}; names = {}; tot = 0
for l in open(a[0]):
    p, n = l.split('%', 1); p = float(p); n = n.strip(); tot += p
    c = next((c for c, r in CATS if re.search(r, n)), 'other game code')
    s[c] = s.get(c, 0) + p; names.setdefault(c, []).append((p, n.split('__')[0] or n))
s['not listed (each under 0.1%)'] = max(0, 100 - tot)
for c, p in sorted(s.items(), key=lambda x: -x[1]):
    print(f'{p:5.1f}%  {p*ms/100:5.2f} ms  {c}')
    if v: print('        ' + ', '.join(f'{n} {q:g}' for q, n in names.get(c, [])[:14]))
