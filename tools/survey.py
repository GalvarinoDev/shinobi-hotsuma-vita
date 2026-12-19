"""Survey of a PS2 ELF with symbols: functions, sizes, and awkward instructions. python3 -I survey.py ELF"""
import struct, sys, collections
d = open(sys.argv[1], 'rb').read()
shoff, = struct.unpack_from('<I', d, 32); n, = struct.unpack_from('<H', d, 48)
S = [struct.unpack_from('<10I', d, shoff + 40*i) for i in range(n)]
sym = next(s for s in S if s[1] == 2); strt = S[sym[6]]; main = next(s for s in S if s[3] == 0x180000)
def nm(o):
    o += strt[4]; return d[o:d.index(b'\0', o)].decode('latin1')
F = {}; files = []
for o in range(sym[4], sym[4]+sym[5], 16):
    na, v, sz, inf, oth, shn = struct.unpack_from('<IIIBBH', d, o)
    if inf & 15 == 2 and sz: F.setdefault(v, (nm(na), sz))
    if inf & 15 == 4: files.append(nm(na))
def w(a): return struct.unpack_from('<I', d, a-main[3]+main[4])[0]
C = collections.Counter(); who = collections.defaultdict(set); lib = collections.Counter(); bytes_ = collections.Counter()
PRE = {'sce': 'Sony', 'ADX': 'CRI', 'SJ': 'CRI', 'MWP': 'CRI', 'mwPly': 'CRI', 'SFD': 'CRI', 'SFL': 'CRI', 'MPV': 'CRI', 'CVFS': 'CRI', 'cvFs': 'CRI', 'SFX': 'CRI', 'DCT': 'CRI', 'SFTIM': 'CRI', 'SFBUF':'CRI', 'LSC':'CRI', 'DTX':'CRI','UTY':'CRI','SVM':'CRI','ROFS':'CRI','rofs':'CRI', 'sfd':'CRI','mpv':'CRI','adx':'CRI', 'M2':'CRI','nl':'nl*','nj':'nj*','nj':'Ninja','_nj':'Ninja','nu':'nu*'}
tot = 0
for a, (name, sz) in F.items():
    if not 0x180000 <= a < 0x482780: continue
    k = next((v for p, v in PRE.items() if name.startswith(p)), 'C++ (mangled)' if '__F' in name or '__' in name[1:] else 'C/other')
    lib[k] += 1; bytes_[k] += sz; tot += sz
    for p in range(a, a+sz & ~3, 4):
        i = w(p); op = i >> 26; fn = i & 63; C['all'] += 1
        t = None
        if op == 18: t = 'COP2 (VU0)'
        elif op in (54, 62): t = 'lqc2/sqc2'
        elif op == 28: t = 'MMI' if fn in (8,9,0x28,0x29) else 'MMI mult etc'
        elif op in (30, 31): t = 'lq/sq'
        elif op in (55, 63): t = 'ld/sd'
        elif op in (24,25) or op == 0 and fn in (44,45,46,47,56,58,59,60,62,63,20,22,23): t = '64-bit alu'
        elif op == 17: t = 'FPU'
        elif op == 0 and fn == 9: t = 'indirect call'
        elif op == 0 and fn == 8 and (i >> 21 & 31) != 31: t = 'switch jump'
        if t: C[t] += 1; who[t].add(name)
print('functions with size', len(F), 'code bytes', tot, 'source files', len(files))
for k, v in bytes_.most_common(): print(f'  {k:16} {lib[k]:6} funcs {v:8} bytes {100*v/tot:5.1f}%')
for k, v in C.most_common(): print(f'  {k:16} {v:8} {100*v/C["all"]:5.1f}% in {len(who[k])} funcs')
print('biggest:', [(s, x) for x, s in sorted(F.values(), key=lambda t: -t[1])[:30]])
print('files:', files[:20], '...')
print('sample:', [x for x, _ in list(F.values())[::350]])
open(sys.argv[2], 'w').write(''.join(f'{a:08x} {s:6} {x}\n' for a, (x, s) in sorted(F.items()))) if len(sys.argv) > 2 else None
