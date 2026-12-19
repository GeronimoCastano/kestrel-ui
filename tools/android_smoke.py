#!/usr/bin/env python3
"""Install the debug APKs and verify fresh Vulkan frames on an emulator.

Requires adb, Pillow, a running device, and tools/package/android_apps.sh output.
This checks native launch and presentation, not the apps' full feature contracts.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import time

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
APPS = ('tempo', 'chat', 'music')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--serial', required=True)
    parser.add_argument('--adb', default=shutil.which('adb') or str(
        Path(os.environ.get('ANDROID_HOME', Path.home() / 'Library/Android/sdk')) / 'platform-tools/adb'))
    parser.add_argument('--out', type=Path, default=ROOT / 'build/android-smoke')
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    report = {'serial': args.serial, 'passed': False, 'apps': []}
    (args.out / 'results.json').write_text(json.dumps(report, indent=2) + '\n')
    def adb(*command, binary=False):
        return subprocess.check_output([args.adb, '-s', args.serial, *command],
                                       text=not binary, stderr=subprocess.STDOUT, timeout=45)
    report.update(sdk=adb('shell', 'getprop', 'ro.build.version.sdk').strip(),
                  abi=adb('shell', 'getprop', 'ro.product.cpu.abi').strip())
    for name in APPS:
        entry = {'app': name, 'passed': False}
        native_log = ''
        log = args.out / f'{name}.log'
        capture = args.out / f'{name}.png'
        log.unlink(missing_ok=True)
        capture.unlink(missing_ok=True)
        try:
            package = 'com.geronimocastano.kestrelui.' + name
            apk = ROOT / 'build/android/dist' / f'{name}.apk'
            entry['apk_sha256'] = hashlib.sha256(apk.read_bytes()).hexdigest()
            install = adb('install', '-r', str(apk))
            if 'Success' not in install:
                raise RuntimeError('APK installation did not succeed: ' + install)
            adb('shell', 'am', 'force-stop', package)
            launch = adb('shell', 'am', 'start', '-W', '-n', package + '/org.libsdl.app.SDLActivity')
            if 'Status: ok' not in launch:
                raise RuntimeError('Activity launch did not succeed: ' + launch)
            entry['launch'] = launch
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline:
                pid = adb('shell', 'pidof', package).strip().split()[0]
                native_log = adb('logcat', '-d', '--pid=' + pid, '-t', '1000')
                if 'kui: GPU backend vulkan' in native_log:
                    break
                time.sleep(0.25)
            else:
                raise RuntimeError('No fresh Vulkan renderer initialization')
            # Check presentation after startup, not just a surviving Java process.
            time.sleep(1)
            native_log = adb('logcat', '-d', '--pid=' + pid, '-t', '1000')
            log.write_text(native_log)
            if any(message in native_log for message in (
                    'kui_gpu_init failed', 'FATAL EXCEPTION', 'Fatal signal', 'main function completed')):
                raise RuntimeError('Native activity failed; see log')
            activity = adb('shell', 'dumpsys', 'activity', 'activities')
            resumed = [line for line in activity.splitlines() if 'topResumedActivity=' in line
                       or 'mResumedActivity:' in line]
            if not any(package + '/org.libsdl.app.SDLActivity' in line for line in resumed):
                raise RuntimeError('SDL activity is not in the foreground')
            capture.write_bytes(adb('exec-out', 'screencap', '-p', binary=True))
            with Image.open(capture) as image:
                image.load()
                width, height = image.size
                # Ignore system bars; reject a blank/clear-only native surface.
                content = image.convert('RGB').crop((0, height // 10, width, height * 9 // 10))
                colors = content.getcolors(width * height)
                if width < 300 or height < 300 or not colors or len(colors) < 32:
                    raise RuntimeError('Screenshot contains no rendered scene')
                entry['capture_size'] = [width, height]
            entry.update(passed=True, pid=pid, backend='vulkan', foreground=resumed)
            adb('shell', 'am', 'force-stop', package)
        except (OSError, subprocess.SubprocessError, RuntimeError, IndexError) as error:
            entry['error'] = str(error)
            log.write_text(native_log)
        report['apps'].append(entry)
        print(name + ': ' + ('PASS' if entry['passed'] else entry['error']), flush=True)
        # Write each result immediately; a partial run cannot leave an old pass.
        report['passed'] = len(report['apps']) == len(APPS) and all(x['passed'] for x in report['apps'])
        (args.out / 'results.json').write_text(json.dumps(report, indent=2) + '\n')
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
