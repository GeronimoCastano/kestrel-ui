"""Stage declared project resources alongside the native program or in APK assets."""
import json
import os
from pathlib import Path
import shutil
import sys


def stage(project, manifest, destination):
    project = project.resolve()
    for name in json.loads(manifest.read_text(encoding="utf-8"))["resources"]:
        path = Path(name)
        if path.is_absolute() or ".." in path.parts or not path.parts:
            raise ValueError(f"invalid project resource {name!r}")
        source = (project / path).resolve(strict=True)
        if not source.is_relative_to(project) or not source.is_file():
            raise ValueError(f"expected a project file at {name!r}")
        target = destination / path
        if not target.resolve().is_relative_to(destination.resolve()) or target.is_symlink():
            raise ValueError(f"resource escapes destination {name!r}")
        if target.exists():
            if target.is_file() and target.read_bytes() == source.read_bytes():
                continue
            raise ValueError(f"resource conflicts with packaged file {name!r}")
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source, target)


if __name__ == "__main__":
    root, manifest, dest = map(Path, sys.argv[1:])
    stage(root, manifest, dest / "assets" / "kestrel-resources" if os.environ.get("KUI_APK") else dest)
