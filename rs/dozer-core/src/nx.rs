//! no_std glue: allocator and panic path from the console's C runtime.
use core::alloc::{GlobalAlloc, Layout};
use core::ffi::{c_char, c_void};
use core::fmt::Write;

extern "C" {
    fn memalign(align: usize, size: usize) -> *mut c_void;
    fn free(p: *mut c_void);
    /// Provided by the frontend: log the message and stop.
    fn dozer_host_panic(msg: *const c_char) -> !;
}

struct CAlloc;
unsafe impl GlobalAlloc for CAlloc {
    unsafe fn alloc(&self, l: Layout) -> *mut u8 {
        memalign(l.align().max(16), l.size()) as *mut u8
    }
    unsafe fn dealloc(&self, p: *mut u8, _: Layout) {
        free(p as *mut c_void)
    }
}

#[global_allocator]
static ALLOC: CAlloc = CAlloc;

struct Buf([u8; 512], usize);
impl Write for Buf {
    fn write_str(&mut self, s: &str) -> core::fmt::Result {
        for &b in s.as_bytes() {
            if self.1 < self.0.len() - 1 {
                self.0[self.1] = b;
                self.1 += 1;
            }
        }
        Ok(())
    }
}

#[panic_handler]
fn panic(info: &core::panic::PanicInfo) -> ! {
    let mut b = Buf([0; 512], 0);
    let _ = write!(b, "{info}");
    unsafe { dozer_host_panic(b.0.as_ptr() as *const c_char) }
}
