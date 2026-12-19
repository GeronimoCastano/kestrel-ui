//! Events waiting for the app. WhatsApp delivers a message once, so each event is also kept in a
//! file until the app says it has stored the batch.

use serde_json::{Value, json};
use std::collections::VecDeque;
use std::io::{BufRead, BufReader, Write};
use std::path::PathBuf;
use std::sync::Mutex;
use std::time::Duration;
use tokio::sync::Notify;

/// One answer stays small enough for the app to take in between two frames.
const BATCH_EVENTS: usize = 120;
const BATCH_BYTES: usize = 200_000;

struct Queue {
    events: VecDeque<(u64, String)>,
    next: u64,
    file: std::fs::File,
}

pub struct Outbox {
    queue: Mutex<Queue>,
    path: PathBuf,
    ready: Notify,
}

impl Outbox {
    pub fn open(path: PathBuf) -> anyhow::Result<Self> {
        let mut events = VecDeque::new();
        let mut next = 1;
        let mut file = std::fs::OpenOptions::new()
            .create(true)
            .read(true)
            .append(true)
            .open(&path)?;
        crate::private(&path)?;
        // A crash can split even a single UTF-8 character. Decode each event
        // independently and keep the next append separate from a torn tail.
        let mut reader = BufReader::new(&file);
        let mut bytes = Vec::new();
        let mut needs_newline = false;
        while reader.read_until(b'\n', &mut bytes)? != 0 {
            needs_newline = !bytes.ends_with(b"\n");
            if let Ok(line) = std::str::from_utf8(&bytes) {
                let line = line.trim_end();
                if serde_json::from_str::<Value>(line).is_ok() {
                    events.push_back((next, line.to_owned()));
                    next += 1;
                }
            }
            bytes.clear();
        }
        if needs_newline {
            file.write_all(b"\n")?;
        }
        Ok(Self { queue: Mutex::new(Queue { events, next, file }), path, ready: Notify::new() })
    }

    /// Queues an event the app has to store.
    pub fn push(&self, event: Value) {
        self.add(event, true);
    }

    /// Queues an event that means nothing after a restart, such as "typing".
    pub fn pass(&self, event: Value) {
        self.add(event, false);
    }

    fn add(&self, event: Value, keep: bool) {
        let line = event.to_string();
        let mut queue = self.queue.lock().unwrap();
        if keep && writeln!(queue.file, "{line}").is_err() {
            eprintln!("could not save an event");
        }
        let id = queue.next;
        queue.next += 1;
        queue.events.push_back((id, line));
        drop(queue);
        self.ready.notify_waiters();
    }

    /// Drops what the app has stored, then waits up to `wait` for something newer.
    pub async fn take(&self, after: u64, wait: Duration) -> String {
        self.forget(after);
        let deadline = tokio::time::Instant::now() + wait;
        loop {
            let ready = self.ready.notified();
            tokio::pin!(ready);
            ready.as_mut().enable();
            if let Some(batch) = self.batch() {
                return batch;
            }
            if tokio::time::timeout_at(deadline, ready).await.is_err() {
                return json!({"next": 0, "events": []}).to_string();
            }
        }
    }

    fn batch(&self) -> Option<String> {
        let queue = self.queue.lock().unwrap();
        let mut body = String::new();
        let mut last = 0;
        for (id, line) in queue.events.iter().take(BATCH_EVENTS) {
            if last != 0 && body.len() + line.len() > BATCH_BYTES {
                break;
            }
            if last != 0 {
                body.push(',');
            }
            body.push_str(line);
            last = *id;
        }
        (last != 0).then(|| format!("{{\"next\":{last},\"events\":[{body}]}}"))
    }

    fn forget(&self, through: u64) {
        let mut queue = self.queue.lock().unwrap();
        while queue.events.front().is_some_and(|(id, _)| *id <= through) {
            queue.events.pop_front();
        }
        if queue.events.is_empty() && queue.file.metadata().is_ok_and(|file| file.len() > 0) {
            let _ = queue.file.set_len(0);
        }
    }

    /// Forgets everything, when the account is unlinked.
    pub fn clear(&self) {
        let mut queue = self.queue.lock().unwrap();
        queue.events.clear();
        let _ = queue.file.set_len(0);
        let _ = &self.path;
    }
}


#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn restart_after_interrupted_write() -> anyhow::Result<()> {
        let path = std::env::temp_dir().join(format!("chat-events-{}", std::process::id()));
        let mut file = std::fs::OpenOptions::new().create_new(true).write(true).open(&path)?;
        writeln!(file, "{}", json!({"message": "first"}))?;
        file.write_all(b"{\"message\":\"\xf0\x9f")?;
        drop(file);

        let queue = Outbox::open(path.clone())?;
        queue.pass(json!({"typing": true}));
        queue.push(json!({"message": "second"}));
        drop(queue);

        let queue = Outbox::open(path.clone())?;
        let batch: Value = serde_json::from_str(&queue.batch().unwrap())?;
        assert_eq!(batch["events"], json!([{"message":"first"}, {"message":"second"}]));
        queue.forget(2);
        drop(queue);
        assert!(Outbox::open(path.clone())?.batch().is_none());
        std::fs::remove_file(path)?;
        Ok(())
    }
}
