# Usage: slice.py ISO SECTORS_TXT OUT  -- keep only the disc sectors a recorded run read (lines "lsn count"),
# plus a margin after each read, so a run on the Vita needs a few MB instead of the whole disc.
import struct, sys
iso, rec, out = sys.argv[1:4]
want = set()
for line in open(rec):
    l, n = map(int, line.split())
    want.update(range(l, l + n + 64))
want = sorted(want)
with open(iso, 'rb') as f, open(out, 'wb') as o:
    f.seek(0, 2); last = f.tell() // 2048; want = [s for s in want if s < last]
    o.write(b'SLC1' + struct.pack('<I', len(want)) + struct.pack(f'<{len(want)}I', *want))
    for s in want:
        f.seek(s * 2048); o.write(f.read(2048))
print(len(want), 'sectors')
