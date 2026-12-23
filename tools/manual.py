"""Your own scanned instruction booklet -> the Vita's LiveArea manual (sce_sys_local/manual/001.png..; personal builds only, never shipped).
   Usage: python3 -I tools/manual.py <booklet.pdf>. Pages: 544 wide (the size for scanned paper manuals), height 480-960, 256 colours,
   600 KiB or less each, numbered with no gaps (the same rules as the Daggerfall Vita port's pack_vpk.py)."""
import os, subprocess, sys, tempfile
from PIL import Image
pdf = sys.argv[1]; out = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'sce_sys_local', 'manual'); os.makedirs(out, exist_ok=True)
for f in os.listdir(out): os.remove(os.path.join(out, f))
with tempfile.TemporaryDirectory() as t:
    subprocess.run(['pdftoppm', '-r', '72', '-png', pdf, os.path.join(t, 'p')], check=True)
    pages = sorted(os.listdir(t), key=lambda f: int(f[2:-4]))
    for n, f in enumerate(pages, 1):
        im = Image.open(os.path.join(t, f)).convert('RGB')
        im = im.resize((544, max(480, min(960, round(im.height * 544 / im.width)))), Image.LANCZOS)
        d = os.path.join(out, '%03d.png' % n); im.quantize(256).save(d, 'PNG', optimize=True)
        assert os.path.getsize(d) <= 600 << 10, 'page over 600 KiB: ' + d
print(len(pages), 'pages ->', os.path.normpath(out))
