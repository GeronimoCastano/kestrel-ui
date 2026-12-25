#!/usr/bin/env python3
"""Tell the system which links and files an app opens, and why it records or asks for the place.

APP_SCHEMES holds link schemes ("counter") and APP_FILE_TYPES file extensions ("md counter"), both
separated by spaces. APP_MICROPHONE is the sentence the system shows when it asks whether the app may
record, and APP_LOCATION the one for asking where the device is. APP_UNLOCK is the one for Face ID; the phone scripts
set it for an app that calls ui.unlock. APP_CAMERA is the one for the camera; the scripts set it for an
app that opens a Camera. APP_ANDROID_PERMISSIONS names the
permissions that the app's own native files need. The Android script sets APP_PUSH for an app that uses kui.push. APP_PLAYS_ON=1 lets a phone app play sound
behind other apps; the phone scripts set it for an app that calls Player.nowPlaying. APP_ID, APP_NAME and APP_TITLE name the app.

  associations.py plist Info.plist        macOS: links, files, reasons. Also merges the keys of APP_PLIST
  associations.py ios-plist Info.plist    iOS: links, reasons. Also merges APP_PLIST
  associations.py desktop                 Linux: prints the MimeType line of a desktop entry
  associations.py mime                    Linux: prints shared-mime-info XML for types it lacks
  associations.py nsis                    Windows: prints the installer's registry macros
  associations.py android                 Android: prints a manifest to merge into the app's
  associations.py firebase FILE BUNDLE    Android: prints the resources that google-services.json stands for
"""
import json
import os
import plistlib
import re
import sys
from xml.sax.saxutils import escape, quoteattr

# Taking these over would hijack the browser or break the system's own use of them.
RESERVED = {"http", "https", "file", "content", "javascript", "data", "about", "blob"}
# Types that Linux desktops know already. Python's own table changes between its versions.
KNOWN = {
    "txt": "text/plain", "log": "text/x-log", "md": "text/markdown", "markdown": "text/markdown",
    "csv": "text/csv", "tsv": "text/tab-separated-values", "html": "text/html", "htm": "text/html", "css": "text/css",
    "js": "text/javascript", "json": "application/json", "xml": "application/xml", "yaml": "application/yaml",
    "yml": "application/yaml", "toml": "application/toml", "ics": "text/calendar", "vcf": "text/vcard",
    "pdf": "application/pdf", "epub": "application/epub+zip", "rtf": "application/rtf", "zip": "application/zip",
    "sqlite": "application/vnd.sqlite3", "db": "application/vnd.sqlite3",
    "png": "image/png", "jpg": "image/jpeg", "jpeg": "image/jpeg", "gif": "image/gif", "webp": "image/webp",
    "svg": "image/svg+xml", "bmp": "image/bmp", "tif": "image/tiff", "tiff": "image/tiff", "heic": "image/heif",
    "mp3": "audio/mpeg", "m4a": "audio/mp4", "wav": "audio/x-wav", "flac": "audio/flac", "ogg": "audio/ogg",
    "opus": "audio/x-opus+ogg", "mid": "audio/midi", "midi": "audio/midi", "mp4": "video/mp4", "m4v": "video/mp4",
    "mov": "video/quicktime", "mkv": "video/x-matroska", "webm": "video/webm", "avi": "video/x-msvideo",
    "ttf": "font/ttf", "otf": "font/otf", "woff": "font/woff", "woff2": "font/woff2",
    "docx": "application/vnd.openxmlformats-officedocument.wordprocessingml.document",
    "xlsx": "application/vnd.openxmlformats-officedocument.spreadsheetml.sheet",
    "pptx": "application/vnd.openxmlformats-officedocument.presentationml.presentation",
    "odt": "application/vnd.oasis.opendocument.text", "ods": "application/vnd.oasis.opendocument.spreadsheet",
}


def schemes():
    found = os.environ.get("APP_SCHEMES", "").split()
    for scheme in found:
        if not re.fullmatch(r"[a-z][a-z0-9+.-]*", scheme) or scheme in RESERVED:
            sys.exit(f"APP_SCHEMES: {scheme!r} is not a scheme an app can own, such as counter")
    return found


def types():
    found = os.environ.get("APP_FILE_TYPES", "").split()
    for extension in found:
        if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_+-]*", extension):
            sys.exit(f"APP_FILE_TYPES: {extension!r} is not an extension, such as md")
    return found


def single():
    return bool(schemes() or types() or os.environ.get("APP_SINGLE_INSTANCE") == "1")


def plays_on():
    return os.environ.get("APP_PLAYS_ON") == "1"


def name():
    return os.environ["APP_NAME"]


def title():
    return os.environ.get("APP_TITLE") or name()


def mime_of(extension):
    """The registered type, or one of the app's own for an extension nobody registered."""
    return KNOWN.get(extension.lower()) or f"application/x-{name()}-{extension.lower()}"


def own(extension):
    return extension.lower() not in KNOWN


def plist(path, files):
    with open(path, "rb") as source:
        info = plistlib.load(source)
    if schemes():
        info["CFBundleURLTypes"] = [{"CFBundleURLName": info["CFBundleIdentifier"],
                                     "CFBundleTypeRole": "Editor", "CFBundleURLSchemes": schemes()}]
    if files and types():
        info["CFBundleDocumentTypes"] = [
            {"CFBundleTypeName": f"{title()} {extension} file", "CFBundleTypeExtensions": [extension],
             "CFBundleTypeRole": "Editor", "LSHandlerRank": "Owner" if own(extension) else "Alternate"}
            for extension in types()]
    if os.environ.get("APP_MICROPHONE"):
        info["NSMicrophoneUsageDescription"] = os.environ["APP_MICROPHONE"]
    if os.environ.get("APP_CAMERA"):
        info["NSCameraUsageDescription"] = os.environ["APP_CAMERA"]
    if os.environ.get("APP_LOCATION"):
        info["NSLocationUsageDescription" if files else "NSLocationWhenInUseUsageDescription"] = os.environ["APP_LOCATION"]
    if not files and os.environ.get("APP_UNLOCK"):
        info["NSFaceIDUsageDescription"] = os.environ["APP_UNLOCK"]
    if not files and plays_on():
        info["UIBackgroundModes"] = ["audio"]
    if os.environ.get("APP_PLIST"):
        with open(os.environ["APP_PLIST"], "rb") as extra:
            info.update(plistlib.load(extra))
    with open(path, "wb") as out:
        plistlib.dump(info, out)


def desktop():
    kinds = [f"x-scheme-handler/{scheme}" for scheme in schemes()] + [mime_of(extension) for extension in types()]
    if kinds:
        print("MimeType=" + "".join(f"{kind};" for kind in dict.fromkeys(kinds)))


def mime():
    mine = [extension for extension in types() if own(extension)]
    if not mine:
        return
    print('<?xml version="1.0" encoding="UTF-8"?>')
    print('<mime-info xmlns="http://www.freedesktop.org/standards/shared-mime-info">')
    for extension in mine:
        print(f"  <mime-type type={quoteattr(mime_of(extension))}>")
        print(f"    <comment>{title().replace('&', '&amp;').replace('<', '&lt;')} {extension} file</comment>")
        print(f"    <glob pattern={quoteattr('*.' + extension)}/>\n  </mime-type>")
    print("</mime-info>")


def name_hash(name):
    """The engine's kui_name_hash."""
    value = 14695981039346656037
    for byte in name.encode():
        value = (value ^ byte) * 1099511628211 % 2**64
    return value


def nsis():
    # APP_TITLE reaches NSIS as ${TITLE}; everything else here matched a strict pattern above.
    command = """'"$INSTDIR\\${NAME}.exe" "%1"'"""
    add, remove = [], []
    for scheme in schemes():
        key = f"Software\\Classes\\{scheme}"
        add += [f'WriteRegStr HKCU "{key}" "" "URL:${{TITLE}}"', f'WriteRegStr HKCU "{key}" "URL Protocol" ""',
                f'WriteRegStr HKCU "{key}\\DefaultIcon" "" "$INSTDIR\\${{NAME}}.exe"',
                f'WriteRegStr HKCU "{key}\\shell\\open\\command" "" {command}']
        # Another app may have taken the scheme since.
        remove += [f'ReadRegStr $0 HKCU "{key}\\shell\\open\\command" ""',
                   f"StrCmp $0 {command} 0 +2", f'DeleteRegKey HKCU "{key}"']
    for extension in types():
        kind = f"${{NAME}}.{extension}"
        key, dot = f"Software\\Classes\\{kind}", f"Software\\Classes\\.{extension}"
        add += [f'WriteRegStr HKCU "{key}" "" "${{TITLE}} {extension} file"',
                f'WriteRegStr HKCU "{key}\\DefaultIcon" "" "$INSTDIR\\${{NAME}}.exe"',
                f'WriteRegStr HKCU "{key}\\shell\\open\\command" "" {command}',
                f'WriteRegStr HKCU "{dot}\\OpenWithProgids" "{kind}" ""',
                # The app becomes the default only for a type nobody opens yet.
                f'ReadRegStr $0 HKCR ".{extension}" ""', 'StrCmp $0 "" 0 +2',
                f'WriteRegStr HKCU "{dot}" "" "{kind}"']
        remove += [f'DeleteRegKey HKCU "{key}"', f'DeleteRegValue HKCU "{dot}\\OpenWithProgids" "{kind}"',
                   f'ReadRegStr $0 HKCU "{dot}" ""', f'StrCmp $0 "{kind}" 0 +2',
                   f'DeleteRegValue HKCU "{dot}" ""']
    # What the app wrote for itself: its name for notifications (engine/src/platform/system_win32.c) and
    # its place among the programs that open at login (engine/src/platform/desktop_win32.c).
    identifier = os.environ.get("APP_ID") or f"org.example.{os.environ.get('APP_NAME', '')}"
    remove += [f'DeleteRegKey HKCU "Software\\Classes\\AppUserModelId\\{identifier}"',
               f'DeleteRegKey HKCU "Software\\Classes\\kui-{name_hash(identifier):016x}"',
               f'DeleteRegValue HKCU "Software\\Microsoft\\Windows\\CurrentVersion\\Run" "{identifier}"',
               'DeleteRegValue HKCU "Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\StartupApproved\\Run" '
               f'"{identifier}"']
    changed = ["System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0, p 0, p 0)'"] if add else []
    for macro, lines in (("REGISTER", add), ("UNREGISTER", remove)):
        print("\n".join([f"!macro {macro}", *("    " + line for line in lines + changed), "!macroend"]))


def android():
    print('<manifest xmlns:android="http://schemas.android.com/apk/res/android">')
    if os.environ.get("APP_MICROPHONE"):
        print('    <uses-permission android:name="android.permission.RECORD_AUDIO" />')
        # Without this line a store hides the app from devices that have no microphone.
        print('    <uses-feature android:name="android.hardware.microphone" android:required="false" />')
    if os.environ.get("APP_CAMERA"):
        print('    <uses-permission android:name="android.permission.CAMERA" />')
        for part in ("camera", "camera.any", "camera.autofocus", "camera.front"):
            print(f'    <uses-feature android:name="android.hardware.{part}" android:required="false" />')
    if os.environ.get("APP_LOCATION"):
        # Android asks the person whether the exact or only the rough place is fine.
        print('    <uses-permission android:name="android.permission.ACCESS_COARSE_LOCATION" />')
        print('    <uses-permission android:name="android.permission.ACCESS_FINE_LOCATION" />')
        print('    <uses-feature android:name="android.hardware.location" android:required="false" />')
        print('    <uses-feature android:name="android.hardware.location.gps" android:required="false" />')
    if os.environ.get("APP_UNLOCK"):
        print('    <uses-permission android:name="android.permission.USE_BIOMETRIC" />')
    # What the app's own native files need, such as BLUETOOTH_CONNECT.
    for permission in os.environ.get("APP_ANDROID_PERMISSIONS", "").split():
        if "." not in permission:
            permission = f"android.permission.{permission}"
        print(f"    <uses-permission android:name={quoteattr(permission)} />")
    if plays_on():
        for permission in ("FOREGROUND_SERVICE", "FOREGROUND_SERVICE_MEDIA_PLAYBACK", "WAKE_LOCK"):
            print(f'    <uses-permission android:name="android.permission.{permission}" />')
    print("    <application>")
    if plays_on():
        # SDL stops an app that leaves the screen unless this says no; the engine then sleeps by itself.
        print('        <meta-data android:name="SDL_ENV.SDL_ANDROID_BLOCK_ON_PAUSE" android:value="0" />')
        print('        <service android:name="org.libsdl.app.KestrelMedia" android:exported="false"'
              ' android:foregroundServiceType="mediaPlayback" />')
    if os.environ.get("APP_PUSH"):
        # The address is the installation's ID. Google's older registration tokens go away.
        print('        <meta-data android:name="firebase_messaging_installation_id_enabled" android:value="true" />')
        # Nothing asks Google for an address before the person said yes, and nothing is measured.
        for setting in ("firebase_messaging_auto_init_enabled", "firebase_analytics_collection_enabled",
                        "delivery_metrics_exported_to_big_query_enabled"):
            print(f'        <meta-data android:name="{setting}" android:value="false" />')
        print('        <meta-data android:name="com.google.firebase.messaging.default_notification_icon"'
              ' android:resource="@drawable/kestrel_notice" />')
        print('        <meta-data android:name="com.google.firebase.messaging.default_notification_channel_id"'
              ' android:value="kestrel" />')
        print('        <service android:name="org.libsdl.app.KestrelPush" android:exported="false">\n            <intent-filter>\n'
              '                <action android:name="com.google.firebase.MESSAGING_EVENT" />\n'
              "            </intent-filter>\n        </service>")
    print('        <activity android:name="org.libsdl.app.SDLActivity" android:exported="true">')
    for scheme in schemes():
        print("            <intent-filter>")
        print('                <action android:name="android.intent.action.VIEW" />')
        print('                <category android:name="android.intent.category.DEFAULT" />')
        print('                <category android:name="android.intent.category.BROWSABLE" />')
        print(f"                <data android:scheme={quoteattr(scheme)} />\n            </intent-filter>")
    print("        </activity>\n    </application>\n</manifest>")


def firebase(path, bundle):
    """What Google's own Gradle plugin reads from google-services.json, as the resources that its library looks for."""
    with open(path, encoding="utf-8") as file:
        project = json.load(file)
    clients = [client for client in project["client"]
               if client["client_info"]["android_client_info"]["package_name"] == bundle]
    if not clients:
        sys.exit(f"{path} knows no app {bundle}. Add it to the Firebase project, or set ANDROID_BUNDLE to the one it knows.")
    values = {
        "google_app_id": clients[0]["client_info"]["mobilesdk_app_id"],
        "google_api_key": clients[0]["api_key"][0]["current_key"],
        "gcm_defaultSenderId": project["project_info"]["project_number"],
        "project_id": project["project_info"]["project_id"],
    }
    print("<resources>")
    for name, value in values.items():
        print(f'    <string name="{name}" translatable="false">{escape(value)}</string>')
    print("</resources>")


if __name__ == "__main__":
    kind = sys.argv[1]
    if kind in ("plist", "ios-plist"):
        plist(sys.argv[2], kind == "plist")
    elif kind == "firebase":
        firebase(sys.argv[2], sys.argv[3])
    else:
        {"desktop": desktop, "mime": mime, "nsis": nsis, "android": android}[kind]()
