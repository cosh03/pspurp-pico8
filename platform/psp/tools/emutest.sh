#!/bin/bash
# emutest.sh <outdir> [prof [lines]]: put the EBOOT on the build host's emulator memstick, boot Dank Tomb
# from the picker, start a game, walk around; prints the in-game stats lines (and a profile).
OUT=$1; D=$(dirname $0)
ROOT=$(cd "$(dirname "$0")/../../.." && pwd); [ -f "$ROOT/local.env" ] && . "$ROOT/local.env"
[ -n "$BUILD_HOST" ] || { echo "$(basename $0): BUILD_HOST is not set; see local.env.example" >&2; exit 1; }
H=$BUILD_HOST; RW=${REMOTE_WORKSPACE:-pspurp}   # emulator rig = <workspace> on the build host (ms/, out/, tools/play2.sh)
rsync -az $D/../EBOOT.PBP $H:$RW/ms/PSP/GAME/PSPURP-PICO8/
ssh $H "bash -c 'cd; cd $RW && rm -f ms/PSP/GAME/PSPURP-PICO8/pspurp-launch.txt'" 2>/dev/null
P=""; [ "$2" = prof ] && P="prof:25"
$D/rplay.sh $OUT PSPURP-PICO8 0 "wait:6 kd:Right wait:0.4 ku:Right wait:0.5 kd:x wait:0.3 ku:x wait:8 shot:title kd:z wait:0.3 ku:z wait:4 kd:z wait:0.3 ku:z wait:4 shot:start $P kd:Right wait:5 ku:Right kd:Down wait:5 ku:Down shot:walk kd:Left wait:5 ku:Left kd:Up wait:5 ku:Up wait:8 shot:end"
grep stats $OUT/pico.log
[ "$2" = prof ] && python3 $D/symprof.py $OUT/pcs.txt $D/../fake08.elf | head -${3:-45}
grep stats $OUT/pico.log | tail -n +3 | grep -o 'draws/s=[0-9.]*' | cut -d= -f2 | awk '{s+=$1;n++} END {if(n) printf "AVG draws/s over %d windows: %.1f\n", n, s/n}'
