#!/bin/bash
# roomtest.sh <outdir>: Dank Tomb from the picker, start, walk up through the first room exit;
# prints any Lua error from pico.log
OUT=$1; D=$(dirname $0)
ROOT=$(cd "$(dirname "$0")/../../.." && pwd); [ -f "$ROOT/local.env" ] && . "$ROOT/local.env"
[ -n "$BUILD_HOST" ] || { echo "$(basename $0): BUILD_HOST is not set; see local.env.example" >&2; exit 1; }
H=$BUILD_HOST; RW=${REMOTE_WORKSPACE:-pspurp}   # emulator rig = <workspace> on the build host (ms/, out/, tools/play2.sh)
rsync -az $D/../EBOOT.PBP $H:$RW/ms/PSP/GAME/PSPURP-PICO8/
ssh $H "bash -c 'cd; cd $RW && rm -f ms/PSP/GAME/PSPURP-PICO8/pspurp-launch.txt ms/PSP/GAME/PSPURP-PICO8/cdata/*'"
$D/rplay.sh $OUT PSPURP-PICO8 0 "wait:6 kd:Right wait:0.4 ku:Right wait:0.5 kd:x wait:0.3 ku:x wait:8 kd:z wait:0.3 ku:z wait:4 kd:z wait:0.3 ku:z wait:3 shot:a kd:Up wait:8 shot:b ku:Up wait:3 shot:c"
grep -E 'printh|runtime error|Processing cart' $OUT/pico.log || echo "no error"
