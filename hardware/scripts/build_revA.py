# HAN reader (Aidon/Kaifa) with XIAO ESP32-C6, TSS721A and power from the M-Bus. Rev A.
# Generates ../rev-A/HAN-XIAO-C6-revA.kicad_pcb: placement, nets, routing, ground planes.
import pcbnew, math, sys

import os
HERE = os.path.dirname(os.path.abspath(__file__))
# KiCad 7 footprint library. macOS: /Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints
FP = os.environ.get('KICAD_FOOTPRINTS', '/usr/share/kicad/footprints').rstrip('/') + '/'
# The XIAO ESP32-C6 footprint is taken from the HomeKey rev F board (same footprint, already produced)
REF = os.environ.get('HOMEKEY_REVF', os.path.join(
    HERE, '../../../homekey-xiao-pn7161/hardware/rev-F/HomeKey-XIAO-PN7161-revF.kicad_pcb'))
OUT = os.path.join(HERE, '../rev-A/HAN-XIAO-C6-revA.kicad_pcb')
W, H = 60.0, 36.0

mm = pcbnew.FromMM
def P(x, y): return pcbnew.VECTOR2I(mm(x), mm(y))

b = pcbnew.BOARD()
ds = b.GetDesignSettings()
ds.SetCopperLayerCount(2)
ds.m_TrackMinWidth = mm(0.2)
ds.m_ViasMinSize = mm(0.6)
ds.m_MinThroughDrill = mm(0.3)
ds.m_MinClearance = mm(0.2)
ds.m_CopperEdgeClearance = mm(0.3)
ds.m_HoleClearance = mm(0.25)

nets = {}
def net(name):
    if name not in nets:
        n = pcbnew.NETINFO_ITEM(b, name)
        b.Add(n)
        nets[name] = n
    return nets[name]

def lib(libname, fpname):
    return pcbnew.FootprintLoad(FP + libname + '.pretty', fpname)

parts = {}
def place(ref, value, fp, x, y, rot=0, padnets=None):
    fp.SetReference(ref)
    fp.SetValue(value)
    b.Add(fp)
    fp.SetPosition(P(x, y))
    fp.SetOrientationDegrees(rot)
    for p in fp.Pads():
        n = (padnets or {}).get(p.GetNumber())
        if n:
            p.SetNet(net(n))
    parts[ref] = fp
    return fp

# --- XIAO ESP32-C6 from HomeKey rev F (same footprint, already produced) ---
ref = pcbnew.LoadBoard(REF)
xiao_src = [f for f in ref.GetFootprints() if f.GetReference() == 'U1'][0]
xiao = pcbnew.FOOTPRINT(xiao_src)  # copy
for p in xiao.Pads():
    p.SetNet(None)
place('U1', 'XIAO ESP32C6', xiao, 10.5, 10.5, 0,
      {'8': 'HAN_RX', '12': '+3V3', '13': 'GND'})

R = ('Resistor_SMD', 'R_0603_1608Metric')
C6 = ('Capacitor_SMD', 'C_0603_1608Metric')
C12 = ('Capacitor_SMD', 'C_1206_3216Metric')

# --- Input ---
place('J1', 'HAN', lib('TerminalBlock_Phoenix', 'TerminalBlock_Phoenix_MKDS-1,5-2_1x02_P5.00mm_Horizontal'),
      55.0, 18.5, 90, {'1': 'BUS_A', '2': 'BUS_B'})
place('D1', 'SMAJ36CA', lib('Diode_SMD', 'D_SMA'), 47.5, 16.0, 90, {'1': 'BUS_A', '2': 'BUS_B'})

# --- TSS721A ---
TX0 = 45.0
place('U2', 'TSS721ADR', lib('Package_SO', 'SOIC-16_3.9x9.9mm_P1.27mm'), TX0, 28.5, 0, {
    '1': 'BUSL2', '3': 'STC', '4': 'RIDD', '6': 'SC', '8': 'TX',
    '9': '+3V3', '11': 'VDD_T', '12': '+3V3', '13': 'GND', '14': 'RIS', '15': 'GND', '16': 'BUSL1'})
place('R1', '220', lib(*R), 47.9, 21.8, 0, {'1': 'BUSL1', '2': 'BUS_A'})
place('R2', '220', lib(*R), 40.0, 22.5, 90, {'1': 'BUSL2', '2': 'BUS_B'})
place('C4', '22uF', lib(*C12), TX0 - 5.9, 25.7, 180, {'1': 'STC', '2': 'GND'})
place('R7', '30k', lib(*R), TX0 - 5.4, 27.865, 180, {'1': 'RIDD', '2': 'GND'})
place('C5', '100nF', lib(*C6), TX0 - 5.4, 30.405, 180, {'1': 'SC', '2': 'GND'})
place('R8', '1k', lib(*R), TX0 - 5.4, 32.945, 180, {'1': 'TX', '2': 'HAN_RX'})
place('C6', '100nF', lib(*C6), TX0 + 5.6, 30.405, 0, {'1': 'VDD_T', '2': 'GND'})
place('R9', '1k', lib(*R), TX0 + 5.6, 26.595, 0, {'1': 'RIS', '2': 'GND'})
place('C13', '100nF', lib(*C6), TX0 + 5.6, 33.4, 0, {'1': '+3V3', '2': 'GND'})

# --- Power from the bus: rectifier and current limiter (about 20 mA) ---
D = ('Diode_SMD', 'D_SOD-123')
place('D2', '1N4148W', lib(*D), 41.5, 5.6, 0, {'1': 'VBR', '2': 'BUS_A'})
place('D3', '1N4148W', lib(*D), 47.0, 5.6, 0, {'1': 'BUS_A', '2': 'GND'})
place('D4', '1N4148W', lib(*D), 41.5, 9.5, 0, {'1': 'VBR', '2': 'BUS_B'})
place('D5', '1N4148W', lib(*D), 47.0, 9.5, 0, {'1': 'BUS_B', '2': 'GND'})
place('Q1', 'BCX56-16', lib('Package_TO_SOT_SMD', 'SOT-89-3'), 35.5, 8.0, 0, {'1': 'QB', '2': 'VBR', '3': 'QE'})
place('R3', '33', lib(*R), 33.2, 12.2, 90, {'1': 'VCAP', '2': 'QE'})
place('Q2', 'MMBT3904', lib('Package_TO_SOT_SMD', 'SOT-23'), 36.4, 12.3, 0, {'1': 'QE', '2': 'VCAP', '3': 'QB'})
place('R4', '33k', lib(*R), 36.2, 4.0, 0, {'1': 'QB', '2': 'VBR'})
place('C7', '220uF 35V', lib('Capacitor_SMD', 'CP_Elec_8x10.5'), 26.5, 7.0, 90, {'1': 'VCAP', '2': 'GND'})

# --- 3.3 V buck with UVLO (on at about 16.6 V, off at about 9.4 V) ---
place('U3', 'AP63203WU', lib('Package_TO_SOT_SMD', 'TSOT-23-6'), 27.0, 25.0, 0,
      {'1': '+3V3', '2': 'EN', '3': 'VCAP', '4': 'GND', '5': 'SW', '6': 'BST'})
place('C8', '10uF 50V', lib(*C12), 27.0, 28.4, 0, {'1': 'VCAP', '2': 'GND'})
place('R5', '1.5M', lib(*R), 23.4, 26.6, 90, {'1': 'VCAP', '2': 'EN'})
place('R6', '100k', lib(*R), 23.4, 23.4, 90, {'1': 'EN', '2': 'GND'})
place('C9', '100nF', lib(*C6), 30.0, 24.5, 90, {'1': 'SW', '2': 'BST'})
place('L1', '4.7uH', lib('Inductor_SMD', 'L_Sunlord_SWPA5040S'), 33.9, 26.0, 0, {'1': 'SW', '2': '+3V3'})
place('C10', '22uF', lib(*C12), 35.95, 31.2, 90, {'1': 'GND', '2': '+3V3'})
place('C11', '22uF', lib(*C12), 33.6, 31.2, 90, {'1': 'GND', '2': '+3V3'})
place('C12', '100nF', lib(*C6), 21.4, 12.0, 90, {'1': 'GND', '2': '+3V3'})

# M3 mounting holes
for i, (x, y) in enumerate([(56.5, 3.5), (56.5, 32.5), (4.0, 32.0)]):
    place(f'H{i+1}', 'M3', lib('MountingHole', 'MountingHole_3.2mm_M3'), x, y)

# Board outline
def edge(x1, y1, x2, y2):
    s = pcbnew.PCB_SHAPE(b)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(P(x1, y1)); s.SetEnd(P(x2, y2))
    s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1))
    b.Add(s)
for a in [(0, 0, W, 0), (W, 0, W, H), (W, H, 0, H), (0, H, 0, 0)]:
    edge(*a)

if __name__ == '__main__' and 'place' in sys.argv:
    b.Save(OUT)
    for r, f in sorted(parts.items()):
        for p in f.Pads():
            q = p.GetPosition()
            print(r, p.GetNumber(), p.GetNetname(), round(q.x/1e6, 3), round(q.y/1e6, 3),
                  round(p.GetBoundingBox().GetWidth()/1e6, 2), round(p.GetBoundingBox().GetHeight()/1e6, 2))

# ---------------------------------------------------------------- routing
F, B = pcbnew.F_Cu, pcbnew.B_Cu
def trk(netname, pts, w=0.3, layer=F):
    for (x1, y1), (x2, y2) in zip(pts, pts[1:]):
        t = pcbnew.PCB_TRACK(b)
        t.SetStart(P(x1, y1)); t.SetEnd(P(x2, y2))
        t.SetWidth(mm(w)); t.SetLayer(layer); t.SetNet(net(netname))
        b.Add(t)
def via(netname, x, y, d=0.6, drill=0.3):
    v = pcbnew.PCB_VIA(b)
    v.SetPosition(P(x, y)); v.SetDrill(mm(drill)); v.SetWidth(mm(d))
    v.SetLayerPair(F, B); v.SetNet(net(netname))
    b.Add(v)
def pad(ref, num):
    q = [p for p in parts[ref].Pads() if p.GetNumber() == str(num)][0].GetPosition()
    return (q.x / 1e6, q.y / 1e6)

PW = 0.5   # power
SW_ = 0.3  # signal

# BUS_A: J1.1 -> R1 and D1 on F.Cu, to the rectifier via B.Cu
trk('BUS_A', [pad('J1', 1), (48.725, 18.5), pad('R1', 2)], PW)
trk('BUS_A', [(48.725, 18.5), (47.5, 18.5), pad('D1', 1)], PW)
trk('BUS_A', [pad('J1', 1), (52.5, 16.0), (52.5, 4.6), (44.25, 4.6)], PW, B)
via('BUS_A', 44.25, 4.6)
trk('BUS_A', [(44.25, 4.6), (44.25, 5.6)], PW)
trk('BUS_A', [pad('D2', 2), pad('D3', 1)], PW)
# BUS_B: J1.2 -> D1, rectifier, R2
trk('BUS_B', [pad('J1', 2), (44.25, 13.5), (40.0, 13.5), pad('R2', 2)], PW)
trk('BUS_B', [(47.5, 13.5), pad('D1', 2)], PW)
trk('BUS_B', [(44.25, 13.5), (44.25, 9.5)], PW)
trk('BUS_B', [pad('D4', 2), pad('D5', 1)], PW)
for y in (5.6, 9.5):
    trk('GND', [(48.65, y), (50.0, y)], PW); via('GND', 50.0, y)

# VBR
trk('VBR', [pad('D2', 1), pad('D4', 1)], PW)
trk('VBR', [(39.85, 8.0), (37.3, 8.0)], PW)
trk('VBR', [pad('D2', 1), (39.85, 4.0), pad('R4', 2)], SW_)
# QB: R4 -> Q1 base; Q2 collector via B.Cu
trk('QB', [pad('R4', 1), (34.4, 4.0), (33.55, 4.85), pad('Q1', 1)], SW_)
via('QB', 34.4, 4.0)
trk('QB', [pad('Q2', 3), (38.2, 12.3), (38.2, 13.0)], SW_)
via('QB', 38.2, 13.0)
trk('QB', [(38.2, 13.0), (38.7, 12.5), (38.7, 5.2), (35.2, 5.2), (34.4, 4.4), (34.4, 4.0)], SW_, B)
# QE
trk('QE', [pad('Q1', 3), (33.2, 10.2), pad('R3', 2)], SW_)
trk('QE', [pad('R3', 2), (34.3, 11.35), pad('Q2', 1)], SW_)
# VCAP: limiter -> C7 -> buck
trk('VCAP', [pad('R3', 1), (34.0, 13.25), pad('Q2', 2)], PW)
trk('VCAP', [pad('R3', 1), (27.1, 13.025), (26.5, 12.6)], PW)
trk('VCAP', [(26.5, 12.6), (26.5, 13.6), (22.4, 17.7), (22.4, 29.6), (25.525, 29.6), pad('C8', 1)], PW)
trk('VCAP', [pad('R5', 1), (23.4, 29.6)], SW_)
trk('VCAP', [pad('C8', 1), (25.525, 26.8), pad('U3', 3)], PW)
# EN
trk('EN', [pad('R6', 1), pad('R5', 2)], SW_)
trk('EN', [(23.4, 25.0), pad('U3', 2)], SW_)
trk('GND', [pad('R6', 2), (23.4, 21.6)], SW_); via('GND', 23.4, 21.6)
# SW and BST
trk('SW', [pad('U3', 5), (29.2, 25.0), (29.5, 25.275), pad('C9', 1)], PW)
trk('SW', [pad('C9', 1), (30.6, 25.275), (32.05, 26.0)], PW)
trk('BST', [pad('U3', 6), (29.2, 24.05), (29.5, 23.725), pad('C9', 2)], SW_)
# GND at the buck
trk('GND', [pad('U3', 4), (28.475, 26.8), pad('C8', 2)], PW)
trk('GND', [pad('C8', 2), (29.6, 28.4)], PW); via('GND', 29.6, 28.4)
# +3V3 out of the inductor
trk('+3V3', [pad('L1', 2), pad('C10', 2)], PW)
trk('+3V3', [pad('C10', 2), pad('C11', 2)], PW)
for r in ('C10', 'C11'):
    x, y = pad(r, 1); trk('GND', [(x, y), (x, y + 1.2)], PW); via('GND', x, y + 1.2)
# +3V3 backbone on B.Cu: output -> FB, XIAO and TSS721
via('+3V3', 37.4, 28.9); trk('+3V3', [pad('C10', 2), (36.9, 29.2), (37.4, 28.9)], PW)
via('+3V3', 24.6, 22.9); trk('+3V3', [(24.6, 22.9), (25.2, 23.5), (25.2, 24.05), pad('U3', 1)], SW_)
trk('+3V3', [(37.4, 28.9), (31.4, 22.9), (24.6, 22.9)], PW, B)
via('+3V3', 21.4, 9.4)
trk('+3V3', [(24.6, 22.9), (24.6, 15.0), (21.4, 11.8), (21.4, 9.4)], PW, B)
trk('+3V3', [pad('U1', 12), (20.4, 7.96), (21.4, 8.96), (21.4, 9.4), pad('C12', 2)], PW)
x, y = pad('C12', 1); trk('GND', [(x, y), (x, y + 1.0)], SW_); via('GND', x, y + 1.0)
trk('GND', [pad('U1', 13), (21.0, 5.42)], PW); via('GND', 21.0, 5.42)
via('+3V3', 49.0, 29.135); via('+3V3', 49.0, 32.945)
trk('+3V3', [(37.4, 28.9), (37.65, 29.135), (49.0, 29.135)], PW, B)
trk('+3V3', [(49.0, 29.135), (49.0, 32.945)], PW, B)
trk('+3V3', [pad('U2', 12), (49.0, 29.135)], SW_)
trk('+3V3', [pad('U2', 9), (49.0, 32.945)], SW_)
trk('+3V3', [(49.0, 32.945), (49.6, 33.4), pad('C13', 1)], SW_)
# TSS721 right side
trk('VDD_T', [pad('U2', 11), pad('C6', 1)], SW_)
trk('RIS', [pad('U2', 14), pad('R9', 1)], SW_)
for pn, y in ((13, 27.865), (15, 25.325)):
    trk('GND', [pad('U2', pn), (49.1, y)], SW_); via('GND', 49.1, y)
for r in ('C6', 'R9', 'C13'):
    x, y = pad(r, 2); trk('GND', [(x, y), (x + 1.0, y)], SW_); via('GND', x + 1.0, y)
trk('BUSL1', [pad('U2', 16), (47.575, 23.2), pad('R1', 1)], SW_)
# TSS721 left side
trk('BUSL2', [pad('R2', 1), (41.2, 24.055), pad('U2', 1)], SW_)
trk('STC', [pad('U2', 3), (41.6, 26.595), pad('C4', 1)], SW_)
trk('RIDD', [pad('U2', 4), pad('R7', 1)], SW_)
trk('SC', [pad('U2', 6), pad('C5', 1)], SW_)
trk('TX', [pad('U2', 8), pad('R8', 1)], SW_)
x, y = pad('C4', 2); trk('GND', [(x, y), (x, y - 1.3)], SW_); via('GND', x, y - 1.3)
for r in ('R7', 'C5'):
    x, y = pad(r, 2); trk('GND', [(x, y), (x - 0.9, y)], SW_); via('GND', x - 0.9, y)
# HAN_RX to XIAO D7 (GPIO17)
via('HAN_RX', 38.0, 34.9); trk('HAN_RX', [pad('R8', 2), (38.0, 34.9)], SW_)
trk('HAN_RX', [(38.0, 34.9), (22.0, 34.9), (21.6, 34.5), (21.6, 20.0), (21.2, 19.6)], SW_, B)
via('HAN_RX', 21.2, 19.6); trk('HAN_RX', [(21.2, 19.6), (19.7, 18.12), pad('U1', 8)], SW_)
# Ground for the electrolytic capacitor
x, y = pad('C7', 2); trk('GND', [(x, y), (x + 2.0, y)], PW); via('GND', x + 2.0, y)

# ---------------------------------------------------------------- ground planes and antenna area
def zone(netname, layer, pts, rule=False, prio=0):
    z = pcbnew.ZONE(b)
    z.SetLayer(layer)
    ol = z.Outline(); ol.NewOutline()
    for x, y in pts: ol.Append(mm(x), mm(y))
    if rule:
        z.SetIsRuleArea(True)
        z.SetDoNotAllowCopperPour(True)
        z.SetDoNotAllowTracks(False); z.SetDoNotAllowVias(True)
        z.SetDoNotAllowPads(False); z.SetDoNotAllowFootprints(False)
        ls = pcbnew.LSET(); ls.AddLayer(F); ls.AddLayer(B); z.SetLayerSet(ls)
    else:
        z.SetNet(net(netname)); z.SetAssignedPriority(prio)
        z.SetLocalClearance(mm(0.3)); z.SetMinThickness(mm(0.25))
        z.SetPadConnection(pcbnew.ZONE_CONNECTION_THERMAL)
        z.SetThermalReliefGap(mm(0.3)); z.SetThermalReliefSpokeWidth(mm(0.4))
    b.Add(z)
    return z
for L in (F, B):
    zone('GND', L, [(0.3, 0.3), (W - 0.3, 0.3), (W - 0.3, H - 0.3), (0.3, H - 0.3)])
# No copper under the XIAO antenna (same area as HomeKey rev F, extended to the edge)
zone(None, F, [(4.0, 16.8), (20.4, 16.8), (20.4, H), (4.0, H)], rule=True)

# Extra ground vias
for x, y in [(30.5, 2.0), (40.0, 2.0), (48.0, 2.0), (52.0, 26.0), (53.0, 30.0),
             (31.0, 20.0), (39.0, 15.8), (48.5, 11.8), (29.5, 32.5), (36.0, 22.6), (42.0, 19.0)]:
    via('GND', x, y)

# ---------------------------------------------------------------- silkscreen
def txt(t, x, y, layer=pcbnew.F_SilkS, size=0.8, rot=0, mirror=False):
    o = pcbnew.PCB_TEXT(b)
    o.SetText(t); o.SetPosition(P(x, y)); o.SetLayer(layer)
    o.SetTextSize(pcbnew.VECTOR2I(mm(size), mm(size))); o.SetTextThickness(mm(0.13))
    o.SetTextAngleDegrees(rot); o.SetMirrored(mirror)
    b.Add(o)
for r, f in parts.items():
    f.Value().SetVisible(False)
    t = f.Reference()
    t.SetTextSize(pcbnew.VECTOR2I(mm(0.8), mm(0.8))); t.SetTextThickness(mm(0.13))
    if r.startswith('H'):
        t.SetVisible(False)
REFPOS = {'C4': (39.1, 24.3, 0), 'Q2': (36.4, 14.5, 0), 'Q1': (31.7, 8.0, 90), 'C8': (27.0, 30.4, 0),
          'C10': (37.9, 31.2, 90), 'C11': (31.5, 31.2, 90), 'C12': (23.8, 14.6, 0), 'C9': (30.0, 22.5, 0),
          'J1': (55.0, 9.9, 0), 'C7': (22.9, 1.6, 0)}
for r, (x, y, a_) in REFPOS.items():
    t = parts[r].Reference(); t.SetPosition(P(x, y)); t.SetTextAngleDegrees(a_)
txt('HAN', 55.0, 23.0, size=1.0)
txt('pins 1+2', 55.5, 24.5, size=0.8)
txt('either way', 55.5, 25.8, size=0.8)
txt('HAN reader XIAO ESP32-C6  rev A', 40.0, 33.0, pcbnew.B_SilkS, 1.0, 0, True)
txt('Aidon/Kaifa: powered by HAN. Kamstrup: USB', 40.0, 34.6, pcbnew.B_SilkS, 0.8, 0, True)

if __name__ == '__main__':
    b.Save(OUT)
    b2 = pcbnew.LoadBoard(OUT)
    b2.BuildConnectivity()
    pcbnew.ZONE_FILLER(b2).Fill(b2.Zones())
    b2.Save(OUT)
    print('saved', OUT)
