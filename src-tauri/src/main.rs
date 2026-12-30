#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::fs;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;

use paradise_core::uart::{
    dump_from_port, flash_to_port_in_mode, list_serial_ports, preflight_from_port, DeviceInfo,
    FlashMode, FlashOptions, FlashReport, PreflightPlan, SerialPortEntry, UartProgress,
};
use paradise_core::{inspect_rom, patch_rom, PatchOptions, PatchReport, RomInspection};
use serde::Serialize;
use tauri::{AppHandle, Manager, RunEvent, WindowEvent};

#[derive(Default)]
struct UartBusy(Arc<AtomicBool>);

struct UartOperation(Arc<AtomicBool>);

impl UartBusy {
    fn start(&self) -> Result<UartOperation, String> {
        self.0.compare_exchange(false, true, Ordering::AcqRel, Ordering::Acquire)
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
        fs::write(&path, &bytes).map_err(|e| e.to_string())?;
        if fs::read(&path).map_err(|e| e.to_string())? != bytes {
            return Err("Saved file failed readback verification".into());
        }
        Ok(Some(path.display().to_string()))
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
fn list_uart_ports() -> Result<Vec<SerialPortEntry>, String> {
    list_serial_ports().map_err(|e| e.to_string())
}

#[tauri::command]
async fn uart_dump_rom(app: AppHandle, port: String) -> Result<DumpResult, String> {
    let operation = app.state::<UartBusy>().start()?;
    tauri::async_runtime::spawn_blocking(move || {
        let _operation = operation;
        let cancel = AtomicBool::new(false);
        let (rom, device) = dump_from_port(&port, &cancel, |p| emit_uart_progress(&app, &p))
            .map_err(|e| e.to_string())?;
        Ok(DumpResult { rom, device })
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
async fn uart_preflight_rom(
    app: AppHandle,
    port: String,
    rom: Vec<u8>,
    opts: FlashOptions,
) -> Result<PreflightResult, String> {
    let operation = app.state::<UartBusy>().start()?;
    tauri::async_runtime::spawn_blocking(move || {
        let _operation = operation;
        let cancel = AtomicBool::new(false);
        let (plan, backup_bytes) = preflight_from_port(
            &port,
            &rom,
            &opts,
            FlashMode::Studio,
            &cancel,
            |p| emit_uart_progress(&app, &p),
        )
        .map_err(|e| e.to_string())?;
        Ok(PreflightResult { plan, backup_bytes })
    })
    .await
    .map_err(|e| e.to_string())?
}

#[tauri::command]
async fn uart_flash_rom(
    app: AppHandle,
    port: String,
    rom: Vec<u8>,
    opts: FlashOptions,
) -> Result<FlashReport, String> {
    let operation = app.state::<UartBusy>().start()?;
    tauri::async_runtime::spawn_blocking(move || {
        let _operation = operation;
        let cancel = AtomicBool::new(false);
        flash_to_port_in_mode(&port, &rom, opts, FlashMode::Studio, &cancel, |p| emit_uart_progress(&app, &p))
            .map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

fn main() {
    tauri::Builder::default()
        .manage(UartBusy::default())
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
