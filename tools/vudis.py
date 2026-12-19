"""VU1 microcode disassembler.  python3 -I vudis.py prog.bin [from [to]]  (prog.bin: 16 KB of micro memory, as gs.c dumps it)"""
import sys, struct
d = open(sys.argv[1], 'rb').read(); d = d[4:4 + 16384] if len(d) == 20484 else d      # vu/vuimg_*.bin: extent word, code, entry marks
A = int(sys.argv[2], 16) if len(sys.argv) > 2 else 0; B = int(sys.argv[3], 16) if len(sys.argv) > 3 else len(d) // 8
X = 'xyzw'
def dest(m): return '.' + ''.join(X[i] for i in range(4) if m >> (3 - i) & 1)
def upper(u):
    op, fd, fs, ft, de = u & 63, u >> 6 & 31, u >> 11 & 31, u >> 16 & 31, u >> 21 & 15; D = dest(de)
    fl = ('[I]' if u >> 31 else '') + ('[E]' if u >> 30 & 1 else '') + ('[M]' if u >> 29 & 1 else '') + ('[D]' if u >> 28 & 1 else '') + ('[T]' if u >> 27 & 1 else '')
    if op < 60:
        if op < 0x1c: n = ['add', 'sub', 'madd', 'msub', 'max', 'mini', 'mul'][op >> 2] + X[op & 3]; return f'{n}{D} vf{fd}, vf{fs}, vf{ft}{X[op & 3]}' + fl
        n = {0x1c: 'mulq', 0x1d: 'maxi', 0x1e: 'muli', 0x1f: 'minii', 0x20: 'addq', 0x21: 'maddq', 0x22: 'addi', 0x23: 'maddi', 0x24: 'subq', 0x25: 'msubq', 0x26: 'subi', 0x27: 'msubi',
             0x28: 'add', 0x29: 'madd', 0x2a: 'mul', 0x2b: 'max', 0x2c: 'sub', 0x2d: 'msub', 0x2e: 'opmsub', 0x2f: 'mini'}.get(op, f'?u{op:x}')
        return f'{n}{D} vf{fd}, vf{fs}' + (f', vf{ft}' if op >= 0x28 else '') + fl
    k = fd << 2 | op & 3
    if k < 0x10: return ['adda', 'suba', 'madda', 'msuba'][k >> 2] + X[k & 3] + f'{D} ACC, vf{fs}, vf{ft}{X[k & 3]}' + fl
    if k < 0x18: return ['itof0', 'itof4', 'itof12', 'itof15', 'ftoi0', 'ftoi4', 'ftoi12', 'ftoi15'][k - 0x10] + f'{D} vf{ft}, vf{fs}' + fl
    if k < 0x1c: return 'mula' + X[k & 3] + f'{D} ACC, vf{fs}, vf{ft}{X[k & 3]}' + fl
    n = {0x1c: 'mulaq', 0x1d: 'abs', 0x1e: 'mulai', 0x1f: 'clip', 0x20: 'addaq', 0x21: 'maddaq', 0x22: 'addai', 0x23: 'maddai', 0x24: 'subaq', 0x25: 'msubaq', 0x26: 'subai', 0x27: 'msubai',
         0x28: 'adda', 0x29: 'madda', 0x2a: 'mula', 0x2c: 'suba', 0x2d: 'msuba', 0x2e: 'opmula', 0x2f: 'nop'}.get(k, f'?us{k:x}')
    if n == 'nop': return 'nop' + fl
    if n == 'abs': return f'abs{D} vf{ft}, vf{fs}' + fl
    if n == 'clip': return f'clipw.xyz vf{fs}, vf{ft}w' + fl
    return f'{n}{D} ACC, vf{fs}' + (f', vf{ft}' if k >= 0x28 else '') + fl
def lower(l, pc):
    q, de, it, is_, i11 = l >> 25, l >> 21 & 15, l >> 16 & 31, l >> 11 & 31, (l & 0x7ff) - ((l & 0x400) << 1); D = dest(de)
    i15 = l & 0x7ff | (l >> 10 & 0x7800); t = pc + 1 + i11
    if l == 0x8000033c: return ''
    S = {0: f'lq{D} vf{it}, {i11}(vi{is_})', 1: f'sq{D} vf{is_}, {i11}(vi{it})', 4: f'ilw{D} vi{it}, {i11}(vi{is_})', 5: f'isw{D} vi{it}, {i11}(vi{is_})', 8: f'iaddiu vi{it}, vi{is_}, {i15:#x}', 9: f'isubiu vi{it}, vi{is_}, {i15:#x}',
         0x10: f'fceq vi1, {l & 0xffffff:#x}', 0x11: f'fcset {l & 0xffffff:#x}', 0x12: f'fcand vi1, {l & 0xffffff:#x}', 0x13: f'fcor vi1, {l & 0xffffff:#x}',
         0x14: f'fseq vi{it}', 0x15: 'fsset', 0x16: f'fsand vi{it}, {l & 0x7ff | l >> 10 & 0x800:#x}', 0x17: f'fsor vi{it}', 0x18: f'fmeq vi{it}, vi{is_}', 0x1a: f'fmand vi{it}, vi{is_}', 0x1b: f'fmor vi{it}, vi{is_}', 0x1c: f'fcget vi{it}',
         0x20: f'b {t:x}', 0x21: f'bal vi{it}, {t:x}', 0x24: f'jr vi{is_}', 0x25: f'jalr vi{it}, vi{is_}', 0x28: f'ibeq vi{it}, vi{is_}, {t:x}', 0x29: f'ibne vi{it}, vi{is_}, {t:x}',
         0x2c: f'ibltz vi{is_}, {t:x}', 0x2d: f'ibgtz vi{is_}, {t:x}', 0x2e: f'iblez vi{is_}, {t:x}', 0x2f: f'ibgez vi{is_}, {t:x}'}
    if q in S: return S[q]
    if q != 0x40: return f'?l{q:x}'
    f6, id_ = l & 63, l >> 6 & 31
    if f6 < 60: return {0x30: f'iadd vi{id_}, vi{is_}, vi{it}', 0x31: f'isub vi{id_}, vi{is_}, vi{it}', 0x32: f'iaddi vi{it}, vi{is_}, {(id_ ^ 16) - 16}', 0x34: f'iand vi{id_}, vi{is_}, vi{it}', 0x35: f'ior vi{id_}, vi{is_}, vi{it}'}.get(f6, f'?lo{f6:x}')
    k = id_ << 2 | l & 3; fsf, ftf = X[l >> 21 & 3], X[l >> 23 & 3]
    return {0x30: f'move{D} vf{it}, vf{is_}', 0x31: f'mr32{D} vf{it}, vf{is_}', 0x34: f'lqi{D} vf{it}, (vi{is_}++)', 0x35: f'sqi{D} vf{is_}, (vi{it}++)', 0x36: f'lqd{D} vf{it}, (--vi{is_})', 0x37: f'sqd{D} vf{is_}, (--vi{it})',
            0x38: f'div Q, vf{is_}{fsf}, vf{it}{ftf}', 0x39: f'sqrt Q, vf{it}{ftf}', 0x3a: f'rsqrt Q, vf{is_}{fsf}, vf{it}{ftf}', 0x3b: 'waitq', 0x3c: f'mtir vi{it}, vf{is_}{fsf}', 0x3d: f'mfir{D} vf{it}, vi{is_}',
            0x3e: f'ilwr{D} vi{it}, (vi{is_})', 0x3f: f'iswr{D} vi{it}, (vi{is_})', 0x40: f'rnext{D} vf{it}, R', 0x41: f'rget{D} vf{it}, R', 0x42: f'rinit R, vf{is_}{fsf}', 0x43: f'rxor R, vf{is_}{fsf}',
            0x64: f'mfp{D} vf{it}, P', 0x68: f'xtop vi{it}', 0x69: f'xitop vi{it}', 0x6c: f'xgkick vi{is_}', 0x70: f'esadd P, vf{is_}', 0x71: f'ersadd P, vf{is_}', 0x72: f'eleng P, vf{is_}', 0x73: f'erleng P, vf{is_}',
            0x74: f'eatanxy P, vf{is_}', 0x75: f'eatanxz P, vf{is_}', 0x76: f'esum P, vf{is_}', 0x78: f'esqrt P, vf{is_}{fsf}', 0x79: f'ersqrt P, vf{is_}{fsf}', 0x7a: f'ercpr P, vf{is_}{fsf}', 0x7b: 'waitp',
            0x7c: f'esin P, vf{is_}{fsf}', 0x7d: f'eatan P, vf{is_}{fsf}', 0x7e: f'eexp P, vf{is_}{fsf}'}.get(k, f'?ls{k:x}')
for pc in range(A, B):
    lo, up = struct.unpack_from('<2I', d, pc * 8)
    print(f'{pc:4x}: {upper(up):34s} ' + (f'loi {struct.unpack("<f", struct.pack("<I", lo))[0]:g} ({lo:08x})' if up >> 31 else lower(lo, pc)))
