#!/usr/bin/env python3
"""DRC from the command line (kicad-cli 7 has no drc command).

    python3 drc.py ../rev-B/HAN-XIAO-C6-revB.kicad_pcb

Prints the summary lines and a count per violation type. The full report is written next to
the board as <board>.drc.rpt (ignored by git).
"""
import collections, re, sys
import pcbnew

board = sys.argv[1]
out = board.rsplit('.', 1)[0] + '.drc.rpt'
pcbnew.WriteDRCReport(pcbnew.LoadBoard(board), out, pcbnew.EDA_UNITS_MILLIMETRES, True)
txt = open(out).read()
print('\n'.join(l for l in txt.splitlines() if l.startswith('**')))
print(dict(collections.Counter(re.findall(r'^\[(\w+)\]', txt, re.M))))
