#!/usr/bin/env python3
"""Code layout for the Vita build: the game functions that run every frame next to each other (fewer cache lines and pages of the 12 MB text).
usage: order.py <counts dir: AREA-RUN.txt files, a line per function: address (8 hex digits) and calls> <nm -nS of a Vita elf> [min calls per 4000 frames]  > order.ld   (ld --section-ordering-file; needs -ffunction-sections)
Greedy: hottest first, by calls summed over the areas (each area's counts scaled to its own total). Prints the sizes on stderr."""
import glob, sys, re
d, nm = sys.argv[1:3]; lim = int(sys.argv[3]) if len(sys.argv) > 3 else 1000
peak, tot = {}, {}
for p in sorted(glob.glob(d + '/*-*.txt')):
    c = {a: int(n) for a, n in (l.split() for l in open(p))}; s = sum(c.values())
    for a, n in c.items(): peak[a] = max(peak.get(a, 0), n); tot[a] = tot.get(a, 0) + n / s
size, addr = {}, {}
for l in open(nm):
    f = l.split()
    if len(f) == 4 and re.fullmatch(r'[FOH]_\w+', f[3]): size[f[3]] = int(f[1], 16); addr[f[3]] = int(f[0], 16)
hot = sorted((a for a in peak if peak[a] >= lim), key=lambda a: -tot[a])
names = [n for a in hot for n in ('F_' + a, 'O_' + a) if n in size]
pg = {p for n in names for p in range(addr[n] >> 12, (addr[n] + size[n] >> 12) + 1)}
b = sum(size[n] for n in names); print(f'{len(hot)} hot functions, {len(names)} in the elf, {b} bytes ({b >> 12} pages); now spread over {len(pg)} pages of 4 KB', file=sys.stderr)
print('.text : {'); [print(f' *(.text.{n})') for n in names]; print('}')
