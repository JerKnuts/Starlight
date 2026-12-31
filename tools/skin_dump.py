"""Turns the skin blur pictures of a probe (0.102.2, Starlight Logs\\Skin <time>\\*.raw) into PNGs and one sheet.

  py -3 tools/skin_dump.py [folder]     (default: the newest Skin folder)

The packing is in docs/RT_FINDINGS.md, "Skin blur and the direct light packing".
"""
import glob
import os
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw

LOGS = os.path.expanduser(r"~\Documents\My Games\Starfield\SFSE\Logs\Starlight Logs")
MIDDLE = 1024  # as kShotSize in Reflections.cpp


def small_float(v, bits):
    e, m = v >> bits, v & ((1 << bits) - 1)
    return np.where(e == 0, m * 2.0 ** (-14 - bits), 2.0 ** (e.astype(np.float64) - 15) * (1 + m / (1 << bits)))


def r11g11b10(v):
    return np.stack([small_float(v & 0x7FF, 6), small_float((v >> 11) & 0x7FF, 6), small_float(v >> 22, 5)], -1)


def load(path):
    b = open(path, "rb").read()
    tag, w, h, pitch, size, fmt = struct.unpack("<6I", b[:24])
    assert tag == 0x504B5353, path
    rows = np.frombuffer(b, np.uint8, pitch * h, 24).reshape(h, pitch)[:, :w * size]
    kind = {1: np.uint8, 4: np.uint32, 8: np.uint32}[size]
    return np.ascontiguousarray(rows).view(kind).reshape(h, w, -1), fmt


def direct(lum, chroma):
    """the diffuse half of the game's packed direct light, as SeparableSSS reads it"""
    code = ((lum & 0xFFFF) / 65535 * 16383).astype(np.int64)
    a, b = ((chroma & 255) / 255 * 511).astype(np.int64), (((chroma >> 8) & 255) / 255 * 511).astype(np.int64)
    u, v = (a + 0.5) / 820, (b + 0.5) / 820
    k = 1 / (12 + 6 * u - 16 * v)
    x, y = 9 * u * k, 4 * v * k
    Y = np.exp((code + 0.5) * 40 / 16384 - 20)
    X, Z = Y / y * x, (1 - x - y) * Y / y
    rgb = np.stack([3.2405 * X - 1.5373 * Y - 0.4985 * Z, -0.9693 * X + 1.8760 * Y + 0.0416 * Z, 0.0556 * X - 0.2040 * Y + 1.0572 * Z], -1)
    return np.where((code != 0)[..., None], np.maximum(rgb, 0), 0)


def main():
    folder = sys.argv[1] if len(sys.argv) > 1 else max(glob.glob(os.path.join(LOGS, "Skin *")), key=os.path.getmtime)
    print(folder)
    raw = {os.path.basename(p)[:-4]: load(p) for p in glob.glob(os.path.join(folder, "*.raw"))}
    pictures = {}
    for name, (d, fmt) in sorted(raw.items()):
        print(f"  {name}: {d.shape[1]}x{d.shape[0]} format {fmt}")
        if name.startswith("10 final"):  # 0.110.2: what the final assembly reads, told apart by format
            after = raw.get(f"10 final t{int(name[-2:]) + 1:02d}")
            if fmt in (33, 34, 35) and after and after[1] in (27, 28):
                pictures[name + " direct light"] = direct(d[..., 0], after[0][..., 0])
            elif fmt == 26:
                pictures[name] = r11g11b10(d[..., 0])
            elif fmt in (27, 28, 29):
                pictures[name + " rgb"] = d.view(np.uint8).reshape(d.shape[0], d.shape[1], 4)[..., :3] / 255.0
            elif fmt in (9, 10) and d.shape[2] == 2:
                pictures[name] = d.view(np.float16).reshape(d.shape[0], d.shape[1], 4)[..., :3].astype(np.float64)
            elif d.dtype == np.uint8:
                pictures[name + " grey"] = np.repeat(d[..., :1], 3, -1) / 255.0
        elif any(k in name for k in (", albedo", ", AO")):
            v = d.view(np.uint8).reshape(d.shape[0], d.shape[1], -1) / 255.0
            pictures[name + " rgb"] = v[..., :3] if v.shape[2] >= 3 else np.repeat(v[..., :1], 3, -1)
        elif "luminance" in name:
            chroma = raw.get(name.replace("luminance", "chroma")) or raw.get(name.replace("luminance", "chroma").replace("1 ", "2 ").replace("7 ", "8 "))
            if chroma:
                pictures[name.replace("luminance", "direct light")] = direct(d[..., 0], chroma[0][..., 0])
        elif "plane" in name:
            x = max(0, (d.shape[1] - MIDDLE) // 2)
            c = d[:, x:x + MIDDLE]
            stamps, counts = np.unique(c[..., 1], return_counts=True)
            order = np.argsort(-counts)[:4]
            print("    stamps:", ", ".join(f"{stamps[i]} ({counts[i]} px)" for i in order))
            pictures[name] = np.where((c[..., 1] == stamps.max())[..., None], r11g11b10(c[..., 0]), 0)
        elif "bounce" in name and fmt == 26:
            pictures[name] = r11g11b10(d[..., 0])
        elif "bounce" in name and d.shape[2] == 2:
            pictures[name] = d.view(np.float16).reshape(d.shape[0], d.shape[1], 4)[..., :3].astype(np.float64)
        elif "type" in name and d.dtype == np.uint8:
            t = d[..., 0] & 15
            pictures[name] = np.stack([t == 3, (t == 1) | (t == 8), t == 4], -1).astype(np.float64)  # skin red, hair green, eyes and clothes blue
        elif "width" in name and d.shape[2] == 1:
            pictures[name] = d.view(np.uint8).reshape(d.shape[0], d.shape[1], 4)[..., :3] / 255.0
    plain = ("type", "width", " rgb", " grey")
    lit = [p for n, p in pictures.items() if not any(k in n for k in plain) and p.max() > 0]
    top = max((np.percentile(p[p.max(-1) > 0], 99) for p in lit), default=1.0)  # one brightness for all, so they compare
    tiles = []
    for name, p in pictures.items():
        scale = 1.0 if any(k in name for k in plain) else top
        im = Image.fromarray((np.clip(p / scale, 0, 1) ** (1 / 2.2) * 255).astype(np.uint8))
        im.save(os.path.join(folder, name + ".png"))
        m = p[p.shape[0] // 2, p.shape[1] // 2]
        tiles.append((f"{name}  centre ({m[0]:.3f}, {m[1]:.3f}, {m[2]:.3f})", im.resize((512, max(1, im.height * 512 // im.width)))))
        print("   ", tiles[-1][0])
    if not tiles:
        return
    cols, high = 4, max(t.height for _, t in tiles) + 18
    sheet = Image.new("RGB", (cols * 516, ((len(tiles) + cols - 1) // cols) * high), (40, 40, 40))
    draw = ImageDraw.Draw(sheet)
    for i, (name, t) in enumerate(tiles):
        x, y = i % cols * 516, i // cols * high
        draw.text((x + 4, y + 3), name, fill=(255, 220, 120))
        sheet.paste(t, (x, y + 18))
    sheet.save(os.path.join(folder, "sheet.png"))
    print("  sheet.png written")


if __name__ == "__main__":
    main()
