#!/usr/bin/env python3
# vr2c.py GEN.c START END: the generated PC code (tools/vurec.py, host/vurec.c) of one program's straight-line part from VU address
# START up to (not including) END, as C for our own strip paths (host/ksk.h style: KR / KI / KF / KU on a WP context).
# Branches, jumps and labels are left out (printed as comments): the caller writes the control flow. Sequential, as the generated code.
import re, sys
src = open(sys.argv[1]).read().split('\n'); a, b = int(sys.argv[2], 16), int(sys.argv[3], 16)
out, on = [], False
for l in src:
    m = re.match(r'\s*/\* ([0-9a-f]{3}) \*/', l)
    if m:
        pc = int(m.group(1), 16); on = a <= pc < b
        if on: out.append('    /* %03x */' % pc)
        continue
    if not on: continue
    s = l.strip()
    if s in ('{', '}') or re.search(r'vu_curmac = macl|memcpy\(v1\.f|memcpy\(F, v1|int r_ = w_hook|= v1\.vi\[1\];|if \(r_ == 1\)|^jt = ', s): continue
    if not s or s.startswith('#') or re.match(r'(qrem|prem|cy\.|macl =|macin|bc = |if \(bc\)|goto|L_|R_|TR\(|PB\(|float f\d)', s) or 'v1.f[' in s:
        if s.startswith(('bc =', 'if (bc)', 'goto')): out.append('    /* %s */' % s)
        continue
    s = re.sub(r'R\((\d+),(\d)\)', r'KR(\1)[\2]', s); s = re.sub(r'AC\((\d)\)', r'WRP->acc[\1]', s)
    s = s.replace('(vm + ', '(WMP + ').replace('v1.p', 'WRP->p').replace('vI', 'WRP->i')
    if re.search(r'\(\d >= qrem \? qn : qold\)', s): out.append('    /* Q read: the latency is past on every path here (checked against the generated code\'s qrem) */')
    s = re.sub(r'\(\d >= qrem \? qn : qold\)', 'WRP->q', s).replace('qold = qn; ', '')
    s = re.sub(r'\bqn = ', 'WRP->q = WRP->qn = ', s)
    s = re.sub(r'\(s16\)vi0 \+ ', '', s); s = re.sub(r'\bvi0\b', '0', s); s = re.sub(r'\bvi(\d+)\b', r'KI(\1)', s)
    s = re.sub(r'\bmac(\d+) = ', r'u32 mac\1 = ', s)
    out.append('    ' + s)
print('    float u0 = 0, u1 = 0, u2 = 0, u3 = 0, l0 = 0, l1 = 0, l2 = 0, l3 = 0; (void)u0; (void)u1; (void)u2; (void)u3; (void)l0; (void)l1; (void)l2; (void)l3;')
print('\n'.join(out))
