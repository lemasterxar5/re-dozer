//! Input scripts. One command per line, `#` comments:
//!   <frame> KEY[+KEY..] <hold>          press at a frame for `hold` frames
//!   <from>..<to> KEY <hold>/<period>    repeat a press over a range
//!   <from>..<to> MASH <seed>            seeded pseudo-random play
//! Keys: A B SELECT START RIGHT LEFT UP DOWN R L
#[derive(Default)]
pub struct Script {
    cmds: Vec<(u64, u64, u16, u64, u64)>, // from, to, keys, hold, period
    mash: Vec<(u64, u64, u64)>,
}
const NAMES: [&str; 10] = [
    "A", "B", "SELECT", "START", "RIGHT", "LEFT", "UP", "DOWN", "R", "L",
];
impl Script {
    pub fn load(path: &str) -> Result<Script, String> {
        let t = std::fs::read_to_string(path).map_err(|e| format!("{path}: {e}"))?;
        let mut s = Script::default();
        for (n, l) in t.lines().enumerate() {
            let l = l.split('#').next().unwrap().trim();
            if l.is_empty() {
                continue;
            }
            let bad = || format!("{path}:{}: cannot parse {l:?}", n + 1);
            let f: Vec<&str> = l.split_whitespace().collect();
            if f.len() != 3 {
                return Err(bad());
            }
            let num = |v: &str| v.parse::<u64>().map_err(|_| bad());
            let (from, to) = match f[0].split_once("..") {
                Some((a, b)) => (num(a)?, num(b)?),
                None => (num(f[0])?, u64::MAX),
            };
            if f[1] == "MASH" {
                s.mash.push((from, to, num(f[2])?));
                continue;
            }
            let mut keys = 0u16;
            for k in f[1].split('+') {
                keys |= 1 << NAMES.iter().position(|x| *x == k).ok_or_else(bad)?;
            }
            match f[2].split_once('/') {
                Some((h, p)) => s.cmds.push((from, to, keys, num(h)?, num(p)?)),
                None => {
                    let h = num(f[2])?;
                    s.cmds.push((from, from + h, keys, h, h.max(1)));
                }
            }
        }
        Ok(s)
    }
    /// Keys held at `frame`, active-high in KEYINPUT order.
    pub fn keys(&self, frame: u64) -> u16 {
        let mut k = 0;
        for &(from, to, keys, hold, period) in &self.cmds {
            if frame >= from && frame < to && (frame - from) % period < hold {
                k |= keys;
            }
        }
        for &(from, to, seed) in &self.mash {
            if frame >= from && frame < to {
                k |= mash(frame, seed);
            }
        }
        k
    }
}
/// Long direction holds with overlapping buttons and drill triggers.
fn mash(frame: u64, seed: u64) -> u16 {
    let r = |slot: u64, salt: u64| {
        let mut x = slot.wrapping_mul(0x9E37_79B9_7F4A_7C15) ^ seed.wrapping_mul(0xD6E8_FEB8_6659_FD93) ^ salt << 40;
        x ^= x >> 32;
        x = x.wrapping_mul(0xD6E8_FEB8_6659_FD93);
        x ^ x >> 32
    };
    let mut k = 0;
    k |= [1 << 4, 1 << 4, 1 << 4, 1 << 5, 1 << 6, 1 << 7, 1 << 4, 0][(r(frame / 45, 1) % 8) as usize];
    if r(frame / 14, 2) % 3 == 0 {
        k |= 1; // A: jump / confirm
    }
    if r(frame / 20, 3) % 5 == 0 {
        k |= 2;
    }
    k |= [1 << 8, 1 << 9, 1 << 8, 0, 0][(r(frame / 60, 4) % 5) as usize];
    if r(frame / 600, 5) % 9 == 0 && frame % 600 < 6 {
        k |= 1 << 3;
    }
    k
}
