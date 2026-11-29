#!/bin/bash
# roomtest.sh <outdir>: Dank Tomb from the picker, start, walk up through the first room exit;
# prints any Lua error from pico.log
OUT=$1; D=$(dirname $0)
rsync -az $D/../EBOOT.PBP moonfall@10.77.0.2:psp-easyrpg/ms/PSP/GAME/TUPRP-PICO8/
ssh moonfall@10.77.0.2 "bash -c 'rm -f ~/psp-easyrpg/ms/PSP/GAME/TUPRP-PICO8/rpgp-launch.txt ~/psp-easyrpg/ms/PSP/GAME/TUPRP-PICO8/pspurp-launch.txt ~/psp-easyrpg/ms/PSP/GAME/TUPRP-PICO8/cdata/*'"
$D/rplay.sh $OUT TUPRP-PICO8 0 "wait:6 kd:Right wait:0.4 ku:Right wait:0.5 kd:x wait:0.3 ku:x wait:8 kd:z wait:0.3 ku:z wait:4 kd:z wait:0.3 ku:z wait:3 shot:a kd:Up wait:8 shot:b ku:Up wait:3 shot:c"
grep -E 'printh|runtime error|Processing cart' $OUT/pico.log || echo "no error"
