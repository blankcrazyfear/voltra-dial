#!/usr/bin/env python3
"""
Puts together the page that installs the firmware from a browser (web/index.html, with
ESP Web Tools): the page, the firmware in parts and the manifest that says where each goes.

The parts are cut from firmware.factory.bin, which PlatformIO writes for offset 0. Whole, it
would also blank the knob's settings (the NVS partition at 0x9000) on every update.

Usage, after `pio run -e remote`:
  python tools/make_install_page.py [--version 1a2b3c4] [--out _site]
"""
import argparse
import json
import pathlib
import shutil

ROOT = pathlib.Path(__file__).resolve().parent.parent
BUILD = ROOT / ".pio/build/remote"
# name, start, end; as in the core's default_16MB.csv
PARTS = (("bootloader", 0x0, 0x8000), ("partitions", 0x8000, 0x9000),
         ("boot_app0", 0xE000, 0x10000), ("firmware", 0x10000, None))
NVS = (0x9000, 0xE000)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", default="local")
    ap.add_argument("--out", default="_site")
    args = ap.parse_args()

    image = (BUILD / "firmware.factory.bin").read_bytes()
    app = (BUILD / "firmware.bin").read_bytes()
    assert image[0] == 0xE9, "no bootloader at 0"
    assert image[0x8000:0x8002] == b"\xaa\x50", "no partition table at 0x8000"
    assert image[0x10000:] == app, "the app is not at 0x10000"
    assert set(image[NVS[0]:NVS[1]]) <= {0xFF}, "something is written over the settings"

    out = pathlib.Path(args.out)
    out.mkdir(parents=True, exist_ok=True)
    shutil.copy(ROOT / "web/index.html", out / "index.html")
    parts = []
    for name, start, end in PARTS:
        data = image[start:end]
        (out / f"{name}.bin").write_bytes(data)
        parts.append({"path": f"{name}.bin", "offset": start})
    manifest = {
        "name": "Voltra Dial",
        "version": args.version,
        "new_install_prompt_erase": True,
        "new_install_improv_wait_time": 0,
        "builds": [{"chipFamily": "ESP32-S3", "parts": parts}],
    }
    (out / "manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print(f"{out}: {args.version}, app {len(app)} bytes")


if __name__ == "__main__":
    main()
