#!/usr/bin/env python3
"""Local SQLite + RFC 6455 WebSocket backend for the chat clone.

Standard-library server only; no message leaves this machine. Each authenticated-by-address
client may append a small text message and receives the ordered broadcast with its database id.
Run: python3 tools/chat_backend.py --host 127.0.0.1 --port 8787 --db chat.sqlite3
"""
from __future__ import annotations
import argparse, base64, hashlib, hmac, json, os, signal, socket, socketserver, sqlite3, struct, threading, time, urllib.parse

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
MAX_REQUEST = 16384
MAX_PAYLOAD = 4096

class ProtocolError(Exception):
    pass

def exact(sock: socket.socket, size: int) -> bytes:
    data = bytearray()
    while len(data) < size:
        part = sock.recv(size - len(data))
        if not part:
            raise EOFError
        data += part
    return bytes(data)

def frame(opcode: int, payload: bytes = b"") -> bytes:
    head = bytes([0x80 | opcode])
    n = len(payload)
    if n < 126:
        head += bytes([n])
    elif n < 65536:
        head += bytes([126]) + struct.pack("!H", n)
    else:
        head += bytes([127]) + struct.pack("!Q", n)
    return head + payload

class Hub:
    def __init__(self, database: str, token: str = ""):
        self.token = token
        if database != ":memory:" and os.name != "nt":
            # Pre-create/restrict the main file before SQLite creates WAL sidecars so they inherit owner-only mode.
            descriptor = os.open(database, os.O_CREAT | os.O_RDWR, 0o600)
            os.close(descriptor)
            # Crash remnants can outlive the tight main mode; restrict any existing SQLite sidecars before reuse.
            for candidate in (database, database + "-wal", database + "-shm", database + "-journal"):
                try:
                    os.chmod(candidate, 0o600)
                except FileNotFoundError:
                    pass
        self.db = sqlite3.connect(database, check_same_thread=False)
        self.db.execute("PRAGMA secure_delete=ON")
        self.db.execute("PRAGMA journal_mode=WAL")
        self.db.execute("PRAGMA synchronous=NORMAL")
        self.db.execute("PRAGMA busy_timeout=5000")
        self.db.execute("CREATE TABLE IF NOT EXISTS messages (id INTEGER PRIMARY KEY AUTOINCREMENT, client TEXT NOT NULL, body TEXT NOT NULL, created_at REAL NOT NULL, client_key TEXT)")
        columns = {row[1] for row in self.db.execute("PRAGMA table_info(messages)")}
        if "client_key" not in columns:
            self.db.execute("ALTER TABLE messages ADD COLUMN client_key TEXT")
        self.db.execute("CREATE UNIQUE INDEX IF NOT EXISTS messages_client_key ON messages(client_key) WHERE client_key IS NOT NULL")
        self.db.commit()
        self.lock = threading.RLock()
        self.clients: set[Connection] = set()

    def add(self, client: "Connection") -> None:
        with self.lock:
            self.clients.add(client)

    def remove(self, client: "Connection") -> None:
        with self.lock:
            self.clients.discard(client)

    def append(self, client: str, body: str, client_key: str | None = None) -> tuple[dict, bool]:
        stamp = time.time()
        with self.lock:
            if client_key is not None:
                existing = self.db.execute("SELECT id, client, body, created_at FROM messages WHERE client_key=?", (client_key,)).fetchone()
                if existing is not None:
                    return {"type": "message", "id": existing[0], "client": existing[1], "body": existing[2], "created_at": existing[3]}, False
            cursor = self.db.execute("INSERT INTO messages(client, body, created_at, client_key) VALUES (?,?,?,?)", (client, body, stamp, client_key))
            self.db.commit()
            return {"type": "message", "id": int(cursor.lastrowid), "client": client, "body": body, "created_at": stamp}, True

    def history(self, after: int, limit: int) -> list[dict]:
        with self.lock:
            rows = self.db.execute("SELECT id, client, body, created_at FROM messages WHERE id>? ORDER BY id LIMIT ?", (after, limit)).fetchall()
        return [{"type": "message", "id": row[0], "client": row[1], "body": row[2], "created_at": row[3]} for row in rows]

    def broadcast(self, message: dict) -> None:
        with self.lock:
            clients = list(self.clients)
        encoded = json.dumps(message, ensure_ascii=False, separators=(",", ":"))
        for client in clients:
            try:
                client.send_text(encoded)
            except (OSError, ValueError):
                # The connection thread removes dead clients; never let one stalled reader block others.
                try:
                    client.sock.shutdown(socket.SHUT_RDWR)
                except OSError:
                    pass

    def close(self) -> None:
        with self.lock:
            for client in list(self.clients):
                try:
                    client.send_text(json.dumps({"type": "server-closing"}))
                    client.send_close(1001, "server closing")
                except OSError:
                    pass
            self.clients.clear()
            self.db.close()

class Connection:
    def __init__(self, sock: socket.socket):
        self.sock = sock
        self.send_lock = threading.Lock()
        self.closed = False

    def raw(self, data: bytes) -> None:
        with self.send_lock:
            self.sock.sendall(data)

    def send_text(self, text: str) -> None:
        self.raw(frame(1, text.encode("utf-8")))

    def send_close(self, code: int = 1000, reason: str = "") -> None:
        if self.closed:
            return
        self.closed = True
        try:
            self.raw(frame(8, struct.pack("!H", code) + reason.encode("utf-8")[:123]))
        except OSError:
            pass

    def receive(self) -> tuple[int, bytes]:
        fragments = bytearray()
        message_opcode = None
        while True:
            first, second = exact(self.sock, 2)
            fin, opcode = bool(first & 0x80), first & 0x0F
            if first & 0x70:
                raise ProtocolError("reserved-bits")
            if not (second & 0x80):
                raise ProtocolError("client-frame-unmasked")
            length = second & 0x7F
            if length == 126:
                length = struct.unpack("!H", exact(self.sock, 2))[0]
            elif length == 127:
                length = struct.unpack("!Q", exact(self.sock, 8))[0]
            if length > MAX_PAYLOAD:
                raise ProtocolError("frame-too-large")
            mask = exact(self.sock, 4)
            data = bytearray(exact(self.sock, length))
            for i in range(length):
                data[i] ^= mask[i & 3]
            if opcode >= 8:
                if not fin or length > 125:
                    raise ProtocolError("invalid-control-frame")
                return opcode, bytes(data)
            if opcode == 0:
                if message_opcode is None:
                    raise ProtocolError("unexpected-continuation")
                fragments += data
            elif opcode in (1, 2):
                if message_opcode is not None:
                    raise ProtocolError("interleaved-data-frame")
                message_opcode, fragments = opcode, bytearray(data)
            else:
                raise ProtocolError("unsupported-opcode")
            if len(fragments) > MAX_PAYLOAD:
                raise ProtocolError("message-too-large")
            if fin:
                return message_opcode, bytes(fragments)

class Handler(socketserver.BaseRequestHandler):
    def handle(self) -> None:
        sock: socket.socket = self.request
        sock.settimeout(60.0)
        try:
            request = bytearray()
            while b"\r\n\r\n" not in request and len(request) < MAX_REQUEST:
                part = sock.recv(4096)
                if not part:
                    return
                request += part
            if len(request) >= MAX_REQUEST or b"\r\n\r\n" not in request:
                raise ProtocolError("bad-request")
            head, _, remainder = bytes(request).partition(b"\r\n\r\n")
            lines = head.decode("latin1").split("\r\n")
            method, target, version = lines[0].split(" ", 2)
            headers = {}
            for line in lines[1:]:
                if ":" in line:
                    key, value = line.split(":", 1)
                    headers[key.strip().lower()] = value.strip()
            if self.server.hub.token:
                supplied = headers.get("authorization", "")
                expected = "Bearer " + self.server.hub.token
                if not hmac.compare_digest(supplied.encode("utf-8"), expected.encode("utf-8")):
                    self.reply(401, "Unauthorized", '{"error":"unauthorized"}\n', content_type="application/json", extra={"WWW-Authenticate": "Bearer"})
                    return
            origin = headers.get("origin", "")
            if origin:
                try:
                    parsed = urllib.parse.urlsplit(origin)
                    port_ok = parsed.port is None or 1 <= parsed.port <= 65535
                    local_origin = parsed.scheme in ("http", "https") and parsed.hostname in ("127.0.0.1", "localhost", "::1") and port_ok and parsed.username is None and parsed.password is None
                except ValueError:
                    local_origin = False
                if not local_origin:
                    self.reply(403, "Forbidden", '{"error":"cross-origin-request-rejected"}\n', content_type="application/json")
                    return
            body = bytearray(remainder)
            if target.split("?", 1)[0] == "/api/messages":
                try:
                    length = int(headers.get("content-length", "0"))
                    if length < 0 or length > MAX_PAYLOAD:
                        raise ValueError
                    while len(body) < length:
                        part = sock.recv(length - len(body))
                        if not part:
                            raise EOFError
                        body += part
                except (ValueError, EOFError):
                    self.reply(400, "Bad Request", '{"error":"invalid-body-length"}\n', content_type="application/json")
                    return
                self.messages_api(server_hub=self.server.hub, method=method, target=target, body=bytes(body[:length]))
                return
            if method != "GET" or target.split("?", 1)[0] != "/ws" or version != "HTTP/1.1":
                self.reply(404, "Not Found", "WebSocket endpoint is /ws\n")
                return
            if headers.get("upgrade", "").lower() != "websocket" or "upgrade" not in headers.get("connection", "").lower() or "sec-websocket-key" not in headers or headers.get("sec-websocket-version") != "13":
                raise ProtocolError("not-a-websocket-upgrade")
            accepted = base64.b64encode(hashlib.sha1((headers["sec-websocket-key"] + GUID).encode("ascii")).digest()).decode("ascii")
            self.reply(101, "Switching Protocols", "", {"Upgrade": "websocket", "Connection": "Upgrade", "Sec-WebSocket-Accept": accepted})
            client = Connection(sock)
            hub: Hub = self.server.hub
            hub.add(client)
            try:
                while True:
                    opcode, payload = client.receive()
                    if opcode == 8:
                        try: client.send_close()
                        except OSError: pass
                        break
                    if opcode == 9:
                        client.raw(frame(10, payload)); continue
                    if opcode == 10:
                        continue
                    if opcode == 2:
                        client.send_text(json.dumps({"type": "error", "error": "text-json-required"})); continue
                    try:
                        event = json.loads(payload.decode("utf-8"))
                    except (UnicodeDecodeError, json.JSONDecodeError):
                        client.send_text(json.dumps({"type": "error", "error": "invalid-json"})); continue
                    if not isinstance(event, dict) or not isinstance(event.get("type"), str):
                        client.send_text(json.dumps({"type": "error", "error": "object-with-type-required"})); continue
                    kind = event["type"]
                    if kind == "send":
                        name, body, client_key = event.get("client", "anonymous"), event.get("body"), event.get("client_key")
                        if not isinstance(name, str) or not isinstance(body, str) or not name.strip() or len(name) > 64 or not body.strip() or len(body.encode("utf-8")) > 2000 or (client_key is not None and (not isinstance(client_key, str) or not client_key.strip() or len(client_key) > 128)):
                            client.send_text(json.dumps({"type": "error", "error": "invalid-message"})); continue
                        message, created = hub.append(name.strip(), body, client_key.strip() if client_key is not None else None)
                        if created: hub.broadcast(message)
                        else: client.send_text(json.dumps(message, ensure_ascii=False, separators=(",", ":")))
                    elif kind == "history":
                        after, limit = event.get("after", 0), event.get("limit", 100)
                        if type(after) is not int or type(limit) is not int or after < 0 or not (1 <= limit <= 500):
                            client.send_text(json.dumps({"type": "error", "error": "invalid-history-range"})); continue
                        client.send_text(json.dumps({"type": "history", "messages": hub.history(after, limit)}, ensure_ascii=False))
                    elif kind == "ping":
                        client.send_text(json.dumps({"type": "pong"}))
                    else:
                        client.send_text(json.dumps({"type": "error", "error": "unknown-type"}))
            except (EOFError, ConnectionResetError, BrokenPipeError, socket.timeout):
                pass
            except ProtocolError as error:
                try: client.send_close(1002, str(error)[:120])
                except OSError: pass
            finally:
                hub.remove(client); client.closed = True
        except (ProtocolError, ValueError, UnicodeError, EOFError, OSError, socket.timeout):
            try: self.reply(400, "Bad Request", "Bad WebSocket request\n")
            except OSError: pass

    def messages_api(self, server_hub: Hub, method: str, target: str, body: bytes) -> None:
        if method == "GET":
            query = urllib.parse.parse_qs(urllib.parse.urlsplit(target).query)
            try:
                after = int(query.get("after", ["0"])[0])
                limit = int(query.get("limit", ["100"])[0])
                if after < 0 or not (1 <= limit <= 500):
                    raise ValueError
            except ValueError:
                self.reply(400, "Bad Request", '{"error":"invalid-history-range"}\n', content_type="application/json")
                return
            data = json.dumps({"messages": server_hub.history(after, limit)}, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
            self.reply(200, "OK", data, content_type="application/json")
            return
        if method == "POST":
            try:
                event = json.loads(body.decode("utf-8"))
                if not isinstance(event, dict):
                    raise ValueError
                name, text, client_key = event.get("client", "Kestrel"), event.get("body"), event.get("client_key")
                if not isinstance(name, str) or not isinstance(text, str) or not name.strip() or len(name) > 64 or not text.strip() or len(text.encode("utf-8")) > 2000 or (client_key is not None and (not isinstance(client_key, str) or not client_key.strip() or len(client_key) > 128)):
                    raise ValueError
                event, created = server_hub.append(name.strip(), text, client_key.strip() if client_key is not None else None)
            except (UnicodeDecodeError, json.JSONDecodeError, ValueError):
                self.reply(400, "Bad Request", '{"error":"invalid-message"}\n', content_type="application/json")
                return
            data = json.dumps(event, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
            # A new publisher receives 201 before fanout; an idempotent retry receives 200 and is not re-broadcast.
            self.reply(201 if created else 200, "Created" if created else "OK", data, content_type="application/json")
            if created: server_hub.broadcast(event)
            return
        self.reply(405, "Method Not Allowed", '{"error":"method-not-allowed"}\n', content_type="application/json", extra={"Allow": "GET, POST"})

    def reply(self, status: int, reason: str, body: str | bytes, extra: dict[str, str] | None = None, content_type: str = "text/plain; charset=utf-8") -> None:
        data = body.encode("utf-8") if isinstance(body, str) else body
        lines = [f"HTTP/1.1 {status} {reason}", "Server: KestrelChatBackend/1", "Connection: close"]
        if extra: lines += [f"{k}: {v}" for k, v in extra.items()]
        if status != 101:
            lines += [f"Content-Type: {content_type}", f"Content-Length: {len(data)}", "Cache-Control: no-store",
                      "X-Content-Type-Options: nosniff", "Content-Security-Policy: default-src 'none'; frame-ancestors 'none'", "Referrer-Policy: no-referrer"]
        self.request.sendall(("\r\n".join(lines) + "\r\n\r\n").encode("ascii") + (b"" if status == 101 else data))

class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True

class Server6(Server):
    address_family = socket.AF_INET6

def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8787)
    parser.add_argument("--db", default="chat.sqlite3")
    parser.add_argument("--token", default=os.environ.get("KUI_CHAT_TOKEN", ""), help="optional bearer token required for HTTP and WebSocket clients (or KUI_CHAT_TOKEN)")
    args = parser.parse_args()
    if len(args.token) > 512 or any(ord(ch) < 32 or ord(ch) == 127 for ch in args.token):
        parser.error("token must be at most 512 printable ASCII/UTF-8 characters")
    if args.host not in ("127.0.0.1", "localhost", "::1"):
        parser.error("the local release backend refuses non-loopback addresses")
    if args.host == "localhost": args.host = "127.0.0.1"
    hub = Hub(args.db, args.token)
    server = (Server6 if args.host == "::1" else Server)((args.host, args.port), Handler)
    server.hub = hub
    host, port = server.server_address[:2]
    print(json.dumps({"ready": True, "host": host, "port": port, "path": "/ws", "db": args.db, "auth": "bearer" if args.token else "none"}), flush=True)
    def stop(_signum, _frame):
        threading.Thread(target=server.shutdown, daemon=True).start()
    signal.signal(signal.SIGTERM, stop); signal.signal(signal.SIGINT, stop)
    try:
        server.serve_forever(poll_interval=0.1)
    finally:
        server.server_close(); hub.close()

if __name__ == "__main__":
    main()
