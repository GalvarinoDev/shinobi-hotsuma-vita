"""World-program objects in one frame's VIF1 chain: tag kinds (ref = model data in RAM, cnt = built this frame) with their VIF commands,
headers decoded (flags, mode). Usage: wobj.py chain.bin [image hex, default 0a84753a] [max objects]   (CHAIN=<frame> shinobi-host ...)"""
import sys, struct, glob
d = open(sys.argv[1], 'rb').read(); tag0 = struct.unpack('<I', d[:4])[0]; R = d[4:4 + 0x2000000]; SP = d[4 + 0x2000000:]
want = sys.argv[2] if len(sys.argv) > 2 else '0a84753a'; MAXO = int(sys.argv[3]) if len(sys.argv) > 3 else 6
IMG = {f[-12:-4]: open(f, 'rb').read()[4:4 + 0x4000] for f in glob.glob('vu/vuimg_*.bin')}
def mem(a, n):
    if a >> 31: a &= 0x3fff; return SP[a:a + n]
    a &= 0x1ffffff; return R[a:a + n]
code = bytearray(0x4000)
def which():
    for h, c in IMG.items():
        if c[:0x200] == bytes(code[:0x200]) and c[0x2000:0x2200] == bytes(code[0x2000:0x2200]): return h
    return '?'
NAMES = ['refe', 'cnt', 'next', 'ref', 'refs', 'call', 'ret', 'end']
a = tag0; st = []; n = 0; cur = '?'; nobj = 0; cl = wl = 1; out = []
def vif(b, kind, addr):
    global cur, cl, wl, nobj
    p = 0
    while p + 4 <= len(b):
        w, = struct.unpack('<I', b[p:p + 4]); p += 4; cmd = w >> 24 & 0x7f; num = w >> 16 & 255; imm = w & 0xffff
        if cmd == 0: continue
        if cmd == 1: cl, wl = imm & 255, imm >> 8; continue
        if cmd == 0x4a:
            n8 = (num or 256) * 8; code[imm * 8:imm * 8 + n8] = b[p:p + n8][:0x4000 - imm * 8]; p += n8; cur = which(); continue
        if cmd in (0x14, 0x15, 0x17):
            if cur == want: out.append(f'      {"MSCNT" if cmd == 0x17 else "MSCAL %x" % imm}')
            if cmd == 0x14 and imm == 0 and cur == want: nobj += 1
            continue
        if cmd == 0x20: p += 4; continue
        if cmd in (0x30, 0x31): p += 16; continue
        if cmd in (0x50, 0x51): n16 = (imm or 65536) * 16; (cur == want) and out.append(f'      DIRECT {imm}'); p += n16; continue
        if cmd & 0x60 == 0x60:
            vn, vl = cmd >> 2 & 3, cmd & 3; by = ((vn + 1) * [32, 16, 8, 4][vl] // 8) if vl != 3 else 2; n_ = num or 256; data = b[p:p + (by * n_ + 3) // 4 * 4]
            if cur == want:
                s = f'      UNPACK V{vn+1}-{[32,16,8,5][vl]} {n_} to {imm & 0x3ff:x}{"+TOP" if imm >> 15 else ""} cl{cl} wl{wl}'
                if vn == 3 and vl == 0 and (imm & 0x3ff) == 0 and imm >> 15:     # a batch header at TOP: vf16, vf17
                    q = struct.unpack('<8I', (data + bytes(32))[:32]); f = q[3] & 0xffff
                    s += f'   HDR vf16 {q[0]:08x} {q[1]:08x} {q[2]:08x} {q[3]:08x} vf17 {q[4]:08x} {q[5]:08x} {q[6]:08x} {q[7]:08x}  mode {f & 15} flags {f & 0xfff0:04x}'
                out.append(s)
            p += (by * n_ + 3) // 4 * 4; continue
    return
while n < 300000 and nobj <= MAXO:
    n += 1; q = struct.unpack('<4I', mem(a, 16)); qwc = q[0] & 0xffff; i = q[0] >> 28 & 7; ad = q[1]
    b = struct.pack('<2I', q[2], q[3]) + (mem(ad, qwc * 16) if i in (0, 3, 4) else mem(a + 16, qwc * 16))
    l0 = len(out); vif(b, NAMES[i], ad)
    if len(out) > l0: out.insert(l0, f'  TAG {NAMES[i]} {qwc} qw' + (f' from {ad:x} (model data)' if i in (0, 3, 4) else ' (built this frame)'))
    if i in (0, 3, 4): a += 16
    elif i == 1: a += 16 + qwc * 16
    elif i == 2: a = ad
    elif i == 5: st.append(a + 16 + qwc * 16); a = ad
    elif i == 6:
        if not st: break
        a = st.pop()
    if i in (0, 7): break
print('\n'.join(out))
