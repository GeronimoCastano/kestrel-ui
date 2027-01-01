#!/usr/bin/env python3
"""Write what App Store Connect reads from an app: Info.plist, the privacy manifest and the icon.

  ios_bundle.py plist APP SDK         writes APP/Info.plist for IOS_NAME, IOS_BUNDLE, APP_TITLE, APP_VERSION,
                                      APP_BUILD, APP_ORIENTATION and APP_CATEGORY
  ios_bundle.py assets APP SDK [PICTURE]  compiles the icon, a square picture of 1024 pixels, and the colour of
                                      APP_LAUNCH_COLOR into APP/Assets.car
  ios_bundle.py privacy APP           writes APP/PrivacyInfo.xcprivacy for the functions that the program calls, and a
                                      reason for each device it could reach
  ios_bundle.py sdk PLIST SDK         adds to a property list which SDK and Xcode built the app
  ios_bundle.py check APP             refuses an app that App Store Connect would refuse
"""
import json
import os
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

SIDES = ["UIInterfaceOrientationPortrait", "UIInterfaceOrientationPortraitUpsideDown",
         "UIInterfaceOrientationLandscapeLeft", "UIInterfaceOrientationLandscapeRight"]
PHONE = {"portrait": SIDES[:1], "landscape": SIDES[2:], "any": [SIDES[0], *SIDES[2:]]}

# Apple wants a reason for each of these. The reasons say what the engine and SQLite do with them: files in
# the app's own folder or that the person picked, time between events, the disk that a database is on, own settings.
# https://developer.apple.com/documentation/bundleresources/describing-use-of-required-reason-api
REASONS = {
    "FileTimestamp": (["C617.1", "3B52.1"], {"_stat", "_fstat", "_lstat", "_fstatat", "_getattrlist", "_fgetattrlist",
                                             "_getattrlistat", "_getattrlistbulk"}),
    "SystemBootTime": (["35F9.1"], {"_mach_absolute_time"}),
    "DiskSpace": (["E174.1"], {"_statfs", "_fstatfs", "_statvfs", "_fstatvfs"}),
    "UserDefaults": (["CA92.1"], {"_OBJC_CLASS_$_NSUserDefaults"}),
}
# App Store Connect refuses a program that names one of these without a reason, also when nothing calls it: SDL and
# the engine bring them into every app. An app that does use one sets APP_CAMERA and the like, or APP_PLIST.
DEVICES = {
    "NSBluetoothAlwaysUsageDescription": ("_OBJC_CLASS_$_CBCentralManager", "Bluetooth"),
    "NSCameraUsageDescription": ("_OBJC_CLASS_$_AVCaptureDevice", "the camera"),
    "NSMicrophoneUsageDescription": ("_OBJC_CLASS_$_AVCaptureDevice", "the microphone"),
    "NSLocationWhenInUseUsageDescription": ("_OBJC_CLASS_$_CLLocationManager", "your location"),
}
# iOS gives an app no way to start a program, and review refuses one that asks.
PROGRAMS = {"_fork", "_vfork", "_forkpty", "_execl", "_execlp", "_execle", "_execv", "_execvp", "_execve", "_posix_spawn",
            "_posix_spawnp", "_system", "_popen"}


def output(*words):
    return subprocess.run(words, check=True, capture_output=True, text=True).stdout.strip()


def read(path):
    with open(path, "rb") as file:
        return plistlib.load(file)


def write(path, content):
    with open(path, "wb") as file:
        plistlib.dump(content, file)


def imports(app):
    program = app / read(app / "Info.plist")["CFBundleExecutable"]
    return {line.split()[-1] for line in output("nm", "-u", str(program)).splitlines() if line.strip()}


def number(name, value, parts):
    if not re.fullmatch(r"\d+(\.\d+){0,%d}" % (parts - 1), value):
        sys.exit(f"{name}: App Store Connect takes numbers such as 1.2.0, not {value!r}")
    return value


def tools(sdk):
    """What Xcode writes about itself, and App Store Connect reads to learn which SDK built the app."""
    version = output("xcrun", "--sdk", sdk, "--show-sdk-version")
    build = output("xcrun", "--sdk", sdk, "--show-sdk-build-version")
    xcode = output("xcodebuild", "-version").split()
    major, minor, patch = ([*xcode[1].split("."), "0", "0"])[:3]
    platforms = {"iphoneos": "iPhoneOS", "iphonesimulator": "iPhoneSimulator", "macosx": "MacOSX"}
    return {
        "CFBundleSupportedPlatforms": [platforms[sdk]],
        "BuildMachineOSBuild": output("sw_vers", "-buildVersion"),
        "DTCompiler": "com.apple.compilers.llvm.clang.1_0",
        "DTPlatformName": sdk,
        "DTPlatformVersion": version,
        "DTPlatformBuild": build,
        "DTSDKName": f"{sdk}{version}",
        "DTSDKBuild": build,
        "DTXcode": f"{int(major):02}{minor}{patch}",
        "DTXcodeBuild": xcode[-1],
    }


def sdk(path, name):
    write(path, read(path) | tools(name))


def plist(app, sdk):
    orientation = os.environ.get("APP_ORIENTATION") or "portrait"
    if orientation not in PHONE:
        sys.exit(f"APP_ORIENTATION: use portrait, landscape or any, not {orientation!r}")
    name = os.environ["IOS_NAME"]
    title = os.environ.get("APP_TITLE") or name
    info = {
        "CFBundleDevelopmentRegion": "en",
        "CFBundleExecutable": name,
        "CFBundleIdentifier": os.environ["IOS_BUNDLE"],
        "CFBundleInfoDictionaryVersion": "6.0",
        "CFBundleName": title,
        "CFBundleDisplayName": title,
        "CFBundlePackageType": "APPL",
        # A version such as 1.2.0-beta.1 is 1.2.0 to Apple. The build number tells the two apart.
        "CFBundleShortVersionString": number("APP_VERSION", re.split(r"[-+]", os.environ.get("APP_VERSION") or "1.0.0")[0], 3),
        "CFBundleVersion": number("APP_BUILD", os.environ.get("APP_BUILD") or "1", 3),
        "MinimumOSVersion": "16.0",
        "LSRequiresIPhoneOS": True,
        "UIRequiredDeviceCapabilities": ["arm64"],
        "NSAppTransportSecurity": {"NSAllowsLocalNetworking": True},
        "UIApplicationSupportsIndirectInputEvents": True,
        "UIViewControllerBasedStatusBarAppearance": False,
        "CADisableMinimumFrameDurationOnPhone": True,
        "UILaunchScreen": {},
        "UIDeviceFamily": [1, 2],
        # An iPad shares its screen between apps, so a window there takes every side and size.
        "UISupportedInterfaceOrientations": PHONE[orientation],
        "UISupportedInterfaceOrientations~ipad": SIDES,
        **tools(sdk),
    }
    if os.environ.get("APP_CATEGORY"):
        info["LSApplicationCategoryType"] = os.environ["APP_CATEGORY"]
    write(app / "Info.plist", info)


def launch_colors(text):
    """`1644F9`, or `FFFFFF,000000` for the light and the dark appearance."""
    shades = text.split(",")
    if len(shades) > 2 or not all(re.fullmatch(r"#?[0-9A-Fa-f]{6}", shade.strip()) for shade in shades):
        sys.exit(f"APP_LAUNCH_COLOR: use six hex digits such as 1644F9, or two of them for light and dark, not {text!r}")
    colors = []
    for shade, dark in zip(shades, (False, True)):
        digits = shade.strip().lstrip("#").upper()
        parts = {name: f"0x{digits[at:at + 2]}" for name, at in (("red", 0), ("green", 2), ("blue", 4))}
        color = {"idiom": "universal", "color": {"color-space": "srgb", "components": {**parts, "alpha": "1.000"}}}
        if dark:
            color["appearances"] = [{"appearance": "luminosity", "value": "dark"}]
        colors.append(color)
    return colors


def check_icon(picture, sdk):
    facts = output("sips", "-g", "pixelWidth", "-g", "pixelHeight", "-g", "hasAlpha", picture)
    width, height = (int(re.search(rf"pixel{side}: (\d+)", facts)[1]) for side in ("Width", "Height"))
    # The simulator shows any picture. A build for devices gets the one that the store will accept.
    if sdk == "iphoneos" and (width != height or width < 1024):
        sys.exit(f"{picture}: the icon needs a square picture of 1024 pixels or more, not {width} by {height}")
    if sdk == "iphoneos" and "hasAlpha: yes" in facts:
        sys.exit(f"{picture}: App Store Connect refuses an icon with transparency. Save it without an alpha channel.")


def assets(app, sdk, picture=""):
    launch = os.environ.get("APP_LAUNCH_COLOR")
    if picture:
        check_icon(picture, sdk)
    if not picture and not launch:
        return
    with tempfile.TemporaryDirectory() as work:
        catalog = Path(work) / "Assets.xcassets"
        catalog.mkdir()
        about = {"author": "xcode", "version": 1}
        (catalog / "Contents.json").write_text(json.dumps({"info": about}))
        if launch:
            colors = catalog / "LaunchColor.colorset"
            colors.mkdir()
            (colors / "Contents.json").write_text(json.dumps({"info": about, "colors": launch_colors(launch)}))
        if picture:
            icons = catalog / "AppIcon.appiconset"
            icons.mkdir()
            subprocess.run(["sips", "-s", "format", "png", "-z", "1024", "1024", picture, "--out", str(icons / "icon.png")],
                           check=True, capture_output=True)
            (icons / "Contents.json").write_text(json.dumps({"info": about, "images": [
                {"filename": "icon.png", "idiom": "universal", "platform": "ios", "size": "1024x1024"}]}))
        # The tool's helper may lack the right to read the app's folder, so it works only in this one.
        made, out = Path(work) / "made.plist", Path(work) / "out"
        out.mkdir()
        result = subprocess.run(
            ["xcrun", "actool", str(catalog), "--compile", str(out), "--platform", sdk, "--minimum-deployment-target",
             "16.0", "--target-device", "iphone", "--target-device", "ipad", *(["--app-icon", "AppIcon"] if picture else []),
             "--output-partial-info-plist", str(made), "--output-format", "human-readable-text"],
            capture_output=True, text=True, cwd=work)
        if result.returncode or not (out / "Assets.car").exists():
            sys.exit(result.stdout + result.stderr)
        shutil.copytree(out, app, dirs_exist_ok=True)
        info = read(app / "Info.plist") | (read(made) if made.exists() else {})
        if launch:
            info["UILaunchScreen"] = {"UIColorName": "LaunchColor"}
        write(app / "Info.plist", info)


def privacy(app):
    called = imports(app)
    info = read(app / "Info.plist")
    for key, (name, what) in DEVICES.items():
        if name in called:
            info.setdefault(key, f"{info['CFBundleDisplayName']} does not use {what}.")
    write(app / "Info.plist", info)
    needed = [{"NSPrivacyAccessedAPIType": f"NSPrivacyAccessedAPICategory{kind}", "NSPrivacyAccessedAPITypeReasons": reasons}
              for kind, (reasons, names) in REASONS.items() if called & names]
    manifest = {"NSPrivacyTracking": False, "NSPrivacyTrackingDomains": [], "NSPrivacyCollectedDataTypes": [],
                "NSPrivacyAccessedAPITypes": needed}
    # What the app itself collects, and reasons for its own native files.
    if os.environ.get("APP_PRIVACY"):
        extra = read(os.environ["APP_PRIVACY"])
        needed += extra.pop("NSPrivacyAccessedAPITypes", [])
        manifest.update(extra)
    write(app / "PrivacyInfo.xcprivacy", manifest)


def check(app):
    info, called = read(app / "Info.plist"), imports(app)
    problems = []
    if called & PROGRAMS:
        problems.append("it starts other programs: " + ", ".join(sorted(name[1:] for name in called & PROGRAMS)))
    if not (app / "Assets.car").exists() or (info["UILaunchScreen"] and "CFBundleIcons" not in info):
        problems.append("it has no icon. Set APP_ICON to a square picture of 1024 pixels")
    if info["CFBundleSupportedPlatforms"] != ["iPhoneOS"]:
        problems.append("it is a simulator build. Use `app.sh ios`")
    if info["CFBundleIdentifier"].startswith("org.example."):
        problems.append("its identifier is an example. Use the one you registered with Apple")
    if not (app / "PrivacyInfo.xcprivacy").exists():
        problems.append("it has no privacy manifest")
    if problems:
        sys.exit(f"{app.name} is not ready for App Store Connect:\n" + "\n".join(f"  - {line}" for line in problems))


if __name__ == "__main__":
    {"plist": plist, "assets": assets, "sdk": sdk, "privacy": privacy, "check": check}[sys.argv[1]](Path(sys.argv[2]), *sys.argv[3:])
