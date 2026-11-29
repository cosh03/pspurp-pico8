#!/bin/bash
# Laptop side: rsync the repo to the build host, build there, fetch EBOOT + ELF back.
# Prefers moonfall (12 threads); falls back to a second build host when moonfall is unreachable.
set -e
R=/home/lish/psp-easyrpg/fake08-psp
EXC=(--exclude .git --exclude '*.o' --exclude '*.d' --exclude '*.elf' --exclude '*.PBP' --exclude .chk)
if timeout 10 ssh -o ConnectTimeout=6 -o BatchMode=yes moonfall@10.77.0.2 true 2>/dev/null; then
  H=moonfall@10.77.0.2; D=/home/moonfall/psp-easyrpg/fake08; SSH="ssh"
  ENV="PSPDEV=/home/moonfall/psp-easyrpg/tc/pspdev JOBS=10"
else
  H=user@fallback-host; D=pspurp/fake08; SSH="ssh"
  ENV="JOBS=4"
fi
echo "build host: $H"
rsync -az --delete "${EXC[@]}" -e "$SSH" $R/ $H:$D/
$SSH $H "bash -c 'cd $D/platform/psp && $ENV ./build.sh GIT_VERSION=$(git -C $R rev-parse --short HEAD)+ $*'" 2>&1 | grep -v '^psp-g++\|^psp-gcc\|kiro' | tail -40
rsync -az -e "$SSH" $H:$D/platform/psp/{EBOOT.PBP,fake08.elf} $R/platform/psp/
