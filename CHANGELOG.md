# Changelog

## v1.0.2 (2026-12-26) — 1-Pass CAS Upscaler, GOG Installer Fix & Launcher Overhaul

### Installer & Setup
- Replaced standalone Inno extraction path with full `libinnoextract` (`inno_wrapper.cpp` + `scripts/build_innoextract_ios.sh`) so GOG `setup_caesar4_*.exe` unpacks reliably on-device inside the iPadOS launcher.

### Rendering & Performance
- Added **1-pass AMD CAS (`CAS 2x`)** directly inside `mtld3d`'s SDR present shader (`present.msl` + `command.rs`, gated by `C4_PRESENT_CAS=1`), dropping GPU frametime to ~4 ms and holding locked **60 FPS** with shadows and 2× MSAA on iPad (A16) without thermal throttling.
- Matched `GameMetalView` `contentScaleFactor` to render resolution and upscaler mode, eliminating unnecessary 2× Retina overdraw when upscaling is `Off` (default) and adding a lighter `MFX 1.5x` (`1770×1230`) preset alongside `MFX 2x`.
- Added D3D9 redundant state filtering in `port/d3d9.c` (render states, sampler/TSS states, textures, shader constants, stream bindings, null secondary RTs) with full invalidation on `StateBlock::Apply` and `Reset`.
- Enabled `idleTimerDisabled` during gameplay so iPadOS does not dim or lock the screen while playing.

### Launcher UI & Settings
- Moved graphics and debug settings into a slide-out right-edge drawer triggered by a 90° rotated `SETTINGS` tab.
- Turned `TOUCH CONTROLS` into a collapsible rollout banner and vertically centered the main launcher column.
- Added **Upscaler** (`Off` default / `CAS 2x` / `MFX 1.5x` / `MFX 2x`) and **Shadow Map** (`512px` / `1024px` written to `NewConstants.txt`) controls.

### Build & Packaging
- Added `scripts/build_mtld3d_ios.sh` for reproducible iOS `arm64` native `libd3d9.dylib` builds.

## v1.0.0 (2026-12-22) — Initial iPadOS Lite Release

### Engine & Graphics
- Ported `ostoich/caesar4-mac` to **iPadOS 16.0+ ARM64** with zero JIT (`pcrecomp` static recompilation of `CaesarIV.exe` GOG v1.2 + 5 companion DLLs).
- Built native iOS `mtld3d` (`libd3d9.dylib`) with UIKit `CAMetalLayer` surface driver (`ios.rs`, `ios_view.rs`, `ios_cursor.rs`), `mach_vm.h` shim, and `cg_shim.m`.
- Fixed DXT1/DXT3/DXT5 alpha transcoding in `astc_transcode.rs` for 3D building previews and UI elements.
- Added dynamic **1× / 1.5× / 2× Retina** resolution scaling (`& ~1` alignment) with persistent storage (`NSUserDefaults` + `Documents/user/resolution.conf`).
- Added hardware-verified **MSAA (Off / 2× / 4× / 8×)** via `MTLCreateSystemDefaultDevice()` applied on D3D9 `CreateDevice` and `Reset`.
- Enabled **iPadOS Game Mode** (`LSSupportsGameMode = true`, `LSApplicationCategoryType = public.app-category.strategy-games`).

### Imperial Roman Launcher & GOG Installer
- Created Imperial Roman UIKit launcher with `Cinzel-Black` typography, CoreImage-filtered slideshow (`Launcher/1.jpeg`–`8.jpeg`), and symmetric left/right control and graphics panels.
- Integrated standalone pure-C InnoSetup extractor (`third_party/inno/`) to install GOG `setup_caesar4_*.exe` directly on iPad via `UIDocumentPickerViewController`.

### Controls & Keyboard
- Implemented **Anchor** building-placement scheme with `port_build_tool_kind()` detection, 2nd-finger tap rotate (`R`), 2nd-finger hold / 3rd-finger cancel, and a `pump()`-driven 50 ms left-click hold for reliable DirectInput polling.
- Added exclusive 2-finger pan/pinch arbiter and 3-finger 3D camera tilt/rotate.
- Added automatic direct iPadOS keyboard support via `UIEditBox` focus detection (`port_game_typing()`) and `NSTimer`-based engine startup to keep `dispatch_get_main_queue()` unblocked.
