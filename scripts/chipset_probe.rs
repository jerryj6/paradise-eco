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
    panic!("timeout in {addr:x}");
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
    let mut m = Machine::new();
    m.instructions_per_frame = 400000;
    let key = fs::read_to_string(env::var("CAPY_KEY").unwrap()).unwrap();
    m.device_key = Some(u32::from_str_radix(key.trim().trim_start_matches("0x"), 16).unwrap());
    let baseline = env::var("BASELINE").ok();
    m.load_firmware_file(Path::new(baseline.as_ref().unwrap_or(&image)))
        .unwrap();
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
    m.bus.sram.data[cfg..cfg + 4].copy_from_slice(&(saved & !(3 << 23)).to_le_bytes());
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
    for (idle_count, sleep_due, expect_dim) in [
        (1000u16, false, false),
        (1019, false, false),
        (1020, false, true),
        (1001, true, true),
        (1198, false, true),
    ] {
        call(&mut m, spi, [0x38, 0, 0], none);
        m.bus.sram.data[sc + 7..sc + 9].fill(0);
        m.bus.sram.data[base + 0x0a..base + 0x0c].copy_from_slice(&idle_count.to_le_bytes());
        m.bus.sram.data[base + 6] = (m.bus.sram.data[base + 6] & !0x40) | (u8::from(sleep_due) << 6);
        m.bus.sram.data[base + 7] |= 16;
        call(&mut m, idle, [0; 3], none);
        assert_ne!(m.bus.sram.data[base + 7] & 16, 0, "motion must preserve idle pacing");
        assert_eq!(m.bus.sram.data[sc + 7] != 0, expect_dim);
        assert_eq!(m.periph.display.idle_mode, expect_dim);
        assert_eq!(m.bus.sram.data[base + 0x0a..base + 0x0c], idle_count.to_le_bytes());
        m.bus.sram.data[sc + 7] = 0;
    }
    m.bus.sram.data[base + 6] &= !0x40;
    m.bus.sram.data[sc + 12] = 0;
    for on in [1, 0, 1, 0] {
        m.bus.sram.data[base + 7] = (m.bus.sram.data[base + 7] & !16) | (on << 4);
        call(&mut m, idle, [0; 3], none);
        assert_eq!(m.bus.sram.data[sc + 8], on);
        assert_eq!(m.periph.display.idle_mode, on != 0);
    }
    println!("two-second motion grace, idle pacing, sleep priority and panel idle/wake cycles OK");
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
    for (buttons, x, y) in [
        (0, 20, 56),
        (2, 22, 56),
        (16, 22, 76),
        (0, 22, 76),
        (1, 20, 76),
    ] {
        call(&mut m, tick, [vm, fb, buttons], none);
        let pixel =
            |x: usize, y: usize| word(&m.bus.sram.data, off(fb) + 2 * (128 * y + x)) & 65535;
        assert_eq!(pixel(x, y), 0xff64);
        assert_eq!(pixel(x + 5, y), 0x83b3);
        assert_eq!(pixel(0, 0), 0x194a);
        m.bus.sram.data[off(field(0x34))] = 10;
        call(&mut m, dma, [0; 3], none);
        assert_eq!(m.periph.display.vram[y * 128 + x], 0xff64);
        assert_eq!(m.periph.display.vram[y * 128 + x + 5], 0x83b3);
        assert_eq!(m.periph.display.vram[0], 0x194a);
    }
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
    let dial = off(field(0x24)) + 3;
    let buttons_released = (field(0x6c), 0, 3);
    if word(&b, (bank - 0x10000000 + 0x11000 + 4) as usize) >> 16 >= 6 {
        m.bus.sram.data[modal..modal + 28].fill(0);
        m.bus.sram.data[modal + 8] = 254;
        for (detent, selected, first_row) in [(3u8, 5, 2), (5, 5, 2), (4, 4, 2), (3, 3, 2), (2, 2, 2), (1, 1, 1), (0, 0, 0), (255, 0, 0)] {
            m.bus.sram.data[dial] = detent;
            call(&mut m, p8_update, [va, 0, 0], buttons_released);
            assert_eq!(m.bus.sram.data[modal + 5], selected);
            assert_eq!(m.bus.sram.data[modal + 12], first_row);
        }
        println!("six-cart launcher, dial counter rollover, selection clamp and stable viewport OK");
    }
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
    m.bus.sram.data[modal + 4] = 2; // Vault settings
    m.bus.sram.data[modal + 17] = 5; // Rename current
    m.bus.sram.data[modal + 21] = m.bus.sram.data[dial];
    call(&mut m, totp_update, [va, 0, 0], buttons_released);
    m.appuyer(Machine::BOUTON_MOLETTE);
    call(&mut m, totp_update, [va, 0, 0], buttons_released);
    assert_eq!(m.bus.sram.data[modal + 4], 7);
    assert_eq!(&m.bus.sram.data[modal + 30..modal + 35], b"TEST\0");
    m.relacher(Machine::BOUTON_MOLETTE);
    m.bus.sram.data[dial] = m.bus.sram.data[dial].wrapping_add(1);
    call(&mut m, totp_update, [va, 0, 0], buttons_released);
    assert_eq!(m.bus.sram.data[modal + 22], b'U' - b'A');

    let before_rename = m.bus.flash.data[0xd20000..0xd21000].to_vec();
    m.bus.sram.data[modal + 30..modal + 35].copy_from_slice(b"    \0");
    m.appuyer(Machine::BOUTON_MOLETTE);
    call(&mut m, totp_update, [va, 0, 0], buttons_released);
    m.relacher(Machine::BOUTON_MOLETTE);
    assert_eq!(m.bus.sram.data[modal + 4], 7);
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
