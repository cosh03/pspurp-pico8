#!/bin/bash
# Builds platform/psp/EBOOT.PBP and verifies the import table. Usage: build.sh [make args]
set -e
cd "$(dirname "$0")"
ROOT=$(cd ../.. && pwd); [ -f "$ROOT/local.env" ] && . "$ROOT/local.env"
# toolchain: $PSPDEV, else <workspace>/tc/pspdev (workspace = parent of the repo), else /usr/local/pspdev
W=${PSPURP_WORKSPACE:-$(dirname "$ROOT")}; [ -z "$PSPDEV" ] && [ -d "$W/tc/pspdev" ] && PSPDEV=$W/tc/pspdev
export PSPDEV=${PSPDEV:-/usr/local/pspdev}
export PATH=$PSPDEV/bin:$PATH
nice -n 19 make -j${JOBS:-4} "$@"
rm -rf .chk && mkdir .chk && (cd .chk && unpack-pbp ../EBOOT.PBP >/dev/null)
python3 check-imports.py .chk/DATA.PSP psp-objdump | tail -5
ls -l EBOOT.PBP
