#!/bin/bash
# Packs the installer for players: installer/make.sh makes work/installer/Caesar IV Installer.app and the .zip of it to share. It holds our own code, the
# projects that code uses, and what build.sh would otherwise download, but nothing of the game: the player's own copy is translated on their Mac.
# SIGN="Developer ID Application: <name>" signs it for downloading (docs/playable-results.md, "The installer"); without it, the signature is ad hoc.
set -e; cd "$(dirname "$0")/.."
T=work/installer; A="$T/Caesar IV Installer.app" G=$T/mtld3d; R="$A/Contents/Resources"; S="$R/source"; SIGN=${SIGN:--}
for d in /opt/homebrew/opt/rustup/bin "$HOME/.cargo/bin"; do [ -x "$d/rustup" ] && PATH="$d:$PATH"; done
PY=work/venv/bin/python; CRATES=${CARGO_HOME:-$HOME/.cargo}/registry/src

# The graphics library, built in a copy of its own: without the packer's folders in its messages
mkdir -p $T; rev=$(git -C third_party/mtld3d rev-parse HEAD); [ -d $G ] || git clone -q --no-checkout third_party/mtld3d $G
git -C $G cat-file -e "$rev" 2>/dev/null || git -C $G fetch -q origin "$rev"; git -C $G checkout -q "$rev"
u=$'\x1f'; export CARGO_ENCODED_RUSTFLAGS="--remap-path-prefix=$HOME=home${u}--remap-path-prefix=$PWD/$G=mtld3d${u}--remap-path-prefix=$CRATES=crates"
export CFLAGS="-ffile-prefix-map=$CRATES=crates" CXXFLAGS="-ffile-prefix-map=$CRATES=crates"
make -C $G RUST_STABLE=1.100 native-d3d > $T/mtld3d.log 2>&1 || { tail -15 $T/mtld3d.log; exit 1; }
D=$G/windows/target/native/aarch64-apple-darwin/release/libd3d9.dylib

# The app
rm -rf "work/installer/Caesar IV Installer.app"; mkdir -p "$A/Contents/MacOS" "$S/carried/python"
put() { local from=$1 to=$2; shift 2; mkdir -p "$S/$to"; git -C "$from" ls-files -z -- "$@" | rsync -a --from0 --files-from=- "$from/" "$S/$to/"; }      # <folder> <its place in source> <what git has of...>
put . . build.sh tools port LICENSE
put third_party/pcrecomp third_party/pcrecomp tools/lift tools/disasm tools/cpp tools/pe runtime LICENSE LICENSES NOTICE
put third_party/mtld3d third_party/mtld3d windows/types/src LICENSE
xcrun strip -S -o "$S/carried/libd3d9.dylib" $D 2>/dev/null; P=$(echo work/venv/lib/python*/site-packages); cp -R $P/capstone $P/pefile.py $P/ordlookup "$S/carried/python/"
rm -rf "$S/carried/python/capstone/include"; find "$S/carried/python" -name __pycache__ -prune -exec rm -r {} +
printf 'pcrecomp %s\nmtld3d %s\nport %s\n' "$(git -C third_party/pcrecomp rev-parse HEAD)" "$rev" "$(git rev-list --count HEAD)" > "$S/carried/versions"
$PY installer/licences.py $G/windows/Cargo.toml $P > "$R/Licences.txt"
cp installer/Info.plist "$A/Contents/Info.plist"; plutil -replace CFBundleVersion -string "$(git rev-list --count HEAD)" "$A/Contents/Info.plist"
xcrun clang -arch arm64 -mmacosx-version-min=26.0 -O2 -Wall -fobjc-arc -framework AppKit -framework UniformTypeIdentifiers -o "$A/Contents/MacOS/Caesar IV Installer" installer/main.m
xcrun clang -arch arm64 -fobjc-arc -framework AppKit -o $T/icon tools/icon.m; $T/icon $T/icon.iconset; iconutil -c icns -o "$R/Installer.icns" $T/icon.iconset

# Nothing of the game, and nothing of this Mac, may be in it
if grep -rlaF "$HOME" "$A"; then echo "the files above hold this Mac's folders"; exit 1; fi
if [ -d original/game ]; then
    [ -s $T/game.md5 ] || find -L original -type f -size +0 -exec md5 -q {} + | sort -u > $T/game.md5
    find "$A" -type f -size +0 -exec md5 -r {} + | sort | join - $T/game.md5 | grep . && { echo "the files above are the game's"; exit 1; }
fi
! find "$A" -iname '*.exe' -o -iname '*.dll' -o -iname 'recomp_0*' | grep . || { echo "the files above don't belong in it"; exit 1; }

sign() { if [ "$SIGN" = - ]; then codesign -f -s - "$@"; else codesign -f -s "$SIGN" --options runtime --timestamp "$@"; fi; }
sign "$S/carried/libd3d9.dylib" "$S/carried/python/capstone/lib/libcapstone.dylib" 2>/dev/null; sign "$A" 2>/dev/null; codesign --verify --deep --strict "$A"
rm -f "work/installer/Caesar IV Installer.zip"; ditto -c -k --keepParent "$A" "$T/Caesar IV Installer.zip"
echo "$T/Caesar IV Installer.zip, $(du -h "$T/Caesar IV Installer.zip" | cut -f1 | tr -d ' ')"
