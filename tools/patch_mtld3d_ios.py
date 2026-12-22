def replace_once(path, old, new):
    with open(path, "r") as f:
        s = f.read()
    if new in s and old not in s:
        print(f"Already patched: {path}")
        return
    assert old in s, f"Pattern not found in {path}:\n{old}"
    s = s.replace(old, new, 1)
    with open(path, "w") as f:
        f.write(s)
    print(f"Patched: {path}")

replace_once(
    "third_party/mtld3d/unix/unix/Cargo.toml",
    "objc2-app-kit = { workspace = true }\n",
    "[target.'cfg(target_os = \"macos\")'.dependencies]\nobjc2-app-kit = { workspace = true }\n"
)

replace_once(
    "third_party/mtld3d/windows/d3d9/Cargo.toml",
    """[target.'cfg(not(windows))'.dependencies]
d3d8 = { workspace = true }
mtld3d-lock-memory = { workspace = true }
mtld3d-unix = { workspace = true }
objc2 = { workspace = true }
objc2-app-kit = { workspace = true }
objc2-core-foundation = { workspace = true }
objc2-core-graphics = { workspace = true }""",
    """[target.'cfg(not(windows))'.dependencies]
d3d8 = { workspace = true }
mtld3d-lock-memory = { workspace = true }
mtld3d-unix = { workspace = true }
objc2 = { workspace = true }
objc2-core-foundation = { workspace = true }
objc2-core-graphics = { workspace = true }

[target.'cfg(target_os = "macos")'.dependencies]
objc2-app-kit = { workspace = true }"""
)

replace_once(
    "third_party/mtld3d/unix/unix/src/main_thread_checker.rs",
    "    let view_class = objc2_app_kit::NSView::class();",
    "    #[cfg(not(target_os = \"ios\"))]\n    let view_class = objc2_app_kit::NSView::class();\n    #[cfg(target_os = \"ios\")]\n    let view_class = objc2::runtime::AnyClass::get(c\"UIView\").unwrap();"
)

replace_once(
    "third_party/mtld3d/unix/unix/src/metal/macdrv/attachment.rs",
    """pub fn retain_view(
    att: &Arc<Attachment>,
    _mtm: MainThreadMarker,
) -> Option<Retained<objc2_app_kit::NSView>> {
    let map = lock();
    if !is_live(&map, att) {
        return None;
    }
    // SAFETY: the record is live under the registry lock, and teardown
    // unregisters it under the same lock before it releases the metal view,
    // so the address names a live `NSView` here and the retain this takes
    // keeps it alive for the caller's walk.
    unsafe { Retained::retain(att.view as *mut objc2_app_kit::NSView) }
}""",
    """#[cfg(not(target_os = "ios"))]
pub fn retain_view(
    att: &Arc<Attachment>,
    _mtm: MainThreadMarker,
) -> Option<Retained<objc2_app_kit::NSView>> {
    let map = lock();
    if !is_live(&map, att) {
        return None;
    }
    unsafe { Retained::retain(att.view as *mut objc2_app_kit::NSView) }
}"""
)

replace_once(
    "third_party/mtld3d/unix/unix/src/metal.rs",
    "mod macdrv;",
    "#[cfg_attr(target_os = \"ios\", path = \"metal/iosdrv.rs\")]\nmod macdrv;"
)

replace_once(
    "third_party/mtld3d/windows/d3d9/src/platform/native.rs",
    """#[path = "native/cursor.rs"]
pub mod cursor;
#[path = "native/fullscreen.rs"]
pub mod fullscreen;
#[path = "native/view.rs"]
mod view;""",
    """#[cfg_attr(not(target_os = "ios"), path = "native/cursor.rs")]
#[cfg_attr(target_os = "ios", path = "native/ios_cursor.rs")]
pub mod cursor;
#[path = "native/fullscreen.rs"]
pub mod fullscreen;
#[cfg_attr(not(target_os = "ios"), path = "native/view.rs")]
#[cfg_attr(target_os = "ios", path = "native/ios_view.rs")]
mod view;"""
)
