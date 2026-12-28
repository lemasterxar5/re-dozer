//! Drill Dozer runtime core.
//!
//! Wraps the gba-core machine (bus, DMA, timers, IRQs, APU, SRAM) and drives
//! it with the statically recompiled blocks. Video is never rasterized here:
//! `dozer_video` hands the renderer the per-line capture.
#![cfg_attr(not(feature = "host"), no_std)]

extern crate alloc;

use alloc::{boxed::Box, vec, vec::Vec};
use core::ffi::c_void;
use gba_core::capi::{RcgBlock, RtApi, RT_API};
use gba_core::machine::IRQ_RETURN_ADDR;
use gba_core::vcap::LineState;
use gba_core::{Machine, Mode};

#[cfg(not(feature = "host"))]
mod nx;

type BlockFn = extern "C" fn(*const RtApi, *mut c_void) -> u32;

/// `RtApi` as the generated code sees it: the upstream function table plus
/// direct pointers for the inlined fast paths (see switch/include/recomp_rt.h).
#[repr(C)]
struct FastApi {
    base: RtApi,
    rd: *const Window,
    wr: *const Window,
    clock: *mut u64,
    deadline: *const u64,
    iwram: *const u8,
}

/// An 8 MB window of the guest address space (null base: hardware model).
#[repr(C)]
#[derive(Clone, Copy)]
struct Window {
    base: *mut u8,
    mask: u64,
}

const NO_WINDOW: Window = Window {
    base: core::ptr::null_mut(),
    mask: 0,
};

const PAGE_BITS: u32 = 12;
const PAGE: usize = 1 << PAGE_BITS;
type Page = [Option<BlockFn>; PAGE];

/// guest address | thumb -> native block, paged so only code pages cost memory.
struct BlockTable {
    rom: Vec<Option<Box<Page>>>,
    iwram: Vec<Option<Box<Page>>>,
    count: usize,
}

fn empty_page() -> Box<Page> {
    let v: Vec<Option<BlockFn>> = vec![None; PAGE];
    v.into_boxed_slice().try_into().ok().unwrap()
}

impl BlockTable {
    fn new(blocks: &[RcgBlock], rom_len: usize) -> BlockTable {
        let mut t = BlockTable {
            rom: (0..rom_len.div_ceil(PAGE)).map(|_| None).collect(),
            iwram: (0..0x8000 / PAGE).map(|_| None).collect(),
            count: blocks.len(),
        };
        for b in blocks {
            let (dir, off) = match b.key >> 24 {
                8 => (&mut t.rom, (b.key & 0x01FF_FFFF) as usize),
                3 => (&mut t.iwram, (b.key & 0x7FFF) as usize),
                _ => continue,
            };
            if let Some(slot) = dir.get_mut(off >> PAGE_BITS) {
                slot.get_or_insert_with(empty_page)[off & (PAGE - 1)] = Some(b.func);
            }
        }
        t
    }

    #[inline(always)]
    fn get(&self, key: u32) -> Option<BlockFn> {
        let (dir, off) = match key >> 24 {
            8 => (&self.rom, (key & 0x01FF_FFFF) as usize),
            3 => (&self.iwram, (key & 0x7FFF) as usize),
            _ => return None,
        };
        match dir.get(off >> PAGE_BITS) {
            Some(Some(p)) => p[off & (PAGE - 1)],
            _ => None,
        }
    }
}

#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct DozerStats {
    pub native_blocks: u64,
    /// Instructions the interpreter had to run because no block covers them.
    pub fallback_steps: u64,
    /// 0 when the frame hit the step guard instead of completing.
    pub complete: u32,
    pub missing: u32,
}

#[repr(C)]
pub struct DozerVideo {
    pub lines: *const LineState,
    pub pal: *const u8,
    pub oam: *const u8,
    pub vram: *const u8,
    pub vram_map: *const u16,
    pub pal_versions: u32,
    pub oam_versions: u32,
    pub vram_pages: u32,
    pub vram_versions: u32,
}

pub struct Dozer {
    m: Box<Machine>,
    table: BlockTable,
    api: FastApi,
    /// Backing store of `api.rd` / `api.wr`.
    _windows: Box<[[Window; 512]; 2]>,
    /// Entry points that missed the table (diagnostic; bounded).
    missing: Vec<u32>,
}

const MAX_MISSING: usize = 512;
/// Stall guard: far beyond any real frame (~280k cycles).
const FRAME_STEP_GUARD: u64 = 50_000_000;

impl Dozer {
    pub fn new(rom: Vec<u8>, blocks: &[RcgBlock]) -> Dozer {
        let rom_len = rom.len();
        let mut m = Box::new(Machine::new(rom));
        m.bus.vcap.enabled = true;
        let mut windows = Box::new([[NO_WINDOW; 512]; 2]);
        for i in 0..2 {
            let ew = Window {
                base: m.bus.ewram.as_mut_ptr(),
                mask: 0x3_FFFF,
            };
            let iw = Window {
                base: m.bus.iwram.as_mut_ptr(),
                mask: 0x7FFF,
            };
            for w in windows.iter_mut() {
                w[(0x0200_0000 >> 23) + i] = ew;
                w[(0x0300_0000 >> 23) + i] = iw;
            }
        }
        // Only whole 8 MB windows: past the cartridge's end the bus floats.
        for i in 0..rom_len >> 23 {
            windows[0][(0x0800_0000 >> 23) + i] = Window {
                base: unsafe { m.bus.rom.as_mut_ptr().add(i << 23) },
                mask: 0x7F_FFFF,
            };
        }
        let api = FastApi {
            base: RT_API,
            rd: windows[0].as_ptr(),
            wr: windows[1].as_ptr(),
            clock: &mut m.bus.clock,
            deadline: &m.bus.deadline,
            iwram: m.bus.iwram.as_ptr(),
        };
        Dozer {
            m,
            table: BlockTable::new(blocks, rom_len),
            api,
            _windows: windows,
            missing: Vec::new(),
        }
    }

    pub fn machine(&mut self) -> &mut Machine {
        &mut self.m
    }

    pub fn missing(&self) -> &[u32] {
        &self.missing
    }

    /// Run to the next VBlank. `keys` is active-high in KEYINPUT bit order.
    pub fn run_frame(&mut self, keys: u16) -> DozerStats {
        let m: &mut Machine = &mut self.m;
        m.bus.keys = !keys & 0x3FF;
        m.bus.frame_ready = false;
        let api = &self.api as *const FastApi as *const RtApi;
        let mptr = m as *mut Machine as *mut c_void;
        let mut st = DozerStats::default();
        let mut steps = 0u64;
        while !m.bus.frame_ready && steps < FRAME_STEP_GUARD {
            steps += 1;
            if m.bus.halted
                || (m.cpu.regs[15] == IRQ_RETURN_ADDR && m.cpu.mode() == Mode::Irq)
                || (m.bus.irq_pending() && !m.cpu.flag(gba_core::cpu::FLAG_I))
            {
                m.step();
                continue;
            }
            let key = m.cpu.regs[15] | m.cpu.thumb() as u32;
            match self.table.get(key) {
                Some(f) => {
                    f(api, mptr);
                    st.native_blocks += 1;
                }
                None => {
                    if self.missing.len() < MAX_MISSING && !self.missing.contains(&key) {
                        self.missing.push(key);
                    }
                    m.step();
                    st.fallback_steps += 1;
                }
            }
        }
        st.complete = m.bus.frame_ready as u32;
        st.missing = self.missing.len() as u32;
        st
    }

    /// FNV-1a over everything the game can observe: the differential check
    /// between the interpreter and the recompiled code.
    pub fn state_hash(&self) -> u64 {
        let mut h = 0xcbf2_9ce4_8422_2325u64;
        let mut eat = |bytes: &[u8]| {
            for c in bytes.chunks(8) {
                let mut w = [0u8; 8];
                w[..c.len()].copy_from_slice(c);
                h = (h ^ u64::from_le_bytes(w)).wrapping_mul(0x1_0000_01b3);
                h ^= h >> 29;
            }
        };
        let b = &self.m.bus;
        for s in [&b.ewram, &b.iwram, &b.io, &b.palette, &b.vram, &b.oam, &b.sram] {
            eat(s);
        }
        for r in self.m.cpu.regs {
            eat(&r.to_le_bytes());
        }
        eat(&self.m.cpu.cpsr.to_le_bytes());
        eat(&b.clock.to_le_bytes());
        h
    }
}

// ---- C ABI ----

/// # Safety
/// `rom` must point at `rom_len` bytes; `blocks` at `count` entries (or null).
#[no_mangle]
pub unsafe extern "C" fn dozer_create(
    rom: *const u8,
    rom_len: usize,
    blocks: *const RcgBlock,
    count: u64,
) -> *mut Dozer {
    let rom = core::slice::from_raw_parts(rom, rom_len).to_vec();
    let blocks = if blocks.is_null() {
        &[][..]
    } else {
        core::slice::from_raw_parts(blocks, count as usize)
    };
    Box::into_raw(Box::new(Dozer::new(rom, blocks)))
}

/// # Safety
/// `d` must come from `dozer_create` and not be used afterwards.
#[no_mangle]
pub unsafe extern "C" fn dozer_destroy(d: *mut Dozer) {
    if !d.is_null() {
        drop(Box::from_raw(d));
    }
}

#[no_mangle]
pub extern "C" fn dozer_run_frame(d: &mut Dozer, keys: u16, out: &mut DozerStats) {
    *out = d.run_frame(keys);
}

#[no_mangle]
pub extern "C" fn dozer_block_count(d: &Dozer) -> u64 {
    d.table.count as u64
}

#[no_mangle]
pub extern "C" fn dozer_video(d: &Dozer, out: &mut DozerVideo) {
    let c = &d.m.bus.vcap;
    *out = DozerVideo {
        lines: c.lines.as_ptr(),
        pal: c.pal.as_ptr(),
        oam: c.oam.as_ptr(),
        vram: c.vram.as_ptr(),
        vram_map: c.vram_map.as_ptr(),
        pal_versions: (c.pal.len() / 0x400) as u32,
        oam_versions: (c.oam.len() / 0x400) as u32,
        vram_pages: (c.vram.len() / gba_core::vcap::VRAM_PAGE) as u32,
        vram_versions: c.vram_versions() as u32,
    };
}

/// Drain mixed stereo samples (65536 Hz, interleaved). Returns frames copied.
///
/// # Safety
/// `out` must hold `max_frames * 2` samples.
#[no_mangle]
pub unsafe extern "C" fn dozer_audio(d: &mut Dozer, out: *mut i16, max_frames: usize) -> usize {
    let buf = &mut d.m.bus.audio_buf;
    let n = (buf.len() / 2).min(max_frames);
    core::ptr::copy_nonoverlapping(buf.as_ptr(), out, n * 2);
    buf.clear();
    n
}

/// Rumble motor duty (0..1) over the last frame.
#[no_mangle]
pub extern "C" fn dozer_rumble(d: &mut Dozer) -> f32 {
    d.m.bus.take_rumble(280_896)
}

#[no_mangle]
pub extern "C" fn dozer_save_ptr(d: &Dozer) -> *const u8 {
    d.m.bus.sram.as_ptr()
}

#[no_mangle]
pub extern "C" fn dozer_save_len(d: &Dozer) -> usize {
    d.m.bus.sram.len().min(0x8000) // the cartridge has a 32 KB chip
}

/// Counts backup-RAM writes; a change means the save file is stale.
#[no_mangle]
pub extern "C" fn dozer_save_writes(d: &Dozer) -> u64 {
    d.m.bus.sram_writes
}

/// # Safety
/// `data` must point at `len` bytes.
#[no_mangle]
pub unsafe extern "C" fn dozer_load_save(d: &mut Dozer, data: *const u8, len: usize) {
    d.m.bus.load_save_data(core::slice::from_raw_parts(data, len));
}

/// Write a save state (see gba-core's `state`). Returns its size; when that
/// exceeds `max` nothing is written.
///
/// # Safety
/// `out` must hold `max` bytes (null with `max` 0 asks for the size).
#[no_mangle]
pub unsafe extern "C" fn dozer_save_state(d: &mut Dozer, out: *mut u8, max: usize) -> usize {
    let mut v = Vec::new();
    d.m.save_state(&mut v);
    if v.len() <= max {
        core::ptr::copy_nonoverlapping(v.as_ptr(), out, v.len());
    }
    v.len()
}

/// Restore a save state; 0 when it is damaged or from another version.
///
/// # Safety
/// `data` must point at `len` bytes.
#[no_mangle]
pub unsafe extern "C" fn dozer_load_state(d: &mut Dozer, data: *const u8, len: usize) -> u32 {
    d.m.load_state(core::slice::from_raw_parts(data, len)) as u32
}

/// The game is in its sleep mode: the screen should be dark.
#[no_mangle]
pub extern "C" fn dozer_sleeping(d: &Dozer) -> u32 {
    d.m.bus.stopped as u32
}

/// Direct view of the work RAM, for cheats: 256 KB at 0x02000000 and 32 KB at
/// 0x03000000.
#[no_mangle]
pub extern "C" fn dozer_ewram(d: &mut Dozer) -> *mut u8 {
    d.m.bus.ewram.as_mut_ptr()
}
#[no_mangle]
pub extern "C" fn dozer_rom(d: &Dozer) -> *const u8 {
    d.m.bus.rom.as_ptr()
}
#[no_mangle]
pub extern "C" fn dozer_rom_len(d: &Dozer) -> usize {
    d.m.bus.rom.len()
}
#[no_mangle]
pub extern "C" fn dozer_iwram(d: &mut Dozer) -> *mut u8 {
    d.m.bus.iwram.as_mut_ptr()
}

/// # Safety
/// `out` must hold `max` entries.
#[no_mangle]
pub unsafe extern "C" fn dozer_missing(d: &Dozer, out: *mut u32, max: usize) -> usize {
    let n = d.missing.len().min(max);
    core::ptr::copy_nonoverlapping(d.missing.as_ptr(), out, n);
    n
}

#[no_mangle]
pub extern "C" fn dozer_state_hash(d: &Dozer) -> u64 {
    d.state_hash()
}

/// Turn the software PPU off to time the core alone, as on the console.
#[cfg(feature = "host")]
#[no_mangle]
pub extern "C" fn dozer_soft_enable(d: &mut Dozer, on: u32) {
    d.m.bus.soft_render = on != 0;
}

/// Reference image from the software PPU (test bench only).
#[cfg(feature = "host")]
#[no_mangle]
pub extern "C" fn dozer_soft_frame(d: &Dozer) -> *const u16 {
    d.m.bus.framebuffer.as_ptr()
}

/// First divergence found by `dozer_lockstep_frame`.
#[cfg(feature = "host")]
#[repr(C)]
#[derive(Default, Clone, Copy)]
pub struct DozerDiff {
    /// 0 = none, 1 = registers, 2 = clock, 3 = memory at the end of the frame.
    pub kind: u32,
    /// Block entered when it happened (address | thumb).
    pub key: u32,
    /// Register index (15 = pc, 16 = cpsr) or byte offset in the region.
    pub index: u32,
    pub region: u32,
    pub native: u64,
    pub reference: u64,
    pub native_blocks: u64,
    pub fallback_steps: u64,
}

/// Run one frame on both machines: `d` through the recompiled blocks and `r`
/// one interpreted instruction at a time, taking interrupts where `d` does.
/// Registers, flags and clock are compared after every block, and all memory
/// after the frame.
#[cfg(feature = "host")]
#[no_mangle]
pub extern "C" fn dozer_lockstep_frame(d: &mut Dozer, r: &mut Dozer, keys: u16, out: &mut DozerDiff) {
    *out = DozerDiff::default();
    let api = &d.api as *const FastApi as *const RtApi;
    let (a, b): (&mut Machine, &mut Machine) = (&mut d.m, &mut r.m);
    for m in [&mut *a, &mut *b] {
        m.bus.keys = !keys & 0x3FF;
        m.bus.frame_ready = false;
    }
    while !a.bus.frame_ready {
        let key = a.cpu.regs[15] | a.cpu.thumb() as u32;
        out.key = key;
        let service = a.bus.halted
            || (a.cpu.regs[15] == IRQ_RETURN_ADDR && a.cpu.mode() == Mode::Irq)
            || (a.bus.irq_pending() && !a.cpu.flag(gba_core::cpu::FLAG_I));
        match d.table.get(key) {
            Some(f) if !service => {
                f(api, a as *mut Machine as *mut c_void);
                out.native_blocks += 1;
                let mut guard = 0u32;
                while b.bus.clock < a.bus.clock && guard < 10_000_000 {
                    gba_core::capi::rt_interp_one(b as *mut Machine as *mut c_void);
                    guard += 1;
                }
            }
            _ => {
                a.step();
                b.step();
                out.fallback_steps += !service as u64;
            }
        }
        if a.bus.clock != b.bus.clock {
            out.kind = 2;
            (out.native, out.reference) = (a.bus.clock, b.bus.clock);
            return;
        }
        for i in 0..17 {
            let v = |m: &Machine| if i < 16 { m.cpu.regs[i] } else { m.cpu.cpsr };
            if v(a) != v(b) {
                out.kind = 1;
                out.index = i as u32;
                (out.native, out.reference) = (v(a) as u64, v(b) as u64);
                return;
            }
        }
    }
    let (x, y) = (&a.bus, &b.bus);
    let regions = [
        (&x.ewram[..], &y.ewram[..]),
        (&x.iwram[..], &y.iwram[..]),
        (&x.io[..], &y.io[..]),
        (&x.palette[..], &y.palette[..]),
        (&x.vram[..], &y.vram[..]),
        (&x.oam[..], &y.oam[..]),
        (&x.sram[..], &y.sram[..]),
    ];
    for (n, (p, q)) in regions.iter().enumerate() {
        if let Some(i) = (0..p.len()).find(|&i| p[i] != q[i]) {
            out.kind = 3;
            out.region = n as u32;
            out.index = i as u32;
            (out.native, out.reference) = (p[i] as u64, q[i] as u64);
            return;
        }
    }
}

/// Replace the frame with synthetic video state: random memory, sprites and
/// registers, some changing between lines, captured and rasterized exactly as
/// a game frame would be. Exercises what no recorded session reaches.
/// Mosaic stays off: the reference PPU does not implement it.
#[cfg(feature = "host")]
#[no_mangle]
pub extern "C" fn dozer_fuzz_frame(d: &mut Dozer, seed: u64) {
    use gba_core::Bus;
    let mut x = seed.wrapping_mul(0x9E37_79B9_7F4A_7C15) | 1;
    let mut rnd = move |n: u32| {
        x ^= x << 13;
        x ^= x >> 7;
        x ^= x << 17;
        ((x >> 32) as u32) % n
    };
    let b = &mut d.m.bus;
    let mut word = {
        let zeros = rnd(4);
        move |r: &mut dyn FnMut(u32) -> u32| if r(4) < zeros { 0 } else { r(0x1_0000) as u16 }
    };
    for a in (0..0x1_8000u32).step_by(2) {
        let v = word(&mut rnd);
        b.write16(0x0600_0000 + a, v);
    }
    for a in (0..0x400u32).step_by(2) {
        let v = rnd(0x1_0000) as u16;
        b.write16(0x0500_0000 + a, v);
    }
    let affine = |rnd: &mut dyn FnMut(u32) -> u32, one: bool| -> u16 {
        match rnd(4) {
            0 if one => 0x100,
            0 => 0,
            1 => (rnd(0x200) as i32 - 0x100) as u16,
            2 => (rnd(0x800) as i32 - 0x400) as u16,
            _ => rnd(0x1_0000) as u16,
        }
    };
    let count = [128, 128, 20, 4][rnd(4) as usize];
    for i in 0..128u32 {
        let (mut a0, a1, a2) = (rnd(0x1_0000), rnd(0x1_0000), rnd(0x1_0000));
        a0 &= !0x1000; // mosaic
        if i >= count {
            a0 = 0x200; // hidden
        }
        let m = affine(&mut rnd, i % 4 == 0 || i % 4 == 3);
        for (k, v) in [a0 as u16, a1 as u16, a2 as u16, m].into_iter().enumerate() {
            b.write16(0x0700_0000 + i * 8 + k as u32 * 2, v);
        }
    }
    let mode = [0, 0, 0, 1, 1, 2, 2, 3, 4, 5][rnd(10) as usize];
    let busy = [0, 0, 8, 1][rnd(4) as usize]; // chance of a change per line
    for line in 0..160usize {
        let all = line == 0;
        for reg in (0u32..0x56).step_by(2) {
            if reg == 0x4C || (0x04..0x08).contains(&reg) {
                continue;
            }
            if !all && (busy == 0 || rnd(busy * 24) != 0) {
                continue;
            }
            let v = match reg {
                0 => {
                    let blank = rnd(40) == 0;
                    (rnd(0x1_0000) as u16 & 0xFF70) | mode | if blank { 0x80 } else { 0 }
                }
                8..=0xE => rnd(0x1_0000) as u16 & !0x40,
                0x20 | 0x26 | 0x30 | 0x36 => affine(&mut rnd, true),
                0x22 | 0x24 | 0x32 | 0x34 => affine(&mut rnd, false),
                0x2A | 0x2E | 0x3A | 0x3E => [0, 0, 0xFFFF, rnd(0x1_0000)][rnd(4) as usize] as u16,
                _ => rnd(0x1_0000) as u16,
            };
            b.write16(0x0400_0000 + reg, v);
        }
        if !all && busy != 0 && rnd(busy * 6) == 0 {
            for _ in 0..8 {
                let (a, v) = (rnd(0x1_8000) & !1, rnd(0x1_0000) as u16);
                b.write16(0x0600_0000 + a, v);
                b.write16(0x0500_0000 + (a & 0x3FE), v);
                b.write16(0x0700_0000 + (a & 0x3F8) + 2, v);
            }
        }
        gba_core::vcap::capture_scanline(b, line);
        gba_core::ppu::render_scanline(b, line);
    }
}
