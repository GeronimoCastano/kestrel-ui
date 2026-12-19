"""Stage the native Tempo benchmark and the matching Tauri frontend on macOS."""
import plistlib
import shutil
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def assets(destination):
    directory = destination / "assets"
    shutil.copytree(ROOT / "assets/baseline", directory / "baseline", dirs_exist_ok=True)
    for name in ("fonts/InterVariable.ttf", "licenses/Inter-OFL.txt"):
        (directory / name).parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(ROOT / "assets" / name, directory / name)


def main():
    subprocess.run(["make", "app"], cwd=ROOT, check=True)
    contents = HERE / "native/KestrelTempo.app/Contents"
    (contents / "MacOS").mkdir(parents=True, exist_ok=True)
    shutil.copy2(ROOT / "build/tempo", contents / "MacOS/KestrelTempo")
    assets(contents / "Resources")
    with (contents / "Info.plist").open("wb") as file:
        plistlib.dump(dict(CFBundleExecutable="KestrelTempo", CFBundleName="KestrelTempo",
                           CFBundleIdentifier="com.geronimocastano.kestrelui.tempo.bench",
                           CFBundlePackageType="APPL", NSHighResolutionCapable=True), file)
    frontend = HERE / "tauri/dist"
    assets(frontend)
    page = (ROOT / "apps/tempo/index.html").read_text().replace("../../assets/", "assets/")
    ready = """<script>
window.addEventListener("load", async () => {
    await document.fonts.ready;
    requestAnimationFrame(() => requestAnimationFrame(() => window.__TAURI__.core.invoke("ready")));
});
</script>"""
    (frontend / "index.html").write_text(page.replace("</body>", ready + "\n</body>"))


if __name__ == "__main__":
    main()
