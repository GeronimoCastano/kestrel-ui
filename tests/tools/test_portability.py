"""Every engine function that Kestrel code can call must link on every platform.

A function that only macOS defines still compiles and runs for whoever wrote it on a Mac, and then
fails to link (or silently does nothing) for a Windows or Linux user. These checks read the build
lists, so they catch that on any host.
"""
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
import kestrel_abi  # noqa: E402

# Services of one operating system carry its name: kui_mac_*. kui modules reach them only inside
# `when target.os`, with an answer for the other platforms.
PLATFORM_PREFIX = "kui_mac_"
# Phones have no shell, language servers, source tools or SDL camera. Adding to this list means an
# iOS or Android app that calls the function does not link: say so in the function's reference.
DESKTOP_ONLY = re.compile(r"kui_(camera|git|lsp|pty|ts)_")
MAC_CALL = re.compile(r"\b(?:session|host|s)\.(mac[A-Z]\w*)")


def listed(text):
    shared = (ROOT / "engine/sources.cmake").read_text(encoding="utf-8")
    for name in re.findall(r"\$\{(KUI_\w+_SOURCES)\}", text):
        text += re.search(rf"set\({name}\n(.*?)\n\)", shared, re.S)[1]
    return set(re.findall(r"(?:src|engine/src)/([\w/]+\.[cm])\b", text))


def platforms():
    engine = (ROOT / "engine/CMakeLists.txt").read_text(encoding="utf-8")
    common = engine[engine.index("add_library(kui STATIC"):engine.index("if(APPLE AND CMAKE_SYSTEM_NAME")]
    branches = engine[engine.index("if(APPLE AND CMAKE_SYSTEM_NAME"):engine.index("target_include_directories(kui")]
    ios, rest = branches.split("elseif(APPLE)", 1)
    mac, other = rest.split("\nelse()", 1)
    other = other.split("endif()", 1)[0]
    result = {
        "macOS": listed(common) | listed(mac),
        "Linux and Windows": listed(common) | listed(other),
        "iOS": listed(common) | listed(ios),
    }
    for name, path in [("macOS package", "macos"), ("Windows package", "windows"),
                       ("iOS package", "ios"), ("Android package", "android/engine")]:
        result[name] = listed((ROOT / "platform" / path / "CMakeLists.txt").read_text(encoding="utf-8"))
    return result


class Portability(unittest.TestCase):
    def test_exposed_functions_link_on_every_platform(self):
        header = (ROOT / "engine/include/kui/kui_kestrel.h").read_text(encoding="utf-8")
        exposed = {"kui_" + name for name in re.findall(r"\bkk_(\w+)\(", header)}
        owners = kestrel_abi.defined_functions()
        self.assertGreater(len(exposed & set(owners)), 300)
        for platform, sources in platforms().items():
            phone = platform.startswith(("iOS", "Android"))
            for name in sorted(exposed & set(owners)):
                if name.startswith(PLATFORM_PREFIX) and "macOS" not in platform:
                    continue
                if phone and DESKTOP_ONLY.match(name):
                    continue
                with self.subTest(platform=platform, function=name):
                    self.assertTrue(sources & set(owners[name]),
                                    f"{name} has no definition in the {platform} build; it is in {owners[name]}")

    def test_wrappers_are_in_every_build(self):
        wrappers = {path.name for path in (ROOT / "engine/src").glob("kestrel_abi*.c")}
        optional = {name for name in wrappers if re.search(r"abi_(camera|git|lsp|pty|ts_highlight|js_net)\.c$", name)}
        for platform, sources in platforms().items():
            missing = wrappers - sources
            if "macOS" not in platform:
                missing.discard("kestrel_abi_platform_services_macos.c")
            if platform.startswith(("iOS", "Android")):
                missing -= optional
            self.assertEqual(missing, set(), platform)

    def test_framework_guards_macos_calls(self):
        for path in sorted((ROOT / "kui").rglob("*.kes")):
            guard = None
            for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
                indent = len(line) - len(line.lstrip())
                if guard is not None and line.strip() and indent <= guard:
                    guard = None
                if 'when target.os == "macos"' in line and line.count("{") > line.count("}"):
                    guard = indent
                if line.lstrip().startswith("//") or not MAC_CALL.search(line):
                    continue
                inline = 'when target.os == "macos"' in line
                self.assertTrue(guard is not None or inline,
                                f"{path.relative_to(ROOT)}:{number} calls a macOS service on every platform")

    def test_engine_uses_constants_that_every_compiler_has(self):
        # Microsoft's math.h leaves M_PI and its relatives out. SDL has SDL_PI_D and SDL_PI_F.
        for path in sorted((ROOT / "engine/src").rglob("*.[chm]")):
            text = path.read_text(encoding="utf-8")
            if "#ifndef M_PI" not in text:
                self.assertIsNone(re.search(r"\bM_(PI|E|SQRT|LN|LOG)\w*\b", text), path.relative_to(ROOT))

    def test_every_test_file_runs_somewhere(self):
        # `kestrel test` runs functions with @test only. A script needs a line in the Makefile or in a tool.
        by_hand = {"openapp.kes"}
        users = [ROOT / "Makefile", *(ROOT / "tests").rglob("*.py"), *(ROOT / "tools").rglob("*.py")]
        named = "".join(path.read_text(encoding="utf-8") for path in users)
        for path in sorted((ROOT / "tests").rglob("*.kes")):
            text = path.read_text(encoding="utf-8")
            if path.name in by_hand or re.search(r"^\s*@(test|property|bench)\b", text, re.M):
                continue
            self.assertRegex(named, rf"\b{path.stem}\b", f"nothing runs {path.relative_to(ROOT)}")


if __name__ == "__main__":
    unittest.main()
