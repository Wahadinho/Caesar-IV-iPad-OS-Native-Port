#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

IOS_MIN="${IOS_MIN:-16.0}"
SHIM_INC="$ROOT/shims"
CG_SHIM="$ROOT/shims/cg_shim.m"

mkdir -p third_party/mtld3d/windows/target/ios work/ios
(cd third_party/mtld3d/windows && \
  MTLD3D_NATIVE_D3D=1 \
  IPHONEOS_DEPLOYMENT_TARGET="$IOS_MIN" \
  CXXFLAGS_aarch64_apple_ios="-I$SHIM_INC" \
  cargo rustc --color never --profile production -p d3d9 \
    --target aarch64-apple-ios --target-dir target/ios \
    --crate-type staticlib -- --print native-static-libs \
    > target/ios/ios-d3d9-build.txt 2>&1)

LIBS=$(sed -n 's/^note: native-static-libs: //p' third_party/mtld3d/windows/target/ios/ios-d3d9-build.txt | tail -n 1)

xcrun -sdk iphoneos clang -arch arm64 -miphoneos-version-min="$IOS_MIN" \
  -fobjc-arc -O2 -c "$CG_SHIM" -o work/ios/cg_shim.o

xcrun -sdk iphoneos clang -arch arm64 -miphoneos-version-min="$IOS_MIN" \
  -dynamiclib -nodefaultlibs -Wl,-dead_strip -Wl,-no_warn_duplicate_libraries \
  -Wl,-install_name,@executable_path/Frameworks/libd3d9.dylib \
  -Wl,-exported_symbol,_Direct3DCreate9 -Wl,-u,_Direct3DCreate9 \
  -Wl,-exported_symbol,_Direct3DCreate9Ex -Wl,-u,_Direct3DCreate9Ex \
  -Wl,-exported_symbol,_Direct3DCreate8 -Wl,-u,_Direct3DCreate8 \
  -Wl,-exported_symbol,_mtld3d_set_lock_memory_source -Wl,-u,_mtld3d_set_lock_memory_source \
  -o work/ios/libd3d9.dylib \
  third_party/mtld3d/windows/target/ios/aarch64-apple-ios/production/libd3d9.a \
  work/ios/cg_shim.o \
  $LIBS -framework UIKit

echo "OK: work/ios/libd3d9.dylib izgrađen uspešno."
