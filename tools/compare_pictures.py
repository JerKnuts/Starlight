"""P43: compare the pictures of two benchmark runs made at the same place.

    py -3 tools/compare_pictures.py "<old Bench folder>" "<new Bench folder>" [--out <folder>]

Pictures are matched by file name ("<place> - <setting>.jpg"). For each pair it prints the mean brightness
difference and the share of blocks that changed clearly; with --out it also writes a difference picture per pair.
The pictures are blurred by averaging 4x4 blocks first, so ray tracing grain does not count as a change.
Moving people, weather and time of day still do: compare runs from the same save.
"""
import argparse
import sys
from pathlib import Path

from PIL import Image, ImageChops, ImageStat

BLOCK = 4          # pixels averaged together
CLEAR = 24         # a block this many levels (of 255) off has clearly changed
WARN_SHARE = 2.0   # percent of clearly changed blocks worth a look


def small(path):
    image = Image.open(path).convert("RGB")
    return image.reduce(BLOCK)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("old", type=Path)
    parser.add_argument("new", type=Path)
    parser.add_argument("--out", type=Path, help="write difference pictures here")
    args = parser.parse_args()

    old = {p.name: p for p in args.old.glob("*.jpg")}
    new = {p.name: p for p in args.new.glob("*.jpg")}
    both = sorted(old.keys() & new.keys())
    if not both:
        sys.exit("no pictures with the same name in both folders (same place and settings?)")
    if args.out:
        args.out.mkdir(parents=True, exist_ok=True)

    print(f"{'picture':<60} {'mean':>6} {'changed':>8}")
    for name in both:
        a, b = small(old[name]), small(new[name])
        if a.size != b.size:
            print(f"{name:<60} different resolution, skipped")
            continue
        diff = ImageChops.difference(a, b).convert("L")
        mean = ImageStat.Stat(diff).mean[0]
        counts = diff.histogram()
        share = 100.0 * sum(counts[CLEAR:]) / (diff.width * diff.height)
        print(f"{name:<60} {mean:6.2f} {share:7.2f}%{'  <-- look' if share >= WARN_SHARE else ''}")
        if args.out:
            diff.point(lambda v: min(255, v * 4)).save(args.out / name)
    for name in sorted(old.keys() ^ new.keys()):
        print(f"{name:<60} only in the {'old' if name in old else 'new'} run")


if __name__ == "__main__":
    main()
