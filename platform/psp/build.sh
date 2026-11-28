#!/bin/bash
# Builds platform/psp/EBOOT.PBP and verifies the import table. Usage: build.sh [make args]
set -e
cd "$(dirname "$0")"
export PSPDEV=${PSPDEV:-/mnt/coshdata/psp-easyrpg/tc/pspdev}
export PATH=$PSPDEV/bin:$PATH
nice -n 19 make -j${JOBS:-4} "$@"
rm -rf .chk && mkdir .chk && (cd .chk && unpack-pbp ../EBOOT.PBP >/dev/null)
python3 check-imports.py .chk/DATA.PSP psp-objdump | tail -5
ls -l EBOOT.PBP
