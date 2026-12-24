#!/usr/bin/env python3
"""Check requests and live connections on an Android device or emulator.

    ANDROID_APPS=androidnet:tests/kui/androidnet.kes tools/package/android_apps.sh
    tools/android_network_smoke.py --serial emulator-5554

The app talks to a server that this script runs. No test here reaches the internet.
"""
import argparse
import os
from pathlib import Path
import shutil
import socket
import subprocess
import sys
import threading
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests/tools'))
from test_live import CLOSE, TEXT, Visitor  # noqa: E402

PORT = 58300
PACKAGE = 'com.geronimocastano.kestrelui.androidnet'
LONG = 'ñ' * 100000
WANTED = [
    'get 200 [naïve] GET Zoë 🙂',
    'moved 200 [naïve] GET none',
    'post 201 [] application/json {"a":"🙂"}',
    'patch 200 [] application/x-www-form-urlencoded x=1',
    'delete 204 [] ',
    'broken 500 [] it broke',
    'cut short 0 [] only a part',
    'nobody listens 0 [] ',
    'plain 0 [] ',
    'file 0 [] ',
    'live Open 1',
    'heard 5 hi 🙂!',
    f'heard {len(LONG)} {LONG[:20]}',
    'live Connecting 1',
    'live Open 2',
    'heard 5 close',
    'live Closed 2',
]


class Server:
    def __init__(self):
        self.listener = socket.create_server(('127.0.0.1', PORT))
        self.rooms = 0
        self.problems = []
        threading.Thread(target=self.accept, daemon=True).start()

    def accept(self):
        while True:
            threading.Thread(target=self.answer, args=(self.listener.accept()[0],), daemon=True).start()

    def answer(self, connection):
        try:
            visitor = Visitor(connection)
            if 'upgrade' in visitor.headers.get('connection', '').lower():
                self.room(visitor)
            else:
                self.reply(visitor)
        except (EOFError, OSError):
            pass
        except Exception as problem:  # a thread's failure must reach the result
            self.problems.append(repr(problem))
        finally:
            connection.close()

    def reply(self, visitor):
        method, path, _ = visitor.request.split(' ')
        body = visitor.take(int(visitor.headers.get('content-length', 0))).decode()
        # http.client would read a header as Latin-1; Visitor decodes the whole head as UTF-8.
        status, headers, text = {
            '/hello': (200, 'X-Reply: naïve\r\n', f"{method} {visitor.headers.get('x-test', 'none')}"),
            '/moved': (302, 'Location: /hello\r\n', ''),
            '/echo': (201 if method == 'POST' else 200, '', f"{visitor.headers.get('content-type')} {body}"),
            '/thing': (204, '', ''),
            '/broken': (500, '', 'it broke'),
            '/short': (200, '', 'only a part'),
        }[path]
        size = len(text.encode()) + (100 if path == '/short' else 0)
        length = '' if status == 204 else f'Content-Length: {size}\r\n'
        visitor.connection.sendall(f'HTTP/1.1 {status} OK\r\n{headers}{length}Connection: close\r\n\r\n{text}'.encode())

    def room(self, visitor):
        self.rooms += 1
        assert visitor.headers['authorization'] == 'Bearer s1', visitor.headers
        visitor.accept()
        if self.rooms > 1:
            visitor.send('close')
            assert visitor.receive()[0] == CLOSE
            visitor.send(b'\x03\xe8', CLOSE)
            return
        for text in ('hi 🙂!', LONG):
            visitor.send(text)
            assert visitor.receive() == (TEXT, text.encode()), 'the app sent something else back'
        # Gone without a goodbye: the app has to come back by itself.


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--serial', required=True)
    parser.add_argument('--adb', default=shutil.which('adb') or str(
        Path(os.environ.get('ANDROID_HOME', Path.home() / 'Library/Android/sdk')) / 'platform-tools/adb'))
    args = parser.parse_args()

    def adb(*command):
        return subprocess.check_output([args.adb, '-s', args.serial, *command], stderr=subprocess.STDOUT,
                                       timeout=60).decode(errors='replace')

    server = Server()
    adb('install', '-r', str(ROOT / 'build/android/dist/androidnet.apk'))
    adb('reverse', f'tcp:{PORT}', f'tcp:{PORT}')
    adb('logcat', '-c')
    try:
        adb('shell', 'am', 'start', '-n', PACKAGE + '/org.libsdl.app.SDLActivity')
        end = time.monotonic() + 40
        missing, log = WANTED, ''
        while missing and time.monotonic() < end:
            time.sleep(0.5)
            log = adb('logcat', '-d', '-v', 'raw', '-s', 'kui:I', 'AndroidRuntime:E')
            said = [line.rstrip('\r') for line in log.splitlines()]
            missing = [line for line in WANTED if f'NET {line}' not in said]
        if missing or server.problems:
            sys.exit('\n'.join([log, 'missing:', *missing, 'server:', *server.problems]))
        print(f'{len(WANTED)} results are right')
    finally:
        adb('shell', 'am', 'force-stop', PACKAGE)
        adb('reverse', '--remove', f'tcp:{PORT}')


if __name__ == '__main__':
    main()
