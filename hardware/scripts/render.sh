#!/bin/sh
# Quick 2D picture of a board: render.sh board.kicad_pcb out.png [layers]
set -e
L=${3:-F.Cu,B.Cu,F.Fab,F.SilkS,Edge.Cuts}
tmp=$(mktemp -d)
kicad-cli pcb export svg --exclude-drawing-sheet --page-size-mode 2 -l "$L" -o "$tmp/r.svg" "$1" >/dev/null 2>&1
rsvg-convert -w 1400 -b white "$tmp/r.svg" -o "$2"
rm -rf "$tmp"
