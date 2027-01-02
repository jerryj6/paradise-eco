#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::fs;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};

use paradise_core::uart::{
    list_serial_ports, DeviceInfo, ParadiseDevice,
    FlashMode, FlashOptions, FlashReport, PreflightPlan, SerialPortEntry, UartProgress,
};
use paradise_core::{inspect_rom, patch_rom, PatchOptions, PatchReport, RomInspection};
use serde::Serialize;
use tauri::{AppHandle, Manager, RunEvent, WindowEvent};

#[derive(Default)]
struct UartBusy(Arc<AtomicBool>);

#[derive(Default)]
struct UartSnapshot(Mutex<Option<Vec<u8>>>);

struct UartOperation(Arc<AtomicBool>);

impl UartBusy {
    fn start(&self) -> Result<UartOperation, String> {
        self.0
            .compare_exchange(false, true, Ordering::AcqRel, Ordering::Acquire)
            .map_err(|_| "A UART operation is already running.".to_string())?;
        Ok(UartOperation(self.0.clone()))
    }

    fn active(&self) -> bool {
        self.0.load(Ordering::Acquire)
    }
}

impl Drop for UartOperation {
    fn drop(&mut self) {
        self.0.store(false, Ordering::Release);
    }
}

#[derive(Serialize)]
struct PatchBytesResult {
    patched: Vec<u8>,
    report: PatchReport,
}

#[derive(Serialize)]
struct DumpResult {
    rom: Vec<u8>,
    device: DeviceInfo,
}

#[derive(Serialize)]
struct PreflightResult {
    plan: PreflightPlan,
    backup_bytes: Option<Vec<u8>>,
}

fn emit_uart_progress(app: &AppHandle, progress: &UartProgress) {
    if let Some(win) = app.get_webview_window("main") {
        if let Ok(json) = serde_json::to_string(progress) {
            let js = format!(
                "window.dispatchEvent(new CustomEvent('paradise-uart-progress', {{ detail: {json} }}));"
            );
            let _ = win.eval(&js);
        }
    }
}

#[tauri::command]
fn inspect_rom_bytes(rom: Vec<u8>) -> Result<RomInspection, String> {
    inspect_rom(&rom).map_err(|e| e.to_string())
}

#[tauri::command]
async fn patch_rom_bytes(rom: Vec<u8>, opts: PatchOptions) -> Result<PatchBytesResult, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let (patched, report) = patch_rom(&rom, &opts).map_err(|e| e.to_string())?;
        Ok(PatchBytesResult { patched, report })
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
async fn save_rom_dialog(default_name: String, bytes: Vec<u8>) -> Result<Option<String>, String> {
    tauri::async_runtime::spawn_blocking(move || {
        let Some(path) = rfd::FileDialog::new()
            .set_file_name(&default_name)
            .add_filter("Tamagotchi Paradise ROM", &["bin"])
            .save_file()
        else {
            return Ok(None);
        };
        save_new_file(&path, &bytes)?;
        Ok(Some(path.display().to_string()))
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
fn list_uart_ports() -> Result<Vec<SerialPortEntry>, String> {
    list_serial_ports().map_err(|e| e.to_string())
}

fn connect_studio(app: &AppHandle, port: &str, max_baud: u32, cancel: &AtomicBool) -> Result<ParadiseDevice, String> {
    let dev = ParadiseDevice::connect_with_limit(port, max_baud, cancel, |p| emit_uart_progress(app, &p))
        .map_err(|e| e.to_string())?;
    emit_uart_progress(app, &UartProgress {
        phase: "speed".into(), done: 0, total: 1, message: format!("{} baud", dev.info.baud_rate),
    });
    Ok(dev)
}

#[tauri::command]
async fn uart_dump_rom(app: AppHandle, port: String, max_baud: u32) -> Result<DumpResult, String> {
    let operation = app.state::<UartBusy>().start()?;
    tauri::async_runtime::spawn_blocking(move || {
        let _operation = operation;
        let cancel = AtomicBool::new(false);
        let mut dev = connect_studio(&app, &port, max_baud, &cancel)?;
        let rom = dev.dump(&cancel, |p| emit_uart_progress(&app, &p)).map_err(|e| e.to_string())?;
        Ok(DumpResult { rom, device: dev.info })
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
async fn uart_preflight_rom(
    app: AppHandle,
    port: String,
    max_baud: u32,
    rom: Vec<u8>,
    opts: FlashOptions,
) -> Result<PreflightResult, String> {
    let operation = app.state::<UartBusy>().start()?;
    tauri::async_runtime::spawn_blocking(move || {
        let _operation = operation;
        let cancel = AtomicBool::new(false);
        let mut dev = connect_studio(&app, &port, max_baud, &cancel)?;
        let (plan, backup_bytes) =
            dev.preflight_paradise(&rom, &opts, FlashMode::Studio, &cancel, |p| {
                emit_uart_progress(&app, &p)
            })
            .map_err(|e| e.to_string())?;
        *app.state::<UartSnapshot>().0.lock().map_err(|e| e.to_string())? = backup_bytes.clone();
        Ok(PreflightResult { plan, backup_bytes })
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
async fn uart_flash_rom(
    app: AppHandle,
    port: String,
    max_baud: u32,
    rom: Vec<u8>,
    opts: FlashOptions,
) -> Result<FlashReport, String> {
    let operation = app.state::<UartBusy>().start()?;
    tauri::async_runtime::spawn_blocking(move || {
        let _operation = operation;
        let cancel = AtomicBool::new(false);
        let mut dev = connect_studio(&app, &port, max_baud, &cancel)?;
        let snapshot = app.state::<UartSnapshot>().0.lock().map_err(|e| e.to_string())?.take();
        let snapshot = snapshot.as_deref().ok_or("Choose Check device before installing.")?;
        dev.flash_with_snapshot(&rom, opts, FlashMode::Studio, Some(snapshot), &cancel, |p| {
            emit_uart_progress(&app, &p)
        })
        .map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

fn main() {
    tauri::Builder::default()
        .manage(UartBusy::default())
        .manage(UartSnapshot::default())
        .on_window_event(|window, event| {
            if let WindowEvent::CloseRequested { api, .. } = event {
                if window.state::<UartBusy>().active() {
                    api.prevent_close();
                }
            }
        })
        .invoke_handler(tauri::generate_handler![
            inspect_rom_bytes,
            patch_rom_bytes,
            save_rom_dialog,
            list_uart_ports,
            uart_dump_rom,
            uart_preflight_rom,
            uart_flash_rom
        ])
        .build(tauri::generate_context!())
        .expect("error while building Paradise Eco desktop application")
        .run(|app, event| {
            if let RunEvent::ExitRequested { api, .. } = event {
                if app.state::<UartBusy>().active() {
                    api.prevent_exit();
                }
            }
        });
}

fn save_new_file(path: &std::path::Path, bytes: &[u8]) -> Result<(), String> {
    use std::io::Write;
    let mut output = fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(path)
        .map_err(|error| match error.kind() {
            std::io::ErrorKind::AlreadyExists => {
                "Choose a new name to keep the existing file.".to_string()
            }
            _ => error.to_string(),
        })?;
    output
        .write_all(bytes)
        .and_then(|_| output.sync_all())
        .map_err(|e| e.to_string())?;
    drop(output);
    if fs::read(path).map_err(|e| e.to_string())? != bytes {
        return Err("Saved file failed readback verification".into());
    }
    Ok(())
}

#[test]
fn existing_backup_survives_export_to_same_name() {
    let file = std::env::temp_dir().join(format!("paradise-save-{}.bin", std::process::id()));
    save_new_file(&file, b"existing backup").unwrap();
    assert!(save_new_file(&file, b"replacement").is_err());
    assert_eq!(fs::read(&file).unwrap(), b"existing backup");
    fs::remove_file(file).unwrap();
}
