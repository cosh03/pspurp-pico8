#!/bin/bash
# Laptop side: rsync the repo to the build host, build there, fetch EBOOT + ELF back.
# Settings come from the untracked <repo root>/local.env (see local.env.example). Uses BUILD_HOST; if it is
# unreachable and FALLBACK_HOST is set, builds there instead. The repo goes to <workspace>/fake08 on the host.
set -e
R=$(cd "$(dirname "$0")/../.." && pwd); [ -f "$R/local.env" ] && . "$R/local.env"
[ -n "$BUILD_HOST" ] || { echo "sync.sh: BUILD_HOST is not set (ssh target of the build host); see local.env.example" >&2; exit 1; }
EXC=(--exclude .git --exclude /local.env --exclude '*.o' --exclude '*.d' --exclude '*.elf' --exclude '*.PBP' --exclude .chk)
if [ -z "$FALLBACK_HOST" ] || timeout 10 ${BUILD_SSH:-ssh} -o ConnectTimeout=6 -o BatchMode=yes $BUILD_HOST true 2>/dev/null; then
  H=$BUILD_HOST; D=${REMOTE_WORKSPACE:-pspurp}/fake08; SSH=${BUILD_SSH:-ssh}; ENV="JOBS=${BUILD_JOBS:-4}"
else
  H=$FALLBACK_HOST; D=${FALLBACK_WORKSPACE:-${REMOTE_WORKSPACE:-pspurp}}/fake08; SSH=${FALLBACK_SSH:-ssh}; ENV="JOBS=${FALLBACK_JOBS:-4}"
fi
echo "build host: $H"
rsync -az --delete "${EXC[@]}" -e "$SSH" $R/ $H:$D/
$SSH $H "bash -c 'cd; cd $D/platform/psp && $ENV ./build.sh GIT_VERSION=$(git -C $R rev-parse --short HEAD)+ $*'" 2>&1 | grep -v '^psp-g++\|^psp-gcc\|kiro' | tail -40
rsync -az -e "$SSH" $H:$D/platform/psp/{EBOOT.PBP,fake08.elf} $R/platform/psp/
