<div align="center">

<img src="icon.png" alt="Caesar IV iPadOS Icon" width="128" height="128" />

# Caesar IV — iPadOS Port (`Lite`)

**A native iPadOS ARM64 static recompilation port of Caesar IV (`v1.0.0`) with Metal rendering, an Imperial Roman launcher, built-in GOG installer, custom Anchor touch controls, and automatic iPadOS keyboard support.**

[![Platform](https://img.shields.io/badge/Platform-iPadOS%2016.0%2B%20ARM64-blue.svg)](#device-requirements)
[![Release](https://img.shields.io/badge/Release-v1.0.0%20Lite-orange.svg)](#quick-start-players)
[![Graphics](https://img.shields.io/badge/Graphics-Metal%20%2B%20MetalFX%20%2B%20MSAA-lightgrey?logo=apple&logoColor=white)](PORT_FIXES.md)
[![Backend](https://img.shields.io/badge/D3D9%20Backend-mtld3d%20(Rust)-dea584?logo=rust&logoColor=white)](BUILD.md)
[![Recompiler](https://img.shields.io/badge/Recompiler-pcrecomp%20(Static%20C)-00599C?logo=c&logoColor=white)](BUILD.md)
[![JIT](https://img.shields.io/badge/JIT-Zero%20JIT%20(Stock%20iPadOS)-brightgreen.svg)](PORT_FIXES.md)
[![Game Mode](https://img.shields.io/badge/iPadOS-Game%20Mode%20Enabled-purple.svg)](PORT_FIXES.md)
[![Ko-fi](https://img.shields.io/badge/Ko--fi-Support%20Wahadinho-FF5E5B?logo=ko-fi&logoColor=white)](https://www.ko-fi.com/wahadinho)

<p align="center">
  <a href="#about-the-project">About</a> •
  <a href="#key-features">Key Features</a> •
  <a href="#touch-controls--anchor-scheme">Touch Controls</a> •
  <a href="#device-requirements">Requirements</a> •
  <a href="#quick-start-players">Quick Start</a> •
  <a href="#building-from-source-macos">Build From Source</a> •
  <a href="#credits--thank-you">Credits</a>
</p>

</div>

---

## About the Project

This repository is the standalone **iPadOS ARM64** port kit (iOS UIKit host, Imperial Roman launcher, built-in C GOG installer, `mtld3d` iOS Metal patches, SDK shims, build scripts, and engineering documentation) for **[ostoich/caesar4-mac](https://github.com/ostoich/caesar4-mac)** — a native Apple Silicon static recompilation of Tilted Mill Entertainment's classic Roman city-builder **Caesar IV** (GOG v1.2).

This is **not an emulator** and requires **zero JIT**. The original x86 `CaesarIV.exe` binary and its 5 companion DLLs (`granny2.dll`, `d3dx9_29.dll`, `Mss32.dll`, `mssmp3.asi`, `binkw32.dll`) are statically recompiled ahead-of-time into native ARM64 C code via `pcrecomp`, while Direct3D 9 calls are translated directly to **Apple Metal** via a custom iOS build of **mtld3d (Rust)**.

```mermaid
flowchart LR
    subgraph Input ["Player's Own Copy (GOG v1.2)"]
        GOG["setup_caesar4_*.exe (GOG)"]
        Files["Documents/game/Data/..."]
    end

    subgraph Launcher ["Imperial Roman Launcher (UIKit)"]
        Inno["Built-in C InnoSetup Extractor"]
        GfxUI["Resolution (1x/1.5x/2x) & MSAA Picker"]
    end

    subgraph Runtime ["iPadOS Native Runtime (Zero JIT)"]
        Recomp["Statically Recompiled ARM64 C (95,485 funcs)"]
        HLE["Win32 HLE + CoreAudio + DirectInput"]
        Metal["mtld3d (Rust D3D9 -> Metal + MetalFX)"]
    end

    subgraph UX ["iPadOS Experience"]
        Anchor["Anchor Touch Controls + 2/3-Finger Camera"]
        KB["Automatic Direct iPadOS Keyboard (UIEditBox)"]
        GM["iPadOS Game Mode (60 FPS)"]
    end

    GOG --> Inno --> Files
    GfxUI --> Metal
    Files --> Recomp
    Recomp <--> HLE
    HLE <--> Metal
    HLE <--> Anchor
    HLE <--> KB
    Metal --> GM
```

> [!IMPORTANT]
> **Legal Disclaimer & Asset Boundary**:
> **This repository and its `Caesar_IV_Lite_iPadOS_v1.0.0.ipa` release contain zero copyrighted game assets.** You must provide your own legally purchased copy of **Caesar IV (GOG v1.2)** — either by selecting the offline GOG `.exe` installer directly inside the built-in launcher or by copying the extracted `Data/` folder into the iPad **Files** app.

---

## Key Features

### Native iPadOS Engine & Graphics
- 🔒 **Zero-JIT W^X Execution**: Runs on stock, non-jailbroken iPadOS without JIT enablers — all 95,485 game functions and 5 DLLs are ahead-of-time compiled to ARM64.
- 🍎 **Native Metal + MetalFX + iPadOS Game Mode**: Powered by `mtld3d` compiled for `aarch64-apple-ios` with `LSSupportsGameMode = true` and `LSApplicationCategoryType = public.app-category.strategy-games`.
- 📐 **Dynamic Retina Scaling (1× / 1.5× / 2×)**: Automatically derives 3 aspect-exact resolutions from any iPad's native screen (e.g., `1180×820`, `1770×1230`, `2360×1640`) with `& ~1` alignment and persistent storage (`NSUserDefaults` + `Documents/user/resolution.conf`).
- ✨ **Hardware-Verified MSAA**: Choose **Off**, **2×** (default), **4×**, or **8×** MSAA directly in the launcher, validated against the iPad's GPU via `MTLCreateSystemDefaultDevice()` (`supportsTextureSampleCount:`) and applied on D3D9 `CreateDevice` and `Reset`.

### Imperial Roman Launcher & Built-in GOG Installer
- 🏛️ **Imperial Roman UI**: Fullscreen slideshow (`Launcher/1.jpeg`–`8.jpeg`) with warm CoreImage color/vignette filters, `Cinzel-Black` Roman typography, and symmetric left (install/play/controls) and right (resolution/MSAA) panels.
- 📦 **Zero-PC GOG Installation**: Select your offline GOG `setup_caesar4_*.exe` from iPad storage or iCloud Drive via `UIDocumentPickerViewController` — the built-in pure-C InnoSetup extractor unpacks everything directly into `Documents/game/` with a live progress bar.

### Touch Controls & Automatic Keyboard
- 🏗️ **Custom Anchor Building Controls**: Position 3D building previews with one finger, release to construct (with a `pump()`-driven 50 ms left-button hold for reliable DirectInput polling), rotate with a second-finger tap, or cancel with a second-finger hold / third-finger touch.
- ⌨️ **Automatic Direct iPadOS Keyboard**: Detects Caesar IV's internal `UIEditBox` focus (`port_game_typing()`) and automatically raises the system keyboard for direct live typing (city names, save games) without popup dialogs.

---

## Touch Controls — Anchor Scheme

| Mode | Gesture | Action |
| :--- | :--- | :--- |
| **Build Mode (Anchor)** | **1 Finger Touch & Drag** | Move 3D building preview (`WM_MOUSEMOVE`, no premature placement) |
| **Build Mode (Anchor)** | **1 Finger Release** | Confirm building placement (50 ms `pump()`-timed left click) |
| **Build Mode (Anchor)** | **2nd Finger Short Tap** (`<300 ms`, `≤12 pt`) | Rotate building (`R`) |
| **Build Mode (Anchor)** | **2nd Finger Hold** (`≥300 ms`) | Cancel building placement (Right Click) |
| **Build Mode (Anchor)** | **3rd Finger Touch** | Immediately cancel building placement (Right Click) |
| **Camera & Map** | **1 Finger Tap** | Left Click — Select / Interact |
| **Camera & Map** | **1 Finger Drag** | Drag-build roads, walls, and housing blocks |
| **Camera & Map** | **2 Fingers Drag** | Pan camera (exclusive 2-finger pan/pinch arbiter) |
| **Camera & Map** | **2 Fingers Pinch** | 3D Zoom In / Out |
| **Camera & Map** | **2 Fingers Quick Tap** | Right Click — Cancel / Inspect |
| **Camera & Map** | **2 Fingers Hold + 3rd Finger Drag** | Vertical: 3D Camera Tilt • Horizontal: 3D Camera Rotate |

---

## Device Requirements

| Component | Requirement |
| :--- | :--- |
| **Operating System** | iPadOS 16.0 or newer |
| **Device** | iPad with Apple Silicon (A14 / A16 / M-series recommended; tested on iPad A16 at 60 FPS) |
| **Game Copy** | **Caesar IV (GOG v1.2)** — `CaesarIV.exe` MD5 `0b3d2bb92330aa8f974d70bfd4736b1d` |
| **Free Storage** | ~2.5 GB free space for extracted game data and saves |

---

## Documentation & Repository Contents

| File / Folder | Description |
| :--- | :--- |
| [`BUILD.md`](BUILD.md) | Step-by-step macOS build guide (`mtld3d` Rust + `pcrecomp` lift + `build_ios.sh` → `Caesar_IV_Lite_iPadOS_v1.0.0.ipa`) |
| [`PORT_FIXES.md`](PORT_FIXES.md) | Complete engineering log (iOS Metal backend, ASTC alpha, Anchor 50 ms `pump()` fix, dynamic Retina/MSAA, `NSTimer` keyboard fix) |
| [`TROUBLESHOOTING.md`](TROUBLESHOOTING.md) | Solutions for GOG data setup, sideloading, resolution/MSAA checks, logging, and macOS build issues |
| `build_ios.sh` | Automated iPadOS cross-compile and `.ipa` packaging script |
| `tools/` | Static recompilation (`lift_only.sh`) and `mtld3d` iOS patcher (`patch_mtld3d_ios.py`) |
| `patches/` | Reproducible `git diff` patches for `caesar4-mac`, `third_party/mtld3d`, and `third_party/pcrecomp` |
| `port/` | iPadOS host (`main_ios.m`, `launcher_ios.m`, `screen_ios.m`, `settings_ios.m`, `gamemenu_ios.m`, `Info_ios.plist`) |
| `shims/` | iOS SDK shims (`mach/mach_vm.h` and `cg_shim.m`) |
| `third_party/` | Standalone C InnoSetup extractor (`inno`, `lzma`, `tinf`) and `Cinzel-Black.ttf` |
| `Launcher/` | Imperial Roman launcher background slides (`1.jpeg`–`8.jpeg`) |

---

## Quick Start (Players)

1. Download `Caesar_IV_Lite_iPadOS_v1.0.0.ipa` from **Releases** (or build it from source via [`BUILD.md`](BUILD.md)).
2. Sign and sideload the `.ipa` onto your iPad using **SideStore**, **AltStore**, **FlareStore**, **Sideloadly**, or **Xcode**.
3. Launch **Caesar IV** on your iPad.
4. Choose one of two ways to supply your GOG v1.2 game files:
   - **Option A (Built-in GOG Installer)**: Tap **SELECT GOG .EXE** in the Imperial Roman Launcher, pick your offline `setup_caesar4_*.exe`, and tap **INSTALL**.
   - **Option B (Manual Files Copy)**: Open the iPad **Files** app → `On My iPad → Caesar IV → game` and copy the extracted `Data/` folder (and `Miles/` / `Movies/` if present) from your Caesar IV installation.
5. Select your preferred **Resolution** (`1×` / `1.5×` / `2×`) and **MSAA** (`Off` / `2×` / `4×` / `8×`) on the right panel, then tap **PLAY**.

---

## Building From Source (macOS)

Clone upstream `ostoich/caesar4-mac`, copy this port kit's files (`port/`, `tools/`, `shims/`, `third_party/`, `Launcher/`, `icon.png`, `build_ios.sh`), apply `patches/*.patch`, and run `./tools/lift_only.sh` followed by `./build_ios.sh`.

See [`BUILD.md`](BUILD.md) for the exact step-by-step commands.

---

## Credits & Thank You

> [!TIP]
> **This iPadOS port builds directly on the incredible work of [ostoich/caesar4-mac](https://github.com/ostoich/caesar4-mac)!**

Huge thanks to:
- **[ostoich/caesar4-mac](https://github.com/ostoich/caesar4-mac)** — for the native Apple Silicon static recompilation, Win32 HLE layer, and trackpad/camera architecture.
- **`pcrecomp` & `mtld3d`** — for the x86-to-C static recompiler and Rust Direct3D 9 → Metal translation layer.
- **[fthomys/ReSettlered4](https://github.com/fthomys/ReSettlered4)** — for the clean, standalone C InnoSetup extractor (`inno.c`) and `Cinzel-Black` font used in the launcher.

---

## Support the iPadOS Port

If you enjoy playing **Caesar IV** natively on iPad and want to support ongoing updates and future iOS/iPadOS ports:

[![Support Wahadinho on Ko-fi](https://img.shields.io/badge/Support%20Wahadinho%20on-Ko--fi-FF5E5B?style=for-the-badge&logo=ko-fi&logoColor=white)](https://www.ko-fi.com/wahadinho)
