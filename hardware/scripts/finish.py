#!/usr/bin/env python3
"""Production files for one revision: JLCPCB gerbers/drill zip, CPL and preview image.

    python3 finish.py B        # -> ../rev-B/jlcpcb/*, ../rev-B/preview.png

Run build_rev<X>.py first. The BOM (rev-<X>/jlcpcb/*-BOM-JLCPCB.csv) is kept by hand.
Needs kicad-cli (KiCad 7), rsvg-convert and Pillow.
"""
import csv, os, shutil, subprocess, sys, tempfile, zipfile
import pcbnew
from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
rev = sys.argv[1].upper() if len(sys.argv) > 1 else 'B'
base = f'HAN-XIAO-C6-rev{rev}'
revdir = os.path.join(HERE, f'../rev-{rev}')
board = os.path.join(revdir, base + '.kicad_pcb')
out = os.path.join(revdir, 'jlcpcb')
os.makedirs(out, exist_ok=True)

# Through-hole parts whose footprint origin is a pin: give JLCPCB the body centre instead
BODY_CENTRE = {'B': ['J1']}

with tempfile.TemporaryDirectory() as tmp:
    g = os.path.join(tmp, 'g')
    os.makedirs(g)
    layers = 'F.Cu,B.Cu,F.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts'
    subprocess.run(['kicad-cli', 'pcb', 'export', 'gerbers', '-l', layers, '--subtract-soldermask',
                    '-o', g + '/', board], check=True, capture_output=True)
    subprocess.run(['kicad-cli', 'pcb', 'export', 'drill', '--excellon-separate-th', '-o', g + '/', board],
                   check=True, capture_output=True)
    with zipfile.ZipFile(os.path.join(out, f'{base}-JLCPCB-gerbers.zip'), 'w', zipfile.ZIP_DEFLATED) as z:
        for f in sorted(os.listdir(g)):
            z.write(os.path.join(g, f), f)

    # Preview: top (copper, mask, silk) above bottom (copper, silk)
    imgs = []
    for name, lay in (('top', 'F.Cu,F.Mask,F.SilkS,Edge.Cuts'), ('bot', 'B.Cu,B.SilkS,Edge.Cuts')):
        svg = os.path.join(tmp, name + '.svg')
        png = os.path.join(tmp, name + '.png')
        subprocess.run(['kicad-cli', 'pcb', 'export', 'svg', '--page-size-mode', '2', '--exclude-drawing-sheet',
                        '-l', lay, '-o', svg, board], check=True, capture_output=True)
        subprocess.run(['rsvg-convert', '-b', 'white', '-w', '1400', svg, '-o', png], check=True)
        imgs.append(Image.open(png).convert('RGB'))
    a, b = imgs
    c = Image.new('RGB', (max(a.width, b.width), a.height + b.height + 20), 'white')
    c.paste(a, (0, 0)); c.paste(b, (0, a.height + 20))
    c.save(os.path.join(revdir, 'preview.png'))

# CPL (positions as JLCPCB wants them: mm, Y up, top side)
brd = pcbnew.LoadBoard(board)
rows = []
def refkey(f):
    r = f.GetReference()
    return (r.rstrip('0123456789'), int(''.join(ch for ch in r if ch.isdigit()) or 0))
for f in sorted(brd.GetFootprints(), key=refkey):
    r = f.GetReference()
    if r.startswith(('H', 'TP', 'JP')):
        continue                                    # holes, test points, solder jumpers: not assembled
    p = f.GetPosition()
    x, y = p.x / 1e6, p.y / 1e6
    if r in BODY_CENTRE.get(rev, []):
        bb = f.GetCourtyard(pcbnew.F_CrtYd).BBox()
        x, y = (bb.GetX() + bb.GetRight()) / 2e6, (bb.GetY() + bb.GetBottom()) / 2e6
    rows.append([r, f'{x:.3f}mm', f'{-y:.3f}mm', 'Top', f'{f.GetOrientationDegrees() % 360:g}'])
with open(os.path.join(out, f'{base}-CPL-JLCPCB.csv'), 'w', newline='') as fh:
    w = csv.writer(fh)
    w.writerow(['Designator', 'Mid X', 'Mid Y', 'Layer', 'Rotation'])
    w.writerows(rows)
print('done:', out)
