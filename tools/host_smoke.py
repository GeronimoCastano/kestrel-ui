#!/usr/bin/env python3
"""Capture two bounded frames from each static-scene host binary."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--x64', action='store_true', help='Run the six macOS x86_64 builds under Rosetta')
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    names = ('chat', 'music', 'harness', 'editor', 'meeting', 'calendar') if args.x64 else (
        'chat', 'music', 'harness', 'editor', 'meetings-meeting', 'meetings-calendar',
        'chat-mobile', 'music-mobile', 'harness-mobile', 'meetings-mobile', 'editor-mobile')
    binaries = ROOT / ('build/macos-x64' if args.x64 else 'build')
    args.out.mkdir(parents=True, exist_ok=True)
    report = {'passed': False, 'apps': []}
    result = args.out / 'results.json'
    result.write_text(json.dumps(report, indent=2) + '\n')
    for name in names:
        entry = {'app': name, 'passed': False}
        capture = args.out / (name + '.png')
        tree = args.out / (name + '.json')
        for path in (capture, tree):
            path.unlink(missing_ok=True)
        try:
            binary = binaries / name
            entry['binary_sha256'] = hashlib.sha256(binary.read_bytes()).hexdigest()
            env = dict(os.environ, KUI_HEADLESS='1', KUI_FRAMES='2',
                       KUI_SNAPSHOT=str(capture.resolve()), KUI_TREE=str(tree.resolve()))
            command = (['/usr/bin/arch', '-x86_64'] if args.x64 else []) + [str(binary)]
            process = subprocess.run(command, cwd=ROOT, env=env, capture_output=True, text=True, timeout=30)
            (args.out / (name + '.log')).write_text(process.stdout + process.stderr)
            if process.returncode != 0:
                raise RuntimeError('App exited with code ' + str(process.returncode))
            with Image.open(capture) as image:
                image.load()
                entry['capture_size'] = list(image.size)
                colors = image.convert('RGB').getcolors(image.width * image.height)
                if not colors or len(colors) < 32:
                    raise RuntimeError('Screenshot contains no rendered scene')
            native = json.loads(tree.read_text())
            # Tree frames are zero-based and written before frame_end increments.
            if native['frame'] != 1:
                raise RuntimeError('Expected the second frame, got ' + str(native['frame']))
            elements = native['elements']
            if not elements:
                raise RuntimeError('Empty native tree')
            entry.update(passed=True, frame=native['frame'], nodes=len(elements))
        except (OSError, ValueError, KeyError, subprocess.SubprocessError, RuntimeError) as error:
            entry['error'] = str(error)
        report['apps'].append(entry)
        report['passed'] = len(report['apps']) == len(names) and all(x['passed'] for x in report['apps'])
        result.write_text(json.dumps(report, indent=2) + '\n')
        print(name + ': ' + ('PASS' if entry['passed'] else entry['error']), flush=True)
    return 0 if report['passed'] else 1


if __name__ == '__main__':
    raise SystemExit(main())
