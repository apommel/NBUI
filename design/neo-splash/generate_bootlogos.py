#!/usr/bin/env python3
"""Generate full-screen 24-bit dark-mode NBUI boot logo BMPs.

The Brick / Smart Pro bootloader displays the boot BMP at its native size
centered on a black screen. To keep the whole panel on the dark Neo canvas
(#161B23), each preset must be a full-screen BMP at the panel resolution.
The upstream NextUI logo instead used a small 216x235 BMP with a black
background, which needed no resolution-specific art but could not show a
different background colour around it.

Requires ImageMagick (`convert`).

Usage:
    generate_bootlogos.py                         # update all known presets
    generate_bootlogos.py --size 1024x768 \\
        --out path/to/bootlogo.bmp [--logo-width 440]
"""
import argparse
import pathlib
import subprocess
import sys

BG = "#161B23"
ROOT = pathlib.Path(__file__).resolve().parents[2]
DEFAULT_LOGO = ROOT / "skeleton/SYSTEM/res/logo.png"

# (output path relative to repo root, width, height, logo width)
TARGETS = [
    ("skeleton/EXTRAS/Tools/tg5040/Bootlogo.pak/brick/bootlogo.bmp", 1024, 768, 440),
    ("skeleton/EXTRAS/Tools/tg5040/Bootlogo.pak/brick/bootlogo_minui_next.bmp", 1024, 768, 440),
    ("skeleton/EXTRAS/Tools/tg5050/Bootlogo.pak/brick/bootlogo.bmp", 1024, 768, 440),
    ("skeleton/EXTRAS/Tools/tg5050/Bootlogo.pak/brick/bootlogo_minui_next.bmp", 1024, 768, 440),
    ("skeleton/EXTRAS/Tools/tg5040/Bootlogo.pak/smartpro/bootlogo.bmp", 1280, 720, 440),
    ("skeleton/EXTRAS/Tools/tg5040/Bootlogo.pak/smartpro/bootlogo_minui_next.bmp", 1280, 720, 440),
    ("skeleton/EXTRAS/Tools/tg5050/Bootlogo.pak/smartpro/bootlogo.bmp", 1280, 720, 440),
    ("skeleton/EXTRAS/Tools/tg5050/Bootlogo.pak/smartpro/bootlogo_minui_next.bmp", 1280, 720, 440),
    ("skeleton/EXTRAS/Tools/h700/Bootlogo.pak/480x640/NextUI.bmp", 480, 640, 360),
    ("skeleton/EXTRAS/Tools/h700/Bootlogo.pak/480x640/MinUI Next.bmp", 480, 640, 360),
    ("skeleton/EXTRAS/Tools/h700/Bootlogo.pak/640x480/NextUI.bmp", 640, 480, 384),
    ("skeleton/EXTRAS/Tools/h700/Bootlogo.pak/640x480/MinUI Next.bmp", 640, 480, 384),
    ("skeleton/EXTRAS/Tools/h700/Bootlogo.pak/720x480/NextUI.bmp", 720, 480, 432),
    ("skeleton/EXTRAS/Tools/h700/Bootlogo.pak/720x480/MinUI Next.bmp", 720, 480, 432),
    ("skeleton/EXTRAS/Tools/h700/Bootlogo.pak/720x720/NextUI.bmp", 720, 720, 432),
    ("skeleton/EXTRAS/Tools/h700/Bootlogo.pak/720x720/MinUI Next.bmp", 720, 720, 432),
]


def generate(logo: pathlib.Path, out: pathlib.Path, width: int, height: int, logo_width: int) -> None:
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(
        [
            "convert",
            "-size", f"{width}x{height}", f"xc:{BG}",
            "(", str(logo), "-resize", f"{logo_width}x", ")",
            "-gravity", "center", "-composite",
            "-type", "TrueColor", "-depth", "8", "-compress", "None",
            f"BMP3:{out}",
        ],
        check=True,
    )


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--logo", type=pathlib.Path, default=DEFAULT_LOGO)
    parser.add_argument("--size", help="single custom output size, e.g. 1024x768")
    parser.add_argument("--out", type=pathlib.Path, help="single custom output BMP path")
    parser.add_argument("--logo-width", type=int, default=440, help="logo width for custom output")
    args = parser.parse_args()

    if args.size or args.out:
        if not (args.size and args.out):
            parser.error("--size and --out must be used together")
        try:
            width, height = (int(v) for v in args.size.lower().split("x", 1))
        except ValueError:
            parser.error("--size must look like WIDTHxHEIGHT")
        generate(args.logo, args.out, width, height, args.logo_width)
        print(f"wrote {args.out} ({width}x{height})")
        return 0

    for rel, width, height, logo_width in TARGETS:
        out = ROOT / rel
        generate(args.logo, out, width, height, logo_width)
        print(f"wrote {rel} ({width}x{height})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
