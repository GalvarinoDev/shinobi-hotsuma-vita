"""VU1 microcode -> C, one function per code image (as gs.c's VUDUMP=1 writes them).
usage: python3 -I vurec.py out.c vuimg_*.bin
Follows host/gs.c's interpreter rule for rule. Its timing model (4-cycle FMAC latency per field, flags 4 cycles late,
Q 7/13 cycles late) is worked out per basic block at generation time, so the C only has to know WHICH earlier
result a flag or Q read sees. Blocks start with nothing pending (a guess at block boundaries; the PC COMPARE mode checks it)."""
import sys, struct, re

def u32(x): return x & 0xffffffff

# entries a C version of an image hands back to (host/kpk.h: the clipper and the state sub-commands of 1e56d13e, the same sub-commands of 3f99ea14)
EXTRA = {0x1e56d13e: (0x20e, 0xf4, 0xfc, 0x119, 0x11e, 0x12a, 0x13f), 0x3f99ea14: (0x9d, 0xa5, 0xbd, 0xc2, 0xce, 0xe3)}

class Img:
    def __init__(s, fn):
        d = open(fn, 'rb').read()
        s.n = struct.unpack('<I', d[:4])[0]
        s.code = struct.unpack('<4096I', d[4:4 + 16384])
        s.ent = [i for i in range(0x800) if d[4 + 16384 + i]]
        s.jr = [i for i in range(0x800) if d[4 + 16384 + 0x800 + i]]
        s.h = int(fn.split('_')[-1].split('.')[0], 16)
    def lo(s, pc): return s.code[(pc & 0x7ff) * 2]
    def up(s, pc): return s.code[(pc & 0x7ff) * 2 + 1]

def sx11(lo): v = lo & 0x7ff; return v - 0x800 if v & 0x400 else v
def i15(lo): return lo & 0x7ff | (lo >> 10 & 0x7800)
def fields(m): return [i for i in range(4) if m >> (3 - i) & 1]

def branch_info(lo, useI):
    """(kind, target/None): kind in None, 'b' (static, maybe conditional), 'jr' (register)."""
    if useI: return None
    q = lo >> 25
    if q in (0x20, 0x21, 0x28, 0x29, 0x2c, 0x2d, 0x2e, 0x2f): return 'b'
    if q in (0x24, 0x25): return 'jr'
    return None

def upper_reads(up):
    """(fs, fs mask, ft, ft mask) the stall check waits for, as gs.c's NEED lines."""
    ft, fs, fd, de, op = up >> 16 & 31, up >> 11 & 31, up >> 6 & 31, up >> 21 & 15, up & 63
    k = (fd << 2 | op & 3) if op >= 60 else -1; fm = tm = 0
    if op < 60:
        fm = de; tm = (8 >> (op & 3)) if op < 0x1c else ((14 if op == 0x2e else de) if op >= 0x28 else 0)
        if op == 0x2e: fm = 14
    elif k < 0x10 or 0x18 <= k < 0x1c: fm = de; tm = 8 >> (k & 3)
    elif k < 0x18 or k == 0x1d: fm = de
    elif k == 0x1f: fm = 14; tm = 1
    elif k == 0x2e: fm = tm = 14
    elif k >= 0x28 and k != 0x2f: fm = tm = de
    elif k != 0x2f: fm = de
    return fs, fm, ft, tm

def lower_reads(lo):
    """list of (reg, mask), and whether it waits for Q."""
    q, lde, ls, lt = lo >> 25, lo >> 21 & 15, lo >> 11 & 31, lo >> 16 & 31; r = []; wq = False
    fsf, ftf = 8 >> (lo >> 21 & 3), 8 >> (lo >> 23 & 3)
    if q == 1: r.append((ls, lde))
    if q == 0x40 and (lo & 63) >= 60:
        k = (lo >> 6 & 31) << 2 | lo & 3
        if k in (0x30, 0x35, 0x37): r.append((ls, lde))
        elif k == 0x31: r.append((ls, (lde << 3 | lde >> 1) & 15))
        elif k in (0x38, 0x3a): r += [(ls, fsf), (lt, ftf)]
        elif k == 0x39: r.append((lt, ftf))
        elif k in (0x3c, 0x42, 0x43, 0x78, 0x79, 0x7a, 0x7c, 0x7d, 0x7e): r.append((ls, fsf))
        elif k in (0x70, 0x71, 0x72, 0x73): r.append((ls, 14))
        elif k == 0x74: r.append((ls, 12))
        elif k == 0x75: r.append((ls, 10))
        elif k == 0x76: r.append((ls, 15))
        wq = k in (0x38, 0x39, 0x3a, 0x3b)
    return r, wq

X = 'xyzw'
NEON = False
def F(r, i): return f'vgetq_lane_f32(V_{r}, {i})' if NEON else f'R({r},{i})'
def ldv(ptr, lde):
    if NEON: return f'lv = vld1q_f32({ptr});'
    return f'{{ float *m = {ptr}; ' + ' '.join(f'l{i} = m[{i}];' for i in fields(lde)) + ' }'
def stv(ptr, r, lde):
    if NEON: return f'vst1q_f32({ptr}, V_{r});' if lde == 15 else f'{{ float *m = {ptr}; ' + ' '.join(f'vst1q_lane_f32(m + {i}, V_{r}, {i});' for i in fields(lde)) + ' }'
    return f'{{ float *m = {ptr}; ' + ' '.join(f'm[{i}] = {F(r, i)};' for i in fields(lde)) + ' }'
def lvec(vexpr, lane, lde):
    """a lower result: vexpr (NEON) or lane(i) per field"""
    return f'lv = {vexpr};' if NEON else ' '.join(f'l{i} = {lane(i)};' for i in fields(lde))

def upper_neon(up, lo, useI, qname='q'):
    """upper(), as NEON: computes the vector uv"""
    ft, fs, fd, de, op = up >> 16 & 31, up >> 11 & 31, up >> 6 & 31, up >> 21 & 15, up & 63
    spec = op >= 60; k6 = (fd << 2 | op & 3) if spec else op
    Iv = f'U2F({lo:#x}u)' if useI else 'vI'
    R = dict(code=[], wreg=-1, wacc=False, mask=de, setf=False, clip=False, readsQ=False)
    S = f'V_{fs}'; kind = None; T = None
    bc = lambda: f'vdupq_n_f32(vgetq_lane_f32(V_{ft}, {op & 3}))'
    if k6 < 0x10: kind = ['ADD', 'SUB', 'MADD', 'MSUB'][k6 >> 2]; T = bc()
    elif not spec and k6 < 0x18: kind = 'MAX' if k6 < 0x14 else 'MIN'; T = bc()
    elif 0x18 <= k6 < 0x1c: kind = 'MUL'; T = bc()
    elif spec and 0x10 <= k6 < 0x18:
        sc = [1, 16, 4096, 32768][k6 & 3]
        if k6 < 0x14: R['code'].append(f'uv = vcvtq_f32_s32(vreinterpretq_s32_f32({S}));' if sc == 1 else f'uv = vmulq_n_f32(vcvtq_f32_s32(vreinterpretq_s32_f32({S})), {1.0 / sc!r}f);')
        else: R['code'].append(f'uv = vreinterpretq_f32_s32(vcvtq_s32_f32({S}));' if sc == 1 else f'uv = vreinterpretq_f32_s32(vcvtq_s32_f32(vmulq_n_f32({S}, {sc}.0f)));')
        R['wreg'] = ft; return R
    elif spec and k6 == 0x1d: R['code'].append(f'uv = vabsq_f32({S});'); R['wreg'] = ft; return R
    elif spec and k6 == 0x1f: R['code'].append(f'clipn = CLIPNV({S}, vgetq_lane_f32(V_{ft}, 3));'); R['clip'] = True; return R
    elif k6 == 0x2e:
        m = [f'{F(fs, (i + 1) % 3)} * {F(ft, (i + 2) % 3)}' for i in range(3)]
        R['code'].append('uv = (float32x4_t){' + ', '.join(m[i] if spec else f'vgetq_lane_f32(V_A, {i}) - {m[i]}' for i in range(3)) + ', 0};')
        R['mask'] = 14; R['setf'] = True
        if spec: R['wacc'] = True
        else: R['wreg'] = fd
        return R
    elif spec and k6 in (0x2f, 0x2b): return R
    elif k6 < 0x30:
        m = {0x1c: ('MUL', 'q'), 0x1d: ('MAX', 'I'), 0x1e: ('MUL', 'I'), 0x1f: ('MIN', 'I'), 0x20: ('ADD', 'q'), 0x21: ('MADD', 'q'), 0x22: ('ADD', 'I'),
             0x23: ('MADD', 'I'), 0x24: ('SUB', 'q'), 0x25: ('MSUB', 'q'), 0x26: ('SUB', 'I'), 0x27: ('MSUB', 'I')}
        if k6 in m:
            kind, src = m[k6]
            if src == 'q': R['readsQ'] = True; T = f'vdupq_n_f32({qname})'
            else: T = f'vdupq_n_f32({Iv})'
        else:
            kind = ['ADD', 'MADD', 'MUL', 'MAX', 'SUB', 'MSUB', None, 'MIN'][k6 - 0x28]; T = f'V_{ft}'
    else: return R
    if not de: return R
    e = {'ADD': f'vaddq_f32({S}, {T})', 'SUB': f'vsubq_f32({S}, {T})', 'MADD': f'vaddq_f32(V_A, vmulq_f32({S}, {T}))', 'MSUB': f'vsubq_f32(V_A, vmulq_f32({S}, {T}))',
         'MUL': f'vmulq_f32({S}, {T})', 'MAX': f'vmaxq_f32({S}, {T})', 'MIN': f'vminq_f32({S}, {T})'}[kind]
    R['code'].append(f'uv = {e};')
    if spec: R['wacc'] = True
    else: R['wreg'] = fd
    R['setf'] = kind not in ('MAX', 'MIN')
    return R

def upper(up, lo, useI, qname='q'):
    """-> dict: code (list of lines computing u0..u3), wreg, wacc, mask, setf, clip(bool), readsQ"""
    ft, fs, fd, de, op = up >> 16 & 31, up >> 11 & 31, up >> 6 & 31, up >> 21 & 15, up & 63
    spec = op >= 60; k6 = (fd << 2 | op & 3) if spec else op
    Iv = f'U2F({lo:#x}u)' if useI else 'vI'
    R = dict(code=[], wreg=-1, wacc=False, mask=de, setf=False, clip=False, readsQ=False)
    kind = None; t = None
    if k6 < 0x10: kind = ['ADD', 'SUB', 'MADD', 'MSUB'][k6 >> 2]; t = lambda i: F(ft, op & 3)
    elif not spec and k6 < 0x18: kind = 'MAX' if k6 < 0x14 else 'MIN'; t = lambda i: F(ft, op & 3)
    elif 0x18 <= k6 < 0x1c: kind = 'MUL'; t = lambda i: F(ft, op & 3)
    elif spec and 0x10 <= k6 < 0x18:
        sc = [1, 16, 4096, 32768][k6 & 3]
        for i in fields(de): R['code'].append(f'u{i} = {"VITOF" if k6 < 0x14 else "VFTOI"}({F(fs, i)}, {sc}.0f);')
        R['wreg'] = ft; return R
    elif spec and k6 == 0x1d:
        for i in fields(de): R['code'].append(f'u{i} = fabsf({F(fs, i)});')
        R['wreg'] = ft; return R
    elif spec and k6 == 0x1f:
        R['code'].append(f'clipn = CLIPN({F(fs,0)}, {F(fs,1)}, {F(fs,2)}, {F(ft, 3)});')
        R['clip'] = True; return R
    elif k6 == 0x2e:
        for i in range(3):
            m = f'FX({F(fs, (i + 1) % 3)} * {F(ft, (i + 2) % 3)})'
            R['code'].append(f'u{i} = {m};' if spec else f'u{i} = FX(AC({i}) - {m});')
        R['mask'] = 14; R['setf'] = True
        if spec: R['wacc'] = True
        else: R['wreg'] = fd
        return R
    elif spec and k6 in (0x2f, 0x2b): return R
    elif k6 < 0x30:
        m = {0x1c: ('MUL', 'q'), 0x1d: ('MAX', 'I'), 0x1e: ('MUL', 'I'), 0x1f: ('MIN', 'I'), 0x20: ('ADD', 'q'), 0x21: ('MADD', 'q'), 0x22: ('ADD', 'I'),
             0x23: ('MADD', 'I'), 0x24: ('SUB', 'q'), 0x25: ('MSUB', 'q'), 0x26: ('SUB', 'I'), 0x27: ('MSUB', 'I')}
        if k6 in m:
            kind, src = m[k6]
            if src == 'q': R['readsQ'] = True; t = lambda i: qname
            else: t = lambda i: Iv
        else:
            kind = ['ADD', 'MADD', 'MUL', 'MAX', 'SUB', 'MSUB', None, 'MIN'][k6 - 0x28]; t = lambda i: F(ft, i)
    else: return R
    for i in fields(de):
        S, T = F(fs, i), t(i)
        e = {'ADD': f'FX({S} + {T})', 'SUB': f'FX({S} - {T})', 'MADD': f'FX(AC({i}) + FX({S} * {T}))', 'MSUB': f'FX(AC({i}) - FX({S} * {T}))',
             'MUL': f'FX({S} * {T})', 'MAX': f'VMAX({S}, {T})', 'MIN': f'VMIN({S}, {T})'}[kind]
        R['code'].append(f'u{i} = {e};')
    if spec: R['wacc'] = True
    else: R['wreg'] = fd
    R['setf'] = kind not in ('MAX', 'MIN')
    return R

def VI(n): return f'vi{n & 15}'
def SETVI(n, e):
    n &= 15
    return f'vi{n} = ({e}) & 0xffff;' if n else f'(void)({e});'

def MEM(a): return f'((float *)(vm + (({a}) & 0x3ff) * 16))'
def MEMU(a): return f'((u32 *)(vm + (({a}) & 0x3ff) * 16))'

class Gen:
    def __init__(s, im):
        s.im = im; s.out = []; s.nmac = 0; s.warn = []
        n = im.n
        s.leaders = set(im.ent) | set(im.jr)
        s.links = set()
        for pc in range(n):
            lo, up = im.lo(pc), im.up(pc); useI = up >> 31
            b = branch_info(lo, useI)
            if b == 'b': s.leaders.add((pc + 1 + sx11(lo)) & 0x7ff); s.leaders.add(pc + 2)
            if b == 'jr': s.leaders.add(pc + 2)
            if not useI and (lo >> 25) in (0x21, 0x25): s.links.add(pc + 2)
            if up >> 30 & 1: s.leaders.add(pc + 2)
        s.leaders = {p for p in s.leaders if p < n}
        s.jtargets = sorted(s.links | set(im.jr) | set(im.ent) | {p for p in EXTRA.get(im.h, ()) if p < n})


    def pair(s, pc, st, L):
        """emit one pair; st = block timing state; returns branch info (kind, target expr / None, cond expr / None)."""
        im = s.im; lo, up = im.lo(pc), im.up(pc); useI = up >> 31
        lq, lde, ls, lt = lo >> 25, lo >> 21 & 15, lo >> 11 & 31, lo >> 16 & 31
        # ---- timing (gs.c vurun) ----
        c = st['c'] + 1
        def need(r, m):
            nonlocal c
            for f in fields(m): c = max(c, st['rdy'].get((r, f), 0))
        fs, fm, ft, tm = upper_reads(up); need(fs, fm); need(ft, tm)
        if not useI:
            rr, wq = lower_reads(lo)
            for r, m in rr: need(r, m)
            if wq and st['qat'] and st['qat'] > c: c = st['qat']
        kspec = (lo >> 6 & 31) << 2 | lo & 3 if not useI and lq == 0x40 and (lo & 63) >= 60 else -1
        stall_rt = False
        if kspec == 0x7b:      # WAITP: stalls until the EFU result is ready; a DIV in flight completes meanwhile
            if st['pknown']:
                if st['pat'] > c: c = st['pat']
            else: stall_rt = True
        st['c'] = c
        if stall_rt:          # EFU started in an earlier block: stall by what is left of it, at run time
            L.append(f'if (prem > {c}) {{ int s_ = prem - {c}; qrem = qrem > s_ ? qrem - s_ : 0; }} prem = 0;')
            st['pknown'] = True; st['pat'] = 0
        if 0x70 <= kspec <= 0x7e and kspec != 0x7b and kspec != 0x77:
            st['pknown'] = True; st['pat'] = c + {0x70: 11, 0x71: 18, 0x72: 18, 0x73: 24, 0x74: 54, 0x75: 54, 0x76: 12, 0x78: 12, 0x79: 18, 0x7a: 12, 0x7c: 29, 0x7d: 54, 0x7e: 44}[kspec]
        if st['qat'] and st['qat'] <= c: st['qat'] = 0; st['qdone'] = True
        # visible flag state at c: slots in program order, a prefix of them done; slots from earlier blocks are in cy
        vis = [x for x in st['slots'] if x[0] <= c]
        pend_clip = sum(1 for x in st['slots'] if x[0] > c and x[1] == 'clip')
        def macexpr():
            if vis:
                m = vis[-1][2]
                if m.startswith('mac') and m[3:].isdigit(): st['needmac'].add(int(m[3:]))
                return m
            return f'vr_macv(&cy, {c})' if c < 4 else 'CYBASE'
        def clipexpr():
            n = f'{6 * pend_clip}' if vis or c >= 4 else f'6 * ({pend_clip} + vr_clp(&cy, {c}))'
            return f'(u32)(clip64 >> {n}) & 0xffffff' if n != '0' else '(u32)clip64 & 0xffffff'
        if st['qat']: qv = 'qold'
        elif st['qdone'] or c >= 13: qv = 'qn'
        else: qv = f'({c} >= qrem ? qn : qold)'
        U = (upper_neon if NEON else upper)(up, lo, useI, qv)
        L.append(f'/* {pc:03x} */')
        L += U['code']
        br = None
        # ---- lower ----
        lw = []      # lower register result: (reg, list of field exprs) committed before upper
        kick = None
        if useI: L.append(f'vI = U2F({lo:#x}u);')
        elif lo != 0x8000033c and lo:
            i11 = sx11(lo); im15 = i15(lo); npc = pc + 1
            if lq == 0: L.append(ldv(MEM(f"(s16){VI(ls)} + {i11}"), lde)); lw = (lt, lde)
            elif lq == 1: L.append(stv(MEM(f"(s16){VI(lt)} + {i11}"), ls, lde))
            elif lq == 4:
                f0 = fields(lde)
                if f0: L.append(SETVI(lt, f'{MEMU(f"(s16){VI(ls)} + {i11}")}[{f0[0]}]'))
            elif lq == 5: L.append(f'{{ u32 *m = {MEMU(f"(s16){VI(ls)} + {i11}")}; ' + ' '.join(f'm[{i}] = {VI(lt)};' for i in fields(lde)) + ' }')
            elif lq == 8: L.append(SETVI(lt, f'{VI(ls)} + {im15}'))
            elif lq == 9: L.append(SETVI(lt, f'{VI(ls)} - {im15}'))
            elif lq == 0x10: L.append(SETVI(1, f'({clipexpr()}) == {lo & 0xffffff:#x}'))
            elif lq == 0x11: L.append(f'clip64 = {lo & 0xffffff:#x}; vr_noclip(&cy);'); st['slots'] = [(a, 'old', m) for a, kk, m in st['slots']]
            elif lq == 0x12: L.append(SETVI(1, f'(({clipexpr()}) & {lo & 0xffffff:#x}) != 0'))
            elif lq == 0x13: L.append(SETVI(1, f'(({clipexpr()}) | {lo & 0xffffff:#x}) == 0xffffff'))
            elif lq in (0x14, 0x16, 0x17):
                m = macexpr(); imm = i11 & 0x7ff | (lo >> 10 & 0x800)
                stt = f'((({m}) & 15) ? 1 : 0) | ((({m}) & 0xf0) ? 2 : 0) | v1.stat'
                L.append(SETVI(lt, f'({stt}) == {imm}' if lq == 0x14 else f'({stt}) & {imm}' if lq == 0x16 else f'({stt}) | {imm}'))
            elif lq == 0x15: L.append('v1.stat = 0;')
            elif lq == 0x18: L.append(SETVI(lt, f'{VI(ls)} == ({macexpr()} & 0xffff)'))
            elif lq == 0x1a: L.append(SETVI(lt, f'{VI(ls)} & {macexpr()}'))
            elif lq == 0x1b: L.append(SETVI(lt, f'{VI(ls)} | {macexpr()}'))
            elif lq == 0x1c: L.append(SETVI(lt, f'({clipexpr()}) & 0xfff'))
            elif lq == 0x20: br = ('b', (npc + i11) & 0x7ff, None)
            elif lq == 0x21: L.append(SETVI(lt, str(pc + 2))); br = ('b', (npc + i11) & 0x7ff, None)
            elif lq == 0x24: L.append(f'jt = {VI(ls)};'); br = ('jr', None, None)
            elif lq == 0x25: L.append(f'jt = {VI(ls)};'); L.append(SETVI(lt, str(pc + 2))); br = ('jr', None, None)
            elif lq in (0x28, 0x29, 0x2c, 0x2d, 0x2e, 0x2f):
                cond = {0x28: f'{VI(lt)} == {VI(ls)}', 0x29: f'{VI(lt)} != {VI(ls)}', 0x2c: f'(s16){VI(ls)} < 0', 0x2d: f'(s16){VI(ls)} > 0',
                        0x2e: f'(s16){VI(ls)} <= 0', 0x2f: f'(s16){VI(ls)} >= 0'}[lq]
                L.append(f'bc = {cond};'); br = ('b', (npc + i11) & 0x7ff, 'bc')
            elif lq == 0x40:
                l6, ld = lo & 63, lo >> 6 & 31
                if l6 == 0x30: L.append(SETVI(ld, f'{VI(ls)} + {VI(lt)}'))
                elif l6 == 0x31: L.append(SETVI(ld, f'{VI(ls)} - {VI(lt)}'))
                elif l6 == 0x32: imm5 = ld - 32 if ld & 16 else ld; L.append(SETVI(lt, f'{VI(ls)} + ({imm5})'))
                elif l6 == 0x34: L.append(SETVI(ld, f'{VI(ls)} & {VI(lt)}'))
                elif l6 == 0x35: L.append(SETVI(ld, f'{VI(ls)} | {VI(lt)}'))
                elif l6 >= 60:
                    k = ld << 2 | lo & 3; fsf, ftf = lo >> 21 & 3, lo >> 23 & 3
                    if k == 0x30: L.append(lvec(f'V_{ls}', lambda i: F(ls, i), lde)); lw = (lt, lde)
                    elif k == 0x31: L.append(lvec(f'vextq_f32(V_{ls}, V_{ls}, 1)', lambda i: F(ls, (i + 1) % 4), lde)); lw = (lt, lde)
                    elif k == 0x34: L.append(ldv(MEM(VI(ls)), lde)); L.append(SETVI(ls, f'{VI(ls)} + 1')); lw = (lt, lde)
                    elif k == 0x36: L.append(SETVI(ls, f'{VI(ls)} - 1')); L.append(ldv(MEM(VI(ls)), lde)); lw = (lt, lde)
                    elif k in (0x35, 0x37):
                        if k == 0x37: L.append(SETVI(lt, f'{VI(lt)} - 1'))
                        L.append(stv(MEM(VI(lt)), ls, lde))
                        if k == 0x35: L.append(SETVI(lt, f'{VI(lt)} + 1'))
                    elif k == 0x38:
                        L.append(f'qold = qn; {{ float n = {F(ls, fsf)}, d = {F(lt, ftf)}; qn = d == 0 ? U2F((F2U(n) ^ F2U(d)) & 0x80000000 | 0x7f7fffff) : FX(n / d); }}'); st['qat'] = c + 7; st['qdone'] = True
                    elif k == 0x39: L.append(f'qold = qn; qn = FX(sqrtf(fabsf({F(lt, ftf)})));'); st['qat'] = c + 7; st['qdone'] = True
                    elif k == 0x3a:
                        L.append(f'qold = qn; {{ float d = sqrtf(fabsf({F(lt, ftf)})); qn = d == 0 ? U2F(F2U({F(ls, fsf)}) & 0x80000000 | 0x7f7fffff) : FX({F(ls, fsf)} / d); }}'); st['qat'] = c + 13; st['qdone'] = True
                    elif k == 0x3b:
                        st['qat'] = 0; st['qdone'] = True
                    elif k == 0x3c: L.append(SETVI(lt, f'F2U({F(ls, fsf)})'))
                    elif k == 0x3d: L.append(lvec(f'vdupq_n_f32(U2F((s32)(s16){VI(ls)}))', lambda i: f'U2F((s32)(s16){VI(ls)})', lde)); lw = (lt, lde)
                    elif k == 0x3e:
                        f0 = fields(lde)
                        if f0: L.append(SETVI(lt, f'{MEMU(VI(ls))}[{f0[0]}]'))
                    elif k == 0x3f: L.append(f'{{ u32 *m = {MEMU(VI(ls))}; ' + ' '.join(f'm[{i}] = {VI(lt)};' for i in fields(lde)) + ' }')
                    elif k == 0x64: L.append(lvec('vdupq_n_f32(v1.p)', lambda i: 'v1.p', lde)); lw = (lt, lde)
                    elif k == 0x68: L.append(SETVI(lt, 'vtop'))
                    elif k == 0x69: L.append(SETVI(lt, 'vitop'))
                    elif k == 0x6c: kick = VI(ls)
                    elif 0x70 <= k <= 0x7e and k != 0x7b:
                        a = lambda i: F(ls, i); sq3 = f'({a(0)} * {a(0)} + {a(1)} * {a(1)} + {a(2)} * {a(2)})'; af = a(fsf)
                        e = {0x70: sq3, 0x71: f'1 / {sq3}', 0x72: f'sqrtf{sq3}', 0x73: f'1 / sqrtf{sq3}', 0x74: f'atan2f({a(1)}, {a(0)})', 0x75: f'atan2f({a(2)}, {a(0)})',
                             0x76: f'{a(0)} + {a(1)} + {a(2)} + {a(3)}', 0x78: f'sqrtf(fabsf({af}))', 0x79: f'1 / sqrtf(fabsf({af}))', 0x7a: f'1 / {af}',
                             0x7c: f'sinf({af})', 0x7d: f'atanf({af})', 0x7e: f'expf(-{af})'}[k]
                        L.append(f'v1.p = {e};')
                    elif k == 0x7b: pass
                    else: raise SystemExit(f'img {im.h:08x} pc {pc:x}: lower special {k:x}')
                else: raise SystemExit(f'img {im.h:08x} pc {pc:x}: lower {l6:x}')
            else: raise SystemExit(f'img {im.h:08x} pc {pc:x}: lower op {lq:x}')
        # ---- commit: lower register, then upper, then flags ----
        if lw and lw[0] > 0:
            L.append(f'V_{lw[0]} = MRG({lw[1]}, V_{lw[0]}, lv);' if NEON else ' '.join(f'R({lw[0]},{i}) = l{i};' for i in fields(lw[1])))
            for i in fields(lw[1]): st['rdy'][(lw[0], i)] = c + 4
        if U['wreg'] > 0:
            L.append(f'V_{U["wreg"]} = MRG({U["mask"]}, V_{U["wreg"]}, uv);' if NEON else ' '.join(f'R({U["wreg"]},{i}) = u{i};' for i in fields(U['mask'])))
            for i in fields(U['mask']): st['rdy'][(U['wreg'], i)] = c + 4
        if U['wacc']: L.append(f'V_A = MRG({U["mask"]}, V_A, uv);' if NEON else ' '.join(f'AC({i}) = u{i};' for i in fields(U['mask'])))
        if U['setf'] or U['clip']:
            if U['setf']:
                mid = s.nmac; s.nmac += 1
                m = ' | '.join(f'MZ({"vgetq_lane_f32(uv, %d)" % i if NEON else "u%d" % i}, {1 << (3 - i)}, {16 << (3 - i)})' for i in fields(U['mask'])) or '0'
                L.append(f'@MAC{mid}@ mac{mid} = {m};')
                st['lastprod'] = mid
            if U['clip']: L.append('clip64 = clip64 << 6 | clipn;')
            # a slot carries the latest FMAC result's MAC (macin: the latest from before this block)
            st['slots'].append((c + 4, 'clip' if U['clip'] else 'mac', f'mac{st["lastprod"]}' if st['lastprod'] is not None else 'macin'))
        if kick: L.append(f'XGKICK({kick});')
        L.append(f'TR({pc:#x});')
        return br, (up >> 30 & 1)

    def block(s, start):
        st = dict(c=0, rdy={}, qat=0, qdone=False, slots=[], needmac=set(), lastprod=None, pat=0, pknown=False)
        L = [f'L_{start:03x}:;', f'PB({len(BLOCKS)});', 'macin = macl;']
        if NEON and (s.im.h, start) in HOOKS: L.append(HOOKS[(s.im.h, start)] + '();')     # our own replacement (host/vuhook.h); falls through when it declines
        if (s.im.h, start) in NATIVE:     # native replacement (w_hook in host/vu1.c): 1 = go on at NATIVE's label, 2 = end the run here, 0 = not taken
            L += ['{ @SAVE@', f'  int r_ = w_hook({start:#x}); if (r_) {{ @LOAD@', f'    if (r_ == 1) goto L_{NATIVE[(s.im.h, start)]:03x}; if (r_ == 3) END(v1.tpc); END({NATIVE_END[s.im.h]:#x}); }} }}']
        if (s.im.h, start) in NATIVE2:    # s_hook (host/vu1.c) returns the block to go on at; its own block means "run this block's microcode"
            L += ['{ @SAVE@', '  v1.qold = qold; v1.qrem = qrem;', f'  int r_ = s_hook({start:#x}); if (r_) {{ @LOAD@', '    macin = macl; switch (r_) {']
            L += [f'      case {t:#x}: goto L_{t:03x};' for t in NATIVE2[(s.im.h, start)]] + [f'      default: goto M_{start:03x}; }} }} }}', f'M_{start:03x}:;']
        L.append('@REGLD@')
        BLOCKS.append(f'{s.im.h:08x}:{start:03x}'); pc = start; n = s.im.n
        while True:
            br, e = s.pair(pc, st, L)
            if br or e:
                if br and e: raise SystemExit(f'img {s.im.h:08x} pc {pc:x}: branch with E bit')
                br2, e2 = s.pair(pc + 1, st, L)
                if br2: raise SystemExit(f'img {s.im.h:08x} pc {pc + 1:x}: branch in a delay slot')
                fin = ['@REGST@'] + s.finish(st)
                if e:
                    L += fin + [f'END({pc + 2});']
                elif br[0] == 'jr':
                    L += fin + ['goto jump;']
                else:
                    tgt = br[1]
                    if br[2]: L += fin + [f'if (bc) goto L_{tgt:03x};' if tgt < n else f'if (bc) FALLBACK({tgt});', f'goto L_{pc + 2:03x};']
                    else: L += fin + [f'goto L_{tgt:03x};' if tgt < n else f'FALLBACK({tgt});']
                    if e2: raise SystemExit('E in delay slot')
                break
            pc += 1
            if pc >= n: L += ['@REGST@'] + s.finish(st) + [f'FALLBACK({pc});']; break
            if pc in s.leaders: L += ['@REGST@'] + s.finish(st) + [f'goto L_{pc:03x};']; break
        # keep only the MAC computations something reads
        out = []
        for x in L:
            if x.startswith('@MAC'):
                mid = int(x[4:x.index('@', 1)])
                if mid in st['needmac']: x = x[x.index('@', 1) + 2:]
                else: continue
            out.append(x)
        return out

    def loops(s, blocks):
        """loops of blocks joined by static gotos (strongly connected parts), without hooked blocks: each becomes a register region"""
        G = {b: {int(t, 16) for x in L for t in re.findall(r'goto L_(\w+);', x)} & set(blocks) for b, L in blocks.items()}
        hooked = {b for b, L in blocks.items() if any('w_hook' in x or 's_hook' in x for x in L)}
        idx, low, st, on, out, c = {}, {}, [], set(), [], [0]
        def sc(v):
            idx[v] = low[v] = c[0]; c[0] += 1; st.append(v); on.add(v)
            for w in G[v]:
                if w not in idx: sc(w); low[v] = min(low[v], low[w])
                elif w in on: low[v] = min(low[v], idx[w])
            if low[v] == idx[v]:
                comp = []
                while True:
                    w = st.pop(); on.discard(w); comp.append(w)
                    if w == v: break
                out.append(sorted(comp))
        sys.setrecursionlimit(100000)
        for v in sorted(G):
            if v not in idx: sc(v)
        return [R for R in out if (len(R) > 1 or R[0] in G[R[0]]) and not set(R) & hooked]

    def region(s, blocks, R):
        """a loop: its registers in locals for the whole loop. Each block keeps L_ (from outside: load, go on at R_); gotos inside the loop
        go to R_ directly; every way out (goto outside, jump, END, FALLBACK) writes the changed registers back first."""
        lines = [x for b in R for x in blocks[b] if not x.startswith('@')]
        ld = s.regcache(['L_x:;', '@REGLD@', '@REGST@'] + lines)
        # regcache of the whole loop's text: [L_x, '{', loads..., stores..., lines..., '}']: take its load and store lines
        nl = len(lines); core = ld[2:len(ld) - 1 - nl]
        if NEON:
            decl = [x for x in core if x.startswith('float32x4_t ')]; sto = [x for x in core if x.startswith('vst1q_f32')]
            names = re.findall(r'(V_\w+) = vld1q_f32\(([^)]*)\)', decl[0]) if decl else []
            dcl = ['float32x4_t ' + ', '.join(n for n, _ in names) + ';'] if names else []
            lod = [' '.join(f'{n} = vld1q_f32({m});' for n, m in names)] if names else []
        else:
            d0 = [x for x in core if x.startswith('float ')]; sto = [x for x in core if not x.startswith(('float ', '#'))]
            names = re.findall(r'(\w+) = (v1\.[\w\[\]\.]+)', d0[0]) if d0 else []
            dcl = ['#ifndef VR_ARRAY', 'float ' + ', '.join(n for n, _ in names) + ';', '#endif'] if names else []
            lod = ['#ifndef VR_ARRAY', ' '.join(f'{n} = {m};' for n, m in names), '#endif'] if names else []
            sto = ['#ifndef VR_ARRAY'] + sto + ['#endif'] if sto else []
        inside = set(R)
        out = ['{'] + dcl
        for b in R: out += [f'L_{b:03x}:;'] + lod + [f'goto R_{b:03x};']
        for b in R:
            for x in blocks[b]:
                if x.startswith('@'): continue
                if x == f'L_{b:03x}:;': out.append(f'R_{b:03x}:;'); continue
                m = re.match(r'(\s*if \(bc\) )?(goto L_(\w+);|goto jump;|END\([^)]*\);|FALLBACK\([^)]*\);)$', x)
                if m and not (m.group(3) and int(m.group(3), 16) in inside):
                    out += ([m.group(1).strip() + ' {'] if m.group(1) else ['{']) + sto + [m.group(2), '}']
                elif m: out.append((m.group(1) or '') + f'goto R_{m.group(3)};')
                else: out.append(x)
        return out + ['}']

    def regcache(s, L):
        """VU registers live in v1.f / v1.acc between blocks; a block copies the ones it uses into locals after its hooks and writes
        back the ones it changes before each exit. Keeps the compiler's live ranges block-sized (NEON has 16 q registers, VU1 32)."""
        body = '\n'.join(x for x in L if not x.startswith('@'))
        if NEON:
            use = sorted({m for m in re.findall(r'\bV_(\d+|A)\b', body) if m != '0'}, key=lambda m: (m == 'A', int(m) if m != 'A' else 0))
            wr = {m for m in re.findall(r'\bV_(\d+|A) =(?!=)', body)}
            src = lambda m: 'v1.acc' if m == 'A' else f'v1.f[{m}]'
            ld = ['float32x4_t ' + ', '.join(f'V_{m} = vld1q_f32({src(m)})' for m in use) + ';'] if use else []
            sto = [' '.join(f'vst1q_f32({src(m)}, V_{m});' for m in use if m in wr)] if wr else []
        else:
            use = sorted({(int(r), int(i)) for r, i in re.findall(r'\bR\((\d+),(\d)\)', body) if r != '0'} | {(32, int(i)) for i in re.findall(r'\bAC\((\d)\)', body)})
            wr = {(int(r), int(i)) for r, i in re.findall(r'\bR\((\d+),(\d)\) =(?!=)', body)} | {(32, int(i)) for i in re.findall(r'\bAC\((\d)\) =(?!=)', body)}
            nm = lambda r, i: f'a_{i}' if r == 32 else f'f{r}_{i}'
            mem = lambda r, i: f'v1.acc[{i}]' if r == 32 else f'v1.f[{r}][{i}]'
            ld = ['#ifndef VR_ARRAY', 'float ' + ', '.join(f'{nm(r, i)} = {mem(r, i)}' for r, i in use) + ';', '#endif'] if use else []
            sto = ['#ifndef VR_ARRAY', ' '.join(f'{mem(r, i)} = {nm(r, i)};' for r, i in use if (r, i) in wr), '#endif'] if wr else []
        out = []
        for k, x in enumerate(L):
            if x == '@REGLD@': out += ld
            elif x == '@REGST@': out += sto
            else: out.append(x)
            if k == 0: out.append('{')
        return out + ['}']

    def finish(s, st):
        """block end: what is still in flight goes to qrem / cy for the next block"""
        c = st['c']; r = []
        if st['qat']: r.append(f'qrem = {st["qat"] - c};')
        elif st['qdone']: r.append('qrem = 0;')
        else: r.append(f'qrem = qrem > {c} ? qrem - {c} : 0;')
        if st['pknown']: r.append(f'prem = {max(st["pat"] - c, 0)};')
        else: r.append(f'prem = prem > {c} ? prem - {c} : 0;')
        vis = [x for x in st['slots'] if x[0] <= c]; pend = [x for x in st['slots'] if x[0] > c]
        def use(m):
            if m.startswith('mac') and m[3:].isdigit(): st['needmac'].add(int(m[3:]))
            return m
        if vis: r.append(f'cy.n = 0; cy.base = {use(vis[-1][2])};')
        else: r.append(f'if (cy.n) vr_age(&cy, {c});')
        for at, kind, m in pend: r.append(f'cy.rem[cy.n] = {at - c}; cy.mac[cy.n] = {use(m)}; cy.clip[cy.n++] = {int(kind == "clip")};')
        if st['lastprod'] is not None: r.append(f'macl = {use("mac%d" % st["lastprod"])};')
        return r

    def emit(s):
        h = s.im.h; o = s.out
        body = []
        blocks = {b: s.block(b) for b in sorted(s.leaders)}
        inreg = {}
        for R in ([] if NOREGION else s.loops(blocks)):
            for b in R: inreg[b] = R
        done_ = set()
        for b in sorted(blocks):
            if b in done_: continue
            if b in inreg: body += s.region(blocks, inreg[b]); done_ |= set(inreg[b])
            else: body += s.regcache(blocks[b])
        regs = range(1, 32)
        o.append(f'static void vr_{h:08x}(u32 pc) {{')
        o.append('  const u32 vi0 = 0; u32 ' + ', '.join(f'vi{i} = v1.vi[{i}]' for i in range(1, 16)) + '; float qn = v1.q, qold = v1.q, vI = v1.i; u64 clip64 = v1.clip; u32 macl = vu_curmac, macin = 0, jt = 0, clipn = 0, endpc = 0; int bc = 0, qrem = 0, prem = 0, fb = 0; Carry cy = {0};')
        o.append('  float u0 = 0, u1 = 0, u2 = 0, u3 = 0, l0 = 0, l1 = 0, l2 = 0, l3 = 0; (void)qold; (void)macin; (void)qrem; (void)prem; (void)jt; (void)bc; (void)clipn; (void)l0; (void)l1; (void)l2; (void)l3;')
        if NEON:
            o.append('  float32x4_t uv = vdupq_n_f32(0), lv = uv; const float32x4_t V_0 = {0, 0, 0, 1}; (void)lv; (void)uv; (void)V_0;')
        if not NEON:
            o.append('#ifdef VR_ARRAY')
            o.append('  float F[32][4], A[4]; memcpy(F, v1.f, sizeof F); memcpy(A, v1.acc, sizeof A); F[0][0] = F[0][1] = F[0][2] = 0; F[0][3] = 1;')
            o.append('#else')
            o.append('  const float f0_0 = 0, f0_1 = 0, f0_2 = 0, f0_3 = 1;')
            o.append('#endif')
        decl = ' '.join(f'u32 mac{i} = 0;' for i in range(s.nmac))
        if decl: o.append('  ' + decl + ' ' + ' '.join(f'(void)mac{i};' for i in range(s.nmac)))
        o.append('  pc &= 0x7ff; jt = pc;')
        o.append('jump:')
        o.append('  switch (jt & 0x7ff) {')
        for t in s.jtargets:
            if t in s.leaders: o.append(f'  case {t:#x}: goto L_{t:03x};')
        o.append('  default: FALLBACK(jt); }')
        # drop the in-flight bookkeeping nothing in this image reads
        txt = '\n'.join(body)
        if 'vr_macv' not in txt and 'CYBASE' not in txt and 'vr_clp' not in txt:
            body = [x for x in body if not x.startswith(('cy.', 'if (cy.n)'))]
        if '>= qrem ?' not in txt: body = [x for x in body if not x.startswith('qrem = ')]
        body = [x.replace('CYBASE', 'cy.base') for x in body]
        o += ['  ' + x for x in body]
        o.append('done:')
        o.append('  vu_curmac = macl; v1.q = fb && qrem ? qold : qn; v1.qn = qn; v1.qat = 0; v1.i = vI; v1.clip = (u32)clip64 & 0xffffff; v1.vi[0] = 0; ' + ' '.join(f'v1.vi[{i}] = vi{i};' for i in range(1, 16)))
        if NEON: o.append('  v1.f[0][0] = v1.f[0][1] = v1.f[0][2] = 0; v1.f[0][3] = 1;')
        if not NEON:
            o.append('#ifdef VR_ARRAY')
            o.append('  memcpy(v1.f, F, sizeof F); memcpy(v1.acc, A, sizeof A);')
            o.append('#else')
            o.append('  v1.f[0][0] = v1.f[0][1] = v1.f[0][2] = 0; v1.f[0][3] = 1;')
            o.append('#endif')
        o.append('  if (fb) vr_fallback(endpc); else v1.tpc = endpc;')
        o.append('}')
        save = ['vu_curmac = macl; v1.q = qn; v1.i = vI; v1.clip = (u32)clip64 & 0xffffff; ' + ' '.join(f'v1.vi[{i}] = vi{i};' for i in range(1, 16))]
        load = [' '.join(f'vi{i} = v1.vi[{i}];' for i in range(1, 16)) + ' qn = qold = v1.q; vI = v1.i; clip64 = v1.clip; macl = vu_curmac; qrem = prem = 0; cy.n = 0;']
        if not NEON:     # between blocks the registers are in v1 already (regcache), except in the PC's VR_ARRAY build
            save += ['#ifdef VR_ARRAY', 'memcpy(v1.f, F, sizeof F); memcpy(v1.acc, A, sizeof A);', '#endif']
            load += ['#ifdef VR_ARRAY', 'memcpy(F, v1.f, sizeof F); memcpy(A, v1.acc, sizeof A); F[0][0] = F[0][1] = F[0][2] = 0; F[0][3] = 1;', '#endif']
        out = []
        for x in o:
            if '@SAVE@' in x or '@LOAD@' in x:
                a, b = x.split('@SAVE@' if '@SAVE@' in x else '@LOAD@'); out += [a] + ['    ' + y for y in (save if '@SAVE@' in x else load)] + ([b] if b.strip() else [])
            else: out.append(x)
        o[:] = out

BLOCKS = []
import os; NOREGION = os.environ.get('NOREGION') == '1'
# blocks with a NEON replacement of our own (macros in host/vuhook.h), e.g. {(0x0a84753a, 0x050): 'HOOK_W50'}.
# HOOK_W50 is exact (test/vuhook.sh) but made the Vita slower: most world vertices leave it for the
# clip path at 0x308 after a vertex or two, so the register hand-over costs more than it saves. Off until it covers those paths.
HOOKS = {}
# blocks replaced by native code (w_hook): block -> where the microcode goes on when the native code returns 1
NATIVE = {(0x0a84753a, 0x03e): 0x039, (0x0a84753a, 0x2c5): 0x039, (0x0a84753a, 0x134): 0x2da, (0x0a84753a, 0x135): 0x2da, (0x0a84753a, 0x24f): 0x2da, (0x0a84753a, 0x283): 0x2da, (0x0a84753a, 0x284): 0x2da,      # world state modes in C (host/wpk.h)
          (0x05eb38d0, 0x03e): 0x039, (0x05eb38d0, 0x281): 0x039,
          (0x81ffc7cd, 0x03e): 0x039, (0x81ffc7cd, 0x0b6): 0x039, (0x81ffc7cd, 0x36b): 0x039,
          (0x302e9340, 0x03e): 0x039, (0x302e9340, 0x0e7): 0x039, (0x302e9340, 0x3d2): 0x039,
          (0x229c5d3d, 0x03e): 0x039, (0x229c5d3d, 0x08f): 0x039, (0x229c5d3d, 0x2fa): 0x039,      # skinned, a colour a vertex (lv5; + fd0c0c3c: clipping, no culling)
          (0xfd0c0c3c, 0x03e): 0x039, (0xfd0c0c3c, 0x09b): 0x039, (0xfd0c0c3c, 0x2bd): 0x039,
          (0x1e56d13e, 0x02e): 0x029, (0x1e56d13e, 0x082): 0x029, (0x1e56d13e, 0x201): 0x029, (0x3f99ea14, 0x024): 0x01f, (0x3f99ea14, 0x19b): 0x01f,      # host/kpn.h: HUD / 2D / shadows / scarf, the mist
          **{(h, b): 0x039 for h, r in ((0xbf94238b, 0x2b2), (0x72a7f8ed, 0x32b), (0x4a9d3dcb, 0x366), (0x2a690015, 0x369), (0xca421cac, 0x3a8), (0x6f16c1b3, 0x40b)) for b in (0x03e, r)},
          (0x2a690015, 0x0ab): 0x039, (0x72a7f8ed, 0x08e): 0x039, (0x4a9d3dcb, 0x0aa): 0x039, (0xbf94238b, 0x07c): 0x039, (0xca421cac, 0x0ba): 0x039, (0x6f16c1b3, 0x0e9): 0x039,      # kps weighted modes (host/kpn.h kps_t .we)
          # the family library in C (vu1.c lib_hook, host/wpk.h): init, header, modes, block ends; world pcs mapped to each image (d, +0x60)
          **{(h, c - d + (0x60 if b and c >= 0x2b0 else 0) if c >= 0x3e else c): 0x039 for h, d, b in ((0x0a84753a, 0, 0), (0x05eb38d0, 0x44, 0), (0x81ffc7cd, -0x46, 1), (0x302e9340, -0xad, 1), (0x229c5d3d, 0x2b, 1),
             (0xfd0c0c3c, 8, 0), (0xca421cac, -0x4e, 1), (0x72a7f8ed, 0x2f, 1), (0xbf94238b, 0x48, 0), (0x4a9d3dcb, -0xc, 1), (0x2a690015, -0xf, 1), (0x6f16c1b3, -0xb1, 1))
             for c in (0x000, 0x035, 0x039, 0x134, 0x135, 0x24f, 0x262, 0x264, 0x267, 0x27c, 0x283, 0x284, 0x2c5, 0x2d4, 0x2da, 0x2e6)}}      # 81ffc7cd: skinned strips for the GPU (vu1.c k_hook); 302e9340: the same program + clipping (entries 0x67 later)
# where a run ends when w_hook returns 2 (a strip halted for more data): the next MSCNT starts there and w_hook takes it up again
NATIVE_END = {0x0a84753a: 0x2c5, 0x05eb38d0: 0x281, 0x81ffc7cd: 0x36b, 0x302e9340: 0x3d2, 0x229c5d3d: 0x2fa, 0xfd0c0c3c: 0x2bd, 0x1e56d13e: 0x1c4, 0x3f99ea14: 0x164,
              0xbf94238b: 0x27d, 0x72a7f8ed: 0x2f6, 0x4a9d3dcb: 0x331, 0x2a690015: 0x334, 0xca421cac: 0x373, 0x6f16c1b3: 0x3d6}
# blocks replaced by s_hook: block -> the blocks it can hand back to (81ffc7cd: rigid skinning, host/skin.h)
NATIVE2 = {(0x81ffc7cd, 0x04f): [0x0a4, 0x0ab], (0x05eb38d0, 0x050): [0x06d, 0x074]}      # 05eb38d0: the character loop (host/chr.h)
def main():
    global NEON
    out = sys.argv[1]; args = sys.argv[2:]
    if args and args[0] == '--neon': NEON = True; args = args[1:]
    imgs = [Img(f) for f in args]
    o = ['/* generated by tools/vurec.py: VU1 microcode as C, one function per code image. */', '#include "../runtime/cpu.h"', '#include "vu.h"', 'int w_hook(u32 pc);', 'int s_hook(u32 pc);',
         *(['#include "vuhook.h"'] if NEON else []),
         '#define END(n) do { endpc = (n); goto done; } while (0)',
         '#define FALLBACK(n) do { endpc = (n); fb = 1; goto done; } while (0)',
         '#ifdef PROF', 'extern volatile int g_cur2;', '#define PB(n) (g_cur2 = 17000 + (n))', '#else', '#define PB(n) ((void)0)', '#endif',
         '#define VIA ((u32[16]){0, vi1, vi2, vi3, vi4, vi5, vi6, vi7, vi8, vi9, vi10, vi11, vi12, vi13, vi14, vi15})',
         '#ifdef VR_ARRAY', '#define R(r, i) F[r][i]', '#define AC(i) A[i]', '#else', '#define R(r, i) f##r##_##i', '#define AC(i) a_##i', '#endif',
         '#define MZ(x, z, s) ((F2U(x) & 0x7fffffff) ? 0 : (z)) | ((F2U(x) >> 31) ? (s) : 0)']
    warns = []
    for im in imgs:
        g = Gen(im); g.emit(); o += g.out; warns += [f'{im.h:08x} {w}' for w in g.warn]
    o.append('const VrTab vr_tab[] = {')
    for im in imgs: o.append(f'  {{ {im.h:#010x}u, {im.n}, vr_{im.h:08x} }},')
    o.append('};')
    o.append(f'const int vr_ntab = {len(imgs)};')
    open(out, 'w').write('\n'.join(o) + '\n')
    open(out + '.blocks', 'w').write('\n'.join(BLOCKS) + '\n')
    for w in warns: print('warning:', w)
    print(f'{len(imgs)} images -> {out}')
main()
