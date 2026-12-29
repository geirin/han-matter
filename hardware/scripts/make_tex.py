"""Board top texture for render3d.py: soldermask, copper, HASL pads, silkscreen, holes."""
import subprocess, os
import numpy as np
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
W_DIR = os.path.join(HERE, 'out/tex')
BOARD = os.path.join(HERE, '../rev-B/HAN-XIAO-C6-revB.kicad_pcb')
os.makedirs(W_DIR, exist_ok=True)

def svg(name, layers, extra=()):
    out = f'{W_DIR}/{name}.svg'
    subprocess.run(['kicad-cli', 'pcb', 'export', 'svg', '--black-and-white', '--page-size-mode', '2',
                    '--exclude-drawing-sheet', *extra, '-l', layers, '-o', out, BOARD],
                   check=True, capture_output=True)
    subprocess.run(['rsvg-convert', '-b', 'white', '-w', '3440', out, '-o', out[:-4] + '.png'], check=True)
    return np.array(Image.open(out[:-4] + '.png').convert('L')) < 128

e = svg('edge', 'Edge.Cuts')
cu = svg('cu', 'F.Cu,Edge.Cuts')
cun = svg('cu_nodrill', 'F.Cu,Edge.Cuts', ('--drill-shape-opt', '0'))
mask = svg('mask', 'F.Mask,Edge.Cuts')
silk = svg('silk', 'F.SilkS,Edge.Cuts')
ys, xs = np.nonzero(e)
x0, x1, y0, y1 = xs.min(), xs.max(), ys.min(), ys.max()
crop = lambda a: a[y0:y1 + 1, x0:x1 + 1].copy()
cu, cun, mask, silk, edge = map(crop, (cu, cun, mask, silk, e))
for a in (cu, cun, mask, silk):
    a[edge] = False
img = np.zeros(cu.shape + (3,), np.uint8)
img[:] = (22, 92, 48)
img[cun & ~mask] = (38, 122, 62)
img[mask & ~cun] = (196, 178, 128)
img[mask & cun] = (206, 206, 210)
img[silk & ~mask] = (240, 240, 236)
img[cun & ~cu] = (20, 20, 20)
sx, sy = (x1 - x0) / 86, (y1 - y0) / 28
yy, xx = np.mgrid[0:img.shape[0], 0:img.shape[1]]
for cx, cy in [(31.8, 3.8), (66.3, 4.0)]:
    img[((xx / sx - cx) ** 2 + (yy / sy - cy) ** 2) < 1.6 ** 2] = (20, 20, 20)
Image.fromarray(img).save(os.path.join(W_DIR, 'top_tex.png'))
print('texture', img.shape)
