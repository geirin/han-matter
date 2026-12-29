import sys, os, math
import numpy as np
import pyvista as pv
import vtk
import pcbnew

HERE = os.path.dirname(os.path.abspath(__file__))
S = os.path.join(HERE, 'out')                      # textures and renders (ignored by git)
# KiCad 7 3D models (package kicad-packages3d). macOS: .../KiCad.app/Contents/SharedSupport/3dmodels
MODELS = os.environ.get('KICAD_3DMODELS', '/usr/share/kicad/3dmodels')
BOARD = os.path.join(HERE, '../rev-B/HAN-XIAO-C6-revB.kicad_pcb')
os.makedirs(S, exist_ok=True)
W, H, T = 86.0, 28.0, 1.6

pv.OFF_SCREEN = True
b = pcbnew.LoadBoard(BOARD)

import re
def load_wrl(path):
    """Parse KiCad StepUp VRML: materials (DEF/USE) + IndexedFaceSet shapes, merged per material."""
    txt = open(path, errors='ignore').read()
    mats = {}
    for m in re.finditer(r'DEF\s+(\S+)\s+Material\s*\{([^}]*)\}', txt):
        d = re.search(r'diffuseColor\s+([\d.eE+-]+)\s+([\d.eE+-]+)\s+([\d.eE+-]+)', m.group(2))
        sp = re.search(r'shininess\s+([\d.eE+-]+)', m.group(2))
        mats[m.group(1)] = (tuple(float(v) for v in d.groups()) if d else (0.7, 0.7, 0.7),
                            float(sp.group(1)) if sp else 0.2)
    groups = {}
    for m in re.finditer(r'coordIndex\s*\[([^\]]*)\]\s*coord\s+Coordinate\s*\{\s*point\s*\[([^\]]*)\][^}]*\}[^}]*\}\s*appearance\s+Appearance\s*\{\s*material\s+USE\s+(\S+)', txt):
        idx = [int(v) for v in re.split(r'[,\s]+', m.group(1).strip()) if v]
        pts = np.array([float(v) for v in re.split(r'[,\s]+', m.group(2).strip()) if v]).reshape(-1, 3)
        faces = []; cur = []
        for i in idx:
            if i < 0:
                if len(cur) >= 3: faces += [len(cur)] + cur
                cur = []
            else:
                cur.append(i)
        if not faces: continue
        g = groups.setdefault(m.group(3), [])
        g.append(pv.PolyData(pts, np.array(faces)))
    out = []
    for name, meshes in groups.items():
        mesh = meshes[0].merge(meshes[1:]) if len(meshes) > 1 else meshes[0]
        col, sh = mats.get(name, ((0.7, 0.7, 0.7), 0.2))
        out.append((mesh.extract_surface().triangulate().compute_normals(feature_angle=30), col, min(1.0, sh)))
    return out

cache = {}
def model_meshes(fn):
    fn = fn.replace('${KICAD6_3DMODEL_DIR}', MODELS).replace('${KICAD7_3DMODEL_DIR}', MODELS)
    if not os.path.exists(fn):
        return None
    if fn not in cache:
        cache[fn] = load_wrl(fn)
    return cache[fn]

p = pv.Plotter(window_size=(2400, 1300), lighting='three lights', off_screen=True)
p.enable_anti_aliasing('msaa', multi_samples=8)
p.set_background('#eef0f2', top='#ffffff')

# Board body and textured top
body = pv.Box(bounds=(0, W, -H, 0, 0, T - 0.01))
p.add_mesh(body, color=(0.09, 0.36, 0.19), smooth_shading=False)
plane = pv.Plane(center=(W / 2, -H / 2, T), direction=(0, 0, 1), i_size=W, j_size=H, i_resolution=1, j_resolution=1)
tex = pv.read_texture(S + '/tex/top_tex.png')
p.add_mesh(plane, texture=tex, ambient=0.25, diffuse=0.8, specular=0.15)

def place(meshes, x, y, rot):
    for m, col, spec in meshes:
        mm = m.scale(2.54, inplace=False)
        mm.rotate_z(rot, point=(0, 0, 0), inplace=True)
        mm.translate((x, -y, T), inplace=True)
        p.add_mesh(mm, color=col, specular=0.25 + 0.5 * spec, specular_power=20, smooth_shading=True)

missing = []
for f in b.GetFootprints():
    ref = f.GetReference()
    pos = f.GetPosition(); x, y = pos.x / 1e6, pos.y / 1e6
    rot = f.GetOrientationDegrees()
    for md in f.Models():
        ms = model_meshes(md.m_Filename)
        if ms is None:
            missing.append(ref)
            continue
        place(ms, x, y, rot)

def box(x0, x1, y0, y1, z0, z1, color, **kw):
    p.add_mesh(pv.Box(bounds=(x0, x1, -y1, -y0, z0, z1)), color=color, **kw)

# --- XIAO ESP32C6 (simplified): module PCB, shield can, USB-C, castellations ---
xz = T
box(0.0, 21.0, 5.05, 22.95, xz, xz + 1.0, (0.12, 0.13, 0.15))
box(6.2, 17.6, 7.2, 20.8, xz + 1.0, xz + 2.6, (0.78, 0.79, 0.80), specular=0.6)
box(-1.2, 6.3, 9.6, 18.4, xz + 1.0, xz + 4.2, (0.80, 0.80, 0.82), specular=0.7)
box(-1.25, -1.15, 10.4, 17.6, xz + 1.6, xz + 3.6, (0.05, 0.05, 0.05))
box(18.0, 20.3, 11.0, 17.0, xz + 1.0, xz + 1.6, (0.85, 0.85, 0.80))          # antenna
for i in range(7):
    xx = 2.88 + i * 2.54
    for yy in (5.05, 22.95):
        box(xx - 0.75, xx + 0.75, yy - 0.5, yy + 0.5, xz - 0.02, xz + 1.02, (0.85, 0.72, 0.35), specular=0.6)
box(1.0, 2.6, 12.6, 15.4, xz + 1.0, xz + 1.4, (0.9, 0.9, 0.9))              # BOOT/RESET buttons
box(2.9, 4.5, 6.2, 7.6, xz + 1.0, xz + 1.25, (0.95, 0.6, 0.1))               # LED

# --- RJ45 Connfly DS1128-09 (simplified housing, opening towards the board edge) ---
rz = T
box(70.25, 86.0, 5.8, 22.2, rz, rz + 13.3, (0.16, 0.16, 0.17))
box(85.9, 86.05, 8.2, 19.8, rz + 1.2, rz + 9.4, (0.02, 0.02, 0.02))
box(85.95, 86.1, 12.7, 15.3, rz + 9.4, rz + 11.2, (0.02, 0.02, 0.02))        # latch slot
box(80.0, 86.0, 3.8, 5.8, rz, rz + 13.3, (0.16, 0.16, 0.17))
box(80.0, 86.0, 22.2, 24.2, rz, rz + 13.3, (0.16, 0.16, 0.17))

print('missing models:', missing)

print('bounds', p.bounds)
tex.interpolate = True
tex.mipmap = True

def shot(name, pos, focal, up=(0, 0, 1), zoom=1.0, parallel=False):
    p.camera_position = [pos, focal, up]
    if parallel:
        p.enable_parallel_projection()
        p.camera_position = [pos, focal, up]
        p.camera.parallel_scale = 25.0
        zoom = 1.0
    p.camera.zoom(zoom)
    p.reset_camera_clipping_range()
    p.render()
    print(name, p.camera_position)
    p.screenshot(S + '/' + name)

p.render()
shot('r3d_iso.png', (5, -105, 80), (44, -14, 3), zoom=1.25)
shot('r3d_side.png', (130, 50, 60), (44, -14, 4), zoom=1.3)
shot('r3d_top.png', (43, -14, 200), (43, -14, 0), up=(0, 1, 0), zoom=1.6, parallel=True)
