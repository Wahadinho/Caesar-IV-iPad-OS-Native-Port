#!/bin/bash
# Builds the Mac game from your own copy of Caesar IV: ./build.sh "/path/to/Caesar IV" ["/path/to/d3dx9_29.dll"]
# Run ./build.sh again after `git pull`, or if it stopped: it only does what is missing or has changed. Everything it makes stays in this folder;
# only a Rust you already have gets version 1.100 beside its own. DEV=1 also builds the one-thread program that the tests use.
EXE=0b3d2bb92330aa8f974d70bfd4736b1d; D3DX=99f4fc172a5ace36cf00aa7038d23f2c      # the two files the port is made for (MD5)
PC=third_party/pcrecomp/tools; PY=work/venv/bin/python
DYLIB=third_party/mtld3d/windows/target/native/aarch64-apple-darwin/release/libd3d9.dylib
fail() { printf '\nStopped: %s\n' "$1" >&2; [ $BASH_SUBSHELL = 0 ] || kill $$; exit 1; }      # in a part that runs beside others, stop those too
folder_of() { if [ -f "$1" ]; then cd "$(dirname "$1")"; else cd "$1"; fi 2>/dev/null && pwd -P; }      # of a file, or the folder itself
if [ -n "$1" ]; then game=$(folder_of "$1") || fail "there is no folder \"$1\"."; fi
if [ -n "$2" ]; then [ -f "$2" ] || fail "there is no file \"$2\"."; dll=$(folder_of "$2")/$(basename "$2"); fi
cd "$(dirname "$0")" || exit 1

# step <name> <what it does> <its input files> <command...>: runs the command, unless it ended well before with the same inputs
step() {
    local name=${1:?} what=$2 in=$3 t=$SECONDS want; shift 3
    want=$({ declare -f "$1"; echo "$@"; git -C third_party/pcrecomp rev-parse HEAD; cat /dev/null $in; } | md5 -q)
    [ "$(cat "work/build/$name" 2>/dev/null)" = "$want" ] && return
    rm -f "work/build/${name:?}"; ( set -e; "$@" ) > "work/build/$name.log" 2>&1
    if [ $? != 0 ]; then tail -15 "work/build/$name.log"; fail "$what didn't work. The whole log is work/build/$name.log. Run ./build.sh again to go on from here."; fi
    echo "$want" > "work/build/$name"; t=$((SECONDS - t)); printf '  %d:%02d  done %s\n' $((t / 60)) $((t % 60)) "$what"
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
    $PY tools/make_analysis_copy.py original/game/CaesarIV.exe $L/C4a.exe
    $PY $PC/cpp/rtti.py $L/C4a.exe -o $L/rtti.json --seeds $L/rtti_seeds.json --names $L/rtti_names.json
    $PY $PC/cpp/vtable_scan.py $L/C4a.exe --seeds $L/vt_seeds.json -o $L/vtables.json
    $PY -c "import json; json.dump(sorted({e['address'] for f in ('rtti', 'vt') for e in json.load(open(f'work/lift/{f}_seeds.json')) if 0x401000 <= e['address'] < 0x9959aa} | {0x6ac89f}), open('work/lift/seeds.json', 'w'))"
    $PY tools/make_analysis_copy.py original/game/CaesarIV.exe $L/C4l.exe game-only
    $PY tools/eh_seeds.py original/game/CaesarIV.exe $L/seeds.json $L/seeds_all.json
    $PY tools/disasm.py $L/C4l.exe --seed-functions $L/seeds_all.json -o $L/functions.json
    $PY tools/add_function.py 726FD0      # only a pointer leads to this one
}
translate() {
    $PY tools/make_analysis_copy.py original/game/CaesarIV.exe work/lift/C4l.exe game-only; $PY tools/patch_game.py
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
    step functions "finding the game's functions" "original/game/CaesarIV.exe tools/make_analysis_copy.py tools/eh_seeds.py tools/disasm.py tools/add_function.py" functions
    step translate "translating the game to C" "original/game/CaesarIV.exe work/lift/functions.json tools/make_analysis_copy.py tools/patch_game.py tools/run_lift.py tools/eh_frames.py" translate
}
one_library() { step "$2" "translating the library $2" "$1 tools/lift_dll.py tools/disasm.py tools/eh_frames.py" library "$@"; }
side_by_side() { if [ $mem -ge 16 ]; then "$@" & running="$running $!"; else "$@"; fi; }      # with less memory, one after another
build_program() {      # <folder for the objects> <what> <make's arguments>
    local to=$1 what=$2 t=$SECONDS; shift 2
    { compile $to ${1:+-DRECOMP_THREADS} && make -f port/Makefile "$@" -j$cpus; } > work/build/$to.log 2>&1 && ! grep -q '^FAIL' work/build/$to.log ||
        { grep -A3 'FAIL\|error' work/build/$to.log | head -15; fail "compiling didn't work. The whole log is work/build/$to.log. Run ./build.sh again to go on from here."; }
    t=$((SECONDS - t)); printf '  %d:%02d  done %s\n' $((t / 60)) $((t % 60)) "$what"
}

# 1. What the build needs
[ "$(sysctl -n hw.optional.arm64 2>/dev/null)" = 1 ] || fail "this needs a Mac with Apple silicon."
xcrun clang --version > /dev/null 2>&1 || fail "Apple's command line tools are missing. Install them with: xcode-select --install"
git rev-parse --git-dir > /dev/null 2>&1 || fail "this folder was not made with git. Get it with: git clone https://github.com/ostoich/caesar4-mac.git"
! pgrep -f '^work/port/caesar4' > /dev/null || fail "the game is running. Quit it first."
[ -f work/port/caesar4-mt ] || [ "$(df -k . | awk 'NR == 2 { print $4 }')" -gt 5000000 ] || fail "this needs 5 GB of free disk space."
for d in /opt/homebrew/opt/rustup/bin "$HOME/.cargo/bin"; do [ -x "$d/rustup" ] && PATH="$d:$PATH"; done

# 2. Your copy of the game. The build and the port work on a copy of it in original/game, so yours is only read
mkdir -p original work/build
ask() { [ -t 0 ] && printf '%s into this window, then press Return: ' "$1" && read answer && [ -n "$answer" ]; }
right() { [ -f "$1" ] && [ "$(md5 -q "$1")" = $2 ]; }
if [ ! -f original/game/CaesarIV.exe ]; then
    if [ -z "$game" ]; then
        ask "Drag the folder of your Caesar IV" || fail 'name the folder of your Caesar IV: ./build.sh "/path/to/Caesar IV"'
        game=$(folder_of "$answer") || fail "there is no folder \"$answer\"."
    fi
    [ -f "$game/CaesarIV.exe" ] || fail "there is no CaesarIV.exe in \"$game\"."
    right "$game/CaesarIV.exe" $EXE || fail "\"$game\" has another version of the game. The port is made for the one GOG sells."
fi
# d3dx9_29.dll belongs to the game too, but its installer puts it in Windows' own folder: look there, on the disk or in the bottle the game is in
if [ -z "$dll" ] && [ ! -f original/d3dx9_29.dll ]; then
    d=${game:-$PWD/original/game}; right "$d/d3dx9_29.dll" $D3DX && dll=$d/d3dx9_29.dll
    while [ -z "$dll" ] && [ "$d" != / ]; do
        d=$(dirname "$d"); for w in windows/system32 windows/syswow64 Windows/System32 Windows/SysWOW64; do right "$d/$w/d3dx9_29.dll" $D3DX && dll=$d/$w/d3dx9_29.dll && break; done
    done
    if [ -z "$dll" ]; then
        echo "The game also needs Microsoft's d3dx9_29.dll, which its installer puts in Windows' own folder (C:\\Windows\\SysWOW64)."
        ask "Drag that file" || fail 'name that file after the game: ./build.sh "/path/to/Caesar IV" "/path/to/d3dx9_29.dll"'; dll=$answer
    fi
fi
if [ -n "$dll" ]; then
    right "$dll" $D3DX || fail "\"$dll\" is not the d3dx9_29.dll the port is made for (version 9.11.519.0000, the 32-bit one)."
    cp "$dll" original/d3dx9_29.dll || fail "d3dx9_29.dll could not be copied."
fi
right original/d3dx9_29.dll $D3DX || fail "original/d3dx9_29.dll is not the one the port is made for (version 9.11.519.0000, the 32-bit one)."
if [ ! -f original/game/CaesarIV.exe ]; then
    [ ! -e original/game ] && [ ! -L original/game ] || fail "original/game is there already, but without CaesarIV.exe. Move it away first."
    echo "Copying the game from \"$game\""; rm -rf original/game.new
    cp -cR "$game" original/game.new 2>/dev/null || { rm -rf original/game.new; cp -R "$game" original/game.new; } || fail "the game could not be copied."      # -c: takes no space on the same disk
    mv original/game.new original/game || fail "the game could not be copied to original/game."
fi
right original/game/CaesarIV.exe $EXE || fail "original/game has another version of the game. The port is made for the one GOG sells."

# 3. The build
if [ -f work/port/caesar4-mt ]; then echo "Building what is missing or has changed."
else echo "Building. The first time takes about 7 minutes on an M4 Max and longer on other Macs. Control-C stops it; ./build.sh goes on later."; fi
trap 'trap "" TERM; kill 0; exit 1' TERM; trap 'trap "" TERM; printf "\nStopped. Run ./build.sh again to go on from here.\n"; kill 0; exit 1' INT
caffeinate -i -w $$ & start=$SECONDS running= LIBRARIES="granny2 d3dx9_29 mss32 mssmp3 binkw32" cpus=$(sysctl -n hw.ncpu) mem=$(($(sysctl -n hw.memsize) >> 30))
export JOBS=$((mem * 2 / 3 < cpus ? mem * 2 / 3 : cpus))      # compiling one file takes up to 1.5 GB
! git submodule status | grep -q '^[-+]' || git submodule --quiet update --init || fail "the projects in third_party could not be fetched."
$PY -c 'import capstone, pefile' 2>/dev/null || { rm -f work/build/python; step python "installing the Python packages" "" python_tools; }
[ -f $DYLIB ] || rm -f work/build/graphics
side_by_side step graphics "building the graphics library" "" graphics "$(git -C third_party/mtld3d rev-parse HEAD)"
side_by_side whole_game
side_by_side one_library original/d3dx9_29.dll d3dx9_29 51000000
side_by_side one_library original/game/granny2.dll granny2 50000000
side_by_side one_library original/game/Mss32.dll mss32 21100000
side_by_side one_library original/game/Miles/mssmp3.asi mssmp3 22000000
side_by_side one_library original/game/binkw32.dll binkw32 30000000
for p in $running; do wait $p || exit 1; done
build_program mt "compiling the game" THREADS=1
[ -z "$DEV" ] || build_program fast "compiling the one-thread program"
t=$((SECONDS - start)); printf 'Ready, after %d:%02d. Play with: port/play.sh\n' $((t / 60)) $((t % 60))
