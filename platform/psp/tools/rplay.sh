#!/bin/bash
# rplay.sh <local outdir> <GAMEDIR> <model> "<steps>": runs tools/play2.sh on the build host (Xvfb :78),
# then copies the results (screenshots, pico.log, profile) back. The laptop runs no emulator.
OUT=$1; GD=$2; MODEL=$3; STEPS=$4; N=$(basename $OUT)
ROOT=$(cd "$(dirname "$0")/../../.." && pwd); [ -f "$ROOT/local.env" ] && . "$ROOT/local.env"
[ -n "$BUILD_HOST" ] || { echo "$(basename $0): BUILD_HOST is not set; see local.env.example" >&2; exit 1; }
H=$BUILD_HOST; RW=${REMOTE_WORKSPACE:-pspurp}   # emulator rig = <workspace> on the build host (ms/, out/, tools/play2.sh)
ssh $H "bash -c 'cd; cd $RW && rm -rf out/$N && mkdir -p out && rm -f ms/PSP/GAME/$GD/pico.log && GAMEDIR=$GD tools/play2.sh out/$N $MODEL \"$STEPS\" >/dev/null 2>&1; cp ms/PSP/GAME/$GD/pico.log out/$N/ 2>/dev/null; rm -f out/$N/ppsspp.log'" 2>&1 | grep -v kiro
mkdir -p $OUT && rsync -az $H:$RW/out/$N/ $OUT/
