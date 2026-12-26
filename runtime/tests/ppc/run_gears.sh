#!/bin/sh
# Runs the CD's gearsppc.exe (WarpOS, MiniGL, Warp3DPPC) in QEMU with the GL
# image, in the VM: needs amiga/ppc/build.sh and amiga/warp3d/build.sh first,
# `make GL=1 PPC=1 ... initramfs`, and the user's own gearsppc.exe and
# chrome.ppm in $GEARS (from the CD's Contribution/AmigaOS 3.9/Warp3D/Demo).
#   sh tests/ppc/run_gears.sh OUT [SECONDS] [ARGS...]
set -eu
cd "$(dirname "$0")/../.."
OUT=$1; SECONDS_RUN=${2:-420}
shift; [ $# -gt 0 ] && shift
GEARS=${GEARS:-$HOME/cd-ppc/Demo}
P=build/ppc W=build/warp3d
exec python3 tests/amiga_run.py --out "$OUT" \
  --file $P/powerpc.library:LIBS/powerpc.library --file $P/powerpc.elf:LIBS/powerpc.elf \
  --file $P/ppc.library:LIBS/ppc.library \
  --file $P/Warp3DPPC.library:LIBS/Warp3DPPC.library \
  --file $W/Warp3D.library:LIBS/Warp3D.library --file $W/warp3d.elf:LIBS/warp3d.elf \
  --file "$GEARS/gearsppc.exe" --file "$GEARS/chrome.ppm" --file $P/w3dppc_open --run w3dppc_open \
  --run "gearsppc.exe ${*:-}" --seconds "$SECONDS_RUN" -- --accel tcg --memory 1536 \
  --qemu=-vga --qemu=none --qemu=-device --qemu=virtio-vga ${TRACE:+--append=amithlon.ppc_trace} \
  --shots "$((SECONDS_RUN - 120)),$((SECONDS_RUN - 60)),$((SECONDS_RUN - 5))"
