#!/usr/bin/env python3
"""Make build/why2025/resources.zip: OpenXW's resources for /sd/xwing/resources, with the badge's default music.

The files come from openxw/ (fetch.sh); nothing in it is from the original game.
"""
import pathlib
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent
OUT = ROOT / "build/why2025/resources.zip"
RES = ROOT / "openxw/resources"

config = (RES / "config.yaml").read_text()
default = "  arrangement: windows\n"
assert config.count(default) == 1
config = config.replace(default, "  arrangement: adlb  # WHY2025 badge: the DOS AdLib soundtrack fits the CPU; "
                        "General MIDI does not\n")
files = {"config.yaml": config.encode(), "LICENSE": (ROOT / "LICENSE").read_bytes(),
         "aeron/scene3d_defaults.yaml": next((ROOT / "openxw/aeron").rglob("scene3d_defaults.yaml")).read_bytes()}
for name in ("gate_lights.yaml", "opt_alpha_overrides.yaml", "ui-theme.yaml"):
    files[name] = (RES / name).read_bytes()
OUT.parent.mkdir(parents=True, exist_ok=True)
with zipfile.ZipFile(OUT, "w") as z:
    for name, data in sorted(files.items()):
        info = zipfile.ZipInfo(name, (2026, 12, 20, 0, 0, 0))  # the same zip for the same files
        info.compress_type = zipfile.ZIP_DEFLATED
        z.writestr(info, data)
print("wrote", OUT, len(files), "files")
