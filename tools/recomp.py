"""R5900 -> C recompiler for Shinobi, for a 32-bit ARM target.   python3 -I recomp.py ELF OUTDIR

The ELF keeps its symbols and relocations, so calls, function pointers and switch targets are known.
Each guest function is one C function over C locals. Only what really crosses a call goes through the CPU struct: an
interprocedural liveness pass finds which registers a callee reads (live-in) and may change (may-def). Callee-saved
registers are private to the C function, so the compiler is free to keep them in ARM registers.
"""
import struct, sys, os, collections, bisect, re
D = open(sys.argv[1], 'rb').read(); OUT = sys.argv[2]; os.makedirs(OUT, exist_ok=True)
U = struct.unpack_from
shoff, = U('<I', D, 32); SH = [U('<10I', D, shoff+40*i) for i in range(U('<H', D, 48)[0])]
MAIN = next(i for i, s in enumerate(SH) if s[3] == 0x180000); BASE, OFF, SIZE = SH[MAIN][3:6]
SYM = next(s for s in SH if s[1] == 2); STR = SH[SYM[6]][4]
def word(a): return U('<I', D, a-BASE+OFF)[0]
def cstr(o): return D[STR+o:D.index(b'\0', STR+o)].decode('latin1')
funcs, notype = {}, {}
for o in range(SYM[4], SYM[4]+SYM[5], 16):
    na, v, sz, inf, _, shn = U('<IIIBBH', D, o)
    if shn != MAIN or v & 3: continue
    if inf & 15 == 2 and sz: funcs.setdefault(v, [cstr(na), sz & ~3])
    elif inf & 15 in (0, 2): notype.setdefault(v, cstr(na))
TEXT_END = max(a+f[1] for a, f in funcs.items())
ptrs = set()
REL = next(s for s in SH if s[1] == 9)
for o in range(REL[4], REL[4]+REL[5], 8):
    a, info = U('<II', D, o)
    if info & 255 == 2 and BASE <= a < BASE+SIZE: ptrs.add(word(a))
    if info & 255 == 4:
        t = (word(a) & 0x3ffffff) << 2
        if BASE <= t < TEXT_END and t not in funcs: notype.setdefault(t, 'sub_%x' % t)
CODE_END = TEXT_END
starts = sorted(funcs)
def owner(a):
    i = bisect.bisect_right(starts, a)-1
    return starts[i] if i >= 0 and a < starts[i]+funcs[starts[i]][1] else None
# code outside sized functions: called labels and untyped assembly
jt = set()
for a in range(BASE, TEXT_END, 4):
    w = word(a)
    if w >> 26 in (2, 3) and owner(a) is not None: jt.add((w & 0x3ffffff) << 2)
for t in sorted((jt | ptrs | {0x180008}) & set(range(BASE, TEXT_END, 4))):
    if owner(t) is None and (t in jt or t == 0x180008) and t < CODE_END:
        nx = starts[bisect.bisect_right(starts, t)] if t < starts[-1] else TEXT_END
        n2 = [x for x in sorted(jt) if t < x < nx]
        funcs[t] = [notype.get(t, 'sub_%x' % t), (n2[0] if n2 else nx)-t]; starts = sorted(funcs)
# Ninja assembly called only through a register: its address is built with lui/addiu (a HI16 reloc, then its LO16), e.g.
# njCnkSimpleTextureClip2 -> njCnkSimpleTextureNearClipSubIS (level 7 reaches it). Only nj* labels: the rest are DMA/VU data.
hi, lh = None, set()
for o in range(REL[4], REL[4]+REL[5], 8):
    a, info = U('<II', D, o)
    if info & 255 == 5: hi = word(a) & 0xffff
    elif info & 255 == 6 and hi is not None and word(a) >> 26 == 9:
        t = (hi << 16) + (word(a) & 0xffff) - ((word(a) & 0x8000) << 1)
        if t in notype and notype[t].startswith('nj') and owner(t) is None and t not in funcs: lh.add(t)
starts = sorted(set(funcs) | lh)      # all first, so one label does not swallow the next
for t in sorted(lh):
    nx = starts[bisect.bisect_right(starts, t)] if t < starts[-1] else TEXT_END
    n2 = [x for x in sorted(jt) if t < x < nx]
    funcs[t] = [notype[t], (n2[0] if n2 else nx)-t]
starts = sorted(funcs)
# entries into the middle of a function (assembly): a second function from there on
mid = {t: owner(t) for t in jt if BASE <= t < TEXT_END and owner(t) not in (t, None)}

R = lambda i: (i >> 21 & 31, i >> 16 & 31, i >> 11 & 31, i >> 6 & 31)
HI, LO, HI1, LO1, SA = 32, 33, 34, 35, 36; FR = 40; ACC, FC = 72, 73      # register numbers for the analysis
PRIV = {0, 16, 17, 18, 19, 20, 21, 22, 23, 26, 27, 28, 29, 30, 31} | set(range(FR+20, FR+32))  # never cross a call by value
ABI_IN = set(range(4, 12)) | set(range(FR+12, FR+20)); ABI_OUT = {2, 3, FR, FR+1, FR+2, FR+3}
bad = collections.Counter()
_hl = [l.split() for l in open(os.path.join(os.path.dirname(os.path.abspath(sys.argv[0])), '..', 'hle.txt')) if l.strip() and l[0] != '#']
HLE = {w[0] for w in _hl if w[1:] != ['wrap']}
WRAP = {w[0] for w in _hl if w[1:] == ['wrap']}     # "name wrap": the game's body stays, as O_<addr>; calls go through H_<name>
s16 = lambda i: (i & 0xffff) - ((i & 0x8000) << 1)
SPS = lambda rs: 'S' if rs == 29 and not os.environ.get('NOSPS') else ''     # sp-relative: no range check (cpu.h LWS ...); NOSPS=1 = off

class Ins:
    __slots__ = 'a i c rd wr kind tgt likely cond x wk'.split()
def se(e): return f'(u64)(s64)(s32)({e})'
def dec(a):
    """One instruction: its C text, registers read / written, and its control-flow kind."""
    i = word(a); n = Ins(); n.a, n.i, n.c, n.rd, n.wr, n.kind, n.tgt, n.likely, n.cond, n.x, n.wk = a, i, '', set(), set(), '', None, 0, '', set(), None
    op, fn = i >> 26, i & 63; rs, rt, rd, sa = R(i); im = s16(i)
    def r(k): n.rd.add(k); return f'(u64)r{k}' if k else '(u64)0'
    def w(k, e):
        if k: n.wr.add(k); n.c = f'r{k} = {e};'
    def x(k):
        if k: n.x.add(k); n.rd.add(k)
        return f'x{k}' if k else '(u64)0'
    def wx(k):
        n.x.add(k); n.wr.add(k)
    def f(k): n.rd.add(FR+k); return f'f{k}'
    def wf(k, e): n.wr.add(FR+k); n.c = f'f{k} = {e};'
    W = lambda k: f'(u32){r(k)}'; ea = lambda: f'(u32){r(rs)} + {im}' if im else W(rs)
    br = a+4+im*4
    def branch(c, lk=0, link=0): n.kind, n.cond, n.tgt, n.likely = ('bal' if link else 'b'), c, br, lk
    if i == 0 or op in (47, 51): pass
    elif op == 0:
        if fn in (0, 2, 3): w(rd, {0: se(f'{W(rt)} << {sa}'), 2: se(f'{W(rt)} >> {sa}'), 3: se(f'(s32){r(rt)} >> {sa}')}[fn])
        elif fn == 4: w(rd, se(f'{W(rt)} << ({W(rs)} & 31)'))
        elif fn == 6: w(rd, se(f'{W(rt)} >> ({W(rs)} & 31)'))
        elif fn == 7: w(rd, se(f'(s32){r(rt)} >> ({W(rs)} & 31)'))
        elif fn == 8: n.kind = 'ret' if rs == 31 else 'jr'; n.cond = W(rs) if rs != 31 else ''
        elif fn == 9: n.kind = 'icall'; n.cond = W(rs)
        elif fn == 10: w(rd, f'{r(rt)} ? {r(rd)} : {r(rs)}')
        elif fn == 11: w(rd, f'{r(rt)} ? {r(rs)} : {r(rd)}')
        elif fn == 12: n.kind = 'sys'; n.wr.add(2); n.rd.add(3)
        elif fn in (13,): n.c = f'guest_break(c, 0x{a:x});'
        elif fn == 52: n.c = f'if ({r(rs)} == {r(rt)}) guest_break(c, 0x{a:x});'
        elif fn == 15: n.c = 'SYNC();'
        elif fn in (16, 18): k = HI if fn == 16 else LO; n.rd.add(k); w(rd, 'hi' if fn == 16 else 'lo')
        elif fn in (17, 19): n.wr.add(HI if fn == 17 else LO); n.c = f'{"hi" if fn == 17 else "lo"} = {r(rs)};'
        elif fn == 20: w(rd, f'{r(rt)} << ({W(rs)} & 63)')
        elif fn == 22: w(rd, f'{r(rt)} >> ({W(rs)} & 63)')
        elif fn == 23: w(rd, f'(u64)((s64){r(rt)} >> ({W(rs)} & 63))')
        elif fn in (24, 25): mul(n, r, rs, rt, rd, fn == 24, '')
        elif fn in (26, 27): div(n, r, rs, rt, fn == 26, '')
        elif fn in (32, 33): w(rd, r(rs) if fn == 99 else se(f'{W(rs)} + {W(rt)}'))
        elif fn in (34, 35): w(rd, se(f'{W(rs)} - {W(rt)}'))
        elif fn in (36, 37, 38): w(rd, f'{r(rs)} {"&|^"[fn-36]} {r(rt)}')
        elif fn == 39: w(rd, f'~({r(rs)} | {r(rt)})')
        elif fn == 40: w(rd, 'sa'); n.rd.add(SA)
        elif fn == 41: n.wr.add(SA); n.c = f'sa = {r(rs)};'
        elif fn == 42: w(rd, f'(s64){r(rs)} < (s64){r(rt)}')
        elif fn == 43: w(rd, f'{r(rs)} < {r(rt)}')
        elif fn in (44, 45): w(rd, r(rs) if rt == 0 else f'{r(rs)} + {r(rt)}')
        elif fn in (46, 47): w(rd, f'{r(rs)} - {r(rt)}')
        elif fn in (56, 60): w(rd, f'{r(rt)} << {sa+(fn == 60)*32}')
        elif fn in (58, 62): w(rd, f'{r(rt)} >> {sa+(fn == 62)*32}')
        elif fn in (59, 63): w(rd, f'(u64)((s64){r(rt)} >> {sa+(fn == 63)*32})')
        else: bad[('SPEC', fn)] += 1; n.c = f'guest_bad(c, 0x{a:x});'
    elif op == 1:
        if rt in (0, 1, 2, 3): branch(f'(s64){r(rs)} {"<" if rt & 1 == 0 else ">="} 0', rt >> 1)
        elif rt == 24: n.wr.add(SA); n.c = f'sa = (({W(rs)} ^ {im}) & 15) * 8;'
        elif rt == 25: n.wr.add(SA); n.c = f'sa = (({W(rs)} ^ {im}) & 7) * 16;'
        else: bad[('REGIMM', rt)] += 1; n.c = f'guest_bad(c, 0x{a:x});'
    elif op in (2, 3): n.kind = 'j' if op == 2 else 'call'; n.tgt = (i & 0x3ffffff) << 2
    elif op in (4, 5, 20, 21):
        branch('1' if rs == rt and op & 1 == 0 else f'{r(rs)} {"!=" if op & 1 else "=="} {r(rt)}', op >= 20)
    elif op in (6, 7, 22, 23): branch(f'(s64){r(rs)} {"<=" if op & 1 == 0 else ">"} 0', op >= 20)
    elif op in (8, 9): w(rt, f'(u64)(s64){im}' if rs == 0 else se(f'{W(rs)} + {im}u' if im >= 0 else f'{W(rs)} - {-im}u'))
    elif op in (24, 25): w(rt, f'{r(rs)} + (u64)(s64){im}')
    elif op == 10: w(rt, f'(s64){r(rs)} < (s64){im}')
    elif op == 11: w(rt, f'{r(rs)} < (u64)(s64){im}')
    elif op in (12, 13, 14): w(rt, f'{r(rs)} {"&|^"[op-12]} 0x{i & 0xffff:x}u')
    elif op == 15: w(rt, se(f'0x{(i & 0xffff) << 16:x}u'))
    elif op in (32, 33, 35, 36, 37, 39, 55):
        w(rt, {32: 'LB', 33: 'LH', 35: 'LW', 36: 'LBU', 37: 'LHU', 39: 'LWU', 55: 'LD'}[op]+SPS(rs)+f'(m, {ea()})')
    elif op in (40, 41, 43, 63): n.c = {40: 'SB', 41: 'SH', 43: 'SW', 63: 'SD'}[op]+SPS(rs)+f'(m, {ea()}, {r(rt)});'
    elif op in (34, 38, 26, 27): w(rt, {34: 'LWL', 38: 'LWR', 26: 'LDL', 27: 'LDR'}[op]+f'(m, {ea()}, {r(rt)})')
    elif op in (42, 46, 44, 45): n.c = {42: 'SWL', 46: 'SWR', 44: 'SDL', 45: 'SDR'}[op]+f'(m, {ea()}, {r(rt)});'
    elif op == 30:
        if rt: e = ea(); wx(rt); n.c = f'{{ u32 ea = ({e}) & ~15u; r{rt} = LD(m, ea); x{rt} = LD(m, ea + 8); }}'
    elif op == 31: n.c = f'{{ u32 ea = ({ea()}) & ~15u; SD(m, ea, {r(rt)}); SD(m, ea + 8, {x(rt)}); }}'
    elif op == 49: wf(rt, f'LF{SPS(rs)}(m, {ea()})')
    elif op == 57: n.c = f'SF{SPS(rs)}(m, {ea()}, {f(rt)});'
    elif op == 54:
        if rt: n.c = f'LQV(m, {ea()}, &V[{rt}]);'
    elif op == 62: n.c = f'SQV(m, {ea()}, &V[{rt}]);'
    elif op == 16:
        if rs == 0: w(rt, f'mfc0(c, {rd})')
        elif rs == 4: n.c = f'mtc0(c, {rd}, {r(rt)});'
        elif fn == 56: n.c = 'guest_ei(c);'
        elif fn == 57: n.c = 'guest_di(c);'
        else: n.c = f'guest_bad(c, 0x{a:x});'
    elif op == 17:
        fs, fd = rd, sa
        if rs == 0: w(rt, se(f'F2U({f(fs)})'))
        elif rs == 4: wf(fs, f'U2F({W(rt)})')
        elif rs == 2: w(rt, f'{fcr(n)}')
        elif rs == 6: n.c = ';'
        elif rs == 8: n.rd.add(FC); branch('fc' if rt & 1 else '!fc', rt >> 1)
        elif rs == 20: wf(fd, f'(float)(s32)F2U({f(fs)})')
        elif rs == 16:
            A, B = f(fs), f(rt) if fn not in (5, 6, 7, 36) else ''
            acc = lambda: n.rd.add(ACC) or 'acc'
            if fn in (0, 1, 2): wf(fd, f'{A} {"+-*"[fn]} {B}')
            elif fn == 3: wf(fd, f'FDIV({A}, {B})')
            elif fn == 4: n.rd.discard(FR+fs) if fs != rt else 0; wf(fd, f'FSQRT({B})')
            elif fn == 5: wf(fd, f'fabsf({A})')
            elif fn == 6: wf(fd, A)
            elif fn == 7: wf(fd, f'-{A}')
            elif fn == 22: wf(fd, f'FDIV({A}, FSQRT({B}))')
            elif fn in (24, 25, 26): n.wr.add(ACC); n.c = f'acc = {A} {"+-*"[fn-24]} {B};'
            elif fn in (28, 29): e = acc(); wf(fd, f'{e} {"+-"[fn-28]} {A} * {B}')
            elif fn in (30, 31): e = acc(); n.wr.add(ACC); n.c = f'acc = {e} {"+-"[fn-30]} {A} * {B};'
            elif fn == 36: wf(fd, f'U2F((u32)FTOI({A}))')
            elif fn in (40, 41): wf(fd, f'{"fmaxf" if fn == 40 else "fminf"}({A}, {B})')
            elif fn in (48, 50, 52, 54): n.wr.add(FC); n.c = f'fc = {"0" if fn == 48 else A+" "+{50: "==", 52: "<", 54: "<="}[fn]+" "+B};'
            else: bad[('COP1', fn)] += 1; n.c = f'guest_bad(c, 0x{a:x});'
        else: bad[('COP1r', rs)] += 1; n.c = f'guest_bad(c, 0x{a:x});'
    elif op == 18: vu(n, i, r, w, x, wx)
    elif op == 28: mmi(n, i, r, w, x, wx)
    else: bad[('OP', op)] += 1; n.c = f'guest_bad(c, 0x{a:x});'
    if op == 0: n.wk = {0:'n',2:'n',3:'n',4:'n',6:'n',7:'n',10:(rs,rd),11:(rs,rd),12:'n',16:'h',18:'h',24:'n',25:'n',26:'n',27:'n',32:'n',33:'n',34:'n',35:'n',
        36:(rs,rt),37:(rs,rt),38:(rs,rt),39:(rs,rt),40:'n',42:'n',43:'n',44:(rs,rt),45:(rs,rt),46:(rs,rt),47:(rs,rt),63:'n'}.get(fn, 'n' if fn == 62 and sa else None)
    elif op in (8, 9, 10, 11, 15, 32, 33, 35, 36, 37): n.wk = 'n'
    elif op == 12 and not os.environ.get('NOANDIN'): n.wk = 'n'      # andi: 0..0xffff whatever the source (ANDIN; NOANDIN=1 = off)
    elif op in (24, 25, 12, 13, 14): n.wk = (rs,)
    elif op == 34: n.wk = 'n'             # lwl sign-extends; a partial lwr keeps the old upper half, so it stays 64-bit
    elif op == 16 and rs == 0 or op == 17 and rs in (0, 2) or op == 18 and rs == 2: n.wk = 'n'
    elif op == 28 and (fn, sa) in ((40, 24), (41, 18)) and 0 in (rs, rt) and fn + rt: n.wk = (rs if rt == 0 else rt,)   # the compiler's 128-bit move
    elif op == 28 and fn in (0, 24): n.wk = 'n'
    elif op == 28 and fn in (16, 18): n.wk = 'h'
    n.rd.discard(0); n.wr.discard(0); n.x.discard(0)
    return n
def fcr(n): n.rd.add(FC); return '(u64)(fc ? 0x01800001 : 0x01000001)'
def mul(n, r, rs, rt, rd, signed, p):
    t = 's' if signed else 'u'
    n.c = f'{{ {t}64 q = ({t}64)({t}32){r(rs)} * ({t}32){r(rt)}; lo{p} = (u64)(s64)(s32)q; hi{p} = (u64)((s64)q >> 32);' + (f' r{rd} = lo{p};' if rd else '') + ' }'
    n.wr |= {HI1, LO1} if p else {HI, LO}
    if rd: n.wr.add(rd)
def div(n, r, rs, rt, signed, p):
    n.wr |= {HI1, LO1} if p else {HI, LO}
    n.c = f'{"DIVS" if signed else "DIVU"}((u32){r(rs)}, (u32){r(rt)}, &lo{p}, &hi{p});'
P3 = {(8, 1): 'psubw', (8, 4): 'paddh', (8, 6): 'pcgth', (8, 7): 'pmaxh', (8, 9): 'psubb', (8, 18): 'pextlw', (8, 19): 'ppacw', (8, 22): 'pextlh',
      (8, 26): 'pextlb', (8, 27): 'ppacb', (40, 18): 'pextuw', (40, 22): 'pextuh', (40, 24): 'paddub', (40, 26): 'pextub', (40, 7): 'pminh', (8, 0): 'paddw', (40, 16): 'padduw',
      (9, 14): 'pcpyld', (9, 18): 'pand', (9, 19): 'pxor', (41, 14): 'pcpyud', (41, 18): 'por', (41, 19): 'pnor'}
P2 = {(40, 1): 'pabsw', (9, 27): 'prevh', (9, 30): 'pexew', (41, 27): 'pcpyh', (41, 30): 'pexcw'}
def mmi(n, i, r, w, x, wx):
    rs, rt, rd, sa = R(i); fn = i & 63
    q = lambda k: f'MKQ({r(k)}, {x(k)})'
    def out(e): wx(rd); n.c = f'{{ Q q = {e}; r{rd} = q.d[0]; x{rd} = q.d[1]; }}' if rd else ''
    if fn in (8, 9, 40, 41):
        k = (fn, sa)
        if k == (40, 24) and rt == 0 or k == (41, 18) and 0 in (rs, rt):      # the compiler's 128-bit move
            s = rs if rt == 0 else rt
            if rd: wx(rd); n.c = f'r{rd} = {r(s)}; x{rd} = {x(s)};'
        elif k == (40, 27): n.rd.add(SA); out(f'qfsrv({q(rs)}, {q(rt)}, sa)')
        elif k == (41, 8): n.wr |= {HI, HI1}; n.c = f'hi = {r(rs)}; hi1 = {x(rs)};'
        elif k == (41, 9): n.wr |= {LO, LO1}; n.c = f'lo = {r(rs)}; lo1 = {x(rs)};'
        elif k in P3: out(f'{P3[k]}({q(rs)}, {q(rt)})')
        elif k in P2: out(f'{P2[k]}({q(rt)})')
        else: bad[('MMI', k)] += 1; n.c = f'guest_bad(c, 0x{n.a:x});'
    elif fn in (52, 54, 55, 60, 62, 63): out({52: 'psllh', 54: 'psrlh', 55: 'psrah', 60: 'psllw', 62: 'psrlw', 63: 'psraw'}[fn]+f'({q(rt)}, {sa})')
    elif fn == 48: n.rd |= {HI, LO, HI1, LO1}; out(f'pmfhl({sa}, lo, lo1, hi, hi1)')
    elif fn in (16, 18): n.rd.add(HI1 if fn == 16 else LO1); w(rd, 'hi1' if fn == 16 else 'lo1')
    elif fn in (17, 19): n.wr.add(HI1 if fn == 17 else LO1); n.c = f'{"hi1" if fn == 17 else "lo1"} = {r(rs)};'
    elif fn == 24: mul(n, r, rs, rt, rd, True, '1')
    elif fn == 26: div(n, r, rs, rt, True, '1')
    elif fn == 0:
        n.rd |= {HI, LO}; n.wr |= {HI, LO}
        n.c = f'{{ s64 q = (s64)(s32){r(rs)} * (s32){r(rt)} + (s64)((u64)(u32)hi << 32 | (u32)lo); lo = (u64)(s64)(s32)q; hi = (u64)(q >> 32);' + (f' r{rd} = lo;' if rd else '') + ' }'
        if rd: n.wr.add(rd)
    else: bad[('MMI', fn)] += 1; n.c = f'guest_bad(c, 0x{n.a:x});'
def vu(n, i, r, w, x, wx):
    rs, rt, rd, sa = R(i); fn = i & 63
    if rs == 1: wx(rt); n.c = f'r{rt} = V[{rd}].d[0]; x{rt} = V[{rd}].d[1];' if rt else ''
    elif rs == 5: n.c = f'V[{rd}] = MKQ({r(rt)}, {x(rt)});' if rd else ''
    elif rs == 2: w(rt, f'cfc2(c, {rd})')
    elif rs == 6: n.c = f'ctc2(c, {rd}, (u32){r(rt)});'
    elif rs >= 16:
        mask = rs & 15; ft, fs, fd = rt, rd, sa; s2 = None
        if fn >= 60: s2 = sa << 2 | fn & 3
        o = {0: 'add', 4: 'sub', 8: 'madd', 12: 'msub', 16: 'max', 20: 'min', 24: 'mul'}
        m4 = f'0x{mask:x}'; bc = lambda k: f'vbc(V[{ft}], {k})'
        T = lambda d, e: f'vset(&{d}, {e}, {m4});'
        E = {'add': 'vadd({s}, {t})', 'sub': 'vsub({s}, {t})', 'mul': 'vmul({s}, {t})', 'max': 'vmax({s}, {t})', 'min': 'vmin({s}, {t})', 'madd': 'vadd(c->vacc, vmul({s}, {t}))', 'msub': 'vsub(c->vacc, vmul({s}, {t}))'}
        ex = lambda k, t: E[k].format(s=f'V[{fs}]', t=t)
        dst = f'V[{fd}]'
        if s2 is None:
            if fn < 28: e = T(dst, ex(o[fn & ~3], bc(fn & 3)))
            elif fn == 28: e = T(dst, ex('mul', 'vall(c->vq)'))
            elif fn in (32, 36): e = T(dst, ex('add' if fn == 32 else 'sub', 'vall(c->vq)'))
            elif fn in (40, 41, 42, 43, 44, 45, 47): e = T(dst, ex({40: 'add', 41: 'madd', 42: 'mul', 43: 'max', 44: 'sub', 45: 'msub', 47: 'min'}[fn], f'V[{ft}]'))
            elif fn == 46: e = f'vset(&{dst}, vsub(c->vacc, vcross(V[{fs}], V[{ft}])), 0xe);'
            else: bad[('VU', fn)] += 1; e = f'guest_bad(c, 0x{n.a:x});'
            n.c = e if fd or fn >= 48 else ''
        else:
            if s2 < 16: n.c = T('c->vacc', ex({0: 'add', 1: 'sub', 2: 'madd', 3: 'msub'}[s2 >> 2], bc(s2 & 3)))
            elif s2 < 20: n.c = T(f'V[{ft}]', f'vitof(V[{fs}], {(0, 4, 12, 15)[s2-16]})')
            elif s2 < 24: n.c = T(f'V[{ft}]', f'vftoi(V[{fs}], {(0, 4, 12, 15)[s2-20]})')
            elif s2 < 28: n.c = T('c->vacc', ex('mul', bc(s2 & 3)))
            elif s2 == 31: n.c = f'vclip(c, V[{fs}], V[{ft}].f[3]);'
            elif s2 in (40, 41, 42, 44, 45): n.c = T('c->vacc', ex({40: 'add', 41: 'madd', 42: 'mul', 44: 'sub', 45: 'msub'}[s2], f'V[{ft}]'))
            elif s2 == 46: n.c = f'vset(&c->vacc, vcross(V[{fs}], V[{ft}]), 0xe);'
            elif s2 == 47 or s2 == 59: n.c = ''
            elif s2 == 48: n.c = T(f'V[{ft}]', f'V[{fs}]')
            elif s2 == 49: n.c = T(f'V[{ft}]', f'vmr32(V[{fs}])')
            elif s2 in (56, 57, 58):
                A, B = f'V[{fs}].f[{i >> 21 & 3}]', f'V[{ft}].f[{i >> 23 & 3}]'
                n.c = 'c->vq = ' + {56: f'FDIV({A}, {B})', 57: f'FSQRT({B})', 58: f'FDIV({A}, FSQRT({B}))'}[s2] + ';'
            else: bad[('VU2', s2)] += 1; n.c = f'guest_bad(c, 0x{n.a:x});'
            if s2 >= 16 and s2 < 24 or s2 in (48, 49):
                if ft == 0: n.c = ''
    else: bad[('COP2', rs)] += 1; n.c = f'guest_bad(c, 0x{n.a:x});'

def vu_zero(i):
    """A VU instruction whose destination is vf0, kept for its flags."""
    global ZERO
    n = Ins(); n.a, n.c, n.rd, n.wr, n.x = 0, '', set(), set(), set()
    vu(n, i | 1 << 6, None, None, None, None)           # as if into vf1
    import re
    return '{ Q z = V[0]; ' + re.sub(r'^vset\(&V\[1\]', 'vset(&z', n.c) + f' c->vi[17] = vmac(z, 0x{i >> 21 & 15:x}); }}'
class Fn: pass
def build(a, size):
    g = Fn(); g.a, g.end, g.name = a, a+size, funcs.get(a, ['mid_%x' % a])[0]
    g.ins = [dec(p) for p in range(a, g.end, 4)]
    for k, n in enumerate(g.ins):
        if n.i >> 21 == 0x242 and n.i >> 11 & 31 in (16, 17):
            for q in range(k-1, max(-1, k-16), -1):
                v = g.ins[q]; fn = v.i & 63; s2 = (v.i >> 6 & 31) << 2 | fn & 3
                if v.i >> 25 == 0x25 and (fn < 48 and fn not in (16,17,18,19,20,21,22,23,29,31,43,47) or fn >= 60 and (s2 < 16 or 24 <= s2 < 29 or 32 <= s2 < 47)):
                    d = 'c->vacc' if fn >= 60 else f'V[{v.i >> 6 & 31}]'
                    if fn < 60 and not v.i >> 6 & 31:      # the result goes to vf0: the flags are all it is for
                        sv = v.i; w2 = sv & ~(31 << 6) | 0
                        t = Ins(); t.a, t.i, t.c, t.rd, t.wr, t.x = v.a, sv, '', set(), set(), set(); v.c = vu_zero(sv)
                    elif 'vmac' not in v.c: v.c += f' c->vi[17] = vmac({d}, 0x{v.i >> 21 & 15:x});'
                    break
    g.lab = {n.tgt for n in g.ins if n.kind in ('b', 'j') and n.tgt is not None and a <= n.tgt < g.end}
    g.jr = sorted(p for p in ptrs if a < p < g.end) if any(n.kind == 'jr' for n in g.ins) else []
    g.lab |= set(g.jr)
    return g
G = {a: build(a, f[1]) for a, f in funcs.items()}
for t, o in mid.items(): G[t] = build(t, G[o].end-t)
# branches that leave a function for something that is no entry: make it one
todo = [n.tgt for g in G.values() for n in g.ins if n.kind in ('b', 'j') and n.tgt not in g.lab]
todo += [g.end for g in G.values() if not (len(g.ins) > 1 and g.ins[-2].kind in ('ret', 'j', 'jr') or g.ins[-1].i == 0)]
while todo:
    t = todo.pop()
    if t in G or not BASE <= t < TEXT_END: continue
    o = owner(t)
    if o is None: continue
    G[t] = g = build(t, funcs[o][0+1]+o-t)
    todo += [n.tgt for n in g.ins if n.kind in ('b', 'j') and n.tgt not in g.lab]

ALL = frozenset(range(1, 74)); CROSS = ALL - PRIV
def edges(g):
    """Successors of every instruction index; delay slots are folded: (index of slot) runs with its branch."""
    N = len(g.ins); ix = lambda t: (t-g.a) >> 2
    out = []
    for k, n in enumerate(g.ins):
        if n.kind in ('b', 'j', 'jr', 'ret', 'bal', 'call', 'icall'):
            s = []
            if n.kind == 'b':
                s.append(ix(n.tgt) if n.tgt in g.lab else None)
                if n.cond != '1': s.append(k+2)
            elif n.kind == 'j': s.append(ix(n.tgt) if n.tgt in g.lab else None)
            elif n.kind == 'jr': s = [ix(t) for t in g.jr] + ([] if g.jr else [None])
            elif n.kind == 'ret': s = ['ret']
            else: s = [k+2]
        elif k and g.ins[k-1].kind in ('b', 'j', 'jr', 'ret', 'bal', 'call', 'icall') and n.a not in g.lab: s = []
        else: s = [k+1]
        out.append([('end' if isinstance(t, int) and t >= N else t) for t in s])
    return out
for g in G.values():
    g.succ = edges(g); g.livein = set(); g.maydef = set(); g.out = set(ABI_OUT)
    g.own = set().union(*[n.wr for n in g.ins]) & CROSS if g.ins else set()
callees = {a: set() for a in G}
for a, g in G.items():
    for k, n in enumerate(g.ins):
        if n.kind == 'call' or n.kind in ('b', 'j') and n.tgt not in g.lab: callees[a].add(n.tgt)
        if 'end' in g.succ[k] and n.kind != 'ret': callees[a].add(g.end)
    if g.name in HLE: g.succ = [[] for _ in g.succ]; g.livein = set(ABI_IN); g.own = set(ABI_OUT); callees[a] = set(); g.ishle = True
    g.icall = any(n.kind in ('icall',) or n.kind == 'jr' and not g.jr for n in g.ins)
ch = True
while ch:
    ch = False
    for a, g in G.items():
        d = set(g.own) | (set(CROSS) if False else set())
        if g.icall: d |= ABI_OUT
        for t in callees[a]:
            if t in G: d |= G[t].maydef
        if d != g.maydef: g.maydef = d; ch = True
def effect(g, n):
    """(reads, writes) of a call or an exit by tail call, seen from the caller."""
    if n == 'i': return ABI_IN, set(ABI_OUT)
    t = G.get(n)
    return (t.livein, t.maydef) if t else (ABI_IN, set(ABI_OUT))
NOTAILDEF = bool(os.environ.get('NOTAILDEF'))
LIKELY = bool(os.environ.get('LIKELY'))      # LIKELY=1 (test, off): a branch-likely's delay slot kills only on the taken path. No gain on the Vita
def live(g):
    N = len(g.ins); L = [frozenset()]*(N+3)      # live before instruction k
    exitl = frozenset(g.out & CROSS)
    for rnd in range(60):
        change = False
        for k in range(N-1, -1, -1):
            n = g.ins[k]; s = set()
            ctl = n.kind in ('b', 'j', 'jr', 'ret', 'bal', 'call', 'icall')
            parts = []
            for t in g.succ[k]:
                if t == 'ret': parts.append(exitl)
                elif t is None or t == 'end':      # a tail exit: what the callee may set comes from it (TAILDEF; NOTAILDEF=1 = off)
                    rd, wr = effect(g, g.end if t == 'end' else n.tgt if n.kind in ('b', 'j') else 'i')
                    parts.append(rd | (exitl - (frozenset() if NOTAILDEF else wr)))
                else: parts.append(L[t])
            s = set().union(*parts)
            if n.kind in ('call', 'icall'):
                rd, wr = effect(g, n.tgt if n.kind == 'call' else 'i'); s = (s - wr) | rd
            if ctl and k+1 < N:
                d = g.ins[k+1]
                if n.likely and LIKELY and n.kind == 'b' and len(parts) == 2: s = (parts[0] - d.wr) | d.rd | parts[1]    # the slot runs only when taken
                else: s = (s - d.wr) | d.rd if not n.likely else s | d.rd
            if n.kind == 'sys': s |= {2, 3, 4, 5, 6, 7, 8, 9, 10, 11}
            s = frozenset((s - n.wr) | n.rd)
            if s != L[k]: L[k] = s; change = True
        if not change: break
    return L
# WEAK (NOWEAK=1 = off): an indirect call or a native is taken to read all eight argument registers, so a callee's leftover r5..r15
# looked live after its call wherever an indirect call came later, and the callee wrote them back (~90 k stores a frame on lv8 a3).
# live2 counts only real reads: calls, indirect calls and tail exits read nothing (they still kill what they may change), returns
# want g.out. After a direct call, a register the callee may change that is outside ABI_OUT and not really read is treated as dead:
# the callee does not write it back and the caller does not reload it. A later call is then handed the caller's own stale value
# instead of the callee's leftover: both are garbage under the MIPS ABI, which compiled code never reads.
WEAK = not os.environ.get('NOWEAK')
def live2(g):
    N = len(g.ins); L = [frozenset()]*(N+3); exitl = frozenset(g.out & CROSS)
    for rnd in range(60):
        change = False
        for k in range(N-1, -1, -1):
            n = g.ins[k]; parts = []
            for t in g.succ[k]:
                if t == 'ret': parts.append(exitl)
                elif t is None or t == 'end': parts.append(exitl - (frozenset() if NOTAILDEF else effect(g, g.end if t == 'end' else n.tgt if n.kind in ('b', 'j') else 'i')[1]))
                else: parts.append(L[t])
            s = set().union(*parts)
            if n.kind in ('call', 'icall'): s -= effect(g, n.tgt if n.kind == 'call' else 'i')[1]
            if n.kind in CTL0 and k+1 < N:
                d = g.ins[k+1]
                if n.likely and LIKELY and n.kind == 'b' and len(parts) == 2: s = (parts[0] - d.wr) | d.rd | parts[1]
                else: s = (s - d.wr) | d.rd if not n.likely else s | d.rd
            if n.kind == 'sys': s |= {2, 3, 4, 5, 6, 7, 8, 9, 10, 11}
            s = frozenset((s - n.wr) | n.rd)
            if s != L[k]: L[k] = s; change = True
        if not change: break
    return L
CTL0 = ('b', 'j', 'jr', 'ret', 'bal', 'call', 'icall')
def after_call(g, k):
    """Registers live after the call at k, less the callee's leftovers nobody really reads (WEAK)."""
    a = g.L[k+2] if k+2 < len(g.ins) else frozenset()
    t = G.get(g.ins[k].tgt)
    if not WEAK or t is None: return a
    return a - ((t.maydef - KEEP) - (g.L2[k+2] if k+2 < len(g.ins) else frozenset()))
# Who can call each function from where we cannot see (the host, data pointers, lui/addiu addresses): used by NARROW and HIW.
import glob as _gl
_ht = ''.join(open(f, errors='replace').read() for f in _gl.glob(os.path.join(os.path.dirname(os.path.abspath(sys.argv[0])), '..', 'host', '*.[ch]')))
taken = {int(x, 16) for x in re.findall(r'\b0x(00[0-9a-fA-F]{6})\b', _ht)} | {int(x, 16) for x in re.findall(r'\b[OFH]_([0-9a-f]{8})\b', _ht)}
taken |= ptrs | {0x180008}      # direct j / jal targets are not taken: their callers are in G
for g in G.values():      # addresses built in registers (lui + addiu / ori)
    hi = {}
    for n in g.ins:
        op = n.i >> 26; rt = n.i >> 16 & 31; rs = n.i >> 21 & 31
        if op == 15: hi[rt] = (n.i & 0xffff) << 16
        elif op in (9, 13) and rs in hi: taken.add((hi[rs] + (s16(n.i) if op == 9 else n.i & 0xffff)) & 0xffffffff)
HCALL = {a: set() for a in G}; HTAIL = {a: set() for a in G}      # tail exits: the callee returns straight to the tailer's callers
for a, g in G.items():
    for n in g.ins:
        if n.kind == 'call' and n.tgt in G: HCALL[n.tgt].add(a)
        elif n.kind in ('b', 'j') and n.tgt not in g.lab and n.tgt in G: HTAIL[n.tgt].add(a)
    if g.end in G and ('end' in g.succ[-1] or len(g.ins) > 1 and 'end' in g.succ[-2]): HTAIL[g.end].add(a)
# NARROW (NONARROW=1 = off): return registers (r2 r3 f0-f3) are written back only where some caller really reads them (WEAK's
# live2 sees it). A function with callers out of sight (taken, wraps, natives, no known callers) gives r2, r3 and f0 (the host
# reads those); f1-f3 only if some indirect call site really reads them afterwards (checked below, the recompile stops if so).
# So a void function does not pass its caller's r2 through (r2 was live-in, often as a u64 local, wherever it might not be set).
KEEP = ABI_OUT if os.environ.get('NONARROW') else frozenset()
TAKEN_OUT = ABI_OUT if os.environ.get('NONARROW') else frozenset({2, 3, FR})
for a, g in G.items():
    g.out = set(KEEP if not (a in taken or g.name in WRAP or getattr(g, 'ishle', 0) or not (HCALL[a] | HTAIL[a])) else TAKEN_OUT)
todo = True; rounds = 0
callers = collections.defaultdict(set)
for a, cs in callees.items():
    for t in cs: callers[t].add(a)
work = set(G); 
while work:
    rounds += 1; nxt = set()
    for a in work:
        g = G[a]
        g.L = live(g); li = set(g.L[0]) & CROSS if g.name not in HLE else set(ABI_IN)
        if WEAK: g.L2 = live2(g)
        if li != g.livein: g.livein = li; nxt |= callers[a] & set(G); 
        for k, n in enumerate(g.ins):                       # what callers want back from each callee
            t, after = None, None
            if n.kind == 'call': t, after = n.tgt, after_call(g, k)
            elif n.kind in ('b', 'j') and n.tgt not in g.lab: t, after = n.tgt, g.out
            elif 'end' in g.succ[k]: t, after = g.end, g.out
            if t in G:
                w2 = G[t].out | (set(after) & CROSS & G[t].maydef)
                if w2 != G[t].out: G[t].out = w2; nxt.add(t)
    work = nxt
sys.stderr.write(f'{len(G)} functions, liveness in {rounds} rounds\n')
for _a in os.environ.get('RDBG', '').split():      # RDBG="addr ...": liveness facts of those functions (debug)
    _g = G[int(_a, 16)]; sys.stderr.write(f'{_a} {_g.name}: in {sorted(_g.livein)} out {sorted(_g.out)} taken {int(_a, 16) in taken} callers {[G[x].name for x in HCALL[int(_a, 16)]][:6]} tailers {[G[x].name for x in HTAIL[int(_a, 16)]][:4]}\n')
if WEAK:      # NARROW's assumption: after an indirect call (or an unknown jump target) nothing outside TAKEN_OUT is really read
    for g in G.values():
        for k, n in enumerate(g.ins):
            if (n.kind == 'icall' or n.kind == 'call' and n.tgt not in G) and k+2 < len(g.ins) and (g.L2[k+2] & ABI_OUT) - TAKEN_OUT:
                sys.exit(f'NARROW: {g.name} reads {sorted((g.L2[k+2] & ABI_OUT) - TAKEN_OUT)} after the indirect call at {n.a:x}')
# which registers hold a real 64-bit value where: forward per instruction, so a call passes on only what is 64-bit at that call.
# A register 64-bit anywhere in a function is a u64 local there; the others are s32 locals (read back sign-extended).
SETHL = lambda n: n.i >> 26 == 0 and n.i & 63 in (17, 19) or n.i >> 26 == 28 and (n.i & 63 in (17, 19) or n.i & 63 == 41 and (n.i >> 6 & 31) in (8, 9))
CTL = ('b', 'j', 'jr', 'ret', 'bal', 'call', 'icall')
for a, g in G.items():
    hl = any(SETHL(n) for n in g.ins)
    saves = {(n.i >> 16 & 31, n.i & 0xffff) for n in g.ins if n.i >> 26 in (63, 31) and n.i >> 21 & 31 == 29}
    for n in g.ins:     # how wide each write is: 'w', 'n', or as wide as some sources
        rest = n.i >> 26 in (55, 30) and n.i >> 21 & 31 == 29 and (n.i >> 16 & 31, n.i & 0xffff) in saves
        n.wk = None if n.wk == 'h' and hl else n.wk
        if rest: n.wk = ('r',)      # restored: as wide as the register was where it was saved
    g.inw = frozenset(); g.retw = frozenset(); g.wide = set(); g.sites = {}
def step(n, s, inw=frozenset()):
    w = set(s)
    for d in n.wr:
        if d >= 32: continue
        k = n.wk
        if k is None: w.add(d)
        elif k == 'n' or k == 'h': w.discard(d)
        elif k == ('r',):            # a callee-saved register put back: as wide as it came in
            if d in inw: w.add(d)
            else: w.discard(d)
        elif any(x in s for x in k): w.add(d)
        else: w.discard(d)
    return w
def flow(g):
    N = len(g.ins); IN = [None] * N; IN[0] = set(g.inw); wide = set(g.inw); retw = set(); sites = {}
    need = set()      # 64-bit where it is live: only these registers need u64 locals (a wide value that is dead everywhere it is wide can be s32)
    work = [0]
    while work:
        k = work.pop(); n = g.ins[k]; s = IN[k]; need |= s & g.L[k]
        if n.kind in CTL:
            t1 = step(n, s, g.inw); slot = g.ins[k+1] if k+1 < N else None
            out = step(slot, t1, g.inw) | (t1 if n.likely else set()) if slot else t1
            wide |= t1 | out          # values set in the delay slot count, even if the call then replaces them
            if n.kind in ('call', 'icall'):
                t = n.tgt if n.kind == 'call' else None
                need |= out & (G[t].livein if t in G else set(ABI_IN))
                if t in G: sites[t] = sites.get(t, frozenset()) | frozenset(out & G[t].livein); out = (out - effect(g, t)[1]) | (G[t].retw & effect(g, t)[1])
                else: out = out - set(ABI_OUT)
        else: out = step(n, s, g.inw)
        if n.kind == 'sys': out = out - {2, 3}
        wide |= out
        for t in g.succ[k]:
            if t == 'ret': retw |= out; need |= out & g.out
            elif t is None or t == 'end':
                tt = n.tgt if t is None and n.kind in ('b', 'j') else g.end if t == 'end' else None
                need |= out & ((G[tt].livein if tt in G else set(ABI_IN)) | g.out)
                if tt in G: sites[tt] = sites.get(tt, frozenset()) | frozenset(out & G[tt].livein); retw |= (out - G[tt].maydef) | G[tt].retw
                else: retw |= out
            elif isinstance(t, int) and t < N:
                if IN[t] is None or not out <= IN[t]: IN[t] = (IN[t] or set()) | out; work.append(t)
    return (wide if os.environ.get('NOWIDENEED') else need), frozenset(retw), sites      # NOWIDENEED=1: u64 wherever 64-bit at all (old)
ch = True; rnd = 0
while ch:
    ch = False; rnd += 1
    for a, g in G.items():
        if getattr(g, 'ishle', 0) or not g.ins: continue
        g.wide, retw, g.sites = flow(g)
        if retw != g.retw: g.retw = retw; ch = True
    for a, g in G.items(): g.newin = set()
    for a, g in G.items():
        for t, w in g.sites.items(): G[t].newin |= w
    for a, g in G.items():
        if frozenset(g.newin) | g.inw != g.inw: g.inw = g.inw | frozenset(g.newin); ch = True
import os
if os.environ.get('WHY'):
    roots = collections.Counter()
    for a, g in G.items():
        for k, n in enumerate(g.ins):
            for d in n.wr:
                if d < 32 and n.wk is None and not (n.i >> 26 in (55, 30) and n.i >> 21 & 31 == 29): roots[(n.i >> 26, n.i & 63 if n.i >> 26 in (0, 28) else 0, (n.i >> 6 & 31) if n.i >> 26 == 28 else 0)] += 1
    byreg = collections.Counter(k for g in G.values() for k in g.wide & {k for n in g.ins for k in n.rd | n.wr})
    sys.stderr.write('functions with each register 64-bit: ' + str(byreg.most_common(12)) + '\n')
    inw5 = [g for g in G.values() if 5 in g.inw]
    srcs = collections.Counter()
    for a, g in G.items():
        for t, w in g.sites.items():
            if 5 in w and 5 not in g.inw: srcs[g.name] += 1
    sys.stderr.write(f'{len(inw5)} functions get a1 64-bit from a caller; callers that start it: {srcs.most_common(8)}\n')
    rw = collections.Counter(G[t].name for g in G.values() for t in callees[g.a] if t in G and 2 in G[t].retw)
    sys.stderr.write(f'{sum(1 for g in G.values() if 2 in g.retw)} functions return v0 64-bit, e.g. {[g.name for g in G.values() if 2 in g.retw][:8]}\n')
    sys.stderr.write('local 64-bit roots (op, fn, reg): ' + str(roots.most_common(25)) + '\n')
sys.stderr.write(f'widths in {rnd} rounds; {sum(len(g.wide) for g in G.values())} wide registers in {sum(1 for g in G.values() if g.wide)} functions\n')

# High-word skip (NOHIW=1 = off): a 32-bit local written back to its 64-bit c->r slot takes str + asr + str. Where no reader can see
# the slot as 64 bits until it is written whole again, only the low word is stored. Readers: the callee and everything it calls (u64
# locals: g.wide; natives, wraps, indirect calls, syscalls and unknown targets: all), and, after the function returns, its callers and
# theirs (their u64 locals). A function whose callers are not all known (address taken in data or by lui/addiu, jump targets, entries,
# called from the host, wraps) keeps every high word for its callers.
HIW = not os.environ.get('NOHIW'); GPR = frozenset(k for k in CROSS if k < 32) | {29}
if HIW:
    callers, tailers = HCALL, HTAIL
    OBS_IN = {}
    for a, g in G.items():
        allr = getattr(g, 'ishle', 0) or g.name in WRAP or g.icall or any(n.kind in ('jr', 'sys', 'icall') for n in g.ins) or any(t not in G for t in callees[a])
        OBS_IN[a] = set(GPR) if allr else set(g.wide) & GPR
    OBS_OUT = {a: set(GPR) if a in taken or g.name in WRAP or getattr(g, 'ishle', 0) or not (callers[a] | tailers[a]) else set() for a, g in G.items()}
    ch = True
    while ch:
        ch = False
        for a in G:
            n0 = len(OBS_IN[a]) + len(OBS_OUT[a])
            for t in callees[a]:
                if t in G: OBS_IN[a] |= OBS_IN[t]
            for c_ in callers[a]: OBS_OUT[a] |= G[c_].wide & GPR      # they reload the slot after the call; then write their own value back whole if needed
            for c_ in tailers[a]: OBS_OUT[a] |= OBS_OUT[c_] | (G[c_].wide & GPR)
            if len(OBS_IN[a]) + len(OBS_OUT[a]) != n0: ch = True
    sys.stderr.write(f'high-word skip: {sum(1 for a in G if OBS_OUT[a] != GPR)} of {len(G)} functions with all callers known\n')
def rn(k): 
    return {HI: 'hi', LO: 'lo', HI1: 'hi1', LO1: 'lo1', SA: 'sa', ACC: 'acc', FC: 'fc'}.get(k) or (f'f{k-FR}' if k >= FR else f'r{k}')
def cn(k):
    return {HI: 'c->hi', LO: 'c->lo', HI1: 'c->hi1', LO1: 'c->lo1', SA: 'c->sa', ACC: 'c->acc', FC: 'c->fc'}.get(k) or (f'c->f[{k-FR}]' if k >= FR else f'c->r[{k}].d[0]')
def flush(ks, xs, low=()): return ''.join((f'c->r[{k}].w[0] = (u32){rn(k)}; ' if k in low else f'{cn(k)} = {rn(k)}; ') + (f'c->r[{k}].d[1] = x{k}; ' if k in xs else '') for k in sorted(ks))
def load(ks, xs): return ''.join(f'{rn(k)} = {cn(k)}; ' + (f'x{k} = c->r[{k}].d[1]; ' if k in xs else '') for k in sorted(ks))
# Callee-saved registers are C locals here (PRIV, never cross a call), so the prologue's saves of them store the locals' zero start
# values and the epilogue's restores load into dead locals. Drop saves to r29 slots of PRIV registers not yet written (straight-line
# entry code only) and r29 loads into PRIV registers that are dead afterwards. Only the stack slots' contents change (zeros -> stale).
SAVED = [0, 0]
def savedrop(g, inslot):
    written = set()
    for k, n in enumerate(g.ins):
        if k and n.a in g.lab: written = None
        op, base, rt = n.i >> 26, n.i >> 21 & 31, n.i >> 16 & 31
        if op in (57, 49): rt += FR      # swc1 / lwc1 (FSAVEDROP=1 at ./re.sh, off: no gain on the Vita): the float registers f20-f31 are PRIV too
        if base == 29 and rt in PRIV and rt not in (0, 29) and n.c and (op not in (57, 49) or os.environ.get('FSAVEDROP')):
            if written is not None and op in (63, 31, 43, 57) and rt not in written: n.c = ''; SAVED[0] += 1
            elif op in (55, 30, 35, 49):
                dead = g.ins[k-1].kind == 'ret' if k in inslot else rt not in g.L[k+1]
                if dead: n.c = ''; SAVED[1] += 1
        if written is not None: written |= n.wr
def emit(g):
    if g.name in WRAP:
        b = emit_(g).replace(f'void F_{g.a:08x}(', f'void O_{g.a:08x}(', 1)
        return b + f'void H_{g.name}(CPU *restrict c, u8 *restrict m);\nvoid F_{g.a:08x}(CPU *restrict c, u8 *restrict m) {{ H_{g.name}(c, m); }}\n'
    return emit_(g)
def emit_(g):
    if g.name in HLE: return f'/* {g.name} */\nvoid H_{g.name}(CPU *restrict c, u8 *restrict m);\nvoid F_{g.a:08x}(CPU *restrict c, u8 *restrict m) {{ H_{g.name}(c, m); }}\n'
    regs = set().union(*[n.rd | n.wr for n in g.ins]) | {29}; xs = set().union(*[n.x for n in g.ins])
    callregs = set()
    for k, n in enumerate(g.ins):
        if n.kind == 'call': callregs |= set(effect(g, n.tgt)[0])
    useV = any('V[' in n.c for n in g.ins)
    o = [f'/* {g.name} */', f'void F_{g.a:08x}(CPU *restrict c, u8 *restrict m) {{', f'  ENTER({IDX[g.a]});']
    N = len(g.ins)
    rset = {k for k in regs if k < 32 and k}; fset = {k for k in regs if FR <= k < FR+32}
    wd = sorted(k for k in rset if k in g.wide); nw = sorted(k for k in rset if k not in g.wide)
    if wd: o.append('  u64 ' + ', '.join(f'r{k} = 0' for k in wd) + ';')
    if nw: o.append('  s32 ' + ', '.join(f'r{k} = 0' for k in nw) + ';')
    if xs: o.append('  u64 ' + ', '.join(f'x{k} = 0' for k in sorted(xs)) + ';')
    if fset: o.append('  float ' + ', '.join(f'f{k-FR} = 0' for k in sorted(fset)) + ';')
    if regs & {HI, LO, HI1, LO1, SA}: o.append('  u64 hi = 0, lo = 0, hi1 = 0, lo1 = 0; u32 sa = 0;')
    if ACC in regs: o.append('  float acc = 0;')
    if FC in regs: o.append('  int fc = 0;')
    if useV: o.append('  Q *const V = c->vf;')
    o.append('  r29 = c->r[29].d[0]; ' + ('r28 = GP; ' if 28 in regs else '') + load((g.L[0] | g.livein) & regs & CROSS, xs))
    spw = any(29 in n.wr for n in g.ins)
    # SPLOW (NOSPLOW=1 = off): every reader of the r29 slot takes 32 bits (generated code: s32 locals; host: (u32)), so only its low word is stored
    sp = 'c->r[29].d[0] = r29; ' if os.environ.get('NOSPLOW') else 'c->r[29].w[0] = (u32)r29; '
    def lowfor(t): return frozenset() if not HIW or t not in G else frozenset(k for k in GPR if k not in g.wide and k not in OBS_IN[t] and k not in OBS_OUT[g.a] and k not in xs)
    lowret = frozenset() if not HIW else frozenset(k for k in GPR if k not in g.wide and k not in OBS_OUT[g.a] and k not in xs)
    def spf(t): return 'c->r[29].w[0] = (u32)r29; ' if 29 in lowfor(t) else sp
    wr = set().union(*[n.wr for n in g.ins])
    def arg(t):
        ks = effect(g, t)[0] & regs & CROSS
        return flush(ks & wr_or_called, xs, lowfor(t)) + spf(t)
    wr_or_called = set(wr)
    for n in g.ins:
        if n.kind in ('call', 'icall'): wr_or_called |= effect(g, n.tgt if n.kind == 'call' else 'i')[1]
    wr_or_called &= regs
    ret = lambda: flush(g.out & CROSS & regs & wr_or_called, xs, lowret) + 'return;'
    def callto(t, a):
        if t in G: return f'F_{t:08x}(c, m);'
        return f'guest_call(c, m, 0x{t:x});'
    def tail(t): return '{ ' + flush((effect(g, t)[0] | (g.out & CROSS)) & regs & wr_or_called & CROSS, xs, lowfor(t) & lowret) + spf(t) + callto(t, 0) + ' return; }'
    def back(t, k):
        ks = effect(g, t)[1] & regs & CROSS
        if k+2 < N: ks &= after_call(g, k) if t != 'i' else g.L[k+2]
        return load(ks, xs)
    slot = lambda k: g.ins[k+1].c if k+1 < N and g.ins[k+1].kind == '' else ''
    inslot = {k+1 for k, n in enumerate(g.ins) if n.kind in ('b', 'j', 'jr', 'ret', 'bal', 'call', 'icall')}
    if not os.environ.get('NOSAVEDROP'): savedrop(g, inslot)
    k = 0
    def go(t): return f'goto L_{t:x};' if t in g.lab else tail(t)
    tick = lambda n: 'TICK(c); ' if n.tgt in g.lab and n.tgt <= n.a else ''
    while k < N:
        n = g.ins[k]
        if n.a in g.lab: o.append(f' L_{n.a:x}:;')
        K = n.kind
        if K == '': o.append('  '+n.c) if n.c else 0; k += 1; continue
        if K == 'sys': o.append(f'  {flush({2,3,4,5,6,7,8,9,10,11} & regs, xs)}guest_syscall(c, m); ' + load({2, 3} & regs, xs)); k += 1; continue
        d = slot(k)
        if K == 'b':
            if n.cond == '1': o.append(f'  {d} {tick(n)}{go(n.tgt)}')
            elif n.likely: o.append(f'  if ({n.cond}) {{ {d} {tick(n)}{go(n.tgt)} }}')
            elif d: o.append(f'  {{ int t = {n.cond}; {d} if (t) {{ {tick(n)}{go(n.tgt)} }} }}')
            else: o.append(f'  if ({n.cond}) {{ {tick(n)}{go(n.tgt)} }}')
        elif K == 'j': o.append(f'  {d} {tick(n)}{go(n.tgt)}')
        elif K == 'ret': o.append(f'  {d} {ret()}')
        elif K == 'jr':
            o.append(f'  {{ u32 t = {n.cond}; {d} ')
            if g.jr: o.append('  switch (t) { ' + ' '.join(f'case 0x{t:x}: goto L_{t:x};' for t in g.jr) + f' default: guest_bad(c, 0x{n.a:x}); return; }} }}')
            else: o.append('  ' + flush((ABI_IN | g.out) & regs & wr_or_called & CROSS, xs) + sp + 'guest_call(c, m, t); return; }')
        elif K == 'call': o.append(f'  {d} {arg(n.tgt)}{callto(n.tgt, n.a)} {back(n.tgt, k)}')
        elif K == 'icall': o.append(f'  {{ u32 t = {n.cond}; {d} {arg("i")}guest_call(c, m, t); {back("i", k)}}}')
        # a delay slot that is also a branch target: its own copy for those who jump there
        if k+1 < N and g.ins[k+1].a in g.lab:
            if K in ('b', 'call', 'icall') and n.cond != '1': o.append(f'  goto S_{n.a:x};')
            o.append(f' L_{g.ins[k+1].a:x}:; {slot(k)}\n S_{n.a:x}:;')
        k += 2
    if 'end' in g.succ[N-1] or N > 1 and 'end' in g.succ[N-2]: o.append('  ' + tail(g.end))
    o.append('}\n')
    t = '\n'.join(o)
    if useV: t = vloc(t)
    return t.replace('return;', 'LEAVE; return;')
# VU0 registers in C locals (vloc): in a function that calls nothing and touches the CPU struct only through the known helpers, each
# vf register it names is loaded once at entry and stored at each return (and around guest_tick), so GCC keeps it in a NEON register.
VSAFE = re.compile(r'c->(r|f|vi)\[|c->(hi1?|lo1?|sa|acc|fc|vq|vacc|vf)\b|cfc2\(c, |ctc2\(c, |vclip\(c, |TICK\(c\)|CPU \*restrict c')
def vloc(t):
    if re.search(r'\bF_[0-9a-f]{8}\(c|guest_|H_', t.split('{', 1)[1]): return t
    if re.search(r'\bc\b', VSAFE.sub('', t)): return t
    ks = sorted({int(k) for k in re.findall(r'\bV\[(\d+)\]', t)}); acc = 'c->vacc' in t
    t = re.sub(r'LQV\(m, (.*?), &V\[(\d+)\]\);', r'v\2 = LQR(m, \1);', t)
    t = re.sub(r'SQV\(m, (.*?), &V\[(\d+)\]\);', r'SQR(m, \1, v\2);', t)
    t = re.sub(r'\bV\[(\d+)\]', r'v\1', t).replace('c->vacc', 'vacc')
    wr = sorted({int(a or b) for a, b in re.findall(r'&v(\d+)\b|\bv(\d+) = ', t)} - {0}); wacc = acc and re.search(r'&vacc\b|\bvacc = ', t)
    wb = ''.join(f'V[{k}] = v{k}; ' for k in wr) + ('c->vacc = vacc; ' if wacc else '')
    rl = ''.join(f'v{k} = V[{k}]; ' for k in ks) + ('vacc = c->vacc; ' if acc else '')
    t = t.replace('return;', wb + 'return;').replace('TICK(c);', f'{{ if (__builtin_expect(--g_tick < 0, 0)) {{ {wb}guest_tick(c); {rl}}} }}')
    decl = '  Q *const V = c->vf;' + (' Q ' + ', '.join(f'v{k} = V[{k}]' for k in ks) + ';' if ks else '') + (' Q vacc = c->vacc;' if acc else '')
    return t.replace('  Q *const V = c->vf;', decl, 1)
A = sorted(G); IDX = {a: i for i, a in enumerate(A)}; NF = 64; per = (len(A)+NF-1)//NF
with open(f'{OUT}/funcs.h', 'w') as h:
    h.write('#include "cpu.h"\n' + ''.join(f'void F_{a:08x}(CPU *restrict c, u8 *restrict m);\n' for a in A))
for q in range(NF):
    with open(f'{OUT}/g{q:02}.c', 'w') as h:
        h.write('#include "funcs.h"\n' + '\n'.join(emit(G[a]) for a in A[q*per:(q+1)*per]))
with open(f'{OUT}/table.c', 'w') as h:
    h.write('#include "funcs.h"\nconst FnEnt g_fn[] = {\n' + ''.join(f'{{0x{a:x}, F_{a:08x}, "{G[a].name}"}},\n' for a in A) + f'}};\nconst int g_nfn = {len(A)};\n')
print('unsupported:', dict(bad))
sys.stderr.write(f'save drop: {SAVED[0]} saves, {SAVED[1]} restores removed\n')
