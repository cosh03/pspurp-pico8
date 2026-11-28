#!/bin/bash
# rplay.sh <local outdir> <GAMEDIR> <model> "<steps>": runs tools/play2.sh on moonfall (Xvfb :78),
# then copies the results (screenshots, pico.log, profile) back. The laptop runs no emulator.
OUT=$1; GD=$2; MODEL=$3; STEPS=$4; N=$(basename $OUT)
ssh moonfall@10.77.0.2 "bash -c 'cd ~/psp-easyrpg && rm -rf out/$N && mkdir -p out && rm -f ms/PSP/GAME/$GD/pico.log && GAMEDIR=$GD tools/play2.sh out/$N $MODEL \"$STEPS\" >/dev/null 2>&1; cp ms/PSP/GAME/$GD/pico.log out/$N/ 2>/dev/null; rm -f out/$N/ppsspp.log'" 2>&1 | grep -v kiro
mkdir -p $OUT && rsync -az moonfall@10.77.0.2:psp-easyrpg/out/$N/ $OUT/
