//! The smallest HTTP server that serves one local app: one request per connection, a token on
//! every request, JSON in and out.

use crate::outbox::Outbox;
use crate::session::Session;
use serde_json::{Value, json};
use std::path::Path;
use std::sync::Arc;
use std::time::Duration;
use tokio::io::{AsyncReadExt, AsyncWriteExt};
use tokio::net::{TcpListener, TcpStream};

const MAX_HEAD: usize = 16 * 1024;
const MAX_BODY: usize = 4 * 1024 * 1024;

pub async fn serve(dir: &Path, session: Arc<Session>, outbox: Arc<Outbox>) -> anyhow::Result<()> {
    let listener = TcpListener::bind(("127.0.0.1", 0)).await?;
    let token = token()?;
    // Written beside its final place, so the app never reads half of it.
    let draft = dir.join("bridge.new");
    let body = json!({"port": listener.local_addr()?.port(), "token": token}).to_string();
    std::fs::write(&draft, "")?;
    crate::private(&draft)?;
    std::fs::write(&draft, body)?;
    std::fs::rename(&draft, dir.join("bridge.json"))?;
    let token = Arc::new(token);
    loop {
        let (stream, _) = listener.accept().await?;
        let (session, outbox, token) = (session.clone(), outbox.clone(), token.clone());
        tokio::spawn(async move {
            let _ = answer(stream, session, outbox, &token).await;
        });
    }
}

fn token() -> anyhow::Result<String> {
    use std::io::Read;
    let mut bytes = [0u8; 32];
    std::fs::File::open("/dev/urandom")?.read_exact(&mut bytes)?;
    Ok(bytes.iter().map(|byte| format!("{byte:02x}")).collect())
}

async fn answer(mut stream: TcpStream, session: Arc<Session>, outbox: Arc<Outbox>, token: &str) -> anyhow::Result<()> {
    let mut data = Vec::new();
    let head = loop {
        if let Some(end) = data.windows(4).position(|window| window == b"\r\n\r\n") {
            break end;
        }
        let mut chunk = [0u8; 4096];
        let read = tokio::time::timeout(Duration::from_secs(10), stream.read(&mut chunk)).await??;
        if read == 0 || data.len() > MAX_HEAD {
            return Ok(());
        }
        data.extend_from_slice(&chunk[..read]);
    };
    let text = String::from_utf8_lossy(&data[..head]).into_owned();
    let mut lines = text.lines();
    let target = lines.next().unwrap_or("").split(' ').nth(1).unwrap_or("").to_owned();
    let header = |name: &str| {
        text.lines().skip(1).find_map(|line| {
            let (key, value) = line.split_once(':')?;
            key.eq_ignore_ascii_case(name).then(|| value.trim().to_owned())
        })
    };
    // A web page can reach a loopback port, but it cannot know the token.
    if !same(header("x-kestrel-token").unwrap_or_default().as_bytes(), token.as_bytes()) {
        return reply(&mut stream, 403, &json!({"error": "forbidden"}).to_string()).await;
    }
    let length: usize = header("content-length").and_then(|value| value.parse().ok()).unwrap_or(0);
    if length > MAX_BODY {
        return reply(&mut stream, 413, &json!({"error": "too large"}).to_string()).await;
    }
    let mut body = data.split_off(head + 4);
    while body.len() < length {
        let mut chunk = [0u8; 16 * 1024];
        let read = tokio::time::timeout(Duration::from_secs(10), stream.read(&mut chunk)).await??;
        if read == 0 {
            return Ok(());
        }
        body.extend_from_slice(&chunk[..read]);
    }
    let (path, query) = target.split_once('?').unwrap_or((&target, ""));
    if path == "/events" {
        let after = query.strip_prefix("after=").and_then(|value| value.parse().ok()).unwrap_or(0);
        let events = outbox.take(after, Duration::from_secs(20)).await;
        return reply(&mut stream, 200, &events).await;
    }
    let request: Value = serde_json::from_slice(&body).unwrap_or(Value::Null);
    match session.call(path.trim_start_matches('/'), &request).await {
        Ok(value) => reply(&mut stream, 200, &value.to_string()).await,
        Err(error) => reply(&mut stream, 422, &json!({"error": error.to_string()}).to_string()).await,
    }
}

/// Compares without stopping at the first difference.
fn same(a: &[u8], b: &[u8]) -> bool {
    a.len() == b.len() && a.iter().zip(b).fold(0, |sum, (x, y)| sum | (x ^ y)) == 0
}

async fn reply(stream: &mut TcpStream, status: u16, body: &str) -> anyhow::Result<()> {
    let head = format!(
        "HTTP/1.1 {status} {}\r\nContent-Type: application/json\r\nContent-Length: {}\r\nConnection: close\r\n\r\n",
        if status == 200 { "OK" } else { "Error" },
        body.len()
    );
    stream.write_all(head.as_bytes()).await?;
    stream.write_all(body.as_bytes()).await?;
    stream.shutdown().await?;
    Ok(())
}
