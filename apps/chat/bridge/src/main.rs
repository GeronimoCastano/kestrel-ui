//! Kestrel Chat's helper. It links the app to a WhatsApp account as a companion device and
//! hands everything that happens to the app over a loopback HTTP port.
//!
//! The app starts it with one argument, its private data folder. The helper writes
//! `bridge.json` there (readable by the user only) with the port it got and a random token;
//! every request must carry that token. Nothing connects to WhatsApp until a device is linked,
//! and linking starts only when the app asks for it.
//!
//! Unofficial: not affiliated with, endorsed by or supported by WhatsApp or Meta.

mod content;
mod outbox;
mod server;
mod session;

use std::path::PathBuf;
use std::sync::Arc;
use std::time::Duration;

fn main() -> anyhow::Result<()> {
    let dir = std::env::args().nth(1).map(PathBuf::from);
    let Some(dir) = dir else {
        eprintln!("usage: kestrel-chat-bridge DATA_FOLDER");
        std::process::exit(2);
    };
    std::fs::create_dir_all(dir.join("media"))?;
    private(&dir)?;

    // One helper per account: two connections with the same keys would log the device out.
    let lock = std::fs::File::create(dir.join("bridge.lock"))?;
    if lock.try_lock().is_err() {
        eprintln!("another Kestrel Chat is using this account");
        std::process::exit(3);
    }

    tokio::runtime::Builder::new_multi_thread().worker_threads(2).enable_all().build()?.block_on(async {
        let outbox = Arc::new(outbox::Outbox::open(dir.join("events.jsonl"))?);
        let session = Arc::new(session::Session::new(dir.clone(), outbox.clone()));
        session.resume().await;
        tokio::select! {
            result = server::serve(&dir, session.clone(), outbox) => result?,
            _ = parent_gone() => {}
        }
        session.stop().await;
        let _ = std::fs::remove_file(dir.join("bridge.json"));
        Ok(())
    })
}

/// The helper has no life of its own: it ends when the app that started it does.
async fn parent_gone() {
    let parent = std::os::unix::process::parent_id();
    while std::os::unix::process::parent_id() == parent {
        tokio::time::sleep(Duration::from_secs(1)).await;
    }
}

/// Keeps a folder or file readable by its owner alone.
pub fn private(path: &std::path::Path) -> std::io::Result<()> {
    use std::os::unix::fs::PermissionsExt;
    let mode = if path.is_dir() { 0o700 } else { 0o600 };
    std::fs::set_permissions(path, std::fs::Permissions::from_mode(mode))
}
