# Building Caesar IV Lite for iPadOS (`v1.0.0`)

This guide walks through building **`Caesar_IV_Lite_iPadOS_v1.0.0.ipa`** from scratch on an Apple Silicon Mac — from cloning upstream `ostoich/caesar4-mac` and cross-compiling `mtld3d` (Rust D3D9 → Metal) for `aarch64-apple-ios`, to statically recompiling `CaesarIV.exe` and packaging the final Lite `.ipa`.

---

## 1. Prerequisites (macOS Apple Silicon)

| Tool | Requirement | Purpose |
| :--- | :--- | :--- |
| **macOS & Xcode** | macOS 14+ with Xcode (`iphoneos` SDK 16.0+) | Cross-compiling ARM64 C/Objective-C and linking `.ipa` |
| **Git & GitHub CLI** | `git`, `gh` | Cloning upstream `ostoich/caesar4-mac` and submodules |
| **Rust Toolchain** | `rustup` with toolchain `1.100` + `aarch64-apple-ios` | Building `mtld3d` (`libd3d9.a` → `libd3d9.dylib`) for iPadOS |
| **Python 3** | Python `3.10+` | Running `pcrecomp` static recompilation (`work/venv` auto-created) |
| **innoextract** | Homebrew (`brew install innoextract`) | Extracting GOG `setup_caesar4_2.0.0.5.exe` on macOS |
| **Game Copy** | **Caesar IV (GOG v1.2)** | `CaesarIV.exe` (MD5 `0b3d2bb92330aa8f974d70bfd4736b1d`) + 5 DLLs |

Verify your iOS SDK and install the Rust iOS target if not already present:

```bash
xcrun --sdk iphoneos --show-sdk-path
rustup toolchain install 1.100 --profile minimal
rustup target add aarch64-apple-ios --toolchain 1.100
which innoextract || brew install innoextract
```

---

## 2. Clone Upstream & Apply the iPadOS Port Kit

Clone `ostoich/caesar4-mac` with its submodules (`pcrecomp` and `mtld3d`), then apply the three patches and copy the iPadOS port files from this repository (`PORT_KIT`):

```bash
gh repo clone ostoich/caesar4-mac
cd caesar4-mac
git submodule update --init --recursive

PORT_KIT="$HOME/Desktop/Caesar-IV-iPadOS-Port"

git apply "$PORT_KIT/patches/caesar4-mac-ios.patch"
git -C third_party/mtld3d apply "$PORT_KIT/patches/mtld3d-ios.patch"
git -C third_party/pcrecomp apply "$PORT_KIT/patches/pcrecomp-ios.patch"

cp -f "$PORT_KIT/build_ios.sh" "$PORT_KIT/icon.png" .
cp -f "$PORT_KIT/port/"* port/
cp -f "$PORT_KIT/tools/"* tools/

mkdir -p work/ios_inc/mach work/ios Launcher
cp -f "$PORT_KIT/shims/mach/mach_vm.h" work/ios_inc/mach/
cp -f "$PORT_KIT/shims/cg_shim.m" work/ios/
cp -f "$PORT_KIT/Launcher/"*.jpeg Launcher/
cp -R "$PORT_KIT/third_party/"* third_party/

chmod +x build_ios.sh tools/lift_only.sh
```

> [!NOTE]
> **Why `work/ios_inc/mach/mach_vm.h` and `work/ios/cg_shim.m` are required**:
> - Apple's `iPhoneOS.sdk` blocks `<mach/mach_vm.h>` with `#error mach_vm.h unsupported.`. Our shim maps `mach_vm_*` onto `<mach/vm_map.h>` with explicit C++ pointer casts for `snmalloc-sys` and `mtld3d-lock-memory`, and declares `mach_vm_page_range_query`.
> - `cg_shim.m` provides `CGMainDisplayID` and `CGDisplay*` backed by `UIScreen.mainScreen.nativeBounds` and `maximumFramesPerSecond`.

---

## 3. Cross-Compile `mtld3d` (`work/ios/libd3d9.dylib`) for iPadOS

### 3.1 Build `libd3d9.a` (`aarch64-apple-ios`)
Compile `mtld3d` in native D3D mode with `-ftls-model=global-dynamic` (required for iOS dynamic libraries) and the `mach_vm.h` shim include path:

```bash
(cd third_party/mtld3d/windows && \
  env -u MTLD3D_PERF MTLD3D_NATIVE_D3D=1 \
  CARGO_TARGET_DIR=target/ios \
  IPHONEOS_DEPLOYMENT_TARGET=16.0 \
  CXXFLAGS_aarch64_apple_ios="-I$PWD/../../../work/ios_inc -ftls-model=global-dynamic" \
  cargo +1.100 rustc --color never --profile production -p d3d9 \
  --target aarch64-apple-ios --crate-type staticlib)
```

### 3.2 Link `work/ios/libd3d9.dylib`
Link the static Rust archive together with `work/ios/cg_shim.m` into a standalone arm64 iOS dynamic library:

```bash
xcrun --sdk iphoneos clang -arch arm64 -miphoneos-version-min=16.0 -fobjc-arc -dynamiclib \
  -Wl,-dead_strip \
  -Wl,-install_name,@rpath/libd3d9.dylib \
  -Wl,-exported_symbol,_Direct3DCreate9 -Wl,-u,_Direct3DCreate9 \
  -Wl,-exported_symbol,_Direct3DCreate9Ex -Wl,-u,_Direct3DCreate9Ex \
  -Wl,-exported_symbol,_Direct3DCreate8 -Wl,-u,_Direct3DCreate8 \
  -Wl,-exported_symbol,_mtld3d_set_lock_memory_source -Wl,-u,_mtld3d_set_lock_memory_source \
  -o work/ios/libd3d9.dylib \
  work/ios/cg_shim.m \
  third_party/mtld3d/windows/target/ios/aarch64-apple-ios/production/libd3d9.a \
  -framework Foundation -framework UIKit -framework QuartzCore \
  -framework Metal -framework MetalFX -framework CoreGraphics \
  -framework CoreFoundation -framework IOSurface -lc++

file work/ios/libd3d9.dylib
```

**Verification:** `file` should report `Mach-O 64-bit dynamically linked shared library arm64`.

---

## 4. Extract Your GOG v1.2 Copy & Verify MD5

Extract your offline GOG installer (`setup_caesar4_2.0.0.5.exe`) into `original/game/` and verify the binary hash:

```bash
mkdir -p work/build original
innoextract --silent --extract --output-dir work/build/gog_unpacked /path/to/setup_caesar4_2.0.0.5.exe
mv work/build/gog_unpacked/app original/game
rm -rf work/build/gog_unpacked original/game/__support
md5 original/game/CaesarIV.exe
```

**Expected output:**
```text
MD5 (original/game/CaesarIV.exe) = 0b3d2bb92330aa8f974d70bfd4736b1d
```

---

## 5. Statically Recompile `CaesarIV.exe` & 5 DLLs to C

Run the lift script (takes ~1–2 minutes on Apple Silicon):

```bash
./tools/lift_only.sh
```

What this step does:
1. Downloads `d3dx9_29.dll` (MD5 `99f4fc172a5ace36cf00aa7038d23f2c`) into `original/d3dx9_29.dll` if not already present.
2. Creates `work/venv` with `capstone==5.0.9` and `pefile==2024.8.26`.
3. Scans RTTI, vtables, and exception-handling seeds in `CaesarIV.exe` and lifts all **95,485 functions** into C files under `work/lift/gen2/`.
4. Lifts the 5 companion DLLs (`d3dx9_29`, `granny2`, `mss32`, `mssmp3`, `binkw32`) into `work/lift/dll/`.

---

## 6. Cross-Compile & Package `Caesar_IV_Lite_iPadOS_v1.0.0.ipa`

Run the automated iPadOS build script:

```bash
./build_ios.sh
```

The script runs 4 stages:
1. **Stage 1/4**: Cross-compiles all lifted C files (`work/lift/gen2` + 5 DLLs) in parallel across all CPU cores with `xcrun --sdk iphoneos clang -arch arm64 -miphoneos-version-min=16.0` (cached in `work/ios/lift_obj/`, so subsequent rebuilds take only a few seconds).
2. **Stage 2/4**: Compiles the iPadOS UIKit host (`main_ios.m`, `launcher_ios.m`, `screen_ios.m`, `settings_ios.m`, `gamemenu_ios.m`, `gdi.m`), Win32 HLE layer, and the standalone C InnoSetup extractor (`third_party/inno`, `lzma`, `tinf`).
3. **Stage 3/4**: Links the `CaesarIV` arm64 binary against `Frameworks/libd3d9.dylib` (`@executable_path/Frameworks/libd3d9.dylib`), `-framework Metal`, `UIKit`, `Foundation`, `QuartzCore`, `CoreText`, `CoreGraphics`, `AudioToolbox`, `-lxml2`, and `-lc++`.
4. **Stage 4/4**: Copies `port/Info_ios.plist` (`CFBundleIdentifier = www.vrkutak.com.c4`, `LSSupportsGameMode = true`, `UIFileSharingEnabled = true`), slices `icon.png`, bundles `Launcher/1.jpeg`–`8.jpeg`, `Cinzel-Black.ttf`, `C4l.exe`, and the 5 DLLs, and zips `Payload/Caesar IV.app` into `Caesar_IV_Lite_iPadOS_v1.0.0.ipa`.

**Verification:**
```bash
ls -lh Caesar_IV_Lite_iPadOS_v1.0.0.ipa
```

---

## 7. Sideloading & Installing Game Data on iPad

1. Sign and install `Caesar_IV_Lite_iPadOS_v1.0.0.ipa` using **SideStore**, **AltStore**, **FlareStore**, **Sideloadly**, or **Xcode**.
2. Launch **Caesar IV** on your iPad.
3. Provide your GOG v1.2 game assets using either method:
   - **Built-in GOG Installer**: Tap **SELECT GOG .EXE**, choose your offline `setup_caesar4_*.exe` from iPad storage or iCloud Drive, and tap **INSTALL**.
   - **Manual Copy via Files App**: Copy the `Data/` folder (and `Miles/` / `Movies/` if present) from your Caesar IV installation into `On My iPad → Caesar IV → game`.
4. Choose your **Resolution** (`1×` / `1.5×` / `2×`) and **MSAA** (`Off` / `2×` / `4×` / `8×`) in the right-hand graphics panel, then tap **PLAY**.
