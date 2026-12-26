#!/usr/bin/env bash
set -euo pipefail

ROOT="$PWD"
SDK="$(xcrun --sdk iphoneos --show-sdk-path)"
JOBS="$(sysctl -n hw.ncpu)"
PREFIX="$ROOT/work/ios_deps"
SRC="$ROOT/work/ios_deps_src"
BLD="$ROOT/work/ios_deps_build"
IOS_MIN="15.0"

mkdir -p "$PREFIX" "$SRC" "$BLD"

COMMON_CMAKE=(
  -DCMAKE_SYSTEM_NAME=iOS
  -DCMAKE_OSX_SYSROOT="$SDK"
  -DCMAKE_OSX_ARCHITECTURES=arm64
  -DCMAKE_OSX_DEPLOYMENT_TARGET="$IOS_MIN"
  -DCMAKE_INSTALL_PREFIX="$PREFIX"
  -DCMAKE_PREFIX_PATH="$PREFIX"
  -DCMAKE_FIND_ROOT_PATH="$PREFIX;$SDK"
  -DCMAKE_IGNORE_PREFIX_PATH="/opt/homebrew;/usr/local"
  -DCMAKE_BUILD_TYPE=Release
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5
  -DBUILD_SHARED_LIBS=OFF
)

echo "=== 1/3 Build liblzma (xz) za iOS ARM64 ==="
if [ ! -f "$PREFIX/lib/liblzma.a" ]; then
  if [ ! -d "$SRC/xz" ]; then
    git clone --depth 1 --branch v5.8.1 https://github.com/tukaani-project/xz.git "$SRC/xz"
  fi
  rm -rf "$BLD/xz"
  cmake -S "$SRC/xz" -B "$BLD/xz" "${COMMON_CMAKE[@]}" \
    -DXZ_TOOL_XZ=OFF -DXZ_TOOL_XZDEC=OFF -DXZ_TOOL_LZMADEC=OFF -DXZ_TOOL_LZMAINFO=OFF \
    -DXZ_DOC=OFF -DXZ_NLS=OFF -DBUILD_TESTING=OFF
  cmake --build "$BLD/xz" -j"$JOBS"
  cmake --install "$BLD/xz"
fi

echo "=== 2/3 Build minimalni Boost 1.87.0 za iOS ARM64 ==="
if [ ! -f "$PREFIX/lib/libboost_iostreams.a" ] || [ ! -f "$PREFIX/lib/libboost_filesystem.a" ]; then
  if [ ! -d "$SRC/boost-1.87.0" ]; then
    curl -L --fail -o "$SRC/boost-1.87.0-cmake.tar.xz" \
      "https://github.com/boostorg/boost/releases/download/boost-1.87.0/boost-1.87.0-cmake.tar.xz"
    tar -xf "$SRC/boost-1.87.0-cmake.tar.xz" -C "$SRC"
    rm -f "$SRC/boost-1.87.0-cmake.tar.xz"
  fi
  rm -rf "$BLD/boost"
  cmake -S "$SRC/boost-1.87.0" -B "$BLD/boost" "${COMMON_CMAKE[@]}" \
    -DCMAKE_CXX_STANDARD=17 \
    -DBOOST_IOSTREAMS_ENABLE_ZLIB=ON \
    -DBOOST_IOSTREAMS_ENABLE_BZIP2=ON \
    -DBOOST_IOSTREAMS_ENABLE_LZMA=OFF \
    -DBOOST_IOSTREAMS_ENABLE_ZSTD=OFF \
    -DZLIB_INCLUDE_DIR="$SDK/usr/include" \
    -DZLIB_LIBRARY="$SDK/usr/lib/libz.tbd" \
    -DBZIP2_INCLUDE_DIR="$SDK/usr/include" \
    -DBZIP2_LIBRARY_RELEASE="$SDK/usr/lib/libbz2.tbd" \
  -DBZIP2_LIBRARY="$SDK/usr/lib/libbz2.tbd" \
  -DBZIP2_LIBRARIES="$SDK/usr/lib/libbz2.tbd" \
    -DBOOST_INCLUDE_LIBRARIES="iostreams;filesystem;date_time;system;program_options;foreach;lexical_cast;algorithm;ptr_container;crc;unordered;smart_ptr;range;scope_exit;utility;static_assert;type_traits;container"
  cmake --build "$BLD/boost" -j"$JOBS"
  cmake --install "$BLD/boost"
fi

echo "=== 3/3 Build libinnoextract.a za iOS ARM64 ==="
if [ ! -d "$ROOT/third_party/innoextract" ]; then
  git clone --depth 1 https://github.com/dscharrer/innoextract.git "$ROOT/third_party/innoextract"
fi

# Pripremi kopiju CMakeLists.txt za statičku biblioteku bez cli/main.cpp
cp -f "$ROOT/third_party/innoextract/CMakeLists.txt" "$BLD/innoextract_CMakeLists.orig" 2>/dev/null || true
python3 - <<'PY'
from pathlib import Path
p = Path("third_party/innoextract/CMakeLists.txt")
s = p.read_text(encoding="utf-8")
if "add_library(innoextract STATIC" not in s:
    s = s.replace("src/cli/main.cpp", "")
    s = s.replace("add_executable(innoextract", "add_library(innoextract STATIC")
    # Preskoči install(TARGETS innoextract ...) ako traži runtime destinaciju za exe
    s = s.replace("install(TARGETS innoextract RUNTIME DESTINATION", "# install(TARGETS innoextract RUNTIME DESTINATION")
    p.write_text(s, encoding="utf-8")
    print("OK: third_party/innoextract/CMakeLists.txt podešen za STATIC library.")
PY

rm -rf "$BLD/innoextract"
cmake -S "$ROOT/third_party/innoextract" -B "$BLD/innoextract" "${COMMON_CMAKE[@]}" \
  -DCMAKE_CXX_STANDARD=17 \
  -DUSE_LZMA=ON \
  -DUSE_STATIC_LIBS=ON \
  -DBoost_NO_SYSTEM_PATHS=ON \
  -DBOOST_ROOT="$PREFIX" \
  -DLIBLZMA_INCLUDE_DIR="$PREFIX/include" \
  -DLIBLZMA_LIBRARY="$PREFIX/lib/liblzma.a" \
  -DZLIB_INCLUDE_DIR="$SDK/usr/include" \
  -DZLIB_LIBRARY="$SDK/usr/lib/libz.tbd" \
  -DBZIP2_INCLUDE_DIR="$SDK/usr/include" \
  -DBZIP2_LIBRARY_RELEASE="$SDK/usr/lib/libbz2.tbd" \
  -DBZIP2_LIBRARY="$SDK/usr/lib/libbz2.tbd" \
  -DBZIP2_LIBRARIES="$SDK/usr/lib/libbz2.tbd" \
  -DIconv_INCLUDE_DIR="$SDK/usr/include" \
  -DIconv_LIBRARY="$SDK/usr/lib/libiconv.tbd"

cmake --build "$BLD/innoextract" -j"$JOBS"
cp -f "$BLD/innoextract/libinnoextract.a" "$PREFIX/lib/libinnoextract.a"
mkdir -p "$PREFIX/include/innoextract_gen"
cp -f "$BLD/innoextract/configure.hpp" "$PREFIX/include/innoextract_gen/" 2>/dev/null || true

echo "=== GOTOVO! Izgrađene iOS ARM64 biblioteke ==="
ls -lh "$PREFIX/lib/"*.a
lipo -info "$PREFIX/lib/libinnoextract.a" "$PREFIX/lib/liblzma.a" "$PREFIX/lib/libboost_iostreams.a" "$PREFIX/lib/libboost_filesystem.a"
echo "=== GENERATED HEADERS ==="
find "$BLD/innoextract" -name "*.hpp"
echo "=== EXTRACT.HPP ==="
cat "$ROOT/third_party/innoextract/src/cli/extract.hpp"
