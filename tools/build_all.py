#!/usr/bin/env python3
"""Randomizer: build and check everything with Akai's MPC Plugin SDK.

    python tools/build_all.py          native build, skin + previews, native + arm32 + arm64, validate, logo check,
                                       host_sim, preset report check, dist/ zips

Run it with a Python that has numpy, scipy and Pillow (the skin is drawn from code). The project lives in
<sdk>/plugins/Randomizer; set MPC_SDK=/path/to/mpc-plugin-builder-sdk to build it from anywhere else.
Works on Windows, macOS and Linux.
"""
import glob
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PROJ = os.path.dirname(HERE)
SDK = os.path.abspath(os.environ.get("MPC_SDK") or os.path.join(PROJ, "..", ".."))
NAME = "Randomizer"
SLUG = "randomizer"


def step(title, cmd, cwd=None):
    print("== " + title, flush=True)
    r = subprocess.call(cmd, cwd=cwd)
    if r != 0:
        sys.exit("FAILED: " + title)


def main():
    if not os.path.isfile(os.path.join(SDK, "tools", "build.py")):
        sys.exit("No MPC Plugin SDK at %s: put this folder in <sdk>/plugins/ or set MPC_SDK." % SDK)
    build = [sys.executable, os.path.join(SDK, "tools", "build.py"), PROJ]
    shutil.rmtree(os.path.join(PROJ, "skins"), ignore_errors=True)
    step("native build (base kit skin for make_skin.py)", build + ["--target", "native"])
    step("skin: Nebula", [sys.executable, os.path.join(HERE, "make_skin.py")])
    step("native + arm32 + arm64, validate", build)
    step("UI previews (PNGs of the touch pages)", [sys.executable, os.path.join(SDK, "tools", "preview_ui.py"), PROJ])
    prev = os.path.join(PROJ, "docs", "skin-preview")
    os.makedirs(prev, exist_ok=True)
    for f in glob.glob(os.path.join(PROJ, "build", "preview", "*.png")):
        shutil.copy(f, os.path.join(prev, NAME + " - " + os.path.basename(f)))
    check = os.path.join(SDK, "plugins", "GreasyCratez-Handbook", "tools", "logo_check.py")
    if os.path.isfile(check):
        step("logo check (the Greasy.wtf mark, never the name as text)", [sys.executable, check, PROJ])
    ext = ".dll" if os.name == "nt" else (".dylib" if sys.platform == "darwin" else ".so")
    host = os.path.join(SDK, ".sdk-tools", "host_sim" + (".exe" if os.name == "nt" else ""))
    step("host_sim (a chord, the MPC host's load sequence)",
         [host, os.path.join(PROJ, "build", "native", SLUG + ext), "test",
          "--wav", os.path.join(PROJ, "build", "test.wav"), "--notes", "48,60,64,67"])
    chk = os.path.join(SDK, ".sdk-tools", "preset_report_check.exe" if os.name == "nt" else "preset_report_check")
    if os.path.isfile(chk):
        step("preset report (knobs follow a preset pick)", [chk, os.path.join(PROJ, "build", "native", SLUG + ext)])
    shutil.rmtree(os.path.join(PROJ, "dist"), ignore_errors=True)
    step("package (dist/)", [sys.executable, os.path.join(SDK, "tools", "package.py"), PROJ,
                             "--out", os.path.join(PROJ, "dist")])
    print("\nOutput: " + os.path.join(PROJ, "build", "GreasyCratez - VST - " + NAME))


if __name__ == "__main__":
    main()
