// Windows helper: compile .fx files to fx_2_0 binaries with D3DX9, no device needed.
// Reads jobs.txt lines "in|out|NAME=VALUE;NAME=VALUE", writes results.txt.
#![no_std]
#![no_main]
use core::ffi::c_void;
type P = *mut c_void;
#[link(name = "kernel32", kind = "raw-dylib", import_name_type = "undecorated")]
extern "system" {
    fn LoadLibraryA(n: *const u8) -> P;
    fn GetProcAddress(m: P, n: *const u8) -> P;
    fn CreateFileA(n: *const u8, a: u32, s: u32, sa: P, d: u32, f: u32, t: P) -> P;
    fn ReadFile(h: P, b: *mut u8, n: u32, r: *mut u32, o: P) -> i32;
    fn WriteFile(h: P, b: *const u8, n: u32, r: *mut u32, o: P) -> i32;
    fn CloseHandle(h: P) -> i32;
    fn ExitProcess(c: u32) -> !;
}
#[panic_handler]
fn panic(_: &core::panic::PanicInfo) -> ! { unsafe { ExitProcess(99) } }
#[no_mangle] pub static _fltused: i32 = 0;
#[no_mangle] pub unsafe extern "C" fn memcpy(d: *mut u8, s: *const u8, n: usize) -> *mut u8 { let mut i = 0; while i < n { d.add(i).write_volatile(*s.add(i)); i += 1 } d }
#[no_mangle] pub unsafe extern "C" fn memset(d: *mut u8, c: i32, n: usize) -> *mut u8 { let mut i = 0; while i < n { d.add(i).write_volatile(c as u8); i += 1 } d }
// Referenced only by libcore's panic formatting, which this tool never reaches.
#[no_mangle] pub unsafe extern "C" fn memcmp(a: *const u8, b: *const u8, n: usize) -> i32 { let mut i = 0; while i < n { let d = *a.add(i) as i32 - *b.add(i) as i32; if d != 0 { return d } i += 1 } 0 }
#[no_mangle] pub unsafe extern "C" fn strlen(a: *const u8) -> usize { let mut i = 0; while a.add(i).read_volatile() != 0 { i += 1 } i }
#[no_mangle] pub unsafe extern "C" fn _aulldiv() -> ! { ExitProcess(98) }
#[no_mangle] pub unsafe extern "C" fn __CxxFrameHandler3() -> ! { ExitProcess(97) }
static mut JOBS: [u8; 2 << 20] = [0; 2 << 20];
unsafe fn vt(o: P, i: usize) -> P { *(*(o as *const *const P)).add(i) }
unsafe fn buf(b: P) -> (*const u8, u32) {
    let p: extern "system" fn(P) -> *const u8 = core::mem::transmute(vt(b, 3));
    let n: extern "system" fn(P) -> u32 = core::mem::transmute(vt(b, 4));
    (p(b), n(b))
}
unsafe fn put(h: P, p: *const u8, n: u32) { let mut w = 0; WriteFile(h, p, n, &mut w, core::ptr::null_mut()); }
unsafe fn hex(h: P, v: u32) { let mut b = [0u8; 9]; let mut i = 0; while i < 8 { let x = (v >> (28 - 4 * i)) & 15; b[i] = if x < 10 { 48 + x as u8 } else { 87 + x as u8 }; i += 1 } b[8] = b' '; put(h, b.as_ptr(), 9) }
#[no_mangle]
pub unsafe extern "C" fn start() -> ! {
    let nul = core::ptr::null_mut();
    let m = LoadLibraryA(b"d3dx9_29.dll\0".as_ptr());
    if m.is_null() { ExitProcess(2) }
    let f = GetProcAddress(m, b"D3DXCreateEffectCompilerFromFileA\0".as_ptr());
    if f.is_null() { ExitProcess(3) }
    let create: extern "system" fn(*const u8, *const [*const u8; 2], P, u32, *mut P, *mut P) -> u32 = core::mem::transmute(f);
    let j = CreateFileA(b"jobs.txt\0".as_ptr(), 0x80000000, 1, nul, 3, 0, nul);
    let jobs = &raw mut JOBS as *mut u8; let mut n = 0u32;
    ReadFile(j, jobs, (2 << 20) - 1, &mut n, nul); CloseHandle(j);
    let log = CreateFileA(b"results.txt\0".as_ptr(), 0x40000000, 1, nul, 2, 0, nul);
    let mut i = 0usize; let n = n as usize;
    while i < n {
        let src = jobs.add(i); while *jobs.add(i) != b'|' { i += 1 } *jobs.add(i) = 0; i += 1;
        let dst = jobs.add(i); while *jobs.add(i) != b'|' { i += 1 } *jobs.add(i) = 0; i += 1;
        let mut defs: [[*const u8; 2]; 17] = [[core::ptr::null(); 2]; 17]; let mut k = 0;
        while i < n && *jobs.add(i) != b'\n' {
            defs[k][0] = jobs.add(i); while *jobs.add(i) != b'=' { i += 1 } *jobs.add(i) = 0; i += 1;
            defs[k][1] = jobs.add(i); while *jobs.add(i) != b';' && *jobs.add(i) != b'\n' { i += 1 }
            let nl = *jobs.add(i) == b'\n'; *jobs.add(i) = 0; k += 1; if nl { break } i += 1;
        }
        *jobs.add(i) = 0; i += 1;
        let (mut c, mut e) = (nul, nul);
        let mut hr = create(src, defs.as_ptr(), nul, 0, &mut c, &mut e);
        let mut stage = b'P'; let mut fx = nul;
        if !c.is_null() && (hr as i32) >= 0 {
            stage = b'C'; e = nul;
            let comp: extern "system" fn(P, u32, *mut P, *mut P) -> u32 = core::mem::transmute(vt(c, 59));
            hr = comp(c, 0, &mut fx, &mut e);
        }
        hex(log, hr); put(log, &stage, 1); put(log, b" ".as_ptr(), 1);
        let mut l = 0; while *dst.add(l) != 0 { l += 1 } put(log, dst, l as u32);
        if (hr as i32) >= 0 && !fx.is_null() {
            let (p, s) = buf(fx);
            let o = CreateFileA(dst, 0x40000000, 0, nul, 2, 0, nul); put(o, p, s); CloseHandle(o);
        } else if !e.is_null() { let (p, s) = buf(e); put(log, b"\n   ! ".as_ptr(), 6); put(log, p, s.saturating_sub(1)); }
        put(log, b"\n".as_ptr(), 1);
        if !c.is_null() { let r: extern "system" fn(P) -> u32 = core::mem::transmute(vt(c, 2)); r(c); }
    }
    CloseHandle(log); ExitProcess(0)
}
