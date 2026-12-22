# iPadOS Engineering Fixes & Postmortem (`v1.0.0`)

A complete engineering breakdown of the adaptations, root-cause investigations, and lessons learned while porting **Caesar IV** (`ostoich/caesar4-mac`) to stock, non-jailbroken **iPadOS ARM64**.

---

## 1. Zero-JIT Static Recompilation & iOS SDK Shims

### Problem
- iPadOS enforces strict **W^X** memory protection, prohibiting runtime JIT compilation without special entitlements.
- Apple's `iPhoneOS.sdk` intentionally blocks `<mach/mach_vm.h>` (`#error mach_vm.h unsupported.`), breaking both `snmalloc-sys` and `mtld3d-lock-memory` during Rust cross-compilation.
- iOS dynamic libraries disallow `-ftls-model=initial-exec` (which `snmalloc-sys` defaults to on macOS/Linux).
- `mtld3d` references macOS-only CoreGraphics display APIs (`CGMainDisplayID`, `CGDisplayCopyDisplayMode`, `CGDisplayCopyAllDisplayModes`, `CGDisplayModeGetPixelWidth/Height`, `CGDisplayModeGetRefreshRate`).

### Fix
- **Ahead-of-Time ARM64 Lift**: `CaesarIV.exe` (95,485 functions) and all 5 companion DLLs (`granny2.dll`, `d3dx9_29.dll`, `Mss32.dll`, `mssmp3.asi`, `binkw32.dll`) are statically lifted to C via `pcrecomp` and compiled to native `arm64-apple-ios` object files.
- **`shims/mach/mach_vm.h`**: Provides `static inline` C/C++ wrappers mapping `mach_vm_map`, `mach_vm_allocate`, `mach_vm_deallocate`, `mach_vm_protect`, and `mach_vm_region` onto `<mach/vm_map.h>` with explicit pointer casts (`uint64_t*` → `vm_address_t*` for C++20 strictness), plus an explicit `extern` declaration for `mach_vm_page_range_query`.
- **TLS Model**: Passed `-ftls-model=global-dynamic` via `CXXFLAGS_aarch64_apple_ios`.
- **`shims/cg_shim.m`**: Implements the 5 CoreGraphics display functions backed by `UIScreen.mainScreen.nativeBounds` and `UIScreen.mainScreen.maximumFramesPerSecond`.

---

## 2. `mtld3d` iOS Metal Backend & Texture Alpha

### Problem
- `mtld3d` was built for macOS `AppKit` (`NSView`, `NSWindow`, `NSScreen`, `NSCursor`) and called macOS-only APIs such as `layer.setDisplaySyncEnabled:` and `libc::proc_pid_rusage`.
- On Apple mobile GPUs, certain DXT1/DXT3/DXT5 textures (including translucent 3D building placement previews) could transcode with zeroed alpha, making the 3D ghost mesh invisible while leaving only the 2D price label visible.

### Fix
- **Dedicated iOS Surface Driver (`patches/mtld3d-ios.patch`)**: Added `ios.rs`, `ios_view.rs`, and `ios_cursor.rs` under `#[cfg(target_os = "ios")]`, moving `objc2-app-kit` to macOS-only dependencies in `Cargo.toml`.
- **Direct `CAMetalLayer` Binding**: `GameMetalView` overrides `+layerClass` to return `[CAMetalLayer class]`, allowing `ios.rs` to attach directly to the `UIView`'s backing layer via `objc2::msg_send!`.
- **Alpha Transcoding (`astc_transcode.rs`)**: Guarded DXT1 punchthrough alpha and added an explicit 4-bit alpha fallback for DXT3 blocks so building previews and UI sprites render properly.

---

## 3. Dynamic Retina Resolutions & Hardware-Verified MSAA

### Postmortem: Why Only `2360×1640` Appeared in Options
- Early builds aligned scaled dimensions with `& ~7`, turning `1180×820` (`1.439024`) into `1176×816` (`1.441176`). Because the aspect ratio no longer matched the native panel, Caesar IV's internal resolution filter silently dropped the lower modes.
- Additionally, `port_start_settings` unconditionally overwrote `Game Window Width` and `Game Window Height` with `port_best_size` on every launch, reverting user selections back to `2×` Retina after a restart.

### Fix
- **Aspect-Exact Alignment (`& ~1`)**: Switched dimension alignment in `port/screen_ios.m` and `shims/cg_shim.m` from `& ~7` to `& ~1`, dynamically deriving **1×**, **1.5×**, and **2×** Retina modes from any iPad's `port_screen_panel(&bw, &bh)`.
- **Unified Persistence (`boot_v3`)**: Selected resolutions are saved to both `NSUserDefaults` and `Documents/user/resolution.conf` and respected by `port_best_size` and `port_start_settings`.
- **Metal-Validated MSAA**: The launcher's right-hand graphics panel offers **Off / 2× / 4× / 8×** (default `2×`), checked against `MTLCreateSystemDefaultDevice()` (`supportsTextureSampleCount:`), persisted in `NSUserDefaults`, and enforced in `port/d3d9.c` during both `CreateDevice` and `Reset`.

---

## 4. Touch Controls & The 50 ms `pump()` Postmortem

### Postmortem 1: Gesture Conflicts (Pan vs. Pinch vs. Build)
- Initially, `UIPanGestureRecognizer` (1 finger) and `UIPinchGestureRecognizer` (2 fingers) ran alongside manual `touchesMoved:` tracking, causing camera pans to fight building placement and 2-finger drags to randomly trigger zoom.
- **Fix**: Isolated building placement behind `port_build_tool_kind() == 1` (**Anchor scheme**) and replaced `UIPinchGestureRecognizer` with a single exclusive 2-finger pan/pinch arbiter in `touchesMoved:` using directional hysteresis.

### Postmortem 2: Why Buildings Followed the Finger but Refused to Place
- Releasing the primary Anchor finger originally sent `WM_LBUTTONDOWN` (`0x201`) and `WM_LBUTTONUP` (`0x202`) back-to-back.
- Investigation through `user32.c` and `dinput.c` revealed that while buffered `GetDeviceData` recorded both transitions, Caesar IV also polls live button state via `GetDeviceState` — missing instantaneous press/release pairs between frames.
- **Why `dispatch_after` failed**: Scheduling the delayed `0x202` release via `dispatch_after(..., dispatch_get_main_queue(), ...)` never fired because the game loop was occupying the main queue, leaving the mouse button stuck down indefinitely.
- **Definitive Fix**: Scheduled the 50 ms left-button hold directly inside `pump()` using `CACurrentMediaTime()` (`g_buildMouseUpPending` / `g_buildMouseUpDeadline`), guaranteeing reliable building construction without blocking the engine.

---

## 5. Automatic Direct iPadOS Keyboard Postmortem

### The Mystery
- `port_game_typing()` in `port/hotkeys.c` accurately detected Caesar IV's internal `UIEditBox` focus (`class=UIEditBox active=1`).
- Yet every UIKit approach failed:
  - A hidden `UITextField` in `GameViewController` returned `becomeFirstResponder = YES` with no `UIKeyboardWillShow`.
  - A separate `C4KeyboardOverlayWindow` triggered `WILL_SHOW` → `DID_SHOW` → immediate `WILL_HIDE` in a loop.
  - Even a native `UIAlertController` with a visible text field and blinking cursor failed to raise the iPadOS keyboard.

### Root Cause
In `port/main_ios.m`, the game engine was launched via:
```objc
dispatch_async(dispatch_get_main_queue(), ^{ start_game_engine(); });
```
Because `start_game_engine()` enters the emulated game loop (`hle_call_guest`) and **never returns**, the serial `dispatch_get_main_queue()` remained **permanently locked**. Even though `pump()` spun `CFRunLoopRunInMode`, GCD blocks queued onto the main queue — including UIKit/XPC callbacks responsible for presenting the system keyboard — could never execute. (This was also the exact root cause behind `dispatch_after` failing during the earlier touch-click investigation.)

### Final Fix
1. **Unblock `main_queue` with `NSTimer`**: Replaced `dispatch_async(dispatch_get_main_queue(), ...)` with `[NSTimer scheduledTimerWithTimeInterval:0.05 repeats:NO block:...]`. Because `NSTimer` runs on the `CFRunLoop` without holding the serial main dispatch queue, UIKit keyboard presentation immediately started working.
2. **Direct Live Typing (No Popup)**: Removed the temporary `UIAlertController` and `TABVLA` overlay window. Placed an off-screen `C4KeyboardField` (`CGRectMake(-100, -100, 10, 10)`, `alpha = 0.02`) directly in `GameViewController.view` — importantly keeping `userInteractionEnabled = YES` (setting it to `NO` causes UIKit to reject `becomeFirstResponder` with `ok=0`).
3. **Automatic Focus Sync**: `pump()` polls `[g_vc updateKeyboardFocus]` every 100 ms; when `port_game_typing()` transitions `0 → 1`, `becomeFirstResponder` raises the iPadOS keyboard automatically and forwards characters, Backspace, and Enter live into the active `UIEditBox`.

---

## 6. Imperial Roman Launcher, GOG Extractor & Game Mode

- **Standalone C GOG Installer (`third_party/inno/`)**: Adapted `inno.c` from `ReSettlered4` with a lightweight POSIX shim (`sdl_shim.h`), removing all SDL3/Boost dependencies so players can unpack GOG `setup_caesar4_*.exe` directly into `Documents/game/` on iPad.
- **iPadOS Game Mode & Runtime Cache**: Configured `LSSupportsGameMode = true`, `LSApplicationCategoryType = public.app-category.strategy-games`, `CFBundleIdentifier = www.vrkutak.com.c4`, and `TMPDIR = NSTemporaryDirectory()` for runtime shader caching.
