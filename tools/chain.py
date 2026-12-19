"""Print what one frame's VIF1 draw list holds. Usage: chain.py chain.bin [full]   (made by: CHAIN=<frame> shinobi-host ...)"""
import sys, struct, collections
d = open(sys.argv[1], 'rb').read(); tag = struct.unpack('<I', d[:4])[0]; R = d[4:4 + 0x2000000]; SP = d[4 + 0x2000000:]
full = len(sys.argv) > 2
def mem(a, n):
    if a >> 31: a &= 0x3fff; return SP[a:a + n]
    a &= 0x1ffffff; return R[a:a + n]
# follow the DMA chain into one stream of VIF words
S = bytearray(); st = []; ids = collections.Counter(); refs = collections.Counter(); a = tag; n = 0
NAMES = ['refe', 'cnt', 'next', 'ref', 'refs', 'call', 'ret', 'end']
while n < 200000:
    n += 1; q = struct.unpack('<4I', mem(a, 16)); qwc = q[0] & 0xffff; i = q[0] >> 28 & 7; ad = q[1]; ids[NAMES[i]] += 1
    S += struct.pack('<2I', q[2], q[3])                 # (tag transfer: CHCR.TTE is on)
    if i in (0, 3, 4): S += mem(ad, qwc * 16); refs[ad] += 1; a += 16
    else: S += mem(a + 16, qwc * 16)
    if i == 0 or i == 7: break
    if i == 1: a += 16 + qwc * 16
    elif i == 2: a = ad
    elif i == 5: st.append(a + 16 + qwc * 16); a = ad
    elif i == 6:
        if not st: break
        a = st.pop()
print('tags', dict(ids), 'bytes', len(S), 'distinct refs', len(refs))
p = 0; C = collections.Counter(); ms = collections.Counter(); un = collections.Counter(); mpg = collections.Counter(); gs = collections.Counter(); prims = collections.Counter(); tex = collections.Counter(); log = []
GS = {0:'PRIM',1:'RGBAQ',2:'ST',3:'UV',4:'XYZF2',5:'XYZ2',6:'TEX0_1',7:'TEX0_2',8:'CLAMP_1',0xe:'AD',0xc:'XYZF3',0xd:'XYZ3',0x14:'TEX1_1',0x18:'XYOFFSET_1',0x42:'ALPHA_1',0x47:'TEST_1',0x4c:'FRAME_1',0x4e:'ZBUF_1',0x3f:'TEXFLUSH',0x50:'BITBLTBUF',0x51:'TRXPOS',0x52:'TRXREG',0x53:'TRXDIR',0x40:'SCISSOR_1',0x61:'FINISH',0x34:'MIPTBP1',0x36:'MIPTBP2',0x44:'DIMX',0x45:'DTHE',0x46:'COLCLAMP',0x49:'PABE',0x4a:'FBA'}
def gif(b, src):
    o = 0
    while o + 16 <= len(b):
        lo, hi = struct.unpack('<2Q', b[o:o + 16]); o += 16; nl = lo & 0x7fff; flg = lo >> 58 & 3; nr = lo >> 60 or 16
        if lo >> 46 & 1: prims[(src, 'tagprim', lo >> 47 & 0x7ff)] += 1
        if flg == 0:
            for k in range(nl):
                for r in range(nr):
                    reg = hi >> 4 * r & 15; v = b[o:o + 16]; o += 16
                    if len(v) < 16: return
                    if reg == 14:
                        x, y = struct.unpack('<2Q', v); gs[(src, GS.get(y & 255, hex(y & 255)))] += 1
                        if y & 255 in (6, 7): tex[x] += 1
                        log.append(f'    {src} {GS.get(y & 255, hex(y & 255))} = {x:x}')
                    else: gs[(src, 'packed ' + GS.get(reg, hex(reg)))] += 1
        elif flg == 1: gs[(src, 'reglist')] += nl; o += ((nl * nr + 1) // 2) * 16
        else: gs[(src, 'image qw')] += nl; o += nl * 16
while p + 4 <= len(S):
    w, = struct.unpack('<I', S[p:p + 4]); p += 4; cmd = w >> 24 & 0x7f; num = w >> 16 & 255; imm = w & 0xffff
    if cmd == 0: continue
    if cmd in (0x14, 0x15, 0x17): ms[(hex(cmd), imm if cmd != 0x17 else -1)] += 1; log.append(f'MSCAL {imm:x}' if cmd != 0x17 else 'MSCNT')
    elif cmd == 0x20: p += 4; C['STMASK'] += 1
    elif cmd in (0x30, 0x31): p += 16; C['STROW/COL'] += 1
    elif cmd == 0x4a: n8 = (num or 256) * 8; mpg[(imm, num or 256)] += 1; log.append(f'MPG at {imm:x}, {num or 256}'); p += n8
    elif cmd in (0x50, 0x51): n16 = (imm or 65536) * 16; log.append(f'DIRECT {imm} qw'); gif(bytes(S[p:p + n16]), 'direct'); p += n16
    elif cmd & 0x60 == 0x60:
        vn, vl = cmd >> 2 & 3, cmd & 3; f = f'V{vn + 1}-{[32, 16, 8, 5][vl]}'; by = ((vn + 1) * [32, 16, 8, 4][vl] // 8) if vl != 3 else 2; n_ = num or 256
        un[(f, 'mask' if cmd & 16 else '', 'top' if imm >> 15 else '')] += n_; log.append(f'UNPACK {f} {n_} to {imm & 0x3ff:x}{"+TOP" if imm >> 15 else ""}'); p += (by * n_ + 3) // 4 * 4
    else:
        C[{1: 'STCYCL', 2: 'OFFSET', 3: 'BASE', 4: 'ITOP', 5: 'STMOD', 6: 'MSKPATH3', 7: 'MARK', 0x10: 'FLUSHE', 0x11: 'FLUSH', 0x13: 'FLUSHA'}.get(cmd, f'?{cmd:x}')] += 1
        if cmd not in (1, 2, 3, 4, 5, 6, 7, 0x10, 0x11, 0x13): print('bad code', hex(w), 'at', p); break
for n, x in (('codes', C), ('program starts', ms), ('program uploads', mpg), ('unpacks', un), ('GS', gs), ('prims', prims)): print(n, x.most_common(30))
print(len(tex), 'distinct TEX0 in direct')
if full: print('\n'.join(log))
