#!/usr/bin/env python3
"""Print the AppStream description that Linux app stores read, such as GNOME Software and Discover.

APP_ID, APP_NAME, APP_TITLE, APP_SUMMARY and APP_VERSION say the same as for the other packages. APP_LICENSE is the
app's licence as an SPDX name, APP_DEVELOPER who makes it, APP_HOMEPAGE its web page, APP_DESCRIPTION a text file with
paragraphs, and APP_SCREENSHOTS addresses of pictures, separated by spaces. SOURCE_DATE_EPOCH sets the release's day.
"""
import datetime
import os
import re
from pathlib import Path
from xml.sax.saxutils import escape, quoteattr


def metainfo():
    given = os.environ.get
    name = os.environ["APP_NAME"]
    identifier = given("APP_ID") or f"org.example.{name}"
    title = given("APP_TITLE") or name
    summary = given("APP_SUMMARY") or f"{title}, a native Kestrel UI application"
    text = Path(given("APP_DESCRIPTION")).read_text(encoding="utf-8") if given("APP_DESCRIPTION") else summary
    paragraphs = [" ".join(part.split()) for part in re.split(r"\n\s*\n", text) if part.strip()]
    now = given("SOURCE_DATE_EPOCH")
    day = datetime.datetime.fromtimestamp(int(now), datetime.timezone.utc) if now else datetime.datetime.now(datetime.timezone.utc)
    developer = given("APP_DEVELOPER") or title
    lines = [
        '<?xml version="1.0" encoding="UTF-8"?>',
        '<component type="desktop-application">',
        f"  <id>{escape(identifier)}</id>",
        "  <metadata_license>CC0-1.0</metadata_license>",
        f"  <project_license>{escape(given('APP_LICENSE') or 'LicenseRef-proprietary')}</project_license>",
        f"  <name>{escape(title)}</name>",
        f"  <summary>{escape(summary.rstrip('.'))}</summary>",
        f"  <developer id={quoteattr('.'.join(identifier.split('.')[:-1]))}><name>{escape(developer)}</name></developer>",
        "  <description>",
        *(f"    <p>{escape(paragraph)}</p>" for paragraph in paragraphs),
        "  </description>",
        f'  <launchable type="desktop-id">{escape(name)}.desktop</launchable>',
    ]
    if given("APP_HOMEPAGE"):
        lines.append(f'  <url type="homepage">{escape(given("APP_HOMEPAGE"))}</url>')
    pictures = (given("APP_SCREENSHOTS") or "").split()
    if pictures:
        lines.append("  <screenshots>")
        for index, picture in enumerate(pictures):
            kind = ' type="default"' if index == 0 else ""
            lines.append(f"    <screenshot{kind}><image>{escape(picture)}</image></screenshot>")
        lines.append("  </screenshots>")
    lines += [
        '  <content_rating type="oars-1.1"/>',
        f'  <releases><release version={quoteattr(given("APP_VERSION") or "1.0.0")} date="{day:%Y-%m-%d}"/></releases>',
        "</component>",
    ]
    return "\n".join(lines)


if __name__ == "__main__":
    print(metainfo())
