#!/usr/bin/env python3
"""Compare native gallery captures, strictly including the entire menubar."""
import argparse
from pathlib import Path
from PIL import Image, ImageChops


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("reference")
    parser.add_argument("candidate")
    args = parser.parse_args()
    failed = False
    for view in ("idle", "dark_idle", "light_idle", "files", "control_notify",
                 "dark_files", "dark_control", "launchpad"):
        paths = [args.directory / f"{tag}_{view}.png"
                 for tag in (args.reference, args.candidate)]
        with Image.open(paths[0]) as a, Image.open(paths[1]) as b:
            if a.size != b.size:
                raise ValueError(f"{view} changed size {a.size} -> {b.size}")
            diff = ImageChops.difference(a.convert("RGB"), b.convert("RGB"))
            red, green, blue = diff.split()
            mask = ImageChops.lighter(red, ImageChops.lighter(green, blue))
            count = a.width * a.height - mask.histogram()[0]
            body = mask.crop((0, 30, a.width, a.height))
            changed = body.width * body.height - body.histogram()[0]
            print(f"{view} pixels={count} below_menubar={changed} bounds={mask.getbbox()}")
            failed |= count != 0
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
