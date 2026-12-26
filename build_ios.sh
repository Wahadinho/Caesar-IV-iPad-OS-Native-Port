#!/bin/bash
set -e
cd "$(dirname "$0")"

SDK=$(xcrun --sdk iphoneos --show-sdk-path)
CC="xcrun --sdk iphoneos clang -arch arm64 -miphoneos-version-min=16.0 -isysroot $SDK"
PC="third_party/pcrecomp/runtime"
W="$PC/win32hle"
G="work/ios/gen"
O="work/ios/obj"
LIFT_OBJ="work/ios/lift_obj"
DLLS="granny2 d3dx9_29 mss32 mssmp3 binkw32"

mkdir -p "$G" "$O" "$LIFT_OBJ"
python3 port/patch_runtime.py "$G"
python3 tools/host/make_eh_mac.py
python3 port/granny_timers.py work/lift/dll/granny2 > "$G/granny_timers.inc"
python3 port/gen_d3d9.py "$G/d3d9_gen.inc"
python3 port/link_tables.py "$G/tables.c" $DLLS

LFLAGS=$(cat port/lift.flags)
CF="-std=gnu11 -O3 -w -fwrapv -fno-strict-aliasing -DEH32_STANDALONE $LFLAGS -I$G -I$PC/recomp32 -I$W -Iwork/ios_inc -Ithird_party/inno -Ithird_party/mspack -Iport -Iwork/ios -Iwork/port -I$SDK/usr/include/libxml2"

echo "1/4 Kompajliranje rekompajliranog C koda igre za iOS..."
compile_dir() {
    local src="$1" out="$2"
    mkdir -p "$out"
    ls "$src"/recomp_0*.c | tr '\n' '\0' | xargs -0 -P "$(sysctl -n hw.ncpu)" -I {} bash -c '
        f="$1"; out="$2"; b=$(basename "$f" .c)
        [ "$out/$b.o" -nt "$f" ] || '"$CC"' '"$CF"' -I"$(dirname "$f")" -c "$f" -o "$out/$b.o"
    ' _ {} "$out"
}

compile_dir "work/lift/gen2" "$LIFT_OBJ/game"
for d in $DLLS; do
    compile_dir "work/lift/dll/$d" "$LIFT_OBJ/$d"
done

echo "2/4 Kompajliranje iOS hosta i Win32 HLE sloja..."
OURS_C="wide misc crt audio d3d9 xml script csharp nrbf dinput8 trackpad hotkeys animtables workers skeletons pulses draw walk fast coreaudio heapcheck"
OURS_M="gdi main_ios launcher_ios screen_ios settings_ios gamemenu_ios"
THEIRS="hle_path kernel32_ext user32 winmm ole32 advapi32 wsock32 pe_loader storage dinput dsound"
PATCHED="guest_mem host_lite module kernel32_crt kernel32 tables"

for f in $OURS_C; do
    $CC $CF -c "port/$f.c" -o "$O/$f.o"
done
for f in $OURS_M; do
    $CC $CF -fobjc-arc -c "port/$f.m" -o "$O/$f.o"
done
for f in $THEIRS; do
    $CC $CF -c "$W/$f.c" -o "$O/$f.o"
done
for f in $PATCHED; do
    $CC $CF -c "$G/$f.c" -o "$O/$f.o"
done
$CC $CF -c "tools/host/eh_mac.c" -o "$O/eh_mac.o"


rm -f "$O"/inno_*.o
for f in third_party/mspack/system.c third_party/mspack/cabd.c third_party/mspack/lzxd.c third_party/mspack/mszipd.c third_party/mspack/qtmd.c; do
    b=$(basename "$f" .c)
    $CC $CF -Ithird_party/mspack -c "$f" -o "$O/inno_$b.o"
done
xcrun --sdk iphoneos clang++ -std=c++17 -O2 -arch arm64 -miphoneos-version-min=15.0 \
    -Iwork/ios_deps/include -Iwork/ios_deps/include/innoextract_gen \
    -Ithird_party/innoextract/src -Ithird_party/inno -Ithird_party/mspack \
    -c third_party/inno/inno_wrapper.cpp -o "$O/inno_wrapper.o"

echo "3/4 Linkovanje iOS binarnog fajla..."
APP="work/ios/Payload/Caesar IV.app"
rm -rf "work/ios/Payload" "Caesar_IV_Lite_iPadOS_v1.0.2.ipa"
mkdir -p "$APP/Frameworks"

cp -f work/ios/libd3d9.dylib "$APP/Frameworks/libd3d9.dylib"
install_name_tool -id @executable_path/Frameworks/libd3d9.dylib "$APP/Frameworks/libd3d9.dylib"

find "$O" "$LIFT_OBJ" -name "*.o" > "$O/filelist.txt"
$CC -Wl,-no_compact_unwind -Wl,-stack_size,0x10000000 \
    -o "$APP/CaesarIV" \
    -filelist "$O/filelist.txt" \
    "$APP/Frameworks/libd3d9.dylib" \
    -framework UIKit -framework Foundation -framework QuartzCore -framework Metal \
    -framework CoreText -framework CoreGraphics -framework AudioToolbox -framework CoreImage -framework UniformTypeIdentifiers \
    work/ios_deps/lib/libinnoextract.a \
    work/ios_deps/lib/liblzma.a \
    work/ios_deps/lib/libboost_iostreams.a \
    work/ios_deps/lib/libboost_filesystem.a \
    work/ios_deps/lib/libboost_program_options.a \
    work/ios_deps/lib/libboost_date_time.a \
    work/ios_deps/lib/libboost_container.a \
    work/ios_deps/lib/libboost_atomic.a \
    work/ios_deps/lib/libboost_random.a \
    -lz -lbz2 -liconv -lxml2 -lc++

echo "4/4 Pakovanje Caesar_IV_Lite_iPadOS_v1.0.2.ipa..."
cp -f port/Info_ios.plist "$APP/Info.plist"
cp -f Launcher/*.jpeg Launcher/*.jpg "$APP/" 2>/dev/null || true
cp -f third_party/cinzel/Cinzel-Black.ttf "$APP/" 2>/dev/null || true


ICON="$PWD/icon.png"
if [ -f "$ICON" ]; then
    sips -s format png -z 180 180 "$ICON" --out "$APP/AppIcon.png" >/dev/null 2>&1 || true
fi

(cd work/ios && zip -qr ../../Caesar_IV_Lite_iPadOS_v1.0.2.ipa Payload)
ls -lh Caesar_IV_Lite_iPadOS_v1.0.2.ipa
echo "USPEH! Caesar_IV_Lite_iPadOS_v1.0.2.ipa je spreman za instalaciju na iPad!"

[ -f d3dx9_29.dll ] && cp -f d3dx9_29.dll "$APP/"
[ -f mtld3d_shaders.bin ] && cp -f mtld3d_shaders.bin "$APP/"
