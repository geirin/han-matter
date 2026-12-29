# Board generator scripts

The boards are generated with the KiCad 7 Python API (`pcbnew`), not drawn by hand. Each
script places the parts, assigns nets, routes the tracks and fills the ground planes.

| Script | Does |
|---|---|
| `build_revA.py`, `build_revB.py` | Generate `../rev-X/HAN-XIAO-C6-revX.kicad_pcb` |
| `drc.py <board>` | Design rule check from the command line (kicad-cli 7 has no drc command) |
| `finish.py <A\|B>` | Gerbers + drill zip, CPL and `preview.png` for JLCPCB. The BOM is kept by hand |
| `render.sh <board> <png> [layers]` | Quick 2D picture of some layers |
| `make_tex.py`, `render3d.py` | 3D renders of rev B (texture first, then the render) |

Typical run for rev B:

```bash
python3 build_revB.py
python3 drc.py ../rev-B/HAN-XIAO-C6-revB.kicad_pcb
python3 finish.py B
python3 make_tex.py && xvfb-run -a python3 render3d.py   # optional, renders go to out/
```

Requirements:

* KiCad 7 with its Python module (`pcbnew`) and `kicad-cli`. Set `KICAD_FOOTPRINTS` if the
  footprint library is not in `/usr/share/kicad/footprints` (macOS:
  `/Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints`).
* The XIAO ESP32-C6 footprint is copied from the HomeKey rev F board, expected in
  `../../../homekey-xiao-pn7161/hardware/rev-F/`. Set `HOMEKEY_REVF` to use another path.
* `finish.py`: `rsvg-convert` and Pillow.
* 3D renders: `pyvista`, `vtk`, the KiCad 3D models (`KICAD_3DMODELS`, package
  `kicad-packages3d`) and a display or `xvfb-run`.
