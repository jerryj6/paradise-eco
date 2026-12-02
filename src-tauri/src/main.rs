#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::fs;
use std::sync::atomic::AtomicBool;
use std::sync::Arc;

use paradise_core::uart::{
    dump_from_port, flash_to_port, list_serial_ports, DeviceInfo, FlashOptions, FlashReport,
    SerialPortEntry, UartProgress,
};
use paradise_core::{inspect_rom, patch_rom, PatchOptions, PatchReport, RomInspection};
use serde::Serialize;
use tauri::{AppHandle, Manager};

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
    tauri::async_runtime::spawn_blocking(move || {
        let cancel = Arc::new(AtomicBool::new(false));
        let (rom, device) = dump_from_port(&port, &cancel, |p| emit_uart_progress(&app, &p))
            .map_err(|e| e.to_string())?;
        Ok(DumpResult { rom, device })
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
    tauri::async_runtime::spawn_blocking(move || {
        let cancel = Arc::new(AtomicBool::new(false));
        flash_to_port(&port, &rom, opts, &cancel, |p| emit_uart_progress(&app, &p))
            .map_err(|e| e.to_string())
    })
    .await
    .map_err(|e| e.to_string())?
}

fn main() {
    tauri::Builder::default()
        .invoke_handler(tauri::generate_handler![
            inspect_rom_bytes,
            patch_rom_bytes,
            save_rom_dialog,
            list_uart_ports,
            uart_dump_rom,
            uart_flash_rom
        ])
        .run(tauri::generate_context!())
        .expect("error while running Paradise Eco desktop application");
}
