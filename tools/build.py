"""Compile Otto Cam 0902 from source. No flash commands or access to a device."""
from __future__ import annotations
import argparse
import gzip
import hashlib
import re
from pathlib import Path
import shutil
import subprocess
import tempfile
import urllib.request

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".build"
MODEL = "d8014993e7298c7b1865d1f8b855d6dbf4ec5c808bf879e2091ab6837abf90cd"
URL = ("https://raw.githubusercontent.com/nenadmarkus/pico/"
       "7d550c78b2c31a4e1dfc5bcdfe9da013297b5cc8/rnt/cascades/facefinder")
FQBN = ("esp32:esp32:esp32s3:PSRAM=opi,FlashMode=qio,FlashSize=16M,USBMode=default,"
        "CDCOnBoot=default,MSCOnBoot=default,DFUOnBoot=default,PartitionScheme=custom,EraseFlash=none")
PARTITIONS = "4811619cacae08ef2e0e71b7220c6033a346ca5da7ca179082408c963ef530b5"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def assets(model):
    if len(model) != 239632 or digest(model) != MODEL:
        raise ValueError("Unexpected facefinder. Check the upstream revision and SHA-256.")
    page = (ROOT / "web/index.html").read_bytes().replace(b"\r\n", b"\n")
    web = gzip.compress(page, compresslevel=9, mtime=0)
    if len(page) >= 65536 or len(web) >= 65536:
        raise ValueError("Check web page size")

    def table(data):
        return ",\n".join(",".join(map(str, data[i:i+48])) for i in range(0, len(data), 48))

    return ('#include "local_assets.h"\n'
            'alignas(4) const uint8_t localCascade[239632]={' + table(model) + '};\n'
            'const uint8_t localPage[]={' + table(web) + '};\n'
            'const size_t localPageSize=sizeof(localPage);\n').encode("ascii")


def compile_app(cli, sketch, work):
    cores = subprocess.check_output([*cli, "core", "list"], text=True)
    if not re.search(r"(?m)^esp32:esp32\s+3\.3\.7\s", cores):
        raise SystemExit("Install the esp32:esp32 core at 3.3.7.")
    out = work / "out"
    # No Arduino upload recipe. Build outputs stay in a new temporary directory.
    merge = ('recipe.hooks.objcopy.postobjcopy.3.pattern_args=--chip {build.mcu} merge-bin '
             '-o "{build.path}/{build.project_name}.merged.bin" '
             '0x0 "{build.path}/{build.project_name}.bootloader.bin" '
             '0x8000 "{build.path}/{build.project_name}.partitions.bin" '
             '0x20000 "{build.path}/{build.project_name}.bin"')
    flags = ["compiler.cpp.extra_flags=-DOTTO_CONTROL=1",
             "compiler.c.elf.extra_flags=-Wl,--wrap=nvs_flash_init,--wrap=esp_wifi_init",
             "upload.maximum_size=4128768", merge,
             "recipe.hooks.objcopy.postobjcopy.4.pattern.windows=cmd /c echo Compile only"]
    cmd = [*cli, "compile", "-j", "8", "--build-path", str(out), "--fqbn", FQBN]
    for prop in flags:
        cmd.extend(["--build-property", prop])
    subprocess.run([*cmd, str(sketch)], check=True)
    if digest((out / "OttoBody.ino.partitions.bin").read_bytes()) != PARTITIONS:
        raise ValueError("Unexpected partition layout")
    app = (out / "OttoBody.ino.bin").read_bytes()
    if not (0 < len(app) <= 0x3f0000 and app[0] == 0xe9 and
            all(x in app for x in (b"Otto Voice", b"Otto/10/check", b"/connect9", b"OTC6"))):
        raise ValueError("Application validation failed")
    dest = BUILD / ("OttoBody-0902-" + digest(app)[:12] + ".bin")
    dest.write_bytes(app)
    print("Application only:", dest.name, len(app), "bytes. No flash operation.")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--model", type=Path, help="Local pico facefinder file")
    source.add_argument("--fetch-model", action="store_true", help="Fetch pinned upstream model")
    parser.add_argument("--cli", default="arduino-cli")
    parser.add_argument("--config", type=Path, help="Optional local Arduino CLI configuration")
    parser.add_argument("--check-assets", action="store_true", help="Check assets only and exit")
    args = parser.parse_args()
    if args.fetch_model:
        with urllib.request.urlopen(URL, timeout=30) as response:
            blob = response.read(239633)
    else:
        blob = args.model.read_bytes()
    embedded = assets(blob)
    print("Model verified. Generated assets:", len(embedded), "bytes")
    if not args.check_assets:
        BUILD.mkdir(exist_ok=True)
        cli = [args.cli]
        if args.config:
            cli.extend(["--config-file", str(args.config.resolve())])
        with tempfile.TemporaryDirectory(dir=BUILD) as tmp:
            work = Path(tmp)
            sketch = work / "OttoBody"
            sketch.mkdir()
            for item in (ROOT / "firmware/OttoBody").iterdir():
                if item.suffix in (".cpp", ".h", ".ino") or item.name == "partitions.csv":
                    if item.is_symlink() or item.name in ("otto_wifi.h", "assets.cpp"):
                        raise ValueError("Unexpected source in sketch")
                    shutil.copyfile(item, sketch / item.name)
            (sketch / "assets.cpp").write_bytes(embedded)
            compile_app(cli, sketch, work)
