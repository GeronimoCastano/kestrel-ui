#!/usr/bin/env python3
"""Pack a Windows app as the MSIX that Microsoft Store takes. The store signs it, so no certificate is needed.

  windows_msix.py FOLDER NAME PACKAGE.msix

FOLDER holds NAME.exe and its files. WINDOWS_STORE_NAME, WINDOWS_STORE_PUBLISHER and WINDOWS_STORE_PUBLISHER_NAME are
the package's name, the publisher ("CN=...") and the publisher's display name as Partner Center shows them under
Product identity. APP_PICTURE is a square PNG for the tiles. APP_TITLE, APP_SUMMARY, APP_VERSION, APP_SCHEMES and
APP_FILE_TYPES say the same as for the other packages.
"""
import base64
import hashlib
import mimetypes
import os
import re
import shutil
import subprocess
import sys
import zipfile
from pathlib import Path
from xml.sax.saxutils import quoteattr

import associations

BLOCK = 64 * 1024
TILES = {"StoreLogo.png": 50, "Square44x44Logo.png": 44, "Square150x150Logo.png": 150}


def version():
    numbers = re.match(r"\d+(\.\d+)*", os.environ.get("APP_VERSION") or "1.0.0")[0].split(".")[:3]
    # The store keeps the fourth number for itself, and the first may not be 0.
    numbers += ["0"] * (3 - len(numbers))
    if int(numbers[0]) == 0:
        sys.exit("APP_VERSION: Microsoft Store takes no version that starts with 0. Use 1.0.0 or later.")
    return ".".join(numbers) + ".0"


def manifest(name):
    settings = {key: os.environ.get(f"WINDOWS_STORE_{key}") for key in ("NAME", "PUBLISHER", "PUBLISHER_NAME")}
    missing = [f"WINDOWS_STORE_{key}" for key, value in settings.items() if not value]
    if missing:
        sys.exit("Set " + ", ".join(missing) + " to what Partner Center shows under Product identity")
    title = associations.title()
    summary = os.environ.get("APP_SUMMARY") or title
    extensions = [
        # Lets a terminal and an AI agent start the app by its name: the folder of a store app is closed to them.
        '<uap3:Extension Category="windows.appExecutionAlias" Executable="{0}" EntryPoint="Windows.FullTrustApplication">'
        '<uap3:AppExecutionAlias><desktop:ExecutionAlias Alias="{0}"/></uap3:AppExecutionAlias></uap3:Extension>'.format(f"{name}.exe")]
    extensions += [f"<uap:Extension Category=\"windows.protocol\"><uap:Protocol Name={quoteattr(scheme)}/></uap:Extension>"
                   for scheme in associations.schemes()]
    if associations.types():
        kinds = "".join(f"<uap:FileType>.{extension.lower()}</uap:FileType>" for extension in associations.types())
        extensions.append(f'<uap:Extension Category="windows.fileTypeAssociation"><uap:FileTypeAssociation Name="{name}">'
                          f"<uap:SupportedFileTypes>{kinds}</uap:SupportedFileTypes></uap:FileTypeAssociation></uap:Extension>")
    capabilities = '<Capability Name="internetClient"/><Capability Name="privateNetworkClientServer"/><rescap:Capability Name="runFullTrust"/>'
    for variable, device in (("APP_CAMERA", "webcam"), ("APP_MICROPHONE", "microphone"), ("APP_LOCATION", "location")):
        if os.environ.get(variable):
            capabilities += f'<DeviceCapability Name="{device}"/>'
    shown = quoteattr(title)
    return f"""<?xml version="1.0" encoding="utf-8"?>
<Package xmlns="http://schemas.microsoft.com/appx/manifest/foundation/windows10"
  xmlns:uap="http://schemas.microsoft.com/appx/manifest/uap/windows10"
  xmlns:uap3="http://schemas.microsoft.com/appx/manifest/uap/windows10/3"
  xmlns:desktop="http://schemas.microsoft.com/appx/manifest/desktop/windows10"
  xmlns:rescap="http://schemas.microsoft.com/appx/manifest/foundation/windows10/restrictedcapabilities"
  IgnorableNamespaces="uap uap3 desktop rescap">
  <Identity Name={quoteattr(settings["NAME"])} Publisher={quoteattr(settings["PUBLISHER"])} Version="{version()}" ProcessorArchitecture="x64"/>
  <Properties>
    <DisplayName>{associations.escape(title)}</DisplayName>
    <PublisherDisplayName>{associations.escape(settings["PUBLISHER_NAME"])}</PublisherDisplayName>
    <Logo>Tiles\\StoreLogo.png</Logo>
  </Properties>
  <Dependencies><TargetDeviceFamily Name="Windows.Desktop" MinVersion="10.0.17763.0" MaxVersionTested="10.0.26100.0"/></Dependencies>
  <Resources><Resource Language="en-us"/></Resources>
  <Applications>
    <Application Id="App" Executable="{name}.exe" EntryPoint="Windows.FullTrustApplication">
      <uap:VisualElements DisplayName={shown} Description={quoteattr(summary)} BackgroundColor="transparent"
        Square150x150Logo="Tiles\\Square150x150Logo.png" Square44x44Logo="Tiles\\Square44x44Logo.png"/>
      <Extensions>{"".join(extensions)}</Extensions>
    </Application>
  </Applications>
  <Capabilities>{capabilities}</Capabilities>
</Package>
""".encode()


def tiles():
    picture = os.environ.get("APP_PICTURE")
    if not picture:
        sys.exit("Set APP_PICTURE to a square PNG. The store needs it for the tiles.")
    found = {}
    for name, size in TILES.items():
        out = Path(sys.argv[3]).with_suffix(f".{name}")
        if shutil.which("sips"):
            words = ["sips", "-z", str(size), str(size), picture, "--out", str(out)]
        else:
            words = [shutil.which("magick") or "convert", picture, "-resize", f"{size}x{size}!", str(out)]
        subprocess.run(words, check=True, capture_output=True)
        found[f"Tiles/{name}"] = out.read_bytes()
        out.unlink()
    return found


def part(name):
    """A file's name as a part of the package: the characters that an address cannot hold are written as %20."""
    return "".join(c if c.isalnum() and c.isascii() or c in "-._~/!$&'()*+,;=:@" else "".join(f"%{b:02X}" for b in c.encode()) for c in name)


def pack(files, package):
    blocks, kinds = [], {"xml": "text/xml"}
    with zipfile.ZipFile(package, "w", zipfile.ZIP_STORED) as out:
        for name, content in files.items():
            # Stored and not compressed: the store packs what people download, and the block map stays simple.
            entry = zipfile.ZipInfo(part(name), (2020, 1, 1, 0, 0, 0))
            out.writestr(entry, content)
            header = 30 + len(entry.filename.encode())
            hashes = "".join(f'<Block Hash="{base64.b64encode(hashlib.sha256(content[at:at + BLOCK]).digest()).decode()}"/>'
                             for at in range(0, len(content), BLOCK))
            place = name.replace("/", "\\")
            blocks.append(f'<File Name={quoteattr(place)} Size="{len(content)}" LfhSize="{header}">{hashes}</File>')
            extension = name.rsplit(".", 1)[-1].lower() if "." in name.rsplit("/", 1)[-1] else ""
            if extension and extension != "xml":
                kinds[extension] = {"exe": "application/x-msdownload", "dll": "application/x-msdownload"}.get(
                    extension, mimetypes.guess_type("a." + extension)[0] or "application/octet-stream")
        bare = [name for name in files if "." not in name.rsplit("/", 1)[-1]]
        out.writestr(zipfile.ZipInfo("AppxBlockMap.xml", (2020, 1, 1, 0, 0, 0)),
                     '<?xml version="1.0" encoding="UTF-8" standalone="no"?><BlockMap '
                     'xmlns="http://schemas.microsoft.com/appx/2010/blockmap" HashMethod="http://www.w3.org/2001/04/xmlenc#sha256">'
                     + "".join(blocks) + "</BlockMap>")
        defaults = "".join(f'<Default Extension={quoteattr(kind)} ContentType="{value}"/>' for kind, value in kinds.items())
        overrides = "".join(f'<Override PartName={quoteattr("/" + part(name))} ContentType="application/octet-stream"/>' for name in bare)
        out.writestr(zipfile.ZipInfo("[Content_Types].xml", (2020, 1, 1, 0, 0, 0)),
                     '<?xml version="1.0" encoding="UTF-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types">'
                     + defaults + overrides +
                     '<Override PartName="/AppxManifest.xml" ContentType="application/vnd.ms-appx.manifest+xml"/>'
                     '<Override PartName="/AppxBlockMap.xml" ContentType="application/vnd.ms-appx.blockmap+xml"/></Types>')


if __name__ == "__main__":
    folder, app = Path(sys.argv[1]), sys.argv[2]
    os.environ.setdefault("APP_NAME", app)
    about = manifest(app)
    content = {str(path.relative_to(folder)).replace(os.sep, "/"): path.read_bytes()
               for path in sorted(folder.rglob("*")) if path.is_file()}
    content.update(tiles())
    pack(content | {"AppxManifest.xml": about}, sys.argv[3])
    print(f"built {sys.argv[3]}")
