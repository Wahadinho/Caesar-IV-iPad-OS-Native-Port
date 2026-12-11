#!/bin/sh
# Compile translated C in parallel: lift_cc.sh <srcdir> <objdir> [extra flags]. -O1 unless OPT is set.
cd "$(dirname "$0")/.." || exit 1
if [ "$1" = -one ]; then b=$(basename "$2" .c); [ "$O/$b.o" -nt "$2" ] || xcrun clang -arch arm64 -std=gnu11 -w ${OPT:--O1} -fwrapv -fno-strict-aliasing -DRECOMP_MEM_BASE=0x100000000000ull $X -Ithird_party/pcrecomp/runtime/recomp32 -I"$S" -c "$2" -o "$O/$b.o" || echo "FAIL $b"; exit; fi
export S="$1" O="$2"; shift 2; export X="$*"; mkdir -p "$O"
ls "$S"/recomp_0*.c | tr '\n' '\0' | xargs -0 -P 8 -n 1 port/lift_cc.sh -one
