#!/usr/bin/env python3
"""Write app.json, which tells a packaged app its own name, identifier and version."""
import json
import os
import re
import sys

import associations

version = os.environ.get("APP_VERSION") or "1.0.0"
if not re.fullmatch(r"\d+(\.\d+){0,3}(-[0-9A-Za-z.-]+)?(\+[0-9A-Za-z.-]+)?", version):
    sys.exit(f"APP_VERSION must look like 1.2.0 or 1.2.0-beta.1, not {version!r}")
name = os.environ["APP_NAME"]
info = {"id": os.environ.get("APP_ID") or f"org.example.{name}", "name": name,
        "title": os.environ.get("APP_TITLE") or name, "version": version}
# A link or file goes to the copy that runs already.
if associations.single():
    info["single"] = True
with open(sys.argv[1], "w", encoding="utf-8") as out:
    json.dump(info, out, ensure_ascii=False, indent=2)
    out.write("\n")
