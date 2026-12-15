# Builds dist/textures/starlight/*.dds, the preview pictures on Starlight's OSF Settings page, from preview shot runs
# (Alt+Numpad 7 in game; the pictures are in Documents\My Games\Starfield\SFSE\Logs\Starlight Logs\Preview <time>),
# and writes the matching "preview" entries into the page's schema.
#
#   py -3 tools/make_previews.py
#
# What goes where is the PLAN table below: for each setting, the places shown, in order. Every value of a setting must
# list the same places in the same order (OSF Settings compares them place by place, also in Split View). To swap a
# picture, change the run or the crop there and run this again. Needs OSF Settings 1.3.0 as re-released 2026-12-10
# (picture lists with labels); 1.2 ignores the pictures.
import glob, json, os
from PIL import Image, ImageDraw, ImageFont

import bc7  # tools/bc7.py (0.6.135: BC7; DXT1 broke dark areas into blocks)

R = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LOGS = os.path.expanduser("~/Documents/My Games/Starfield/SFSE/Logs/Starlight Logs")
OUT = os.path.join(R, "dist", "textures", "starlight")
SCHEMA = os.path.join(R, "dist", "SFSE", "Plugins", "OSF", "Settings", "schemas", "starlight.json")
FPS = {"low": 60, "medium": 55, "high": 47, "ultra": 40}  # five-place benchmark, burned into the quality pictures

VIEWPORT, RYUJIN, ASTRAL = "Preview 2026-12-10 10.20.39", "Preview 2026-12-10 10.26.17", "Preview 2026-12-10 10.30.45"
OUTDOOR = "Preview 2026-12-10 10.42.53"
LODGE_ROOM, LODGE_LAMPS = "Preview 2026-12-10 11.00.04", "Preview 2026-12-10 11.07.07"
FULL = (0.5, 0.5, 1.0)  # crop: centre x, centre y, width (fractions of the largest 16:9 piece)

def place(key, label, run, crop=FULL):
    return (key, label, run, crop)

viewport = place("viewport", "The Viewport", VIEWPORT)
ryujin = place("ryujin", "Ryujin", RYUJIN)
astral = place("astral", "Astral Lounge", ASTRAL)
astral_floor = place("astral", "Astral Lounge", ASTRAL, (0.5, 0.6, 0.8))

# schema key: (picture name, places)
PLAN = {
    "rayTracing": ("raytracing", [ryujin, viewport, astral]),
    "quality": ("quality", [astral, viewport]),
    "reflections": ("reflections", [viewport, astral_floor, ryujin]),
    "reflectionAmount": ("amount", [ryujin, astral_floor, viewport]),
    "bounceLight": ("bounce", [place("viewport", "The Viewport", VIEWPORT, (0.55, 0.35, 0.6)),
                               place("astral", "Astral Lounge", ASTRAL, (0.25, 0.4, 0.6))]),
    # RT Lamps: only runs from 0.6.130 on (all fill lamps lit)
    "rtLamps": ("lamps", [place("lamps", "The Lodge - lamp table", LODGE_LAMPS, (0.37, 0.57, 0.75)),
                          place("room", "The Lodge - sitting room", LODGE_ROOM, (0.5, 0.55, 0.55))]),
    "sunShadows": ("sun", [place("deck", "Outdoors - deck", OUTDOOR, (0.75, 0.7, 0.4)),
                           place("shed", "Outdoors - shed", OUTDOOR, (0.3, 0.35, 0.4))]),
    "glassReflections": ("glass", [place("viewport", "The Viewport", VIEWPORT, (0.2, 0.4, 0.6))]),
    "rayReconstruction": ("rr", [place("viewport", "The Viewport - floor", VIEWPORT, (0.55, 0.75, 0.35)),
                                 place("ryujin", "Ryujin - wall", RYUJIN, (0.7, 0.4, 0.35))]),
}
# schema value -> the end of the shot's file name
VALUES = {"quality": ["low", "medium", "high", "ultra"], "reflectionAmount": ["less", "medium", "maximum"]}


def make(shot, run, crop, caption):
    im = Image.open(os.path.join(LOGS, run, shot + ".jpg")).convert("RGB")
    W, H = im.size
    cx, cy, frac = crop
    w = min(W, H * 16 / 9) * frac
    h = w * 9 / 16
    x = min(max(cx * W - w / 2, 0), W - w)
    y = min(max(cy * H - h / 2, 0), H - h)
    ow, oh = 1280, 720  # 0.6.136 (owner): plenty for the menu in BC7; 1920x1080 doubled the download
    im = im.resize((ow, oh), Image.LANCZOS, box=(x, y, x + w, y + h))
    if caption:
        s = ow / 1280
        font = ImageFont.truetype("C:/Windows/Fonts/arialbd.ttf", round(44 * s))
        d = ImageDraw.Draw(im)
        r = d.textbbox((0, 0), caption, font=font)[2]
        d.rectangle([24 * s, oh - 90 * s, 60 * s + r, oh - 24 * s], fill=(0, 0, 0))
        d.text((42 * s, oh - 84 * s), caption, font=font, fill=(255, 255, 255))
    return im

os.makedirs(OUT, exist_ok=True)
previews, built = {}, []
for key, (name, places) in PLAN.items():
    values = VALUES.get(key, ["false", "true"])
    previews[key] = {}
    for value in values:
        suffix = {"false": "off", "true": "on"}.get(value, value)
        entries = []
        for pkey, label, run, crop in places:
            caption = "%s - about %d fps" % (value.capitalize(), FPS[value]) if key == "quality" else None
            file = "%s_%s_%s.dds" % (name, suffix, pkey)
            bc7.save(make(name + "_" + suffix, run, crop, caption), os.path.join(OUT, file))
            built.append(file)
            entries.append({"path": "textures/starlight/" + file, "label": label})
        previews[key][value] = entries

for old in glob.glob(os.path.join(OUT, "*.dds")):  # pictures no longer in the plan
    if os.path.basename(old) not in built:
        os.remove(old)

schema = json.load(open(SCHEMA, encoding="utf-8"))
for group in schema["groups"].values():
    for control in group:
        if control["key"] in previews:
            control["preview"] = previews[control["key"]]
open(SCHEMA, "w", encoding="utf-8", newline="\r\n").write(json.dumps(schema, indent=2) + "\n")
print(len(built), "pictures built into", OUT)
