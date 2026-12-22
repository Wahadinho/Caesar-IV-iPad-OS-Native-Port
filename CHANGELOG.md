# Changelog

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
