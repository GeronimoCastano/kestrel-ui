#!/usr/bin/env python3
"""Cross-build and run the production Win32 adapter's real TaskDialog tests.

Wine proves dialog selection mechanics, not Windows Fluent appearance or UIA.
"""
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / 'build/windows/native-tests'

def main():
    OUT.mkdir(parents=True, exist_ok=True)
    prefix = Path(os.environ.get('VCPKG_PREFIX', str(Path.home() / 'vcpkg/installed/x64-mingw-static')))
    resource = OUT / 'controls.rc'
    resource.write_text('1 24 "native_controls.manifest"\n')
    commands = [
        ['x86_64-w64-mingw32-windres', '-I', str(ROOT / 'engine/tests'), str(resource), str(OUT / 'controls.o')],
        ['x86_64-w64-mingw32-gcc', '-Wall', '-Wextra',
         '-Iengine/include', '-I' + str(prefix / 'include'), '-I' + str(prefix / 'include/freetype2'),
         'engine/tests/test_native_win32.c', str(OUT / 'controls.o'),
         str(prefix / 'lib/libSDL3.a'), '-lcomctl32', '-luser32', '-lgdi32', '-ldwmapi', '-ldwrite', '-lcomdlg32',
         '-lwinmm', '-limm32', '-lole32', '-loleaut32', '-lversion', '-luuid',
         '-ladvapi32', '-lsetupapi', '-lshell32', '-ldinput8',
         '-o', str(OUT / 'controls.exe')],
        [os.environ.get('WINE', '/Applications/Wine Stable.app/Contents/Resources/wine/bin/wine'), str(OUT / 'controls.exe')],
    ]
    env = {**os.environ, 'WINEPREFIX': os.environ.get('WINEPREFIX', str(Path.home() / '.wine-kestrel')),
           'WINEDEBUG': '-all', 'MVK_CONFIG_LOG_LEVEL': '0'}
    for command in commands:
        subprocess.run(command, cwd=ROOT, env=env, check=True, timeout=45)

if __name__ == '__main__':
    main()
