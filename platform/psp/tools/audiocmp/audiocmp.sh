#!/bin/bash
# On a Linux host with g++: compares the synth output of this tree with upstream (git HEAD of
# jtothebell/fake-08 = the "upstream" branch) for a cart. Usage: audiocmp.sh <repo> <cart> <pattern> <secs> [sfx]
set -e
R=$1; W=$(mktemp -d)
mkdir -p $W/new $W/old
cp $R/source/* $W/new/
cp -r $R/source/* $W/old/
for f in Audio.cpp Audio.h PicoRam.h synth.cpp synth.h filter.cpp filter.h; do git -C $R show upstream:source/$f > $W/old/$f; done
for v in new old; do
  DEF=""; [ $v = new ] && DEF=-DHAVE_RATESHIFT
  g++ $DEF -O2 -std=gnu++17 -fpermissive -w -DMINIZ_NO_TIME -fwrapv -DZ8LUA_WRAPV -I$W/$v -I$R/libs/z8lua -I$R/libs/lodepng -I$R/libs/simpleini -I$R/libs/miniz \
    $R/platform/psp/tools/audiocmp/render.cpp $W/$v/cart.cpp $W/$v/Audio.cpp $W/$v/synth.cpp $W/$v/filter.cpp $W/$v/mathhelpers.cpp \
    $W/$v/filehelpers.cpp $W/$v/logger.cpp $W/$v/stringToDataHelpers.cpp $W/$v/emojiconversion.cpp $W/$v/nibblehelpers.cpp \
    $R/libs/lodepng/lodepng.cpp -o $W/r_$v
  if [ $v = new ]; then $W/r_$v $2 $3 $4 $W/$v.raw ${5:-}; else env -u F08_RATESHIFT $W/r_$v $2 $3 $4 $W/$v.raw ${5:-}; fi
done
python3 - $W/new.raw $W/old.raw ${F08_RATESHIFT:+1} <<'PY'
import sys, struct, math
half = len(sys.argv) > 3
a = struct.unpack('<%dh' % (len(open(sys.argv[1],'rb').read())//2), open(sys.argv[1],'rb').read())
b = struct.unpack('<%dh' % (len(open(sys.argv[2],'rb').read())//2), open(sys.argv[2],'rb').read())
if half:  # new is 11025 Hz: compare loudness envelopes only, upsampling new by repetition
    a = [x for x in a for _ in (0, 1)]
n = min(len(a), len(b))
ea = sum(x*x for x in a[:n]); eb = sum(x*x for x in b[:n]); d = sum((a[i]-b[i])**2 for i in range(n))
dot = sum(a[i]*b[i] for i in range(n))
print(f"samples {n}  rms new {math.sqrt(ea/n):.0f} old {math.sqrt(eb/n):.0f}  diff rms {math.sqrt(d/n):.1f}  correlation {dot/math.sqrt(ea*eb+1e-9):.5f}")
# loudness envelope (10 ms windows): follows note timing/volume, not oscillator phase
W = 220
ea_ = [math.sqrt(sum(x*x for x in a[i:i+W])/W) for i in range(0, n-W, W)]
eb_ = [math.sqrt(sum(x*x for x in b[i:i+W])/W) for i in range(0, n-W, W)]
ma = sum(ea_)/len(ea_); mb = sum(eb_)/len(eb_)
num = sum((x-ma)*(y-mb) for x, y in zip(ea_, eb_)); den = math.sqrt(sum((x-ma)**2 for x in ea_)*sum((y-mb)**2 for y in eb_))
print(f"envelope correlation {num/den:.4f}")
for s in range(0, len(ea_) // 500):
    x = ea_[s*500:(s+1)*500]; y = eb_[s*500:(s+1)*500]
    mx = sum(x)/len(x); my = sum(y)/len(y)
    c = sum((i-mx)*(j-my) for i, j in zip(x, y)) / (math.sqrt(sum((i-mx)**2 for i in x)*sum((j-my)**2 for j in y)) + 1e-9)
    print(f"  env {s*5:3d}-{s*5+5}s corr {c:.4f}")
# per-second correlation to spot drift
for s in range(0, n // 22050):
    x = a[s*22050:(s+1)*22050]; y = b[s*22050:(s+1)*22050]
    c = sum(i*j for i, j in zip(x, y)) / math.sqrt(sum(i*i for i in x) * sum(j*j for j in y) + 1e-9)
    print(f"  {s:3d}s corr {c:.4f}")
PY
rm -rf $W
