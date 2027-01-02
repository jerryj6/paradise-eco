// Run against a disposable Wave 3 image with Orbit in slot 0 and an erased vault.
// The host backing file is never written.
use capybara::emulator::{Machine, StepResult};
use std::{env, fs, path::Path};

fn word(b: &[u8], i: usize) -> u32 {
    u32::from_le_bytes(b[i..i + 4].try_into().unwrap())
}
fn call(m: &mut Machine, addr: u32, args: [u32; 3], mock: (u32, u32, usize)) -> (u32, usize) {
    let saved = m.cpu.regs.clone();
    let running = m.is_running;
    let mut hits = 0;
    for (i, v) in args.into_iter().enumerate() {
        m.cpu.regs.set_reg(i as _, v);
    }
    // An injected function call must not inherit a conditional Thumb IT
    // block from the interrupted code. Restore it with the saved registers.
    m.cpu.regs.itstate = 0;
    m.cpu.regs.pc = addr & !1;
    m.cpu.regs.lr = 0x10000001;
    for _ in 0..15_000_000 {
        let pc = m.cpu.regs.pc;
        if pc == 0x10000000 {
            let result = m.cpu.regs.get_reg(0);
            assert_eq!(
                m.cpu.regs.primask, saved.primask,
                "IRQ mask changed at {addr:x}"
            );
            m.cpu.regs = saved;
            m.is_running = running;
            return (result, hits);
        }
        if mock.0 != 0 && pc == (mock.0 & !1) && hits < mock.2 {
            hits += 1;
            // The SPI fault selector allows zero, one or two successful waits first.
            let result = if mock.2 == usize::MAX {
                u32::from(hits <= mock.1 as usize)
            } else {
                mock.1
            };
            m.cpu.regs.set_reg(0, result);
            m.cpu.regs.pc = m.cpu.regs.lr & !1;
            continue;
        }
        assert!(
            !matches!(m.step(), StepResult::Undefined(_) | StepResult::Halt),
            "stop at {pc:x}"
        );
    }
    panic!("timeout in {addr:x} at {:x}, mock hits {hits}", m.cpu.regs.pc);
}
// Recovered adult Neon fixture. Drive the stock menu with buttons and supply
// 23:00 at its time check. No scene, menu result or sleep flag is forced.
fn check_download(m: &mut Machine, stock: bool) {
    let mut checks = 0;
    for (n, key) in "...........bbbbbbbbbbb.......a.B.B.B.C.C.C."
        .chars()
        .enumerate()
    {
        let button = match key {
            'b' | 'B' => Machine::BOUTON_B,
            'a' => Machine::BOUTON_A,
            'C' => Machine::BOUTON_C,
            _ => 0,
        };
        if button != 0 {
            m.appuyer(button);
        }
        let mut held = button != 0;
        let mut cycles = 0u64;
        while cycles < 96_000 * 650 {
            if held && cycles >= 96_000 * 80 {
                m.relacher(button);
                held = false;
            }
            if n >= 29 && m.cpu.regs.pc == 0x10011b8c {
                m.bus.sram.data[0x129e..0x12a0].copy_from_slice(&23u16.to_le_bytes());
                checks += 1;
            }
            match m.step() {
                StepResult::Ok(c) => cycles += c as u64,
                StepResult::Undefined(_) | StepResult::Halt => panic!("stop in download test"),
                _ => cycles += 1,
            }
        }
        let scene = word(&m.bus.sram.data, 0x136c) & 0xffff;
        if n >= 29 {
            println!("{n} {key} scene={scene:x} checks={checks}");
        }
        if n == 31 && stock {
            assert!(checks > 0);
            assert_eq!(scene, 0x1b);
            return;
        }
        match n {
            29 | 42 => assert_eq!(scene, 0x1d),
            31 | 33 | 37 | 39 => assert_eq!(scene, 0x77),
            35 => assert_eq!(scene, 0x7b),
            _ => continue,
        }
        if n == 31 || n == 33 {
            let obj = (word(&m.bus.sram.data, 0x13930) - 0x18000000) as usize;
            let (count, allowed) = if n == 31 { (7, 3) } else { (2, 0) };
            for i in 0..count {
                assert_eq!(
                    m.bus.sram.data[obj + 0x38 + i * 12] & 1,
                    u8::from(i != allowed)
                );
            }
        }
    }
    assert!(checks >= 5);
}

// Boot the adult Neon fixture and stop pressing B on arrival at Planet.
// Observe actual stock counters and transitions, without injecting a call.
fn check_planet_idle(m: &mut Machine, base: usize) {
    let mut planet = false;
    let mut dimmed = false;
    let mut sleep_requested = false;
    for n in 0..7900 {
        if (1200..3500).contains(&n) && !planet && n % 130 == 30 {
            m.appuyer(Machine::BOUTON_B);
        }
        if n % 130 == 60 || planet { m.relacher(Machine::BOUTON_B); }
        assert!(!matches!(m.run_frame(), StepResult::Undefined(_) | StepResult::Halt));
        assert!(m.last_stop.is_none());
        let ram = &m.bus.sram.data;
        let scene = word(ram, base) as u16;
        if scene == 0x1d {
            planet = true;
            let count = word(ram, base + 10) as u16;
            if !dimmed && m.periph.display.idle_mode {
                assert!(count >= word(ram, base + 16) as u16);
                println!("Planet entered panel idle at {count}");
                dimmed = true;
            }
            if !sleep_requested && ram[base + 6] & 64 != 0 {
                assert!(dimmed && count >= word(ram, base + 14) as u16);
                println!("Planet requested sleep at {count}");
                sleep_requested = true;
            }
        } else if scene == 0x75 && sleep_requested {
            println!("Planet reached sleep scene after inactivity");
            return;
        }
    }
    panic!("incomplete idle sequence, planet={planet} dimmed={dimmed} requested={sleep_requested}");
}

fn main() {
    let mut args = env::args().skip(1);
    let image = args.next().unwrap();
    let b = fs::read(&image).unwrap();
    let p = (0x11000..0x110000)
        .step_by(4)
        .find(|&i| &b[i..i + 4] == b"PECO")
        .unwrap();
    let va = 0x10000000 + p as u32 - 0x11000;
    let field = |o: usize| word(&b, p + o);
    let mut next = || va + args.next().unwrap().parse::<u32>().unwrap();
    let (spi, dma, load, save, init, tick) = (next(), next(), next(), next(), next(), next());
    let (timeouts, idle, adc) = (next(), next(), next());
    let (controls, map, p8_update, totp_update) = (next(), next(), next(), next());
    let care_tick = next();
    let (bl_set, settings_draw, dial_tick) = (next(), next(), next());
    let (app_launch, app_sync, settings_update) = (next(), next(), next());
    let mut m = Machine::new();
    m.instructions_per_frame = 400000;
    let key = fs::read_to_string(env::var("CAPY_KEY").unwrap()).unwrap();
    m.device_key = Some(u32::from_str_radix(key.trim().trim_start_matches("0x"), 16).unwrap());
    let baseline = env::var("BASELINE").ok();
    m.load_firmware_file(Path::new(baseline.as_ref().unwrap_or(&image)))
        .unwrap();
    if env::var_os("CHECK_PLANET_IDLE").is_some() {
        assert!(baseline.is_none(), "Use a patched Neon image with the default ECO settings");
        check_planet_idle(&mut m, (field(0x18) - 0x18000000) as usize);
        return;
    }
    if env::var_os("CHECK_DOWNLOAD").is_some() {
        check_download(&mut m, baseline.is_some());
        return;
    }
    m.bus.mmio_trace.enabled = true;
    for f in 0..216 {
        if f == 120 {
            m.appuyer(Machine::BOUTON_B);
        }
        if f == 126 {
            m.relacher(Machine::BOUTON_B);
        }
        assert!(!matches!(m.run_frame(), StepResult::Undefined(_)));
        assert!(m.last_stop.is_none());
    }
    let off = |a: u32| (a - 0x18000000) as usize;
    let fb = word(&m.bus.sram.data, off(field(0x38)));
    assert_eq!(fb, 0x18013aaa);
    let t = &m.bus.mmio_trace;
    println!(
        "boot fb={fb:x} MMIO all={} unknown={} off-map={}",
        t.all.len(),
        t.unknown.len(),
        t.off_map.len()
    );
    for (a, s) in &t.unknown {
        println!(
            "unknown {a:08x} {} {} {:08x}",
            s.reads, s.writes, s.first_pc
        );
    }
    for (a, s) in &t.off_map {
        println!("offmap {a:08x} {} {} {:08x}", s.reads, s.writes, s.first_pc);
    }
    if baseline.is_some() {
        return;
    }
    let none = (0, 0, 0);
    let cfg = off(field(0x10));
    let saved = word(&m.bus.sram.data, cfg);
    let sc = off(field(0x50));
    let base = off(field(0x18));
    let battery = off(field(0x28));
    if env::var_os("CHECK_APP_LIFECYCLE").is_some() {
        let obj = field(0x448) + 0x3f00;
        let obj_ptr = off(field(0x40));
        let owner = sc + 0xf4;
        let arena = sc + 0xa0;
        let put = |m: &mut Machine, a: usize, x: u32| {
            m.bus.sram.data[a..a + 4].copy_from_slice(&x.to_le_bytes());
        };
        let state = [0xbc0, 0xbc8, 0xbd8, 0xbf0, 0xbe0, 0xbe8, 0xbf8, 0xc00, 0xc08, 0xc10, 0xc18, 0xc20, 0xc28, 0xc30, 0xc38];
        let scene = word(&m.bus.sram.data, base);
        put(&mut m, obj_ptr, obj);
        m.bus.sram.data[off(obj)..off(obj) + 0x80].fill(0);
        put(&mut m, off(obj), 0xbd0);
        put(&mut m, owner, 0);
        call(&mut m, timeouts, [0;3], none);
        let original_timeout = word(&m.bus.sram.data, base + 14) as u16;
        let (result, visits) = call(&mut m, app_launch, [va, 3, obj], (field(0x330), 0, 1));
        assert_eq!((result, visits), (0, 1), "failed heap allocation must leave Programs open");
        assert_eq!(word(&m.bus.sram.data, off(obj)), 0xbd0);
        assert_eq!(word(&m.bus.sram.data, owner), 0);
        for id in (0..15).chain(std::iter::repeat(3usize).take(100)) {
            if id != 3 { println!("Testing lifecycle {id}"); }
            put(&mut m, base, scene);
            assert_eq!(call(&mut m, app_launch, [va, id as u32, obj], none).0, 1, "launch {id}");
            assert_eq!(word(&m.bus.sram.data, off(obj)), state[id]);
            let ptr = word(&m.bus.sram.data, arena);
            assert!(ptr >= 0x18000000 && ptr < 0x1801f000);
            assert!(!(field(0x448)..field(0x448) + 16384).contains(&ptr));
            m.bus.sram.data[base + 10..base + 12].copy_from_slice(&0x7fffu16.to_le_bytes());
            assert_eq!(call(&mut m, app_sync, [va, 0, 0], none).0, 1);
            assert_eq!(word(&m.bus.sram.data, base + 14) as u16, 0x7fff);
            assert!((word(&m.bus.sram.data, base + 10) as u16) < 0x7fffu16);
            // Simulate a forced transition while the settings object still
            // points to the old application. The new scene must survive.
            put(&mut m, base, scene ^ 1);
            assert_eq!(call(&mut m, app_sync, [va, 0, 0], none).0, 0);
            assert_eq!(word(&m.bus.sram.data, arena), 0, "release arena {id}");
            assert_eq!(word(&m.bus.sram.data, owner), 0);
            assert_eq!(word(&m.bus.sram.data, off(obj)), state[id]);
            assert_eq!(word(&m.bus.sram.data, base + 14) as u16, original_timeout);
        }
        put(&mut m, base, scene);
        assert_eq!(call(&mut m, app_launch, [va, 3, obj], none).0, 1);
        let ptr = word(&m.bus.sram.data, arena);
        let size = word(&m.bus.sram.data, arena + 4);
        put(&mut m, off(ptr + size), 0);
        call(&mut m, settings_update, [0;3], none);
        assert_eq!(word(&m.bus.sram.data, off(obj)), 0xbd0);
        assert_eq!(word(&m.bus.sram.data, owner), 0);
        println!("PASS allocation failure, 15 launches, 100 repeat lifecycles, idle clamp, forced exits and heap guard");
        return;
    }

    let delay = |o: usize| word(&b, p + o) & 0xffff;
    for dim in 0..6u32 {
        for sleep in 0..6u32 {
            for mode in 0..3u32 {
                for fps in 0..3u32 {
                    let value = (saved & !(63 << 15 | 15 << 23))
                        | (dim << 15)
                        | (sleep << 18)
                        | (mode << 23)
                        | (fps << 25);
                    m.bus.sram.data[cfg..cfg + 4].copy_from_slice(&value.to_le_bytes());
                    call(&mut m, timeouts, [0; 3], none);
                    let d = delay(0xe4 + 2 * dim as usize);
                    let s = delay(0xf0 + 2 * sleep as usize);
                    let disabled = dim == 5 || d >= s;
                    let t = if disabled { 32767 } else { d * 8 / (3 + fps) };
                    let dp = if disabled || mode == 2 {
                        s * 8 / (3 + fps)
                    } else {
                        t + s - d
                    };
                    assert_eq!(word(&m.bus.sram.data, base + 14), dp | (t << 16));
                }
            }
        }
    }
    m.bus.sram.data[cfg..cfg + 4].copy_from_slice(&(saved & !(63 << 21)).to_le_bytes());
    m.bus.sram.data[sc..sc + 2].fill(0);
    for n in 0..=32usize {
        if n > 0 {
            m.bus.sram.data[off(fb) + 1024 * n - 2] ^= 1;
        }
        m.bus.sram.data[off(field(0x34))] = 10;
        call(&mut m, dma, [0; 3], none);
        let lo = n.saturating_sub(1) * 4;
        assert_eq!(m.bus.sram.data[sc + 2], lo as u8);
        assert_eq!(
            m.bus.sram.data[sc + 3],
            if n == 0 { 127 } else { lo as u8 + 3 }
        );
    }
    println!("324 timeout configurations and 32 dirty strips OK");
    m.bus.sram.data[sc + 7..sc + 9].fill(0);
    m.bus.sram.data[base + 8] &= !2;
    m.bus.sram.data[battery + 4] = 0;
    m.bus.sram.data.copy_within(base..base + 2, sc + 0x98);
    m.bus.sram.data[sc + 0x9a..sc + 0x9c].fill(0);
    m.bus.sram.data[sc + 12] = 12;
    m.bus.sram.data[base + 6] &= !0x40;
    m.bus.sram.data[base + 0x10..base + 0x12].copy_from_slice(&1000u16.to_le_bytes());
    m.bus.sram.data[base + 0x0e..base + 0x10].copy_from_slice(&1200u16.to_le_bytes());
    let duty = off(call(&mut m, field(0x60), [2, 0, 0], none).0) + 32;
    m.bus.sram.data[off(field(0x1c))] = 25;
    call(&mut m, bl_set, [12, 0, 0], none);
    let bright = delay(0xb8 + 24);
    assert_eq!(word(&m.bus.sram.data, duty), bright);
    // Simulate advancing stock inactivity frames with continuous motion.
    // The same two-second grace must work at every active frame divisor.
    for div in 3..=5u16 {
        let cfg_value = (saved & !(63 << 21)) | (u32::from(div - 3) << 25);
        m.bus.sram.data[cfg..cfg + 4].copy_from_slice(&cfg_value.to_le_bytes());
        m.bus.sram.data[sc + 250..sc + 252].copy_from_slice(&1200u16.to_le_bytes());
        m.bus.sram.data[sc + 252..sc + 256].fill(0);
        m.bus.sram.data[base + 7] |= 16;
        let mut elapsed = 0;
        let mut held = 0;
        for n in 0..=160 / div {
            let frame = 1000 + n;
            m.bus.sram.data[sc + 12] = 12;
            m.bus.sram.data[base + 10..base + 12].copy_from_slice(&frame.to_le_bytes());
            call(&mut m, idle, [0; 3], none);
            assert_ne!(m.bus.sram.data[base + 7] & 16, 0);
            let dimmed = n == 160 / div || elapsed >= 160;
            assert_eq!(m.periph.display.idle_mode, dimmed, "div={div} frame={n} elapsed={elapsed}");
            assert_eq!(word(&m.bus.sram.data, base + 10) as u16, frame);
            let ticks = div;
            m.bus.sram.data[off(field(0x34))] = ticks as u8;
            call(&mut m, dma, [0; 3], none);
            let fps = word(&m.bus.sram.data, off(field(0x30)));
            // A real timer interrupt may fire during the ARM strip hash.
            let measured = word(&m.bus.sram.data, sc + 252) as u16;
            let dt = measured - elapsed;
            assert!((div..=div+1).contains(&dt), "div={div} delta={dt}");
            assert_eq!(fps, u32::from(80 / dt));
            elapsed = measured;
            held += 1;
            if dimmed { assert!(fps > 10); break; }
        }
        let due = word(&m.bus.sram.data, base + 14) as u16;
        assert!((158..=171).contains(&elapsed));
        let total = elapsed + (due - 1000 - held) * 8;
        assert!((1600..1608).contains(&total), "sleep drift {total}");
        let floor = u32::from(b[p + 0xfc]);
        assert_eq!(word(&m.bus.sram.data, duty), floor);
        call(&mut m, bl_set, [12, 0, 0], none);
        assert_eq!(word(&m.bus.sram.data, duty), floor);
        m.bus.sram.data[duty..duty + 4].copy_from_slice(&bright.to_le_bytes());
        call(&mut m, idle, [0; 3], none);
        assert_eq!(word(&m.bus.sram.data, duty), floor);
        m.bus.sram.data[base + 7] &= !16;
        call(&mut m, idle, [0; 3], none);
        assert_eq!(word(&m.bus.sram.data, duty), bright);
        assert_eq!(word(&m.bus.sram.data, base + 14) as u16, 1200);
        assert!(!m.periph.display.idle_mode);
    }
    for (count, pending) in [(1001u16, true), (1198, false)] {
        m.bus.sram.data[sc + 12] = 12;
        m.bus.sram.data[base + 10..base + 12].copy_from_slice(&count.to_le_bytes());
        m.bus.sram.data[base + 6] |= u8::from(pending) << 6;
        m.bus.sram.data[base + 7] |= 16;
        call(&mut m, idle, [0; 3], none);
        assert!(m.periph.display.idle_mode);
        m.bus.sram.data[base + 6] &= !0x40;
        m.bus.sram.data[base + 7] &= !16;
        call(&mut m, idle, [0; 3], none);
        assert!(!m.periph.display.idle_mode);
    }
    m.bus.sram.data[cfg..cfg + 4].copy_from_slice(&saved.to_le_bytes());
    call(&mut m, timeouts, [0; 3], none);
    println!("3 active rates, bounded motion grace, sleep timing, PWM cap and wake OK");
    if field(0x22c) & (1 << 3) != 0 && field(0x26c) != 0 {
        let sitter = off(field(0x234));
        let old_sitter = m.bus.sram.data[sitter];
        let old_flags = m.bus.sram.data[cfg - 3];
        let old_shift = m.bus.sram.data[cfg - 1];
        m.bus.sram.data[sitter] = 0;
        m.bus.sram.data[cfg - 3] = 0x4c; // Initialized, paid pass, auto-booking used.
        m.bus.sram.data[cfg - 1] = 0xca; // Initialized, four-hour shift, 100% alert.
        m.bus.sram.data[sc + 0x0b] = 1; // Active catch-up.
        let day = 1000u16;
        m.bus.sram.data[sc + 0x0e..sc + 0x10].copy_from_slice(&day.to_le_bytes());
        m.bus.sram.data[sc + 0x10..sc + 0x14].copy_from_slice(&u32::from(day).to_le_bytes());
        let midnight = (u32::from(day) + 1) * 86400;
        let stock_tick = (field(0x26c), 0, 1);
        for (timestamp, expected) in [(midnight - 1, 0x4c), (midnight, 0x48)] {
            assert_eq!(call(&mut m, care_tick, [timestamp, 1, 0], stock_tick).1, 1);
            assert_eq!(m.bus.sram.data[cfg - 3], expected);
        }
        m.bus.sram.data[cfg - 3] |= 4; // A new paid pass after midnight.
        assert_eq!(call(&mut m, care_tick, [midnight + 4 * 3600, 1, 0], stock_tick).1, 1);
        assert_eq!(m.bus.sram.data[cfg - 3], 0x44);
        m.bus.sram.data[sitter] = old_sitter;
        m.bus.sram.data[cfg - 3] = old_flags;
        m.bus.sram.data[cfg - 1] = old_shift;
        m.bus.sram.data[sc + 0x0b] = 0;
        println!("sitter pass resets at midnight and auto-booking resets at shifted midnight OK");
    }
    m.bus.sram.data[battery + 1] = 1;
    m.bus.sram.data[sc + 4..sc + 7].copy_from_slice(&[32, 0, 29]);
    m.bus.sram.data[sc + 13] = 0;
    call(&mut m, adc, [0; 3], none);
    assert_eq!(m.bus.sram.data[sc + 5], 1);
    assert_ne!(m.periph.adc_pile.commande & 0x8000, 0);
    call(&mut m, adc, [0; 3], none);
    assert_eq!(m.bus.sram.data[sc + 5], 2);
    m.bus.sram.data[battery + 1] = 0;
    call(&mut m, adc, [0; 3], none);
    assert_eq!(m.periph.adc_pile.commande & 0x8001, 0);
    assert_eq!(m.bus.sram.data[sc + 13], 1);
    m.bus.sram.data[battery + 1] = 1;
    call(&mut m, adc, [0; 3], none);
    assert_eq!(m.bus.sram.data[sc + 13], 0);
    assert_eq!(m.bus.sram.data[sc + 4], 1);
    println!("ADC arm, start, mid-conversion suspension and restart OK");
    let vm = field(0x448);
    assert_eq!(vm, 0x180013d0);
    let bank = field(0x444);
    let cart = bank + word(&b, (bank - 0x10000000 + 0x11000 + 8) as usize);
    let fence = off(vm) + 16384;
    let before = m.bus.sram.data[fence..fence + 32].to_vec();
    assert_eq!(call(&mut m, init, [vm, cart, fb], none).0, 1);
    let mut last = Vec::new();
    for buttons in [0, 2, 16, 0, 1] {
        call(&mut m, tick, [vm, fb, buttons], none);
        let frame = m.bus.sram.data[off(fb)..off(fb)+32768].to_vec();
        if buttons == 2 || buttons == 16 { assert!(frame != last, "Orbit input {buttons}"); }
        let colors: std::collections::HashSet<_> = frame.chunks_exact(2).collect();
        assert!(colors.len() >= 9, "Orbit has {} colors", colors.len());
        if let Some(dir) = env::var_os("CAPTURE_DIR") {
            fs::write(Path::new(&dir).join("orbit.rgb565"), &frame).unwrap();
        }
        last = frame;
        m.bus.sram.data[off(field(0x34))] = 10;
        call(&mut m, dma, [0; 3], none);
        for i in [0, 64*128+64, 64*128+66, 54*128+56] {
            assert_eq!(m.periph.display.vram[i], u16::from_le_bytes([last[i*2],last[i*2+1]]));
        }
    }
    let te = m.periph.port1.periodique.take();
    let flags = m.bus.sram.data[base+8];
    m.bus.sram.data[base+8] |= 2;
    m.bus.sram.data[sc]=0;
    call(&mut m,dma,[0;3],none);
    m.bus.sram.data[base+8] = flags;
    m.periph.port1.periodique = te;
    println!("Stalled TE returns OK");
    assert_eq!(before, m.bus.sram.data[fence..fence + 32]);
    println!("Orbit RGB565 and input OK");
    if env::var_os("CHECK_MAPS").is_some() {
        let shell = field(0x50) + 0xa0;
        let click = 1 << 8;
        let a = 1 << 9;
        let b_key = 1 << 11;
        call(&mut m, controls, [shell, cart, 0], none);
        assert_eq!(m.bus.sram.data[off(shell) + 7], 2);
        for (turn, held, mask) in [
            (1, 0, 1),
            (0, 0, 1),
            (0, 0, 0),
            (0, a | b_key, 48),
            (0, click, 4),
        ] {
            assert_eq!(call(&mut m, map, [shell, turn, held], none).0, mask);
        }
        let second = bank + word(&b, (bank - 0x10000000 + 0x11000 + 12) as usize);
        assert_eq!(call(&mut m, init, [vm, second, fb], none).0, 1);
        call(&mut m, controls, [shell, second, 0], none);
        for (index, (turn, held)) in [
            (u32::MAX, 0),
            (1, 0),
            (0, a),
            (0, a | b_key),
            (0, b_key),
            (0, click),
        ]
        .into_iter()
        .enumerate()
        {
            if index == 2 {
                for _ in 0..4 {
                    call(&mut m, map, [shell, 0, 0], none);
                }
            }
            let mask = call(&mut m, map, [shell, turn, held], none).0;
            assert_eq!(mask, 1 << index);
            call(&mut m, tick, [vm, fb, mask], none);
            m.bus.sram.data[off(field(0x34))] = 10;
            call(&mut m, dma, [0; 3], none);
            for n in 0..6 {
                let pixel = m.periph.display.vram[(36 + 32 * (n / 2)) * 128 + 28 + 58 * (n % 2)];
                assert_eq!(
                    pixel,
                    if n == index { 0x0726 } else { 0x83b3 },
                    "button {index}, light {n}"
                );
            }
        }
        println!("Two control maps, dial expiry, A+B, six panel lights OK");
    }
    let modal = sc + 0xa0;
    // Direct scene draws on the disposable machine with a synthetic settings
    // object and test accounts. Save the raw ARM framebuffer only on request.
    let draw = |m: &mut Machine, state: u32, label: &str| {
        let obj = vm + 16000;
        let ptr = off(field(0x40));
        let old = word(&m.bus.sram.data, ptr);
        m.bus.sram.data[ptr..ptr + 4].copy_from_slice(&obj.to_le_bytes());
        m.bus.sram.data[off(obj)..off(obj) + 4].copy_from_slice(&state.to_le_bytes());
        call(m, settings_draw, [0; 3], none);
        m.bus.sram.data[ptr..ptr + 4].copy_from_slice(&old.to_le_bytes());
        let frame = &m.bus.sram.data[off(fb)..off(fb) + 32768];
        assert!(frame.chunks_exact(2).any(|px| px != &frame[..2]));
        if let Some(dir) = env::var_os("CAPTURE_DIR") {
            fs::write(Path::new(&dir).join(format!("{label}.rgb565")), frame).unwrap();
        }
    };
    let dial = off(field(0x24)) - 1;
    // Neon stock encoder accumulator. Execute up to its epilogue, preserving
    // the interrupted registers. Only drive GPIO edges, never write a position.
    let turn = |m: &mut Machine, forward: bool| {
        assert_eq!(field(0x24), 0x1800e6d9);
        assert_eq!(&b[0x17910..0x17914], &[0x4e,0xf2,0xdc,0x60]);
        let high = m.bus.sram.data[dial+1] == 3;
        for pin in if forward { [0x20,0x21] } else { [0x21,0x20] } {
            if high { m.appuyer(pin); } else { m.relacher(pin); }
            call(m, dial_tick, [0;3], none);
        }
        let saved = m.cpu.regs.clone();
        m.cpu.regs.pc = 0x10006910;
        m.cpu.regs.itstate = 0;
        for _ in 0..120 {
            if m.cpu.regs.pc == 0x100069ba { break; }
            assert!(!matches!(m.step(),StepResult::Undefined(_) | StepResult::Halt));
        }
        assert_eq!(m.cpu.regs.pc, 0x100069ba);
        m.cpu.regs = saved;
    };
    let buttons_released = (field(0x6c), 0, 3);
    if word(&b, (bank - 0x10000000 + 0x11000 + 4) as usize) >> 16 >= 6 {
        m.bus.sram.data[modal..modal + 28].fill(0);
        m.bus.sram.data[modal + 8] = 22;
        for (detent, selected, first_row) in [(3u8, 5, 2), (5, 5, 2), (4, 4, 2), (3, 3, 2), (2, 2, 2), (1, 1, 1), (0, 0, 0), (23, 0, 0), (0, 1, 0), (23, 0, 0)] {
            m.bus.sram.data[dial] = detent;
            call(&mut m, p8_update, [va, 0, 0], buttons_released);
            assert_eq!(m.bus.sram.data[modal + 5], selected);
            assert_eq!(m.bus.sram.data[modal + 12], first_row);
            if detent == 5 || detent == 0 {
                draw(&mut m, 0xbc8, if detent == 5 { "scrolled" } else { "launcher" });
            }
        }
        m.relacher(0x20);
        m.relacher(0x21);
        call(&mut m, dial_tick, [0;3], none);
        m.bus.sram.data[modal+8] = m.bus.sram.data[dial];
        for selected in [1,2,3,4,5,4,3,2,1,0] {
            let forward = selected > m.bus.sram.data[modal+5];
            turn(&mut m, forward);
            call(&mut m, p8_update, [va,0,0],buttons_released);
            assert_eq!(m.bus.sram.data[modal+5],selected,"encoder launcher");
        }
        println!("PICO encoder edges through stock accumulator OK");
        println!("six-cart launcher, dial counter rollover, selection clamp and stable viewport OK");
    }
    // A single cart skips the launcher test. Mirror the shell's entry
    // initialization here so pause controls never depend on a prior test.
    m.bus.sram.data[modal..modal + 28].fill(0);
    m.relacher(0x20);
    m.relacher(0x21);
    call(&mut m, dial_tick, [0;3], none);
    m.bus.sram.data[modal+8] = m.bus.sram.data[dial];
    // Sample released buttons before the first falling edge.
    call(&mut m, p8_update, [va,0,0], buttons_released);
    m.bus.sram.data[modal + 4] = 2;
    m.bus.sram.data[modal + 6] = 1;
    draw(&mut m, 0xbc8, "pause");
    for row in 2..=5 {
        turn(&mut m,true);
        m.appuyer(Machine::BOUTON_MOLETTE);
        call(&mut m,p8_update,[va,0,0],buttons_released);
        assert_eq!(m.bus.sram.data[modal+6],row);
        assert_eq!(m.bus.sram.data[modal+23+row as usize],1);
        m.relacher(Machine::BOUTON_MOLETTE);
        call(&mut m,p8_update,[va,0,0],buttons_released);
        if row==2 { draw(&mut m,0xbc8,"fps"); }
    }
    println!("FPS, skip, reverse and short dial toggles OK");
    assert_eq!(call(&mut m, init, [vm,cart,fb],none).0,1);
    m.bus.sram.data[modal..modal+4].copy_from_slice(&vm.to_le_bytes());
    m.bus.sram.data[modal+4]=1;
    m.bus.sram.data[off(field(0x30))..off(field(0x30))+4].copy_from_slice(&26u32.to_le_bytes());
    draw(&mut m,0xbc8,"game-fps");
    assert_eq!(m.bus.sram.data[modal+4],1);
    m.bus.sram.data[off(vm)..off(vm)+32].fill(0);
    draw(&mut m,0xbc8,"stopped");
    assert_eq!(m.bus.sram.data[modal+4],3);
    println!("Running cart and displaced VM guard OK");
    let flash = m.bus.flash.data.clone();
    let v = [va, vm, 0];
    assert_eq!(call(&mut m, load, v, none).0, 1, "blank");
    assert_eq!(m.bus.sram.data[off(vm) + 7], 0);
    assert_eq!(call(&mut m, load, v, (field(0x438), 1, 1)), (0, 1));
    assert_eq!(call(&mut m, load, v, none).0, 1);
    assert_eq!(call(&mut m, save, v, (field(0x43c), 1, 1)), (0, 1));
    assert!(flash == m.bus.flash.data);
    assert_eq!(call(&mut m, save, v, (field(0x440), 1, 1)), (0, 1));
    assert_eq!(call(&mut m, save, v, (field(0x438), 0, 1)), (0, 1));
    assert_eq!(call(&mut m, save, v, none).0, 1, "save");
    assert_eq!(call(&mut m, load, v, none).0, 1, "reload");

    // Synthetic account metadata, with opaque bytes in the non-label fields.
    let vault = off(vm);
    m.bus.sram.data[vault + 7] = 2;
    m.bus.sram.data[vault + 12..vault + 17].copy_from_slice(b"TEST\0");
    m.bus.sram.data[vault + 24..vault + 44].fill(0x15);
    m.bus.sram.data[vault + 44] = 20;
    m.bus.sram.data[vault + 48..vault + 53].copy_from_slice(b"NEXT\0");
    m.bus.sram.data[vault + 80] = 20;
    let other_fields = m.bus.sram.data[vault + 24..vault + 84].to_vec();
    assert_eq!(call(&mut m, save, v, none).0, 1);
    m.bus.sram.data[modal..modal + 76].fill(0);
    m.bus.sram.data[modal..modal + 4].copy_from_slice(&vm.to_le_bytes());
    m.bus.sram.data[modal + 4] = 1;
    draw(&mut m, 0xbc0, "vault");
    m.bus.sram.data[modal + 4] = 2; // Vault settings
    m.bus.sram.data[modal + 17] = 5; // Rename current
    m.bus.sram.data[modal + 21] = m.bus.sram.data[dial];
    call(&mut m, totp_update, [va, 0, 0], buttons_released);
    draw(&mut m, 0xbc0, "accounts");
    for selected in [4,3,2,1,0,1,2,3,4,5] {
        let forward = selected > m.bus.sram.data[modal+17];
        turn(&mut m,forward);
        call(&mut m,totp_update,[va,0,0],buttons_released);
        assert_eq!(m.bus.sram.data[modal+17],selected,"encoder vault");
    }
    println!("2FA encoder edges through stock accumulator OK");
    m.appuyer(Machine::BOUTON_MOLETTE);
    call(&mut m, totp_update, [va, 0, 0], buttons_released);
    assert_eq!(m.bus.sram.data[modal + 4], 7);
    draw(&mut m, 0xbc0, "rename");
    assert_eq!(&m.bus.sram.data[modal + 30..modal + 35], b"TEST\0");
    m.relacher(Machine::BOUTON_MOLETTE);
    m.bus.sram.data[dial] = (m.bus.sram.data[dial] + 1) % 24;
    call(&mut m, totp_update, [va, 0, 0], buttons_released);
    assert_eq!(m.bus.sram.data[modal + 22], b'U' - b'A');

    let before_rename = m.bus.flash.data[0xd20000..0xd21000].to_vec();
    m.bus.sram.data[modal + 30..modal + 35].copy_from_slice(b"    \0");
    m.appuyer(Machine::BOUTON_MOLETTE);
    call(&mut m, totp_update, [va, 0, 0], buttons_released);
    m.relacher(Machine::BOUTON_MOLETTE);
    assert_eq!(m.bus.sram.data[modal + 4], 7);
    draw(&mut m, 0xbc0, "blank-name");
    assert!(m.bus.sram.data[modal + 18] > 0);
    assert_eq!(m.bus.flash.data[0xd20000..0xd21000], before_rename);
    call(&mut m, totp_update, [va, 0, 0], buttons_released);

    m.bus.sram.data[modal + 23] = 6;
    m.bus.sram.data[modal + 30..modal + 37].copy_from_slice(b" UEST \0");
    m.appuyer(Machine::BOUTON_MOLETTE);
    call(&mut m, totp_update, [va, 0, 0], buttons_released);
    m.relacher(Machine::BOUTON_MOLETTE);
    assert_eq!(m.bus.sram.data[modal + 4], 1);
    assert_eq!(call(&mut m, load, v, none).0, 1);
    assert_eq!(&m.bus.sram.data[vault + 12..vault + 24], b"UEST\0\0\0\0\0\0\0\0");
    assert_eq!(&m.bus.sram.data[vault + 24..vault + 84], other_fields);
    println!("vault rename with dial and click, blank rejection, trimming, reload and unchanged account data OK");

    m.bus.flash.data[0xd2000c] ^= 1;
    assert_eq!(call(&mut m, load, v, none).0, 0, "damaged CRC");
    assert!(
        flash[..0xd20000] == m.bus.flash.data[..0xd20000]
            && flash[0xd21000..] == m.bus.flash.data[0xd21000..]
    );
    println!("vault blank/read/erase/write/readback/reload/CRC and sector containment OK");
    for phase in 0..3 {
        assert_eq!(
            call(&mut m, spi, [0x39, 0, 0], (field(0x9c), phase, usize::MAX)),
            (0, 65536 + phase as usize)
        );
        assert_eq!(call(&mut m, spi, [0x38, 0, 0], none).0, 1);
        assert!(!m.periph.display.idle_mode);
    }
    println!("SPI timeout and recovery OK");
    m.bus.sram.data[off(field(0x50))..][..2].fill(0);
    m.bus.sram.data[off(field(0x34))] = 10;
    assert_eq!(
        call(&mut m, dma, [0; 3], (field(0x88), 1, 100000)).1,
        100000
    );
    println!("DMA waited for 100000 polls and completed after release");
}
