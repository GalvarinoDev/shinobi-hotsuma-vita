"""Bubble and LiveArea images from your own pictures, for personal builds only (box art is the publisher's: never ship it).
usage: python3 -I tools/art.py <cover image> <poster image> [start-up image]   -> sce_sys_local/ (mk.sh uses it instead of sce_sys/ when present)
Crops are fractions of each picture (left, top, right, bottom), picked for the US cover and the 2002 magazine ad; change them to taste."""
import os, sys
from PIL import Image

ICON = (0.20, 0.03, 0.80, 0.51)      # cover: the masked face and scarf, square
GATE = (0.22, 0.62, 0.78, 0.86)      # cover: the gold logo, about 280:158
BG = (0.035, 0.22, 0.965, 0.59)      # poster: the fight scene, about 840:500
GATE3 = (0.0, 0.20, 1.0, 0.76)      # optional start-up picture: the logo band of the square moon art

def cut(im, box, size):
    w, h = im.size; l, t, r, b = box[0] * w, box[1] * h, box[2] * w, box[3] * h
    want = size[0] / size[1]; cw, ch = r - l, b - t     # grow the shorter side around the centre to the target shape
    if cw / ch > want: d = cw / want - ch; t, b = t - d / 2, b + d / 2
    else: d = ch * want - cw; l, r = l - d / 2, r + d / 2
    return im.crop((max(0, int(l)), max(0, int(t)), min(w, int(r)), min(h, int(b)))).resize(size, Image.LANCZOS)

def save(im, path):     # the Vita wants 8-bit palette PNGs
    os.makedirs(os.path.dirname(path), exist_ok=True); im.convert('RGB').quantize(256, method=Image.Quantize.MEDIANCUT, dither=Image.Dither.FLOYDSTEINBERG).save(path, optimize=True)

cover, poster = (Image.open(p).convert('RGB') for p in sys.argv[1:3])
root = os.path.join(os.path.dirname(os.path.abspath(sys.argv[0])), '..', 'sce_sys_local')
save(cut(cover, ICON, (128, 128)), os.path.join(root, 'icon0.png'))
gate = (cut(Image.open(sys.argv[3]).convert('RGB'), GATE3, (280, 158)) if len(sys.argv) > 3 else cut(cover, GATE, (280, 158)))
save(gate, os.path.join(root, 'livearea/contents/startup.png'))
save(cut(poster, BG, (840, 500)), os.path.join(root, 'livearea/contents/bg.png'))
print('written to', os.path.normpath(root))
