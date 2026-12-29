# HAN reader rev B: narrow board (28 mm), XIAO ESP32-C6 with USB-C at the left end,
# RJ45 (Connfly DS1128-09) at the right end, TSS721A and power from the M-Bus.
# Run:  python3 build_revB.py          -> ../rev-B/HAN-XIAO-C6-revB.kicad_pcb
#       python3 build_revB.py place    -> placement only + pad list
import pcbnew, sys

import os
HERE = os.path.dirname(os.path.abspath(__file__))
# KiCad 7 footprint library. macOS: /Applications/KiCad/KiCad.app/Contents/SharedSupport/footprints
FP = os.environ.get('KICAD_FOOTPRINTS', '/usr/share/kicad/footprints').rstrip('/') + '/'
# The XIAO ESP32-C6 footprint is taken from the HomeKey rev F board (same footprint, already produced)
REF = os.environ.get('HOMEKEY_REVF', os.path.join(
    HERE, '../../../homekey-xiao-pn7161/hardware/rev-F/HomeKey-XIAO-PN7161-revF.kicad_pcb'))
OUT = os.path.join(HERE, '../rev-B/HAN-XIAO-C6-revB.kicad_pcb')
W, H = 86.0, 28.0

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

R = ('Resistor_SMD', 'R_0603_1608Metric')
C6 = ('Capacitor_SMD', 'C_0603_1608Metric')
C12 = ('Capacitor_SMD', 'C_1206_3216Metric')
D = ('Diode_SMD', 'D_SOD-123')
JP = ('Jumper', 'SolderJumper-2_P1.3mm_Bridged_RoundedPad1.0x1.5mm')
TP = ('TestPoint', 'TestPoint_Pad_D1.5mm')

# --- XIAO ESP32-C6 (footprint from HomeKey rev F), USB-C towards the left edge ---
ref = pcbnew.LoadBoard(REF)
xiao = pcbnew.FOOTPRINT([f for f in ref.GetFootprints() if f.GetReference() == 'U1'][0])
for p in xiao.Pads():
    p.SetNet(None)
place('U1', 'XIAO ESP32C6', xiao, 10.5, 14.0, 90, {'11': 'HAN_RX', '12': '+3V3', '13': 'GND'})

# --- RJ45, front towards the right edge. Only pins 1 and 2 are used (M-Bus). ---
J1X = W - 7.94
place('J1', 'RJ45 DS1128-09', lib('Connector_RJ', 'RJ45_Connfly_DS1128-09-S8xx-S_Horizontal'),
      J1X, 10.43, -90, {'1': 'BUS_A', '2': 'BUS_B'})
place('D1', 'SMAJ36CA', lib('Diode_SMD', 'D_SMA'), 67.5, 16.5, 90, {'1': 'BUS_A', '2': 'BUS_B'})

# --- Upper area: rectifier and current limiter (same geometry as rev A, moved +14 mm) ---
DX = 14.0
place('D2', '1N4148W', lib(*D), 41.5 + DX, 5.6, 0, {'1': 'VBR_D', '2': 'BUS_A'})
place('D3', '1N4148W', lib(*D), 47.0 + DX, 5.6, 0, {'1': 'BUS_A', '2': 'GND'})
place('D4', '1N4148W', lib(*D), 41.5 + DX, 9.5, 0, {'1': 'VBR_D', '2': 'BUS_B'})
place('D5', '1N4148W', lib(*D), 47.0 + DX, 9.5, 0, {'1': 'BUS_B', '2': 'GND'})
place('JP2', 'VBR', lib(*JP), 53.2, 2.4, 0, {'1': 'VBR', '2': 'VBR_D'})
place('Q1', 'BCX56-16', lib('Package_TO_SOT_SMD', 'SOT-89-3'), 35.5 + DX, 8.0, 0, {'1': 'QB', '2': 'VBR', '3': 'QE'})
place('R3', '33', lib(*R), 33.2 + DX, 12.2, 90, {'1': 'VCAP', '2': 'QE'})
place('Q2', 'MMBT3904', lib('Package_TO_SOT_SMD', 'SOT-23'), 36.4 + DX, 12.3, 0, {'1': 'QE', '2': 'VCAP', '3': 'QB'})
place('R4', '33k', lib(*R), 36.2 + DX, 4.0, 0, {'1': 'QB', '2': 'VBR'})
place('C7', '220uF 35V', lib('Capacitor_SMD', 'CP_Elec_8x10.5'), 26.5 + DX, 7.0, 90, {'1': 'VCAP', '2': 'GND'})

# --- Lower area: 3.3 V buck (as rev A, moved) ---
BX, BY = 7.5, -5.5
place('U3', 'AP63203WU', lib('Package_TO_SOT_SMD', 'TSOT-23-6'), 27.0 + BX, 25.0 + BY, 0,
      {'1': '3V3_PS', '2': 'EN', '3': 'VCAP', '4': 'GND', '5': 'SW', '6': 'BST'})
place('C8', '10uF 50V', lib(*C12), 27.0 + BX, 28.4 + BY, 0, {'1': 'VCAP', '2': 'GND'})
place('R5', '1.5M', lib(*R), 23.4 + BX, 26.6 + BY, 90, {'1': 'VCAP', '2': 'EN'})
place('R6', '100k', lib(*R), 23.4 + BX, 23.4 + BY, 90, {'1': 'EN', '2': 'GND'})
place('C9', '100nF', lib(*C6), 30.0 + BX, 24.5 + BY, 90, {'1': 'SW', '2': 'BST'})
place('L1', '4.7uH', lib('Inductor_SMD', 'L_Sunlord_SWPA5040S'), 33.9 + BX, 26.0 + BY, 0, {'1': 'SW', '2': '3V3_PS'})
place('C10', '22uF', lib(*C12), 45.2, 21.0, 90, {'1': 'GND', '2': '3V3_PS'})
place('C11', '22uF', lib(*C12), 47.3, 21.0, 90, {'1': 'GND', '2': '3V3_PS'})
place('JP1', '3V3', lib(*JP), 47.3, 17.0, 90, {'1': '3V3_PS', '2': '+3V3'})

# --- Lower area: TSS721A, bus lines from the right, TX out to the left ---
UX, UY = 54.0, 21.0
place('U2', 'TSS721ADR', lib('Package_SO', 'SOIC-16_3.9x9.9mm_P1.27mm'), UX, UY, -90, {
    '1': 'BUSL2', '3': 'STC', '4': 'RIDD', '6': 'SC', '8': 'TX',
    '9': '+3V3', '11': 'VDD_T', '12': '+3V3', '13': 'GND', '14': 'RIS', '15': 'GND', '16': 'BUSL1'})
place('R1', '220', lib(*R), 61.0, 23.7, 0, {'1': 'BUSL1', '2': 'BUS_A'})
place('R2', '220', lib(*R), 61.0, 18.3, 0, {'1': 'BUSL2', '2': 'BUS_B'})
place('C4', '22uF', lib(*C12), 55.905, 15.2, 90, {'1': 'STC', '2': 'GND'})
place('R7', '30k', lib(*R), 53.9, 15.2, 90, {'1': 'RIDD', '2': 'GND'})
place('C5', '100nF', lib(*C6), 51.4, 15.2, 90, {'1': 'SC', '2': 'GND'})
place('R8', '1k', lib(*R), 49.555, 15.2, 90, {'1': 'TX', '2': 'HAN_RX'})
place('C6', '100nF', lib(*C6), 51.0, 26.8, 0, {'1': 'VDD_T', '2': 'GND'})
place('R9', '1k', lib(*R), 56.6, 26.4, 0, {'1': 'RIS', '2': 'GND'})
place('C13', '100nF', lib(*C6), 47.6, 27.0, 0, {'1': '+3V3', '2': 'GND'})

# --- Test points and C12 next to the XIAO ---
place('C12', '100nF', lib(*C6), 6.69, 1.5, 0, {'1': 'GND', '2': '+3V3'})
place('TP1', 'GND', lib(*TP), 27.4, 7.0, 0, {'1': 'GND'})
place('TP2', 'VCAP', lib(*TP), 27.6, 11.4, 0, {'1': 'VCAP'})
place('TP3', 'HAN_RX', lib(*TP), 26.6, 16.0, 0, {'1': 'HAN_RX'})
place('TP4', 'VBR', lib(*TP), 50.6, 1.5, 0, {'1': 'VBR'})

# M3 mounting holes
for i, (x, y) in enumerate([(31.8, 3.8), (66.3, 4.0)]):
    place(f'H{i+1}', 'M3', lib('MountingHole', 'MountingHole_3.2mm_M3'), x, y)

def edge(x1, y1, x2, y2):
    s = pcbnew.PCB_SHAPE(b)
    s.SetShape(pcbnew.SHAPE_T_SEGMENT)
    s.SetStart(P(x1, y1)); s.SetEnd(P(x2, y2))
    s.SetLayer(pcbnew.Edge_Cuts); s.SetWidth(mm(0.1))
    b.Add(s)
for a in [(0, 0, W, 0), (W, 0, W, H), (W, H, 0, H), (0, H, 0, 0)]:
    edge(*a)

def pad(ref, num):
    q = [p for p in parts[ref].Pads() if p.GetNumber() == str(num)][0].GetPosition()
    return (q.x / 1e6, q.y / 1e6)

PLACE_ONLY = 'place' in sys.argv
if __name__ == '__main__' and PLACE_ONLY:
    b.Save(OUT)
    for r, f in sorted(parts.items()):
        for p in f.Pads():
            q = p.GetPosition()
            bb = p.GetBoundingBox()
            print(r, p.GetNumber(), p.GetNetname(), round(q.x/1e6, 3), round(q.y/1e6, 3),
                  round(bb.GetWidth()/1e6, 2), round(bb.GetHeight()/1e6, 2))
    sys.exit()

# ---------------------------------------------------------------- routing
F, B = pcbnew.F_Cu, pcbnew.B_Cu
def trk(netname, pts, w=0.3, layer=F):
    pts = [pad(*p) if isinstance(p[0], str) else p for p in pts]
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
PW, BW, SW_ = 0.5, 0.4, 0.25

# BUS_A: J1.1 on B.Cu to the rectifier (D3) and down to the TVS (D1), then R1 on F.Cu
trk('BUS_A', [('J1', 1), (77.2, 9.57), (75.0, 9.57), (73.9, 10.67), (61.5, 10.67), (59.35, 8.52), (59.35, 7.55)], BW, B)
via('BUS_A', 59.35, 7.55); trk('BUS_A', [(59.35, 7.55), ('D3', 1)], BW)
trk('BUS_A', [('D2', 2), ('D3', 1)], BW)
trk('BUS_A', [(69.3, 10.67), (69.3, 18.5)], BW, B)
via('BUS_A', 69.3, 18.5); trk('BUS_A', [(69.3, 18.5), ('D1', 1)], BW)
trk('BUS_A', [('D1', 1), (67.5, 20.0), (63.8, 23.7), ('R1', 2)], BW)
# BUS_B: J1.2 on F.Cu to D1, the rectifier (D4/D5) and R2
trk('BUS_B', [('J1', 2), (70.0, 11.45), (67.5, 13.95), ('D1', 2)], BW)
trk('BUS_B', [('D1', 2), (62.0, 14.5), (61.825, 14.675), ('R2', 2)], BW)
trk('BUS_B', [('D5', 1), (59.35, 11.85), (62.0, 14.5)], BW)
trk('BUS_B', [('D4', 2), ('D5', 1)], BW)
for y in (5.6, 9.5):
    trk('GND', [(62.65, y), (63.6, y)], BW); via('GND', 63.6, y)

# VBR_D (rectifier) -> JP2 -> VBR (Q1 collector and R4)
trk('VBR_D', [('JP2', 2), ('D2', 1), ('D4', 1)], BW)
trk('VBR', [('JP2', 1), (52.55, 8.0), (49.6, 8.0)], BW)
trk('VBR', [('R4', 2), (52.55, 4.0)], SW_)
trk('VBR', [('TP4', 1), (51.7, 1.5), (52.3, 2.1)], SW_)
# QB: R4 -> Q1 base; Q2 collector via B.Cu (as rev A, +14 mm)
trk('QB', [('R4', 1), (48.4, 4.0), (47.55, 4.85), ('Q1', 1)], SW_)
via('QB', 48.4, 4.0)
trk('QB', [('Q2', 3), (52.2, 12.3), (52.2, 13.0)], SW_)
via('QB', 52.2, 13.0)
trk('QB', [(52.2, 13.0), (52.7, 12.5), (52.7, 5.2), (49.2, 5.2), (48.4, 4.4), (48.4, 4.0)], SW_, B)
# QE
trk('QE', [('Q1', 3), (47.2, 10.2), ('R3', 2)], SW_)
trk('QE', [('R3', 2), (48.3, 11.35), ('Q2', 1)], SW_)
# VCAP: limiter -> C7 -> buck
trk('VCAP', [('R3', 1), (48.0, 13.25), ('Q2', 2)], PW)
trk('VCAP', [('R3', 1), (41.1, 13.025), (40.5, 12.6)], PW)
trk('VCAP', [(40.5, 12.6), (39.6, 13.6), (29.6, 13.6), (29.6, 22.9), (30.9, 22.9), ('R5', 1)], PW)
trk('VCAP', [(30.9, 22.9), ('C8', 1), (33.025, 21.0), ('U3', 3)], PW)
trk('VCAP', [('TP2', 1), (29.6, 13.6)], SW_)

# Buck
trk('EN', [('R6', 1), ('R5', 2)], SW_)
trk('EN', [(30.9, 19.5), ('U3', 2)], SW_)
trk('GND', [('R6', 2), (31.8, 16.4)], SW_); via('GND', 31.8, 16.4)
trk('SW', [('U3', 5), (36.7, 19.5), (37.0, 19.775), ('C9', 1)], PW)
trk('SW', [('C9', 1), (38.1, 19.775), ('L1', 1)], PW)
trk('BST', [('U3', 6), (36.7, 18.55), (37.0, 18.225), ('C9', 2)], SW_)
trk('GND', [('U3', 4), (35.975, 21.2), ('C8', 2)], PW)
trk('GND', [('C8', 2), (35.975, 24.4)], PW); via('GND', 35.975, 24.4)
# 3V3_PS: inductor -> C10/C11 -> JP1, and FB back to U3
trk('3V3_PS', [('L1', 2), (43.25, 19.525), ('C10', 2), ('C11', 2), ('JP1', 1)], PW)
trk('3V3_PS', [('L1', 2), (43.25, 17.2), (34.0, 17.2), (33.362, 17.84), ('U3', 1)], SW_)
trk('GND', [('C10', 1), (45.2, 23.8)], PW); via('GND', 45.2, 23.8)
trk('GND', [('C11', 1), (48.4, 22.475)], PW); via('GND', 48.4, 22.475)

# +3V3 after JP1: B.Cu to TSS721 (BAT, RX), C13 and along the bottom edge to the XIAO
trk('+3V3', [('JP1', 2), (47.3, 15.2)], PW); via('+3V3', 47.3, 15.2)
trk('+3V3', [(47.3, 15.2), (47.3, 25.6), (53.365, 25.6)], PW, B)
for x in (47.3, 49.555, 53.365):
    via('+3V3', x, 25.6)
trk('+3V3', [(49.555, 25.6), ('U2', 9)], SW_)
trk('+3V3', [(53.365, 25.6), ('U2', 12)], SW_)
trk('+3V3', [(47.3, 25.6), ('C13', 1)], SW_)
trk('+3V3', [(47.3, 25.6), (46.3, 26.6), (7.96, 26.6), (7.96, 3.0)], PW, B)
via('+3V3', 7.96, 3.0)
trk('+3V3', [(7.96, 3.0), ('U1', 12)], PW)
trk('+3V3', [('C12', 2), (7.96, 2.2), (7.96, 3.0)], SW_)
trk('GND', [('U1', 13), (5.42, 3.0)], PW); via('GND', 5.42, 3.0)
trk('GND', [('C12', 1), (5.42, 2.2), (5.42, 3.0)], SW_)

# TSS721A
trk('BUSL1', [('U2', 16), ('R1', 1)], SW_)
trk('BUSL2', [('U2', 1), ('R2', 1)], SW_)
trk('STC', [('U2', 3), ('C4', 1)], SW_)
trk('RIDD', [('U2', 4), (54.635, 17.3), ('R7', 1)], SW_)
trk('SC', [('U2', 6), (52.095, 17.2), ('C5', 1)], SW_)
trk('TX', [('U2', 8), ('R8', 1)], SW_)
trk('VDD_T', [('U2', 11), (52.095, 24.6), (50.225, 26.0), ('C6', 1)], SW_)
trk('RIS', [('U2', 14), (55.905, 25.6), (55.775, 25.8), ('R9', 1)], SW_)
for pn in (13, 15):
    x, y = pad('U2', pn); trk('GND', [(x, y), (x, 25.0)], SW_); via('GND', x, 25.0)
trk('GND', [('R9', 2), (57.175, 25.0)], SW_)
trk('GND', [('C6', 2), (52.6, 26.8)], SW_); via('GND', 52.6, 26.8)
trk('GND', [('C13', 2), (48.375, 27.0)], SW_)
x, y = pad('C4', 2); trk('GND', [(x, y), (x, 12.6)], SW_); via('GND', x, 12.6)
for r in ('R7', 'C5'):
    x, y = pad(r, 2); trk('GND', [(x, y), (x, 13.3)], SW_)
via('GND', 53.9, 13.3); via('GND', 51.4, 13.3)

# HAN_RX: R8 -> B.Cu along the bottom edge -> XIAO D10 (GPIO18)
trk('HAN_RX', [('R8', 2), (45.0, 14.375)], SW_); via('HAN_RX', 45.0, 14.375)
trk('HAN_RX', [(45.0, 14.375), (28.4, 14.375), (28.4, 25.4), (10.5, 25.4), (10.5, 3.0)], SW_, B)
via('HAN_RX', 10.5, 3.0); trk('HAN_RX', [(10.5, 3.0), ('U1', 11)], SW_)
via('HAN_RX', 28.4, 16.0); trk('HAN_RX', [(28.4, 16.0), ('TP3', 1)], SW_)

# Ground for the electrolytic capacitor
x, y = pad('C7', 2); trk('GND', [(x, y), (x + 2.2, y)], PW); via('GND', x + 2.2, y)

# ---------------------------------------------------------------- ground planes and antenna area
def zone(netname, layer, pts, rule=False, prio=0):
    z = pcbnew.ZONE(b)
    z.SetLayer(layer)
    ol = z.Outline(); ol.NewOutline()
    for x, y in pts: ol.Append(mm(x), mm(y))
    if rule:
        z.SetIsRuleArea(True)
        z.SetDoNotAllowCopperPour(True)
        z.SetDoNotAllowTracks(True); z.SetDoNotAllowVias(True)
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
# No copper under and in front of the XIAO antenna, both layers
zone(None, F, [(16.8, 0.0), (25.0, 0.0), (25.0, 21.5), (16.8, 21.5)], rule=True)

# Extra ground vias
for x, y in [(3.0, 25.5), (14.0, 1.2), (26.5, 1.5), (35.5, 1.2), (45.5, 1.2), (57.0, 1.2), (62.0, 2.0),
             (25.8, 19.5), (31.6, 25.0), (38.0, 24.8), (42.0, 24.8), (37.8, 15.6), (44.0, 11.0),
             (45.5, 6.0), (55.5, 11.3), (65.0, 12.6), (64.5, 17.0), (60.0, 26.5), (65.0, 26.5),
             (72.0, 14.0), (69.0, 24.5), (73.5, 24.5)]:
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
REFPOS = {'TP4': (48.6, 1.5, 0), 'JP2': (56.0, 2.4, 0), 'R4': (50.2, 5.05, 0), 'Q1': (45.6, 8.0, 90),
          'Q2': (51.0, 10.4, 0), 'R8': (49.6, 20.1, 0), 'C5': (51.6, 20.1, 0), 'R7': (53.7, 20.1, 0),
          'C4': (55.8, 20.1, 0), 'U2': (54.0, 21.8, 0), 'C13': (45.5, 27.0, 0), 'C6': (54.0, 27.0, 0),
          'R9': (58.9, 26.4, 0), 'U3': (34.5, 16.3, 0), 'C9': (37.5, 16.3, 0), 'C8': (33.0, 24.6, 0),
          'R6': (30.6, 15.6, 0), 'R5': (30.9, 23.9, 0), 'L1': (41.4, 20.5, 0), 'C10': (45.2, 24.9, 0),
          'C11': (48.9, 20.9, 90), 'JP1': (45.6, 17.0, 90), 'C12': (9.4, 1.4, 0)}
for r, (x, y, a_) in REFPOS.items():
    f = parts[r]; t = f.Reference(); t.SetPosition(P(x, y)); t.SetTextAngleDegrees(a_ - f.GetOrientationDegrees())

txt('HAN', 74.0, 1.6, size=1.0)
txt('USB', 2.6, 26.6, size=1.0)
txt('HAN reader XIAO ESP32-C6  rev B', 43.0, 1.6, pcbnew.B_SilkS, 1.0, 0, True)
txt('Aidon/Kaifa: powered by HAN.  Kamstrup: USB', 47.0, 22.6, pcbnew.B_SilkS, 0.8, 0, True)
txt('HAN RX = D10 (GPIO18)', 47.0, 24.0, pcbnew.B_SilkS, 0.8, 0, True)
txt('JP1/JP2: cut to measure current', 59.0, 12.4, pcbnew.B_SilkS, 0.8, 0, True)

if __name__ == '__main__':
    b.Save(OUT)
    b2 = pcbnew.LoadBoard(OUT)
    b2.BuildConnectivity()
    pcbnew.ZONE_FILLER(b2).Fill(b2.Zones())
    b2.Save(OUT)
    print('saved', OUT)
