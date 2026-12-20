#!/bin/bash
# Makes Caesar IV.app from your own copy of Caesar IV: ./build.sh "/where/to/put/the/app" "/path/to/Caesar IV"
# The second path is a disk image (.dmg, .iso) or a setup program (.exe) with the game, or the folder it is installed in.
# The app holds a copy of the game. Once it is there, the first path is enough: after `git pull`, ./build.sh "/where/the/app/is" updates it.
# It only does what is missing or has changed, and goes on where it stopped. What it makes on the way stays in work/ here; only a Rust you already have
# gets version 1.100 beside its own. For work on the port, DEV=1 ./build.sh takes the game from original/ here and makes both programs, but no app.
# The installer (installer/) runs this too. It has a folder "carried", with all that is downloaded otherwise, and sets CHECK=1 to only look at
# the paths and the game, DLL to a d3dx9_29.dll the player chose, and AGAIN to its own words for running this again.
EXE=0b3d2bb92330aa8f974d70bfd4736b1d; D3DX=99f4fc172a5ace36cf00aa7038d23f2c      # the two files the port is made for (MD5)
PC=third_party/pcrecomp/tools; PY=work/venv/bin/python
O=work/build/original      # links to the game and to d3dx9_29.dll, which are only read through them
DYLIB=third_party/mtld3d/windows/target/native/aarch64-apple-darwin/release/libd3d9.dylib
fail() { printf '\nStopped: %s\n' "$1" >&2; [ $BASH_SUBSHELL = 0 ] || kill $$; exit ${2:-1}; }      # in a part that runs beside others, stop those too
usage='./build.sh "/where/to/put/the/app" "/path/to/Caesar IV"'; where=$1 game=$2 again=${AGAIN:-Run the same command again}
if [ -z "$DEV" ]; then      # paths as they are seen from where the script was called
    [ -n "$where" ] || fail "name a folder for the app, and your copy of Caesar IV: $usage"
    [ ! -f "$where/CaesarIV.exe" ] || fail "\"$where\" is the game's own folder. First name a folder for the app, then the game: $usage"
    case $where in /*) ;; *) where=$PWD/$where;; esac
    case $game in ""|/*) ;; *) game=$PWD/$game;; esac
    [ -z "$game" ] || [ -r "$game" ] || fail "there is no \"$2\", or it can't be read."
    [ ! -d "$game" ] || game=$(cd "$game" && pwd -P)
fi
cd "$(dirname "$0")" || exit 1
if [ -d carried ]; then PY=python3; export PYTHONPATH="$PWD/carried/python" PYTHONDONTWRITEBYTECODE=1; fi
version() {      # of pcrecomp, mtld3d or port: the commit, and for port the number of commits
    if [ -d carried ]; then sed -n "s/^$1 //p" carried/versions; elif [ "$1" = port ]; then git rev-list --count HEAD; else git -C "third_party/$1" rev-parse HEAD; fi
}

# step <name> <what it does> <its input files> <command...>: runs the command, unless it ended well before with the same inputs
step() {
    local name=${1:?} what=$2 in=$3 want; shift 3
    want=$({ declare -f "$1"; echo "$@"; version pcrecomp; cat /dev/null $in; } | md5 -q)
    [ "$(cat "work/build/$name" 2>/dev/null)" = "$want" ] && return
    rm -f "work/build/${name:?}"; ( set -e; "$@" ) > "work/build/$name.log" 2>&1
    if [ $? != 0 ]; then tail -15 "work/build/$name.log"; fail "$what didn't work. The whole log is work/build/$name.log. $again to go on from here."; fi
    echo "$want" > "work/build/$name"; echo "  done $what"
}

python_tools() { python3 -m venv --clear work/venv; $PY -m pip install --disable-pip-version-check capstone==5.0.9 pefile==2024.8.26; }
graphics() {
    if ! command -v rustup; then      # none on this Mac: one for this folder only
        export RUSTUP_HOME="$PWD/work/rust/rustup" CARGO_HOME="$PWD/work/rust/cargo" RUSTUP_INIT_SKIP_PATH_CHECK=yes; PATH="$CARGO_HOME/bin:$PATH"
        if [ ! -x "$CARGO_HOME/bin/rustup" ]; then
            mkdir -p work/rust; curl -fsSL -o work/rust/rustup-init https://static.rust-lang.org/rustup/dist/aarch64-apple-darwin/rustup-init; chmod +x work/rust/rustup-init
            work/rust/rustup-init -y --no-modify-path --profile minimal --default-toolchain none
        fi
    fi
    rustup toolchain install 1.100 --profile minimal; make -C third_party/mtld3d RUST_STABLE=1.100 native-d3d
}
functions() {      # the copy protection marks the game's sections as data, so this works on copies with corrected headers
    local L=work/lift; mkdir -p $L
    $PY tools/make_analysis_copy.py $O/game/CaesarIV.exe $L/C4a.exe
    $PY $PC/cpp/rtti.py $L/C4a.exe -o $L/rtti.json --seeds $L/rtti_seeds.json --names $L/rtti_names.json
    $PY $PC/cpp/vtable_scan.py $L/C4a.exe --seeds $L/vt_seeds.json -o $L/vtables.json
    $PY -c "import json; json.dump(sorted({e['address'] for f in ('rtti', 'vt') for e in json.load(open(f'work/lift/{f}_seeds.json')) if 0x401000 <= e['address'] < 0x9959aa} | {0x6ac89f}), open('work/lift/seeds.json', 'w'))"
    $PY tools/make_analysis_copy.py $O/game/CaesarIV.exe $L/C4l.exe game-only
    $PY tools/eh_seeds.py $O/game/CaesarIV.exe $L/seeds.json $L/seeds_all.json
    $PY tools/disasm.py $L/C4l.exe --seed-functions $L/seeds_all.json -o $L/functions.json
    $PY tools/add_function.py 726FD0      # only a pointer leads to this one
}
translate() {
    $PY tools/make_analysis_copy.py $O/game/CaesarIV.exe work/lift/C4l.exe game-only; $PY tools/patch_game.py
    rm -f work/lift/gen2/recomp_0*.c work/lift/mt/recomp_0*.o work/lift/fast/recomp_0*.o; mkdir -p work/lift/gen2
    $PY tools/run_lift.py work/lift/C4l.exe work/lift/functions.json work/lift/gen2
}
library() {      # <dll> <name> <its address in the game's memory>
    rm -f work/lift/dll/"${2:?}"/recomp_0*.c work/lift/dll/"${2:?}"/mt/recomp_0*.o work/lift/dll/"${2:?}"/fast/recomp_0*.o; $PY tools/lift_dll.py "$@"
}
compile() {      # <folder for the objects> [flags]. lift_cc.sh skips what is compiled already, and prints FAIL for a file that doesn't compile
    local to=$1 d; shift; port/lift_cc.sh work/lift/gen2 work/lift/$to -Ithird_party/pcrecomp/runtime/win32hle "$@"
    for d in $LIBRARIES; do port/lift_cc.sh work/lift/dll/$d work/lift/dll/$d/$to "$@"; done
}
whole_game() {
    step functions "finding the game's functions" "$O/game/CaesarIV.exe tools/make_analysis_copy.py tools/eh_seeds.py tools/disasm.py tools/add_function.py" functions
    step translate "translating the game to C" "$O/game/CaesarIV.exe work/lift/functions.json tools/make_analysis_copy.py tools/patch_game.py tools/run_lift.py tools/eh_frames.py" translate
}
one_library() { step "$2" "translating the library $2" "$1 tools/lift_dll.py tools/disasm.py tools/eh_frames.py" library "$@"; }
side_by_side() { if [ $mem -ge 16 ]; then "$@" & running="$running $!"; else "$@"; fi; }      # with less memory, one after another
build_program() {      # <folder for the objects> <what> <make's arguments>
    local to=$1 what=$2; shift 2
    { compile $to ${1:+-DRECOMP_THREADS} && make -f port/Makefile "$@" -j$cpus; } > work/build/$to.log 2>&1 && ! grep -q '^FAIL' work/build/$to.log ||
        { grep -A3 'FAIL\|error' work/build/$to.log | head -15; fail "compiling didn't work. The whole log is work/build/$to.log. $again to go on from here."; }
    echo "  done $what"
}

put() { cp -c "$1" "$2.new" 2>/dev/null || cp "$1" "$2.new"; mv -f "$2.new" "$2"; }      # never half a file, and never in place: a program in use keeps its own
app_files() {
    local to="$app/Contents/MacOS" res="$app/Contents/Resources" t=work/build/app d; mkdir -p "$to" "$res/original" "$res/work/lift/dll" $t
    if [ ! -f "$res/original/game/CaesarIV.exe" ]; then      # with -c, the copy takes no space on the same disk
        rm -rf "$app/Contents/Resources/original/game.new"; cp -cR "$game" "$res/original/game.new" 2>/dev/null || { rm -rf "$app/Contents/Resources/original/game.new"; cp -R "$game" "$res/original/game.new"; }
        put "$dll" "$res/original/d3dx9_29.dll"; mv "$res/original/game.new" "$res/original/game"
    fi
    put work/lift/C4l.exe "$res/work/lift/C4l.exe"; for d in $LIBRARIES; do put work/lift/dll/$d.dll "$res/work/lift/dll/$d.dll"; done
    xcrun clang -arch arm64 -O2 -dynamiclib -Wl,-reexport-lSystem -install_name @executable_path/libprogram.dylib -o $t/libprogram.dylib port/program.c
    cp work/port/libd3d9.dylib $t/libd3d9.dylib; install_name_tool -change /usr/lib/libSystem.B.dylib @executable_path/libprogram.dylib $t/libd3d9.dylib
    codesign -f -s - $t/libprogram.dylib $t/libd3d9.dylib; put $t/libprogram.dylib "$to/libprogram.dylib"; put $t/libd3d9.dylib "$to/libd3d9.dylib"; put work/port/caesar4-mt "$to/Caesar IV"
    xcrun clang -arch arm64 -fobjc-arc -framework AppKit -o $t/icon tools/icon.m
    $t/icon $t/icon.iconset "$game/Data/Graphics/interface/backgrounds/splash_1_1.tga"; iconutil -c icns -o $t/icon.icns $t/icon.iconset; put $t/icon.icns "$res/Caesar IV.icns"
    cp port/Info.plist $t/Info.plist; plutil -replace CFBundleVersion -string "$(version port)" $t/Info.plist; put $t/Info.plist "$app/Contents/Info.plist"
    xattr -dr com.apple.quarantine "$app" || true; codesign -f -s - "$app"; touch "$app"      # a downloaded game's mark would stop the app from opening
}
make_app() {
    local old=work/port/user new="$HOME/Library/Application Support/Caesar IV"
    ( set -e; app_files ) > work/build/app.log 2>&1
    [ $? = 0 ] || { tail -15 work/build/app.log; fail "making the app didn't work. The whole log is work/build/app.log."; }
    if [ -d $old/game ] && [ ! -e "$new" ]; then cp -R $old "$new" && echo "  your saves and settings from port/play.sh were copied for the app"; fi
    echo "  done making the app"
}

# 1. What the build needs
[ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] || fail "this needs a Mac with Apple silicon."
xcrun clang --version > /dev/null 2>&1 || fail "Apple's command line tools are missing. Install them with: xcode-select --install"
[ -d carried ] || git rev-parse --git-dir > /dev/null 2>&1 || fail "this folder was not made with git. Get it with: git clone https://github.com/ostoich/caesar4-mac.git"
! pgrep -f '^work/port/caesar4|/Caesar IV.app/Contents/MacOS/' > /dev/null || fail "the game is running. Quit it first."
[ -f work/port/caesar4-mt ] || [ "$(df -k . | awk 'NR == 2 { print $4 }')" -gt 5000000 ] || fail "this needs 5 GB of free disk space."
for d in /opt/homebrew/opt/rustup/bin "$HOME/.cargo/bin"; do [ -x "$d/rustup" ] && PATH="$d:$PATH"; done

# 2. The game: the copy that is in the app already, or else what was named: a folder, a disk image or a setup program. The game in the last two goes
# to work/build/unpacked, where later runs find it again
exe_in() { find "$1" -maxdepth 5 -type f -iname CaesarIV.exe 2>/dev/null | head -1; }
setups_in() { find "$1" -maxdepth 2 -type f \( -iname '*.exe' -o -iname '*.msi' \) -size +20M 2>/dev/null | head -5; }      # the game is over 1 GB: smaller ones are something else
dll_from() {      # <folder>: d3dx9_29.dll out of Microsoft's DirectX package, which setups of games bring along, into work/build/directx
    local to=work/build/directx p; mkdir -p $to; p=$(find "$1" -maxdepth 4 -type f -iname '*eb2006_d3dx9_29_x86.cab' 2>/dev/null | head -1)
    if [ -z "$p" ]; then
        p=$(find "$1" -maxdepth 4 -type f -iname 'directx*redist*.exe' 2>/dev/null | head -1); [ -n "$p" ] || return
        /usr/bin/tar -xqOf "$p" '*eb2006_d3dx9_29_x86.cab' > $to/x86.cab; p=$to/x86.cab
    fi
    /usr/bin/tar -xOf "$p" d3dx9_29.dll > $to/d3dx9_29.dll
}
unpack() {      # <setup program or archive> <empty folder>
    local inno=carried/innoextract; [ -x $inno ] || inno=$(command -v innoextract)
    if [ -n "$inno" ] && "$inno" --silent --list "$1" > /dev/null 2>&1; then "$inno" --silent --extract --output-dir "$2" "$1"; return; fi
    /usr/bin/tar -xf "$1" -C "$2" && return      # zip, 7-Zip, cabinet and RAR, also as a program that unpacks itself
    [ -n "$inno" ] || ! LC_ALL=C grep -qaF 'Inno Setup Setup Data' "$1" || return 3; return 1
}
take() {      # <what was named> <how deep we are>: puts the game at work/build/unpacked
    local to=work/build/unpacking/$2 f m was got=2 list
    case $(echo "$1" | tr A-Z a-z) in
    *.dmg|*.iso|*.cdr|*.img)
        hdiutil info | grep -qF "$1" && was=1      # the player has it open: leave it so
        m=$(hdiutil attach -nobrowse -readonly -plist "$1" < /dev/null | python3 -c 'import plistlib, sys; print(next(e["mount-point"] for e in plistlib.loads(sys.stdin.buffer.read())["system-entities"] if "mount-point" in e))') || return 1
        take "$m" $(($2 + 1)); got=$?; [ -n "$was" ] || hdiutil detach "$m" > /dev/null || hdiutil detach -force "$m" > /dev/null; return $got;;
    esac
    if [ -d "$1" ]; then dll_from "$1"; f=$(exe_in "$1"); [ -z "$f" ] || { cp -cR "$(dirname "$f")" work/build/unpacked 2>/dev/null || cp -R "$(dirname "$f")/" work/build/unpacked; return; }; to=$1
    else mkdir -p "$to"; unpack "$1" "$to" || return; dll_from "$to"; f=$(exe_in "$to"); [ -z "$f" ] || { mv "$(dirname "$f")" work/build/unpacked; return; }; fi
    list=$(setups_in "$to"); [ "$2" -lt 4 ] && [ -n "$list" ] || return 2
    while IFS= read -r f; do take "$f" $(($2 + 1)); got=$?; [ $got != 0 ] || return 0; done <<< "$list"; return $got
}
find_game() {      # turns $game, as it was named, into the folder with CaesarIV.exe
    local named=$game mark f; case $(echo "$game" | tr A-Z a-z) in */caesariv.exe) game=$(dirname "$game"); return;; esac
    if [ -d "$game" ]; then f=$(exe_in "$game"); [ -z "$f" ] || { game=$(dirname "$f"); return; }; [ -n "$(setups_in "$game")" ] || fail "there is no Caesar IV in \"$game\"."; fi
    [ -z "$CHECK" ] || exit 0      # unpacking takes a while: that is for the build itself
    mark=$(stat -f '%N %z %m' "$named"); game=$PWD/work/build/unpacked; [ "$(cat work/build/unpacked.from 2>/dev/null)" != "$mark" ] || return
    echo "Unpacking $(basename "$named")."; rm -rf work/build/unpacked work/build/unpacking work/build/unpacked.from; take "$named" 1 2> work/build/unpack.log; f=$?; rm -rf work/build/unpacking
    [ $f != 3 ] || fail "\"$named\" needs the program innoextract to unpack it. Install that first: brew install innoextract"
    [ $f = 0 ] || fail "no Caesar IV was found in \"$named\". If it is a setup program, install the game with it on Windows, and name the folder it makes. The whole log is work/build/unpack.log."
    rm -rf work/build/unpacked/__support      # in GOG's: a setup of .NET for Windows, 232 MB
    echo "$mark" > work/build/unpacked.from; echo "  done unpacking the game"
}
mkdir -p $O; app="$where/Caesar IV.app" inside="$where/Caesar IV.app/Contents/Resources/original"
id=$(plutil -extract CFBundleIdentifier raw "$app/Contents/Info.plist" 2>/dev/null)
[ -n "$DEV" ] || [ ! -e "$app/Contents/Info.plist" ] || [ "$id" = io.github.ostoich.caesar4-mac ] || fail "there is another app named Caesar IV.app in \"$where\". Move it or rename it first."
right() { [ -f "$1" ] && [ "$(md5 -q "$1")" = $2 ]; }
if [ -n "$DEV" ]; then game=$PWD/original/game dll=$PWD/original/d3dx9_29.dll
elif [ -f "$inside/game/CaesarIV.exe" ]; then game=$inside/game dll=$inside/d3dx9_29.dll
elif [ -z "$game" ]; then fail "the game is not in \"$where\" yet. Name your copy of Caesar IV too: $usage"
else
    find_game      # its setup puts d3dx9_29.dll in Windows' own folder: look in the game's folder, then there, on the disk the game is on
    d=$game; for dll in "$DLL" "$d/d3dx9_29.dll" ""; do right "$dll" $D3DX && break; done
    while [ -z "$dll" ] && [ "$d" != / ]; do
        d=$(dirname "$d"); for w in windows/system32 windows/syswow64 Windows/System32 Windows/SysWOW64; do right "$d/$w/d3dx9_29.dll" $D3DX && dll=$d/$w/d3dx9_29.dll && break; done
    done
fi
[ -f "$game/CaesarIV.exe" ] || fail "there is no CaesarIV.exe in \"$game\"."
right "$game/CaesarIV.exe" $EXE || fail "\"$game\" has another edition of the game. The port is made from one exact CaesarIV.exe, that of version 1.2 with 16,093,185 bytes."
if [ -z "$DEV" ]; then mkdir -p "$where" 2>/dev/null && [ -w "$where" ] || fail "nothing can be written to \"$where\"."; fi
[ -z "$CHECK" ] || exit 0
fetch_dll() {      # into work/build/directx. Microsoft's terms don't let us pass the file on for a Mac, so each Mac gets it from them
    local to=work/build/directx part; mkdir -p $to
    for part in "-r 0-52999999" ""; do      # it is in the first 53 of the package's 100 MB; all of it, should that ever change
        /usr/bin/curl -fsSL --connect-timeout 20 --speed-limit 1000 --speed-time 30 --retry 2 $part -o $to/directx_redist.exe \
            https://download.microsoft.com/download/8/4/A/84A35BF1-DAFE-4AE8-82AF-AD2AE20B6B14/directx_Jun2010_redist.exe || return 1
        dll_from $to; right $to/d3dx9_29.dll $D3DX && rm -f $to/directx_redist.exe $to/x86.cab && return
    done; return 1
}
if ! right "$dll" $D3DX; then
    dll=$PWD/work/build/directx/d3dx9_29.dll
    right "$dll" $D3DX || { echo "Downloading d3dx9_29.dll from Microsoft."; fetch_dll 2> work/build/directx.log && echo "  done downloading d3dx9_29.dll"; } ||
        fail "the game needs Microsoft's d3dx9_29.dll, and it could not be downloaded. Check the internet connection and run this again, or copy the file into \"$game\": on the Windows PC where the game is installed, it is in C:\\Windows\\SysWOW64." 4
fi
ln -sfn "$game" $O/game && ln -sfn "$dll" $O/d3dx9_29.dll || fail "the links in $O could not be made."

# 3. The build
echo "Building what is missing or has changed. Control-C stops it; the same command goes on later."
trap 'trap "" TERM; kill 0; exit 1' TERM; trap 'trap "" TERM; printf "\nStopped. %s to go on from here.\n" "$again"; kill 0; exit 1' INT
caffeinate -i -w $$ & running= LIBRARIES="granny2 d3dx9_29 mss32 mssmp3 binkw32" cpus=$(sysctl -n hw.ncpu) mem=$(($(sysctl -n hw.memsize) >> 30))
export JOBS=$((mem * 2 / 3 < cpus ? mem * 2 / 3 : cpus))      # compiling one file takes up to 1.5 GB
if [ -d carried ]; then
    mkdir -p "${DYLIB%/*}"; cmp -s carried/libd3d9.dylib $DYLIB || cp carried/libd3d9.dylib $DYLIB || fail "the graphics library could not be copied."
else
    ! git submodule status | grep -q '^[-+]' || git submodule --quiet update --init || fail "the projects in third_party could not be fetched."
    $PY -c 'import capstone, pefile' 2>/dev/null || { rm -f work/build/python; step python "installing the Python packages" "" python_tools; }
    [ -f $DYLIB ] || rm -f work/build/graphics
    side_by_side step graphics "building the graphics library" "" graphics "$(version mtld3d)"
fi
side_by_side whole_game
side_by_side one_library $O/d3dx9_29.dll d3dx9_29 51000000
side_by_side one_library $O/game/granny2.dll granny2 50000000
side_by_side one_library $O/game/Mss32.dll mss32 21100000
side_by_side one_library $O/game/Miles/mssmp3.asi mssmp3 22000000
side_by_side one_library $O/game/binkw32.dll binkw32 30000000
for p in $running; do wait $p || exit 1; done
build_program mt "compiling the game" THREADS=1
if [ -n "$DEV" ]; then build_program fast "compiling the one-thread program"; else make_app; fi
if [ -n "$DEV" ]; then echo "Ready. Play with port/play.sh"; else echo "Ready. To play, open \"$app\""; fi
