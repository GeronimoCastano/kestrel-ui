"""An app talks to a pretend server over a live connection, loses it and gets it back.

The server speaks just enough WebSocket (RFC 6455) to send hand-made frames, so the engine never
judges its own protocol code.
"""
import base64
import hashlib
import os
import shutil
import socket
import ssl
import struct
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("KUI_BUILD_DIR", ROOT / "build")) / "test-live"
TEXT, BINARY_DATA, CLOSE, PING, PONG = 1, 2, 8, 9, 10


class Visitor:
    """One connection as the server sees it."""

    def __init__(self, connection):
        self.connection = connection
        connection.settimeout(15)
        self.held = b""
        while b"\r\n\r\n" not in self.held:
            more = connection.recv(4096)
            if not more:
                raise EOFError
            self.held += more
        head, _, self.held = self.held.partition(b"\r\n\r\n")
        self.request, *lines = head.decode().split("\r\n")
        self.headers = {name.lower(): value.strip() for name, value in (line.split(":", 1) for line in lines)}

    def accept(self, first=b""):
        key = self.headers["sec-websocket-key"] + "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"
        answer = base64.b64encode(hashlib.sha1(key.encode()).digest()).decode()
        # The first message shares a packet with the end of the reply.
        self.connection.sendall(
            f"HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
            f"Sec-WebSocket-Accept: {answer}\r\n\r\n".encode() + first)
        return self

    def refuse(self, status):
        self.connection.sendall(f"HTTP/1.1 {status} No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".encode())
        self.connection.close()

    @staticmethod
    def frame(kind, data=b"", final=True):
        data = data.encode() if isinstance(data, str) else data
        size = bytes([len(data)]) if len(data) < 126 else b"\x7e" + struct.pack(">H", len(data)) \
            if len(data) < 65536 else b"\x7f" + struct.pack(">Q", len(data))
        return bytes([kind | (128 if final else 0)]) + size + data

    def send(self, data, kind=TEXT, final=True):
        self.connection.sendall(self.frame(kind, data, final))

    def take(self, count):
        while len(self.held) < count:
            more = self.connection.recv(65536)
            if not more:
                raise EOFError
            self.held += more
        out, self.held = self.held[:count], self.held[count:]
        return out

    def receive(self):
        """The next frame as (kind, bytes). An app's frames always carry a mask."""
        first, second = self.take(2)
        assert first & 0x80 and second & 0x80, "a client frame needs a mask"
        size = second & 127
        if size == 126:
            size = struct.unpack(">H", self.take(2))[0]
        elif size == 127:
            size = struct.unpack(">Q", self.take(8))[0]
        mask = self.take(4)
        body = bytearray(self.take(size))
        for i in range(4):
            body[i::4] = bytes(byte ^ mask[i] for byte in body[i::4])
        return first & 15, bytes(body)


@unittest.skipUnless(BINARY.exists(), "run make test.live")
class Talk(unittest.TestCase):
    """An app and the server that it talks to."""

    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.says = Path(scratch.name) / "says"
        self.server = socket.create_server(("127.0.0.1", 0))
        self.server.settimeout(15)
        self.addCleanup(self.server.close)
        self.heard = 0

    def start(self, address=None, certificate="", page=""):
        address = address or f"ws://127.0.0.1:{self.server.getsockname()[1]}/room?a=1#part"
        self.app = subprocess.Popen(
            [BINARY], stderr=subprocess.STDOUT, cwd=ROOT,
            env={**os.environ, "KUI_HEADLESS": "1", "KUI_HTTP_LIVE": "1", "KUI_FRAMES": "100000",
                 "KUI_TEST_SERVER": address, "KUI_TEST_CERTIFICATE": certificate, "KUI_TEST_PAGE": page,
                 "KUI_TEST_SAYS": str(self.says)})
        self.addCleanup(self.app.kill)

    def visitor(self):
        connection, _ = self.server.accept()
        self.addCleanup(connection.close)
        return Visitor(connection)

    def stop(self):
        Path(f"{self.says}.stop").touch()
        self.assertEqual(self.app.wait(10), 0)

    def said(self, line):
        """Waits until the app says this, after what the test waited for before."""
        end = time.monotonic() + 15
        lines = []
        while time.monotonic() < end:
            lines = self.says.read_text().splitlines() if self.says.exists() else []
            if line in lines[self.heard:]:
                self.heard = lines.index(line, self.heard) + 1
                return
            time.sleep(0.01)
        self.fail(f"no {line!r}; the app said {lines}")


class LiveConnection(Talk):
    def test_talks_in_both_directions(self):
        self.start()
        visitor = self.visitor()
        self.assertEqual(visitor.request, "GET /room?a=1 HTTP/1.1")
        self.assertEqual(visitor.headers["authorization"], "Bearer s1")
        self.assertEqual(visitor.headers["x-test"], "a: b")
        self.assertNotIn("origin", visitor.headers)
        visitor.accept(Visitor.frame(TEXT, "early"))
        self.said("Open|1|0|")
        self.said("heard 5 early")
        visitor.send("echo ñ 😀")
        self.assertEqual(visitor.receive(), (TEXT, "echo ñ 😀".encode()))
        visitor.send("")
        self.said("heard 0 ")
        # A message in parts, with a ping between them.
        visitor.send("echo a", final=False)
        visitor.send("still there", PING)
        visitor.send(" and b", kind=0)
        self.assertEqual(sorted([visitor.receive(), visitor.receive()]),
                         [(TEXT, b"echo a and b"), (PONG, b"still there")])
        visitor.send("x" * 200000)
        self.said("heard 200000 " + "x" * 40)
        visitor.send("big")
        self.assertEqual(visitor.receive(), (TEXT, ("ñ" * 100000).encode()))
        visitor.send("burst")
        self.assertEqual([visitor.receive()[1] for _ in range(1000)], [str(i).encode() for i in range(1000)])
        self.stop()

    def test_takes_a_burst_in_order(self):
        self.start()
        visitor = self.visitor().accept()
        visitor.connection.sendall(b"".join(Visitor.frame(TEXT, f"n{i}") for i in range(5000)))
        for i in range(0, 5000, 499):
            self.said(f"heard {len(str(i)) + 1} n{i}")
        self.stop()

    def test_comes_back_after_a_loss(self):
        self.start()
        self.visitor().accept().connection.close()
        self.said("Connecting|1|0|The connection was lost. Trying again.")
        lost = time.monotonic()
        visitor = self.visitor()
        self.assertGreater(time.monotonic() - lost, 0.5)
        visitor.accept()
        self.said("Open|2|0|")
        visitor.send(struct.pack(">H", 1001), CLOSE)
        self.said("Connecting|2|1001|The connection was lost. Trying again.")
        self.visitor().refuse(503)
        self.said("Connecting|2|503|The connection was lost. Trying again.")
        self.visitor().accept()
        self.said("Open|3|503|")
        self.stop()

    def test_stays_closed_when_the_server_says_so(self):
        for end, says in [
            (lambda v: v.refuse(401), "Closed|0|401|The server closed the connection."),
            (lambda v: v.accept().send(struct.pack(">H", 1008) + b"Sign in first", CLOSE), "Closed|1|1008|Sign in first"),
            (lambda v: v.accept(Visitor.frame(TEXT, "bye") + Visitor.frame(CLOSE, struct.pack(">H", 1000))), "Closed|1|1000|"),
        ]:
            with self.subTest(says):
                self.start()
                visitor = self.visitor()
                end(visitor)
                self.said(says)
                self.server.settimeout(1.5)
                with self.assertRaises(TimeoutError):
                    self.server.accept()
                self.server.settimeout(15)
                self.stop()
                said = self.says.read_text()
                self.assertEqual("heard 3 bye\n" in said, "1000" in says)
                self.says.unlink()
                Path(f"{self.says}.stop").unlink()
                self.heard = 0

    def test_refuses_what_it_cannot_read(self):
        self.start()
        visitor = self.visitor().accept()
        visitor.send(b"\x00\x01", BINARY_DATA)
        self.assertEqual(visitor.receive(), (CLOSE, struct.pack(">H", 1003) + b"this app reads text messages only"))
        self.said("Closed|1|1003|this app reads text messages only")
        self.stop()

    def test_closes_when_the_app_says_so(self):
        self.start()
        visitor = self.visitor().accept()
        visitor.send("close")
        self.said("closed Closed false")
        self.assertEqual(visitor.receive()[0], CLOSE)
        self.stop()

    def test_outlives_a_closed_connection(self):
        """A ping waits for 30 seconds, and the connection it is for may be gone by then."""
        self.start()
        self.visitor().accept().connection.close()
        self.said("Connecting|1|0|The connection was lost. Trying again.")
        self.visitor().accept().send("close")
        self.said("closed Closed false")
        time.sleep(32)
        self.assertIsNone(self.app.poll())
        self.stop()

    def test_an_app_that_ends_leaves_no_connection(self):
        self.start()
        visitor = self.visitor().accept()
        self.said("Open|1|0|")
        self.stop()
        with self.assertRaises((EOFError, ConnectionError)):
            while visitor.receive()[0] != CLOSE:
                pass
            raise EOFError

    def test_needs_a_secure_address(self):
        self.start("ws://chat.example/room")
        self.said("Closed|0|0|The server must use a secure address.")
        self.stop()

    @unittest.skipIf(os.name == "nt", "Windows does not say why")
    def test_says_why_nobody_answers(self):
        with socket.create_server(("127.0.0.1", 0)) as gone:
            port = gone.getsockname()[1]
        self.start(f"ws://127.0.0.1:{port}/room")
        self.said("why Refused")
        self.stop()

    def test_ends_while_it_connects(self):
        self.start()
        self.visitor()
        self.said("Connecting|0|0|")
        self.stop()


def own_certificate(folder):
    """TLS with a certificate that no system trusts, made for another name, and its SHA-256."""
    key, certificate = Path(folder) / "key.pem", Path(folder) / "cert.pem"
    subprocess.run(["openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", certificate,
                    "-days", "30", "-subj", "/CN=somewhere-else"], check=True, capture_output=True)
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(certificate, key)
    return context, hashlib.sha256(ssl.PEM_cert_to_DER_cert(certificate.read_text())).hexdigest()


@unittest.skipUnless(shutil.which("openssl"), "needs openssl")
class PinnedCertificate(Talk):
    """The server has a certificate of its own, and the app knows it by its SHA-256."""

    @classmethod
    def setUpClass(cls):
        scratch = tempfile.TemporaryDirectory()
        cls.addClassCleanup(scratch.cleanup)
        cls.context, cls.sha256 = own_certificate(scratch.name)
        cls.other = hashlib.sha256(b"another certificate").hexdigest()

    def address(self, scheme):
        return f"{scheme}://127.0.0.1:{self.server.getsockname()[1]}/room?a=1"

    def visitor(self):
        connection, _ = self.server.accept()
        connection = self.context.wrap_socket(connection, server_side=True)
        self.addCleanup(connection.close)
        return Visitor(connection)

    def hears_nothing(self):
        """The server's side of a connection that the app gives up before it says anything. Windows leaves it open."""
        connection, _ = self.server.accept()
        connection.settimeout(3)
        with connection, self.assertRaises((ssl.SSLError, ConnectionError, EOFError, TimeoutError)):
            with self.context.wrap_socket(connection, server_side=True) as secure:
                heard = secure.recv(4096)
                self.assertEqual(heard, b"")
                raise EOFError

    def test_talks_to_the_pinned_server(self):
        for text in [self.sha256, ":".join(self.sha256.upper()[i:i + 2] for i in range(0, 64, 2))]:
            with self.subTest(text):
                self.start(self.address("wss"), text)
                visitor = self.visitor()
                self.assertEqual(visitor.headers["authorization"], "Bearer s1")
                visitor.accept().send("echo safe")
                self.assertEqual(visitor.receive(), (TEXT, b"echo safe"))
                self.stop()
                self.says.unlink()
                Path(f"{self.says}.stop").unlink()
                self.heard = 0

    def test_says_nothing_to_another_server(self):
        self.start(self.address("wss"), self.other)
        self.hears_nothing()
        self.said("Closed|0|1015|The server showed another certificate than this app expects.")
        self.said("why Certificate")
        self.server.settimeout(1.5)
        with self.assertRaises(TimeoutError):
            self.server.accept()
        self.stop()

    def test_does_not_trust_the_server_without_a_pin(self):
        self.start(self.address("wss"))
        self.hears_nothing()
        self.stop()
        self.assertNotIn("Open", self.says.read_text())

    def test_requests_reach_only_the_pinned_server(self):
        self.start(page=self.address("https"), certificate=self.sha256)
        visitor = self.visitor()
        self.assertEqual(visitor.request, "POST /room?a=1 HTTP/1.1")
        self.assertEqual(visitor.headers["authorization"], "Bearer s1")
        self.assertEqual(visitor.take(6), b"secret")
        visitor.connection.sendall(b"HTTP/1.1 200 OK\r\nContent-Length: 4\r\nConnection: close\r\n\r\nmine")
        self.said("answer 200 mine")
        self.stop()
        for pin in [self.other, ""]:
            with self.subTest(pin):
                Path(f"{self.says}.stop").unlink()
                self.start(page=self.address("https"), certificate=pin)
                self.hears_nothing()
                self.said("answer 0 ")
                self.stop()

    def test_a_redirect_leads_to_no_other_server(self):
        elsewhere = socket.create_server(("127.0.0.1", 0))
        self.addCleanup(elsewhere.close)
        self.start(page=self.address("https"), certificate=self.sha256)
        visitor = self.visitor()
        visitor.take(6)
        visitor.connection.sendall(f"HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:{elsewhere.getsockname()[1]}/\r\n"
                                   "Content-Length: 0\r\nConnection: close\r\n\r\n".encode())
        elsewhere.settimeout(1.5)
        with self.assertRaises(TimeoutError):
            elsewhere.accept()
        self.stop()

    def test_a_pin_that_nothing_can_match_sends_nothing(self):
        for page, pin in [(self.address("https"), "abc"), (self.address("https"), self.sha256 + "00"), (self.address("http"), self.sha256)]:
            with self.subTest(page=page, pin=pin):
                self.start(page=page, certificate=pin)
                self.said("answer 0 ")
                self.server.settimeout(0.5)
                with self.assertRaises(TimeoutError):
                    self.server.accept()
                self.stop()
                Path(f"{self.says}.stop").unlink()


if __name__ == "__main__":
    unittest.main()
