#!/bin/sh
# Build the 32-bit runtime stand-ins next to the staged d3dx9_29.dll.
set -e; cd "$(dirname "$0")/../.."
LLD=$(ls ~/.rustup/toolchains/1.100*/lib/rustlib/aarch64-apple-darwin/bin/rust-lld)
xcrun clang -target i386-pc-windows-msvc -O1 -mno-sse -mno-stack-arg-probe -ffreestanding -fno-builtin -w -c tools/d3dxemu/shim.c -o work/shaders/shim.obj
"$LLD" -flavor link /dll /noentry /nodefaultlib /safeseh:no /base:0x18000000 /fixed /out:work/shaders/shim.dll work/shaders/shim.obj
