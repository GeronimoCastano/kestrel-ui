#!/usr/bin/env python3
"""Verify the five simulator app launches, Metal initialization and captures.

Requires Xcode, Pillow, a booted simulator and tools/package/ios_apps.sh output.
This does not validate device distribution or the complete app feature gates.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import time

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
APPS = ('chat', 'music', 'harness', 'meetings', 'editor')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--device', default='booted')
    parser.add_argument('--out', type=Path, default=ROOT / 'evidence/G13/ios-smoke')
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    report = {'device': args.device, 'passed': False, 'apps': []}
    result = args.out / 'results.json'
    result.write_text(json.dumps(report, indent=2) + '\n')
    def sim(*command):
        return subprocess.check_output(['xcrun', 'simctl', *command], text=True,
                                       stderr=subprocess.STDOUT, timeout=45)
    for name in APPS:
        entry = {'app': name, 'passed': False}
        stem = 'Kestrel' + name.capitalize()
        package = 'com.geronimocastano.kestrelui.' + name
        log = args.out / f'{name}.log'
        stdout = args.out / f'{name}-stdout.log'
        stderr = args.out / f'{name}-stderr.log'
        capture = args.out / f'{name}.png'
        for path in (log, stdout, stderr, capture):
            path.unlink(missing_ok=True)
        try:
            app = ROOT / 'build/ios' / (stem + '.app')
            entry['binary_sha256'] = hashlib.sha256((app / stem).read_bytes()).hexdigest()
            sim('install', args.device, str(app))
            launch = sim('launch', '--terminate-running-process', '--stdout=' + str(stdout.resolve()),
                         '--stderr=' + str(stderr.resolve()), args.device, package)
            pid = re.search(re.escape(package) + r': (\d+)', launch)
            if pid is None:
                raise RuntimeError('No launched process: ' + launch)
            entry['pid'] = pid.group(1)
            time.sleep(2)  # Allow the foreground transition and first drawable.
            processes = sim('spawn', args.device, 'launchctl', 'list')
            if not any(line.startswith(entry['pid'] + '\t') and package in line
                       for line in processes.splitlines()):
                raise RuntimeError('Native app exited during startup')
            text = stderr.read_text() if stderr.exists() else ''
            if 'kui: GPU backend metal' not in text:
                text += sim('spawn', args.device, 'log', 'show', '--last', '2m', '--style', 'compact',
                            '--predicate', 'processIdentifier == ' + entry['pid'])
            log.write_text(text)
            if 'kui: GPU backend metal' not in text or 'kui_gpu_init failed' in text:
                raise RuntimeError('No fresh Metal renderer initialization; see log')
            sim('io', args.device, 'screenshot', str(capture.resolve()))
            with Image.open(capture) as image:
                image.load()
                width, height = image.size
                content = image.convert('RGB').crop((0, height // 10, width, height * 9 // 10))
                colors = content.getcolors(width * height)
                if width < 300 or height < 300 or not colors or len(colors) < 32:
                    raise RuntimeError('Screenshot contains no rendered scene')
                entry['capture_size'] = [width, height]
            entry.update(passed=True, backend='metal')
            sim('terminate', args.device, package)
        except (OSError, subprocess.SubprocessError, RuntimeError) as error:
            entry['error'] = str(error)
        report['apps'].append(entry)
        report['passed'] = len(report['apps']) == len(APPS) and all(x['passed'] for x in report['apps'])
        result.write_text(json.dumps(report, indent=2) + '\n')
        print(name + ': ' + ('PASS' if entry['passed'] else entry['error']), flush=True)
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
