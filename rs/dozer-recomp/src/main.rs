//! dozer-recomp: the Drill Dozer front end to gba-recomp's engine.
//!
//!   shots  <rom> --script S --at F,F,.. --out sheet.png   contact sheet (interpreter)
//!   profile <rom> --script S --frames N --seeds out.txt   observed code entry points
//!   keys   <rom> --script S --frames N --out F.keys       script as one u16 per frame (bench)
//!   emit   <rom> --seeds a.txt[,b.txt] --out DIR          translate to C
//!            [--prefix e --table dozer_eur_blocks]        names, when two games are linked together

use std::collections::{BTreeMap, BTreeSet};
use std::fmt::Write as _;

use gba_core::{Machine, StepEvent};
use recomp_core::{analyze, emit};

mod png;
mod script;

type Res<T> = Result<T, String>;

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let r = match args.first().map(String::as_str) {
        Some("shots") => shots(&args[1..]),
        Some("profile") => profile(&args[1..]),
        Some("emit") => emit_c(&args[1..]),
        Some("keys") => keys(&args[1..]),
        Some("dump") => dump(&args[1..]),
        Some("watch") => watch(&args[1..]),
        Some("scroll") => scroll(&args[1..]),
        _ => Err("usage: dozer-recomp shots|profile|emit|keys <rom> [options]".into()),
    };
    if let Err(e) = r {
        eprintln!("error: {e}");
        std::process::exit(1);
    }
}

struct Opts {
    rom: Vec<u8>,
    named: BTreeMap<String, String>,
}
fn opts(args: &[String]) -> Res<Opts> {
    let path = args.first().ok_or("missing ROM path")?;
    let rom = std::fs::read(path).map_err(|e| format!("{path}: {e}"))?;
    let mut named = BTreeMap::new();
    let mut it = args[1..].iter();
    while let Some(k) = it.next() {
        let k = k.strip_prefix("--").ok_or(format!("unexpected {k}"))?;
        named.insert(k.into(), it.next().ok_or(format!("--{k} needs a value"))?.clone());
    }
    Ok(Opts { rom, named })
}
impl Opts {
    fn get(&self, k: &str) -> Res<&str> {
        self.named.get(k).map(String::as_str).ok_or(format!("missing --{k}"))
    }
    fn num(&self, k: &str, default: u64) -> Res<u64> {
        self.named
            .get(k)
            .map_or(Ok(default), |v| v.parse().map_err(|e| format!("--{k}: {e}")))
    }
    fn script(&self) -> Res<script::Script> {
        match self.named.get("script") {
            Some(p) => script::Script::load(p),
            None => Ok(script::Script::default()),
        }
    }
}

fn keys(args: &[String]) -> Res<()> {
    let o = opts(args)?;
    let s = o.script()?;
    let bytes: Vec<u8> = (0..o.num("frames", 20000)?)
        .flat_map(|f| s.keys(f).to_le_bytes())
        .collect();
    let p = o.get("out")?;
    std::fs::write(p, bytes).map_err(|e| format!("{p}: {e}"))
}

/// Raw machine memory at chosen frames, for reverse engineering:
/// io(1K) pal(1K) vram(96K) oam(1K) ewram(256K) iwram(32K).
fn dump(args: &[String]) -> Res<()> {
    let o = opts(args)?;
    let s = o.script()?;
    let at: BTreeSet<u64> = o.get("at")?.split(',').filter_map(|v| v.parse().ok()).collect();
    let last = *at.last().ok_or("--at")?;
    let mut m = Machine::new(o.rom.clone());
    while m.bus.frames <= last {
        let f = m.bus.frames;
        m.bus.keys = !s.keys(f) & 0x3FF;
        m.bus.audio_buf.clear();
        m.bus.soft_render = at.contains(&f);
        m.run_frame(50_000_000);
        if at.contains(&f) {
            let b = &m.bus;
            let mut out = Vec::new();
            for r in [&b.io[..], &b.palette, &b.vram, &b.oam, &b.ewram, &b.iwram] {
                out.extend_from_slice(r);
            }
            let p = format!("{}_{f:06}.bin", o.get("out")?);
            std::fs::write(&p, out).map_err(|e| format!("{p}: {e}"))?;
        }
    }
    println!("io size {}", m.bus.io.len());
    Ok(())
}

/// Who changes a work-RAM range (`--lo --hi`, hex) between two frames: the
/// instruction, its registers and the recent call targets, one line per place.
fn watch(args: &[String]) -> Res<()> {
    let o = opts(args)?;
    let s = o.script()?;
    let hex = |k: &str| u32::from_str_radix(o.get(k)?, 16).map_err(|e| format!("--{k}: {e}"));
    let (lo, hi) = (hex("lo")?, hex("hi")?);
    let (from, to) = (o.num("from", 0)?, o.num("to", 0)?);
    let mut m = Machine::new(o.rom.clone());
    m.bus.soft_render = false;
    if let Some(p) = o.named.get("state") {
        if !m.load_state(&std::fs::read(p).map_err(|e| format!("{p}: {e}"))?) {
            return Err(format!("{p}: not a valid state"));
        }
    }
    while m.bus.frames < from {
        m.bus.keys = !s.keys(m.bus.frames) & 0x3FF;
        m.bus.audio_buf.clear();
        m.run_frame(50_000_000);
    }
    let view = |m: &Machine| -> Vec<u8> {
        match lo >> 24 {
            2 => m.bus.ewram[(lo & 0x3FFFF) as usize..(hi & 0x3FFFF) as usize].to_vec(),
            3 => m.bus.iwram[(lo & 0x7FFF) as usize..(hi & 0x7FFF) as usize].to_vec(),
            _ => m.bus.vram[(lo & 0x1FFFF) as usize..(hi & 0x1FFFF) as usize].to_vec(),
        }
    };
    let o_rom = &o.rom;
    let mut old = view(&m);
    let mut stack: Vec<u32> = Vec::new();
    let mut seen: BTreeMap<u32, u32> = BTreeMap::new();
    let mut last = u64::MAX;
    while m.bus.frames < to {
        if m.bus.frames != last {
            last = m.bus.frames;
            m.bus.keys = !s.keys(last) & 0x3FF;
            m.bus.audio_buf.clear();
        }
        let (pc, lr, before) = (m.cpu.regs[15], m.cpu.regs[14], m.cpu.regs);
        m.step();
        if m.cpu.regs[14] != lr && (m.cpu.regs[14] & !1).wrapping_sub(pc) <= 4 {
            stack.push(m.cpu.regs[15]);
            if stack.len() > 12 {
                stack.remove(0);
            }
        }
        let same = match lo >> 24 {
            2 => m.bus.ewram[(lo & 0x3FFFF) as usize..(hi & 0x3FFFF) as usize] == old[..],
            3 => m.bus.iwram[(lo & 0x7FFF) as usize..(hi & 0x7FFF) as usize] == old[..],
            _ => m.bus.vram[(lo & 0x1FFFF) as usize..(hi & 0x1FFFF) as usize] == old[..],
        };
        if !same {
            let now = view(&m);
            let at = (0..now.len()).find(|&i| now[i] != old[i]).unwrap();
            let n = seen.entry(pc).or_insert(0);
            *n += 1;
            if *n <= 3 {
                println!("f{} pc {pc:08x} wrote {:08x}, {} bytes; regs {:08x?}\n   calls {:08x?}", m.bus.frames, lo + at as u32,
                    now.iter().zip(&old).filter(|(a, b)| a != b).count(), &before[..15], stack);
                let sp = (before[13] & 0x7FFF) as usize;
                let w = |i: usize| u32::from_le_bytes(m.bus.iwram[sp + i * 4..sp + i * 4 + 4].try_into().unwrap());
                let n = ((0x7F00usize.saturating_sub(sp)) / 4).min(160);
                let bl = |r: u32| {
                    let o = (r & 0x7F_FFFE) as usize;
                    o >= 4 && o < 0xFE000 && o_rom[o - 3] & 0xF8 == 0xF0 && o_rom[o - 1] & 0xF8 == 0xF8
                };
                println!("   stack {:08x?}", (0..n).map(w).filter(|r| r >> 24 == 8 && r & 1 == 1 && bl(*r)).collect::<Vec<_>>());
            }
            old = now;
        }
    }
    for (pc, n) in seen {
        println!("{pc:08x}: {n} changes");
    }
    Ok(())
}

/// Background scroll positions every `--every` frames.
fn scroll(args: &[String]) -> Res<()> {
    let o = opts(args)?;
    let s = o.script()?;
    let (n, every) = (o.num("frames", 12000)?, o.num("every", 60)?);
    let mut m = Machine::new(o.rom.clone());
    m.bus.soft_render = false;
    m.bus.vcap.enabled = true;
    while m.bus.frames < n {
        m.bus.keys = !s.keys(m.bus.frames) & 0x3FF;
        m.bus.audio_buf.clear();
        m.run_frame(50_000_000);
        if m.bus.frames % every == 0 {
            let r = &m.bus.vcap.lines[80].regs;
            println!("{} {:04x} | {} {} | {} {} | {} {} | {} {}", m.bus.frames, r[0], r[8], r[9], r[10], r[11], r[12], r[13], r[14], r[15]);
        }
    }
    Ok(())
}

/// Contact sheet of chosen frames, four per row, from the reference machine.
fn shots(args: &[String]) -> Res<()> {
    let o = opts(args)?;
    let s = o.script()?;
    let mut at: Vec<u64> = o
        .get("at")?
        .split(',')
        .map(|v| v.parse().map_err(|e| format!("--at: {e}")))
        .collect::<Res<_>>()?;
    at.sort_unstable();
    let last = *at.last().unwrap();
    let mut m = Machine::new(o.rom.clone());
    let mut frames = Vec::new();
    while m.bus.frames <= last {
        m.bus.keys = !s.keys(m.bus.frames) & 0x3FF;
        m.bus.audio_buf.clear();
        m.bus.soft_render = at.binary_search(&m.bus.frames).is_ok();
        m.run_frame(50_000_000);
        if at.binary_search(&(m.bus.frames - 1)).is_ok() {
            frames.push(m.bus.framebuffer.clone());
        }
    }
    let cols = frames.len().clamp(1, 4);
    let rows = frames.len().div_ceil(cols);
    let (w, h) = (cols * 244, rows * 164);
    let mut rgb = vec![64u8; w * h * 3];
    for (i, f) in frames.iter().enumerate() {
        let (ox, oy) = ((i % cols) * 244 + 2, (i / cols) * 164 + 2);
        for y in 0..160 {
            for x in 0..240 {
                let p = f[y * 240 + x];
                let d = ((oy + y) * w + ox + x) * 3;
                for c in 0..3 {
                    let v = (p >> (5 * c)) & 31;
                    rgb[d + c] = (v << 3 | v >> 2) as u8;
                }
            }
        }
    }
    png::write(o.get("out")?, w, h, &rgb)?;
    println!("{} frames -> {}", frames.len(), o.get("out")?);
    Ok(())
}

/// Seeds file: `r <hex key>` for ROM entries, and for IWRAM entries
/// `i <hex key> <hex bytes>` with the code window live when it was observed.
const IW_WINDOW: usize = 1024;

fn profile(args: &[String]) -> Res<()> {
    let o = opts(args)?;
    let s = o.script()?;
    let frames = o.num("frames", 3600)?;
    let mut m = Machine::new(o.rom.clone());
    if let Some(p) = o.named.get("save") {
        m.bus.load_save_data(&std::fs::read(p).map_err(|e| format!("{p}: {e}"))?);
    }
    m.bus.soft_render = false;
    let mut rom_seen = vec![false; m.bus.rom.len()];
    let mut iw: BTreeMap<u32, Vec<u8>> = BTreeMap::new();
    let mut other: BTreeSet<u32> = BTreeSet::new();
    let mut last = u64::MAX;
    while m.bus.frames < frames {
        if m.bus.frames != last {
            last = m.bus.frames;
            m.bus.keys = !s.keys(last) & 0x3FF;
            m.bus.audio_buf.clear();
        }
        let end = match m.step() {
            StepEvent::Instr(i) => Some(i.addr.wrapping_add(i.size())),
            StepEvent::Idle => None,
        };
        let pc = m.cpu.regs[15];
        if end.is_none() && m.cpu.mode() != gba_core::Mode::Irq {
            // Waking up or returning from an interrupt resumes mid-block:
            // recompiled code only takes interrupts at block boundaries.
            continue;
        }
        if end != Some(pc) {
            let key = pc | m.cpu.thumb() as u32;
            match pc >> 24 {
                0x08 => {
                    if let Some(s) = rom_seen.get_mut((key & 0x01FF_FFFF) as usize) {
                        *s = true;
                    }
                }
                0x03 => {
                    iw.entry(key).or_insert_with(|| {
                        let off = (pc & 0x7FFF) as usize;
                        m.bus.iwram[off..(off + IW_WINDOW).min(0x8000)].to_vec()
                    });
                }
                0x00 => {}
                _ => {
                    other.insert(key);
                }
            }
        }
    }
    let mut out = String::new();
    let rom: Vec<u32> = (0..rom_seen.len())
        .filter(|&i| rom_seen[i])
        .map(|i| 0x0800_0000 + i as u32)
        .collect();
    for k in &rom {
        let _ = writeln!(out, "r {k:08x}");
    }
    for (k, b) in &iw {
        let _ = write!(out, "i {k:08x} ");
        for x in b {
            let _ = write!(out, "{x:02x}");
        }
        out.push('\n');
    }
    let p = o.get("seeds")?;
    std::fs::write(p, out).map_err(|e| format!("{p}: {e}"))?;
    println!(
        "{frames} frames: {} rom, {} iwram, {} other-region entries {:x?}, unhandled swi mask {:x}",
        rom.len(),
        iw.len(),
        other.len(),
        other.iter().take(4).collect::<Vec<_>>(),
        m.bus.unhandled_swis
    );
    Ok(())
}

/// Function starts the recursive walk may miss (reached only through data
/// tables): Thumb `push {.., lr}`, every aligned odd pointer into the code
/// region held anywhere in the ROM, and the cases of `switch` jump tables,
/// which are even pointers stored next to the code that uses them.
/// Extra seeds are harmless — unreached blocks are never dispatched.
fn sweep(rom: &[u8], code_end: u32) -> BTreeSet<u32> {
    let mut s = BTreeSet::new();
    let end = (code_end & 0x01FF_FFFF) as usize;
    let h = |o: usize| u16::from_le_bytes([rom[o], rom[o + 1]]);
    for o in (0xC0..end).step_by(2) {
        if h(o) & 0xFF00 == 0xB500 {
            s.insert((0x0800_0000 + o as u32) | 1);
        }
    }
    for o in (0..rom.len() - 3).step_by(4) {
        let v = u32::from_le_bytes(rom[o..o + 4].try_into().unwrap());
        if !(0x0800_00C0..code_end).contains(&v) {
            continue;
        }
        if v & 1 == 1 || (o < end && v.abs_diff(0x0800_0000 + o as u32) < 0x4000) {
            s.insert(v | 1);
        }
    }
    s.extend(arm_veneers(&rom[..end], 0x0800_0000));
    s
}

/// ARM code entered from Thumb through `add rN, pc, #imm; bx rN`.
fn arm_veneers(code: &[u8], base: u32) -> BTreeSet<u32> {
    let h = |o: usize| u16::from_le_bytes([code[o], code[o + 1]]);
    let mut s = BTreeSet::new();
    for o in (0..code.len().saturating_sub(3)).step_by(2) {
        let (adr, bx) = (h(o), h(o + 2));
        if adr & 0xF800 == 0xA000 && bx == 0x4700 | (adr >> 8 & 7) << 3 {
            let to = ((base + o as u32 + 4) & !3) + (adr as u32 & 0xFF) * 4;
            if to < base + code.len() as u32 {
                s.insert(to);
            }
        }
    }
    s
}

/// IWRAM as it looked when a set of entry points ran. The game reuses some
/// addresses (it runs its SRAM routines from a copy on the stack), so entries
/// whose code disagrees go to separate layers, each translated on its own.
struct Layer {
    ram: Vec<u8>,
    have: Vec<bool>,
    seeds: BTreeSet<u32>,
}
/// Bytes that must agree for an entry to share a layer.
const IW_MATCH: usize = 24;

fn emit_c(args: &[String]) -> Res<()> {
    let o = opts(args)?;
    let out = o.get("out")?;
    let unit = o.num("unit", 1 << 20)? as usize;
    let prefix = o.named.get("prefix").map_or("b", String::as_str);
    let table = o.named.get("table").map_or("dozer_blocks", String::as_str);
    let mut rom_seeds: BTreeSet<u32> = BTreeSet::new();
    let mut layers: Vec<Layer> = Vec::new();
    for f in o.get("seeds")?.split(',').filter(|f| !f.is_empty()) {
        let text = std::fs::read_to_string(f).map_err(|e| format!("{f}: {e}"))?;
        for line in text.lines() {
            let mut w = line.split_whitespace();
            let (Some(kind), Some(k)) = (w.next(), w.next()) else {
                continue;
            };
            let key = u32::from_str_radix(k, 16).map_err(|e| format!("{f}: {k}: {e}"))?;
            if kind == "r" {
                rom_seeds.insert(key);
                continue;
            }
            let bytes: Vec<u8> = w
                .next()
                .unwrap_or("")
                .as_bytes()
                .chunks(2)
                .map(|c| u8::from_str_radix(std::str::from_utf8(c).unwrap(), 16).unwrap())
                .collect();
            let off = (key & 0x7FFE) as usize;
            let fits = |l: &Layer| {
                (0..IW_MATCH.min(bytes.len())).all(|i| !l.have[off + i] || l.ram[off + i] == bytes[i])
            };
            let at = layers.iter().position(fits).unwrap_or_else(|| {
                layers.push(Layer {
                    ram: vec![0; 0x8000],
                    have: vec![false; 0x8000],
                    seeds: BTreeSet::new(),
                });
                layers.len() - 1
            });
            let l = &mut layers[at];
            for (i, v) in bytes.iter().enumerate() {
                if !l.have[off + i] {
                    l.have[off + i] = true;
                    l.ram[off + i] = *v;
                }
            }
            l.seeds.insert(key);
        }
    }
    let observed_max = rom_seeds.iter().max().copied().unwrap_or(0);
    let code_end = o.num("code-end", (observed_max as u64 + 0x4000) & !3)? as u32;
    let observed = rom_seeds.len();
    if o.num("sweep", 1)? != 0 {
        rom_seeds.extend(sweep(&o.rom, code_end));
    }
    println!(
        "seeds: {observed} observed rom, {} with sweep, iwram layers {:?}; code end {code_end:08x}",
        rom_seeds.len(),
        layers.iter().map(|l| l.seeds.len()).collect::<Vec<_>>()
    );
    std::fs::create_dir_all(out).map_err(|e| e.to_string())?;
    for f in std::fs::read_dir(out).map_err(|e| e.to_string())?.flatten() {
        let n = f.file_name().to_string_lossy().into_owned();
        if n.starts_with("dozer_") && n.ends_with(".c") {
            std::fs::remove_file(f.path()).map_err(|e| e.to_string())?;
        }
    }
    // Later layers first: a block's guard falls through to the next layer
    // that holds the same key, which need not be the one right after.
    let mut next_keys: BTreeMap<u32, usize> = BTreeMap::new();
    let mut tables = Vec::new();
    for i in (0..layers.len().max(1)).rev() {
        let empty = vec![0u8; 0x8000];
        let view = analyze::View {
            rom: &o.rom,
            ewram: None,
            iwram: Some(layers.get(i).map_or(&empty, |l| &l.ram)),
            bios: None,
        };
        let mut seeds: BTreeSet<u32> = layers.get(i).map_or_else(BTreeSet::new, |l| l.seeds.clone());
        if let Some(l) = layers.get(i) {
            seeds.extend(arm_veneers(&l.ram, 0x0300_0000));
        }
        if i == 0 {
            seeds.extend(&rom_seeds);
        }
        let list: Vec<u32> = seeds.into_iter().collect();
        let mut an = analyze::analyze(&view, &list);
        // Literal harvesting follows data that merely looks like pointers;
        // drop what lies outside the code region. ROM code belongs to layer 0.
        an.blocks
            .retain(|b| b.addr >> 24 == 3 || (i == 0 && b.addr < code_end));
        println!(
            "layer {i}: {} blocks, {} instructions",
            an.blocks.len(),
            an.blocks.iter().map(|b| b.instrs.len()).sum::<usize>()
        );
        let mut n = 0;
        emit::emit_c_chunked(&an, &view, unit, |c, _| {
            let path = format!("{out}/dozer_{i}_{n:03}.c");
            n += 1;
            let c = specialize(c, &view, prefix, i, &next_keys)?;
            std::fs::write(&path, c).map_err(|e| format!("{path}: {e}"))
        })?;
        // A key present in this layer already chains to the ones below it.
        tables.push((i, an.blocks.iter().map(|b| b.key()).collect::<BTreeSet<u32>>()));
        next_keys.extend(an.blocks.iter().filter(|b| b.addr >> 24 == 3).map(|b| (b.key(), i)));
    }
    // The dispatch table: each key once, entering through its first layer.
    let mut t = String::from("// Generated by dozer-recomp; do not distribute.\n#include \"recomp_rt.h\"\n");
    let mut done = BTreeSet::new();
    let mut rows = String::new();
    for (i, keys) in tables.iter().rev() {
        for &k in keys {
            if done.insert(k) {
                let f = name(prefix, *i, k);
                let _ = writeln!(t, "extern uint32_t {f}(const RtApi*, void*);");
                let _ = writeln!(rows, "    {{ 0x{k:08x}u, {f} }},");
            }
        }
    }
    let _ = write!(
        t,
        "const RcgBlock {table}[] = {{\n{rows}}};\nconst uint64_t {table}_count = {};\n",
        done.len()
    );
    std::fs::write(format!("{out}/dozer_table.c"), t).map_err(|e| e.to_string())?;
    println!("{} dispatch keys", done.len());
    Ok(())
}

fn name(prefix: &str, layer: usize, key: u32) -> String {
    let t = if key & 1 != 0 { 't' } else { 'a' };
    format!("{prefix}{layer}_{:08x}_{t}", key & !1)
}

/// Point gba-recomp's output at recomp_rt.h: same statements, but memory
/// and clock accesses go through the inlined helpers.
fn specialize(c: &str, view: &analyze::View, prefix: &str, layer: usize, next: &BTreeMap<u32, usize>) -> Res<String> {
    let body = c.strip_prefix(emit::PREAMBLE).ok_or("unexpected preamble")?;
    // The engine's own table is replaced by dozer_table.c.
    let body = &body[..body.find("extern uint32_t b_").unwrap_or(body.len())];
    let mut s = String::with_capacity(c.len() + 4096);
    s.push_str("// Generated from the game image by dozer-recomp; do not distribute.\n#include \"recomp_rt.h\"\n");
    let mut key = 0u32;
    for line in body.lines() {
        if let Some(r) = line.strip_prefix("uint32_t b_") {
            let a = u32::from_str_radix(&r[..8], 16).map_err(|e| e.to_string())?;
            key = a | (&r[8..10] == "_t") as u32;
            if let Some(&to) = next.get(&key) {
                let _ = writeln!(s, "extern uint32_t {}(const RtApi*, void*);", name(prefix, to, key));
            }
        }
        if let Some(rest) = line.trim_start().strip_prefix("if (!a->guard(m, 0x") {
            // a->guard(m, 0xADDRu, LENu, 0xHASHull) -> direct byte comparison
            let mut f = rest.split(", ");
            let addr = f.next().and_then(|v| v.strip_suffix('u')).ok_or("guard addr")?;
            let len = f.next().and_then(|v| v.strip_suffix('u')).ok_or("guard len")?;
            let addr = u32::from_str_radix(addr, 16).map_err(|e| e.to_string())?;
            let len: usize = len.parse().map_err(|_| "guard len")?;
            let bytes = view.bytes(addr, len).ok_or("guard bytes")?;
            let tail = &line[line.find("ull))").ok_or("guard tail")? + 5..];
            s.push_str("    static const uint8_t want_[] = {");
            for b in bytes {
                let _ = write!(s, "{b},");
            }
            let tail = if let Some(&to) = next.get(&key) {
                format!(" return {}(a, m);", name(prefix, to, key))
            } else {
                tail.to_string()
            };
            let _ = writeln!(s, "}};\n    if (!rt_same(a, 0x{addr:08x}u, want_, {len}u)){tail}");
            continue;
        }
        s.push_str(line);
        s.push('\n');
    }
    for f in ["read8", "read16", "read32", "write8", "write16", "write32", "tick"] {
        s = s.replace(&format!("a->{f}(m, "), &format!("rt_{f}(a, m, "));
    }
    Ok(s.replace("uint32_t b_", &format!("uint32_t {prefix}{layer}_")))
}
