"""An app signs in through a pretend server, keeps its session and signs out.

The server follows the addresses of examples/signin in Kestrel. The test plays the browser: the app
writes the page it would open to a file, and the test visits the address that brings the browser back.
"""
import hashlib
import http.server
import json
import os
import subprocess
import sys
import tempfile
import threading
import time
import unittest
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BINARY = Path(os.environ.get("KUI_BUILD_DIR", ROOT / "build")) / "test-signin"


class Server(http.server.BaseHTTPRequestHandler):
    def reply(self, status, value=None):
        body = json.dumps(value).encode() if value else b""
        self.send_response(status)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def answer(self):
        body = self.rfile.read(int(self.headers.get("Content-Length") or 0)).decode()
        self.server.seen.append((self.command, self.path, self.headers.get("Authorization"), body))
        if self.path != "/signin/finish":
            return self.reply(204)
        sent = json.loads(body)
        right = hashlib.sha256(sent["verifier"].encode()).hexdigest() == self.server.challenge
        if sent["code"] != "a code" or not right:
            return self.reply(400)
        self.reply(200, {"session": "s1", "name": "Ada", "email": "", "later": 1})

    do_POST = do_DELETE = answer

    def log_message(self, *_):
        pass


@unittest.skipUnless(BINARY.exists(), "run make test.signin")
class SignIn(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory()
        self.addCleanup(scratch.cleanup)
        self.temp = Path(scratch.name)
        self.server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Server)
        self.server.seen = []
        self.server.challenge = ""
        threading.Thread(target=self.server.serve_forever, daemon=True).start()
        self.addCleanup(self.server.server_close)
        self.addCleanup(self.server.shutdown)

    def start(self, *clicks, server=None, company="github"):
        """Runs the app, which presses these buttons one after another."""
        steps = []
        for click in clicks:
            steps += [{"type": "wait", "frames": 20}, {"type": "click", "target": click}]
        script = self.temp / "script"
        script.write_text("\n".join(json.dumps(step) for step in steps))
        self.heard = 0
        self.page, self.says = self.temp / "page", self.temp / "says"
        address = server or f"http://127.0.0.1:{self.server.server_port}"
        app = subprocess.Popen(
            [BINARY], stderr=subprocess.STDOUT, cwd=ROOT,
            env={**os.environ, "KUI_HEADLESS": "1", "KUI_HTTP_LIVE": "1", "KUI_FRAMES": "100000",
                 "KUI_SCRIPT": str(script), "KUI_SIGNIN_FILE": str(self.page),
                 "KUI_TEST_SERVER": address, "KUI_TEST_COMPANY": company, "KUI_TEST_SAYS": str(self.says)})

        def stop():
            (self.temp / "says.stop").touch()
            try:
                self.assertEqual(app.wait(10), 0)
            finally:
                app.kill()
        self.addCleanup(stop)

    def wait(self, look, what):
        end = time.monotonic() + 15
        while time.monotonic() < end:
            found = look()
            if found:
                return found
            time.sleep(0.01)
        said = self.says.read_text() if self.says.exists() else "nothing"
        self.fail(f"no {what}; the app said {said}")

    def said(self, line):
        """Waits until the app says this, after what the test waited for before."""
        def look():
            lines = self.says.read_text().splitlines() if self.says.exists() else []
            if line not in lines[self.heard:]:
                return False
            self.heard = lines.index(line, self.heard) + 1
            return True
        self.wait(look, line)

    def opened(self):
        """The page that the app opened, as (path, query)."""
        text = self.wait(lambda: self.page.exists() and self.page.read_text(), "page")
        address = urllib.parse.urlsplit(text)
        query = dict(urllib.parse.parse_qsl(address.query))
        self.server.challenge = query["challenge"]
        return address.path, query

    def visit(self, address, **query):
        with urllib.request.urlopen(f"{address}?{urllib.parse.urlencode(query, quote_via=urllib.parse.quote)}", timeout=10) as reply:
            return reply.read().decode()

    def test_signs_in(self):
        self.start("in")
        path, query = self.opened()
        self.assertEqual(path, "/signin/github")
        self.assertRegex(query["return"], r"^http://127\.0\.0\.1:\d+/$")
        page = self.visit(query["return"], code="a code", state=query["state"])
        self.assertIn("go back to the app", page)
        self.said("SignedIn|Ada|s1|")

    def test_opens_the_page_for_passkeys_and_passwords(self):
        self.start("in", company="passkey")
        self.assertEqual(self.opened()[0], "/signin/passkey")

    def test_offers_apple_first_on_apple_systems(self):
        self.start()
        self.said("SignedOut|||")
        others = ["Sign in with GitHub", "Use a passkey or password"]
        apple = ["Sign in with Apple"]
        self.assertEqual((self.temp / "says.choices").read_text().splitlines(),
                         apple + others if sys.platform == "darwin" else others + apple)

    def test_refuses_an_answer_to_another_sign_in(self):
        self.start("in")
        _, query = self.opened()
        self.visit(query["return"], code="a code", state="a guess")
        self.said("SignedOut|||The sign-in did not match. Try again.")
        self.assertEqual(self.server.seen, [])

    def test_reports_a_code_that_the_server_refuses(self):
        self.start("in")
        _, query = self.opened()
        self.visit(query["return"], code="another", state=query["state"])
        self.said("SignedOut|||The sign-in did not work. Try again.")

    def test_says_nothing_when_the_person_cancels_on_the_page(self):
        self.start("in")
        _, query = self.opened()
        self.said("Waiting|||")
        self.visit(query["return"], error="cancelled", state=query["state"])
        self.said("SignedOut|||")

    def test_stops_waiting(self):
        self.start("in", "stop")
        _, query = self.opened()
        self.said("Waiting|||")
        self.said("SignedOut|||")
        with self.assertRaises(OSError):
            self.visit(query["return"], code="a code", state=query["state"])

    def test_signs_out(self):
        self.start("in", *["out"] * 200)
        _, query = self.opened()
        self.visit(query["return"], code="a code", state=query["state"])
        self.said("SignedIn|Ada|s1|")
        self.said("SignedOut|||")
        self.wait(lambda: ("POST", "/signout", "Bearer s1", "") in self.server.seen, "sign-out")

    def test_removes_the_account(self):
        self.start("in", *["remove"] * 200)
        _, query = self.opened()
        self.visit(query["return"], code="a code", state=query["state"])
        self.wait(lambda: ("DELETE", "/me", "Bearer s1", "") in self.server.seen, "removal")
        self.said("SignedOut|||")

    def test_needs_https(self):
        self.start("in", server="http://shop.example")
        self.said("SignedOut|||The sign-in server must use HTTPS.")
        self.assertFalse(self.page.exists())


if __name__ == "__main__":
    unittest.main()
