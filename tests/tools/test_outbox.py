"""kui.outbox against a server that is busy, refuses, loses its answers and goes away."""
import os
import queue
import socketserver
import subprocess
import tempfile
import threading
import time
import unittest
from http.server import BaseHTTPRequestHandler
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("KUI_BUILD_DIR", ROOT / "build")) / "test-outbox"


class Server(socketserver.ThreadingMixIn, socketserver.TCPServer):
    allow_reuse_address = True
    daemon_threads = True

    def __init__(self):
        self.answers = queue.Queue()
        self.asked = []
        super().__init__(("127.0.0.1", 0), Handler)


class Handler(BaseHTTPRequestHandler):
    def do_POST(self):
        body = self.rfile.read(int(self.headers["content-length"])).decode()
        self.server.asked.append((body, dict((k.lower(), v) for k, v in self.headers.items())))
        status, text = self.server.answers.get()
        if status == 0:
            # The server did the work, and its answer got lost.
            self.connection.close()
            return
        self.send_response(status)
        self.send_header("Content-Length", str(len(text.encode())))
        self.end_headers()
        self.wfile.write(text.encode())

    def log_message(self, *_):
        pass


@unittest.skipUnless(BINARY.exists(), "run make test.outbox")
class Outbox(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.folder = Path(scratch.name)
        self.server = Server()
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)
        self.start()

    def start(self):
        self.does = self.folder / f"do{time.monotonic_ns()}"
        self.does.touch()
        self.says = self.folder / "says"
        self.says.write_text("")
        self.heard = 0
        self.app = subprocess.Popen(
            [BINARY], stderr=subprocess.STDOUT, cwd=ROOT,
            env={**os.environ, "KUI_HEADLESS": "1", "KUI_HTTP_LIVE": "1", "KUI_FRAMES": "100000",
                 "KUI_TEST_SERVER": f"http://127.0.0.1:{self.server.server_address[1]}/notes",
                 "KUI_TEST_SAYS": str(self.says), "KUI_TEST_DO": str(self.does), "KUI_TEST_DB": str(self.folder / "db")})
        self.addCleanup(self.app.wait)
        self.addCleanup(self.app.kill)

    def do(self, *lines):
        with self.does.open("a") as out:
            out.write("".join(f"{line}\n" for line in lines))

    def answer(self, status, text=""):
        self.server.answers.put((status, text))

    def said(self, line):
        """Waits until the app says this, after what the test waited for before."""
        end = time.monotonic() + 20
        lines = []
        while time.monotonic() < end:
            lines = self.says.read_text().splitlines()
            if line in lines[self.heard:]:
                self.heard = lines.index(line, self.heard) + 1
                return
            time.sleep(0.01)
        self.fail(f"no {line!r}; the app said {lines}")

    def asked(self):
        return [body for body, _ in self.server.asked]

    def keys(self):
        return [headers["idempotency-key"] for _, headers in self.server.asked]

    def test_changes_leave_in_order(self):
        for n in range(3):
            self.answer(201, f"id{n}")
        self.do("add one", "add two", "add three")
        self.said("3||")
        self.assertEqual(self.asked(), [])
        self.do("open Authorization: Bearer s1")
        self.said("delivered one id0")
        self.said("delivered two id1")
        self.said("delivered three id2")
        self.said("0||")
        self.assertEqual(self.asked(), ["one", "two", "three"])
        self.assertEqual(len(set(self.keys())), 3)
        for _, headers in self.server.asked:
            self.assertEqual(headers["authorization"], "Bearer s1")
            self.assertEqual(headers["content-type"], "application/json")
        self.do("notes")
        self.said("notes [one, two, three]")

    def test_a_busy_server_gets_the_same_change_again(self):
        self.do("open", "add one", "add two")
        self.answer(503)
        self.said("2||The server is busy. Your changes leave later.")
        self.answer(0)
        self.said("2||No connection. Your changes leave later.")
        self.answer(200, "ok")
        self.answer(200, "ok")
        self.said("delivered one ok")
        self.said("delivered two ok")
        self.said("0||")
        self.assertEqual(self.asked(), ["one", "one", "one", "two"])
        self.assertEqual(len(set(self.keys()[:3])), 1)

    def test_a_refused_change_does_not_hold_up_the_next(self):
        self.answer(422, "The title is too long.")
        self.answer(200, "ok")
        self.do("open", "add one", "add two")
        self.said("delivered two ok")
        self.said("0|one: The title is too long.|")
        self.answer(200, "now")
        self.do("again")
        self.said("delivered one now")
        self.said("0||")
        self.assertEqual(self.keys()[0], self.keys()[2])
        self.answer(400, "x" * 400)
        self.do("add three")
        self.said("0|three: The server answered with status 400.|")
        self.do("forget")
        self.said("0||")

    def test_changes_outlive_the_app(self):
        self.do("open", "add one", "add two")
        self.said("2||")
        while not self.server.asked:
            time.sleep(0.01)
        self.app.kill()
        self.app.wait()
        self.answer(200)
        self.answer(200, "ok")
        self.answer(200, "ok")
        self.start()
        self.said("2||")
        self.do("open")
        self.said("delivered one ok")
        self.said("delivered two ok")
        self.said("0||")
        self.assertEqual(self.asked(), ["one", "one", "two"])
        self.assertEqual(self.keys()[0], self.keys()[1])

    def test_an_expired_sign_in_stops_the_queue(self):
        self.answer(401)
        self.do("open Authorization: Bearer old", "add one")
        self.said("1||Sign in again to send your changes.")
        time.sleep(0.5)
        self.assertEqual(len(self.server.asked), 1)
        self.answer(200, "ok")
        self.do("open Authorization: Bearer new")
        self.said("delivered one ok")
        self.assertEqual(self.server.asked[1][1]["authorization"], "Bearer new")

    def test_a_change_and_the_apps_own_tables_stay_together(self):
        self.do("open", "fail one", "notes", "unsafe")
        self.said("not added")
        self.said("notes []")
        self.said("The server must use a secure address.")
        self.assertEqual(self.asked(), [])

    def test_a_closed_queue_keeps_its_changes(self):
        self.do("open", "add one")
        self.said("1||")
        # The first request waits for its answer when the app closes the queue.
        end = time.monotonic() + 20
        while not self.asked() and time.monotonic() < end:
            time.sleep(0.01)
        self.do("close", "notes")
        self.said("notes [one]")
        self.answer(200, "late")
        self.answer(200, "ok")
        self.do("open")
        self.said("delivered one ok")
        self.do("stop")
        self.assertEqual(self.app.wait(10), 0)


if __name__ == "__main__":
    unittest.main()
