# Builds dist/textures/starlight/*.dds, the preview pictures on Starlight's OSF Settings page, from preview shot runs
# (the benchmark, Alt+Numpad 4; the pictures are in Documents\My Games\Starfield\SFSE\Logs\Starlight Logs\Bench <time> - Run N <Place>),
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
# Average frame rates of the ten benchmark runs (2026-12-15), burned into the pictures as "about N fps" and the gain or loss
# against everything on (Ultra). Read from each run's results.csv.
import csv, re
_rows = []
for _d in sorted(glob.glob(os.path.join(LOGS, "Bench 2026-12-1[45]* - Run *"))):
    _rows.append({r["picture"]: float(r["fps"]) for r in csv.DictReader(open(os.path.join(_d, "results.csv"), encoding="utf-8"))})
def bench_fps(picture):
    return sum(r[picture] for r in _rows) / len(_rows)
ULTRA_FPS = (bench_fps("Ray tracing on") + bench_fps("Ray tracing on (end)")) / 2
FPS = {"low": bench_fps("Quality Low"), "medium": bench_fps("Quality Medium"), "high": bench_fps("Quality High"), "ultra": ULTRA_FPS}
# schema key -> the benchmark picture with that effect off
OFF_SHOT = {"rayTracing": "Ray tracing off", "reflections": "Reflections off", "bounceLight": "Bounce lighting off",
            "rtLamps": "RT lamps off", "sunShadows": "Sun shadows off", "glassReflections": "Glass reflections off",
            "rayReconstruction": "Ray Reconstruction off"}
AMOUNT_SHOT = {"less": "Reflection amount Less", "medium": "Reflection amount Medium"}

def caption_for(key, value):
    if key == "quality":
        return "%s - about %d fps" % (value.capitalize(), round(FPS[value]))
    if key == "reflectionAmount":
        fps = bench_fps(AMOUNT_SHOT[value]) if value in AMOUNT_SHOT else ULTRA_FPS
        return "%s - about %d fps" % (value.capitalize(), round(fps)) + ("" if abs(fps - ULTRA_FPS) >= 1 else " (no change)")
    if value == "false":
        gain = bench_fps(OFF_SHOT[key]) - ULTRA_FPS
        return "Off - about %d fps (%s%d fps)" % (round(bench_fps(OFF_SHOT[key])), "+" if gain >= 0 else "-", abs(round(gain)))
    return "On - about %d fps" % round(ULTRA_FPS)

# Benchmark runs of 2026-12-14/15 (0.43.4), 2560x1440, one folder per place
RUNS = {"astral": "Bench 2026-12-14 23.23.48 - Run 1 Astral Lounge", "ryujin": "Bench 2026-12-14 23.41.01 - Run 3 Ryujin Lobby",
        "seaweed": "Bench 2026-12-15 00.19.55 - Run 6 Seaweed Farm", "eye": "Bench 2026-12-15 00.32.00 - Run 7 The Eye Tube",
        "lodge": "Bench 2026-12-15 00.47.13 - Run 9 The Lodge", "jemison": "Bench 2026-12-15 00.54.08 - Run 10 Jemison Mercantile"}
LABELS = {"astral": "Astral Lounge", "ryujin": "Ryujin Lobby", "seaweed": "Seaweed Farm", "eye": "The Eye Tube", "lodge": "The Lodge",
          "jemison": "Jemison Mercantile"}
OUTDOOR = "Preview 2026-12-10 10.42.53"  # sun shadows: the benchmark places are indoors or at night
FULL = (0.5, 0.5, 1.0)  # crop: centre x, centre y, width (fractions of the largest 16:9 piece)

def place(key, label, run, crop=FULL):
    return (key, label, run, crop)

def at(key, crop=FULL, label=None):
    return place(key, label or LABELS[key], RUNS[key], crop)

# schema key: (picture name, places). Crops are the part of the frame where the effect shows most (found by comparing
# the on and off shots of every place), half the frame wide.
PLAN = {
    "rayTracing": ("raytracing", [at("ryujin"), at("jemison"), at("lodge")]),
    "quality": ("quality", [at("astral"), at("jemison")]),
    "reflections": ("reflections", [at("jemison", (0.72, 0.53, 0.5)), at("ryujin", (0.25, 0.25, 0.5)), at("eye", (0.31, 0.58, 0.5))]),
    "reflectionAmount": ("amount", [at("ryujin", (0.3, 0.6, 0.5)), at("jemison", (0.72, 0.42, 0.5)), at("seaweed", (0.38, 0.75, 0.5))]),
    "bounceLight": ("bounce", [at("eye", (0.62, 0.75, 0.5)), at("seaweed", (0.38, 0.75, 0.5))]),
    "rtLamps": ("lamps", [at("ryujin", (0.44, 0.75, 0.5)), at("lodge", (0.25, 0.58, 0.5))]),
    "sunShadows": ("sun", [place("deck", "Outdoors - deck", OUTDOOR, (0.75, 0.7, 0.4)),
                           place("shed", "Outdoors - shed", OUTDOOR, (0.3, 0.35, 0.4))]),
    "glassReflections": ("glass", [at("seaweed", (0.38, 0.75, 0.5)), at("eye", (0.25, 0.64, 0.5))]),
    "rayReconstruction": ("rr", [at("lodge", (0.25, 0.31, 0.35), "The Lodge - bookshelf"), at("astral", (0.47, 0.58, 0.35), "Astral Lounge - floor")]),
}
# Picture names of a benchmark run
BENCH_NAMES = {
    "raytracing_on": "Ray tracing on",
    "raytracing_off": "Ray tracing off",
    "reflections_off": "Reflections off",
    "bounce_off": "Bounce lighting off",
    "lamps_off": "RT lamps off",
    "sun_off": "Sun shadows off",
    "glass_off": "Glass reflections off",
    "water_off": "Water reflections off",
    "rr_off": "Ray Reconstruction off",
    "amount_less": "Reflection amount Less",
    "amount_medium": "Reflection amount Medium",
    "quality_low": "Quality Low",
    "quality_medium": "Quality Medium",
    "quality_high": "Quality High",
    "quality_insane": "Quality Insane",
    "raytracing_on_end": "Ray tracing on (end)",
    "reflections_on": "Reflections on",
    "bounce_on": "Bounce lighting on",
    "lamps_on": "RT lamps on",
    "sun_on": "Sun shadows on",
    "glass_on": "Glass reflections on",
    "water_on": "Water reflections on",
    "rr_on": "Ray Reconstruction on",
    "amount_maximum": "Reflection amount Maximum",
    "quality_ultra": "Quality Ultra",
}
# schema value -> the end of the shot's file name
VALUES = {"quality": ["low", "medium", "high", "ultra"], "reflectionAmount": ["less", "medium", "maximum"]}


def make(shot, run, crop, caption):
    path = os.path.join(LOGS, run, shot + ".jpg")
    if not os.path.exists(path):  # a Bench folder (0.43.3 on): "<place> - <setting>.jpg"
        path = next(os.path.join(LOGS, run, f) for f in os.listdir(os.path.join(LOGS, run)) if f.endswith(" - " + BENCH_NAMES[shot] + ".jpg"))
    im = Image.open(path).convert("RGB")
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

PNG = os.environ.get("PREVIEW_PNG")  # a folder: also save each picture as a PNG there, to look at them
if PNG:
    os.makedirs(PNG, exist_ok=True)
os.makedirs(OUT, exist_ok=True)
previews, built = {}, []
for key, (name, places) in PLAN.items():
    values = VALUES.get(key, ["false", "true"])
    previews[key] = {}
    for value in values:
        suffix = {"false": "off", "true": "on"}.get(value, value)
        entries = []
        for pkey, label, run, crop in places:
            caption = caption_for(key, value)
            file = "%s_%s_%s.dds" % (name, suffix, pkey)
            pic = make(name + "_" + suffix, run, crop, caption)
            bc7.save(pic, os.path.join(OUT, file))
            if PNG:
                pic.save(os.path.join(PNG, file[:-4] + ".png"))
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
