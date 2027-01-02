use capybara::emulator::{Machine, StepResult};
use std::{env, fs, path::Path};
fn main() {
    let args: Vec<_> = env::args().collect();
    let mut m = Machine::new();
    let key = fs::read_to_string(env::var("CAPY_KEY").unwrap()).unwrap();
    m.device_key = Some(u32::from_str_radix(key.trim().trim_start_matches("0x"), 16).unwrap());
    m.instructions_per_frame = 400000;
    m.load_firmware_file(Path::new(&args[1])).unwrap();
    let mut saw_programs = false;
    let mut visible = 0;
    let mut start = 0;
    let mut enter = 0;
    for n in 0..7200 {
        if start == 0 && n >= 900 && n % 100 == 0 {
            m.appuyer(11)
        }
        if start == 0 && n >= 900 && n % 100 == 12 {
            m.relacher(11)
        }
        // Seed only the initial condition. All transitions thereafter use GPIO.
        if n >= 900 && start == 0 {
            m.bus.sram.data[0x3b4] = 1
        }
        if start > 0 && n == start + 240 {
            m.appuyer(8)
        }
        if start > 0 && n == start + 550 {
            m.relacher(8)
        }
        if enter > 0 {
            for (i, pin) in [9, 9, 9, 9, 11, 9, 9, 9, 11, 10, 10, 10].iter().enumerate() {
                let t = enter + 180 + i * 110;
                if n == t {
                    m.appuyer(*pin)
                }
                if n == t + 14 {
                    m.relacher(*pin)
                }
            }
        }
        assert!(!matches!(
            m.run_frame(),
            StepResult::Undefined(_) | StepResult::Halt
        ));
        assert!(m.last_stop.is_none());
        let r = &m.bus.sram.data;
        let scene = u16::from_le_bytes(r[0x136c..0x136e].try_into().unwrap());
        if scene == 0x44 && start == 0 {
            start = n
        }
        if scene == 0x3a && enter == 0 {
            enter = n
        }
        if start > 0 {
            assert_ne!(scene, 0x2a, "entered Lab");
            assert_eq!(r[0x3b4], 1, "sitter stopped");
        }
        if scene == 0x3a {
            let o = u32::from_le_bytes(r[0x138bc..0x138c0].try_into().unwrap()) as usize & 0x1ffff;
            let state = u16::from_le_bytes(r[o..o + 2].try_into().unwrap());
            if state == 0xbd0 {
                saw_programs = true;
            }
            if state == 0xbf0
                && n % 20 == 0
                && m.periph.display.vram[..16384]
                    .iter()
                    .filter(|&&x| x != 0)
                    .count()
                    > 100
            {
                visible += 1;
            }
        }
        if enter > 0 && n > enter + 1750 {
            assert_eq!(scene, 0x44);
            assert!(
                saw_programs && visible >= 2,
                "ParaFocus did not stay visible"
            );
            println!(
                "PASS sitter > Settings > Programs > ParaFocus > Programs > Settings > sitter"
            );
            return;
        }
    }
    panic!("sitter shortcut timed out");
}
