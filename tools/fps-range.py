#!/usr/bin/env python3
"""Pictures per second of game time between two game frames, from the "-- gs frame N" lines (one every 120 pictures): fps-range.py A B log..."""
import re, sys
a, b = int(sys.argv[1]), int(sys.argv[2])
for f in sys.argv[3:]:
    fr = [int(x) for x in re.findall(r'-- gs frame (\d+):', open(f, errors='replace').read())]; fr = [x for x in fr if a <= x <= b]
    print(f'{f}: {(len(fr) - 1) * 120 * 60 / (fr[-1] - fr[0]):.1f} FPS over frames {fr[0]}-{fr[-1]}' if len(fr) > 1 else f'{f}: no data')
