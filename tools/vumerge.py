import sys, os, struct
# Merge VUDUMP=1 image dumps into vu/: vumerge.py <vu dir> <dumped vuimg_*.bin ...>
# New image: copied. Known image: entry and jump-register maps OR-ed (code past the image's end differs between dumps and is ignored).
N = 4 + 0x1000 * 4
d = sys.argv[1]
for f in sys.argv[2:]:
    b = open(f, 'rb').read(); t = os.path.join(d, os.path.basename(f))
    assert len(b) == N + 0x1000, f
    if not os.path.exists(t):
        open(t, 'wb').write(b); print('new', os.path.basename(f)); continue
    a = bytearray(open(t, 'rb').read()); n = struct.unpack_from('<I', a)[0]
    if struct.unpack_from('<I', b)[0] != n or a[4:4 + n * 8] != b[4:4 + n * 8]: print('CODE DIFFERS, skipped', f); continue
    k = sum(1 for i in range(N, N + 0x1000) if b[i] and not a[i])
    for i in range(N, N + 0x1000): a[i] |= b[i]
    open(t, 'wb').write(a); print('merged', os.path.basename(f), k, 'new entry/jr marks')
