#!/bin/zsh
# Link the translated game as it is played (work/lift/fast, port/lift.flags) into the test host.
set -e; cd "$(dirname $0)/../.."
CF=(-arch arm64 -std=gnu11 -w -O2 -fwrapv -fno-strict-aliasing -DRECOMP_MEM_BASE=0x100000000000ull -DEH32_STANDALONE $(cat port/lift.flags) -Iwork/port/gen -Ithird_party/pcrecomp/runtime/recomp32 -Itools/host -Iwork/lift/gen2)
# the host stands in for WinMain, so the lifted one gets another name
WM=$(grep -l "^void sub_008233E0(void) {" work/lift/gen2/recomp_0*.c); O=$(basename $WM .c).o
xcrun clang $CF -Dsub_008233E0=lifted_WinMain -c $WM -o work/host/winmain.o
xcrun clang $CF -c work/lift/gen2/recomp_dispatch.c -o work/host/dispatch.o
OBJ=(work/lift/fast/recomp_0*.o(N) work/host/dispatch.o); OBJ=(${OBJ:#work/lift/fast/$O})
[[ -n "$KEEP_EH" ]] || python3 tools/host/make_eh_mac.py   # KEEP_EH=1 builds a deliberately broken copy for control runs
xcrun clang $CF -Wl,-no_compact_unwind -o work/host/boot tools/host/guest.c tools/host/eh_mac.c tools/host/boot.c work/host/winmain.o $OBJ
if [[ "$1" == ehdiff ]]; then   # the exception differential test (tools/ehdiff_prep.py writes its sources)
  xcrun clang $CF -c work/host/ehdiff_gen.c -o work/host/ehdiff_gen.o
  xcrun clang $CF -DEHDIFF -Iwork/host -Wl,-no_compact_unwind -o work/host/ehdiff tools/host/guest.c tools/host/eh_mac.c tools/host/boot.c work/host/ehdiff_gen.o work/host/winmain.o $OBJ
fi
