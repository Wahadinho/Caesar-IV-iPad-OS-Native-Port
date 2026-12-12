#!/bin/sh
# Compile translated C in parallel: lift_cc.sh <srcdir> <objdir> [extra flags]. -O2 unless OPT is set; JOBS limits the parallel compiles. The speed switches are in lift.flags,
# and in our copy of recomp_types.h (patch_runtime.py); the Makefile uses both for our own files: the two sides must agree on where registers and floating-point values live.
cd "$(dirname "$0")/.." || exit 1
if [ "$1" = -one ]; then b=$(basename "$2" .c); [ "$O/$b.o" -nt "$2" ] && [ "$O/$b.o" -nt port/lift.flags ] && [ "$O/$b.o" -nt work/port/gen/recomp_types.h ] || xcrun clang -arch arm64 -std=gnu11 -w ${OPT:--O2} -fwrapv -fno-strict-aliasing -DRECOMP_MEM_BASE=0x100000000000ull $(cat port/lift.flags) $X -Iwork/port/gen -Ithird_party/pcrecomp/runtime/recomp32 -I"$S" -c "$2" -o "$O/$b.o" || echo "FAIL $b"; exit; fi
mkdir -p work/port/gen; python3 port/patch_runtime.py work/port/gen || exit 1
export S="$1" O="$2"; shift 2; export X="$*"; mkdir -p "$O"
ls "$S"/recomp_0*.c | tr '\n' '\0' | xargs -0 -P "${JOBS:-$(sysctl -n hw.ncpu)}" -n 1 port/lift_cc.sh -one
