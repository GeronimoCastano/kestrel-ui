#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

use std::fs;

#[tauri::command]
fn ready() {
    if let Ok(path) = std::env::var("TEMPO_READY_FILE") {
        let _ = fs::write(path, "ready\n");
    }
}

fn main() {
    tauri::Builder::default()
        .invoke_handler(tauri::generate_handler![ready])
        .run(tauri::generate_context!())
        .expect("error while running tauri application");
}
