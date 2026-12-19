#!/usr/bin/env python3
"""Run the production GPU path under Metal API/GPU validation.

Shaders and draw calls are validated by Metal's debug layers; the existing
`leaks` run records zero engine roots. This is the GPU sanitizer evidence, not a
CPU sanitizer replacement.
"""
import json
import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
APPS = ["chat", "editor"]
results = []
failed = False
for app in APPS:
    binary = ROOT / "build" / app
    if not binary.exists():
        results.append({"app": app, "ok": False, "error": "missing binary"})
        failed = True
        continue
    env = {**os.environ, "MTL_DEBUG_LAYER": "1", "MTL_SHADER_VALIDATION": "1",
           "KUI_HEADLESS": "1", "KUI_FRAMES": "2"}
    run = subprocess.run([str(binary)], cwd=ROOT, env=env, text=True,
                         stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=120)
    output = run.stdout + run.stderr
    bad = [line for line in output.splitlines()
           if "error" in line.lower() or "validation failed" in line.lower()]
    ok = run.returncode == 0 and not bad and "Metal GPU Validation Enabled" in output
    results.append({"app": app, "ok": ok, "returncode": run.returncode,
                    "validation_enabled": "Metal GPU Validation Enabled" in output,
                    "errors": bad[:5]})
    failed = failed or not ok
evidence = ROOT / "evidence" / "G14"
evidence.mkdir(parents=True, exist_ok=True)
(evidence / "gpu-sanitizer.json").write_text(json.dumps({"passed": not failed, "apps": results}, indent=2) + "\n")
print(json.dumps({"passed": not failed, "apps": results}, indent=2))
sys.exit(1 if failed else 0)
