#!/bin/bash
set -e
cd "$(dirname "$0")/.."
D3DX=99f4fc172a5ace36cf00aa7038d23f2c
PC=third_party/pcrecomp/tools
PY=work/venv/bin/python
O=work/build/original
mkdir -p $O work/build/directx

if [ "$(md5 -q original/d3dx9_29.dll 2>/dev/null)" != "$D3DX" ]; then
    echo "Preuzimanje d3dx9_29.dll..."
    /usr/bin/curl --http1.1 -fsSL -r 0-52999999 -o work/build/directx/dx.exe https://download.microsoft.com/download/8/4/A/84A35BF1-DAFE-4AE8-82AF-AD2AE20B6B14/directx_Jun2010_redist.exe
    /usr/bin/tar -xqOf work/build/directx/dx.exe '*eb2006_d3dx9_29_x86.cab' > work/build/directx/x86.cab
    /usr/bin/tar -xOf work/build/directx/x86.cab d3dx9_29.dll > original/d3dx9_29.dll
    rm -f work/build/directx/dx.exe work/build/directx/x86.cab
fi
ln -sfn "$PWD/original/game" $O/game
ln -sfn "$PWD/original/d3dx9_29.dll" $O/d3dx9_29.dll

if ! $PY -c 'import capstone, pefile' 2>/dev/null; then
    echo "Instaliranje Python alata (capstone, pefile)..."
    python3 -m venv --clear work/venv
    $PY -m pip install -q --disable-pip-version-check capstone==5.0.9 pefile==2024.8.26
fi

echo "1/3 Analiza funkcija u CaesarIV.exe..."
L=work/lift; mkdir -p $L
$PY tools/make_analysis_copy.py $O/game/CaesarIV.exe $L/C4a.exe
$PY $PC/cpp/rtti.py $L/C4a.exe -o $L/rtti.json --seeds $L/rtti_seeds.json --names $L/rtti_names.json
$PY $PC/cpp/vtable_scan.py $L/C4a.exe --seeds $L/vt_seeds.json -o $L/vtables.json
$PY -c "import json; json.dump(sorted({e['address'] for f in ('rtti', 'vt') for e in json.load(open(f'work/lift/{f}_seeds.json')) if 0x401000 <= e['address'] < 0x9959aa} | {0x6ac89f}), open('work/lift/seeds.json', 'w'))"
$PY tools/make_analysis_copy.py $O/game/CaesarIV.exe $L/C4l.exe game-only
$PY tools/eh_seeds.py $O/game/CaesarIV.exe $L/seeds.json $L/seeds_all.json
$PY tools/disasm.py $L/C4l.exe --seed-functions $L/seeds_all.json -o $L/functions.json
$PY tools/add_function.py 726FD0

echo "2/3 Prevodjenje CaesarIV.exe u C kod..."
$PY tools/patch_game.py
mkdir -p work/lift/gen2
$PY tools/run_lift.py work/lift/C4l.exe work/lift/functions.json work/lift/gen2

echo "3/3 Prevodjenje DLL biblioteka u C kod..."
$PY tools/lift_dll.py $O/d3dx9_29.dll d3dx9_29 51000000
$PY tools/lift_dll.py $O/game/granny2.dll granny2 50000000
$PY tools/lift_dll.py $O/game/Mss32.dll mss32 21100000
$PY tools/lift_dll.py $O/game/Miles/mssmp3.asi mssmp3 22000000
$PY tools/lift_dll.py $O/game/binkw32.dll binkw32 30000000

echo "GOTOVO! Sav C kod igre je generisan u work/lift/"
