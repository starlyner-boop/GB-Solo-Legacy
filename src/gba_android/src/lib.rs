//! GB Solo Legacy — cœur GBA embarquable (Android).
//!
//! Sur PC, gba-recomp tourne dans son propre processus avec sa fenêtre
//! (winit/wgpu/cpal). Sur Android, le lanceur SDL possède déjà l'activité et
//! l'écran : il pilote donc la machine à travers cette API C, image par
//! image, et s'occupe lui-même de l'affichage, du son et des commandes.
//!
//! La traduction native du jeu (libgba_<jeu>.so) est précompilée sur le PC
//! pour ARM64 et livrée dans l'APK ; le comptoir d'échange (solo_trade.rs)
//! est le même que sur PC.

use gba_core::capi::{RcgBlock, RtApi, RT_API};
use gba_core::Machine;
use std::ffi::{c_char, c_void, CStr};

#[path = "../../../third_party/gba-recomp/crates/recomp/src/solo_trade.rs"]
mod solo_trade;

type BlockFn = extern "C" fn(*const RtApi, *mut c_void) -> u32;

const ROM_BASE: u32 = 0x0800_0000;
const IWRAM_BASE: u32 = 0x0300_0000;
const EWRAM_BASE: u32 = 0x0200_0000;

/// Table d'aiguillage adresse invitée -> bloc natif (comme gba-recomp).
struct BlockTable {
    rom: Vec<Option<BlockFn>>,
    iwram: Vec<Option<BlockFn>>,
    other: std::collections::HashMap<u32, BlockFn>,
}

impl BlockTable {
    fn load(lib: &libloading::Library) -> Result<BlockTable, String> {
        let blocks: &[RcgBlock] = unsafe {
            let blocks: libloading::Symbol<*const RcgBlock> = lib.get(b"rcg_blocks").map_err(|e| e.to_string())?;
            let count: libloading::Symbol<*const u64> = lib.get(b"rcg_block_count").map_err(|e| e.to_string())?;
            std::slice::from_raw_parts(*blocks, **count as usize)
        };
        let rom_max = blocks
            .iter()
            .map(|b| b.key.wrapping_sub(ROM_BASE) as usize)
            .filter(|&r| r < 0x0200_0000)
            .map(|r| r + 1)
            .max()
            .unwrap_or(0);
        let mut t = BlockTable { rom: vec![None; rom_max], iwram: vec![None; 0x8000], other: Default::default() };
        for b in blocks {
            let r = b.key.wrapping_sub(ROM_BASE) as usize;
            let w = b.key.wrapping_sub(IWRAM_BASE) as usize;
            if r < t.rom.len() {
                t.rom[r] = Some(b.func);
            } else if w < t.iwram.len() {
                t.iwram[w] = Some(b.func);
            } else {
                t.other.insert(b.key, b.func);
            }
        }
        Ok(t)
    }

    #[inline(always)]
    fn get(&self, key: u32) -> Option<BlockFn> {
        let r = key.wrapping_sub(ROM_BASE) as usize;
        if r < self.rom.len() {
            return self.rom[r];
        }
        let w = key.wrapping_sub(IWRAM_BASE) as usize;
        if w < self.iwram.len() {
            return self.iwram[w];
        }
        let _ = EWRAM_BASE;
        if self.other.is_empty() {
            None
        } else {
            self.other.get(&key).copied()
        }
    }
}

/// Une image du jeu : blocs natifs quand ils existent, interpréteur sinon,
/// interruptions aux frontières de blocs (même séquence que gba-recomp).
fn run_frame(m: &mut Machine, table: &BlockTable, max_steps: u64) {
    solo_trade::frame(m);
    m.bus.frame_ready = false;
    let mptr = m as *mut Machine as *mut c_void;
    let mut steps = 0u64;
    while !m.bus.frame_ready && steps < max_steps {
        steps += 1;
        if m.bus.halted
            || (!m.bus.real_bios
                && m.cpu.regs[15] == gba_core::machine::IRQ_RETURN_ADDR
                && m.cpu.mode() == gba_core::Mode::Irq)
            || (m.bus.irq_pending() && !m.cpu.flag(gba_core::cpu::FLAG_I))
        {
            m.step();
            continue;
        }
        let key = m.cpu.regs[15] | m.cpu.thumb() as u32;
        if let Some(h) = m.bus.mp2k.as_deref() {
            if h.active && h.hook_match(key) {
                m.bus.mp2k_frame_hook(key);
            }
        }
        if solo_trade::hook(m, key) {
            continue;
        }
        match table.get(key) {
            Some(f) => {
                f(&RT_API, mptr);
            }
            None => {
                m.step();
            }
        }
    }
    solo_trade::post_frame(m);
}

pub struct Gba {
    machine: Machine,
    table: BlockTable,
    _lib: libloading::Library,
    sav_path: String,
    sav_hash: u64,
}

fn fnv64(d: &[u8]) -> u64 {
    let mut h = 0xcbf2_9ce4_8422_2325u64;
    for &b in d {
        h ^= b as u64;
        h = h.wrapping_mul(0x100_0000_01b3);
    }
    h
}

fn cstr(p: *const c_char) -> Option<String> {
    if p.is_null() {
        return None;
    }
    unsafe { CStr::from_ptr(p) }.to_str().ok().map(str::to_string)
}

/// Ouvre un jeu à partir de la ROM en mémoire (copiée). `lib_path` :
/// traduction native précompilée. Renvoie NULL en cas d'erreur (message dans
/// `err`, si fourni).
#[no_mangle]
pub extern "C" fn gbasolo_open(
    rom_data: *const u8,
    rom_len: usize,
    sav_path: *const c_char,
    lib_path: *const c_char,
    err: *mut c_char,
    err_len: usize,
) -> *mut Gba {
    let fail = |msg: String| {
        if !err.is_null() && err_len > 0 {
            let b = msg.as_bytes();
            let n = b.len().min(err_len - 1);
            unsafe {
                std::ptr::copy_nonoverlapping(b.as_ptr(), err as *mut u8, n);
                *err.add(n) = 0;
            }
        }
        std::ptr::null_mut()
    };
    let (Some(sav_path), Some(lib_path)) = (cstr(sav_path), cstr(lib_path)) else {
        return fail("bad arguments".into());
    };
    if rom_data.is_null() || rom_len < 0xC0 {
        return fail("missing ROM".into());
    }
    let rom = unsafe { std::slice::from_raw_parts(rom_data, rom_len) }.to_vec();
    let lib = match unsafe { libloading::Library::new(&lib_path) } {
        Ok(l) => l,
        Err(e) => return fail(format!("{lib_path}: {e}")),
    };
    let table = match BlockTable::load(&lib) {
        Ok(t) => t,
        Err(e) => return fail(e),
    };
    let mut machine = Machine::new(rom);
    if let Ok(sav) = std::fs::read(&sav_path) {
        machine.bus.load_save_data(&sav);
    }
    machine.bus.tap_channels = false;
    solo_trade::install(&mut machine);
    let sav_hash = machine.bus.save_data().map(fnv64).unwrap_or(0);
    Box::into_raw(Box::new(Gba { machine, table, _lib: lib, sav_path, sav_hash }))
}

/// Avance d'une image avec l'état des touches (bits actifs à 0, registre
/// KEYINPUT : A B Select Start Droite Gauche Haut Bas R L).
#[no_mangle]
pub extern "C" fn gbasolo_run_frame(g: *mut Gba, keys: u16) {
    let Some(g) = (unsafe { g.as_mut() }) else { return };
    g.machine.bus.keys = keys & 0x3FF;
    run_frame(&mut g.machine, &g.table, 5_000_000);
    if solo_trade::take_flush_request() {
        gbasolo_flush_save(g); // auto-save: on disk right away
    }
}

/// Sauvegarde automatique au changement de carte (menu pause du lanceur).
#[no_mangle]
pub extern "C" fn gbasolo_set_autosave(on: i32) {
    solo_trade::set_autosave(on != 0, false);
}

#[no_mangle]
pub extern "C" fn gbasolo_autosave() -> i32 {
    solo_trade::autosave_enabled() as i32
}

/// Image courante : 240 x 160 pixels BGR555.
#[no_mangle]
pub extern "C" fn gbasolo_framebuffer(g: *const Gba) -> *const u16 {
    match unsafe { g.as_ref() } {
        Some(g) => g.machine.bus.framebuffer.as_ptr(),
        None => std::ptr::null(),
    }
}

/// Fréquence des échantillons audio (Hz).
#[no_mangle]
pub extern "C" fn gbasolo_audio_rate() -> u32 {
    gba_core::mem::AUDIO_RATE_HZ
}

/// Copie (et retire) les échantillons produits : stéréo entrelacée, 16 bits.
/// Renvoie le nombre de valeurs copiées.
#[no_mangle]
pub extern "C" fn gbasolo_take_audio(g: *mut Gba, out: *mut i16, max: usize) -> usize {
    let Some(g) = (unsafe { g.as_mut() }) else { return 0 };
    let buf = &mut g.machine.bus.audio_buf;
    let n = buf.len().min(max) & !1;
    if !out.is_null() {
        unsafe { std::ptr::copy_nonoverlapping(buf.as_ptr(), out, n) };
    }
    buf.drain(..n);
    if buf.len() > 65536 {
        buf.clear(); /* consommateur absent : on ne garde pas de retard */
    }
    n
}

/// Écrit la sauvegarde si elle a changé (fichier temporaire puis
/// renommage). Renvoie 1 si un fichier a été écrit.
#[no_mangle]
pub extern "C" fn gbasolo_flush_save(g: *mut Gba) -> i32 {
    let Some(g) = (unsafe { g.as_mut() }) else { return 0 };
    let Some(data) = g.machine.bus.save_data() else { return 0 };
    let h = fnv64(data);
    if h == g.sav_hash {
        return 0;
    }
    let tmp = format!("{}.tmp", g.sav_path);
    if std::fs::write(&tmp, data).is_ok() && std::fs::rename(&tmp, &g.sav_path).is_ok() {
        g.sav_hash = h;
        return 1;
    }
    0
}

#[no_mangle]
pub extern "C" fn gbasolo_close(g: *mut Gba) {
    if g.is_null() {
        return;
    }
    gbasolo_flush_save(g);
    drop(unsafe { Box::from_raw(g) });
}
